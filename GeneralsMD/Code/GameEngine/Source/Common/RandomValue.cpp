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

// RandomValue.cpp
// Pseudo-random number generators 
// Author: Michael S. Booth, January 1998

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "Common/LogicThread.h"


#include "Lib/BaseType.h"
#include "Common/RandomValue.h"
#include "Common/crc.h"
#include "Common/Debug.h"
#include "GameLogic/GameLogic.h"

//#define DETERMINISTIC				// to allow repetition for debugging

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

#undef DEBUG_RANDOM_CLIENT
#undef DEBUG_RANDOM_LOGIC
#undef DEBUG_RANDOM_AUDIO

//#define DEBUG_RANDOM_CLIENT
//#define DEBUG_RANDOM_LOGIC
//#define DEBUG_RANDOM_AUDIO

static const Real theMultFactor = 1.0f / 4294967295.0f;	///< 2^32 - 1, the largest UnsignedInt

//-------------------------------------------------------------------------------------------------
/* 2026-11-21: the record of where the logic random numbers were drawn (see RandomValue.h).
	 Each draw is one number, the file's place in a table of the __FILE__ strings seen and the line:
	 (file << 20) | line, with the top bit set for a draw made outside the logic tick.  The record keeps
	 every draw of the preparing pass in one list, with the place each frame's draws start at. */
//-------------------------------------------------------------------------------------------------
#include <vector>
#include <map>

static LogicRandomTraceMode theTraceMode = LOGIC_RANDOM_TRACE_OFF;
static std::vector< const char * > theTraceFiles;
static std::map< const char *, UnsignedInt > theTraceFileIndex;
static const char *theTraceLastFile = NULL;
static UnsignedInt theTraceLastIndex = 0;

static std::vector< UnsignedInt > theTraceCalls;			///< every draw recorded, in order
static std::vector< UnsignedInt > theTraceFrameStart;	///< frame -> its first draw in theTraceCalls
static UnsignedInt theTraceFirstFrame = 0;						///< the first frame recorded whole

static UnsignedInt theTraceFrame = 0xFFFFFFFF;				///< the frame playback is drawing for
static std::vector< UnsignedInt > theTracePlayed;		///< what it has drawn in it so far
static Bool theTraceReported = FALSE;									///< the first difference since the last load is out
static UnsignedInt theTraceLoadFrame = 0;
static UnsignedInt theTraceReports = 0;
static Bool theTraceLoading = FALSE;
static UnsignedInt theTraceLoadingDraws = 0;
static UnsignedInt theTraceOutsideTick = 0;
static UnsignedInt theTraceOutsideTickLogged = 0;

enum { TRACE_OUTSIDE_TICK = 0x80000000u, TRACE_LINE_MASK = 0xFFFFF, TRACE_MAX_REPORTS = 60, TRACE_MAX_OUTSIDE_LOGGED = 40 };

static const char *traceFileName( UnsignedInt entry )
{
	const UnsignedInt file = ( entry & ~TRACE_OUTSIDE_TICK ) >> 20;
	if( file >= theTraceFiles.size() || theTraceFiles[ file ] == NULL )
		return "?";
	const char *name = theTraceFiles[ file ];
	for( const char *c = name; *c; ++c )
		if( *c == '/' || *c == '\\' )
			name = c + 1;
	return name;
}

/** "AIUpdate.cpp:2290", and " outside the tick" when it was */
static void traceSite( UnsignedInt entry, char *out, size_t size )
{
	snprintf( out, size, "%s:%u%s", traceFileName( entry ), entry & TRACE_LINE_MASK,
		( entry & TRACE_OUTSIDE_TICK ) ? " (outside the tick)" : "" );
}

static UnsignedInt traceEntry( const char *file, int line, Bool outsideTick )
{
	if( file != theTraceLastFile )
	{
		std::map< const char *, UnsignedInt >::const_iterator it = theTraceFileIndex.find( file );
		if( it == theTraceFileIndex.end() )
		{
			theTraceLastIndex = (UnsignedInt)theTraceFiles.size();
			if( theTraceLastIndex > 0x7FF )
				theTraceLastIndex = 0x7FF;
			else
				theTraceFiles.push_back( file );
			theTraceFileIndex[ file ] = theTraceLastIndex;
		}
		else
			theTraceLastIndex = it->second;
		theTraceLastFile = file;
	}
	return ( theTraceLastIndex << 20 ) | ( (UnsignedInt)line & TRACE_LINE_MASK ) | ( outsideTick ? TRACE_OUTSIDE_TICK : 0 );
}

