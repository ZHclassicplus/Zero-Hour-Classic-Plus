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


#pragma once

#include <list>
#include <vector>
#include "Common/MessageStream.h"
#include "GameNetwork/GameInfo.h"
#include "Common/WallClock.h"

/**
  * The ReplayGameInfo class holds information about the replay game and
	* the contents of its slot list for reconstructing multiplayer games.
	*/
class ReplayGameInfo : public GameInfo
{
private:
	GameSlot m_ReplaySlot[MAX_GAME_SLOTS];

public:
	ReplayGameInfo()
	{
		setSlotCount( MAX_GAME_SLOTS );
		for (Int i = 0; i< MAX_GAME_SLOTS; ++i)
			setSlotPointer(i, &m_ReplaySlot[i]);
	}
};

enum RecorderModeType {
	RECORDERMODETYPE_RECORD,
	RECORDERMODETYPE_PLAYBACK,
	RECORDERMODETYPE_NONE // this is a valid state to be in on the shell map, or in saved games
};

/**
  * The CRCs of a replay.  Playback recomputes the logic CRC on every interval frame and pushes
	* it here; every CRC that comes back out of the replay file is compared against the front of
	* the queue.  The two streams therefore have to line up entry for entry.
	*
	* 2026-12-02: they line up by order, not by when they come.  The computed CRC goes round the
	* message stream to the command list on the next client pass, and a catch-up pass runs up to six
	* logic frames with no client pass between them (GameEngine.cpp), so the recorded CRC of the same frame
	* can come off the replay first - every time on the pass after a jump, which runs its load's debt off
	* that way.  It then waits for its computed one (m_waitingRecorded) instead of being compared with
	* nothing, which logged "played back 00000000" and switched the check off for the rest of the replay.
	* Only the comparing waits: what the logic does with either message is what it always did.
	*/
class CRCInfo
{
public:
	CRCInfo();
	void addCRC(UnsignedInt val);
	UnsignedInt readCRC(void);

	void setLocalPlayer(UnsignedInt index) { m_localPlayer = index; }
	UnsignedInt getLocalPlayer(void) { return m_localPlayer; }

	void setSawCRCMismatch(void) { m_sawCRCMismatch = TRUE; }
	/// 2026-12-02: no computed CRC waiting for its recorded one, as between two frames of a replay played
	/// from its start (a replay resumed from its match's own save, QuickSaves.h); and no recorded one waiting either
	void clearPending(void) { m_data.clear(); m_waitingRecorded.clear(); }
	Bool sawCRCMismatch(void) { return m_sawCRCMismatch; }

	/// a recorded CRC that came off the replay before its computed one (see above), in the order they came
	void addWaitingRecorded(UnsignedInt val) { m_waitingRecorded.push_back(val); }
	Bool hasWaitingRecorded(void) const { return !m_waitingRecorded.empty(); }
	UnsignedInt takeWaitingRecorded(void) { UnsignedInt val = m_waitingRecorded.front(); m_waitingRecorded.pop_front(); return val; }
	UnsignedInt frontWaitingRecorded(void) const { return m_waitingRecorded.front(); }
	/// TRUE if the computed CRC that `recorded` is to be compared with is here: the queue's head, or while the
	/// alignment is pending and the head is not `recorded`, the one after it too (readCRCFor)
	Bool hasComputedFor(UnsignedInt recorded) const;

	/// the first recorded CRC may be frame 0's or frame 1's - see replayMayLackFirstCRC()
	void allowMissingFirstCRC(void) { m_alignment = ALIGN_PENDING; }

	/**
	 * The computed CRC to compare `recorded` with, taken off the queue.  Once only, when armed by
	 * allowMissingFirstCRC: if the queue's head is `recorded` the recording has its frame 0 CRC and
	 * nothing moves; if the next one is, the recording lacks it and the head is dropped; if neither is,
	 * the head is compared, and reported, as it is.
	 */
	UnsignedInt readCRCFor(UnsignedInt recorded);

	enum Alignment
	{
		ALIGN_NONE,							///< not a network replay: compared one for one from frame 0
		ALIGN_PENDING,					///< a network replay whose first comparison has not happened yet
		ALIGN_FROM_FRAME_0,			///< its CRCs are recorded from frame 0
		ALIGN_FRAME_0_MISSING,	///< legacy: its frame 0 CRC was never recorded, and one was dropped
		ALIGN_UNDECIDED					///< neither fitted: the first comparison was a real mismatch
	};
	Alignment getAlignment(void) const { return m_alignment; }

protected:

