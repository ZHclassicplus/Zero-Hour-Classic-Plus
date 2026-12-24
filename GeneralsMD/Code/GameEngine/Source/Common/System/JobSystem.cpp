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
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

// FILE: JobSystem.cpp ////////////////////////////////////////////////////////////////////////////
// Desc:   THREADING-ROADMAP.md 3.1 - a fork-join pool, and nothing else.
////////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"
#include "Common/JobSystem.h"
#include "Common/LogicJobs.h"		// (G54) the logic's own pool, at the end of this file
#include "Common/SideJobs.h"		// (G233) the picture's second hand, at the end of this file
#include "Common/LogicThread.h"
#include "Common/EarlyCommandLine.h"
#include "GameLogic/FPUControl.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string.h>		// memset (Multi-Core 24)
#include <system_error>	// std::system_error, caught below: libc++ brings it in with <thread>, libstdc++ does not
#include <thread>
#include <vector>
#if defined(_WIN32)
#include <windows.h>		// (2026-11-25) the pool's processors (JobSystem::setPlacement)
#endif
#if defined(_MSC_VER)
#include <intrin.h>		// _mm_pause, __yield (cpuRelax)
#endif
#if defined(_M_X64) || defined(_M_IX86) || defined(__x86_64__) || defined(__i386__)
#include <xmmintrin.h>	// (G54) _mm_getcsr, _mm_setcsr: the logic's helpers take the forking thread's SSE mode
#define LOGICJOBS_HAVE_CSR 1
#endif
#include <stdlib.h>			// (G54) getenv, strtoul

/*
	This pool was CreateThread, a Win32 semaphore, an auto-reset event and Interlocked* over
	`volatile LONG`.  It is the standard library now (B8), because macOS has none of those and
	because the semantics below are the whole of what the pool needs - there was never anything
	Windows-specific about a fork-join pool.

	The two wakeups are the part worth reading before changing anything.  They are not the same
	primitive, and neither of them is a bare condition_variable notify - which is how a pool like
	this usually gets broken:

	  s_workReady was CreateSemaphore(0, MAX_WORKERS), released N-at-a-time per fork.  What makes
	  it a *counting* semaphore rather than an event is that its permits are **stored**.  A worker
	  that finished the previous fork is not necessarily back at the wait yet - it is somewhere
	  between decrementing s_workersBusy and looping round - and the next fork can start before it
	  gets there.  A permit released into that gap has to still be there when the worker arrives.
	  A plain notify_all has no memory: it wakes whoever is waiting at that instant and is lost on
	  everyone else, so that worker would sleep through a fork it had been counted into,
	  s_workersBusy would never reach zero, and parallel_for would hang forever.

	  So: an integer permit count under the mutex, with the wait keyed on a predicate over it.
	  notify_all then only ever wakes threads up to re-test that predicate; the permit is the
	  state, and the state is what survives the gap.  (C++20's std::counting_semaphore is exactly
	  this and would be the one-liner, but the tree builds as C++17 - see the gameengine target's
	  CXX_STANDARD.)

	  s_allDone was CreateEvent(auto-reset), set by whichever worker decremented s_workersBusy to
	  zero, and waited on by the forking thread alone.  An auto-reset event also stores its signal:
	  if the last worker finishes before the forking thread reaches the wait, the wait returns at
	  once instead of blocking forever.  A predicate wait has that property for free, because the
	  predicate *is* the condition - s_workersBusy == 0 is already true, so the forking thread does
	  not block.  One waiter, so notify_one.

	Ordering, stated once so nobody has to derive it again:

	  - s_fn, s_context, s_count, s_grain and the reset of s_nextIndex are written by the forking
	    thread under s_lock, before the permits are published.  A worker reads them after it has
	    taken s_lock and claimed a permit.  That unlock/lock pair is what publishes them, which is
	    the role ReleaseSemaphore/WaitForSingleObject played before.
	  - s_workersBusy is a plain Int under s_lock although it was an InterlockedDecrement.  It is a
	    condition_variable predicate now, and a predicate has to be read and written under the
	    mutex the waiter holds.  Making it an atomic as well would not remove that requirement; it
	    would only make the code read as though the lock were optional.
	  - s_nextIndex is the one genuinely lock-free thing here, and the only ordering that came out
	    *weaker* than the Win32 original - see the comment inside runChunks.
*/

/*
	(Multi-Core 20) The fork-join below replaced one where every fork woke all thirty-one workers with
	notify_all and the forking thread then waited until each of them had taken the lock, found its
	permit, looked for work and checked out again - whether or not there had been any work for it.  A
	render pass forks twenty-odd times, most of them a fraction of a millisecond of work, and the
	sampler found the main thread spending 12% of every picture in that wait: the slowest of thirty-one
	sleeping threads to be scheduled, every time.  Now:

	  - A fork is a generation.  Its job (the function, the context, the count and the grain) goes in
	    one of two slots by the generation's parity, then the claim word is set to the generation and
	    index 0, then the generation is published with a sequentially consistent store, which also
	    publishes the slot and the claim to whoever reads the generation.
	  - A thread claims a chunk with a compare-exchange on the claim word that only succeeds while the
	    word still holds its generation.  So a worker that read an older generation, or read a slot
	    while the next fork was writing it, can never run anything: the slot of a generation is only
	    written again two forks later, by when the claim word holds another generation.  No index is
	    handed out twice, none is skipped, and only the fork's own items run.
	  - Each finished chunk adds its items to a count, and the fork returns when the count is the
	    fork's - the join is on the work, not on the workers.  A worker that wakes late finds nothing
	    left to claim and costs the fork nothing.
	  - A few workers spin for a short while after a fork, so the next fork, which in a render pass is
	    usually a moment away, starts on threads that are already awake.  The rest, and the spinners
	    once their time is up, sleep on the condition variable, and a fork wakes only as many of them
	    as it has chunks for beyond the forking thread and the spinners.  A sleeper's wait is keyed on
	    the generation, and the counts the fork reads to decide whom to wake are sequentially
	    consistent with it, so a worker either sees the new fork before it sleeps or is counted as
	    asleep and woken; a worker woken for nothing goes back to sleep.

	What a caller sees is unchanged: every item runs exactly once, on some thread, and parallel_for
	returns when all of them have finished, with their writes visible to it.
*/
namespace
{

	enum { MAX_WORKERS = 31 };		// nothing here scales past it, and the pool is not the bottleneck
	enum { SPINNING_WORKERS = 6 };	// how many workers spin for the next fork before they sleep (the default)
	/* (2026-11-25) ...now a number the replay profile can change ("20:N"), to weigh the spinners'
		 help to the forks against what they cost the main thread: on a machine whose cores share their
		 clocks and their caches, every busy helper is a little less of both for it.  Measured on the
		 PatriotsSWG profile (32 processors): with every thread anywhere, 2 spinning 10.93 ms a picture, 4
		 10.37, 8 10.60, 12 11.02; with the main thread on a core of its own (DEFAULT_PLACEMENT), 4 9.81 to
		 9.89, 6 9.70, 8 9.79.  So 6, which was 8. */
	std::atomic<Int>	s_spinningWorkers( SPINNING_WORKERS );

	/* (2026-11-25) Where the threads run (JobSystem::setPlacement): the mode taken, and for the
		 threads other than the main one (the logic thread) the processors they may use, with a count that
		 moves when they change, so such a thread asks for them again (JobSystem::placeThisThread). */
	/* (2026-11-25) 3: the main thread on the core Windows ranks fastest (a performance core of its
		 highest scheduling class: two of the eight on this machine), the helpers off it, the logic thread
		 anywhere.  Measured on the PatriotsSWG profile, ms a picture: every thread anywhere 10.04; 3 9.89;
		 the same placement with the core kept as found 9.81; with the logic thread kept off the main core
		 too (2) 9.86, but its ticks then started 0.13 ms after they were handed over against 0.04; with the
		 logic thread on the main core beside the main thread (4) 12.08.
		 (2026-12-03) Back to 0, every thread anywhere.  Kept to one core, the main thread waited for that
		 core whenever something else of the machine's ran there: a 13-player match on Rebirth Valley, and
		 its replay, stopped for 100 to 330 ms about every two seconds.  The SLOW PICTURE lines put each stop in
		 the frame wait at the top of the picture, past its 100 ms limit with no time-out and no cycles spent - the
		 wait was over, the thread ready and not let run - and the sampler, which may run anywhere, never missed
		 a sample.  The same replay with every thread anywhere: no picture over 20 ms (330 before), 8.27 ms a
		 picture against 9.34.  -jobplacement 3 still puts the main thread on a core of its own. */
	enum { DEFAULT_PLACEMENT = 0 };
	Int													s_placement = 0;
	std::atomic<unsigned long long>		s_otherThreadsMask( 0 );
	std::atomic<unsigned>							s_placementGeneration( 0 );
	thread_local unsigned							t_placementSeen = 0;
	const double SPIN_SECONDS = 0.0002;	// and for how long

	/** Taken only to sleep, to wake sleepers, and to report a worker gone; never while a job runs. */
	std::mutex								s_lock;
	std::condition_variable		s_workReadyCv;			// predicate: s_generation != the sleeper's last || s_quitting
	std::condition_variable		s_workerExitedCv;		// predicate: s_workersExited >= s_numWorkers

	Int		s_workersExited = 0;		// workers that have left workerMain for good, under s_lock
	std::atomic<bool>	s_quitting( false );
	std::atomic<Int>	s_sleepers( 0 );	// workers in, or on their way into, the wait
	std::atomic<Int>	s_spinners( 0 );	// workers spinning for the next fork
	std::atomic<Int>	s_burst( 0 );		// (Multi-Core 22) inside beginBurst/endBurst: the spinners do not sleep

	Bool	s_burstWanted = TRUE;			// "11:0" in a replay profile: no bursts (JobSystem::setBurstWanted)

	/* (2026-11-25, the 64 player version) The wake chain.  A fork that wanted helpers beyond the
		 spinners woke them itself, notify_all or a notify_one each, and the sampler found the main thread
		 spending 4.4% of every picture inside those calls (_Cnd_broadcast, _Cnd_signal): each wake is a
		 trip into the kernel for the thread that makes it.  Now the fork wakes one sleeper and leaves the
		 rest of the count here; every worker that wakes into the fork takes up to two from it and wakes
		 that many more before it starts on the chunks, so the wakes are made by the helpers, side by side,
		 and the main thread is back on its own chunks at once.  Timing only: which thread runs a chunk was
		 never fixed, and every item still runs exactly once.  "18:0" in a replay profile: the old way. */
	std::atomic<Int>	s_wakeChain( 0 );
	Bool	s_wakeChainWanted = TRUE;
	unsigned long long	s_forkWakes = 0;								///< wakes the forking thread made (it is the only one)
	std::atomic<unsigned long long>	s_helperWakes( 0 );	///< wakes the helpers made (wakeMore)

	/* (2026-11-25) Short forks leave the sleepers asleep.  The render's forks come a dozen and
		 more a picture, and many are over in a few dozen microseconds - about as long as a sleeping
		 thread takes to be scheduled.  Such a fork woke every sleeper it had chunks for, and they came in
		 as it ended: their wakes cost the helpers that made them, and a late one that took the last chunk
		 held the fork open for it.  So each job function keeps how long its fork took when it woke the
		 sleepers, and while that is under SHORT_FORK_MICROS the forking thread and the spinners take the
		 fork alone; every SHORT_FORK_REMEASURE-th time it wakes them again, to see whether the work has
		 grown.  Only the main thread forks, so the table is its own.  Timing only: every item still runs
		 exactly once, on some thread.  "19:0" in a replay profile: every fork wakes what it has chunks for. */
	struct ForkPace
	{
		JobSystem::JobFunc	fn;
		float								fullMicros;			///< the fork's time when it woke the sleepers, 0 before the first
		unsigned						untilMeasure;		///< forks left alone before the next one wakes them again
	};
	enum { FORK_PACE_SLOTS = 64, SHORT_FORK_REMEASURE = 32 };
	const float SHORT_FORK_MICROS = 50.0f;
	ForkPace	s_forkPace[ FORK_PACE_SLOTS ];
	Bool			s_shortForksAlone = TRUE;
	unsigned long long	s_forksAlone = 0;				///< forks that left the sleepers asleep (the profile's count)
	unsigned long long	s_forksWaking = 0;			///< forks that woke them

	ForkPace *forkPaceOf( JobSystem::JobFunc fn )
	{
		const size_t hash = ( (size_t)fn >> 4 ) * 2654435761u;
		for( Int probe = 0; probe < FORK_PACE_SLOTS; ++probe )
		{
			ForkPace &pace = s_forkPace[ ( hash + (size_t)probe ) % FORK_PACE_SLOTS ];
			if( pace.fn == fn )
				return &pace;
			if( pace.fn == NULL )
			{
				pace.fn = fn;
				pace.fullMicros = 0.0f;
				pace.untilMeasure = 0;
				return &pace;
			}
		}
		return NULL;	// a full table: that function's forks wake as they always did
	}
	std::thread		s_threads[ MAX_WORKERS ];
	Int						s_numWorkers = 0;
	Bool					s_running = FALSE;

