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
// Modified 2026 by Olcay Seygan for Zero Hour Reforged; see the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

// FILE: LogicThread.cpp //////////////////////////////////////////////////////////////////////////
// Desc:   LOGIC-THREAD.md phase 1: the tick on its own thread, serialised with the main thread.
////////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"
#include "Common/LogicThread.h"
#include "Common/JobSystem.h"
#include "Common/LogicJobs.h"		// (G56) the logic thread's priority
#include "Common/AudioEventRTS.h"
#include "Common/CriticalSection.h"
#include "Common/EarlyCommandLine.h"
#include "Common/GameAudio.h"
#include "Common/GameEngine.h"
#include "Common/MessageStream.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Drawable.h"
#include "GameClient/GameClient.h"
#include "GameClient/InGameUI.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/View.h"
#include "GameLogic/Object.h"
#include "GameLogic/FPUControl.h"
#include "GameLogic/GameLogic.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <random>
#include <thread>
#include <vector>
#if defined(_WIN32)
#include <eh.h>
#endif

thread_local Bool LogicThread::t_isLogicThread = FALSE;

// (2026-11-25) the logic thread for the profile's sampler (GameEngine.cpp); 0 while there is none
static std::atomic<unsigned long> s_samplerThreadId( 0 );
static unsigned long long s_samplerStackLow = 0, s_samplerStackHigh = 0;
void LogicThread_noteSamplerTarget( unsigned long threadId, unsigned long long stackLow, unsigned long long stackHigh )
{
	s_samplerStackLow = stackLow;
	s_samplerStackHigh = stackHigh;
	s_samplerThreadId.store( threadId );
}
Bool LogicThread_samplerTarget( unsigned long *threadId, unsigned long long *stackLow, unsigned long long *stackHigh )
{
	*threadId = s_samplerThreadId.load();
	*stackLow = s_samplerStackLow;
	*stackHigh = s_samplerStackHigh;
	return *threadId != 0;
}
std::atomic<Int> LogicThread::g_windowOpen( 0 );
std::recursive_mutex LogicThread::g_liveModelLock;
void (*LogicThread::g_beforeTickHasTheModels)( void ) = NULL;		// (G298)

/* (G100) Logging only: the processor the logic thread is on as each tick starts and ends, and the main thread's as
	 each picture starts (W3DDisplay::draw), for the replay profile's PROFILE THREADS line - whether the tick ran on a
	 fast core or a slow one, beside what. */
enum { PROCESSOR_COUNTS = 64 };
static std::atomic<unsigned> s_logicProcessors[ PROCESSOR_COUNTS ];
static std::atomic<unsigned> s_mainProcessors[ PROCESSOR_COUNTS ];
static void countProcessor( std::atomic<unsigned> *counts )
{
#if defined(_WIN32)
	const DWORD processor = GetCurrentProcessorNumber();
	if( processor < PROCESSOR_COUNTS )
		counts[ processor ].fetch_add( 1, std::memory_order_relaxed );
#else
	(void)counts;
#endif
}
void LogicThread_noteMainProcessor( void )
{
	countProcessor( s_mainProcessors );
}
/// the counts since the last call, written as "p:n" pairs (the logic thread's, then the main thread's), and cleared
void LogicThread_takeProcessorCounts( char *logic, Int logicSize, char *main, Int mainSize )
{
	std::atomic<unsigned> *const sets[ 2 ] = { s_logicProcessors, s_mainProcessors };
	char *const outs[ 2 ] = { logic, main };
	const Int sizes[ 2 ] = { logicSize, mainSize };
	for( Int set = 0; set < 2; ++set )
	{
		Int at = 0;
		outs[ set ][ 0 ] = 0;
		for( Int p = 0; p < PROCESSOR_COUNTS; ++p )
		{
			const unsigned n = sets[ set ][ p ].exchange( 0, std::memory_order_relaxed );
			if( n != 0 && at < sizes[ set ] - 16 )
				at += snprintf( outs[ set ] + at, sizes[ set ] - at, " %d:%u", p, n );
		}
	}
}

extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );		// GameLogic.cpp

namespace
{
	typedef std::chrono::steady_clock LogicClock;

	Bool						s_enabled = FALSE;
	/* A pointer, so a process that ends without ~GameEngine (a RELEASE_CRASH, exit() from a menu)
		 does not run a joinable std::thread's destructor at static teardown, which is std::terminate. */
	std::thread			*s_thread = NULL;

	/* One request and one answer, both under s_lock.  The main thread sets s_tickPending and waits
		 for s_tickDone; the logic thread waits for s_tickPending, runs the tick, sets s_tickDone.  The
		 lock's release and acquire on each side is what publishes everything the other thread wrote
		 before it, which is the whole of the memory model phase 1 needs: one thread runs at a time. */
	std::mutex								s_lock;
	std::condition_variable		s_wakeCv;
	std::condition_variable		s_doneCv;
	Bool											s_tickPending = FALSE;
	Bool											s_tickDone = FALSE;
	Bool											s_quitting = FALSE;
	std::exception_ptr				s_error;
	Real											s_tickMS = 0.0f;		///< the tick as the logic thread timed it
	/* R3's park, under s_lock too: the render inside the window beside a tick (set as startOverlap hands
		 the tick over, cleared as waitOverlap starts to wait), and the tick asking it to close (parkRender). */
	std::condition_variable		s_parkCv;
	Bool											s_renderBeside = FALSE;
	Bool											s_parkWanted = FALSE;
	/* (G129) the work between two ticks, under s_lock too; the flag also on its own, for a reader that only wants to know
		 that nothing runs.  An error of it is the next tick's. */
	std::condition_variable		s_betweenCv;
	std::atomic<Bool>					s_betweenRunning( FALSE );
	std::exception_ptr				s_betweenError;
	LogicClock::time_point		s_tickHandedAt;				///< when the tick now pending was handed over
	// logging only, the logic thread's own: a BETWEEN TICKS line every ten seconds
	struct BetweenStats { Int runs, late; double ms, lateMS, worst; };
	BetweenStats							s_between = { 0, 0, 0.0, 0.0, 0.0 };
	LogicClock::time_point		s_betweenWindowStart;
	Bool											s_betweenWindowStarted = FALSE;

	/* (G155, exact) The last stretch before a tick.  The main thread says early in its pass that a tick is coming (prepareOverlap),
		 some three or four milliseconds before it hands it over, and the logic thread wakes then: it reads what the tick begins with
		 into its own processor's memory (GameLogic::readAheadOfTick) and stays awake until the tick is there.  Woken by the handoff
		 itself it lay down on one processor and got up on another for nine ticks of ten, with nothing of the game in that one's
		 memory, and every tick began by waiting for it.  The reading counts as work between two ticks (s_betweenRunning).
		 "34:N" in a replay profile: 1 woken early, 2 and reading, 0 neither. */
	Bool											s_readyWanted = FALSE;			///< under s_lock
	std::function<void()>			s_readingWork;							///< (G351) under s_lock: readBetweenTicks' work, still to be begun
	std::atomic<Bool>					s_readingOnly( FALSE );			///< (G351) what runs between the ticks (s_betweenRunning) is that work: it writes nothing
	std::atomic<Bool>					s_tickThere( FALSE );				///< s_tickPending, for the thread that waits awake
	volatile UnsignedInt			s_readySum = 0;							// so that the reads are not left out
	struct ReadyStats { Int runs, gaveUp, late; double readMS, awakeMS; };
	ReadyStats								s_ready = { 0, 0, 0, 0.0, 0.0 };		// logging only, the logic thread's own
	LogicClock::time_point		s_readyWindowStart;
	Bool											s_readyWindowStarted = FALSE;

