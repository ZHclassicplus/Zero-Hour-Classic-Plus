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

// FILE: GameLogic.h //////////////////////////////////////////////////////////////////////////////
// GameLogic singleton class - defines interface to GameLogic methods and objects
// Author: Michael S. Booth, October 2000
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef _GAME_LOGIC_H_
#define _GAME_LOGIC_H_

#include "Common/GameCommon.h"	// ensure we get DUMP_PERF_STATS, or not
#include "Common/GameType.h"
#include "Common/LogicThread.h"
#include "Common/Snapshot.h"
#include "Common/STLTypedefs.h"
#include "Common/ObjectStatusTypes.h"
#include "Common/RandomValue.h"
#include "GameNetwork/NetworkDefs.h"
#include "GameLogic/CRCSnapshotRing.h"
#include "GameLogic/MoveLeft.h"
#include "Common/STLTypedefs.h"
#include "GameLogic/Module/UpdateModule.h"	// needed for DIRECT_UPDATEMODULE_ACCESS

/*
	At one time, we distinguished between sleepy and nonsleepy
	update modules, and kept a separate list for each. however,
	now that the bulk of update modules are sleepy, profiling shows
	that there is no real advantage to having the separate list,
	so to simplify the world, I am removing it. If ALLOW_NONSLEEPY_UPDATES
	is still undefined when we ship, please just nuke all the undefed
	code. (srj)
*/
#define NO_ALLOW_NONSLEEPY_UPDATES

// forward declarations
class AudioEventRTS;
class AIGroup;
class Object;
class Drawable;
class Player;
class ThingTemplate;
class Team;
class CommandList;
class GameMessage;
class LoadScreen;
class WindowLayout;
class TerrainLogic;
class GhostObjectManager;
class CommandButton;
enum BuildableStatus : Int;


typedef const CommandButton* ConstCommandButtonPtr;

// What kind of game we're in.
enum
{
	GAME_SINGLE_PLAYER,
	GAME_LAN,
	GAME_SKIRMISH,
	GAME_REPLAY,
	GAME_SHELL,
	GAME_INTERNET,
	GAME_NONE
};

/* Which of those modes is worth writing a replay for.  EA asked this the other way round, in
   RecorderClass::updateRecord(), as a list of the modes *not* to record - shell, single player and
   none - which quietly said yes to GAME_REPLAY: a replay game whose recorder is in mode NONE (the
   -replay path used to leave it there) started recording the replay it was playing, over the file
   it was reading.  A whitelist cannot make that mistake, and a mode added later has to opt in. */
inline Bool isRecordableGameMode( Int gameMode )
{
	return gameMode == GAME_LAN || gameMode == GAME_SKIRMISH || gameMode == GAME_INTERNET;
}

enum
{
	CRC_CACHED,
	CRC_RECALC
};


/// Function pointers for use by GameLogic callback functions.
typedef void (*GameLogicFuncPtr)( Object *obj, void *userData ); 
//typedef std::hash_map<ObjectID, Object *, rts::hash<ObjectID>, rts::equal_to<ObjectID> > ObjectPtrHash;
//typedef ObjectPtrHash::const_iterator ObjectPtrIter;

typedef std::vector<Object*> ObjectPtrVector;

/// One slot of GameLogic's sleepy-update heap: the module and its friend_getPriority() beside it.
/// (G59) slot: the module's place in GameLogic's table of heap indices (m_sleepyIndexOfSlot), where
/// the heap writes where each entry has moved to, rather than into the module.
struct SleepyEntry
{
	UnsignedInt priority;
	Int slot;
	UpdateModulePtr module;
};

/* (G128, rules generation 40) The update schedule, in the sleepy heap's place.  EA's heap gives up the modules due on a
	 frame in an order that is its own history's, one at a time: which module runs next is not known until the last one has
	 run, and every module that runs is sunk through the heap again, 9,000 times a tick late in a 56-player match.  The
	 schedule keeps a list a frame, and a frame's modules run in an order that is theirs: by phase (the AIs, the movement,
	 the rest, the weapons' status), by the kind of module, by the object's ID, by the module's place in the object.  So the
	 modules ahead are known and their memory can be asked for in time, a module that runs every frame is written to the end
	 of a list, and a loaded game runs them as the game it was saved from would. */
struct ScheduleSlot			///< one a module on the schedule, by its sleepy slot
{
	UnsignedInt64 key;						///< its place in the order
	UpdateModulePtr module;	///< NULL: a free slot
	UnsignedInt ticket;		///< an entry of an older ticket is no longer the module's
	UnsignedInt at;				///< the frame its entry lies at, never after the frame it is due; SCHEDULE_NONE: no entry
};
struct ScheduleEntry		///< one of a frame's list
{
	UnsignedInt64 key;
	Int slot;
	UnsignedInt ticket;
	UpdateModulePtr module;	///< (G131) where to look ahead without its slot; read through only while the ticket is good
};
struct ScheduleNode			///< one waiting for a frame further off
{
	ScheduleEntry entry;
	UnsignedInt frame;
	Int next;
};
static const UnsignedInt SCHEDULE_NONE = 0xFFFFFFFFu;

// ------------------------------------------------------------------------------------------------
/**
 * The implementation of GameLogic 
 */
class GameLogic : public SubsystemInterface, public Snapshot
{

public:

	GameLogic( void );
	virtual ~GameLogic();

	// subsytem methods
	virtual void init( void );															///< Initialize or re-initialize the instance
	virtual void reset( void );															///< Reset the logic system
	virtual void update( void );														///< update the world

#if defined(_DEBUG) || defined(_INTERNAL)
	Int getNumberSleepyUpdates() const {return m_scheduleOn ? (Int)( m_sleepyIndexOfSlot.size() - m_sleepyFreeSlots.size() ) : (Int)m_sleepyUpdates.size();} //For profiling, so not in Release.
#endif
	void processCommandList( CommandList *list );		///< process the command list

	void prepareNewGame( Int gameMode, GameDifficulty diff, Int rankPoints );						///< prepare for new game 