	/** A fork's job, in the slot of its generation's parity (see above).  Atomics, read relaxed: a
		* late reader may see the next fork's values in them, and the claim word keeps it from using them. */
	struct ForkSlot
	{
		std::atomic<JobSystem::JobFunc>	fn;
		std::atomic<void *>							context;
		std::atomic<Int>								count;
		std::atomic<Int>								grain;
	};
	ForkSlot												s_forks[ 2 ];
	std::atomic<UnsignedInt>				s_generation( 0 );
	std::atomic<unsigned long long>	s_claim( 0 );			// the generation << 32 | the next index
	std::atomic<Int>								s_itemsDone( 0 );	// the current fork's finished items

	/* (Multi-Core 24) What the forks cost the forking thread, by job function, while a replay profile
		 counts (JobSystem::setForkCostsWanted): how many, how many items, the time inside parallel_for, and
		 of it the time spent waiting for the helpers' last chunks after this thread found none left.
		 Written only by the forking thread; read when the profile reports. */
	struct ForkCost
	{
		JobSystem::JobFunc	fn;
		unsigned long long	calls;
		unsigned long long	items;
		unsigned long long	chunks;
		double				seconds;
		double				waitSeconds;
		double				workSeconds;	///< (2026-11-25) every thread's time inside the fork's items
	};
	/* (2026-11-25) The current fork's items' time on every thread, in nanoseconds, while the profile
		 counts: what a job costs the machine, not only the forking thread.  A helper's work is not free for
		 the main thread - the cores share clocks and caches - so this is what a cheaper job saves. */
	std::atomic<unsigned long long>	s_forkWorkNanos( 0 );
	enum { FORK_COST_SLOTS = 64 };
	ForkCost	s_forkCosts[ FORK_COST_SLOTS ];
	Bool		s_forkCostsWanted = FALSE;

	void noteForkCost( JobSystem::JobFunc fn, Int count, Int chunks, double seconds, double waitSeconds, double workSeconds )
	{
		const size_t hash = ( (size_t)fn >> 4 ) * 2654435761u;
		for( Int probe = 0; probe < FORK_COST_SLOTS; ++probe )
		{
			ForkCost &cost = s_forkCosts[ ( hash + (size_t)probe ) % FORK_COST_SLOTS ];
			if( cost.fn != fn && cost.fn != NULL )
				continue;
			cost.fn = fn;
			++cost.calls;
			cost.items += (unsigned long long)count;
			cost.chunks += (unsigned long long)chunks;
			cost.seconds += seconds;
			cost.waitSeconds += waitSeconds;
			cost.workSeconds += workSeconds;
			return;
		}
	}

	/* (G322) Test runs only ("900017:1"): what holds the main thread's forks open.  Late in a big match every sixth picture takes 7.5 ms
		 where the others take 4.4, and it is the steps with forks in them that grow.  Each thread notes the chunk it ran last - from when to
		 when, on which processors, and how much of that time it was let run - and when the main thread had to wait after the last chunk was
		 claimed, the chunk that came home last tells why: claimed late, its thread put aside by the system, or slow. */
	struct alignas( 64 ) RunChunk
	{
		long long						began, ended;			// nanoseconds of the steady clock
		unsigned long long	cycles;						// of the thread, between the two
		UnsignedInt					generation;
		Int									from, to;					// processors
	};
	RunChunk						s_runChunks[ MAX_WORKERS + 1 ];			// [0] the forking thread's
	thread_local Int		t_poolSlot = 0;
	Bool								s_lateWanted = FALSE;
	enum LateCause { LATE_CLAIMED, LATE_PUT_ASIDE, LATE_SLOW_CORE, LATE_FAST_CORE, LATE_CAUSES };
	struct LateFork
	{
		JobSystem::JobFunc	fn;
		UnsignedInt					forks;
		double							seconds, waited;		// inside the fork, and of it after the last chunk was claimed
		UnsignedInt					late[ LATE_CAUSES ];
		double							lateSeconds[ LATE_CAUSES ], chunkSeconds[ LATE_CAUSES ];
	};
	enum { LATE_FORK_SLOTS = 64 };
	LateFork						s_lateForks[ LATE_FORK_SLOTS ];
	double							s_lateWaited = 0.0;			///< since JobSystem::takeForkWaits asked last
	double							s_lateForked = 0.0;

	inline long long lateNow( void )
	{
		return std::chrono::duration_cast< std::chrono::nanoseconds >( std::chrono::steady_clock::now().time_since_epoch() ).count();
	}

	inline unsigned long long lateCycles( void )
	{
	#if defined(_WIN32)
		ULONG64 cycles = 0;
		QueryThreadCycleTime( GetCurrentThread(), &cycles );
		return cycles;
	#else
		return 0;
	#endif
	}

	inline Int lateProcessor( void )
	{
	#if defined(_WIN32)
		return (Int)GetCurrentProcessorNumber();
	#else
		return 0;
	#endif
	}

	/// the fork is over: how long the main thread waited for its last chunk, and why
	void noteLateFork( JobSystem::JobFunc fn, UnsignedInt generation, long long forked, long long ranOut, long long joined )
	{
		s_lateForked += ( joined - forked ) * 1e-9;
		s_lateWaited += ( joined - ranOut ) * 1e-9;
		LateFork *late = NULL;
		const size_t hash = ( (size_t)fn >> 4 ) * 2654435761u;
		for( Int probe = 0; probe < LATE_FORK_SLOTS && late == NULL; ++probe )
		{
			LateFork &slot = s_lateForks[ ( hash + (size_t)probe ) % LATE_FORK_SLOTS ];
			if( slot.fn == fn || slot.fn == NULL )
				late = &slot;
		}
		if( late == NULL )
			return;
		late->fn = fn;
		++late->forks;
		late->seconds += ( joined - forked ) * 1e-9;
		late->waited += ( joined - ranOut ) * 1e-9;
		if( joined - ranOut < 50000 )
			return;
		const RunChunk *last = NULL;
		for( Int i = 1; i <= s_numWorkers; ++i )
			if( s_runChunks[ i ].generation == generation && ( last == NULL || s_runChunks[ i ].ended > last->ended ) )
				last = &s_runChunks[ i ];
		if( last == NULL )
			return;
		const double took = (double)( last->ended - last->began );
		const double let = took > 0.0 ? last->cycles / took : 0.0;		// about 2.4 where the thread ran all the time
		const LateCause cause = last->began > ranOut - 20000 ? LATE_CLAIMED : let < 1.7 ? LATE_PUT_ASIDE : last->from >= 16 ? LATE_SLOW_CORE : LATE_FAST_CORE;
		++late->late[ cause ];
		late->lateSeconds[ cause ] += ( joined - ranOut ) * 1e-9;
		late->chunkSeconds[ cause ] += took * 1e-9;
	}

	// Per-thread, so the allocator can tell whose hand is in the pool without a lock of its own.
	thread_local Bool		s_isWorker = FALSE;
	std::atomic<Int>		s_workerAllocations( 0 );

	inline void cpuRelax( void )
	{
	#if defined(_MSC_VER) && (defined(_M_X64) || defined(_M_IX86))
		_mm_pause();
	#elif defined(_MSC_VER) && defined(_M_ARM64)
		__yield();
	#elif defined(__x86_64__) || defined(__i386__)
		__builtin_ia32_pause();
	#elif defined(__aarch64__)
		__asm__ __volatile__( "yield" );
	#endif
	}

	/** (the wake chain) Up to two more sleepers for the fork this worker is in, out of what the fork left
		* in s_wakeChain.  Called by a worker before each chunk it claims (runChunks), so the wakes go out
		* as early as they can - and a spinner that saw the fork before the fork had put its count there
		* still passes them on at its next chunk.  A wake that finds nobody asleep costs only the call. */
	void wakeMore( void )
	{
		Int woken = 0;
		Int left = s_wakeChain.load( std::memory_order_seq_cst );
		while( woken < 2 && left > 0 )
		{
			if( !s_wakeChain.compare_exchange_weak( left, left - 1, std::memory_order_seq_cst ) )
				continue;
			++woken;
			left = left - 1;
		}
		if( woken == 0 )
			return;
		// as the fork does: taken and let go, so a worker on its way into the wait is in it now
		{
			std::lock_guard<std::mutex> lock( s_lock );
		}
		for( Int i = 0; i < woken; ++i )
			s_workReadyCv.notify_one();
		s_helperWakes.fetch_add( (unsigned long long)woken, std::memory_order_relaxed );
	}

	/** Claim chunks of generation `generation` until there are none left, or until the claim word
		* belongs to another fork.  Every thread in the fork runs this, the forking one included - a
		* pool of N-1 workers plus the caller is N threads of work. */
	void runChunks( UnsignedInt generation, Bool passWakes )
	{
		const ForkSlot &slot = s_forks[ generation & 1 ];
		const JobSystem::JobFunc fn = slot.fn.load( std::memory_order_relaxed );
		void *const context = slot.context.load( std::memory_order_relaxed );
		const Int count = slot.count.load( std::memory_order_relaxed );
		const Int grain = slot.grain.load( std::memory_order_relaxed );

		unsigned long long claim = s_claim.load( std::memory_order_acquire );
		for( ;; )
		{
			if( (UnsignedInt)( claim >> 32 ) != generation )
				return;
			const Int start = (Int)(UnsignedInt)( claim & 0xffffffffull );
			if( start >= count )
				return;
			// A failed exchange reloads the word, and the loop asks again whose it is.
			if( !s_claim.compare_exchange_weak( claim, claim + (unsigned long long)grain,
					std::memory_order_acq_rel, std::memory_order_acquire ) )
				continue;
			if( passWakes && s_wakeChain.load( std::memory_order_relaxed ) > 0 )
				wakeMore();

			Int end = start + grain;
			if( end > count )
				end = count;
			if( s_forkCostsWanted )
			{
				const std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
				for( Int i = start; i < end; ++i )
					fn( i, context );
				s_forkWorkNanos.fetch_add( (unsigned long long)std::chrono::duration_cast< std::chrono::nanoseconds >(
					std::chrono::steady_clock::now() - began ).count(), std::memory_order_relaxed );
			}
			else if( s_lateWanted )
			{
				RunChunk &mine = s_runChunks[ t_poolSlot ];
				mine.generation = generation;
				mine.from = lateProcessor();
				const unsigned long long cycles = lateCycles();
				mine.began = lateNow();
				for( Int i = start; i < end; ++i )
					fn( i, context );
				mine.ended = lateNow();
				mine.cycles = lateCycles() - cycles;
				mine.to = lateProcessor();
			}
			else
			{
				for( Int i = start; i < end; ++i )
					fn( i, context );
			}
			// release: the items' writes go with the count the join reads
			s_itemsDone.fetch_add( end - start, std::memory_order_release );
			claim = s_claim.load( std::memory_order_acquire );
		}
	}

	void workerMain( Int index )
	{
		s_isWorker = TRUE;
		t_poolSlot = index + 1;

		/* The FPU control word is per-thread and a new thread starts on the CRT default, not on
			 what setFPMode() left on the main thread.  A job that computes a float with a different
			 precision or rounding mode than the rest of the game is the kind of bug that shows up as
			 a rare visual difference and never as a crash, so this is not optional even for work
			 that never touches the simulation. */
		setFPMode();

		UnsignedInt seen = s_generation.load( std::memory_order_seq_cst );
		for( ;; )
		{
			const Bool spinner = index < s_spinningWorkers.load( std::memory_order_relaxed );
			UnsignedInt generation = s_generation.load( std::memory_order_seq_cst );
			if( generation == seen && spinner && !s_quitting.load( std::memory_order_relaxed ) )
			{
				s_spinners.fetch_add( 1, std::memory_order_seq_cst );
				const std::chrono::steady_clock::time_point until = std::chrono::steady_clock::now()
					+ std::chrono::duration_cast< std::chrono::steady_clock::duration >( std::chrono::duration< double >( SPIN_SECONDS ) );
				for( UnsignedInt spins = 1; ; ++spins )
				{
					cpuRelax();
					generation = s_generation.load( std::memory_order_seq_cst );
					if( generation != seen || s_quitting.load( std::memory_order_relaxed ) )
						break;
					if( ( spins & 63 ) == 0 && s_burst.load( std::memory_order_relaxed ) == 0
							&& std::chrono::steady_clock::now() >= until )
						break;
					// a machine with fewer processors than threads that are awake: whoever holds a chunk, or the main thread itself, may be
					// standing in line behind this one, which only waits - for a whole time slice, 15 ms and more
					if( ( spins & 255 ) == 0 )
						std::this_thread::yield();
				}
				s_spinners.fetch_sub( 1, std::memory_order_seq_cst );
			}
			if( generation == seen && !s_quitting.load( std::memory_order_relaxed ) )
			{
				std::unique_lock<std::mutex> lock( s_lock );
				s_sleepers.fetch_add( 1, std::memory_order_seq_cst );
				s_workReadyCv.wait( lock, [ seen, spinner ]{
					return s_generation.load( std::memory_order_seq_cst ) != seen || s_quitting.load( std::memory_order_seq_cst )
						|| ( spinner && s_burst.load( std::memory_order_seq_cst ) > 0 ); } );
				s_sleepers.fetch_sub( 1, std::memory_order_seq_cst );
				generation = s_generation.load( std::memory_order_seq_cst );
			}
			if( s_quitting.load( std::memory_order_seq_cst ) )
				break;
			if( generation == seen )
				continue;
			seen = generation;
			runChunks( generation, TRUE );
		}

		{
			std::lock_guard<std::mutex> lock( s_lock );
			++s_workersExited;
		}
		s_workerExitedCv.notify_one();
	}

}  // anonymous namespace

