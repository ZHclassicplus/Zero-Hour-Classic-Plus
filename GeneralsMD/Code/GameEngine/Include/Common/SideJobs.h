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

// FILE: SideJobs.h ///////////////////////////////////////////////////////////////////////////////
// Desc:   (G233) the picture's second hand.  The code is in JobSystem.cpp.
////////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __SIDEJOBS_H__
#define __SIDEJOBS_H__

#include "Lib/BaseType.h"

/**
	* (G233, 2026-12-22) JobSystem's helpers share one piece of the picture's work at a time, and the main thread waits for the
	* end of it.  A task here runs beside the main thread instead: a thread of its own takes it, with a few helpers of its own
	* for what in it splits (JobSystem::parallel_for from inside the task goes to them), while the main thread draws on.  What
	* the main thread does until it calls wait() may not touch what the task touches, and the task may not touch the card.
	* (G267) Several may be started: they run one after another, in the order they were started, each waited for by its number.
	* (G280) There are two such hands, so that what a picture needs soon does not stand behind what it needs late: a task goes to
	* the one it is started on, and tasks of the two run at the same time.  (G429) Their helpers are one set: what splits in a task
	* of either has them all, the second hand's first.
	* (G456) And a third such hand, on a machine with room for it: what a picture needs in between has stood behind one or the other.
	* Started and waited for by the main thread alone.  On a small machine, or turned off, start() runs the
	* task at once: the same work, earlier.
	*/
namespace SideJobs
{
	typedef void (*TaskFunc)( void *context );
	typedef void (*JobFunc)( Int index, void *context );

	enum Hand { SECOND_HAND = 0, THIRD_HAND = 1, FOURTH_HAND = 2, HAND_COUNT = 3 };		///< a hand there is not: the last one there is does it

	void init( void );
	void shutdown( void );
	/// TRUE when a task would run beside the main thread
	Bool isReady( void );
	/// (G456) TRUE when that hand is one of its own
	Bool hasHand( Hand hand );
	/// the task begins on that hand's thread, after the ones started on it before; its number.  The name is a test run's log's.
	/// (G312) after: the number of a task on the other hand that has to be over first, 0 for none
	UnsignedInt start( TaskFunc task, void *context, Hand hand = SECOND_HAND, const char *name = "", UnsignedInt after = 0 );
	/// returns when every task started is over, helping its helpers meanwhile; at once when there is none
	void wait( void );
	/// (G267) the same for the task of that number and the ones before it on its hand
	void waitFor( UnsignedInt task );
	/// TRUE on the task's thread and its helpers
	Bool isSideThread( void );
	/// JobSystem::parallel_for's answer to a task
	void parallel_for( Int count, Int granularity, JobFunc fn, void *context );
	/// for the profile: tasks since the last call, and the microseconds the main thread waited for them
	void takeCounts( UnsignedInt &tasks, UnsignedInt &waitedMicros );
	/// (G280) a test run's log: each task by its name since the last call - how many, how long one takes, how long one was waited for
	void describeTasks( char *line, size_t bytes );

	/// (G450) a test run's: from setTraced on, when each task ran (hand 0, 1, 2) and when the main thread waited for one (hand -1), in seconds since then
	struct Traced { const char *name; Int hand; double began, ended; };
	void setTraced( Bool traced );
	Int takeTraced( Traced *into, Int room );		///< those since the last call; 0: none
}

#endif // __SIDEJOBS_H__
