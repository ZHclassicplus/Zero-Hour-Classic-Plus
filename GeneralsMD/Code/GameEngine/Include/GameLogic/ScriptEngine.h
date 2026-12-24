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

// FILE: ScriptEngine.h ///////////////////////////////////////////////////////////////////////////
// Script evaluation engine.
// Author: John Ahlquist, Nov. 2001
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __SCRIPTENGINE_H_
#define __SCRIPTENGINE_H_

#include "Common/GameType.h"
#include "Common/GameMemory.h"
#include "Common/STLTypedefs.h"
#include "Common/Science.h"
#include "Common/Snapshot.h"
#include "Common/SubsystemInterface.h"
#include "GameLogic/Scripts.h"

class DataChunkInput;
struct DataChunkInfo;
class DataChunkOutput;
class Team;
class Object;
class ThingTemplate;
class Player;
class PolygonTrigger;
class ObjectTypes;

#ifdef _INTERNAL
#define SPECIAL_SCRIPT_PROFILING
#endif

// Slightly odd place to put breeze info, but the breeze info is
// set by script, so it's as good a place as any.  john a.
struct BreezeInfo 
{
	Real		m_direction;				///< Direction of the breeze in radians. 0 == +x direction.
	Coord2D	m_directionVec;			///< sin/cos of direction, for efficiency.
	Real		m_intensity;				///< How far to sway back & forth in radians.  0 = none.
	Real		m_lean;							///< How far to lean with the wind in radians.  0 = none.
	Real		m_randomness;				///< Randomness 0=perfectly uniform, 1 = +- up to 50% randomly.
	Short		m_breezePeriod;			///< How many frames it takes to sway forward & back.
	Short		m_breezeVersion;		///< Incremented each time the settings are updated.
};

// This could belong elsewhere, but for now...
struct NamedReveal
{
	AsciiString m_revealName;
	AsciiString m_waypointName;
	Real				m_radiusToReveal;
	AsciiString m_playerName; 
};

struct TScriptListReadInfo
{
	Int numLists;
	ScriptList *readLists[MAX_PLAYER_COUNT];
};

struct TCounter
{
	Int value;
	AsciiString name;
	Bool isCountdownTimer;
};

struct TFlag
{
	Bool value;
	AsciiString name;
};

typedef std::list<AsciiString> ListAsciiString;
typedef std::list<AsciiString>::iterator ListAsciiStringIt;

typedef std::pair<AsciiString, UnsignedInt> PairAsciiStringUINT;
typedef std::list<PairAsciiStringUINT> ListAsciiStringUINT;
typedef ListAsciiStringUINT::iterator ListAsciiStringUINTIt;

typedef std::map< const ThingTemplate *, Int, std::less<const ThingTemplate *> > AttackPriorityMap;
typedef std::pair<AsciiString, ObjectID> AsciiStringObjectIDPair;
typedef std::list<AsciiStringObjectIDPair> ListAsciiStringObjectID;
typedef std::list<AsciiStringObjectIDPair>::iterator ListAsciiStringObjectIDIt;

typedef std::pair<AsciiString, Coord3D> AsciiStringCoord3DPair;
typedef std::list<AsciiStringCoord3DPair> ListAsciiStringCoord3D;
typedef ListAsciiStringCoord3D::iterator ListAsciiStringCoord3DIt;

typedef std::map< AsciiString, Int > ObjectTypeCount;

typedef std::vector<Player *> VectorPlayerPtr;
typedef VectorPlayerPtr::iterator VectorPlayerPtrIt;

typedef std::vector<ObjectTypes*> AllObjectTypes;
typedef AllObjectTypes::iterator AllObjectTypesIt;

typedef std::vector<NamedReveal> VecNamedReveal;
typedef VecNamedReveal::iterator VecNamedRevealIt;

class AttackPriorityInfo : public MemoryPoolObject, public Snapshot
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE(AttackPriorityInfo, "AttackPriorityInfo")		

// friend bad for MPOs. (srj)
// ...but ScriptEngine holds a whole array of these by value, and the pool glue
// makes the destructor protected, so its own ctor/dtor cannot see it otherwise.
// The array members never go through the pool, so this grants nothing new.
friend class ScriptEngine;