//-------------------------------------------------------------------------------------------------
#if defined(_WIN32)
static BYTE efficiencyClassOf( const PROCESSOR_RELATIONSHIP &core );		// below, with setPlacement
#endif

/** The processors this process may run on.  WinMain keeps the game to the cores round the largest cache where a processor has two sizes
	* of it (pinToLargestL3: 16 of a 7950X3D's 32), a tool may keep it to fewer, and hardware_concurrency() counts the whole machine all the same. */
static Int usableProcessors( void )
{
	Int count = (Int)std::thread::hardware_concurrency();
#if defined(_WIN32)
	DWORD_PTR process = 0, system = 0;
	if( GetProcessAffinityMask( GetCurrentProcess(), &process, &system ) && process != 0 )
	{
		Int allowed = 0;
		for( DWORD_PTR left = process; left != 0; left &= left - 1 )
			++allowed;
		if( allowed < count )
			count = allowed;
	}
#endif
	return count;
}

void JobSystem::init( Int workers )
{
	if( s_running )
		return;

	if( workers < 0 )
	{
		/* -jobthreads <n>, read here rather than from CommandLine.cpp's table because the pool is
			 started before that table runs and because 0 has to be reachable - which is the whole
			 point: it is the single-threaded baseline to measure a threading change against. */
		char value[ 32 ];
		if( findEarlyCommandLineValue( L"-jobthreads", value, sizeof(value) ) )
		{
			workers = atoi( value );
		}
		else
		{
			/* The forking thread works too, so the pool wants one fewer than the machine has.
				 hardware_concurrency() is allowed to answer 0 when it cannot tell, which lands on -1
				 and is clamped to no pool below - the supported single-threaded configuration. */
			workers = usableProcessors() - 1;
		}
	}
	if( workers > MAX_WORKERS )
		workers = MAX_WORKERS;
	if( workers < 0 )
		workers = 0;

	/* There is no "could not create the sync objects" path any more.  The Win32 version had to
		 cope with CreateSemaphore or CreateEvent failing and fall back to running inline; a mutex
		 and a condition variable with static storage duration cannot fail to exist, so that branch
		 is gone rather than ported. */
	{
		std::lock_guard<std::mutex> lock( s_lock );
		s_quitting.store( false, std::memory_order_seq_cst );
		s_workersExited = 0;
	}
	s_sleepers.store( 0, std::memory_order_seq_cst );
	s_spinners.store( 0, std::memory_order_seq_cst );
	s_numWorkers = 0;

	for( Int i = 0; i < workers; ++i )
	{
		try
		{
			s_threads[ i ] = std::thread( workerMain, i );
		}
		catch( const std::system_error & )
		{
			break;						// take what we got; the pool is allowed to be smaller than asked for
		}
		++s_numWorkers;
	}

	s_running = TRUE;
	DEBUG_LOG(("JobSystem: %d worker threads\n", s_numWorkers));

	/* (2026-11-25) Where the threads run: every thread anywhere (setPlacement 0, see DEFAULT_PLACEMENT,
		 which was 3 until 2026-12-03: the main thread on a core of its own, chosen by Windows' ranking of its
		 cores, the helpers on the rest, the logic thread anywhere).  -jobplacement 3 puts the main thread on its
		 own core again, 1 the helpers on the efficiency cores, 2 keeps the logic thread off the main core as well.  Where a thread runs changes how soon its work is
		 done, never what it does. */
	{
		Int placement = DEFAULT_PLACEMENT;
		char value[ 32 ];
		if( findEarlyCommandLineValue( L"-jobplacement", value, sizeof(value) ) )
			placement = atoi( value );
		setPlacement( placement );
	}
#if defined(_WIN32)
	/* (G291) The thread that draws goes first.  With the helpers and the tick's own there are forty threads for thirty-two processors,
		 and the main thread stood in line behind them after each wait: by turns, in a match of 64 late on, a picture of 7 ms took 0.8 ms
		 less above normal and 0.9 less at the highest a normal program's thread can have. */
	SetThreadPriority( GetCurrentThread(), THREAD_PRIORITY_HIGHEST );
	{
		/* (G100) Logging only: the machine's cores, each as its processors' mask and its efficiency class (the
			 fastest kind the highest), whatever the placement - for reading PROFILE THREADS against. */
		DWORD length = 0;
		GetLogicalProcessorInformationEx( RelationProcessorCore, NULL, &length );
		std::vector< char > buffer( length > 0 ? length : 1 );
		if( length > 0 && GetLogicalProcessorInformationEx( RelationProcessorCore,
				(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)&buffer[ 0 ], &length ) )
		{
			char line[ 1024 ];
			Int at = 0, cores = 0;
			line[ 0 ] = 0;
			for( DWORD offset = 0; offset < length; )
			{
				const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *info = (const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *)&buffer[ offset ];
				if( info->Relationship == RelationProcessorCore && info->Processor.GroupCount >= 1 && at < (Int)sizeof( line ) - 32 )
				{
					at += snprintf( line + at, sizeof( line ) - at, " %llx:%u",
						(unsigned long long)info->Processor.GroupMask[ 0 ].Mask, (unsigned)efficiencyClassOf( info->Processor ) );
					++cores;
				}
				offset += info->Size;
			}
			DEBUG_LOG(( "JobSystem: the cores (processors:efficiency class), %d of them:%s\n", cores, line ));
		}
	}
#endif
}

//-------------------------------------------------------------------------------------------------
void JobSystem::shutdown( void )
{
	if( !s_running )
		return;

	/* There is never work in flight here: parallel_for does not return until its fork has joined,
		 so by the time anything can call this every worker is parked on s_workReadyCv, or on its
		 way back to it with no permit waiting to be taken. */
	{
		std::lock_guard<std::mutex> lock( s_lock );
		s_quitting.store( true, std::memory_order_seq_cst );
	}
	s_workReadyCv.notify_all();

	/* Bounded, not an unconditional join().  This runs on the way out of a process that may be
		 quitting from anywhere, and a worker that somehow never wakes must not be able to hang the
		 exit - the Win32 version waited 5000ms per handle and leaked the handle on a timeout.
		 std::thread has no timed join, so the wait is on the workers' own exit count instead and
		 any that miss it are detached, which is the same trade: a leaked thread rather than a hang.

		 It should be unreachable.  A worker's only blocking point is s_workReadyCv, it is woken
		 above, and there is no work in flight by construction - so reaching this timeout means a
		 bug in this file rather than a slow machine. */
	Bool allOut = TRUE;
	{
		std::unique_lock<std::mutex> lock( s_lock );
		allOut = s_workerExitedCv.wait_for( lock, std::chrono::seconds( 5 ),
																				[]{ return s_workersExited >= s_numWorkers; } );
	}

	for( Int i = 0; i < s_numWorkers; ++i )
	{
		if( !s_threads[ i ].joinable() )
			continue;

		if( allOut )
		{
			s_threads[ i ].join();				// already out of workerMain, so this returns at once
		}
		else
		{
			DEBUG_LOG(("JobSystem: worker %d did not exit, detaching it\n", i));
			s_threads[ i ].detach();
		}
		s_threads[ i ] = std::thread();
	}
	s_numWorkers = 0;

	/* s_lock and the condition variables are not destroyed here, unlike the Win32 handles, which
		 shutdown() used to CloseHandle out from under anything still waiting on them.  A detached
		 worker stays parked on a live object until static destruction now, which narrows that
		 window rather than opening a new one. */
	s_running = FALSE;
}

//-------------------------------------------------------------------------------------------------
Int JobSystem::workerCount( void )
{
	return s_numWorkers;
}

//-------------------------------------------------------------------------------------------------
/** (Multi-Core 22) A stretch of the main thread with many forks close together (the scene's render):
	* until the matching endBurst the spinning workers spin on between forks instead of going to sleep
	* after SPIN_SECONDS, so each fork starts on threads that are already awake.  Only the forks' timing
	* changes: what runs, and where its results go, is parallel_for's as ever.  Nests; the main thread's. */
void JobSystem::beginBurst( void )
{
	if( s_burstWanted && s_numWorkers > 0 && s_burst.fetch_add( 1, std::memory_order_seq_cst ) == 0
			&& s_sleepers.load( std::memory_order_seq_cst ) > 0 )
	{
		{
			std::lock_guard<std::mutex> lock( s_lock );
		}
		s_workReadyCv.notify_all();		// the spinners among the sleepers wake to spin; the rest go back
	}
}

//-------------------------------------------------------------------------------------------------
void JobSystem::setBurstWanted( Bool wanted )
{
	s_burstWanted = wanted;
}

//-------------------------------------------------------------------------------------------------
void JobSystem::setWakeChainWanted( Bool wanted )
{
	s_wakeChainWanted = wanted;
}

//-------------------------------------------------------------------------------------------------
void JobSystem::takeWakeCounts( unsigned long long &byFork, unsigned long long &byHelpers )
{
	byFork = s_forkWakes;
	byHelpers = s_helperWakes.load( std::memory_order_relaxed );
	s_forkWakes = 0;
	s_helperWakes.store( 0, std::memory_order_relaxed );
}

//-------------------------------------------------------------------------------------------------
void JobSystem::setShortForksAlone( Bool alone )
{
	s_shortForksAlone = alone;
}

//-------------------------------------------------------------------------------------------------
void JobSystem::setSpinners( Int spinners )
{
	if( spinners < 0 )
		spinners = 0;
	if( spinners > MAX_WORKERS )
		spinners = MAX_WORKERS;
	s_spinningWorkers.store( spinners, std::memory_order_relaxed );
}

//-------------------------------------------------------------------------------------------------
Int JobSystem::getSpinners( void )
{
	return s_spinningWorkers.load( std::memory_order_relaxed );
}

//-------------------------------------------------------------------------------------------------
/* (2026-11-25) Where the pool's helpers may run ("21:N" in a replay profile).  Timing only: which
	 processor runs a chunk changes nothing a chunk writes.
		0: anywhere the process may (as always).
		1: on the efficiency cores only, on a machine that has two kinds; elsewhere as 0.
		2: anywhere but the physical core the calling (main) thread is on, which is kept on that core:
		   no helper shares its core's other hyperthread or takes its place there. */
#if defined(_WIN32)
// The core's efficiency class: the byte after its flags, which an SDK older than the field calls the first
// of its reserved bytes - so it reads the same with either.
static BYTE efficiencyClassOf( const PROCESSOR_RELATIONSHIP &core )
{
	return ( (const BYTE *)&core )[ 1 ];
}
#endif

