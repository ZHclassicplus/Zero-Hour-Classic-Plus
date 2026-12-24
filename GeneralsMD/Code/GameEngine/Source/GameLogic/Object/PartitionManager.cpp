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

// FILE: PartitionManager.cpp ////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
//                                                                          
//                       Westwood Studios Pacific.                          
//                                                                          
//                       Confidential Information                           
//                Copyright (C) 2001 - All Rights Reserved                  
//                                                                          
//-----------------------------------------------------------------------------
//
// Project:   RTS3
//
// File name: PartitionManager.cpp
//
// Created:   Steven Johnson, September 2001
//
// Desc:      Partition management, this system will allow us to partition the
//					  objects in space, iterate objects in specified volumes, 
//					  regions, by types and other properties.
//
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
//         Includes                                                      
//-----------------------------------------------------------------------------
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "Common/ActionManager.h"
#include "Common/DiscreteCircle.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/MessageStream.h"
#include "Common/NameKeyGenerator.h"
#include "Common/PerfTimer.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Radar.h"
#include "Common/ThingFactory.h"	// for bullet type hack
#include "Common/ThingTemplate.h"
#include "Common/Xfer.h"

#include "GameLogic/AIPathfind.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/BodyModule.h"
#include "GameLogic/Module/CollideModule.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/RadarCoverageBehavior.h"
#include "GameLogic/Module/StealthUpdate.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/AI.h"					// aiIsIncomeNotATarget - a derrick is money, not a target
#include "GameLogic/PolygonTrigger.h"
#include "GameLogic/Squad.h"
#include "GameLogic/GhostObject.h"
#include "GameLogic/Weapon.h"
#include "Common/LogicJobs.h"		// (G54) the logic's own helpers, for the big gathering searches
#include "Lib/Clock.h"						// (G54) Clock_Ticks, the big searches' time
#include "GameNetwork/GameInfo.h"		// (G130) the rules generations

#include "GameClient/Line2D.h"
#include "GameClient/ControlBar.h"
#include "GameClient/ObserverCamera.h"

#include <algorithm>
#include <set>
#include <float.h>

/* A hint that a cache line is about to be read. It reads nothing the program sees and decides
	 nothing, so no result can depend on it; on a compiler without one it is no code at all. */
#if defined(__GNUC__) || defined(__clang__)
	#define PM_PREFETCH(addr) __builtin_prefetch(addr)
#elif defined(_M_X64) || defined(_M_IX86)
	#include <xmmintrin.h>
	#define PM_PREFETCH(addr) _mm_prefetch((const char *)(addr), _MM_HINT_T0)
#elif defined(_M_ARM64)
	#include <intrin.h>
	#define PM_PREFETCH(addr) __prefetch(addr)
#else
	#define PM_PREFETCH(addr) ((void)0)
#endif

#ifdef _DEBUG
//#include "GameClient/InGameUI.h"	// for debugHints
#include "Common/PlayerList.h"
#endif

#ifdef PM_CACHE_TERRAIN_HEIGHT
#include "Common/MapObject.h"
#endif

/* Range queries this logic frame, and objects looked at inside them. Zeroed by
	 PartitionManager::update, read by the slow-frame log; counts only, no clock, because this sits
	 in the innermost loop of the most called function in the game. */
static Int thePartitionQueries = 0;
static Int thePartitionGathers = 0;
static Int thePartitionQueryObjects = 0;
/// (G115l) diagnostics: what getClosestObjects' own ring walk steps through, by the kind of query (0 the closest, 1 a
/// gather): walks, the radius they start with, cells, off the map, no player of the mask, empty, COIs, met before,
/// too far, refused by the filters, taken.  A "GCO WALK" line every 900 frames.
enum { GW_WALKS, GW_RADIUS, GW_CELLS, GW_OFFMAP, GW_MASKED, GW_EMPTY, GW_COIS, GW_DUP, GW_FAR, GW_FILTERED, GW_TAKEN, GW_COUNT };
static Int theGcoWalk[ 2 ][ GW_COUNT ];
static UnsignedInt theGcoWalkFrame = 0;

/// (G115l) diagnostics, "43:1" only: which code asks getClosestObjects, by the two return addresses above it (offsets into
/// the exe: the asker, and the asker's own caller - the first is a wrapper such as iterateObjectsInRange when it is one):
/// calls, objects looked at, time.  "GCO CALLER" lines every 900 frames, the dearest first.
extern Int GameMemory_stackOffsets( UnsignedInt64 *out, Int count );
extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
struct GcoCallerStat
{
	UnsignedInt64 site1, site2;
	Int calls, gathers, objects;
	Int64 ticks;
};
enum { GCO_CALLER_SLOTS = 1024 };
static GcoCallerStat theGcoCallers[ GCO_CALLER_SLOTS ];
static Int theGcoCallersOn = -1;
static Bool gcoCallersOn( void )
{
	if( theGcoCallersOn < 0 )
		theGcoCallersOn = GameLogic_autoTestCode( 43, NULL ) ? 1 : 0;
	return theGcoCallersOn != 0;
}
struct GcoCallerProbe
{
	UnsignedInt64 site1, site2;
	Int objectsBefore;
	Int64 started;
	Bool gather;
	GcoCallerProbe( Bool isGather, Int objectsNow ) : site1( 0 ), site2( 0 ), objectsBefore( objectsNow ), started( 0 ), gather( isGather )
	{
		if( !gcoCallersOn() )
			return;
		UnsignedInt64 st[ 4 ];
		const Int depth = GameMemory_stackOffsets( st, 3 );
		site1 = depth > 1 ? st[ 1 ] : 0;
		site2 = depth > 2 ? st[ 2 ] : 0;
		started = Clock_Ticks();
	}
	void finish( Int objectsNow )
	{
		if( started == 0 )
			return;
		const Int64 ticks = Clock_Ticks() - started;
		UnsignedInt64 h = ( site1 * 0x9E3779B97F4A7C15ULL ) ^ ( site2 * 0xC2B2AE3D27D4EB4FULL );
		for( Int probe = 0; probe < GCO_CALLER_SLOTS; ++probe )
		{
			GcoCallerStat &c = theGcoCallers[ ( h + probe ) % GCO_CALLER_SLOTS ];
			if( c.calls == 0 )
			{
				c.site1 = site1;
				c.site2 = site2;
			}
			if( c.site1 == site1 && c.site2 == site2 )
			{
				++c.calls;
				c.gathers += gather ? 1 : 0;
				c.objects += objectsNow - objectsBefore;
				c.ticks += ticks;
				return;
			}
		}
	}
};
static void reportGcoCallers( UnsignedInt frame )
{
	if( !gcoCallersOn() )
		return;
	std::vector< const GcoCallerStat * > used;
	for( Int k = 0; k < GCO_CALLER_SLOTS; ++k )
		if( theGcoCallers[ k ].calls > 0 )
			used.push_back( &theGcoCallers[ k ] );
	for( size_t a = 0; a < used.size(); ++a )		// dearest first (a handful of dozens: a plain selection)
		for( size_t b = a + 1; b < used.size(); ++b )
			if( used[ b ]->ticks > used[ a ]->ticks )
				std::swap( used[ a ], used[ b ] );
	const Int64 freq = Clock_Ticks_Per_Second();
	for( size_t a = 0; a < used.size() && a < 40; ++a )
	{
		const GcoCallerStat &c = *used[ a ];
		DEBUG_LOG(( "GCO CALLER frame %u: 0x%llx 0x%llx %d calls (%d gathers), %d objects, %.2f ms\n", frame,
			(unsigned long long)c.site1, (unsigned long long)c.site2, c.calls, c.gathers, c.objects,
			freq > 0 ? 1000.0 * (double)c.ticks / (double)freq : 0.0 ));
	}
	memset( theGcoCallers, 0, sizeof( theGcoCallers ) );
}

static void reportGcoWalk( void )
{
	const UnsignedInt frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
	if( frame == theGcoWalkFrame )
		return;
	theGcoWalkFrame = frame;
	if( frame % 900 != 0 )
		return;
	reportGcoCallers( frame );
	for( Int k = 0; k < 2; ++k )
	{
		const Int *w = theGcoWalk[ k ];
		DEBUG_LOG(( "GCO WALK frame %u %s: %d walks, radius %.1f, %d cells (off the map %d, skipped as holding nothing for it %d, empty %d), %d COIs (met before %d, too far %d, filtered %d, taken %d)\n",
			frame, k == 0 ? "closest" : "gather", w[ GW_WALKS ], w[ GW_WALKS ] > 0 ? (Real)w[ GW_RADIUS ] / (Real)w[ GW_WALKS ] : 0.0f,
			w[ GW_CELLS ], w[ GW_OFFMAP ], w[ GW_MASKED ], w[ GW_EMPTY ], w[ GW_COIS ], w[ GW_DUP ], w[ GW_FAR ], w[ GW_FILTERED ], w[ GW_TAKEN ] ));
	}
	memset( theGcoWalk, 0, sizeof( theGcoWalk ) );
}
/* the done flag a search leaves on every module it looked at, a new value each search: getClosestObjects
	 and (G93) walkRingsNearToFar take theirs from the one count */
static Int s_gcoIterFlag = 1;	// nonzero, thanks

Int PartitionManager::getQueryCountThisFrame( void ) { return thePartitionQueries; }
Int PartitionManager::getGatherCountThisFrame( void ) { return thePartitionGathers; }
Int PartitionManager::getQueryObjectCountThisFrame( void ) { return thePartitionQueryObjects; }
void PartitionManager::resetQueryCounts( void ) { thePartitionQueries = 0; thePartitionGathers = 0; thePartitionQueryObjects = 0; }

/* (G54) The big gathering searches since the game started (the logic thread's; the profile reads them at
	 its start and its end): split over the logic's helpers, done the old way although big, given back by a
	 chunk out of room, the objects they put in iterators, and the time in each kind. */
static UnsignedInt theBigGathersParallel = 0;
static UnsignedInt theBigGathersSequential = 0;
static UnsignedInt theBigGatherOverflows = 0;
static UnsignedInt theBigGathersFilteredHere = 0;		///< (G54b) of the split ones, those whose filters ran on the calling thread
static unsigned long long theBigGatherFound = 0;
static long long theBigGatherParallelTicks = 0;
static long long theBigGatherSequentialTicks = 0;

void PartitionManager::getBigGatherCounts( UnsignedInt &parallel, UnsignedInt &filteredHere, UnsignedInt &sequential,
	UnsignedInt &overflows, unsigned long long &found, long long &parallelTicks, long long &sequentialTicks )
{
	parallel = theBigGathersParallel;
	filteredHere = theBigGathersFilteredHere;
	sequential = theBigGathersSequential;
	overflows = theBigGatherOverflows;
	found = theBigGatherFound;
	parallelTicks = theBigGatherParallelTicks;
	sequentialTicks = theBigGatherSequentialTicks;
}

#ifdef DUMP_PERF_STATS
	long s_countInClosestObjects = 0;
	long s_countInClosestObjectsThisFrame = 0;
	Int64 s_timeInClosestObjects = 0;
	Int64 s_timeInClosestObjectsThisFrame = 0;
	UnsignedInt s_gcoPerfFrame = 0xffffffff;
#endif 

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);

const Real HUGE_DIST_SQR = (HUGE_DIST*HUGE_DIST);

#define DISABLE_INVALID_PREVENTION	//Steven, I had to turn this off because it was causing problem with map border resizing (USA04). -MW

//------------------------------------------------------------------------------ Performance Timers 
//#include "Common/PerfMetrics.h"
//#include "Common/PerfTimer.h"

//-------------------------------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//         Defines                                                         
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
static PartitionContactList* TheContactList = NULL;		///< set only while PartitionManager::update runs
static Bool theAnswersGood = FALSE;										///< (G134) the searches answered in the pause may still be taken
static Bool theAskingLate = FALSE;										///< (G140) the units have moved: the part of the tick after the physics phase
static void logQueriesAhead( void );									///< (G134)
static PartitionContactList* thePairStore = NULL;			///< the list update reuses every frame

//-----------------------------------------------------------------------------
//         Local Types                                                      
//-----------------------------------------------------------------------------
struct ThreatValueParms
{
	Int playerIndex;
	Real xCenter;
	Real yCenter;
	Real radius;
	UnsignedInt threatOrValue;
};

struct CollideInfo
{
	Coord3D position;
	GeometryInfo geom;
	Real angle;

	CollideInfo(const Coord3D* p, const GeometryInfo& g, Real a) : position(*p), geom(g), angle(a) { }
};

struct CellValueProcParms
{
	Int valueRequired;
	Bool greaterThan;
	ValueOrThreat valueType;
	PlayerMaskType allPlayersMask[MAX_PLAYER_COUNT];
	PlayerMaskType allowedPlayersMasks;
};

static int cellValueProc(PartitionCell* cell, void* userData);

/*
	Notes:
	-- collideLoc and collideNormal will only be filled in if result is true;
			they are undefined if result is false.
	-- either collideLoc or collideNormal may be null if you don't need 'em.
	-- collideLoc is not guaranteed to lie precisely on either 'a' or 'b'! 
			(this matters iff the objects are overlapping and thus have multiple/ambiguous 
			collision points; we pick an 'in-between' spot to simplify matters, such that
			the same spot will be used for the collision in both directions)
	-- collideNormal is the normal the collision surface at 'a' at collideLoc.
			(thus the normal for b is exactly opposite in direction)
	-- collideNormal is guaranteed to be a unit vector
*/
typedef Bool (*CollideTestProc)(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);

// if the dist is greater than maxDist, return false, and the output stuff is undefined.
typedef Bool (*DistCalcProc)
(
	const Coord3D *posA, 
	const Object *objA, 
	const Coord3D *posB, 
	const Object *objB, 
	Real& abDistSqr, 
	Coord3D& abVec,
	Real maxDistSqr
); 

//-----------------------------------------------------------------------------
//         Inline Functions                                                      
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
#define NO_FILTER_PROFILING

#ifdef FILTER_PROFILING
Bool DoFilterProfiling = false;
#endif

//DECLARE_PERF_TIMER(filtersAllow)
inline Bool filtersAllow(PartitionFilter **filters, Object *objOther)
{
	//USE_PERF_TIMER(filtersAllow)
#ifdef FILTER_PROFILING
	const Int MAXR = 32;
	static const char* names[MAXR];
	static Int rejections[MAXR];
	static Int usefulRejections[MAXR];
	static Int calls = 0;
	static Int maxEver = 0;

	Int idx;
	Bool allow = true;

	if (DoFilterProfiling)
	{
		if (calls == 0)
		{
			for (idx = 0; idx < MAXR; ++idx)
			{
				names[idx] = NULL;
				rejections[idx] = 0;
				usefulRejections[idx] = 0;
			}
			maxEver = 0;
		}
		++calls;
	}

	for (PartitionFilter **fp = filters; fp && *fp; fp++)
	{
		if (!(*fp)->allow(objOther))
		{
			if (DoFilterProfiling)
			{
				const char** namesarr = names;
				for (idx = 0; idx < maxEver; ++idx)
					if (namesarr[idx] == (*fp)->debugGetName())
						break;
				if (idx == maxEver)
				{
					namesarr[maxEver++] = (*fp)->debugGetName();
					DEBUG_ASSERTCRASH(maxEver<MAXR,("hmm, enlarge this array"));
				}
				++rejections[idx];
				if (allow)
					++usefulRejections[idx];
				allow = false;
				if (maxEver < idx)
					maxEver = idx;
			}
			else
			{
				return false;
			}
		}
	}

	if (DoFilterProfiling && calls > 0 && calls % 1000==0)
	{
		DEBUG_LOG(("\n\n"));
		for (idx = 0; idx < maxEver; idx++)
		{
			DEBUG_LOG(("rejections[%s] = %d (useful = %d)\n",names[idx],rejections[idx],usefulRejections[idx]));
		}
	}

	return allow;
#else
	for (PartitionFilter **fp = filters; fp && *fp; fp++)
	{
		if (!(*fp)->allow(objOther))
		{
			return false;
		}
	}
	// assume true if no filters rejected it	
	return true;
#endif
}

//-----------------------------------------------------------------------------
inline void vecDiff_2D(const Coord3D *posA, const Coord3D *posB, Coord3D *resultVec)
{
	DEBUG_ASSERTCRASH(posA && posB && resultVec, ("null parm"));
	resultVec->x = posA->x - posB->x;
	resultVec->y = posA->y - posB->y;
	resultVec->z = 0.0f;
}

//-----------------------------------------------------------------------------
inline void vecDiff_3D(const Coord3D *posA, const Coord3D *posB, Coord3D *resultVec)
{
	DEBUG_ASSERTCRASH(posA && posB && resultVec, ("null parm"));
	resultVec->x = posA->x - posB->x;
	resultVec->y = posA->y - posB->y;
	resultVec->z = posA->z - posB->z;
}

//-----------------------------------------------------------------------------
inline Real calcSqrDist_2D(const Coord3D *dist)
{
	return sqr(dist->x) + sqr(dist->y);
}

//-----------------------------------------------------------------------------
inline Real calcSqrDist_3D(const Coord3D *dist)
{
	return sqr(dist->x) + sqr(dist->y) + sqr(dist->z);
}

//-----------------------------------------------------------------------------
inline Int absInt(Int a)
{
	if (a < 0) return -a; else return a;
}

//-----------------------------------------------------------------------------
inline Int minInt(Int a, Int b)
{
	if (a < b) return a; else return b;
}

//-----------------------------------------------------------------------------
inline Int maxInt(Int a, Int b)
{
	if (a > b) return a; else return b;
}

//-----------------------------------------------------------------------------
inline Real minReal(Real a, Real b)
{
	if (a < b) return a; else return b;
}

//-----------------------------------------------------------------------------
inline Real maxReal(Real a, Real b)
{
	if (a > b) return a; else return b;
}

//-----------------------------------------------------------------------------
//         Local Functions                                                      
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------

static void projectCoord3D(Coord3D *coord, const Coord3D *unitDir, Real dist);
static void flipCoord3D(Coord3D *coord);

static void rectToFourPoints(
	const CollideInfo *a,		// z is ignored
	Coord2D pts[]
);
static void testRotatedPointsAgainstRect(
	const Coord2D *pts,				// an array of 4
	const CollideInfo *a,
	Coord2D *avg,
	Int *avgTot
);

static Bool xy_collideTest_Rect_Rect(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool xy_collideTest_Rect_Circle(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool xy_collideTest_Circle_Rect(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool xy_collideTest_Circle_Circle(const Coord3D *a_pos, const Coord3D *b_pos, const Real a_radius, const Real b_radius, CollideLocAndNormal *cinfo);

static Bool collideTest_Sphere_Sphere(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool collideTest_Sphere_Cylinder(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool collideTest_Sphere_Box(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool collideTest_Cylinder_Sphere(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool collideTest_Cylinder_Cylinder(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool collideTest_Cylinder_Box(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool collideTest_Box_Sphere(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool collideTest_Box_Cylinder(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);
static Bool collideTest_Box_Box(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo);

static Bool distCalcProc_CenterAndCenter_2D(const Coord3D *posA, const Object *objA, const Coord3D *posB, const Object *objB, Real& abDistSqr, Coord3D& abVec, Real maxDistSqr); 
static Bool distCalcProc_BoundaryAndBoundary_2D(const Coord3D *posA, const Object *objA, const Coord3D *posB, const Object *objB, Real& abDistSqr, Coord3D& abVec, Real maxDistSqr); 
static Bool distCalcProc_CenterAndCenter_3D(const Coord3D *posA, const Object *objA, const Coord3D *posB, const Object *objB, Real& abDistSqr, Coord3D& abVec, Real maxDistSqr); 
static Bool distCalcProc_BoundaryAndBoundary_3D(const Coord3D *posA, const Object *objA, const Coord3D *posB, const Object *objB, Real& abDistSqr, Coord3D& abVec, Real maxDistSqr); 

//-----------------------------------------------------------------------------
inline void projectCoord3D(Coord3D *coord, const Coord3D *unitDir, Real dist)
{
	coord->x += unitDir->x * dist;
	coord->y += unitDir->y * dist;
	coord->z += unitDir->z * dist;
}

//-----------------------------------------------------------------------------
inline void flipCoord3D(Coord3D *coord)
{
	coord->x = -coord->x;
	coord->y = -coord->y;
	coord->z = -coord->z;
}

//-----------------------------------------------------------------------------
static void testRotatedPointsAgainstRect(
	const Coord2D *pts,				// an array of 4
	const CollideInfo *a,
	Coord2D *avg,
	Int *avgTot
)
{
	//DEBUG_ASSERTCRASH(a->geom.getGeomType() == GEOMETRY_BOX, ("only boxes are ok here"));
	Real major = a->geom.getMajorRadius();
	Real minor = (a->geom.getGeomType() == GEOMETRY_SPHERE) ? a->geom.getMajorRadius() : a->geom.getMinorRadius();

	Real c = (Real)Cos(-a->angle);
	Real s = (Real)Sin(-a->angle);

	for (Int i = 0; i < 4; ++i, ++pts)
	{
		// convert to a delta relative to rect ctr
		Real ptx = pts->x - a->position.x;
		Real pty = pts->y - a->position.y;

		// inverse-rotate it to the right coord system
		Real ptx_new = (Real)fabs(ptx*c - pty*s);
		Real pty_new = (Real)fabs(ptx*s + pty*c);

		#ifdef INTENSE_DEBUG
		Real mag_a = sqr(ptx)+sqr(pty);
		Real mag_b = sqr(ptx_new)+sqr(pty_new);
		DEBUG_ASSERTCRASH(fabs(mag_a - mag_b) <= 1.0, ("hmm, unlikely")); 
		#endif

		if (ptx_new <= major && pty_new <= minor)
		{
			avg->x += pts->x;
			avg->y += pts->y;
			*avgTot += 1;
		}
	}
}

//-----------------------------------------------------------------------------
static void rectToFourPoints(
	const CollideInfo *a,		// z is ignored
	Coord2D pts[]
)
{
	Real c = (Real)Cos(a->angle);
	Real s = (Real)Sin(a->angle);

	Real exc = a->geom.getMajorRadius()*c;
	Real eyc = a->geom.getMinorRadius()*c;
	Real exs = a->geom.getMajorRadius()*s;
	Real eys = a->geom.getMinorRadius()*s;

	// tl
	pts[0].x = a->position.x - exc - eys;
	pts[0].y = a->position.y + eyc - exs;

	// tr
	pts[1].x = a->position.x + exc - eys;
	pts[1].y = a->position.y + eyc + exs;

	// bl
	pts[2].x = a->position.x - exc + eys;
	pts[2].y = a->position.y - eyc - exs;

	// br
	pts[3].x = a->position.x + exc + eys;
	pts[3].y = a->position.y - eyc + exs;
}

//-----------------------------------------------------------------------------
/**
	2d utility routine for rect/cyl & rect/sphere collisions testing.
*/
static Bool xy_collideTest_Circle_Rect(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	Bool result = xy_collideTest_Rect_Circle(b, a, cinfo);
	if (cinfo)
		flipCoord3D(&cinfo->normal);
	return result;
}

//-----------------------------------------------------------------------------
/**
	2d utility routine for rect/cyl & rect/sphere collisions testing.
*/
static Bool xy_collideTest_Rect_Circle(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
#if 1
	/// @todo srj -- this is better than the other one, since it actually handles rotated rects,
	// but still not as accurate as is could be. (srj)
	CollideInfo btmp = *b;
	btmp.geom.setMinorRadius(btmp.geom.getMajorRadius());
	return xy_collideTest_Rect_Rect(a, &btmp, cinfo);
#else
	// note, this actually tests the intersection of the the rect with the circle's
	// bounding box. in practice, this is usually good enough, since most of
	// our sphere/cyl shapes are small relative to boxes. (in fact, the WWMath
	// library takes a similar shortcut when colliding spheres with boxes in 3d.
	// so I figured it was probably good enough for us too.)

	Real circ_l = b->position.x - b->geom.getMajorRadius();
	Real circ_r = b->position.x + b->geom.getMajorRadius();
	Real circ_t = b->position.y - b->geom.getMajorRadius();
	Real circ_b = b->position.y + b->geom.getMajorRadius();
	Real rect_l = a->position.x - a->geom.getMajorRadius();
	Real rect_r = a->position.x + a->geom.getMajorRadius();
	Real rect_t = a->position.y - a->geom.getMinorRadius();
	Real rect_b = a->position.y + a->geom.getMinorRadius();

	if (circ_r >= rect_l &&	circ_l <= rect_r &&
		circ_b >= rect_t &&	circ_t <= rect_b)
	{
		if (cinfo)
		{
			vecDiff_2D(&b->position, &a->position, &cinfo->normal);
			cinfo->normal.normalize();
			cinfo->loc.x = (maxReal(circ_l, rect_l) + minReal(circ_r, rect_r)) * 0.5f;
			cinfo->loc.y = (maxReal(circ_t, rect_t) + minReal(circ_b, rect_b)) * 0.5f;
			cinfo->loc.z = (a->position.z + b->position.z) * 0.5f;
		}
		return true;
	}
	return false;
#endif
}

//-----------------------------------------------------------------------------
/**
	2d utility routine for cyl & sphere collisions testing.
*/
static Bool xy_collideTest_Circle_Circle(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	Coord3D diff;
	vecDiff_2D(&b->position, &a->position, &diff);
	Real distSqr = calcSqrDist_2D(&diff);
	Real touchingDistSqr = sqr(a->geom.getMajorRadius() + b->geom.getMajorRadius());
	if (distSqr <= touchingDistSqr)
	{
		// calc the approximate location and normal.
		if (cinfo)
		{
			cinfo->normal = diff;
			cinfo->normal.normalize();
			cinfo->loc = a->position;
			projectCoord3D(&cinfo->loc, &cinfo->normal, a->geom.getMajorRadius());
		}
		
		return true;
	}
	return false;
}

//-----------------------------------------------------------------------------
/**
	2d utility routine for rect collisions testing.
*/
static Bool xy_collideTest_Rect_Rect(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	Coord2D pts[4];
	Coord2D avg; avg.x = avg.y = 0.0f;
	Int avgTot = 0;

	rectToFourPoints(a, pts);
	testRotatedPointsAgainstRect(pts, b, &avg, &avgTot);

	rectToFourPoints(b, pts);
	testRotatedPointsAgainstRect(pts, a, &avg, &avgTot);
	
	if (avgTot > 0)
	{
		if (cinfo)
		{
			// this is a little hokey, but generally adequate...
			cinfo->loc.x = avg.x / avgTot;
			cinfo->loc.y = avg.y / avgTot;
			cinfo->loc.z = (a->position.z + b->position.z) * 0.5f;

			// yow, what exactly does it mean to find the normal to two *intersecting*
			// rects? with "true" physics we could project ahead and determine 
			// what the collision point would be, which would of course always
			// give a perfect, symmetrical normal. however, we almost always determine
			// collisions "after the fact" and thus the rects already intersect, meaning
			// that it's tricky to find the normal. we could do it the "right" way, which 
			// would be to back up the objects to find the perfect point (see above), but
			// we don't have velocity information at this point, so we can't really
			// do that. so, naturally, we provide a (poor) guess by just doing the center-to-center
			// normal. this is rarely the correct surface normal for a box-box collision,
			// but until I either (a) rewrite everything to have predictive collisions, 
			// or (b) come up with a better definition of a useful normal in this case,
			// I'm not sure we can do a whole lot better... (srj)
			vecDiff_2D(&b->position, &a->position, &cinfo->normal);
			cinfo->normal.normalize();
		}
		return true;
	}
	return false;
}

//-----------------------------------------------------------------------------
inline Bool z_collideTest_Sphere_Nonsphere(CollideTestProc xyproc, const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	// case 1: center of sphere is within the nonsphere z-space.
	if (a->position.z >= b->position.z && a->position.z <= b->position.z + b->geom.getMaxHeightAbovePosition())
	{
		if (xyproc(a, b, cinfo))
		{
			// a side-to-side collision; just need to adjust the z-coord of collideLoc
			if (cinfo)
			{
				cinfo->loc.z = a->position.z;
			}
			return true;
		}
		return false;
	}

	// case 2: center of sphere is above or below nonsphere, but within
	// major-radius of top or bottom.

	// 2a: sphere is below the nonsphere
	Real b_bot = b->position.z;
	if (a->position.z < b_bot && a->position.z + a->geom.getMajorRadius() >= b_bot)
	{
		// find the radius of the slice of the sphere that is at b_bot
		CollideInfo amod = *a;
		amod.position.z = b_bot;
		amod.geom.setMajorRadius((Real)sqrtf(sqr(a->geom.getMajorRadius()) - sqr(b_bot - a->position.z)));
		if (xyproc(&amod, b, cinfo))
		{
			// if you want to have 'end' collisions, you should add something like:
			//		if (circle a is contained by circle b) normal points straight up;
			// but since that's currently never possible (and even if it was, wouldn't matter)
			// we don't bother with the calculation.
			return true;
		}
		return false;
	}

	// 2b: sphere is above the nonsphere
	Real b_top = b->position.z + b->geom.getMaxHeightAbovePosition();
	if (a->position.z > b_top && a->position.z - a->geom.getMajorRadius() <= b_top)
	{
		CollideInfo amod = *a;
		amod.position.z = b_top;
		amod.geom.setMajorRadius((Real)sqrtf(sqr(a->geom.getMajorRadius()) - sqr(a->position.z - b_top)));
		if (xyproc(&amod, b, cinfo))
		{
			// if you want to have 'end' collisions, you should add something like:
			//		if (circle a is contained by circle b) normal points straight down;
			// but since that's currently never possible (and even if it was, wouldn't matter)
			// we don't bother with the calculation.
			return true;
		}
		return false;
	}

	return false;
}

//-----------------------------------------------------------------------------
inline Bool z_collideTest_Nonsphere_Nonsphere(CollideTestProc xyproc, const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	// note: we already know that there is a z-intersection (our caller filters that out)
	// so we need not recheck that here.

	// Preflight for close objects.
	Real dSqr = sqr(a->position.x-b->position.x) + sqr(a->position.y-b->position.y);
	Real minRadius = a->geom.getMajorRadius();
	Real r = a->geom.getMinorRadius();
	if (minRadius>r) minRadius = r;
	r = b->geom.getMajorRadius();
	if (minRadius>r) minRadius = r;
	r = b->geom.getMinorRadius();
	if (minRadius>r) minRadius = r;
	
	Bool closeEnough = sqr(minRadius) > dSqr;

	if (closeEnough || xyproc(a, b, cinfo))
	{
		// since we allow objects to overlap at times, how do we distinguish
		// between a "top-to-bottom" vs "side-to-side" collision?
		// currently, we don't: cylindrical shapes currently never collide
		// top-to-bottom, so we just declare everything to be side-to-side.
		// if this changes, need to smarten this.

		// case 1: side-to-side collision
		// just need to adjust the z-coord of collideLoc
		if (cinfo)
		{
			if (b->position.z > a->position.z)
				cinfo->loc.z = (b->position.z + a->position.z + a->geom.getMaxHeightAbovePosition()) * 0.5f;
			else
				cinfo->loc.z = (a->position.z + b->position.z + b->geom.getMaxHeightAbovePosition()) * 0.5f;
		}
		return true;
	}

	return false;
}

//-----------------------------------------------------------------------------
static Bool collideTest_Sphere_Sphere(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	Coord3D diff;
	vecDiff_3D(&b->position, &a->position, &diff);
	Real distSqr = calcSqrDist_3D(&diff);
	Real touchingDistSqr = sqr(a->geom.getMajorRadius() + b->geom.getMajorRadius());
	if (distSqr <= touchingDistSqr)
	{
		if (cinfo)
		{
			cinfo->normal = diff;
			cinfo->normal.normalize();
			cinfo->loc = a->position;
			projectCoord3D(&cinfo->loc, &cinfo->normal, a->geom.getMajorRadius());
		}

		return true;
	}
	return false;
}

//-----------------------------------------------------------------------------
static Bool collideTest_Sphere_Cylinder(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	return z_collideTest_Sphere_Nonsphere(xy_collideTest_Circle_Circle, a, b, cinfo);
}

//-----------------------------------------------------------------------------
static Bool collideTest_Sphere_Box(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	return z_collideTest_Sphere_Nonsphere(xy_collideTest_Circle_Rect, a, b, cinfo);
}

//-----------------------------------------------------------------------------
static Bool collideTest_Cylinder_Sphere(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	Bool result = z_collideTest_Sphere_Nonsphere(xy_collideTest_Circle_Circle, b, a, cinfo);
	if (cinfo)
		flipCoord3D(&cinfo->normal);
	return result;
}

//-----------------------------------------------------------------------------
static Bool collideTest_Cylinder_Cylinder(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	return z_collideTest_Nonsphere_Nonsphere(xy_collideTest_Circle_Circle, a, b, cinfo);
}

//-----------------------------------------------------------------------------
static Bool collideTest_Cylinder_Box(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	return z_collideTest_Nonsphere_Nonsphere(xy_collideTest_Circle_Rect, a, b, cinfo);
}

//-----------------------------------------------------------------------------
static Bool collideTest_Box_Sphere(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	Bool result = z_collideTest_Sphere_Nonsphere(xy_collideTest_Circle_Rect, b, a, cinfo);
	if (cinfo)
		flipCoord3D(&cinfo->normal);
	return result;
}

//-----------------------------------------------------------------------------
static Bool collideTest_Box_Cylinder(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	return z_collideTest_Nonsphere_Nonsphere(xy_collideTest_Rect_Circle, a, b, cinfo);
}

//-----------------------------------------------------------------------------
static Bool collideTest_Box_Box(const CollideInfo *a, const CollideInfo *b, CollideLocAndNormal *cinfo)
{
	return z_collideTest_Nonsphere_Nonsphere(xy_collideTest_Rect_Rect, a, b, cinfo);
}

//-----------------------------------------------------------------------------
static Bool distCalcProc_CenterAndCenter_2D(
	const Coord3D *posA, 
	const Object *objA, 
	const Coord3D *posB, 
	const Object *objB, 
	Real& abDistSqr, 
	Coord3D& abVec,
	Real maxDistSqr
)
{
	// note that object positions are defined as the bottom center of the geometry,
	// thus we must add the radius to the z coord to get the proper center of the bounding sphere.
	Coord3D diff;
	diff.x = posB->x - posA->x;
	diff.y = posB->y - posA->y;
	diff.z = 0.0f;
	
	//if (abDistSqr)
	{
		abDistSqr = sqr(diff.x) + sqr(diff.y);
	}

	//if (abVec)
	{
		abVec = diff;
	}

	return abDistSqr < maxDistSqr;
}

//-----------------------------------------------------------------------------
static Bool distCalcProc_BoundaryAndBoundary_2D(
	const Coord3D *posA, 
	const Object *objA, 
	const Coord3D *posB, 
	const Object *objB, 
	Real& abDistSqr, 
	Coord3D& abVec,
	Real maxDistSqr
)
{
	Coord3D diff;
	diff.x = posB->x - posA->x;
	diff.y = posB->y - posA->y;
	diff.z = 0.0f;
	
	Real actualDistSqr = sqr(diff.x) + sqr(diff.y);

	Real shrinkFactor = 1.0f;
	Real shrunkenDistSqr = actualDistSqr;
	Real totalRad = (objA ? objA->getGeometryInfo().getBoundingCircleRadius() : 0.0f) + 
							(objB ? objB->getGeometryInfo().getBoundingCircleRadius() : 0.0f);

	if (totalRad > 0.0f)
	{
		Real actualDist = sqrtf(actualDistSqr);
		Real shrunkenDist = actualDist - totalRad;
		if (shrunkenDist <= 0.0f) 
		{
			shrinkFactor = 0.0f;
			shrunkenDistSqr = 0.0f;	// sorry, distances can't be negative
		}
		else 
		{
			shrinkFactor = shrunkenDist / actualDist;
			shrunkenDistSqr = sqr(shrunkenDist);
		}
	}

	//if (abDistSqr)
	{
		abDistSqr = shrunkenDistSqr;
	}

	//if (abVec)
	{
		DEBUG_ASSERTCRASH(shrinkFactor >= 0.0f && shrinkFactor <= 1.0f, ("Hmm, this should not be possible."));
		diff.x *= shrinkFactor;
		diff.y *= shrinkFactor;
		abVec = diff;
	}
	return abDistSqr < maxDistSqr;
}

//-----------------------------------------------------------------------------
static Bool distCalcProc_CenterAndCenter_3D(
	const Coord3D *posA, 
	const Object *objA, 
	const Coord3D *posB, 
	const Object *objB, 
	Real& abDistSqr, 
	Coord3D& abVec,
	Real maxDistSqr
)
{
	// note that object positions are defined as the bottom center of the geometry,
	// thus we must add the radius to the z coord to get the proper center of the bounding sphere.
	Coord3D diff;
	diff.x = posB->x - posA->x;
	diff.y = posB->y - posA->y;
	diff.z = posB->z - posA->z;
	
	//if (abDistSqr)
	{
		abDistSqr = sqr(diff.x) + sqr(diff.y) + sqr(diff.z);
	}

	//if (abVec)
	{
		abVec = diff;
	}
	return abDistSqr < maxDistSqr;
}

//-----------------------------------------------------------------------------
static Bool distCalcProc_BoundaryAndBoundary_3D(
	const Coord3D *posA, 
	const Object *objA, 
	const Coord3D *posB, 
	const Object *objB, 
	Real& abDistSqr, 
	Coord3D& abVec,
	Real maxDistSqr
)
{
	const GeometryInfo* geomA = objA ? &objA->getGeometryInfo() : NULL;
	const GeometryInfo* geomB = objB ? &objB->getGeometryInfo() : NULL;

	// note that object positions are defined as the bottom center of the geometry,
	// thus we must add the radius to the z coord to get the proper center of the bounding sphere.
	Coord3D diff;
	diff.x = posB->x - posA->x;
	diff.y = posB->y - posA->y;
	diff.z = ((posB->z + (geomB ? geomB->getZDeltaToCenterPosition() : 0.0f)) 
						- (posA->z + (geomA ? geomA->getZDeltaToCenterPosition() : 0.0f)));
	
	Real actualDistSqr = sqr(diff.x) + sqr(diff.y) + sqr(diff.z);

	Real shrinkFactor = 1.0f;
	Real shrunkenDistSqr = actualDistSqr;
	Real totalRad = (geomA?geomA->getBoundingSphereRadius():0) + (geomB?geomB->getBoundingSphereRadius():0);
	if (totalRad > 0.0f)
	{
		Real actualDist = sqrtf(actualDistSqr);
		Real shrunkenDist = actualDist - totalRad;
		if (shrunkenDist <= 0.0f) 
		{
			shrinkFactor = 0.0f;
			shrunkenDistSqr = 0.0f;	// sorry, distances can't be negative
		}
		else 
		{
			shrinkFactor = shrunkenDist / actualDist;
			shrunkenDistSqr = sqr(shrunkenDist);
		}
	}

	//if (abDistSqr)
	{
		abDistSqr = shrunkenDistSqr;
	}

	//if (abVec)
	{
		DEBUG_ASSERTCRASH(shrinkFactor >= 0.0f && shrinkFactor <= 1.0f, ("Hmm, this should not be possible."));
		diff.x *= shrinkFactor;
		diff.y *= shrinkFactor;
		diff.z *= shrinkFactor;
		abVec = diff;
	}
	return abDistSqr < maxDistSqr;
}

//-----------------------------------------------------------------------------
//         Private Types                                                     
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
//         Private Data                                                     
//-----------------------------------------------------------------------------

static DistCalcProc theDistCalcProcs[] = 
{ 
	distCalcProc_CenterAndCenter_2D, 
	distCalcProc_CenterAndCenter_3D,
	distCalcProc_BoundaryAndBoundary_2D, 
	distCalcProc_BoundaryAndBoundary_3D, 
};

// NOTE: This *DEPENDS* on the order of the geometry enum defines
static CollideTestProc theCollideTestProcs[] = 
{
	collideTest_Sphere_Sphere,
	collideTest_Sphere_Cylinder,
	collideTest_Sphere_Box,
	collideTest_Cylinder_Sphere,
	collideTest_Cylinder_Cylinder,
	collideTest_Cylinder_Box,
	collideTest_Box_Sphere,
	collideTest_Box_Cylinder,
	collideTest_Box_Box
};

//-----------------------------------------------------------------------------
//         Public Data                                                      
//-----------------------------------------------------------------------------
PartitionManager *ThePartitionManager = NULL;  ///< the object manager singleton

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

/*
	The pairs one PartitionManager::update finds, kept from frame to frame so that nothing is
	allocated per pair.  EA's list took a pool block per pair through the pool's lock, and found
	duplicates in a fixed 5381-socket chained hash; four hundred Raptors over one base make tens of
	thousands of pairs a frame, so the chains grew long: the search was the costliest function of
	that fight and the blocks were half of all the pool lock's work (issue 144, AOD Super V with
	650 jets).  Here the pairs sit in an array in the order they
	were found and the duplicate check is an open-addressed table that doubles with the pair count.
	EA's list was walked newest first, so processContactList walks the array from the back: the
	same pairs, compared by the same pointers, reach onCollide in the same order.
*/
class PartitionContactList
{
private:

	struct Contact
	{
		PartitionData*	m_obj;			///< one object that is possibly colliding
		PartitionData*	m_other;		///< the other object
		UnsignedInt			m_hash;			///< hashPartitionPair of the two
	};

	struct Slot
	{
		Int							m_contact;		///< index into m_contacts
		UnsignedInt			m_generation;	///< the slot is empty unless this is m_generation
	};

	enum { FIRST_SLOT_COUNT = 4096 };	// a power of two; 32KB, about the size of EA's table

	std::vector<Contact>	m_contacts;
	std::vector<Slot>			m_slots;
	UnsignedInt						m_generation;

	void growSlots();

public:

	PartitionContactList() : m_slots(FIRST_SLOT_COUNT), m_generation(1), m_moverStamp(0)
	{
	}

	/**
		add a pair of objects to the contact list. If the pair is already
		present (in either this order or reverse order), nothing is done.
		Note that it is OK for other==null (this indicates a collisions with
		the ground) but it is not OK for obj==null.
	*/
	void addToContactList(PartitionData *obj, PartitionData *other);

	/**
		process all pairs in the contact list: first, determine if they
		truly collide, based on their geometry. if so, call the collide
		actions for each object in the pair.
	*/
	void processContactList();

	/// (G115c) the pairs' geometry tests on the logic's helpers, before processContactList walks them; FALSE: none made
	Bool prepareEarlyContactTests();
	static void earlyContactJob( Int index, void *context );

	/**
		discard the contents of the contact list.
	*/
	void resetContactList();

	/**
		remove any contacts that refer to the given data.
	*/
	void removeSpecificPartitionData(PartitionData* data);

	/* (G133, rules generation 43) The same in two steps, as Recoil does its units' collisions.  Until 43 a moved object's
		 pairs were looked for as soon as it was filed in its cells, with those after it still in their old ones, listed one
		 by one and tested one by one, some ten thousand a tick late in a big match, of which a few hundred touch.  Now the
		 movers are listed first, all filed; then each one's pairs are found and tested on the logic's helpers, which only
		 reads; and the ones that touch are worked through in the order of the movers, the last one first, as before.  A pair
		 of two movers is the first one's.  Which thread tested what decides nothing. */
	void beginMovers();
	void addMover( PartitionData *data );
	void testMovers();				///< every mover's pairs, found and tested
	void processTouches();		///< the pairs that touch: their collide actions, one after another

private:

	struct Touch
	{
		PartitionData				*obj;			///< the mover; NULL once either side has left the grid
		PartitionData				*other;
		CollideLocAndNormal	cinfo;
	};
	struct MoverTouches			///< where a mover's touches are: which thread's, from where, how many
	{
		Int room, first, count;
	};
	struct Met							///< one of a thread's table of what the mover in hand has met
	{
		const PartitionData	*who;
		UnsignedInt					turn;
	};
	struct Room							///< a thread's own
	{
		std::vector<Touch>	touches;
		std::vector<Met>		met;				///< a power of two, open addressing
		UnsignedInt					turn;
		Int									tested;
		char								apart[ 64 ];	///< its neighbour's counters are not in the same line
		Room() : turn( 0 ), tested( 0 ) { }
	};
	enum { MAX_ROOMS = 16, FIRST_MET_COUNT = 512 };

	std::vector<PartitionData *>	m_movers;
	std::vector<MoverTouches>			m_moverTouches;
	UnsignedInt										m_moverStamp;
	Room													m_rooms[ MAX_ROOMS ];

	static void testMoverJob( Int index, void *context );
	static Bool meet( Room &room, const PartitionData *who, Int &metCount );
	static void collide( PartitionData *&objData, PartitionData *&otherData, CollideLocAndNormal &cinfo );

};

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

#ifdef FASTER_GCO
// nothing
#else
//-----------------------------------------------------------------------------
CellOutwardIterator::CellOutwardIterator(PartitionManager *mgr, Int x, Int y)
{
	m_mgr = mgr;
	m_cellCenterX = x;
	m_cellCenterY = y;
	m_cellRadius = 0;
	m_maxRadius = maxInt(maxInt(x, mgr->getCellCountX() - x), maxInt(y, mgr->getCellCountY() - y));
	m_delta[0] = m_delta[1] = 0;
	m_inc = -1;
	m_cnt = 0;
	m_axis = 1;
	m_iter = 1;
	m_delta[m_axis] -= m_inc;
}

//-----------------------------------------------------------------------------
CellOutwardIterator::~CellOutwardIterator()
{
}

//-----------------------------------------------------------------------------
PartitionCell *CellOutwardIterator::nextCell(Bool skipEmpties)
{

try_again:

	if (m_cellRadius <= m_maxRadius)
	{

		if (m_iter > 0)
		{
			m_delta[m_axis] += m_inc;
			--m_iter;
			PartitionCell *cell = m_mgr->getCellAt(m_cellCenterX + m_delta[0], m_cellCenterY + m_delta[1]);
			if (!cell)
				goto try_again;
			if (skipEmpties && !cell->getFirstCoiInCell())
				goto try_again;
			return cell;
		}

		m_axis += 1;
		if (m_axis >= 2)
		{
			m_axis = 0;
			m_inc = -m_inc;
			m_cnt += 1;
			m_cellRadius = maxInt(absInt(m_delta[0]), absInt(m_delta[1]));
		}

		m_iter = m_cnt;
		goto try_again;
	}

	return NULL;
}
#endif

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
CellAndObjectIntersection::CellAndObjectIntersection()
{
	m_cell = NULL;
	m_module = NULL;
	m_prevCoi = NULL;
	m_nextCoi = NULL;
}

//-----------------------------------------------------------------------------
CellAndObjectIntersection::~CellAndObjectIntersection()
{
	DEBUG_ASSERTCRASH(m_prevCoi == NULL && m_nextCoi == NULL, ("destroying a linked COI"));
	DEBUG_ASSERTCRASH(!getModule(), ("destroying an in-use COI"));
}

//-----------------------------------------------------------------------------
void CellAndObjectIntersection::friend_addToCellList(CellAndObjectIntersection **pListHead)
{
	DEBUG_ASSERTCRASH(m_prevCoi == NULL && m_nextCoi == NULL && *pListHead != this, ("trying to add a cell to list, but it appears to already be in a list"));
	
	this->m_nextCoi = *pListHead;
	if (*pListHead)
		(*pListHead)->m_prevCoi = this;
	*pListHead = this;
}

//-----------------------------------------------------------------------------
void CellAndObjectIntersection::friend_removeFromCellList(CellAndObjectIntersection **pListHead)
{
#define DEBUG_ASSERTINLIST(c) \
	DEBUG_ASSERTCRASH((c)->m_prevCoi != NULL || (c)->m_nextCoi != NULL || *pListHead == (c), ("cell is not in list"));

	DEBUG_ASSERTINLIST(this);

	if (this->m_prevCoi)
	{
		DEBUG_ASSERTINLIST(this->m_prevCoi);
		DEBUG_ASSERTCRASH(*pListHead != this, ("bad linkage"));
		this->m_prevCoi->m_nextCoi = this->m_nextCoi;
	}
	else
	{
		DEBUG_ASSERTCRASH(*pListHead == this, ("bad linkage"));
		*pListHead = this->m_nextCoi;
	}

	if (this->m_nextCoi)
	{
		DEBUG_ASSERTINLIST(this->m_nextCoi);
		this->m_nextCoi->m_prevCoi = this->m_prevCoi;
	}

	this->m_prevCoi = NULL;
	this->m_nextCoi = NULL;

#undef DEBUG_ASSERTINLIST
}

//-----------------------------------------------------------------------------
void CellAndObjectIntersection::addCoverage(PartitionCell *cell, PartitionData *module)
{
	DEBUG_ASSERTCRASH(m_cell == NULL || m_cell == cell, ("mismatch"));
	DEBUG_ASSERTCRASH(m_module == NULL || m_module == module, ("mismatch"));

	if (m_module != NULL && m_module != module)
	{
		DEBUG_CRASH(("COI already in use by another module!"));
		return;
	}

	if (m_cell == NULL)
	{
		cell->friend_addToCellList(this);
		cell->addPlayerCoi(module->friend_getCountedPlayer());
		if (module->friend_isSightBlocker())
			cell->addSightBlockerCoi();
	}

	m_cell = cell;
	m_module = module;
}

//-----------------------------------------------------------------------------
void CellAndObjectIntersection::removeAllCoverage()
{
	if (m_module == NULL)
	{
		DEBUG_CRASH(("COI not in use"));
		return;
	}

	m_cell->friend_removeFromCellList(this);
	m_cell->removePlayerCoi(m_module->friend_getCountedPlayer());
	if (m_module->friend_isSightBlocker())
		m_cell->removeSightBlockerCoi();
	m_cell = NULL;
	m_module = NULL;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
Int PartitionCell::s_playerSlots = MAX_PLAYER_COUNT;	// (2026-11-25, the 64 player version) until a map's partition sets it

//-----------------------------------------------------------------------------
PartitionCell::PartitionCell()
{
	//Added By Sadullah Nader
	//Initializations inserted
	m_cellX = m_cellY = 0;
	//
	m_firstCoiInCell = NULL;
	m_coiCount = 0;
	m_playerCoiMask = PLAYERMASK_NONE;
	m_sightBlockerCoiCount = 0;
#ifdef PM_CACHE_TERRAIN_HEIGHT
	m_loTerrainZ = HUGE_DIST;		// huge positive
	m_hiTerrainZ = -HUGE_DIST;	// huge negative
#endif
	// (2026-11-25, the 64 player version) the per-player data comes with attachPlayerData
	m_playerCoiCount = NULL;
	m_shroudLevel = NULL;
	m_airLookers = NULL;
	m_threatValue = NULL;
	m_cashValue = NULL;
}

//-----------------------------------------------------------------------------
void PartitionCell::attachPlayerData( UnsignedShort *coiCounts, ShroudLevel *shroud, Short *airLookers, Int *threat, Int *cash )
{
	m_playerCoiCount = coiCounts;
	m_shroudLevel = shroud;
	m_airLookers = airLookers;
	m_threatValue = threat;
	m_cashValue = cash;
	/*
		You may be asking yourself: why do we model the shroud for all players,
		rather than just the local player? And the answer is: because this allows
		us to checksum these values for net games, to help prevent "shroud cheaters"
		(who use a trainer to disable the shroud on their system).
	*/
	for (int i = 0; i < s_playerSlots; ++i)
	{
		// Default is "passive shroud".  1,0.
		m_shroudLevel[i].m_currentShroud = 1;
		m_shroudLevel[i].m_activeShroudLevel = 0;
		m_airLookers[i] = 0;
		m_playerCoiCount[i] = 0;

		// default cash value is 0
		m_cashValue[i] = 0;

		// default threat value is 0
		m_threatValue[i] = 0;
	}
}

//-----------------------------------------------------------------------------
PartitionCell::~PartitionCell()
{
	DEBUG_ASSERTCRASH(m_firstCoiInCell == NULL && m_coiCount == 0, ("destroying a nonempty PartitionCell"));
	// but don't destroy the Cois; they don't belong to us
}

//-----------------------------------------------------------------------------
void PartitionCell::invalidateShroudedStatusForAllCois(Int playerIndex)
{
	for (CellAndObjectIntersection* coi = m_firstCoiInCell; coi; coi = coi->getNextCoi())
	{
		coi->getModule()->invalidateShroudedStatusForPlayer(playerIndex);
	}
}

//-----------------------------------------------------------------------------
/** Called only from the logic's own look and shroud edges, never from the local player's display
	* refresh, so every machine keeps the same memories on the same frame.  Only a cell leaving sight
	* can take the last of a structure out of view, so that is the one edge that remembers; shroud
	* laid over a cell nobody was looking at never makes a player remember a building they did not
	* see.  Shroud laid over all of it wipes the memory, as it wipes the ghost. */
//-----------------------------------------------------------------------------
void PartitionCell::updateSeenStructures(Int playerIndex, CellShroudStatus oldShroud, CellShroudStatus newShroud)
{
	for (CellAndObjectIntersection* coi = m_firstCoiInCell; coi; coi = coi->getNextCoi())
	{
		PartitionData *module = coi->getModule();
		Object *object = module->getObject();

		// a module holding only a ghost has no object left to remember
		if (object == NULL || !object->isKindOf(KINDOF_STRUCTURE) || object->isKindOf(KINDOF_ALWAYS_VISIBLE))
			continue;

		if (newShroud == CELLSHROUD_CLEAR || module->isFullyShroudedFor(playerIndex))
			object->forgetAsSeenBy(playerIndex);
		else if (oldShroud == CELLSHROUD_CLEAR && !module->isInSightOf(playerIndex))
			object->rememberAsSeenBy(playerIndex);
	}
}

//-----------------------------------------------------------------------------
void PartitionCell::sightChanged( Int playerIndex, CellShroudStatus oldShroud, CellShroudStatus newShroud )
{
	// On an edge trigger, tell all objects to think about their shroudedness
	invalidateShroudedStatusForAllCois( playerIndex );
	updateSeenStructures( playerIndex, oldShroud, newShroud );

	if( playerIndex == TheObserverCamera.getShroudPlayerIndex() )
	{
		// and if this is the local player, do the Client update.
		TheDisplay->setShroudLevel(m_cellX, m_cellY, newShroud);
		TheRadar->setShroudLevel(m_cellX, m_cellY, newShroud);
	}
}

//-----------------------------------------------------------------------------
void PartitionCell::addLooker(Int playerIndex)
{
	CellShroudStatus oldShroud = getShroudStatusForPlayer( playerIndex );
	// The decreasing Algorithm: A 1 will go straight to -1, otherwise it just gets decremented
	m_shroudLevel[playerIndex].m_currentShroud = min( m_shroudLevel[playerIndex].m_currentShroud - 1, -1 );

	CellShroudStatus newShroud = getShroudStatusForPlayer( playerIndex );

//	DEBUG_LOG(( "ADD    %d, %d.  CS = %d, AS = %d for player %d.\n",
//							m_cellX,
//							m_cellY,
//							m_shroudLevel[playerIndex].m_currentShroud,
//							m_shroudLevel[playerIndex].m_activeShroudLevel,
//							playerIndex
//							));

	if( oldShroud != newShroud )
		sightChanged( playerIndex, oldShroud, newShroud );
}

//-----------------------------------------------------------------------------
void PartitionCell::removeLooker(Int playerIndex)
{
	CellShroudStatus oldShroud = getShroudStatusForPlayer( playerIndex );
	// the increasing Algorithm: a -1 goes up to min(1,activeLevel), otherwise it just gets incremented
	if( m_shroudLevel[playerIndex].m_currentShroud == -1 )
		m_shroudLevel[playerIndex].m_currentShroud = min( m_shroudLevel[playerIndex].m_activeShroudLevel, (Short)1 );
	else
	{
		DEBUG_ASSERTCRASH( m_shroudLevel[playerIndex].m_currentShroud < 0, ("Someone is RemoveLooker-ing on a cell that is not looked at.  This will make a permanent shroud blob.") );
		m_shroudLevel[playerIndex].m_currentShroud++;
	}
	CellShroudStatus newShroud = getShroudStatusForPlayer( playerIndex );

//	DEBUG_LOG(( "REMOVE %d, %d.  CS = %d, AS = %d for player %d.\n",
//							m_cellX,
//							m_cellY,
//							m_shroudLevel[playerIndex].m_currentShroud,
//							m_shroudLevel[playerIndex].m_activeShroudLevel,
//							playerIndex
//							));

	if( oldShroud != newShroud )
		sightChanged( playerIndex, oldShroud, newShroud );
}

//-----------------------------------------------------------------------------
void PartitionCell::addShrouder( Int playerIndex )
{
	CellShroudStatus oldShroud = getShroudStatusForPlayer( playerIndex );
	// Increasing active shroud: activeLevel gets incremented, and CS is set to 1 if at zero
	// do the algorithm
	m_shroudLevel[playerIndex].m_activeShroudLevel++;
	if( m_shroudLevel[playerIndex].m_currentShroud == 0 )
	{
		m_shroudLevel[playerIndex].m_currentShroud = 1;
	}
	CellShroudStatus newShroud = getShroudStatusForPlayer( playerIndex );

	if( oldShroud != newShroud )
	{
		// On an edge trigger, tell all objects to think about their shroudedness
		invalidateShroudedStatusForAllCois( playerIndex );
		updateSeenStructures( playerIndex, oldShroud, newShroud );

		// and update the client if we are on the local player
		if( playerIndex == TheObserverCamera.getShroudPlayerIndex() )
		{
			TheDisplay->setShroudLevel(m_cellX, m_cellY, newShroud);
			TheRadar->setShroudLevel(m_cellX, m_cellY, newShroud);
		}
	}
}

//-----------------------------------------------------------------------------
void PartitionCell::removeShrouder( Int playerIndex )
{
	// Decreasing active shroud: just decrement activeLevel.  This will never result in a client change.
	// Either it was passive shroud and is now active, or it was being looked at and still is.
	m_shroudLevel[playerIndex].m_activeShroudLevel--;
	DEBUG_ASSERTCRASH( m_shroudLevel[playerIndex].m_activeShroudLevel >= 0, ("Shroud generation has gone negative.  This can't happen.") );
}

//-----------------------------------------------------------------------------
/** Only an aircraft reads the air count, and only where the ground is not in sight; the objects here
	think again whenever the air over a cell comes into sight or goes out of it. */
void PartitionCell::addAirLooker( Int playerIndex )
{
	if( m_airLookers[playerIndex]++ == 0 )
		invalidateShroudedStatusForAllCois( playerIndex );
}

//-----------------------------------------------------------------------------
void PartitionCell::removeAirLooker( Int playerIndex )
{
	DEBUG_ASSERTCRASH( m_airLookers[playerIndex] > 0, ("removeAirLooker on a cell nobody looks over") );
	if( --m_airLookers[playerIndex] == 0 )
		invalidateShroudedStatusForAllCois( playerIndex );
}

//-----------------------------------------------------------------------------
//Bool PartitionCell::isShroudedForPlayer( Int playerIndex ) const
//{
	// There isn't an absolute answer.  This cell is only shrouded in regards to a person
//	return (m_shroudLevel[playerIndex].m_currentShroud == 1);
//}

//-----------------------------------------------------------------------------
CellShroudStatus PartitionCell::getShroudStatusForPlayer( Int playerIndex ) const
{
	// There are now three answers, but the question still requires "to whom"

	if( m_shroudLevel[playerIndex].m_currentShroud == 1 )
		return CELLSHROUD_SHROUDED;
	else if( m_shroudLevel[playerIndex].m_currentShroud == 0 )
		return CELLSHROUD_FOGGED;// ie Nobody actively looking
	else
		return CELLSHROUD_CLEAR;
}

//-----------------------------------------------------------------------------
UnsignedInt PartitionCell::getThreatValue( Int playerIndex )
{
	if (playerIndex >= 0 && playerIndex < s_playerSlots) {
		return m_threatValue[playerIndex];
	}
	return 0;
}

//-----------------------------------------------------------------------------
void PartitionCell::addThreatValue( Int playerIndex, UnsignedInt threatValue )
{
	if (playerIndex >= 0 && playerIndex < s_playerSlots) {
#if defined(_DEBUG) && defined(DEBUG_CRASHING)	// only the assert reads it
		UnsignedInt oldThreatVal = m_threatValue[playerIndex];
		DEBUG_ASSERTCRASH(oldThreatVal <= oldThreatVal + threatValue, ("adding new threat value overflowed allotted storage."));
#endif
		m_threatValue[playerIndex] += threatValue;
	}
}

//-----------------------------------------------------------------------------
void PartitionCell::removeThreatValue( Int playerIndex, UnsignedInt threatValue )
{
	if (playerIndex >= 0 && playerIndex < s_playerSlots) {
#if defined(_DEBUG) && defined(DEBUG_CRASHING)	// only the assert reads it
		UnsignedInt oldThreatVal = m_threatValue[playerIndex];
		DEBUG_ASSERTCRASH(oldThreatVal >= oldThreatVal - threatValue, ("removing new threat value underflowed allotted storage."));
#endif
		m_threatValue[playerIndex] -= threatValue;
	}
}

//-----------------------------------------------------------------------------
UnsignedInt PartitionCell::getCashValue( Int playerIndex )
{
	if (playerIndex >= 0 && playerIndex < s_playerSlots) {
		return m_cashValue[playerIndex];
	}
	return 0;
}

//-----------------------------------------------------------------------------
void PartitionCell::addCashValue( Int playerIndex, UnsignedInt cashValue )
{
	if (playerIndex >= 0 && playerIndex < s_playerSlots) {
#if defined(_DEBUG) && defined(DEBUG_CRASHING)	// only the assert reads it
		UnsignedInt oldCashVal = m_cashValue[playerIndex];
		DEBUG_ASSERTCRASH(oldCashVal <= oldCashVal + cashValue, ("adding new cash value overflowed allotted storage."));
#endif
		m_cashValue[playerIndex] += cashValue;
	}
}

//-----------------------------------------------------------------------------
void PartitionCell::removeCashValue( Int playerIndex, UnsignedInt cashValue )
{
	if (playerIndex >= 0 && playerIndex < s_playerSlots) {
#if defined(_DEBUG) && defined(DEBUG_CRASHING)	// only the assert reads it
		UnsignedInt oldCashVal = m_cashValue[playerIndex];
		DEBUG_ASSERTCRASH(oldCashVal >= oldCashVal - cashValue, ("removing new cash value underflowed allotted storage."));
#endif
		m_cashValue[playerIndex] -= cashValue;
	}
}

//-----------------------------------------------------------------------------
PlayerMaskType *PartitionCell::s_densePlayers = NULL;		// (G115m)
UnsignedByte *PartitionCell::s_denseAny = NULL;
Int PartitionCell::s_denseWidth = 0;

void PartitionCell::friend_addToCellList(CellAndObjectIntersection *coi)
{
	if (coi)
	{
		coi->friend_addToCellList(&m_firstCoiInCell);
		++m_coiCount;
		if (s_denseAny)		// (G115m)
			s_denseAny[m_cellY * s_denseWidth + m_cellX] = 1;
	}
}

//-----------------------------------------------------------------------------
void PartitionCell::friend_removeFromCellList(CellAndObjectIntersection *coi)
{
	if (coi)
	{
		coi->friend_removeFromCellList(&m_firstCoiInCell);
		--m_coiCount;
		if (s_denseAny)		// (G115m)
			s_denseAny[m_cellY * s_denseWidth + m_cellX] = (m_firstCoiInCell != NULL) ? 1 : 0;
	}
}

//-----------------------------------------------------------------------------
void PartitionCell::addPlayerCoi(Int playerIndex)
{
	if (playerIndex < 0)
		return;
	if (m_playerCoiCount[playerIndex]++ == 0)
	{
		m_playerCoiMask |= ((PlayerMaskType)1) << playerIndex;
		if (s_densePlayers)		// (G115m)
			s_densePlayers[m_cellY * s_denseWidth + m_cellX] = m_playerCoiMask;
	}
}

//-----------------------------------------------------------------------------
void PartitionCell::removePlayerCoi(Int playerIndex)
{
	if (playerIndex < 0)
		return;
	DEBUG_ASSERTCRASH(m_playerCoiCount[playerIndex] > 0, ("player coi count underflow"));
	if (--m_playerCoiCount[playerIndex] == 0)
	{
		m_playerCoiMask &= ~( ((PlayerMaskType)1) << playerIndex );
		if (s_densePlayers)		// (G115m)
			s_densePlayers[m_cellY * s_denseWidth + m_cellX] = m_playerCoiMask;
	}
}

//-----------------------------------------------------------------------------
void PartitionCell::getCellCenterPos(Real& x, Real& y)
{
	ThePartitionManager->getCellCenterPos(m_cellX, m_cellY, x, y);
}

//-----------------------------------------------------------------------------
#ifdef _DEBUG
void PartitionCell::validateCoiList()
{
	CellAndObjectIntersection *nextCoi = 0, *prevCoi = 0;
	for (CellAndObjectIntersection *coi = getFirstCoiInCell(); coi; prevCoi = coi, coi = nextCoi)
	{
		nextCoi = coi->getNextCoi();
		DEBUG_ASSERTCRASH(coi->getPrevCoi() == prevCoi, ("coi link mismatch"));
		DEBUG_ASSERTCRASH(prevCoi == NULL || prevCoi->getNextCoi() == coi, ("coi link mismatch"));
		DEBUG_ASSERTCRASH((coi == getFirstCoiInCell()) == (prevCoi == NULL) , ("coi link mismatch"));
		DEBUG_ASSERTCRASH(nextCoi == NULL || nextCoi->getPrevCoi() == coi, ("coi link mismatch"));
	}
}
#endif

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void PartitionCell::crc( Xfer *xfer )
{

	// (2026-11-25, the 64 player version) the game's player slots, at least EA's 16: a game of up to 16 players checksums the same
	// bytes it always did, so every replay recorded before keeps matching
	xfer->xferUser(m_shroudLevel, sizeof(ShroudLevel) * s_playerSlots);
	xfer->xferUser(&m_cellX, sizeof(m_cellX));
	xfer->xferUser(&m_cellY, sizeof(m_cellY));

}  // end crc

// ------------------------------------------------------------------------------------------------
/** Xfer Method */
// ------------------------------------------------------------------------------------------------
void PartitionCell::xfer( Xfer *xfer )
{

	// version
	// 2: m_airLookers
	// 3: (2026-11-25, the 64 player version) the game's player slots' worth, counted; EA's 16 before it
	XferVersion currentVersion = 3;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );
	UnsignedByte players = LEGACY_PLAYER_COUNT;
	if( version >= 3 )
	{
		players = (UnsignedByte)s_playerSlots;
		xfer->xferUnsignedByte( &players );
	}
	if( players > s_playerSlots )
	{
		DEBUG_CRASH(( "PartitionCell::xfer - %d players' worth is more than this game has\n", players ));
		throw SC_INVALID_DATA;
	}

	// xfer shroud data
	xfer->xferUser( m_shroudLevel, sizeof( ShroudLevel ) * players );

	if( version >= 2 )
		xfer->xferUser( m_airLookers, sizeof( m_airLookers[ 0 ] ) * players );

}  // end xfer

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void PartitionCell::loadPostProcess( void )
{

}  // end loadPostProcess

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
PartitionData::PartitionData()
{
	//DEBUG_LOG(("create pd %08lx\n",this));
	m_next = NULL;
	m_prev = NULL;
	m_nextDirty = NULL;
	m_prevDirty = NULL;
	m_object = NULL;
	m_ghostObject = NULL;
	m_coiArrayCount = 0;
	m_coiArray = NULL;
	m_coiInUseCount = 0;
	m_doneFlag = 0;
	m_gatherMark.store( 0, std::memory_order_relaxed );
	m_countedPlayer = -1;
	m_sightBlocker = FALSE;
	m_noCollide = FALSE;
	m_moverStamp = 0;
	m_moverOrder = 0;
	m_dirtyStatus = NOT_DIRTY;
	m_lastCell = NULL;
	m_fillStamp = 0;
	m_fillPos.zero();
	m_fillAngle = 0.0f;
	for (int i = 0; i < MAX_PLAYER_COUNT; ++i)
	{
		m_everSeenByPlayer[i] = false;
		m_shroudedness[i] = OBJECTSHROUD_INVALID;
		m_shroudednessPrevious[i] = OBJECTSHROUD_INVALID;
	}
}

//-----------------------------------------------------------------------------
PartitionData::~PartitionData()
{
	//DEBUG_LOG(("toss pd for pd %08lx obj %08lx\n",this,m_object));
	removeAllTouchedCells();
	freeCoiArray();
	DEBUG_ASSERTCRASH(ThePartitionManager, ("ThePartitionManager is null"));
	if (ThePartitionManager && ThePartitionManager->isInListDirtyModules(this))
	{
		//DEBUG_LOG(("remove pd %08lx from dirty list (%08lx %08lx)\n",this,m_prevDirty,m_nextDirty));
		ThePartitionManager->removeFromDirtyModules(this);
		//DEBUG_ASSERTCRASH(!ThePartitionManager->isInListDirtyModules(this), ("hmm\n"));
	}
} 

//-----------------------------------------------------------------------------
Int PartitionData::getControllingPlayerIndex() const
{
	const Player* p = getObject()->getControllingPlayer();
	if (p)
	{
		Int playerIndex = p->getPlayerIndex();
		DEBUG_ASSERTCRASH(playerIndex >= 0 && playerIndex < MAX_PLAYER_COUNT, ("bad playerIndex"));
		return playerIndex;
	}

	DEBUG_CRASH(("this should never happen"));
	throw ERROR_BUG;
	return 0;
}

//-----------------------------------------------------------------------------
Bool PartitionData::isInSightOf(Int playerIndex)
{
	CellAndObjectIntersection* coi = m_coiArray;
	for (Int i = m_coiInUseCount; i; --i, ++coi)
	{
		if (coi->getCell()->getShroudStatusForPlayer(playerIndex) == CELLSHROUD_CLEAR)
			return TRUE;
	}
	return FALSE;
}

//-----------------------------------------------------------------------------
Bool PartitionData::isFullyShroudedFor(Int playerIndex)
{
	CellAndObjectIntersection* coi = m_coiArray;
	for (Int i = m_coiInUseCount; i; --i, ++coi)
	{
		if (coi->getCell()->getShroudStatusForPlayer(playerIndex) != CELLSHROUD_SHROUDED)
			return FALSE;
	}
	return TRUE;
}

//-----------------------------------------------------------------------------
// only used to restore state after map border resizing and/or xfer!
void PartitionData::friend_setShroudednessPrevious(Int playerIndex, ObjectShroudStatus status) 
{
	m_shroudednessPrevious[playerIndex] = status;

	// if our status is anything but shrouded, assume we've never been seen by the player.
	m_everSeenByPlayer[playerIndex] = (status == OBJECTSHROUD_SHROUDED) ? false : true;

	// if we're already invalid, mark us as special-invalid.
#ifndef DISABLE_INVALID_PREVENTION
	if (m_shroudedness[playerIndex] == OBJECTSHROUD_INVALID)
		m_shroudedness[playerIndex] = OBJECTSHROUD_INVALID_BUT_PREVIOUS_VALID;
#endif
} 

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
/** (G104) getShroudedStatus below writes only while the partition has not been updated since a reset or the
	* answer for this player is not cached; otherwise it reads (the plan test included). */
Bool PartitionData::isShroudedStatusCached(Int playerIndex) const
{
	return ThePartitionManager != NULL && ThePartitionManager->getUpdatedSinceLastReset()
		&& m_shroudedness[playerIndex] != OBJECTSHROUD_INVALID
		&& m_shroudedness[playerIndex] != OBJECTSHROUD_INVALID_BUT_PREVIOUS_VALID;
}

Bool PartitionData::isInSightOf(Int playerIndex) const
{
	if (!ThePartitionManager->getUpdatedSinceLastReset())
		return FALSE;
	if (m_object && m_object->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION) && Object_isAwaitingBuilder(TRUE, m_object->getConstructionPercent()) &&
			Object_isPlanHiddenFrom(TRUE, m_object->getConstructionPercent(), ThePlayerList->getNthPlayer(playerIndex)->getRelationship(m_object->getTeam())))
		return FALSE;
	const Bool inTheAir = m_object && m_object->isAirborneTarget();
	const CellAndObjectIntersection *coi = m_coiArray;
	for (Int i = m_coiInUseCount; i; --i, ++coi)
	{
		PartitionCell *cell = const_cast<CellAndObjectIntersection *>(coi)->getCell();
		if (inTheAir && cell->isAirSeenByPlayer(playerIndex))
			return TRUE;
		const CellShroudStatus status = cell->getShroudStatusForPlayer(playerIndex);
		if (status != CELLSHROUD_SHROUDED && status != CELLSHROUD_FOGGED)
			return TRUE;
	}
	return FALSE;
}

//-----------------------------------------------------------------------------
ObjectShroudStatus PartitionData::getShroudedStatus(Int playerIndex)
{
	LOGIC_WINDOW_READ( WINDOW_SHROUD );
	// sanity
	DEBUG_ASSERTCRASH( playerIndex >= 0 && playerIndex < MAX_PLAYER_COUNT, 
										 ("PartitionData::getShroudedStatus - Invalid player index '%d'\n", playerIndex) );

	if (!ThePartitionManager->getUpdatedSinceLastReset()) 
	{
		// The shroud should be invalid until update has been called.
		// I'll set myself as invalid so the next time you ask I'll recompute.  (If I just return Invalid, then the old state will persist unfairly over a reset)
		invalidateShroudedStatusForPlayer(playerIndex);
		return (ObjectShroudStatus)m_shroudedness[playerIndex];
	}

	// answered before the cache, so no snapshot is taken and the site is not marked as seen: the
	// building that goes up there later is news to this player like any other. Only a plan nobody
	// has started can be hidden, so the relationship lookup waits until the Object is one. The
	// status bit goes first: Object_isAwaitingBuilder is false without it, and lives in another file.
	if (m_object && m_object->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION) && Object_isAwaitingBuilder(m_object->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION),
																					 m_object->getConstructionPercent()) &&
			Object_isPlanHiddenFrom(m_object->testStatus(OBJECT_STATUS_UNDER_CONSTRUCTION),
															m_object->getConstructionPercent(),
															ThePlayerList->getNthPlayer(playerIndex)->getRelationship(m_object->getTeam())))
		return OBJECTSHROUD_SHROUDED;

#ifndef DISABLE_INVALID_PREVENTION
	if (m_shroudedness[playerIndex] == OBJECTSHROUD_INVALID || m_shroudedness[playerIndex] == OBJECTSHROUD_INVALID_BUT_PREVIOUS_VALID)
	{
		Bool updateShroudednessPrevious = (m_shroudedness[playerIndex] != OBJECTSHROUD_INVALID_BUT_PREVIOUS_VALID);
#else
	if (m_shroudedness[playerIndex] == OBJECTSHROUD_INVALID)
	{
#endif
		Int shroudedCells = 0;
		Int foggedCells = 0;
		// a hill or a roof hides the ground behind it, not the aircraft flying over it: whoever it can
		// see and shoot at sees it back
		const Bool inTheAir = m_object && m_object->isAirborneTarget();
		CellAndObjectIntersection* coi = m_coiArray;
		for (Int i = m_coiInUseCount; i; --i, ++coi)
		{
			if( inTheAir && coi->getCell()->isAirSeenByPlayer(playerIndex) )
				continue;
			const CellShroudStatus cellStatus = coi->getCell()->getShroudStatusForPlayer(playerIndex);
			if( cellStatus == CELLSHROUD_SHROUDED )
				++shroudedCells;
			else if( cellStatus == CELLSHROUD_FOGGED )
				++foggedCells;
		}

		if( m_coiInUseCount == 0 )
		{	m_shroudedness[playerIndex] = OBJECTSHROUD_SHROUDED;				// Stuff off the map have no COIs since they aren't in the PartitionCell range
			m_everSeenByPlayer[playerIndex] = false;	//force object as never seen by the player
		}
		else if( shroudedCells == m_coiInUseCount )
		{	m_shroudedness[playerIndex] = OBJECTSHROUD_SHROUDED;				// every cell I use is shrouded
			m_everSeenByPlayer[playerIndex] = false; //force object as never seen by the player
			if (m_ghostObject && m_shroudednessPrevious[playerIndex] == OBJECTSHROUD_FOGGED)
			{	//we are shrouding an area that used to be fogged so release our memory of what was there.
				m_ghostObject->freeSnapShot(playerIndex);
			}
		}
		else if( shroudedCells + foggedCells == m_coiInUseCount )
		{	
			m_shroudedness[playerIndex] = OBJECTSHROUD_FOGGED;	//object is visible but fogged.
			if (m_object && m_ghostObject)	//object does not exist for modules holding only GhostObjects
			{
				//fogged but may not be visible if faction unit or faction building that has not been seen before
				Player *player=ThePlayerList->getNthPlayer(playerIndex);
				if (player->getRelationship(m_object->getTeam()) == NEUTRAL)
				{	//anything neutral that moves around will not be rendered inside fog.
					if (!m_object->isKindOf(KINDOF_IMMOBILE))
						m_shroudedness[playerIndex] = OBJECTSHROUD_SHROUDED;
				}
				else	//Not neutral
				{	//enemy unit will always be shrouded unless it's a building that's already been seen by the player.  Fogged Mines are also always
					//shroued no matter what.
					if (!(m_object->isKindOf(KINDOF_IMMOBILE) && m_everSeenByPlayer[playerIndex]) || m_object->isKindOf(KINDOF_MINE))
						m_shroudedness[playerIndex] = OBJECTSHROUD_SHROUDED;
				}
				if (m_shroudedness[playerIndex] == OBJECTSHROUD_FOGGED)
				{	//successfully applied fog to object so check if we need to freeze it's state
					if (m_shroudednessPrevious[playerIndex] < OBJECTSHROUD_FOGGED)
					{	//object was not previously fogged but now is fogged.
						//need to record its current state so that it doesn't change
						//while fogged.
						m_ghostObject->snapShot(playerIndex);
					}
				}
			}
		}
		else if( shroudedCells == 0  &&  foggedCells == 0 )
		{	//Record that this object was seen by the player.  This info will be used to show fogged enemy faction buildings.
			m_everSeenByPlayer[playerIndex] = true;
			m_shroudedness[playerIndex] = OBJECTSHROUD_CLEAR;
			if (m_ghostObject && m_shroudednessPrevious[playerIndex] == OBJECTSHROUD_FOGGED)
			{	//object was previously fogged but now is visible so we no longer
				//need a ghost object.
				m_ghostObject->freeSnapShot(playerIndex);
			}
		}	// no cell I use has anything
		else
		{	//Record that this object was seen by the player.  This info will be used to show fogged enemy faction buildings.
			m_everSeenByPlayer[playerIndex] = true;
			m_shroudedness[playerIndex] = OBJECTSHROUD_PARTIAL_CLEAR;		// I am at least partially clear otherwise
			if (m_ghostObject && m_shroudednessPrevious[playerIndex] == OBJECTSHROUD_FOGGED)
			{	//object was previously fogged but now is visible so we no longer
				//need a ghost object.
				m_ghostObject->freeSnapShot(playerIndex);
			}
		}
#ifndef DISABLE_INVALID_PREVENTION
 		if (m_coiInUseCount && updateShroudednessPrevious) 
		{	
#else
 		if (m_coiInUseCount) 
		{	
#endif
			//only remember the previous state of objects actually on the map.
 			m_shroudednessPrevious[playerIndex] = m_shroudedness[playerIndex];
		}
	}

	return (ObjectShroudStatus)m_shroudedness[playerIndex];
}

//-----------------------------------------------------------------------------
void PartitionData::removeAllTouchedCells()
{
	CellAndObjectIntersection *coi = m_coiArray;
	for (Int i = m_coiArrayCount; i > 0; --i, ++coi)
	{
		if (coi->getModule())
		{
			DEBUG_ASSERTCRASH(coi->getModule() == this, ("coi uses wrong module"));
			coi->removeAllCoverage();
			DEBUG_ASSERTCRASH(!coi->getModule(), ("coi should no longer be in use"));
			--m_coiInUseCount;
		}
	}
	DEBUG_ASSERTCRASH(m_coiInUseCount == 0, ("hmm, coi count mismatch"));
}

// -----------------------------------------------------------------------------
void PartitionData::addSubPixToCoverage(PartitionCell *cell)
{
	DEBUG_ASSERTCRASH(m_coiInUseCount < m_coiArrayCount, ("not enough cois allocated for this object"));
	if (cell)
	{			
		// see if we already have a coi for this cell.
		CellAndObjectIntersection *coi = m_coiArray;
		CellAndObjectIntersection *coiToUse = NULL;
		for (Int i = __min(m_coiInUseCount,m_coiArrayCount); i; --i, ++coi)
		{
			if (coi->getCell() == cell)
			{
				coiToUse = coi;
				break;
			}
		}
		DEBUG_ASSERTCRASH(coiToUse != NULL || m_coiInUseCount < m_coiArrayCount, ("not enough cois allocated for this object"));
		if (coiToUse == NULL && m_coiInUseCount < m_coiArrayCount)
		{
			// nope, no coi for this cell, allocate a new one
			coiToUse = &m_coiArray[m_coiInUseCount++];
		}
		if (coiToUse)
		{
			coiToUse->addCoverage(cell, this);
		}
	}
}

// -----------------------------------------------------------------------------
void PartitionData::doRectFill(
	Real centerX,
	Real centerY,
	Real halfsizeX,
	Real halfsizeY,
	Real angle
)
{
	Real c = (Real)Cos(angle);
	Real s = (Real)Sin(angle);

	Real actualCellSize = ThePartitionManager->getCellSize();
	Real stepSize = actualCellSize * 0.5f; // in theory, should be getCellSize() exactly, but needs to be smaller to avoid aliasing problems
	Real ydx = s * stepSize;
	Real ydy = -c * stepSize;
	Real xdx = c * stepSize;
	Real xdy = s * stepSize;

	// GS 12-26-02  Oh my.  The step size has been fudged down to ensure that a cell is not jumped over,
	// but then the original step size was used to determine the number of steps.  This error gets
	// more pronounced on bigger buildings.  ie a 100 X 160 registers cells for a 80 x 100.  If you
	// fudge one, you have to fudge the other.
//	Real stepSizeInvTimes2 = 2.0f * ThePartitionManager->getCellSizeInv();
	Real stepSizeInvTimes2 = 2.0f * (1.0f / stepSize);

	/*
		srj fixes subtle bug: need +1 to get all of misaligned geometries accted for.
	*/
//	Int numStepsX = REAL_TO_INT_CEIL(halfsizeX * stepSizeInvTimes2) + 1;
//	Int numStepsY = REAL_TO_INT_CEIL(halfsizeY * stepSizeInvTimes2) + 1;
	Int numStepsX = REAL_TO_INT_CEIL(halfsizeX * stepSizeInvTimes2);
	Int numStepsY = REAL_TO_INT_CEIL(halfsizeY * stepSizeInvTimes2);
	// GS 12-26-02  Oh my part 2.  Now that we are no longer greatly underestimating our COI imprint,
	// we don't need this fudge.  The fudge is not in the calcMaxCOIForShape, so it just results in 
	// good COIs getting dropped since we didn't allocate enough to handle this fudge.

	Real tl_x = centerX - halfsizeX*c - halfsizeY*s;
	Real tl_y = centerY + halfsizeY*c - halfsizeX*s;

	for (Int iy = 0; iy < numStepsY; ++iy, tl_x += ydx, tl_y += ydy)
	{
		Real x = tl_x;
		Real y = tl_y;
		for (Int ix = 0; ix < numStepsX; ++ix, x += xdx, y += xdy)
		{
			Int cellx, celly;
			ThePartitionManager->worldToCell(x, y, &cellx, &celly);
			PartitionCell *cell = ThePartitionManager->getCellAt(cellx, celly);	// might be null if off the edge
			if (cell)
			{
				addSubPixToCoverage(cell);
			}
		}
	}

}

// -----------------------------------------------------------------------------
void PartitionData::hLineCircle(Int x1, Int x2, Int y)
{
	for (Int x = x1; x <= x2; ++x)
	{
		PartitionCell* cell = ThePartitionManager->getCellAt(x, y);
		if (cell)
		{
      addSubPixToCoverage(cell);
		}
	}
}

// -----------------------------------------------------------------------------
void PartitionData::doCircleFill(
	Real centerX,
	Real centerY,
	Real radius
)
{
	DEBUG_ASSERTCRASH(m_coiInUseCount == 0, ("expected no coi in use here"));

	Int cellCenterX, cellCenterY;
	ThePartitionManager->worldToCell(centerX, centerY, &cellCenterX, &cellCenterY);

	Int cellRadius = ThePartitionManager->worldToCellDist(radius);
	if (cellRadius < 1) 
		cellRadius = 1;

	Int y = cellRadius - 1;
	Int dec = 3 - 2*cellRadius;
	for (Int x = 0; x < cellRadius; x++)
	{
		hLineCircle(cellCenterX - x, cellCenterX + x, cellCenterY + y);
		hLineCircle(cellCenterX - x, cellCenterX + x, cellCenterY - y);
		hLineCircle(cellCenterX - y, cellCenterX + y, cellCenterY + x);
		hLineCircle(cellCenterX - y, cellCenterX + y, cellCenterY - x);

		if (dec >= 0)
		{
			dec += (1 - y) << 2;
			--y;
		}
		dec += (x << 2) + 6;
	}
}

// -----------------------------------------------------------------------------
// The scanline circle above is a midpoint-circle outline with its spans filled in, in whole cells:
// it claims cells the object does not reach and misses cells it does, most visibly for radii of
// about 20 to 40 (one to two cells).  This one keeps a cell if the circle overlaps the cell's
// square at all.
void PartitionData::doCircleFillPrecise(Real centerX, Real centerY, Real radius)
{
	DEBUG_ASSERTCRASH(m_coiInUseCount == 0, ("expected no coi in use here"));

	Int minCellX, minCellY, maxCellX, maxCellY;
	ThePartitionManager->worldToCell(centerX - radius, centerY - radius, &minCellX, &minCellY);
	ThePartitionManager->worldToCell(centerX + radius, centerY + radius, &maxCellX, &maxCellY);

	const Real halfCell = ThePartitionManager->getCellSize() * 0.5f;

	for (Int x = minCellX; x <= maxCellX; ++x)
	{
		for (Int y = minCellY; y <= maxCellY; ++y)
		{
			PartitionCell *cell = ThePartitionManager->getCellAt(x, y);
			if (cell == NULL)
				continue;

			Real cellCenterX, cellCenterY;
			ThePartitionManager->getCellCenterPos(x, y, cellCenterX, cellCenterY);

			// distance from the circle's center to the closest point of the cell's square
			Real dx = (Real)fabs(centerX - cellCenterX) - halfCell;
			Real dy = (Real)fabs(centerY - cellCenterY) - halfCell;
			if (dx < 0.0f)
				dx = 0.0f;
			if (dy < 0.0f)
				dy = 0.0f;

			if (sqr(dx) + sqr(dy) < sqr(radius))
				addSubPixToCoverage(cell);
		}
	}
}

// -----------------------------------------------------------------------------
void PartitionData::doSmallFill(
	Real centerX,
	Real centerY,
	Real radius
)
{
	DEBUG_ASSERTCRASH(m_coiInUseCount == 0, ("expected no coi in use here"));

	Real halfCellSize = ThePartitionManager->getCellSize() * 0.5f;
	if (radius > halfCellSize)
	{
		DEBUG_CRASH(("object is too large to use a 'small' geometry, truncating size to cellsize\n"));
		radius = halfCellSize;
	}

	Int cx1, cy1, cx2, cy2;
	ThePartitionManager->worldToCell(centerX - radius, centerY - radius, &cx1, &cy1);
	ThePartitionManager->worldToCell(centerX + radius, centerY + radius, &cx2, &cy2);

	DEBUG_ASSERTCRASH(absInt(cx2-cx1)<=1,("bad cx"));
	DEBUG_ASSERTCRASH(absInt(cy2-cy1)<=1,("bad cy"));

	for (Int x = cx1; x <= cx2; x++)
	{
		for (Int y = cy1; y <= cy2; y++)
		{
			PartitionCell *cell = ThePartitionManager->getCellAt(x, y);
			if (cell)
			{
				m_coiArray[m_coiInUseCount++].addCoverage(cell, this);
			}
		}
	}

	#ifdef INTENSE_DEBUG
	for (int i = 0; i < m_coiInUseCount; i++)
	{
		for (int j = 0; j < i; j++)
		{
			DEBUG_ASSERTCRASH(m_coiArray[i].getCell() != m_coiArray[j].getCell(), ("dup cells"));
		}
	}
	#endif
}

//-----------------------------------------------------------------------------
void PartitionData::addPossibleCollisions(PartitionContactList *ctList)
{
// actually, we do occasionally want to detect collisions of dead AIs.
// e.g., dead technicals flying thru the air should check for collisions with
// immobile structures, because otherwise they pass thru them, which looks dopey.
// if preventing dead-ai-collisions is necessary to fix something else, please
// ensure that the above case is cool before signing off. (srj)
#ifdef NOPE_READ_THE_COMMENT
	// dead objects never collide with things...
 	AIUpdateInterface *ai = getObject()->getAIUpdateInterface();
 	if (ai && ai->isAiInDeadState())
	{
		return;
	}
#endif

	//DEBUG_LOG(("adding possible collision for %s\n",getObject()->getTemplate()->getName().str()));

	// collidesWith turns down any pair with a NO_COLLIDE side before it looks at anything else, so
	// such a pair is never listed: the rest keep their found order and their first orientation.
	if (m_noCollide)
		return;

	CellAndObjectIntersection *myCoi = m_coiArray;
	for (Int i = m_coiInUseCount; i > 0; --i, ++myCoi)
	{
		PartitionCell *cell = myCoi->getCell();
		if (cell->getCoiCount() < 2)
			continue;

		for (CellAndObjectIntersection *coi = cell->getFirstCoiInCell(); coi; coi = coi->getNextCoi())
		{
			PartitionData *that = coi->getModule();
			if (this != that && !that->m_noCollide)
			{
				ctList->addToContactList(this, that);
			}
		}
	}
}

//-----------------------------------------------------------------------------
Bool PartitionData::collidesWith(const PartitionData *that, CollideLocAndNormal *cinfo) const
{
	const Object *thisObj = this->getObject();
	const Object *thatObj = that->getObject();

	// the kind, read once in attachToObject, since the template never changes
	if( this->m_noCollide  ||  that->m_noCollide )
		return FALSE; // A collision extent of zero size is still a point and can collide, but we don't always want to.

	// invariant for all geometries: first do z collision check.  Most pairs a crowd makes end here,
	// so the two CollideInfo copies wait until they are needed.
	const GeometryInfo& thisGeomInfo = thisObj->getGeometryInfo();
	const GeometryInfo& thatGeomInfo = thatObj->getGeometryInfo();
	Real thisZ = thisObj->getPosition()->z;
	Real thatZ = thatObj->getPosition()->z;
	Real thisTop = thisZ + thisGeomInfo.getMaxHeightAbovePosition();
	Real thisBot = thisZ - thisGeomInfo.getMaxHeightBelowPosition();
	Real thatTop = thatZ + thatGeomInfo.getMaxHeightAbovePosition();
	Real thatBot = thatZ - thatGeomInfo.getMaxHeightBelowPosition();
	if (thisTop >= thatBot && thisBot <= thatTop)
	{
		CollideInfo thisInfo(thisObj->getPosition(), thisGeomInfo, thisObj->getOrientation());
		CollideInfo thatInfo(thatObj->getPosition(), thatGeomInfo, thatObj->getOrientation());

		GeometryType thisGeom = thisGeomInfo.getGeomType();
		GeometryType thatGeom = thatGeomInfo.getGeomType();

		//
		// NOTE: This assumes geometry enumerations that start at GEOMETRY_FIRST AND depends on the
		// order in which they appear in the enum list
		//
		CollideTestProc collideProc = theCollideTestProcs[ (thisGeom - GEOMETRY_FIRST) * GEOMETRY_NUM_TYPES + (thatGeom - GEOMETRY_FIRST) ];
		return (*collideProc)(&thisInfo, &thatInfo, cinfo);
	}
	else
	{
		// no z-intersection -> no collision.
		return false;
	}
}

//-----------------------------------------------------------------------------
/* See if thisObj collides with geom at pos & angle. */
Bool PartitionManager::geomCollidesWithGeom(const Coord3D* pos1, 
		const GeometryInfo& geom1,
		Real angle1,
		const Coord3D* pos2, 
		const GeometryInfo& geom2,
		Real angle2) const
{
	CollideInfo thisInfo(pos1, geom1, angle1);
	CollideInfo thatInfo(pos2, geom2, angle2);

	// invariant for all geometries: first do z collision check.
	if (thisInfo.position.z + thisInfo.geom.getMaxHeightAbovePosition() >= thatInfo.position.z && 
			thisInfo.position.z <= thatInfo.position.z + thatInfo.geom.getMaxHeightAbovePosition())
	{
		GeometryType thisGeom = geom1.getGeomType();
		GeometryType thatGeom = geom2.getGeomType();

		//
		// NOTE: This assumes geometry enumerations that start at GEOMETRY_FIRST AND depends on the
		// order in which they appear in the enum list
		//
		CollideTestProc collideProc = theCollideTestProcs[ (thisGeom - GEOMETRY_FIRST) * GEOMETRY_NUM_TYPES + (thatGeom - GEOMETRY_FIRST) ];
		CollideLocAndNormal cloc;
		return (*collideProc)(&thisInfo, &thatInfo, &cloc);
	}
	else
	{
		// no z-intersection -> no collision.
		return false;
	}
}

//-----------------------------------------------------------------------------
/** (G130) The fills below, cell by cell in their order, against the cells this module is filed in.  They look at no cell:
	* a place in the grid is worked out, not read. */
Bool PartitionData::fillWouldBeTheSame( GeometryType geom, Bool isSmall, const Coord3D &pos, Real angle, Real majorRadius, Real minorRadius ) const
{
	enum { KEPT_CELLS_MOST = 16 };		// a building or a big ship is filed anew: it hardly moves
	const Int inUse = m_coiInUseCount;
	if( inUse <= 0 || inUse > KEPT_CELLS_MOST )
		return FALSE;
	PartitionManager *pm = ThePartitionManager;
	Int at = 0;		// so many of its cells have come up, each in its turn

	if( isSmall || geom == GEOMETRY_SPHERE || geom == GEOMETRY_CYLINDER )
	{
		// doSmallFill and doCircleFillPrecise: a square of cells, for a circle those it overlaps
		const Real halfCell = pm->getCellSize() * 0.5f;
		Real radius = majorRadius;
		if( isSmall && radius > halfCell )
			radius = halfCell;
		Int x1, y1, x2, y2;
		pm->worldToCell( pos.x - radius, pos.y - radius, &x1, &y1 );
		pm->worldToCell( pos.x + radius, pos.y + radius, &x2, &y2 );
		for( Int x = x1; x <= x2; ++x )
		{
			for( Int y = y1; y <= y2; ++y )
			{
				const PartitionCell *cell = pm->getCellAt( x, y );
				if( cell == NULL )
					continue;
				if( !isSmall )
				{
					Real cellCenterX, cellCenterY;
					pm->getCellCenterPos( x, y, cellCenterX, cellCenterY );
					Real dx = (Real)fabs( pos.x - cellCenterX ) - halfCell;
					Real dy = (Real)fabs( pos.y - cellCenterY ) - halfCell;
					if( dx < 0.0f )
						dx = 0.0f;
					if( dy < 0.0f )
						dy = 0.0f;
					if( !( sqr( dx ) + sqr( dy ) < sqr( radius ) ) )
						continue;
				}
				if( at >= inUse || m_coiArray[ at ].getCell() != cell )
					return FALSE;
				++at;
			}
		}
		return at == inUse;
	}

	if( geom == GEOMETRY_BOX )
	{
		// doRectFill: steps over the box, a cell once however many of them it takes
		const Real c = (Real)Cos( angle );
		const Real s = (Real)Sin( angle );
		const Real stepSize = pm->getCellSize() * 0.5f;
		const Real ydx = s * stepSize;
		const Real ydy = -c * stepSize;
		const Real xdx = c * stepSize;
		const Real xdy = s * stepSize;
		const Real stepSizeInvTimes2 = 2.0f * ( 1.0f / stepSize );
		const Int numStepsX = REAL_TO_INT_CEIL( majorRadius * stepSizeInvTimes2 );
		const Int numStepsY = REAL_TO_INT_CEIL( minorRadius * stepSizeInvTimes2 );
		Real tl_x = pos.x - majorRadius * c - minorRadius * s;
		Real tl_y = pos.y + minorRadius * c - majorRadius * s;
		for( Int iy = 0; iy < numStepsY; ++iy, tl_x += ydx, tl_y += ydy )
		{
			Real x = tl_x;
			Real y = tl_y;
			for( Int ix = 0; ix < numStepsX; ++ix, x += xdx, y += xdy )
			{
				Int cellX, cellY;
				pm->worldToCell( x, y, &cellX, &cellY );
				const PartitionCell *cell = pm->getCellAt( cellX, cellY );
				if( cell == NULL )
					continue;
				Bool met = FALSE;
				for( Int k = at - 1; k >= 0 && !met; --k )
					met = m_coiArray[ k ].getCell() == cell;
				if( met )
					continue;
				if( at >= inUse || m_coiArray[ at ].getCell() != cell )
					return FALSE;
				++at;
			}
		}
		return at == inUse;
	}
	return FALSE;
}

//-----------------------------------------------------------------------------
/** (G138, exact) updateCellsTouched for an object that is still in the cells it is filed in, on one of the logic's helpers
	* before the partition's walk over what moved: nearly all that move on a tick are.  TRUE when that was all there was to do.
	* It writes this module alone; whatever else a new place can change - other cells, another cell to look from, another
	* player, a wider object than any before - leaves the object to the walk, untouched. */
Bool PartitionData::stayInCells( void )
{
	const Object *obj = m_object;
	if( obj == NULL || m_fillStamp == 0 || m_dirtyStatus != NEED_CELL_UPDATE_AND_COLLISION_CHECK )
		return FALSE;
	const GeometryInfo &shape = obj->getGeometryInfo();
	const Coord3D pos = *obj->getPosition();
	const Real angle = obj->getOrientation();
	if( !fillWouldBeTheSame( shape.getGeomType(), shape.getIsSmall(), pos, angle, shape.getMajorRadius(), shape.getMinorRadius() ) )
		return FALSE;
	Int cellX, cellY;
	ThePartitionManager->worldToCell( pos.x, pos.y, &cellX, &cellY );
	if( ThePartitionManager->getCellAt( cellX, cellY ) != m_lastCell )
		return FALSE;
	const Player *player = obj->getControllingPlayer();
	const Int playerIndex = player ? player->getPlayerIndex() : -1;
	if( playerIndex != m_countedPlayer || ThePartitionManager->isWidestOfPlayer( shape.getBoundingCircleRadius(), playerIndex ) )
		return FALSE;
	m_fillPos = pos;
	m_fillAngle = angle;
	return TRUE;
}

#ifdef DEBUG_LOGGING
/// logging only: how many of the fills changed nothing, and how many of those the helpers found (G138)
static void noteCellFills( UnsignedInt fills, UnsignedInt kept, UnsignedInt onHelpers )
{
	static UnsignedInt s_lastLine = 0, s_fills = 0, s_kept = 0, s_onHelpers = 0;
	s_fills += fills;
	s_kept += kept;
	s_onHelpers += onHelpers;
	const UnsignedInt now = TheGameLogic->getFrame();
	if( now < s_lastLine )
		s_lastLine = 0;
	if( now >= s_lastLine + 900 )
	{
		DEBUG_LOG(( "CELLS KEPT frame %u: %u objects moved in the grid since the last line, %u of them still in the same cells, %u found so by the helpers\n",
			now, s_fills, s_kept, s_onHelpers ));
		s_lastLine = now;
		s_fills = s_kept = s_onHelpers = 0;
	}
}
#endif

//-----------------------------------------------------------------------------
void PartitionData::updateCellsTouched( const Coord3D *fillPos, Real fillAngle, UnsignedInt fillStamp )
{
	GeometryType geom;
	Bool isSmall;
	Coord3D pos;
	Real angle,majorRadius,minorRadius;
	Bool kept = FALSE;		// (G130)

	if (ThePartitionMoveLogOn && getObject())
		Partition_noteMoved(getObject(), NULL);		// (G134) filed anew outside the update, which turns the notes off

	Object *obj = getObject();
	DEBUG_ASSERTCRASH(obj != NULL || m_ghostObject != NULL, ("must be attached to an Object here 1"));

	if (obj)
	{	
		//we have no object using this PartitionData but we still have a GhostObject so copy its data.
		geom = obj->getGeometryInfo().getGeomType();
		isSmall = obj->getGeometryInfo().getIsSmall();
		pos = *(obj->getPosition());
		angle = obj->getOrientation();
		majorRadius = obj->getGeometryInfo().getMajorRadius();
		minorRadius = obj->getGeometryInfo().getMinorRadius();
		// 2026-11-21: a load makes the fill the save had - the geometry cannot have changed
		// without a new module, so only the place and the facing can differ from the object's own
		if (fillPos)
		{
			pos = *fillPos;
			angle = fillAngle;
		}
		// (G130) the same cells as it is filed in: it stays where it lies in them, filed when it was filed
		kept = fillPos == NULL && m_fillStamp != 0 && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G130 &&
			fillWouldBeTheSame( geom, isSmall, pos, angle, majorRadius, minorRadius );
		m_fillPos = pos;
		m_fillAngle = angle;
		if( !kept )
			m_fillStamp = fillStamp ? fillStamp : ThePartitionManager->friend_nextFillStamp();
#ifdef DEBUG_LOGGING
		noteCellFills( 1, kept ? 1 : 0, 0 );
#endif
		// (G93) how wide, and (a load's fill) how far from where the object stands now
		const Coord3D *stands = obj->getPosition();
		const Real fillDx = stands->x - pos.x;
		const Real fillDy = stands->y - pos.y;
		const Player *filledFor = obj->getControllingPlayer();
		ThePartitionManager->noteFill( obj->getGeometryInfo().getBoundingCircleRadius(),
			( fillDx == 0.0f && fillDy == 0.0f ) ? 0.0f : sqrtf( fillDx * fillDx + fillDy * fillDy ),
			filledFor ? filledFor->getPlayerIndex() : -1 );
	}
	else if (m_ghostObject)
	{
		geom = m_ghostObject->getGeometryType();
		isSmall = m_ghostObject->getGeometrySmall();
		pos = *m_ghostObject->getParentPosition();
		angle = m_ghostObject->getParentAngle();
		majorRadius = m_ghostObject->getGeometryMajorRadius();
		minorRadius = m_ghostObject->getGeometryMinorRadius();
	}

	if (!kept)
		removeAllTouchedCells();
	refreshCountedPlayer();
	if (kept)
	{
		// (G130) the cells are the same
	}
	else if (isSmall)
	{
		doSmallFill(pos.x, pos.y, majorRadius);
	}
	else
	{
		switch(geom)
		{
			case GEOMETRY_SPHERE:
			case GEOMETRY_CYLINDER:
			{
				doCircleFillPrecise(pos.x, pos.y, majorRadius);
				break;
			}

			case GEOMETRY_BOX:
			{
				doRectFill(pos.x, pos.y, majorRadius, minorRadius, angle);
				break;
			}
		};
	}

	Int currentCellIndexX, currentCellIndexY;
	ThePartitionManager->worldToCell( pos.x, pos.y, &currentCellIndexX, &currentCellIndexY );
	const PartitionCell *currentCell = ThePartitionManager->getCellAt( currentCellIndexX, currentCellIndexY );
	if(obj && currentCell != m_lastCell )
	{
		// To not expose PartitionCells, he will think in terms of points.  He will
		// unlook at a point and look at the new point.  We do the rounding and the
		// changing into PartitionCells
		if( !ThePartitionManager->isKeepingCellsFromSave() )
			obj->onPartitionCellChange();
		m_lastCell = currentCell;
	}

	// if we have moved, our shroudedness status might be different for all players,
	// so it must all be invalidated.
	// (G130) it goes by the cells: in the same ones it is what it was, and a change of theirs says so itself
	if (!kept)
		invalidateShroudedStatusForAllPlayers();

#ifdef INTENSE_DEBUG
	for (Int i = 0; i < m_coiInUseCount; i++)
	{
		for (Int j = 0; j < i; j++)
		{
			if (m_coiArray[i].getCell() == m_coiArray[j].getCell())
			{
				DEBUG_CRASH(("dup cells in COI array, this is bad"));
			}
		}
	}
#endif

}

//-----------------------------------------------------------------------------
/** Each cell counts the COIs of every player's Objects so a search for one side's units can pass
	over cells holding none of them. The count follows this module's m_countedPlayer, never the
	Object directly, so taking a COI out always undoes what putting it in did; a capture, a defection
	or a team handed to another player moves the counts here before anything can search. */
void PartitionData::refreshCountedPlayer()
{
	const Player *player = m_object ? m_object->getControllingPlayer() : NULL;
	const Int newPlayer = player ? player->getPlayerIndex() : -1;
	if (newPlayer == m_countedPlayer)
		return;
	if (ThePartitionMoveLogOn && m_object)
		Partition_noteMoved(m_object, NULL);		// (G134) its cells count for another player

	CellAndObjectIntersection *coi = m_coiArray;
	for (Int i = m_coiArrayCount; i > 0; --i, ++coi)
	{
		if (coi->getModule())
		{
			coi->getCell()->removePlayerCoi(m_countedPlayer);
			coi->getCell()->addPlayerCoi(newPlayer);
		}
	}
	m_countedPlayer = newPlayer;
	if (m_object)		// (G93) a capture's object counts as the new player's in a search for its objects
		ThePartitionManager->noteRadiusOfPlayer( m_object->getGeometryInfo().getBoundingCircleRadius(), newPlayer );
}

//-----------------------------------------------------------------------------
void PartitionData::invalidateShroudedStatusForPlayer(Int playerIndex)
{ 
#ifndef DISABLE_INVALID_PREVENTION
	if (m_shroudedness[playerIndex] != OBJECTSHROUD_INVALID && m_shroudedness[playerIndex] != OBJECTSHROUD_INVALID_BUT_PREVIOUS_VALID)
#endif
		m_shroudedness[playerIndex] = OBJECTSHROUD_INVALID;
}

//-----------------------------------------------------------------------------
void PartitionData::invalidateShroudedStatusForAllPlayers() 
{ 
	// (the 64 player version) the game's player slots; the rest are never asked about
	for (Int i = 0; i < PartitionCell::s_playerSlots; i++) 
	{
		invalidateShroudedStatusForPlayer(i);
	}
}

#if defined(_DEBUG) || defined(_INTERNAL)
static AsciiString theObjName;
#endif

//-----------------------------------------------------------------------------
Int PartitionData::calcMaxCoiForShape(GeometryType geom, Real majorRadius, Real minorRadius, Bool isSmall)
{
	Int result;


  // THis is commented out, since some cases od big extets labeled small seem to be escaping.
  //M Lorenzen 8/26/03
//	if (isSmall)
//	{
//		#if defined(_DEBUG) || defined(_INTERNAL)
//		Int chk = calcMaxCoiForShape(geom, majorRadius, minorRadius, false);
//		DEBUG_ASSERTCRASH(chk <= 4, ("Small objects should be <= 4 cells, but I calced %s as %d\n",theObjName.str(),chk));
//		#endif
//		result = 4;
//	}
//	else
	{
		switch(geom)
		{
			case GEOMETRY_SPHERE:
			case GEOMETRY_CYLINDER:
			{
				// note that majorRadius is a radius, not a diameter.
				// this actually allocates a few too many, but that's ok.
				Int cells = ThePartitionManager->worldToCellDist(majorRadius*2) + 1;
				result = cells * cells;
			}
			case GEOMETRY_BOX:
			{
				Real diagonal = (Real)(sqrtf(majorRadius*majorRadius + minorRadius*minorRadius));
				Int cells = ThePartitionManager->worldToCellDist(diagonal*2) + 1;
				result = cells * cells;
			}
		};
	}
	if (result < 4)
		result = 4;
	return result;
}

//-----------------------------------------------------------------------------
Int PartitionData::calcMaxCoiForObject()
{
	Object *obj = getObject();
	DEBUG_ASSERTCRASH(obj != NULL, ("must be attached to an Object here 2"));
	
	GeometryType geom = obj->getGeometryInfo().getGeomType();
	Real majorRadius = obj->getGeometryInfo().getMajorRadius();
	Real minorRadius = obj->getGeometryInfo().getMinorRadius();
	Bool isSmall = obj->getGeometryInfo().getIsSmall();
#if defined(_DEBUG) || defined(_INTERNAL)
theObjName = obj->getTemplate()->getName();
#endif
	return calcMaxCoiForShape(geom, majorRadius, minorRadius, isSmall);
}

//-----------------------------------------------------------------------------
void PartitionData::makeDirty(Bool needToUpdateCells)
{
	//DEBUG_LOG(("makeDirty for pd %08lx obj %08lx\n",this,m_object));
	if (!ThePartitionManager->isInListDirtyModules(this))
	{
		if (needToUpdateCells)
			m_dirtyStatus = NEED_CELL_UPDATE_AND_COLLISION_CHECK;
		else if (m_dirtyStatus == NOT_DIRTY)
			m_dirtyStatus = NEED_COLLISION_CHECK;
		ThePartitionManager->prependToDirtyModules(this);
	}
	else if (needToUpdateCells)
	{
		// If I am in the list already, I may be in there for a half update, so if my
		// needs have increased I'll upgrade what I want.
		m_dirtyStatus = NEED_CELL_UPDATE_AND_COLLISION_CHECK;
	}
}

//-----------------------------------------------------------------------------
void PartitionData::friend_restoreDirty( Int status )
{
	if (ThePartitionManager->isInListDirtyModules(this))
		return;
	m_dirtyStatus = ( status == (Int)NEED_CELL_UPDATE_AND_COLLISION_CHECK ) ? NEED_CELL_UPDATE_AND_COLLISION_CHECK : NEED_COLLISION_CHECK;
	ThePartitionManager->prependToDirtyModules(this);
}

//-----------------------------------------------------------------------------
void PartitionData::allocCoiArray()
{
	DEBUG_ASSERTCRASH(m_coiArrayCount == 0 && m_coiArray == NULL, ("hmm, coi should probably be null here"));
	DEBUG_ASSERTCRASH(m_coiInUseCount == 0, ("hmm, coi count mismatch"));
	m_coiArrayCount = calcMaxCoiForObject();
	m_coiArray = MSGNEW("PartitionManager_COI") CellAndObjectIntersection[m_coiArrayCount];	// may throw!
	m_coiInUseCount = 0;
	makeDirty(true);
}

//-----------------------------------------------------------------------------
void PartitionData::freeCoiArray()
{
	delete [] m_coiArray;	// yes, it's OK to call this on null...
	m_coiArray = NULL;
	m_coiArrayCount = 0;
	m_coiInUseCount = 0;
	makeDirty(true);
}

//-----------------------------------------------------------------------------
void PartitionData::attachToObject(Object* object)
{

	// remember who contains us
	m_object = object;

	// what sightBlockingHeight looks for; an Object's template, and so its kinds, never changes
	m_sightBlocker = object->isKindOf(KINDOF_STRUCTURE) || object->isKindOf(KINDOF_SHRUBBERY);
	m_noCollide = object->isKindOf(KINDOF_NO_COLLIDE);

	// we only snapshot things that are immobile and have something to draw.  Don't need ghostobjects for others.
	if (object->isKindOf(KINDOF_IMMOBILE))
	{	const ThingTemplate *tmplate=object->getTemplate();
		const ModuleInfo &drawMod=tmplate->getDrawModuleInfo();
		//Objects with default draw modules usually don't need ghostobjects so skip them to save memory.
		Bool makeGhostObject=TRUE;
		for (Int i=0; i<drawMod.getCount(); i++)
		{
			if (strcmp(drawMod.getNthName(i).str(),"W3DDefaultDraw") == 0)
			{	makeGhostObject=FALSE;
				break;
			}
		}
		if (makeGhostObject)
			m_ghostObject = TheGhostObjectManager->addGhostObject(object, this);
	}

	//DEBUG_LOG(("attach pd for pd %08lx obj %08lx\n",this,m_object));

	// (re)calc maxCoi and (re)alloc cois
	DEBUG_ASSERTCRASH(m_coiArrayCount == 0 && m_coiArray == NULL, ("hmm, coi should probably be null here"));
	DEBUG_ASSERTCRASH(m_coiInUseCount == 0, ("hmm, coi count mismatch"));
	freeCoiArray();
	allocCoiArray();	// may throw!

	if (object)
		object->friend_setPartitionData(this);
	makeDirty(true);
}

//-----------------------------------------------------------------------------
void PartitionData::detachFromObject()
{
	// this is a little hokey... if we are in the midst of processing the contact
	// list, we have to ensure that any potential collisions get removed from that
	// list, since we are about to go bye-bye. ugly, but effective. (srj)
	//
	// note 2: we used to do this in our dtor, but it's too late then, since we require
	// our Object to still be present in order to figure out what to remove.
	// so do it here, since detaching it should nuke it from the obj list anyway. (srj)
	if (TheContactList)
		TheContactList->removeSpecificPartitionData(this);

	if (ThePartitionMoveLogOn && m_object)
		Partition_noteMoved(m_object, NULL);		// (G134) gone from its cells
	if (m_object)
		m_object->friend_setPartitionData(NULL);
	removeAllTouchedCells();
	freeCoiArray();

	//DEBUG_LOG(("detach pd for pd %08lx obj %08lx\n",this,m_object));

	// no longer attached to object
	m_object = NULL;
	TheGhostObjectManager->removeGhostObject(m_ghostObject);
	m_ghostObject = NULL;
}

//-----------------------------------------------------------------------------
void PartitionData::attachToGhostObject(GhostObject* object)
{

	// remember who contains us
	m_object = NULL;	//it's only attached to a ghost object, no parent object.
	m_ghostObject = object;

	// (re)calc maxCoi and (re)alloc cois
	DEBUG_ASSERTCRASH(m_coiArrayCount == 0 && m_coiArray == NULL, ("hmm, coi should probably be null here"));
	DEBUG_ASSERTCRASH(m_coiInUseCount == 0, ("hmm, coi count mismatch"));
	freeCoiArray();

	m_coiArrayCount = calcMaxCoiForShape(object->getGeometryType(), object->getGeometryMajorRadius(), object->getGeometryMinorRadius(),object->getGeometrySmall());
	m_coiArray = MSGNEW("PartitionManager_COI") CellAndObjectIntersection[m_coiArrayCount];	// may throw!
	m_coiInUseCount = 0;
	makeDirty(true);

	if (m_ghostObject)
		m_ghostObject->updateParentObject(NULL,this);
}

//-----------------------------------------------------------------------------
void PartitionData::detachFromGhostObject(void)
{
	// this is a little hokey... if we are in the midst of processing the contact
	// list, we have to ensure that any potential collisions get removed from that
	// list, since we are about to go bye-bye. ugly, but effective. (srj)
	//
	// note 2: we used to do this in our dtor, but it's too late then, since we require
	// our Object to still be present in order to figure out what to remove.
	// so do it here, since detaching it should nuke it from the obj list anyway. (srj)
	if (TheContactList)
		TheContactList->removeSpecificPartitionData(this);

	removeAllTouchedCells();
	freeCoiArray();

	//DEBUG_LOG(("detach pd for pd %08lx obj %08lx\n",this,m_object));

	// no longer attached to object
	m_object = NULL;
	m_ghostObject = NULL;
}

//-----------------------------------------------------------------------------
/** [a,b] hashes to the same value as [b,a].  It hashes the addresses, which differ from machine to
	machine, and that is safe here: the hash only says where in the table a pair is looked for, and
	the order the pairs are handled in is the order they were found (PartitionContactList).  Hashing
	the ObjectIDs instead read every candidate's Object, a cache miss per candidate. */
inline UnsignedInt hashPartitionPair(const PartitionData *a, const PartitionData *b)
{
	unsigned long long lo = (unsigned long long)(uintptr_t)(a < b ? a : b);
	unsigned long long hi = (unsigned long long)(uintptr_t)(a < b ? b : a);
	unsigned long long key = ((lo * 0x9E3779B97F4A7C15ull) ^ hi) * 0xBF58476D1CE4E5B9ull;
	return (UnsignedInt)(key >> 32);
}


//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
void PartitionContactList::addToContactList( PartitionData *obj, PartitionData *other )
{
	if (obj == other || obj == NULL || other == NULL)
		return;
	
	if (obj->getObject() == NULL || other->getObject() == NULL)
		return;

	UnsignedInt hashValue = hashPartitionPair(obj, other);
	UnsignedInt mask = (UnsignedInt)m_slots.size() - 1;

	// make sure given hit has not already been recorded
	for (UnsignedInt i = hashValue & mask; ; i = (i + 1) & mask)
	{
		Slot& slot = m_slots[i];
		if (slot.m_generation != m_generation)
		{
			// new hit
			slot.m_contact = (Int)m_contacts.size();
			slot.m_generation = m_generation;
			Contact ncd = { obj, other, hashValue };
			m_contacts.push_back(ncd);
			if (m_contacts.size() * 2 > m_slots.size())
				growSlots();
			return;
		}

		const Contact& cd = m_contacts[slot.m_contact];
		if ((cd.m_obj == obj && cd.m_other == other) ||
				(cd.m_obj == other && cd.m_other == obj))
		{
			// already noted
			return;
		}
	}
}

//-----------------------------------------------------------------------------
void PartitionContactList::growSlots()
{
	// every slot goes back to empty (generation 0, which m_generation never is) and each pair is
	// put down again by its own hash
	m_slots.assign(m_slots.size() * 2, Slot());

	UnsignedInt mask = (UnsignedInt)m_slots.size() - 1;
	for (Int c = 0; c < (Int)m_contacts.size(); ++c)
	{
		UnsignedInt i = m_contacts[c].m_hash & mask;
		while (m_slots[i].m_generation == m_generation)
			i = (i + 1) & mask;
		m_slots[i].m_contact = c;
		m_slots[i].m_generation = m_generation;
	}
}

//-----------------------------------------------------------------------------
void PartitionContactList::removeSpecificPartitionData(PartitionData* data)
{
	for (size_t i = 0; i < m_contacts.size(); ++i)
	{
		Contact& cd = m_contacts[i];
		if (cd.m_obj == data || cd.m_other == data)
		{
			cd.m_obj = NULL;
			cd.m_other = NULL;
		}
	}
	// (G133) and those found in two steps
	for( Int r = 0; r < MAX_ROOMS; ++r )
	{
		std::vector<Touch> &touches = m_rooms[ r ].touches;
		for( size_t i = 0; i < touches.size(); ++i )
			if( touches[ i ].obj == data || touches[ i ].other == data )
				touches[ i ].obj = touches[ i ].other = NULL;
	}
}

//-----------------------------------------------------------------------------
void PartitionContactList::beginMovers()
{
	m_movers.clear();
	for( Int r = 0; r < MAX_ROOMS; ++r )
		m_rooms[ r ].touches.clear();
	if( ++m_moverStamp == 0 )
		m_moverStamp = 1;		// 0 is a module that never was a mover; an old stamp met again after 2^32 updates is not to be feared
}

//-----------------------------------------------------------------------------
void PartitionContactList::addMover( PartitionData *data )
{
	data->friend_setMover( m_moverStamp, (Int)m_movers.size() );
	m_movers.push_back( data );
}

//-----------------------------------------------------------------------------
/// TRUE the first time the mover in hand meets it: it shares most of its cells with whatever it shares one with
Bool PartitionContactList::meet( Room &room, const PartitionData *who, Int &metCount )
{
	if( (size_t)( metCount + 1 ) * 2 > room.met.size() )
	{
		// the ones met so far go over to a table twice the size
		const Met none = { NULL, 0 };
		std::vector<Met> old;
		old.swap( room.met );
		room.met.assign( old.empty() ? (size_t)FIRST_MET_COUNT : old.size() * 2, none );
		const size_t mask = room.met.size() - 1;
		for( size_t i = 0; i < old.size(); ++i )
		{
			if( old[ i ].who == NULL || old[ i ].turn != room.turn )
				continue;
			size_t at = ( (size_t)old[ i ].who >> 4 ) * (size_t)0x9E3779B1u >> 7 & mask;
			while( room.met[ at ].who != NULL )
				at = ( at + 1 ) & mask;
			room.met[ at ] = old[ i ];
		}
	}
	const size_t mask = room.met.size() - 1;
	size_t at = ( (size_t)who >> 4 ) * (size_t)0x9E3779B1u >> 7 & mask;
	while( room.met[ at ].who != NULL && room.met[ at ].turn == room.turn )
	{
		if( room.met[ at ].who == who )
			return FALSE;
		at = ( at + 1 ) & mask;
	}
	room.met[ at ].who = who;
	room.met[ at ].turn = room.turn;
	++metCount;
	return TRUE;
}

//-----------------------------------------------------------------------------
void PartitionContactList::testMoverJob( Int index, void *context )
{
	PartitionContactList *list = (PartitionContactList *)context;
	const Int slot = LogicJobs::threadSlot();
	Room &room = list->m_rooms[ slot ];
	const PartitionData *mine = list->m_movers[ index ];
	MoverTouches &found = list->m_moverTouches[ index ];
	found.room = slot;
	found.first = (Int)room.touches.size();

	if( ++room.turn == 0 )
	{
		const Met none = { NULL, 0 };
		room.met.assign( room.met.size(), none );
		room.turn = 1;
	}
	Int metCount = 0;
	const CellAndObjectIntersection *myCoi = mine->friend_getCoiArray();
	for( Int i = const_cast< PartitionData * >( mine )->friend_getCoiInUseCount(); i > 0; --i, ++myCoi )
	{
		PartitionCell *cell = const_cast< CellAndObjectIntersection * >( myCoi )->getCell();
		if( cell == NULL || cell->getCoiCount() < 2 )
			continue;
		for( CellAndObjectIntersection *coi = cell->getFirstCoiInCell(); coi; coi = coi->getNextCoi() )
		{
			PartitionData *that = coi->getModule();
			if( that == mine || that->friend_isNoCollide() || that->friend_isMoverBefore( list->m_moverStamp, index ) )
				continue;
			if( that->getObject() == NULL || !meet( room, that, metCount ) )
				continue;
			Touch touch;
			++room.tested;
			if( mine->friend_collidesWith( that, &touch.cinfo ) )
			{
				touch.obj = const_cast< PartitionData * >( mine );
				touch.other = that;
				room.touches.push_back( touch );
			}
		}
	}
	found.count = (Int)room.touches.size() - found.first;
}

//-----------------------------------------------------------------------------
void PartitionContactList::testMovers()
{
	const Int count = (Int)m_movers.size();
	if( m_moverTouches.size() < (size_t)count )
		m_moverTouches.resize( count );
	LogicJobs::parallel_for( count, 16, testMoverJob, this );		// inline, in order, without helpers: the same answers
#ifdef DEBUG_LOGGING
	static UnsignedInt s_lastLine = 0, s_updates = 0, s_moverCount = 0, s_testCount = 0, s_touchCount = 0;
	++s_updates;
	s_moverCount += (UnsignedInt)count;
	for( Int r = 0; r < MAX_ROOMS; ++r )
	{
		s_testCount += (UnsignedInt)m_rooms[ r ].tested;
		s_touchCount += (UnsignedInt)m_rooms[ r ].touches.size();
		m_rooms[ r ].tested = 0;
	}
	const UnsignedInt now = TheGameLogic ? TheGameLogic->getFrame() : 0;
	if( now < s_lastLine )
		s_lastLine = 0;
	if( now >= s_lastLine + 900 )
	{
		s_lastLine = now;
		DEBUG_LOG(( "CONTACTS IN TWO STEPS frame %u: %u updates, a tick %u movers, %u pairs tested, %u of them touch\n", now, s_updates,
			s_moverCount / s_updates, s_testCount / s_updates, s_touchCount / s_updates ));
		s_updates = s_moverCount = s_testCount = s_touchCount = 0;
	}
#endif
}

//-----------------------------------------------------------------------------
/* (G156, exact) One after another, the touches are known: so what the ones ahead will ask of their two objects is asked for a stage
	 at a time, each when the lines it finds its own addresses in are there, as in GameLogic::lookAheadInSchedule.  Hints only; a
	 touch whose object is gone by then has been emptied (removeSpecificPartitionData). */
static inline void askForTouchParts( const Object *obj )
{
	const char *physics = (const char *)obj->getPhysics();
	PM_PREFETCH( physics );
	PM_PREFETCH( physics + 64 );
	PM_PREFETCH( physics + 128 );
	const char *partition = (const char *)obj->friend_getConstPartitionData();
	PM_PREFETCH( partition + 64 );
	PM_PREFETCH( partition + 128 );
	obj->prefetchCollides();
	if( obj->getAI() != NULL )
		obj->getAI()->prefetchForTouch();
}

void PartitionContactList::processTouches()
{
	static std::vector< Touch * > s_inOrder;
	s_inOrder.clear();
	for( Int m = (Int)m_movers.size() - 1; m >= 0; --m )
	{
		const MoverTouches &found = m_moverTouches[ m ];
		for( Int n = found.count - 1; n >= 0; --n )
			s_inOrder.push_back( &m_rooms[ found.room ].touches[ found.first + n ] );
	}
	enum { PLACES = 16, OBJECTS = 12, PARTS = 8, NEXT = 5, LAST = 2 };
	const Int count = (Int)s_inOrder.size();
#ifdef DEBUG_LOGGING
	const UnsignedInt now = TheGameLogic->getFrame();
	// what touches what, every sixteenth tick: a kind each, a soldier, a vehicle or the like, a structure, a projectile, anything else
	enum { SOLDIER, VEHICLE, STRUCTURE, SHOT, LOOSE, KINDS };
	static UnsignedInt s_pairs[ KINDS ][ KINDS ] = { { 0 } }, s_looked = 0;
	typedef std::map< std::pair< const ThingTemplate *, const ThingTemplate * >, UnsignedInt > PairsByName;
	static PairsByName s_named;
	if( ( now & 15 ) == 0 )
	{
		++s_looked;
		for( Int i = 0; i < count; ++i )
		{
			const Touch &touch = *s_inOrder[ i ];
			if( touch.obj == NULL || touch.other == NULL )
				continue;
			Int kind[ 2 ];
			for( Int side = 0; side < 2; ++side )
			{
				const Object *it = ( side == 0 ? touch.obj : touch.other )->getObject();
				kind[ side ] = it->isKindOf( KINDOF_PROJECTILE ) ? SHOT : it->isKindOf( KINDOF_STRUCTURE ) ? STRUCTURE : it->isKindOf( KINDOF_INFANTRY ) ? SOLDIER
					: it->isKindOf( KINDOF_VEHICLE ) ? VEHICLE : LOOSE;
			}
			++s_pairs[ min( kind[ 0 ], kind[ 1 ] ) ][ max( kind[ 0 ], kind[ 1 ] ) ];
			const ThingTemplate *a = touch.obj->getObject()->getTemplate(), *b = touch.other->getObject()->getTemplate();
			++s_named[ std::make_pair( min( a, b ), max( a, b ) ) ];
		}
	}
#endif
	for( Int i = 0; i < count; ++i )
	{
		if( i + PLACES < count )
		{
			const Touch &ahead = *s_inOrder[ i + PLACES ];
			PM_PREFETCH( ahead.obj );
			PM_PREFETCH( ahead.other );
		}
		if( i + OBJECTS < count )
		{
			const Touch &ahead = *s_inOrder[ i + OBJECTS ];
			if( ahead.obj != NULL && ahead.other != NULL )
			{
				ahead.obj->getObject()->prefetchForTouch();
				ahead.other->getObject()->prefetchForTouch();
			}
		}
		if( i + PARTS < count )
		{
			const Touch &ahead = *s_inOrder[ i + PARTS ];
			if( ahead.obj != NULL && ahead.other != NULL )
			{
				askForTouchParts( ahead.obj->getObject() );
				askForTouchParts( ahead.other->getObject() );
			}
		}
		if( i + NEXT < count )
		{
			const Touch &ahead = *s_inOrder[ i + NEXT ];
			if( ahead.obj != NULL && ahead.other != NULL )
			{
				if( ahead.obj->getObject()->getAI() != NULL )
					ahead.obj->getObject()->getAI()->prefetchForTouchNext();
				if( ahead.other->getObject()->getAI() != NULL )
					ahead.other->getObject()->getAI()->prefetchForTouchNext();
			}
		}
		if( i + LAST < count )
		{
			const Touch &ahead = *s_inOrder[ i + LAST ];
			if( ahead.obj != NULL && ahead.other != NULL )
			{
				if( ahead.obj->getObject()->getAI() != NULL )
					ahead.obj->getObject()->getAI()->prefetchForTouchLast();
				if( ahead.other->getObject()->getAI() != NULL )
					ahead.other->getObject()->getAI()->prefetchForTouchLast();
			}
		}
		Touch &touch = *s_inOrder[ i ];
		if( touch.obj != NULL && touch.other != NULL )
			collide( touch.obj, touch.other, touch.cinfo );
	}
#ifdef DEBUG_LOGGING
	// logging only: how many touches a tick
	static UnsignedInt s_told = 0, s_ticks = 0, s_touches = 0, s_movers = 0;
	if( now < s_told )
		s_told = 0;
	++s_ticks;
	s_touches += (UnsignedInt)count;
	s_movers += (UnsignedInt)m_movers.size();
	if( now >= s_told + 900 )
	{
		DEBUG_LOG(( "TOUCHES frame %u: %u a tick, of %u objects that moved\n", now, s_touches / s_ticks, s_movers / s_ticks ));
		if( s_looked > 0 )
		{
			static const char *const names[ KINDS ] = { "soldier", "vehicle", "structure", "shot", "loose" };
			char line[ 1400 ];
			Int used = 0;
			line[ 0 ] = 0;
			for( Int a = 0; a < KINDS; ++a )
				for( Int b = a; b < KINDS; ++b )
					if( s_pairs[ a ][ b ] > 0 && used < (Int)sizeof( line ) - 48 )
						used += snprintf( line + used, sizeof( line ) - used, "%s%s-%s %.1f", used ? ", " : "", names[ a ], names[ b ], (double)s_pairs[ a ][ b ] / s_looked );
			DEBUG_LOG(( "TOUCHES BY KIND frame %u, a tick: %s\n", now, line ));
			used = 0;
			line[ 0 ] = 0;
			for( Int n = 0; n < 12 && !s_named.empty() && used < (Int)sizeof( line ) - 160; ++n )
			{
				PairsByName::iterator most = s_named.begin();
				for( PairsByName::iterator it = s_named.begin(); it != s_named.end(); ++it )
					if( it->second > most->second )
						most = it;
				used += snprintf( line + used, sizeof( line ) - used, "%s%.60s + %.60s %.1f", used ? ", " : "", most->first.first->getName().str(),
					most->first.second->getName().str(), (double)most->second / s_looked );
				s_named.erase( most );
			}
			s_named.clear();
			DEBUG_LOG(( "TOUCHES BY NAME frame %u, a tick: %s\n", now, line ));
			memset( s_pairs, 0, sizeof( s_pairs ) );
			s_looked = 0;
		}
		s_told = now;
		s_ticks = s_touches = s_movers = 0;
	}
#endif
}

//-----------------------------------------------------------------------------
void PartitionContactList::resetContactList()
{
	// a table one air battle grew to megabytes would make every later frame's lookups miss the
	// cache, so it goes back down once the frame before needed a sixteenth of it
	size_t lastCount = m_contacts.size();
	m_contacts.clear();
	if (m_slots.size() > FIRST_SLOT_COUNT && lastCount * 16 < m_slots.size())
	{
		size_t size = FIRST_SLOT_COUNT;
		while (size < lastCount * 4)
			size *= 2;
		std::vector<Slot>(size).swap(m_slots);
		m_generation = 1;
		return;
	}

	// a new generation empties every slot at once; only when the count wraps are they rewritten
	if (++m_generation == 0)
	{
		m_slots.assign(m_slots.size(), Slot());
		m_generation = 1;
	}
}

//-----------------------------------------------------------------------------
/* (G115c) The pairs' geometry tests on the logic's helpers before the pairs are walked (Recoil's collision detection on
	 its threads, the resolution on one).  A test reads only the two objects' places, facings and shapes, and the walk
	 below runs each pair's collide callbacks before the next pair's test, and a callback can move, turn, reshape or
	 remove an object.  So each early test keeps what it read, and the walk takes its answer only when both objects are
	 still where they were, facing the same way, the same shape: otherwise it tests the pair itself, as it always did.
	 A removed object's pairs are emptied by removeSpecificPartitionData before anything reads them.  Exact. */
namespace
{
	struct EarlyContactSide
	{
		Coord3D	pos;
		Real		angle;
		Real		geom[ 6 ];		///< major, minor, height above, below, bounding circle, sphere
		Int			type;
		Bool		isSmall;	///< (not "small": a Windows header makes that a macro)
	};
	struct EarlyContact
	{
		EarlyContactSide		a, b;
		CollideLocAndNormal	cinfo;
		Bool								collides;
	};
	std::vector< EarlyContact >	theEarlyContacts;
	const void *theEarlyContactPairs = NULL;		///< the contacts the early tests were made for
	UnsignedInt theEarlyContactStatLists = 0, theEarlyContactStatTests = 0, theEarlyContactStatUsed = 0, theEarlyContactStatRedone = 0;

	void noteContactSide( const Object *obj, EarlyContactSide &side )
	{
		const GeometryInfo &g = obj->getGeometryInfo();
		side.pos = *obj->getPosition();
		side.angle = obj->getOrientation();
		side.geom[ 0 ] = g.getMajorRadius();
		side.geom[ 1 ] = g.getMinorRadius();
		side.geom[ 2 ] = g.getMaxHeightAbovePosition();
		side.geom[ 3 ] = g.getMaxHeightBelowPosition();
		side.geom[ 4 ] = g.getBoundingCircleRadius();
		side.geom[ 5 ] = g.getBoundingSphereRadius();
		side.type = (Int)g.getGeomType();
		side.isSmall = g.getIsSmall();
	}

	Bool contactSideUnchanged( const Object *obj, const EarlyContactSide &side )
	{
		const Coord3D *pos = obj->getPosition();
		if( pos->x != side.pos.x || pos->y != side.pos.y || pos->z != side.pos.z || obj->getOrientation() != side.angle )
			return FALSE;
		const GeometryInfo &g = obj->getGeometryInfo();
		return g.getMajorRadius() == side.geom[ 0 ] && g.getMinorRadius() == side.geom[ 1 ]
			&& g.getMaxHeightAbovePosition() == side.geom[ 2 ] && g.getMaxHeightBelowPosition() == side.geom[ 3 ]
			&& g.getBoundingCircleRadius() == side.geom[ 4 ] && g.getBoundingSphereRadius() == side.geom[ 5 ]
			&& (Int)g.getGeomType() == side.type && g.getIsSmall() == side.isSmall;
	}
}

//-----------------------------------------------------------------------------
void PartitionContactList::processContactList()
{
	// (G115c) the geometry tests on the helpers first, in a big frame (see above)
	const Bool early = prepareEarlyContactTests();

	// newest first, the order EA's linked list was walked in.  Nothing below adds a pair, so the
	// array does not move under the pointer.
	for (Int i = (Int)m_contacts.size() - 1; i >= 0; --i)
	{
		Contact* cd = &m_contacts[i];
		if (cd->m_obj == NULL || cd->m_other == NULL)
			continue;

		// we know that their partitions overlap; determine if they REALLY collide
		// before proceeding...
		CollideLocAndNormal cinfo;
		const EarlyContact *e = early ? &theEarlyContacts[ i ] : NULL;
		if (e != NULL && contactSideUnchanged( cd->m_obj->getObject(), e->a ) && contactSideUnchanged( cd->m_other->getObject(), e->b ))
		{
			++theEarlyContactStatUsed;
			if (!e->collides)
				continue;
			cinfo = e->cinfo;
		}
		else
		{
			if (e != NULL)
				++theEarlyContactStatRedone;
			if (!cd->m_obj->friend_collidesWith(cd->m_other, &cinfo))
				continue;
		}

		collide( cd->m_obj, cd->m_other, cinfo );
	}
}

//-----------------------------------------------------------------------------
/* (G179, rules generation 50) What touches is tested again on the next tick, for as long as it touches (makeDirty in collide below), so
	 what stands side by side is told of it on every tick of the match.  Between soldiers that means nothing - they walk through each
	 other (AIUpdateInterface::blockedBy) - but for two that stand on the same spot, who look for a place apart; and a stinger site's
	 own men stand on it.  They were six hundred of fourteen hundred touches a tick in a big match.  Two on the same spot look for a
	 place twice a second, where they did on every tick. */
enum { TOUCH_COUNTS, TOUCH_NOTHING, TOUCH_LATER };
static Int whatTouchIsWorth( const Object *obj, const Object *other )
{
	const Bool foot = obj->isKindOf( KINDOF_INFANTRY ), otherFoot = other->isKindOf( KINDOF_INFANTRY );
	if( foot && otherFoot )
	{
		const AIUpdateInterface *ai = obj->getAI(), *aiOther = other->getAI();
		if( ai == NULL || aiOther == NULL || obj->getCrusherLevel() > 0 || other->getCrusherLevel() > 0 )
			return TOUCH_COUNTS;
		if( ai->isMoving() || aiOther->isMoving() )
			return TOUCH_NOTHING;
		const Real dx = obj->getPosition()->x - other->getPosition()->x;
		const Real dy = obj->getPosition()->y - other->getPosition()->y;
		if( dx * dx + dy * dy >= PATHFIND_CELL_SIZE_F * PATHFIND_CELL_SIZE_F * 0.25f )		// AIUpdateInterface::processCollision's own measure
			return TOUCH_NOTHING;
		enum { LOOK_APART_FRAMES = LOGICFRAMES_PER_SECOND / 2 };
		return ( TheGameLogic->getFrame() + (UnsignedInt)obj->getID() + (UnsignedInt)other->getID() ) % LOOK_APART_FRAMES == 0 ? TOUCH_COUNTS : TOUCH_LATER;
	}
	if( foot != otherFoot )
	{
		const Object *man = foot ? obj : other, *site = foot ? other : obj;
		if( site->isKindOf( KINDOF_SPAWNS_ARE_THE_WEAPONS ) && site->isKindOf( KINDOF_STRUCTURE ) && man->getProducerID() == site->getID() )
			return TOUCH_NOTHING;
	}
	return TOUCH_COUNTS;
}

//-----------------------------------------------------------------------------
/// a pair that touches: the collide actions of both, and both looked at again in the next update
void PartitionContactList::collide( PartitionData *&objData, PartitionData *&otherData, CollideLocAndNormal &cinfo )
{
	Object* obj = objData->getObject();
	Object* other = otherData->getObject();

	if( obj->getStatusBits().test( OBJECT_STATUS_NO_COLLISIONS ) ||
			other->getStatusBits().test( OBJECT_STATUS_NO_COLLISIONS ) )
		return;

	if( TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G164 )
	{
		const Int worth = whatTouchIsWorth( obj, other );
		if( worth == TOUCH_LATER )
		{
			objData->makeDirty( false );
			otherData->makeDirty( false );
		}
		if( worth != TOUCH_COUNTS )
			return;
	}

	DEBUG_ASSERTCRASH(!(obj->isKindOf(KINDOF_IMMOBILE) && other->isKindOf(KINDOF_IMMOBILE)), 
		("we should never have collisions between two immobile things reported"));

	// the onCollide() calls can remove the object(s) from the partition mgr,
	// thus destroying the partitiondata for 'em. go ahead and null these out here
	// so we won't be tempted to use 'em (since they might be bogus).
	objData = NULL;
	otherData = NULL;

	obj->onCollide(other, &cinfo.loc, &cinfo.normal);
	flipCoord3D(&cinfo.normal);

 		//Before checking the "other" case, make sure that the previous collision didn't
 		//absorb him. This becomes a conflict for pilots giving veterancy to transports
 		//and pilots entering transports. Both would occur if these isDestroyed checks 
 		//were missing.
 		if( !obj->isDestroyed() && !other->isDestroyed() )
 		{
 			other->onCollide(obj, &cinfo.loc, &cinfo.normal);
 		}

	//
	// NOTE: it is VERY IMPORTANT (for performance reasons) to not re-dirty immobile things.
	//
	// NOTE also that we re-get partitiondata from the object, since it might have been
	// removed from the partition system by the onCollide call...
	//
	if (!obj->isDestroyed() && obj->friend_getPartitionData() != NULL && !obj->isKindOf(KINDOF_IMMOBILE))
	{
//DEBUG_LOG(("%d: re-dirtying collision of %s %08lx with %s %08lx\n",TheGameLogic->getFrame(),obj->getTemplate()->getName().str(),obj,other->getTemplate()->getName().str(),other));
		obj->friend_getPartitionData()->makeDirty(false);
	}
	if (!other->isDestroyed() && other->friend_getPartitionData() != NULL && !other->isKindOf(KINDOF_IMMOBILE))
	{
//DEBUG_LOG(("%d: re-dirtying collision of %s %08lx with %s %08lx [other]\n",TheGameLogic->getFrame(),other->getTemplate()->getName().str(),other,obj->getTemplate()->getName().str(),obj));
		other->friend_getPartitionData()->makeDirty(false);
	}
}

//-----------------------------------------------------------------------------
void PartitionContactList::earlyContactJob( Int index, void *context )
{
	PartitionContactList *list = (PartitionContactList *)context;
	const Contact &cd = list->m_contacts[ index ];
	EarlyContact &e = theEarlyContacts[ index ];
	e.collides = FALSE;
	if( cd.m_obj == NULL || cd.m_other == NULL )
		return;
	const Object *a = cd.m_obj->getObject();
	const Object *b = cd.m_other->getObject();
	noteContactSide( a, e.a );
	noteContactSide( b, e.b );
	e.collides = cd.m_obj->friend_collidesWith( cd.m_other, &e.cinfo );
}

//-----------------------------------------------------------------------------
Bool PartitionContactList::prepareEarlyContactTests()
{
	// a small list is quicker on its own; the logic thread only, the helpers on
	const Int EARLY_CONTACTS_MIN = 512;
	const Int count = (Int)m_contacts.size();
	if( count < EARLY_CONTACTS_MIN )
		return FALSE;
	if( !LogicThread::t_isLogicThread || LogicJobs::isWorkerThread() || !LogicJobs::isEnabled() || LogicJobs::workerCount() <= 0 )
		return FALSE;
	// every pair's objects are there now: addToContactList takes none without one, and nothing has run since
	if( theEarlyContacts.size() < (size_t)count )
		theEarlyContacts.resize( count );
	LogicJobs::parallel_for( count, 64, earlyContactJob, this );
	++theEarlyContactStatLists;
	theEarlyContactStatTests += (UnsignedInt)count;
#ifdef DEBUG_LOGGING
	static UnsignedInt s_lastLine = 0;
	const UnsignedInt now = TheGameLogic ? TheGameLogic->getFrame() : 0;
	if( now >= s_lastLine + 900 )
	{
		s_lastLine = now;
		DEBUG_LOG(( "EARLY CONTACTS frame %u: %u lists tested early, %u pairs, %u answers used, %u pairs tested again (an object moved, turned or changed shape)\n",
			now, theEarlyContactStatLists, theEarlyContactStatTests, theEarlyContactStatUsed, theEarlyContactStatRedone ));
		theEarlyContactStatLists = theEarlyContactStatTests = theEarlyContactStatUsed = theEarlyContactStatRedone = 0;
	}
#endif
	return TRUE;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
PartitionManager::PartitionManager()
{
	m_moduleList = NULL;
	m_cellSize = m_cellSizeInv = 0.0f;
	m_cellCountX = 0;
	m_cellCountY = 0;
	m_totalCellCount = 0;
	m_cells = NULL;
	m_cellCoiCounts = NULL;
	m_densePlayers = NULL;		// (G115m)
	m_denseAny = NULL;
	m_cellShroud = NULL;
	m_cellAirLookers = NULL;
	m_cellThreat = NULL;
	m_cellCash = NULL;
	m_worldExtents.lo.zero();
	m_worldExtents.hi.zero();
	m_dirtyModules = NULL;
	m_updatedSinceLastReset = false;
	m_cellsFromSave = FALSE;
	m_fillCount = 0;
	m_loadedFillCount = 0;
	m_loadedLayoutPending = FALSE;
	m_loadedTerrainHash = 0;
	m_terrainCachePending = FALSE;
	m_terrainCacheFromGround = FALSE;
#ifdef FASTER_GCO
	m_maxGcoRadius = 0;
#endif
	m_rwMaxRadius = 0.0f;
	for( Int i = 0; i < MAX_PLAYER_COUNT; ++i )
		m_rwMaxRadiusOfPlayer[ i ] = 0.0f;
	m_rwFrameDrift = 0.0f;
	m_rwCreepDrift = 0.0f;
	m_rwDriftKnown = FALSE;
} 

//-----------------------------------------------------------------------------
PartitionManager::~PartitionManager()
{

	shutdown();

	delete thePairStore;
	thePairStore = NULL;

}  // end ~PartitionManager

//-----------------------------------------------------------------------------
#ifdef PM_CACHE_TERRAIN_HEIGHT
static void calcHeights(const Region3D& world, Real cellSize, Int x, Int y, Real& loZ, Real& hiZ)
{
	DEBUG_ASSERTCRASH(TheTerrainLogic, ("no TheTerrainLogic"));
	Real xbase = world.lo.x + (x * cellSize);
	Real ybase = world.lo.y + (y * cellSize);
	const Real ROUGH_STEP_SIZE = MAP_XY_FACTOR;	// no point in stepping smaller than grid scale
	Real numSteps = ceilf(cellSize / ROUGH_STEP_SIZE);
	Real step = cellSize / numSteps;
	loZ = HUGE_DIST;		// huge positive
	hiZ = -HUGE_DIST;		// huge negative
	for (Real yy = 0; yy <= cellSize; yy += step) 
	{
		for (Real xx = 0; xx <= cellSize; xx += step) 
		{
			Real h = TheTerrainLogic->getGroundHeight( xbase + xx, ybase + yy );
			if (h < loZ) loZ = h;
			if (h > hiZ) hiZ = h;
		}
	}
}
#endif

//-----------------------------------------------------------------------------
void PartitionManager::init()
{
	m_cellSize = TheGlobalData->m_partitionCellSize;
	if (m_cellSize < 1.0)
		m_cellSize = 1.0;

	m_cellSizeInv = (Real)(1.0 / m_cellSize);

	DEBUG_ASSERTCRASH(m_cells == NULL, ("double init"));

	if (TheTerrainLogic)
	{
		TheTerrainLogic->getExtent(&m_worldExtents);
		//DEBUG_ASSERTLOG(m_worldExtents.width() > 0 && m_worldExtents.height() > 0, ("TheTerrainLogic must be loaded before ThePartitionManager"));
		// you'd think it wouldn't be legal for terrainlogic to have zero area, but apparently
		// that's what it resets itself to. let's just make the world a simple place and pretend
		// it's nonzero in area, so that we can proceed without crashing.
		if (m_worldExtents.width() < 1.0f)
			m_worldExtents.hi.x = m_worldExtents.lo.x + 1.0f;
		if (m_worldExtents.height() < 1.0f)
			m_worldExtents.hi.y = m_worldExtents.lo.y + 1.0f;
		m_cellCountX = REAL_TO_INT_CEIL(m_worldExtents.width() * m_cellSizeInv);
		m_cellCountY = REAL_TO_INT_CEIL(m_worldExtents.height() * m_cellSizeInv);
		m_totalCellCount = m_cellCountX * m_cellCountY;
		m_cells = MSGNEW("PartitionManager_Cells") PartitionCell[m_totalCellCount];
		for (Int x = 0; x < m_cellCountX; x++)
		{
			for (Int y = 0; y < m_cellCountY; y++)
			{
#ifdef PM_CACHE_TERRAIN_HEIGHT
				Real loZ, hiZ;
				calcHeights(m_worldExtents, m_cellSize, x, y, loZ, hiZ);
				getCellAt(x, y)->init(x, y, loZ, hiZ);
#else
				getCellAt(x, y)->init(x, y);
#endif
			}
		}

		// (2026-11-25, the 64 player version) the cells' per-player data: the game's player slots' worth a cell (the players are
		// known by now - GameLogic::startNewGame makes them first), cell after cell in the cells' order
		const Int players = ThePlayerList ? ThePlayerList->getPlayerSlotCount() : LEGACY_PLAYER_COUNT;
		PartitionCell::s_playerSlots = players;
		const Int perPlayer = m_totalCellCount * players;
		m_cellCoiCounts = MSGNEW("PartitionManager_CellPlayers") UnsignedShort[perPlayer];
		m_cellShroud = MSGNEW("PartitionManager_CellPlayers") ShroudLevel[perPlayer];
		m_cellAirLookers = MSGNEW("PartitionManager_CellPlayers") Short[perPlayer];
		m_cellThreat = MSGNEW("PartitionManager_CellPlayers") Int[perPlayer];
		m_cellCash = MSGNEW("PartitionManager_CellPlayers") Int[perPlayer];
		for (Int i = 0; i < m_totalCellCount; ++i)
		{
			const Int at = i * players;
			m_cells[i].attachPlayerData(m_cellCoiCounts + at, m_cellShroud + at, m_cellAirLookers + at, m_cellThreat + at, m_cellCash + at);
		}
		// (G115m) the dense copies, empty as the cells are
		m_densePlayers = MSGNEW("PartitionManager_CellPlayers") PlayerMaskType[m_totalCellCount];
		m_denseAny = MSGNEW("PartitionManager_CellPlayers") UnsignedByte[m_totalCellCount];
		memset(m_densePlayers, 0, sizeof(PlayerMaskType) * m_totalCellCount);
		memset(m_denseAny, 0, sizeof(UnsignedByte) * m_totalCellCount);
		PartitionCell::s_densePlayers = m_densePlayers;
		PartitionCell::s_denseAny = m_denseAny;
		PartitionCell::s_denseWidth = m_cellCountX;

#ifdef FASTER_GCO
		calcRadiusVec();
#endif

	}
	else
	{
		m_cellSize = m_cellSizeInv = 0.0f;
		m_cellCountX = 0;
		m_cellCountY = 0;
		m_totalCellCount = 0;
		m_cells = NULL;
		m_worldExtents.lo.zero();
		m_worldExtents.hi.zero();
	}
	// 2026-12-02: every cell's heights were just worked out from the ground as it stands
	m_terrainChangedSinceInit.assign( m_totalCellCount, 0 );
}

//-----------------------------------------------------------------------------
#ifdef DUMP_PERF_STATS
void PartitionManager::getPMStats(double& gcoTimeThisFrameTotal, double& gcoTimeThisFrameAvg)
{
	Int64 freq64;
	GetPrecisionTimerTicksPerSec(&freq64);

	double gcoTimeInMSecs = (double)s_timeInClosestObjectsThisFrame * 1000.0f / (double)freq64;

	gcoTimeThisFrameTotal = gcoTimeInMSecs;
	gcoTimeThisFrameAvg = gcoTimeInMSecs / (double)s_countInClosestObjectsThisFrame;
}
#endif

//-----------------------------------------------------------------------------
void PartitionManager::reset()
{
	forgetQueriesAhead();		// (G134)
#ifdef DUMP_PERF_STATS
	s_countInClosestObjects = 0;
	s_timeInClosestObjects = 0;
	s_countInClosestObjectsThisFrame = 0;
	s_timeInClosestObjectsThisFrame = 0;
	s_gcoPerfFrame = 0xffffffff;
#endif

	resetPendingUndoShroudRevealQueue();

	shutdown();
	//init();
}

//-----------------------------------------------------------------------------
void PartitionManager::shutdown()
{
	forgetQueriesAhead();		// (G134)
	m_updatedSinceLastReset = false;
	m_rwMaxRadius = 0.0f;			// (G93) a new match measures again
	for( Int i = 0; i < MAX_PLAYER_COUNT; ++i )
		m_rwMaxRadiusOfPlayer[ i ] = 0.0f;
	m_rwFrameDrift = 0.0f;
	m_rwCreepDrift = 0.0f;
	m_rwDriftKnown = FALSE;
	m_cellsFromSave = FALSE;
	m_fillCount = 0;
	m_loadedFillCount = 0;
	m_loadedLayoutPending = FALSE;
	m_loadedLayout.clear();
	m_loadedDirty.clear();
	m_terrainChangedSinceInit.clear();
	ThePartitionManager->removeAllDirtyModules();

#ifdef _DEBUG
	// the above *should* remove all the touched cells (via unRegisterObject), but let's check:
	DEBUG_ASSERTCRASH( m_moduleList == NULL, ("hmm, modules left over"));
	PartitionData *mod, *nextMod;
	for( mod = m_moduleList; mod; mod = nextMod )
	{
		nextMod = mod->getNext();
		DEBUG_ASSERTCRASH(mod->friend_getCoiInUseCount() == 0, ("hmm, coi count mismatch"));
		mod->friend_removeAllTouchedCells();
	}
#endif

#ifdef FASTER_GCO
	m_radiusVec.clear();
	m_ringOffsets.clear();
	m_ringEnd.clear();
#endif

	resetPendingUndoShroudRevealQueue();
	
	delete [] m_cells;
	m_cells = NULL;
	PartitionCell::s_densePlayers = NULL;		// (G115m)
	PartitionCell::s_denseAny = NULL;
	PartitionCell::s_denseWidth = 0;
	delete [] m_densePlayers;
	delete [] m_denseAny;
	m_densePlayers = NULL;
	m_denseAny = NULL;
	delete [] m_cellCoiCounts;
	delete [] m_cellShroud;
	delete [] m_cellAirLookers;
	delete [] m_cellThreat;
	delete [] m_cellCash;
	m_cellCoiCounts = NULL;
	m_cellShroud = NULL;
	m_cellAirLookers = NULL;
	m_cellThreat = NULL;
	m_cellCash = NULL;

	m_cellSize = m_cellSizeInv = 0.0f;
	m_cellCountX = 0;
	m_cellCountY = 0;
	m_totalCellCount = 0;
	m_worldExtents.lo.zero();
	m_worldExtents.hi.zero();
}

//-----------------------------------------------------------------------------
/* (G138, exact) The walk over what moved, looked at by the logic's helpers first: which of them stay in their cells - done
	 with there, 90% of a late match's - and which can meet anything.  "38:16" and up in a replay profile (bit 16) turns it off. */
enum { MOVED_LOOKED_AT = 1, MOVED_STAYS = 2, MOVED_MEETS = 4 };
struct MovedLookRun
{
	PartitionData *const *moved;
	UnsignedByte *looks;
};
static void lookAtMovedJob( Int index, void *context )
{
	const MovedLookRun &run = *(const MovedLookRun *)context;
	PartitionData *data = run.moved[ index ];
	UnsignedByte look = MOVED_LOOKED_AT;
	const Object *obj = data->getObject();
	if( obj != NULL )
	{
		if( !obj->isKindOf( KINDOF_IMMOBILE ) && !data->friend_isNoCollide() )
			look |= MOVED_MEETS;
		if( data->stayInCells() )
			look |= MOVED_STAYS;
	}
	run.looks[ index ] = look;
}

//-----------------------------------------------------------------------------
//DECLARE_PERF_TIMER(PartitionManager_update)
void PartitionManager_prepareEarlyLooks( const std::vector< PartitionData * > &moved, const std::vector< UnsignedByte > &looks, Bool cellsFromSave );	// (G115b) below
void PartitionManager_endEarlyLooks( void );
void PartitionManager::update()
{
	//USE_PERF_TIMER(PartitionManager_update)
	{
#ifdef INTENSE_DEBUG
		Int cc = 0;
#endif
		if (!m_updatedSinceLastReset)
		{
			m_updatedSinceLastReset = true;
		}
		// (G134) the cells change from here on: no answer of the pause is taken any more
		endQueriesAhead();
		theAskingLate = FALSE;
		logQueriesAhead();

		if (thePairStore == NULL)
			thePairStore = MSGNEW("PartitionContactList") PartitionContactList;
		PartitionContactList& ctList = *thePairStore;
		ctList.resetContactList();
		TheContactList = &ctList;
		// the update that ends a load: the saved objects go into their cells first, in the saved order
		if (m_cellsFromSave && m_loadedLayoutPending)
			restoreLayoutFromSave();
		// (G131, exact) the walk's order, taken down, so that the memory of those ahead can be asked for: hints only
		static std::vector< PartitionData * > s_dirtyWalk;
		/* (G156, exact) nearly the same ones move as the tick before, in nearly the same order: that walk says which come next, and
			 they are asked for some ahead, where the list gives each only once the one before it is read (hints: one may be gone) */
		static std::vector< PartitionData * > s_dirtyBefore;
		s_dirtyBefore.swap( s_dirtyWalk );
		s_dirtyWalk.clear();
		enum { DIRTY_AHEAD = 12 };
		size_t guide = 0;
		for( ; guide < DIRTY_AHEAD && guide < s_dirtyBefore.size(); ++guide )
			PM_PREFETCH( s_dirtyBefore[ guide ] );
		for( PartitionData *d = m_dirtyModules; d != NULL; d = d->friend_getNextDirty() )
		{
			if( guide < s_dirtyBefore.size() )
			{
				PM_PREFETCH( s_dirtyBefore[ guide ] );
				PM_PREFETCH( (const char *)s_dirtyBefore[ guide ] + 64 );
				++guide;
			}
			s_dirtyWalk.push_back( d );
		}
		// (G138, exact) and looked at by the helpers
		static std::vector< UnsignedByte > s_dirtyLooks;
		s_dirtyLooks.assign( s_dirtyWalk.size(), 0 );
		static Int s_lookFirst = -1;
		if( s_lookFirst < 0 )
		{
			std::vector< UnsignedInt > values;
			s_lookFirst = ( GameLogic_autoTestCode( 38, &values ) && !values.empty() && ( values.back() & 16 ) != 0 ) ? 0 : 1;
		}
		if( s_lookFirst && s_dirtyWalk.size() >= 64 && !m_cellsFromSave && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G130
				&& LogicThread::t_isLogicThread && !LogicJobs::isWorkerThread() && LogicJobs::isEnabled() && LogicJobs::workerCount() > 0 )
		{
			MovedLookRun run = { &s_dirtyWalk[ 0 ], &s_dirtyLooks[ 0 ] };
			LogicJobs::parallel_for( (Int)s_dirtyWalk.size(), 32, lookAtMovedJob, &run );
		}
		// (G115b) the blocked looks the walk below will make, recorded early on the logic's helpers (exact)
		PartitionManager_prepareEarlyLooks( s_dirtyWalk, s_dirtyLooks, m_cellsFromSave );
		// (G133) the pairs in two steps: the walk below lists the movers
		const Bool twoSteps = TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G133 && !m_cellsFromSave;
		if( twoSteps )
			ctList.beginMovers();
		size_t walkAt = 0;
#ifdef DEBUG_LOGGING
		UnsignedInt stayed = 0;
#endif
		if( !m_cellsFromSave )
			beginCellChanges();		// (G173)
		while (m_dirtyModules)
		{
			// (G138) what the helpers saw of this one
			const UnsignedByte look = ( walkAt < s_dirtyWalk.size() && s_dirtyWalk[ walkAt ] == m_dirtyModules ) ? s_dirtyLooks[ walkAt ] : 0;
			if( walkAt + 8 < s_dirtyWalk.size() && ( s_dirtyLooks[ walkAt + 8 ] & MOVED_STAYS ) == 0 )
			{
				const PartitionData *ahead = s_dirtyWalk[ walkAt + 8 ];
				const char *object = (const char *)ahead->getObject();
				PM_PREFETCH( object );
				PM_PREFETCH( object + 64 );		// its place
				PM_PREFETCH( object + 128 );		// its status
				PM_PREFETCH( object + 192 );		// its shape
				const char *cells = (const char *)ahead->friend_getCoiArray();
				PM_PREFETCH( cells );
				PM_PREFETCH( cells + 64 );
				PM_PREFETCH( cells + 128 );
			}
			++walkAt;
#ifdef INTENSE_DEBUG
			++cc;
#endif

			// save it.
			PartitionData *dirty = m_dirtyModules;
			DEBUG_ASSERTCRASH(dirty->getObject() != NULL || dirty->getGhostObject() != NULL, 
												("must be attached to an Object here %08lx",dirty));

			// get this BEFORE removing from dirty list, since that clears the
			// flag in question.
			Bool updateEm = dirty->isInNeedOfUpdatingCells();
			Bool collideEm = dirty->isInNeedOfCollisionCheck() && dirty->getObject();	//only update collisions if we have object
			
			// detach it from the dirty list.
			removeFromDirtyModules(dirty);

			if( ( look & MOVED_LOOKED_AT ) != 0 && twoSteps && ( !updateEm || ( look & MOVED_STAYS ) != 0 ) )
			{
				// (G138) it is filed where it is already: only whether it can meet anything is left
				if( ( look & MOVED_MEETS ) != 0 )
					ctList.addMover( dirty );
#ifdef DEBUG_LOGGING
				if( updateEm )
					++stayed;
#endif
				continue;
			}

			if (updateEm && ( look & MOVED_STAYS ) == 0)
			{
				dirty->friend_updateCellsTouched();
			}

			// the update a load ends with only puts every object back in its cells: the collisions
			// and the queued unlooks were the saved frame's, and the next frame does its own
			if (collideEm && !dirty->getObject()->isKindOf(KINDOF_IMMOBILE) && !m_cellsFromSave)
			{
				if( !twoSteps )
					dirty->addPossibleCollisions(&ctList);
				else if( !dirty->friend_isNoCollide() )
					ctList.addMover( dirty );
			}
		}
		if( !m_cellsFromSave )
			makeCellChanges();		// (G173)
#ifdef DEBUG_LOGGING
		noteCellFills( stayed, stayed, stayed );
#endif
		// (G93) every object a move dirtied has just been filled where it stands; a move from here on counts again
		m_rwFrameDrift = 0.0f;
		PartitionManager_endEarlyLooks();		// (G115b)

		if( twoSteps )
		{
			ctList.testMovers();
			ctList.processTouches();
		}
		else
			ctList.processContactList();
#ifdef INTENSE_DEBUG
		DEBUG_ASSERTLOG(cc==0,("updated partition info for %d objects\n",cc));
#endif
		TheContactList = NULL;

		if (!m_cellsFromSave)
			processPendingUndoShroudRevealQueue();

		// and then the master list and the dirty list are put as they were
		if (m_cellsFromSave && m_loadedLayoutPending)
			finishLayoutFromSave();
	}

#if defined(_DEBUG) || defined(_INTERNAL)
	if (TheGlobalData->m_debugThreatMap) 
	{
		if (TheGameLogic->getFrame() % TheGlobalData->m_debugThreatMapTileDuration)
		{
			Int cellCount = m_cellCountX * m_cellCountY;
			for (int i = 0; i < cellCount; ++i) 
			{
				UnsignedInt threat = m_cells[i].getThreatValue(ThePlayerList->getLocalPlayer()->getPlayerIndex());
				if (threat > 0) 
				{
					Real threatMul = INT_TO_REAL(threat) / TheGlobalData->m_maxDebugThreat;
					if (threatMul > 1.0f)
						threatMul = 1.0f;

					Real size = TheGlobalData->m_partitionCellSize;
					Coord3D pos = { m_cells[i].getCellX() * size, 
													m_cells[i].getCellY() * size, 
													0 };
					pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
					RGBColor color;
					color.red = threatMul;
					color.blue = 0.0f;
					color.green = 0.0f;

					addIcon(&pos, size, TheGlobalData->m_debugThreatMapTileDuration, color);
				}
			}
		}
	}

	if (TheGlobalData->m_debugCashValueMap)
	{
		if (TheGameLogic->getFrame() % TheGlobalData->m_debugCashValueMapTileDuration)
		{
			Int cellCount = m_cellCountX * m_cellCountY;
			for (int i = 0; i < cellCount; ++i) 
			{
				UnsignedInt value = m_cells[i].getCashValue(ThePlayerList->getLocalPlayer()->getPlayerIndex());
				if (value > 0) 
				{
					Real valueMul = INT_TO_REAL(value) / TheGlobalData->m_maxDebugValue;
					if (valueMul > 1.0f)
						valueMul = 1.0f;

					Real size = TheGlobalData->m_partitionCellSize;
					Coord3D pos = { m_cells[i].getCellX() * size, 
													m_cells[i].getCellY() * size, 
													0 };
					pos.z = TheTerrainLogic->getGroundHeight(pos.x, pos.y);
					RGBColor color;
					color.red = 0.0f;
					color.blue = 0.0f;
					color.green = valueMul;

					addIcon(&pos, size, TheGlobalData->m_debugCashValueMapTileDuration, color);
				}
			}			
		}
	}
#endif // defined(_DEBUG) || defined(_INTERNAL)
}  // end update

//------------------------------------------------------------------------------
UnsignedInt PartitionManager::friend_nextFillStamp( void )
{
	if( m_fillCount >= 0xFFFFFF00u )
		renumberFillStamps();
	return ++m_fillCount;
}

//------------------------------------------------------------------------------
/** 2026-11-21: only the order of the stamps means anything, so before the count runs out they
	* are numbered again from 1 in the same order. */
void PartitionManager::renumberFillStamps( void )
{
	std::vector< std::pair< UnsignedInt, PartitionData * > > filled;
	for( PartitionData *mod = m_moduleList; mod; mod = mod->getNext() )
	{
		if( mod->getObject() && mod->friend_getFillStamp() != 0 )
			filled.push_back( std::make_pair( mod->friend_getFillStamp(), mod ) );
	}
	std::sort( filled.begin(), filled.end() );
	for( size_t i = 0; i < filled.size(); ++i )
		filled[ i ].second->friend_setFillStamp( (UnsignedInt)( i + 1 ) );
	m_fillCount = (UnsignedInt)filled.size();
}

//------------------------------------------------------------------------------
/** 2026-11-21: the update that ends a load puts every object into its cells.  The objects of
	* the save go first, the oldest fill first, each where its fill was made and with its own stamp: a
	* fill puts the object at the front of each of its cells, so every cell ends up listing them as the
	* match did.  An object the save had not filled yet stays out of the cells, as it was. */
void PartitionManager::restoreLayoutFromSave( void )
{
	m_fillCount = m_loadedFillCount;

	/* (G207) A load makes every object anew and so puts it into the partition, and only those inside something are taken out
		 again.  One the save did not have there is one the match had taken out of the world: a hijacker at the wheel, a plane
		 that has left the map, something dying.  It stood in the open after a load - splash found the hijacker in his vehicle,
		 and the game went another way than the match. */
	std::vector< ObjectID > inSave;
	inSave.reserve( m_loadedLayout.size() );
	for( size_t i = 0; i < m_loadedLayout.size(); ++i )
		inSave.push_back( m_loadedLayout[ i ].id );
	std::sort( inSave.begin(), inSave.end() );
	Int taken = 0;
	for( PartitionData *mod = m_moduleList; mod; )
	{
		PartitionData *next = mod->getNext();
		Object *obj = mod->getObject();
		if( obj != NULL && obj->friend_getPartitionData() == mod && mod->getGhostObject() == NULL
				&& !std::binary_search( inSave.begin(), inSave.end(), obj->getID() ) )
		{
			if( taken < 12 )
				DEBUG_LOG(( "PartitionManager::restoreLayoutFromSave - not in the partition in the save, so not here: %u '%s', dead %d, masked %d\n",
					(UnsignedInt)obj->getID(), obj->getTemplate()->getName().str(), (Int)obj->isEffectivelyDead(), (Int)obj->testStatus( OBJECT_STATUS_MASKED ) ));
			++taken;
			unRegisterObject( obj );
		}
		mod = next;
	}
	if( taken )
		DEBUG_LOG(( "PartitionManager::restoreLayoutFromSave - %d objects taken out again\n", taken ));

	std::vector< std::pair< UnsignedInt, size_t > > byStamp;
	byStamp.reserve( m_loadedLayout.size() );
	for( size_t i = 0; i < m_loadedLayout.size(); ++i )
		byStamp.push_back( std::make_pair( m_loadedLayout[ i ].stamp, i ) );
	std::sort( byStamp.begin(), byStamp.end() );

	Int missing = 0;
	for( size_t k = 0; k < byStamp.size(); ++k )
	{
		const LoadedLayoutEntry &entry = m_loadedLayout[ byStamp[ k ].second ];
		Object *obj = TheGameLogic->findObjectByID( entry.id );
		PartitionData *mod = obj ? obj->friend_getPartitionData() : NULL;
		if( mod == NULL || mod->getObject() != obj )
		{
			++missing;
			continue;
		}
		if( isInListDirtyModules( mod ) )
			removeFromDirtyModules( mod );
		if( entry.stamp != 0 )
			mod->friend_refillFromSave( &entry.pos, entry.angle, entry.stamp );
	}
	if( missing )
		DEBUG_LOG(( "PartitionManager::restoreLayoutFromSave - %d saved objects are not in the partition\n", missing ));
}

//------------------------------------------------------------------------------
void PartitionManager::finishLayoutFromSave( void )
{
	// the master list: the saved objects in the saved order, then anything else in the order it has
	std::vector< PartitionData * > ordered;
	std::set< PartitionData * > placed;
	for( size_t i = 0; i < m_loadedLayout.size(); ++i )
	{
		Object *obj = TheGameLogic->findObjectByID( m_loadedLayout[ i ].id );
		PartitionData *mod = obj ? obj->friend_getPartitionData() : NULL;
		if( mod == NULL || mod->getObject() != obj || placed.find( mod ) != placed.end() )
			continue;
		ordered.push_back( mod );
		placed.insert( mod );
	}
	Int others = 0;
	for( PartitionData *mod = m_moduleList; mod; mod = mod->getNext() )
	{
		if( placed.find( mod ) != placed.end() )
			continue;
		ordered.push_back( mod );
		if( mod->getObject() )
		{
			// 2026-12-03 (ms3b): which, for the load fidelity work - an object the save did not have in the
			// partition is one the match had taken out of the world
			const Object *obj = mod->getObject();
			const Object *holder = obj->getContainedBy();
			if( others < 12 )
				DEBUG_LOG(( "PartitionManager::finishLayoutFromSave - in the partition, not in the save: %u '%s' (player %d), "
					"held by %u '%s'%s, destroyed %d, dead %d, masked %d, ghost %d\n",
					(UnsignedInt)obj->getID(), obj->getTemplate()->getName().str(),
					obj->getControllingPlayer() ? obj->getControllingPlayer()->getPlayerIndex() : -1,
					holder ? (UnsignedInt)holder->getID() : 0u, holder ? holder->getTemplate()->getName().str() : "-",
					( holder && holder->getContain() ) ? ( holder->getContain()->isEnclosingContainerFor( obj ) ? " (enclosing)" : " (open)" ) : "",
					(Int)obj->isDestroyed(), (Int)obj->isEffectivelyDead(), (Int)obj->testStatus( OBJECT_STATUS_MASKED ),
					(Int)( mod->getGhostObject() != NULL ) ));
			++others;
		}
	}
	if( others )
		DEBUG_LOG(( "PartitionManager::finishLayoutFromSave - %d objects in the partition were not in the save\n", others ));
	m_moduleList = NULL;
	for( size_t i = ordered.size(); i > 0; --i )
	{
		PartitionData *mod = ordered[ i - 1 ];
		mod->setPrev( NULL );
		mod->setNext( m_moduleList );
		if( m_moduleList )
			m_moduleList->setPrev( mod );
		m_moduleList = mod;
	}

	// the dirty list, prepended from its tail so its head comes out at the head
	for( size_t i = m_loadedDirty.size(); i > 0; --i )
	{
		Object *obj = TheGameLogic->findObjectByID( m_loadedDirty[ i - 1 ].first );
		PartitionData *mod = obj ? obj->friend_getPartitionData() : NULL;
		if( mod == NULL || mod->getObject() != obj )
			continue;
		mod->friend_restoreDirty( m_loadedDirty[ i - 1 ].second );
	}

	m_loadedLayout.clear();
	m_loadedDirty.clear();
	m_loadedLayoutPending = FALSE;
}

//------------------------------------------------------------------------------
void PartitionManager::registerObject( Object* object )
{
	// sanity
	if( object == NULL )
		return;

	// if object is already part of this system get out of here
	if( object->friend_getPartitionData() != NULL )
	{
		DEBUG_LOG(( "Object '%s' already registered with partition manager\n",
								object->getTemplate()->getName().str() ));
		return;
	}  // end if

	// allocate a new module of partition data
	PartitionData *mod = newInstance( PartitionData );

	// link the module to the list in the partition manager
	mod->setPrev( NULL );
	mod->setNext( m_moduleList );
	if( m_moduleList )
		m_moduleList->setPrev( mod );
	m_moduleList = mod;

	// add module to object
	mod->attachToObject( object );

}

//------------------------------------------------------------------------------
void PartitionManager::unRegisterObject( Object* object )
{
	// sanity
	if( object == NULL )
		return;

	// get the partition module
	PartitionData *mod = object->friend_getPartitionData();
	if( mod == NULL )
		return;

	GhostObject *ghost;

	// need to figure out if any players have a fogged memory of this object.
	// if so, we can't remove it from the shroud system just yet.
	if ((ghost=mod->getGhostObject()) != NULL && mod->wasSeenByAnyPlayers() < MAX_PLAYER_COUNT)
	{
		if (TheContactList)
			TheContactList->removeSpecificPartitionData(mod);
		object->friend_setPartitionData(NULL);
		mod->friend_setObject(NULL);
		//Tell the ghost object that its parent is dead.
		ghost->updateParentObject(NULL, mod);
		return;
	}

	// detach the module from the object
	mod->detachFromObject();

	// remove module from master list
	PartitionData *next = mod->getNext();
	PartitionData *prev = mod->getPrev();
	if( next )
		next->setPrev( prev );
	if( prev )
		prev->setNext( next );
	else
		m_moduleList = next;

	// delete module
	mod->deleteInstance();

}

//------------------------------------------------------------------------------
void PartitionManager::registerGhostObject( GhostObject* object)
{
	// sanity
	if( object == NULL )
		return;

	// if object is already part of this system get out of here
	if( object->friend_getPartitionData() != NULL )
	{
		DEBUG_LOG(( "GhostObject already registered with partition manager\n"));
		return;
	}  // end if

	// allocate a new module of partition data
	PartitionData *mod = newInstance( PartitionData );

	// link the module to the list in the partition manager
	mod->setPrev( NULL );
	mod->setNext( m_moduleList );
	if( m_moduleList )
		m_moduleList->setPrev( mod );
	m_moduleList = mod;

	// add module to object
	mod->attachToGhostObject( object);
}

//------------------------------------------------------------------------------
void PartitionManager::unRegisterGhostObject( GhostObject* object )
{
	// sanity
	if( object == NULL )
		return;

	// get the partition module
	PartitionData *mod = object->friend_getPartitionData();
	if( mod == NULL )
		return;

	// detach the module from the object
	mod->detachFromGhostObject();

	// remove module from master list
	PartitionData *next = mod->getNext();
	PartitionData *prev = mod->getPrev();
	if( next )
		next->setPrev( prev );
	if( prev )
		prev->setNext( next );
	else
		m_moduleList = next;

	// delete module
	mod->deleteInstance();
}

/** 
	Reveals the map for the given player, but does not override Shroud generation.  (Script)
*/
void PartitionManager::revealMapForPlayer( Int playerIndex )
{
	// By looking and then stopping on every cell, I clear all Passive Shroud
	// By adding a looker directly I don't hit the Ally logic of the normal look/doShroudReveal
	for (int i = 0; i < m_totalCellCount; ++i) 
	{
		m_cells[i].addLooker( playerIndex );
		m_cells[i].removeLooker( playerIndex );
	}
}

/** 
	Reveals the map for the given player, AND permanently disables all Shroud generation (Observer Mode).
	*/
void PartitionManager::revealMapForPlayerPermanently( Int playerIndex )
{
	// By skipping the removeLooker, I consider myself as actively looking at everything, 
	// so Shroud generation will no longer function
	// By adding a looker directly I don't hit the Ally logic of the normal look/doShroudReveal
	for (int i = 0; i < m_totalCellCount; ++i) 
	{
		m_cells[i].addLooker( playerIndex );
	}
}

/** 
		Adds a layer of permanent blindness.  Used solely to undo the permanent reveal for debugging
	*/
void PartitionManager::undoRevealMapForPlayerPermanently( Int playerIndex )
{
	//First make sure no lingering looks will leave holes when they aren't wanted.
	processEntirePendingUndoShroudRevealQueue();

	// This will have amusing consequences if done without a preceding revealMapForPlayerPermanently.
	// Everything you own can become shrouded.
	for (int i = 0; i < m_totalCellCount; ++i) 
	{
		m_cells[i].removeLooker( playerIndex );
	}
}

/** 
	Resets the shroud for the given player with passive shroud (can re-explore).
	*/
void PartitionManager::shroudMapForPlayer( Int playerIndex )
{
	//First make sure no lingering looks will leave holes when they aren't wanted.
	processEntirePendingUndoShroudRevealQueue();

	// By pulsing a blast of shroud like this, we will set everything not actively looked at as Passive Shroud
	for (int i = 0; i < m_totalCellCount; ++i) 
	{
		m_cells[i].addShrouder( playerIndex );
		m_cells[i].removeShrouder( playerIndex );
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::refreshShroudForLocalPlayer()
{
	// This is a drawing refresh only, and so is allowed to use the Local Player, or the player a
	// watcher is looking through.
	TheDisplay->clearShroud();
	TheRadar->clearShroud();

	Int playerIndex = TheObserverCamera.getShroudPlayerIndex();
	for (int i = 0; i < m_totalCellCount; ++i)
	{
		Int x = m_cells[i].getCellX();
		Int y = m_cells[i].getCellY();
		CellShroudStatus status = m_cells[i].getShroudStatusForPlayer(playerIndex);
		TheDisplay->setShroudLevel(x, y, status);
		TheRadar->setShroudLevel(x, y, status);
		m_cells[i].invalidateShroudedStatusForAllCois(playerIndex);
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::refreshShroudDrawingOnly()
{
	TheDisplay->clearShroud();
	TheRadar->clearShroud();

	Int playerIndex = TheObserverCamera.getShroudPlayerIndex();
	for (int i = 0; i < m_totalCellCount; ++i)
	{
		Int x = m_cells[i].getCellX();
		Int y = m_cells[i].getCellY();
		CellShroudStatus status = m_cells[i].getShroudStatusForPlayer(playerIndex);
		TheDisplay->setShroudLevel(x, y, status);
		TheRadar->setShroudLevel(x, y, status);
	}
}

//-----------------------------------------------------------------------------
CellShroudStatus PartitionManager::getShroudStatusForPlayer(Int playerIndex, Int x, Int y) const
{
	LOGIC_WINDOW_READ( WINDOW_PARTITION );
	if( playerIndex < 0 )
		return CELLSHROUD_SHROUDED;// Safety.  There are no Negative players, but PlayerIndex is typedef'd to Int, not UnsignedInt

	const PartitionCell* cell = getCellAt(x, y);
	return cell ? cell->getShroudStatusForPlayer(playerIndex) : CELLSHROUD_SHROUDED;
}

//-----------------------------------------------------------------------------
CellShroudStatus PartitionManager::getShroudStatusForPlayer(Int playerIndex, const Coord3D *loc ) const
{
	Int x, y;

	ThePartitionManager->worldToCell( loc->x, loc->y, &x, &y );

	return getShroudStatusForPlayer( playerIndex, x, y );
}


//-----------------------------------------------------------------------------
ObjectShroudStatus PartitionManager::getPropShroudStatusForPlayer(Int playerIndex, const Coord3D *loc ) const
{
	Int x, y;

	ThePartitionManager->worldToCell( loc->x - m_cellSize*0.5f, loc->y - m_cellSize*0.5f, &x, &y );

	CellShroudStatus cellStat = getShroudStatusForPlayer( playerIndex, x, y );
	if (cellStat != getShroudStatusForPlayer( playerIndex, x+1, y )) {
		return OBJECTSHROUD_PARTIAL_CLEAR;
	}
	if (cellStat != getShroudStatusForPlayer( playerIndex, x+1, y+1 )) {
		return OBJECTSHROUD_PARTIAL_CLEAR;
	}
	if (cellStat != getShroudStatusForPlayer( playerIndex, x, y+1 )) {
		return OBJECTSHROUD_PARTIAL_CLEAR;
	}
	if (cellStat == CELLSHROUD_SHROUDED) {
		return OBJECTSHROUD_SHROUDED;
	}
	if (cellStat == CELLSHROUD_CLEAR) {
		return OBJECTSHROUD_CLEAR;
	}
	return OBJECTSHROUD_FOGGED;
}



#ifdef FASTER_GCO
//-----------------------------------------------------------------------------
Int PartitionManager::calcMinRadius(const ICoord2D& cur)
{
	/*
		ok, so if obj "A" is in cell (0,0), and obj "B"
		is in cell (cur.x, cur.y), calc the smallest distance they could be
		from each other, in integral multiples of cellSize. Note that
		each object can be anywhere within a given cell (not just in the center!)
		so even objects in the same cell can still be cellSize*1.414 apart,
		and objects in adjacent cells can be nearly-zero distance apart!
	*/
	Real halfCell = m_cellSize * 0.5;
	Coord3D centerPos[4] = 
	{ 
		{ -halfCell, -halfCell }, 
		{ halfCell, -halfCell }, 
		{ -halfCell, halfCell }, 
		{ halfCell, halfCell } 
	};

	Real x = cur.x * m_cellSize;
	Real y = cur.y * m_cellSize;
	Coord3D otherPos[4] = 
	{ 
		{ x - halfCell, y - halfCell }, 
		{ x + halfCell, y - halfCell }, 
		{ x - halfCell, y + halfCell }, 
		{ x + halfCell, y + halfCell } 
	};

	/*
		this is ugly and there's probably a faster way, but we only do this once per PM reset,
		so it really shouldn't matter... (I hope)
	*/

	double minDistSqr = 1e12;				// double, not real
	for (int i = 0; i < 4; ++i)
	{
		for (int j = 0; j < 4; ++j)
		{
			// double, not real
			double dx = centerPos[i].x - otherPos[j].x;
			double dy = centerPos[i].y - otherPos[j].y;
			double curDistSqr = dx*dx + dy*dy;
			if (minDistSqr > curDistSqr)
				minDistSqr = curDistSqr;
		}
	}

	// double, not real
	double dist = sqrtf(minDistSqr);
	Int minRadius = REAL_TO_INT_CEIL( dist / m_cellSize );

	return minRadius;
}
#endif

#ifdef FASTER_GCO
//-----------------------------------------------------------------------------
void PartitionManager::calcRadiusVec()
{
	Real cellSize = getCellSize();
	Int cx = getCellCountX();
	Int cy = getCellCountY();

	// double, not real
	double dx = (double)cx * (double)cellSize;
	double dy = (double)cy * (double)cellSize;
	double maxPossibleDist = sqrt(dx*dx + dy*dy);
	
	m_maxGcoRadius = REAL_TO_INT_CEIL(maxPossibleDist / cellSize);
	
	m_radiusVec.clear();
	m_radiusVec.resize(m_maxGcoRadius+1, OffsetVec());

	ICoord2D cur;
	for (cur.y = -cy+1; cur.y < cy; ++cur.y)
	{
		for (cur.x = -cx+1; cur.x < cx; ++cur.x)
		{
			/*
				m_radiusVec[curRadius] contains a list of the cells (foo) that could
				contain objects that are <= (curRadius * cellSize) distance away from cell (0,0).
			*/
			Int curRadius = calcMinRadius(cur);
			DEBUG_ASSERTCRASH(curRadius <= m_maxGcoRadius, ("expected max of %d but got %d\n",m_maxGcoRadius,curRadius));
			if (curRadius <= m_maxGcoRadius)
				m_radiusVec[curRadius].push_back(cur);
		}
	}

#if defined(_DEBUG) || defined(_INTERNAL)
	Int total = 0;
	for (Int i = 0; i <= m_maxGcoRadius; ++i)
	{
		total += m_radiusVec[i].size();
		//DEBUG_LOG(("radius %d has %d entries\n",i,m_radiusVec[i].size()));
	}
	DEBUG_ASSERTCRASH(total == (cx*2-1)*(cy*2-1),("expected %d, got %d\n",(cx*2-1)*(cy*2-1),total));
#endif

	// (G54) the same walk end to end, for the logic's helpers: ring after ring, each in its own order
	m_ringOffsets.clear();
	m_ringEnd.clear();
	m_ringEnd.reserve( m_radiusVec.size() );
	size_t walkLength = 0;
	for (size_t r = 0; r < m_radiusVec.size(); ++r)
		walkLength += m_radiusVec[r].size();
	m_ringOffsets.reserve( walkLength );
	for (size_t r = 0; r < m_radiusVec.size(); ++r)
	{
		m_ringOffsets.insert( m_ringOffsets.end(), m_radiusVec[r].begin(), m_radiusVec[r].end() );
		m_ringEnd.push_back( (Int)m_ringOffsets.size() );
	}

}
#endif

//-----------------------------------------------------------------------------
/* (G54) A big gathering search split over the game logic's own helpers (Common/LogicJobs.h), with the
	 very same answer: the same objects, with the same distances, put into the iterator in the same order.

	 The ring walk below goes out ring by ring, each ring's cells in the order m_radiusVec keeps them.  An
	 object is taken, or not, where the walk first meets one of its cells, and its done flag keeps the walk
	 from looking at it again in a later one.  Whether it is taken does not depend on which of its cells the
	 walk meets it in - the distance and the filters look only at the two objects - so the walk's answer is
	 every object that passes, in the order of the walk position of its first cell.

	 Split, the walk is cut into stretches of consecutive cells, a chunk each, and a chunk keeps its own
	 passing objects in walk order.  Two chunks can meet one object that is in more than one cell.  Each
	 claims it in the object's mark with its walk position, the earlier position winning (an atomic
	 minimum), and only the position the mark ends with keeps it: a chunk that meets an object an earlier
	 chunk already claimed does not look at it at all, and one that got there first looked at it for
	 nothing.  An object in one cell is met once and needs no claim.  The calling thread then puts the
	 chunks' objects into the iterator, chunk after chunk, which is the walk's order.

	 The whole-map walk (the master list) needs no claims: every module is in the list once.  The calling
	 thread lays the list out, the chunks take stretches of it, and their objects go into the iterator
	 chunk after chunk, the list's order.

	 The helpers run the distance (DistCalcProc) and the filters, when every filter reads and never writes
	 (PartitionFilter::isParallelSafe).  (G54b) When one may write, the helpers run the distance alone, and
	 the calling thread runs the filters on what they found, object after object in walk order, as the walk
	 would have: each object's filters in their order, after its distance, and nothing else between.  The
	 helpers write their chunk's slots and the marks, which nothing else reads.  If a chunk finds more than
	 its slots hold, nothing is put in the iterator and the caller walks the old way.  The calling thread
	 only: the logic thread, never a helper and never the render. */
//-----------------------------------------------------------------------------
namespace
{
	struct ParallelGatherHit
	{
		Object				*obj;
		PartitionData	*mod;
		Real					distSqr;
		UnsignedInt		at;			///< the walk position it was taken at
	};

	enum
	{
		PG_MAX_CHUNKS = 64,
		PG_CHUNKS = 48,							///< more chunks than helpers: a slow core takes fewer
		PG_HITS_PER_CHUNK = 4096,
		PG_MIN_RING_CELLS = 16384,	///< a ring walk at least this long is split
		PG_MIN_MODULES = 2048				///< a whole-map walk over at least this many objects is split
	};

	struct ParallelGather
	{
		PartitionManager			*pm;
		const Coord3D					*objPos;
		const Object					*objToUse;
		const Object					*self;				///< never itself
		DistCalcProc					distProc;
		Real									maxDistSqr;
		PartitionFilter				**filters;
		Bool									filterInJobs;	///< (G54b) FALSE: the helpers measure only, the calling thread filters
		PlayerMaskType				onlyPlayers;
		const ICoord2D				*offsets;			///< ring walk: the cells, from the centre
		Int										centerX;
		Int										centerY;
		UnsignedInt						tag;
		PartitionData * const	*modules;			///< whole-map walk
		Int										total;				///< cells, or modules
		Int										perChunk;
		ParallelGatherHit			*hits;				///< PG_HITS_PER_CHUNK a chunk
		Int										kept[ PG_MAX_CHUNKS ];
		Int										looked[ PG_MAX_CHUNKS ];		///< for thePartitionQueryObjects
		Bool									overflow[ PG_MAX_CHUNKS ];
	};

	std::vector< ParallelGatherHit >	theGatherHits;			///< the calling thread's, made once
	std::vector< PartitionData * >		theGatherModules;		///< the master list laid out
	UnsignedInt												theGatherTag = 0;

	Bool filtersAreParallelSafe( PartitionFilter **filters )
	{
		for( PartitionFilter **fp = filters; fp && *fp; ++fp )
			if( !(*fp)->isParallelSafe() )
				return FALSE;
		return TRUE;
	}

	/** May this search go to the helpers at all?  The logic thread only, the helpers on. */
	Bool parallelGatherAllowed( void )
	{
		return LogicThread::t_isLogicThread && !LogicJobs::isWorkerThread() && LogicJobs::isEnabled()
			&& LogicJobs::workerCount() > 0;
	}


	void gatherRingChunk( Int chunk, void *context )
	{
		ParallelGather &g = *(ParallelGather *)context;
		const Int begin = chunk * g.perChunk;
		Int end = begin + g.perChunk;
		if( end > g.total )
			end = g.total;
		ParallelGatherHit *out = &g.hits[ (size_t)chunk * PG_HITS_PER_CHUNK ];
		Int kept = 0;
		Int looked = 0;
		Bool overflow = FALSE;
		const Int PREFETCH_AHEAD = 8;
		for( Int at = begin; at < end && !overflow; ++at )
		{
			// as the walk does: ask for the cell a few places on, so its line is in when the walk gets there
			if( end - at > PREFETCH_AHEAD )
			{
				const ICoord2D &ahead = g.offsets[ at + PREFETCH_AHEAD ];
				const PartitionCell *aheadCell = g.pm->getCellWorthAWalk( g.centerX + ahead.x, g.centerY + ahead.y, g.onlyPlayers );
				if( aheadCell )
					PM_PREFETCH( aheadCell->getHotFieldsAddress() );
			}

			// (G115m) a cell with nothing for the walk is not read (the dense copies)
			const ICoord2D &offset = g.offsets[ at ];
			PartitionCell *cell = g.pm->getCellWorthAWalk( g.centerX + offset.x, g.centerY + offset.y, g.onlyPlayers );
			if( cell == NULL )
				continue;

			for( CellAndObjectIntersection *coi = cell->getFirstCoiInCell(); coi; coi = coi->getNextCoi() )
			{
				PartitionData *mod = coi->getModule();
				Object *obj = mod->getObject();
				++looked;
				if( obj == g.self || obj == NULL )
					continue;
				// where the walk's done flag would skip it: a cell of it met earlier in the walk (only something
				// in more than one cell can be met twice)
				if( mod->friend_getCoiInUseCount() > 1 && !mod->friend_claimGatherMark( g.tag, (UnsignedInt)at ) )
					continue;

				Real distSqr;
				Coord3D distVec;
				if( !(*g.distProc)( g.objPos, g.objToUse, obj->getPosition(), obj, distSqr, distVec, g.maxDistSqr ) )
					continue;
				if( g.filterInJobs && !filtersAllow( g.filters, obj ) )
					continue;

				if( kept == PG_HITS_PER_CHUNK )
				{
					overflow = TRUE;
					break;
				}
				out[ kept ].obj = obj;
				out[ kept ].mod = mod;
				out[ kept ].distSqr = distSqr;
				out[ kept ].at = (UnsignedInt)at;
				++kept;
			}
		}
		g.kept[ chunk ] = kept;
		g.looked[ chunk ] = looked;
		g.overflow[ chunk ] = overflow;
	}

	void gatherModuleChunk( Int chunk, void *context )
	{
		ParallelGather &g = *(ParallelGather *)context;
		const Int begin = chunk * g.perChunk;
		Int end = begin + g.perChunk;
		if( end > g.total )
			end = g.total;
		ParallelGatherHit *out = &g.hits[ (size_t)chunk * PG_HITS_PER_CHUNK ];
		Int kept = 0;
		Bool overflow = FALSE;
		for( Int at = begin; at < end; ++at )
		{
			PartitionData *mod = g.modules[ at ];
			Object *obj = mod->getObject();
			if( obj == g.self || obj == NULL )
				continue;

			Real distSqr;
			Coord3D distVec;
			if( !(*g.distProc)( g.objPos, g.objToUse, obj->getPosition(), obj, distSqr, distVec, g.maxDistSqr ) )
				continue;
			if( g.filterInJobs && !filtersAllow( g.filters, obj ) )
				continue;

			if( kept == PG_HITS_PER_CHUNK )
			{
				overflow = TRUE;
				break;
			}
			out[ kept ].obj = obj;
			out[ kept ].mod = mod;
			out[ kept ].distSqr = distSqr;
			out[ kept ].at = (UnsignedInt)at;
			++kept;
		}
		g.kept[ chunk ] = kept;
		g.looked[ chunk ] = 0;
		g.overflow[ chunk ] = overflow;
	}

	/** The chunks' sizes for a walk this long: about PG_CHUNKS of them, never more than PG_MAX_CHUNKS. */
	Int gatherChunkSize( Int total )
	{
		Int perChunk = ( total + PG_CHUNKS - 1 ) / PG_CHUNKS;
		if( perChunk < 1 )
			perChunk = 1;
		while( ( total + perChunk - 1 ) / perChunk > PG_MAX_CHUNKS )
			++perChunk;
		return perChunk;
	}
}

//-----------------------------------------------------------------------------
/** (G54) The ring walk of getClosestObjects' gathering form, from ring 0 to maxRadiusLimit, split over the
	* logic's helpers.  PG_SEARCHED: done.  PG_NOT_BIG and PG_BIG_OLD_WAY: nothing was put in the iterator and
	* the caller walks the old way (the second, a big walk, timed and counted as such). */
Int PartitionManager::gatherRingInParallel( const Object *obj, const Coord3D *objPos, const Object *objToUse,
	Int cellCenterX, Int cellCenterY, Int maxRadiusLimit, Real maxDistSqr, Int distCalc, PartitionFilter **filters,
	SimpleObjectIterator *iterArg, PlayerMaskType onlyPlayers )
{
#ifdef FASTER_GCO
	if( maxRadiusLimit < 0 || maxRadiusLimit >= (Int)m_ringEnd.size() )
		return PG_NOT_BIG;
	const Int total = m_ringEnd[ maxRadiusLimit ];
	if( total < PG_MIN_RING_CELLS )
		return PG_NOT_BIG;
	if( !parallelGatherAllowed() )
		return PG_BIG_OLD_WAY;
	const long long started = Clock_Ticks();

	if( theGatherHits.empty() )
		theGatherHits.resize( (size_t)PG_MAX_CHUNKS * PG_HITS_PER_CHUNK );
	if( ++theGatherTag == 0 )
		theGatherTag = 1;

	ParallelGather g;
	g.pm = this;
	g.objPos = objPos;
	g.objToUse = objToUse;
	g.self = obj;
	g.distProc = theDistCalcProcs[ distCalc ];
	g.maxDistSqr = maxDistSqr;
	g.filters = filters;
	g.filterInJobs = filtersAreParallelSafe( filters );
	g.onlyPlayers = onlyPlayers;
	g.offsets = &m_ringOffsets[ 0 ];
	g.centerX = cellCenterX;
	g.centerY = cellCenterY;
	g.tag = theGatherTag;
	g.modules = NULL;
	g.total = total;
	g.perChunk = gatherChunkSize( total );
	g.hits = &theGatherHits[ 0 ];
	const Int chunks = ( total + g.perChunk - 1 ) / g.perChunk;

	LogicJobs::parallel_for( chunks, 1, gatherRingChunk, &g );

	for( Int c = 0; c < chunks; ++c )
	{
		if( g.overflow[ c ] )
		{
			++theBigGatherOverflows;
			return PG_BIG_OLD_WAY;
		}
	}

	// the chunks in walk order, each object where its earliest cell took it (and its filters run here, in
	// that order, when the helpers could not run them)
	Int found = 0;
	for( Int c = 0; c < chunks; ++c )
	{
		thePartitionQueryObjects += g.looked[ c ];
		const ParallelGatherHit *hit = &g.hits[ (size_t)c * PG_HITS_PER_CHUNK ];
		for( Int h = 0; h < g.kept[ c ]; ++h, ++hit )
		{
			if( hit->mod->friend_getCoiInUseCount() > 1 && !hit->mod->friend_isGatherMark( g.tag, hit->at ) )
				continue;
			if( !g.filterInJobs && !filtersAllow( filters, hit->obj ) )
				continue;
			iterArg->insert( hit->obj, hit->distSqr );
			++found;
		}
	}
	if( !g.filterInJobs )
		++theBigGathersFilteredHere;
	++theBigGathersParallel;
	theBigGatherFound += (unsigned long long)found;
	theBigGatherParallelTicks += Clock_Ticks() - started;
	return PG_SEARCHED;
#else
	return PG_NOT_BIG;
#endif
}

//-----------------------------------------------------------------------------
/** (G54) The whole-map walk of getClosestObjects' gathering form (the master list), split over the logic's
	* helpers.  The same answers as gatherRingInParallel. */
Int PartitionManager::gatherWholeMapInParallel( const Object *obj, const Coord3D *objPos, const Object *objToUse,
	Real maxDistSqr, Int distCalc, PartitionFilter **filters, SimpleObjectIterator *iterArg )
{
	if( !parallelGatherAllowed() )
		return PG_NOT_BIG;
	const long long started = Clock_Ticks();

	// the list laid out, the modules the walk counts (those in cells) only
	theGatherModules.clear();
	for( PartitionData *thisMod = m_moduleList; thisMod; thisMod = thisMod->getNext() )
	{
		if( thisMod->friend_getCoiInUseCount() == 0 )
			continue;
		theGatherModules.push_back( thisMod );
	}
	const Int total = (Int)theGatherModules.size();
	if( total < PG_MIN_MODULES )
	{
		thePartitionQueryObjects += total;
		// (G54c) a small game: the walk the old way, over the list laid out (the same modules in the same order)
		for( Int at = 0; at < total; ++at )
		{
			Object *thisObj = theGatherModules[ at ]->getObject();
			if( thisObj == obj || thisObj == NULL )
				continue;
			Real thisDistSqr;
			Coord3D distVec;
			if( !(*theDistCalcProcs[ distCalc ])( objPos, objToUse, thisObj->getPosition(), thisObj, thisDistSqr, distVec, maxDistSqr ) )
				continue;
			if( !filtersAllow( filters, thisObj ) )
				continue;
			iterArg->insert( thisObj, thisDistSqr );
		}
		return PG_SEARCHED;
	}
	if( theGatherHits.empty() )
		theGatherHits.resize( (size_t)PG_MAX_CHUNKS * PG_HITS_PER_CHUNK );

	ParallelGather g;
	g.pm = this;
	g.objPos = objPos;
	g.objToUse = objToUse;
	g.self = obj;
	g.distProc = theDistCalcProcs[ distCalc ];
	g.maxDistSqr = maxDistSqr;
	g.filters = filters;
	g.filterInJobs = filtersAreParallelSafe( filters );
	g.onlyPlayers = PLAYERMASK_ALL;
	g.offsets = NULL;
	g.centerX = 0;
	g.centerY = 0;
	g.tag = 0;
	g.modules = &theGatherModules[ 0 ];
	g.total = total;
	g.perChunk = gatherChunkSize( total );
	g.hits = &theGatherHits[ 0 ];
	const Int chunks = ( total + g.perChunk - 1 ) / g.perChunk;

	LogicJobs::parallel_for( chunks, 1, gatherModuleChunk, &g );

	for( Int c = 0; c < chunks; ++c )
	{
		if( g.overflow[ c ] )
		{
			++theBigGatherOverflows;
			return PG_BIG_OLD_WAY;
		}
	}

	thePartitionQueryObjects += total;
	Int found = 0;
	for( Int c = 0; c < chunks; ++c )
	{
		const ParallelGatherHit *hit = &g.hits[ (size_t)c * PG_HITS_PER_CHUNK ];
		for( Int h = 0; h < g.kept[ c ]; ++h, ++hit )
		{
			if( !g.filterInJobs && !filtersAllow( filters, hit->obj ) )
				continue;
			iterArg->insert( hit->obj, hit->distSqr );
			++found;
		}
	}
	if( !g.filterInJobs )
		++theBigGathersFilteredHere;
	++theBigGathersParallel;
	theBigGatherFound += (unsigned long long)found;
	theBigGatherParallelTicks += Clock_Ticks() - started;
	return PG_SEARCHED;
}

//-----------------------------------------------------------------------------
/* (G134, exact) The searches for objects in range are some eight hundred a tick late in a big match, and each fetches the cells
	 and the objects round it from the far memory.  Most come back at an even pace: an idle unit looks round every second or two,
	 a guard round its post, a moving unit at those about it on every tick.  So the partition remembers each search and when it
	 came, and knows which ones the next tick will ask.  In the pause between the ticks the logic's helpers walk them - the same
	 cells in the same order, each object at its first cell, the same measure - and keep what is in range.  The tick then only
	 asks the filters of those, one by one in that order, as the walk does.
	 That is the walk's own answer as long as nothing round it has changed since.  From the pause on, every object whose place,
	 size, cells or player changes is noted (Partition_noteMoved), and a search with one of them in its reach walks itself, as
	 does one nobody foresaw.  When the units begin to move the notes run over, and nothing is taken from then on.
	 In a replay profile "36:0" turns it off; "36:1" walks every taken one again and logs where the two differ. */
Bool ThePartitionMoveLogOn = FALSE;

namespace
{
	struct QueryMemo						///< a search that was asked: by whom, what, when; and the answer made ahead
	{
		PlayerMaskType	players;
		ObjectID				asker;			///< INVALID_ID: an empty place
		Real						maxDist;
		Coord3D					pos;				///< where it was asked, or where the asker stood for the answer
		Real						radius;			///< the asker's bounding circle for the answer; 0 for a search round a place
		UnsignedInt			lastFrame;	///< when it was asked last
		UnsignedInt			dueFrame;		///< when it is looked for next; 0: it is not
		UnsignedInt			answerFrame;	///< the tick the answer is for; 0: none
		Int							first, count;
		UnsignedByte		room;
		UnsignedByte		dc;
		Bool						byPlace;		///< round pos, not round the asker
		Bool						late;				///< (G140) asked after the units have moved
	};
	struct QueryHit
	{
		Object	*obj;
		Real		distSqr;
	};
	struct QueryMet							///< one of a thread's table of the objects a walk has met
	{
		const PartitionData	*who;
		UnsignedInt					turn;
	};
	struct QueryRoom						///< a thread's own
	{
		std::vector< QueryHit >	hits;
		std::vector< QueryMet >	met;		///< a power of two, open addressing
		UnsignedInt							turn;
		char										apart[ 64 ];
		QueryRoom() : turn( 0 ) { }
	};
	// (G146) 32,768 places, two for each search: with 8,192 of one each, the four thousand of a big match threw each other out
	enum { QUERY_MEMOS = 32768, QUERY_CALENDAR = 128, QUERY_ROOMS = 16, QUERY_MAX_RINGS = 24, MOVE_NOTES = 512 };

	std::vector< QueryMemo >	theQueryMemos;
	std::vector< Int >				theQueryCalendar[ QUERY_CALENDAR ];		///< the memos looked for, by frame
	std::vector< Int >				theQueriesDue;
	std::vector< Int >				theQueriesDueLate;										///< (G140) those of the tick that come after the units have moved
	QueryRoom									theQueryRooms[ QUERY_ROOMS ];
	const Object							*theQueryAsker = NULL;
	struct MoveNotes
	{
		Int count;
		Real x[ MOVE_NOTES ], y[ MOVE_NOTES ], r[ MOVE_NOTES ];
	}													theMoveNotes;
	UnsignedInt theQueryStatAsked = 0, theQueryStatAhead = 0, theQueryStatTaken = 0, theQueryStatMoved = 0, theQueryStatElsewhere = 0,
							theQueryStatNotes = 0, theQueryStatOver = 0, theQueryStatTicks = 0, theQueryStatHits = 0;		///< logging only
	UnsignedInt theQueryStatChecked = 0, theQueryStatWrong = 0, theQueryStatLate = 0;
	/// (G146) logging only: the ones not taken: never asked before (and what they put out was still in use), asked once, came sooner
	/// or later than last time, came when nothing was taken any more, asked without an asker or by another measure
	UnsignedInt theQueryStatNew = 0, theQueryStatThrownOut = 0, theQueryStatOnce = 0, theQueryStatSooner = 0, theQueryStatLater = 0,
							theQueryStatShut = 0, theQueryStatNobody = 0;

	Int queryAheadMode( void )
	{
		static Int s_mode = -1;
		if( s_mode < 0 )
		{
			std::vector< UnsignedInt > values;
			s_mode = 2;
			if( GameLogic_autoTestCode( 36, &values ) && !values.empty() )
				s_mode = (Int)values.back();		// 0 off, 1 checked
		}
		return s_mode;
	}

	inline Bool queryMeets( QueryRoom &room, const PartitionData *who, Int &metCount )
	{
		if( (size_t)( metCount + 1 ) * 2 > room.met.size() )
		{
			const QueryMet none = { NULL, 0 };
			std::vector< QueryMet > old;
			old.swap( room.met );
			room.met.assign( old.empty() ? (size_t)512 : old.size() * 2, none );
			const size_t mask = room.met.size() - 1;
			for( size_t i = 0; i < old.size(); ++i )
			{
				if( old[ i ].who == NULL || old[ i ].turn != room.turn )
					continue;
				size_t at = ( ( (size_t)old[ i ].who >> 4 ) * (size_t)0x9E3779B1u >> 7 ) & mask;
				while( room.met[ at ].who != NULL )
					at = ( at + 1 ) & mask;
				room.met[ at ] = old[ i ];
			}
		}
		const size_t mask = room.met.size() - 1;
		size_t at = ( ( (size_t)who >> 4 ) * (size_t)0x9E3779B1u >> 7 ) & mask;
		while( room.met[ at ].who != NULL && room.met[ at ].turn == room.turn )
		{
			if( room.met[ at ].who == who )
				return FALSE;
			at = ( at + 1 ) & mask;
		}
		room.met[ at ].who = who;
		room.met[ at ].turn = room.turn;
		++metCount;
		return TRUE;
	}
}

//-----------------------------------------------------------------------------
/* (G209) Whom a walk over the cells has met already - an object lies in several - was marked on the objects themselves, by the
	 number of the walk: right for one walk at a time.  The helpers' looks round (G169, G171, rules generation 50) are as many walks at
	 a time as there are helpers, and each marked over the others' marks: now and then somebody was met twice, or not at all, and a
	 tank steered by a hair differently each time the same match was played.  A walk made in a job of the helpers keeps a table of
	 its thread's own, and a walk within a walk another. */
namespace
{
	enum { WALK_ROOMS = 3 };
	struct WalkRoom
	{
		QueryRoom		room;
		Bool				busy;
		WalkRoom() : busy( FALSE ) { }
	};
	WalkRoom theWalkRooms[ QUERY_ROOMS ][ WALK_ROOMS ];

	class WalkMarks
	{
	public:
		WalkMarks( void ) : m_mine( NULL ), m_flag( 0 ), m_met( 0 )
		{
			if( !LogicJobs::isInJob() )
			{
				m_flag = ++s_gcoIterFlag;
				return;
			}
			WalkRoom *rooms = theWalkRooms[ LogicJobs::threadSlot() ];
			for( Int i = 0; i < WALK_ROOMS && m_mine == NULL; ++i )
				if( !rooms[ i ].busy )
					m_mine = &rooms[ i ];
			if( m_mine == NULL )
			{
				DEBUG_CRASH(( "WalkMarks - a walk within a walk within a walk within a walk\n" ));
				m_mine = &rooms[ WALK_ROOMS - 1 ];
			}
			m_mine->busy = TRUE;
			QueryRoom &room = m_mine->room;
			if( ++room.turn == 0 )
			{
				const QueryMet none = { NULL, 0 };
				room.met.assign( room.met.size(), none );
				room.turn = 1;
			}
		}
		~WalkMarks()
		{
			if( m_mine != NULL )
				m_mine->busy = FALSE;
		}
		/// TRUE the first time the walk meets it
		inline Bool meets( PartitionData *who )
		{
			if( m_mine != NULL )
				return queryMeets( m_mine->room, who, m_met );
			if( who->friend_getDoneFlag() == m_flag )
				return FALSE;
			who->friend_setDoneFlag( m_flag );
			return TRUE;
		}
	private:
		WalkRoom	*m_mine;		///< NULL: the marks on the objects
		Int				m_flag;
		Int				m_met;
	};
}

//-----------------------------------------------------------------------------
PartitionManager::QueryAsker::QueryAsker( const Object *asker )
{
	theQueryAsker = asker;
}
PartitionManager::QueryAsker::~QueryAsker()
{
	theQueryAsker = NULL;
}

static thread_local Bool t_walksItself = FALSE;
PartitionManager::WalksItself::WalksItself( void )
{
	t_walksItself = TRUE;
}
PartitionManager::WalksItself::~WalksItself()
{
	t_walksItself = FALSE;
}

//-----------------------------------------------------------------------------
void Partition_noteMoved( const Object *obj, const Coord3D *oldPos )
{
	if( theMoveNotes.count + 2 > MOVE_NOTES )
	{
		ThePartitionMoveLogOn = FALSE;
		theAnswersGood = FALSE;
		++theQueryStatOver;
		return;
	}
	const Real r = obj->getGeometryInfo().getBoundingCircleRadius();
	const Coord3D *pos = obj->getPosition();
	Int n = theMoveNotes.count;
	theMoveNotes.x[ n ] = pos->x;
	theMoveNotes.y[ n ] = pos->y;
	theMoveNotes.r[ n++ ] = r;
	if( oldPos != NULL )
	{
		theMoveNotes.x[ n ] = oldPos->x;
		theMoveNotes.y[ n ] = oldPos->y;
		theMoveNotes.r[ n++ ] = r;
	}
	theMoveNotes.count = n;
}

//-----------------------------------------------------------------------------
void PartitionManager::forgetQueriesAhead( void )
{
	ThePartitionMoveLogOn = FALSE;
	theAnswersGood = FALSE;
	const QueryMemo none = { 0 };
	theQueryMemos.assign( QUERY_MEMOS, none );
	for( Int i = 0; i < QUERY_CALENDAR; ++i )
		theQueryCalendar[ i ].clear();
	theQueriesDue.clear();
	theQueriesDueLate.clear();
	theAskingLate = FALSE;
	theQueryAsker = NULL;
}

//-----------------------------------------------------------------------------
/// one of the next tick's searches, on a helper: getClosestObjects' own walk with an iterator, up to the filters
void PartitionManager::answerQueryJob( Int index, void *context )
{
	PartitionManager *pm = (PartitionManager *)context;
	QueryMemo &memo = theQueryMemos[ theQueriesDue[ index ] ];
	const Object *obj = NULL;
	if( !memo.byPlace )
	{
		obj = TheGameLogic->findObjectByID( memo.asker );
		if( obj == NULL || obj->friend_getConstPartitionData() == NULL )
			return;
		memo.pos = *obj->getPosition();
		memo.radius = obj->getGeometryInfo().getBoundingCircleRadius();
	}
	else
		memo.radius = 0.0f;
	const Coord3D *objPos = &memo.pos;

	Int cellCenterX, cellCenterY;
	pm->worldToCell( objPos->x, objPos->y, &cellCenterX, &cellCenterY );
	Int maxRadius = pm->m_maxGcoRadius;
	if( memo.maxDist < HUGE_DIST )
		maxRadius = minInt( pm->m_maxGcoRadius, pm->worldToCellDist( memo.maxDist ) );
	if( maxRadius > QUERY_MAX_RINGS || maxRadius >= pm->m_maxGcoRadius )
		return;		// a big one goes to the helpers when it comes

	const Int slot = LogicJobs::threadSlot();
	QueryRoom &room = theQueryRooms[ slot ];
	memo.room = (UnsignedByte)slot;
	memo.first = (Int)room.hits.size();
	if( ++room.turn == 0 )
	{
		const QueryMet none = { NULL, 0 };
		room.met.assign( room.met.size(), none );
		room.turn = 1;
	}
	Int metCount = 0;
	DistCalcProc distProc = theDistCalcProcs[ memo.dc ];
	const Real maxDistSqr = memo.maxDist * memo.maxDist;
	const Int PREFETCH_AHEAD = 8;
	for( Int ring = 0; ring <= maxRadius; ++ring )
	{
		const OffsetVec &offsets = pm->m_radiusVec[ ring ];
		for( OffsetVec::const_iterator it = offsets.begin(); it != offsets.end(); ++it )
		{
			if( offsets.end() - it > PREFETCH_AHEAD )
			{
				const ICoord2D &ahead = *( it + PREFETCH_AHEAD );
				const PartitionCell *aheadCell = pm->getCellWorthAWalk( cellCenterX + ahead.x, cellCenterY + ahead.y, memo.players );
				if( aheadCell )
					PM_PREFETCH( aheadCell->getHotFieldsAddress() );
			}
			PartitionCell *cell = pm->getCellWorthAWalk( cellCenterX + it->x, cellCenterY + it->y, memo.players );
			if( cell == NULL )
				continue;
			for( CellAndObjectIntersection *coi = cell->getFirstCoiInCell(); coi; coi = coi->getNextCoi() )
			{
				PartitionData *mod = coi->getModule();
				Object *thisObj = mod->getObject();
				if( thisObj == obj || thisObj == NULL || !queryMeets( room, mod, metCount ) )
					continue;
				QueryHit hit;
				Coord3D distVec;
				if( !(*distProc)( objPos, obj, thisObj->getPosition(), thisObj, hit.distSqr, distVec, maxDistSqr ) )
					continue;
				hit.obj = thisObj;
				room.hits.push_back( hit );
			}
		}
	}
	memo.count = (Int)room.hits.size() - memo.first;
	memo.answerFrame = TheGameLogic->getFrame();
}

//-----------------------------------------------------------------------------
/// in the pause: the searches the next tick is to ask, on the logic's helpers
void PartitionManager::answerQueriesAhead( void )
{
	ThePartitionMoveLogOn = FALSE;
	theAnswersGood = FALSE;
	theAskingLate = FALSE;
	theQueriesDueLate.clear();
	if( queryAheadMode() == 0 || m_cells == NULL || m_cellsFromSave || theQueryMemos.empty() || !LogicJobs::isEnabled() || LogicJobs::workerCount() <= 0 )
		return;
	const UnsignedInt next = TheGameLogic->getFrame();
	std::vector< Int > &due = theQueryCalendar[ next % QUERY_CALENDAR ];
	theQueriesDue.clear();
	for( size_t i = 0; i < due.size(); ++i )
	{
		QueryMemo &memo = theQueryMemos[ due[ i ] ];
		if( memo.asker == INVALID_ID || memo.dueFrame != next )
			continue;		// another search has its place, or it came again since
		memo.dueFrame = 0;		// once
		if( memo.late )
			theQueriesDueLate.push_back( due[ i ] );
		else
			theQueriesDue.push_back( due[ i ] );
	}
	due.clear();
	for( Int r = 0; r < QUERY_ROOMS; ++r )
		theQueryRooms[ r ].hits.clear();
	theMoveNotes.count = 0;
	if( theQueriesDue.empty() )
		return;
	LogicJobs::parallel_for( (Int)theQueriesDue.size(), 4, answerQueryJob, this );
	theQueryStatAhead += (UnsignedInt)theQueriesDue.size();
	theAnswersGood = TRUE;
	ThePartitionMoveLogOn = TRUE;
}

//-----------------------------------------------------------------------------
/** (G139) every unit is about to move (GameLogic::runPhysicsOnHelpers) */
void PartitionManager::endQueriesAhead( void )
{
	ThePartitionMoveLogOn = FALSE;
	theAnswersGood = FALSE;
}

//-----------------------------------------------------------------------------
/** (G140, exact) The units have moved (GameLogic::nextScheduled, at the end of the physics phase): what the pause worked out is
	* spent, and the searches that come after - the detectors', the point defences', the hordes' - are walked by the helpers now,
	* the units where they stand.  Few things move from here on, and they are noted as before. */
void PartitionManager::answerQueriesLate( void )
{
	endQueriesAhead();
	theAskingLate = TRUE;
	enum { LATE_QUERIES_MIN = 8 };		// fewer are not worth a fork
	if( (Int)theQueriesDueLate.size() < LATE_QUERIES_MIN || m_cells == NULL || m_cellsFromSave )
		return;
	for( Int r = 0; r < QUERY_ROOMS; ++r )
		theQueryRooms[ r ].hits.clear();
	theMoveNotes.count = 0;
	theQueriesDue.swap( theQueriesDueLate );
	theQueriesDueLate.clear();
	LogicJobs::parallel_for( (Int)theQueriesDue.size(), 4, answerQueryJob, this );
	theQueryStatLate += (UnsignedInt)theQueriesDue.size();
	theAnswersGood = TRUE;
	ThePartitionMoveLogOn = TRUE;
}

//-----------------------------------------------------------------------------
/** A gathering search as the tick asks it: remembered for the next time, and answered from the pause when that will do.
	* TRUE: iterArg holds what the walk would have put there, in its order. */
Bool PartitionManager::takeQueryAhead( const Object *obj, const Coord3D *objPos, Real maxDist, Int dc, PartitionFilter **filters,
	SimpleObjectIterator *iterArg, PlayerMaskType onlyPlayers )
{
	const Object *asker = obj ? obj : theQueryAsker;
	if( asker == NULL || ( dc != FROM_CENTER_2D && dc != FROM_BOUNDINGSPHERE_2D ) || theQueryMemos.empty() )
	{
		++theQueryStatNobody;
		return FALSE;
	}
	const UnsignedInt now = TheGameLogic->getFrame();
	const ObjectID id = asker->getID();
	const Bool byPlace = obj == NULL;
	union { Real real; UnsignedInt bits; } dist;
	dist.real = maxDist;
	const UnsignedInt hash = ( (UnsignedInt)id * 2654435761u ) ^ ( dist.bits * 40503u ) ^ ( ( (UnsignedInt)dc * 2 + byPlace ) * 97u );
	Int index = (Int)( ( hash ^ ( hash >> 15 ) ) & ( QUERY_MEMOS - 1 ) );
	{
		// one of its two places, or the one that has been idle longer
		const QueryMemo &first = theQueryMemos[ index ], &second = theQueryMemos[ index ^ 1 ];
		if( !( first.asker == id && first.maxDist == maxDist && first.players == onlyPlayers && first.dc == (UnsignedByte)dc && first.byPlace == byPlace )
				&& ( ( second.asker == id && second.maxDist == maxDist && second.players == onlyPlayers && second.dc == (UnsignedByte)dc && second.byPlace == byPlace )
					|| second.lastFrame < first.lastFrame ) )
			index ^= 1;
	}
	QueryMemo &memo = theQueryMemos[ index ];
	++theQueryStatAsked;

	Bool taken = FALSE;
	if( memo.asker == id && memo.maxDist == maxDist && memo.players == onlyPlayers && memo.dc == (UnsignedByte)dc && memo.byPlace == byPlace )
	{
		if( memo.answerFrame != now )
		{
			if( memo.dueFrame == 0 )
				++( memo.lastFrame + QUERY_CALENDAR > now ? theQueryStatOnce : theQueryStatLater );
			else
				++( memo.dueFrame > now ? theQueryStatSooner : theQueryStatLater );
		}
		else if( !theAnswersGood )
			++theQueryStatShut;
		if( memo.answerFrame == now && theAnswersGood )
		{
			// where it was asked from, and whether anything within its reach has changed since the walk
			Bool good = memo.pos.x == objPos->x && memo.pos.y == objPos->y && memo.pos.z == objPos->z
				&& ( byPlace || memo.radius == obj->getGeometryInfo().getBoundingCircleRadius() );
			if( !good )
				++theQueryStatElsewhere;
			else
			{
				const Real reach = maxDist + ( dc == FROM_BOUNDINGSPHERE_2D ? memo.radius : 0.0f ) + 1.0f;
				const Int notes = theMoveNotes.count;
				for( Int n = 0; n < notes; ++n )
				{
					const Real dx = theMoveNotes.x[ n ] - objPos->x;
					const Real dy = theMoveNotes.y[ n ] - objPos->y;
					const Real r = reach + theMoveNotes.r[ n ];
					if( dx * dx + dy * dy <= r * r )
					{
						good = FALSE;
						break;
					}
				}
				if( !good )
					++theQueryStatMoved;
			}
			if( good )
			{
				const std::vector< QueryHit > &hits = theQueryRooms[ memo.room ].hits;
				for( Int h = memo.first, end = memo.first + memo.count; h < end; ++h )
				{
					if( h + 4 < end )
						hits[ h + 4 ].obj->prefetchForUpdate();
					if( filtersAllow( filters, hits[ h ].obj ) )
						iterArg->insert( hits[ h ].obj, hits[ h ].distSqr );
				}
				thePartitionQueryObjects += memo.count;
				theQueryStatHits += (UnsignedInt)memo.count;
				++theQueryStatTaken;
				taken = TRUE;
			}
		}
		if( memo.lastFrame != now )
		{
			// it came back: at the same pace once more
			const UnsignedInt pace = now - memo.lastFrame;
			if( memo.lastFrame != 0 && pace < QUERY_CALENDAR )
			{
				memo.dueFrame = now + pace;
				// (G485) A list is for one frame.  Where nobody looks ahead (a small match, no helpers) nobody empties it either, and
				// it grew the whole match long: 130 MB an hour with a hundred players
				static UnsignedInt s_for[ QUERY_CALENDAR ] = { 0 };
				const UnsignedInt place = memo.dueFrame % QUERY_CALENDAR;
				if( s_for[ place ] != memo.dueFrame )
				{
					s_for[ place ] = memo.dueFrame;
					theQueryCalendar[ place ].clear();
				}
				theQueryCalendar[ place ].push_back( index );
			}
			memo.lastFrame = now;
			memo.late = theAskingLate;
		}
		memo.pos = *objPos;
	}
	else
	{
		++theQueryStatNew;
		if( memo.asker != INVALID_ID && memo.lastFrame + 60 > now )
			++theQueryStatThrownOut;
		memo.asker = id;
		memo.maxDist = maxDist;
		memo.players = onlyPlayers;
		memo.dc = (UnsignedByte)dc;
		memo.byPlace = byPlace;
		memo.late = theAskingLate;
		memo.pos = *objPos;
		memo.lastFrame = now;
		memo.dueFrame = 0;
		memo.answerFrame = 0;
	}
	return taken;
}

//-----------------------------------------------------------------------------
/// (G134) logging only: every 900 frames, what the pause foresaw and the tick took
static void logQueriesAhead( void )
{
#ifdef DEBUG_LOGGING
	static UnsignedInt s_lastLine = 0;
	const UnsignedInt now = TheGameLogic->getFrame();
	theQueryStatNotes += (UnsignedInt)theMoveNotes.count;
	++theQueryStatTicks;
	if( now < s_lastLine )
		s_lastLine = 0;
	if( now < s_lastLine + 900 )
		return;
	s_lastLine = now;
	const UnsignedInt t = theQueryStatTicks;
	DEBUG_LOG(( "QUERIES AHEAD frame %u: a tick %u gathers asked, %u walked in the pause, %u after the units moved, %u taken (%u objects in range), %u with something moved in reach, %u asked from elsewhere; %u places noted, over in %u of %u ticks\n",
		now, theQueryStatAsked / t, theQueryStatAhead / t, theQueryStatLate / t, theQueryStatTaken / t, theQueryStatHits / t, theQueryStatMoved / t,
		theQueryStatElsewhere / t, theQueryStatNotes / t, theQueryStatOver, t ));
	DEBUG_LOG(( "QUERIES AHEAD NOT TAKEN frame %u: a tick %u new (%u of them put out one in use), %u asked once before, %u sooner than last time, %u later, %u when nothing was taken any more; besides %u asked by nobody or by another measure\n",
		now, theQueryStatNew / t, theQueryStatThrownOut / t, theQueryStatOnce / t, theQueryStatSooner / t, theQueryStatLater / t, theQueryStatShut / t,
		theQueryStatNobody / t ));
	theQueryStatNew = theQueryStatThrownOut = theQueryStatOnce = theQueryStatSooner = theQueryStatLater = theQueryStatShut = theQueryStatNobody = 0;
	if( theQueryStatChecked > 0 )
		DEBUG_LOG(( "QUERIES AHEAD CHECK frame %u: %u taken ones walked again, %u differed\n", now, theQueryStatChecked, theQueryStatWrong ));
	theQueryStatAsked = theQueryStatAhead = theQueryStatTaken = theQueryStatMoved = theQueryStatElsewhere = theQueryStatNotes = 0;
	theQueryStatOver = theQueryStatTicks = theQueryStatHits = theQueryStatLate = 0;
#endif
}

//-----------------------------------------------------------------------------
//DECLARE_PERF_TIMER(getClosestObjects)
Object *PartitionManager::getClosestObjects(
	const Object *obj, 
	const Coord3D *pos, 
	Real maxDist, 
	DistanceCalculationType dc, 
	PartitionFilter **filters, 
	SimpleObjectIterator *iterArg,	// if nonnull, append ALL satisfactory objects to the iterator (not just the single closest)
	Real *closestDistArg,
	Coord3D *closestVecArg,
	PlayerMaskType onlyPlayers
)
{
	// (G150) the looks for targets between two ticks search here on the logic thread: whoever else asks meanwhile waits for them
	if( !LogicThread::t_isLogicThread && !LogicJobs::isWorkerThread() )
		LogicThread::finishWritesBetweenTicks();

	//USE_PERF_TIMER(getClosestObjects)
	// theIterFlag and each module's done flag below are shared by every scan; one from the render
	// beside a tick lets the tick's own scan skip an object, so a different target and a desync
	LOGIC_WINDOW_READ( WINDOW_PARTITION_ITERATE );
	GcoCallerProbe gcoCaller( iterArg != NULL, thePartitionQueryObjects );		// (G115l) diagnostics, "43:1" only

#ifdef DUMP_PERF_STATS
	if (TheGameLogic->getFrame() != s_gcoPerfFrame)
	{
		s_gcoPerfFrame = TheGameLogic->getFrame();
		s_countInClosestObjectsThisFrame = 0;
		s_timeInClosestObjectsThisFrame = 0;
	}
	++s_countInClosestObjects;
	++s_countInClosestObjectsThisFrame;

	Int64 startTime64;
	GetPrecisionTimer(&startTime64);
#endif
	
#ifdef _DEBUG
	static Int theEntrancyCount = 0;
	DEBUG_ASSERTCRASH(theEntrancyCount == 0, ("sorry, this routine is not reentrant"));
	++theEntrancyCount;
#endif

	DEBUG_ASSERTCRASH((obj==NULL) != (pos == NULL), ("either obj or pos must be null"));

	DistCalcProc distProc = theDistCalcProcs[dc];

	const Coord3D *objPos;
	const Object *objToUse;
	if (pos) 
	{
		objPos = pos;
		objToUse = NULL;
	}
	else
	{
		objPos = obj->getPosition();
		objToUse = obj;
	}
	/* This is the single most expensive function in an eight-player match - 9.6% of the whole game
		 in a sampling profile - and nothing said whether that was a few enormous queries or a great
		 many small ones. Two counters, read by the slow-frame log, which is the difference between
		 knowing and guessing. */
	++thePartitionQueries;
	// the gathering form is the dear one: it keeps every survivor, sorted, in a pooled iterator
	if (iterArg)
		++thePartitionGathers;

	Int cellCenterX, cellCenterY;
	worldToCell(objPos->x, objPos->y, &cellCenterX, &cellCenterY);

	Object* closestObj = NULL;
	Real closestDistSqr = maxDist * maxDist;	// if it's not closer than this, we shouldn't consider it anyway...
	Coord3D closestVec;

#ifdef FASTER_GCO

	// (G134, exact) a gathering search that was foreseen in the pause has its objects ready
	static Bool s_checkingAhead = FALSE;
	if (iterArg != NULL && queryAheadMode() != 0 && !s_checkingAhead && LogicThread::t_isLogicThread && !LogicJobs::isWorkerThread() && !t_walksItself
		&& (TheGameLogic->isInGameLogicUpdate() || TheGameLogic->isLookingForTargets())
		&& takeQueryAhead(obj, objPos, maxDist, (Int)dc, filters, iterArg, onlyPlayers))
	{
		if (queryAheadMode() == 1)
		{
			// "36:1": the walk as well, held against it
			s_checkingAhead = TRUE;
			SimpleObjectIterator *again = newInstance(SimpleObjectIterator);
			MemoryPoolObjectHolder holdAgain(again);
			getClosestObjects(obj, pos, maxDist, dc, filters, again, NULL, NULL, onlyPlayers);
			s_checkingAhead = FALSE;
			Real d1 = 0.0f, d2 = 0.0f;
			Object *o1 = iterArg->firstWithNumeric(&d1), *o2 = again->firstWithNumeric(&d2);
			Int at = 0;
			while (o1 != NULL && o1 == o2 && d1 == d2)
			{
				o1 = iterArg->nextWithNumeric(&d1);
				o2 = again->nextWithNumeric(&d2);
				++at;
			}
			++theQueryStatChecked;
			if ((o1 != NULL || o2 != NULL) && ++theQueryStatWrong <= 200)
			{
				DEBUG_LOG(("QUERY AHEAD DIFFERS frame %u: asker %u, range %.1f, dc %d, players %llX: entry %d is %u %.3f ahead, %u %.3f walked\n",
					TheGameLogic->getFrame(), obj ? (UnsignedInt)obj->getID() : 0u, maxDist, (Int)dc, (unsigned long long)PlayerMaskLowBits( onlyPlayers ), at,
					o1 ? (UnsignedInt)o1->getID() : 0u, d1, o2 ? (UnsignedInt)o2->getID() : 0u, d2));
			}
		}
		gcoCaller.finish(thePartitionQueryObjects);
		return NULL;
	}

	Int maxRadius = m_maxGcoRadius;
	if (maxDist < HUGE_DIST)
	{
		// don't go outwards any farther than necessary.
		maxRadius = minInt(m_maxGcoRadius, worldToCellDist(maxDist));
	}
#if defined(INTENSE_DEBUG)
	/*
		Note, if you ever enable this code, be forewarned that it can give
		you "false positives" for objects that are located just off the map... (srj)
	*/
	Int maxRadiusLimit = maxRadius + 3;
	if (maxRadiusLimit > m_maxGcoRadius) maxRadiusLimit = m_maxGcoRadius;
#else
	Int maxRadiusLimit = maxRadius;
#endif

	Bool foundAny = false;

	// (G93) one count for this walk and walkRingsNearToFar's, so neither ever meets a flag the other left; (G209) or its thread's table
	WalkMarks marks;

	/* A gathering query keeps everything in range in whatever order it finds it, and the caller sorts
		 afterwards. When the range covers the whole map the ring walk below still steps through every
		 cell offset either side of the centre, four times the map's cells and most of them off it: a
		 hunting unit's whole-map search spent 15-33ms there to find 3,600 objects. The master module
		 list holds exactly the objects that sit in cells, so walking it gathers the same set. */
	/* (G54) A big gathering walk goes to the logic's helpers when its filters allow (gatherRingInParallel,
		 gatherWholeMapInParallel: the same objects in the same order); a big one walked the old way is timed. */
	long long bigOldWayStarted = 0;
	if (iterArg && maxRadius >= m_maxGcoRadius)
	{
		const Int parallel = gatherWholeMapInParallel(obj, objPos, objToUse, closestDistSqr, (Int)dc, filters, iterArg);
		if (parallel == PG_BIG_OLD_WAY)
			bigOldWayStarted = Clock_Ticks();
		if (parallel != PG_SEARCHED)
		{
			for (PartitionData *thisMod = m_moduleList; thisMod; thisMod = thisMod->getNext())
			{
				if (thisMod->friend_getCoiInUseCount() == 0)
					continue;

				Object *thisObj = thisMod->getObject();
				++thePartitionQueryObjects;
				if (thisObj == obj || thisObj == NULL)
					continue;

				Real thisDistSqr;
				Coord3D distVec;
				if (!(*distProc)(objPos, objToUse, thisObj->getPosition(), thisObj, thisDistSqr, distVec, closestDistSqr))
					continue;

				if (!filtersAllow(filters, thisObj))
					continue;

				iterArg->insert(thisObj, thisDistSqr);
			}
		}
		maxRadiusLimit = -1;	// nothing left for the ring walk to find
	}

	/* Every offset past the on-map cell farthest from the centre lands off the map, where getCellAt
		 returns NULL, yet a REALLY_FAR search that found nothing stepped through all of them. A ring's
		 radius never shrinks as the offset grows on either axis, so the farthest corner cell bounds
		 every on-map one. Its radius is at least its longer side less one, so a nearer limit, which is
		 every small search, skips the lookup. */
	ICoord2D farthestOnMap;
	farthestOnMap.x = maxInt(cellCenterX, m_cellCountX - 1 - cellCenterX);
	farthestOnMap.y = maxInt(cellCenterY, m_cellCountY - 1 - cellCenterY);
	if (maxRadiusLimit >= maxInt(farthestOnMap.x, farthestOnMap.y))
		maxRadiusLimit = minInt(maxRadiusLimit, calcMinRadius(farthestOnMap));

	/*
		m_radiusVec[curRadius] contains a list of the cells (foo) that could
		contain objects that are <= (curRadius * cellSize) distance away from cell (0,0).
	*/
	/* The cells of a ring lie scattered through a grid of cells some 300 bytes apiece, so nearly every
		 one is a cache miss, and the empty-or-not test on each keeps the processor from running ahead to
		 the next. So each step asks for the cell a few places further on, and its line is in by the time
		 the walk gets there. The walk itself, its order and what it finds are unchanged. */
	if (iterArg && maxRadiusLimit >= 0)
	{
		const Int parallel = gatherRingInParallel(obj, objPos, objToUse, cellCenterX, cellCenterY, maxRadiusLimit,
			closestDistSqr, (Int)dc, filters, iterArg, onlyPlayers);
		if (parallel == PG_SEARCHED)
			maxRadiusLimit = -1;	// the helpers walked it
		else if (parallel == PG_BIG_OLD_WAY)
			bigOldWayStarted = Clock_Ticks();
	}

	const Int GCO_PREFETCH_AHEAD = 8;
	reportGcoWalk();		// (G115l) diagnostics
	Int *gw = theGcoWalk[ iterArg ? 1 : 0 ];
	if (maxRadiusLimit >= 0)
	{
		++gw[ GW_WALKS ];
		gw[ GW_RADIUS ] += maxRadiusLimit;
	}
  for (Int curRadius = 0; curRadius <= maxRadiusLimit; ++curRadius)
  {
    const OffsetVec& offsets = m_radiusVec[curRadius];
		if (offsets.empty())
			continue;
    for (OffsetVec::const_iterator it = offsets.begin(); it != offsets.end(); ++it)
		{
			if (offsets.end() - it > GCO_PREFETCH_AHEAD)
			{
				const ICoord2D& ahead = *(it + GCO_PREFETCH_AHEAD);
				const PartitionCell *aheadCell = getCellWorthAWalk(cellCenterX + ahead.x, cellCenterY + ahead.y, onlyPlayers);
				if (aheadCell)
					PM_PREFETCH(aheadCell->getHotFieldsAddress());
			}

			++gw[ GW_CELLS ];
			/* An idle guard asks this for enemies only, and most cells around it hold its own base
				 or nothing; every Object there would fail the filters anyway, so the answer is the same.
				 (G115m) Off the map, nothing of those players, or nothing at all: told by the dense copies
				 without reading the cell, the cells the walk then reads the ones it read before that held
				 anything for it, in the same order. */
			PartitionCell* thisCell = getCellWorthAWalk(cellCenterX + it->x, cellCenterY + it->y, onlyPlayers);
			if (thisCell == NULL)
			{
				++gw[ GW_MASKED ];
				continue;
			}

			for (CellAndObjectIntersection *thisCoi = thisCell->getFirstCoiInCell(); thisCoi; thisCoi = thisCoi->getNextCoi())
			{
				PartitionData *thisMod = thisCoi->getModule();
				Object *thisObj = thisMod->getObject();
				++thePartitionQueryObjects;
				++gw[ GW_COIS ];

				// never compare against ourself.
				if (thisObj == obj || thisObj == NULL)
					continue;

				// since an object can exist in multiple COIs, we use this to avoid processing
				// the same one more than once.
				if (!marks.meets(thisMod))
				{
					++gw[ GW_DUP ];
					continue;
				}
			
				Real thisDistSqr;
				Coord3D distVec;
				if (!(*distProc)(objPos, objToUse, thisObj->getPosition(), thisObj, thisDistSqr, distVec, closestDistSqr))
				{
					++gw[ GW_FAR ];
					continue;
				}

				if (!filtersAllow(filters, thisObj))
				{
					++gw[ GW_FILTERED ];
					continue;
				}
				++gw[ GW_TAKEN ];

				// ok, this is within the range, and the filters allow it.
				// add it to the iter, if we have one....
				if (iterArg)
				{
					iterArg->insert(thisObj, thisDistSqr);
				}
				else
				{
					// hey, this is the new closest object! cool.
					// (note that we can't break out now 'cuz we have to finish examining the
					// rest of curRadius)
					closestObj = thisObj;
					closestDistSqr = thisDistSqr;
					closestVec = distVec;

					if (!foundAny)
					{
						// if not adding to iterArg, we want to stop once we have the closest object. 
						maxRadiusLimit = curRadius;
					}
					foundAny = true;
				}

			} // next coi
		}	// next cell in this radius
  } // next radius

	if (bigOldWayStarted != 0)
	{
		++theBigGathersSequential;
		theBigGatherSequentialTicks += Clock_Ticks() - bigOldWayStarted;
	}

#else // not FASTER_GCO

	CellOutwardIterator iter(this, cellCenterX, cellCenterY);
	if (maxDist < HUGE_DIST)
	{
		// don't go outwards any farther than necessary.
		Int max = worldToCellDist(maxDist) + 1;
		// default value for "max" is largest possible, based on map size, so we should
		// never make it any larger than that
		if (max < iter.getMaxRadius())
			iter.setMaxRadius(max);
	}

	Bool foundAny = false;

	static Int theIterFlag = 1;	// nonzero, thanks
	++theIterFlag;

	PartitionCell *thisCell;
	while ((thisCell = iter.nextNonEmpty()) != NULL)
	{
		CellAndObjectIntersection *nextCoi;
		for (CellAndObjectIntersection *thisCoi = thisCell->getFirstCoiInCell(); thisCoi; thisCoi = nextCoi)
		{
			nextCoi = thisCoi->getNextCoi();
		
			PartitionData *thisMod = thisCoi->getModule();

			Object *thisObj = thisMod->getObject();

			// never compare against ourself.
			if (thisObj == obj) 
				continue;

			if (thisMod->friend_getDoneFlag() == theIterFlag)
				continue;

			thisMod->friend_setDoneFlag(theIterFlag);
		
			// hmm, ok, calc the distance.
			Real thisDistSqr;
			Coord3D distVec;
			if (!(*distProc)(objPos, objToUse, thisObj->getPosition(), thisObj, &thisDistSqr, &distVec, closestDistSqr))
				continue;

			// check the filters now
			if (!filtersAllow(filters, thisObj))
				continue;

			// ok, guess this is a winner!
			if (iterArg)
			{
				iterArg->insert(thisObj, thisDistSqr);
			}
			else
			{
				closestObj = thisObj;
				closestDistSqr = thisDistSqr;
				closestVec = distVec;

				if (!foundAny)
				{
					// if not adding to iterArg, we want to stop once we have the closest object. 
					// since all objects in this radius (and the next radius, due to slop) might
					// be slightly closer, we still have to check all of them. so set the termination
					// radius to be our-current-radius-plus-1. (if we ARE adding to the iterArg, we skip
					// this, cuz we want to go all the way out to the original max we specified as an arg.)
					iter.setMaxRadius(iter.getCurCellRadius() + 2);
				}
				foundAny = true;
			}
		}
	}
	
#endif  // not FASTER_GCO

	if (closestVecArg)
	{
		*closestVecArg = closestVec;
	}
	if (closestDistArg)
	{
		*closestDistArg = (Real)sqrtf(closestDistSqr);
	}

#ifdef _DEBUG
	--theEntrancyCount;
#endif
#ifdef DUMP_PERF_STATS
	Int64 endTime64;
	GetPrecisionTimer(&endTime64);
	Int64 delta = (endTime64 - startTime64);
	s_timeInClosestObjects += delta;
	s_timeInClosestObjectsThisFrame += delta;
#endif

	gcoCaller.finish( thePartitionQueryObjects );		// (G115l)
	return closestObj;	// might be null...
}


//-----------------------------------------------------------------------------
Object *PartitionManager::getClosestObject(
	const Object *obj, 
	Real maxDist, 
	DistanceCalculationType dc, 
	PartitionFilter **filters, 
	Real *closestDist,
	Coord3D *closestDistVec,
	PlayerMaskType onlyPlayers
)
{
	return getClosestObjects(obj, NULL, maxDist, dc, filters, NULL, closestDist, closestDistVec, onlyPlayers);
}

//-----------------------------------------------------------------------------
Object *PartitionManager::getClosestObject(
	const Coord3D *pos, 
	Real maxDist, 
	DistanceCalculationType dc, 
	PartitionFilter **filters, 
	Real *closestDist,
	Coord3D *closestDistVec,
	PlayerMaskType onlyPlayers
)
{
	return getClosestObjects(NULL, pos, maxDist, dc, filters, NULL, closestDist, closestDistVec, onlyPlayers);
}

//-----------------------------------------------------------------------------
/* (G113f, rules generation 24) The nearest object of each of several templates from one spot, with the same other
	 filters, in one walk instead of one walk each.  The walk is getClosestObjects' own (FASTER_GCO, no gathering): the
	 same rings, the same cells in the same order, the same objects in each cell, each object taken at its first cell.
	 Each template keeps what its own walk keeps - its nearest so far, that distance as the bar the next must pass, and
	 the ring its first find stopped its walk at - so each answer is the one getClosestObject gives for that template.
	 The walk ends when every template's walk would have.  A script moving a team towards the nearest of a list of
	 types (TEAM_MOVE_TOWARDS_NEAREST_OBJECT_TYPE, 'Tech Buildings': six templates, in an area as big as the map) walked
	 the whole map six times a call, 11-16 ms (one big match). */
void PartitionManager::getClosestObjectOfEachTemplate(
	const Coord3D *pos,
	Real maxDist,
	DistanceCalculationType dc,
	const ThingTemplate *const *templates,
	Int count,
	PartitionFilter **otherFilters,
	Object **closest,
	Real *closestDist
)
{
	LOGIC_WINDOW_READ( WINDOW_PARTITION_ITERATE );

	if (count > CLOSEST_EACH_MAX)
		count = CLOSEST_EACH_MAX;
	DistCalcProc distProc = theDistCalcProcs[dc];
	++thePartitionQueries;

	Int cellCenterX, cellCenterY;
	worldToCell(pos->x, pos->y, &cellCenterX, &cellCenterY);

	Real closestDistSqr[ CLOSEST_EACH_MAX ];
	Int limitOf[ CLOSEST_EACH_MAX ];
	Bool foundAny[ CLOSEST_EACH_MAX ];

	Int maxRadius = m_maxGcoRadius;
	if (maxDist < HUGE_DIST)
		maxRadius = minInt(m_maxGcoRadius, worldToCellDist(maxDist));
	Int maxRadiusLimit = maxRadius;

	WalkMarks marks;		// (G209)

	ICoord2D farthestOnMap;
	farthestOnMap.x = maxInt(cellCenterX, m_cellCountX - 1 - cellCenterX);
	farthestOnMap.y = maxInt(cellCenterY, m_cellCountY - 1 - cellCenterY);
	if (maxRadiusLimit >= maxInt(farthestOnMap.x, farthestOnMap.y))
		maxRadiusLimit = minInt(maxRadiusLimit, calcMinRadius(farthestOnMap));

	for (Int t = 0; t < count; ++t)
	{
		closest[ t ] = NULL;
		closestDistSqr[ t ] = maxDist * maxDist;
		limitOf[ t ] = maxRadiusLimit;
		foundAny[ t ] = false;
	}
	Int walkLimit = count > 0 ? maxRadiusLimit : -1;

	const Int GCO_PREFETCH_AHEAD = 8;
	for (Int curRadius = 0; curRadius <= walkLimit; ++curRadius)
	{
		const OffsetVec& offsets = m_radiusVec[curRadius];
		if (!offsets.empty())
		{
			for (OffsetVec::const_iterator it = offsets.begin(); it != offsets.end(); ++it)
			{
				if (offsets.end() - it > GCO_PREFETCH_AHEAD)
				{
					const ICoord2D& ahead = *(it + GCO_PREFETCH_AHEAD);
					const PartitionCell *aheadCell = getCellWorthAWalk(cellCenterX + ahead.x, cellCenterY + ahead.y, PLAYERMASK_ALL);
					if (aheadCell)
						PM_PREFETCH(aheadCell->getHotFieldsAddress());
				}

				// (G115m) an empty cell is not read (the dense copies)
				PartitionCell* thisCell = getCellWorthAWalk(cellCenterX + it->x, cellCenterY + it->y, PLAYERMASK_ALL);
				if (thisCell == NULL)
					continue;

				for (CellAndObjectIntersection *thisCoi = thisCell->getFirstCoiInCell(); thisCoi; thisCoi = thisCoi->getNextCoi())
				{
					PartitionData *thisMod = thisCoi->getModule();
					Object *thisObj = thisMod->getObject();
					++thePartitionQueryObjects;

					if (thisObj == NULL)
						continue;

					if (!marks.meets(thisMod))
						continue;

					for (Int t = 0; t < count; ++t)
					{
						if (curRadius > limitOf[ t ])
							continue;

						Real thisDistSqr;
						Coord3D distVec;
						if (!(*distProc)(pos, NULL, thisObj->getPosition(), thisObj, thisDistSqr, distVec, closestDistSqr[ t ]))
							continue;

						// PartitionFilterThing( templates[ t ], TRUE ), then the rest, as each template's own walk asks them
						if (!templates[ t ]->isEquivalentTo(thisObj->getTemplate()))
							continue;
						if (!filtersAllow(otherFilters, thisObj))
							continue;

						closest[ t ] = thisObj;
						closestDistSqr[ t ] = thisDistSqr;
						if (!foundAny[ t ])
							limitOf[ t ] = curRadius;
						foundAny[ t ] = true;
					}
				}
			}
		}

		// the walk goes on while any template's own walk would
		walkLimit = -1;
		for (Int t = 0; t < count; ++t)
			walkLimit = maxInt(walkLimit, limitOf[ t ]);
	}

	for (Int t = 0; t < count; ++t)
		closestDist[ t ] = (Real)sqrtf(closestDistSqr[ t ]);
}

//-----------------------------------------------------------------------------
void PartitionManager::getVectorTo(const Object *obj, const Object *otherObj, DistanceCalculationType dc, Coord3D& vec)
{
	DistCalcProc distProc = theDistCalcProcs[dc];
	Real distSqr;
	(*distProc)(obj->getPosition(), obj, otherObj->getPosition(), otherObj, distSqr, vec, HUGE_DIST_SQR);
}

//-----------------------------------------------------------------------------
void PartitionManager::getVectorTo(const Object *obj, const Coord3D *pos, DistanceCalculationType dc, Coord3D& vec)
{
	DistCalcProc distProc = theDistCalcProcs[dc];
	Real distSqr;
	(*distProc)(obj->getPosition(), obj, pos, NULL, distSqr, vec, HUGE_DIST_SQR);
}

//-----------------------------------------------------------------------------
Real PartitionManager::getDistanceSquared(const Object *obj, const Object *otherObj, DistanceCalculationType dc, Coord3D *vec)
{
	DistCalcProc distProc = theDistCalcProcs[dc];
	Real thisDistSqr;
	Coord3D thisVec;
	(*distProc)(obj->getPosition(), obj, otherObj->getPosition(), otherObj, thisDistSqr, thisVec, HUGE_DIST_SQR);
	if (vec)
		*vec = thisVec;
	return thisDistSqr;
}

//-----------------------------------------------------------------------------
Real PartitionManager::getDistanceSquared(const Object *obj, const Coord3D *pos, DistanceCalculationType dc, Coord3D *vec)
{
	DistCalcProc distProc = theDistCalcProcs[dc];
	Real thisDistSqr;
	Coord3D thisVec;
	(*distProc)(obj->getPosition(), obj, pos, NULL, thisDistSqr, thisVec, HUGE_DIST_SQR);
	if (vec)
		*vec = thisVec;
	return thisDistSqr;
}

//-----------------------------------------------------------------------------
// Gets the distance if obj were at goalPos.  Used to calculate attack position paths.
Real PartitionManager::getGoalDistanceSquared(const Object *obj, const Coord3D *goalPos, const Object *otherObj, DistanceCalculationType dc, Coord3D *vec)
{
	DistCalcProc distProc = theDistCalcProcs[dc];
	Real thisDistSqr;
	Coord3D thisVec;
	(*distProc)(goalPos, obj, otherObj->getPosition(), otherObj, thisDistSqr, thisVec, HUGE_DIST_SQR);
	if (vec)
		*vec = thisVec;
	return thisDistSqr;
}

//-----------------------------------------------------------------------------
// Gets the distance if obj were at goalPos.  Used to calculate attack position paths.
Real PartitionManager::getGoalDistanceSquared(const Object *obj, const Coord3D *goalPos, const Coord3D *otherPos, DistanceCalculationType dc, Coord3D *vec)
{
	DistCalcProc distProc = theDistCalcProcs[dc];
	Real thisDistSqr;
	Coord3D thisVec;
	(*distProc)(goalPos, obj, otherPos, NULL, thisDistSqr, thisVec, HUGE_DIST_SQR);
	if (vec)
		*vec = thisVec;
	return thisDistSqr;
}

//-----------------------------------------------------------------------------
Real PartitionManager::getRelativeAngle2D( const Object *obj, const Object *otherObj )
{
	return getRelativeAngle2D(obj, otherObj->getPosition());
}

//-----------------------------------------------------------------------------
Real PartitionManager::getRelativeAngle2D( const Object *obj, const Coord3D *pos )
{
	Coord3D v;
	
	// compute vector to given position
	Coord3D objPos = *obj->getPosition();
	v.x = pos->x - objPos.x;
	v.y = pos->y - objPos.y;
	v.z = 0.0f;

	Real dist = (Real)sqrtf(sqr(v.x) + sqr(v.y));

	// normalize
	if (dist == 0.0f)
		return 0.0f;


	const Coord3D *dir = obj->getUnitDirectionVector2D();

	Real distInv = 1.0f / dist;
	v.x *= distInv;
	v.y *= distInv;
	v.z *= distInv;

	// dot of two unit vectors is cos of angle
	Real c = dir->x*v.x + dir->y*v.y; // + dir->z*v.z;

	// bound it in case of numerical error
	if (c < -1.0)
		c = -1.0;
	else if (c > 1.0)
		c = 1.0;

	Real value = (Real)ACos( c );

	// Determine sign by checking Z component of dir cross v
	// Note this is assumes 2D, and is identical to dotting the perpendicular of v with dir
	Real perpZ = dir->x * v.y - dir->y * v.x;
	if (perpZ < 0.0f)
		value = -value;

	// note: to make this 3D, 'dir' and 'v' can be normalized and dotted just as they are
	// to test sign, compute N = dir X v, then P = N x dir, then S = P . v, where sign of
	// S is sign of angle - MSB

	return value;
}

//-----------------------------------------------------------------------------
/* (G93, 2026-12-19: a 64-player Hotstepper at 30 steps ran 36 ms a tick late in the match, a tenth of it the
	 hunting units' searches) A hunter looks over the whole map once a second for the enemy its team's priorities
	 rate best, and the gathering search behind it kept every enemy on the map - 3,700 of them - for the pick to
	 go through.  The pick's rating falls with distance, so once the walk has met an enemy rated high enough,
	 nothing further out can beat it, and the walk can stop there.  Only a bound tells it so: a cell left unwalked
	 is at least (ring - 1) cells away, and an object it holds stands within its fill's reach of that cell, no
	 further than the widest object's from where its cells were filled - and no further from that than anything has
	 moved since (m_rwFrameDrift, m_rwCreepDrift).  The objects the walk does meet, it meets in the gathering's
	 order, with the gathering's distances and filters; the visitor decides. */
//-----------------------------------------------------------------------------
Int PartitionManager::walkRingsNearToFar( const Object *obj, Real maxDist, DistanceCalculationType dc, PartitionFilter **filters,
	PlayerMaskType onlyPlayers, RingWalkVisitor &visitor, Int giveUpAfterRings )
{
#ifdef FASTER_GCO
	LOGIC_WINDOW_READ( WINDOW_PARTITION_ITERATE );
	if( obj == NULL || ( dc != FROM_CENTER_2D && dc != FROM_BOUNDINGSPHERE_2D ) )
		return RW_NOT_RINGS;		// the bound is for flat distances

	Int maxRadius = m_maxGcoRadius;
	if (maxDist < HUGE_DIST)
		maxRadius = minInt(m_maxGcoRadius, worldToCellDist(maxDist));
	if (maxRadius >= m_maxGcoRadius)
		return RW_NOT_RINGS;		// a gathering this wide walks the master list, in its own order

	++thePartitionQueries;
	++thePartitionGathers;

	DistCalcProc distProc = theDistCalcProcs[dc];
	const Coord3D *objPos = obj->getPosition();
	const Real maxDistSqr = maxDist * maxDist;

	Int cellCenterX, cellCenterY;
	worldToCell(objPos->x, objPos->y, &cellCenterX, &cellCenterY);

	Int maxRadiusLimit = maxRadius;
	ICoord2D farthestOnMap;
	farthestOnMap.x = maxInt(cellCenterX, m_cellCountX - 1 - cellCenterX);
	farthestOnMap.y = maxInt(cellCenterY, m_cellCountY - 1 - cellCenterY);
	if (maxRadiusLimit >= maxInt(farthestOnMap.x, farthestOnMap.y))
		maxRadiusLimit = minInt(maxRadiusLimit, calcMinRadius(farthestOnMap));

	if( !m_rwDriftKnown )
		rwMeasureAll();
	// a point of an unmet object's cell to its fill: the fill's reach (a small or a box fill's cells reach its
	// bounding square, the widest at sqrt 2 radii), then the fill to where it stands, then the two radii the
	// distance takes off, and two units for the rounding
	const Real drift = max( m_rwFrameDrift, m_rwCreepDrift );
	Real widest = m_rwMaxRadius;
	if( onlyPlayers != PLAYERMASK_ALL )
	{
		// only these players' objects can be in the cells the walk does not pass over
		widest = 0.0f;
		for( Int i = 0; i < MAX_PLAYER_COUNT; ++i )
		{
			if( ( onlyPlayers & ( (PlayerMaskType)1 << i ) ) != 0 && m_rwMaxRadiusOfPlayer[ i ] > widest )
				widest = m_rwMaxRadiusOfPlayer[ i ];
		}
	}
	const Real reach = 2.4143f * widest + drift + obj->getGeometryInfo().getBoundingCircleRadius() + 2.0f;

	WalkMarks marks;		// (G209)

	for (Int curRadius = 0; curRadius <= maxRadiusLimit; ++curRadius)
	{
		if (curRadius >= 1)
		{
			const Real nothingUnmetNearer = (Real)(curRadius - 1) * m_cellSize - reach;
			if (nothingUnmetNearer > 0.0f && visitor.canStop(nothingUnmetNearer))
				return RW_STOPPED;
		}
		if (curRadius > giveUpAfterRings)
			return RW_GAVE_UP;

		const OffsetVec& offsets = m_radiusVec[curRadius];
		for (OffsetVec::const_iterator it = offsets.begin(); it != offsets.end(); ++it)
		{
			// (G115m) a cell with nothing for the walk is not read (the dense copies)
			PartitionCell* thisCell = getCellWorthAWalk(cellCenterX + it->x, cellCenterY + it->y, onlyPlayers);
			if (thisCell == NULL)
				continue;

			for (CellAndObjectIntersection *thisCoi = thisCell->getFirstCoiInCell(); thisCoi; thisCoi = thisCoi->getNextCoi())
			{
				PartitionData *thisMod = thisCoi->getModule();
				Object *thisObj = thisMod->getObject();
				++thePartitionQueryObjects;

				if (thisObj == obj || thisObj == NULL)
					continue;
				if (!marks.meets(thisMod))
					continue;

				Real thisDistSqr;
				Coord3D distVec;
				if (!(*distProc)(objPos, obj, thisObj->getPosition(), thisObj, thisDistSqr, distVec, maxDistSqr))
					continue;
				if (!filtersAllow(filters, thisObj))
					continue;
				visitor.visit(thisObj, thisDistSqr);
			}
		}
	}
	return RW_WALKED;
#else
	return RW_NOT_RINGS;
#endif
}

//-----------------------------------------------------------------------------
void PartitionManager::noteMoveDrift( Real drift, Bool refills )
{
	if( refills )
	{
		if( drift > m_rwFrameDrift )
			m_rwFrameDrift = drift;
	}
	else if( drift > m_rwCreepDrift )
		m_rwCreepDrift = drift;
}

//-----------------------------------------------------------------------------
void PartitionManager::noteFill( Real boundingRadius, Real drift, Int playerIndex )
{
	noteRadiusOfPlayer( boundingRadius, playerIndex );
	if( drift > m_rwCreepDrift )
		m_rwCreepDrift = drift;
}

//-----------------------------------------------------------------------------
void PartitionManager::noteRadiusOfPlayer( Real boundingRadius, Int playerIndex )
{
	if( boundingRadius > m_rwMaxRadius )
		m_rwMaxRadius = boundingRadius;
	if( playerIndex >= 0 && playerIndex < MAX_PLAYER_COUNT && boundingRadius > m_rwMaxRadiusOfPlayer[ playerIndex ] )
		m_rwMaxRadiusOfPlayer[ playerIndex ] = boundingRadius;
}

//-----------------------------------------------------------------------------
/** (G93) after a reset or a load: every object's width and its distance from its fill, once */
void PartitionManager::rwMeasureAll( void )
{
	for( PartitionData *mod = m_moduleList; mod; mod = mod->getNext() )
	{
		const Object *o = mod->getObject();
		if( o == NULL || mod->friend_getFillStamp() == 0 )
			continue;
		const Real r = o->getGeometryInfo().getBoundingCircleRadius();
		const Player *owner = o->getControllingPlayer();
		noteRadiusOfPlayer( r, owner ? owner->getPlayerIndex() : -1 );
		noteRadiusOfPlayer( r, mod->friend_getCountedPlayer() );
		const Coord3D *fill = mod->friend_getFillPos();
		const Real dx = o->getPosition()->x - fill->x;
		const Real dy = o->getPosition()->y - fill->y;
		const Real d = sqrtf( dx * dx + dy * dy );
		if( d > m_rwCreepDrift )
			m_rwCreepDrift = d;
	}
	m_rwDriftKnown = TRUE;
}

//-----------------------------------------------------------------------------
SimpleObjectIterator *PartitionManager::iterateObjectsInRange(
	const Object *obj,
	Real maxDist,
	DistanceCalculationType dc,
	PartitionFilter **filters,
	IterOrderType order,
	PlayerMaskType onlyPlayers
)
{
	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);

	getClosestObjects(obj, NULL, maxDist, dc, filters, iter, NULL, NULL, onlyPlayers);

	iter->sort(order);
	iterHolder.release();
	return iter;
}

//-----------------------------------------------------------------------------
SimpleObjectIterator *PartitionManager::iterateObjectsInRange(
	const Coord3D *pos, 
	Real maxDist, 
	DistanceCalculationType dc, 
	PartitionFilter **filters,
	IterOrderType order,
	PlayerMaskType onlyPlayers
)
{
	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);

	getClosestObjects(NULL, pos, maxDist, dc, filters, iter, NULL, NULL, onlyPlayers);

	iter->sort(order);
	iterHolder.release();
	return iter;
}

//-----------------------------------------------------------------------------
SimpleObjectIterator* PartitionManager::iteratePotentialCollisions(
	const Coord3D* pos, 
	const GeometryInfo& geom,
	Real angle,
	Bool use2D
)
{	
	Real maxDist = geom.getBoundingSphereRadius();
	maxDist *= 1.1f;	// just a little slop

	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);

	PartitionFilterWouldCollide filter(*pos, geom, angle, true);
	PartitionFilter *filters[] = { &filter, NULL };

	getClosestObjects(NULL, pos, maxDist, use2D ? FROM_BOUNDINGSPHERE_2D : FROM_BOUNDINGSPHERE_3D, filters, iter, NULL, NULL);

	iterHolder.release();
	return iter;
}

//-----------------------------------------------------------------------------
/** (G87i) iteratePotentialCollisions' own two tests for one object: its distance, as getClosestObjects measures it for a
	* position (FROM_BOUNDINGSPHERE_3D unless use2D, against the geometry's bounding sphere and a tenth more), then the
	* PartitionFilterWouldCollide it is asked with.  The same arithmetic in the same order, so the same answer. */
Bool PartitionManager::wouldBeAmongPotentialCollisions( const Coord3D *pos, const GeometryInfo &geom, Real angle, Object *obj,
	Bool use2D ) const
{
	if( obj == NULL || pos == NULL )
		return FALSE;
	Real maxDist = geom.getBoundingSphereRadius();
	maxDist *= 1.1f;	// just a little slop - as iteratePotentialCollisions
	const Real maxDistSqr = maxDist * maxDist;
	DistCalcProc distProc = theDistCalcProcs[ use2D ? FROM_BOUNDINGSPHERE_2D : FROM_BOUNDINGSPHERE_3D ];
	Real distSqr;
	Coord3D distVec;
	if( !(*distProc)( pos, NULL, obj->getPosition(), obj, distSqr, distVec, maxDistSqr ) )
		return FALSE;
	PartitionFilterWouldCollide filter( *pos, geom, angle, true );
	return filter.allow( obj );
}

//-----------------------------------------------------------------------------
Bool PartitionManager::isColliding( const Object *a, const Object *b ) const
{
	//Make sure we have objects
  if( !a || !b )
	{
    return false;
	}

	//Get both object's partition data
  const PartitionData* ad = a->friend_getConstPartitionData();
  const PartitionData* bd = b->friend_getConstPartitionData();

	//Make sure we got it
  if( !ad || !bd )
	{
    return false;
	}

	//See if the partition data collides.
	return ad->friend_collidesWith( bd, NULL );
}

//-----------------------------------------------------------------------------
SimpleObjectIterator *PartitionManager::iterateAllObjects(PartitionFilter **filters)
{
	MemoryPoolObjectHolder iterHolder;
	SimpleObjectIterator *iter = newInstance(SimpleObjectIterator);
	iterHolder.hold(iter);

	// no distance constraints; we're gonna have to process 'em all anyway,
	// so go thru in the fastest way we know how.
	PartitionData *mod, *nextMod;
	for( mod = m_moduleList; mod; mod = nextMod )
	{
		nextMod = mod->getNext();
		Object *obj = mod->getObject();
		if (obj && filtersAllow(filters, obj))
		{
			iter->insert( obj );
		}
	}

	iterHolder.release();
	return iter;
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Bool PartitionManager::tryPosition( const Coord3D *center,
																		Real dist,
																		Real angle,
																		const FindPositionOptions *options,
																		Coord3D *result )
{

	// compute the spot on the terrain we've picked
	Coord3D pos;
	pos.x = dist * Cos( angle ) + center->x;
	pos.y = dist * Sin( angle ) + center->y;

	PathfindLayerEnum layer = LAYER_GROUND;
	if ((options->flags & FPF_USE_HIGHEST_LAYER) != 0)
	{
		pos.z = 99999.0f;
		layer = TheTerrainLogic->getHighestLayerForDestination(&pos);
		pos.z = TheTerrainLogic->getLayerHeight(pos.x, pos.y, layer);
		// ensure we are slightly above the bridge, to account for fudge & sloppy art
		if (layer != LAYER_GROUND)
			pos.z += 1.0f;
	}
	else
	{
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
	}

	if (fabs(pos.z - center->z) > options->maxZDelta)
		return FALSE;

	//
	// we don't usually find positions on cliffs.
	// someday, add bit options for this, like for water.
	//
	if (TheTerrainLogic->isCliffCell(pos.x, pos.y) && layer == LAYER_GROUND)
		return FALSE;

	//
	// srj sez:
	// we don't usually find positions on impassable areas.
	// someday, add bit options for this, like for water.
	//
	{
		Int cellX = REAL_TO_INT_FLOOR(pos.x / PATHFIND_CELL_SIZE);
		Int cellY = REAL_TO_INT_FLOOR(pos.y / PATHFIND_CELL_SIZE);
		PathfindCell* cell = TheAI->pathfinder()->getCell(layer, cellX, cellY);
		if (!cell || cell->getType() == PathfindCell::CELL_IMPASSABLE)
		{
			return FALSE;
		}
		if( BitTest(options->flags, FPF_CLEAR_CELLS_ONLY) && cell->getType() != PathfindCell::CELL_CLEAR )
			return FALSE;

	}

	//
	// we don't usually find positions in the water unless we explicitly say that's OK,
	// or if the option is set we can only pick position underwater
	//
	if( BitTest( options->flags, FPF_IGNORE_WATER ) == FALSE )
	{
		Bool isUnderwater = TheTerrainLogic->isUnderwater( pos.x, pos.y );

		//
		// if we want water spots only and this is underwater it's no good, otherwise we want
		// the default behavior where underwater spots are invalid
		//
		if( BitTest( options->flags, FPF_WATER_ONLY ) && (isUnderwater == FALSE || layer != LAYER_GROUND) )
			return FALSE;
		else if( isUnderwater == TRUE && layer == LAYER_GROUND )
			return FALSE;

	}  // end if

	// object checks
	if( BitTest( options->flags, FPF_IGNORE_ALL_OBJECTS ) == FALSE )
	{

		//
		// iterate the potential collisions at this location using a 
		// very small sphere geometry around the point
		//
		GeometryInfo geometry( GEOMETRY_SPHERE, TRUE, 5.0f, 5.0f, 5.0f );
		ObjectIterator *iter = ThePartitionManager->iteratePotentialCollisions( &pos, geometry, angle, true );
		MemoryPoolObjectHolder hold( iter );
//	Bool overlap = FALSE;

		for( Object *them = iter->first(); them; them = iter->next() )
		{

			// if this is the ignore object, ignore it
			if( them == options->ignoreObject )
				continue;  // continue in the object iterator for loop

			// relationship checks
			if( options->relationshipObject )
			{

				// if this is an ally/neutral unit and we ignore those, do so
				if( BitTest( options->flags, FPF_IGNORE_ALLY_OR_NEUTRAL_UNITS ) == TRUE &&
						options->relationshipObject->getRelationship( them ) != ENEMIES &&
						(them->isKindOf( KINDOF_INFANTRY ) || them->isKindOf( KINDOF_VEHICLE )) )
					continue;

				// if this is an ally/neutral structure and we ignore those, do so
				if( BitTest( options->flags, FPF_IGNORE_ALLY_OR_NEUTRAL_STRUCTURES ) == TRUE &&
						options->relationshipObject->getRelationship( them ) != ENEMIES &&
						them->isKindOf( KINDOF_STRUCTURE ) )
					continue;

				// if this is an enemy unit and we ignore those, do so
				if( BitTest( options->flags, FPF_IGNORE_ENEMY_UNITS ) == TRUE &&
						options->relationshipObject->getRelationship( them ) == ENEMIES &&
						(them->isKindOf( KINDOF_INFANTRY ) || them->isKindOf( KINDOF_VEHICLE )) )
					continue;

				// if this is an enemy structure and we ignore those, do so
				if( BitTest( options->flags, FPF_IGNORE_ENEMY_STRUCTURES ) == TRUE &&
						options->relationshipObject->getRelationship( them ) == ENEMIES &&
						them->isKindOf( KINDOF_STRUCTURE ) )
					continue;

				// A friendly mine is no obstacle: nothing walks around it and it never goes off under us.
				// Its geometry is the 30-unit trigger circle, though, so a supply center with the mine
				// upgrade ringed itself with rejected spots and sent its trucks to dock beyond them.
				if( them->isKindOf( KINDOF_MINE ) &&
						options->relationshipObject->getRelationship( them ) == ALLIES )
					continue;

			}  // end if, relationship checks

			//
			// if we have a source that must path to the destination we will ignore that too
			// NOTE: If needed, we can reorganize the meaning of this method to be
			// more explicit on when to pay attention to any 'source' objects and when not too
			// but for now we're keeping the API very simple for the kinds of queries
			// that we're likely to do for an RTS (CBD)
			//
			if( them == options->sourceToPathToDest )
				continue;  // continue in the object iterator for loop

			// oops, we have overlapped something
			REPLAY_TRACE(( "try (%.2f,%.2f) obj %u", pos.x, pos.y, (UnsignedInt)them->getID() ));	// (2026-12-02)
			return FALSE;

		}  // end for, them

	}  // end if

	//
	// finally ... if sourceToPathDest is valid ... the source object must be able to
	// find a path the the position we have selected.  We want to do this last because
	// a pathfind can sometimes be an relatively expensive operation
	//
	if( options->sourceToPathToDest )
	{
		const AIUpdateInterface *ai = options->sourceToPathToDest->getAIUpdateInterface();

		// check for path existence
		if( ai && TheAI->pathfinder()->clientSafeQuickDoesPathExist( ai->getLocomotorSet(),
																									options->sourceToPathToDest->getPosition(),
																									&pos ) == FALSE )
		{
				REPLAY_TRACE(( "try (%.2f,%.2f) nopath", pos.x, pos.y ));	// (2026-12-02)
				return FALSE;
		}

	}  // end if

	// save result and return TRUE for position found
	REPLAY_TRACE(( "try (%.2f,%.2f) ok", pos.x, pos.y ));	// (2026-12-02)
	*result = pos;
	return TRUE;

}  // end tryPosition

//
// the following determines how fast we expand our concentric ring search for the
// find position methods
//
static Real ringSpacing = 5.0f;

//-------------------------------------------------------------------------------------------------
/** This method will attempt to find a legal postion from the center position specified,
	* at least minRadis away from it, but no more than maxRadius away.
	*
	* Return TRUE if position is found and that position is returned in 'result'
	* return FALSE no legal position exists or invalid params 
	*/
//-------------------------------------------------------------------------------------------------
Bool PartitionManager::findPositionAround( const Coord3D *center, 
																					 const FindPositionOptions *options, 
																					 Coord3D *result )
{

	// sanity
	if( center == NULL || result == NULL || options == NULL )
		return FALSE;

	Region3D extent;
	TheTerrainLogic->getMaximumPathfindExtent(&extent);
	// If the goal is off the map, it is a scripted setup, so just
	// use the center.
	if (!extent.isInRegionNoZ(center)) {
		*result = *center;
		return true;
	}
	// sanity, FPF_IGNORE_WATER and FPF_WATER_ONLY are mutually exclusive
	DEBUG_ASSERTCRASH( !(BitTest( options->flags, FPF_IGNORE_WATER ) == TRUE &&
										   BitTest( options->flags, FPF_WATER_ONLY ) == TRUE),
										 ("PartitionManager::findPositionAround - The options FPF_WATER_ONLY and FPF_IGNORE_WATER are mutually exclusive.  You cannot use them together\n") );

	// pick a random angle from the center location to start at
	Real startAngle;
	if( options->startAngle == RANDOM_START_ANGLE )
		startAngle = GameLogicRandomValueReal( 0.0f, TWO_PI );
	else
		startAngle = options->startAngle;
	REPLAY_TRACE(( "fpa (%.2f,%.2f,%.2f) r%.1f-%.1f f%x a%.4f ign%u src%u", center->x, center->y, center->z, options->minRadius,
		options->maxRadius, (UnsignedInt)options->flags, startAngle, options->ignoreObject ? (UnsignedInt)options->ignoreObject->getID() : 0u,
		options->sourceToPathToDest ? (UnsignedInt)options->sourceToPathToDest->getID() : 0u ));		// (2026-12-02) the replay trace

	// start the search at the most inner ring (minRadius) and expand to outer most ring (maxRadius)
	for( Real dist = options->minRadius; dist <= options->maxRadius; dist += ringSpacing )
	{

		//
		// given the spacing that we've been using for the angles on the 'idea' inner circle,
		// we will need more points on larger circles to cover more ground
		//
		Real angleSpacing;
		if( dist == options->minRadius )
			angleSpacing = TWO_PI;
		else
			angleSpacing = (ringSpacing / (dist + 1.0f)) * (TWO_PI / 6.0f);  // larger float = more samples

		//
		// on this "ring", try all the angles available to us in a circle ... we'll start at
		// the 'startAngle', then try 'angleSpacing' to the left, then 'angleSpacing' to the
		// right, then '2 angleSpacings' to the left etc., ping ponging around the start angle
		// until we've done them all the way around the circle
		//

		// how many samples will we test
		Int samples = REAL_TO_INT_CEIL( (TWO_PI / angleSpacing) / 2.0f);
		for( Int i = 0; i < samples; ++i )
		{

			// try one "side"
			if( tryPosition( center, dist, startAngle + angleSpacing * i, options, result ) == TRUE )
				return TRUE;

			//
			// try the other "side" ... note for the first point at minRadius this position is
			// the same so we won't test it again in that case
			//
			if( i != 0 )
				if( tryPosition( center, dist, startAngle - angleSpacing * i, options, result ) == TRUE )
					return TRUE;	

		}  // end if

	}  // end for, dist

	// no position was able to be found
	return FALSE;

}  // end findPositionAround

//-----------------------------------------------------------------------------
// This is the main accessor of the shroud system.  At this level, allies are taken
// into consideration as specified by the caller.  Look/Unlook are the ones sending Ally info, as that
// is in Object where Allies make sense.  AddLooker literally just adds a looker for the player you specify.
// This way, Full map reveals and Observer mode active look will not carry over to all 
// allies.  They'll use the RevealWholeDamnMap series, which call addLooker directly.
void PartitionManager::doShroudReveal(Real centerX, Real centerY, Real radius, PlayerMaskType playerMask) 
{
	Int cellCenterX, cellCenterY;
	ThePartitionManager->worldToCell(centerX, centerY, &cellCenterX, &cellCenterY);

	Int cellRadius = ThePartitionManager->worldToCellDist(radius);
	if (cellRadius < 1) 
		cellRadius = 1;

	DiscreteCircle circle(cellCenterX, cellCenterY, cellRadius);

	for( Int currentIndex = ThePlayerList->getPlayerCount() - 1; currentIndex >=0; currentIndex-- )
	{
		// Object's Look is the one who knows about allies.  Anyone can pask a player mask to me and all
		// of those players will have an active looker applied to a bunch of cells
		const Player *currentPlayer = ThePlayerList->getNthPlayer( currentIndex );
		if( BitTest( playerMask, currentPlayer->getPlayerMask() ) )
		{
			circle.drawCircle(hLineAddLooker, (void*)(intptr_t)currentIndex);
		}
	}
}
	
//-----------------------------------------------------------------------------
/** 2026-12-02: FNV-1a over bytes, for the replay trace */
static UnsignedInt traceHashBytes( UnsignedInt hash, const void *data, size_t size )
{
	const UnsignedByte *bytes = (const UnsignedByte *)data;
	for( size_t i = 0; i < size; ++i )
	{
		hash ^= bytes[ i ];
		hash *= 16777619u;
	}
	return hash;
}

//-----------------------------------------------------------------------------
UnsignedInt PartitionManager_traceSightingHash( const SightingInfo *info )
{
	UnsignedInt hash = 2166136261u;
	if( !info->m_revealedCells.empty() )
		hash = traceHashBytes( hash, &info->m_revealedCells[ 0 ], info->m_revealedCells.size() );
	return hash;
}

//-----------------------------------------------------------------------------
/** 2026-12-02: the replay trace - every cell's shroud levels and air lookers, and the queue of looks
	* waiting to be undone, each as a hash, at the start of a traced frame.  Only writes. */
void PartitionManager::traceShroudState( void )
{
	if( !replayTraceIsOpen() || m_cells == NULL || m_cellShroud == NULL )
		return;
	const size_t perPlayer = (size_t)m_totalCellCount * (size_t)PartitionCell::s_playerSlots;
	const UnsignedInt shroudHash = traceHashBytes( 2166136261u, m_cellShroud, perPlayer * sizeof( ShroudLevel ) );
	const UnsignedInt airHash = traceHashBytes( 2166136261u, m_cellAirLookers, perPlayer * sizeof( Short ) );
	UnsignedInt queueHash = 2166136261u;
	for( size_t i = 0; i < m_pendingUndoShroudReveals.size(); ++i )
	{
		const SightingInfo *info = m_pendingUndoShroudReveals[ i ];
		queueHash = traceHashBytes( queueHash, &info->m_where, sizeof( info->m_where ) );
		queueHash = traceHashBytes( queueHash, &info->m_howFar, sizeof( info->m_howFar ) );
		queueHash = traceHashBytes( queueHash, &info->m_forWhom, sizeof( info->m_forWhom ) );
		queueHash = traceHashBytes( queueHash, &info->m_data, sizeof( info->m_data ) );
		if( !info->m_revealedCells.empty() )
			queueHash = traceHashBytes( queueHash, &info->m_revealedCells[ 0 ], info->m_revealedCells.size() );
	}
	replayTrace( "PH %08X %08X q%d %08X", shroudHash, airHash, (Int)m_pendingUndoShroudReveals.size(), queueHash );
}

//-----------------------------------------------------------------------------
void PartitionManager::processPendingUndoShroudRevealQueue( Bool considerTimestamp )
{
	//Keep going until the front one is in the future.  UndoShroudReveal on each one you process.
	//Again, you know these are in order, because we control the adding of the Constant in-the-queue time.
	UnsignedInt compareTime;
	if(considerTimestamp)
		compareTime = TheGameLogic->getFrame();
	else
		compareTime = UINT_MAX;

	static std::vector< SightingInfo * > s_undone;		// (G173) theirs are the cells the strips read
	s_undone.clear();
	beginCellChanges();
	while( !m_pendingUndoShroudReveals.empty() && (m_pendingUndoShroudReveals.front()->m_data < compareTime) )
	{
		SightingInfo *thisInfo = m_pendingUndoShroudReveals.front();
		if( TheReplayTraceLooks )		// (2026-12-02) the replay trace
			replayTrace( "UD (%.2f,%.2f,%.2f) r%.2f m%llx d%u c%u h%08X", thisInfo->m_where.x, thisInfo->m_where.y, thisInfo->m_where.z,
				thisInfo->m_howFar, (unsigned long long)PlayerMaskLowBits( thisInfo->m_forWhom ), thisInfo->m_data, (UnsignedInt)thisInfo->m_revealedCells.size(),
				PartitionManager_traceSightingHash( thisInfo ) );

		if( !thisInfo->m_revealedCells.empty() )
			applyRecordedReveal( thisInfo, FALSE );
		else
			undoShroudReveal( thisInfo->m_where.x, thisInfo->m_where.y, thisInfo->m_howFar, thisInfo->m_forWhom );

		s_undone.push_back( thisInfo );
		m_pendingUndoShroudReveals.pop_front();
	}
	makeCellChanges();
	for( size_t i = 0; i < s_undone.size(); ++i )
		s_undone[ i ]->deleteInstance();
	s_undone.clear();
}

//-----------------------------------------------------------------------------
void PartitionManager::processEntirePendingUndoShroudRevealQueue()
{
	// Something major is about to happen, so we need to rush through our queue and get everything in order.
	// Examples are map resize, full map undo-reveal, stuff like that.

	// Don't like duplicating code, so route to original function.
	processPendingUndoShroudRevealQueue(FALSE);
}

//-----------------------------------------------------------------------------
void PartitionManager::resetPendingUndoShroudRevealQueue()
{
	while( !m_pendingUndoShroudReveals.empty() )
	{
		SightingInfo *thisInfo = m_pendingUndoShroudReveals.front();
		thisInfo->deleteInstance();
		m_pendingUndoShroudReveals.pop_front();
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::undoShroudReveal(Real centerX, Real centerY, Real radius, PlayerMaskType playerMask) 
{
	Int cellCenterX, cellCenterY;
	ThePartitionManager->worldToCell(centerX, centerY, &cellCenterX, &cellCenterY);

	Int cellRadius = ThePartitionManager->worldToCellDist(radius);
	if (cellRadius < 1) 
		cellRadius = 1;

	DiscreteCircle circle(cellCenterX, cellCenterY, cellRadius);

	for( Int currentIndex = ThePlayerList->getPlayerCount() - 1; currentIndex >=0; currentIndex-- )
	{
		const Player *currentPlayer = ThePlayerList->getNthPlayer( currentIndex );
		if( BitTest( playerMask, currentPlayer->getPlayerMask() ) )
		{
			circle.drawCircle(hLineRemoveLooker, (void*)(intptr_t)currentIndex);
		}
	}
}
	
//-----------------------------------------------------------------------------
static Bool undoFrameBefore( UnsignedInt frame, const SightingInfo *info )
{
	return frame < info->m_data;
}

//-----------------------------------------------------------------------------
/** The queue is drained from the front while the front is due, so it has to stay sorted by undo
	frame: an unlook and a timed reveal wait different times. An entry goes behind every one due on
	the same frame, so the order is the same on every machine. */
static void insertByUndoFrame( std::deque<SightingInfo *> &pending, SightingInfo *info )
{
	pending.insert( std::upper_bound( pending.begin(), pending.end(), info->m_data, undoFrameBefore ), info );
}

//-----------------------------------------------------------------------------
void PartitionManager::queueUndoShroudReveal( SightingInfo *sighting )
{
	UnsignedInt now = TheGameLogic->getFrame();
	SightingInfo *newInfo = newInstance(SightingInfo);

	newInfo->m_where = sighting->m_where;
	newInfo->m_howFar = sighting->m_howFar;
	newInfo->m_forWhom = sighting->m_forWhom;
	newInfo->m_revealedCells.swap( sighting->m_revealedCells );
	newInfo->m_data = now + TheGlobalData->m_unlookPersistDuration;

	insertByUndoFrame( m_pendingUndoShroudReveals, newInfo );
}

//-----------------------------------------------------------------------------
void PartitionManager::doTimedShroudReveal( const Coord3D *center, Real radius, PlayerMaskType playerMask, UnsignedInt frames )
{
	if( TheReplayTraceLooks )		// (2026-12-02) the replay trace
		replayTrace( "TR (%.2f,%.2f) r%.2f m%llx f%u", center->x, center->y, radius, (unsigned long long)PlayerMaskLowBits( playerMask ), frames );
	doShroudReveal( center->x, center->y, radius, playerMask );

	SightingInfo *newInfo = newInstance(SightingInfo);
	newInfo->m_where = *center;
	newInfo->m_howFar = radius;
	newInfo->m_forWhom = playerMask;
	newInfo->m_data = TheGameLogic->getFrame() + frames;

	insertByUndoFrame( m_pendingUndoShroudReveals, newInfo );
}

//-----------------------------------------------------------------------------
static Real slopeFromEye( Real height, Int cellOffsetX, Int cellOffsetY, Real cellSize, Real eyeZ )
{
	return ( height - eyeZ ) / ( sqrtf( (Real)( cellOffsetX * cellOffsetX + cellOffsetY * cellOffsetY ) ) * cellSize );
}

//-----------------------------------------------------------------------------
/** minor * (major - 1) / major, rounded half away from zero: where a line from the middle through
	(major, minor) crosses the ring one step further in. */
static Int scaleOneRingIn( Int minor, Int major )
{
	const Int halfStep = minor < 0 ? -major : major;
	return ( 2 * minor * ( major - 1 ) + halfStep ) / ( 2 * major );
}

//-----------------------------------------------------------------------------
/** One pass, ring by ring outwards. Each cell takes the steepest slope met on the way in from its
	neighbour one step closer to the middle, together with that neighbour's own slope, so a ridge
	keeps hiding everything behind it however far the circle reaches. The middle cell is where the
	eye stands and hides nothing. */
/* (G115b) the same with the caller's own room for the steepest slopes (side * side), so the logic's helpers can run
	 it for the early look recordings (PartitionManager::update); PartitionManager_findSightMargins below is this with
	 its static room, as it always was. */
static void findSightMarginsInto( const Real *heights, Int cellRadius, Real cellSize, Real eyeZ,
																	Real *sightMargin, const Real *blockHeights, Real *steepestOnTheWay )
{
	// what stands in the way may be judged lower than what is being looked at (see SIGHT_BANK_HEIGHT)
	if( blockHeights == NULL )
		blockHeights = heights;
	const Int side = 2 * cellRadius + 1;
	const Int middle = cellRadius * side + cellRadius;

	steepestOnTheWay[ middle ] = -FLT_MAX;
	sightMargin[ middle ] = 0.0f;

	for( Int ring = 1; ring <= cellRadius; ++ring )
	{
		for( Int offsetY = -ring; offsetY <= ring; ++offsetY )
		{
			const Int stepX = ( abs( offsetY ) == ring ) ? 1 : 2 * ring;
			for( Int offsetX = -ring; offsetX <= ring; offsetX += stepX )
			{
				Int innerX, innerY;
				if( abs( offsetX ) >= abs( offsetY ) )
				{
					innerX = offsetX - ( offsetX < 0 ? -1 : 1 );
					innerY = scaleOneRingIn( offsetY, abs( offsetX ) );
				}
				else
				{
					innerY = offsetY - ( offsetY < 0 ? -1 : 1 );
					innerX = scaleOneRingIn( offsetX, abs( offsetY ) );
				}

				const Int inner = ( innerY + cellRadius ) * side + innerX + cellRadius;
				const Int here = ( offsetY + cellRadius ) * side + offsetX + cellRadius;

				Real steepest = steepestOnTheWay[ inner ];
				if( inner != middle )
					steepest = max( steepest, slopeFromEye( blockHeights[ inner ], innerX, innerY, cellSize, eyeZ ) );

				steepestOnTheWay[ here ] = steepest;
				sightMargin[ here ] = slopeFromEye( heights[ here ], offsetX, offsetY, cellSize, eyeZ ) - steepest;
			}
		}
	}
}

void PartitionManager_findSightMargins( const Real *heights, Int cellRadius, Real cellSize, Real eyeZ,
																				Real *sightMargin, const Real *blockHeights )
{
	const Int side = 2 * cellRadius + 1;
	static std::vector<Real> steepestOnTheWay;
	steepestOnTheWay.resize( side * side );
	findSightMarginsInto( heights, cellRadius, cellSize, eyeZ, sightMargin, blockHeights, &steepestOnTheWay[0] );
}

//-----------------------------------------------------------------------------
struct RecordedLookers
{
	Int m_cornerX;		///< cell coordinates of the first entry of m_revealedCells
	Int m_cornerY;
	Int m_side;
	const UnsignedByte *m_revealedCells;
	Int m_playerIndex;
	Bool m_reveal;		///< add the looker, or take it away again
};

//-----------------------------------------------------------------------------
static void hLineRecordedLooker( Int x1, Int x2, Int y, void *lookersVoid )
{
	const RecordedLookers *lookers = (const RecordedLookers *)lookersVoid;
	if( y < 0 || y >= ThePartitionManager->getCellCountY() )
		return;

	const UnsignedByte *revealed = lookers->m_revealedCells + ( y - lookers->m_cornerY ) * lookers->m_side - lookers->m_cornerX;
	/* (G156, exact) A cell somebody of his looks at already, and still will: one looker more or fewer, a count, and neither the cell nor
		 anything in it hears of it (PartitionCell::addLooker, removeLooker and the two for the air).  That is most of them, and the
		 counts lie in blocks of their own, so the cell is only read where something changes. */
	PartitionManager *pm = ThePartitionManager;
	const Int first = max( x1, 0 ), last = min( x2, pm->getCellCountX() - 1 );
	const Int slots = PartitionCell::s_playerSlots, player = lookers->m_playerIndex;
	const size_t at = pm->friend_playerDataAt( 0, y, player );
	ShroudLevel *levels = pm->friend_getShroudData() + at;
	Short *air = pm->friend_getAirLookerData() + at;
	/* (G161) the circle is drawn from its top and bottom rows to its middle, one of each in turn, so the next row on this side is asked
		 for while this one is done: a hint, the counts of the rows lie far apart */
	const Int inward = y > lookers->m_cornerY + lookers->m_side / 2 ? -1 : 1;
	if( y + inward >= 0 && y + inward < pm->getCellCountY() )
	{
		const ptrdiff_t row = (ptrdiff_t)inward * pm->getCellCountX() * slots;
		for( Int x = first; x <= last; ++x )
		{
			PM_PREFETCH( levels + row + (ptrdiff_t)x * slots );
			PM_PREFETCH( air + row + (ptrdiff_t)x * slots );
		}
	}
	for( Int x = first; x <= last; ++x )
	{
		if( !revealed[ x ] )
			continue;

		if( revealed[ x ] & SIGHT_CELL_GROUND )
		{
			Short &level = levels[ (size_t)x * slots ].m_currentShroud;
			if( lookers->m_reveal )
			{
				if( level < 0 )
					--level;
				else
					pm->getCellAt( x, y )->addLooker( player );
			}
			else
			{
				if( level < -1 )
					++level;
				else
					pm->getCellAt( x, y )->removeLooker( player );
			}
		}
		if( revealed[ x ] & SIGHT_CELL_AIR )
		{
			Short &over = air[ (size_t)x * slots ];
			if( lookers->m_reveal )
			{
				if( over > 0 )
					++over;
				else
					pm->getCellAt( x, y )->addAirLooker( player );
			}
			else
			{
				if( over > 1 )
					--over;
				else
					pm->getCellAt( x, y )->removeAirLooker( player );
			}
		}
	}
}

//-----------------------------------------------------------------------------
UnsignedByte PartitionManager_sightCellFlags( Bool groundRevealed, Int offsetX, Int offsetY, Int flatCellRadius )
{
	// r * ( r + 1 ) rather than r squared, as for the ground: the Bresenham circle keeps every cell of it
	UnsignedByte flags = groundRevealed ? SIGHT_CELL_GROUND : 0;
	if( offsetX * offsetX + offsetY * offsetY <= flatCellRadius * ( flatCellRadius + 1 ) )
		flags |= SIGHT_CELL_AIR;
	return flags;
}

//-----------------------------------------------------------------------------
/// (G115b) the same with the caller's own room (side * side) for the cells as they were; see findSightMarginsInto
static void closeSightGapsInto( UnsignedByte *revealedCells, Int side, UnsignedByte *before )
{
	memcpy( before, revealedCells, (size_t)side * side );

	for( Int y = 1; y < side - 1; ++y )
	{
		for( Int x = 1; x < side - 1; ++x )
		{
			if( before[ y * side + x ] & SIGHT_CELL_GROUND )
				continue;

			Int seen = 0;
			for( Int neighbourY = y - 1; neighbourY <= y + 1; ++neighbourY )
				for( Int neighbourX = x - 1; neighbourX <= x + 1; ++neighbourX )
					if( before[ neighbourY * side + neighbourX ] & SIGHT_CELL_GROUND )
						++seen;

			if( seen >= SIGHT_GAP_SEEN_NEIGHBOURS )
				revealedCells[ y * side + x ] |= SIGHT_CELL_GROUND;
		}
	}
}

void PartitionManager_closeSightGaps( UnsignedByte *revealedCells, Int side )
{
	static std::vector<UnsignedByte> before;
	before.resize( side * side );
	closeSightGapsInto( revealedCells, side, &before[0] );
}

//-----------------------------------------------------------------------------
static Int sightCellRadius( Real radius )
{
	return max( ThePartitionManager->worldToCellDist( radius ), 1 );
}

//-----------------------------------------------------------------------------
/* (G173, exact) Every cell counts, player by player, who looks at it and how much threat and worth lies round it.  A unit that comes
	 into the next cell takes its circle away from where it stood and lays it where it stands: a hundred units a tick in a big match,
	 some three hundred cells each, for every ally.  They are only sums, so the order they are made in does not matter; and what a cell
	 newly seen, or no longer, means to what stands in it goes by how the cells are in the end (PartitionCell::updateSeenStructures: what
	 comes into sight is forgotten, what is in nobody's sight any more is remembered as it is now).  So the circles of a whole update
	 are written down and laid by the logic's helpers, a strip of eight rows of the map each; the cells whose sight changed hands are
	 seen to by the logic thread after them, strip by strip.  Recoil's LosHandler works its circles out on many threads as well, a
	 kind of sight each. */
namespace
{
	enum { CHANGE_LOOKERS, CHANGE_THREAT, CHANGE_VALUE };
	enum { CHANGE_ROWS = 8 };		///< a strip's
	struct CellChange
	{
		Int x, y, radius;									///< in cells
		const UnsignedByte *revealed;			///< CHANGE_LOOKERS: the cells of the square round it that the look sees; it stays the object's or the queue's until the strips are done
		UnsignedInt amount;								///< of threat or worth
		UnsignedInt firstPlayer;					///< in theChangePlayers
		UnsignedShort players;
		UnsignedByte what;
		Bool more;												///< laid, or taken away
	};
	struct CellSightEdge
	{
		Int cell;
		UnsignedByte player;
		UnsignedByte was, is;							///< CellShroudStatus
		Bool air;													///< the air over it
	};
	std::vector< CellChange > theCellChanges;
	std::vector< UnsignedByte > theChangePlayers;
	std::vector< std::vector< Short > > theCircleRows;				///< for each radius: how far a row of the circle reaches to each side, from the middle one on
	std::vector< UnsignedByte > theStripUsed;
	std::vector< Int > theChangeStrips;												///< those with something in them
	std::vector< std::vector< CellSightEdge > > theStripEdges;
	Bool theCellChangesKept = FALSE;

	void noteCircleRow( Int x1, Int x2, Int y, void *rows )
	{
		if( y >= 0 )
			( *(std::vector< Short > *)rows )[ y ] = (Short)x2;
	}

	/// one row of a look: PartitionCell::addLooker, removeLooker and the two for the air, what a change means left for later
	void countLookers( PartitionManager *pm, const UnsignedByte *revealed, Bool more, Int first, Int last, Int y, Bool nextRowToo, Int player,
		std::vector< CellSightEdge > &edges )
	{
		const Int slots = PartitionCell::s_playerSlots;
		const size_t at = pm->friend_playerDataAt( 0, y, player );
		ShroudLevel *levels = pm->friend_getShroudData() + at;
		Short *air = pm->friend_getAirLookerData() + at;
		if( nextRowToo )
		{
			const ptrdiff_t row = (ptrdiff_t)pm->getCellCountX() * slots;
			for( Int x = first; x <= last; ++x )
			{
				PM_PREFETCH( levels + row + (ptrdiff_t)x * slots );
				PM_PREFETCH( air + row + (ptrdiff_t)x * slots );
			}
		}
		const Int rowAt = y * pm->getCellCountX();
		for( Int x = first; x <= last; ++x )
		{
			if( !revealed[ x ] )
				continue;
			if( revealed[ x ] & SIGHT_CELL_GROUND )
			{
				ShroudLevel &here = levels[ (size_t)x * slots ];
				Short &level = here.m_currentShroud;
				if( more ? level < 0 : level < -1 )
					level += more ? -1 : 1;		// somebody of his looks there already, or still
				else
				{
					const CellShroudStatus was = level == 1 ? CELLSHROUD_SHROUDED : level == 0 ? CELLSHROUD_FOGGED : CELLSHROUD_CLEAR;
					if( more )
						level = min( (Short)( level - 1 ), (Short)-1 );
					else if( level == -1 )
						level = min( here.m_activeShroudLevel, (Short)1 );
					else
						++level;
					const CellShroudStatus is = level == 1 ? CELLSHROUD_SHROUDED : level == 0 ? CELLSHROUD_FOGGED : CELLSHROUD_CLEAR;
					if( was != is )
					{
						const CellSightEdge edge = { rowAt + x, (UnsignedByte)player, (UnsignedByte)was, (UnsignedByte)is, FALSE };
						edges.push_back( edge );
					}
				}
			}
			if( revealed[ x ] & SIGHT_CELL_AIR )
			{
				Short &over = air[ (size_t)x * slots ];
				if( more ? over++ == 0 : --over == 0 )
				{
					const CellSightEdge edge = { rowAt + x, (UnsignedByte)player, 0, 0, TRUE };
					edges.push_back( edge );
				}
			}
		}
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::cellChangeStripJob( Int index, void *context )
{
	PartitionManager *pm = (PartitionManager *)context;
	const Int strip = theChangeStrips[ index ];
	std::vector< CellSightEdge > &edges = theStripEdges[ strip ];
	edges.clear();
	const Int top = strip * CHANGE_ROWS, bottom = min( top + CHANGE_ROWS, pm->m_cellCountY ) - 1;
	const Int count = (Int)theCellChanges.size();
	for( Int i = 0; i < count; ++i )
	{
		const CellChange &c = theCellChanges[ i ];
		const Int from = max( c.y - c.radius, top ), to = min( c.y + c.radius, bottom );
		if( from > to )
			continue;
		const Short *rows = &theCircleRows[ c.radius ][ 0 ];
		const Int side = 2 * c.radius + 1;
		for( Int y = from; y <= to; ++y )
		{
			const Int half = rows[ y < c.y ? c.y - y : y - c.y ];
			const Int x1 = c.x - half, x2 = c.x + half;
			for( UnsignedInt p = c.firstPlayer, end = c.firstPlayer + c.players; p < end; ++p )
			{
				if( c.what == CHANGE_LOOKERS )
				{
					countLookers( pm, c.revealed + ( y - ( c.y - c.radius ) ) * side - ( c.x - c.radius ), c.more, max( x1, 0 ), min( x2, pm->m_cellCountX - 1 ), y,
						y < to, theChangePlayers[ p ], edges );
					continue;
				}
				ThreatValueParms parms;
				parms.radius = INT_TO_REAL( c.radius + 1 );
				parms.threatOrValue = c.amount;
				parms.xCenter = INT_TO_REAL( c.x );
				parms.yCenter = INT_TO_REAL( c.y );
				parms.playerIndex = theChangePlayers[ p ];
				if( c.what == CHANGE_THREAT )
					( c.more ? hLineAddThreat : hLineRemoveThreat )( x1, x2, y, &parms );
				else
					( c.more ? hLineAddValue : hLineRemoveValue )( x1, x2, y, &parms );
			}
		}
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::beginCellChanges( void )
{
	theCellChanges.clear();
	theChangePlayers.clear();
	theCellChangesKept = TRUE;
}

//-----------------------------------------------------------------------------
void PartitionManager::keepCellChange( Int what, Bool more, Int x, Int y, Int radius, const UnsignedByte *revealed, UnsignedInt amount, PlayerMaskType players )
{
	if( y + radius < 0 || y - radius >= m_cellCountY || x + radius < 0 || x - radius >= m_cellCountX )
		return;
	CellChange change = { x, y, radius, revealed, amount, (UnsignedInt)theChangePlayers.size(), 0, (UnsignedByte)what, more };
	for( Int i = ThePlayerList->getPlayerCount() - 1; i >= 0; --i )
	{
		if( ( ( players >> i ) & 1 ) != 0 )
			theChangePlayers.push_back( (UnsignedByte)i );
	}
	change.players = (UnsignedShort)( theChangePlayers.size() - change.firstPlayer );
	if( change.players == 0 )
		return;
	if( theCircleRows.size() <= (size_t)radius )
		theCircleRows.resize( radius + 1 );
	if( theCircleRows[ radius ].empty() )
	{
		theCircleRows[ radius ].assign( radius + 1, 0 );
		DiscreteCircle circle( 0, 0, radius );
		circle.drawCircle( noteCircleRow, &theCircleRows[ radius ] );
	}
	theCellChanges.push_back( change );
}

//-----------------------------------------------------------------------------
void PartitionManager::makeCellChanges( void )
{
	theCellChangesKept = FALSE;
	const Int count = (Int)theCellChanges.size();
	if( count == 0 )
		return;
	const Int strips = ( m_cellCountY + CHANGE_ROWS - 1 ) / CHANGE_ROWS;
	theStripUsed.assign( strips, 0 );
	if( theStripEdges.size() < (size_t)strips )
		theStripEdges.resize( strips );
	theChangeStrips.clear();
	for( Int i = 0; i < count; ++i )
	{
		const CellChange &c = theCellChanges[ i ];
		for( Int s = max( c.y - c.radius, 0 ) / CHANGE_ROWS, last = min( c.y + c.radius, m_cellCountY - 1 ) / CHANGE_ROWS; s <= last; ++s )
		{
			if( theStripUsed[ s ] )
				continue;
			theStripUsed[ s ] = 1;
			theChangeStrips.push_back( s );
		}
	}
	LogicJobs::parallel_for( (Int)theChangeStrips.size(), 1, cellChangeStripJob, this );		// inline, in order, without helpers: the same sums
	UnsignedInt edges = 0;
	for( size_t i = 0; i < theChangeStrips.size(); ++i )
	{
		const std::vector< CellSightEdge > &changed = theStripEdges[ theChangeStrips[ i ] ];
		edges += (UnsignedInt)changed.size();
		for( size_t e = 0; e < changed.size(); ++e )
		{
			if( e + 6 < changed.size() )
				PM_PREFETCH( m_cells[ changed[ e + 6 ].cell ].getHotFieldsAddress() );
			PartitionCell &cell = m_cells[ changed[ e ].cell ];
			if( changed[ e ].air )
				cell.invalidateShroudedStatusForAllCois( changed[ e ].player );
			else
				cell.sightChanged( changed[ e ].player, (CellShroudStatus)changed[ e ].was, (CellShroudStatus)changed[ e ].is );
		}
	}
	theCellChanges.clear();
	theChangePlayers.clear();
#ifdef DEBUG_LOGGING
	static UnsignedInt s_told = 0, s_times = 0, s_changes = 0, s_strips = 0, s_edges = 0;
	const UnsignedInt now = TheGameLogic->getFrame();
	if( now < s_told )
		s_told = 0;
	++s_times;
	s_changes += (UnsignedInt)count;
	s_strips += (UnsignedInt)theChangeStrips.size();
	s_edges += edges;
	if( now >= s_told + 900 )
	{
		DEBUG_LOG(( "CELLS BY STRIPS frame %u: %u times, each %u circles in %u strips, %u cells came into sight or went out of it\n", now, s_times,
			s_changes / s_times, s_strips / s_times, s_edges / s_times ));
		s_told = now;
		s_times = s_changes = s_strips = s_edges = 0;
	}
#endif
}

//-----------------------------------------------------------------------------
void PartitionManager::applyRecordedReveal( const SightingInfo *sighting, Bool reveal )
{
	Int cellCenterX, cellCenterY;
	worldToCell( sighting->m_where.x, sighting->m_where.y, &cellCenterX, &cellCenterY );
	const Int cellRadius = sightCellRadius( sighting->m_howFar );
	if( theCellChangesKept )
	{
		keepCellChange( CHANGE_LOOKERS, reveal, cellCenterX, cellCenterY, cellRadius, &sighting->m_revealedCells[0], 0, sighting->m_forWhom );
		return;
	}

	RecordedLookers lookers;
	lookers.m_cornerX = cellCenterX - cellRadius;
	lookers.m_cornerY = cellCenterY - cellRadius;
	lookers.m_side = 2 * cellRadius + 1;
	lookers.m_revealedCells = &sighting->m_revealedCells[0];
	lookers.m_reveal = reveal;

	DiscreteCircle circle( cellCenterX, cellCenterY, cellRadius );
	for( Int currentIndex = ThePlayerList->getPlayerCount() - 1; currentIndex >= 0; currentIndex-- )
	{
		if( BitTest( sighting->m_forWhom, ThePlayerList->getNthPlayer( currentIndex )->getPlayerMask() ) )
		{
			lookers.m_playerIndex = currentIndex;
			circle.drawCircle( hLineRecordedLooker, &lookers );
		}
	}
}

//-----------------------------------------------------------------------------
/** The highest standing bridge deck over a cell, or the cell's ground where no deck crosses it. The
	deck is ground to walk on and to see: judged by the valley floor under it, a bridge over a gorge
	hid behind the gorge's own edge. Sampled on a 3x3 grid, since a deck is not much wider than a
	cell and can miss the middle of one it crosses. */
static Real sightGroundHeight( PartitionCell *cell )
{
	Real height = cell->getHiTerrain();
	Real centerX, centerY;
	cell->getCellCenterPos( centerX, centerY );
	const Real halfCell = 0.5f * ThePartitionManager->getCellSize();

	for( Bridge *bridge = TheTerrainLogic->getFirstBridge(); bridge; bridge = bridge->getNext() )
	{
		if( bridge->peekBridgeInfo()->curDamageState == BODY_RUBBLE )
			continue;

		// isPointOnBridge turns away any point outside the deck's bounds before anything else, and the
		// nine samples lie between these four edges, so a grid the bounds miss can skip all nine
		const Region2D *bounds = bridge->getBounds();
		if( centerX + halfCell < bounds->lo.x || centerX - halfCell > bounds->hi.x ||
				centerY + halfCell < bounds->lo.y || centerY - halfCell > bounds->hi.y )
			continue;

		for( Int sampleY = -1; sampleY <= 1; ++sampleY )
		{
			for( Int sampleX = -1; sampleX <= 1; ++sampleX )
			{
				Coord3D sample;
				sample.set( centerX + sampleX * halfCell, centerY + sampleY * halfCell, 0.0f );
				if( bridge->isPointOnBridge( &sample ) )
					height = max( height, bridge->getBridgeHeight( &sample, NULL ) );
			}
		}
	}
	return height;
}

//-----------------------------------------------------------------------------
/** The top of whatever stands in a cell: the highest ground or bridge deck in it, or the roof of a
	building on it if that is higher. Trees and bushes that are objects count; the bridge object
	itself does not, its deck is the ground. A planned building nobody has started is not there yet. */
static Real sightBlockingHeight( PartitionCell *cell, const Object *looker, const Object *lookerContainer, Real *groundOut = NULL )
{
	Real height = sightGroundHeight( cell );
	if( groundOut )
		*groundOut = height;

	// the walk below takes only structures and shrubbery, and a cell under a swarm of aircraft can hold
	// a hundred COIs of neither (issue 144)
	if( !cell->hasSightBlockerCoi() )
		return height;

	for( CellAndObjectIntersection *coi = cell->getFirstCoiInCell(); coi; coi = coi->getNextCoi() )
	{
		// a ghost object has no Object behind it
		const Object *obj = coi->getModule()->getObject();
		if( obj == NULL || obj == looker || obj == lookerContainer )
			continue;

		// one template lookup for the three questions; Object::isKindOf is this same lookup each time
		const ThingTemplate *tmpl = obj->getTemplate();
		if( !tmpl->isKindOf( KINDOF_STRUCTURE ) && !tmpl->isKindOf( KINDOF_SHRUBBERY ) )
			continue;

		if( tmpl->isKindOf( KINDOF_BRIDGE ) )
			continue;

		if( Object_isAwaitingBuilder( obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ), obj->getConstructionPercent() ) )
			continue;

		height = max( height, obj->getPosition()->z + obj->getGeometryInfo().getMaxHeightAbovePosition() );
	}
	return height;
}

//-----------------------------------------------------------------------------
struct RowReach
{
	Int m_centerX;
	Int m_cornerY;		///< cell row of m_reach[0]
	Int *m_reach;			///< per row, how many cells either side of the middle the circle takes in
};

//-----------------------------------------------------------------------------
static void hLineRowReach( Int /*x1*/, Int x2, Int y, void *rowsVoid )
{
	RowReach *rows = (RowReach *)rowsVoid;
	Int &reach = rows->m_reach[ y - rows->m_cornerY ];
	reach = max( reach, x2 - rows->m_centerX );
}

//-----------------------------------------------------------------------------
// how much higher than the eye's own ground a rise must be before it hides anything behind it
static const Real SIGHT_BANK_HEIGHT = 20.0f;

/* (G115b) Where a look's circle reaches on each row, as DiscreteCircle draws it (hLineRowReach over drawCircle):
	 reach[ r + dy ] = how many cells either side of the middle row dy takes in.  The same Bresenham walk without the
	 circle's edge list, so it allocates nothing and a helper can run it: the circle keeps, of the lines one row
	 makes, the last, which reaches furthest, and the reach is the furthest anyway.  reach is 2r+1 long, -1 on entry. */
static void sightRowReach( Int radius, Int *reach )
{
	Int x = 0;
	Int y = radius;
	Int d = ( 1 - radius ) << 1;
	while( y >= 0 )
	{
		if( reach[ radius + y ] < x )
			reach[ radius + y ] = x;
		if( reach[ radius - y ] < x )
			reach[ radius - y ] = x;
		if( d + y > 0 )
		{
			--y;
			d -= ( ( y << 1 ) - 1 );
		}
		if( x > d )
		{
			++x;
			d += ( ( x << 1 ) + 1 );
		}
	}
}

/// (G115b) the room one terrain-blocked look recording works in (side * side each, rowReach side)
struct SightWork
{
	Real					*heights;
	Real					*blockHeights;
	Real					*sightMargin;
	Real					*steepest;
	Int						*rowReach;
	UnsignedByte	*before;
};

/* (G115b) A terrain-blocked look's recording, cell by cell, into revealedCells (side * side, side = 2r + 1 for the
	 cell radius of howFar): what doBlockedShroudReveal always worked out before it applied it.  It only reads - the
	 cells' ground and the structures and shrubs standing in them, the bridges, the looker - and writes only into
	 the room it is given and revealedCells, so the logic's helpers can make the recordings of the looks a partition
	 update is about to make (prepareEarlyLooks) while the tick's own looks make theirs here too: the same code on the
	 same inputs, the same recording to the bit. */
static void recordBlockedLook( const Coord3D &where, Real howFar, const Object *looker, Real flatRange,
															 const SightWork &w, UnsignedByte *revealedCells )
{
	PartitionManager *pm = ThePartitionManager;
	Int cellCenterX, cellCenterY;
	pm->worldToCell( where.x, where.y, &cellCenterX, &cellCenterY );
	const Int cellRadius = sightCellRadius( howFar );
	const Object *lookerContainer = looker->getContainedBy();
	const Int side = 2 * cellRadius + 1;
	const Int cellCountX = pm->getCellCountX();
	const Int cellCountY = pm->getCellCountY();

	/* Only the cells of the reveal's circle are ever applied: applyRecordedReveal draws this same circle
		 over the recording, now and again at the undo. Each of them takes its sight line only from cells
		 nearer the middle that the circle holds too (its rows narrow outwards, and the inner neighbour
		 findSightMargins reads is no further out on either axis), so the corners of the square outside it,
		 a fifth of the square, need no height, and each would have been a walk over every Object standing
		 there. They are recorded as revealing nothing. */
	Int *rowReach = w.rowReach;
	for( Int row = 0; row < side; ++row )
		rowReach[ row ] = -1;
	sightRowReach( cellRadius, rowReach );

	for( Int offsetY = -cellRadius; offsetY <= cellRadius; ++offsetY )
	{
		const Int reach = rowReach[ offsetY + cellRadius ];
		const Int cellY = min( max( cellCenterY + offsetY, 0 ), cellCountY - 1 );
		for( Int offsetX = -cellRadius; offsetX <= cellRadius; ++offsetX )
		{
			Real &height = w.heights[ ( offsetY + cellRadius ) * side + offsetX + cellRadius ];
			Real &blockHeight = w.blockHeights[ ( offsetY + cellRadius ) * side + offsetX + cellRadius ];
			if( abs( offsetX ) > reach )
			{
				height = 0.0f;
				blockHeight = 0.0f;
				continue;
			}
			const Int cellX = min( max( cellCenterX + offsetX, 0 ), cellCountX - 1 );
			Real ground = 0.0f;
			height = sightBlockingHeight( pm->getCellAt( cellX, cellY ), looker, lookerContainer, &ground );
			// 2026-11-20: a rise of the ground hides what is behind it only by as much as it is
			// taller than SIGHT_BANK_HEIGHT, so a low bank or a bump hides nothing and a real hill still
			// does. Buildings and trees block at their full height.
			blockHeight = ( height > ground ) ? height : ground - SIGHT_BANK_HEIGHT;
		}
	}

	findSightMarginsInto( w.heights, cellRadius, pm->getCellSize(), where.z, w.sightMargin, w.blockHeights, w.steepest );

	// r * ( r + 1 ) rather than r squared: the circle the reveal is drawn with is a Bresenham one,
	// and on flat ground this has to keep every cell of it
	const Bool stretched = howFar > flatRange;
	const Int flatCellRadius = sightCellRadius( flatRange );
	for( Int cell = 0; cell < side * side; ++cell )
	{
		const Int offsetX = cell % side - cellRadius;
		const Int offsetY = cell / side - cellRadius;
		if( abs( offsetX ) > rowReach[ offsetY + cellRadius ] )
		{
			revealedCells[ cell ] = 0;
			continue;
		}
		Bool revealed = w.sightMargin[ cell ] >= 0.0f;
		if( revealed && stretched )
		{
			const Int reachCells = sightCellRadius( Weapon_elevatedRange( looker, flatRange, w.heights[ cell ] ) );
			revealed = offsetX * offsetX + offsetY * offsetY <= reachCells * ( reachCells + 1 );
		}
		revealedCells[ cell ] = PartitionManager_sightCellFlags( revealed, offsetX, offsetY, flatCellRadius );
	}

	// the cells outside the circle are recorded hidden and never applied, so the circle's edge stays put
	closeSightGapsInto( revealedCells, side, w.before );
}

//-----------------------------------------------------------------------------
/* (G115b) Early look recordings.  A partition update walks the objects that moved (the dirty list) and each that
	 came into a new cell unlooks and looks again (updateCellsTouched -> Object::look -> doBlockedShroudReveal), one
	 after another: 4% of a late 56-player tick.  Before the walk, the looks it will make are predicted (the dirty
	 objects that change cell, with Object::look's own conditions) and recorded on the logic's helpers, from the
	 same inputs: the recordings read only the ground, the bridges and the structures and shrubs in the cells, none
	 of which the walk changes unless a structure or shrub is among the objects it re-files - then no recording is
	 made early that update.  A look in the walk takes its early recording only when the looker, the eye, the
	 reach and the flat reach are exactly the ones it was made for; any other look works its own out as before.
	 Exact: the same recording either way, applied at the same moment by the same tick. */
namespace
{
	struct EarlyLook
	{
		const Object	*looker;
		Coord3D				where;
		Real					howFar;
		Real					flatRange;
		Int						side;
		Int						offset;		///< into theEarlyCells
	};
	std::vector< EarlyLook >													theEarlyLooks;
	std::vector< std::pair< const Object *, Int > >		theEarlyByLooker;		///< sorted, for the lookup
	std::vector< UnsignedByte >												theEarlyCells;
	std::vector< Real >																theEarlyReals;			///< a thread slot's four arrays
	std::vector< Int >																theEarlyReach;
	std::vector< UnsignedByte >												theEarlyBefore;
	Int																								theEarlySlotCells = 0;
	Int																								theEarlySlotSide = 0;
	Bool																							theEarlyReady = FALSE;
	UnsignedInt	theEarlyStatUpdates = 0, theEarlyStatRefused = 0, theEarlyStatMade = 0, theEarlyStatUsed = 0,
							theEarlyStatOwn = 0;	///< logging only

	void recordEarlyLookJob( Int index, void * )
	{
		const EarlyLook &e = theEarlyLooks[ index ];
		const size_t slot = (size_t)LogicJobs::threadSlot();
		Real *reals = &theEarlyReals[ slot * 4 * (size_t)theEarlySlotCells ];
		SightWork w;
		w.heights = reals;
		w.blockHeights = reals + theEarlySlotCells;
		w.sightMargin = reals + 2 * theEarlySlotCells;
		w.steepest = reals + 3 * theEarlySlotCells;
		w.rowReach = &theEarlyReach[ slot * (size_t)theEarlySlotSide ];
		w.before = &theEarlyBefore[ slot * (size_t)theEarlySlotCells ];
		recordBlockedLook( e.where, e.howFar, e.looker, e.flatRange, w, &theEarlyCells[ e.offset ] );
	}

	/// what Object::look would hand doBlockedShroudReveal now, or FALSE when it would make no blocked look
	Bool predictBlockedLook( const Object *obj, Coord3D *eye, Real *howFar, Real *flatRange )
	{
		if( obj->getControllingPlayer() == NULL || obj->isDestroyed() || obj->isEffectivelyDead() )
			return FALSE;
		const Object *container = obj->getContainedBy();
		const ContainModuleInterface *contain = container ? container->getContain() : NULL;
		if( contain && !contain->isGarrisonable() )
			return FALSE;
		Real shroudClearingRange = obj->getShroudClearingRange();
		if( obj->isSightJammed() )
			shroudClearingRange = min( shroudClearingRange, 30.0f );		// Object.cpp's JAMMED_SHROUD_CLEARING_RANGE
		if( !( shroudClearingRange > 0.0f ) || obj->isKindOf( KINDOF_INERT ) )
			return FALSE;
		*eye = *obj->getPosition();
		eye->z += obj->getGeometryInfo().getMaxHeightAbovePosition();
		*howFar = Weapon_elevatedRange( obj, shroudClearingRange, -FLT_MAX );
		*flatRange = shroudClearingRange;
		return TRUE;
	}
}

//-----------------------------------------------------------------------------
/// (G115b) before the dirty walk: the blocked looks it will make, recorded on the logic's helpers (see above)
void PartitionManager_prepareEarlyLooks( const std::vector< PartitionData * > &moved, const std::vector< UnsignedByte > &looks, Bool cellsFromSave )
{
	theEarlyReady = FALSE;
	theEarlyLooks.clear();
	if( cellsFromSave || TheReplayTraceOn || TheReplayTraceLooks )
		return;
	if( !LogicThread::t_isLogicThread || LogicJobs::isWorkerThread() || !LogicJobs::isEnabled() || LogicJobs::workerCount() <= 0 )
		return;
	++theEarlyStatUpdates;

	PartitionManager *pm = ThePartitionManager;
	Int cells = 0;
	Int biggestSide = 0;
	for( size_t i = 0; i < moved.size(); ++i )
	{
		if( ( looks[ i ] & MOVED_STAYS ) != 0 )
			continue;		// (G138) in its cells as it was, a structure or a shrub too: nothing stands in the way that did not before
		PartitionData *dirty = moved[ i ];
		if( !dirty->isInNeedOfUpdatingCells() )
			continue;
		// a structure or a shrub re-filed changes what stands in the way of the looks after it
		if( dirty->friend_isSightBlocker() )
		{
			theEarlyLooks.clear();
			++theEarlyStatRefused;
			return;
		}
		const Object *obj = dirty->getObject();
		if( obj == NULL )
			continue;
		Int cellX, cellY;
		pm->worldToCell( obj->getPosition()->x, obj->getPosition()->y, &cellX, &cellY );
		if( pm->getCellAt( cellX, cellY ) == dirty->friend_getLastCell() )
			continue;
		EarlyLook e;
		if( !predictBlockedLook( obj, &e.where, &e.howFar, &e.flatRange ) )
			continue;
		e.looker = obj;
		e.side = 2 * sightCellRadius( e.howFar ) + 1;
		e.offset = cells;
		cells += e.side * e.side;
		if( e.side > biggestSide )
			biggestSide = e.side;
		theEarlyLooks.push_back( e );
	}
	// a handful is not worth a fork
	const Int EARLY_LOOKS_MIN = 4;
	if( (Int)theEarlyLooks.size() < EARLY_LOOKS_MIN )
	{
		theEarlyLooks.clear();
		return;
	}

	// every byte the helpers write is sized here, on the logic thread
	const size_t slots = (size_t)LogicJobs::workerCount() + 1;
	theEarlySlotSide = biggestSide;
	theEarlySlotCells = biggestSide * biggestSide;
	if( theEarlyCells.size() < (size_t)cells )
		theEarlyCells.resize( cells );
	if( theEarlyReals.size() < slots * 4 * theEarlySlotCells )
		theEarlyReals.resize( slots * 4 * theEarlySlotCells );
	if( theEarlyReach.size() < slots * theEarlySlotSide )
		theEarlyReach.resize( slots * theEarlySlotSide );
	if( theEarlyBefore.size() < slots * theEarlySlotCells )
		theEarlyBefore.resize( slots * theEarlySlotCells );
	theEarlyByLooker.resize( theEarlyLooks.size() );
	for( size_t i = 0; i < theEarlyLooks.size(); ++i )
		theEarlyByLooker[ i ] = std::make_pair( theEarlyLooks[ i ].looker, (Int)i );
	std::sort( theEarlyByLooker.begin(), theEarlyByLooker.end() );

	LogicJobs::parallel_for( (Int)theEarlyLooks.size(), 1, recordEarlyLookJob, NULL );
	theEarlyStatMade += (UnsignedInt)theEarlyLooks.size();
	theEarlyReady = TRUE;
}

//-----------------------------------------------------------------------------
/// (G115b) after the dirty walk: the early recordings are spent; the contacts' looks (onCollide) work theirs out
void PartitionManager_endEarlyLooks( void )
{
	theEarlyReady = FALSE;
	theEarlyLooks.clear();
#ifdef DEBUG_LOGGING
	static UnsignedInt s_lastLine = 0;
	const UnsignedInt now = TheGameLogic ? TheGameLogic->getFrame() : 0;
	if( now >= s_lastLine + 900 && theEarlyStatUpdates > 0 )
	{
		s_lastLine = now;
		DEBUG_LOG(( "EARLY LOOKS frame %u: %u partition updates, %u refused (a structure or shrub re-filed), %u recordings made early, %u used, %u looks worked out in the walk\n",
			now, theEarlyStatUpdates, theEarlyStatRefused, theEarlyStatMade, theEarlyStatUsed, theEarlyStatOwn ));
		theEarlyStatUpdates = theEarlyStatRefused = theEarlyStatMade = theEarlyStatUsed = theEarlyStatOwn = 0;
	}
#endif
}

//-----------------------------------------------------------------------------
/// (G115b) the early recording for this look, made from exactly these inputs, or NULL
static const UnsignedByte *findEarlyLook( const Object *looker, const Coord3D &where, Real howFar, Real flatRange, Int side )
{
	if( !theEarlyReady )
		return NULL;
	std::vector< std::pair< const Object *, Int > >::const_iterator it =
		std::lower_bound( theEarlyByLooker.begin(), theEarlyByLooker.end(), std::make_pair( looker, (Int)-1 ) );
	if( it == theEarlyByLooker.end() || it->first != looker )
		return NULL;
	const EarlyLook &e = theEarlyLooks[ it->second ];
	if( e.where.x != where.x || e.where.y != where.y || e.where.z != where.z || e.howFar != howFar || e.flatRange != flatRange
			|| e.side != side )
		return NULL;
	return &theEarlyCells[ e.offset ];
}

//-----------------------------------------------------------------------------
void PartitionManager::doBlockedShroudReveal( SightingInfo *sighting, const Object *looker, Real flatRange )
{
	Int cellCenterX, cellCenterY;
	worldToCell( sighting->m_where.x, sighting->m_where.y, &cellCenterX, &cellCenterY );
	const Int cellRadius = sightCellRadius( sighting->m_howFar );
	const Int side = 2 * cellRadius + 1;
	sighting->m_revealedCells.resize( side * side );

	// (G115b) recorded early on the helpers, from these very inputs
	const UnsignedByte *early = findEarlyLook( looker, sighting->m_where, sighting->m_howFar, flatRange, side );
	if( early != NULL )
	{
		memcpy( &sighting->m_revealedCells[0], early, (size_t)side * side );
		++theEarlyStatUsed;
		applyRecordedReveal( sighting, TRUE );
		return;
	}
	if( theEarlyReady )
		++theEarlyStatOwn;

	static std::vector<Real> heights;
	static std::vector<Real> blockHeights;
	static std::vector<Real> sightMargin;
	static std::vector<Real> steepest;
	static std::vector<Int> rowReach;
	static std::vector<UnsignedByte> before;
	heights.resize( side * side );
	blockHeights.resize( side * side );
	sightMargin.resize( side * side );
	steepest.resize( side * side );
	rowReach.resize( side );
	before.resize( side * side );
	SightWork w;
	w.heights = &heights[0];
	w.blockHeights = &blockHeights[0];
	w.sightMargin = &sightMargin[0];
	w.steepest = &steepest[0];
	w.rowReach = &rowReach[0];
	w.before = &before[0];
	recordBlockedLook( sighting->m_where, sighting->m_howFar, looker, flatRange, w, &sighting->m_revealedCells[0] );

	// 2026-12-02: the replay trace - a chosen looker's cells whose top is not the bare ground, and what stands on them
	if( replayTraceLookDetail( (UnsignedInt)looker->getID() ) )
	{
		const Object *lookerContainer = looker->getContainedBy();
		replayTrace( "BL %u (%d,%d) r%d container %u", (UnsignedInt)looker->getID(), cellCenterX, cellCenterY, cellRadius,
			lookerContainer ? (UnsignedInt)lookerContainer->getID() : 0u );
		for( Int offsetY = -cellRadius; offsetY <= cellRadius; ++offsetY )
		{
			const Int reach = rowReach[ offsetY + cellRadius ];
			const Int cellY = min( max( cellCenterY + offsetY, 0 ), m_cellCountY - 1 );
			for( Int offsetX = -reach; offsetX <= reach; ++offsetX )
			{
				const Int cellX = min( max( cellCenterX + offsetX, 0 ), m_cellCountX - 1 );
				PartitionCell *cell = getCellAt( cellX, cellY );
				const Real height = heights[ ( offsetY + cellRadius ) * side + offsetX + cellRadius ];
				if( height == cell->getHiTerrain() && !cell->hasSightBlockerCoi() )
					continue;
				char line[ 1024 ];
				Int at = snprintf( line, sizeof( line ), "BC (%d,%d) hi%.2f h%.2f n%d:", cellX, cellY, cell->getHiTerrain(), height, cell->getCoiCount() );
				for( CellAndObjectIntersection *coi = cell->getFirstCoiInCell(); coi && at < (Int)sizeof( line ) - 64; coi = coi->getNextCoi() )
				{
					const Object *obj = coi->getModule()->getObject();
					if( obj == NULL )
					{
						at += snprintf( line + at, sizeof( line ) - at, " ghost" );
						continue;
					}
					if( !obj->getTemplate()->isKindOf( KINDOF_STRUCTURE ) && !obj->getTemplate()->isKindOf( KINDOF_SHRUBBERY ) )
						continue;
					at += snprintf( line + at, sizeof( line ) - at, " %u:%.2f%s", (UnsignedInt)obj->getID(),
						obj->getPosition()->z + obj->getGeometryInfo().getMaxHeightAbovePosition(),
						Object_isAwaitingBuilder( obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ), obj->getConstructionPercent() ) ? "a" : "" );
				}
				replayTrace( "%s", line );
			}
		}
	}

	applyRecordedReveal( sighting, TRUE );
}
	
//-----------------------------------------------------------------------------
void PartitionManager::doShroudCover(Real centerX, Real centerY, Real radius, PlayerMaskType playerMask) 
{
	Int cellCenterX, cellCenterY;
	ThePartitionManager->worldToCell(centerX, centerY, &cellCenterX, &cellCenterY);

	Int cellRadius = ThePartitionManager->worldToCellDist(radius);
	if (cellRadius < 1) 
		cellRadius = 1;

	DiscreteCircle circle(cellCenterX, cellCenterY, cellRadius);

	for( Int currentIndex = ThePlayerList->getPlayerCount() - 1; currentIndex >=0; currentIndex-- )
	{
		// Object's Shroud is the one who knows about allies.  Anyone can pask a player mask to me and all
		// of those players will have an active shrouder applied to a bunch of cells
		const Player *currentPlayer = ThePlayerList->getNthPlayer( currentIndex );
		if( BitTest( playerMask, currentPlayer->getPlayerMask() ) )
		{
			circle.drawCircle(hLineAddShrouder, (void*)(intptr_t)currentIndex);
		}
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::undoShroudCover(Real centerX, Real centerY, Real radius, PlayerMaskType playerMask) 
{
	Int cellCenterX, cellCenterY;
	ThePartitionManager->worldToCell(centerX, centerY, &cellCenterX, &cellCenterY);

	Int cellRadius = ThePartitionManager->worldToCellDist(radius);
	if (cellRadius < 1) 
		cellRadius = 1;

	DiscreteCircle circle(cellCenterX, cellCenterY, cellRadius);

	for( Int currentIndex = ThePlayerList->getPlayerCount() - 1; currentIndex >=0; currentIndex-- )
	{
		const Player *currentPlayer = ThePlayerList->getNthPlayer( currentIndex );
		if( BitTest( playerMask, currentPlayer->getPlayerMask() ) )
		{
			circle.drawCircle(hLineRemoveShrouder, (void*)(intptr_t)currentIndex);
		}
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::doThreatAffect( Real centerX, Real centerY, Real radius, UnsignedInt threatVal, PlayerMaskType playerMask)
{
	Int cellCenterX, cellCenterY;
	ThePartitionManager->worldToCell(centerX, centerY, &cellCenterX, &cellCenterY);
	Real fCellCenterX = INT_TO_REAL(cellCenterX);
	Real fCellCenterY = INT_TO_REAL(cellCenterY);

	Int cellRadius = ThePartitionManager->worldToCellDist(radius);
	if (cellRadius < 1) 
		cellRadius = 1;
	if( theCellChangesKept )
	{
		keepCellChange( CHANGE_THREAT, TRUE, cellCenterX, cellCenterY, cellRadius, NULL, threatVal, playerMask );
		return;
	}

	Real fCellRadius = INT_TO_REAL(cellRadius + 1);

	DiscreteCircle circle(cellCenterX, cellCenterY, cellRadius);

	ThreatValueParms parms;
	parms.radius = fCellRadius;
	parms.threatOrValue = threatVal;
	parms.xCenter = fCellCenterX;
	parms.yCenter = fCellCenterY;

	for( Int currentIndex = ThePlayerList->getPlayerCount() - 1; currentIndex >=0; currentIndex-- )
	{
		const Player *currentPlayer = ThePlayerList->getNthPlayer( currentIndex );
		if( BitTest( playerMask, currentPlayer->getPlayerMask() ) )
		{
			parms.playerIndex = currentIndex;
			circle.drawCircle(hLineAddThreat, &parms);
		}
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::undoThreatAffect( Real centerX, Real centerY, Real radius, UnsignedInt threatVal, PlayerMaskType playerMask)
{
	Int cellCenterX, cellCenterY;
	ThePartitionManager->worldToCell(centerX, centerY, &cellCenterX, &cellCenterY);
	Real fCellCenterX = INT_TO_REAL(cellCenterX);
	Real fCellCenterY = INT_TO_REAL(cellCenterY);

	Int cellRadius = ThePartitionManager->worldToCellDist(radius);
	if (cellRadius < 1) 
		cellRadius = 1;
	if( theCellChangesKept )
	{
		keepCellChange( CHANGE_THREAT, FALSE, cellCenterX, cellCenterY, cellRadius, NULL, threatVal, playerMask );
		return;
	}

	Real fCellRadius = INT_TO_REAL(cellRadius + 1);

	DiscreteCircle circle(cellCenterX, cellCenterY, cellRadius);

	ThreatValueParms parms;
	parms.radius = fCellRadius;
	parms.threatOrValue = threatVal;
	parms.xCenter = fCellCenterX;
	parms.yCenter = fCellCenterY;

	for( Int currentIndex = ThePlayerList->getPlayerCount() - 1; currentIndex >=0; currentIndex-- )
	{
		const Player *currentPlayer = ThePlayerList->getNthPlayer( currentIndex );
		if( BitTest( playerMask, currentPlayer->getPlayerMask() ) )
		{
			parms.playerIndex = currentIndex;
			circle.drawCircle(hLineRemoveThreat, &parms);
		}
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::doValueAffect( Real centerX, Real centerY, Real radius, UnsignedInt valueVal, PlayerMaskType playerMask)
{
	Int cellCenterX, cellCenterY;
	ThePartitionManager->worldToCell(centerX, centerY, &cellCenterX, &cellCenterY);
	Real fCellCenterX = INT_TO_REAL(cellCenterX);
	Real fCellCenterY = INT_TO_REAL(cellCenterY);

	Int cellRadius = ThePartitionManager->worldToCellDist(radius);
	if (cellRadius < 1) 
		cellRadius = 1;
	if( theCellChangesKept )
	{
		keepCellChange( CHANGE_VALUE, TRUE, cellCenterX, cellCenterY, cellRadius, NULL, valueVal, playerMask );
		return;
	}

	Real fCellRadius = INT_TO_REAL(cellRadius + 1);

	DiscreteCircle circle(cellCenterX, cellCenterY, cellRadius);

	ThreatValueParms parms;
	parms.radius = fCellRadius;
	parms.threatOrValue = valueVal;
	parms.xCenter = fCellCenterX;
	parms.yCenter = fCellCenterY;

	for( Int currentIndex = ThePlayerList->getPlayerCount() - 1; currentIndex >=0; currentIndex-- )
	{
		const Player *currentPlayer = ThePlayerList->getNthPlayer( currentIndex );
		if( BitTest( playerMask, currentPlayer->getPlayerMask() ) )
		{
			parms.playerIndex = currentIndex;
			circle.drawCircle(hLineAddValue, &parms);
		}
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::undoValueAffect( Real centerX, Real centerY, Real radius, UnsignedInt valueVal, PlayerMaskType playerMask)
{
	Int cellCenterX, cellCenterY;
	ThePartitionManager->worldToCell(centerX, centerY, &cellCenterX, &cellCenterY);
	Real fCellCenterX = INT_TO_REAL(cellCenterX);
	Real fCellCenterY = INT_TO_REAL(cellCenterY);

	Int cellRadius = ThePartitionManager->worldToCellDist(radius);
	if (cellRadius < 1) 
		cellRadius = 1;
	if( theCellChangesKept )
	{
		keepCellChange( CHANGE_VALUE, FALSE, cellCenterX, cellCenterY, cellRadius, NULL, valueVal, playerMask );
		return;
	}

	Real fCellRadius = INT_TO_REAL(cellRadius + 1);

	DiscreteCircle circle(cellCenterX, cellCenterY, cellRadius);

	ThreatValueParms parms;
	parms.radius = fCellRadius;
	parms.threatOrValue = valueVal;
	parms.xCenter = fCellCenterX;
	parms.yCenter = fCellCenterY;
	
	for( Int currentIndex = ThePlayerList->getPlayerCount() - 1; currentIndex >=0; currentIndex-- )
	{
		const Player *currentPlayer = ThePlayerList->getNthPlayer( currentIndex );
		if( BitTest( playerMask, currentPlayer->getPlayerMask() ) )
		{
			parms.playerIndex = currentIndex;
			circle.drawCircle(hLineRemoveValue, &parms);
		}
	}
}

//-----------------------------------------------------------------------------
void PartitionManager::getCellCenterPos(Int x, Int y, Real& xx, Real& yy)
{
	DEBUG_ASSERTCRASH(x >= 0 && y >= 0, ("hmm, invalid cell"));
	Real half = m_cellSize*0.5f;
	xx = m_worldExtents.lo.x + (x * m_cellSize) + half;
	yy = m_worldExtents.lo.y + (y * m_cellSize) + half;
}

//-----------------------------------------------------------------------------
#ifdef PM_CACHE_TERRAIN_HEIGHT

	struct TerrainExtremeData
	{
		Real* minZ;
		Real* maxZ;
		Coord2D* minZPos;
		Coord2D* maxZPos;
		Bool isValid;
	};

static Int checkTerrainExtreme(PartitionCell* cell, void* userData)
{
	TerrainExtremeData* data = (TerrainExtremeData*)userData;
	
	data->isValid = true;

	Real tmp;

	if (data->minZ)
	{
		tmp = cell->getLoTerrain();
		if (tmp < *data->minZ ) 
		{
			*data->minZ = tmp;
			if (data->minZPos)
			{
				cell->getCellCenterPos(data->minZPos->x, data->minZPos->y);
			}
		}
	}

	if (data->maxZ)
	{
		tmp = cell->getHiTerrain();
		if (tmp > *data->maxZ ) 
		{
			*data->maxZ = tmp;
			if (data->maxZPos)
			{
				cell->getCellCenterPos(data->maxZPos->x, data->maxZPos->y);
			}
		}
	}

	return 0;	// zero to continue
}
#endif

//-----------------------------------------------------------------------------
#ifdef PM_CACHE_TERRAIN_HEIGHT
Bool PartitionManager::estimateTerrainExtremesAlongLine(const Coord3D& pos, const Coord3D& posOther, Real* minZ, Real* maxZ, Coord2D* minZPos, Coord2D* maxZPos)
{
	TerrainExtremeData data;
	data.minZ = minZ;
	data.maxZ = maxZ;
	data.minZPos = minZPos;
	data.maxZPos = maxZPos;
	data.isValid = false;
	if (minZ) *minZ = HUGE_DIST;
	if (maxZ) *maxZ = -HUGE_DIST;
	iterateCellsAlongLine(pos, posOther, checkTerrainExtreme, &data);
	return data.isValid;
}
#endif

//-----------------------------------------------------------------------------
// Uses Bresenham line algorithm from www.gamedev.net.
Int PartitionManager::iterateCellsAlongLine(const Coord3D& pos, const Coord3D& posOther, CellAlongLineProc proc, void* userData)
{
	ICoord2D start, end, delta;
	Int x, y;
	Int xinc1, xinc2;
	Int yinc1, yinc2;
	Int den, num, numadd;
	Int numpixels;

	worldToCell(pos.x, pos.y, &start.x, &start.y);
	worldToCell(posOther.x, posOther.y, &end.x, &end.y);

	delta.x = abs(end.x - start.x);			// The difference between the x's
	delta.y = abs(end.y - start.y);			// The difference between the y's
	x = start.x;												// Start x off at the first pixel
	y = start.y;												// Start y off at the first pixel

	if (end.x >= start.x)								// The x-values are increasing
	{
		xinc1 = 1;
		xinc2 = 1;
	}
	else																// The x-values are decreasing
	{
		xinc1 = -1;
		xinc2 = -1;
	}

	if (end.y >= start.y)               // The y-values are increasing
	{
		yinc1 = 1;
		yinc2 = 1;
	}
	else																// The y-values are decreasing
	{
		yinc1 = -1;
		yinc2 = -1;
	}
	Bool checkY = true;
	if (delta.x >= delta.y)							// There is at least one x-value for every y-value
	{
		xinc1 = 0;												// Don't change the x when numerator >= denominator
		yinc2 = 0;												// Don't change the y for every iteration
		den = delta.x;
		num = delta.x / 2;
		numadd = delta.y;
		numpixels = delta.x;							// There are more x-values than y-values
	}
	else																// There is at least one y-value for every x-value
	{
		checkY = false;
		xinc2 = 0;												// Don't change the x for every iteration
		yinc1 = 0;												// Don't change the y when numerator >= denominator
		den = delta.y;
		num = delta.y / 2;
		numadd = delta.x;
		numpixels = delta.y;							// There are more y-values than x-values
	}

	for (Int curpixel = 0; curpixel <= numpixels; curpixel++)
	{
		PartitionCell* cell = ThePartitionManager->getCellAt(x, y);	// might be null if off the edge
		DEBUG_ASSERTCRASH(cell != NULL, ("off the map"));
		if (cell)
		{
			Int ret = (*proc)(cell, userData);
			if (ret != 0)
				return ret;	// bail early
		}

		num += numadd;										// Increase the numerator by the top of the fraction
		if (num >= den)										// Check if numerator >= denominator
		{
			num -= den;											// Calculate the new numerator value
			x += xinc1;											// Change the x as appropriate
			y += yinc1;											// Change the y as appropriate
		}
		x += xinc2;												// Change the x as appropriate
		y += yinc2;												// Change the y as appropriate
	}
	
	return 0;
}

//-----------------------------------------------------------------------------
Int PartitionManager::iterateCellsBreadthFirst(const Coord3D *pos, CellBreadthFirstProc proc, void *userData)
{
	// starting at pos, iterate the cells in the following manner:
	// left, up, right, down
	// using Breadth-first search.
	// Call proc on each cell, and if it returns non-zero, then return the cell index
	// -1 means error, but we should add a define later for this.

	Int cellX, cellY;
	ThePartitionManager->worldToCell(pos->x, pos->y, &cellX, &cellY);
	
	// Note, bool. not Bool, cause bool will cause this to be a bitfield.
	std::vector<bool> bitField;
	Int cellCount = m_cellCountX * m_cellCountY;
	bitField.resize(cellCount);
	// 0 means not done, 1 means done.

	for (Int i = 0; i < cellCount; ++i) {
		bitField[i] = false;
	}

	std::queue<PartitionCell *> cellQ;

	// mark the starting cell done
	bitField[cellY * m_cellCountX + cellX] = true;
	cellQ.push(&m_cells[cellY * m_cellCountX + cellX]);

	Int curX = cellX;
	Int curY = cellY;
	while (!cellQ.empty()) {
		// first, add the neighbors
		// left
		if (curX - 1 >= 0) {
			if (!bitField[curY * m_cellCountX + curX - 1]) {
				bitField[curY * m_cellCountX + curX - 1] = true;
				cellQ.push(&m_cells[curY * m_cellCountX + curX - 1]);
			}
		}

		// top
		if (curY - 1 >= 0) {
			if (!bitField[(curY - 1) * m_cellCountX + curX]) {
				bitField[(curY - 1) * m_cellCountX + curX] = true;
				cellQ.push(&m_cells[(curY - 1) * m_cellCountX + curX]);
			}
		}

		// right
		if (curX + 1 < m_cellCountX) {
			if (!bitField[curY * m_cellCountX + curX + 1]) {
				bitField[curY * m_cellCountX + curX + 1] = true;
				cellQ.push(&m_cells[curY * m_cellCountX + curX + 1]);
			}
		}

		// bottom
		if (curY + 1 > 0) {
			if (!bitField[(curY + 1) * m_cellCountX + curX]) {
				bitField[(curY + 1) * m_cellCountX + curX] = true;
				cellQ.push(&m_cells[(curY + 1) * m_cellCountX + curX]);
			}
		}

		// now process the current top.
		PartitionCell *curCell = cellQ.front();
		cellQ.pop();
		curX = curCell->getCellX();
		curY = curCell->getCellY();

		if ((proc)(curCell, userData) != 0)
			return (curCell->getCellY() * m_cellCountX + curCell->getCellX());
	}

	return -1;
}

//-----------------------------------------------------------------------------
static Real calcDist2D(Real x1, Real y1, Real x2, Real y2)
{
	return sqrtf(sqr(x1-x2) + sqr(y1-y2));
}

//-----------------------------------------------------------------------------
Bool PartitionManager::isClearLineOfSightTerrain(const Object* obj, const Coord3D& objPos, const Object* other, const Coord3D& otherPos)
{
	Coord3D pos, posOther;
	
	if (obj)
	{
		pos = *obj->getPosition();
		// note that we want to measure from the top of the collision
		// shape, not the bottom! (most objects have eyes a lot closer
		// to their head than their feet. if we have really odd critters
		// with eye-feet, we'll need to change this assumption.)
		pos.z += obj->getGeometryInfo().getMaxHeightAbovePosition();
	}
	else
	{
		pos = objPos;
	}

	if (other)
	{
		posOther = *other->getPosition();
		// note that we want to measure from the top of the collision
		// shape, not the bottom! (most objects have eyes a lot closer
		// to their head than their feet. if we have really odd critters
		// with eye-feet, we'll need to change this assumption.)
		posOther.z += other->getGeometryInfo().getMaxHeightAbovePosition();
	}
	else
	{
		posOther = otherPos;
	}

#ifdef NO_BAD_AND_INACCURATE
/*
	This looks tempting, and in theory would be better than the below code; however, it
	is not (yet) accurate enough for our targeting needs. what we really need to do is add a Bresenham
	line iterator to the TerrainLogic itself, which would probably suffice. Until then, this code is
	left in as an example of what NOT to do. (srj)
*/
	Real maxZ;
	Coord2D maxZPos;
	Bool valid = estimateTerrainExtremesAlongLine(pos, posOther, NULL, &maxZ, NULL, &maxZPos);
	DEBUG_ASSERTCRASH(valid, ("this should never happen unless both positions are off-map"));
	if (!valid)
		return true;

	Real terrainAtHighPoint = maxZ;

	Real totalDist2D = calcDist2D(pos.x, pos.y, posOther.x, posOther.y);
	Real terrainDist2D = calcDist2D(pos.x, pos.y, maxZPos.x, maxZPos.y);
	
	const Real TINY_DIST = 0.01f;
	Real percent = (totalDist2D > TINY_DIST) ? (terrainDist2D / totalDist2D) : 0.0f;
	if (percent < 0.0f) percent = 0.0f;
	if (percent > 1.0f) percent = 1.0f;

	Real lineOfSightAtHighPoint = pos.z + (posOther.z - pos.z) * percent;

	// if terrainAtHighPoint > lineOfSightAtHighPoint, we can't see.
	// add a little fudge to account for slop.
	const Real LOS_FUDGE = 0.5f;
	if (terrainAtHighPoint > lineOfSightAtHighPoint + LOS_FUDGE)
	{
		//DEBUG_LOG(("isClearLineOfSightTerrain fails\n"));
		return false;
	}

	return true;

#else
	return TheTerrainLogic->isClearLineOfSight(pos, posOther);
#endif
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void PartitionManager::crc( Xfer *xfer )
{

	for (Int i=0; i<m_totalCellCount; ++i)
	{
		m_cells[i].crc(xfer);
	}

}  // end crc

// ------------------------------------------------------------------------------------------------
/** (G86f) PartitionManager.h */
// ------------------------------------------------------------------------------------------------
void PartitionManager::crcCells( Xfer *xfer, Int from, Int to )
{
	if( from < 0 )
		from = 0;
	if( to > m_totalCellCount )
		to = m_totalCellCount;
	for( Int i = from; i < to; ++i )
		m_cells[ i ].crc( xfer );
}

// ------------------------------------------------------------------------------------------------
/** Xfer Method
	* Version Info:
	* 1: Initial version
	* 2: m_pendingUndoShroudReveals stores Unlooks waiting to happen.
	* 3: the cells are kept as saved through the update that ends the load
	* 4: 2026-11-21: the master list, each object's last fill and the dirty list
	*/
// ------------------------------------------------------------------------------------------------
/* (G216) The cells' fog in a rewind point, packed.  A cell keeps three numbers a player, and a big match has 168,000
	 cells: 65 MB with 56 players, 103 MB with 100, a third of every rewind point, written out and copied twice more
	 every half minute, while nearly every cell holds just what the cell before it holds.  Now a cell is written as what
	 differs from the one before it (the first from nothing), one byte telling which:
		 0 to 127			1 to 128 cells more, each like the one before
		 128 to 254		1 to 127 players' numbers differ, each its player and the three numbers after it
		 255					every player's three numbers
	 Only a rewind point and a quick save are written so (TheCheckpointSaving); everything else that goes through xfer,
	 the checksums of the game's truth with it, reads the cells one after the other as before. */
extern thread_local Bool TheCheckpointSaving;		// GameState.cpp
enum { PACKED_NUMBERS = 1 + 2 * sizeof( Short ) + sizeof( Short ) };		///< a player, his shroud's two numbers, his air lookers

/// `first`: the map's own first cell, held against nothing; else the cells begin at one that differs from the one before it, held against that
static void packCellsFog( const ShroudLevel *shroud, const Short *air, Int cells, Int slots, std::vector< char > &out, Bool first = TRUE )
{
	out.clear();
	std::vector< ShroudLevel > nothing( slots );
	std::vector< Short > noAir( slots, 0 );
	memset( &nothing[ 0 ], 0, sizeof( ShroudLevel ) * slots );
	const ShroudLevel *before = first ? &nothing[ 0 ] : shroud - slots;
	const Short *airBefore = first ? &noAir[ 0 ] : air - slots;
	const size_t shroudBytes = sizeof( ShroudLevel ) * slots, airBytes = sizeof( Short ) * slots;
	Int run = 0;
	auto writeRun = [ & ]()
	{
		if( run > 0 )
			out.push_back( (char)(UnsignedByte)( run - 1 ) );
		run = 0;
	};
	Int differ[ MAX_PLAYER_COUNT ];
	for( Int i = 0; i < cells; ++i, before = shroud, airBefore = air, shroud += slots, air += slots )
	{
		if( memcmp( shroud, before, shroudBytes ) == 0 && memcmp( air, airBefore, airBytes ) == 0 )
		{
			if( ++run == 128 )
				writeRun();
			continue;
		}
		writeRun();
		Int count = 0;
		for( Int p = 0; p < slots; ++p )
			if( memcmp( &shroud[ p ], &before[ p ], sizeof( ShroudLevel ) ) != 0 || air[ p ] != airBefore[ p ] )
				differ[ count++ ] = p;
		if( count <= 127 && count * (Int)PACKED_NUMBERS < (Int)( shroudBytes + airBytes ) )
		{
			const size_t at = out.size();
			out.resize( at + 1 + count * PACKED_NUMBERS );
			char *to = &out[ at ];
			*to++ = (char)(UnsignedByte)( 127 + count );
			for( Int k = 0; k < count; ++k )
			{
				const Int p = differ[ k ];
				*to++ = (char)(UnsignedByte)p;
				memcpy( to, &shroud[ p ], sizeof( ShroudLevel ) );
				to += sizeof( ShroudLevel );
				memcpy( to, &air[ p ], sizeof( Short ) );
				to += sizeof( Short );
			}
		}
		else
		{
			const size_t at = out.size();
			out.resize( at + 1 + shroudBytes + airBytes );
			out[ at ] = (char)(UnsignedByte)255;
			memcpy( &out[ at + 1 ], shroud, shroudBytes );
			memcpy( &out[ at + 1 + shroudBytes ], air, airBytes );
		}
	}
	writeRun();
}

/// the cells' numbers from packCellsFog's bytes, slots players' worth, into cells of stride players' each; FALSE when they are no whole map's
static Bool unpackCellsFog( const std::vector< char > &in, ShroudLevel *shroud, Short *air, Int cells, Int slots, Int stride )
{
	std::vector< ShroudLevel > level( slots );
	std::vector< Short > lookers( slots, 0 );
	memset( &level[ 0 ], 0, sizeof( ShroudLevel ) * slots );
	const size_t shroudBytes = sizeof( ShroudLevel ) * slots, airBytes = sizeof( Short ) * slots;
	size_t at = 0;
	Int cell = 0;
	while( cell < cells )
	{
		if( at >= in.size() )
			return FALSE;
		const Int what = (UnsignedByte)in[ at++ ];
		Int many = 1;
		if( what < 128 )
			many = what + 1;
		else if( what < 255 )
		{
			const Int count = what - 127;
			if( at + count * PACKED_NUMBERS > in.size() )
				return FALSE;
			for( Int k = 0; k < count; ++k, at += PACKED_NUMBERS )
			{
				const Int p = (UnsignedByte)in[ at ];
				if( p >= slots )
					return FALSE;
				memcpy( &level[ p ], &in[ at + 1 ], sizeof( ShroudLevel ) );
				memcpy( &lookers[ p ], &in[ at + 1 + sizeof( ShroudLevel ) ], sizeof( Short ) );
			}
		}
		else
		{
			if( at + shroudBytes + airBytes > in.size() )
				return FALSE;
			memcpy( &level[ 0 ], &in[ at ], shroudBytes );
			memcpy( &lookers[ 0 ], &in[ at + shroudBytes ], airBytes );
			at += shroudBytes + airBytes;
		}
		if( cell + many > cells )
			return FALSE;
		for( ; many > 0; --many, ++cell )
		{
			memcpy( shroud + (size_t)cell * stride, &level[ 0 ], shroudBytes );
			memcpy( air + (size_t)cell * stride, &lookers[ 0 ], airBytes );
		}
	}
	return at == in.size();
}

/* (G355) The packing was the longest piece of a save that one thread did alone, 16 of the 17 milliseconds the others needed for all the rest.
	 A cell that differs from the one before it ends the run there, so what is packed from it on is the same whoever packed the cells before:
	 the pieces begin at such cells and lie one behind the other as if one thread had written them. */
enum { FOG_PIECES_MOST = 16 };
static std::vector< char > s_fogPieces[ FOG_PIECES_MOST ];		///< kept, so their room is used again
static std::atomic< Int > s_fogPiecesPacked( 0 );							///< how many are there for the save being written

void PartitionManager::packFogForSave( Int piece, Int pieces )
{
	const Int slots = PartitionCell::s_playerSlots;
	auto beginning = [ & ]( Int which ) -> Int
	{
		if( which == 0 )
			return 0;
		if( which >= pieces )
			return m_totalCellCount;
		Int cell = MAX( (Int)( (Int64)m_totalCellCount * which / pieces ), 1 );
		while( cell < m_totalCellCount
				&& memcmp( m_cellShroud + (size_t)cell * slots, m_cellShroud + (size_t)( cell - 1 ) * slots, sizeof( ShroudLevel ) * slots ) == 0
				&& memcmp( m_cellAirLookers + (size_t)cell * slots, m_cellAirLookers + (size_t)( cell - 1 ) * slots, sizeof( Short ) * slots ) == 0 )
			++cell;
		return cell;
	};
	const Int from = beginning( piece ), to = beginning( piece + 1 );
	if( from < to )
		packCellsFog( m_cellShroud + (size_t)from * slots, m_cellAirLookers + (size_t)from * slots, to - from, slots, s_fogPieces[ piece ], piece == 0 );
	else
		s_fogPieces[ piece ].clear();
	s_fogPiecesPacked.fetch_add( 1 );
}

void PartitionManager::xferCellsPacked( Xfer *xfer )
{
	UnsignedByte slots = (UnsignedByte)PartitionCell::s_playerSlots;
	xfer->xferUnsignedByte( &slots );
	if( slots == 0 || slots > PartitionCell::s_playerSlots )
	{
		DEBUG_CRASH(( "PartitionManager::xferCellsPacked - %d players' worth is more than this game has\n", slots ));
		throw SC_INVALID_DATA;
	}
	static thread_local std::vector< char > s_packed;		// kept, so its room is used again
	Int bytes = 0;
	const Bool loading = xfer->getXferMode() == XFER_LOAD;
	if( !loading )
	{
		const Int pieces = s_fogPiecesPacked.exchange( 0 );
		if( pieces > 0 )		// (G355)
		{
			s_packed.clear();
			for( Int piece = 0; piece < pieces; ++piece )
				s_packed.insert( s_packed.end(), s_fogPieces[ piece ].begin(), s_fogPieces[ piece ].end() );
		}
		else
			packCellsFog( m_cellShroud, m_cellAirLookers, m_totalCellCount, slots, s_packed );
		bytes = (Int)s_packed.size();
		/* a test only, "65:1" in ZH_REPLAY_AUTOTEST: the bytes read back at once and held against the cells */
		static Int s_check = -1;
		if( s_check < 0 )
			s_check = GameLogic_autoTestCode( 65, NULL ) ? 1 : 0;
		if( s_check == 1 )
		{
			const size_t numbers = (size_t)m_totalCellCount * slots;
			std::vector< ShroudLevel > shroud( numbers );
			std::vector< Short > air( numbers );
			const Bool whole = unpackCellsFog( s_packed, &shroud[ 0 ], &air[ 0 ], m_totalCellCount, slots, slots );
			const Bool same = whole && memcmp( &shroud[ 0 ], m_cellShroud, numbers * sizeof( ShroudLevel ) ) == 0
				&& memcmp( &air[ 0 ], m_cellAirLookers, numbers * sizeof( Short ) ) == 0;
			DEBUG_LOG(( "CELLS' FOG PACKED frame %u: %d cells of %d players in %.2f MB, %.2f MB before; read back %s\n",
				TheGameLogic ? TheGameLogic->getFrame() : 0, m_totalCellCount, (Int)slots, bytes / ( 1024.0 * 1024.0 ),
				(double)numbers * ( sizeof( ShroudLevel ) + sizeof( Short ) ) / ( 1024.0 * 1024.0 ), same ? "the same" : "NOT THE SAME" ));
		}
	}
	xfer->xferInt( &bytes );
	if( bytes < 1 || bytes > m_totalCellCount * ( 1 + (Int)slots * (Int)( sizeof( ShroudLevel ) + sizeof( Short ) ) ) )
		throw SC_INVALID_DATA;
	if( loading )
		s_packed.resize( bytes );
	xfer->xferUser( &s_packed[ 0 ], bytes );
	if( loading && !unpackCellsFog( s_packed, m_cellShroud, m_cellAirLookers, m_totalCellCount, slots, PartitionCell::s_playerSlots ) )
	{
		DEBUG_CRASH(( "PartitionManager::xferCellsPacked - the cells' fog in this save is not a whole map's\n" ));
		throw SC_INVALID_DATA;
	}
}

void PartitionManager::xfer( Xfer *xfer )
{

	// version (5: 2026-12-02, the cells' kept ground heights - see m_terrainChangedSinceInit)
	// (6: G216, the cells' fog packed, in a rewind point and a quick save only)
	XferVersion currentVersion = xfer->getXferMode() == XFER_LOAD || ( xfer->getXferMode() == XFER_SAVE && TheCheckpointSaving ) ? 6 : 5;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// version 3 writes nothing new: it says the objects carry their threat and value (Object 12)
	if( xfer->getXferMode() == XFER_LOAD )
		m_cellsFromSave = version >= 3;

	// cell size information
	Real cellSize = m_cellSize;
	xfer->xferReal( &cellSize );

	//
	// cell size should match what we have allocated in the partition manager, if it doesn't
	// we need to increment the version here and edit this code to be able to load
	// the old cell size if changed after we release
	//
	if( cellSize != m_cellSize )
	{

		DEBUG_CRASH(( "Partition cell size has changed, this save game file is invalid\n" ));
		throw SC_INVALID_DATA;

	}  // end if

	// cell count
	Int totalCellCount = m_totalCellCount;
	xfer->xferInt( &totalCellCount );
	
	// total cell count better match what we have allocated for cells in the partition manager
	if( totalCellCount != m_totalCellCount )
	{

		DEBUG_CRASH(( "Partition total cell count mismatch %d, should be %d\n",
									totalCellCount, m_totalCellCount ));
		throw SC_INVALID_DATA;

	}  // end if

	// xfer each cell information
	if( version >= 6 )
		xferCellsPacked( xfer );		// (G216)
	PartitionCell *cell;
	for( Int i = 0; version < 6 && i < totalCellCount; ++i )
	{

		// get this partition cell
		cell = &m_cells[ i ];

		// xfer the data for this cell
		xfer->xferSnapshot( cell );

	}  // end for i

	// when loading tell the partition manager to rethink and refresh all shroud information
	if( xfer->getXferMode() == XFER_LOAD )
	{

		// tell partition manager to re-evaluate shroud things when next asked
		m_updatedSinceLastReset = FALSE;

		// refresh the shroud for the local player which will update the radar and everything
		refreshShroudForLocalPlayer();

	}  // end if

	if( version >= 2 )
	{
		Int queueSize = m_pendingUndoShroudReveals.size();
		xfer->xferInt(&queueSize);
		// This xfer thing is still cool.  On save, I just wrote the number of elements.  On load, the first line 
		// above was a decoy, and the second found out the size.

		if(xfer->getXferMode() == XFER_LOAD)
		{
			// have to remove this assert, because during load there is a setTeam call for each guy on a sub-team, and that results 
			// in a queued unlook, so we actually have stuff in here at the start.  I am fairly certain that setTeam should wait
			// until loadPostProcess, but I ain't gonna change it now.
//			DEBUG_ASSERTCRASH(m_pendingUndoShroudReveals.size() == 0, ("At load, we appear to not be in a reset state.") );

			// I have to split this up though, since on Load I need to make new instances.
			for( Int infoIndex = 0; infoIndex < queueSize; infoIndex++ )
			{
				SightingInfo *newInfo = newInstance(SightingInfo);
				xfer->xferSnapshot(newInfo);
				insertByUndoFrame( m_pendingUndoShroudReveals, newInfo );
			}
		}
		else
		{
			for( Int infoIndex = 0; infoIndex < queueSize; infoIndex++ )
				xfer->xferSnapshot(m_pendingUndoShroudReveals[infoIndex]);
		}

	}
	else
	{
		// Version 1 save games will just not have any SightingInfos in the queue to be undone.
	}

	// 2026-11-21: how the objects sit in the partition (see m_loadedLayout)
	if( version >= 4 )
	{
		if( xfer->getXferMode() == XFER_LOAD )
		{
			m_loadedLayout.clear();
			m_loadedDirty.clear();
		}

		Int layoutCount = 0;
		if( xfer->getXferMode() != XFER_LOAD )
		{
			for( PartitionData *mod = m_moduleList; mod; mod = mod->getNext() )
				if( mod->getObject() )
					++layoutCount;
		}
		xfer->xferInt( &layoutCount );
		if( layoutCount < 0 )
			throw SC_INVALID_DATA;
		if( xfer->getXferMode() == XFER_LOAD )
		{
			for( Int i = 0; i < layoutCount; ++i )
			{
				LoadedLayoutEntry entry;
				xfer->xferObjectID( &entry.id );
				xfer->xferUnsignedInt( &entry.stamp );
				entry.pos.zero();
				entry.angle = 0.0f;
				if( entry.stamp != 0 )
				{
					xfer->xferCoord3D( &entry.pos );
					xfer->xferReal( &entry.angle );
				}
				m_loadedLayout.push_back( entry );
			}
		}
		else
		{
			for( PartitionData *mod = m_moduleList; mod; mod = mod->getNext() )
			{
				if( mod->getObject() == NULL )
					continue;
				ObjectID id = mod->getObject()->getID();
				UnsignedInt stamp = mod->friend_getFillStamp();
				xfer->xferObjectID( &id );
				xfer->xferUnsignedInt( &stamp );
				if( stamp != 0 )
				{
					Coord3D pos = *mod->friend_getFillPos();
					Real angle = mod->friend_getFillAngle();
					xfer->xferCoord3D( &pos );
					xfer->xferReal( &angle );
				}
			}
		}

		Int dirtyCount = 0;
		if( xfer->getXferMode() != XFER_LOAD )
		{
			for( PartitionData *mod = m_dirtyModules; mod; mod = mod->friend_getNextDirty() )
				if( mod->getObject() )
					++dirtyCount;
		}
		xfer->xferInt( &dirtyCount );
		if( dirtyCount < 0 )
			throw SC_INVALID_DATA;
		if( xfer->getXferMode() == XFER_LOAD )
		{
			for( Int i = 0; i < dirtyCount; ++i )
			{
				ObjectID id = INVALID_ID;
				Int status = 0;
				xfer->xferObjectID( &id );
				xfer->xferInt( &status );
				m_loadedDirty.push_back( std::make_pair( id, status ) );
			}
		}
		else
		{
			for( PartitionData *mod = m_dirtyModules; mod; mod = mod->friend_getNextDirty() )
			{
				if( mod->getObject() == NULL )
					continue;
				ObjectID id = mod->getObject()->getID();
				Int status = mod->friend_getDirtyStatus();
				xfer->xferObjectID( &id );
				xfer->xferInt( &status );
			}
		}

		UnsignedInt fillCount = m_fillCount;
		xfer->xferUnsignedInt( &fillCount );
		if( xfer->getXferMode() == XFER_LOAD )
		{
			m_loadedFillCount = fillCount;
			m_loadedLayoutPending = TRUE;
		}
	}
	else if( xfer->getXferMode() == XFER_LOAD )
	{
		m_loadedLayout.clear();
		m_loadedDirty.clear();
		m_loadedLayoutPending = FALSE;
	}

	// 2026-12-02 (5): the cells whose ground changed since the partition was set up, with the heights they
	// keep, and a hash of every cell's two heights; loadPostProcess puts them back
	if( version >= 5 )
	{
		UnsignedInt hash = 0;
		Int changed = 0;
		if( xfer->getXferMode() != XFER_LOAD )
		{
			hash = terrainCacheHash();
			for( size_t i = 0; i < m_terrainChangedSinceInit.size(); ++i )
				if( m_terrainChangedSinceInit[ i ] )
					++changed;
		}
		xfer->xferUnsignedInt( &hash );
		xfer->xferInt( &changed );
		if( changed < 0 || changed > m_totalCellCount )
			throw SC_INVALID_DATA;
		if( xfer->getXferMode() == XFER_LOAD )
		{
			m_loadedTerrainCells.resize( changed );
			for( Int i = 0; i < changed; ++i )
			{
				xfer->xferInt( &m_loadedTerrainCells[ i ].index );
				xfer->xferReal( &m_loadedTerrainCells[ i ].loZ );
				xfer->xferReal( &m_loadedTerrainCells[ i ].hiZ );
			}
			m_loadedTerrainHash = hash;
			m_terrainCachePending = TRUE;
			m_terrainCacheFromGround = FALSE;
		}
		else
		{
			for( Int i = 0; i < m_totalCellCount && i < (Int)m_terrainChangedSinceInit.size(); ++i )
			{
				if( !m_terrainChangedSinceInit[ i ] )
					continue;
				Int index = i;
				Real loZ = 0.0f, hiZ = 0.0f;
#ifdef PM_CACHE_TERRAIN_HEIGHT
				loZ = m_cells[ i ].getLoTerrain();
				hiZ = m_cells[ i ].getHiTerrain();
#endif
				xfer->xferInt( &index );
				xfer->xferReal( &loZ );
				xfer->xferReal( &hiZ );
			}
		}
	}
	else if( xfer->getXferMode() == XFER_LOAD )
	{
		// an older save says nothing of it: a game whose border has moved worked its cells out again from the ground
		// of that moment, nearer the ground the save brings back than the map's own; one whose border never moved
		// kept the map's, which the load has already
		m_loadedTerrainCells.clear();
		m_terrainCachePending = FALSE;
		m_terrainCacheFromGround = TheTerrainLogic && TheTerrainLogic->getActiveBoundary() != 0;
	}

}  // end xfer

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void PartitionManager::loadPostProcess( void )
{
	forgetQueriesAhead();		// (G134) the searches come back in their own time
	m_rwDriftKnown = FALSE;		// (G93) a load's objects stand where the save had them, filled where it had them filled


	// 2026-12-02: the cells' kept ground heights as the match had them (see m_terrainChangedSinceInit).
	// Every block is in by now, the save's ground heights (TerrainVisual) with them.
#ifdef PM_CACHE_TERRAIN_HEIGHT
	if( ( m_terrainCachePending || m_terrainCacheFromGround ) && m_cells != NULL )
	{
		for( Int x = 0; x < m_cellCountX; ++x )
		{
			for( Int y = 0; y < m_cellCountY; ++y )
			{
				Real loZ, hiZ;
				calcHeights( m_worldExtents, m_cellSize, x, y, loZ, hiZ );
				getCellAt( x, y )->friend_setTerrainHeights( loZ, hiZ );
			}
		}
		m_terrainChangedSinceInit.assign( m_totalCellCount, 0 );
		if( m_terrainCachePending )
		{
			Int outside = 0;
			for( size_t i = 0; i < m_loadedTerrainCells.size(); ++i )
			{
				const LoadedTerrainCell &one = m_loadedTerrainCells[ i ];
				if( one.index < 0 || one.index >= m_totalCellCount )
				{
					++outside;
					continue;
				}
				m_cells[ one.index ].friend_setTerrainHeights( one.loZ, one.hiZ );
				m_terrainChangedSinceInit[ one.index ] = 1;
			}
			const UnsignedInt hash = terrainCacheHash();
			if( hash != m_loadedTerrainHash || outside != 0 )
				DEBUG_LOG(( "PartitionManager::loadPostProcess - the cells' ground heights (hash %08X, %d cells kept) are not the saved game's (%08X)%s\n",
					hash, (Int)m_loadedTerrainCells.size(), m_loadedTerrainHash, outside ? ", some kept cells outside the map" : "" ));
		}
		else
			DEBUG_LOG(( "PartitionManager::loadPostProcess - an older save after a border move: every cell's ground heights from the save's ground\n" ));
	}
#endif
	m_terrainCachePending = FALSE;
	m_terrainCacheFromGround = FALSE;
	m_loadedTerrainCells.clear();

}  // end loadPostProcess

//-----------------------------------------------------------------------------
/** 2026-12-02: the ground in a world rectangle changed (a building flattened it, a crater dug it): the cells
	* whose kept heights could take any of it in are marked.  A cell's heights are sampled over its whole square,
	* edges included, and the ground between two grid points is drawn from both, so the rectangle is the changed
	* grid points' reach; a cell marked that did not change only costs a few bytes in a save. */
void PartitionManager::noteTerrainChanged( Real loX, Real loY, Real hiX, Real hiY )
{
	if( m_cells == NULL || m_terrainChangedSinceInit.size() != (size_t)m_totalCellCount )
		return;
	Int x0, y0, x1, y1;
	worldToCell( loX, loY, &x0, &y0 );
	worldToCell( hiX, hiY, &x1, &y1 );
	// a sample on a cell's far edge belongs to the next cell's square as well
	--x0;
	--y0;
	x0 = max( x0, 0 );
	y0 = max( y0, 0 );
	x1 = min( x1, m_cellCountX - 1 );
	y1 = min( y1, m_cellCountY - 1 );
	for( Int y = y0; y <= y1; ++y )
		for( Int x = x0; x <= x1; ++x )
			m_terrainChangedSinceInit[ y * m_cellCountX + x ] = 1;
}

//-----------------------------------------------------------------------------
UnsignedInt PartitionManager::terrainCacheHash( void ) const
{
	UnsignedInt hash = 2166136261u;
#ifdef PM_CACHE_TERRAIN_HEIGHT
	for( Int i = 0; i < m_totalCellCount; ++i )
	{
		const Real heights[ 2 ] = { m_cells[ i ].getLoTerrain(), m_cells[ i ].getHiTerrain() };
		hash = traceHashBytes( hash, heights, sizeof( heights ) );
	}
#endif
	return hash;
}

//-----------------------------------------------------------------------------
Real PartitionManager::getGroundOrStructureHeight(Real posx, Real posy)
{
	// get the terrain height
	Real terrainHeightHere = TheTerrainLogic->getGroundHeight( posx, posy );

	// scan all objects in the radius of our extent and find the tallest height among them
	PartitionFilterAcceptByKindOf filter1( MAKE_KINDOF_MASK( KINDOF_STRUCTURE ), KINDOFMASK_NONE );
	PartitionFilter *filters[] = { &filter1, NULL };
  Coord3D pos;
  pos.x = posx;
  pos.y = posy;
  pos.z = terrainHeightHere;
	const Real RANGE = 1.0f;
	ObjectIterator *iter = iterateObjectsInRange( &pos, RANGE, FROM_BOUNDINGSPHERE_2D, filters );
	MemoryPoolObjectHolder hold( iter );

	Real tallestHeight = 0.0f;
	Real thisHeight;
	for( Object* obj = iter->first(); obj; obj = iter->next() )
	{
		// store the height of the tallest object under us
		thisHeight = obj->getGeometryInfo().getMaxHeightAbovePosition();
		if( thisHeight > tallestHeight )
			tallestHeight = thisHeight;

	}
		
  return terrainHeightHere + tallestHeight;
}

//-------------------------------------------------------------------------------------------------
void PartitionManager::getMostValuableLocation( Int playerIndex, UnsignedInt whichPlayerTypes, ValueOrThreat valType, Coord3D *outLocation )
{
	if (!outLocation)
		return;

	PlayerMaskType playerMask = ThePlayerList->getPlayersWithRelationship(playerIndex, whichPlayerTypes);
	if (playerMask == 0)
		return;

	Int cellCount = m_cellCountX * m_cellCountY;
	
	PlayerMaskType allPlayerMasks[MAX_PLAYER_COUNT] = { 0 };
	Int totalPlayerCount = ThePlayerList->getPlayerCount();
	
	Int i;
	for (i = 0; i < totalPlayerCount; ++i) {
		Player *player = ThePlayerList->getNthPlayer(i);
		if (!player) {
			continue;
		}

		allPlayerMasks[i] = player->getPlayerMask();
	}

	Int greatestValueCell = -1;
	Int maxCellValue = -1;
	for (i = 0; i < cellCount; ++i) {
		Int cellValue = 0;

		for (Int player = 0; player < ThePlayerList->getPlayerSlotCount(); ++player) {
			if (BitTest(allPlayerMasks[player], playerMask)) {
				if (valType == VOT_CashValue) {
					cellValue += m_cells[i].getCashValue(player);
				} else {
					cellValue += m_cells[i].getThreatValue(player);
				}
			}
		}

		if (cellValue > maxCellValue) {
			maxCellValue = cellValue;
			greatestValueCell = i;
		}
	}

	if (greatestValueCell == -1 || maxCellValue == -1) {
		DEBUG_CRASH(("PartitionManager::getMostValuableLocation: jkmcd"));
		return;
	}

	outLocation->set(m_cells[greatestValueCell].getCellX() * TheGlobalData->m_partitionCellSize,
									 m_cells[greatestValueCell].getCellY() * TheGlobalData->m_partitionCellSize,
									 0
									);
}

//-------------------------------------------------------------------------------------------------
Bool PartitionManager::getMostValuableVisibleLocation( Int playerIndex, UnsignedInt whichPlayerTypes,
																											 ValueOrThreat valType, Coord3D *outLocation )
{
	if (!outLocation)
		return FALSE;

	PlayerMaskType playerMask = ThePlayerList->getPlayersWithRelationship(playerIndex, whichPlayerTypes);
	if (playerMask == 0)
		return FALSE;

	PlayerMaskType allPlayerMasks[MAX_PLAYER_COUNT] = { 0 };
	Int totalPlayerCount = ThePlayerList->getPlayerCount();
	Int i;
	for (i = 0; i < totalPlayerCount; ++i) {
		Player *player = ThePlayerList->getNthPlayer(i);
		if (player)
			allPlayerMasks[i] = player->getPlayerMask();
	}

	const Int cellCount = m_cellCountX * m_cellCountY;
	Int greatestValueCell = -1;
	Int maxCellValue = 0;			// zero, not -1: a cell worth nothing is not an answer

	for (i = 0; i < cellCount; ++i) {
		Int cellValue = 0;
		for (Int player = 0; player < ThePlayerList->getPlayerSlotCount(); ++player) {
			if (BitTest(allPlayerMasks[player], playerMask)) {
				if (valType == VOT_CashValue) {
					cellValue += m_cells[i].getCashValue(player);
				} else {
					cellValue += m_cells[i].getThreatValue(player);
				}
			}
		}

		if (cellValue <= maxCellValue)
			continue;

		// ... and only if this player has seen the ground it is standing on
		Coord3D where;
		where.set(m_cells[i].getCellX() * TheGlobalData->m_partitionCellSize,
							m_cells[i].getCellY() * TheGlobalData->m_partitionCellSize, 0);
		if (getPropShroudStatusForPlayer(playerIndex, &where) == OBJECTSHROUD_SHROUDED)
			continue;

		maxCellValue = cellValue;
		greatestValueCell = i;
	}

	if (greatestValueCell == -1)
		return FALSE;

	outLocation->set(m_cells[greatestValueCell].getCellX() * TheGlobalData->m_partitionCellSize,
									 m_cells[greatestValueCell].getCellY() * TheGlobalData->m_partitionCellSize,
									 0);
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
void PartitionManager::getNearestGroupWithValue( Int playerIndex, UnsignedInt whichPlayerTypes, ValueOrThreat valType,
															 const Coord3D *sourceLocation, Int valueRequired, Bool greaterThan, Coord3D *outLocation )
{
	if (!(sourceLocation && outLocation))
		return;

	PlayerMaskType playerMask = ThePlayerList->getPlayersWithRelationship(playerIndex, whichPlayerTypes);
	if (playerMask == 0)
		return;
	
	PlayerMaskType allPlayerMasks[MAX_PLAYER_COUNT] = { 0 };
	Int totalPlayerCount = ThePlayerList->getPlayerCount();
	
	Int i;
	for (i = 0; i < totalPlayerCount; ++i) {
		Player *player = ThePlayerList->getNthPlayer(i);
		if (!player) {
			continue;
		}

		allPlayerMasks[i] = player->getPlayerMask();
	}

	CellValueProcParms parms;
	parms.valueRequired = valueRequired;
	parms.greaterThan = valueRequired;
	parms.valueType = valType;
	parms.allowedPlayersMasks = playerMask;
	for (i = 0; i < MAX_PLAYER_COUNT; ++i) 
		parms.allPlayersMask[i] = allPlayerMasks[i];
	
	Int nearestGreat = iterateCellsBreadthFirst(sourceLocation, cellValueProc, &parms);
	if (nearestGreat != -1) {
		(*outLocation).x = m_cells[nearestGreat].getCellX() * TheGlobalData->m_partitionCellSize;
		(*outLocation).y = m_cells[nearestGreat].getCellY() * TheGlobalData->m_partitionCellSize;
		(*outLocation).z = 0;
	}

	// all done
}

//-------------------------------------------------------------------------------------------------
void PartitionManager::storeFoggedCells(ShroudStatusStoreRestore &outPartitionStore, Bool storeToFog) const
{
	Int i, j, p;

	if (storeToFog) {
		// This is the first pass
		outPartitionStore.m_cellsWide = m_cellCountX;
		
		// Resize all of our arrays.  (2026-11-25, the 64 player version) the game's player slots, EA's 16 in a game of up to 16
		for (p = 0; p < ThePlayerList->getPlayerSlotCount(); ++p) {
			outPartitionStore.m_foggedOrRevealed[p].resize(m_totalCellCount);
			for (i = 0; i < m_totalCellCount; ++i) {
				outPartitionStore.m_foggedOrRevealed[p][i] = STORE_DONTTOUCH;
			}
		}
	}

	for (p = 0; p < ThePlayerList->getPlayerSlotCount(); ++p) {
		if (outPartitionStore.m_foggedOrRevealed[p].size() != m_totalCellCount) {
			DEBUG_CRASH(("PartitionManager::storeFoggedCells: jkmcd - x36872"));
			continue;
		}

		for (j = 0; j < m_cellCountY; ++j) {
			for (i = 0; i < m_cellCountX; ++i) {
				UnsignedByte &byteToWrite = outPartitionStore.m_foggedOrRevealed[p][j * m_cellCountX + i]; 

				if (storeToFog && m_cells[j * m_cellCountX + i].getShroudStatusForPlayer(p) == CELLSHROUD_FOGGED) {
					byteToWrite = STORE_FOG;
				}
					
				if (!storeToFog && m_cells[j * m_cellCountX + i].getShroudStatusForPlayer(p) == CELLSHROUD_CLEAR) {
					byteToWrite = STORE_PERMANENTLY_REVEALED;
				}
			}
		}
	}
}

//-------------------------------------------------------------------------------------------------
void PartitionManager::restoreFoggedCells(const ShroudStatusStoreRestore &inPartitionStore, Bool restoreToFog)
{
	Int i, j, p;

	Int storeWidth = inPartitionStore.m_cellsWide;
	Int storeHeight = inPartitionStore.m_foggedOrRevealed[0].size() / storeWidth;

	for (p = 0; p < ThePlayerList->getPlayerSlotCount(); ++p) {
		for (j = 0; j < storeHeight; ++j) {
			if (j >= m_cellCountY) {
				// All done.
				return;
			}

			for (i = 0; i < storeWidth; ++i) {
				if (i >= m_cellCountX) {
					// Skip to the next line. This info will be thrown away.
					break;
				}

				UnsignedByte byteToRestore = inPartitionStore.m_foggedOrRevealed[p][j * storeWidth + i];
				if (byteToRestore == STORE_DONTTOUCH) {
					continue;
				}

				if (byteToRestore == STORE_FOG && restoreToFog) {
					// restore the fog status of this cell
					m_cells[j * m_cellCountX + i].addLooker(p);
					m_cells[j * m_cellCountX + i].removeLooker(p);
				}

				if (byteToRestore == STORE_PERMANENTLY_REVEALED && !restoreToFog) {
					// Add an extra looker.
					m_cells[j * m_cellCountX + i].addLooker(p);
				}
			}
		}
	}
}


//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
PartitionFilterRejectBuildings::PartitionFilterRejectBuildings(const Object *o) : 
	m_self(o),
	m_acquireEnemies(false)
{ 
	// if I am a computer-controlled opponent, auto-aquire enemy buildings
	if (m_self->getControllingPlayer()->getPlayerType() == PLAYER_COMPUTER)
	{
		m_acquireEnemies = true;
	}
}

//-----------------------------------------------------------------------------
Bool PartitionFilterRejectBuildings::allow( Object *other )
{
	// this filter allows all non-buildings
	// um, no, it clearly doesn't any more.
	// didn't the person adding the code below read the comment?
	if (!other->isKindOf( KINDOF_STRUCTURE ))
		return true;

	const Player* myPlayer = m_self->getControllingPlayer();
	if (!myPlayer)
		return false;

	// Get the controlling team of other.
	ContainModuleInterface* contain = other->getContain();
	const Player* otherPlayer = contain ? contain->getApparentControllingPlayer(myPlayer) : NULL;

	if (!otherPlayer)
		otherPlayer = other->getControllingPlayer();

	if (!otherPlayer)
		return false;

	Relationship relationship = myPlayer->getRelationship(otherPlayer->getDefaultTeam());
	if (relationship != ENEMIES)
		return false;

	// if I am a computer-controlled opponent, auto-aquire enemy buildings (if we can see them!)
	if (m_acquireEnemies)
		return true;

	if (other->isKindOf( KINDOF_FS_BASE_DEFENSE))
	{
		// Don't reject base defenses.
		return true;
	}

	if (other->getContain() != NULL && other->isAbleToAttack())
	{
		// Don't reject garrisoned buildings that can attack
		return true;
  }

	return false;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
/** Partly in sight counts. Since hills and buildings block sight, a building hides its own back
	cells from anyone lower than its roof and is never wholly clear, so taking only CLEAR here left
	every unit the AI controls standing in front of an enemy base without firing a shot.
	A beyond-vision shooter passes its player as radar and also takes what that player's radar
	tracks moving in the fog. */
Bool PartitionFilterFreeOfFog::allow( Object *other )
{
	if (TheGameLogic->isLookingForTargets())
	{
		// (G150) between two ticks: getShroudedStatus' answer without what it keeps, which the client keeps too
		const PartitionData *there = other->friend_getConstPartitionData();
		return other->getTemplate()->isKindOf( KINDOF_ALWAYS_VISIBLE ) || there == NULL || there->isInSightOf( m_comparisonIndex )
			|| (m_radar && RadarCoverageBehavior::isTracked(m_radar, other));
	}
	const ObjectShroudStatus status = other->getShroudedStatus(m_comparisonIndex);
	return status == OBJECTSHROUD_CLEAR || status == OBJECTSHROUD_PARTIAL_CLEAR
		|| (m_radar && RadarCoverageBehavior::isTracked(m_radar, other));
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
Bool PartitionFilterInsignificantBuildings::allow( Object *other )
{
	if (other->isStructure()) {
		if (other->isNonFactionStructure() && !m_allowInsignificant) {
			ContainModuleInterface *cmi = other->getContain();
			if (cmi) {
				if (!cmi->isGarrisonable() || cmi->getContainCount() == 0) {
					return false;
				}
			}
		}
		return true;
		
	} else {
		if (m_allowNonBuildings) {
			return true;
		}
	}

	return false;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------


//-----------------------------------------------------------------------------

Bool PartitionFilterRepulsor::allow( Object *other )
{
	if (other == m_self) 
	{
		// don't repulse yourself. :)
		return false;
	}

	// If it's flagged, it's a repulsor.
	if (other->testStatus(OBJECT_STATUS_REPULSOR)) 
	{
		return	true;
	}

	if (other->isEffectivelyDead()) 
		return false; // no dead enemies.

	Relationship r = m_self->getRelationship(other);
	if (r != ENEMIES) 
	{
		return false; // only enemies auto repulse.
	}

	if (other->isKindOf( KINDOF_STRUCTURE ))
	{
		// always pay attention to buildings that can attack
		if (other->isAbleToAttack())
			return true;
		return false;
	}
	
	if ( other->isKindOf( KINDOF_INERT ))
		return false;


	if ( ! other->isAbleToAttack() )
	{
		return false;
	}

	return true;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------

Bool PartitionFilterIrregularArea::allow( Object *other )
{

	return PointInsideArea2D(other->getPosition(), m_area, m_numPointsInArea);
}

//-----------------------------------------------------------------------------
Bool PartitionFilterPolygonTrigger::allow( Object *other )
{
	ICoord3D iPos;
	iPos.x = other->getPosition()->x;
	iPos.y = other->getPosition()->y;
	iPos.z = 0; // Trigger areas compare on xy only.
	return m_trigger->pointInTrigger(iPos);
}

//-----------------------------------------------------------------------------

Bool PartitionFilterPlayer::allow( Object *other )
{
	return ((m_player == other->getControllingPlayer()) == m_match);
}

//-----------------------------------------------------------------------------
Bool PartitionFilterPlayerAffiliation::allow( Object *other )
{
	Relationship rel = m_player->getRelationship(other->getTeam());
	switch (rel)
	{
		case ENEMIES:	
			if (m_affiliation & ALLOW_ENEMIES) {
				return m_match;
			}
			break;

		case NEUTRAL:
			if (m_affiliation & ALLOW_NEUTRAL) {
				return m_match;
			}
			break;

		case ALLIES:
			if (m_affiliation & ALLOW_ALLIES) {
				return m_match;
			}
			break;
	}

	if (other->getControllingPlayer() == m_player) {
		return m_match;		
	}

	return !m_match;
}

//-----------------------------------------------------------------------------
Bool PartitionFilterThing::allow( Object *other )
{
	return (m_tThing->isEquivalentTo(other->getTemplate()) == m_match);
}

//-----------------------------------------------------------------------------
Bool PartitionFilterGarrisonable::allow( Object *other )
{
	ContainModuleInterface *cmi = other->getContain();
	if (!cmi) {
		return !m_match;
	}

	return (cmi->isGarrisonable() == m_match);
}

//-----------------------------------------------------------------------------
Bool PartitionFilterGarrisonableByPlayer::allow( Object *other )
{
	return TheActionManager->canPlayerGarrison(m_player, other, m_commandSource) == m_match;
}

//-----------------------------------------------------------------------------
Bool PartitionFilterUnmannedObject::allow( Object *other )
{
	return (other->isDisabledByType( DISABLED_UNMANNED ) == m_match);
}

//-----------------------------------------------------------------------------
Bool PartitionFilterValidCommandButtonTarget::allow( Object *other )
{
	return (m_commandButton->isValidToUseOn(m_source, other, NULL, m_commandSource) == m_match);
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
Bool PartitionFilterIsFlying::allow(Object *objOther)
{
	return objOther->isUsingAirborneLocomotor();
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
PartitionFilterWouldCollide::PartitionFilterWouldCollide(const Coord3D& pos, const GeometryInfo& geom, Real angle, Bool desired) :
  m_position(pos),
	m_geom(geom),
  m_angle(angle),
  m_desiredCollisionResult(desired)
{
}

//-----------------------------------------------------------------------------

Bool PartitionFilterWouldCollide::allow(Object *objOther)
{
	CollideInfo thisInfo(&m_position, m_geom, m_angle);
	CollideInfo thatInfo(objOther->getPosition(), objOther->getGeometryInfo(), objOther->getOrientation());

  Bool doesCollide;

	// invariant for all geometries: first do z collision check.
	if (thisInfo.position.z + thisInfo.geom.getMaxHeightAbovePosition() >= thatInfo.position.z && 
			thisInfo.position.z <= thatInfo.position.z + thatInfo.geom.getMaxHeightAbovePosition())
	{
		GeometryType thisGeom = m_geom.getGeomType();
		GeometryType thatGeom = objOther->getGeometryInfo().getGeomType();

		//
		// NOTE: This assumes geometry enumerations that start at GEOMETRY_FIRST AND depends on the
		// order in which they appear in the enum list
		//
		CollideTestProc collideProc = theCollideTestProcs[ (thisGeom - GEOMETRY_FIRST) * GEOMETRY_NUM_TYPES + (thatGeom - GEOMETRY_FIRST) ];
		CollideLocAndNormal cinfo;
		doesCollide = (*collideProc)(&thisInfo, &thatInfo, &cinfo);
	}
	else
	{
		// no z-intersection -> no collision.
		doesCollide = false;
	}

  return doesCollide == m_desiredCollisionResult;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
Bool PartitionFilterSamePlayer::allow(Object *objOther)
{
	if (m_player == objOther->getControllingPlayer())
		return true;

	return false;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
Bool PartitionFilterRelationship::allow(Object *objOther)
{
	Relationship r = m_obj->getRelationship(objOther);

	if ((m_flags & (1<<r)) != 0)
		return true;

	return false;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
PartitionFilterAcceptOnTeam::PartitionFilterAcceptOnTeam(const Team *team) : m_team(team)
{
}

//-----------------------------------------------------------------------------
Bool PartitionFilterAcceptOnTeam::allow(Object *objOther) 
{
	// objOther is guaranteed to be non-null, so we don't need to check (srj)
	return (objOther->getTeam() == m_team);
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
PartitionFilterAcceptOnSquad::PartitionFilterAcceptOnSquad(const Squad *squad) : m_squad(squad)
{
}

//-----------------------------------------------------------------------------

Bool PartitionFilterAcceptOnSquad::allow(Object *objOther)
{
	return (m_squad && m_squad->isOnSquad(objOther) && !objOther->isEffectivelyDead());
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
Bool PartitionFilterSameMapStatus::allow(Object* objOther)
{
	// objOther is guaranteed to be non-null, so we don't need to check (srj)
	return objOther->isOffMap() == m_obj->isOffMap();
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
Bool PartitionFilterOnMap::allow(Object* objOther)
{
	// objOther is guaranteed to be non-null, so we don't need to check (srj)
	return !objOther->isOffMap();
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
Bool PartitionFilterAlive::allow( Object *objOther )
{
	return !objOther->isEffectivelyDead();
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
PartitionFilterRejectBehind::PartitionFilterRejectBehind( Object *obj )
{
	m_obj = obj;
}

//-----------------------------------------------------------------------------

Bool PartitionFilterRejectBehind::allow( Object *other )
{
	// objOther is guaranteed to be non-null, so we don't need to check (srj)

//const Coord3D *pos = m_obj->getPosition();
//const Coord3D *dir = m_obj->getUnitDirectionVector2D();
	Vector3 dir = m_obj->getTransformMatrix()->Get_X_Vector();
	dir.Normalize();
//const Coord3D *otherPos = other->getPosition();

	Coord3D v;
	ThePartitionManager->getVectorTo( m_obj, other, FROM_CENTER_3D, v );

	Real dot = dir.X * v.x + dir.Y * v.y + dir.Z * v.z;

	if (dot > 0.0f)
		return true;

	return false;
}



//-----------------------------------------------------------------------------
PartitionFilterLineOfSight::PartitionFilterLineOfSight(const Object *obj)
{
	m_obj = obj;
}

//-----------------------------------------------------------------------------
Bool PartitionFilterLineOfSight::allow(Object *objOther)
{
	// objOther is guaranteed to be non-null, so we don't need to check (srj)

	// 2026-11-15: EA's rule, for everyone.  Reforged let anything be seen that flies; in Zero
	// Hour a hill hides an aircraft from a shooter that needs to see its target, a gun on the ground
	// as much as a base defence.

	if (!ThePartitionManager->isClearLineOfSightTerrain(m_obj, *m_obj->getPosition(), objOther, *objOther->getPosition()))
		return false;

	if (TheAI && TheAI->pathfinder()->isViewBlockedByObstacle(m_obj, objOther))
		return false;

	return true;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
PartitionFilterPossibleToAttack::PartitionFilterPossibleToAttack(AbleToAttackType t, const Object *obj, CommandSourceType commandSource) :
	m_attackType(t),
	m_obj(obj),
	m_commandSource(commandSource)
{
}

//-----------------------------------------------------------------------------
Bool PartitionFilterPossibleToAttack::allow(Object *objOther)
{
	// objOther is guaranteed to be non-null, so we don't need to check (srj)
	
	// we should have already filtered out isAbleToAttack!
#ifdef _DEBUG
	// disable this assert for INTERNAL builds (srj)
	DEBUG_ASSERTCRASH(m_obj && m_obj->isAbleToAttack(), ("if the object is unable to attack at all, you should filter that out ahead of time!"));
#endif
	//
	// A capturable tech building is income, not a target.  The computer razed the enemy's oil derricks
	// on sight - the one thing you can do with a derrick that earns nobody anything - when it could
	// have walked an infantryman in and owned it.  As above, this filter only ever runs when a unit is
	// picking its own target, so an explicit order to level one still goes through, and a tech
	// building that shoots back is still shot back at.
	//
	if (m_obj->getControllingPlayer() && m_obj->getControllingPlayer()->isForkMapComputer() &&
			aiIsIncomeNotATarget(objOther->isKindOf(KINDOF_TECH_BUILDING),
													 objOther->isKindOf(KINDOF_CAPTURABLE),
													 objOther->isKindOf(KINDOF_TECH_BASE_DEFENSE)))
		return FALSE;

	CanAttackResult result = m_obj->getAbleToAttackSpecificObject( m_attackType, objOther, m_commandSource );
	if( result == ATTACKRESULT_POSSIBLE || result == ATTACKRESULT_POSSIBLE_AFTER_MOVING )
	{
		return TRUE;
	}
	return FALSE;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
PartitionFilterPossibleToEnter::PartitionFilterPossibleToEnter(const Object *obj, CommandSourceType commandSource) :
	m_obj(obj),
	m_commandSource(commandSource)
{
}

//-----------------------------------------------------------------------------
Bool PartitionFilterPossibleToEnter::allow(Object *objOther)
{
	if (!objOther || !m_obj) 
		return FALSE;

	if( TheActionManager->canEnterObject( m_obj, objOther, m_commandSource, DONT_CHECK_CAPACITY ) )
		return TRUE;
	else
		return FALSE;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
PartitionFilterPossibleToHijack::PartitionFilterPossibleToHijack(const Object *obj, CommandSourceType commandSource) :
	m_obj(obj),
	m_commandSource(commandSource)
{
}

//-----------------------------------------------------------------------------
Bool PartitionFilterPossibleToHijack::allow(Object *objOther)
{
	if (!objOther || !m_obj) 
		return FALSE;

	if( TheActionManager->canHijackVehicle(m_obj, objOther, m_commandSource) )
		return TRUE;
	else
		return FALSE;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
PartitionFilterLastAttackedBy::PartitionFilterLastAttackedBy(Object *obj) 
{
	if (obj && obj->getBodyModule()) {
		m_lastAttackedBy = obj->getBodyModule()->getLastDamageInfo()->in.m_sourceID;
	} else {
		m_lastAttackedBy = INVALID_ID;
	}
}


//-----------------------------------------------------------------------------

Bool PartitionFilterLastAttackedBy::allow(Object *other)
{
	// objOther is guaranteed to be non-null, so we don't need to check (srj)
	if (other->getID() == m_lastAttackedBy)
		return true;

	return false;
}

//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
Bool PartitionFilterAcceptByObjectStatus::allow(Object *objOther)
{ 
	ObjectStatusMaskType status = objOther->getStatusBits();
	return status.testForAll( m_mustBeSet ) && status.testForNone( m_mustBeClear );
}


//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
Bool PartitionFilterRejectByObjectStatus::allow(Object *objOther)
{ 
	ObjectStatusMaskType status = objOther->getStatusBits();

	return !( status.testForAll( m_mustBeSet ) && status.testForNone( m_mustBeClear ) );
}


//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
Bool PartitionFilterAcceptByKindOf::allow(Object *objOther)
{
	return objOther->isKindOfMulti(m_mustBeSet, m_mustBeClear);
}

//-----------------------------------------------------------------------------
Bool PartitionFilterRejectObjectID::allow(Object *objOther)
{
	return objOther->getID() != m_id;
}

//-----------------------------------------------------------------------------
Bool PartitionFilterRejectObjectIDs::allow(Object *objOther)
{
	const ObjectID id = objOther->getID();
	for (Int i = 0; i < m_count; ++i)
	{
		if (m_ids[ i ] == id)
			return false;
	}
	return true;
}


//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
Bool PartitionFilterRejectByKindOf::allow(Object *objOther)
{
	return !objOther->isKindOfMulti(m_mustBeSet, m_mustBeClear); 
}


//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
Bool PartitionFilterStealthedAndUndetected::allow( Object *objOther )
{
	// objOther is guaranteed to be non-null, so we don't need to check (srj)

	Bool stealthed = objOther->testStatus( OBJECT_STATUS_STEALTHED );
	Bool detected = objOther->testStatus( OBJECT_STATUS_DETECTED );
	Bool disguised = objOther->testStatus( OBJECT_STATUS_DISGUISED );

	if( stealthed && !detected )
	{
		if( !objOther->isKindOf( KINDOF_DISGUISER ) )
		{
			//We have a stealthed & undetected object.
			return m_allow;
		}
		else if( disguised )
		{
			//Exception case -- bomb trucks can't be considered stealthed units when they are disguised as the enemy.
      
      StealthUpdate *update = objOther->getStealth();

			if( update && update->isDisguised() )
			{
				Player *ourPlayer = m_obj->getControllingPlayer();
				Player *otherPlayer = ThePlayerList->getNthPlayer( update->getDisguisedPlayerIndex() );
				if( ourPlayer && otherPlayer )
				{
					if( ourPlayer->getRelationship( otherPlayer->getDefaultTeam() ) == ENEMIES )
					{
						//Our stealthed & undetected object is disguised as a unit perceived to be our enemy,
						//therefore it's not considered to be stealthed!
						return !m_allow;
					}
					//Our object is disguised as a "friendly" object, therefore it's considered to be stealthed.
					return m_allow;
				}
			}
			//Our bomb truck is not disguised therefore it's not stealthed.
			return !m_allow;
		}
	}
	else
	{
		//This handles neutral containers that hold stealth units. This specifically fixes a bug where hunt scripts would ignore
		//this case -- units would acquire the building Jarmen Kell occupied even though it was not stealth detected.
		const ContainModuleInterface* contain = objOther->getContain();
		if( contain )
		{
			const Player* victimApparentController = contain->getApparentControllingPlayer( m_obj->getControllingPlayer() );
			//Check if it's stealthed!  An empty container is 0 == 0, and has no first object to look at.
			if( contain->getContainCount() > 0 && contain->getStealthUnitsContained() == contain->getContainCount() )
			{
				//Check if the first object inside is detected (if one is detected, all are detected).
				ContainedItemsList::const_iterator it = contain->getContainedItemsList()->begin();
				Object *member = (*it);
				if( member && !(*it)->getStatusBits().test( OBJECT_STATUS_DETECTED ) )
				{
					//Finally check the relationship!
					if( victimApparentController && m_obj->getTeam()->getRelationship( victimApparentController->getDefaultTeam() ) == ENEMIES )
					{
						//Our object is a neutral building garrisoned by enemy units we can't see, therefore it is stealthed.
						return m_allow;
					}
				}
			}
		}
	}

	//The unit is not stealthed!
	return !m_allow;
}


//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
static int cellValueProc(PartitionCell* cell, void* userData)
{
	CellValueProcParms *parms = (CellValueProcParms*) userData;

	UnsignedInt val = 0;
	for (Int i = 0; i < ThePlayerList->getPlayerSlotCount(); ++i) {
		if (BitTest(parms->allowedPlayersMasks, parms->allPlayersMask[i])) {
			if (parms->valueType == VOT_CashValue) {
				val += cell->getCashValue(i);
			} else {
				val += cell->getThreatValue(i);
			}
		}
	}

	if ((val > parms->valueRequired && parms->greaterThan) || 
			(val < parms->valueRequired && !parms->greaterThan)) {
		return 1;
	}

	return 0;
}

// -----------------------------------------------------------------------------
void hLineAddLooker(Int x1, Int x2, Int y, void *playerIndexVoid)
{
	if (y < 0 || y >= ThePartitionManager->m_cellCountY || x1 >= ThePartitionManager->m_cellCountX || x2 < 0)
		return;

	Int playerIndex = (Int)(intptr_t)(playerIndexVoid);

	PartitionCell* cell = &ThePartitionManager->m_cells[y * ThePartitionManager->m_cellCountX + x1];	// yes, this could be invalid. we'll skip the bad ones.
	for (Int x = x1; x <= x2; ++x, ++cell)
	{
		if (x < 0 || x >= ThePartitionManager->m_cellCountX)
			continue;
		cell->addLooker(playerIndex);
	}
}

// -----------------------------------------------------------------------------
void hLineRemoveLooker(Int x1, Int x2, Int y, void *playerIndexVoid)
{
	if (y < 0 || y >= ThePartitionManager->m_cellCountY || x1 >= ThePartitionManager->m_cellCountX || x2 < 0)
		return;

	Int playerIndex = (Int)(intptr_t)(playerIndexVoid);

	PartitionCell* cell = &ThePartitionManager->m_cells[y * ThePartitionManager->m_cellCountX + x1];	// yes, this could be invalid. we'll skip the bad ones.
	for (Int x = x1; x <= x2; ++x, ++cell)
	{
		if (x < 0 || x >= ThePartitionManager->m_cellCountX)
			continue;
		cell->removeLooker(playerIndex);
	}
}

// -----------------------------------------------------------------------------
void hLineAddShrouder(Int x1, Int x2, Int y, void *playerIndexVoid)
{
	if (y < 0 || y >= ThePartitionManager->m_cellCountY || x1 >= ThePartitionManager->m_cellCountX || x2 < 0)
		return;

	Int playerIndex = (Int)(intptr_t)(playerIndexVoid);

	PartitionCell* cell = &ThePartitionManager->m_cells[y * ThePartitionManager->m_cellCountX + x1];	// yes, this could be invalid. we'll skip the bad ones.
	for (Int x = x1; x <= x2; ++x, ++cell)
	{
		if (x < 0 || x >= ThePartitionManager->m_cellCountX)
			continue;
		cell->addShrouder( playerIndex );
	}
}

// -----------------------------------------------------------------------------
void hLineRemoveShrouder(Int x1, Int x2, Int y, void *playerIndexVoid)
{
	if (y < 0 || y >= ThePartitionManager->m_cellCountY || x1 >= ThePartitionManager->m_cellCountX || x2 < 0)
		return;

	Int playerIndex = (Int)(intptr_t)(playerIndexVoid);

	PartitionCell* cell = &ThePartitionManager->m_cells[y * ThePartitionManager->m_cellCountX + x1];	// yes, this could be invalid. we'll skip the bad ones.
	for (Int x = x1; x <= x2; ++x, ++cell)
	{
		if (x < 0 || x >= ThePartitionManager->m_cellCountX)
			continue;
		cell->removeShrouder( playerIndex );
	}
}

// -----------------------------------------------------------------------------
void hLineAddThreat(Int x1, Int x2, Int y, void *threatValueParms)
{
	if (y < 0 || y >= ThePartitionManager->m_cellCountY || x1 >= ThePartitionManager->m_cellCountX || x2 < 0)
		return;

	ThreatValueParms *parms = (ThreatValueParms*)threatValueParms;

	Real distance;
	Real mulVal = 1.0f;

	if (parms->playerIndex < 0 || parms->playerIndex >= PartitionCell::s_playerSlots)
		return;
	Int *row = ThePartitionManager->friend_getThreatData() + ThePartitionManager->friend_playerDataAt( 0, y, parms->playerIndex );		// (G156, exact) as hLineRecordedLooker, the cell not read
	for (Int x = x1; x <= x2; ++x)
	{
		if (x < 0 || x >= ThePartitionManager->m_cellCountX)
			continue;

		distance = sqrt( sqr(x - parms->xCenter) + sqr(y - parms->yCenter) );
		mulVal = 1 - distance / parms->radius;
		if (mulVal < 0.0f) 
			mulVal = 0.0f;
		else if (mulVal > 1.0f)
			mulVal = 1.0f;

		row[ (size_t)x * PartitionCell::s_playerSlots ] += REAL_TO_UNSIGNEDINT(parms->threatOrValue * mulVal);
	}
}

// -----------------------------------------------------------------------------
void hLineRemoveThreat(Int x1, Int x2, Int y, void *threatValueParms)
{
	if (y < 0 || y >= ThePartitionManager->m_cellCountY || x1 >= ThePartitionManager->m_cellCountX || x2 < 0)
		return;

	ThreatValueParms *parms = (ThreatValueParms*)threatValueParms;

	Real distance;
	Real mulVal = 1.0f;

	if (parms->playerIndex < 0 || parms->playerIndex >= PartitionCell::s_playerSlots)
		return;
	Int *row = ThePartitionManager->friend_getThreatData() + ThePartitionManager->friend_playerDataAt( 0, y, parms->playerIndex );		// (G156, exact) as hLineRecordedLooker, the cell not read
	for (Int x = x1; x <= x2; ++x)
	{
		if (x < 0 || x >= ThePartitionManager->m_cellCountX)
			continue;

		distance = sqrt( sqr(x - parms->xCenter) + sqr(y - parms->yCenter) );
		mulVal = 1 - distance / parms->radius;
		if (mulVal < 0.0f) 
			mulVal = 0.0f;
		else if (mulVal > 1.0f)
			mulVal = 1.0f;
		
		row[ (size_t)x * PartitionCell::s_playerSlots ] -= REAL_TO_UNSIGNEDINT(parms->threatOrValue * mulVal);
	}
}

// -----------------------------------------------------------------------------
void hLineAddValue(Int x1, Int x2, Int y, void *threatValueParms)
{
	if (y < 0 || y >= ThePartitionManager->m_cellCountY || x1 >= ThePartitionManager->m_cellCountX || x2 < 0)
		return;

	ThreatValueParms *parms = (ThreatValueParms*)threatValueParms;

	Real distance;
	Real mulVal = 1.0f;

	if (parms->playerIndex < 0 || parms->playerIndex >= PartitionCell::s_playerSlots)
		return;
	Int *row = ThePartitionManager->friend_getCashData() + ThePartitionManager->friend_playerDataAt( 0, y, parms->playerIndex );		// (G156, exact) as hLineRecordedLooker, the cell not read
	for (Int x = x1; x <= x2; ++x)
	{
		if (x < 0 || x >= ThePartitionManager->m_cellCountX)
			continue;

		distance = sqrt( sqr(x - parms->xCenter) + sqr(y - parms->yCenter) );
		mulVal = 1 - distance / parms->radius;
		if (mulVal < 0.0f) 
			mulVal = 0.0f;
		else if (mulVal > 1.0f)
			mulVal = 1.0f;
		
		row[ (size_t)x * PartitionCell::s_playerSlots ] += REAL_TO_UNSIGNEDINT(parms->threatOrValue * mulVal);
	}
}

// -----------------------------------------------------------------------------
void hLineRemoveValue(Int x1, Int x2, Int y, void *threatValueParms)
{
	if (y < 0 || y >= ThePartitionManager->m_cellCountY || x1 >= ThePartitionManager->m_cellCountX || x2 < 0)
		return;

	ThreatValueParms *parms = (ThreatValueParms*)threatValueParms;

	Real distance;
	Real mulVal = 1.0f;

	if (parms->playerIndex < 0 || parms->playerIndex >= PartitionCell::s_playerSlots)
		return;
	Int *row = ThePartitionManager->friend_getCashData() + ThePartitionManager->friend_playerDataAt( 0, y, parms->playerIndex );		// (G156, exact) as hLineRecordedLooker, the cell not read
	for (Int x = x1; x <= x2; ++x)
	{
		if (x < 0 || x >= ThePartitionManager->m_cellCountX)
			continue;

		distance = sqrt( sqr(x - parms->xCenter) + sqr(y - parms->yCenter) );
		mulVal = 1 - distance / parms->radius;
		if (mulVal < 0.0f) 
			mulVal = 0.0f;
		else if (mulVal > 1.0f)
			mulVal = 1.0f;

		row[ (size_t)x * PartitionCell::s_playerSlots ] -= REAL_TO_UNSIGNEDINT(parms->threatOrValue * mulVal);
	}
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
SightingInfo::SightingInfo() 
{
	reset();
}

// ------------------------------------------------------------------------------------------------
/** Resetting sighting info */
// ------------------------------------------------------------------------------------------------
void SightingInfo::reset()
{
	m_where.zero();
	m_howFar = 0.0f;
	m_forWhom = 0;
	m_data = 0;
	m_revealedCells.clear();
}

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Bool SightingInfo::isInvalid() const
{
	return m_howFar == 0.0f;
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void SightingInfo::crc( Xfer *xfer )
{

}  // end crc

// ------------------------------------------------------------------------------------------------
/** Xfer Method
	* Version Info:
	* 1: Initial version
	* 2: m_revealedCells; a version 1 sighting was a whole circle and is undone as one */
// ------------------------------------------------------------------------------------------------
void SightingInfo::xfer( Xfer *xfer )
{

	// version (3: 2026-11-25, the 64 player version, the player mask at 64 bits; EA's 16 before it)
	XferVersion currentVersion = 3;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// where
	xfer->xferCoord3D( &m_where );

	// how far
	xfer->xferReal( &m_howFar );

	// for whom
	if( version >= 3 )
		XferPlayerMask( xfer, &m_forWhom );
	else
	{
		UnsignedShort mask16 = (UnsignedShort)PlayerMaskLowBits( m_forWhom );
		xfer->xferUnsignedShort( &mask16 );
		m_forWhom = (PlayerMaskType)(UnsignedInt)mask16;
	}

	// how much
	xfer->xferUnsignedInt( &m_data );

	if( version >= 2 )
	{
		Int revealedCellCount = m_revealedCells.size();
		xfer->xferInt( &revealedCellCount );
		m_revealedCells.resize( revealedCellCount );
		if( revealedCellCount > 0 )
			xfer->xferUser( &m_revealedCells[0], revealedCellCount );
	}

}  // end xfer

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void SightingInfo::loadPostProcess()
{

}  // end loadPostProcess

// ------------------------------------------------------------------------------------------------
SightingInfo::~SightingInfo()
{

}  // end loadPostProcess

