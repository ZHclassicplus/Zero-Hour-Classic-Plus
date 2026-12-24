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
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

// FILE: JobSystem.h //////////////////////////////////////////////////////////////////////////////
// Desc:   THREADING-ROADMAP.md 3.1 - a fork-join pool, and nothing else.
////////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __JOBSYSTEM_H__
#define __JOBSYSTEM_H__

#include "Lib/BaseType.h"

/**
	* A deliberately minimal fork-join pool.  One entry point, no task dependencies, no work
	* stealing, no futures - because the only workloads on the roadmap are pure functions over an
	* array (THREADING-ROADMAP.md section 3), and everything past fork-join is code nobody has a
	* use for yet.
	*
	* Three rules the callers have to keep, all of them from section 1 of that document:
	*
	*  1. **A job must not allocate.**  Every MemoryPool in the game shares one critical section
	*     (GameMemory.cpp), so one newInstance per work item turns parallel work back into a queue.
	*     Size and allocate on the calling thread before the fork; workers only write into memory
	*     that already exists.  Violations are counted - workerAllocationCount() - rather than left
	*     to be found later as a mystery perf regression.
	*
	*  2. **A job must not touch simulation state.**  The lockstep sequence is the simulation; a
	*     draw from GameLogicRandomValue or a write an Object reads back desyncs a multiplayer game
	*     hours later with no reproducible case.
	*
	*  3. **Output order must not depend on scheduling.**  Write into a pre-sized array indexed by
	*     item, or concatenate per-job lists afterwards in item order.  Never append to one shared
	*     list from inside a job.
	*
	* The FPU control word is per-thread and resets to the CRT default on every new thread, so each
	* worker calls setFPMode() once on entry (section 1.3).
	*/
namespace JobSystem
{

	/** The body of one work item.  `index` is the item, `context` is whatever was handed to
		* parallel_for.  A plain function pointer, not a std::function: a std::function that does not
		* fit its small-object buffer allocates, and rule 1 above says jobs do not allocate. */
	typedef void (*JobFunc)( Int index, void *context );

	/** Start the pool.  `workers` is the number of *extra* threads, since the calling thread works
		* too.  0 means no pool at all - parallel_for runs inline.  A negative value, the default,
		* asks the command line: `-jobthreads <n>` if it is there, otherwise one fewer than the
		* machine has processors.
		*
		* `-jobthreads 0` is the point of that switch: it is how a threading change is measured
		* against its own single-threaded baseline in the same binary, on the same machine, without
		* a rebuild in between.
		*
		* Calling this twice without a shutdown() in between does nothing the second time. */
	void init( Int workers = -1 );

	/** Stop the pool and join every worker.  Safe to call without an init(), and safe to call
		* while another shutdown is not in flight; there is no work in flight by construction,
		* because parallel_for does not return until its fork has joined. */
	void shutdown( void );

	/** Extra threads in the pool.  0 means parallel_for runs everything inline, which is a
		* supported configuration and the one a single-core machine gets. */
	Int workerCount( void );