Int JobSystem::setPlacement( Int mode )
{
#if defined(_WIN32)
	DWORD_PTR processMask = 0, systemMask = 0;
	if( !GetProcessAffinityMask( GetCurrentProcess(), &processMask, &systemMask ) || processMask == 0 )
		return s_placement = 0;
	DWORD_PTR helperMask = processMask;
	DWORD_PTR mainMask = processMask;		// the calling thread's (the main thread's)
	DWORD_PTR logicMask = 0;				// (G100) mode 6: the other threads' own core, 0 for none
	BYTE mainClass = 0;
	BYTE mainRank = 0;
	// (2026-11-25) 100 + N: as 2, with the main thread on core N (in the machine's order), to
	// measure one core against another
	Int wantedCore = -1;
	if( mode >= 100 )
	{
		wantedCore = mode - 100;
		mode = 2;
	}
	/* (2026-11-25) 3: as 2, but the other threads (the logic thread) anywhere, the main thread's
		 core included, as the first measurement of 2 had them.  4: as 2, with the logic thread on the main
		 thread's core beside it (the two share that core's caches: what the tick writes the picture reads).
		 5: as 3, with the main thread kept on the core it is on now, whatever its kind or rank - the first
		 measurement of 2 exactly. */
	Bool othersAnywhere = FALSE, othersWithMain = FALSE, currentCore = FALSE;
	/* (G100, a 64-player match late on: the picture waited 9.5 ms a tick for a 30 ms tick, and the logic
		 thread ran anywhere, beside spinning helpers on its core's other hyperthread or on an efficiency core)
		 6: as 2, and the other threads (the logic thread) on a second core of the fastest kind of their own, the
		 best left after the main thread's, which no helper shares. */
	Bool othersOwnCore = FALSE;
	if( mode == 6 )
	{
		othersOwnCore = TRUE;
		mode = 2;
	}
	/* (G103, a 64-player match late on, G101's PROFILE THREADS: the logic thread started or ended a tick
		 on an efficiency core 9% of the time, and G100's core of its own made the tick 3% faster but pinned the
		 main thread, whose picture got slower by as much)  7: every thread anywhere, as 0, but the other threads
		 (the logic thread) on the cores of the fastest kind, any of them: off the efficiency cores, never held
		 to one core. */
	Bool othersOnFastest = FALSE;
	if( mode == 7 )
	{
		othersOnFastest = TRUE;
		mode = 1;
	}
	DWORD_PTR fastestMask = 0;
	if( mode == 3 || mode == 5 )
	{
		othersAnywhere = TRUE;
		currentCore = ( mode == 5 );
		mode = 2;
	}
	else if( mode == 4 )
	{
		othersWithMain = TRUE;
		mode = 2;
	}
	if( mode == 1 || mode == 2 )
	{
		DWORD length = 0;
		GetLogicalProcessorInformationEx( RelationProcessorCore, NULL, &length );
		std::vector< char > buffer( length );
		if( length == 0 || !GetLogicalProcessorInformationEx( RelationProcessorCore,
				(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)&buffer[ 0 ], &length ) )
			return s_placement = 0;
		// the cores, each with its processors in the first group (the game's) and its efficiency class
		std::vector< DWORD_PTR > coreMasks;
		std::vector< BYTE > coreClasses;
		BYTE lowest = 255, highest = 0;
		for( DWORD offset = 0; offset < length; )
		{
			const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *info = (const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *)&buffer[ offset ];
			if( info->Relationship == RelationProcessorCore && info->Processor.GroupCount >= 1
					&& info->Processor.GroupMask[ 0 ].Group == 0 )
			{
				coreMasks.push_back( (DWORD_PTR)info->Processor.GroupMask[ 0 ].Mask & processMask );
				const BYTE efficiency = efficiencyClassOf( info->Processor );
				coreClasses.push_back( efficiency );
				if( efficiency < lowest ) lowest = efficiency;
				if( efficiency > highest ) highest = efficiency;
			}
			offset += info->Size;
		}
		/* (2026-11-25) Each core's scheduling class, where Windows keeps one (CPU sets): the
			 ranking it schedules by among cores of one kind, such as the few a processor lets run fastest.
			 Read by offset, as the efficiency class is, from a function looked up rather than linked. */
		std::vector< BYTE > coreRanks( coreMasks.size(), 0 );
		{
			typedef BOOL (WINAPI *CpuSetsFn)( void *, ULONG, PULONG, HANDLE, ULONG );
			CpuSetsFn cpuSets = (CpuSetsFn)(void *)GetProcAddress( GetModuleHandleA( "kernel32.dll" ), "GetSystemCpuSetInformation" );
			ULONG setsLength = 0;
			if( cpuSets != NULL )
				cpuSets( NULL, 0, &setsLength, GetCurrentProcess(), 0 );
			if( setsLength > 0 )
			{
				std::vector< BYTE > sets( setsLength );
				if( cpuSets( &sets[ 0 ], setsLength, &setsLength, GetCurrentProcess(), 0 ) )
				{
					for( ULONG offset = 0; offset + 24 <= setsLength; )
					{
						const BYTE *set = &sets[ offset ];
						DWORD size = 0, type = 0;
						WORD group = 0;
						memcpy( &size, set, sizeof( size ) );
						memcpy( &type, set + 4, sizeof( type ) );
						memcpy( &group, set + 12, sizeof( group ) );
						if( size < 24 )
							break;
						const BYTE processor = set[ 14 ];
						if( type == 0 && group == 0 && processor < sizeof( DWORD_PTR ) * 8 )
							for( size_t core = 0; core < coreMasks.size(); ++core )
								if( ( coreMasks[ core ] & ( (DWORD_PTR)1 << processor ) ) && set[ 20 ] > coreRanks[ core ] )
									coreRanks[ core ] = set[ 20 ];
						offset += size;
					}
				}
			}
		}
		{
			// the machine as this sees it, once a placement: each core's processors, kind and rank
			char line[ 1024 ];
			Int at = 0;
			for( size_t core = 0; core < coreMasks.size() && at < (Int)sizeof( line ) - 40; ++core )
				at += snprintf( line + at, sizeof( line ) - at, " %llx:%u/%u", (unsigned long long)coreMasks[ core ],
					(unsigned)coreClasses[ core ], (unsigned)coreRanks[ core ] );
			line[ at ] = 0;
			DEBUG_LOG(( "JobSystem: %d cores (processors:efficiency class/scheduling class):%s\n", (Int)coreMasks.size(), line ));
		}
		if( mode == 1 && othersOnFastest )
		{
			// (G103) 7: the main thread and the helpers anywhere, the logic thread on the fastest kind
			for( size_t core = 0; core < coreMasks.size(); ++core )
				if( coreClasses[ core ] == highest )
					fastestMask |= coreMasks[ core ];
			if( lowest == highest || fastestMask == 0 )
				mode = 0;		// one kind of core: nowhere better to send it
		}
		else if( mode == 1 )
		{
			if( lowest == highest )
				mode = 0;		// one kind of core: nowhere better to send them
			else
			{
				helperMask = 0;
				for( size_t core = 0; core < coreMasks.size(); ++core )
					if( coreClasses[ core ] == lowest )
						helperMask |= coreMasks[ core ];
			}
		}
		else
		{
			/* The best core there is: of the fastest kind, then of Windows' highest scheduling class among
				 those; of several such, the one the calling thread is on, else the last of them (a hybrid
				 processor numbers its performance cores first, and the first core takes more of the
				 machine's interrupts).  Or the one asked for. */
			const DWORD processor = GetCurrentProcessorNumber();
			size_t chosen = coreMasks.size();
			if( wantedCore >= 0 )
			{
				if( (size_t)wantedCore < coreMasks.size() && coreMasks[ wantedCore ] != 0 )
					chosen = (size_t)wantedCore;
			}
			else if( currentCore )
			{
				for( size_t core = 0; core < coreMasks.size(); ++core )
					if( coreMasks[ core ] & ( (DWORD_PTR)1 << processor ) )
						chosen = core;
			}
			else
			{
				BYTE bestRank = 0;
				for( size_t core = 0; core < coreMasks.size(); ++core )
					if( coreMasks[ core ] != 0 && coreClasses[ core ] == highest && coreRanks[ core ] > bestRank )
						bestRank = coreRanks[ core ];
				for( size_t core = 0; core < coreMasks.size(); ++core )
				{
					if( coreMasks[ core ] == 0 || coreClasses[ core ] != highest || coreRanks[ core ] != bestRank )
						continue;
					if( chosen == coreMasks.size() || ( coreMasks[ chosen ] & ( (DWORD_PTR)1 << processor ) ) == 0 )
						chosen = core;
				}
			}
			if( chosen == coreMasks.size() || ( processMask & ~coreMasks[ chosen ] ) == 0 )
				mode = 0;
			else
			{
				mainMask = coreMasks[ chosen ];
				mainClass = coreClasses[ chosen ];
				mainRank = coreRanks[ chosen ];
				helperMask = processMask & ~mainMask;
				// (G100) mode 6: the best core of the fastest kind left, the last of several alike
				if( othersOwnCore )
				{
					size_t logicCore = coreMasks.size();
					for( size_t core = 0; core < coreMasks.size(); ++core )
					{
						if( core == chosen || coreMasks[ core ] == 0 || coreClasses[ core ] != highest )
							continue;
						if( logicCore == coreMasks.size() || coreRanks[ core ] >= coreRanks[ logicCore ] )
							logicCore = core;
					}
					if( logicCore != coreMasks.size() && ( helperMask & ~coreMasks[ logicCore ] ) != 0 )
					{
						logicMask = coreMasks[ logicCore ];
						helperMask &= ~logicMask;
					}
				}
			}
		}
		if( helperMask == 0 )
			mode = 0;
	}
	if( mode != 1 && mode != 2 )
		mode = 0;
	if( mode == 0 )
	{
		helperMask = processMask;
		mainMask = processMask;
	}
	SetThreadAffinityMask( GetCurrentThread(), mainMask );
	for( Int i = 0; i < s_numWorkers; ++i )
		if( s_threads[ i ].joinable() )
			SetThreadAffinityMask( (HANDLE)s_threads[ i ].native_handle(), helperMask );
	// any other thread (the logic thread) anywhere but the main thread's own core
	const DWORD_PTR othersMask = ( mode == 1 && othersOnFastest ) ? fastestMask
		: mode != 2 ? processMask : logicMask != 0 ? logicMask : othersWithMain ? mainMask
		: othersAnywhere ? processMask : helperMask;
	s_otherThreadsMask.store( (unsigned long long)othersMask, std::memory_order_relaxed );
	s_placementGeneration.fetch_add( 1, std::memory_order_release );
	const Bool fastestOthers = mode == 1 && othersOnFastest;
	s_placement = fastestOthers ? 7 : mode;
	DEBUG_LOG(( "JobSystem: placed %s: the main thread on processors %llx (efficiency class %u, scheduling class %u), the helpers on %llx, other threads on %llx\n",
		fastestOthers ? "every thread anywhere, the logic thread on the fastest cores"
		: mode == 1 ? "the helpers on the efficiency cores" : mode == 2 ? "the main thread on a core of its own" : "every thread anywhere",
		(unsigned long long)mainMask, (unsigned)mainClass, (unsigned)mainRank,
		(unsigned long long)helperMask, (unsigned long long)othersMask ));
	return s_placement;
#else
	(void)mode;
	return s_placement = 0;
#endif
}

//-------------------------------------------------------------------------------------------------
#if defined(_WIN32)
/// (G287) the processors of the fastest kind of core there is; 0 where all are of one kind
static DWORD_PTR fastestProcessors( void )
{
	DWORD length = 0;
	GetLogicalProcessorInformationEx( RelationProcessorCore, NULL, &length );
	std::vector< char > buffer( length );
	if( length == 0 || !GetLogicalProcessorInformationEx( RelationProcessorCore,
			(PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX)&buffer[ 0 ], &length ) )
		return 0;
	BYTE lowest = 255, highest = 0;
	DWORD_PTR fastest = 0;
	for( DWORD offset = 0; offset < length; )
	{
		const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *info = (const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX *)&buffer[ offset ];
		if( info->Relationship == RelationProcessorCore && info->Processor.GroupCount >= 1 && info->Processor.GroupMask[ 0 ].Group == 0 )
		{
			const BYTE efficiency = efficiencyClassOf( info->Processor );
			if( efficiency < lowest )
				lowest = efficiency;
			if( efficiency > highest || fastest == 0 )
			{
				highest = efficiency;
				fastest = 0;
			}
			if( efficiency == highest )
				fastest |= (DWORD_PTR)info->Processor.GroupMask[ 0 ].Mask;
		}
		offset += info->Size;
	}
	return lowest < highest ? fastest : 0;
}
#endif

extern unsigned TheDrawingAsBefore2;		// dx11runtime.h: a test's bits, 8388608 = DRAWING2_AS_BEFORE_ANYWHERE

void JobSystem::placeBesideThePictures( Bool beside )
{
#if defined(_WIN32)
	static const DWORD_PTR s_all = []() { DWORD_PTR process = 0, system = 0; GetProcessAffinityMask( GetCurrentProcess(), &process, &system ); return process; }();
	static const DWORD_PTR s_slower = []()
	{
		enum { ENOUGH = 8 };
		const DWORD_PTR fastest = fastestProcessors(), rest = s_all & ~fastest;
		Int count = 0;
		for( DWORD_PTR left = rest; left != 0; left &= left - 1 )
			++count;
		return fastest != 0 && count >= ENOUGH ? rest : (DWORD_PTR)0;
	}();
	SetThreadPriority( GetCurrentThread(), beside ? THREAD_PRIORITY_BELOW_NORMAL : THREAD_PRIORITY_NORMAL );
	if( s_slower != 0 )
		SetThreadAffinityMask( GetCurrentThread(), beside && ( TheDrawingAsBefore2 & 8388608 ) == 0 ? s_slower : s_all );
#else
	(void)beside;
#endif
}

void JobSystem::tryPlacement( Int way )
{
#if defined(_WIN32)
	static Int s_way = 20;		// as init leaves them (G291)
	if( way == s_way )
		return;
	const Int mode = way % 10, before = s_way % 10;
	if( mode != before )
		setPlacement( mode );
	if( way / 10000 % 10 != s_way / 10000 % 10 )
		setSpinners( way / 10000 % 10 == 0 ? (Int)SPINNING_WORKERS : way / 10000 % 10 - 1 );
	const Int above = way / 10 % 10;
	SetThreadPriority( GetCurrentThread(), above >= 2 ? THREAD_PRIORITY_HIGHEST : above == 1 ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_NORMAL );
	if( way / 100 % 10 != s_way / 100 % 10 )
		for( Int i = 0; i < s_numWorkers; ++i )
			if( s_threads[ i ].joinable() )
				SetThreadPriority( (HANDLE)s_threads[ i ].native_handle(), way / 100 % 10 == 1 ? THREAD_PRIORITY_BELOW_NORMAL
					: way / 100 % 10 == 2 ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_NORMAL );
	if( mode == 0 && ( way / 1000 % 10 != s_way / 1000 % 10 || mode != before ) )
	{
		DWORD_PTR process = 0, system = 0;
		GetProcessAffinityMask( GetCurrentProcess(), &process, &system );
		const DWORD_PTR fastest = way / 1000 % 10 != 0 ? fastestProcessors() & process : 0;
		SetThreadAffinityMask( GetCurrentThread(), fastest != 0 ? fastest : process );
	}
	s_way = way;
#else
	(void)way;
#endif
}

//-------------------------------------------------------------------------------------------------
Int JobSystem::getPlacement( void )
{
	return s_placement;
}

//-------------------------------------------------------------------------------------------------
void JobSystem::placeThisThread( void )
{
#if defined(_WIN32)
	const unsigned generation = s_placementGeneration.load( std::memory_order_acquire );
	if( generation != t_placementSeen )
	{
		t_placementSeen = generation;
		const DWORD_PTR mask = (DWORD_PTR)s_otherThreadsMask.load( std::memory_order_relaxed );
		if( mask != 0 )
			SetThreadAffinityMask( GetCurrentThread(), mask );
	}
#endif
}