	Bool m_sawCRCMismatch;
	Alignment m_alignment;
	std::list<UnsignedInt> m_data;
	std::list<UnsignedInt> m_waitingRecorded;	///< recorded CRCs that came before their computed ones
	UnsignedInt m_localPlayer;
};

/**
  * TRUE if a replay recorded in this game mode may lack its frame 0 CRC.  A network game's CRCs travel
	* as commands, and a command is only sent once the network has left its pregame state, which it
	* does when the logic reaches frame 1.  Until d9eccdda (2026-09-22) that happened after frame 0's
	* CRC had been taken off the command list and deleted, so the CRC was never sent, executed or
	* recorded: every retail replay and every one recorded before then starts at frame 1.  Since then
	* Network::update notes the new frame first, so frame 0's CRC goes out and is recorded.  Playback
	* makes a frame 0 CRC either way, so for these modes CRCInfo decides at the first comparison which
	* kind of recording it has (allowMissingFirstCRC).  Games recorded off the network - solo and
	* skirmish - always have their frame 0 CRC and are compared one for one.
	*/
Bool replayMayLackFirstCRC( Int originalGameMode );

class RecorderClass : public SubsystemInterface {
public:
	RecorderClass();																	///< Constructor.
	virtual ~RecorderClass();													///< Destructor.

	void init();																			///< Initialize TheRecorder.
	void reset();																			///< Reset the state of TheRecorder.
	void update();																		///< General purpose update function.

	// Methods dealing with recording.
	void updateRecord();															///< The update function for recording.

	// Methods dealing with playback.
	void updatePlayback();														///< The update function for playing back a file.
	Bool playbackFile(AsciiString filename);					///< Starts playback of the specified file.
	Bool testVersionPlayback(AsciiString filename);   ///< Returns if the playback is a valid playback file for this version or not.
	AsciiString getCurrentReplayFilename( void );			///< valid during playback only
	UnsignedInt getPlaybackFrameDuration( void );			///< the replay's length in logic frames, from its header; 0 when not playing back

	/// Where playback stands between two logic frames: enough to pick the replay up again there after
	/// the engine has been reset under it, for a rewind to a checkpoint.
	struct PlaybackCursor
	{
		Int filePosition;
		UnsignedInt nextFrame;
		CRCInfo crcInfo;
	};
	PlaybackCursor getPlaybackCursor( void );
	/// 2026-12-01: the bytes appended so far to the replay being recorded, where the next frame's commands
	/// will begin (the quick saves note it, QuickSaves.h)
	UnsignedInt getRecordedBytes( void ) const;
	Bool hasPlaybackLeft( void ) { return m_mode == RECORDERMODETYPE_PLAYBACK && m_file != NULL; }	///< FALSE once the last command is read
	void resumePlayback( AsciiString filename, const PlaybackCursor &cursor );
	Int getPlaybackFramesPerSecond( void );						///< the logic rate the game was played at, 0 when it was not recorded
	void stopPlayback();															///< Stops playback.  Its fine to call this even if not playing back a file.
	/// 2026-12-02: Take Command: the replay being played back is put away with the game it built left standing,
	/// nothing more read from it (InGameUI.cpp).  2026-12-03: Take Command and Conquer - and the game goes on
	/// recorded, into a new replay that holds the watched one's commands up to here: "(Taken Command and Conquer)
	/// <the replay's name> <date and time>".  The replay watched is not touched.  FALSE when it could not be made
	/// (the game goes on unrecorded then, as before).
	Bool takeCommand( void );

