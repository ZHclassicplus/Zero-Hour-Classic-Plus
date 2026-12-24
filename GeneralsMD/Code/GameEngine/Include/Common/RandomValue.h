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

// RandomValue.h
// Random number generation system
// Author: Michael S. Booth, January 1998

#pragma once

#ifndef _RANDOM_VALUE_H_
#define _RANDOM_VALUE_H_

#include "Lib/BaseType.h"

extern void InitRandom( void );
extern void InitRandom( UnsignedInt seed );
extern UnsignedInt GetGameLogicRandomSeed( void );   ///< Get the seed (used for replays)
extern UnsignedInt GetGameLogicRandomSeedCRC( void );///< Get the seed (used for CRCs)

/// the whole logic stream, for a replay's rewind checkpoint
struct GameLogicRandomState
{
	UnsignedInt seed[ 6 ];
	UnsignedInt baseSeed;
};
extern GameLogicRandomState GetGameLogicRandomState( void );
extern void SetGameLogicRandomState( const GameLogicRandomState &state );

/* 2026-11-21: where every logic random number is drawn, file and line, frame by frame.  The
	 replay's preparing pass records it; playback afterwards draws again and is held up against the
	 record, and the first draw that differs after a jump to a rewind point is written to the log with
	 the draws around it.  A draw is only bookkeeping here: the stream itself is never touched. */
enum LogicRandomTraceMode
{
	LOGIC_RANDOM_TRACE_OFF,
	LOGIC_RANDOM_TRACE_RECORD,		///< preparing: write down every draw
	LOGIC_RANDOM_TRACE_COMPARE		///< watching: hold every draw against what was written down
};
extern void SetLogicRandomTrace( LogicRandomTraceMode mode, UnsignedInt fromFrame );	///< RECORD starts the record at fromFrame
extern void ClearLogicRandomTrace( void );
extern void BeginLogicRandomTraceLoad( void );						///< a rewind point is about to be loaded
extern void EndLogicRandomTraceLoad( UnsignedInt frame );	///< it was, and the game is now at frame
extern void LogLogicRandomTraceSummary( void );

//--------------------------------------------------------------------------------------------------------------

#endif // _RANDOM_VALUE_H_