/** the draws the preparing pass made in this frame, FALSE for a frame it did not record whole */
static Bool traceRecorded( UnsignedInt frame, UnsignedInt *start, UnsignedInt *end )
{
	// the last frame in the record may have been cut short when the pass stopped
	if( frame < theTraceFirstFrame || frame + 1 >= theTraceFrameStart.size() )
		return FALSE;
	*start = theTraceFrameStart[ frame ];
	*end = theTraceFrameStart[ frame + 1 ];
	return TRUE;
}

static void traceReport( UnsignedInt frame, UnsignedInt at, const char *what )
{
	theTraceReported = TRUE;
	if( theTraceReports >= TRACE_MAX_REPORTS )
		return;
	++theTraceReports;
	UnsignedInt start = 0, end = 0;
	traceRecorded( frame, &start, &end );
	char since[ 96 ];
	if( theTraceLoadFrame > 0 )
		snprintf( since, sizeof( since ), "%u frames after loading the rewind point at %u", frame - theTraceLoadFrame, theTraceLoadFrame );
	else
		snprintf( since, sizeof( since ), "with no rewind point loaded since playback began" );
	DEBUG_LOG(( "REPLAYRANDOM: frame %u, %s: draw %u of the frame %s (prepared %u draws in it, played %u so far)\n",
		frame, since, at, what, end - start, (UnsignedInt)theTracePlayed.size() ));
	char site[ 160 ];
	const UnsignedInt from = at > 6 ? at - 6 : 0;
	AsciiString line;
	for( UnsignedInt i = from; i < at + 7 && start + i < end; ++i )
	{
		traceSite( theTraceCalls[ start + i ], site, sizeof( site ) );
		line.concat( i == at ? " [" : " " );
		line.concat( site );
		if( i == at )
			line.concat( "]" );
	}
	DEBUG_LOG(( "REPLAYRANDOM:   prepared from draw %u:%s\n", from, line.str() ));
	line.clear();
	for( UnsignedInt i = from; i < at + 1 && i < theTracePlayed.size(); ++i )
	{
		traceSite( theTracePlayed[ i ], site, sizeof( site ) );
		line.concat( i == at ? " [" : " " );
		line.concat( site );
		if( i == at )
			line.concat( "]" );
	}
	DEBUG_LOG(( "REPLAYRANDOM:   played from draw %u:%s\n", from, line.str() ));
}

/** playback has moved on to a later frame: every frame it left, the one it was drawing for and any with
	* no draw at all, must have drawn as many as the record has */
static void traceCloseFrames( UnsignedInt nextFrame )
{
	if( theTraceFrame != 0xFFFFFFFF )
	{
		for( UnsignedInt frame = theTraceFrame; frame < nextFrame && !theTraceReported; ++frame )
		{
			UnsignedInt start, end;
			const UnsignedInt played = frame == theTraceFrame ? (UnsignedInt)theTracePlayed.size() : 0;
			if( frame != theTraceFrame )
				theTracePlayed.clear();
			if( traceRecorded( frame, &start, &end ) && played < end - start )
			{
				UnsignedInt at = played;
				theTraceFrame = frame;
				traceReport( frame, at, "was never drawn: playback drew fewer" );
			}
		}
	}
	theTraceFrame = nextFrame;
	theTracePlayed.clear();
}

