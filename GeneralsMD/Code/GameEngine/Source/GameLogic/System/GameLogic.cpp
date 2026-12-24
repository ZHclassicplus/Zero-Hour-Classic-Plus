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

// FILE: GameLogic.cpp ////////////////////////////////////////////////////////////////////////////
// GameLogic class implementation
// Author: Michael S. Booth, October 2000
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "zhio.h"
#include "Platform/SleepMilliseconds.h"
#include "Lib/Clock.h"
#include "Lib/WideCharFns.h"

#include "Common/AudioAffect.h"
#include "Common/AudioHandleSpecialValues.h"
#include "Common/BuildAssistant.h"
#include "Common/CopyProtection.h"
#include "Common/CRCDebug.h"
#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/GameLOD.h"
#include "Common/GameState.h"
#include "Common/INI.h"
#include "Common/INIException.h"
#include "Common/LatchRestore.h"
#include "Common/MapObject.h"
#include "Common/MatchHistory.h"
#include "Common/MultiplayerSettings.h"
#include "Common/PerfTimer.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/PlayerTemplate.h"
#include "Common/Radar.h"
#include "Common/RandomValue.h"
#include "Common/Recorder.h"
#include "Common/StatsCollector.h"
#include "Common/ThingFactory.h"
#include "Common/Team.h"
#include "Common/ThingTemplate.h"
#include "GameClient/Water.h"
#include "GameClient/Snow.h"
#include "Common/WellKnownKeys.h"
#include "Common/Xfer.h"
#include "Common/XferCRC.h"
#include "Common/XferDeepCRC.h"
#include "Common/XferSave.h"
#include <unordered_map>		// (Multi-Core 5) the table of contents by template
#include <algorithm>		// (Multi-Core 5) the sleepy heap's owners, sorted
#include "Common/SimulationMathCrc.h"
#include "Common/GameSpyMiscPreferences.h"

#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameText.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/InGameUI.h"
#include "GameClient/LoadScreen.h"
#include "GameClient/MapUtil.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Mouse.h"
#include "GameClient/Display.h"
#include "GameClient/VideoPlayer.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/TerrainVisual.h"
#include "GameClient/View.h"
#include "GameClient/ControlBar.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/GameWindowTransitions.h"

#include "GameLogic/AI.h"
#include "GameLogic/AIPlayer.h"		// for the per-frame AI profile the slow-frame report prints
#include "GameLogic/AIPathfind.h"
#include "GameLogic/CaveSystem.h"
#include "GameLogic/CrateSystem.h"
#include "GameLogic/FPUControl.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Locomotor.h"
#include "GameLogic/Module/AutoFindHealingUpdate.h"		// (G141) this and the next ones: GameLogic::runAloneOnHelpers
#include "GameLogic/Module/CountermeasuresBehavior.h"
#include "GameLogic/Module/DockUpdate.h"
#include "GameLogic/Module/FireWeaponUpdate.h"
#include "GameLogic/Module/GenerateMinefieldBehavior.h"
#include "GameLogic/Module/PointDefenseLaserUpdate.h"
#include "GameLogic/Module/SlowDeathBehavior.h"
#include "GameLogic/Module/SpawnBehavior.h"
#include "GameLogic/Module/SupplyWarehouseDockUpdate.h"
#include "GameLogic/Module/TransportContain.h"
#include "GameLogic/Module/TunnelContain.h"
#include "GameLogic/Module/PhysicsUpdate.h"		// (G139)
#include "GameLogic/Object.h"
#include "GameLogic/WeaponSet.h"		// (G113i) the mob probe's CanAttackResult
#include "GameLogic/Module/BehaviorModule.h"	// (G113i) the mob probe's SlavedUpdateInterface
#include "GameLogic/Module/SpawnBehavior.h"	// (G114) the mob probe's nexus lines
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/CreateModule.h"
#include "GameLogic/Module/DozerAIUpdate.h"		// (G32) the AI watch test reads the dozers' jobs
#include "GameLogic/Module/DestroyModule.h"
#include "GameLogic/Module/OpenContain.h"
#include "GameLogic/Module/RadarCoverageBehavior.h"
#include "GameLogic/PartitionManager.h"
#include "Common/LogicJobs.h"		// (G54) the profile's count of the logic's helpers
#include "Common/ControlServer.h"
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/ScenarioDrill.h"
#include "GameLogic/TerrainLogic.h"				// (G93c) the kill zones
#include "GameLogic/WorldHeightMapData.h"		// (G93c) KILL_ZONE_*
#include "GameLogic/ScriptActions.h"
#include "GameLogic/ScriptConditions.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/VictoryConditions.h"
#include "GameLogic/Weapon.h"
#include "GameLogic/GhostObject.h"

#include "Common/DataChunk.h"
#include "GameLogic/Scripts.h"

#include "GameNetwork/GameSpy/BuddyThread.h"
#include "GameNetwork/GameSpy/PeerDefs.h"
#include "GameNetwork/GameSpy/ThreadUtils.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/CrcAgreement.h"
#include "GameNetwork/NetworkInterface.h"
#include "GameNetwork/GameSpy/PersistentStorageThread.h"

#include <rts/profile.h>

/* A hint that a cache line is about to be read, as PM_PREFETCH in PartitionManager.cpp. It decides
	 nothing, so the sleepy heap's walk and the order the modules run in cannot depend on it. */
#if defined(__GNUC__) || defined(__clang__)
	#define GL_PREFETCH(addr) __builtin_prefetch(addr)
#elif defined(_M_X64) || defined(_M_IX86)
	#include <xmmintrin.h>
	#define GL_PREFETCH(addr) _mm_prefetch((const char *)(addr), _MM_HINT_T0)
#elif defined(_M_ARM64)
	#include <intrin.h>
	#define GL_PREFETCH(addr) __prefetch(addr)
#else
	#define GL_PREFETCH(addr) ((void)0)
#endif

DECLARE_PERF_TIMER(SleepyMaintenance)

// ------------------------------------------------------------------------------------------------
/* 2026-12-04 (tcdiag): the sync check taken apart, to find why a Take Command and Conquer replay
	 goes out of sync when it is watched.  ZH_REPLAY_AUTOTEST "71:1" logs each check's parts ("CRCDIAG"
	 lines); "70:F" (as many as wanted) writes every part's bytes at the check of frame F to
	 CRCDump-<rec|play>-F.txt in the user data folder, an object or a player a line.  Reading only: each
	 part is checksummed again with its own XferCRC, and nothing the game holds changes. */
// ------------------------------------------------------------------------------------------------
/// a test code of ZH_REPLAY_AUTOTEST ("code:value,..."), its values gathered; FALSE when it is not there
Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values )
{
	const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
	Bool found = FALSE;
	for( const char *at = spec; at != NULL && *at; )
	{
		char *end = NULL;
		const unsigned long code = strtoul( at, &end, 10 );
		if( end == at )
			break;
		at = end;
		unsigned long number = 0;
		if( *at == ':' )
		{
			++at;
			number = strtoul( at, &end, 10 );
			if( end == at )
				break;
			at = end;
		}
		if( (Int)code == wanted )
		{
			found = TRUE;
			if( values != NULL )
				values->push_back( (UnsignedInt)number );
		}
		if( *at != ',' )
			break;
		++at;
	}
	return found;
}

// ------------------------------------------------------------------------------------------------
/* 2026-12-04 (tcdiag2): the colour probe, for "who is who" - a player's building blinking in other
	 players' colours.  It reads and writes the log only: nothing the game holds changes.  Every
	 line starts "COLORDIAG" and the game time, so a moment somebody remembers ("about 2:30") can be found.
	 It was on in a game played at the screen too, to watch the games played there; since the blue emblem was
	 found and fixed (tcdiag9, sortingrenderer.cpp) it is on in a helper test with "72:1" only, and a
	 game at the screen writes none of its lines (some 65,000 a match). */
// ------------------------------------------------------------------------------------------------
Bool GameLogic_colorProbe( void )
{
	static Int s_on = -1;
	if( s_on < 0 )
		s_on = ( getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 72, NULL ) ) ? 1 : 0;
	return s_on == 1;
}

/// "frame F (game m:ss, clock hh:mm:ss)" for a probe line; each thread has a buffer of its own
const char *GameLogic_colorProbeWhen( void )
{
	static thread_local char s_when[ 96 ];
	const UnsignedInt frame = TheGameLogic != NULL ? TheGameLogic->getFrame() : 0;
	const UnsignedInt seconds = frame / LOGICFRAMES_PER_SECOND;
	const time_t now = time( NULL );
	struct tm local;
	memset( &local, 0, sizeof( local ) );
	localtime_s( &local, &now );
	snprintf( s_when, sizeof( s_when ), "frame %u (game %u:%02u, clock %02d:%02d:%02d)", frame,
		seconds / 60, seconds % 60, local.tm_hour, local.tm_min, local.tm_sec );
	return s_when;
}

/** (G235) Test runs only, ZH_REPLAY_AUTOTEST "900001:X,900002:Y": what every unit within 170 units of that place is about, eight lines a second
	* apiece: where it stands and turns, what its brain is in, where it wants to go and what holds it.  Reads only. */
static void watchPlace( void )
{
	static Int s_on = -1;
	static Coord3D s_at;
	static Real s_wide = 170.0f;		// "900004:R": how far off structures are still listed
	if( s_on < 0 )
	{
		std::vector< UnsignedInt > x, y, wide;
		if( GameLogic_autoTestCode( 900004, &wide ) && !wide.empty() )
			s_wide = (Real)wide.back();
		s_on = ( getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900001, &x ) && !x.empty()
			&& GameLogic_autoTestCode( 900002, &y ) && !y.empty() ) ? 1 : 0;
		s_at.zero();
		if( s_on )
			s_at.set( (Real)x.back(), (Real)y.back(), 0.0f );
	}
	if( s_on != 1 || TheGameLogic->getFrame() % ( LOGICFRAMES_PER_SECOND / 8 > 0 ? LOGICFRAMES_PER_SECOND / 8 : 1 ) != 0 )
		return;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		const Coord3D *at = obj->getPosition();
		const Real off = max( (Real)fabs( at->x - s_at.x ), (Real)fabs( at->y - s_at.y ) );
		if( off > 170.0f && ( off > s_wide || !obj->isKindOf( KINDOF_STRUCTURE ) ) )
			continue;
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( obj->isKindOf( KINDOF_STRUCTURE ) && TheGameLogic->getFrame() % ( 5 * LOGICFRAMES_PER_SECOND ) == 0 )
		{
			const Player *owns = obj->getControllingPlayer();
			DEBUG_LOG(( "WATCH frame %u stands: '%s' %u of player %d at (%.1f,%.1f,%.1f) turned %.0f, %.0f by %.0f, built %.0f%%, made by %u, health %.0f of %.0f\n",
				TheGameLogic->getFrame(), obj->getTemplate()->getName().str(), obj->getID(), owns ? owns->getPlayerIndex() : -1, at->x, at->y, at->z,
				obj->getOrientation() * 180.0f / PI, obj->getGeometryInfo().getMajorRadius(), obj->getGeometryInfo().getMinorRadius(), obj->getConstructionPercent(),
				obj->getProducerID(), obj->getBodyModule() ? obj->getBodyModule()->getHealth() : 0.0f, obj->getBodyModule() ? obj->getBodyModule()->getMaxHealth() : 0.0f ));
		}
		if( ai == NULL || obj->isKindOf( KINDOF_PROJECTILE ) || off > 170.0f )
			continue;
		const Coord3D *goal = ai->getGoalPosition();
		const Path *path = ai->getPath();
		const Player *owner = obj->getControllingPlayer();
		const PhysicsBehavior *physics = obj->getPhysics();
		Int nodes = 0;
		const PathNode *last = NULL;
		if( path )
		{
			for( const PathNode *node = const_cast< Path * >( path )->getFirstNode(); node; node = node->getNext() )
			{
				++nodes;
				last = node;
			}
		}
		DEBUG_LOG(( "WATCH frame %u: '%s' %u of player %d at (%.1f,%.1f) turned %.0f, %.2f a frame | state %d%s%s%s, blocked %d frames%s, ignores %u | goal (%.0f,%.0f), path of %d to (%.0f,%.0f) | asked by %d, made by %u, inside %u, team '%s'\n",
			TheGameLogic->getFrame(), obj->getTemplate()->getName().str(), obj->getID(), owner ? owner->getPlayerIndex() : -1, at->x, at->y,
			obj->getOrientation() * 180.0f / PI, physics ? physics->getVelocityMagnitude() : 0.0f, (Int)ai->getCurrentStateID(), ai->isMoving() ? ", moving" : "",
			ai->isWaitingForPath() ? ", waits for a path" : "", ai->isAttacking() ? ", attacking" : "", ai->getNumFramesBlocked(),
			ai->isBlockedAndStuck() ? " and stuck" : "", ai->getIgnoredObstacleID(), goal ? goal->x : 0.0f, goal ? goal->y : 0.0f, nodes,
			last ? last->getPosition()->x : 0.0f, last ? last->getPosition()->y : 0.0f, (Int)ai->getLastCommandSource(), obj->getProducerID(),
			obj->getContainedBy() ? obj->getContainedBy()->getID() : 0, obj->getTeam() ? obj->getTeam()->getName().str() : "" ));
	}
}

/** (G241) Test runs only, ZH_REPLAY_AUTOTEST "900005:1": every five seconds which units on the ground have stood or driven on a
	* building's own ground for more than ten seconds, neither docking there nor told to walk through it.  Reads only. */
static void countThoseInBuildings( void )
{
	static Int s_on = -1;
	static std::map< ObjectID, UnsignedInt > s_since;
	if( s_on < 0 )
		s_on = ( getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900005, NULL ) ) ? 1 : 0;
	if( s_on != 1 || TheGameLogic->getFrame() % LOGICFRAMES_PER_SECOND != 0 )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const Bool tell = now % ( 5 * LOGICFRAMES_PER_SECOND ) == 0;
	std::map< ObjectID, UnsignedInt > still;
	Int stuck = 0, movers = 0;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL || obj->isKindOf( KINDOF_PROJECTILE ) || obj->isKindOf( KINDOF_STRUCTURE ) || obj->isKindOf( KINDOF_DOZER ) || obj->getContainedBy() != NULL
				|| obj->isEffectivelyDead() || !ai->isDoingGroundMovement() )
			continue;
		++movers;
		const PathfindCell *cell = TheAI->pathfinder()->getCell( obj->getLayer(), obj->getPosition() );
		if( cell == NULL || cell->getType() != PathfindCell::CELL_OBSTACLE || cell->getObstacleID() == INVALID_ID || cell->getObstacleID() == ai->getIgnoredObstacleID()
				|| ai->getCurrentStateID() == AI_DOCK )
			continue;
		const Object *building = TheGameLogic->findObjectByID( cell->getObstacleID() );
		if( building == NULL || !building->isKindOf( KINDOF_STRUCTURE ) )
			continue;
		const std::map< ObjectID, UnsignedInt >::const_iterator seen = s_since.find( obj->getID() );
		const UnsignedInt since = seen != s_since.end() ? seen->second : now;
		still[ obj->getID() ] = since;
		if( now - since < 10 * LOGICFRAMES_PER_SECOND )
			continue;
		++stuck;
		if( tell )
			DEBUG_LOG(( "IN A BUILDING frame %u: '%s' %u of player %d in '%s' %u%s for %u s at (%.0f,%.0f), state %d%s\n", now, obj->getTemplate()->getName().str(), obj->getID(),
				obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerIndex() : -1, building->getTemplate()->getName().str(), building->getID(),
				building->getID() == obj->getProducerID() ? ", where it was made," : "", ( now - since ) / LOGICFRAMES_PER_SECOND, obj->getPosition()->x, obj->getPosition()->y,
				(Int)ai->getCurrentStateID(), ai->isMoving() ? ", moving" : "" ));
	}
	s_since.swap( still );
	if( tell )
		DEBUG_LOG(( "IN A BUILDING frame %u: %d of %d units on the ground\n", now, stuck, movers ));
}

static Int TheCRCDiagRead = -1;									///< -1 until the environment is read
static Bool TheCRCDiagLog = FALSE;							///< "71:1"
static std::vector< UnsignedInt > TheCRCDiagDumps;	///< "70:F"
static UnsignedInt TheCRCDiagParts[ 6 ];				///< the running checksum after each part, the last check
static void readCRCDiag( void )
{
	if( TheCRCDiagRead >= 0 )
		return;
	TheCRCDiagRead = 1;
	std::vector< UnsignedInt > on;
	TheCRCDiagLog = GameLogic_autoTestCode( 71, &on ) && !on.empty() && on[ 0 ] != 0;
	GameLogic_autoTestCode( 70, &TheCRCDiagDumps );
	if( TheCRCDiagLog || !TheCRCDiagDumps.empty() )
		DEBUG_LOG(( "CRCDIAG: on - every check's parts %s, %d frames' bytes written\n", TheCRCDiagLog ? "logged" : "not logged",
			(Int)TheCRCDiagDumps.size() ));
}

/// a checksum that keeps the bytes it was given too, for the dump
class XferCRCKeepBytes : public XferCRC
{
public:
	std::string m_bytes;
protected:
	virtual void xferImplementation( void *data, Int dataSize )
	{
		XferCRC::xferImplementation( data, dataSize );
		if( data != NULL && dataSize > 0 )
			m_bytes.append( (const char *)data, (size_t)dataSize );
	}
};

static void writeCRCDumpLine( FILE *fp, const char *kind, UnsignedInt id, const char *name, Snapshot *part )
{
	XferCRCKeepBytes xfer;
	xfer.open( "crcdiag" );
	if( part != NULL )
		xfer.xferSnapshot( part );
	xfer.close();
	fprintf( fp, "%s %u %s %08X %u ", kind, id, name, xfer.getCRC(), (UnsignedInt)xfer.m_bytes.size() );
	static const char HEX[] = "0123456789ABCDEF";
	for( size_t i = 0; i < xfer.m_bytes.size(); ++i )
	{
		const unsigned char b = (unsigned char)xfer.m_bytes[ i ];
		fputc( HEX[ b >> 4 ], fp );
		fputc( HEX[ b & 15 ], fp );
	}
	fputc( '\n', fp );
}

static void writeCRCDump( UnsignedInt frame, Bool withPartition )
{
	const Bool playback = TheRecorder != NULL && TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK;
	AsciiString path;
	path.format( "%sCRCDump-%s-%u.txt", TheGlobalData->getPath_UserData().str(), playback ? "play" : "rec", frame );
	FILE *fp = fopen( path.str(), "w" );
	if( fp == NULL )
	{
		DEBUG_LOG(( "CRCDIAG: %s could not be written\n", path.str() ));
		return;
	}
	Int objects = 0;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject(), ++objects )
	{
		writeCRCDumpLine( fp, "OBJ", (UnsignedInt)obj->getID(), obj->getTemplate()->getName().str(), obj );
		// (G208) and what is no part of the check: how it was steered
		if( obj->getAI() != NULL )
		{
			char line[ 1024 ];
			obj->getAI()->describeSteering( line, sizeof( line ) );
			fprintf( fp, "STEER %u %s\n", (UnsignedInt)obj->getID(), line );
		}
	}
	fprintf( fp, "SEED 0 seed %08X\n", GetGameLogicRandomSeedCRC() );
	if( withPartition )
		writeCRCDumpLine( fp, "PART", 0, "ThePartitionManager", ThePartitionManager );
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
		writeCRCDumpLine( fp, "PLAYER", (UnsignedInt)i, TheNameKeyGenerator->keyToName( ThePlayerList->getNthPlayer( i )->getPlayerNameKey() ).str(),
			ThePlayerList->getNthPlayer( i ) );
	writeCRCDumpLine( fp, "PART", 0, "TheAI", TheAI );
	writeCRCDumpLine( fp, "PART", 0, "TheScriptEngine", TheScriptEngine );
	fprintf( fp, "LOCAL %d KEYBOARD %d MODE %d REPLAY %d\n", ThePlayerList->getLocalPlayer() ? ThePlayerList->getLocalPlayer()->getPlayerIndex() : -1,
		ThePlayerList->getKeyboardPlayer() ? ThePlayerList->getKeyboardPlayer()->getPlayerIndex() : -1, (Int)TheGameLogic->getGameMode(),
		TheGameLogic->isInReplayGame() ? 1 : 0 );
	fclose( fp );
	DEBUG_LOG(( "CRCDIAG: frame %u's parts (%d objects) written to %s\n", frame, objects, path.str() ));
}


#include "Common/UnitTimings.h" //Contains the DO_UNIT_TIMINGS define jba.		 
// If defined, the game times various units.
#ifdef DO_UNIT_TIMINGS
#pragma MESSAGE("*** WARNING *** DOING DO_UNIT_TIMINGS!!!!")
Bool g_UT_gotUnit = false;
const ThingTemplate *g_UT_curThing = NULL;
Bool g_UT_startTiming = false;
FILE *g_UT_timingLog=NULL;
FILE *g_UT_commaLog=NULL;
// Note - this is only for gathering timing data!  DO NOT DO THIS IN REGULAR CODE!!!  JBA
#define BRUTAL_TIMING_HACK
#include "../../GameEngineDevice/Include/W3DDevice/GameClient/Module/W3DModelDraw.h"
extern void externalAddTree(Coord3D location, Real scale, Real angle, AsciiString name);
#endif


#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif




// I'm making this larger now that we know how big our maps are going to be. 
enum { OBJ_HASH_SIZE	= 8192 };

/// The GameLogic singleton instance
GameLogic *TheGameLogic = NULL;



// ------------------------------------------------------------------------------------------------
/** This enum is for loading screen bar progress */
/* (G534) Percents, each stage's share of the time that a big map with a hundred players takes (the log's LOADING CLOCK).  They were numbers one
	 after the other with a seat's worth of them in two places: with room for a hundred seats they ran to 100 in the first third of the loading, on
	 to 113, back to 81 and up to 185, and a network match said "waiting for the others" from there on. */
// ------------------------------------------------------------------------------------------------
enum
{
	LOAD_PROGRESS_START =0,
	LOAD_PROGRESS_POST_PARTICLE_INI_LOAD = 1,
	LOAD_PROGRESS_POST_LOAD_MAP = 29,
	LOAD_PROGRESS_SIDE_POPULATION = 35,		// the loop over the seats goes from the first to the second
	LOAD_PROGRESS_SIDE_POPULATION_END = 37,
	LOAD_PROGRESS_POST_SIDE_LIST_INIT = 38,
	LOAD_PROGRESS_POST_PLAYER_LIST_RESET = 43,
	LOAD_PROGRESS_POST_SCRIPT_ENGINE_NEW_MAP = 44,
	LOAD_PROGRESS_POST_VICTORY_CONDITION_SETUP = 45,
	LOAD_PROGRESS_POST_VICTORY_CONDITION_SET_VICTORY_CONDITION = 46,
	LOAD_PROGRESS_POST_GHOST_OBJECT_MANAGER_RESET = 48,
	LOAD_PROGRESS_POST_TERRAIN_LOGIC_NEW_MAP = 49,
	LOAD_PROGRESS_POST_BRIDGE_LOAD = 50,
	LOAD_PROGRESS_POST_PATHFINDER_NEW_MAP = 58,

	LOAD_PROGRESS_LOOP_ALL_THE_FREAKN_OBJECTS = 59,
	LOAD_PROGRESS_MAX_ALL_THE_FREAKN_OBJECTS = 64,// THE END OF THE BIG ASS PROGRESS PAUSE

	LOAD_PROGRESS_LOOP_INITIAL_NETWORK_BUILDINGS = 65,		// and so does the loop over the players' first bases
	LOAD_PROGRESS_LOOP_INITIAL_NETWORK_BUILDINGS_END = 69,
	LOAD_PROGRESS_POST_INITIAL_NETWORK_BUILDINGS = 70,

	LOAD_PROGRESS_POST_PRELOAD_ASSETS = 96,
	LOAD_PROGRESS_POST_STARTING_CAMERA = 97,
	LOAD_PROGRESS_POST_STARTING_CAMERA_2 = 98,
	LOAD_PROGRESS_END = 100,
	LOAD_PROGRESS_WAITING = 101		// "keep greater then 100": loaded, the others are not yet
};

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
static Waypoint * findNamedWaypoint(AsciiString name)
{
	for (Waypoint *way = TheTerrainLogic->getFirstWaypoint(); way; way = way->getNext())
	{
		if (way->getName() == name)
		{
			return way;
		}
	}
	return NULL;
}

/* setFPMode() moved to its own translation unit, Source/GameLogic/System/FPUControl.cpp, so a
	 test can call it without linking the whole of GameLogic. */


thread_local Bool GameLogic::s_isInUpdate = FALSE;

// ------------------------------------------------------------------------------------------------
/** GameLogic class constructor */
// ------------------------------------------------------------------------------------------------
GameLogic::GameLogic( void )
{
	//Added By Sadullah Nader
	//Initializations missing and necessary
	m_background = NULL;
	m_CRC = 0;
	s_isInUpdate = FALSE;
	m_lookedFrame = m_targetsFrame = 0xffffffffu;		// (G148, G150)
	m_lookingForTargets = FALSE;

	m_rankPointsToAddAtGameStart = 0;

	for(Int i = 0; i < MAX_SLOTS; i++)
	{
		m_progressComplete[i] = FALSE;
		m_progressCompleteTimeout[i] = 0;
	}

	m_shouldValidateCRCs = FALSE;
	
	m_startNewGame = FALSE;
	//

	m_frame = 0;
	m_frameForClient = 0;
	m_frameObjectsChangedTriggerAreas = 0;
	m_width = 0;
	m_height = 0;
	m_objList = NULL;
	dropObjectRow();		// (G155)
	m_curUpdateModule = NULL;
	m_nextObjID = INVALID_ID;
	m_objListSeq = 0;		// (G115t)
	m_nextObjIDFromSave = INVALID_ID;
	m_startNewGame = FALSE;
	m_gameMode = GAME_NONE;
	m_rankLevelLimit = 1000;
	m_peaceTimeEndFrame = 0;
	m_kickVoteTarget = -1;
	m_kickVoteEndFrame = 0;
	m_kickVoteYesMask = 0;
	m_unitCap = 0;
	m_proRules = FALSE;
	m_incomeSharing = INCOME_SHARING_OFF;
	m_techRespawnDelay = 0;
	m_supplyPileLimit = 0;
	m_parallelEngine = 0;
	m_rulesGeneration = 0;
	m_scheduleOn = FALSE;							// (G128)
	m_scheduleSweeping = FALSE;
	m_scheduleFrame = 0;
	m_scheduleAt = 0;
	m_scheduleStatusFrom = m_scheduleStatusTo = -1;
	m_schedulePhysicsFrom = m_schedulePhysicsTo = -1;		// (G139)
	m_schedulePhysicsDone = FALSE;
	m_schedulePhysicsDataSets = 0;
	m_scheduleNormalFrom = -1;
	m_scheduleAloneFrom = m_scheduleAloneTo = -1;		// (G141)
	m_scheduleFreeNode = m_scheduleFar = -1;
	for( Int bucket = 0; bucket < SCHEDULE_FRAMES; ++bucket )
		m_scheduleHead[ bucket ] = -1;
	m_rulesForcedFrom = 0xFFFFFFFFu;
	m_rulesForcedGeneration = 0;
	m_loadedRandomPending = FALSE;
	m_loadedSleepyPending = FALSE;
	m_gamePaused = FALSE;
	m_inputEnabledMemory = TRUE;
	m_mouseVisibleMemory = TRUE;
	m_loadScreen = NULL;
	m_loadScreenHeld = LOAD_SCREEN_NOT_HELD;
	m_heldPasses = 0;
	m_heldSmoothPasses = 0;
	m_heldSince = m_heldLastPass = 0;
	m_matchLoadStart = 0;
	m_forceGameStartByTimeOut = FALSE;
#ifdef DUMP_PERF_STATS
	m_overallFailedPathfinds = 0;
#endif

	m_loadingMap = FALSE;
	m_loadingSave = FALSE;
	m_loadingObjects = FALSE;
	m_loadingWithoutScreen = FALSE;
	m_clearingGameData = FALSE;
}

// ------------------------------------------------------------------------------------------------
/** Utility function to set class variables to default values. */
// ------------------------------------------------------------------------------------------------
void GameLogic::setDefaults( Bool loadingSaveGame )
{
	m_frame = 0;
	m_width = DEFAULT_WORLD_WIDTH;
	m_height = DEFAULT_WORLD_HEIGHT;
	m_objList = NULL;
	dropObjectRow();		// (G155)
#ifdef ALLOW_NONSLEEPY_UPDATES
	m_normalUpdates.clear();
#endif
	clearSleepyUpdates();
	m_curUpdateModule = NULL;

	//
	// only reset the next object ID allocater counter when we're not loading a save game.
	// for save games, we read this value out of the save game file and it is important
	// that we preserve it as we load and execute the game
	//
	if( loadingSaveGame == FALSE )
		m_nextObjID = (ObjectID)1;

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
Bool GameLogic::isInSinglePlayerGame( void )
{
	return (m_gameMode == GAME_SINGLE_PLAYER ||
		(TheRecorder && TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK && TheRecorder->getGameMode() == GAME_SINGLE_PLAYER));
}


//-------------------------------------------------------------------------------------------------
/** Destroy all objects immediately */
//-------------------------------------------------------------------------------------------------
void GameLogic::destroyAllObjectsImmediate()
{
	// destroy all remaining objects
	Object *obj;
	Object *nextObj;
	for( obj = m_objList; obj; obj = nextObj )
	{
		nextObj = obj->getNextObject();
		destroyObject( obj );
	}

	// process the destroy list immediately
	processDestroyList();
	DEBUG_ASSERTCRASH( m_objList == NULL, ("destroyAllObjectsImmediate: Object list not cleared\n") );

}  // end destroyAllObjectsImmediate

//-------------------------------------------------------------------------------------------------
/**GameLogic class destructor, the destruction order should mirror the
 * initialization order */
// ------------------------------------------------------------------------------------------------
GameLogic::~GameLogic()
{

	// clear any object TOC we might have
	m_objectTOC.clear();

	if (m_background)
	{
		m_background->destroyWindows();
		m_background->deleteInstance();
		m_background = NULL;
	}

	// destroy all remaining objects
	destroyAllObjectsImmediate();

	// delete the logical terrain
	delete TheTerrainLogic;
	TheTerrainLogic = NULL;

	delete TheGhostObjectManager;
	TheGhostObjectManager=NULL;

	// delete the partition manager
	delete ThePartitionManager;
	ThePartitionManager = NULL;

	delete TheScriptActions;
	TheScriptActions = NULL;

	delete TheScriptConditions;
	TheScriptConditions = NULL;

	// delete the Script Engine
	delete TheScriptEngine;
	TheScriptEngine = NULL;
	
	// Null out TheGameLogic
	TheGameLogic = NULL;
}

// ------------------------------------------------------------------------------------------------
/** (re)initialize the instance. */
// ------------------------------------------------------------------------------------------------
void GameLogic::init( void )
{

	setFPMode();

	/// @todo Clear object and destroy lists
	setDefaults( FALSE );

	// create the partition manager
	ThePartitionManager = NEW PartitionManager;
	ThePartitionManager->init();
	ThePartitionManager->setName("ThePartitionManager");


	// Create system for holding deleted objects that are
	// still in the partition manager because player has a fogged
	// view of them.
	TheGhostObjectManager = createGhostObjectManager();

	// create the terrain logic
	TheTerrainLogic = createTerrainLogic();
	TheTerrainLogic->init();
	TheTerrainLogic->setName("TheTerrainLogic");

	// Create script engine system.
	TheScriptActions = NEW ScriptActions;		 // Basically, a subsystem of TheScriptEngine.
	TheScriptConditions = NEW ScriptConditions;	 // Basically, a subsystem of TheScriptEngine.
	TheScriptEngine = NEW ScriptEngine;
	TheScriptEngine->init();
	TheScriptEngine->setName("TheScriptEngine");

	// create a team for the player
	//DEBUG_ASSERTCRASH(ThePlayerList, ("null ThePlayerList"));
	//ThePlayerList->setLocalPlayer(0);

	m_CRC = 0;
	m_crcSnapshots.clear();
	m_gamePaused = FALSE;
	m_inputEnabledMemory = TRUE;
	m_mouseVisibleMemory = TRUE;
	for(Int i = 0; i < MAX_SLOTS; ++i)
	{
		m_progressComplete[i] = FALSE;
		m_progressCompleteTimeout[i] = 0;
	}
	m_forceGameStartByTimeOut = FALSE;

	m_isScoringEnabled = TRUE;
	m_showBehindBuildingMarkers = TRUE;
	m_drawIconUI = TRUE;
	m_showDynamicLOD = TRUE;
	m_scriptHulkMaxLifetimeOverride = -1;

	s_isInUpdate = FALSE;

	m_rankPointsToAddAtGameStart = 0;
}

// the water table as it was before a map.ini's WaterSet blocks, put back by reset()
static WaterSetting s_waterSettingsBeforeMapINI[ TIME_OF_DAY_COUNT ];
static Bool s_waterSettingsSaved = FALSE;

/* Whether this match's startNewGame found the map's map.ini and read it.  The mismatch dump writes
	 it down: a map transfer that left the receiver without the file plays a different rule set on one
	 machine (DESYNC-AUDIT.md), and both dumps agreeing on this line rules that out. */
static Bool s_mapINILoaded = FALSE;

//-------------------------------------------------------------------------------------------------
/** Reset the game logic systems */
//-------------------------------------------------------------------------------------------------
void GameLogic::reset( void )
{
	LogicThread::finishBetweenTicks();		// (G129)
	m_lookers.clear();
	m_lookWants.clear();
	m_lookedFrame = m_targetsFrame = 0xffffffffu;		// (G150)
	Player::dropAllRosters();		// (G135)
	m_thingTemplateBuildableOverrides.clear();
	m_controlBarOverrides.clear();

	// a load that failed part way must not hand its stream or heap order to the next one
	m_loadedRandomPending = FALSE;
	m_loadedSleepyPending = FALSE;
	m_loadedSleepyOrder.clear();

	// set the hash to be rather large. We need to optimize this value later.
//	m_objHash.clear();
//	m_objHash.resize(OBJ_HASH_SIZE);
	m_objVector.clear();
	m_objVector.resize(OBJ_HASH_SIZE, NULL);
	m_objInStretch.clear();
	m_frameForClient = 0;

	/* Unpause properly rather than just clearing the flag.  Loading a save from the in-game menu
		 resets while the game is paused, and setGamePaused is where the mouse comes back, the audio
		 restarts and input is handed back to the player - clearing the flag by hand skips all of it,
		 which is why the camera would not scroll at the screen edge after such a load. */
	setGamePaused( FALSE );

	m_inputEnabledMemory = TRUE;
	m_mouseVisibleMemory = TRUE;
	setFPMode();

	// destroy all objects.  This is a clear-out the way clearGameData's is, and a Load from the in-game
	// menu comes here without passing clearGameData: a paratrooper whose chute went first "landed" off
	// the map, fired his death weapon, and its debris was built for a player list already emptied.
	{
		LatchRestore<Bool> clearing( m_clearingGameData, TRUE );
		destroyAllObjectsImmediate();
	}

	m_nextObjID = (ObjectID)1;
	m_pendingTechBuildings.clear();
	m_killZoneQueue.clear();

	m_frameObjectsChangedTriggerAreas = 0;

	TheGhostObjectManager->reset();
	ThePartitionManager->reset();
	TheTerrainLogic->reset();
	TheAI->reset();
	TheScriptEngine->reset();

	m_CRC = 0;
	m_crcSnapshots.clear();
	for(Int i = 0; i < MAX_SLOTS; ++i)
	{
		m_progressComplete[i] = FALSE;
		m_progressCompleteTimeout[i] = 0;
	}
	m_forceGameStartByTimeOut = FALSE;

	if(TheStatsCollector)
	{
		delete TheStatsCollector;
		TheStatsCollector = NULL;
	}

	// clear any table of contents we have
	m_objectTOC.clear();

	setDefaults( FALSE );

	m_isScoringEnabled = TRUE;
	m_showBehindBuildingMarkers = TRUE;
	m_drawIconUI = TRUE;
	m_showDynamicLOD = TRUE;
	m_scriptHulkMaxLifetimeOverride = -1;

	// Clean up any water transparency overrides that were generated for this map.
	WaterTransparencySetting *wt = (WaterTransparencySetting*) TheWaterTransparency.getNonOverloadedPointer();
	TheWaterTransparency = (WaterTransparencySetting*) wt->deleteOverrides();

	// Clean up any weather overrides that were generated for this map.
	WeatherSetting *ws = (WeatherSetting*) TheWeatherSetting.getNonOverloadedPointer();
	TheWeatherSetting = (WeatherSetting*) ws->deleteOverrides();
	// the snow manager copied the map's numbers when the Weather block was read
	if (TheSnowManager)
		TheSnowManager->updateIniSettings();

	// WaterSet has no override chain: the block writes straight into the time-of-day table
	if (s_waterSettingsSaved)
	{
		for (Int i = 0; i < TIME_OF_DAY_COUNT; ++i)
			WaterSettings[ i ] = s_waterSettingsBeforeMapINI[ i ];
		s_waterSettingsSaved = FALSE;
	}

	m_rankPointsToAddAtGameStart = 0;
}  // end reset

/** 2026-11-30 (Mirror Madness, mm37): facing, if given, turns the object to that angle (radians, anticlockwise from
	* east, as every angle of the map is) instead of its template's PlacementViewAngle - only for the human player's
	* starting building on a map that asks for it (mapStartFacing). */
static Object * placeObjectAtPosition(Int slotNum, AsciiString objectTemplateName, Coord3D& pos, Player *pPlayer,
																	const PlayerTemplate *pTemplate, const Real *facing = NULL)
{
	const ThingTemplate* btt = TheThingFactory->findTemplate(objectTemplateName);

	DEBUG_ASSERTCRASH(btt, ("TheThingFactory didn't find a template in placeObjectAtPosition()") );

	Object *obj = TheThingFactory->newObject( btt, pPlayer->getDefaultTeam() );
	DEBUG_ASSERTCRASH(obj, ("TheThingFactory didn't give me a valid Object for player %d's (%s) starting building\n",
		slotNum, WideCharAsUtf8( pTemplate->getDisplayName().str() ).str()));
	if (obj)
	{
		obj->setOrientation(facing ? *facing : obj->getTemplate()->getPlacementViewAngle());	
		obj->setPosition( &pos );

		//DEBUG_LOG(("Placed a starting building for %s at waypoint %s\n", playerName.str(), waypointName.str()));
		CRCDEBUG_LOG(("Placed an object for %s at pos (%g,%g,%g)\n", WideCharAsUtf8( pPlayer->getPlayerDisplayName().str() ).str(),
			pos.x, pos.y, pos.z));
		DUMPCOORD3D(&pos);

		Team *team = pPlayer->getDefaultTeam();
		// Now onCreates were called at the constructor.  This magically created
		// thing needs to be considered as Built for Game specific stuff.
		for (BehaviorModule** m = obj->getBehaviorModules(); *m; ++m)
		{
			CreateModuleInterface* create = (*m)->getCreate();
			if (!create)
				continue;
			create->onBuildComplete();
		}

		// Since the team now has members, activate it.
		// srj sez: team should not be null, but could be for ill-formed user maps. so don't crash.
		if (team)
			team->setActive();
		TheAI->pathfinder()->addObjectToPathfindMap(obj);
		if (obj->getAIUpdateInterface() && !obj->isKindOf(KINDOF_IMMOBILE)) {
			CRCDEBUG_LOG(("Not immobile - adjusting dest\n"));
			if (TheAI->pathfinder()->adjustDestination(obj, obj->getAIUpdateInterface()->getLocomotorSet(), &pos)) {
				DUMPCOORD3D(&pos);
				TheAI->pathfinder()->updateGoal(obj, &pos, LAYER_GROUND);	// Units always start on the ground for now.  jba.
				obj->setPosition( &pos );
			}
		}
	}

	return obj;
}

/** 2026-11-29 (Mirror Madness): how many of its first starting unit - the faction's dozer or worker - the map
	* starts its human player with: an area named "MM Start Workers N" asks for N in all (Level 1 one, Level 2 two,
	* Level 3 three).  A map without such an area starts everyone with one, as always. */
static Int mapStartWorkers( void )
{
	static const char prefix[] = "MM Start Workers";
	for( const PolygonTrigger *t = PolygonTrigger::getFirstPolygonTrigger(); t != NULL; t = t->getNext() )
	{
		const AsciiString name = t->getTriggerName();
		if( !name.startsWith( prefix ) )
			continue;
		const Int asked = atoi( name.str() + strlen( prefix ) );
		return asked < 1 ? 1 : ( asked > 10 ? 10 : asked );
	}
	return 1;
}

/** 2026-11-30 (Mirror Madness, mm37): the starting building can be turned to face a way
	* of the map's choosing.  An area named "MM Start Facing D" turns the human player's
	* starting building to D degrees (anticlockwise from east); a map without one gives it its template's
	* PlacementViewAngle, as always. */
static Bool mapStartFacing( Real *facing )
{
	static const char prefix[] = "MM Start Facing";
	for( const PolygonTrigger *t = PolygonTrigger::getFirstPolygonTrigger(); t != NULL; t = t->getNext() )
	{
		const AsciiString name = t->getTriggerName();
		if( !name.startsWith( prefix ) )
			continue;
		*facing = (Real)( atof( name.str() + strlen( prefix ) ) * PI / 180.0 );
		return TRUE;
	}
	return FALSE;
}

static void placeNetworkBuildingsForPlayer(Int slotNum, const GameSlot *pSlot, Player *pPlayer, const PlayerTemplate *pTemplate)
{
	Int startPos = pSlot->getStartPos();
	AsciiString waypointName;
	waypointName.format("Player_%d_Start", startPos+1); // start pos waypoints are 1-based

	AsciiString rallyWaypointName;
	rallyWaypointName.format("Player_%d_Rally", startPos+1); // start pos waypoints are 1-based

	Waypoint *waypoint = findNamedWaypoint(waypointName);
	Waypoint *rallyWaypoint = findNamedWaypoint(rallyWaypointName);
	DEBUG_ASSERTCRASH(waypoint, ("Player %d has no starting waypoint (Player_%d_Start)\n", slotNum, startPos));
	if (!waypoint)
		return;

	Coord3D pos = *waypoint->getLocation();
	pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );

	AsciiString buildingTemplateName = pTemplate->getStartingBuilding();

	DEBUG_ASSERTCRASH(!buildingTemplateName.isEmpty(), ("no starting building type for player %d (playertemplate %s)\n",
		slotNum, WideCharAsUtf8( pTemplate->getDisplayName().str() ).str()));
	if (buildingTemplateName.isEmpty())
		return;

	DEBUG_LOG(("Placing starting building at waypoint %s\n", waypointName.str()));
	Real startFacing = 0.0f;
	const Bool turned = pSlot->isHuman() && mapStartFacing( &startFacing );
	Object *conYard = placeObjectAtPosition(slotNum, buildingTemplateName, pos, pPlayer, pTemplate, turned ? &startFacing : NULL);
	if (turned)
		DEBUG_LOG(("MM START FACING: %s at (%.0f, %.0f) turned to %.1f degrees\n", buildingTemplateName.str(), pos.x, pos.y,
			startFacing * 180.0f / PI));

	if (!conYard)
		return;

	pPlayer->onStructureCreated(NULL, conYard);
	// placeObjectAtPosition made it finished, so joining the team already counted its power, and
	// onStructureConstructionComplete counts it again: a command center given EnergyProduction
	// started every player at twice that, and the spare half stayed after it was sold
	conYard->friend_adjustPowerForPlayer(FALSE);
	pPlayer->onStructureConstructionComplete(NULL, conYard, FALSE);

	//pos.x -= conYard->getGeometryInfo().getBoundingSphereRadius()/2;
	pos.y -= conYard->getGeometryInfo().getBoundingSphereRadius()/2;
	pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );

	if (rallyWaypoint)
	{
		pos = *rallyWaypoint->getLocation();
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
	}

	for (Int i=0; i<MAX_MP_STARTING_UNITS; ++i)
	{
		AsciiString objName = pTemplate->getStartingUnit(i);
		if (objName.isNotEmpty())
		{
			Coord3D objPos = pos;
			FindPositionOptions options;
			options.minRadius = conYard->getGeometryInfo().getBoundingSphereRadius() * 0.7f;
			options.maxRadius = conYard->getGeometryInfo().getBoundingSphereRadius() * 1.3f;
			DEBUG_LOG(("Placing starting object %d (%s)\n", i, objName.str()));
			ThePartitionManager->update();
			Bool foundPos = ThePartitionManager->findPositionAround(&pos, &options, &objPos);
			if (foundPos)
			{
				Object *unit = placeObjectAtPosition(slotNum, objName, objPos, pPlayer, pTemplate);
				if (unit) {
					pPlayer->onUnitCreated(NULL, unit);
				}
			}
			else
			{
				DEBUG_LOG(("Could not find position\n"));
			}
		}
	}

	// Mirror Madness: the human player's further dozers or workers (mapStartWorkers), round the command center as the
	// first; after every starting unit, so a game on any other map places exactly what it always has, in the same order
	const Int workers = pSlot->isHuman() ? mapStartWorkers() : 1;
	const AsciiString workerName = pTemplate->getStartingUnit(0);
	for (Int n = 1; n < workers && workerName.isNotEmpty(); ++n)
	{
		Coord3D objPos = pos;
		FindPositionOptions options;
		options.minRadius = conYard->getGeometryInfo().getBoundingSphereRadius() * 0.7f;
		options.maxRadius = conYard->getGeometryInfo().getBoundingSphereRadius() * 1.3f;
		ThePartitionManager->update();
		if (ThePartitionManager->findPositionAround(&pos, &options, &objPos))
		{
			Object *unit = placeObjectAtPosition(slotNum, workerName, objPos, pPlayer, pTemplate);
			if (unit)
				pPlayer->onUnitCreated(NULL, unit);
			DEBUG_LOG(("MM START WORKERS: %s %d of %d at (%.0f, %.0f)\n", workerName.str(), n + 1, workers, objPos.x, objPos.y));
		}
		else
			DEBUG_LOG(("MM START WORKERS: no room for %s %d of %d\n", workerName.str(), n + 1, workers));
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
LoadScreen *GameLogic::getLoadScreen( Bool loadingSaveGame )
{
	if( m_loadingWithoutScreen )
		return NULL;

	switch (m_gameMode)
	{
	case GAME_SHELL:
		return NEW ShellGameLoadScreen;
		break;                         
	case GAME_SINGLE_PLAYER:
	{
		Campaign* currentCampaign = TheCampaignManager->getCurrentCampaign();
		if( currentCampaign && loadingSaveGame == FALSE )
		{
			if ( currentCampaign->m_isChallengeCampaign) 
			{
				return NEW ChallengeLoadScreen;
			}
			return NEW SinglePlayerLoadScreen;
		}
		else
			return NEW ShellGameLoadScreen;
		break;
	}
	case GAME_SKIRMISH:
		return NEW MultiPlayerLoadScreen;
		break;
	case GAME_LAN:
		return NEW MultiPlayerLoadScreen;
		break;
	case GAME_REPLAY:
		return NEW ShellGameLoadScreen;
		break;
	case GAME_INTERNET:
		return NEW GameSpyLoadScreen;
		break;
	case GAME_NONE:
	default:
		return NULL;
	}

}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void handleNameChange( MapObject *mapObj )
{
	if( !mapObj->getName().compare( "AmericaTankLeopard" ) )
	{
		mapObj->setName( "AmericaTankCrusader" );
		const ThingTemplate *thingTemplate = TheThingFactory->findTemplate( mapObj->getName() );
		mapObj->setThingTemplate( thingTemplate );
	}
	if( !mapObj->getName().compare( "AmericaVehicleHumVee" ) )
	{
		mapObj->setName( "AmericaVehicleHumvee" );
		const ThingTemplate *thingTemplate = TheThingFactory->findTemplate( mapObj->getName() );
		mapObj->setThingTemplate( thingTemplate );
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
static void checkForDuplicateColors( GameInfo *game )
{
	if(!game)
		return;
	Int i;

	// In QuickMatch, people can possibly set preferred color and house.
	// Here, we check for collisions in the color choice.  If there is a
	// collision, the first player will get the color, and the other(s)
	// will map to random.
	for (i=game->getSlotCount()-1; i>=0; --i)
	{
		GameSlot *slot = game->getSlot(i);

		if (!slot || !slot->isOccupied())
			continue;

		Int colorIdx = slot->getColor();
		if (colorIdx < 0 || colorIdx >= TheMultiplayerSettings->getNumColors())
			continue; // don't need to fix up random ones

		slot->setColor(-1);
		if (!game->isColorTaken(colorIdx))
		{
			// we were the only one using the color.  it is safe to keep using it.
			slot->setColor(colorIdx);
		}
		else if (colorIdx >= 0)
		{
			DEBUG_LOG(("Clearing color %d for player %d\n", colorIdx, i));
		}
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
static void populateRandomSideAndColor( GameInfo *game, Bool dealSides = TRUE )
{
	if(!game)
		return;
	Int i;

	for (i=0; i<game->getSlotCount(); ++i)
	{
		GameSlot *slot = game->getSlot(i);

		if (!slot || !slot->isOccupied())
			continue;

		// clean up random factions: plain Random draws from every playable template the data does not
		// keep out (RandomExcluded), a pool from the templates the player ticked; both lists come from
		// the INI and the slot string, the same on every machine
		Int playerTemplateIdx = slot->getPlayerTemplate();
		DEBUG_LOG(("Player %d has playerTemplate index %d\n", i, playerTemplateIdx));
		if (dealSides && IsRandomPlayerTemplate(playerTemplateIdx))
		{
			std::vector<Int> draw;
			GetRandomDraw(playerTemplateIdx, game->oldFactionsOnly(), draw);
			// our RNG is basically shit -- horribly nonrandom at the start of the sequence.
			// get a few values at random to get rid of the dreck.
			// there's no mathematical basis for this, but empirically, it helps a lot.
			UnsignedInt silly = GetGameLogicRandomSeed() % 7;
			for (Int poo = 0; poo < silly; ++poo)
			{
				GameLogicRandomValue(0, 1);	// ignore result
			}
			playerTemplateIdx = draw[GameLogicRandomValue(0, 1000) % draw.size()];
			DEBUG_LOG(("Setting playerTemplateIdx %d to %d\n", i, playerTemplateIdx));
			slot->setPlayerTemplate(playerTemplateIdx);
		}
		DEBUG_ASSERTCRASH(playerTemplateIdx == PLAYERTEMPLATE_OBSERVER || ThePlayerTemplateStore->getNthPlayerTemplate(playerTemplateIdx),
			("Non-random bad playerTemplate %d in slot %d\n", playerTemplateIdx, i));

		Int colorIdx = slot->getColor();
		if (colorIdx < 0 || colorIdx >= TheMultiplayerSettings->getNumColors())
		{
			DEBUG_ASSERTCRASH(colorIdx == -1, ("Non-random bad color %d in slot %d\n", colorIdx, i));
			// 2026-12-03: dealt from the first sixteen colours while one of them is free - every match of
			// sixteen or fewer, so this draws exactly as before the colours past them were added; then from those
			// (MultiplayerColorsReforged.ini), and with every colour taken one is shared
			const Int numColors = TheMultiplayerSettings->getNumColors();
			Int drawFirst = 0;
			Int drawLast = TheMultiplayerSettings->getNumRandomColors() - 1;
			Bool colourFree = FALSE;
			for (Int c = drawFirst; c <= drawLast && !colourFree; ++c)
				colourFree = !game->isColorTaken(c);
			if (!colourFree && drawLast < numColors - 1)
			{
				drawFirst = drawLast + 1;
				drawLast = numColors - 1;
				for (Int c = drawFirst; c <= drawLast && !colourFree; ++c)
					colourFree = !game->isColorTaken(c);
			}
			if (!colourFree)
				colorIdx = GameLogicRandomValue(0, numColors-1);
			while (colorIdx == -1)
			{
				colorIdx = GameLogicRandomValue(drawFirst, drawLast);
				if (game->isColorTaken(colorIdx))
					colorIdx = -1;
			}
			DEBUG_LOG(("Setting color %d to %d\n", i, colorIdx));
			slot->setColor(colorIdx);
		}
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
/** (G218) How many of a map's start spots a match deals out.  The engine counts a map's spots as far as it has seats, and
	Hotstepper has 64: with 56 seats the last eight were never dealt, with 100 they are.  That changes who starts where,
	so a match of the rules before G218 is dealt over the first 56 as it was - unless more than 56 play in it, which only
	an engine with more seats can have started. */
static Int spotsDealt( const MapMetaData *md, const GameInfo *game )
{
	if (game->getRulesGeneration() >= RULES_GENERATION_G218 || md->m_numPlayers <= SEATS_BEFORE_G218)
		return md->m_numPlayers;
	Int taken = 0;
	for (Int i = 0; i < MAX_GAME_SLOTS; ++i)
	{
		const GameSlot *slot = game->getConstSlot( i );
		if (slot != NULL && slot->isOccupied())
			++taken;
	}
	return taken > SEATS_BEFORE_G218 ? md->m_numPlayers : (Int)SEATS_BEFORE_G218;
}

static void populateRandomStartPosition( GameInfo *game )
{
	if(!game)
		return;

	Int i;
	Int numPlayers = MAX_SLOTS;
	const MapMetaData *md = TheMapCache->findMap( game->getMap() );
  DEBUG_ASSERTCRASH( md , ("Could not find map %s in the mapcache", game->getMap().str()));
	/* The map cache is this machine's own.  Without the map it deals over the network's eight (MAX_SLOTS) spots where a
		 machine that has it deals over the map's, so a network game or a replay refuses the start (the
		 corrupt-map path in update) instead of splitting into two games on the first draw. */
	if (md == NULL && (TheGameLogic->isInMultiplayerGame() || TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK))
	{
		DEBUG_LOG(("populateRandomStartPosition: no map %s in the cache, a network game or replay is refused\n", game->getMap().str()));
		throw ERROR_CORRUPT_FILE_FORMAT;
	}
	if (md)
		numPlayers = spotsDealt( md, game );
	else
		DEBUG_LOG(("populateRandomStartPosition: no map %s, start spots are dealt without distances\n", game->getMap().str()));

	// generate a map of start spot distances
	Real startSpotDistance[MAX_GAME_SLOTS][MAX_GAME_SLOTS];
	for (i=0; i<MAX_GAME_SLOTS; ++i)
	{
		for (Int j=0; j<MAX_GAME_SLOTS; ++j)
		{
			if (md && i != j && (i<numPlayers && j<numPlayers))
			{
				AsciiString w1, w2;
				w1.format("Player_%d_Start", i+1);
				w2.format("Player_%d_Start", j+1);
				WaypointMap::const_iterator c1 = md->m_waypoints.find(w1);
				WaypointMap::const_iterator c2 = md->m_waypoints.find(w2);
				if (c1 == md->m_waypoints.end() || c2 == md->m_waypoints.end())
				{
					// couldn't find a waypoint.  must be kinda far away.
					startSpotDistance[i][j] = 1000000.0f;
				}
				else
				{
					Coord3D p1 = c1->second;
					Coord3D p2 = c2->second;
					startSpotDistance[i][j] = sqrt( sqr(p1.x-p2.x) + sqr(p1.y-p2.y) );
				}
			}
			else
			{
				startSpotDistance[i][j] = 0.0f; // not gonna need this
			}
		}
	}

	// see if a start spot has been chosen at all yet
	Bool hasStartSpotBeenPicked = FALSE;
	Bool taken[MAX_GAME_SLOTS];
	for (i=0; i<MAX_GAME_SLOTS; ++i)
	{
		taken[i] = (i<numPlayers)?FALSE:TRUE;
	}
	for (i=0; i<game->getSlotCount(); ++i)
	{
		GameSlot *slot = game->getSlot(i);

		if (!slot || !slot->isOccupied() || slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER)
			continue;

		Int posIdx = slot->getStartPos();
		if (posIdx >= 0 || posIdx >= numPlayers)
		{
			hasStartSpotBeenPicked = TRUE;
			taken[posIdx] = TRUE;
		}
	}

#if 0  //GS  The old way puts everyone as far apart as possible.
	// now pick non-observer spots
	for (i=0; i<game->getSlotCount(); ++i)
	{
		GameSlot *slot = game->getSlot(i);

		if (!slot || !slot->isOccupied() || slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER)
			continue;

		// clean up random start spots
		Int posIdx = slot->getStartPos();
		if (posIdx < 0 || posIdx >= numPlayers)
		{
			DEBUG_ASSERTCRASH(posIdx == -1, ("Non-random bad start position %d in slot %d\n", posIdx, i));
			if (hasStartSpotBeenPicked)
			{
				// pick the farthest spot away
				Real farthestDistance = 0.0f;
				Int farthestIndex = -1;
				for (posIdx = 0; posIdx < numPlayers; ++posIdx)
				{
					if (!taken[posIdx])
					{
						if (farthestIndex < 0)
						{
							farthestIndex = posIdx; // take this one as best if none else
							for (Int n=0; n<numPlayers; ++n)
							{
								if (taken[n] && n != posIdx)
									farthestDistance += startSpotDistance[posIdx][n];
							}
						}
						else
						{
							Real dist = 0.0f;
							for (Int n=0; n<numPlayers; ++n)
							{
								if (taken[n] && n != posIdx)
									dist += startSpotDistance[posIdx][n];
							}
							if (dist > farthestDistance)
							{
								farthestDistance = dist;
								farthestIndex = posIdx;
							}
						}
					}
				}
				DEBUG_ASSERTCRASH(farthestIndex >= 0, ("Couldn't find a farthest spot!\n"));
				slot->setStartPos(farthestIndex);
				taken[farthestIndex] = TRUE;
			}
			else
			{
				// We're the first real spot.  Pick randomly.
				// This while loop shouldn't be neccessary, since we're first.  Why not, though?
				while (posIdx == -1)
				{
					posIdx = GameLogicRandomValue(0, numPlayers-1);
					if (game->isStartPositionTaken(posIdx))
						posIdx = -1;
				}
				DEBUG_LOG(("Setting start position %d to %d (random choice)\n", i, posIdx));
				slot->setStartPos(posIdx);
				taken[posIdx] = TRUE;
				hasStartSpotBeenPicked = TRUE;
			}
		}
	}
#else  //GS  The new way puts teammates next to each other.
	Int teamPosIdx[MAX_GAME_SLOTS];
	for (i=0; i<MAX_GAME_SLOTS; ++i)
		teamPosIdx[i] = -1;  //team has no starting position yet

	// now pick non-observer spots
	for (i=0; i<game->getSlotCount(); ++i)
	{
		GameSlot *slot = game->getSlot(i);

		if (!slot || !slot->isOccupied() || slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER)
			continue;  //slot not used

		Int posIdx = slot->getStartPos();
		if (posIdx >= 0  &&  posIdx < numPlayers)
			continue;  //position already assigned
		DEBUG_ASSERTCRASH(posIdx == -1, ("Non-random bad start position %d in slot %d\n", posIdx, i));

		//choose a starting position
		Int team = slot->getTeamNumber();
		if( !hasStartSpotBeenPicked )
		{	// We're the first real spot.  Pick randomly.
			while (posIdx == -1)
			{	// This while loop shouldn't be neccessary, since we're first.  Why not, though?
				posIdx = GameLogicRandomValue(0, numPlayers-1);
				if (game->isStartPositionTaken(posIdx))
					posIdx = -1;
			}
			DEBUG_LOG(("Setting start position %d to %d (random choice)\n", i, posIdx));
			hasStartSpotBeenPicked = TRUE;
			slot->setStartPos(posIdx);
			taken[posIdx] = TRUE;
			if( team > -1 )
				teamPosIdx[team] = posIdx;  //remember where this team is
		} else
		{	//pick teams far apart, team members close together
			if( team < 0  ||  teamPosIdx[ team ] == -1 )  //if team None or team not yet placed
			{	//pick position furthest from all other teams
				Real farthestDistance = 0.0f;
				Int farthestIndex = -1;
				for (posIdx = 0; posIdx < numPlayers; ++posIdx)
				{
					if (taken[posIdx])
						continue;  //skip occupied positions

					if (farthestIndex < 0)
					{	//take this one as best if none else
						farthestIndex = posIdx;
						for (Int n=0; n<numPlayers; ++n)
						{
							if (taken[n] && n != posIdx)
								farthestDistance += startSpotDistance[posIdx][n];
						}
					}
					else
					{	//find empty position furthest from all taken positions
						Real dist = 0.0f;
						for (Int n=0; n<numPlayers; ++n)
						{
							if (taken[n] && n != posIdx)
								dist += startSpotDistance[posIdx][n];
						}
						if (dist > farthestDistance)
						{
							farthestDistance = dist;
							farthestIndex = posIdx;
						}
					}
				} //for posInx

				DEBUG_ASSERTCRASH(farthestIndex >= 0, ("Couldn't find a farthest spot!\n"));
				slot->setStartPos(farthestIndex);
				taken[farthestIndex] = TRUE;
				if( team > -1 )
					teamPosIdx[team] = farthestIndex;  //remember where this team is
			} //pick farthest
			else  //team already has a starting position
			{	//pick position closest to team
				Real closestDist = FLT_MAX;
				Int  closestIdx = 0;
				for( Int n=0;  n < numPlayers;  ++n )
				{
					Real dist = startSpotDistance[ teamPosIdx[team] ][n];
					if( !taken[n]  &&  dist < closestDist )
					{	//found a better match
						closestDist = dist;
						closestIdx = n;
					}
				} //for n
				DEBUG_ASSERTCRASH( closestDist < FLT_MAX, ("Couldn't find a closest starting positon!\n"));
				slot->setStartPos(closestIdx);
				taken[closestIdx] = TRUE;
			}
		}
	} //for i
#endif 0

	// now go back & assign observer spots
	Int numPlayersInGame = 0;
	for (i=0; i<game->getSlotCount(); ++i)
	{
		const GameSlot *slot = game->getConstSlot(i);
		if (slot->isOccupied() && slot->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER)
			++numPlayersInGame;
	}
	for (i=0; i<game->getSlotCount(); ++i)
	{
		GameSlot *slot = game->getSlot(i);

		if (!slot || !slot->isOccupied())
			continue;

		if (slot->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER)
			continue;

		// clean up random start spots
		Int posIdx = -1;
		if (numPlayersInGame == 0)
			posIdx = 0;
		while (posIdx == -1)
		{
			posIdx = GameLogicRandomValue(0, numPlayers-1);
			if (!game->isStartPositionTaken(posIdx))
				posIdx = -1;
		}
		DEBUG_LOG(("Setting observer start position %d to %d\n", i, posIdx));
		slot->setStartPos(posIdx);
	}
}

// ------------------------------------------------------------------------------------------------
/* 2026-12-19 (G87, rules generation 3): on a map of WIDE_MAP_START_SPOTS (56) or more start spots the USA's
	generals need the room at the map's edge - their airfields and spread-out bases break down in the crowded middle
	(Hotstepper, 56 computer players).  The spots are ranked by how far they lie from the map's middle; the outermost
	share of them, as large as the USA's share of the random draw (4 of 12 generals: 21 of Hotstepper's 64 spots, its
	whole edge), are the USA's spots, the rest China's and the GLA's.  A seat that chose a USA general but a random
	spot is dealt an outer spot, one that chose China or the GLA an inner one, a seat random in both any spot; then a
	random seat on an outer spot draws one of the USA generals of its pool, on an inner spot one of the others.  Spots
	are dealt as populateRandomStartPosition deals them (the first at random, then the one farthest from all taken,
	team mates next to each other), each seat over its own spots while one of them is free, else over all.  Returns
	FALSE and changes nothing when the map has fewer spots, a spot is missing or the draw holds only one kind; the
	caller then deals the old way. */
enum { WIDE_MAP_START_SPOTS = 56 };

static Bool isUSAPlayerTemplate( Int idx )
{
	const PlayerTemplate *pt = (idx >= 0) ? ThePlayerTemplateStore->getNthPlayerTemplate( idx ) : NULL;
	return pt != NULL && pt->getBaseSide().compareNoCase( "USA" ) == 0;
}

/* 2026-12-21 (G117, rules generation 32; on Hotstepper v4 the starts 26, 30, 34, 18 and
	22 are always GLA; the other ring triangles China or GLA, the five fortresses any side).
	A map can name, per start spot, the base sides a seat dealt there may play: its ClassicPlusStartRules chunk, version 1:
	an Int count, then per spot an Int spot (1-based), an Int count and that many base side names ("USA", "China",
	"GLA").  Read at the deal from the map file itself (MapCache.ini does not carry it, so every exe keeps reading the
	same cache file); an engine before G117 skips the chunk as it skips every chunk it has no parser for. */
enum { START_SIDE_USA = 1, START_SIDE_CHINA = 2, START_SIDE_GLA = 4, START_SIDE_ALL = 7 };

static UnsignedInt startSideBit( const AsciiString& side )
{
	if (side.compareNoCase( "USA" ) == 0)
		return START_SIDE_USA;
	if (side.compareNoCase( "China" ) == 0)
		return START_SIDE_CHINA;
	if (side.compareNoCase( "GLA" ) == 0)
		return START_SIDE_GLA;
	return 0;
}

static UnsignedInt startSideBitOfTemplate( Int idx )
{
	const PlayerTemplate *pt = (idx >= 0) ? ThePlayerTemplateStore->getNthPlayerTemplate( idx ) : NULL;
	return pt != NULL ? startSideBit( pt->getBaseSide() ) : 0;
}

static Bool parseStartRulesChunk( DataChunkInput &file, DataChunkInfo *info, void *userData )
{
	UnsignedInt *rules = (UnsignedInt *)userData;
	if (info->version != 1)
		return TRUE;		// a later version: read as no rules
	const Int count = file.readInt();
	for (Int i = 0; i < count && i < 1024; ++i)
	{
		const Int spot = file.readInt();
		const Int n = file.readInt();
		UnsignedInt mask = 0;
		for (Int j = 0; j < n && j < 16; ++j)
			mask |= startSideBit( file.readAsciiString() );
		if (spot >= 1 && spot <= MAX_GAME_SLOTS)
			rules[spot - 1] = mask;
	}
	return TRUE;
}

/** The map's start rules into rules[] (0: no rule for that spot); TRUE when it has any. */
static Bool readStartRules( const MapMetaData *md, UnsignedInt *rules )
{
	for (Int k = 0; k < MAX_GAME_SLOTS; ++k)
		rules[k] = 0;
	try
	{
		CachedFileInputStream stream;
		if (stream.open( md->m_fileName ))
		{
			DataChunkInput file( &stream );
			file.registerParser( AsciiString("ClassicPlusStartRules"), AsciiString::TheEmptyString, parseStartRulesChunk );
			if (!file.parse( rules ))
				for (Int k = 0; k < MAX_GAME_SLOTS; ++k)
					rules[k] = 0;
		}
	}
	catch (...)
	{
		for (Int k = 0; k < MAX_GAME_SLOTS; ++k)
			rules[k] = 0;
	}
	for (Int k = 0; k < MAX_GAME_SLOTS; ++k)
		if (rules[k] != 0)
			return TRUE;
	return FALSE;
}

/** Whether spot k suits a seat.  Without the map's rules (before G117, or a map with none) the G87 test: want -1 any
	spot, 1 an outer one, 0 an inner one.  With them, by level: 2 the seat's own spots (a ruled spot allowing one of the
	seat's sides, an unruled one of its kind - outer for the USA, inner for China and the GLA), 1 any spot but a ruled
	one that allows none of its sides, 0 any spot. */
static Bool startSpotFits( Int k, Int want, UnsignedInt sides, Int level, const Bool *outer, const UnsignedInt *rules, Bool useRules )
{
	if (!useRules)
		return want < 0 || (want == 1) == (outer[k] != FALSE);
	if (level >= 2)
	{
		const UnsignedInt allow = (rules[k] != 0) ? rules[k] : (outer[k] ? (UnsignedInt)START_SIDE_USA : (UnsignedInt)(START_SIDE_CHINA | START_SIDE_GLA));
		return (allow & sides) != 0;
	}
	if (level == 1)
		return rules[k] == 0 || (rules[k] & sides) != 0;
	return TRUE;
}

static Bool populateWideMapStarts( GameInfo *game )
{
	if (!game)
		return FALSE;
	const MapMetaData *md = TheMapCache->findMap( game->getMap() );
	if (md == NULL || md->m_numPlayers < WIDE_MAP_START_SPOTS)
		return FALSE;
	const Int numSpots = min( spotsDealt( md, game ), (Int)MAX_GAME_SLOTS );
	Coord3D spot[MAX_GAME_SLOTS];
	for (Int k = 0; k < numSpots; ++k)
	{
		AsciiString w;
		w.format( "Player_%d_Start", k + 1 );
		WaypointMap::const_iterator it = md->m_waypoints.find( w );
		if (it == md->m_waypoints.end())
			return FALSE;
		spot[k] = it->second;
	}
	std::vector<Int> all;
	GetRandomDraw( PLAYERTEMPLATE_RANDOM, game->oldFactionsOnly(), all );
	Int numUSA = 0;
	for (size_t j = 0; j < all.size(); ++j)
		if (isUSAPlayerTemplate( all[j] ))
			++numUSA;
	if (numUSA == 0 || numUSA == (Int)all.size())
		return FALSE;
	const Int numOuter = (Int)floor( (Real)numSpots * (Real)numUSA / (Real)all.size() + 0.5f );

	// the spots ranked by distance from the map's middle, farthest first (equal distances by number)
	const Real cx = 0.5f * (md->m_extent.lo.x + md->m_extent.hi.x);
	const Real cy = 0.5f * (md->m_extent.lo.y + md->m_extent.hi.y);
	Real away[MAX_GAME_SLOTS];
	Int rank[MAX_GAME_SLOTS];
	for (Int k = 0; k < numSpots; ++k)
	{
		away[k] = sqrt( sqr( spot[k].x - cx ) + sqr( spot[k].y - cy ) );
		rank[k] = k;
	}
	for (Int a = 1; a < numSpots; ++a)
	{
		Int v = rank[a];
		Int b = a - 1;
		while (b >= 0 && away[rank[b]] < away[v])
		{
			rank[b + 1] = rank[b];
			--b;
		}
		rank[b + 1] = v;
	}
	Bool outer[MAX_GAME_SLOTS];
	for (Int k = 0; k < MAX_GAME_SLOTS; ++k)
		outer[k] = FALSE;
	for (Int a = 0; a < numOuter; ++a)
		outer[rank[a]] = TRUE;
	UnsignedInt rules[MAX_GAME_SLOTS];
	const Bool useRules = game->getRulesGeneration() >= RULES_GENERATION_G117 && readStartRules( md, rules );
	if (!useRules)
		for (Int k = 0; k < MAX_GAME_SLOTS; ++k)
			rules[k] = 0;
	else
		for (Int k = 0; k < numSpots; ++k)
			if (rules[k] != 0)
				DEBUG_LOG(("WIDE MAP RULE spot %d: %s%s%s\n", k + 1, (rules[k] & START_SIDE_USA) ? "USA " : "",
					(rules[k] & START_SIDE_CHINA) ? "China " : "", (rules[k] & START_SIDE_GLA) ? "GLA" : ""));
	static Real dist[MAX_GAME_SLOTS][MAX_GAME_SLOTS];
	for (Int a = 0; a < numSpots; ++a)
		for (Int b = 0; b < numSpots; ++b)
			dist[a][b] = (a == b) ? 0.0f : sqrt( sqr( spot[a].x - spot[b].x ) + sqr( spot[a].y - spot[b].y ) );

	// 1) the spots
	Bool taken[MAX_GAME_SLOTS];
	for (Int k = 0; k < MAX_GAME_SLOTS; ++k)
		taken[k] = (k < numSpots) ? FALSE : TRUE;
	Bool picked = FALSE;
	Int i;
	for (i = 0; i < game->getSlotCount(); ++i)
	{
		GameSlot *slot = game->getSlot(i);
		if (!slot || !slot->isOccupied() || slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER)
			continue;
		Int p = slot->getStartPos();
		if (p >= 0 && p < numSpots)
		{
			taken[p] = TRUE;
			picked = TRUE;
		}
	}
	Int teamPos[MAX_GAME_SLOTS];
	for (Int k = 0; k < MAX_GAME_SLOTS; ++k)
		teamPos[k] = -1;
	Int dealtOuter = 0, dealtInner = 0, outOfZone = 0;
	for (i = 0; i < game->getSlotCount(); ++i)
	{
		GameSlot *slot = game->getSlot(i);
		if (!slot || !slot->isOccupied() || slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER)
			continue;
		Int p = slot->getStartPos();
		if (p >= 0 && p < numSpots)
			continue;
		// the seat's own spots: 1 the outer ones, 0 the inner ones, -1 any
		Int want = -1;
		UnsignedInt sides = 0;			// (G117) the base sides the seat may end up playing
		const Int tmpl = slot->getPlayerTemplate();
		if (!IsRandomPlayerTemplate( tmpl ))
		{
			want = isUSAPlayerTemplate( tmpl ) ? 1 : 0;
			sides = startSideBitOfTemplate( tmpl );
		}
		else
		{
			std::vector<Int> pool;
			GetRandomDraw( tmpl, game->oldFactionsOnly(), pool );
			Int u = 0;
			for (size_t j = 0; j < pool.size(); ++j)
			{
				if (isUSAPlayerTemplate( pool[j] ))
					++u;
				sides |= startSideBitOfTemplate( pool[j] );
			}
			if (!pool.empty() && u == (Int)pool.size())
				want = 1;
			else if (u == 0)
				want = 0;
		}
		if (sides == 0)
			sides = START_SIDE_ALL;
		Int level = 2;
		if (useRules)
		{
			for (level = 2; level > 0; --level)
			{
				Bool any = FALSE;
				for (Int k = 0; k < numSpots && !any; ++k)
					any = !taken[k] && startSpotFits( k, want, sides, level, outer, rules, TRUE );
				if (any)
					break;
			}
			if (level < 2)
				++outOfZone;
		}
		else
		{
			Bool ownFree = FALSE;
			for (Int k = 0; k < numSpots && !ownFree; ++k)
				ownFree = !taken[k] && (want < 0 || (want == 1) == (outer[k] != FALSE));
			if (!ownFree && want >= 0)
			{
				want = -1;
				++outOfZone;
			}
		}
		const Int team = slot->getTeamNumber();
		Int choice = -1;
		if (!picked)
		{
			Int n = 0;
			for (Int k = 0; k < numSpots; ++k)
				if (!taken[k] && startSpotFits( k, want, sides, level, outer, rules, useRules ))
					++n;
			if (n == 0)
				continue;		// no spot left: the old dealing after this one gives it what is there
			Int r = GameLogicRandomValue( 0, n - 1 );
			for (Int k = 0; k < numSpots; ++k)
			{
				if (taken[k] || !startSpotFits( k, want, sides, level, outer, rules, useRules ))
					continue;
				if (r == 0)
				{
					choice = k;
					break;
				}
				--r;
			}
			picked = TRUE;
		}
		else if (team < 0 || teamPos[team] == -1)
		{
			Real best = -1.0f;
			for (Int k = 0; k < numSpots; ++k)
			{
				if (taken[k] || !startSpotFits( k, want, sides, level, outer, rules, useRules ))
					continue;
				Real d = 0.0f;
				for (Int n = 0; n < numSpots; ++n)
					if (taken[n] && n != k)
						d += dist[k][n];
				if (d > best)
				{
					best = d;
					choice = k;
				}
			}
		}
		else
		{
			Real best = FLT_MAX;
			for (Int k = 0; k < numSpots; ++k)
			{
				if (taken[k] || !startSpotFits( k, want, sides, level, outer, rules, useRules ))
					continue;
				if (dist[teamPos[team]][k] < best)
				{
					best = dist[teamPos[team]][k];
					choice = k;
				}
			}
		}
		if (choice < 0)
			continue;		// no spot left: the old dealing after this one gives it what is there
		slot->setStartPos( choice );
		taken[choice] = TRUE;
		if (team > -1 && teamPos[team] == -1)
			teamPos[team] = choice;
		if (outer[choice])
			++dealtOuter;
		else
			++dealtInner;
	}

	// 2) the sides: a random seat on an outer spot draws a USA general from its pool, elsewhere one of the others
	Int sidesUSA = 0, sidesOther = 0;
	for (i = 0; i < game->getSlotCount(); ++i)
	{
		GameSlot *slot = game->getSlot(i);
		if (!slot || !slot->isOccupied())
			continue;
		const Int tmpl = slot->getPlayerTemplate();
		if (!IsRandomPlayerTemplate( tmpl ))
			continue;
		std::vector<Int> pool;
		GetRandomDraw( tmpl, game->oldFactionsOnly(), pool );
		if (pool.empty())
			continue;		// left to populateRandomSideAndColor
		const Int p = slot->getStartPos();
		const Bool wantUSA = (p >= 0 && p < numSpots) ? outer[p] : FALSE;
		const UnsignedInt rule = (useRules && p >= 0 && p < numSpots) ? rules[p] : 0;
		std::vector<Int> sub;
		for (size_t j = 0; j < pool.size(); ++j)
			if (rule != 0 ? (startSideBitOfTemplate( pool[j] ) & rule) != 0 : isUSAPlayerTemplate( pool[j] ) == wantUSA)
				sub.push_back( pool[j] );
		if (sub.empty())
			sub = pool;
		const Int pick = sub[ GameLogicRandomValue( 0, 1000 ) % sub.size() ];
		slot->setPlayerTemplate( pick );
		if (isUSAPlayerTemplate( pick ))
			++sidesUSA;
		else
			++sidesOther;
		const PlayerTemplate *pt = ThePlayerTemplateStore->getNthPlayerTemplate( pick );
		DEBUG_LOG(("WIDE MAP DEAL seat %d: spot %d (%s, %.0f from the middle), %s\n", i, p + 1,
			rule != 0 ? "the map's rule" : (wantUSA ? "outer, the USA's" : "inner"),
			(p >= 0 && p < numSpots) ? away[p] : -1.0f, pt ? pt->getName().str() : "?"));
	}
	if (useRules)
		for (i = 0; i < game->getSlotCount(); ++i)
		{
			GameSlot *slot = game->getSlot(i);
			if (!slot || !slot->isOccupied() || slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER)
				continue;
			const Int p = slot->getStartPos();
			if (p >= 0 && p < numSpots && rules[p] != 0 && (startSideBitOfTemplate( slot->getPlayerTemplate() ) & rules[p]) == 0)
				DEBUG_LOG(("WIDE MAP RULE BROKEN: seat %d plays a side spot %d's rule does not allow (its own choice, or no spot was left)\n", i, p + 1));
		}
	DEBUG_LOG(("WIDE MAP DEAL: %d spots, the %d farthest from the middle the USA's (%d of %d generals in the draw are the USA's); "
		"seats dealt %d outer and %d inner spots (%d outside their own kind, it was full); random sides %d USA, %d China or GLA\n",
		numSpots, numOuter, numUSA, (Int)all.size(), dealtOuter, dealtInner, outOfZone, sidesUSA, sidesOther));
	return TRUE;
}

// ------------------------------------------------------------------------------------------------
/** Update the load screen progress */
// ------------------------------------------------------------------------------------------------
void GameLogic::updateLoadProgress( Int progress )
{

	// (G227) how long this stage of the loading took: from the last call to this one, the screen's own picture apart
	static UnsignedInt s_stageSince = 0;
	static Int s_stageFrom = 0;
	if( progress > s_stageFrom && s_stageSince != 0 )
	{
		char stage[ 48 ];
		snprintf( stage, ARRAY_SIZE( stage ), "%d%% to %d%%", s_stageFrom, progress );
		LogStageClock( "LOADING", stage, s_stageSince );
	}

	/* (G534) A picture every 30 ms at most, but for the first, the one after the map is there (it brings the ground onto the card) and those from
		 the end on.  Each of a hundred seats and each of a hundred first bases drew the whole screen again: two hundred pictures nobody saw. */
	const UnsignedInt pictureSince = Clock_Milliseconds();
	static UnsignedInt s_pictureDone = 0;
	if( m_loadScreen && ( progress <= LOAD_PROGRESS_POST_LOAD_MAP || progress >= LOAD_PROGRESS_END || pictureSince - s_pictureDone >= 30 ) )
	{
		m_loadScreen->update( progress );
		s_pictureDone = Clock_Milliseconds();
	}
	LogStageClock( "LOADING", "the loading screen's own picture", pictureSince );
	s_stageSince = Clock_Milliseconds();
	s_stageFrom = progress;

	// (G225) an unattended test only, "59:P" in ZH_REPLAY_AUTOTEST: the loading screen's picture once P percent are loaded
	static Bool s_photographed = FALSE;
	std::vector< UnsignedInt > percent;
	if( !s_photographed && m_loadScreen && GameLogic_autoTestCode( 59, &percent ) && !percent.empty() && progress >= (Int)percent[ 0 ] )
	{
		s_photographed = TRUE;
		TheDisplay->takeScreenShot();
	}

}  // end updateLoadProgress

// ------------------------------------------------------------------------------------------------
/** Delete the load screen */
// ------------------------------------------------------------------------------------------------
void GameLogic::deleteLoadScreen( void )
{

	if( m_loadScreen )
	{

		delete m_loadScreen;
		m_loadScreen = NULL;

	}  // end if
	m_loadScreenHeld = LOAD_SCREEN_NOT_HELD;		// (G86) a held one goes with it, whoever deletes it

}  // end deleteLoadScreen

// ------------------------------------------------------------------------------------------------
/** (G86) The load screen startNewGame held up: called by GameClient::update after each pass's picture.  It
	* goes once the match has run its first frames and the passes come quick - three in a row under 50 ms
	* after at least four, and twelve logic frames (the first tick of every computer player's opening plans,
	* the first picture at the supersampled size, the first rewind save) - or after 8 seconds whatever they
	* are.  It fades out as it always did, the window manager running the fade on the passes that follow,
	* and the control bar slides in as it goes. */
// ------------------------------------------------------------------------------------------------
void GameLogic::updateHeldLoadScreen( void )
{
	if( m_loadScreenHeld == LOAD_SCREEN_NOT_HELD )
		return;
	enum { HELD_FRAMES = 12, HELD_PASSES = 4, HELD_SMOOTH_PASSES = 3, HELD_LONGEST_MS = 8000, FADE_LONGEST_MS = 3000 };
	const double HELD_SMOOTH_MS = 50.0;
	const Int64 now = Clock_Ticks();
	const double perMs = (double)Clock_Ticks_Per_Second() / 1000.0;
	if( perMs <= 0.0 || m_loadScreen == NULL || !isInGame() )
	{
		m_loadScreenHeld = LOAD_SCREEN_NOT_HELD;
		return;
	}
	const double heldMs = (double)( now - m_heldSince ) / perMs;
	if( m_loadScreenHeld == LOAD_SCREEN_HELD )
	{
		const double passMs = (double)( now - m_heldLastPass ) / perMs;
		m_heldLastPass = now;
		++m_heldPasses;
		m_heldSmoothPasses = passMs < HELD_SMOOTH_MS ? m_heldSmoothPasses + 1 : 0;
		DEBUG_LOG(( "MATCH START pass %d: frame %u, %.1f ms since the pass before, the load screen held %.0f ms\n",
			m_heldPasses, getFrame(), passMs, heldMs ));
		const Bool smooth = getFrame() >= HELD_FRAMES && m_heldPasses >= HELD_PASSES && m_heldSmoothPasses >= HELD_SMOOTH_PASSES;
		if( !smooth && heldMs < HELD_LONGEST_MS )
		{
			m_loadScreen->bringToFront();		// a window made under it since is not drawn over it
			return;
		}
		DEBUG_LOG(( "MATCH START: the load screen fades out at frame %u after %d passes, held %.0f ms (%.0f ms since the map began loading)%s\n",
			getFrame(), m_heldPasses, heldMs, (double)( now - m_matchLoadStart ) / perMs, smooth ? "" : ", the longest it is held" ));
		m_loadScreenHeld = LOAD_SCREEN_FADING;
		m_heldSince = now;
		TheTransitionHandler->setGroup( "FadeWholeScreen" );
		return;
	}
	// fading: the window manager steps the fade a pass at a time; the screen goes when it is done
	if( !TheTransitionHandler->isFinished() && heldMs < FADE_LONGEST_MS )
		return;
	TheMouse->setVisibility( TRUE );
	deleteLoadScreen();
	if( m_gameMode != GAME_SHELL )
		ShowControlBar( m_loadingWithoutScreen );
	DEBUG_LOG(( "MATCH START: the load screen gone at frame %u, the fade %.0f ms, %.0f ms since the map began loading\n",
		getFrame(), heldMs, (double)( now - m_matchLoadStart ) / perMs ));
}  // end updateHeldLoadScreen

// ------------------------------------------------------------------------------------------------
/** startNewGame threw ERROR_CORRUPT_FILE_FORMAT part-way through the map.  Take down what the start
	* had put up, as a failed save load does, and say why on the menu it was started from. */
// ------------------------------------------------------------------------------------------------
void GameLogic::refuseCorruptMap( void )
{
	DEBUG_LOG(("GameLogic::refuseCorruptMap - '%s' does not load, back to the menus\n", TheGlobalData->m_mapName.str()));

	UnicodeString mapName;
	mapName.translate( TheGlobalData->m_mapName );

	deleteLoadScreen();
	TheWritableGlobalData->m_loadScreenRender = FALSE;
	setLoadingMap( FALSE );
	TheMouse->setVisibility( TRUE );

	if( TheRecorder->getMode() == RECORDERMODETYPE_RECORD )
		TheRecorder->stopRecording();

	clearGameData( FALSE );
	TheShell->showShell( TRUE );

	UnicodeString msg;
	msg.format( TheGameText->fetch( "GUI:MapCorrupt" ), mapName.str() );
	MessageBoxOk( TheGameText->fetch( "GUI:Error" ), msg, NULL );

}  // end refuseCorruptMap

// ------------------------------------------------------------------------------------------------
/* 2026-12-11 (G31): a map's intro film.  It plays right after the
	 loading screen, before anything of the match is seen.  A single player
	 match on a map that has a film - a Video named MMIntro_<the map's file
	 name> (VideoReforged.ini; the first is Granger's Mirror Madness Level 3, 144 pictures a second as a
	 picture movie in its .bik's place, bink_ffmpeg.cpp) - opens with it, full screen, as the loading screen
	 goes.  The match waits for it: no logic frame runs, its first included, until the film is over or
	 Escape ends it.  GameEngine::planLogicPass holds the tick as a pause does and drops the debt, so the
	 match then starts at frame 0 at its normal pace.  Client only: every frame the logic runs, and what
	 it does in it, is the same with the film or without it; only the moment frame 0 starts moves.  Not in
	 a replay, a loaded save (a Rewind and Take Command included), a network game or the shell. */
// ------------------------------------------------------------------------------------------------
static AsciiString theIntroFilm;							///< the film the match waits for; empty when none
static Bool theIntroFilmInputWas = TRUE;
static Bool theIntroFilmMouseWas = TRUE;
static UnsignedInt theIntroFilmStartMs = 0;
static UnsignedInt theIntroFilmPasses = 0;		///< pictures the game drew while it ran
enum { INTRO_FILM_LONGEST_MS = 90000 };			///< a film that never ends must not keep the match from starting

/// (G31) "62:5", the unattended check: pictures through the film and after it, then the game quits.
/// (G32) "62:6": the film stopped at once, and the four computer bases watched building (aiWatchAfter)
static Int theIntroFilmTest = 0;		///< 0 none, 5 the film's pictures, 6 the AI watch
static Int theIntroFilmTestPictures = 0;
static UnsignedInt theIntroFilmTestEndMs = 0;
static Bool theAiWatchStarted = FALSE;
static UnsignedInt theAiWatchStartFrame = 0;
static UnsignedInt theAiWatchNextLog = 0;

void GameLogic_introFilmTest( Int mode )
{
	theIntroFilmTest = mode;
	theIntroFilmTestPictures = 0;
	theIntroFilmTestEndMs = 0;
	theAiWatchStarted = FALSE;
	theAiWatchStartFrame = 0;
	theAiWatchNextLog = 0;
}

/// TRUE while a match's intro film holds its start (read by GameLogic::update, which runs no frame then)
Bool GameLogic_introFilmIsOn( void )
{
	return theIntroFilm.isNotEmpty();
}

static void startIntroFilm( void )
{
	theIntroFilm.clear();
	if( TheGameLogic == NULL || TheDisplay == NULL || TheVideoPlayer == NULL || TheNetwork != NULL
			|| !TheGameLogic->isInSinglePlayerGame() || TheGameLogic->isInReplayGame()
			|| TheGameLogic->getFrame() != 0 )
		return;

	// the map's own file name: Maps\GC_AirGeneral_MirrorMadness3\GC_AirGeneral_MirrorMadness3.map
	const char *path = TheGlobalData->m_mapName.str();
	const char *leafStart = path;
	for( const char *c = path; *c; ++c )
		if( *c == '\\' || *c == '/' )
			leafStart = c + 1;
	char leaf[ _MAX_PATH ];
	strlcpy( leaf, leafStart, sizeof( leaf ) );
	char *dot = strrchr( leaf, '.' );
	if( dot != NULL )
		*dot = 0;

	AsciiString film;
	film.format( "MMIntro_%s", leaf );
	if( TheVideoPlayer->getVideo( film ) == NULL )
		return;		// this map has no film

	TheDisplay->playMovie( film );
	if( !TheDisplay->isMoviePlaying() )
	{
		DEBUG_LOG(( "INTRO FILM: %s did not open (its pictures are not installed); the match starts\n", film.str() ));
		return;
	}
	theIntroFilm = film;
	theIntroFilmStartMs = Clock_Milliseconds();
	theIntroFilmPasses = 0;
	// nothing of the match under the film: no orders, no cursor, no sound but the film's own (its sound is
	// a voice of the movie player's own, which the game's pause does not touch)
	theIntroFilmInputWas = TheInGameUI->getInputEnabled();
	theIntroFilmMouseWas = TheMouse->getVisibility();
	TheInGameUI->setInputEnabled( FALSE );
	TheMouse->setVisibility( FALSE );
	TheAudio->pauseAudio( AudioAffect_All );
	DEBUG_LOG(( "INTRO FILM: %s for %s, before the match's first frame\n", film.str(), TheGlobalData->m_mapName.str() ));
}

/// (G32) the AI watch's log lines: what each computer base has going up and what its dozers are doing
static void aiWatchObject( Object *obj, void *userData )
{
	if( obj == NULL || obj->isEffectivelyDead() )
		return;
	AIUpdateInterface *ai = obj->getAI();
	DozerAIInterface *dozer = ai != NULL ? ai->getDozerAIInterface() : NULL;
	if( dozer != NULL )
	{
		const ObjectID buildID = dozer->getTaskTarget( DOZER_TASK_BUILD );
		const Object *site = buildID != INVALID_ID ? TheGameLogic->findObjectByID( buildID ) : NULL;
		const Coord3D *dock = dozer->getDockPoint( DOZER_TASK_BUILD, DOZER_DOCK_POINT_START );
		DEBUG_LOG(( "AI WATCH   dozer %u at (%.0f,%.0f): task %d, build %s on %u %s %.1f%%, sub %d, state %d, %s, build spot (%.0f,%.0f)\n",
			obj->getID(), obj->getPosition()->x, obj->getPosition()->y, (Int)dozer->getCurrentTask(),
			dozer->isTaskPending( DOZER_TASK_BUILD ) ? "pending" : "none", buildID,
			site != NULL ? site->getTemplate()->getName().str() : "-", site != NULL ? site->getConstructionPercent() : -1.0f,
			(Int)dozer->getBuildSubTask(), (Int)ai->getCurrentStateID(), ai->isMoving() ? "moving" : "still",
			dock != NULL ? dock->x : -1.0f, dock != NULL ? dock->y : -1.0f ));
		return;
	}
	if( obj->isKindOf( KINDOF_STRUCTURE ) && obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
		DEBUG_LOG(( "AI WATCH   site %u %s at (%.0f,%.0f): %.1f%%, builder %u\n", obj->getID(),
			obj->getTemplate()->getName().str(), obj->getPosition()->x, obj->getPosition()->y,
			obj->getConstructionPercent(), obj->getBuilderID() ));
}

static void aiWatchLog( void )
{
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		Player *player = ThePlayerList->getNthPlayer( i );
		if( player == NULL || player->getPlayerType() != PLAYER_COMPUTER || player->getBuildList() == NULL )
			continue;
		DEBUG_LOG(( "AI WATCH frame %u player %d %s: $%u\n", TheGameLogic->getFrame(), i,
			TheNameKeyGenerator->keyToName( player->getPlayerNameKey() ).str(), player->getMoney()->countMoney() ));
		Int entry = 0;
		for( BuildListInfo *info = player->getBuildList(); info != NULL; info = info->getNext(), ++entry )
		{
			if( strstr( info->getTemplateName().str(), "Airfield" ) == NULL )
				continue;
			const Object *built = info->getObjectID() != INVALID_ID ? TheGameLogic->findObjectByID( info->getObjectID() ) : NULL;
			DEBUG_LOG(( "AI WATCH   entry %d %s at (%.0f,%.0f): initially %d, object %u %s, rebuilds %d\n", entry,
				info->getTemplateName().str(), info->getLocation()->x, info->getLocation()->y, (Int)info->isInitiallyBuilt(),
				info->getObjectID(), built == NULL ? "none" : ( built->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) ? "going up" : "standing" ),
				info->getNumRebuilds() ));
		}
		player->iterateObjects( aiWatchObject, NULL );
	}
}

/// (G32) a picture of every computer base's airfield sites (the build list's airfields that are not there at the start)
/// (G33d) zoomedOut: from higher up, the base's Baikonur hangar and walls in the picture too
/// (G33e) looking north from a set height, the base off to the side - the right half's bases in the picture's right
/// third, the left half's in its left third, so a left base's picture is its right twin's turned over - and clear of
/// the "you are defeated" banner in the middle (the match started straight from the menu gives the human nothing)
static Bool aiWatchPicture( Int which, Bool zoomedOut )
{
	Int found = 0;
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
	{
		Player *player = ThePlayerList->getNthPlayer( i );
		if( player == NULL || player->getPlayerType() != PLAYER_COMPUTER || player->getBuildList() == NULL )
			continue;
		Coord3D middle;
		middle.zero();
		Int sites = 0;
		for( BuildListInfo *info = player->getBuildList(); info != NULL; info = info->getNext() )
			if( !info->isInitiallyBuilt() && strstr( info->getTemplateName().str(), "Airfield" ) != NULL )
			{
				middle.x += info->getLocation()->x;
				middle.y += info->getLocation()->y;
				++sites;
			}
		if( sites == 0 )
			continue;
		if( found++ != which )
			continue;
		middle.x /= sites;
		middle.y /= sites;
		middle.z = TheTerrainLogic->getGroundHeight( middle.x, middle.y );
		Region3D extent;
		TheTerrainLogic->getExtent( &extent );
		Coord3D look = middle;
		look.x += ( middle.x > ( extent.lo.x + extent.hi.x ) / 2.0f ) ? -1000.0f : 1000.0f;
		look.z = TheTerrainLogic->getGroundHeight( look.x, look.y );
		const Real height = zoomedOut ? 2400.0f : 1400.0f;
		TheTacticalView->setAngle( 0.0f );
		TheTacticalView->lookAt( &look );
		TheTacticalView->setZoomToHeight( height );
		TheDisplay->takeScreenShot();
		DEBUG_LOG(( "AI WATCH PICTURE frame %u: player %d %s's airfield sites round (%.0f,%.0f), looking at (%.0f,%.0f) from %.0f up\n",
			TheGameLogic->getFrame(), i, TheNameKeyGenerator->keyToName( player->getPlayerNameKey() ).str(), middle.x, middle.y,
			look.x, look.y, height ));
		return TRUE;
	}
	return FALSE;
}

/// (G32) "62:6", once the film is out of the way: the log every 2 seconds, pictures at 10 and 12 seconds, quit at 14
static Bool aiWatchAfter( void )
{
	if( theIntroFilmTest != 6 || theIntroFilmTestEndMs == 0 )
		return FALSE;
	const UnsignedInt frame = TheGameLogic->getFrame();
	if( !theAiWatchStarted )
	{
		theAiWatchStarted = TRUE;
		theAiWatchStartFrame = frame;
		DEBUG_LOG(( "AI WATCH TEST: the match runs from frame %u\n", frame ));
	}
	const UnsignedInt since = frame - theAiWatchStartFrame;
	// asked once a client pass: frames can come two at a time, so these go by "reached", not "equal"
	if( since >= theAiWatchNextLog )
	{
		theAiWatchNextLog = since - since % 60 + 60;
		aiWatchLog();
	}
	// four pictures in each round (one a base), half a second apart: 10 seconds in, then from high up at 12
	// (G33d) the match, started straight from the menu, ends at about 17 seconds (the human side has nothing there):
	// the airfield sites are placed in the first two seconds, so the pictures and the quit come before that
	static const UnsignedInt pictureAt[ 8 ] = { 300, 315, 330, 345, 360, 375, 390, 405 };
	if( theIntroFilmTestPictures < 8 && since >= pictureAt[ theIntroFilmTestPictures ] )
	{
		aiWatchPicture( theIntroFilmTestPictures % 4, theIntroFilmTestPictures >= 4 );
		++theIntroFilmTestPictures;
	}
	if( since >= 430 )
	{
		DEBUG_LOG(( "AI WATCH TEST: done; quitting (frame %u)\n", frame ));
		theIntroFilmTest = 0;
		if( TheRecorder != NULL && TheRecorder->getMode() == RECORDERMODETYPE_RECORD )
		{
			extern Bool TheRecorderTestKeepsReplay;
			TheRecorderTestKeepsReplay = TRUE;
			TheRecorder->stopRecording();
			TheRecorderTestKeepsReplay = FALSE;
		}
		TheGameEngine->setQuitting( TRUE );
	}
	return TRUE;
}

/// (G31) the unattended check, once the film is over: one picture of the match it opened, then quit
static void introFilmTestAfter( UnsignedInt now )
{
	if( aiWatchAfter() )
		return;
	if( theIntroFilmTest != 5 || theIntroFilmTestEndMs == 0 )
		return;
	if( theIntroFilmTestPictures < 4 && now >= theIntroFilmTestEndMs + 1500 )
	{
		DEBUG_LOG(( "INTRO FILM TEST: picture 4, the match 1.5 s after the film (frame %u)\n", TheGameLogic->getFrame() ));
		TheDisplay->takeScreenShot();
		theIntroFilmTestPictures = 4;
	}
	if( now >= theIntroFilmTestEndMs + 3500 )
	{
		DEBUG_LOG(( "INTRO FILM TEST: done; quitting (frame %u)\n", TheGameLogic->getFrame() ));
		theIntroFilmTest = 0;
		// the unattended test's match keeps its replay's own name, not the player's Last Replay (InGameUI.cpp)
		if( TheRecorder != NULL && TheRecorder->getMode() == RECORDERMODETYPE_RECORD )
		{
			extern Bool TheRecorderTestKeepsReplay;
			TheRecorderTestKeepsReplay = TRUE;
			TheRecorder->stopRecording();
			TheRecorderTestKeepsReplay = FALSE;
		}
		TheGameEngine->setQuitting( TRUE );
	}
}

/** TRUE while the match's intro film runs: GameEngine::planLogicPass then runs no logic frame.  The
	* client's thread asks it once a pass; the pass after the film is over (or Escape ended it, or it
	* ran past INTRO_FILM_LONGEST_MS) gives the match its input, cursor and sound back and lets it start. */
Bool GameLogic_introFilmHoldsLogic( void )
{
	const UnsignedInt now = Clock_Milliseconds();
	if( theIntroFilm.isEmpty() )
	{
		introFilmTestAfter( now );
		return FALSE;
	}
	const UnsignedInt ranMs = now - theIntroFilmStartMs;
	if( theIntroFilmTest == 6 && TheDisplay != NULL && TheDisplay->isMoviePlaying() )
		TheDisplay->stopMovie();		// (G32) the AI watch has no use for the film
	if( TheDisplay != NULL && TheDisplay->isMoviePlaying() && ranMs < INTRO_FILM_LONGEST_MS )
	{
		++theIntroFilmPasses;
		if( theIntroFilmTest == 5 )
		{
			static const UnsignedInt pictureAtMs[ 3 ] = { 1000, 4000, 7000 };
			if( theIntroFilmTestPictures < 3 && ranMs >= pictureAtMs[ theIntroFilmTestPictures ] )
			{
				DEBUG_LOG(( "INTRO FILM TEST: picture %d, %u ms into the film\n", theIntroFilmTestPictures + 1, ranMs ));
				TheDisplay->takeScreenShot();
				++theIntroFilmTestPictures;
			}
		}
		return TRUE;
	}
	if( TheDisplay != NULL && TheDisplay->isMoviePlaying() )
		TheDisplay->stopMovie();		// past INTRO_FILM_LONGEST_MS
	TheAudio->resumeAudio( AudioAffect_All );
	TheMouse->setVisibility( theIntroFilmMouseWas );
	TheInGameUI->setInputEnabled( theIntroFilmInputWas );
	DEBUG_LOG(( "INTRO FILM: %s over after %u ms, %u pictures drawn (%.1f a second); the match starts at frame %u\n",
		theIntroFilm.str(), ranMs, theIntroFilmPasses, ranMs > 0 ? theIntroFilmPasses * 1000.0 / ranMs : 0.0,
		TheGameLogic->getFrame() ));
	theIntroFilm.clear();
	if( theIntroFilmTest )
		theIntroFilmTestEndMs = now;
	return FALSE;
}

// ------------------------------------------------------------------------------------------------
/** Entry point for starting a new game, the engine is already in clean state at this
	* point and ready to load up with all the data */
// ------------------------------------------------------------------------------------------------
void GameLogic::startNewGame( Bool loadingSaveGame )
{
	m_matchLoadStart = Clock_Ticks();		// (G86) diagnostics: MATCH START lines

	// a vote is about one match; none carries into the next, or into a loaded one
	m_kickVoteTarget = -1;
	m_kickVoteEndFrame = 0;
	m_kickVoteYesMask = 0;

	// 2026-12-02: the logic's memories kept outside its objects start every match empty, as a replay's run
	// of the game finds them; a match played after another, or after the menu's background battle, began with
	// the last one's, which its saves carried and its replay did not.  A loaded game takes its own from the save.
	extern void AIUpdate_resetHumveeMemory( void );
	extern void Weapon_resetAircraftMemory( void );
	extern void GameLogicDispatch_resetStatics( void );
	extern void AIPlayer_resetIncomeStrengths( void );		// (G86f)
	AIPlayer_resetIncomeStrengths();
	AIUpdate_resetHumveeMemory();
	Weapon_resetAircraftMemory();
	GameLogicDispatch_resetStatics();

	#ifdef DUMP_PERF_STATS
	__int64 startTime64;
	__int64 endTime64,freq64;
	GetPrecisionTimerTicksPerSec(&freq64);
	GetPrecisionTimer(&startTime64);
	#endif

	setLoadingMap( TRUE );

	if( loadingSaveGame == FALSE )
	{

		// record pristine map name when we're loading from the map (not a save game)
		TheGameState->setPristineMapName( TheGlobalData->m_mapName );

		//
		// sanity, the pristine map should never start with "Save", otherwise that would be
		// a map from the save directory
		//
		if (TheGameState->isInSaveDirectory(TheGlobalData->m_mapName))
		{

			DEBUG_CRASH(( "FATAL SAVE/LOAD ERROR! - Setting a pristine map name that refers to a map in the save directory.  The pristine map should always refer to the ORIGINAL map in the Maps directory, if the pristine map string is corrupt then map.ini files will not load correctly.\n" ));

		}  // end if

		if( m_startNewGame == FALSE )
		{
			/// @todo: Here is where we would look at the game mode & play an intro movie or something.
			// Failing that, we just set the flag so the actual game can start from a uniform
			// entry point (startNewGame() called from update()).
			if( m_gameMode == GAME_SINGLE_PLAYER )
			{

				if(m_background)
				{
					m_background->destroyWindows();
					m_background->deleteInstance();
					m_background = NULL;
				}
				GameEngine_handedOverMatchLoads();		// (G525)
				m_loadScreen = getLoadScreen( loadingSaveGame );
				if(m_loadScreen)
				{
					TheWritableGlobalData->m_loadScreenRender = TRUE;	///< mark it so only a few select things are rendered during load
					m_loadScreen->init(NULL);
				}

			}

			m_startNewGame = TRUE;
			return;

		}  

	}  // end if

	m_rankLevelLimit = 1000;	// this is reset every game.
	// the score screen's graphs are the last match's: a match clears them, the shell map never does
	if( m_gameMode != GAME_SHELL )
		TheMatchHistory.reset();
	setDefaults( loadingSaveGame );
	TheWritableGlobalData->m_loadScreenRender = TRUE;	///< mark it so only a few select things are rendered during load	
	TheWritableGlobalData->m_TiVOFastMode = FALSE;	//always disable the TIVO fast-forward mode at the start of a new game.

	/* Every switch below puts something into the match that the other machines never hear about, and
		 none of them is in the INI checksum, so a player who types one joins a lobby like anyone else
		 and the match comes apart on the first order instead of being refused at the door. They set up
		 an unattended measurement, so a network game runs the host's options whatever the command line
		 said.  No switch changes how a unit decides: the movement A/B switches that used to sit in this
		 list were taken out of the game, and a new rule goes in on for everybody or not at all.
		 Anything new that reaches GameLogic from the command line belongs in this list on the day it
		 is written. */
	if (isInMultiplayerGame())
	{
		/* A -netgame match is the exception for -scenario: it has no lobby, every machine in it was
			 started from a script with the same command line, and a busy network game is the one load
			 the multiplayer catch-up could not otherwise be tested under.  Only one that actually
			 started, though: a -netgame that failed its own checks leaves this copy at the menus, and
			 a LAN lobby joined from there is an ordinary match.  The file itself is agreed on by
			 nobody, so this stays a test route; a replay of it needs the same -scenario again. */
		if (!TheGlobalData->m_netGameStarted)
			TheWritableGlobalData->m_scenarioFile.clear();		// -scenario
		TheWritableGlobalData->m_peaceTime = 0;						// -peacetime, and the host's options string is read below
		TheWritableGlobalData->m_unitLimit = FALSE;						// -unitlimit, the same
	}
	/* The playback of a network game is not a network game, but it replays one that ran the host's
		 options, so a switch given to the playback has to be dropped the same way. */
	else if (TheRecorder && TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK
					 && (TheRecorder->getGameMode() == GAME_LAN || TheRecorder->getGameMode() == GAME_INTERNET))
	{
		TheWritableGlobalData->m_peaceTime = 0;
		TheWritableGlobalData->m_unitLimit = FALSE;
	}

	m_showBehindBuildingMarkers = TRUE;
	m_drawIconUI = TRUE;
	m_showDynamicLOD = TRUE;
	m_scriptHulkMaxLifetimeOverride = -1;

	Campaign* currentCampaign = TheCampaignManager->getCurrentCampaign();
	// the playback of a recorded Challenge match is set up as the Challenge it was (Recorder.cpp)
	const Bool challengePlayback = m_gameMode == GAME_REPLAY && TheRecorder
		&& TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK && TheRecorder->getGameMode() == GAME_SINGLE_PLAYER;
	Bool isChallengeCampaign = (m_gameMode == GAME_SINGLE_PLAYER || challengePlayback) && currentCampaign && currentCampaign->m_isChallengeCampaign;

	// Fill in the game color and Factions before we do the Load Screen
	GameInfo *game = NULL;
	TheGameInfo = NULL;
	Int localSlot = 0;
	if (TheNetwork)
	{
		if (TheLAN)
		{
			DEBUG_LOG(("Starting network game\n"));
			TheGameInfo = game = TheLAN->GetMyGame();
		}
		else
		{
			DEBUG_LOG(("Starting gamespy game\n"));
			TheGameInfo = game = TheGameSpyGame;	/// @todo: MDC add back in after demo
		}
	}
	else
	{
		if (TheRecorder && TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK)
		{
			TheGameInfo = game = TheRecorder->getGameInfo();
		}
		else if(m_gameMode == GAME_SKIRMISH)
		{
		  TheGameInfo = game = TheSkirmishGameInfo;
		}
		else if(isChallengeCampaign)
		{
			TheGameInfo = game = TheChallengeGameInfo;
		}
	}

  // On a NEW game, we need to copy the superweapon restrictions from the game info to here
  // (because TheGameInfo is not always saved and doesn't carry over to replays). On a save
  // game, we save the superweapon restrictions in GameLogic::xfer()
  if ( !loadingSaveGame )
  {
    if ( TheGameInfo )
    {
      m_superweaponRestriction = TheGameInfo->getSuperweaponRestriction();
      m_peaceTimeEndFrame = TheGameInfo->getPeaceTime() * 60 * LOGICFRAMES_PER_SECOND;
      m_unitCap = TheGameInfo->getUnitLimit()
                  ? (UnsignedInt)UnitLimitPerPlayer( TheGameInfo->getNumNonObserverPlayers() ) : 0;
      m_incomeSharing = TheGameInfo->getIncomeSharing();
      m_techRespawnDelay = TheGameInfo->getTechRespawn() * 60 * LOGICFRAMES_PER_SECOND;
      m_supplyPileLimit = TheGameInfo->getSupplyPileLimit();
    }
    else
    {
      // ??? Apparently this is legit? Oh well, use defaults
      m_superweaponRestriction = 0;
      m_peaceTimeEndFrame = 0;
      m_unitCap = 0;
      m_incomeSharing = INCOME_SHARING_OFF;
      m_techRespawnDelay = 0;
      m_supplyPileLimit = 0;
    }

    /* Pro Rules hold in the modes people play each other in, when the lobby's check box is ticked,
       and never in a skirmish, which has no box.  A replay asks the mode it was recorded in, or a
       LAN game that refused an Aurora would play back as a skirmish that built it; the box itself
       travels in the replay's options string as PR. */
    const Int proRulesMode = (TheRecorder && TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK)
                             ? TheRecorder->getGameMode() : m_gameMode;
    m_proRules = (proRulesMode == GAME_LAN || proRulesMode == GAME_INTERNET)
                 && TheGameInfo && TheGameInfo->getProRules();
    /* -unitlimit is the lobby's check box for an -autoskirmish run, which has no lobby to tick it
       in.  A network game reads the host's options string instead, and the switch is cleared for
       one above. */
    if ( TheGlobalData->m_unitLimit && TheGameInfo )
      m_unitCap = (UnsignedInt)UnitLimitPerPlayer( TheGameInfo->getNumNonObserverPlayers() );

    /* -peacetime is the one way past the no-computer-players rule in GameInfo::getPeaceTime(), and
       it is deliberate: an unattended run is nothing but bots, so without this there would be no
       way to watch what the truce does to a match or to prove a change to it still replays. No
       player can reach it - a network game reads the host's options string, not this. */
    if ( TheGlobalData->m_peaceTime > 0 )
      m_peaceTimeEndFrame = TheGlobalData->m_peaceTime * 60 * LOGICFRAMES_PER_SECOND;
  }

	/* (Classic +, 2026-12-18) The engine the match runs on is its own choice, read from its
		 options on every start: a new match's lobby, a replay's header, a loaded skirmish's saved options
		 (SkirmishGameInfo, version 13).  A match with no options - a campaign mission, the shell map -
		 runs the classic engine. */
	m_parallelEngine = (TheGameInfo != NULL) ? TheGameInfo->getParallelEngine() : 0;
	DEBUG_LOG(("ENGINE: %s engine (%s)\n", m_parallelEngine ? "parallel" : "classic",
		loadingSaveGame ? "a loaded game" : "a new game"));
	/* (G85) and the rules generation the same way: a match with no options, or options from before G85, plays
		 generation 0, the rules it was recorded with */
	m_rulesGeneration = (TheGameInfo != NULL) ? TheGameInfo->getRulesGeneration() : 0;
	DEBUG_LOG(("RULES: generation %d\n", m_rulesGeneration));
	/* (G109) the test switch "47:F" (60 is the replay menu's own test): a replay plays the newest rules from its frame F on - a timing and behaviour run of
		 the newest rules from any moment of a recorded match (with its saves, from the dot at F); the replay goes its own
		 way from there */
	m_rulesForcedFrom = 0xFFFFFFFFu;
	m_rulesForcedGeneration = m_rulesGeneration;
	{
		std::vector< UnsignedInt > values;
		if( TheRecorder != NULL && TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK &&
				GameLogic_autoTestCode( 47, &values ) && !values.empty() && m_rulesGeneration < CURRENT_RULES_GENERATION )
		{
			m_rulesForcedFrom = values.back();
			m_rulesForcedGeneration = CURRENT_RULES_GENERATION;
			// (G129) "42:G" beside it: generation G from there on instead, so one exe can be timed against its own last rules
			std::vector< UnsignedInt > which;
			if( GameLogic_autoTestCode( 42, &which ) && !which.empty() && (Int)which.back() > m_rulesGeneration &&
					(Int)which.back() < CURRENT_RULES_GENERATION )
				m_rulesForcedGeneration = (Int)which.back();
			DEBUG_LOG(("RULES: generation %d from frame %u on (the test switch 47:F)\n", m_rulesForcedGeneration, m_rulesForcedFrom));
		}
	}
	chooseSchedule();		// (G128) the sleepy heap or the update schedule

	checkForDuplicateColors( game );

	Bool isSkirmishOrSkirmishReplay = FALSE;
	if (game)
	{
		// Random color, position and faction are drawn off the logical seed.  A restarted game puts
		// the pre-draw values back so the same draws happen again (see GameInfo::handleOriginalSetups).
		if (!loadingSaveGame)
			game->handleOriginalSetups();

		for (Int i=0; i<game->getSlotCount(); ++i)
		{
			GameSlot *slot = game->getSlot(i);
			if (slot->isAI())
			{
				isSkirmishOrSkirmishReplay = TRUE;
				continue;
			}
		}
	} else {
		if (m_gameMode == GAME_SINGLE_PLAYER)	{
			if (TheSkirmishGameInfo) {
				if (TheGameInfo == TheSkirmishGameInfo)
					TheGameInfo = NULL;	// or it is left pointing at freed memory
				delete TheSkirmishGameInfo;
				TheSkirmishGameInfo = NULL;
			}
		}
	}

	if (game != NULL && game->getRulesGeneration() >= RULES_GENERATION_G87 && populateWideMapStarts( game ))		// no game info: the shell map
	{
		populateRandomSideAndColor( game, FALSE );		// the colours
		populateRandomStartPosition( game );				// only the observers' spots are left
	}
	else
	{
		populateRandomSideAndColor( game );
		populateRandomStartPosition( game );
	}

	//****************************//
	// Start the LoadScreen Now!	//
	//****************************//

	// Get the m_loadScreen for this kind of game
	GameEngine_handedOverMatchLoads();		// (G525) the pictures go on with it
	if(!m_loadScreen)
	{
		m_loadScreen = getLoadScreen( loadingSaveGame );
		if(m_loadScreen)
		{
			TheMouse->setVisibility(FALSE);
			m_loadScreen->init(game);

			// 
			updateLoadProgress( LOAD_PROGRESS_START );
		}
	}
	if(m_background)
	{
		m_background->destroyWindows();
		m_background->deleteInstance();
		m_background = NULL;
	}
	setFPMode();
	if(TheCampaignManager)
		TheCampaignManager->SetVictorious(FALSE);
	m_startNewGame = FALSE;

	// update the loadscreen 
	if(m_loadScreen)
		updateLoadProgress(LOAD_PROGRESS_POST_PARTICLE_INI_LOAD);

	// reset the frame counter
	m_frame = 0;

	// before loading the map, load the map.ini file in the same directory.
	const UnsignedInt mapIniSince = Clock_Milliseconds();		// (G532)
	loadMapINI( TheGlobalData->m_mapName );
	LogStageClock( "LOADING", "the map's rules file", mapIniSince );

	// load a map
	TheTerrainLogic->loadMap( TheGlobalData->m_mapName, false );
	// anytime the world's size changes, must reset the partition mgr
	//ThePartitionManager->init();

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_LOAD_MAP);

	#ifdef DUMP_PERF_STATS
	GetPrecisionTimer(&endTime64);
	char Buf[256];
	sprintf(Buf,"After terrainlogic->loadmap=%f\n",((double)(endTime64-startTime64)/(double)(freq64)*1000.0));
		//DEBUG_LOG(("Placed a starting building for %s at waypoint %s\n", playerName.str(), waypointName.str()));
	DEBUG_LOG(("%s", Buf));
	#endif

	Int progressCount = LOAD_PROGRESS_SIDE_POPULATION;
	if (game)
	{
		 
		if (TheGameEngine->isMultiplayerSession() || isSkirmishOrSkirmishReplay)
		{
			// Saves off any player, and resets the sides to 0 players so we can add the skirmish players.
			TheSidesList->prepareForMP_or_Skirmish();

			/* 2026-12-03: a map of up to 16 sides keeps EA's cap of 16 (SidesList.h, m_sideCap), which a match
				 of more than eight seats passes: the map's civilians kept above, a side a seat and the observer side
				 added below.  Such a match - new, never one an older game recorded - gets room for them all; every
				 match of eight seats or fewer, and every replay of one, keeps the cap it always had. */
			Int seatsTaken = 0;
			for (Int s = 0; s < game->getSlotCount(); ++s)
			{
				const GameSlot *seat = game->getConstSlot(s);
				if (seat && seat->isOccupied())
					++seatsTaken;
			}
			if (seatsTaken > MAX_SLOTS && TheSidesList->getSideCap() < MAX_PLAYER_COUNT)
			{
				DEBUG_LOG(("%d seats taken: the side cap goes from %d to %d\n", seatsTaken, TheSidesList->getSideCap(), MAX_PLAYER_COUNT));
				TheSidesList->setSideCap( MAX_PLAYER_COUNT );
			}
		}

		//DEBUG_LOG(("Starting LAN game with %d players\n", game->getNumPlayers()));
		Dict d;
		for (int i=0; i<game->getSlotCount(); ++i)
		{
			// Add a Side to TheSidesList
			GameSlot *slot = game->getSlot(i);

			// the load's progress is the network's, eight seats (2026-12-03: a skirmish has more)
			if ((!slot || !slot->isHuman()) && i < MAX_SLOTS)
			{
				m_progressComplete[i] = TRUE;
				lastHeardFrom(i);
			}

			if (!slot || !slot->isOccupied())
				continue;

			d.clear();
			AsciiString playerName;
			playerName.format("player%d", i);
			d.setAsciiString(TheKey_playerName, playerName);
			// A takeover seat is an AI slot everywhere in the lobby, but the player it makes is human:
			// no AIPlayer is attached, so its base just sits there until you take it over in game.
			d.setBool(TheKey_playerIsHuman, slot->isHuman() || slot->isTakeover());
			d.setUnicodeString(TheKey_playerDisplayName, slot->getName());
			const PlayerTemplate* pt;
			if (slot->getPlayerTemplate() >= 0)
				pt = ThePlayerTemplateStore->getNthPlayerTemplate(slot->getPlayerTemplate());
			else
				pt = ThePlayerTemplateStore->findPlayerTemplate( TheNameKeyGenerator->nameToKey("FactionObserver") );
			if (pt)
			{
				d.setAsciiString(TheKey_playerFaction, KEYNAME(pt->getNameKey()));
			}
			
			if (game->isPlayerPreorder(i))
			{
				d.setBool(TheKey_playerIsPreorder, TRUE);
			}
					
			AsciiString enemiesString, alliesString;
			Int team = slot->getTeamNumber();
			const Bool pairsInLog = game->getNumPlayers() <= MAX_SLOTS;		// (G534) of a hundred players they were 19,800 lines, and the one below says it all
			DEBUG_LOG(("Looking for allies of player %d, team %d\n", i, team));
			for(int j=0; j < game->getSlotCount(); ++j)
			{
				GameSlot *teamSlot = game->getSlot(j);
				// for check to see if we're trying to add ourselves
				if(i == j || !teamSlot->isOccupied())
					continue;
				
				if (pairsInLog)
					DEBUG_LOG(("Player %d is team %d\n", j, teamSlot->getTeamNumber()));

				AsciiString teamPlayerName;
				teamPlayerName.format("player%d", j);
				// if our team is None, or our team is not equal to their team, 
				// then their our enemy
				Bool isEnemy = FALSE;
				if(team == -1 || teamSlot->getTeamNumber() != team ) isEnemy = TRUE;
				if (pairsInLog)
					DEBUG_LOG(("Player %d is %s\n", j, (isEnemy)?"enemy":"ally"));

				if (isEnemy)
				{
					if(!enemiesString.isEmpty())
						enemiesString.concat(" ");
					enemiesString.concat(teamPlayerName);
				}
				else
				{
					// he's on our team, add him!
					if(!alliesString.isEmpty())
						alliesString.concat(" ");
					alliesString.concat(teamPlayerName);
				}				
			}
			d.setAsciiString(TheKey_playerAllies, alliesString);
			d.setAsciiString(TheKey_playerEnemies, enemiesString);
			DEBUG_LOG(("Player %d's teams are: allies=%s, enemies=%s\n", i,alliesString.str(),enemiesString.str()));
/*

			Int colorIdx = slot->getColor();
			if (colorIdx < 0 || colorIdx >= TheMultiplayerSettings->getNumColors())
			{
				DEBUG_ASSERTCRASH(colorIdx == -1, ("Non-random bad color %d in slot %d\n", colorIdx, i));
				while (colorIdx == -1)
				{
					colorIdx = GameLogicRandomValue(0, TheMultiplayerSettings->getNumColors()-1);
					if (game->isColorTaken(colorIdx))
						colorIdx = -1;
				}
				DEBUG_LOG(("Setting color %d to %d\n", i, colorIdx));
				slot->setColor(colorIdx);
			}
			*/

			d.setInt(TheKey_playerColor, TheMultiplayerSettings->getColor(slot->getColor())->getColor());
			d.setInt(TheKey_playerNightColor, TheMultiplayerSettings->getColor(slot->getColor())->getNightColor());
			d.setInt(TheKey_multiplayerStartIndex, slot->getStartPos());
			// Player's Handicap reads it; absent at full health, so such a seat's dict is the one it always was
			if (slot->getHandicap() != HANDICAP_FULL)
			{
				const Real handicap = slot->getHandicap() / (Real)HANDICAP_FULL;
				d.setReal(TheNameKeyGenerator->nameToKey("HANDICAP_MAXHEALTH_GENERIC"), handicap);
				d.setReal(TheNameKeyGenerator->nameToKey("HANDICAP_MAXHEALTH_BUILDINGS"), handicap);
				d.setReal(TheNameKeyGenerator->nameToKey("HANDICAP_BUILDTIME_GENERIC"), 1.0f / handicap);
				d.setReal(TheNameKeyGenerator->nameToKey("HANDICAP_BUILDTIME_BUILDINGS"), 1.0f / handicap);
			}
//			d.setBool(TheKey_multiplayerIsLocal, slot->isLocalPlayer());
//			d.setBool(TheKey_multiplayerIsLocal, slot->getIP() == game->getLocalIP());
			//
			// getLocalSlotNum() returns -1 when no slot belongs to us, and getSlot(-1) returns NULL.
			// A replay is the ordinary way to get here with no local slot at all: the header carries
			// -1 when the recording side never identified its own seat, and the reply to that used to
			// be a null dereference before the map had even loaded. Nobody's slot is the local one in
			// that case, which is also the truthful answer.
			//
			GameSlot *localGameSlot = game->getSlot(game->getLocalSlotNum());
			d.setBool(TheKey_multiplayerIsLocal, localGameSlot != NULL && slot->isHuman()
								&& (slot->getName().compare(localGameSlot->getName().str()) == 0));

/*
			if (slot->getIP() == game->getLocalIP())
			{
				localSlot = i;
				DEBUG_LOG(("GameLogic::StartNewGame - local slot is %d\n", localSlot));
			}
*/

			if (isSkirmishOrSkirmishReplay) 
			{
				d.setBool(TheKey_playerIsSkirmish, true);
				//
				// Two answers from one seat. skirmishDifficulty is a GameDifficulty, because that is
				// what gates the scripts baked into every shipped map and .scb; skirmishAISkill is
				// the ladder rung, which is what decides how well the AI plays.  The two carry the
				// same three steps and are still not the same question.  See AI-ROADMAP.md D7.
				//
				switch (slot->getState()) {
					case SLOT_EASY_AI:
						d.setInt(TheKey_skirmishDifficulty, DIFFICULTY_EASY);
						d.setInt(TheKey_skirmishAISkill, AISKILL_EASY); break;
					case SLOT_MED_AI:
						d.setInt(TheKey_skirmishDifficulty, DIFFICULTY_NORMAL);
						d.setInt(TheKey_skirmishAISkill, AISKILL_MEDIUM); break;
					case SLOT_BRUTAL_AI:
						d.setInt(TheKey_skirmishDifficulty, DIFFICULTY_HARD);
						d.setInt(TheKey_skirmishAISkill, AISKILL_BRUTAL); break;
					default: break;	 // no setting.
				}
				// absent for Normal, so a Normal seat's dict is the one it always was
				if (slot->getAIPersonality() != AIPERSONA_NORMAL)
					d.setInt(TheKey_skirmishAIPersonality, slot->getAIPersonality());
			}

			// by index: the name went through an ASCII translate and back, which no name with a
			// letter outside Latin-1 survives, so such a player started with the host's camera
			if (slot->isHuman() && i == game->getLocalSlotNum()) {
				localSlot = i;
			}
			TheSidesList->addSide(&d);

			AsciiString playerTeamName;
			playerTeamName.set("team");
			playerTeamName.concat(playerName);

			d.clear();
			d.setAsciiString(TheKey_teamName, playerTeamName);
			d.setAsciiString(TheKey_teamOwner, playerName);
			d.setBool(TheKey_teamIsSingleton, true);
			TheSidesList->addTeam(&d);

			DEBUG_LOG(("Added side %d\n", i));
			updateLoadProgress(progressCount + i * ( LOAD_PROGRESS_SIDE_POPULATION_END - LOAD_PROGRESS_SIDE_POPULATION ) / game->getSlotCount());
		}		
	}
	//if(m_gameMode != GAME_REPLAY)
	//{
	
		// Always add in an observer Player
		Dict d;
		d.setAsciiString(TheKey_playerName, "ReplayObserver");
		d.setBool(TheKey_playerIsHuman, TRUE);
		d.setUnicodeString(TheKey_playerDisplayName, UnicodeString(u"Observer"));
		const PlayerTemplate* pt;
		pt = ThePlayerTemplateStore->findPlayerTemplate( TheNameKeyGenerator->nameToKey("FactionObserver") );
		if (pt)
		{
			d.setAsciiString(TheKey_playerFaction, KEYNAME(pt->getNameKey()));
		}
		d.setAsciiString(TheKey_playerAllies, AsciiString::TheEmptyString);
		d.setAsciiString(TheKey_playerEnemies, AsciiString::TheEmptyString);
		d.setInt(TheKey_playerColor, TheMultiplayerSettings->getColor(0)->getColor());
		d.setInt(TheKey_playerNightColor, TheMultiplayerSettings->getColor(0)->getNightColor());
		d.setInt(TheKey_multiplayerStartIndex, 0);
		d.setBool(TheKey_multiplayerIsLocal, FALSE);

		TheSidesList->addSide(&d);	
		d.clear();
		d.setAsciiString(TheKey_teamName, "teamReplayObserver");
		d.setAsciiString(TheKey_teamOwner, "ReplayObserver");
		d.setBool(TheKey_teamIsSingleton, true);
		TheSidesList->addTeam(&d);
	//}
	TheSidesList->validateSides();		

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_SIDE_LIST_INIT);

	// update the player list to match the new map.
	TheTeamFactory->reset();
	ThePlayerList->newGame();

	// the AI's unit-against-unit tables, here on the loading screen rather than at its first team choice
	AIPlayer::prepareMatchupTables();

	// update the loadscreen
	updateLoadProgress(LOAD_PROGRESS_POST_PLAYER_LIST_RESET);

	// Tell the script engine that a newe set of scripts is loaded.
	TheScriptEngine->newMap();

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_SCRIPT_ENGINE_NEW_MAP);

	if (TheGameEngine->isMultiplayerSession() || isSkirmishOrSkirmishReplay)
	{
		// if there are no other teams (happens for debugging) don't end the game immediately
		Int numTeams = 0; // this can be higher than expected, but is accurate for determining 0, 1, 2+
		Int lastTeam = -1;
		if (game)
		{
			for (int i=0; i<game->getSlotCount(); ++i)
			{
				const GameSlot *slot = game->getConstSlot(i);
				if (slot->isOccupied() && slot->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER)
				{
					if (slot->getTeamNumber() == -1 || slot->getTeamNumber() != lastTeam)
					{
						++numTeams;
						lastTeam = slot->getTeamNumber();
					}
				}
			}
		}

		if (numTeams > 1)
		{
			// add in the multiplayer victory/defeat scripts
			AsciiString path = "Data\\Scripts\\MultiplayerScripts.scb";
			CachedFileInputStream theInputStream;
			if (theInputStream.open(path))
			{ 
				ChunkInputStream *pStrm = &theInputStream;
				DataChunkInput file( pStrm );
				file.registerParser( AsciiString("PlayerScriptsList"), AsciiString::TheEmptyString, ScriptList::ParseScriptsDataChunk );
				if (!file.parse(NULL)) {
					DEBUG_LOG(("ERROR - Unable to read in multiplayer scripts.\n"));
					return;
				}
				ScriptList *scripts[MAX_PLAYER_COUNT];
				Int count = ScriptList::getReadScripts(scripts);
				if (count)
				{
					// a map can be saved with no script list for a side, the first one these go to included
					// (a player's custom map, a crash at the start of a skirmish): it gets an empty one
					ScriptList *pSL = TheSidesList->getSideInfo(0)->getScriptList();
					if (pSL == NULL)
					{
						pSL = newInstance(ScriptList);
						TheSidesList->getSideInfo(0)->setScriptList(pSL);
					}
					Script *next = scripts[0]->getScript();
					while (next)
					{
						Script *dupe = next->duplicate();
						pSL->addScript(dupe, 0);
						next = next->getNext();
					}
				}
				for (Int i=0; i<count; ++i)
				{
					scripts[i]->deleteInstance();
				}
			}
		}

		/*
		// add multiplayer single-player defeat script
		if (numTeams > 1)
		{
			AsciiString name;
			name.format("MultiplayerPlayerDefeat"); // name is for the ui in the editor
			Script *pNewScript = newInstance(Script);
			pNewScript->setName(name);

			Condition *pFalse1 = newInstance(Condition)(Condition::MULTIPLAYER_PLAYER_DEFEAT);
			OrCondition *pOr = newInstance(OrCondition);
			pOr->setFirstAndCondition(pFalse1);
			pNewScript->setOrCondition(pOr);

			ScriptAction *action = newInstance(ScriptAction)(ScriptAction::LOCALDEFEAT);
			pNewScript->setAction(action);

			ScriptList *pSL = TheSidesList->getSideInfo(0)->getScriptList();
			pSL->addScript(pNewScript, 0); // adds this as the player's first script (index 0)
		}

		// add multiplayer victory scripts
		if (numTeams > 1)
		{
			AsciiString name;
			name.format("MultiplayerVictory"); // name is for the ui in the editor
			Script *pNewScript = newInstance( Script );
			pNewScript->setName(name);

			Condition *pFalse1 = newInstance(Condition)(Condition::MULTIPLAYER_ALLIED_VICTORY);
			OrCondition *pOr = newInstance(OrCondition);
			pOr->setFirstAndCondition(pFalse1);
			pNewScript->setOrCondition(pOr);

			ScriptAction *action = newInstance(ScriptAction)(ScriptAction::VICTORY);
			pNewScript->setAction(action);

			ScriptList *pSL = TheSidesList->getSideInfo(0)->getScriptList();
			pSL->addScript(pNewScript, 0); // adds this as the player's first script (index 0)
		}

		// add multiplayer defeat scripts
		if (numTeams > 1)
		{
			AsciiString name;
			name.format("MultiplayerDefeat"); // name is for the ui in the editor
			Script *pNewScript = newInstance(Script);
			pNewScript->setName(name);

			Condition *pFalse1 = newInstance(Condition)(Condition::MULTIPLAYER_ALLIED_DEFEAT);
			OrCondition *pOr = newInstance(OrCondition);
			pOr->setFirstAndCondition(pFalse1);
			pNewScript->setOrCondition(pOr);

			ScriptAction *action = newInstance(ScriptAction)(ScriptAction::DEFEAT);
			pNewScript->setAction(action);

			ScriptList *pSL = TheSidesList->getSideInfo(0)->getScriptList();
			pSL->addScript(pNewScript, 0); // adds this as the player's first script (index 0)
		}
		*/
	}

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_VICTORY_CONDITION_SETUP);

	// set the radar as on a new map
	TheRadar->newMap( TheTerrainLogic );
	TheInGameUI->setClientQuiet( FALSE ); // okay to start beeping and stuff

	// Tell the multiplayer victory condition singleton that the players are created
	TheVictoryConditions->cachePlayerPtrs();
	TheVictoryConditions->setVictoryConditions(VICTORY_NOBUILDINGS);

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_VICTORY_CONDITION_SET_VICTORY_CONDITION);

	// set the world extents to that of the map
	Region3D extent;
	TheTerrainLogic->getExtent( &extent );

	TheGameLogic->setWidth( extent.hi.x - extent.lo.x );
	TheGameLogic->setHeight( extent.hi.y - extent.lo.y );

	// anytime the world's size changes, must reset the partition mgr
	ThePartitionManager->init();
	ThePartitionManager->refreshShroudForLocalPlayer();// Can't do this until after init, and doesn't seem right to do in init

	// An observer watches from behind whichever player's eyes it picks, so its fog memory has to be
	// kept for every player from the first frame - there is no going back and remembering later.
	// A player watches only their own, which is what the extra snapshots are worth avoiding.
	TheGhostObjectManager->setTrackAllPlayers( ThePlayerList->getLocalPlayer()->isPlayerObserver() );
	TheGhostObjectManager->setLocalPlayerIndex(ThePlayerList->getLocalPlayer()->getPlayerIndex());
	TheGhostObjectManager->reset();
	
	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_GHOST_OBJECT_MANAGER_RESET);

	// update the terrain logic now that all is loaded
	TheTerrainLogic->newMap( loadingSaveGame );

	// 2026-12-02: a replay's teams have the match's home heights, from its first save (QuickSaves.cpp); a
	// load has them from the save itself
	if( !loadingSaveGame )
	{
		extern void QuickSaves_applyMatchHomeHeights( void );
		QuickSaves_applyMatchHomeHeights();
	}

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_TERRAIN_LOGIC_NEW_MAP);

	#ifdef DUMP_PERF_STATS
	GetPrecisionTimer(&endTime64);
	sprintf(Buf,"After terrainlogic->newmap=%f\n",((double)(endTime64-startTime64)/(double)(freq64)*1000.0));
	DEBUG_LOG(("%s", Buf));
	#endif

		// Special case, load any bridge map objects.
 	const ThingTemplate *thingTemplate;
	MapObject *pMapObj;
	for (pMapObj = MapObject::getFirstMapObject(); pMapObj; pMapObj = pMapObj->getNext()) 
	{

		if (pMapObj->getFlag(FLAG_BRIDGE_FLAGS) || pMapObj->getFlag(FLAG_ROAD_FLAGS)) 
			continue;	// these roads & bridges are special cased in the terrain side.

		// get thing template based from map object name
		thingTemplate = pMapObj->getThingTemplate();
		if( thingTemplate == NULL )
			continue;	

		Bool isBridgeLikeObject = false;

		if (thingTemplate->isBridge()) 
			isBridgeLikeObject = true;
		if (thingTemplate->isKindOf(KINDOF_WALK_ON_TOP_OF_WALL)) 
			isBridgeLikeObject = true;

		if (!isBridgeLikeObject)
			continue;

		Team *team = ThePlayerList->getNeutralPlayer()->getDefaultTeam();
		// create new object in the world
		Object *obj = TheThingFactory->newObject( thingTemplate, team ); //, OBJECT_STATUS_LOADING_FROM_MAP );
		if( obj )
		{
			Coord3D pos = *pMapObj->getLocation();
			pos.z += TheTerrainLogic->getGroundHeight( pos.x, pos.y );

			Real angle = normalizeAngle(pMapObj->getAngle());  
			obj->setOrientation(angle);
			obj->setPosition( &pos );
			if (thingTemplate->isBridge()) {
				TheTerrainLogic->addLandmarkBridgeToLogic(obj);
			}
			if (thingTemplate->isKindOf(KINDOF_WALK_ON_TOP_OF_WALL)) {
				TheAI->pathfinder()->addWallPiece(obj);
			}

			// Do this after positioning the object, because we may place objects in response to keys
			// in the map object properties.
			// update this object instance with properties from the map object
			obj->updateObjValuesFromMapProperties( pMapObj->getProperties() );
		}  // end if

	}	// for, loading bridge map objects

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_BRIDGE_LOAD);

	// refresh the radar to reflect loaded bridges
	TheRadar->refreshTerrain( TheTerrainLogic );

	// tell the AI about it
	// Note that it is important that the pathfinder be called before the map objects are loaded.
	TheAI->pathfinder()->newMap( );

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_PATHFINDER_NEW_MAP);

	// reveal the map for the permanent observer.  The observer side goes in after the map's own, and a
	// map whose sides already fill all MAX_PLAYER_COUNT seats leaves it no room (SidesList::addSide
	// drops it), so such a match simply has no observer to reveal for.
	Player *replayObserver = ThePlayerList->findPlayerWithNameKey(TheNameKeyGenerator->nameToKey("ReplayObserver"));
	if (replayObserver)
	{
		ThePartitionManager->revealMapForPlayerPermanently( replayObserver->getPlayerIndex() );
		DEBUG_LOG(("Reveal shroud for %s whose index is %d\n", WideCharAsUtf8( replayObserver->getPlayerDisplayName().str() ).str(), replayObserver->getPlayerIndex()));
	}
	else
	{
		DEBUG_LOG(("No ReplayObserver: the map's %d sides leave no seat for one\n", TheSidesList->getNumSides()));
	}
	
	if (game)
	{
		for (int i=0; i<game->getSlotCount(); ++i)
		{
			GameSlot *slot = game->getSlot(i);
			
			if (!slot || !slot->isOccupied())
				continue;
			
			AsciiString playerName;
			playerName.format("player%d", i);
			Player *player = ThePlayerList->findPlayerWithNameKey(TheNameKeyGenerator->nameToKey(playerName));
			
			if (slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER)
			{
				DEBUG_LOG(("Clearing shroud for observer %s in playerList slot %d\n", playerName.str(), player->getPlayerIndex()));
				ThePartitionManager->revealMapForPlayerPermanently( player->getPlayerIndex() );
			}
			else
			{
				// remove shroud for the player in MP games
				if (!TheMultiplayerSettings->isShroudInMultiplayer())
					ThePartitionManager->revealMapForPlayer( player->getPlayerIndex() );
			}
		}
	}

	#ifdef DUMP_PERF_STATS
	GetPrecisionTimer(&endTime64);
	sprintf(Buf,"Before loading objects=%f\n",((double)(endTime64-startTime64)/(double)(freq64)*1000.0));
	DEBUG_LOG(("%s", Buf));
	#endif

	Bool useTrees = TheGlobalData->m_useTrees;

	// If forceFluffToProp == true, removable objects get created on client only. [7/14/2003]
	// If static lod is HIGH, we don't do force fluff to client side only (create logic side props, more expensive. jba)
	// Ultra is High with more turned on, so it keeps the logic side props High has.
	Bool forceFluffToProp = TheGameLODManager->getStaticLODLevel() != STATIC_GAME_LOD_HIGH
		&& TheGameLODManager->getStaticLODLevel() != STATIC_GAME_LOD_ULTRA;
	if (TheGameLODManager->getStaticLODLevel() == STATIC_GAME_LOD_CUSTOM && 
			TheGlobalData->m_useShadowVolumes) {
		// Custom LOD, and volumetric shadows turned on - very high detail.  So use logic props too. jba. [7/14/2003]
		forceFluffToProp = false;
	}

	if (TheRecorder && TheRecorder->isMultiplayer()) {
		useTrees = TRUE; // Always use trees in multiplayer, cause we want it to sync properly. jba.
		forceFluffToProp = TRUE; // Always do client side fluff - faster, and syncs properly. jba.
	}

	progressCount = LOAD_PROGRESS_LOOP_ALL_THE_FREAKN_OBJECTS;
	Int timer = Clock_Milliseconds();
	if( loadingSaveGame ) {
		// Loading a loadingSaveGame, need to add the trees to the client. jba. [8/11/2003]
		for (pMapObj = MapObject::getFirstMapObject(); pMapObj; pMapObj = pMapObj->getNext()) 
		{
			// get thing template based from map object name
			thingTemplate = pMapObj->getThingTemplate();
			if( thingTemplate == NULL )
				continue;
			// don't create trees and shrubs if this is one and we have that option off
			if( thingTemplate->isKindOf( KINDOF_SHRUBBERY ) && !useTrees )
				continue;

			Coord3D pos = *pMapObj->getLocation();
			pos.z += TheTerrainLogic->getGroundHeight( pos.x, pos.y );
			Real angle = normalizeAngle(pMapObj->getAngle());
			if (thingTemplate->isKindOf(KINDOF_OPTIMIZED_TREE)) {
				// Opt trees and props just get drawables to tell the client about it, then deleted. jba [6/5/2003]
				// This way there is no logic object to slow down partition manager and core logic stuff.				
				Drawable *draw = TheThingFactory->newDrawable(thingTemplate, DRAWABLE_STATUS_NONE);
				if (draw) {
					draw->setOrientation(angle);
					draw->setPosition( &pos );
					TheGameClient->destroyDrawable(draw);
				}
			}
		}
	} 
	else 
	{

		for (pMapObj = MapObject::getFirstMapObject(); pMapObj; pMapObj = pMapObj->getNext()) 
		{
		
			if (pMapObj->getFlag(FLAG_BRIDGE_FLAGS) || pMapObj->getFlag(FLAG_ROAD_FLAGS)) {
				continue;	// roads & bridges are special cased in the terrain side.
			}
			//Kris: Added this function so that we can rename objects and preserve them. If the patch
			//      entry is missing for a particular unit, it doesn't get added to the world.
			handleNameChange( pMapObj );

			// get thing template based from map object name
			thingTemplate = pMapObj->getThingTemplate();

			//
			// if no template continue, some map objects don't have thing templates like
			// lights (handled in the device).  Objects that are test objects have a 
			// test string (designated with *** and the define TEST_STRING) and will 
			// have temporary templates created 'on the fly' during a 
			// ThingFactory->findTemplate() call when loading from the map file
			//
			if( thingTemplate == NULL )
				continue;

			Bool isBridgeLikeObject = false;
			if (thingTemplate->isBridge()) isBridgeLikeObject = true;
			if (thingTemplate->isKindOf(KINDOF_WALK_ON_TOP_OF_WALL)) isBridgeLikeObject = true;
			if (isBridgeLikeObject)
				continue;	// bridges have to be added earlier.

			// don't create trees and shrubs if this is one and we have that option off
			if( thingTemplate->isKindOf( KINDOF_SHRUBBERY ) && !useTrees )
				continue;

			Coord3D pos = *pMapObj->getLocation();
			pos.z += TheTerrainLogic->getGroundHeight( pos.x, pos.y );
			Real angle = normalizeAngle(pMapObj->getAngle());
			if (thingTemplate->isKindOf(KINDOF_OPTIMIZED_TREE)) {
				// Opt trees and props just get drawables to tell the client about it, then deleted. jba [6/5/2003]
				// This way there is no logic object to slow down partition manager and core logic stuff.
				
				Drawable *draw = TheThingFactory->newDrawable(thingTemplate, DRAWABLE_STATUS_NONE);
				if (draw) {
					draw->setOrientation(angle);
					draw->setPosition( &pos );

					TheGameClient->destroyDrawable(draw);
				}
				continue;
			}
#if 1
			Bool isProp = thingTemplate->isKindOf(KINDOF_PROP);
			Bool isFluff = false;
			if (thingTemplate->isKindOf(KINDOF_CLEARED_BY_BUILD)) {
				if (thingTemplate->getFenceWidth() == 0.0f) {
					// Objects that are cleared by building, but aren't fences, are fluff. jba. [7/14/2003]
					isFluff = true;
				}
			}
			if (isProp || (isFluff && forceFluffToProp)) {
				TheTerrainVisual->addProp(thingTemplate, &pos, angle);
				continue;
			}
#endif
			
			// Get the team information
			DEBUG_ASSERTCRASH(pMapObj->getProperties()->getType(TheKey_originalOwner) == Dict::DICT_ASCIISTRING, ("unit %s has no original owner specified (obsolete map file)\n",pMapObj->getName().str()));
			AsciiString originalOwner = pMapObj->getProperties()->getAsciiString(TheKey_originalOwner);
			Team *team = ThePlayerList->validateTeam(originalOwner);

			// create new object in the world
			Object *obj = TheThingFactory->newObject( thingTemplate, team ); //, OBJECT_STATUS_LOADING_FROM_MAP );
			if( obj )
			{
				if(pMapObj->getFlag(FLAG_DRAWS_IN_MIRROR) || obj->isKindOf(KINDOF_CAN_CAST_REFLECTIONS)) 
				{
					Drawable* draw = obj->getDrawable();
					if(draw)
						draw->setDrawableStatus( DRAWABLE_STATUS_DRAWS_IN_MIRROR );
				}
				obj->setOrientation(angle);
				obj->setPosition( &pos );

				// Do this after positioning the object, because we may place objects in response to keys
				// in the map object properties.
				// update this object instance with properties from the map object
				obj->updateObjValuesFromMapProperties( pMapObj->getProperties() );

				PathfindLayerEnum	layer = TheTerrainLogic->getLayerForDestination(&pos);
				obj->setLayer(layer);
				// Now onCreates were called at the constructor.  This magically created
				// thing needs to be considered as Built for Game specific stuff.
				for (BehaviorModule** m = obj->getBehaviorModules(); *m; ++m)
				{
					CreateModuleInterface* create = (*m)->getCreate();
					if (!create)
						continue;
					create->onBuildComplete();
				}

				// Since the team now has members, activate it.
				team->setActive();
				TheAI->pathfinder()->addObjectToPathfindMap( obj );

			}  // end if
		
			if(Clock_Milliseconds() > timer + 500)
			{
				if(progressCount < LOAD_PROGRESS_MAX_ALL_THE_FREAKN_OBJECTS)
					progressCount ++;
				updateLoadProgress(progressCount);
				timer = Clock_Milliseconds();
			}

		}	// for, loading map objects

	}  // end if, not loading save game

	#ifdef DUMP_PERF_STATS
	GetPrecisionTimer(&endTime64);
	sprintf(Buf,"After loading objects=%f\n",((double)(endTime64-startTime64)/(double)(freq64)*1000.0));
	DEBUG_LOG(("%s", Buf));
	#endif

	progressCount = LOAD_PROGRESS_LOOP_INITIAL_NETWORK_BUILDINGS;
	// place initial network buildings/units
	if (game && !loadingSaveGame)
	{
		for (int i=0; i<game->getSlotCount(); ++i)
		{
			GameSlot *slot = game->getSlot(i);
			
			if (!slot || !slot->isOccupied())
				continue;
			
			AsciiString playerName;
			playerName.format("player%d", i);
			Player *player = ThePlayerList->findPlayerWithNameKey(TheNameKeyGenerator->nameToKey(playerName));
			
			if (slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER)
			{
				slot->setPlayerTemplate(0);
				const PlayerTemplate *pt = ThePlayerTemplateStore->findPlayerTemplate( TheNameKeyGenerator->nameToKey("FactionObserver") );
				if (pt)
				{
					for (Int j=0; j<ThePlayerTemplateStore->getPlayerTemplateCount(); ++j)
					{
						if (pt == ThePlayerTemplateStore->getNthPlayerTemplate(j))
						{
							slot->setPlayerTemplate(j);
							break;
						}
					}
				}
				DEBUG_LOG(("Setting observer's playerTemplate to %d in slot %d\n", slot->getPlayerTemplate(), i));
			}
			else
			{
				const PlayerTemplate* pt = NULL;
				pt = ThePlayerTemplateStore->getNthPlayerTemplate(slot->getPlayerTemplate());

				// Prevent from loading the disabled Generals, in case your game peer hacked their GUI.
				// The game will start, but the cheater will be instantly defeated because he has no troops.
				// This is also enforced at GUI setup (GUIUtil.cpp and UserPreferences.cpp).
				// @todo: unlock these when something rad happens
				Bool disallowLockedGenerals = TRUE;
				const GeneralPersona *general = TheChallengeGenerals->getGeneralByTemplateName(pt->getName());
				Bool startsLocked = general ? !general->isStartingEnabled() : FALSE;
				if (disallowLockedGenerals && startsLocked)
					continue;

				// prevent from loading disallowed templates, in case your peer hacked their GUI.
        

        // So that the global flag for restricting factions to "OLD" is applied only in the appropriate context!
        // Trouble was that skirmish games would get no command centers upon start, if this was set true in a GameSpyMenu
        if ( isInInternetGame() )
        {
				  if ( game->oldFactionsOnly() && !pt->isOldFaction() )
				    continue;
        }




				placeNetworkBuildingsForPlayer(i, slot, player, pt);
			}

			updateLoadProgress(progressCount + i * ( LOAD_PROGRESS_LOOP_INITIAL_NETWORK_BUILDINGS_END - LOAD_PROGRESS_LOOP_INITIAL_NETWORK_BUILDINGS ) / game->getSlotCount());

		}
	}
	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_INITIAL_NETWORK_BUILDINGS);

	//
	// tell the client to pre-load some assets that we will use such as faction things we
	// will build and various damage states for all the structures on the map so that we
	// don't have big pauses when building those objects or switching to those states
	//
	// EA wrote that and left it behind a flag that no shipping build could set, so the game read
	// a unit's models on whichever logic frame the first one of its kind appeared: 18ms of a 33ms
	// frame for the first Ranger out of a barracks, and the opening of a match is nothing but
	// first appearances.  It is not a flag any more.  The shell map is the one exception - it
	// builds none of this and would only pay the loading second for nothing.  Nor does a replay's
	// rewind, which reloads the map it was just drawing: the models are all still in memory, and
	// the walk over them held the picture for three quarters of a second.
	//
	if( !isInShellGame() && !m_loadingWithoutScreen )
	{
		if (TheGlobalData->m_preloadEverything)
		{
			for (Int td = TIME_OF_DAY_FIRST; td < TIME_OF_DAY_COUNT; ++td)
				TheGameClient->preloadAssets((TimeOfDay)td);
		}
		else
		{
			TheGameClient->preloadAssets( TheGlobalData->m_timeOfDay );
		}
	}

	//put this here somewhat randomly.
	TheControlBar->hideCommunicator( FALSE );

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_PRELOAD_ASSETS);

	TheTacticalView->setAngleAndPitchToDefault();
	// the opening zoom is the view's to pick from client settings (View::setZoomToStart)
	TheTacticalView->setZoomToStart( isInShellGame() );

	if( TheRecorder )
		TheRecorder->initControls();

	// Note - WorldBuilderDoc.cpp also uses initial camera position, so if changed, update both.  jba
	// Note - We construct the multiplayer start spot name manually here, so change this if you
	//        change TheKey_Player_1_Start etc.  mdc
	AsciiString startingCamName = TheNameKeyGenerator->keyToName(TheKey_InitialCameraPosition);
	Bool watchingFromNowhere = FALSE;
	if (game)
	{
		GameSlot *slot = game->getSlot(localSlot);
		DEBUG_ASSERTCRASH(slot, ("Starting a LAN game without ourselves!"));

		//
		// An observer has no start position, so this built the name "Player_0_Start", found no such
		// waypoint, and fell through to the corner of the map below - which is where every match
		// watched from the stands used to open, looking at nothing.
		//
		watchingFromNowhere = slot->getPlayerTemplate() == PLAYERTEMPLATE_OBSERVER;
		if (slot->isHuman() && !watchingFromNowhere)
		{
			Int startPos = slot->getStartPos();
			startingCamName.format("Player_%d_Start", startPos+1); // start pos waypoints are 1-based
			DEBUG_LOG(("Using %s as the multiplayer initial camera position\n", startingCamName.str()));
		}
	}

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_STARTING_CAMERA);

	Waypoint *way = watchingFromNowhere ? NULL : findNamedWaypoint(startingCamName);
	if (way)
	{
		Coord3D pos = *way->getLocation();
		TheTacticalView->lookAt( &pos );
	}
	else
	{
		//
		// Nowhere of our own to look: watching rather than playing, or a map with no camera
		// waypoint on it. The middle of the map is the one answer that is right for both of those,
		// where the corner the game used to pick was right for neither.
		//
		Region3D extent;
		TheTerrainLogic->getExtent( &extent );
		Coord3D pos;
		pos.x = extent.lo.x + extent.width() * 0.5f;
		pos.y = extent.lo.y + extent.height() * 0.5f;
		pos.z = 0;
		TheTacticalView->lookAt( &pos );
		DEBUG_ASSERTLOG(watchingFromNowhere, ("Failed to find initial camera position waypoint %s\n", startingCamName.str()));
	}

	// Set up the camera height based on the map height & globalData.
	TheTacticalView->initHeightForMap();
	TheTacticalView->setAngleAndPitchToDefault();
	// the opening zoom is the view's to pick from client settings (View::setZoomToStart)
	TheTacticalView->setZoomToStart( isInShellGame() );

	// update the loadscreen 
	updateLoadProgress(LOAD_PROGRESS_POST_STARTING_CAMERA_2);

	// update partition info - We need to do the initial update so that it can be queried
	// during the first frame.  jba.
	ThePartitionManager->update();

	#ifdef DUMP_PERF_STATS
	GetPrecisionTimer(&endTime64);
	sprintf(Buf,"After partition manager update=%f\n",((double)(endTime64-startTime64)/(double)(freq64)*1000.0));
	DEBUG_LOG(("%s", Buf));
	#endif


	// final step, run newMap for all players
	if( loadingSaveGame == FALSE )
		ThePlayerList->newMap();

	if ( isChallengeCampaign )
	{
		// Establish local player relationships with other teams as
		// they're set up for "ThePlayer" in challenge mode map.
		// Some designers have used "ThePlayer" as an empty player for Generals' 
		// Challenge maps which they reference in script and by which they set 
		// player relationships.  The skirmish local player will receive these
		// relationships.  If there is no "ThePlayer", we have to assume that
		// all players on the map are the local player's enemy, except neutral
		// and civilian players.
		Player *localPlayer = ThePlayerList->getLocalPlayer();
		DEBUG_ASSERTCRASH(localPlayer, ("Local player has not been established for Challenge map."));
		Player *placeholderThePlayer = ThePlayerList->findPlayerWithNameKey(NAMEKEY("ThePlayer"));
		DEBUG_ASSERTCRASH(placeholderThePlayer, ("Challenge maps without player \"ThePlayer\" assume that the local player is mutual enemies with all other players except the neutral and civilian players."));

		if (placeholderThePlayer)
		{
			PlayerMaskType thePlayerEnemysMask = ThePlayerList->getPlayersWithRelationship(placeholderThePlayer->getPlayerIndex(), ALLOW_ENEMIES);
			while( thePlayerEnemysMask )
			{
				// set local player enemy relationships based on "ThePlayer" enemy relationships
				Player *thePlayerEnemy = ThePlayerList->getEachPlayerFromMask(thePlayerEnemysMask);
				thePlayerEnemy->setPlayerRelationship(localPlayer, ENEMIES);
				localPlayer->setPlayerRelationship(thePlayerEnemy, ENEMIES);
			}
		} 
		else 
		{
			// This map has no "ThePlayer" by which to model the local player's 
			// relationships, so make assumptions.
			for (Int i = 0; i < ThePlayerList->getPlayerCount(); i++)
			{
				Relationship rel = NEUTRAL;
				Player *thatPlayer = ThePlayerList->getNthPlayer(i);
				if (thatPlayer == localPlayer)
				{
					rel = ALLIES;
				} 
				else if (thatPlayer != ThePlayerList->getNeutralPlayer()
					&& thatPlayer != ThePlayerList->findPlayerWithNameKey(NAMEKEY("PlyrCivilian")))
				{
					rel = ENEMIES;
				} 
				thatPlayer->setPlayerRelationship(localPlayer, rel);
				localPlayer->setPlayerRelationship(thatPlayer, rel);
			}
		}
	}


	// reset all the skill points in a single player game
	if(loadingSaveGame == FALSE && isInSinglePlayerGame())
	{
		for (Int i=0; i<MAX_PLAYER_COUNT; ++i)
		{
			Player *pPlayer = ThePlayerList->getNthPlayer(i);
			if (pPlayer && pPlayer->getPlayerType() != PLAYER_HUMAN)
				pPlayer = NULL;

			if (pPlayer)
			{
				pPlayer->addSkillPoints(m_rankPointsToAddAtGameStart);
				DEBUG_LOG(("GameLogic::startNewGame() - adding m_rankPointsToAddAtGameStart==%d to player %d(%s)\n",
					m_rankPointsToAddAtGameStart, i, WideCharAsUtf8( pPlayer->getPlayerDisplayName().str() ).str()));
			}
		}
	}

	// Saved terrain and triggers arrive later; saves prepare at postprocess load.
	if (!loadingSaveGame && TheTerrainVisual) TheTerrainVisual->prewarmMapRenderData();

	updateLoadProgress(LOAD_PROGRESS_END);

	if(isInMultiplayerGame() && TheNetwork)
	{
		TheNetwork->loadProgressComplete();
		TheNetwork->liteupdate();
	}

	while(!isProgressComplete())
	{
		updateLoadProgress(LOAD_PROGRESS_WAITING);
		testTimeOut();
		// (G529) Who closes the window while he waits for the others need not wait on for up to four minutes: the match begins here, and the close
		// is answered in its first pass.
		if( TheMessageStream->containsMessageOfType( GameMessage::MSG_META_DEMO_INSTANT_QUIT ) )
			m_forceGameStartByTimeOut = TRUE;
		/* A wall-clock wait between polls, not a simulation step: no logic frame runs in this loop
			 or the fade below, and how many times either polls is not part of any CRC. */
		sleepMilliseconds( 20 );		// (G532) it was 100: every PC stood there half of that on average after the last one was ready
	}

	/* (G86) 2026-12-18: a longer load for a smoother start.  The load screen went
		 here, and the match's first tick - every computer player's opening plans, 56 of them on Hotstepper - ran right
		 after it on the same pass, then the first picture at the supersampled size (the graphics card making its
		 targets) and the first rewind save: the player looked at a frozen screen for seconds once the load was
		 done.  A skirmish, LAN or online match now keeps the load screen up until those are behind it: the match
		 runs and is drawn under it, and it fades out once the passes come quick (updateHeldLoadScreen).  Only the
		 picture changes: every frame the logic runs, and what it does in it, is the same with it held or not.
		 "90:0" in ZH_REPLAY_AUTOTEST lets it go here as before, for a before. */
	Bool holdLoadScreen = FALSE;
	{
		std::vector< UnsignedInt > values;
		const Bool off = GameLogic_autoTestCode( 90, &values ) && !values.empty() && values.back() == 0;
		holdLoadScreen = !off && loadingSaveGame == FALSE && m_loadScreen != NULL && !m_loadingWithoutScreen
			&& !TheGlobalData->m_headless
			&& ( m_gameMode == GAME_SKIRMISH || m_gameMode == GAME_LAN || m_gameMode == GAME_INTERNET );
	}
	if( holdLoadScreen )
	{
		m_loadScreenHeld = LOAD_SCREEN_HELD;
		m_heldPasses = 0;
		m_heldSmoothPasses = 0;
		m_heldSince = m_heldLastPass = Clock_Ticks();
		m_loadScreen->bringToFront();
		m_loadScreen->endItsMusic();
		const double perMs = (double)Clock_Ticks_Per_Second() / 1000.0;
		DEBUG_LOG(( "MATCH START: the map loaded in %.0f ms; the load screen is held while the first frames run and are drawn behind it\n",
			perMs > 0.0 ? (double)( m_heldSince - m_matchLoadStart ) / perMs : 0.0 ));
	}
	else
	{
		// if we're in a load game, don't fade yet
		if( loadingSaveGame == FALSE )
		{
			TheTransitionHandler->setGroup("FadeWholeScreen");
			while(!TheTransitionHandler->isFinished())
			{
				TheWindowManager->update();
				if(!TheTransitionHandler->isFinished())
				{
					TheDisplay->draw();
					setFPMode();
					sleepMilliseconds( 33 );
				}
				
			}
		}

		if(m_loadScreen)
		{
			TheMouse->setVisibility(TRUE);

	/*
			//
			// delete load screen only when not loading a save game, for save games we still
			// have more work to do and the load screen will be deleted elsewhere after
			// we're all done with the load game progress
			//
			if( loadingSaveGame == FALSE )
	*/
				deleteLoadScreen();

		}
	}
	
	#ifdef DUMP_PERF_STATS
	GetPrecisionTimer(&endTime64);
	sprintf(Buf,"After delete load screen=%f\n",((double)(endTime64-startTime64)/(double)(freq64)*1000.0));
	DEBUG_LOG(("%s", Buf));
	#endif

	if(m_gameMode == GAME_SHELL)
	{
		if(TheShell->getScreenCount() == 0)
			TheShell->push( AsciiString("Menus/MainMenu.wnd") );
		else if (TheShell->top())
		{
			TheShell->top()->hide(FALSE);
			TheShell->top()->bringForward();
		}
		HideControlBar();
	}
	else
	{
		
//		TheShell->hideShell();
		if(TheStatsCollector)
		{
			TheStatsCollector->reset();
		}
		else if( TheGlobalData->m_playStats > 0)
		{
			TheStatsCollector = NEW StatsCollector;
			TheStatsCollector->reset();
		}

///		ShowControlBar(FALSE);

		// explicitly set the Control bar to Observer Mode
		if(m_gameMode == GAME_REPLAY )
		{
			
			// a map that filled every seat has no observer (see the reveal above); the replay then
			// watches from the seat it was recorded in
			Player *observer = ThePlayerList->findPlayerWithNameKey(TheNameKeyGenerator->nameToKey("ReplayObserver"));
			// a Challenge is watched from the seat it was played in: its scripts speak to <local player>
			if (observer && !isChallengeCampaign)
				ThePlayerList->setLocalPlayer(observer);
			TheRadar->forceOn(TRUE);
			ThePartitionManager->refreshShroudForLocalPlayer();
			TheControlBar->setControlBarSchemeByPlayer( ThePlayerList->getLocalPlayer());
			DEBUG_LOG(("Start of a replay game %s, %d\n",WideCharAsUtf8( ThePlayerList->getLocalPlayer()->getPlayerDisplayName().str() ).str(), ThePlayerList->getLocalPlayer()->getPlayerIndex()));
		}
		else
			TheControlBar->setControlBarSchemeByPlayer(ThePlayerList->getLocalPlayer());
//		ShowControlBar();
		
	}
	TheTacticalView->setOkToAdjustHeight(TRUE);

// If defined, the game times various units.
#ifdef DO_UNIT_TIMINGS
	g_UT_curThing = TheThingFactory->firstTemplate();
	g_UT_startTiming = true;
	g_UT_gotUnit = false;
	g_UT_timingLog = zh_fopen("TimingLog.txt", "w");	 
	g_UT_commaLog = zh_fopen("TimingCDL.txt", "w");
	fputs("Full,100*ms,NoPart-NoSpawn,,No Spawn,100*ms,Logic,100*ms,Thing,Model,Kind,Side,DrawCalls All,DrawCalls NoPart-NoSpawn,DrawCalls NoSpawn\n", g_UT_commaLog); 

	// Turn off shadows
	TheWritableGlobalData->m_useShadowVolumes = false;
	TheWritableGlobalData->m_debugIgnoreAsserts = TRUE;

	// Just look somewhere.  lookAt does some terrain specific setup, so it is good
	// to call it.  jba
	Coord3D thePos;
	thePos.x = 50;
	thePos.y = 50;
	thePos.z = 0;
		TheTacticalView->lookAt( &thePos );
#endif


	// @todo remove this hack
//	TheGlobalData->m_inGame = TRUE;

	//
	// A skirmish used to open with everyone's command centre selected (findAndSelectCommandCenter,
	// run for every active player so the state stayed identical on every machine). Nothing is
	// selected now: the first thing you do in a game is pick what you want, and starting with a
	// building selected means the first click on the ground is a rally point you did not ask for -
	// and the command bar opens on a menu you were not looking at.
	//
	// Still done for everyone or for no one: the selection is logic state (it builds an AIGroup),
	// so it has to be the same decision on every peer.
	//
	TheControlBar->initSpecialPowershortcutBar(ThePlayerList->getLocalPlayer());

	if(m_gameMode == GAME_SHELL)
	{
		HideControlBar();
	}
	else if( m_loadScreenHeld == LOAD_SCREEN_NOT_HELD )
	{
		// 2026-11-20: a replay's rewind point puts the bars straight back where they were; the
		// slide in from the bottom made them drop and come back up on every jump
		ShowControlBar( m_loadingWithoutScreen );
	}
	// (G86) else the bar slides in as the held load screen goes (updateHeldLoadScreen), as it did as it went here

#ifdef DO_UNIT_TIMINGS
	// Turn off the UI
	HideControlBar();
#endif
	TheWritableGlobalData->m_loadScreenRender = FALSE;	///< mark to resume rendering as normal
	
	// if we're in a gamespy game, mark us as playing
	if (TheGameSpyBuddyMessageQueue && TheGameSpyGame && isInInternetGame())
	{
		BuddyRequest req;
		req.buddyRequestType = BuddyRequest::BUDDYREQUEST_SETSTATUS;
		req.arg.status.status = GP_PLAYING;
		strcpy(req.arg.status.statusString, "Playing");
		strlcpy(req.arg.status.locationString, WideCharStringToMultiByte(TheGameSpyGame->getGameName().str()).c_str(), ARRAY_SIZE(req.arg.status.locationString));
		TheGameSpyBuddyMessageQueue->addRequest(req);
	}	
	
  if( loadingSaveGame == FALSE )
  {
    // Drawables need to do some work on level start; give them a chance to do it
    Drawable * drawable = TheGameClient->getDrawableList();
  
    while ( drawable != NULL )
    {
      drawable->onLevelStart();
      drawable = drawable->getNextDrawable();
    }
  }
  
	//Added By Sadullah Nader
	//Added to fix the quit menu 
	//ReAllows quit menu to work during loading scene
	//setGameLoading(FALSE);
	setLoadingMap( FALSE );

#ifdef DUMP_PERF_STATS
	GetPrecisionTimer(&endTime64);
	sprintf(Buf,"Total startnewgame=%f\n",((double)(endTime64-startTime64)/(double)(freq64)*1000.0));
	DEBUG_LOG(("%s", Buf));
#endif

	//Assume that getting this far means we've successfully entered an online game.
	//Add an additional disconnection to player stats in case he doesn't complete this game. -MW
	if (TheGameSpyInfo)
		TheGameSpyInfo->updateAdditionalGameSpyDisconnections(1);

  
  if ( isInReplayGame() && TheInGameUI && TheGameText )
  {
		TheInGameUI->message( TheGameText->fetch( "GUI:FastForwardInstructions" ) );
  }

	// 2026-12-11 (G31): the map's intro film, if it has one, as the loading screen goes
	if( loadingSaveGame == FALSE && !m_loadingWithoutScreen )
		startIntroFilm();

}  // end startNewGame

//-----------------------------------------------------------------------------------------
//-----------------------------------------------------------------------------------------





// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void GameLogic::loadMapINI( AsciiString mapName )
{
	s_mapINILoaded = FALSE;

	if (!TheMapCache) {
		// Need the map cache to get the map and user map directories.
		return;
	}

	char filename[_MAX_PATH];
	char fullFledgeFilename[_MAX_PATH];

	//
	// bounded copies: mapName arrives from the lobby, the network or a replay file, and an
	// over-long path used to run straight off the end of these _MAX_PATH buffers.
	//
	memset(filename, 0, _MAX_PATH);
	strncpy(filename, mapName.str(), _MAX_PATH - 1);
	filename[_MAX_PATH - 1] = 0;

	//
	// if map name begins with a "SAVE_DIRECTORY\", then the map refers to a map
	// that has been extracted from a save game file ... in that case we need to get
	// the pristine map name string in order to manipulate and load the right map.ini
	// for that map from it's original location
	//
	if (TheGameState->isInSaveDirectory(filename))
	{
		strncpy( filename, TheGameState->getSaveGameInfo()->pristineMapName.str(), _MAX_PATH - 1 );
		filename[_MAX_PATH - 1] = 0;
	}

	// sanity
	int length = strlen(filename);
	if (length < 4) { 
		return;
	}

	// back up over the ".map" extension and to the first directory separator
	char *extension = filename + length - 4;
	while ((extension > filename) && (*extension != '\\') && (*extension != '/')) {
		--extension;
	}
	*extension = 0;

	// (G226) where the map's own models and pictures are, a loaded game's too
	snprintf( TheMapOwnFolder, _MAX_PATH, "%s\\", filename );
	TheMapOwnFolder[ _MAX_PATH - 1 ] = 0;

	//
	// A map's rules file comes with the map, and a map with a block this game does not know
	// (a DeleteKey, say) threw out of here and took the whole game down at the loading screen.
	// Keep what parsed up to the bad line and play on: every machine in a match has the same file,
	// the map CRC sees to that, so each stops at the same line and the rules still agree.
	//
	//
	// Everything below is undone when the match ends: each store a map's rules file may write to
	// keeps what it overwrote and its reset() puts it back (INI.cpp's isMapINIBlock names them), so
	// the next match plays the game's own rules whatever map came before, on every machine alike.
	//
	if (!s_waterSettingsSaved)
	{
		for (Int i = 0; i < TIME_OF_DAY_COUNT; ++i)
			s_waterSettingsBeforeMapINI[ i ] = WaterSettings[ i ];
		s_waterSettingsSaved = TRUE;
	}

	snprintf(fullFledgeFilename, _MAX_PATH, "%s\\map.ini", filename); fullFledgeFilename[_MAX_PATH-1] = 0;
	s_mapINILoaded = TheFileSystem->doesFileExist(fullFledgeFilename);
	if (s_mapINILoaded) {
		DEBUG_LOG(("Loading map.ini\n"));
		INI ini;
		ini.setSkipUnknownFields( TRUE );
		try {
			ini.load( AsciiString(fullFledgeFilename), INI_LOAD_CREATE_OVERRIDES, NULL );
		} catch (INIException &e) {
			// (G227) with the line it gave up at: whoever makes the map can then put it right
			DEBUG_LOG(("%s does not parse, the rest of it is ignored: %s\n", fullFledgeFilename, e.mFailureMessage ? e.mFailureMessage : ""));
		} catch (...) {
			DEBUG_LOG(("%s does not parse, the rest of it is ignored\n", fullFledgeFilename));
		}
	}

	snprintf(fullFledgeFilename, _MAX_PATH, "%s\\solo.ini", filename); fullFledgeFilename[_MAX_PATH-1] = 0;
	if (TheFileSystem->doesFileExist(fullFledgeFilename)) {
		DEBUG_LOG(("Loading solo.ini\n"));
		INI ini;
		ini.setSkipUnknownFields( TRUE );
		try {
			ini.load( AsciiString(fullFledgeFilename), INI_LOAD_CREATE_OVERRIDES, NULL );
		} catch (INIException &e) {
			// (G227) with the line it gave up at: whoever makes the map can then put it right
			DEBUG_LOG(("%s does not parse, the rest of it is ignored: %s\n", fullFledgeFilename, e.mFailureMessage ? e.mFailureMessage : ""));
		} catch (...) {
			DEBUG_LOG(("%s does not parse, the rest of it is ignored\n", fullFledgeFilename));
		}
	}

	// A weapon's projectile and OCLs are names until the store's post-process pass turns them into
	// pointers, and that pass ran once at startup, before any map. A weapon a map.ini made or edited
	// kept the names only, and every unit carrying it refused to fire.
	TheWeaponStore->postProcessLoad();
	// the same for a command button's picture, which the bar looked up once at startup
	TheControlBar->postProcessCommands();

	// No error here. There could've just *not* been a map.ini file.

	// now look for a string file
	snprintf(fullFledgeFilename, _MAX_PATH, "%s\\map.str", filename); fullFledgeFilename[_MAX_PATH-1] = 0;

	if (TheFileSystem->doesFileExist(fullFledgeFilename)) {
		TheGameText->initMapStringFile(fullFledgeFilename);
	}

	// we want to do this before doing the actual map load!
	if (TheDisplay)
	{
		const char* ASSET_USAGE_FILE_NAME = "AssetUsage.txt";
		snprintf(fullFledgeFilename, _MAX_PATH, "%s\\%s", filename, ASSET_USAGE_FILE_NAME); fullFledgeFilename[_MAX_PATH-1] = 0;
		// note: call this EVEN IF THE FILE IN QUESTION DOES NOT EXIST.
		TheDisplay->doSmartAssetPurgeAndPreload(fullFledgeFilename);
	}

}

// ------------------------------------------------------------------------------------------------
/** Process the destroy list, destroying all pending objects.
 * The destroy list exists to ensure that all objects have a chance to
 * see each other at each simulation frame - the object list is the
 * same at the start of the update as it is at the end of the update. */
// ------------------------------------------------------------------------------------------------
//DECLARE_PERF_TIMER(processDestroyList)
void GameLogic::processDestroyList( void )
{
	//USE_PERF_TIMER(processDestroyList)

	for( ObjectPointerListIterator iterator = m_objectsToDestroy.begin(); iterator != m_objectsToDestroy.end(); iterator++ )
	{
		Object* currentObject = (*iterator);

#ifdef ALLOW_NONSLEEPY_UPDATES
		for (std::list<UpdateModulePtr>::iterator it = m_normalUpdates.begin(); it != m_normalUpdates.end(); /* nothing */)
		{
			if ((*it)->friend_getObject() == currentObject)
			{
				it = m_normalUpdates.erase(it);
			}
			else
			{
				++it;
			}
		}
#endif

		/*
			this looks odd, but is necessary; since erasing a single entry can shuffle others in the list
			(in order to maintain its heap-ness), we must do two passes: one to find the updates for this
			object, another to actually erase 'em. 
			
			(in case you're wondering: yes, this is still more efficient than just deleting them
			and rebalancing the entire heap afterwards, at least for real-world maps, since an individual
			rebalance is O(log N) and a full rebalance is O(N)... so unless you are deleting the majority
			of the objects in the world every frame, we come out well ahead this way.)
		*/

		const Int MAX_SUO = 256;
		UpdateModulePtr sleepyUpdatesForThisObject[MAX_SUO];
		Int numSUO = 0;

		/* The object's own modules say where they sit in the heap, which is the order a scan of the whole
			 heap met them in.  That scan, one per death, took 3.7 ms of a 17 ms frame in a late fight. */
		for (BehaviorModule** b = currentObject->getBehaviorModules(); *b && numSUO < MAX_SUO; ++b)
		{
#ifdef DIRECT_UPDATEMODULE_ACCESS
			UpdateModulePtr u = (UpdateModulePtr)((*b)->getUpdate());
#else
			UpdateModulePtr u = (*b)->getUpdate();
#endif
			if (u && sleepyIndexOf(u) >= 0)
			{
				sleepyUpdatesForThisObject[numSUO++] = u;
			}
		}
		if( m_scheduleOn )
		{
			// (G128) the schedule's entries lose their ticket; nothing else moves
			for( --numSUO; numSUO >= 0; --numSUO )
				unschedule( sleepyUpdatesForThisObject[ numSUO ] );
			numSUO = 0;
		}
		std::sort(sleepyUpdatesForThisObject, sleepyUpdatesForThisObject + numSUO,
			[this](UpdateModulePtr a, UpdateModulePtr b) { return sleepyIndexOf(a) < sleepyIndexOf(b); });

		for (--numSUO; numSUO >= 0; --numSUO)
		{
			// have to re-get idx each time since each call to erase might change others.
			Int idx = sleepyIndexOf(sleepyUpdatesForThisObject[numSUO]);
			DEBUG_ASSERTCRASH(m_sleepyUpdates[idx].module == sleepyUpdatesForThisObject[numSUO], ("Hmm, expected update mismatch here"));
			eraseSleepyUpdate(idx);
			DEBUG_ASSERTCRASH(sleepyIndexOf(sleepyUpdatesForThisObject[numSUO]) == -1, ("Hmm, expected index to be -1 here"));
		}


		currentObject->removeFromList(&m_objList);//remove from object list
		{
			const Int place = currentObject->friend_getRowPlace();		// (G155)
			if( place >= 0 && place < (Int)m_objRow.size() && m_objRow[ place ] == currentObject )
			{
				m_objRow[ place ] = NULL;
				++m_objRowGone;
			}
		}

		// remove object from lookup table
		removeObjectFromLookupTable( currentObject );

		currentObject->friend_deleteInstance();//actual delete
	}

	m_objectsToDestroy.clear();//list full of bad pointers now, clear it.  If anyone's deletion resulted
	//in the request for a new deletion (sub-object), the new object was added to the end of this list.
}

//-------------------------------------------------------------------------------------------------
/** One executed network command into the digest the next CRC snapshot carries.  Reads the message
	* and nothing else, so logic state and the CRC are untouched.  MSG_LOGIC_CRC is left out: it orders
	* nothing, and its argument is the very number the digest is there to explain. */
//-------------------------------------------------------------------------------------------------
static void digestCommand( CRCSnapshotRing &ring, UnsignedInt frame, const GameMessage *msg )
{
	const GameMessage::Type type = msg->getType();
	if( type <= GameMessage::MSG_BEGIN_NETWORK_MESSAGES || type >= GameMessage::MSG_END_NETWORK_MESSAGES
			|| type == GameMessage::MSG_LOGIC_CRC )
		return;

	// FNV-1a over each argument's own bytes, never the whole union, whose unused tail is whatever was there
	UnsignedInt hash = 2166136261u;
	for( Int i = 0; i < msg->getArgumentCount(); ++i )
	{
		const GameMessageArgumentType *arg = msg->getArgument( i );
		size_t size = sizeof( arg->integer );
		switch( msg->getArgumentDataType( i ) )
		{
			case ARGUMENTDATATYPE_BOOLEAN:			size = sizeof( arg->boolean ); break;
			case ARGUMENTDATATYPE_LOCATION:			size = sizeof( arg->location ); break;
			case ARGUMENTDATATYPE_PIXEL:				size = sizeof( arg->pixel ); break;
			case ARGUMENTDATATYPE_PIXELREGION:	size = sizeof( arg->pixelRegion ); break;
			case ARGUMENTDATATYPE_WIDECHAR:			size = sizeof( arg->wChar ); break;
			default: break;
		}
		const UnsignedByte *bytes = (const UnsignedByte *)arg;
		for( size_t b = 0; b < size; ++b )
			hash = ( hash ^ bytes[b] ) * 16777619u;
	}

	ring.addCommand( frame, msg->getPlayerIndex(), (Int)type, hash );
}

//-------------------------------------------------------------------------------------------------
/** Process the command list passed to the logic from the network */
//-------------------------------------------------------------------------------------------------
void GameLogic::processCommandList( CommandList *list )
{
	m_cachedCRCs.clear();
	m_shouldValidateCRCs = FALSE;

	GameMessage* msg;

	// the inputs beside the CRC snapshots (CRCSnapshotRing.h); only read by writeMismatchDump
	const Bool digestCommands = TheRecorder->isMultiplayer() && getGameMode() != GAME_SHELL && getGameMode() != GAME_NONE;

	for( msg = list->getFirstMessage(); msg; msg = msg->next() )
	{
#ifdef _DEBUG
		DEBUG_ASSERTCRASH(msg != NULL && msg != (GameMessage*)0xdeadbeef, ("bad msg"));
#endif
		if( digestCommands )
			digestCommand( m_crcSnapshots, m_frame, msg );
		logicMessageDispatcher( msg, NULL );
	}

	// a shift prefix belongs to the order right behind it in the same frame, never to a later one
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); i++ )
		ThePlayerList->getNthPlayer( i )->getOrderQueue()->forgetNextOrderMode();

	if (m_shouldValidateCRCs && !TheNetwork->sawCRCMismatch())
	{
		Bool sawCRCMismatch = FALSE;
		UnsignedInt mismatchFrame = 0;
		Int numPlayers = 0;
		DEBUG_ASSERTCRASH(TheNetwork, ("No Network!"));
		if (TheNetwork)
		{
			for (Int i=0; i<MAX_SLOTS; ++i)
			{
				if (TheNetwork->isPlayerConnected(i))
					++numPlayers;
			}

			/* The decision itself lives in CrcAgreement.h, where it can be tested without a room
				 full of machines.  Two ways to get a mismatch that never happened, both about players
				 on their way out: a CRC that has not arrived yet from somebody the network still calls
				 connected, and a CRC that arrives from somebody who is already gone.  Neither is
				 evidence that anyone computed anything differently. */
			/* m_cachedCRCs is keyed by player index and the network is indexed by slot, which are not the
				 same number - player 0 is the neutral player, so the human sitting in slot 0 is player 1.
				 EA handed the player index straight to isPlayerConnected().  A player index with no slot
				 behind it (no GameInfo at all, for instance) counts as present rather than as gone: the
				 point of this is to stop blaming people who left, not to switch the check off. */
			Bool connected[MAX_PLAYER_COUNT];
			for (Int p = 0; p < MAX_PLAYER_COUNT; ++p)
			{
				const Int slot = ThePlayerList->getSlotIndex(p);
				connected[p] = (slot < 0) ? TRUE : TheNetwork->isPlayerConnected(slot);
			}

			/* Only CRCs of one logic frame are held against each other.  A frame some connected player
				 sent no CRC for on this execution frame is too few, and skipped: its CRCs landed on
				 different execution frames (MSG_LOGIC_CRC in update()), and nobody disagreed. */
			for (std::map<UnsignedInt, std::map<Int, UnsignedInt> >::const_iterator frameIt = m_cachedCRCs.begin();
					 frameIt != m_cachedCRCs.end() && !sawCRCMismatch; ++frameIt)
			{
				Bool reported[MAX_PLAYER_COUNT];
				UnsignedInt crcs[MAX_PLAYER_COUNT];
				for (Int p = 0; p < MAX_PLAYER_COUNT; ++p)
				{
					reported[p] = FALSE;
					crcs[p] = 0;
				}
				for (std::map<Int, UnsignedInt>::const_iterator crcIt = frameIt->second.begin();
						 crcIt != frameIt->second.end(); ++crcIt)
				{
					if (crcIt->first >= 0 && crcIt->first < MAX_PLAYER_COUNT)
					{
						reported[crcIt->first] = TRUE;
						crcs[crcIt->first] = crcIt->second;
					}
				}

				switch (crcAgreement( reported, crcs, connected, MAX_PLAYER_COUNT, numPlayers ))
				{
					case CRC_AGREEMENT_TOO_FEW:
						DEBUG_LOG(("Only %d CRCs of frame %d from %d connected players on frame %d - not comparing\n",
							frameIt->second.size(), frameIt->first, numPlayers, m_frame));
						break;

					case CRC_AGREEMENT_MISMATCH:
						DEBUG_CRASH(("CRC mismatch!"));
						sawCRCMismatch = TRUE;
						mismatchFrame = frameIt->first;
						break;

					case CRC_AGREEMENT_AGREE:
						break;
				}
			}
		}

		if (sawCRCMismatch)
		{
#ifdef DEBUG_LOGGING
			const std::map<Int, UnsignedInt> &mismatched = m_cachedCRCs[mismatchFrame];
			DEBUG_LOG(("CRC Mismatch - saw %d CRCs of frame %d from %d players\n", mismatched.size(), mismatchFrame, numPlayers));
			for (std::map<Int, UnsignedInt>::const_iterator crcIt = mismatched.begin(); crcIt != mismatched.end(); ++crcIt)
			{
				Player *player = ThePlayerList->getNthPlayer(crcIt->first);
				DEBUG_LOG(("CRC from player %d (%s) = %X\n", crcIt->first,
					WideCharAsUtf8( player?player->getPlayerDisplayName().str():u"<NONE>" ).str(), crcIt->second));
			}
#endif DEBUG_LOGGING
			TheNetwork->setSawCRCMismatch();

			// write down what the world looked like on the frame that diverged, while we still have it
			writeMismatchDump( numPlayers, mismatchFrame );

			/* Playing on is the worst of the options: two worlds that already disagree keep diverging
				 for the rest of the match, every order after this point lands somewhere different on
				 each machine, and the players only find out at the score screen.  Stop here instead -
				 every machine detects the same mismatch on the same frame, so everyone stops together. */
			TheMessageStream->appendMessage( GameMessage::MSG_CLEAR_GAME_DATA );
		}
	}

}  // end processCommandList

// ------------------------------------------------------------------------------------------------
/** The lobby options string with every human slot's address taken out: the dump is uploaded with
	* crash reports.  A human slot is "H<name>,<ip>,<port>,<eight more fields>:", and the name may hold
	* a comma, so the two fields go by their place from the end. */
// ------------------------------------------------------------------------------------------------
static AsciiString lobbyOptionsWithoutAddresses( const AsciiString &options )
{
	std::string in( options.str() );
	std::string out;
	size_t tokenStart = 0;
	while( tokenStart < in.size() )
	{
		size_t tokenEnd = in.find_first_of( ":;=", tokenStart );
		if( tokenEnd == std::string::npos )
			tokenEnd = in.size();
		std::string token = in.substr( tokenStart, tokenEnd - tokenStart );

		std::vector<size_t> commas;
		for( size_t c = token.find( ',' ); c != std::string::npos; c = token.find( ',', c + 1 ) )
			commas.push_back( c );
		// fields n-8 and n-7 are the address and the port, so drop from the 8th comma from the end to the 6th
		if( !token.empty() && token[0] == 'H' && commas.size() >= 8 )
			token.erase( commas[ commas.size() - 8 ], commas[ commas.size() - 6 ] - commas[ commas.size() - 8 ] );

		out += token;
		if( tokenEnd < in.size() )
			out += in[ tokenEnd ];
		tokenStart = tokenEnd + 1;
	}
	return AsciiString( out.c_str() );
}

// ------------------------------------------------------------------------------------------------
/** One number for a snapshot's command digest, so a line per frame says whether two dumps were
	* given the same orders on it. */
// ------------------------------------------------------------------------------------------------
static UnsignedInt commandDigest( const CRCSnapshot *snap )
{
	UnsignedInt hash = 2166136261u;
	for( size_t i = 0; i < snap->m_commands.size(); ++i )
	{
		const CRCCommandEntry &c = snap->m_commands[i];
		const UnsignedInt fields[] = { c.m_frame, (UnsignedInt)c.m_player, (UnsignedInt)c.m_type, c.m_count, c.m_argHash };
		for( size_t f = 0; f < sizeof( fields ) / sizeof( fields[0] ); ++f )
			hash = ( hash ^ fields[f] ) * 16777619u;
	}
	return hash;
}

// ------------------------------------------------------------------------------------------------
/** A mismatch says the worlds diverged; it does not say where.  This writes down everything we
	* kept about the frame that diverged, so that two players' dumps can be diffed: the first object
	* whose running CRC differs is the object whose state differs, and the fields printed next to it
	* usually say how.  Every machine writes its own file at the same frame. */
// ------------------------------------------------------------------------------------------------
void GameLogic::writeMismatchDump( Int numPlayers, UnsignedInt crcFrame )
{
	// the CRCs just compared were computed the run-ahead's worth of frames ago, on crcFrame
	const std::map<Int, UnsignedInt> &compared = m_cachedCRCs[ crcFrame ];
	Int slot = m_crcSnapshots.findSlotByFrame( crcFrame );
	// a run-ahead longer than the ring (a high ping at the start of a match) leaves that frame out of it
	const Bool slotFromCRC = slot >= 0;
	if( slot < 0 )
		slot = m_crcSnapshots.getNewestSlot();

	AsciiString fname = TheGlobalData->getPath_UserData();
	fname.concat( "MismatchDump.txt" );

	// a file the user's disk may refuse to give us - the one place a guard is earned
	FILE *fp = zh_fopen( fname.str(), "w" );
	if( fp == NULL )
	{
		DEBUG_LOG(( "writeMismatchDump - could not open %s\n", fname.str() ));
		return;
	}

	fprintf( fp, "Mismatch detected on frame %d\n", m_frame );
	fprintf( fp, "Local player is slot %d of %d connected players; %d CRCs were compared\n",
		TheNetwork ? TheNetwork->getLocalPlayerID() : 0, numPlayers, compared.size() );
	// every player's dump carries the same two, which is how the reports from one match are paired up
	fprintf( fp, "Map %s, seed %d\n", TheGameInfo->getMap().str(), TheGameInfo->getSeed() );
	// what both ends agreed in the lobby and whether this machine read the map's rules file: two dumps
	// that differ here never started the same game
	fprintf( fp, "Lobby options %s\n", lobbyOptionsWithoutAddresses( GameInfoToAsciiString( TheGameInfo ) ).str() );
	fprintf( fp, "map.ini %s\n\n", s_mapINILoaded ? "loaded" : "not present" );

	/* Two machines that never agreed about arithmetic produce a mismatch that looks exactly like a
		 logic bug.  This number depends on the machine's math and nothing else, so the first thing to
		 compare between two dumps is this line: same value, the game states diverged; different value,
		 they were never going to agree and no amount of reading the object table below will say why. */
	fprintf( fp, "Simulation math fingerprint 0x%8.8X (FPU mode 0x%4.4X, expected 0x%4.4X)\n",
		SimulationMathCrc::calculate(), getFPMode(), expectedFPMode() );

	/* The line above is the machine's own C runtime, and it is allowed to differ - the
		 simulation no longer calls it for anything.  This one is the integer trigonometry the
		 simulation does run on, and it is the same number on every machine that built the same
		 source, so two dumps that disagree here have a build problem, not a game problem. */
	fprintf( fp, "Simulation trig fingerprint 0x%8.8X\n\n",
		SimulationMathCrc::calculateSimulationTrig() );

	fprintf( fp, "CRCs of frame %d:\n", crcFrame );
	for( std::map<Int, UnsignedInt>::const_iterator crcIt = compared.begin();
			 crcIt != compared.end(); ++crcIt )
	{
		Player *player = ThePlayerList->getNthPlayer( crcIt->first );
		AsciiString name;
		if( player )
			name.translate( player->getPlayerDisplayName() );
		fprintf( fp, "  player %d (%s) CRC 0x%8.8X\n", crcIt->first, name.str(), crcIt->second );
	}

	const CRCSnapshot *snap = m_crcSnapshots.getSlot( slot );
	if( snap == NULL )
	{
		fprintf( fp, "\nNo CRC snapshot was retained for this frame.\n" );
		fclose( fp );
		// the launcher finds the log of this match by this line, so it is written either way
		DEBUG_LOG(( "Mismatch on frame %d (no snapshot) - wrote %s\n", m_frame, fname.str() ));
		return;
	}

	fprintf( fp, "\nDiverging frame is %d (world CRC 0x%8.8X, logic random seed CRC 0x%8.8X, %d objects)\n",
		snap->m_frame, snap->m_totalCRC, snap->m_randomSeed, snap->m_objects.size() );
	if( !slotFromCRC )
		fprintf( fp, "Frame %d is no longer retained, so this is the newest one; compare it with the same frame in the other dump.\n", crcFrame );

	// the parts getCRC folds in, in its order (CRCSection): the first line that differs between two
	// dumps is the part that diverged, and when it is not the objects the table below will agree
	static const char *const sectionNames[ CRC_SECTION_COUNT ] =
	{
		"objects",
		"partition (logic random seed, shroud)",
		"players (battle plans, skill points, science points, money)",
		"AI (pathfinder, AI data, AI groups)",
		"scripts",
	};
	fprintf( fp, "World CRC at the end of each part:\n" );
	for( Int s = 0; s < CRC_SECTION_COUNT; ++s )
		fprintf( fp, "  0x%8.8X after %s\n", snap->m_sectionCRC[s], sectionNames[s] );

	fprintf( fp, "\nPlayers on that frame:\n%7s %12s %12s %15s  %s\n", "player", "money", "skillPoints", "sciencePoints", "name" );
	for( size_t i = 0; i < snap->m_players.size(); ++i )
	{
		const CRCPlayerEntry &p = snap->m_players[i];
		Player *player = ThePlayerList->getNthPlayer( (Int)i );
		AsciiString name;
		if( player )
			name.translate( player->getPlayerDisplayName() );
		fprintf( fp, "%7d %12u %12d %15d  %s\n", (Int)i, p.m_money, p.m_skillPoints, p.m_sciencePurchasePoints, name.str() );
	}
	fprintf( fp, "\n" );

	/* What the machine was told to do between the frame before and this one (CRCSnapshot::m_commands).
		 Same lines in both dumps and a different world: the same orders ran differently.  A line that
		 differs: the machines were given different orders. */
	fprintf( fp, "Commands executed since the frame before (digest 0x%8.8X):\n%7s %7s %6s %10s  %s\n",
		commandDigest( snap ), "frame", "player", "count", "argHash", "command" );
	for( size_t i = 0; i < snap->m_commands.size(); ++i )
	{
		const CRCCommandEntry &c = snap->m_commands[i];
		fprintf( fp, "%7u %7d %6u 0x%8.8X  %s\n", c.m_frame, c.m_player, c.m_count, c.m_argHash,
			GameMessage::getCommandTypeAsAsciiString( (GameMessage::Type)c.m_type ).str() );
	}
	fprintf( fp, "\n" );

	fprintf( fp, "Diff this section against another player's file; the first differing running CRC is the object that diverged.\n\n" );
	fprintf( fp, "%6s %8s %10s %12s %12s %12s %10s  %s\n",
		"index", "objectID", "runningCRC", "x", "y", "z", "health", "template" );

	for( size_t i = 0; i < snap->m_objects.size(); ++i )
	{
		const CRCObjectEntry &e = snap->m_objects[i];
		Object *obj = findObjectByID( (ObjectID)e.m_id );
		const char *templateName = obj ? obj->getTemplate()->getName().str() : "<destroyed since>";
		fprintf( fp, "%6d %8d 0x%8.8X %12.4f %12.4f %12.4f %10.3f  %s\n",
			i, e.m_id, e.m_runningCRC, e.m_x, e.m_y, e.m_z, e.m_health, templateName );
	}

	fprintf( fp, "\nOther retained CRC frames:\n" );
	for( Int n = 0; n < m_crcSnapshots.getNumSnapshots(); ++n )
	{
		const CRCSnapshot *other = m_crcSnapshots.getSlot( m_crcSnapshots.getNthNewestSlot( n ) );
		if( other == NULL || other == snap )
			continue;
		fprintf( fp, "  frame %d: world CRC 0x%8.8X, %d objects, %d command runs before it, digest 0x%8.8X\n",
			other->m_frame, other->m_totalCRC, other->m_objects.size(), other->m_commands.size(), commandDigest( other ) );
	}

	fclose( fp );

	DEBUG_LOG(( "Mismatch on frame %d (diverging frame %d) - wrote %s\n", m_frame, snap->m_frame, fname.str() ));
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Bool GameLogic::isIntroMoviePlaying()
{
	/// @todo remove this hack
	return m_startNewGame && TheDisplay->isMoviePlaying();
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void GameLogic::selectObject(Object *obj, Bool createNewSelection, PlayerMaskType playerMask, Bool affectClient)
{
	if (!obj) 
	{
		return;
	}

	if (!obj->isMassSelectable() && !createNewSelection) 
	{
		DEBUG_LOG(("GameLogic::selectObject() - Object attempted to be added to selection, but isn't mass-selectable.\n"));
		return;
	}

	// (2026-11-25, the 64 player version) only the game's player slots: "all players" was EA's 16 bits, and is them still
	playerMask &= ThePlayerList->getPlayerSlotMask();
	while( playerMask ) 
	{
		Player *player = ThePlayerList->getEachPlayerFromMask(playerMask);
		if( !player ) 
		{
			return;
		}

		AIGroup *group = NULL;
		CRCGEN_LOG(( "Creating AIGroup in GameLogic::selectObject()\n" ));
		group = TheAI->createGroup();
		group->add(obj);

		// add all selected agents to the AI group
		if (createNewSelection)	
		{
			player->setCurrentlySelectedAIGroup(group);
		} 
		else 
		{
			player->addAIGroupToCurrentSelection(group);
		}

		TheAI->destroyGroup(group);

		if( affectClient ) 
		{
			Drawable *draw = obj->getDrawable();
			if( draw ) 
			{
				TheInGameUI->selectDrawable(draw);
			}
		}
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void GameLogic::deselectObject(Object *obj, PlayerMaskType playerMask, Bool affectClient)
{
	if (!obj) {
		return;
	}

	// (the 64 player version) only the game's player slots: "all players" was EA's 16 bits, and is them still
	playerMask &= ThePlayerList->getPlayerSlotMask();
	/* (G180) What dies is taken out of every player's selection, sixty-four of them, and each made a group, filled it from his
		 selection, took the dead from it, made it his selection again and told the interface to let the picture go: for a player
		 with nothing selected - every computer player - a group's number is all that came of it.  And the interface is told once. */
	Bool tellInterface = FALSE;
	while (playerMask) {
		Player *player = ThePlayerList->getEachPlayerFromMask(playerMask);
		if (!player) {
			break;
		}
		if( player->hasNothingSelected() && !TheReplayTraceOn )
		{
			TheAI->getNextGroupID();
			tellInterface = TRUE;
			continue;
		}

		AIGroup *group = NULL;
		CRCGEN_LOG(( "Removing a unit from a selected group in GameLogic::deselectObject()\n" ));
		group = TheAI->createGroup();
		player->getCurrentSelectionAsAIGroup(group);
		
		Bool deleted = FALSE;
		Bool actuallyRemoved = FALSE;
		
		if (group) {
			deleted = group->remove(obj);
			actuallyRemoved = TRUE;
		}
		
		if (actuallyRemoved) {
			// Set this to be the currently selected group.
			if (!deleted) {
				player->setCurrentlySelectedAIGroup(group);
				// Then, cleanup the group.
				TheAI->destroyGroup(group);
			} else {
				// NULL will clear the group.
				player->setCurrentlySelectedAIGroup(NULL);
			}

			tellInterface = TRUE;
		}
	}
	if (tellInterface && affectClient) {
		Drawable *draw = obj->getDrawable();
		if (draw) {
			TheInGameUI->deselectDrawable(draw);
		}
	}
}

// ------------------------------------------------------------------------------------------------
inline void GameLogic::validateSleepyUpdate() const
{
// pretty slow, so do only for DEBUG for now. turn on if you suspect wonkiness.
#if defined(_DEBUG) && defined(DEBUG_CRASHING)	// it only asserts
	#define SLEEPY_DEBUG
#endif
#ifdef SLEEPY_DEBUG
	int sz = m_sleepyUpdates.size();
	if (sz == 0)
		return;

	int i;
	//DEBUG_LOG(("\n\n"));
	//for (i = 0; i < sz; ++i)
	//{
	//	DEBUG_LOG(("u %04d: %08lx %08lx\n",i,m_sleepyUpdates[i].module,m_sleepyUpdates[i].module->friend_getNextCallFrame()));
	//}
	for (i = 0; i < sz; ++i)
	{
		DEBUG_ASSERTCRASH(sleepyIndexOf(m_sleepyUpdates[i].module) == i, ("index mismatch: expected %d, got %d\n",i,sleepyIndexOf(m_sleepyUpdates[i].module)));
		DEBUG_ASSERTCRASH(m_sleepyUpdates[i].priority == m_sleepyUpdates[i].module->friend_getPriority(), ("sleepy priority copy is stale at %d\n",i));
		UnsignedInt pri = m_sleepyUpdates[i].priority;
		if (i > 0)
		{
			Int i0 = (i+1)/2-1;
			UnsignedInt pri0 = m_sleepyUpdates[i0].priority;
			DEBUG_ASSERTCRASH(pri >= pri0, ("sleepyUpdates are munged (0)"));
		}
		Int i1 = 2*(i+1)-1;
		Int i2 = 2*(i+1);
		if (i1 < sz)
		{
			UnsignedInt pri1 = m_sleepyUpdates[i1].priority;
			DEBUG_ASSERTCRASH(pri <= pri1, ("sleepyUpdates are munged (1)"));
		}
		if (i2 < sz)
		{
			UnsignedInt pri2 = m_sleepyUpdates[i2].priority;
			DEBUG_ASSERTCRASH(pri <= pri2, ("sleepyUpdates are munged (2)"));
		}
	}
#endif
}

// ------------------------------------------------------------------------------------------------
/** (G59) A module going on the heap gets a slot in the table of heap indices, unless it holds one: a
	* free one if there is one, else a new one at the end.  Which slot it gets decides nothing. */
inline void GameLogic::takeSleepySlot( SleepyEntry &e )
{
	Int slot = e.module->friend_getSleepySlot();
	if( slot < 0 )
	{
		if( !m_sleepyFreeSlots.empty() )
		{
			slot = m_sleepyFreeSlots.back();
			m_sleepyFreeSlots.pop_back();
		}
		else
		{
			slot = (Int)m_sleepyIndexOfSlot.size();
			m_sleepyIndexOfSlot.push_back( -1 );
		}
		e.module->friend_setSleepySlot( slot );
	}
	e.slot = slot;
}

// ------------------------------------------------------------------------------------------------
/** (G59) A module leaving the heap gives its slot back. */
inline void GameLogic::releaseSleepySlot( UpdateModulePtr u )
{
	const Int slot = u->friend_getSleepySlot();
	if( slot >= 0 )
	{
		m_sleepyIndexOfSlot[ slot ] = -1;
		m_sleepyFreeSlots.push_back( slot );
		u->friend_setSleepySlot( -1 );
	}
}

// ------------------------------------------------------------------------------------------------
/** (G59) Every module off the heap and every slot free, as setting each one's index to -1 and
	* clearing the heap did. */
void GameLogic::clearSleepyUpdates()
{
	for (std::vector<SleepyEntry>::iterator it = m_sleepyUpdates.begin(); it != m_sleepyUpdates.end(); ++it)
	{
		it->module->friend_setSleepySlot(-1);
	}
	m_sleepyUpdates.clear();
	m_sleepyIndexOfSlot.clear();
	m_sleepyFreeSlots.clear();

	// (G128) and the schedule, whichever of the two is in use
	for( std::vector<ScheduleSlot>::iterator slot = m_scheduleSlots.begin(); slot != m_scheduleSlots.end(); ++slot )
	{
		if( slot->module != NULL )
			slot->module->friend_setSleepySlot( -1 );
	}
	m_scheduleSlots.clear();
	m_scheduleNow.clear();
	m_scheduleLate.clear();
	m_scheduleNext.clear();
	m_scheduleDue.clear();
	m_scheduleNodes.clear();
	m_scheduleFreeNode = m_scheduleFar = -1;
	for( Int bucket = 0; bucket < SCHEDULE_FRAMES; ++bucket )
		m_scheduleHead[ bucket ] = -1;
	m_scheduleSweeping = FALSE;
	m_scheduleAt = 0;
	m_scheduleStatusFrom = m_scheduleStatusTo = -1;
	m_schedulePhysicsFrom = m_schedulePhysicsTo = -1;		// (G139)
	m_schedulePhysicsDone = FALSE;
	m_steerLater.clear();		// (G171)
	m_scheduleLeft.clear();		// (G176)
	m_scheduleLeftAt = 0;
	m_scheduleNormalFrom = -1;
	m_scheduleAloneFrom = m_scheduleAloneTo = -1;		// (G141)
	m_scheduleFrame = m_frame;
	m_scheduleOn = wantSchedule();
	m_lookers.clear();
	m_lookWants.clear();
	m_lookedFrame = 0xffffffffu;		// (G148) a game just begun or loaded looks as its first tick begins
}

// ------------------------------------------------------------------------------------------------
/* (G128, rules generation 40) The update schedule: GameLogic.h, over ScheduleSlot, says what and why.  Beside the heap, which
	 stays for a match of older rules.  Every module due on a frame runs on it, in the order of its key; how it came to be
	 queued - this frame, a minute ago, by a load - decides nothing.  A module put off (setWakeFrame to a later frame, a unit
	 under fire a dozen times a second) keeps the entry it has, and is queued again when that comes up; only one brought
	 forward gets a new entry, and the ticket of the old one is no longer good. */
// ------------------------------------------------------------------------------------------------
Bool GameLogic::wantSchedule( void ) const
{
	return getRulesGeneration() >= RULES_GENERATION_G128;
}

/** The kind of a module as a number for the order: a hash of its class's name, so it is the same in every run of the game. */
static UnsignedInt scheduleRankOf( NameKeyType name )
{
	static std::vector< UnsignedInt > s_ranks;		// by the name key, 0 not worked out yet
	const size_t index = (size_t)name;
	if( index >= s_ranks.size() )
		s_ranks.resize( index + 256, 0 );
	if( s_ranks[ index ] == 0 )
	{
		UnsignedInt hash = 2166136261u;
		for( const char *c = TheNameKeyGenerator->keyToName( name ).str(); c != NULL && *c; ++c )
			hash = ( hash ^ (UnsignedByte)*c ) * 16777619u;
		s_ranks[ index ] = 1 + ( ( hash ^ ( hash >> 14 ) ^ ( hash >> 28 ) ) & 0x3FFF ) % 0x3FFE;		// 1 .. 0x3FFE, 14 bits
	}
	return s_ranks[ index ];
}

/** phase (2 bits), kind (14), object ID (32), place in the object (16).  The AIs and the movement are a phase each of their
	* own, by the object's ID alone. */
UnsignedInt64 GameLogic::scheduleKeyOf( UpdateModulePtr u, Int moduleIndex ) const
{
	const Object *obj = u->friend_getObject();
	if( moduleIndex < 0 )
	{
		moduleIndex = 0;
		for( BehaviorModule **b = obj->getBehaviorModules(); *b; ++b, ++moduleIndex )
			if( (UpdateModulePtr)( (*b)->getUpdate() ) == u )
				break;
	}
	const UnsignedInt phase = u->friend_getPriority() & 3;
	const UnsignedInt rank = ( phase == PHASE_INITIAL || phase == PHASE_PHYSICS ) ? 0 : scheduleRankOf( u->getModuleNameKey() );
	return ( (UnsignedInt64)phase << 62 ) | ( (UnsignedInt64)rank << 48 ) |
		( (UnsignedInt64)(UnsignedInt)obj->getID() << 16 ) | (UnsignedInt64)( moduleIndex & 0xFFFF );
}

static inline Bool scheduleBefore( const ScheduleEntry &a, const ScheduleEntry &b )
{
	return a.key < b.key;
}
static inline Bool scheduleAfter( const ScheduleEntry &a, const ScheduleEntry &b )
{
	return a.key > b.key;		// for the late ones' heap, the first in the order on its top
}

void GameLogic::addScheduleNode( const ScheduleEntry &entry, UnsignedInt frame )
{
	Int at = m_scheduleFreeNode;
	if( at >= 0 )
		m_scheduleFreeNode = m_scheduleNodes[ at ].next;
	else
	{
		at = (Int)m_scheduleNodes.size();
		m_scheduleNodes.resize( at + 1 );
	}
	ScheduleNode &node = m_scheduleNodes[ at ];
	node.entry = entry;
	node.frame = frame;
	const UnsignedInt next = m_scheduleSweeping ? m_scheduleFrame + 1 : m_scheduleFrame;
	Int &head = ( frame - next < (UnsignedInt)SCHEDULE_FRAMES ) ? m_scheduleHead[ frame & ( SCHEDULE_FRAMES - 1 ) ] : m_scheduleFar;
	node.next = head;
	head = at;
}

/** An entry for the slot's module at a frame, in place of the one it has.  fromSweep: it has just run, in the order. */
void GameLogic::queueScheduled( Int slot, UnsignedInt when, Bool fromSweep )
{
	ScheduleSlot &s = m_scheduleSlots[ slot ];
	ScheduleEntry entry;
	entry.key = s.key;
	entry.slot = slot;
	entry.ticket = ++s.ticket;
	entry.module = s.module;
	if( when >= (UnsignedInt)UPDATE_SLEEP_FOREVER )
	{
		s.at = SCHEDULE_NONE;
		return;
	}
	if( m_scheduleSweeping && when <= m_scheduleFrame )
	{
		// due on the frame being swept: a new object's modules
		s.at = m_scheduleFrame;
		m_scheduleLate.push_back( entry );
		std::push_heap( m_scheduleLate.begin(), m_scheduleLate.end(), scheduleAfter );
		return;
	}
	const UnsignedInt next = m_scheduleSweeping ? m_scheduleFrame + 1 : m_scheduleFrame;
	if( when < next )
		when = next;
	s.at = when;
	if( fromSweep && when == next && ( m_scheduleNext.empty() || m_scheduleNext.back().key < entry.key ) )
		m_scheduleNext.push_back( entry );		// most of them: every frame, in order as they are
	else
		addScheduleNode( entry, when );
}

void GameLogic::schedule( UpdateModulePtr u, Int moduleIndex )
{
	SleepyEntry e = { 0, -1, u };
	takeSleepySlot( e );
	m_sleepyIndexOfSlot[ e.slot ] = 0;		// on the schedule
	if( (Int)m_scheduleSlots.size() <= e.slot )
	{
		const ScheduleSlot none = { 0, NULL, 0, SCHEDULE_NONE };
		m_scheduleSlots.resize( m_sleepyIndexOfSlot.size(), none );
	}
	ScheduleSlot &s = m_scheduleSlots[ e.slot ];
	s.module = u;
	// its phase as the whole module gives it: a wake frame set in a base class's constructor holds the base's
	u->friend_setNextCallFrame( u->friend_getNextCallFrame() );
	s.key = scheduleKeyOf( u, moduleIndex );
	queueScheduled( e.slot, u->friend_getNextCallFrame(), FALSE );
}

void GameLogic::unschedule( UpdateModulePtr u )
{
	const Int slot = u->friend_getSleepySlot();
	if( slot < 0 )
		return;
	ScheduleSlot &s = m_scheduleSlots[ slot ];
	++s.ticket;			// what is queued for it is passed over
	s.module = NULL;
	s.at = SCHEDULE_NONE;
	releaseSleepySlot( u );
}

/** Heap or schedule, as the rules of this frame say.  Whatever is queued goes over, each module by the frame it is due. */
void GameLogic::chooseSchedule( void )
{
	const Bool want = wantSchedule();
	if( want == m_scheduleOn && !( want && m_scheduleFrame > m_frame ) )
		return;		// (the second: the frame counter was set back under the schedule, which nothing does - laid out again if it ever is)
	std::vector< UpdateModulePtr > modules;
	for( Object *obj = m_objList; obj; obj = obj->getNextObject() )
	{
		for( BehaviorModule **b = obj->getBehaviorModules(); *b; ++b )
		{
			UpdateModulePtr u = (UpdateModulePtr)( (*b)->getUpdate() );
			if( u != NULL && u->friend_getSleepySlot() >= 0 )
				modules.push_back( u );
		}
	}
	clearSleepyUpdates();		// and m_scheduleOn is what the rules want
	for( std::vector< UpdateModulePtr >::iterator it = modules.begin(); it != modules.end(); ++it )
		pushSleepyUpdate( *it );
	DEBUG_LOG(( "SCHEDULE: frame %u, the update modules on the %s, %d of them\n", m_frame, m_scheduleOn ? "schedule" : "sleepy heap",
		(Int)modules.size() ));
}

/** The frame's list: those that ran on the frame before and run on every frame, in order already, and those that slept till now. */
void GameLogic::beginScheduledSweep( UnsignedInt now )
{
	m_scheduleDue.clear();
	for( UnsignedInt frame = m_scheduleFrame; frame <= now; ++frame )
	{
		if( ( frame & ( SCHEDULE_FAR_EVERY - 1 ) ) == 0 && m_scheduleFar >= 0 )
		{
			// those far off that are far off no longer
			Int at = m_scheduleFar;
			m_scheduleFar = -1;
			while( at >= 0 )
			{
				ScheduleNode &node = m_scheduleNodes[ at ];
				const Int next = node.next;
				Int &head = ( node.frame < frame + SCHEDULE_FRAMES ) ? m_scheduleHead[ node.frame & ( SCHEDULE_FRAMES - 1 ) ] : m_scheduleFar;
				node.next = head;
				head = at;
				at = next;
			}
		}
		Int &head = m_scheduleHead[ frame & ( SCHEDULE_FRAMES - 1 ) ];
		while( head >= 0 )
		{
			ScheduleNode &node = m_scheduleNodes[ head ];
			const Int next = node.next;
			if( m_scheduleSlots[ node.entry.slot ].ticket == node.entry.ticket )
				m_scheduleDue.push_back( node.entry );
			node.next = m_scheduleFreeNode;
			m_scheduleFreeNode = head;
			head = next;
		}
	}
	std::sort( m_scheduleDue.begin(), m_scheduleDue.end(), scheduleBefore );
	m_scheduleMerged.resize( m_scheduleDue.size() + m_scheduleNext.size() );
	std::merge( m_scheduleDue.begin(), m_scheduleDue.end(), m_scheduleNext.begin(), m_scheduleNext.end(),
		m_scheduleMerged.begin(), scheduleBefore );
	m_scheduleNow.swap( m_scheduleMerged );
	m_scheduleNext.clear();
	m_scheduleLate.clear();
	m_scheduleAt = 0;
	m_scheduleFrame = now;
	m_scheduleSweeping = TRUE;

	// where the weapons' status modules lie in it: one kind, so one stretch
	m_scheduleStatusFrom = m_scheduleStatusTo = -1;
	// (G139) and where the physics phase does: the plain bodies of it go on the helpers, however few they are
	m_schedulePhysicsFrom = m_schedulePhysicsTo = -1;
	m_schedulePhysicsDone = FALSE;
	m_steerLater.clear();		// (G171) empty but for a tick without any body
	m_scheduleLeft.clear();		// (G176)
	m_scheduleLeftAt = 0;
	m_scheduleAloneFrom = m_scheduleAloneTo = -1;		// (G141)
	const ScheduleEntry normal = { (UnsignedInt64)PHASE_NORMAL << 62, 0, 0, NULL };
	m_scheduleNormalFrom = (Int)( std::lower_bound( m_scheduleNow.begin(), m_scheduleNow.end(), normal, scheduleBefore ) - m_scheduleNow.begin() );
	if( getRulesGeneration() >= RULES_GENERATION_G139 )
	{
		const ScheduleEntry from = { (UnsignedInt64)PHASE_PHYSICS << 62, 0, 0, NULL };
		m_schedulePhysicsFrom = (Int)( std::lower_bound( m_scheduleNow.begin(), m_scheduleNow.end(), from, scheduleBefore ) - m_scheduleNow.begin() );
		m_schedulePhysicsTo = m_scheduleNormalFrom;
		if( m_schedulePhysicsTo <= m_schedulePhysicsFrom )
			m_schedulePhysicsFrom = m_schedulePhysicsTo = -1;
	}
	if( !TheReplayTraceOn )		// the trace names every module as it runs
	{
		static const UnsignedInt s_statusRank = scheduleRankOf( NAMEKEY( "ObjectWeaponStatusHelper" ) );
		ScheduleEntry from = { ( (UnsignedInt64)PHASE_FINAL << 62 ) | ( (UnsignedInt64)s_statusRank << 48 ), 0, 0, NULL };
		ScheduleEntry to = { from.key + ( (UnsignedInt64)1 << 48 ), 0, 0, NULL };
		m_scheduleStatusFrom = (Int)( std::lower_bound( m_scheduleNow.begin(), m_scheduleNow.end(), from, scheduleBefore ) - m_scheduleNow.begin() );
		m_scheduleStatusTo = (Int)( std::lower_bound( m_scheduleNow.begin(), m_scheduleNow.end(), to, scheduleBefore ) - m_scheduleNow.begin() );
		if( m_scheduleStatusTo <= m_scheduleStatusFrom )
			m_scheduleStatusFrom = m_scheduleStatusTo = -1;
	}
}

/* (G131, exact) The modules ahead are known, so what they will read is asked for before their turn, a stage at a time, each
	 stage when the lines it finds its own addresses in are there: the slot, the module's block, its object, what hangs on the
	 object, what hangs on that.  An AI's update is some four microseconds and reads a hundred lines, the others' a few tenths
	 and a dozen; a line from the far memory is a tenth of a microsecond, and sixteen can be on their way at once.
	 Hints only: a module that is gone by then is told by its ticket, and nothing here changes anything.  "87:1" is the look
	 ahead G128 had (the module's first lines and its object's), "87:0" none. */
UnsignedInt TheLookAheadParts = LOOK_PARTS_DEFAULT;		// Object.h

static inline void askForLines( const void *at, Int bytes )
{
	for( const char *line = (const char *)at, *end = line + bytes; line < end; line += 64 )
		GL_PREFETCH( line );
}

static inline void askForPlace( const Object *obj )
{
	TheTerrainLogic->prefetchGround( obj->getPosition() );
	const void *cell = TheAI->pathfinder()->peekGroundCell( obj->getPosition() );
	GL_PREFETCH( cell );
}

static inline void askForDrawable( const Drawable *draw )
{
	// its transform, the flags of its place in the draw, its stealth look, its model condition, its pending work
	const char *at = (const char *)draw;
	GL_PREFETCH( at );
	GL_PREFETCH( at + 64 );
	GL_PREFETCH( at + 128 );
	GL_PREFETCH( at + 384 );
	GL_PREFETCH( at + 512 );
	GL_PREFETCH( at + 640 );
}

void GameLogic::lookAheadInSchedule( Int count ) const
{
	static Int s_how = -1;
	if( s_how < 0 )
	{
		std::vector< UnsignedInt > values;
		s_how = ( GameLogic_autoTestCode( 87, &values ) && !values.empty() && values.back() <= 1 ) ? (Int)values.back() : 2;
		if( !values.empty() && values.back() >= 4 )		// "87:N": which parts of a unit are asked for (Object.h)
			TheLookAheadParts = values.back();
	}
	if( s_how == 0 )
		return;
	enum { SLOT = 40, BLOCK = 18, OBJECT = 11, SATELLITES = 5 };		// for the many small ones
	enum { AI_BLOCK = 7, AI_OBJECT = 5, AI_SATELLITES = 3, AI_THOUGHTS = 1 };		// for the AIs
	const ScheduleEntry *now = &m_scheduleNow[ m_scheduleAt ];
	const Int left = count - m_scheduleAt;

	/* (G176, exact) After the physics the helpers make most of the small updates (runAloneOnHelpers), and the sweep jumps from one that
		 they left to the next: what lay so and so many entries further on was nearly always one that was done already, and the one
		 that came next was asked for by nobody.  So it is the ones that are left that are counted. */
	if( !m_scheduleLeft.empty() )
	{
		const Int all = (Int)m_scheduleLeft.size();
		while( m_scheduleLeftAt < all && m_scheduleLeft[ m_scheduleLeftAt ] < m_scheduleAt )
			++m_scheduleLeftAt;
		if( m_scheduleLeftAt + BLOCK < all )
		{
			const ScheduleEntry &ahead = m_scheduleNow[ m_scheduleLeft[ m_scheduleLeftAt + BLOCK ] ];
			GL_PREFETCH( &m_scheduleSlots[ ahead.slot ] );
			askForLines( ahead.module, 192 );
		}
		if( m_scheduleLeftAt + OBJECT < all )
		{
			const ScheduleEntry &ahead = m_scheduleNow[ m_scheduleLeft[ m_scheduleLeftAt + OBJECT ] ];
			if( stillScheduled( ahead ) )
				ahead.module->friend_getObject()->prefetchForUpdate();
		}
		return;
	}

	if( left > SLOT )
		GL_PREFETCH( &m_scheduleSlots[ now[ SLOT ].slot ] );
	if( s_how == 1 )
	{
		if( left > 12 )
			askForLines( now[ 12 ].module, 192 );
		if( left > 6 && stillScheduled( now[ 6 ] ) )
			now[ 6 ].module->friend_getObject()->prefetchForUpdate();
		return;
	}

	if( left > BLOCK && ( now[ BLOCK ].key >> 62 ) != PHASE_INITIAL )
		askForLines( now[ BLOCK ].module, 192 );
	if( left > OBJECT )
	{
		const UnsignedInt phase = (UnsignedInt)( now[ OBJECT ].key >> 62 );
		if( phase != PHASE_INITIAL && stillScheduled( now[ OBJECT ] ) )
		{
			if( phase == PHASE_PHYSICS )
				now[ OBJECT ].module->friend_getObject()->prefetchForMove();
			else
				now[ OBJECT ].module->friend_getObject()->prefetchForUpdate();
		}
	}
	if( left > SATELLITES && ( now[ SATELLITES ].key >> 62 ) == PHASE_PHYSICS && stillScheduled( now[ SATELLITES ] ) )
	{
		const Object *obj = now[ SATELLITES ].module->friend_getObject();
		askForLines( obj->friend_getConstPartitionData(), 192 );
		askForDrawable( obj->getDrawable() );
		askForPlace( obj );
	}

	if( ( now[ 0 ].key >> 62 ) != PHASE_INITIAL )
		return;		// the AIs come first
	if( left > AI_BLOCK && ( now[ AI_BLOCK ].key >> 62 ) == PHASE_INITIAL )
		AIUpdateInterface::prefetchBlock( (const AIUpdateInterface *)now[ AI_BLOCK ].module );
	if( left > AI_OBJECT && ( now[ AI_OBJECT ].key >> 62 ) == PHASE_INITIAL && stillScheduled( now[ AI_OBJECT ] ) )
		now[ AI_OBJECT ].module->friend_getObject()->prefetchForMove();
	if( left > AI_SATELLITES && ( now[ AI_SATELLITES ].key >> 62 ) == PHASE_INITIAL && stillScheduled( now[ AI_SATELLITES ] ) )
	{
		const Object *obj = now[ AI_SATELLITES ].module->friend_getObject();
		obj->prefetchSatellites();
		if( obj->getAI() != NULL )
			obj->getAI()->prefetchSatellites();
		/* (G167) what it is drawn with and the ground under it were asked for its step, which the helper that moves it makes now (G163):
			 ten lines of some fifty */
		if( TheLookAheadParts & LOOK_PLACE )
		{
			askForDrawable( obj->getDrawable() );
			askForPlace( obj );
		}
	}
	if( left > AI_THOUGHTS && ( now[ AI_THOUGHTS ].key >> 62 ) == PHASE_INITIAL && stillScheduled( now[ AI_THOUGHTS ] ) )
	{
		const Object *obj = now[ AI_THOUGHTS ].module->friend_getObject();
		if( obj->getAI() != NULL )
			obj->getAI()->prefetchThoughts();
	}
}

/// (G176) what is left of the frame's list for the logic thread, as the normal phase begins
void GameLogic::noteScheduleLeft( void )
{
	m_scheduleLeft.clear();
	m_scheduleLeftAt = 0;
	if( m_scheduleAloneFrom < 0 )
		return;
	const Int count = (Int)m_scheduleNow.size();
	for( Int i = m_scheduleAt; i < count; ++i )
	{
		if( i >= m_scheduleAloneFrom && i < m_scheduleAloneTo && m_scheduleAloneWhen[ i - m_scheduleAloneFrom ] != 0 )
			continue;
		if( i >= m_scheduleStatusFrom && i < m_scheduleStatusTo )
			continue;		// runScheduledWeaponStatus has them all
		m_scheduleLeft.push_back( i );
	}
}

UpdateModulePtr GameLogic::nextScheduled( UnsignedInt now )
{
	const Int count = (Int)m_scheduleNow.size();
	for( ;; )
	{
		// (G139) the physics phase: at its first entry the helpers take the plain bodies of all of it, and each entry after that
		// is only seen to, but for those they left
		if( m_scheduleAt < m_schedulePhysicsTo && m_scheduleAt >= m_schedulePhysicsFrom
				&& ( m_schedulePhysicsDone || m_scheduleLate.empty() || m_scheduleNow[ m_scheduleAt ].key < m_scheduleLate.front().key ) )
		{
			if( !m_schedulePhysicsDone )
				runPhysicsOnHelpers( now );
			seeToPhysicsLeft( now );
		}
		if( m_scheduleAt == m_scheduleNormalFrom )
		{
			m_scheduleNormalFrom = -1;
			ThePartitionManager->answerQueriesLate();		// (G140) the units stand where they will
			if( getRulesGeneration() >= RULES_GENERATION_G141 )
			{
				runAloneOnHelpers( now );
				noteScheduleLeft();
			}
		}
		if( m_scheduleAt < m_scheduleAloneTo && m_scheduleAt >= m_scheduleAloneFrom )
			seeToAloneDone( now );
		if( m_scheduleAt == m_scheduleStatusFrom && ( m_scheduleLate.empty() || m_scheduleNow[ m_scheduleAt ].key < m_scheduleLate.front().key ) )
			runScheduledWeaponStatus( now );

		ScheduleEntry entry;
		if( !m_scheduleLate.empty() && ( m_scheduleAt >= count || m_scheduleLate.front().key < m_scheduleNow[ m_scheduleAt ].key ) )
		{
			std::pop_heap( m_scheduleLate.begin(), m_scheduleLate.end(), scheduleAfter );
			entry = m_scheduleLate.back();
			m_scheduleLate.pop_back();
		}
		else if( m_scheduleAt < count )
		{
			lookAheadInSchedule( count );
			entry = m_scheduleNow[ m_scheduleAt++ ];
		}
		else
			return NULL;

		ScheduleSlot &s = m_scheduleSlots[ entry.slot ];
		if( s.ticket != entry.ticket || s.module == NULL )
			continue;		// brought forward since, or its object is gone
		s.at = SCHEDULE_NONE;
		const UnsignedInt due = s.module->friend_getNextCallFrame();
		if( due > now )
		{
			queueScheduled( entry.slot, due, FALSE );		// put off since
			continue;
		}
		return s.module;
	}
}

void GameLogic::endScheduledSweep( UnsignedInt now )
{
#ifdef DEBUG_LOGGING
	// logging only: what the schedule carries, every 900 frames
	static UnsignedInt s_told = 0;
	static UnsignedInt s_sweeps = 0, s_listed = 0, s_everyFrame = 0;
	if( now < s_told )
		s_told = 0;
	++s_sweeps;
	s_listed += (UnsignedInt)m_scheduleNow.size();
	s_everyFrame += (UnsignedInt)m_scheduleNext.size();
	if( now >= s_told + 900 )
	{
		DEBUG_LOG(( "SCHEDULE frame %u: %u entries a tick, %u of them queued for the next tick as they ran; %d modules, %d nodes\n", now,
			s_listed / s_sweeps, s_everyFrame / s_sweeps, (Int)m_scheduleSlots.size() - (Int)m_sleepyFreeSlots.size(), (Int)m_scheduleNodes.size() ));
		s_told = now;
		s_sweeps = s_listed = s_everyFrame = 0;
	}
#endif
	m_scheduleSweeping = FALSE;
	m_scheduleFrame = now + 1;
	m_scheduleNow.clear();
	m_scheduleAt = 0;
	m_scheduleLeft.clear();		// (G176)
}

// ------------------------------------------------------------------------------------------------
void GameLogic::eraseSleepyUpdate(Int i)
{
	USE_PERF_TIMER(SleepyMaintenance)

	DEBUG_ASSERTCRASH(i >= 0 && i < m_sleepyUpdates.size(), ("bad sleepy idx"));

	// swap with the final item, toss the final item, then rebalance
	releaseSleepySlot(m_sleepyUpdates[i].module);

	Int final = m_sleepyUpdates.size() - 1;
	if (i < final)
	{
		m_sleepyUpdates[i] = m_sleepyUpdates[final];
		m_sleepyIndexOfSlot[m_sleepyUpdates[i].slot] = i;
		m_sleepyUpdates.pop_back();
		rebalanceSleepyUpdate(i);
	}
	else
	{
		m_sleepyUpdates.pop_back();
	}
}

// ------------------------------------------------------------------------------------------------
inline Bool isLowerPriority(const SleepyEntry& a, const SleepyEntry& b)
{
	// return true iff a is lower pri than b.
	// remember: lower ordinal value means higher priority.
	// therefore, higher ordinal value means lower priority.
	return a.priority > b.priority;
}

// ------------------------------------------------------------------------------------------------
Int GameLogic::rebalanceParentSleepyUpdate(Int i)
{
	USE_PERF_TIMER(SleepyMaintenance)

	DEBUG_ASSERTCRASH(i >= 0 && i < m_sleepyUpdates.size(), ("bad sleepy idx"));

	Int parent = ((i+1)>>1)-1;
	while (parent >= 0 && isLowerPriority(m_sleepyUpdates[parent], m_sleepyUpdates[i]))
	{
		SleepyEntry a = m_sleepyUpdates[parent];
		SleepyEntry b = m_sleepyUpdates[i];

		m_sleepyUpdates[i] = a;
		m_sleepyUpdates[parent] = b;

		m_sleepyIndexOfSlot[a.slot] = i;
		m_sleepyIndexOfSlot[b.slot] = parent;

		i = parent;
		parent = ((parent+1)>>1)-1;
	}

	return i;
}

// ------------------------------------------------------------------------------------------------
Int GameLogic::rebalanceChildSleepyUpdate(Int i)
{
	USE_PERF_TIMER(SleepyMaintenance)

	DEBUG_ASSERTCRASH(i >= 0 && i < m_sleepyUpdates.size(), ("bad sleepy idx"));

	/* Every sleepy module that runs sinks from the top of this heap again, so this is the busiest loop
		 of the scheduler. The sinking entry moves down through a hole: each child that has to rise moves
		 up one slot and takes its new index, and the sinking entry is written once, where it stops.
		 Swapping at every level wrote both entries and both modules' indices each time, and every module
		 is a cache line of its own. The comparisons are the ones the swapping walk made, so every entry
		 ends in the same slot, ties included, and the modules run in the same order. Which child sorts
		 first is a coin toss a branch keeps guessing wrong, so the pick is a sum instead. */
	SleepyEntry *entries = m_sleepyUpdates.data();
	// (G59) each entry's new index goes into the table by its slot, which stays in the cache, rather
	// than into its module, a line of its own each
	Int *indexOfSlot = m_sleepyIndexOfSlot.data();
	const Int sz = (Int)m_sleepyUpdates.size();
	const SleepyEntry sinking = entries[i];
	const Int start = i;

	// our children are i*2+1 and i*2+2
	Int child = ((i+1)<<1)-1;
	while (child < sz)
	{
		/* The level below is read next, and which half of it depends on the comparison about to be made.
			 Its four entries are one or two cache lines, so asking for both now has them in by then: a late
			 heap holds a few thousand entries and each level of the walk was a miss waiting on the last. */
		const Int grandchild = ((child+1)<<1)-1;
		if (grandchild < sz)
			GL_PREFETCH(&entries[grandchild]);
		if (grandchild + 3 < sz)
			GL_PREFETCH(&entries[grandchild + 3]);

		// choose the higher-priority of the two children; we must be higher-pri than that.
		if (child < sz-1)
			child += (Int)isLowerPriority(entries[child], entries[child+1]);

		// if we're higher-pri than our children, we're done.
		if (!isLowerPriority(sinking, entries[child]))
			break;

		entries[i] = entries[child];
		indexOfSlot[entries[i].slot] = i;
		i = child;
		child = ((i+1)<<1)-1;
	}

	if (i != start)
	{
		entries[i] = sinking;
		indexOfSlot[sinking.slot] = i;
	}
	return i;
}

// ------------------------------------------------------------------------------------------------
void GameLogic::rebalanceSleepyUpdate(Int i)
{
	USE_PERF_TIMER(SleepyMaintenance)

	i = rebalanceParentSleepyUpdate(i);
	i = rebalanceChildSleepyUpdate(i);
}

// ------------------------------------------------------------------------------------------------
void GameLogic::remakeSleepyUpdate()
{
	USE_PERF_TIMER(SleepyMaintenance)

	Int parent = m_sleepyUpdates.size() / 2;
  while (true) 
	{
    rebalanceChildSleepyUpdate(parent);
    if (parent == 0)
			break;
    --parent;
  }

	validateSleepyUpdate();
}

// ------------------------------------------------------------------------------------------------
void GameLogic::pushSleepyUpdate(UpdateModulePtr u, Int moduleIndex)
{
	USE_PERF_TIMER(SleepyMaintenance)

	DEBUG_ASSERTCRASH(u != NULL, ("You may not pass null for sleepy update info"));

	if( m_scheduleOn )		// (G128)
	{
		schedule( u, moduleIndex );
		return;
	}

	SleepyEntry e = { u->friend_getPriority(), -1, u };
	takeSleepySlot(e);
	m_sleepyUpdates.push_back(e);
	m_sleepyIndexOfSlot[e.slot] = (Int)m_sleepyUpdates.size() - 1;

	rebalanceParentSleepyUpdate(m_sleepyUpdates.size()-1);
}

// ------------------------------------------------------------------------------------------------
UpdateModulePtr GameLogic::peekSleepyUpdate() const
{
	USE_PERF_TIMER(SleepyMaintenance)

	UpdateModulePtr u = m_sleepyUpdates.front().module;
	DEBUG_ASSERTCRASH(sleepyIndexOf(u) == 0, ("index mismatch: expected %d, got %d\n",0,sleepyIndexOf(u)));
	return u;
}

// ------------------------------------------------------------------------------------------------
void GameLogic::popSleepyUpdate()
{
	USE_PERF_TIMER(SleepyMaintenance)

	Int sz = m_sleepyUpdates.size();
	if (sz == 0)
	{
		DEBUG_CRASH(("should not happen"));
		return;
	}

	releaseSleepySlot(m_sleepyUpdates[0].module);
	if (sz > 1)
	{
		m_sleepyUpdates[0] = m_sleepyUpdates[sz-1];
		m_sleepyIndexOfSlot[m_sleepyUpdates[0].slot] = 0;
		m_sleepyUpdates.pop_back();
		rebalanceChildSleepyUpdate(0);
	}
	else
	{
		m_sleepyUpdates.pop_back();
	}
}

// ------------------------------------------------------------------------------------------------
// this should be called only by UpdateModule, thanks.
// ------------------------------------------------------------------------------------------------
//DECLARE_PERF_TIMER(friend_awakenUpdateModule)
void GameLogic::friend_awakenUpdateModule(Object* obj, UpdateModulePtr u, UnsignedInt whenToWakeUp)
{
	//USE_PERF_TIMER(friend_awakenUpdateModule)
	UnsignedInt now = TheGameLogic->getFrame();
	DEBUG_ASSERTCRASH(whenToWakeUp >= now, ("setWakeFrame frame is in the past... are you sure this is what you want?"));

	if (u == m_curUpdateModule)
	{
		DEBUG_CRASH(("You should not call setWakeFrame() from inside your update(), because it will be ignored, in favor of the return code from update.\n"));
		return;
	}

	if (whenToWakeUp == u->friend_getNextCallFrame())
		return;	// my, that was easy

	if ((now > 0) && (u->friend_getNextCallFrame() == now) && (whenToWakeUp == now + 1))
	{
		// subtle but important case: if we already awake, and someone calls 
		// setWakeFrame(self, UPDATE_SLEEP_NONE), we don't want to reset our wake frame,
		// since that would prevent us from getting called THIS frame. since UPDATE_SLEEP_NONE
		// really means "wake up as soon as possible", we don't want to change our status
		// if we are already awake. (srj)
		return;
	}

	Int idx = sleepyIndexOf(u);
	if( m_scheduleOn && obj->isInList( &m_objList ) )
	{
		// (G128) put off: the entry it has comes up first and queues it again; brought forward: a new one
		if( idx < 0 )
		{
			RELEASE_CRASH("fatal error! an update module of an object in the world is not on the schedule.\n");
			return;
		}
		u->friend_setNextCallFrame( whenToWakeUp );
		const Int slot = u->friend_getSleepySlot();
		if( m_scheduleSlots[ slot ].at > u->friend_getNextCallFrame() )
			queueScheduled( slot, u->friend_getNextCallFrame(), FALSE );
		return;
	}
	if (obj->isInList(&m_objList))
	{
		if (idx < 0 || idx >= m_sleepyUpdates.size())
		{
			RELEASE_CRASH("fatal error! sleepy update module illegal index.\n");
			return;
		}

		if (m_sleepyUpdates[idx].module != u)
		{
			RELEASE_CRASH("fatal error! sleepy update module index mismatch.\n");
			return;
		}

		// update the value.
		u->friend_setNextCallFrame(whenToWakeUp);
		m_sleepyUpdates[idx].priority = u->friend_getPriority();

		// rebalance.
		rebalanceSleepyUpdate(idx);
		
		// validate. (harmless except in debug mode)
		validateSleepyUpdate();

		return;
	}
	else
	{
		if (idx != -1)
		{
			RELEASE_CRASH("fatal error! sleepy update module index mismatch.\n");
			return;
		}

		// this can happen if stuff happens during object initialization. fortunately, 
		// it's easy to deal with:
		u->friend_setNextCallFrame(whenToWakeUp);
		return;
	}
}







// ------------------------------------------------------------------------------------------------
#ifdef DO_UNIT_TIMINGS

void drawGraph( const char* style, Real scale, double value )
{
  for ( Int t = 0; t < value*scale; ++t)
  {
    DEBUG_LOG((style));
    if ( t%200 == 199 )
      DEBUG_LOG(("...\n"));
  }

  DEBUG_LOG(("\n"));

}


	enum {TIME_FRAMES=20};
	enum {SETTLE_FRAMES=10};
static void unitTimings(void)
{
	static Int settleFrames = 0;
	static Int timeFrames = 0;
	enum { INFANTRY, VEHICLE, STRUCTURE, OTHER, END}; 
	static Int unitTypes = INFANTRY;
	AsciiString sides[16];


	const Int UNIT_X = 10;
	const Int UNIT_Y = 10;
	const Int TOTAL_UNITS = UNIT_X*UNIT_Y;


	const Int UNIT_SPACING = 30;
	const Int UNIT_BORDER = 30;


	Int sideCount = 0;
  #define no_SINGLE_UNIT "AmericaInfantryRanger"

#define DO_FACTION
#ifdef DO_FACTION
	sides[sideCount++] = "America";
	sides[sideCount++] = "China";
	sides[sideCount++] = "GLA";

  //The MissionDisk new 'sides'
	sides[sideCount++] = "AmericaSuperWeaponGeneral";
	sides[sideCount++] = "AmericaLaserGeneral";
	sides[sideCount++] = "AmericaAirForceGeneral";
	sides[sideCount++] = "ChinaTankGeneral";
	sides[sideCount++] = "ChinaInfantryGeneral";
	sides[sideCount++] = "ChinaNukeGeneral";
	sides[sideCount++] = "GLAToxinGeneral";
	sides[sideCount++] = "GLADemolitionGeneral";
	sides[sideCount++] = "GLAStealthGeneral";

//  sides[sideCount++] = "*"; // wildcard for unspecified side


#endif

#define DO_CIVILIAN
#ifdef DO_CIVILIAN
	sides[sideCount++] = "Civilian";
#endif

#define DO_SINGLE_KIND
#ifdef DO_SINGLE_KIND
	static KindOfType goalKind = KINDOF_STRUCTURE;
	//static KindOfType goalKind = KINDOF_INFANTRY;
	//static KindOfType goalKind = KINDOF_VEHICLE;
#endif

	sides[sideCount] = "";
	static bool veryFirstTime = true;


	static Int side = 0;

	static __int64 startTime64;
	static __int64 endTime64,freq64;
	static int drawCallTotal;
	static enum { LOGIC, NO_PARTICLES, NO_SPAWN, ALL} mode;
	static double timeAll, timeAllNoAnim, timeNoPart, timeNoSpawn, timeLogic, timeLogicNoAnim;
	static float drawCallAll,drawCallNoPart,drawCallNoSpawn,drawCallLogic;
	
	if (settleFrames>0) {
		settleFrames--;
		if (settleFrames>0) return;

		startTime64 = Clock_Ticks();
		freq64 = Clock_Ticks_Per_Second();
		timeFrames = TIME_FRAMES;

		// reset the draw counter
		drawCallTotal = 0;
		return;
	}
	if (timeFrames>0) {
		drawCallTotal += TheDisplay->getLastFrameDrawCalls();
		timeFrames--;
		if (timeFrames>0) return;
		
		endTime64 = Clock_Ticks();
		double timeToUpdate = ((double)(endTime64-startTime64) / (double)(freq64));

//		Real timeToUpdateMicrosec = timeToUpdate*1E6/(TIME_FRAMES * TOTAL_UNITS);
		timeToUpdate *= 100.0f/TIME_FRAMES;


		if (mode == LOGIC) {
			timeLogic = timeToUpdate;
			drawCallLogic = (float)drawCallTotal / (float)(TIME_FRAMES * TOTAL_UNITS);  // 100 units for TIME_FRAMES

			mode = ALL;
			settleFrames = SETTLE_FRAMES;
			//g_timing_no_anim = true;
			Coord3D thePos;
			thePos.x = 50;
			thePos.y = 50;
			thePos.z = 0;
			TheTacticalView->lookAt( &thePos );
			return;
		}
		if (mode == ALL) {
			timeAll = timeToUpdate;
			drawCallAll = (float)drawCallTotal / (float)(TIME_FRAMES * TOTAL_UNITS);  // 100 units for TIME_FRAMES

			mode = NO_PARTICLES; 
			settleFrames = SETTLE_FRAMES;
			if (TheParticleSystemManager->getParticleCount()>1) {
				TheParticleSystemManager->reset();
				DEBUG_LOG(("Starting noParticles - \n"));
			}
			return;
		} 
		if (mode == NO_PARTICLES) {
			timeNoPart = timeToUpdate;
			drawCallNoPart = (float)drawCallTotal / (float)(TIME_FRAMES * TOTAL_UNITS);  // 100 units for TIME_FRAMES

			mode = NO_SPAWN;
			Object *obj = TheGameLogic->getFirstObject();
			Bool gotSpawn;
			while (obj) {
				if (obj->getTemplate() != g_UT_curThing) {
					TheGameLogic->destroyObject(obj);
					gotSpawn = true;
				}
				obj = obj->getNextObject();
			}	
			if (gotSpawn) {
				DEBUG_LOG(("Starting noSpawn - \n"));
				settleFrames = SETTLE_FRAMES;
				return;
			}
		}	
		if (mode==NO_SPAWN) {
			timeNoSpawn = timeToUpdate;
			drawCallNoSpawn = (float)drawCallTotal / (float)(TIME_FRAMES * TOTAL_UNITS);  // 100 units for TIME_FRAMES
		}
		if (g_UT_curThing==NULL) return;


		char remark[2048];
    Real graphScale = 20.0f;
		AsciiString thingName = g_UT_curThing->getName();
		if (veryFirstTime) {
			thingName = "No Object";
		}

    sprintf(remark, "All %f: (%d ms) for %d %s's\n", timeAll, (Int)(timeAll*1000/TIME_FRAMES), TOTAL_UNITS, thingName.str() );
    DEBUG_LOG((remark));
    drawGraph( "@", graphScale, timeAll );

		sprintf(remark, "Without Particles %f\n", timeNoPart);
    DEBUG_LOG((remark));
    drawGraph( "@", graphScale, timeNoPart );
        
 		sprintf(remark, "Without Spawn %f  \n", timeNoSpawn );
    DEBUG_LOG((remark));
    drawGraph( "@", graphScale, timeNoSpawn );

 		sprintf(remark, "Logic %f \n", timeLogic);
    DEBUG_LOG((remark));
    drawGraph( "@", graphScale, timeLogic );
    
    
		sprintf(remark, "DrawCalls for %s \n", thingName.str() ) ;
		DEBUG_LOG((remark));

		sprintf(remark, "All %f\n", drawCallAll );
		DEBUG_LOG((remark));
    drawGraph( "#", graphScale, drawCallAll );

		sprintf(remark, "Without Particles %f\n", drawCallNoPart );
		DEBUG_LOG((remark));
    drawGraph( "#", graphScale, drawCallNoPart );

		sprintf(remark, "Without Spawn %f \n", drawCallNoSpawn );
		DEBUG_LOG((remark));
    drawGraph( "#", graphScale, drawCallNoSpawn );

		sprintf(remark, "Draw Call Logic %f \n", drawCallLogic );
		DEBUG_LOG((remark));
    drawGraph( "#", graphScale, drawCallLogic );


		if (g_UT_timingLog) {
			fputs(remark, g_UT_timingLog);
		}
		if (g_UT_commaLog) {
			AsciiString type;
			if (unitTypes == INFANTRY) {
				type="Infantry";
			}	else if (unitTypes == VEHICLE) {
				type="Vehicle";
			}	else if (unitTypes == STRUCTURE) {
				type="Structure";
			}	else {
				type="Other";
			}						 
			AsciiString modelName;
			ModelConditionFlags state;
			state.clear();
			const ModuleInfo& mi = g_UT_curThing->getDrawModuleInfo();
			if (mi.getCount() > 0)
			{
				const ModuleData* mdd = mi.getNthData(0);
				const W3DModelDrawModuleData* md = mdd ? mdd->getAsW3DModelDrawModuleData() : NULL;
				if (md)
				{
					modelName = md->getBestModelNameForWB(state);
				}
			}
			if (veryFirstTime) {
				modelName = "**NO MODEL**";
				veryFirstTime = false;
			}
			sprintf(remark, "%f,%d,%f,%d,%f,%d,%f,%d,%s,%s,%s,%s,%f,%f,%f\n", timeAll, 
			(Int)(timeAll*1000/TIME_FRAMES),timeNoPart, 
			(Int)(timeNoPart*1000/TIME_FRAMES),timeNoSpawn, 
			(Int)(timeNoSpawn*1000/TIME_FRAMES),timeLogic, 
			(Int)(timeLogic*1000/TIME_FRAMES), thingName.str(), modelName.str(), type.str(),
			sides[side].str(),
			drawCallAll,drawCallNoPart,drawCallNoSpawn);
			fputs(remark, g_UT_commaLog);
		}
		TheParticleSystemManager->reset();
		g_UT_gotUnit = false;
	}

#ifdef SINGLE_UNIT
	if (g_UT_curThing && g_UT_startTiming) {
		if (g_UT_curThing->getName()==SINGLE_UNIT) {
			if (g_UT_timingLog) {
				fclose(g_UT_timingLog);
				g_UT_timingLog = NULL;
			}
			if (g_UT_commaLog) {
				fclose(g_UT_commaLog);
				g_UT_commaLog = NULL;
			}
			return;
		}
		while (g_UT_curThing->friend_getNextTemplate() 
			&& g_UT_curThing->friend_getNextTemplate()->getName()!=SINGLE_UNIT) 
			g_UT_curThing = g_UT_curThing->friend_getNextTemplate();
		
	}
#endif

	Object *obj = TheGameLogic->getFirstObject();
	while (obj) {
		TheGameLogic->destroyObject(obj);
		obj = obj->getNextObject();
	}												

	if (g_UT_startTiming && g_UT_curThing && !g_UT_gotUnit) {
		TheWritableGlobalData->m_framesPerSecondLimit = 10000;
		TheWritableGlobalData->m_useFpsLimit = false;
		while (!g_UT_gotUnit) {
			if (veryFirstTime) {
				g_UT_gotUnit = true;
				break;
			}
			g_UT_curThing = g_UT_curThing->friend_getNextTemplate();

			if (g_UT_curThing == NULL) {
				unitTypes++;
				if (unitTypes==END) {
					side++;
					unitTypes = INFANTRY;
					if (sides[side].isEmpty() ) // end of sides list
          {
						g_UT_startTiming = false;
						if (g_UT_timingLog) 
            {
							fclose(g_UT_timingLog);
							g_UT_timingLog = NULL;
						}
						if (g_UT_commaLog) 
            {
							fclose(g_UT_commaLog);
							g_UT_commaLog = NULL;
						}
						break;
					}
				}
				g_UT_curThing = TheThingFactory->firstTemplate();
			}

			const ThingTemplate* btt = g_UT_curThing;

#ifndef SINGLE_UNIT
      Bool unspecified = FALSE;
			if (btt->getDefaultOwningSide() != sides[side]) 
      {
        if (sides[side] == "*")
        {
          if ( btt->getDefaultOwningSide() == ("") )// wildcard for unspecified side
            unspecified = TRUE;
          else
            continue;
        }
        else
    		  continue;

			}

			if (unitTypes == INFANTRY) {
				if (!btt->isKindOf(KINDOF_INFANTRY)) continue;
			}	else if (unitTypes == VEHICLE) {
				if (!btt->isKindOf(KINDOF_VEHICLE)) continue;
			}	else if (unitTypes == STRUCTURE) {
				if (!btt->isKindOf(KINDOF_STRUCTURE)) continue;
			}	else {
				if (btt->isKindOf(KINDOF_INFANTRY)) continue;
				if (btt->isKindOf(KINDOF_VEHICLE)) continue;
				if (btt->isKindOf(KINDOF_STRUCTURE)) continue;
			}
#endif
#ifdef DO_SINGLE_KIND
			if (!btt->isKindOf(goalKind)) continue;
#endif


      static char *illegalTemplateNames[] = 
      {
	      "EMPPulseBomb",
	      "GLAAngryMobRockProjectileObject",
	      "ClusterMinesBomb",
	      "BlackNapalmFirestormSmall",
	      "CabooseFullOfTerrorists",
	      "GLAAngryMobMolotovCocktailProjectileObject",
	      "Firestorm",
	      "Avalanche",
	      "InfernoTankShell",
	      "ChinaArtilleryBarrageShell",
	      "ChinaTankOverlordBattleBunker",
	      "ChinaTankOverlordPropagandaTower",
	      "ChinaTankOverlordGattlingCannon",
	      "CINE",
	      "GLAInfantryAngryMobNexus",
	      "AircraftCarrier",
        "GermanMuseum",
        "Cin_",
        "Amb_",
        "Ambient",
        "GC_",
		"SpecialEffectsTrainCrashObject",
	      NULL
      };

      Bool skip = FALSE;

      for ( Int test = 0; test < sizeof( illegalTemplateNames ) ; ++test )
      {
        if ( illegalTemplateNames[test] == NULL )
          break;

        if (btt->getName().startsWith(illegalTemplateNames[test])) 
        {
          skip = TRUE;
          break;
        }
        if (btt->getName().endsWith(illegalTemplateNames[test])) 
        {
          skip = TRUE;
          break;
        }
        if (btt->getName() == illegalTemplateNames[test] ) 
        {
          skip = TRUE;
          break;
        }
      }

      if ( skip ) 
        continue;

//			if (btt->getName() endsWith("EMPPulseBomb")) continue; // 100 overloads system.
//			if (btt->getName() endsWith("GLAAngryMobRockProjectileObject")) continue; // 100 overloads system.
//			if (btt->getName() endsWith("ClusterMinesBomb")) continue; // 100 overloads system.
//			if (btt->getName() endsWith("BlackNapalmFirestormSmall")) continue; // 100 overloads system.
//			if (btt->getName() endsWith("CabooseFullOfTerrorists")) continue; // 100 overloads system.
//			if (btt->getName() endsWith("GLAAngryMobMolotovCocktailProjectileObject")) continue; // 100 overloads system.
//			if (btt->getName().startsWith("Firestorm"))	continue;	// 100 crashes
//			if (btt->getName().startsWith("Avalanche"))	continue;	// 100 crashes
//			if (btt->getName().startsWith("InfernoTankShell"))	continue;	// 100 crashes
//			
//			if (btt->getName() endsWith("ChinaArtilleryBarrageShell") continue; // 100 takes really, freaking long. Doesn't crash jba.
//			if (btt->getName() endsWith("ChinaTankOverlordBattleBunker") continue; // 100 seems to hang gth.
//			if (btt->getName() endsWith("ChinaTankOverlordPropagandaTower") continue; // 100 seems to hang gth.
//			if (btt->getName() endsWith("ChinaTankOverlordGattlingCannon") continue; // 100 seems to hang gth.
//			if (btt->getName().startsWith("CINE")) continue;
//			if (btt->getName() endsWith("GLAInfantryAngryMobNexus") continue;
//
//      //missiondisk perps
//      
//      if (btt->getName() == "AmericaAircraftCarrier") continue;



#ifdef SINGLE_UNIT
			if (btt->getName()!=SINGLE_UNIT) {
				DEBUG_LOG(("Skipping %s\n", btt->getName().str()));
				continue;
			}
#endif
			DEBUG_LOG(("\n===Doing thing %s ===\n", btt->getName().str()));


#define dont_DO_ATTACK
#ifdef DO_ATTACK
			Coord3D attackedPos;
			attackedPos.x = UNIT_SPACING * 4.5 + UNIT_BORDER;
			attackedPos.y = UNIT_SPACING * 4.5 + UNIT_BORDER;
			attackedPos.z = TheTerrainLogic->getGroundHeight( attackedPos.x, attackedPos.y );

#endif

			Int i, j;
			for (i=0; i<10; i++) {
				for (j=0; j<10; j++) {
					Coord3D pos;
					pos.x = UNIT_SPACING*i+UNIT_BORDER;
					pos.y = UNIT_SPACING*j+UNIT_BORDER;
					pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
					Team *team = ThePlayerList->getNthPlayer(1)->getDefaultTeam();
					Object *obj = TheThingFactory->newObject( btt, team );
					if (obj==NULL) break;
#define dont_DO_TREE	1
#ifdef DO_TREE
					TheGameLogic->destroyObject(obj);
					externalAddTree(pos, 1.0f, 0.0f, "TreeOakFall1");
					g_UT_gotUnit = true;
#else
					if (obj)
					{
						g_UT_gotUnit = true;
					
						obj->setOrientation(0);	
						obj->setPosition( &pos );
						
						// Now onCreates were called at the constructor.  This magically created
						// thing needs to be considered as Built for Game specific stuff.
						for (BehaviorModule** m = obj->getBehaviorModules(); *m; ++m)
						{
							CreateModuleInterface* create = (*m)->getCreate();
							if (!create)
								continue;
							create->onBuildComplete();
						}
						// Since the team now has members, activate it.
						team->setActive();
						TheAI->pathfinder()->addObjectToPathfindMap(obj);
#ifdef DO_ATTACK
						AIUpdateInterface *myAI = obj->getAI();
						if(myAI)
						{
							myAI->aiAttackPosition(&attackedPos, 9999, CMD_FROM_AI);
						}
#endif
					}
#endif 
				}
			}
		}
		if (g_UT_gotUnit) {
			settleFrames = TIME_FRAMES/2;
			Coord3D thePos;
			thePos.x = 5000;
			thePos.y = 50;
			thePos.z = 0;
			TheTacticalView->lookAt( &thePos );
			mode = LOGIC;
			return;
		}
	}
}
#endif

DECLARE_PERF_TIMER(GameLogic_update)
DECLARE_PERF_TIMER(GameLogic_update_normal)
DECLARE_PERF_TIMER(GameLogic_update_sleepy)

#ifdef DUMP_PERF_STATS
extern __int64 Total_Get_Texture_Time;
extern __int64 Total_Get_HAnim_Time;
extern __int64 Total_Create_Render_Obj_Time;
extern __int64 Total_Load_3D_Assets;
#endif

// ------------------------------------------------------------------------------------------------
/** Update all objects in the world by invoking their update() methods. */
// ------------------------------------------------------------------------------------------------

/** Milliseconds between two performance counter readings. */
static Real logicElapsedMS( const Int64 &from, const Int64 &to )
{
	static Int64 freq = 0;
	if( freq == 0 )
		freq = Clock_Ticks_Per_Second();
	if( freq == 0 )
		return 0.0f;
	return (Real)( (double)(to - from) * 1000.0 / (double)freq );
}

#ifdef DEBUG_LOGGING
//
// Which update module ate the frame.  The `objects` figure in the slow-frame line is the whole
// sleepy-update sweep, thousands of modules deep, and that alone never says which one.  Two
// QueryPerformanceCounter reads and a kind lookup per module cost about 0.2ms over a busy frame, so
// they run on one logic frame in MODULE_PROFILE_EVERY and on every frame after a slow one: a fight
// that runs slow is slow for many frames in a row, and from its second frame on every one is timed.
// A lone spike on an untimed frame says so in its line.
//
enum { MODULE_PROFILE_EVERY = 30, MODULE_PROFILE_AT = 7 };		// (G219) once a second (it was every 8th, and with it the step beside each half minute's save)
static Bool								theModulesTimed = FALSE;
static Bool								theLastLogicFrameSlow = FALSE;
volatile Int64						TheLogicStepBegan = 0;		///< (G386) a test run's sampler (GameEngine.cpp): when the step that is running began, 0 between two
static Int64							theWorstModuleTicks = 0;
static NameKeyType					theWorstModuleKey = NAMEKEY_INVALID;
static const ThingTemplate *theWorstModuleThing = NULL;
static Int								theModuleUpdateCount = 0;

//
// The worst single module names a hitch, not a cost: a frame where two thousand modules each take
// a little is exactly as slow and has no worst.  So the sweep is also totalled by kind of module,
// which is what says whether the frame went on AI, on weapons, or on something nobody suspects.
// A linear scan over the kinds seen so far - there are a few dozen, not thousands - is cheaper
// than a map and does not allocate inside the frame.
//
enum { MODULE_PROFILE_MAX = 96 };
static NameKeyType	theModuleKindKey[ MODULE_PROFILE_MAX ];
static Int64				theModuleKindTicks[ MODULE_PROFILE_MAX ];
static Int					theModuleKindCount[ MODULE_PROFILE_MAX ];
static Int					theModuleKindQueries[ MODULE_PROFILE_MAX ];
static Int					theModuleKindsUsed = 0;

/* (2026-12-14, G55) The timing above costs more than its comment says in a 48-player late game:
	 14,000 module updates a tick, each two clock reads, the template, the id, the query count and the kind
	 table's scan.  And "every frame after a slow one" is every frame once a big match is slow, which is
	 the whole late game.  So in play only one tick in MODULE_PROFILE_EVERY is timed, slow or not: the
	 kinds in a slow tick's "ob:" line are still sampled, the same fight over the next ticks.  A replay
	 profile times every tick as before, unless "84:0" asks for the timing a match has (the after). */
static Bool theProfileTimesEveryModule = TRUE;
/* (G109) "84:2": every tick timed outside the gameplay profile too - a jump test's probe run, so a lone slow tick
	 (a 60 ms spike in a late game) names its worst module and unit in its "ob:" line instead of "not timed" */
static Bool theEveryTickTimed = FALSE;

extern Bool TheAISleepProbeOn;		// (G115a) AIUpdate.cpp, logging only
static void resetModuleProfile( UnsignedInt now )
{
	// (Multi-Core 14) every tick while the gameplay profile is on
	static Bool s_askedForProfileTiming = FALSE;
	if( !s_askedForProfileTiming )
	{
		s_askedForProfileTiming = TRUE;
		std::vector< UnsignedInt > values;
		if( GameLogic_autoTestCode( 84, &values ) && !values.empty() )
		{
			theProfileTimesEveryModule = values.back() != 0;
			theEveryTickTimed = values.back() == 2;
		}
		TheLogicMakeClockOn = theEveryTickTimed;		// (G110) SLOW MODULE's time making objects
	}
	theModulesTimed = ( TheLogicProfileOn && theProfileTimesEveryModule ) || theEveryTickTimed || ( now % MODULE_PROFILE_EVERY ) == MODULE_PROFILE_AT;
	TheAISleepProbeOn = theEveryTickTimed;		// (G115a) logging only
	theWorstModuleTicks = 0;
	theWorstModuleKey = NAMEKEY_INVALID;
	theWorstModuleThing = NULL;
	theModuleUpdateCount = 0;
	theModuleKindsUsed = 0;
}

static void addModuleProfile( NameKeyType key, Int64 ticks, Int queries )
{
	for( Int at = 0; at < theModuleKindsUsed; at++ )
	{
		if( theModuleKindKey[ at ] == key )
		{
			theModuleKindTicks[ at ] += ticks;
			theModuleKindCount[ at ]++;
			theModuleKindQueries[ at ] += queries;
			return;
		}
	}

	if( theModuleKindsUsed >= MODULE_PROFILE_MAX )
		return;								// more kinds than the table holds: the top three are in it already

	theModuleKindKey[ theModuleKindsUsed ] = key;
	theModuleKindTicks[ theModuleKindsUsed ] = ticks;
	theModuleKindCount[ theModuleKindsUsed ] = 1;
	theModuleKindQueries[ theModuleKindsUsed ] = queries;
	theModuleKindsUsed++;
}

/* (G113i) "49:F" with "46:P": from frame F on, every ten seconds of the match, each Angry Mob member that stands within
	 800 of an armed object of player P (the human, in a played match), and what the nearest of those objects says to
	 attacking it - its status, its owner, its nexus, the relationship, the attack check.  A player's units
	 would not attack a mob's stragglers in his base; only bombs' blast killed them.  Logging only. */
static void mobMemberProbe( UnsignedInt now )
{
	static Bool s_asked = FALSE;
	static UnsignedInt s_from = 0;
	static Int s_player = -1;
	static Int s_lines = 0;
	if( !s_asked )
	{
		s_asked = TRUE;
		std::vector< UnsignedInt > values;
		if( GameLogic_autoTestCode( 49, &values ) && !values.empty() )
			s_from = values.back();
		values.clear();
		if( s_from != 0 && GameLogic_autoTestCode( 46, &values ) && !values.empty() )
			s_player = (Int)values.back();
	}
	if( s_player < 0 || now < s_from || ( now - s_from ) % ( 10 * LOGICFRAMES_PER_SECOND ) != 0 || s_lines >= 3000 )
		return;
	Player *watched = ThePlayerList->getNthPlayer( s_player );
	if( watched == NULL )
		return;
	std::vector< Object * > armed;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->getControllingPlayer() == watched && obj->isKindOf( KINDOF_CAN_ATTACK ) && !obj->isEffectivelyDead() )
			armed.push_back( obj );
	}
	Int members = 0, nearCount = 0;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		if( obj->isKindOf( KINDOF_MOB_NEXUS ) || strstr( obj->getTemplate()->getName().str(), "AngryMob" ) == NULL )
			continue;
		++members;
		const Coord3D *pos = obj->getPosition();
		Object *nearest = NULL;
		Real best = 800.0f * 800.0f;
		for( size_t i = 0; i < armed.size(); ++i )
		{
			const Real dx = armed[ i ]->getPosition()->x - pos->x;
			const Real dy = armed[ i ]->getPosition()->y - pos->y;
			if( dx * dx + dy * dy < best )
			{
				best = dx * dx + dy * dy;
				nearest = armed[ i ];
			}
		}
		if( nearest == NULL )
			continue;
		++nearCount;
		if( s_lines >= 3000 )
			continue;
		++s_lines;
		char status[ 320 ];
		Int used = 0;
		status[ 0 ] = 0;
		const ObjectStatusMaskType bits = obj->getStatusBits();
		for( Int b = 0; b < OBJECT_STATUS_COUNT && used < (Int)sizeof( status ) - 40; ++b )
		{
			if( bits.test( b ) )
			{
				const char *name = ObjectStatusMaskType::getNameFromSingleBit( b );
				const Int wrote = snprintf( status + used, sizeof( status ) - used, " %s", name ? name : "?" );
				if( wrote > 0 )
					used += wrote;
			}
		}
		ObjectID slaver = INVALID_ID;
		for( BehaviorModule **module = obj->getBehaviorModules(); module && *module; ++module )
		{
			SlavedUpdateInterface *slaved = (*module)->getSlavedUpdateInterface();
			if( slaved != NULL )
			{
				slaver = slaved->getSlaverID();
				break;
			}
		}
		const Object *slaverObj = slaver != INVALID_ID ? TheGameLogic->findObjectByID( slaver ) : NULL;
		const Int canAttack = (Int)nearest->getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, obj, CMD_FROM_PLAYER );
		const Int canAttackAI = (Int)nearest->getAbleToAttackSpecificObject( ATTACK_NEW_TARGET, obj, CMD_FROM_AI );
		const Int relation = (Int)nearest->getRelationship( obj );
		const Player *owner = obj->getControllingPlayer();
		DEBUG_LOG(( "MOB PROBE frame %u: '%s' %u of player %d (team %u) at (%.0f,%.0f), health %.0f, dead %d, contained by %u, nexus %u %s, ai state %d, status%s | player %d's '%s' %u %.0f away: relation %d, can attack %d (as ordered) %d (own pick)\n",
			now, obj->getTemplate()->getName().str(), (UnsignedInt)obj->getID(), owner ? (Int)owner->getPlayerIndex() : -1,
			obj->getTeam() ? (UnsignedInt)obj->getTeam()->getID() : 0u, pos->x, pos->y,
			obj->getBodyModule() ? obj->getBodyModule()->getHealth() : -1.0f, (Int)obj->isEffectivelyDead(),
			obj->getContainedBy() ? (UnsignedInt)obj->getContainedBy()->getID() : 0u, (UnsignedInt)slaver,
			slaver == INVALID_ID ? "(none)" : slaverObj == NULL ? "(gone)" : slaverObj->isEffectivelyDead() ? "(dead)" : "(alive)",
			obj->getAI() ? (Int)obj->getAI()->getAIStateType() : -1, status,
			s_player, nearest->getTemplate()->getName().str(), (UnsignedInt)nearest->getID(), (Real)sqrt( best ),
			relation, canAttack, canAttackAI ));
	}
	DEBUG_LOG(( "MOB PROBE frame %u: %d mob members, %d of them within 800 of player %d's %d armed objects\n",
		now, members, nearCount, s_player, (Int)armed.size() ));
	// (G114) and every mob's nexus, every half minute: its owner, whether that player is still in, its team, its members
	if( ( now - s_from ) % ( 30 * LOGICFRAMES_PER_SECOND ) == 0 )
	{
		for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		{
			if( !obj->isKindOf( KINDOF_MOB_NEXUS ) || s_lines >= 3000 )
				continue;
			++s_lines;
			const Player *owner = obj->getControllingPlayer();
			SpawnBehaviorInterface *spawn = obj->getSpawnBehaviorInterface();
			DEBUG_LOG(( "MOB PROBE frame %u: nexus '%s' %u of player %d (%s), team %u, at (%.0f,%.0f), %d members, ai state %d, dead %d\n",
				now, obj->getTemplate()->getName().str(), (UnsignedInt)obj->getID(), owner ? (Int)owner->getPlayerIndex() : -1,
				owner == NULL ? "none" : owner->isPlayerActive() ? "in" : "gone", obj->getTeam() ? (UnsignedInt)obj->getTeam()->getID() : 0u,
				obj->getPosition()->x, obj->getPosition()->y, spawn ? spawn->getSlaveCount() : -1,
				obj->getAI() ? (Int)obj->getAI()->getAIStateType() : -1, (Int)obj->isEffectivelyDead() ));
		}
	}
}

/* (G113d) "84:2": the sweep's time by kind of module, added up over half a minute (to every 900th frame), with the
	 sweep's own time outside the modules.  The next big job is spreading the sweep over threads, and the three kinds of
	 one tick's "ob:" line say too little about where its 19 ms go.  Logging only. */
static NameKeyType	theWindowKindKey[ MODULE_PROFILE_MAX ];
static Int64				theWindowKindTicks[ MODULE_PROFILE_MAX ];
static Int					theWindowKindCount[ MODULE_PROFILE_MAX ];
static Int					theWindowKindsUsed = 0;
static Int					theWindowTicks = 0;
static double				theWindowSweepMS = 0.0;
static UnsignedInt	theWindowFrom = 0;

/* (G113g) and the AI updates of that window by the state the unit was in as its update began (AIStateType), so the
	 7 ms a tick of AIUpdateInterface can be split into idle, guarding, hunting, moving, attacking... */
static Int64	theWindowAIStateTicks[ NUM_AI_STATES ];
static Int		theWindowAIStateCount[ NUM_AI_STATES ];
static void addWindowAIState( Int state, Int64 ticks )
{
	if( state >= 0 && state < NUM_AI_STATES )
	{
		theWindowAIStateTicks[ state ] += ticks;
		++theWindowAIStateCount[ state ];
	}
}
/* (G115e) logging only: the AI updates' time by template in the 84:2 window, so a unit type whose updates cost far
	 more than the rest (a loop like the Stinger Site's hunters) stands out; the "MODULE KINDS AI templates" lines */
enum { AI_TEMPLATE_PROFILE_MAX = 400 };
static const ThingTemplate	*theWindowAITemplate[ AI_TEMPLATE_PROFILE_MAX ];
static Int64								theWindowAITemplateTicks[ AI_TEMPLATE_PROFILE_MAX ];
static Int									theWindowAITemplateCount[ AI_TEMPLATE_PROFILE_MAX ];
static Int									theWindowAITemplatesUsed = 0;
static void addWindowAITemplate( const ThingTemplate *tmpl, Int64 ticks )
{
	if( tmpl == NULL )
		return;
	Int t = 0;
	while( t < theWindowAITemplatesUsed && theWindowAITemplate[ t ] != tmpl )
		++t;
	if( t == theWindowAITemplatesUsed )
	{
		if( t >= AI_TEMPLATE_PROFILE_MAX )
			return;
		theWindowAITemplate[ t ] = tmpl;
		theWindowAITemplateTicks[ t ] = 0;
		theWindowAITemplateCount[ t ] = 0;
		++theWindowAITemplatesUsed;
	}
	theWindowAITemplateTicks[ t ] += ticks;
	++theWindowAITemplateCount[ t ];
}
static const char *const theAIStateShortNames[ NUM_AI_STATES ] =
{
	"idle", "moveTo", "wpTeam", "wpIndiv", "wpTeamExact", "wpIndivExact", "followPath", "exitProdPath", "wait",
	"attackPos", "attackObj", "forceAttackObj", "attackFollowObj", "dead", "dock", "enter", "guard", "hunt", "wander",
	"panic", "attackSquad", "guardTunnel", "getRepaired", "moveOutOfWay", "moveAndTighten", "moveAndEvacuate",
	"moveEvacuateExit", "moveAndDelete", "attackArea", "hackInternet", "attackMoveTo", "attackWpIndiv", "attackWpTeam",
	"faceObj", "facePos", "rappelInto", "combatDrop", "exit", "pickUpCrate", "awayFromRepulsors", "wanderInPlace",
	"busy", "exitInstantly", "guardRetaliate"
};

extern void AIUpdate_printSleepProbe( Int ticks );		// (G115a) AIUpdate.cpp, logging only
static void addWindowModuleKinds( UnsignedInt now, Real sweepMS )
{
	if( !theEveryTickTimed || !theModulesTimed )
		return;
	if( theWindowTicks == 0 )
		theWindowFrom = now;
	++theWindowTicks;
	theWindowSweepMS += sweepMS;
	for( Int at = 0; at < theModuleKindsUsed; at++ )
	{
		Int w = 0;
		while( w < theWindowKindsUsed && theWindowKindKey[ w ] != theModuleKindKey[ at ] )
			++w;
		if( w == theWindowKindsUsed )
		{
			if( theWindowKindsUsed >= MODULE_PROFILE_MAX )
				continue;
			theWindowKindKey[ w ] = theModuleKindKey[ at ];
			theWindowKindTicks[ w ] = 0;
			theWindowKindCount[ w ] = 0;
			++theWindowKindsUsed;
		}
		theWindowKindTicks[ w ] += theModuleKindTicks[ at ];
		theWindowKindCount[ w ] += theModuleKindCount[ at ];
	}
	if( ( now % 900 ) != 0 && theWindowTicks < 900 )
		return;

	const Int64 freq = Clock_Ticks_Per_Second();
	if( freq > 0 )
	{
		Int64 modulesTicks = 0;
		for( Int w = 0; w < theWindowKindsUsed; w++ )
			modulesTicks += theWindowKindTicks[ w ];
		const double modulesMS = (double)modulesTicks * 1000.0 / (double)freq;
		DEBUG_LOG(( "MODULE KINDS frames %u-%u (%d ticks): the sweep %.2f ms a tick, in its modules %.2f, outside them %.2f; %d kinds\n",
			theWindowFrom, now, theWindowTicks, theWindowSweepMS / theWindowTicks, modulesMS / theWindowTicks,
			( theWindowSweepMS - modulesMS ) / theWindowTicks, theWindowKindsUsed ));
		Bool taken[ MODULE_PROFILE_MAX ];
		for( Int w = 0; w < theWindowKindsUsed; w++ )
			taken[ w ] = FALSE;
		char line[ 512 ];
		Int used = 0;
		for( Int rank = 0; rank < 36; rank++ )
		{
			Int best = -1;
			for( Int w = 0; w < theWindowKindsUsed; w++ )
				if( !taken[ w ] && ( best < 0 || theWindowKindTicks[ w ] > theWindowKindTicks[ best ] ) )
					best = w;
			if( best < 0 )
				break;
			taken[ best ] = TRUE;
			const double ms = (double)theWindowKindTicks[ best ] * 1000.0 / (double)freq / theWindowTicks;
			const Int room = (Int)sizeof( line ) - used;
			const Int wrote = snprintf( line + used, room, " | %s %.0fx %.3f ms",
				TheNameKeyGenerator->keyToName( theWindowKindKey[ best ] ).str(),
				(double)theWindowKindCount[ best ] / theWindowTicks, ms );
			if( wrote > 0 && wrote < room )
				used += wrote;
			if( ( rank % 6 ) == 5 )
			{
				DEBUG_LOG(( "MODULE KINDS%s\n", line ));
				used = 0;
				line[ 0 ] = 0;
			}
		}
		if( used > 0 )
			DEBUG_LOG(( "MODULE KINDS%s\n", line ));

		// (G113g) the AI updates by state
		Bool stateTaken[ NUM_AI_STATES ];
		for( Int st = 0; st < NUM_AI_STATES; st++ )
			stateTaken[ st ] = FALSE;
		used = 0;
		line[ 0 ] = 0;
		for( Int rank = 0; rank < 18; rank++ )
		{
			Int best = -1;
			for( Int st = 0; st < NUM_AI_STATES; st++ )
				if( !stateTaken[ st ] && theWindowAIStateCount[ st ] > 0 && ( best < 0 || theWindowAIStateTicks[ st ] > theWindowAIStateTicks[ best ] ) )
					best = st;
			if( best < 0 )
				break;
			stateTaken[ best ] = TRUE;
			const double ms = (double)theWindowAIStateTicks[ best ] * 1000.0 / (double)freq / theWindowTicks;
			const Int room = (Int)sizeof( line ) - used;
			const Int wrote = snprintf( line + used, room, " | %s %.0fx %.3f ms", theAIStateShortNames[ best ] ? theAIStateShortNames[ best ] : "?",
				(double)theWindowAIStateCount[ best ] / theWindowTicks, ms );
			if( wrote > 0 && wrote < room )
				used += wrote;
			if( ( rank % 6 ) == 5 )
			{
				DEBUG_LOG(( "MODULE KINDS AI states%s\n", line ));
				used = 0;
				line[ 0 ] = 0;
			}
		}
		if( used > 0 )
			DEBUG_LOG(( "MODULE KINDS AI states%s\n", line ));
		AIUpdate_printSleepProbe( theWindowTicks );		// (G115a) why AI updates do not sleep

		// (G115e) the AI updates by template: the most time first, with the time an update
		{
			Bool tTaken[ AI_TEMPLATE_PROFILE_MAX ];
			for( Int t = 0; t < theWindowAITemplatesUsed; t++ )
				tTaken[ t ] = FALSE;
			used = 0;
			line[ 0 ] = 0;
			for( Int rank = 0; rank < 24; rank++ )
			{
				Int best = -1;
				for( Int t = 0; t < theWindowAITemplatesUsed; t++ )
					if( !tTaken[ t ] && ( best < 0 || theWindowAITemplateTicks[ t ] > theWindowAITemplateTicks[ best ] ) )
						best = t;
				if( best < 0 )
					break;
				tTaken[ best ] = TRUE;
				const double ms = (double)theWindowAITemplateTicks[ best ] * 1000.0 / (double)freq / theWindowTicks;
				const double usEach = theWindowAITemplateCount[ best ] > 0
					? (double)theWindowAITemplateTicks[ best ] * 1000000.0 / (double)freq / theWindowAITemplateCount[ best ] : 0.0;
				const Int room = (Int)sizeof( line ) - used;
				const Int wrote = snprintf( line + used, room, " | %s %.0fx %.3f ms (%.1f us)", theWindowAITemplate[ best ]->getName().str(),
					(double)theWindowAITemplateCount[ best ] / theWindowTicks, ms, usEach );
				if( wrote > 0 && wrote < room )
					used += wrote;
				if( ( rank % 4 ) == 3 )
				{
					DEBUG_LOG(( "MODULE KINDS AI templates%s\n", line ));
					used = 0;
					line[ 0 ] = 0;
				}
			}
			if( used > 0 )
				DEBUG_LOG(( "MODULE KINDS AI templates%s\n", line ));
		}
	}
	theWindowKindsUsed = 0;
	theWindowAITemplatesUsed = 0;		// (G115e)
	theWindowTicks = 0;
	theWindowSweepMS = 0.0;
	for( Int st = 0; st < NUM_AI_STATES; st++ )
	{
		theWindowAIStateTicks[ st ] = 0;
		theWindowAIStateCount[ st ] = 0;
	}
}

//
// Who asks the partition manager for a range query.  THREADING-ROADMAP counted 117 of them a logic
// frame and could name 17 - the units looking for something to shoot.  A sampling profile cannot
// name the other hundred, because they all end up inside the same getClosestObjects.  Attributing
// each one to the module that was updating when it happened does name them, and the count is a
// static int read either side of a call that already carries two QueryPerformanceCounter reads.
//
static const char *getModuleQueryReport( void )
{
	static char report[ 256 ];
	Bool taken[ MODULE_PROFILE_MAX ];

	Int used = snprintf( report, ARRAY_SIZE(report), theModulesTimed ? "queries by module:" : "queries by module: not counted this frame" );
	if( used < 0 || used >= (Int)ARRAY_SIZE(report) )
		return report;

	for( Int at = 0; at < theModuleKindsUsed; at++ )
		taken[ at ] = FALSE;

	for( Int rank = 0; rank < 5; rank++ )
	{
		Int best = -1;
		for( Int at = 0; at < theModuleKindsUsed; at++ )
			if( !taken[ at ] && theModuleKindQueries[ at ] > 0
					&& ( best < 0 || theModuleKindQueries[ at ] > theModuleKindQueries[ best ] ) )
				best = at;

		if( best < 0 )
			break;

		const Int room = (Int)ARRAY_SIZE(report) - used;
		const Int wrote = snprintf( report + used, room, " %s %dq/%dx",
										 TheNameKeyGenerator->keyToName( theModuleKindKey[ best ] ).str(),
										 theModuleKindQueries[ best ], theModuleKindCount[ best ] );
		if( wrote < 0 || wrote >= room )
			break;
		used += wrote;

		taken[ best ] = TRUE;
	}

	return report;
}

static const char *getModuleProfileReport( void )
{
	static char report[ 512 ];
	Int64 freq = 0;
	freq = Clock_Ticks_Per_Second();

	if( !theModulesTimed )
	{
		snprintf( report, ARRAY_SIZE(report), "%d updates, modules not timed this frame", theModuleUpdateCount );
		return report;
	}

	if( theWorstModuleKey == NAMEKEY_INVALID )
	{
		snprintf( report, ARRAY_SIZE(report), "%d updates", theModuleUpdateCount );
		return report;
	}

	// The names in this line are a module class and a thing template, both of them out of INI, so
	// four of them could be longer than the line.  Nothing bounded this before.
	const Real worstMS = freq ? (Real)( (double)theWorstModuleTicks * 1000.0 / (double)freq ) : 0.0f;
	Int used = snprintf( report, ARRAY_SIZE(report), "%d updates, worst %s on %s %.1fms", theModuleUpdateCount,
										 TheNameKeyGenerator->keyToName( theWorstModuleKey ).str(),
										 theWorstModuleThing ? theWorstModuleThing->getName().str() : "<none>",
										 worstMS );
	if( used < 0 || used >= (Int)ARRAY_SIZE(report) )
		return report;

	// and the three kinds of module the sweep spent the most time in, whatever the worst one was
	for( Int rank = 0; rank < 3; rank++ )
	{
		Int best = -1;
		for( Int at = 0; at < theModuleKindsUsed; at++ )
			if( theModuleKindTicks[ at ] >= 0 && ( best < 0 || theModuleKindTicks[ at ] > theModuleKindTicks[ best ] ) )
				best = at;

		if( best < 0 )
			break;

		const Real ms = freq ? (Real)( (double)theModuleKindTicks[ best ] * 1000.0 / (double)freq ) : 0.0f;
		const Int room = (Int)ARRAY_SIZE(report) - used;
		const Int wrote = snprintf( report + used, room, " | %s %dx/%.1f",
										 TheNameKeyGenerator->keyToName( theModuleKindKey[ best ] ).str(),
										 theModuleKindCount[ best ], ms );
		if( wrote < 0 || wrote >= room )
			break;
		used += wrote;

		theModuleKindTicks[ best ] = -1;			// taken; the next pass finds the next one down
	}

	return report;
}
#endif

//-------------------------------------------------------------------------------------------------
/* (Multi-Core 14) 2026-11-23: the gameplay profile (GameLogic.h).  Every tick's update modules are
	 timed while it is on (the module profile above, every tick instead of one in eight), added up by kind
	 over the whole replay and over its long ticks, and the twenty longest ticks are kept whole. */
Bool TheLogicProfileOn = FALSE;
Int TheLogicProfileObjectsMade = 0;
Int TheLogicProfileShots = 0;
Int TheLogicProfileDamageCalls = 0;		// (G110) counted always, read by SLOW MODULE only
Bool TheLogicMakeClockOn = FALSE;			// (G110) ThingFactory's make clock in the 84:2 test too
Int TheLogicProfileDeaths = 0;
Int TheLogicProfileAssistCalls = 0;
Int TheLogicProfileAssists = 0;
Int64 TheLogicProfileMakeTicks = 0;
Int TheLogicProfileMakeDepth = 0;
Int64 TheLogicProfileAssistTicks = 0;

enum { LOGIC_PROFILE_KINDS = 256, LOGIC_PROFILE_WORST = 20 };
static const Real LOGIC_PROFILE_LONG_TICK_MS = 10.0f;		///< a tick counted with the long ones

struct LogicProfileKinds
{
	NameKeyType key[ LOGIC_PROFILE_KINDS ];
	double ms[ LOGIC_PROFILE_KINDS ];
	Int64 count[ LOGIC_PROFILE_KINDS ];
	Int used;
};

struct LogicProfileTick
{
	UnsignedInt frame;
	Real ms, scripts, objects, ai, partition, rest;
	Int made, shots, assistCalls, assists, alive;
	Real makeMS, assistMS;
	char modules[ 160 ];
};

static LogicProfileKinds theProfileAll, theProfileLong;
static LogicProfileTick theProfileWorst[ LOGIC_PROFILE_WORST ];
static Int theProfileWorstUsed = 0;
static Int64 theProfileTicks = 0, theProfileLongTicks = 0;
static double theProfileMS = 0.0, theProfileLongMS = 0.0;
static double theProfileMakeMS = 0.0, theProfileAssistMS = 0.0, theProfileLongMakeMS = 0.0, theProfileLongAssistMS = 0.0;
static Int64 theProfileMade = 0, theProfileShots = 0, theProfileAssistCalls = 0, theProfileAssists = 0;
static Int theProfileMostMade = 0;
static UnsignedInt theProfileMostMadeFrame = 0;
static Real theProfileBuckets[ 6 ] = { 5.0f, 10.0f, 16.7f, 33.3f, 50.0f, 100.0f };
static Int64 theProfileOver[ 6 ] = { 0, 0, 0, 0, 0, 0 };
// (G54) the big gathering searches as they stood at the first tick profiled (PartitionManager::getBigGatherCounts)
static UnsignedInt theProfileGatherParallel0 = 0, theProfileGatherFilteredHere0 = 0, theProfileGatherSequential0 = 0, theProfileGatherOverflows0 = 0;
static unsigned long long theProfileGatherFound0 = 0;
static long long theProfileGatherParallelTicks0 = 0, theProfileGatherSequentialTicks0 = 0;

static void resetLogicProfileTick( void )
{
	TheLogicProfileObjectsMade = 0;
	TheLogicProfileShots = 0;
	TheLogicProfileAssistCalls = 0;
	TheLogicProfileAssists = 0;
	TheLogicProfileMakeTicks = 0;
	TheLogicProfileMakeDepth = 0;
	TheLogicProfileAssistTicks = 0;
}

static void addLogicProfileKind( LogicProfileKinds &kinds, NameKeyType key, double ms, Int count )
{
	for( Int at = 0; at < kinds.used; ++at )
	{
		if( kinds.key[ at ] == key )
		{
			kinds.ms[ at ] += ms;
			kinds.count[ at ] += count;
			return;
		}
	}
	if( kinds.used >= LOGIC_PROFILE_KINDS )
		return;
	kinds.key[ kinds.used ] = key;
	kinds.ms[ kinds.used ] = ms;
	kinds.count[ kinds.used ] = count;
	++kinds.used;
}

/** The kinds in a list, the longest first, as "Name 123x/45.6" */
static void describeLogicProfileKinds( const LogicProfileKinds &kinds, Int most, char *out, Int room )
{
	Bool taken[ LOGIC_PROFILE_KINDS ];
	for( Int at = 0; at < kinds.used; ++at )
		taken[ at ] = FALSE;
	Int used = 0;
	out[ 0 ] = 0;
	for( Int rank = 0; rank < most; ++rank )
	{
		Int best = -1;
		for( Int at = 0; at < kinds.used; ++at )
			if( !taken[ at ] && ( best < 0 || kinds.ms[ at ] > kinds.ms[ best ] ) )
				best = at;
		if( best < 0 )
			break;
		taken[ best ] = TRUE;
		const Int wrote = snprintf( out + used, room - used, "%s%s %lldx/%.1f", rank ? ", " : "",
			TheNameKeyGenerator->keyToName( kinds.key[ best ] ).str(), (long long)kinds.count[ best ], kinds.ms[ best ] );
		if( wrote < 0 || wrote >= room - used )
			break;
		used += wrote;
	}
}

#ifdef DEBUG_LOGGING
/** At the end of a tick, while the profile is on: before the slow-frame line, which spends the kinds */
static void noteLogicProfileTick( UnsignedInt frame, Real total, Real scripts, Real objects, Real ai, Real partition, Real rest )
{
	const Int64 freq = Clock_Ticks_Per_Second();
	const double toMS = freq ? 1000.0 / (double)freq : 0.0;
	const Bool longTick = total > LOGIC_PROFILE_LONG_TICK_MS;
	LogicProfileKinds thisTick;
	thisTick.used = 0;
	for( Int at = 0; at < theModuleKindsUsed; ++at )
	{
		const double ms = (double)theModuleKindTicks[ at ] * toMS;
		addLogicProfileKind( theProfileAll, theModuleKindKey[ at ], ms, theModuleKindCount[ at ] );
		if( longTick )
			addLogicProfileKind( theProfileLong, theModuleKindKey[ at ], ms, theModuleKindCount[ at ] );
		addLogicProfileKind( thisTick, theModuleKindKey[ at ], ms, theModuleKindCount[ at ] );
	}
	const double makeMS = (double)TheLogicProfileMakeTicks * toMS;
	const double assistMS = (double)TheLogicProfileAssistTicks * toMS;
	++theProfileTicks;
	if( theProfileTicks == 1 )
	{
		// (G54) where the big searches and the helpers' forks stood, for the report's differences
		PartitionManager::getBigGatherCounts( theProfileGatherParallel0, theProfileGatherFilteredHere0, theProfileGatherSequential0,
			theProfileGatherOverflows0, theProfileGatherFound0, theProfileGatherParallelTicks0, theProfileGatherSequentialTicks0 );
		UnsignedInt forks, inlineForks, items;
		LogicJobs::takeCounts( forks, inlineForks, items );
	}
	theProfileMS += total;
	theProfileMakeMS += makeMS;
	theProfileAssistMS += assistMS;
	theProfileMade += TheLogicProfileObjectsMade;
	theProfileShots += TheLogicProfileShots;
	theProfileAssistCalls += TheLogicProfileAssistCalls;
	theProfileAssists += TheLogicProfileAssists;
	if( TheLogicProfileObjectsMade > theProfileMostMade )
	{
		theProfileMostMade = TheLogicProfileObjectsMade;
		theProfileMostMadeFrame = frame;
	}
	for( Int i = 0; i < 6; ++i )
		if( total > theProfileBuckets[ i ] )
			++theProfileOver[ i ];
	if( longTick )
	{
		++theProfileLongTicks;
		theProfileLongMS += total;
		theProfileLongMakeMS += makeMS;
		theProfileLongAssistMS += assistMS;
		DEBUG_LOG(( "PROFILE TICK %u: %.1f ms | made %d objects (%.1f ms making them) | %d shots | %d assist calls, %d assists (%.1f ms) | %u objects | modules: ",
			frame, total, TheLogicProfileObjectsMade, makeMS, TheLogicProfileShots, TheLogicProfileAssistCalls,
			TheLogicProfileAssists, assistMS, TheGameLogic->getObjectCount() ));
		char kinds[ 512 ];
		describeLogicProfileKinds( thisTick, 6, kinds, sizeof( kinds ) );
		DEBUG_LOG(( "%s\n", kinds ));
	}

	// (G51) the sequential scripts' queues: on the first tick profiled and every 300th after (read only; the
	// walk is outside the tick's time)
	if( TheScriptEngine && ( theProfileTicks % 300 ) == 1 )
	{
		char queues[ 640 ];
		TheScriptEngine->describeSequentialQueues( queues, sizeof( queues ) );
		DEBUG_LOG(( "PROFILE SEQ %u: %s\n", frame, queues ));
		// (G52) and the queues saved and loaded back beside the game's own, compared (scratch copies only); (G53) on
		// the first tick only, as its time shows in the samples
		if( theProfileTicks == 1 )
		{
			char roundTrip[ 900 ];
			TheScriptEngine->testSequentialQueuesRoundTrip( roundTrip, sizeof( roundTrip ) );
			DEBUG_LOG(( "PROFILE SEQ ROUNDTRIP %u: %s\n", frame, roundTrip ));
		}
	}

	// the twenty longest, kept whole
	Int slot = -1;
	if( theProfileWorstUsed < LOGIC_PROFILE_WORST )
		slot = theProfileWorstUsed++;
	else
	{
		Int shortest = 0;
		for( Int i = 1; i < LOGIC_PROFILE_WORST; ++i )
			if( theProfileWorst[ i ].ms < theProfileWorst[ shortest ].ms )
				shortest = i;
		if( total > theProfileWorst[ shortest ].ms )
			slot = shortest;
	}
	if( slot >= 0 )
	{
		LogicProfileTick &t = theProfileWorst[ slot ];
		t.frame = frame;
		t.ms = total;
		t.scripts = scripts;
		t.objects = objects;
		t.ai = ai;
		t.partition = partition;
		t.rest = rest;
		t.made = TheLogicProfileObjectsMade;
		t.shots = TheLogicProfileShots;
		t.assistCalls = TheLogicProfileAssistCalls;
		t.assists = TheLogicProfileAssists;
		t.alive = (Int)TheGameLogic->getObjectCount();
		t.makeMS = (Real)makeMS;
		t.assistMS = (Real)assistMS;
		describeLogicProfileKinds( thisTick, 4, t.modules, sizeof( t.modules ) );
	}
}
#endif

void LogicProfile_report( void )
{
	if( theProfileTicks == 0 )
	{
		DEBUG_LOG(( "PROFILE LOGIC: no ticks profiled\n" ));
		return;
	}
	DEBUG_LOG(( "PROFILE LOGIC: %lld ticks, %.2f ms on average | over 5 ms %lld, 10 ms %lld, 16.7 ms %lld, 33.3 ms %lld, 50 ms %lld, 100 ms %lld | made %lld objects (%.1f ms in all making them; %d at most in one tick, at frame %u) | %lld shots | %lld assist calls, %lld assists (%.1f ms in all)\n",
		(long long)theProfileTicks, theProfileMS / (double)theProfileTicks,
		(long long)theProfileOver[ 0 ], (long long)theProfileOver[ 1 ], (long long)theProfileOver[ 2 ],
		(long long)theProfileOver[ 3 ], (long long)theProfileOver[ 4 ], (long long)theProfileOver[ 5 ],
		(long long)theProfileMade, theProfileMakeMS, theProfileMostMade, theProfileMostMadeFrame,
		(long long)theProfileShots, (long long)theProfileAssistCalls, (long long)theProfileAssists, theProfileAssistMS ));
	char kinds[ 1600 ];
	describeLogicProfileKinds( theProfileAll, 16, kinds, sizeof( kinds ) );
	DEBUG_LOG(( "PROFILE LOGIC MODULES, every tick (kind count/ms): %s\n", kinds ));
#ifdef DEBUG_LOGGING
	{
		// (G54) the big gathering searches over the profile, and the logic's helpers' forks
		UnsignedInt parallel, filteredHere, sequential, overflows;
		unsigned long long found;
		long long parallelTicks, sequentialTicks;
		PartitionManager::getBigGatherCounts( parallel, filteredHere, sequential, overflows, found, parallelTicks, sequentialTicks );
		parallel -= theProfileGatherParallel0;
		filteredHere -= theProfileGatherFilteredHere0;
		sequential -= theProfileGatherSequential0;
		overflows -= theProfileGatherOverflows0;
		found -= theProfileGatherFound0;
		parallelTicks -= theProfileGatherParallelTicks0;
		sequentialTicks -= theProfileGatherSequentialTicks0;
		const Int64 freq = Clock_Ticks_Per_Second();
		const double toMS = freq ? 1000.0 / (double)freq : 0.0;
		UnsignedInt forks, inlineForks, items;
		LogicJobs::takeCounts( forks, inlineForks, items );
		DEBUG_LOG(( "PROFILE LOGIC GATHERS: %u big gathering searches split over the logic's %d helpers (%s; %u of them filtered on the logic thread): %.1f ms in all, %.3f ms each, %.0f found each | %u big ones the old way: %.1f ms in all, %.3f ms each | %u given back by a full chunk | helper forks %u, inline %u, items %u\n",
			parallel, (Int)LogicJobs::workerCount(), LogicJobs::isEnabled() ? "on" : "off", filteredHere,
			(double)parallelTicks * toMS, parallel ? (double)parallelTicks * toMS / (double)parallel : 0.0,
			parallel ? (double)found / (double)parallel : 0.0,
			sequential, (double)sequentialTicks * toMS, sequential ? (double)sequentialTicks * toMS / (double)sequential : 0.0,
			overflows, forks, inlineForks, items ));
	}
#endif
	if( theProfileLongTicks > 0 )
	{
		describeLogicProfileKinds( theProfileLong, 16, kinds, sizeof( kinds ) );
		DEBUG_LOG(( "PROFILE LOGIC LONG TICKS: %lld over %.0f ms, %.1f ms in all, %.1f ms of it making objects, %.1f ms in assist calls | modules (kind count/ms): %s\n",
			(long long)theProfileLongTicks, LOGIC_PROFILE_LONG_TICK_MS, theProfileLongMS, theProfileLongMakeMS, theProfileLongAssistMS, kinds ));
	}
	// the longest first
	Bool taken[ LOGIC_PROFILE_WORST ];
	for( Int i = 0; i < theProfileWorstUsed; ++i )
		taken[ i ] = FALSE;
	for( Int rank = 0; rank < theProfileWorstUsed; ++rank )
	{
		Int best = -1;
		for( Int i = 0; i < theProfileWorstUsed; ++i )
			if( !taken[ i ] && ( best < 0 || theProfileWorst[ i ].ms > theProfileWorst[ best ].ms ) )
				best = i;
		taken[ best ] = TRUE;
		const LogicProfileTick &t = theProfileWorst[ best ];
		DEBUG_LOG(( "PROFILE WORST TICK %d: frame %u (%u:%02u), %.1f ms | scripts %.1f, objects %.1f, ai %.1f, partition %.1f, rest %.1f | made %d objects (%.1f ms) | %d shots | %d assist calls, %d assists (%.1f ms) | %d objects | modules: %s\n",
			rank + 1, t.frame, t.frame / LOGICFRAMES_PER_SECOND / 60, ( t.frame / LOGICFRAMES_PER_SECOND ) % 60, t.ms,
			t.scripts, t.objects, t.ai, t.partition, t.rest, t.made, t.makeMS, t.shots, t.assistCalls, t.assists, t.assistMS,
			t.alive, t.modules ));
	}
}

/* Both peace time gates - the one in Object::getAbleToAttackSpecificObject that stops a weapon
	 being aimed, and the one in ActiveBody::attemptDamage that stops damage arriving by any other
	 route - ask this.  The truce is between the players who are in the lobby: civilians, the map's
	 own props and anything else that is not somebody's side stay shootable, because clearing a hut
	 out of a build spot is not an attack on anyone. */
Bool GameLogic::peaceTimeForbids( const Object *attacker, const Object *victim ) const
{
	if( !isPeaceTime() || attacker == NULL || victim == NULL )
		return FALSE;

	const Player *mine = attacker->getControllingPlayer();
	const Player *theirs = victim->getControllingPlayer();
	if( mine == NULL || theirs == NULL || mine == theirs )
		return FALSE;

	if( !mine->isPlayableSide() || !theirs->isPlayableSide() )
		return FALSE;

	return attacker->getRelationship( victim ) == ENEMIES;
}

/* The vote kick.  Whoever may vote is a human side still in the match, other than the one on the
	 block: not an observer, not a beaten player, not the computer.  All of it is asked of the player
	 list, which is logic state, so every machine counts the same people on the same frame.  A vote
	 needs two such voters at least, or in a one-on-one the one asking would decide alone, and the
	 kick there is a free win. */
static const Int KICK_VOTE_SECONDS = 30;
static const Int MIN_KICK_VOTERS = 2;

static Bool mayVoteToKick( Player *player, Int targetIndex )
{
	return player->getPlayerType() == PLAYER_HUMAN && player->isPlayableSide() && player->isPlayerActive()
		&& player->getPlayerIndex() != targetIndex;
}

Int GameLogic::countKickVoters( void ) const
{
	Int voters = 0;
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
		if( mayVoteToKick( ThePlayerList->getNthPlayer( i ), m_kickVoteTarget ) )
			++voters;
	return voters;
}

Int GameLogic::countKickVotes( void ) const
{
	Int votes = 0;
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
		if( ( m_kickVoteYesMask & ( (UnsignedInt64)1 << i ) ) && mayVoteToKick( ThePlayerList->getNthPlayer( i ), m_kickVoteTarget ) )
			++votes;
	return votes;
}

void GameLogic::endKickVote( const char *label )
{
	if( TheInGameUI && label )
		TheInGameUI->message( label, ThePlayerList->getNthPlayer( m_kickVoteTarget )->getPlayerDisplayName().str() );
	m_kickVoteTarget = -1;
	m_kickVoteEndFrame = 0;
	m_kickVoteYesMask = 0;
}

/* Kicked is beaten: his side is killed the way a player who quits to watch is, so he stays in the
	 match as a watcher and leaves the way anybody does.  Called whenever the count may have moved,
	 since a voter who leaves can complete a vote as surely as one who says yes. */
static Bool kickVoteAgreed( Int votes, Int voters )
{
	return voters >= MIN_KICK_VOTERS && votes >= voters;
}

void GameLogic::processKickVote( Player *voter, Int targetIndex, Bool yes )
{
	if( !mayVoteToKick( voter, targetIndex ) )
		return;

	if( m_kickVoteTarget < 0 )
	{
		// a no opens nothing; a yes opens a vote about a human side still playing
		Player *target = ThePlayerList->getNthPlayer( targetIndex );
		if( !yes || target == NULL || target->getPlayerType() != PLAYER_HUMAN || !target->isPlayableSide() || !target->isPlayerActive() )
			return;

		m_kickVoteTarget = targetIndex;
		if( countKickVoters() < MIN_KICK_VOTERS )
		{
			m_kickVoteTarget = -1;
			if( TheInGameUI && voter == ThePlayerList->getLocalPlayer() )
				TheInGameUI->message( "GUI:KickVoteTooFew" );
			return;
		}
		m_kickVoteEndFrame = m_frame + KICK_VOTE_SECONDS * LOGICFRAMES_PER_SECOND;
		m_kickVoteYesMask = (UnsignedInt64)1 << voter->getPlayerIndex();
		if( TheInGameUI )
			TheInGameUI->message( "GUI:KickVoteStarted", voter->getPlayerDisplayName().str(), target->getPlayerDisplayName().str() );
		return;
	}

	// one vote at a time, and only about the one it is about
	if( targetIndex != m_kickVoteTarget )
		return;

	if( !yes )
	{
		endKickVote( "GUI:KickVoteFailed" );
		return;
	}

	m_kickVoteYesMask |= (UnsignedInt64)1 << voter->getPlayerIndex();
	if( kickVoteAgreed( countKickVotes(), countKickVoters() ) )
	{
		ThePlayerList->getNthPlayer( m_kickVoteTarget )->killPlayer();
		endKickVote( "GUI:KickVoteKicked" );
	}
}

void GameLogic::expireKickVote( void )
{
	if( m_kickVoteTarget < 0 )
		return;

	// he left, or lost, before the vote was done with him
	if( !ThePlayerList->getNthPlayer( m_kickVoteTarget )->isPlayerActive() )
		endKickVote( NULL );
	else if( m_frame >= m_kickVoteEndFrame )
		endKickVote( "GUI:KickVoteFailed" );
	else if( kickVoteAgreed( countKickVotes(), countKickVoters() ) )
	{
		ThePlayerList->getNthPlayer( m_kickVoteTarget )->killPlayer();
		endKickVote( "GUI:KickVoteKicked" );
	}
}

/* Peace time, the half of the rule that is not a refusal.  Object::getAbleToAttackSpecificObject
	 and ActiveBody::attemptDamage between them stop anybody shooting anybody until the clock runs
	 out; without this, the truce would just be free reconnaissance and a place to park an army one
	 second from somebody's front door.  So a command center's ground burns: once a second every
	 enemy unit inside the radius takes a slice of damage and, if it stays, dies.

	 Once a second rather than every frame because it is one partition query per command center and
	 there are as many of those as there are players, and because a second is still fast enough to
	 kill a tank that drives in.  Structures are skipped - a building did not walk anywhere, and
	 killing one for standing where it was built would turn the truce into a demolition tool. */
static void peaceTimeTick( void )
{
	const UnsignedInt now = TheGameLogic->getFrame();
	const UnsignedInt endFrame = TheGameLogic->getPeaceTimeEndFrame();

	if( endFrame == 0 || now > endFrame )
		return;

	if( TheInGameUI )
	{
		const UnsignedInt left = endFrame - now;
		if( now == 1 )
			TheInGameUI->message( "GUI:PeaceTimeStarted", (Int)(endFrame / (60 * LOGICFRAMES_PER_SECOND)) );
		else if( now == endFrame )
			TheInGameUI->message( "GUI:PeaceTimeOver" );
		else if( left == 60 * LOGICFRAMES_PER_SECOND || left == 30 * LOGICFRAMES_PER_SECOND
						 || left == 10 * LOGICFRAMES_PER_SECOND )
			TheInGameUI->message( "GUI:PeaceTimeRemaining", (Int)(left / LOGICFRAMES_PER_SECOND) );
	}

	if( now % LOGICFRAMES_PER_SECOND != 0 )
		return;

	const Real radius = TheGlobalData->m_peaceTimeBaseRadius;
	const Real damage = TheGlobalData->m_peaceTimeBaseDamage;
	if( radius <= 0.0f || damage <= 0.0f )
		return;

	for( Object *base = TheGameLogic->getFirstObject(); base != NULL; base = base->getNextObject() )
	{
		if( !base->isKindOf( KINDOF_COMMANDCENTER ) || base->isEffectivelyDead() )
			continue;

		PartitionFilterRelationship relationship( base, PartitionFilterRelationship::ALLOW_ENEMIES );
		PartitionFilterAlive alive;
		PartitionFilter *filters[] = { &relationship, &alive, NULL };

		SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( base, radius,
																						FROM_CENTER_2D, filters );
		MemoryPoolObjectHolder hold( iter );
		for( Object *them = iter->first(); them != NULL; them = iter->next() )
		{
			if( them->isKindOf( KINDOF_STRUCTURE ) || them->isKindOf( KINDOF_MINE ) )
				continue;

			DamageInfo damageInfo;
			damageInfo.in.m_amount = damage;
			damageInfo.in.m_sourceID = base->getID();
			damageInfo.in.m_damageType = DAMAGE_PENALTY;	// the one type peace time lets through
			damageInfo.in.m_deathType = DEATH_BURNED;
			them->attemptDamage( &damageInfo );
		}
	}
}

/* A civilian building is nobody's property and everybody's cover.  Infantry take one, get burned
	 out of it, and the next squad inherits a wreck: no dozer will ever touch it, because a neutral
	 building is on no player's build list and a captured one is not on its captor's either.  The
	 same goes for the tech buildings a match is fought over - an oil derrick changes hands four
	 times and spends the rest of the game at a tenth of its health.

	 So they mend themselves.  Ten seconds without a hit and the walls go back up, a fixed fraction
	 of full health a second, whether the building is standing empty, holding somebody's riflemen or
	 flying somebody's flag.  Slowly, and not while the fight is still going on: at two seconds and
	 three percent a second a hospital cleared with a flamethrower was whole again before the squad
	 that cleared it had walked over to it, so taking a building off somebody bought you nothing.

	 Once a second, on the building's turn.  Tech buildings and garrisonable structures are the
	 test; KINDOF_CAPTURABLE is not, because it sits on every faction structure as well - Black Lotus
	 takes those - and would hand every command center on the map a free repair crew. */
static void neutralBuildingRepair( Object *obj )
{
	const UnsignedInt quietFrames = 10 * LOGICFRAMES_PER_SECOND;
	const Real repairFractionPerSecond = 0.0125f;

	if( !obj->isKindOf( KINDOF_STRUCTURE ) || obj->isEffectivelyDead() )
		return;
	if( obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
		return;

	ContainModuleInterface *contain = obj->getContain();
	const Bool mendsItself = obj->isKindOf( KINDOF_TECH_BUILDING )
												|| obj->isKindOf( KINDOF_TECH_BASE_DEFENSE )
												|| ( contain != NULL && contain->isGarrisonable() );
	if( !mendsItself )
		return;

	BodyModuleInterface *body = obj->getBodyModule();
	if( body->getHealth() >= body->getMaxHealth() )
		return;
	if( body->getLastDamageTimestamp() + quietFrames > TheGameLogic->getFrame() )
		return;

	obj->attemptHealing( body->getMaxHealth() * repairFractionPerSecond, obj );
}

/** A unit that can still take something off a wreck besides the money in it. */
static Bool wantsSalvageUpgrade( const Object *obj )
{
	if( obj->isKindOf( KINDOF_WEAPON_SALVAGER ) && !obj->testWeaponSetFlag( WEAPONSET_CRATEUPGRADE_TWO ) )
		return TRUE;
	if( obj->isKindOf( KINDOF_ARMOR_SALVAGER ) && !obj->testArmorSetFlag( ARMORSET_CRATE_UPGRADE_TWO ) )
		return TRUE;

	return FALSE;
}

/** A unit that blows itself up with its own weapon spends its whole life on one target, and a crate
	 is not that target. */
static Bool diesUsingItsOwnWeapon( const Object *obj )
{
	for( Int slot = PRIMARY_WEAPON; slot < WEAPONSLOT_COUNT; ++slot )
	{
		const Weapon *weapon = obj->getWeaponInWeaponSlot( (WeaponSlotType)slot );
		if( weapon != NULL && ( weapon->getTemplate()->getAffectsMask() & WEAPON_KILLS_SELF ) != 0 )
			return TRUE;
	}

	return FALSE;
}

/* The states that take a detour for a crate and then carry on with the order they had. Each of
	 these machines asks checkForCrateToPickup once a cycle and steps into a pick-up state of its own,
	 which is how a unit that kills something walks over the wreck without losing its place. A unit in
	 one of them is told about the crate rather than ordered to it, so nothing it was doing is lost -
	 and that is the only thing the computer's own units are ever in, because the computer keeps every
	 team on an order and none of them is ever idle. */
static Bool detoursForACrate( const AIUpdateInterface *ai )
{
	switch( ai->getCurrentStateID() )
	{
		case AI_GUARD:
		case AI_GUARD_RETALIATE:
		case AI_GUARD_TUNNEL_NETWORK:
		case AI_HUNT:
		case AI_ATTACK_SQUAD:
		case AI_ATTACK_MOVE_TO:
		case AI_ATTACKFOLLOW_WAYPOINT_PATH_AS_INDIVIDUALS:
		case AI_ATTACKFOLLOW_WAYPOINT_PATH_AS_TEAM:
			return TRUE;
	}

	return FALSE;
}

/** Is anything hostile close enough to this unit to be its problem right now? */
static Bool hasEnemyInSight( Object *obj )
{
	PartitionFilterAlive alive;
	PartitionFilterRelationship enemies( obj, PartitionFilterRelationship::ALLOW_ENEMIES );
	PartitionFilter *filters[] = { &alive, &enemies, NULL };

	return ThePartitionManager->getClosestObject( obj, obj->getVisionRange(), FROM_CENTER_2D, filters ) != NULL;
}

/* Somebody goes and gets the salvage.  A crate dropped by a wreck is money and a free upgrade lying
	 on the ground, and the game asked you to notice it, work out which of your units was allowed to
	 take it, and drive that one over it by hand, in the middle of the fight that made it.  Nobody
	 does that, so most salvage on most maps timed out where it fell.

	 Whoever is standing nearest goes and takes it, once a second.  A unit that can still be upgraded
	 off it wins over one that cannot, however far back it is standing, because the upgrade is worth
	 more than the walk; failing that the nearest unit takes the cash.

	 Only a computer player's units are sent.  A human's units stay where the human put them and
	 pick salvage up when the human drives them over it.

	 How it is sent depends on what it was doing.  An idle unit is ordered to the crate and then walks
	 back to the spot it left - idle is not the same as free, which is what the first version of this
	 got wrong.  A line of infantry dug in across a road is idle, every one of them, and a fight in
	 front of it makes wrecks: the line walked off to collect them and never came back, and the
	 position was lost to the crates it had just earned.  So it goes and returns, nobody with an enemy
	 in sight leaves at all, and the call radius is short enough that the walk costs seconds.

	 A unit that is busy is told about the crate instead, and its own state machine takes the detour
	 between one cycle and the next and then carries on with the order it had.  That is the path the
	 computer's units take, and the only one they can: the computer keeps every team on an order, so
	 not one of its units is ever idle and the whole pass used to walk straight past them.  Measured
	 on a brutal match: one crate, three of its rebels standing inside a hundred and fifty of it for
	 thirty-one seconds, none of them idle for a single frame, and the crate timed out where it lay.

	 A dozer and a harvester are left alone: both have a job of their own that earns more than the
	 crate does.  An aircraft is left alone too, because a crate cannot be claimed from the air, and
	 so is anything that dies when it fires - a terrorist is worth more than every crate on the map. */
static void salvageCrateCall( Object *crate )
{
	const Real SALVAGE_CALL_RADIUS = 150.0f;

	if( !crate->isSalvageCrate() || crate->isDestroyed() )
		return;

	PartitionFilterAlive alive;
	PartitionFilterSameMapStatus sameMap( crate );
	PartitionFilter *filters[] = { &alive, &sameMap, NULL };

	SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( crate, SALVAGE_CALL_RADIUS,
																					FROM_CENTER_2D, filters, ITER_SORTED_NEAR_TO_FAR );
	MemoryPoolObjectHolder hold( iter );

	Object *collector = NULL;
	Bool collectorUpgrades = FALSE;
	Bool collectorIsIdle = FALSE;
	for( Object *them = iter->first(); them != NULL; them = iter->next() )
	{
		if( them->isKindOf( KINDOF_STRUCTURE ) || them->isKindOf( KINDOF_AIRCRAFT ) )
			continue;
		if( them->isKindOf( KINDOF_DOZER ) || them->isKindOf( KINDOF_HARVESTER ) )
			continue;
		if( them->isContained() || them->isEffectivelyDead() || them->isNeutralControlled() )
			continue;
		AIUpdateInterface *ai = them->getAI();
		if( ai == NULL )
			continue;
		const Bool idle = ai->isIdle();
		if( !idle && !detoursForACrate( ai ) )
			continue;
		if( diesUsingItsOwnWeapon( them ) )
			continue;

		const Player *owner = them->getControllingPlayer();
		if( owner == NULL || crate->getShroudedStatus( owner->getPlayerIndex() ) >= OBJECTSHROUD_FOGGED )
			continue;
		// a human's units go where the human sends them; only the computer's are sent for salvage,
		// and only on an official or random map: in a mission, a Challenge or on a player's own map
		// the computer plays EA's game, which never went for a crate on its own
		if( !owner->isForkMapComputer() )
			continue;

		const Bool upgrades = wantsSalvageUpgrade( them );
		if( collector == NULL || ( upgrades && !collectorUpgrades ) )
		{
			collector = them;
			collectorUpgrades = upgrades;
			collectorIsIdle = idle;
		}

		// the iterator runs near to far, so the first one that can be upgraded is the best answer
		if( collectorUpgrades )
			break;
	}

	if( collector == NULL )
		return;

	if( !collectorIsIdle )
	{
		// its own machine picks the moment and puts it back on the order it had
		collector->getAI()->notifyCrate( crate->getID() );
		return;
	}

	if( hasEnemyInSight( collector ) )
		return;

	const Coord3D post = *collector->getPosition();
	collector->getAI()->aiMoveToPosition( crate->getPosition(), CMD_FROM_AI );
	collector->getAI()->friend_setSalvageReturnPosition( &post );
}

/* The once-a-second work, one object at a time.  An object's turn is the frame of the second its ID
	 falls on, never all of them on the frame that divides by sixty: with this pass on one frame, a
	 frame of the second was ten times as likely to run past 13 ms as any other.  The count of turns a
	 frame comes out of the object list and nothing else, so every machine and every replay takes the
	 same turns on the same frames. */
// 2026-11-20: as in Zero Hour, nobody is sent to fetch salvage, the computer's units included
static Bool s_sendForSalvage = FALSE;

static void oncePerSecondTurn( Object *obj )
{
	neutralBuildingRepair( obj );
	if( s_sendForSalvage )
		salvageCrateCall( obj );
}

/// (G155) the row from the list: a load turned the list round
void GameLogic::makeObjectRow( void )
{
	dropObjectRow();
	for( Object *obj = m_objList; obj != NULL; obj = obj->getNextObject() )
		m_objRow.push_back( obj );
	std::reverse( m_objRow.begin(), m_objRow.end() );
	for( size_t i = 0; i < m_objRow.size(); ++i )
		m_objRow[ i ]->friend_setRowPlace( (Int)i );
}

/* (G155, exact) Fourteen thousand objects a tick were fetched one after another to be asked whether they are disabled and whether
	 this is their thirtieth of the second.  The logic's helpers ask them, a stretch of the row each; those that say yes - some five
	 hundred - are seen to here, in the list's order, and asked again on their turn, since one of them may have changed the next. */
namespace
{
	struct ObjectRowJob
	{
		Object *const *row;
		UnsignedByte *says;
		Int count;
		UnsignedInt turn;
	};

	void objectRowJob( Int index, void *context )
	{
		const ObjectRowJob *job = (const ObjectRowJob *)context;
		enum { ROW_AHEAD = 8 };
		if( index + ROW_AHEAD < job->count )
			Object::prefetchForRow( job->row[ index + ROW_AHEAD ] );
		const Object *obj = job->row[ index ];
		job->says[ index ] = obj != NULL && ( obj->isDisabled() || (UnsignedInt)obj->getID() % LOGICFRAMES_PER_SECOND == job->turn );
	}
}

void GameLogic::disabledAndOncePerSecond( void )
{
	if( m_objRowGone > 1024 && m_objRowGone > (Int)m_objRow.size() / 4 )
	{
		size_t to = 0;
		for( size_t from = 0; from < m_objRow.size(); ++from )
			if( m_objRow[ from ] != NULL )
			{
				m_objRow[ from ]->friend_setRowPlace( (Int)to );
				m_objRow[ to++ ] = m_objRow[ from ];
			}
		m_objRow.resize( to );
		m_objRowGone = 0;
	}
	const Int count = (Int)m_objRow.size();
	if( count == 0 )
		return;
	if( (Int)m_objRowSays.size() < count )
		m_objRowSays.resize( count + 4096 );
	ObjectRowJob job = { &m_objRow[ 0 ], &m_objRowSays[ 0 ], count, m_frame % LOGICFRAMES_PER_SECOND };
	LogicJobs::parallel_for( count, 256, objectRowJob, &job );
	for( Int i = count - 1; i >= 0; --i )		// the list's head first
	{
		if( !m_objRowSays[ i ] )
			continue;
		Object *obj = m_objRow[ i ];
		if( obj == NULL )
			continue;
		if( obj->isDisabled() )
			obj->checkDisabledStatus();
		if( (UnsignedInt)obj->getID() % LOGICFRAMES_PER_SECOND == job.turn )
			oncePerSecondTurn( obj );
	}
}

/* Tech building respawn, asked for in GitHub #23.  In the retail game an oil derrick blown up in
	 the first fight is gone for the rest of the match, and so is everything the map had put there
	 to fight over.  With the lobby's option on, TechBuildingBehavior::onDie writes the building
	 down, and once the delay has run out a neutral one of the same kind stands on the same spot,
	 full health and waiting for an engineer.

	 A derrick, a refinery, a hospital and an artillery platform die into a ruin that KeepObjectDie
	 keeps; the ruin goes when the new building comes.  The two pads die with DestroyDie and leave
	 nothing.  Either way the spot has to be empty first.  Anything a player built there, a tank
	 parked on the ruin or a squad standing in the yard holds the respawn back, and it tries again
	 every second until they are gone, so a building never comes up around somebody's units. */
void GameLogic::scheduleTechRespawn( const Object *ruin )
{
	if( m_techRespawnDelay == 0 )
		return;

	PendingTechBuilding pending;
	pending.m_template = ruin->getTemplate();
	pending.m_position = *ruin->getPosition();
	pending.m_angle = ruin->getOrientation();
	pending.m_ruinID = ruin->getID();
	pending.m_dueFrame = m_frame + m_techRespawnDelay;
	m_pendingTechBuildings.push_back( pending );
	DEBUG_LOG(("TECH RESPAWN frame %d %s down at (%.0f, %.0f), due frame %d\n", m_frame,
		pending.m_template->getName().str(), pending.m_position.x, pending.m_position.y, pending.m_dueFrame));
}

/** Would a building of this kind here stand on something?  Shrubbery, rubble, mines and whatever is
	 in the air are what a dozer would build over as well (BuildAssistant::isRemovableForConstruction).
	 What holds it back is anything that can move away and any building a player owns. */
static Bool techBuildingSpotIsTaken( const ThingTemplate *building, const Coord3D *position, Real angle, ObjectID ruinID )
{
	const GeometryInfo &footprint = building->getTemplateGeometryInfo();
	SimpleObjectIterator *iter = ThePartitionManager->iterateObjectsInRange( position, footprint.getBoundingCircleRadius(),
																																					FROM_BOUNDINGSPHERE_2D );
	MemoryPoolObjectHolder hold( iter );
	for( Object *them = iter->first(); them != NULL; them = iter->next() )
	{
		if( them->getID() == ruinID || them->isEffectivelyDead() || them->isAirborneTarget() )
			continue;
		if( them->isKindOf( KINDOF_INERT ) || them->isKindOf( KINDOF_MINE )
				|| them->isKindOf( KINDOF_SHRUBBERY ) || them->isKindOf( KINDOF_CLEARED_BY_BUILD ) )
			continue;
		// the map's own civilian buildings and walls stood there with the first one, sometimes touching it
		if( them->isKindOf( KINDOF_IMMOBILE ) && !them->getControllingPlayer()->isPlayableSide() )
			continue;

		if( ThePartitionManager->geomCollidesWithGeom( them->getPosition(), them->getGeometryInfo(), them->getOrientation(),
																									 position, footprint, angle ) )
			return TRUE;
	}

	return FALSE;
}

void GameLogic::techRespawnTick( void )
{
	if( m_pendingTechBuildings.empty() || m_frame % LOGICFRAMES_PER_SECOND != 0 )
		return;

	for( size_t i = 0; i < m_pendingTechBuildings.size(); )
	{
		const PendingTechBuilding pending = m_pendingTechBuildings[ i ];
		if( pending.m_dueFrame > m_frame )
		{
			++i;
			continue;
		}

		// a load hands out IDs again from the highest one alive, so the ID of a ruin that is gone can
		// name a newer unit; only a dead one of the same kind is the ruin
		Object *ruin = findObjectByID( pending.m_ruinID );
		if( ruin != NULL && ( ruin->getTemplate() != pending.m_template || !ruin->isEffectivelyDead() ) )
			ruin = NULL;

		if( techBuildingSpotIsTaken( pending.m_template, &pending.m_position, pending.m_angle,
																 ruin != NULL ? ruin->getID() : INVALID_ID ) )
		{
			++i;
			continue;
		}

		m_pendingTechBuildings.erase( m_pendingTechBuildings.begin() + i );

		if( ruin != NULL )
		{
			// pathfind cells are a flag, not a count: the ruin gives its back before the building marks
			// its own, or the ruin's destructor would clear the building's (ReplaceObjectUpgrade does the same)
			TheAI->pathfinder()->removeObjectFromPathfindMap( ruin );
			destroyObject( ruin );
		}

		Object *building = TheThingFactory->newObject( pending.m_template, ThePlayerList->getNeutralPlayer()->getDefaultTeam() );
		building->setOrientation( pending.m_angle );
		building->setPosition( &pending.m_position );
		building->setLayer( TheTerrainLogic->getLayerForDestination( &pending.m_position ) );
		for( BehaviorModule **m = building->getBehaviorModules(); *m; ++m )
		{
			CreateModuleInterface *create = (*m)->getCreate();
			if( create )
				create->onBuildComplete();
		}
		TheAI->pathfinder()->addObjectToPathfindMap( building );
		DEBUG_LOG(("TECH RESPAWN frame %d %s back at (%.0f, %.0f), %d frames late\n", m_frame,
			pending.m_template->getName().str(), pending.m_position.x, pending.m_position.y, m_frame - pending.m_dueFrame));
	}
}

/* 2026-11-22 (v140): the replay trace.  A replay played on after a jump went its own way two
	 frames after a unit died, in state no save holds, and the log of the run-through it is checked
	 against is cut away by the time the check runs.  So inside a few short windows of frames the logic
	 writes a line for each thing it does - each update module it runs, each group it makes, each
	 command, script, path request, goal, state change and death - to its own file, and the two runs
	 can be laid side by side.  The windows are read once from Save\ReplayTrace-frames.txt, a pair of
	 frames "first last" a line; with no such file there is no trace and nothing else runs.  The lines
	 go to Save\ReplayTrace.txt, started afresh by each run of the game, with a LOAD line at every load.
	 It only writes: nothing in the game reads any of it back. */
Bool TheReplayTraceOn = FALSE;
thread_local Bool TheReplayTraceMuted = FALSE;		// (G81) see GameLogic.h
Bool TheReplayTraceLooks = FALSE;		// 2026-12-02: inside a hash window or a full one
static std::vector< std::pair< UnsignedInt, UnsignedInt > > theReplayTraceWindows;
static std::vector< std::pair< UnsignedInt, UnsignedInt > > theReplayHashWindows;	// 2026-12-02: Save\ReplayTrace-hash-frames.txt
static std::vector< UnsignedInt > theReplayTraceLookIDs;	// 2026-12-02: Save\ReplayTrace-look-ids.txt, the lookers whose sight is written cell by cell

Bool replayTraceLookDetail( UnsignedInt id )
{
	if( !TheReplayTraceLooks )
		return FALSE;
	for( size_t i = 0; i < theReplayTraceLookIDs.size(); ++i )
		if( theReplayTraceLookIDs[ i ] == id )
			return TRUE;
	return FALSE;
}
static Bool theReplayTraceRead = FALSE;
static FILE *theReplayTraceFile = NULL;

static void replayTraceStartFrame( UnsignedInt frame )
{
	if( !theReplayTraceRead && TheGlobalData )
	{
		theReplayTraceRead = TRUE;
		AsciiString path = TheGlobalData->getPath_UserData();
		path.concat( "Save\\ReplayTrace-frames.txt" );
		FILE *in = fopen( path.str(), "r" );
		if( in )
		{
			unsigned int first, last;
			while( fscanf( in, "%u %u", &first, &last ) == 2 )
				theReplayTraceWindows.push_back( std::make_pair( (UnsignedInt)first, (UnsignedInt)last ) );
			fclose( in );
		}
		// 2026-12-02: windows with only the shroud's hash and every look, unlook and undone look
		AsciiString hashPath = TheGlobalData->getPath_UserData();
		hashPath.concat( "Save\\ReplayTrace-hash-frames.txt" );
		FILE *hashIn = fopen( hashPath.str(), "r" );
		if( hashIn )
		{
			unsigned int first, last;
			while( fscanf( hashIn, "%u %u", &first, &last ) == 2 )
				theReplayHashWindows.push_back( std::make_pair( (UnsignedInt)first, (UnsignedInt)last ) );
			fclose( hashIn );
		}
		AsciiString idsPath = TheGlobalData->getPath_UserData();
		idsPath.concat( "Save\\ReplayTrace-look-ids.txt" );
		FILE *idsIn = fopen( idsPath.str(), "r" );
		if( idsIn )
		{
			unsigned int id;
			while( fscanf( idsIn, "%u", &id ) == 1 )
				theReplayTraceLookIDs.push_back( (UnsignedInt)id );
			fclose( idsIn );
		}
		if( !theReplayTraceWindows.empty() || !theReplayHashWindows.empty() )
		{
			AsciiString out = TheGlobalData->getPath_UserData();
			out.concat( "Save\\ReplayTrace.txt" );
			theReplayTraceFile = fopen( out.str(), "w" );
			DEBUG_LOG(( "REPLAY TRACE: %d windows, to %s%s\n", (Int)theReplayTraceWindows.size(), out.str(),
				theReplayTraceFile ? "" : " (could not be opened)" ));
		}
	}
	Bool on = FALSE;
	if( theReplayTraceFile )
	{
		for( size_t i = 0; i < theReplayTraceWindows.size(); ++i )
			if( frame >= theReplayTraceWindows[ i ].first && frame <= theReplayTraceWindows[ i ].second )
				on = TRUE;
	}
	Bool looks = on;
	if( theReplayTraceFile )
	{
		for( size_t i = 0; i < theReplayHashWindows.size(); ++i )
			if( frame >= theReplayHashWindows[ i ].first && frame <= theReplayHashWindows[ i ].second )
				looks = TRUE;
	}
	if( ( TheReplayTraceOn || TheReplayTraceLooks ) && !on && !looks )
		fflush( theReplayTraceFile );
	TheReplayTraceOn = on;
	TheReplayTraceLooks = looks;
	if( looks && !on )
		replayTrace( "F %u", frame );
	if( looks && ThePartitionManager )
		ThePartitionManager->traceShroudState();
	if( looks && TheTerrainLogic )
	{
		for( Bridge *bridge = TheTerrainLogic->getFirstBridge(); bridge; bridge = bridge->getNext() )
			replayTrace( "BR %u s%d c%d", (UnsignedInt)bridge->peekBridgeInfo()->bridgeObjectID, (Int)bridge->peekBridgeInfo()->curDamageState,
				(Int)bridge->peekBridgeInfo()->damageStateChanged );
	}
	if( on )
	{
		replayTrace( "F %u", frame );
		// 2026-12-02: the logic random numbers' state as the frame starts
		const GameLogicRandomState r = GetGameLogicRandomState();
		replayTrace( "R %08X %08X %08X %08X %08X %08X %08X", r.seed[ 0 ], r.seed[ 1 ], r.seed[ 2 ], r.seed[ 3 ], r.seed[ 4 ], r.seed[ 5 ], r.baseSeed );
		if( TheAI && TheAI->pathfinder() )
			TheAI->pathfinder()->traceAircraftGoals( "F" );
		/* 2026-12-02: every object's and every other part's whole saved state as one checksum each, the
			 pathfinder's own state with them; and on a window's first frame a copy of it all, laid beside the copy
			 of the first time this frame started (a jump back to it) with what differs logged.  InGameUI.cpp. */
		extern void InGameUI_traceDeepState( void );
		extern void InGameUI_traceProbeFrame( UnsignedInt frame );
		InGameUI_traceDeepState();
		for( size_t i = 0; i < theReplayTraceWindows.size(); ++i )
		{
			if( frame == theReplayTraceWindows[ i ].first )
			{
				InGameUI_traceProbeFrame( frame );
				break;
			}
		}
	}
}

Bool replayTraceIsOpen( void )
{
	return theReplayTraceFile != NULL;
}

void replayTrace( const char *format, ... )
{
	if( theReplayTraceFile == NULL )
		return;
	va_list args;
	va_start( args, format );
	vfprintf( theReplayTraceFile, format, args );
	va_end( args );
	fputc( '\n', theReplayTraceFile );
}

/// 2026-11-23 (Multi-Core 1): the logic's own time, summed for the replay's time line (InGameUI.cpp)
Int64 TheLogicUpdateTicksTotal = 0;
Int TheLogicUpdateCount = 0;

#ifdef DEBUG_LOGGING
static void logCrateCensus( Object *objList, UnsignedInt frame );	// (G95b) logging only, below
static void logStuckCensus( Object *objList, UnsignedInt frame );	// (G117b) logging only, below
static UnsignedInt s_censusDue = 0;		// (G389) the tick they are due for: when it is over
static void probeBikes( Object *objList, UnsignedInt frame );			// (G310) test runs only, below
#endif

// ------------------------------------------------------------------------------------------------
/* The weapons' status is the last phase's long run: a module for every armed object, due on every frame, and nearly none of
	 them has anything to show.  They lie side by side on the schedule, so the helpers ask the question of all of them at
	 once, each of its own object and its own weapons (Object::weaponStatusHasNews), and those with news run here, in their
	 order.  Nothing one of them does is anything another one asks about, so it all comes out as it would one by one. */
enum { STATUS_GONE, STATUS_LATER, STATUS_QUIET, STATUS_NEWS };
struct ScheduledStatusRun
{
	const ScheduleEntry *entries;
	const ScheduleSlot *slots;
	UnsignedByte *answers;
	UnsignedInt now;
};
static void scheduledStatusJob( Int index, void *context )
{
	const ScheduledStatusRun &run = *(const ScheduledStatusRun *)context;
	const ScheduleEntry &entry = run.entries[ index ];
	const ScheduleSlot &s = run.slots[ entry.slot ];
	UnsignedByte answer = STATUS_GONE;
	if( s.ticket == entry.ticket && s.module != NULL )
	{
		UpdateModulePtr u = s.module;
		if( u->friend_getNextCallFrame() > run.now )
			answer = STATUS_LATER;
		else
		{
			Object *obj = const_cast< Object * >( u->friend_getObject() );
			const DisabledMaskType dis = obj->getDisabledFlags();
			answer = STATUS_QUIET;
			if( ( !dis.any() || u->getDisabledTypesToProcess().testForAll( dis ) ) && obj->weaponStatusHasNews( run.now ) )
				answer = STATUS_NEWS;
			u->friend_setNextCallFrame( run.now + 1 );		// every frame, as its update says
		}
	}
	run.answers[ index ] = answer;
}

void GameLogic::runScheduledWeaponStatus( UnsignedInt now )
{
#ifdef DEBUG_LOGGING
	const Int64 started = Clock_Ticks();
#endif
	const Int from = m_scheduleStatusFrom;
	const Int count = m_scheduleStatusTo - from;
	m_scheduleAt = m_scheduleStatusTo;
	m_scheduleStatusFrom = m_scheduleStatusTo = -1;
	m_scheduleStatusAnswers.resize( count );
	ScheduledStatusRun run = { &m_scheduleNow[ from ], &m_scheduleSlots[ 0 ], &m_scheduleStatusAnswers[ 0 ], now };
	LogicJobs::parallel_for( count, 64, scheduledStatusJob, &run );
	for( Int i = 0; i < count; ++i )
	{
		const UnsignedByte answer = m_scheduleStatusAnswers[ i ];
		if( answer == STATUS_GONE )
			continue;
		const Int slot = m_scheduleNow[ from + i ].slot;
		UpdateModulePtr u = m_scheduleSlots[ slot ].module;
		m_scheduleSlots[ slot ].at = SCHEDULE_NONE;
		if( answer == STATUS_NEWS )
			const_cast< Object * >( u->friend_getObject() )->adjustModelConditionForWeaponStatus();
		if( answer == STATUS_LATER )
			queueScheduled( slot, u->friend_getNextCallFrame(), FALSE );
		else
			queueScheduled( slot, now + 1, TRUE );
	}
#ifdef DEBUG_LOGGING
	theModuleUpdateCount += count;
	if( theModulesTimed )
		addModuleProfile( NAMEKEY( "ObjectWeaponStatusHelper" ), Clock_Ticks() - started, 0 );
#endif
}

// ------------------------------------------------------------------------------------------------
/* (G139, rules generation 44) The physics of a tick.  It is a phase of its own on the schedule, after every AI has decided and
	 before anything else runs, and a body's step concerns nothing but the body, its drawable and what the ground is like under
	 it - for all but the few that are thrown about, land or die of it.  So the helpers take all the others' steps at once
	 (PhysicsBehavior::updateOnHelper), as Recoil moves its ground units (GroundMoveSystem), and the logic thread then walks the
	 phase in its order: a step the helpers left is run as ever, and of one they took it sees to what is not the body's own -
	 the partition's list of what moved, the pathfinder's cell, the trigger areas, the kill zones, what it carries.
	 The rules are new because a step taken early does not see what a step run before it on the logic thread did to its body
	 (a wreck that comes down on it): that push goes into its next one. */
struct PhysicsOnHelpersRun
{
	const ScheduleEntry *entries;
	const ScheduleSlot *slots;
	MoveLeft *left;
	UnsignedInt now;
	NameKeyType physics;
	Int count;
};

/// (G194, exact) so many bodies a helper takes at a time
enum { BODIES_A_CLAIM = 48 };

/** (G194, exact) What the steps of the bodies ahead will read, asked for in time - each body lies somewhere else in memory, and its
	* step was a row of waits: the body's own lines, then its object's, then what hangs on that.  Only of the helper's own claim: the
	* next one's bodies are another's to write.  Hints: nothing is changed by them. */
static inline void askForBodiesAhead( const PhysicsOnHelpersRun &run, Int index )
{
	enum { OWN = 9, OBJECT = 6, SATELLITES = 3 };
	const Int end = min( run.count, ( index / BODIES_A_CLAIM + 1 ) * BODIES_A_CLAIM );
	for( Int ahead = index % BODIES_A_CLAIM == 0 ? index : index + OWN; ahead < end && ahead <= index + OWN; ++ahead )
	{
		GL_PREFETCH( &run.slots[ run.entries[ ahead ].slot ] );
		askForLines( run.entries[ ahead ].module, 256 );
	}
	if( index + OBJECT < end )
	{
		const ScheduleEntry &entry = run.entries[ index + OBJECT ];
		if( run.slots[ entry.slot ].ticket == entry.ticket )
			entry.module->friend_getObject()->prefetchForMove();
	}
	if( index + SATELLITES < end )
	{
		const ScheduleEntry &entry = run.entries[ index + SATELLITES ];
		if( run.slots[ entry.slot ].ticket == entry.ticket )
		{
			const Object *obj = entry.module->friend_getObject();
			obj->prefetchSatellites();
			askForPlace( obj );
			if( obj->getAI() != NULL )
				AIUpdateInterface::prefetchBlock( obj->getAI() );
		}
	}
}

#ifdef DEBUG_LOGGING
extern UnsignedInt TheDriveStepsPutOff;		// AIUpdate.cpp
#endif
void GameLogic::physicsOnHelperJob( Int index, void *context )
{
	const PhysicsOnHelpersRun &run = *(const PhysicsOnHelpersRun *)context;
	askForBodiesAhead( run, index );
	MoveLeft &left = run.left[ index ];
	left.what = 0;
	const ScheduleEntry &entry = run.entries[ index ];
	const ScheduleSlot &s = run.slots[ entry.slot ];
	if( s.ticket != entry.ticket || s.module == NULL )
		return;
	UpdateModulePtr u = s.module;
	if( u->friend_getNextCallFrame() > run.now || u->getModuleNameKey() != run.physics )
		return;		// a train's cars have a physics of their own
	Object *obj = const_cast< Object * >( u->friend_getObject() );
	left.object = obj;
	left.partition = obj->friend_getPartitionData();
	left.drift = 0.0f;
	left.drawable = INVALID_DRAWABLE_ID;
	LatchRestore<Bool> inUpdateLatch( s_isInUpdate, TRUE );		// this thread's: the heights are kept, the drawable's work waits, as in the sweep
	AIUpdateInterface *ai = obj->getAI();
	if( ai != NULL && ai->hasDriveStep( run.now ) )
	{
		// (G163) the step of its driving first; both are told as one move, and where the physics is the logic thread's the first alone
		Thing::Place before;
		obj->takePlace( before );
		const UnsignedInt drove = ai->makeDriveStep() | MoveLeft::DROVE;
		if( static_cast< PhysicsBehavior * >( u )->updateOnHelper( left, &before ) )
		{
			if( ( left.what & MoveLeft::SLEEPS ) == 0 )
				u->friend_setNextCallFrame( run.now + 1 );
		}
		else
			obj->moveOnHelper( before, left );
		left.what |= drove;
		return;
	}
	if( static_cast< PhysicsBehavior * >( u )->updateOnHelper( left ) && ( left.what & MoveLeft::SLEEPS ) == 0 )
		u->friend_setNextCallFrame( run.now + 1 );
}

/* (G171, rules generation 50) Where a unit on the road is going was worked out at the end of its own turn: whether it gets on, the next
	 point of its route, who is round it and in its way.  It reads its neighbours and writes itself, and no unit moves before the
	 physics: so once the last unit's turn is over, all of them do it at once.  The one thing a unit reads of another that the
	 other's steering writes is how far that one has to go: every unit notes its own first.  Then the logic thread, in the order of
	 their turns, does what of it concerns others.  As Recoil's GroundMoveSystem does (UpdateTraversalPlan). */
void GameLogic::steerLater( AIUpdateInterface *ai )
{
	SteerLeft left = { ai, 0, LAYER_GROUND };
	m_steerLater.push_back( left );
}

void GameLogic::noteSteerRankJob( Int index, void *context )
{
	LatchRestore<Bool> heightsKept( s_isInUpdate, TRUE );		// this thread's: its own height is kept
	( (SteerLeft *)context )[ index ].ai->noteSteerRank();
}

void GameLogic::steerOnHelperJob( Int index, void *context )
{
	LatchRestore<Bool> heightsNotKept( s_isInUpdate, FALSE );		// this thread's, the logic thread's too: a neighbour's height is only read
	PartitionManager::WalksItself walks;
	SteerLeft &left = ( (SteerLeft *)context )[ index ];
	left.ai->steerOnHelper( left );
}

void GameLogic::steerOnHelpers( void )
{
	const Int count = (Int)m_steerLater.size();
	if( count == 0 )
		return;
#ifdef DEBUG_LOGGING
	const Int64 started = Clock_Ticks();
#endif
	LogicJobs::parallel_for( count, 32, noteSteerRankJob, &m_steerLater[ 0 ] );
	if( TheReplayTraceOn )
	{
		for( Int i = 0; i < count; ++i )
			steerOnHelperJob( i, &m_steerLater[ 0 ] );		// the trace has them one after the other
	}
	else
		LogicJobs::parallel_for( count, 8, steerOnHelperJob, &m_steerLater[ 0 ] );
#ifdef DEBUG_LOGGING
	const Int64 steered = Clock_Ticks();
	UnsignedInt left = 0, rescues = 0;
#endif
	for( Int i = 0; i < count; ++i )
	{
		if( m_steerLater[ i ].what == 0 )
			continue;
#ifdef DEBUG_LOGGING
		++left;
		if( m_steerLater[ i ].what & SteerLeft::RESCUE )
			++rescues;
#endif
		m_steerLater[ i ].ai->seeToSteerLeft( m_steerLater[ i ] );
	}
	m_steerLater.clear();
#ifdef DEBUG_LOGGING
	{
		static UnsignedInt s_lastLine = 0, s_ticks = 0, s_units = 0, s_left = 0, s_rescues = 0;
		static Int64 s_steering = 0, s_seeing = 0;
		++s_ticks;
		s_units += (UnsignedInt)count;
		s_left += left;
		s_rescues += rescues;
		s_steering += steered - started;
		s_seeing += Clock_Ticks() - steered;
		if( m_frame < s_lastLine )
			s_lastLine = 0;
		if( m_frame >= s_lastLine + 900 )
		{
			s_lastLine = m_frame;
			const double ms = 1000.0 / (double)Clock_Ticks_Per_Second() / (double)s_ticks;
			DEBUG_LOG(( "STEERED ON HELPERS frame %u: a tick %u units in %.3f ms, %u of them with something to see to (%.1f stuck ones that need others to move) in %.3f ms\n",
				m_frame, s_units / s_ticks, (double)s_steering * ms, s_left / s_ticks, (double)s_rescues / s_ticks, (double)s_seeing * ms ));
			s_ticks = s_units = s_left = s_rescues = 0;
			s_steering = s_seeing = 0;
		}
	}
#endif
}

void GameLogic::runPhysicsOnHelpers( UnsignedInt now )
{
#ifdef DEBUG_LOGGING
	const Int64 started = Clock_Ticks();
#endif
	static const NameKeyType s_physics = NAMEKEY( "PhysicsBehavior" );
	const Int count = m_schedulePhysicsTo - m_schedulePhysicsFrom;
	steerOnHelpers();		// (G171)
	m_schedulePhysicsDone = TRUE;
	ThePartitionManager->endQueriesAhead();		// (G134) all that moves is about to
	m_schedulePhysicsLeft.resize( count );
	PhysicsOnHelpersRun run = { &m_scheduleNow[ m_schedulePhysicsFrom ], &m_scheduleSlots[ 0 ], &m_schedulePhysicsLeft[ 0 ], now, s_physics, count };
	LogicJobs::parallel_for( count, BODIES_A_CLAIM, physicsOnHelperJob, &run );		// inline, in order, without helpers: the same steps
	m_schedulePhysicsDataSets = Object::friend_getPartitionDataSets();
#ifdef DEBUG_LOGGING
	if( theModulesTimed )
		addModuleProfile( s_physics, Clock_Ticks() - started, 0 );
	static UnsignedInt s_lastLine = 0, s_ticks = 0, s_bodies = 0, s_done = 0, s_others = 0, s_asleep = 0;
	static UnsignedInt s_notYet = 0, s_bounces = 0, s_falls = 0, s_lands = 0, s_cells = 0, s_areas = 0, s_loads = 0, s_drove = 0;
	++s_ticks;
	s_bodies += (UnsignedInt)count;
	for( Int i = 0; i < count; ++i )
	{
		const UnsignedInt what = m_schedulePhysicsLeft[ i ].what;
		if( ( what & MoveLeft::DONE ) != 0 )
			++s_done;
		if( ( what & MoveLeft::OTHERS ) != 0 )
			++s_others;
		if( ( what & MoveLeft::SLEEPS ) != 0 )
			++s_asleep;
		if( ( what & MoveLeft::NOT_YET ) != 0 )
			++s_notYet;
		if( ( what & MoveLeft::BOUNCES ) != 0 )
			++s_bounces;
		if( ( what & MoveLeft::FALLS ) != 0 )
			++s_falls;
		if( ( what & MoveLeft::LANDS ) != 0 )
			++s_lands;
		if( ( what & MoveLeft::CELL ) != 0 )
			++s_cells;
		if( ( what & MoveLeft::AREAS ) != 0 )
			++s_areas;
		if( ( what & MoveLeft::CONTAINS ) != 0 )
			++s_loads;
		if( ( what & MoveLeft::DROVE ) != 0 )
			++s_drove;
	}
	// logging only: what the bodies are, every sixteenth tick: a kind each, by what they did
	enum { SOLDIER, AIRCRAFT, VEHICLE, STRUCTURE, SHOT, LOOSE, KINDS };
	enum { DRIVES, MOVES, LIES, DOINGS };
	static UnsignedInt s_kinds[ KINDS ][ DOINGS ] = { { 0 } }, s_looked = 0;
	static std::map< const ThingTemplate *, UnsignedInt > s_who[ DOINGS ];
	if( ( now & 15 ) == 0 )
	{
		++s_looked;
		for( Int i = 0; i < count; ++i )
		{
			const ScheduleSlot &s = m_scheduleSlots[ m_scheduleNow[ m_schedulePhysicsFrom + i ].slot ];
			if( s.module == NULL )
				continue;
			const Object *it = s.module->friend_getObject();
			const PhysicsBehavior *body = it ? it->getPhysics() : NULL;
			if( body == NULL )
				continue;
			const Int kind = it->isKindOf( KINDOF_PROJECTILE ) ? SHOT : it->isKindOf( KINDOF_STRUCTURE ) ? STRUCTURE : it->isKindOf( KINDOF_INFANTRY ) ? SOLDIER
				: it->isKindOf( KINDOF_AIRCRAFT ) ? AIRCRAFT : it->isKindOf( KINDOF_VEHICLE ) ? VEHICLE : LOOSE;
			const Coord3D *vel = body->getVelocity();
			const Int doing = ( m_schedulePhysicsLeft[ i ].what & MoveLeft::DROVE ) != 0 ? DRIVES : vel->x != 0.0f || vel->y != 0.0f || vel->z != 0.0f ? MOVES : LIES;
			++s_kinds[ kind ][ doing ];
			++s_who[ doing ][ it->getTemplate() ];
		}
	}
	if( now < s_lastLine )
		s_lastLine = 0;
	if( now >= s_lastLine + 900 && s_looked > 0 )
	{
		static const char *const names[ KINDS ] = { "soldiers", "aircraft", "vehicles", "structures", "shots", "loose" };
		static const char *const doings[ DOINGS ] = { "drive", "move", "lie still" };
		for( Int d = 0; d < DOINGS; ++d )
		{
			char line[ 1024 ];
			Int used = 0;
			line[ 0 ] = 0;
			for( Int k = 0; k < KINDS; ++k )
				if( s_kinds[ k ][ d ] > 0 )
					used += snprintf( line + used, sizeof( line ) - used, "%s%s %.0f", used ? ", " : "", names[ k ], (double)s_kinds[ k ][ d ] / s_looked );
			used += snprintf( line + used, sizeof( line ) - used, " |" );
			for( Int n = 0; n < 12 && !s_who[ d ].empty() && used < (Int)sizeof( line ) - 96; ++n )
			{
				std::map< const ThingTemplate *, UnsignedInt >::iterator most = s_who[ d ].begin();
				for( std::map< const ThingTemplate *, UnsignedInt >::iterator it = s_who[ d ].begin(); it != s_who[ d ].end(); ++it )
					if( it->second > most->second )
						most = it;
				used += snprintf( line + used, sizeof( line ) - used, " %.60s %.1f", most->first->getName().str(), (double)most->second / s_looked );
				s_who[ d ].erase( most );
			}
			s_who[ d ].clear();
			DEBUG_LOG(( "BODIES frame %u, a tick, that %s: %s\n", now, doings[ d ], line ));
		}
		memset( s_kinds, 0, sizeof( s_kinds ) );
		s_looked = 0;
	}
	if( now >= s_lastLine + 900 )
	{
		s_lastLine = now;
		DEBUG_LOG(( "PHYSICS ON HELPERS frame %u: a tick %u bodies, %u of them stepped by the helpers, %u with their driving (%u put off), %u with something to see to (cells %u, areas %u, a load %u), %u fell asleep; not stepped: first time %u, bounce %u, fall or stunned %u, land %u\n",
			now, s_bodies / s_ticks, s_done / s_ticks, s_drove / s_ticks, TheDriveStepsPutOff / s_ticks, s_others / s_ticks, s_cells / s_ticks, s_areas / s_ticks, s_loads / s_ticks, s_asleep / s_ticks,
			s_notYet / s_ticks, s_bounces / s_ticks, s_falls / s_ticks, s_lands / s_ticks ));
		s_drove = TheDriveStepsPutOff = 0;
		s_ticks = s_bodies = s_done = s_others = s_asleep = 0;
		s_notYet = s_bounces = s_falls = s_lands = s_cells = s_areas = s_loads = 0;
	}
#endif
}

/** What a helper's move means to anything but the object. */
void GameLogic::tellMove( const MoveLeft &left, UpdateModulePtr u )
{
	if( ( left.what & MoveLeft::DRAWN ) != 0 )
		Drawable::queueWorkOf( left.drawable );
	else if( ( left.what & MoveLeft::DRAWN_ANEW ) != 0 && left.object->getDrawable() )
		left.object->getDrawable()->queueMovedAnew();
	if( ( left.what & MoveLeft::DRIFTED ) != 0 )
		ThePartitionManager->noteMoveDrift( left.drift, ( left.what & MoveLeft::REFILED ) != 0 );
	if( ( left.what & MoveLeft::REFILED ) != 0 )
	{
		// the partition data it had, unless any object's has changed hands since
		PartitionData *data = m_schedulePhysicsDataSets == Object::friend_getPartitionDataSets() ? left.partition
			: left.object->friend_getPartitionData();
		if( data )
			data->makeDirty( TRUE );
	}
	if( ( left.what & MoveLeft::OTHERS ) != 0 )
	{
		m_curUpdateModule = u;
		left.object->seeToMoveLeft( left );
		m_curUpdateModule = NULL;
	}
}

/** The entries of the phase from where the sweep stands, as far as the helpers stepped them. */
void GameLogic::seeToPhysicsLeft( UnsignedInt now )
{
#ifdef DEBUG_LOGGING
	const Int64 started = Clock_Ticks();
	const Int startedAt = m_scheduleAt;
#endif
	while( m_scheduleAt < m_schedulePhysicsTo )
	{
		MoveLeft &left = m_schedulePhysicsLeft[ m_scheduleAt - m_schedulePhysicsFrom ];
		const ScheduleEntry &entry = m_scheduleNow[ m_scheduleAt ];
		if( !m_scheduleLate.empty() && m_scheduleLate.front().key < entry.key )
			break;		// a new object's comes first
		if( ( left.what & MoveLeft::DONE ) == 0 )
		{
			if( ( left.what & MoveLeft::DROVE ) != 0 && ( left.what & MoveLeft::TOLD ) != 0 )		// (G163) the step of its driving was made: told once
			{
				ScheduleSlot &s = m_scheduleSlots[ entry.slot ];
				if( s.ticket == entry.ticket && s.module != NULL )
					tellMove( left, s.module );
				left.what &= ~MoveLeft::TOLD;
			}
			break;		// the logic thread's own
		}
		if( m_scheduleAt + 12 < m_schedulePhysicsTo )
		{
			GL_PREFETCH( &m_scheduleSlots[ m_scheduleNow[ m_scheduleAt + 12 ].slot ] );
			const MoveLeft &ahead = m_schedulePhysicsLeft[ m_scheduleAt + 8 - m_schedulePhysicsFrom ];
			if( ( ahead.what & MoveLeft::REFILED ) != 0 )
				GL_PREFETCH( ahead.partition );
		}
		++m_scheduleAt;
		ScheduleSlot &s = m_scheduleSlots[ entry.slot ];
		if( s.ticket != entry.ticket || s.module == NULL )
			continue;		// its object is gone
		UpdateModulePtr u = s.module;
		if( TheReplayTraceOn )
			replayTrace( "u %u %s", (UnsignedInt)left.object->getID(), TheNameKeyGenerator->keyToName( u->getModuleNameKey() ).str() );
		tellMove( left, u );

		UnsignedInt when = now + 1;
		if( ( left.what & MoveLeft::SLEEPS ) != 0 )
		{
			// asked again: another body's step may have pushed it since
			u->friend_setNextCallFrame( now + static_cast< PhysicsBehavior * >( u )->friend_getSleepTimeNow() );
			when = u->friend_getNextCallFrame();
		}
		s.at = SCHEDULE_NONE;
		queueScheduled( entry.slot, when, TRUE );
	}
#ifdef DEBUG_LOGGING
	theModuleUpdateCount += m_scheduleAt - startedAt;
	if( theModulesTimed && m_scheduleAt > startedAt )
		addModuleProfile( NAMEKEY( "PhysicsBehavior" ), Clock_Ticks() - started, 0 );
#endif
}

// ------------------------------------------------------------------------------------------------
/* (G141, rules generation 45) After the physics come some four thousand small updates a tick in a big match that nearly always
	 find nothing to do or only count something down: a stealthed unit still hidden, a wreck that lies there, a warehouse with
	 nobody at it, a minefield, a transport with its door shut.  Kind by kind they lie side by side on the schedule, so the
	 helpers go through those kinds first, and an update that concerns nothing but its own module is made there (updateAlone);
	 of it the logic thread only puts the module on the next frame's list, in its turn.  Any other runs as ever.  The rules are
	 new because what such an update looks at is as it was after the physics, not as an update before it in the order left it: a
	 thing that changed there is seen on the next frame. */
typedef Bool (*UpdateAloneProc)( UpdateModule *module, UnsignedInt now, UpdateSleepTime &sleep );
template< class T > static Bool updateAloneAs( UpdateModule *module, UnsignedInt now, UpdateSleepTime &sleep )
{
	return static_cast< T * >( module )->updateAlone( now, sleep );
}
struct UpdateAloneKind
{
	const char				*name;		///< the module's class: a class made from it has a name of its own and is not meant
	UpdateAloneProc		proc;
	NameKeyType				key;
	UnsignedInt				rank;
};
static UpdateAloneKind theAloneKinds[] =
{
	{ "StealthUpdate", updateAloneAs< StealthUpdate >, NAMEKEY_INVALID, 0 },
	{ "SlowDeathBehavior", updateAloneAs< SlowDeathBehavior >, NAMEKEY_INVALID, 0 },
	{ "GenerateMinefieldBehavior", updateAloneAs< GenerateMinefieldBehavior >, NAMEKEY_INVALID, 0 },
	{ "SupplyWarehouseDockUpdate", updateAloneAs< SupplyWarehouseDockUpdate >, NAMEKEY_INVALID, 0 },
	{ "SupplyCenterDockUpdate", updateAloneAs< DockUpdate >, NAMEKEY_INVALID, 0 },
	{ "RepairDockUpdate", updateAloneAs< DockUpdate >, NAMEKEY_INVALID, 0 },
	{ "SpawnBehavior", updateAloneAs< SpawnBehavior >, NAMEKEY_INVALID, 0 },
	{ "AutoFindHealingUpdate", updateAloneAs< AutoFindHealingUpdate >, NAMEKEY_INVALID, 0 },
	{ "TransportContain", updateAloneAs< TransportContain >, NAMEKEY_INVALID, 0 },
	{ "TunnelContain", updateAloneAs< TunnelContain >, NAMEKEY_INVALID, 0 },
	{ "FireWeaponUpdate", updateAloneAs< FireWeaponUpdate >, NAMEKEY_INVALID, 0 },
	{ "CountermeasuresBehavior", updateAloneAs< CountermeasuresBehavior >, NAMEKEY_INVALID, 0 },
	{ "PointDefenseLaserUpdate", updateAloneAs< PointDefenseLaserUpdate >, NAMEKEY_INVALID, 0 },
};
enum { ALONE_KINDS = sizeof( theAloneKinds ) / sizeof( theAloneKinds[ 0 ] ) };

struct AloneStretch				///< a kind's entries on the frame's list
{
	Int from, to;
	Int before;							///< so many entries of the stretches before it
	const UpdateAloneKind *kind;
};
struct AloneRun
{
	const ScheduleEntry *entries;
	const ScheduleSlot *slots;
	UnsignedInt *when;
	UnsignedByte *picture;
	Int offset;							///< the entry when[ 0 ] is for
	UnsignedInt now;
	AloneStretch stretches[ ALONE_KINDS ];
	Int stretchCount;
};

static thread_local Int t_pictureOfAlone = 0;
void GameLogic::notePictureOfAlone( Int queue )
{
	t_pictureOfAlone = queue;
}

void GameLogic::aloneOnHelperJob( Int index, void *context )
{
	const AloneRun &run = *(const AloneRun *)context;
	Int s = 0;
	while( s + 1 < run.stretchCount && index >= run.stretches[ s + 1 ].before )
		++s;
	const AloneStretch &stretch = run.stretches[ s ];
	const Int at = stretch.from + ( index - stretch.before );
	const ScheduleEntry &entry = run.entries[ at ];
	const ScheduleSlot &slot = run.slots[ entry.slot ];
	if( slot.ticket != entry.ticket || slot.module == NULL )
		return;
	UpdateModulePtr u = slot.module;
	if( u->friend_getNextCallFrame() > run.now || u->getModuleNameKey() != stretch.kind->key )
		return;		// (the second: two kinds can share a rank)
	UpdateSleepTime sleep = UPDATE_SLEEP_NONE;
	const DisabledMaskType dis = u->friend_getObject()->getDisabledFlags();
	if( dis.any() && !u->getDisabledTypesToProcess().testForAll( dis ) )
		sleep = UPDATE_SLEEP_NONE;		// it does not run while its object is out, and is asked again on the next frame
	else
	{
		LatchRestore<Bool> inUpdateLatch( s_isInUpdate, TRUE );
		t_pictureOfAlone = 0;
		if( !stretch.kind->proc( u, run.now, sleep ) )
			return;
		run.picture[ at - run.offset ] = (UnsignedByte)t_pictureOfAlone;		// (G174)
	}
	u->friend_setNextCallFrame( run.now + sleep );
	run.when[ at - run.offset ] = u->friend_getNextCallFrame();
}

void GameLogic::runAloneOnHelpers( UnsignedInt now )
{
#ifdef DEBUG_LOGGING
	const Int64 started = Clock_Ticks();
#endif
	if( theAloneKinds[ 0 ].key == NAMEKEY_INVALID )
	{
		for( Int k = 0; k < ALONE_KINDS; ++k )
		{
			theAloneKinds[ k ].key = NAMEKEY( theAloneKinds[ k ].name );
			theAloneKinds[ k ].rank = scheduleRankOf( theAloneKinds[ k ].key );
		}
	}
	AloneRun run;
	run.stretchCount = 0;
	run.now = now;
	Int total = 0, first = (Int)m_scheduleNow.size(), last = -1;
	for( Int k = 0; k < ALONE_KINDS; ++k )
	{
		const UnsignedInt64 key = ( (UnsignedInt64)PHASE_NORMAL << 62 ) | ( (UnsignedInt64)theAloneKinds[ k ].rank << 48 );
		const ScheduleEntry from = { key, 0, 0, NULL };
		const ScheduleEntry to = { key + ( (UnsignedInt64)1 << 48 ), 0, 0, NULL };
		AloneStretch stretch;
		stretch.from = (Int)( std::lower_bound( m_scheduleNow.begin() + m_scheduleAt, m_scheduleNow.end(), from, scheduleBefore ) - m_scheduleNow.begin() );
		stretch.to = (Int)( std::lower_bound( m_scheduleNow.begin() + m_scheduleAt, m_scheduleNow.end(), to, scheduleBefore ) - m_scheduleNow.begin() );
		if( stretch.to <= stretch.from )
			continue;
		stretch.before = total;
		stretch.kind = &theAloneKinds[ k ];
		total += stretch.to - stretch.from;
		first = min( first, stretch.from );
		last = max( last, stretch.to );
		run.stretches[ run.stretchCount++ ] = stretch;
	}
	if( total == 0 )
		return;
	m_scheduleAloneFrom = first;
	m_scheduleAloneTo = last;
	m_scheduleAloneWhen.assign( last - first, 0 );
	m_scheduleAlonePicture.assign( last - first, 0 );
	run.entries = &m_scheduleNow[ 0 ];
	run.slots = &m_scheduleSlots[ 0 ];
	run.when = &m_scheduleAloneWhen[ 0 ];
	run.picture = &m_scheduleAlonePicture[ 0 ];
	run.offset = first;
	LogicJobs::parallel_for( total, 48, aloneOnHelperJob, &run );		// inline, in order, without helpers: the same updates
#ifdef DEBUG_LOGGING
	if( theModulesTimed )
		addModuleProfile( NAMEKEY( "Alone on helpers" ), Clock_Ticks() - started, 0 );
	static UnsignedInt s_lastLine = 0, s_ticks = 0, s_asked = 0, s_done = 0;
	static UnsignedInt s_kindAsked[ ALONE_KINDS ] = { 0 }, s_kindDone[ ALONE_KINDS ] = { 0 };
	++s_ticks;
	s_asked += (UnsignedInt)total;
	for( Int i = 0; i < run.stretchCount; ++i )
	{
		const AloneStretch &stretch = run.stretches[ i ];
		const Int k = (Int)( stretch.kind - theAloneKinds );
		UnsignedInt done = 0;
		for( Int at = stretch.from; at < stretch.to; ++at )
			if( m_scheduleAloneWhen[ at - first ] != 0 )
				++done;
		s_kindAsked[ k ] += (UnsignedInt)( stretch.to - stretch.from );
		s_kindDone[ k ] += done;
		s_done += done;
	}
	if( now < s_lastLine )
		s_lastLine = 0;
	if( now >= s_lastLine + 900 )
	{
		s_lastLine = now;
		char line[ 700 ];
		Int used = 0;
		line[ 0 ] = 0;
		for( Int k = 0; k < ALONE_KINDS; ++k )
		{
			const Int wrote = snprintf( line + used, sizeof( line ) - used, "%s%s %u of %u", used ? ", " : "", theAloneKinds[ k ].name,
				s_kindDone[ k ] / s_ticks, s_kindAsked[ k ] / s_ticks );
			if( wrote > 0 && wrote < (Int)sizeof( line ) - used )
				used += wrote;
			s_kindAsked[ k ] = s_kindDone[ k ] = 0;
		}
		DEBUG_LOG(( "ALONE ON HELPERS frame %u: a tick %u small updates asked, %u made: %s\n", now, s_asked / s_ticks, s_done / s_ticks, line ));
		s_ticks = s_asked = s_done = 0;
	}
#endif
}

/** The entries from where the sweep stands, as far as the helpers made their updates. */
void GameLogic::seeToAloneDone( UnsignedInt now )
{
#ifdef DEBUG_LOGGING
	const Int startedAt = m_scheduleAt;
#endif
	while( m_scheduleAt < m_scheduleAloneTo )
	{
		const UnsignedInt when = m_scheduleAloneWhen[ m_scheduleAt - m_scheduleAloneFrom ];
		const ScheduleEntry &entry = m_scheduleNow[ m_scheduleAt ];
		if( when == 0 || ( !m_scheduleLate.empty() && m_scheduleLate.front().key < entry.key ) )
			break;		// the logic thread's own, or a new object's comes first
		if( m_scheduleAt + 12 < m_scheduleAloneTo )
			GL_PREFETCH( &m_scheduleSlots[ m_scheduleNow[ m_scheduleAt + 12 ].slot ] );
		++m_scheduleAt;
		ScheduleSlot &s = m_scheduleSlots[ entry.slot ];
		if( s.ticket != entry.ticket || s.module == NULL )
			continue;		// its object is gone
		if( TheReplayTraceOn )
			replayTrace( "u %u %s", (UnsignedInt)s.module->friend_getObject()->getID(), TheNameKeyGenerator->keyToName( s.module->getModuleNameKey() ).str() );
		const UnsignedByte picture = m_scheduleAlonePicture[ ( m_scheduleAt - 1 ) - m_scheduleAloneFrom ];
		if( picture != 0 )		// (G174) as tellMove has it
		{
			Drawable *draw = s.module->friend_getObject()->getDrawable();
			if( picture == 3 )		// a stealth update whose unit looks different on this computer's screen from now on
			{
				StealthUpdate *stealth = s.module->friend_getObject()->getStealth();
				if( stealth != NULL )
					stealth->showLook();
			}
			else if( draw != NULL && picture == 1 )
				Drawable::queueWorkOf( draw->getID() );
			else if( draw != NULL )
				draw->queueMovedAnew();
		}
		s.at = SCHEDULE_NONE;
		// one that went to sleep may have been woken since
		queueScheduled( entry.slot, when == now + 1 ? when : s.module->friend_getNextCallFrame(), TRUE );
	}
#ifdef DEBUG_LOGGING
	theModuleUpdateCount += m_scheduleAt - startedAt;
#endif
}

void GameLogic::update( void )
{
	USE_PERF_TIMER(GameLogic_update)


	LatchRestore<Bool> inUpdateLatch(s_isInUpdate, TRUE);
#ifdef DO_UNIT_TIMINGS
	unitTimings();
#endif

	setFPMode();

	/* The water grid's mesh motion, which isUnderwater reads, steps here, once per logic frame (T1c,
		 defect 17).  EA stepped it on the client pass, gated on the logic frame having changed; with one
		 pass per logic frame that was one step a frame, taken just ahead of the frame, which is where
		 this stands - before a new game starts, before the scripts, before anything in the frame reads
		 or writes the grid.  The logic catch-up runs frames with no client pass in front of them, and
		 there the grid fell a step behind for each: grid heights depended on the machine's frame rate.
		 The gate stays: a frozen or held frame, which does not advance, does not step twice.  The grid is
		 TerrainLogic's now (M7); the render object only draws it. */
	TheTerrainLogic->getWaterGrid()->update( m_frame );

	/// @todo remove this hack
	if ( m_startNewGame && !TheDisplay->isMoviePlaying())
	{
	#ifdef DUMP_PERF_STATS
		Total_Get_Texture_Time=0;
		Total_Get_HAnim_Time=0;
		Total_Create_Render_Obj_Time=0;
		Total_Load_3D_Assets=0;
	#endif

#ifdef _PROFILE
    Profile::StartRange("map_load");
#endif
		/* The map cache reads only a map's size, world info and objects, so a map damaged in its
			 sides, triggers or blend tiles is listed, picked and sent, and first fails here. Every
			 machine in the match has the same bytes, the map CRC sees to that, so each one fails on the
			 same chunk and each goes back to the menus the same way, instead of ending the program. */
		try
		{
			startNewGame( FALSE );
		}
		catch (ErrorCode ec)
		{
			if (ec != ERROR_CORRUPT_FILE_FORMAT)
				throw;
			m_startNewGame = FALSE;
			refuseCorruptMap();
			return;
		}
#ifdef _PROFILE
    Profile::StopRange("map_load");
#endif
		m_startNewGame = FALSE;

	#ifdef DUMP_PERF_STATS
		char Buf[1024];
		__int64 freq64;
		GetPrecisionTimerTicksPerSec(&freq64);

		sprintf(Buf,"Texture=%f, Anim=%f, CreateRobj=%f, Load3DAssets=%f\n",
			((double)Total_Get_Texture_Time/(double)(freq64)*1000.0),
			((double)Total_Get_HAnim_Time/(double)(freq64)*1000.0),
			((double)Total_Create_Render_Obj_Time/(double)(freq64)*1000.0),
			((double)Total_Load_3D_Assets/(double)(freq64)*1000.0));

	DEBUG_LOG(("%s", Buf));
	#endif
	}

	/* A start held back by a movie has set the game mode and started the recorder, but the match
		 does not exist yet: TheGameInfo is still NULL and the CRC below reads it.  A skirmish asked for
		 over -control while the EA logo was still playing faulted there on its first frame. */
	if (isIntroMoviePlaying())
		return;

	/* 2026-12-11 (G31): a match that opens with its intro film runs no frame, its first included,
		 until the film is over (startIntroFilm; GameEngine::planLogicPass holds the ticks after this one) */
	if (GameLogic_introFilmIsOn())
		return;

	// the current time for the GameClient, which LogicThread::runTick hands it (LOGIC-THREAD.md M7)
	DEBUG_ASSERTCRASH(TheGameLogic == this, ("hmm, TheGameLogic is not right"));
	UnsignedInt now = TheGameLogic->getFrame();
	m_frameForClient = now;
	replayTraceStartFrame( now );

	/* A logic frame that runs long is a hitch the player feels, and a release build has no
		 profiler to ask about it.  Time the frame's own phases and, when the frame runs over
		 budget, write down where the time went - a handful of performance counter reads a frame
		 costs nothing next to the 33ms the frame is allowed. */
	Int64 tFrameStart = 0, tScripts = 0, tObjects = 0, tAI = 0, tPartition = 0, tFrameEnd = 0;
	/* "rest" - everything after the partition update - turned out to be the largest phase on the
		 worst frames (101 of 115 ms on one), and it is five unrelated pieces of end-of-frame cleanup.
		 Split so the log names which one. */
	Int64 tDestroy = 0, tCommandList = 0, tStores = 0, tVictory = 0;
	tFrameStart = Clock_Ticks();
	TheLogicStepBegan = tFrameStart;		// (G386)
	PartitionManager::resetQueryCounts();	// counted per logic frame, reported by the slow-frame log
	resetLogicProfileTick();		// (Multi-Core 14)
	AI::resetEnemyScanCount();
	Pathfinder::resetProfile();
#ifdef DEBUG_LOGGING
	resetModuleProfile( now );
#endif

	// (G129) the paths searched since the last tick go to their units, before this one has changed anything
	{
		REPLAY_TRACE(( "P paths" ));
		lookBeforeTick();			// (G148) a game just loaded has not looked yet
		lookForTargetsBeforeTick();		// (G150)
		TheScriptEngine->askAhead();			// (G164)
		TheAI->pathfinder()->answerBetweenTicks();
	}
	const Int64 tPaths = Clock_Ticks();

	// update (execute) scripts
	{
		REPLAY_TRACE(( "P scripts" ));
		TheScriptEngine->UPDATE();
	}

	tScripts = Clock_Ticks();

	/* A camera move that freezes time ends on this machine's wall clock, and the scripts above run
		 once per frozen pass: in a multiplayer or skirmish session a machine whose camera took longer
		 counted its script timers down further.  There the camera freezes nothing, as the camera
		 condition in ScriptConditions already reports every move finished. */
	Bool freezeTime = !TheGameEngine->isMultiplayerSession()
										&& LogicThread::isTimeFrozenForTick() && !LogicThread::isCameraMovementFinishedForTick();
	freezeTime = freezeTime || TheScriptEngine->isTimeFrozenDebug() || TheScriptEngine->isTimeFrozenScript();

	if (freezeTime)
	{
		if (TheCommandList->containsMessageOfType(GameMessage::MSG_CLEAR_GAME_DATA))
		{
			TheScriptEngine->forceUnfreezeTime();
		}
		else
		{
			/// @todo - make sure this never happens during a network game.  jba.
			return;
		}
	}

	/* The fork's own ticks come after the freeze return.  A frozen pass does not advance the frame, so
		 ahead of it they ran once per frozen pass, and how many passes a cinematic takes is camera state
		 that differs per machine: the repair tick healed again on every one of them. */

	// the lobby's peace time, if the host set one
	peaceTimeTick();

	// a vote kick that ran out of time
	expireKickVote();

	// ... and the tech buildings the lobby wants back
	techRespawnTick();

	/* The scripted measurement harness.  Keyed to the logic frame rather than to the render pass, so the same
		 scenario file plays out on the same frames however fast the machine draws - which is the whole
		 point of measuring two builds against it. */
	ScenarioDrill_tick();

	/* And whatever arrived down the control socket since the last logic frame.  Reading a socket
		 happens on a render pass and making an object has to happen in here, so the two are split. */
	ControlServer_runCommands();

	// Note - TerrainLogic update needs to happen after ScriptEngine update, but before object updates.  jba.
	// This way changes in bridges are noted in the script engine before being cleared in TerrainLogic->update
	{
		TheTerrainLogic->UPDATE();
	}

	// force CRC calculation, so we can keep a cache of the last N CRCs.  We do this right where the recorder
	// would be getting the CRC anyway, so replays can get the CRCs from the exact instant in time as the original.
	Bool isMPGameOrReplay = (TheRecorder && TheRecorder->isMultiplayer() && getGameMode() != GAME_SHELL && getGameMode() != GAME_NONE);
	Bool isSoloGameOrReplay = (TheRecorder && !TheRecorder->isMultiplayer() && getGameMode() != GAME_SHELL && getGameMode() != GAME_NONE);
	Bool generateForMP = (isMPGameOrReplay && (m_frame % TheGameInfo->getCRCInterval()) == 0);
#if defined(_DEBUG) || defined(_INTERNAL)
	Bool generateForSolo = isSoloGameOrReplay && ((m_frame && (m_frame%100 == 0)) ||
		(getFrame() > TheCRCFirstFrameToLog && getFrame() < TheCRCLastFrameToLog && ((m_frame % REPLAY_CRC_INTERVAL) == 0)));
#else
	Bool generateForSolo = isSoloGameOrReplay && ((m_frame % REPLAY_CRC_INTERVAL) == 0);
#endif // defined(_DEBUG) || defined(_INTERNAL)

	if (generateForSolo || generateForMP)
	{
		m_CRC = getCRC( CRC_RECALC );
		// (tcdiag) the check's parts, and the bytes of the frames asked for
		readCRCDiag();
		if( TheCRCDiagLog )
			DEBUG_LOG(( "CRCDIAG %u %08X objects %08X partition %08X players %08X ai %08X scripts %08X %s local %d keyboard %d\n",
				m_frame, m_CRC, TheCRCDiagParts[ 0 ], TheCRCDiagParts[ 1 ], TheCRCDiagParts[ 2 ], TheCRCDiagParts[ 3 ],
				TheCRCDiagParts[ 4 ], (TheRecorder && TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK) ? "play" : "rec",
				ThePlayerList->getLocalPlayer() ? ThePlayerList->getLocalPlayer()->getPlayerIndex() : -1,
				ThePlayerList->getKeyboardPlayer() ? ThePlayerList->getKeyboardPlayer()->getPlayerIndex() : -1 ));
		for( size_t d = 0; d < TheCRCDiagDumps.size(); ++d )
			if( TheCRCDiagDumps[ d ] == m_frame )
				writeCRCDump( m_frame, TRUE );
		if (isMPGameOrReplay)
		{
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_LOGIC_CRC );
			msg->appendIntegerArgument( m_CRC );
			msg->appendBooleanArgument( (TheRecorder && TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK) ); // playback CRC
			/* The frame this CRC is of.  The message executes a run-ahead later, and the run-ahead can
				 shrink: the network never stamps an order below its last execution frame, so after the
				 opening second's run-ahead of 60 drops, every CRC from frame 61 to about 112 lands on one
				 execution frame, each machine's pile ending somewhere else.  Keeping the last per player
				 then held one machine's frame 107 against another's frame 112 (report 1845).  Last, so
				 the playback check's arguments 0 and 1 stay where old replays have them. */
			msg->appendIntegerArgument( m_frame );
			//DEBUG_LOG(("Appended CRC of %8.8X on frame %d\n", m_CRC, m_frame));
		}
		else
		{
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_LOGIC_CRC );
			msg->appendIntegerArgument( m_CRC );
			msg->appendBooleanArgument( (TheRecorder && TheRecorder->getMode() == RECORDERMODETYPE_PLAYBACK) ); // playback CRC
			//DEBUG_LOG(("Appended Playback CRC of %8.8X on frame %d\n", m_CRC, m_frame));
		}
	}
	else
	{
		// (G208, a test only) "70:F" of a tick that has no check of its own: the parts, without the partition's sixty megabytes
		readCRCDiag();
		for( size_t d = 0; d < TheCRCDiagDumps.size(); ++d )
			if( TheCRCDiagDumps[ d ] == m_frame )
				writeCRCDump( m_frame, FALSE );
	}

	// collect stats
	if(TheStatsCollector)
	{
		TheStatsCollector->update();
	}

	// Update the Recorder
	{
		TheRecorder->UPDATE();
	}

	// process client commands
	{
		processCommandList( TheCommandList );
	}

#ifdef ALLOW_NONSLEEPY_UPDATES
	{
		for (std::list<UpdateModulePtr>::const_iterator it = m_normalUpdates.begin(); it != m_normalUpdates.end(); ++it)
		{
			UpdateModulePtr u = *it;
			DisabledMaskType dis = u->friend_getObject()->getDisabledFlags();
			// TheSuperHackers @bugfix The disabled-types-to-process mask is now exclusive. A module
			// used to keep updating as long as the object carried any one of the types it whitelists,
			// even while a second, unlisted disable was also in force. Every set bit must be listed.
			if (!dis.any() || u->getDisabledTypesToProcess().testForAll(dis))
			{
				USE_PERF_TIMER(GameLogic_update_normal)

				m_curUpdateModule = u;

				#ifdef DEBUG_LOGGING
					UpdateSleepTime sleep = u->update();
					DEBUG_ASSERTCRASH(sleep == UPDATE_SLEEP_NONE, ("you must return SLEEPNONE from all nonsleepy modules"));
				#else
					u->update();
				#endif

				m_curUpdateModule = NULL;
			}
		}
	}
#endif

	{
		// (G59) "87:0" in a replay profile turns the objects' prefetch below off, for a before and after
		static Int s_sleepyPrefetchObjects = -1;
		if (s_sleepyPrefetchObjects < 0)
		{
			std::vector< UnsignedInt > values;
			s_sleepyPrefetchObjects = (GameLogic_autoTestCode( 87, &values ) && !values.empty() && values.back() == 0) ? 0 : 1;
		}
		const Bool sleepyPrefetchObjects = s_sleepyPrefetchObjects != 0;

		chooseSchedule();		// (G128) the test switch 47:F changes the rules in the middle of a match
		if( m_scheduleOn )
			beginScheduledSweep( now );

		while (m_scheduleOn || !m_sleepyUpdates.empty())
		{
			UpdateModulePtr u;
			if( m_scheduleOn )
			{
				u = nextScheduled( now );		// (G128)
				if( u == NULL )
					break;
			}
			else
			{
			u = peekSleepyUpdate();

			if (!u)
			{
				DEBUG_CRASH(("Null update. should not happen."));
				continue;
			}

			// we're done, everyone else is sleeping. 
			// break from the loop BEFORE we pop this item off.
			if (u->friend_getNextCallFrame() > now)
			{
				break;
			}

			// unless this module sorts first again, one of the two below it is the next to run, and its
			// first read is its own fields; the update in between is long enough to have the line in
			if (m_sleepyUpdates.size() > 1)
				GL_PREFETCH(m_sleepyUpdates[1].module);
			if (m_sleepyUpdates.size() > 2)
				GL_PREFETCH(m_sleepyUpdates[2].module);
			}

			UpdateSleepTime sleepLen = UPDATE_SLEEP_NONE;	// default, if it is disabled.

			DisabledMaskType dis = u->friend_getObject()->getDisabledFlags();
			// TheSuperHackers @bugfix The disabled-types-to-process mask is now exclusive. A module
			// used to keep updating as long as the object carried any one of the types it whitelists,
			// even while a second, unlisted disable was also in force. Every set bit must be listed.
			if (!dis.any() || u->getDisabledTypesToProcess().testForAll(dis))
			{
				USE_PERF_TIMER(GameLogic_update_sleepy)

				//DEBUG_LOG(("calling update %08lx (%d %d)... ",update,update->friend_getNextCallFrame(),update->friend_getNextCallPhase()));
				m_curUpdateModule = u;

#ifdef DEBUG_LOGGING
				theModuleUpdateCount++;
				NameKeyType profModuleKey = NAMEKEY_INVALID;
				const ThingTemplate *profModuleThing = NULL;
				ObjectID profModuleObjID = INVALID_ID;
				Int profModuleQueriesBefore = 0;
				Int64 profModuleStart = 0;
				// (G110) what happened inside a slow one: objects made (and the time it took), shots, damage, deaths
				Int profMadeBefore = 0, profShotsBefore = 0, profDamageBefore = 0, profDeathsBefore = 0;
				Int64 profMakeTicksBefore = 0;
				Int profAIState = -1;		// (G113g)
				if( theModulesTimed )
				{
					// read the identity before the update - a module may kill its own object
					profModuleKey = u->getModuleNameKey();
					profModuleThing = u->friend_getObject() ? u->friend_getObject()->getTemplate() : NULL;
					profModuleObjID = u->friend_getObject() ? u->friend_getObject()->getID() : INVALID_ID;
					profModuleQueriesBefore = PartitionManager::getQueryCountThisFrame();
					profMadeBefore = TheLogicProfileObjectsMade;
					profShotsBefore = TheLogicProfileShots;
					profDamageBefore = TheLogicProfileDamageCalls;
					profDeathsBefore = TheLogicProfileDeaths;
					profMakeTicksBefore = TheLogicProfileMakeTicks;
					// (G113g) the unit's AI state as its AI update begins, for the window's AI states line
					if( theEveryTickTimed && profModuleThing != NULL )
					{
						const AIUpdateInterface *profAI = u->friend_getObject()->getAI();
						if( profAI != NULL && static_cast< const UpdateModule * >( profAI ) == u )
							profAIState = (Int)profAI->getAIStateType();
					}
					profModuleStart = Clock_Ticks();
				}
#endif

				if( TheReplayTraceOn )
					replayTrace( "u %u %s", u->friend_getObject() ? (UnsignedInt)u->friend_getObject()->getID() : 0u,
						TheNameKeyGenerator->keyToName( u->getModuleNameKey() ).str() );

				sleepLen = u->update();

#ifdef DEBUG_LOGGING
				if( theModulesTimed )
				{
					Int64 profModuleEnd;
					profModuleEnd = Clock_Ticks();
					const Int64 profModuleTicks = profModuleEnd - profModuleStart;
					addModuleProfile( profModuleKey, profModuleTicks,
														PartitionManager::getQueryCountThisFrame() - profModuleQueriesBefore );
					if( profAIState >= 0 )
					{
						addWindowAIState( profAIState, profModuleTicks );		// (G113g)
						addWindowAITemplate( profModuleThing, profModuleTicks );		// (G115e)
					}
					if( profModuleTicks > theWorstModuleTicks )
					{
						theWorstModuleTicks = profModuleTicks;
						theWorstModuleKey = profModuleKey;
						theWorstModuleThing = profModuleThing;
					}
					//
					// A single module that eats a third of the frame on its own is a bug, not load, and the
					// end-of-frame summary only ever names one of them.  Say so the moment it happens, with
					// the object id, so the surrounding log lines are that object's own.
					//
					const Real profModuleMS = logicElapsedMS( profModuleStart, profModuleEnd );
					/* (G110) from 3 ms with every tick timed (the 84:2 test), so the 3-10 ms updates are named too, each with what
						 it did: objects made and the time that took, shots, damage calls, deaths, the partition's queries, and the
						 AI state the object is in after it (AIStateType, -1: no AI or the object is gone).  Logging only. */
					if( profModuleMS > ( theEveryTickTimed ? 3.0f : 10.0f ) )
					{
						Int aiState = -1;
						const Object *after = TheGameLogic->findObjectByID( profModuleObjID );
						if( after != NULL && after->getAI() != NULL )
							aiState = (Int)after->getAI()->getAIStateType();
						DEBUG_LOG(("SLOW MODULE frame %d: %s on %s (obj %d) %.1fms | made %d objects (%.1f ms) | %d shots | %d damage calls, %d deaths | %d queries | ai state %d\n", now,
										 TheNameKeyGenerator->keyToName( profModuleKey ).str(),
										 profModuleThing ? profModuleThing->getName().str() : "<none>",
										 (Int)profModuleObjID, profModuleMS,
										 TheLogicProfileObjectsMade - profMadeBefore,
										 logicElapsedMS( profMakeTicksBefore, TheLogicProfileMakeTicks ),
										 TheLogicProfileShots - profShotsBefore,
										 TheLogicProfileDamageCalls - profDamageBefore,
										 TheLogicProfileDeaths - profDeathsBefore,
										 PartitionManager::getQueryCountThisFrame() - profModuleQueriesBefore,
										 aiState));
					}
				}
#endif
				DEBUG_ASSERTCRASH(sleepLen > 0, ("you may not return 0 from update"));
				if (sleepLen < 1) 
					sleepLen = UPDATE_SLEEP_NONE;

				m_curUpdateModule = NULL;

			}

			if( m_scheduleOn )
			{
				// (G128) queued for the frame it asked for
				u->friend_setNextCallFrame( now + sleepLen );
				queueScheduled( u->friend_getSleepySlot(), u->friend_getNextCallFrame(), TRUE );
				continue;
			}

			// (G59) The next to run is in slot 1 or 2 unless this update put one ahead of them.  Their modules'
			// lines were asked for before the update and are in by now, so their objects' first lines can be
			// asked for: the rebalance below gives them time to arrive before the next turn reads them.
			if (sleepyPrefetchObjects)
			{
				const Int heapSize = (Int)m_sleepyUpdates.size();
				if (heapSize > 1)
					m_sleepyUpdates[1].module->friend_getObject()->prefetchForUpdate();
				if (heapSize > 2)
					m_sleepyUpdates[2].module->friend_getObject()->prefetchForUpdate();
			}

			// else defer it till next frame and re-push it
			u->friend_setNextCallFrame(now + sleepLen);
			// u's own slot, which is not slot 0 when its update pushed or woke a module that sorts ahead
			// of it; the rebalance stays at 0 as it always was.
			m_sleepyUpdates[sleepyIndexOf(u)].priority = u->friend_getPriority();
			rebalanceSleepyUpdate(0);
		}
		if( m_scheduleOn )
			endScheduledSweep( now );		// (G128)
	}

	validateSleepyUpdate();

	tObjects = Clock_Ticks();
#ifdef DEBUG_LOGGING
	addWindowModuleKinds( now, logicElapsedMS( tScripts, tObjects ) );	// (G113d) logging only
	mobMemberProbe( now );		// (G113i) logging only
#endif

	// update the Artificial Intelligence system
	{
		REPLAY_TRACE(( "P ai" ));
		TheAI->UPDATE();
	}

	tAI = Clock_Ticks();

	// production updates
	{
		TheBuildAssistant->UPDATE();
	}

	// update partition info
	{
		REPLAY_TRACE(( "P partition" ));
		ThePartitionManager->UPDATE();
	}

	// the radar's fogged contacts, against the shroud the partition update just settled
	RadarCoverageBehavior::sweep();

	tPartition = Clock_Ticks();

	//
	// End of frame clean-up
	//

	// destroy all pending objects
	REPLAY_TRACE(( "P destroy" ));
	processDestroyList();

	tDestroy = Clock_Ticks();

	// reset the command list, destroying all messages
	TheCommandList->reset();

	tCommandList = Clock_Ticks();

	TheWeaponStore->UPDATE();	
	TheLocomotorStore->UPDATE();	

	tStores = Clock_Ticks();

	REPLAY_TRACE(( "P victory" ));
	TheVictoryConditions->UPDATE();

	// the score screen's graphs: written here, read only by the score screen
	if( isInGame() && !isInShellGame() )
		TheMatchHistory.update( m_frame );

	tVictory = Clock_Ticks();

#ifdef DO_COPY_PROTECTION
	if (!isInShellGame() && isInGame())
	{
		if ((m_frame == 1024) && !CopyProtect::validate())
		{
			DEBUG_LOG(("Copy protection failed - bailing"));
			GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_SELF_DESTRUCT);
			msg->appendBooleanArgument(FALSE);
		}
	}
#endif

	{
		//Handle disabled statii (and re-enable objects once frame matches)
		disabledAndOncePerSecond();
	}

	// (G93c) the last thing a frame does: whoever stands in a kill zone now dies, so nothing is left for a save
	REPLAY_TRACE(( "P kill zones" ));
	processKillZoneDeaths();

	/* (G105) diagnostics: what the path queue's head asks as the step ends (Pathfinder::noteStepEnd).  Not quite
		 read-only (the review of 2026-12-20): its predictions ask units and their victims for their heights here, inside
		 the update, and those heights are kept (Thing::mayKeepHeights) - a unit standing still while it waits for its
		 path keeps the height from the end of the step, and a crater dug under it in the next step before anything
		 else asks would not change it.  So it runs only in the matches recorded with it, rules generations 15 and 16
		 (G105a-c2; 2026-12-20 match is one), and they replay as recorded; a match of an earlier generation
		 never had it (the builds before G105a), and from 17 on it is gone. */
	if( TheAI != NULL && TheAI->pathfinder() != NULL && isParallelEngine() &&
			( m_rulesGeneration == RULES_GENERATION_G105 || m_rulesGeneration == RULES_GENERATION_G105B ) )
		TheAI->pathfinder()->noteStepEnd();

#ifdef DEBUG_LOGGING
	// (G95b) logging only: the crates lying on the map, every 30 s of game time
	// (G117b) logging only: ground units that want to move but stay put, every 10 s of game time
	// (G389) both when this tick is over (workBetweenTicks): two milliseconds of every three hundredth tick, for the log alone
	if( getGameMode() != GAME_SHELL && getGameMode() != GAME_NONE && m_frame > 0 && m_frame % ( 10 * LOGICFRAMES_PER_SECOND ) == 0 )
		s_censusDue = m_frame;
	if( getGameMode() != GAME_SHELL && getGameMode() != GAME_NONE && m_frame > 0 )
		probeBikes( m_objList, m_frame );
#endif

	// how long did that take?  only a frame that ran over budget is worth a line in the log
	tFrameEnd = Clock_Ticks();
	TheLogicStepBegan = 0;		// (G386)
	TheLogicUpdateTicksTotal += tFrameEnd - tFrameStart;
	++TheLogicUpdateCount;
	{
		// the logic gets 1/30th of a second, 33ms, per frame; -slowframe lowers the bar for a hunt
		const Real SLOW_FRAME_MS = TheGlobalData ? TheGlobalData->m_slowFrameMS : 20.0f;
		const Real total = logicElapsedMS( tFrameStart, tFrameEnd );
		const Real answers = logicElapsedMS( tFrameStart, tPaths );		// (G129) the path turns, with the AI's pathfinding below
#ifdef DEBUG_LOGGING
		theLastLogicFrameSlow = total > SLOW_FRAME_MS;
		// (Multi-Core 14) before the slow-frame line below, which spends the module kinds it reports
		if( TheLogicProfileOn && getGameMode() != GAME_SHELL && getGameMode() != GAME_NONE )
		{
			const Real pScripts = logicElapsedMS( tPaths, tScripts );
			const Real pObjects = logicElapsedMS( tScripts, tObjects );
			const Real pAI = logicElapsedMS( tObjects, tAI ) + answers;
			const Real pPartition = logicElapsedMS( tAI, tPartition );
			noteLogicProfileTick( now, total, pScripts, pObjects, pAI, pPartition, total - pScripts - pObjects - pAI - pPartition );
		}
#endif
		// (G86) diagnostics: a match's first ticks, whatever they cost (the slow-frame line below starts at 61)
		if( now <= 2 && getGameMode() != GAME_SHELL && getGameMode() != GAME_NONE )
			DEBUG_LOG(( "MATCH START tick %u: %.1f ms | scripts %.1f | objects %.1f | ai %.1f (pathfind %.1f, players %.1f) | partition %.1f%s\n",
				now, total, logicElapsedMS( tPaths, tScripts ), logicElapsedMS( tScripts, tObjects ), logicElapsedMS( tObjects, tAI ) + answers,
				AI::getLastPathfindMS() + answers, AI::getLastPlayerUpdateMS(), logicElapsedMS( tAI, tPartition ),
				isLoadScreenHeld() ? ", the load screen held over it" : "" ));
		if( total > SLOW_FRAME_MS && now > 60 && getGameMode() != GAME_SHELL && getGameMode() != GAME_NONE )
		{
			const Real scripts = logicElapsedMS( tPaths, tScripts );
			const Real objects = logicElapsedMS( tScripts, tObjects );
			const Real ai = logicElapsedMS( tObjects, tAI ) + answers;
			const Real partition = logicElapsedMS( tAI, tPartition );
			const Real rest = total - scripts - objects - ai - partition;
			const Real destroy = logicElapsedMS( tPartition, tDestroy );
			const Real cmdlist = logicElapsedMS( tDestroy, tCommandList );
			const Real stores = logicElapsedMS( tCommandList, tStores );
			const Real victory = logicElapsedMS( tStores, tVictory );
			const Real disabled = logicElapsedMS( tVictory, tFrameEnd );
			DEBUG_LOG(("SLOW LOGIC FRAME %d: %.1fms | scripts %.1f | objects %.1f | ai %.1f (pathfind %.1f, players %.1f) | partition %.1f (%d queries, %d gathers, %d target scans, %d objects) | rest %.1f (destroy %.1f, cmdlist %.1f, stores %.1f, victory %.1f, disabled %.1f)\n  sc: %s\n  ob: %s\n  qy: %s\n  pf: %s\n  ai: %s\n",
								 now, total, scripts, objects, ai, AI::getLastPathfindMS() + answers, AI::getLastPlayerUpdateMS(), partition,
								 PartitionManager::getQueryCountThisFrame(), PartitionManager::getGatherCountThisFrame(),
								 AI::getEnemyScanCountThisFrame(),
								 PartitionManager::getQueryObjectCountThisFrame(), rest,
								 destroy, cmdlist, stores, victory, disabled,
								 TheScriptEngine->getProfileReport(),
								 getModuleProfileReport(),
								 getModuleQueryReport(),
								 Pathfinder::getProfileReport(),
								 AIPlayer::getProfileReport()));
#if defined(_WIN32) && defined(_M_X64)
			{	// (G386) "900019:4" in a test run: what it was at, a millisecond at a time
				extern Bool GameEngine_wantsStepStacks( void );
				extern void GameEngine_tellLateStacks( Int64 since, UnsignedInt logicFrame );
				if( GameEngine_wantsStepStacks() )
					GameEngine_tellLateStacks( tFrameStart, now );
			}
#endif
		}
	}

	// increment world time
	if (!m_startNewGame)
	{
		watchPlace();		// (G235) test runs
		countThoseInBuildings();		// (G241) test runs
		m_frame++;
	}
}

// ------------------------------------------------------------------------------------------------
/** Return the first object in the world list */
// ------------------------------------------------------------------------------------------------
Object *GameLogic::getFirstObject( void )
{
	LOGIC_WINDOW_READ( WINDOW_OBJECT_LIST );
	return m_objList;
}

// ------------------------------------------------------------------------------------------------
/** Return a new unique object id. */
// ------------------------------------------------------------------------------------------------
ObjectID GameLogic::allocateObjectID( void )
{
	/// @todo Find unused value in current object set
	ObjectID ret = m_nextObjID;
	m_nextObjID = (ObjectID)((UnsignedInt)m_nextObjID + 1);
	return ret;
}

// ------------------------------------------------------------------------------------------------
/** Add object ID to the lookup table */
// ------------------------------------------------------------------------------------------------
void GameLogic::addObjectToLookupTable( Object *obj )
{

	// sanity
	if( obj == NULL )
		return;

	// add to lookup
//	m_objHash[ obj->getID() ] = obj;
	ObjectID newID = obj->getID();
	while( newID >= m_objVector.size() ) // Fail case is hella rare, so faster to double up on size() call
		m_objVector.resize(m_objVector.size() * 2, NULL);

	const size_t stretch = (size_t)newID / OBJ_STRETCH;		// (G510)
	if( stretch >= m_objInStretch.size() )
		m_objInStretch.resize( stretch + 1, 0 );
	if( m_objVector[ newID ] == NULL )
		++m_objInStretch[ stretch ];

	m_objVector[ newID ] = obj;

}  // end addObjectToLookupTable

// ------------------------------------------------------------------------------------------------
/** A tick beside the render (LogicThread's startOverlap) makes its objects in room grown here, at the
	sync point, so addObjectToLookupTable does not reallocate m_objVector under a reader on the main
	thread.  Nothing observes the size past findObjectByID's bound, where a missing slot and a NULL one
	answer alike.  ponytail: a tick making more than 4096 objects still grows it in place. */
// ------------------------------------------------------------------------------------------------
void GameLogic::growObjectLookupForTick( void )
{
	if( (UnsignedInt)m_nextObjID + 4096 < m_objVector.size() )
		return;
	LogicThread::finishBetweenTicks();		// (G129) its searches look objects up
	while( (UnsignedInt)m_nextObjID + 4096 >= m_objVector.size() )
		m_objVector.resize( m_objVector.size() * 2, NULL );
}

// ------------------------------------------------------------------------------------------------
/** (G129) Between two ticks (rules generation 41): the pathfinder's zones when a rebuild is due, and the searches of the
	* path turns the next tick begins with.  Run on the game as the tick left it, on the logic thread while the main thread
	* does the client's work after the tick, or at once where the tick ran on the main thread itself; it changes nothing of
	* the game but the zones (LogicThread::finishBetweenTicks). */
Bool GameLogic::hasWorkBetweenTicks( void ) const
{
	return m_gameMode != GAME_NONE && !m_startNewGame && !m_loadingMap && !m_clearingGameData
		&& TheAI != NULL && TheAI->pathfinder() != NULL && TheAI->pathfinder()->worksBetweenTicks();
}

/* (G132, exact) Two thirds of a tick late in a big match is the logic thread waiting for memory: what it reads, the drawing has
	 pushed out of the processor's shared memory since the last tick.  Its helpers have nothing to do between two ticks, so they
	 read ahead of it what the tick's walks over the players' teams read (the scripts' areas and values, the AI players' teams)
	 and what the searches for objects in range do (each object's part in the map's grid), a player at a time.  Nothing is
	 changed and nothing is kept: only the memory is near when the tick begins.  "38:N" in a replay profile picks the parts
	 (1 the teams' members, 2 the grid's, 4 the players' rosters (G135), 0 none). */
static Int s_warmUpParts = -1;
static volatile UnsignedInt s_warmUpSum = 0;		// so that the reads are not left out

static void warmUpPlayerJob( Int index, void * )
{
	Player *player = ThePlayerList->getNthPlayer( index );
	if( player == NULL )
		return;
	if( s_warmUpParts & 4 )
		player->getRoster();		// (G135) up to date for the scripts at the beginning of the tick
	if( ( s_warmUpParts & 3 ) == 0 )
		return;
	UnsignedInt sum = 0;
	const Player::PrototypesWithTeams &teams = player->getPrototypesWithTeams();		// (G160)
	for( Player::PrototypesWithTeams::const_iterator it = teams.begin(); it != teams.end(); ++it )
	{
		for( DLINK_ITERATOR<Team> team = (*it)->iterate_TeamInstanceList(); !team.done(); team.advance() )
		{
			for( DLINK_ITERATOR<Object> member = team.cur()->iterate_TeamMemberList(); !member.done(); member.advance() )
			{
				const Object *obj = member.cur();
				if( s_warmUpParts & 1 )
					sum += obj->touchForWalks();
				if( ( s_warmUpParts & 2 ) && obj->friend_getConstPartitionData() != NULL )
					sum += obj->friend_getConstPartitionData()->touchForSearches();
			}
		}
	}
	s_warmUpSum = sum;
}

void GameLogic::warmUpForTick( void ) const
{
	if( s_warmUpParts < 0 )
	{
		std::vector< UnsignedInt > values;
		s_warmUpParts = ( GameLogic_autoTestCode( 38, &values ) && !values.empty() ) ? (Int)values.back() : 7;
	}
	if( s_warmUpParts == 0 || ThePlayerList == NULL || !LogicJobs::isEnabled() || LogicJobs::workerCount() == 0 )
		return;
	LogicJobs::parallel_for( ThePlayerList->getPlayerCount(), 1, warmUpPlayerJob, NULL );
}

// ------------------------------------------------------------------------------------------------
/** (G148, rules generation 46) What the next tick's units will ask of the map - where they steer for next - worked out by the
	* helpers before the tick, for every AI whose turn comes in it.  Run on the game as the last tick left it: between the two
	* ticks, or, where nothing was run there (a game just loaded, a tick on the main thread), as the first thing of the tick,
	* which is the same.  Which units: those due by now, wherever they wait on the schedule; one that something wakes at the
	* tick's beginning works its own out on its turn, as before. */
// ------------------------------------------------------------------------------------------------
void GameLogic::lookBeforeTickJob( Int index, void *context )
{
	const std::vector<UpdateModulePtr> &lookers = *(const std::vector<UpdateModulePtr> *)context;
	enum { LOOKERS_AHEAD = 2 };
	if( index + LOOKERS_AHEAD < (Int)lookers.size() )
		AIUpdateInterface::prefetchBlock( (const AIUpdateInterface *)lookers[ index + LOOKERS_AHEAD ] );
	AIUpdateInterface *ai = const_cast<AIUpdateInterface *>( lookers[ index ]->friend_getObject()->getAI() );
	GameLogic *logic = TheGameLogic;
	logic->m_lookWants[ index ] = ( ai != NULL && static_cast<UpdateModulePtr>( ai ) == lookers[ index ] ) ? ai->lookBeforeTick( logic->m_frame ) : 0;
}

/// (G181) beside the helpers' looks: the claims of the units whose second came in the tick that is over, which only path searches read
static void stampClaimsBeside( void *pathfinder )
{
	( (Pathfinder *)pathfinder )->stampClaimsLater();
}

void GameLogic::lookBeforeTick( void )
{
	if( m_lookedFrame == m_frame || !m_scheduleOn || getRulesGeneration() < RULES_GENERATION_G148 )
		return;
	m_lookedFrame = m_frame;
	m_lookers.clear();
	m_lookWants.clear();
	for( std::vector<ScheduleEntry>::const_iterator it = m_scheduleNext.begin(); it != m_scheduleNext.end() && ( it->key >> 62 ) == PHASE_INITIAL; ++it )
		if( stillScheduled( *it ) && it->module->friend_getNextCallFrame() <= m_frame )
			m_lookers.push_back( it->module );
	for( Int at = m_scheduleHead[ m_frame & ( SCHEDULE_FRAMES - 1 ) ]; at >= 0; at = m_scheduleNodes[ at ].next )
	{
		const ScheduleEntry &entry = m_scheduleNodes[ at ].entry;
		if( ( entry.key >> 62 ) == PHASE_INITIAL && stillScheduled( entry ) && entry.module->friend_getNextCallFrame() <= m_frame )
			m_lookers.push_back( entry.module );
	}
	if( m_lookers.empty() )
		return;
#ifdef DEBUG_LOGGING
	const Int64 started = Clock_Ticks();
#endif
	m_lookWants.resize( m_lookers.size(), 0 );
	Pathfinder *const pathfinder = TheAI->pathfinder();
	LogicJobs::parallel_for_beside( (Int)m_lookers.size(), 8, lookBeforeTickJob, &m_lookers,
		pathfinder->worksBetweenTicks() ? stampClaimsBeside : NULL, pathfinder );
#ifdef DEBUG_LOGGING
	static UnsignedInt s_told = 0, s_looks = 0, s_lookers = 0;
	static Int64 s_spent = 0;
	++s_looks;
	s_lookers += (UnsignedInt)m_lookers.size();
	s_spent += Clock_Ticks() - started;
	if( m_frame < s_told )
		s_told = 0;
	if( m_frame >= s_told + 900 )
	{
		DEBUG_LOG(( "LOOKS AHEAD frame %u: %u AIs before each of %u ticks, %.2f ms\n", m_frame, s_lookers / s_looks, s_looks,
			(Real)( (double)s_spent * 1000.0 / (double)Clock_Ticks_Per_Second() / s_looks ) ));
		s_told = m_frame;
		s_looks = s_lookers = 0;
		s_spent = 0;
	}
#endif
}

// ------------------------------------------------------------------------------------------------
/** (G150, rules generation 47) The searches for a target the next tick's units will begin with - an idle unit's or a turret's look
	* round, a guard's, a hunter's - made before the tick, on the game as the last one left it: between the two, where the logic
	* thread has nothing else to do while the client works, or as the tick begins.  Each unit keeps what it found, or that there was
	* nothing, and takes it on its turn (AIUpdateInterface::takeTargetLook).  The save keeps it too: a game just loaded cannot see
	* before its partition has been updated. */
// ------------------------------------------------------------------------------------------------
void GameLogic::lookForTargetsBeforeTick( void )
{
	if( m_targetsFrame == m_frame || m_lookedFrame != m_frame || !m_scheduleOn || getRulesGeneration() < RULES_GENERATION_G150 )
		return;
	m_targetsFrame = m_frame;
#ifdef DEBUG_LOGGING
	const Int64 started = Clock_Ticks();
#endif
	m_lookingForTargets = TRUE;
	const size_t count = m_lookWants.size();
	for( size_t i = 0; i < count; ++i )
	{
		if( m_lookWants[ i ] == 0 )
			continue;
		AIUpdateInterface *ai = const_cast<AIUpdateInterface *>( m_lookers[ i ]->friend_getObject()->getAI() );
		if( ai != NULL )
			ai->lookForTargetsAhead( m_frame, m_lookWants[ i ] );
	}
	m_lookingForTargets = FALSE;
#ifdef DEBUG_LOGGING
	static UnsignedInt s_told = 0, s_looks = 0;
	static Int64 s_spent = 0;
	++s_looks;
	s_spent += Clock_Ticks() - started;
	if( m_frame < s_told )
		s_told = 0;
	if( m_frame >= s_told + 900 )
	{
		extern void AIUpdate_targetLookStats( UnsignedInt *made, UnsignedInt *taken, UnsignedInt *stale, UnsignedInt *own );
		UnsignedInt made = 0, taken = 0, stale = 0, own = 0;
		AIUpdate_targetLookStats( &made, &taken, &stale, &own );
		DEBUG_LOG(( "TARGET LOOKS frame %u: %.1f made before each of %u ticks in %.2f ms, %.1f taken, %.2f gone stale; %.1f more made by the units on their turn\n",
			m_frame, (Real)made / s_looks, s_looks, (Real)( (double)s_spent * 1000.0 / (double)Clock_Ticks_Per_Second() / s_looks ),
			(Real)taken / s_looks, (Real)stale / s_looks, (Real)own / s_looks ));
		s_told = m_frame;
		s_looks = 0;
		s_spent = 0;
	}
#endif
}

/* (G158, exact) Since the last tick the drawing has pushed most of what the units' turns read out of the memory the processors have
	 in common.  The helpers have nothing to do just now, so they fetch it back from the far one, a stretch of the units whose turn comes
	 in the tick each, a stage at a time as lookAheadInSchedule does.  Hints only; over as soon as the tick is there. */
void GameLogic::fetchForTickJob( Int index, void *context )
{
	if( LogicThread::isTickThere() )
		return;
	const std::vector<UpdateModulePtr> &units = *(const std::vector<UpdateModulePtr> *)context;
	enum { FETCH_BLOCK = 8, FETCH_OBJECT = 5, FETCH_SATELLITES = 2 };
	const Int left = (Int)units.size() - index;
	if( left > FETCH_BLOCK )
		AIUpdateInterface::prefetchBlock( (const AIUpdateInterface *)units[ index + FETCH_BLOCK ] );
	if( left > FETCH_OBJECT )
		units[ index + FETCH_OBJECT ]->friend_getObject()->prefetchForMove();
	if( left > FETCH_SATELLITES )
	{
		const Object *obj = units[ index + FETCH_SATELLITES ]->friend_getObject();
		obj->prefetchSatellites();
		if( obj->getAI() != NULL )
			obj->getAI()->prefetchSatellites();
		askForDrawable( obj->getDrawable() );
		askForPlace( obj );
	}
	if( units[ index ]->friend_getObject()->getAI() != NULL )
		units[ index ]->friend_getObject()->getAI()->prefetchThoughts();
}

/// (G155, exact) LogicThread's getReady: what the tick begins with, into this processor's memory
UnsignedInt GameLogic::readAheadOfTick( Bool helpersToo ) const
{
	if( helpersToo && !m_lookers.empty() && m_lookedFrame == m_frame && LogicJobs::isEnabled() && LogicJobs::workerCount() > 0 )
		LogicJobs::parallel_for( (Int)m_lookers.size(), 32, fetchForTickJob, const_cast<std::vector<UpdateModulePtr> *>( &m_lookers ) );
	return TheScriptEngine != NULL ? TheScriptEngine->readAhead() : 0;		// last, so that it is what this processor has nearest
}

/// (G181) the pause's work that is the logic thread's own, done while the helpers search for paths; the second call finds it done
void GameLogic::ownWorkBetweenTicks( void *logic )
{
	( (GameLogic *)logic )->lookForTargetsBeforeTick();		// (G150) with answerQueriesAhead's answers
	TheScriptEngine->askAhead();														// (G164)
}

void GameLogic::workBetweenTicks( void )
{
	TheAI->pathfinder()->readyZonesBetweenTicks();
	lookBeforeTick();														// (G148)
	warmUpForTick();
	ThePartitionManager->answerQueriesAhead();		// (G134) what it reads is what the tick's units read first
	TheAI->pathfinder()->searchBetweenTicks( ownWorkBetweenTicks, this );
	TheAI->pathfinder()->readyClearanceBetweenTicks();		// (G391)
	AIPlayer::readyStartFieldBetweenTicks();							// (G392)
#ifdef DEBUG_LOGGING
	if( s_censusDue != 0 )		// (G389) the last of it: nothing waits for the log
	{
		const UnsignedInt of = s_censusDue;
		s_censusDue = 0;
		if( of + 1 == m_frame )
		{
			if( of % ( 30 * LOGICFRAMES_PER_SECOND ) == 0 )
				logCrateCensus( m_objList, of );
			logStuckCensus( m_objList, of );
		}
	}
#endif
}

// ------------------------------------------------------------------------------------------------
/** Remove object from the ID lookup table */
// ------------------------------------------------------------------------------------------------
void GameLogic::removeObjectFromLookupTable( Object *obj )
{

	// sanity
	if( obj == NULL )
		return;

	// remove from lookup table
//	m_objHash.erase( obj->getID() );
	if( m_objVector[ obj->getID() ] != NULL )
		--m_objInStretch[ (size_t)obj->getID() / OBJ_STRETCH ];		// (G510)
	m_objVector[ obj->getID() ] = NULL;

}  // end removeObjectFromLookupTable

// ------------------------------------------------------------------------------------------------
/** Given an object, register it with the GameLogic and give it a unique ID. */
// ------------------------------------------------------------------------------------------------
void GameLogic::registerObject( Object *obj )
{
	++TheLogicProfileObjectsMade;		// (Multi-Core 14) a count the profile reads; nothing else does

	// add the object to the global list
	obj->prependToList(&m_objList);
	obj->friend_setListSeq( ++m_objListSeq );		// (G115t) the head has the largest
	obj->friend_setRowPlace( (Int)m_objRow.size() );		// (G155)
	m_objRow.push_back( obj );

	// add object to lookup table
	addObjectToLookupTable( obj );

	UnsignedInt now = TheGameLogic->getFrame();
	if (now == 0)
		now = 1;
	for (BehaviorModule** b = obj->getBehaviorModules(); *b; ++b)
	{
#ifdef DIRECT_UPDATEMODULE_ACCESS
		// evil, but necessary at this point. (srj)
		UpdateModulePtr u = (UpdateModulePtr)((*b)->getUpdate());
#else
		UpdateModulePtr u = (*b)->getUpdate();
#endif
		if (!u)
			continue;

		UnsignedInt when = u->friend_getNextCallFrame();
#ifdef ALLOW_NONSLEEPY_UPDATES
		if (when == 0)
		{
			// zero is the magic value for "never sleeps"
			m_normalUpdates.push_back(u);
		}
		else
#else
		// note that 'when' can be zero here for any update module
		// that didn't bother to call setWakeFrame() in its ctor.
		// this is legal.
		if (when == 0)
			u->friend_setNextCallFrame(now);
#endif
		{
			DEBUG_ASSERTCRASH(u->friend_getNextCallFrame() >= now, ("you may not specify a zero initial sleep time for sleepy modules (%d %d)",u->friend_getNextCallFrame(),now));
			pushSleepyUpdate(u, (Int)( b - obj->getBehaviorModules() ));
		}
	}

}

// ------------------------------------------------------------------------------------------------
/** create an object based on the thing template, the reason that this is
	* here and not in the ThingFactory is so that we can mirror what the
	* creation process is on the client side because clients have specific
	* device dependent drawables (such as a W3DDrawable derived from Drawable).
	* here we will allocate an object of the correct type based on thing
	* template properties
	*
	* if we want to have the thing manager actually contain the pools of
	* object and drawable storage it seems OK to have it be friends with the
	* GameLogic/Client for those purposes, or we could put the allocation pools
	* in the GameLogic and GameClient themselves */
// ------------------------------------------------------------------------------------------------
Object *GameLogic::friend_createObject( const ThingTemplate *thing, const ObjectStatusMaskType &statusBits, Team *team )
{
	Object *obj;

	obj = newInstance(Object)( thing, statusBits, team );

	return obj;
} 

// ------------------------------------------------------------------------------------------------
/** (G93c) obj, as it stands, is on the ground in a deadly kill zone cell (Object::isTouchingKillZone).  Who comes
	* first is who moved first, which every machine agrees on; the end of the frame looks again. */
// ------------------------------------------------------------------------------------------------
void GameLogic::noteKillZoneEntry( Object *obj )
{
	if( obj != NULL )
		m_killZoneQueue.push_back( obj->getID() );
}

// ------------------------------------------------------------------------------------------------
/** (G93c, 2026-12-19, Hotstepper: whatever moves into the creeks is lost,
	* unless it flies over them)  The last thing a frame does: whoever was seen in
	* a kill zone during it and still touches one dies, burned in lava, plainly in a dry hole.  A death can let
	* more out where it happened (a pilot out of his vehicle): they are taken in the same frame, round after round,
	* so nothing is left over between frames for a save to keep. */
// ------------------------------------------------------------------------------------------------
#ifdef DEBUG_LOGGING
// ------------------------------------------------------------------------------------------------
/** (G95b) Logging only, nothing changes: the crates that lie on the map (not inside a parachute or a plane), by
	* kind and by where they lie, beside the supply drop zones.  A crate that lands on a drop zone is the zone's at
	* once (MoneyCrateCollide BuildingPickup), so a pile beside one is one it never touched. */
// ------------------------------------------------------------------------------------------------
static void logCrateCensus( Object *objList, UnsignedInt frame )
{
	struct CrateKind { const ThingTemplate *tmpl; Int count; Int nearZone; Int aloft; };
	struct CratePile { Int key; Int count; Real sx, sy, sGround, sAbove; };
	std::vector<Coord3D> zones;
	std::vector<CrateKind> kinds;
	std::vector<CratePile> piles;
	Int crates = 0, carried = 0;
	const Real PILE_CELL = 500.0f;
	const Real NEAR_ZONE = 200.0f;
	for( Object *obj = objList; obj; obj = obj->getNextObject() )
		if( !obj->isDestroyed() && obj->isKindOf( KINDOF_FS_SUPPLY_DROPZONE ) && obj->isKindOf( KINDOF_STRUCTURE ) )
			zones.push_back( *obj->getPosition() );
	for( Object *obj = objList; obj; obj = obj->getNextObject() )
	{
		if( obj->isDestroyed() || !obj->isKindOf( KINDOF_CRATE ) )
			continue;
		if( obj->getContainedBy() != NULL )
		{
			++carried;
			continue;
		}
		++crates;
		const Coord3D *p = obj->getPosition();
		const Real ground = TheTerrainLogic->getGroundHeight( p->x, p->y );
		const Real above = p->z - ground;
		Real nearest2 = 1.0e18f;
		for( size_t z = 0; z < zones.size(); ++z )
		{
			const Real dx = zones[ z ].x - p->x, dy = zones[ z ].y - p->y;
			if( dx * dx + dy * dy < nearest2 )
				nearest2 = dx * dx + dy * dy;
		}
		size_t k = 0;
		while( k < kinds.size() && kinds[ k ].tmpl != obj->getTemplate() )
			++k;
		if( k == kinds.size() )
		{
			CrateKind ck = { obj->getTemplate(), 0, 0, 0 };
			kinds.push_back( ck );
		}
		++kinds[ k ].count;
		if( nearest2 <= NEAR_ZONE * NEAR_ZONE )
			++kinds[ k ].nearZone;
		if( above > 3.0f )
			++kinds[ k ].aloft;
		const Int key = (Int)floorf( p->x / PILE_CELL ) * 4096 + (Int)floorf( p->y / PILE_CELL );
		size_t c = 0;
		while( c < piles.size() && piles[ c ].key != key )
			++c;
		if( c == piles.size() )
		{
			CratePile cp = { key, 0, 0.0f, 0.0f, 0.0f, 0.0f };
			piles.push_back( cp );
		}
		++piles[ c ].count;
		piles[ c ].sx += p->x;
		piles[ c ].sy += p->y;
		piles[ c ].sGround += ground;
		piles[ c ].sAbove += above;
	}
	if( crates == 0 && carried == 0 )
		return;
	char line[ 2048 ];
	Int len = snprintf( line, sizeof( line ), "CRATE CENSUS frame %u: %d crates on the ground, %d carried (parachutes, planes); %d drop zones |",
		frame, crates, carried, (Int)zones.size() );
	for( size_t k = 0; k < kinds.size() && k < 10 && len > 0 && len < (Int)sizeof( line ) - 160; ++k )
		len += snprintf( line + len, sizeof( line ) - len, " %s %d (%d within %.0f of a drop zone, %d above the ground)",
			kinds[ k ].tmpl->getName().str(), kinds[ k ].count, kinds[ k ].nearZone, NEAR_ZONE, kinds[ k ].aloft );
	DEBUG_LOG(( "%s\n", line ));
	// the biggest piles, biggest first (a pile = the crates in one 500 x 500 square)
	for( Int shown = 0; shown < 8 && !piles.empty(); ++shown )
	{
		size_t best = 0;
		for( size_t c = 1; c < piles.size(); ++c )
			if( piles[ c ].count > piles[ best ].count )
				best = c;
		const CratePile &cp = piles[ best ];
		if( cp.count < 3 )
			break;
		const Real mx = cp.sx / cp.count, my = cp.sy / cp.count;
		Real nearest2 = 1.0e18f;
		for( size_t z = 0; z < zones.size(); ++z )
		{
			const Real dx = zones[ z ].x - mx, dy = zones[ z ].y - my;
			if( dx * dx + dy * dy < nearest2 )
				nearest2 = dx * dx + dy * dy;
		}
		DEBUG_LOG(( "CRATE PILE frame %u: %d crates about (%.0f,%.0f), ground %.0f, %.1f above it on average, nearest drop zone %s%.0f away\n",
			frame, cp.count, mx, my, cp.sGround / cp.count, cp.sAbove / cp.count, zones.empty() ? "(none) " : "",
			zones.empty() ? 0.0f : sqrtf( nearest2 ) ));
		piles.erase( piles.begin() + best );
	}
}
#endif

#ifdef DEBUG_LOGGING
// ------------------------------------------------------------------------------------------------
/** (G117b) Logging only, nothing changes (2026-12-21, for Hotstepper v4, to check that everything moves
	* as it should): every 10 s of game time, the ground units that want to move - their AI moving, a
	* path, or a path asked for - but are still within 2 cells of where they stood when that began.  At 20 s such a
	* unit gets a line (where, its goal, its AI state), and again each minute it stays; a line a census sums them up.
	* It reads positions and the AI's own state only (no heights, nothing cached), so the match plays the same. */
// ------------------------------------------------------------------------------------------------
/* (G310) Test runs only, "900016:1": the combat bikes on the map's walls.  Every tick, for each bike, whether the ground under it rose or fell
	 like a wall (more than three times as much as it moved); such a run that gains or loses 30 in all is a wall it went up or down. */
struct BikeRec { Real x, y, z, run; UnsignedInt frame; };
static std::map<ObjectID, BikeRec> s_bikes;
static Int s_bikeProbe = -1;
static UnsignedInt s_bikesUp = 0, s_bikesDown = 0, s_bikeSteps = 0, s_bikesTold = 0;
static void probeBikes( Object *objList, UnsignedInt frame )
{
	if( s_bikeProbe < 0 )
	{
		extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
		std::vector< UnsignedInt > values;
		s_bikeProbe = GameLogic_autoTestCode( 900016, &values ) && !values.empty() && values.back() != 0 ? 1 : 0;
	}
	if( s_bikeProbe == 0 )
		return;
	for( Object *obj = objList; obj; obj = obj->getNextObject() )
	{
		if( !obj->isKindOf( KINDOF_VEHICLE ) || obj->isEffectivelyDead() || obj->getContainedBy() != NULL
				|| strstr( obj->getTemplate()->getName().str(), "CombatBike" ) == NULL )
			continue;
		++s_bikeSteps;
		Coord3D here = *obj->getPosition();
		const Real ground = TheTerrainLogic->getGroundHeight( here.x, here.y );
		const Bool flies = here.z > ground + 3.0f;		// off an edge, in the air: what rises under it then it does not climb
		here.z = ground;
		const Coord3D *p = &here;
		BikeRec &rec = s_bikes[ obj->getID() ];
		if( rec.frame + 1 != frame )
			rec.run = 0.0f;
		else
		{
			const Real rise = p->z - rec.z, moved = (Real)sqrt( sqr( p->x - rec.x ) + sqr( p->y - rec.y ) );
			const Bool steep = fabs( rise ) > 3.0f * moved + 1.0f && !( flies && rise > 0.0f );
			if( steep && ( rec.run == 0.0f || ( rise > 0.0f ) == ( rec.run > 0.0f ) ) )
				rec.run += rise;
			else
			{
				if( fabs( rec.run ) >= 30.0f )
				{
					++( rec.run > 0.0f ? s_bikesUp : s_bikesDown );
					DEBUG_LOG(( "BIKE frame %u player %d id %u went %s a wall of %.0f, now at (%.0f,%.0f,%.0f)\n", frame,
						obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerIndex() : -1, (UnsignedInt)obj->getID(),
						rec.run > 0.0f ? "UP" : "down", fabs( rec.run ), p->x, p->y, p->z ));
				}
				rec.run = steep ? rise : 0.0f;
			}
		}
		rec.x = p->x; rec.y = p->y; rec.z = p->z; rec.frame = frame;
	}
	if( frame >= s_bikesTold + 60 * LOGICFRAMES_PER_SECOND )
	{
		s_bikesTold = frame;
		DEBUG_LOG(( "BIKES frame %u, rules %d: %.0f minutes of bikes, walls gone UP %u, down %u\n", frame, TheGameLogic->getRulesGeneration(),
			s_bikeSteps / ( 60.0 * LOGICFRAMES_PER_SECOND ), s_bikesUp, s_bikesDown ));
	}
}

struct StuckRec { Real x, y; UnsignedInt since, lastLog; };
static std::map<ObjectID, StuckRec> s_stuckUnits;
static UnsignedInt s_stuckLastFrame = 0;

static void logStuckCensus( Object *objList, UnsignedInt frame )
{
	if( frame < s_stuckLastFrame )
		s_stuckUnits.clear();		// another match
	s_stuckLastFrame = frame;
	const Real NEAR2 = 20.0f * 20.0f;
	const UnsignedInt FIRST = 20 * LOGICFRAMES_PER_SECOND, AGAIN = 60 * LOGICFRAMES_PER_SECOND;
	const Int MAX_LINES = 40;
	std::map<ObjectID, StuckRec> next;
	Int moving = 0, stuck = 0, lines = 0, over = 0;
	for( Object *obj = objList; obj; obj = obj->getNextObject() )
	{
		if( obj->isEffectivelyDead() || obj->getContainedBy() != NULL )
			continue;
		if( obj->isKindOf( KINDOF_STRUCTURE ) || obj->isKindOf( KINDOF_AIRCRAFT ) || obj->isKindOf( KINDOF_PROJECTILE ) )
			continue;
		if( obj->isDisabledByType( DISABLED_UNMANNED ) )
			continue;		// (G487) its driver was shot: it stands because nobody is in it (they were two thirds of an island match's count)
		const AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;
		if( !ai->isMoving() && ai->getPath() == NULL && !ai->isWaitingForPath() )
			continue;
		++moving;
		const Coord3D *p = obj->getPosition();
		StuckRec rec;
		rec.x = p->x; rec.y = p->y; rec.since = frame; rec.lastLog = 0;
		std::map<ObjectID, StuckRec>::const_iterator it = s_stuckUnits.find( obj->getID() );
		if( it != s_stuckUnits.end() )
		{
			const Real dx = p->x - it->second.x, dy = p->y - it->second.y;
			if( dx * dx + dy * dy < NEAR2 )
				rec = it->second;		// still where it was: the same stand
		}
		const UnsignedInt held = frame - rec.since;
		if( held >= FIRST )
		{
			++stuck;
			if( rec.lastLog == 0 || frame - rec.lastLog >= AGAIN )
			{
				if( lines < MAX_LINES )
				{
					const Coord3D *g = ai->getGoalPosition();
					const Real gx = g ? g->x : 0.0f, gy = g ? g->y : 0.0f;
					DEBUG_LOG(( "UNIT STUCK frame %u player %d id %u '%s' at (%.0f,%.0f) for %u s, goal (%.0f,%.0f) %.0f away, "
						"state %d, %s\n", frame, obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerIndex() : -1,
						(UnsignedInt)obj->getID(), obj->getTemplate()->getName().str(), p->x, p->y, held / LOGICFRAMES_PER_SECOND,
						gx, gy, (Real)sqrt( sqr( gx - p->x ) + sqr( gy - p->y ) ), (Int)ai->getCurrentStateID(),
						ai->isWaitingForPath() ? "waiting for a path" : ( ai->getPath() != NULL ? "has a path" : "no path" ) ));
					++lines;
					rec.lastLog = frame;
					// (G117c) logging only: a unit waiting for its path a minute or more - why it is still waiting
					if( ai->isWaitingForPath() && held >= 60 * LOGICFRAMES_PER_SECOND )
					{
						char wait[ 400 ];
						ai->debugPathWait( wait, (Int)sizeof( wait ) );
						DEBUG_LOG(( "PATH WAITER frame %u id %u: %s\n", frame, (UnsignedInt)obj->getID(), wait ));
					}
				}
				else
					++over;
			}
		}
		next[ obj->getID() ] = rec;
	}
	s_stuckUnits.swap( next );
	DEBUG_LOG(( "STUCK CENSUS frame %u: %d ground units on the move, %d of them in the same spot 20 s or more (%d lines, %d not shown)\n",
		frame, moving, stuck, lines, over ));
}
#endif

static Int s_killZoneDeaths = 0;							///< for the log: this match's, counted from the first
static UnsignedInt s_killZoneLastFrame = 0;

void GameLogic::processKillZoneDeaths( void )
{
	if( m_killZoneQueue.empty() )
		return;
	if( m_frame < s_killZoneLastFrame )
		s_killZoneDeaths = 0;		// another match
	s_killZoneLastFrame = m_frame;
	const Int KILL_ZONE_ROUNDS = 16;
	Int round = 0;
	while( !m_killZoneQueue.empty() && round < KILL_ZONE_ROUNDS )
	{
		++round;
		std::vector<ObjectID> queue;
		queue.swap( m_killZoneQueue );
		for( size_t i = 0; i < queue.size(); ++i )
		{
			Object *obj = findObjectByID( queue[ i ] );
			UnsignedByte zone = 0;
			if( obj == NULL || obj->isDestroyed() || !obj->isTouchingKillZone( &zone ) )
				continue;
			const Bool lava = ( zone & WorldHeightMapData::KILL_ZONE_LAVA ) != 0;
			++s_killZoneDeaths;
			if( s_killZoneDeaths <= 400 )
				DEBUG_LOG(( "KILL ZONE frame %u: %s id %u player %d at (%.0f, %.0f), %s (death %d)\n", m_frame,
					obj->getTemplate()->getName().str(), (UnsignedInt)obj->getID(),
					obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerIndex() : -1,
					obj->getPosition()->x, obj->getPosition()->y, lava ? "lava" : "a dry hole", s_killZoneDeaths ));
			obj->kill( DAMAGE_UNRESISTABLE, lava ? DEATH_BURNED : DEATH_NORMAL );
		}
	}
	if( !m_killZoneQueue.empty() )
	{
		DEBUG_LOG(( "KILL ZONE frame %u: %d still in a kill zone after %d rounds, looked at again next time one moves\n",
			m_frame, (Int)m_killZoneQueue.size(), KILL_ZONE_ROUNDS ));
		m_killZoneQueue.clear();
	}
}

// ------------------------------------------------------------------------------------------------
/** Mark the object as destroyed, and place on list for deletion at the end of the next update.
 * This is the only interface to destroy objects - objects cannot be directly deleted. */
// ------------------------------------------------------------------------------------------------
void GameLogic::destroyObject( Object *obj )
{
	DEBUG_ASSERTCRASH(obj != NULL, ("destroying null object"));

	// if already flagged for destruction, ignore
	if (!obj || obj->isDestroyed())
		return;

	// run the object onDestroy event if provied
	for (BehaviorModule** m = obj->getBehaviorModules(); *m; ++m)
	{
		DestroyModuleInterface* destroy = (*m)->getDestroy();
		if (destroy)
			destroy->onDestroy();
	}

	// mark object as destroyed
	obj->setStatus( MAKE_OBJECT_STATUS_MASK( OBJECT_STATUS_DESTROYED ) );

	// We desperately need to stop here, or else the destructor of the statemachine will try to do
	// stopping logic, which uses virtual functions and deleted modules, which will crash us.
	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if( ai )
	{
		ai->setLocomotorGoalNone();
		ai->destroyPath();
	}

	// add to end of destruction list, in case something is being destroyed and trying to destroy subobjects
	m_objectsToDestroy.push_back(obj);

	// run any on destroy logic internal to the object
	obj->onDestroy();

	// remove wall pieces from the pathfinder
	if( obj->isKindOf( KINDOF_WALK_ON_TOP_OF_WALL ) )
		TheAI->pathfinder()->removeWallPiece( obj );

	//Clean up special power shortcut bars
	if( obj->hasAnySpecialPower() )
	{
		if( ThePlayerList->getLocalPlayer() == obj->getControllingPlayer() )
		{
			TheControlBar->markUIDirty();
		}
	}


}  // end destroyObject

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Bool inCRCGen = FALSE;
/* (G86f) Rules generation 2: the partition manager's part of the game's checksum, its cells in CRC_PARTITION_RUNS runs
	 by index, each run its own checksum from zero, the runs' checksums then folded into the game's in order.  On
	 Hotstepper with 56 computer players that part was 8-17 ms of the checksum every 100 frames, one word after
	 another into one running sum (each word's fold waits on the last); the runs are worked out side by side on the
	 logic's helpers.  The runs are fixed by the cell count, so every machine and every number of helpers gets the
	 same checksum.  A match of an earlier rules generation, and every replay recorded before, keeps the old one. */
enum { CRC_PARTITION_RUNS = 64 };
struct CRCPartitionRuns
{
	Int cells;
	UnsignedInt sums[ CRC_PARTITION_RUNS ];
};
static void crcPartitionRunJob( Int index, void *context )
{
	CRCPartitionRuns *runs = (CRCPartitionRuns *)context;
	XferCRC run;
	run.open( AsciiString::TheEmptyString );
	ThePartitionManager->crcCells( &run, (Int)( (Int64)runs->cells * index / CRC_PARTITION_RUNS ),
		(Int)( (Int64)runs->cells * ( index + 1 ) / CRC_PARTITION_RUNS ) );
	runs->sums[ index ] = run.getCRC();
	run.close();
}

/* (G388, rules generation 55) The objects the same way: in CRC_OBJECT_RUNS runs by their numbers, each run its own sum from zero.  One after
	 another through seven thousand objects, each somewhere else in the memory, the sum made every hundredth tick of a match of 64 four to
	 five milliseconds longer than its neighbours.  The numbers handed out so far decide the runs, the same on every machine. */
enum { CRC_OBJECT_RUNS = 64 };
struct CRCObjectRuns
{
	Int numbers;		///< the next object's number
	Bool evidence;			///< and what each object added to it (CRCSnapshotRing.h), into s_crcRunEvidence
	UnsignedInt sums[ CRC_OBJECT_RUNS ];
};
static std::vector< CRCObjectEntry > s_crcRunEvidence[ CRC_OBJECT_RUNS ];		///< a run's own; the ring takes them in the runs' order
static void crcObjectRunJob( Int index, void *context )
{
	CRCObjectRuns *runs = (CRCObjectRuns *)context;
	XferCRC run;
	run.open( AsciiString::TheEmptyString );
	const Int to = (Int)( (Int64)runs->numbers * ( index + 1 ) / CRC_OBJECT_RUNS );
	for( Int id = (Int)( (Int64)runs->numbers * index / CRC_OBJECT_RUNS ); id < to; ++id )
	{
		Object *const obj = TheGameLogic->findObjectByID( (ObjectID)id );
		if( obj == NULL )
			continue;
		run.xferSnapshot( obj );
		if( runs->evidence )
		{
			const Coord3D *pos = obj->getPosition();
			CRCObjectEntry entry;
			entry.m_id = (UnsignedInt)obj->getID();
			entry.m_runningCRC = run.getCRC();
			entry.m_x = pos->x;
			entry.m_y = pos->y;
			entry.m_z = pos->z;
			entry.m_health = obj->getBodyModule()->getHealth();
			s_crcRunEvidence[ index ].push_back( entry );
		}
	}
	runs->sums[ index ] = run.getCRC();
	run.close();
}

UnsignedInt GameLogic::getCRC( Int mode, AsciiString deepCRCFileName )
{
	LogicThread::finishBetweenTicks();		// (G129)
	if (mode != CRC_RECALC)
		return m_CRC;

	setFPMode();

	LatchRestore<Bool> latch(inCRCGen, !isInGameLogicUpdate());

	XferCRC *xferCRC;
	AsciiString marker;
	if (deepCRCFileName.isNotEmpty())
	{
		xferCRC = NEW XferDeepCRC;
		xferCRC->open(deepCRCFileName.str());
	}
	else
	{
		AsciiString crcName;
#ifdef DEBUG_CRC
		if (isInGameLogicUpdate() && g_keepCRCSaves && m_frame < 5)
		{
			xferCRC = NEW XferDeepCRC;
			crcName.format("logicFrame%d.crc", (m_frame%5));
		}
		else
#endif DEBUG_CRC
		{
			xferCRC = NEW XferCRC;
			crcName = "lightCRC";
		}
		xferCRC->open(crcName);
	}

	// calculate CRCs
	Object *obj;
	DEBUG_ASSERTCRASH(this == TheGameLogic, ("Not in GameLogic"));
	if (isInGameLogicUpdate())
	{
		CRCGEN_LOG(("CRC at start of frame %d is 0x%8.8X\n", m_frame, xferCRC->getCRC()));
	}

	/* Keep the evidence for a mismatch nobody knows about yet: the running CRC after each object,
		 for the last few CRC frames.  It costs one vector fill on the frames the game already CRCs
		 itself on, and it is the difference between "the world diverged" and "this object diverged".
		 See CRCSnapshotRing.h. */
	Bool recordSnapshot = isInGameLogicUpdate() && TheRecorder && TheRecorder->isMultiplayer();
	if (recordSnapshot)
		m_crcSnapshots.beginSnapshot( m_frame );

	const Int64 crcT0 = Clock_Ticks();		// (G86e) diagnostics: SLOW CRC
	marker = "MARKER:Objects";
	xferCRC->xferAsciiString(&marker);
	const Bool objectRuns = m_rulesGeneration >= RULES_GENERATION_G387 && xferCRC->getXferMode() == XFER_CRC;		// (G388)
	if( objectRuns )
	{
		CRCObjectRuns runs;
		runs.numbers = (Int)m_nextObjID;
		runs.evidence = recordSnapshot;
		if( recordSnapshot )
			for( Int k = 0; k < CRC_OBJECT_RUNS; ++k )
			{
				s_crcRunEvidence[ k ].clear();
				if( s_crcRunEvidence[ k ].capacity() < 256 )
					s_crcRunEvidence[ k ].reserve( 256 );		// here: a run seldom has to ask for memory
			}
		if( isInGameLogicUpdate() )
			LogicJobs::parallel_for( CRC_OBJECT_RUNS, 1, crcObjectRunJob, &runs );
		else
			for( Int k = 0; k < CRC_OBJECT_RUNS; ++k )
				crcObjectRunJob( k, &runs );
		for( Int k = 0; k < CRC_OBJECT_RUNS; ++k )
		{
			xferCRC->xferUnsignedInt( &runs.sums[ k ] );
			if( recordSnapshot && !s_crcRunEvidence[ k ].empty() )
				m_crcSnapshots.addObjects( &s_crcRunEvidence[ k ][ 0 ], s_crcRunEvidence[ k ].size() );
		}
	}
	else for( obj = m_objList; obj; obj=obj->getNextObject() )
	{
		xferCRC->xferSnapshot( obj );
		if (recordSnapshot)
		{
			const Coord3D *pos = obj->getPosition();
			BodyModuleInterface *body = obj->getBodyModule();
			m_crcSnapshots.addObject( (UnsignedInt)obj->getID(), xferCRC->getCRC(),
																pos->x, pos->y, pos->z, body->getHealth() );
		}
	}
	// the rest only observe the running CRC: each section's end goes in the ring as well (CRCSection)
	if (recordSnapshot)
		m_crcSnapshots.setSectionCRC( CRC_SECTION_OBJECTS, xferCRC->getCRC() );
	TheCRCDiagParts[ 0 ] = xferCRC->getCRC();	// (tcdiag)
	UnsignedInt seed = GetGameLogicRandomSeedCRC();
	if (isInGameLogicUpdate())
	{
		CRCGEN_LOG(("CRC after objects for frame %d is 0x%8.8X\n", m_frame, xferCRC->getCRC()));
	}

	if (isInGameLogicUpdate())
	{
		CRCGEN_LOG(("RandomSeed: %d\n", seed));
	}
	if (xferCRC->getXferMode() == XFER_CRC)
	{
		xferCRC->xferUnsignedInt( &seed );
	}
	const Int64 crcT1 = Clock_Ticks();
	marker = "MARKER:ThePartitionManager";
	xferCRC->xferAsciiString(&marker);
	if( m_rulesGeneration >= RULES_GENERATION_G86 && xferCRC->getXferMode() == XFER_CRC && ThePartitionManager != NULL )
	{
		// (G86f) in runs, side by side (CRC_PARTITION_RUNS); on the thread running the update only, else one after another
		CRCPartitionRuns runs;
		runs.cells = ThePartitionManager->getTotalCellCount();
		if( isInGameLogicUpdate() )
			LogicJobs::parallel_for( CRC_PARTITION_RUNS, 1, crcPartitionRunJob, &runs );
		else
			for( Int k = 0; k < CRC_PARTITION_RUNS; ++k )
				crcPartitionRunJob( k, &runs );
		for( Int k = 0; k < CRC_PARTITION_RUNS; ++k )
			xferCRC->xferUnsignedInt( &runs.sums[ k ] );
	}
	else
		xferCRC->xferSnapshot( ThePartitionManager );
	const Int64 crcT2 = Clock_Ticks();
	if (recordSnapshot)
		m_crcSnapshots.setSectionCRC( CRC_SECTION_PARTITION, xferCRC->getCRC() );
	TheCRCDiagParts[ 1 ] = xferCRC->getCRC();	// (tcdiag)
	if (isInGameLogicUpdate())
	{
		CRCGEN_LOG(("CRC after partition manager for frame %d is 0x%8.8X\n", m_frame, xferCRC->getCRC()));
	}

#ifdef DEBUG_CRC
	if ((g_crcModuleDataFromClient && !isInGameLogicUpdate()) ||
		(g_crcModuleDataFromLogic && isInGameLogicUpdate()))
	{
		marker = "MARKER:TheModuleFactory";
		xferCRC->xferAsciiString(&marker);
		xferCRC->xferSnapshot( TheModuleFactory );
		if (isInGameLogicUpdate())
		{
			CRCGEN_LOG(("CRC after module factory for frame %d is 0x%8.8X\n", m_frame, xferCRC->getCRC()));
		}
	}
#endif DEBUG_CRC

	marker = "MARKER:ThePlayerList";
	xferCRC->xferAsciiString(&marker);
	xferCRC->xferSnapshot( ThePlayerList );
	const Int64 crcT3 = Clock_Ticks();
	TheCRCDiagParts[ 2 ] = xferCRC->getCRC();	// (tcdiag)
	if (recordSnapshot)
	{
		m_crcSnapshots.setSectionCRC( CRC_SECTION_PLAYERS, xferCRC->getCRC() );
		for (Int i = 0; i < ThePlayerList->getPlayerCount(); ++i)
		{
			const Player *player = ThePlayerList->getNthPlayer( i );
			m_crcSnapshots.addPlayer( player->getMoney()->countMoney(), player->getSkillPoints(),
																player->getSciencePurchasePoints() );
		}
	}
	if (isInGameLogicUpdate())
	{
		CRCGEN_LOG(("CRC after PlayerList for frame %d is 0x%8.8X\n", m_frame, xferCRC->getCRC()));
	}

	marker = "MARKER:TheAI";
	xferCRC->xferAsciiString(&marker);
	xferCRC->xferSnapshot( TheAI );
	const Int64 crcT4 = Clock_Ticks();
	if (recordSnapshot)
		m_crcSnapshots.setSectionCRC( CRC_SECTION_AI, xferCRC->getCRC() );
	TheCRCDiagParts[ 3 ] = xferCRC->getCRC();	// (tcdiag)
	if (isInGameLogicUpdate())
	{
		CRCGEN_LOG(("CRC after AI for frame %d is 0x%8.8X\n", m_frame, xferCRC->getCRC()));
	}

	marker = "MARKER:TheScriptEngine";
	xferCRC->xferAsciiString(&marker);
	xferCRC->xferSnapshot( TheScriptEngine );
	{
		// (G86e) diagnostics: the checksum the game takes every 100 frames, a part at a time, when it is slow
		const Int64 crcT5 = Clock_Ticks();
		const double perMs = (double)Clock_Ticks_Per_Second() / 1000.0;
		if( perMs > 0.0 && (double)( crcT5 - crcT0 ) / perMs > 5.0 && isInGameLogicUpdate() )
			DEBUG_LOG(( "SLOW CRC frame %u: %.1f ms | objects %.1f (%d) | partition %.1f | players %.1f | ai %.1f | scripts %.1f\n",
				m_frame, (double)( crcT5 - crcT0 ) / perMs, (double)( crcT1 - crcT0 ) / perMs, (Int)getObjectCount(),
				(double)( crcT2 - crcT1 ) / perMs, (double)( crcT3 - crcT2 ) / perMs, (double)( crcT4 - crcT3 ) / perMs,
				(double)( crcT5 - crcT4 ) / perMs ));
	}
	if (recordSnapshot)
		m_crcSnapshots.setSectionCRC( CRC_SECTION_SCRIPTS, xferCRC->getCRC() );
	TheCRCDiagParts[ 4 ] = xferCRC->getCRC();	// (tcdiag)
	if (isInGameLogicUpdate())
	{
		CRCGEN_LOG(("CRC after ScriptEngine for frame %d is 0x%8.8X\n", m_frame, xferCRC->getCRC()));
	}

	if (xferCRC->getXferMode() == XFER_SAVE)
	{
		marker = "MARKER:GameSave";
		xferCRC->xferAsciiString(&marker);
		TheGameState->friend_xferSaveDataForCRC(xferCRC, SNAPSHOT_DEEPCRC_LOGICONLY);
	}

	xferCRC->close();

	UnsignedInt theCRC = xferCRC->getCRC();

	delete xferCRC;
	xferCRC = NULL;

	if (recordSnapshot)
		m_crcSnapshots.endSnapshot( theCRC, seed );

	if (isInGameLogicUpdate())
	{
		CRCGEN_LOG(("CRC for frame %d is 0x%8.8X\n", m_frame, theCRC));
	}
	return theCRC;
}

// ------------------------------------------------------------------------------------------------
/** A new GameLogic object has been constructed, therefore create
 * a corresponding drawable and bind them together. */
// ------------------------------------------------------------------------------------------------
void GameLogic::sendObjectCreated( Object *obj )
{
	/* The first drawable of a template loads that template's models, and with the assets on demand
		 that load lands on whichever logic frame the unit happens to appear on: the first Ranger out
		 of a barracks cost 18ms of a 33ms frame.  The preload in startNewGame is what keeps this
		 quiet; a line here is one that got past it, which is the only way anybody would notice. */
	Int64 firstDrawStart, firstDrawEnd, firstDrawFreq = 0;
	firstDrawStart = Clock_Ticks();
	Drawable *draw = TheThingFactory->newDrawable(obj->getTemplate());
	firstDrawEnd = Clock_Ticks();
	firstDrawFreq = Clock_Ticks_Per_Second();
	{
		const Real ASSET_LOAD_WORTH_LOGGING_MS = 3.0f;
		const Real drawMS = firstDrawFreq
			? (Real)((double)(firstDrawEnd - firstDrawStart) * 1000.0 / (double)firstDrawFreq) : 0.0f;
		if( drawMS > ASSET_LOAD_WORTH_LOGGING_MS )
			DEBUG_LOG(("SLOW DRAWABLE frame %d: %s took %.1f ms to build\n", m_frame,
								 obj->getTemplate()->getName().str(), drawMS));
	}

/// @todo COLIN ... shouldn't we have a check here for existing drawable!!!!!

	// bind drawable to object and object to drawable
	bindObjectAndDrawable(obj, draw);

}

// ------------------------------------------------------------------------------------------------
void GameLogic::bindObjectAndDrawable(Object* obj, Drawable* draw)
{
	draw->friend_bindToObject( obj );
	obj->friend_bindToDrawable( draw );
}

// ------------------------------------------------------------------------------------------------
/** Send notification of object destruction. */
// ------------------------------------------------------------------------------------------------
void GameLogic::sendObjectDestroyed( Object *obj )
{
	// Because this implementation is a bridge between the Logic and Interface,
	// we must take extra care to handle such cases as when the system it
	// shutting down.
	if(TheGameClient == NULL)
		return;

	// destroy the drawable
	Drawable *draw = obj->getDrawable();
	if(draw)
	{
		TheGameClient->destroyDrawable( draw );
	}

	// erase the binding of the drawable to this object
	obj->friend_bindToDrawable( NULL );

}

// ------------------------------------------------------------------------------------------------
/** Return if the game is paused or not */
// ------------------------------------------------------------------------------------------------
Bool GameLogic::isGamePaused( void )
{
	return LogicThread::isInsideWindow() ? m_pausedForDraw : m_gamePaused;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void GameLogic::setGamePaused( Bool paused, Bool pauseMusic )
{
	// We need to ignore an unpause called when we are unpaused or else:
	// Mouse is hidden for some reason (script or something)
	// GamePaused
	// Remember that we were hidden
	// Show mouse
	// GameUnpaused
	// Set mouse the way it was

	// Time passes, mouse is unhidden

	// GameUnpaused
	// Set mouse the way it "was" <--- Was counting on right answer being set in Pause.
	if( paused == m_gamePaused )
		return;

	m_gamePaused = paused; 

	AudioAffect audToAffect = (AudioAffect)(pauseMusic ? AudioAffect_All : (AudioAffect_All & ~AudioAffect_Music));
	
	if(paused)
	{
		// remember the state of the mouse/input so we can return to the same state once we "unpause"
		m_inputEnabledMemory = TheInGameUI->getInputEnabled();
		m_mouseVisibleMemory = TheMouse->getVisibility();
		
		// Make sure the mouse is visible and the cursor is an arrow
		TheMouse->setVisibility(TRUE);
		TheMouse->setCursor( Mouse::ARROW );
		
		// if Input is enabled, disable it
		if(m_inputEnabledMemory)
		{
			TheInGameUI->setInputEnabled(FALSE);
		}
		TheAudio->pauseAudio(audToAffect);

#if 0 // Kris added this code some time ago. I'm not sure why -- the pauseAudio should stop the 
      // ambients by itself. Everything seems to work fine without it and it's messing up my 
      // custom ambient code. Hopefully he can explain it to me, but until he gets back, I'm
      // disabling it. -Ian
    
		//Stop all ambient sounds!
		Drawable *drawable = TheGameClient->getDrawableList();
		while( drawable )
		{
			drawable->stopAmbientSound();
			drawable = drawable->getNextDrawable();
		}
#endif
	}
	else
	{
		// set the mouse/input states to what they were before we paused.
		TheMouse->setVisibility(m_mouseVisibleMemory);
		if(m_inputEnabledMemory)
			TheInGameUI->setInputEnabled(TRUE);
		TheAudio->resumeAudio(audToAffect);

#if 0
		//Start all ambient sounds!
		Drawable *drawable = TheGameClient->getDrawableList();
		while( drawable )
		{
			drawable->startAmbientSound();
			TheAudio->stopAllAmbientsBy( drawable );
			drawable = drawable->getNextDrawable();
		}
#endif
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void GameLogic::processProgress(Int playerId, Int percentage)
{
	if(m_loadScreen)
		m_loadScreen->processProgress(playerId, percentage);
	lastHeardFrom(playerId);
}

// ------------------------------------------------------------------------------------------------
/** Whenever we get a progress complete packet for a Net Game,
	* Set a flag that that player is ready */
// ------------------------------------------------------------------------------------------------
void GameLogic::processProgressComplete(Int playerId)
{
	if(playerId < 0 || playerId >= MAX_SLOTS)
	{
		DEBUG_ASSERTCRASH(FALSE,("GameLogic::processProgressComplete, Invalid playerid was passed in %d\n", playerId));
		return;
	}
	if(m_progressComplete[playerId] == TRUE)
	{
		DEBUG_LOG(("GameLogic::processProgressComplete, playerId %d is marked TRUE already yet we're trying to mark him as true again\n", playerId));
		return;
	}
	DEBUG_LOG(("Progress Complete for Player %d\n", playerId));
	m_progressComplete[playerId] = TRUE;
	lastHeardFrom(playerId);
}

// ------------------------------------------------------------------------------------------------
/// @TODO: Add check to account for timeouts
// ------------------------------------------------------------------------------------------------
Bool GameLogic::isProgressComplete( void )
{
	//If we're not in a network game, always return true
	if(!isInMultiplayerGame() || !TheNetwork || m_forceGameStartByTimeOut)
		return TRUE;

	// Only loop on the Number of players we got in here
	for(Int i =0; i < MAX_SLOTS; ++i)
	{
		if(!m_progressComplete[i])
			return FALSE;
	}
	return TRUE;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void GameLogic::lastHeardFrom( Int playerId )
{
	if( playerId < 0 || playerId >= MAX_SLOTS)
		return;
	m_progressCompleteTimeout[playerId] = Clock_Milliseconds();
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void GameLogic::testTimeOut( void )
{
	// if everyone is loaded, lets just load the game like normal.
	if(isProgressComplete())
		return;

	Int curTime = Clock_Milliseconds();
	// (G516) a big map's match starts a program of its own first, on every PC, and the slowest may need a minute more than the quickest
	const Int patience = LOGICFRAMES_PER_SECOND == 30 ? 4 * PROGRESS_COMPLETE_TIMEOUT : PROGRESS_COMPLETE_TIMEOUT;
	// Loop and test everyone in our game.
	for(Int i =0; i < MAX_SLOTS; ++i)
	{
		// If they've completed their progress, ignore them
		if(m_progressComplete[i])
			continue;
		if(	m_progressCompleteTimeout[i] + patience > curTime )
			return;
	}
	// if we made it this far, that means everyone has timed out.
	m_forceGameStartByTimeOut = TRUE;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void GameLogic::timeOutGameStart( void )
{
	DEBUG_LOG(("We got the Force TimeOut Start Message\n"));
	m_forceGameStartByTimeOut = TRUE;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void GameLogic::initTimeOutValues( void )
{
	if (!TheNetwork)
		return;
	// every slot: these are indexed by slot, and counting players left a human in a slot past the
	// head count at 0, timed out before his first progress message, so whoever loaded first could
	// start the match without him
	for(Int i = 0; i < MAX_SLOTS; ++i)
	{
		m_progressCompleteTimeout[i] = Clock_Milliseconds();
	}
}

// ------------------------------------------------------------------------------------------------
/** returns the total number of objects in the world */
// ------------------------------------------------------------------------------------------------
UnsignedInt GameLogic::getObjectCount( void )
{
	UnsignedInt totalObjects = 0;
	Object *obj;
	for( obj = getFirstObject(); obj; obj = obj->getNextObject() )
	{
		++totalObjects;
	}
	return totalObjects;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
GhostObjectManager *GameLogic::createGhostObjectManager(void)
{ 
	return NEW GhostObjectManager;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
TerrainLogic *GameLogic::createTerrainLogic( void )
{
	return NEW TerrainLogic;
}

// ------------------------------------------------------------------------------------------------
void GameLogic::setBuildableStatusOverride(const ThingTemplate* tt, BuildableStatus bs)
{
	if (tt)
	{
		m_thingTemplateBuildableOverrides[tt->getName()] = bs;
	}
}

// ------------------------------------------------------------------------------------------------
Bool GameLogic::findBuildableStatusOverride(const ThingTemplate* tt, BuildableStatus& bs) const
{
	if (tt)
	{
		BuildableMap::const_iterator it = m_thingTemplateBuildableOverrides.find(tt->getName());
		if (it != m_thingTemplateBuildableOverrides.end())
		{
			bs = it->second;
			return true;
		}
	}
	return false;
}

// ------------------------------------------------------------------------------------------------
void GameLogic::setControlBarOverride(const AsciiString& commandSetName, Int slot, ConstCommandButtonPtr commandButton)
{
	char buf[256];
	buf[0] = '0' + slot;
	strcpy(&buf[1], commandSetName.str());
	m_controlBarOverrides[buf] = commandButton;
}

// ------------------------------------------------------------------------------------------------
Bool GameLogic::findControlBarOverride(const AsciiString& commandSetName, Int slot, ConstCommandButtonPtr& commandButton) const
{
	/* (G115u) a match whose scripts set no override (every skirmish) asked the empty map with a made string for every
		 slot of every command set the AI players' factory searches read (BuildAssistant::findBuildButtonTemplate): 0.3%
		 of the logic thread.  An empty map finds nothing, as the lookup below would. */
	if (m_controlBarOverrides.empty())
		return false;

	char buf[256];
	buf[0] = '0' + slot;
	strcpy(&buf[1], commandSetName.str());

	ControlBarOverrideMap::const_iterator it = m_controlBarOverrides.find(buf);
	if (it != m_controlBarOverrides.end())
	{
		commandButton = it->second;	// could be null.
		return true;
	}

	// leave commandButton unmodified.
	return false;
}

#ifdef DUMP_PERF_STATS
// ------------------------------------------------------------------------------------------------
void GameLogic::getAIMetricsStatistics( UnsignedInt *numAI, UnsignedInt *numMoving, UnsignedInt *numAttacking, UnsignedInt *numWaitingForPath, UnsignedInt *overallFailedPathfinds )
{
	Object *obj;
	*numAI = 0;
	*numMoving = 0;
	*numAttacking = 0;
	*numWaitingForPath = 0;
	for( obj = getFirstObject(); obj; obj = obj->getNextObject() )
	{
		AIUpdateInterface *ai = obj->getAI();
		if( ai )
		{
			(*numAI)++;

			if( ai->isMoving() )
			{
				(*numMoving)++;
			}
			if( ai->isWaitingForPath() )
			{
				(*numWaitingForPath)++;
			}
			if( ai->isAttacking() )
			{
				(*numAttacking)++;
			}
		}
	}
	*overallFailedPathfinds = m_overallFailedPathfinds;
}
#endif

// ------------------------------------------------------------------------------------------------
/** Light CRC */
// ------------------------------------------------------------------------------------------------
void GameLogic::crc( Xfer *xfer )
{

}  // end crc

// ------------------------------------------------------------------------------------------------
/** Given a string name, find the object TOC entry (if any) associated with it */
// ------------------------------------------------------------------------------------------------
GameLogic::ObjectTOCEntry *GameLogic::findTOCEntryByName( AsciiString name )
{

	for( ObjectTOCListIterator it = m_objectTOC.begin(); it != m_objectTOC.end(); ++it )
		if( (*it).name == name )
			return &(*it);

	return NULL;

}  // end findTOCEntryByname

// ------------------------------------------------------------------------------------------------
/** Given a object TOC identifier, find the object TOC if any */
// ------------------------------------------------------------------------------------------------
GameLogic::ObjectTOCEntry *GameLogic::findTOCEntryById( UnsignedShort id )
{

	for( ObjectTOCListIterator it = m_objectTOC.begin(); it != m_objectTOC.end(); ++it )
		if( (*it).id == id )
			return &(*it);

	return NULL;

}  // end findTOCEntryById

// ------------------------------------------------------------------------------------------------
/** Add an object TOC entry */
// ------------------------------------------------------------------------------------------------
void GameLogic::addTOCEntry( AsciiString name, UnsignedShort id )
{

	ObjectTOCEntry tocEntry;
	tocEntry.name = name;
	tocEntry.id = id;
	m_objectTOC.push_back( tocEntry );

}  // end addTOCEntry

// ------------------------------------------------------------------------------------------------
/** Xfer object table of contents */
// ------------------------------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 5): a save's table of contents by template, built beside the table: each
	* template's entry is found by name once, and every object after it finds its entry by its template.  Found
	* by name for every object, walking the table each time, the table and the objects' entries were a few
	* milliseconds of every rewind point.  The same entries, in the same order, as by name.  This thread's own. */
/// (Multi-Core 7) an open table by the template's address, its room kept for the thread's life: the map it
/// replaces took an allocation for every template of every save, under the allocator's lock
class TemplateTOCTable
{
public:
	void clear( UnsignedInt expected )
	{
		UnsignedInt size = 256;
		while( size < expected * 2 )
			size *= 2;
		m_slots.assign( size, Slot() );
		m_mask = size - 1;
		m_used = 0;
	}
	/// the slot of this template: its id if it was put in, else an empty one to put it in
	UnsignedShort *find( const ThingTemplate *thing, Bool &present )
	{
		if( ( m_used + 1 ) * 2 > (UnsignedInt)m_slots.size() )
			grow();		// never more than half full, so a search always ends
		UnsignedInt at = hashOf( thing ) & m_mask;
		for( ;; )
		{
			Slot &slot = m_slots[ at ];
			if( slot.thing == thing )
			{
				present = TRUE;
				return &slot.id;
			}
			if( slot.thing == NULL )
			{
				present = FALSE;
				slot.thing = thing;		// taken: the caller writes the id
				++m_used;
				return &slot.id;
			}
			at = ( at + 1 ) & m_mask;
		}
	}
	Bool lookup( const ThingTemplate *thing, UnsignedShort &id ) const
	{
		if( m_slots.empty() )
			return FALSE;
		UnsignedInt at = hashOf( thing ) & m_mask;
		for( ;; )
		{
			const Slot &slot = m_slots[ at ];
			if( slot.thing == thing )
			{
				id = slot.id;
				return TRUE;
			}
			if( slot.thing == NULL )
				return FALSE;
			at = ( at + 1 ) & m_mask;
		}
	}
private:
	struct Slot
	{
		Slot( void ) : thing( NULL ), id( 0 ) {}
		const ThingTemplate *thing;
		UnsignedShort id;
	};
	void grow( void )
	{
		std::vector< Slot > old;
		old.swap( m_slots );
		const UnsignedInt size = old.empty() ? 256 : (UnsignedInt)old.size() * 2;
		m_slots.assign( size, Slot() );
		m_mask = size - 1;
		m_used = 0;
		for( size_t i = 0; i < old.size(); ++i )
		{
			if( old[ i ].thing == NULL )
				continue;
			Bool present = FALSE;
			*find( old[ i ].thing, present ) = old[ i ].id;
		}
	}
	static UnsignedInt hashOf( const ThingTemplate *thing )
	{
		UnsignedInt64 v = (UnsignedInt64)(uintptr_t)thing;
		v ^= v >> 29;
		v *= 0x9E3779B97F4A7C15ull;
		return (UnsignedInt)( v >> 32 );
	}
	std::vector< Slot > m_slots;
	UnsignedInt m_mask;
	UnsignedInt m_used;
public:
	TemplateTOCTable( void ) : m_mask( 0 ), m_used( 0 ) {}
};

static TemplateTOCTable &tocIDsByTemplate( void )
{
	static thread_local TemplateTOCTable *t_ids = NULL;
	if( t_ids == NULL )
		t_ids = new TemplateTOCTable();		// kept for the thread's life
	return *t_ids;
}

void GameLogic::xferObjectTOC( Xfer *xfer )
{

	// version
	const XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// clear our current table of contents
	m_objectTOC.clear();

	// xfer the table
	UnsignedInt tocCount = 0;
	if( xfer->getXferMode() == XFER_SAVE )
	{
		AsciiString templateName;
		TemplateTOCTable &byTemplate = tocIDsByTemplate();	// (Multi-Core 5)
		byTemplate.clear( getObjectCount() );
		static thread_local SavedNames *t_names = NULL;		// (G354)
		if( t_names == NULL )
			t_names = new SavedNames();		// kept for the thread's life
		t_names->clear();

		// generate a new TOC based on the objects that are in the map
		for( Object *obj = getFirstObject(); obj; obj = obj->getNextObject() )
		{

			// (Multi-Core 5) a template met before has its entry already
			const ThingTemplate *thing = obj->getTemplate();
			Bool present = FALSE;
			UnsignedShort *slot = byTemplate.find( thing, present );
			if( present )
				continue;

			// get the name we're working with
			templateName = thing->getName();

			// if is this object name already in the TOC, skip it
			ObjectTOCEntry *entry = t_names->mayBeKnown( templateName ) ? findTOCEntryByName( templateName ) : NULL;
			if( entry == NULL )
			{
				// add this entry to the TOC
				addTOCEntry( thing->getName(), ++tocCount );
				entry = &m_objectTOC.back();
			}
			*slot = entry->id;

		}  // end for obj

		// xfer entries in the TOC
		xfer->xferUnsignedInt( &tocCount );

		// xfer each TOC entry
		ObjectTOCListIterator it;
		ObjectTOCEntry *tocEntry;
		for( it = m_objectTOC.begin(); it != m_objectTOC.end(); ++it )
		{

			// get this toc entry
			tocEntry = &(*it);

			// xfer the name
			xfer->xferAsciiString( &tocEntry->name );

			// xfer the paired id
			xfer->xferUnsignedShort( &tocEntry->id );

		}  // end for

	}  // end if
	else
	{
		AsciiString templateName;
		UnsignedShort id;

		// how many entries are we going to read
		xfer->xferUnsignedInt( &tocCount );

		// read all the entries
		for( UnsignedInt i = 0; i < tocCount; ++i )
		{

			// read the name
			xfer->xferAsciiString( &templateName );

			// read the id
			xfer->xferUnsignedShort( &id );
			
			// add this to the TOC
			addTOCEntry( templateName, id );
					
		}  // end for i

	}  // end else

}  // end xferObjectTOC

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
void GameLogic::prepareLogicForObjectLoad( void )
{

	//
	// this is a band-aid :(
	// when loading from a map file, objects were created for the bridges, towers, walls etc.
	// since we're going to load that data from the save game file we will destroy any of
	// those bridge objects and tower objects so that we can create them from the save data
	//
	Object *obj, *next;
	for( obj = getFirstObject(); obj; obj = next )
	{

		// get next
		next = obj->getNextObject();

		// is this a bridge object?
		if( obj->isKindOf( KINDOF_BRIDGE ) )
		{
			Bridge *bridge = TheTerrainLogic->findBridgeAt( obj->getPosition() );

			// sanity
			DEBUG_ASSERTCRASH( bridge, ("GameLogic::prepareLogicForObjectLoad - Unable to find bridge\n" ));

			// get the old object that is in the bridge info
			const BridgeInfo *bridgeInfo = bridge->peekBridgeInfo();
			Object *oldObject = findObjectByID( bridgeInfo->bridgeObjectID );
			DEBUG_ASSERTCRASH( oldObject, ("GameLogic::prepareLogicForObjectLoad - Unable to find old bridge object\n") );
			DEBUG_ASSERTCRASH( oldObject == obj, ("GameLogic::prepareLogicForObjectLoad - obj != oldObject\n") );

			//
			// destroy the 4 towers that are attached to this old object (they will be loaded from
			// the save game file
			//
			Object *oldTower;
			for( Int i = 0; i < BRIDGE_MAX_TOWERS; ++i )
			{

				oldTower = findObjectByID( bridgeInfo->towerObjectID[ i ] );
				if (oldTower) {
					destroyObject( oldTower );
				}

			}  // end for, i

			// destroy the old bridge object
			destroyObject( oldObject );

		}  // end if, bridge
		else if( obj->isKindOf( KINDOF_WALK_ON_TOP_OF_WALL ) )
		{

			// destroy walk on top of wall things too
			destroyObject( obj );

		}  // end else if

	}  // end for, obj

	// process the destruction of these objects immediately before we proceed with the load process
	processDestroyList();

	// there should be no objects anywhere
	DEBUG_ASSERTCRASH( getFirstObject() == NULL,
										 ("GameLogic::prepareLogicForObjectLoad - There are still objects loaded in the engine, but it should be empty (Top is '%s')\n",
										 getFirstObject()->getTemplate()->getName().str()) );

}  // end prepareLogicForObjectLoad

// ------------------------------------------------------------------------------------------------
/** Load/Save game logic to xfer 
	*	Version Info:
	* 1: Initial version
	* 2: Added m_isScoringEnabled flag (BGC) 
	* 3: Added polygon triggers (CBD)
	* 4: Added block markers around object data, no version checking is done and therefore
	*		 this version breaks compatibility with previous versions. (CBD)
	* 5: Added xfering the BuildAssistant's sell list.
	* 9: Added m_rankPointsToAddAtGameStart, or else on a load game, your RestartGame button will forget your exp
  * 10: xfer m_superweaponRestriction
	* 11: objects are written back to front, so that loading - which prepends each one - rebuilds
	*     the list in the order it was saved in.  Version 10 and earlier are reversed on load.
	* 12: xfer m_peaceTimeEndFrame
	* 13: xfer m_unitCap
	* 14: xfer m_proRules
	* 15: xfer m_incomeSharing
	* 16: xfer m_techRespawnDelay and m_pendingTechBuildings
	* 17: xfer m_supplyPileLimit
	* 18: xfer the logic random stream and the pathfinder's request queue and flow maps
	*/
// ------------------------------------------------------------------------------------------------
/// 2026-11-23 (Multi-Core 4): GameLogic.h; (Multi-Core 32) one per thread
thread_local Bool TheParallelObjectSave = FALSE;
CheckpointBesideWork *TheCheckpointBesideWork = NULL;		// (Multi-Core 32) GameLogic.h
/// (Multi-Core 6) GameLogic.h; never set for a save
thread_local Bool TheGameLogicXferSkipsFlowState = FALSE;
thread_local Int64 *TheGameLogicXferPartTicks = NULL;		// (Multi-Core 6) GameLogic.h
/// 2026-12-02: a save older than GameLogic version 22 was loaded; loadPostProcess marks the beaten players
static Bool TheDefeatsFromGamePending = FALSE;

/** 2026-12-02 (GameLogic 23): every object's kept heights above the ground and the water (Thing.cpp,
	* mayKeepHeights), which isSignificantlyAboveTerrain and the rest answer from until the object moves.  Only
	* the logic keeps them, so they are the same in the match and in its replay, and a save holds them as they
	* stand: by object id, in the object list's order, the objects that keep either.  A load reads them here and
	* puts them back last of all (GameState::gameStatePostProcessLoad), after everything the load itself does to
	* the objects; an older save has none, and every height is worked out afresh against the save's ground. */
struct LoadedKeptHeights
{
	ObjectID id;
	UnsignedByte which;
	Real aboveTerrain;
	Real aboveTerrainOrWater;
};
static std::vector< LoadedKeptHeights > TheLoadedKeptHeights;

static void xferKeptHeights( Xfer *xfer )
{
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );
	if( xfer->getXferMode() == XFER_LOAD )
	{
		UnsignedInt count = 0;
		xfer->xferUnsignedInt( &count );
		TheLoadedKeptHeights.resize( count );
		for( UnsignedInt i = 0; i < count; ++i )
		{
			LoadedKeptHeights &one = TheLoadedKeptHeights[ i ];
			xfer->xferObjectID( &one.id );
			xfer->xferUnsignedByte( &one.which );
			one.aboveTerrain = one.aboveTerrainOrWater = 0.0f;
			if( one.which & 1 )
				xfer->xferReal( &one.aboveTerrain );
			if( one.which & 2 )
				xfer->xferReal( &one.aboveTerrainOrWater );
		}
		return;
	}
	UnsignedInt count = 0;
	Real above, aboveOrWater;
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		if( obj->getKeptHeights( above, aboveOrWater ) != 0 )
			++count;
	xfer->xferUnsignedInt( &count );
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		UnsignedByte which = obj->getKeptHeights( above, aboveOrWater );
		if( which == 0 )
			continue;
		ObjectID id = obj->getID();
		xfer->xferObjectID( &id );
		xfer->xferUnsignedByte( &which );
		if( which & 1 )
			xfer->xferReal( &above );
		if( which & 2 )
			xfer->xferReal( &aboveOrWater );
	}
}

/// GameState::gameStatePostProcessLoad, last: the kept heights as the save held them (above)
void GameLogic_restoreKeptHeightsAfterLoad( void )
{
	Int missing = 0;
	for( size_t i = 0; i < TheLoadedKeptHeights.size(); ++i )
	{
		const LoadedKeptHeights &one = TheLoadedKeptHeights[ i ];
		Object *obj = TheGameLogic->findObjectByID( one.id );
		if( obj == NULL )
		{
			++missing;
			continue;
		}
		obj->setKeptHeights( one.which, one.aboveTerrain, one.aboveTerrainOrWater );
	}
	if( missing )
		DEBUG_LOG(( "GameLogic_restoreKeptHeightsAfterLoad - %d of %d objects with kept heights are not in the game\n",
			missing, (Int)TheLoadedKeptHeights.size() ));
	TheLoadedKeptHeights.clear();
}

/// (Multi-Core 8) the game logic's tail as written beside its objects, kept so their room is used again
static std::vector< char > s_besideFlowBytes;
static std::vector< char > s_besideSleepyBytes;
Int64 TheGameLogicObjectCopyTicks = 0;		// (Multi-Core 10) GameLogic.h

/** (Multi-Core 4) the objects of a rewind point written side by side on the replay's helpers: each run of
	* them, in order, into memory of its own, and the runs put together here in that order.  An object's bytes
	* are the ones the loop in GameLogic::xfer writes for it, since a block holds only sizes counted from its own
	* start and reads the same wherever it lands.  The game stands still meanwhile, and the flags a save reads
	* are one per thread and copied to the helpers; GameState::saveCheckpoint checks it now and then against
	* the same save on one core.  (Multi-Core 8) The tasks in beside, if any, go first in the same batch.
	* (Multi-Core 32) And before them the first half of the truth a rewind point lends its save, if it does. */
static void xferObjectsSideBySide( Xfer *xfer, const std::vector< Object * > &objects, const std::vector< UnsignedShort > &tocIDs,
	const std::vector< std::function< void( void ) > > *beside = NULL )
{
	const Int count = (Int)objects.size();
	const Int besideCount = beside ? (Int)beside->size() : 0;
	CheckpointBesideWork *const lent = TheCheckpointBesideWork != NULL && !TheCheckpointBesideWork->firstRan ? TheCheckpointBesideWork : NULL;
	const Int lentCount = lent != NULL ? lent->firstTasks : 0;
	if( lent != NULL )
		lent->firstRan = TRUE;		// whatever happens below, this batch is the one it was lent to
	if( count == 0 && besideCount == 0 && lentCount == 0 )
		return;
	Int runs = replayWorkerCount() * 4;		// a few runs a thread, so one slow object holds no one up for long (8 gained nothing, mc10)
	if( runs > count )
		runs = count;
	static std::vector< std::vector< char > > s_runBytes;		// kept, so their room is used again
	if( (Int)s_runBytes.size() < runs )
		s_runBytes.resize( runs );
	// 2026-12-02: a save that notes where the client's own bytes lie has each run note its own (XferSave.h)
	XferSave *const noting = dynamic_cast< XferSave * >( xfer ) != NULL && dynamic_cast< XferSave * >( xfer )->clientBytesInto() != NULL
		? dynamic_cast< XferSave * >( xfer ) : NULL;
	static std::vector< std::vector< std::pair< UnsignedInt, UnsignedInt > > > s_runClientBytes;
	if( (Int)s_runClientBytes.size() < runs )
		s_runClientBytes.resize( runs );
	for( Int run = 0; run < runs; ++run )
		s_runClientBytes[ run ].clear();
	std::vector< Int > failed( runs, 0 );		// Int, not Bool: a vector of bool packs its slots into shared bytes
	const UnsignedInt options = xfer->getOptions();
	const AsciiString identifier = xfer->getIdentifier();
	extern thread_local Bool TheQuietObjectXfer;
	extern thread_local Bool TheStateMachineSaveAllStates;
	extern thread_local Bool TheCheckpointSaving;
	const Bool quiet = TheQuietObjectXfer, allStates = TheStateMachineSaveAllStates, saving = TheCheckpointSaving;
	runOnReplayWorkers( lentCount + besideCount + runs, [ & ]( Int task )
	{
		if( task < lentCount )
		{
			lent->first( task );		// (Multi-Core 32) the truth's, with its own flags
			return;
		}
		task -= lentCount;
		if( task < besideCount )
		{
			( *beside )[ task ]();
			return;
		}
		const Int run = task - besideCount;
		LatchRestore<Bool> keepQuiet( TheQuietObjectXfer, quiet );
		LatchRestore<Bool> keepAllStates( TheStateMachineSaveAllStates, allStates );
		LatchRestore<Bool> keepSaving( TheCheckpointSaving, saving );
		const Int first = (Int)( (Int64)count * run / runs );
		const Int last = (Int)( (Int64)count * ( run + 1 ) / runs );
		XferSave save;
		save.setOptions( options );
		save.openInMemory( identifier, &s_runBytes[ run ] );
		if( noting != NULL )
			save.noteClientBytesInto( &s_runClientBytes[ run ] );
		try
		{
			for( Int i = first; i < last; ++i )
			{
				UnsignedShort tocID = tocIDs[ i ];
				save.xferUnsignedShort( &tocID );
				save.beginBlock();
				save.xferSnapshot( objects[ i ] );
				save.endBlock();
			}
		}
		catch( ... )
		{
			failed[ run ] = 1;
		}
		save.takeData( s_runBytes[ run ] );
	} );
	for( Int run = 0; run < runs; ++run )
	{
		if( failed[ run ] )
		{
			DEBUG_LOG(( "GameLogic::xfer - an object of run %d of %d could not be written on a helper\n", run, runs ));
			throw SC_INVALID_DATA;
		}
	}
	// (Multi-Core 10/11) the runs put together one after the other, timed (side by side it took longer).
	// (Multi-Core 32) Side by side again now that the room is not zeroed (XferSave): each run's room set aside in
	// order where its bytes would have been written, then the bytes copied in on the helpers, before anything
	// more is written.
	const Int64 copyStart = Clock_Ticks();
	XferSave *const inMemory = dynamic_cast< XferSave * >( xfer );
	if( inMemory != NULL && inMemory->isInMemory() && runs > 1 )
	{
		static std::vector< size_t > s_runAt;		// kept, so their room is used again
		static std::vector< ReplayCopy > s_runCopies;
		s_runAt.assign( runs, 0 );
		for( Int run = 0; run < runs; ++run )
			if( !s_runBytes[ run ].empty() )
			{
				s_runAt[ run ] = inMemory->reserveInMemory( s_runBytes[ run ].size() );
				if( noting != NULL )
					noting->appendClientBytes( s_runClientBytes[ run ], s_runAt[ run ] );
			}
		s_runCopies.clear();
		for( Int run = 0; run < runs; ++run )
		{
			if( s_runBytes[ run ].empty() )
				continue;
			ReplayCopy copy;
			copy.to = inMemory->memoryAt( s_runAt[ run ] );
			copy.from = &s_runBytes[ run ][ 0 ];
			copy.bytes = s_runBytes[ run ].size();
			s_runCopies.push_back( copy );
		}
		copyOnReplayWorkers( s_runCopies );
	}
	else
	{
		for( Int run = 0; run < runs; ++run )
		{
			if( !s_runBytes[ run ].empty() )
			{
				if( noting != NULL )
					noting->appendClientBytes( s_runClientBytes[ run ], noting->usedInMemory() );
				xfer->xferUser( &s_runBytes[ run ][ 0 ], (Int)s_runBytes[ run ].size() );
			}
		}
	}
	TheGameLogicObjectCopyTicks += Clock_Ticks() - copyStart;
}

/// (G150) the save holds the looks for the coming tick, so they are made by now
void GameLogic::lookAheadForSave( void )
{
	if( !isInGameLogicUpdate() && hasWorkBetweenTicks() )
	{
		lookBeforeTick();
		lookForTargetsBeforeTick();
	}
}

void GameLogic::xfer( Xfer *xfer )
{
  LogicThread::finishBetweenTicks();		// (G129) before anything of the game is written down or put back
	if( xfer->getXferMode() == XFER_SAVE )
		lookAheadForSave();

	// (Multi-Core 6) the parts' time, when asked for (GameLogic.h)
	Int64 *const partTicks = TheGameLogicXferPartTicks;
	Int64 partStart = partTicks ? Clock_Ticks() : 0;
	#define GAMELOGIC_XFER_PART_DONE( k ) do { if( partTicks ) { const Int64 partNow = Clock_Ticks(); partTicks[ k ] += partNow - partStart; partStart = partNow; } } while( 0 )
	Bool tailBeside = FALSE;		// (Multi-Core 8) the queue and flow maps and the sleepy order written beside the objects

	// version
	const XferVersion currentVersion = 25;	// 25: (G574) a moving sea's notes  24: (G150) whether targets have been looked for ahead of the coming tick  19: 2026-11-20: the pathfinding zones' recalculation clock  20: the last frame anything crossed a trigger area's edge  21: (2026-12-02) the pathfinder's logical extent  22: (2026-12-02) who the victory conditions have already beaten  23: (2026-12-02) every object's kept heights
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// logic frame number
	xfer->xferUnsignedInt( &m_frame );

	//
	// note that we do not do the id counter here, we did it in the game state block because
	// it's important to do that part very early in the load process
	//
	// !!!DON'T DO THIS!!! ----> xfer->xferObjectID( &m_nextObjectID ); <---- !!!DON'T DO THIS!!! 

	//
	// xfer a table of contents that contain thing template and indentifier pairs.  this
	// table of contents is good for this save file only as unique numbers are only
	// generated and stored for the actual things that are on this map
	//
	xferObjectTOC( xfer );
	GAMELOGIC_XFER_PART_DONE( 0 );

	// when loading, we need to clean up bridges and get them ready for a load
	if( xfer->getXferMode() == XFER_LOAD )
		prepareLogicForObjectLoad();

	// object count
	UnsignedInt objectCount = getObjectCount();
	xfer->xferUnsignedInt( &objectCount );

	// object data (Multi-Core 5: the save finds each entry by template now; the load has its own tocEntry)
	Object *obj;
	if( xfer->getXferMode() == XFER_SAVE )
	{

		// Save the list backwards.  Loading creates each object in turn and every new object is
		// prepended to the list, so a list saved front to back comes back reversed - and the order
		// of that list is the order everything iterates objects in, which is the order the
		// simulation resolves things in.  Written back to front, the prepending puts it right.
		Object *lastObj = NULL;
		for( obj = getFirstObject(); obj; obj = obj->getNextObject() )
			lastObj = obj;

		// 2026-11-23 (Multi-Core 4): a rewind point's objects, the same bytes written side by side
		if( TheParallelObjectSave && xfer->getXferMode() == XFER_SAVE && replayWorkerCount() > 1 )
		{
			std::vector< Object * > objects;
			std::vector< UnsignedShort > tocIDs;
			const TemplateTOCTable &byTemplate = tocIDsByTemplate();	// (Multi-Core 5)
			for( obj = lastObj; obj; obj = obj->getPrevObject() )
			{
				UnsignedShort tocID = 0;
				if( !byTemplate.lookup( obj->getTemplate(), tocID ) )
				{
					DEBUG_CRASH(( "GameLogic::xfer - Object TOC entry not found for '%s'\n", obj->getTemplate()->getName().str() ));
					throw SC_INVALID_DATA;
				}
				objects.push_back( obj );
				tocIDs.push_back( tocID );
			}
			// 2026-11-23 (Multi-Core 8): the pathfinder's queue and flow maps and the sleepy heap's order,
			// which the tail below writes after the objects on this thread, are written now beside them, each into
			// memory of its own, and put in their place below.  Neither has a block, so their bytes are the same
			// wherever they land; the game stands still meanwhile, and the check against one core covers them too.
			std::vector< std::function< void( void ) > > beside;
			Int flowFailed = 0, sleepyFailed = 0;
			const UnsignedInt besideOptions = xfer->getOptions();
			const AsciiString besideIdentifier = xfer->getIdentifier();
			if( version >= 18 && !TheGameLogicXferSkipsFlowState )
			{
				beside.push_back( [ & ]()
				{
					XferSave save;
					save.setOptions( besideOptions );
					save.openInMemory( besideIdentifier, &s_besideFlowBytes );
					try
					{
						TheAI->pathfinder()->xferFlowState( &save );
					}
					catch( ... )
					{
						flowFailed = 1;
					}
					save.takeData( s_besideFlowBytes );
				} );
				beside.push_back( [ & ]()
				{
					XferSave save;
					save.setOptions( besideOptions );
					save.openInMemory( besideIdentifier, &s_besideSleepyBytes );
					try
					{
						UnsignedInt sleepyCount = (UnsignedInt)m_sleepyUpdates.size();
						save.xferUnsignedInt( &sleepyCount );
						xferSleepyOrderForSave( &save, sleepyCount );
					}
					catch( ... )
					{
						sleepyFailed = 1;
					}
					save.takeData( s_besideSleepyBytes );
				} );
			}
			xferObjectsSideBySide( xfer, objects, tocIDs, &beside );
			tailBeside = !beside.empty() && !flowFailed && !sleepyFailed;
			lastObj = NULL;		// written: the loop below has nothing left to do
		}

		for( obj = lastObj; obj; obj = obj->getPrevObject() )
		{

			// get the object TOC entry for this template (Multi-Core 5: by the template, as the table was built)
			UnsignedShort tocID = 0;
			if( !tocIDsByTemplate().lookup( obj->getTemplate(), tocID ) )
			{

				DEBUG_CRASH(( "GameLogic::xfer - Object TOC entry not found for '%s'\n", obj->getTemplate()->getName().str() ));
				throw SC_INVALID_DATA;

			}  // end if

			// transfer TOC id entry
			xfer->xferUnsignedShort( &tocID );

			// begin a block of data
			xfer->beginBlock();

			// write object data
			xfer->xferSnapshot( obj );

			// end a block of data
			xfer->endBlock();

		}  // end for

	}  // end if, save
	else
	{
		Team *defaultTeam = ThePlayerList->getNeutralPlayer()->getDefaultTeam();
		const ThingTemplate *thingTemplate;

		// read all objects
		Int objectDataSize;
		UnsignedShort tocID;
		ObjectTOCEntry *tocEntry;
		LatchRestore<Bool> loadingObjects( m_loadingObjects, TRUE );		// 2026-12-02: isLoadingObjectsFromSave
		for( UnsignedInt i = 0; i < objectCount; ++i )
		{

			// read toc entry identifier
			xfer->xferUnsignedShort( &tocID );

			// find Object TOC entry with this identifier
			tocEntry = findTOCEntryById( tocID );
			if( tocEntry == NULL )
			{

				DEBUG_CRASH(( "GameLogic::xfer - No TOC entry match for id '%d'\n", tocID ));
				throw SC_INVALID_DATA;

			}  // end if

			// a block of data has begun
			objectDataSize = xfer->beginBlock();

			// find matching thing template
			thingTemplate = TheThingFactory->findTemplate( tocEntry->name );
			if( thingTemplate == NULL )
			{

				DEBUG_CRASH(( "GameLogic::xfer - Unrecognized thing template name '%s', skipping.  ENGINEERS - Are you *sure* it's OK to be ignoring this object from the save file???  Think hard about it!\n",
											tocEntry->name.str() ));
				xfer->skip( objectDataSize );
				continue;
							
			}  // end if

			// create new object
			obj = TheThingFactory->newObject( thingTemplate, defaultTeam );

			// xfer the rest of the object data
			xfer->xferSnapshot( obj );

			// end of block of data (not necessary in a load, but looks symettrically nice)
			xfer->endBlock();

			// special case for wall pieces, need to add them to the pathfinder
			if( obj->isKindOf( KINDOF_WALK_ON_TOP_OF_WALL ) )
				TheAI->pathfinder()->addWallPiece( obj );

		}  // end for, i

		// A save written before version 11 stored the list front to back, and the prepending above
		// therefore built it backwards.  Turn it round, so an old save loads in the order it was
		// played in rather than in the mirror of it.
		if( version <= 10 )
		{
			Object *prev = NULL;
			Object *current = m_objList;
			while( current != NULL )
			{
				Object *next = current->getNextObject();
				current->friend_setNextObject( prev );
				current->friend_setPrevObject( next );
				prev = current;
				current = next;
			}
			m_objList = prev;
			// (G115t) the list's order is turned round: the numbers again, the head the largest
			UnsignedInt count = 0;
			for( Object *o = m_objList; o != NULL; o = o->getNextObject() )
				++count;
			UnsignedInt seq = m_objListSeq + count;
			for( Object *o = m_objList; o != NULL; o = o->getNextObject() )
				o->friend_setListSeq( seq-- );
			m_objListSeq += count;
			makeObjectRow();		// (G155)
		}

	}  // end else

	GAMELOGIC_XFER_PART_DONE( 1 );

	// campaign info
	xfer->xferSnapshot( TheCampaignManager );

	// cave system info
	xfer->xferSnapshot( TheCaveSystem );

	// is scoring enabled
	if( version >= 2 ) 
		xfer->xferBool(&m_isScoringEnabled);

	// polygon triggers
	if( version >= 3 )
	{
		PolygonTrigger *poly;

		// count the number of polygon triggers we have
		UnsignedInt triggerCount = 0;
		for( poly = PolygonTrigger::getFirstPolygonTrigger(); poly; poly = poly->getNext() )
			triggerCount++;

		// sanity count
		UnsignedInt sanityTriggerCount = triggerCount;

		// xfer count
		xfer->xferUnsignedInt( &triggerCount );

		//
		// since the save game loaded should have exactly the same number of polygon triggers
		// in it that we did from loading the map this is just a sanity check here
		//
		if( sanityTriggerCount != triggerCount )
		{

			DEBUG_CRASH(( "GameLogic::xfer - Polygon trigger count mismatch.  Save file has a count of '%d', but map had '%d' triggers\n",
										sanityTriggerCount, triggerCount ));
			throw SC_INVALID_DATA;

		}  // end if

		// xfer each of the polygon triggers
		if( xfer->getXferMode() == XFER_SAVE )
		{
			Int triggerID;

			for( poly = PolygonTrigger::getFirstPolygonTrigger(); poly; poly = poly->getNext() )
			{

				// write polygon ID
				triggerID = poly->getID();	
				xfer->xferInt( &triggerID );

				// xfer polygon data
				xfer->xferSnapshot( poly );

			}  // end for, poly

		}  // end if, save
		else
		{
			Int triggerID;

			// loop through all triggers
			for( UnsignedInt i = 0; i < triggerCount; ++i )
			{

				// read ID
				xfer->xferInt( &triggerID );

				// find this polygon trigger
				poly = PolygonTrigger::getPolygonTriggerByID( triggerID );

				// sanity
				if( poly == NULL )
				{

					DEBUG_CRASH(( "GameLogic::xfer - Unable to find polygon trigger with id '%d'\n",
												triggerID ));
					throw SC_INVALID_DATA;

				}  // end if

				// xfer polygon data
				xfer->xferSnapshot( poly );

			}  // end for, i

			//
			// force a recalculation of the pathfinding cause some of these polygon triggers
			// are water which can move during run-time, and therefore affecting the area
			// that objects can move on. Also, map objects need recalculation. jba.
			//
			TheAI->pathfinder()->newMap();

		}  // end else, load

	}	 // end if, version >= 3

	// note that version=4 is the same as version=3
	if (version >= 5)
	{
		xfer->xferInt(&m_rankLevelLimit);
	}

	if (version>=6) {
		// We need the list of buildings in process of being sold.
		TheBuildAssistant->xferTheSellList(xfer);
	}

	if (version >= 7) 
	{
		if( xfer->getXferMode() == XFER_SAVE )
		{
			// 2026-12-02: in the order of the names; the hash map's own order depends on its history,
			// and its table outlives the clear at every match (as PlayerRelationMap::xfer)
			std::vector< std::string > names;
			for (BuildableMap::const_iterator it = m_thingTemplateBuildableOverrides.begin(); it != m_thingTemplateBuildableOverrides.end(); ++it )
				names.push_back( std::string( it->first.str() ) );
			std::sort( names.begin(), names.end() );
			for( size_t i = 0; i < names.size(); ++i )
			{
				AsciiString name( names[ i ].c_str() );
				BuildableStatus bs = m_thingTemplateBuildableOverrides.find( name )->second;
				xfer->xferAsciiString(&name);
				xfer->xferUser(&bs, sizeof(bs));
			}
			AsciiString empty;
			xfer->xferAsciiString(&empty);
		}
		else if (xfer->getXferMode() == XFER_LOAD)
		{
			if (m_thingTemplateBuildableOverrides.empty() == false)
			{
				DEBUG_CRASH(( "GameLogic::xfer - m_thingTemplateBuildableOverrides should be empty, but is not\n"));
				throw SC_INVALID_DATA;
			}
			
			for (;;) 
			{
				AsciiString name;
				xfer->xferAsciiString(&name);
				if (name.isEmpty())
					break;
				BuildableStatus bs;
				xfer->xferUser(&bs, sizeof(bs));
				m_thingTemplateBuildableOverrides[name] = bs;
			}
		}
	}

	if (version >= 8)
	{
		xfer->xferBool(&m_showBehindBuildingMarkers);
		xfer->xferBool(&m_drawIconUI);
		xfer->xferBool(&m_showDynamicLOD);
		xfer->xferInt(&m_scriptHulkMaxLifetimeOverride);

		if( xfer->getXferMode() == XFER_SAVE )
		{
			// 2026-12-02: in the order of the names, as the buildable overrides above
			std::vector< std::string > names;
			for (ControlBarOverrideMap::const_iterator it = m_controlBarOverrides.begin(); it != m_controlBarOverrides.end(); ++it )
				names.push_back( std::string( it->first.str() ) );
			std::sort( names.begin(), names.end() );
			for( size_t i = 0; i < names.size(); ++i )
			{
				AsciiString name( names[ i ].c_str() );
				ConstCommandButtonPtr button = m_controlBarOverrides.find( name )->second;
				AsciiString value = button ? button->getName() : AsciiString::TheEmptyString;
				xfer->xferAsciiString(&name);
				xfer->xferAsciiString(&value);
			}
			AsciiString empty;
			xfer->xferAsciiString(&empty);
		}
		else if (xfer->getXferMode() == XFER_LOAD)
		{
			if (m_controlBarOverrides.empty() == false)
			{
				DEBUG_CRASH(( "GameLogic::xfer - m_controlBarOverrides should be empty, but is not\n"));
				throw SC_INVALID_DATA;
			}
			
			for (;;) 
			{
				AsciiString name;
				xfer->xferAsciiString(&name);
				if (name.isEmpty())
					break;
				AsciiString value;
				xfer->xferAsciiString(&value);
				ConstCommandButtonPtr button = NULL;
				if (value.isNotEmpty())
				{
					button = TheCommandStore->findCommandButton(value);
					DEBUG_ASSERTCRASH(button != NULL, ("Could not find button %s\n",value.str()));
				}
				m_controlBarOverrides[name] = button;
			}
		}
	}

	if (version >= 9)
	{
		xfer->xferInt(&m_rankPointsToAddAtGameStart);
	}

  if ( version >= 10 )
  {
    xfer->xferUnsignedShort( &m_superweaponRestriction );
  }
  else if ( xfer->getXferMode() == XFER_LOAD )
  {
    m_superweaponRestriction = 0;
  }

  if ( version >= 12 )
  {
    xfer->xferUnsignedInt( &m_peaceTimeEndFrame );
  }
  else if ( xfer->getXferMode() == XFER_LOAD )
  {
    m_peaceTimeEndFrame = 0;
  }

  if ( version >= 13 )
  {
    xfer->xferUnsignedInt( &m_unitCap );
  }
  else if ( xfer->getXferMode() == XFER_LOAD )
  {
    m_unitCap = 0;
  }

  if ( version >= 14 )
  {
    xfer->xferBool( &m_proRules );
  }
  else if ( xfer->getXferMode() == XFER_LOAD )
  {
    m_proRules = FALSE;
  }

  if ( version >= 15 )
  {
    xfer->xferInt( &m_incomeSharing );
  }
  else if ( xfer->getXferMode() == XFER_LOAD )
  {
    m_incomeSharing = INCOME_SHARING_OFF;
  }

  if ( version >= 16 )
  {
    xfer->xferUnsignedInt( &m_techRespawnDelay );

    UnsignedInt pendingCount = (UnsignedInt)m_pendingTechBuildings.size();
    xfer->xferUnsignedInt( &pendingCount );
    if ( xfer->getXferMode() == XFER_LOAD )
      m_pendingTechBuildings.resize( pendingCount );

    for ( UnsignedInt i = 0; i < pendingCount; ++i )
    {
      PendingTechBuilding &pending = m_pendingTechBuildings[ i ];
      AsciiString templateName = xfer->getXferMode() == XFER_LOAD ? AsciiString::TheEmptyString : pending.m_template->getName();
      xfer->xferAsciiString( &templateName );
      if ( xfer->getXferMode() == XFER_LOAD )
      {
        pending.m_template = TheThingFactory->findTemplate( templateName );
        if ( pending.m_template == NULL )
          throw SC_INVALID_DATA;
      }
      xfer->xferCoord3D( &pending.m_position );
      xfer->xferReal( &pending.m_angle );
      xfer->xferObjectID( &pending.m_ruinID );
      xfer->xferUnsignedInt( &pending.m_dueFrame );
    }
  }
  else if ( xfer->getXferMode() == XFER_LOAD )
  {
    m_techRespawnDelay = 0;
    m_pendingTechBuildings.clear();
  }

  if ( version >= 17 )
  {
    xfer->xferInt( &m_supplyPileLimit );
  }
  else if ( xfer->getXferMode() == XFER_LOAD )
  {
    m_supplyPileLimit = 0;
  }

  // Without the stream two loads of one save go on differently: the engine reset before the load
  // seeded it from the clock.  A save older than 18 keeps that.
  GAMELOGIC_XFER_PART_DONE( 2 );
  if ( version >= 18 )
  {
    GameLogicRandomState state = GetGameLogicRandomState();
    for ( Int i = 0; i < 6; ++i )
      xfer->xferUnsignedInt( &state.seed[ i ] );
    xfer->xferUnsignedInt( &state.baseSeed );
    if ( xfer->getXferMode() == XFER_LOAD )
    {
      m_loadedRandomState = state;
      m_loadedRandomPending = TRUE;
    }

    if ( !TheGameLogicXferSkipsFlowState || xfer->getXferMode() == XFER_LOAD )		// (Multi-Core 6) GameLogic.h
    {
      if ( tailBeside )		// (Multi-Core 8) written beside the objects
      {
        if ( !s_besideFlowBytes.empty() )
          xfer->xferUser( &s_besideFlowBytes[ 0 ], (Int)s_besideFlowBytes.size() );
      }
      else
        TheAI->pathfinder()->xferFlowState( xfer );
    }

    // The sleepy update heap as it stands.  Modules due on the same frame and phase run in the order
    // the heap gives them up, which depends on how it was built; a heap rebuilt from the object list
    // on load runs them in another order than the game that was saved.
    GAMELOGIC_XFER_PART_DONE( 3 );
    UnsignedInt sleepyCount = (UnsignedInt)m_sleepyUpdates.size();
    if ( tailBeside )		// (Multi-Core 8) its count and entries, written beside the objects
    {
      if ( !s_besideSleepyBytes.empty() )
        xfer->xferUser( &s_besideSleepyBytes[ 0 ], (Int)s_besideSleepyBytes.size() );
    }
    else
    {
    xfer->xferUnsignedInt( &sleepyCount );
    if ( xfer->getXferMode() == XFER_SAVE )
      xferSleepyOrderForSave( xfer, sleepyCount );
    else
    {
      m_loadedSleepyOrder.resize( sleepyCount );
      for ( UnsignedInt i = 0; i < sleepyCount; ++i )
      {
        xfer->xferObjectID( &m_loadedSleepyOrder[ i ].first );
        xfer->xferInt( &m_loadedSleepyOrder[ i ].second );
      }
      m_loadedSleepyPending = TRUE;
    }
    }		// (Multi-Core 8) not beside the objects
  }

  // 2026-11-20: the zones are worked out again with every object back on the map, and their
  // clock is put back, so a replay that jumps to a saved moment finds its paths as the match did
  GAMELOGIC_XFER_PART_DONE( 4 );
  if ( version >= 19 )
  {
    UnsignedInt zoneClock = TheAI->pathfinder()->getZoneClock();
    xfer->xferUnsignedInt( &zoneClock );
    if ( xfer->getXferMode() == XFER_LOAD )
      TheAI->pathfinder()->restoreZonesAfterLoad( zoneClock );
  }

  // 2026-11-20: a unit guarding an area only looks for enemies for a while after something
  // crossed a trigger area's edge (AIGuardMachine).  After a load the frame was 0, so it stopped looking.
  if ( version >= 20 )
    xfer->xferUnsignedInt( &m_frameObjectsChangedTriggerAreas );

  // 2026-12-02: the part of the map a human player's units may be sent to.  The pathfind queue sets it
  // each frame, but not on a frame the zones are worked out again, and a load left it at nothing: a jump that
  // landed on such a frame sent a player's unit somewhere else than the match did.  An older save gets it from
  // the terrain, as the queue would have.
  if ( version >= 21 )
  {
    IRegion2D extent = TheAI->pathfinder()->getLogicalExtent();
    xfer->xferInt( &extent.lo.x );
    xfer->xferInt( &extent.lo.y );
    xfer->xferInt( &extent.hi.x );
    xfer->xferInt( &extent.hi.y );
    if ( xfer->getXferMode() == XFER_LOAD )
      TheAI->pathfinder()->setLogicalExtent( extent );
  }
  else if ( xfer->getXferMode() == XFER_LOAD )
    TheAI->pathfinder()->setLogicalExtentFromTerrain();

  // 2026-12-02 (22): who the victory conditions have already beaten (VictoryConditions.h); an older save gets it
  // from the game as it stands once everything is in (loadPostProcess)
  TheDefeatsFromGamePending = FALSE;
  if ( version >= 22 )
  {
    if ( TheVictoryConditions )
      TheVictoryConditions->xferDefeats( xfer );
    else
    {
      UnsignedByte none = 0;
      UnsignedInt noFrame = 0;
      xfer->xferUnsignedByte( &none );
      xfer->xferUnsignedInt( &noFrame );
      xfer->xferUnsignedByte( &none );
      for ( UnsignedByte k = 0, count = none; k < count; ++k )
        xfer->xferUnsignedByte( &none );
    }
  }
  else if ( xfer->getXferMode() == XFER_LOAD )
    TheDefeatsFromGamePending = TRUE;

  // 2026-12-02 (23): every object's kept heights (above); an older save has none to put back
  if ( version >= 23 )
    xferKeptHeights( xfer );
  else if ( xfer->getXferMode() == XFER_LOAD )
    TheLoadedKeptHeights.clear();

  // (G150) targets have been looked for ahead of the coming tick: what was found is with the units
  Bool lookedForTargets = m_targetsFrame == m_frame;
  if ( version >= 24 )
    xfer->xferBool( &lookedForTargets );
  else if ( xfer->getXferMode() == XFER_LOAD )
    lookedForTargets = FALSE;
  if ( xfer->getXferMode() == XFER_LOAD )
    m_targetsFrame = lookedForTargets ? m_frame : 0xffffffffu;

  // (G574) a moving sea's own notes: which buildings have no footprint in its water, which cells it looks at next
  if ( version >= 25 )
    TheAI->pathfinder()->xferSeaState( xfer );
  GAMELOGIC_XFER_PART_DONE( 5 );
  #undef GAMELOGIC_XFER_PART_DONE
}  // end xfer

/** 2026-11-23 (Multi-Core 8): the sleepy heap's order as a save writes it after its count, taken out of
	* GameLogic::xfer unchanged so a rewind point can write it beside the objects on a helper. */
void GameLogic::xferSleepyOrderForSave( Xfer *xfer, UnsignedInt sleepyCount )
{
  if ( sleepyCount == 0 )
    return;		// (G128) on the update schedule: nothing to write, the order is the modules' own
  if ( xfer->getXferMode() == XFER_SAVE )
    {
      // 2026-11-23 (Multi-Core 5): each update module's owner and place among its behaviours, from a
      // list sorted by module and kept for the next save, where a map of them was built afresh each time, a
      // node from the allocator for every update module of every object, under its lock: most of a rewind
      // point's time beside the objects.  The same answers: a module met twice keeps its last owner, as the
      // map's assignment did, and one in the heap but on no object in the list writes ( 0, 0 ) as before.
      struct ModuleOwner
      {
        UpdateModulePtr module;
        ObjectID owner;
        Int index;
        UnsignedInt order;
        Bool operator<( const ModuleOwner &other ) const
        {
          if ( module != other.module )
            return std::less< UpdateModulePtr >()( module, other.module );
          return order < other.order;
        }
      };
      // 2026-11-23 (Multi-Core 7): first the quick way.  Each update module keeps its place in the heap,
      // so one walk of the owners writes every entry where it lies, the later owner over the earlier as the
      // map had it.  Only if an entry is left without an owner that way (a place out of step, a module there
      // twice, a module on no object in the list) is it done the long way below, so the answers are the same.
      static thread_local std::vector< std::pair< ObjectID, Int > > *t_entries = NULL;
      static thread_local std::vector< UnsignedByte > *t_found = NULL;
      if ( t_entries == NULL )
      {
        t_entries = new std::vector< std::pair< ObjectID, Int > >();		// kept for the thread's life
        t_found = new std::vector< UnsignedByte >();
      }
      std::vector< std::pair< ObjectID, Int > > &entries = *t_entries;
      std::vector< UnsignedByte > &found = *t_found;
      entries.assign( sleepyCount, std::make_pair( (ObjectID)0, 0 ) );
      found.assign( sleepyCount, 0 );
      UnsignedInt foundCount = 0;
      for ( Object *owner = getFirstObject(); owner; owner = owner->getNextObject() )
      {
        Int moduleIndex = 0;
        for ( BehaviorModule **b = owner->getBehaviorModules(); *b; ++b, ++moduleIndex )
        {
          if ( (*b)->getUpdate() == NULL )
            continue;
          UpdateModulePtr module = (UpdateModulePtr)( (*b)->getUpdate() );
          const Int at = sleepyIndexOf( module );
          if ( at < 0 || (UnsignedInt)at >= sleepyCount || m_sleepyUpdates[ at ].module != module )
            continue;
          entries[ at ] = std::make_pair( owner->getID(), moduleIndex );
          if ( !found[ at ] )
          {
            found[ at ] = 1;
            ++foundCount;
          }
        }
      }
      if ( foundCount == sleepyCount )
      {
        for ( UnsignedInt i = 0; i < sleepyCount; ++i )
        {
          std::pair< ObjectID, Int > entry = entries[ i ];
          xfer->xferObjectID( &entry.first );
          xfer->xferInt( &entry.second );
        }
      }
      else
      {
      static thread_local std::vector< ModuleOwner > *t_owners = NULL;
      if ( t_owners == NULL )
        t_owners = new std::vector< ModuleOwner >();		// kept for the thread's life, its room used again
      std::vector< ModuleOwner > &owners = *t_owners;
      owners.clear();
      for ( Object *owner = getFirstObject(); owner; owner = owner->getNextObject() )
      {
        Int moduleIndex = 0;
        for ( BehaviorModule **b = owner->getBehaviorModules(); *b; ++b, ++moduleIndex )
        {
          if ( (*b)->getUpdate() )
          {
            ModuleOwner one;
            one.module = (UpdateModulePtr)( (*b)->getUpdate() );
            one.owner = owner->getID();
            one.index = moduleIndex;
            one.order = (UnsignedInt)owners.size();
            owners.push_back( one );
          }
        }
      }
      std::sort( owners.begin(), owners.end() );
      for ( UnsignedInt i = 0; i < sleepyCount; ++i )
      {
        std::pair< ObjectID, Int > entry( (ObjectID)0, 0 );
        ModuleOwner probe;
        probe.module = m_sleepyUpdates[ i ].module;
        probe.owner = (ObjectID)0;
        probe.index = 0;
        probe.order = 0xFFFFFFFF;		// after every entry of this module, so the one before it is its last
        std::vector< ModuleOwner >::const_iterator at = std::upper_bound( owners.begin(), owners.end(), probe );
        if ( at != owners.begin() && ( at - 1 )->module == probe.module )
        {
          entry.first = ( at - 1 )->owner;
          entry.second = ( at - 1 )->index;
        }
        xfer->xferObjectID( &entry.first );
        xfer->xferInt( &entry.second );
      }
      }		// (Multi-Core 7) the long way
    }
}  // end xferSleepyOrderForSave

// ------------------------------------------------------------------------------------------------
void GameLogic::restoreLoadedRandomState( void )
{
  if ( !m_loadedRandomPending )
    return;
  SetGameLogicRandomState( m_loadedRandomState );
  m_loadedRandomPending = FALSE;
}

// ------------------------------------------------------------------------------------------------
/** Load post process entry point */
// ------------------------------------------------------------------------------------------------
void GameLogic::loadPostProcess( void )
{
	Player::dropAllRosters();		// (G135) every object has been put back

	// 2026-12-02: a save older than version 22 - who is beaten already, from the game as it stands
	if( TheDefeatsFromGamePending )
	{
		TheDefeatsFromGamePending = FALSE;
		if( TheVictoryConditions )
			TheVictoryConditions->restoreDefeatsFromGame();
	}

	//
	// the act of loading objects can (theoretically) as a side effect create other objects, 
	// our m_nextObjID that we maintain to give objects unique ID is also continually
	// climbing higher and higher due to us allocating objects during load (even though
	// those objects have their ids overwritten with data from the file.  To prevent the
	// m_nextObjID from getting un-necessarily high we will set it to the next available
	// id from the objects that are now in the world and actually in use, or to the counter
	// the save held if that is higher: an ID picks the frames an object takes its turns on,
	// so a loaded game has to hand a new object the ID the game it was saved from would
	//
	m_nextObjID = m_nextObjIDFromSave;
	Object *obj;
	for( obj = getFirstObject(); obj; obj = obj->getNextObject() )
		if( obj->getID() >= m_nextObjID )
			m_nextObjID = (ObjectID)((UnsignedInt)obj->getID() + 1);

	// blow away the sleepy update and normal update module lists
	clearSleepyUpdates();
#ifdef ALLOW_NONSLEEPY_UPDATES
	m_normalUpdates.clear();
#else
	UnsignedInt now = TheGameLogic->getFrame();
	if (now == 0)
		now = 1;
#endif

	// a save from version 18 on gives the heap entry by entry, which is a heap already
	const Bool sleepyFromSave = m_loadedSleepyPending;
	if( sleepyFromSave )
	{
		for( std::vector< std::pair< ObjectID, Int > >::const_iterator it = m_loadedSleepyOrder.begin(); it != m_loadedSleepyOrder.end(); ++it )
		{
			Object *owner = findObjectByID( it->first );
			if( owner == NULL )
				throw SC_INVALID_DATA;
			UpdateModulePtr u = (UpdateModulePtr)( owner->getBehaviorModules()[ it->second ]->getUpdate() );
			if( m_scheduleOn )
				continue;		// (G128) a heap's order, of a match the test switch 47:F has on newer rules now: the schedule has its own
			SleepyEntry e = { u->friend_getPriority(), -1, u };
			takeSleepySlot( e );
			m_sleepyUpdates.push_back( e );
			m_sleepyIndexOfSlot[ e.slot ] = (Int)m_sleepyUpdates.size() - 1;
		}
		m_loadedSleepyOrder.clear();
		m_loadedSleepyPending = FALSE;
	}

	// go through all objects, examine each update module and put it on the appropriate update list
	for( obj = getFirstObject(); obj; obj = obj->getNextObject() )
	{

		// get the update list of modules for this object
		for( BehaviorModule** b = obj->getBehaviorModules(); *b; ++b )
		{
#ifdef DIRECT_UPDATEMODULE_ACCESS
			// evil, but necessary at this point. (srj)
			UpdateModulePtr u = (UpdateModulePtr)((*b)->getUpdate());
#else
			UpdateModulePtr u = (*b)->getUpdate();
#endif
			if (!u)
				continue;

			// already on the heap the save gave
			if (sleepyFromSave && sleepyIndexOf(u) != -1)
				continue;

			DEBUG_ASSERTCRASH(sleepyIndexOf(u) == -1, ("Hmm, expected index to be -1 here"));

			// check each update module
			UnsignedInt when = u->friend_getNextCallFrame();
#ifdef ALLOW_NONSLEEPY_UPDATES
			if( when == 0 )
			{
				// zero if the magic value for "never sleeps"
				m_normalUpdates.push_back(u);
			}
			else
#else
			// note that 'when' will only be zero for legacy save files.
			if (when == 0)
				u->friend_setNextCallFrame(now);
#endif
			{
				if (sleepyFromSave || m_scheduleOn)		// (G128) or onto the schedule
				{
					pushSleepyUpdate(u, (Int)( b - obj->getBehaviorModules() ));
					continue;
				}
				SleepyEntry e = { u->friend_getPriority(), -1, u };
				takeSleepySlot(e);
				m_sleepyUpdates.push_back(e);
				m_sleepyIndexOfSlot[e.slot] = (Int)m_sleepyUpdates.size() - 1;
			}

		}  // end for, u

	}  // end for, obj

	// re-sort the priority queue all at once now that all modules are on it
	if (!sleepyFromSave && !m_scheduleOn)
		remakeSleepyUpdate();

}  // end loadPostProcess