public:

	AttackPriorityInfo();
	//~AttackPriorityInfo();

public:

	void setPriority(const ThingTemplate *tThing, Int priority);
	Int getPriority(const ThingTemplate *tThing) const;
	/// (G93) the most getPriority can answer for anything: the default or a listed one
	Int getHighestPriority(void) const;
	AsciiString getName(void) const {return m_name;}
#ifdef _DEBUG
	void dumpPriorityInfo(void);
#endif

	void friend_setName(const AsciiString& n) { m_name = n; }
	void friend_setDefaultPriority(Int n) { m_defaultPriority = n; }

	void reset(void);

protected:

	// sanapshot methods
	virtual void crc( Xfer *xfer );
	virtual void xfer( Xfer *xfer );
	virtual void loadPostProcess( void );

	AsciiString m_name;
	Int	m_defaultPriority;
	AttackPriorityMap *m_priorityMap;

};

class SequentialScript : public MemoryPoolObject, public Snapshot
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE(SequentialScript, "SequentialScript")		

public:

	enum { START_INSTRUCTION = -1 };
	Team *m_teamToExecOn;
	ObjectID m_objectID;
	Script *m_scriptToExecuteSequentially;
	Int m_currentInstruction;								// Which action within m_scriptToExecuteSequentially am I currently executing?
	Int m_timesToLoop;											// 0 = do once,  >0, loop till 0, <0, loop infinitely
	Int m_framesToWait;											// 0 = transition to next instruction, >0 = countdown to 0, <0 = advance on idle only
	Bool m_dontAdvanceInstruction;					// Must be set every frame by the instruction requesting the wait.
																					// so this parm tells us how many we've been idle so far.
	SequentialScript *m_nextScriptInSequence;
	/* 2026-12-13 (G51): on the first script of a queue (the one in m_sequentialScripts), the last one
		 queued behind it, or the first itself; NULL on every other one, and on a first one whose last one is not
		 known yet (just loaded).  A shortcut for appendSequentialScript only: never saved, not in the CRC, not in
		 the replay's truths; the queue itself is the same as ever. */
	SequentialScript *m_lastScriptInSequence;
	/* 2026-12-14 (G52): how many scripts this entry stands for - the same script waiting this many times one
		 after the other.  Always 1 on the first of a queue (the one that runs); behind it, appendSequentialScript
		 counts a script exactly like the waiting one at the back (every value the same, isSameWaitingScriptAs) on
		 that one instead of putting a new one behind it, and cleanupSequentialScript takes one off the count when
		 the entry comes to the front.  A waiting script is never changed before its turn, so the queue runs the same
		 scripts in the same order as one entry each; a 48-player map's computer teams queue one every frame.
		 Saved (SequentialScript version 3). */
	Int m_copies;
	/* (G188, rules generation 50) The one of the team that kept the script waiting when the team was last gone through, INVALID_ID for
		 none.  Saved (version 4). */
	ObjectID m_busyOne;

	SequentialScript();

	/// (G52) whether this one, waiting, is exactly the script appendSequentialScript would put behind it as a copy of
	/// 'source': the same object or team, script, loops, wait and hold, and still at its first instruction
	Bool isSameWaitingScriptAs( const SequentialScript *source ) const;

protected:

	// snapshot methods
	virtual void crc( Xfer *xfer );
	virtual void xfer( Xfer *xfer );
	virtual void loadPostProcess( void );

};
EMPTY_DTOR(SequentialScript)

#ifdef NOT_IN_USE
class SequentialScriptStatus : public MemoryPoolObject, public Snapshot
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE(SequentialScriptStatus, "SequentialScriptStatus")		

public:

	ObjectID m_objectID;
	AsciiString m_sequentialScriptCompleted;
	Bool m_isExecutingSequentially;

protected:

	// snapshot methods
	virtual void crc( Xfer *xfer );
	virtual void xfer( Xfer *xfer );
	virtual void loadPostProcess( void );

};
#endif

