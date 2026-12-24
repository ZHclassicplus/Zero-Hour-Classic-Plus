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

// FILE: PictureClock.h ///////////////////////////////////////////////////////////////////////////
// Desc:   (G297) the time a picture is made for.  The code is in GameClient.cpp.
////////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __PICTURECLOCK_H_
#define __PICTURECLOCK_H_

#include "Lib/BaseType.h"

/**
	* (G297, 2026-12-22) What moves on the screen is put where it is when its picture is begun, and is seen when the picture is
	* done: 5 ms later for most, 10 for the first one after a step of the game.  So the map under an even scroll moved in uneven
	* bits, the more so as the scroll counted whole milliseconds: 5, 5, 10 and 7 for pictures that were seen 5.2, 9.9, 5.3 and 6.6
	* apart.  Here is one clock for all that moves: a picture's beginning, in fractions, and on top how much longer than the
	* average a picture of its kind takes until it is seen.
	*/
namespace PictureClock
{
	/// AFTER_THAT: the one after the first, which has the particles' step (G296)
	enum Kind { ORDINARY = 0, AFTER_A_STEP = 1, AFTER_THAT = 2, DRAWN_AGAIN = 3, KIND_COUNT = 4 };

	/// a picture is begun, before anything that moves asks for the time
	void begin( Kind kind );
	/// it is on its way to the screen
	void shown( void );
	/// the time the picture is made for, as Clock_Ticks counts
	Int64 ticks( void );
	/// the same in milliseconds and their fractions; for differences only
	double milliseconds( void );
	/// a test run's log: the game's time the models of this picture stand at, and how far behind the ticks, in milliseconds
	void noteModels( double gameMs, double behindMs );
	/** ...and how far what moved from one picture to the next was from the time between the two on the screen, since the last call, in
		* milliseconds (the root of the squares' mean): on this clock, on one of whole milliseconds, and the models */
	void takeEvenness( Real &clock, Real &wholeMilliseconds, Real &models, UnsignedInt &pictures );
}

#endif // __PICTURECLOCK_H_