//-------------------------------------------------------------------------------------------------
void JobSystem::restart( Int workers )
{
	// only between forks, from the thread that forks: nothing is in flight then (see shutdown)
	if( s_running )
		shutdown();
	init( workers );
}

//-------------------------------------------------------------------------------------------------
void JobSystem::takeForkPaceCounts( unsigned long long &alone, unsigned long long &waking )
{
	alone = s_forksAlone;
	waking = s_forksWaking;
	s_forksAlone = 0;
	s_forksWaking = 0;
}

//-------------------------------------------------------------------------------------------------
void JobSystem::endBurst( void )
{
	if( s_burst.load( std::memory_order_relaxed ) > 0 )
		s_burst.fetch_sub( 1, std::memory_order_seq_cst );
}

//-------------------------------------------------------------------------------------------------
Bool JobSystem::isWorkerThread( void )
{
	return s_isWorker;
}

//-------------------------------------------------------------------------------------------------
Int JobSystem::workerAllocationCount( void )
{
	return s_workerAllocations.load( std::memory_order_relaxed );
}

//-------------------------------------------------------------------------------------------------
void JobSystem::noteWorkerAllocation( void )
{
	// A diagnostic counter on the allocator's path: it has to be atomic, and it orders nothing.
	s_workerAllocations.fetch_add( 1, std::memory_order_relaxed );
}

//-------------------------------------------------------------------------------------------------
void JobSystem::parallel_for( Int count, Int granularity, JobFunc fn, void *context )
{
	// (G233) a task that runs beside the main thread has helpers of its own
	if( SideJobs::isSideThread() )
	{
		SideJobs::parallel_for( count, granularity, fn, context );
		return;
	}

	// The fork state above is one global: only the main thread may fork (LOGIC-THREAD.md hazard 14).
	LOGIC_CENSUS( CENSUS_JOBS );

	if( count <= 0 || fn == NULL )
		return;

	if( granularity < 1 )
		granularity = 1;

	/* Inline when there is nobody to hand work to, or when the whole range is one chunk anyway.
		 Same code path as the parallel case would take for a single chunk, so the single-threaded
		 machine is running tested code rather than a second implementation. */
	if( s_numWorkers <= 0 || count <= granularity )
	{
		for( Int i = 0; i < count; ++i )
			fn( i, context );
		return;
	}

	DEBUG_ASSERTCRASH( !s_isWorker, ("JobSystem::parallel_for from inside a job - this pool does not nest") );

	const Bool costed = s_forkCostsWanted;
	const long long lateForked = s_lateWanted ? lateNow() : 0;		// (G322)
	std::chrono::steady_clock::time_point forked;
	if( costed )
	{
		forked = std::chrono::steady_clock::now();
		s_forkWorkNanos.store( 0, std::memory_order_relaxed );		// before the generation goes out (seq_cst below)
	}

	// The job into its generation's slot, the claim word to the generation, then the generation:
	// whoever sees the generation sees the rest.  The last fork joined on all its items, so nothing
	// can be running from the slot being written, which was the fork before that one's.
	const UnsignedInt generation = s_generation.load( std::memory_order_relaxed ) + 1;
	ForkSlot &slot = s_forks[ generation & 1 ];
	slot.fn.store( fn, std::memory_order_relaxed );
	slot.context.store( context, std::memory_order_relaxed );
	slot.count.store( count, std::memory_order_relaxed );
	slot.grain.store( granularity, std::memory_order_relaxed );
	s_itemsDone.store( 0, std::memory_order_relaxed );
	s_claim.store( (unsigned long long)generation << 32, std::memory_order_relaxed );
	s_generation.store( generation, std::memory_order_seq_cst );

	// Wake as many sleepers as there are chunks for, beyond this thread and the workers spinning.
	const Int chunks = ( count + granularity - 1 ) / granularity;
	const Int spinning = s_spinners.load( std::memory_order_seq_cst );
	Int wanted = chunks - 1 - spinning;
	if( wanted > s_numWorkers )
		wanted = s_numWorkers;
	const Int sleeping = s_sleepers.load( std::memory_order_seq_cst );
	// (short forks) a fork that would wake sleepers and has gone quickly when it did, with helpers
	// already spinning to take it: those and this thread alone, but for every SHORT_FORK_REMEASURE-th
	ForkPace *pace = NULL;
	Bool measure = FALSE;
	std::chrono::steady_clock::time_point paceStart;
	if( wanted > 0 && sleeping > 0 && s_shortForksAlone && spinning >= 2 && ( pace = forkPaceOf( fn ) ) != NULL )
	{
		if( pace->fullMicros > 0.0f && pace->fullMicros < SHORT_FORK_MICROS && pace->untilMeasure > 0 )
		{
			--pace->untilMeasure;
			wanted = 0;
			++s_forksAlone;
		}
		else
		{
			pace->untilMeasure = SHORT_FORK_REMEASURE;
			measure = TRUE;
			paceStart = std::chrono::steady_clock::now();
		}
	}
	if( wanted > 0 && sleeping > 0 )
	{
		++s_forksWaking;
		// Taken and let go, so a worker that tested the generation before it changed is in the wait
		// now and the notify reaches it.
		{
			std::lock_guard<std::mutex> lock( s_lock );
		}
		if( s_wakeChainWanted )
		{
			/* The woken pass the rest on (wakeMore).  With a worker spinning, it makes the first wakes as
				 well and this thread makes none: the generation went out before s_spinners was read, so a
				 worker counted there either sees the fork in its spin or, on its way to sleep, in the wait's
				 predicate - either way it goes on to wakeMore instead of sleeping. */
			const Int toWake = wanted < sleeping ? wanted : sleeping;
			if( spinning > 0 )
				s_wakeChain.store( toWake, std::memory_order_seq_cst );
			else
			{
				s_wakeChain.store( toWake - 1, std::memory_order_seq_cst );
				s_workReadyCv.notify_one();
				++s_forkWakes;
			}
		}
		else if( wanted >= sleeping )
		{
			s_workReadyCv.notify_all();
			s_forkWakes += (unsigned long long)sleeping;
		}
		else
		{
			for( Int i = 0; i < wanted; ++i )
				s_workReadyCv.notify_one();
			s_forkWakes += (unsigned long long)wanted;
		}
	}

	runChunks( generation, FALSE );		// the forking thread is a worker too, but passes no wakes on

	std::chrono::steady_clock::time_point ranOut;
	if( costed )
		ranOut = std::chrono::steady_clock::now();
	const long long lateRanOut = lateForked != 0 ? lateNow() : 0;

	/* Wait for the work, not for the workers: every item counted done, which only happens after the
		 item ran, and acquire, so what the items wrote is visible here.  A worker that woke late finds
		 the claim word spent and costs nothing. */
	for( UnsignedInt spins = 1; s_itemsDone.load( std::memory_order_acquire ) < count; ++spins )
	{
		cpuRelax();
		if( ( spins & 1023 ) == 0 )
			std::this_thread::yield();
	}
	if( lateForked != 0 )
		noteLateFork( fn, generation, lateForked, lateRanOut, lateNow() );
	// (the wake chain) what this fork did not need is not passed on to the next one's spinners
	s_wakeChain.store( 0, std::memory_order_relaxed );
	// (short forks) how long this one took with the sleepers woken
	if( measure )
	{
		const float micros = (float)std::chrono::duration< double, std::micro >( std::chrono::steady_clock::now() - paceStart ).count();
		pace->fullMicros = ( pace->fullMicros > 0.0f ) ? pace->fullMicros * 0.75f + micros * 0.25f : micros;
	}

	if( costed )
	{
		const std::chrono::steady_clock::time_point joined = std::chrono::steady_clock::now();
		// every item done (acquire above), so every chunk's time is in
		noteForkCost( fn, count, chunks, std::chrono::duration< double >( joined - forked ).count(),
			std::chrono::duration< double >( joined - ranOut ).count(),
			(double)s_forkWorkNanos.load( std::memory_order_relaxed ) * 1e-9 );
	}
}

//-------------------------------------------------------------------------------------------------
void JobSystem::setForkWaitsWanted( Bool wanted )
{
	if( wanted && !s_lateWanted )
		memset( s_lateForks, 0, sizeof( s_lateForks ) );
	s_lateWanted = wanted;
}

//-------------------------------------------------------------------------------------------------
Bool JobSystem::takeForkWaits( double &forked, double &waited )
{
	forked = s_lateForked;
	waited = s_lateWaited;
	s_lateForked = s_lateWaited = 0.0;
	return s_lateWanted;
}

//-------------------------------------------------------------------------------------------------
/// (G322) a line a job function whose forks the main thread waited for, the dearest first, and begins again
void JobSystem::reportForkWaits( double pictures )
{
	unsigned long long base = 0;
#if defined(_WIN32)
	base = (unsigned long long)(size_t)GetModuleHandleA( NULL );
#endif
	for( Int line = 0; line < 14; ++line )
	{
		LateFork *worst = NULL;
		for( Int i = 0; i < LATE_FORK_SLOTS; ++i )
			if( s_lateForks[ i ].fn != NULL && s_lateForks[ i ].forks != 0 && ( worst == NULL || s_lateForks[ i ].waited > worst->waited ) )
				worst = &s_lateForks[ i ];
		if( worst == NULL )
			break;
		const LateFork &w = *worst;
		DEBUG_LOG(( "LATE CHUNKS 0x%llx: %.2f forks a picture, %.3f ms a picture in them, %.3f waiting; waits over 50 us (count, ms each, their chunk's ms): claimed late %u %.2f %.2f, put aside %u %.2f %.2f, on a slow core %u %.2f %.2f, on a fast core %u %.2f %.2f\n",
			(unsigned long long)(size_t)w.fn - base, w.forks / pictures, w.seconds * 1000.0 / pictures, w.waited * 1000.0 / pictures,
			w.late[ 0 ], w.lateSeconds[ 0 ] * 1000.0 / ( w.late[ 0 ] ? w.late[ 0 ] : 1 ), w.chunkSeconds[ 0 ] * 1000.0 / ( w.late[ 0 ] ? w.late[ 0 ] : 1 ),
			w.late[ 1 ], w.lateSeconds[ 1 ] * 1000.0 / ( w.late[ 1 ] ? w.late[ 1 ] : 1 ), w.chunkSeconds[ 1 ] * 1000.0 / ( w.late[ 1 ] ? w.late[ 1 ] : 1 ),
			w.late[ 2 ], w.lateSeconds[ 2 ] * 1000.0 / ( w.late[ 2 ] ? w.late[ 2 ] : 1 ), w.chunkSeconds[ 2 ] * 1000.0 / ( w.late[ 2 ] ? w.late[ 2 ] : 1 ),
			w.late[ 3 ], w.lateSeconds[ 3 ] * 1000.0 / ( w.late[ 3 ] ? w.late[ 3 ] : 1 ), w.chunkSeconds[ 3 ] * 1000.0 / ( w.late[ 3 ] ? w.late[ 3 ] : 1 ) ));
		worst->forks = 0;
	}
	memset( s_lateForks, 0, sizeof( s_lateForks ) );
}

//-------------------------------------------------------------------------------------------------
void JobSystem::setForkCostsWanted( Bool wanted )
{
	if( wanted && !s_forkCostsWanted )
		memset( s_forkCosts, 0, sizeof( s_forkCosts ) );
	s_forkCostsWanted = wanted;
}

//-------------------------------------------------------------------------------------------------
/** One line a job function, the dearest first; `base` is taken from each function's address so the
	* map file names it (the replay profile's sampler reports its addresses the same way). */
void JobSystem::reportForkCosts( unsigned long long base, double pictures )
{
	ForkCost sorted[ FORK_COST_SLOTS ];
	Int used = 0;
	for( Int slot = 0; slot < FORK_COST_SLOTS; ++slot )
		if( s_forkCosts[ slot ].fn != NULL )
			sorted[ used++ ] = s_forkCosts[ slot ];
	for( Int i = 1; i < used; ++i )
		for( Int j = i; j > 0 && sorted[ j ].seconds > sorted[ j - 1 ].seconds; --j )
		{
			const ForkCost swap = sorted[ j ];
			sorted[ j ] = sorted[ j - 1 ];
			sorted[ j - 1 ] = swap;
		}
	if( pictures < 1.0 )
		pictures = 1.0;
	for( Int i = 0; i < used; ++i )
	{
		const ForkCost &cost = sorted[ i ];
		DEBUG_LOG(( "PROFILE FORK 0x%llx: %.2f forks a picture, %.0f items in %.0f chunks each, %.3f ms a picture in the fork, %.3f of it waiting for the helpers' last chunks; %.3f ms a picture of every thread's time in its items\n",
			(unsigned long long)(size_t)cost.fn - base, (double)cost.calls / pictures,
			cost.calls ? (double)cost.items / (double)cost.calls : 0.0, cost.calls ? (double)cost.chunks / (double)cost.calls : 0.0,
			cost.seconds * 1000.0 / pictures, cost.waitSeconds * 1000.0 / pictures, cost.workSeconds * 1000.0 / pictures ));
	}
}


//=================================================================================================
// (2026-12-14, G54) LogicJobs: the game logic's own fork-join pool (Common/LogicJobs.h).
//
// The same protocol as the pool above, cut down to what the tick needs: the fork's job in one of two
// slots, the claim word with the fork's generation in its top half, and helpers that spin a moment
// for the next fork and then sleep.  No wake chain, no burst, no placement: a tick forks a few times,
// not hundreds of times a picture.  What is added: the forking thread's SSE control word goes with
// the job and a helper takes it before its first item, and a helper is the logic thread to every
// LogicThread::t_isLogicThread test (GameLogic::getFrame among them).
//=================================================================================================
namespace
{
	enum { LJ_MAX_WORKERS = 15 };