//-----------------------------------------------------------------------------
// ScriptEngine
//-----------------------------------------------------------------------------
/** Implementation for the Script Engine singleton */
//-----------------------------------------------------------------------------
class ScriptEngine : public SubsystemInterface,
										 public Snapshot
{

public:
	/* (2026-12-19, G90c) EA's tables held 256 counters and 256 flags, eight computer players' worth: each
		 side's skirmish scripts use 12 to 18 counters and 16 or 17 flags, and every human's civilian scripts 46
		 counters.  Past about fifteen computer players the tables were full, and every later name got slot 0, one
		 slot all of them shared: those players' _ATTACK_WAVE, _ESCALATION and timers were one number, and their
		 _LAUNCH_ATTACK one flag with everybody else's - so their attack waves never came, and their armies stood
		 in their bases on Rebirth Valley and the BAR maps.  A match of the G90 rules (RULES_GENERATION_G90) has
		 room for MAX_COUNTERS and MAX_FLAGS; an older one keeps EA's RETAIL_MAX_*, as its replays played. */
	enum {MAX_COUNTERS=8192, MAX_FLAGS=8192, MAX_ATTACK_PRIORITIES=256, RETAIL_MAX_COUNTERS=256, RETAIL_MAX_FLAGS=256};
	enum TFade {FADE_NONE, FADE_SUBTRACT, FADE_ADD, FADE_SATURATE, FADE_MULTIPLY};
	ScriptEngine();
	virtual ~ScriptEngine();

	virtual void init( void );		///< Init
	virtual void reset( void );		///< Reset
	virtual void update( void );	///< Update
	UnsignedInt readAhead( void );		///< (G155) what the coming update will read, read; changes nothing, and what it returns means nothing
	Bool firstConditionFails( Script *script );		///< (G162) TRUE: evaluateConditions is FALSE; FALSE: it has to be asked
	Bool mayWait( Script *script );		///< (G202) it is run once, and what it asks lasts: asked a few ticks later it hears the same
	static Bool waitsForSignal( Script *script );		///< (G204) it asks for a flag, a counter or a timer before anything else
	UnsignedInt getActionsRun( void ) const { return m_actionsRun; }		///< (G204) how many lists of actions were run; not saved
	void askAhead( void );												///< (G164) between two ticks: what the coming tick's scripts will ask of the units on the map
	void askScriptAhead( Script *script, Player *player );
	void findSlotAhead( Condition *condition );		///< (G211) the slot of the flag, counter or timer it asks after, if the name has one

	//
	// Every side's script list is walked every frame, so one expensive condition costs the logic
	// frame 30 times a second.  update() keeps the worst script of the frame (EA's own
	// SPECIAL_SCRIPT_PROFILING already does the measuring - it just had nowhere to report to before
	// the game ended) and this hands it to GameLogic's slow-frame line.
	//
	static const char *getProfileReport( void );

	//
	// True for the script actions that order a whole team somewhere.  Every one of them lands in
	// AIGroup::friend_computeGroundPath, which runs a full-map A* on the spot instead of queueing
	// it, so a skirmish lobby where several AI teams reach their move instruction on the same frame
	// pays for all of those searches at once.  The sequential-script step lets one of them through
	// per logic frame and makes the rest wait a frame; see evaluateAndProgressAllSequentialScripts.
	//
	static Bool isThrottledTeamMoveAction( Int actionType );

	void appendSequentialScript(const SequentialScript *scriptToSequence);
	void removeSequentialScript(SequentialScript *scriptToRemove);
	void notifyOfTeamDestruction(Team *teamDestroyed);
	void notifyOfObjectCreationOrDestruction(void);
	UnsignedInt getFrameObjectCountChanged(void) {return m_frameObjectCountChanged;}
	void setSequentialTimer(Object *obj, Int frameCount);
	void setSequentialTimer(Team *team, Int frameCount);
	
	void removeAllSequentialScripts(Object *obj);
	void removeAllSequentialScripts(Team *team);

	AsciiString getStats(Real *curTime, Real *script1Time, Real *script2Time);

	virtual void newMap(  );	///< reset script engine for new map
	virtual const ActionTemplate *getActionTemplate( Int ndx); ///< Get the template for a script action.
	virtual const ConditionTemplate *getConditionTemplate( Int ndx); ///< Get the template for a script Condition.
	virtual void startEndGameTimer(void); ///< Starts the end game timer after a mission is won or lost.
	Bool isGameEnding( void ) { return m_endGameTimer >= 0;	}
	virtual void startQuickEndGameTimer(void); ///< Starts the quick end game timer after a campaign is won or lost.
	virtual void startCloseWindowTimer(void); ///< Starts the timer to close windows after a mission is won or lost.
	virtual void runScript(const AsciiString& scriptName, Team *pThisTeam=NULL); ///<  Runs a script.
	virtual void runObjectScript(const AsciiString& scriptName, Object *pThisObject=NULL); ///<  Runs a script attached to this object.
	virtual Team *getTeamNamed(const AsciiString& teamName); ///<  Gets the named team.  May be null.
	virtual Player *getSkirmishEnemyPlayer(void); ///< Gets the ai's enemy Human player. May be null.
	virtual Player *getCurrentPlayer(void); ///<  Gets the player that owns the current script.  May be null.
	virtual Player *getPlayerFromAsciiString(const AsciiString& skirmishPlayerString);

	void setObjectsShouldReceiveDifficultyBonus(Bool receive) { m_objectsShouldReceiveDifficultyBonus = receive; }
	Bool getObjectsShouldReceiveDifficultyBonus() const { return m_objectsShouldReceiveDifficultyBonus; }

	void setChooseVictimAlwaysUsesNormal(Bool receive) { m_ChooseVictimAlwaysUsesNormal = receive; }
	Bool getChooseVictimAlwaysUsesNormal() const { return m_ChooseVictimAlwaysUsesNormal; }

	Bool hasShownMPLocalDefeatWindow(void);
	void markMPLocalDefeatWindowShown(void);

	// NOTE NOTE NOTE: do not store of the return value of this call (getObjectTypeList) beyond the life of the 
	// function it will be used in, as it can be deleted from under you if maintenance is performed on the object.
	virtual ObjectTypes *getObjectTypes(const AsciiString& objectTypeList);
	virtual void doObjectTypeListMaintenance(const AsciiString& objectTypeList, const AsciiString& objectType, Bool addObject);

	/// Return the trigger area with the given name
	virtual PolygonTrigger *getQualifiedTriggerAreaByName( AsciiString name );

	// For other systems to evaluate Conditions, execute Actions, etc.

	///< if pThisTeam is specified, then scripts in here can use <This Team> to mean the team this script is attached to.
	virtual Bool evaluateConditions( Script *pScript, Team *pThisTeam = NULL, Player *pPlayer=NULL );	
	virtual void friend_executeAction( ScriptAction *pActionHead, Team *pThisTeam = NULL);	///< Use this at yer peril.

	virtual Object *getUnitNamed(const AsciiString& unitName); ///< Gets the named unit. May be null.
	virtual Bool didUnitExist(const AsciiString& unitName);
	virtual void addObjectToCache( Object* pNewObject );
	virtual void removeObjectFromCache( Object* pDeadObject );
	virtual void transferObjectName( const AsciiString& unitName, Object *pNewObject );
	virtual void notifyOfObjectDestruction( Object *pDeadObject );
	virtual void notifyOfCompletedVideo( const AsciiString& completedVideo );	///< Notify the script engine that a video has completed
	virtual void notifyOfTriggeredSpecialPower( Int playerIndex, const AsciiString& completedPower, ObjectID sourceObj );
	virtual void notifyOfMidwaySpecialPower		( Int playerIndex, const AsciiString& completedPower, ObjectID sourceObj );
	virtual void notifyOfCompletedSpecialPower( Int playerIndex, const AsciiString& completedPower, ObjectID sourceObj );
	virtual void notifyOfCompletedUpgrade			( Int playerIndex, const AsciiString& upgrade,				 ObjectID sourceObj );
	virtual void notifyOfAcquiredScience				( Int playerIndex, ScienceType science );
	
	virtual void signalUIInteract(const AsciiString& hookName);	///< Notify that a UI button was pressed and some flag should go true, for one frame only.

	virtual Bool isVideoComplete( const AsciiString& completedVideo, Bool removeFromList );	///< Determine whether a video has completed
	virtual Bool isSpeechComplete( const AsciiString& completedSpeech, Bool removeFromList );	///< Determine whether a speech has completed
	virtual Bool isAudioComplete( const AsciiString& completedAudio, Bool removeFromList );	///< Determine whether a sound has completed
	virtual Bool isSpecialPowerTriggered( Int playerIndex, const AsciiString& completedPower, Bool removeFromList, ObjectID sourceObj );
	virtual Bool isSpecialPowerMidway		( Int playerIndex, const AsciiString& completedPower, Bool removeFromList, ObjectID sourceObj );
	virtual Bool isSpecialPowerComplete	( Int playerIndex, const AsciiString& completedPower, Bool removeFromList, ObjectID sourceObj );
	virtual Bool isUpgradeComplete			( Int playerIndex, const AsciiString& upgrade,				 Bool removeFromList, ObjectID sourceObj );
	virtual Bool isScienceAcquired			( Int playerIndex, ScienceType science, Bool removeFromList );

	void setToppleDirection( const AsciiString& objectName, const Coord3D *direction );
	virtual void adjustToppleDirection( Object *object, Coord2D *direction);
	virtual void adjustToppleDirection( Object *object, Coord3D *direction);
	virtual const Script *findScriptByName(const AsciiString& scriptName) {return findScript(scriptName);} ///<  Finds a script.
		
	const BreezeInfo& getBreezeInfo() const {return m_breezeInfo;}
	void turnBreezeOff(void) {m_breezeInfo.m_intensity = 0.0f;}
	
	Bool isTimeFrozenScript( void );		///< Ask whether a script has frozen time or not
	void doFreezeTime( void );
	void doUnfreezeTime( void );

	/** A script has taken the player's input away (a mission's opening cinematic, say): the logic's own
		copy of what the client's UI hears after the tick.  (G27, 2026-12-11) Saved from version 9, and
		the client given it after every load (loadPostProcess): a rewind into an intro or a cinematic, a save
		loaded there, or Take Command there leaves the player without the controls until the script gives them
		back, as the match had it.  While the scenario holds the
		controls the player's units are not his to command. */
	Bool isInputHeldByScript( void ) const { return m_inputHeldByScript; }
	void setInputHeldByScript( Bool held );
	/** (G27) FALSE after a load of a save from before version 9, which does not say whether a script held the
		input, until a script takes it or gives it back, or restoreInputHold says what it was there. */
	Bool isInputHoldKnown( void ) const { return m_inputHoldKnown; }
	/** (G27) the hold as it stood on the frame of a save from before version 9 that was just loaded - what a
		watched replay saw on that frame (QuickSaves_heldWhenWatched) - and the client given it */
	void restoreInputHold( Bool held, UnsignedInt sinceFrame );
	/// (G27) the client given the hold as it stands, when it is known (Take Command, InGameUI.cpp); FALSE when not
	Bool giveInputHoldToClient( void );
	/** 2026-12-03: the frame the script took the input away this time (0 while it is the player's).
		A Challenge is won the moment its last objective falls: the mission's script takes the controls and
		turns the camera around the ruin, and the VICTORY banner follows a few seconds later.  The run's time
		is that first moment (noteRunWin), and the match clock stands still from it.  Saved from version 9. */
	UnsignedInt getInputHeldSinceFrame( void ) const { return m_inputHeldSinceFrame; }
	/// 2026-12-03: the frame this match was won on (doVictory), 0 until then; (G27) saved from version 9
	UnsignedInt getRunWinFrame( void ) const { return m_runWinFrame; }
	void noteRunWin( UnsignedInt frame ) { m_runWinFrame = frame; }
	/** (G28, 2026-12-11) the holds that have ended in this match: the frame each was taken on (as
		getInputHeldSinceFrame says it) and the frame it gave the player the controls back - the logic's frame after the
		tick that gave them back, the first one the player acts on.  Take Command in an intro counts down to it
		("Establishing battlefield control in"), and its 0 is the very moment the units can be commanded. Saved
		from version 10, at the block's very end with its count before and after it, so a match's save says it from
		its own bytes' end (QuickSaves_holdReleaseAfter). */
	Bool getHoldRelease( UnsignedInt sinceFrame, UnsignedInt &releaseFrame ) const;
	const std::vector< std::pair< UnsignedInt, UnsignedInt > > &getHoldReleases( void ) const { return m_holdReleases; }

	/// The following functions are used to update and query the debug window
	Bool isTimeFrozenDebug( void );		///< Ask whether the debug window has requested a pause.
	Bool isTimeFast( void );		///< Ask whether the debug window has requested a fast forward.
	void forceUnfreezeTime( void );	///< Force that time becomes unfrozen temporarily.
	void AppendDebugMessage(const AsciiString& strToAdd, Bool forcePause);
	void AdjustDebugVariableData(const AsciiString& variableName, Int value, Bool forcePause);

	void clearTeamFlags(void); ///< Hack for dustin.
	void clearFlag(const AsciiString &name); ///< Hack for dustin.

	TFade getFade(void) {return m_fade;}
	Real	getFadeValue(void) {return m_curFadeValue;}
	/// G38 (2026-12-12): the fade is a map's lightning - a short add-blend flash to white - not a fade to be seen
	/// as one (a mission's whiteout); W3DStatusCircle draws it as one soft flash, and the icons and tooltips stay
	Bool	isLightningFlash(void) const;
	Real	getFadePeak(void) const {return m_minFade > m_maxFade ? m_minFade : m_maxFade;}

	AsciiString getCurrentTrackName() const { return m_currentTrackName; }
	void setCurrentTrackName(AsciiString a) { m_currentTrackName = a; }

	GameDifficulty getGlobalDifficulty( void ) const { return m_gameDifficulty; }
	void setGlobalDifficulty( GameDifficulty difficulty );

	/// Attack priority stuff.
	const AttackPriorityInfo *getDefaultAttackInfo(void);
	const AttackPriorityInfo *getAttackInfo(const AsciiString& name);
	
	const TCounter *getCounter(const AsciiString& counterName);	
	
	void createNamedMapReveal(const AsciiString& revealName, const AsciiString& waypointName, Real radiusToReveal, const AsciiString& playerName);
	void doNamedMapReveal(const AsciiString& revealName);
	void undoNamedMapReveal(const AsciiString& revealName);
	void removeNamedMapReveal(const AsciiString& revealName);

	Int getObjectCount(Int playerIndex, const AsciiString& objectTypeName) const;
	void setObjectCount(Int playerIndex, const AsciiString& objectTypeName, Int newCount);

	//Kris: Moved to public... so that I can refresh it when building abilities in script dialogs.
	void createNamedCache( void );

	///Begin VTUNE
	void setEnableVTune(Bool value);
	Bool getEnableVTune() const;
	///End VTUNE
//#if defined(_DEBUG) || defined(_INTERNAL)
	void debugVictory( void );
//#endif


	static void parseScriptAction( INI* ini );
	static void parseScriptCondition( INI* ini );

	/// 2026-11-21: put back the object-count clock the save held, once a load has finished
	void restoreObjectCountClockAfterLoad( void );
	/// 2026-11-21: the running scripts' state as lines of text, for a replay drift to set beside the true one
	void describeForReplay( std::vector< AsciiString > &lines ) const;
	/// (G51) for the profile: how many queues of sequential scripts, how many scripts in them, the longest
	void describeSequentialQueues( char *out, Int room ) const;
	/// (G52) for the profile: every queue saved into memory and loaded back into scratch copies, compared script by
	/// script with the queues, saved again and compared byte by byte; also written the old way (one entry a script,
	/// version 2) and loaded back.  Nothing of the game is changed; the result as one line.
	void testSequentialQueuesRoundTrip( char *out, Int room );

protected:

	// snapshot methods
	virtual void crc( Xfer *xfer );
	virtual void xfer( Xfer *xfer );
	virtual void loadPostProcess( void );

	void addActionTemplateInfo(Template *actionTemplate);
	void addConditionTemplateInfo(Template *conditionTemplate);

	Int allocateCounter( const AsciiString& name);
	Int allocateFlag( const AsciiString& name);
	void executeScripts( Script *pScriptHead );
	void executeScript( Script *pScript );
	Script *findScript(const AsciiString& name);
	ScriptGroup *findGroup(const AsciiString& name);
	void buildScriptNameCache( void );			///< index every script and group in TheSidesList by name
	void setSway( ScriptAction *pAction );
	void setCounter( ScriptAction *pAction );
	void addCounter( ScriptAction *pAction );
	void subCounter( ScriptAction *pAction );
	void setFade( ScriptAction *pAction );
	void setFlag( ScriptAction *pAction );
	void pauseTimer( ScriptAction *pAction );
	void restartTimer( ScriptAction *pAction );
	void setTimer( ScriptAction *pAction, Bool milisecondTimer, Bool random);
	void adjustTimer( ScriptAction *pAction, Bool milisecondTimer, Bool add);
	void enableScript( ScriptAction *pAction );
	void disableScript( ScriptAction *pAction );
	void callSubroutine( ScriptAction *pAction );
	void checkConditionsForTeamNames(Script *pScript);
	Bool evaluateCounter( Condition *pCondition );
	Bool evaluateFlag( Condition *pCondition );
	Bool evaluateTimer( Condition *pCondition );
	Bool evaluateCondition( Condition *pCondition );
	void executeActions( ScriptAction *pActionHead );

	void setPriorityThing( ScriptAction *pAction );
	void setPriorityKind( ScriptAction *pAction );
	void setPriorityDefault( ScriptAction *pAction );

	// For Object types maintenance.
	void removeObjectTypes(ObjectTypes *typesToRemove);

	void particleEditorUpdate( void );
	void updateFades( void );

	AttackPriorityInfo *findAttackInfo(const AsciiString& name, Bool addIfNotFound);

protected:
	/// Stuff to execute scripts sequentially
	typedef std::vector<SequentialScript*> VecSequentialScriptPtr;
	typedef VecSequentialScriptPtr::iterator VecSequentialScriptPtrIt;

	VecSequentialScriptPtr m_sequentialScripts;
	
	void evaluateAndProgressAllSequentialScripts( void );
	VecSequentialScriptPtrIt cleanupSequentialScript(VecSequentialScriptPtrIt it, Bool cleanDanglers);

	Bool hasUnitCompletedSequentialScript( Object *object, const AsciiString& sequentialScriptName );
	Bool hasTeamCompletedSequentialScript( Team *team, const AsciiString& sequentialScriptName );
	



protected:
	ActionTemplate		m_actionTemplates[ScriptAction::NUM_ITEMS];
	ConditionTemplate	m_conditionTemplates[Condition::NUM_ITEMS];
	TCounter					m_counters[MAX_COUNTERS];
	Int								m_numCounters;
	TFlag							m_flags[MAX_FLAGS];
	Int								m_numFlags;
	// Looking a script up by name used to walk every side's script list, and its groups' lists, on
	// every call - and a script that calls subroutines does that several times per evaluation.  The
	// lists are fixed for the life of a map, so they are indexed once and the index is thrown away
	// whenever the map is.
	typedef std::hash_map< AsciiString, Script *, rts::hash<AsciiString>, rts::equal_to<AsciiString> > ScriptNameMap;
	typedef std::hash_map< AsciiString, ScriptGroup *, rts::hash<AsciiString>, rts::equal_to<AsciiString> > ScriptGroupNameMap;
	ScriptNameMap			m_scriptsByName;
	ScriptGroupNameMap m_groupsByName;
	Bool							m_scriptNameCacheValid;
	// (G56b) The flags and the counters by name, for allocateFlag and allocateCounter, which walked the whole
	// table on every ask: the first slot of each name, as the walk found it, and a 0 for a name the full table
	// has no room for.  Made again from the tables after a reset, a new map or a save's load.
	typedef std::hash_map< AsciiString, Int, rts::hash<AsciiString>, rts::equal_to<AsciiString> > NameIndexMap;
	NameIndexMap			m_flagsByName;
	NameIndexMap			m_countersByName;
	Bool							m_flagsByNameValid;
	/** (G115v) clearTeamFlags' flags: every slot whose name is one of its eight names and a player slot's number, as
		its walks found them; worked out again after a reset or a load (m_flagsByNameValid's moments), and when the table
		or the slot count has grown since */
	std::vector<Int>	m_teamFlagIndices;
	Bool							m_teamFlagIndicesValid;
	Int								m_teamFlagIndicesNumFlags;
	Int								m_teamFlagIndicesSlots;
	Bool							m_countersByNameValid;

	AttackPriorityInfo m_attackPriorityInfo[MAX_ATTACK_PRIORITIES];
	Int								m_numAttackInfo;
	Int								m_endGameTimer;
	Int								m_closeWindowTimer;
	Team							*m_callingTeam;					///< Team that is calling script, used for THIS_TEAM
	Object						*m_callingObject;					///< Object that is calling script, used for THIS_OBJECT
	Team							*m_conditionTeam;				///< Team that is being used to evaluate conditions, used for THIS_TEAM
	Object						*m_conditionObject;				///< Unit that is being used to evaluate conditions, used for THIS_OBJECT
	VecNamedRequests	m_namedObjects;
	Bool							m_firstUpdate;			
	UnsignedInt				m_askedAheadFor;		///< (G164) the frame of the tick askAhead was last made for; 0xffffffff none.  Not saved
	Int								m_askedAheadCount;	///< (G164) logging only
	UnsignedInt				m_actionsRun;				///< (G204)
	Player						*m_currentPlayer;
	Player						*m_skirmishHumanPlayer;
	AsciiString				m_currentTrackName;

	TFade							m_fade;
	Real							m_minFade;
	Real							m_maxFade;
	Real							m_curFadeValue;
	Int								m_curFadeFrame;
	Int								m_fadeFramesIncrease;
	Int								m_fadeFramesHold;
	Int								m_fadeFramesDecrease;

	UnsignedInt				m_frameObjectCountChanged;
	UnsignedInt				m_loadedFrameObjectCountChanged;		///< the value the save held
	Bool							m_hasLoadedFrameObjectCountChanged;

	ObjectTypeCount		m_objectCounts[MAX_PLAYER_COUNT];

	/// These are three separate lists rather than one to increase speed efficiency
	ListAsciiString				m_completedVideo;
	ListAsciiStringUINT		m_testingSpeech;
	ListAsciiStringUINT		m_testingAudio;

	ListAsciiString				m_uiInteractions;
	
	ListAsciiStringObjectID	m_triggeredSpecialPowers[MAX_PLAYER_COUNT];
	ListAsciiStringObjectID	m_midwaySpecialPowers		[MAX_PLAYER_COUNT];
	ListAsciiStringObjectID	m_finishedSpecialPowers	[MAX_PLAYER_COUNT];
	ListAsciiStringObjectID	m_completedUpgrades			[MAX_PLAYER_COUNT];
	ScienceVec							m_acquiredSciences			[MAX_PLAYER_COUNT];

	ListAsciiStringCoord3D m_toppleDirections;

	VecNamedReveal		m_namedReveals;

	BreezeInfo				m_breezeInfo;
	GameDifficulty		m_gameDifficulty;

	Bool							m_freezeByScript;
	Bool							m_inputHeldByScript;
	Bool							m_inputHoldKnown;					///< (G27) see isInputHoldKnown; not saved
	UnsignedInt				m_inputHeldSinceFrame;		///< 2026-12-03: see getInputHeldSinceFrame
	UnsignedInt				m_runWinFrame;						///< 2026-12-03: see getRunWinFrame
	std::vector< std::pair< UnsignedInt, UnsignedInt > > m_holdReleases;	///< (G28) see getHoldRelease
	AllObjectTypes		m_allObjectTypeLists;
	Bool							m_objectsShouldReceiveDifficultyBonus;
	Bool							m_ChooseVictimAlwaysUsesNormal;
	
	Bool							m_shownMPLocalDefeatWindow;

#ifdef SPECIAL_SCRIPT_PROFILING
#ifdef DEBUG_LOGGING
	double						m_numFrames;
	double						m_totalUpdateTime;
	double						m_maxUpdateTime;
	double						m_curUpdateTime;
#endif
#endif

};  // end class ScriptEngine

extern ScriptEngine *TheScriptEngine;   ///< singleton definition
																				

#endif  // end __SCRIPTENGINE_H_