	/** 2026-12-03: the replay so far, kept beside a save made while a match is recorded (Save\<save>.replay):
		the header's game, the commands up to the save's frame and the run's go-backs.  Loading that save goes on
		recording from it, so the replay of a loaded game plays from the match's start as any other does. */
	struct ReplaySoFar
	{
		UnsignedInt frame;							///< the frame the save stands on: the commands are every one before it
		UnsignedInt goBacks;						///< loads and Take Command and Conquers in the run so far
		Bool challenge;									///< a Challenge run: its file is named for it and timed
		AsciiString gameOptions;				///< the header's slot list
		Int localIndex, difficulty, gameMode, rankPoints, maxFPS;
		std::vector< char > commands;
	};
	void writeReplaySoFar( const AsciiString &savePath );					///< beside a save just written; nothing when not recording
	static Bool readReplaySoFar( const AsciiString &savePath, ReplaySoFar &so );
	static AsciiString replaySoFarPath( const AsciiString &savePath );
	/// after a load: recording goes on from the save's replay so far, one more go-back in the run
	Bool continueAfterLoad( const ReplaySoFar &so );
	/// (2026-12-11; G20) the live rewind (QuickSaves.h): the replay being recorded as it stood on a quick save's frame
	/// - its header's game, every command before the save's offset in the file, the run's go-backs - FALSE when it cannot
	/// be read back; and where its commands begin, past the header (a carried save's offset moves with it)
	Bool replaySoFarAt( UnsignedInt frame, UnsignedInt commandOffset, ReplaySoFar &so );
	UnsignedInt getRecordedCommandsStart( void ) const { return m_recCommandsStart; }

	/// 2026-12-03: the run being recorded was won on this frame (ScriptActions::doVictory); a Challenge's
	/// replay is named with its time when it closes
	void noteRunWin( UnsignedInt frame );
	/// 2026-12-03: the replay the last recording wrote, as the replay folder names it (".rep" included): a
	/// Challenge's own name, a taken game's - what the score screen's Save Replay copies.  Empty before any.
	AsciiString getLastRecordedFileName( void ) const { return m_lastRecordedFileName; }
	/// 2026-12-03: "12m 34.57s" for a number of logic frames (and "1h 02m 03.45s" past the hour)
	static AsciiString formatRunTime( UnsignedInt frames );
#if defined _DEBUG || defined _INTERNAL
	Bool analyzeReplay( AsciiString filename );
	Bool isAnalysisInProgress( void );
#endif

public:
	void handleCRCMessage(UnsignedInt newCRC, Int playerIndex, Bool fromPlayback);
protected:
	CRCInfo *m_crcInfo;
public:

	// read in info relating to a replay, conditionally setting up m_file for playback
	struct ReplayHeader
	{
		AsciiString filename;
		Bool forPlayback;
		UnicodeString replayName;
		WallClockTime timeVal;
		UnicodeString versionString;
		UnicodeString versionTimeString;
		UnsignedInt versionNumber;
		UnsignedInt exeCRC;
		UnsignedInt iniCRC;
		time_t startTime;
		time_t endTime;
		UnsignedInt frameDuration;
		Bool quitEarly;
		Bool desyncGame;
		Bool playerDiscons[MAX_SLOTS];
		AsciiString gameOptions;
		Int localPlayerIndex;
	};
	Bool readReplayHeader( ReplayHeader& header );

	RecorderModeType getMode();												///< Returns the current operating mode.
	/// (2026-12-01) when the replay being played back was recorded (its header's start), 0 when none is
	time_t getPlaybackStartTime( void ) const { return m_mode == RECORDERMODETYPE_PLAYBACK ? m_playbackStartTime : 0; }
	void initControls();															///< Show or Hide the Replay controls

	AsciiString getReplayDir();												///< Returns the directory that holds the replay files.
	static AsciiString getReplayArchiveDir();					///< Returns the directory that holds the archived replay files.
	AsciiString getReplayExtention();									///< Returns the file extention for replay files.
	AsciiString getLastReplayFileName();							///< Returns the filename used for the default replay.

	GameInfo *getGameInfo( void ) { return &m_gameInfo; }	///< Returns the slot list for playback game start

	Bool isMultiplayer( void );												///< is this a multiplayer game (record OR playback)?

	/** (rs1) Claude, 2026-12-04: an upgrade order's key from the replay being played, in this build's numbering.
		* The builds of 2026-12-03 made one name key more while starting (GameEngine.cpp: TheUpgradeKeyGap), so
		* every key after it, an upgrade's among them, is one higher in their replays than here. */
	Int upgradeKeyFromReplay( Int recorded ) const;

	Int getGameMode( void ) { return m_originalGameMode; }

	void logPlayerDisconnect(UnicodeString player, Int slot);
	void logCRCMismatch( void );
	void cleanUpReplayFile( void );										///< after a crash, send replay/debug info to a central repository