	/// Logic command list processing.  A NULL orderedGroup means the order is for the sender's selection;
	/// otherwise it is for exactly that group (a shift-queued order coming round), which is destroyed here.
	void logicMessageDispatcher( GameMessage *msg, AIGroup *orderedGroup );

	void registerObject( Object *obj );							///< Given an object, register it with the GameLogic and give it a unique ID

	void addObjectToLookupTable( Object *obj );			///< add object ID to hash lookup table
	void removeObjectFromLookupTable( Object *obj );///< remove object ID from hash lookup table

	/// @todo Change this to refer to a Region3D as an extent of the world
	void setWidth( Real width );										///< Sets the width of the world
	Real getWidth( void );													///< Returns the width of the world
	void setHeight( Real height );									///< Sets the height of the world
	Real getHeight( void );													///< Returns the height of the world

	/** TRUE on the thread running GameLogic::update, inside it.  Per thread (LOGIC-THREAD.md phase 3): once
		* the render runs beside the tick, the main thread is not inside it and its client work runs at once. */
	Bool isInGameLogicUpdate( void ) const { return s_isInUpdate; }
	void lookAheadForSave( void );		///< (G351) the looks for the coming tick, which a save holds, made by now if they are not yet
	/// (G129, rules generation 41) what the next tick finds done, run once this one is over (LogicThread::finishBetweenTicks)
	Bool hasWorkBetweenTicks( void ) const;
	void workBetweenTicks( void );
	UnsignedInt readAheadOfTick( Bool helpersToo ) const;		///< (G155) on the logic thread, just before a tick: what it begins with, read; changes nothing
	static void fetchForTickJob( Int index, void *context );		///< (G158)
	Bool isLookingForTargets( void ) const { return m_lookingForTargets; }		///< (G150) the looks between two ticks are being made
	Bool isNewGamePending( void ) const { return m_startNewGame; }	///< the next update starts a map (LogicThread keeps that tick on the main thread)
	UnsignedInt getFrame( void );										///< Returns the current simulation frame number
	/** LOGIC-THREAD.md phase 3: the frame as the render's sync point found it, which getFrame answers the
		* main thread with inside the overlap window, where the tick may be advancing m_frame beside it. */
	void takeFrameForDraw( void ) { m_frameForDraw = m_frame; m_pausedForDraw = m_gamePaused; }
	UnsignedInt getFrameForClient( void ) const { return m_frameForClient; }	///< the frame the last tick ran, for the client's clock (LogicThread::runTick)
	UnsignedInt getCRC( Int mode = CRC_CACHED, AsciiString deepCRCFileName = AsciiString::TheEmptyString );		///< Returns the CRC

	void setObjectIDCounter( ObjectID nextObjID ) { m_nextObjID = nextObjID; m_nextObjIDFromSave = nextObjID; }
	ObjectID getObjectIDCounter( void ) { return m_nextObjID; }

	//-----------------------------------------------------------------------------------------------
	void setBuildableStatusOverride(const ThingTemplate* tt, BuildableStatus bs);
	Bool findBuildableStatusOverride(const ThingTemplate* tt, BuildableStatus& bs) const;

	void setControlBarOverride(const AsciiString& commandSetName, Int slot, ConstCommandButtonPtr commandButton);
	Bool findControlBarOverride(const AsciiString& commandSetName, Int slot, ConstCommandButtonPtr& commandButton) const;

	//-----------------------------------------------------------------------------------------------
	/// create an object given the thing template. (Only for use by ThingFactory.)
	Object *friend_createObject( const ThingTemplate *thing, const ObjectStatusMaskType &objectStatusMask, Team *team );
	void destroyObject( Object *obj );							///< Mark object as destroyed for later deletion
	/** (G93c) obj stands in a deadly kill zone cell, on the ground and not inside anything: at the end of the frame
		processKillZoneDeaths looks again and kills it if it still does */
	void noteKillZoneEntry( Object *obj );
	void steerLater( AIUpdateInterface *ai );			///< (G171) by the helpers, once the last unit's turn is over
	static void notePictureOfAlone( Int queue );			///< (G174) by a small update made on a helper: Drawable::moveOnHelper's answer for its object
	Bool hasPhysicsRun( void ) const { return m_schedulePhysicsDone; }		///< (G163) the helpers have stepped this tick's bodies
	Object *findObjectByID( ObjectID id );								///< Given an ObjectID, return a pointer to the object.
 	Object *getFirstObject( void );									///< Returns the "first" object in the world. When used with the object method "getNextObject()", all objects in the world can be iterated.
	ObjectID allocateObjectID( void );							///< Returns a new unique object id
	void growObjectLookupForTick( void );						///< LogicThread's sync point: room for the next tick's objects, so it never reallocates the lookup beside the render

	// super hack
	void startNewGame( Bool loadSaveGame );
	void refuseCorruptMap( void );									///< a start whose map turned out unreadable goes back to the menus
	void loadMapINI( AsciiString mapName );

	void updateLoadProgress( Int progress );
	void deleteLoadScreen( void );
	
	//Kris: Cut setGameLoading() and replaced with setLoadingMap() and setLoadingSave() -- reason: nomenclature
	//void setGameLoading( Bool loading ) { m_loadingScene = loading; }
	void setLoadingMap( Bool loading ) { m_loadingMap = loading; }
	void setLoadingSave( Bool loading ) { m_loadingSave = loading; }
	void setLoadingWithoutScreen( Bool without ) { m_loadingWithoutScreen = without; }	///< a replay's rewind: the picture holds instead
	Bool isLoadingWithoutScreen() const { return m_loadingWithoutScreen; }	///< a replay's rewind point is being loaded
	/// (G86) a new match's load screen, kept up past the map's load through the first ticks and pictures (startNewGame)
	Bool isLoadScreenHeld( void ) const { return m_loadScreenHeld != LOAD_SCREEN_NOT_HELD; }
	void updateHeldLoadScreen( void );		///< (G86) GameClient::update, after each picture: lets it go once the match runs smooth
	void setClearingGameData( Bool clearing ) { m_clearingGameData = clearing; }
	