static void traceLogicRandom( const char *file, int line )
{
	const UnsignedInt frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
	const Bool outsideTick = TheGameLogic == NULL || !TheGameLogic->isInGameLogicUpdate();
	const UnsignedInt entry = traceEntry( file, line, outsideTick );

	if( theTraceLoading )
	{
		// the load's draws are thrown away when the rewind point's own seed is put back after it, but
		// anything they decided stays decided
		if( theTraceLoadingDraws++ < TRACE_MAX_OUTSIDE_LOGGED )
		{
			char site[ 160 ];
			traceSite( entry, site, sizeof( site ) );
			DEBUG_LOG(( "REPLAYRANDOM: a logic random number drawn while loading a rewind point, at %s\n", site ));
		}
		return;
	}
	if( outsideTick && frame > 0 )
	{
		++theTraceOutsideTick;
		if( theTraceOutsideTickLogged < TRACE_MAX_OUTSIDE_LOGGED )
		{
			++theTraceOutsideTickLogged;
			char site[ 160 ];
			traceSite( entry, site, sizeof( site ) );
			DEBUG_LOG(( "REPLAYRANDOM: frame %u, a logic random number drawn outside the logic tick, at %s\n", frame, site ));
		}
	}

	if( theTraceMode == LOGIC_RANDOM_TRACE_RECORD )
	{
		if( frame < theTraceFirstFrame )
			return;
		if( frame + 1 < theTraceFrameStart.size() )
		{
			// the pass went back: what it recorded from this frame on is recorded again
			theTraceCalls.resize( theTraceFrameStart[ frame ] );
			theTraceFrameStart.resize( frame + 1 );
		}
		while( theTraceFrameStart.size() <= frame )
			theTraceFrameStart.push_back( (UnsignedInt)theTraceCalls.size() );
		theTraceCalls.push_back( entry );
		return;
	}

	// LOGIC_RANDOM_TRACE_COMPARE
	if( frame != theTraceFrame )
	{
		if( theTraceFrame != 0xFFFFFFFF && frame > theTraceFrame )
			traceCloseFrames( frame );
		else
		{
			theTraceFrame = frame;
			theTracePlayed.clear();
		}
	}
	const UnsignedInt at = (UnsignedInt)theTracePlayed.size();
	theTracePlayed.push_back( entry );
	if( theTraceReported )
		return;
	UnsignedInt start, end;
	if( !traceRecorded( frame, &start, &end ) )
		return;
	if( start + at >= end )
		traceReport( frame, at, "is one more than the record has: playback drew more" );
	else if( theTraceCalls[ start + at ] != entry )
		traceReport( frame, at, "differs" );
}

void SetLogicRandomTrace( LogicRandomTraceMode mode, UnsignedInt fromFrame )
{
	if( mode == LOGIC_RANDOM_TRACE_RECORD )
	{
		theTraceCalls.clear();
		theTraceFrameStart.clear();
		theTraceFirstFrame = fromFrame;
	}
	else if( mode == LOGIC_RANDOM_TRACE_COMPARE && theTraceMode == LOGIC_RANDOM_TRACE_RECORD )
	{
		// the frame the pass stopped in is closed, so the one before it is the last recorded whole
		theTraceFrameStart.push_back( (UnsignedInt)theTraceCalls.size() );
	}
	theTraceMode = mode;
	theTraceFrame = 0xFFFFFFFF;
	theTracePlayed.clear();
	theTraceReported = FALSE;
	theTraceLoadFrame = 0;
}

void ClearLogicRandomTrace( void )
{
	theTraceMode = LOGIC_RANDOM_TRACE_OFF;
	std::vector< UnsignedInt >().swap( theTraceCalls );
	std::vector< UnsignedInt >().swap( theTraceFrameStart );
	theTracePlayed.clear();
	theTraceFrame = 0xFFFFFFFF;
	theTraceReported = FALSE;
	theTraceReports = 0;
	theTraceLoading = FALSE;
	theTraceOutsideTickLogged = 0;
	theTraceOutsideTick = 0;
}

void BeginLogicRandomTraceLoad( void )
{
	theTraceLoading = theTraceMode != LOGIC_RANDOM_TRACE_OFF;
	theTraceLoadingDraws = 0;
}

void EndLogicRandomTraceLoad( UnsignedInt frame )
{
	if( theTraceLoading && theTraceLoadingDraws > 0 )
		DEBUG_LOG(( "REPLAYRANDOM: %u logic random numbers were drawn while loading the rewind point at %u\n", theTraceLoadingDraws, frame ));
	theTraceLoading = FALSE;
	theTraceFrame = frame;
	theTracePlayed.clear();
	theTraceReported = FALSE;
	theTraceLoadFrame = frame;
}