	/** (Multi-Core 22) Around a stretch with many forks close together - the scene's render - the
		* spinning workers keep spinning between forks instead of sleeping, so every fork in it starts on
		* awake threads.  Timing only; nests; the main thread's.  setBurstWanted(FALSE) makes both no-ops. */
	void beginBurst( void );
	void endBurst( void );
	void setBurstWanted( Bool wanted );
	/** (2026-11-25) a fork wakes one sleeping helper and the woken wake the rest (TRUE, the
		* default), or the fork wakes every one itself (FALSE, "18:0" in a replay profile).  Timing only. */
	void setWakeChainWanted( Bool wanted );
	/** (2026-11-25) The wakes made since the last call: by the forking thread, and by the helpers
		* passing the chain on.  Clears both.  The replay profile's. */
	void takeWakeCounts( unsigned long long &byFork, unsigned long long &byHelpers );
	/** (2026-11-25) A fork that went quickly when it woke the sleeping helpers is taken by the
		* forking thread and the spinning helpers alone (TRUE, the default; "19:0" in a replay profile:
		* FALSE, every fork wakes what it has chunks for).  Timing only.  takeForkPaceCounts: since the
		* last call, the forks that left the sleepers asleep and those that woke them; clears both. */
	void setShortForksAlone( Bool alone );
	/** (2026-11-25) How many workers spin through a burst and for a moment after each fork (6 by
		* default; "20:N" in a replay profile), and the pool started again with another number of workers
		* ("22:N"; only from the forking thread, between forks).  Timing only. */
	void setSpinners( Int spinners );
	/** (2026-11-25) Where the helpers run: 0 anywhere, 1 the efficiency cores only (a hybrid
		* processor), 2 anywhere but the calling thread's physical core, which keeps that thread there (the
		* core it is on if that is of the fastest kind, else one that is).  Returns the mode it took (0 when
		* the machine has no use for the one asked).  3: as 2, the other threads (the logic thread) anywhere;
		* 4: as 2, the logic thread on the main core; 5: as 3, the main thread kept on the core it is on;
		* 6 (G100): as 2, the other threads (the logic thread) on a second core of the fastest kind of their own;
		* 7 (G103): every thread anywhere, as 0, the other threads (the logic thread) on any core of the fastest kind;
		* 100 + N: as 2, the main thread on core N.  init takes 3 unless -jobplacement says otherwise;
		* "21:N" in a replay profile.  placeThisThread: a thread other than the main thread and the
		* helpers (the logic thread) put where such threads go now, if that changed since it last asked:
		* in mode 2 anywhere but the main thread's core. */
	Int setPlacement( Int mode );
	/// (G287) test runs, from the thread that forks: the ones of `way` are setPlacement's mode; the tens how far this thread's priority is
	/// above normal; the hundreds, 1: the helpers below normal, 2: above; the thousands, 1: this thread on the fastest kind of core, any of them;
	/// the ten thousands, N: N - 1 helpers that spin (0: as ever)
	void tryPlacement( Int way );
	Int getPlacement( void );
	void placeThisThread( void );
	/// (G353) Long work beside the pictures: the thread stands behind the others and keeps to the slower cores where there are enough of
	/// them - on a fast one it took half of what the main thread or the logic thread has there - or is as before again.
	void placeBesideThePictures( Bool beside );
	Int getSpinners( void );
	void restart( Int workers );
	void takeForkPaceCounts( unsigned long long &alone, unsigned long long &waking );

	/** (Multi-Core 24) While a replay profile counts: what each job function's forks cost the forking
		* thread, reported a line a function (PROFILE FORK) with its address less `base`. */
	void setForkCostsWanted( Bool wanted );
	void reportForkCosts( unsigned long long base, double pictures );
	/** (G322) Test runs only: what the main thread waits for at its forks' ends.  takeForkWaits: seconds inside forks and waiting since it
		* was asked last, FALSE when nothing is counted. */
	void setForkWaitsWanted( Bool wanted );
	Bool takeForkWaits( double &forked, double &waited );
	void reportForkWaits( double pictures );

	/** Run fn(0..count-1, context) across the pool and return when every item is done.
		*
		* `granularity` is the smallest number of consecutive items a thread claims at once.  It is
		* not a hint that can be ignored: it is how a caller says "an item is cheap, do not pay an
		* interlocked claim for each one".  Anything below 1 is read as 1.
		*
		* With count <= granularity, or with no workers, this runs the whole range inline on the
		* calling thread - the same code path, so a single-threaded machine is a supported build
		* and not an untested one. */
	void parallel_for( Int count, Int granularity, JobFunc fn, void *context );

	/** TRUE on a pool worker, FALSE on the thread that called parallel_for (and everywhere else). */
	Bool isWorkerThread( void );

	/** How many times a pool worker has allocated from a MemoryPool since the process started.
		* Rule 1 says this is zero.  It is a count rather than an assert because the Debug config
		* cannot link this tree standalone, so a _DEBUG-only check would never actually run. */
	Int workerAllocationCount( void );

	/** Called by the allocator, not by game code. */
	void noteWorkerAllocation( void );

}  // namespace JobSystem

#endif // __JOBSYSTEM_H__