	void setGameMode( Int mode );
	Int getGameMode( void );
	Bool isInGame( void );
	Bool isInLanGame( void );
	Bool isInSinglePlayerGame( void );
	Bool isInSkirmishGame( void );
	Bool isInReplayGame( void );
	Bool isInInternetGame( void );
	Bool isInShellGame( void );
	Bool isInMultiplayerGame( void );

	//Kris: Cut isLoadingGame() and replaced with isLoadingMap() and isLoadingSave() -- reason: nomenclature
	//Bool isLoadingGame() const { return m_loadingScene; }		// This is the old function that isn't very clear on it's definition.
	Bool isLoadingMap() const { return m_loadingMap; }			// Whenever a map is in the process of loading.
	Bool isLoadingSave() const { return m_loadingSave; }		// Whenever a saved game is in the process of loading.
	/// 2026-12-02: while a save's objects are made again (GameLogic::xfer), each first on no team of its own: what
	/// making one grants its player (GrantUpgradeCreate) is in the save's players already
	Bool isLoadingObjectsFromSave() const { return m_loadingObjects; }
	Bool isClearingGameData() const { return m_clearingGameData; }

	void enableScoring(Bool score) { m_isScoringEnabled = score; }
	Bool isScoringEnabled() const { return m_isScoringEnabled; }

	void setShowBehindBuildingMarkers(Bool b) { m_showBehindBuildingMarkers = b; }
	Bool getShowBehindBuildingMarkers() const { return m_showBehindBuildingMarkers; }

	void setDrawIconUI(Bool b) { m_drawIconUI = b; }
	Bool getDrawIconUI() const { return m_drawIconUI; }

	void setShowDynamicLOD(Bool b) { m_showDynamicLOD = b; }
	Bool getShowDynamicLOD() const { return m_showDynamicLOD; }

	void setHulkMaxLifetimeOverride(Int b) { m_scriptHulkMaxLifetimeOverride = b; }
	Int getHulkMaxLifetimeOverride() const { return m_scriptHulkMaxLifetimeOverride; }

	Bool isIntroMoviePlaying();

	void updateObjectsChangedTriggerAreas(void) {m_frameObjectsChangedTriggerAreas = m_frame;}
	UnsignedInt getFrameObjectsChangedTriggerAreas(void) {return m_frameObjectsChangedTriggerAreas;}

	void clearGameData(Bool showScoreScreen = TRUE);														///< Clear the game data
	void closeWindows( void );

	void sendObjectCreated( Object *obj );
	void sendObjectDestroyed( Object *obj );

	void bindObjectAndDrawable(Object* obj, Drawable* draw);

	void setGamePaused( Bool paused, Bool pauseMusic = TRUE );
	Bool isGamePaused( void );
	Bool getInputEnabledMemory( void ) { return m_inputEnabledMemory; }

	void processProgress(Int playerId, Int percentage);
	void processProgressComplete(Int playerId);
	Bool isProgressComplete( void );
	void timeOutGameStart( void );
	void initTimeOutValues( void );
	UnsignedInt getObjectCount( void );
	Int getObjectSlotCount( void ) const { return (Int)m_objVector.size(); }	///< (G101) findObjectByID's slots, for a pass over every object on the job pool
	/// (G510) such a pass leaves out the stretches of slots nobody is in: after three hours of a hundred players seven million numbers are given away
	/// and some fifteen thousand objects are left
	enum { OBJ_STRETCH = 2048 };
	Bool isObjectInStretch( Int stretch ) const { return stretch < (Int)m_objInStretch.size() && m_objInStretch[ stretch ] > 0; }

	Int getRankLevelLimit() const { return m_rankLevelLimit; }
	void setRankLevelLimit(Int limit) 
	{ 
		if (limit < 1) limit = 1;
		m_rankLevelLimit = limit; 
	}
	
	// We need to allow access to this, because on a restartGame, we need to restart with the settings we started with
	Int getRankPointsToAddAtGameStart() const { return m_rankPointsToAddAtGameStart; }

  UnsignedShort getSuperweaponRestriction( void ) const; ///< Get any optional limits on superweapons
  void setSuperweaponRestriction( void );

	/** The lobby's peace time: until this frame nobody may shoot anybody, and anything standing in
			an enemy command center's yard burns.  0 when the option is off, which is every campaign
			mission and every game the option was not set for. */
	UnsignedInt getPeaceTimeEndFrame( void ) const { return m_peaceTimeEndFrame; }
	Bool isPeaceTime( void ) const { return m_peaceTimeEndFrame > m_frame; }
	/// TRUE while the truce forbids these two hurting each other; the one question both gates ask
	Bool peaceTimeForbids( const Object *attacker, const Object *victim ) const;

	/** The vote kick (MSG_VOTE_KICK, "/kick name" in chat).  One vote at a time, open for 30 seconds;
			it passes when every living human player but the one on the block has voted yes, and one no
			ends it.  It is logic state, moved only by commands, so every machine decides it alike. */
	void processKickVote( Player *voter, Int targetIndex, Bool yes );
	Int getKickVoteTarget( void ) const { return m_kickVoteTarget; }	///< player index on the block, -1 when no vote is open
	UnsignedInt getKickVoteEndFrame( void ) const { return m_kickVoteEndFrame; }
	Int countKickVoters( void ) const;										///< the players whose yes the open vote needs
	Int countKickVotes( void ) const;											///< how many of them have given it

	/** Each player's share of the lobby's unit limit, the same number for everybody.  0 when the
			limit is off, which is every campaign mission and every game it was not ticked for. */
	UnsignedInt getUnitCap( void ) const { return m_unitCap; }

	/** Whether this match is played under Pro Rules (PRO-RULES.md): a skirmish, LAN or online game
			whose lobby box is ticked, never a campaign mission or a Generals Challenge.  Fixed when the match starts and
			carried by a save, so a loaded game agrees with the one that was saved. */
	Bool isProRules( void ) const { return m_proRules; }

	/** The lobby's income sharing, an IncomeSharing from GameInfo.h.  Fixed when the match starts and
			carried by a save; INCOME_SHARING_OFF in every campaign mission. */
	Int getIncomeSharing( void ) const { return m_incomeSharing; }