void LogLogicRandomTraceSummary( void )
{
	const UnsignedInt frames = theTraceFrameStart.size() > theTraceFirstFrame ? (UnsignedInt)theTraceFrameStart.size() - theTraceFirstFrame : 0;
	DEBUG_LOG(( "REPLAYRANDOM: the preparing pass drew %u logic random numbers in %u frames from frame %u, in %u source files (%u KB kept); %u drawn outside the logic tick\n",
		(UnsignedInt)theTraceCalls.size(), frames, theTraceFirstFrame, (UnsignedInt)theTraceFiles.size(),
		(UnsignedInt)( ( theTraceCalls.capacity() + theTraceFrameStart.capacity() ) * sizeof( UnsignedInt ) / 1024 ), theTraceOutsideTick ));
}

// Initial seed values.
static UnsignedInt theGameClientSeed[6] =
{
    0xf22d0e56L, 0x883126e9L, 0xc624dd2fL, 0x702c49cL, 0x9e353f7dL, 0x6fdf3b64L
};

/* LOGIC-THREAD.md phase 2, M8.  The client draws a tick makes (a burning bone picked, a scorch
	 picked, a building's shudder, a floating number's jitter) come from a stream of their own, so the
	 tick never moves the seed the client draws from beside it.  These draws only place effects; no
	 machine has to agree on them and nothing in logic reads them. */
static UnsignedInt theTickClientSeed[6] =
{
    0xf22d0e56L, 0x883126e9L, 0xc624dd2fL, 0x702c49cL, 0x9e353f7dL, 0x6fdf3b64L
};

/** The tick's own stream inside a tick, the client's everywhere else; the census counts a tick draw
	* that still reaches the client's. */
static UnsignedInt *clientSeed( void )
{
	if( LogicThread::defersEffects() )
		return theTickClientSeed;
	LOGIC_CENSUS( CENSUS_CLIENT_RANDOM );
	return theGameClientSeed;
}

static UnsignedInt theGameAudioSeed[6] =
{
    0xf22d0e56L, 0x883126e9L, 0xc624dd2fL, 0x702c49cL, 0x9e353f7dL, 0x6fdf3b64L
};

static UnsignedInt theGameLogicBaseSeed = 0;
static UnsignedInt theGameLogicSeed[6] =
{
    0xf22d0e56L, 0x883126e9L, 0xc624dd2fL, 0x702c49cL, 0x9e353f7dL, 0x6fdf3b64L
};

// Add with carry. SUM is replaced with A + B + C, C is replaced with 1  if there was a carry, 0 if there wasn't. A carry occurred if the sum is  less than one of the inputs. This is addition, so carry can never be  more than one.
#define ADC(SUM, A, B, C)   SUM = (A) + (B) + (C); C = ((SUM < (A)) || (SUM < (B)))

static UnsignedInt randomValue(UnsignedInt *seed)
{
	UnsignedInt ax;
	UnsignedInt c = 0;
	
	
	ADC(ax, seed[5], seed[4], c);   /*  mov     ax,seed+20  */
	/*  add     ax,seed+16  */
	seed[4] = ax;                   /*  mov     seed+8,ax   */
	
	ADC(ax, ax, seed[3], c);        /*  adc     ax,seed+12  */
	seed[3] = ax;                   /*  mov     seed+12,ax  */
	
	ADC(ax, ax, seed[2], c);        /*  adc     ax,seed+8   */
	seed[2] = ax;                   /*  mov     seed+8,ax   */
	
	ADC(ax, ax, seed[1], c);        /*  adc     ax,seed+4   */
	seed[1] = ax;                   /*  mov     seed+4,ax   */
	
	ADC(ax, ax, seed[0], c);        /*  adc     ax,seed+0   */
	seed[0] = ax;                   /*  mov     seed+0,ax   */
	
	/* Increment seed array, bubbling up the carries. */
	if (!++seed[5])
	{
		if (!++seed[4])
		{
			if (!++seed[3])
			{
				if (!++seed[2])
				{
					if (!++seed[1])
					{
						++seed[0];
						++ax;
					}
				}
			}
		}
	}
	return(ax);
}

