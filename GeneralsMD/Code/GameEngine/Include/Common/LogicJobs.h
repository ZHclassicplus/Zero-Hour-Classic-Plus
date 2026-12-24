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

// FILE: LogicJobs.h //////////////////////////////////////////////////////////////////////////////
// Desc:   (G54) the game logic's own fork-join pool.  The code is in JobSystem.cpp.
////////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __LOGICJOBS_H__
#define __LOGICJOBS_H__

#include "Lib/BaseType.h"

/**
	* (2026-12-14, G54) JobSystem's fork state is one global and only the main thread may fork
	* (LOGIC-THREAD.md hazard 14), while the tick runs on the logic thread beside the render.  So the
	* tick has helpers of its own: the same fork-join shape, the same claim word, and the same rules -
	*
	*  1. a job does not allocate: whatever it writes into is sized on the forking thread first;
	*  2. a job does not change simulation state: no GameLogicRandomValue, no write an Object reads back
	*     (the one exception a caller may make is a mark of its own that no simulation code reads);
	*  3. what comes out does not depend on which thread ran what: a job writes into its own item's
	*     slot, and the forking thread puts the slots together in item order afterwards.
	*
	* And one more of its own: a job runs logic code, so its thread counts as the logic thread
	* (LogicThread::t_isLogicThread).  GameLogic::getFrame and the other reads that answer the render
	* from a copy while it draws beside the tick answer a helper as they answer the tick itself.
	*
	* A fork from a helper, or with the pool off, runs inline on the calling thread: the same items in
	* the same order, so off and on give the same answer, and off is the before/after switch.
	*/
namespace LogicJobs
{
	typedef void (*JobFunc)( Int index, void *context );

	/** Start the helpers.  `workers` < 0 asks the command line (`-logicjobs <n>`), else a quarter of
		* the machine's processors less one, at most 7.  0: no helpers, every fork inline.  The replay
		* profile's "82:0" turns them off for a run and "83:N" sets the spin (ZH_REPLAY_AUTOTEST). */
	void init( Int workers = -1 );
	void shutdown( void );
	Int workerCount( void );

	/** FALSE: every fork runs inline on the forking thread.  The answer is the same either way. */
	void setEnabled( Bool enabled );
	Bool isEnabled( void );

	/** Microseconds a helper keeps looking for the next fork before it goes to sleep. */
	void setSpinMicros( Int micros );
	Int getSpinMicros( void );

	/** fn( 0..count-1, context ), `granularity` consecutive items a claim; returns when all are done. */
	void parallel_for( Int count, Int granularity, JobFunc fn, void *context );

	/** (G181) The same, and the forking thread has work of its own to do meanwhile: the helpers begin at once, it runs
		* own( ownContext ) first and then takes its share of what is left.  A fork `own` makes runs inline.  Neither may
		* read what the other writes: with no helpers `own` runs first and the items after it. */
	typedef void (*OwnFunc)( void *ownContext );
	void parallel_for_beside( Int count, Int granularity, JobFunc fn, void *context, OwnFunc own, void *ownContext );

	/** TRUE on a helper. */
	Bool isWorkerThread( void );

	/** (G81) 0 on the thread that forks (and every other thread), 1 to workerCount() on the helpers: a
		* slot of its own for whatever a job keeps per thread.  Which items a thread runs is the scheduler's,
		* so what a job leaves in its slot must not reach its answer. */
	Int threadSlot( void );

	/** (G209) TRUE while this thread, a helper or the one that forked, runs an item of a job the helpers share: others run theirs
		* at the same time, so what the tick's code keeps for one use at a time is not to be used.  Not for the forking thread's own
		* work beside a job (parallel_for_beside's `own`), nor for a job run inline: nobody is at it then but that thread. */
	Bool isInJob( void );

	/** Forks since the last call: run on the helpers, run inline, and their items. */
	void takeCounts( UnsignedInt &forks, UnsignedInt &inlineForks, UnsignedInt &items );

	/** (G56) The logic's threads before the render's when both want a processor: `-logicpriority <n>`,
		* else the replay profile's "85:N", else the default (2).  0: every thread at the normal priority
		* (as before G56); 1: the logic thread one step above normal; 2: its helpers too; 3: the logic
		* thread two steps above (highest), its helpers one.  Which thread runs first changes how soon
		* the tick's work is done, never what it does. */
	Int priorityMode( void );
	/** The calling thread put at the priority the mode gives the logic thread (logicThread TRUE) or
		* one of its helpers. */
	void raiseThisThread( Bool logicThread );
}

#endif // __LOGICJOBS_H__