	/** The lobby's tech building respawn, in frames: how long a destroyed tech building lies in ruins
			before a neutral one stands on its spot again.  0 when the option is off, which is every
			campaign mission and every game it was not set for. */
	UnsignedInt getTechRespawnDelay( void ) const { return m_techRespawnDelay; }
	/// a tech building has just died; stand a neutral one on its spot once the delay has run out
	void scheduleTechRespawn( const Object *ruin );

	/** The lobby's supply pile limit: how many players may have gatherers on one supply pile at the
			same time, allies counted one each.  0 when the option is off.  Fixed when the match starts
			and carried by a save. */
	Int getSupplyPileLimit( void ) const { return m_supplyPileLimit; }
	/// (Classic +, 2026-12-18) TRUE when this match runs on the parallel engine (GameInfo::getParallelEngine)
	Bool isParallelEngine( void ) const { return m_parallelEngine != 0; }
	/// (G85) the rules generation this match plays (GameInfo::getRulesGeneration): 0 the rules from before G85.
	/// (G109) A replay watched with the test switch "47:F" plays the newest generation from its frame F on (the replay
	/// goes its own way from F), so a batch of new rules can be tried from any moment of a recorded match.
	Int getRulesGeneration( void ) const { return m_frame >= m_rulesForcedFrom ? m_rulesForcedGeneration : m_rulesGeneration; }

	/** A save carries the logic random stream as it stood, but the load itself draws from the stream
			and the engine reset before it reseeded from the clock.  GameState calls this after every
			block's post-process, the last thing a load does, so play goes on from the saved stream. */
	void restoreLoadedRandomState( void );

#ifdef DUMP_PERF_STATS
	void getAIMetricsStatistics( UnsignedInt *numAI, UnsignedInt *numMoving, UnsignedInt *numAttacking, UnsignedInt *numWaitingForPath, UnsignedInt *overallFailedPathfinds );
	void resetOverallFailedPathfinds() { m_overallFailedPathfinds = 0; }
	void incrementOverallFailedPathfinds() { m_overallFailedPathfinds++; }
	UnsignedInt getOverallFailedPathfinds() const { return m_overallFailedPathfinds; }
#endif
	
	// NOTE: selectObject and deselectObject should be called *only* by logical things, NEVER by the
	// client. These will cause the client to select or deselect the object, if affectClient is true.
	// If createToSelection is TRUE, this object causes a new group to be selected.
	void selectObject(Object *obj, Bool createNewSelection, PlayerMaskType playerMask, Bool affectClient = FALSE);
	void deselectObject(Object *obj, PlayerMaskType playerMask, Bool affectClient = FALSE);

	// this should be called only by UpdateModule, thanks.
	void friend_awakenUpdateModule(Object* obj, UpdateModulePtr update, UnsignedInt whenToWakeUp);

protected:

	// snapshot methods
	virtual void crc( Xfer *xfer );
	virtual void xfer( Xfer *xfer );
	virtual void loadPostProcess( void );

private:

	void pushSleepyUpdate(UpdateModulePtr u, Int moduleIndex = -1);		///< (G128) moduleIndex: its place in the object, -1 to look it up
	UpdateModulePtr peekSleepyUpdate() const;
	void popSleepyUpdate();
	void eraseSleepyUpdate(Int i);
	void rebalanceSleepyUpdate(Int i);
	Int rebalanceParentSleepyUpdate(Int i);
	Int rebalanceChildSleepyUpdate(Int i);
	void remakeSleepyUpdate();
	void validateSleepyUpdate() const;
	// (G59) the table of heap indices by slot
	inline void takeSleepySlot( SleepyEntry &e );
	inline void releaseSleepySlot( UpdateModulePtr u );
	void clearSleepyUpdates();
	// (G128) the update schedule (rules generation 40), in the heap's place
	Bool wantSchedule( void ) const;
	void chooseSchedule( void );				///< heap or schedule, as the rules say; what is queued goes over
	UnsignedInt64 scheduleKeyOf( UpdateModulePtr u, Int moduleIndex ) const;
	void schedule( UpdateModulePtr u, Int moduleIndex );			///< a module joins
	void unschedule( UpdateModulePtr u );											///< and leaves
	void queueScheduled( Int slot, UnsignedInt when, Bool fromSweep );
	void addScheduleNode( const ScheduleEntry &entry, UnsignedInt frame );
	std::vector< SteerLeft > m_steerLater;	///< (G171) the units to be steered by the helpers this tick, in the order of their turns
	void lookAheadInSchedule( Int count ) const;		///< (G131) the memory of the modules ahead, asked for in time; hints only
	void warmUpForTick( void ) const;		///< (G132) between ticks: the helpers read what the next tick's walks over the teams will
	void lookBeforeTick( void );				///< (G148) between ticks: what the next tick's units will ask of the map, worked out by the helpers
	static void lookBeforeTickJob( Int index, void *context );
	static void ownWorkBetweenTicks( void *logic );		///< (G181)
	void lookForTargetsBeforeTick( void );		///< (G150) the looks for a target the next tick's units will begin with, on the logic thread
	inline Bool stillScheduled( const ScheduleEntry &entry ) const
	{
		const ScheduleSlot &slot = m_scheduleSlots[ entry.slot ];
		return slot.ticket == entry.ticket && slot.module != NULL;
	}
	void beginScheduledSweep( UnsignedInt now );
	void steerOnHelpers( void );															///< (G171) before it: where every unit whose step comes with its physics is going
	static void noteSteerRankJob( Int index, void *context );
	static void steerOnHelperJob( Int index, void *context );
	void runPhysicsOnHelpers( UnsignedInt now );							///< (G139) the physics of all plain bodies, on the logic's helpers
	static void physicsOnHelperJob( Int index, void *context );
	void tellMove( const struct MoveLeft &left, UpdateModulePtr u );				///< (G163) what one of them means to anything but its object
	void seeToPhysicsLeft( UnsignedInt now );									///< (G139) and the next ones of it in the order, what they left
	void noteScheduleLeft( void );
	void runAloneOnHelpers( UnsignedInt now );								///< (G141) after the physics: the small modules' updates that concern nothing but themselves
	static void aloneOnHelperJob( Int index, void *context );
	void seeToAloneDone( UnsignedInt now );										///< (G141) and the next ones of them in the order go onto the next frame's list
	UpdateModulePtr nextScheduled( UnsignedInt now );					///< the next module due this frame, NULL when none is left
	void runScheduledWeaponStatus( UnsignedInt now );					///< the weapons' status, all of them at once
	void endScheduledSweep( UnsignedInt now );
public:
	/// (G59) where a module sits in the sleepy heap, -1 when it is not on it
	inline Int sleepyIndexOf( const UpdateModule *u ) const
	{
		const Int slot = u->friend_getSleepySlot();
		return slot < 0 ? -1 : m_sleepyIndexOfSlot[ slot ];
	}
private:

private:

	/**
		overrides to thing template buildable status. doesn't really belong here,
		but has to go somewhere. (srj)
	*/
	typedef std::hash_map< AsciiString, BuildableStatus, rts::hash<AsciiString>, rts::equal_to<AsciiString> > BuildableMap;
	BuildableMap m_thingTemplateBuildableOverrides;

	/**
		overrides to control bars. doesn't really belong here, but has to go somewhere. (srj)
	*/
	typedef std::hash_map< AsciiString, ConstCommandButtonPtr, rts::hash<AsciiString>, rts::equal_to<AsciiString> > ControlBarOverrideMap;
	ControlBarOverrideMap m_controlBarOverrides;

	Real m_width, m_height;																	///< Dimensions of the world
	UnsignedInt m_frame;																		///< Simulation frame number
	UnsignedInt m_frameForClient;														///< m_frame at the top of the last update that got past the intro movie
	UnsignedInt m_frameForDraw = 0;													///< see takeFrameForDraw
	Bool m_pausedForDraw = FALSE;														///< m_gamePaused, taken with m_frameForDraw for the same reason
	
	// CRC cache system -----------------------------------------------------------------------------
	UnsignedInt	m_CRC;																			///< Cache of previous CRC value
	std::map<UnsignedInt, std::map<Int, UnsignedInt> > m_cachedCRCs;	///< CRCs executed this frame, by the frame they were computed on, then by player
	Bool m_shouldValidateCRCs;															///< Should we validate CRCs this frame?
	CRCSnapshotRing m_crcSnapshots;													///< per object CRCs for the last few CRC frames, for mismatch diagnosis
	void writeMismatchDump( Int numPlayers, UnsignedInt crcFrame );	///< write down what the world looked like on the mismatching frame
	//-----------------------------------------------------------------------------------------------

	//Added By Sadullah Nader
	//Used to for load scene
	//Bool m_loadingScene;
	Bool m_loadingMap;
	Bool m_loadingSave;
	Bool m_loadingObjects;		///< 2026-12-02: isLoadingObjectsFromSave
	Bool m_loadingWithoutScreen;
	Bool m_clearingGameData;

	static thread_local Bool s_isInUpdate;

	Int m_rankPointsToAddAtGameStart;

	Bool m_isScoringEnabled;
	Bool m_showBehindBuildingMarkers;	//used by designers to override the user setting for cinematics
	Bool m_drawIconUI;
	Bool m_showDynamicLOD;	//used by designers to override the user setting for cinematics
	Int m_scriptHulkMaxLifetimeOverride;	///< Scripts can change the lifetime of a hulk -- defaults to off (-1) in frames.

	/// @todo remove this hack
	Bool m_startNewGame;
	WindowLayout *m_background;

	Object* m_objList;																			///< All of the objects in the world.
//	ObjectPtrHash m_objHash;																///< Used for ObjectID lookups
	ObjectPtrVector m_objVector;
	std::vector<Int> m_objInStretch;	///< (G510) how many of each OBJ_STRETCH slots of m_objVector hold an object

	// this is a vector, but is maintained as a priority queue.
	// never modify it directly; please use the proper access methods.
	// (for an excellent discussion of priority queues, please see:
	// http://dogma.net/markn/articles/pq_stl/priority.htm)
	// Each entry carries a copy of its module's friend_getPriority() so the heap compares without
	// touching the pooled module. The copy must equal the module's value whenever a heap operation
	// runs: every friend_setNextCallFrame on a queued module writes the entry at its index too.
	std::vector<SleepyEntry> m_sleepyUpdates;
	/* (G59) 2026-12-14: where each entry of the heap is, by its module's slot.  Each step of a
		 rebalance writes the index of the entry it moves; written into the module, that was a store into
		 a cache line of its own for every step, a dozen of them every time a module ran, late in a
		 48-player match 12,000 times a tick.  A slot is a module's while it is on the heap; the free ones
		 are handed out again.  Which slot a module has decides nothing: the heap compares priorities
		 alone, so its entries move exactly as they did. */
	std::vector<Int> m_sleepyIndexOfSlot;
	std::vector<Int> m_sleepyFreeSlots;
	/* (G128) the update schedule (ScheduleSlot above).  Its slots are the heap's, m_sleepyIndexOfSlot 0 for a module on it.
		 Not saved: a load puts every module back by the frame it is due, and the order is the modules' own. */
	enum { SCHEDULE_FRAMES = 1024, SCHEDULE_FAR_EVERY = 512 };
	Bool m_scheduleOn;
	Bool m_scheduleSweeping;
	UnsignedInt m_scheduleFrame;							///< the frame being swept, else the next one to be
	Int m_scheduleAt;													///< the next entry of m_scheduleNow
	Int m_scheduleStatusFrom, m_scheduleStatusTo;	///< its entries for the weapons' status, side by side; -1 when they have run
	Int m_schedulePhysicsFrom, m_schedulePhysicsTo;	///< (G139) its entries of the physics phase, side by side; -1 when the helpers do not take them
	Bool m_schedulePhysicsDone;								///< and they have been through
	Int m_scheduleNormalFrom;									///< (G140) the first entry after the physics phase; -1 once past it
	Int m_scheduleAloneFrom, m_scheduleAloneTo;	///< (G141) the entries the helpers have looked through for updates that concern their module alone; -1 none
	std::vector<UnsignedInt> m_scheduleAloneWhen;		///< for each the frame it is due next when it is done, 0 when the logic thread is to run it
	std::vector<Int> m_scheduleLeft;									///< (G176) the entries from the normal phase on that the helpers left to the logic thread, for the look-ahead
	mutable Int m_scheduleLeftAt;											///< how far into them the sweep is
	std::vector<UnsignedByte> m_scheduleAlonePicture;		///< (G174) and for one that moved its object Drawable::moveOnHelper's answer, else 0
	UnsignedInt m_schedulePhysicsDataSets;		///< Object::friend_getPartitionDataSets as they went
	std::vector<MoveLeft> m_schedulePhysicsLeft;		///< what they left of each
	std::vector<UnsignedByte> m_scheduleStatusAnswers;	///< room for what the helpers say of each
	std::vector<ScheduleSlot> m_scheduleSlots;
	std::vector<ScheduleEntry> m_scheduleNow;		///< the frame being swept, in order
	std::vector<UpdateModulePtr> m_lookers;			///< (G148) the AIs whose turn comes in the next tick
	std::vector<UnsignedInt> m_lookWants;				///< (G150) the looks for a target each of them wants (AIUpdateInterface::TARGET_WANT_)
	UnsignedInt m_lookedFrame;									///< (G148) the frame they have looked ahead for, 0xffffffff none
	UnsignedInt m_targetsFrame;									///< (G150) the frame targets have been looked for, 0xffffffff none; saved
	Bool m_lookingForTargets;										///< (G150) in there now
	std::vector<ScheduleEntry> m_scheduleLate;	///< a heap by key: what joined it while it was swept
	std::vector<ScheduleEntry> m_scheduleNext;	///< the next frame's, those the sweep put there, in order
	std::vector<ScheduleEntry> m_scheduleDue;		///< room for a frame's sleepers
	std::vector<ScheduleEntry> m_scheduleMerged;	///< room for a merge
	std::vector<ScheduleNode> m_scheduleNodes;
	Int m_scheduleFreeNode;										///< the first free node, -1 none
	Int m_scheduleHead[ SCHEDULE_FRAMES ];		///< the nodes waiting for a frame, by its low bits, -1 none
	Int m_scheduleFar;												///< those further off than that
	
#ifdef ALLOW_NONSLEEPY_UPDATES
	// this is a plain old list, not a pq.
	std::list<UpdateModulePtr> m_normalUpdates;
#endif