	struct LogicForkSlot
	{
		std::atomic<LogicJobs::JobFunc>	fn;
		std::atomic<void *>							context;
		std::atomic<Int>								count;
		std::atomic<Int>								grain;
		std::atomic<UnsignedInt>				csr;
	};

	LogicForkSlot											s_ljForks[ 2 ];
	std::atomic<UnsignedInt>					s_ljGeneration( 0 );
	std::atomic<unsigned long long>		s_ljClaim( 0 );
	std::atomic<Int>									s_ljItemsDone( 0 );
	std::atomic<Int>									s_ljSleepers( 0 );
	std::atomic<Int>									s_ljQuitting( 0 );
	std::atomic<Int>									s_ljSpinMicros( 200 );
	std::atomic<Int>									s_ljForking( 0 );		///< a fork in flight: another thread's fork runs inline
	std::mutex												s_ljLock;
	std::condition_variable						s_ljWorkReadyCv;		// predicate: s_ljGeneration != the sleeper's last || s_ljQuitting
	std::thread												*s_ljThreads[ LJ_MAX_WORKERS ];
	Int																s_ljNumWorkers = 0;
	Bool															s_ljRunning = FALSE;
	Bool															s_ljEnabled = TRUE;
	thread_local Bool									s_ljIsWorker = FALSE;
	thread_local Int									s_ljSlot = 0;		///< (G81) LogicJobs::threadSlot
	thread_local Bool									s_ljInJob = FALSE;		///< (G209) LogicJobs::isInJob
	UnsignedInt												s_ljForkCount = 0;			// the forking thread's
	UnsignedInt												s_ljInlineCount = 0;
	UnsignedInt												s_ljItemCount = 0;

	inline UnsignedInt ljGetCsr( void )
	{
	#if defined(LOGICJOBS_HAVE_CSR)
		return (UnsignedInt)_mm_getcsr();
	#else
		return 0;
	#endif
	}

	inline void ljSetCsr( UnsignedInt csr )
	{
	#if defined(LOGICJOBS_HAVE_CSR)
		if( (UnsignedInt)_mm_getcsr() != csr )
			_mm_setcsr( csr );
	#else
		(void)csr;
	#endif
	}

	/** Claim chunks of `generation` until none are left or the claim word is another fork's. */
	void ljRunChunks( UnsignedInt generation )
	{
		const LogicForkSlot &slot = s_ljForks[ generation & 1 ];
		const LogicJobs::JobFunc fn = slot.fn.load( std::memory_order_relaxed );
		void *const context = slot.context.load( std::memory_order_relaxed );
		const Int count = slot.count.load( std::memory_order_relaxed );
		const Int grain = slot.grain.load( std::memory_order_relaxed );
		const UnsignedInt csr = slot.csr.load( std::memory_order_relaxed );
		Bool csrTaken = FALSE;

		unsigned long long claim = s_ljClaim.load( std::memory_order_acquire );
		for( ;; )
		{
			if( (UnsignedInt)( claim >> 32 ) != generation )
				return;
			const Int start = (Int)(UnsignedInt)( claim & 0xffffffffull );
			if( start >= count )
				return;
			if( !s_ljClaim.compare_exchange_weak( claim, claim + (unsigned long long)grain,
					std::memory_order_acq_rel, std::memory_order_acquire ) )
				continue;
			// a won claim means this fork has not joined, so the slot read above is this fork's
			if( !csrTaken )
			{
				ljSetCsr( csr );
				csrTaken = TRUE;
			}
			Int end = start + grain;
			if( end > count )
				end = count;
			s_ljInJob = TRUE;
			for( Int i = start; i < end; ++i )
				fn( i, context );
			s_ljInJob = FALSE;
			// release: the items' writes go with the count the join reads
			s_ljItemsDone.fetch_add( end - start, std::memory_order_release );
			claim = s_ljClaim.load( std::memory_order_acquire );
		}
	}

	void ljWorkerMain( Int index )
	{
		s_ljIsWorker = TRUE;
		s_ljSlot = index + 1;		// (G81) 0 is the forking thread's
		// a helper runs the tick's code: getFrame and the window's other reads answer it as the tick
		LogicThread::t_isLogicThread = TRUE;
		setFPMode();
		// (G56) before the render's helpers when both want a processor (LogicJobs::priorityMode)
		LogicJobs::raiseThisThread( FALSE );

		UnsignedInt seen = s_ljGeneration.load( std::memory_order_seq_cst );
		for( ;; )
		{
			UnsignedInt generation = s_ljGeneration.load( std::memory_order_seq_cst );
			const Int micros = s_ljSpinMicros.load( std::memory_order_relaxed );
			if( generation == seen && micros > 0 && !s_ljQuitting.load( std::memory_order_relaxed ) )
			{
				const std::chrono::steady_clock::time_point until = std::chrono::steady_clock::now()
					+ std::chrono::microseconds( micros );
				for( UnsignedInt spins = 1; ; ++spins )
				{
					cpuRelax();
					generation = s_ljGeneration.load( std::memory_order_seq_cst );
					if( generation != seen || s_ljQuitting.load( std::memory_order_relaxed ) )
						break;
					if( ( spins & 63 ) == 0 && std::chrono::steady_clock::now() >= until )
						break;
				}
			}
			if( generation == seen && !s_ljQuitting.load( std::memory_order_relaxed ) )
			{
				std::unique_lock<std::mutex> lock( s_ljLock );
				s_ljSleepers.fetch_add( 1, std::memory_order_seq_cst );
				s_ljWorkReadyCv.wait( lock, [ seen ]{
					return s_ljGeneration.load( std::memory_order_seq_cst ) != seen || s_ljQuitting.load( std::memory_order_seq_cst ) != 0; } );
				s_ljSleepers.fetch_sub( 1, std::memory_order_seq_cst );
				generation = s_ljGeneration.load( std::memory_order_seq_cst );
			}
			if( s_ljQuitting.load( std::memory_order_seq_cst ) )
				break;
			if( generation == seen )
				continue;
			seen = generation;
			ljRunChunks( generation );
		}
	}

	/** A code of ZH_REPLAY_AUTOTEST ("code:value,..."), as GameLogic_autoTestCode reads it, the last one given. */
	Bool ljAutoTestCode( UnsignedInt wanted, UnsignedInt &value )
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
			if( (UnsignedInt)code == wanted )
			{
				found = TRUE;
				value = (UnsignedInt)number;
			}
			if( *at != ',' )
				break;
			++at;
		}
		return found;
	}
}

//-------------------------------------------------------------------------------------------------
void LogicJobs::init( Int workers )
{
	if( s_ljRunning )
		return;

	if( workers < 0 )
	{
		char value[ 32 ];
		if( findEarlyCommandLineValue( L"-logicjobs", value, sizeof(value) ) )
			workers = atoi( value );
		else
		{
			// the tick and up to seven helpers: a quarter of the machine, so the render's pool keeps the rest
			workers = usableProcessors() / 4 - 1;
			if( workers > 7 )
				workers = 7;
		}
	}
	UnsignedInt code = 0;
	if( ljAutoTestCode( 39, code ) )		// (G129) "39:N": N helpers, to time a big match on more of the machine
		workers = (Int)code;
	if( workers > LJ_MAX_WORKERS )
		workers = LJ_MAX_WORKERS;
	if( workers < 0 )
		workers = 0;

	// the replay profile's switches: "82:0" every fork inline (the before), "83:N" N microseconds of spin
	if( ljAutoTestCode( 82, code ) )
		s_ljEnabled = code != 0;
	if( ljAutoTestCode( 83, code ) )
		s_ljSpinMicros.store( (Int)code, std::memory_order_relaxed );

	s_ljQuitting.store( 0, std::memory_order_seq_cst );
	s_ljNumWorkers = 0;
	for( Int i = 0; i < workers; ++i )
	{
		try
		{
			s_ljThreads[ i ] = new std::thread( ljWorkerMain, i );
		}
		catch( const std::system_error & )
		{
			s_ljThreads[ i ] = NULL;
			break;
		}
		++s_ljNumWorkers;
	}
	s_ljRunning = TRUE;
	DEBUG_LOG(( "LOGICJOBS: the game logic has %d helpers of its own, %s, spinning %d us after a fork; priority mode %d (%s)\n",
		s_ljNumWorkers, s_ljEnabled ? "on" : "off (82:0, every fork inline)", s_ljSpinMicros.load( std::memory_order_relaxed ),
		priorityMode(), priorityMode() == 0 ? "every logic thread at the normal priority" : priorityMode() == 1 ? "the logic thread above normal"
		: priorityMode() == 2 ? "the logic thread and its helpers above normal" : "the logic thread highest, its helpers above normal" ));
}

//-------------------------------------------------------------------------------------------------
void LogicJobs::shutdown( void )
{
	if( !s_ljRunning )
		return;
	{
		std::lock_guard<std::mutex> lock( s_ljLock );
		s_ljQuitting.store( 1, std::memory_order_seq_cst );
	}
	s_ljWorkReadyCv.notify_all();
	for( Int i = 0; i < s_ljNumWorkers; ++i )
	{
		if( s_ljThreads[ i ] )
		{
			s_ljThreads[ i ]->join();
			delete s_ljThreads[ i ];
			s_ljThreads[ i ] = NULL;
		}
	}
	s_ljNumWorkers = 0;
	s_ljRunning = FALSE;
}

//-------------------------------------------------------------------------------------------------
Int LogicJobs::workerCount( void )
{
	return s_ljNumWorkers;
}

//-------------------------------------------------------------------------------------------------
void LogicJobs::setEnabled( Bool enabled )
{
	s_ljEnabled = enabled;
}

//-------------------------------------------------------------------------------------------------
Bool LogicJobs::isEnabled( void )
{
	return s_ljEnabled;
}

//-------------------------------------------------------------------------------------------------
void LogicJobs::setSpinMicros( Int micros )
{
	s_ljSpinMicros.store( micros < 0 ? 0 : micros, std::memory_order_relaxed );
}

//-------------------------------------------------------------------------------------------------
Int LogicJobs::getSpinMicros( void )
{
	return s_ljSpinMicros.load( std::memory_order_relaxed );
}

//-------------------------------------------------------------------------------------------------
Bool LogicJobs::isWorkerThread( void )
{
	return s_ljIsWorker;
}

//-------------------------------------------------------------------------------------------------
Int LogicJobs::threadSlot( void )
{
	return s_ljSlot;
}

//-------------------------------------------------------------------------------------------------
Bool LogicJobs::isInJob( void )
{
	return s_ljInJob;
}

//-------------------------------------------------------------------------------------------------
void LogicJobs::takeCounts( UnsignedInt &forks, UnsignedInt &inlineForks, UnsignedInt &items )
{
	forks = s_ljForkCount;
	inlineForks = s_ljInlineCount;
	items = s_ljItemCount;
	s_ljForkCount = 0;
	s_ljInlineCount = 0;
	s_ljItemCount = 0;
}

//-------------------------------------------------------------------------------------------------
void LogicJobs::parallel_for( Int count, Int granularity, JobFunc fn, void *context )
{
	parallel_for_beside( count, granularity, fn, context, NULL, NULL );
}

//-------------------------------------------------------------------------------------------------
void LogicJobs::parallel_for_beside( Int count, Int granularity, JobFunc fn, void *context, OwnFunc own, void *ownContext )
{
	if( count <= 0 || fn == NULL )
	{
		if( own != NULL )
			own( ownContext );
		return;
	}
	if( granularity < 1 )
		granularity = 1;

	// inline: no helpers, turned off, from a helper, one claim's worth, or another thread's fork in flight
	Int idle = 0;
	if( s_ljNumWorkers <= 0 || !s_ljEnabled || s_ljIsWorker || ( count <= granularity && own == NULL )
		|| !s_ljForking.compare_exchange_strong( idle, 1, std::memory_order_acquire ) )
	{
		if( own != NULL )
			own( ownContext );
		if( !s_ljIsWorker )
		{
			++s_ljInlineCount;
			s_ljItemCount += (UnsignedInt)count;
		}
		for( Int i = 0; i < count; ++i )
			fn( i, context );
		return;
	}
	++s_ljForkCount;
	s_ljItemCount += (UnsignedInt)count;

	// the job into its generation's slot, the claim word to the generation, then the generation itself
	const UnsignedInt generation = s_ljGeneration.load( std::memory_order_relaxed ) + 1;
	LogicForkSlot &slot = s_ljForks[ generation & 1 ];
	slot.fn.store( fn, std::memory_order_relaxed );
	slot.context.store( context, std::memory_order_relaxed );
	slot.count.store( count, std::memory_order_relaxed );
	slot.grain.store( granularity, std::memory_order_relaxed );
	slot.csr.store( ljGetCsr(), std::memory_order_relaxed );
	s_ljItemsDone.store( 0, std::memory_order_relaxed );
	s_ljClaim.store( (unsigned long long)generation << 32, std::memory_order_relaxed );
	s_ljGeneration.store( generation, std::memory_order_seq_cst );

	if( s_ljSleepers.load( std::memory_order_seq_cst ) > 0 )
	{
		// taken and let go, so a helper that tested the generation before it changed is in the wait now
		{
			std::lock_guard<std::mutex> lock( s_ljLock );
		}
		s_ljWorkReadyCv.notify_all();
	}

	// however `own` ends, the helpers are done with what `context` holds before this returns
	struct Join
	{
		UnsignedInt generation;
		Int count;
		~Join()
		{
			ljRunChunks( generation );
			while( s_ljItemsDone.load( std::memory_order_acquire ) < count )
				cpuRelax();
			s_ljForking.store( 0, std::memory_order_release );
		}
	} join = { generation, count };
	if( own != NULL )
		own( ownContext );
}