static void seedRandom(UnsignedInt SEED, UnsignedInt *seed)
{
	UnsignedInt ax;

	ax = SEED;                      /* mov     eax,SEED                     */
	ax += 0xf22d0e56;               /* add     eax,0f22d0e56h               */
	seed[0] = ax;                   /* mov     seed,eax                     */
	ax += 0x883126e9 - 0xf22d0e56;  /* add     eax,0883126e9h-0f22d0e56h    */
	seed[1] = ax;                   /* mov     seed+4,eax                   */
	ax += 0xc624dd2f - 0x883126e9;  /* add     eax,0c624dd2fh-0883126e9h    */
	seed[2] = ax;                   /* mov     seed+8,eax                   */
	ax += 0x0702c49c - 0xc624dd2f;  /* add     eax,00702c49ch-0c624dd2fh    */
	seed[3] = ax;                   /* mov     seed+12,eax                  */
	ax += 0x9e353f7d - 0x0702c49c;  /* add     eax,09e353f7dh-00702c49ch    */
	seed[4] = ax;                   /* mov     seed+16,eax                  */
	ax += 0x6fdf3b64 - 0x9e353f7d;  /* add     eax,06fdf3b64h-09e353f7dh    */
	seed[5] = ax;                   /* mov     seed+20,eax                  */
}

//
// It is necessary to separate the GameClient and GameLogic usage of random
// values to ensure that the GameLogic remains deterministic, regardless
// of the effects displayed on the GameClient.
//

UnsignedInt GetGameLogicRandomSeed( void )
{
	return theGameLogicBaseSeed;
}

UnsignedInt GetGameLogicRandomSeedCRC( void )
{
	CRC c;
	c.computeCRC(theGameLogicSeed, 6*sizeof(UnsignedInt));
	return c.get();
}

/* The logic stream exactly as it stands, for a replay's rewind checkpoint.  A save game never wrote
	 it down - a loaded game only has to go on playing, not play the same game it would have - but a
	 rewound replay has to draw the same numbers the recording drew. */
GameLogicRandomState GetGameLogicRandomState( void )
{
	GameLogicRandomState state;
	memcpy( state.seed, theGameLogicSeed, sizeof( state.seed ) );
	state.baseSeed = theGameLogicBaseSeed;
	return state;
}

void SetGameLogicRandomState( const GameLogicRandomState &state )
{
	memcpy( theGameLogicSeed, state.seed, sizeof( theGameLogicSeed ) );
	theGameLogicBaseSeed = state.baseSeed;
}

void InitRandom( void )
{
#ifdef DETERMINISTIC
	// needs to be the same every time
	seedRandom(0, theGameClientSeed);
	seedRandom(0, theTickClientSeed);
	seedRandom(0, theGameAudioSeed);
	seedRandom(0, theGameLogicSeed);
	theGameLogicBaseSeed = 0;
#else
	time_t seconds = time( NULL );

	seedRandom(seconds, theGameAudioSeed);
	seedRandom(seconds, theGameClientSeed);
	seedRandom(seconds, theTickClientSeed);
	seedRandom(seconds, theGameLogicSeed);
	theGameLogicBaseSeed = seconds;
#endif
}

//
// Starting a game seeds all three streams from the one number.  It used to seed only the logic
// stream (InitGameLogicRandom, now gone): the client and audio streams kept whatever the process
// had been running on since startup, which is a time_t, so they held a different value on every
// machine in the room and a different one again on every playback of the same replay.  The logic
// stream lands in exactly the same place either way - this costs the simulation nothing - but any
// draw that leaks out of the client stream into something the simulation can see now reads the
// same on every machine instead of being a divergence waiting for a chance.
//
void InitRandom( UnsignedInt seed )
{
	seedRandom(seed, theGameAudioSeed);
	seedRandom(seed, theGameClientSeed);
	seedRandom(seed, theTickClientSeed);
	seedRandom(seed, theGameLogicSeed);
	theGameLogicBaseSeed = seed;
#ifdef DEBUG_RANDOM_LOGIC
DEBUG_LOG(( "InitRandom %08lx\n",seed));
#endif
}

//
// Integer random value
//
Int GetGameLogicRandomValue( int lo, int hi, char *file, int line )
{
	//Int delta = hi - lo + 1;
	//Int rval;

	//if (delta == 0)
		//return hi;

	//rval = ((Int)(randomValue(theGameLogicSeed) % delta)) + lo;

	UnsignedInt delta = hi - lo + 1;
	//UnsignedInt temp;
	Int rval;

	if (delta == 0)
		return hi;

	rval = ((Int)(randomValue(theGameLogicSeed) % delta)) + lo;
	if( theTraceMode != LOGIC_RANDOM_TRACE_OFF )
		traceLogicRandom( file, line );
	//temp = randomValue(theGameLogicSeed);
	//temp = temp % delta;

	//rval = temp + lo;

/**/
#ifdef DEBUG_RANDOM_LOGIC
DEBUG_LOG(( "%d: GetGameLogicRandomValue = %d (%d - %d), %s line %d\n",
				 TheGameLogic->getFrame(), rval, lo, hi, file, line ));
#endif
/**/

	return rval;
}