	// Written by the logic thread only, read by the main thread after a handoff has published them.
	Int64				s_census[ LogicThread::CENSUS_COUNT ] = { 0 };

	// Main thread only.
	Int					s_threadedTicks = 0;
	Int					s_inlineTicks = 0;
	Real				s_handoffTotalMS = 0.0f;
	Real				s_handoffMaxMS = 0.0f;
	// The handoff in microseconds, one bucket each up to a millisecond; the last bucket is everything past it.
	const Int		HANDOFF_BUCKETS = 1001;
	Int					s_handoffHistogram[ HANDOFF_BUCKETS ] = { 0 };

	// phase 3 step 2: reads of logic state from inside the overlap window, and how many windows there were
	std::atomic<Int64>	s_windowReads[ LogicThread::WINDOW_COUNT ];
	Int64				s_windows = 0;
	const char *const WINDOW_NAMES[ LogicThread::WINDOW_COUNT ] =
	{
		"drawableobject", "findobject", "objectlist", "logicframe", "thing", "shroud", "partition",
		"terrain", "player", "radarobject", "drawablefield", "playerstate", "partitioniterate", "audiohandle"
	};

	// step 3b, main thread only: the pass's first tick due and allowed beside the render (prepareOverlap),
	// handed over (the window open), waited for (the window closed), flushed, and the times of the last one
	Bool				s_overlapWanted = FALSE;
	Bool				s_overlapRunning = FALSE;
	Bool				s_overlapDone = FALSE;
	Bool				s_overlapTaken = FALSE;
	std::exception_ptr	s_overlapError;
	LogicClock::time_point	s_overlapStart;
	Real				s_overlapTickMS = 0.0f;
	Real				s_tickMeanMS = 0.0f;			///< (G349) of the last thirty or so
	Real				s_overlapSyncMS = 0.0f;		///< how far into the pass this tick started
	Real				s_overlapWaitMS = 0.0f;
	Int					s_overlappedTicks = 0;
	Real				s_overlapWaitTotalMS = 0.0f;
	Int					s_extraPictures = 0;		///< phase 4: pictures drawn again while a tick ran on (closeOrDrawAgain)
	Int					s_windowExtraPictures = 0;	///< (G56) the ones of the window open now
	Int					s_drawAgainMost = -2;		///< (G56) at most so many a window, -1 as many as fit; -2 not read yet
	// the wait in tenths of a millisecond up to 50, the last bucket everything past it
	const Int		WAIT_BUCKETS = 501;
	Int					s_waitHistogram[ WAIT_BUCKETS ] = { 0 };

	// -logicthread 2: 1 with a jitter on both sides of the handoff, so the races step 3 must not have
	// meet more orders.  A generator per thread and of its own: nothing here may touch a game stream.
	Int					s_mode = 0;
	void jitter( void )
	{
		if( s_mode < 2 )
			return;
		static thread_local std::minstd_rand random( (unsigned)LogicClock::now().time_since_epoch().count() );
		std::this_thread::sleep_for( std::chrono::microseconds( random() % 2000 ) );
	}

	const char *const CHANNEL_NAMES[ LogicThread::CENSUS_COUNT ] =
	{
		"drawable", "modelcondition", "audio", "ingameui", "controlbar", "tacticalview", "radar",
		"fxlist", "terrainvisual", "particles", "gameclient", "eva", "newdrawable", "clientrandom",
		"ghost", "messagestream", "display", "jobs", "ondemandflush", "observerlookat",
		"drawablepush", "destroydrawable", "audioread", "clientread", "assetload", "assetloadinwindow",
		"livemodellock"
	};

	// M5: what the tick asked of the audio, the FX lists and the particle systems, in call order.
	// Filled inside the tick, run and emptied by flushAfterTick; one thread touches it at a time.
	std::vector< std::function<void()> > s_effects;

	// M6: the camera calls of the tick, see callViewAfterTick
	std::vector< std::function<void()> > s_viewCalls;

	// M7: what the tick reads of the client, see LogicThread::ClientBlock
	LogicThread::ClientBlock s_block;

	/* The sync point: the main thread, before the tick, with every call the last tick queued already
		 run.  So the block holds what the tick's first read of the client would have returned. */
	void captureClientBlock( void )
	{
		s_block.selection.clear();
		const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
		for( DrawableListCIt it = selected->begin(); it != selected->end(); ++it )
		{
			LogicThread::SelectedEntry entry = { (*it)->getID(), (*it)->getObject()->getID() };
			s_block.selection.push_back( entry );
		}
		s_block.frameSelectionChanged = TheInGameUI->getFrameSelectionChanged();
		s_block.observerLookAt = TheControlBar->getObserverLookAtPlayer();
		{
			// (G30) while the player flies the menu's camera, the shell map's scripts ask after their own tour
			TourCameraScope tour;
			s_block.cameraFrozen = TheTacticalView->isTimeFrozen();
			s_block.cameraMoving = TheTacticalView->isCameraMoving();
			s_block.cameraBlurring = TheTacticalView->isCameraMotionBlurring();
		}
		TheAudio->captureForLogic();
	}

	void runViewCalls( void )
	{
		// swapped out first: a call that queues another (none does today) waits for the next run
		std::vector< std::function<void()> > calls;
		calls.swap( s_viewCalls );
		// (G30) while the player flies the menu's camera, the scripts' camera calls move the tour under it
		TourCameraScope tour;
		for( size_t i = 0; i < calls.size(); ++i )
			calls[ i ]();
	}

