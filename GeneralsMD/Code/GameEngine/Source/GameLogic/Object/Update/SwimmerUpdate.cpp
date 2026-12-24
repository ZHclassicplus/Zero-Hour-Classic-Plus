/*
**	Zero Hour Classic +
**	Copyright 2026 Criteria, made with Claude (AI by Anthropic)
**	Additional terms under GNU GPL section 7 apply: see LICENSE.md.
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
// Added for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

// SwimmerUpdate.cpp
#include "PreRTS.h"	// This must go first in EVERY cpp file in the GameEngine

#include "Common/Xfer.h"
#include "GameClient/FXList.h"
#include "GameLogic/Object.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Module/SpecialAbilityUpdate.h"
#include "GameLogic/Module/SwimmerUpdate.h"

//-------------------------------------------------------------------------------------------------
SwimmerUpdateModuleData::SwimmerUpdateModuleData()
{
	m_gearFrames = 75;
	m_putOnDepth = 3.0f;
	m_takeOffDepth = 1.5f;
	m_swimDepth = 9.0f;
	m_lookAheadFrames = 24;
	m_diveFX = NULL;
}

//-------------------------------------------------------------------------------------------------
/*static*/ void SwimmerUpdateModuleData::buildFieldParse( MultiIniFieldParse& p )
{
	UpdateModuleData::buildFieldParse( p );
	static const FieldParse dataFieldParse[] =
	{
		{ "GearTime",			INI::parseDurationUnsignedInt,	NULL, offsetof( SwimmerUpdateModuleData, m_gearFrames ) },
		{ "PutOnDepth",		INI::parseReal,									NULL, offsetof( SwimmerUpdateModuleData, m_putOnDepth ) },
		{ "TakeOffDepth",	INI::parseReal,									NULL, offsetof( SwimmerUpdateModuleData, m_takeOffDepth ) },
		{ "SwimDepth",		INI::parseReal,									NULL, offsetof( SwimmerUpdateModuleData, m_swimDepth ) },
		{ "LookAhead",		INI::parseDurationUnsignedInt,	NULL, offsetof( SwimmerUpdateModuleData, m_lookAheadFrames ) },
		{ "DiveFX",				INI::parseFXList,								NULL, offsetof( SwimmerUpdateModuleData, m_diveFX ) },
		{ 0, 0, 0, 0 }
	};
	p.add( dataFieldParse );
}

//-------------------------------------------------------------------------------------------------
SwimmerUpdate::SwimmerUpdate( Thing *thing, const ModuleData* moduleData ) : UpdateModule( thing, moduleData )
{
	m_shown = SwimRule::NOTHING;
}

//-------------------------------------------------------------------------------------------------
SwimmerUpdate::~SwimmerUpdate()
{
}

//-------------------------------------------------------------------------------------------------
/** From his first frame on, and from the first one after a saved game is loaded: the depth itself is not saved. */
void SwimmerUpdate::onObjectCreated()
{
	if( getObject()->getPhysics() )
		getObject()->getPhysics()->setSwimDepth( getSwimmerUpdateModuleData()->m_swimDepth );
}

//-------------------------------------------------------------------------------------------------
/*static*/ Bool SwimmerUpdate::hasGearOn( const Object *obj )
{
	if( !obj->testStatus( OBJECT_STATUS_NO_ATTACK ) )
		return FALSE;		// nearly everybody, nearly always
	static const NameKeyType key = NAMEKEY( "SwimmerUpdate" );
	return obj->findUpdateModule( key ) != NULL;
}

//-------------------------------------------------------------------------------------------------
UpdateSleepTime SwimmerUpdate::update()
{
	Object *me = getObject();
	const SwimmerUpdateModuleData *d = getSwimmerUpdateModuleData();
	PhysicsBehavior *physics = me->getPhysics();

	if( me->isEffectivelyDead() )
	{
		// shot in deep water: "DYING FLOODED OVER_WATER" stays on (the body sinks).  Anywhere else he dies with his gear on.
		show( m_shown & ( SwimRule::GEAR | SwimRule::DEEP ) );
		return UPDATE_SLEEP_FOREVER;
	}

	Real depth = 0.0f, ahead = 0.0f;

	// not in a tunnel, building or vehicle, not on a bridge, not on a parachute over the sea
	if( me->getContainedBy() == NULL && me->getLayer() == LAYER_GROUND )
	{
		const Coord3D *pos = me->getPosition();
		Real waterZ = 0.0f, groundZ = 0.0f;
		if( TheTerrainLogic->isUnderwater( pos->x, pos->y, &waterZ, &groundZ ) && pos->z < waterZ )
			depth = waterZ - groundZ;
		if( physics && pos->z < groundZ + depth + 1.0f )
		{
			const Coord3D *vel = physics->getVelocity();
			if( ( vel->x != 0.0f || vel->y != 0.0f ) &&
					TheTerrainLogic->isUnderwater( pos->x + vel->x * d->m_lookAheadFrames, pos->y + vel->y * d->m_lookAheadFrames, &waterZ, &groundZ ) )
				ahead = waterZ - groundZ;
		}
	}

	const Bool wasDeep = m_rule.m_deep;
	show( m_rule.step( depth, ahead, d->m_gearFrames, d->m_putOnDepth, d->m_takeOffDepth, d->m_swimDepth ) );
	if( m_rule.m_deep && !wasDeep )
		FXList::doFXObj( d->m_diveFX, me );

	// he stands still and the tide comes up: his physics is asleep then, so wake it, or he would stay on the bottom
	if( physics && depth > d->m_swimDepth - 1.0f )
	{
		Coord3D nothing;
		nothing.zero();
		physics->applyForce( &nothing );
	}

	return ( depth > 0.0f || ahead > 0.0f || m_rule.m_gear > 0 ) ? UPDATE_SLEEP_NONE : UPDATE_SLEEP( 5 );
}