//
// Integer random value read from the logic stream without advancing it.
//
// Every machine in a game holds the same logic seed, so a value rolled from a copy of it is the
// same everywhere - but the shared seed does not move, so a machine that never makes the call at
// all stays in step.  That is what client-side effects need: they are allowed to want a number
// that everybody agrees on without being allowed to decide how the simulation unfolds.
//
// LOGIC-THREAD.md phase 2, M5: a sound logic plays inside a tick is built after the tick, when the
// seed has moved on.  The tick copies the seed at the call and the build pins that copy, so the
// unchanged reads pick the file they would have picked at the call.
static const UnsignedInt *thePinnedLogicSeed = NULL;

void CopyGameLogicSeed( UnsignedInt seed[6] )
{
	for (int i = 0; i < 6; ++i)
		seed[i] = theGameLogicSeed[i];
}

void PinGameLogicSeedForUnchanged( const UnsignedInt *seed )
{
	thePinnedLogicSeed = seed;
}

Int GetGameLogicRandomValueUnchanged( int lo, int hi )
{
	UnsignedInt delta = hi - lo + 1;

	if (delta == 0)
		return hi;

	const UnsignedInt *seed = thePinnedLogicSeed ? thePinnedLogicSeed : theGameLogicSeed;
	UnsignedInt seedCopy[6];
	for (int i = 0; i < 6; ++i)
		seedCopy[i] = seed[i];

	return ((Int)(randomValue(seedCopy) % delta)) + lo;
}

//
// Real random value read from the logic stream without advancing it.  See above.
//
Real GetGameLogicRandomValueRealUnchanged( Real lo, Real hi )
{
	Real delta = hi - lo;

	if (delta <= 0.0f)
		return hi;

	const UnsignedInt *seed = thePinnedLogicSeed ? thePinnedLogicSeed : theGameLogicSeed;
	UnsignedInt seedCopy[6];
	for (int i = 0; i < 6; ++i)
		seedCopy[i] = seed[i];

	return ((Real)(randomValue(seedCopy)) * theMultFactor ) * delta + lo;
}

//
// Integer random value
//
Int GetGameClientRandomValue( int lo, int hi, char *file, int line )
{
	UnsignedInt delta = hi - lo + 1;
	Int rval;

	if (delta == 0)
		return hi;

	rval = ((Int)(randomValue(clientSeed()) % delta)) + lo;

/**/
#ifdef DEBUG_RANDOM_CLIENT
DEBUG_LOG(( "%d: GetGameClientRandomValue = %d (%d - %d), %s line %d\n",
				TheGameLogic->getFrame(), rval, lo, hi, file, line ));
#endif
/**/

	return rval;
}

//
// Integer random value
//
Int GetGameAudioRandomValue( int lo, int hi, char *file, int line )
{
	UnsignedInt delta = hi - lo + 1;
	Int rval;

	if (delta == 0)
		return hi;

	rval = ((Int)(randomValue(theGameAudioSeed) % delta)) + lo;

/**/
#ifdef DEBUG_RANDOM_AUDIO
DEBUG_LOG(( "%d: GetGameAudioRandomValue = %d (%d - %d), %s line %d\n",
				TheGameLogic->getFrame(), rval, lo, hi, file, line ));
#endif
/**/

	return rval;
}

//
// Real valued random value
//
Real GetGameLogicRandomValueReal( Real lo, Real hi, char *file, int line )
{
	Real delta = hi - lo;
	Real rval;

	if (delta <= 0.0f)
		return hi;

	rval = ((Real)(randomValue(theGameLogicSeed)) * theMultFactor ) * delta + lo;
	if( theTraceMode != LOGIC_RANDOM_TRACE_OFF )
		traceLogicRandom( file, line );

	DEBUG_ASSERTCRASH( rval >= lo && rval <= hi, ("Bad random val"));
/**/
#ifdef DEBUG_RANDOM_LOGIC
DEBUG_LOG(( "%d: GetGameLogicRandomValueReal = %f, %s line %d\n",
					TheGameLogic->getFrame(), rval, file, line ));
#endif
/**/

	return rval;
}

