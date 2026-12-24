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
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// AIUpdate.cpp //
// Implementation of generic AI mechanisms
// Author: Michael S. Booth, 2001-2002
// Subsequently : John Ahlquist 2002 and a cast of thousands.

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#define DEFINE_LOCOMOTORSET_NAMES					// for TheLocomotorSetNames[]
#define DEFINE_AUTOACQUIRE_NAMES

#include "Common/ActionManager.h"
#include "Common/GameState.h"
#include "Common/CRCDebug.h"
#include "Common/GlobalData.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/RandomValue.h"
#include "Common/Team.h"
#include "Common/ThingFactory.h"
#include "Common/ThingTemplate.h"
#include "Common/TunnelTracker.h"
#include "Common/Upgrade.h"
#include "Common/PerfTimer.h"
#include "Common/StackDump.h"	// g_LastErrorDump
#include "Common/UnitTimings.h"
#include "Common/Xfer.h"
#include "Common/XferCRC.h"
#include "Lib/Trig.h"

#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/InGameUI.h"  // useful for printing quick debug strings when we need to

#include "GameLogic/AI.h"
#include "GameLogic/AIGuard.h"			// (G107) isGuardingSpot reads the guard machine
#include "GameLogic/AIPathfind.h"
#include "GameNetwork/GameInfo.h"		// (G87j) the rules generations
#include "GameLogic/CrowdModel.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Module/ProneUpdate.h"
#include "GameLogic/Module/DeliverPayloadAIUpdate.h"
#include "GameLogic/Module/HackInternetAIUpdate.h"
#include "GameLogic/Module/HordeUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/TurretAI.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/TerrainLogic.h"
#include <map>
#include <math.h>
#include "Common/Radar.h"									// For TheRadar
#include "Lib/Clock.h"										// (G115f) Clock_Ticks, the AI SCANS probe
#include "Common/LogicJobs.h"							// (G115p) the routes over a new structure on the helpers

#define SLEEPY_AI

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

//-------------------------------------------------------------------------------------------------
AIUpdateModuleData::AIUpdateModuleData()
{
	//m_locomotorTemplates	-- nothing to do
	for (int i = 0; i < MAX_TURRETS; i++)
		m_turretData[i] = NULL;
	m_autoAcquireEnemiesWhenIdle = 0;
	m_moodAttackCheckRate = LOGICFRAMES_PER_SECOND * 2;
#ifdef ALLOW_SURRENDER
	m_surrenderDuration = LOGICFRAMES_PER_SECOND * 120;
#endif

  m_forbidPlayerCommands = FALSE;
	m_turretsLinked = FALSE;
}

//-------------------------------------------------------------------------------------------------
AIUpdateModuleData::~AIUpdateModuleData()
{
	for (int i = 0; i < MAX_TURRETS; i++)
	{
		if (m_turretData[i])
		{
			TurretAIData* td = const_cast<TurretAIData*>(m_turretData[i]);
			if (td)
				td->deleteInstance();
		}
	}
}

//-------------------------------------------------------------------------------------------------
const LocomotorTemplateVector* AIUpdateModuleData::findLocomotorTemplateVector(LocomotorSetType t) const
{
	if (m_locomotorTemplates.empty())
		return NULL;

  LocomotorTemplateMap::const_iterator it = m_locomotorTemplates.find(t);
  if (it == m_locomotorTemplates.end()) 
	{
		return NULL;
	}
	else
	{
		return &(*it).second;
	}
}

//
// -tracemove [id]: one line a frame for one unit.  A jam is an argument between the speed the unit
// wants, the ceiling its last collision put on it, the decaying bump limit and the frames it has
// spent blocked, and from outside the object none of those is visible - the run-level counters
// can say 40000 blocked frames and still not say which of them zeroed the tank.  The columns are
// in the order the code applies them, so the first one that goes to zero is the culprit.
//
// With no id the trace latches onto the first unit that gets blocked and follows it for the rest of
// the run: in a batch nobody knows an object id in advance, and the interesting unit is by
// definition one that is stuck.  Output only - nothing here is read back by any logic.
//
static ObjectID theTracedObjectID = INVALID_ID;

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

void AIUpdate_resetMoveTrace( void )
{
	theTracedObjectID = INVALID_ID;
}

static void AIUpdate_traceMove( const Object *obj, const Coord3D& framePos, Bool blocked, Int blockedFrames,
																Real desiredSpeed, Real maxSpeed, Real maxBlockedSpeed,
																Real bumpSpeedLimit, Bool waitingForPath, Bool hasPath,
																Bool stuck )
{
	const Int wanted = TheGlobalData ? TheGlobalData->m_traceMoveID : 0;
	if (wanted == 0)
		return;

	if (wanted > 0)
	{
		if (obj->getID() != (ObjectID)wanted)
			return;
	}
	else
	{
		// no id given: the first unit to get blocked is the one we follow from then on
		if (theTracedObjectID == INVALID_ID)
		{
			if (!blocked)
				return;
			theTracedObjectID = obj->getID();
		}
		else if (obj->getID() != theTracedObjectID)
		{
			return;
		}
	}

	/* The position is where the previous frame ended, physics included. Read after the locomotor, a
		 frame that began a slide onto the goal showed that slide on top of the physics step before it. */
	const Coord3D *pos = &framePos;
	const PhysicsBehavior *physics = obj->getPhysics();
	const Real actualSpeed = physics ? physics->getVelocityMagnitude() : 0.0f;
	// the last two columns, heading in degrees and the signed speed along the nose, say whether it
	// is pivoting, turning on the move or backing up
	DEBUG_LOG(("MOVETRACE %d,%d,%.2f,%.2f,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%d,%d,%d,%.1f,%.3f\n",
		TheGameLogic->getFrame(), (Int)obj->getID(), pos->x, pos->y,
		actualSpeed, desiredSpeed, maxSpeed, maxBlockedSpeed, bumpSpeedLimit,
		blocked ? 1 : 0, blockedFrames, waitingForPath ? 1 : 0,
		hasPath ? 1 : 0, obj->getOrientation() * 180.0f / PI,
		physics ? physics->getForwardSpeed2D() : 0.0f));
	if (stuck)
	{
		DEBUG_LOG(("MOVETRACE %d,%d,stuck\n", TheGameLogic->getFrame(), (Int)obj->getID()));
	}
}

//-------------------------------------------------------------------------------------------------
/*static*/ void AIUpdateModuleData::buildFieldParse(MultiIniFieldParse& p)
{
  ModuleData::buildFieldParse(p);

	static const FieldParse dataFieldParse[] = 
	{
		{ "Turret",											AIUpdateModuleData::parseTurret,	NULL, offsetof(AIUpdateModuleData, m_turretData[0]) },
		{ "AltTurret",									AIUpdateModuleData::parseTurret,	NULL, offsetof(AIUpdateModuleData, m_turretData[1]) },
		{ "AutoAcquireEnemiesWhenIdle", INI::parseBitString32, TheAutoAcquireEnemiesNames, offsetof(AIUpdateModuleData, m_autoAcquireEnemiesWhenIdle) },
		{ "MoodAttackCheckRate",				INI::parseDurationUnsignedInt,		NULL, offsetof(AIUpdateModuleData, m_moodAttackCheckRate) },
#ifdef ALLOW_SURRENDER
		{ "SurrenderDuration",					INI::parseDurationUnsignedInt,		NULL, offsetof(AIUpdateModuleData, m_surrenderDuration) },
#endif
    { "ForbidPlayerCommands",				INI::parseBool,										NULL, offsetof(AIUpdateModuleData, m_forbidPlayerCommands) },
    { "TurretsLinked",							INI::parseBool,										NULL, offsetof( AIUpdateModuleData, m_turretsLinked ) },
		{ 0, 0, 0, 0 }
	};
  p.add(dataFieldParse);
}

//-------------------------------------------------------------------------------------------------
/*static*/ void AIUpdateModuleData::parseTurret(INI* ini, void *instance, void * store, const void* /*userData*/)
{
	if (*(TurretAIData**)store)
	{
		DEBUG_CRASH(("Only one turret to a customer, for now"));
		throw INI_INVALID_DATA;
	}

	TurretAIData* td = newInstance(TurretAIData);
	ini->initFromINIMultiProc(td, td->buildFieldParse);
	*(TurretAIData**)store = td;
}

//-------------------------------------------------------------------------------------------------
/*static*/ void AIUpdateModuleData::parseLocomotorSet(INI* ini, void *instance, void * /*store*/, const void* /*userData*/)
{
	ThingTemplate *tt = (ThingTemplate *)instance;
	AIUpdateModuleData *self = tt->friend_getAIModuleInfo();
	if (!self) 
	{
		g_LastErrorDump.format("[LINE: %d in '%s'] %s names a locomotor before any AI module\n",
			ini->getLineNum(), ini->getFilename().str(), tt->getName().str());
		DEBUG_LOG(("%s", g_LastErrorDump.str()));
		throw INI_INVALID_DATA;
	}

	LocomotorSetType set = (LocomotorSetType)INI::scanIndexList(ini->getNextToken(), TheLocomotorSetNames);
	if (!self->m_locomotorTemplates[set].empty())
	{
		if (ini->getLoadType() != INI_LOAD_CREATE_OVERRIDES)
		{
			g_LastErrorDump.format("[LINE: %d in '%s'] %s states locomotor set %s twice\n",
				ini->getLineNum(), ini->getFilename().str(), tt->getName().str(), TheLocomotorSetNames[set]);
			DEBUG_LOG(("%s", g_LastErrorDump.str()));
			throw INI_INVALID_DATA;
		}
	}

	self->m_locomotorTemplates[set].clear();
	for (const char* locoName = ini->getNextToken(); locoName; locoName = ini->getNextTokenOrNull())
	{
		if (!*locoName || !strcasecmp(locoName, "None"))
			continue;

		NameKeyType locoKey = NAMEKEY(locoName);
		const LocomotorTemplate* lt = TheLocomotorStore->findLocomotorTemplate(locoKey);
		if (!lt && ini->getLoadType() == INI_LOAD_MULTIFILE)
		{
			// a patch INI can name a locomotor the loaded data renamed or removed
			DEBUG_LOG(("[LINE: %d in '%s'] locomotor '%s' does not exist; the reference is skipped.\n", ini->getLineNum(), ini->getFilename().str(), locoName));
			continue;
		}
		if (!lt)
		{
			// as retail, a stop; the crash report names the locomotor, which the INI error line does not
			g_LastErrorDump.format("[LINE: %d in '%s'] %s names locomotor '%s', which no Locomotor block defines\n",
				ini->getLineNum(), ini->getFilename().str(), tt->getName().str(), locoName);
			DEBUG_LOG(("%s", g_LastErrorDump.str()));
			throw INI_INVALID_DATA;
		}
		self->m_locomotorTemplates[set].push_back(lt);
	}
}

//-------------------------------------------------------------------------------------------------
// subclasses may want to override this, to use a subclass of AIStateMachine.
AIStateMachine* AIUpdateInterface::makeStateMachine()
{
	return newInstance(AIStateMachine)( getObject(), "AIUpdateInterfaceMachine");
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
AIUpdateInterface::AIUpdateInterface( Thing *thing, const ModuleData* moduleData ) : 
	UpdateModule( thing, moduleData )
{
	int i;

	m_priorWaypointID = 0xfacade;
	m_currentWaypointID	= 0xfacade;
	m_stateMachine = NULL;
	m_nextEnemyScanTime = 0;
	m_currentVictimID = INVALID_ID;
	m_withdrawTargetID = INVALID_ID;
	m_withdrawFrame = 0;
	m_desiredSpeed = FAST_AS_POSSIBLE;
	m_lastCommandSource = CMD_FROM_AI;
	m_guardMode = GUARDMODE_NORMAL;
	m_guardRadius = 0.0f;
	m_aggressiveStance = FALSE;
	m_guardTargetType[0] = m_guardTargetType[1] = GUARDTARGET_NONE;
	m_locationToGuard.zero();
	m_objectToGuard = INVALID_ID;
	m_areaToGuard = NULL;
	m_attackInfo = NULL;
	m_waypointCount = 0;
	m_waypointIndex = 0;
	m_completedWaypoint = NULL;
	m_path = NULL;
	m_requestedVictimID = INVALID_ID;
	m_requestedDestination.zero();
	m_requestedDestination2.zero();
	m_pathTimestamp = 0;
	m_repeatFrom.x = m_repeatFrom.y = -1;		// (G87j)
	m_repeatTo.x = m_repeatTo.y = -1;
	m_repeatCount = 0;
	m_keptPath = NULL;		// (G106)
	m_keptAt.zero();
	m_keptDest.zero();
	m_keptFrame = 0;
	m_keptFinal = FALSE;
	m_unstackOrderFrame = 0;	// (G108)
	m_unreachableVictim = INVALID_ID;	// (G109)
	m_unreachableUntil = 0;
	for (Int i = 0; i < UNREACHABLE_OLDER; ++i)	// (G113)
	{
		m_unreachableOlder[ i ] = INVALID_ID;
		m_unreachableOlderUntil[ i ] = 0;
	}
	m_ignoreObstacleID = INVALID_ID;
	m_pathExtraDistance = 0;
	m_pathfindGoalCell.x = m_pathfindGoalCell.y = -1;
	m_pathfindCurCell.x = m_pathfindCurCell.y = -1;
	m_blockedFrames = 0;
	m_curMaxBlockedSpeed = 0;
	m_driveStepFrame = DRIVE_STEP_NONE;		// (G163)
	m_driveGoal.zero();
	m_driveDist = m_driveSpeed = m_driveBendDist = 0.0f;
	m_driveBendCos = 1.0f;
	m_driveBlocked = FALSE;
	m_steerRankFrame = DRIVE_STEP_NONE;		// (G171)
	m_steerRank = 0.0f;
	m_laneFraction = 0.5f;
	m_laneFractionValid = FALSE;
	m_laneHoldFrame = 0;
	m_pendingLane = 0.5f;
	m_hasPendingLane = FALSE;
	m_corridor = NULL;
	m_crowdLat = 0.0f;
	m_pendingCrowdLat = 0.0f;
	m_hasPendingCrowdLat = FALSE;
	m_crowdLaneIdx = 0;
	m_crowdLaneOf = 0;
	m_crowdLaneSpace = 0.0f;
	m_crowdFit = 0;
	m_crowdLatValid = FALSE;
	m_crowdHoldFrame = 0;
	m_crowdSample = 0;
	m_crowdQueued = 0;
	m_crowdSide = 1;
	m_crowdSepSmooth = 0.0f;
	m_crowdCap = 0.0f;
	m_crowdCapValid = FALSE;
	m_crowdAim = 0.0f;
	m_crowdAimValid = FALSE;
	m_noProgress = 0;
	m_headOnFrames = 0;
	m_headOnSeen = FALSE;
	m_sideStep.x = m_sideStep.y = 0.0f;
	m_sideStepSeen = FALSE;
	m_lastProgressPos.zero();
	m_lastProgressAngle = 0.0f;
	m_ditherFrom.zero();
	m_ditherFrame = 0;
	m_ditherTravel = 0.0f;
	m_rescueStage = 0;
	m_rescueTo.zero();
	m_rescueUntil = 0;
	m_rescueCool = 0;
	m_repathAsked = FALSE;
	m_bumpSpeedLimit = FAST_AS_POSSIBLE;
	m_ignoreCollisionsUntil = 0;
	m_queueForPathFrame = 0;
	m_finalPosition.zero();
	m_repulsor1 = INVALID_ID;
	m_repulsor2 = INVALID_ID;
	m_nextGoalPathIndex = -1;
	m_moveOutOfWay1 = INVALID_ID;
	m_moveOutOfWay2 = INVALID_ID;
	m_sideStepFromID = INVALID_ID;
	m_sideStepCount = 0;
	m_sideStepFrame = 0;
	m_sideStepUntil = 0;
	m_sideStepDir.x = m_sideStepDir.y = 0.0f;
	m_exitProductionRallyPoint.zero();
	m_hasExitProductionRallyPoint = FALSE;
	m_salvageReturnPosition.zero();
	m_hasSalvageReturnPosition = FALSE;
	m_tunnelTripGoal.zero();
	m_hasTunnelTrip = FALSE;
	m_tunnelTripEnd = TUNNEL_TRIP_MOVE;
	m_isSeekingGarrison = FALSE;
	m_garrisonSearchCenter.zero();
	m_locomotorSet.clear();
	m_curLocomotor = NULL;
	m_curLocomotorSet = LOCOMOTORSET_INVALID;
	m_locomotorGoalType = NONE;
	m_locomotorGoalData.zero();
	for (i = 0; i < MAX_TURRETS; i++)
		m_turretAI[i] = NULL;
	m_turretSyncFlag = TURRET_INVALID;
	m_attitude = AI_NORMAL;
	m_nextMoodCheckTime = 0;
	for (i = 0; i < TARGET_LOOKS; i++)
	{
		m_targetLookFrame[i] = 0xffffffffu;
		m_targetLookFound[i] = INVALID_ID;
	}
	m_moodLookHow = 0;
	m_warnLookFrame = 0xffffffffu;		// (G169)
	m_warnFoundCount = 0;
	for (i = 0; i < WARN_FOUND; i++)
		m_warnFound[i] = INVALID_ID;
#ifdef ALLOW_DEMORALIZE
	m_demoralizedFramesLeft = 0;
#endif
#ifdef ALLOW_SURRENDER
	m_surrenderedFramesLeft = 0;
	m_surrenderedPlayerIndex = -1;
#endif
	m_crateCreated = INVALID_ID;
	m_tmpInt = 0;
	m_doFinalPosition = FALSE;
	m_waitingForPath = FALSE;
	m_isAttackPath = FALSE;
	m_isFinalGoal = FALSE;
	m_isApproachPath = FALSE;
	m_isSafePath = FALSE;
	m_movementComplete = FALSE;
	m_isMoving = FALSE;
	m_isBlocked = FALSE;
	m_isBlockedAndStuck = FALSE;
	m_upgradedLocomotors = FALSE;
	m_canPathThroughUnits = FALSE;
	m_randomlyOffsetMoodCheck = FALSE;
	m_isAiDead = FALSE;
	m_isRecruitable = TRUE; // Things default to being recruitable.
	m_executingWaypointQueue = FALSE;
	// Never initialised at all before: a human player's unit read whatever was in the heap to
	// decide whether it chases something it auto-acquired, so the same order gave two answers on
	// two machines. FALSE is the rule the approach state is written around; a deploy-and-attack
	// state or an attack move turns it on for as long as it lasts.
	m_allowedToChase = FALSE;
	m_retryPath = FALSE;
	m_pathfindFoundNothing = FALSE;
	m_isInUpdate = FALSE;
	m_fixLocoInPostProcess = FALSE;

	// ---------------------------------------------

	for (i = 0; i < MAX_TURRETS; i++)
	{
		if (getAIUpdateModuleData()->m_turretData[i])
		{
			m_turretAI[i] = newInstance(TurretAI)(getObject(), getAIUpdateModuleData()->m_turretData[i], (WhichTurretType)i);
		}
	}

	chooseLocomotorSet(LOCOMOTORSET_NORMAL);

#ifdef SLEEPY_AI
	setWakeFrame(getObject(), UPDATE_SLEEP_NONE);
#endif
}

#ifdef ALLOW_SURRENDER
//=============================================================================
// Object::setSurrendered, and related methods ================================
//=============================================================================
void AIUpdateInterface::setSurrendered( const Object *objWeSurrenderedTo, Bool surrendered )
{
	if (surrendered)
	{
		Bool wasSurrendered = isSurrendered();

		const AIUpdateModuleData* d = getAIUpdateModuleData();

		if (m_surrenderedFramesLeft < d->m_surrenderDuration)
			m_surrenderedFramesLeft = d->m_surrenderDuration;
		
		const Player* playerWeSurrenderedTo = objWeSurrenderedTo ? objWeSurrenderedTo->getControllingPlayer() : NULL;
		m_surrenderedPlayerIndex = playerWeSurrenderedTo ? playerWeSurrenderedTo->getPlayerIndex() : -1;

		if (!wasSurrendered)
		{
			//aiIdle(CMD_FROM_AI);
			// srj sez: calling aiIdle() won't work, since we are probably "effectivelyDead"...
			// meaning we won't respong to aiDoCommand! so go straight to the metal here:
			getStateMachine()->clear();
			getStateMachine()->setState( AI_IDLE );
			setLastCommandSource(CMD_FROM_AI);

			// Play our sound surrendered
			AudioEventRTS surrenderSound = *getObject()->getTemplate()->getVoiceSurrender();
			surrenderSound.setObjectID(getObject()->getID());
			TheAudio->addAudioEvent(&surrenderSound);		
		}
	}
	else
	{
		// GS During the act of surrendering, we dipped to 0 and then were manually set to have hit points.  
		// That made us alive but marked as Dead.  Gotta undo that.

		getObject()->setEffectivelyDead( FALSE );

		m_surrenderedFramesLeft = 0;
		m_surrenderedPlayerIndex = -1;
	}

}
#endif

//=============================================================================
void AIUpdateInterface::setGoalPositionClipped(const Coord3D* in, CommandSourceType cmdSource)
{
	if (in)
	{
		Coord3D tmp  = *in;
		if (cmdSource == CMD_FROM_PLAYER)
		{
			Real fudge = TheGlobalData->m_partitionCellSize * 0.5f;
			if (getObject()->isKindOf(KINDOF_AIRCRAFT) && getObject()->isSignificantlyAboveTerrain() && m_curLocomotor != NULL)
			{
				// aircraft must stay further away from the map edges, to prevent getting "lost"
				fudge = max(fudge, m_curLocomotor->getPreferredHeight());
			}
			Region3D mapRegion;
			TheTerrainLogic->getExtent( &mapRegion );
			if (tmp.x < mapRegion.lo.x + fudge)
			{
				tmp.x = mapRegion.lo.x + fudge;
			}
			if (tmp.x > mapRegion.hi.x - fudge)
			{
				tmp.x = mapRegion.hi.x - fudge;
			}
			if (tmp.y < mapRegion.lo.y + fudge)
			{
				tmp.y = mapRegion.lo.y + fudge;
			}
			if (tmp.y > mapRegion.hi.y - fudge)
			{
				tmp.y = mapRegion.hi.y - fudge;
			}
		}
		getStateMachine()->setGoalPosition(&tmp);
	}
	else
	{
		getStateMachine()->setGoalPosition(NULL);
	}
}

/* Called by the pathfinder when it processes the pathfind queue.  Basically, it's our turn
to call use the PathfindServicesInterface to do a pathfind operation.  This shouldn't be called
(and in fact is very hard to do because PathfindServicesInterace is private to the pathfinder)
except by the pathfinder during pathfind queue processing.  jba */
//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::doPathfind( PathfindServicesInterface *pathfinder )
{
	if (!m_waitingForPath) {
		return;
	}
	//CRCDEBUG_LOG(("AIUpdateInterface::doPathfind() for object %d\n", getObject()->getID()));
	m_waitingForPath = FALSE;
	if (m_isSafePath) {
		destroyPath();
		Coord3D pos1, pos2;
		pos1.set(-1000,-1000,0);
		Object *repulsor = TheGameLogic->findObjectByID(m_repulsor1);
		if (repulsor) {
			pos1 = *repulsor->getPosition();
		}
		pos2 = pos1;
		repulsor = TheGameLogic->findObjectByID(m_repulsor2);
		if (repulsor) {
			pos2 = *repulsor->getPosition();
		}
		m_path = pathfinder->findSafePath(getObject(), m_locomotorSet, 
			getObject()->getPosition(), 
			&pos1, 	&pos2, 
			getObject()->getVisionRange() + TheAI->getAiData()->m_repulsedDistance);
		m_pathfindFoundNothing = (m_path == NULL);
		return;
	}
	noteRepeatSearch(&m_requestedDestination);		// (G87j) rules generation 5: the same ask as the last search?
	if (m_isApproachPath & !isDoingGroundMovement()) {
		m_isApproachPath = false;
	}
	if (m_isApproachPath) {
		destroyPath();
		m_path = pathfinder->findClosestPath(getObject(), m_locomotorSet, getObject()->getPosition(), 
			&m_requestedDestination, m_isBlockedAndStuck, 0.2f, FALSE );
		m_pathfindFoundNothing = (m_path == NULL);
		if (isDoingGroundMovement() && getPath()) {
			TheAI->pathfinder()->updateGoal(getObject(), getPath()->getLastNode()->getPosition(),
				getPath()->getLastNode()->getLayer());
		}
		return;
	}
	if (m_isAttackPath) {
		Object *victim = NULL;
		if (m_requestedVictimID != INVALID_ID) { 
			victim = TheGameLogic->findObjectByID(m_requestedVictimID);
		}
		if (computeAttackPath(pathfinder, victim, &m_requestedDestination))	{
			// in range already comes back with no path, and the approach state still ends on that
			m_pathfindFoundNothing = (m_path == NULL);
			if (getPath()) {
				TheAI->pathfinder()->updateGoal(getObject(), getPath()->getLastNode()->getPosition(),
					getPath()->getLastNode()->getLayer());
			}
			//CRCDEBUG_LOG(("AIUpdateInterface::doPathfind() - m_isAttackPath = TRUE after computeAttackPath\n"));
			m_isAttackPath = TRUE; 
			return;
		}
		//CRCDEBUG_LOG(("AIUpdateInterface::doPathfind() - m_isAttackPath = FALSE after computeAttackPath()\n"));
		m_isAttackPath = FALSE;
		if (victim) {
			m_requestedDestination = *victim->getPosition();
			/* find a pathable destination near the victim.*/
			TheAI->pathfinder()->adjustToPossibleDestination(getObject(), getLocomotorSet(), &m_requestedDestination);
			ignoreObstacle(victim); 
		}
	} 
#ifdef DEBUG_LOGGING
	if( m_repeatCount >= 30 && strstr( getObject()->getTemplate()->getName().str(), "Ranger" ) != NULL )
	{
		static Int s_rangerSearches = 0;
		if( s_rangerSearches < 60 )
		{
			++s_rangerSearches;
			DEBUG_LOG(( "RANGER SEARCH frame %u: %u searches for (%.1f,%.1f) final %d, ignoring %u\n", TheGameLogic->getFrame(),
				(UnsignedInt)getObject()->getID(), m_requestedDestination.x, m_requestedDestination.y, (Int)m_isFinalGoal,
				(UnsignedInt)m_ignoreObstacleID ));
			if( s_rangerSearches <= 6 )
				TheAI->pathfinder()->debugChronicArea( getObject(), &m_requestedDestination, m_ignoreObstacleID );
		}
	}
#endif
	computePath(pathfinder, &m_requestedDestination);
#ifdef DEBUG_LOGGING
	if (m_repeatCount >= 20)
	{
		/* (G119) logging only: the answer a unit that asked the same 20 times or more in a row got */
		static Int s_chronicResultLines = 0;
		if (s_chronicResultLines < 300)
		{
			++s_chronicResultLines;
			PathNode *last = getPath() ? getPath()->getLastNode() : NULL;
			DEBUG_LOG(("PATH RESULT frame %u: '%s' %u at (%.0f,%.0f) asked (%.0f,%.0f): %s, found nothing %d, retry frame %u, repeat %d\n",
				TheGameLogic->getFrame(), getObject()->getTemplate()->getName().str(), (UnsignedInt)getObject()->getID(),
				getObject()->getPosition()->x, getObject()->getPosition()->y, m_requestedDestination.x, m_requestedDestination.y,
				getPath() ? "a path" : "no path", (Int)m_pathfindFoundNothing, m_queueForPathFrame, m_repeatCount));
			if (last)
				DEBUG_LOG(("PATH RESULT frame %u: '%s' %u: its path ends at (%.0f,%.0f)\n", TheGameLogic->getFrame(),
					getObject()->getTemplate()->getName().str(), (UnsignedInt)getObject()->getID(), last->getPosition()->x,
					last->getPosition()->y));
		}
	}
#endif
	if (m_isFinalGoal && isDoingGroundMovement() && getPath()) {
		TheAI->pathfinder()->updateGoal(getObject(), getPath()->getLastNode()->getPosition(),
			getPath()->getLastNode()->getLayer());
	}
	if (m_queueForPathFrame > TheGameLogic->getFrame()) {
		m_waitingForPath = TRUE;
	}
#ifdef SLEEPY_AI
	// if we're no longer waiting for a path, make sure we wake up right away!
	if (!m_waitingForPath)
	{
		wakeUpNow();
	}
#endif
}

/* Requests a path to be found.  Note that if it is possible to do it without having to use the 
pathfinder (air units just move point to point) it generates the path immediately.  Otherwise the path
will be processed when we get to the front of the pathfind queue. jba */
//-------------------------------------------------------------------------------------------------
/* (G87j, rules generation 5) A unit stuck where it stands asked for the same spot again a tenth of a second after
	 every search: on Rebirth Valley 48 one Laser Humvee did so five times a second for the last minutes of the match,
	 each search running to its 40,000-cell cap (9 ms) and handing back a route that ended where the Humvee stood;
	 another asked 149 times in 30 seconds at 14 ms a time, and the frame waited for them.  Now a search asked from the
	 same cell for the same cell as the one before it counts one more in a row, and the next request waits twice as
	 long as the last, from a tenth of a second up to two (EA waited one to two seconds before every repeat).  A unit
	 that moves on, or is sent somewhere else, asks after a tenth of a second as before.  Matches of an earlier rules
	 generation keep the tenth of a second throughout, so their replays and saves play as recorded. */
static void repeatCellOf( const Coord3D *pos, ICoord2D *cell )
{
	cell->x = (Int)floorf( pos->x / PATHFIND_CELL_SIZE_F );
	cell->y = (Int)floorf( pos->y / PATHFIND_CELL_SIZE_F );
}

Int AIUpdateInterface::repathGapFrames( const Coord3D *destination ) const
{
	const Int base = ConvertRetailFrames(3);
	if (destination == NULL || m_repeatCount <= 0 || TheGameLogic->getRulesGeneration() < RULES_GENERATION_G87J)
		return base;
	ICoord2D from, to;
	repeatCellOf( getObject()->getPosition(), &from );
	repeatCellOf( destination, &to );
	if (from.x != m_repeatFrom.x || from.y != m_repeatFrom.y || to.x != m_repeatTo.x || to.y != m_repeatTo.y)
		return base;
	const Int shift = m_repeatCount < 5 ? m_repeatCount : 5;
	const Int gap = base << shift;
	const Int cap = 2 * LOGICFRAMES_PER_SECOND;
	return gap < cap ? gap : cap;
}

void AIUpdateInterface::noteRepeatSearch( const Coord3D *destination )
{
	if (destination == NULL || TheGameLogic->getRulesGeneration() < RULES_GENERATION_G87J)
		return;
	ICoord2D from, to;
	repeatCellOf( getObject()->getPosition(), &from );
	repeatCellOf( destination, &to );
	if (from.x == m_repeatFrom.x && from.y == m_repeatFrom.y && to.x == m_repeatTo.x && to.y == m_repeatTo.y)
	{
		if (m_repeatCount < 30)
			++m_repeatCount;
	}
	else
	{
		m_repeatFrom = from;
		m_repeatTo = to;
		m_repeatCount = 0;
	}
}

void Pathfinder_noteSlowRepeatAsk( ObjectID id, const char *what );		// (G105c) diagnostics, AIPathfind.cpp

//-------------------------------------------------------------------------------------------------
/** (G107) Guarding this very spot now: a local fight's guards are found by their post when it moves. */
//-------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::isGuardingSpot( const Coord3D *spot ) const
{
	const AIStateMachine *machine = getStateMachine();
	if (machine == NULL || spot == NULL)
		return FALSE;
	const AIGuardState *guard = machine->getCurrentGuardState();
	const AIGuardMachine *guarding = guard ? guard->getGuardMachine() : NULL;
	if (guarding == NULL || guarding->getAreaToGuard() != NULL)
		return FALSE;
	const Coord3D *pos = guarding->getPositionToGuard();
	return pos->x == spot->x && pos->y == spot->y;
}

/// (G108) diagnostics, read and cleared by the pathfinder's 10-second PATHS lines (AIPathfind.cpp): step-aside orders to
/// stacked units given, and held back as too soon, to the cell the unit stands in, and to a spot it cannot walk straight to
Int TheUnstackStats[ 4 ] = { 0, 0, 0, 0 };
Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );		// GameLogic.cpp
/// (G108) rules generation 19's step-aside rule: in a match of 19 or later, or in a replay watched with "95:F" from its
/// frame F on (a timing run's switch: the replay goes its own way from F)
Bool AIUpdate_unstackRules( void )
{
	if (TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G108)
		return TRUE;
	static Int s_looked = 0;
	static UnsignedInt s_from = 0;
	static Bool s_forced = FALSE;
	if (!s_looked)
	{
		s_looked = 1;
		std::vector< UnsignedInt > values;
		if (GameLogic_autoTestCode( 95, &values ) && !values.empty())
		{
			s_forced = TRUE;
			s_from = values.back();
		}
	}
	return s_forced && TheGameLogic->getFrame() >= s_from;
}

/// (G109) diagnostics, read and cleared by the pathfinder's 10-second PATHS lines (AIPathfind.cpp): targets an attack path
/// found no firing spot for, and target picks that passed one over
Int TheUnreachableStats[ 6 ] = { 0, 0, 0, 0, 0, 0 };		// (G111) [2]: marked again for a minute, [3]: approach searches held back; (G112) [4]: holds after re-plans; (G113) [5]: picks that passed over older marks too
/* (G115a) logging only: why AI updates do not sleep.  An idle unit's state machine sleeps until its next look for
	 targets, yet a late 56-player match runs ~600 idle AI updates a tick.  With every tick timed ("84:2") each AI update
	 notes the state it began in, whether it asked for the next frame, and which part asked: the state machine, a
	 turret, the locomotor (and why), a finished waypoint, the dead state or a special column.  The 900-frame window
	 prints "AI SLEEP" lines (AIUpdate_printSleepProbe, called by GameLogic's MODULE KINDS window). */
Bool TheAISleepProbeOn = FALSE;
enum
{
	LOCO_WHY_UNKNOWN = 0, LOCO_WHY_IMMOBILE, LOCO_WHY_WAITING_PATH, LOCO_WHY_NO_LOCOMOTOR, LOCO_WHY_GOAL_ON_PATH,
	LOCO_WHY_GOAL_EXPLICIT, LOCO_WHY_GOAL_ANGLE, LOCO_WHY_FINAL_POSITION, LOCO_WHY_BLOCKED, LOCO_WHY_CONSTANT,
	LOCO_WHY_SLEEPS, LOCO_WHY_COUNT
};
static const char *const theLocoWhyNames[ LOCO_WHY_COUNT ] =
	{ "?", "immobile", "waitpath", "noloco", "path", "explicit", "angle", "final", "blocked", "constant", "sleeps" };
static UnsignedByte s_lastLocoWhy = LOCO_WHY_UNKNOWN;
struct AISleepProbe
{
	Int updates;			///< AI updates that began in this state
	Int none;					///< of them, returned UPDATE_SLEEP_NONE
	Int byMachine;		///< the state machine did not sleep, or an order after it made it go on
	Int byTurret;			///< a turret asked for the next frame
	Int byLocoTotal;	///< doLocomotor asked for the next frame
	Int byLoco[ LOCO_WHY_COUNT ];
	Int byWaypoint, byDead, bySpecial;
};
static AISleepProbe s_sleepProbe[ NUM_AI_STATES ];
enum { SLEEP_PROBE_TEMPLATES = 64 };
static const ThingTemplate *s_sleepProbeTmpl[ SLEEP_PROBE_TEMPLATES ];
static Int s_sleepProbeTmplCount[ SLEEP_PROBE_TEMPLATES ];
static Int s_sleepProbeTmplWhy[ SLEEP_PROBE_TEMPLATES ][ 4 ];		///< machine, turret, loco, other
static Int s_sleepProbeTmplUsed = 0;

static void AIUpdate_noteSleepProbe( Int state, const ThingTemplate *tmpl, Bool none, Bool machine, Bool turret,
	Int locoWhy, Bool locoNone, Bool waypoint, Bool dead, Bool special )
{
	if( state < 0 || state >= NUM_AI_STATES )
		return;
	AISleepProbe &p = s_sleepProbe[ state ];
	++p.updates;
	if( !none )
		return;
	++p.none;
	if( machine ) ++p.byMachine;
	if( turret ) ++p.byTurret;
	if( locoNone )
	{
		++p.byLocoTotal;
		++p.byLoco[ locoWhy >= 0 && locoWhy < LOCO_WHY_COUNT ? locoWhy : 0 ];
	}
	if( waypoint ) ++p.byWaypoint;
	if( dead ) ++p.byDead;
	if( special ) ++p.bySpecial;
	if( state != AI_IDLE || tmpl == NULL )
		return;
	Int t = 0;
	while( t < s_sleepProbeTmplUsed && s_sleepProbeTmpl[ t ] != tmpl )
		++t;
	if( t == s_sleepProbeTmplUsed )
	{
		if( t >= SLEEP_PROBE_TEMPLATES )
			return;
		s_sleepProbeTmpl[ t ] = tmpl;
		s_sleepProbeTmplCount[ t ] = 0;
		for( Int w = 0; w < 4; ++w )
			s_sleepProbeTmplWhy[ t ][ w ] = 0;
		++s_sleepProbeTmplUsed;
	}
	++s_sleepProbeTmplCount[ t ];
	++s_sleepProbeTmplWhy[ t ][ machine ? 0 : turret ? 1 : locoNone ? 2 : 3 ];
}

/* (G115f) logging only: getNextMoodTarget's scans (idle and the others) by template: scans, candidates handed to the
	 best-target pick, found, time - whether the idle scans' cost is many cheap scans or a few that gather hundreds */
enum { MOOD_SCAN_TEMPLATES = 64 };
static const ThingTemplate *s_moodScanTmpl[ MOOD_SCAN_TEMPLATES ];
static Int		s_moodScanCount[ MOOD_SCAN_TEMPLATES ];
static Int		s_moodScanFound[ MOOD_SCAN_TEMPLATES ];
static Int64	s_moodScanCandidates[ MOOD_SCAN_TEMPLATES ];
static Int64	s_moodScanTicks[ MOOD_SCAN_TEMPLATES ];
static Int		s_moodScanTmplUsed = 0;
static Int		s_moodScanIdle = 0, s_moodScanOther = 0;
static Int64	s_moodScanIdleTicks = 0, s_moodScanOtherTicks = 0, s_moodScanIdleCandidates = 0;
static void AIUpdate_noteMoodScan( const ThingTemplate *tmpl, Bool idle, Int64 ticks, Int candidates, Bool found )
{
	if( idle )
	{
		++s_moodScanIdle;
		s_moodScanIdleTicks += ticks;
		s_moodScanIdleCandidates += candidates;
	}
	else
	{
		++s_moodScanOther;
		s_moodScanOtherTicks += ticks;
	}
	if( tmpl == NULL )
		return;
	Int t = 0;
	while( t < s_moodScanTmplUsed && s_moodScanTmpl[ t ] != tmpl )
		++t;
	if( t == s_moodScanTmplUsed )
	{
		if( t >= MOOD_SCAN_TEMPLATES )
			return;
		s_moodScanTmpl[ t ] = tmpl;
		s_moodScanCount[ t ] = s_moodScanFound[ t ] = 0;
		s_moodScanCandidates[ t ] = s_moodScanTicks[ t ] = 0;
		++s_moodScanTmplUsed;
	}
	++s_moodScanCount[ t ];
	if( found )
		++s_moodScanFound[ t ];
	s_moodScanCandidates[ t ] += candidates;
	s_moodScanTicks[ t ] += ticks;
}

static void AIUpdate_printMoodScans( Int ticks )
{
	const Int64 freq = Clock_Ticks_Per_Second();
	if( ticks <= 0 || freq <= 0 )
		return;
	DEBUG_LOG(( "AI SCANS mood: idle %.1f scans a tick, %.3f ms a tick, %.1f candidates a scan; the other callers %.1f scans a tick, %.3f ms\n",
		(double)s_moodScanIdle / ticks, (double)s_moodScanIdleTicks * 1000.0 / freq / ticks,
		s_moodScanIdle > 0 ? (double)s_moodScanIdleCandidates / s_moodScanIdle : 0.0,
		(double)s_moodScanOther / ticks, (double)s_moodScanOtherTicks * 1000.0 / freq / ticks ));
	Bool taken[ MOOD_SCAN_TEMPLATES ];
	for( Int t = 0; t < s_moodScanTmplUsed; ++t )
		taken[ t ] = FALSE;
	char line[ 900 ];
	Int used = 0;
	line[ 0 ] = 0;
	for( Int rank = 0; rank < 16; ++rank )
	{
		Int best = -1;
		for( Int t = 0; t < s_moodScanTmplUsed; ++t )
			if( !taken[ t ] && ( best < 0 || s_moodScanTicks[ t ] > s_moodScanTicks[ best ] ) )
				best = t;
		if( best < 0 )
			break;
		taken[ best ] = TRUE;
		const Int n = s_moodScanCount[ best ];
		const Int wrote = snprintf( line + used, sizeof( line ) - used, " | %s %.1fx %.3f ms, %.0f cand, %.0f%% found",
			s_moodScanTmpl[ best ]->getName().str(), (double)n / ticks, (double)s_moodScanTicks[ best ] * 1000.0 / freq / ticks,
			n > 0 ? (double)s_moodScanCandidates[ best ] / n : 0.0, n > 0 ? 100.0 * s_moodScanFound[ best ] / n : 0.0 );
		if( wrote > 0 && wrote < (Int)sizeof( line ) - used )
			used += wrote;
		if( ( rank % 4 ) == 3 )
		{
			DEBUG_LOG(( "AI SCANS mood by template%s\n", line ));
			used = 0;
			line[ 0 ] = 0;
		}
	}
	if( used > 0 )
		DEBUG_LOG(( "AI SCANS mood by template%s\n", line ));
	s_moodScanTmplUsed = 0;
	s_moodScanIdle = s_moodScanOther = 0;
	s_moodScanIdleTicks = s_moodScanOtherTicks = s_moodScanIdleCandidates = 0;
}

/// (G115a) the window's "AI SLEEP" lines, then cleared; ticks: the window's timed ticks
void AIUpdate_printSleepProbe( Int ticks )
{
	AIUpdate_printMoodScans( ticks );		// (G115f)
	if( ticks <= 0 )
		return;
	Bool taken[ NUM_AI_STATES ];
	for( Int st = 0; st < NUM_AI_STATES; ++st )
		taken[ st ] = FALSE;
	for( Int rank = 0; rank < 10; ++rank )
	{
		Int best = -1;
		for( Int st = 0; st < NUM_AI_STATES; ++st )
			if( !taken[ st ] && s_sleepProbe[ st ].updates > 0 && ( best < 0 || s_sleepProbe[ st ].updates > s_sleepProbe[ best ].updates ) )
				best = st;
		if( best < 0 )
			break;
		taken[ best ] = TRUE;
		const AISleepProbe &p = s_sleepProbe[ best ];
		char loco[ 256 ];
		Int used = 0;
		loco[ 0 ] = 0;
		for( Int w = 0; w < LOCO_WHY_COUNT; ++w )
		{
			if( p.byLoco[ w ] == 0 )
				continue;
			const Int wrote = snprintf( loco + used, sizeof( loco ) - used, "%s%s %.1f", used ? ", " : "", theLocoWhyNames[ w ],
				(double)p.byLoco[ w ] / ticks );
			if( wrote > 0 && wrote < (Int)sizeof( loco ) - used )
				used += wrote;
		}
		DEBUG_LOG(( "AI SLEEP state %d: %.1f updates a tick, %.1f asked for the next frame: machine %.1f, turret %.1f, locomotor %.1f (%s), waypoint %.1f, dead %.1f, column %.1f\n",
			best, (double)p.updates / ticks, (double)p.none / ticks, (double)p.byMachine / ticks, (double)p.byTurret / ticks,
			(double)p.byLocoTotal / ticks, loco, (double)p.byWaypoint / ticks, (double)p.byDead / ticks, (double)p.bySpecial / ticks ));
	}
	// the idle state's templates that asked for the next frame, most first
	Bool tTaken[ SLEEP_PROBE_TEMPLATES ];
	for( Int t = 0; t < s_sleepProbeTmplUsed; ++t )
		tTaken[ t ] = FALSE;
	char line[ 900 ];
	Int used = 0;
	line[ 0 ] = 0;
	for( Int rank = 0; rank < 16; ++rank )
	{
		Int best = -1;
		for( Int t = 0; t < s_sleepProbeTmplUsed; ++t )
			if( !tTaken[ t ] && ( best < 0 || s_sleepProbeTmplCount[ t ] > s_sleepProbeTmplCount[ best ] ) )
				best = t;
		if( best < 0 )
			break;
		tTaken[ best ] = TRUE;
		const Int wrote = snprintf( line + used, sizeof( line ) - used, " | %s %.1f (m%.1f t%.1f l%.1f o%.1f)",
			s_sleepProbeTmpl[ best ]->getName().str(), (double)s_sleepProbeTmplCount[ best ] / ticks,
			(double)s_sleepProbeTmplWhy[ best ][ 0 ] / ticks, (double)s_sleepProbeTmplWhy[ best ][ 1 ] / ticks,
			(double)s_sleepProbeTmplWhy[ best ][ 2 ] / ticks, (double)s_sleepProbeTmplWhy[ best ][ 3 ] / ticks );
		if( wrote > 0 && wrote < (Int)sizeof( line ) - used )
			used += wrote;
		if( ( rank % 4 ) == 3 )
		{
			DEBUG_LOG(( "AI SLEEP idle by template%s\n", line ));
			used = 0;
			line[ 0 ] = 0;
		}
	}
	if( used > 0 )
		DEBUG_LOG(( "AI SLEEP idle by template%s\n", line ));
	for( Int st = 0; st < NUM_AI_STATES; ++st )
		memset( &s_sleepProbe[ st ], 0, sizeof( s_sleepProbe[ st ] ) );
	s_sleepProbeTmplUsed = 0;
}

/// (G109) how long a unit's own target picks pass over a target its attack path could not reach: ten seconds
static const UnsignedInt UNREACHABLE_PASS_OVER_FRAMES = 10 * LOGICFRAMES_PER_SECOND;
/// (G109) rules generation 20's unreachable targets: in a match of 20 or later (a replay can be switched to it with "47:F")
Bool AIUpdate_unreachableRules( void )
{
	return TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G109;
}

/// (G110) rules generation 21's guard orders: in a match of 21 or later (a replay can be switched to it with "47:F")
Bool AIUpdate_guardOrderRules( void )
{
	return TheGameLogic != NULL && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G110;
}

/// (G111) rules generation 22's guards at home in their area and minute-long pass-overs: in a match of 22 or later
Bool AIUpdate_rules22( void )
{
	return TheGameLogic != NULL && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G111;
}
/// (G112) rules generation 23's hold after a lost path re-planned again and again: in a match of 23 or later
Bool AIUpdate_rules23( void )
{
	return TheGameLogic != NULL && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G112;
}
/// (G113) rules generation 24: up to sixteen older unreachable targets are kept besides the last (getUnreachableVictims)
Bool AIUpdate_rules24( void )
{
	return TheGameLogic != NULL && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G113;
}
/// (G111) a target found unreachable again within this long after its pass-over ran out is passed over for a minute
static const UnsignedInt UNREACHABLE_AGAIN_WINDOW_FRAMES = 30 * LOGICFRAMES_PER_SECOND;
static const UnsignedInt UNREACHABLE_PASS_OVER_AGAIN_FRAMES = 60 * LOGICFRAMES_PER_SECOND;

/** (G110, rules generation 21) A guard order's kind is set after the old state has gone.  EA put it in one of two slots
	before clearing the machine and let the old state's exit move it into the slot the guard state reads
	(clearGuardTargetType); the retaliation and tunnel guards move the slots on their exit without having filled one, so
	an order given to a unit in either lost its kind, and so did every later order to that unit (the guard state's own
	exit then moved the empty slot in).  The guard then had no spot, unit or area and guarded the map's corner (0,0). */
/// (G110) diagnostics, read and cleared by the pathfinder's 10-second lines (AIPathfind.cpp): guard orders the old rules
/// would have lost (what the guard state reads after the old state's exit is not the order's kind; the unit then guarded
/// the map's corner), guards sent back to the map's corner, guards back to a guarded unit that is gone
Int TheGuardStats[ 4 ] = { 0, 0, 0, 0 };		// (G111) [3]: area guards home already (rules 22)
static void noteGuardOrderKept( const Object *obj, GuardTargetType read, GuardTargetType kind, UnsignedInt stateBefore )
{
	if (read == kind)
		return;
	++TheGuardStats[ 0 ];
#ifdef DEBUG_LOGGING
	static Int s_lines = 0, s_kept = 0;
	++s_kept;
	if (s_lines < 300)
	{
		++s_lines;
		static const char *const kinds[] = { "a spot", "a unit", "an area", "nothing" };
		DEBUG_LOG(( "GUARD ORDER KEPT frame %u: '%s' %u, in state %u when the order came, guards %s; the old rules read %s "
			"there and guarded the map's corner (%d so far)\n", TheGameLogic->getFrame(), obj->getTemplate()->getName().str(),
			(UnsignedInt)obj->getID(), stateBefore, kinds[ kind <= GUARDTARGET_NONE ? kind : GUARDTARGET_NONE ],
			kinds[ read <= GUARDTARGET_NONE ? read : GUARDTARGET_NONE ], s_kept ));
	}
#endif
}

/// (G110e) diagnostics: a guard order whose spot is the map's corner (0,0), with the call stack that gave it (the
/// guards still sent back to the corner under rules 21: no spot, unit or area)
Int GameMemory_stackOffsets( UnsignedInt64 *out, Int count );		// GameMemory.cpp
void AIUpdate_formatStack( char *out, Int size )
{
	UnsignedInt64 stack[ 16 ];
	const Int depth = GameMemory_stackOffsets( stack, 16 );
	Int at = 0;
	out[ 0 ] = 0;
	for( Int i = 0; i < depth && at < size - 13; ++i )
		at += snprintf( out + at, size - at, "%s%llx", i ? " " : "", (unsigned long long)stack[ i ] );
}
static void noteGuardOrderAtCorner( const Object *obj, CommandSourceType cmdSource, UnsignedInt stateBefore )
{
#ifdef DEBUG_LOGGING
	static Int s_lines = 0;
	if (s_lines >= 100)
		return;
	++s_lines;
	char frames[ 16 * 12 + 4 ];
	AIUpdate_formatStack( frames, sizeof( frames ) );
	DEBUG_LOG(( "GUARD ORDER AT THE CORNER frame %u: '%s' %u told to guard (0,0) by command source %d, in state %u; stack %s\n",
		TheGameLogic->getFrame(), obj->getTemplate()->getName().str(), (UnsignedInt)obj->getID(), (Int)cmdSource, stateBefore,
		frames ));
#endif
}

ObjectID AIUpdateInterface::getUnreachableVictim( void ) const
{
	if (m_unreachableVictim == INVALID_ID || !AIUpdate_unreachableRules() || TheGameLogic->getFrame() >= m_unreachableUntil)
		return INVALID_ID;
	return m_unreachableVictim;
}

/* (G113, rules generation 24) Every target our own picks pass over now: the last one first, then the older ones still
	 running.  Before rules 24 only the last one. */
Int AIUpdateInterface::getUnreachableVictims( ObjectID *ids, Int maxIds ) const
{
	Int count = 0;
	const ObjectID last = getUnreachableVictim();
	if (last != INVALID_ID && count < maxIds)
		ids[ count++ ] = last;
	if (!AIUpdate_rules24())
		return count;
	const UnsignedInt now = TheGameLogic->getFrame();
	for (Int i = 0; i < UNREACHABLE_OLDER && count < maxIds; ++i)
	{
		if (m_unreachableOlder[ i ] != INVALID_ID && m_unreachableOlder[ i ] != last && now < m_unreachableOlderUntil[ i ])
			ids[ count++ ] = m_unreachableOlder[ i ];
	}
	return count;
}

Bool AIUpdateInterface::isUnreachableVictim( ObjectID id ) const
{
	if (id == INVALID_ID)
		return FALSE;
	if (getUnreachableVictim() == id)
		return TRUE;
	if (!AIUpdate_rules24())
		return FALSE;
	const UnsignedInt now = TheGameLogic->getFrame();
	for (Int i = 0; i < UNREACHABLE_OLDER; ++i)
	{
		if (m_unreachableOlder[ i ] == id && now < m_unreachableOlderUntil[ i ])
			return TRUE;
	}
	return FALSE;
}

/* (G113) The last mark, still running, moves to the older ones when another target is marked: into a free or run-out
	 place, else in place of the one that runs out soonest, if that one runs out before this one does. */
void AIUpdateInterface::keepOlderUnreachable( ObjectID id, UnsignedInt until )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	Int place = -1;
	for (Int i = 0; i < UNREACHABLE_OLDER; ++i)
	{
		if (m_unreachableOlder[ i ] == INVALID_ID || now >= m_unreachableOlderUntil[ i ])
		{
			place = i;
			break;
		}
	}
	if (place < 0)
	{
		place = 0;
		for (Int i = 1; i < UNREACHABLE_OLDER; ++i)
		{
			if (m_unreachableOlderUntil[ i ] < m_unreachableOlderUntil[ place ])
				place = i;
		}
		if (m_unreachableOlderUntil[ place ] >= until)
			return;
	}
	m_unreachableOlder[ place ] = id;
	m_unreachableOlderUntil[ place ] = until;
}

/* (G108, rules generation 19) Two idle units on top of each other are each told to step aside to the nearest spot they
	 may stand on (processCollision).  When that spot is the cell the unit already stands in, or one it cannot walk to in a
	 straight line, the order ran a path search that came to nothing - a capped 17 ms one when the unit stands in a corner
	 of the map it cannot leave - and the next touch, a few frames later, gave the order again: two GLA Angry Mob members
	 did so 3,700 times in eight minutes of the 35-minute Hotstepper test.  Now such an order is given only when the spot
	 is another cell, the straight line there is passable for the unit, and it was not given in the last two seconds. */
Bool AIUpdateInterface::mayUnstackTo( const Coord3D *safe )
{
	if (!AIUpdate_unstackRules())
		return TRUE;
	enum { UNSTACK_ORDER_GAP = 2 * LOGICFRAMES_PER_SECOND };
	const UnsignedInt now = TheGameLogic->getFrame();
	if (m_unstackOrderFrame != 0 && now < m_unstackOrderFrame + UNSTACK_ORDER_GAP)
	{
		++TheUnstackStats[ 1 ];
		return FALSE;
	}
	const Coord3D *pos = getObject()->getPosition();
	if ((Int)floorf( pos->x / PATHFIND_CELL_SIZE_F ) == (Int)floorf( safe->x / PATHFIND_CELL_SIZE_F )
			&& (Int)floorf( pos->y / PATHFIND_CELL_SIZE_F ) == (Int)floorf( safe->y / PATHFIND_CELL_SIZE_F ))
	{
		++TheUnstackStats[ 2 ];
		return FALSE;
	}
	if (!TheAI->pathfinder()->isLinePassable( getObject(), m_locomotorSet.getValidSurfaces(), getObject()->getLayer(),
			*pos, *safe, false, true ))
	{
		++TheUnstackStats[ 3 ];
		return FALSE;
	}
	m_unstackOrderFrame = now;
	++TheUnstackStats[ 0 ];
	return TRUE;
}

/* (G106, rules generation 17) A ground unit on an attack move, or attacking its way along a waypoint path, stops for
	 every fight, and when the fight is over it asked for its whole way again: the same spot, from where it had stopped.
	 In a 64-player Hotstepper match the units bound for the map's middle - Mini-Gunners, Quad Cannons, Gattling
	 Tanks - did it after every short fight, every 3 to 30 frames, and each search ran to 10-16 ms: nearly half the frames
	 over 33 ms late in the match were those.  The path it had still leads there from where it stands, so it is kept
	 aside when the fight stops it, and handed back when it asks for that spot again - from within KEPT_PATH_CELLS of
	 where it stopped, within KEPT_PATH_FRAMES, not stuck and not in a group move with a planned lane.  Anything else
	 searches as before, and the kept path is dropped. */
Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );		// GameLogic.cpp
/// (G106) diagnostics, read and cleared by the pathfinder's 10-second PATHS lines (AIPathfind.cpp): paths kept, walked on
/// along again, and dropped because the unit had moved, the fight ran too long, it asked for another spot, or else
Int TheKeptPathStats[ 6 ] = { 0, 0, 0, 0, 0, 0 };
/// (G106) rules generation 17's kept paths: in a match of 17 or later, or in a replay watched with "93:F" from its frame F
/// on (a timing run's switch: the replay goes its own way from F)
Bool AIUpdate_keptPathRules( void )
{
	if (TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G106)
		return TRUE;
	static Int s_looked = 0;
	static UnsignedInt s_from = 0;
	static Bool s_forced = FALSE;
	if (!s_looked)
	{
		s_looked = 1;
		std::vector< UnsignedInt > values;
		if (GameLogic_autoTestCode( 93, &values ) && !values.empty())
		{
			s_forced = TRUE;
			s_from = values.back();
		}
	}
	return s_forced && TheGameLogic->getFrame() >= s_from;
}

void AIUpdateInterface::keepPathForResume( const Coord3D *stoodAt, UnsignedInt sinceFrame, Bool destroyIfNotKept )
{
	if (!AIUpdate_keptPathRules())
	{
		dropKeptPath();
		if (destroyIfNotKept)
			destroyPath();
		return;
	}
	if (m_path != NULL && !m_waitingForPath && !m_isAttackPath && !m_isApproachPath && !m_isSafePath &&
			isDoingGroundMovement() && m_path->getLastNode() != NULL && stoodAt != NULL)
	{
		dropKeptPath();
		++TheKeptPathStats[ 0 ];		// diagnostics
		m_keptPath = m_path;
		m_path = NULL;			// so the destroyPath below leaves it alone, and does the rest of what it does
		m_keptAt = *stoodAt;
		m_keptDest = m_requestedDestination;
		m_keptFrame = sinceFrame;
		m_keptFinal = m_isFinalGoal;
		destroyPath();
		return;
	}
	// nothing of its own walk to keep: a fight straight after a fight keeps what the first one kept
	if (destroyIfNotKept)
		destroyPath();
}

void AIUpdateInterface::dropKeptPath( void )
{
	if (m_keptPath != NULL)
		m_keptPath->deleteInstance();
	m_keptPath = NULL;
}

/// (G106) how far pos is from the path's line, its nodes one after another (squared)
static Real keptPathDistSqr( Path *path, const Coord3D *pos )
{
	Real best = 1.0e30f;
	const PathNode *node = path->getFirstNode();
	if (node == NULL)
		return best;
	for (const PathNode *next = node->getNext(); next != NULL; node = next, next = next->getNext())
	{
		const Coord3D *a = node->getPosition();
		const Coord3D *b = next->getPosition();
		const Real abx = b->x - a->x;
		const Real aby = b->y - a->y;
		const Real len2 = abx * abx + aby * aby;
		Real t = 0.0f;
		if (len2 > 0.0f)
		{
			t = ((pos->x - a->x) * abx + (pos->y - a->y) * aby) / len2;
			if (t < 0.0f) t = 0.0f;
			if (t > 1.0f) t = 1.0f;
		}
		const Real ex = a->x + t * abx - pos->x;
		const Real ey = a->y + t * aby - pos->y;
		const Real d2 = ex * ex + ey * ey;
		if (d2 < best)
			best = d2;
	}
	return best;
}

Bool AIUpdateInterface::resumeKeptPath( const Coord3D *destination, Bool isFinalGoal )
{
	Path *kept = m_keptPath;
	m_keptPath = NULL;
	if (kept == NULL)
		return FALSE;
	const UnsignedInt now = TheGameLogic->getFrame();
	const Coord3D *pos = getObject()->getPosition();
	const Real dx = pos->x - m_keptAt.x;
	const Real dy = pos->y - m_keptAt.y;
	const Real radius = KEPT_PATH_CELLS * PATHFIND_CELL_SIZE_F;
	ICoord2D askedCell, keptCell;
	askedCell.x = askedCell.y = -1;
	if (destination != NULL)
		repeatCellOf( destination, &askedCell );
	repeatCellOf( &m_keptDest, &keptCell );
	// where it stopped, or anywhere by the path's line (shoved a little along it while it fought)
	const Bool closeBy = (dx * dx + dy * dy <= radius * radius) || keptPathDistSqr( kept, pos ) <= radius * radius;	// ("near" is a Windows macro)
	const Bool late = (now < m_keptFrame || now - m_keptFrame > (UnsignedInt)KEPT_PATH_FRAMES);
	// the same spot: its cell or the next, as adjusting the destination again can shift it a cell
	const Bool otherSpot = (destination == NULL || abs( askedCell.x - keptCell.x ) > 1 || abs( askedCell.y - keptCell.y ) > 1);
	if (!AIUpdate_keptPathRules() || late || !closeBy || otherSpot || isFinalGoal != m_keptFinal ||
			m_isBlockedAndStuck || !m_crowdPlanned.empty() || !isDoingGroundMovement())
	{
		++TheKeptPathStats[ otherSpot ? 4 : (!closeBy ? 2 : (late ? 3 : 5)) ];		// diagnostics
		kept->deleteInstance();
		return FALSE;
	}
	++TheKeptPathStats[ 1 ];		// diagnostics
	Pathfinder_noteSlowRepeatAsk( getObject()->getID(), "resumed" );		// (G105c) diagnostics
	// as computePath takes a new path, without the search
	destroyPath();
	m_path = kept;
	m_path->invalidateCachedPointOnPath();
	if (getCurLocomotor() && getCurLocomotor()->isUltraAccurate())
		m_path->updateLastNode( destination );
	setLocomotorGoalPositionOnPath();
	m_waitingForPath = FALSE;
	m_pathfindFoundNothing = FALSE;
	m_pathTimestamp = now;
	m_blockedFrames = 0;
	m_isBlockedAndStuck = FALSE;
	return TRUE;
}

void AIUpdateInterface::requestPath( Coord3D *destination, Bool isFinalGoal ) 
{
	Pathfinder_noteSlowRepeatAsk( getObject()->getID(), "requestPath" );		// (G105c) diagnostics
#ifdef DEBUG_LOGGING
	/* (G121) logging only: who keeps asking for the same path.  A unit whose last 30 searches or more all asked from
		 the same cell for the same cell (the early Rangers by their rally points) logs the caller's stack, once every 20
		 seconds a unit, 150 lines in all; the offsets name functions with the build's generals.map (tools/symsamples.py).
		 A table of fixed size by object id, no heap. */
	if( m_repeatCount >= 30 )
	{
		static Int s_chronicLines = 0;
		static UnsignedInt s_chronicId[ 64 ], s_chronicFrame[ 64 ];
		const UnsignedInt id = (UnsignedInt)getObject()->getID();
		const UnsignedInt now = TheGameLogic->getFrame();
		const Int slot = (Int)( id % 64 );
		if( s_chronicLines < 150 && ( s_chronicId[ slot ] != id || now - s_chronicFrame[ slot ] >= 20 * LOGICFRAMES_PER_SECOND ) )
		{
			++s_chronicLines;
			s_chronicId[ slot ] = id;
			s_chronicFrame[ slot ] = now;
			char stack[ 16 * 12 + 4 ];
			AIUpdate_formatStack( stack, (Int)sizeof( stack ) );
			DEBUG_LOG(( "CHRONIC ASK frame %u: '%s' %u state %d at (%.0f,%.0f) asks (%.0f,%.0f) again, repeat %d, path %d, waiting %d; stack %s\n",
				now, getObject()->getTemplate()->getName().str(), id, (Int)getCurrentStateID(), getObject()->getPosition()->x,
				getObject()->getPosition()->y, destination->x, destination->y, m_repeatCount, getPath() ? 1 : 0, (Int)m_waitingForPath, stack ));
		}
	}
#endif

	if (m_locomotorSet.getValidSurfaces() == 0) {
		DEBUG_CRASH(("Attempting to path immobile unit."));
	}
#ifdef DEBUG_LOGGING
	/* (G121c) logging only: every ask of a Ranger that asked the same 30 times or more, with the obstacle it ignores */
	if( m_repeatCount >= 30 && strstr( getObject()->getTemplate()->getName().str(), "Ranger" ) != NULL )
	{
		static Int s_rangerAsks = 0;
		if( s_rangerAsks < 80 )
		{
			++s_rangerAsks;
			char stack[ 16 * 12 + 4 ];
			AIUpdate_formatStack( stack, (Int)sizeof( stack ) );
			DEBUG_LOG(( "RANGER ASK frame %u: %u asks (%.1f,%.1f) final %d, ignoring %u, state %d, path timestamp %u, queue frame %u; stack %s\n",
				TheGameLogic->getFrame(), (UnsignedInt)getObject()->getID(), destination->x, destination->y, (Int)isFinalGoal,
				(UnsignedInt)m_ignoreObstacleID, (Int)getCurrentStateID(), m_pathTimestamp, m_queueForPathFrame, stack ));
		}
	}
#endif

	//DEBUG_LOG(("Request Frame %d, obj %s %x\n", TheGameLogic->getFrame(), getObject()->getTemplate()->getName().str(), getObject()));
	m_requestedDestination = *destination;
	m_isFinalGoal = isFinalGoal;
	CRCDEBUG_LOG(("AIUpdateInterface::requestPath() - m_isAttackPath = FALSE for object %d\n", getObject()->getID()));
	m_isAttackPath = FALSE;	
	m_requestedVictimID = INVALID_ID;	
	m_isApproachPath = FALSE;
	m_isSafePath = FALSE;
	if (canComputeQuickPath()) {
		dropKeptPath();		// (G106) a ground walk's path is no use to a flyer
		computeQuickPath(destination);
		return;
	}
	// (G106, rules generation 17) the walk a fight stopped goes on along the path it had: see keepPathForResume
	if (m_keptPath != NULL && resumeKeptPath(destination, isFinalGoal))
		return;
	m_waitingForPath = TRUE;
	const UnsignedInt gap = (UnsignedInt)repathGapFrames(destination);		// (G87j) a tenth of a second, longer for the same ask again
	if (m_pathTimestamp > TheGameLogic->getFrame()-gap) {
		/* Requesting path very quickly.  Can cause a spin. The spin needs a gap between two
			 paths, not the one or two seconds EA waited here, which left a unit that had just been
			 given a second order standing still or walking the old path until the timer ran out. So
			 the request waits out the rest of the tenth of a second and no longer. */
		setQueueForPathTime((Int)(m_pathTimestamp + gap - TheGameLogic->getFrame()));
		// See if it has been too soon.
		// jba intense debug
		//DEBUG_LOG(("Info - RePathing very quickly %d, %d.\n", m_pathTimestamp, TheGameLogic->getFrame()));
		if (m_path && m_isBlockedAndStuck) {
			setIgnoreCollisionTime(2*LOGICFRAMES_PER_SECOND);
			m_blockedFrames = 0;
			m_isBlocked = FALSE;
			m_isBlockedAndStuck = FALSE;
		}
		return;
	}
	queueForPathOrRetry();

}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::requestAttackPath( ObjectID victimID, const Coord3D* victimPos ) 
{
	Pathfinder_noteSlowRepeatAsk( getObject()->getID(), "requestAttackPath" );		// (G105c) diagnostics
	if (m_locomotorSet.getValidSurfaces() == 0) {
		DEBUG_CRASH(("Attempting to path immobile unit."));
	}
	CRCDEBUG_LOG(("AIUpdateInterface::requestAttackPath() - m_isAttackPath = TRUE for object %d\n", getObject()->getID()));
	m_requestedDestination = *victimPos;
	m_requestedVictimID = victimID;	
	m_isAttackPath = TRUE;
	m_isApproachPath = FALSE;
	m_isSafePath = FALSE;
	m_waitingForPath = TRUE;
	const UnsignedInt gap = (UnsignedInt)repathGapFrames(victimPos);		// (G87j)
	if (m_pathTimestamp > TheGameLogic->getFrame()-gap) {
		/* Requesting path very quickly.  Can cause a spin. */
		setQueueForPathTime((Int)(m_pathTimestamp + gap - TheGameLogic->getFrame()));
		setLocomotorGoalNone();
		return;
	}
	queueForPathOrRetry();
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::requestApproachPath( Coord3D *destination ) 
{
	Pathfinder_noteSlowRepeatAsk( getObject()->getID(), "requestApproachPath" );		// (G105c) diagnostics
	if (m_locomotorSet.getValidSurfaces() == 0) {
		DEBUG_CRASH(("Attempting to path immobile unit."));
	}
	m_requestedDestination = *destination;
	m_isFinalGoal = TRUE;
	CRCDEBUG_LOG(("AIUpdateInterface::requestApproachPath() - m_isAttackPath = FALSE for object %d\n", getObject()->getID()));
	m_isAttackPath = FALSE;	
	m_requestedVictimID = INVALID_ID;	
	m_isApproachPath = TRUE;
	m_isSafePath = FALSE;
	m_waitingForPath = TRUE;
	const UnsignedInt gap = (UnsignedInt)repathGapFrames(destination);		// (G87j)
	if (m_pathTimestamp > TheGameLogic->getFrame()-gap) {
		/* Requesting path very quickly.  Can cause a spin. */
		setQueueForPathTime((Int)(m_pathTimestamp + gap - TheGameLogic->getFrame()));
		return;
	}
	queueForPathOrRetry();
}

//-------------------------------------------------------------------------------------------------
// Requests a safe path away from the repulsor.
void AIUpdateInterface::requestSafePath( ObjectID repulsor ) 
{
	if (repulsor != m_repulsor1) {
		m_repulsor2 = m_repulsor1; // save the prior repulsor.
	}
	m_repulsor1 = repulsor;	
	m_isFinalGoal = FALSE;
	CRCDEBUG_LOG(("AIUpdateInterface::requestSafePath() - m_isAttackPath = FALSE for object %d\n", getObject()->getID()));
	m_isAttackPath = FALSE;	
	m_requestedVictimID = INVALID_ID;	
	m_isApproachPath = FALSE;
	m_isSafePath = TRUE;
	m_waitingForPath = TRUE;
	if (m_pathTimestamp > TheGameLogic->getFrame()-ConvertRetailFrames(3)) {
		/* Requesting path very quickly.  Can cause a spin. */
		setQueueForPathTime(repathDebounceFrames());
		return;
	}
	queueForPathOrRetry();
}

enum {WAYPOINT_PATH_LIMIT=1024};
//-------------------------------------------------------------------------------------------------
// 
void AIUpdateInterface::setPathFromWaypoint(const Waypoint *way, const Coord2D *offset) 
{
	destroyPath();
	m_path = newInstance(Path);
	Coord3D pos = *getObject()->getPosition();
	m_path->prependNode( &pos, LAYER_GROUND );
	m_path->markOptimized();
	int count = 0;
	while (way) {
		Coord3D wayPos = *way->getLocation();
		wayPos.x += offset->x;
		wayPos.y += offset->y;
		if (way->getLink(0) == NULL) {
			TheAI->pathfinder()->snapPosition(getObject(), &wayPos);
		}
		m_path->appendNode( &wayPos, LAYER_GROUND );
		way = way->getLink(0);
		count++;
		if (count>WAYPOINT_PATH_LIMIT) break;
	}
	m_waitingForPath = FALSE;	 
	TheAI->pathfinder()->setDebugPath(m_path);
#ifdef SLEEPY_AI
	// if we're no longer waiting for a path, make sure we wake up right away!
	wakeUpNow();
#endif
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::onObjectCreated()
{
	// create the behavior state machine.
	// can't do this in the ctor because makeStateMachine is a protected virtual func,
	// and overrides to virtual funcs don't exist in our ctor. (look it up.)
	if (m_stateMachine == NULL)
	{
		m_stateMachine = makeStateMachine();
		m_stateMachine->initDefaultState();
	}
}

//-------------------------------------------------------------------------------------------------
AIUpdateInterface::~AIUpdateInterface( void )
{
	m_locomotorSet.clear();
	m_curLocomotor = NULL;

	if( m_stateMachine ) {
		m_stateMachine->halt();
		m_stateMachine->deleteInstance();
	}

	for (int i = 0; i < MAX_TURRETS; i++)
	{
		if (m_turretAI[i])
			m_turretAI[i]->deleteInstance();
		m_turretAI[i] = NULL;
	}
	m_stateMachine = NULL;

	// destroy the current path. (destroyPath is NULL savvy)
	destroyPath();
	dropKeptPath();		// (G106)

}

//=============================================================================
void AIUpdateInterface::setTurretTargetObject(WhichTurretType tur, Object* o, Bool forceAttacking)
{
	if (m_turretAI[tur])
	{
		m_turretAI[tur]->setTurretTargetObject(o, forceAttacking);
	}
}

//=============================================================================
Object* AIUpdateInterface::getTurretTargetObject( WhichTurretType tur, Bool clearDeadTargets )
{
	if( m_turretAI[ tur ] )
	{
		Object *obj;
		Coord3D pos;
		if( m_turretAI[ tur ]->friend_getTurretTarget( obj, pos, clearDeadTargets ) == TARGET_OBJECT )
		{
			return obj;
		}
	}
	return NULL;
}

//=============================================================================
void AIUpdateInterface::setTurretTargetPosition(WhichTurretType tur, const Coord3D* pos)
{
	if (m_turretAI[tur])
	{
		m_turretAI[tur]->setTurretTargetPosition(pos);
	}
}

//=============================================================================
void AIUpdateInterface::setTurretEnabled(WhichTurretType tur, Bool enabled)
{
	if (m_turretAI[tur])
	{
		m_turretAI[tur]->setTurretEnabled( enabled );
	}
}

//=============================================================================
void AIUpdateInterface::recenterTurret(WhichTurretType tur)
{
	if (m_turretAI[tur])
	{
		m_turretAI[tur]->recenterTurret();
	}
}

//=============================================================================
void AIUpdateInterface::stopTurretsTurning()
{
	for (Int i = 0; i < MAX_TURRETS; ++i)
	{
		if (m_turretAI[i])
		{
			m_turretAI[i]->stopTurning();
		}
	}
}

//=============================================================================
Bool AIUpdateInterface::isTurretEnabled( WhichTurretType tur ) const
{
	if( m_turretAI[ tur ] )
	{
		return m_turretAI[ tur ]->isTurretEnabled();
	}
	return FALSE;
}

//=============================================================================
Bool AIUpdateInterface::isTurretInNaturalPosition(WhichTurretType tur) const
{
	if (m_turretAI[tur])
	{
		return m_turretAI[tur]->isTurretInNaturalPosition();
	}
	return FALSE;
}

//=============================================================================
Bool AIUpdateInterface::isWeaponSlotOnTurretAndAimingAtTarget(WeaponSlotType wslot, const Object* victim) const
{
	for (int i = 0; i < MAX_TURRETS; i++)
	{
		if (m_turretAI[i] && m_turretAI[i]->isWeaponSlotOnTurret(wslot))
		{
			return m_turretAI[i]->isTryingToAimAtTarget(victim);
		}
	}
	return FALSE;
}

//=============================================================================
Bool AIUpdateInterface::getTurretRotAndPitch(WhichTurretType tur, Real* turretAngle, Real* turretPitch) const
{
	if (m_turretAI[tur])
	{
		if (turretAngle)
			*turretAngle = m_turretAI[tur]->getTurretAngle();
		if (turretPitch)
			*turretPitch = m_turretAI[tur]->getTurretPitch();
		return TRUE;
	}
	return FALSE;
}

//=============================================================================
Real AIUpdateInterface::getTurretTurnRate(WhichTurretType tur) const
{
	return (tur != TURRET_INVALID && m_turretAI[tur] != NULL) ?
					m_turretAI[tur]->getTurnRate() :
					0.0f;
}

//=============================================================================
/**
	Which turret the current attack aims with, and whether that leaves the nose to do it. A gun with no
	turret, or on one that cannot turn, aims with the nose; but while its clip reloads it cannot fire,
	so a turret that turns does the aiming instead and the nose is free. That is the Comanche between
	missile volleys, its pod reloading for fifteen seconds while the chin gun keeps firing.
*/
WhichTurretType AIUpdateInterface::getAimingTurret(Bool *noseAims) const
{
	WhichTurretType tur = getWhichTurretForCurWeapon();
	if (getTurretTurnRate(tur) != 0.0f)
	{
		*noseAims = FALSE;
		return tur;
	}

	// the turret is found first: Weapon::getStatus refreshes the weapon's saved status, so it is asked
	// only of a unit that has somewhere else to aim from
	for (Int i = 0; i < MAX_TURRETS; ++i)
	{
		if (getTurretTurnRate((WhichTurretType)i) != 0.0f)
		{
			const Weapon *weapon = getObject()->getCurrentWeapon();
			if (weapon && weapon->getStatus() == RELOADING_CLIP)
			{
				*noseAims = FALSE;
				return (WhichTurretType)i;
			}
			break;
		}
	}

	*noseAims = TRUE;
	return tur;
}

//=============================================================================
/// how far the body has to turn to bring a target at relAngle into turret tur's arc (TurretAI::getArcShortfall)
Real AIUpdateInterface::getTurretArcShortfall(WhichTurretType tur, Real relAngle) const
{
	return (tur != TURRET_INVALID && m_turretAI[tur] != NULL) ?
					m_turretAI[tur]->getArcShortfall(relAngle) :
					0.0f;
}

//=============================================================================
WhichTurretType AIUpdateInterface::getWhichTurretForCurWeapon() const
{
	for (int i = 0; i < MAX_TURRETS; ++i)
		if (m_turretAI[i] && m_turretAI[i]->isOwnersCurWeaponOnTurret())
			return (WhichTurretType)i;

	return TURRET_INVALID;
}

//=============================================================================
WhichTurretType AIUpdateInterface::getWhichTurretForWeaponSlot(WeaponSlotType wslot, Real* turretAngle, Real* turretPitch) const
{
	for (int i = 0; i < MAX_TURRETS; ++i)
	{
		if (m_turretAI[i] && m_turretAI[i]->isWeaponSlotOnTurret(wslot))
		{
			if (turretAngle)
				*turretAngle = m_turretAI[i]->getTurretAngle();
			if (turretPitch)
				*turretPitch = m_turretAI[i]->getTurretPitch();

			return (WhichTurretType)i;
		}
	}
	return TURRET_INVALID;
}

//=============================================================================
Real AIUpdateInterface::getCurLocomotorSpeed() const
{
	if (m_curLocomotor != NULL)
		return m_curLocomotor->getMaxSpeedForCondition(getObject()->getBodyModule()->getDamageState());

	DEBUG_LOG(("no current locomotor!"));
	return 0.0f;
}

//=============================================================================
void AIUpdateInterface::setLocomotorUpgrade(Bool set)
{
	m_upgradedLocomotors = set;
	if (m_curLocomotorSet == LOCOMOTORSET_NORMAL || m_curLocomotorSet == LOCOMOTORSET_NORMAL_UPGRADED)
		chooseLocomotorSet(LOCOMOTORSET_NORMAL);
}

//=============================================================================
Bool AIUpdateInterface::chooseLocomotorSet(LocomotorSetType wst)
{
	DEBUG_ASSERTCRASH(wst != LOCOMOTORSET_NORMAL_UPGRADED, ("never pass LOCOMOTORSET_NORMAL_UPGRADED here"));
	if (wst == LOCOMOTORSET_NORMAL && m_upgradedLocomotors)
		wst = LOCOMOTORSET_NORMAL_UPGRADED;

	if (wst == m_curLocomotorSet)
		return TRUE;

	if (chooseLocomotorSetExplicit(wst))
	{
		chooseGoodLocomotorFromCurrentSet();
		return TRUE;
	}

	return FALSE;
}

//=============================================================================
// this should only be called by load/save, or by chooseLocomotorSet.
// it does no sanity checking; it just jams it in.
Bool AIUpdateInterface::chooseLocomotorSetExplicit(LocomotorSetType wst)
{
	const LocomotorTemplateVector* set = getAIUpdateModuleData()->findLocomotorTemplateVector(wst);
	if (set)
	{
		// A dying aircraft keeps the locomotor it has. JetSlowDeathBehavior grounds a wreck by taking the
		// lift and the turn rate off the current Locomotor instance, and a rebuild from the templates
		// (the jet's attack or return set timing out, say) hands the wreck full lift back and it flies
		// on. LOCOMOTORSET_INVALID is a set not built yet, which loadPostProcess still has to build.
		const Object* obj = getObject();
		if (m_curLocomotorSet != LOCOMOTORSET_INVALID && obj->isEffectivelyDead() && obj->isKindOf(KINDOF_AIRCRAFT))
			return FALSE;

		m_locomotorSet.clear();
		m_curLocomotor = NULL;
		for (Int i = 0; i < set->size(); ++i)
		{
			const LocomotorTemplate* lt = set->at(i);
			if (lt)
				m_locomotorSet.addLocomotor(lt);
		}
		m_locomotorSet.setSpeedScale(obj->getTemplate()->getSpeedScale());
		m_curLocomotorSet = wst;
		if (getObject()->getPhysics() != NULL)		// (G310)
			getObject()->getPhysics()->setKeepsOffWalls( goesUpNoWall() );
		return TRUE;
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
/* (G131, exact) GameLogic::lookAheadInSchedule: a few units ahead of its turn, the memory an AI's update will read is asked for,
	 so that it is there when the turn comes.  Two thirds of a tick late in a big match was the processor waiting for memory.
	 Hints only, on addresses that may be NULL: nothing is changed, and nothing but this unit's own pointers is read. */
static inline void prefetchAhead( const void *at, Int bytes )
{
	for( const char *line = (const char *)at, *end = line + bytes; line < end; line += 64 )
		OBJECT_PREFETCH( line );
}

void AIUpdateInterface::prefetchSatellites() const
{
	const UnsignedInt parts = TheLookAheadParts;		// (G167)
	prefetchAhead( m_stateMachine, ( parts & LOOK_MACHINE ) ? 192 : 128 );
	prefetchAhead( m_curLocomotor, ( parts & LOOK_LOCOMOTOR ) ? 128 : 64 );
	if( m_path != NULL && ( parts & LOOK_PATH ) )
		prefetchAhead( m_path, 128 );
	for( Int i = 0; i < MAX_TURRETS; ++i )
		if( m_turretAI[ i ] != NULL )
			prefetchAhead( m_turretAI[ i ], ( parts & LOOK_TURRETS ) ? 256 : 128 );
}

/* (G157) Six of its nineteen lines are for a guard, a waypoint queue, a route kept for later, victims out of reach, a garrison search,
	 a tunnel trip, a salvage crate: an update on the road or in a fight passes them by, and every line asked for takes one of the
	 processor's sixteen places for what is on its way. */
void AIUpdateInterface::prefetchBlock( const AIUpdateInterface *ai )
{
	const char *own = (const char *)ai;
	const char *guard = (const char *)&ai->m_guardRadius, *path = (const char *)&ai->m_waypointCount - 63;
	const char *orders = (const char *)&ai->m_requestedDestination, *ground = (const char *)&ai->m_ignoreObstacleID - 63;
	const char *trips = (const char *)&ai->m_exitProductionRallyPoint, *roads = (const char *)&ai->m_locomotorSet - 63;
	for( const char *line = own, *end = own + sizeof( AIUpdateInterface ); line < end; line += 64 )
		if( !( line >= guard && line < path ) && !( line >= orders && line < ground ) && !( line >= trips && line < roads ) )
			OBJECT_PREFETCH( line );
}

void AIUpdateInterface::prefetchForTouch() const
{
	OBJECT_PREFETCH( this );
	OBJECT_PREFETCH( &m_stateMachine );
	OBJECT_PREFETCH( &m_ignoreObstacleID );
	OBJECT_PREFETCH( &m_ignoreCollisionsUntil );
	OBJECT_PREFETCH( &m_curLocomotor );
	OBJECT_PREFETCH( &m_isMoving );
}

void AIUpdateInterface::prefetchForTouchLast() const
{
	if( m_stateMachine != NULL )
		OBJECT_PREFETCH( m_stateMachine->peekCurrentState() );
}

void AIUpdateInterface::prefetchForTouchNext() const
{
	prefetchAhead( m_stateMachine, 128 );
	OBJECT_PREFETCH( m_curLocomotor );
}

void AIUpdateInterface::prefetchThoughts() const
{
	const UnsignedInt parts = TheLookAheadParts;		// (G167)
	if( m_stateMachine != NULL )
		prefetchAhead( m_stateMachine->peekCurrentState(), ( parts & LOOK_STATE ) ? 192 : 128 );
	if( m_path != NULL && ( parts & LOOK_PATH_NODE ) )
		prefetchAhead( m_path->peekPlaceOnPath(), 128 );
	for( Int i = 0; i < MAX_TURRETS; ++i )
		if( m_turretAI[ i ] != NULL && ( parts & LOOK_TURRET_STATES ) )
			prefetchAhead( m_turretAI[ i ]->peekStateMachine(), 128 );
}

//----------------------------------------------------------------------------------------------------------
UnsignedInt AIUpdateInterface::lookBeforeTick( UnsignedInt next )
{
	if( isAiInDeadState() )
		return 0;
	// where doLocomotor and getLocomotorDistanceToGoal will steer for: a unit on the road, on the ground
	if( m_path != NULL && m_curLocomotor != NULL && m_locomotorGoalType == POSITION_ON_PATH && isDoingGroundMovement() )
		m_path->computePointAhead( getObject(), m_locomotorSet );
	// (G169, rules generation 50) and the soldiers in its lane, when it looks for them on that turn (warnInfantryAhead);
	// (G206) one made already came out of a save, and is what the match went by
	if( TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G164 && m_warnLookFrame != next && warnsOn( next ) )
	{
		m_warnFoundCount = (UnsignedByte)min( findSoldiersAhead( m_warnFound, WARN_FOUND ), 255 );
		m_warnLookFrame = next;
	}

	// (G150) which looks for a target its turn will begin with
	UnsignedInt wants = 0;
	if( m_nextMoodCheckTime == next && m_moodLookHow != 0 )
		wants |= TARGET_WANT_MOOD;
	const State *state = m_stateMachine != NULL ? m_stateMachine->friend_getCurrentState() : NULL;
	if( state != NULL && state->wantsTargetLook( next ) )
		wants |= TARGET_WANT_STATE;
	return wants;
}

//----------------------------------------------------------------------------------------------------------
/** (G150, rules generation 47) The looks for a target the unit's next turn will begin with, made between the two ticks on the
	* logic thread, beside the client's work, on the game as the tick left it.  Nothing of the game changes. */
static UnsignedInt theTargetLooksMade = 0, theTargetLooksTaken = 0, theTargetLooksStale = 0, theTargetLooksOwn = 0;		///< logging only
void AIUpdateInterface::lookForTargetsAhead( UnsignedInt next, UnsignedInt wants )
{
	const Object *obj = getObject();
	if( obj == NULL || obj->isEffectivelyDead() )
		return;
	if( ( wants & TARGET_WANT_MOOD ) && !obj->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) )
		keepTargetLook( TARGET_LOOK_MOOD, next, searchMoodTarget( TRUE, ( m_moodLookHow & MOOD_ASK_IDLE ) != 0,
			( m_moodLookHow & MOOD_ASK_FAR ) != 0, ( m_moodLookHow & MOOD_ASK_NEAR ) != 0 ) );
	if( ( wants & TARGET_WANT_STATE ) && m_stateMachine != NULL && m_stateMachine->friend_getCurrentState() != NULL )
		m_stateMachine->friend_getCurrentState()->lookForTargetAhead( next );
}

void AIUpdateInterface::keepTargetLook( Int which, UnsignedInt next, const Object *target )
{
	m_targetLookFrame[ which ] = next;
	m_targetLookFound[ which ] = target ? target->getID() : INVALID_ID;
	++theTargetLooksMade;
}

Bool AIUpdateInterface::takeTargetLook( Int which, Object *&target )
{
	if( m_targetLookFrame[ which ] != TheGameLogic->getFrame() )
	{
		++theTargetLooksOwn;
		return FALSE;
	}
	m_targetLookFrame[ which ] = 0xffffffffu;		// once
	Object *found = NULL;
	if( m_targetLookFound[ which ] != INVALID_ID )
	{
		// dead, gone inside something or on another side since the tick began: the unit looks for itself
		found = TheGameLogic->findObjectByID( m_targetLookFound[ which ] );
		if( found == NULL || found->isEffectivelyDead() || found->friend_getConstPartitionData() == NULL
			|| getObject()->getRelationship( found ) != ENEMIES )
		{
			++theTargetLooksStale;
			return FALSE;
		}
	}
	target = found;
	++theTargetLooksTaken;
	return TRUE;
}

/// (G150) logging only: the looks made ahead, taken and gone stale since the last call, and those the units made on their turn
void AIUpdate_targetLookStats( UnsignedInt *made, UnsignedInt *taken, UnsignedInt *stale, UnsignedInt *own )
{
	*made = theTargetLooksMade;
	*taken = theTargetLooksTaken;
	*stale = theTargetLooksStale;
	*own = theTargetLooksOwn;
	theTargetLooksMade = theTargetLooksTaken = theTargetLooksStale = theTargetLooksOwn = 0;
}

//----------------------------------------------------------------------------------------------------------
void AIUpdateInterface::chooseGoodLocomotorFromCurrentSet( void )
{
	Locomotor* prevLoco = m_curLocomotor;

	/* (G131, exact) the set's only locomotor, and the one in use: it is what comes out below whatever lies under the unit -
		 found for the ground, or kept for want of another - so the map's cell need not be read for it, every tick for every
		 unit that moves */
	if (prevLoco != NULL && m_locomotorSet.isOnlyLocomotor(prevLoco))
		return;

	Locomotor* newLoco = TheAI->pathfinder()->chooseBestLocomotorForPosition(getObject()->getLayer(), &m_locomotorSet, getObject()->getPosition());

	if (newLoco == NULL)
	{
		if (prevLoco != NULL)
		{
		/* due to physics, we might slight into a cell for which we have no loco
			(eg, cliff) and get stuck. this is bad. as a solution, we do this.
			this may look a little funny, but as a practical matter, it works well, 
			since the pathfinder will prevent us from doing any significant "wrong" terrain. */
			newLoco = prevLoco;
		}
		else
		{
			/* this can happen for a newly-created object, which might come into being in 
				the middle of an obstacle. for now, we just fake it and choose a ground locomotor. */
			newLoco = m_locomotorSet.findLocomotor(LOCOMOTORSURFACE_GROUND);
		}
	}

	m_curLocomotor = newLoco;

	if (prevLoco != m_curLocomotor)
	{
		// make sure the group's speed will be recalculated
		if (getGroup())
			getGroup()->recomputeGroupSpeed();

		// turn off precision-z-pos anytime the loco changes, just in case,
		// since it should only be enabled in very special cases
		m_curLocomotor->setUsePreciseZPos(FALSE);
		// ditto for no-slow-down.
		m_curLocomotor->setNoSlowDownAsApproachingDest(FALSE);
		// ditto for ultra-accuracy.
		m_curLocomotor->setUltraAccurate(FALSE);
	}
}

//----------------------------------------------------------------------------------------------------------
Object* AIUpdateInterface::checkForCrateToPickup()
{
	if (m_crateCreated != INVALID_ID) 
	{
		Object* crate = TheGameLogic->findObjectByID(m_crateCreated);
		m_crateCreated = INVALID_ID; // we have processed it, so clear it.
		// The crate the victim dropped is the killer's to take only while it lies within sight: the
		// notice waits until the killer's machine next looks, which for a unit busy with something
		// else can be long after, and an artillery piece that killed at range would otherwise drive
		// out across the front for it.  Never under the 150 that salvageCrateTick (GameLogic.cpp)
		// calls a busy computer unit from, or a short-sighted rebel would drop the notice it was given.
		const Real reach = max( getObject()->getVisionRange(), 150.0f );
		if (crate && ThePartitionManager->getDistanceSquared( getObject(), crate, FROM_CENTER_2D ) > reach * reach)
			crate = NULL;
		if (crate)
		{
			for (BehaviorModule** m = crate->getBehaviorModules(); *m; ++m)
			{
				CollideModuleInterface* collide = (*m)->getCollide();
				if (!collide)
					continue;

				if( collide->wouldLikeToCollideWith(getObject()))
				{
					return crate;
				}
			}
		}
	}
	return NULL;
}

#ifdef ALLOW_SURRENDER
//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::doSurrenderUpdateStuff()
{
	RELEASE_CRASH(("Read the comment in doSurrenderUpdateStuff"));

	/*
		If you ever re-enable this code, you must convert it to be 
		properly sleepy. It is crucial that we avoid requiring a call
		to AIUpdate every frame just to support this. (srj)
	*/

	UnsignedInt prevSurrenderedFrames = m_surrenderedFramesLeft;

	if (m_surrenderedFramesLeft > 0)
		--m_surrenderedFramesLeft;

	if (m_surrenderedFramesLeft > 0)
		getObject()->setModelConditionState( MODELCONDITION_SURRENDER );
	else
		getObject()->clearModelConditionState( MODELCONDITION_SURRENDER );

	//
	// when we leave a surrendered state we give ourselves an idle command ... why you ask? Well
	// during the surrender sequence we might have started moving towards a POW truck come
	// to pick us up, but now we should stop and be all normal again
	//
	if( prevSurrenderedFrames > 0 && m_surrenderedFramesLeft == 0 )
	{
		m_surrenderedPlayerIndex = -1;
		aiIdle( CMD_FROM_AI );
	}
}
#endif

//-------------------------------------------------------------------------------------------------
/** (G117c) logging only, reads only: a unit's wait for its path - is it in the queue, a retry due, its last search's
	time, what it asked for, its wake frame - for the stuck census's lines (GameLogic.cpp, logStuckCensus). */
void AIUpdateInterface::debugPathWait( char *buf, Int len ) const
{
	Int depth = 0;
	Bool marked = FALSE;
	const Int slot = TheAI->pathfinder()->debugQueueSlot( getObject()->getID(), &depth, &marked );
	const AIStateMachine *machine = getStateMachine();
	snprintf( buf, len, "waiting %d, in the queue at %d of %d (marked %d), retry frame %u, last search frame %u, asked (%.0f,%.0f), "
		"attack %d approach %d safe %d final %d, repeat %d, wake frame %u, machine '%s'",
		(Int)m_waitingForPath, slot, depth, (Int)marked, m_queueForPathFrame, m_pathTimestamp, m_requestedDestination.x,
		m_requestedDestination.y, (Int)m_isAttackPath, (Int)m_isApproachPath, (Int)m_isSafePath, (Int)m_isFinalGoal, m_repeatCount,
		(UnsignedInt)getWakeFrame(), machine ? machine->getCurrentStateName().str() : "?" );
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::setQueueForPathTime(Int frames)
{
#ifdef SLEEPY_AI
	if (frames >= UPDATE_SLEEP_NONE && getWakeFrame() > UPDATE_SLEEP(frames))
	{
		if (m_isInUpdate)
		{
			// we're changing this while in our own update (probably via a move state).
			// just do nothing, since update will calculate the correct sleep behavior at the end.
		}
		else
		{
			setWakeFrame(getObject(), UPDATE_SLEEP(frames));
		}
	}
#endif
	m_queueForPathFrame = frames ? (TheGameLogic->getFrame() + frames) : 0;
}

//-------------------------------------------------------------------------------------------------
/* A full pathfind queue refuses the request, and every caller used to carry on waiting for a path
	 nobody was going to find: the unit stood there for the rest of the match. Refused, it asks
	 again half a second later through the same timer a too-quick repath uses. */
void AIUpdateInterface::queueForPathOrRetry()
{
	if (!TheAI->pathfinder()->queueForPath(getObject()->getID()))
		setQueueForPathTime(LOGICFRAMES_PER_SECOND / 2);
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::wakeUpNow()
{
#ifdef SLEEPY_AI
	if (getWakeFrame() > UPDATE_SLEEP_NONE)
	{
		if (m_isInUpdate)
		{
			// we're changing this while in our own update (probably via a move state).
			// just do nothing, since update will calculate the correct sleep behavior at the end.
		}
		else
		{
			setWakeFrame(getObject(), UPDATE_SLEEP_NONE);
		}
	}
#endif
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::friend_notifyStateMachineChanged()
{
	wakeUpNow();
}

//-------------------------------------------------------------------------------------------------
static Bool hasFightingWeapon( const Object *obj )
{
	for (Int slot = PRIMARY_WEAPON; slot < WEAPONSLOT_COUNT; ++slot)
	{
		const Weapon *weapon = obj->getWeaponInWeaponSlot( (WeaponSlotType)slot );
		if (weapon == NULL)
			continue;
		const DamageType damageType = weapon->getDamageType();
		if (damageType != DAMAGE_DISARM && damageType != DAMAGE_HAZARD_CLEANUP)
			return TRUE;
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
/**
 * The "main loop" of the AI subsystem
 */
DECLARE_PERF_TIMER(AIUpdateInterface_update)
//-------------------------------------------------------------------------------------------------
/** 2026-11-19.  Humvees kite.  A Humvee fighting a vehicle or an aircraft holds it at the edge
	* of its weapon's reach and does not let it close in:
	*   - when the enemy comes inside 90% of the reach, or will within the next second at the speed it
	*     is closing, the Humvee drives away from it, out to the full reach, on a slant to one side so
	*     that its path curves, its gun kept on the enemy and firing all the way;
	*   - when the enemy has dropped out of reach, the Humvee swings back round in a curve to the edge
	*     of its reach rather than driving straight at it;
	*   - in between, it stands and shoots.
	* The enemy is remembered while it stays within twice the reach, so a Humvee that has driven off
	* goes on with it.  Humvees keep together: when one drives off from an enemy, the same side's other
	* Humvees within 500 that are near that enemy drive off too, instead of closing in for a shot first.
	* A Scud Launcher on its own, or among nothing but Scud Launchers, is circled instead.  A move the
	* player gave is left alone; a Humvee on guard guards again wherever its kiting leaves it.  Each
	* Humvee is looked at four times a second. */
//-------------------------------------------------------------------------------------------------
struct HumveeWatch
{
	UnsignedInt lookedAt;
	ObjectID enemy;						///< what it is kiting, kept across its own drives
	Bool backToGuard;					///< it was on guard when it drove off: it guards again where it ends up
	Bool driving;							///< the move it is on is its own
	Coord3D drivingTo;
};
static std::map<ObjectID, HumveeWatch> s_humveeWatch;

struct HumveePullingBack
{
	ObjectID enemy;
	const Player *side;
	Coord3D from;							///< where the Humvee that drove off was
	UnsignedInt frame;
};
static std::vector<HumveePullingBack> s_humveesPullingBack;

/** 2026-12-02.  Empty at the start of every match (GameLogic::startNewGame), as in a replay's run of
	* the game: before, a match played after another, or after the menu's background battle, began with the
	* last one's Humvees in it, which its saves then carried and its replay did not have. */
void AIUpdate_resetHumveeMemory( void )
{
	s_humveeWatch.clear();
	s_humveesPullingBack.clear();
}

/** 2026-11-20.  The Humvees' memory goes into every save, a replay's rewind points included,
	* so a replay that jumps picks the Humvees up exactly where they were and plays on the same. */
void AIUpdate_xferHumveeMemory( Xfer *xfer )
{
	const Bool loading = xfer->getXferMode() == XFER_LOAD;
	UnsignedInt count = (UnsignedInt)s_humveeWatch.size();
	xfer->xferUnsignedInt( &count );
	if( loading )
	{
		s_humveeWatch.clear();
		for( UnsignedInt i = 0; i < count; i++ )
		{
			ObjectID id = INVALID_ID;
			HumveeWatch watch = HumveeWatch();
			xfer->xferObjectID( &id );
			xfer->xferUnsignedInt( &watch.lookedAt );
			xfer->xferObjectID( &watch.enemy );
			xfer->xferBool( &watch.backToGuard );
			xfer->xferBool( &watch.driving );
			xfer->xferCoord3D( &watch.drivingTo );
			s_humveeWatch[ id ] = watch;
		}
	}
	else
	{
		for( std::map<ObjectID, HumveeWatch>::iterator it = s_humveeWatch.begin(); it != s_humveeWatch.end(); ++it )
		{
			ObjectID id = it->first;
			xfer->xferObjectID( &id );
			xfer->xferUnsignedInt( &it->second.lookedAt );
			xfer->xferObjectID( &it->second.enemy );
			xfer->xferBool( &it->second.backToGuard );
			xfer->xferBool( &it->second.driving );
			xfer->xferCoord3D( &it->second.drivingTo );
		}
	}

	count = (UnsignedInt)s_humveesPullingBack.size();
	xfer->xferUnsignedInt( &count );
	if( loading )
		s_humveesPullingBack.resize( count );
	for( UnsignedInt i = 0; i < count; i++ )
	{
		HumveePullingBack &pull = s_humveesPullingBack[ i ];
		Int side = ( !loading && pull.side != NULL ) ? (Int)pull.side->getPlayerIndex() : -1;
		xfer->xferObjectID( &pull.enemy );
		xfer->xferInt( &side );
		xfer->xferCoord3D( &pull.from );
		xfer->xferUnsignedInt( &pull.frame );
		if( loading )
			pull.side = side >= 0 ? ThePlayerList->getNthPlayer( side ) : NULL;
	}
}

/// (G115g) diagnostics: kite drives ordered, and kite spots turned down (not straight and clear), read by the PATHS line
Int TheHumveeKiteStats[ 2 ] = { 0, 0 };

static Bool humveeIsOne( const Object *obj )
{
	return obj != NULL && obj->isKindOf( KINDOF_VEHICLE ) && strstr( obj->getTemplate()->getName().str(), "Humvee" ) != NULL;
}

static Bool humveeKitesFrom( const Object *enemy )
{
	return enemy != NULL && !enemy->isEffectivelyDead() && !enemy->isKindOf( KINDOF_STRUCTURE ) &&
				 ( enemy->isKindOf( KINDOF_VEHICLE ) || enemy->isKindOf( KINDOF_AIRCRAFT ) );
}

static Real humveeDistance( const Coord3D *a, const Coord3D *b )
{
	const Real dx = a->x - b->x, dy = a->y - b->y;
	return sqrt( dx * dx + dy * dy );
}

static void humveeKeepItsDistance( AIUpdateInterface *ai, Object *me )
{
	if( !humveeIsOne( me ) || me->isEffectivelyDead() )
		return;

	const UnsignedInt frame = TheGameLogic->getFrame();
	HumveeWatch& watch = s_humveeWatch[ me->getID() ];
	if( watch.lookedAt > frame )
	{
		watch = HumveeWatch();			// a new match
		s_humveesPullingBack.clear();
	}
	if( watch.lookedAt != 0 && frame < watch.lookedAt + LOGICFRAMES_PER_SECOND / 4 )
		return;
	watch.lookedAt = frame;

	const Weapon *weapon = me->getCurrentWeapon();
	if( weapon == NULL )
		return;
	const Real range = weapon->getAttackRange( me );
	if( range < 50.0f )
		return;

	// A move it did not give itself is the player's: left alone, and the enemy forgotten.
	const StateID state = ai->getCurrentStateID();
	if( state == AI_MOVE_TO )
	{
		const Coord3D *goal = ai->getGoalPosition();
		if( !watch.driving || goal == NULL || humveeDistance( goal, &watch.drivingTo ) > 20.0f )
		{
			watch.driving = FALSE;
			watch.enemy = INVALID_ID;
			watch.backToGuard = FALSE;
			return;
		}
	}
	else
		watch.driving = FALSE;		// its own drive is over
	const Bool onGuard = state == AI_GUARD || state == AI_GUARD_RETALIATE;

	// what it is shooting at: its order's target, what its guard or its gun has picked, what it was
	// kiting before, or what a Humvee beside it is pulling back from
	Object *enemy = state == AI_ATTACK_OBJECT ? ai->getGoalObject() : NULL;
	if( !humveeKitesFrom( enemy ) )
		enemy = ai->getCurrentVictim();
	for( Int t = 0; t < MAX_TURRETS && !humveeKitesFrom( enemy ); t++ )
		enemy = ai->getTurretTargetObject( (WhichTurretType)t );
	if( !humveeKitesFrom( enemy ) && watch.enemy != INVALID_ID )
		enemy = TheGameLogic->findObjectByID( watch.enemy );
	if( !humveeKitesFrom( enemy ) )
	{
		enemy = NULL;
		for( size_t i = 0; i < s_humveesPullingBack.size() && enemy == NULL; i++ )
		{
			const HumveePullingBack& pull = s_humveesPullingBack[ i ];
			if( pull.side != me->getControllingPlayer() || frame > pull.frame + 2 * LOGICFRAMES_PER_SECOND )
				continue;
			if( humveeDistance( &pull.from, me->getPosition() ) > 500.0f )
				continue;
			Object *theirs = TheGameLogic->findObjectByID( pull.enemy );
			if( humveeKitesFrom( theirs ) && humveeDistance( theirs->getPosition(), me->getPosition() ) < range * 1.3f )
				enemy = theirs;
		}
	}
	if( enemy != NULL && humveeDistance( enemy->getPosition(), me->getPosition() ) > range * 2.0f )
		enemy = NULL;		// it has got away

	if( enemy == NULL )
	{
		watch.enemy = INVALID_ID;
		if( state == AI_IDLE && watch.backToGuard )
		{
			watch.backToGuard = FALSE;
			ai->aiGuardPosition( me->getPosition(), GUARDMODE_NORMAL, CMD_FROM_AI );
		}
		return;
	}
	watch.enemy = enemy->getID();

	const Real dx = me->getPosition()->x - enemy->getPosition()->x;
	const Real dy = me->getPosition()->y - enemy->getPosition()->y;
	const Real dist = sqrt( dx * dx + dy * dy );
	if( dist < 1.0f )
		return;
	const Real side = ( me->getID() & 1 ) ? 1.0f : -1.0f;		// half go round one way, half the other
	const Real away = TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G531 ? ATan2( dy, dx ) : (Real)atan2( dy, dx );		// (G531) Lib/Trig.h says why

	// how close the enemy will be a second from now, at the speed it is coming
	Real inASecond = dist;
	const PhysicsBehavior *itsMoving = enemy->getPhysics();
	if( itsMoving != NULL )
	{
		const Real closing = -( itsMoving->getVelocity()->x * dx + itsMoving->getVelocity()->y * dy ) / dist;
		if( closing > 0.0f )
			inASecond = dist - closing * LOGICFRAMES_PER_SECOND;
	}

	// a Scud Launcher alone, or among nothing but Scud Launchers within 200 of it, is circled
	Bool circle = strstr( enemy->getTemplate()->getName().str(), "ScudLauncher" ) != NULL;
	if( circle )
	{
		PartitionFilterRelationship filterEnemies( me, PartitionFilterRelationship::ALLOW_ENEMIES );
		PartitionFilterAlive filterAlive;
		PartitionFilter *filters[] = { &filterEnemies, &filterAlive, NULL };
		ObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( enemy->getPosition(), 200.0f, FROM_CENTER_2D, filters );
		MemoryPoolObjectHolder hold( iter );
		for( Object *beside = iter->first(); beside != NULL && circle; beside = iter->next() )
			if( beside->isKindOf( KINDOF_VEHICLE ) && strstr( beside->getTemplate()->getName().str(), "ScudLauncher" ) == NULL )
				circle = FALSE;
	}

	Coord3D goTo = *me->getPosition();
	Bool move = FALSE, pullingBack = FALSE;
	if( circle )
	{
		const Real a = away + side * 1.2f;		// a little under a quarter turn on, at four fifths of the reach
		goTo.x = enemy->getPosition()->x + range * 0.8f * Cos( a );
		goTo.y = enemy->getPosition()->y + range * 0.8f * Sin( a );
		move = TRUE;
	}
	else if( dist < range * 0.9f || inASecond < range * 0.9f )
	{
		const Real a = away + side * 0.6f;		// away, some 35 degrees off to its side: the path curves
		goTo.x = enemy->getPosition()->x + range * Cos( a );
		goTo.y = enemy->getPosition()->y + range * Sin( a );
		move = TRUE;
		pullingBack = TRUE;
	}
	else if( dist > range * 1.08f && !watch.driving )
	{
		const Real a = away + side * 0.7f;		// back round in a curve to the edge of its reach
		goTo.x = enemy->getPosition()->x + range * 0.95f * Cos( a );
		goTo.y = enemy->getPosition()->y + range * 0.95f * Sin( a );
		move = TRUE;
	}

	// already on its way to much the same place: it keeps going
	if( move && watch.driving && humveeDistance( &goTo, &watch.drivingTo ) < 40.0f )
		move = FALSE;

	/* (G115g, rules generation 28) Only a spot it can drive straight to: a kite spot across a hole's edge, a cliff or a
		 building asked for a way round it - on Hotstepper's deadly holes a 16,000-step pre-search to its cap and 17 ms on a
		 helper, the frame waiting for it - every quarter of a second, as the enemy moved and the spot with it.  Kiting is
		 a short drive out of reach; where that drive is not straight and clear, the Humvee holds and shoots instead. */
	if( move && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G115G &&
			!TheAI->pathfinder()->isLinePassable( me, ai->getLocomotorSet().getValidSurfaces(), me->getLayer(), *me->getPosition(),
				goTo, FALSE, TRUE ) )
	{
		extern Int TheHumveeKiteStats[ 2 ];
		++TheHumveeKiteStats[ 1 ];
		move = FALSE;
	}
	if( move )
	{
		extern Int TheHumveeKiteStats[ 2 ];
		++TheHumveeKiteStats[ 0 ];
	}

	if( move )
	{
		goTo.z = TheTerrainLogic->getGroundHeight( goTo.x, goTo.y );
		if( onGuard )
		{
			// off its guard spot for good: it guards again where the kiting leaves it
			watch.backToGuard = TRUE;
			ai->aiIdle( CMD_FROM_AI );
		}
		ai->aiMoveToPosition( &goTo, CMD_FROM_AI );
		watch.driving = TRUE;
		watch.drivingTo = goTo;
		if( pullingBack )
		{
			for( size_t i = 0; i < s_humveesPullingBack.size(); )
			{
				if( frame > s_humveesPullingBack[ i ].frame + 3 * LOGICFRAMES_PER_SECOND || frame < s_humveesPullingBack[ i ].frame )
					s_humveesPullingBack.erase( s_humveesPullingBack.begin() + i );
				else
					i++;
			}
			HumveePullingBack pull;
			pull.enemy = enemy->getID();
			pull.side = me->getControllingPlayer();
			pull.from = *me->getPosition();
			pull.frame = frame;
			s_humveesPullingBack.push_back( pull );
		}
	}

	// the gun stays on the enemy, driving or standing
	for( Int t = 0; t < MAX_TURRETS; t++ )
		ai->setTurretTargetObject( (WhichTurretType)t, enemy, TRUE );
}

//-------------------------------------------------------------------------------------------------
/** 2026-11-27.  Granger's Mirror Madness Humvee squads - the map's teams named "MM Humvee ...",
	* each a Humvee with four Missile Defenders and a Pathfinder inside: when the Humvee is down to a
	* tenth of its health or less, the soldiers get out (a Humvee takes its passengers with it when it
	* dies: DamagePercentToUnits 100%) and go on on foot, hunting.  Only then: on the way and in a fight
	* they stay in and fire from it.  Nothing is remembered: what is done is read from the Humvee's health,
	* who is in it and the squad's own state, so saves and a replay's rewind points carry it as they are.
	* Every other unit and team, and every other Humvee, as before. */
//-------------------------------------------------------------------------------------------------
static const char MM_HUMVEE_SQUAD[] = "MM Humvee";
static const char MM_HUMVEE_SQUAD_AWAY[] = "MM Loaded";	///< the squad's state once its soldiers are in and it has set off

static Bool humveeIsDown( const Object *humvee )
{
	if( humvee == NULL || humvee->isEffectivelyDead() )
		return TRUE;
	const BodyModuleInterface *body = humvee->getBodyModule();
	return body != NULL && body->getHealth() <= 0.1f * body->getMaxHealth();
}

static void humveeSquadOnFoot( AIUpdateInterface *ai, Object *me )
{
	const Bool isHumvee = humveeIsOne( me );
	if( !isHumvee && !me->isKindOf( KINDOF_INFANTRY ) )
		return;
	if( me->isEffectivelyDead() )
		return;
	Team *team = me->getTeam();
	if( team == NULL || team->getPrototype() == NULL || !team->getPrototype()->getName().startsWith( MM_HUMVEE_SQUAD ) )
		return;

	if( isHumvee )
	{
		// down: everyone out, each told once (one already on its way out is left to it)
		ContainModuleInterface *contain = me->getContain();
		if( contain == NULL || contain->getContainCount() == 0 || !humveeIsDown( me ) )
			return;
		const ContainedItemsList *riders = contain->getContainedItemsList();
		for( ContainedItemsList::const_iterator it = riders->begin(); it != riders->end(); )
		{
			Object *rider = *it;
			++it;		// before the order: a rider that is out at once has left the list
			AIUpdateInterface *riderAI = rider->getAI();
			if( riderAI != NULL && riderAI->getCurrentStateID() != AI_EXIT )
				riderAI->aiExit( me, CMD_FROM_AI );
		}
		return;
	}

	// a soldier of the squad on the ground with nothing to do, once the squad is away and its Humvee is
	// down or gone: on, hunting (before the squad sets off its soldiers wait for their Humvee, which may
	// not be built yet)
	if( me->getContainedBy() != NULL || !ai->isIdle() )
		return;
	if( strcmp( team->getState().str(), MM_HUMVEE_SQUAD_AWAY ) != 0 )
		return;
	for( DLINK_ITERATOR<Object> iter = team->iterate_TeamMemberList(); !iter.done(); iter.advance() )
	{
		const Object *member = iter.cur();
		if( member != NULL && humveeIsOne( member ) && !humveeIsDown( member ) )
			return;		// its Humvee is still fit: the squad's own orders lead it
	}
	ai->aiHunt( CMD_FROM_AI );
}

//-------------------------------------------------------------------------------------------------
/** Mirror Madness, 2026-11-27: General Granger's enrage, his Carrier Strike Group Olympia, who sails in
	* when his countdown runs out and finishes the player.  mm26: one group on Level 1, two on
	* Level 2, three on Level 3.  Group n (1 to 3) is three teams: "MM Olympia Carrier n" (her carrier and the
	* Raptors she carries), "MM Olympia Escorts n" (two destroyers, four tugboats and two patrol boats, named
	* "MM Olympia n <their place>") and "MM Olympia CAP n" (four Raptors flying round her).  The map's scripts
	* make them, and set their teams' states to tell them when to sail and when to strike; what they cannot do
	* is here:
	*  - her carrier sails her way, the map's waypoints "MM Olympia n Route 1", "... Route 2" and on.  She heads
	*    for the point MM_OLYMPIA_LOOKAHEAD further along the way than the point of it nearest her (looked for
	*    with her heading in mind), turning no tighter than MM_OLYMPIA_TURN_MIN, getting under way from rest.  A
	*    way whose last point is one of its earlier points again goes round from there for good (Levels 2 and 3);
	*    any other ends where she comes to rest (Level 1: her station).  olympia_routes.py plans the ways,
	*    and draws them, the same way step by step.  Her carrier's team says "MM Inside" once all of her
	*    is inside the map's border and "MM On Station" when she has come to rest at the end of her way; the
	*    scripts start her strikes from those.
	*  - her escorts keep their places round her (MM_OLYMPIA_FORMATION), turning with her, at the heights they
	*    were made at: they are carried, and have no physics of their own.  Her carrier's update moves them,
	*    in the same step as herself, so the group keeps its shape exactly.
	*  - her carrier's flight deck works as she sails (FlightDeckBehavior.cpp, JetAIUpdate::mmRideDeck).
	*  - once their team's state is "MM Strike", her destroyers shell the enemy's nearest building, then, with
	*    none left, his nearest unit, and hold their fire while her own hull is in the way.
	*  - her patrol circles her as she comes in, and joins the strike once it begins.
	* Only objects on teams named so are touched, and no other map has one: nothing else changes.  Nothing is
	* remembered: what is done is read from the teams, their states, the map's waypoints and where things are,
	* so saves and a replay's rewind points carry it as they are.  (The ways read from the waypoints are kept
	* between frames, as the map's own data, read again whenever the map is another.) */
//-------------------------------------------------------------------------------------------------
static const char MM_OLYMPIA[] = "MM Olympia";
static const char MM_OLYMPIA_CARRIER[] = "MM Olympia Carrier ";		///< + her group's number
static const char MM_OLYMPIA_ESCORTS[] = "MM Olympia Escorts ";
static const char MM_OLYMPIA_CAP[] = "MM Olympia CAP ";
static const char MM_OLYMPIA_PLAYER_TEAM[] = "teamMM_Olympia";			///< her player's own team: her wrecks are made on it
static const char MM_OLYMPIA_WRECK[] = "MM_OlympiaWreck";					///< + her group's number
static const char MM_OLYMPIA_STRIKE[] = "MM Strike";				///< the state the scripts give her group's teams when its strikes begin
static const char MM_OLYMPIA_SAILING[] = "MM Sailing";			///< the state the scripts give her carrier's team when the group sets off
static const char MM_OLYMPIA_INSIDE[] = "MM Inside";				///< her carrier's team's state once all of her is inside the border
static const char MM_OLYMPIA_ON_STATION[] = "MM On Station";	///< her carrier's team's state once she has come to rest at her way's end
static const Int MM_OLYMPIA_GROUPS = 3;
static const Real MM_OLYMPIA_SPEED = 30.0f;					///< dist/sec, the group's speed (EA's sailing battleship's)
static const Real MM_OLYMPIA_ACCEL = 6.0f;					///< dist/sec^2, getting under way and coming to a stop
static const Real MM_OLYMPIA_START_SPEED = 3.0f;		///< her speed as she sets off
static const Real MM_OLYMPIA_LOOKAHEAD = 300.0f;		///< olympia_routes.py LOOKAHEAD
static const Real MM_OLYMPIA_TURN_MIN = 600.0f;			///< her tightest turn, olympia_routes.py R_MIN
static const Real MM_OLYMPIA_HEADING_WEIGHT = 300.0f;	///< olympia_routes.py K_HEAD
static const Real MM_OLYMPIA_HALF_LENGTH = 283.72f;	///< her hull, from her middle (olympia.py CARRIER_HALF)
static const Real MM_OLYMPIA_HALF_WIDTH = 84.046f;
static const Real MM_OLYMPIA_CAP_RADIUS = 700.0f;		///< outside her escorts, who sail 300 from her side
static const Real MM_OLYMPIA_CAP_LEAD = 0.9f;				///< each one heads for the point this far (radians) ahead on the circle

/** her escorts' places round her: their names after "MM Olympia <n> ", ahead along her heading and to her left (port),
	* and whether they point along her way where they are rather than the way she points (her two patrol
	* boats in front keep their places but turn with the way's bends; everything else turns with her) */
struct MMOlympiaPlace
{
	const char *name;
	Real ahead;
	Real left;
	Bool followsWay;
};
static const MMOlympiaPlace MM_OLYMPIA_FORMATION[] =
{
	{ "Destroyer Port", 0.0f, 205.0f, FALSE },
	{ "Destroyer Starboard", 0.0f, -205.0f, FALSE },
	{ "Tug Port Bow", 260.0f, 300.0f, FALSE },
	{ "Tug Starboard Bow", 260.0f, -300.0f, FALSE },
	{ "Tug Port Quarter", -260.0f, 300.0f, FALSE },
	{ "Tug Starboard Quarter", -260.0f, -300.0f, FALSE },
	{ "Patrol Port", 560.0f, 130.0f, TRUE },
	{ "Patrol Starboard", 560.0f, -130.0f, TRUE },
};
static const Real MM_OLYMPIA_WAY_SMOOTH = 120.0f;		///< a front boat points along her way from this far behind it to this far ahead
static const Int MM_OLYMPIA_PLACES = sizeof( MM_OLYMPIA_FORMATION ) / sizeof( MM_OLYMPIA_FORMATION[ 0 ] );

/// the group a team of hers is (1 to 3) when its name is "<prefix><n>", 0 for any other team
static Int mmOlympiaGroupOf( const Team *team, const char *prefix )
{
	if( team == NULL || const_cast<Team *>( team )->getPrototype() == NULL )
		return 0;
	const char *name = team->getName().str();
	const size_t length = strlen( prefix );
	if( strncmp( name, prefix, length ) != 0 )
		return 0;
	const char digit = name[ length ];
	if( digit < '1' || digit > '0' + MM_OLYMPIA_GROUPS || name[ length + 1 ] != 0 )
		return 0;
	return digit - '0';
}

/// the group any of her teams is, 0 for any other team
static Int mmOlympiaAnyGroupOf( const Team *team )
{
	Int group = mmOlympiaGroupOf( team, MM_OLYMPIA_CARRIER );
	if( group == 0 )
		group = mmOlympiaGroupOf( team, MM_OLYMPIA_ESCORTS );
	if( group == 0 )
		group = mmOlympiaGroupOf( team, MM_OLYMPIA_CAP );
	return group;
}

/// her group's team "<prefix><group>", NULL when the map has none
static Team *mmOlympiaTeam( const char *prefix, Int group )
{
	char name[ 64 ];
	snprintf( name, sizeof( name ), "%s%d", prefix, group );
	return TheTeamFactory->findTeam( AsciiString( name ) );
}

/// her group's carrier, alive: the one member of "MM Olympia Carrier <n>" that is not one of her Raptors
static Object *mmOlympiaCarrier( Int group )
{
	Team *team = mmOlympiaTeam( MM_OLYMPIA_CARRIER, group );
	if( team == NULL )
		return NULL;
	for( DLINK_ITERATOR<Object> iter = team->iterate_TeamMemberList(); !iter.done(); iter.advance() )
	{
		Object *member = iter.cur();
		if( member != NULL && !member->isEffectivelyDead() && !member->isKindOf( KINDOF_AIRCRAFT ) )
			return member;
	}
	return NULL;
}

/// FlightDeckBehavior.cpp: the group of one of Granger's sailing carriers, 0 for every other carrier
Int mmOlympiaCarrierGroup( const Object *carrier )
{
	if( carrier == NULL || carrier->isKindOf( KINDOF_AIRCRAFT ) )
		return 0;
	return mmOlympiaGroupOf( carrier->getTeam(), MM_OLYMPIA_CARRIER );
}

/// her group's wreck's number, from its template ("MM_OlympiaWreck<n>"), 0 for anything else
static Int mmOlympiaWreckGroupOf( const Object *obj )
{
	const char *name = obj->getTemplate()->getName().str();
	const size_t length = sizeof( MM_OLYMPIA_WRECK ) - 1;
	if( strncmp( name, MM_OLYMPIA_WRECK, length ) != 0 )
		return 0;
	const char digit = name[ length ];
	if( digit < '1' || digit > '0' + MM_OLYMPIA_GROUPS || name[ length + 1 ] != 0 )
		return 0;
	return digit - '0';
}

/** Her group's wreck, once her carrier has been sunk: NULL while she is afloat.  Her death's creation list
	* (MM_OCL_OlympiaWreck<n>) makes it on her player's own team (ObjectCreationList: the source's player's
	* default team), "teamMM_Olympia". */
static Object *mmOlympiaWreck( Int group )
{
	Team *team = TheTeamFactory->findTeam( AsciiString( MM_OLYMPIA_PLAYER_TEAM ) );
	if( team == NULL )
		return NULL;
	for( DLINK_ITERATOR<Object> iter = team->iterate_TeamMemberList(); !iter.done(); iter.advance() )
	{
		Object *member = iter.cur();
		if( member != NULL && mmOlympiaWreckGroupOf( member ) == group )
			return member;
	}
	return NULL;
}

//-------------------------------------------------------------------------------------------------
/** Her group's way, read from the map's waypoints "MM Olympia <n> Route 1" and on (see above), and kept as the
	* map's data: it is read again when the first or the last of those waypoints is no longer the one it was. */
//-------------------------------------------------------------------------------------------------
struct MMOlympiaRoute
{
	const Waypoint *first;
	const Waypoint *last;
	Coord3D firstAt;
	Coord3D lastAt;
	std::vector<Coord2D> pts;			///< the way's points in order; a loop's last point is its first point again
	std::vector<Real> along;			///< how far along the way each point is
	Int loopFrom;									///< the loop's first point, -1 on a way that ends
	Real total;										///< the way's length to its last point
	Real entry;										///< how far along the way its loop begins (total on a way that ends)

	MMOlympiaRoute() : first( NULL ), last( NULL ), loopFrom( -1 ), total( 0.0f ), entry( 0.0f ) { firstAt.zero(); lastAt.zero(); }

	/// how far along the way the point of it nearest (x, y) is, a ship heading "heading" being nearer the parts she heads along
	Real project( Real x, Real y, Real heading ) const
	{
		Real best = 0.0f;
		Real bestCost = 0.0f;
		Bool any = FALSE;
		for( size_t j = 0; j + 1 < pts.size(); ++j )
		{
			const Real ax = pts[ j ].x;
			const Real ay = pts[ j ].y;
			const Real dx = pts[ j + 1 ].x - ax;
			const Real dy = pts[ j + 1 ].y - ay;
			const Real l2 = dx * dx + dy * dy;
			Real u = 0.0f;
			if( l2 > 0.0f )
			{
				u = ( ( x - ax ) * dx + ( y - ay ) * dy ) / l2;
				if( u < 0.0f )
					u = 0.0f;
				else if( u > 1.0f )
					u = 1.0f;
			}
			const Real qx = ax + u * dx;
			const Real qy = ay + u * dy;
			const Real cost = sqrtf( ( x - qx ) * ( x - qx ) + ( y - qy ) * ( y - qy ) ) +
				MM_OLYMPIA_HEADING_WEIGHT * ( 1.0f - Cos( stdAngleDiff( ATan2( dy, dx ), heading ) ) );
			if( !any || cost < bestCost )
			{
				any = TRUE;
				bestCost = cost;
				best = along[ j ] + u * ( along[ j + 1 ] - along[ j ] );
			}
		}
		return best;
	}

	/// the point "s" along the way (round its loop again past its end)
	void pointAt( Real s, Coord2D *out ) const
	{
		if( loopFrom >= 0 && s > total && total > entry )
			s = entry + fmodf( s - entry, total - entry );
		if( s < 0.0f )
			s = 0.0f;
		if( s > total )
			s = total;
		for( size_t j = 0; j + 1 < pts.size(); ++j )
		{
			if( s <= along[ j + 1 ] || j + 2 == pts.size() )
			{
				const Real length = along[ j + 1 ] - along[ j ];
				const Real u = length > 0.0f ? ( s - along[ j ] ) / length : 0.0f;
				out->x = pts[ j ].x + u * ( pts[ j + 1 ].x - pts[ j ].x );
				out->y = pts[ j ].y + u * ( pts[ j + 1 ].y - pts[ j ].y );
				return;
			}
		}
		*out = pts.back();
	}

	/// the group's speed "s" along its way: from rest at its start, to rest at the end of a way that ends
	Real speedAt( Real s ) const
	{
		Real v = sqrtf( MM_OLYMPIA_START_SPEED * MM_OLYMPIA_START_SPEED + 2.0f * MM_OLYMPIA_ACCEL * ( s > 0.0f ? s : 0.0f ) );
		if( v > MM_OLYMPIA_SPEED )
			v = MM_OLYMPIA_SPEED;
		if( loopFrom < 0 )
		{
			const Real left = total - s;
			const Real stopping = sqrtf( 2.0f * MM_OLYMPIA_ACCEL * ( left > 0.0f ? left : 0.0f ) );
			if( stopping < v )
				v = stopping;
		}
		return v;
	}

	/// the heading of the way's last stretch
	Real endHeading() const
	{
		const size_t n = pts.size();
		return n >= 2 ? ATan2( pts[ n - 1 ].y - pts[ n - 2 ].y, pts[ n - 1 ].x - pts[ n - 2 ].x ) : 0.0f;
	}
};
static MMOlympiaRoute s_mmOlympiaRoutes[ MM_OLYMPIA_GROUPS + 1 ];

static const Waypoint *mmOlympiaRouteWaypoint( Int group, Int index )
{
	char name[ 64 ];
	snprintf( name, sizeof( name ), "MM Olympia %d Route %d", group, index );
	return TheTerrainLogic->getWaypointByName( AsciiString( name ) );
}

static const MMOlympiaRoute *mmOlympiaRoute( Int group )
{
	if( group < 1 || group > MM_OLYMPIA_GROUPS || TheTerrainLogic == NULL )
		return NULL;
	MMOlympiaRoute &route = s_mmOlympiaRoutes[ group ];
	const Waypoint *first = mmOlympiaRouteWaypoint( group, 1 );
	if( first == NULL )
		return NULL;
	if( route.first == first && route.last != NULL && route.firstAt.x == first->getLocation()->x && route.firstAt.y == first->getLocation()->y )
	{
		const Waypoint *last = mmOlympiaRouteWaypoint( group, (Int)route.pts.size() );
		if( last == route.last && route.lastAt.x == last->getLocation()->x && route.lastAt.y == last->getLocation()->y )
			return &route;
	}
	// another map, or none read yet
	route.first = NULL;
	route.last = NULL;
	route.pts.clear();
	route.along.clear();
	route.loopFrom = -1;
	for( Int i = 1; ; ++i )
	{
		const Waypoint *wp = mmOlympiaRouteWaypoint( group, i );
		if( wp == NULL )
			break;
		Coord2D at;
		at.x = wp->getLocation()->x;
		at.y = wp->getLocation()->y;
		route.pts.push_back( at );
		route.last = wp;
	}
	if( route.pts.size() < 2 )
	{
		route.last = NULL;
		return NULL;
	}
	route.first = first;
	route.firstAt = *first->getLocation();
	route.lastAt = *route.last->getLocation();
	const Coord2D end = route.pts.back();
	for( size_t j = 0; j + 1 < route.pts.size(); ++j )
	{
		if( route.pts[ j ].x == end.x && route.pts[ j ].y == end.y )
		{
			route.loopFrom = (Int)j;
			break;
		}
	}
	route.along.push_back( 0.0f );
	for( size_t j = 1; j < route.pts.size(); ++j )
	{
		const Real dx = route.pts[ j ].x - route.pts[ j - 1 ].x;
		const Real dy = route.pts[ j ].y - route.pts[ j - 1 ].y;
		route.along.push_back( route.along.back() + sqrtf( dx * dx + dy * dy ) );
	}
	route.total = route.along.back();
	route.entry = route.loopFrom >= 0 ? route.along[ route.loopFrom ] : route.total;
	DEBUG_LOG(( "MM OLYMPIA ROUTE group %d: %d points, %.0f long, %s %d\n", group, (Int)route.pts.size(), route.total,
		route.loopFrom >= 0 ? "loops from point" : "ends, loop", route.loopFrom + 1 ));
	return &route;
}

/// her escort's place in her formation, by its name ("MM Olympia <n> <place>"), NULL for none
static const MMOlympiaPlace *mmOlympiaPlaceOf( const Object *ship, Int group )
{
	char prefix[ 32 ];
	snprintf( prefix, sizeof( prefix ), "MM Olympia %d ", group );
	const size_t length = strlen( prefix );
	const char *name = ship->getName().str();
	if( strncmp( name, prefix, length ) != 0 )
		return NULL;
	for( Int i = 0; i < MM_OLYMPIA_PLACES; ++i )
		if( strcmp( name + length, MM_OLYMPIA_FORMATION[ i ].name ) == 0 )
			return &MM_OLYMPIA_FORMATION[ i ];
	return NULL;
}

/// TRUE when all of her hull is inside the map's border (the one in force)
static Bool mmOlympiaAllInside( const Coord3D *her, Real angle )
{
	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	const Real c = Cos( angle );
	const Real s = Sin( angle );
	for( Int a = -1; a <= 1; a += 2 )
	{
		for( Int b = -1; b <= 1; b += 2 )
		{
			const Real x = her->x + a * MM_OLYMPIA_HALF_LENGTH * c - b * MM_OLYMPIA_HALF_WIDTH * s;
			const Real y = her->y + a * MM_OLYMPIA_HALF_LENGTH * s + b * MM_OLYMPIA_HALF_WIDTH * c;
			if( x < extent.lo.x || x > extent.hi.x || y < extent.lo.y || y > extent.hi.y )
				return FALSE;
		}
	}
	return TRUE;
}

/** FlightDeckBehavior.cpp: one step of her group along its way.  Her carrier moves (and says when all of her is
	* inside the border, and when she is at rest at her way's end), her escorts take their places round her, and
	* "move" says how her deck moved under her Raptors.  FALSE when she is not one of Granger's carriers, has not
	* set off, or did not move. */
Bool mmOlympiaSailGroup( Object *carrier, MMDeckMove *move )
{
	const Int group = mmOlympiaCarrierGroup( carrier );
	if( group == 0 )
		return FALSE;
	Team *team = carrier->getTeam();
	if( team->getState().isEmpty() )
		return FALSE;		// not under way yet
	const MMOlympiaRoute *route = mmOlympiaRoute( group );
	if( route == NULL )
		return FALSE;

	const Coord3D from = *carrier->getPosition();
	const Real fromAngle = carrier->getOrientation();
	// her model has her bow where the game puts a ship's stern: she heads the other way from her orientation
	Real heading = normalizeAngle( fromAngle - PI );
	const Real s = route->project( from.x, from.y, heading );
	Real v = route->speedAt( s );
	const Real dt = SECONDS_PER_LOGICFRAME_REAL;
	Bool stopped = FALSE;
	Coord3D to = from;
	if( route->loopFrom < 0 )
	{
		const Real left = route->total - s;
		if( left < 0.5f || v * dt >= left )
		{
			to.x = route->pts.back().x;
			to.y = route->pts.back().y;
			v = 0.0f;
			stopped = TRUE;
		}
	}
	if( !stopped )
	{
		Coord2D target;
		route->pointAt( s + MM_OLYMPIA_LOOKAHEAD, &target );
		Real turn = stdAngleDiff( ATan2( target.y - from.y, target.x - from.x ), heading );
		const Real most = v / MM_OLYMPIA_TURN_MIN * dt;
		if( turn > most )
			turn = most;
		else if( turn < -most )
			turn = -most;
		heading = normalizeAngle( heading + turn );
		to.x = from.x + v * dt * Cos( heading );
		to.y = from.y + v * dt * Sin( heading );
	}
	const Real toAngle = normalizeAngle( heading + PI );
	carrier->setPosition( &to );
	carrier->setOrientation( toAngle );
	if( v > 0.0f )
		carrier->setModelConditionState( MODELCONDITION_MOVING );
	else
		carrier->clearModelConditionState( MODELCONDITION_MOVING );

	const char *state = team->getState().str();
	if( strcmp( state, MM_OLYMPIA_SAILING ) == 0 && mmOlympiaAllInside( &to, toAngle ) )
	{
		DEBUG_LOG(( "MM OLYMPIA INSIDE frame %u: group %d's carrier %u all inside the border at (%.0f,%.0f)\n",
			TheGameLogic->getFrame(), group, (UnsignedInt)carrier->getID(), to.x, to.y ));
		team->setState( AsciiString( MM_OLYMPIA_INSIDE ) );
	}
	state = team->getState().str();
	if( stopped && ( strcmp( state, MM_OLYMPIA_SAILING ) == 0 || strcmp( state, MM_OLYMPIA_INSIDE ) == 0 ) )
	{
		DEBUG_LOG(( "MM OLYMPIA ON STATION frame %u: group %d's carrier %u at (%.0f,%.0f)\n",
			TheGameLogic->getFrame(), group, (UnsignedInt)carrier->getID(), to.x, to.y ));
		team->setState( AsciiString( MM_OLYMPIA_ON_STATION ) );
	}

	// her escorts: their places round her, turning with her, at their own heights
	Team *escorts = mmOlympiaTeam( MM_OLYMPIA_ESCORTS, group );
	if( escorts != NULL )
	{
		const Real c = Cos( heading );
		const Real sn = Sin( heading );
		for( DLINK_ITERATOR<Object> iter = escorts->iterate_TeamMemberList(); !iter.done(); iter.advance() )
		{
			Object *ship = iter.cur();
			if( ship == NULL || ship->isEffectivelyDead() )
				continue;		// sinking where it was hit
			const MMOlympiaPlace *place = mmOlympiaPlaceOf( ship, group );
			if( place == NULL )
				continue;
			Coord3D at;
			at.x = to.x + place->ahead * c - place->left * sn;
			at.y = to.y + place->ahead * sn + place->left * c;
			at.z = ship->getPosition()->z;
			Real shipHeading = heading;
			if( place->followsWay )
			{
				// along her way where it is: the bends ahead of her turn it before they turn her
				const Real along = route->project( at.x, at.y, heading );
				Coord2D behind, ahead;
				route->pointAt( along - MM_OLYMPIA_WAY_SMOOTH, &behind );
				route->pointAt( along + MM_OLYMPIA_WAY_SMOOTH, &ahead );
				if( ahead.x != behind.x || ahead.y != behind.y )
					shipHeading = ATan2( ahead.y - behind.y, ahead.x - behind.x );
			}
			ship->setPosition( &at );
			ship->setOrientation( shipHeading );
			if( v > 0.0f )
				ship->setModelConditionState( MODELCONDITION_MOVING );
			else
				ship->clearModelConditionState( MODELCONDITION_MOVING );
		}
	}

	if( to.x == from.x && to.y == from.y && toAngle == fromAngle )
		return FALSE;
	move->from = from;
	move->to = to;
	move->turn = stdAngleDiff( toAngle, fromAngle );
	move->c = Cos( move->turn );
	move->s = Sin( move->turn );
	return TRUE;
}

/** JetAIUpdate.cpp (mm26: the landings a little faster): how fast one of Granger's sailing carriers' deck
	* moves along (dirX, dirY) - her speed on her way there (at rest on station: 0) times how much of her heading is along
	* it; 0 for every other carrier and for the way back against her.  A jet landing on her the way she sails closes on
	* her deck this much slower than on a carrier at anchor, and is given it back. */
Real mmOlympiaDeckSpeedAlong( const Object *carrier, Real dirX, Real dirY )
{
	const Int group = mmOlympiaCarrierGroup( carrier );
	if( group == 0 || carrier->isEffectivelyDead() || carrier->getTeam()->getState().isEmpty() )
		return 0.0f;
	const MMOlympiaRoute *route = mmOlympiaRoute( group );
	const Real length = sqrtf( dirX * dirX + dirY * dirY );
	if( route == NULL || length <= 0.0f )
		return 0.0f;
	const Coord3D *at = carrier->getPosition();
	const Real heading = normalizeAngle( carrier->getOrientation() - PI );
	const Real v = route->speedAt( route->project( at->x, at->y, heading ) );
	const Real along = v * ( Cos( heading ) * dirX + Sin( heading ) * dirY ) / length;
	return along > 0.0f ? along : 0.0f;
}

/// what the strike group may shoot at: an enemy, alive, seen, on the map, out in the open
class PartitionFilterMMOlympiaTarget : public PartitionFilter
{
	const Object *m_from;
	Bool m_buildings;
	Bool m_flying;
public:
	PartitionFilterMMOlympiaTarget( const Object *from, Bool buildings, Bool flying ) :
		m_from( from ), m_buildings( buildings ), m_flying( flying ) { }
	virtual Bool allow( Object *other )
	{
		if( other == NULL || other->isEffectivelyDead() || other->isOffMap() )
			return FALSE;
		if( m_from->getRelationship( other ) != ENEMIES )
			return FALSE;
		if( other->isKindOf( KINDOF_STRUCTURE ) != m_buildings )
			return FALSE;
		if( other->isKindOf( KINDOF_PROJECTILE ) || other->isKindOf( KINDOF_INERT ) || other->isKindOf( KINDOF_UNATTACKABLE ) ||
				other->isKindOf( KINDOF_MINE ) || other->isKindOf( KINDOF_DEMOTRAP ) || other->isKindOf( KINDOF_BOOBY_TRAP ) )
			return FALSE;
		if( other->testStatus( OBJECT_STATUS_STEALTHED ) && !other->testStatus( OBJECT_STATUS_DETECTED ) )
			return FALSE;
		if( other->getContainedBy() != NULL )
			return FALSE;
		if( !m_flying && other->isAirborneTarget() )
			return FALSE;
		return TRUE;
	}
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterMMOlympiaTarget"; }
#endif
};

/** The enemy's building nearest to "from", or with none left his nearest unit (flying ones only if
	* "flying"): what the strike group goes for next.  NULL when he has nothing left. */
Object *mmOlympiaPickTarget( const Object *from, Bool flying )
{
	if( from == NULL )
		return NULL;
	for( Int pass = 0; pass < 2; ++pass )
	{
		PartitionFilterMMOlympiaTarget filter( from, pass == 0, flying );
		PartitionFilter *filters[] = { &filter, NULL };
		Object *target = ThePartitionManager->getClosestObject( from, 1.0e6f, FROM_CENTER_2D, filters );
		if( target != NULL )
			return target;
	}
	return NULL;
}

/** mm26: TRUE when the line from "from" to "to" passes over her hull (widened by "pad" all round):
	* a destroyer beside her holds its fire then, rather than shell her. */
static Bool mmOlympiaLineOverHer( const Coord3D *from, const Coord3D *to, const Object *her, Real pad )
{
	const Coord3D *at = her->getPosition();
	const Real c = Cos( her->getOrientation() );
	const Real s = Sin( her->getOrientation() );
	// in her own frame: along her and across her
	const Real x0 = ( from->x - at->x ) * c + ( from->y - at->y ) * s;
	const Real y0 = -( from->x - at->x ) * s + ( from->y - at->y ) * c;
	const Real x1 = ( to->x - at->x ) * c + ( to->y - at->y ) * s;
	const Real y1 = -( to->x - at->x ) * s + ( to->y - at->y ) * c;
	const Real hx = MM_OLYMPIA_HALF_LENGTH + pad;
	const Real hy = MM_OLYMPIA_HALF_WIDTH + pad;
	const Real dx = x1 - x0;
	const Real dy = y1 - y0;
	const Real p[ 4 ] = { -dx, dx, -dy, dy };
	const Real q[ 4 ] = { x0 + hx, hx - x0, y0 + hy, hy - y0 };
	Real t0 = 0.0f;
	Real t1 = 1.0f;
	for( Int i = 0; i < 4; ++i )
	{
		if( p[ i ] == 0.0f )
		{
			if( q[ i ] < 0.0f )
				return FALSE;		// beside the box and running along it
			continue;
		}
		const Real t = q[ i ] / p[ i ];
		if( p[ i ] < 0.0f )
		{
			if( t > t0 )
				t0 = t;
		}
		else if( t < t1 )
			t1 = t;
		if( t0 > t1 )
			return FALSE;
	}
	return TRUE;
}

/** mm25 (2026-11-27): her patrol guards her only as she comes in; once she strikes they join in.  A
	* Raptor with missiles left goes for a target of its own (the strike group's choice, as her carrier's); one that
	* has used them all comes back to circle her and is armed again MM_OLYMPIA_CAP_REARM_SECONDS after its last shot
	* (they are not her carrier's to land on: her deck is full with her own).  FALSE: it circles her now. */
static const Real MM_OLYMPIA_CAP_REARM_SECONDS = 25.0f;
static Bool mmOlympiaCapStrikes( AIUpdateInterface *ai, Object *jet, const Object *carrier, Int group )
{
	Team *team = mmOlympiaTeam( MM_OLYMPIA_CARRIER, group );
	if( team == NULL || strcmp( team->getState().str(), MM_OLYMPIA_STRIKE ) != 0 )
		return FALSE;		// she is not striking (yet)
	const UnsignedInt now = TheGameLogic->getFrame();
	if( jet->isOutOfAmmo() )
	{
		UnsignedInt last = 0;
		for( Int slot = PRIMARY_WEAPON; slot < WEAPONSLOT_COUNT; ++slot )
		{
			const Weapon *weapon = jet->getWeaponInWeaponSlot( (WeaponSlotType)slot );
			if( weapon != NULL && weapon->getLastShotFrame() > last )
				last = weapon->getLastShotFrame();
		}
		if( carrier != NULL && now >= last + (UnsignedInt)( MM_OLYMPIA_CAP_REARM_SECONDS * LOGICFRAMES_PER_SECOND ) &&
				ThePartitionManager->getDistanceSquared( jet, carrier, FROM_CENTER_2D ) < sqr( MM_OLYMPIA_CAP_RADIUS * 1.5f ) )
			jet->reloadAllAmmo( TRUE );
		return FALSE;
	}
	if( ai->isAttacking() )
		return TRUE;
	if( ( now + jet->getID() ) % (UnsignedInt)ConvertClassicPlusFrames( 15 ) != 0 )
		return TRUE;
	Object *target = mmOlympiaPickTarget( jet, TRUE );
	if( target == NULL )
		return FALSE;
	ai->aiForceAttackObject( target, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
	return TRUE;
}

/// a Raptor of her combat air patrol: round and round her, whether she sails or lies on station
static void mmOlympiaCap( AIUpdateInterface *ai, Object *jet, Int group )
{
	const Object *carrier = mmOlympiaCarrier( group );
	if( mmOlympiaCapStrikes( ai, jet, carrier, group ) )
		return;
	if( ( TheGameLogic->getFrame() + jet->getID() ) % (UnsignedInt)ConvertClassicPlusFrames( 10 ) != 0 || carrier == NULL )
		return;
	const Coord3D *center = carrier->getPosition();
	const Coord3D *pos = jet->getPosition();
	const Real dx = pos->x - center->x;
	const Real dy = pos->y - center->y;
	const Real angle = ( dx == 0.0f && dy == 0.0f ? 0.0f : ATan2( dy, dx ) ) + MM_OLYMPIA_CAP_LEAD;
	Coord3D goal;
	goal.x = center->x + MM_OLYMPIA_CAP_RADIUS * Cos( angle );
	goal.y = center->y + MM_OLYMPIA_CAP_RADIUS * Sin( angle );
	goal.z = pos->z;
	ai->aiMoveToPosition( &goal, CMD_FROM_AI );
}

/** One of her destroyers, once its group's strikes have begun: the next target as soon as the last is gone, its
	* fire held while her own hull is between it and its target (mm26) - checked four times a second,
	* holding a little before the line touches her and opening again only once it is a little clear of her. */
static const Real MM_OLYMPIA_HOLD_PAD = 10.0f;		///< the line this close to her hull: hold fire
static const Real MM_OLYMPIA_CLEAR_PAD = 30.0f;		///< and this clear of it before firing again
static void mmOlympiaEscortFire( AIUpdateInterface *ai, Object *ship, Int group )
{
	if( strcmp( ship->getTeam()->getState().str(), MM_OLYMPIA_STRIKE ) != 0 )
		return;
	if( ( TheGameLogic->getFrame() + ship->getID() ) % (UnsignedInt)ConvertClassicPlusFrames( 15 ) != 0 )
		return;
	if( !ship->isAbleToAttack() )
		return;		// a tug or a patrol boat
	const Object *her = mmOlympiaCarrier( group );
	Object *victim = ai->isAttacking() ? ai->getCurrentVictim() : NULL;
	if( victim != NULL && !victim->isEffectivelyDead() )
	{
		if( her != NULL && mmOlympiaLineOverHer( ship->getPosition(), victim->getPosition(), her, MM_OLYMPIA_HOLD_PAD ) )
		{
			DEBUG_LOG(( "MM OLYMPIA HOLD FIRE frame %u: '%s' %u, her hull between it and '%s' %u\n", TheGameLogic->getFrame(),
				ship->getName().str(), (UnsignedInt)ship->getID(), victim->getTemplate()->getName().str(), (UnsignedInt)victim->getID() ));
			ai->aiIdle( CMD_FROM_AI );		// hold fire: her hull is in the way
		}
		return;
	}
	if( !ai->isIdle() )
		return;
	Object *target = mmOlympiaPickTarget( ship, FALSE );
	if( target == NULL )
		return;
	if( her != NULL && mmOlympiaLineOverHer( ship->getPosition(), target->getPosition(), her, MM_OLYMPIA_CLEAR_PAD ) )
		return;		// not while her hull is in the way
	ai->aiAttackObject( target, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
}

//-------------------------------------------------------------------------------------------------
/** mm24, 2026-11-27: she can be sunk, and then her strike group stops (mm26: only her own group,
	* and only a carrier kill breaks up a group).  Her death is EA's own carrier going down at the end of GLA 3:
	* where she dies her wreck takes her place (map.ini MM_OlympiaWreck<n>, made by her death's creation list), dead
	* from its first frame, which plays the sinking (1000 frames at 30 a second).  From then on:
	*  - her wreck drifts on the way she was sailing, slowing to a stop (mm26: she can be sunk under way).
	*  - her escorts fight no more: each holds its fire and sails for the nearest edge of the map, west, east or
	*    north (the sea's), at the group's speed, turning no tighter than a ship would, and is gone once past it
	*    (the map's waypoints "MM Olympia Exit West", "... East" and "... North" are those lines, out of sight
	*    past the map's edges).
	*  - her Raptors break off whatever they were doing, hold their fire and come back to circle her as she goes
	*    down; the ones on her deck go down with her (her wreck has its own).  Once she is under, their pilots get
	*    out one after another, within two seconds, and the planes go into the sea unexploded (their deaths of type
	*    EXTRA_8 in map.ini).
	* As before, nothing is remembered: her wreck says when she went down (its one death, the frame its body last
	* took damage), its speed comes from her way and its age, a ship's from her way, a Raptor's turn to bail out
	* from its own number. */
//-------------------------------------------------------------------------------------------------
static const Real MM_OLYMPIA_SINK_SECONDS = 1000.0f / 30.0f;		///< her wreck's animation
static const Real MM_OLYMPIA_BAILOUT_SPREAD_SECONDS = 2.0f;			///< her Raptors' pilots get out within this of one another
static const Real MM_OLYMPIA_MOURN_RADIUS = 450.0f;							///< her Raptors circle her this far out as she goes down
static const Real MM_OLYMPIA_TURN_RADIUS = 200.0f;							///< a ship's tightest turn at the group's speed
static const Real MM_OLYMPIA_DRIFT_SLOWING = 1.5f;							///< dist/sec^2: her wreck comes to rest 20 s after she is sunk at speed
static const Real MM_OLYMPIA_ON_DECK = 49.0f;										///< a Raptor of hers this little over the sea floor is on her deck (45, and slack)
static const char *const MM_OLYMPIA_EXITS[] = { "MM Olympia Exit West", "MM Olympia Exit East", "MM Olympia Exit North" };
/// (G40, mm47 Alexander, 2026-12-12) a map whose sea opens to the south may have this one too: its escorts then
/// leave by the south when that edge is the nearest.  A map without it is as before.
static const char *const MM_OLYMPIA_EXIT_SOUTH = "MM Olympia Exit South";

/** One of her strike group, once her carrier is sunk: it fights no more,
	* its Raptors' lasers neither (all the group does ends at the moment she
	* is lost; PointDefenseLaserUpdate asks).  FALSE for anything else. */
Bool mmOlympiaStoodDown( Object *obj )
{
	const Int group = obj != NULL ? mmOlympiaAnyGroupOf( obj->getTeam() ) : 0;
	return group != 0 && mmOlympiaWreck( group ) != NULL;
}

/// the frame she began to go down: her wreck's death, its body's last damage (a dead body takes no more); 0 before
static UnsignedInt mmOlympiaSinkFrame( const Object *wreck )
{
	if( wreck == NULL || !wreck->isEffectivelyDead() || wreck->getBodyModule() == NULL )
		return 0;
	return wreck->getBodyModule()->getLastDamageTimestamp();
}

/** Her wreck: on the way she was sailing, at her speed there, slowing by MM_OLYMPIA_DRIFT_SLOWING from her
	* sinking on; sunk at rest on her station, it stays where it is. */
static void mmOlympiaDrift( Object *wreck, Int group )
{
	const MMOlympiaRoute *route = mmOlympiaRoute( group );
	if( route == NULL )
		return;
	const Coord3D *pos = wreck->getPosition();
	const Real heading = normalizeAngle( wreck->getOrientation() - PI );		// her model's, as hers
	Real v = route->speedAt( route->project( pos->x, pos->y, heading ) );
	const UnsignedInt sunk = mmOlympiaSinkFrame( wreck );
	const UnsignedInt now = TheGameLogic->getFrame();
	const Real age = ( sunk != 0 && now > sunk ) ? (Real)( now - sunk ) * SECONDS_PER_LOGICFRAME_REAL : 0.0f;
	const Real coasting = MM_OLYMPIA_SPEED - MM_OLYMPIA_DRIFT_SLOWING * age;
	if( coasting < v )
		v = coasting;
	if( v <= 0.0f )
		return;
	Coord3D next = *pos;
	next.x += v * SECONDS_PER_LOGICFRAME_REAL * Cos( heading );
	next.y += v * SECONDS_PER_LOGICFRAME_REAL * Sin( heading );
	wreck->setPosition( &next );
}

/** Fight no more: none of what it was given, and no target of its own choosing - a computer player's mood
	* (hers is one): asleep, it does nothing at all of itself (her ships, which are carried); passive, it still
	* goes where it is sent (her Raptors), and what it would shoot back at is taken off it at once (mmOlympiaMourn). */
static void mmOlympiaStandDown( AIUpdateInterface *ai, Bool asleep )
{
	if( ai->getMoodMatrixValue() & ( asleep ? MM_Mood_Sleep : MM_Mood_Passive ) )
		return;
	ai->setAttitude( asleep ? AI_SLEEP : AI_PASSIVE );
	ai->aiIdle( CMD_FROM_AI );
}

/** One of her escorts once she is sunk: off the map at the nearest edge.  Caught under way, it goes on at the
	* group's speed; at rest on station it gets under way as it came in.  It turns as fast as its speed allows
	* (MM_OLYMPIA_TURN_RADIUS), and turning about it swings away from her, not across her wreck. */
static void mmOlympiaFlee( AIUpdateInterface *ai, Object *ship, Int group, const Object *wreck )
{
	mmOlympiaStandDown( ai, TRUE );
	const Waypoint *exits[ 3 ];
	for( Int i = 0; i < 3; ++i )
	{
		exits[ i ] = TheTerrainLogic->getWaypointByName( AsciiString( MM_OLYMPIA_EXITS[ i ] ) );
		if( exits[ i ] == NULL )
			return;
	}
	const Coord3D *pos = ship->getPosition();
	const Real toWest = pos->x - exits[ 0 ]->getLocation()->x;
	const Real toEast = exits[ 1 ]->getLocation()->x - pos->x;
	const Real toNorth = exits[ 2 ]->getLocation()->y - pos->y;
	const Waypoint *south = TheTerrainLogic->getWaypointByName( AsciiString( MM_OLYMPIA_EXIT_SOUTH ) );		// G40: optional
	const Bool hasSouth = south != NULL;
	const Real toSouth = hasSouth ? pos->y - south->getLocation()->y : 0.0f;
	if( toWest <= 0.0f || toEast <= 0.0f || toNorth <= 0.0f || ( hasSouth && toSouth <= 0.0f ) )
	{
		DEBUG_LOG(( "MM OLYMPIA ESCORT GONE frame %u: '%s' %u past the %s edge at (%.0f,%.0f)\n", TheGameLogic->getFrame(),
			ship->getName().str(), (UnsignedInt)ship->getID(), toWest <= 0.0f ? "west" : toEast <= 0.0f ? "east" : toNorth <= 0.0f ? "north" : "south",
			pos->x, pos->y ));
		TheGameLogic->destroyObject( ship );		// out of sight past the edge: gone
		return;
	}
	Real heading = PI;		// west
	if( toEast < toWest && toEast <= toNorth )
		heading = 0.0f;
	else if( toNorth < toWest && toNorth < toEast )
		heading = PI * 0.5f;
	if( hasSouth && toSouth < toWest && toSouth < toEast && toSouth < toNorth )
		heading = -PI * 0.5f;		// G40: the south edge the nearest

	Real speed = MM_OLYMPIA_SPEED;
	const MMOlympiaRoute *route = mmOlympiaRoute( group );
	const MMOlympiaPlace *place = mmOlympiaPlaceOf( ship, group );
	if( route != NULL && route->loopFrom < 0 && place != NULL )
	{
		// her group's way ends: from rest at its station spot, where it lay round her at her way's end
		const Real h = route->endHeading();
		const Real stationX = route->pts.back().x + place->ahead * Cos( h ) - place->left * Sin( h );
		const Real stationY = route->pts.back().y + place->ahead * Sin( h ) + place->left * Cos( h );
		const Real awayX = pos->x - stationX;
		const Real awayY = pos->y - stationY;
		const Real underWay = sqrtf( MM_OLYMPIA_START_SPEED * MM_OLYMPIA_START_SPEED + 2.0f * MM_OLYMPIA_ACCEL * sqrtf( awayX * awayX + awayY * awayY ) );
		if( underWay < speed )
			speed = underWay;
	}

	Real angle = ship->getOrientation();
	Real turn = stdAngleDiff( heading, angle );
	if( fabs( turn ) > PI * 5.0f / 6.0f && wreck != NULL )
	{
		// about: the way that takes it away from her
		const Coord3D *her = wreck->getPosition();
		const Real herOnLeft = ( her->x - pos->x ) * -Sin( angle ) + ( her->y - pos->y ) * Cos( angle );
		if( herOnLeft > 0.0f && turn > 0.0f )
			turn -= 2.0f * PI;
		else if( herOnLeft <= 0.0f && turn < 0.0f )
			turn += 2.0f * PI;
	}
	const Real most = speed / MM_OLYMPIA_TURN_RADIUS * SECONDS_PER_LOGICFRAME_REAL;
	if( turn > most )
		turn = most;
	else if( turn < -most )
		turn = -most;
	angle = normalizeAngle( angle + turn );
	const Real step = speed * SECONDS_PER_LOGICFRAME_REAL;
	Coord3D next = *pos;
	next.x += step * Cos( angle );
	next.y += step * Sin( angle );
	ship->setOrientation( angle );
	ship->setPosition( &next );
	ship->setModelConditionState( MODELCONDITION_MOVING );
}

/** One of her Raptors once she is sunk (her patrol, or one her carrier carried): on her deck it goes down with her;
	* in the air it circles her as she goes down and, once she is under, bails out on its turn. */
static void mmOlympiaMourn( AIUpdateInterface *ai, Object *jet, const Object *wreck )
{
	if( jet->testStatus( OBJECT_STATUS_DECK_HEIGHT_OFFSET ) && jet->getHeightAboveTerrain() < MM_OLYMPIA_ON_DECK )
	{
		TheGameLogic->destroyObject( jet );		// her wreck has its own on deck
		return;
	}
	const UnsignedInt sunk = mmOlympiaSinkFrame( wreck );
	if( sunk != 0 )
	{
		const UnsignedInt spread = (UnsignedInt)( MM_OLYMPIA_BAILOUT_SPREAD_SECONDS * LOGICFRAMES_PER_SECOND );
		const UnsignedInt turnToGo = sunk + (UnsignedInt)( MM_OLYMPIA_SINK_SECONDS * LOGICFRAMES_PER_SECOND )
			+ ( (UnsignedInt)jet->getID() * 7919u ) % ( spread + 1 );
		if( TheGameLogic->getFrame() >= turnToGo )
		{
			DEBUG_LOG(( "MM OLYMPIA BAILOUT frame %u (she went down at %u): '%s' %u at (%.0f,%.0f) %.0f up\n", TheGameLogic->getFrame(), sunk,
				jet->getTemplate()->getName().str(), (UnsignedInt)jet->getID(), jet->getPosition()->x, jet->getPosition()->y, jet->getHeightAboveTerrain() ));
			jet->kill( DAMAGE_UNRESISTABLE, DEATH_EXTRA_8 );
			return;
		}
	}
	mmOlympiaStandDown( ai, FALSE );
	if( ( TheGameLogic->getFrame() + jet->getID() ) % (UnsignedInt)ConvertClassicPlusFrames( 10 ) != 0 && !ai->isAttacking() )
		return;
	const Coord3D *center = wreck->getPosition();
	const Coord3D *pos = jet->getPosition();
	const Real dx = pos->x - center->x;
	const Real dy = pos->y - center->y;
	const Real distance = sqrtf( dx * dx + dy * dy );
	Coord3D goal;
	if( distance > MM_OLYMPIA_MOURN_RADIUS * 2.0f )
	{
		// far off: straight back to her
		goal.x = center->x + dx / distance * MM_OLYMPIA_MOURN_RADIUS;
		goal.y = center->y + dy / distance * MM_OLYMPIA_MOURN_RADIUS;
	}
	else
	{
		const Real angle = ( distance == 0.0f ? 0.0f : ATan2( dy, dx ) ) + MM_OLYMPIA_CAP_LEAD;
		goal.x = center->x + MM_OLYMPIA_MOURN_RADIUS * Cos( angle );
		goal.y = center->y + MM_OLYMPIA_MOURN_RADIUS * Sin( angle );
	}
	goal.z = pos->z;
	ai->aiMoveToPosition( &goal, CMD_FROM_AI );
}

/// TRUE when "me" belongs to the strike groups (or is one of their wrecks), which then must be updated every frame
static Bool mmOlympia( AIUpdateInterface *ai, Object *me )
{
	Team *team = me->getTeam();
	if( team == NULL || team->getPrototype() == NULL )
		return FALSE;
	/* (G115u) the two name tests below once a team prototype, not every update of every unit (0.36% of the logic
		 thread on a map without her): 0 neither, 1 her groups' prefix, 2 her player's own team.  The same answers. */
	const TeamPrototype *proto = team->getPrototype();
	Int kind = proto->friend_getNameKind();
	if( kind < 0 )
	{
		const AsciiString &name = team->getName();
		kind = name.startsWith( MM_OLYMPIA ) ? 1 : ( strcmp( name.str(), MM_OLYMPIA_PLAYER_TEAM ) == 0 ? 2 : 0 );
		proto->friend_setNameKind( kind );
	}
	if( kind == 0 )
		return FALSE;
	if( kind == 2 )
	{
		// her wrecks are on her player's own team
		const Int wreckGroup = mmOlympiaWreckGroupOf( me );
		if( wreckGroup == 0 )
			return FALSE;
		mmOlympiaDrift( me, wreckGroup );
		return TRUE;
	}
	if( me->isEffectivelyDead() )
		return TRUE;
	Int group = mmOlympiaGroupOf( team, MM_OLYMPIA_CAP );
	if( group != 0 )
	{
		const Object *wreck = mmOlympiaWreck( group );
		if( wreck != NULL )
			mmOlympiaMourn( ai, me, wreck );
		else
			mmOlympiaCap( ai, me, group );
		return TRUE;
	}
	group = mmOlympiaGroupOf( team, MM_OLYMPIA_ESCORTS );
	if( group != 0 )
	{
		if( mmOlympiaCarrier( group ) != NULL )
			mmOlympiaEscortFire( ai, me, group );
		else
			mmOlympiaFlee( ai, me, group, mmOlympiaWreck( group ) );
		return TRUE;
	}
	group = mmOlympiaGroupOf( team, MM_OLYMPIA_CARRIER );
	if( group != 0 && me->isKindOf( KINDOF_AIRCRAFT ) )
	{
		const Object *wreck = mmOlympiaWreck( group );
		if( wreck != NULL )
			mmOlympiaMourn( ai, me, wreck );
	}
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** Mirror Madness mm27 (2026-11-28): General Kwai's enrage, his two tank columns rolling in.  Column n
	* (1 or 2) is the team "MM Kwai Column <n>" of his column's player.  The map's scripts make its members by name
	* and, when it sets off, give the team the state "MM Rolling <speed>"; from then on the engine carries every member
	* along the map's waypoints "MM Kwai <n> Route 1", "... Route 2" and on (the first is where the column's head
	* starts), the way a train keeps to its line:
	*  - a member named "MM Kwai <n> at <back> <left>" or "MM Kwai <n> at <back> <left> <up>" is <back> behind the
	*    column's head along the way and <left> to its left across it (right when negative), on the ground or <up>
	*    over it, facing the way it goes, moving.  The state is "MM Rolling <speed> <start>": the head is <start> along
	*    the way when the column sets off (the way begins behind its tail), and <speed> times the time since then
	*    further on.  The first member to see the state adds the frame to it ("... from <frame>"), so each member's
	*    place follows from the frame alone - whatever order the members are carried in - and nothing else is
	*    remembered;
	*  - while carried a member is asleep (it does nothing of itself, as her carried ships do); on the frame its place
	*    comes MM_KWAI_INSET inside the map's border it is let go, awake again, and attack-moves on to the map's
	*    waypoint "MM Kwai Target" (the player's base), in a lane of its own (or hunts, without the waypoint);
	*    mm59 (2026-12-13, General Leang's divisions): when the map has a waypoint "MM Kwai <n> Release"
	*    a member is let go instead where its place along the way passes the point of the way nearest that waypoint,
	*    so the way can run on into the map through ground no column could squeeze through let go (the narrow gaps in
	*    EA's side strips on Leang's map); without the waypoint nothing changes;
	*  - "MM Kwai <n> rider <back> <k>" is put into the transport carried at <back> (a Helix with its Battle Bunker)
	*    the first time both are there.
	* Only teams named so are touched, and no other map has one: nothing else changes.  The ways read from the
	* waypoints are kept as the map's data (as hers are).  W3DDisplay.cpp's director films the columns from the same
	* state and ways (MMKwai_columnClock, MMKwai_routeAt). */
//-------------------------------------------------------------------------------------------------
static const char MM_KWAI_COLUMN[] = "MM Kwai Column ";		///< + the column's number
static const char MM_KWAI_ROLLING[] = "MM Rolling ";			///< the state the scripts give a column as it sets off
static const Int MM_KWAI_COLUMNS = 2;
static const Real MM_KWAI_INSET = 40.0f;						///< a member is let go once its place is this far inside the border
static const Real MM_KWAI_TANGENT_SPAN = 30.0f;					///< the way's direction at a point: from this far behind it to this far ahead
static const char MM_KWAI_TARGET[] = "MM Kwai Target";			///< the waypoint a member let go attack-moves to (the player's base)
static const Real MM_KWAI_TARGET_SPREAD = 3.0f;					///< its lane there: its place across the way, this many times as wide

/// the column a team is (1 or 2) when its name is "MM Kwai Column <n>", 0 for any other team
static Int mmKwaiColumnOf( const Team *team )
{
	if( team == NULL || const_cast<Team *>( team )->getPrototype() == NULL )
		return 0;
	const char *name = team->getName().str();
	const size_t length = sizeof( MM_KWAI_COLUMN ) - 1;
	if( strncmp( name, MM_KWAI_COLUMN, length ) != 0 )
		return 0;
	const char digit = name[ length ];
	if( digit < '1' || digit > '0' + MM_KWAI_COLUMNS || name[ length + 1 ] != 0 )
		return 0;
	return digit - '0';
}

/** (G131, exact) Object::getSetPieceKinds: which of the four set pieces' checks of a unit's update can concern it - each of
	* them begins with exactly this question and is over when the answer is no.  A template's and a team's name never change. */
Int AIUpdate_setPieceKinds( const Object *obj )
{
	Int kinds = 0;
	if( humveeIsOne( obj ) )
		kinds |= Object::SET_PIECE_HUMVEE;
	const Team *team = obj->getTeam();
	if( team != NULL && const_cast< Team * >( team )->getPrototype() != NULL )
	{
		const AsciiString &name = team->getName();
		if( name.startsWith( MM_OLYMPIA ) || strcmp( name.str(), MM_OLYMPIA_PLAYER_TEAM ) == 0 )
			kinds |= Object::SET_PIECE_OLYMPIA;
		if( mmKwaiColumnOf( team ) != 0 )
			kinds |= Object::SET_PIECE_KWAI;
		if( const_cast< Team * >( team )->getPrototype()->getName().startsWith( MM_HUMVEE_SQUAD ) )
			kinds |= Object::SET_PIECE_HUMVEE_SQUAD;
	}
	return kinds;
}

/// a column's way, read from the map's waypoints "MM Kwai <n> Route 1" and on
struct MMKwaiRoute
{
	const Waypoint *first;
	const Waypoint *last;
	Coord3D firstAt;
	Coord3D lastAt;
	Int count;
	std::vector<Coord2D> pts;
	std::vector<Real> along;			///< how far along the way each point is
	Real total;
	Real release;						///< mm59: how far along the way members are let go ("MM Kwai <n> Release"); < 0: none

	MMKwaiRoute() : first( NULL ), last( NULL ), count( 0 ), total( 0.0f ), release( -1.0f ) { firstAt.zero(); lastAt.zero(); }

	/// the point "s" along the way; before its start and past its end, on along its first and its last stretch
	void pointAt( Real s, Coord2D *out ) const
	{
		const Int n = (Int)pts.size();
		Int j = 0;
		if( s >= along[ n - 1 ] )
			j = n - 2;
		else if( s > 0.0f )
		{
			// the last point at or before s
			Int lo = 0, hi = n - 1;
			while( hi - lo > 1 )
			{
				const Int mid = ( lo + hi ) / 2;
				if( along[ mid ] <= s )
					lo = mid;
				else
					hi = mid;
			}
			j = lo < n - 2 ? lo : n - 2;
		}
		const Real length = along[ j + 1 ] - along[ j ];
		const Real u = length > 0.0f ? ( s - along[ j ] ) / length : 0.0f;
		out->x = pts[ j ].x + u * ( pts[ j + 1 ].x - pts[ j ].x );
		out->y = pts[ j ].y + u * ( pts[ j + 1 ].y - pts[ j ].y );
	}

	/// which way the way goes at "s": from the point MM_KWAI_TANGENT_SPAN behind it to the one as far ahead
	Real headingAt( Real s ) const
	{
		Coord2D a, b;
		pointAt( s - MM_KWAI_TANGENT_SPAN, &a );
		pointAt( s + MM_KWAI_TANGENT_SPAN, &b );
		return ATan2( b.y - a.y, b.x - a.x );
	}

	/// how far along the way the point of it nearest (x, y) is
	Real project( Real x, Real y ) const
	{
		Real best = 0.0f;
		Real bestD2 = 0.0f;
		for( size_t j = 0; j + 1 < pts.size(); ++j )
		{
			const Real dx = pts[ j + 1 ].x - pts[ j ].x;
			const Real dy = pts[ j + 1 ].y - pts[ j ].y;
			const Real l2 = dx * dx + dy * dy;
			Real u = l2 > 0.0f ? ( ( x - pts[ j ].x ) * dx + ( y - pts[ j ].y ) * dy ) / l2 : 0.0f;
			if( u < 0.0f )
				u = 0.0f;
			else if( u > 1.0f )
				u = 1.0f;
			const Real qx = pts[ j ].x + u * dx - x;
			const Real qy = pts[ j ].y + u * dy - y;
			const Real d2 = qx * qx + qy * qy;
			if( j == 0 || d2 < bestD2 )
			{
				bestD2 = d2;
				best = along[ j ] + u * ( along[ j + 1 ] - along[ j ] );
			}
		}
		return best;
	}
};
static MMKwaiRoute s_mmKwaiRoutes[ MM_KWAI_COLUMNS + 1 ];

static const Waypoint *mmKwaiRouteWaypoint( Int column, Int index )
{
	char name[ 64 ];
	snprintf( name, sizeof( name ), "MM Kwai %d Route %d", column, index );
	return TheTerrainLogic->getWaypointByName( AsciiString( name ) );
}

/// the column's way, read again whenever its first or last waypoint is not the one it was (another map); NULL: none
static const MMKwaiRoute *mmKwaiRoute( Int column )
{
	if( column < 1 || column > MM_KWAI_COLUMNS || TheTerrainLogic == NULL )
		return NULL;
	MMKwaiRoute &route = s_mmKwaiRoutes[ column ];
	const Waypoint *first = mmKwaiRouteWaypoint( column, 1 );
	if( first == NULL )
		return NULL;
	if( route.first == first && route.last != NULL && route.firstAt.x == first->getLocation()->x && route.firstAt.y == first->getLocation()->y )
	{
		const Waypoint *last = mmKwaiRouteWaypoint( column, route.count );
		const Waypoint *beyond = mmKwaiRouteWaypoint( column, route.count + 1 );
		if( last == route.last && beyond == NULL && route.lastAt.x == last->getLocation()->x && route.lastAt.y == last->getLocation()->y )
			return &route;
	}
	route.first = NULL;
	route.last = NULL;
	route.count = 0;
	route.release = -1.0f;
	route.pts.clear();
	route.along.clear();
	for( Int i = 1; ; ++i )
	{
		const Waypoint *wp = mmKwaiRouteWaypoint( column, i );
		if( wp == NULL )
			break;
		Coord2D at;
		at.x = wp->getLocation()->x;
		at.y = wp->getLocation()->y;
		route.pts.push_back( at );
		route.last = wp;
		route.count = i;
	}
	if( route.pts.size() < 2 )
	{
		route.last = NULL;
		route.count = 0;
		return NULL;
	}
	route.first = first;
	route.firstAt = *first->getLocation();
	route.lastAt = *route.last->getLocation();
	route.along.push_back( 0.0f );
	for( size_t j = 1; j < route.pts.size(); ++j )
	{
		const Real dx = route.pts[ j ].x - route.pts[ j - 1 ].x;
		const Real dy = route.pts[ j ].y - route.pts[ j - 1 ].y;
		route.along.push_back( route.along.back() + sqrtf( dx * dx + dy * dy ) );
	}
	route.total = route.along.back();
	// mm59: where its members are let go, when the map says ("MM Kwai <n> Release": the point of the way nearest it)
	char releaseName[ 64 ];
	snprintf( releaseName, sizeof( releaseName ), "MM Kwai %d Release", column );
	const Waypoint *release = TheTerrainLogic->getWaypointByName( AsciiString( releaseName ) );
	if( release != NULL )
		route.release = route.project( release->getLocation()->x, release->getLocation()->y );
	DEBUG_LOG(( "MM KWAI ROUTE column %d: %d points, %.0f long, let go %s %.0f along\n", column, route.count, route.total,
		release != NULL ? "at" : "inside the border, none set:", route.release ));
	return &route;
}

/** The column's speed, where its head starts along its way and the frame it set off, from its team's state; FALSE
	* before it sets off.  The first member to see "MM Rolling <speed> <start>" (mayStart) adds this frame to it:
	* "MM Rolling <speed> <start> from <frame>". */
static Bool mmKwaiClock( Team *team, Real *speed, Real *start, UnsignedInt *from, Bool mayStart )
{
	const AsciiString &state = team->getState();
	const size_t length = sizeof( MM_KWAI_ROLLING ) - 1;
	if( strncmp( state.str(), MM_KWAI_ROLLING, length ) != 0 )
		return FALSE;
	Real v = 0.0f, s0 = 0.0f;
	if( sscanf( state.str() + length, "%f %f", &v, &s0 ) < 1 || !( v > 0.0f ) )
		return FALSE;
	UnsignedInt f = 0;
	const char *fromText = strstr( state.str() + length, " from " );
	if( fromText != NULL )
		f = (UnsignedInt)strtoul( fromText + 6, NULL, 10 );
	else
	{
		if( !mayStart )
			return FALSE;
		f = TheGameLogic->getFrame();
		char text[ 128 ];
		snprintf( text, sizeof( text ), "%s from %u", state.str(), f );
		DEBUG_LOG(( "MM KWAI COLUMN frame %u: %s sets off, %.1f a second, its head %.0f along its way\n", f, team->getName().str(), v, s0 ));
		team->setState( AsciiString( text ) );
	}
	*speed = v;
	*start = s0;
	*from = f;
	return TRUE;
}

/// a member's place in its column, from its name ("MM Kwai <n> at <back> <left> [<up>]"); FALSE for none
static Bool mmKwaiPlaceOf( const Object *obj, Int column, Real *back, Real *left, Real *up )
{
	Int n = 0;
	Real b = 0.0f, l = 0.0f, u = 0.0f;
	const Int got = sscanf( obj->getName().str(), "MM Kwai %d at %f %f %f", &n, &b, &l, &u );
	if( got < 3 || n != column )
		return FALSE;
	*back = b;
	*left = l;
	*up = got >= 4 ? u : 0.0f;
	return TRUE;
}

/// where a place <left> across the way at "s" is, on the ground (or <up> over it), and the way's heading there
static void mmKwaiPlaceAt( const MMKwaiRoute *route, Real s, Real left, Real up, Coord3D *at, Real *heading )
{
	Coord2D p;
	route->pointAt( s, &p );
	const Real h = route->headingAt( s );
	at->x = p.x - left * Sin( h );
	at->y = p.y + left * Cos( h );
	at->z = TheTerrainLogic->getGroundHeight( at->x, at->y ) + up;
	*heading = h;
}

/// TRUE when (x, y) is MM_KWAI_INSET inside the map's border (the one in force)
static Bool mmKwaiInside( const Coord3D *at )
{
	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	return at->x > extent.lo.x + MM_KWAI_INSET && at->x < extent.hi.x - MM_KWAI_INSET &&
		at->y > extent.lo.y + MM_KWAI_INSET && at->y < extent.hi.y - MM_KWAI_INSET;
}

/// TRUE when a member whose place is "s" along the way (at "at") is let go: past the way's release point when the map
/// sets one (mm59), else MM_KWAI_INSET inside the border
static Bool mmKwaiLetGo( const MMKwaiRoute *route, Real s, const Coord3D *at )
{
	if( route->release >= 0.0f )
		return s >= route->release;
	return mmKwaiInside( at );
}

/// a rider ("MM Kwai <n> rider <back> <k>") into its transport, the member of its column carried at <back> up in the air
static void mmKwaiBoard( Object *me, Int column, Team *team )
{
	if( me->getContainedBy() != NULL )
		return;
	Int n = 0, k = 0;
	Real b = 0.0f;
	if( sscanf( me->getName().str(), "MM Kwai %d rider %f %d", &n, &b, &k ) != 3 || n != column )
		return;
	for( DLINK_ITERATOR<Object> iter = team->iterate_TeamMemberList(); !iter.done(); iter.advance() )
	{
		Object *carrier = iter.cur();
		Real back, left, up;
		if( carrier == NULL || carrier == me || carrier->isEffectivelyDead() || !mmKwaiPlaceOf( carrier, column, &back, &left, &up ) )
			continue;
		if( up <= 0.0f || fabs( back - b ) > 0.5f )
			continue;
		ContainModuleInterface *contain = carrier->getContain();
		if( contain != NULL && contain->isValidContainerFor( me, TRUE ) )
		{
			contain->addToContain( me );
			DEBUG_LOG(( "MM KWAI COLUMN frame %u: %s boards %s\n", TheGameLogic->getFrame(), me->getName().str(), carrier->getName().str() ));
		}
		return;
	}
}

/// how far along its way the column's head is on "frame" (the same sum on every frame that asks)
static Real mmKwaiHead( Real speed, Real start, UnsignedInt from, UnsignedInt frame )
{
	return start + ( frame > from ? speed * (Real)( frame - from ) * SECONDS_PER_LOGICFRAME_REAL : 0.0f );
}

/// TRUE when "me" is carried in one of Kwai's columns (it must then be updated every frame)
static Bool mmKwaiColumn( AIUpdateInterface *ai, Object *me )
{
	Team *team = me->getTeam();
	const Int column = mmKwaiColumnOf( team );
	if( column == 0 || me->isEffectivelyDead() )
		return FALSE;
	Real speed = 0.0f, start = 0.0f;
	UnsignedInt from = 0;
	if( !mmKwaiClock( team, &speed, &start, &from, TRUE ) )
		return TRUE;		// made, not off yet: kept awake for the frame it sets off
	const MMKwaiRoute *route = mmKwaiRoute( column );
	if( route == NULL )
		return FALSE;
	Real back, left, up;
	if( !mmKwaiPlaceOf( me, column, &back, &left, &up ) )
	{
		mmKwaiBoard( me, column, team );
		return FALSE;
	}
	const UnsignedInt now = TheGameLogic->getFrame();
	Coord3D at;
	Real heading;
	const Real sNow = mmKwaiHead( speed, start, from, now ) - back;
	mmKwaiPlaceAt( route, sNow, left, up, &at, &heading );
	if( mmKwaiLetGo( route, sNow, &at ) )
	{
		// let go on the frame its place first came inside (the frame before's place worked out as that frame did)
		if( now > from )
		{
			Coord3D before;
			Real headingBefore;
			const Real sBefore = mmKwaiHead( speed, start, from, now - 1 ) - back;
			mmKwaiPlaceAt( route, sBefore, left, up, &before, &headingBefore );
			if( !mmKwaiLetGo( route, sBefore, &before ) )
			{
				// on the ground it was held while carried (below): it moves of itself again, at the pace it was carried
				if( up <= 0.0f && me->isDisabledByType( DISABLED_HELD ) )
					me->clearDisabled( DISABLED_HELD );
				ai->setAttitude( AI_NORMAL );
				// on into the arena: an attack move to the map's waypoint "MM Kwai Target" (the player's base), each in
				// its own lane (its place across the way, MM_KWAI_TARGET_SPREAD times as wide), so the column keeps
				// rolling in and fights whatever it meets; without the waypoint it hunts
				const Waypoint *target = TheTerrainLogic->getWaypointByName( AsciiString( MM_KWAI_TARGET ) );
				if( target != NULL )
				{
					Coord3D goal = *target->getLocation();
					goal.x -= MM_KWAI_TARGET_SPREAD * left * Sin( heading );
					goal.y += MM_KWAI_TARGET_SPREAD * left * Cos( heading );
					goal.z = TheTerrainLogic->getGroundHeight( goal.x, goal.y );
					ai->aiAttackMoveToPosition( &goal, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
				}
				else
					ai->aiHunt( CMD_FROM_AI );
				DEBUG_LOG(( "MM KWAI COLUMN frame %u: %s let go at (%.0f,%.0f)\n", now, me->getName().str(), at.x, at.y ));
			}
		}
		return FALSE;
	}
	if( !( ai->getMoodMatrixValue() & MM_Mood_Sleep ) )
	{
		ai->setAttitude( AI_SLEEP );
		ai->aiIdle( CMD_FROM_AI );
	}
	me->setPosition( &at );
	me->setOrientation( heading );
	me->setModelConditionState( MODELCONDITION_MOVING );
	PhysicsBehavior *physics = me->getPhysics();
	if( physics != NULL )
	{
		physics->resetDynamicPhysics();
		/* 2026-11-28: the Red Guards did not run until they came into the arena, and the tanks kicked up
			 no dirt.  The draw modules go by the physics' speed: the treads' dirt (W3DTankDraw) and the run, played at
			 the pace of the ground it covers (W3DModelDraw::adjustAnimSpeedToMovementSpeed).  Carried with no speed,
			 the physics' frame settled the member against the ground and left it a hair of one, and the run played at
			 that pace: it stood on the frame it started on.  On the ground a member is now held, so the physics leaves
			 it where it is carried (no gravity, no friction), and moving at the pace it is carried, its step from this
			 frame's place to the next one's.  (A Helix, up in the air, has nothing that goes by it.) */
		if( up <= 0.0f )
		{
			if( !me->isDisabledByType( DISABLED_HELD ) )
				me->setDisabled( DISABLED_HELD );
			Coord3D next;
			Real headingNext;
			mmKwaiPlaceAt( route, mmKwaiHead( speed, start, from, now + 1 ) - back, left, up, &next, &headingNext );
			Coord3D step;
			step.x = next.x - at.x;
			step.y = next.y - at.y;
			step.z = 0.0f;
			physics->addVelocityTo( &step );
		}
	}
	return TRUE;
}

/// W3DDisplay.cpp's director: column n's speed, where its head started and the frame it set off, once it rolls
/// (nothing is changed)
Bool MMKwai_columnClock( Int column, Real *speed, Real *start, UnsignedInt *from )
{
	if( column < 1 || column > MM_KWAI_COLUMNS || TheTeamFactory == NULL )
		return FALSE;
	char name[ 64 ];
	snprintf( name, sizeof( name ), "%s%d", MM_KWAI_COLUMN, column );
	Team *team = TheTeamFactory->findTeam( AsciiString( name ) );
	if( team == NULL )
		return FALSE;
	return mmKwaiClock( team, speed, start, from, FALSE );
}

/// W3DTankDraw.cpp: TRUE when "obj" is a member of one of Kwai's columns (nothing is changed)
Bool MMKwai_isColumnMember( const Object *obj )
{
	return obj != NULL && mmKwaiColumnOf( obj->getTeam() ) != 0;
}

/// W3DDisplay.cpp's director: the point "s" along column n's way, on the ground, and which way the way goes there
Bool MMKwai_routeAt( Int column, Real s, Coord3D *at, Real *heading )
{
	const MMKwaiRoute *route = mmKwaiRoute( column );
	if( route == NULL )
		return FALSE;
	Real h;
	mmKwaiPlaceAt( route, s, 0.0f, 0.0f, at, &h );
	if( heading != NULL )
		*heading = h;
	return TRUE;
}

/// W3DDisplay.cpp's director: how far along column n's way the point of it nearest (x, y) is, and how long the way is
Bool MMKwai_routeProject( Int column, Real x, Real y, Real *s, Real *total )
{
	const MMKwaiRoute *route = mmKwaiRoute( column );
	if( route == NULL )
		return FALSE;
	*s = route->project( x, y );
	*total = route->total;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** mm26 (Mirror Madness): its carrier's deck moved under it (MMDeckMove; FlightDeckBehavior::mmSail and
	* JetAIUpdate::mmRideDeck decide when): its path, the places it moves for and the marks it keeps of its own
	* progress, all on her deck or over it, go with the deck. */
//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::mmCarryGoals( const MMDeckMove &move )
{
	if( m_path != NULL )
	{
		for( PathNode *node = m_path->getFirstNode(); node != NULL; node = node->getNext() )
		{
			Coord3D at = *node->getPosition();
			move.apply( &at );
			node->setPosition( &at );
			Coord2D dir;
			Real dist;
			if( node->getNextOptimized( &dir, &dist ) != NULL )
			{
				move.turnDirection( &dir );
				node->friend_setNextOptimizedCache( dir, dist );
			}
		}
		m_path->invalidateCachedPointOnPath();
	}
	move.apply( &m_requestedDestination );
	move.apply( &m_finalPosition );
	if( m_locomotorGoalType == POSITION_ON_PATH || m_locomotorGoalType == POSITION_EXPLICIT )
		move.apply( &m_locomotorGoalData );
	else if( m_locomotorGoalType == ANGLE )
		m_locomotorGoalData.x = normalizeAngle( m_locomotorGoalData.x + move.turn );
	move.apply( &m_lastProgressPos );
	m_lastProgressAngle = normalizeAngle( m_lastProgressAngle + move.turn );
	move.apply( &m_ditherFrom );
	move.apply( &m_rescueTo );
	getStateMachine()->mmCarry( move );
}

/** (G174, rules generation 50) A fallen soldier has nothing to think about: his machine stands in its last state, he goes nowhere and
	* aims at nothing.  EA kept him awake, a hundred and forty turns a tick in a big match; and one who fell on the road still tried to
	* get on after three seconds, and asked those round him to make way (stuckRescue).  Only the plain AI, and only on legs: a wreck's
	* rotors turn on, and other kinds see to things of their own. */
Bool AIUpdateInterface::isDeadForGood( void ) const
{
	static const NameKeyType s_plain = NAMEKEY( "AIUpdateInterface" );
	return isAiInDeadState() && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G164 && getObject()->isKindOf( KINDOF_INFANTRY )
		&& getModuleNameKey() == s_plain && m_stateMachine != NULL && m_stateMachine->getCurrentStateID() == AI_DEAD
		&& ( m_curLocomotor == NULL || !m_curLocomotor->getLocomotorWorksWhenDead() );
}

//-------------------------------------------------------------------------------------------------
/** (G241) What a computer player or a script tells the units of a team: the orders that keep a unit busy from here on. */
static Bool isOrderToTeam( AICommandType order )
{
	switch( order )
	{
		case AICMD_MOVE_TO_POSITION:
		case AICMD_FOLLOW_WAYPOINT_PATH:
		case AICMD_FOLLOW_WAYPOINT_PATH_AS_TEAM:
		case AICMD_FOLLOW_WAYPOINT_PATH_EXACT:
		case AICMD_FOLLOW_WAYPOINT_PATH_AS_TEAM_EXACT:
		case AICMD_ATTACKFOLLOW_WAYPOINT_PATH:
		case AICMD_ATTACKFOLLOW_WAYPOINT_PATH_AS_TEAM:
		case AICMD_ATTACKMOVE_TO_POSITION:
		case AICMD_ATTACK_TEAM:
		case AICMD_ATTACK_AREA:
		case AICMD_HUNT:
		case AICMD_GUARD_POSITION:
		case AICMD_GUARD_OBJECT:
		case AICMD_GUARD_AREA:
			return TRUE;
		default:
			return FALSE;
	}
}

/// (G241) whether that place lies on the ground a building stands on
static Bool standsOn( const Object *building, const Coord3D &place )
{
	if( building == NULL )
		return FALSE;
	const GeometryInfo &shape = building->getGeometryInfo();
	const Real right = place.x - building->getPosition()->x;
	const Real up = place.y - building->getPosition()->y;
	if( shape.getGeomType() != GEOMETRY_BOX )
		return sqr( right ) + sqr( up ) <= sqr( shape.getMajorRadius() );
	const Coord3D *front = building->getUnitDirectionVector2D();
	return fabs( right * front->x + up * front->y ) <= shape.getMajorRadius() && fabs( up * front->x - right * front->y ) <= shape.getMinorRadius();
}

UpdateSleepTime AIUpdateInterface::update( void )
{
	//DEBUG_LOG(("AIUpdateInterface frame %d: %08lx\n",TheGameLogic->getFrame(),getObject()));

	USE_PERF_TIMER(AIUpdateInterface_update)
	
	m_isInUpdate = TRUE;

	m_completedWaypoint = NULL; // Reset so state machine update can set it if we just completed the path.

	// assume we can sleep forever, unless the state machine (or turret, etc) demand otherwise
	UpdateSleepTime subMachineSleep = UPDATE_SLEEP_FOREVER;

	// (G115a) logging only: the state this update began in, and which parts asked for the next frame
	const Int probeState = TheAISleepProbeOn ? (Int)getAIStateType() : -1;
	Bool probeMachine = FALSE, probeTurret = FALSE, probeLocoNone = FALSE, probeDead = FALSE;
	Int probeLocoWhy = LOCO_WHY_UNKNOWN;

	StateReturnType stRet = getStateMachine()->updateStateMachine();

	// (G131) each asks for its own names first, so an object none of them concerns is told from its own flags
	const Int setPieceKinds = getObject()->getSetPieceKinds();
	if( setPieceKinds & Object::SET_PIECE_HUMVEE )
		humveeKeepItsDistance( this, getObject() );
	if( setPieceKinds & Object::SET_PIECE_HUMVEE_SQUAD )
		humveeSquadOnFoot( this, getObject() );
	const Bool olympia = ( setPieceKinds & Object::SET_PIECE_OLYMPIA ) && mmOlympia( this, getObject() );
	const Bool kwaiColumn = ( setPieceKinds & Object::SET_PIECE_KWAI ) && mmKwaiColumn( this, getObject() );		// Mirror Madness mm27: Kwai's tank columns

	// Orders the player gave while the unit was still on its exit path (isAllowedToRespondToAiCommands
	// kept them), now that it is out: given in the order they came, as they would have been had it been
	// listening, and the first one drops the trip to the producer's rally point like any order does.
	// One that is now inside something was put there by somebody else, and an order whose target is
	// gone has nothing left to do.
	if (!m_ordersAfterExit.empty() && !isExitingProducer())
	{
		std::vector<AICommandParmsStorage> orders;
		orders.swap( m_ordersAfterExit );
		if (getObject()->getContainedBy() == NULL)
		{
			for (std::vector<AICommandParmsStorage>::const_iterator it = orders.begin(); it != orders.end(); ++it)
			{
				AICommandParms parms( AICMD_NO_COMMAND, CMD_FROM_PLAYER );
				it->reconstitute( parms );
				if (it->getTargetObjectID() != INVALID_ID && parms.m_obj == NULL)
					continue;
				// (G241) "guard where you are", told to a unit in the factory's hall: where it is now
				if (parms.m_cmd == AICMD_GUARD_POSITION && parms.m_cmdSource != CMD_FROM_PLAYER && standsOn( TheGameLogic->findObjectByID( getObject()->getProducerID() ), parms.m_pos ))
					parms.m_pos = *getObject()->getPosition();
				aiDoCommand( &parms );
			}
			stRet = STATE_CONTINUE;
		}
	}

	// A unit that was just built walks a short exit path out of its producer and then, if the player
	// set a rally point, attack moves to it - so it stops and fights whatever it runs into on the way
	// instead of taking the shots and walking on.  This is checked right after the machine ran,
	// because finishing (or failing) the exit path is what drops us into idle in the first place.
	// Something with nothing to fight with - a dozer, a supply truck, an empty ambulance - has no
	// reason to stop for what it meets, so it takes the plain move instead.  isAbleToAttack alone
	// does not say that: a dozer or a GLA worker carries a mine disarming weapon and an ambulance a
	// hazard cleanup one, and both count as weapons there.
	if (m_hasExitProductionRallyPoint && getAIStateType() == AI_IDLE)
	{
		Coord3D rallyPoint = m_exitProductionRallyPoint;
		m_hasExitProductionRallyPoint = FALSE;
		const Bool fights = getObject()->isAbleToAttack() && hasFightingWeapon(getObject());

		// a rally point across the map is reached through the tunnels when they are shorter
		const Real walkX = rallyPoint.x - getObject()->getPosition()->x;
		const Real walkY = rallyPoint.y - getObject()->getPosition()->y;
		Object *entrance = TunnelTracker::findTunnelShortcut( getObject(), getObject()->getPosition(),
			&rallyPoint, (Real)sqrt( walkX * walkX + walkY * walkY ) );
		const Bool tunnelled = entrance != NULL
			&& takeTunnelTrip( entrance, &rallyPoint, fights ? TUNNEL_TRIP_ATTACK_MOVE : TUNNEL_TRIP_MOVE, CMD_FROM_AI );
		if (!tunnelled)
		{
			if (fights)
				privateAttackMoveToPosition( &rallyPoint, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
			else
				privateMoveToPosition( &rallyPoint, CMD_FROM_AI );
		}
		stRet = STATE_CONTINUE;
	}

	// A unit that was sent to pick up a salvage crate walks back to the spot it was standing on, so
	// the line it was part of closes up again instead of drifting to wherever the wrecks fell.  The
	// crate is reached, and the trip ends, by dropping into idle, which is the same signal the rally
	// point above waits for.
	if (m_hasSalvageReturnPosition && getAIStateType() == AI_IDLE)
	{
		Coord3D returnPosition = m_salvageReturnPosition;
		m_hasSalvageReturnPosition = FALSE;
		privateMoveToPosition( &returnPosition, CMD_FROM_AI );
		stRet = STATE_CONTINUE;
	}

	// A move order that a tunnel shortened: idle inside the network means the enter just finished, so
	// leave by the mouth nearest the goal that the goal can be walked to from, the one the shortcut was
	// chosen for; idle outside means the exit is done, or the enter gave up, and either way what is left
	// is the walk to the goal.
	if (m_hasTunnelTrip && getAIStateType() == AI_IDLE)
	{
		Object *me = getObject();
		Object *tunnel = me->getContainedBy();
		if (tunnel != NULL && tunnel->getContain()->isTunnelContain())
		{
			Object *exit = me->getControllingPlayer()->getTunnelSystem()->findTunnelNear( &m_tunnelTripGoal, me );
			privateExit( exit != NULL ? exit : tunnel, CMD_FROM_AI );
		}
		else
		{
			Coord3D goal = m_tunnelTripGoal;
			m_hasTunnelTrip = FALSE;
			if (m_tunnelTripEnd == TUNNEL_TRIP_ATTACK_MOVE && me->isAbleToAttack() && hasFightingWeapon(me))
				privateAttackMoveToPosition( &goal, NO_MAX_SHOTS_LIMIT, CMD_FROM_AI );
			else
				privateMoveToPosition( &goal, CMD_FROM_AI );
		}
		stRet = STATE_CONTINUE;
	}

	// An auto garrison: idle inside means the seat is taken and the search is over; idle outside means
	// the building turned the unit away, full, gone, taken or out of reach, and the next one gets its turn.
	if (m_isSeekingGarrison && getAIStateType() == AI_IDLE)
	{
		const Object *building = getObject()->getContainedBy();
		if (building != NULL)
		{
			DEBUG_LOG(("AUTO GARRISON: frame %d '%s' %d is in '%s' %d\n", TheGameLogic->getFrame(), getObject()->getTemplate()->getName().str(),
				getObject()->getID(), building->getTemplate()->getName().str(), building->getID()));
			m_isSeekingGarrison = FALSE;
		}
		else
			enterNextFreeGarrison();
		stRet = STATE_CONTINUE;
	}

	if (IS_STATE_SLEEP(stRet))
	{
		Int frames = GET_STATE_SLEEP_FRAMES(stRet);
		if (frames < subMachineSleep)
			subMachineSleep = UPDATE_SLEEP(frames);
	}
	else
	{
		// it's STATE_CONTINUE, STATE_SUCCESS, or STATE_FAILURE, 
		// any of which will probably require next frame
		subMachineSleep = UPDATE_SLEEP_NONE;
		probeMachine = TRUE;
	}

	// note that this is all OK with sleepiness, since m_movementComplete can
	// only be set via our statemachine (via friend_startingMove or friend_endMove),
	// which we just called. thus we should
	// never have worry about waking ourselves up when this changes, since
	// if it changes the code will always flow thru here anyway. (srj)
	if (m_movementComplete)
	{
		setQueueForPathTime(0);

		/* Arrived, so the march is over.  The slot deliberately outlives a route (see
			 crowdReleaseCorridor) and this is the other end of that: without it a unit that finished a
			 group move would still be carrying its place in a formation that has stopped existing, and
			 would ride the lane for that place the next time anything sent it anywhere. */
		clearCrowdLane();

		// destroy path
		destroyPath();
		setLocomotorGoalNone();

		getObject()->clearModelConditionState(MODELCONDITION_MOVING);

		Coord3D goalPos;
		if (TheAI->pathfinder()->goalPosition(getObject(), &goalPos)) 
		{
			// Pop to goal - This shouldn't happen (often), but make sure we got to where we're going.
			Real dx = goalPos.x-getObject()->getPosition()->x;
			Real dy = goalPos.y-getObject()->getPosition()->y;
			if (dx*dx+dy*dy>=PATHFIND_CELL_SIZE_F*PATHFIND_CELL_SIZE_F) 
			{
				// Too far, so just grid current pos.
				goalPos = *getObject()->getPosition();
				TheAI->pathfinder()->snapPosition(getObject(), &goalPos);
			}
			setFinalPosition(&goalPos);
			TheAI->pathfinder()->updateGoal(getObject(), &goalPos, getObject()->getLayer());
		}
		m_movementComplete = FALSE;
#ifdef DEBUG_LOGGING
		if( m_repeatCount >= 30 && m_ignoreObstacleID != INVALID_ID && strstr( getObject()->getTemplate()->getName().str(), "Ranger" ) != NULL )
		{
			static Int s_rangerDrops = 0;
			if( s_rangerDrops < 40 )
			{
				++s_rangerDrops;
				DEBUG_LOG(( "RANGER DROPS IGNORE frame %u: %u, movement complete, stops ignoring %u; waiting for a path %d\n",
					TheGameLogic->getFrame(), (UnsignedInt)getObject()->getID(), (UnsignedInt)m_ignoreObstacleID, (Int)m_waitingForPath ));
			}
		}
#endif
		ignoreObstacle(NULL);
	}

	UnsignedInt now = TheGameLogic->getFrame();
	if (m_queueForPathFrame != 0)
	{
		if (now >= m_queueForPathFrame)
		{
			setQueueForPathTime(0);
			queueForPathOrRetry();
		}
		else
		{
			UnsignedInt sleepForPathDelta = m_queueForPathFrame - now;
			if (sleepForPathDelta < subMachineSleep)
				subMachineSleep = UPDATE_SLEEP(sleepForPathDelta);
		}
	}
	else if (m_waitingForPath && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G118 &&
					 !TheAI->pathfinder()->isQueuedForPath(getObject()->getID()))
	{
		/* (G118, rules generation 33) waiting for a path that nothing will ever bring: not in the queue, and no retry
			 (an arrival above clears the retry a quick re-ask in the same update had just set).  Only the queue answers a
			 wait, and the move states keep waiting for it - in the Hotstepper v4 match 50 units did, nine of them two
			 minutes or more, Rangers forty minutes, forty units from their goal on open ground.  So the ask goes back in. */
#ifdef DEBUG_LOGGING
		static Int s_lostWaitLines = 0;
		if (s_lostWaitLines < 300)
		{
			++s_lostWaitLines;
			DEBUG_LOG(("PATH WAIT LOST frame %u: '%s' %u player %d at (%.0f,%.0f), state %d, asked (%.0f,%.0f): queued again\n",
				now, getObject()->getTemplate()->getName().str(), (UnsignedInt)getObject()->getID(),
				getObject()->getControllingPlayer() ? getObject()->getControllingPlayer()->getPlayerIndex() : -1,
				getObject()->getPosition()->x, getObject()->getPosition()->y, (Int)getCurrentStateID(),
				m_requestedDestination.x, m_requestedDestination.y));
		}
#endif
		queueForPathOrRetry();
	}

	Object *obj = getObject();

	if (! obj->isEffectivelyDead() &&
			! obj->isDisabledByType( DISABLED_PARALYZED ) &&
			! obj->isDisabledByType( DISABLED_UNMANNED ) &&
			! obj->isDisabledByType( DISABLED_EMP ) &&
			! obj->isDisabledByType( DISABLED_SUBDUED ) &&
			! obj->isDisabledByType( DISABLED_HACKED ) )
	{
		// If we are dead, don't let the turrets do anything anymore, or else they will keep attacking
		for (int i = 0; i < MAX_TURRETS; ++i)
		{
			if (m_turretAI[i])
			{
				UpdateSleepTime tmp = m_turretAI[i]->updateTurretAI();
				if (tmp < subMachineSleep)
					subMachineSleep = tmp;
				if (tmp == UPDATE_SLEEP_NONE)
					probeTurret = TRUE;
			}
		}
	}

	// must do death check outside of the state machine update, to avoid corruption
	if (isAiInDeadState() && !(getStateMachine()->getCurrentStateID() == AI_DEAD) )
	{
		/// @todo Yikes! If we are not interruptable, and we die, what do we do? (MSB)
		getStateMachine()->clear();
		getStateMachine()->setState( AI_DEAD );
		getStateMachine()->lock("AIUpdateInterface::update");
		// strangely, dead things need to NOT sleep at all. (but they don't stay dead for long,
		// so this is not too bad.)
		subMachineSleep = UPDATE_SLEEP_NONE;
		probeDead = TRUE;
	}

	// do this objects movement
	s_lastLocoWhy = LOCO_WHY_UNKNOWN;
	UpdateSleepTime tmp = doLocomotor();
	if (tmp < subMachineSleep)
		subMachineSleep = tmp;
	if (tmp == UPDATE_SLEEP_NONE)
	{
		probeLocoNone = TRUE;
		probeLocoWhy = s_lastLocoWhy;
	}

#ifdef ALLOW_DEMORALIZE
	RELEASE_CRASH(("If ALLOW_DEMORALIZE is ever defined, this code must be redone to do proper SLEEPY updates. (srj)"));
	// update the demoralized frames if present
	if( m_demoralizedFramesLeft > 0 )
	{
		setDemoralized( m_demoralizedFramesLeft - 1 );
	}
#endif

#ifdef ALLOW_SURRENDER
	RELEASE_CRASH(("If ALLOW_SURRENDER is ever defined, this code must be redone to do proper SLEEPY updates. (srj)"));
	doSurrenderUpdateStuff();
#endif

	m_isInUpdate = FALSE;

	UpdateSleepTime result;
	if (m_completedWaypoint != NULL)
	{
		// sleep NONE here so that it will get reset next frame.
		// this happen infrequently, so it shouldn't be an issue.
		result = UPDATE_SLEEP_NONE;
	}
	else
	{
#ifdef SLEEPY_AI
		if (olympia)
			result = UPDATE_SLEEP_NONE;	// her deck, her patrol and her guns are looked after every frame
		else if (kwaiColumn)
			result = UPDATE_SLEEP_NONE;	// carried in Kwai's column, a step a frame
		else
			result = isDeadForGood() ? UPDATE_SLEEP_FOREVER : subMachineSleep;		// (G174)
#else
		result = UPDATE_SLEEP_NONE;
#endif
	}
	if (probeState >= 0)
		AIUpdate_noteSleepProbe( probeState, getObject()->getTemplate(), result == UPDATE_SLEEP_NONE, probeMachine, probeTurret,
			probeLocoWhy, probeLocoNone, m_completedWaypoint != NULL, probeDead, olympia || kwaiColumn );
	return result;
} 



//-------------------------------------------------------------------------------------------------
/**
 * Append waypoint to queue for later movement
 */
Bool AIUpdateInterface::queueWaypoint( const Coord3D *pos )
{
	if (m_waypointCount < MAX_WAYPOINTS)
	{
		m_waypointQueue[ m_waypointCount++ ] = *pos;
		return TRUE;
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
/**
 * Start moving along the waypoint path in the queue
 */
void AIUpdateInterface::executeWaypointQueue( void )
{
	// the dead don't listen very well
	if (isAiInDeadState())
		return;

//	m_actionStack->clear();

	if (m_waypointCount > 0)
	{
		m_waypointIndex = 0;
		m_executingWaypointQueue = TRUE;
	}
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::clearWaypointQueue( void )
{
	m_waypointCount = 0;
	m_executingWaypointQueue = FALSE;
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::markAsDead()
{
	m_isAiDead = TRUE;
	getObject()->setEffectivelyDead(TRUE);
	wakeUpNow();	// wake us up immediately so that our anim plays promptly!
}

//-------------------------------------------------------------------------------------------------
/* Returns TRUE if this ai has a higher path priority than the other one.
The way to have a higher priority is:
1. If the paths were assigned when both units were in the same ai group, we use the path priority assigned.
2. If not, the unit that is in front has the higher priority.
3. If exactly tied (usually beacause both units got unfortunately snapped to the same location), ObjectID is used
to break the tie. 
*/
Bool AIUpdateInterface::hasHigherPathPriority(AIUpdateInterface *otherAI) const
{
	Object *other = otherAI->getObject();

	// Dozers have highest priority.
	if (getObject()->isKindOf(KINDOF_DOZER) && !other->isKindOf(KINDOF_DOZER)) {
		return TRUE;
	}
	if (!getObject()->isKindOf(KINDOF_DOZER) && other->isKindOf(KINDOF_DOZER)) {
		return FALSE;
	}

	// Vehicles always have higher priority than infantry.
	if (getObject()->isKindOf(KINDOF_VEHICLE) && other->isKindOf(KINDOF_INFANTRY)) {
		return TRUE;
	}
	if (getObject()->isKindOf(KINDOF_INFANTRY) && other->isKindOf(KINDOF_VEHICLE)) {
		return FALSE;
	}

	// The paths aren't of the same group, so see which unit is in front.
	Coord3D ourDir = *getObject()->getUnitDirectionVector2D();
	Coord3D otherDir = *other->getUnitDirectionVector2D();
	if (ourDir.x*otherDir.x + ourDir.y*otherDir.y <= 0) {
		return getObject()->getID() < other->getID();
	}
	Coord2D	combinedDir; 
	combinedDir.x = ourDir.x + otherDir.x;
	combinedDir.y = ourDir.y + otherDir.y;
	Coord2D vectorToOther;
	vectorToOther.x = other->getPosition()->x - getObject()->getPosition()->x;
	vectorToOther.y = other->getPosition()->y - getObject()->getPosition()->y;
	// Dot product is our directions projected onto each other.
	Real dotProduct = combinedDir.x*vectorToOther.x	+ combinedDir.y*vectorToOther.y;
	if (dotProduct>0) return FALSE;  // other is ahead of us along our directional vector.
	if (dotProduct<0) return TRUE; // We are ahead of other.
	// Exactly equal.  Use object id's to break the tie.  
	return getObject()->getID() < other->getID();
}

//-------------------------------------------------------------------------------------------------
/* Returns max speed we can have and not run into unit that is blocking us.
*/
Real AIUpdateInterface::calculateMaxBlockedSpeed(Object *other) const
{
	Coord3D ourDir = *getObject()->getUnitDirectionVector2D();
	Coord3D otherDir = *other->getUnitDirectionVector2D();
	// Dot product is our directions projected onto each other.
	Coord2D vectorToOther;
	vectorToOther.x = other->getPosition()->x - getObject()->getPosition()->x;
	vectorToOther.y = other->getPosition()->y - getObject()->getPosition()->y;
	vectorToOther.normalize();
	Real dotProduct = vectorToOther.x*otherDir.x	+ vectorToOther.y*otherDir.y;
	if (dotProduct<0) return 0; // They are running into us.

	Real speedFactor = dotProduct;
	PhysicsBehavior *otherPhysics = other->getPhysics();
	if (!otherPhysics) {
		return m_curMaxBlockedSpeed;
	}	
	Coord3D otherVel = *otherPhysics->getVelocity();
	otherVel.z = 0;
	// Calculate how fast other is moving away from us...
	Real awaySpeed = otherVel.length() * speedFactor;				 

	// Now calculate the amount we are moving relative to towards them...
	dotProduct = vectorToOther.x*ourDir.x	+ vectorToOther.y*ourDir.y;
	if (dotProduct<=0) {
		// Unexpected - we are moving away.  Shouldn't be blocked...
		return m_curMaxBlockedSpeed;
	}
	Real maxSpeed = awaySpeed / dotProduct;
	if (other->getFormationID()!=NO_FORMATION_ID && getObject()->getFormationID()==other->getFormationID()) {
		maxSpeed *= 0.55f; // don't let formations crowd each other.
	}
	if (maxSpeed>m_curMaxBlockedSpeed) return m_curMaxBlockedSpeed;
	return maxSpeed;
}


//-------------------------------------------------------------------------------------------------
static const Real HEAD_ON_DOT = -0.5f;					///< facing more than 120 degrees apart is driving at each other
static const Int  HEAD_ON_PASS_FRAMES = ConvertRetailFrames(8);			///< held up head-on this long: pass through
static const Real BUMP_RECOVERY = ConvertRetailPerFrameFactor(1.05f);	///< the bump speed limit grows by this every frame

Bool AIUpdateInterface::blockedBy(Object *other)
/* Returns TRUE if we are blocked from moving by the other object.*/
{
	Coord3D goalPos = *getStateMachine()->getGoalPosition();
	Object *obj = getObject();
	Coord3D pos = *obj->getPosition();
	ICoord2D goalCell = *getPathfindGoalCell();

	// If we are near our final goal, don't get stuck.
	if (goalCell.x>0 && goalCell.y>0) {
		Real dx = fabs(goalPos.x-pos.x);
		Real dy = fabs(goalPos.y-pos.y);
		if (dx<PATHFIND_CELL_SIZE_F && dy<PATHFIND_CELL_SIZE_F) {
			return FALSE; // If we're approaching our goal, ignore obstacles.
		}
	}

	Bool canCrush = obj->canCrushOrSquish(other, TEST_CRUSH_OR_SQUISH);
	if (canCrush) return FALSE; // just run over them.

	AIUpdateInterface* aiOther = other->getAI();

	if (!aiOther) return FALSE; // Ignore it.
	if (!aiOther->isDoingGroundMovement()) {
		return FALSE; // Can't be blocked if the other is airborne.
	}

	if (getCurLocomotor() && getCurLocomotor()->isMovingBackwards()) {
		return false; // don't collide.
	}
	Bool otherMoving = ( aiOther->m_locomotorGoalType != NONE );
	Coord3D otherPos = *other->getPosition();
	Real dx = pos.x-otherPos.x;
	Real dy = pos.y-otherPos.y;
	Real curDSqr = dx*dx+dy*dy;

	/* A foot soldier marching our way is not in our way. A vehicle blocked by an ally on foot tells him
		 to step aside, and a soldier who steps aside loses his own route and stands for a second before
		 the repath guard lets him ask for another: in a 30-unit mixed squad every one of the 28 stops of
		 that kind was a Ranger shoved by a Crusader going the same way. The vehicle drives through him
		 instead, the way infantry already walks through infantry. One standing still, or crossing, is
		 still asked to move. */
	if (!obj->isKindOf(KINDOF_INFANTRY) && other->isKindOf(KINDOF_INFANTRY) && otherMoving) {
		const Coord3D *ourDir = obj->getUnitDirectionVector2D();
		const Coord3D *theirDir = other->getUnitDirectionVector2D();
		if (ourDir->x*theirDir->x + ourDir->y*theirDir->y > 0.5f)
			return FALSE;
	}

	if (obj->isKindOf(KINDOF_INFANTRY) && other->isKindOf(KINDOF_INFANTRY)) {
		// Infantry doesn't tend to impede other infantry...
#ifdef INFANTRY_MOVES_THROUGH_INFANTRY
		if (!otherMoving) {
			return FALSE;  // Infantry can run through other infantry.
		}
		return FALSE; 
#else
		// If we are crossing, just pass through.
		Coord3D ourDir = *obj->getUnitDirectionVector2D();
		Coord3D theirDir = *other->getUnitDirectionVector2D();
		// Dot product is our directions projected onto each other.
		Real dotProduct = ourDir.x*theirDir.x	+ ourDir.y*theirDir.y;
		if (dotProduct<=0.25) return FALSE;  // we are not moving in the same direction.
#endif
	}

	if (curDSqr < PATHFIND_CELL_SIZE_F*PATHFIND_CELL_SIZE_F*0.0001f) {
		// Somehow 2 units ended up on the same grid.
		// Lowest path priority wins.
		return (hasHigherPathPriority(aiOther));
	}

	// we've been blocked for a while.  If we're crossing, just move through.
	Coord3D ourDir = *obj->getUnitDirectionVector2D();
	Coord3D theirDir = *other->getUnitDirectionVector2D();
	// Dot product is our directions projected onto each other.
	Real dotProduct = ourDir.x*theirDir.x	+ ourDir.y*theirDir.y;
	if (getNumFramesBlocked()>LOGICFRAMES_PER_SECOND) {
		if (dotProduct<=0.0f) return FALSE;  // we are not moving in the same direction.
	}
	/* The rule above is EA's way out of a head-on meeting and it never fires: doLocomotor puts
		 m_blockedFrames back to 1 on every frame the locomotor reports itself unblocked, which a tank
		 that has finished turning to face its blocker does, so two groups driving into each other
		 stood nose to nose until the rescue ladder or a step aside broke them up. Traced on 20 BattleMasters meeting 20 Crusaders in the open, the front
		 pair sat at a speed of 0 for over 200 frames while everybody behind queued on them. This one
		 counts on its own clock and lets the pair through each other after a quarter of a second. */
	if (otherMoving && dotProduct <= HEAD_ON_DOT)
	{
		m_headOnSeen = TRUE;
		if (m_headOnFrames > HEAD_ON_PASS_FRAMES)
			return FALSE;
	}

	Real collisionAngle = ThePartitionManager->getRelativeAngle2D( obj, &otherPos );
	Real otherAngle = ThePartitionManager->getRelativeAngle2D( other, &pos );
	//DEBUG_LOG(("Collision angle %.2f, %.2f, %s, %x %s\n", collisionAngle*180/PI, otherAngle*180/PI, obj->getTemplate()->getName().str(), obj, other->getTemplate()->getName().str()));
	Real angleLimit = PI/4; // 45 degrees.
	if (collisionAngle>PI/2 || collisionAngle<-PI/2) {
		return FALSE; // we're moving away.
	}
	if (!otherMoving) angleLimit *= 0.75f;
	if (collisionAngle>angleLimit || collisionAngle<-angleLimit) {
		if (dotProduct<=0.0f) return FALSE;  // we are not moving in the same direction.
		if (otherMoving && (otherAngle>angleLimit || otherAngle<-angleLimit) ) {
			// See if we're running into each other.
			Coord3D ourDir = *obj->getUnitDirectionVector2D();
			Coord3D theirDir = *other->getUnitDirectionVector2D();
			dx += ourDir.x - theirDir.x;
			dy += ourDir.y - theirDir.y;
			if (curDSqr>dx*dx+dy*dy) {
				if (hasHigherPathPriority(aiOther)) {
					// Lowest path priority wins.
					return FALSE;
				}
			}	else {
				//DEBUG_LOG(("Moving Away From EachOther\n"));
				return FALSE;  // moving away, so no need for corrective action.
			}
		} else {
			return FALSE;	 // Off angle, and they're not moving, so we aren't moving into each other.
		}
	}


	if (!aiOther->isAiInDeadState())	
	{
		return TRUE;
	}

	return FALSE;
}

//-------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::needToRotate(void)
/* Returns TRUE if we need to rotate to point in our path's direcion.*/
{
	if (isWaitingForPath()) 
		return TRUE; // new path will probably require rotation.

	if (this->getCurLocomotor() && this->getCurLocomotor()->getWanderWidthFactor()>0.0f) 
		return FALSE; // wanderers don't need to rotate.

	Real deltaAngle = 0;
	if (getPath())
	{
		ClosestPointOnPathInfo info;
		CRCDEBUG_LOG(("AIUpdateInterface::needToRotate() - calling computePointOnPath() for object %d\n", getObject()->getID()));
		getPath()->computePointOnPath(getObject(), m_locomotorSet, *getObject()->getPosition(), info);
		deltaAngle = ThePartitionManager->getRelativeAngle2D( getObject(), &info.posOnPath );
	}	

	if (fabs(deltaAngle)>PI/30) 
	{
		return TRUE;
	}

	return FALSE;
}


//-------------------------------------------------------------------------------------------------
// the crowd model: the constants the steering stack is made of, all in world units (a pathfind cell is 10).
//-------------------------------------------------------------------------------------------------
static const Real CROWD_AIR					= 4.0f;		///< air a body wants round it, on top of both radii
static const Real CROWD_SEP_STEP		= 1.5f;		///< most one retail frame of separation may move a lane
static const Real CROWD_PASS_CLEAR	= 6.0f;		///< room a passing lane leaves beside the blocker
static const Real CROWD_PASS_TIGHT	= 1.5f;		///< and the room it settles for rather than queue
static const Int  CROWD_PASS_RETRY	= ConvertRetailFrames(10);			///< queued this long: ask to pass again, hold or no hold
static const Real CROWD_TAPER_DIST	= PATHFIND_CELL_SIZE_F * 8.0f;	///< the band closes over the last of the route
static const Real CROWD_PLAN_END_SLACK	= PATHFIND_CELL_SIZE_F * 3.0f;	///< how far the move state may move a planned route's end and it still be the same order
static const Int  CROWD_BRAKE_FRAMES	= ConvertRetailFrames(8);		///< frames of closing time a brake is allowed to read
static const Int  CROWD_FAN_FRAMES	= ConvertRetailFrames(12);			///< held up this long before spreading out
static const Real CROWD_FAN_RATE		= ConvertRetailPerFrameRate(0.8f);		///< and then sideways at this much a frame
static const Real CROWD_LANE_RATE_MIN	= ConvertRetailPerFrameRate(0.4f);	///< the slowest a lane change is taken, per frame
// the filters below are lerp fractions per frame, written for 30 Hz
static const Real CROWD_SEP_FILTER	= 1.0f - ConvertRetailPerFrameFactor(1.0f - 0.13f);	///< how much of a frame's sideways push is believed (~4/sec)
static const Real CROWD_RELEASE_FILTER	= 1.0f - ConvertRetailPerFrameFactor(1.0f - 0.15f);	///< how fast the throttle comes back once a brake lifts (~half a second to full)
static const Real CROWD_AIM_CRUISE	= 1.0f - ConvertRetailPerFrameFactor(1.0f - 0.23f);	///< how fast the aim follows the route while driving (~7/sec)
static const Real CROWD_AIM_URGENT	= 1.0f - ConvertRetailPerFrameFactor(1.0f - 0.67f);	///< and while manoeuvring (~20/sec), where lag is worse than twitch
static const Real CROWD_AIM_DEAD		= 0.035f;	///< two degrees: hold the wheel still rather than chase the noise
//-------------------------------------------------------------------------------------------------
/* Being stuck.  These are not crowd constants: every unit trying to drive somewhere is measured
	 against them, whether or not the crowd model steers it.  The rungs of the ladder are spaced by continued lack of
	 progress rather than by wall clock, so a unit that starts moving again drops off it at once. */
//-------------------------------------------------------------------------------------------------
static const Real STUCK_TURN_EPSILON	= ConvertRetailPerFrameRate(0.004f);	///< a quarter of a degree a retail frame: below this the hull is not turning
static const Int  STUCK_PRESS_FRAMES	= ConvertRetailFrames(10);		///< a third of a second of getting nowhere: stop being polite
static const Int  STUCK_REPATH_FRAMES	= ConvertRetailFrames(45);		///< a second and a half: the ladder's first rung, and the gap between rungs
static const Int  STUCK_BACKOUT_FRAMES	= ConvertRetailFrames(66);	///< how long a backing-out manoeuvre is given before the route is tried again
static const Real WALL_AHEAD = 30.0f;														///< (G310) a wall this close ahead, and it looks for another way
static const Int  STUCK_COOL_FRAMES	= ConvertRetailFrames(90);			///< no second drastic thing inside this, or a wedged pair rock forever
static const Int  STUCK_CYCLE_FRAMES	= ConvertRetailFrames(150);	///< five seconds past the last rung: run the whole ladder again
static const Int  STUCK_DITHER_FRAMES	= ConvertRetailFrames(90);		///< three seconds is long enough to tell a shuffle from a corner
static const Real STUCK_BRIDGE_NEAR	= PATHFIND_CELL_SIZE_F * 20.0f;	///< a unit shaking this close to a deck on its route is at the ramp
static const Real STUCK_DITHER_RATIO	= 0.3f;	///< gained less than this much of the ground it covered
static const Int  CROWD_MERGE_FRAMES	= ConvertRetailFrames(45);		///< a second and a half: how far ahead a merge is worth noticing
static const Int  CROWD_TTC_FRAMES	= ConvertRetailFrames(21);			///< closing this fast on somebody counts as being in our way, wherever it sits
static const Int  CROWD_REPATH_QUEUE	= ConvertRetailFrames(24);		///< queued behind traffic this long: stop steering round it and ask for a new route

/* (2026-12-11, G25: infantry steps aside for vehicles) A soldier in the lane of an
	 enemy vehicle that can run him over, close ahead of its nose, steps aside off its route and then goes back to
	 what he was doing: the order he had stands, so an attack-move goes on to its target and a capture goes on to
	 its building.  Close is about 20 m, at most 30: the Crusader's body is 30 long, about 7 m, so 20 m is about 85.
	 Sooner would break up the march and make soldiers too hard to run over.  At most twice for the same vehicle;
	 a driver who keeps after him gets him on the third try. */
static const Real SIDESTEP_RANGE			= 85.0f;		///< how far ahead of the vehicle's nose a soldier is warned
static const Real SIDESTEP_LANE_MARGIN	= 3.0f;			///< past the vehicle's half width and his own radius, he is in its lane
static const Int  SIDESTEP_SCAN_FRAMES	= ConvertRetailFrames(4);		///< a driving vehicle looks ahead this often
static const Int  SIDESTEP_TIME_FRAMES	= ConvertRetailFrames(75);	///< and warns no one further off than this at its speed
static const Int  SIDESTEP_MOST			= 2;				///< side steps from the same vehicle before he gives up
static const Int  SIDESTEP_MEMORY_FRAMES	= ConvertRetailFrames(450);	///< fifteen seconds on, the same vehicle counts afresh
static const Real SIDESTEP_MIN_SPEED		= ConvertRetailPerFrameRate(0.4f);	///< creeping slower than this, it is coming at nobody
static const Int  SIDESTEP_LEAD_FRAMES	= ConvertRetailFrames(10);	///< a soldier stepping out on the march aims this far ahead of himself
static const Int  SIDESTEP_SHORTEST		= ConvertRetailFrames(8);		///< and steps out at least this long
static const Int  SIDESTEP_LONGEST		= ConvertRetailFrames(45);	///< and at most this long, a second and a half

//-------------------------------------------------------------------------------------------------
/* Returns TRUE if the physics collide should apply the force.  Normally not.
Also determines whether objects are blocked, and if so, if they are stuck.  jba.*/
Bool AIUpdateInterface::processCollision(PhysicsBehavior *physics, Object *other)
{

#ifdef DO_UNIT_TIMINGS
	return false;
#endif

	if (m_ignoreCollisionsUntil > TheGameLogic->getFrame()) 
		return FALSE;

	if (m_canPathThroughUnits) 
		return FALSE;

	AIUpdateInterface* aiOther = other->getAI();
	if (aiOther == NULL) 
		return FALSE;

	Bool selfMoving = isMoving();
	Bool otherMoving = ( aiOther && aiOther->isMoving() );
	if (!isDoingGroundMovement()) return FALSE;
	if (!aiOther->isDoingGroundMovement()) return FALSE;
	if (selfMoving) 
	{
		/* A soldier walks round a vehicle rather than waiting at its side. The blocked-speed rule stops
			 him dead in front of any tank facing his way or standing still, and a tank queueing in a
			 street is both: on Alpine Assault a Ranger stood 135 frames against the flank of a Crusader
			 that was itself queued behind another. Here he only notes which way is out, and doLocomotor
			 takes the part of his step that points into the hull away and adds a half step out from it.
			 Asking blockedBy first made it flicker: turned along the hull, the hull is off his nose and no
			 longer blocks him, so he turned back, and stood turning on the spot. */
		if (getObject()->isKindOf(KINDOF_INFANTRY) && other->isKindOf(KINDOF_VEHICLE)
			&& getStateMachine()->getCurrentStateID() != AI_PANIC)
		{
			Real ax = getObject()->getPosition()->x - other->getPosition()->x;
			Real ay = getObject()->getPosition()->y - other->getPosition()->y;
			const Real len = sqrtf(ax*ax + ay*ay);
			if (len > 0.01f)
			{
				m_sideStep.x += ax / len;
				m_sideStep.y += ay / len;
				m_sideStepSeen = TRUE;
				return FALSE;
			}
		}
		Bool blocked = blockedBy(other);
		if (blocked) 
		{
			if (getObject()->isKindOf(KINDOF_INFANTRY)) 
			{
				// Panic bounces around.
				if (getStateMachine()->getCurrentStateID() == AI_PANIC) 
				{
					return TRUE; // just bounce off of other humans.
				}
			}
			m_isBlocked = TRUE; // we are blocked.
 			if (otherMoving && aiOther->isWaitingForPath()) 
			{
				return FALSE; // let them get their path;
			}

			Real maxSpeed = calculateMaxBlockedSpeed(other);
			/* A vehicle held up by a soldier on the march creeps at a third of its speed rather than stopping
				 or telling him to step aside. He is already walking round the hull (the top of this function),
				 and a soldier told to step aside lost his route and stood a second before the repath guard let
				 him ask for another: 13 of the 28 Ranger stops in infconvoy.txt. One who has stopped getting
				 anywhere is wedged, and is still told. */
			const Bool marchingSoldier = getObject()->isKindOf(KINDOF_VEHICLE) && other->isKindOf(KINDOF_INFANTRY)
				&& otherMoving && aiOther->m_noProgress < STUCK_PRESS_FRAMES;
			if (marchingSoldier && getCurLocomotor())
			{
				const Real crawl = getCurLocomotor()->getMaxSpeedForCondition(getObject()->getBodyModule()->getDamageState()) * 0.33f;
				if (maxSpeed < crawl)
					maxSpeed = crawl;
			}
			// -tracemove <id>: who is in the way, which way he faces against us, and where he sits off our nose,
			// so a jam can be walked back to the pair at its front one unit at a time
			if (TheGlobalData->m_traceMoveID > 0 && getObject()->getID() == (ObjectID)TheGlobalData->m_traceMoveID)
			{
				const Coord3D *od = other->getUnitDirectionVector2D();
				const Coord3D *md = getObject()->getUnitDirectionVector2D();
				DEBUG_LOG(("MOVEBLOCK %d by %d %s at %.0f,%.0f facing %.2f moving %d waiting %d allowed %.3f bearing %.1f\n", TheGameLogic->getFrame(),
					other->getID(), other->getTemplate()->getName().str(), other->getPosition()->x, other->getPosition()->y,
					md->x * od->x + md->y * od->y, otherMoving, aiOther->isWaitingForPath(), maxSpeed,
					ThePartitionManager->getRelativeAngle2D( getObject(), other->getPosition() ) * 180.0f / PI));
			}
			if (maxSpeed < m_curMaxBlockedSpeed)
			{
				m_curMaxBlockedSpeed = maxSpeed;
			}

			// whether the route is wide enough to go round is decided every frame in crowdSteer, off the
			// band and the whole neighbourhood rather than off this one collision

			if (!aiOther->isMovingAwayFrom(getObject())) {

				if (other->isKindOf(KINDOF_INFANTRY) && !getObject()->isKindOf(KINDOF_INFANTRY)) 
				{
					//Kris: Patch 1.01 -- November 5, 2003
					//Prevent busy units from being told to move out of the way!
					if( other->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) || other->getAI() && other->getAI()->isBusy() )
					{
						return FALSE;
					}
					if (marchingSoldier)
						return FALSE;	// he is walking round us
					aiOther->aiMoveAwayFromUnit(getObject(), CMD_FROM_AI);
					return FALSE;
				}
#define dont_MOVE_AROUND // It just causes more problems than it fixes. jba.
#ifdef MOVE_AROUND 
				if (m_curLocomotor!=NULL && (other->isKindOf(KINDOF_INFANTRY)==getObject()->isKindOf(KINDOF_INFANTRY))) {
					Real myMaxSpeed = m_curLocomotor->getMaxSpeedForCondition(getObject()->getBodyModule()->getDamageState());
					Locomotor *hisLoco = aiOther->getCurLocomotor();
					if (hisLoco) {
						Real hisMaxSpeed = hisLoco->getMaxSpeedForCondition(other->getBodyModule()->getDamageState());
						if (hisMaxSpeed > 0.05 && hisMaxSpeed < 0.6f*myMaxSpeed)	{
							aiOther->aiMoveAwayFromUnit(getObject(), CMD_FROM_AI);
							return FALSE;
						}
					}
				}
#endif
			}

			//DEBUG_LOG(("Blocked %s, %x, %s\n", getObject()->getTemplate()->getName().str(), getObject(), other->getTemplate()->getName().str()));
			if (m_blockedFrames==0) m_blockedFrames = 1;
			if (!needToRotate()) 
			{
				// If we are already pointing in the right direction, we may be stuck.
				if (!otherMoving)
				{
					// (asking the idle allied blocker to step aside was tried here and reverted:
					// at a group's destination every arriving unit shoved the parked ones, which
					// shoved others - the group milled about and repathed without end)
					//
					/* The crowd model asks again, under the three conditions that revert was missing.  We have
						 to have been held up for a while, so an arrival that clears on its own is left
						 alone; we have to still have somewhere to be, which is what stops the whole thing
						 at a destination where nobody does; and the parked unit has to be the smaller of
						 the two, so a mob of infantry cannot pass a tank around by taking turns to shove
						 it. */
					if (m_crowdQueued > CROWD_FAN_FRAMES * 2
								&& Crowd_remaining(getObject()) > PATHFIND_CELL_SIZE_F * 3.0f
								&& !crowdOutranksMe(other)
								&& !aiOther->isMovingAwayFrom(getObject())
								&& !aiOther->isBusy()
								&& !other->testStatus(OBJECT_STATUS_IS_USING_ABILITY))
					{
						aiOther->aiMoveAwayFromUnit(getObject(), CMD_FROM_AI);
						m_crowdQueued = 0;			// he has been asked; give him time to answer
						return FALSE;
					}
					// Intense logging jba
					// DEBUG_LOG(("Blocked&Stuck !otherMoving\n"));
					m_isBlockedAndStuck = TRUE;
					return FALSE;
				}

				// See if other is blocked by us.
				if (aiOther->blockedBy(getObject())) 
				{
					if (!aiOther->needToRotate()) 
					{
						// Deadlocked: settled by size and by who is nearer the end of his route, which is
						// the same order the steering used all the way here
						if (crowdOutranksMe(other))
						{
							// get out of his way.
							aiMoveAwayFromUnit(aiOther->getObject(), CMD_FROM_AI);
							//m_isBlockedAndStuck = TRUE;
							// Intense logging jba.
							// DEBUG_LOG(("Blocked&Stuck other is blockedByUs, has higher priority\n"));
						}
					}
				}	
				else 
				{
					// Just wait.
				}
			}	
			else
			{
				// We are rotating, so don't accumulate blocked frames.
				m_blockedFrames = 1;
			}
		}
	}	
	else 
	{
		if (isAiInDeadState()) 
		{
			// Dead infantry get pushed around by crushers.
			if (getObject()->isKindOf(KINDOF_INFANTRY) && other->canCrushOrSquish(getObject(), TEST_SQUISH_ONLY)) 
			{
				return TRUE;
			}
		}

		Coord3D otherPos = *other->getPosition();
		Real dx = getObject()->getPosition()->x - otherPos.x;
		Real dy = getObject()->getPosition()->y - otherPos.y;
		Real curDSqr = dx*dx+dy*dy;
		// (a footprint-scaled threshold was tried here and reverted: tanks parked closer than
		// it by the group's own formation kept being pulled apart and never came to rest)
		if (!otherMoving && curDSqr < PATHFIND_CELL_SIZE_F*PATHFIND_CELL_SIZE_F*0.25f)
		{
			if (this->getCurrentStateID() == AI_BUSY) {
				return false;
			}
			if (getObject()->testStatus(OBJECT_STATUS_IS_USING_ABILITY)) {
				return false;  // we are doing a special ability.  Shouldn't move at this time.  jba.
			}
			// jba intense debug
			//DEBUG_LOG(("*****Units ended up on top of each other.  Shouldn't happen.\n"));
			if (isIdle()) {
				Coord3D safePosition = *getObject()->getPosition();
				
				TheAI->pathfinder()->adjustToPossibleDestination(getObject(), getLocomotorSet(), &safePosition);
				if (mayUnstackTo( &safePosition ))		// (G108, rules generation 19)
					aiMoveToPosition( &safePosition, CMD_FROM_AI ); 
			}
			if (aiOther->isIdle()) {
				TheAI->pathfinder()->adjustToPossibleDestination(other, aiOther->getLocomotorSet(), 
					&otherPos);
				if (aiOther->mayUnstackTo( &otherPos ))		// (G108, rules generation 19)
					aiOther->aiMoveToPosition( &otherPos, CMD_FROM_AI);
			}
		}
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
/**
 * See if we can do a quick path without pathfinding.
 */
Bool AIUpdateInterface::canComputeQuickPath( void )
{
	/* Basically, if a unit is moving through the air, we can quick path.  jba. */
	Bool landBound = FALSE;
	// Note - if a truck happens to pop into the air and gets a move to command, it still
	// needs to pathfind.  So only skip pathfinding for airborne things that can fly... jba.
	if (!(m_locomotorSet.getValidSurfaces() & LOCOMOTORSURFACE_AIR))
  {
		landBound = TRUE;
	}

	Bool unitIsFlyingThroughTheAir = FALSE;
	if (landBound) {
		unitIsFlyingThroughTheAir = FALSE; // Land bound units never fly.
	}	else {
		if (!isDoingGroundMovement()) {
			// If it can fly, and it isn't moving on the ground, we're flying.
			unitIsFlyingThroughTheAir = TRUE;
		}
	}
	return unitIsFlyingThroughTheAir;
}

//-------------------------------------------------------------------------------------------------
/**
 * Create a quick path.  (Just places the start & end point as the path). jba.
 */
Bool AIUpdateInterface::computeQuickPath( const Coord3D *destination )
{
	// for now, quick path objects don't pathfind, generally airborne units
	// build a trivial one-node path containing destination

	
	// First, see if our path already goes to the destination.
	if (m_path) {
		PathNode *closeNode = NULL;
		closeNode = m_path->getLastNode();
		if (closeNode && closeNode->getNextOptimized()==NULL) {
			Real dxSqr = destination->x - closeNode->getPosition()->x;
			dxSqr *= dxSqr;
			Real dySqr = destination->y - closeNode->getPosition()->y;
			dySqr *= dySqr;
			Real dzSqr = destination->z - closeNode->getPosition()->z;
			dzSqr *= dzSqr;
			if (dxSqr+dySqr+dzSqr<0.25f) {
				return TRUE;
			}
		}
	}
	// destroy previous path
	destroyPath();
	if (getObject()->isKindOf(KINDOF_AIRCRAFT) && !getObject()->isKindOf(KINDOF_PROJECTILE)) {	
		m_path = TheAI->pathfinder()->getAircraftPath(getObject(), destination);
	} else {
		m_path = newInstance(Path);
		m_path->prependNode( destination, LAYER_GROUND );
		Coord3D pos = *getObject()->getPosition();
		pos.z = destination->z;
		m_path->prependNode( &pos, getObject()->getLayer() );
		m_path->getFirstNode()->setNextOptimized(m_path->getFirstNode()->getNext());

		if (TheGlobalData->m_debugAI==AI_DEBUG_PATHS) 
		{
			TheAI->pathfinder()->setDebugPath(m_path);
		}
	}


	// timestamp when the path was created
	m_pathTimestamp = TheGameLogic->getFrame();

	m_blockedFrames = 0;
	m_isBlockedAndStuck = FALSE;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/**
 * Invoke the pathfinder to compute a path to the desired location.
 */
//-------------------------------------------------------------------------------------------------
/** (G81, 2026-12-18) The parallel engine runs a turn's search on another core before the turn,
	* so it has to know what doPathfind is going to ask: doPathfind's and computePath's choices, read and
	* not acted on.  Only the two searches the parallel engine runs ahead are predicted - a find (and the
	* closest that follows it when it finds nothing), and a closest (an approach path, or a destination
	* nobody can stand on).  A safe path, an attack path, a patch, a planned crowd lane and a quick path
	* say NONE and are answered as ever.  A wrong guess only wastes the search: the turn's own call is
	* matched against it, and anything else it asks is answered the classic way. */
Bool AIUpdateInterface::friend_predictPathSearch( PathfindPrediction &p )
{
	p.first = PathfindPrediction::NONE;
	p.closestAfterFind = FALSE;
	p.blocked = FALSE;
	p.costMultiplier = 0.0f;
	p.takeCurrentIgnore = FALSE;
	p.ignoreObstacleID = INVALID_ID;
	p.ignoreUnderConstruction = FALSE;
	p.ignoreUnderConstructionFor = NULL;
	p.victim = NULL;
	p.weapon = NULL;
	p.takeCurrentSites = FALSE;
	p.tunneling = FALSE;
	p.why = PathfindPrediction::WHY_SEARCHED;
	p.fallbackPossible = FALSE;					// (G105b)
	p.requested = m_requestedDestination;
	p.finalGoal = m_isFinalGoal;
	p.fallbackIgnore = INVALID_ID;
	p.fallbackSites = FALSE;
	p.fallbackSitesFor = NULL;
	p.throughUnits = m_canPathThroughUnits;		// (G106)
	if (!m_waitingForPath || m_isSafePath) {
		p.why = m_waitingForPath ? PathfindPrediction::WHY_SAFE : PathfindPrediction::WHY_NOT_WAITING;
		return FALSE;
	}
	const Object *obj = getObject();
	p.from = *obj->getPosition();
	p.to = m_requestedDestination;
	if (m_isApproachPath && isDoingGroundMovement()) {
		// doPathfind: findClosestPath(..., m_isBlockedAndStuck, 0.2f, FALSE), the pathfinder's settings as they are
		p.first = PathfindPrediction::CLOSEST;
		p.blocked = m_isBlockedAndStuck;
		p.costMultiplier = 0.2f;
		p.takeCurrentIgnore = TRUE;
		return TRUE;
	}
	if (m_isAttackPath)
		return predictAttackSearch(p);			// (G105) rules generation 15; before it, an attack path is not searched ahead
	return predictComputePath(p);
}

/** (G81) computePath( &m_requestedDestination ), read and not acted on: a find, and the closest search that follows when it finds
	* nothing - or the closest at once, where nobody can stand on the destination. */
Bool AIUpdateInterface::predictComputePath( PathfindPrediction &p )
{
	const Object *obj = getObject();
	if (m_isBlockedAndStuck) {
		p.why = PathfindPrediction::WHY_PATCH;
		return FALSE;															// patchPath
	}
	if (canComputeQuickPath()) {
		p.why = PathfindPrediction::WHY_QUICK;
		return FALSE;
	}
	Region3D extent;
	TheTerrainLogic->getMaximumPathfindExtent(&extent);
	if (!extent.isInRegionNoZ(&m_requestedDestination) && !extent.isInRegionNoZ(obj->getPosition())) {
		p.why = PathfindPrediction::WHY_EXTENT;
		return FALSE;
	}
	if ((m_stateMachine->getCurrentStateID() == AI_FOLLOW_EXITPRODUCTION_PATH) && canPathThroughUnits()) {
		p.why = PathfindPrediction::WHY_EXIT_PATH;
		return FALSE;
	}
	if (!m_crowdPlanned.empty()) {
		p.why = PathfindPrediction::WHY_CROWD;
		return FALSE;															// the lane the group planned
	}
	p.ignoreObstacleID = getIgnoredObstacleID();
	p.ignoreUnderConstruction = getDozerAIInterface() != NULL;
	p.ignoreUnderConstructionFor = p.ignoreUnderConstruction ? obj->getControllingPlayer() : NULL;
	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(&m_requestedDestination);
	/* (G390, rules generation 55) computePath asks this with the obstacle the unit ignores ignored: a soldier sent to take a building walks
		 to the building's own place.  Asked without, that place was somewhere nobody can stand: the helpers looked for the closest way,
		 the turn asked for the way itself, and the logic thread went over 10,000 to 40,000 cells for it, two or three ways in one tick. */
	const Bool asComputePathAsks = TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G387;
	if (asComputePathAsks
			? TheAI->pathfinder()->validMovementPositionIgnoring( p.ignoreObstacleID, p.ignoreUnderConstruction, p.ignoreUnderConstructionFor,
					obj->getCrusherLevel()>0, destinationLayer, m_locomotorSet, &m_requestedDestination )
			: TheAI->pathfinder()->validMovementPosition( obj->getCrusherLevel()>0, destinationLayer, m_locomotorSet, &m_requestedDestination )) {
		p.first = PathfindPrediction::FIND;
		p.closestAfterFind = TRUE;								// computePath destroys the old path first, so nothing found means a closest
	} else {
		p.first = PathfindPrediction::CLOSEST;			// nobody can stand there: straight to the closest
	}
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (G105, 2026-12-20) An attack path's turn, read the way computeAttackPath reads it, up to the one
	* search it would run on the ground: findAttackPath from where the unit stands to the victim's spot.  Every
	* turn that ends before that search - too soon after the last path while stuck, no weapon, in range already
	* with a clear view, a contact weapon, a bridge, a flyer - says NONE and is answered as ever.  From rules
	* generation 15 only (Pathfinder::attackPathsAhead): before it, an attack path is not searched ahead. */
Bool AIUpdateInterface::predictAttackSearch( PathfindPrediction &p )
{
	p.why = PathfindPrediction::WHY_ATTACK;
	if (!TheAI->pathfinder()->attackPathsAhead())
		return FALSE;
	p.why = PathfindPrediction::WHY_ATTACK_NO_SEARCH;
	const Object *source = getObject();
	// doPathfind: the victim it names, and computeAttackPath( pathfinder, victim, &m_requestedDestination )
	const Object *victim = NULL;
	if (m_requestedVictimID != INVALID_ID)
		victim = TheGameLogic->findObjectByID(m_requestedVictimID);
	const Coord3D *victimPos = &m_requestedDestination;
	if (m_pathTimestamp >= TheGameLogic->getFrame()-(ConvertRetailFrames(2)+1))
	{
		if (m_path && m_isBlockedAndStuck)
			return FALSE;												// unsticks instead of searching
	}
	Bool landBound = FALSE;
	if (!(m_locomotorSet.getValidSurfaces() & LOCOMOTORSURFACE_AIR))
		landBound = TRUE;
	PathfindLayerEnum victimLayer = LAYER_GROUND;
	if (victim)
		victimLayer = victim->getLayer();
	const Weapon *weapon = source->getCurrentWeapon();
	if (!weapon)
		return FALSE;
	if (victim != NULL)
	{
		if (weapon->isWithinAttackRange(source, victim))
		{
			Bool viewBlocked = FALSE;
			if (isDoingGroundMovement() && !victim->isSignificantlyAboveTerrain())
				viewBlocked = TheAI->pathfinder()->isAttackViewBlockedByObstacle(source, *source->getPosition(), victim, *victim->getPosition());
			if (!viewBlocked)
				return FALSE;										// in range: no path
		}
	}
	else
	{
		if (weapon->isWithinAttackRange(source, victimPos))
		{
			Bool viewBlocked = FALSE;
			if (isDoingGroundMovement())
				viewBlocked = TheAI->pathfinder()->isAttackViewBlockedByObstacle(source, *source->getPosition(), NULL, *victimPos);
			if (!viewBlocked)
				return FALSE;
		}
	}
	if (weapon->isContactWeapon())
	{
		// computePath to the victim's spot.  (G390, rules generation 55) A move's search, and foreseen as one.
		if (TheGameLogic->getRulesGeneration() < RULES_GENERATION_G387)
			return FALSE;
		p.why = PathfindPrediction::WHY_SEARCHED;
		return predictComputePath(p);
	}
	if (victim != NULL && victim->isKindOf(KINDOF_BRIDGE))
		return FALSE;
	Coord3D localVictimPos = (victim != NULL) ? *victim->getPosition() : *victimPos;
	localVictimPos.z = TheTerrainLogic->getLayerHeight( localVictimPos.x, localVictimPos.y, victimLayer );
	if (source->isAboveTerrain() && !landBound)
		return FALSE;												// a flyer's straight line
	/* the search asks whether the victim is well above the ground; asked here first, on the logic thread, so the
		 answer is in the victim's height cache before the helpers read it (the same answer either way) */
	if (victim != NULL)
		(void)victim->isSignificantlyAboveTerrain();
	p.first = PathfindPrediction::ATTACK;
	p.why = PathfindPrediction::WHY_SEARCHED;
	p.to = localVictimPos;
	p.victim = victim;
	p.weapon = weapon;
	p.ignoreObstacleID = getIgnoredObstacleID();		// computeAttackPath: setIgnoreObstacleID( getIgnoredObstacleID() )
	p.takeCurrentSites = TRUE;
	/* (G105b, rules generation 16) and what the turn asks next if that search finds no spot: doPathfind's fallback,
		 computePath to the victim's spot (or the requested one) with the victim ignored.  computeAttackPath has left
		 m_isBlockedAndStuck FALSE and no path by then, so computePath runs no patch and follows a find that finds
		 nothing with a closest.  The ways computePath ends before any search that the unit's own state decides are
		 ruled out here; the map's (off the map, a straight line) are the worker's (Pathfinder::parallelSearchJob). */
	if (TheAI->pathfinder()->attackFallbackAhead() && m_crowdPlanned.empty() && !canComputeQuickPath() &&
			!((m_stateMachine->getCurrentStateID() == AI_FOLLOW_EXITPRODUCTION_PATH) && canPathThroughUnits()))
	{
		p.fallbackPossible = TRUE;
		p.fallbackIgnore = (victim != NULL) ? victim->getID() : getIgnoredObstacleID();
		p.fallbackSites = getDozerAIInterface() != NULL;
		p.fallbackSitesFor = p.fallbackSites ? source->getControllingPlayer() : NULL;
	}
	return TRUE;
}

Bool AIUpdateInterface::computePath( PathfindServicesInterface *pathServices, Coord3D *destination )
{

	if (!m_isBlockedAndStuck)	{
		destroyPath();
	}

	// the group's plan is for the path this order asks for and no other, whichever way it is answered
	CrowdRoute planned;
	planned.swap( m_crowdPlanned );

	if (canComputeQuickPath())
	{
		return computeQuickPath(destination);
	}
	m_retryPath = false;
	Region3D extent;
	TheTerrainLogic->getMaximumPathfindExtent(&extent);
	if (!extent.isInRegionNoZ(destination)) {
		// We're going off the map.
		Coord3D pos = *getObject()->getPosition();
		if (!extent.isInRegionNoZ(&pos))	{
			// We're starting off the map.  Since we're off the map, we can't pathfind so just build a path.
			return computeQuickPath(destination);
		}
	}

	// Special case of exit factory. jba.
	if ((m_stateMachine->getCurrentStateID() == AI_FOLLOW_EXITPRODUCTION_PATH) && canPathThroughUnits()) {
		Bool ok = computeQuickPath(destination);
		if (ok) {
			TheAI->pathfinder()->moveAlliesAwayFromDestination(getObject(), *destination);
			setCanPathThroughUnits(false);
			setGoalPositionClipped(destination, CMD_FROM_AI);
			return ok;
		}
	}

	Path *theNewPath = NULL;
#ifdef DEBUG_LOGGING
	const char *how = "-";		// (G121b) diagnostics: which way the path below came
	const Coord3D askedFirst = *destination;
#endif
	TheAI->pathfinder()->setIgnoreObstacleID( getIgnoredObstacleID() );
	// (G34c) a builder walks over its own player's sites only
	TheAI->pathfinder()->setIgnoreUnderConstruction( getDozerAIInterface() != NULL, getObject()->getControllingPlayer() );

	Coord3D originalDestination = *destination;
	// sanity check - if destination cell is invalid, don't bother pathing

	LocomotorSurfaceTypeMask surfaces = m_locomotorSet.getValidSurfaces();
	if (!m_isFinalGoal && TheAI->pathfinder()->isLinePassable( getObject(), surfaces,
			getObject()->getLayer(), *getObject()->getPosition(), originalDestination, false, true)) {
		// this way out skips the reset at the bottom, and a flag left on would answer for whoever
		// asks the pathfinder next
		TheAI->pathfinder()->setIgnoreUnderConstruction( FALSE );
		TheAI->pathfinder()->setIgnoreObstacleID( INVALID_ID );
		return computeQuickPath(destination);
	}

	if (!planned.empty() && !m_isBlockedAndStuck)
		theNewPath = crowdPlannedPath( planned, originalDestination );

	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(destination);
	if (theNewPath != NULL)
	{
		// the lane the group planned for us: see setPlannedCrowdRoute
#ifdef DEBUG_LOGGING
		how = "the group's planned lane";
#endif
	}
	else if (TheAI->pathfinder()->validMovementPosition( getObject()->getCrusherLevel()>0, destinationLayer, m_locomotorSet, destination ) == FALSE)
	{
		theNewPath = NULL;
#ifdef DEBUG_LOGGING
		how = "goal not a valid position, straight to the closest search";
#endif
	}
	else
	{
		// compute a ground-based path
		if (m_isBlockedAndStuck) {
			theNewPath = pathServices->patchPath( getObject(), m_locomotorSet, 
				getPath(), m_isBlockedAndStuck);
#ifdef DEBUG_LOGGING
			how = "patched (blocked and stuck)";
#endif
		}	else {
			theNewPath = pathServices->findPath( getObject(), m_locomotorSet, getObject()->getPosition(),
				destination);
#ifdef DEBUG_LOGGING
			{
				extern const char *Pathfinder_lastFindWhy( void );
				how = theNewPath ? "findPath" : Pathfinder_lastFindWhy();
			}
#endif
			if (theNewPath == NULL && TheAI->pathfinder()->isSearchSuspended( getObject()->getID() )) {
				// the queue's cells for this frame ran out inside the search: still waiting, still at
				// the head of the queue, and the search carries on from where it stopped next frame
				TheAI->pathfinder()->setIgnoreObstacleID( INVALID_ID );
				TheAI->pathfinder()->setIgnoreUnderConstruction( FALSE );
				m_waitingForPath = TRUE;
				return FALSE;
			}
		}
	}
	if (theNewPath==NULL && m_path==NULL) {
		Real pathCostFactor = 0.0f;	
		theNewPath = pathServices->findClosestPath( getObject(), m_locomotorSet, getObject()->getPosition(), 
			destination, m_isBlockedAndStuck, pathCostFactor, FALSE );
		m_retryPath = true;
#ifdef DEBUG_LOGGING
		/* (G121b) logging only: a unit asking the same path for the 30th time or more in a row (the Rangers frozen
			 by the oil derricks they were sent to capture) - which way its path came, why findPath gave none, what the
			 closest search moved its goal to and where that path ends; and twice a unit, the cells in between */
		if (m_repeatCount >= 30)
		{
			static Int s_chronicPathLines = 0;
			static UnsignedInt s_drawnId[ 32 ];
			static Int s_drawnCount[ 32 ];
			if (s_chronicPathLines < 120)
			{
				++s_chronicPathLines;
				const ObjectID ig = getIgnoredObstacleID();
				Object *igObj = ig != INVALID_ID ? TheGameLogic->findObjectByID( ig ) : NULL;
				PathNode *last = theNewPath ? theNewPath->getLastNode() : NULL;
				DEBUG_LOG(( "CHRONIC PATH frame %u: '%s' %u at (%.1f,%.1f) asked (%.1f,%.1f): %s; the closest search moved the goal to (%.1f,%.1f), "
					"its path %s (%.1f,%.1f); ignoring %u '%s' at (%.1f,%.1f); blocked and stuck %d\n",
					TheGameLogic->getFrame(), getObject()->getTemplate()->getName().str(), (UnsignedInt)getObject()->getID(),
					getObject()->getPosition()->x, getObject()->getPosition()->y, askedFirst.x, askedFirst.y, how,
					destination->x, destination->y, last ? "ends at" : "is none, at", last ? last->getPosition()->x : 0.0f,
					last ? last->getPosition()->y : 0.0f, (UnsignedInt)ig, igObj ? igObj->getTemplate()->getName().str() : "-",
					igObj ? igObj->getPosition()->x : 0.0f, igObj ? igObj->getPosition()->y : 0.0f, (Int)m_isBlockedAndStuck ));
				const UnsignedInt id = (UnsignedInt)getObject()->getID();
				const Int slot = (Int)( id % 32 );
				if (s_drawnId[ slot ] != id) { s_drawnId[ slot ] = id; s_drawnCount[ slot ] = 0; }
				if (s_drawnCount[ slot ] < 2)
				{
					++s_drawnCount[ slot ];
					TheAI->pathfinder()->debugChronicArea( getObject(), &askedFirst, ig );
				}
			}
		}
#endif
	}
	TheAI->pathfinder()->setIgnoreObstacleID( INVALID_ID );
	TheAI->pathfinder()->setIgnoreUnderConstruction( FALSE );
	// after both the direct path and the closest-path fallback: nothing came back, so this unit
	// is not going anywhere this frame.  The count is what says whether a cost change made the
	// search fail rather than merely route differently.
	if (theNewPath == NULL)
		Pathfinder::bumpNoPath();
	m_pathfindFoundNothing = (theNewPath == NULL);
	if (theNewPath) {
		// destroy previous path
		destroyPath();
		m_path = theNewPath;
		if (getCurLocomotor() && getCurLocomotor()->isUltraAccurate()) {
			// Move exactly to the destination.  Normal ground pathfinding moves to a gridded location.
			theNewPath->updateLastNode(&originalDestination);
		}
		setLocomotorGoalPositionOnPath();
 		if( !getObject()->isKindOf(KINDOF_NO_COLLIDE))// If I don't collide with things, I don't need to tell them to get out of the way
			TheAI->pathfinder()->moveAllies(getObject(), theNewPath);
	} else {
		// Keep using the old path.
 		if (m_path && m_isBlockedAndStuck) {
			destroyPath();
			// Stop and wait one second.

			setQueueForPathTime(LOGICFRAMES_PER_SECOND);
			Coord3D goalPos;
			Object *obj = getObject();
			goalPos = *obj->getPosition();
			TheAI->pathfinder()->snapPosition(obj, &goalPos);
			setFinalPosition(&goalPos);
			setLocomotorGoalNone();

			m_blockedFrames = 0;
			m_isBlocked = FALSE;
			m_isBlockedAndStuck = FALSE;
		}
	}
	// timestamp when the path was created
	m_pathTimestamp = TheGameLogic->getFrame();

	m_blockedFrames = 0;
	m_isBlockedAndStuck = FALSE;
	if (m_path)
		return TRUE;

	return FALSE;
}

//-------------------------------------------------------------------------------------------------
/** The route the group planned for this unit, as a path from where the unit is now.

		The plan was laid at order time from where the unit stood then, and the path is asked for a
		frame or several later, so two things are checked again rather than trusted: the first leg,
		from here, and the end, which the move state may have nudged onto free ground since.  A plan
		that fails either is dropped for a search, which is what the unit would have had anyway. */
//-------------------------------------------------------------------------------------------------
Path *AIUpdateInterface::crowdPlannedPath( const CrowdRoute& planned, const Coord3D& destination )
{
	Object *self = getObject();
	const CrowdRoutePoint& last = planned.back();
	const Real endDx = last.pos.x - destination.x;
	const Real endDy = last.pos.y - destination.y;
	if (endDx * endDx + endDy * endDy > CROWD_PLAN_END_SLACK * CROWD_PLAN_END_SLACK)
		return NULL;					// a different order from the one this was planned for

	const Coord3D *myPos = self->getPosition();
	if (!TheAI->pathfinder()->isLinePassable( self, m_locomotorSet.getValidSurfaces(), self->getLayer(),
				*myPos, planned.front().pos, false, true ))
		return NULL;

	Path *path = newInstance( Path );
	path->markOptimized();
	path->appendNode( myPos, self->getLayer() );
	for (Int k = 0; k + 1 < (Int)planned.size(); k++)
		path->appendNode( &planned[ k ].pos, planned[ k ].layer );
	path->appendNode( &destination, TheTerrainLogic->getLayerForDestination( &destination ) );
	return path;
}

//-------------------------------------------------------------------------------------------------
/**
 * Invoke the pathfinder to compute a path to attack the current victim.
 */
Bool AIUpdateInterface::computeAttackPath( PathfindServicesInterface *pathServices, const Object *victim, const Coord3D* victimPos )
{
	//CRCDEBUG_LOG(("AIUpdateInterface::computeAttackPath() for object %d\n", getObject()->getID()));
	// See if it has been too soon.
	if (m_pathTimestamp >= TheGameLogic->getFrame()-(ConvertRetailFrames(2)+1))
	{
		// jba intense debug
		//CRCDEBUG_LOG(("Info - RePathing very quickly %d, %d.\n", m_pathTimestamp, TheGameLogic->getFrame()));
		if (m_path && m_isBlockedAndStuck) 
		{
			setIgnoreCollisionTime(2*LOGICFRAMES_PER_SECOND);
			m_blockedFrames = 0;
			m_isBlocked = FALSE;
			m_isBlockedAndStuck = FALSE;
			return TRUE;
		}
	}
	Bool landBound = FALSE;
	// Note - if a truck happens to pop into the air and gets a move to command, it still
	// needs to pathfind.  So only skip pathfinding for airborne things that can fly... jba.
	if (!(m_locomotorSet.getValidSurfaces() & LOCOMOTORSURFACE_AIR))
  {
		landBound = TRUE;
	}

	Object* source = getObject();
	if (!victim && !victimPos) 
	{
		//CRCDEBUG_LOG(("AIUpdateInterface::computeAttackPath() - victim is NULL\n"));
		return FALSE;
	}

	PathfindLayerEnum victimLayer = LAYER_GROUND;
	if (victim) {
		victimLayer = victim->getLayer();
	}

	Weapon *weapon = source->getCurrentWeapon();
	if (!weapon)
	{
		DEBUG_CRASH(("no weapon in AIUpdateInterface::computeAttackPath"));
		return FALSE;
	}

	// is our weapon within attack range?
	// if so, just return TRUE with no path.
	if (victim != NULL)
	{
		if (weapon->isWithinAttackRange(source, victim))
		{
			Bool viewBlocked = FALSE;
			if (isDoingGroundMovement() && !victim->isSignificantlyAboveTerrain()) 
			{
				viewBlocked = TheAI->pathfinder()->isAttackViewBlockedByObstacle(source, *source->getPosition(), victim, *victim->getPosition());
			}
			if (!viewBlocked) 
			{
				destroyPath();
				//CRCDEBUG_LOG(("AIUpdateInterface::computeAttackPath() - target is in range and visible\n"));
				return TRUE;
			}
			
		}
	}
	else if (victimPos != NULL)
	{
		if (weapon->isWithinAttackRange(source, victimPos))
		{
			Bool viewBlocked = FALSE;
			if (isDoingGroundMovement()) 
			{
				viewBlocked = TheAI->pathfinder()->isAttackViewBlockedByObstacle(source, *source->getPosition(), NULL, *victimPos);
			}
			if (!viewBlocked) {
				destroyPath();
				//CRCDEBUG_LOG(("AIUpdateInterface::computeAttackPath() target pos is in range and visible\n"));
				return TRUE;
			}
		}
	}

	// Contact weapon
	if (weapon->isContactWeapon()) 
	{
		// Weapon is basically a contact weapon, like a car bomb.  The approach target logic
		// has been modified to let it approach the object, so just approach the target position.	jba.
		Coord3D tmp = *victimPos;
		destroyPath();
		if (this->getCurLocomotor()) 
		{
			getCurLocomotor()->setNoSlowDownAsApproachingDest(TRUE);
		}
		Bool ok = computePath(pathServices, &tmp);
		if (m_path==NULL) return false;
		Real dx, dy;
		dx = victimPos->x - m_path->getLastNode()->getPosition()->x;
		dy = victimPos->y - m_path->getLastNode()->getPosition()->y;
		if (sqr(dx)+sqr(dy) < sqr(PATHFIND_CELL_SIZE_F*3)) {
			if (m_path) 
			{
				m_path->updateLastNode(victimPos); // jam in the coordinates of the target.
			}
		}
		dx = source->getPosition()->x - m_path->getLastNode()->getPosition()->x;
		dy = source->getPosition()->y - m_path->getLastNode()->getPosition()->y;
		if (sqr(dx)+sqr(dy) < sqr(PATHFIND_CELL_SIZE_F)) {
			// Very short path - we can't get to the goal.
			destroyPath();
			return false;
		}
		//CRCDEBUG_LOG(("AIUpdateInterface::computeAttackPath() is contact weapon\n"));
		return ok;
	}


	Coord3D localVictimPos;
	if (victim != NULL)
	{
		if (victim->isKindOf(KINDOF_BRIDGE)) 
		{
			TBridgeAttackInfo info;
			TheTerrainLogic->getBridgeAttackPoints(victim, &info);
			Real distSqr1 = ThePartitionManager->getDistanceSquared( source, &info.attackPoint1, FROM_BOUNDINGSPHERE_3D );
			Real distSqr2 = ThePartitionManager->getDistanceSquared( source, &info.attackPoint2, FROM_BOUNDINGSPHERE_3D );
			if (distSqr2<distSqr1) {
 				localVictimPos = info.attackPoint2;
			} else {
 				localVictimPos = info.attackPoint1;
			}
		}
		else
		{
			localVictimPos = *victim->getPosition();
		}
	}
	else
	{
		localVictimPos = *victimPos;
	}

	localVictimPos.z = TheTerrainLogic->getLayerHeight( localVictimPos.x, localVictimPos.y, victimLayer );

	if (getObject()->isAboveTerrain() && !landBound)
	{
		// for now, airborne objects don't pathfind
		// build a trivial one-node path containing destination

		weapon->computeApproachTarget(getObject(), victim, &localVictimPos, 0, localVictimPos);
		//DEBUG_ASSERTCRASH(weapon->isGoalPosWithinAttackRange(getObject(), &localVictimPos, victim, victimPos, NULL),
		//	("position we just calced is not acceptable\n"));
		
		// First, see if our path already goes to the destination.
		if (m_path) 
		{
			PathNode *startNode, *closeNode = NULL;
			startNode = m_path->getFirstNode();
			closeNode = startNode->getNextOptimized();
			if (closeNode && closeNode->getNextOptimized()==NULL) {
				Real dxSqr = localVictimPos.x - closeNode->getPosition()->x;
				dxSqr *= dxSqr;
				Real dySqr = localVictimPos.y - closeNode->getPosition()->y;
				dySqr *= dySqr;
				if (dxSqr+dySqr<0.25f) 
				{
					return TRUE;
				}
			}
		}
		// destroy previous path
		destroyPath();
		m_path = newInstance(Path);
		m_path->prependNode( &localVictimPos, LAYER_GROUND );
		Coord3D pos = *getObject()->getPosition();
		pos.z = localVictimPos.z;
		m_path->prependNode( &pos, LAYER_GROUND );
		m_path->getFirstNode()->setNextOptimized(m_path->getFirstNode()->getNext());
		if (TheGlobalData->m_debugAI==AI_DEBUG_PATHS) 
		{
			TheAI->pathfinder()->setDebugPath(m_path);
		}
	}
	else
	{
		// destroy previous path
		destroyPath();

		TheAI->pathfinder()->setIgnoreObstacleID( getIgnoredObstacleID() );

		// compute a ground-based path
		m_path = pathServices->findAttackPath( getObject(), m_locomotorSet, getObject()->getPosition(), 
			victim, &localVictimPos, weapon);
		// (G109, rules generation 20) no path, or one that ends where the weapon cannot reach the target: the unit's own
		// target picks pass this target over for the next ten seconds (getUnreachableVictim)
		if (victim != NULL && AIUpdate_unreachableRules() && (m_path == NULL ||
				!weapon->isGoalPosWithinAttackRange(getObject(), m_path->getLastNode()->getPosition(), victim, &localVictimPos)))
		{
			// (G111, rules generation 22) the same target again, within half a minute after its pass-over ran out: a minute
			UnsignedInt passOver = UNREACHABLE_PASS_OVER_FRAMES;
			const UnsignedInt markFrame = TheGameLogic->getFrame();
			Bool again = AIUpdate_rules22() && m_unreachableVictim == victim->getID() &&
					markFrame < m_unreachableUntil + UNREACHABLE_AGAIN_WINDOW_FRAMES;
			if (AIUpdate_rules24())
			{
				// (G113, rules generation 24) an older mark of the same target counts as well, and the target leaves the older
				// ones to become the last; the last mark, if it is another target's and still running, joins the older ones
				for (Int i = 0; i < UNREACHABLE_OLDER; ++i)
				{
					if (m_unreachableOlder[ i ] == victim->getID())
					{
						if (markFrame < m_unreachableOlderUntil[ i ] + UNREACHABLE_AGAIN_WINDOW_FRAMES)
							again = TRUE;
						m_unreachableOlder[ i ] = INVALID_ID;
						m_unreachableOlderUntil[ i ] = 0;
					}
				}
				if (m_unreachableVictim != INVALID_ID && m_unreachableVictim != victim->getID() && markFrame < m_unreachableUntil)
					keepOlderUnreachable( m_unreachableVictim, m_unreachableUntil );
			}
			if (again)
			{
				passOver = UNREACHABLE_PASS_OVER_AGAIN_FRAMES;
				++TheUnreachableStats[ 2 ];
			}
			m_unreachableVictim = victim->getID();
			m_unreachableUntil = markFrame + passOver;
			++TheUnreachableStats[ 0 ];
		}
		if (m_path) {
			Coord3D goal = *m_path->getLastNode()->getPosition();
			if (!weapon->isGoalPosWithinAttackRange(getObject(), &goal, victim, &localVictimPos)) {
				// We didn't actually find a path we can attack from. [8/14/2003]
				// If the move is a short distance, just do a find closest path to our current
				// position.  This will unstack us if we are on top of another unit. jba.
				Coord3D objPos = *getObject()->getPosition();
				goal.sub(&objPos);
				if (goal.length()<3*PATHFIND_CELL_SIZE_F) {
					destroyPath();
					TheAI->pathfinder()->adjustDestination(getObject(), m_locomotorSet, &objPos);
					m_path = pathServices->findClosestPath(getObject(), m_locomotorSet, getObject()->getPosition(), 
								&objPos, false, 0.2f, true );
				}
				if (m_path==NULL) {
					TheAI->pathfinder()->setIgnoreObstacleID( INVALID_ID );
					return false;
				}
			}
			goal = *m_path->getLastNode()->getPosition();
			TheAI->pathfinder()->updateGoal(getObject(), &goal, TheTerrainLogic->getLayerForDestination(&goal));
			if (m_path->getBlockedByAlly()) 
			{
	 			if( !getObject()->isKindOf(KINDOF_NO_COLLIDE))// If I don't collide with things, I don't need to tell them to get out of the way
					TheAI->pathfinder()->moveAllies(getObject(), m_path);
			}
		}
		TheAI->pathfinder()->setIgnoreObstacleID( INVALID_ID );
	}

	// timestamp when the path was created
	m_pathTimestamp = TheGameLogic->getFrame();

	m_blockedFrames = 0;
	m_isBlockedAndStuck = FALSE;
	//CRCDEBUG_LOG(("AIUpdateInterface::computeAttackPath() done\n"));
	if (m_path)
		return TRUE;

	return FALSE;
}

//-------------------------------------------------------------------------------------------------
/**
 * Destroy the current path, and set it to NULL
 */
void AIUpdateInterface::destroyPath( void )
{
	// destroy previous path
	if (m_path)
		m_path->deleteInstance();

	m_path = NULL;
	m_waitingForPath = FALSE; // we no longer need it.
	//CRCDEBUG_LOG(("AIUpdateInterface::destroyPath() - m_isAttackPath = FALSE for object %d\n", getObject()->getID()));
	m_isAttackPath = FALSE;
	// the lane belongs to the route, not to the unit: a new route gets a new one, seeded off
	// wherever the unit is standing when it is handed
	m_laneFractionValid = FALSE;
	crowdReleaseCorridor();
	setLocomotorGoalNone();
}

//-------------------------------------------------------------------------------------------------
/** The band was measured against one route and means nothing against another, so it dies with the
		path.  m_crowdSample going back to 0 also clears the "this route has no band" latch, which is
		what stops a unit on a two-cell path from re-probing every frame for the rest of its life. */
//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::crowdReleaseCorridor( void )
{
	if (m_corridor)
	{
		delete m_corridor;
		m_corridor = NULL;
	}
	m_crowdLatValid = FALSE;
	m_crowdSample = 0;
	m_crowdFit = 0;
	m_crowdQueued = 0;
	m_crowdHoldFrame = 0;
	m_crowdSepSmooth = 0.0f;
	m_crowdCap = 0.0f;
	m_crowdCapValid = FALSE;
	m_crowdAimValid = FALSE;
	/* The backing-out manoeuvre survives the route.  Being wedged is the one thing a new route does
		 not cure - the new one starts in the same hole - and a unit that repaths every second while
		 stuck would throw away the only rule that gets it out, once a second, forever. */

	/* And so does the march.  A route dies for all sorts of reasons that have nothing to do with the
		 group breaking up - the unit was blocked and repathed, an attack move stopped to shoot and
		 started again, the destination moved - and every one of them used to drop the unit out of the
		 crowd model for the rest of its life, because the lane was consumed with the old path and the
		 gate at the top of crowdSteer wants one.  So the slot re-arms itself: the offset is zero
		 because the new route starts under the unit's own tracks, and the per-frame fit takes it back
		 out to its own lane within a few frames.  Only the next order clears it (clearCrowdLane). */
	if (m_crowdLaneOf >= 1)		// 1 is a member driving a lane its group planned: see setPlannedCrowdRoute
	{
		m_pendingCrowdLat = 0.0f;
		m_hasPendingCrowdLat = TRUE;
	}
}

//-------------------------------------------------------------------------------------------------
/**
 * Pick where across the route's width this unit rides.
 *
 * The lane has to be handed down by whoever issued the order, and the first version of this
 * measured it here instead, which was worth nothing: a unit's route starts under its own tracks,
 * so its sideways distance from that route is zero and every member of a group came out at 0.5.
 * A group therefore has to say, at order time, where each member sat across the group - see
 * AIGroup::groupMoveToPosition.  A unit ordered on its own has no group to sit across and rides
 * the centre, which is what retail does anyway.
 */
//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::seedLaneFraction( void )
{
	Bool hadPending = m_hasPendingLane;

	m_laneFraction = m_hasPendingLane ? m_pendingLane : 0.5f;
	m_laneFractionValid = TRUE;
	m_laneHoldFrame = 0;
	m_hasPendingLane = FALSE;

	// the other end of the SHOWLANES trail: a lane handed out at order time is worth nothing if the
	// path arrives after something else has already seeded this unit at the centre.
	if (TheGlobalData->m_showLanes)
	{
		DEBUG_LOG(("SHOWLANES seed: unit %d pending=%d lane=%.2f\n", getObject()->getID(),
			hadPending ? 1 : 0, m_laneFraction));
	}
}

//-------------------------------------------------------------------------------------------------
/**
 * Right of way between two units, decided the same way by both of them.
 *
 * Size first, because a bigger body has less room to be squeezed and shoving it is what wedges a
 * doorway.  Then how much route is left, so the unit nearly there is let out rather than made to
 * wait behind one that has half a map to cross.  The inside of a bend counts as being further along
 * than it is: it is the position with no room, and letting it out first is what lets the rest flow
 * round the corner instead of all four of them arriving at the apex together.  Id last, which
 * decides nothing on the ground but guarantees the two answers are opposites.
 */
//-------------------------------------------------------------------------------------------------
/// (G171) how far it still has to go, less what the inside of a bend is worth: whoever has less goes first
Real AIUpdateInterface::crowdRank( void ) const
{
	return Crowd_remaining( getObject() ) - Crowd_bendBonus( m_corridor, m_crowdSample, m_crowdLat );
}

Bool AIUpdateInterface::crowdOutranksMe( Object *other, Bool steering ) const
{
	const Object *self = getObject();
	if (other == NULL)
		return FALSE;

	if (Crowd_outranks( other, self ))
		return TRUE;
	if (Crowd_outranks( self, other ))
		return FALSE;

	// (G171) steering beside the others, both as they were before anybody steered: so the two of them come to opposite answers
	const Real mine = steering && m_steerRankFrame == TheGameLogic->getFrame() ? m_steerRank : crowdRank();
	Real his;
	const AIUpdateInterface *ai = other->getAIUpdateInterface();
	if (steering && ai != NULL && ai->m_steerRankFrame == TheGameLogic->getFrame())
		his = ai->m_steerRank;
	else
	{
		his = Crowd_remaining( other );
		if (ai != NULL)
			his -= Crowd_bendBonus( ai->getCrowdCorridor(), ai->getCrowdSample(), ai->getCrowdLat() );
	}

	if (fabs( mine - his ) > 1.0f)
		return his < mine;

	return other->getID() < self->getID();
}

//-------------------------------------------------------------------------------------------------
/**
 * Where across the route to drive this frame, and how fast.
 *
 * This is the whole crowd model, and it is one function on purpose: every rule in it reads the
 * same neighbour scan and writes the same two numbers, and the only two numbers the engine's
 * steering will accept are the point to aim at and the speed to aim at it with.  Retail has one
 * reactive rule (a collision, once it has already happened, caps the speed) and consequently a
 * group of twenty crosses a map in single file and stops dead in a doorway.
 *
 * Order matters and is the sandbox's: give way to something bigger coming up behind, then deal with
 * whatever is directly ahead - pass it if there is room, brake if there is not - then spread out,
 * but only while actually held up, then push apart from whoever is too close.  Separation last
 * because it is the smallest correction and has to win the tie; fanning out before it, because a
 * unit that has been stopped for a second wants a different lane and not a nudge.
 */
//-------------------------------------------------------------------------------------------------
/** Somewhere a wedged unit can back out to, or FALSE if it is walled in on every side.
		Sideways first and backwards second: the ground ahead is what it is already failing to drive
		through, and a unit that has been stationary for two seconds is in a hole its own route made.

		`backFirst` reverses that order, and the caller sets it wherever the road has no width - a
		bridge and the ground either side of it.  The riverbank next to an abutment is perfectly valid
		ground to stand on, so the sideways probe finds it, and a unit that backs out onto it has left
		the only queue that leads onto the bridge and has to fight its way back into the funnel.  That
		is the jam at the mouth of a bridge, and it is this function causing it.  Taking the sideways
		candidates away entirely rather than demoting them was measured and is worse: a unit that
		cannot back up either has nowhere left to go and stays wedged for the rest of the battle. */
//-------------------------------------------------------------------------------------------------
static Bool crowdFindEscape( Object *self, const LocomotorSet& locoSet, const Coord2D& tan,
														 Int firstSide, Bool backFirst, Coord3D *out )
{
	const Coord3D *pos = self->getPosition();
	const Real myR = self->getGeometryInfo().getBoundingCircleRadius();
	const Real across = myR * 2.0f + PATHFIND_CELL_SIZE_F;
	const Real behind = myR + PATHFIND_CELL_SIZE_F * 0.5f;
	const Bool crusher = self->getCrusherLevel() > 0;
	const PathfindLayerEnum layer = self->getLayer();

	const Real sx = -tan.y, sy = tan.x;			// left of the route
	for (Int k = 0; k < 4; k++)
	{
		// out and back to the roomier side, out and back the other way, straight out, straight back;
		// on a bridge the last of those is tried first and the sideways three only if it fails
		const Int t = backFirst ? ((k == 0) ? 3 : k - 1) : k;
		const Real side = (t == 1) ? -(Real)firstSide : (Real)firstSide;
		const Real lat = (t < 3) ? across : 0.0f;
		const Real back = (t < 2) ? behind : ((t == 2) ? 0.0f : across);

		Coord3D p;
		p.x = pos->x + sx * lat * side - tan.x * back;
		p.y = pos->y + sy * lat * side - tan.y * back;
		p.z = TheTerrainLogic->getGroundHeight( p.x, p.y );
		if (TheAI->pathfinder()->validMovementPosition( crusher, layer, locoSet, &p )
				// (G310) and over no edge
				&& (( locoSet.getValidSurfaces() & LOCOMOTORSURFACE_NO_WALL_UP ) == 0 || !TheAI->pathfinder()->overWall( pos, &p )))
		{
			*out = p;
			return TRUE;
		}
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
/** Is this unit getting anywhere?
 *
 * One test, once a frame, for everything that is trying to drive somewhere - not only for units the
 * crowd model happens to be steering.  It used to live inside crowdSteer, which meant it was only
 * ever asked about a unit that had been handed a lane by a group order, so the computer's armies
 * and every single unit a player ever ordered anywhere were never asked at all.
 *
 * Ground covered against ground asked for, and turning counts as covering ground while the hull is
 * still swinging round towards where it wants to go.  See the comment on the alignment test: any
 * turn at all excuses a tank rocking against a wall, and no turn at all condemns a tank that is
 * simply slow to come about.
 */
//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::updateProgress( void )
{
	Object *self = getObject();
	const Coord3D *myPos = self->getPosition();
	const Real facing = self->getOrientation();

	const Real dx = myPos->x - m_lastProgressPos.x;
	const Real dy = myPos->y - m_lastProgressPos.y;
	const Real moved = (Real)sqrt( dx * dx + dy * dy );
	const Real turned = (Real)fabs( normalizeAngle( facing - m_lastProgressAngle ) );

	m_lastProgressPos = *myPos;
	m_lastProgressAngle = facing;

	/* Not trying to go anywhere: nothing to be stuck at.

		 Aircraft are outside this, and the attempt to bring them in is worth recording.  They sit
		 outside the whole movement stack - no pathfinding, no collisions, no crowd, no traffic - so
		 nothing in the game can say whether an aircraft that wants to move is moving.  Opening this
		 gate to them measured 234.4 blocked unit-frames per 1000 against the ground battle's 244.9,
		 with six of eight drill seeds bit-identical and the whole difference in the two where
		 aircraft stalled, and it stayed at 244.9 after every rung of the ladder was closed to them
		 again.  So merely counting them changes the match by a route not traced here.  An aircraft
		 question needs a harness that orders aircraft about, which the drill does not, and until that
		 exists this gate stays shut rather than paying 4.5% of the ground battle for a number nobody
		 can yet act on. */
	if (!isDoingGroundMovement() || getPath() == NULL || isWaitingForPath()
				|| m_curLocomotor == NULL || m_locomotorGoalType != POSITION_ON_PATH)
	{
		m_noProgress = 0;
		m_rescueStage = 0;
		return;
	}

	const BodyDamageType damage = self->getBodyModule()->getDamageState();
	Real asked = m_curLocomotor->getMaxSpeedForCondition( damage );
	if (m_desiredSpeed < asked)
		asked = m_desiredSpeed;						// a unit told to go slowly is not a unit going nowhere
	if (asked < ConvertRetailPerFrameRate(0.01f))
	{
		m_noProgress = 0;
		m_rescueStage = 0;
		return;
	}

	Real turnBar = STUCK_TURN_EPSILON;
	const Real rate = m_curLocomotor->getMaxTurnRate( damage, self );
	if (rate * 0.5f > turnBar)
		turnBar = rate * 0.5f;

	Bool comingAbout = FALSE;
	if (turned >= turnBar)
	{
		// which way the hull is pointing against where the locomotor is being sent
		const Coord3D *myDir = self->getUnitDirectionVector2D();
		const Real gx = m_locomotorGoalData.x - myPos->x;
		const Real gy = m_locomotorGoalData.y - myPos->y;
		const Real gl = (Real)sqrt( gx * gx + gy * gy );
		if (gl > 0.01f)
			comingAbout = ((myDir->x * gx + myDir->y * gy) / gl) < 0.87f;		// more than thirty degrees off
		else
			comingAbout = TRUE;
	}

	if (moved < asked * 0.2f && !comingAbout)
	{
		++m_noProgress;
		// counted from a third of a second on, so the odd frame lost to a collision is not a wedge
		if (m_noProgress > STUCK_PRESS_FRAMES)
			Pathfinder::bumpWedgeFrame( m_noProgress );
	}
	else
	{
		m_noProgress = 0;
		m_rescueStage = 0;
	}

	/* ---- and the other way of getting nowhere: going back and forth ----
		 The test above asks whether the unit moved.  A unit dithering beside a building moves on every
		 single frame, at full speed, and is exactly where it started three seconds later, so that test
		 passes it and no counter anywhere rises.

		 Ground covered against ground gained, over three seconds.  A unit driving somewhere has the
		 two nearly equal; one shuffling has covered several body lengths and gained nothing.  A first
		 attempt measured displacement against the speed asked for instead, which fired fifty times a
		 match on units that were merely slowing down to arrive and caught nothing: the ratio is the
		 discriminator, not the distance.

		 What it does about it is deliberately not "ask for a new route".  Repathing is what dithering
		 is made of - two routes of nearly equal cost round opposite sides of the same building, and a
		 unit that flips between them every time it is asked - so the answer is to get the body out to
		 open ground first and let the route be planned from there.  That is rung three, and this
		 hands the ladder straight to it. */
	const UnsignedInt now = TheGameLogic->getFrame();
	m_ditherTravel += moved;
	if (m_ditherFrame == 0 || now < m_ditherFrame)
	{
		m_ditherFrame = now;
		m_ditherFrom = *myPos;
		m_ditherTravel = 0.0f;
	}
	else if (now - m_ditherFrame >= (UnsignedInt)STUCK_DITHER_FRAMES)
	{
		const Real ddx = myPos->x - m_ditherFrom.x;
		const Real ddy = myPos->y - m_ditherFrom.y;
		const Real net = (Real)sqrt( ddx * ddx + ddy * ddy );
		const Real body = self->getGeometryInfo().getBoundingCircleRadius() * 2.0f;

		/* This counts and does nothing else, on purpose, and the three things it used to do are
			 worth writing down because each of them sounded right.

			 Back the body out to open ground, on the theory that the ground is the problem: fired
			 about fifteen times a match and took blocked unit-frames from 234 to 317 per 1000 and
			 stalled orders from 0.2% to 1.1%.  Reversing a unit that is already going back and forth
			 adds a third direction to the argument and pushes the reversal into whoever is behind it.

			 Then, since dithering is made of changing your mind, stop it being asked: no new route and
			 no lane change for three seconds.  255 per 1000.  Better than reversing and still worse
			 than nothing, because a unit forbidden to change lanes in traffic is a unit queueing.

			 Then the same without the lane half, holding only the route: 245.  Still worse than the 234
			 of leaving it alone.  Three attempts, one direction, so the rule is a counter until
			 somebody has a fourth idea.  What it is worth is knowing the number: about fifteen units a
			 match under the drill drive a long way and gain nothing, and nobody could see that at all
			 before. */
		if (AIUpdate_isDithering( net, m_ditherTravel, body ))
			Pathfinder::bumpDither();

		/* The one case that is acted on: a unit on the ground beside or underneath a bridge its route
			 goes over, shaking on the spot.  It came in beside the ramp rather than onto it and is
			 pressing against the side of the ramp at full throttle for a spot on the deck: it moves
			 every frame, so no count of stuck frames ever rises for it, and it covers too little ground
			 to read as dithering either.  Two of twenty Crusaders over the long bridge on Golden Oasis
			 never got across for that.  A route asked for from where it stands leads it round to the
			 ramp. */
		const Bool shaking = net < body * 0.25f && m_ditherTravel > body;
		if (shaking && self->getLayer() == LAYER_GROUND && m_path != NULL && now >= m_rescueCool)
		{
			for (const PathNode *node = m_path->getFirstNode(); node != NULL; node = node->getNextOptimized())
			{
				const Real dx = node->getPosition()->x - myPos->x;
				const Real dy = node->getPosition()->y - myPos->y;
				if (node->getLayer() > LAYER_GROUND && dx * dx + dy * dy < STUCK_BRIDGE_NEAR * STUCK_BRIDGE_NEAR)
				{
					crowdRepath();
					break;
				}
			}
		}

		m_ditherFrame = now;
		m_ditherFrom = *myPos;
		m_ditherTravel = 0.0f;
	}
}

Bool AIUpdate_isDithering( Real net, Real travelled, Real bodySize )
{
	if (travelled < bodySize * 2.0f)
		return FALSE;						// barely moved at all: that is the other test's business
	return net < travelled * STUCK_DITHER_RATIO;
}

//-------------------------------------------------------------------------------------------------
/** The rescue ladder.
 *
 * The property this is here to provide: a unit that wants to move and is not moving has something
 * tried on it within a second and a half, and something else every second and a half after that,
 * ending in a rung that always does something and then starting again.  It cannot guarantee that a
 * unit never gets stuck - a unit walled in on four sides by buildings has nowhere to be sent - but
 * it does guarantee that nothing is left sitting there with the game ignoring it.
 *
 * The rungs are in order of how much they disturb: ask for a different route, ask the neighbours to
 * move and stop bouncing off them, back out to open ground.  Each fires once per episode.
 */
//-------------------------------------------------------------------------------------------------
Int AIUpdate_stuckRung( Int noProgressFrames, Int stageDone )
{
	/* The whole of the ladder's timing, as one function with no state in it, so the property it is
		 here to provide can be checked rather than asserted: every rung is reached in order, none is
		 skipped, and past the last one the ladder starts again instead of going quiet. */
	if (stageDone >= 3)
		return (noProgressFrames > STUCK_CYCLE_FRAMES) ? -1 : 0;
	if (noProgressFrames < STUCK_REPATH_FRAMES)
		return 0;
	return stageDone + 1;
}

void AIUpdateInterface::stuckRescue( void )
{
	if (m_rescueUntil > 0)
		return;												// already backing out; rescueSteer is driving

	const Int rung = AIUpdate_stuckRung( m_noProgress, m_rescueStage );
	if (rung == -1)
	{
		// still stuck after the last rung: run the whole ladder again rather than give up on it
		m_noProgress = 0;
		m_rescueStage = 0;
		return;
	}
	if (rung == 0)
		return;

	Object *self = getObject();
	const UnsignedInt now = TheGameLogic->getFrame();
	if (now < m_rescueCool)
		return;

	if (rung == 1)
	{
		/* Rung one: a different route, from where the unit actually is.  This is the cheapest thing
			 that can possibly help and it covers the two commonest causes at once - a route through
			 something that is never going to move, and a unit that has been shoved inside an obstacle,
			 which the search itself knows how to path out of. */
		m_rescueStage = 1;
		crowdRepath();
		return;
	}

	// nothing above the ground gets here at all: see the gate in updateProgress
	if (!isDoingGroundMovement())
		return;

	if (rung == 2)
	{
		/* Rung two: the neighbours.  Anything of ours standing within a body length is asked to move,
			 and collisions are ignored for a second so the unit can push through the gap that opens
			 instead of bouncing off the edge of it.  This is the engine's own pair of tools, used here
			 in the one place that knows the unit has got nowhere for three seconds. */
		m_rescueStage = 2;
		const Real myR = self->getGeometryInfo().getBoundingCircleRadius();
		const Real range = myR * 3.0f + PATHFIND_CELL_SIZE_F;

		PartitionFilterRelationship		fRel( self, PartitionFilterRelationship::ALLOW_ALLIES );
		PartitionFilterAlive					fAlive;
		PartitionFilterSameMapStatus	fMap( self );
		PartitionFilter *filters[] = { &fRel, &fAlive, &fMap, NULL };
		SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( self, range, FROM_CENTER_2D, filters );
		MemoryPoolObjectHolder hold( iter );

		for (Object *o = iter->first(); o; o = iter->next())
		{
			if (o == self)
				continue;
			AIUpdateInterface *ai = o->getAI();
			if (ai == NULL || !ai->isDoingGroundMovement() || ai->isBusy())
				continue;
			if (o->testStatus( OBJECT_STATUS_IS_USING_ABILITY ))
				continue;
			ai->aiMoveAwayFromUnit( self, CMD_FROM_AI );
		}

		setIgnoreCollisionTime( LOGICFRAMES_PER_SECOND );
		m_rescueCool = now + LOGICFRAMES_PER_SECOND;
		return;
	}

	/* Rung three: get the body out.  Sideways first and backwards second, because the ground ahead
		 is what it is already failing to drive through.  The direction is the one the locomotor is
		 being sent in, which is the route when there is one and the goal when there is not. */
	m_rescueStage = 3;

	Coord2D tan;
	tan.x = m_locomotorGoalData.x - self->getPosition()->x;
	tan.y = m_locomotorGoalData.y - self->getPosition()->y;
	if (tan.length() < 0.01f)
	{
		const Coord3D *myDir = self->getUnitDirectionVector2D();
		tan.x = myDir->x;
		tan.y = myDir->y;
	}
	tan.normalize();

	const Int firstSide = (self->getID() & 1) ? 1 : -1;		// no band here to say which side has room
	if (crowdFindEscape( self, m_locomotorSet, tan, firstSide, FALSE, &m_rescueTo ))
	{
		// and the queue behind has to open up, or we are reversing into it
		crowdAskBehindToBackOff( tan );
		Pathfinder::bumpEscape();
		setIgnoreCollisionTime( LOGICFRAMES_PER_SECOND );
		m_rescueUntil = now + STUCK_BACKOUT_FRAMES;
		m_noProgress = 0;
	}
	else
	{
		// walled in on every side: the only thing left to change is where it is trying to go
		crowdRepath();
	}
}

//-------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::rescueSteer( Coord3D& goalPos )
{
	if (m_rescueUntil == 0)
		return FALSE;

	Object *self = getObject();
	const Coord3D *myPos = self->getPosition();
	const Real dx = m_rescueTo.x - myPos->x;
	const Real dy = m_rescueTo.y - myPos->y;
	const Real myR = self->getGeometryInfo().getBoundingCircleRadius();
	const Bool arrived = (Real)sqrt( dx * dx + dy * dy ) < myR + 2.0f;

	if (arrived || TheGameLogic->getFrame() >= m_rescueUntil)
	{
		m_rescueUntil = 0;
		m_rescueCool = TheGameLogic->getFrame() + STUCK_COOL_FRAMES;
		m_noProgress = 0;
		m_rescueStage = 0;
		/* Out of the hole, and standing beside a route that still leads back into it.  Without this
			 the backing out hands the unit straight back to whatever wedged it and the pair of them
			 take turns for the rest of the match. */
		crowdRepath();
		return FALSE;
	}

	goalPos = m_rescueTo;
	goalPos.z = TheTerrainLogic->getGroundHeight( goalPos.x, goalPos.y );
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** Give up on this route and ask for another one, to the same place, from where the unit actually
		is now.

		Every rule in crowdSteer steers along a route somebody else chose, and there is a case none of
		them can answer: the route leads through a unit that is never going to move.  Sliding sideways
		does not help, braking does not help, and backing out only puts the unit at the end of the
		same route.  The only answer is a different route, and the traffic map has by then been
		stamped with exactly where the jam is, so the new one goes round it.

		It is asked for rather than taken: setting the blocked count past the two seconds
		AIInternalMoveToState already repaths on is how the move state is told, and it is deliberately
		not m_isBlockedAndStuck - that flag patches the old route locally, which is the answer to
		"something is in the way here" and not to "this route is no good".  Plain findPath from the
		current position, which is what the player means by pathfinding again. */
//-------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
/** (G34b) The square of the distance on the ground from p to the segment a-b. */
static Real groundDistSqrToSegment( const Coord3D *p, const Coord3D *a, const Coord3D *b )
{
	const Real dx = b->x - a->x;
	const Real dy = b->y - a->y;
	const Real len2 = dx * dx + dy * dy;
	Real t = 0.0f;
	if( len2 > 0.0f )
	{
		t = ( ( p->x - a->x ) * dx + ( p->y - a->y ) * dy ) / len2;
		if( t < 0.0f )
			t = 0.0f;
		else if( t > 1.0f )
			t = 1.0f;
	}
	const Real ex = a->x + t * dx - p->x;
	const Real ey = a->y + t * dy - p->y;
	return ex * ex + ey * ey;
}

// ------------------------------------------------------------------------------------------------
/** (G34b, 2026-12-11) a soldier already on its way went on straight through
		a scaffold put down across its path.  A route is found once, and
		a unit on the move never looks at the pathfind map again until something blocks it - and a structure never
		does: units only bump into units (processCollision).  So when a scaffold goes down, a unit whose route still to
		drive runs over its footprint (the leg it is on, from where it is, and every leg after) asks for a new route now,
		and the new one goes round the scaffold. */
// ------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::repathIfRouteCrosses( const Object *structure )
{
	if( !routeCrosses( structure ) )
		return FALSE;
	crowdRepath();
	return TRUE;
}

// ------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::routeCrosses( const Object *structure ) const
{
	if( m_path == NULL || m_waitingForPath || !isDoingGroundMovement() )
		return FALSE;
	const PathNode *first = m_path->getFirstNode();
	if( first == NULL )
		return FALSE;

	const Object *self = getObject();
	const Coord3D *me = self->getPosition();
	const Coord3D *at = structure->getPosition();
	const Real reach = structure->getGeometryInfo().getBoundingCircleRadius() + self->getGeometryInfo().getBoundingCircleRadius();
	const Real reachSqr = reach * reach;

	// the leg the unit is on: the one nearest it (legs before it are behind it)
	const PathNode *legStart = first;
	Real nearest = -1.0f;
	for( const PathNode *n = first; n->getNext() != NULL; n = n->getNext() )
	{
		const Real d = groundDistSqrToSegment( me, n->getPosition(), n->getNext()->getPosition() );
		if( nearest < 0.0f || d < nearest )
		{
			nearest = d;
			legStart = n;
		}
	}

	// from where the unit is along the rest of the route (a one-node route: straight to its end)
	const Coord3D *from = me;
	const PathNode *n = first->getNext() != NULL ? legStart->getNext() : first;
	for( ; n != NULL; n = n->getNext() )
	{
		if( groundDistSqrToSegment( at, from, n->getPosition() ) < reachSqr )
		{
			return TRUE;
		}
		from = n->getPosition();
	}
	return FALSE;
}

// ------------------------------------------------------------------------------------------------
/* (G115p, exact) Which units' routes run over a structure just placed is asked of every object in the game - 20,000 in a big
	 match, each route walked node by node - and it was the most of a placement's 2-3 ms.  The test changes nothing
	 (routeCrosses), so the logic's helpers ask it of the object table's slots side by side, each slot's answer in a mark of
	 its own; then each unit it marked is asked again here, and asks for its new route (repathIfRouteCrosses).
	 crowdRepath changes only the unit's own route state (and a count), and no unit's test reads another's, so which
	 order they ask in changes nothing: the same units ask, as the walk down the object list had them ask. */
namespace
{
	struct RepathCrossingJob
	{
		const Object *structure;
		const Player *owner;
		Int slots;
		Int perItem;
		UnsignedByte *marks;
		const Int *stretches;		///< (G510) the stretches of slots with an object in them, in order
	};

	void repathCrossingChunk( Int index, void *context )
	{
		RepathCrossingJob &job = *(RepathCrossingJob *)context;
		const Int begin = job.stretches[ index ] * job.perItem;
		const Int end = begin + job.perItem < job.slots ? begin + job.perItem : job.slots;
		for( Int slot = begin; slot < end; ++slot )
		{
			job.marks[ slot ] = 0;
			const Object *obj = TheGameLogic->findObjectByID( (ObjectID)slot );
			if( obj == NULL || obj == job.structure || obj->isEffectivelyDead() )
				continue;
			const AIUpdateInterface *ai = obj->getAI();
			if( ai == NULL )
				continue;
			// its own player's builders walk through it (the Pathfinder's dozer rule, AIPathfind.cpp)
			if( obj->isKindOf( KINDOF_DOZER ) && obj->getControllingPlayer() == job.owner )
				continue;
			if( ai->routeCrosses( job.structure ) )
				job.marks[ slot ] = 1;
		}
	}
}

void AIUpdate_repathUnitsCrossing( const Object *structure )
{
	const Player *owner = structure->getControllingPlayer();
	Int asked = 0;
	static std::vector< UnsignedByte > s_marks;		// sized here: a job does not allocate
	RepathCrossingJob job;
	job.structure = structure;
	job.owner = owner;
	job.slots = TheGameLogic->getObjectSlotCount();
	job.perItem = GameLogic::OBJ_STRETCH;
	if( (Int)s_marks.size() < job.slots )
		s_marks.resize( job.slots );
	job.marks = job.slots > 0 ? &s_marks[ 0 ] : NULL;
	/* (G510) The slots are the numbers ever given, not the objects there are: every tenth tick or so of a big match walked
		 them all twice, a millisecond at a million of them and ten at eight million, the third hour of a hundred players.
		 A stretch nobody is in marks nobody, so it is left out of both walks; the others keep their order. */
	static std::vector< Int > s_stretches;
	s_stretches.clear();
	for( Int stretch = 0; stretch * job.perItem < job.slots; ++stretch )
		if( TheGameLogic->isObjectInStretch( stretch ) )
			s_stretches.push_back( stretch );
	job.stretches = s_stretches.empty() ? NULL : &s_stretches[ 0 ];
	if( !s_stretches.empty() )
		LogicJobs::parallel_for( (Int)s_stretches.size(), 1, repathCrossingChunk, &job );
	for( size_t i = 0; i < s_stretches.size(); ++i )
	for( Int slot = s_stretches[ i ] * job.perItem, end = slot + job.perItem; slot < end && slot < job.slots; ++slot )
	{
		if( s_marks[ slot ] == 0 )
			continue;
		// the same test again, on the same state, and the request with it
		Object *obj = TheGameLogic->findObjectByID( (ObjectID)slot );
		AIUpdateInterface *ai = obj ? obj->getAI() : NULL;
		if( ai != NULL && ai->repathIfRouteCrosses( structure ) )
			++asked;
	}
	if( asked > 0 )
		DEBUG_LOG(( "SCAFFOLD frame %u: '%s' %u placed at (%.0f,%.0f); %d units whose routes ran over it look for new ones\n",
			TheGameLogic->getFrame(), structure->getTemplate()->getName().str(), structure->getID(),
			structure->getPosition()->x, structure->getPosition()->y, asked ));
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::crowdRepath( void )
{
	Pathfinder::bumpCrowdRepath();
	m_blockedFrames = 2 * LOGICFRAMES_PER_SECOND + 1;
	m_repathAsked = TRUE;
	m_isBlockedAndStuck = FALSE;
	m_crowdQueued = 0;
	m_noProgress = 0;
	// one drastic thing at a time: the same cooldown that stops a wedged pair rocking forever
	m_rescueCool = TheGameLogic->getFrame() + STUCK_COOL_FRAMES;
}

//-------------------------------------------------------------------------------------------------
/** Ask whoever is queued directly behind us to back off.

		A unit at the head of a jam cannot reverse out of it: the queue behind it is what it would be
		reversing into, and that queue is the reason it has no room to turn either.  So before backing
		out it says so, and the engine's own "get out of my way" order does the rest.  Two bodies
		back, no further: the whole column peeling away for one wedged tank is how a jam turns into a
		rout.  This is the sandbox's jam protocol with the column arithmetic left out - the engine
		already has an order for making room, and it does not need a second one. */
//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::crowdAskBehindToBackOff( const Coord2D& tan )
{
	Object *self = getObject();
	const Real myR = self->getGeometryInfo().getBoundingCircleRadius();
	const Real range = myR * 4.0f + PATHFIND_CELL_SIZE_F;

	PartitionFilterRelationship		fRel( self, PartitionFilterRelationship::ALLOW_ALLIES );
	PartitionFilterAlive					fAlive;
	PartitionFilterSameMapStatus	fMap( self );
	PartitionFilter *filters[] = { &fRel, &fAlive, &fMap, NULL };
	SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( self, range, FROM_CENTER_2D, filters );
	MemoryPoolObjectHolder hold( iter );

	const Coord3D *myPos = self->getPosition();
	for (Object *o = iter->first(); o; o = iter->next())
	{
		if (o == self)
			continue;
		AIUpdateInterface *ai = o->getAI();
		if (ai == NULL || !ai->isDoingGroundMovement() || ai->isBusy())
			continue;
		if (o->testStatus( OBJECT_STATUS_IS_USING_ABILITY ))
			continue;

		const Coord3D *hp = o->getPosition();
		const Real dx = hp->x - myPos->x;
		const Real dy = hp->y - myPos->y;
		const Real fwd = dx * tan.x + dy * tan.y;
		if (fwd > -myR)
			continue;					// beside us or in front: not what is boxing us in
		const Real side = -dx * tan.y + dy * tan.x;
		const Real hisR = o->getGeometryInfo().getBoundingCircleRadius();
		if (fabs( side ) > myR + hisR)
			continue;					// in the next lane, not behind us

		ai->aiMoveAwayFromUnit( self, CMD_FROM_AI );
	}
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::crowdSteer( Coord3D& goalPos, Real& speed )
{
	const Coord3D routeGoal = goalPos;
	Object *self = getObject();
	Path *path = getPath();
	if (path == NULL || m_curLocomotor == NULL)
		return;

	/* Only units that were sent somewhere as a group.  A group order hands every member a lane
		 before the paths exist, and that hand-out is the flag: no lane handed down, no band, and the
		 unit drives retail's centre line.  A unit crossing a map on its own has nobody to share the
		 road with, and the rules below then cost it real time - they are written to resolve traffic,
		 and a single vehicle repositioning inside a firefight is not traffic. */
	if (!m_hasPendingCrowdLat && !m_crowdLatValid)
		return;

	/* Foot soldiers get no band and no traffic rules, on either side of the question.  Infantry walks
		 through infantry - the bodies interpenetrate, retail lets them, and a squad sent across a map
		 is meant to arrive as a squad on one line rather than as a rank spread over sixty feet of
		 road.  Every rule below is written for bodies that cannot share ground: give way, queue,
		 brake, fan out.  Applied to a platoon they are a machine for pulling it apart, which is what a
		 group of riflemen ordered across open ground was visibly doing.  A vehicle does not get the
		 rules for them either (the scan below skips them): it drives over them, and braking for a man
		 it is about to walk through is a stop for nothing.

		 What a foot soldier keeps is the wedge rescue.  Returning out of this function for infantry
		 was measured and it is not free: it takes the rescue away with everything else, and stuck
		 units went from 1.3 a match to 16.0.  So the ladder below still runs for him and only the
		 lane is held at nothing. */
	const Bool foot = self->isKindOf( KINDOF_INFANTRY );

	/* The band is measured once per route.  m_crowdSample = -1 is the latch for a route too short
		 to have one, without which a unit driving the last two cells of its path re-probes two
		 hundred cells every frame for the rest of its life. */
	if (m_corridor == NULL)
	{
		if (m_crowdSample < 0)
			return;
		CrowdCorridor *corr = new CrowdCorridor;
		if (!corr->build( self, m_locomotorSet, path ))
		{
			delete corr;
			m_crowdSample = -1;
			return;
		}
		m_corridor = corr;
		m_crowdSample = 0;
		// the lane is not cleared here: destroyPath already did that for a new route, and a save
		// reloaded mid-drive has to come back in the lane it was saved in rather than at the centre
	}

	const Coord3D *myPos = self->getPosition();
	const Int i = m_corridor->nearest( *myPos, m_crowdSample );
	m_crowdSample = i;

	const CrowdCorridor::Sample& here = m_corridor->at( i );
	const Real myR = self->getGeometryInfo().getBoundingCircleRadius();

	/* The last cell of the route is arrival, and arrival is not a formation problem.  Only the last
		 cell: standing the rules down over the last four instead - on the theory that a short hop
		 inside a firefight is not a march - measures three times worse (298 blocked unit-frames per
		 1000 against 108).  Short hops are exactly where units are packed tightest. */
	if (m_corridor->length() - here.along < PATHFIND_CELL_SIZE_F)
		return;

	if (!m_crowdLatValid)
	{
		/* A unit ordered on its own rides wherever it is already standing, which for a route that
			 starts under its own tracks is the centre line - retail's answer, and the right one.  A
			 unit ordered as part of a group was told where to sit before the path existed. */
		m_crowdLat = m_hasPendingCrowdLat ? m_pendingCrowdLat : m_corridor->latOf( i, *myPos );
		if (!m_hasPendingCrowdLat)
			m_crowdLaneOf = 0;			// and it belongs to no rank, so nothing re-fits it to the road
		m_hasPendingCrowdLat = FALSE;
		m_crowdLatValid = TRUE;
		m_crowdSide = (here.left >= here.right) ? 1 : -1;
	}

	const UnsignedInt now = TheGameLogic->getFrame();

	/* How long this unit has been asking to move and not moving is not counted here any more, and
		 neither is the backing out that answers it.  Both live in updateProgress and stuckRescue,
		 which run for every unit that is trying to drive somewhere rather than only for the ones a
		 group order happened to hand a lane to.  All that is left of it here is the courtesy switch:
		 a unit that has got nowhere for a third of a second has already given way, braked and queued,
		 and every one of those is now costing it the speed it needs to push through. */
	const Bool pressing = m_noProgress > STUCK_PRESS_FRAMES;

	//--- one scan, every rule reads it -------------------------------------------------------------
	const Real scanRange = PATHFIND_CELL_SIZE_F * 4.0f + myR;
	const Real lookAhead = PATHFIND_CELL_SIZE_F * (Real)CROWD_LOOKAHEAD_CELLS + myR;

	PartitionFilterRelationship		fRel( self, PartitionFilterRelationship::ALLOW_ALLIES );
	PartitionFilterAlive					fAlive;
	PartitionFilterSameMapStatus	fMap( self );
	PartitionFilter *filters[] = { &fRel, &fAlive, &fMap, NULL };
	// a foot soldier reads nobody: he has no lane to hold and nothing on the road is his traffic
	SimpleObjectIterator *iter = foot ? NULL
		: ThePartitionManager->iterateObjectsInRange( self, scanRange, FROM_CENTER_2D, filters );
	MemoryPoolObjectHolder hold( iter );

	Real sep = 0.0f;					// how far sideways the crowd is pushing us
	Object *blocker = NULL;		// nearest thing directly in the way
	Real blockerFwd = 0.0f;
	Real blockerGap = 0.0f;
	Real blockerSpeed = 0.0f;
	Bool blockerMoving = FALSE;
	Bool giveWay = FALSE;
	Real giveWayLat = 0.0f;
	Int rank = 0;							// how many held-up neighbours are ahead of us in the queue
	Bool touching = FALSE;		// somebody's body is inside ours right now
	Bool crossing = FALSE;		// somebody outside our lane will reach us if we both keep going
	Object *joiner = NULL;		// somebody coming in from the side who will cross our line
	Real joinerSide = 0.0f;
	Real joinerR = 0.0f;
	Real joinerWhen = 1.0e9f;

	/* Where the traffic in front of us sits across the road, which is the question a pass has to ask
		 and used to not.  A pass aimed a body and a half clear of the unit directly ahead is aimed at
		 whatever is standing beside that unit, and in a pack six wide every such slot is taken: the
		 unit picks one, gets shoved back out of it by the collision push, and queues in the middle of
		 its own group instead of going round the outside of it. */
	enum { CROWD_NEAR_MAX = 16 };
	Real nearLat[CROWD_NEAR_MAX];		// each neighbour's line across the road
	Real nearR[CROWD_NEAR_MAX];
	Int nearCount = 0;
	Real packLo = 0.0f, packHi = 0.0f;		// the outside edges of the whole pack ahead
	Bool packAny = FALSE;

	PhysicsBehavior *myPhys = self->getPhysics();
	Coord3D myVel;
	myVel.zero();
	if (myPhys != NULL)
		myVel = *myPhys->getVelocity();

	for (Object *o = (iter != NULL) ? iter->first() : NULL; o; o = iter->next())
	{
		if (o == self)
			continue;
		AIUpdateInterface *ai = o->getAI();
		if (ai == NULL || !ai->isDoingGroundMovement())
			continue;

		// infantry is nobody's traffic: see the gate at the top of this function
		if (o->isKindOf( KINDOF_INFANTRY ))
			continue;

		const Coord3D *hp = o->getPosition();
		const Real dx = hp->x - myPos->x;
		const Real dy = hp->y - myPos->y;
		const Real fwd = dx * here.tan.x + dy * here.tan.y;			// along our route
		const Real side = -dx * here.tan.y + dy * here.tan.x;		// across it, left positive
		const Real hisR = o->getGeometryInfo().getBoundingCircleRadius();
		const Real gap = (Real)sqrt( dx * dx + dy * dy ) - myR - hisR;
		const Real comfort = myR + hisR + CROWD_AIR;

		PhysicsBehavior *hisPhys = o->getPhysics();
		const Bool hisMoving = ai->isMoving() && hisPhys != NULL && hisPhys->getVelocityMagnitude() > ConvertRetailPerFrameRate(0.05f);

		if (gap < 0.0f)
			touching = TRUE;

		/* Somebody joining our road from the side, which is the case braking handles worst: he is not
			 in front of us yet, so nothing slows down, and by the time he is, both of us are in the same
			 square.  Moving over for him costs nothing and turns a queue into a zipper.

			 The test is a real closest approach on the two current courses, not a cone.  Anything looser
			 and a column shuffles sideways for every unit driving vaguely alongside it, which costs more
			 speed than the braking it replaces. */
		if (hisMoving && fabs( side ) > (myR + hisR) * 0.5f && hisPhys != NULL)
		{
			const Coord3D *hv = hisPhys->getVelocity();
			const Real hs = (Real)sqrt( hv->x * hv->x + hv->y * hv->y );
			if (hs > ConvertRetailPerFrameRate(0.01f))
			{
				const Real align = (hv->x * here.tan.x + hv->y * here.tan.y) / hs;
				// a merge comes in at an angle: parallel traffic is the stream itself, head-on is not a merge
				if (align > 0.35f && align < 0.8f)
				{
					const Real rvx = hv->x - myVel.x;
					const Real rvy = hv->y - myVel.y;
					const Real rvv = rvx * rvx + rvy * rvy;
					if (rvv > ConvertRetailPerFrameSquared(1.0e-6f))		// a speed squared
					{
						const Real when = -(dx * rvx + dy * rvy) / rvv;			// frames to closest approach
						if (when >= 0.0f && when < (Real)CROWD_MERGE_FRAMES && when < joinerWhen)
						{
							const Real mx = dx + rvx * when;
							const Real my = dy + rvy * when;
							if ((Real)sqrt( mx * mx + my * my ) < myR + hisR + 0.8f && crowdOutranksMe( o, TRUE ))
							{
								joiner = o;
								joinerSide = side;
								joinerR = hisR;
								joinerWhen = when;
							}
						}
					}
				}
			}
		}

		/* Push apart from anybody inside the comfort radius, not only from whoever is exactly
			 abreast.  The abreast test was the whole of the separation rule and it is the one case
			 the collision push already handles: two bodies side by side are touching, and physics
			 sorts that out.  What it missed is the case boids is actually for - a neighbour half a
			 body ahead and half a body over, converging - where nothing is touching yet and a foot
			 of lane now is worth a stop later.  Weighted by how far inside the radius it is, squared,
			 so a distant neighbour is nearly free and a close one dominates. */
		if (gap < comfort && comfort > 0.01f)
		{
			/* How much of "away from him" is sideways, which for a unit directly ahead is none of it.
				 That matters: the lane is the only thing this push can move, so a follower nose to tail
				 with the unit in front has nothing to say about which way to steer, and saying
				 something anyway is a column that snakes. */
			const Real dist = (Real)sqrt( dx * dx + dy * dy );
			Real dir;
			if (dist > 0.01f && fabs( side ) > 0.01f)
				dir = -side / dist;
			else if (fabs( fwd ) < myR + hisR)
				dir = (o->getID() < self->getID()) ? -1.0f : 1.0f;	// exactly abreast; somebody has to pick
			else
				dir = 0.0f;

			Real w = (comfort - ((gap > 0.0f) ? gap : 0.0f)) / comfort;
			sep += dir * w * w * comfort;
		}

		/* Something bigger coming up behind in our lane.  It cannot go round us in the room it has
			 and it will not stop, so the courtesy is ours to extend, and extending it costs us a lane
			 rather than a stop. */
		if (!giveWay && hisMoving && fwd < 0.0f && Crowd_outranks( o, self )
					&& fabs( side ) < myR + hisR + CROWD_AIR)
		{
			const Real away = myR + hisR + CROWD_AIR;
			Real dir;
			if (fabs( side ) > 0.01f)
				dir = (side > 0.0f) ? -1.0f : 1.0f;
			else
				dir = (Real)m_crowdSide;
			/* Clear of *his* line, not of wherever we happen to be.  Stepping aside from our own
				 current lane looks the same for one frame and is not the same thing at all: the lane it
				 produces is the input to the next frame's step, so a unit given way to for a second walks
				 itself out to the edge of the band a body width at a time. */
			giveWayLat = m_corridor->latOf( i, *hp ) + dir * away;
			giveWay = TRUE;
		}

		/* Anything abreast or in front, wherever it sits across the road.  This is the set the pass
			 below is aimed clear of, so it is deliberately wider than the "in our way" test under it:
			 the unit two lanes over is not blocking us and is exactly the one we must not aim at. */
		if (fwd > -myR && fwd < lookAhead + hisR)
		{
			const Real hisLatHere = m_corridor->latOf( i, *hp );
			if (nearCount < CROWD_NEAR_MAX)
			{
				nearLat[nearCount] = hisLatHere;
				nearR[nearCount] = hisR;
				++nearCount;
			}
			const Real lo = hisLatHere - hisR;
			const Real hi = hisLatHere + hisR;
			if (!packAny || lo < packLo) packLo = lo;
			if (!packAny || hi > packHi) packHi = hi;
			packAny = TRUE;
		}

		/* Somebody we are closing on who is not in our lane: a crossing, not a queue.  Time to
			 contact rather than distance, so the neighbour drifting across our nose two bodies away
			 counts and the one sitting at the same distance going the same way does not.

			 This eases us off and nothing more.  Letting a crossing unit become the blocker below was
			 tried on 2026-09-04 and is the reason units stopped dead for no visible reason: every rule
			 under `blocker` reads the blocker's speed *along our own route*, which for something
			 crossing us is about zero, so a car passing across our nose was priced exactly like a
			 wreck sitting in our lane and the brake took us to a standstill.  Crossing traffic is what
			 the merge rule above is for; all that is wanted here is a lift off the throttle. */
		if (hisPhys != NULL && fwd > 0.0f && fabs( side ) >= myR + hisR + 1.0f)
		{
			const Coord3D *hv = hisPhys->getVelocity();
			const Real dist = (Real)sqrt( dx * dx + dy * dy );
			if (dist > 0.01f)
			{
				const Real closing = ((myVel.x - hv->x) * dx + (myVel.y - hv->y) * dy) / dist;
				if (closing > ConvertRetailPerFrameRate(0.05f) && gap < closing * (Real)CROWD_TTC_FRAMES)
					crossing = TRUE;
			}
		}

		if (fwd > 0.0f && fwd < lookAhead + hisR && fabs( side ) < myR + hisR + 1.0f)
		{
			if (blocker == NULL || fwd < blockerFwd)
			{
				blocker = o;
				blockerFwd = fwd;
				blockerGap = gap;
				blockerSpeed = 0.0f;
				blockerMoving = hisMoving;
				if (hisPhys != NULL)
				{
					const Coord3D *v = hisPhys->getVelocity();
					blockerSpeed = v->x * here.tan.x + v->y * here.tan.y;		// his speed our way, not his speed
					if (blockerSpeed < 0.0f)
						blockerSpeed = 0.0f;
				}
			}
		}

		// our place in the queue, which is how far out we fan when it stops moving
		if (gap < comfort * 2.0f && crowdOutranksMe( o, TRUE ))
			++rank;
	}

	//--- the rules, in order -----------------------------------------------------------------------
	// nothing was scanned for a foot soldier, so every rule below stands down on its own; the lane is
	// the one thing that has to be said out loud, and it is the middle of the road
	Real lat = foot ? 0.0f : m_crowdLat;

	/* How wide the group is, decided here and not once at the group's feet.  The old answer came from
		 two probes taken where the group was standing when the order was given, and it was then the
		 group's width for the whole trip: a dozen tanks leaving a base through a gate were handed one
		 lane and drove the next thousand feet in single file across open ground, because nothing asked
		 the question a second time.  So what the group hands out is a place in a queue - idx out of of,
		 sorted across - and the number of lanes is worked out every frame from the band at this unit's
		 own sample.  The road decides, sample by sample: the ranks close up going into a doorway and
		 open out again on the far side, and neither of those is a decision anybody makes.

		 The blocking is the group's, unchanged: whoever was left of somebody stays left of them, and
		 the ones sharing a lane follow each other.  It has to be, or the ranks would renumber every
		 time the road changed width and the group would shuffle sideways for the whole drive.

		 A lane taken to pass somebody or to give way outranks the slot while its hold lasts, or the
		 unit would slide back into the blocker it just pulled out around: the hold is the one thing
		 that says "I am not where I belong on purpose". */
	Int laneFit = 0, laneMine = 0;
	if (!foot && now >= m_crowdHoldFrame && m_crowdLaneOf > 1 && m_crowdLaneSpace > 0.001f)
	{
		/* With a deadband, because the raw count is a floor of a measurement that moves sample to
			 sample.  A band a hair over five lanes wide reads five, four, five, four along a perfectly
			 ordinary stretch of road, and every flip renumbers the whole group: half the units are told
			 to move half a lane sideways, then back, for the length of the road.  Widening therefore
			 wants half a lane of room over the rank it is claiming; narrowing takes effect at once,
			 because when the ground is gone it is gone. */
		const Real span = here.left + here.right;
		Int want = Crowd_laneCount( span, m_crowdLaneSpace, m_crowdLaneOf );

		if (m_crowdFit <= 0)
			m_crowdFit = want;
		else if (want < m_crowdFit)
			m_crowdFit = want;
		else if (want > m_crowdFit && span >= ((Real)(want - 1) + 0.5f) * m_crowdLaneSpace)
			m_crowdFit = want;

		laneFit = m_crowdFit;
		laneMine = (m_crowdLaneIdx * laneFit) / m_crowdLaneOf;
		const Real bias = (here.left - here.right) * 0.5f;		// the middle of the ground, not of the route
		lat = bias + ((Real)laneMine - (Real)(laneFit - 1) * 0.5f) * m_crowdLaneSpace;
	}
	Real cap = speed;
	Bool queued = FALSE;
	Bool merged = FALSE;

	if (giveWay && !pressing)
	{
		lat = giveWayLat;
		m_crowdHoldFrame = now + CROWD_HOLD_FRAMES;
	}

	/* Make room for the joiner rather than braking for him, and only for one we would have had to
		 brake for anyway - crowdOutranksMe already asked that question.  A unit that is itself getting
		 nowhere extends no courtesies: it has none to spare. */
	if (joiner != NULL && !pressing)
	{
		const Real shift = myR + joinerR + 0.5f;
		const Real want = lat - ((joinerSide > 0.0f) ? shift : -shift);
		if (fabs( m_corridor->clampLat( i, want ) - want ) < 0.5f)
		{
			lat = want;
			m_crowdHoldFrame = now + CROWD_HOLD_FRAMES;
			merged = TRUE;
		}
	}

	/* Passing is tried whether or not this unit is getting anywhere; only the braking and the
		 courtesies stand down when it is not.  Standing the whole block down under `pressing` was
		 the reason a held-up unit drove into the back of whatever was in front of it and stayed
		 there: at ten frames of no progress it stopped looking for a way round, which is precisely
		 the moment it needs one.  Nothing here costs speed - a pass is a lane, not a stop. */
	if (blocker != NULL)
	{
		if (!crowdOutranksMe( blocker, TRUE ))
		{
			// we have right of way; he is the one who has to move, and we only avoid rear-ending him
			if (blockerMoving && blockerGap < myR && blockerSpeed < cap && !pressing)
				cap = blockerSpeed;
		}
		else
		{
			const Real hisR = blocker->getGeometryInfo().getBoundingCircleRadius();
			const Real hisLat = m_corridor->latOf( i, *blocker->getPosition() );

			/* Pass on the outside of a bend.  The inside is where the road runs out, and a unit that
				 dives up the inside of a turn to get past somebody arrives at the apex with a wall on
				 one side and the unit it just passed on the other. */
			const Real curv = m_corridor->curvature( i );
			Int first = (fabs( curv ) > 0.08f) ? ((curv > 0.0f) ? -1 : 1) : m_crowdSide;

			/* Go round rather than sit behind, and mean it.  Two gates used to send a unit to the back
				 of a queue that a foot of road either side would have let it out of.

				 The first was the lane hold.  It is there so a lane cannot flap, and a unit that gave way
				 to somebody a second ago is exactly the unit now stuck behind the next one along - the
				 hold was answering "do not change your mind" to a question nobody asked twice.  Once a
				 unit has been queueing for a third of a second, the hold does not get a vote.

				 The second was the clearance.  Six units of air beside the blocker is what a comfortable
				 pass wants, and a road that has five is not a road you queue on: the tight figure is a
				 body and a half of air, which is still a pass and is still wider than the collision push
				 that would otherwise decide it.  Full clearance is tried on both sides before the tight
				 one is tried on either, so the comfortable pass still wins wherever there is room.

				 Between those two comes going round the outside of the whole pack, and the first pass
				 over the candidates takes one only if no neighbour is already sitting on it.  Without
				 that test the road is the only thing consulted, so in a group six abreast the clear slot
				 beside the blocker is another tank and the pass is a swap of positions inside the same
				 knot.  With one unit in front the outside of the pack and the tight pass beside him are
				 the same line, so nothing changes for the ordinary overtake; it is the pack that goes
				 wide.

				 Then the same candidates again with the occupancy test off: refusing every occupied line
				 sounds right and means a unit with nowhere clean to go queues instead of moving into a
				 gap that is about to open.

				 The whole of it - the pack candidates and the occupancy test together - was worth
				 nothing at all while the group was one lane wide, and measured on its own then it cost
				 stuck units.  It pays once the group is as wide as the road: taking it back out again
				 costs 5065.6 blocked unit-frames a match against 4963.8 with it in, over 38 seeds, and
				 twenty-three of those seeds do not notice either way.  It is the pack that goes wide. */
			Bool took = FALSE;
			const Bool retry = m_crowdQueued > CROWD_PASS_RETRY;
			if (now >= m_crowdHoldFrame || retry)
			{
				const Real clearShift = myR + hisR + CROWD_PASS_CLEAR;
				const Real tightShift = myR + hisR + CROWD_PASS_TIGHT;
				const Real outside = myR + CROWD_PASS_TIGHT;

				Real cands[6];
				Int nCand = 0;
				cands[nCand++] = hisLat + (Real)first * clearShift;
				cands[nCand++] = hisLat - (Real)first * clearShift;
				if (packAny)
				{
					cands[nCand++] = (first > 0) ? (packHi + outside) : (packLo - outside);
					cands[nCand++] = (first > 0) ? (packLo - outside) : (packHi + outside);
				}
				cands[nCand++] = hisLat + (Real)first * tightShift;
				cands[nCand++] = hisLat - (Real)first * tightShift;

				for (Int pass = 0; pass < 2 && !took; pass++)
				{
					for (Int c = 0; c < nCand && !took; c++)
					{
						const Real want = cands[c];
						if (fabs( m_corridor->clampLat( i, want ) - want ) >= 0.5f)
							continue;					// the road does not go there

						if (pass == 0)
						{
							Bool taken = FALSE;
							for (Int n = 0; n < nearCount && !taken; n++)
							{
								if ((Real)fabs( nearLat[n] - want ) < myR + nearR[n])
									taken = TRUE;	// somebody is already in it
							}
							if (taken)
								continue;
						}

						lat = want;
						m_crowdSide = (want >= hisLat) ? 1 : -1;
						m_crowdHoldFrame = now + CROWD_HOLD_FRAMES;
						took = TRUE;
					}
				}
			}

			if (!took)
			{
				queued = TRUE;

				/* Brake behind a unit that is going somewhere, and never behind one that is not.
					 A parked ally on the route is not traffic, it is an obstacle, and the engine already
					 knows what to do about obstacles: drive into it, count the blocked frames, repath.
					 Braking short of it instead means the collision never happens, m_blockedFrames never
					 rises, and every piece of retail's stuck machinery sits idle while the column dies
					 politely a metre behind a tank that is never going to move.  That one line was worth
					 16593 blocked unit-frames against a baseline of 507. */
				/* And then only when we are actually going to hit him.  Braking by distance slows the
					 whole march: a unit ten units behind traffic moving at its own speed is not catching
					 anybody up, and pricing that gap costs 60% of the column's speed for nothing.  Closing
					 speed and the time it leaves is the only thing worth reading. */
				/* Aimed at touching him, not at a gap short of him.  Twelve units of air behind the
					 blocker, with a vehicle's throttle then coming back over a second instead of half
					 (the release filter below), was tried once EA's treads and wheels were back, because
					 they stop in a frame and the tank behind nosed into the tail in front.  It did cut
					 the touching: blocked unit-frames over four towncross seeds 13218 with it, 20573
					 without.  But every queue that had to start again behind a stopped tank paid for it,
					 and a bridge is nothing but such a queue: at the same vehicle speed the last of twenty
					 Crusaders over the Kandahar bridge on Golden Oasis came in 7.3 s later on seed 1 (36.6
					 against 29.3 s), the last of the towncross column 9 s later, and the Forgotten Forest
					 trailer column's last Crusader 17 s later. */
				if (blockerMoving && !pressing)
				{
					const Real want = Crowd_brakeSpeed( speed, blockerSpeed, blockerGap, CROWD_BRAKE_FRAMES );
					if (want < cap)
						cap = want;
				}
			}
		}
	}

	if (queued)
		++m_crowdQueued;
	else if (m_crowdQueued > 0)
		--m_crowdQueued;

	/* Queued behind something that is not going anywhere, for the best part of a second, with no
		 way round it.  Everything above has already been tried by now - both sides of the blocker,
		 the outside of the whole pack, the tight pass - so the route itself is the problem, and the
		 sandbox's answer is the one taken here: ask for another one.  It is cheap because it is rare
		 (once every three seconds per unit at the very most) and it is the difference between a
		 column that goes round a wreck and a column that parks behind it. */
	if (m_crowdQueued > CROWD_REPATH_QUEUE && blocker != NULL && !blockerMoving
				&& now >= m_rescueCool && Crowd_remaining( self ) > PATHFIND_CELL_SIZE_F * 3.0f)
	{
		crowdRepath();
	}

	/* Fanning out is only worth anything while stopped.  Doing it all the time is a formation, and
		 a formation held across a map is what drives a group into every obstacle sideways-on; the
		 sandbox spreads out at the back of a jam and closes up again the moment it clears. */
	if (m_crowdQueued > CROWD_FAN_FRAMES && !pressing)
	{
		/* Two bodies off the line is a wide road.  Multiplying by the whole queue rank is how the
			 eighth unit in a jam ends up eighty units into the scenery, still politely queueing. */
		Int step = rank + 1;
		if (step > 2) step = 2;
		const Real target = (Real)m_crowdSide * (2.0f * myR + CROWD_PASS_CLEAR) * (Real)step;
		if (target > lat + 0.1f)
			lat += CROWD_FAN_RATE;
		else if (target < lat - 0.1f)
			lat -= CROWD_FAN_RATE;
	}

	/* Separation goes into the lane and stays there.  Steering with it frame by frame and leaving
		 the lane where it was reads better on paper - a shove is not a decision - and measures worse:
		 3312 blocked unit-frames against 1236 over the same eight seeds.  A shove that is forgotten
		 has to be paid again every frame, and two units abreast in a narrow band spend the whole
		 drive rediscovering each other. */
	/* Through a filter on the way in, though.  The raw push is the sum over whoever happens to be
		 inside the comfort radius this frame, and that set changes every frame: one neighbour drifting
		 in and out of range flips the push by a body width and back again, and the lane - and with it
		 the point the unit is aiming at - shimmers. */
	m_crowdSepSmooth += (sep - m_crowdSepSmooth) * CROWD_SEP_FILTER;
	sep = m_crowdSepSmooth;
	if (sep > CROWD_SEP_STEP) sep = CROWD_SEP_STEP;
	if (sep < -CROWD_SEP_STEP) sep = -CROWD_SEP_STEP;
	lat += ConvertRetailPerFrameRate(sep);		// it accumulates in the lane frame after frame

	/* Everything above chose a lane; this is the only place the unit is allowed to move into one,
		 and never faster than it drives.  Giving way and passing both name a lane a full body width
		 away, and taking it in one frame swings the aim point twenty-odd feet sideways two cells in
		 front of the tracks - which is a turn no tank can make, so the unit stops and rotates on the
		 spot, and by the time it is facing the new lane the rule that asked for it has moved on.  The
		 spinning and the rocking back and forth are both this.  A quarter of forward speed sideways
		 is about twenty degrees of steering, which a tank takes without stopping. */
	const Real laneRate = (speed * 0.25f > CROWD_LANE_RATE_MIN) ? speed * 0.25f : CROWD_LANE_RATE_MIN;
	Real move = m_corridor->clampLat( i, lat ) - m_crowdLat;
	if (move > laneRate) move = laneRate;
	if (move < -laneRate) move = -laneRate;
	m_crowdLat = m_corridor->clampLat( i, m_crowdLat + move );

	/* The gate rule is deliberately not here.  The sandbox holds a unit in the open in front of a
		 one-body-wide doorway whose far side is plugged, so the column jams outside the doorway
		 rather than in it, and that was ported on 2026-09-04 and taken straight back out on the same
		 day.  Two things were wrong with it in this engine and only the first is fixable.  It counted
		 a parked ally as a plug, and units that have arrived stand around near narrow ground all the
		 time, so ordinary traffic was being held for units that were never going to move.  Worse, the
		 hold is a stop, a stop makes m_crowdStuck climb, ten frames of that sets `pressing`, and
		 `pressing` turns the rule off - so the unit lurched forward, stopped, lurched forward, at
		 about three times a second.  A rule whose own failure mode is a stutter has to be measured
		 before it goes in, not after, and this one had never been measured on its own. */

	/* Somebody is going to cross in front of us: lift off, do not stop.  See the scan above for why
		 this is a cap of its own rather than another blocker. */
	if (crossing)
	{
		const Real ease = speed * 0.6f;
		if (ease < cap)
			cap = ease;
	}

	/* No easing off for a bend.  There was a rule here that cut the speed to as little as 55% wherever
		 the route turned within four samples, and the corners of a pathfinder route are everywhere: a
		 quarter of all crowd frames on the choke probe were under it, at an average of two thirds of
		 full speed, and a unit with the road to itself ran at 0.92.  The locomotor already slows for a
		 turn it cannot make.  Taking the rule out brought the last of 20 Crusaders in after 2136 frames
		 instead of 2581, with blocked unit-frames 3965 against 5815 and wedged 2439 against 3890. */

	//--- and finally, the two numbers the locomotor takes ------------------------------------------
	/* How far ahead to steer.  The distance is the old one, two cells and a body; what changed is
		 where it is measured from.  Taking the point at a sample index quantises it: the aim jumped a
		 whole cell forward every time the unit crossed a sample boundary, and on anything but a
		 straight the direction handed to the locomotor stepped with it.  It runs off the unit's own
		 unquantised distance along the route now, and the point is taken between samples, so it slides.

		 Making the distance itself a travel time was tried and reverted.  It cures the same wobble and
		 costs four times the stuck units: on forty maps, 4667 blocked unit-frames a match and 1.4 stuck
		 became 5159 and 5.4, and clamping the horizon where the route bends recovered none of it (29 of
		 39 seeds came back bit-identical).  A point fifty feet up the road is measured against ground
		 fifty feet up the road, and the narrow bit in between is not consulted by anybody.  The chassis
		 difference is dealt with in the aim filter below instead, where being wrong only costs lag. */
	const Real myAlong = m_corridor->alongOf( i, *myPos );
	const Real routeLen = m_corridor->length();

	Real wantAlong = myAlong + lookAhead;
	if (wantAlong > routeLen) wantAlong = routeLen;

	/* The point has to be in front of the unit, and being in front along the route is not the same
		 thing.  A unit shoved sideways out of a queue, or one carried past its own lookahead through a
		 corner, gets handed a point behind its own tracks, and the locomotor turns round and drives at
		 it: that is the rocking back and forth, and at a corner, where the route is already round the
		 bend, it is the rotating on the spot.  Walk forward until the point is ahead. */
	for (;;)
	{
		Real outLat = m_crowdLat;
		const Real leftToRun = routeLen - wantAlong;
		if (leftToRun < CROWD_TAPER_DIST)
			outLat *= leftToRun / CROWD_TAPER_DIST;	// the band closes on the destination, so the group arrives together

		/* Against the narrowest ground between here and there, not against the ground at either end.
			 The unit drives the straight line to this point, and a band that is wide where it is
			 standing and wide where it is aiming can be a body's width in the middle: that line is
			 then through the corner of the building the route went round, and the unit arrives at it
			 sideways and stops.  This is what "they get caught on obstacles" looked like from inside
			 the code. */
		m_corridor->pointAt( wantAlong, m_corridor->clampLatNarrowest( myAlong, wantAlong, outLat ), &goalPos );

		const Real ahead = (goalPos.x - myPos->x) * here.tan.x + (goalPos.y - myPos->y) * here.tan.y;
		if (ahead >= myR || wantAlong >= routeLen)
			break;

		wantAlong += PATHFIND_CELL_SIZE_F;
		if (wantAlong > routeLen) wantAlong = routeLen;
	}

	/* ---- and the aim goes through a filter of its own ----
		 Every rule above moves the point a little, the sample the point is taken from hops forward a
		 cell at a time, and the band's own width wobbles: the direction handed to the locomotor is
		 never still, and a locomotor steered at a direction that is never still is a metronome.  So
		 the direction is low-passed and small errors are ignored outright.

		 Only while cruising.  In a jam, behind somebody, giving way, moving over, or when the route
		 genuinely turns hard, the filter opens right up - lag costs more than twitch the moment the
		 unit is actually manoeuvring, and a smoothed answer to "there is a tank in front of you" is
		 the wrong kind of calm. */
	const Real aimDx = goalPos.x - myPos->x;
	const Real aimDy = goalPos.y - myPos->y;
	const Real aimDist = (Real)sqrt( aimDx * aimDx + aimDy * aimDy );
	if (aimDist > 0.01f)
	{
		const Real wantAim = ATan2( aimDy, aimDx );		// the table, not the runtime: this decides a position
		if (!m_crowdAimValid)
		{
			m_crowdAim = wantAim;
			m_crowdAimValid = TRUE;
		}

		const Real err = normalizeAngle( wantAim - m_crowdAim );
		const Bool urgent = pressing || touching || queued || giveWay || merged
												|| (blocker != NULL && blockerGap < myR)
												|| fabs( err ) > 1.0f;

		/* One gain for every chassis, which is not obviously right and is what measured best.  Damping
			 the cruising gain for fast vehicles - the same fraction of the aim distance they eat in half
			 a second - was tried against the sliding steering point below and cost 5172 blocked
			 unit-frames a match and 7.5 units left stuck, against 4918 and 2.0 without it.  Lag on the
			 wheel and a point further up the road fail the same way in the end: both answer where the
			 unit was a moment ago.  The sliding point cured the shake on its own. */
		m_crowdAim = normalizeAngle( m_crowdAim + err * (urgent ? CROWD_AIM_URGENT : CROWD_AIM_CRUISE) );

		if (!urgent && fabs( normalizeAngle( m_crowdAim - self->getOrientation() ) ) < CROWD_AIM_DEAD)
			m_crowdAim = self->getOrientation();		// two degrees is not worth a steering input

		goalPos.x = myPos->x + Cos( m_crowdAim ) * aimDist;
		goalPos.y = myPos->y + Sin( m_crowdAim ) * aimDist;
	}

	/* (G310) A wall that stands across the lanes, its end beside the route, is a cell wide, and the band's smoothed widths pass it over: the
		 lane led a bike against it, again and again.  Where a wall is between it and its lane's point, it drives on its route. */
	if (goesUpNoWall() && self->getLayer() == LAYER_GROUND && TheAI->pathfinder()->overWall( myPos, &goalPos ))
	{
		goalPos = routeGoal;
		m_crowdAim = ATan2( goalPos.y - myPos->y, goalPos.x - myPos->x );
	}

	goalPos.z = TheTerrainLogic->getGroundHeight( goalPos.x, goalPos.y );

	/* Brake now, come off the brake slowly.  Everything above decides the cap from one frame's worth
		 of neighbours, and that answer is not steady: the blocker slips out of the lookahead cone for
		 a frame, or drifts a foot sideways past the lane test, and the cap goes from his speed to ours
		 and back.  The unit lunges and brakes several times a second, the unit behind reads that speed
		 and does the same harder, and the whole column shunts.  The lane, the sideways push and the
		 aim are all filtered for exactly this reason; the throttle was the one number still handed to
		 the locomotor raw. */
	if (!m_crowdCapValid)
	{
		m_crowdCap = cap;
		m_crowdCapValid = TRUE;
	}
	else
	{
		m_crowdCap = Crowd_releaseCap( m_crowdCap, cap, CROWD_RELEASE_FILTER );
	}

	if (m_crowdCap < speed)
		speed = m_crowdCap;

	if (TheGlobalData->m_showLanes && (now % LOGICFRAMES_PER_SECOND) == 0)
	{
		const char *mode = pressing ? "press" : (giveWay ? "yield" : (merged ? "merge"
											 : (queued ? "brake" : (blocker != NULL ? "pass" : "free"))));
		DEBUG_LOG(("SHOWLANES crowd: unit %d %s sample %d lat %.1f band %.1f/%.1f lane %d/%d of %d queued %d stuck %d rank %d speed %.2f cross %d vel %.2f\n",
			self->getID(), mode, i, m_crowdLat, here.left, here.right, laneMine, laneFit, m_crowdLaneOf,
			m_crowdQueued, m_noProgress, rank, speed, crossing ? 1 : 0,
			myPhys != NULL ? myPhys->getVelocityMagnitude() : 0.0f));
	}
}

//-------------------------------------------------------------------------------------------------
/**
 * This is used by the internal move to state to indicate that a move started.
 */
void AIUpdateInterface::friend_startingMove(void) 
{
	m_movementComplete = FALSE; // we aren't finished moving.
	m_isMoving = TRUE;
	m_blockedFrames = 0;
	m_isBlockedAndStuck = FALSE;
}

//-------------------------------------------------------------------------------------------------
/**
 * This is used by the internal move to state to indicate that a move completed.
 */
void AIUpdateInterface::friend_endingMove()
{
	m_movementComplete = TRUE;
	m_isMoving = FALSE;
}

//-------------------------------------------------------------------------------------------------
/**
 * This is used by the jetai to set a specific path.
 */
void AIUpdateInterface::friend_setPath(Path *path)
{
	destroyPath();
	m_path = path;
}

//-------------------------------------------------------------------------------------------------
/**
 * This is used by the guard tunnel network state to set a target object.
 */
void AIUpdateInterface::friend_setGoalObject(Object *obj)
{
	Bool locked = getStateMachine()->isLocked();
	getStateMachine()->unlock();
	getStateMachine()->setGoalObject(obj);
	if (locked) {
		getStateMachine()->lock("Friend_setGlobalObject re-locking");
	}
}

//-------------------------------------------------------------------------------------------------
/** Is there a path at all that exists from us to the destination location */
//-------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::isPathAvailable( const Coord3D *destination ) const
{
	
	// sanity
	if( destination == NULL )
		return FALSE;

	const Coord3D *myPos = getObject()->getPosition();

	return TheAI->pathfinder()->clientSafeQuickDoesPathExist( m_locomotorSet, myPos, destination );

}  // end isPathAvailable

//-------------------------------------------------------------------------------------------------
/** Is there a path (computed using the less accurate but quick method )
	* at all that exists from us to the destination location */
//-------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::isQuickPathAvailable( const Coord3D *destination ) const
{
	
	// sanity
	if( destination == NULL )
		return FALSE;

	const Coord3D *myPos = getObject()->getPosition();

	return TheAI->pathfinder()->clientSafeQuickDoesPathExistForUI( m_locomotorSet, myPos, destination );

}  // end isQuickPathAvailable




//-------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::isValidLocomotorPosition(const Coord3D* pos) const
{
	return TheAI->pathfinder()->validMovementPosition( getObject()->getCrusherLevel()>0, getObject()->getLayer(), m_locomotorSet, pos );
}

static const Real JET_TAXI_NODE_REACHED_DIST = 0.01f;	///< a taxiing jet this close short of a route node has passed it

//-------------------------------------------------------------------------------------------------
DECLARE_PERF_TIMER(doLocomotor)
/**
 * Compute drive forces
 */
/* (G163, rules generation 49) Of a unit's turn the step of its driving was what cost most and concerned nobody else: turn, throttle
	 and brake are worked out from the point it steers for, the ground under it and the unit itself, and written to it.  The
	 logic's helpers step every unit's physics right after the last unit's turn (G139), so the helper that is about to move this
	 one makes the step of its driving first, with the unit's memory fetched for both.  What is worked out here before it - the
	 route, the crowd, the rescue of a stuck unit - looks at others and stays on the logic thread. */
Bool AIUpdateInterface::drivesWithPhysics( void ) const
{
	if( m_curLocomotor == NULL || TheGameLogic->getRulesGeneration() < RULES_GENERATION_G163 || !m_curLocomotor->stepsAlone()
			|| TheGameLogic->hasPhysicsRun() )		// a new object's turn may come after it: that one drives at once
		return FALSE;
	if( m_locomotorGoalType != POSITION_EXPLICIT && ( m_locomotorGoalType != POSITION_ON_PATH || m_path == NULL ) )
		return FALSE;
	const Object *obj = getObject();
	if( obj->isKindOf( KINDOF_AIRCRAFT ) || obj->isKindOf( KINDOF_PROJECTILE ) || isAiInDeadState()
			|| obj->getContainedBy() != NULL || obj->isDisabledByType( DISABLED_HELD ) )
		return FALSE;
	// its physics runs on this tick, on a helper: one that lies still is woken by the step itself, as ever
	static const NameKeyType s_physics = NAMEKEY( "PhysicsBehavior" );
	const PhysicsBehavior *physics = obj->getPhysics();
	return physics != NULL && physics->friend_getNextCallFrame() <= TheGameLogic->getFrame() && physics->getModuleNameKey() == s_physics;
}

#ifdef DEBUG_LOGGING
UnsignedInt TheDriveStepsPutOff = 0;		// logging only (PHYSICS ON HELPERS)
#endif

UpdateSleepTime AIUpdateInterface::driveLater( const Coord3D &goal, Real onPathDist, Real speed, Bool blocked, Real bendDist, Real bendCos )
{
#ifdef DEBUG_LOGGING
	++TheDriveStepsPutOff;
#endif
	m_driveStepFrame = TheGameLogic->getFrame();
	m_driveGoal = goal;
	m_driveDist = onPathDist;
	m_driveSpeed = speed;
	m_driveBendDist = bendDist;
	m_driveBendCos = bendCos;
	m_driveBlocked = blocked;
	m_doFinalPosition = FALSE;
	s_lastLocoWhy = m_locomotorGoalType == POSITION_ON_PATH ? LOCO_WHY_GOAL_ON_PATH : LOCO_WHY_GOAL_EXPLICIT;
	return UPDATE_SLEEP_NONE;		// as every unit with somewhere to go
}

/** On one of the logic's helpers: writes this unit, its locomotor and its physics alone.  The moves it makes tell nobody. */
UnsignedInt AIUpdateInterface::makeDriveStep( void )
{
	m_driveStepFrame = DRIVE_STEP_NONE;
	Object *obj = getObject();
	PhysicsBehavior *physics = obj->getPhysics();
	// what another's turn has made of it since: picked up, or with another way of moving
	if( m_curLocomotor == NULL || !m_curLocomotor->stepsAlone() || physics == NULL || obj->getContainedBy() != NULL
			|| obj->isDisabledByType( DISABLED_HELD ) )
		return 0;

	const Bool wasUntold = Object::friend_moveUntold( TRUE );
	physics->drivesOnHelper( TRUE );
	m_curLocomotor->setPhysicsOptions( obj );
	Bool blocked = m_driveBlocked;
	m_curLocomotor->locoUpdate_moveTowardsPosition( obj, m_driveGoal, m_driveDist, m_driveSpeed, &blocked, NULL, FALSE, m_driveBendDist, m_driveBendCos );
	physics->drivesOnHelper( FALSE );
	Object::friend_moveUntold( wasUntold );

	// and what doLocomotor ends with
	if( !blocked && m_blockedFrames > 1 && !m_repathAsked )
		m_blockedFrames = 1;
	m_repathAsked = FALSE;
	m_curMaxBlockedSpeed = FAST_AS_POSSIBLE;
	const Bool airborne = obj->getHeightAboveTerrain() > m_curLocomotor->getAirborneTargetingHeight();
	return airborne != obj->testStatus( OBJECT_STATUS_AIRBORNE_TARGET ) ? MoveLeft::AIRBORNE : 0;
}

UpdateSleepTime AIUpdateInterface::doLocomotor( void )
{
	USE_PERF_TIMER(doLocomotor)

	if (getObject()->isKindOf(KINDOF_IMMOBILE))
	{
		s_lastLocoWhy = LOCO_WHY_IMMOBILE;
		return UPDATE_SLEEP_FOREVER;
	}

	chooseGoodLocomotorFromCurrentSet();

	/* (G171, rules generation 50) one whose step is made with its physics is steered by the helpers as well, all of them at once when
		 the last unit's turn is over; what it does to others - warning soldiers, holding its gun on a target - it does here */
	if (TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G164 && drivesWithPhysics())
	{
		warnInfantryAhead();
		updateWithdrawTarget();
		TheGameLogic->steerLater( this );
		s_lastLocoWhy = m_locomotorGoalType == POSITION_ON_PATH ? LOCO_WHY_GOAL_ON_PATH : LOCO_WHY_GOAL_EXPLICIT;
		return UPDATE_SLEEP_NONE;
	}
	return driveOn( NULL );
}

void AIUpdateInterface::describeSteering( char *to, Int room ) const
{
	const PhysicsBehavior *physics = getObject()->getPhysics();
	const Coord3D *vel = physics ? physics->getVelocity() : NULL;
	Real height = 0.0f;
	const Bool kept = getObject()->peekHeightAboveTerrainCache( height );
	snprintf( to, room, "goal %08X %08X %08X dist %08X speed %08X bend %08X %08X blk %d lat %08X aim %08X cap %08X sep %08X side %d hold %u sample %d fit %d q %d "
		"np %d stage %d until %u rank %08X tick %u/%u route %d %08X bump %08X vel %08X %08X %08X kept %d %08X state %u",
		traceBits( m_driveGoal.x ), traceBits( m_driveGoal.y ), traceBits( m_driveGoal.z ), traceBits( m_driveDist ), traceBits( m_driveSpeed ),
		traceBits( m_driveBendDist ), traceBits( m_driveBendCos ), (Int)m_driveBlocked, traceBits( m_crowdLat ), traceBits( m_crowdAim ),
		traceBits( m_crowdCap ), traceBits( m_crowdSepSmooth ), m_crowdSide, m_crowdHoldFrame, m_crowdSample, m_crowdFit, m_crowdQueued,
		m_noProgress, m_rescueStage, m_rescueUntil, traceBits( m_steerRank ), m_driveStepFrame, m_steerRankFrame,
		m_path ? ( m_path->hasCachedPointOnPath() ? 2 : 1 ) : 0, traceBits( m_path && m_path->hasCachedPointOnPath() ? m_path->peekCachedDistToGoal() : 0.0f ),
		traceBits( m_bumpSpeedLimit ), traceBits( vel ? vel->x : 0.0f ), traceBits( vel ? vel->y : 0.0f ), traceBits( vel ? vel->z : 0.0f ),
		(Int)kept, traceBits( height ), m_stateMachine ? (UnsignedInt)m_stateMachine->getCurrentStateID() : 0u );
}

void AIUpdateInterface::noteSteerRank( void )
{
	getObject()->getHeightAboveTerrain();		// kept: every neighbour asks whether it is on the ground
	m_steerRank = crowdRank();
	m_steerRankFrame = TheGameLogic->getFrame();
}

void AIUpdateInterface::steerOnHelper( SteerLeft &left )
{
	left.what = 0;
	left.layer = LAYER_GROUND;
	if( drivesWithPhysics() )		// what the turns after its own have left of it: a new order, a transport, its death
		driveOn( &left );
}

void AIUpdateInterface::seeToSteerLeft( SteerLeft &left )
{
	if( left.what & SteerLeft::TRAFFIC )
	{
		Int radius = 0;
		Bool center = TRUE;
		TheAI->pathfinder()->getRadiusAndCenter( getObject(), radius, center );
		TheAI->pathfinder()->noteTraffic( getObject()->getPosition(), radius );
	}
	if( left.what & SteerLeft::CLAIM )
		TheAI->pathfinder()->claimPathTimingLater( getObject()->getID() );
	if( ( left.what & SteerLeft::RESCUE ) && drivesWithPhysics() )
	{
		left.what = SteerLeft::RESUMED;		// it needs its neighbours to make way: from there on here
		driveOn( &left );
	}
	if( left.what & SteerLeft::LAYER )
		TheAI->pathfinder()->updateLayer( getObject(), (PathfindLayerEnum)left.layer );
}

/// whether stuckRescue will take one of the steps that move others
Bool AIUpdateInterface::rescueNeedsOthers( void ) const
{
	return m_rescueUntil == 0 && AIUpdate_stuckRung( m_noProgress, m_rescueStage ) >= 2 && TheGameLogic->getFrame() >= m_rescueCool
		&& isDoingGroundMovement();
}

UpdateSleepTime AIUpdateInterface::driveOn( SteerLeft *left )
{
	const Bool resumed = left != NULL && ( left->what & SteerLeft::RESUMED ) != 0;		// (G171) all up to the rescue is done
	if (!resumed)
	{
	if (m_headOnSeen)
		++m_headOnFrames;
	else
		m_headOnFrames = 0;
	m_headOnSeen = FALSE;

	if (m_isBlocked)
	{
		++m_blockedFrames;
		// this is the only place a blocked unit is counted once per frame rather than once per
		// collision pair, so it is where the traffic-jam number for the headless run comes from
		Pathfinder::bumpBlockedFrame( m_isBlockedAndStuck );

		/* And it is where the traffic map is written.  A unit that is stopped is the definition of
			 traffic; a unit that is merely slow is not, and neither is a unit parked because it has
			 arrived.  The cell it is standing in gets more expensive for about a second, which is
			 long enough for whoever repaths next to be handed a way round the line instead of a
			 place in it. */
		if (left != NULL)
			left->what |= SteerLeft::TRAFFIC;		// (G171)
		else
		{
			Int trafficRadius = 0;
			Bool trafficCenter = true;
			TheAI->pathfinder()->getRadiusAndCenter(getObject(), trafficRadius, trafficCenter);
			TheAI->pathfinder()->noteTraffic(getObject()->getPosition(), trafficRadius);
		}
	}
	else
	{
		m_blockedFrames = 0;
	}

	/* Re-stamp where this unit expects to be over the next few seconds, once a second, offset by
		 its own id so the whole army does not do it on one frame.  Always from where the unit
		 actually is - a claim made a second ago against a plan that has since been held up is
		 exactly the claim that would send somebody else round a crossing that is no longer there. */
	if (getPath() != NULL)
	{
		UnsignedInt stagger = TheGameLogic->getFrame() + (UnsignedInt)getObject()->getID();
		if ((stagger % PF_CLAIM_REFRESH_FRAMES) == 0)
		{
			// (G155, rules generation 48) written down once the tick is over, before the searches that read it
			if (TheGameLogic->getRulesGeneration() < RULES_GENERATION_G155 || !TheAI->pathfinder()->worksBetweenTicks())
				TheAI->pathfinder()->claimPathTiming(getObject(), getPath());
			else if (left != NULL)
				left->what |= SteerLeft::CLAIM;		// (G171)
			else
				TheAI->pathfinder()->claimPathTimingLater(getObject()->getID());
		}
	}

	/* The lane across the route is taken the first frame the unit drives on a new route, not when
		 the route is built: a path can be handed over several frames ahead of the move actually
		 starting, and the group that ordered it may still be handing out lanes.

		 There is no drift back to the middle.  The first version had one, on the theory that a lane
		 should be a response to traffic and not a permanent kink, and it was the whole reason a
		 group kept collapsing back into single file - it pulled every unit at 0.008 a frame towards
		 the same line.  The taper over the last PF_LANE_TAPER_CELLS closes the band on arrival,
		 which is the only place the spread actually has to go away. */
	if (!m_laneFractionValid && getPath() != NULL)
		seedLaneFraction();

	/* Is this unit getting anywhere, and if not, what is being done about it.  Both run for every
		 unit that is trying to drive somewhere, on every frame, before anything decides where to
		 steer: the answer is what the courtesy rules and the rescue ladder are both hung off. */
	updateProgress();
	if (left != NULL && rescueNeedsOthers())
	{
		left->what |= SteerLeft::RESCUE;		// (G171)
		return UPDATE_SLEEP_NONE;
	}
	}
	stuckRescue();
	if (left == NULL)
		warnInfantryAhead();		// (G25) a vehicle that can run soldiers over warns those close in its lane

	const Bool traceWasBlocked = m_isBlocked;	// -tracemove: the flag is cleared on the next line
	const Coord3D tracePos = *getObject()->getPosition();	// -tracemove: where the last whole frame left it
	m_isBlocked = FALSE;
	const Bool sideStep = m_sideStepSeen;
	const Coord2D sideAway = m_sideStep;
	m_sideStepSeen = FALSE;
	m_sideStep.x = m_sideStep.y = 0.0f;

	Bool blocked = m_blockedFrames > 0;
	Bool requiresConstantCalling = TRUE;	// assume the worst.

	// 2026-12-02: the replay trace's movement detail (above)
	const Bool traceDetail = TheReplayTraceOn && replayTraceLookDetail( (UnsignedInt)getObject()->getID() );
	if( traceDetail )
	{
		const PhysicsBehavior *tracePhysics = getObject()->getPhysics();
		const Coord3D *traceVel = tracePhysics ? tracePhysics->getVelocity() : NULL;
		replayTrace( "DL0 %u type %d state %u pos %08X %08X %08X vel %08X %08X %08X dspeed %08X bf %d side %d %08X %08X loco %d head %08X",
			(UnsignedInt)getObject()->getID(), (Int)m_locomotorGoalType, (UnsignedInt)getStateMachine()->getCurrentStateID(),
			traceBits( tracePos.x ), traceBits( tracePos.y ), traceBits( tracePos.z ),
			traceBits( traceVel ? traceVel->x : 0.0f ), traceBits( traceVel ? traceVel->y : 0.0f ), traceBits( traceVel ? traceVel->z : 0.0f ),
			traceBits( m_desiredSpeed ), m_blockedFrames, (Int)sideStep, traceBits( sideAway.x ), traceBits( sideAway.y ),
			(Int)m_curLocomotorSet, traceBits( getObject()->getOrientation() ) );
		Real cached = 0.0f;
		const Bool cacheValid = getObject()->peekHeightAboveTerrainCache( cached );
		const Coord3D *at = getObject()->getPosition();
		const Real layerZ = TheTerrainLogic->getLayerHeight( at->x, at->y, getObject()->getLayer() );
		replayTrace( "AH %u cache %d %08X fresh %08X layerz %08X layer %d", (UnsignedInt)getObject()->getID(),
			(Int)cacheValid, traceBits( cached ), traceBits( at->z - layerZ ), traceBits( layerZ ), (Int)getObject()->getLayer() );
	}

	const Bool putOff = drivesWithPhysics();		// (G163)
	if (m_curLocomotor)
	{
		if (!putOff)
			m_curLocomotor->setPhysicsOptions(getObject());

		if (isAiInDeadState() && !m_curLocomotor->getLocomotorWorksWhenDead())
		{
			// now it's over, I'm dead, and I haven't done anything that I want,
			// or, I'm still alive, and there's nothing I want to do
		}
		else
		{
			/* A helicopter flies with its nose on what it is shooting at.  That matters for a gun with
				 no turret of its own, or the Comanche's, which has a turn rate of 0 and only fires along
				 the nose: without this a Comanche passing a target never shot at it.  A weapon on a
				 turret that turns needs no help, and neither does a fixed gun whose target a carried
				 turret is already on: a Helix flies where it likes while its gattling cannon tracks. */
			Coord3D faceTargetPos;
			const Coord3D *faceTarget = NULL;
			Bool fighting = FALSE;	// shooting at something, whether or not the nose has to point at it
			if (left == NULL)
				updateWithdrawTarget();
			if (m_curLocomotor->isHelicopter(getObject()))
			{
				Object *target = NULL;
				Bool noseAims;
				WhichTurretType tur = getAimingTurret(&noseAims);
				if (noseAims && tur == TURRET_INVALID)
				{
					target = getCurrentVictim();
				}
				else if (noseAims)
				{
					target = getTurretTargetObject(tur, FALSE);
					if (target == NULL)
						target = getCurrentVictim();
				}
				if (target && !target->isEffectivelyDead())
				{
					fighting = TRUE;
					if (!isCarriedGunOn(target))
					{
						faceTargetPos = *target->getPosition();
						faceTarget = &faceTargetPos;
					}
				}
				else if (!noseAims)
				{
					// a turret with a limited arc: turn the body only as far as brings its target into the arc
					const Real HEADING_POINT_DIST = 100.0f;	// any distance does; the nose is turned to its bearing
					Object *turretTarget = getTurretTargetObject(tur, FALSE);
					if (turretTarget == NULL)
						turretTarget = getCurrentVictim();
					if (turretTarget && !turretTarget->isEffectivelyDead())
					{
						fighting = TRUE;
						Real shortfall = getTurretArcShortfall(tur, ThePartitionManager->getRelativeAngle2D(getObject(), turretTarget->getPosition()));
						if (shortfall != 0.0f)
						{
							Real heading = getObject()->getOrientation() + shortfall;
							faceTargetPos = *getObject()->getPosition();
							faceTargetPos.x += Cos(heading) * HEADING_POINT_DIST;
							faceTargetPos.y += Sin(heading) * HEADING_POINT_DIST;
							faceTarget = &faceTargetPos;
						}
					}
				}
			}

			switch (m_locomotorGoalType)
			{
				case POSITION_EXPLICIT:
					{
						Real speed = m_desiredSpeed;
						Real myMaxSpeed = m_curLocomotor->getMaxSpeedForCondition(getObject()->getBodyModule()->getDamageState());
						if( speed == FAST_AS_POSSIBLE || speed > myMaxSpeed )
							speed = myMaxSpeed;
						if( traceDetail )
							replayTrace( "DLE %u goal %08X %08X %08X speed %08X blk %d", (UnsignedInt)getObject()->getID(),
								traceBits( m_locomotorGoalData.x ), traceBits( m_locomotorGoalData.y ), traceBits( m_locomotorGoalData.z ),
								traceBits( speed ), (Int)blocked );
						if( putOff )
							return driveLater( m_locomotorGoalData, 0.0f, speed, blocked, 0.0f, 1.0f );
						m_curLocomotor->locoUpdate_moveTowardsPosition(getObject(),
							m_locomotorGoalData, 0.0f, speed, &blocked, faceTarget, fighting);
						m_doFinalPosition = FALSE;
					}
					break;

				case POSITION_ON_PATH:
					{	 
						if (!getPath())
						{
							if (m_waitingForPath) 
							{
								s_lastLocoWhy = LOCO_WHY_WAITING_PATH;
								return UPDATE_SLEEP_FOREVER;  // Can't move till we get our path.
							}
							DEBUG_LOG(("Dead %d, obj %s %x\n", isAiInDeadState(), getObject()->getTemplate()->getName().str(), getObject()));
#ifdef STATE_MACHINE_DEBUG
							DEBUG_LOG(("Waiting %d, state %s\n", m_waitingForPath, getStateMachine()->getCurrentStateName().str()));
							m_stateMachine->setDebugOutput(1);
#endif
							DEBUG_CRASH(("must have a path here (doLocomotor)"));
							break;
						}
						Coord3D goalPos;
						Real onPathDistToGoal;
						Real bendDist = 0.0f;
						Real bendCos = 1.0f;
						if (!isDoingGroundMovement())
						{
							// airborne locomotor.  Get the goal and distance direct to the goal, don't consider obstacles.
							// A jet taxiing on its wheels passes a node it stands on, since its last-cell slide
							// (Locomotor::moveTowardsPositionVehicle) puts it exactly there and it would sit there for
							// good, and it plans its stop and its corners from what is left of the route. A tank
							// falling off a bridge or out of a plane keeps EA's flight path.
							Bool taxiingJet = getObject()->isKindOf(KINDOF_AIRCRAFT) && m_curLocomotor->isGroundVehicle(getObject());
							onPathDistToGoal = getPath()->computeFlightDistToGoal(getObject()->getPosition(), goalPos, taxiingJet ? JET_TAXI_NODE_REACHED_DIST : 0.0f);
							if (taxiingJet)
								onPathDistToGoal = getPath()->computeFlightRouteLeft(getObject()->getPosition(), &bendDist, &bendCos);
						} 
						else 
						{
							// Compute the actual goal position along the path to move towards.  Consider
							// obstacles, and follow the intermediate path points.
							ClosestPointOnPathInfo info;
							CRCDEBUG_LOG(("AIUpdateInterface::doLocomotor() - calling computePointOnPath() for %s\n",
								DescribeObject(getObject()).str()));
							getPath()->computePointOnPath(getObject(), m_locomotorSet, *getObject()->getPosition(), info);
							onPathDistToGoal = info.distAlongPath;
							goalPos = info.posOnPath;
							bendDist = info.bendDist;
							bendCos = info.bendCos;
							// layer is a possible bridge in the path.  Check & set the layer if applicable.
							if (left == NULL)
								TheAI->pathfinder()->updateLayer(getObject(), info.layer);
							else if (info.layer != getObject()->getLayer())
							{
								left->layer = info.layer;		// (G171) the map is told of it, after the others have steered
								left->what |= SteerLeft::LAYER;
							}
						}
						// updateProgress and the rescue ladder read this as "where the route sends us";
						// setLocomotorGoalPositionOnPath() zeroes it, so without this they measured
						// against the map's origin corner
						m_locomotorGoalData = goalPos;
						/* (G310) A bike that has come over the edge its route runs along - pushed, or in a turn - cannot go back up: it asks
							 for another way from where it is, and the same again no sooner than a stuck unit does. */
						if (goesUpNoWall() && TheGameLogic->getFrame() >= m_rescueCool
								&& isDoingGroundMovement() && getObject()->getLayer() == LAYER_GROUND
								&& TheAI->pathfinder()->climbsOnWay( getObject()->getPosition(), &goalPos, WALL_AHEAD ))
							crowdRepath();
						if( traceDetail )
							replayTrace( "DL1 %u goal %08X %08X %08X dist %08X bend %08X %08X ground %d", (UnsignedInt)getObject()->getID(),
								traceBits( goalPos.x ), traceBits( goalPos.y ), traceBits( goalPos.z ), traceBits( onPathDistToGoal ),
								traceBits( bendDist ), traceBits( bendCos ), (Int)isDoingGroundMovement() );
				 
						Real speed = m_desiredSpeed;
						Real myMaxSpeed = m_curLocomotor->getMaxSpeedForCondition(getObject()->getBodyModule()->getDamageState());
						if( speed == FAST_AS_POSSIBLE || speed > myMaxSpeed )
							speed = myMaxSpeed;

						if (blocked && speed>m_curMaxBlockedSpeed) 
						{
							speed = m_curMaxBlockedSpeed;
							/* The bump limit used to shrink by 5% every frame of contact and never grow while
								 contact lasted, so once a blocker had stood still for a moment it sat at zero: the
								 tank in front drove off at full speed and the one touching it stayed parked until
								 the bodies came apart, then crept back up from a fifth of its speed. Traced on a
								 Crusader, 17 frames at a limit of 0.000 while the speed it was allowed rose from
								 0.02 to 0.55. It now recovers towards what the blocker allows, the same way it
								 recovers out of contact, and drives at 95% of it so the gap still opens. */
							if (m_bumpSpeedLimit>speed) {
								m_bumpSpeedLimit = speed;
							} else {
								if (m_bumpSpeedLimit<speed*0.2f) {
									m_bumpSpeedLimit = speed*0.2f;
								}
								m_bumpSpeedLimit *= BUMP_RECOVERY;
								if (m_bumpSpeedLimit>speed) {
									m_bumpSpeedLimit = speed;
								}
							}
							speed = m_bumpSpeedLimit * 0.95f;
						} 
						else 
						{
							blocked = FALSE;
							if (m_bumpSpeedLimit<FAST_AS_POSSIBLE) {
								if (m_bumpSpeedLimit<speed*0.2f) {
									m_bumpSpeedLimit = speed*0.2f;
								}
								m_bumpSpeedLimit *= BUMP_RECOVERY;
							}
							if (speed>m_bumpSpeedLimit) {
								speed = m_bumpSpeedLimit;
							}
						}

						/* A unit backing out of somewhere is not following its route this frame, and
							 nothing else may touch the point it is being sent to.  This is the one rung of
							 the rescue ladder that has to steer rather than ask, and it is here rather than
							 inside the crowd model because being wedged is not a crowd problem. */
						if( traceDetail )
							replayTrace( "DL2 %u speed %08X blk %d bump %08X maxblk %08X", (UnsignedInt)getObject()->getID(),
								traceBits( speed ), (Int)blocked, traceBits( m_bumpSpeedLimit ), traceBits( m_curMaxBlockedSpeed ) );
						if (!rescueSteer(goalPos))
						{
							/* The crowd model hangs here, on the two numbers about to be handed to the
								 locomotor.  The point on the route has already been worked out; the crowd model
								 moves it sideways across the width of the road and takes speed off for whatever is
								 in the way.  Ground movement only - an aircraft has no road and no traffic. */
							if (isDoingGroundMovement())
								crowdSteer(goalPos, speed);
							if( traceDetail )
								replayTrace( "DL3 %u goal %08X %08X %08X speed %08X lat %08X fit %d sample %d cap %08X aim %08X sep %08X q %d",
									(UnsignedInt)getObject()->getID(), traceBits( goalPos.x ), traceBits( goalPos.y ), traceBits( goalPos.z ),
									traceBits( speed ), traceBits( m_crowdLat ), m_crowdFit, m_crowdSample, traceBits( m_crowdCap ),
									traceBits( m_crowdAim ), traceBits( m_crowdSepSmooth ), m_crowdQueued );
						}
						else if( traceDetail )
							replayTrace( "DL3r %u goal %08X %08X %08X", (UnsignedInt)getObject()->getID(),
								traceBits( goalPos.x ), traceBits( goalPos.y ), traceBits( goalPos.z ) );

						// a soldier touching a vehicle (processCollision): walk along its side, never into it
						if (sideStep)
						{
							const Real len = sqrtf(sideAway.x*sideAway.x + sideAway.y*sideAway.y);
							const Coord3D *here = getObject()->getPosition();
							Real gx = goalPos.x - here->x;
							Real gy = goalPos.y - here->y;
							const Real dist = sqrtf(gx*gx + gy*gy);
							if (len > 0.01f && dist > 0.01f)
							{
								const Real nx = sideAway.x / len;
								const Real ny = sideAway.y / len;
								const Real into = gx*nx + gy*ny;
								if (into < 0.0f)
								{
									gx -= into*nx;
									gy -= into*ny;
									Real t = sqrtf(gx*gx + gy*gy);
									if (t < 0.1f*dist)
									{
										// dead against the hull: pick a side by ID, the same one every frame
										const Real side = (getObject()->getID() & 1) ? 1.0f : -1.0f;
										gx = -ny*side;
										gy = nx*side;
										t = 1.0f;
									}
									goalPos.x = here->x + gx*dist/t;
									goalPos.y = here->y + gy*dist/t;
								}
								/* and half a step out from it, so a tank coming past moves him over rather than
									 driving through him: with the slide alone a soldier and a tank going the same way
									 overlapped 31% more often than before in squad30.txt, with this 22% less */
								goalPos.x += nx*dist*0.5f;
								goalPos.y += ny*dist*0.5f;
							}
						}

						/* (G25) stepping out of the lane of a vehicle about to run him over (sideStepFrom): sideways, at a
							 right angle to its way, for as long as it takes him to clear it; his route is kept, and when the
							 step is done the route's next point brings him back onto it. */
						if (m_sideStepUntil > TheGameLogic->getFrame() && m_rescueUntil == 0)
						{
							// at the pace he was told to go, not the crowd's: a soldier queueing in a tank's lane steps out too
							Real stepSpeed = m_desiredSpeed;
							if (stepSpeed == FAST_AS_POSSIBLE || stepSpeed > myMaxSpeed)
								stepSpeed = myMaxSpeed;
							if (speed < stepSpeed)
								speed = stepSpeed;
							const Coord3D *here = getObject()->getPosition();
							const Real out = max( 2.0f * SIDESTEP_LANE_MARGIN, speed * (Real)SIDESTEP_LEAD_FRAMES );
							goalPos.x = here->x + m_sideStepDir.x * out;
							goalPos.y = here->y + m_sideStepDir.y * out;
						}

						if( traceDetail )
							replayTrace( "DL4 %u goal %08X %08X %08X dist %08X speed %08X blk %d fight %d face %d", (UnsignedInt)getObject()->getID(),
								traceBits( goalPos.x ), traceBits( goalPos.y ), traceBits( goalPos.z ),
								traceBits( onPathDistToGoal+getPathExtraDistance() ), traceBits( speed ), (Int)blocked, (Int)fighting,
								(Int)( faceTarget != NULL ) );
						if( putOff )
							return driveLater( goalPos, onPathDistToGoal+getPathExtraDistance(), speed, blocked, bendDist, bendCos );
						m_curLocomotor->locoUpdate_moveTowardsPosition(getObject(), goalPos,
							onPathDistToGoal+getPathExtraDistance(), speed, &blocked, faceTarget, fighting, bendDist, bendCos);

						m_doFinalPosition = FALSE;
					}
					break;

				case ANGLE:
					{
						m_curLocomotor->locoUpdate_moveTowardsAngle(getObject(), m_locomotorGoalData.x);
						m_doFinalPosition = FALSE;
					}
					break;

				case NONE:
					{
						if (m_doFinalPosition) 
						{
							Coord3D pos = *getObject()->getPosition();
							Bool onGround = !getObject()->isAboveTerrain() && getObject()->getLayer() == LAYER_GROUND;
							Real dx = m_finalPosition.x - pos.x;
							Real dy = m_finalPosition.y - pos.y;
							Real dSqr = dx*dx+dy*dy;
							const Real DARN_CLOSE = 0.25f;
							if (dSqr < DARN_CLOSE) 
							{
								m_doFinalPosition = FALSE; 
								if (onGround)
									m_finalPosition.z = TheTerrainLogic->getGroundHeight( m_finalPosition.x, m_finalPosition.y );
								else
									m_finalPosition.z = pos.z;
								getObject()->setPosition(&m_finalPosition);
							} 
							else 
							{
								Real dist = sqrtf(dSqr);
								if (dist<1) dist = 1;
								pos.x += 2*PATHFIND_CELL_SIZE_F*dx/(dist*LOGICFRAMES_PER_SECOND);
								pos.y += 2*PATHFIND_CELL_SIZE_F*dy/(dist*LOGICFRAMES_PER_SECOND);
								if (onGround)
									pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
								getObject()->setPosition(&pos);
							}
						}
						requiresConstantCalling = m_curLocomotor->locoUpdate_maintainCurrentPosition(getObject());
					}
					break;
			}
		}
		
		// a repath asked for this frame is carried in m_blockedFrames; clamping it here threw it away
		// before the move state could read it
		if (!blocked && m_blockedFrames>1 && !m_repathAsked)
		{
			m_blockedFrames = 1;
		}
		m_repathAsked = FALSE;

		// After our movement for the frame, update our AirborneTarget flag.
		if(getObject()->getHeightAboveTerrain() > m_curLocomotor->getAirborneTargetingHeight() )
			getObject()->setStatus( MAKE_OBJECT_STATUS_MASK( OBJECT_STATUS_AIRBORNE_TARGET ) );
		else
			getObject()->clearStatus( MAKE_OBJECT_STATUS_MASK( OBJECT_STATUS_AIRBORNE_TARGET ) );

		// before the ceiling is thrown away for the frame - it is the value the trace is about
		AIUpdate_traceMove( getObject(), tracePos, traceWasBlocked, m_blockedFrames,
			m_desiredSpeed,
			m_curLocomotor->getMaxSpeedForCondition(getObject()->getBodyModule()->getDamageState()),
			m_curMaxBlockedSpeed, m_bumpSpeedLimit, isWaitingForPath(), getPath() != NULL,
			m_isBlockedAndStuck );

		m_curMaxBlockedSpeed = FAST_AS_POSSIBLE;
	}

	// (G115a) logging only: why (see AIUpdate_printSleepProbe)
	if (m_curLocomotor == NULL)
		s_lastLocoWhy = LOCO_WHY_NO_LOCOMOTOR;
	else if (m_locomotorGoalType == POSITION_ON_PATH)
		s_lastLocoWhy = LOCO_WHY_GOAL_ON_PATH;
	else if (m_locomotorGoalType == POSITION_EXPLICIT)
		s_lastLocoWhy = LOCO_WHY_GOAL_EXPLICIT;
	else if (m_locomotorGoalType == ANGLE)
		s_lastLocoWhy = LOCO_WHY_GOAL_ANGLE;
	else if (m_doFinalPosition)
		s_lastLocoWhy = LOCO_WHY_FINAL_POSITION;
	else if (m_isBlocked)
		s_lastLocoWhy = LOCO_WHY_BLOCKED;
	else if (requiresConstantCalling)
		s_lastLocoWhy = LOCO_WHY_CONSTANT;
	else
		s_lastLocoWhy = LOCO_WHY_SLEEPS;

	if (m_curLocomotor != NULL
			&& m_locomotorGoalType == NONE
			&& m_doFinalPosition == FALSE
			&& m_isBlocked == FALSE
			&& requiresConstantCalling == FALSE)
	{
		return UPDATE_SLEEP_FOREVER;
	}
	else
	{
		return UPDATE_SLEEP_NONE;
	}

}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::setLocomotorGoalPositionOnPath()
{
	m_locomotorGoalType = POSITION_ON_PATH;
	m_locomotorGoalData.zero();
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::setLocomotorGoalPositionExplicit(const Coord3D& newPos)
{
	m_locomotorGoalType = POSITION_EXPLICIT;
	m_locomotorGoalData = newPos;
#ifdef _DEBUG
if (_isnan(m_locomotorGoalData.x) || _isnan(m_locomotorGoalData.y) || _isnan(m_locomotorGoalData.z))
{
	DEBUG_CRASH(("NAN in setLocomotorGoalPositionExplicit"));
}
#endif
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::setLocomotorGoalOrientation(Real angle)
{
	m_locomotorGoalType = ANGLE;
	m_locomotorGoalData.x = angle;
#ifdef _DEBUG
if (_isnan(m_locomotorGoalData.x) || _isnan(m_locomotorGoalData.y) || _isnan(m_locomotorGoalData.z))
{
	DEBUG_CRASH(("NAN in setLocomotorGoalOrientation"));
}
#endif
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::setLocomotorGoalNone()
{
	m_locomotorGoalType = NONE;
}

//-------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::isDoingGroundMovement(void) const
{
  
  if (getObject()->isDisabledByType( DISABLED_UNMANNED ) 
   && getObject()->isKindOf( KINDOF_PRODUCED_AT_HELIPAD ) )
  {
    return TRUE; // an unmanned helicopter gets grounded, eventually.
  }

	if (m_locomotorSet.getValidSurfaces() == LOCOMOTORSURFACE_AIR) 
	{
		return FALSE;  // air only loco.
	}

	if (m_curLocomotor == NULL) 
	{
		return FALSE;	// No loco, so we aren't moving.
	}

	// Cur loco is air, so not ground.
	if (m_curLocomotor->getLegalSurfaces() & LOCOMOTORSURFACE_AIR) 
	{
		return FALSE; 
	}

	// We are held, so not moving on ground.
	if( getObject()->isDisabledByType( DISABLED_HELD ) ) 
	{
		return FALSE;
	}

	// if we're airborne and "allowed to fall", we are probably deliberately in midair
	// due to rappel or accident...
	const PhysicsBehavior* physics = getObject()->getPhysics();
	if (getObject()->isAboveTerrain() && physics != NULL && physics->getAllowToFall())
	{
		return FALSE;
	}

	// After all exceptions, we must be doing ground movement.
	//DEBUG_ASSERTLOG(getObject()->isSignificantlyAboveTerrain(), ("Object %s is significantly airborne but also doing ground movement. What?\n",getObject()->getTemplate()->getName().str()));
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** Some aircraft (comanche in particular, which hover) shouldn't stack destinations.
Others, like missles, should stack destinations.  AdjustDestination in pathfinder unstacks
destinations, and this routine identifies non-ground units that should unstack. */

Bool AIUpdateInterface::isAircraftThatAdjustsDestination(void) const
{
	if (m_curLocomotor == NULL) 
	{
		return FALSE;	// No loco, so we aren't moving.
	}

	if (m_curLocomotor->getAppearance() == LOCO_HOVER) 
	{
		return TRUE;	// Hover adjusts.
	}
	if (m_curLocomotor->getAppearance() == LOCO_WINGS)
	{
		return TRUE; // wings adjusts.
	}
	if (m_curLocomotor->getAppearance() == LOCO_THRUST)
	{
		return FALSE; // thrust doesn't adjust.
	}

	return FALSE;
}

//-------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::getTreatAsAircraftForLocoDistToGoal() const
{
	Bool treatAsAircraft = !isDoingGroundMovement();
	if (getPathExtraDistance() > PATHFIND_CLOSE_ENOUGH) 
	{
		// We are following a waypoint or other multiple point path, so use the "easy" success criteria.
		treatAsAircraft = TRUE;
	}
	if (m_curLocomotor && m_curLocomotor->getAppearance() == LOCO_HOVER) 
	{
		// Hovercrafts are very sloppy.  So use aircraft tests for distance to goal.  jba.
		treatAsAircraft = TRUE;
	}
	return treatAsAircraft;
}

//-------------------------------------------------------------------------------------------------
Real AIUpdateInterface::getLocomotorDistanceToGoal() 
{
	switch (m_locomotorGoalType)
	{
		case POSITION_EXPLICIT:
			DEBUG_CRASH(("not yet implemented"));
			return 0.0f;

		case POSITION_ON_PATH:
			if (!getPath()) 
			{
				DEBUG_CRASH(("must have a path here (getLocomotorDistanceToGoal)"));
				return 0.0f;
			}
			else if (!m_curLocomotor) 
			{
				//DEBUG_LOG(("no locomotor here, so no dist. (this is ok.)\n"));
				return 0.0f;
			}	
			else if( m_curLocomotor->isCloseEnoughDist3D() || getObject()->isKindOf(KINDOF_PROJECTILE))
			{
				const Object *me = getObject();
				const Coord3D *dest = getGoalPosition();
				if (m_path->getLastNode()) {
					dest = m_path->getLastNode()->getPosition();
				}
				Real distance = ThePartitionManager->getDistanceSquared( me, dest, FROM_CENTER_3D );
				return sqrt( distance );// Other paths return dots of normalized vectors, so one sqrt ain't so bad
			}
			else 
			{
				Coord3D goalPos;
				Bool treatAsAircraft = getTreatAsAircraftForLocoDistToGoal();
				Real dist;
				if (treatAsAircraft) 
				{
					// airborne locomotor.  Get the goal and distance direct to the goal, don't consider obstacles.
					dist =  getPath()->computeFlightDistToGoal(getObject()->getPosition(), goalPos);
				}	else {
					// Ground based locomotor.
					ClosestPointOnPathInfo info;
					CRCDEBUG_LOG(("AIUpdateInterface::getLocomotorDistanceToGoal() - calling computePointOnPath() for object %d\n", getObject()->getID()));
					getPath()->computePointOnPath(getObject(), m_locomotorSet, *getObject()->getPosition(), info);
					goalPos = info.posOnPath;	 
					dist = info.distAlongPath;
				}
				if (m_path->getLastNode()) {
					goalPos = *m_path->getLastNode()->getPosition();
				}
				// We are trying to get to goal.  So, 
				// If the actual distance is farther, then use the actual distance so we get there.
				Real dx = goalPos.x - getObject()->getPosition()->x;
				Real dy = goalPos.y - getObject()->getPosition()->y;
				Real distSqr = dx*dx + dy*dy;
				
				if (treatAsAircraft) 
				{
					if (sqr(dist) > distSqr) 
					{
						return sqrt(distSqr);
					}
					else
					{
						return dist; 
					}
				}

				if (dist<PATHFIND_CELL_SIZE_F || sqr(dist) < distSqr)
					return sqrtf(distSqr);
				else
					return dist;			 

			}

		case ANGLE:
		case NONE:
			// If it isn't a positional goal, we are there already.
			return 0.0f;
	}

	return 0.0f;
}
 

/**
 * Catch up with the rest of the team.
 */
void AIUpdateInterface::joinTeam( void )
{
	// the dead don't listen very well
	if (isAiInDeadState())
		return;

	if (getObject()->isMobile() == FALSE)
		return;

	chooseLocomotorSet(LOCOMOTORSET_NORMAL);
	getStateMachine()->clear();
	getStateMachine()->setGoalWaypoint(NULL);
	Object *obj = getObject();
	Object *other = NULL;
	Team *team = obj->getTeam();
	for (DLINK_ITERATOR<Object> iter = team->iterate_TeamMemberList(); !iter.done(); iter.advance())
	{
		Object *anObj = iter.cur();
		if (!anObj) 
		{
			continue;
		}
		if (obj == anObj) 
		{
			// it's us.
			continue;
		}	
		else if (anObj->getAI()) 
		{
			if( !anObj->isDisabledByType( DISABLED_HELD ) ) 
			{
				other = anObj;
				break;
			}
		}
	}
	if (other) {
		AIUpdateInterface* ai = other->getAI();
		if (ai->isIdle()) {
			aiMoveToPosition(other->getPosition(), CMD_FROM_AI);
			return;
		}
		if (ai->getGoalObject()) {
			getStateMachine()->setGoalObject(ai->getGoalObject());
		} else {
			getStateMachine()->setGoalPosition(ai->getGoalPosition());
		}
		// a team on a waypoint path is followed along the same path; without it the copied state has no
		// waypoint to start from
		if (ai->getStateMachine()->getGoalWaypoint())
			getStateMachine()->setGoalWaypoint(ai->getStateMachine()->getGoalWaypoint());
		StateID	state = ai->getCurrentStateID();
		setLastCommandSource( CMD_FROM_AI );
		// (G111, rules generation 22) a team that guards: the new member guards what its team mate guards.  EA matched the
		// state alone, and the guard state of a unit that was never told what to guard guarded the map's corner (0,0):
		// units built for a computer player's guarding teams walked to the corner and asked for the way across the map.
		if (state == AI_GUARD && AIUpdate_rules22())
		{
			const GuardMode mode = ai->getGuardMode();
			switch (ai->getGuardTargetType())
			{
				case GUARDTARGET_AREA:
					if (ai->getAreaToGuard() != NULL)
					{
						privateGuardArea( ai->getAreaToGuard(), mode, CMD_FROM_AI );
						return;
					}
					break;
				case GUARDTARGET_OBJECT:
				{
					Object *guarded = TheGameLogic->findObjectByID( ai->getGuardObject() );
					if (guarded != NULL)
					{
						privateGuardObject( guarded, mode, CMD_FROM_AI );
						return;
					}
					break;
				}
				case GUARDTARGET_LOCATION:
				{
					const Coord3D spot = *ai->getGuardLocation();
					const Real radius = ai->getGuardRadius();
					privateGuardPosition( &spot, mode, CMD_FROM_AI );
					setGuardRadius( radius );		// a local fight's post carries its radius (AIGroup::groupGuardPost)
					return;
				}
				default:
					break;
			}
			// the team mate's guard has nothing either: guard where the team mate stands
			const Coord3D there = *other->getPosition();
			privateGuardPosition( &there, mode, CMD_FROM_AI );
			return;
		}
		// Match the state.
		getStateMachine()->setState( state );
	}

}  // end joinTeam

//-------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::isAllowedToRespondToAiCommands(const AICommandParms* parms) const
{
	// the dead don't listen very well
	// (unless they are seeking to feed on the brains of the living)
	// [urrr, need brains]
	if (getObject()->isEffectivelyDead())
		return FALSE;

	// We're catching the sleep mood here. AI Units that are asleep actually ignore all commands.
	// (See the AI Mood matrix for more info)
	UnsignedInt moodParms = getMoodMatrixValue();
	if ((moodParms & MM_Controller_AI) && (moodParms & MM_Mood_Sleep) && (parms->m_cmd != AICMD_MOVE_TO_POSITION_EVEN_IF_SLEEPING))
		return FALSE;

  const AIUpdateModuleData *data = getAIUpdateModuleData();

  Bool forbidden = data->m_forbidPlayerCommands;

  if ( parms->m_cmdSource == CMD_FROM_PLAYER && forbidden )
    return FALSE; 
  // THIS IS JUST FOR THE SPECTREGUNSHIP FOR NOW... 
  // IT LOCKS OUT USER INPUT, 
  // ALLOWING ONLY THE SPECTREUPDATE TO COMMAND IT VIA CMD_FROM_AI
  // AUTHOR, LORENZEN... 5/15/03

	//
	// A unit that is still walking the exit path out of the thing that produced it finishes that
	// step before it carries out a player's order.  Taking the order mid-doorway leaves it turning
	// around inside the building's footprint, which blocks the next unit off the line and, with
	// setCanPathThroughUnits on for the exit path, lets it cut back through the walls.  The order is
	// kept instead, and update() gives it once the unit is out, so it can be told what to do from the
	// moment it appears.  Every derived aiDoCommand asks here first, which is why the keeping is done
	// in this const query.  Aircraft are left alone: their "exit path" is the taxi and takeoff run
	// off a helipad or airfield, which the player is expected to be able to redirect.
	//
	//
	// A builder is the exception, as in the original game: a move order given to a dozer or worker that
	// is still inside the structure that made it is obeyed at once, so the player can steer it straight
	// out through the footprint instead of waiting for the walk to the door.  Only plain movement is let
	// through - a build job still waits for the exit, as before.
	//
	// Each side's basic rifleman gets the same out of the Barracks, for every general: the Ranger,
	// the Rebel, the Red Guard and the Infantry General's Minigunner that stands in for it (the name
	// tells).  KINDOF_DOZER is every side's builder already, the GLA Worker included.
	const char *steerName = getObject()->getTemplate()->getName().str();
	const Bool steerableOut = getObject()->isKindOf( KINDOF_DOZER ) ||
		( getObject()->isKindOf( KINDOF_INFANTRY ) &&
			( strstr( steerName, "InfantryRanger" ) != NULL || strstr( steerName, "InfantryRebel" ) != NULL ||
				strstr( steerName, "InfantryRedguard" ) != NULL || strstr( steerName, "InfantryMiniGunner" ) != NULL ) );
	const Bool steersBuilderOut = steerableOut &&
		( parms->m_cmd == AICMD_MOVE_TO_POSITION || parms->m_cmd == AICMD_TIGHTEN_TO_POSITION ||
			parms->m_cmd == AICMD_FOLLOW_PATH || parms->m_cmd == AICMD_ATTACKMOVE_TO_POSITION );

	/* (G241, rules generation 52) The same for what a computer player and its scripts tell a team to do.  A team is complete, and is
		 told to guard or to march, the moment its last tank is made, and that tank stands in the factory's hall then, two steps from
		 where it was put.  It stopped there, on guard inside, and when it was sent off, its route led through the back wall. */
	const Bool teamsOrder = ( parms->m_cmdSource == CMD_FROM_SCRIPT || parms->m_cmdSource == CMD_FROM_AI ) && isOrderToTeam( parms->m_cmd ) &&
		TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G241 &&
		!getObject()->isKindOf( KINDOF_DOZER ) && !getObject()->isKindOf( KINDOF_HARVESTER );

	if ( ( teamsOrder || ( parms->m_cmdSource == CMD_FROM_PLAYER && !steersBuilderOut ) ) && isExitingProducer() )
	{
		AICommandParmsStorage order;
		order.store( *parms );
		m_ordersAfterExit.push_back( order );
		return FALSE;
	}

	// Anything else that takes the unit off its exit path - a script, the computer, a capture, which
	// idles it - is newer than the held orders and ends the wait for them.
	if ( parms->m_cmd != AICMD_FOLLOW_EXITPRODUCTION_PATH && isExitingProducer() )
		m_ordersAfterExit.clear();

	return TRUE;
}

//-------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::isExitingProducer() const
{
	return getStateMachine()->getCurrentStateID() == AI_FOLLOW_EXITPRODUCTION_PATH && isDoingGroundMovement();
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::aiDoCommand(const AICommandParms* parms)
{
	if (!isAllowedToRespondToAiCommands(parms))
		return;

	// Any order at all replaces the trip to the producer's rally point - except the exit path itself,
	// which is the leg that precedes it.
	if (parms->m_cmd != AICMD_FOLLOW_EXITPRODUCTION_PATH)
		m_hasExitProductionRallyPoint = FALSE;

	// Likewise the walk back from a salvage crate: the player moving the unit somewhere means the
	// spot it left is no longer where it belongs.  The order that sends it to the crate is given
	// first and the return position recorded after, so this does not eat its own trip.
	m_hasSalvageReturnPosition = FALSE;

	// A tunnel trip drives itself with AI orders - the exit, the step out of the door - so only an
	// order from somebody else ends it.
	if (parms->m_cmdSource != CMD_FROM_AI)
		m_hasTunnelTrip = FALSE;

	// So does an auto garrison, which walks on player's enters of its own and sets itself again after each.
	if (parms->m_cmdSource != CMD_FROM_AI)
		m_isSeekingGarrison = FALSE;

	// (G25) and a soldier's step out of a vehicle's lane: a new order from somebody else is followed at once
	if (parms->m_cmdSource != CMD_FROM_AI)
		m_sideStepUntil = 0;

	// (G87j, rules generation 5) a human player's own order is asked for at once, however often the unit asked the
	// same before: clicking a stuck unit to the same spot again is a new try, not the unit's own repeat.  Only a human's:
	// the computer players give their teams orders as CMD_FROM_PLAYER too, and those keep the wait.
	if (parms->m_cmdSource == CMD_FROM_PLAYER && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G87J)
	{
		const Player *owner = getObject()->getControllingPlayer();
		if (owner != NULL && owner->getPlayerType() == PLAYER_HUMAN)
			m_repeatCount = 0;
	}

	// (G106, rules generation 17) and for the same reason a human player's own order searches afresh: a click to the spot
	// a fight stopped the unit on its way to is a new try, not the walk resumed.  (Under 17 only a path is ever kept.)
	if (parms->m_cmdSource == CMD_FROM_PLAYER && m_keptPath != NULL)
	{
		const Player *owner = getObject()->getControllingPlayer();
		if (owner != NULL && owner->getPlayerType() == PLAYER_HUMAN)
			dropKeptPath();
	}

#ifdef ALLOW_SURRENDER
	// surrendered items have very limited options, and only via AI cmds
	if (isSurrendered())
	{
		if (parms->m_cmdSource != CMD_FROM_AI)
			return;

		switch (parms->m_cmd)
		{
			case AICMD_MOVE_TO_POSITION:
			case AICMD_MOVE_TO_OBJECT:
			case AICMD_IDLE:
			case AICMD_ENTER:
			case AICMD_EXIT:
				break;

			default:
				DEBUG_LOG(("ignoring ai cmd due to surrender condition"));
				return;
		}
	}
#endif

  
	switch (parms->m_cmd)
	{
		case AICMD_MOVE_TO_POSITION:
		case AICMD_MOVE_TO_POSITION_EVEN_IF_SLEEPING:
			privateMoveToPosition(&parms->m_pos, parms->m_cmdSource);
			break;
		case AICMD_MOVE_TO_OBJECT:
			privateMoveToObject(parms->m_obj, parms->m_cmdSource);
			break;
		case AICMD_TIGHTEN_TO_POSITION:
			privateTightenToPosition(&parms->m_pos, parms->m_cmdSource);
			break;
		case AICMD_MOVE_TO_POSITION_AND_EVACUATE:
			privateMoveToAndEvacuate(&parms->m_pos, parms->m_cmdSource);
			break;
		case AICMD_MOVE_TO_POSITION_AND_EVACUATE_AND_EXIT:
			privateMoveToAndEvacuateAndExit(&parms->m_pos, parms->m_cmdSource);
			break;
		case AICMD_IDLE:
			privateIdle(parms->m_cmdSource);
			break;
		case AICMD_FOLLOW_WAYPOINT_PATH:
			privateFollowWaypointPath(parms->m_waypoint, parms->m_cmdSource);
			break;
		case AICMD_FOLLOW_WAYPOINT_PATH_AS_TEAM:
			privateFollowWaypointPathAsTeam(parms->m_waypoint, parms->m_cmdSource);
			break;
		case AICMD_FOLLOW_WAYPOINT_PATH_EXACT:
			privateFollowWaypointPathExact(parms->m_waypoint, parms->m_cmdSource);
			break;
		case AICMD_FOLLOW_WAYPOINT_PATH_AS_TEAM_EXACT:
			privateFollowWaypointPathAsTeamExact(parms->m_waypoint, parms->m_cmdSource);
			break;
		case AICMD_FOLLOW_PATH:
		{
			// The callee takes the path, so hand it a copy and leave the caller's parms intact.
			std::vector<Coord3D> coords = parms->m_coords;
			privateFollowPath(&coords, parms->m_obj, parms->m_cmdSource, FALSE);
			break;
		}
		case AICMD_FOLLOW_PATH_APPEND:
			privateFollowPathAppend(&parms->m_pos, parms->m_cmdSource);
			break;
		case AICMD_FOLLOW_EXITPRODUCTION_PATH:
		{
			std::vector<Coord3D> coords = parms->m_coords;
			privateFollowPath(&coords, parms->m_obj, parms->m_cmdSource, TRUE);
			break;
		}
		case AICMD_ATTACK_OBJECT:
			privateAttackObject(parms->m_obj, parms->m_intValue, parms->m_cmdSource);
			break;
		case AICMD_FORCE_ATTACK_OBJECT:
			privateForceAttackObject(parms->m_obj, parms->m_intValue, parms->m_cmdSource);
			break;
		case AICMD_GUARD_RETALIATE:
			privateGuardRetaliate( parms->m_obj, &parms->m_pos, parms->m_intValue, parms->m_cmdSource );
			break;
		case AICMD_ATTACK_TEAM:
			privateAttackTeam(parms->m_team, parms->m_intValue, parms->m_cmdSource);
			break;
		case AICMD_ATTACK_POSITION:
			privateAttackPosition(&parms->m_pos, parms->m_intValue, parms->m_cmdSource);
			break;
		case AICMD_ATTACKMOVE_TO_POSITION:
			privateAttackMoveToPosition(&parms->m_pos, parms->m_intValue, parms->m_cmdSource);
			break;
		case AICMD_ATTACKFOLLOW_WAYPOINT_PATH:
			privateAttackFollowWaypointPath(parms->m_waypoint, parms->m_intValue, FALSE, parms->m_cmdSource);
			break;
		case AICMD_ATTACKFOLLOW_WAYPOINT_PATH_AS_TEAM:
			privateAttackFollowWaypointPath(parms->m_waypoint, parms->m_intValue, TRUE, parms->m_cmdSource);
			break;
		case AICMD_HUNT:
			privateHunt(parms->m_cmdSource);
			break;
		case AICMD_ATTACK_AREA:
			privateAttackArea(parms->m_polygon, parms->m_cmdSource);
			break;
		case AICMD_REPAIR:
			privateRepair(parms->m_obj, parms->m_cmdSource);
			break;
#ifdef ALLOW_SURRENDER
		case AICMD_PICK_UP_PRISONER:
			privatePickUpPrisoner( parms->m_obj, parms->m_cmdSource );
			break;
		case AICMD_RETURN_PRISONERS:
			privateReturnPrisoners( parms->m_obj, parms->m_cmdSource );
			break;
#endif
		case AICMD_RESUME_CONSTRUCTION:
			privateResumeConstruction(parms->m_obj, parms->m_cmdSource);
			break;
		case AICMD_GET_HEALED:
			privateGetHealed(parms->m_obj, parms->m_cmdSource);
			break;
		case AICMD_GET_REPAIRED:
			privateGetRepaired(parms->m_obj, parms->m_cmdSource);
			break;
		case AICMD_ENTER://///////////////////////////////////////////////////////////////
			privateEnter(parms->m_obj, parms->m_cmdSource);
			break;
		case AICMD_DOCK:
			privateDock(parms->m_obj, parms->m_cmdSource);
			break;
		case AICMD_EXIT:////////////////////////////////////////////////////////////////////
			privateExit(parms->m_obj, parms->m_cmdSource);
			break;
		case AICMD_EXIT_INSTANTLY://///////////////////////////////////////////////////////
			privateExitInstantly( parms->m_obj, parms->m_cmdSource );
			break;
		case AICMD_EVACUATE://///////////////////////////////////////////////////////////
			privateEvacuate(parms->m_intValue, parms->m_cmdSource);
			break;
		case AICMD_EVACUATE_INSTANTLY:////////////////////////////////////////////////////
			privateEvacuateInstantly( parms->m_intValue, parms->m_cmdSource );
			break;
		case AICMD_EXECUTE_RAILED_TRANSPORT:
			privateExecuteRailedTransport( parms->m_cmdSource );
			break;
		case AICMD_GO_PRONE:
			privateGoProne(&parms->m_damage, parms->m_cmdSource);
			break;
		case AICMD_GUARD_POSITION:
		{
			//Kris: Aug 18, 2003 -- If you were retaliating and ordered to enter guard mode, 
			//the state needs to be cleared before doing so or else we leave the state too
			//late and clear data AFTER we go into the new guard mode causing units to 
			//move to zero (bottom left corner).
			AIStateMachine *state = getStateMachine();
			if( state && state->getCurrentStateID() == AI_GUARD_RETALIATE )
			{
				state->clear();
			}
			//end

			privateGuardPosition(&parms->m_pos, (GuardMode)parms->m_intValue, parms->m_cmdSource);
			break;
		}
		case AICMD_GUARD_OBJECT:
		{
			//Kris: Aug 18, 2003 -- If you were retaliating and ordered to enter guard mode, 
			//the state needs to be cleared before doing so or else we leave the state too
			//late and clear data AFTER we go into the new guard mode causing units to 
			//move to zero (bottom left corner).
			AIStateMachine *state = getStateMachine();
			if( state && state->getCurrentStateID() == AI_GUARD_RETALIATE )
			{
				state->clear();
			}
			//end

			privateGuardObject(parms->m_obj, (GuardMode)parms->m_intValue, parms->m_cmdSource);
			break;
		}
		case AICMD_GUARD_TUNNEL_NETWORK:
		{
			//Kris: Aug 18, 2003 -- If you were retaliating and ordered to enter guard mode, 
			//the state needs to be cleared before doing so or else we leave the state too
			//late and clear data AFTER we go into the new guard mode causing units to 
			//move to zero (bottom left corner).
			AIStateMachine *state = getStateMachine();
			if( state && state->getCurrentStateID() == AI_GUARD_RETALIATE )
			{
				state->clear();
			}
			//end

			privateGuardTunnelNetwork((GuardMode)parms->m_intValue, parms->m_cmdSource);
			break;
		}
		case AICMD_GUARD_AREA:
		{
			//Kris: Aug 18, 2003 -- If you were retaliating and ordered to enter guard mode, 
			//the state needs to be cleared before doing so or else we leave the state too
			//late and clear data AFTER we go into the new guard mode causing units to 
			//move to zero (bottom left corner).
			AIStateMachine *state = getStateMachine();
			if( state && state->getCurrentStateID() == AI_GUARD_RETALIATE )
			{
				state->clear();
			}
			//end

			privateGuardArea(parms->m_polygon, (GuardMode)parms->m_intValue, parms->m_cmdSource);
			break;
		}
		case AICMD_HACK_INTERNET:
			privateHackInternet( parms->m_cmdSource );
			break;
		case AICMD_FACE_OBJECT:
			privateFaceObject( parms->m_obj, parms->m_cmdSource );
			break;
		case AICMD_FACE_POSITION:
			privateFacePosition( &parms->m_pos, parms->m_cmdSource );
			break;
		case AICMD_RAPPEL_INTO:
			privateRappelInto( parms->m_obj, parms->m_pos, parms->m_cmdSource );
			break;
		case AICMD_COMBATDROP:
			privateCombatDrop( parms->m_obj, parms->m_pos, parms->m_cmdSource );
			break;
		case AICMD_COMMANDBUTTON:
			privateCommandButton( parms->m_commandButton, parms->m_cmdSource );
			break;
		case AICMD_COMMANDBUTTON_OBJ:
			privateCommandButtonObject( parms->m_commandButton, parms->m_obj, parms->m_cmdSource );
			break;
		case AICMD_COMMANDBUTTON_POS:
			privateCommandButtonPosition( parms->m_commandButton, &parms->m_pos, parms->m_cmdSource );
			break;
		case AICMD_WANDER:
			privateWander( parms->m_waypoint, parms->m_cmdSource );
			break;
		case AICMD_WANDER_IN_PLACE:
			privateWanderInPlace(parms->m_cmdSource);
			break;
		case AICMD_PANIC:
			privatePanic( parms->m_waypoint, parms->m_cmdSource );
			break;
		case AICMD_BUSY:
			privateBusy( parms->m_cmdSource );
			break;
		case AICMD_MOVE_AWAY_FROM_UNIT:
			privateMoveAwayFromUnit( parms->m_obj, parms->m_cmdSource );
			break;
		default:
			DEBUG_CRASH(("unhandled AI command!"));
			break;
	}
}


//-------------------------------------------------------------------------------------------------
// AI Command Interface implementation for AIUpdateInterface
//

/**
 * Move to given position(s)
 */
void AIUpdateInterface::privateMoveToPosition( const Coord3D *pos, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE) 
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	if (!isIdle() && cmdSource == CMD_FROM_AI) {
		// This is an internally generated move to, and we are in a non-idle state. [8/19/2003]
		// Our state could be the source of this command, so 
		// Move for 20 seconds [8/19/2003]
		// Things like attack state don't take kindly to being booted out unceremoniously. jba. [8/19/2003]
		setGoalPositionClipped(pos, cmdSource);
		m_blockedFrames = 0;
		m_isBlocked = FALSE;
		m_isBlockedAndStuck = FALSE;
		getStateMachine()->setTemporaryState(AI_MOVE_TO, LOGICFRAMES_PER_SECOND * 20);
	} else {
		// Normal user or script command, just do it. [8/19/2003]
		getStateMachine()->clear();
		setGoalPositionClipped(pos, cmdSource);
		m_blockedFrames = 0;
		m_isBlocked = FALSE;
		m_isBlockedAndStuck = FALSE;
		setLastCommandSource( cmdSource );
		getStateMachine()->setState( AI_MOVE_TO );
	}

}

//-------------------------------------------------------------------------------------------------
/**
 * Move to given object
 */
void AIUpdateInterface::privateMoveToObject( Object *obj, CommandSourceType cmdSource ) 
{
	// the dead don't listen very well
	if (m_isAiDead)
		return;

	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);
	
	getStateMachine()->clear();
	getStateMachine()->setGoalObject( obj );
	m_blockedFrames = 0;
	m_isBlocked = FALSE;
	m_isBlockedAndStuck = FALSE;
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_MOVE_TO );

}

//----------------------------------------------------------------------------------------
// Face a specified object -- succeed when facing
//----------------------------------------------------------------------------------------
void AIUpdateInterface::privateFaceObject( Object *obj, CommandSourceType cmdSource )
{
	if( !getObject()->isMobile() )
	{
		return;
	}

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	getStateMachine()->setGoalObject( obj );
	m_blockedFrames = 0;
	m_isBlocked = FALSE;
	m_isBlockedAndStuck = FALSE;
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_FACE_OBJECT );
}

//----------------------------------------------------------------------------------------
// Face a specified position -- succeed when facing
//----------------------------------------------------------------------------------------
void AIUpdateInterface::privateFacePosition( const Coord3D *pos, CommandSourceType cmdSource )
{
	if( !getObject()->isMobile() )
	{
		return;
	}

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	setGoalPositionClipped(pos, cmdSource);
	m_blockedFrames = 0;
	m_isBlocked = FALSE;
	m_isBlockedAndStuck = FALSE;
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_FACE_POSITION );
}

//----------------------------------------------------------------------------------------
// Rappel into target and devastate contents (if not empty).
// If target is null, rappel to ground.
//----------------------------------------------------------------------------------------
void AIUpdateInterface::privateRappelInto( Object *target, const Coord3D& pos, CommandSourceType cmdSource )
{

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	getStateMachine()->setGoalObject( target );
	setGoalPositionClipped(&pos, cmdSource);
	m_blockedFrames = 0;
	m_isBlocked = FALSE;
	m_isBlockedAndStuck = FALSE;
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_RAPPEL_INTO );
}


//----------------------------------------------------------------------------------------
/**
 * Move to given position(s)
 * If transportExits, transport returns and deletes itself.
 */
void AIUpdateInterface::privateMoveToAndEvacuate( const Coord3D *pos, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	setGoalPositionClipped(pos, cmdSource);
	m_blockedFrames = 0;
	m_isBlocked = FALSE;
	m_isBlockedAndStuck = FALSE;
	setLastCommandSource( cmdSource );

	m_stateMachine->setState( AI_MOVE_AND_EVACUATE );
}

//----------------------------------------------------------------------------------------
/**
 * Move to given position(s)
 * If transportExits, transport returns and deletes itself.
 */
void AIUpdateInterface::privateMoveToAndEvacuateAndExit( const Coord3D *pos, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	setGoalPositionClipped(pos, cmdSource);
	m_blockedFrames = 0;
	m_isBlocked = FALSE;
	m_isBlockedAndStuck = FALSE;
	setLastCommandSource( cmdSource );

	static NameKeyType key_DeliverPayloadAIUpdate = NAMEKEY("DeliverPayloadAIUpdate");
	DeliverPayloadAIUpdate *dp = (DeliverPayloadAIUpdate*)getObject()->findUpdateModule( key_DeliverPayloadAIUpdate );
	if( dp )
	{
		dp->deliverPayloadViaModuleData( pos );
	}
	else
	{
		getStateMachine()->setState( AI_MOVE_AND_EVACUATE_AND_EXIT);
	}

}

//----------------------------------------------------------------------------------------
/**
 * Enter idle state.
 */
void AIUpdateInterface::privateIdle(CommandSourceType cmdSource)
{
	if (getObject()->isKindOf(KINDOF_PROJECTILE))
		return;

	getStateMachine()->clear();
	getStateMachine()->setState( AI_IDLE );
	setLastCommandSource( cmdSource );

	ContainModuleInterface *contain = getObject()->getContain();
	if (contain)
	{
		const ContainedItemsList* items = contain->getContainedItemsList();
		if (items)
		{
			for (ContainedItemsList::const_iterator it = items->begin(); it != items->end(); ++it)
			{
				Object* obj = *it;
				AIUpdateInterface* ai = obj ? obj->getAI() : NULL;
				if (ai)
					ai->aiIdle(cmdSource);
			}
		}
	}

}

//----------------------------------------------------------------------------------------
Bool AIUpdateInterface::isIdle() const
{
	const AIStateMachine *state = getStateMachine();
	if( state->getCurrentStateID() == AI_IDLE )
	{
		return TRUE;
	}
	return state->isInIdleState();
}

//----------------------------------------------------------------------------------------
Bool AIUpdateInterface::isAttacking() const
{
	return getStateMachine()->isInAttackState();
}

//----------------------------------------------------------------------------------------
//Definition of busy -- when explicitly in the busy state. Moving or attacking is not considered busy!
//----------------------------------------------------------------------------------------
Bool AIUpdateInterface::isBusy() const
{
	return getStateMachine()->isInBusyState();
}

//----------------------------------------------------------------------------------------
Bool AIUpdateInterface::isClearingMines() const
{
	// if we are attacking with an anti-mine weapon, we are clearing mines, regardless
	// of our target.

	if (!getObject()->testStatus(OBJECT_STATUS_IS_ATTACKING))
		return FALSE;

	const Weapon* weapon = getObject()->getCurrentWeapon();
	if (!weapon)
		return FALSE;

	if ((weapon->getAntiMask() & WEAPON_ANTI_MINE) == 0)
		return FALSE;

	return TRUE;
}

//----------------------------------------------------------------------------------------
/**
 * Take the shortest path towards pos in order to tighten up a formation
 */
void AIUpdateInterface::privateTightenToPosition( const Coord3D *pos, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;
	getStateMachine()->clear();
	getStateMachine()->setGoalObject( NULL );
	setGoalPositionClipped(pos, cmdSource);
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_MOVE_AND_TIGHTEN );
}
//----------------------------------------------------------------------------------------
/**
 * Is this moving out of the way of another unit.
 */
Bool AIUpdateInterface::isMovingAwayFrom(Object *obj)	 const
{
	ObjectID id = obj->getID();
	if (m_stateMachine->getTemporaryState() == AI_MOVE_OUT_OF_THE_WAY) {
		if (m_moveOutOfWay1 == id) return TRUE;
		if (m_moveOutOfWay2 == id) return TRUE; 
	}
	return FALSE;
}
//----------------------------------------------------------------------------------------
/**
 * Is this moving out of the way of another unit.
 */
Bool AIUpdateInterface::isMoving() const
{
	if (isIdle()) {
		return false;
	}
	if (m_locomotorGoalType != NONE) {
		return TRUE;
	}
	if (m_isMoving) {
		return TRUE;
	}
	return FALSE;
}

//----------------------------------------------------------------------------------------
/** (G25) A vehicle that can run soldiers over, driving, looks at the enemy soldiers close ahead of its nose and in
		its lane, and tells each to step aside.  It looks along the way it is actually going, its velocity: a tank
		reversing or sliding is going where it goes, not where it faces. */
Bool AIUpdateInterface::warnsOn( UnsignedInt frame ) const
{
	const Object *self = getObject();
	if (!self->isKindOf( KINDOF_VEHICLE ) || self->getCrusherLevel() == 0 || self->isEffectivelyDead())
		return FALSE;
	if (getPath() == NULL || !isDoingGroundMovement() || self->isDisabledByType( DISABLED_UNMANNED ))
		return FALSE;
	const UnsignedInt stagger = frame + (UnsignedInt)self->getID();
	return (stagger % SIDESTEP_SCAN_FRAMES) == 0;
}

/** How far into the lane of a vehicle going (dirX, dirY) at that speed this one is, -1 when he is not in it or not close. */
static Real AIUpdate_soldierInLane( const Object *self, const Object *o, Real speed, Real dirX, Real dirY )
{
	// the vehicle's half length and half width: a box drives along its long side
	const GeometryInfo& geom = self->getGeometryInfo();
	const Real halfLength = geom.getMajorRadius();
	const Real halfWidth = geom.getGeomType() == GEOMETRY_BOX ? geom.getMinorRadius() : geom.getMajorRadius();
	if (o->getLayer() != self->getLayer())
		return -1.0f;					// on a bridge above it or under one: not in its way
	const Coord3D *myPos = self->getPosition();
	const Coord3D *hp = o->getPosition();
	const Real dx = hp->x - myPos->x;
	const Real dy = hp->y - myPos->y;
	const Real hisR = o->getGeometryInfo().getBoundingCircleRadius();
	const Real ahead = dx * dirX + dy * dirY - halfLength - hisR;		// from the nose to his near side
	if (ahead < -hisR || ahead > SIDESTEP_RANGE)
		return -1.0f;					// beside the hull or behind it already, or not close yet
	if (ahead > speed * (Real)SIDESTEP_TIME_FRAMES)
		return -1.0f;					// a slow vehicle: not close in time yet
	const Real across = fabs( dx * dirY - dy * dirX );
	const Real clear = halfWidth + hisR + SIDESTEP_LANE_MARGIN;
	if (across > clear)
		return -1.0f;					// not in its lane
	return clear - across;
}

static Bool AIUpdate_wayOf( const Object *self, Real &speed, Real &dirX, Real &dirY )
{
	const PhysicsBehavior *physics = self->getPhysics();
	if (physics == NULL)
		return FALSE;
	const Coord3D *vel = physics->getVelocity();
	speed = sqrtf( vel->x * vel->x + vel->y * vel->y );
	if (speed < SIDESTEP_MIN_SPEED)
		return FALSE;
	dirX = vel->x / speed;
	dirY = vel->y / speed;
	return TRUE;
}

Int AIUpdateInterface::findSoldiersAhead( ObjectID *found, Int most ) const
{
	Object *self = const_cast< Object * >( getObject() );
	Real speed, dirX, dirY;
	if (!AIUpdate_wayOf( self, speed, dirX, dirY ))
		return 0;
	PartitionFilterRelationship		fRel( self, PartitionFilterRelationship::ALLOW_ENEMIES );
	PartitionFilterAlive					fAlive;
	PartitionFilterSameMapStatus	fMap( self );
	PartitionFilter *filters[] = { &fRel, &fAlive, &fMap, NULL };
	// (G115n, exact) fRel lets only ENEMIES through, so a cell holding no enemy player's Object holds no answer and is
	// passed over (Team::getEnemyPlayerMask, as findClosestEnemy): the same soldiers arrive in the same order
	SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( self, self->getGeometryInfo().getMajorRadius() + SIDESTEP_RANGE,
		FROM_CENTER_2D, filters, ITER_FASTEST, self->getTeam() ? self->getTeam()->getEnemyPlayerMask() : PLAYERMASK_ALL );
	MemoryPoolObjectHolder hold( iter );
	Int count = 0;
	for (Object *o = iter->first(); o; o = iter->next())
	{
		if (o == self || !o->isKindOf( KINDOF_INFANTRY ) || !self->canCrushOrSquish( o, TEST_CRUSH_ONLY ) || o->getAI() == NULL)
			continue;
		if (AIUpdate_soldierInLane( self, o, speed, dirX, dirY ) < 0.0f)
			continue;
		if (count < most)
			found[ count ] = o->getID();
		++count;
	}
	return count;
}

void AIUpdateInterface::warnSoldier( Object *soldier )
{
	Object *self = getObject();
	Real speed, dirX, dirY;
	if (soldier->isEffectivelyDead() || soldier->getAI() == NULL || !AIUpdate_wayOf( self, speed, dirX, dirY ))
		return;
	const Real need = AIUpdate_soldierInLane( self, soldier, speed, dirX, dirY );
	if (need >= 0.0f)
		soldier->getAI()->sideStepFrom( self, dirX, dirY, need );
}

void AIUpdateInterface::warnInfantryAhead( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	if (!warnsOn( now ))
		return;
	/* (G169, rules generation 50) A vehicle on the road looked round it for soldiers every fourth tick, a walk over the map each, and
		 nearly always found none.  The looks for the coming tick are made between the two ticks, on the helpers (lookBeforeTick):
		 nothing has moved since when its turn comes. */
	if (m_warnLookFrame == now && m_warnFoundCount <= WARN_FOUND)
	{
		for (Int i = 0; i < m_warnFoundCount; ++i)
		{
			Object *o = TheGameLogic->findObjectByID( m_warnFound[ i ] );
			if (o != NULL && o->getContainedBy() == NULL)
				warnSoldier( o );
		}
		return;
	}
	Object *self = getObject();
	Real speed, dirX, dirY;
	if (!AIUpdate_wayOf( self, speed, dirX, dirY ))
		return;

	PartitionFilterRelationship		fRel( self, PartitionFilterRelationship::ALLOW_ENEMIES );
	PartitionFilterAlive					fAlive;
	PartitionFilterSameMapStatus	fMap( self );
	PartitionFilter *filters[] = { &fRel, &fAlive, &fMap, NULL };
	// (G115n, exact) fRel lets only ENEMIES through, so a cell holding no enemy player's Object holds no answer and is
	// passed over (Team::getEnemyPlayerMask, as findClosestEnemy): the same soldiers arrive in the same order
	SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( self, self->getGeometryInfo().getMajorRadius() + SIDESTEP_RANGE,
		FROM_CENTER_2D, filters, ITER_FASTEST, self->getTeam() ? self->getTeam()->getEnemyPlayerMask() : PLAYERMASK_ALL );
	MemoryPoolObjectHolder hold( iter );
	for (Object *o = iter->first(); o; o = iter->next())
	{
		if (o == self || !o->isKindOf( KINDOF_INFANTRY ) || !self->canCrushOrSquish( o, TEST_CRUSH_ONLY ))
			continue;
		if (o->getAI() == NULL)
			continue;
		const Real need = AIUpdate_soldierInLane( self, o, speed, dirX, dirY );
		if (need >= 0.0f)
			o->getAI()->sideStepFrom( self, dirX, dirY, need );
	}
}

//----------------------------------------------------------------------------------------
/** (G25) A soldier steps aside from an enemy vehicle about to run him over, and his order stands.  On the march
		(following a route) he steps out sideways, at a right angle to the vehicle's way and to the side of it he is
		already on, for as long as it takes to clear its lane, and the route then brings him back onto it: an
		attack-move goes on to its target, a capture walk to its building.  Standing (guarding, shooting, idle) he
		makes the move out of the way a unit makes for a friend's route (a temporary state) and then carries on
		with what he was doing.  Not inside anything, not in the air, not busy (a capture or a hack under way), not
		using an ability, not running in a panic already.  At most SIDESTEP_MOST times for the same vehicle. */
Bool AIUpdateInterface::sideStepFrom( Object *vehicle, Real dirX, Real dirY, Real need )
{
	Object *self = getObject();
	if (vehicle == NULL || isAiInDeadState() || self->isEffectivelyDead() || !self->isMobile())
		return FALSE;
	if (!self->isKindOf( KINDOF_INFANTRY ) || self->getContainedBy() != NULL || !isDoingGroundMovement())
		return FALSE;
	if (isBusy() || self->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) || getStateMachine()->getCurrentStateID() == AI_PANIC)
		return FALSE;
	const UnsignedInt now = TheGameLogic->getFrame();
	if (isMovingAwayFrom( vehicle ) || m_sideStepUntil > now)
		return FALSE;					// stepping aside already
	if (m_sideStepFromID != vehicle->getID() || now > m_sideStepFrame + (UnsignedInt)SIDESTEP_MEMORY_FRAMES)
	{
		m_sideStepFromID = vehicle->getID();
		m_sideStepCount = 0;
	}
	if (m_sideStepCount >= SIDESTEP_MOST)
	{
		// twice from this one already: he gives up (said once in the log)
		if (m_sideStepCount == SIDESTEP_MOST)
		{
			++m_sideStepCount;
			DEBUG_LOG(("SIDESTEP frame %u: %s %u gives up on %s %u\n", now, self->getTemplate()->getName().str(),
				(UnsignedInt)self->getID(), vehicle->getTemplate()->getName().str(), (UnsignedInt)vehicle->getID()));
		}
		return FALSE;
	}
	const Bool marching = isMoving() && m_locomotorGoalType == POSITION_ON_PATH && getPath() != NULL;
	if (!marching && isMoving())
		return FALSE;					// turning to aim, or waiting for a route: asked again at the vehicle's next look
	if (marching)
	{
		// the side of its way he is on; dead ahead of it, a side by his ID, the same one every time
		const Coord3D *hp = self->getPosition();
		const Coord3D *vp = vehicle->getPosition();
		const Real s = -( hp->x - vp->x ) * dirY + ( hp->y - vp->y ) * dirX;
		Real sideX = -dirY, sideY = dirX;
		if (s < 0.0f || ( s == 0.0f && ( self->getID() & 1 ) ))
		{
			sideX = -sideX;
			sideY = -sideY;
		}
		// the ground he steps onto has to take him; if not, the other side, round the far edge of the lane
		const Real reach = need + SIDESTEP_LANE_MARGIN;
		Coord3D probe = *hp;
		probe.x = hp->x + sideX * reach;
		probe.y = hp->y + sideY * reach;
		Real go = need;
		if (!TheAI->pathfinder()->validMovementPosition( FALSE, self->getLayer(), m_locomotorSet, &probe ))
		{
			const Real across = fabs( s );
			const Real farReach = need + 2.0f * across + SIDESTEP_LANE_MARGIN;
			probe.x = hp->x - sideX * farReach;
			probe.y = hp->y - sideY * farReach;
			if (!TheAI->pathfinder()->validMovementPosition( FALSE, self->getLayer(), m_locomotorSet, &probe ))
				return FALSE;			// walled in on both sides: nowhere to step
			sideX = -sideX;
			sideY = -sideY;
			go = need + 2.0f * across;
		}
		const Real mySpeed = getCurLocomotorSpeed();
		Int frames = SIDESTEP_LONGEST;
		if (mySpeed > 0.0f)
			frames = (Int)( go / mySpeed + 0.999f ) + SIDESTEP_SHORTEST / 2;
		if (frames < SIDESTEP_SHORTEST)
			frames = SIDESTEP_SHORTEST;
		if (frames > SIDESTEP_LONGEST)
			frames = SIDESTEP_LONGEST;
		m_sideStepDir.x = sideX;
		m_sideStepDir.y = sideY;
		m_sideStepUntil = now + (UnsignedInt)frames;
	}
	else
	{
		privateMoveAwayFromUnit( vehicle, CMD_FROM_AI );
		if (!isMovingAwayFrom( vehicle ))
			return FALSE;					// no way off its route from where he stands
	}
	++m_sideStepCount;
	m_sideStepFrame = now;
	DEBUG_LOG(("SIDESTEP frame %u: %s %u steps aside from %s %u (%d of %d), %s\n", now, self->getTemplate()->getName().str(),
		(UnsignedInt)self->getID(), vehicle->getTemplate()->getName().str(), (UnsignedInt)vehicle->getID(), m_sideStepCount,
		SIDESTEP_MOST, marching ? "on the march" : "standing"));
	return TRUE;
}

//----------------------------------------------------------------------------------------
/**
 * Move out of the way of another unit.
 */
void AIUpdateInterface::privateMoveAwayFromUnit( Object *unit, CommandSourceType cmdSource )
{
	// the dead don't listen very well
	if (isAiInDeadState() || (getObject()->isMobile() == FALSE) || !isAllowedToMoveAwayFromUnit()) 
	{
		return;
	}

	//
	// A queued AI command is re-issued a frame or more after it was made, and the object it names
	// can be gone by then - a hacker told to step aside while it is coming out of its hacking state
	// is the reproducible case.
	//
	if (unit == NULL)
		return;

	ObjectID id = unit->getID();
	if (m_stateMachine->getTemporaryState() == AI_MOVE_OUT_OF_THE_WAY) {
		if (m_moveOutOfWay1 == id) {
			if (m_isBlocked) {
				setIgnoreCollisionTime(LOGICFRAMES_PER_SECOND*2); // cheat for 2 seconds.
			}
			return;
		}
		if (m_moveOutOfWay2 == id) {
			if (m_isBlocked) {
				setIgnoreCollisionTime(LOGICFRAMES_PER_SECOND*2); // cheat for 2 seconds.
			}
			return;
		}
	}
	m_moveOutOfWay2 = m_moveOutOfWay1;
	m_moveOutOfWay1 = id;
	Object *obj2 = TheGameLogic->findObjectByID(m_moveOutOfWay2);
	Path *path2 = NULL;
	if (obj2 && obj2->getAI()) {
		path2 = obj2->getAI()->getPath();
	}

	Path* unitPath = NULL;
	if (unit && unit->getAI()) {
		unitPath = unit->getAI()->getPath();
	}
	if (unitPath == NULL) return;
	Path *newPath = TheAI->pathfinder()->getMoveAwayFromPath(getObject(), unit, unitPath, obj2, path2);
	if (newPath==NULL && !canPathThroughUnits())	{
		setCanPathThroughUnits(TRUE);
		newPath = TheAI->pathfinder()->getMoveAwayFromPath(getObject(), unit, unitPath, obj2, path2);
	}
		
	if (newPath) {
		destroyPath();
		m_path = newPath;
		wakeUpNow();
		m_stateMachine->setTemporaryState(AI_MOVE_OUT_OF_THE_WAY, 10*LOGICFRAMES_PER_SECOND);
		if (m_path) 
		{
	 		if( !getObject()->isKindOf(KINDOF_NO_COLLIDE))// If I don't collide with things, I don't need to tell them to get out of the way
				TheAI->pathfinder()->moveAllies(getObject(), m_path);
		}
	}

}

//----------------------------------------------------------------------------------------
/**
 * Start following the path from the given point
 */
void AIUpdateInterface::privateFollowWaypointPath( const Waypoint *way, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	getStateMachine()->setGoalWaypoint( way );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_FOLLOW_WAYPOINT_PATH_AS_INDIVIDUALS );
}

//----------------------------------------------------------------------------------------
/**
 * Start following the path from the given point
 */
void AIUpdateInterface::privateFollowWaypointPathExact( const Waypoint *way, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	getStateMachine()->setGoalWaypoint( way );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_FOLLOW_WAYPOINT_PATH_AS_INDIVIDUALS_EXACT );
}

//----------------------------------------------------------------------------------------
/**
 * Start following the path from the given point
 */
void AIUpdateInterface::privateFollowWaypointPathAsTeam( const Waypoint *way, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	getStateMachine()->setGoalWaypoint( way );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_FOLLOW_WAYPOINT_PATH_AS_TEAM );
}

//----------------------------------------------------------------------------------------
/**
 * Start following the path from the given point
 */
void AIUpdateInterface::privateFollowWaypointPathAsTeamExact( const Waypoint *way, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	getStateMachine()->setGoalWaypoint( way );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_FOLLOW_WAYPOINT_PATH_AS_TEAM_EXACT );
}

//----------------------------------------------------------------------------------------
void AIUpdateInterface::privateFollowPathAppend( const Coord3D *pos, CommandSourceType cmdSource )
{
	// We're adding a dynamic waypoint!
	Bool effectivelyMoving = isMoving() || isWaitingForPath();

	if (getAIStateType() == AI_FOLLOW_PATH && getStateMachine()->getGoalPathSize() > 0 && effectivelyMoving)
	{
		//We already have a path, so simply add the point to the end of it!
		getStateMachine()->addToGoalPath(pos);
	}
	else if (effectivelyMoving)
	{
		//Our unit is moving to a point already so simply add our waypoint after that point
		//and convert it to a waypoint command!
		std::vector<Coord3D> path;
		path.push_back( *getGoalPosition() );
		path.push_back( *pos );
		privateFollowPath( &path, NULL, cmdSource, false );
	}
	else
	{
		//Hopefully we're idle or doing something that doesn't require movement.
		std::vector<Coord3D> path;
		path.push_back( *pos );
		privateFollowPath( &path, NULL, cmdSource, false );
	}
}

//----------------------------------------------------------------------------------------
/**
 * Remember the rally point of the producer that just built us.  The exit path is only the step out
 * of the door; update() turns this into an attack move once that step is done.
 */
void AIUpdateInterface::friend_setExitProductionRallyPoint( const Coord3D *pos )
{
	m_exitProductionRallyPoint = *pos;
	m_hasExitProductionRallyPoint = TRUE;
}

//----------------------------------------------------------------------------------------
/**
 * Remember the spot to come back to once the salvage crate we were just sent to is collected.
 */
void AIUpdateInterface::friend_setSalvageReturnPosition( const Coord3D *pos )
{
	m_salvageReturnPosition = *pos;
	m_hasSalvageReturnPosition = TRUE;
}

//----------------------------------------------------------------------------------------
/**
 * Turn an order to go to `goal` into an enter into `entrance`.  update() takes it from there: out of
 * the mouth nearest the goal, then the last leg to it.
 */
Bool AIUpdateInterface::takeTunnelTrip( Object *entrance, const Coord3D *goal, TunnelTripEnd end, CommandSourceType cmdSource )
{
	if (!isDoingGroundMovement() || !TheActionManager->canEnterObject( getObject(), entrance, cmdSource, DONT_CHECK_CAPACITY ))
		return FALSE;

	// a player's enter ends any trip (aiDoCommand), so the trip is set after it
	aiEnter( entrance, cmdSource );
	m_tunnelTripGoal = *goal;
	m_tunnelTripEnd = end;
	m_hasTunnelTrip = TRUE;
	return TRUE;
}

//----------------------------------------------------------------------------------------
/**
 * An AI order does not end a trip (aiDoCommand), so whoever idles a unit with one because the
 * reason for the trip is gone says so here, or the unit walks on to the old goal the moment it is
 * idle.  Underground the trip stays: it is what brings the unit back up.
 */
void AIUpdateInterface::endTunnelTrip()
{
	if (getObject()->getContainedBy() == NULL)
		m_hasTunnelTrip = FALSE;
}

/** How far from where a soldier stood when the auto garrison key was pressed he looks for a seat. */
static const Real AUTO_GARRISON_RADIUS = 300.0f;

//----------------------------------------------------------------------------------------
void AIUpdateInterface::startGarrisonSearch()
{
	m_garrisonSearchCenter = *getObject()->getPosition();
	m_garrisonSearchTried.clear();

	// A man still on his exit path, or a hacker at his gear, would only have the order held for later,
	// off everybody's seat count and with the search forgotten when it is carried out.  So he is got
	// ready, and the search starts from update()'s idle block once he stands there.
	const HackInternetAIInterface *hacker = getHackInternetAIInterface();
	if (hacker != NULL && hacker->isHackingPackingOrUnpacking())
		aiIdle( CMD_FROM_AI );
	else if (!isExitingProducer())
	{
		enterNextFreeGarrison();
		return;
	}
	friend_dropOrdersAfterExit();
	m_isSeekingGarrison = TRUE;
	DEBUG_LOG(("AUTO GARRISON: frame %d '%s' %d waits until it stands idle\n", TheGameLogic->getFrame(),
		getObject()->getTemplate()->getName().str(), getObject()->getID()));
}

//----------------------------------------------------------------------------------------
/**
 * Walk to the next building with a seat, or end the search.  Uses a player's order, so a fogged building
 * is judged as the player last saw it all the way to the door.  A building goes on the tried list whatever
 * becomes of the walk, so a door nobody can reach costs one try and the search always ends.
 */
void AIUpdateInterface::enterNextFreeGarrison()
{
	Object *me = getObject();
	Object *building = aiFindFreeGarrison( me, &m_garrisonSearchCenter, AUTO_GARRISON_RADIUS, m_garrisonSearchTried );
	if (building == NULL)
	{
		DEBUG_LOG(("AUTO GARRISON: frame %d '%s' %d finds no seat left after %d buildings\n", TheGameLogic->getFrame(),
			me->getTemplate()->getName().str(), me->getID(), (Int)m_garrisonSearchTried.size()));
		m_isSeekingGarrison = FALSE;
		return;
	}

	// a player's enter ends any search (aiDoCommand), so the search is set after it
	aiEnter( building, CMD_FROM_PLAYER );
	m_garrisonSearchTried.push_back( building->getID() );
	m_isSeekingGarrison = TRUE;
	DEBUG_LOG(("AUTO GARRISON: frame %d '%s' %d heads for '%s' %d, building %d of this search\n", TheGameLogic->getFrame(),
		me->getTemplate()->getName().str(), me->getID(), building->getTemplate()->getName().str(), building->getID(),
		(Int)m_garrisonSearchTried.size()));
}

//----------------------------------------------------------------------------------------
/**
 * Follow the path defined by the given array of points
 */
void AIUpdateInterface::privateFollowPath( std::vector<Coord3D>* path, Object *ignoreObject, CommandSourceType cmdSource, Bool exitProduction )
{
	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	// clear current state machine
	getStateMachine()->clear();

	if (path->size()>0) {
		const Coord3D goal = (*path)[path->size()-1];
		getStateMachine()->setGoalPosition(&goal);
	}
	// set path info
	getStateMachine()->setGoalPath( path );


	// set the command source
	setLastCommandSource( cmdSource );

	ignoreObstacle(ignoreObject);

	// start us following
	getStateMachine()->setState( exitProduction ? AI_FOLLOW_EXITPRODUCTION_PATH : AI_FOLLOW_PATH );

}

//----------------------------------------------------------------------------------------
/**
 * Attack given object
 */
void AIUpdateInterface::privateAttackObject( Object *victim, Int maxShotsToFire, CommandSourceType cmdSource )
{
	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	if (!victim) 
	{
		// Hard to kill em if they're already dead.  jba
		return;
	}

	// 2026-11-15: the USA's aircraft share out their targets.  One sent at something enough
	// others are already after is sent at the nearest enemy that still needs someone (Weapon.cpp).
	extern Object *Weapon_spreadTarget( Object *shooter, Object *wanted );
	victim = Weapon_spreadTarget( getObject(), victim );

	getStateMachine()->clear();
	getStateMachine()->setGoalObject( victim );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_ATTACK_OBJECT );

	// do this after setting it as the current state, as the max-shots-to-fire is reset in AttackState::onEnter()
	Weapon* weapon = getObject()->getCurrentWeapon();
	if (weapon)
		weapon->setMaxShotCount(maxShotsToFire);
}

//-----------------------------------------------------------------------------------------
void AIUpdateInterface::privateForceAttackObject( Object *victim, Int maxShotsToFire, CommandSourceType cmdSource )
{
	if (!victim) {
		return;
	}

	getStateMachine()->clear();
	getStateMachine()->setGoalObject( victim );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_FORCE_ATTACK_OBJECT );

	// do this after setting it as the current state, as the max-shots-to-fire is reset in AttackState::onEnter()
	Weapon* weapon = getObject()->getCurrentWeapon();
	if (weapon)
		weapon->setMaxShotCount(maxShotsToFire);
}

//-----------------------------------------------------------------------------------------
void AIUpdateInterface::privateGuardRetaliate( Object *victim, const Coord3D *pos, Int maxShotsToFire, CommandSourceType cmdSource )
{
	if (!victim) {
		return;
	}

	getStateMachine()->clear();
	getStateMachine()->setGoalObject( victim );
	setGoalPositionClipped( pos, cmdSource );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_GUARD_RETALIATE );

	// do this after setting it as the current state, as the max-shots-to-fire is reset in AttackState::onEnter()
	Weapon* weapon = getObject()->getCurrentWeapon();
	if (weapon)
		weapon->setMaxShotCount(maxShotsToFire);
}

//----------------------------------------------------------------------------------------
/**
 * Attack the given team
 */
void AIUpdateInterface::privateAttackTeam( const Team *team, Int maxShotsToFire, CommandSourceType cmdSource )
{
	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	getStateMachine()->setGoalTeam( team );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_ATTACK_SQUAD );

	// do this after setting it as the current state, as the max-shots-to-fire is reset in AttackState::onEnter()
	Weapon* weapon = getObject()->getCurrentWeapon();
	if (weapon)
		weapon->setMaxShotCount(maxShotsToFire);
}

//----------------------------------------------------------------------------------------
/**
 * Attack given spot
 */
void AIUpdateInterface::privateAttackPosition( const Coord3D *pos, Int maxShotsToFire, CommandSourceType cmdSource )
{
	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	Coord3D localPos = *pos;
	pos = NULL;

	// ick... rather grody hack for disarming stuff. if we attack a position,
	// but have a "continue range" for the weapon, try to find a suitable object
	// to attack first.
	Weapon* weapon = getObject()->getCurrentWeapon();
	Real continueRange = weapon ? weapon->getContinueAttackRange() : 0.0f;
	if (continueRange > 0.0f)
	{
		// ick. set this bit so we can find the mine to go target, even if stealthed. (srj)
		getObject()->setStatus( MAKE_OBJECT_STATUS_MASK( OBJECT_STATUS_IGNORING_STEALTH ) );
		PartitionFilterPossibleToAttack filterAttack(ATTACK_NEW_TARGET, getObject(), cmdSource);
		PartitionFilterSameMapStatus filterMapStatus(getObject());
		PartitionFilter *filters[] = { &filterAttack, &filterMapStatus, NULL };
		Object* victim = ThePartitionManager->getClosestObject(&localPos, continueRange, FROM_CENTER_2D, filters);
		getObject()->clearStatus( MAKE_OBJECT_STATUS_MASK( OBJECT_STATUS_IGNORING_STEALTH ) );

		if (victim)
		{
 			aiAttackObject(victim, maxShotsToFire, cmdSource);
			return;
		}
		else
		{
			// limit 'em to one shot, and fall thru.
			maxShotsToFire = 1;
		}
	}

	// if it's a contact weapon, we must be able to path to the target pos. if not, find a spot close by.
	// this fixes an obscure bug with mine-clearing: if you tell someone to clear mines and put the centerpoint
	// inside a building, the dozer/worker will just go thru the building to that spot. ick. so if you find that
	// this clause (below) is problematic, you'll probbaly have to find another way to fix this mine-clearing bug. (srj)
	// Already in range means there is nothing to walk to: the weapon goes off where it stands.
	if (weapon && weapon->isContactWeapon() && !weapon->isWithinAttackRange(getObject(), &localPos) && !isPathAvailable(&localPos))
	{
		FindPositionOptions fpOptions;
		fpOptions.minRadius = 0.0f;
		fpOptions.maxRadius = 100.0f;
		fpOptions.sourceToPathToDest = getObject();// This makes it find a place forWhom can get to.
		Coord3D tmp;
		if (ThePartitionManager->findPositionAround(&localPos, &fpOptions, &tmp))
			localPos = tmp;
	}

	getStateMachine()->clear();
	destroyPath();
	setGoalPositionClipped(&localPos, cmdSource);
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_ATTACK_POSITION );


	//Set the goal object to NULL because if we are attacking a location, we need to be able to move up to it properly.
	//When this isn't set, the move aborts before getting into firing range, thus deadlocks.
	getStateMachine()->setGoalObject( NULL );

	// do this after setting it as the current state, as the max-shots-to-fire is reset in AttackState::onEnter()
	weapon = getObject()->getCurrentWeapon();
	if (weapon)
		weapon->setMaxShotCount(maxShotsToFire);
}

//----------------------------------------------------------------------------------------
/**
 * Attack move to the given location
 */
void AIUpdateInterface::privateAttackMoveToPosition( const Coord3D *pos, Int maxShotsToFire, CommandSourceType cmdSource )
{
	if (m_isAiDead || getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	setGoalPositionClipped(pos, cmdSource);
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_ATTACK_MOVE_TO );

	// do this after setting it as the current state, as the max-shots-to-fire is reset in AttackState::onEnter()
	Weapon* weapon = getObject()->getCurrentWeapon();
	if (weapon)
		weapon->setMaxShotCount(maxShotsToFire);
}

//----------------------------------------------------------------------------------------
/**
 * Attack move down a given waypoint path. If asTeam is TRUE, do so as a team.
 */
void AIUpdateInterface::privateAttackFollowWaypointPath( const Waypoint *way, Int maxShotsToFire, Bool asTeam, CommandSourceType cmdSource )
{
	if (m_isAiDead || getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	getStateMachine()->setGoalWaypoint( way );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( (asTeam ? AI_ATTACKFOLLOW_WAYPOINT_PATH_AS_TEAM : AI_ATTACKFOLLOW_WAYPOINT_PATH_AS_INDIVIDUALS) );

	// do this after setting it as the current state, as the max-shots-to-fire is reset in AttackState::onEnter()
	Weapon* weapon = getObject()->getCurrentWeapon();
	if (weapon)
		weapon->setMaxShotCount(maxShotsToFire);
}


//----------------------------------------------------------------------------------------
/**
 * Begin "seek and destroy"
 */
void AIUpdateInterface::privateHunt( CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	if (getObject()->isKindOf(KINDOF_PROJECTILE))
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_HUNT );
}

//----------------------------------------------------------------------------------------
/**
 * Begin "seek and destroy"
 */
void AIUpdateInterface::privateAttackArea( const PolygonTrigger *areaToGuard, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	if (getObject()->isKindOf(KINDOF_PROJECTILE))
		return;

	m_areaToGuard = areaToGuard;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	getStateMachine()->clear();
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_ATTACK_AREA);
}

//----------------------------------------------------------------------------------------
/**
 * Repair the given object
 */
void AIUpdateInterface::privateRepair( Object *obj, CommandSourceType cmdSource )
{

	// there is no "default" way for generic objects to repair each other
	return;
				
}

#ifdef ALLOW_SURRENDER
//----------------------------------------------------------------------------------------
/**
	* Pick up prisoner
	*/
void AIUpdateInterface::privatePickUpPrisoner( Object *prisoner, CommandSourceType cmdSource )
{

	// there is no "default" way for generic units to pick up prisoners
	return;

}
#endif

#ifdef ALLOW_SURRENDER
//----------------------------------------------------------------------------------------
/**
	* Return prisoners
	*/
void AIUpdateInterface::privateReturnPrisoners( Object *prison, CommandSourceType cmdSource )
{

	// there is no "default" way for generic units to return prisoners
	return;

}
#endif

//----------------------------------------------------------------------------------------
/**
	* Resume construction of object
	*/
void AIUpdateInterface::privateResumeConstruction( Object *obj, CommandSourceType cmdSource )
{

	// there is no "default" way for generic objects to resume construction
	return;

}

//----------------------------------------------------------------------------------------
/**
 * Get healed at the heal depot
 */
void AIUpdateInterface::privateGetHealed( Object *healDepot, CommandSourceType cmdSource )
{

  // sanity, if we can't get healed from here get outta here
	if( TheActionManager->canGetHealedAt( getObject(), healDepot, cmdSource ) == FALSE )
		return;

	// enter the heal dest for healing
	aiEnter( healDepot, cmdSource );

}

//----------------------------------------------------------------------------------------
/**
 * Get repaired at the repair depot
 */
void AIUpdateInterface::privateGetRepaired( Object *repairDepot, CommandSourceType cmdSource )
{

	// sanity, if we can't get repaired from here get out of here
	if( TheActionManager->canGetRepairedAt( getObject(), repairDepot, cmdSource ) == FALSE )
		return;

	// dock with the repair depot
	aiDock( repairDepot, cmdSource );

}

//----------------------------------------------------------------------------------------
/**
 * Enter the given object
 */
void AIUpdateInterface::privateEnter( Object *obj, CommandSourceType cmdSource )
{
	Object *me = getObject();
	if( me->isMobile() == FALSE )
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_NORMAL);

	if( TheActionManager->canEnterObject( me, obj, cmdSource, DONT_CHECK_CAPACITY ) )
	{
		getStateMachine()->clear();
		getStateMachine()->setGoalObject( obj );
		setLastCommandSource( cmdSource );
		getStateMachine()->setState( AI_ENTER );
	}
}

//----------------------------------------------------------------------------------------
/**
 * Dock with the given object
 */
void AIUpdateInterface::privateDock( Object *obj, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	getStateMachine()->clear();
	getStateMachine()->setGoalObject( obj );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_DOCK );
}

//----------------------------------------------------------------------------------------
void AIUpdateInterface::privateCombatDrop( Object *target, const Coord3D& pos, CommandSourceType cmdSource )
{
	DEBUG_CRASH(("default implementation, should never be called"));
	if( getObject()->getContain() )
	{
		getObject()->getContain()->removeAllContained(FALSE);
	}
}

//----------------------------------------------------------------------------------------
/**
 * Get out of whatever it is inside of
 */
void AIUpdateInterface::privateExit( Object *objectToExit, CommandSourceType cmdSource )
{
	Object *us = getObject();
	if (!objectToExit)
	{
		objectToExit = us->getContainedBy();

		if (!objectToExit)
			return;
	}
	else
	{
		// An object cannot get out of something it is not inside.  The order carries a container
		// with it, and a stale one - the transport it left last, a building it was told to leave
		// before somebody else pulled it out - used to be obeyed anyway.  Ask the container, not
		// the passenger: a tunnel network shares one list, so the mouth being unloaded is rarely
		// the mouth the passenger walked into.
		const ContainModuleInterface *contain = objectToExit->getContain();
		if (contain == NULL || !contain->isContained(us))
			return;
	}

  if ( objectToExit->isDisabledByType( DISABLED_SUBDUED ) )
    return;


	// we must go thru this state (rather than calling exitObjectViaDoor directly!), 
	// because a few containers might need to delay to allow
	// us to exit (eg, Chinooks must land), meaning we might have to wait a bit, and coordinate
	// with the container by actually NOTIFYING it that we want to exit...
	getStateMachine()->clear();
	getStateMachine()->setGoalObject( objectToExit );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_EXIT );
}

//----------------------------------------------------------------------------------------
/**
 * Get out of whatever it is inside of this frame
 */
void AIUpdateInterface::privateExitInstantly( Object *objectToExit, CommandSourceType cmdSource )
{
	Object *us = getObject();
	if (!objectToExit)
	{
		objectToExit = us->getContainedBy();

		if (!objectToExit)
			return;
	}
	else
	{
		// An object cannot get out of something it is not inside.  The order carries a container
		// with it, and a stale one - the transport it left last, a building it was told to leave
		// before somebody else pulled it out - used to be obeyed anyway.  Ask the container, not
		// the passenger: a tunnel network shares one list, so the mouth being unloaded is rarely
		// the mouth the passenger walked into.
		const ContainModuleInterface *contain = objectToExit->getContain();
		if (contain == NULL || !contain->isContained(us))
			return;
	}

  if ( objectToExit->isDisabledByType( DISABLED_SUBDUED ) )
    return;

	// we must go thru this state (rather than calling exitObjectViaDoor directly!), 
	// because a few containers might need to delay to allow
	// us to exit (eg, Chinooks must land), meaning we might have to wait a bit, and coordinate
	// with the container by actually NOTIFYING it that we want to exit...
	getStateMachine()->clear();
	getStateMachine()->setGoalObject( objectToExit );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_EXIT_INSTANTLY );
}


//----------------------------------------------------------------------------------------
/**
 * Get out of whatever it is inside of
 */
void AIUpdateInterface::doQuickExit( std::vector<Coord3D>* path )
{

	Bool locked = getStateMachine()->isLocked();
	getStateMachine()->unlock();

	// set path info
	getStateMachine()->setGoalPath( path );

	getStateMachine()->setTemporaryState( AI_FOLLOW_EXITPRODUCTION_PATH, 10*LOGICFRAMES_PER_SECOND);
	if (locked) {
		getStateMachine()->lock("Relocking in doQuickExit.");
	}
}

//----------------------------------------------------------------------------------------
/**
 * Empty its contents
 */
void AIUpdateInterface::privateEvacuate( Int exposeStealthUnits, CommandSourceType cmdSource )
{

  if ( getObject()->isDisabledByType( DISABLED_SUBDUED ) )
    return;


	ContainModuleInterface *contain = getObject()->getContain();
	if( contain )
	{
		if( exposeStealthUnits )
		{
			contain->markAllPassengersDetected();
		}
		contain->orderAllPassengersToExit( cmdSource, FALSE );
	}
}

//----------------------------------------------------------------------------------------
/**
 * Empty its contents this frame
 */
void AIUpdateInterface::privateEvacuateInstantly( Int exposeStealthUnits, CommandSourceType cmdSource )
{

  if ( getObject()->isDisabledByType( DISABLED_SUBDUED ) )
    return;


	ContainModuleInterface *contain = getObject()->getContain();
	if( contain )
	{
		if( exposeStealthUnits )
		{
			contain->markAllPassengersDetected();
		}
		contain->orderAllPassengersToExit( cmdSource, TRUE );
	}
}

// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::privateExecuteRailedTransport( CommandSourceType cmdSource )
{

	// there is no default implementation for this

}

//----------------------------------------------------------------------------------------
///< life altering state change, if this AI can do it
void AIUpdateInterface::privateGoProne( const DamageInfo *damageInfo, CommandSourceType )
{
	static NameKeyType proneModuleKey = TheNameKeyGenerator->nameToKey( "ProneUpdate" );
	ProneUpdate *proneModule = (ProneUpdate *)getObject()->findUpdateModule( proneModuleKey );

	if( proneModule )
		proneModule->goProne( damageInfo );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/**
 * Wander around
 */
void AIUpdateInterface::privateWander( const Waypoint *way, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_WANDER);

	getStateMachine()->clear();
	setLastCommandSource( cmdSource );
	getStateMachine()->setGoalWaypoint( way );
	getStateMachine()->setState( AI_WANDER );
	
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/**
 * Wander around
 */
void AIUpdateInterface::privateWanderInPlace( CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_WANDER);

	getStateMachine()->clear();
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_WANDER_IN_PLACE );
	
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/**
 * Panic
 */
void AIUpdateInterface::privatePanic( const Waypoint *way, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	//Resetting the locomotor here was initially added for scripting purposes. It has been moved
	//to the responsibility of the script to reset the locomotor before moving. This is needed because
	//other systems (like the battle drone) change the locomotor based on what it's trying to do, and
	//doesn't want to get reset when ordered to move.
	//chooseLocomotorSet(LOCOMOTORSET_PANIC);
	
	getStateMachine()->clear();
	setLastCommandSource( cmdSource );
	getStateMachine()->setGoalWaypoint( way );
	getStateMachine()->setState( AI_PANIC );
	
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/**
 * Busy
 */
void AIUpdateInterface::privateBusy( CommandSourceType cmdSource )
{
	getStateMachine()->clear();
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_BUSY );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/**
 * Guard the given spot
 */
void AIUpdateInterface::privateGuardPosition( const Coord3D *pos, GuardMode guardMode, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	if (getObject()->isKindOf(KINDOF_PROJECTILE))
		return;

	const UnsignedInt stateBefore = getStateMachine()->getCurrentStateID();		// (G110) for the log
	if (m_guardTargetType[1] == GUARDTARGET_NONE) {
		m_guardTargetType[1] = GUARDTARGET_LOCATION;
	} else {
		m_guardTargetType[0] = GUARDTARGET_LOCATION;
	}
	Coord3D adjPos = *pos;
	if (cmdSource==CMD_FROM_PLAYER) {
		// Clip to playable area.
		Region3D r;
		TheTerrainLogic->getExtent(&r);
		if (!r.isInRegionNoZ(&adjPos))
			adjPos = TheTerrainLogic->findClosestEdgePoint(&adjPos);
	}
	m_locationToGuard = adjPos;
	if (adjPos.x == 0.0f && adjPos.y == 0.0f)
		noteGuardOrderAtCorner( getObject(), cmdSource, stateBefore );		// (G110e) diagnostics
	m_guardMode = guardMode;
	// only a player's guard order carries a radius, set just before it arrives here
	if (cmdSource != CMD_FROM_PLAYER)
		m_guardRadius = 0.0f;

	getStateMachine()->clear();
	if (AIUpdate_guardOrderRules())		// (G110, rules generation 21): the order's kind set after the old state has gone
	{
		noteGuardOrderKept( getObject(), m_guardTargetType[1], GUARDTARGET_LOCATION, stateBefore );
		m_guardTargetType[1] = GUARDTARGET_LOCATION;
		m_guardTargetType[0] = GUARDTARGET_NONE;
	}
	// The guard machine moves on its own goal, so the outer one kept whatever the last order left
	// in it, (0,0,0) on a fresh unit. An ALT-queued move appends after the goal position and so
	// started its path from the map's corner.
	setGoalPositionClipped( &adjPos, cmdSource );
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_GUARD );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/**
 * Guard the given spot
 */
void AIUpdateInterface::privateGuardTunnelNetwork( GuardMode guardMode, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	if (getObject()->isKindOf(KINDOF_PROJECTILE))
		return;

	m_guardMode = guardMode;

	getStateMachine()->clear();
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_GUARD_TUNNEL_NETWORK );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/**
 * Guard the given spot
 */
void AIUpdateInterface::privateGuardObject( Object *objectToGuard, GuardMode guardMode, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	if (getObject()->isKindOf(KINDOF_PROJECTILE))
		return;

	const UnsignedInt stateBefore = getStateMachine()->getCurrentStateID();		// (G110) for the log
	if (m_guardTargetType[1] == GUARDTARGET_NONE) {
		m_guardTargetType[1] = GUARDTARGET_OBJECT;
	} else {
		m_guardTargetType[0] = GUARDTARGET_OBJECT;
	}
	m_guardMode = guardMode;
	m_objectToGuard = objectToGuard->getID();
	if (cmdSource != CMD_FROM_PLAYER)
		m_guardRadius = 0.0f;

	getStateMachine()->clear();
	if (AIUpdate_guardOrderRules())		// (G110, rules generation 21): the order's kind set after the old state has gone
	{
		noteGuardOrderKept( getObject(), m_guardTargetType[1], GUARDTARGET_OBJECT, stateBefore );
		m_guardTargetType[1] = GUARDTARGET_OBJECT;
		m_guardTargetType[0] = GUARDTARGET_NONE;
	}
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_GUARD );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/**
 * Guard the given spot
 */
void AIUpdateInterface::privateGuardArea( const PolygonTrigger *areaToGuard, GuardMode guardMode, CommandSourceType cmdSource )
{
	if (getObject()->isMobile() == FALSE)
		return;

	if (getObject()->isKindOf(KINDOF_PROJECTILE))
		return;

	const UnsignedInt stateBefore = getStateMachine()->getCurrentStateID();		// (G110) for the log
	if (m_guardTargetType[1] == GUARDTARGET_NONE) {
		m_guardTargetType[1] = GUARDTARGET_AREA;
	} else {
		m_guardTargetType[0] = GUARDTARGET_AREA;
	}
	m_areaToGuard = areaToGuard;
	m_guardMode = guardMode;
	m_guardRadius = 0.0f;		// the area is the radius

	Coord3D pos;
	m_areaToGuard->getCenterPoint(&pos);
	m_locationToGuard = pos;
	m_objectToGuard = INVALID_ID; //just in case.
	getStateMachine()->clear();
	if (AIUpdate_guardOrderRules())		// (G110, rules generation 21): the order's kind set after the old state has gone
	{
		noteGuardOrderKept( getObject(), m_guardTargetType[1], GUARDTARGET_AREA, stateBefore );
		m_guardTargetType[1] = GUARDTARGET_AREA;
		m_guardTargetType[0] = GUARDTARGET_NONE;
	}
	setLastCommandSource( cmdSource );
	getStateMachine()->setState( AI_GUARD );
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::privateHackInternet( CommandSourceType cmdSource )
{
	// We need to be able to hack in containers
//	if (getObject()->isMobile() == FALSE)
//		return;

	getStateMachine()->clear();
	setLastCommandSource( cmdSource );

	static NameKeyType key_HackInternetAIUpdate = NAMEKEY("HackInternetAIUpdate");
	HackInternetAIUpdate *ai = (HackInternetAIUpdate*)getObject()->findUpdateModule( key_HackInternetAIUpdate );
	if( ai )
	{
		ai->hackInternet();
	}
	else
	{
		DEBUG_CRASH(("Unit %s is expecting a 'Update = HackInternetAIUpdate' entry in FactionUnit.ini", getObject()->getTemplate()->getName().str() ) );
	}
}

/// if we are attacking "fromID", stop that and attack "toID" instead
void AIUpdateInterface::transferAttack(ObjectID fromID, ObjectID toID)
{
	Object *newTarget = TheGameLogic->findObjectByID( toID );

	if (m_currentVictimID == fromID)
		m_currentVictimID = toID;

	Object* goalObj = getStateMachine()->getGoalObject();
	if (goalObj && goalObj->getID() == fromID)
		getStateMachine()->setGoalObject( newTarget );

	//Transfer the turrets too this frame.
	for( Int i = 0; i < MAX_TURRETS; i++ )
	{
		goalObj = getTurretTargetObject( (WhichTurretType)i, FALSE );
		if( goalObj && goalObj->getID() == fromID )
		{
			setTurretTargetObject( (WhichTurretType)i, newTarget, TRUE );
		}
	}

}

//----------------------------------------------------------------------------------------------------------
/**
 * Indicate who we are attacking.
 */
void AIUpdateInterface::setCurrentVictim( const Object *victim )
{
	if (victim == NULL)
	{
		// be paranoid, in case we are called from dtors, etc.
		if (m_currentVictimID != INVALID_ID)
		{
			Object* self = getObject();
			Object* target = TheGameLogic->findObjectByID(m_currentVictimID);
			if (self != NULL && target != NULL)
			{
				AIUpdateInterface* targetAI = target->getAI();
				if (targetAI)
				{
					targetAI->addTargeter(self->getID(), FALSE);
				}
			}
		}

		m_currentVictimID = INVALID_ID;
	}
	else
	{
		// we don't add a targeter here, since we usually want to defer
		// that until we are actually aiming (as opposed to, say, approaching)
		// the victim.
		m_currentVictimID = victim->getID();
	}
}

//-------------------------------------------------------------------------------------------------
/** (G309) Where a flyer goes after goal, the spot its locomotor flies to: the rest of its path (a way round tall buildings has some
	more nodes) and the spots of the order after that; and what it attacks.  All of it is in the saved game. */
void AIUpdateInterface::lookFlightAhead( const Coord3D &goal, FlightAhead &ahead ) const
{
	ahead.spots = 0;
	ahead.attacks = FALSE;
	ahead.targetFlies = FALSE;
	ahead.reach = 0.0f;
	ahead.lands = FALSE;
	ahead.limit = -1.0f;

	const Object *victim = getCurrentVictim();
	const Coord3D *aim = victim != NULL ? victim->getPosition() : getCurrentVictimPos();
	if (aim != NULL)
	{
		ahead.attacks = TRUE;
		ahead.target = *aim;
		ahead.targetFlies = victim != NULL && victim->isAirborneTarget();
		const Weapon *weapon = getObject()->getCurrentWeapon();
		if (weapon != NULL)
			ahead.reach = weapon->getAttackRange( getObject() );
	}
	if (m_locomotorGoalType != POSITION_ON_PATH || m_path == NULL)
		return;
	ahead.spots = m_path->getFlightNodesAfter( goal, ahead.spot, FlightAhead::SPOTS_MOST );

	// an order along several spots: those after the one this path leads to
	const AIStateMachine *machine = getStateMachine();
	if (machine->getCurrentStateID() != AI_FOLLOW_PATH)
		return;
	const Coord3D *end = ahead.spots > 0 ? &ahead.spot[ ahead.spots - 1 ] : &goal;
	const Int size = machine->getGoalPathSize();
	Int next = 0;
	while (next < size && (fabs( machine->getGoalPathPosition( next )->x - end->x ) > 1.0f || fabs( machine->getGoalPathPosition( next )->y - end->y ) > 1.0f))
		++next;
	for (++next; next < size && ahead.spots < FlightAhead::SPOTS_MOST; ++next)
		ahead.spot[ ahead.spots++ ] = *machine->getGoalPathPosition( next );
}

//-------------------------------------------------------------------------------------------------
/**
 * Who is our current victim?
 */
Object *AIUpdateInterface::getCurrentVictim( void ) const
{
	if (m_currentVictimID != INVALID_ID)
		return TheGameLogic->findObjectByID( m_currentVictimID );

	return NULL;
}

//-------------------------------------------------------------------------------------------------
/**
	Whether something in contain is already shooting at victim and can do it without its carrier
	turning: a rider whose gun is on a turret that turns (a Helix's gattling cannon), a passenger
	allowed to fire out (the infantry in a Helix's bunker), or the same inside the rider (the Infantry
	General's Helix bunker holds its infantry itself). No turret in this tree limits its arc, so such a
	gun reaches the victim from any heading.
*/
static Bool AIUpdate_containsGunOn( ContainModuleInterface *contain, const Object *victim )
{
	const Object *rider = contain->friend_getRider();
	if (rider)
	{
		const AIUpdateInterface *riderAI = rider->getAI();
		if (riderAI && riderAI->getCurrentVictim() == victim)
		{
			WhichTurretType tur = riderAI->getWhichTurretForCurWeapon();
			if (tur != TURRET_INVALID && riderAI->getTurretTurnRate(tur) != 0.0f)
				return TRUE;
		}
		if (rider->getContain() && AIUpdate_containsGunOn(rider->getContain(), victim))
			return TRUE;
	}

	const ContainedItemsList *passengers = contain->getContainedItemsList();
	for (ContainedItemsList::const_iterator it = passengers->begin(); it != passengers->end(); ++it)
	{
		const Object *passenger = *it;
		const AIUpdateInterface *passengerAI = passenger->getAI();
		if (passengerAI && passenger->isKindOf(KINDOF_INFANTRY) && contain->isPassengerAllowedToFire(passenger->getID())
				&& passengerAI->getCurrentVictim() == victim)
			return TRUE;
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
/// whether something this unit carries is already shooting at victim from any heading (AIUpdate_containsGunOn)
Bool AIUpdateInterface::isCarriedGunOn( const Object *victim ) const
{
	ContainModuleInterface *contain = getObject()->getContain();
	return contain && AIUpdate_containsGunOn(contain, victim);
}

//-------------------------------------------------------------------------------------------------
/**
	A helicopter, or a vehicle whose gun is on a turret, told to move in the middle of a fight keeps
	shooting what it was attacking while it moves. The attack is ending (AIAttackState::onExit), so
	remember its victim; updateWithdrawTarget then holds the turret on it for as long as the unit is
	on a plain move. Only a unit that already had a victim: a move order never picks a new target.
*/
void AIUpdateInterface::noteWithdrawTarget( const Object *victim )
{
	if (victim && m_curLocomotor
			&& (m_curLocomotor->isHelicopter(getObject()) || getWhichTurretForCurWeapon() != TURRET_INVALID))
	{
		m_withdrawTargetID = victim->getID();
		m_withdrawFrame = TheGameLogic->getFrame();
	}
}

//-------------------------------------------------------------------------------------------------
/**
	Hold the turret the current weapon is on (the Comanche's does not turn, so its nose stays on the
	target and it backs or slides away) on the remembered target, every frame of a plain move, while
	the target is alive, attackable and in range. The first frame any of that fails, or a frame is
	missed, the turret lets go and the helicopter flies the move as it would have. The move itself is
	never touched.
*/
void AIUpdateInterface::updateWithdrawTarget()
{
	if (m_withdrawTargetID == INVALID_ID)
		return;

	Object *obj = getObject();
	UnsignedInt now = TheGameLogic->getFrame();
	Object *target = TheGameLogic->findObjectByID(m_withdrawTargetID);
	StateID state = getStateMachine()->getCurrentStateID();
	Bool hold = (state == AI_MOVE_TO || state == AI_FOLLOW_PATH) && now <= m_withdrawFrame + 1
		&& target && !target->isEffectivelyDead();
	// the attack state picked the weapon; with it gone, a pod reloading would hold the gun silent
	if (hold)
		obj->chooseBestWeaponForTarget(target, PREFER_MOST_DAMAGE, getLastCommandSource());
	WhichTurretType tur = getWhichTurretForCurWeapon();
	Weapon *weapon = obj->getCurrentWeapon();

	hold = hold && tur != TURRET_INVALID && weapon && weapon->isWithinAttackRange(obj, target);
	if (hold)
	{
		// the same test the turret applies to a target it already has: stealth, a changed side
		CanAttackResult result = obj->getAbleToAttackSpecificObject(ATTACK_CONTINUED_TARGET, target, getLastCommandSource());
		hold = result == ATTACKRESULT_POSSIBLE || result == ATTACKRESULT_POSSIBLE_AFTER_MOVING;
	}
	if (hold)
	{
		m_withdrawFrame = now;
		setTurretTargetObject(tur, target, FALSE);
		return;
	}

	// a new attack on the same target owns the turret now; letting go would drop its aim for a frame
	if (target && tur != TURRET_INVALID && getTurretTargetObject(tur, FALSE) == target && getCurrentVictim() != target)
		setTurretTargetObject(tur, NULL, FALSE);
	m_withdrawTargetID = INVALID_ID;
}

// if we are attacking a position (and NOT an object), return it. otherwise return null.
const Coord3D *AIUpdateInterface::getCurrentVictimPos( void ) const
{
	if (getObject()->testStatus(OBJECT_STATUS_IS_ATTACKING))
	{
		if (m_currentVictimID == INVALID_ID)
		{
			return getStateMachine()->getGoalPosition();
		}
	}

	return NULL;
}


/**
 * Set the behavior modifier for this agent
 */
void AIUpdateInterface::setAttitude( AttitudeType tude )
{
	m_attitude = tude;
}

/**
 * Get the current behavior modifier state	
 */
AttitudeType AIUpdateInterface::getAttitude( void ) const
{
	return m_attitude;
}

/**
 * Return the current state the AI is in.
 */
AIStateType AIUpdateInterface::getAIStateType() const
{
	return (AIStateType)getStateMachine()->getCurrentStateID();
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::ignoreObstacle( const Object *obj )
{
	m_ignoreObstacleID = obj ? obj->getID() : INVALID_ID;
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::ignoreObstacleID( ObjectID id )
{
	m_ignoreObstacleID = id;
}

//-------------------------------------------------------------------------------------------------
ObjectID AIUpdateInterface::getIgnoredObstacleID( void ) const
{ 
	return m_ignoreObstacleID; 
}

//-------------------------------------------------------------------------------------------------
Object* AIUpdateInterface::getEnterTarget()
{
	AIStateType stateType = getAIStateType();

	if( stateType != AI_ENTER && 
			stateType != AI_GUARD_TUNNEL_NETWORK &&
			stateType != AI_GET_REPAIRED )
		return NULL;

	return getStateMachine()->getGoalObject();
}

//-------------------------------------------------------------------------------------------------
void AIUpdateInterface::setLastCommandSource( CommandSourceType source )
{
	m_lastCommandSource = source; 
}

//-------------------------------------------------------------------------------------------------
UnsignedInt AIUpdateInterface::getMoodMatrixValue( void ) const
{
	UnsignedInt returnVal = 0;
	// seems like a weird way to get my controlling object, but I don't see another
	if (!getStateMachine()) 
	{
		return returnVal;
	}
	
	const Object *owner = getObject();
	Player *player = owner->getControllingPlayer();

	if (!player) 
	{
		return returnVal;
	}
	
	if (player->getPlayerType() == PLAYER_HUMAN) 
	{
		returnVal |= MM_Controller_Player;
		// Human units don't have a mood.

	} 
	else 
	{
		returnVal |= MM_Controller_AI;
		switch (getAttitude())
		{
			case AI_SLEEP:			returnVal |= MM_Mood_Sleep; break;
			case AI_PASSIVE:		returnVal |= MM_Mood_Passive; break;
			case AI_NORMAL:			returnVal |= MM_Mood_Normal; break;
			case AI_ALERT:			returnVal |= MM_Mood_Alert; break;
			case AI_AGGRESSIVE:	returnVal |= MM_Mood_Aggressive; break;
			default: 
				DEBUG_CRASH(("Unknown mood '%d' in getMoodMatrixValue. (Team '%s'). Using normal. (jkmcd)", getAttitude(), getObject()->getTeam()->getName().str() ));
				returnVal |= MM_Mood_Normal;
				break;
		}
	}

	if (getLocomotorSet().getValidSurfaces() & LOCOMOTORSURFACE_AIR) 
	{
		returnVal |= MM_UnitType_Air;
	} 
	else 
	{
		if (m_turretAI[0] != NULL) 
		{
			returnVal |= MM_UnitType_Turreted;
		} 
		else 
		{
			returnVal |= MM_UnitType_NonTurreted;
		}
	}

	return returnVal;
}

//-------------------------------------------------------------------------------------------------
UnsignedInt AIUpdateInterface::getMoodMatrixActionAdjustment( MoodMatrixAction action ) const
{
	// Angry Mob Members (but not Nexi) are never subject to moods. In particular,
	// they must never, ever, ever convert a move into an attack move, or Bad Things
	// will happend, since MobMemberSlavedUpdate expects a moveto to remain a moveto.
	// Mark L sez that members do not, in fact, need any mood adjustment whatsoever,
	// since the mood of the nexus wants to control all this anyway. Unfortunately, there
	// is no KINDOF_MOB_MEMBER, and we don't want to add one at the eleventh hour...
	// this, however, is a unique and safe combination that applies only to mob members. (srj)
	if (getObject()->isKindOf(KINDOF_INFANTRY) && getObject()->isKindOf(KINDOF_IGNORED_IN_GUI))
	{
		return MAA_Action_Ok;
	}

	UnsignedInt moodMatrix = getMoodMatrixValue();
	UnsignedInt returnVal = 0;

	if (moodMatrix & MM_Controller_Player) 
	{
		// Player-controlled units can always do actions (from a mood perspective, at any rate)
		returnVal = MAA_Action_Ok;
		return returnVal;
	}

	returnVal = MAA_Action_Ok;
	switch (action)
	{
		case MM_Action_Idle: 
		{
			switch( moodMatrix & MM_Mood_Bitmask )
			{
				case MM_Mood_Sleep:				returnVal = MAA_Action_Ok | MAA_Affect_Range_IgnoreAll; break;
				case MM_Mood_Passive:			returnVal = MAA_Action_Ok | MAA_Affect_Range_WaitForAttack; break;
				case MM_Mood_Normal:			returnVal = MAA_Action_Ok; break;
				case MM_Mood_Alert:				returnVal = MAA_Action_Ok | MAA_Affect_Range_Alert; break;
				case MM_Mood_Aggressive:	returnVal = MAA_Action_Ok | MAA_Affect_Range_Aggressive; break;
			}
			break;
		}
		case MM_Action_Move:
		{
			switch( moodMatrix & MM_Mood_Bitmask )
			{
				case MM_Mood_Sleep:				returnVal = MAA_Action_To_Idle | MAA_Affect_Range_IgnoreAll; break;
				case MM_Mood_Passive:			returnVal = MAA_Action_Ok | MAA_Affect_Range_WaitForAttack; break;
				case MM_Mood_Normal:			returnVal = MAA_Action_Ok; break;
				case MM_Mood_Alert:				returnVal = MAA_Action_To_AttackMove | MAA_Affect_Range_Alert; break;
				case MM_Mood_Aggressive:	returnVal = MAA_Action_To_AttackMove | MAA_Affect_Range_Aggressive; break;
			}
			break;
		}
		case MM_Action_Attack:
		{
			switch( moodMatrix & MM_Mood_Bitmask )
			{
				case MM_Mood_Sleep:				returnVal = MAA_Action_To_Idle | MAA_Affect_Range_IgnoreAll; break;
				case MM_Mood_Passive:			returnVal = MAA_Action_Ok; break;
				case MM_Mood_Normal:			returnVal = MAA_Action_Ok; break;
				case MM_Mood_Alert:				returnVal = MAA_Action_Ok; break;
				case MM_Mood_Aggressive:	returnVal = MAA_Action_Ok; break;
			}
			break;
		}
		case MM_Action_AttackMove:
		{
			switch( moodMatrix & MM_Mood_Bitmask )
			{
				case MM_Mood_Sleep:				returnVal = MAA_Action_To_Idle | MAA_Affect_Range_IgnoreAll; break;
				case MM_Mood_Passive:			returnVal = MAA_Action_Ok; break;
				case MM_Mood_Normal:			returnVal = MAA_Action_Ok; break;
				case MM_Mood_Alert:				returnVal = MAA_Action_Ok | MAA_Affect_Range_Alert; break;
				case MM_Mood_Aggressive:	returnVal = MAA_Action_Ok | MAA_Affect_Range_Aggressive; break;
			}
			break;
		}
	};

	return returnVal;
}

//----------------------------------------------------------------------------------------------
void AIUpdateInterface::wakeUpAndAttemptToTarget( void )
{
	if (!isIdle()) {
		return;
	}

	UnsignedInt now = TheGameLogic->getFrame();
	m_nextMoodCheckTime = now;
	m_randomlyOffsetMoodCheck = TRUE;
}

//----------------------------------------------------------------------------------------------
/**
 * Reset when we should next look for a target. Usually called by *Idle::onEnter
 */
void AIUpdateInterface::resetNextMoodCheckTime()
{
	UnsignedInt now = TheGameLogic->getFrame();
	m_nextMoodCheckTime = now + TheAI->getAiData()->m_forceIdleFramesCount;
	m_randomlyOffsetMoodCheck = TRUE;
}

//----------------------------------------------------------------------------------------------
void AIUpdateInterface::setNextMoodCheckTime( UnsignedInt frame )
{
	m_nextMoodCheckTime = frame;
	m_randomlyOffsetMoodCheck = false;
}



Bool AIUpdateInterface::canAutoAcquireWhileStealthed() const 
{ 
  if ( getObject() && getObject()->getStealth() && getObject()->getStealth()->isGrantedBySpecialPower() )
    return TRUE;
  return getAIUpdateModuleData()->m_autoAcquireEnemiesWhenIdle & AAS_Idle_Stealthed;
}


//----------------------------------------------------------------------------------------------
/**
 * Return the next object that our mood suggests we should attack.
 */
/** How far past its own reach a unit on attack move looks for something to stop for. */
static const Real ATTACK_MOVE_SEARCH_SCALE = 1.5f;

/** Cosine of half the forward arc an aircraft on attack move will turn for.  0.5 is sixty degrees
	* either side of the nose; written as the cosine because the test below is done squared, which is
	* what keeps a trig call out of the simulation - see Lib/Trig.h. */
static const Real AIRCRAFT_FORWARD_ARC_COS = 0.5f;

//-------------------------------------------------------------------------------------------------
/** An aircraft looks where it is going.
	*
	* It cannot stop, it turns in a wide circle, and a target off to one side or behind it is one it
	* has to come all the way round for - which is how a flight of bombers ends up orbiting a corner
	* of the map instead of arriving anywhere.  So the long look is forward only: inside the arc the
	* full attack-move distance, outside it no further than the aircraft can already shoot, which
	* still lets it take something it happens to be passing. */
//-------------------------------------------------------------------------------------------------
class PartitionFilterForwardArc : public PartitionFilter
{
private:
	const Object *m_self;
	Real m_sideRangeSqr;			///< how far it will look outside the arc

public:
	PartitionFilterForwardArc( const Object *self, Real sideRange )
		: m_self( self ), m_sideRangeSqr( sideRange * sideRange )
	{ }

	virtual Bool allow( Object *other )
	{
		if( other == NULL || m_self == NULL )
			return FALSE;

		const Coord3D *myPos = m_self->getPosition();
		const Coord3D *hisPos = other->getPosition();
		const Real dx = hisPos->x - myPos->x;
		const Real dy = hisPos->y - myPos->y;
		const Real distSqr = dx * dx + dy * dy;

		// close enough to shoot without turning at all: take it wherever it is
		if( distSqr <= m_sideRangeSqr )
			return TRUE;
		if( distSqr < 0.01f )
			return TRUE;

		//
		// dot / dist >= cos(arc), squared on both sides so there is no square root and no cosine in
		// here at all: the simulation has to give the same answer on every machine in the game, and
		// the runtime's own maths does not (Lib/Trig.h).  The sign test is what squaring costs.
		//
		const Coord3D *myDir = m_self->getUnitDirectionVector2D();
		const Real dot = myDir->x * dx + myDir->y * dy;
		if( dot <= 0.0f )
			return FALSE;			// behind us

		return ( dot * dot ) >= ( AIRCRAFT_FORWARD_ARC_COS * AIRCRAFT_FORWARD_ARC_COS * distSqr );
	}

#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterForwardArc"; }
#endif
};

//-------------------------------------------------------------------------------------------------
/** A ground unit looks as far as the high ground lets it shoot: the scan runs out to the largest
	* reach any height could give, and this cuts each enemy back to the reach its own height gives. */
//-------------------------------------------------------------------------------------------------
class PartitionFilterElevatedReach : public PartitionFilter
{
private:
	const Object *m_self;
	Real m_range;			///< the search distance on flat ground

public:
	PartitionFilterElevatedReach( const Object *self, Real range )
		: m_self( self ), m_range( range )
	{ }

	virtual Bool allow( Object *other )
	{
		const Real reach = Weapon_elevatedRange( m_self, m_range, other->getPosition()->z );
		return ThePartitionManager->getDistanceSquared( m_self, other, FROM_BOUNDINGSPHERE_2D ) <= reach * reach;
	}

#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterElevatedReach"; }
#endif
};

Object* AIUpdateInterface::getNextMoodTarget( Bool calledByAI, Bool calledDuringIdle, Bool allowOutOfWeaponRangeTargets, Bool requireWithinWeaponRange )
{
	Object *obj = getObject();

	// if we're dead, we can't attack
	if (obj->isEffectivelyDead()) 
		return NULL;

	if (obj->testStatus(OBJECT_STATUS_IS_USING_ABILITY)) {
		return NULL;  // we are doing a special ability.  Shouldn't auto-acquire a target at this time.  jba.
	}

	const AIUpdateModuleData* d = getAIUpdateModuleData();
	
	if (calledDuringIdle)
	{
		if ((d->m_autoAcquireEnemiesWhenIdle & AAS_Idle) == 0) 
		{
			return NULL;
		}
	}

// srj sez: this should ignore calledDuringIdle, despite what the name of the bit implies.
	if (isAttacking() && BitTest(d->m_autoAcquireEnemiesWhenIdle, AAS_Idle_Not_While_Attacking))
	{
		return NULL;
	}

	//Check if unit is stealthed... is so we won't acquire targets unless he has
	//AutoAcquireWhenIdle = Yes Stealthed.
	if ( calledDuringIdle )
	{
		if( obj->getStatusBits().test( OBJECT_STATUS_STEALTHED ) ) 
		{
			if( !canAutoAcquireWhileStealthed() ) 
			{
  			const Object *container = obj->getContainedBy();
  			if( ! (container && container->getContain()->isPassengerAllowedToFire()) )
  			{
					// Sorry, stealthed and not allowed to idle fire when stealthed.
					// Being in a firing container is an exception to this veto.
  				return NULL;
  			}
			}
		}
	}

	UnsignedInt now = TheGameLogic->getFrame();

	// Check if team auto targets same victim.
	Object *teamVictim = NULL;
	if (calledByAI && obj->getTeam()->getPrototype()->getTemplateInfo()->m_attackCommonTarget) 
	{
		teamVictim = obj->getTeam()->getTeamTargetObject();
		if (teamVictim) {
			// Make sure we can attack the team victim.  Mixed teams can acquire aircraft, and units
			// like toxin tractors shouldn't acquire aircraft. jba. [8/27/2003]
			CanAttackResult result = obj->getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, teamVictim, CMD_FROM_AI );
			if( result != ATTACKRESULT_POSSIBLE && result != ATTACKRESULT_POSSIBLE_AFTER_MOVING ) {
				teamVictim = NULL; // Can't attack him. jba [8/27/2003]
			}
		}
		
		if (teamVictim && getAttitude()>=AI_NORMAL) 
			return teamVictim;
	}

	DEBUG_ASSERTCRASH(m_nextMoodCheckTime != 0, ("m_nextMoodCheckTime should never be zero here."));

	if (calledByAI)
	{
		// make sure it's time to check again.
		if (now < m_nextMoodCheckTime)
			return NULL;

		Int checkRate = d->m_moodAttackCheckRate;
		m_nextMoodCheckTime = now + checkRate;
		if (m_randomlyOffsetMoodCheck)
		{
			Int halfRate = checkRate >> 1;
			m_nextMoodCheckTime = (UnsignedInt)((Int)m_nextMoodCheckTime + GameLogicRandomValue(-halfRate, halfRate));
			m_randomlyOffsetMoodCheck = FALSE;
		}

		// (G150) looked for before this tick began, when it was asked for the same way as the last time
		const UnsignedByte how = (UnsignedByte)( MOOD_ASK_AI | ( calledDuringIdle ? MOOD_ASK_IDLE : 0 )
			| ( allowOutOfWeaponRangeTargets ? MOOD_ASK_FAR : 0 ) | ( requireWithinWeaponRange ? MOOD_ASK_NEAR : 0 ) );
		const Bool asBefore = how == m_moodLookHow;
		m_moodLookHow = how;
		Object *ahead = NULL;
		if (asBefore && takeTargetLook( TARGET_LOOK_MOOD, ahead ))
			return ahead;
	}

	return searchMoodTarget( calledByAI, calledDuringIdle, allowOutOfWeaponRangeTargets, requireWithinWeaponRange );
}

//----------------------------------------------------------------------------------------------
/** (G150) getNextMoodTarget's search, once it is to look: reads the game and changes nothing, so it can be made ahead of the
	* unit's turn (lookForTargetsAhead). */
Object* AIUpdateInterface::searchMoodTarget( Bool calledByAI, Bool calledDuringIdle, Bool allowOutOfWeaponRangeTargets, Bool requireWithinWeaponRange )
{
	Object *obj = getObject();
	const AIUpdateModuleData* d = getAIUpdateModuleData();

	// Use Guard Outer, which typically corresponds to the total range
	Real rangeToFindWithin = TheAI->getAdjustedVisionRangeForObject(obj, AI_VISIONFACTOR_OWNERTYPE | AI_VISIONFACTOR_MOOD);

	//
	// A caller that closes with what it finds (attack move) measures the search against its own
	// weapon rather than against its eyes.  The two have nothing to do with each other - artillery
	// outranges its vision, a scout sees far further than it can shoot - so a unit whose weapon
	// outranged its sight found nothing this way and walked past everything it was ordered to kill,
	// while a unit that sees a long way stopped for things it would spend a minute driving to.
	// Half as far again as it can shoot: far enough to turn and close, near enough that a column
	// does not scatter after everything on the horizon.
	//
	if (allowOutOfWeaponRangeTargets)
	{
		const Real weaponRange = obj->getLargestWeaponRange();
		if (weaponRange > 0.0f)
			rangeToFindWithin = weaponRange * (requireWithinWeaponRange ? 1.0f : ATTACK_MOVE_SEARCH_SCALE);
	}

	// Turkiye's artillery sees 100 and shoots 600: it takes what a spotter shows its player, out to its
	// weapon's reach.  The fog filter below is what keeps that to targets the team actually sees, or
	// that a radar of its player or an ally tracks moving in the fog (RadarCoverageBehavior::isTracked).
	const Bool beyondVision = obj->getTemplate()->acquiresBeyondVision();
	if (beyondVision)
		rangeToFindWithin = max(rangeToFindWithin, obj->getLargestWeaponRange());

	if (rangeToFindWithin <= 0.0f)
		return NULL;

	//If we are contained by an object, add it's bounding radius so that large buildings can auto acquire everything in
	//outer ranges. Calculating this from the center is bad... although this code makes it possible to acquire a target
	//outside of range, but in that case, it'll just fail and continue.
	const Object *container = obj->getContainedBy();
	if( container )
	{
		rangeToFindWithin += container->getGeometryInfo().getBoundingCircleRadius();
	}

	UnsignedInt moodMatrixVal = getMoodMatrixValue();
	if ((moodMatrixVal & MM_Controller_AI) && (moodMatrixVal & MM_Mood_Passive)) 
	{
		BodyModuleInterface *bmi = obj->getBodyModule();
		if (!bmi)
			return NULL;

		//Kris: August 26, 2003
		//Do not allow units that healed me to get acquired! They are our friends!!!
		if( bmi->getLastDamageInfo()->in.m_damageType != DAMAGE_HEALING )
		{
			return TheGameLogic->findObjectByID(bmi->getLastDamageInfo()->in.m_sourceID);
		}
	}
	UnsignedInt flags = AI::CAN_ATTACK;
	if (TheAI->getAiData()->m_attackUsesLineOfSight) {
		if (obj->isKindOf(KINDOF_ATTACK_NEEDS_LINE_OF_SIGHT)) {
			flags |= AI::CAN_SEE;
		}
	}

	if (TheAI->getAiData()->m_attackIgnoreInsignificantBuildings) {
		flags |= AI::IGNORE_INSIGNIFICANT_BUILDINGS; 
	}
	
	//
	// Idle auto-acquire ignores buildings unless the unit is one of the few with AttackBuildings in
	// its AutoAcquireEnemiesWhenIdle, which is right for a unit standing around, and wrong for an
	// attack move: the player pointed at the enemy base and the group walked through it without
	// firing at a single structure.  A caller that closes with what it finds takes buildings too;
	// the CAN_ATTACK filter still rejects the ones this unit's weapons cannot hurt.
	//
	if( (d->m_autoAcquireEnemiesWhenIdle & AAS_Idle_Attack_Buildings) || allowOutOfWeaponRangeTargets )
	{
		flags |= AI::ATTACK_BUILDINGS;
	}

	// if we're called by AI, and are human controlled, then our AI will not
	// allow us to pursue the target. therefore, we should ensure that we only
	// look for targets that are already within attack range (as opposed to vision range).
	// The caller can lift that restriction (attack move does) when it will actually close
	// with what it finds instead of driving past it, and so does a unit the player has put on the
	// aggressive stance, which goes after what it sees (AIAttackApproachTargetState lets it).
	if (calledByAI && !allowOutOfWeaponRangeTargets && !m_aggressiveStance
			&& obj->getControllingPlayer()->getPlayerType() == PLAYER_HUMAN)
	{
		flags |= AI::WITHIN_ATTACK_RANGE;
	}

	// ... and a caller that has been told not to move at all right now takes only what it can shoot
	// from where it stands, whoever is playing.
	if (requireWithinWeaponRange)
	{
		flags |= AI::WITHIN_ATTACK_RANGE;
	}
	
	//
	// Instead of shroud affecting the ability to attack, it affects the ability to target.
	// The same checks apply as the old WeaponSet check (now commented out, search for getShroudedStatus)
	//
	// This used to carry "&& getPlayerType() == PLAYER_HUMAN", which is not a balance knob but a
	// hard if on who is playing: a computer player's units auto-acquired targets standing in fog it
	// could not see, and a human player's could not.  UNFOGGED is the only thing that engages
	// PartitionFilterFreeOfFog, and getNextMoodTarget is the shared path - attack states, guard, mob
	// members and base defence turrets all route through here - so the exemption covered every one
	// of them.  The AI now sees what a player sees, which is also what makes stealth work against it.
	//
	// A computer player in a mission, a Challenge or on a player's own map keeps EA's exemption:
	// those maps and their scripts were made for an opponent whose units see into the fog.  On an
	// official or random map every computer player, the civilians too, plays by the rule above.
	const Player *controller = obj->getControllingPlayer();
	if( controller && ( beyondVision ||
			( calledByAI && ( controller->getPlayerType() == PLAYER_HUMAN || controller->isForkMapComputer() ) ) ) )
	{
		flags |= AI::UNFOGGED;
	}

	//
	// Every caller picks what its weapons kill best for the time it takes rather than the nearest
	// thing (see aiTargetTier): a Humvee the Technical, a tank the tank, and whoever is shooting it
	// before anything it would have to drive to.
	//
	flags |= AI::PREFER_BEST_TARGET;

	//
	// ... and an aircraft only makes that long look forward - see PartitionFilterForwardArc.
	//
	PartitionFilterForwardArc filterArc( obj, obj->getLargestWeaponRange() );
	PartitionFilterElevatedReach filterHeight( obj, rangeToFindWithin );
	PartitionFilter *arc = NULL;
	if( allowOutOfWeaponRangeTargets && obj->isKindOf( KINDOF_AIRCRAFT ) )
		arc = &filterArc;
	else if( !obj->isKindOf( KINDOF_AIRCRAFT ) )
	{
		arc = &filterHeight;
		rangeToFindWithin += Weapon_elevationRangeBonus( rangeToFindWithin, FLT_MAX );
	}

	// (G115f) logging only: the idle mood scans' cost by template (AI SCANS lines in the 84:2 window)
	extern Int TheLastEnemyScanCandidates;
	Int64 scanStart = 0;
	if( TheAISleepProbeOn )
	{
		TheLastEnemyScanCandidates = 0;
		scanStart = Clock_Ticks();
	}
	Object *newVictim = TheAI->findClosestEnemy(obj, rangeToFindWithin, flags, getAttackInfo(), arc);
	if( TheAISleepProbeOn )
		AIUpdate_noteMoodScan( obj->getTemplate(), calledDuringIdle, Clock_Ticks() - scanStart, TheLastEnemyScanCandidates, newVictim != NULL );

/*
DEBUG_LOG(("GNMT frame %d: %s %08lx (con %s %08lx) uses range %f, flags %08lx, %s finds %s %08lx\n",
	now,
	obj->getTemplate()->getName().str(),
	obj,
	container ? container->getTemplate()->getName().str() : "",
	container,
	rangeToFindWithin,
	flags,
	getAttackInfo() != NULL && getAttackInfo() != TheScriptEngine->getDefaultAttackInfo() ? "ATTACKINFO," : "",
	newVictim ? newVictim->getTemplate()->getName().str() : "",
	newVictim
));
*/

	if (newVictim)
	{
		CRCDEBUG_LOG(("AIUpdateInterface::getNextMoodTarget() - %d is attacking %d\n", obj->getID(), newVictim->getID()));
/*
srj debug hack. ignore.
Int ot = getTmpValue();
if (ot!=0&&now>ot&&now-ot<=4)
ot=ot;
setTmpValue(now);
*/
	}

	return newVictim;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::hasNationalism() const
{
	const Player *player = getObject()->getControllingPlayer();
	if( player )
	{
		///@todo Find a better way to represent nationalism without hardcoding here (CBD)
		static const UpgradeTemplate *nationalismTemplate = TheUpgradeCenter->findUpgrade( "Upgrade_Nationalism" );
		DEBUG_ASSERTCRASH( nationalismTemplate != NULL, ("AIUpdateInterface::hasNationalism - Nationalism upgrade not found\n") );
		if( nationalismTemplate )
			return player->hasUpgradeComplete( nationalismTemplate );
	}
	return FALSE;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::hasFanaticism() const
{
	const Player *player = getObject()->getControllingPlayer();
	if( player )
	{
		///@todo Find a better way to represent fanaticism without hardcoding here (MAL)
		static const UpgradeTemplate *fanaticismTemplate = TheUpgradeCenter->findUpgrade( "Upgrade_Fanaticism" );
		DEBUG_ASSERTCRASH( fanaticismTemplate != NULL, ("AIUpdateInterface::hasFanaticism - Fanaticism upgrade not found\n") );
		if( fanaticismTemplate )
			return player->hasUpgradeComplete( fanaticismTemplate );
	}
	return FALSE;
}

// ------------------------------------------------------------------------------------------------
// the horde module that owns the bonus tells us what it sees, instead of us walking every behavior
// module of the object to work it out again.
// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::evaluateMoraleBonus( Bool inHorde, Bool allowNationalism, HordeActionType type )
{
#ifdef ALLOW_DEMORALIZE
	if( isDemoralized() )
	{
		Object *us = getObject();

		us->setWeaponBonusCondition( WEAPONBONUSCONDITION_DEMORALIZED );

		// a demoralized unit gets none of the three bonuses
		us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_HORDE );
		us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_NATIONALISM );
		us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_FANATICISM );

		Drawable *draw = us->getDrawable();
		if( draw && !us->isKindOf( KINDOF_PORTABLE_STRUCTURE ) )
			draw->setTerrainDecal( TERRAIN_DECAL_DEMORALIZED );

		return;
	}

	getObject()->clearWeaponBonusCondition( WEAPONBONUSCONDITION_DEMORALIZED );
#endif

	//Lorenzen temporarily disabled, since it fights with the horde buff
	//Drawable *draw = getObject()->getDrawable();
	//if ( draw && !getObject()->isKindOf( KINDOF_PORTABLE_STRUCTURE ) )
	//	draw->setTerrainDecal(TERRAIN_DECAL_NONE);

	switch( type )
	{
		case HORDEACTION_HORDE:
			evaluateNationalismBonusClassic( inHorde, allowNationalism );
			break;

		case HORDEACTION_HORDE_FIXED:
			evaluateNationalismBonus( inHorde, allowNationalism );
			break;
	}
}

// ------------------------------------------------------------------------------------------------
// the classic rule: nationalism and fanaticism are granted while the upgrades are owned and are
// never taken away again, even when the horde breaks up.
// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::evaluateNationalismBonusClassic( Bool inHorde, Bool allowNationalism )
{
	Object *us = getObject();

	if( inHorde )
		us->setWeaponBonusCondition( WEAPONBONUSCONDITION_HORDE );
	else
		us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_HORDE );

	if( allowNationalism && hasNationalism() )
	{
		us->setWeaponBonusCondition( WEAPONBONUSCONDITION_NATIONALISM );

		// FOR THE NEW GC INFANTRY GENERAL
		if( hasFanaticism() )
			us->setWeaponBonusCondition( WEAPONBONUSCONDITION_FANATICISM );
		else
			us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_FANATICISM );
	}
	else
		us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_NATIONALISM );
}

// ------------------------------------------------------------------------------------------------
// the fixed rule: all three bonuses follow the horde status, and fanaticism no longer needs
// nationalism to be owned as well.
// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::evaluateNationalismBonus( Bool inHorde, Bool allowNationalism )
{
	Object *us = getObject();

	if( inHorde )
	{
		us->setWeaponBonusCondition( WEAPONBONUSCONDITION_HORDE );

		if( allowNationalism && hasNationalism() )
			us->setWeaponBonusCondition( WEAPONBONUSCONDITION_NATIONALISM );
		else
			us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_NATIONALISM );

		if( allowNationalism && hasFanaticism() )
			us->setWeaponBonusCondition( WEAPONBONUSCONDITION_FANATICISM );
		else
			us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_FANATICISM );
	}
	else
	{
		us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_HORDE );
		us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_NATIONALISM );
		us->clearWeaponBonusCondition( WEAPONBONUSCONDITION_FANATICISM );
	}
}

#ifdef ALLOW_DEMORALIZE
// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::setDemoralized( UnsignedInt durationInFrames )
{
	UnsignedInt prevDemoralizedFrames = m_demoralizedFramesLeft;

	// overwrite the previous demoralized time left
	m_demoralizedFramesLeft = durationInFrames;

	// if we turned on or turned off we need to re-evaluate our bonus conditions
	if( (prevDemoralizedFrames == 0 && m_demoralizedFramesLeft > 0) ||
			(prevDemoralizedFrames > 0 && m_demoralizedFramesLeft == 0) )
	{

		// evaluate demoralization, nationalism, and horde effect as they are all intertwined
		Object *us = getObject();
		for( BehaviorModule** u = us->getBehaviorModules(); *u; ++u )
		{
			HordeUpdateInterface *hui = (*u)->getHordeUpdateInterface();
			if( hui )
				evaluateMoraleBonus( hui->isInHorde(), hui->isAllowedNationalism(), hui->getHordeActionType() );
		}

	}  // end if

}
#endif

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::privateCommandButton( const CommandButton *commandButton, CommandSourceType cmdSource )
{
	if( !commandButton )
	{
		return;
	}

	if (getObject()->isKindOf(KINDOF_PROJECTILE))
		return;

	//First of all, it's quite possible to get this far with an object incapable of performing such a task. Scripts will have
	//entire teams of multiple unit types and want to order units to do something... if they can, great.. if not, ignore.
	Object *owner = getObject();
	if( owner )
	{
		AIUpdateInterface *ai = owner->getAI();
		if( ai )
		{
			//Make sure the owner has the same command button.
			const CommandSet *commandSet = TheCommandStore->findCommandSet( owner->getCommandSetString() );
			if( commandSet )
			{
				for( int i = 0; i < MAX_COMMANDS_PER_SET; i++ )
				{
					const CommandButton *aCommandButton = commandSet->getCommandButton(i);
					if( commandButton == aCommandButton )
					{
						//We found the matching command button so now order the unit to do what the button wants.
						switch( commandButton->getCommandType() )
						{
							//ONLY NO TARGET VIA AI BUTTONS NEED BE IMPLEMENTED HERE!
							case GUI_COMMAND_STOP:
								ai->aiIdle( cmdSource );
								break;
							default:
								if( owner->getName().isNotEmpty() )
								{
									DEBUG_ASSERTCRASH( 0, ("AIUpdate::privateCommandButton() -- unit %s ('%s'), command %s not implemented.",
										owner->getTemplate()->getName().str(), owner->getName().str(), commandButton->getTextLabel().str() ) );
								}
								else
								{
									DEBUG_ASSERTCRASH( 0, ("AIUpdate::privateCommandButton() -- unit %s, command %s not implemented.",
										owner->getTemplate()->getName().str(), commandButton->getTextLabel().str() ) );
								}
						}
					}
				}
			}
		}
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::privateCommandButtonPosition( const CommandButton *commandButton, const Coord3D *pos, CommandSourceType cmdSource )
{
	if( !commandButton )
	{
		return;
	}

	if (getObject()->isKindOf(KINDOF_PROJECTILE))
		return;

	//First of all, it's quite possible to get this far with an object incapable of performing such a task. Scripts will have
	//entire teams of multiple unit types and want to order units to do something... if they can, great.. if not, ignore.
	Object *owner = getObject();
	if( owner )
	{
		AIUpdateInterface *ai = owner->getAI();
		if( ai )
		{
			//Make sure the owner has the same command button.
			const CommandSet *commandSet = TheCommandStore->findCommandSet( owner->getCommandSetString() );
			if( commandSet )
			{
				for( int i = 0; i < MAX_COMMANDS_PER_SET; i++ )
				{
					const CommandButton *aCommandButton = commandSet->getCommandButton(i);
					if( commandButton == aCommandButton )
					{
						//We found the matching command button so now order the unit to do what the button wants.
						switch( commandButton->getCommandType() )
						{
							//LOCATION BASED COMMANDS ONLY VIA AI
							case GUI_COMMAND_NONE:
							default:
								if( owner->getName().isNotEmpty() )
								{
									DEBUG_ASSERTCRASH( 0, ("AIUpdate::privateCommandButtonPosition() -- unit %s ('%s'), command %s not implemented.",
										owner->getTemplate()->getName().str(), owner->getName().str(), commandButton->getTextLabel().str() ) );
								}
								else
								{
									DEBUG_ASSERTCRASH( 0, ("AIUpdate::privateCommandButtonPosition() -- unit %s, command %s not implemented.",
										owner->getTemplate()->getName().str(), commandButton->getTextLabel().str() ) );
								}
								break;
						}
					}
				}
			}
		}
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::privateCommandButtonObject( const CommandButton *commandButton, Object *obj, CommandSourceType cmdSource )
{
	if( !commandButton )
	{
		return;
	}

	if (getObject()->isKindOf(KINDOF_PROJECTILE))
		return;

	//First of all, it's quite possible to get this far with an object incapable of performing such a task. Scripts will have
	//entire teams of multiple unit types and want to order units to do something... if they can, great.. if not, ignore.
	Object *owner = getObject();
	if( owner )
	{
		AIUpdateInterface *ai = owner->getAI();
		//Make sure the owner has the same command button.
		const CommandSet *commandSet = TheCommandStore->findCommandSet( owner->getCommandSetString() );
		if( commandSet )
		{
			for( int i = 0; i < MAX_COMMANDS_PER_SET; i++ )
			{
				const CommandButton *aCommandButton = commandSet->getCommandButton(i);
				if( commandButton == aCommandButton )
				{
					//We found the matching command button so now order the unit to do what the button wants.
					switch( commandButton->getCommandType() )
					{
						//OBJECT BASED COMMANDS ONLY VIA AI
						case GUI_COMMAND_COMBATDROP:
							if( ai )
							{
								ai->aiCombatDrop( obj, *(obj->getPosition()), cmdSource );
							}
							break;
						default:
						{
							AsciiString myName = owner->getTemplate()->getName().str();
							AsciiString myNickname;
							AsciiString targetName = obj->getTemplate()->getName().str();
							AsciiString targetNickname;
							if( owner->getName().isNotEmpty() )
							{
								myNickname.format( "('%s')", owner->getName().str() );
							}
							if( obj->getName().isNotEmpty() )
							{
								targetNickname.format( "('%s')", obj->getName().str() );
							}

							DEBUG_ASSERTCRASH( 0, ("AIUpdate::privateCommandButtonPosition() -- unit %s %s, command %s at unit %s %s not implemented.",
								myName.str(), myNickname.str(), commandButton->getTextLabel().str(), targetName.str(), targetNickname.str() ) );
						}
					}
				}
			}
		}
	}
}

// ------------------------------------------------------------------------------------------------
AIGroup *AIUpdateInterface::getGroup(void)
{
	return getObject()->getGroup();
}


///////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::crc( Xfer *x )
{
	CRCGEN_LOG(("AIUpdateInterface::crc() begin - %8.8X\n", ((XferCRC *)x)->getCRC()));
	// extend base class
	UpdateModule::crc( x );

	xfer(x);

	CRCGEN_LOG(("AIUpdateInterface::crc() end - %8.8X\n", ((XferCRC *)x)->getCRC()));

}  // end crc

// ------------------------------------------------------------------------------------------------
/** Xfer method
	* Version Info:
	* 1: Initial version
	* 5: the production rally point and its flag
	* 6: the out-of-bounds xfer of m_guardTargetType is fixed
	* 11: m_isMoving, which the duplicated m_isSafePath used to stand in place of
	* 12: m_allowedToChase
	* 13: m_pathfindFoundNothing
	* 14: the salvage return position and its flag
	* 16: the tunnel trip's goal and its flag
	* 17: how the tunnel trip's last leg is walked
	* 18: the target a helicopter keeps shooting while it moves away
	* 19: the radius a player's guard order set
	* 20: the aggressive stance
	* 21: the player's orders held until the exit path is done
	* 22: the auto garrison search
	* 23: 2026-11-20: everything else a unit carries from frame to frame - the measured band
	*     of its route, the steering filters, the stuck and dither counts, the backing-out manoeuvre,
	*     the bump speed, the guard mode and the waypoint index - so a replay that jumps to a saved
	*     moment plays on exactly as the match did */
// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::xfer( Xfer *xfer )
{
  // version
  const XferVersion currentVersion = 34;	// 34: (G169) the soldiers a vehicle found in its lane  33: (G150) the looks for a target made ahead  32: (G113e) sixteen of them  31: (G113) the older unreachable targets (four)  30: (G109) the target an attack path found no firing spot for  29: (G108) when it was last told to step aside  28: (G106) the path a fight stopped the unit on  27: 2026-12-19 (G87j): the searches asked in a row  26: 2026-12-11 (G25): the soldier's side steps  25: 2026-11-21: when the path was made, and the blocked state  24: 2026-11-20: m_crowdSample
  XferVersion version = currentVersion;
  xfer->xferVersion( &version, currentVersion );
 
 // extend base class
  UpdateModule::xfer( xfer );
 
	xfer->xferUnsignedInt(&m_priorWaypointID);
	xfer->xferUnsignedInt(&m_currentWaypointID);
	xfer->xferSnapshot(m_stateMachine);
	xfer->xferBool(&m_isAiDead);
	xfer->xferBool(&m_isRecruitable);

	xfer->xferUnsignedInt(&m_nextEnemyScanTime);		
	xfer->xferObjectID(&m_currentVictimID);	
	xfer->xferReal(&m_desiredSpeed);
	xfer->xferUser(&m_lastCommandSource, sizeof(m_lastCommandSource));
	if (version < 6)
	{
		// the original wrote m_guardTargetType[0] and [1], then [1] and [2] - and [2] is one past the
		// end of a two-element array, landing on m_locationToGuard.  Read an old save exactly the way
		// it was written, so it still loads.
		xfer->xferUser(&m_guardTargetType[0], sizeof(m_guardTargetType));
		xfer->xferUser(&m_guardTargetType[1], sizeof(m_guardTargetType[1]));
		xfer->xferUser(&m_locationToGuard, sizeof(m_guardTargetType[1]));
	}
	else
	{
		xfer->xferUser(m_guardTargetType, sizeof(m_guardTargetType));
	}

	xfer->xferCoord3D(&m_locationToGuard);

	xfer->xferObjectID(&m_objectToGuard);

	AsciiString triggerName;
	if (m_areaToGuard) triggerName = m_areaToGuard->getTriggerName();
	xfer->xferAsciiString(&triggerName);
	if (xfer->getXferMode() == XFER_LOAD)
	{
		if (triggerName.isNotEmpty()) {
			m_areaToGuard = TheTerrainLogic->getTriggerAreaByName(triggerName);
		}
	} 

	AsciiString attackName;
	if (m_attackInfo) attackName = m_attackInfo->getName();
	xfer->xferAsciiString(&attackName);
	if (xfer->getXferMode() == XFER_LOAD)
		m_attackInfoToLoad = attackName;	// looked up in loadPostProcess, once the script engine has its sets back

	xfer->xferInt(&m_waypointCount);
	if (m_waypointCount<0 || m_waypointCount>MAX_WAYPOINTS) {
		DEBUG_CRASH(("Invalid waypoint count %d, max = %d", m_waypointCount, MAX_WAYPOINTS));
		throw SC_INVALID_DATA;
	}
	Int i;
	for (i=0; i<m_waypointCount; i++) {
		xfer->xferCoord3D(&m_waypointQueue[i]);
	}
	xfer->xferInt(&m_waypointIndex);
	xfer->xferBool(&m_executingWaypointQueue);

	UnsignedInt id = INVALID_WAYPOINT_ID;
	if (m_completedWaypoint) {
		id = m_completedWaypoint->getID();
	}
	xfer->xferUnsignedInt(&id);
	if (xfer->getXferMode() == XFER_LOAD)
	{
		m_completedWaypoint = TheTerrainLogic->getWaypointByID(id);
	}

	xfer->xferBool(&m_waitingForPath);
	Bool gotPath = (m_path != NULL);
	xfer->xferBool(&gotPath);
	if (xfer->getXferMode() == XFER_LOAD)	{
		if (gotPath) {
			m_path = newInstance(Path);
		}
	}
	if (gotPath) {
		xfer->xferSnapshot(m_path);
	}
	xfer->xferObjectID(&m_requestedVictimID);
	xfer->xferCoord3D(&m_requestedDestination);
	xfer->xferCoord3D(&m_requestedDestination2);

	// Not needed - we will recompute paths on load.
	//xfer->xferUnsignedInt(&m_pathTimestamp);		
	
	xfer->xferObjectID(&m_ignoreObstacleID);
	xfer->xferReal(&m_pathExtraDistance);
	xfer->xferICoord2D(&m_pathfindGoalCell);
	xfer->xferICoord2D(&m_pathfindCurCell);

	// Not needed - jba.
	//Int					m_blockedFrames;						///< Number of frames we've been blocked.
	//Real				m_curMaxBlockedSpeed;				///< Max speed we can have and not run into blocking things.
	//Bool				m_isBlocked;
	//Bool				m_isBlockedAndStuck;				///< True if we are stuck & need to recompute path.
	//Bool				m_isInUpdate;
	//Bool				m_fixLocoInPostProcess;

	xfer->xferUnsignedInt(&m_ignoreCollisionsUntil);
	xfer->xferUnsignedInt(&m_queueForPathFrame);
	xfer->xferCoord3D(&m_finalPosition);
	xfer->xferBool(&m_doFinalPosition);
	xfer->xferBool(&m_isAttackPath);
	xfer->xferBool(&m_isFinalGoal);
	xfer->xferBool(&m_isApproachPath);
	xfer->xferBool(&m_isSafePath);
	xfer->xferBool(&m_movementComplete);
	if (version >= 11)
	{
		xfer->xferBool(&m_isMoving);
	}
	else
	{
		// Version 10 and earlier wrote m_isSafePath a second time in this slot, and m_isMoving
		// was never saved at all, so a loaded unit in an AIInternalMoveToState reported itself
		// as standing still.
		Bool safePathWrittenTwice = m_isSafePath;
		xfer->xferBool(&safePathWrittenTwice);
	}
	if (version >= 12)
	{
		// A unit saved while closing with something it picked out for itself keeps the permission
		// to close with it; before this it loaded as FALSE and turned back.
		xfer->xferBool(&m_allowedToChase);
	}
	xfer->xferBool(&m_upgradedLocomotors);
	xfer->xferBool(&m_canPathThroughUnits);
	xfer->xferBool(&m_randomlyOffsetMoodCheck);
	xfer->xferObjectID(&m_repulsor1);
	xfer->xferObjectID(&m_repulsor2);

	if (version < 3)
	{
		Int lastFrameMoved = 0;
		xfer->xferInt(&lastFrameMoved);
	}

	xfer->xferObjectID(&m_moveOutOfWay1);
	xfer->xferObjectID(&m_moveOutOfWay2);

	if (xfer->getXferMode() == XFER_LOAD && version < 4)
	{
		// Read in from .ini
		//LocomotorSet			m_locomotorSet;
		AsciiString setName;
		if (m_curLocomotorSet > LOCOMOTORSET_INVALID && m_curLocomotorSet < LOCOMOTORSET_COUNT) 
			setName = TheLocomotorSetNames[m_curLocomotorSet];

		xfer->xferAsciiString(&setName);

		if (setName.isNotEmpty()) 
			m_curLocomotorSet = (LocomotorSetType)INI::scanIndexList(setName.str(), TheLocomotorSetNames);

		m_fixLocoInPostProcess = TRUE;
	}
	else
	{
		if (xfer->getXferMode() == XFER_LOAD)
		{
			// our ctor choose a NORMAL set for us. it's simpler
			// to simply clear out whatever we have here and allow 
			// xferSelfAndCurLocoPtr() to continue to require a pristine,
			// empty set. (srj)
			m_locomotorSet.clear();
			m_curLocomotor = NULL;
		}
		m_locomotorSet.xferSelfAndCurLocoPtr(xfer, &m_curLocomotor);
		xfer->xferUser(&m_curLocomotorSet, sizeof(m_curLocomotorSet));
	}

	xfer->xferUser(&m_locomotorGoalType, sizeof(m_locomotorGoalType));
	xfer->xferCoord3D(&m_locomotorGoalData);

	for (i=0; i<MAX_TURRETS; i++) {
		if (m_turretAI[i]) {
			xfer->xferSnapshot(m_turretAI[i]);
		}
	}
	xfer->xferUser(&m_turretSyncFlag, sizeof(m_turretSyncFlag));
	xfer->xferUser(&m_attitude, sizeof(m_attitude));

	xfer->xferUnsignedInt(&m_nextMoodCheckTime);
	if (version >= 33)
	{
		// (G150) how it last asked for a target, and what the looks made ahead of the coming tick found
		xfer->xferUnsignedByte(&m_moodLookHow);
		const UnsignedInt next = TheGameLogic->getFrame();
		UnsignedByte looked = 0;
		for (Int i = 0; i < TARGET_LOOKS; ++i)
			if (m_targetLookFrame[ i ] == next)
				looked |= (UnsignedByte)( 1 << i );
		xfer->xferUnsignedByte(&looked);
		for (Int i = 0; i < TARGET_LOOKS; ++i)
		{
			const Bool there = ( looked & ( 1 << i ) ) != 0;
			if (xfer->getXferMode() == XFER_LOAD)
			{
				m_targetLookFrame[ i ] = there ? next : 0xffffffffu;
				m_targetLookFound[ i ] = INVALID_ID;
			}
			if (there)
				xfer->xferObjectID(&m_targetLookFound[ i ]);
		}
	}
	else if (xfer->getXferMode() == XFER_LOAD)
	{
		m_moodLookHow = 0;
		for (Int i = 0; i < TARGET_LOOKS; ++i)
			m_targetLookFrame[ i ] = 0xffffffffu;
	}
	if (version >= 34)
	{
		// (G169) what a vehicle found in its lane, looked for ahead of the coming tick; 255: it has not looked
		const UnsignedInt next = TheGameLogic->getFrame();
		UnsignedByte warned = m_warnLookFrame == next && m_warnFoundCount <= WARN_FOUND ? m_warnFoundCount : (UnsignedByte)255;
		xfer->xferUnsignedByte(&warned);
		if (warned <= WARN_FOUND)
			for (Int i = 0; i < warned; ++i)
				xfer->xferObjectID(&m_warnFound[ i ]);
		if (xfer->getXferMode() == XFER_LOAD)
		{
			m_warnLookFrame = warned <= WARN_FOUND ? next : 0xffffffffu;
			m_warnFoundCount = warned <= WARN_FOUND ? warned : (UnsignedByte)0;
		}
	}
	else if (xfer->getXferMode() == XFER_LOAD)
		m_warnLookFrame = 0xffffffffu;
	if (version == 1)	
	{
		// surrender + demoralize
#ifdef ALLOW_DEMORALIZE
		xfer->xferUnsignedInt(&m_demoralizedFramesLeft);
#else
		UnsignedInt demoralizedFramesLeft = 0;
		xfer->xferUnsignedInt(&demoralizedFramesLeft);
#endif
#ifdef ALLOW_SURRENDER
		xfer->xferUnsignedInt(&m_surrenderedFramesLeft);
		xfer->xferInt(&m_surrenderedPlayerIndex);
#else
		UnsignedInt surrenderedFramesLeft = 0;
		Int surrenderedPlayerIndex = 0;
		xfer->xferUnsignedInt(&surrenderedFramesLeft);
		xfer->xferInt(&surrenderedPlayerIndex);
#endif
	}
	else if (version == 2)
	{
#ifdef ALLOW_SURRENDER
		DEBUG_CRASH(("fix me ALLOW_SURRENDER"));	// should not happen
#endif
		// demoralize only
#ifdef ALLOW_DEMORALIZE
		xfer->xferUnsignedInt(&m_demoralizedFramesLeft);
#else
		UnsignedInt tmp0 = 0;
		xfer->xferUnsignedInt(&tmp0);
#endif
	}
	else
	{
		// else no surrender or demoralize
#ifdef ALLOW_SURRENDER
		DEBUG_CRASH(("fix me ALLOW_SURRENDER"));	// should not happen
#endif
#ifdef ALLOW_DEMORALIZE
		DEBUG_CRASH(("fix me ALLOW_DEMORALIZE"));	// should not happen
#endif
	}

	xfer->xferObjectID(&m_crateCreated);
	if (version < 3)
	{
		Int repulsorCountdown = 0;
		xfer->xferInt(&repulsorCountdown);
	}

	if (version >= 5)
	{
		xfer->xferCoord3D(&m_exitProductionRallyPoint);
		xfer->xferBool(&m_hasExitProductionRallyPoint);
	}

	if (version >= 7)
	{
		// the lane across the route.  An older save has none, and the ctor's 0.5 / not-valid means
		// every loaded unit re-seeds itself the first frame it drives, which is the right answer.
		xfer->xferReal(&m_laneFraction);
		xfer->xferBool(&m_laneFractionValid);
		xfer->xferUnsignedInt(&m_laneHoldFrame);
	}

	if (version >= 8)
	{
		// a lane handed down by the ordering group and not yet taken up.  Only a save made in the
		// few frames between the order and the path arriving carries one.
		xfer->xferReal(&m_pendingLane);
		xfer->xferBool(&m_hasPendingLane);
	}

	if (version >= 9)
	{
		/* The crowd model's lane, which is a distance and not a share, plus how long the unit has been held
			 up - a save made in the middle of a jam that came back with everybody patient again would
			 restart the jam from the beginning.  The band itself is not saved: it is derived from the
			 route and is rebuilt the first frame after the load. */
		xfer->xferReal(&m_crowdLat);
		xfer->xferBool(&m_crowdLatValid);
		xfer->xferReal(&m_pendingCrowdLat);
		xfer->xferBool(&m_hasPendingCrowdLat);
		xfer->xferUnsignedInt(&m_crowdHoldFrame);
		xfer->xferInt(&m_crowdQueued);
		xfer->xferInt(&m_crowdSide);
	}

	if (version >= 10)
	{
		// the slot across the group, which outlives the band and cannot be worked out again from
		// anything the unit can see on its own
		xfer->xferInt(&m_crowdLaneIdx);
		xfer->xferInt(&m_crowdLaneOf);
		xfer->xferReal(&m_crowdLaneSpace);
	}

	if (version >= 13)
	{
		// lives from one path search to the move state's next look at it, which a save can fall between
		xfer->xferBool(&m_pathfindFoundNothing);
	}

	if (version >= 14)
	{
		// a save made while the unit is on its way to a salvage crate owes it the walk back
		xfer->xferCoord3D(&m_salvageReturnPosition);
		xfer->xferBool(&m_hasSalvageReturnPosition);
	}

	if (version >= 15)
	{
		// a group's planned lane, which a save can fall between the order and the path it is for
		UnsignedShort corners = (UnsignedShort)m_crowdPlanned.size();
		xfer->xferUnsignedShort(&corners);
		if (xfer->getXferMode() == XFER_LOAD)
			m_crowdPlanned.resize( corners );
		for (Int k = 0; k < (Int)corners; k++)
		{
			xfer->xferCoord3D(&m_crowdPlanned[ k ].pos);
			Int layer = (Int)m_crowdPlanned[ k ].layer;
			xfer->xferInt(&layer);
			m_crowdPlanned[ k ].layer = (PathfindLayerEnum)layer;
		}
	}

	if (version >= 16)
	{
		// a save made between a tunnel's enter and the walk out of the far mouth owes the rest of the trip
		xfer->xferCoord3D(&m_tunnelTripGoal);
		xfer->xferBool(&m_hasTunnelTrip);
	}

	if (version >= 17)
	{
		// a computer's wave comes out fighting, a move order does not
		Int end = (Int)m_tunnelTripEnd;
		xfer->xferInt(&end);
		m_tunnelTripEnd = (TunnelTripEnd)end;
	}

	if (version >= 18)
	{
		xfer->xferObjectID(&m_withdrawTargetID);
		xfer->xferUnsignedInt(&m_withdrawFrame);
	}

	if (version >= 19)
		xfer->xferReal(&m_guardRadius);

	if (version >= 20)
		xfer->xferBool(&m_aggressiveStance);

	if (version >= 21)
	{
		Int count = (Int)m_ordersAfterExit.size();
		xfer->xferInt(&count);
		m_ordersAfterExit.resize(count);
		for (Int i = 0; i < count; ++i)
			m_ordersAfterExit[i].doXfer(xfer);
	}

	if (version >= 22)
	{
		// a save made while a soldier is on his way to a building owes him the rest of the search
		xfer->xferBool(&m_isSeekingGarrison);
		xfer->xferCoord3D(&m_garrisonSearchCenter);
		xfer->xferSTLObjectIDVector(&m_garrisonSearchTried);
	}

	if (version >= 23)
	{
		// the band of the route as it was measured when the route began, not as the ground is now
		Int samples = m_corridor ? m_corridor->count() : -1;
		xfer->xferInt(&samples);
		if (xfer->getXferMode() == XFER_LOAD)
		{
			if (m_corridor)
			{
				delete m_corridor;
				m_corridor = NULL;
			}
			if (samples >= 0)
				m_corridor = new CrowdCorridor;
		}
		if (m_corridor && samples > 0)
		{
			std::vector<CrowdCorridor::Sample> &list = m_corridor->samplesForSave();
			list.resize(samples);
			for (Int k = 0; k < samples; ++k)
			{
				CrowdCorridor::Sample &one = list[k];
				xfer->xferCoord3D(&one.pos);
				xfer->xferCoord2D(&one.tan);
				xfer->xferReal(&one.left);
				xfer->xferReal(&one.right);
				xfer->xferReal(&one.along);
				Int layer = (Int)one.layer;
				xfer->xferInt(&layer);
				one.layer = (PathfindLayerEnum)layer;
			}
		}
		xfer->xferInt(&m_crowdFit);
		xfer->xferReal(&m_crowdSepSmooth);
		xfer->xferReal(&m_crowdCap);
		xfer->xferBool(&m_crowdCapValid);
		xfer->xferReal(&m_crowdAim);
		xfer->xferBool(&m_crowdAimValid);
		xfer->xferInt(&m_noProgress);
		xfer->xferInt(&m_headOnFrames);
		xfer->xferBool(&m_headOnSeen);
		xfer->xferCoord2D(&m_sideStep);
		xfer->xferBool(&m_sideStepSeen);
		xfer->xferCoord3D(&m_lastProgressPos);
		xfer->xferReal(&m_lastProgressAngle);
		xfer->xferCoord3D(&m_ditherFrom);
		xfer->xferUnsignedInt(&m_ditherFrame);
		xfer->xferReal(&m_ditherTravel);
		xfer->xferInt(&m_rescueStage);
		xfer->xferCoord3D(&m_rescueTo);
		xfer->xferUnsignedInt(&m_rescueUntil);
		xfer->xferUnsignedInt(&m_rescueCool);
		xfer->xferBool(&m_repathAsked);
		xfer->xferReal(&m_bumpSpeedLimit);
		Int guardMode = (Int)m_guardMode;
		xfer->xferInt(&guardMode);
		m_guardMode = (GuardMode)guardMode;
		xfer->xferInt(&m_nextGoalPathIndex);
		xfer->xferBool(&m_retryPath);
		xfer->xferInt(&m_tmpInt);
	}
	if (version >= 24)
	{
		/* 2026-11-20: which sample of the band the unit was beside.  It is more than a search hint:
			 the search looks near it first and keeps what it finds there unless that is six cells off, the
			 bend bonus reads it (this unit's and its neighbours'), and -1 is the latch for a route with no
			 band.  A load put it back at 0, so for the first frames after a jump a soldier walking in a
			 group could pick a sample further back along his route and his neighbours gave way to him
			 differently: the few thousandths of a unit two Rangers drifted by, two frames after loading. */
		xfer->xferInt(&m_crowdSample);
	}
	if (version >= 25)
	{
		/* 2026-11-21: when the path was made, and whether the unit is held up.  EA left them out
			 ("we will recompute paths on load"), but the replay's rewind points keep the path itself, so a
			 load handed the unit back its path stamped frame 0.  A new request within a tenth of a second of
			 the last path is meant to wait (requestPath, requestAttackPath and the rest); after a jump it went
			 straight into the pathfinder's queue instead, and getPathAge read the whole match.  The blocked
			 count, the stuck flag and the speed held to behind the unit in front went back to nothing the
			 same way, so a unit stuck behind another counted from 0 again and asked for its way round later
			 than it had in the match, and a stuck unit forgot it was stuck. */
		xfer->xferUnsignedInt(&m_pathTimestamp);
		xfer->xferInt(&m_blockedFrames);
		xfer->xferReal(&m_curMaxBlockedSpeed);
		xfer->xferBool(&m_isBlocked);
		xfer->xferBool(&m_isBlockedAndStuck);
	}
	if (version >= 26)
	{
		// (G25) the soldier's side steps: from which vehicle, how many times, and when the last was
		xfer->xferObjectID(&m_sideStepFromID);
		xfer->xferInt(&m_sideStepCount);
		xfer->xferUnsignedInt(&m_sideStepFrame);
		xfer->xferUnsignedInt(&m_sideStepUntil);
		xfer->xferReal(&m_sideStepDir.x);
		xfer->xferReal(&m_sideStepDir.y);
	}
	if (version >= 27)
	{
		// (G87j) the searches asked in a row from one cell for one cell, which set the wait before the next
		xfer->xferInt(&m_repeatFrom.x);
		xfer->xferInt(&m_repeatFrom.y);
		xfer->xferInt(&m_repeatTo.x);
		xfer->xferInt(&m_repeatTo.y);
		xfer->xferInt(&m_repeatCount);
	}
	if (version >= 28)
	{
		// (G106) the path a fight stopped the unit on, and where, when and for which spot, so a replay that jumps to a
		// rewind point in the middle of a fight walks on along it exactly as the match did
		Bool gotKept = (m_keptPath != NULL);
		xfer->xferBool(&gotKept);
		if (xfer->getXferMode() == XFER_LOAD)
		{
			dropKeptPath();
			if (gotKept)
				m_keptPath = newInstance(Path);
		}
		if (gotKept)
		{
			xfer->xferSnapshot(m_keptPath);
			xfer->xferCoord3D(&m_keptAt);
			xfer->xferCoord3D(&m_keptDest);
			xfer->xferUnsignedInt(&m_keptFrame);
			xfer->xferBool(&m_keptFinal);
		}
	}
	if (version >= 29)
	{
		// (G108) when it was last told to step aside from a unit on top of it, which holds the next such order back
		xfer->xferUnsignedInt(&m_unstackOrderFrame);
	}
	if (version >= 30)
	{
		// (G109) the target its last attack path found no firing spot for, and until when its own picks pass it over
		xfer->xferObjectID(&m_unreachableVictim);
		xfer->xferUnsignedInt(&m_unreachableUntil);
	}
	if (version >= 31)
	{
		// (G113) the older targets an attack path found no firing spot for, and until when each is passed over: four in
		// version 31 (G113a-d test builds), sixteen from 32
		const Int kept = version >= 32 ? (Int)UNREACHABLE_OLDER : 4;
		for (Int i = 0; i < kept; ++i)
		{
			xfer->xferObjectID(&m_unreachableOlder[ i ]);
			xfer->xferUnsignedInt(&m_unreachableOlderUntil[ i ]);
		}
		if (xfer->getXferMode() == XFER_LOAD)
		{
			for (Int i = kept; i < UNREACHABLE_OLDER; ++i)
			{
				m_unreachableOlder[ i ] = INVALID_ID;
				m_unreachableOlderUntil[ i ] = 0;
			}
		}
	}
	else if (xfer->getXferMode() == XFER_LOAD)
	{
		for (Int i = 0; i < UNREACHABLE_OLDER; ++i)
		{
			m_unreachableOlder[ i ] = INVALID_ID;
			m_unreachableOlderUntil[ i ] = 0;
		}
	}

}  // end xfer

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void AIUpdateInterface::loadPostProcess( void )
{
	UpdateModule::loadPostProcess();

	if (m_attackInfoToLoad.isNotEmpty())
	{
		m_attackInfo = TheScriptEngine->getAttackInfo(m_attackInfoToLoad);
		m_attackInfoToLoad.clear();
	}

	if (m_fixLocoInPostProcess && m_curLocomotorSet!=LOCOMOTORSET_INVALID)
	{
		m_fixLocoInPostProcess = FALSE;

		LocomotorSetType lst = m_curLocomotorSet;
		// Set the current to invalid, because chooseLocomotorSet aborts if it is already set to the desired value.
		m_curLocomotorSet = LOCOMOTORSET_INVALID;
		chooseLocomotorSet(lst);
	}

	// A unit waiting for its path is on its way as much as one driving: it keeps the goal it holds,
	// or another unit takes the spot it was ordered to.
	if (!isMoving() && !m_waitingForPath) {
		m_pathfindGoalCell.x = -1;
		m_pathfindGoalCell.y = -1;
		TheAI->pathfinder()->updateGoal(getObject(), getObject()->getPosition(), getObject()->getLayer());
		m_pathfindCurCell.x = -1;
		m_pathfindCurCell.y = -1;
		TheAI->pathfinder()->updatePos(getObject(), getObject()->getPosition());
	}	else {
		if (m_pathfindGoalCell.x >= 0 && m_pathfindGoalCell.y >= 0) {
			// a quarter cell in: updateGoal floors the position for a unit that centres in a cell and
			// rounds it for one that does not, and from the middle of the cell rounding went one over
			Coord3D goalPos;
			goalPos.x = m_pathfindGoalCell.x * PATHFIND_CELL_SIZE_F + PATHFIND_CELL_SIZE_F*0.25f;
			goalPos.y = m_pathfindGoalCell.y * PATHFIND_CELL_SIZE_F + PATHFIND_CELL_SIZE_F*0.25f;
			m_pathfindGoalCell.x = -1;
			m_pathfindGoalCell.y = -1;
			TheAI->pathfinder()->updateGoal(getObject(), &goalPos, getObject()->getLayer());
		}
	}

	// A save before GameLogic 18 has no pathfinder queue, so a unit that was in it when the game was
	// saved comes back waiting for a path nobody is going to look for, and stands for the rest of the
	// match.  From 18 on it is still in the queue and queueForPath turns it away.  One waiting on the
	// retry timer is asked for again by update() and needs nothing here.
	if (m_waitingForPath && m_queueForPathFrame == 0)
		queueForPathOrRetry();

}  // end loadPostProcess

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Int AIUpdateInterface::friend_getWaypointGoalPathSize() const 
{ 
			//
			// it is VERY IMPORTANT to check for the current state type as being follow-path, 
			// because "getGoalPath" and friends are used for other things (eg, jet takeoff and landing).
			// if you don't do this check, you will end up with really bizarre behavior in obscure jet-related
			// cases, and our users will all laugh at us.
			//
			// the goalpath should really be completely private, but at this point, this ugly scheme
			// has to be lived with. (srj)
			//
	if (getAIStateType() != AI_FOLLOW_PATH)
		return 0;

	return getStateMachine()->getGoalPathSize(); 
}

// ------------------------------------------------------------------------------------------------
Bool AIUpdateInterface::hasLocomotorForSurface(LocomotorSurfaceType surfaceType)
{
	LocomotorSurfaceTypeMask surfaceMask = (LocomotorSurfaceTypeMask)surfaceType;
	if (m_locomotorSet.findLocomotor(surfaceMask))
		return TRUE;
	else
		return FALSE;
}

// ------------------------------------------------------------------------------------------------