//-------------------------------------------------------------------------------------------------
/* (2026-12-14, G56) a long match, late: the tick took 30 to 45 ms
	 and the main thread drew two or three pictures beside each one.  Each picture forks the render to its
	 31 helpers, and the logic thread and its seven helpers are eight threads more on the 32 processors: at
	 the normal priority, the one every thread had, Windows shares the processors out among all of them,
	 and the thread the whole game waits for gets no more of them than a helper drawing a shadow.  So the
	 logic's threads ask to go first.  They only ever run while a tick does (a helper spins 200 us after a
	 fork at most, then sleeps), so the render gets every processor back between ticks. */
namespace
{
	enum { LJ_DEFAULT_PRIORITY = 2 };

	Int ljReadPriorityMode( void )
	{
		Int mode = LJ_DEFAULT_PRIORITY;
		char value[ 32 ];
		if( findEarlyCommandLineValue( L"-logicpriority", value, sizeof(value) ) )
			mode = atoi( value );
		UnsignedInt code = 0;
		if( ljAutoTestCode( 85, code ) )
			mode = (Int)code;
		if( mode < 0 )
			mode = 0;
		if( mode > 3 )
			mode = 3;
		return mode;
	}
}

//-------------------------------------------------------------------------------------------------
Int LogicJobs::priorityMode( void )
{
	static const Int s_mode = ljReadPriorityMode();
	return s_mode;
}

//-------------------------------------------------------------------------------------------------
void LogicJobs::raiseThisThread( Bool logicThread )
{
#if defined(_WIN32)
	const Int mode = priorityMode();
	Int priority = THREAD_PRIORITY_NORMAL;
	if( logicThread )
		priority = mode >= 3 ? THREAD_PRIORITY_HIGHEST : mode >= 1 ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_NORMAL;
	else
		priority = mode >= 2 ? THREAD_PRIORITY_ABOVE_NORMAL : THREAD_PRIORITY_NORMAL;
	if( priority != THREAD_PRIORITY_NORMAL )
		SetThreadPriority( GetCurrentThread(), priority );
#else
	(void)logicThread;
#endif
}


//=================================================================================================
// (G233) SideJobs: the picture's second hand (Common/SideJobs.h), and (G280) its third.
//
// Each hand is one thread that sleeps until the main thread hands it a task, and a few helpers that are awake while a task runs
// and take their share of its forks.  The forks go by the protocol of the pools above: the job in one of two slots, a claim word
// with the fork's generation in its top half, a count of finished items the join is made on.
//
// (G429) The helpers of both hands are one set: whichever hand forks has them all, and the second hand's forks go first, for the
// picture waits for those (the poses, the plan of the walk), while the third hand's thread keeps on with its own.  With the whole of
// a big map in view the third hand had been through after half the time, and its helpers slept while the main thread waited.
//
// (G456) The fourth hand has no helpers of its own: it takes the one set's when neither of the others has anything for them.
//=================================================================================================
namespace
{
	enum { SJ_MAX_HELPERS = 12, SJ_DEFAULT_HELPERS = 5, SJ_THIRD_HAND_HELPERS = 5, SJ_LEAST_PROCESSORS = 12,
		SJ_LEAST_FOR_BOTH = 16, SJ_LEAST_FOR_ALL = 20, SJ_MOST_TASKS = 8, SJ_MOST_NAMES = 16 };

	struct SideForkSlot
	{
		std::atomic<SideJobs::JobFunc>	fn;
		std::atomic<void *>							context;
		std::atomic<Int>								count;
		std::atomic<Int>								grain;
	};

	struct SideTask
	{
		SideJobs::TaskFunc							func;
		void														*context;
		const char											*name;
		UnsignedInt											after;				///< (G312) SideJobs::start's
		std::chrono::steady_clock::time_point began, ended;		///< the hand's, before it says the task is over
	};

	struct SideHand
	{
		SideForkSlot											forks[ 2 ];
		std::atomic<UnsignedInt>					generation{ 0 };
		std::atomic<unsigned long long>		claim{ 0 };
		std::atomic<Int>									itemsDone{ 0 };
		std::atomic<UnsignedInt>					task{ 0 };				///< tasks started, and with them the wake of the hand's thread
		std::atomic<UnsignedInt>					taskDone{ 0 };		///< tasks over
		std::mutex												lock;
		std::condition_variable						taskCv;						// the hand's thread's: task != the last it ran || s_sjQuitting
		std::condition_variable						helperCv;					// the helpers': task != the last they saw || calls likewise || s_sjQuitting
		std::atomic<UnsignedInt>					calls{ 0 };				///< (G429) how often the other hand's thread has called this one's helpers
		SideTask													tasks[ SJ_MOST_TASKS ];		///< (G267) each in the slot of its number, until it is over
		std::thread												*threads[ SJ_MAX_HELPERS + 1 ] = { NULL };
		Int																numThreads = 0;		///< the hand's thread and its helpers
		UnsignedInt												told = 0;					///< (G280) tasks whose times are in the names' sums
	};

	SideHand													s_sjHands[ SideJobs::HAND_COUNT ];
	std::atomic<Int>									s_sjHandCount( 0 );		///< 0: a task runs where it is started
	std::atomic<Int>									s_sjQuitting( 0 );
	std::atomic<Int>									s_sjShared( 1 );			///< (G429) the helpers of both hands are one set
	thread_local SideHand							*t_sjHand = NULL;
	UnsignedInt												s_sjTasksCounted = 0;	// the main thread's
	double														s_sjWaitedSeconds = 0.0;
	struct NamedTasks { const char *name; UnsignedInt count; double ran, waited; };
	NamedTasks												s_sjNames[ SJ_MOST_NAMES ];		// the main thread's
	Int																s_sjNameCount = 0;

	inline Bool sjTaskIsOver( const SideHand &hand, UnsignedInt task )
	{
		return (Int)( hand.taskDone.load( std::memory_order_acquire ) - task ) >= 0;
	}

	NamedTasks *sjNamed( const char *name )
	{
		for( Int i = 0; i < s_sjNameCount; ++i )
			if( s_sjNames[ i ].name == name )
				return &s_sjNames[ i ];
		if( s_sjNameCount == SJ_MOST_NAMES )
			return NULL;
		NamedTasks &made = s_sjNames[ s_sjNameCount++ ];
		made.name = name;
		made.count = 0;
		made.ran = made.waited = 0.0;
		return &made;
	}

	// (G280) a task's number: its hand's count, and the hand in the lowest two bits
	enum { SJ_HAND_BITS = 2, SJ_HAND_MASK = 3 };
	const UnsignedInt SJ_COUNT_MASK = 0xffffffffu >> SJ_HAND_BITS;
	inline UnsignedInt sjNumber( Int hand, UnsignedInt count ) { return ( count << SJ_HAND_BITS ) | (UnsignedInt)hand; }

	/// and back.  A number half the range off is one from before the count's top bits were let go of: long over
	inline UnsignedInt sjCountOf( const SideHand &hand, UnsignedInt number )
	{
		const UnsignedInt last = hand.task.load( std::memory_order_relaxed );
		return last - ( ( ( last & SJ_COUNT_MASK ) - ( number >> SJ_HAND_BITS ) ) & SJ_COUNT_MASK );
	}

	/** Claim chunks of `generation` until none are left or the claim word is another fork's.  (G429) FALSE: left while there were
		* some, as `before` has another fork than `seen`, which goes first. */
	Bool sjRunChunks( SideHand &hand, UnsignedInt generation, const SideHand *before = NULL, UnsignedInt seen = 0 )
	{
		const SideForkSlot &slot = hand.forks[ generation & 1 ];
		const SideJobs::JobFunc fn = slot.fn.load( std::memory_order_relaxed );
		void *const context = slot.context.load( std::memory_order_relaxed );
		const Int count = slot.count.load( std::memory_order_relaxed );
		const Int grain = slot.grain.load( std::memory_order_relaxed );
		// (G365) a thread held up between seeing the fork and reading its slot may read the slot of the fork after the next: that one is
		// only laid down when the next has been told, so what was read is this fork's if this is still the last one told
		std::atomic_thread_fence( std::memory_order_acquire );
		if( hand.generation.load( std::memory_order_seq_cst ) != generation )
			return TRUE;

		unsigned long long claim = hand.claim.load( std::memory_order_acquire );
		for( ;; )
		{
			if( (UnsignedInt)( claim >> 32 ) != generation )
				return TRUE;
			const Int start = (Int)(UnsignedInt)( claim & 0xffffffffull );
			if( start >= count )
				return TRUE;
			if( before != NULL && before->generation.load( std::memory_order_relaxed ) != seen )
				return FALSE;
			if( !hand.claim.compare_exchange_weak( claim, claim + (unsigned long long)grain,
					std::memory_order_acq_rel, std::memory_order_acquire ) )
				continue;
			Int end = start + grain;
			if( end > count )
				end = count;
			for( Int i = start; i < end; ++i )
				fn( i, context );
			// release: the items' writes go with the count the join reads
			hand.itemsDone.fetch_add( end - start, std::memory_order_release );
			claim = hand.claim.load( std::memory_order_acquire );
		}
	}

	void sjTaskMain( SideHand *hand )
	{
		s_isWorker = TRUE;
		t_sjHand = hand;
		setFPMode();
		UnsignedInt seen = 0;
		for( ;; )
		{
			{
				std::unique_lock<std::mutex> lock( hand->lock );
				hand->taskCv.wait( lock, [ hand, seen ]{
					return hand->task.load( std::memory_order_seq_cst ) != seen || s_sjQuitting.load( std::memory_order_seq_cst ) != 0; } );
			}
			if( s_sjQuitting.load( std::memory_order_seq_cst ) )
				break;
			hand->helperCv.notify_all();		// here and not on the main thread: a wake is a trip into the kernel
			for( Int h = 0; s_sjShared.load( std::memory_order_relaxed ) != 0 && h < s_sjHandCount; ++h )
			{
				SideHand &other = s_sjHands[ h ];
				if( &other == hand || other.numThreads <= 1 )
					continue;
				{
					std::lock_guard<std::mutex> lock( other.lock );		// as start() does it: on its way into its wait one has seen it, or is woken
					other.calls.fetch_add( 1, std::memory_order_seq_cst );
				}
				other.helperCv.notify_all();
			}
			while( hand->task.load( std::memory_order_seq_cst ) != seen )		// (G267) those started, one after another
			{
				++seen;
				SideTask &task = hand->tasks[ seen % SJ_MOST_TASKS ];
				if( task.after != 0 )		// (G312)
				{
					SideHand &other = s_sjHands[ task.after & SJ_HAND_MASK ];
					const UnsignedInt count = sjCountOf( other, task.after );
					UnsignedInt fork = 0, idle = 0;
					while( !sjTaskIsOver( other, count ) && !s_sjQuitting.load( std::memory_order_relaxed ) )
					{
						const UnsignedInt generation = other.generation.load( std::memory_order_seq_cst );
						if( generation == fork || s_sjShared.load( std::memory_order_relaxed ) == 0 )
						{
							cpuRelax();
							if( ( ++idle & 255 ) == 0 )
								std::this_thread::yield();
							continue;
						}
						fork = generation;
						sjRunChunks( other, generation );		// (G429) it takes a share of what it waits for
					}
				}
				task.began = std::chrono::steady_clock::now();
				task.func( task.context );
				task.ended = std::chrono::steady_clock::now();
				hand->taskDone.store( seen, std::memory_order_release );
			}
		}
	}

	void sjHelperMain( SideHand *hand )
	{
		s_isWorker = TRUE;
		t_sjHand = hand;
		setFPMode();
		const Int own = (Int)( hand - s_sjHands );
		UnsignedInt task = 0;
		UnsignedInt calls = 0;
		UnsignedInt fork[ SideJobs::HAND_COUNT ] = { 0 };		// the last one of each hand's it has been through
		UnsignedInt idle = 0;
		for( ;; )
		{
			{
				std::unique_lock<std::mutex> lock( hand->lock );
				hand->helperCv.wait( lock, [ hand, task, calls ]{
					return hand->task.load( std::memory_order_seq_cst ) != task || hand->calls.load( std::memory_order_seq_cst ) != calls
						|| s_sjQuitting.load( std::memory_order_seq_cst ) != 0; } );
			}
			// awake while a task runs, (G429) on either hand: its forks follow one another within microseconds
			while( !s_sjQuitting.load( std::memory_order_relaxed ) )
			{
				const Bool shared = s_sjShared.load( std::memory_order_relaxed ) != 0;
				Bool open = FALSE, worked = FALSE;
				calls = hand->calls.load( std::memory_order_seq_cst );		// before the look at the tasks: one told of later wakes it again
				for( Int h = shared ? 0 : own; h < ( shared ? s_sjHandCount.load() : own + 1 ); ++h )
				{
					SideHand &one = s_sjHands[ h ];
					const UnsignedInt generation = one.generation.load( std::memory_order_seq_cst );
					const UnsignedInt last = one.task.load( std::memory_order_seq_cst );
					if( h == own )
						task = last;
					if( sjTaskIsOver( one, last ) )
					{
						fork[ h ] = generation;		// read before: a fork of a task that is over, so there is nothing left of it
						continue;
					}
					open = TRUE;
					if( generation == fork[ h ] )
						continue;
					if( sjRunChunks( one, generation, h > 0 && shared ? &s_sjHands[ 0 ] : NULL, fork[ 0 ] ) )
						fork[ h ] = generation;
					worked = TRUE;
					break;		// and the second hand's first again
				}
				if( !open )
					break;
				if( !worked )
				{
					cpuRelax();
					if( ( ++idle & 255 ) == 0 )		// as the pool's helpers: another may need this processor
						std::this_thread::yield();
				}
			}
			if( s_sjQuitting.load( std::memory_order_seq_cst ) )
				break;
		}
	}