	void stopRecording();															///< Stop recording and close m_file.
protected:
	void startRecording(GameDifficulty diff, Int originalGameMode, Int rankPoints, Int maxFPS);					///< Start recording to m_file.
	void writeToFile(GameMessage *msg);								///< Write this GameMessage to m_file.
	void archiveReplay(const AsciiString& fileName);	///< Copy the given replay to the archive directory under a timestamped name.

	void logGameStart(AsciiString options);
	void logGameEnd( void );

	AsciiString readAsciiString();										///< Read the next string from m_file using ascii characters.
	UnicodeString readUnicodeString();								///< Read the next string from m_file using unicode characters.
	Bool openPlayback(AsciiString filename, Int &difficulty, Int &rankPoints, Int &maxFPS);	///< Open a replay and read up to its first command.
	void readNextFrame();															///< Read the next frame number to execute a command on.
	void appendNextCommand();													///< Read the next GameMessage and append it to TheCommandList.
	void writeArgument(GameMessageArgumentDataType type, const GameMessageArgumentType arg);
	void readArgument(GameMessageArgumentDataType type, GameMessage *msg);

	void cullBadCommands();														///< prevent the user from giving mouse commands that he shouldn't be able to do during playback.

	FILE *m_file;
	AsciiString m_fileName;
	Int m_currentFilePosition;
	RecorderModeType m_mode;
	AsciiString m_currentReplayFilename;							///< valid during playback only
	UnsignedInt m_playbackFrameDuration;							///< valid during playback only
	Int m_playbackFramesPerSecond;										///< valid during playback only
	time_t m_playbackStartTime;												///< (2026-12-01) when the replay being played was recorded; 0 otherwise

	ReplayGameInfo m_gameInfo;
	Bool m_wasDesync;

	/// 2026-12-03: one header for a recording's start and for a recording that goes on from another
	void writeReplayHeader( const AsciiString &slotList, Int localIndex, Int diff, Int originalGameMode, Int rankPoints, Int maxFPS );
	/// 2026-12-03: a recording that goes on from commands already made (Take Command and Conquer, a load)
	Bool continueRecording( const AsciiString &fileName, const ReplaySoFar &so );
	/// 2026-12-03: a won Challenge run's replay renamed with its time, once its file is closed
	void nameRunWithItsTime( void );
	/// 2026-12-11 G18: Keep Every Replay off - a recording in a file of its own (a Challenge run's, a taken game's)
	/// becomes the Last Replay, which the next match writes over
	void replayNotKept( void );

	// 2026-12-03: the recording's header, kept for a save to carry and a recording that goes on to write again
	AsciiString m_recGameOptions;
	Int m_recLocalIndex;
	Int m_recDifficulty;
	Int m_recGameMode;
	Int m_recRankPoints;
	Int m_recMaxFPS;
	UnsignedInt m_recCommandsStart;		///< where the commands begin, past the header
	Bool m_recChallenge;							///< a Challenge run: named with its time when won
	UnsignedInt m_runWinFrame;				///< the frame the run was won on, 0 before
	UnsignedInt m_runGoBacks;					///< loads and Take Command and Conquers in the run
	AsciiString m_lastRecordedFileName;
	// the same of the replay being played back, for Take Command and Conquer
	AsciiString m_playGameOptions;
	Int m_playLocalIndex;
	Int m_playDifficulty;
	Int m_playRankPoints;
	Int m_playMaxFPS;
	UnsignedInt m_playCommandsStart;
	UnsignedInt m_playGoBacks;				///< the header's go-backs byte (EA's never-used "quit early")
	Bool m_playKeysOneHigher;					///< (rs1) recorded by a build of 2026-12-03: its name keys past TheUpgradeKeyGap are one higher

	Bool m_doingAnalysis;

	Int m_originalGameMode; // valid in replays

	UnsignedInt m_nextFrame;												///< The Frame that the next message is to be executed on.  This can be -1.
};

extern RecorderClass *TheRecorder;
/// (rs1) Claude, 2026-12-04: GameEngine.cpp - the name key the builds of 2026-12-03 gave the colour file's check
/// while starting (every key after it one higher in their replays); 0 until the engine has started
extern Int TheUpgradeKeyGap;
RecorderClass *createRecorder();