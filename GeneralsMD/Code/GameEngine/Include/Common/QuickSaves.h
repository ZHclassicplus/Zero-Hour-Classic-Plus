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
// Added for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

// FILE: QuickSaves.h /////////////////////////////////////////////////////////////////////////////
/* 2026-12-01: the replay's quick saves, StarCraft II's way.  While a match is played, the game
	 saves itself every 30 seconds of game time (each 1,800th logic frame, the timeline's dots) and keeps
	 the saves in a file of their own beside the replay: <replay's name>.saves.  The replay file itself is
	 written exactly as before, byte for byte.  A quick save is a rewind point taken during the match: the
	 whole game written into memory on the game's thread (its objects on the helpers), the map named
	 instead of copied in (the map stays in its own file), then packed with Zstandard and written on a
	 thread of its own.  Every packed save is unpacked and compared before it is written, as the rewind
	 points' files are.

	 While a replay is watched, the same frames are checked against the saves: the watched game is saved
	 the same way at each save's frame and its game logic compared with the save's, block by block and
	 byte for byte ("QUICK SAVE CHECK" in the log).

	 The file: a header (QuickSaveFileHeader), then one entry a save, each a QuickSaveEntryHeader, its
	 posted checksums, its blocks' names, sizes and hashes, and the packed save.  An entry is written whole
	 or not at all, so a match that ends in a crash leaves every save before it readable. */
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __QUICKSAVES_H_
#define __QUICKSAVES_H_

#include "Common/AsciiString.h"
#include "Common/GameCommon.h"
#include "Common/RandomValue.h"
#include <vector>
#include <string>

/// every 30 seconds of game time, on the replay timeline's dots
enum { QUICK_SAVE_FRAMES = 30 * LOGICFRAMES_PER_SECOND };

/// a save's block, as the reader finds it: its name, its size in the save and a hash of its bytes
struct QuickSaveBlock
{
	std::string name;
	UnsignedInt size;
	UnsignedInt hash;
};

/// one save in a .saves file, as the reader finds it
struct QuickSaveEntry
{
	UnsignedInt frame;							///< the logic frame the save is of (the frame about to run)
	UnsignedInt commandOffset;			///< where in the replay file the commands of this frame and later begin
	GameLogicRandomState random;		///< the logic random stream there
	Bool exact;											///< FALSE when a path search was half done (its rest is worked out again)
	std::vector< std::pair< Int, Bool > > postedCRCs;	///< the checksums posted and not yet processed, as a playback posts them
	UnsignedInt rawSize;						///< the save's bytes
	UnsignedInt packedSize;					///< their Zstandard frame
	UnsignedInt rawHash;						///< a hash of the save's bytes
	Int64 packedAt;									///< where the packed bytes lie in the .saves file (G509: past 2 GB too)
	std::vector< QuickSaveBlock > blocks;
};

/// the .saves file beside a replay: "<replay without .rep>.saves"
AsciiString QuickSaves_pathFor( const AsciiString &replayPath );

/// Recorder: a recording began in this file, and one ended (every save written, the file closed, a line logged)
void QuickSaves_matchStarted( const AsciiString &replayPath );
void QuickSaves_matchEnded( void );
/// 2026-12-03: a recording that goes on from another (Take Command and Conquer, a load): its quick saves start
/// empty beside it, the first taken at once on the frame the game goes on from
void QuickSaves_continueRecording( const AsciiString &replayPath, UnsignedInt frame );

/** 2026-12-03: Alt+S saves the game at once into the quick save (Save\QuickSave.sav), Alt+L loads it through
	the loading screen, as Total War's keys do.  The keys only ask (MetaEvent.cpp); the save or load is made between
	two frames, where the quick saves are taken (QuickSaves_serviceKeys, GameClient::update).  A save made while the
	match is recorded keeps the replay so far beside it, and loading it goes on recording (Recorder.h). */
void QuickSaves_askKey( Bool save );
void QuickSaves_serviceKeys( void );

/** (2026-12-11; G20) The rewind in a match being played (the command bar's Rewind button): back to the latest of the
	match's saves at least 3 seconds old, loaded in place as a replay's jump loads one, and recording goes on from there into
	a new replay - the replay so far up to that save, one more go-back in the run, the match's earlier saves carried into
	its saves file.  The replay recorded so far, the part rewound over with it, is closed and kept as a match's end keeps
	it.  The button only asks; the rewind is made between two frames (QuickSaves_serviceKeys).  Only in a live, recorded
	skirmish or Challenge. */