	UpdateModulePtr					 m_curUpdateModule;

	ObjectPointerList m_objectsToDestroy;										///< List of things that need to be destroyed at end of frame

	ObjectID m_nextObjID;																		///< For allocating object id's
	UnsignedInt m_objListSeq;																///< (G115t) the last Object::friend_getListSeq given (registerObject)
	/* (G155) the same objects as m_objList side by side, the list's last first, a gone one's place empty until there are many: a
		 walk over all of them can ask ahead, or be shared out, where the list gives each only when the one before it has been read */
	std::vector< Object * > m_objRow;
	Int m_objRowGone;
	std::vector< UnsignedByte > m_objRowSays;
	void dropObjectRow( void ) { m_objRow.clear(); m_objRowGone = 0; }
	void makeObjectRow( void );									///< from the list
	void disabledAndOncePerSecond( void );			///< the end of a tick: whose disabling is over, and whose turn of the second it is
	ObjectID m_nextObjIDFromSave;														///< The counter a save held, for loadPostProcess

	void setDefaults( Bool loadSaveGame );									///< Set default values of class object
	void processDestroyList( void );												///< Destroy all pending objects on the destroy list

	void destroyAllObjectsImmediate();											///< destroy, and process destroy list immediately

	/// factory for TheTerrainLogic, called from init()
	virtual TerrainLogic *createTerrainLogic( void );
	virtual GhostObjectManager *createGhostObjectManager(void);

	Int m_gameMode;
	Int m_rankLevelLimit;
  UnsignedShort m_superweaponRestriction;
	UnsignedInt m_peaceTimeEndFrame;	///< logic frame the lobby's peace time runs out on, 0 = no peace time
	Int m_kickVoteTarget;							///< player index an open vote kick is about, -1 = none
	UnsignedInt m_kickVoteEndFrame;		///< frame that vote runs out on
	UnsignedInt64 m_kickVoteYesMask;		///< player indices that have voted yes in it
	void expireKickVote( void );			///< closes the vote once its 30 seconds are up
	void endKickVote( const char *label );
	UnsignedInt m_unitCap;						///< units each player may have standing and queued, 0 = no limit
	Bool m_proRules;									///< this match refuses what PRO-RULES.md bans
	Int m_incomeSharing;							///< which earnings allies split, an IncomeSharing
	UnsignedInt m_techRespawnDelay;		///< frames a destroyed tech building stays down, 0 = for good
	Int m_supplyPileLimit;						///< players who may gather from one supply pile at once, 0 = any number
	Int m_parallelEngine;							///< 0 the classic engine, 1 the parallel engine: the match's options say which
	Int m_rulesGeneration;						///< (G85) the rules generation the match's options name, 0 when they name none
	UnsignedInt m_rulesForcedFrom;		///< (G109) the "47:F" test switch's frame, 0xFFFFFFFF when it is off
	Int m_rulesForcedGeneration;			///< (G109) the generation played from that frame on

	/// a destroyed tech building waiting to stand again
	struct PendingTechBuilding
	{
		const ThingTemplate *m_template;
		Coord3D m_position;
		Real m_angle;
		ObjectID m_ruinID;							///< what KeepObjectDie left standing; a DestroyDie building leaves nothing
		UnsignedInt m_dueFrame;
	};
	std::vector<PendingTechBuilding> m_pendingTechBuildings;	///< in the order they died, which every machine agrees on
	void techRespawnTick( void );

	/** (G93c) who stepped into a kill zone this frame, in the order they did; taken at the end of every frame, so it
		is always empty between frames and a save has nothing of it to keep */
	std::vector<ObjectID> m_killZoneQueue;
	void processKillZoneDeaths( void );

	/// the logic random stream a save carried, put back once the whole load is done (restoreLoadedRandomState)
	GameLogicRandomState m_loadedRandomState;
	Bool m_loadedRandomPending;