//-------------------------------------------------------------------------------------------------
void SwimmerUpdate::show( Int what )
{
	if( what == m_shown )
		return;

	ModelConditionFlags clr = MAKE_MODELCONDITION_MASK4( MODELCONDITION_FLOODED, MODELCONDITION_USER_1, MODELCONDITION_USER_2, MODELCONDITION_OVER_WATER );
	ModelConditionFlags set;
	if( what & SwimRule::GEAR )
		set.set( MODELCONDITION_FLOODED );
	if( what & SwimRule::PUTTING_ON )
		set.set( MODELCONDITION_USER_1 );
	if( what & SwimRule::TAKING_OFF )
		set.set( MODELCONDITION_USER_2 );
	if( what & SwimRule::DEEP )
		set.set( MODELCONDITION_OVER_WATER );
	getObject()->clearAndSetModelConditionFlags( clr, set );

	const Bool hadGear = m_shown != SwimRule::NOTHING, hasGear = what != SwimRule::NOTHING;
	m_shown = what;
	if( hasGear && !hadGear )
		takeHandsOff();
	else if( hadGear && !hasGear )
		giveHandsBack();
}

//-------------------------------------------------------------------------------------------------
/** From here on he can go, and nothing else. */
void SwimmerUpdate::takeHandsOff()
{
	Object *me = getObject();
	me->setStatus( MAKE_OBJECT_STATUS_MASK( OBJECT_STATUS_NO_ATTACK ) );		// gun, knife, sniping
	me->pauseAllSpecialPowers( TRUE );		// charges, detonator, hacks: refused, and their buttons are grey, as for a disabled unit

	// The tide has come up to him while he was at it (a hack, a charge): he breaks it off.  One he is only on his way to he keeps:
	// SpecialAbilityUpdate::update begins none before the gear is off.
	for( BehaviorModule **m = me->getBehaviorModules(); *m; ++m )
	{
		SpecialPowerUpdateInterface *power = ( *m )->getSpecialPowerUpdateInterface();
		if( power == NULL || !power->isSpecialAbility() )
			continue;
		SpecialAbilityUpdate *ability = (SpecialAbilityUpdate *)power;
		if( !ability->isAtAbilityTarget() )
			continue;
		ability->onExit( FALSE );
		if( me->getAI() )
			me->getAI()->aiIdle( CMD_FROM_AI );
	}
}

//-------------------------------------------------------------------------------------------------
/** In the logic frame the gear is off he can do everything again.  An order he brought along across the water goes on by itself
	* (AIAttackApproachTargetState, SpecialAbilityUpdate).  With no order he looks for an enemy now, as an idle soldier does it,
	* and does not sleep on until his next turn to look. */
void SwimmerUpdate::giveHandsBack()
{
	Object *me = getObject();
	me->clearStatus( MAKE_OBJECT_STATUS_MASK( OBJECT_STATUS_NO_ATTACK ) );
	me->pauseAllSpecialPowers( FALSE );

	AIUpdateInterface *ai = me->getAI();
	if( ai == NULL || ai->getCurrentStateID() != AI_IDLE || me->isDisabled() || me->isEffectivelyDead() )
		return;
	for( BehaviorModule **m = me->getBehaviorModules(); *m; ++m )
	{
		SpecialPowerUpdateInterface *power = ( *m )->getSpecialPowerUpdateInterface();
		if( power && power->isSpecialAbility() && power->isActive() )
			return;		// he stands here for a hack or a charge, and that begins now
	}
	if( ai->getMoodMatrixActionAdjustment( MM_Action_Idle ) & MAA_Affect_Range_IgnoreAll )
		return;
	ai->wakeUpAndAttemptToTarget();
	Object *enemy = ai->getNextMoodTarget( TRUE, TRUE );
	if( enemy )
		ai->aiAttackObject( enemy, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
}

//-------------------------------------------------------------------------------------------------
void SwimmerUpdate::crc( Xfer *xfer )
{
	UpdateModule::crc( xfer );
}

//-------------------------------------------------------------------------------------------------
void SwimmerUpdate::xfer( Xfer *xfer )
{
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );
	UpdateModule::xfer( xfer );
	Bool wanted = m_rule.m_wanted, deep = m_rule.m_deep;
	xfer->xferInt( &m_rule.m_gear );
	xfer->xferBool( &wanted );
	xfer->xferBool( &deep );
	xfer->xferInt( &m_shown );
	m_rule.m_wanted = wanted;
	m_rule.m_deep = deep;
}

//-------------------------------------------------------------------------------------------------
void SwimmerUpdate::loadPostProcess()
{
	UpdateModule::loadPostProcess();
}