	// (G450) the main thread's, all of it
	Bool															s_sjTraced = FALSE;
	std::chrono::steady_clock::time_point s_sjTraceBegan;
	std::vector<SideJobs::Traced>			s_sjTrace;

	void sjTrace( const char *name, Int hand, std::chrono::steady_clock::time_point began, std::chrono::steady_clock::time_point ended )
	{
		SideJobs::Traced one;
		one.name = name;
		one.hand = hand;
		one.began = std::chrono::duration< double >( began - s_sjTraceBegan ).count();
		one.ended = std::chrono::duration< double >( ended - s_sjTraceBegan ).count();
		s_sjTrace.push_back( one );
	}

	/// the main thread's: the times of the tasks of a hand that are over, up to that count, into the sums by name
	void sjTellTimes( SideHand &hand, UnsignedInt upTo )
	{
		while( (Int)( upTo - hand.told ) > 0 )
		{
			++hand.told;
			const SideTask &task = hand.tasks[ hand.told % SJ_MOST_TASKS ];
			NamedTasks *named = sjNamed( task.name );
			if( named )
			{
				++named->count;
				named->ran += std::chrono::duration< double >( task.ended - task.began ).count();
			}
			if( s_sjTraced )
				sjTrace( task.name, (Int)( &hand - s_sjHands ), task.began, task.ended );
		}
	}

	void sjWaitFor( SideHand &hand, UnsignedInt count );
}

//-------------------------------------------------------------------------------------------------
void SideJobs::init( void )
{
	if( s_sjHandCount > 0 )
		return;
	Int helpers = SJ_DEFAULT_HELPERS;
	UnsignedInt code = 0;
	if( ljAutoTestCode( 68, code ) )		// test runs: "68:0" no second hand, "68:N" with N-1 helpers
		helpers = (Int)code - 1;
	const Int processors = usableProcessors();
	if( processors < SJ_LEAST_PROCESSORS || helpers < 0 )
	{
		DEBUG_LOG(( "SIDEJOBS: the picture has no second hand: its tasks run where they are started\n" ));
		return;
	}
	if( helpers > SJ_MAX_HELPERS )
		helpers = SJ_MAX_HELPERS;
	s_sjQuitting.store( 0, std::memory_order_seq_cst );
	// (G280) on a machine with fewer processors one hand does both hands' tasks, in the order they are started
	Int wanted = processors >= SJ_LEAST_FOR_ALL ? HAND_COUNT : processors >= SJ_LEAST_FOR_BOTH ? HAND_COUNT - 1 : 1;
	if( ljAutoTestCode( 900048, code ) && (Int)code < wanted )		// (G456) test runs: "900048:2" two hands as before
		wanted = (Int)code;
	for( Int h = 0; h < wanted; ++h )
	{
		SideHand &hand = s_sjHands[ h ];
		const Int here = h == 0 ? helpers : h > 1 ? 0 : helpers < SJ_THIRD_HAND_HELPERS ? helpers : SJ_THIRD_HAND_HELPERS;
		for( Int i = 0; i <= here; ++i )
		{
			try
			{
				hand.threads[ i ] = i == 0 ? new std::thread( sjTaskMain, &hand ) : new std::thread( sjHelperMain, &hand );
			}
			catch( const std::system_error & )
			{
				hand.threads[ i ] = NULL;
				break;
			}
			++hand.numThreads;
		}
		if( hand.numThreads == 0 )
			break;
		++s_sjHandCount;
	}
	DEBUG_LOG(( "SIDEJOBS: the picture has %d hands: the second is a thread with %d helpers, the third one with %d\n",
		s_sjHandCount.load() + 1, s_sjHands[ 0 ].numThreads - 1, s_sjHands[ 1 ].numThreads - 1 ));
}

//-------------------------------------------------------------------------------------------------
void SideJobs::shutdown( void )
{
	if( s_sjHandCount == 0 )
		return;
	wait();
	s_sjQuitting.store( 1, std::memory_order_seq_cst );
	for( Int h = 0; h < s_sjHandCount; ++h )
	{
		SideHand &hand = s_sjHands[ h ];
		{
			std::lock_guard<std::mutex> lock( hand.lock );		// a thread on its way into its wait has seen it, or is woken
		}
		hand.taskCv.notify_all();
		hand.helperCv.notify_all();
		for( Int i = 0; i < hand.numThreads; ++i )
		{
			hand.threads[ i ]->join();
			delete hand.threads[ i ];
			hand.threads[ i ] = NULL;
		}
		hand.numThreads = 0;
	}
	s_sjHandCount = 0;
}

//-------------------------------------------------------------------------------------------------
Bool SideJobs::isReady( void )
{
	return s_sjHandCount > 0;
}

//-------------------------------------------------------------------------------------------------
Bool SideJobs::hasHand( Hand hand )
{
	return (Int)hand < s_sjHandCount;
}

//-------------------------------------------------------------------------------------------------
Bool SideJobs::isSideThread( void )
{
	return t_sjHand != NULL;
}

//-------------------------------------------------------------------------------------------------
UnsignedInt SideJobs::start( TaskFunc task, void *context, Hand which, const char *name, UnsignedInt after )
{
	++s_sjTasksCounted;
	if( s_sjHandCount == 0 )
	{
		task( context );
		return 0;
	}
	s_sjShared.store( ( TheDrawingAsBefore2 & 524288 ) == 0 ? 1 : 0, std::memory_order_relaxed );		// (G429) DRAWING2_AS_BEFORE_SHARED
	const Int h = (Int)which < s_sjHandCount ? (Int)which : s_sjHandCount - 1;
	SideHand &hand = s_sjHands[ h ];
	const UnsignedInt number = hand.task.load( std::memory_order_relaxed ) + 1;		// the main thread's own count
	sjWaitFor( hand, number - SJ_MOST_TASKS );		// (G267) its slot free
	sjTellTimes( hand, number - SJ_MOST_TASKS );
	SideTask &slot = hand.tasks[ number % SJ_MOST_TASKS ];
	slot.func = task;
	slot.context = context;
	slot.name = name;
	slot.after = ( after & SJ_HAND_MASK ) == (UnsignedInt)h ? 0 : after;		// on its own hand it stands behind it already
	{
		// under the lock, so the hand's thread is either in its wait and woken or has not tested the count yet
		std::lock_guard<std::mutex> lock( hand.lock );
		hand.task.store( number, std::memory_order_seq_cst );
	}
	hand.taskCv.notify_one();
	return sjNumber( h, number );
}

//-------------------------------------------------------------------------------------------------
void SideJobs::wait( void )
{
	for( Int h = 0; h < s_sjHandCount; ++h )
		sjWaitFor( s_sjHands[ h ], s_sjHands[ h ].task.load( std::memory_order_relaxed ) );
}

double TheSideJobsWaited = 0.0;		///< (G267) all that the main thread ever waited for them, in seconds: for a test run's log

//-------------------------------------------------------------------------------------------------
void SideJobs::waitFor( UnsignedInt task )
{
	const Int h = (Int)( task & SJ_HAND_MASK );
	if( h < s_sjHandCount )
		sjWaitFor( s_sjHands[ h ], task >> SJ_HAND_BITS );
}

namespace
{
	void sjWaitFor( SideHand &hand, UnsignedInt count )
	{
		// (G280) a number half the range off is one from before the count's top bits were let go of: long over
		const UnsignedInt last = hand.task.load( std::memory_order_relaxed ) & SJ_COUNT_MASK;
		count = hand.task.load( std::memory_order_relaxed ) - ( ( last - count ) & SJ_COUNT_MASK );
		if( sjTaskIsOver( hand, count ) )
			return;
		const std::chrono::steady_clock::time_point began = std::chrono::steady_clock::now();
		UnsignedInt fork = 0;
		for( UnsignedInt spins = 1; !sjTaskIsOver( hand, count ); ++spins )
		{
			const UnsignedInt generation = hand.generation.load( std::memory_order_seq_cst );
			if( generation != fork )
			{
				fork = generation;
				sjRunChunks( hand, generation );
				continue;
			}
			cpuRelax();
			if( ( spins & 1023 ) == 0 )
				std::this_thread::yield();
		}
		const double waited = std::chrono::duration< double >( std::chrono::steady_clock::now() - began ).count();
		if( s_sjTraced )
			sjTrace( hand.tasks[ count % SJ_MOST_TASKS ].name, -1, began, std::chrono::steady_clock::now() );
		s_sjWaitedSeconds += waited;
		TheSideJobsWaited += waited;
		NamedTasks *named = sjNamed( hand.tasks[ count % SJ_MOST_TASKS ].name );
		if( named )
			named->waited += waited;
	}
}

//-------------------------------------------------------------------------------------------------
void SideJobs::parallel_for( Int count, Int granularity, JobFunc fn, void *context )
{
	if( count <= 0 || fn == NULL )
		return;
	if( granularity < 1 )
		granularity = 1;
	SideHand *const hand = t_sjHand;
	if( hand == NULL || count <= granularity || ( s_sjShared.load( std::memory_order_relaxed ) != 0 ? s_sjHands[ 0 ].numThreads : hand->numThreads ) <= 1 )
	{
		for( Int i = 0; i < count; ++i )
			fn( i, context );
		return;
	}
	const UnsignedInt generation = hand->generation.load( std::memory_order_relaxed ) + 1;
	SideForkSlot &slot = hand->forks[ generation & 1 ];
	slot.fn.store( fn, std::memory_order_relaxed );
	slot.context.store( context, std::memory_order_relaxed );
	slot.count.store( count, std::memory_order_relaxed );
	slot.grain.store( granularity, std::memory_order_relaxed );
	hand->itemsDone.store( 0, std::memory_order_relaxed );
	hand->claim.store( (unsigned long long)generation << 32, std::memory_order_relaxed );
	hand->generation.store( generation, std::memory_order_seq_cst );
	sjRunChunks( *hand, generation );
	for( UnsignedInt spins = 1; hand->itemsDone.load( std::memory_order_acquire ) < count; ++spins )
	{
		cpuRelax();
		if( ( spins & 1023 ) == 0 )
			std::this_thread::yield();
	}
}

//-------------------------------------------------------------------------------------------------
void SideJobs::takeCounts( UnsignedInt &tasks, UnsignedInt &waitedMicros )
{
	tasks = s_sjTasksCounted;
	waitedMicros = (UnsignedInt)( s_sjWaitedSeconds * 1000000.0 );
	s_sjTasksCounted = 0;
	s_sjWaitedSeconds = 0.0;
}

//-------------------------------------------------------------------------------------------------
void SideJobs::setTraced( Bool traced )
{
	for( Int h = 0; h < s_sjHandCount; ++h )
		sjTellTimes( s_sjHands[ h ], s_sjHands[ h ].taskDone.load( std::memory_order_acquire ) );
	s_sjTraceBegan = std::chrono::steady_clock::now();
	s_sjTraced = traced;
	s_sjTrace.clear();
}

//-------------------------------------------------------------------------------------------------
Int SideJobs::takeTraced( Traced *into, Int room )
{
	for( Int h = 0; h < s_sjHandCount; ++h )
		sjTellTimes( s_sjHands[ h ], s_sjHands[ h ].taskDone.load( std::memory_order_acquire ) );
	const Int count = (Int)s_sjTrace.size() < room ? (Int)s_sjTrace.size() : room;
	for( Int i = 0; i < count; ++i )
		into[ i ] = s_sjTrace[ i ];
	s_sjTrace.clear();
	return count;
}

//-------------------------------------------------------------------------------------------------
void SideJobs::describeTasks( char *line, size_t bytes )
{
	if( bytes == 0 )
		return;
	line[ 0 ] = 0;
	size_t at = 0;
	for( Int h = 0; h < s_sjHandCount; ++h )
		sjTellTimes( s_sjHands[ h ], s_sjHands[ h ].taskDone.load( std::memory_order_acquire ) );
	for( Int i = 0; i < s_sjNameCount && at < bytes; ++i )
	{
		NamedTasks &named = s_sjNames[ i ];
		if( named.count == 0 )
			continue;
		const int wrote = snprintf( line + at, bytes - at, "%s%s %u, %.3f ms each, waited for %.3f", at ? "; " : "", named.name,
			named.count, named.ran * 1000.0 / named.count, named.waited * 1000.0 / named.count );
		if( wrote > 0 )
			at += (size_t)wrote;
		named.count = 0;
		named.ran = named.waited = 0.0;
	}
}