void QuickSaves_askRewind( void );
Bool QuickSaves_rewindable( void );						///< this game can be rewound at all (the button shows)
Bool QuickSaves_rewindTarget( UnsignedInt *frame );	///< the frame a rewind now goes back to; FALSE none yet
Real QuickSaves_saveCycle( void );						///< 0 at a save, rising to 1 as the next one nears
/// (G20) Take Command and Conquer: the watched replay's saves before the frame taken on go first into the file of the
/// replay that goes on (QuickSaves_continueRecording), their offsets moved from 'commandsStart' to the new replay's
void QuickSaves_carryFrom( const AsciiString &replayPath, UnsignedInt beforeFrame, UnsignedInt commandsStart );

/// (G27, 2026-12-11) whether a script held the controls (an intro) when the watched replay stood on a save's frame,
/// and since which frame, as the watch saw it passing there: a match's save from before G27 does not say (ScriptEngine.cpp,
/// version 9), and a rewind onto one takes it from here.  FALSE when this watch has not passed that frame knowing it.
/// Kept while the game goes on after Take Command, for a rewind onto one of those saves carried into its replay.
Bool QuickSaves_heldWhenWatched( UnsignedInt frame, Bool &held, UnsignedInt &since );
/// (G28) the frame the hold taken on 'sinceFrame' gives the controls back, as the watched replay's own match saves after
/// 'afterFrame' say it (ScriptEngine.cpp, version 10); FALSE when none of them does
Bool QuickSaves_holdReleaseAfter( UnsignedInt sinceFrame, UnsignedInt afterFrame, UnsignedInt &releaseFrame );

/// GameClient::update, after the interface's update (where the rewind points are taken): while a recorded
/// match is played, the save at each dot; while a replay with saves is watched, the check at each save's frame
void QuickSaves_update( void );
/// GameEngine.cpp's pacer runs no logic tick while this says so: a watched replay waits on each save's frame
/// until the client's pass has checked it, so a burst of catch-up ticks does not run past it
Bool QuickSaves_holdsLogic( void );

/// 2026-12-02: the replay viewer opens a replay with saves at once (InGameUI.cpp): the saves of the replay being
/// watched, FALSE when it has none this build can use; a save's packed bytes as they lie in the file; and where in
/// the replay a save resumes it: the file position just past the frame number of the first command at or after
/// the save's frame, and that number (0xFFFFFFFF when no command follows)
Bool QuickSaves_forReplay( AsciiString &savesPath, std::vector< QuickSaveEntry > &out );
Bool QuickSaves_packed( const AsciiString &savesPath, const QuickSaveEntry &entry, std::vector< char > &packed );
Bool QuickSaves_resumeAt( const QuickSaveEntry &entry, Int &filePosition, UnsignedInt &nextFrame );

/// the replay menus: a replay saved under a name or copied takes its quick saves along (nothing when it has none),
/// and a replay deleted or saved over loses its own
void QuickSaves_copyAlong( const AsciiString &fromReplay, const AsciiString &toReplay );
void QuickSaves_deleteAlong( const AsciiString &replay );

/// the saves of a .saves file that fits this build: FALSE, with the reason logged, when it does not
Bool QuickSaves_read( const AsciiString &savesPath, std::vector< QuickSaveEntry > &out );
/// one save's bytes, unpacked and checked against its hash
Bool QuickSaves_unpack( const AsciiString &savesPath, const QuickSaveEntry &entry, std::vector< char > &raw );

/// 2026-12-02: GameLogic::startNewGame, a replay's game once its map is read: the teams' home heights as
/// the match had them, from its first save (nothing without saves this build can use)
void QuickSaves_applyMatchHomeHeights( void );

/// the blocks of a save, as they lie in its bytes, with a hash of each
Bool QuickSaves_blocksOf( const std::vector< char > &save, std::vector< QuickSaveBlock > &out );
/// TRUE for the blocks that hold the game logic, which a save made while watching must match byte for byte
Bool QuickSaves_isLogicBlock( const std::string &name );

/// the hash the saves use for their bytes and blocks (FNV-1a, 32 bits)
UnsignedInt QuickSaves_hash( const char *bytes, size_t count );

#endif // __QUICKSAVES_H_
