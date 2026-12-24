/*
**	Command & Conquer Generals Zero Hour(tm)
**	Copyright 2025 Electronic Arts Inc.
**
**	This program is free software: you can redistribute it and/or modify
**	it under the terms of the GNU General Public License as published by
**	the Free Software Foundation, either version 3 of the License, or
**	(at your option) any later version.
**
**	This program is distributed in the hope that it will be useful,
**	but WITHOUT ANY WARRANTY; without even the implied warranty of
**	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
**	GNU General Public License for more details.
**
**	You should have received a copy of the GNU General Public License
**	along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/
// Modified 2025-2026 by Olcay Seygan for Zero Hour Reforged; see the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// PhysicsBehavior.cpp 
// Simple rigid body physics
// Author: Michael S. Booth, November 2001

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

// please talk to MDC (x36804) before taking this out
#define NO_DEBUG_CRC

#include "Common/PerfTimer.h"
#include "Common/Player.h"
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/GameInfo.h"		// the rules generations
#include "GameLogic/Locomotor.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/CrushDie.h"		// for CrushEnum
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/LogicRandomValue.h"
#include "GameClient/FXList.h"
#include "GameClient/GameClient.h"
#include "GameClient/Statistics.h"		// MuLaw/NormalizeToRange, for the bounce sound volume

const Real DEFAULT_MASS = 1.0f;

const Real DEFAULT_SHOCK_YAW = ConvertRetailPerFrameRate(0.05f);
const Real DEFAULT_SHOCK_PITCH = ConvertRetailPerFrameRate(0.025f);
const Real DEFAULT_SHOCK_ROLL = ConvertRetailPerFrameRate(0.025f);

// Every friction below, the clamps and m_extraFriction are the share of speed lost per retail (30 Hz)
// frame; retailFrictionToFrame turns one into the share per frame now, so a second loses the same.
const Real DEFAULT_FORWARD_FRICTION = 0.15f;
const Real DEFAULT_LATERAL_FRICTION = 0.15f;
const Real DEFAULT_Z_FRICTION = 0.8f;
const Real DEFAULT_AERO_FRICTION = 0.0f;

// Air friction used to be completely separate and unclamped, so this constant must be split.
// The fact it defaults to 0 shows it.
const Real MIN_AERO_FRICTION = 0.00f;
const Real MIN_NON_AERO_FRICTION = 0.01f;
const Real MAX_FRICTION = 0.99f;

static Real retailFrictionToFrame(Real f)
{
	return 1.0f - ConvertRetailPerFrameFactor(1.0f - f);
}

const Real STUN_RELIEF_EPSILON = ConvertRetailPerFrameRate(0.5f);

#include "Common/CRCDebug.h"

const Int MOTIVE_FRAMES = LOGICFRAMES_PER_SECOND / 3;

#define SLEEPY_PHYSICS

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

//-------------------------------------------------------------------------------------------------
static Real angleBetweenVectors(const Coord3D& inCurDir, const Coord3D& inGoalDir)
{
	Vector3 curDir;
	curDir.X = inCurDir.x;
	curDir.Y = inCurDir.y;
	curDir.Z = inCurDir.z;
	curDir.Normalize();

	Vector3 goalDir;
	goalDir.X = inGoalDir.x;
	goalDir.Y = inGoalDir.y;
	goalDir.Z = inGoalDir.z;
	goalDir.Normalize();

	// dot of two unit vectors is cos of angle between them.
	Real cosine = Vector3::Dot_Product(curDir, goalDir);

	// bound it in case of numerical error
	Real angleBetween = (Real)ACos(clamp(-1.0f, cosine, 1.0f));

	return angleBetween;
}

//-------------------------------------------------------------------------------------------------
static Real heightToSpeed(Real height)
{
	// don't bother trying to remember how far we've fallen; instead,
	// back-calc it from our speed & gravity... v = sqrt(2*g*h)
	return sqrt(fabs(2.0f * TheGlobalData->m_gravity * height));
} 

//-------------------------------------------------------------------------------------------------
PhysicsBehaviorModuleData::PhysicsBehaviorModuleData()
{
	m_mass = DEFAULT_MASS;
	m_shockResistance = 0.0f;
	m_shockMaxYaw = DEFAULT_SHOCK_YAW;
	m_shockMaxPitch = DEFAULT_SHOCK_PITCH;
	m_shockMaxRoll = DEFAULT_SHOCK_ROLL;
	
	m_forwardFriction = DEFAULT_FORWARD_FRICTION;
	m_lateralFriction = DEFAULT_LATERAL_FRICTION;
	m_ZFriction = DEFAULT_Z_FRICTION;
	m_aerodynamicFriction = DEFAULT_AERO_FRICTION;
	m_centerOfMassOffset = 0.0f;
	m_allowBouncing = false;
	m_allowCollideForce = true;
	m_killWhenRestingOnGround = false;
	m_minFallSpeedForDamage = heightToSpeed(40.0f);
	m_fallHeightDamageFactor = 1.0f;	// was 10. now is 1.
	/*
		thru some bizarre editing mishap, we have been double-apply pitch/roll/yaw rates
		to objects for, well, a long time, it looks like. I have corrected that problem
		in the name of efficiency, but to maintain the same visual appearance without having
		to edit every freaking INI in the world at this point, I am just multiplying 
		all the results by a factor so that the effect is the same (but with less execution time).
		I have put this factor into INI in the unlikely event we ever need to change it,
		but defaulting it to 2 is, in fact, the right thing for now... (srj)
	*/
	m_pitchRollYawFactor = 2.0f;
	m_vehicleCrashesIntoBuildingWeaponTemplate = TheWeaponStore->findWeaponTemplate("VehicleCrashesIntoBuildingWeapon");
	m_vehicleCrashesIntoNonBuildingWeaponTemplate = TheWeaponStore->findWeaponTemplate("VehicleCrashesIntoNonBuildingWeapon");

}

//-------------------------------------------------------------------------------------------------
static void parseHeightToSpeed( INI* ini, void * /*instance*/, void *store, const void* /*userData*/ )
{
	// don't bother trying to remember how far we've fallen; instead,
	// back-calc it from our speed & gravity... v = sqrt(2*g*h)
	Real height = INI::scanReal(ini->getNextToken());
	*(Real *)store = heightToSpeed(height);
} 

//-------------------------------------------------------------------------------------------------
static void parseFrictionPerSec( INI* ini, void * /*instance*/, void *store, const void* /*userData*/ )
{
	Real fricPerSec = INI::scanReal(ini->getNextToken());
	Real fricPerRetailFrame = fricPerSec / RETAIL_LOGICFRAMES_PER_SECOND;
	*(Real *)store = fricPerRetailFrame;
}