//
// Real valued random value
//
Real GetGameClientRandomValueReal( Real lo, Real hi, char *file, int line )
{
	Real delta = hi - lo;
	Real rval;

	if (delta <= 0.0f)
		return hi;

	rval = ((Real)(randomValue(clientSeed())) * theMultFactor ) * delta + lo;

	DEBUG_ASSERTCRASH( rval >= lo && rval <= hi, ("Bad random val"));
/**/
#ifdef DEBUG_RANDOM_CLIENT
DEBUG_LOG(( "%d: GetGameClientRandomValueReal = %f, %s line %d\n",
					TheGameLogic->getFrame(), rval, file, line ));
#endif
/**/

	return rval;
}

//
// Real valued random value
//
Real GetGameAudioRandomValueReal( Real lo, Real hi, char *file, int line )
{
	Real delta = hi - lo;
	Real rval;

	if (delta <= 0.0f)
		return hi;

	rval = ((Real)(randomValue(theGameAudioSeed)) * theMultFactor ) * delta + lo;

	DEBUG_ASSERTCRASH( rval >= lo && rval <= hi, ("Bad random val"));
/**/
#ifdef DEBUG_RANDOM_AUDIO
DEBUG_LOG(( "%d: GetGameAudioRandomValueReal = %f, %s line %d\n",
					TheGameLogic->getFrame(), rval, file, line ));
#endif
/**/

	return rval;
}

//--------------------------------------------------------------------------------------------------------------
// GameClientRandomVariable
//

/*static*/ const char *GameClientRandomVariable::DistributionTypeNames[] = 
{
	"CONSTANT", "UNIFORM", "GAUSSIAN", "TRIANGULAR", "LOW_BIAS", "HIGH_BIAS"
};

/**
	define the range of random values, and the distribution of values
*/
void GameClientRandomVariable::setRange( Real low, Real high, DistributionType type )
{
	DEBUG_ASSERTCRASH(!(m_type == CONSTANT && m_low != m_high), ("CONSTANT GameClientRandomVariables should have low == high"));
	m_low = low;
	m_high = high;
	m_type = type;
}

/**
 * Return a value from the random distribution
 */
Real GameClientRandomVariable::getValue( void ) const
{
	switch( m_type )
	{
		case CONSTANT:
			DEBUG_ASSERTLOG(m_low == m_high, ("m_low != m_high for a CONSTANT GameClientRandomVariable\n"));
			if (m_low == m_high) {
				return m_low;
			} // else return as though a UNIFORM.

		case UNIFORM:
			return GameClientRandomValueReal( m_low, m_high );

		default:
			/// @todo fill in support for nonuniform GameClientRandomVariables.
			DEBUG_CRASH(("unsupported DistributionType in GameClientRandomVariable::getValue\n"));
			return 0.0f;
	}
}


//--------------------------------------------------------------------------------------------------------------
// GameLogicRandomVariable
//

/*static*/ const char *GameLogicRandomVariable::DistributionTypeNames[] = 
{
	"CONSTANT", "UNIFORM", "GAUSSIAN", "TRIANGULAR", "LOW_BIAS", "HIGH_BIAS"
};

/**
	define the range of random values, and the distribution of values
*/
void GameLogicRandomVariable::setRange( Real low, Real high, DistributionType type )
{
	DEBUG_ASSERTCRASH(!(m_type == CONSTANT && m_low != m_high), ("CONSTANT GameLogicRandomVariables should have low == high"));
	m_low = low;
	m_high = high;
	m_type = type;
}

/**
 * Return a value from the random distribution
 */
Real GameLogicRandomVariable::getValue( void ) const
{
	switch( m_type )
	{
		case CONSTANT:
			DEBUG_ASSERTLOG(m_low == m_high, ("m_low != m_high for a CONSTANT GameLogicRandomVariable"));
			if (m_low == m_high) {
				return m_low;
			} // else return as though a UNIFORM.

		case UNIFORM:
			return GameLogicRandomValueReal( m_low, m_high );

		default:
			/// @todo fill in support for nonuniform GameLogicRandomVariables.
			DEBUG_CRASH(("unsupported DistributionType in GameLogicRandomVariable::getValue\n"));
			return 0.0f;
	}
}