	/* Everything a tick left for the main thread, in the order it has to run: the drawables' work first
		 (M1, M3, M4 builds the render objects of the drawables the tick made), the camera (M6), then the
		 effects (M5, and M6's interface, radar, EVA, display and terrain pushes), which attach to those
		 drawables and read their bones, then the deletion of the drawables the tick destroyed, whose
		 bones a death effect may still have read, then the control bar (M2). */
	/* (G110c) the after-tick flush in its parts, a LOGICTHREAD TAIL line every ten seconds: per flush the time linking the
		 tick's drawables, the drawables' queued work (how many), the camera calls, the effects (how many), deleting the
		 destroyed drawables and the control bar's calls.  Main thread only.  Logging only. */
	struct TailParts
	{
		double link, work, view, effects, destroy, bar;
		Int flushes;
		double workItems, effectItems;
	};
	TailParts s_tail = { 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	LogicClock::time_point s_tailWindowStart;
	Bool s_tailWindowStarted = FALSE;
	inline double tailMS( const LogicClock::time_point &a, const LogicClock::time_point &b )
	{
		return std::chrono::duration<double, std::milli>( b - a ).count();
	}

	void flushAfterTick( void )
	{
		const LogicClock::time_point t0 = LogicClock::now();
		// M7: the frame the tick ran, which it used to hand the client itself; a tick that started a map
		// ran frame 0 after the load, one that cleared the game left 0
		TheGameClient->setFrame( TheGameLogic->getFrameForClient() );
		// phase 3: the client's list and lookup take what the tick made and destroyed, before anything
		// below looks a drawable up
		TheGameClient->linkDrawablesOfTick();
		const LogicClock::time_point t1 = LogicClock::now();
		const Int workItems = Drawable::pendingClientWorkCount();
		Drawable::flushPendingClientWork();
		const LogicClock::time_point t2 = LogicClock::now();
		runViewCalls();
		const LogicClock::time_point t3 = LogicClock::now();
		// an effect queues nothing more: none of them runs inside a tick.  Swapped out first, as the view
		// calls are: an effect that pumps a frame (a modal message box) or throws ran the effects before it
		// a second time, and an appended message twice was a double delete in the message stream
		std::vector< std::function<void()> > effects;
		effects.swap( s_effects );
		for( size_t i = 0; i < effects.size(); ++i )
			effects[ i ]();
		AudioEventRTS::forgetHeldCallers();
		const LogicClock::time_point t4 = LogicClock::now();
		TheGameClient->flushDestroyedDrawables();
		const LogicClock::time_point t5 = LogicClock::now();
		ControlBar::flushLogicCalls();
		const LogicClock::time_point t6 = LogicClock::now();

		if( !s_tailWindowStarted )
		{
			s_tailWindowStarted = TRUE;
			s_tailWindowStart = t0;
		}
		s_tail.link += tailMS( t0, t1 );
		s_tail.work += tailMS( t1, t2 );
		s_tail.view += tailMS( t2, t3 );
		s_tail.effects += tailMS( t3, t4 );
		s_tail.destroy += tailMS( t4, t5 );
		s_tail.bar += tailMS( t5, t6 );
		s_tail.workItems += workItems;
		s_tail.effectItems += (double)effects.size();
		++s_tail.flushes;
#ifdef DEBUG_LOGGING
		if( std::chrono::duration<double>( t6 - s_tailWindowStart ).count() >= 10.0 )
		{
			const double n = (double)s_tail.flushes;
			DEBUG_LOG(( "LOGICTHREAD TAIL frame %u: %d flushes, a flush %.2f ms: link %.2f, drawables' work %.2f (%.0f drawables), camera %.2f, effects %.2f (%.0f), destroyed %.2f, control bar %.2f\n",
				TheGameLogic ? TheGameLogic->getFrame() : 0, s_tail.flushes,
				( s_tail.link + s_tail.work + s_tail.view + s_tail.effects + s_tail.destroy + s_tail.bar ) / n,
				s_tail.link / n, s_tail.work / n, s_tail.workItems / n, s_tail.view / n, s_tail.effects / n,
				s_tail.effectItems / n, s_tail.destroy / n, s_tail.bar / n ));
			s_tail.link = s_tail.work = s_tail.view = s_tail.effects = s_tail.destroy = s_tail.bar = 0.0;
			s_tail.workItems = s_tail.effectItems = 0.0;
			s_tail.flushes = 0;
			s_tailWindowStart = t6;
		}
#endif
	}

	Real elapsedMS( LogicClock::time_point a, LogicClock::time_point b )
	{
		return std::chrono::duration<Real, std::milli>( b - a ).count();
	}

#if defined(_WIN32)
	/* WinMain's _set_se_translator covers only the thread that set it.  Without it here a fault in the
		 tick reached the catch below as a bare structured exception and the dump showed the main thread's
		 stack after the rethrow, not the fault's. */
	_se_translator_function s_seTranslator = NULL;
#endif

	/// (G129) the work between this tick and the next, on the logic thread; the main thread goes on beside it
	void runBetweenTicks( void )
	{
		const LogicClock::time_point t0 = LogicClock::now();
		std::exception_ptr error;
		try
		{
			TheGameLogic->workBetweenTicks();
		}
		catch( ... )
		{
			error = std::current_exception();
		}
		const LogicClock::time_point t1 = LogicClock::now();
		Bool late;
		LogicClock::time_point handedAt;
		{
			std::lock_guard<std::mutex> lock( s_lock );
			s_betweenError = error;
			s_betweenRunning.store( s_readyWanted );		// (G155) the reading before the tick is still to come
			late = s_tickPending;
			handedAt = s_tickHandedAt;
		}
		s_betweenCv.notify_all();

		if( !s_betweenWindowStarted )
		{
			s_betweenWindowStarted = TRUE;
			s_betweenWindowStart = t0;
		}
		const double ms = std::chrono::duration<double, std::milli>( t1 - t0 ).count();
		++s_between.runs;
		s_between.ms += ms;
		if( ms > s_between.worst )
			s_between.worst = ms;
		if( late )
		{
			++s_between.late;
			s_between.lateMS += std::max( 0.0, std::chrono::duration<double, std::milli>( t1 - handedAt ).count() );
		}
#ifdef DEBUG_LOGGING
		if( std::chrono::duration<double>( t1 - s_betweenWindowStart ).count() >= 10.0 )
		{
			DEBUG_LOG(( "BETWEEN TICKS frame %u: after %d ticks, %.2f ms each, the longest %.1f ms; %d times the next tick was there first and waited, %.1f ms in all\n",
				TheGameLogic->getFrame(), s_between.runs, s_between.ms / s_between.runs, s_between.worst, s_between.late, s_between.lateMS ));
			const BetweenStats none = { 0, 0, 0.0, 0.0, 0.0 };
			s_between = none;
			s_betweenWindowStart = t1;
		}
#endif
	}

	/// (G155) see s_readyWanted: 0 off, 1 awake early, 3 and reading; 7 (G158) and the helpers fetching the units' memory first,
	/// which gave nothing (12.07 ms a tick with it and without)
	Int readyParts( void )
	{
		static Int s_parts = -1;
		if( s_parts < 0 )
		{
			std::vector< UnsignedInt > values;
			s_parts = ( GameLogic_autoTestCode( 34, &values ) && !values.empty() ) ? (Int)values.back() : 3;
		}
		return s_parts;
	}

	/// (G155) on the logic thread, a tick on its way: read what it begins with, then wait for it awake
	void getReady( void )
	{
		JobSystem::placeThisThread();
		const LogicClock::time_point t0 = LogicClock::now();
		std::exception_ptr error;
		if( readyParts() & 2 )
		{
			try
			{
				s_readySum = TheGameLogic->readAheadOfTick( ( readyParts() & 4 ) != 0 );
			}
			catch( ... )
			{
				error = std::current_exception();
			}
		}
		const LogicClock::time_point t1 = LogicClock::now();
		{
			std::lock_guard<std::mutex> lock( s_lock );
			if( error && !s_betweenError )
				s_betweenError = error;
			s_betweenRunning.store( s_readyWanted );
		}
		s_betweenCv.notify_all();

		// the head of a pass is three or four milliseconds; a pass that hands no tick over after all lets it sleep again
		const double LONGEST_AWAKE_MS = JobSystem::workerCount() >= 11 ? 8.0 : 0.0;		// with fewer than twelve processors the picture's helpers need this one
		LogicClock::time_point t2 = t1;
		Bool there = s_tickThere.load( std::memory_order_acquire );
		while( !there && std::chrono::duration<double, std::milli>( t2 - t1 ).count() < LONGEST_AWAKE_MS )
		{
			for( Int i = 0; i < 16; ++i )
#if defined(_WIN32)
				YieldProcessor();
#else
				std::this_thread::yield();
#endif
			there = s_tickThere.load( std::memory_order_acquire );
			t2 = LogicClock::now();
		}

		if( !s_readyWindowStarted )
		{
			s_readyWindowStarted = TRUE;
			s_readyWindowStart = t0;
		}
		++s_ready.runs;
		s_ready.readMS += std::chrono::duration<double, std::milli>( t1 - t0 ).count();
		s_ready.awakeMS += std::chrono::duration<double, std::milli>( t2 - t1 ).count();
		if( !there )
			++s_ready.gaveUp;
#ifdef DEBUG_LOGGING
		if( std::chrono::duration<double>( t2 - s_readyWindowStart ).count() >= 10.0 )
		{
			DEBUG_LOG(( "READY FOR THE TICK frame %u: %d times woken before it (and %d too late), reading %.2f ms, then awake %.2f ms until it came; %d times it did not\n",
				TheGameLogic->getFrame(), s_ready.runs, s_ready.late, s_ready.readMS / s_ready.runs, s_ready.awakeMS / s_ready.runs, s_ready.gaveUp ));
			const ReadyStats none = { 0, 0, 0, 0.0, 0.0 };
			s_ready = none;
			s_readyWindowStart = t2;
		}
#endif
	}

	void threadMain( void )
	{
#if defined(_WIN32)
		_set_se_translator( s_seTranslator );
		// (2026-11-25) for the profile's sampler of the logic thread: who this thread is and where its stack is
		{
			ULONG_PTR low = 0, high = 0;
			GetCurrentThreadStackLimits( &low, &high );
			LogicThread_noteSamplerTarget( (unsigned long)GetCurrentThreadId(), (unsigned long long)low, (unsigned long long)high );
		}
#endif
		LogicThread::t_isLogicThread = TRUE;
		// GameLogic::update sets it again on entry; a new thread starts on the CRT default.
		setFPMode();
		// (G56) before the render's helpers when both want a processor (LogicJobs::priorityMode)
		LogicJobs::raiseThisThread( TRUE );

		for( ;; )
		{
			Bool ready;
			std::function<void()> readingWork;
			{
				std::unique_lock<std::mutex> lock( s_lock );
				s_wakeCv.wait( lock, []{ return s_tickPending || s_quitting || s_readyWanted || s_readingWork; } );
				if( s_quitting )
					break;
				readingWork.swap( s_readingWork );		// (G351) before the tick, if one is there by now
			}
			if( readingWork )
			{
				LogicThread::t_ofReadingWork = TRUE;
				try
				{
					readingWork();
				}
				catch( ... )
				{
					// the work tells its own errors
				}
				LogicThread::t_ofReadingWork = FALSE;
				{
					std::lock_guard<std::mutex> lock( s_lock );
					if( s_tickPending )
						s_readyWanted = FALSE;		// the tick is there: nothing is read ahead for it any more
					s_betweenRunning.store( s_readyWanted );
					s_readingOnly.store( FALSE );
				}
				s_betweenCv.notify_all();
				continue;
			}
			{
				std::unique_lock<std::mutex> lock( s_lock );
				if( s_quitting )
					break;
				ready = !s_tickPending;
				if( !ready )
				{
					s_tickPending = FALSE;
					s_tickThere.store( FALSE, std::memory_order_relaxed );
					if( s_readyWanted )
					{
						s_betweenRunning.store( FALSE );		// (G155) the tick was there first
						s_betweenCv.notify_all();
						++s_ready.late;
					}
				}
				s_readyWanted = FALSE;
			}
			if( ready )
			{
				getReady();		// (G155)
				continue;
			}
			// (2026-11-25) off the main thread's core when the job system gives it one of its own
			JobSystem::placeThisThread();
			jitter();

			countProcessor( s_logicProcessors );		// (G100) logging only
			const LogicClock::time_point t0 = LogicClock::now();
			std::exception_ptr error;
			if( s_betweenError )
			{
				error = s_betweenError;			// (G129) the work before this tick failed: the main thread hears of it now
				s_betweenError = NULL;
			}
			else
			try
			{
				TheGameLogic->UPDATE();
			}
			catch( ... )
			{
				error = std::current_exception();
			}
			const LogicClock::time_point t1 = LogicClock::now();
			countProcessor( s_logicProcessors );		// (G100) logging only

			const Bool between = !error && TheGameLogic->hasWorkBetweenTicks();		// (G129)
			{
				std::lock_guard<std::mutex> lock( s_lock );
				s_error = error;
				s_tickMS = elapsedMS( t0, t1 );
				s_tickDone = TRUE;
				if( between )
					s_betweenRunning.store( TRUE );
			}
			s_doneCv.notify_one();
			if( between )
				runBetweenTicks();
		}
	}

	/* A tick that starts or ends a map builds the load screen, pushes shell windows, pumps the window
		 messages and creates every render object of the map on the device.  The plan's invariant puts
		 loading and teardown at the sync point with the logic thread parked, and in phase 1 that means
		 these ticks run where they always ran. */
	Bool tickNeedsMainThread( void )
	{
		return TheGameLogic->isNewGamePending()
			|| TheCommandList->containsMessageOfType( GameMessage::MSG_NEW_GAME )
			|| TheCommandList->containsMessageOfType( GameMessage::MSG_CLEAR_GAME_DATA );
	}

	Int handoffPercentileMicros( Real fraction )
	{
		const Int want = (Int)( s_threadedTicks * fraction );
		Int seen = 0;
		for( Int i = 0; i < HANDOFF_BUCKETS; ++i )
		{
			seen += s_handoffHistogram[ i ];
			if( seen > want )
				return i;
		}
		return HANDOFF_BUCKETS - 1;
	}

}  // anonymous namespace

//-------------------------------------------------------------------------------------------------
void LogicThread::noteCensus( Channel channel )
{
	++s_census[ channel ];
	// R3: a load beside the render touches the asset manager and the reference counts the render uses;
	// one with the window closed has the main thread waiting.  A stale relaxed read only counts too many.
	if( channel == CENSUS_ASSET_LOAD && g_windowOpen.load( std::memory_order_relaxed ) )
		++s_census[ CENSUS_ASSET_LOAD_IN_WINDOW ];
}

//-------------------------------------------------------------------------------------------------
void LogicThread::noteWindow( WindowRead read )
{
	s_windowReads[ read ].fetch_add( 1, std::memory_order_relaxed );
}

//-------------------------------------------------------------------------------------------------
/* The handshake runs under s_lock, never on g_windowOpen's relaxed stores: the main thread clears
	 s_renderBeside in waitOverlap after its last render call, so the lock's release and acquire publish
	 everything the render did before the tick goes on, and the main thread then waits for the tick.

	 No deadlock.  The tick waits only for the main thread to reach waitOverlap, which it does when the
	 picture it is drawing ends (closeOrDrawAgain sees s_parkWanted and closes) or at once between
	 pictures.  Inside the window the main thread waits on nothing of the tick's but g_liveModelLock (the
	 shadow pass's pose fork, W3DVolumetricShadow.cpp), released before End_Render, and the tick parks
	 before it takes that lock (TickReachesLiveModels), never while it holds it. */
/* (G110) how long the tick waits for the render to park, and what asked (template bone caches, an animation's first
	 load, a live model's bones): a PARK line for a wait of 3 ms or more, and every ten seconds of parks a LOGICTHREAD PARK
	 line with the count, the time waited in all and the worst.  Written and read on the logic thread only.  Logging only. */
static Int			s_parkCount = 0;
static double		s_parkTotalMS = 0.0, s_parkWorstMS = 0.0;
static const char *s_parkWorstWhy = NULL;
static LogicClock::time_point s_parkWindowStart;
static Bool			s_parkWindowStarted = FALSE;
static void noteParkWait( const LogicClock::time_point &t0, const LogicClock::time_point &t1, const char *why )
{
	const double ms = std::chrono::duration<double, std::milli>( t1 - t0 ).count();
	if( !s_parkWindowStarted )
	{
		s_parkWindowStarted = TRUE;
		s_parkWindowStart = t0;
	}
	++s_parkCount;
	s_parkTotalMS += ms;
	if( ms > s_parkWorstMS )
	{
		s_parkWorstMS = ms;
		s_parkWorstWhy = why;
	}
#ifdef DEBUG_LOGGING
	static Int s_parkLines = 0;
	if( ms >= 3.0 && ++s_parkLines <= 2000 )
		DEBUG_LOG(( "PARK frame %u: the tick waited %.1f ms for the render (%s)\n", TheGameLogic ? TheGameLogic->getFrame() : 0,
			ms, why ? why : "?" ));
	if( std::chrono::duration<double>( t1 - s_parkWindowStart ).count() >= 10.0 )
	{
		DEBUG_LOG(( "LOGICTHREAD PARK frame %u: %d parks in %.0f s, %.1f ms waited in all, the worst %.1f ms (%s)\n",
			TheGameLogic ? TheGameLogic->getFrame() : 0, s_parkCount,
			std::chrono::duration<double>( t1 - s_parkWindowStart ).count(), s_parkTotalMS, s_parkWorstMS,
			s_parkWorstWhy ? s_parkWorstWhy : "?" ));
		s_parkCount = 0;
		s_parkTotalMS = s_parkWorstMS = 0.0;
		s_parkWorstWhy = NULL;
		s_parkWindowStart = t1;
	}
#endif
}

void LogicThread::parkRender( const char *why )
{
	if( !t_isLogicThread )
		return;
	std::unique_lock<std::mutex> lock( s_lock );
	if( !s_renderBeside )
		return;
	const LogicClock::time_point t0 = LogicClock::now();
	s_parkWanted = TRUE;
	s_doneCv.notify_one();		// the main thread may be in tickOutlastsNextPicture
	s_parkCv.wait( lock, []{ return !s_renderBeside; } );
	lock.unlock();
	noteParkWait( t0, LogicClock::now(), why );
}

//-------------------------------------------------------------------------------------------------
LogicThread::TickReachesLiveModels::TickReachesLiveModels( void ) : m_locked( t_isLogicThread )
{
	if( !m_locked )
		return;
	noteCensus( CENSUS_LIVE_MODEL_LOCK );
	// the flush behind the reach can build render objects, add them to the scene and load from the asset
	// manager, and the bone read poses the live model: none of it beside the render
	parkRender( "live model" );
	g_liveModelLock.lock();
}

//-------------------------------------------------------------------------------------------------
LogicThread::TickReachesLiveModels::~TickReachesLiveModels( void )
{
	if( !m_locked )
		return;
	g_liveModelLock.unlock();
}

//-------------------------------------------------------------------------------------------------
/* (G109) the serial part of a pass: from the moment the main thread saw a tick beside the render finish (waitOverlap)
	 to the moment it hands the next one over (startOverlap) the logic thread has nothing to do - the client work after
	 the tick, the next pass's client update before its draw, the message stream and the pacer.  A late 56-AI match spends
	 about a fifth of every pass there.  Every ten seconds a LOGICTHREAD SERIAL line: the gap's mean, the part of it that
	 was the next pass's head (pass start to handoff), the tick's and the wait's means.  Logging only. */
static LogicClock::time_point	s_lastTickSeenDone;
static Bool									s_lastTickSeenDoneValid = FALSE;
static double						s_serialGapTotalMS = 0.0, s_serialHeadTotalMS = 0.0, s_serialTickTotalMS = 0.0, s_serialWaitTotalMS = 0.0;
static Int							s_serialGaps = 0;
static LogicClock::time_point	s_serialWindowStart;
static Bool							s_serialWindowStarted = FALSE;
static void noteSerialGap( const LogicClock::time_point &now, Real headMS )
{
	if( !s_serialWindowStarted )
	{
		s_serialWindowStarted = TRUE;
		s_serialWindowStart = now;
	}
	if( s_lastTickSeenDoneValid )
	{
		const Real gapMS = (Real)std::chrono::duration<double, std::milli>( now - s_lastTickSeenDone ).count();
		if( gapMS >= 0.0f && gapMS < 1000.0f )		// a pause, a menu, a load is not a pass
		{
			s_serialGapTotalMS += gapMS;
			s_serialHeadTotalMS += headMS;
			s_serialTickTotalMS += s_overlapTickMS;
			s_serialWaitTotalMS += s_overlapWaitMS;
			++s_serialGaps;
		}
	}
	s_lastTickSeenDoneValid = FALSE;
#ifdef DEBUG_LOGGING
	if( std::chrono::duration<double>( now - s_serialWindowStart ).count() >= 10.0 && s_serialGaps > 0 )
	{
		DEBUG_LOG(( "LOGICTHREAD SERIAL frame %u: %d passes, the logic thread idle between ticks %.2f ms a pass (of it the pass's head before the handoff %.2f, the tail after the last tick %.2f) | tick %.2f, the render's wait for it %.2f\n",
			TheGameLogic ? TheGameLogic->getFrame() : 0, s_serialGaps, s_serialGapTotalMS / s_serialGaps, s_serialHeadTotalMS / s_serialGaps,
			( s_serialGapTotalMS - s_serialHeadTotalMS ) / s_serialGaps, s_serialTickTotalMS / s_serialGaps, s_serialWaitTotalMS / s_serialGaps ));
		s_serialGapTotalMS = s_serialHeadTotalMS = s_serialTickTotalMS = s_serialWaitTotalMS = 0.0;
		s_serialGaps = 0;
		s_serialWindowStart = now;
	}
#endif
}

/* Step 3b: the pass's first tick to the logic thread, at the sync point's end.  Everything the render
	 reads of logic was taken before this (takeReadsForRender), and the client block the tick reads is
	 taken here, as runTick takes it. */
static void startOverlap( void )
{
	if( tickNeedsMainThread() )
		return;
	captureClientBlock();
	TheGameClient->setFrame( TheGameLogic->getFrame() );
	TheGameLogic->growObjectLookupForTick();
	jitter();
	s_overlapSyncMS = GameEngine_msSincePassStart();
	s_overlapStart = LogicClock::now();
	noteSerialGap( s_overlapStart, s_overlapSyncMS );		// (G109) the logic thread's idle time since the last tick
	// open before the tick wakes, so nothing the main thread does beside it reads as outside the window
	LogicThread::g_windowOpen.store( 1, std::memory_order_relaxed );
	{
		std::lock_guard<std::mutex> lock( s_lock );
		s_tickPending = TRUE;
		s_tickHandedAt = s_overlapStart;		// (G129) logging only
		s_renderBeside = TRUE;
		s_tickThere.store( TRUE, std::memory_order_release );		// (G155)
	}
	s_wakeCv.notify_one();
	s_overlapRunning = TRUE;
}

//-------------------------------------------------------------------------------------------------
void LogicThread::finishBetweenTicks( void )
{
	if( t_isLogicThread || t_ofReadingWork || !s_betweenRunning.load() )
		return;
	std::unique_lock<std::mutex> lock( s_lock );
	s_betweenCv.wait( lock, []{ return !s_betweenRunning.load(); } );
}

//-------------------------------------------------------------------------------------------------
/* (G351) */
thread_local Bool LogicThread::t_ofReadingWork = FALSE;

void LogicThread::finishWritesBetweenTicks( void )
{
	if( !s_readingOnly.load() )
		finishBetweenTicks();
}

void LogicThread::readBetweenTicks( const std::function<void()> &work )
{
	finishBetweenTicks();
	if( !runsBesidePictures() )
	{
		work();
		return;
	}
	{
		std::lock_guard<std::mutex> lock( s_lock );
		s_readingWork = work;
		s_readingOnly.store( TRUE );
		s_betweenRunning.store( TRUE );
	}
	s_wakeCv.notify_one();
}

//-------------------------------------------------------------------------------------------------
Bool LogicThread::isTickThere( void )
{
	return s_tickThere.load( std::memory_order_relaxed );
}

//-------------------------------------------------------------------------------------------------
static void waitOverlap( void )
{
	struct SerialGapEnd { ~SerialGapEnd() { s_lastTickSeenDone = LogicClock::now(); s_lastTickSeenDoneValid = TRUE; } } serialGapEnd;
	const LogicClock::time_point t0 = LogicClock::now();
	std::exception_ptr error;
	Real tickMS;
	{
		std::unique_lock<std::mutex> lock( s_lock );
		// the render is done with the window: a tick parked in parkRender goes on with this thread waiting
		s_renderBeside = FALSE;
		s_parkWanted = FALSE;
		s_parkCv.notify_one();
		s_doneCv.wait( lock, []{ return s_tickDone; } );
		s_tickDone = FALSE;
		error = s_error;
		s_error = NULL;
		tickMS = s_tickMS;
	}
	const LogicClock::time_point t1 = LogicClock::now();
	jitter();
	// as runTick: the main thread's FPU as an inline tick leaves it
	setFPMode();

	s_overlapRunning = FALSE;
	s_overlapDone = TRUE;
	s_overlapError = error;
	s_overlapTickMS = tickMS;
	s_tickMeanMS += ( tickMS - s_tickMeanMS ) / 32.0f;		// (G349)
	s_overlapWaitMS = elapsedMS( t0, t1 );
	++s_overlappedTicks;
	s_overlapWaitTotalMS += s_overlapWaitMS;
	Int bucket = (Int)( s_overlapWaitMS * 10.0f );
	if( bucket >= WAIT_BUCKETS )
		bucket = WAIT_BUCKETS - 1;
	++s_waitHistogram[ bucket ];
}

//-------------------------------------------------------------------------------------------------
void LogicThread::OverlapWindow::open( Bool mayOverlap )
{
	if( mayOverlap && s_overlapWanted )
		startOverlap();
	s_overlapWanted = FALSE;
	s_windowExtraPictures = 0;
	m_open = TRUE;
	++s_windows;
	g_windowOpen.store( 1, std::memory_order_relaxed );
}

//-------------------------------------------------------------------------------------------------
/* Behind the clock the next tick is due the whole time, so the rule in closeOrDrawAgain never draws
	 again and the eye waits on the tick: sync + a 13 ms tick is an 18 ms frame on the 2000 object crowd
	 with 4 ms of picture in it.  Wait for the tick only as long as the sync point and a picture still
	 fit in a 60 Hz frame after it, then draw once more, timed to end as the last tick's length says this
	 one does, since a picture still going when the tick ends holds the next tick up.  A picture that
	 fills the frame by itself (a slow card) gains nothing from a second one.  A present that waits for
	 the refresh never gets one either: the sync point ate the start of that refresh, so the picture's
	 own length looks like room, and the second picture's whole refresh halved the game's speed. */
static Bool tickOutlastsNextPicture( Real pictureMS )
{
#if defined(_WIN32)
	const Bool presentWaitsForRefresh = TheGlobalData->m_vsync;
#else
	const Bool presentWaitsForRefresh = TRUE;	// the SDL GPU swapchain's VSYNC, whatever was asked for
#endif
	if( presentWaitsForRefresh || !TheGameEngine->isPassPacedByClock() )
		return FALSE;
	const Real PICTURE_BUDGET_MS = 15.0f;		// 16.7 less the flush and the sync point's slower passes
	if( pictureMS >= PICTURE_BUDGET_MS )
		return FALSE;
	const Real latestStartMS = PICTURE_BUDGET_MS - s_overlapSyncMS - pictureMS;
	const Real tickLeftMS = s_overlapTickMS - elapsedMS( s_overlapStart, LogicClock::now() );
	const Real startMS = tickLeftMS <= latestStartMS ? latestStartMS : std::min( latestStartMS, tickLeftMS - pictureMS );
	// whole microseconds: a float duration added to the steady clock rounds away the wait
	const std::chrono::microseconds wait( (long long)( std::max( startMS, 0.0f ) * 1000.0f ) );
	std::unique_lock<std::mutex> lock( s_lock );
	return !s_doneCv.wait_for( lock, wait, []{ return s_tickDone || s_parkWanted; } );
}

//-------------------------------------------------------------------------------------------------
/* (2026-12-14, G56) How many pictures a window may draw again while its tick runs on:
	 `-drawagain <n>` (-1: as many as fit, the way it was before G56b), else the replay profile's "86:N"
	 (99 for as many as fit), else one.  Every one of them forks the render to its helpers beside the tick,
	 and a slow tick is the game running slowly.  Measured on a 48-player match late on (frames 40,000
	 to 41,200, through the watched player's eyes): as many as fit, 3.6 pictures a tick and 20.4 ticks a second, the tick
	 30.6 ms and the last picture running on past it; at most one, 2.0 pictures and 23.6 ticks a second
	 (29.9 ms); none, 1.0 and 24.4 (28.3 ms).  (G56b) One is the default: nearly all of the speed, twice
	 the pictures of none.  While the game keeps up with the clock no tick is ever waited for, so a quick
	 tick's window still closes in time for the passes between ticks to draw as many as before. */
extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
static Int drawAgainMost( void )
{
	if( s_drawAgainMost == -2 )
	{
		const Int DEFAULT_DRAW_AGAIN = 1;
		s_drawAgainMost = DEFAULT_DRAW_AGAIN;
		char value[ 32 ];
		if( findEarlyCommandLineValue( L"-drawagain", value, sizeof(value) ) )
			s_drawAgainMost = atoi( value );
		std::vector< UnsignedInt > values;
		if( GameLogic_autoTestCode( 86, &values ) && !values.empty() )
			s_drawAgainMost = values.back() >= 99 ? -1 : (Int)values.back();
		if( s_drawAgainMost < -1 )
			s_drawAgainMost = -1;
		if( s_drawAgainMost < 0 )
			DEBUG_LOG(( "LOGICTHREAD: pictures drawn again beside a running tick: as many as fit\n" ));
		else
			DEBUG_LOG(( "LOGICTHREAD: pictures drawn again beside a running tick: at most %d\n", s_drawAgainMost ));
	}
	return s_drawAgainMost;
}

//-------------------------------------------------------------------------------------------------
/* (G349) Whether the game's ticks take so little of their time that a late one is made up by the next.  Then a long tick, one in a
	 hundred late in a match of 64 computers, need not be waited for: the main thread stood for it, up to 20 ms, and that picture stayed
	 on the screen for 14 to 26 ms where the others stay for 5.  Now it draws on until the tick is over. */
static Bool keepsUpWithEase( void )
{
	extern unsigned TheDrawingAsBefore2;		// dx11runtime.h: a test's bits, 4194304 = DRAWING2_AS_BEFORE_WAITED
	const Real LONGEST_WINDOW_MS = 250.0f;		// and never on and on: something is wrong then
	return ( TheDrawingAsBefore2 & 4194304 ) == 0 && TheGameEngine->isPassPacedByClock()
		&& s_tickMeanMS * 1.6f < TheGameEngine->msPerTick()
		&& elapsedMS( s_overlapStart, LogicClock::now() ) < LONGEST_WINDOW_MS;
}

//-------------------------------------------------------------------------------------------------
Bool LogicThread::OverlapWindow::closeOrDrawAgain( Real pictureMS )
{
	if( m_open && s_overlapRunning )
	{
		Bool running;
		{
			std::lock_guard<std::mutex> lock( s_lock );
			// a tick parked in parkRender waits for this window to close
			running = !s_tickDone && !s_parkWanted;
		}
		// the plan's rule, wait only once the next tick is due, with the next picture's length taken off
		// so a picture never holds the next tick up; the last picture stands in for the next one
		const Int most = drawAgainMost();
		/* (G278) The limit is for a game that runs late: there every picture beside the tick slows it.  With the next tick a good while
			 off nothing is held up, and since a picture takes 8 ms instead of 12, one more often ended before a tick of 11 to 17 ms did:
			 the main thread then stood and waited a millisecond a tick, and the next picture came that much later. */
		const Real COMFORTABLE_MS = 10.0f;
		const Real untilNextTick = TheGameEngine->msUntilNextTickDue();
		if( running && ( ( most > 0 && keepsUpWithEase() )
				|| ( ( most < 0 || s_windowExtraPictures < most || ( most > 0 && untilNextTick > pictureMS + COMFORTABLE_MS ) )
					&& ( untilNextTick > pictureMS || tickOutlastsNextPicture( pictureMS ) ) ) ) )
		{
			++s_extraPictures;
			++s_windowExtraPictures;
			return TRUE;
		}
	}
	close();
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
void LogicThread::OverlapWindow::close( void )
{
	if( !m_open )
		return;
	m_open = FALSE;
	g_windowOpen.store( 0, std::memory_order_relaxed );
	if( s_overlapRunning )
	{
		if( g_beforeTickHasTheModels != NULL )		// (G298) a tick that waits to reach a model does so until waitOverlap says go on
			(*g_beforeTickHasTheModels)();
		waitOverlap();
	}
	// the tick no longer reads the manager's list and lookup
	TheParticleSystemManager->friend_fileWindowSystems();
}

//-------------------------------------------------------------------------------------------------
void LogicThread::prepareOverlap( void )
{
	s_overlapWanted = s_enabled && TheGameEngine->planOverlappedTick();
	// (G155) the logic thread is told now, some milliseconds before the handoff
	if( s_overlapWanted && s_thread != NULL && readyParts() != 0 && !tickNeedsMainThread() && TheGameLogic->hasWorkBetweenTicks() )
	{
		{
			std::lock_guard<std::mutex> lock( s_lock );
			s_readyWanted = TRUE;
			s_betweenRunning.store( TRUE );
		}
		s_wakeCv.notify_one();
	}
}

//-------------------------------------------------------------------------------------------------
Bool LogicThread::isTickPlanned( void )
{
	return s_overlapWanted;
}

//-------------------------------------------------------------------------------------------------
Bool LogicThread::runsBesidePictures( void )
{
	return s_enabled && s_thread != NULL;
}

//-------------------------------------------------------------------------------------------------
void LogicThread::flushOverlap( void )
{
	if( !s_overlapDone )
		return;
	s_overlapDone = FALSE;
	s_overlapTaken = TRUE;
	if( s_overlapError )
	{
		std::exception_ptr error = s_overlapError;
		s_overlapError = NULL;
		std::rethrow_exception( error );
	}
	flushAfterTick();
}

//-------------------------------------------------------------------------------------------------
Bool LogicThread::takeOverlappedTick( void )
{
	// a draw that left before its flush (none does today) still has the tick flushed before the engine goes on
	flushOverlap();
	const Bool taken = s_overlapTaken;
	s_overlapTaken = FALSE;
	s_overlapWanted = FALSE;
	return taken;
}

//-------------------------------------------------------------------------------------------------
void LogicThread::takeOverlapTimes( Real &tickMS, Real &waitMS )
{
	tickMS = s_overlapTickMS;
	waitMS = s_overlapWaitMS;
}

//-------------------------------------------------------------------------------------------------
void LogicThread::init( void )
{
	// the command line has the last word.  Off Windows the tick stays on the main thread: a macOS std::thread
	// has a 512 KB stack, and a tick needs more
#if defined(_WIN32)
	char value[ 32 ] = "1";
#else
	char value[ 32 ] = "0";
#endif
	findEarlyCommandLineValue( L"-logicthread", value, sizeof(value) );
	if( atoi( value ) == 0 )
		return;

	s_enabled = TRUE;
	s_mode = atoi( value );
#if defined(_WIN32)
	// there is no getter: setting returns the one before, which goes straight back
	s_seTranslator = _set_se_translator( NULL );
	_set_se_translator( s_seTranslator );
#endif
	s_thread = new std::thread( threadMain );
	DEBUG_LOG(( "LOGICTHREAD: the tick runs on its own thread, the main thread waiting for it\n" ));
}

//-------------------------------------------------------------------------------------------------
void LogicThread::shutdown( void )
{
	if( s_thread == NULL )
		return;
	{
		std::lock_guard<std::mutex> lock( s_lock );
		s_quitting = TRUE;
	}
	s_wakeCv.notify_one();
	s_thread->join();
	delete s_thread;
	s_thread = NULL;
	s_enabled = FALSE;
	s_betweenRunning.store( FALSE );		// a tick that was announced (getReady) and never came: finishBetweenTicks would wait for ever
}

//-------------------------------------------------------------------------------------------------
void LogicThread::runTick( void )
{
	captureClientBlock();
	// the client's clock reads the frame the tick runs, as GameLogic::update set it at its top
	TheGameClient->setFrame( TheGameLogic->getFrame() );

	if( !s_enabled || tickNeedsMainThread() )
	{
		++s_inlineTicks;
		finishBetweenTicks();		// (G129) this thread runs the tick: the logic thread is to be done first
		TheGameLogic->UPDATE();
		if( TheGameLogic->hasWorkBetweenTicks() )
			TheGameLogic->workBetweenTicks();		// (G129) the same work at the same point, with nobody to run it beside
		flushAfterTick();
		return;
	}

	const LogicClock::time_point t0 = LogicClock::now();
	{
		std::lock_guard<std::mutex> lock( s_lock );
		s_tickPending = TRUE;
		s_tickHandedAt = t0;		// (G129) logging only
		s_tickThere.store( TRUE, std::memory_order_release );		// (G155)
	}
	s_wakeCv.notify_one();

	std::exception_ptr error;
	Real tickMS;
	{
		std::unique_lock<std::mutex> lock( s_lock );
		s_doneCv.wait( lock, []{ return s_tickDone; } );
		s_tickDone = FALSE;
		error = s_error;
		s_error = NULL;
		tickMS = s_tickMS;
	}
	const LogicClock::time_point t1 = LogicClock::now();
	jitter();

	// The inline tick left this thread's FPU in setFPMode's state; keep the main thread as it was at 0.
	setFPMode();

	// What the thread costs: the wait less the tick the logic thread timed for itself.
	Real handoffMS = elapsedMS( t0, t1 ) - tickMS;
	if( handoffMS < 0.0f )
		handoffMS = 0.0f;
	++s_threadedTicks;
	s_handoffTotalMS += handoffMS;
	if( handoffMS > s_handoffMaxMS )
		s_handoffMaxMS = handoffMS;
	Int bucket = (Int)( handoffMS * 1000.0f );
	if( bucket >= HANDOFF_BUCKETS )
		bucket = HANDOFF_BUCKETS - 1;
	++s_handoffHistogram[ bucket ];

	if( error )
		std::rethrow_exception( error );

	// What the tick deferred on the drawables (phase 2, M1), the effects (M5) and the control bar (M2),
	// here on the main thread at both settings.
	flushAfterTick();
}

//-------------------------------------------------------------------------------------------------
Bool LogicThread::defersEffects( void )
{
	/* Nor while the game is cleared.  That tick runs on the main thread (tickNeedsMainThread), and
		 GameEngine::reset discards the queue: the closers clearGameData and the resets call were lost
		 with it, which left the victory banner and a script's popup message over the shell. */
	return TheGameLogic != NULL && TheGameLogic->isInGameLogicUpdate() && !TheGameLogic->isLoadingMap()
		&& !TheGameLogic->isClearingGameData();
}

//-------------------------------------------------------------------------------------------------
void LogicThread::callAfterTick( const std::function<void()>& call )
{
	if( defersEffects() )
		s_effects.push_back( call );
	else
		call();
}

//-------------------------------------------------------------------------------------------------
Bool LogicThread::defersView( void )
{
	return defersEffects();
}

//-------------------------------------------------------------------------------------------------
void LogicThread::callViewAfterTick( const std::function<void()>& call )
{
	if( defersView() )
		s_viewCalls.push_back( call );
	else
	{
		TourCameraScope tour;		// (G30) as runViewCalls
		call();
	}
}

//-------------------------------------------------------------------------------------------------
const LogicThread::ClientBlock &LogicThread::clientBlock( void )
{
	return s_block;
}

//-------------------------------------------------------------------------------------------------
void LogicThread::noteSelected( DrawableID drawable, ObjectID object, Bool selected )
{
	std::vector<SelectedEntry>::iterator it = s_block.selection.begin();
	while( it != s_block.selection.end() && it->drawable != drawable )
		++it;
	if( selected == ( it != s_block.selection.end() ) )
		return;
	if( selected )
	{
		SelectedEntry entry = { drawable, object };
		s_block.selection.push_back( entry );
	}
	else
		s_block.selection.erase( it );
	s_block.frameSelectionChanged = TheGameLogic->getFrame();
}

//-------------------------------------------------------------------------------------------------
void LogicThread::noteSelectionCleared( void )
{
	if( s_block.selection.empty() )
		return;
	s_block.selection.clear();
	s_block.frameSelectionChanged = TheGameLogic->getFrame();
}

//-------------------------------------------------------------------------------------------------
Bool LogicThread::isSelectedForTick( const Drawable *draw )
{
	if( !defersEffects() )
		return draw->isSelected();
	const DrawableID id = draw->getID();
	for( size_t i = 0; i < s_block.selection.size(); ++i )
		if( s_block.selection[ i ].drawable == id )
			return TRUE;
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
void LogicThread::noteViewEffect( ViewEffect effect )
{
	switch( effect )
	{
		case VIEW_MOVES:					s_block.cameraMoving = TRUE;		break;
		case VIEW_FREEZES_TIME:		s_block.cameraFrozen = TRUE;		break;
		case VIEW_BLUR_STARTS:		s_block.cameraBlurring = TRUE;	break;
		case VIEW_BLUR_ENDS:			s_block.cameraBlurring = FALSE;	break;
	}
}

//-------------------------------------------------------------------------------------------------
/* Phase 3: the block at both settings.  Asking the camera meant running the tick's queued camera calls
	 inside the tick, on the camera the render reads; phase 2's three campaign missions found 0 reads,
	 of 18680, where the camera and the block disagreed. */
Bool LogicThread::isCameraMovementFinishedForTick( void )
{
	return s_block.cameraBlurring || !s_block.cameraMoving;
}

//-------------------------------------------------------------------------------------------------
Bool LogicThread::isTimeFrozenForTick( void )
{
	return s_block.cameraFrozen;
}

//-------------------------------------------------------------------------------------------------
void LogicThread::discardEffects( void )
{
	s_effects.clear();
	s_viewCalls.clear();
	AudioEventRTS::forgetHeldCallers();
}

//-------------------------------------------------------------------------------------------------
void LogicThread::report( void )
{
	DEBUG_LOG(( "HEADLESS LOGICTHREAD: %s | %d ticks on the logic thread, %d on the main thread | handoff %.3f/%.3f/%.3f max %.3f ms mean/p50/p99\n",
		s_enabled ? "on" : "off", s_threadedTicks, s_inlineTicks,
		s_threadedTicks ? s_handoffTotalMS / s_threadedTicks : 0.0f,
		handoffPercentileMicros( 0.5f ) / 1000.0f, handoffPercentileMicros( 0.99f ) / 1000.0f, s_handoffMaxMS ));

	// step 3b: the ticks that ran beside the render, and how long the render's end waited for them
	{
		Int waitP50 = 0, waitP99 = 0, seen = 0;
		for( Int i = 0; i < WAIT_BUCKETS; ++i )
		{
			if( seen <= s_overlappedTicks / 2 && seen + s_waitHistogram[ i ] > s_overlappedTicks / 2 )
				waitP50 = i;
			if( seen <= (Int)( s_overlappedTicks * 0.99f ) && seen + s_waitHistogram[ i ] > (Int)( s_overlappedTicks * 0.99f ) )
				waitP99 = i;
			seen += s_waitHistogram[ i ];
		}
		DEBUG_LOG(( "HEADLESS LOGICTHREAD OVERLAP: %d ticks beside the render | wait %.2f/%.1f/%.1f ms mean/p50/p99 | %d pictures drawn again while one ran\n",
			s_overlappedTicks, s_overlappedTicks ? s_overlapWaitTotalMS / s_overlappedTicks : 0.0f,
			waitP50 / 10.0f, waitP99 / 10.0f, s_extraPictures ));
	}

	char line[ 1024 ];
	Int used = 0;
	for( Int i = 0; i < CENSUS_COUNT; ++i )
		used += snprintf( line + used, sizeof(line) - used, "%s%s %lld", i ? " | " : "", CHANNEL_NAMES[ i ], (long long)s_census[ i ] );
	DEBUG_LOG(( "HEADLESS LOGICTHREAD CENSUS: %s\n", line ));
	used = 0;
	for( Int i = 0; i < WINDOW_COUNT; ++i )
		used += snprintf( line + used, sizeof(line) - used, " | %s %lld", WINDOW_NAMES[ i ], (long long)s_windowReads[ i ].load() );
	DEBUG_LOG(( "HEADLESS LOGICTHREAD WINDOW: %lld windows%s\n", (long long)s_windows, line ));

	// hazard 13: the pools' one lock, and the dynamic allocator's in front of global new
	DEBUG_LOG(( "HEADLESS LOGICTHREAD LOCKS: memory pool %llu contended enters, dma %llu\n",
		TheMemoryPoolCriticalSection ? TheMemoryPoolCriticalSection->getContendedCount() : 0ull,
		TheDmaCriticalSection ? TheDmaCriticalSection->getContendedCount() : 0ull ));
}