	/// the sleepy update heap as a save wrote it, object and behavior module index per entry, for loadPostProcess
	std::vector< std::pair< ObjectID, Int > > m_loadedSleepyOrder;
	Bool m_loadedSleepyPending;
	LoadScreen *getLoadScreen( Bool loadSaveGame );
	LoadScreen *m_loadScreen;
	/// (G86) the load screen held past the map's load: not, held while the match's first ticks and pictures run
	/// behind it, or fading out
	enum { LOAD_SCREEN_NOT_HELD = 0, LOAD_SCREEN_HELD, LOAD_SCREEN_FADING };
	Int m_loadScreenHeld;
	Int m_heldPasses;							///< client passes since it was held
	Int m_heldSmoothPasses;				///< of them the last ones in a row that were quick
	Int64 m_heldSince, m_heldLastPass;		///< Clock_Ticks
	Int64 m_matchLoadStart;				///< (G86) diagnostics: when startNewGame began, Clock_Ticks
	Bool m_gamePaused;
	Bool m_inputEnabledMemory;// Latches used to remember what to restore to after we unpause
	Bool m_mouseVisibleMemory;

	Bool m_progressComplete[MAX_SLOTS];
	enum { PROGRESS_COMPLETE_TIMEOUT = 60000 };							///< Timeout we wait for when we've completed our Load
	Int m_progressCompleteTimeout[MAX_SLOTS];
	void testTimeOut( void );
	void lastHeardFrom( Int playerId );
	Bool m_forceGameStartByTimeOut;													///< If we timeout someone we're waiting to load, set this flag to start the game

#ifdef DUMP_PERF_STATS
	UnsignedInt m_overallFailedPathfinds;
#endif

	UnsignedInt m_frameObjectsChangedTriggerAreas;					///< Last frame objects moved into/outof trigger areas, or were created/destroyed. jba.

	// ----------------------------------------------------------------------------------------------
	struct ObjectTOCEntry
	{
		AsciiString name;
		UnsignedShort id;
	};
	typedef std::list< ObjectTOCEntry > ObjectTOCList;
	typedef ObjectTOCList::iterator ObjectTOCListIterator;
	ObjectTOCList m_objectTOC;															///< the object TOC
	void addTOCEntry( AsciiString name, UnsignedShort id ); ///< add a new name/id TOC pair
	ObjectTOCEntry *findTOCEntryByName( AsciiString name );	///< find ObjectTOC by name
	ObjectTOCEntry *findTOCEntryById( UnsignedShort id );		///< find ObjectTOC by id
	void xferObjectTOC( Xfer *xfer );												///< save/load object TOC for current state of map
	void prepareLogicForObjectLoad( void );									///< prepare engine for object data from game file
	void xferSleepyOrderForSave( Xfer *xfer, UnsignedInt sleepyCount );	///< 2026-11-23 (Multi-Core 8): the sleepy heap's order, after its count

};

// INLINE /////////////////////////////////////////////////////////////////////////////////////////
inline void GameLogic::setWidth( Real width ) { m_width = width; }
inline Real GameLogic::getWidth( void ) { return m_width; }
inline void GameLogic::setHeight( Real height ) { m_height = height; }
inline Real GameLogic::getHeight( void ) { return m_height; }
inline UnsignedInt GameLogic::getFrame( void ) { return LogicThread::isInsideWindow() ? m_frameForDraw : m_frame; }

inline Bool GameLogic::isInGame( void ) { return !(m_gameMode == GAME_NONE); }

//
// MSG_NEW_GAME arrives over the message stream like any other command, so a game already in
// progress can be handed one.  Starting a second game on top of the first tears down the state the
// first one is still running on, and in a network game the other machines - which were not told to
// start anything - sit in the disconnect screen waiting for a player who is now somewhere else
// entirely, with no frame that will ever arrive to end the wait.  A new game only begins from a
// standing start.
//
inline Bool IsReadyToStartNewGame( Bool inGame, Bool clearingGameData, Bool loadingMap )
{
	return !inGame && !clearingGameData && !loadingMap;
}
inline void GameLogic::setGameMode( Int mode ) { m_gameMode = mode; }
inline Int  GameLogic::getGameMode( void ) { return m_gameMode; }
inline Bool GameLogic::isInLanGame( void ) { return (m_gameMode == GAME_LAN); }
inline Bool GameLogic::isInSkirmishGame( void ) { return (m_gameMode == GAME_SKIRMISH); }
inline Bool GameLogic::isInMultiplayerGame( void ) { return ((m_gameMode == GAME_LAN) || (m_gameMode == GAME_INTERNET)) ; }
inline Bool GameLogic::isInReplayGame( void ) { return (m_gameMode == GAME_REPLAY); }
inline Bool GameLogic::isInInternetGame( void ) { return (m_gameMode == GAME_INTERNET); }
inline Bool GameLogic::isInShellGame( void ) { return (m_gameMode == GAME_SHELL); }
inline UnsignedShort GameLogic::getSuperweaponRestriction() const { return m_superweaponRestriction; }

inline Object* GameLogic::findObjectByID( ObjectID id )
{
	LOGIC_WINDOW_READ( WINDOW_FIND_OBJECT );
	if( id == INVALID_ID )
		return NULL;

//	ObjectPtrHash::iterator it = m_objHash.find(id);
//	if (it == m_objHash.end())
//		return NULL;
//	
//	return (*it).second;
	if( (Int)id < m_objVector.size() )
		return m_objVector[(Int)id];

	return NULL;
}



// the singleton
extern GameLogic *TheGameLogic;

/* 2026-11-22 (v140): the replay trace, a line for each thing the logic does inside a few
	 short windows of frames (GameLogic.cpp).  It only writes a file; the game never reads it. */
extern Bool TheReplayTraceOn;																///< inside a window this frame
extern Bool replayTraceIsOpen( void );												///< 2026-12-02: a trace file is being written this run
extern Bool TheReplayTraceLooks;																///< 2026-12-02: inside a window of Save\ReplayTrace-hash-frames.txt (or a full one): looks and the shroud's hash
Bool replayTraceLookDetail( UnsignedInt id );															///< 2026-12-02: this looker's sight goes into the trace cell by cell
void replayTrace( const char *format, ... );									///< one line, written whether or not inside a window
/// (G81) TRUE on a thread running one of the parallel engine's worker path searches: it writes no trace lines
extern thread_local Bool TheReplayTraceMuted;
#define REPLAY_TRACE( args ) do { if( TheReplayTraceOn && !TheReplayTraceMuted ) replayTrace args; } while( 0 )
#include <functional>
#include <unordered_set>