//-------------------------------------------------------------------------------------------------
/*static*/ void PhysicsBehaviorModuleData::buildFieldParse(MultiIniFieldParse& p)
{
  UpdateModuleData::buildFieldParse(p);

	static const FieldParse dataFieldParse[] = 
	{
		{ "Mass",								INI::parsePositiveNonZeroReal,		NULL, offsetof( PhysicsBehaviorModuleData, m_mass ) },

		{ "ShockResistance",		INI::parsePositiveNonZeroReal,		NULL, offsetof( PhysicsBehaviorModuleData, m_shockResistance ) },
		{ "ShockMaxYaw",				INI::parseRetailPerFrameReal,		NULL, offsetof( PhysicsBehaviorModuleData, m_shockMaxYaw ) },
		{ "ShockMaxPitch",			INI::parseRetailPerFrameReal,		NULL, offsetof( PhysicsBehaviorModuleData, m_shockMaxPitch ) },
		{ "ShockMaxRoll",				INI::parseRetailPerFrameReal,		NULL, offsetof( PhysicsBehaviorModuleData, m_shockMaxRoll ) },

		{ "ForwardFriction",			parseFrictionPerSec,		NULL, offsetof( PhysicsBehaviorModuleData, m_forwardFriction ) },
		{ "LateralFriction",			parseFrictionPerSec,		NULL, offsetof( PhysicsBehaviorModuleData, m_lateralFriction ) },
		{ "ZFriction",						parseFrictionPerSec,		NULL, offsetof( PhysicsBehaviorModuleData, m_ZFriction ) },
		{ "AerodynamicFriction",	parseFrictionPerSec,		NULL, offsetof( PhysicsBehaviorModuleData, m_aerodynamicFriction ) },

		{ "CenterOfMassOffset",	INI::parseReal,		NULL, offsetof( PhysicsBehaviorModuleData, m_centerOfMassOffset ) },
		{ "AllowBouncing",			INI::parseBool,		NULL, offsetof( PhysicsBehaviorModuleData, m_allowBouncing ) },
		{ "AllowCollideForce",	INI::parseBool,		NULL, offsetof( PhysicsBehaviorModuleData, m_allowCollideForce ) },
		{ "KillWhenRestingOnGround", INI::parseBool, NULL, offsetof( PhysicsBehaviorModuleData, m_killWhenRestingOnGround) },

		{ "MinFallHeightForDamage",			parseHeightToSpeed,		NULL, offsetof( PhysicsBehaviorModuleData, m_minFallSpeedForDamage) },
		{ "FallHeightDamageFactor",			INI::parseReal,		NULL, offsetof( PhysicsBehaviorModuleData, m_fallHeightDamageFactor) },
		{ "PitchRollYawFactor",			INI::parseReal,		NULL, offsetof( PhysicsBehaviorModuleData, m_pitchRollYawFactor) },

		{ "VehicleCrashesIntoBuildingWeaponTemplate", INI::parseWeaponTemplate, NULL, offsetof(PhysicsBehaviorModuleData, m_vehicleCrashesIntoBuildingWeaponTemplate) },
		{ "VehicleCrashesIntoNonBuildingWeaponTemplate", INI::parseWeaponTemplate, NULL, offsetof(PhysicsBehaviorModuleData, m_vehicleCrashesIntoNonBuildingWeaponTemplate) },

		{ 0, 0, 0, 0 }
	};
  p.add(dataFieldParse);
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------

const Real INVALID_VEL_MAG = -1.0f;

//-------------------------------------------------------------------------------------------------
PhysicsBehavior::PhysicsBehavior( Thing *thing, const ModuleData* moduleData ) : UpdateModule( thing, moduleData )
{
	m_accel.zero();
	m_prevAccel = m_accel;
	m_vel.zero();
	m_velMag = 0.0f;
	m_flightFloor = 0.0f;
	m_flightClimb = 0.0f;
	m_yawRate = 0.0f;
	m_rollRate = 0.0f;
	m_pitchRate = 0.0f;
	m_mass = getPhysicsBehaviorModuleData()->m_mass;
	m_motiveForceExpires = 0;

	m_flags = 0;
	m_extraBounciness = 0.0f;
	m_extraFriction = 0.0f;

	m_currentOverlap = INVALID_ID;
	m_previousOverlap = INVALID_ID;
	m_lastCollidee = INVALID_ID;

	m_ignoreCollisionsWith = INVALID_ID;

	setAllowBouncing(getPhysicsBehaviorModuleData()->m_allowBouncing);
	// what a finished bounce restores; never set, so it restored FALSE and AllowBouncing = Yes was lost
	m_originalAllowBounce = getPhysicsBehaviorModuleData()->m_allowBouncing;
	setAllowCollideForce(getPhysicsBehaviorModuleData()->m_allowCollideForce);

	m_pui = NULL;
	m_bounceSound = NULL;

#ifdef SLEEPY_PHYSICS
	setWakeFrame(getObject(), UPDATE_SLEEP_NONE);
#endif
}

//-------------------------------------------------------------------------------------------------
static ProjectileUpdateInterface* getPui(Object* obj)
{
	if (!obj->isKindOf(KINDOF_PROJECTILE))
		return NULL;

	ProjectileUpdateInterface* objPui = NULL;
	for (BehaviorModule** u = obj->getBehaviorModules(); *u; ++u)
	{
		if ((objPui = (*u)->getProjectileUpdateInterface()) != NULL)
			return objPui;
	}
	return NULL;
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::onObjectCreated()
{
	m_pui = getPui(getObject());
	// (G310) its AI is often made before it and has chosen its way of moving by now (AIUpdateInterface::chooseLocomotorSetExplicit)
	AIUpdateInterface *ai = getObject()->getAI();
	if( ai != NULL && ai->goesUpNoWall() )
		setKeepsOffWalls( TRUE );
}

//-------------------------------------------------------------------------------------------------
PhysicsBehavior::~PhysicsBehavior()
{
	if (m_bounceSound)
	{
		m_bounceSound->deleteInstance();
		m_bounceSound = NULL;
	}
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::setIgnoreCollisionsWith(const Object* obj)
{
	m_ignoreCollisionsWith = obj ? obj->getID() : INVALID_ID; 
}

//-------------------------------------------------------------------------------------------------
Bool PhysicsBehavior::isIgnoringCollisionsWith(ObjectID id) const
{
	return id != INVALID_ID && id == m_ignoreCollisionsWith;
}

//-------------------------------------------------------------------------------------------------
Real PhysicsBehavior::getAerodynamicFriction() const
{
	Real f = getPhysicsBehaviorModuleData()->m_aerodynamicFriction + m_extraFriction;
	if (f < MIN_AERO_FRICTION) f = MIN_AERO_FRICTION;
	if (f > MAX_FRICTION) f = MAX_FRICTION;
	return retailFrictionToFrame(f);
}

//-------------------------------------------------------------------------------------------------
Real PhysicsBehavior::getForwardFriction() const
{
	Real f = getPhysicsBehaviorModuleData()->m_forwardFriction + m_extraFriction;
	if (f < MIN_NON_AERO_FRICTION) f = MIN_NON_AERO_FRICTION;
	if (f > MAX_FRICTION) f = MAX_FRICTION;
	return retailFrictionToFrame(f);
}

//-------------------------------------------------------------------------------------------------
Real PhysicsBehavior::getLateralFriction() const
{
	Real f = getPhysicsBehaviorModuleData()->m_lateralFriction + m_extraFriction;
	if (f < MIN_NON_AERO_FRICTION) f = MIN_NON_AERO_FRICTION;
	if (f > MAX_FRICTION) f = MAX_FRICTION;
	return retailFrictionToFrame(f);
}

//-------------------------------------------------------------------------------------------------
Real PhysicsBehavior::getZFriction() const
{
	Real f = getPhysicsBehaviorModuleData()->m_ZFriction + m_extraFriction;
	if (f < MIN_NON_AERO_FRICTION) f = MIN_NON_AERO_FRICTION;
	if (f > MAX_FRICTION) f = MAX_FRICTION;
	return retailFrictionToFrame(f);
}


/* 2026-12-02: the replay trace's movement detail, for the units listed in Save\ReplayTrace-look-ids.txt and
	 inside a full trace window only (GameLogic.h).  Every value as its bits, so two runs laid side by side show the
	 first one that differs by so much as the last bit.  It only writes. */
extern Bool TheReplayTraceOn;
extern Bool replayTraceLookDetail( UnsignedInt id );
extern void replayTrace( const char *format, ... );
static inline UnsignedInt traceBits( Real value )
{
	UnsignedInt bits;
	memcpy( &bits, &value, sizeof( bits ) );
	return bits;
}

//-------------------------------------------------------------------------------------------------
/**
 * Apply a force at the object's CG
 */
void PhysicsBehavior::applyForce( const Coord3D *force )
{
	DEBUG_ASSERTCRASH(!(_isnan(force->x) || _isnan(force->y) || _isnan(force->z)), ("PhysicsBehavior::applyForce force NAN!\n"));
	if (_isnan(force->x) || _isnan(force->y) || _isnan(force->z)) {
		return;
	}
	// F = ma  -->  a = F/m  (divide force by mass)
	Real mass = getMass();
	Coord3D modForce = *force;
	if (isMotive()) 
	{
		const Coord3D *dir = getObject()->getUnitDirectionVector2D();
		// Only accept the lateral acceleration.
		Real lateralDot = force->x * (-dir->y) + force->y * dir->x;
		modForce.x = lateralDot * -dir->y;
		modForce.y = lateralDot * dir->x;
	}

	Real massInv = 1.0f / mass;
	m_accel.x += modForce.x * massInv;
	m_accel.y += modForce.y * massInv;
	m_accel.z += modForce.z * massInv;
	if( TheReplayTraceOn && replayTraceLookDetail( (UnsignedInt)getObject()->getID() ) )
		replayTrace( "PF %u in %08X %08X %08X mod %08X %08X %08X motive %d mass %08X acc %08X %08X %08X", (UnsignedInt)getObject()->getID(),
			traceBits( force->x ), traceBits( force->y ), traceBits( force->z ),
			traceBits( modForce.x ), traceBits( modForce.y ), traceBits( modForce.z ), (Int)isMotive(), traceBits( mass ),
			traceBits( m_accel.x ), traceBits( m_accel.y ), traceBits( m_accel.z ) );

	//DEBUG_ASSERTCRASH(!(_isnan(m_accel.x) || _isnan(m_accel.y) || _isnan(m_accel.z)), ("PhysicsBehavior::applyForce accel NAN!\n"));
	//DEBUG_ASSERTCRASH(!(_isnan(m_vel.x) || _isnan(m_vel.y) || _isnan(m_vel.z)), ("PhysicsBehavior::applyForce vel NAN!\n"));
	//DEBUG_ASSERTCRASH(fabs(force->z) < 3, ("unlikely z-force"));
#ifdef SLEEPY_PHYSICS
	if (getFlag(IS_IN_UPDATE))
	{
		// we're applying a force from inside our own update (probably for a bounce or friction).
		// just do nothing, since update will calculate the correct sleep behavior at the end.
	}
	else
	{
		// when a force is applied by an external module, we must wake up, even if the force is zero.
		setWakeFrame(getObject(), UPDATE_SLEEP_NONE);
	}
#endif
}

//-------------------------------------------------------------------------------------------------
/**
 * Apply a shocwave force at the object's CG
 */
void PhysicsBehavior::applyShock( const Coord3D *force )
{
	Coord3D resistedForce = *force;
	resistedForce.scale( 1.0f - min( 1.0f, max( 0.0f, getPhysicsBehaviorModuleData()->m_shockResistance ) ) );

	// Apply the processed shock force to the object
	applyForce(&resistedForce);
}

//-------------------------------------------------------------------------------------------------
/**
 * Apply a random rotation at the object's CG
 */
void PhysicsBehavior::applyRandomRotation()
{
	// Ignore any pitch, roll & yaw rotation if behavior is stick to ground
	if (getFlag(STICK_TO_GROUND))	return;

	// Set bounce to true for a while until the unit is complete bouncing
	setAllowBouncing(true);

	Real randomModifier;

	randomModifier = GameLogicRandomValue(-1.0f, 1.0f);
	m_yawRate += getPhysicsBehaviorModuleData()->m_shockMaxYaw * randomModifier;

	randomModifier = GameLogicRandomValue(-1.0f, 1.0f);
	m_pitchRate += getPhysicsBehaviorModuleData()->m_shockMaxPitch * randomModifier;

	randomModifier = GameLogicRandomValue(-1.0f, 1.0f);
	m_rollRate += getPhysicsBehaviorModuleData()->m_shockMaxRoll * randomModifier;

#ifdef SLEEPY_PHYSICS
	if (getFlag(IS_IN_UPDATE))
	{
		// we're applying a force from inside our own update (probably for a bounce or friction).
		// just do nothing, since update will calculate the correct sleep behavior at the end.
	}
	else
	{
		// when a force is applied by an external module, we must wake up, even if the force is zero.
		setWakeFrame(getObject(), UPDATE_SLEEP_NONE);
	}
#endif
}

//-------------------------------------------------------------------------------------------------
Bool PhysicsBehavior::isMotive() const 
{ 
	return m_motiveForceExpires > TheGameLogic->getFrame(); 
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::applyMotiveForce( const Coord3D *force )
{
	m_motiveForceExpires = 0; // make it accept this force unquestioningly :)
	applyForce(force);
	m_motiveForceExpires = TheGameLogic->getFrame() + MOTIVE_FRAMES;
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::resetDynamicPhysics()
{
	m_accel.zero();
	m_prevAccel.zero();
	m_vel.zero();
	m_velMag = 0.0f;
	m_turning = TURN_NONE;
	m_yawRate = 0;
	m_rollRate = 0;
	m_pitchRate = 0;
	setFlag(HAS_PITCHROLLYAW, false);
#ifdef SLEEPY_PHYSICS
	DEBUG_ASSERTCRASH(!getFlag(IS_IN_UPDATE), ("hmm, should not happen, may not work"));
	setWakeFrame(getObject(), calcSleepTime());
#endif
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::applyGravitationalForces()
{
	m_accel.z += TheGlobalData->m_gravity;
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::applyFrictionalForces()
{
	//Are we a plane that is taxiing on a deck with a height offset?
	Bool deckTaxiing = getObject()->testStatus( OBJECT_STATUS_DECK_HEIGHT_OFFSET ) 
										 && getObject()->getAI() 
										 && getObject()->getAI()->getCurLocomotorSetType() == LOCOMOTORSET_TAXIING;

	if (getFlag(APPLY_FRICTION2D_WHEN_AIRBORNE) || !getObject()->isSignificantlyAboveTerrain() || deckTaxiing ) 
	{
		applyYPRDamping(1.0f - retailFrictionToFrame(DEFAULT_LATERAL_FRICTION));

		if (m_vel.x || m_vel.y)
		{
			const Coord3D *dir = getObject()->getUnitDirectionVector2D();
			Real mass = getMass();

			Real lateralDot = m_vel.x * (-dir->y) + m_vel.y * dir->x;
			Real lateralVel_x = lateralDot * -dir->y;
			Real lateralVel_y = lateralDot * dir->x;

			// a helicopter flying sideways is not skidding: its locomotor holds that velocity on purpose
			Real lf = (isMotive() && getFlag(MOTIVE_STEERS_SIDEWAYS)) ? 0.0f : mass * getLateralFriction();

			Coord3D accel;
			accel.x = -(lf * lateralVel_x);
			accel.y = -(lf * lateralVel_y);
			accel.z = 0.0f;

			if (!isMotive())
			{
				Real forwardDot = m_vel.x * dir->x + m_vel.y * dir->y;
				Real forwardVel_x = forwardDot * dir->x;
				Real forwardVel_y = forwardDot * dir->y;
				Real ff = mass * getForwardFriction();
				accel.x += -(ff * forwardVel_x);
				accel.y += -(ff * forwardVel_y);
			}
			applyForce(&accel);
		}
	}
	else
	{
		Real aerodynamics = -getAerodynamicFriction();	// negated!

		// Air resistance is proportional to velocity in the opposite direction
		m_accel.x += m_vel.x * aerodynamics;
		m_accel.y += m_vel.y * aerodynamics;
		m_accel.z += m_vel.z * aerodynamics;

		applyYPRDamping(1.0f + aerodynamics);	// since aero is negated, this results in 1.0-getAerodynamicFriction()
	}
}


//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::setVelocityZ( Real velocity )
{
	m_vel.z = velocity;
	m_velMag = INVALID_VEL_MAG;
}

//-------------------------------------------------------------------------------------------------
/** (G309) A flyer that has come closer to the ground than its locomotor lets it (setFlightFloor): the ground rose under it faster than it
	can climb.  One that was lower before, having just taken off, is kept as high above the ground as it was. */
void PhysicsBehavior::keepFlightFloor( Matrix3D &mtx, Real oldPosZ, Real groundZ, Real floor )
{
	if (mtx.Get_Z_Translation() >= groundZ + floor)
		return;
	const Coord3D *before = getObject()->getPosition();
	const Real height = oldPosZ - TheTerrainLogic->getLayerHeight( before->x, before->y, getObject()->getLayer() );
	const Real least = groundZ + (height < floor ? height : floor);
	if (height <= 0.0f || mtx.Get_Z_Translation() >= least)
		return;
	mtx.Set_Z_Translation( least );
	setVelocityZ( clamp( 0.0f, m_vel.z, m_flightClimb ) );
}

//-------------------------------------------------------------------------------------------------
/// (G310) a body is held a little later than a route goes round a wall (WALL_STEEPNESS): it does not drive on a line
static const Real HOLD_STEEPNESS = 3.5f;

/// (G310) whether (x, y) is in the face of a wall, and the way straight up it.  Its lowest FOOT is none yet: a wheel's
/// breadth into it, driving along a wall or through a gully, nobody has climbed anything.  Every cell with a face is a cliff to the
/// pathfinder, which takes a map's cliffs one cell wider than the map marks them.
static Bool inWallFace( Real x, Real y, Coord2D *up )
{
	const Real FOOT = 2.0f, BREADTH = 1.0f;
	TheTerrainLogic->getCellSteepness( x, y, NULL, up );
	const Real steep = sqrtf( sqr( up->x ) + sqr( up->y ) );
	if( steep <= HOLD_STEEPNESS )
		return FALSE;
	up->x /= steep;
	up->y /= steep;
	const Real ground = TheTerrainLogic->getGroundHeight( x, y ) - FOOT;
	static const Real AROUND[ 8 ][ 2 ] = { { 1.0f, 0.0f }, { 0.707f, 0.707f }, { 0.0f, 1.0f }, { -0.707f, 0.707f },
		{ -1.0f, 0.0f }, { -0.707f, -0.707f }, { 0.0f, -1.0f }, { 0.707f, -0.707f } };
	for( Int i = 0; i < 8; ++i )
		if( TheTerrainLogic->getGroundHeight( x + AROUND[ i ][ 0 ] * BREADTH, y + AROUND[ i ][ 1 ] * BREADTH ) < ground )
			return TRUE;
	return FALSE;
}

/// (G310) whether a step from 'from', on the ground there (fromZ) or above it (oldZ), to (x, y) ends on a wall higher up - or beyond one, on its top
static Bool stepClimbsWall( const Coord3D *from, Real fromZ, Real oldZ, Real x, Real y, Coord2D *up )
{
	const Real LEVEL = 0.5f;
	const Real ground = TheTerrainLogic->getGroundHeight( x, y );
	if( ground <= fromZ + LEVEL || ground <= oldZ )
		return FALSE;
	if( inWallFace( x, y, up ) )
		return TRUE;
	up->x = x - from->x;
	up->y = y - from->y;
	const Real length = sqrtf( sqr( up->x ) + sqr( up->y ) );
	if( ground - fromZ <= HOLD_STEEPNESS * length + LEVEL )
		return FALSE;
	up->x /= length;
	up->y /= length;
	return TRUE;
}

/** (G310) The step of a body that goes down walls, but up none (Pathfinder::climbsWall).  mtx is where the step leads, the object itself is
	* still where it was, on the ground or above it (oldZ); the answer is the ground's height where the step ends now.
	* - Standing in a wall's face, a little way in after a turn or a shove, it slides down and out, or drives down if that is faster.
	* - No step ends in a wall's face higher than it began: it goes on along the wall instead, or stays where it was.  A step longer than
	*   half a cell - thrown by a blast - is looked at piece by piece and ends at the foot. */
Real PhysicsBehavior::keepOffWall( Matrix3D &mtx, Real oldZ, Real groundZ )
{
	const Real PIECE = 5.0f;
	const Real SLIDE = 120.0f / (Real)LOGICFRAMES_PER_SECOND;		// as fast as a bike drives
	const Real WALK = 30.0f / (Real)LOGICFRAMES_PER_SECOND;
	setFlag( AT_WALL, FALSE );
	const Coord3D *before = getObject()->getPosition();
	Real dx = mtx.Get_X_Translation() - before->x, dy = mtx.Get_Y_Translation() - before->y;
	Coord2D up;
	up.x = up.y = 0.0f;
	Bool held = FALSE;
	const Bool inFace = inWallFace( before->x, before->y, &up );
	if( !inFace && groundZ <= oldZ )
		return groundZ;		// level, down, or in the air: free
	const Real beforeZ = TheTerrainLogic->getGroundHeight( before->x, before->y );
	if( inFace && oldZ <= beforeZ + 1.0f )
	{
		// no further than it is in
		Coord2D face;
		Real slide = 0.5f;
		while( slide < SLIDE && inWallFace( before->x - up.x * slide, before->y - up.y * slide, &face ) )
			slide *= 2.0f;
		if( slide > SLIDE )
			slide = SLIDE;
		const Real climb = dx * up.x + dy * up.y;
		if( climb > -slide )
		{
			dx -= up.x * ( climb + slide );
			dy -= up.y * ( climb + slide );
			held = TRUE;
		}
	}

	const Int pieces = (Int)( sqrtf( sqr( dx ) + sqr( dy ) ) / PIECE ) + 1;
	for( Int i = 1; i <= pieces; ++i )
	{
		const Real t = (Real)i / (Real)pieces;
		Coord2D face;
		if( !stepClimbsWall( before, beforeZ, oldZ, before->x + dx * t, before->y + dy * t, &face ) )
			continue;
		up = face;
		held = TRUE;
		if( pieces > 1 )
		{
			dx *= (Real)( i - 1 ) / (Real)pieces;
			dy *= (Real)( i - 1 ) / (Real)pieces;
			break;
		}
		// along the wall - at a walk at least: held on every step it would never gather speed - a little off it where its side only begins
		// here, or along the one side of its corner or the other
		Real climb = dx * up.x + dy * up.y;
		if( climb < 0.0f )
			climb = 0.0f;
		const Real alongX = dx - up.x * climb, alongY = dy - up.y * climb;
		const Real along = sqrtf( sqr( alongX ) + sqr( alongY ) );
		const Real quicker = along < WALK && along > 0.25f * climb ? WALK / along : 1.0f;
		const Coord2D ways[ 6 ] = { { alongX * quicker, alongY * quicker }, { alongX, alongY },
			{ alongX * quicker - up.x * 0.5f, alongY * quicker - up.y * 0.5f }, { alongX * quicker - up.x, alongY * quicker - up.y },
			{ dx, 0.0f }, { 0.0f, dy } };
		dx = dy = 0.0f;
		for( Int w = 0; w < 6; ++w )
		{
			if( !stepClimbsWall( before, beforeZ, oldZ, before->x + ways[ w ].x, before->y + ways[ w ].y, &face ) )
			{
				dx = ways[ w ].x;
				dy = ways[ w ].y;
				break;
			}
		}
		break;
	}
	if( !held )
		return groundZ;

	setFlag( AT_WALL, TRUE );
	mtx.Set_X_Translation( before->x + dx );
	mtx.Set_Y_Translation( before->y + dy );
	const Real speedUp = m_vel.x * up.x + m_vel.y * up.y;
	if( speedUp > 0.0f )
	{
		m_vel.x -= up.x * speedUp;
		m_vel.y -= up.y * speedUp;
		m_velMag = INVALID_VEL_MAG;
	}
	return TheTerrainLogic->getGroundHeight( before->x + dx, before->y + dy );
}

//-------------------------------------------------------------------------------------------------
Bool PhysicsBehavior::handleBounce(Real oldZ, Real newZ, Real groundZ, Coord3D* bounceForce)
{
	if (getFlag(ALLOW_BOUNCE) && newZ <= groundZ)
	{
		const Real MIN_STIFF = 0.01f;
		const Real MAX_STIFF = 0.99f;
		// ExtraBounciness (OCL debris, a flung SlowDeath body) was stored and saved but never read
		// here, so the -1.0 that fifteen INI entries use to mean "do not bounce" bounced at 0.8
		Real stiffness = TheGlobalData->m_groundStiffness + m_extraBounciness;
		if (stiffness < MIN_STIFF) stiffness = MIN_STIFF;
		if (stiffness > MAX_STIFF) stiffness = MAX_STIFF;

		Real desiredAccelZ = 0.0f;
		Real vz = getVelocity()->z;
		if (oldZ > groundZ && vz < 0.0f)
		{
			desiredAccelZ = fabs(vz) * stiffness;
		}

		bounceForce->x = 0.0f;
		bounceForce->y = 0.0f;
		bounceForce->z = getMass() * desiredAccelZ;

		const Real DAMPING = 0.7f;	// once per impact, which lasts one frame at any rate
		applyYPRDamping(DAMPING);

		if (vz < 0.0f)
		{
			Vector3 zvec = getObject()->getTransformMatrix()->Get_Z_Vector();
			const Real rollAngle = (zvec.Z > 0) ? 0 : PI;
			// don't flip both pitch and roll... we'll "flip" twice.
			const Real pitchAngle = 0;
			Real yawAngle = getObject()->getTransformMatrix()->Get_Z_Rotation();
			setAngles(yawAngle, pitchAngle, rollAngle);
		}

		if(bounceForce->z > 0.0f)
		{
			testStunnedUnitForDestruction();
			return true;
		}
		else
		{
			setAllowBouncing(m_originalAllowBounce);
			return false;
		}
	}
	else
	{
		bounceForce->zero();
		return false;
	}
}

//-------------------------------------------------------------------------------------------------
inline Bool isVerySmall3D(const Coord3D& v)
{
	const Real THRESH = ConvertRetailPerFrameRate(0.01f);
	return (fabs(v.x) < THRESH && fabs(v.y) < THRESH && fabs(v.z) < THRESH);
}

//-------------------------------------------------------------------------------------------------
inline Bool isZero3D(const Coord3D& v)
{
	return v.x == 0.0f && v.y == 0.0f && v.z == 0.0f;
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::setPitchRate(Real pitch) 
{ 
	m_pitchRate = pitch;
	setFlag(HAS_PITCHROLLYAW, (m_pitchRate != 0.0f || m_rollRate != 0.0f || m_yawRate != 0.0f));
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::setRollRate(Real roll) 
{ 
	m_rollRate = roll;
	setFlag(HAS_PITCHROLLYAW, (m_pitchRate != 0.0f || m_rollRate != 0.0f || m_yawRate != 0.0f));
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::setYawRate(Real yaw) 
{ 
	m_yawRate = yaw; 
	setFlag(HAS_PITCHROLLYAW, (m_pitchRate != 0.0f || m_rollRate != 0.0f || m_yawRate != 0.0f));
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::applyYPRDamping(Real factor)
{
	m_pitchRate *= factor;
	m_rollRate *= factor;
	m_yawRate *= factor;
	setFlag(HAS_PITCHROLLYAW, (m_pitchRate != 0.0f || m_rollRate != 0.0f || m_yawRate != 0.0f));
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::setBounceSound(const AudioEventRTS* bounceSound) 
{ 
	if (bounceSound)
	{
		if (m_bounceSound == NULL)
			m_bounceSound = newInstance(DynamicAudioEventRTS);

		m_bounceSound->m_event = *bounceSound; 
	}
	else
	{
		if (m_bounceSound)
		{
			m_bounceSound->deleteInstance();
			m_bounceSound = NULL;
		}
	}
}

//-------------------------------------------------------------------------------------------------
/**
 * Basic rigid body physics using an Euler integrator.
 * @todo Currently, only translations are integrated. Rotations should also be integrated. (MSB)
 */

DECLARE_PERF_TIMER(PhysicsBehavior)
UpdateSleepTime PhysicsBehavior::update()
{
	USE_PERF_TIMER(PhysicsBehavior)

	Object*														obj = getObject();
	const PhysicsBehaviorModuleData*	d = getPhysicsBehaviorModuleData();
	Bool															airborneAtStart = obj->isAboveTerrain();
	Real															activeVelZ = 0;
	Coord3D														bounceForce;
	Bool															gotBounceForce = false;

	DEBUG_ASSERTCRASH(!getFlag(IS_IN_UPDATE), ("impossible"));
	setFlag(IS_IN_UPDATE, true);

	if (!getFlag(UPDATE_EVER_RUN))
	{
		// set the flag so that we don't get bogus "collisions" on the first frame.
		setFlag(WAS_AIRBORNE_LAST_FRAME, airborneAtStart);
	}

	Coord3D prevPos = *obj->getPosition();
	m_prevAccel = m_accel;
	const Real flightFloor = m_flightFloor;		// (G309) for this step
	m_flightFloor = 0.0f;

	if (!obj->isDisabledByType(DISABLED_HELD))
	{
		Matrix3D mtx = *obj->getTransformMatrix();

		const Bool traceDetail = TheReplayTraceOn && replayTraceLookDetail( (UnsignedInt)obj->getID() );
		if( traceDetail )
		{
			replayTrace( "PU0 %u acc %08X %08X %08X vel %08X %08X %08X", (UnsignedInt)obj->getID(),
				traceBits( m_accel.x ), traceBits( m_accel.y ), traceBits( m_accel.z ),
				traceBits( m_vel.x ), traceBits( m_vel.y ), traceBits( m_vel.z ) );
			Real cached = 0.0f;
			const Bool cacheValid = obj->peekHeightAboveTerrainCache( cached );
			const Coord3D *at = obj->getPosition();
			const Real layerZ = TheTerrainLogic->getLayerHeight( at->x, at->y, obj->getLayer() );
			const Real groundZ = TheTerrainLogic->getGroundHeight( at->x, at->y );
			replayTrace( "PH %u cache %d %08X fresh %08X layerz %08X groundz %08X layer %d", (UnsignedInt)obj->getID(),
				(Int)cacheValid, traceBits( cached ), traceBits( at->z - layerZ ), traceBits( layerZ ), traceBits( groundZ ), (Int)obj->getLayer() );
		}
		applyGravitationalForces();
		applyFrictionalForces();
		if( traceDetail )
			replayTrace( "PU1 %u acc %08X %08X %08X", (UnsignedInt)obj->getID(),
				traceBits( m_accel.x ), traceBits( m_accel.y ), traceBits( m_accel.z ) );

		// integrate acceleration into velocity
		m_vel.x += m_accel.x;
		m_vel.y += m_accel.y;
		m_vel.z += m_accel.z;

		// when vel gets tiny, just clamp to zero
		const Real THRESH = ConvertRetailPerFrameRate(0.001f);
		if (fabsf(m_vel.x) < THRESH) m_vel.x = 0.0f;
		if (fabsf(m_vel.y) < THRESH) m_vel.y = 0.0f;
		if (fabsf(m_vel.z) < THRESH) m_vel.z = 0.0f;

		m_velMag = INVALID_VEL_MAG;

		Real oldPosZ = mtx.Get_Z_Translation();

		// integrate velocity into position
		if (obj->testStatus(OBJECT_STATUS_BRAKING)) 
		{
			// Don't update position if the locomotor is braking.
			if (!obj->isKindOf(KINDOF_PROJECTILE))
			{
				// Things other than projectiles don't cheat in z.  jba.
				mtx.Adjust_Z_Translation(m_vel.z);
			}
		}	
		else 
		{
			mtx.Adjust_X_Translation(m_vel.x);
			mtx.Adjust_Y_Translation(m_vel.y);
			mtx.Adjust_Z_Translation(m_vel.z);
		}

		if (_isnan(mtx.Get_X_Translation()) || _isnan(mtx.Get_Y_Translation()) ||
			_isnan(mtx.Get_Z_Translation())) {
			DEBUG_CRASH(("Object position is NAN, deleting."));
			TheGameLogic->destroyObject(obj);
		}

		// Check when to clear the stunned status: at rest, and on the ground unless the locomotor holds
		// the unit off it (a boat, a helicopter), where at rest is all there is.  This was "at rest OR
		// on the ground", tested on last frame's position, so a vehicle shocked where it stood lost the
		// stun on the next frame before it ever left the ground, and anything in the air lost it at the
		// top of its arc where every velocity component passes near zero.  Nothing landed stunned, so
		// the landing checks in testStunnedUnitForDestruction never ran.
		if (getIsStunned())
		{
			const AIUpdateInterface* stunnedAI = obj->getAI();
			Bool heldAloft = stunnedAI != NULL && stunnedAI->getCurLocomotor() != NULL &&
				stunnedAI->getCurLocomotor()->getBehaviorZ() != Z_NO_Z_MOTIVE_FORCE;
			if ( fabs(m_vel.x) < STUN_RELIEF_EPSILON &&
				   fabs(m_vel.y) < STUN_RELIEF_EPSILON &&
				   fabs(m_vel.z) < STUN_RELIEF_EPSILON &&
				   ( heldAloft || obj->isSignificantlyAboveTerrain() == FALSE ) )
			{
				setStunned(false);
				// clear both: a weak shock can come to rest before the landing below swaps flailing for stunned
				getObject()->clearModelConditionFlags( MAKE_MODELCONDITION_MASK2( MODELCONDITION_STUNNED, MODELCONDITION_STUNNED_FLAILING ) );
			}

    }

		if (getFlag(HAS_PITCHROLLYAW))
		{

			/*
				You may be tempted to do something like this:
				
					Real rollAngle = -mtx.Get_X_Rotation();
					Real pitchAngle = mtx.Get_Y_Rotation();
					Real yawAngle = mtx.Get_Z_Rotation();
					// do stuff to angles, then rebuild the mtx with 'em

				You must resist this temptation, because your code will be wrong!

				The problem is that you can't use these calls to later reconstruct 
				the matrix... because doing such a thing is highly order-dependent,
				and furthermore, you'd have to use Euler angles (Not the Get_?_Rotation
				calls) to be able to reconstruct 'em, and that's too slow to do for
				every object every frame.

				The one exception is that it is OK to use Get_Z_Rotation() to get
				the yaw angle.
			*/
			
			// only update the position if we are not HELD
			// (otherwise, slowdeath sinking into ground won't work)
			Real yawRateToUse = m_yawRate * d->m_pitchRollYawFactor;
			Real pitchRateToUse = m_pitchRate * d->m_pitchRollYawFactor;
			Real rollRateToUse = m_rollRate * d->m_pitchRollYawFactor;

			// With a center of mass listing, pitchRate needs to dampen towards straight down/straight up
			Real offset = getCenterOfMassOffset();

			// Magnitude sets initial rate, here we care about sign
			if (offset != 0.0f)
			{
				Vector3 xvec = mtx.Get_X_Vector();
				Real xy = sqrtf(sqr(xvec.X) + sqr(xvec.Y));
				Real pitchAngle = ATan2(xvec.Z, xy);
				Real remainingAngle = (offset > 0) ? ((PI/2) - pitchAngle) : (-(PI/2) + pitchAngle);
				Real s = Sin(remainingAngle);
				pitchRateToUse *= s;
			}

			// update rotation
			/// @todo Rotation should use torques, and integrate just like forces (MSB)
			// note, we DON'T want to Pre-rotate (either inplace or not),
			// since we want to add our mods to the existing matrix.
			mtx.Rotate_X(rollRateToUse);
			mtx.Rotate_Y(pitchRateToUse);
			mtx.Rotate_Z(yawRateToUse);
		}

		// do not allow object to pass through the ground
		Real groundZ = TheTerrainLogic->getLayerHeight(mtx.Get_X_Translation(), mtx.Get_Y_Translation(), obj->getLayer());
		if( obj->getStatusBits().test( OBJECT_STATUS_DECK_HEIGHT_OFFSET ) )
		{
			groundZ += obj->getCarrierDeckHeight(); 
		}
		if( flightFloor > 0.0f )
			keepFlightFloor( mtx, oldPosZ, groundZ, flightFloor );
		if( getFlag( KEEPS_OFF_WALLS ) && obj->getLayer() == LAYER_GROUND )
			groundZ = keepOffWall( mtx, oldPosZ, groundZ );		// (G310)
		if( m_swimDepth > 0.0f )		// (swim)
		{
			Real waterZ = 0.0f;
			if( TheTerrainLogic->isUnderwater( mtx.Get_X_Translation(), mtx.Get_Y_Translation(), &waterZ ) )
				groundZ = __max( groundZ, waterZ - m_swimDepth );
		}
		gotBounceForce = handleBounce(oldPosZ, mtx.Get_Z_Translation(), groundZ, &bounceForce);

		// remember our z-vel prior to doing ground-slam adjustment
		activeVelZ = m_vel.z;
		if (mtx.Get_Z_Translation() <= groundZ)
		{
			// Note - when vehicles are going down a slope, they will maintain a small negative 
			// z velocity as they go down.  So don't slam it to 0 if they aren't slamming into the
			// ground.
			Real dz = groundZ - mtx.Get_Z_Translation();  // Our excess z velocity.
			m_vel.z += dz;							// Remove the excess z velocity.
			if (m_vel.z > 0.0f)
				m_vel.z = 0.0f;	

			m_velMag = INVALID_VEL_MAG;
			
			mtx.Set_Z_Translation(groundZ);

			// this flag is ALWAYS cleared once we hit the ground.
			setFlag(ALLOW_TO_FALL, false);

			// When a stunned object hits the ground the first time, chage it's model state from stunned flailing to just stunned.
			if (getFlag(IS_STUNNED))
			{
				obj->clearModelConditionState(MODELCONDITION_STUNNED_FLAILING);
				obj->setModelConditionState(MODELCONDITION_STUNNED);
			}
		}
		else if (mtx.Get_Z_Translation() > groundZ) 
		{
			if (getFlag(IS_IN_FREEFALL))
			{
				obj->setDisabled(DISABLED_FREEFALL);
				obj->setModelConditionState(MODELCONDITION_FREEFALL);
			}
			else if (getFlag(STICK_TO_GROUND) && !getFlag(ALLOW_TO_FALL)) 
			{
				mtx.Set_Z_Translation(groundZ);
			}
		}

		if (gotBounceForce)
		{
			// Right the object after the bounce since the pitch and roll may have been affected
			Real yawAngle = getObject()->getTransformMatrix()->Get_Z_Rotation();
			setAngles(yawAngle, 0.0f, 0.0f);

			// Set the translation of the after bounce matrix to the one calculated above
			Matrix3D afterBounceMatrix = *getObject()->getTransformMatrix();
			afterBounceMatrix.Set_Translation(mtx.Get_Translation());

			// Set the result of the after bounce matrix as the object's final matrix
			obj->setTransformMatrix(&afterBounceMatrix);
		}
		else 
		{
			obj->setTransformMatrix(&mtx);
		}
	} // if not held

	// reset the acceleration for accumulation next frame
	m_accel.zero();

	// clear overlap object, which will be set by PhysicsCollide later
	m_previousOverlap = m_currentOverlap;
	m_currentOverlap = INVALID_ID;

	if (gotBounceForce && getFlag(ALLOW_BOUNCE))
	{
		applyForce(&bounceForce);
	}

	Bool airborneAtEnd = obj->isAboveTerrain();

	// it's not good enough to check for airborne being different between 
	// the start and end of this func... we have to compare since last frame,
	// since (if we're held by a parachute, for instance) we might have been 
	// moved by other bits of code!
	if (getFlag(WAS_AIRBORNE_LAST_FRAME) && !airborneAtEnd && !getFlag(IMMUNE_TO_FALLING_DAMAGE))
	{
		doBounceSound(prevPos);
		TheGameClient->splashInWater(obj->getPosition(), obj->getGeometryInfo().getBoundingCircleRadius());

		// the normal always points straight down, though we could
		// get the alignWithTerrain() normal if it proves interesting
		Coord3D normal;
		normal.x = normal.y = 0.0f;
		normal.z = -1.0f;
		obj->onCollide(NULL, obj->getPosition(), &normal);

		//
		// don't bother trying to remember how far we've fallen; instead,
		// we back-calc it from our speed & gravity... v = sqrt(2*g*h).
		// (note that m_minFallSpeedForDamage is always POSITIVE.)
		//
		// also note: since projectiles are immune to falling damage, don't
		// even bother doing this check here.
		//
		Real netSpeed = -activeVelZ - d->m_minFallSpeedForDamage;
		
		if (netSpeed > 0.0f && m_pui == NULL)
		{
			// only apply force if it's a pretty steep fall, so that things
			// going down hills don't injure themselves (unless the hill is really steep)
			const Real MIN_ANGLE_TAN = 3.0f;	//	roughly 71 degrees
			const Real TINY_DELTA = ConvertRetailPerFrameRate(0.01f);
			if ((fabs(m_vel.x) <= TINY_DELTA || fabs(activeVelZ / m_vel.x) >= MIN_ANGLE_TAN) &&
				(fabs(m_vel.y) <= TINY_DELTA || fabs(activeVelZ / m_vel.y) >= MIN_ANGLE_TAN))
			{
				// the damage factors were tuned against the speed per retail frame
				Real damageAmt = netSpeed * LOGICFRAMES_PER_RETAIL_FRAME * getMass() * d->m_fallHeightDamageFactor;

				DamageInfo damageInfo;
				damageInfo.in.m_damageType = DAMAGE_FALLING;
				damageInfo.in.m_deathType = DEATH_SPLATTED;	
				damageInfo.in.m_sourceID = obj->getID();
				damageInfo.in.m_amount = damageAmt;	
        damageInfo.in.m_shockWaveAmount = 0.0f;
				obj->attemptDamage( &damageInfo );
				//DEBUG_LOG(("Dealing %f (%f %f) points of falling damage to %s!\n",damageAmt,damageInfo.out.m_actualDamageDealt, damageInfo.out.m_actualDamageClipped,obj->getTemplate()->getName().str()));

				// if this killed us, add SPLATTED to get a cool death.
				if (obj->isEffectivelyDead())
				{
					obj->setModelConditionState(MODELCONDITION_SPLATTED);
				}
			}
		}
	}

	if (!airborneAtEnd)
	{
		// just in case.
		setFlag(IS_IN_FREEFALL, false);
		if (obj->isDisabledByType(DISABLED_FREEFALL))
			obj->clearDisabled(DISABLED_FREEFALL);
		obj->clearModelConditionState(MODELCONDITION_FREEFALL);
	}


	// If we are effectively dead, we shouldn't recall kill.
	if (d->m_killWhenRestingOnGround && !airborneAtEnd && isVerySmall3D(m_vel))
	{
		if( !obj->isKindOf( KINDOF_DRONE ) || obj->isEffectivelyDead() || obj->isDisabledByType( DISABLED_UNMANNED ) )
		{
			//Must be one of the following cases in order to splat:
			//1) Not a drone
			//2) Dead drone
			//3) Unmanned drone
			obj->kill();
		}
	}

	setFlag(UPDATE_EVER_RUN, true);
	setFlag(WAS_AIRBORNE_LAST_FRAME, airborneAtEnd);

	setFlag(IS_IN_UPDATE, false);
	return calcSleepTime();
}

//-------------------------------------------------------------------------------------------------
/** (G139, rules generation 44) update() above for a body that is driven, flies, turns over or lies still: not one that meets the
	* ground to bounce, is stunned or falls freely, nor one that lands on this step or dies of coming to rest.  All those are told
	* before anything is kept, everything is put back, and the logic thread updates them as ever ('left.what' then says why, for the
	* log).  A battle's thrown pieces, a thousand of them, spend most of their short life in the air (G145).  What this
	* writes is this module, its object's place and its drawable's; 'left' tells what the move means to anything else.  The same
	* arithmetic in the same order as update(). */
Bool PhysicsBehavior::updateOnHelper( MoveLeft &left, const Thing::Place *before )
{
	Object *obj = getObject();
	if( !getFlag( UPDATE_EVER_RUN ) || getFlag( IS_IN_UPDATE ) || m_swimDepth > 0.0f )		// (swim) a swimmer is the logic thread's
	{
		left.what = MoveLeft::NOT_YET;
		return FALSE;
	}
	const Drawable *draw = obj->getDrawable();
	if( getFlag( IS_IN_FREEFALL ) || getFlag( IS_STUNNED ) || obj->isDisabledByType( DISABLED_FREEFALL )
			|| ( draw && draw->getModelConditionFlags().test( MODELCONDITION_FREEFALL ) ) )
	{
		left.what = MoveLeft::FALLS;
		return FALSE;
	}
	const PhysicsBehaviorModuleData *d = getPhysicsBehaviorModuleData();

	const Coord3D accelBefore = m_accel, prevAccelBefore = m_prevAccel, velBefore = m_vel;
	const Real velMagBefore = m_velMag;
	const Real yawBefore = m_yawRate, pitchBefore = m_pitchRate, rollBefore = m_rollRate;
	const Int flagsBefore = m_flags;
	Thing::Place placeBefore;
	obj->takePlace( placeBefore );

	setFlag( IS_IN_UPDATE, true );
	m_prevAccel = m_accel;

	Bool plain = TRUE;
	left.what = MoveLeft::NOT_YET;
	/* (G166, rules generation 50) A thrown piece that meets the ground is stepped here too: nearly five hundred a tick in a big
		 battle bounce, or lie on the ground and are pressed into it by their weight, and three hundred come down.  Setting it
		 upright and moving it are told as one move.  One that makes a sound or a splash, that is hurt by the fall or that anything
		 else is told of when it lands stays the logic thread's. */
	const Bool bounces = TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G164;
	Bool gotBounceForce = FALSE;
	Coord3D bounceForce;
	Real activeVelZ = 0.0f;
	const Bool moves = !obj->isDisabledByType( DISABLED_HELD );
	if( moves )
	{
		Matrix3D mtx = *obj->getTransformMatrix();
		const Real oldPosZ = mtx.Get_Z_Translation();
		applyGravitationalForces();
		applyFrictionalForces();

		m_vel.x += m_accel.x;
		m_vel.y += m_accel.y;
		m_vel.z += m_accel.z;
		const Real THRESH = ConvertRetailPerFrameRate(0.001f);
		if (fabsf(m_vel.x) < THRESH) m_vel.x = 0.0f;
		if (fabsf(m_vel.y) < THRESH) m_vel.y = 0.0f;
		if (fabsf(m_vel.z) < THRESH) m_vel.z = 0.0f;
		m_velMag = INVALID_VEL_MAG;

		if (obj->testStatus(OBJECT_STATUS_BRAKING))
		{
			if (!obj->isKindOf(KINDOF_PROJECTILE))
				mtx.Adjust_Z_Translation(m_vel.z);
		}
		else
		{
			mtx.Adjust_X_Translation(m_vel.x);
			mtx.Adjust_Y_Translation(m_vel.y);
			mtx.Adjust_Z_Translation(m_vel.z);
		}
		if (_isnan(mtx.Get_X_Translation()) || _isnan(mtx.Get_Y_Translation()) || _isnan(mtx.Get_Z_Translation()))
			plain = FALSE;
		else
		{
			if (getFlag(HAS_PITCHROLLYAW))
			{
				// what a blast gave it, dying down for half a minute (update() says why it is done this way)
				const Real yawRateToUse = m_yawRate * d->m_pitchRollYawFactor;
				Real pitchRateToUse = m_pitchRate * d->m_pitchRollYawFactor;
				const Real rollRateToUse = m_rollRate * d->m_pitchRollYawFactor;
				const Real offset = getCenterOfMassOffset();
				if (offset != 0.0f)
				{
					Vector3 xvec = mtx.Get_X_Vector();
					Real xy = sqrtf(sqr(xvec.X) + sqr(xvec.Y));
					Real pitchAngle = ATan2(xvec.Z, xy);
					Real remainingAngle = (offset > 0) ? ((PI/2) - pitchAngle) : (-(PI/2) + pitchAngle);
					Real s = Sin(remainingAngle);
					pitchRateToUse *= s;
				}
				mtx.Rotate_X(rollRateToUse);
				mtx.Rotate_Y(pitchRateToUse);
				mtx.Rotate_Z(yawRateToUse);
			}
			Real groundZ = TheTerrainLogic->getLayerHeight(mtx.Get_X_Translation(), mtx.Get_Y_Translation(), obj->getLayer());
			if( obj->getStatusBits().test( OBJECT_STATUS_DECK_HEIGHT_OFFSET ) )
				groundZ += obj->getCarrierDeckHeight();
			if( m_flightFloor > 0.0f )		// (G309)
				keepFlightFloor( mtx, oldPosZ, groundZ, m_flightFloor );
			if( getFlag( KEEPS_OFF_WALLS ) && obj->getLayer() == LAYER_GROUND )
				groundZ = keepOffWall( mtx, oldPosZ, groundZ );		// (G310)
			if (mtx.Get_Z_Translation() <= groundZ && getFlag( ALLOW_BOUNCE ) && !bounces)
			{
				plain = FALSE;		// it meets the ground: handleBounce is the logic thread's
				left.what = MoveLeft::BOUNCES;
			}
			else if (mtx.Get_Z_Translation() <= groundZ)
			{
				if( getFlag( ALLOW_BOUNCE ) )
				{
					const Bool wasUntold = Object::friend_moveUntold( TRUE );
					gotBounceForce = handleBounce( oldPosZ, mtx.Get_Z_Translation(), groundZ, &bounceForce );
					if( gotBounceForce )
						setAngles( obj->getTransformMatrix()->Get_Z_Rotation(), 0.0f, 0.0f );		// upright again after the bounce
					Object::friend_moveUntold( wasUntold );
				}
				activeVelZ = m_vel.z;
				Real dz = groundZ - mtx.Get_Z_Translation();
				m_vel.z += dz;
				if (m_vel.z > 0.0f)
					m_vel.z = 0.0f;
				m_velMag = INVALID_VEL_MAG;
				mtx.Set_Z_Translation(groundZ);
				setFlag(ALLOW_TO_FALL, false);
			}
			else if (getFlag(STICK_TO_GROUND) && !getFlag(ALLOW_TO_FALL))
				mtx.Set_Z_Translation(groundZ);
			if( plain && gotBounceForce )
			{
				Matrix3D afterBounceMatrix = *obj->getTransformMatrix();
				afterBounceMatrix.Set_Translation( mtx.Get_Translation() );
				obj->setTransformUntold( &afterBounceMatrix );
			}
			else if( plain )
				obj->setTransformUntold( &mtx );
		}
	}

	Bool airborneAtEnd = FALSE;
	if( plain )
	{
		airborneAtEnd = obj->isAboveTerrain();
		Bool lands = !airborneAtEnd && getFlag( WAS_AIRBORNE_LAST_FRAME ) && !getFlag( IMMUNE_TO_FALLING_DAMAGE );
		if( lands && bounces && m_bounceSound == NULL && m_pui == NULL && -activeVelZ - d->m_minFallSpeedForDamage <= 0.0f
				&& obj->getContainedBy() == NULL && obj->collidesOnlyBy( this )
				&& !TheTerrainLogic->isUnderwater( obj->getPosition()->x, obj->getPosition()->y ) )
			lands = FALSE;		// (G166) and nobody hears of it
		Bool rests = !airborneAtEnd && d->m_killWhenRestingOnGround && isVerySmall3D( m_vel );
		if( rests && bounces && obj->getBodyModule() != NULL && obj->getBodyModule()->isKilledAlready() )
			rests = FALSE;		// (G166) it was killed for that when it came to rest: the hundreds that lie there were killed again on every tick
		if( lands || rests )
		{
			plain = FALSE;		// it lands, or lies still where that is the end of it
			left.what = MoveLeft::LANDS;
		}
	}
	if( !plain )
	{
		m_yawRate = yawBefore;
		m_pitchRate = pitchBefore;
		m_rollRate = rollBefore;
		m_accel = accelBefore;
		m_prevAccel = prevAccelBefore;
		m_vel = velBefore;
		m_velMag = velMagBefore;
		m_flags = flagsBefore;
		obj->putPlace( placeBefore );
		return FALSE;
	}

	m_accel.zero();
	m_flightFloor = 0.0f;
	m_previousOverlap = m_currentOverlap;
	m_currentOverlap = INVALID_ID;
	if( gotBounceForce && getFlag( ALLOW_BOUNCE ) )
		applyForce( &bounceForce );
	setFlag( WAS_AIRBORNE_LAST_FRAME, airborneAtEnd );
	setFlag( IS_IN_UPDATE, false );
	left.what = MoveLeft::DONE;
	if( moves )
		obj->moveOnHelper( before ? *before : placeBefore, left );		// (G163) the driving's step and this one are told as one move
	if( calcSleepTime() != UPDATE_SLEEP_NONE )
		left.what |= MoveLeft::SLEEPS;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
UpdateSleepTime PhysicsBehavior::calcSleepTime() const
{
#ifdef SLEEPY_PHYSICS
	if (getFlag(SINKS_FOR_GOOD))
		return UPDATE_SLEEP_FOREVER;
	if (isZero3D(m_vel) 
			&& isZero3D(m_accel)
			&& !getFlag(HAS_PITCHROLLYAW)
			&& !isMotive()
			&& (getObject()->getLayer() == LAYER_GROUND && !getObject()->isAboveTerrain())
			&& getCurrentOverlap() == INVALID_ID
			&& getPreviousOverlap() == INVALID_ID
			&& getFlag(UPDATE_EVER_RUN))
	{
		return UPDATE_SLEEP_FOREVER;
	}
	else
#endif
	{
		return UPDATE_SLEEP_NONE;
	}
}

//-------------------------------------------------------------------------------------------------
Real PhysicsBehavior::getVelocityMagnitude() const
{
	if (m_velMag == INVALID_VEL_MAG)
	{
		m_velMag = (Real)sqrtf( sqr(m_vel.x) + sqr(m_vel.y) + sqr(m_vel.z) );
	}
	return m_velMag;
}

//-------------------------------------------------------------------------------------------------
/**
 * Return the current velocity magnitude in the forward direction.  
 * If velocity is opposite facing vector, the returned value will be negative.
 */
Real PhysicsBehavior::getForwardSpeed2D() const
{
	// 2026-11-20: EA's measure again, for everything that moves. It reads 0.707 of the true
	// speed at 45 degrees, so soldiers, helicopters, jets and missiles cross the map diagonally up to
	// 1.41 times faster, as they did in Zero Hour. Reforged had kept that for tanks and cars only.
	return calcRetailForwardSpeed( m_vel, *getObject()->getUnitDirectionVector2D() );
}

//-------------------------------------------------------------------------------------------------
Real PhysicsBehavior::getRetailForwardSpeed2D() const
{
	return calcRetailForwardSpeed( m_vel, *getObject()->getUnitDirectionVector2D() );
}

//-------------------------------------------------------------------------------------------------
/**
 * Return the current velocity magnitude in the forward direction.  
 * If velocity is opposite facing vector, the returned value will be negative.
 */
Real PhysicsBehavior::getForwardSpeed3D() const
{
	// 2026-11-20: EA's measure, as getForwardSpeed2D above
	Vector3 dir = getObject()->getTransformMatrix()->Get_X_Vector();
	Real vx = m_vel.x * dir.X;
	Real vy = m_vel.y * dir.Y;
	Real vz = m_vel.z * dir.Z;
	Real speed = (Real)sqrtf( vx*vx + vy*vy + vz*vz );
	return (vx + vy + vz >= 0.0f) ? speed : -speed;
}

//-------------------------------------------------------------------------------------------------
Bool PhysicsBehavior::isCurrentlyOverlapped(Object *obj) const
{ 
	return obj != NULL && obj->getID() == m_currentOverlap;
}

//-------------------------------------------------------------------------------------------------
Bool PhysicsBehavior::wasPreviouslyOverlapped(Object *obj) const
{ 
	return obj != NULL && obj->getID() == m_previousOverlap;
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::scrubVelocityZ( Real desiredVelocity ) 
{ 	 
	if (fabs(desiredVelocity) < ConvertRetailPerFrameRate(0.001f))
	{
		m_vel.z = 0; 
	} 
	else 
	{
		if ((desiredVelocity < 0 && m_vel.z < desiredVelocity) || (desiredVelocity > 0 && m_vel.z > desiredVelocity)) 
		{
			m_vel.z = desiredVelocity;
		}
	}
	m_velMag = INVALID_VEL_MAG;
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::scrubVelocity2D( Real desiredVelocity ) 
{ 	 
	if (desiredVelocity < ConvertRetailPerFrameRate(0.001f))
	{
		m_vel.x = 0; 
		m_vel.y = 0;
	} 
	else 
	{
		Real curVelocity = sqrtf(m_vel.x*m_vel.x + m_vel.y*m_vel.y);
		if (desiredVelocity > curVelocity) 
		{
			return;
		}
		desiredVelocity /= curVelocity;
		m_vel.x *= desiredVelocity;
		m_vel.y *= desiredVelocity;	 
	}
	m_velMag = INVALID_VEL_MAG;
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::addOverlap(Object *obj) 
{ 
	if (obj && !isCurrentlyOverlapped(obj))
	{
		m_currentOverlap = obj->getID();
	}
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::transferVelocityTo(PhysicsBehavior* that) const
{
	if (that != NULL)
		that->m_vel.add(&m_vel);
	that->m_velMag = INVALID_VEL_MAG;
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::addVelocityTo( const Coord3D *vel) 
{
	if (vel != NULL)
		m_vel.add( vel );
	// as applyForce does: the cached magnitude is stale, and a sleeping body has to wake to move
	m_velMag = INVALID_VEL_MAG;
#ifdef SLEEPY_PHYSICS
	if (!getFlag(IS_IN_UPDATE))
		setWakeFrame(getObject(), UPDATE_SLEEP_NONE);
#endif
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::setAngles( Real yaw, Real pitch, Real roll )
{
	const Coord3D* pos = getObject()->getPosition();

	Matrix3D xfrm;
	xfrm.Make_Identity();
	xfrm.Translate( pos->x, pos->y, pos->z );
	// here we DO want to use in-place-etc, cuz we're not adding to any existing rot/etc
	xfrm.In_Place_Pre_Rotate_X( -roll );
	xfrm.In_Place_Pre_Rotate_Y( pitch );
	xfrm.In_Place_Pre_Rotate_Z( yaw );
	getObject()->setTransformMatrix( &xfrm );
}

//-------------------------------------------------------------------------------------------------
Real PhysicsBehavior::getMass() const 
{
	Real mass = m_mass;
	ContainModuleInterface* contain = getObject()->getContain();
	if (contain)
		mass += contain->getContainedItemsMass();
	return mass;
}

//-----------------------------------------------------------------------------
inline Real calcDistSqr(const Coord3D& a, const Coord3D& b)
{
	return sqr(a.x - b.x) + sqr(a.y - b.y) + sqr(a.z - b.z);
}

//-------------------------------------------------------------------------------------------------
void PhysicsBehavior::doBounceSound(const Coord3D& prevPos)
{
	if (!m_bounceSound)
		return;

	const Real NORMAL_VEL_Z	= ConvertRetailPerFrameRate(0.25f);
	const Real NORMAL_MASS	= 50.0f;

	// get the per-unit sound for the collision which was stuffed in on Object creation.
	AudioEventRTS collisionSound = m_bounceSound->m_event;

//Real vel = fabs(getVelocity()->z);
// can't use velocity, because it's already been updated this frame, and will be zero... (srj)
	Real vel = fabs(prevPos.z - getObject()->getPosition()->z);

	Real mass = fabs(getMass());
	if (vel > NORMAL_VEL_Z) {
		vel = NORMAL_VEL_Z;
	}

	if (mass > NORMAL_MASS) {
		mass = NORMAL_MASS;
	}

	if (vel < 0) {
		vel = 0;
	}

	if (mass < 0) {
		mass = 0;
	}

	// this was fenced behind FIX_AUDIO, which is never defined, so every bounce played at full
	// volume no matter how light or slow the thing was. vel and mass are clamped to
	// [0,NORMAL_*] above, so MuLaw stays in [-1,1] and the scale lands in [0.25,1] per term.
	Real volAdjust = NormalizeToRange(MuLaw(vel, NORMAL_VEL_Z, 500), -1, 1, 0.25, 1.0);
	volAdjust *= NormalizeToRange(MuLaw(mass, NORMAL_MASS, 500), -1, 1, 0.25, 1.0);
	collisionSound.setVolume(volAdjust);
	collisionSound.setObjectID(getObject()->getID());
	TheAudio->addAudioEvent(&collisionSound);
}

//-------------------------------------------------------------------------------------------------
/** 
 * Resolve the collision between getObject() and other by computing
 * the amount the objects have overlapd, and applying proportional forces to 
 * push them apart.
 * Note that this call only applies forces to our object, not to "other".  Since the
 * forces should be equal and opposite, this could be optimized.
 * @todo Make this work properly for non-cylindrical objects (MSB)
 * @todo Physics collision resolution is 2D - should it be 3D? (MSB)
 */
//DECLARE_PERF_TIMER(PhysicsBehavioronCollide)
void PhysicsBehavior::onCollide( Object *other, const Coord3D *loc, const Coord3D *normal )
{
	//USE_PERF_TIMER(PhysicsBehavioronCollide)
	if (m_pui != NULL)
	{
		// projectiles always get a chance to handle their own collisions, and not go thru here
		if (m_pui->projectileHandleCollision(other))
			return;
	}

	Object *obj = getObject();

	Object* objContainedBy = obj->getContainedBy();

	// Note that other == null means "collide with ground"
	if (other == NULL)
	{
		// if we are in a container, tell the container we collided with the ground.
		// (handy for parachutes.)
		if (objContainedBy)
		{
			objContainedBy->onCollide(other, loc, normal);
		}
		return;
	}

	// if we are containing this object, ignore collisions with it.
	Object* otherContainedBy = other->getContainedBy();
	if (otherContainedBy == obj || objContainedBy == other)
	{
		return;
	}

	// if we're both on parachutes, we never collide with each other.
	/// @todo srj -- ugh, an awful hack for paradrop problems. fix someday.
	if (obj->testStatus(OBJECT_STATUS_PARACHUTING) && other->testStatus(OBJECT_STATUS_PARACHUTING))
	{
		return;
	}

	// ignore collisions with our "ignore" thingie, if any (and vice versa)
	AIUpdateInterface* ai = obj->getAIUpdateInterface();
	if (ai != NULL  && ai->getIgnoredObstacleID() == other->getID())
	{
/// @todo srj -- what the hell is this code doing here? ack!
		//Before we return, check for a very special case of an infantry colliding with an unmanned vehicle.
		//If this is the case, it'll become its new pilot!
		if( obj->isKindOf( KINDOF_INFANTRY ) && other->isDisabledByType( DISABLED_UNMANNED ) )
		{
			//This is in fact the case, and we are doing it here because it applies to all infantry in any unmanned vehicle.
			//This could be done via a special/new module, but doing it here doesn't require a new module update to every infantry.
			other->takeOverUnmanned( obj );
		}
		return;
	}

	AIUpdateInterface* aiOther = other->getAIUpdateInterface();
	if (aiOther != NULL  && aiOther->getIgnoredObstacleID() == obj->getID())
	{
		return;
	}

	//
	// A builder walks through anything that is still going up - the pathfinder routes it straight
	// over half-built structures (Pathfinder::validMovementPosition), and without this the bounce
	// off an immobile object below would shove it back out of the path it was given.  Both
	// directions, because the collision is reported to each side separately.
	//
	// (G34c) its own player's, as the pathfinder has it now (Pathfinder::builderMayCross)
	if (ai != NULL && ai->getDozerAIInterface() != NULL &&
			other->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) &&
			other->getControllingPlayer() == obj->getControllingPlayer())
	{
		return;
	}
	if (aiOther != NULL && aiOther->getDozerAIInterface() != NULL &&
			obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) &&
			obj->getControllingPlayer() == other->getControllingPlayer())
	{
		return;
	}

	if (isIgnoringCollisionsWith(other->getID()))
	{
		return;
	}

	Bool immobile = obj->isKindOf( KINDOF_IMMOBILE );
	Bool otherImmobile = other->isKindOf( KINDOF_IMMOBILE );

	PhysicsBehavior* otherPhysics = other->getPhysics();
	if (otherPhysics)
	{
		if (otherPhysics->isIgnoringCollisionsWith(obj->getID()))
		{
			return;
		}
	}
	else
	{
		// if the object we have collided with has no physics, it is insubstantial
		// (exception: if it's immobile.)
		if (!otherImmobile)
		{
			return;
		}
	}


	if (checkForOverlapCollision(other))
	{
		// we should overlap them, rather than bounce them, so punt here.
		// (note that we do this prior to checking for Physics update,
		// because Overlap doesn't require 'other' to have Physics...)
		return;
	}

	Real mass = getMass();
	if (immobile)
		mass = 999999.0f;

	if (ai) 
	{
		// AI objects move under their own initiative, not by getting bounced.  jba.
		// unless they are dead & colliding with something immobile. (srj)
		// or parachuting and colliding with something immobile. (srj)
		if (!((obj->isEffectivelyDead() || obj->testStatus(OBJECT_STATUS_PARACHUTING)) && otherImmobile))
		{
			Bool doForce = ai->processCollision(this, other);
			if (!doForce) 
				return;
		}

	}

	Coord3D usCenter, themCenter;
	obj->getGeometryInfo().getCenterPosition(*obj->getPosition(), usCenter);
	other->getGeometryInfo().getCenterPosition(*other->getPosition(), themCenter);

	Coord3D delta;
	delta.x = themCenter.x - usCenter.x;
	delta.y = themCenter.y - usCenter.y;
	delta.z = themCenter.z - usCenter.z;

	Real distSqr, usRadius, themRadius;
	if (obj->isAboveTerrain())
	{
		// do 3d testing.
		usRadius = obj->getGeometryInfo().getBoundingSphereRadius();
		themRadius = other->getGeometryInfo().getBoundingSphereRadius();
		distSqr = sqr(delta.x) + sqr(delta.y) + sqr(delta.z);
	}
	else
	{
		// do 2d testing.
		usRadius = obj->getGeometryInfo().getBoundingCircleRadius();
		themRadius = other->getGeometryInfo().getBoundingCircleRadius();
		distSqr = sqr(delta.x) + sqr(delta.y);
		delta.z = 0;
	}

	if (distSqr > sqr(usRadius + themRadius))
	{
		// We don't overlap at all.  How did we get here?
		return;
	}
	
	
	m_lastCollidee = other->getID();

	Real dist = sqrtf(distSqr);
	Real overlap = usRadius + themRadius - dist;

	// if objects are coincident, dist is zero, so force would be infinite -- clearly
	// not what we want. so just cap it here for now. (srj)
	if (dist < 1.0f)
		dist = 1.0f;

	if (getAllowCollideForce())
	{
		Real factor;
		Coord3D force;
		if (otherImmobile && !obj->isDestroyed())
		{
			if (obj->testStatus(OBJECT_STATUS_PARACHUTING))
			{
				// don't let us intersect buildings. cheat. applying a force won't work
				// cuz we are usually braking. jam it.
				Object* objToBounce = obj;
				while (objToBounce->getContainedBy() != NULL)
					objToBounce = objToBounce->getContainedBy();
				
				Real bounceOutDist = usRadius * ConvertRetailPerFrameRate(0.1f);	// every frame it touches
				Coord3D tmp = *objToBounce->getPosition();
				tmp.x -= bounceOutDist * delta.x / dist;
				tmp.y -= bounceOutDist * delta.y / dist;
				objToBounce->setPosition(&tmp);

				objToBounce->getPhysics()->scrubVelocity2D(0);
				return;
			}

			// if other is immobile, we must apply enough force to at least stop our motion,
			// and preferably negate it, otherwise we will pass thru the object. so cheat,
			// and act like we're bouncing off the ground.

			const Real MIN_STIFF = 0.01f;
			const Real MAX_STIFF = 0.99f;
			Real stiffness = TheGlobalData->m_structureStiffness;
			if (stiffness < MIN_STIFF) stiffness = MIN_STIFF;
			if (stiffness > MAX_STIFF) stiffness = MAX_STIFF;
			// huh huh, he said "stiff"
			
			Real mag = getVelocityMagnitude();
			const Real MINBOUNCESPEED = 1.0f/(LOGICFRAMES_PER_SECOND*5.0f);
			if (mag < MINBOUNCESPEED) 
				mag = MINBOUNCESPEED;
			factor = -mag * getMass() * stiffness;
			
			// if we are moving down, we may want to blow ourselves into smithereens....
			// (not a wreck SlowDeathBehavior tossed: its hull and its blast wait for where it lands)
			if (delta.z < 0.0f && !getFlag(NO_STRUCTURE_CRASH) &&
					obj->getPosition()->z >= TheGlobalData->m_defaultStructureRubbleHeight)
			{
				if (other->isKindOf(KINDOF_STRUCTURE))
				{
					// fall into a building. if a vehicle, blow up. then destroy ourself (not die), regardless.
					if (obj->isKindOf(KINDOF_VEHICLE))
					{
						/* The crash weapon used to be fired where the vehicle landed, which gave it the
							 weapon's whole blast radius: everything parked near the building took the hit as
							 well.  A vehicle falling on a building damages that building.  Same numbers, same
							 fire effect, one target. */
						const WeaponTemplate *crashWeapon =
							getPhysicsBehaviorModuleData()->m_vehicleCrashesIntoBuildingWeaponTemplate;
						if (crashWeapon != NULL)
						{
							WeaponBonus nullBonus;

							DamageInfo damageInfo;
							damageInfo.in.m_damageType = crashWeapon->getDamageType();
							damageInfo.in.m_deathType = crashWeapon->getDeathType();
							damageInfo.in.m_sourceID = obj->getID();
							damageInfo.in.m_sourcePlayerMask =
								obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerMask() : 0;
							damageInfo.in.m_amount = crashWeapon->getPrimaryDamage( nullBonus );

							other->attemptDamage( &damageInfo );
							FXList::doFXObj( crashWeapon->getFireFX( obj->getVeterancyLevel() ), obj );
						}
					}
					TheGameLogic->destroyObject(obj);
					return;
				}
				else
				{
					// fall into a nonbuilding -- whatever. if we're a vehicle, quietly do a little damage.
					if (obj->isKindOf(KINDOF_VEHICLE))
					{
						// this used to fire a temp weapon at the crash site, which hits everything in the
						// weapon's radius - and the collision is re-evaluated for every object in the pile,
						// so a vehicle landing among five units damaged all five, five times over.  Damage
						// the thing actually collided with, once.  It still repeats every frame of contact,
						// so each frame deals a retail frame's share; the effect plays on retail frames only.
						const WeaponTemplate *weaponTemplate = getPhysicsBehaviorModuleData()->m_vehicleCrashesIntoNonBuildingWeaponTemplate;
						if (weaponTemplate)
						{
							WeaponBonus nullBonus;

							DamageInfo damageInfo;
							damageInfo.in.m_damageType = weaponTemplate->getDamageType();
							damageInfo.in.m_deathType = weaponTemplate->getDeathType();
							damageInfo.in.m_sourceID = obj->getID();
							damageInfo.in.m_sourcePlayerMask = obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerMask() : 0;
							damageInfo.in.m_amount = weaponTemplate->getPrimaryDamage(nullBonus) / LOGICFRAMES_PER_RETAIL_FRAME;

							other->attemptDamage(&damageInfo);
							if (TheGameLogic->getFrame() % LOGICFRAMES_PER_RETAIL_FRAME == 0)
								FXList::doFXObj(weaponTemplate->getFireFX(obj->getVeterancyLevel()), obj);
						}
					}
				}
			}

			// nuke the velocity. why? very simple: we want to ignore the previous vel in favor of
			// this. in theory, we could be clever and calculate the right force to apply to achieve this,
			// but then if we were still colliding next frame, we'd get a sudden 'aceleration' of bounce
			// that would look freakish. so cheat.
			m_vel.x = 0;
			m_vel.y = 0;	 
			m_vel.z = 0;	 
			m_velMag = INVALID_VEL_MAG;
		}
		else
		{
			if (overlap > 5.0f)
				overlap = 5.0f;
			factor = -ConvertRetailPerFrameSquared(overlap);	// a spring, pushing every frame they overlap
		}

		force.x = factor * delta.x / dist;
		force.y = factor * delta.y / dist;
		force.z = factor * delta.z / dist;	// will be zero for 2d case.
		DEBUG_ASSERTCRASH(!(_isnan(force.x) || _isnan(force.y) || _isnan(force.z)), ("PhysicsBehavior::onCollide force NAN!\n"));

		applyForce( &force );
	}
}

//-------------------------------------------------------------------------------------------------
static Bool perpsLogicallyEqual( Real perpOne, Real perpTwo )
{
	// Equality with a wiggle fudge.
  const Real PERP_RANGE = 0.15f;
	return fabs( perpOne - perpTwo ) <= PERP_RANGE;
}

//-------------------------------------------------------------------------------------------------
/** Do the collision
 *  Cases:
 *  * The crusheeOther is !OVERLAPPABLE or !CRUSHABLE.								Result: return false
 *  * The crusherMe is !CRUSHER.																			Result: return false
 *  * crusher is CRUSHER, crushee is CRUSHABLE but allied.						Result: return false
 *  * crusher is CRUSHER, crushee is OVERLAPPABLE but not CRUSHABLE.  Result: return false
 *  * crushee has no PhysicsBehavior.																	Result: return false
 *  * crusher is CRUSHER, crushee is CRUSHABLE, but is too hard.			Result: return false
 *  * crusher is CRUSHER, crushee is CRUSHABLE, hardness ok.					Result: crush, return true
 *
 * Return true if we want to skip having physics push us apart // LORENZEN
 */
//-------------------------------------------------------------------------------------------------
Bool PhysicsBehavior::checkForOverlapCollision(Object *other)
{
	//This is the most Supreme Truth... that unless I am moving right now, I may not crush anyhing!
	if ( isVerySmall3D( *getVelocity() ) )
		return false;


  Object* crusherMe = getObject();
  Object* crusheeOther = other;

	//Determine if we can crush the other object.
	Bool selfCrushingOther = crusherMe->canCrushOrSquish( crusheeOther, TEST_CRUSH_ONLY );
	Bool selfBeingCrushed = crusheeOther->canCrushOrSquish( crusherMe, TEST_CRUSH_ONLY );

	if( selfCrushingOther && selfBeingCrushed )
	{
		//Is it possible to crush and be crushed at the same time?
		DEBUG_CRASH( ("%s (Crusher:%d, Crushable:%d) is attempting to crush %s (Crusher:%d, Crushable:%d) but it is reciprocating -- shouldn't be possible!", 
			crusherMe->getTemplate()->getName().str(), crusherMe->getCrusherLevel(), crusherMe->getCrushableLevel(),
			crusheeOther->getTemplate()->getName().str(), crusheeOther->getCrusherLevel(), crusheeOther->getCrushableLevel() ) );
		return false;
	}

	// if we are being crushed, then skip all this and return true;
	// this allows us to NOT react in the normal way and just be passive to the overlap...
	if( selfBeingCrushed )
	{
		return true;
	}

	// grab physics modules if there
	PhysicsBehavior *crusherPhysics = this;
	if( crusherPhysics == NULL )
	{
		return false;
	}

	if( !selfCrushingOther )
	{
		return false;
	}

	// ok, add this to our list-of-overlapped-things.
	crusherPhysics->addOverlap(crusheeOther);
	if (!crusherPhysics->wasPreviouslyOverlapped(crusheeOther))
	{
		DamageInfo damageInfo;
		damageInfo.in.m_damageType = DAMAGE_CRUSH;
		damageInfo.in.m_deathType = DEATH_CRUSHED;
		damageInfo.in.m_sourceID = crusherMe->getID();
		damageInfo.in.m_amount = 0.0f;	// yes, that's right -- we don't want to do damage, just to trigger the minor DamageFX, if any
		crusheeOther->attemptDamage( &damageInfo );
	}

  const Coord3D *crusheePos = crusheeOther->getPosition();
  const Coord3D *crusherPos = crusherMe->getPosition();

	BodyModuleInterface* crusheeBody = crusheeOther->getBodyModule();
	Bool frontCrushed = crusheeBody->getFrontCrushed();
	Bool backCrushed = crusheeBody->getBackCrushed();
	if( !(frontCrushed && backCrushed) )
	{
		Bool crushIt = FALSE;

		const Coord3D *dir = crusherMe->getUnitDirectionVector2D();
		const Coord3D *crusheeDir = crusheeOther->getUnitDirectionVector2D();
		Real crushPointOffsetDistance = crusheeOther->getGeometryInfo().getMajorRadius() / 2;

		Coord3D crushPointOffset;
		crushPointOffset.x = crusheeDir->x * crushPointOffsetDistance;
		crushPointOffset.y = crusheeDir->y * crushPointOffsetDistance;
		crushPointOffset.z = 0;

		Coord3D comparisonCoord;
		Real dx, dy;

		/// @todo GS To account for different sized crushers, this should be redone as a box or circle test, not a point
		// First decide which crush point has the shortest perp to our direction ray.
//		Real bestPerp = 9999;
		CrushEnum crushTarget = NO_CRUSH;
		if( frontCrushed || backCrushed )
		{
			// Degenerate case; there is only one point to consider.
			if( frontCrushed )
				crushTarget = BACK_END_CRUSH;
			else 
				crushTarget = FRONT_END_CRUSH;
		}
		else
		{
			// Else, there are three points.
			Real frontPerpLength, backPerpLength, centerPerpLength;
			Coord3D frontVector, backVector, centerVector;
			{
				comparisonCoord = *crusheePos;
				comparisonCoord.x += crushPointOffset.x;
				comparisonCoord.y += crushPointOffset.y;
				frontVector = comparisonCoord;
				frontVector.x -= crusherPos->x;
				frontVector.y -= crusherPos->y; //vector from me to the front crush point
				frontVector.z = 0;

				Real rayLength = frontVector.x * dir->x + frontVector.y * dir->y;
				Coord3D dirVector;
				dirVector.x = rayLength * dir->x;
				dirVector.y = rayLength * dir->y; //vector from me to point of perp along direction ray
				dirVector.z = 0;

				Coord3D perpVector;
				perpVector.x = dirVector.x - frontVector.x;
				perpVector.y = dirVector.y - frontVector.y; //vector from the front point perp to my direction
				perpVector.z = 0;

				frontPerpLength = perpVector.length();
			}
			{
				comparisonCoord = *crusheePos;
				comparisonCoord.x -= crushPointOffset.x;
				comparisonCoord.y -= crushPointOffset.y;
				backVector = comparisonCoord;
				backVector.x -= crusherPos->x;
				backVector.y -= crusherPos->y; //vector from me to the front crush point
				backVector.z = 0;

				Real rayLength = backVector.x * dir->x + backVector.y * dir->y;
				Coord3D dirVector;
				dirVector.x = rayLength * dir->x;
				dirVector.y = rayLength * dir->y; //vector from me to point of perp along direction ray
				dirVector.z = 0;

				Coord3D perpVector;
				perpVector.x = dirVector.x - backVector.x;
				perpVector.y = dirVector.y - backVector.y; //vector from the front point perp to my direction
				perpVector.z = 0;

				backPerpLength = perpVector.length();
			}
			{
				comparisonCoord = *crusheePos;
				centerVector = comparisonCoord;
				centerVector.x -= crusherPos->x;
				centerVector.y -= crusherPos->y; //vector from me to the front crush point
				centerVector.z = 0;

				Real rayLength = centerVector.x * dir->x + centerVector.y * dir->y;
				Coord3D dirVector;
				dirVector.x = rayLength * dir->x;
				dirVector.y = rayLength * dir->y; //vector from me to point of perp along direction ray
				dirVector.z = 0;

				Coord3D perpVector;
				perpVector.x = dirVector.x - centerVector.x;
				perpVector.y = dirVector.y - centerVector.y; //vector from the front point perp to my direction
				perpVector.z = 0;

				centerPerpLength = perpVector.length();
			}

			// Now find the shortest.  Use the straightline distance to crush point as tie breaker
			if( (frontPerpLength <= centerPerpLength)  && (frontPerpLength <= backPerpLength) )
			{
				if( perpsLogicallyEqual(frontPerpLength, centerPerpLength) 
					|| perpsLogicallyEqual(frontPerpLength, backPerpLength) 
					)
				{
					Real frontVectorLength = frontVector.length();
					if( perpsLogicallyEqual(frontPerpLength, centerPerpLength) )
					{
						Real centerVectorLength = centerVector.length();
						if( frontVectorLength < centerVectorLength )
							crushTarget = FRONT_END_CRUSH;
						else
							crushTarget = TOTAL_CRUSH;
					}
					else if( perpsLogicallyEqual(frontPerpLength, backPerpLength) )
					{
						Real backVectorLength = backVector.length();
						if( frontVectorLength < backVectorLength )
							crushTarget = FRONT_END_CRUSH;
						else
							crushTarget = BACK_END_CRUSH;
					}
				}
				else
				{
					crushTarget = FRONT_END_CRUSH;
				}
			}
			else if( (backPerpLength <= centerPerpLength)  && (backPerpLength <= frontPerpLength) )
			{
				if( perpsLogicallyEqual(backPerpLength, centerPerpLength) 
					|| perpsLogicallyEqual(backPerpLength, frontPerpLength) 
					)
				{
					Real backVectorLength = backVector.length();
					if( perpsLogicallyEqual(backPerpLength, centerPerpLength) )
					{
						Real centerVectorLength = centerVector.length();
						if( backVectorLength < centerVectorLength )
							crushTarget = BACK_END_CRUSH;
						else
							crushTarget = TOTAL_CRUSH;
					}
					else if( perpsLogicallyEqual(backPerpLength, frontPerpLength) )
					{
						Real frontVectorLength = frontVector.length();
						if( backVectorLength < frontVectorLength )
							crushTarget = BACK_END_CRUSH;
						else
							crushTarget = FRONT_END_CRUSH;
					}
				}
				else
				{
					crushTarget = BACK_END_CRUSH;
				}
			}
			else // centerperp is shortest
			{
				if( perpsLogicallyEqual(centerPerpLength, backPerpLength)
					|| perpsLogicallyEqual(centerPerpLength, frontPerpLength) 
					)
				{
					Real centerVectorLength = centerVector.length();
					if( perpsLogicallyEqual(centerPerpLength, frontPerpLength) )
					{
						Real frontVectorLength = frontVector.length();
						if( centerVectorLength < frontVectorLength )
							crushTarget = TOTAL_CRUSH;
						else
							crushTarget = FRONT_END_CRUSH;
					}
					else if( perpsLogicallyEqual(centerPerpLength, backPerpLength) )
					{
						Real backVectorLength = backVector.length();
						if( centerVectorLength < backVectorLength )
							crushTarget = TOTAL_CRUSH;
						else
							crushTarget = BACK_END_CRUSH;
					}
				}
				else
				{
					crushTarget = TOTAL_CRUSH;
				}
			}
		}

		Real distanceTooFarSquared = 2.25 * crushPointOffsetDistance * crushPointOffsetDistance;
		// And just because there is only one crush point left doesn't
		// mean we automatically get it. (1.5x)^2 means if we are outside the crushed
		//front point, we will not auto get the back point (only 3/8 car spread)

		// Then ask ourselves if we have passed the correct crush point (dot < 0).
		if( crushTarget == TOTAL_CRUSH )
		{
			// Check the middle crush point
			comparisonCoord = *crusheePos; //copy so can move to each crush point

			dx = comparisonCoord.x - crusherPos->x;
			dy = comparisonCoord.y - crusherPos->y;

			Real dot = dir->x * dx + dir->y * dy;
			Real distanceSquared = (dx * dx) + (dy * dy);

			if( (dot < 0)  &&  (distanceSquared < distanceTooFarSquared) )
			{
				// Past target point, but not too far in distance or angle.
				crushIt = TRUE;
			}
		}
		else if( crushTarget == FRONT_END_CRUSH )
		{
			// Check the front point.  
			comparisonCoord = *crusheePos;
			comparisonCoord.x += crushPointOffset.x;
			comparisonCoord.y += crushPointOffset.y;

			dx = comparisonCoord.x - crusherPos->x;
			dy = comparisonCoord.y - crusherPos->y;

			Real dot = dir->x * dx + dir->y * dy;
			Real distanceSquared = (dx * dx) + (dy * dy);

			if( (dot < 0)  &&  (distanceSquared < distanceTooFarSquared) )
			{
				// Past target point, but not too far in distance or angle.
				crushIt = TRUE;
			}
		}
		else if( crushTarget == BACK_END_CRUSH )
		{
			// Check back point
			comparisonCoord = *crusheePos;
			comparisonCoord.x -= crushPointOffset.x;
			comparisonCoord.y -= crushPointOffset.y;

			dx = comparisonCoord.x - crusherPos->x;
			dy = comparisonCoord.y - crusherPos->y;

			Real dot = dir->x * dx + dir->y * dy;
			Real distanceSquared = (dx * dx) + (dy * dy);

			if( (dot < 0)  &&  (distanceSquared < distanceTooFarSquared) )
			{
				// Past target point, but not too far in distance or angle.
				crushIt = TRUE;
			}
		}

		if( crushIt )
		{
			// do a boat load of crush damage, and the onDie will handle cases like crushed car object
			DamageInfo damageInfo;
			damageInfo.in.m_damageType = DAMAGE_CRUSH;
			damageInfo.in.m_deathType = DEATH_CRUSHED;
			damageInfo.in.m_sourceID = crusherMe->getID();
			damageInfo.in.m_amount = HUGE_DAMAGE_AMOUNT;			// make sure they die
			crusheeOther->attemptDamage( &damageInfo );
		}

	} // if crushable

	return true;
}

// ------------------------------------------------------------------------------------------------
/** Test whether unit needs to die because of being on illegal cell, upside down, outside legal bounds **/
// ------------------------------------------------------------------------------------------------
void PhysicsBehavior::testStunnedUnitForDestruction(void)
{
	// Only do test if unit is stunned
	if (!getFlag(IS_STUNNED)) 
		return;

	// Grab the object
	Object *obj = getObject();
	const Coord3D *pos = obj->getPosition();

	// If a stunned object is upside down when it hits the ground, kill it
	if(obj->getTransformMatrix()->Get_Z_Vector().Z < 0.0f)
	{
		obj->kill();
		return;
	}

	// Check if unit has exited playable area. If so, kill it
  if (obj->isOffMap()) 
	{
     obj->kill();
		 return;
  }

	// Check for being in cells that the unit has no locomotor for
	AIUpdateInterface *aiInt = obj->getAI();
	if (!aiInt) return;

	// Check for object being stuck on cliffs. If so kill it
	if (TheTerrainLogic->isCliffCell(pos->x, pos->y) && !aiInt->hasLocomotorForSurface(LOCOMOTORSURFACE_CLIFF))
	{
		obj->kill();
		return;
	} 

	// Check for object being stuck on water. If so kill it
	if (TheTerrainLogic->isUnderwater(pos->x, pos->y) && !aiInt->hasLocomotorForSurface(LOCOMOTORSURFACE_WATER))
	{	
		obj->kill();
		return;
	}
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void PhysicsBehavior::crc( Xfer *xfer )
{

	// extend base class
	UpdateModule::crc( xfer );

}  // end crc

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version */
// ------------------------------------------------------------------------------------------------
void PhysicsBehavior::xfer( Xfer *xfer )
{

	// version
	const XferVersion currentVersion = 3;	// 3: 2026-11-20: the last unit bumped into
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// extend base class
	UpdateModule::xfer( xfer );

	// yaw rate
	xfer->xferReal( &m_yawRate );

	// roll rate
	xfer->xferReal( &m_rollRate );
	
	// pitch rate
	xfer->xferReal( &m_pitchRate );

	// we dont' need to mess with sound stuff
	// m_bounceSound <---- do nothing with this

	// accel
	xfer->xferCoord3D( &m_accel );

	// prev accel
	xfer->xferCoord3D( &m_prevAccel );

	// velocity
	xfer->xferCoord3D( &m_vel );

	// prevPos (now defunct)
	if (version < 2)
	{
		Coord3D tmp;
		tmp.zero();
		xfer->xferCoord3D( &tmp );
	}

	// turning
	xfer->xferUser( &m_turning, sizeof( PhysicsTurningType ) );

	// ignore collisions with
	xfer->xferObjectID( &m_ignoreCollisionsWith );

	// flags
	xfer->xferInt( &m_flags );

	// mass
	xfer->xferReal( &m_mass );

	// current overlap
	xfer->xferObjectID( &m_currentOverlap );

	// previous overlap
	xfer->xferObjectID( &m_previousOverlap );

	// motive force applied
	xfer->xferUnsignedInt( &m_motiveForceExpires );

	// extra bounciness
	xfer->xferReal( &m_extraBounciness );

	// extra friction
	xfer->xferReal( &m_extraFriction );

	// we don't need to save/load this, it is acquired on object creation
	// m_pui  <---- do nothing with this

	// mag of current vel
	/* 2026-11-20: a cache of the length of m_vel, worked out the first time anyone asks and
		 forgotten whenever m_vel changes.  Whether it had been asked for depended on the screen (the game
		 on screen asks, the replay's preparing pass does not), so two saves of the same moment differed.
		 Saved as not worked out yet; the first question after a load works it out again, to the same value. */
	Real velMag = INVALID_VEL_MAG;
	xfer->xferReal( &velMag );
	if( xfer->getXferMode() == XFER_LOAD )
		m_velMag = INVALID_VEL_MAG;

	// 2026-11-20: the last unit bumped into, so a replay that jumps to a saved moment plays on exactly as the match did
	if( version >= 3 )
	{
		xfer->xferObjectID( &m_lastCollidee );
	}

}  // end xfer

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void PhysicsBehavior::loadPostProcess( void )
{

	// extend base class
	UpdateModule::loadPostProcess();

}  // end loadPostProcess