/** (G354) The names a save's table of contents has by now.  Each of the seven hundred kinds of thing in a big match was looked for by name
	* among all those before it, a millisecond and a half for the objects and as much for the drawables; most names are new, and that these
	* tell at once.  One a thread. */
class SavedNames
{
public:
	void clear( void ) { m_known.clear(); }
	/// FALSE: no name like this has been asked for since the clear.  TRUE: most likely one has, so look
	Bool mayBeKnown( const AsciiString &name )
	{
		UnsignedInt64 hash = 0xCBF29CE484222325ull;		// FNV-1a
		for( const char *at = name.str(); *at != 0; ++at )
			hash = ( hash ^ (UnsignedByte)*at ) * 0x100000001B3ull;
		return !m_known.insert( hash ).second;
	}
private:
	std::unordered_set< UnsignedInt64 > m_known;
};

/// 2026-11-23 (Multi-Core 4): the replay's helper threads (ReplayWorkers, InGameUI.cpp), for the
/// saves too: task( i ) for every i in [0, tasks), side by side, back when every one is done.  Not nested.
Int replayWorkerCount( void );
extern thread_local Bool TheReplayWorkersStandBehind;		///< (G353) set on the thread that asks: the pictures go on beside its tasks (JobSystem::placeBesideThePictures)
void runOnReplayWorkers( Int tasks, const std::function< void( Int ) > &task );
/// (Multi-Core 5) the same, with mine done on this thread first while the helpers start on the tasks
void runOnReplayWorkersBeside( Int tasks, const std::function< void( Int ) > &task, const std::function< void( void ) > &mine );
/// 2026-11-23 (Multi-Core 10): bytes copied side by side on the helpers, each copy cut into stretches of
/// at most 256 KB so no one of them holds the rest up; back when every byte is across.  Not from a task.
struct ReplayCopy
{
	char *to;
	const char *from;
	size_t bytes;
};
void copyOnReplayWorkers( const std::vector< ReplayCopy > &copies );
/// (Multi-Core 10) the time a rewind point's objects took to be put together after their runs (GameLogic.cpp)
extern Int64 TheGameLogicObjectCopyTicks;
/// (Multi-Core 4) set while a rewind point is saved with the objects written side by side (GameLogic::xfer).
/// (Multi-Core 32) One per thread: set on the thread that saves, so a checksum a helper takes beside the save
/// in its batches never takes the save's side-by-side path itself.
extern thread_local Bool TheParallelObjectSave;
/** 2026-11-23 (Multi-Core 32): work a rewind point's truth lends that rewind point's save, to be run in the
	* save's own two batches beside its own tasks, where it was a batch of its own after the save: first beside the
	* objects (xferObjectsSideBySide), second beside the blocks written after the game logic's
	* (GameState::xferBlocksSideBySide).  The truth reads the game standing still, as the save does, and every
	* task puts its answer in its own slot.  Each batch that runs a half sets its ran flag; a half no batch ran is
	* run after the save by whoever lent it (InGameUI takeReplayCheckpoint).  Main thread only, around one save. */
struct CheckpointBesideWork
{
	Int firstTasks;
	std::function< void( Int ) > first;
	Int secondTasks;
	std::function< void( Int ) > second;
	Bool firstRan;
	Bool secondRan;
	CheckpointBesideWork( void ) : firstTasks( 0 ), secondTasks( 0 ), firstRan( FALSE ), secondRan( FALSE ) { }
};
extern CheckpointBesideWork *TheCheckpointBesideWork;
/// (Multi-Core 6) set on a thread while the replay's truth takes the game logic beside its objects: the
/// pathfinder's queue and flow are left out there, as the truth takes them as a part of their own
extern thread_local Bool TheGameLogicXferSkipsFlowState;
/// (Multi-Core 6) when set on a thread, GameLogic::xfer adds its parts' time there: the table of contents,
/// the objects, the campaign, caves, triggers and the rest before the random stream, the pathfinder's queue
/// and flow, the sleepy heap's order, and what follows
extern thread_local Int64 *TheGameLogicXferPartTicks;

/* (Multi-Core 14) 2026-11-23: the gameplay profile.  A replay played at the normal speed, drawn, with
	 nothing prepared, while the logic notes where each tick's time went: every tick's update modules by kind,
	 the objects made (and the time making them took), the shots, the assist calls and the assists, and the
	 twenty longest ticks with all of that beside them.  Read only, by the logic thread that writes it; it
	 changes nothing the game computes. */
extern Bool TheLogicProfileOn;						///< set by the replay's profile mode (InGameUI.cpp)
extern Int TheLogicProfileObjectsMade;			///< this tick: objects registered (GameLogic::registerObject)
extern Int TheLogicProfileShots;						///< this tick: Weapon::privateFireWeapon calls
extern Int TheLogicProfileDamageCalls;			///< (G110) this tick: Object::attemptDamage calls (SLOW MODULE's detail)
extern Int TheLogicProfileDeaths;					///< (G110) this tick: Object::onDie calls (SLOW MODULE's detail)
extern Bool TheLogicMakeClockOn;					///< (G110) the make clock below runs outside the profile too (the 84:2 test)
extern Int TheLogicProfileAssistCalls;			///< this tick: Weapon::processRequestAssistance calls
extern Int TheLogicProfileAssists;					///< this tick: AssistedTargetingUpdate::assistAttack calls
extern Int64 TheLogicProfileMakeTicks;			///< this tick: inside ThingFactory::newObject, outermost calls only
extern Int TheLogicProfileMakeDepth;				///< ThingFactory::newObject's nesting, for the above
extern Int64 TheLogicProfileAssistTicks;		///< this tick: inside processRequestAssistance
void LogicProfile_report( void );					///< the profile's summary lines (GameLogic.cpp)

#endif // _GAME_LOGIC_H_

