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

// AIPathfind.cpp
// AI pathfinding system
// Author: Michael S. Booth, October 2001
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include <set>	// 2026-11-22 (v143): restoreUnitMarksAfterLoad
#include "Lib/Clock.h"

#include "GameLogic/AIPathfind.h"
#include "GameLogic/AIPlayer.h"			// (G125c) forgetStartFields

#include "Common/PerfTimer.h"
#include "Common/Player.h"
#include "Common/CRCDebug.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/LatchRestore.h"	 
#include "Common/ThingTemplate.h"
#include "Common/ThingFactory.h"							 

#include "GameClient/Line2D.h"

#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/GameInfo.h"		// (G85) the rules generations
#include "GameLogic/Locomotor.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/PhysicsUpdate.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/PolygonTrigger.h"		// (G461) the sea's area
#include "GameLogic/WorldHeightMapData.h"		// (G93c) KILL_ZONE_FORBIDDEN
#include "GameLogic/Weapon.h"

#include "Common/UnitTimings.h" //Contains the DO_UNIT_TIMINGS define jba.	


#define no_INTENSE_DEBUG

#define DEBUG_QPF

#ifdef INTENSE_DEBUG
#include "GameLogic/ScriptEngine.h"
#endif

#include "Common/Xfer.h"
#include "Common/XferCRC.h"
#include "Common/XferSave.h"		// (Multi-Core 32) the save's pieces

//------------------------------------------------------------------------------ Performance Timers 
#include "Common/PerfMetrics.h"
#include "Common/LogicJobs.h"		// (G81) the parallel engine's path searches
#include "Common/PerfTimer.h"

//-------------------------------------------------------------------------------------------------

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

static inline Bool IS_IMPASSABLE(PathfindCell::CellType type) {
	// Return true if cell is impassable to ground units. jba. [8/18/2003]
	if (type==PathfindCell::CELL_IMPASSABLE) {
		return true;
	}
	if (type==PathfindCell::CELL_OBSTACLE) {
		return true;
	}
	if (type==PathfindCell::CELL_BRIDGE_IMPASSABLE) {
		return true;
	}
	return false;
}

/** (G93c) the ground cell (i, j) lies in a kill zone that no unit may enter (a G93 match on a map with a
	ClassicPlusKillZones chunk): impassable to every ground and water locomotor, closed to every footprint, and so it
	stays whatever is put on it or taken off it. */
static inline Bool isForbiddenKillZoneCell( Int i, Int j )
{
	return ( TheTerrainLogic->getKillZoneAt( ((Real)i + 0.5f) * PATHFIND_CELL_SIZE_F, ((Real)j + 0.5f) * PATHFIND_CELL_SIZE_F )
		& WorldHeightMapData::KILL_ZONE_FORBIDDEN ) != 0;
}

/** (G93e) the ground cell (i, j) is forbidden or beside a forbidden cell (KILL_ZONE_BLOCKED): what classifyMap made
	impassable stays impassable. */
static inline Bool isBlockedKillZoneCell( Int i, Int j )
{
	return ( TheTerrainLogic->getKillZoneAt( ((Real)i + 0.5f) * PATHFIND_CELL_SIZE_F, ((Real)j + 0.5f) * PATHFIND_CELL_SIZE_F )
		& WorldHeightMapData::KILL_ZONE_BLOCKED ) != 0;
}


struct TCheckMovementInfo
{
	// Input
	ICoord2D					cell;
	PathfindLayerEnum layer;
	Int								radius;
	Bool							centerInCell;
	Bool							considerTransient;
	LocomotorSurfaceTypeMask acceptableSurfaces;
	/* An early exit was tried here and taken out again: a flag saying "stop the scan at the first
		 unit", set by the callers that only ask whether the spot is clear. It is not the exact
		 transformation it looks like - an ally with no AI update makes the full scan return false
		 outright, and stopping early can return true before reaching it - and four matches came back
		 with 111 more searches, so it does change what the game does. It bought no measurable time
		 either. Two reasons to leave it out, and the second one alone would do. */
	// Output
	Int								allyFixedCount;
	Bool							enemyFixed;
	Bool							allyMoving;
	Bool							allyGoal;
};

inline Int IABS(Int x) {	if (x>=0) return x; return -x;};

//-------------------------------------------------------------------------------------------------
// Where a logic frame's pathfinder time actually went.  The slow-frame log charged all of it to
// `processPathfindQueue`, and most slow frames run no search big enough to log itself - so the
// cost sits in the other entry points and nothing said which.  A scope object per public entry
// charges the time to a slot; only the outermost one is timed, so a `findPath` that calls
// `findHierarchicalPath` is not counted twice.  Timing only; no simulation state is read here,
// so nothing about this can go out of sync.
//-------------------------------------------------------------------------------------------------
enum { PF_QUEUE, PF_FIND, PF_CLOSEST, PF_ATTACK, PF_SAFE, PF_PATCH, PF_MOVEAWAY,
			 PF_ADJUST, PF_GOAL, PF_POS, PF_FOOTPRINT, PF_EXIST, PF_HIER,
			 PF_ZONES, PF_ZONEMOD,
			 // count-only from here down: these sit in the innermost loops, where two
			 // QueryPerformanceCounter calls each would cost more than the thing being measured.
			 // checkForMovement is the reason this group exists and was the last one to join it:
			 // a sampling profile of a four-player match put 4.6% of the whole game inside
			 // RtlQueryPerformanceCounter, and 31,590 movement checks a frame is where it came from
			 PF_MOVECHECK, PF_EXPAND, PF_MC_EXPAND, PF_MC_LINE, PF_MC_LINEPASS, PF_NEWBUCKET,
			 PF_ZONEMERGE,
			 PF_SLOTS };
static const char *thePFSlotName[ PF_SLOTS ] =
{ "queue", "find", "closest", "attack", "safe", "patch", "moveaway",
	"adjust", "goal", "pos", "footprint", "exist", "hier",
	"zones", "zonemod",
	"movecheck", "expand", "mc.expand", "mc.line", "mc.linepass", "newbucket", "zone.merge" };
static Int64 thePFTicks[ PF_SLOTS ];
static thread_local Int thePFCalls[ PF_SLOTS ];		// (G148) each thread's own: only the logic thread's are read
static Int thePFDepth = 0;
static char thePFReport[ 512 ];

// The per-frame tallies above are zeroed every frame, so they only ever describe the one frame
// that happened to run over budget. These carry the same numbers for the whole match, which is
// what a headless batch needs: two builds are compared on total search size and total time, not
// on whichever frame got logged. Plus the counts that say a pathing change made things worse
// rather than merely different.
static Int64 thePFMatchTicks[ PF_SLOTS ];
static Int thePFMatchCalls[ PF_SLOTS ];
static char thePFMatchReport[ 1024 ];
static Int thePFOutOfCells = 0;			///< a search ran the shared cell-info pool dry and gave up
static Int thePFNoPath = 0;					///< a unit asked for a path and got nothing back
static Int thePFBlockedFrames = 0;	///< unit-frames spent standing behind another unit
static Int thePFStuckFrames = 0;		///< of those, the ones where the blocker was not moving either

/* The three above only ever see a collision, and the thing a player complains about is a unit that
	 has stopped without one: facing the wrong way, talked down to no speed by its own steering, or
	 wedged between two allies and a wall it never quite touches. The crowd model is the only part of
	 the game that measures that, and until these existed it measured it privately, one unit at a
	 time, where no batch could read it. */
static Int thePFWedgeFrames = 0;		///< unit-frames a unit wanted to move, was not moving, and had hit nothing
static Int thePFWedgeWorst = 0;			///< and the longest one unit was left that way in a row
static Int thePFEscapes = 0;				///< backing-out manoeuvres started
static Int thePFCrowdRepaths = 0;		///< routes given up on because nothing on them could get past
static Int thePFDithers = 0;					///< units caught driving a long way and gaining nothing
/* The queue's budget is a count of cells, and the claim it makes is about the frame: these count the
	 logic frames whose queue, the zone pass left out, ran past 3 and past 5 ms. The match's queue total
	 hides the frames that blow the budget among the many that do not. */
static Int thePFQueueOver3 = 0;
static Int thePFQueueOver5 = 0;

/* How long a request stood in the path queue before it was answered. The frame it went in is kept
	 beside its slot for this count alone and nothing reads it back into a decision, so it is not
	 saved and not in the CRC. */
static UnsignedInt theQueuedFrame[ PATHFIND_QUEUE_LEN ];
static Int thePFQServed = 0;					///< requests taken off the queue
static Int64 thePFQWaitSum = 0;				///< frames they waited, summed
static Int thePFQWaitMax = 0;					///< the longest one waited
static Int thePFQLate = 0;						///< answered more than a second after asking
static Int thePFQPeak = 0;						///< the deepest the queue got
static Int thePFQFull = 0;						///< refused because the queue was full
static Int thePFQCapFrames = 0;				///< frames the request cap stopped with requests left
static Int thePFQCellFrames = 0;			///< frames the cell budget stopped with requests left

/// (G81) a worker search counts and times nothing: the tallies are the logic thread's, and a worker's are not in them
inline Bool pfOnWorker( void ) { return g_pfWorkerPhase && t_pfRoom != NULL; }
inline void pfBump( Int slot ) { if( !pfOnWorker() ) thePFCalls[ slot ]++; }
/// (G85) diagnostics: times a worker search asked for a cell record and the room had none left
static thread_local Int t_pfWorkerOutOfRecords = 0;

class PathProfile
{
public:
	PathProfile( Int slot ) : m_slot( slot ), m_timed( thePFDepth == 0 && !pfOnWorker() )
	{
		if( pfOnWorker() )
			return;
		thePFCalls[ slot ]++;
		if( m_timed )
		{
			thePFDepth++;
			m_start = Clock_Ticks();
		}
	}
	~PathProfile()
	{
		if( m_timed )
		{
			Int64 end;
			end = Clock_Ticks();
			thePFTicks[ m_slot ] += end - m_start;
			thePFDepth--;
		}
	}
private:
	Int m_slot;
	Bool m_timed;
	Int64 m_start;
};

// Times unconditionally, even when nested inside a PathProfile scope - the enclosing slot's
// total then includes this one.  For costs that sit *inside* an already-timed entry point and
// would otherwise be invisible.
class PathProfileInner
{
public:
	PathProfileInner( Int slot ) : m_slot( slot ), m_counted( !pfOnWorker() )
	{
		if( !m_counted )
			return;
		thePFCalls[ slot ]++;
		m_start = Clock_Ticks();
	}
	~PathProfileInner()
	{
		if( !m_counted )
			return;
		Int64 end;
		end = Clock_Ticks();
		thePFTicks[ m_slot ] += end - m_start;
	}
private:
	Int m_slot;
	Bool m_counted;
	Int64 m_start;
};

//-----------------------------------------------------------------------------------
static Int frameToShowObstacles;


static UnsignedInt ZONE_UPDATE_FREQUENCY = 10 * LOGICFRAMES_PER_SECOND;

//-----------------------------------------------------------------------------------
PathNode::PathNode() :
	m_nextOpti(0),
	m_next(0),
	m_prev(0),
	m_nextOptiDist2D(0),
	m_canOptimize(false),
	m_id(-1)
{
	m_nextOptiDirNorm2D.x = 0;
	m_nextOptiDirNorm2D.y = 0;
	m_pos.zero();
	m_layer = LAYER_INVALID;
}

//-----------------------------------------------------------------------------------
PathNode::~PathNode()
{
}
								 
//-----------------------------------------------------------------------------------
void PathNode::setNextOptimized(PathNode *node)
{
	m_nextOpti = node;
	if (node)
	{
		m_nextOptiDirNorm2D.x = node->getPosition()->x - getPosition()->x;
		m_nextOptiDirNorm2D.y = node->getPosition()->y - getPosition()->y;
		m_nextOptiDist2D = m_nextOptiDirNorm2D.length();
		if (m_nextOptiDist2D == 0.0f) 
		{
			//DEBUG_LOG(("Warning - Path Seg length == 0, adjusting. john a.\n"));
			m_nextOptiDist2D = 0.01f;
		}
		m_nextOptiDirNorm2D.x /= m_nextOptiDist2D;
		m_nextOptiDirNorm2D.y /= m_nextOptiDist2D;
	}
	else
	{
		m_nextOptiDist2D = 0;
	}
}

//-----------------------------------------------------------------------------------
/// given a list, prepend this node, return new list
PathNode *PathNode::prependToList( PathNode *list ) 
{ 
	m_next = list; 
	if (list)
		list->m_prev = this;
	m_prev = NULL; 
	return this; 
}

//-----------------------------------------------------------------------------------
/// given a list, append this node, return new list.  slow implementation.
/// @todo optimize this
PathNode *PathNode::appendToList( PathNode *list ) 
{ 
	if (list == NULL)
	{
		m_next = NULL;
		m_prev = NULL;
		return this;
	}

	PathNode *tail;
	for( tail = list; tail->m_next; tail = tail->m_next )
		;

	tail->m_next = this;
	m_prev = tail;
	m_next = NULL;

	return list; 
}

//-----------------------------------------------------------------------------------
/// given a node, append new node to this.
void PathNode::append( PathNode *newNode ) 
{ 
	newNode->m_next = this->m_next;	
	newNode->m_prev = this;
	if (newNode->m_next) {
		newNode->m_next->m_prev = newNode;
	}
	this->m_next = newNode;

}

//-----------------------------------------------------------------------------------
/**
 * Compute direction vector to next node
 */
const Coord3D *PathNode::computeDirectionVector( void )
{
	static Coord3D dir;

	if (m_next == NULL)
	{
		if (m_prev == NULL)
		{
			// only one node on whole path - no direction
			dir.x = 0.0f;
			dir.y = 0.0f;
			dir.z = 0.0f;
		}
		else
		{
			// tail node - continue prior direction
			return m_prev->computeDirectionVector();
		}
	}
	else
	{
		dir.x = m_next->m_pos.x - m_pos.x;
		dir.y = m_next->m_pos.y - m_pos.y;
		dir.z = m_next->m_pos.z - m_pos.z;
	}

	return &dir;
}


//-----------------------------------------------------------------------------------
Path::Path():
m_path(NULL),
m_pathTail(NULL),
m_isOptimized(FALSE), 
m_blockedByAlly(FALSE),
m_cpopRecentStart(NULL),
m_cpopCountdown(MAX_CPOP),
m_cpopValid(FALSE)
{
	m_cpopIn.zero();
	m_cpopOut.distAlongPath=0;
	m_cpopOut.layer = LAYER_GROUND;
	m_cpopOut.posOnPath.zero();
	m_cpopOut.bendDist = 0.0f;
	m_cpopOut.bendCos = 1.0f;
}

Path::~Path( void )
{
	PathNode *node, *nextNode;

	// delete all of the path nodes	
	for( node = m_path; node; node = nextNode )
	{
		nextNode = node->getNext();
		node->deleteInstance();
	}
}

// ------------------------------------------------------------------------------------------------
/** CRC */
// ------------------------------------------------------------------------------------------------
void Path::crc( Xfer *xfer )
{
}  // end crc

// ------------------------------------------------------------------------------------------------
/** Xfer Method */
// ------------------------------------------------------------------------------------------------
void Path::xfer( Xfer *xfer )
{
  // version
	// 2: the cached point on the path
	// 3: each node's direction and distance to its next optimized node, as cached.  A node moved
	//    after its link was set keeps the old values, and computePointOnPath reads them.
  XferVersion currentVersion = 3;
  XferVersion version = currentVersion;
  xfer->xferVersion( &version, currentVersion );

	PathNode *node = m_path;
	Int count = 0;
	while (node) {
		count++;
		node = node->getNext();
	}
	xfer->xferInt(&count);

	if (xfer->getXferMode() == XFER_SAVE)	{	
		node = m_pathTail;  // Write them out backwards.
		while (node) {
			node->m_id = count;
			xfer->xferInt(&count);
			Coord3D pos = *node->getPosition();
			xfer->xferCoord3D(&pos);
			PathfindLayerEnum layer = node->getLayer();
			xfer->xferUser(&layer, sizeof(layer));
			Bool canOpt = node->getCanOptimize();
			xfer->xferBool(&canOpt);
			Int id = -1;
			Coord2D optDir;
			Real optDist;
			if (node->getNextOptimized(&optDir, &optDist)) {
				id = node->getNextOptimized()->m_id;
			}
			xfer->xferInt(&id);
			xfer->xferReal(&optDir.x);
			xfer->xferReal(&optDir.y);
			xfer->xferReal(&optDist);
			count--;
			node = node->getPrevious();
		}
		DEBUG_ASSERTCRASH(count==0, ("Wrong data count"));
	} else {
		m_cpopValid = FALSE;
		while (count) {
			Int nodeId;
			xfer->xferInt(&nodeId);
			DEBUG_ASSERTCRASH(nodeId==count, ("Bad data"));
			Coord3D pos;
			xfer->xferCoord3D(&pos);
			PathfindLayerEnum layer;
			xfer->xferUser(&layer, sizeof(layer));
			Bool canOpt;
			xfer->xferBool(&canOpt);
			Int optID = -1;
			xfer->xferInt(&optID);
			Coord2D optDir = { 0.0f, 0.0f };
			Real optDist = 0.0f;
			if (version >= 3) {
				xfer->xferReal(&optDir.x);
				xfer->xferReal(&optDir.y);
				xfer->xferReal(&optDist);
			}
			PathNode *node = newInstance(PathNode);
			node->m_id = nodeId;
			node->setPosition(&pos);
			node->setLayer(layer);
			node->setCanOptimize(canOpt);
			PathNode *optNode = NULL;
			if (optID > 0) {
				optNode = m_path;
				while (optNode && optNode->m_id != optID) {
					optNode = optNode->getNext();
				}
				DEBUG_ASSERTCRASH (optNode && optNode->m_id == optID, ("Could not find optimized link."));
			}
			m_path = node->prependToList(m_path);
			if (m_pathTail == NULL)
				m_pathTail = node;
			if (optNode) {
				node->setNextOptimized(optNode);
				if (version >= 3)
					node->friend_setNextOptimizedCache(optDir, optDist);
			}
			count--;
		}
	}

	xfer->xferBool(&m_isOptimized);
	Int obsolete1 = 0;
	xfer->xferInt(&obsolete1);	
	UnsignedInt obsolete2 = 0;	// was written uninitialised: two saves of one path differed by stack garbage
	xfer->xferUnsignedInt(&obsolete2);
	xfer->xferBool(&m_blockedByAlly);

	/* computePointOnPath hands back the same answer for several frames, and a vehicle brakes for the
		 next bend by it, so a game loaded without the cache drives its next frames from a fresh answer
		 the uninterrupted game never saw. */
	if (version >= 2)
	{
		xfer->xferBool(&m_cpopValid);
		xfer->xferInt(&m_cpopCountdown);
		xfer->xferCoord3D(&m_cpopIn);
		xfer->xferReal(&m_cpopOut.distAlongPath);
		xfer->xferCoord3D(&m_cpopOut.posOnPath);
		xfer->xferUser(&m_cpopOut.layer, sizeof(m_cpopOut.layer));
		xfer->xferReal(&m_cpopOut.bendDist);
		xfer->xferReal(&m_cpopOut.bendCos);
		Int recentID = m_cpopRecentStart ? m_cpopRecentStart->m_id : -1;
		xfer->xferInt(&recentID);
		if (xfer->getXferMode() == XFER_LOAD)
		{
			m_cpopRecentStart = NULL;
			for (const PathNode *recent = m_path; recent && recentID > 0; recent = recent->getNext())
			{
				if (recent->m_id == recentID)
				{
					m_cpopRecentStart = recent;
					break;
				}
			}
		}
	}


#if defined _DEBUG || defined _INTERNAL
	if (TheGlobalData->m_debugAI == AI_DEBUG_PATHS)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		Coord3D pos;
		addIcon(NULL, 0, 0, color); // erase feedback.
		for( PathNode *node = getFirstNode(); node; node = node->getNext() )
		{

			// create objects to show path - they decay

			pos = *node->getPosition();
			addIcon(&pos, PATHFIND_CELL_SIZE_F*.25f, 200, color);
		}

		// show optimized path
		for( node = getFirstNode(); node; node = node->getNextOptimized() )
		{
			pos = *node->getPosition();
			addIcon(&pos, PATHFIND_CELL_SIZE_F*.8f, 200, color);
		}
		TheAI->pathfinder()->setDebugPath(this);
	}
#endif
}  // end xfer

// ------------------------------------------------------------------------------------------------
/** Load post process */
// ------------------------------------------------------------------------------------------------
void Path::loadPostProcess( void )
{
}  // end loadPostProcess

/**
 * Create a new node at the head of the path
 */
void Path::prependNode( const Coord3D *pos, PathfindLayerEnum layer )
{
	PathNode *node = newInstance(PathNode);

	node->setPosition( pos );
	node->setLayer(layer);

	m_path = node->prependToList( m_path );

	if (m_pathTail == NULL)
		m_pathTail = node;

	m_isOptimized = false;

#ifdef CPOP_STARTS_FROM_PREV_SEG
	m_cpopRecentStart = NULL;
#endif
}

/**
 * Create a new node at the tail of the path
 */
void Path::appendNode( const Coord3D *pos, PathfindLayerEnum layer )
{
	if (m_isOptimized && m_pathTail) 
	{
		/* Check for duplicates. */
		if (pos->x == m_pathTail->getPosition()->x && pos->y == m_pathTail->getPosition()->y) {
			DEBUG_LOG(("Warning - Path Seg length == 0, ignoring. john a.\n"));
			return;
		}
	}
	PathNode *node = newInstance(PathNode);

	node->setPosition( pos );
	node->setLayer(layer);

	// m_pathTail is always the last node of a non-empty m_path, so append there rather than
	// walking the whole list to find the end (appendToList) for every node added.
	if (m_path == NULL)
		m_path = node;
	else
		m_pathTail->append( node );

	if (m_isOptimized && m_pathTail)
	{
		m_pathTail->setNextOptimized(node);
	}

	m_pathTail = node;

#ifdef CPOP_STARTS_FROM_PREV_SEG
	m_cpopRecentStart = NULL;
#endif
}
/**
 * Create a new node at the tail of the path
 */
void Path::updateLastNode( const Coord3D *pos )
{
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(pos);
	if (m_pathTail) {
		m_pathTail->setPosition(pos);
		m_pathTail->setLayer(layer);
	}
	if (m_isOptimized && m_pathTail) 
	{
		PathNode *node = m_path;
		while(node && node->getNextOptimized() != m_pathTail) {
			node = node->getNextOptimized();
		}
		if (node && node->getNextOptimized() == m_pathTail) {
			node->setNextOptimized(m_pathTail);
		}
	}
}

/**
 * Optimize the path by checking line of sight
 */
void Path::optimize( const Object *obj, LocomotorSurfaceTypeMask acceptableSurfaces, Bool blocked )
{
	PathNode *node, *anchor;

	// start with first node in the path
	anchor = getFirstNode();

	Bool firstNode = true;
	PathfindLayerEnum firstLayer = anchor->getLayer();

	// backwards.

	//
	// For each node in the path, check LOS from last node in path, working forward.
	// When a clear LOS is found, keep the resulting straight line segment.
	//
	while( anchor != getLastNode() )
	{
		// find the farthest node in the path that has a clear line-of-sight to this anchor
		Bool optimizedSegment = false;
		PathfindLayerEnum layer = anchor->getLayer();
		PathfindLayerEnum curLayer = anchor->getLayer();
		Int count = 0;
		const Int ALLOWED_STEPS = 3; // we can optimize 3 steps to or from a bridge.  Otherwise, we need to insert a point. jba.
		/* How far ahead one straightening step may look.

			 This walk picks the far end of the line the loop below then tries to draw, and with no
			 limit it runs to the end of the path: a route across the map is three hundred nodes, so
			 the first line tried is three hundred cells long, isLinePassable walks every one of them
			 and runs a movement check on each cell, and when that line fails the next one is 299
			 cells, then 298. That is the shape of the path-building cost that owned three quarters of
			 the logic frames still running over 3ms.

			 The straightening still covers the whole path - the anchor advances and the next step
			 looks another thirty-two nodes on - it just cannot pay for the entire remaining route in
			 one step any more. Thirty-two cells is longer than a unit drives in a second. */
		const Int MAX_OPTIMIZE_LOOKAHEAD = 32;
		for (node = anchor->getNext(); node->getNext(); node=node->getNext()) {
			count++;
			if (count >= MAX_OPTIMIZE_LOOKAHEAD) {
				break;
			}
			if (curLayer==LAYER_GROUND) {
				if (node->getLayer() != curLayer) {
					layer = node->getLayer();
					curLayer = layer;
					if (count > ALLOWED_STEPS) break;
				}
			}	else {
				if (node->getNext()->getLayer() != curLayer) {
					if (count > ALLOWED_STEPS) break;
				}
			}
			curLayer = node->getLayer();
			if (node->getCanOptimize()==false) {
				break;
			}
		}
		if (firstNode) {
			layer = firstLayer;
			firstNode = false;
		}
		//PathfindLayerEnum curLayer = LAYER_GROUND;
		for( ; node != anchor; node = node->getPrevious() )		
		{
			Bool isPassable = false;
			//CRCDEBUG_LOG(("Path::optimize() calling isLinePassable()\n"));
			if (TheAI->pathfinder()->isLinePassable( obj, acceptableSurfaces, layer, *anchor->getPosition(), 
				*node->getPosition(), blocked, false))
			{
				isPassable = true;
			} 
			PathfindCell* cell = TheAI->pathfinder()->getCell( layer, node->getPosition());
			if (cell && cell->getType()==PathfindCell::CELL_CLIFF && !cell->getPinched()) {
				isPassable = true;
			}
			// Horizontal, diagonal, and vertical steps are passable.
			if (!isPassable) {
				Int dx = node->getPosition()->x - anchor->getPosition()->x;
				Int dy = node->getPosition()->y - anchor->getPosition()->y;
				Bool mightBePassable = false;
				if (IABS(dx)==PATHFIND_CELL_SIZE && IABS(dy)==PATHFIND_CELL_SIZE) {
					isPassable = true;
				}
				PathNode *tmpNode;
				if (dx==0) {
					mightBePassable = true;
					for (tmpNode = node->getPrevious(); tmpNode && tmpNode != anchor; tmpNode = tmpNode->getPrevious()) {
						dx = tmpNode->getNext()->getPosition()->x - tmpNode->getPosition()->x;
						if (dx!=0) mightBePassable = false;
					}
				}
				if (dy==0) {
					mightBePassable = true;
					for (tmpNode = node->getPrevious(); tmpNode && tmpNode != anchor; tmpNode = tmpNode->getPrevious()) {
						dy = tmpNode->getNext()->getPosition()->y - tmpNode->getPosition()->y;
						if (dy!=0) mightBePassable = false;
					}
				}
				if (dx == dy) {
					mightBePassable = true;
					for (tmpNode = node->getPrevious(); tmpNode &&   tmpNode != anchor; tmpNode = tmpNode->getPrevious()) {
						dx = tmpNode->getNext()->getPosition()->x - tmpNode->getPosition()->x;
						dy = tmpNode->getNext()->getPosition()->y - tmpNode->getPosition()->y;
						if (dy!=dx) mightBePassable = false;
					}
				}
				if (dx == -dy) {
					mightBePassable = true;
					for (tmpNode = node->getPrevious(); tmpNode &&   tmpNode != anchor; tmpNode = tmpNode->getPrevious()) {
						dx = tmpNode->getNext()->getPosition()->x - tmpNode->getPosition()->x;
						dy = tmpNode->getNext()->getPosition()->y - tmpNode->getPosition()->y;
						if (dy!=-dx) mightBePassable = false;
					}
				}
				if (mightBePassable) {
					isPassable = true;
				}
			}
			if (isPassable) 
			{
				// anchor can directly see this node, make it next in the optimized path
				anchor->setNextOptimized( node );
				anchor = node;
				optimizedSegment = true;
				break;
			}
		}
			
		if (optimizedSegment == false)
		{
			// for some reason, there is no clear LOS between the anchor node and the very next node
			anchor->setNextOptimized( anchor->getNext() );
			anchor = anchor->getNext();
		}
	}

	// the path has been optimized
	m_isOptimized = true;
}

/**
 * Optimize the path by checking line of sight
 */
void Path::optimizeGroundPath( Bool crusher, Int pathDiameter )
{
	PathNode *node, *anchor;

	// start with first node in the path
	anchor = getFirstNode();

	//
	// For each node in the path, check LOS from last node in path, working forward.
	// When a clear LOS is found, keep the resulting straight line segment.
	//
	while( anchor != getLastNode() )
	{
		// find the farthest node in the path that has a clear line-of-sight to this anchor
		Bool optimizedSegment = false;
		PathfindLayerEnum layer = anchor->getLayer();
		PathfindLayerEnum curLayer = anchor->getLayer();
		Int count = 0;
		const Int ALLOWED_STEPS = 3; // we can optimize 3 steps to or from a bridge.  Otherwise, we need to insert a point. jba.
		/* How far ahead one straightening step may look.

			 This walk picks the far end of the line the loop below then tries to draw, and with no
			 limit it runs to the end of the path: a route across the map is three hundred nodes, so
			 the first line tried is three hundred cells long, isLinePassable walks every one of them
			 and runs a movement check on each cell, and when that line fails the next one is 299
			 cells, then 298. That is the shape of the path-building cost that owned three quarters of
			 the logic frames still running over 3ms.

			 The straightening still covers the whole path - the anchor advances and the next step
			 looks another thirty-two nodes on - it just cannot pay for the entire remaining route in
			 one step any more. Thirty-two cells is longer than a unit drives in a second. */
		const Int MAX_OPTIMIZE_LOOKAHEAD = 32;
		for (node = anchor->getNext(); node->getNext(); node=node->getNext()) {
			count++;
			if (count >= MAX_OPTIMIZE_LOOKAHEAD) {
				break;
			}
			if (curLayer==LAYER_GROUND) {
				if (node->getLayer() != curLayer) {
					layer = node->getLayer();
					curLayer = layer;
					if (count > ALLOWED_STEPS) break;
				}
			}	else {
				if (node->getNext()->getLayer() != curLayer) {
					if (count > ALLOWED_STEPS) break;
				}
			}
			curLayer = node->getLayer();
		}

		// find the farthest node in the path that has a clear line-of-sight to this anchor
		for( ; node != anchor; node = node->getPrevious() )		
		{
			Bool isPassable = false;
			//CRCDEBUG_LOG(("Path::optimize() calling isLinePassable()\n"));
			if (TheAI->pathfinder()->isGroundPathPassable( crusher, *anchor->getPosition(), layer,
				*node->getPosition(), pathDiameter))
			{
				isPassable = true;
			} 
			// Horizontal, diagonal, and vertical steps are passable.
			if (!isPassable) {
				Int dx = node->getPosition()->x - anchor->getPosition()->x;
				Int dy = node->getPosition()->y - anchor->getPosition()->y;
				Bool mightBePassable = false;
				PathNode *tmpNode;
				if (dx==0) {
					mightBePassable = true;
					for (tmpNode = node->getPrevious(); tmpNode && tmpNode != anchor; tmpNode = tmpNode->getPrevious()) {
						dx = tmpNode->getNext()->getPosition()->x - tmpNode->getPosition()->x;
						if (dx!=0) mightBePassable = false;
					}
				}
				if (dy==0) {
					mightBePassable = true;
					for (tmpNode = node->getPrevious(); tmpNode && tmpNode != anchor; tmpNode = tmpNode->getPrevious()) {
						dy = tmpNode->getNext()->getPosition()->y - tmpNode->getPosition()->y;
						if (dy!=0) mightBePassable = false;
					}
				}
				if (dx == dy) {
					mightBePassable = true;
					for (tmpNode = node->getPrevious(); tmpNode &&   tmpNode != anchor; tmpNode = tmpNode->getPrevious()) {
						dx = tmpNode->getNext()->getPosition()->x - tmpNode->getPosition()->x;
						dy = tmpNode->getNext()->getPosition()->y - tmpNode->getPosition()->y;
						if (dy!=dx) mightBePassable = false;
					}
				}
				if (dx == -dy) {
					mightBePassable = true;
					for (tmpNode = node->getPrevious(); tmpNode &&   tmpNode != anchor; tmpNode = tmpNode->getPrevious()) {
						dx = tmpNode->getNext()->getPosition()->x - tmpNode->getPosition()->x;
						dy = tmpNode->getNext()->getPosition()->y - tmpNode->getPosition()->y;
						if (dy!=-dx) mightBePassable = false;
					}
				}
				if (mightBePassable) {
					isPassable = true;
				}
			}
			if (isPassable) 
			{
				// anchor can directly see this node, make it next in the optimized path
				anchor->setNextOptimized( node );
				anchor = node;
				optimizedSegment = true;
				break;
			}
		}
			
		if (optimizedSegment == false)
		{
			// for some reason, there is no clear LOS between the anchor node and the very next node
			anchor->setNextOptimized( anchor->getNext() );
			anchor = anchor->getNext();
		}
	}

	// Remove jig/jogs :) jba.
	for (anchor=getFirstNode(); anchor!=NULL; anchor=anchor->getNextOptimized()) {
		node = anchor->getNextOptimized();
		if (node && node->getNextOptimized()) {
			Real dx = node->getPosition()->x - anchor->getPosition()->x;
			Real dy = node->getPosition()->y - anchor->getPosition()->y;
			// If the x & y offsets are less than 2 pathfind cells, kill it.
			if (dx*dx+dy*dy < sqr(PATHFIND_CELL_SIZE_F)*3.9f) {
				anchor->setNextOptimized(node->getNextOptimized());
			}
		}
	}

	// the path has been optimized
	m_isOptimized = true;
}

inline Bool isReallyClose(const Coord3D& a, const Coord3D& b)
{
	const Real CLOSE_ENOUGH = 0.1f;
	return 
		fabs(a.x-b.x) <= CLOSE_ENOUGH &&
		fabs(a.y-b.y) <= CLOSE_ENOUGH &&
		fabs(a.z-b.z) <= CLOSE_ENOUGH;
}

/** Whether the steering point worked out at 'in' still serves a unit that has driven on to 'pos' (computePointOnPath says why) */
inline Bool cpopServesDriven(const Coord3D& pos, const Coord3D& in, const ClosestPointOnPathInfo& last, Real& drivenSqr)
{
	const Real CPOP_REUSE_DRIVEN = PATHFIND_CELL_SIZE_F * 0.5f;
	const Real CPOP_REUSE_MIN_AHEAD = PATHFIND_CELL_SIZE_F * 2.0f;
	const Real CPOP_REUSE_MIN_REMAINING = PATHFIND_CELL_SIZE_F * 4.0f;
	const Real drivenX = pos.x - in.x;
	const Real drivenY = pos.y - in.y;
	drivenSqr = drivenX*drivenX + drivenY*drivenY;
	const Real aheadX = last.posOnPath.x - pos.x;
	const Real aheadY = last.posOnPath.y - pos.y;
	return drivenSqr < sqr(CPOP_REUSE_DRIVEN)
		&& aheadX*aheadX + aheadY*aheadY > sqr(CPOP_REUSE_MIN_AHEAD)
		&& last.distAlongPath > CPOP_REUSE_MIN_REMAINING;
}

/**
 * Given a location, return the closest position on the path.
 * If 'allowBacktrack' is true, the entire path is considered.
 * If it is false, the point computed cannot be prior to previously returned non-backtracking points on this path.
 * Because the path "knows" the direction of travel, it will "lead" the given position a bit
 * to ensure the path is followed in the inteded direction.
 *
 * Note: The path cleanup does not take into account rolling terrain, so we can end up with
 * these situations:
 *
 *           B
 *        ######
 *      ##########
 *  A-##----------##---C
 * #######################
 *
 *
 * When an agent gets to B, he seems far off of the path, but it really not.
 * There are similar problems with valleys.
 *
 * Since agents track the closest path, if a high hill gets close to the underside of
 * a bridge, an agent may 'jump' to the higher path.  This must be avoided in maps.
 *
 * return along-path distance to the end will be returned as function result
 */
/* How far down the line the three steering checks below are allowed to look.

	 They ask one question - can this unit drive straight at that point, or does it have to hug the
	 route - and they ask it again next frame, by which time the unit has moved a quarter of a cell.
	 The point they ask about is the next node of the *optimized* path, and optimizing is what makes
	 the legs long: a team crossing the map gets a leg three hundred cells long, and
	 Pathfinder::isLinePassable walks every cell of it running a movement check over a
	 five-by-five block on each. A sampling profile of a four-player brutal match put 17.3% of the
	 entire game inside Pathfinder::checkForMovement, and 31,590 of those checks in a single logic
	 frame - most of them about ground the unit will not reach for a minute, re-asked from scratch
	 every frame until it gets there.

	 Ten cells is thirty frames of driving at a tank's speed, which is many times longer than the
	 answer stays true anyway: the flags this reads are other units, and they move. Past that
	 distance the near part of the line decides, the unit still aims at the far node, and the frame
	 it gets close enough for the far ground to matter is the frame that checks it. */
/* Twenty cells, fitted over four Twilight Flame matches against no cap at all and against ten and
	 thirty. Ten is fast and drives worse (blocked unit-frames 9,434 a match against 8,516 uncapped);
	 thirty is a shade faster still and lets units wedge again (stuck 162 a match, one of the four
	 carrying 498); twenty is better than uncapped on every column at once. */
static const Real STEER_CHECK_CELLS = 20.0f;

static Coord3D steerCheckTarget( const Coord3D& from, const Coord3D& to )
{
	const Real maxDist = STEER_CHECK_CELLS * PATHFIND_CELL_SIZE_F;
	const Real dx = to.x - from.x;
	const Real dy = to.y - from.y;
	const Real distSqr = dx * dx + dy * dy;
	if( distSqr <= maxDist * maxDist )
		return to;

	const Real scale = maxDist / (Real)sqrt( distSqr );
	Coord3D clamped;
	clamped.x = from.x + dx * scale;
	clamped.y = from.y + dy * scale;
	clamped.z = to.z;
	return clamped;
}

Bool Path::closestPointAndDir( const Coord3D& pos, Coord3D *ptOut, Coord2D *dirOut ) const
{
	if (m_path == NULL) return false;

	Real closeDistSqr = 99999999.9f;
	Bool found = false;

	const PathNode *prevNode = m_path;
	Coord2D segmentDirNorm;
	Real segmentLength;
	for ( const PathNode *node = prevNode->getNextOptimized(&segmentDirNorm, &segmentLength);
				node != NULL;
				node = node->getNextOptimized(&segmentDirNorm, &segmentLength) )
	{
		const Coord3D *prevNodePos = prevNode->getPosition();

		Coord2D toPos;
		toPos.x = pos.x - prevNodePos->x;
		toPos.y = pos.y - prevNodePos->y;

		Real along = segmentDirNorm.x * toPos.x + segmentDirNorm.y * toPos.y;
		if (along < 0.0f) along = 0.0f;
		if (along > segmentLength) along = segmentLength;

		Coord3D pointOnPath;
		pointOnPath.x = prevNodePos->x + along * segmentDirNorm.x;
		pointOnPath.y = prevNodePos->y + along * segmentDirNorm.y;
		pointOnPath.z = prevNodePos->z;

		Real dx = pos.x - pointOnPath.x;
		Real dy = pos.y - pointOnPath.y;
		Real distSqr = dx*dx + dy*dy;
		if (distSqr < closeDistSqr)
		{
			closeDistSqr = distSqr;
			*ptOut = pointOnPath;
			*dirOut = segmentDirNorm;
			found = true;
		}

		prevNode = node;
	}

	return found;
}

void Path::computePointOnPath(
	const Object* obj,
	const LocomotorSet& locomotorSet,
	const Coord3D& pos,
	ClosestPointOnPathInfo& out
)
{
	CRCDEBUG_LOG(("Path::computePointOnPath() fzor %s\n", DescribeObject(obj).str()));

	out.layer = LAYER_GROUND;
	out.posOnPath.zero();
	out.distAlongPath = 0;
	out.bendDist = 0.0f;
	out.bendCos = 1.0f;

	if (m_path == NULL)
	{
		m_cpopValid = false;
		return;
	}
	out.layer = m_path->getLayer();

	if (m_cpopValid && m_cpopCountdown>0 && isReallyClose(pos, m_cpopIn))
	{
		out = m_cpopOut;
		m_cpopCountdown--;
		CRCDEBUG_LOG(("Path::computePointOnPath() end because we're really close\n"));
		return;
	}

	/* A unit that is driving, not standing, used to miss the cache above every frame and pay for the
		 whole answer again: a check of the next twenty cells of road, twenty-five cells around each
		 one, for every moving unit, every frame. In a 530-unit battle that was the single most
		 expensive thing in the game. The steering point is a node well ahead of the unit, and half a
		 cell of driving does not move it, so the answer is kept until the unit has covered that much
		 ground. Near the end of the route, or once the point is close enough to be driven past, it is
		 worked out every frame as before, so arrival and corners are exactly what they were. */
	if (m_cpopValid && m_cpopCountdown>0)
	{
		Real drivenSqr;
		if (cpopServesDriven(pos, m_cpopIn, m_cpopOut, drivenSqr))
		{
			out = m_cpopOut;
			out.distAlongPath -= (Real)sqrt(drivenSqr);
			out.bendDist -= (Real)sqrt(drivenSqr);
			if (out.bendDist < 0.0f)
				out.bendDist = 0.0f;
			m_cpopCountdown--;
			return;
		}
	}
	m_cpopCountdown = MAX_CPOP;

	// default pathPos to end of the path
	out.posOnPath = *getLastNode()->getPosition();

	const PathNode* closeNode = NULL;
	Coord2D toPos;
	Real closeDistSqr = 99999999.9f;
	Real totalPathLength = 0.0f;
	Real lengthAlongPathToPos = 0.0f;

	//
	// Find the closest segment of the path
	//
#ifdef CPOP_STARTS_FROM_PREV_SEG
	const PathNode* prevNode = m_cpopRecentStart;
	if (prevNode == NULL)
		prevNode = m_path;
#else
	const PathNode* prevNode = m_path;
#endif
	Coord2D segmentDirNorm;
	Real segmentLength;

	// note that the seg dir and len returned by this is the dist & vec from 'prevNode' to 'node'
	for ( const PathNode* node = prevNode->getNextOptimized(&segmentDirNorm, &segmentLength); 
				node != NULL; 
				node = node->getNextOptimized(&segmentDirNorm, &segmentLength) )
	{
		const Coord3D* prevNodePos = prevNode->getPosition();
		const Coord3D* nodePos = node->getPosition();

		// compute vector from start of segment to pos
		toPos.x = pos.x - prevNodePos->x;
		toPos.y = pos.y - prevNodePos->y;

		// compute distance projection of 'toPos' onto segment
		Real alongPathDist = segmentDirNorm.x * toPos.x + segmentDirNorm.y * toPos.y;
				
		Coord3D pointOnPath;
		if (alongPathDist < 0.0f)
		{
			// projected point is before start of segment, use starting point
			alongPathDist = 0.0f;
			pointOnPath = *prevNodePos;
		}
		else if (alongPathDist > segmentLength)
		{
			// projected point is beyond end of segment, use end point
			if (node->getNextOptimized() == NULL)
			{
				alongPathDist = segmentLength;
				pointOnPath = *nodePos;
			}
			else
			{
				// beyond the end of this segment, skip this segment
				// if bend is sharp, start of next segment will grab this point
				// if bend is gradual, the point will project into the next segment
				totalPathLength += segmentLength;
				prevNode = node;
				continue;
			}
		}
		else
		{
			// projected point is on this segment, compute it
			pointOnPath.x = prevNodePos->x + alongPathDist * segmentDirNorm.x;
			pointOnPath.y = prevNodePos->y + alongPathDist * segmentDirNorm.y;
			pointOnPath.z = 0;
		}

		// compute distance to point on path, and track the closest we've found so far
		Coord2D offset;
		offset.x = pos.x - pointOnPath.x;
		offset.y = pos.y - pointOnPath.y;

		Real offsetDistSqr = offset.x*offset.x + offset.y*offset.y;
		if (offsetDistSqr < closeDistSqr)
		{
			closeDistSqr = offsetDistSqr;
			closeNode = prevNode;
			out.posOnPath = pointOnPath;

			lengthAlongPathToPos = totalPathLength + alongPathDist;
		}

		// add this segment's length to find total path length
		/// @todo Precompute this and store in path
		totalPathLength += segmentLength;
		prevNode = node;
		DUMPCOORD3D(&pointOnPath);
	}

#ifdef CPOP_STARTS_FROM_PREV_SEG
	m_cpopRecentStart = closeNode;
#endif

	//
	// Compute the goal movement position for this agent
	//
	if (closeNode && closeNode->getNextOptimized())
	{
		// note that the seg dir and len returned by this is the dist & vec from 'closeNode' to 'closeNext'
		const PathNode* closeNext = closeNode->getNextOptimized(&segmentDirNorm, &segmentLength);
		const Coord3D* nextNodePos = closeNext->getPosition();
		const Coord3D* closeNodePos = closeNode->getPosition();
		
		const PathNode* closePrev = closeNode->getPrevious();
		if (closePrev && closePrev->getLayer() > LAYER_GROUND) 
		{
			out.layer = closeNode->getLayer();
		}
		if (closeNode->getLayer() > LAYER_GROUND) 
		{
			out.layer = closeNode->getLayer();
		}

		if (closeNext->getLayer() > LAYER_GROUND) 
		{
			out.layer = closeNext->getLayer();
		}

		// compute vector from start of segment to pos
		toPos.x = pos.x - closeNodePos->x;
		toPos.y = pos.y - closeNodePos->y;

		// compute distance projection of 'toPos' onto segment
		Real alongPathDist = segmentDirNorm.x * toPos.x + segmentDirNorm.y * toPos.y;

		// we know this is the closest segment, so don't allow farther back than the start node
		if (alongPathDist < 0.0f)
			alongPathDist = 0.0f;

		/* The bend at the end of this segment, for a vehicle to brake into before it gets there
			 rather than find out at the corner. The last node is no bend: the stop is planned anyway. */
		const PathNode* afterNext = closeNext->getNextOptimized();
		if (afterNext)
		{
			Real outX = afterNext->getPosition()->x - nextNodePos->x;
			Real outY = afterNext->getPosition()->y - nextNodePos->y;
			Real outLen = sqrt(outX*outX + outY*outY);
			if (outLen > 0.001f)
			{
				out.bendCos = (segmentDirNorm.x * outX + segmentDirNorm.y * outY) / outLen;
				out.bendDist = segmentLength - alongPathDist;
				if (out.bendDist < 0.0f)
					out.bendDist = 0.0f;
			}
		}

		// compute distance of point from this path segment
		Real toDistSqr = sqr(toPos.x) + sqr(toPos.y);
		Real offsetDistSq = toDistSqr - sqr(alongPathDist);
		Real offsetDist = (offsetDistSq <= 0.0) ? 0.0 : sqrt(offsetDistSq);

		// If we are basically on the path, return the next path node as the movement goal.
		// However, the farther off the path we get, the movement goal becomes closer to our
		// projected position on the path.  If we are very far off the path, we will move 
		// directly towards the nearest point on the path, and not the next path node.
		const Real maxPathError = 3.0f * PATHFIND_CELL_SIZE_F;
		const Real maxPathErrorInv = 1.0 / maxPathError;
		Real k = offsetDist * maxPathErrorInv;
		if (k > 1.0f)
			k = 1.0f;

		Bool gotPos = false;
		CRCDEBUG_LOG(("Path::computePointOnPath() calling isLinePassable() 1\n"));
		if (TheAI->pathfinder()->isLinePassable( obj, locomotorSet.getValidSurfaces(), out.layer, pos,
			steerCheckTarget( pos, *nextNodePos ), false, true ))
		{
			out.posOnPath = *nextNodePos;
			gotPos = true;

			Bool tryAhead = alongPathDist > segmentLength * 0.5;
			if (closeNext->getCanOptimize() == false) 
			{
				tryAhead = false; // don't go past no-opt nodes.
			}
			if (closeNode->getLayer() != closeNext->getLayer()) 
			{
				tryAhead = false; // don't go past layers.
			}
			if (obj->getLayer()!=LAYER_GROUND) {
				tryAhead = false;
			}
			Bool veryClose = false;
			if (segmentLength-alongPathDist<1.0f) {
				tryAhead = true;
				veryClose = true;
			}
			if (tryAhead) 
			{
				// try next segment middle.	
				const PathNode *next = closeNext->getNextOptimized();
				if (next) 
				{
					Coord3D tryPos;
					tryPos.x = (nextNodePos->x + next->getPosition()->x) * 0.5;
					tryPos.y = (nextNodePos->y + next->getPosition()->y) * 0.5;
					tryPos.z = nextNodePos->z;
					CRCDEBUG_LOG(("Path::computePointOnPath() calling isLinePassable() 2\n"));
					if (veryClose || TheAI->pathfinder()->isLinePassable( obj, locomotorSet.getValidSurfaces(), closeNext->getLayer(), pos, steerCheckTarget( pos, tryPos ), false, true ))
					{
						gotPos = true;
						out.posOnPath = tryPos;
					}
				}
			}
		} 
		else if (k > 0.5f) 
		{
			Real tryDist = alongPathDist + (0.5) * (segmentLength - alongPathDist);

			// projected point is on this segment, compute it
			out.posOnPath.x = closeNodePos->x + tryDist * segmentDirNorm.x;
			out.posOnPath.y = closeNodePos->y + tryDist * segmentDirNorm.y;
			out.posOnPath.z = closeNodePos->z;

			CRCDEBUG_LOG(("Path::computePointOnPath() calling isLinePassable() 3\n"));
			if (TheAI->pathfinder()->isLinePassable( obj, locomotorSet.getValidSurfaces(), out.layer, pos, steerCheckTarget( pos, out.posOnPath ), false, true ))
			{
				k = 0.5f;
				gotPos = true;
			}
		}	

		// if we are on the path (k == 0), then alongPathDist == segmentLength
		// if we are way off the path (k == 1), then alongPathDist is unchanged, and it projection of actual pos
		alongPathDist += (1.0f - k) * (segmentLength - alongPathDist);

		if (!gotPos) 
		{
			if (alongPathDist > segmentLength)
			{
				alongPathDist = segmentLength;
				out.posOnPath = *nextNodePos;
			}
			else
			{
				// projected point is on this segment, compute it
				out.posOnPath.x = closeNodePos->x + alongPathDist * segmentDirNorm.x;
				out.posOnPath.y = closeNodePos->y + alongPathDist * segmentDirNorm.y;
				out.posOnPath.z = closeNodePos->z;
				Real dx = fabs(pos.x - out.posOnPath.x);
				Real dy = fabs(pos.y - out.posOnPath.y);
				if (dx<1 && dy<1 && closeNode->getNextOptimized() && closeNode->getNextOptimized()->getNextOptimized()) {
					out.posOnPath = *closeNode->getNextOptimized()->getNextOptimized()->getPosition();
				}
			}
		}
	}

	/* The route is a band, not a line.
		 Everything above picked a point on the centre line, which is why twenty tanks handed twenty
		 routes down the same open ground drive nose to tail: they are all steering at the same
		 metre of it.  This slides the steering point sideways to the unit's own lane across
		 whatever width the ground allows where it is standing, so a wide field is used as a wide
		 field and a doorway squeezes the same units back into a line without anybody deciding to
		 queue.  Two things it must not break: the unit still has to reach the cell reserved for it
		 at the end, so the band closes onto the centre over the last few cells, and it still has
		 to be able to drive at whatever it is aimed at, so a lane point with something in the way
		 is dropped and the centre kept. */
	if (closeNode != NULL && closeNode->getNextOptimized() != NULL)
	{
		const AIUpdateInterface *ai = obj ? obj->getAIUpdateInterface() : NULL;
		if (ai && ai->hasLaneFraction())
		{
			const PathNode *nextNode = closeNode->getNextOptimized();
			const Coord3D *segA = closeNode->getPosition();
			const Coord3D *segB = nextNode->getPosition();
			Coord2D dirIn;
			dirIn.x = segB->x - segA->x;
			dirIn.y = segB->y - segA->y;
			Real segLen = dirIn.length();
			if (segLen > 0.001f)
			{
				dirIn.x /= segLen;
				dirIn.y /= segLen;

				/* Which way the route is heading where the steering point actually is, which is not
					 always the segment the unit is standing beside: everything above will happily hand
					 back the corner node itself, or the middle of the segment after it.  Measuring the
					 lane sideways to the old heading then puts the point beside the corner instead of
					 past it - on a sharp turn, behind the unit - and that is the tank that stops at the
					 bend and turns on the spot. */
				Coord2D dirOut = dirIn;
				const PathNode *afterNext = nextNode->getNextOptimized();
				if (afterNext)
				{
					Coord2D d;
					d.x = afterNext->getPosition()->x - segB->x;
					d.y = afterNext->getPosition()->y - segB->y;
					if (d.length() > 0.001f)
					{
						d.normalize();
						dirOut = d;
					}
				}

				Real atPoint = (out.posOnPath.x - segA->x) * dirIn.x + (out.posOnPath.y - segA->y) * dirIn.y;
				Coord2D dir = (atPoint >= segLen - 0.1f) ? dirOut : dirIn;

				Coord2D left, right;
				left.x = -dir.y;	left.y = dir.x;
				right.x = dir.y;	right.y = -dir.x;

				Pathfinder *pf = TheAI->pathfinder();
				Real leftRoom = pf->laneExtent( obj, locomotorSet, out.layer, &out.posOnPath, &left );
				Real rightRoom = pf->laneExtent( obj, locomotorSet, out.layer, &out.posOnPath, &right );
				Real lateral = Pathfinder_laneOffset( ai->getLaneFraction(), leftRoom, rightRoom );

				// and it is shut some way before the goal, not at it
				Real remaining = totalPathLength - lengthAlongPathToPos;
				lateral *= Pathfinder_laneTaper( remaining );

				Bool applied = FALSE;
				if (fabs(lateral) > 0.5f)
				{
					Coord3D lanePos = out.posOnPath;
					lanePos.x += left.x * lateral;
					lanePos.y += left.y * lateral;

					/* Never hand back a point on the other side of the unit from the one the route
						 asked for.  Sliding sideways can cross the unit's own position, and a unit told
						 to drive at something behind it turns round to face it instead of driving on. */
					Real ahead = (out.posOnPath.x - pos.x) * (lanePos.x - pos.x)
										 + (out.posOnPath.y - pos.y) * (lanePos.y - pos.y);

					if (ahead > 0.0f && pf->isLinePassable( obj, locomotorSet.getValidSurfaces(), out.layer, pos,
								steerCheckTarget( pos, lanePos ), false, true ))
					{
						out.posOnPath = lanePos;
						applied = TRUE;
					}
				}

				/* The last place a lane can die: the band measured as one cell wide, the taper closed
					 it, or the line to the lane point is not drivable. Logged once a second per unit -
					 every frame is a megabyte a minute and says nothing more. */
				if (TheGlobalData->m_showLanes && (TheGameLogic->getFrame() % LOGICFRAMES_PER_SECOND) == 0)
				{
					DEBUG_LOG(("SHOWLANES cpop: unit %d lane=%.2f room=%.0f/%.0f left=%.0f lateral=%.1f applied=%d\n",
						obj->getID(), ai->getLaneFraction(), leftRoom, rightRoom, remaining, lateral,
						applied ? 1 : 0));
				}
			}
		}
	}

	if (!LogicJobs::isWorkerThread())		// (G148) the logic's alone
		TheAI->pathfinder()->setDebugPathPosition( &out.posOnPath );

	out.distAlongPath = totalPathLength - lengthAlongPathToPos;

	Coord3D delta;
	delta.x = out.posOnPath.x - pos.x;
	delta.y = out.posOnPath.y - pos.y;
	delta.z = 0;
	Real lenDelta = delta.length();
	if (lenDelta > out.distAlongPath && out.distAlongPath > PATHFIND_CLOSE_ENOUGH) 
	{
		out.distAlongPath = lenDelta;
	}

	m_cpopIn = pos;
	m_cpopOut = out;
	m_cpopValid = true;
	CRCDEBUG_LOG(("Path::computePointOnPath() end\n"));

}

// ------------------------------------------------------------------------------------------------
/** (G148, rules generation 46) AIPathfind.h.  A tick's units had each its next steering point worked out on its turn: the
	* nearest stretch of its road, a look down it past every cell a unit stands in, the room to both sides of it - half a
	* millisecond of the logic thread's in a big match, a third of a microsecond at a time and most of it waiting for the map's
	* cells.  Between two ticks the helpers do it, and the thread has nothing else to do. */
// ------------------------------------------------------------------------------------------------
void Path::computePointAhead( const Object *obj, const LocomotorSet& locomotorSet )
{
	if (m_path == NULL)
		return;
	const Coord3D pos = *obj->getPosition();
	if (m_cpopValid && m_cpopCountdown > 0)
	{
		Real drivenSqr;
		if (isReallyClose(pos, m_cpopIn) || cpopServesDriven(pos, m_cpopIn, m_cpopOut, drivenSqr))
			return;		// the unit's turn finds its last answer good
	}
	ClosestPointOnPathInfo info;
	computePointOnPath(obj, locomotorSet, pos, info);
}


/**
	Given a position, computes the distance to the goal.  Returns 0 if we are past the goal.
	Returns the goal position in goalPos.  This is intended for use with flying paths, that go
	directly to the goal and don't consider obstacles.  jba.
 */
Real Path::computeFlightDistToGoal( const Coord3D *pos, Coord3D& goalPos, Real nodeReachedDist )
{
	if (m_path == NULL)
	{
		goalPos.x = 0.0f;
		goalPos.y = 0.0f;
		goalPos.z = 0.0f;
		return 0.0f;
	}
	const PathNode *curNode = getFirstNode();
	if (m_cpopRecentStart) {
		curNode = m_cpopRecentStart;
	} else {
		m_cpopRecentStart = curNode;
	}
	const PathNode *nextNode = curNode->getNextOptimized();
	goalPos = *curNode->getPosition();
	Real distance = 0;
	Bool useNext = true;
	while (nextNode) {

		if (useNext) {
			goalPos = *nextNode->getPosition();
		}

		Coord3D startPos = *curNode->getPosition();
		Coord3D endPos = *nextNode->getPosition();

		Coord2D posToGoalVector;
		// posToGoalVector is pos to goalPos vector.
		posToGoalVector.x = endPos.x - pos->x;
		posToGoalVector.y = endPos.y - pos->y;

		// pathVector is the startPos to goal pos vector.
		Coord2D pathVector;
		pathVector.x = endPos.x - startPos.x;
		pathVector.y = endPos.y - startPos.y;

		// Normalize pathVector
		pathVector.normalize();

		// Dot product is the posToGoal vector projected onto the path vector.
		Real dotProduct = posToGoalVector.x*pathVector.x	+ posToGoalVector.y*pathVector.y;
		if (dotProduct>=nodeReachedDist) {
			distance += dotProduct;
			useNext = false;
		}	else if (useNext) {
			m_cpopRecentStart = nextNode;
		}
		curNode = nextNode;
		nextNode = curNode->getNextOptimized();
	}
	return distance;

}

//-----------------------------------------------------------------------------------
Int Path::getFlightNodesAfter( const Coord3D &goal, Coord3D *to, Int most ) const
{
	const PathNode *node = m_cpopRecentStart ? m_cpopRecentStart : m_path;
	while (node != NULL && (node->getPosition()->x != goal.x || node->getPosition()->y != goal.y))
		node = node->getNextOptimized();
	Int count = 0;
	if (node != NULL)
		for (node = node->getNextOptimized(); node != NULL && count < most; node = node->getNextOptimized())
			to[ count++ ] = *node->getPosition();
	return count;
}

//-----------------------------------------------------------------------------------
Real Path::computeFlightRouteLeft( const Coord3D *pos, Real *bendDist, Real *bendCos ) const
{
	*bendDist = 0.0f;
	*bendCos = 1.0f;
	const PathNode *curNode = m_cpopRecentStart ? m_cpopRecentStart : m_path;
	if (curNode == NULL)
		return 0.0f;
	Coord2D dir;
	Real length;
	const PathNode *nextNode = curNode->getNextOptimized(&dir, &length);
	if (nextNode == NULL)
		return 0.0f;

	Real left = (nextNode->getPosition()->x - pos->x) * dir.x + (nextNode->getPosition()->y - pos->y) * dir.y;
	if (left < 0.0f)
		left = 0.0f;
	Real toNext = left;

	/* A corner rounded into an arc is many small bends; the one braked for is the whole turn off this
		 segment's heading within BEND_LOOK past the node steered for, so the speed comes down before the
		 arc and stays down round it. */
	const Real BEND_LOOK = 4.0f * PATHFIND_CELL_SIZE_F;
	Coord2D outDir;
	for (const PathNode *node = nextNode->getNextOptimized(&outDir, &length); node; node = node->getNextOptimized(&outDir, &length))
	{
		if (left - toNext < BEND_LOOK)
		{
			Real turnCos = dir.x * outDir.x + dir.y * outDir.y;
			if (turnCos < *bendCos)
			{
				*bendCos = turnCos;
				*bendDist = toNext;
			}
		}
		left += length;
	}
	return left;
}
//-----------------------------------------------------------------------------------

/* How many cells the queued searches may look at in one logic frame. EA's 5000 is about 3.5ms of
	 searching on this machine, and the queue spends all of it whenever there is work: with every
	 other cost in the frame trimmed, the pathfind queue owned 3,798 of the 5,312 frames that still
	 ran over 3ms in a four-player match.

	 Halving it to 2500 was tried and is worse at everything except the very tail. Four matches:
	 mean frame 1.38ms to 1.47, blocked unit-frames 7,673 to 8,318, units left stuck 9.8 to 26.8,
	 and the total search work went UP - 7.56 million cell expansions to 9.79 million, 5,885ms of
	 pathfinding a match to 6,946. A unit whose answer is late does not wait quietly: it stands in
	 the way, gets shoved, and asks again.

	 Tried a second time next to the request cap below, in case the cap changed the arithmetic: it
	 does not. 2500 cells with three requests a frame gives mean 1.24ms to 1.30 and blocked 7,191 to
	 9,837. Cells are the wrong knob on this queue; requests are the right one.

	 Those numbers are at 30 logic frames a second. At 60 the budget is halved, so the queue searches
	 the same 150,000 cells a second it was fitted at and a frame half as long spends half the time. */
enum { PATHFIND_CELLS_PER_FRAME = 5000 / LOGICFRAMES_PER_RETAIL_FRAME }; // Number of cells we will search pathfinding per frame.
// A* open+closed sets draw from this pool; running dry aborts the search (no path) after
// burning the time.  Retail 30000 was sized for 2003 memory - a long detour around a
// mountain on a large map can need more.  48 bytes each, so this is ~7 MB.
enum {CELL_INFOS_TO_ALLOCATE = 150000};
PathfindCellInfo *PathfindCellInfo::s_infoArray = NULL;
PathfindCellInfo *PathfindCellInfo::s_firstFree = NULL;
thread_local PathfindCellInfo::WorkerPool *PathfindCellInfo::t_infoPool = NULL;		// (G81) see the header						
/**
 * Allocates a pool of pathfind cell infos.
 */
void PathfindCellInfo::allocateCellInfos(void) 
{
	releaseCellInfos();
	s_infoArray = MSGNEW("PathfindCellInfo") PathfindCellInfo[CELL_INFOS_TO_ALLOCATE];	// pool[]ify
	s_infoArray[CELL_INFOS_TO_ALLOCATE-1].m_pathParent = NULL;
	s_infoArray[CELL_INFOS_TO_ALLOCATE-1].m_isFree = true;
	s_firstFree = s_infoArray;
	for (Int i=0; i<CELL_INFOS_TO_ALLOCATE-1; i++) {
		s_infoArray[i].m_pathParent = &s_infoArray[i+1];
		s_infoArray[i].m_isFree = true; 
	}
}

/**
 * Releases a pool of pathfind cell infos.
 */
void PathfindCellInfo::releaseCellInfos(void) 
{
	if (s_infoArray==NULL) {
		return; // haven't allocated any yet.
	}
	Int count=0;
	while (s_firstFree) {
		count++;
		DEBUG_ASSERTCRASH(s_firstFree->m_isFree, ("Should be freed."));
		s_firstFree = s_firstFree->m_pathParent;
	}
	DEBUG_ASSERTCRASH(count==CELL_INFOS_TO_ALLOCATE, ("Error - Allocated cellinfos."));
	delete s_infoArray;
	s_infoArray = NULL;
	s_firstFree = NULL;
}

/**
 * Gets a pathfindcellinfo.
 */
PathfindCellInfo *PathfindCellInfo::getACellInfo(PathfindCell *cell,const ICoord2D &pos) 
{
	PathfindCellInfo *info = NULL;
	WorkerPool *workerPool = g_pfWorkerPhase ? t_infoPool : NULL;
	if (workerPool) {
		// (G81) a worker search's: its freed records first, then the room's in order
		info = workerPool->firstFree;
		if (info)
			workerPool->firstFree = info->m_pathParent;
		else if (workerPool->bumpNext < workerPool->bumpEnd)
			info = workerPool->bumpNext++;
	}	else {
		info = s_firstFree;
		if (s_firstFree) {
			DEBUG_ASSERTCRASH(s_firstFree->m_isFree, ("Should be freed."));
			s_firstFree = s_firstFree->m_pathParent;
		}
	}
	if (info) {
		info->m_isFree = false;  // Just allocated it.
		info->m_cell = cell;
		info->m_pos = pos;

		info->m_nextOpen = NULL;
		info->m_prevOpen = NULL;
		info->m_pathParent = NULL;
		info->m_costSoFar = 0;
		info->m_totalCost = 0;
		info->m_travelSoFar = 0;
		info->m_open = 0;
		info->m_closed = 0;
		info->m_openBucket = 0;
		info->m_goalUnitID = INVALID_ID;
		info->m_posUnitID = INVALID_ID;
		info->m_goalAircraftID = INVALID_ID;
		info->m_allyBlocked = 0;
		info->m_allyKnown = 0;
	}
	return info;
}

/**
 * Returns a pathfindcellinfo.
 */
void PathfindCellInfo::releaseACellInfo(PathfindCellInfo *theInfo) 
{
	DEBUG_ASSERTCRASH(!theInfo->m_isFree, ("Shouldn't be free."));
	WorkerPool *workerPool = g_pfWorkerPhase ? t_infoPool : NULL;
	if (workerPool) {
		theInfo->m_pathParent = workerPool->firstFree;
		workerPool->firstFree = theInfo;
		theInfo->m_isFree = true;
		return;
	}
	theInfo->m_pathParent = s_firstFree;
	s_firstFree = theInfo;
	s_firstFree->m_isFree = true;
}

//-----------------------------------------------------------------------------------

/**
 * Constructor
 */
PathfindCell::PathfindCell( void ) :m_info(NULL)
{ 
	reset();
}

/**
 * Destructor
 */
PathfindCell::~PathfindCell( void ) 
{ 	
	if (m_info) PathfindCellInfo::releaseACellInfo(m_info);
	m_info = NULL;
	static bool warn = true;
	if (warn) {
		warn = false;
		DEBUG_LOG( ("PathfindCell::~PathfindCell m_info Allocated."));
	}
}

/**
 * Reset the cell to default values
 */
void PathfindCell::reset( ) 
{ 
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	m_type = PathfindCell::CELL_CLEAR; 
	m_flags = PathfindCell::NO_UNITS;
	m_zone = 0;
	m_aircraftGoal = false;
	m_pinched = false;
	m_obstacleID = INVALID_ID;
	m_blockedByAlly = false;
	m_obstacleIsFence = false;
	m_obstacleIsTransparent = false;
	if (mi) {
		PathfindCellInfo::releaseACellInfo(mi);
		mi = NULL;
	}
	m_connectsToLayer = LAYER_INVALID;
	m_layer = LAYER_GROUND;
	
}

/**
 * Reset the pathfinding values in the cell.
 */
Bool PathfindCell::startPathfind( PathfindCell *goalCell  ) 
{ 
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	DEBUG_ASSERTCRASH(mi, ("Has to have info."));
	mi->m_nextOpen = NULL;
	mi->m_prevOpen = NULL;
	mi->m_pathParent = NULL;
	mi->m_costSoFar = 0;		// start node, no cost to get here
	mi->m_totalCost = 0;
	mi->m_travelSoFar = 0;	// and no ground covered, which is a different number
	if (goalCell) {
		mi->m_totalCost = friend_searchCost( costToGoal( goalCell ) );	// (G82) saturates on a tall map
	}
	// the caller assigns this cell to m_openList by hand rather than linking it in, so it
	// is not really on a list; saying it is only makes releaseInfo() refuse to free it
	mi->m_open = FALSE;
	mi->m_closed = FALSE;
	return true;
}
/**
 * Set the parent pointer.
 */
void PathfindCell::setParentCell( PathfindCell* parent  ) 
{ 
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	DEBUG_ASSERTCRASH(mi, ("Has to have info."));
	mi->m_pathParent = parent->info();
	Int dx = mi->m_pos.x - parent->info()->m_pos.x;
	Int dy = mi->m_pos.y - parent->info()->m_pos.y;
	if (dx<-1 || dx>1 || dy<-1 || dy>1) {
		DEBUG_CRASH(("Invalid parent index."));
	}
}

/**
 * Set the parent pointer.
 */
void PathfindCell::setParentCellHierarchical( PathfindCell* parent  ) 
{ 
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	DEBUG_ASSERTCRASH(mi, ("Has to have info."));
	mi->m_pathParent = parent->info();
}

/**
 * Reset the parent cell.
 */
void PathfindCell::clearParentCell( void  ) 
{ 
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	DEBUG_ASSERTCRASH(mi, ("Has to have info."));
	mi->m_pathParent = NULL;
}


static void pfWorkerRecordsRefused( void );		// (G106) below, where PathfindWorkerAbort is

/**
 * Allocates an info record for a cell.
 */
Bool PathfindCell::allocateInfo( const ICoord2D &pos ) 
{ 
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	if (!mi) {
		mi = PathfindCellInfo::getACellInfo(this, pos);
		// every caller treats this as "give up on this search"; it is the signature of a search
		// that grew too large, so it is worth a count rather than a silent early out
		if (mi == NULL && !pfOnWorker())
			thePFOutOfCells++;
		else if (mi == NULL)
		{
			t_pfWorkerOutOfRecords++;		// (G85) diagnostics: the room's records, not the game's
			pfWorkerRecordsRefused();
		}
		return (mi != NULL);
	}
	return true;
}

/**
 * Releases an info record for a cell.
 */
void PathfindCell::releaseInfo( void )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	// still on a search's open or closed list: a unit left the cell while a search stopped by the
	// queue's budget holds it.  The parent link is that search's route, and the search hands the
	// info back itself when it ends.
	if (mi && (mi->m_prevOpen || mi->m_nextOpen || mi->m_open || mi->m_closed)) {
		return;
	}
	// a cell that did not make it onto the final path keeps its parent link, and the info
	// that link points at gets recycled under it - clear it before any of the early outs
	if (mi) {
		mi->m_pathParent = NULL;
	}
	if (m_type==PathfindCell::CELL_OBSTACLE) {
		return;
	}
	if (m_flags!=NO_UNITS) {
		return;
	}
	if (m_aircraftGoal) {
		return;
	}

	if (mi) {
		DEBUG_ASSERTCRASH(mi->m_goalUnitID==INVALID_ID && mi->m_posUnitID==INVALID_ID, ("Shouldn't be occupied."));
		DEBUG_ASSERTCRASH(mi->m_goalAircraftID==INVALID_ID , ("Shouldn't be occupied by aircraft."));
		PathfindCellInfo::releaseACellInfo(mi);
		mi = NULL;
	}
}

//-----------------------------------------------------------------------------
/** 2026-11-20: takes every unit's mark off this cell (Pathfinder::restoreUnitMarksAfterLoad) */
void PathfindCell::clearUnitMarks( void )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	if( mi )
	{
		mi->m_goalUnitID = INVALID_ID;
		mi->m_posUnitID = INVALID_ID;
		mi->m_goalAircraftID = INVALID_ID;
	}
	m_flags = NO_UNITS;
	m_aircraftGoal = false;
	releaseInfo();
}

//-----------------------------------------------------------------------------
/** 2026-11-22 (v143): the search record's numbers, for Pathfinder::xferUnitMarks */
void PathfindCell::friend_getInfoState( UnsignedShort *values ) const
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	values[ 0 ] = mi->m_costSoFar;
	values[ 1 ] = mi->m_totalCost;
	values[ 2 ] = mi->m_travelSoFar;
	values[ 3 ] = (UnsignedShort)mi->m_openBucket;
}

//-----------------------------------------------------------------------------
/** 2026-11-22 (v143): the record as the save had it, made first if the cell has none */
Bool PathfindCell::friend_setInfoState( const ICoord2D &pos, const UnsignedShort *values )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	if( !allocateInfo( pos ) )
		return FALSE;
	mi->m_costSoFar = values[ 0 ];
	mi->m_totalCost = values[ 1 ];
	mi->m_travelSoFar = values[ 2 ];
	mi->m_openBucket = values[ 3 ];
	return TRUE;
}

//-----------------------------------------------------------------------------
/** 2026-11-22 (v143): a record the saved game did not have goes back, even an obstacle cell's */
void PathfindCell::friend_dropIdleInfo( void )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	if( mi == NULL || mi->m_open || mi->m_closed || hasUnitMarks() )
		return;
	mi->m_pathParent = NULL;
	PathfindCellInfo::releaseACellInfo( mi );
	mi = NULL;
}

//-----------------------------------------------------------------------------
/** 2026-11-20: the marks exactly as the save had them on this cell, flags included */
void PathfindCell::restoreUnitMarks( UnsignedByte flags, Bool aircraftGoal, ObjectID goalUnit, ObjectID posUnit,
	ObjectID goalAircraft, const ICoord2D &pos )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	if( goalUnit != INVALID_ID || posUnit != INVALID_ID || goalAircraft != INVALID_ID )
	{
		if( !allocateInfo( pos ) )
		{
			DEBUG_CRASH(( "Ran out of pathfind cells putting a save's unit marks back" ));
			return;
		}
	}
	if( mi )
	{
		mi->m_goalUnitID = goalUnit;
		mi->m_posUnitID = posUnit;
		mi->m_goalAircraftID = goalAircraft;
	}
	m_flags = (UnsignedByte)( flags & 0x0F );
	if( aircraftGoal )
		m_aircraftGoal = true;
	else
		m_aircraftGoal = false;
	if( goalUnit == INVALID_ID && posUnit == INVALID_ID && goalAircraft == INVALID_ID && m_flags == NO_UNITS && !m_aircraftGoal )
		releaseInfo();
}

//-----------------------------------------------------------------------------
void PathfindCell::friend_getMapState( UnsignedByte *out ) const
{
	const UnsignedInt obstacle = (UnsignedInt)m_obstacleID;
	memcpy( out, &obstacle, 4 );
	const UnsignedShort zone = (UnsignedShort)m_zone;
	memcpy( out + 4, &zone, 2 );
	out[ 6 ] = (UnsignedByte)( ( m_type & 0x0F ) | ( ( m_connectsToLayer & 0x0F ) << 4 ) );
	out[ 7 ] = (UnsignedByte)( ( m_layer & 0x0F ) | ( m_obstacleIsFence ? 0x10 : 0 ) | ( m_obstacleIsTransparent ? 0x20 : 0 )
		| ( m_blockedByAlly ? 0x40 : 0 ) | ( m_pinched ? 0x80 : 0 ) );
	if( g_pfWideZones )
	{
		// (G82) a tall map's zone, its high half after the 8 bytes (friend_mapStateBytes)
		const UnsignedShort high = (UnsignedShort)( m_zone >> 16 );
		memcpy( out + 8, &high, 2 );
	}
}

//-----------------------------------------------------------------------------
void PathfindCell::friend_setMapState( const UnsignedByte *in )
{
	UnsignedInt obstacle;
	memcpy( &obstacle, in, 4 );
	m_obstacleID = (ObjectID)obstacle;
	UnsignedShort zone;
	memcpy( &zone, in + 4, 2 );
	m_zone = zone;
	if( g_pfWideZones )
	{
		// (G82) a tall map's zone, its high half after the 8 bytes
		UnsignedShort high;
		memcpy( &high, in + 8, 2 );
		m_zone |= ( (UnsignedInt)high ) << 16;
	}
	m_type = (UnsignedByte)( in[ 6 ] & 0x0F );
	m_connectsToLayer = (UnsignedByte)( ( in[ 6 ] >> 4 ) & 0x0F );
	m_layer = (UnsignedByte)( in[ 7 ] & 0x0F );
	m_obstacleIsFence = ( in[ 7 ] & 0x10 ) ? 1 : 0;
	m_obstacleIsTransparent = ( in[ 7 ] & 0x20 ) ? 1 : 0;
	m_blockedByAlly = ( in[ 7 ] & 0x40 ) ? 1 : 0;
	m_pinched = ( in[ 7 ] & 0x80 ) ? 1 : 0;
}

/**
 * Sets the goal unit into the info record for a cell.
 */
void PathfindCell::setGoalUnit(ObjectID unitID, const ICoord2D &pos )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	if (unitID==INVALID_ID) {
		// removing goal.
		if (mi) {
			mi->m_goalUnitID = INVALID_ID;
			if (mi->m_posUnitID == INVALID_ID) {
				// No units here.
				DEBUG_ASSERTCRASH(m_flags==UNIT_GOAL, ("Bad flags."));
				m_flags = NO_UNITS;
				releaseInfo();
			} else{
				m_flags = UNIT_PRESENT_MOVING;
			}
		}	else {
			DEBUG_ASSERTCRASH(m_flags == NO_UNITS, ("Bad flags."));
		}
	} else {
		// adding goal.
		if (!mi) {
			DEBUG_ASSERTCRASH(m_flags == NO_UNITS, ("Bad flags."));
			allocateInfo(pos);
		}
		if (!mi) {
			DEBUG_CRASH(("Ran out of pathfind cells - fatal error!!!!! jba. "));
			return;
		}
		mi->m_goalUnitID = unitID;
		if (unitID==mi->m_posUnitID) {
			m_flags = UNIT_PRESENT_FIXED;
		} else if (mi->m_posUnitID==INVALID_ID) {
			m_flags = UNIT_GOAL;
		}	else {
			m_flags = UNIT_GOAL_OTHER_MOVING;
		}
	}
}


/**
 * Sets the goal aircraft into the info record for a cell.
 */
void PathfindCell::setGoalAircraft(ObjectID unitID, const ICoord2D &pos ) 
{ 
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	if (unitID==INVALID_ID) {
		// removing goal.
		if (mi) {
			mi->m_goalAircraftID = INVALID_ID;
			m_aircraftGoal = false;
			releaseInfo();
		}	else {
			DEBUG_ASSERTCRASH(m_aircraftGoal==false, ("Bad flags."));
		}
	} else {
		// adding goal.
		if (!mi) {
			DEBUG_ASSERTCRASH(m_aircraftGoal==false, ("Bad flags."));
			allocateInfo(pos);
		}
		if (!mi) {
			DEBUG_CRASH(("Ran out of pathfind cells - fatal error!!!!! jba. "));
			return;
		}
		mi->m_goalAircraftID = unitID;
		m_aircraftGoal = true;
	}
}


/**
 * Sets the position unit into the info record for a cell.
 */
void PathfindCell::setPosUnit(ObjectID unitID, const ICoord2D &pos ) 
{ 
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	if (unitID==INVALID_ID) {
		// removing position.
		if (mi) {
			mi->m_posUnitID = INVALID_ID;
			if (mi->m_goalUnitID == INVALID_ID) {
				// No units here.
				DEBUG_ASSERTCRASH(m_flags==UNIT_PRESENT_MOVING, ("Bad flags."));
				m_flags = NO_UNITS;
				releaseInfo();
			}	else {
				m_flags = UNIT_GOAL;
			}
		}	else {
			DEBUG_ASSERTCRASH(m_flags == NO_UNITS, ("Bad flags."));
		}
	} else {
		// adding goal.
		if (!mi) {
			DEBUG_ASSERTCRASH(m_flags == NO_UNITS, ("Bad flags."));
			allocateInfo(pos);
		}
		if (!mi) {
			DEBUG_CRASH(("Ran out of pathfind cells - fatal error!!!!! jba. "));
			return;
		}
		if (mi->m_goalUnitID!=INVALID_ID && (mi->m_goalUnitID==mi->m_posUnitID)) {
			// A unit is already occupying this cell.
			return;
		}
		mi->m_posUnitID = unitID;
		if (unitID==mi->m_goalUnitID) {
			m_flags = UNIT_PRESENT_FIXED;
		} else if (mi->m_goalUnitID==INVALID_ID) {
			m_flags = UNIT_PRESENT_MOVING;
		}	else {
			m_flags = UNIT_GOAL_OTHER_MOVING;
		}
	}
}


/** (G391) One more whenever a cell becomes another kind of cell - the three functions below are all that do it: what was worked out
	* from the map's kinds of cells with this count is what the map gives while the count stands. */
static UnsignedInt g_pfKindChanges = 0;

/**
 * Flag this cell as an obstacle, from the given one.
 * Return true if cell was flagged.
 */
Bool PathfindCell::setTypeAsObstacle( Object *obstacle, Bool isFence, const ICoord2D &pos )
{
	if (m_type!=PathfindCell::CELL_CLEAR && m_type != PathfindCell::CELL_IMPASSABLE) {
		return false;
	}
	// (G93c) a kill zone is not built over: it stays impassable, and so is still impassable when the building goes
	if (m_type == PathfindCell::CELL_IMPASSABLE && getLayer() == LAYER_GROUND && isBlockedKillZoneCell(pos.x, pos.y)) {
		return false;
	}

	Bool isRubble = false;
	if (obstacle->getBodyModule() && obstacle->getBodyModule()->getDamageState() == BODY_RUBBLE) 
	{
		isRubble = true;
	}

	++g_pfKindChanges;
	if (isRubble) {
		m_type = PathfindCell::CELL_RUBBLE;
		m_obstacleID = INVALID_ID;
		m_obstacleIsFence = false;
		m_obstacleIsTransparent = false;
		releaseInfo();
		return true;
	}

	//
	// This used to reach into the search pool for a record to hold the three values below, and
	// hand back false - "no obstacle here" - when the pool was empty.  The obstacle then stood
	// on the map with the cell still marked clear.
	//
	m_type = PathfindCell::CELL_OBSTACLE ;
	m_obstacleID = obstacle->getID();
	m_obstacleIsFence = isFence;
	m_obstacleIsTransparent = obstacle->isKindOf(KINDOF_CAN_SEE_THROUGH_STRUCTURE);
	return true;
}

/**
 * Flag this cell as given type.
 */
void PathfindCell::setType( CellType type )
{
	if (m_obstacleID != INVALID_ID) {
		DEBUG_ASSERTCRASH(type==PathfindCell::CELL_OBSTACLE, ("Wrong type."));
		m_type = PathfindCell::CELL_OBSTACLE;
		++g_pfKindChanges;
		return;
	}
	if (m_type != type)
		++g_pfKindChanges;
	m_type = type;
}

/**
 * Unflag this cell as an obstacle, from the given one.
 * Return true if this cell was previously flagged as an obstacle by this object. 
 */
Bool PathfindCell::removeObstacle( Object *obstacle )
{
	if (m_type == PathfindCell::CELL_RUBBLE) {
		m_type = PathfindCell::CELL_CLEAR;
		++g_pfKindChanges;
	}
	if (m_obstacleID != obstacle->getID()) return false;
	++g_pfKindChanges;
	m_type = PathfindCell::CELL_CLEAR;
	m_obstacleID = INVALID_ID;
	m_obstacleIsFence = false;
	m_obstacleIsTransparent = false;
	releaseInfo();
	return true;
}

/// put self on "open" list in ascending cost order, return new list
/* EA walked this list from the head on every insert and stopped only past the last cell of equal
	 cost, so a search with a wide frontier paid O(open list) per cell it expanded.  Measured with the
	 `openwalk` counter on a 1-human / 7-AI skirmish: 62,490,219 walk steps over 108 slow frames, with
	 8,871,712 of them in a single frame - about 400 steps per insert.  Walking in from whichever end
	 of the doubly linked list was nearer took that to ~80 steps per expanded cell, which was still
	 the largest single cost in the search: 434,496 walk steps against 5,463 expansions on one slow
	 frame.

	 So index the list instead of walking it.  A* keys on m_totalCost and that is an UnsignedShort,
	 so the whole key space fits in an array - this is Dial's bucket queue laid over the list EA
	 already had.  theOpenBucketTail[c] is the last cell of cost c currently on the list, so an
	 insert is "link in after theOpenBucketTail[c]" and touches nothing else.  The only search left
	 is finding the nearest occupied bucket below c the first time a cost appears, and that is a
	 three level bit index - 65536 bits, 2048 bits of summary over those, 64 bits over those - not a
	 scan.

	 The list itself is untouched: same cells, same order, still inserted after every cell of equal
	 cost.  The search therefore expands exactly the cells it expanded before, which is what lockstep
	 depends on - a different expansion order is a different path on one machine and a mismatch.

	 The `openwalk` counter in the pathfinder profile line is gone with the walk it counted; the slot
	 is now `newbucket` and counts inserts that were the first at their cost, which is the only work
	 the index still does per insert. */
enum { OPEN_BUCKET_COUNT = 65536 };								// m_totalCost is an UnsignedShort

/* (G81) The open list's index, one per search that can be running at once: the main thread's for every
	 classic search, and a room's for a worker search (t_openIndex, set while the room's search runs).  A
	 quarter of a megabyte each, so it is not thread_local: every thread the game has would carry one. */
struct PathfindOpenIndex
{
	PathfindCellInfo *listTail;
	PathfindCellInfo *bucketTail[OPEN_BUCKET_COUNT];		// last cell of each cost, or NULL
	UnsignedInt bits0[OPEN_BUCKET_COUNT/32];						// bit c: bucket c is not empty
	UnsignedInt bits1[OPEN_BUCKET_COUNT/1024];					// bit w: bits0[w] is not zero
	UnsignedInt bits2[OPEN_BUCKET_COUNT/32768];					// bit w: bits1[w] is not zero
};
static PathfindOpenIndex theMainOpenIndex;
static thread_local PathfindOpenIndex *t_openIndex = NULL;
static inline PathfindOpenIndex &pathfindOpenIndex( void )
{
	PathfindOpenIndex *index = t_openIndex;
	return index ? *index : theMainOpenIndex;
}
#define theOpenListTail			(pathfindOpenIndex().listTail)
#define theOpenBucketTail		(pathfindOpenIndex().bucketTail)
#define theOpenBucketBits0	(pathfindOpenIndex().bits0)
#define theOpenBucketBits1	(pathfindOpenIndex().bits1)
#define theOpenBucketBits2	(pathfindOpenIndex().bits2)

/// index of the most significant set bit; the word must not be zero
static Int openBucketHighestBit( UnsignedInt word )
{
	Int bit = 0;
	if (word & 0xFFFF0000) { bit += 16; word >>= 16; }
	if (word & 0x0000FF00) { bit += 8; word >>= 8; }
	if (word & 0x000000F0) { bit += 4; word >>= 4; }
	if (word & 0x0000000C) { bit += 2; word >>= 2; }
	if (word & 0x00000002) { bit += 1; }
	return bit;
}

static void openBucketMark( UnsignedInt cost )
{
	theOpenBucketBits0[cost>>5] |= 1U << (cost & 31);
	theOpenBucketBits1[cost>>10] |= 1U << ((cost>>5) & 31);
	theOpenBucketBits2[cost>>15] |= 1U << ((cost>>10) & 31);
}

static void openBucketClear( UnsignedInt cost )
{
	UnsignedInt w0 = cost >> 5;
	theOpenBucketBits0[w0] &= ~(1U << (cost & 31));
	if (theOpenBucketBits0[w0] == 0) {
		UnsignedInt w1 = w0 >> 5;
		theOpenBucketBits1[w1] &= ~(1U << (w0 & 31));
		if (theOpenBucketBits1[w1] == 0) {
			theOpenBucketBits2[w1>>5] &= ~(1U << (w1 & 31));
		}
	}
}

/// the highest occupied bucket strictly below cost, or -1 when there is none
static Int openBucketBelow( UnsignedInt cost )
{
	UnsignedInt w0 = cost >> 5;
	UnsignedInt mask = (cost & 31) ? ((1U << (cost & 31)) - 1) : 0;
	UnsignedInt bits = theOpenBucketBits0[w0] & mask;
	if (bits)
		return (Int)((w0 << 5) | openBucketHighestBit(bits));

	// nothing lower in our own word - find the last non-empty word below it, through the summaries
	UnsignedInt w1 = w0 >> 5;
	mask = (w0 & 31) ? ((1U << (w0 & 31)) - 1) : 0;
	bits = theOpenBucketBits1[w1] & mask;
	if (bits == 0) {
		UnsignedInt w2 = w1 >> 5;
		mask = (w1 & 31) ? ((1U << (w1 & 31)) - 1) : 0;
		UnsignedInt top = theOpenBucketBits2[w2] & mask;
		while (top == 0) {
			if (w2 == 0)
				return -1;								// nothing anywhere below us
			--w2;
			top = theOpenBucketBits2[w2];
		}
		w1 = (w2 << 5) | openBucketHighestBit(top);
		bits = theOpenBucketBits1[w1];
	}
	w0 = (w1 << 5) | openBucketHighestBit(bits);
	return (Int)((w0 << 5) | openBucketHighestBit(theOpenBucketBits0[w0]));
}

/// empty the index; walks the occupied buckets, not the 65536 the array can hold
static void openBucketReset( void )
{
	UnsignedInt w2;
	for (w2 = 0; w2 < OPEN_BUCKET_COUNT/32768; w2++) {
		UnsignedInt top = theOpenBucketBits2[w2];
		while (top) {
			Int b2 = openBucketHighestBit(top);
			top &= ~(1U << b2);
			UnsignedInt w1 = (w2 << 5) | b2;
			UnsignedInt mid = theOpenBucketBits1[w1];
			while (mid) {
				Int b1 = openBucketHighestBit(mid);
				mid &= ~(1U << b1);
				UnsignedInt w0 = (w1 << 5) | b1;
				UnsignedInt low = theOpenBucketBits0[w0];
				while (low) {
					Int b0 = openBucketHighestBit(low);
					low &= ~(1U << b0);
					theOpenBucketTail[(w0 << 5) | b0] = NULL;
				}
				theOpenBucketBits0[w0] = 0;
			}
			theOpenBucketBits1[w1] = 0;
		}
		theOpenBucketBits2[w2] = 0;
	}
}

void PathfindCell::setOpenListSeed( PathfindCell *cell )
{
	// a search starts by assigning its start cell to m_openList by hand rather than inserting it,
	// so the index has to be told about that cell here - otherwise the first real insert files
	// itself against an index that does not know the list has anything in it
	openBucketReset();
	theOpenListTail = cell ? cell->info() : NULL;
	if (theOpenListTail) {
		theOpenListTail->m_openBucket = theOpenListTail->m_totalCost;
		theOpenBucketTail[theOpenListTail->m_openBucket] = theOpenListTail;
		openBucketMark( theOpenListTail->m_openBucket );
	}
}

PathfindCell *PathfindCell::putOnSortedOpenList( PathfindCell *list )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	DEBUG_ASSERTCRASH(mi, ("Has to have info."));
	DEBUG_ASSERTCRASH(mi->m_closed==FALSE && mi->m_open==FALSE, ("Serious error - Invalid flags. jba"));
	const UnsignedInt cost = mi->m_totalCost;
	mi->m_openBucket = cost;

	if (list == NULL)
	{
		// an empty list means an empty index - nothing can still be holding a bucket
		openBucketReset();
		list = this;
		mi->m_prevOpen = NULL;
		mi->m_nextOpen = NULL;
		theOpenListTail = mi;
	}
	else
	{
		DEBUG_ASSERTCRASH(theOpenListTail && theOpenListTail->m_nextOpen==NULL, ("Open list tail is stale."));
		PathfindCellInfo *before = theOpenBucketTail[cost];		// after the last cell of our own cost
		if (before == NULL)
		{
			// first cell at this cost - go in after the dearest cell that is still cheaper than us
			pfBump( PF_NEWBUCKET );
			Int below = openBucketBelow( cost );
			before = (below < 0) ? NULL : theOpenBucketTail[below];
		}

		if (before)
		{
			mi->m_nextOpen = before->m_nextOpen;
			mi->m_prevOpen = before;
			if (before->m_nextOpen)
				before->m_nextOpen->m_prevOpen = mi;
			else
				theOpenListTail = mi;
			before->m_nextOpen = mi;
		}
		else
		{
			mi->m_prevOpen = NULL;
			mi->m_nextOpen = list->info();
			list->info()->m_prevOpen = mi;
			list = this;
		}
	}

	// we went in after every other cell of our cost, so we are that bucket's tail now
	theOpenBucketTail[cost] = mi;
	openBucketMark( cost );

	// mark newCell as being on open list
	mi->m_open = true;
	mi->m_closed = false;

	return list;
}


/// remove self from "open" list
PathfindCell *PathfindCell::removeFromOpenList( PathfindCell *list )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	DEBUG_ASSERTCRASH(mi, ("Has to have info."));
	DEBUG_ASSERTCRASH(mi->m_closed==FALSE && mi->m_open==TRUE, ("Serious error - Invalid flags. jba"));
	/* By the bucket we were filed under, not by m_totalCost: callers raise a cell's cost while it
		 is still linked and only then take it off, and filing the removal by the new cost would
		 leave the old bucket pointing at a cell that is no longer on the list. */
	const UnsignedInt bucket = mi->m_openBucket;
	if (theOpenBucketTail[bucket] == mi)
	{
		if (mi->m_prevOpen && mi->m_prevOpen->m_openBucket == bucket) {
			theOpenBucketTail[bucket] = mi->m_prevOpen;		// the cell in front of us holds it now
		} else {
			theOpenBucketTail[bucket] = NULL;					// we were the only one at this cost
			openBucketClear( bucket );
		}
	}

	if (theOpenListTail == mi)
		theOpenListTail = mi->m_prevOpen;
	if (mi->m_nextOpen)
		mi->m_nextOpen->m_prevOpen = mi->m_prevOpen;
	
	if (mi->m_prevOpen)
		mi->m_prevOpen->m_nextOpen = mi->m_nextOpen;
	else
		list = getNextOpen();

	mi->m_open = false;
	mi->m_nextOpen = NULL;
	mi->m_prevOpen = NULL;

	return list;
}

/// remove all cells from "open" list
Int PathfindCell::releaseOpenList( PathfindCell *list )
{
	// the cells are about to hand their infos back, so nothing may still be filed against them
	openBucketReset();
	theOpenListTail = NULL;
	Int count = 0;
	while (list) {
		count++;
		DEBUG_ASSERTCRASH(list->info(), ("Has to have info."));
		DEBUG_ASSERTCRASH(list->info()->m_closed==FALSE && list->info()->m_open==TRUE, ("Serious error - Invalid flags. jba"));
		PathfindCell *cur = list;
		PathfindCellInfo *curInfo = list->info();
		if (curInfo->m_nextOpen) {
			list = curInfo->m_nextOpen->m_cell;
		}	else {
			list = NULL;
		}
		DEBUG_ASSERTCRASH(cur == curInfo->m_cell, ("Bad backpointer in PathfindCellInfo"));
		curInfo->m_nextOpen = NULL;
		curInfo->m_prevOpen = NULL;
		curInfo->m_open = FALSE;
		cur->releaseInfo();
	}
	return count;
}

/// remove all cells from "closed" list
Int PathfindCell::releaseClosedList( PathfindCell *list )
{
	Int count = 0;
	while (list) {
		count++;
		DEBUG_ASSERTCRASH(list->info(), ("Has to have info."));
		DEBUG_ASSERTCRASH(list->info()->m_closed==TRUE && list->info()->m_open==FALSE, ("Serious error - Invalid flags. jba"));
		PathfindCell *cur = list;
		PathfindCellInfo *curInfo = list->info();
		if (curInfo->m_nextOpen) {
			list = curInfo->m_nextOpen->m_cell;
		}	else {
			list = NULL;
		}
		DEBUG_ASSERTCRASH(cur == curInfo->m_cell, ("Bad backpointer in PathfindCellInfo"));
		curInfo->m_nextOpen = NULL;
		curInfo->m_prevOpen = NULL;
		curInfo->m_closed = FALSE;
		cur->releaseInfo();
	}
	return count;
}

/// put self on "closed" list, return new list
PathfindCell *PathfindCell::putOnClosedList( PathfindCell *list )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	DEBUG_ASSERTCRASH(mi, ("Has to have info."));
	DEBUG_ASSERTCRASH(mi->m_closed==FALSE && mi->m_open==FALSE, ("Serious error - Invalid flags. jba"));
	// only put on list if not already on it
	if (mi->m_closed == FALSE)
	{
		mi->m_closed = FALSE;
		mi->m_closed = TRUE;

		mi->m_prevOpen = NULL;
		mi->m_nextOpen = list?list->info():NULL;
		if (list)
			list->info()->m_prevOpen = this->info();
		
		list = this;
	}

	return list;
}

/// remove self from "closed" list
PathfindCell *PathfindCell::removeFromClosedList( PathfindCell *list )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	DEBUG_ASSERTCRASH(mi, ("Has to have info."));
	DEBUG_ASSERTCRASH(mi->m_closed==TRUE && mi->m_open==FALSE, ("Serious error - Invalid flags. jba"));
	if (mi->m_nextOpen)
		mi->m_nextOpen->m_prevOpen = mi->m_prevOpen;
	
	if (mi->m_prevOpen)
		mi->m_prevOpen->m_nextOpen = mi->m_nextOpen;
	else
		list = getNextOpen();

	mi->m_closed = false;
	mi->m_nextOpen = NULL;
	mi->m_prevOpen = NULL;

	return list;
}

const Int COST_ORTHOGONAL = 10;
const Int COST_DIAGONAL = 14;

/* How far the A* estimate is scaled up over plain octile distance.  See costToGoal below for why
	 it is scaled at all and Pathfinder::beginFlowSearch for who sets it.  Retail's own searches run
	 at 3/2; it is only raised while the flow charge is on. */
Int thePathHeuristicNum = 3;
Int thePathHeuristicDen = 2;

/* Momentum, one search's worth.  Set by Pathfinder::beginFlowSearch and read by
	 PathfindCell::costSoFar, which has no object and no locomotor of its own to ask.  Both are
	 functions of state every machine in a network game already agrees on - the unit's facing and
	 its locomotor's own numbers - so two machines charge the same turns. */
Int thePathTurnChassis = 0;						///< cost of one radian for the unit being pathed; 0 = charge nothing
Real thePathStartDirX = 0.0f;					///< which way it is pointing right now, as a unit vector
Real thePathStartDirY = 0.0f;
Bool thePathStartDirValid = FALSE;

/* (G81) A worker search's own heuristic and momentum: beginFlowSearch sets them for the search it starts,
	 and every search in this file calls it first, so a worker's copies are its own search's.  The names
	 below stand for the globals above everywhere else (a macro does not expand inside itself). */
struct PathfindSearchGlobals
{
	Int heuristicNum, heuristicDen, turnChassis;
	Real startDirX, startDirY;
	Bool startDirValid;
};
static thread_local PathfindSearchGlobals *t_searchGlobals = NULL;
#define thePathHeuristicNum		( ( g_pfWorkerPhase && t_searchGlobals ) ? t_searchGlobals->heuristicNum : thePathHeuristicNum )
#define thePathHeuristicDen		( ( g_pfWorkerPhase && t_searchGlobals ) ? t_searchGlobals->heuristicDen : thePathHeuristicDen )
#define thePathTurnChassis		( ( g_pfWorkerPhase && t_searchGlobals ) ? t_searchGlobals->turnChassis : thePathTurnChassis )
#define thePathStartDirX			( ( g_pfWorkerPhase && t_searchGlobals ) ? t_searchGlobals->startDirX : thePathStartDirX )
#define thePathStartDirY			( ( g_pfWorkerPhase && t_searchGlobals ) ? t_searchGlobals->startDirY : thePathStartDirY )
#define thePathStartDirValid	( ( g_pfWorkerPhase && t_searchGlobals ) ? t_searchGlobals->startDirValid : thePathStartDirValid )

//-------------------------------------------------------------------------------------------------
//                              The parallel engine's path searches (G81)
//
// 2026-12-18.  Path searches are spread over all the processor's cores.  The parallel
// engine (GameLogic::isParallelEngine, chosen at the start of a match and kept in its replay) answers
// a batch of the path queue's turns each frame instead of three to six of them:
//
//  1. the units at the head of the queue say what their turn is going to ask for
//     (AIUpdateInterface::friend_predictPathSearch) - a find, a closest, or something this does not
//     run ahead (a safe path, an attack path, a patch, a planned crowd lane, a quick path);
//  2. those searches run on the LogicJobs helpers, all at once, each in a room of its own: the classic
//     search code, unchanged, on a copy of the pathfinder, with the records of the cells it looks at,
//     its corridor flags, its open list and its heuristic kept in the room (PathfindCell::info,
//     ZoneBlock::setPassable, t_openIndex, t_searchGlobals).  Nothing the game reads is written, so
//     the searches see the map exactly as it stood when the batch began, whichever core ran them;
//  3. the turns then run on the logic thread one after another in queue order, as before, and a turn
//     that asks for exactly what was searched for takes that answer (takePrecomputedFind/Closest);
//     the path is built there from the cells the search recorded.  A turn that asks for anything
//     else is answered by the classic search, then and there.
//
// So the answer to a turn depends on the map at the start of the batch, not on the turns ahead of it
// in the same batch - the one thing that differs from the classic engine - and on nothing else: not
// on the number of cores, not on which core ran what.  A batch is a fixed number of turns, a room's
// records are handed out in the same order every time, and the turns are answered in queue order.
//-------------------------------------------------------------------------------------------------
Bool g_pfWorkerPhase = FALSE;
/// (G82) this map counts its zones in 32 bits (a tall map: TerrainLogic::isTallMap); set by Pathfinder::newMap
Bool g_pfWideZones = FALSE;
/// (G115k) diagnostics: what became of the pre-search's block-edge crossings, a search at a time on its own thread:
/// asked, the edge cell in another zone of the block, its own zone not the block's zone, the cell across in another
/// zone of the map, the cell across already looked at, taken (PRE-SEARCH SLOW lines)
static thread_local Int t_hierCross[ 6 ];
/// (G115q) diagnostics: a capped pre-search on a helper draws the 3x3 blocks round its goal here (PRESEARCH GRID lines):
/// per cell its block zone (the search's own surfaces) as a letter, '+' where the search reached the cell ('.' where not,
/// 'G' the goal), and its type (' ' clear, w water, c cliff, r rubble, # obstacle, b bridge, x impassable)
enum { HIER_GRID_SIDE = 48, HIER_GRID_ROW = 3 * HIER_GRID_SIDE + 1, HIER_GRID_BYTES = HIER_GRID_SIDE * HIER_GRID_ROW + 1 };
static thread_local char *t_hierGrid = NULL;
static char hierGridLetter( UnsignedInt zone )
{
	static const char letters[] = "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
	return letters[ zone % 62 ];
}
thread_local PathfindWorkerRoom *t_pfRoom = NULL;

/// thrown inside a worker search that cannot go on in its room: the turn gets the classic search instead
struct PathfindWorkerAbort
{
	/// (G85) diagnostics: which of the room's limits it ran into, for the PATHS PARALLEL line
	enum Why { RECORDS = 1, TOUCHED, LAYERS, BLOCKS, ALLY, NO_RESULT, LONG_PATH, NO_ROOM, OTHER, WHY_COUNT };
	Int why;
	explicit PathfindWorkerAbort( Int w ) : why( w ) {}
};
static const char *const theWorkerAbortNames[ PathfindWorkerAbort::WHY_COUNT ] =
	{ "?", "records", "cells looked at", "bridge/wall cells", "zone blocks", "ally mark", "no result", "path too long", "no room", "other" };

/* (G106, rules generation 17) A helper search the room has no more records for stops, and the turn searches on the
	 logic thread with the game's own, bigger pool - the answer the classic search gives.  Before, it went on without the
	 cell as a search does when the game's pool is dry, and its answer could differ from the classic one (seen
	 2026-12-20: four searches in one match).  Every machine went the same way, so matches of an earlier
	 generation keep it and replay as recorded. */
static void pfWorkerRecordsRefused( void )
{
	if( TheGameLogic != NULL && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G106 )
		throw PathfindWorkerAbort( PathfindWorkerAbort::RECORDS );
}

/// a cell of a worker search's path, what prependCells reads of it
struct PathfindWorkerChainCell
{
	UnsignedShort x, y;
	UnsignedByte layer, type, allyBlocked, pad;
};

/// a worker search's path, the cells from its goal back to its start
struct PathfindWorkerPath
{
	enum { MAX_CELLS = 4096 };
	Bool found;
	Bool goalCellNull;						///< the goal had no parent: a path of one cell
	Bool center, blocked;
	LocomotorSurfaceTypeMask surfaces;
	Coord3D fromPos;
	/// (G105) findAttackPath's quick answer: two nodes, quickFrom then quickTo on quickLayer, the first's next optimized
	Bool quick;
	Coord3D quickFrom, quickTo;
	Int quickLayer;
	Int numCells;
	PathfindWorkerChainCell cells[ MAX_CELLS ];
};

/// one turn of the batch: what it is predicted to ask, and the answers
struct PathfindBatchItem
{
	ObjectID id;
	Object *obj;
	const LocomotorSet *locomotorSet;
	LocomotorSurfaceTypeMask surfaces;
	PathfindPrediction pred;
	Bool aborted;
	Bool findDone, findTaken;
	Bool closestDone, closestTaken;
	Coord3D closestTo;							///< the destination findClosestPath left (it moves it to the cell it reached)
	ObjectID closestIgnoreAfter;		///< and the obstacle it left the pathfinder ignoring
	PathfindWorkerPath find;				///< (G105) an attack path's answer too: a turn asks one or the other
	PathfindWorkerPath closest;
	Bool attackDone, attackTaken;		///< (G105) rules generation 15: its attack search ran, and was taken
	Bool attackFound;								///< (G105b) and found a spot (its path in find); else find and closest are free
	Bool attackTunnelingAfter;			///< (G105) the tunneling flag the attack search left, the pathfinder's after the take
	/* (G105b, rules generation 16) the attack search found nothing: what the turn asks next (doPathfind's computePath),
		 searched on the same core right after it, its answers in find and closest as a find turn's are */
	Bool fallbackReady;
	PathfindPrediction fallback;
	Bool carrySame;									///< (G105) diagnostics: waiting when the step before ended, asking the same
	Int64 searchTicks;							///< (G85) diagnostics: how long its searches took on the helper
	Int hierCount, hierResult;			///< (G85) diagnostics: what its find's pre-search did
	Real hierMs, hierClosest;				///< (G106) diagnostics: its time, and how near the goal it came when it failed
	Int hierCross[ 6 ];							///< (G115k2) diagnostics: its pre-search's block-edge crossings by outcome (t_hierCross)
	Int fallbackHierResult, fallbackHierCount;	///< (G115s) diagnostics: the attack fallback's own find's pre-search
	Int fallbackCells;							///< (G124) diagnostics: the cells its find (and its closest) took off their lists
	Int findCells, closestCells;		///< (G124b) diagnostics: the cells its own find and closest took off their lists
	Bool findRestricted;						///< (G124b) diagnostics: its find kept to a corridor
	Bool fallbackRestricted;				///< (G124) diagnostics: its find kept to a corridor
	Real fallbackHierMs;
	char hierGrid[ HIER_GRID_BYTES ];	///< (G115q) diagnostics: its capped pre-search's goal neighbourhood (t_hierGrid), "" if none
	Int abortWhy;										///< (G85) diagnostics: PathfindWorkerAbort::Why, 0 when it was not stopped
	Int roomTouched, roomRecords;		///< (G85) diagnostics: how full the room was when its searches ended
	Int outOfRecords;								///< (G85) diagnostics: record requests the room could not meet
	Int attackCells, attackInRange, attackLOS;	///< (G113h) diagnostics: what its attack search did (m_lastAttack...)
	Int64 attackTicks, attackLOSTicks, fallbackTicks;
};

struct PathfindWorkerRoom
{
	/* (G85) TOUCHED_MAX was 2 x POOL_RECORDS.  A helper search that looks at more cells than the list holds is
		 stopped, and the logic thread searches it again from the start on its own time (PATHS PARALLEL "stopped",
		 and the line after it says which of the room's limits stopped them).  Where a search runs changes nothing
		 it finds; 2 MB a room more of this list lets the big ones on the big maps run where they were meant to. */
	enum { POOL_RECORDS = 65536, TOUCHED_MAX = 8 * POOL_RECORDS, LAYER_SLOTS = 4096 };

	// the ground's cells: a record each, and a bit for "already looked at by this search"
	const PathfindCell *groundBase;
	size_t groundBytes;
	PathfindCellInfo **groundSlots;
	UnsignedInt *groundSeen;
	Int *touched;								///< the ground cells looked at, to clear afterwards
	Int numTouched;

	// the other cells, bridge decks and wall tops, few: a small table by address
	const PathfindCell *layerKeys[ LAYER_SLOTS ];
	PathfindCellInfo *layerSlots[ LAYER_SLOTS ];
	Int layerUsed[ LAYER_SLOTS / 2 ];
	Int numLayerUsed;

	// the records, freed ones first and then in order from the start (PathfindCellInfo::WorkerPool)
	PathfindCellInfo *pool;
	PathfindCellInfo::WorkerPool workerPool;

	// the corridor, a flag a zone block
	const ZoneBlock *blockBase;
	Int blockCount;
	UnsignedByte *passable;

	PathfindOpenIndex *openIndex;
	PathfindSearchGlobals searchGlobals;
	Bool openIndexDirty;					///< a search was stopped half way: the index is cleared whole before the next

	// the pathfinder the search runs on, a copy of the game's made for each search
	UnsignedByte *cloneBytes;
	Pathfinder *clone( void ) { return (Pathfinder *)cloneBytes; }

	// where the search being run records its path (Pathfinder::workerRecordPath)
	PathfindWorkerPath *result;

	/* (G105b) the obstacle the searching unit ignores as its turn will have it: an attack path's fallback runs after
		 the turn's ignoreObstacle( victim ), which a worker cannot do to the unit (pfUnitIgnoredObstacle) */
	const Object *ignoreFor;
	ObjectID ignoreOverride;

	// what the thread had before the room, put back after (the logic thread runs searches too)
	PathfindWorkerRoom *savedRoom;
	PathfindOpenIndex *savedOpenIndex;
	PathfindCellInfo::WorkerPool *savedPool;
	PathfindSearchGlobals *savedGlobals;

	static PathfindCellInfo *copyOf( const PathfindCell *cell )
	{
		const PathfindCellInfo *shared = cell->friend_sharedInfo();
		if( shared == NULL )
			return NULL;
		PathfindCellInfo *mine = PathfindCellInfo::getACellInfo( const_cast<PathfindCell *>( cell ), shared->m_pos );
		if( mine == NULL )
			throw PathfindWorkerAbort( PathfindWorkerAbort::RECORDS );
		// the units' marks, and the search values a classic search would find left over in the record
		mine->m_goalUnitID = shared->m_goalUnitID;
		mine->m_posUnitID = shared->m_posUnitID;
		mine->m_goalAircraftID = shared->m_goalAircraftID;
		mine->m_costSoFar = shared->m_costSoFar;
		mine->m_totalCost = shared->m_totalCost;
		mine->m_travelSoFar = shared->m_travelSoFar;
		mine->m_openBucket = shared->m_openBucket;
		return mine;
	}

	PathfindCellInfo *&slotOf( const PathfindCell *cell )
	{
		const size_t offset = (size_t)( (const char *)cell - (const char *)groundBase );
		if( offset < groundBytes )
		{
			const Int k = (Int)( offset / sizeof( PathfindCell ) );
			PathfindCellInfo *&slot = groundSlots[ k ];
			UnsignedInt &seen = groundSeen[ k >> 5 ];
			const UnsignedInt bit = 1u << ( k & 31 );
			if( ( seen & bit ) == 0 )
			{
				if( numTouched >= TOUCHED_MAX )
					throw PathfindWorkerAbort( PathfindWorkerAbort::TOUCHED );
				slot = copyOf( cell );
				seen |= bit;
				touched[ numTouched++ ] = k;
			}
			return slot;
		}
		// a bridge deck or a wall top
		UnsignedInt h = ( (UnsignedInt)(size_t)cell >> 4 ) * 2654435761u;
		Int i = (Int)( h >> 20 ) & ( LAYER_SLOTS - 1 );
		for( Int probes = 0; probes < LAYER_SLOTS; ++probes, i = ( i + 1 ) & ( LAYER_SLOTS - 1 ) )
		{
			if( layerKeys[ i ] == cell )
				return layerSlots[ i ];
			if( layerKeys[ i ] == NULL )
			{
				if( numLayerUsed >= LAYER_SLOTS / 2 )
					throw PathfindWorkerAbort( PathfindWorkerAbort::LAYERS );
				layerSlots[ i ] = copyOf( cell );
				layerKeys[ i ] = cell;
				layerUsed[ numLayerUsed++ ] = i;
				return layerSlots[ i ];
			}
		}
		throw PathfindWorkerAbort( PathfindWorkerAbort::LAYERS );
	}

	UnsignedByte *passableOf( const ZoneBlock *block )
	{
		const size_t offset = (size_t)( (const char *)block - (const char *)blockBase );
		if( blockBase == NULL || offset >= (size_t)blockCount * sizeof( ZoneBlock ) )
			throw PathfindWorkerAbort( PathfindWorkerAbort::BLOCKS );
		return &passable[ offset / sizeof( ZoneBlock ) ];
	}

	static void setAllyBlocked( const PathfindCell *cell, Bool blocked )
	{
		PathfindCellInfo *info = cell->info();
		if( info == NULL )
			throw PathfindWorkerAbort( PathfindWorkerAbort::ALLY );
		info->m_allyBlocked = blocked ? 1 : 0;
		info->m_allyKnown = 1;
	}

	/// the room is this thread's until leave(): its search starts from the same state every time
	void enter( void )
	{
		savedRoom = t_pfRoom;
		savedOpenIndex = t_openIndex;
		savedPool = PathfindCellInfo::t_infoPool;
		savedGlobals = t_searchGlobals;
		workerPool.firstFree = NULL;
		workerPool.bumpNext = pool;
		workerPool.bumpEnd = pool + POOL_RECORDS;
		if( openIndexDirty )
		{
			memset( openIndex, 0, sizeof( *openIndex ) );
			openIndexDirty = FALSE;
		}
		if( blockCount > 0 )
			memset( passable, 1, blockCount );
		searchGlobals.heuristicNum = 3;
		searchGlobals.heuristicDen = 2;
		searchGlobals.turnChassis = 0;
		searchGlobals.startDirX = 0.0f;
		searchGlobals.startDirY = 0.0f;
		searchGlobals.startDirValid = FALSE;
		result = NULL;
		ignoreFor = NULL;
		ignoreOverride = INVALID_ID;
		t_pfRoom = this;
		t_openIndex = openIndex;
		PathfindCellInfo::t_infoPool = &workerPool;
		t_searchGlobals = &searchGlobals;
		DebugLogSetQuiet( TRUE );			// a worker writes no lines: their order would be the cores'
		TheReplayTraceMuted = TRUE;
	}

	void leave( void )
	{
		for( Int n = 0; n < numTouched; ++n )
		{
			const Int k = touched[ n ];
			groundSlots[ k ] = NULL;
			groundSeen[ k >> 5 ] = 0;		// every bit set in the word is a cell in this list
		}
		numTouched = 0;
		for( Int n = 0; n < numLayerUsed; ++n )
		{
			const Int i = layerUsed[ n ];
			layerKeys[ i ] = NULL;
			layerSlots[ i ] = NULL;
		}
		numLayerUsed = 0;
		result = NULL;
		ignoreFor = NULL;
		t_pfRoom = savedRoom;
		t_openIndex = savedOpenIndex;
		PathfindCellInfo::t_infoPool = savedPool;
		t_searchGlobals = savedGlobals;
		DebugLogSetQuiet( FALSE );
		TheReplayTraceMuted = FALSE;
	}
};

PathfindCellInfo *&pathfindWorkerInfoSlot( const PathfindCell *cell )
{
	return t_pfRoom->slotOf( cell );
}

UnsignedByte *pathfindWorkerPassable( const ZoneBlock *block )
{
	return t_pfRoom->passableOf( block );
}

/** (G105b) every block's flag of a worker search at once: clearPassableFlags and setAllPassable in a room.  The
	* room's bytes are the blocks' own flags for its search (ZoneBlock::setPassable writes there), one a block in
	* the blocks' order, so a memset is the loop over every block without the 2 x 26,896 calls through the room. */
static void pathfindWorkerAllPassable( Bool passable )
{
	PathfindWorkerRoom *room = t_pfRoom;
	if( room->blockCount <= 0 )
		return;																												// no blocks: the loop does nothing
	if( room->blockBase == NULL )
		throw PathfindWorkerAbort( PathfindWorkerAbort::BLOCKS );		// what the loop's first block would have done
	memset( room->passable, passable ? 1 : 0, room->blockCount );
}

/** (G105b) the obstacle this unit ignores, as its own AI says - or, in a worker search for an attack path's fallback,
	* the one its turn will have set by then (PathfindWorkerRoom::ignoreFor) */
static ObjectID pfUnitIgnoredObstacle( const Object *obj )
{
	if( pfOnWorker() && t_pfRoom->ignoreFor != NULL && t_pfRoom->ignoreFor == obj )
		return t_pfRoom->ignoreOverride;
	return obj->getAIUpdateInterface()->getIgnoredObstacleID();
}

void pathfindWorkerSetAllyBlocked( const PathfindCell *cell, Bool blocked )
{
	PathfindWorkerRoom::setAllyBlocked( cell, blocked );
}

/// the rooms, one for each thread that can run a search at once, and the batch
struct PathfindBatch
{
	enum { MAX_ITEMS = 32, MAX_ROOMS = 16 };
	PathfindWorkerRoom *rooms[ MAX_ROOMS ];
	Int numRooms;
	const PathfindCell *groundBase;		///< the map the rooms were made for
	Int groundCount;
	Int blockCount;
	PathfindBatchItem items[ MAX_ITEMS ];
	Int numItems;
	Int searchItem[ MAX_ITEMS ];				///< the items with a search to run, in queue order
	Int numSearches;
	Int64 forkTicks;										///< (G129) diagnostics: what its searches took, for the counts below
	// counts for the log, since the last line
	Int statFrames, statTurns, statPredicted, statHits, statMisses, statAborted, statSearches;
	Int statPutOff;							///< (G387) ways left to the next tick's helpers
	Int64 statTicks;
	Int statAbortWhy[ PathfindWorkerAbort::WHY_COUNT ];	///< (G85) diagnostics: the stopped ones, by what stopped them
	Int statOutOfRecords;			///< (G85) diagnostics: searches that ran out of the room's records and went on

	// (G105) diagnostics: the logic thread's time in the turns, by what they asked (PathfindPrediction::Why)
	Int64 statApplyTicks[ PathfindPrediction::WHY_COUNT ];
	Int statApplyTurns[ PathfindPrediction::WHY_COUNT ];
	Int statAttackSearched, statAttackTaken, statAttackClaimed;
	Int statFallbackSearched, statFallbackTaken;		///< (G105b) the attack paths' fallback moves searched ahead, and taken
	// (G105) diagnostics: the head of the queue as the step before ended (noteStepEnd), and how it compares
	ObjectID carryID[ MAX_ITEMS ];
	PathfindPrediction carryPred[ MAX_ITEMS ];
	Int carryCount;
	UnsignedInt carryFrame;
	Int statCarryWaiting, statCarrySame, statCarrySearched;
	Int64 statCarryTicks, statSearchTicks;

	/* (G105) the goals the turns of this batch have claimed so far (updateGoal, from the batch's step 3 on): an
		 attack path searched ahead whose spot is next to one of them is searched again (takePrecomputedAttack) */
	enum { MAX_CLAIMS = 256 };
	struct Claim { Int x0, y0, x1, y1; };		///< the claimed cells, x0..x1-1 by y0..y1-1
	Claim claims[ MAX_CLAIMS ];
	Int numClaims;
	Bool claimsOverflowed;
	Bool recordingClaims;
};

/// (G105) GameLogic.cpp: an autotest code of the replay being watched
Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );

/* (G105c) diagnostics, reads only: the units whose search held a fork up (8 ms or more), and the requests they make
	 in the 10 seconds after it, each with the call stack that made it (PATHS SLOW REPEAT lines): one Quad Cannon of
	 the match asked for the same 10 ms way to the map's middle every half second, and the stack says why. */
Int GameMemory_stackOffsets( UnsignedInt64 *out, Int count );		// GameMemory.cpp
struct PathfindSlowSearcher { ObjectID id; UnsignedInt frame; Real ms; Int asks; };
enum { PF_SLOW_SEARCHERS = 64, PF_SLOW_REPEAT_LINES = 800 };
static PathfindSlowSearcher thePFSlowSearchers[ PF_SLOW_SEARCHERS ];
static Int thePFSlowRepeatLines = 0;
/// (G115f) diagnostics: the search time from which a unit's next asks are logged - 8 ms, or N ms with "45:N"
static Int slowSearcherMs( void )
{
	static Int s_ms = -1;
	if( s_ms < 0 )
	{
		std::vector< UnsignedInt > values;
		s_ms = ( GameLogic_autoTestCode( 45, &values ) && !values.empty() && values.back() >= 1 ) ? (Int)values.back() : 8;
	}
	return s_ms;
}
static void noteSlowSearcher( ObjectID id, Real ms )
{
	PathfindSlowSearcher &s = thePFSlowSearchers[ (UnsignedInt)id % PF_SLOW_SEARCHERS ];
	if( s.id != id )
		s.asks = 0;
	s.id = id;
	s.frame = TheGameLogic->getFrame();
	s.ms = ms;
}
static void logSlowRepeat( ObjectID id, const char *what )
{
	// a replay watched with "92:F" in its autotest logs these from its frame F on (the line budget is for the window),
	// and (G106) "94:N" makes the budget N lines
	static Int s_looked = 0;
	static UnsignedInt s_fromFrame = 0;
	static Int s_budget = PF_SLOW_REPEAT_LINES;
	if( !s_looked )
	{
		s_looked = 1;
		std::vector< UnsignedInt > values;
		if( GameLogic_autoTestCode( 92, &values ) && !values.empty() )
			s_fromFrame = values.back();
		values.clear();
		if( GameLogic_autoTestCode( 94, &values ) && !values.empty() )
			s_budget = (Int)values.back();
	}
	if( thePFSlowRepeatLines >= s_budget || id == INVALID_ID )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	if( now < s_fromFrame )
		return;
	PathfindSlowSearcher &s = thePFSlowSearchers[ (UnsignedInt)id % PF_SLOW_SEARCHERS ];
	if( s.id != id || now - s.frame > 10 * LOGICFRAMES_PER_SECOND )
		return;
	++s.asks;
	++thePFSlowRepeatLines;
	const Object *obj = TheGameLogic->findObjectByID( id );
	const AIUpdateInterface *ai = obj ? obj->getAIUpdateInterface() : NULL;
	UnsignedInt64 stack[ 14 ];
	const Int depth = GameMemory_stackOffsets( stack, 14 );
	char frames[ 14 * 12 + 4 ];
	Int at = 0;
	frames[ 0 ] = 0;
	for( Int i = 0; i < depth && at < (Int)sizeof( frames ) - 13; ++i )
		at += snprintf( frames + at, sizeof( frames ) - at, "%s%llx", i ? " " : "", (unsigned long long)stack[ i ] );
	const Coord3D *to = ai ? ai->friend_getRequestedDestination() : NULL;
	DEBUG_LOG(( "PATHS SLOW REPEAT frame %u: %s '%s' %u asks again (%d since) %u frames after a %.1f ms search: state %d, path %d, waiting %d, stuck %d, attack %d, (%.0f,%.0f)->(%.0f,%.0f); stack %s\n",
		now, what, obj ? obj->getTemplate()->getName().str() : "?", (UnsignedInt)id, s.asks, now - s.frame, s.ms,
		ai ? (Int)ai->getCurrentStateID() : -1, ai && ai->getPath() ? 1 : 0, ai ? (Int)ai->isWaitingForPath() : -1,
		ai ? (Int)ai->isBlockedAndStuck() : -1, ai ? (Int)ai->isAttackPath() : -1,
		obj ? obj->getPosition()->x : 0.0f, obj ? obj->getPosition()->y : 0.0f, to ? to->x : 0.0f, to ? to->y : 0.0f, frames ));
}
/// (G105c) diagnostics: the same, from the unit's own request functions (AIUpdate.cpp), for the reason behind a queueing
void Pathfinder_noteSlowRepeatAsk( ObjectID id, const char *what )
{
	logSlowRepeat( id, what );
}

/// (G105) diagnostics: two predictions of a turn ask the same search (the pathfinder's own settings left aside)
static Bool samePathfindQuestion( const PathfindPrediction &a, const PathfindPrediction &b )
{
	if( a.first != b.first || a.closestAfterFind != b.closestAfterFind || a.takeCurrentIgnore != b.takeCurrentIgnore
			|| a.takeCurrentSites != b.takeCurrentSites || a.victim != b.victim || a.weapon != b.weapon
			|| a.from.x != b.from.x || a.from.y != b.from.y || a.from.z != b.from.z
			|| a.to.x != b.to.x || a.to.y != b.to.y || a.to.z != b.to.z )
		return FALSE;
	if( a.first == PathfindPrediction::CLOSEST && ( a.blocked != b.blocked || a.costMultiplier != b.costMultiplier ) )
		return FALSE;
	if( !a.takeCurrentIgnore && a.ignoreObstacleID != b.ignoreObstacleID )
		return FALSE;
	if( !a.takeCurrentIgnore && !a.takeCurrentSites && ( a.ignoreUnderConstruction != b.ignoreUnderConstruction
			|| a.ignoreUnderConstructionFor != b.ignoreUnderConstructionFor ) )
		return FALSE;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (G105) Attack paths are searched ahead in a parallel match of rules generation 15 or later - or, for a
	* timing run only, in any parallel replay watched with "91:F" in its autotest, from its frame F on (such a
	* replay goes out of sync from the first attack path there whose answer differs: it measures the work of the
	* frames after F, not the match). */
Bool Pathfinder::attackPathsAhead( void ) const
{
	if( TheGameLogic == NULL || !TheGameLogic->isParallelEngine() )
		return FALSE;
	if( TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G105 )
		return TRUE;
	static Int s_looked = 0;
	static UnsignedInt s_forcedFrom = 0;
	static Bool s_forced = FALSE;
	if( !s_looked )
	{
		s_looked = 1;
		std::vector< UnsignedInt > values;
		if( GameLogic_autoTestCode( 91, &values ) && !values.empty() )
		{
			s_forced = TRUE;
			s_forcedFrom = values.back();
			DEBUG_LOG(( "PATHS: attack paths searched ahead from frame %u on, for timing (\"91:%u\"): the replay goes out of sync there\n",
				s_forcedFrom, s_forcedFrom ));
		}
	}
	return s_forced && TheGameLogic->getFrame() >= s_forcedFrom;
}

//-------------------------------------------------------------------------------------------------
/** (G105b) The move an attack path's turn asks when its attack search finds nothing is searched ahead with it in a
	* parallel match of rules generation 16 or later - or in a timing run's "91:F", from F on, as attackPathsAhead. */
Bool Pathfinder::attackFallbackAhead( void ) const
{
	if( TheGameLogic == NULL || !TheGameLogic->isParallelEngine() )
		return FALSE;
	if( TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G105B )
		return TRUE;
	return TheGameLogic->getRulesGeneration() < RULES_GENERATION_G105 && attackPathsAhead();		// the timing run's switch
}

//-------------------------------------------------------------------------------------------------
/** (G105) A turn of the batch claimed the goal cells x-radius..x+numCellsAbove-1 (updateGoal). */
void Pathfinder::noteGoalClaim( Int cellX, Int cellY, Int radius, Int numCellsAbove )
{
	PathfindBatch *batch = m_parallel;
	if( batch == NULL || !batch->recordingClaims )
		return;
	if( batch->numClaims >= PathfindBatch::MAX_CLAIMS )
	{
		batch->claimsOverflowed = TRUE;
		return;
	}
	PathfindBatch::Claim &c = batch->claims[ batch->numClaims++ ];
	c.x0 = cellX - radius;
	c.y0 = cellY - radius;
	c.x1 = cellX + numCellsAbove;
	c.y1 = cellY + numCellsAbove;
}

//-------------------------------------------------------------------------------------------------
/** (G81) A worker search's pathfinder: this one's bytes, copied over the room's for each search, then
	* everything a search keeps of its own set as a fresh search finds it.  Never constructed, never
	* destroyed: what it points at - the map, the layers, the zones, the flow maps - is the game's, and
	* only read. */
void Pathfinder::friend_prepareWorkerClone( void )
{
	m_openList = NULL;
	m_closedList = NULL;
	m_isTunneling = FALSE;
	m_cumulativeCellsAllocated = 0;
	m_queueOwnerID = INVALID_ID;			// so no search here stops for the queue's budget
	m_search.owner = INVALID_ID;
	m_search.done = FALSE;
	m_search.claimed = FALSE;
	m_search.result = NULL;
	m_search.credited = 0;
	m_search.cellCap = 0;
	m_parallel = NULL;
	m_psApply = NULL;
	debugPath = NULL;
	m_moveAlliesDepth = 0;
	m_lastSearchRestricted = FALSE;
	m_lastHierCount = 0;
	m_lastHierResult = HIER_REFUSED;
	m_lastHierMs = 0.0f;
	m_lastHierClosest = -1.0f;		// (G106)
	m_lastGoalObstacle = FALSE;
	m_lastFindCells = 0;		// (G124) diagnostics
	m_preSearchMayGrow = FALSE;
}

//-------------------------------------------------------------------------------------------------
/** (G81) the rooms for this map, made the first time a parallel match asks: one for the logic thread
	* and one for each LogicJobs helper.  FALSE when they cannot be made (the queue is then answered the
	* classic way, which is slower and the same game). */
Bool Pathfinder::ensureParallelRooms( void )
{
	if( m_map == NULL || m_blockOfMapCells == NULL )
		return FALSE;
	const Int groundCount = ( m_extent.hi.x + 1 ) * ( m_extent.hi.y + 1 );
	ICoord2D blocks;
	m_zoneManager.getExtent( blocks );
	const Int blockCount = blocks.x * blocks.y;
	Int rooms = LogicJobs::workerCount() + 1;
	if( rooms > PathfindBatch::MAX_ROOMS )
		rooms = PathfindBatch::MAX_ROOMS;
	if( m_parallel != NULL && m_parallel->groundBase == m_blockOfMapCells && m_parallel->groundCount == groundCount
			&& m_parallel->blockCount == blockCount && m_parallel->numRooms >= rooms )
		return TRUE;
	freeParallelRooms();

	PathfindBatch *batch = new PathfindBatch;
	memset( batch, 0, sizeof( *batch ) );
	batch->groundBase = m_blockOfMapCells;
	batch->groundCount = groundCount;
	batch->blockCount = blockCount;
	m_parallel = batch;
	for( Int r = 0; r < rooms; ++r )
	{
		PathfindWorkerRoom *room = new PathfindWorkerRoom;
		memset( room, 0, sizeof( *room ) );
		batch->rooms[ r ] = room;
		batch->numRooms = r + 1;
		room->groundBase = m_blockOfMapCells;
		room->groundBytes = (size_t)groundCount * sizeof( PathfindCell );
		room->groundSlots = new PathfindCellInfo *[ groundCount ];
		memset( room->groundSlots, 0, sizeof( PathfindCellInfo * ) * groundCount );
		room->groundSeen = new UnsignedInt[ ( groundCount + 31 ) / 32 ];
		memset( room->groundSeen, 0, sizeof( UnsignedInt ) * ( ( groundCount + 31 ) / 32 ) );
		room->touched = new Int[ PathfindWorkerRoom::TOUCHED_MAX ];
		room->pool = new PathfindCellInfo[ PathfindWorkerRoom::POOL_RECORDS ];
		room->blockBase = m_zoneManager.friend_getBlockBase();
		room->blockCount = blockCount;
		room->passable = new UnsignedByte[ blockCount > 0 ? blockCount : 1 ];
		room->openIndex = new PathfindOpenIndex;
		memset( room->openIndex, 0, sizeof( PathfindOpenIndex ) );
		room->cloneBytes = new UnsignedByte[ sizeof( Pathfinder ) ];
	}
	DEBUG_LOG(( "PATHS PARALLEL: %d rooms for %d x %d cells (%d blocks), %d KB each\n", rooms, m_extent.hi.x + 1,
		m_extent.hi.y + 1, blockCount, (Int)( ( (size_t)groundCount * ( sizeof( PathfindCellInfo * ) + 1 ) + PathfindWorkerRoom::TOUCHED_MAX * 4
			+ PathfindWorkerRoom::POOL_RECORDS * sizeof( PathfindCellInfo ) + sizeof( PathfindOpenIndex ) + sizeof( Pathfinder ) ) / 1024 ) ));
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
void Pathfinder::freeParallelRooms( void )
{
	PathfindBatch *batch = m_parallel;
	m_parallel = NULL;
	m_psApply = NULL;
	if( batch == NULL )
		return;
	for( Int r = 0; r < batch->numRooms; ++r )
	{
		PathfindWorkerRoom *room = batch->rooms[ r ];
		if( room == NULL )
			continue;
		delete [] room->groundSlots;
		delete [] room->groundSeen;
		delete [] room->touched;
		delete [] room->pool;
		delete [] room->passable;
		delete room->openIndex;
		delete [] room->cloneBytes;
		delete room;
	}
	delete batch;
}

//-------------------------------------------------------------------------------------------------
/** (G81) buildActualPath in a worker search: the cells it would make the path of, recorded for the
	* logic thread to build the path from when the turn takes it (pathFromWorkerChain).  A worker allocates
	* nothing.  The answer handed back only says "found": nothing outside this file ever sees it. */
static Path *const PF_WORKER_PATH = (Path *)&g_pfWorkerPhase;

Path *Pathfinder::workerRecordPath( PathfindCell *goalCell, const Coord3D *fromPos, LocomotorSurfaceTypeMask surfaces,
	Bool center, Bool blocked )
{
	PathfindWorkerPath *out = t_pfRoom->result;
	if( out == NULL )
		throw PathfindWorkerAbort( PathfindWorkerAbort::NO_RESULT );		// a search this room was not asked for wants a path
	if( goalCell->getPinched() && goalCell->getParentCell() && !goalCell->getParentCell()->getPinched() )
		goalCell = goalCell->getParentCell();
	out->goalCellNull = ( goalCell->getParentCell() == NULL );
	out->center = center;
	out->blocked = blocked;
	out->surfaces = surfaces;
	out->fromPos = *fromPos;
	out->quick = FALSE;
	Int n = 0;
	for( PathfindCell *cell = goalCell; cell != NULL; cell = cell->getParentCell() )
	{
		if( n >= PathfindWorkerPath::MAX_CELLS )
			throw PathfindWorkerAbort( PathfindWorkerAbort::LONG_PATH );
		PathfindWorkerChainCell &c = out->cells[ n++ ];
		c.x = cell->getXIndex();
		c.y = cell->getYIndex();
		c.layer = (UnsignedByte)cell->getLayer();
		c.type = (UnsignedByte)cell->getType();
		c.allyBlocked = cell->isBlockedByAlly() ? 1 : 0;
		c.pad = 0;
	}
	out->numCells = n;
	out->found = TRUE;
	return PF_WORKER_PATH;
}

//-------------------------------------------------------------------------------------------------
/** (G105) findAttackPath's quick answer in a worker search - a few steps straight at the victim, two
	* nodes - recorded for the logic thread to make exactly as findAttackPath makes it (pathFromWorkerChain). */
Path *Pathfinder::workerRecordQuickPath( const Coord3D *from, const Coord3D *to, PathfindLayerEnum layer )
{
	PathfindWorkerPath *out = t_pfRoom->result;
	if( out == NULL )
		throw PathfindWorkerAbort( PathfindWorkerAbort::NO_RESULT );
	out->quick = TRUE;
	out->quickFrom = *from;
	out->quickTo = *to;
	out->quickLayer = (Int)layer;
	out->goalCellNull = FALSE;
	out->center = FALSE;
	out->blocked = FALSE;
	out->surfaces = 0;
	out->fromPos = *from;
	out->numCells = 0;
	out->found = TRUE;
	return PF_WORKER_PATH;
}

//-------------------------------------------------------------------------------------------------
/** (G81) buildHierachicalPath in a worker search: its corridor, laid in the room's flags exactly as the
	* classic one lays it (prependCells marks each cell's block, then every node widens to its neighbours:
	* the nodes are the cells' centres, so that is each cell and the start), and no path. */
void Pathfinder::workerMarkHierarchicalCorridor( const Coord3D *fromPos, PathfindCell *goalCell )
{
	PathfindCell *cell;
	for( cell = goalCell; cell->getParentCell(); cell = cell->getParentCell() )
		m_zoneManager.setPassableWithNeighbors( cell->getXIndex(), cell->getYIndex() );
	m_zoneManager.setPassableWithNeighbors( cell->getXIndex(), cell->getYIndex() );
	ICoord2D from;
	worldToCell( fromPos, &from );
	m_zoneManager.setPassableWithNeighbors( from.x, from.y );
}

//-------------------------------------------------------------------------------------------------
/** (G81) the path a worker search found, built on the logic thread as buildActualPath builds it: the
	* cells in prependCells' order with its layer changes, cliffs and blocked-by-ally marks, each cell's
	* block marked passable, the unit's own position at the front, then optimized. */
Path *Pathfinder::pathFromWorkerChain( const PathfindWorkerPath &chain, const Object *obj )
{
	if( chain.quick )
	{
		// (G105) findAttackPath's quick path, node for node
		Path *quick = newInstance(Path);
		quick->prependNode( &chain.quickTo, (PathfindLayerEnum)chain.quickLayer );
		quick->prependNode( &chain.quickFrom, (PathfindLayerEnum)chain.quickLayer );
		quick->getFirstNode()->setNextOptimized( quick->getFirstNode()->getNext() );
		return quick;
	}
	Path *path = newInstance(Path);
	Coord3D pos;
	const PathfindWorkerChainCell *prev = NULL;
	const Int last = chain.numCells - 1;		// the start, the one cell with no parent
	for( Int i = 0; i < last; ++i )
	{
		const PathfindWorkerChainCell &c = chain.cells[ i ];
		m_zoneManager.setPassable( c.x, c.y, true );
		adjustCoordToCell( c.x, c.y, chain.center, pos, (PathfindLayerEnum)c.layer );
		if( ( chain.surfaces & LOCOMOTORSURFACE_NO_WALL_UP ) != 0 && !chain.center && c.layer == LAYER_GROUND )
			keepSpotOffWall( c.x, c.y, pos );		// (G310)
		if( prev && c.x == prev->x && c.y == prev->y )
		{
			// transitioning layers
			PathfindLayerEnum layer = (PathfindLayerEnum)c.layer;
			if( layer == LAYER_GROUND )
				layer = (PathfindLayerEnum)prev->layer;
			path->getFirstNode()->setLayer( layer );
			continue;
		}
		Bool canOptimize = true;
		if( c.type == PathfindCell::CELL_CLIFF )
		{
			if( prev && prev->type != PathfindCell::CELL_CLIFF && path->getFirstNode() )
				path->getFirstNode()->setCanOptimize( false );
		}
		else if( prev && prev->type == PathfindCell::CELL_CLIFF )
		{
			canOptimize = false;
		}
		path->prependNode( &pos, (PathfindLayerEnum)c.layer );
		path->getFirstNode()->setCanOptimize( canOptimize );
		if( c.allyBlocked )
			path->setBlockedByAlly( true );
		prev = &c;
	}
	const PathfindWorkerChainCell &start = chain.cells[ last ];
	m_zoneManager.setPassable( start.x, start.y, true );
	if( chain.goalCellNull )
	{
		adjustCoordToCell( start.x, start.y, chain.center, pos, (PathfindLayerEnum)start.layer );
		path->prependNode( &pos, (PathfindLayerEnum)start.layer );
	}
	prependCorner( path, &chain.fromPos, start.x, start.y, (PathfindLayerEnum)start.layer, chain.center, chain.surfaces );
	if( chain.fromPos.x != path->getFirstNode()->getPosition()->x || chain.fromPos.y != path->getFirstNode()->getPosition()->y )
		path->prependNode( &chain.fromPos, (PathfindLayerEnum)start.layer );
	path->optimize( obj, chain.surfaces, chain.blocked );
	return path;
}

//-------------------------------------------------------------------------------------------------
/** (G105b, rules generation 16) An attack search that found no spot, on a worker: the move its turn asks next, as
	* doPathfind and computePath ask it, on the same copy of the pathfinder right after the attack search (the classic
	* turn runs them one after the other on the same pathfinder too).  The victim's spot moved to one the unit can
	* stand on - with the unit's own ignored obstacle, as the turn moves it before it ignores the victim - then, the
	* victim ignored from here on, a quick path ends it where computePath would take one, else a find, and a closest
	* when the find finds nothing.  The question goes in item.fallback and the answers in find and closest. */
void Pathfinder::searchAttackFallback( Pathfinder *pf, PathfindWorkerRoom *room, PathfindBatchItem &item )
{
	Object *obj = item.obj;
	const LocomotorSet &locomotorSet = *item.locomotorSet;
	Coord3D dest = item.pred.requested;
	if( item.pred.victim != NULL )
	{
		dest = *item.pred.victim->getPosition();
		pf->adjustToPossibleDestination( obj, locomotorSet, &dest );
	}
	// computePath: a destination off the map from a start off it is a quick path
	Region3D extent;
	TheTerrainLogic->getMaximumPathfindExtent( &extent );
	if( !extent.isInRegionNoZ( &dest ) && !extent.isInRegionNoZ( obj->getPosition() ) )
		return;
	// ignoreObstacle( victim ), and computePath's settings
	room->ignoreFor = obj;
	room->ignoreOverride = item.pred.fallbackIgnore;
	pf->m_ignoreObstacleID = item.pred.fallbackIgnore;
	pf->m_ignoreUnderConstruction = item.pred.fallbackSites;
	pf->m_ignoreUnderConstructionFor = item.pred.fallbackSites ? item.pred.fallbackSitesFor : NULL;
	const Coord3D from = *obj->getPosition();
	if( !item.pred.finalGoal && pf->isLinePassable( obj, locomotorSet.getValidSurfaces(), obj->getLayer(), from, dest,
			FALSE, TRUE ) )
		return;																				// a straight line: computePath's quick path
	PathfindPrediction &f = item.fallback;
	f = item.pred;
	f.first = PathfindPrediction::NONE;
	f.closestAfterFind = FALSE;
	f.from = from;
	f.to = dest;
	f.blocked = FALSE;														// computeAttackPath has cleared m_isBlockedAndStuck
	f.costMultiplier = 0.0f;
	f.takeCurrentIgnore = FALSE;
	f.ignoreObstacleID = item.pred.fallbackIgnore;
	f.ignoreUnderConstruction = item.pred.fallbackSites;
	f.ignoreUnderConstructionFor = item.pred.fallbackSites ? item.pred.fallbackSitesFor : NULL;
	f.victim = NULL;
	f.weapon = NULL;
	f.takeCurrentSites = FALSE;
	f.fallbackPossible = FALSE;
	const PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination( &dest );
	const Bool findFirst = pf->validMovementPosition( obj->getCrusherLevel() > 0, destinationLayer, locomotorSet, &dest );
	f.first = findFirst ? PathfindPrediction::FIND : PathfindPrediction::CLOSEST;
	f.closestAfterFind = findFirst;
	item.fallbackReady = TRUE;
	Bool wantClosest = !findFirst;
	if( findFirst )
	{
		room->result = &item.find;
		item.find.found = FALSE;
		item.find.quick = FALSE;
		item.hierGrid[ 0 ] = 0;		// (G124b) diagnostics: a capped pre-search of the fallback's find draws its goal's neighbourhood
		t_hierGrid = item.hierGrid;
		Path *answer = pf->findPath( obj, locomotorSet, &f.from, &f.to );
		t_hierGrid = NULL;
		item.find.found = ( answer != NULL );
		item.findDone = TRUE;
		wantClosest = !item.find.found;
		item.fallbackHierResult = pf->m_lastHierResult;		// (G115s) diagnostics
		item.fallbackHierCount = pf->m_lastHierCount;
		item.fallbackHierMs = pf->m_lastHierMs;
		item.fallbackCells = pf->m_lastFindCells;				// (G124) diagnostics
		item.fallbackRestricted = pf->m_lastSearchRestricted;
	}
	if( wantClosest )
	{
		room->result = &item.closest;
		item.closest.found = FALSE;
		item.closest.quick = FALSE;
		Coord3D to = f.to;
		Path *answer = pf->findClosestPath( obj, locomotorSet, &f.from, &to, f.blocked, f.costMultiplier, FALSE );
		item.closest.found = ( answer != NULL );
		item.closestTo = to;
		item.closestIgnoreAfter = pf->m_ignoreObstacleID;
		item.closestDone = TRUE;
		item.fallbackCells += pf->m_lastFindCells;			// (G124) diagnostics
	}
}

//-------------------------------------------------------------------------------------------------
/** (G81) one turn's searches, on whichever core the fork gave it: in the room of that core, on a fresh
	* copy of the pathfinder, with the obstacle settings the turn will have. */
void Pathfinder::parallelSearchJob( Int index, void *context )
{
	PathfindBatch *batch = (PathfindBatch *)context;
	PathfindBatchItem &item = batch->items[ batch->searchItem[ index ] ];
	Int slot = LogicJobs::threadSlot();
	if( slot < 0 || slot >= batch->numRooms )
	{
		item.aborted = TRUE;		// no room for this thread: the turn searches the classic way
		item.abortWhy = PathfindWorkerAbort::NO_ROOM;
		return;
	}
	PathfindWorkerRoom *room = batch->rooms[ slot ];
	Pathfinder *main = TheAI->pathfinder();
	const Int64 searchStart = Clock_Ticks();		// (G85) diagnostics
	item.searchTicks = 0;
	item.hierCount = 0;
	item.hierResult = HIER_REFUSED;
	item.hierMs = item.hierClosest = 0.0f;		// (G106)
	item.abortWhy = 0;
	item.attackCells = item.attackInRange = item.attackLOS = 0;		// (G113h) diagnostics
	item.attackTicks = item.attackLOSTicks = item.fallbackTicks = 0;
	item.fallbackHierResult = HIER_REFUSED;		// (G115s) diagnostics
	item.fallbackHierCount = 0;
	item.fallbackHierMs = 0.0f;
	item.fallbackCells = 0;										// (G124) diagnostics
	item.fallbackRestricted = FALSE;
	item.findCells = item.closestCells = 0;		// (G124b) diagnostics
	item.findRestricted = FALSE;
	t_pfWorkerOutOfRecords = 0;
	memcpy( room->cloneBytes, main, sizeof( Pathfinder ) );
	Pathfinder *pf = room->clone();
	pf->friend_prepareWorkerClone();
	room->enter();
	try
	{
		if( item.pred.takeCurrentIgnore )
		{
			pf->m_ignoreObstacleID = main->m_ignoreObstacleID;
			pf->m_ignoreUnderConstruction = main->m_ignoreUnderConstruction;
			pf->m_ignoreUnderConstructionFor = main->m_ignoreUnderConstructionFor;
		}
		else
		{
			pf->m_ignoreObstacleID = item.pred.ignoreObstacleID;
			pf->m_ignoreUnderConstruction = item.pred.ignoreUnderConstruction;
			pf->m_ignoreUnderConstructionFor = item.pred.ignoreUnderConstructionFor;
		}
		Bool wantClosest = ( item.pred.first == PathfindPrediction::CLOSEST );
		if( item.pred.first == PathfindPrediction::ATTACK )
		{
			// (G105) findAttackPath does not set the tunneling flag first: it starts from the one the batch began with
			pf->m_isTunneling = item.pred.tunneling;
			room->result = &item.find;
			item.find.found = FALSE;
			item.find.quick = FALSE;
			const Int64 attackStart = Clock_Ticks();		// (G113h) diagnostics
			item.attackCells = item.attackInRange = item.attackLOS = 0;
			item.attackLOSTicks = item.fallbackTicks = 0;
			Path *answer = pf->findAttackPath( item.obj, *item.locomotorSet, &item.pred.from, item.pred.victim,
				&item.pred.to, item.pred.weapon );
			item.attackTicks = Clock_Ticks() - attackStart;
			item.attackCells = pf->m_lastAttackCells;
			item.attackInRange = pf->m_lastAttackInRange;
			item.attackLOS = pf->m_lastAttackLOS;
			item.attackLOSTicks = pf->m_lastAttackLOSTicks;
			if( answer != NULL && answer != PF_WORKER_PATH )
				throw PathfindWorkerAbort( PathfindWorkerAbort::OTHER );		// never: a worker's answer is only ever recorded
			item.find.found = ( answer != NULL );
			item.attackFound = ( answer != NULL );
			item.attackTunnelingAfter = pf->m_isTunneling;
			item.attackDone = TRUE;
			if( !item.attackFound && item.pred.fallbackPossible )
			{
				// (G105b) the move the turn asks next; stopped half way, it leaves the attack's answer good
				const Int64 fallbackStart = Clock_Ticks();		// (G113h) diagnostics
				try
				{
					searchAttackFallback( pf, room, item );
				}
				catch( const PathfindWorkerAbort & )
				{
					item.fallbackReady = FALSE;
					item.findDone = item.closestDone = FALSE;
					room->openIndexDirty = TRUE;
				}
				item.fallbackTicks = Clock_Ticks() - fallbackStart;		// (G113h) diagnostics
			}
		}
		if( item.pred.first == PathfindPrediction::FIND )
		{
			room->result = &item.find;
			item.find.quick = FALSE;
			item.find.found = FALSE;
			for( Int k = 0; k < 6; ++k )		// (G115k2) diagnostics: none when its pre-search is not run
				t_hierCross[ k ] = 0;
			item.hierGrid[ 0 ] = 0;		// (G115q)
			t_hierGrid = item.hierGrid;
			Path *answer = pf->findPath( item.obj, *item.locomotorSet, &item.pred.from, &item.pred.to );
			t_hierGrid = NULL;
			item.find.found = ( answer != NULL );
			item.findDone = TRUE;
			item.hierCount = pf->m_lastHierCount;		// (G85) diagnostics
			item.hierResult = pf->m_lastHierResult;
			item.hierMs = pf->m_lastHierMs;					// (G106) diagnostics
			item.hierClosest = pf->m_lastHierClosest;
			item.findCells = pf->m_lastFindCells;		// (G124b) diagnostics
			item.findRestricted = pf->m_lastSearchRestricted;
			for( Int k = 0; k < 6; ++k )		// (G115k2)
				item.hierCross[ k ] = t_hierCross[ k ];
			wantClosest = !item.find.found && item.pred.closestAfterFind;
		}
		if( wantClosest )
		{
			room->result = &item.closest;
			item.closest.found = FALSE;
			item.closest.quick = FALSE;
			Coord3D to = item.pred.to;
			Path *answer = pf->findClosestPath( item.obj, *item.locomotorSet, &item.pred.from, &to,
				item.pred.blocked, item.pred.costMultiplier, FALSE );
			item.closest.found = ( answer != NULL );
			item.closestTo = to;
			item.closestIgnoreAfter = pf->m_ignoreObstacleID;
			item.closestDone = TRUE;
			item.closestCells = pf->m_lastFindCells;	// (G124b) diagnostics
		}
	}
	catch( const PathfindWorkerAbort &stop )
	{
		item.aborted = TRUE;
		item.abortWhy = stop.why;
		room->openIndexDirty = TRUE;
	}
	catch( ... )
	{
		item.aborted = TRUE;
		item.abortWhy = PathfindWorkerAbort::OTHER;
		room->openIndexDirty = TRUE;
	}
	item.roomTouched = room->numTouched;		// (G85) diagnostics, before leave() clears them
	item.roomRecords = (Int)( room->workerPool.bumpNext - room->pool );
	item.outOfRecords = t_pfWorkerOutOfRecords;
	room->leave();
	item.searchTicks = Clock_Ticks() - searchStart;		// (G85) diagnostics
}

//-------------------------------------------------------------------------------------------------
/** (G106, rules generation 17) the unit's canPathThroughUnits is not what it was when its turn was predicted */
static Bool pfThroughUnitsChanged( const Object *obj, const PathfindPrediction &q )
{
	if( TheGameLogic == NULL || TheGameLogic->getRulesGeneration() < RULES_GENERATION_G106 || obj == NULL )
		return FALSE;
	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	return ai != NULL && ai->canPathThroughUnits() != q.throughUnits;
}

//-------------------------------------------------------------------------------------------------
/** (G384) logging only: in what a turn's question differs from the one searched ahead.  Such a search runs on the logic thread: four of
	* them held one step of a match of 64 for 26 ms. */
static void pfNoteOtherQuestion( const char *kind, const Object *obj, const PathfindPrediction &q, const Coord3D *from, const Coord3D *to,
	ObjectID ignoring, Bool sites, const Player *sitesFor, Bool settings )
{
#ifdef DEBUG_LOGGING
	static Int s_told = 0;
	if( s_told >= 200 || obj == NULL )
		return;
	++s_told;
	DEBUG_LOG(( "PATH ASKED OTHERWISE frame %u: %s of '%s' %u%s:%s%s%s%s%s%s | asks (%.1f,%.1f,%.1f)->(%.1f,%.1f,%.1f) ignoring %u, foreseen (%.1f,%.1f,%.1f)->(%.1f,%.1f,%.1f) ignoring %u\n",
		TheGameLogic->getFrame(), kind, obj->getTemplate()->getName().str(), (UnsignedInt)obj->getID(), q.requested.x != q.to.x || q.requested.y != q.to.y ? " beside its victim" : "",
		from->x != q.from.x || from->y != q.from.y || from->z != q.from.z ? " another start" : "",
		to->x != q.to.x || to->y != q.to.y || to->z != q.to.z ? " another goal" : "", ignoring != q.ignoreObstacleID ? " another obstacle ignored" : "",
		sites != q.ignoreUnderConstruction || sitesFor != q.ignoreUnderConstructionFor ? " other sites" : "", pfThroughUnitsChanged( obj, q ) ? " through units" : "",
		settings ? " another set of surfaces" : "", from->x, from->y, from->z, to->x, to->y, to->z, (UnsignedInt)ignoring,
		q.from.x, q.from.y, q.from.z, q.to.x, q.to.y, q.to.z, (UnsignedInt)q.ignoreObstacleID ));
#endif
}

//-------------------------------------------------------------------------------------------------
/** (G81) the turn running now asks findPath for exactly what its worker search looked for: the answer. */
Bool Pathfinder::takePrecomputedFind( Object *obj, const LocomotorSet &locomotorSet, const Coord3D *from,
	const Coord3D *rawTo, Path **answer )
{
	PathfindBatchItem *item = m_psApply;
	// (G105b) an attack turn's find is its fallback's: the question is the fallback's
	const PathfindPrediction *q = ( item == NULL ) ? NULL : ( item->pred.first != PathfindPrediction::ATTACK ) ? &item->pred
		: item->fallbackReady ? &item->fallback : NULL;
	if( item == NULL || q == NULL || item->aborted || !item->findDone || item->findTaken || obj != item->obj
			|| &locomotorSet != item->locomotorSet || locomotorSet.getValidSurfaces() != item->surfaces
			|| from->x != q->from.x || from->y != q->from.y || from->z != q->from.z
			|| rawTo->x != q->to.x || rawTo->y != q->to.y || rawTo->z != q->to.z
			|| m_ignoreObstacleID != q->ignoreObstacleID || m_ignoreUnderConstruction != q->ignoreUnderConstruction
			|| m_ignoreUnderConstructionFor != q->ignoreUnderConstructionFor || pfThroughUnitsChanged( obj, *q ) )
	{
		if( item != NULL && q != NULL && item->findDone && !item->findTaken && m_parallel )
		{
			m_parallel->statMisses++;
			pfNoteOtherQuestion( "find", obj, *q, from, rawTo, m_ignoreObstacleID, m_ignoreUnderConstruction, m_ignoreUnderConstructionFor,
				&locomotorSet != item->locomotorSet || locomotorSet.getValidSurfaces() != item->surfaces );
		}
		return FALSE;
	}
	item->findTaken = TRUE;
	if( m_parallel )
	{
		m_parallel->statHits++;
		if( q == &item->fallback )
			m_parallel->statFallbackTaken++;
	}
	*answer = item->find.found ? pathFromWorkerChain( item->find, obj ) : NULL;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (G81) the same for findClosestPath: the answer, the destination it moved and the obstacle it left ignored. */
Bool Pathfinder::takePrecomputedClosest( Object *obj, const LocomotorSet &locomotorSet, const Coord3D *from,
	Coord3D *rawTo, Bool blocked, Real pathCostMultiplier, Bool moveAllies, Path **answer )
{
	PathfindBatchItem *item = m_psApply;
	// (G105b) an attack turn's closest is its fallback's: the question is the fallback's
	const PathfindPrediction *q = ( item == NULL ) ? NULL : ( item->pred.first != PathfindPrediction::ATTACK ) ? &item->pred
		: item->fallbackReady ? &item->fallback : NULL;
	if( item == NULL || q == NULL || item->aborted || !item->closestDone || item->closestTaken || obj != item->obj || moveAllies
			|| &locomotorSet != item->locomotorSet || locomotorSet.getValidSurfaces() != item->surfaces
			|| blocked != q->blocked || pathCostMultiplier != q->costMultiplier
			|| from->x != q->from.x || from->y != q->from.y || from->z != q->from.z
			|| rawTo->x != q->to.x || rawTo->y != q->to.y || rawTo->z != q->to.z
			|| m_ignoreObstacleID != q->ignoreObstacleID || m_ignoreUnderConstruction != q->ignoreUnderConstruction
			|| m_ignoreUnderConstructionFor != q->ignoreUnderConstructionFor || pfThroughUnitsChanged( obj, *q ) )
	{
		if( item != NULL && q != NULL && item->closestDone && !item->closestTaken && m_parallel )
		{
			m_parallel->statMisses++;
			pfNoteOtherQuestion( "closest", obj, *q, from, rawTo, m_ignoreObstacleID, m_ignoreUnderConstruction, m_ignoreUnderConstructionFor,
				&locomotorSet != item->locomotorSet || locomotorSet.getValidSurfaces() != item->surfaces );
		}
		return FALSE;
	}
	item->closestTaken = TRUE;
	if( m_parallel )
	{
		m_parallel->statHits++;
		if( q == &item->fallback )
			m_parallel->statFallbackTaken++;
	}
	*rawTo = item->closestTo;
	m_ignoreObstacleID = item->closestIgnoreAfter;
	*answer = item->closest.found ? pathFromWorkerChain( item->closest, obj ) : NULL;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (G105, rules generation 15) the turn running now asks findAttackPath for exactly what its worker search
	* looked for: the answer - unless a turn that ran before it in this batch has claimed a goal next to the spot
	* the answer leads to.  The search on the batch's map could not see that claim, and the classic search would
	* have gone round it to a spot of its own, so then the turn searches again on the map as it stands: attackers
	* still spread over spots of their own as they always did. */
Bool Pathfinder::takePrecomputedAttack( const Object *obj, const LocomotorSet &locomotorSet, const Coord3D *from,
	const Object *victim, const Coord3D *victimPos, const Weapon *weapon, Path **answer )
{
	PathfindBatchItem *item = m_psApply;
	if( item == NULL || item->aborted || !item->attackDone || item->attackTaken || obj != item->obj
			|| &locomotorSet != item->locomotorSet || locomotorSet.getValidSurfaces() != item->surfaces
			|| victim != item->pred.victim || weapon != item->pred.weapon
			|| from->x != item->pred.from.x || from->y != item->pred.from.y || from->z != item->pred.from.z
			|| victimPos->x != item->pred.to.x || victimPos->y != item->pred.to.y || victimPos->z != item->pred.to.z
			|| m_ignoreObstacleID != item->pred.ignoreObstacleID || m_ignoreUnderConstruction != item->pred.ignoreUnderConstruction
			|| m_ignoreUnderConstructionFor != item->pred.ignoreUnderConstructionFor || m_isTunneling != item->pred.tunneling
			|| pfThroughUnitsChanged( obj, item->pred ) )
	{
		if( item != NULL && item->attackDone && !item->attackTaken && m_parallel )
			m_parallel->statMisses++;
		return FALSE;
	}
	PathfindBatch *batch = m_parallel;
	if( item->attackFound && batch != NULL && ( batch->numClaims > 0 || batch->claimsOverflowed ) )
	{
		// the cells the unit would claim at the spot, as updateGoal works them out
		Coord3D spot = item->find.quick ? item->find.quickTo : item->find.fromPos;
		if( !item->find.quick && item->find.numCells > 0 )
		{
			// the goal is the first cell of the chain (the chain runs from the goal back to the start)
			adjustCoordToCell( item->find.cells[ 0 ].x, item->find.cells[ 0 ].y, item->find.center, spot,
				(PathfindLayerEnum)item->find.cells[ 0 ].layer );
		}
		Bool centerInCell;
		Int radius;
		getRadiusAndCenter( obj, radius, centerInCell );
		Int numCellsAbove = radius;
		if( centerInCell )
			numCellsAbove++;
		ICoord2D cell;
		if( centerInCell )
		{
			cell.x = REAL_TO_INT_FLOOR( spot.x / PATHFIND_CELL_SIZE_F );
			cell.y = REAL_TO_INT_FLOOR( spot.y / PATHFIND_CELL_SIZE_F );
		}
		else
		{
			cell.x = REAL_TO_INT_FLOOR( 0.5f + spot.x / PATHFIND_CELL_SIZE_F );
			cell.y = REAL_TO_INT_FLOOR( 0.5f + spot.y / PATHFIND_CELL_SIZE_F );
		}
		// next to: within a cell of touching
		const Int x0 = cell.x - radius - 1, y0 = cell.y - radius - 1;
		const Int x1 = cell.x + numCellsAbove + 1, y1 = cell.y + numCellsAbove + 1;
		Bool claimed = batch->claimsOverflowed;
		for( Int c = 0; c < batch->numClaims && !claimed; ++c )
		{
			const PathfindBatch::Claim &k = batch->claims[ c ];
			if( k.x0 < x1 && x0 < k.x1 && k.y0 < y1 && y0 < k.y1 )
				claimed = TRUE;
		}
		if( claimed )
		{
			batch->statAttackClaimed++;
			return FALSE;
		}
	}
	item->attackTaken = TRUE;
	if( batch != NULL )
	{
		batch->statHits++;
		batch->statAttackTaken++;
	}
	m_isTunneling = item->attackTunnelingAfter;		// as the search would have left it
	*answer = item->attackFound ? pathFromWorkerChain( item->find, obj ) : NULL;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (G81) The parallel engine's queue.  A batch of turns from the head of the queue: their searches on
	* every core first, then the turns in queue order.  The batch is a number of turns that depends on the
	* queue alone, never on the cores, so every machine answers the same turns each frame. */
Bool Pathfinder::processPathfindQueueParallel( void )
{
	if( !ensureParallelRooms() )
		return FALSE;
	if( searchQueueAhead() )
		answerQueueAhead();
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (G129, rules generation 41) this match's queue is worked off between the ticks: a big match's, whose searches run ahead */
Bool Pathfinder::worksBetweenTicks( void ) const
{
	return m_isMapReady && TheGameLogic != NULL && TheGameLogic->isParallelEngine()
		&& TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G129;
}

/** (G129) Between two ticks, on the logic thread (GameLogic::workBetweenTicks), once for each frame: first the zones, when a
	* rebuild is due - 10 to 15 ms, eighty times in a twenty-minute match of 56 players - then the searches of the batch the
	* next tick begins with.  Both look at the game as the tick left it and as the next one finds it, so when they run, and on
	* how many cores, changes nothing; a slow search, which held its tick up for 8 to 16 ms, has the pause to run in. */
void Pathfinder::readyZonesBetweenTicks( void )
{
	if( worksBetweenTicks() && m_betweenFrame != TheGameLogic->getFrame() && m_zoneManager.needToCalculateZones() )
	{
		dropSuspendedSearch();
		m_zoneManager.calculateZones( m_map, m_layers, m_extent );
	}
}

void Pathfinder::searchBetweenTicks( void (*own)( void * ), void *ownContext )
{
	if( !worksBetweenTicks() || m_betweenFrame == TheGameLogic->getFrame() )
	{
		if( own != NULL )
			own( ownContext );
		return;
	}
	readyZonesBetweenTicks();
	m_betweenFrame = TheGameLogic->getFrame();
	m_betweenReady = FALSE;
	stampClaimsLater();		// (G155)
	if( ensureParallelRooms() )
		m_betweenReady = searchQueueAhead( own, ownContext );
	else if( own != NULL )
		own( ownContext );
}

/** (G129) The tick's first step: the turns searched ahead, each with its answer, before anything of this tick has changed the
	* game they were searched on.  A game just loaded, or the frame the rules changed on, has not searched yet. */
void Pathfinder::answerBetweenTicks( void )
{
	if( !worksBetweenTicks() )
		return;
	PathProfile pfProfile( PF_QUEUE );
	searchBetweenTicks();
	if( m_betweenReady )
	{
		m_betweenReady = FALSE;
		answerQueueAhead();
	}
}

//-------------------------------------------------------------------------------------------------
/** (G81) A batch's questions, and their searches on every core.  FALSE when nobody waits. */
Bool Pathfinder::searchQueueAhead( void (*own)( void * ), void *ownContext )
{
	PathfindBatch *batch = m_parallel;

	setLogicalExtentFromTerrain();
	m_cumulativeCellsAllocated = 0;

	/* Sixteen turns a frame, more when the queue stands deep (one more for every twenty waiting past
		 eighty, to thirty-two).  The classic engine answers three to six, because each search costs the
		 logic thread its time; here they cost the helpers theirs. */
	enum { PF_PARALLEL_TURNS = 16, PF_PARALLEL_DEEP = 80, PF_PARALLEL_STEP = 20 };
	const Int depth = ( m_queuePRTail - m_queuePRHead + PATHFIND_QUEUE_LEN ) % PATHFIND_QUEUE_LEN;
	if( depth == 0 )
	{
		if( own != NULL )
			own( ownContext );
		return FALSE;
	}
	Int turns = PF_PARALLEL_TURNS;
	if( depth > PF_PARALLEL_DEEP )
		turns += ( depth - PF_PARALLEL_DEEP ) / PF_PARALLEL_STEP;
	if( turns > PathfindBatch::MAX_ITEMS )
		turns = PathfindBatch::MAX_ITEMS;
	if( turns > depth )
		turns = depth;

	// 1. what each turn will ask
	batch->numItems = turns;
	batch->numSearches = 0;
	// (G105) diagnostics: which turns were waiting already when the step before ended, asking the same
	const Bool carryKnown = ( batch->carryFrame + 1 == TheGameLogic->getFrame() );
	Int at = m_queuePRHead;
	for( Int i = 0; i < turns; ++i )
	{
		PathfindBatchItem &item = batch->items[ i ];
		item.id = m_queuedPathfindRequests[ at ];
		item.obj = NULL;
		item.locomotorSet = NULL;
		item.surfaces = 0;
		item.aborted = FALSE;
		item.findDone = item.findTaken = FALSE;
		item.closestDone = item.closestTaken = FALSE;
		item.attackDone = item.attackTaken = FALSE;		// (G105)
		item.attackFound = FALSE;
		item.fallbackReady = FALSE;									// (G105b)
		item.attackTunnelingAfter = FALSE;
		item.carrySame = FALSE;
		item.find.found = FALSE;
		item.find.quick = FALSE;
		item.closest.found = FALSE;
		item.closest.quick = FALSE;
		item.pred.first = PathfindPrediction::NONE;
		item.pred.why = PathfindPrediction::WHY_NO_UNIT;
		item.searchTicks = 0;		// (G85) diagnostics
		item.abortWhy = 0;
		item.roomTouched = item.roomRecords = item.outOfRecords = 0;
		item.hierCount = 0;
		item.hierResult = HIER_REFUSED;
		item.hierMs = item.hierClosest = 0.0f;		// (G106)
		at = ( at + 1 ) % PATHFIND_QUEUE_LEN;
		Object *obj = TheGameLogic->findObjectByID( item.id );
		AIUpdateInterface *ai = obj ? obj->getAIUpdateInterface() : NULL;
		if( ai == NULL || obj->isEffectivelyDead() )
			continue;
		const Bool predicted = ai->friend_predictPathSearch( item.pred ) && item.pred.first != PathfindPrediction::NONE;
		if( carryKnown && i < batch->carryCount && batch->carryID[ i ] == item.id )
		{
			batch->statCarryWaiting++;
			if( samePathfindQuestion( batch->carryPred[ i ], item.pred ) )
			{
				item.carrySame = TRUE;
				batch->statCarrySame++;
				if( predicted )
					batch->statCarrySearched++;
			}
		}
		if( !predicted )
			continue;
		item.obj = obj;
		item.locomotorSet = &ai->getLocomotorSet();
		item.surfaces = item.locomotorSet->getValidSurfaces();
		if( item.pred.takeCurrentIgnore )
		{
			item.pred.ignoreObstacleID = m_ignoreObstacleID;
			item.pred.ignoreUnderConstruction = m_ignoreUnderConstruction;
			item.pred.ignoreUnderConstructionFor = m_ignoreUnderConstructionFor;
		}
		if( item.pred.takeCurrentSites )
		{
			// (G105) an attack path: the sites and the tunneling flag as the pathfinder has them
			item.pred.ignoreUnderConstruction = m_ignoreUnderConstruction;
			item.pred.ignoreUnderConstructionFor = m_ignoreUnderConstructionFor;
			item.pred.tunneling = m_isTunneling;
		}
		if( item.pred.first == PathfindPrediction::ATTACK )
			batch->statAttackSearched++;
		batch->searchItem[ batch->numSearches++ ] = i;
	}

	// 2. their searches, on every core
	Int64 t0 = Clock_Ticks();
	if( batch->numSearches > 0 )
	{
		/* (G181, exact) The fork waited for its slowest search, two thirds of a millisecond a tick late in a big match, and the logic
			 thread's own work of the pause - the looks for a target, the scripts' questions - came after it, one thing at a time.  It
			 does that first now, while its helpers search, and then takes what searches are left.  The phase's flag concerns only a
			 thread with a room (pfOnWorker): the logic thread has none until it searches. */
		g_pfWorkerPhase = TRUE;
		LogicJobs::parallel_for_beside( batch->numSearches, 1, parallelSearchJob, batch, own, ownContext );
		g_pfWorkerPhase = FALSE;
	}
	else if( own != NULL )
		own( ownContext );
	Int64 t1 = Clock_Ticks();
	{
		/* (G85) diagnostics: a batch that held the frame up, and the search that held it - the fork waits for its
			 slowest, whatever the others took */
		const Int64 freq = Clock_Ticks_Per_Second();
		const Real forkMs = freq > 0 ? 1000.0f * (Real)( t1 - t0 ) / (Real)freq : 0.0f;
		if( forkMs > 8.0f && batch->numSearches > 0 )
		{
			Int slowest = -1;
			for( Int k = 0; k < batch->numSearches; ++k )
			{
				const PathfindBatchItem &it = batch->items[ batch->searchItem[ k ] ];
				if( slowest < 0 || it.searchTicks > batch->items[ batch->searchItem[ slowest ] ].searchTicks )
					slowest = k;
			}
			const PathfindBatchItem &it = batch->items[ batch->searchItem[ slowest ] ];
			// (G113h) an attack search's own parts: the cells, those in reach, their line-of-sight checks, the fallback after
			char attackParts[ 300 ];
			attackParts[ 0 ] = 0;
			if( it.pred.first == PathfindPrediction::ATTACK )
				_snprintf( attackParts, sizeof( attackParts ) - 1, " | attack %.1f ms: %d cells, %d in reach, %d sight checks %.1f ms; fallback %.1f ms (its find's pre-search %s at %d, %.1f ms; %s, %d cells%s)",
					1000.0f * (Real)it.attackTicks / (Real)freq, it.attackCells, it.attackInRange, it.attackLOS,
					1000.0f * (Real)it.attackLOSTicks / (Real)freq, 1000.0f * (Real)it.fallbackTicks / (Real)freq,
					hierResultName( it.fallbackHierResult ), it.fallbackHierCount, it.fallbackHierMs,
					it.closestDone ? "then the closest" : it.findDone ? "found" : "no find", it.fallbackCells,
					it.fallbackRestricted ? " in its corridor" : "" );
			attackParts[ sizeof( attackParts ) - 1 ] = 0;
			/* (G115g) diagnostics: what the cell search behind a failed pre-search came to - a path to the goal itself means
				 the block search missed a way the cells have; none, or one ending short, means the goal is out of reach and the
				 zone screen let it through.  With the goal cell's type and zones and the unit's crusher level. */
			char cellParts[ 700 ];
			cellParts[ 0 ] = 0;
			// (G124b) diagnostics: its own find's and closest's cells, and whether the find kept to a corridor
			if( it.pred.first != PathfindPrediction::ATTACK && ( it.findDone || it.closestDone ) )
				_snprintf( cellParts, sizeof( cellParts ) - 1, " | searched: find %d cells%s, closest %d cells",
					it.findCells, it.findRestricted ? " in its corridor" : " on the open map", it.closestCells );
			cellParts[ sizeof( cellParts ) - 1 ] = 0;
			if( it.pred.first == PathfindPrediction::FIND && it.hierResult != HIER_FOUND )
			{
				Int endX = -1, endY = -1;
				if( it.findDone && it.find.found && it.find.numCells > 0 )
				{
					endX = it.find.cells[ 0 ].x;
					endY = it.find.cells[ 0 ].y;
				}
				const Int goalX = (Int)floorf( it.pred.to.x / PATHFIND_CELL_SIZE_F ), goalY = (Int)floorf( it.pred.to.y / PATHFIND_CELL_SIZE_F );
				const Int fromX = (Int)floorf( it.pred.from.x / PATHFIND_CELL_SIZE_F ), fromY = (Int)floorf( it.pred.from.y / PATHFIND_CELL_SIZE_F );
				const PathfindCell *goalCell = getCell( LAYER_GROUND, goalX, goalY );
				const PathfindCell *fromCell = getCell( LAYER_GROUND, fromX, fromY );
				const Bool crusher = it.obj != NULL && it.obj->getCrusherLevel() > 0;
				Int zoneFrom = -1, zoneGoal = -1, terrainFrom = -1, terrainGoal = -1;
				if( goalCell && fromCell )
				{
					zoneFrom = m_zoneManager.getEffectiveZone( it.surfaces, crusher, fromCell->getZone() );
					zoneGoal = m_zoneManager.getEffectiveZone( it.surfaces, crusher, goalCell->getZone() );
					terrainFrom = m_zoneManager.getEffectiveTerrainZone( fromCell->getZone() );
					terrainGoal = m_zoneManager.getEffectiveTerrainZone( goalCell->getZone() );
				}
				const Int shortBy = endX < 0 ? -1 : ( IABS( endX - goalX ) > IABS( endY - goalY ) ? IABS( endX - goalX ) : IABS( endY - goalY ) );
				const size_t usedSoFar = strlen( cellParts );		// (G124b) after the searched part
				_snprintf( cellParts + usedSoFar, sizeof( cellParts ) - 1 - usedSoFar, " | cells: %s%d%s, %d cells; goal cell type %d, zones %d/%d (terrain %d/%d), crusher %d"
					" | surfaces 0x%x; crossings asked %d: edge cell in another block zone %d, its own zone not the block's %d, across in another map zone %d, across already looked at %d, taken %d",
					endX < 0 ? "no path" : shortBy == 0 ? "to the goal" : "ends ", shortBy < 0 ? 0 : shortBy, shortBy > 0 ? " cells short" : "",
					it.findDone && it.find.found ? it.find.numCells : 0, goalCell ? (Int)goalCell->getType() : -1,
					zoneFrom, zoneGoal, terrainFrom, terrainGoal, crusher ? 1 : 0,
					(UnsignedInt)it.surfaces, it.hierCross[ 0 ], it.hierCross[ 1 ], it.hierCross[ 2 ], it.hierCross[ 3 ], it.hierCross[ 4 ], it.hierCross[ 5 ] );
				cellParts[ sizeof( cellParts ) - 1 ] = 0;
				/* (G115q) diagnostics: when its start lies in an obstacle (the search could not run its pre-search for it),
					 what that obstacle is - the start cell's type and flags, the object the cell is filed under, and that
					 object's state - and the unit's own id: a dozer stood in one for 25 minutes asking every 40 s. */
				if( fromCell != NULL && zoneFrom != zoneGoal && terrainFrom == terrainGoal )
				{
					const ObjectID obstacle = fromCell->getObstacleID();
					const Object *blocker = obstacle != INVALID_ID ? TheGameLogic->findObjectByID( obstacle ) : NULL;
					const size_t used = strlen( cellParts );
					_snprintf( cellParts + used, sizeof( cellParts ) - 1 - used, " | unit %u; start cell type %d flags %d, filed under %u '%s'%s%s%s, unit at %.0f from its centre",
						it.obj ? (UnsignedInt)it.obj->getID() : 0, (Int)fromCell->getType(), (Int)fromCell->getFlags(), (UnsignedInt)obstacle,
						blocker ? blocker->getTemplate()->getName().str() : "-",
						blocker && blocker->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) ? " under construction" : "",
						blocker && blocker->isEffectivelyDead() ? " dead" : "",
						blocker && it.obj && blocker->getControllingPlayer() == it.obj->getControllingPlayer() ? " (its own player's)" : "",
						blocker ? sqrtf( sqr( blocker->getPosition()->x - it.pred.from.x ) + sqr( blocker->getPosition()->y - it.pred.from.y ) ) : -1.0f );
					cellParts[ sizeof( cellParts ) - 1 ] = 0;
				}
			}
			DEBUG_LOG(( "PATHS PARALLEL SLOW frame %u: %d searches in %.1f ms, the slowest %.1f ms '%s' %s%s%s (%.0f,%.0f)->(%.0f,%.0f), pre-search %s at %d (%.1f ms, came within %.0f cells)%s%s\n",
				TheGameLogic->getFrame(), batch->numSearches, forkMs, 1000.0f * (Real)it.searchTicks / (Real)freq,
				it.obj ? it.obj->getTemplate()->getName().str() : "?",
				it.pred.first == PathfindPrediction::FIND ? "find" : it.pred.first == PathfindPrediction::ATTACK ? "attack" : "closest",
				it.closestDone ? "+closest" : "", it.carrySame ? ", waiting since the step before" : "",
				it.pred.from.x, it.pred.from.y, it.pred.to.x, it.pred.to.y,
				hierResultName( it.hierResult ), it.hierCount, it.hierMs, it.hierClosest, attackParts, cellParts ));
			// (G115q) diagnostics: a capped pre-search's goal neighbourhood, a row a line (block zone letter, '+' reached, type)
			static Int s_gridDumps = 0;
			const Bool fallbackGrid = it.pred.first == PathfindPrediction::ATTACK && it.fallbackHierResult == HIER_CAPPED;	// (G124b)
			if( ( ( it.pred.first == PathfindPrediction::FIND && it.hierResult == HIER_CAPPED ) || fallbackGrid ) &&
					it.hierGrid[ 0 ] != 0 && s_gridDumps < 40 )
			{
				++s_gridDumps;
				const Coord3D &gridGoal = fallbackGrid ? it.fallback.to : it.pred.to;		// (G124b) the fallback's own goal
				const Int gx = (Int)floorf( gridGoal.x / PATHFIND_CELL_SIZE_F ), gy = (Int)floorf( gridGoal.y / PATHFIND_CELL_SIZE_F );
				const Int fx = (Int)floorf( it.pred.from.x / PATHFIND_CELL_SIZE_F ), fy = (Int)floorf( it.pred.from.y / PATHFIND_CELL_SIZE_F );
				DEBUG_LOG(( "PRESEARCH GRID frame %u: goal cell (%d,%d) in block (%d,%d), start cell (%d,%d); rows from cell y %d, columns from cell x %d\n",
					TheGameLogic->getFrame(), gx, gy, gx / PathfindZoneManager::ZONE_BLOCK_SIZE, gy / PathfindZoneManager::ZONE_BLOCK_SIZE, fx, fy,
					( gy / PathfindZoneManager::ZONE_BLOCK_SIZE - 1 ) * PathfindZoneManager::ZONE_BLOCK_SIZE,
					( gx / PathfindZoneManager::ZONE_BLOCK_SIZE - 1 ) * PathfindZoneManager::ZONE_BLOCK_SIZE ));
				const char *row = it.hierGrid;
				for( Int r = 0; r < HIER_GRID_SIDE && *row; ++r )
				{
					const char *bar = strchr( row, '|' );
					const Int len = bar ? (Int)( bar - row ) : (Int)strlen( row );
					DEBUG_LOG(( "PRESEARCH GRID %02d %.*s\n", r, len, row ));
					row = bar ? bar + 1 : row + len;
				}
			}
		}
		// (G105) diagnostics: the helpers' search time, and the part of it the step before could have run
		for( Int k = 0; k < batch->numSearches; ++k )
		{
			const PathfindBatchItem &it = batch->items[ batch->searchItem[ k ] ];
			if( freq > 0 && it.searchTicks * 1000 >= freq * (Int64)slowSearcherMs() )		// (G105c) 8 ms or more, (G115f) "45:N" from N ms
				noteSlowSearcher( it.id, 1000.0f * (Real)it.searchTicks / (Real)freq );
			batch->statSearchTicks += it.searchTicks;
			if( it.carrySame )
				batch->statCarryTicks += it.searchTicks;
			if( it.fallbackReady )
				batch->statFallbackSearched++;		// (G105b)
		}
	}

	batch->forkTicks = t1 - t0;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (G81) the batch's turns, in queue order, as processPathfindQueue runs them, each with the answer it finds searched. */
void Pathfinder::answerQueueAhead( void )
{
	PathfindBatch *batch = m_parallel;
	const Int turns = batch->numItems;
	const Int64 answersFrom = Clock_Ticks();		// (G85) diagnostics
	const UnsignedInt now = TheGameLogic->getFrame();
	batch->numClaims = 0;					// (G105) the goals the turns claim from here on
	batch->claimsOverflowed = FALSE;
	batch->recordingClaims = TRUE;
	ObjectID putOff[ PathfindBatch::MAX_ITEMS ];		// (G387) those that keep their place, in the queue's order
	UnsignedInt putOffQueued[ PathfindBatch::MAX_ITEMS ];
	Int numPutOff = 0;
	m_putOff = INVALID_ID;
	for( Int i = 0; i < turns && m_queuePRTail != m_queuePRHead; ++i )
	{
		PathfindBatchItem &item = batch->items[ i ];
		const ObjectID id = m_queuedPathfindRequests[ m_queuePRHead ];
		const Int waited = (Int)( now - theQueuedFrame[ m_queuePRHead ] );
		Object *obj = TheGameLogic->findObjectByID( id );
		m_isQueuedForPath[ id ] = false;
		m_queuedPathfindRequests[ m_queuePRHead ] = INVALID_ID;
		m_search.claimed = FALSE;
		REPLAY_TRACE(( "pq %u%s c%d", (UnsignedInt)id, obj == NULL ? " gone" : obj->isEffectivelyDead() ? " dead" : "",
			m_cumulativeCellsAllocated ));
		if( obj )
		{
			AIUpdateInterface *ai = obj->getAIUpdateInterface();
			if( ai )
			{
				// no m_queueOwnerID: a classic search in a parallel match runs to its end, it never stops for a budget
				m_psApply = ( item.id == id && item.obj == obj ) ? &item : NULL;
				const Int64 turnStart = Clock_Ticks();		// (G105) diagnostics
				ai->doPathfind( this );
				const Int why = ( item.id == id && item.pred.why >= 0 && item.pred.why < PathfindPrediction::WHY_COUNT )
					? item.pred.why : PathfindPrediction::WHY_NO_UNIT;
				batch->statApplyTicks[ why ] += Clock_Ticks() - turnStart;
				batch->statApplyTurns[ why ]++;
				m_psApply = NULL;
				if( m_putOff == id )		// (G387)
				{
					putOff[ numPutOff ] = id;
					putOffQueued[ numPutOff++ ] = now - (UnsignedInt)waited;
				}
				m_putOff = INVALID_ID;
				REPLAY_TRACE(( "pq. c%d", m_cumulativeCellsAllocated ));
			}
		}
		if( item.aborted )
		{
			batch->statAborted++;
			if( item.abortWhy > 0 && item.abortWhy < PathfindWorkerAbort::WHY_COUNT )
				batch->statAbortWhy[ item.abortWhy ]++;
			else
				batch->statAbortWhy[ 0 ]++;
			// (G85) diagnostics: the logic thread searches these again, so a slow one shows up twice
			if( item.searchTicks > 0 )
			{
				const Int64 f = Clock_Ticks_Per_Second();
				DEBUG_LOG(( "PATHS PARALLEL STOPPED frame %u: %s %u (%s) after %.1f ms on a helper, %d cells looked at, %d records, pre-search %s at %d\n",
					now, obj ? obj->getTemplate()->getName().str() : "(gone)", (UnsignedInt)item.id,
					theWorkerAbortNames[ item.abortWhy > 0 && item.abortWhy < PathfindWorkerAbort::WHY_COUNT ? item.abortWhy : 0 ],
					f > 0 ? 1000.0 * (double)item.searchTicks / (double)f : 0.0, item.roomTouched, item.roomRecords,
					hierResultName( item.hierResult ), item.hierCount ));
			}
		}
		else if( item.outOfRecords > 0 )
		{
			// (G85) diagnostics: a helper search that was told "no record" by its room and carried on as a
			// classic search does when the game's pool is dry.  The game's pool is bigger than a room's, so
			// this is a search whose answer could differ from the logic thread's: it should never show.
			batch->statOutOfRecords++;
			DEBUG_LOG(( "PATHS PARALLEL OUT OF RECORDS frame %u: %s %u, %d record requests refused, %d cells looked at, %d records\n",
				now, obj ? obj->getTemplate()->getName().str() : "(gone)", (UnsignedInt)item.id, item.outOfRecords,
				item.roomTouched, item.roomRecords ));
		}
		thePFQServed++;
		thePFQWaitSum += waited;
		if( waited > thePFQWaitMax )
			thePFQWaitMax = waited;
		if( waited > LOGICFRAMES_PER_SECOND )
			thePFQLate++;
		m_queuePRHead = m_queuePRHead + 1;
		if( m_queuePRHead >= PATHFIND_QUEUE_LEN )
			m_queuePRHead = 0;
	}
	for( Int k = numPutOff - 1; k >= 0; --k )		// (G387) back to the head of the queue, in the order they had
	{
		if( m_isQueuedForPath[ putOff[ k ] ] )
			continue;		// asked anew in the meantime
		m_queuePRHead = ( m_queuePRHead + PATHFIND_QUEUE_LEN - 1 ) % PATHFIND_QUEUE_LEN;
		m_queuedPathfindRequests[ m_queuePRHead ] = putOff[ k ];
		theQueuedFrame[ m_queuePRHead ] = putOffQueued[ k ];
		m_isQueuedForPath[ putOff[ k ] ] = true;
	}
	batch->statPutOff += numPutOff;
	batch->recordingClaims = FALSE;
	Int64 t2 = Clock_Ticks();

	batch->statFrames++;
	batch->statTurns += turns;
	batch->statPredicted += batch->numSearches;
	batch->statTicks += batch->forkTicks;
	if( batch->statFrames >= LOGICFRAMES_PER_SECOND * 10 )
	{
		const Int64 freq = Clock_Ticks_Per_Second();
		DEBUG_LOG(( "PATHS PARALLEL frame %u: %d turns in %d frames, %d searched ahead on %d threads: %d taken, %d asked something else, %d put off, %d stopped; searching %.2f ms a frame (last apply %.2f ms)\n",
			now, batch->statTurns, batch->statFrames, batch->statPredicted, batch->numRooms, batch->statHits, batch->statMisses, batch->statPutOff,
			batch->statAborted, freq > 0 ? 1000.0 * (double)batch->statTicks / (double)freq / (double)batch->statFrames : 0.0,
			freq > 0 ? 1000.0 * (double)( t2 - answersFrom ) / (double)freq : 0.0 ));
		if( batch->statAborted > 0 || batch->statOutOfRecords > 0 )
		{
			// (G85) diagnostics: what stopped them
			char why[ 256 ];
			Int at = 0;
			why[ 0 ] = 0;
			for( Int w = 0; w < PathfindWorkerAbort::WHY_COUNT; ++w )
				if( batch->statAbortWhy[ w ] > 0 && at < (Int)sizeof( why ) - 40 )
					at += snprintf( why + at, sizeof( why ) - at, "%s%d %s", at > 0 ? ", " : "", batch->statAbortWhy[ w ], theWorkerAbortNames[ w ] );
			DEBUG_LOG(( "PATHS PARALLEL frame %u stopped by: %s; out of records and went on: %d\n", now, at > 0 ? why : "-", batch->statOutOfRecords ));
		}
		{
			/* (G105) diagnostics: where the logic thread's time in the turns goes, by what each turn asked (searched
				 ahead, or why not), the attack paths searched ahead, and how many turns were waiting already when
				 the step before ended, asking the same - the part of the searches that could run between steps */
			static const char *const whyNames[ PathfindPrediction::WHY_COUNT ] =
				{ "searched ahead", "not waiting", "safe", "attack", "attack, no search", "patch", "quick", "off the map",
					"exit path", "crowd lane", "no unit" };
			char line[ 640 ];
			Int at = 0;
			line[ 0 ] = 0;
			const double perFrame = freq > 0 ? 1000.0 / (double)freq / (double)batch->statFrames : 0.0;
			for( Int w = 0; w < PathfindPrediction::WHY_COUNT; ++w )
				if( batch->statApplyTurns[ w ] > 0 && at < (Int)sizeof( line ) - 60 )
					at += snprintf( line + at, sizeof( line ) - at, "%s%s %d %.2f ms", at > 0 ? ", " : "", whyNames[ w ],
						batch->statApplyTurns[ w ], (double)batch->statApplyTicks[ w ] * perFrame );
			DEBUG_LOG(( "PATHS TURNS frame %u, a frame on the logic thread: %s | attack paths searched ahead %d, taken %d, a goal claimed next to them %d; their fallback moves searched ahead %d, taken %d | waiting since the step before %d, asking the same %d (%d searched ahead): %.2f ms a frame of the helpers' %.2f ms\n",
				now, at > 0 ? line : "-", batch->statAttackSearched, batch->statAttackTaken, batch->statAttackClaimed,
				batch->statFallbackSearched, batch->statFallbackTaken,
				batch->statCarryWaiting, batch->statCarrySame, batch->statCarrySearched,
				(double)batch->statCarryTicks * perFrame, (double)batch->statSearchTicks * perFrame ));
			for( Int w = 0; w < PathfindPrediction::WHY_COUNT; ++w )
			{
				batch->statApplyTicks[ w ] = 0;
				batch->statApplyTurns[ w ] = 0;
			}
			{
				// (G106) diagnostics: the paths fights stopped units on, and what became of them
				extern Int TheKeptPathStats[ 6 ];
				Int any = 0;
				for( Int k = 0; k < 6; ++k )
					any += TheKeptPathStats[ k ];
				if( any > 0 )
					DEBUG_LOG(( "PATHS KEPT frame %u: kept %d, walked on along again %d; dropped: the unit had moved %d, the fight ran too long %d, another spot %d, other %d\n",
						now, TheKeptPathStats[ 0 ], TheKeptPathStats[ 1 ], TheKeptPathStats[ 2 ], TheKeptPathStats[ 3 ], TheKeptPathStats[ 4 ], TheKeptPathStats[ 5 ] ));
				for( Int k = 0; k < 6; ++k )
					TheKeptPathStats[ k ] = 0;
			}
			{
				// (G108) diagnostics: step-aside orders to idle units on top of each other, given and held back
				extern Int TheUnstackStats[ 4 ];
				if( TheUnstackStats[ 0 ] + TheUnstackStats[ 1 ] + TheUnstackStats[ 2 ] + TheUnstackStats[ 3 ] > 0 )
					DEBUG_LOG(( "UNSTACK frame %u: step-aside orders given %d; held back: too soon %d, to the cell it stands in %d, no straight way %d\n",
						now, TheUnstackStats[ 0 ], TheUnstackStats[ 1 ], TheUnstackStats[ 2 ], TheUnstackStats[ 3 ] ));
				for( Int k = 0; k < 4; ++k )
					TheUnstackStats[ k ] = 0;
				// (G115g) Humvee kite drives, and kite spots turned down as not straight and clear (rules 28)
				extern Int TheHumveeKiteStats[ 2 ];
				if( TheHumveeKiteStats[ 0 ] + TheHumveeKiteStats[ 1 ] > 0 )
					DEBUG_LOG(( "HUMVEE KITE frame %u: kite drives %d, kite spots turned down (no straight clear drive) %d\n",
						now, TheHumveeKiteStats[ 0 ], TheHumveeKiteStats[ 1 ] ));
				TheHumveeKiteStats[ 0 ] = TheHumveeKiteStats[ 1 ] = 0;
				// (G109) targets an attack path found no firing spot for, and the picks that passed one over since
				extern Int TheUnreachableStats[ 6 ];
				if( TheUnreachableStats[ 0 ] + TheUnreachableStats[ 1 ] + TheUnreachableStats[ 3 ] + TheUnreachableStats[ 4 ] > 0 )
					DEBUG_LOG(( "UNREACHABLE frame %u: targets marked (no firing spot on the attack path) %d, of them for a minute (again) %d; target searches that passed one over %d, of them older ones too %d; searches held back (own pick, target out of reach) %d; holds after a lost path re-planned 3 times %d\n",
						now, TheUnreachableStats[ 0 ], TheUnreachableStats[ 2 ], TheUnreachableStats[ 1 ], TheUnreachableStats[ 5 ], TheUnreachableStats[ 3 ], TheUnreachableStats[ 4 ] ));
				TheUnreachableStats[ 0 ] = TheUnreachableStats[ 1 ] = TheUnreachableStats[ 2 ] = TheUnreachableStats[ 3 ] = TheUnreachableStats[ 4 ] = TheUnreachableStats[ 5 ] = 0;
				// (G110) guard orders the old rules would have lost, guards sent back to the map's corner, guards back to a
				// guarded unit that is gone (AIUpdate.cpp noteGuardOrderKept, AIGuard.cpp AIGuardReturnState::onEnter)
				extern Int TheGuardStats[ 4 ];
				if( TheGuardStats[ 0 ] + TheGuardStats[ 1 ] + TheGuardStats[ 2 ] + TheGuardStats[ 3 ] > 0 )
					DEBUG_LOG(( "GUARD ORDERS frame %u: orders whose kind the old rules lost %d; guards sent back to the map's corner %d; "
						"back to a guarded unit that is gone %d; area guards home already %d\n", now, TheGuardStats[ 0 ], TheGuardStats[ 1 ],
						TheGuardStats[ 2 ], TheGuardStats[ 3 ] ));
				TheGuardStats[ 0 ] = TheGuardStats[ 1 ] = TheGuardStats[ 2 ] = TheGuardStats[ 3 ] = 0;
			}
			batch->statAttackSearched = batch->statAttackTaken = batch->statAttackClaimed = 0;
			batch->statFallbackSearched = batch->statFallbackTaken = 0;
			batch->statCarryWaiting = batch->statCarrySame = batch->statCarrySearched = 0;
			batch->statCarryTicks = batch->statSearchTicks = 0;
		}
		batch->statFrames = batch->statTurns = batch->statPredicted = batch->statHits = batch->statMisses = batch->statAborted = 0;
		batch->statPutOff = 0;
		batch->statTicks = 0;
		for( Int w = 0; w < PathfindWorkerAbort::WHY_COUNT; ++w )
			batch->statAbortWhy[ w ] = 0;
		batch->statOutOfRecords = 0;
	}
}

//-------------------------------------------------------------------------------------------------
/** (G105) diagnostics: the end of a logic step.  The turns the next batch will begin with are waiting at the
	* head of the queue now; what they ask now is kept, so the next batch can count the ones that still ask the
	* same - the searches that could have run between the steps, while the logic thread waits for the picture.
	* Reads only: it changes nothing a match plays. */
void Pathfinder::noteStepEnd( void )
{
	PathfindBatch *batch = m_parallel;
	if( batch == NULL || TheGameLogic == NULL || !TheGameLogic->isParallelEngine() )
		return;
	batch->carryCount = 0;
	batch->carryFrame = TheGameLogic->getFrame();
	const Int depth = ( m_queuePRTail - m_queuePRHead + PATHFIND_QUEUE_LEN ) % PATHFIND_QUEUE_LEN;
	Int count = depth < PathfindBatch::MAX_ITEMS ? depth : PathfindBatch::MAX_ITEMS;
	Int at = m_queuePRHead;
	for( Int i = 0; i < count; ++i )
	{
		const ObjectID id = m_queuedPathfindRequests[ at ];
		at = ( at + 1 ) % PATHFIND_QUEUE_LEN;
		batch->carryID[ i ] = id;
		PathfindPrediction &pred = batch->carryPred[ i ];
		pred.first = PathfindPrediction::NONE;
		pred.why = PathfindPrediction::WHY_NO_UNIT;
		Object *obj = TheGameLogic->findObjectByID( id );
		AIUpdateInterface *ai = obj ? obj->getAIUpdateInterface() : NULL;
		if( ai != NULL && !obj->isEffectivelyDead() )
			ai->friend_predictPathSearch( pred );
	}
	batch->carryCount = count;
}
const Real COST_TO_DISTANCE_FACTOR = 1.0f/10.0f;
const Real COST_TO_DISTANCE_FACTOR_SQR = COST_TO_DISTANCE_FACTOR*COST_TO_DISTANCE_FACTOR;

UnsignedInt PathfindCell::costToGoal( PathfindCell *goal )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	DEBUG_ASSERTCRASH(mi, ("Has to have info."));
	Int dx = mi->m_pos.x - goal->getXIndex();
	Int dy = mi->m_pos.y - goal->getYIndex();
#define NO_REAL_DIST
#ifdef REAL_DIST
	Int cost = COST_ORTHOGONAL*sqrt(dx*dx + dy*dy);
#else
	if (dx<0) dx = -dx;
	if (dy<0) dy = -dy;
	Int cost;
	if (dx>dy) {
		cost= COST_ORTHOGONAL*dx + (COST_ORTHOGONAL*dy)/2;
	}	else {
		cost= COST_ORTHOGONAL*dy + (COST_ORTHOGONAL*dx)/2;
	}

#endif

	/* The estimate above prices a step at COST_ORTHOGONAL, but costSoFar charges a real step far
		 more than that: COST_DIAGONAL for a diagonal, +4/+8/+16 for a 45/90/135 degree turn, another
		 COST_DIAGONAL for a pinched cell, and whatever the terrain adds. So the estimate is a long
		 way under the truth, and an A* whose estimate is too low stops steering: it fans out and
		 expands nearly every cell it is allowed to touch instead of walking towards the goal. That
		 is what the measurements showed - a 315-cell route expanding 17578 cells, essentially the
		 entire corridor, at 229 ms.

		 HEURISTIC_WEIGHT_NUM/DEN brings the estimate up towards what a step really costs. The search
		 is no longer guaranteed to find the *cheapest* route, only one within the weight factor of
		 it, which for a unit walking across a map is a trade worth making many times over: the
		 route is a few cells longer, the search is several times cheaper, and the frame does not
		 stall. It stays integer arithmetic and a fixed ratio, so every machine and every replay
		 expands the same cells in the same order. */
	/* The weight is not a constant any more, because the gap it is closing is not.  With the flow
		 model on, a step also pays for hugging terrain, for standing traffic and for wanting a cell
		 somebody else wants at the same moment, and the estimate can see none of the three - so the
		 same estimate that steers a retail search stops steering a flow one.  Measured, on twenty
		 four-player matches: cell expansions 57,596 a match at 3/2 against 225,419 with the flow
		 charge on and the weight left alone, which is the search giving up on the goal and walking
		 the corridor.  Pathfinder::beginFlowSearch sets the pair, and it is the same pair on every
		 machine for the whole of one search. */
	cost = (cost * thePathHeuristicNum) / thePathHeuristicDen;

	return cost;
}

UnsignedInt PathfindCell::costToHierGoal( PathfindCell *goal )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	if( !mi )
	{
		DEBUG_CRASH( ("Has to have info.") );
		return 100000; //...patch hack 1.01
	}
	Int dx = mi->m_pos.x - goal->getXIndex();
	Int dy = mi->m_pos.y - goal->getYIndex();
	Int cost = REAL_TO_INT_FLOOR(COST_ORTHOGONAL*sqrt(dx*dx + dy*dy) + 0.5f);
	return cost;
}

UnsignedInt PathfindCell::costSoFar( PathfindCell *parent )
{
	PathfindCellInfo *&mi = info();		// (G81) the record, looked up once
	DEBUG_ASSERTCRASH(mi, ("Has to have info."));
	// very first node in path - no turns, no cost
	if (parent == NULL)
		return 0;

	// add in number of turns in path so far
	ICoord2D prevDir;
	Int cost;

	prevDir.x = parent->getXIndex() - mi->m_pos.x;
	prevDir.y = parent->getYIndex() - mi->m_pos.y;

	// diagonal moves cost a bit more than orthogonal ones
	if (prevDir.x == 0 || prevDir.y == 0)
		cost = parent->getCostSoFar() + COST_ORTHOGONAL;
	else
		cost = parent->getCostSoFar() + COST_DIAGONAL;
	if (getPinched()) {
		cost += 1*COST_DIAGONAL;
	}

#if 1
	// Increase cost of turns.
	Int numTurns = 0;
	PathfindCell *prevCell = parent->getParentCell();
	if (prevCell) {
		ICoord2D dir;
		dir.x = prevCell->getXIndex() - parent->getXIndex();
		dir.y = prevCell->getYIndex() - parent->getYIndex();

		// count number of direction changes
		if (dir.x != prevDir.x || dir.y != prevDir.y)
		{
			Int dot = dir.x * prevDir.x + dir.y * prevDir.y;
			Real radians;
			if (dot > 0)
			{
				numTurns=4;				// 45 degree turn
				radians = PI/4;
			}
			else if (dot == 0)
			{
				numTurns = 8;		// 90 degree turn
				radians = PI/2;
			}
			else
			{
				numTurns = 16;		// 135 degree turn
				radians = 3*PI/4;
			}

			/* And what it costs this particular hull, which is the momentum part: retail's three
				 numbers are the same for a bike and a battleship.  A floor rather than a replacement,
				 so a unit that turns on the spot still pays retail's price and nothing gets cheaper
				 than it was. */
			const Int swing = Pathfinder_turnCost( radians, thePathTurnChassis, PF_TURN_CAP_STEP );
			if (swing > numTurns)
				numTurns = swing;
		}
	}
	else if (thePathStartDirValid)
	{
		/* The first step out of the start cell, charged against where the hull is actually pointing.
			 Nothing used to charge it at all, so a route that began by reversing out from under the
			 unit's own tracks cost exactly the same as one that began by driving straight on, and the
			 search picked between them on length - which is how a column ordered forward sets off by
			 turning round.  The angle is the real one here, not one of three: the facing is a
			 continuous number and this runs eight times a search, not millions. */
		const Real len = (Real)sqrt( (Real)(prevDir.x*prevDir.x + prevDir.y*prevDir.y) );
		if (len > 0.0f)
		{
			// prevDir points back at the parent, so the way we are travelling is the other way
			Real dot = -((Real)prevDir.x * thePathStartDirX + (Real)prevDir.y * thePathStartDirY) / len;
			if (dot < -1.0f) dot = -1.0f;
			else if (dot > 1.0f) dot = 1.0f;
			numTurns = Pathfinder_turnCost( ACos( dot ), thePathTurnChassis, PF_TURN_CAP_START );
		}
	}

	return cost + numTurns;
#else
	return cost;
#endif

}


inline Bool typesMatch(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	PathfindCell::CellType targetType = targetCell.getType();
	PathfindCell::CellType srcType = sourceCell.getType();
	if (targetType == srcType) return true;
	
	return false;
}

inline Bool waterGround(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	PathfindCell::CellType targetType = targetCell.getType();
	PathfindCell::CellType srcType = sourceCell.getType();
	if ( (targetType==PathfindCell::CELL_CLEAR && 
		(srcType&PathfindCell::CELL_WATER ))) {
			return true;
	}
	if ( (srcType==PathfindCell::CELL_CLEAR && 
		(targetType&PathfindCell::CELL_WATER ))) {
			return true;
	}

	return false;
}

inline Bool groundRubble(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	PathfindCell::CellType targetType = targetCell.getType();
	PathfindCell::CellType srcType = sourceCell.getType();
	if ( (targetType==PathfindCell::CELL_CLEAR && 
		(srcType==PathfindCell::CELL_RUBBLE ))) {
			return true;
	}
	if ( (srcType==PathfindCell::CELL_CLEAR && 
		(targetType==PathfindCell::CELL_RUBBLE ))) {
			return true;
	}

	return false;
}

inline Bool terrain(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	Int targetType = targetCell.getType();
	Int srcType = sourceCell.getType();
	if (targetType == PathfindCell::CELL_OBSTACLE) targetType = PathfindCell::CELL_CLEAR;
	if (srcType == PathfindCell::CELL_OBSTACLE) srcType = PathfindCell::CELL_CLEAR;
	if (targetType==srcType) {
		return true;
	}
	return false;
}

inline Bool crusherGround(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	Int targetType = targetCell.getType();
	Int srcType = sourceCell.getType();
	if (targetType==PathfindCell::CELL_OBSTACLE) {
		if (targetCell.isObstacleFence()) {
			if (srcType == PathfindCell::CELL_CLEAR) {
				return true;
			}
		}
	}
	if (srcType==PathfindCell::CELL_OBSTACLE) {
		if (sourceCell.isObstacleFence()) {
			if (targetType == PathfindCell::CELL_CLEAR) {
				return true;
			}
		}
	}
	return false;
}

inline Bool groundCliff(const PathfindCell &targetCell, const PathfindCell &sourceCell) {
	PathfindCell::CellType targetType = targetCell.getType();
	PathfindCell::CellType srcType = sourceCell.getType();
	
	if ( (targetType==PathfindCell::CELL_CLIFF ) && 
			 (srcType==PathfindCell::CELL_CLEAR) ) {
			return true;
	}
	if ( (targetType==PathfindCell::CELL_CLEAR ) && 
			 (srcType==PathfindCell::CELL_CLIFF) ) {
			return true;
	}
	return false;
}

static void __fastcall resolveBlockZones(Int srcZone, Int targetZone, zoneStorageType *zoneEquivalency, Int sizeOfZE)
{
	Int i;
	// We have two zones being combined now. Keep the lower zone.
	DEBUG_ASSERTCRASH(srcZone!=0 && targetZone!=0,  ("Bad resolve zones	."));
	if (targetZone<srcZone) {
		for (i=0; i<sizeOfZE; i++) {
			if (zoneEquivalency[i] == srcZone) {
				zoneEquivalency[i] = targetZone;
			}
		}
	} else {
		for (i=0; i<sizeOfZE; i++) {
			if (zoneEquivalency[i] == targetZone) {
				zoneEquivalency[i] = srcZone;
			}
		}
	}
}

// Merge two zone sets.  This used to relabel the whole array (see the union-find comment in
// AIPathfind.h); the array is now the union-find's parent forest and the merge is O(1) amortized.
// The set representative is still the smallest id in it, so the flattened result is unchanged.
static void __fastcall resolveZones(Int srcZone, Int targetZone, zoneStorageType *zoneEquivalency, Int sizeOfZE)
{
	// We have two zones being combined now. Keep the lower zone.
	DEBUG_ASSERTCRASH(srcZone!=0 && targetZone!=0,  ("Bad resolve zones	."));
	DEBUG_ASSERTCRASH(srcZone<sizeOfZE && targetZone<sizeOfZE,  ("Bad resolve zones	."));
	pfBump( PF_ZONEMERGE );
	pathfindZoneUnion( zoneEquivalency, srcZone, targetZone );
}

// Both arrays must be flat on entry.  The merge loop below turns zoneArray back into a union-find
// forest, so its reads go through pathfindZoneFind and it flattens the array again on the way out
// - callers past this point index it directly.
static void flattenZones(zoneStorageType *zoneArray, zoneStorageType *zoneHierarchical, Int sizeOfZones)
{
	Int i;
	for (i=0; i<sizeOfZones; i++) {
		Int zone1 = zoneArray[i];
		Int zone2 = zoneHierarchical[zone1];
		zone1 = zoneArray[zone2];
		zone2 = zoneHierarchical[zone1];
		zoneArray[i] = zone2;
	}
#if 1

	for (i=0; i<sizeOfZones; i++) {
		Int zone1 = pathfindZoneFind(zoneArray, i);
		Int zone2 = zoneHierarchical[i];
		if (zone1!=zone2) {
			resolveZones(zone1, zone2, zoneArray, sizeOfZones);
		}
	}
	pathfindZoneFlatten(zoneArray, sizeOfZones);
#endif
}

inline void applyZone(PathfindCell &targetCell, const PathfindCell &sourceCell, zoneStorageType *zoneEquivalency, Int sizeOfZE)
{
	DEBUG_ASSERTCRASH(sourceCell.getZone()!=0, ("Unset source zone."));
	Int srcZone = pathfindZoneFind(zoneEquivalency, sourceCell.getZone());
	//DEBUG_ASSERTCRASH(srcZone!=0, ("Bad zone equivalency zone."));
	Int targetZone = pathfindZoneFind(zoneEquivalency, targetCell.getZone());

	if (targetZone == 0) {
		targetCell.setZone(srcZone);
		return;
	}
	if (targetZone == srcZone) {
		return; // already match.
	}
	resolveZones(srcZone, targetZone, zoneEquivalency, sizeOfZE);

}

inline void applyBlockZone(PathfindCell &targetCell, const PathfindCell &sourceCell,
													 zoneStorageType *zoneEquivalency, Int firstZone, Int sizeOfZE)
{	
	DEBUG_ASSERTCRASH(sourceCell.getZone()>=firstZone && sourceCell.getZone()<firstZone+sizeOfZE, ("Memory overrun - FATAL ERROR."));
	Int srcZone = zoneEquivalency[sourceCell.getZone()-firstZone];
	DEBUG_ASSERTCRASH(targetCell.getZone()>=firstZone && sourceCell.getZone()<firstZone+sizeOfZE, ("Memory overrun - FATAL ERROR."));
	Int targetZone = zoneEquivalency[targetCell.getZone()-firstZone];
	if (targetZone == srcZone) {
		return; // already match.
	}
	resolveBlockZones(srcZone, targetZone, zoneEquivalency, sizeOfZE);

}

//------------------------  ZoneBlock  -------------------------------
ZoneBlock::ZoneBlock() : m_firstZone(0), 
m_numZones(0), 
m_groundCliffZones(NULL), 
m_groundWaterZones(NULL), 
m_groundRubbleZones(NULL), 
m_crusherZones(NULL), 
m_zonesAllocated(0),
m_interactsWithBridge(FALSE)
{		
	m_cellOrigin.x = 0;
	m_cellOrigin.y = 0;
	//Added By Sadullah Nader
	//Initialization(s) inserted
	m_firstZone = 0;
	m_markedPassable = TRUE;
	//
}

ZoneBlock::~ZoneBlock()  
{
	freeZones();
}

void ZoneBlock::freeZones(void) 
{
	if (m_groundCliffZones) {
		delete [] m_groundCliffZones;
		m_groundCliffZones = NULL;
	}
	if (m_groundWaterZones) {
		delete [] m_groundWaterZones;
		m_groundWaterZones = NULL;
	}
	if (m_groundRubbleZones) {
		delete [] m_groundRubbleZones;
		m_groundRubbleZones = NULL;
	}
	if (m_crusherZones) {
		delete [] m_crusherZones;
		m_crusherZones = NULL;
	}
}

/* Allocate zone equivalency arrays large enough to hold required entries.  If the arrays are already
large enough, reuse.  Then calculate terrain equivalencies. */
void ZoneBlock::blockCalculateZones(PathfindCell **map, PathfindLayer layers[], const IRegion2D &bounds) 
{
	Int i, j;
	m_cellOrigin = bounds.lo;
	UnsignedInt minZone = map[bounds.lo.x][bounds.lo.y].getZone();
	UnsignedInt maxZone = minZone;

	// both walks go down the columns, as the cells lie in memory; a merge keeps the smaller id
	// whichever pair comes first, so the tables are the same as a walk along the rows gave
	for( i=bounds.lo.x; i<=bounds.hi.x; i++ )	{
		for( j=bounds.lo.y; j<=bounds.hi.y; j++ )	{
			PathfindCell *cell = &map[i][j];
			zoneStorageType zone = cell->getZone();
			if (minZone>zone) minZone=zone;
			if (maxZone<zone) maxZone=zone;
		}
	}
	m_firstZone = minZone;
	m_numZones = 1 + maxZone - minZone;

	allocateZones();

	if (m_numZones==1) return; // all zones are equivalent.

	// Determine water/ground equivalent zones, and ground/cliff equivalent zones.
	for (i=0; i<m_zonesAllocated; i++) {
		m_groundCliffZones[i] = i+m_firstZone;
		m_groundWaterZones[i] = i+m_firstZone;
		m_groundRubbleZones[i] = i+m_firstZone;
		m_crusherZones[i] = i+m_firstZone;
	}

	for( i=bounds.lo.x; i<=bounds.hi.x; i++ )	{
		for( j=bounds.lo.y; j<=bounds.hi.y; j++ )	{
			if (i>bounds.lo.x && map[i][j].getZone()!=map[i-1][j].getZone()) {

				if (waterGround(map[i][j], map[i-1][j])) {
					applyBlockZone(map[i][j], map[i-1][j], m_groundWaterZones, m_firstZone, m_numZones);
				}
				if (groundRubble(map[i][j], map[i-1][j])) {
					applyBlockZone(map[i][j], map[i-1][j], m_groundRubbleZones, m_firstZone, m_numZones);
				}
				if (groundCliff(map[i][j], map[i-1][j])) {
					applyBlockZone(map[i][j], map[i-1][j], m_groundCliffZones, m_firstZone, m_numZones);
				}
				if (crusherGround(map[i][j], map[i-1][j])) {
					applyBlockZone(map[i][j], map[i-1][j], m_crusherZones, m_firstZone, m_numZones);
				}
			}
			if (j>bounds.lo.y && map[i][j].getZone()!=map[i][j-1].getZone()) {
				if (waterGround(map[i][j],map[i][j-1])) {
					applyBlockZone(map[i][j], map[i][j-1], m_groundWaterZones, m_firstZone, m_numZones);
				}
				if (groundRubble(map[i][j], map[i][j-1])) {
					applyBlockZone(map[i][j], map[i][j-1], m_groundRubbleZones, m_firstZone, m_numZones);
				}
				if (groundCliff(map[i][j],map[i][j-1])) {
					applyBlockZone(map[i][j], map[i][j-1], m_groundCliffZones, m_firstZone, m_numZones);
				}
				if (crusherGround(map[i][j], map[i][j-1])) {
					applyBlockZone(map[i][j], map[i][j-1], m_crusherZones, m_firstZone, m_numZones);
				}
			}
			DEBUG_ASSERTCRASH(map[i][j].getZone() != 0, ("Cleared the zone."));
		}
	}
	
}

//-------------------------------------------------------------------------------------------------
/** (G85) blockCalculateZones' first half: what the block covers and room for its tables, as it sets them. */
void ZoneBlock::blockPrepareZones( const IRegion2D &bounds, UnsignedInt minZone, UnsignedInt maxZone )
{
	m_cellOrigin = bounds.lo;
	m_firstZone = minZone;
	m_numZones = 1 + maxZone - minZone;
	allocateZones();
}

/** (G85) and its second: the tables, filled as blockCalculateZones fills them.  Writes the block's own tables only. */
void ZoneBlock::blockFillZones( PathfindCell **map, const IRegion2D &bounds )
{
	Int i, j;
	if (m_numZones==1) return; // all zones are equivalent.

	for (i=0; i<(Int)m_zonesAllocated; i++) {
		m_groundCliffZones[i] = i+m_firstZone;
		m_groundWaterZones[i] = i+m_firstZone;
		m_groundRubbleZones[i] = i+m_firstZone;
		m_crusherZones[i] = i+m_firstZone;
	}

	for( i=bounds.lo.x; i<=bounds.hi.x; i++ )	{
		for( j=bounds.lo.y; j<=bounds.hi.y; j++ )	{
			if (i>bounds.lo.x && map[i][j].getZone()!=map[i-1][j].getZone()) {
				if (waterGround(map[i][j], map[i-1][j])) {
					applyBlockZone(map[i][j], map[i-1][j], m_groundWaterZones, m_firstZone, m_numZones);
				}
				if (groundRubble(map[i][j], map[i-1][j])) {
					applyBlockZone(map[i][j], map[i-1][j], m_groundRubbleZones, m_firstZone, m_numZones);
				}
				if (groundCliff(map[i][j], map[i-1][j])) {
					applyBlockZone(map[i][j], map[i-1][j], m_groundCliffZones, m_firstZone, m_numZones);
				}
				if (crusherGround(map[i][j], map[i-1][j])) {
					applyBlockZone(map[i][j], map[i-1][j], m_crusherZones, m_firstZone, m_numZones);
				}
			}
			if (j>bounds.lo.y && map[i][j].getZone()!=map[i][j-1].getZone()) {
				if (waterGround(map[i][j],map[i][j-1])) {
					applyBlockZone(map[i][j], map[i][j-1], m_groundWaterZones, m_firstZone, m_numZones);
				}
				if (groundRubble(map[i][j], map[i][j-1])) {
					applyBlockZone(map[i][j], map[i][j-1], m_groundRubbleZones, m_firstZone, m_numZones);
				}
				if (groundCliff(map[i][j],map[i][j-1])) {
					applyBlockZone(map[i][j], map[i][j-1], m_groundCliffZones, m_firstZone, m_numZones);
				}
				if (crusherGround(map[i][j], map[i][j-1])) {
					applyBlockZone(map[i][j], map[i][j-1], m_crusherZones, m_firstZone, m_numZones);
				}
			}
		}
	}
}

//
// Return the zone at this location.
//
zoneStorageType ZoneBlock::getEffectiveZone( LocomotorSurfaceTypeMask acceptableSurfaces, 
																					 Bool crusher, zoneStorageType zone) const
{
	if (zone==PathfindZoneManager::UNINITIALIZED_ZONE) {
		return zone;
	}

	if (acceptableSurfaces&LOCOMOTORSURFACE_AIR) return 1; // air is all zone 1.

	if ( (acceptableSurfaces&LOCOMOTORSURFACE_GROUND) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_WATER) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_CLIFF)) {
		// Locomotors can go on ground, water & cliff, so all is zone 1.
		return 1; 
	}
	if (m_numZones<2) {
		return m_firstZone; // if we only got 1 zone, it's all the same zone.
	}
	DEBUG_ASSERTCRASH(zone >=m_firstZone && zone < m_firstZone+m_numZones, ("Invalid range."));
	if (zone<m_firstZone || zone >= m_firstZone+m_numZones) {
		return m_firstZone;
	}
	zone -= m_firstZone;
	if (crusher) {
		zone = m_crusherZones[zone];
		DEBUG_ASSERTCRASH(zone >=m_firstZone && zone < m_firstZone+m_numZones, ("Invalid range."));
		zone -= m_firstZone;
	}

	if ( (acceptableSurfaces&LOCOMOTORSURFACE_GROUND) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_CLIFF)) {
		// Locomotors can go on ground & cliff, so use the ground cliff combiner.
		zone = m_groundCliffZones[zone];
		DEBUG_ASSERTCRASH(zone >=m_firstZone && zone < m_firstZone+m_numZones, ("Invalid range."));
		return zone; 
	}

	if ( (acceptableSurfaces&LOCOMOTORSURFACE_GROUND) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_WATER)) {
		// Locomotors can go on ground & water, so use the ground water combiner.
		zone = m_groundWaterZones[zone];
		DEBUG_ASSERTCRASH(zone >=m_firstZone && zone < m_firstZone+m_numZones, ("Invalid range."));
		return zone; 
	}

	if ( (acceptableSurfaces&LOCOMOTORSURFACE_GROUND) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_RUBBLE)) {
		// Locomotors can go on ground & rubble, so use the ground rubble combiner.
		zone = m_groundRubbleZones[zone];
		return zone; 
	}

	if ( (acceptableSurfaces&LOCOMOTORSURFACE_CLIFF) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_WATER)) {
		// Locomotors can go on ground & cliff, so use the ground cliff combiner.
		DEBUG_CRASH(("Cliff water only locomotor sets not supported yet.")); 
	}

	return zone+m_firstZone;
}


/* Allocate zone equivalency arrays large enough to hold m_maxZone entries.  If the arrays are already
large enough, just return. */
void ZoneBlock::allocateZones(void) 
{
	if (m_zonesAllocated>m_numZones && m_groundCliffZones!=NULL) {
		return;
	}
	freeZones();

	if (m_numZones==1) {
		return; // we don't need any zone equivalency tables.
	}
	
	if (m_zonesAllocated == 0) {
		m_zonesAllocated = 4;
	}
	while (m_zonesAllocated <= m_numZones) {
		m_zonesAllocated *= 2;
	}
	// pool[]ify
	m_groundCliffZones = MSGNEW("PathfindZoneInfo") zoneStorageType [m_zonesAllocated];
	m_groundWaterZones = MSGNEW("PathfindZoneInfo") zoneStorageType[m_zonesAllocated];
	m_groundRubbleZones = MSGNEW("PathfindZoneInfo") zoneStorageType[m_zonesAllocated];
	m_crusherZones = MSGNEW("PathfindZoneInfo") zoneStorageType[m_zonesAllocated];
}


//-----------------------------------------------------------------------------
// 2026-11-21: the little byte writer and reader the exact map save is made with
static void mapStatePut( std::vector<UnsignedByte> &out, const void *data, size_t size )
{
	const UnsignedByte *bytes = (const UnsignedByte *)data;
	out.insert( out.end(), bytes, bytes + size );
}

template< class T > static void mapStatePutValue( std::vector<UnsignedByte> &out, T value )
{
	mapStatePut( out, &value, sizeof( value ) );
}

static Bool mapStateGet( const UnsignedByte *&p, const UnsignedByte *end, void *data, size_t size )
{
	if( (size_t)( end - p ) < size )
		return FALSE;
	memcpy( data, p, size );
	p += size;
	return TRUE;
}

template< class T > static Bool mapStateGetValue( const UnsignedByte *&p, const UnsignedByte *end, T &value )
{
	return mapStateGet( p, end, &value, sizeof( value ) );
}

//-----------------------------------------------------------------------------
/* (G82) The zone numbers and counts a save keeps: two bytes each, as they always were, on every map but a tall
	 one, whose zones need all four (g_pfWideZones, the same when the save is made and when it is loaded: the map
	 decides it). */
static void mapStatePutZone( std::vector<UnsignedByte> &out, UnsignedInt value )
{
	if( g_pfWideZones )
		mapStatePutValue( out, value );
	else
		mapStatePutValue( out, (UnsignedShort)value );
}

static Bool mapStateGetZone( const UnsignedByte *&p, const UnsignedByte *end, UnsignedInt &value )
{
	if( g_pfWideZones )
		return mapStateGetValue( p, end, value );
	UnsignedShort narrow = 0;
	if( !mapStateGetValue( p, end, narrow ) )
		return FALSE;
	value = narrow;
	return TRUE;
}

static void mapStatePutZones( std::vector<UnsignedByte> &out, const zoneStorageType *zones, UnsignedInt count )
{
	if( g_pfWideZones )
	{
		mapStatePut( out, zones, count * sizeof( zoneStorageType ) );
		return;
	}
	for( UnsignedInt i = 0; i < count; ++i )
		mapStatePutValue( out, (UnsignedShort)zones[ i ] );
}

static Bool mapStateGetZones( const UnsignedByte *&p, const UnsignedByte *end, zoneStorageType *zones, UnsignedInt count )
{
	if( g_pfWideZones )
		return mapStateGet( p, end, zones, count * sizeof( zoneStorageType ) );
	for( UnsignedInt i = 0; i < count; ++i )
	{
		UnsignedShort narrow = 0;
		if( !mapStateGetValue( p, end, narrow ) )
			return FALSE;
		zones[ i ] = narrow;
	}
	return TRUE;
}

void ZoneBlock::saveExact( std::vector<UnsignedByte> &out ) const
{
	mapStatePutValue( out, (Int)m_cellOrigin.x );
	mapStatePutValue( out, (Int)m_cellOrigin.y );
	mapStatePutZone( out, m_firstZone );
	mapStatePutZone( out, m_numZones );
	mapStatePutZone( out, m_zonesAllocated );
	const UnsignedByte hasTables = ( m_groundCliffZones && m_groundWaterZones && m_groundRubbleZones && m_crusherZones ) ? 1 : 0;
	mapStatePutValue( out, hasTables );
	if( hasTables )
	{
		mapStatePutZones( out, m_groundCliffZones, m_zonesAllocated );
		mapStatePutZones( out, m_groundWaterZones, m_zonesAllocated );
		mapStatePutZones( out, m_groundRubbleZones, m_zonesAllocated );
		mapStatePutZones( out, m_crusherZones, m_zonesAllocated );
	}
	mapStatePutValue( out, (UnsignedByte)( m_interactsWithBridge ? 1 : 0 ) );
	mapStatePutValue( out, (UnsignedByte)( m_markedPassable ? 1 : 0 ) );
}

Bool ZoneBlock::loadExact( const UnsignedByte *&p, const UnsignedByte *end )
{
	Int x, y;
	UnsignedInt firstZone, numZones, zonesAllocated;
	UnsignedByte hasTables, interacts, passable;
	if( !mapStateGetValue( p, end, x ) || !mapStateGetValue( p, end, y ) || !mapStateGetZone( p, end, firstZone )
			|| !mapStateGetZone( p, end, numZones ) || !mapStateGetZone( p, end, zonesAllocated ) || !mapStateGetValue( p, end, hasTables ) )
		return FALSE;
	freeZones();
	m_cellOrigin.x = x;
	m_cellOrigin.y = y;
	m_firstZone = firstZone;
	m_numZones = numZones;
	m_zonesAllocated = zonesAllocated;
	if( hasTables )
	{
		if( zonesAllocated == 0 )
			return FALSE;
		m_groundCliffZones = MSGNEW("PathfindZoneInfo") zoneStorageType[ zonesAllocated ];
		m_groundWaterZones = MSGNEW("PathfindZoneInfo") zoneStorageType[ zonesAllocated ];
		m_groundRubbleZones = MSGNEW("PathfindZoneInfo") zoneStorageType[ zonesAllocated ];
		m_crusherZones = MSGNEW("PathfindZoneInfo") zoneStorageType[ zonesAllocated ];
		if( !mapStateGetZones( p, end, m_groundCliffZones, zonesAllocated ) || !mapStateGetZones( p, end, m_groundWaterZones, zonesAllocated )
				|| !mapStateGetZones( p, end, m_groundRubbleZones, zonesAllocated ) || !mapStateGetZones( p, end, m_crusherZones, zonesAllocated ) )
			return FALSE;
	}
	if( !mapStateGetValue( p, end, interacts ) || !mapStateGetValue( p, end, passable ) )
		return FALSE;
	m_interactsWithBridge = interacts ? TRUE : FALSE;
	m_markedPassable = passable ? TRUE : FALSE;
	return TRUE;
}

//------------------------  PathfindZoneManager  -------------------------------
PathfindZoneManager::PathfindZoneManager() : m_maxZone(0), 
m_nextFrameToCalculateZones(0), 
m_groundCliffZones(NULL), 
m_groundWaterZones(NULL), 
m_groundRubbleZones(NULL), 
m_terrainZones(NULL), 
m_crusherZones(NULL), 
m_hierarchicalZones(NULL), 
m_blockOfZoneBlocks(NULL),
m_zoneBlocks(NULL),
m_zonesAllocated(0)
{		
	m_zoneBlockExtent.x = 0;
	m_zoneBlockExtent.y = 0;
}

PathfindZoneManager::~PathfindZoneManager()  
{
	freeZones();
	freeBlocks();
}

void PathfindZoneManager::freeZones() 
{
	if (m_groundCliffZones) {
		delete [] m_groundCliffZones;
		m_groundCliffZones = NULL;
	}
	if (m_groundWaterZones) {
		delete [] m_groundWaterZones;
		m_groundWaterZones = NULL;
	}
	if (m_groundRubbleZones) {
		delete [] m_groundRubbleZones;
		m_groundRubbleZones = NULL;
	}
	if (m_terrainZones) {
		delete [] m_terrainZones;
		m_terrainZones = NULL;
	}
	if (m_crusherZones) {
		delete [] m_crusherZones;
		m_crusherZones = NULL;
	}
	if (m_hierarchicalZones) {
		delete [] m_hierarchicalZones;
		m_hierarchicalZones = NULL;
	}
	m_zonesAllocated = 0;
}

void PathfindZoneManager::freeBlocks() 
{
	if (m_blockOfZoneBlocks) {
		delete [] m_blockOfZoneBlocks;
		m_blockOfZoneBlocks = NULL;
	}
	if (m_zoneBlocks) {
		delete [] m_zoneBlocks;
		m_zoneBlocks = NULL;
	}
	m_zoneBlockExtent.x = 0;
	m_zoneBlockExtent.y = 0;
}

/* Allocate zone equivalency arrays large enough to hold m_maxZone entries.  If the arrays are already
large enough, just return. */
void PathfindZoneManager::allocateZones(void) 
{
	if (m_zonesAllocated>m_maxZone && m_groundCliffZones!=NULL) {
		return;
	}
	freeZones();
	
	if (m_zonesAllocated == 0) {
		m_zonesAllocated = INITIAL_ZONES;
	}
	while (m_zonesAllocated <= m_maxZone) {
		m_zonesAllocated *= 2;
	}
	DEBUG_LOG(("Allocating zone tables of size %d\n", m_zonesAllocated));
	// pool[]ify
	m_groundCliffZones = MSGNEW("PathfindZoneInfo") zoneStorageType[m_zonesAllocated];
	m_groundWaterZones = MSGNEW("PathfindZoneInfo") zoneStorageType[m_zonesAllocated];
	m_groundRubbleZones = MSGNEW("PathfindZoneInfo") zoneStorageType[m_zonesAllocated];
	m_terrainZones = MSGNEW("PathfindZoneInfo") zoneStorageType[m_zonesAllocated];
	m_crusherZones = MSGNEW("PathfindZoneInfo") zoneStorageType[m_zonesAllocated];
	m_hierarchicalZones = MSGNEW("PathfindZoneInfo") zoneStorageType[m_zonesAllocated];
}

/* Allocate zone blocks for hierarchical pathfinding.   */
void PathfindZoneManager::allocateBlocks(const IRegion2D &globalBounds) 
{
	freeBlocks();

	m_zoneBlockExtent.x = (globalBounds.hi.x-globalBounds.lo.x+1+ZONE_BLOCK_SIZE-1)/ZONE_BLOCK_SIZE;
	m_zoneBlockExtent.y = (globalBounds.hi.y-globalBounds.lo.y+1+ZONE_BLOCK_SIZE-1)/ZONE_BLOCK_SIZE;

	m_blockOfZoneBlocks = MSGNEW("PathfindZoneBlocks") ZoneBlock[(m_zoneBlockExtent.x)*(m_zoneBlockExtent.y)];
	m_zoneBlocks = MSGNEW("PathfindZoneBlocks") ZoneBlockP[m_zoneBlockExtent.x];
	Int i;
	for (i=0; i<m_zoneBlockExtent.x; i++) {
		m_zoneBlocks[i] = &m_blockOfZoneBlocks[i*(m_zoneBlockExtent.y)];
	}
}

void PathfindZoneManager::reset(void)  ///< Called when the map is reset.
{
	freeZones();
	freeBlocks();
}

//-----------------------------------------------------------------------------
void PathfindZoneManager::saveExact( std::vector<UnsignedByte> &out ) const
{
	mapStatePutZone( out, m_maxZone );
	mapStatePutValue( out, (UnsignedInt)m_nextFrameToCalculateZones );
	mapStatePutZone( out, m_zonesAllocated );
	const UnsignedByte hasTables = ( m_groundCliffZones && m_groundWaterZones && m_groundRubbleZones && m_terrainZones
		&& m_crusherZones && m_hierarchicalZones ) ? 1 : 0;
	mapStatePutValue( out, hasTables );
	if( hasTables )
	{
		mapStatePutZones( out, m_groundCliffZones, m_zonesAllocated );
		mapStatePutZones( out, m_groundWaterZones, m_zonesAllocated );
		mapStatePutZones( out, m_groundRubbleZones, m_zonesAllocated );
		mapStatePutZones( out, m_terrainZones, m_zonesAllocated );
		mapStatePutZones( out, m_crusherZones, m_zonesAllocated );
		mapStatePutZones( out, m_hierarchicalZones, m_zonesAllocated );
	}
	mapStatePutValue( out, (Int)m_zoneBlockExtent.x );
	mapStatePutValue( out, (Int)m_zoneBlockExtent.y );
	const Int blocks = ( m_blockOfZoneBlocks ? m_zoneBlockExtent.x * m_zoneBlockExtent.y : 0 );
	for( Int i = 0; i < blocks; ++i )
		m_blockOfZoneBlocks[ i ].saveExact( out );
}

//-----------------------------------------------------------------------------
Bool PathfindZoneManager::loadExact( const UnsignedByte *&p, const UnsignedByte *end )
{
	UnsignedInt maxZone, zonesAllocated;
	UnsignedInt nextFrame;
	UnsignedByte hasTables;
	if( !mapStateGetZone( p, end, maxZone ) || !mapStateGetValue( p, end, nextFrame ) || !mapStateGetZone( p, end, zonesAllocated )
			|| !mapStateGetValue( p, end, hasTables ) )
		return FALSE;
	std::vector<zoneStorageType> tables[ 6 ];
	if( hasTables )
	{
		if( zonesAllocated == 0 )
			return FALSE;
		for( Int t = 0; t < 6; ++t )
		{
			tables[ t ].resize( zonesAllocated );
			if( !mapStateGetZones( p, end, &tables[ t ][ 0 ], zonesAllocated ) )
				return FALSE;
		}
	}
	Int extentX, extentY;
	if( !mapStateGetValue( p, end, extentX ) || !mapStateGetValue( p, end, extentY ) )
		return FALSE;
	// the blocks were made with the map; a save of another size is not this map's
	if( extentX != m_zoneBlockExtent.x || extentY != m_zoneBlockExtent.y || ( extentX * extentY > 0 && m_blockOfZoneBlocks == NULL ) )
		return FALSE;

	freeZones();
	m_maxZone = maxZone;
	m_nextFrameToCalculateZones = nextFrame;
	m_zonesAllocated = zonesAllocated;
	if( hasTables )
	{
		zoneStorageType **targets[ 6 ] = { &m_groundCliffZones, &m_groundWaterZones, &m_groundRubbleZones, &m_terrainZones, &m_crusherZones, &m_hierarchicalZones };
		for( Int t = 0; t < 6; ++t )
		{
			*targets[ t ] = MSGNEW("PathfindZoneInfo") zoneStorageType[ zonesAllocated ];
			memcpy( *targets[ t ], &tables[ t ][ 0 ], zonesAllocated * sizeof( zoneStorageType ) );
		}
	}
	for( Int i = 0; i < extentX * extentY; ++i )
	{
		if( !m_blockOfZoneBlocks[ i ].loadExact( p, end ) )
			return FALSE;
	}
	return TRUE;
} 


void PathfindZoneManager::markZonesDirty( Bool insert )  ///< Called when the zones need to be recalculated.
{

	if (TheGameLogic->getFrame()<2) {
		m_nextFrameToCalculateZones = 2;
		return;
	}
//  if ( insert )
//  	m_nextFrameToCalculateZones = TheGameLogic->getFrame();
//  else
    m_nextFrameToCalculateZones = MIN( m_nextFrameToCalculateZones, TheGameLogic->getFrame() + ZONE_UPDATE_FREQUENCY );
} 

/**
 * Calculate zones.  A zone is an area of the same terrain - clear, water or cliff.
 * The utility of zones is that if current location and destiontion are in the same zone, 
 * you can successfully pathfind.
 * If you are a multiple terrain vehicle, like amphibious transport, the lookup is a little more
 * complicated.
 */



#define dont_forceRefreshCalling
#ifdef forceRefreshCalling
static  Bool  s_stopForceCalling = FALSE;
#endif


/// (G82) EA's zone counter was 16 bits and went round at 65536; off a tall map it still does, so every other map numbers
/// its zones exactly as it did (a tall map's counts on in 32 bits)
static inline void pfCountZone( UnsignedInt &zone )
{
	++zone;
	if( !g_pfWideZones )
		zone &= 0xFFFF;
}

/* (G85) A tall map's zones worked out on the logic's helpers (LogicJobs), with exactly the numbers, tables and
	 blocks the one-thread walk gives.  On Hotstepper the whole-map recalculation took 25 to 46 ms of one frame
	 every ten seconds of a big match.

	 The first pass numbers each new run of cells as it meets it, block by block, and joins runs of one kind
	 only inside a block (the left and top neighbours it looks at are the block's own).  So a block's numbers
	 and joins are its own: worked out on any thread from 1 up, as if it were alone, they are the one-thread
	 numbers less the count of numbers every block before it took.  That count is added on the forking thread
	 afterwards, in block order, and written back, numbers and union-find links alike (a link from a higher
	 number to a lower stays one when both move up together).  The per-block tables and the remapping of
	 every cell to the collapsed numbers read the map and write each block's or column's own entries only.
	 The scratch is sized on the forking thread before each fork; no job allocates. */
static std::vector<zoneStorageType> s_zoneLocal;		///< each block's own union-find, ZONE_LOCAL_STRIDE entries a block
static std::vector<Int> s_zoneNew;									///< numbers each block took in the first pass, then where it starts
static std::vector<UnsignedInt> s_zoneMinMax;				///< each block's lowest and highest collapsed number
enum { ZONE_LOCAL_STRIDE = PathfindZoneManager::ZONE_BLOCK_SIZE * PathfindZoneManager::ZONE_BLOCK_SIZE + 1 };

struct ZoneJobContext
{
	PathfindCell **map;
	IRegion2D globalBounds;
	Int xCount, yCount;
	ZoneBlock **zoneBlocks;
	zoneStorageType *equivalency;		///< the one-thread table, for the write back
	const Int *collapsed;						///< the collapsed numbers, for the remap
};

static void zoneBlockBounds( const ZoneJobContext &c, Int index, Int &xBlock, Int &yBlock, IRegion2D &bounds )
{
	xBlock = index / c.yCount;		// block order as the one-thread walk: xBlock outer, yBlock inner
	yBlock = index % c.yCount;
	bounds.lo.x = c.globalBounds.lo.x + xBlock*PathfindZoneManager::ZONE_BLOCK_SIZE;
	bounds.lo.y = c.globalBounds.lo.y + yBlock*PathfindZoneManager::ZONE_BLOCK_SIZE;
	bounds.hi.x = bounds.lo.x + PathfindZoneManager::ZONE_BLOCK_SIZE - 1;
	bounds.hi.y = bounds.lo.y + PathfindZoneManager::ZONE_BLOCK_SIZE - 1;
	if (bounds.hi.x > c.globalBounds.hi.x) bounds.hi.x = c.globalBounds.hi.x;
	if (bounds.hi.y > c.globalBounds.hi.y) bounds.hi.y = c.globalBounds.hi.y;
}

/// the first pass for one block, numbered from 1 as if the block were alone
static void zoneFirstPassJob( Int index, void *context )
{
	const ZoneJobContext &c = *(const ZoneJobContext *)context;
	Int xBlock, yBlock;
	IRegion2D bounds;
	zoneBlockBounds( c, index, xBlock, yBlock, bounds );
	PathfindCell **map = c.map;
	zoneStorageType *eq = &s_zoneLocal[ (size_t)index * ZONE_LOCAL_STRIDE ];
	eq[0] = 0;
	UnsignedInt next = 1;
	Bool bridge = FALSE;
	for( Int j=bounds.lo.y; j<=bounds.hi.y; j++ )	{
		for( Int i=bounds.lo.x; i<=bounds.hi.x; i++ )	{
			PathfindCell *cell = &map[i][j];
			cell->setZone(0);
			if (i>bounds.lo.x && map[i][j].getType() == map[i-1][j].getType())
				applyZone(map[i][j], map[i-1][j], eq, next);
			if (j>bounds.lo.y && map[i][j].getType() == map[i][j-1].getType())
				applyZone(map[i][j], map[i][j-1], eq, next);
			if (cell->getZone()==0) {
				eq[next] = (zoneStorageType)next;		// a set of its own, as the one-thread table starts every number
				cell->setZone(next);
				++next;
			}
			if (cell->getConnectLayer() > LAYER_GROUND)
				bridge = TRUE;
		}
	}
	c.zoneBlocks[xBlock][yBlock].setInteractsWithBridge(bridge);
	s_zoneNew[ index ] = (Int)next - 1;
}

/// the block's numbers and links moved up to where its numbers start
static void zoneFirstPassPlaceJob( Int index, void *context )
{
	const ZoneJobContext &c = *(const ZoneJobContext *)context;
	Int xBlock, yBlock;
	IRegion2D bounds;
	zoneBlockBounds( c, index, xBlock, yBlock, bounds );
	const Int offset = s_zoneNew[ index ] - 1;		// s_zoneNew holds where the block's numbers start by now
	const zoneStorageType *eq = &s_zoneLocal[ (size_t)index * ZONE_LOCAL_STRIDE ];
	const Int taken = (Int)s_zoneMinMax[ 2*index ];		// how many it took, kept beside it
	for( Int j=bounds.lo.y; j<=bounds.hi.y; j++ )
		for( Int i=bounds.lo.x; i<=bounds.hi.x; i++ )
			c.map[i][j].setZone( c.map[i][j].getZone() + offset );
	for( Int z = 1; z <= taken; ++z )
		c.equivalency[ z + offset ] = (zoneStorageType)( eq[ z ] + offset );
}

/// every cell of a column to its collapsed number
static void zoneRemapColumnJob( Int index, void *context )
{
	const ZoneJobContext &c = *(const ZoneJobContext *)context;
	PathfindCell *column = c.map[ c.globalBounds.lo.x + index ];
	for( Int j=c.globalBounds.lo.y; j<=c.globalBounds.hi.y; ++j )
		column[j].setZone( c.collapsed[ column[j].getZone() ] );
}

/// a block's lowest and highest collapsed number, as blockCalculateZones finds them
static void zoneBlockMinMaxJob( Int index, void *context )
{
	const ZoneJobContext &c = *(const ZoneJobContext *)context;
	Int xBlock, yBlock;
	IRegion2D bounds;
	zoneBlockBounds( c, index, xBlock, yBlock, bounds );
	UnsignedInt minZone = c.map[bounds.lo.x][bounds.lo.y].getZone();
	UnsignedInt maxZone = minZone;
	for( Int i=bounds.lo.x; i<=bounds.hi.x; i++ )	{
		for( Int j=bounds.lo.y; j<=bounds.hi.y; j++ )	{
			UnsignedInt zone = c.map[i][j].getZone();
			if (minZone>zone) minZone=zone;
			if (maxZone<zone) maxZone=zone;
		}
	}
	s_zoneMinMax[ 2*index ] = minZone;
	s_zoneMinMax[ 2*index + 1 ] = maxZone;
}

/// a block's tables
static void zoneBlockFillJob( Int index, void *context )
{
	const ZoneJobContext &c = *(const ZoneJobContext *)context;
	Int xBlock, yBlock;
	IRegion2D bounds;
	zoneBlockBounds( c, index, xBlock, yBlock, bounds );
	c.zoneBlocks[xBlock][yBlock].blockFillZones( c.map, bounds );
}

/* (G85) The pass that joins the zones into the six equivalence tables (hierarchical, terrain, crusher, ground with
	 water, rubble and cliff), on the helpers: the map in column strips, each strip joining in tables of its own the
	 numbers its cells join, and the strips' joins then made in the real tables on the forking thread.  Every join
	 is a union that keeps the lower number, so the sets - and the flattened tables the pass ends with - come out
	 the same in whatever order the joins are made.  A strip's tables start each number as a set of its own the
	 first time the strip meets it (the stamp), and list it, so the merge looks only at numbers the strip met. */
enum { ZONE_STRIPS = 8, ZONE_TABLES = 6 };
enum { ZT_HIER = 0, ZT_TERRAIN, ZT_CRUSHER, ZT_WATER, ZT_RUBBLE, ZT_CLIFF };
struct ZoneStrip
{
	std::vector<zoneStorageType> parent[ ZONE_TABLES ];
	std::vector<UnsignedInt> stamp;
	std::vector<zoneStorageType> met;
	Int metCount;
};
static ZoneStrip s_zoneStrips[ ZONE_STRIPS ];
static UnsignedInt s_zoneStripStamp = 0;

struct ZoneJoinContext
{
	PathfindCell **map;
	PathfindLayer *layers;
	IRegion2D globalBounds;
	UnsignedInt stamp;
};

static inline void zoneStripMeet( ZoneStrip &st, UnsignedInt stamp, zoneStorageType z )
{
	if( st.stamp[ z ] != stamp )
	{
		st.stamp[ z ] = stamp;
		for( Int t = 0; t < ZONE_TABLES; ++t )
			st.parent[ t ][ z ] = z;
		st.met[ st.metCount++ ] = z;
	}
}

static inline void zoneStripJoin( ZoneStrip &st, UnsignedInt stamp, Int table, zoneStorageType a, zoneStorageType b )
{
	zoneStripMeet( st, stamp, a );
	zoneStripMeet( st, stamp, b );
	pathfindZoneUnion( &st.parent[ table ][ 0 ], a, b );
}

/// one strip of columns: the joins the one-thread walk makes for these cells, into the strip's own tables
static void zoneJoinStripJob( Int index, void *context )
{
	const ZoneJoinContext &c = *(const ZoneJoinContext *)context;
	ZoneStrip &st = s_zoneStrips[ index ];
	st.metCount = 0;
	const UnsignedInt stamp = c.stamp;
	const IRegion2D &g = c.globalBounds;
	const Int width = g.hi.x - g.lo.x + 1;
	const Int first = g.lo.x + (Int)( ( (Int64)width * index ) / ZONE_STRIPS );
	const Int last = g.lo.x + (Int)( ( (Int64)width * ( index + 1 ) ) / ZONE_STRIPS ) - 1;
	PathfindCell **map = c.map;
	for( Int i = first; i <= last; ++i )
	{
		for( Int j = g.lo.y; j <= g.hi.y; ++j )
		{
			const PathfindCell &r_thisCell = map[i][j];
			if ( (r_thisCell.getConnectLayer() > LAYER_GROUND) && (r_thisCell.getType() == PathfindCell::CELL_CLEAR) )
			{
				PathfindLayer *layer = c.layers + r_thisCell.getConnectLayer();
				zoneStripJoin( st, stamp, ZT_HIER, r_thisCell.getZone(), (zoneStorageType)layer->getZone() );
			}
			if ( i > g.lo.x && r_thisCell.getZone() != map[i-1][j].getZone() )
			{
				const PathfindCell &r_leftCell = map[i-1][j];
				if (r_thisCell.getType() == r_leftCell.getType())
					zoneStripJoin( st, stamp, ZT_HIER, r_leftCell.getZone(), r_thisCell.getZone() );
				else
				{
					Bool notTerrainOrCrusher = TRUE;
					if (terrain(r_thisCell, r_leftCell))
					{
						zoneStripJoin( st, stamp, ZT_TERRAIN, r_leftCell.getZone(), r_thisCell.getZone() );
						notTerrainOrCrusher = FALSE;
					}
					if (crusherGround(r_thisCell, r_leftCell))
					{
						zoneStripJoin( st, stamp, ZT_CRUSHER, r_leftCell.getZone(), r_thisCell.getZone() );
						notTerrainOrCrusher = FALSE;
					}
					if ( notTerrainOrCrusher )
					{
						if (waterGround(r_thisCell, r_leftCell))
							zoneStripJoin( st, stamp, ZT_WATER, r_leftCell.getZone(), r_thisCell.getZone() );
						else if (groundRubble(r_thisCell, r_leftCell))
							zoneStripJoin( st, stamp, ZT_RUBBLE, r_leftCell.getZone(), r_thisCell.getZone() );
						else if (groundCliff(r_thisCell, r_leftCell))
							zoneStripJoin( st, stamp, ZT_CLIFF, r_leftCell.getZone(), r_thisCell.getZone() );
					}
				}
			}
			if ( j > g.lo.y && r_thisCell.getZone() != map[i][j-1].getZone() )
			{
				const PathfindCell &r_topCell = map[i][j-1];
				if (r_thisCell.getType() == r_topCell.getType())
					zoneStripJoin( st, stamp, ZT_HIER, r_topCell.getZone(), r_thisCell.getZone() );
				else
				{
					// as the one-thread walk: here the ladder below is asked whatever terrain and crusher said
					if (terrain(r_thisCell, r_topCell))
						zoneStripJoin( st, stamp, ZT_TERRAIN, r_topCell.getZone(), r_thisCell.getZone() );
					if (crusherGround(r_thisCell, r_topCell))
						zoneStripJoin( st, stamp, ZT_CRUSHER, r_topCell.getZone(), r_thisCell.getZone() );
					if (waterGround(r_thisCell, r_topCell))
						zoneStripJoin( st, stamp, ZT_WATER, r_topCell.getZone(), r_thisCell.getZone() );
					else if (groundRubble(r_thisCell, r_topCell))
						zoneStripJoin( st, stamp, ZT_RUBBLE, r_topCell.getZone(), r_thisCell.getZone() );
					else if (groundCliff(r_thisCell, r_topCell))
						zoneStripJoin( st, stamp, ZT_CLIFF, r_topCell.getZone(), r_thisCell.getZone() );
				}
			}
		}
	}
}

void PathfindZoneManager::calculateZones( PathfindCell **map, PathfindLayer layers[], const IRegion2D &globalBounds )
{
	PathProfileInner pfProfile( PF_ZONES );
	Int64 zoneTicksPerSecond = 0, zoneStart = 0, zoneCellsDone = 0, zoneBlocksDone = 0, zoneEnd = 0;
	zoneTicksPerSecond = Clock_Ticks_Per_Second();
	zoneStart = Clock_Ticks();

#ifdef DEBUG_QPF
#if defined(DEBUG_LOGGING) 
	Int64 startTime64;
	static double timeToUpdate = 0.0f;
  static double averageTimeToUpdate = 0.0f;
  static Int updateSamples = 0;
	Int64 endTime64,freq64;
	freq64 = Clock_Ticks_Per_Second();
	startTime64 = Clock_Ticks();
#endif
#endif


	m_maxZone = 1;	// we start using zone 0 as a flag.
	// G37 (2026-12-12): EA kept room for 24000 zones here, on the stack, and a map whose first pass below makes
	// more (each run of cells that meets none of its own kind gets a new number before the merges) read past it and
	// crashed - Townes' Mirror Madness Level 3 does, once its second border takes in the bay north-east of the map
	// (895 x 1010 cells, about 24500 numbers).  Now as many as a zone number can count (zoneStorageType), on the heap:
	// the steps are the same, so a map within EA's 24000 gets exactly the zones it got before.
	// (G82) a tall map's zones are 32 bits and its first pass can number more than this: the room doubles below as it
	// needs to.  Any other map keeps G37's 65535, and gets exactly the zones it got before.
	Int maxZones=65535;
	std::vector<zoneStorageType> zoneEquivalencyRoom( maxZones );
	zoneStorageType *zoneEquivalency = &zoneEquivalencyRoom[0];
	Int i, j;
	for (i=0; i<maxZones; i++) {
		zoneEquivalency[i] = i;
	}
	for (i=0; i<=LAYER_LAST; i++) {
		layers[i].setZone(0);
	}

	Int xCount = (globalBounds.hi.x-globalBounds.lo.x+1+ZONE_BLOCK_SIZE-1)/ZONE_BLOCK_SIZE;
	Int yCount = (globalBounds.hi.y-globalBounds.lo.y+1+ZONE_BLOCK_SIZE-1)/ZONE_BLOCK_SIZE;

	Int xBlock, yBlock;
	/* (G85) a tall map's zones on the logic's helpers: the same numbers (see ZoneJobContext).  Every other map, and a
		 tall one whose blocks could number more than the scratch holds, walks on one thread as before. */
	const Int blockCount = xCount * yCount;
	const Bool onHelpers = g_pfWideZones && blockCount > 0 && m_zoneBlocks != NULL;
	ZoneJobContext jobs;
	jobs.map = map;
	jobs.globalBounds = globalBounds;
	jobs.xCount = xCount;
	jobs.yCount = yCount;
	jobs.zoneBlocks = m_zoneBlocks;
	jobs.equivalency = NULL;
	jobs.collapsed = NULL;
	if (onHelpers) {
		s_zoneLocal.resize( (size_t)blockCount * ZONE_LOCAL_STRIDE );
		s_zoneNew.resize( blockCount );
		s_zoneMinMax.resize( 2 * (size_t)blockCount );
		LogicJobs::parallel_for( blockCount, 16, zoneFirstPassJob, &jobs );
		// where each block's numbers start, in block order; the count each took kept beside it for the write back
		UnsignedInt start = m_maxZone;
		for (Int b = 0; b < blockCount; ++b) {
			const Int taken = s_zoneNew[ b ];
			s_zoneMinMax[ 2*b ] = (UnsignedInt)taken;
			s_zoneNew[ b ] = (Int)start;
			start += (UnsignedInt)taken;
		}
		m_maxZone = start;		// a tall map's counter has no 16-bit wrap (pfCountZone), so this is where its steps end
		while ((Int)m_maxZone >= maxZones) {
			// (G82) as the one-thread walk grows the room: twice it, each new number a set of its own
			const Int grown = maxZones * 2;
			zoneEquivalencyRoom.resize( grown );
			zoneEquivalency = &zoneEquivalencyRoom[0];
			for (Int z = maxZones; z < grown; ++z) {
				zoneEquivalency[z] = z;
			}
			maxZones = grown;
		}
		jobs.equivalency = zoneEquivalency;
		LogicJobs::parallel_for( blockCount, 16, zoneFirstPassPlaceJob, &jobs );
	}
	for (xBlock = 0; xBlock<xCount && !onHelpers; xBlock++) {
		for (yBlock=0; yBlock<yCount; yBlock++) {
			IRegion2D bounds;
			bounds.lo.x = globalBounds.lo.x + xBlock*ZONE_BLOCK_SIZE;
			bounds.lo.y = globalBounds.lo.y + yBlock*ZONE_BLOCK_SIZE;
			bounds.hi.x = bounds.lo.x + ZONE_BLOCK_SIZE - 1; // bounds are inclusive.
			bounds.hi.y = bounds.lo.y + ZONE_BLOCK_SIZE - 1; // bounds are inclusive.
			if (bounds.hi.x > globalBounds.hi.x) {
				bounds.hi.x = globalBounds.hi.x;
			}
			if (bounds.hi.y > globalBounds.hi.y) {
				bounds.hi.y = globalBounds.hi.y;
			}
//			if (bounds.lo.x>bounds.hi.x || bounds.lo.y>bounds.hi.y) {
//				DEBUG_CRASH(("Incorrect bounds calculation. Logic error, fix me. jba."));
//				continue;
//			}
			m_zoneBlocks[xBlock][yBlock].setInteractsWithBridge(false);
			for( j=bounds.lo.y; j<=bounds.hi.y; j++ )	{
				for( i=bounds.lo.x; i<=bounds.hi.x; i++ )	{
					PathfindCell *cell = &map[i][j];
					cell->setZone(0);

					if (i>bounds.lo.x) {
						if (map[i][j].getType() == map[i-1][j].getType()) {
							applyZone(map[i][j], map[i-1][j], zoneEquivalency, m_maxZone);
						}
					}
					if (j>bounds.lo.y) {
						if (map[i][j].getType() == map[i][j-1].getType()) {
							applyZone(map[i][j], map[i][j-1], zoneEquivalency, m_maxZone);
						}
					}
					if (cell->getZone()==0) {
						cell->setZone(m_maxZone);
						pfCountZone(m_maxZone);
						if (g_pfWideZones && (Int)m_maxZone >= maxZones) {
							// (G82) a tall map's first pass has filled the room: twice the room, each new number a set of its own
							const Int grown = maxZones * 2;
							zoneEquivalencyRoom.resize( grown );
							zoneEquivalency = &zoneEquivalencyRoom[0];
							for (Int z = maxZones; z < grown; ++z) {
								zoneEquivalency[z] = z;
							}
							maxZones = grown;
						}
//						if (m_maxZone>= maxZones) {
//							DEBUG_CRASH(("Ran out of pathfind zones.  SERIOUS ERROR! jba."));
//							break;
//						}
					}
					if (cell->getConnectLayer() > LAYER_GROUND) {
 						m_zoneBlocks[xBlock][yBlock].setInteractsWithBridge(true);
					}
					
				}
			}
			//DEBUG_LOG(("Collapsed zones %d\n", m_maxZone));
 		}
	}

	zoneCellsDone = Clock_Ticks();
	Int totalZones = m_maxZone;
	// The merges above left a union-find forest; the collapse below indexes the array directly.
	pathfindZoneFlatten(zoneEquivalency, totalZones);
//	if (totalZones>maxZones/2) {
//		DEBUG_LOG(("Max zones %d\n", m_maxZone));
//	}

	// Collapse the zones into a 1,2,3... sequence, removing collapsed zones.
	m_maxZone = 1;
	std::vector<Int> collapsedZonesRoom( maxZones );		// G37: on the heap, as zoneEquivalency
	Int *collapsedZones = &collapsedZonesRoom[0];
	collapsedZones[0] = 0;

  i = 1;
  while ( i < totalZones ) 
  {
		Int zone = zoneEquivalency[ i ];
		if (zone == i) 
    {
			collapsedZones[ i ] = m_maxZone;
			pfCountZone(m_maxZone);
		}	
    else 
			collapsedZones[ i ] = collapsedZones[zone];

    ++i;
  }

//	for (i=1; i<totalZones; i++) {
//		Int zone = zoneEquivalency[i];
//		if (zone == i) {
//			collapsedZones[i] = m_maxZone;
//			++m_maxZone;
//		}	else {
//			collapsedZones[i] = collapsedZones[zone];
//		}
//	}
  





//#ifdef DEBUG_QPF
//#if defined(DEBUG_LOGGING)
//	QueryPerformanceCounter((LARGE_INTEGER *)&endTime64);
//	timeToUpdate = ((double)(endTime64-startTime64) / (double)(freq64));
//	DEBUG_LOG(("Time to calculate first %f\n", timeToUpdate));
//#endif
//#endif






	// Now map the zones in the map back into the collapsed zones. Each cell is mapped on its own, so
	// the walk goes down a column, the way the cells lie in memory: across a row every cell was a
	// cache line of its own, and a building put down late in a match stalled a frame for 7-10ms on it.
	if (onHelpers)
	{
		// (G85) a column a job: each cell is mapped on its own
		jobs.collapsed = collapsedZones;
		LogicJobs::parallel_for( globalBounds.hi.x - globalBounds.lo.x + 1, 8, zoneRemapColumnJob, &jobs );
	}
	i=globalBounds.lo.x;
	while( i<=globalBounds.hi.x && !onHelpers )
	{
		PathfindCell *column = map[i];
		for( j=globalBounds.lo.y; j<=globalBounds.hi.y; ++j )
			column[j].setZone(collapsedZones[column[j].getZone()]);
		++i;
	}

//	for( j=globalBounds.lo.y; j<=globalBounds.hi.y; j++ )	{
//		for( i=globalBounds.lo.x; i<=globalBounds.hi.x; i++ )	{
//			map[i][j].setZone(collapsedZones[map[i][j].getZone()]);
////			if (map[i][j].getZone()==0) {
////				DEBUG_CRASH(("Zone not set cell %d, %d", i, j));
////			}
//		}
//	}






  i = 0;
	while ( i <= LAYER_LAST ) 
  {
    PathfindLayer &r_thisLayer = layers[i];

		Int zone = collapsedZones[r_thisLayer.getZone()];
		if (zone == 0) 
    {
			zone = m_maxZone;
			pfCountZone(m_maxZone);
		}

    r_thisLayer.setZone( zone );
    r_thisLayer.applyZone();
		
    if (!r_thisLayer.isUnused() && !r_thisLayer.isDestroyed()) 
    {
			ICoord2D ndx;
			r_thisLayer.getStartCellIndex(&ndx);
			setBridge(ndx.x, ndx.y, true);	
			r_thisLayer.getEndCellIndex(&ndx);
			setBridge(ndx.x, ndx.y, true);	
		}

    ++i;
	}

//	for (i=0; i<=LAYER_LAST; i++) {
//		Int zone = collapsedZones[layers[i].getZone()];
//		if (zone == 0) {
//			zone = m_maxZone;
//			m_maxZone++;
//		}
//		layers[i].setZone( zone );
////		if (!layers[i].isUnused() && !layers[i].isDestroyed() && layers[i].getZone()==0) {
////			DEBUG_CRASH(("Zone not set Layer %d", i));
////		}
//		layers[i].applyZone();
//		if (!layers[i].isUnused() && !layers[i].isDestroyed()) {
//			ICoord2D ndx;
//			layers[i].getStartCellIndex(&ndx);
//			setBridge(ndx.x, ndx.y, true);	
//			layers[i].getEndCellIndex(&ndx);
//			setBridge(ndx.x, ndx.y, true);	
//		}
//	}






	allocateZones();



//	DEBUG_ASSERTCRASH(xBlock==m_zoneBlockExtent.x && yBlock==m_zoneBlockExtent.y, ("Inconsistent allocation - SERIOUS ERROR. jba"));
	if (onHelpers)
	{
		/* (G85) blockCalculateZones in its two halves: each block's lowest and highest number on the helpers, its
			 tables made here in block order (allocateZones may allocate), then the tables filled on the helpers */
		LogicJobs::parallel_for( blockCount, 16, zoneBlockMinMaxJob, &jobs );
		for (Int b = 0; b < blockCount; ++b) {
			Int xb, yb;
			IRegion2D bounds;
			zoneBlockBounds( jobs, b, xb, yb, bounds );
			m_zoneBlocks[xb][yb].blockPrepareZones( bounds, s_zoneMinMax[ 2*b ], s_zoneMinMax[ 2*b + 1 ] );
		}
		LogicJobs::parallel_for( blockCount, 16, zoneBlockFillJob, &jobs );
	}
	for (xBlock=0; xBlock<xCount && !onHelpers; xBlock++) 
  {
		for (yBlock=0; yBlock<yCount; yBlock++) 
    {
			IRegion2D bounds;
			bounds.lo.x = globalBounds.lo.x + xBlock*ZONE_BLOCK_SIZE;
			bounds.lo.y = globalBounds.lo.y + yBlock*ZONE_BLOCK_SIZE;
			bounds.hi.x = bounds.lo.x + ZONE_BLOCK_SIZE - 1; // bounds are inclusive.
			bounds.hi.y = bounds.lo.y + ZONE_BLOCK_SIZE - 1; // bounds are inclusive.
			
      if (bounds.hi.x > globalBounds.hi.x) 
				bounds.hi.x = globalBounds.hi.x;
			
      if (bounds.hi.y > globalBounds.hi.y) 
				bounds.hi.y = globalBounds.hi.y;

// Although a good safeguard, the logic is already proven, thus skip the check
//			if (bounds.lo.x>bounds.hi.x || bounds.lo.y>bounds.hi.y) {
//				DEBUG_CRASH(("Incorrect bounds calculation. Logic error, fix me. jba."));
//				continue;
//			}
			m_zoneBlocks[xBlock][yBlock].blockCalculateZones(map, layers, bounds);
		}
	}
	zoneBlocksDone = Clock_Ticks();




//#ifdef DEBUG_QPF
//#if defined(DEBUG_LOGGING) 
//	QueryPerformanceCounter((LARGE_INTEGER *)&endTime64);
//	timeToUpdate = ((double)(endTime64-startTime64) / (double)(freq64));
//	DEBUG_LOG(("Time to calculate second %f\n", timeToUpdate));
//#endif
//#endif





	// Determine water/ground equivalent zones, and ground/cliff equivalent zones.
//	for (i=0; i<m_zonesAllocated; i++) {
//		m_groundCliffZones[i] = i;
//		m_groundWaterZones[i] = i;
//		m_groundRubbleZones[i] = i;
//		m_terrainZones[i] = i;
//		m_crusherZones[i] = i;
//		m_hierarchicalZones[i] = i;
//	}
	i = 0;
  while ( i < m_zonesAllocated ) 
	{
    m_groundCliffZones[i] = m_groundWaterZones[i] = m_groundRubbleZones[i] = m_terrainZones[i] = m_crusherZones[i] = m_hierarchicalZones[i] = i;
    i++;
  }






//	for( j=globalBounds.lo.y; j<=globalBounds.hi.y; j++ )	{
//		for( i=globalBounds.lo.x; i<=globalBounds.hi.x; i++ )	{
//			if ( (map[i][j].getConnectLayer() > LAYER_GROUND) && 
//				(map[i][j].getType() == PathfindCell::CELL_CLEAR) ) {
//				PathfindLayer *layer = layers + map[i][j].getConnectLayer();
//				resolveZones(map[i][j].getZone(), layer->getZone(), m_hierarchicalZones, m_maxZone);
//			}
//			if (i>globalBounds.lo.x && map[i][j].getZone()!=map[i-1][j].getZone()) {
//				if (map[i][j].getType() == map[i-1][j].getType()) {
//					applyZone(map[i][j], map[i-1][j], m_hierarchicalZones, m_maxZone);
//				}
//				if (waterGround(map[i][j], map[i-1][j])) {
//					applyZone(map[i][j], map[i-1][j], m_groundWaterZones, m_maxZone);
//				}
//				if (groundRubble(map[i][j], map[i-1][j])) {
////					Int zone1 = map[i][j].getZone();
////					Int zone2 = map[i-1][j].getZone();
////					if (m_terrainZones[zone1] != m_terrainZones[zone2]) {
////						//DEBUG_LOG(("Matching terrain zone %d to %d.\n", zone1, zone2));
////					}
//					applyZone(map[i][j], map[i-1][j], m_groundRubbleZones, m_maxZone);
//				}
//				if (groundCliff(map[i][j], map[i-1][j])) {
//					applyZone(map[i][j], map[i-1][j], m_groundCliffZones, m_maxZone);
//				}
//				if (terrain(map[i][j], map[i-1][j])) {
//					applyZone(map[i][j], map[i-1][j], m_terrainZones, m_maxZone);
//				}
//				if (crusherGround(map[i][j], map[i-1][j])) {
//					applyZone(map[i][j], map[i-1][j], m_crusherZones, m_maxZone);
//				}
//			}
//			if (j>globalBounds.lo.y && map[i][j].getZone()!=map[i][j-1].getZone()) {
//				if (map[i][j].getType() == map[i][j-1].getType()) {
//					applyZone(map[i][j], map[i][j-1], m_hierarchicalZones, m_maxZone);
//				}
//				if (waterGround(map[i][j],map[i][j-1])) {
//					applyZone(map[i][j], map[i][j-1], m_groundWaterZones, m_maxZone);
//				}
//				if (groundRubble(map[i][j], map[i][j-1])) {
////					Int zone1 = map[i][j].getZone();
////					Int zone2 = map[i][j-1].getZone();
////					if (m_terrainZones[zone1] != m_terrainZones[zone2]) {
////						//DEBUG_LOG(("Matching terrain zone %d to %d.\n", zone1, zone2));
////					}
//					applyZone(map[i][j], map[i][j-1], m_groundRubbleZones, m_maxZone);
//				}
//				if (groundCliff(map[i][j],map[i][j-1])) {
//					applyZone(map[i][j], map[i][j-1], m_groundCliffZones, m_maxZone);
//				}
//				if (terrain(map[i][j], map[i][j-1])) {
//					applyZone(map[i][j], map[i][j-1], m_terrainZones, m_maxZone);
//				}
//				if (crusherGround(map[i][j], map[i][j-1])) {
//					applyZone(map[i][j], map[i][j-1], m_crusherZones, m_maxZone);
//				}
//			}
//		//	DEBUG_ASSERTCRASH(map[i][j].getZone() != 0, ("Cleared the zone."));
//		}
//	}
  UnsignedInt maxZone = m_maxZone;
	if (onHelpers)
	{
		// (G85) the joins in column strips on the helpers, each into tables of its own (zoneJoinStripJob), then made
		// here in the real ones, strip by strip: the same sets, so the same tables once they are flattened below
		const size_t room = m_zonesAllocated;
		for (Int s = 0; s < ZONE_STRIPS; ++s) {
			ZoneStrip &st = s_zoneStrips[ s ];
			for (Int t = 0; t < ZONE_TABLES; ++t)
				st.parent[ t ].resize( room );
			st.stamp.resize( room, 0 );
			st.met.resize( room );
			st.metCount = 0;
		}
		if (++s_zoneStripStamp == 0)
			++s_zoneStripStamp;		// 0 is what a stamp is before a strip has ever met the number
		ZoneJoinContext joins;
		joins.map = map;
		joins.layers = layers;
		joins.globalBounds = globalBounds;
		joins.stamp = s_zoneStripStamp;
		LogicJobs::parallel_for( ZONE_STRIPS, 1, zoneJoinStripJob, &joins );
		zoneStorageType *tables[ ZONE_TABLES ];
		tables[ ZT_HIER ] = m_hierarchicalZones;
		tables[ ZT_TERRAIN ] = m_terrainZones;
		tables[ ZT_CRUSHER ] = m_crusherZones;
		tables[ ZT_WATER ] = m_groundWaterZones;
		tables[ ZT_RUBBLE ] = m_groundRubbleZones;
		tables[ ZT_CLIFF ] = m_groundCliffZones;
		for (Int s = 0; s < ZONE_STRIPS; ++s) {
			ZoneStrip &st = s_zoneStrips[ s ];
			for (Int k = 0; k < st.metCount; ++k) {
				const zoneStorageType z = st.met[ k ];
				for (Int t = 0; t < ZONE_TABLES; ++t) {
					const Int root = pathfindZoneFind( &st.parent[ t ][ 0 ], z );
					if (root != (Int)z)
						pathfindZoneUnion( tables[ t ], z, root );
				}
			}
		}
	}
	/* Down each column, as the cells lie in memory, rather than across the rows. Every pair this looks
		 at is the same either way, and a merge keeps the smaller id of the two sets whichever comes
		 first, so the flattened tables come out the same. */
	i=globalBounds.lo.x;
  while( i <= globalBounds.hi.x && !onHelpers )
  {
    j=globalBounds.lo.y;
		while( j <= globalBounds.hi.y )
    {
      PathfindCell &r_thisCell = map[i][j];

			if ( (r_thisCell.getConnectLayer() > LAYER_GROUND) && 
				(r_thisCell.getType() == PathfindCell::CELL_CLEAR) ) 
      {
				PathfindLayer *layer = layers + r_thisCell.getConnectLayer();
				resolveZones(r_thisCell.getZone(), layer->getZone(), m_hierarchicalZones, maxZone);
			}

			if ( i > globalBounds.lo.x && r_thisCell.getZone() != map[i-1][j].getZone() ) 
      {
        const PathfindCell &r_leftCell = map[i-1][j];

				if (r_thisCell.getType() == r_leftCell.getType()) 
					applyZone(r_thisCell, r_leftCell, m_hierarchicalZones, maxZone);//if this is true, skip all the ones below
        else
        {
          Bool notTerrainOrCrusher = TRUE; // if this is false, skip the if-else-ladder below 

          if (terrain(r_thisCell, r_leftCell)) 
          {
					  applyZone(r_thisCell, r_leftCell, m_terrainZones, maxZone);
            notTerrainOrCrusher = FALSE;
          }

          if (crusherGround(r_thisCell, r_leftCell)) 
          {
					  applyZone(r_thisCell, r_leftCell, m_crusherZones, maxZone); 
            notTerrainOrCrusher = FALSE;
          }

          if ( notTerrainOrCrusher )
          {
            if (waterGround(r_thisCell, r_leftCell)) 
					    applyZone(r_thisCell, r_leftCell, m_groundWaterZones, maxZone);
            else if (groundRubble(r_thisCell, r_leftCell)) 
					    applyZone(r_thisCell, r_leftCell, m_groundRubbleZones, maxZone);
            else if (groundCliff(r_thisCell, r_leftCell)) 
					    applyZone(r_thisCell, r_leftCell, m_groundCliffZones, maxZone);
          }

        }

      }

			if (j>globalBounds.lo.y && r_thisCell.getZone()!=map[i][j-1].getZone()) 
      {
        const PathfindCell &r_topCell = map[i][j-1];

        if (r_thisCell.getType() == r_topCell.getType()) 
					applyZone(r_thisCell, r_topCell, m_hierarchicalZones, maxZone);
        else
        {
          Bool notTerrainOrCrusher = TRUE; // if this is false, skip the if-else-ladder below 

          if (terrain(r_thisCell, r_topCell)) 
          {
            applyZone(r_thisCell, r_topCell, m_terrainZones, maxZone);
            notTerrainOrCrusher = FALSE;
          }

          if (crusherGround(r_thisCell, r_topCell)) 
          {
					  applyZone(r_thisCell, r_topCell, m_crusherZones, maxZone);
            notTerrainOrCrusher = FALSE;
          }

          if (waterGround(r_thisCell,r_topCell)) 
					  applyZone(r_thisCell, r_topCell, m_groundWaterZones, maxZone);
          else if (groundRubble(r_thisCell, r_topCell)) 
					  applyZone(r_thisCell, r_topCell, m_groundRubbleZones, maxZone);
          else if (groundCliff(r_thisCell,r_topCell)) 
					  applyZone(r_thisCell, r_topCell, m_groundCliffZones, maxZone);

        }

      }

//			DEBUG_ASSERTCRASH(r_thisCell.getZone() != 0, ("Cleared the zone."));

      ++j;
		}

    ++i;
	}









//	if (m_maxZone >= m_zonesAllocated) {
//		RELEASE_CRASH("Pathfind allocation error - fatal. see jba.");
//	}

//	for (i=1; i<m_maxZone; i++) {
//		// Flatten hierarchical zones.
//		Int zone = m_hierarchicalZones[i];
//		m_hierarchicalZones[i] = m_hierarchicalZones[zone];
//	}
  //FLATTEN HIERARCHICAL ZONES
  {
	  i = 1;
    Int zone;  
    while ( i < maxZone ) 
    {		// Flatten hierarchical zones.
		  zone = m_hierarchicalZones[i];
		  m_hierarchicalZones[i] = m_hierarchicalZones[ zone ];
      ++i;
	  }
  }

  
  
	// Same again for the arrays sweep 2 merged into: flattenZones wants them flat on entry.
	pathfindZoneFlatten(m_groundCliffZones, m_maxZone);
	pathfindZoneFlatten(m_groundWaterZones, m_maxZone);
	pathfindZoneFlatten(m_groundRubbleZones, m_maxZone);
	pathfindZoneFlatten(m_terrainZones, m_maxZone);
	pathfindZoneFlatten(m_crusherZones, m_maxZone);

  //THIS BLOCK IS 20% 
	flattenZones(m_groundCliffZones, m_hierarchicalZones, m_maxZone);
	flattenZones(m_groundWaterZones, m_hierarchicalZones, m_maxZone);
	flattenZones(m_groundRubbleZones, m_hierarchicalZones, m_maxZone);
	flattenZones(m_terrainZones, m_hierarchicalZones, m_maxZone);
	flattenZones(m_crusherZones, m_hierarchicalZones, m_maxZone);


#ifdef DEBUG_QPF
#if defined(DEBUG_LOGGING) 
	endTime64 = Clock_Ticks();
	timeToUpdate = ((double)(endTime64-startTime64) / (double)(freq64));

//	DEBUG_LOG(("Time to calculate zones %f, cells %d\n", timeToUpdate, (globalBounds.hi.x-globalBounds.lo.x)*(globalBounds.hi.y-globalBounds.lo.y)));
  if ( updateSamples < 400 )
  {
    averageTimeToUpdate = ((averageTimeToUpdate * updateSamples) + timeToUpdate) / (updateSamples + 1.0f);
    updateSamples++;
  	DEBUG_LOG(("computing...: %f, \n", averageTimeToUpdate));
  }
  else if ( updateSamples == 400 )
  {
  	DEBUG_LOG((" =============DONE============= Average time to calculate zones: %f, \n", averageTimeToUpdate));
  	DEBUG_LOG(("                                           Percent of baseline : %f, \n", averageTimeToUpdate/0.003335f));
    updateSamples = 777;
#ifdef forceRefreshCalling
    s_stopForceCalling = TRUE;
#endif
  }

#endif
#endif
#if defined _DEBUG || defined _INTERNAL
	if (TheGlobalData->m_debugAI == AI_DEBUG_ZONES) 
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
		RGBColor color;
		memset(&color, 0, sizeof(Color));
		addIcon(NULL, 0, 0, color);
		for( j=0; j<globalBounds.hi.y; j++ )	{
			for( i=0; i<globalBounds.hi.x; i++ )	{
				Int zone = map[i][j].getZone();
				//zone = m_terrainZones[zone];
				//zone = m_groundCliffZones[zone];
				zone = m_hierarchicalZones[zone];

				color.blue = (zone%3) * 0.5f;
				zone = zone/3;
				color.green = (zone%3) * 0.5f;
				zone = zone/3;
				color.red = (zone%3) * 0.5;
				Coord3D pos;
				pos.x = ((Real)i + 0.5f) * PATHFIND_CELL_SIZE_F;
				pos.y = ((Real)j + 0.5f) * PATHFIND_CELL_SIZE_F;
				pos.z = TheTerrainLogic->getLayerHeight( pos.x, pos.y, map[i][j].getLayer() ) + 0.5f;
				addIcon(&pos, PATHFIND_CELL_SIZE_F*0.8f, 500, color);
			}
		}
	}
#endif
	zoneEnd = Clock_Ticks();
	const Real SLOW_ZONES_MS = 10.0f;
	const Real zoneTotalMS = 1000.0f * (Real)(zoneEnd - zoneStart) / (Real)zoneTicksPerSecond;
	if (zoneTotalMS > SLOW_ZONES_MS) {
		DEBUG_LOG(("SLOW ZONES frame %d: %.1fms | cells %.1f | blocks %.1f (%dx%d) | hierarchy %.1f | %d zones, %d allocated\n",
							 TheGameLogic->getFrame(), zoneTotalMS,
							 1000.0f * (Real)(zoneCellsDone - zoneStart) / (Real)zoneTicksPerSecond,
							 1000.0f * (Real)(zoneBlocksDone - zoneCellsDone) / (Real)zoneTicksPerSecond,
							 xCount, yCount,
							 1000.0f * (Real)(zoneEnd - zoneBlocksDone) / (Real)zoneTicksPerSecond,
							 (Int)m_maxZone, (Int)m_zonesAllocated));
	}
	m_nextFrameToCalculateZones = 0xffffffff;
}



/**
 * Update zones where a structure has been added or removed.
 * This can be done by just updating the equivalency arrays, without rezoning the map..
 */
void PathfindZoneManager::updateZonesForModify(PathfindCell **map, PathfindLayer layers[], const IRegion2D &structureBounds, const IRegion2D &globalBounds )
{
	PathProfileInner pfProfile( PF_ZONEMOD );

#ifdef DEBUG_QPF
#if defined(DEBUG_LOGGING) 
	Int64 startTime64;
	double timeToUpdate=0.0f;
	Int64 endTime64,freq64;
	freq64 = Clock_Ticks_Per_Second();
	startTime64 = Clock_Ticks();
#endif
#endif
	IRegion2D bounds = structureBounds;
	bounds.hi.x++;
	bounds.hi.y++;
	if (bounds.hi.x > globalBounds.hi.x) {
		bounds.hi.x = globalBounds.hi.x;
	}
	if (bounds.hi.y > globalBounds.hi.y) {
		bounds.hi.y = globalBounds.hi.y;
	}

	Int xBlock, yBlock;
	for (xBlock = 0; xBlock<m_zoneBlockExtent.x; xBlock++) {
		for (yBlock=0; yBlock<m_zoneBlockExtent.y; yBlock++) {
			IRegion2D blockBounds;
			blockBounds.lo.x = globalBounds.lo.x + xBlock*ZONE_BLOCK_SIZE;
			blockBounds.lo.y = globalBounds.lo.y + yBlock*ZONE_BLOCK_SIZE;
			blockBounds.hi.x = blockBounds.lo.x + ZONE_BLOCK_SIZE - 1; // blockBounds are inclusive.
			blockBounds.hi.y = blockBounds.lo.y + ZONE_BLOCK_SIZE - 1; // blockBounds are inclusive.
			if (blockBounds.hi.x > bounds.hi.x) {
				blockBounds.hi.x = bounds.hi.x;
			}
			if (blockBounds.hi.y > bounds.hi.y) {
				blockBounds.hi.y = bounds.hi.y;
			}
			if (blockBounds.lo.x < bounds.lo.x) {
				blockBounds.lo.x = bounds.lo.x;
			}
			if (blockBounds.lo.y < bounds.lo.y) {
				blockBounds.lo.y = bounds.lo.y;
			}
			if (blockBounds.lo.x>blockBounds.hi.x || blockBounds.lo.y>blockBounds.hi.y) {
				continue;
			}
			m_zoneBlocks[xBlock][yBlock].setInteractsWithBridge(false);
			Int i, j;
			for( j=blockBounds.lo.y; j<=blockBounds.hi.y; j++ )	{
				for( i=blockBounds.lo.x; i<=blockBounds.hi.x; i++ )	{
					PathfindCell *cell = &map[i][j];
					if (cell->getZone()!=UNINITIALIZED_ZONE) continue;

					if (i>blockBounds.lo.x) {
						if (map[i][j].getType() == map[i-1][j].getType()) {
							cell->setZone(map[i-1][j].getZone());
							if (cell->getZone()!=UNINITIALIZED_ZONE) continue;
						}
					}
					if (j>blockBounds.lo.y) {
						if (cell->getType() == map[i][j-1].getType()) {
							cell->setZone(map[i][j-1].getZone());
							if (cell->getZone()!=UNINITIALIZED_ZONE) continue;
						}
						if (i<blockBounds.hi.x) {
							if (typesMatch(*cell, map[i+1][j-1]) &&
									typesMatch(*cell, map[i+1][j])) {
								cell->setZone(map[i+1][j-1].getZone());
								if (cell->getZone()!=UNINITIALIZED_ZONE) continue;
							}
						}
					}
				}
			}
			for( j=blockBounds.hi.y; j>=blockBounds.lo.y; j-- )	{
				for( i=blockBounds.hi.x; i>=blockBounds.lo.x; i-- )	{
					PathfindCell *cell = &map[i][j];
					if (cell->getZone()!=UNINITIALIZED_ZONE) continue;
					if (i<blockBounds.hi.x) {
						if (map[i][j].getType() == map[i+1][j].getType()) {
							cell->setZone(map[i+1][j].getZone());
							if (cell->getZone()!=UNINITIALIZED_ZONE) continue;
						}
					}
					if (j<blockBounds.hi.y) {
						if (cell->getType() == map[i][j+1].getType()) {
							cell->setZone(map[i][j+1].getZone());
							if (cell->getZone()!=UNINITIALIZED_ZONE) continue;
						}
						if (i<blockBounds.hi.x) {
							if (typesMatch(*cell, map[i+1][j+1]) &&
									typesMatch(*cell, map[i+1][j])) {
								cell->setZone(map[i+1][j+1].getZone());
								if (cell->getZone()!=UNINITIALIZED_ZONE) continue;
							}
						}
					}
				}
			}
			//DEBUG_LOG(("Collapsed zones %d\n", m_maxZone));
 		}
	}
#ifdef DEBUG_QPF
#if defined(DEBUG_LOGGING) 
	endTime64 = Clock_Ticks();
	timeToUpdate = ((double)(endTime64-startTime64) / (double)(freq64));
	//DEBUG_LOG(("Time to update zones %f, cells %d\n", timeToUpdate, (globalBounds.hi.x-globalBounds.lo.x)*(globalBounds.hi.y-globalBounds.lo.y)));
#endif
#endif
#if defined _DEBUG || defined _INTERNAL
	if (TheGlobalData->m_debugAI==AI_DEBUG_ZONES) 
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
		RGBColor color;
		memset(&color, 0, sizeof(Color));
		addIcon(NULL, 0, 0, color);
		Int i, j;
		for( j=0; j<globalBounds.hi.y; j++ )	{
			for( i=0; i<globalBounds.hi.x; i++ )	{
				Int zone = map[i][j].getZone();
				//zone = m_terrainZones[zone];
				zone = m_hierarchicalZones[zone];

				color.blue = (zone%3) * 0.5f;
				zone = zone/3;
				color.green = (zone%3) * 0.5f;
				zone = zone/3;
				color.red = (zone%3) * 0.5;
				Coord3D pos;
				pos.x = ((Real)i + 0.5f) * PATHFIND_CELL_SIZE_F;
				pos.y = ((Real)j + 0.5f) * PATHFIND_CELL_SIZE_F;
				pos.z = TheTerrainLogic->getLayerHeight( pos.x, pos.y, map[i][j].getLayer() ) + 0.5f;
				addIcon(&pos, PATHFIND_CELL_SIZE_F*0.8f, 200, color);
			}
		}
	}
#endif

}










//
// Clear the passable flags.
//
void PathfindZoneManager::clearPassableFlags( ) 
{
	if( pfOnWorker() )
	{
		pathfindWorkerAllPassable( FALSE );		// (G105b) a worker search's own flags, all at once
		return;
	}
	Int blockX;
	Int blockY;
	for (blockX = 0; blockX<m_zoneBlockExtent.x; blockX++) {
		for (blockY = 0; blockY<m_zoneBlockExtent.y; blockY++) {
			m_zoneBlocks[blockX][blockY].setPassable(false);
		}
	}
}

//
// Set the passable flags.
//
void PathfindZoneManager::setAllPassable( ) 
{
	if( pfOnWorker() )
	{
		pathfindWorkerAllPassable( TRUE );		// (G105b) a worker search's own flags, all at once
		return;
	}
	Int blockX;
	Int blockY;
	for (blockX = 0; blockX<m_zoneBlockExtent.x; blockX++) {
		for (blockY = 0; blockY<m_zoneBlockExtent.y; blockY++) {
			m_zoneBlocks[blockX][blockY].setPassable(true);
		}
	}
}

//
// Set the passable flag for the block at this location.
//
void PathfindZoneManager::setPassable(Int cellX, Int cellY, Bool passable) 
{
	Int blockX = cellX/ZONE_BLOCK_SIZE;
	Int blockY = cellY/ZONE_BLOCK_SIZE;

	if (blockX<0 || blockX>=m_zoneBlockExtent.x) {
		DEBUG_CRASH(("Invalid block."));
		return;
	}
	if (blockY<0 || blockY>=m_zoneBlockExtent.y) {
		DEBUG_CRASH(("Invalid block."));
		return;
	}
	m_zoneBlocks[blockX][blockY].setPassable(passable);
}

//
// Set the passable flag for the block at this location and the eight blocks around it.
//
void PathfindZoneManager::setPassableWithNeighbors(Int cellX, Int cellY)
{
	Int blockX = cellX/ZONE_BLOCK_SIZE;
	Int blockY = cellY/ZONE_BLOCK_SIZE;

	Int i, j;
	for (i = blockX-1; i <= blockX+1; i++) {
		if (i<0 || i>=m_zoneBlockExtent.x) continue;
		for (j = blockY-1; j <= blockY+1; j++) {
			if (j<0 || j>=m_zoneBlockExtent.y) continue;
			m_zoneBlocks[i][j].setPassable(true);
		}
	}
}

//
// Get the passable flag for the block at this location.
//
Bool PathfindZoneManager::isPassable(Int cellX, Int cellY) const
{
	Int blockX = cellX/ZONE_BLOCK_SIZE;
	Int blockY = cellY/ZONE_BLOCK_SIZE;

	if (blockX<0 || blockX>=m_zoneBlockExtent.x) {
		DEBUG_CRASH(("Invalid block."));
		return false;
	}
	if (blockY<0 || blockY>=m_zoneBlockExtent.y) {
		DEBUG_CRASH(("Invalid block."));
		return false;
	}
	return m_zoneBlocks[blockX][blockY].isPassable();
}

//
// Get the passable flag for the block at this location.
//
Bool PathfindZoneManager::clipIsPassable(Int cellX, Int cellY) const
{
	Int blockX = cellX/ZONE_BLOCK_SIZE;
	Int blockY = cellY/ZONE_BLOCK_SIZE;

	if (blockX<0 || blockX>=m_zoneBlockExtent.x) {
		return false;
	}
	if (blockY<0 || blockY>=m_zoneBlockExtent.y) {
		return false;
	}
	return m_zoneBlocks[blockX][blockY].isPassable();
}

//
// Set the bridge flag for the block at this location.
//
void PathfindZoneManager::setBridge(Int cellX, Int cellY, Bool bridge) 
{
	Int blockX = cellX/ZONE_BLOCK_SIZE;
	Int blockY = cellY/ZONE_BLOCK_SIZE;

	if (blockX<0 || blockX>=m_zoneBlockExtent.x) {
		// DEBUG_CRASH(("Invalid block."));  Bridges can be off the playable grid, so don't crash. jba.
		return;
	}
	if (blockY<0 || blockY>=m_zoneBlockExtent.y) {
		// DEBUG_CRASH(("Invalid block."));  Bridges can be off the playable grid, so don't crash. jba.
		return;
	}
	m_zoneBlocks[blockX][blockY].setInteractsWithBridge(bridge);
}


//
// Set the bridge flag for the block at this location.
//
Bool PathfindZoneManager::interactsWithBridge(Int cellX, Int cellY) const
{
	Int blockX = cellX/ZONE_BLOCK_SIZE;
	Int blockY = cellY/ZONE_BLOCK_SIZE;

	if (blockX<0 || blockX>=m_zoneBlockExtent.x) {
		DEBUG_CRASH(("Invalid block."));
		return false;
	}
	if (blockY<0 || blockY>=m_zoneBlockExtent.y) {
		DEBUG_CRASH(("Invalid block."));
		return false;
	}
	return m_zoneBlocks[blockX][blockY].getInteractsWithBridge();
}


//
// Return the zone at this location.
//
zoneStorageType PathfindZoneManager::getBlockZone(LocomotorSurfaceTypeMask acceptableSurfaces, Bool crusher,Int cellX, Int cellY, PathfindCell **map) const
{
	PathfindCell *cell = &(map[cellX][cellY]); 
	Int blockX = cellX/ZONE_BLOCK_SIZE;
	Int blockY = cellY/ZONE_BLOCK_SIZE;

	if (blockX<0 || blockX>=m_zoneBlockExtent.x) {
		DEBUG_CRASH(("Invalid block."));
		return 0;
	}
	if (blockY<0 || blockY>=m_zoneBlockExtent.y) {
		DEBUG_CRASH(("Invalid block."));
		return 0;
	}
	zoneStorageType zone =  m_zoneBlocks[blockX][blockY].getEffectiveZone(acceptableSurfaces, crusher, cell->getZone());
	if (zone >= m_maxZone) {
		DEBUG_CRASH(("Invalid zone."));
		return UNINITIALIZED_ZONE;
	}
	return zone;
}

//
// Return the zone at this location.
//
zoneStorageType PathfindZoneManager::getEffectiveTerrainZone(zoneStorageType zone) const
{
	return m_hierarchicalZones[m_terrainZones[zone]];
}

//
// Return the zone at this location.
//
zoneStorageType PathfindZoneManager::getEffectiveZone( LocomotorSurfaceTypeMask acceptableSurfaces, 
																										Bool crusher, zoneStorageType zone) const
{
	//DEBUG_ASSERTCRASH(zone, ("Zone not set"));
	if (zone>m_maxZone) {
		DEBUG_CRASH(("Invalid zone"));
		return (0);
	}
	if (zone>m_maxZone) {
		DEBUG_CRASH(("Invalid zone"));
		return (0);
	}
	if (acceptableSurfaces&LOCOMOTORSURFACE_AIR) return 1; // air is all zone 1.

	if ( (acceptableSurfaces&LOCOMOTORSURFACE_GROUND) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_WATER) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_CLIFF)) {
		// Locomotors can go on ground, water & cliff, so all is zone 1.
		return 1; 
	}

	if (crusher) {
		zone = m_crusherZones[zone];
	}

	if ( (acceptableSurfaces&LOCOMOTORSURFACE_GROUND) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_CLIFF)) {
		// Locomotors can go on ground & cliff, so use the ground cliff combiner.
		zone = m_groundCliffZones[zone];
		return zone; 
	}

	if ( (acceptableSurfaces&LOCOMOTORSURFACE_GROUND) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_WATER)) {
		// Locomotors can go on ground & water, so use the ground water combiner.
		zone = m_groundWaterZones[zone];
		return zone; 
	}

	if ( (acceptableSurfaces&LOCOMOTORSURFACE_GROUND) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_RUBBLE)) {
		// Locomotors can go on ground & rubble, so use the ground rubble combiner.
		zone = m_groundRubbleZones[zone];
		return zone; 
	}

	if ( (acceptableSurfaces&LOCOMOTORSURFACE_CLIFF) &&
			(acceptableSurfaces&LOCOMOTORSURFACE_WATER)) {
		// Locomotors can go on ground & cliff, so use the ground cliff combiner.
		DEBUG_CRASH(("Cliff water only locomotor sets not supported yet.")); 
	}
	zone = m_hierarchicalZones[zone];

	return zone;
}
//-------------------- PathfindLayer ----------------------------------------
PathfindLayer::PathfindLayer() : m_blockOfMapCells(NULL), m_layerCells(NULL), m_bridge(NULL),
// Added By Sadullah Nader
// Initializations inserted
m_destroyed(FALSE),
m_height(0),
m_width(0),
m_xOrigin(0),
m_yOrigin(0),
m_zone(0)
//
{
	m_startCell.x = -1;
	m_startCell.y = -1;
	m_endCell.x = -1;
	m_endCell.y = -1;
}

PathfindLayer::~PathfindLayer()  
{
	reset();
}

/**
 * Returns true if the layer is avaialble for use.
 */
void PathfindLayer::reset(void) 
{
	m_bridge = NULL;
	if (m_layerCells) {
		Int i, j;
		for (i=0; i<m_width; i++) {
			for (j=0; j<m_height; j++) {
				PathfindCell *cell = &m_layerCells[i][j];
				cell->reset();
			}
		}
		delete [] m_layerCells;
		m_layerCells = NULL;
	}
	if (m_blockOfMapCells) {
		delete [] m_blockOfMapCells;
		m_blockOfMapCells = NULL;
	}
	m_width = 0;
	m_height = 0;
	m_xOrigin = 0;
	m_yOrigin = 0;	 
	m_startCell.x = -1;
	m_startCell.y = -1;
	m_endCell.x = -1;
	m_endCell.y = -1;
	m_layer = LAYER_GROUND;
}

/**
 * Returns true if the layer is avaialble for use.
 */
Bool PathfindLayer::isUnused(void) 
{
	// Special case - wall layer is built from not a bridge.  jba.
	if (m_layer == LAYER_WALL && m_width>0) return false;

	if (m_bridge==NULL) return true;
	return false;
}



/**
 * Draws debug cell info.
 */
#if defined _DEBUG || defined _INTERNAL
void PathfindLayer::doDebugIcons(void) {
	if (isUnused()) return;
	extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
	// render AI debug information
	{
		Coord3D topLeftCorner;
		RGBColor color;
		color.red = color.green = color.blue = 0;	
		Coord3D center;
		center.x = (m_xOrigin+m_width/2)*PATHFIND_CELL_SIZE_F;
		center.y = (m_yOrigin+m_height/2)*PATHFIND_CELL_SIZE_F;
		center.z = 0;
		Real bridgeHeight = TheTerrainLogic->getLayerHeight(center.x , center.y, m_layer);
		if (m_layer == LAYER_WALL) {
			bridgeHeight = TheAI->pathfinder()->getWallHeight();
		}
		static Int flash = 0;
		flash--;
		if (flash<1) flash = 20;
		if (flash < 10) return;
		Bool showCells = TheGlobalData->m_debugAI==AI_DEBUG_CELLS;
		// show the pathfind grid
		for( int j=0; j<m_height; j++ )
		{
			topLeftCorner.y = (Real)(j+m_yOrigin) * PATHFIND_CELL_SIZE_F;

			for( int i=0; i<m_width; i++ )
			{
				topLeftCorner.x = (Real)(i+m_xOrigin) * PATHFIND_CELL_SIZE_F;
				
				color.red = color.green = color.blue = 0;	
				Bool empty = false;
				Real size = 0.4f;
				const PathfindCell *cell = &m_layerCells[i][j];
				if (cell)
				{
					if (cell->getConnectLayer()==LAYER_GROUND) {
							color.green = 1;
							color.blue = 1;
							empty = false;
					}	else if (cell->getType() == PathfindCell::CELL_IMPASSABLE) {
							color.red = color.green = color.blue = 1;
							size = 0.2f;
							empty = false;
					}	else if (cell->getType() == PathfindCell::CELL_BRIDGE_IMPASSABLE) {
							color.blue = color.red = 1;
							empty = false;
					}	else if (cell->getType() == PathfindCell::CELL_CLIFF) {
							color.red = 1;
							empty = false;
					}	else {
							size = 0.2f;
					}
				}
				if (showCells) {
					empty = true;
					color.red = color.green = color.blue = 0;	
					if (empty && cell) {
						if (cell->getFlags()!=PathfindCell::NO_UNITS) {
							empty = false;
							if (cell->getFlags() == PathfindCell::UNIT_GOAL) {
								color.red = 1;
							}	else if (cell->getFlags() == PathfindCell::UNIT_PRESENT_FIXED) {
								color.green = color.blue = color.red = 1;
							}	else if (cell->getFlags() == PathfindCell::UNIT_PRESENT_MOVING) {
								color.green = 1; 
							}	else {
								color.green = color.red = 1;
							}
						}
					}
				}
				if (!empty) {
					Coord3D loc;
					loc.x = topLeftCorner.x + PATHFIND_CELL_SIZE_F/2.0f;
					loc.y = topLeftCorner.y + PATHFIND_CELL_SIZE_F/2.0f;
					loc.z = bridgeHeight;
					addIcon(&loc, PATHFIND_CELL_SIZE_F*size, 99, color);
				}
			}
		}

	}
}
#endif

/**
 * Sets the bridge & layer number for a layer.
 */
Bool PathfindLayer::init(Bridge *theBridge, PathfindLayerEnum layer)  
{
	if (m_bridge!=NULL) return false;
	m_bridge = theBridge;
	m_layer = layer;
	m_destroyed = false;
	return true;
}

/**
 * Allocates the pathfind cells for the bridge layer.
 */
void PathfindLayer::allocateCells(const IRegion2D *extent)
{
	if (m_bridge == NULL) return;
	Region2D bridgeBounds = *m_bridge->getBounds();
	Int maxX, maxY;
	m_xOrigin = REAL_TO_INT_FLOOR((bridgeBounds.lo.x-PATHFIND_CELL_SIZE/100)/PATHFIND_CELL_SIZE);
	m_yOrigin = REAL_TO_INT_FLOOR((bridgeBounds.lo.y-PATHFIND_CELL_SIZE/100)/PATHFIND_CELL_SIZE);
	m_width = 0;
	m_height = 0;
	maxX = REAL_TO_INT_CEIL((bridgeBounds.hi.x+PATHFIND_CELL_SIZE/100)/PATHFIND_CELL_SIZE);
	maxY = REAL_TO_INT_CEIL((bridgeBounds.hi.y+PATHFIND_CELL_SIZE/100)/PATHFIND_CELL_SIZE);
	// Pad with 1 extra;
	m_xOrigin--;
	m_yOrigin--;
	maxX++;
	maxY++;

	if (m_xOrigin < extent->lo.x) m_xOrigin = extent->lo.x;
	if (m_yOrigin < extent->lo.y) m_yOrigin = extent->lo.y;
	if (maxX > extent->hi.x) maxX = extent->hi.x;
	if (maxY > extent->hi.y) maxY = extent->hi.y;
	if (maxX <= m_xOrigin) return;
	if (maxY <= m_yOrigin) return;
	m_width = maxX - m_xOrigin;
	m_height = maxY - m_yOrigin;

	// Allocate cells.
	// pool[]ify
	m_blockOfMapCells = MSGNEW("PathfindMapCells") PathfindCell[m_width*m_height];
	m_layerCells = MSGNEW("PathfindMapCells") PathfindCellP[m_width];
	Int i;
	for (i=0; i<m_width; i++) {
		m_layerCells[i] = &m_blockOfMapCells[i*m_height];
	}
}

/**
 * Allocates the pathfind cells for the wall bridge layer.
 */
void PathfindLayer::allocateCellsForWallLayer(const IRegion2D *extent, ObjectID *wallPieces, Int numPieces)
{
	DEBUG_ASSERTCRASH(m_layer==LAYER_WALL, ("Wrong layer for wall."));
	if (m_layer != LAYER_WALL) return;
	Region2D bridgeBounds;

	Int i; 
	Bool first = true;
	for (i=0; i<numPieces; i++) {
		Object *obj = TheGameLogic->findObjectByID(wallPieces[i]);
		Region2D objBounds;
		if (obj==NULL) continue;
		obj->getGeometryInfo().get2DBounds(*obj->getPosition(), obj->getOrientation(), objBounds);
		if (first) {
			bridgeBounds = objBounds;
			first = false;
		} else {
			if (bridgeBounds.lo.x>objBounds.lo.x) bridgeBounds.lo.x = objBounds.lo.x;
			if (bridgeBounds.lo.y>objBounds.lo.y) bridgeBounds.lo.y = objBounds.lo.y;
			if (bridgeBounds.hi.x<objBounds.hi.x) bridgeBounds.hi.x = objBounds.hi.x;
			if (bridgeBounds.hi.y<objBounds.hi.y) bridgeBounds.hi.y = objBounds.hi.y;
		}
	}

	Int maxX, maxY;
	m_xOrigin = REAL_TO_INT_FLOOR((bridgeBounds.lo.x-PATHFIND_CELL_SIZE/100)/PATHFIND_CELL_SIZE);
	m_yOrigin = REAL_TO_INT_FLOOR((bridgeBounds.lo.y-PATHFIND_CELL_SIZE/100)/PATHFIND_CELL_SIZE);
	m_width = 0;
	m_height = 0;
	maxX = REAL_TO_INT_CEIL((bridgeBounds.hi.x+PATHFIND_CELL_SIZE/100)/PATHFIND_CELL_SIZE);
	maxY = REAL_TO_INT_CEIL((bridgeBounds.hi.y+PATHFIND_CELL_SIZE/100)/PATHFIND_CELL_SIZE);
	// Pad with 1 extra;
	m_xOrigin--;
	m_yOrigin--;
	maxX++;
	maxY++;

	if (m_xOrigin < extent->lo.x) m_xOrigin = extent->lo.x;
	if (m_yOrigin < extent->lo.y) m_yOrigin = extent->lo.y;
	if (maxX > extent->hi.x) maxX = extent->hi.x;
	if (maxY > extent->hi.y) maxY = extent->hi.y;
	if (maxX <= m_xOrigin) return;
	if (maxY <= m_yOrigin) return;
	m_width = maxX - m_xOrigin;
	m_height = maxY - m_yOrigin;

	// Allocate cells.
	m_blockOfMapCells = MSGNEW("PathfindMapCells") PathfindCell[m_width*m_height];
	m_layerCells = MSGNEW("PathfindMapCells") PathfindCellP[m_width];

	for (i=0; i<m_width; i++) {
		m_layerCells[i] = &m_blockOfMapCells[i*m_height];
	}
}

/**
 * Checks to see if a broken bridge connects 2 zones.
 */
Bool PathfindLayer::connectsZones(PathfindZoneManager *zm, const LocomotorSet& locoSet,
																	Int zone1, Int zone2)
{
	if (!m_destroyed) {
		return false;
	}
	Bool found1 = false;
	Bool found2 = false;
	Int i, j;
	for (i=0; i<m_width; i++) {
		for (j=0; j<m_height; j++) {
			PathfindCell *cell = &m_layerCells[i][j];
			if (cell->getConnectLayer()==LAYER_GROUND) {
					PathfindCell *groundCell = TheAI->pathfinder()->getCell(LAYER_GROUND, i+m_xOrigin, j+m_yOrigin);
					DEBUG_ASSERTCRASH(groundCell, ("Should have cell."));
					if (groundCell) {
						zoneStorageType zone = zm->getEffectiveZone(locoSet.getValidSurfaces(),
							true, groundCell->getZone());
						zone = zm->getEffectiveTerrainZone(zone);
						if (zone == zone1) found1 = true;
						if (zone == zone2) found2 = true;
					}
			}
		}
	}
	return found1 && found2;
}

/**
 * Classifies the pathfind cells for the bridge layer.
 */
void PathfindLayer::classifyCells()
{
	m_startCell.x = -1;
	m_startCell.y = -1;
	m_endCell.x = -1;
	m_endCell.y = -1;
	Int i, j;
	for (i=0; i<m_width; i++) {
		for (j=0; j<m_height; j++) {
			PathfindCell *cell = &m_layerCells[i][j];
			cell->setConnectLayer(LAYER_INVALID);
			cell->setLayer(m_layer);
			classifyLayerMapCell(i+m_xOrigin, j+m_yOrigin, cell, m_bridge);	
		}
		BridgeInfo info;
		m_bridge->getBridgeInfo(&info);
		Coord3D bridgeDir = info.to;
		bridgeDir.x -= info.from.x;
		bridgeDir.y -= info.from.y;
		bridgeDir.z -= info.from.z;
		bridgeDir.normalize();
		bridgeDir.x *= PATHFIND_CELL_SIZE_F*0.7f;
		bridgeDir.y *= PATHFIND_CELL_SIZE_F*0.7f;

		m_startCell.x = REAL_TO_INT_FLOOR((info.from.x-bridgeDir.x) / PATHFIND_CELL_SIZE_F);
		m_startCell.y = REAL_TO_INT_FLOOR((info.from.y-bridgeDir.y) / PATHFIND_CELL_SIZE_F);
		m_endCell.x = REAL_TO_INT_FLOOR((info.to.x+bridgeDir.x) / PATHFIND_CELL_SIZE_F);
		m_endCell.y = REAL_TO_INT_FLOOR((info.to.y+bridgeDir.y) / PATHFIND_CELL_SIZE_F);
	}	
	if (m_destroyed) {
		Int i, j;
		for (i=0; i<m_width; i++) {
			for (j=0; j<m_height; j++) {
				PathfindCell *cell = &m_layerCells[i][j];
				if (cell->getConnectLayer() == LAYER_GROUND) {
					PathfindCell *groundCell = TheAI->pathfinder()->getCell(LAYER_GROUND, i+m_xOrigin, j+m_yOrigin);
					DEBUG_ASSERTCRASH(groundCell, ("Should have cell."));
					if (groundCell) {
						DEBUG_ASSERTCRASH(groundCell->getConnectLayer()==m_layer, ("Should connect to this layer.jba."));
						groundCell->setConnectLayer(LAYER_INVALID); // disconnect it.
					}
				}
				cell->setType(PathfindCell::CELL_BRIDGE_IMPASSABLE);
			}
		}
	}
}

/**
 * Classifies the pathfind cells for the wall bridge layer.
 */
void PathfindLayer::classifyWallCells(ObjectID *wallPieces, Int numPieces)
{
	DEBUG_ASSERTCRASH(m_layer==LAYER_WALL, ("Wrong layer for wall."));
	if (m_layer != LAYER_WALL) return;
	if (m_layerCells == NULL) return;

	Int i, j;
	for (i=0; i<m_width; i++) {
		for (j=0; j<m_height; j++) {
			PathfindCell *cell = &m_layerCells[i][j];
			cell->setConnectLayer(LAYER_INVALID);
			cell->setLayer(m_layer);
			classifyWallMapCell(i+m_xOrigin, j+m_yOrigin, cell, wallPieces, numPieces);	
			cell->setPinched(false);
		}
	}
	if (m_destroyed) {
		Int i, j;
		for (i=0; i<m_width; i++) {
			for (j=0; j<m_height; j++) {
				PathfindCell *cell = &m_layerCells[i][j];
				if (cell->getConnectLayer() == LAYER_GROUND) {
					PathfindCell *groundCell = TheAI->pathfinder()->getCell(LAYER_GROUND, i+m_xOrigin, j+m_yOrigin);
					DEBUG_ASSERTCRASH(groundCell, ("Should have cell."));
					if (groundCell) {
						DEBUG_ASSERTCRASH(groundCell->getConnectLayer()==m_layer, ("Should connect to this layer.jba."));
						groundCell->setConnectLayer(LAYER_INVALID); // disconnect it.
					}
				}
				cell->setType(PathfindCell::CELL_IMPASSABLE);
			}
		}
	}

	// Tighten up 1 cell.
	for (i=1; i<m_width-1; i++) {
		for (j=1; j<m_height-1; j++) {
			PathfindCell *cell = &m_layerCells[i][j];
			Int k, l;
			for (k=i-1; k<i+2; k++) {
				for (l=j-1; l<j+2; l++) {
					PathfindCell *adjacentCell = &m_layerCells[k][l];
					if (adjacentCell->getType() != PathfindCell::CELL_CLEAR) {
						cell->setPinched(true);
					}
				}
			}
		}
	}
	for (i=0; i<m_width; i++) {
		for (j=0; j<m_height; j++) {
			PathfindCell *cell = &m_layerCells[i][j];
			if (cell->getPinched() && cell->getType() == PathfindCell::CELL_CLEAR) {
				cell->setType(PathfindCell::CELL_CLIFF);
			}
			cell->setPinched(false);
		}
	}
}

/**
 * Relassifies the pathfind cells for the destroyed bridge layer.
 */
Bool PathfindLayer::setDestroyed(Bool destroyed)
{
	if (destroyed == m_destroyed) return false;
	
	m_destroyed = destroyed;
	classifyCells();

	return true;
}

/**
 * Copies m_zone into the zone for all the member cells.
 */
void PathfindLayer::applyZone( void )
{
	Int i, j;
	for (i=0; i<m_width; i++) {
		for (j=0; j<m_height; j++) {
			PathfindCell *cell = &m_layerCells[i][j];
			cell->setZone(m_zone);
		}
	}
}


/**
 * Return the bridge's object id.
 */
ObjectID PathfindLayer::getBridgeID(void)
{
	return m_bridge->peekBridgeInfo()->bridgeObjectID;
}

/**
 * Return the cell at the index location.
 */
PathfindCell *PathfindLayer::getCell(Int x, Int y)
{
	DEBUG_ASSERTCRASH(m_layerCells, ("no data in layer, why get cells?"));
	if (m_layerCells==NULL) {
		return NULL;
	}
	x -= m_xOrigin;
	y -= m_yOrigin;
	if (x<0 || x>=m_width) return NULL;
	if (y<0 || y>=m_height) return NULL;
	PathfindCell *cell = &m_layerCells[x][y];
	if (cell->getType() == PathfindCell::CELL_IMPASSABLE) {
		return NULL; // Impassable cells are ignored.
	}
	return cell;
}



/**
 * Classify the given map cell as clear, or not, etc.
 */
void PathfindLayer::classifyLayerMapCell( Int i, Int j , PathfindCell *cell, Bridge *theBridge)
{
	Coord3D topLeftCorner, bottomRightCorner;

	topLeftCorner.y = (Real)j * PATHFIND_CELL_SIZE_F;
	bottomRightCorner.y = topLeftCorner.y + PATHFIND_CELL_SIZE_F;

	topLeftCorner.x = (Real)i * PATHFIND_CELL_SIZE_F;
	bottomRightCorner.x = topLeftCorner.x + PATHFIND_CELL_SIZE_F;


	Int bridgeCount = 0;
	Coord3D pt;
	if (theBridge->isPointOnBridge(&topLeftCorner) ) {
		bridgeCount++;
	}
	pt = topLeftCorner;
	pt.y = bottomRightCorner.y;
	if (theBridge->isPointOnBridge(&pt) ) {
		bridgeCount++;
	}
	if (theBridge->isPointOnBridge(&bottomRightCorner) ) {
		bridgeCount++;
	}
	pt = topLeftCorner;
	pt.x = bottomRightCorner.x;
	if (theBridge->isPointOnBridge(&pt) ) {
		bridgeCount++;
	}
	cell->reset( );
	cell->setLayer(m_layer);
	cell->setType(PathfindCell::CELL_IMPASSABLE);
	if (bridgeCount == 4) {
		cell->setType(PathfindCell::CELL_CLEAR);
	} else {
		if (bridgeCount!=0) {
			cell->setType(PathfindCell::CELL_BRIDGE_IMPASSABLE); // it's off the bridge.
		}
		
		// check against the end lines.

		Region2D cellBounds;
		cellBounds.lo.x = topLeftCorner.x;
		cellBounds.lo.y = topLeftCorner.y;
		cellBounds.hi.x = bottomRightCorner.x;
		cellBounds.hi.y = bottomRightCorner.y;

		if (m_bridge->isCellOnSide(&cellBounds)) {
			cell->setType(PathfindCell::CELL_BRIDGE_IMPASSABLE);
		} else {
			if (m_bridge->isCellOnEnd(&cellBounds)) {
				cell->setType(PathfindCell::CELL_CLEAR);
			}
			if (m_bridge->isCellEntryPoint(&cellBounds)) {
				cell->setType(PathfindCell::CELL_CLEAR);
				cell->setConnectLayer(LAYER_GROUND);
				PathfindCell *groundCell = TheAI->pathfinder()->getCell(LAYER_GROUND, i, j );
				groundCell->setConnectLayer(cell->getLayer());
			}
		}
	}
	Coord3D center = topLeftCorner;
	center.x += PATHFIND_CELL_SIZE/2;
	center.y += PATHFIND_CELL_SIZE/2;
	if (cell->getType()!=PathfindCell::CELL_IMPASSABLE) {
		if (!(cell->getConnectLayer()==LAYER_GROUND) ) {
			// Check for bridge clearance.  If the ground isn't 1 pathfind cells below, mark impassable.
			Real groundHeight = TheTerrainLogic->getLayerHeight( center.x, center.y, LAYER_GROUND );
			Real bridgeHeight = theBridge->getBridgeHeight( &center, NULL );
			if (groundHeight+LAYER_Z_CLOSE_ENOUGH_F > bridgeHeight) {
				PathfindCell *groundCell = TheAI->pathfinder()->getCell(LAYER_GROUND,i, j);
				if (!(groundCell->getType()==PathfindCell::CELL_OBSTACLE)) {
					groundCell->setType(PathfindCell::CELL_BRIDGE_IMPASSABLE);
				}
			}
		}
	}
	return;
}


Bool PathfindLayer::isPointOnWall(ObjectID *wallPieces, Int numPieces, const Coord3D *pt)
{
	Int i; 
	for (i=0; i<numPieces; i++) {
		Object *obj = TheGameLogic->findObjectByID(wallPieces[i]);
		if (obj==NULL) continue;
		Real major = obj->getGeometryInfo().getMajorRadius();
		Real minor = (obj->getGeometryInfo().getGeomType() == GEOMETRY_SPHERE) ? obj->getGeometryInfo().getMajorRadius() : obj->getGeometryInfo().getMinorRadius();

		Real c = (Real)Cos(-obj->getOrientation());
		Real s = (Real)Sin(-obj->getOrientation());

		// convert to a delta relative to rect ctr
		Real ptx = pt->x - obj->getPosition()->x;
		Real pty = pt->y - obj->getPosition()->y;

		// inverse-rotate it to the right coord system
		Real ptx_new = (Real)fabs(ptx*c - pty*s);
		Real pty_new = (Real)fabs(ptx*s + pty*c);

		if (ptx_new <= major && pty_new <= minor)
		{
			return true;
		}
	}
	return false;
}


/**
 * Classify the given map cell as clear, or not, etc.
 */
void PathfindLayer::classifyWallMapCell( Int i, Int j , PathfindCell *cell, ObjectID *wallPieces, Int numPieces)
{
	Coord3D topLeftCorner, bottomRightCorner;

	topLeftCorner.y = (Real)j * PATHFIND_CELL_SIZE_F;
	bottomRightCorner.y = topLeftCorner.y + PATHFIND_CELL_SIZE_F;

	topLeftCorner.x = (Real)i * PATHFIND_CELL_SIZE_F;
	bottomRightCorner.x = topLeftCorner.x + PATHFIND_CELL_SIZE_F;


	Int bridgeCount = 0;
	Coord3D pt;
	if (isPointOnWall(wallPieces, numPieces, &topLeftCorner) ) {
		bridgeCount++;
	}
	pt = topLeftCorner;
	pt.y = bottomRightCorner.y;
	if (isPointOnWall(wallPieces, numPieces, &pt) ) {
		bridgeCount++;
	}
	if (isPointOnWall(wallPieces, numPieces, &bottomRightCorner) ) {
		bridgeCount++;
	}
	pt = topLeftCorner;
	pt.x = bottomRightCorner.x;
	if (isPointOnWall(wallPieces, numPieces, &pt) ) {
		bridgeCount++;
	}
	cell->reset( );
	cell->setLayer(m_layer);
	cell->setType(PathfindCell::CELL_IMPASSABLE);
	if (bridgeCount == 4) {
		cell->setType(PathfindCell::CELL_CLEAR);
	} else {
		if (bridgeCount!=0) {
			cell->setType(PathfindCell::CELL_BRIDGE_IMPASSABLE); // it's off the bridge.
		}
		
	}
}

//----------------------- Pathfinder ---------------------------------------

Pathfinder::Pathfinder( void ) :m_map(NULL),
	m_clearance(NULL), m_clearanceDirty(true), m_clearanceFrame(0),
	m_clearanceAhead(NULL), m_clearanceAheadOf(0), m_clearanceAheadReady(FALSE),		// (G391)
	m_seaCells(NULL),		// (G461)
	m_loadedSeaTop(0), m_seaStatePending(FALSE),		// (G574)
	m_traffic(NULL), m_trafficCells(NULL), m_numTrafficCells(0), m_trafficDecayFrame(0),
	m_claims(NULL), m_claimTouch(NULL),
	m_flowCosts(false), m_flowSpeed(0), m_flowNow(0), m_flowNowBucket(0),
	m_queueOwnerID(INVALID_ID),
	m_parallel(NULL), m_psApply(NULL), m_putOff(INVALID_ID),
	m_betweenFrame(0xFFFFFFFFu), m_betweenReady(FALSE)		// (G129)
{
	debugPath = NULL;
	m_unitMarksPending = FALSE;
	m_infoCellsLoaded = FALSE;
	m_mapStatePending = FALSE;
	m_search.owner = INVALID_ID;
	m_search.done = FALSE;
	m_search.claimed = FALSE;
	m_search.result = NULL;
	m_search.cellCap = 0;
	PathfindCellInfo::allocateCellInfos();
	reset();
}

Pathfinder::~Pathfinder( void )
{
	freeParallelRooms();
	PathfindCellInfo::releaseCellInfos();
	freeFlowMaps();
}

//----------------------------------------------------------------------------------------------------------
//                                       The flow model
//
// See the block comment in AIPathfind.h for what the three maps are and why.  Everything below is
// integer arithmetic over inputs both machines in a network game already agree on - the classified
// map, which unit was blocked on which frame, and the paths the pathfinder itself handed out - so
// it costs the same cells in the same order everywhere.
//----------------------------------------------------------------------------------------------------------

/* The wall-hug charge.  `slack` is how much room the body has past what it needs; at zero the cell
	 is exactly as tight as the body and the step costs PF_WALLHUG_NUM/DEN extra, and the charge
	 falls away as the square of the remaining band so open ground is free and merely-narrow ground
	 is nearly free.  A linear falloff was the first version and it taxed half the map. */
Int Pathfinder_wallHugCost( Int baseCost, Int clearance, Int needClearance )
{
	Int slack = clearance - needClearance;
	if (slack >= PF_CLEARANCE_SOFT) return 0;
	if (slack < 0) slack = 0;
	Int nearness = ((PF_CLEARANCE_SOFT - slack) * 256) / PF_CLEARANCE_SOFT;		// 256 at the wall
	Int squared = (nearness * nearness) >> 8;																	// still in 256ths
	return (baseCost * PF_WALLHUG_NUM * squared) / (PF_WALLHUG_DEN * 256);
}

/* The traffic charge, capped.  An uncapped one is what makes a search balloon: the heuristic knows
	 nothing about it, so every cost it cannot see costs cells expanded, and a queue that prices at
	 ten times a step sends the search round the whole map looking for the road that is not there. */
Int Pathfinder_trafficCost( Int baseCost, Int traffic )
{
	if (traffic <= 0) return 0;
	if (traffic > PF_TRAFFIC_FULL) traffic = PF_TRAFFIC_FULL;
	return (baseCost * PF_TRAFFIC_NUM * traffic) / (PF_TRAFFIC_DEN * PF_TRAFFIC_FULL);
}

/* The crossing charge.  Weight arrives in halves because a claim spills either side of its own
	 bucket at half strength; four whole units wanting one cell at one moment is as bad as it gets. */
Int Pathfinder_crossingCost( Int baseCost, Int claimHalves )
{
	Int units = claimHalves / 2;
	if (units <= 0) return 0;
	if (units > PF_CLAIM_UNITS_MAX) units = PF_CLAIM_UNITS_MAX;
	return (baseCost * PF_CROSSING_NUM * units) / PF_CROSSING_DEN;
}

/* The turn charge.  See PF_TURN_CAP_STEP for why this is a per-chassis number and not the flat
	 4/8/16 retail pays, and why the two caps differ. */
Int Pathfinder_turnCost( Real radians, Int chassis, Int cap )
{
	if (chassis <= 0 || radians <= 0.0f)
		return 0;
	Int cost = REAL_TO_INT_FLOOR( radians * (Real)chassis );
	if (cost > cap) cost = cap;
	return cost;
}

/* Lanes across the band.  Both of these are the whole of the lane arithmetic and neither of them
	 touches the map, so the tests can check the edges - a band with no width, a body already outside
	 it, a lane hard against a wall - without standing a Pathfinder up. */

/// The 5% at either end is kept clear: a lane exactly on the edge is a lane in the terrain.
static const Real LANE_MIN = 0.05f;
static const Real LANE_MAX = 0.95f;

/* Half is the route's centre line, not the middle of whatever room was found.

	 Stretching one straight line from the left wall to the right wall makes half of a lopsided band
	 mean "the middle of the free ground", which walks a unit with no opinion sideways every time the
	 terrain is uneven on one side.  With the probe reaching sixteen cells that is up to seventy-five
	 feet off its own route for a unit that was never given a lane at all, and it cost 10% more time
	 spent blocked over twelve matches - measured, and the reason the two sides are now scaled
	 separately.  Each half of the band is its own scale and they meet at the centre. */
Real Pathfinder_laneFraction( Real lateral, Real leftExtent, Real rightExtent )
{
	Real u = 0.5f;
	if (lateral > 0.0f && leftExtent > 0.001f)
		u = 0.5f + 0.5f * (lateral / leftExtent);
	else if (lateral < 0.0f && rightExtent > 0.001f)
		u = 0.5f + 0.5f * (lateral / rightExtent);

	if (u < LANE_MIN) u = LANE_MIN;
	if (u > LANE_MAX) u = LANE_MAX;
	return u;
}

Real Pathfinder_laneOffset( Real u, Real leftExtent, Real rightExtent )
{
	return (u >= 0.5f) ? (u - 0.5f) * 2.0f * leftExtent
										 : (u - 0.5f) * 2.0f * rightExtent;
}

/**
 * The widest half-band laneExtent can ever report: it probes PF_LANE_PROBE_CELLS cells sideways and
 * stops there whatever the ground does.  A lane handed down from outside is measured against this,
 * so it can be stated in feet without knowing which piece of road the unit will be standing on.
 */
Real Pathfinder_laneReference( void )
{
	return PATHFIND_CELL_SIZE_F * (Real)PF_LANE_PROBE_CELLS;
}

/**
 * Where a member of a group sits across the band, given how far left of the centre line it wants to
 * ride in world units.
 *
 * The previous version divided by the group's own width, which made the answer say nothing about
 * distance: twenty-five tanks parked in a tight blob have a half width of thirty feet, so the whole
 * selection mapped into thirty feet of band and every one of them was on top of every other.  A
 * fixed reference means the caller can space members by their own size and have it survive.
 */
Real Pathfinder_groupLane( Real lateral )
{
	Real u = 0.5f + 0.5f * (lateral / Pathfinder_laneReference());
	if (u < LANE_MIN) u = LANE_MIN;
	if (u > LANE_MAX) u = LANE_MAX;
	return u;
}

/**
 * How much of the lane survives this far from the end of the route.
 *
 * The band has to be shut before the goal rather than at it.  A ramp reaching zero exactly at the
 * end leaves a unit riding seventy feet out still twenty feet out when it stops, so a group sent
 * to one point arrives as a line across it instead of a huddle on it.
 */
Real Pathfinder_laneTaper( Real remaining )
{
	const Real taper = PATHFIND_CELL_SIZE_F * (Real)PF_LANE_TAPER_CELLS;
	const Real close = PATHFIND_CELL_SIZE_F * (Real)PF_LANE_CLOSE_CELLS;

	if (remaining <= close) return 0.0f;
	if (remaining >= taper) return 1.0f;
	return (remaining - close) / (taper - close);
}

/// Is this cell one no ground unit can stand in?  Rubble counts as ground: crushers drive over it.
static Bool clearanceBlocks( const PathfindCell *cell )
{
	if (cell == NULL) return true;
	PathfindCell::CellType t = cell->getType();
	return (t != PathfindCell::CELL_CLEAR && t != PathfindCell::CELL_RUBBLE);
}

void Pathfinder::allocateFlowMaps( void )
{
	freeFlowMaps();
	Int cells = (m_extent.hi.x+1) * (m_extent.hi.y+1);
	if (cells <= 0) return;
	m_clearance = MSGNEW("PathfindFlowMaps") UnsignedByte[cells];
	m_traffic = MSGNEW("PathfindFlowMaps") UnsignedByte[cells];
	m_claimTouch = MSGNEW("PathfindFlowMaps") UnsignedShort[cells];
	m_trafficCells = MSGNEW("PathfindFlowMaps") Int[PF_TRAFFIC_CELLS];
	m_claims = MSGNEW("PathfindFlowMaps") PathClaim[PF_CLAIM_TABLE_SIZE];
	memset(m_clearance, 0, cells*sizeof(UnsignedByte));
	memset(m_traffic, 0, cells*sizeof(UnsignedByte));
	memset(m_claimTouch, 0, cells*sizeof(UnsignedShort));
	m_numTrafficCells = 0;
	m_trafficDecayFrame = 0;
	m_clearanceFrame = 0;
	m_clearanceDirty = true;
	resetClaims();
}

void Pathfinder::freeFlowMaps( void )
{
	if (m_clearance) { delete [] m_clearance; m_clearance = NULL; }
	if (m_clearanceAhead) { delete [] m_clearanceAhead; m_clearanceAhead = NULL; }		// (G391)
	m_clearanceAheadReady = FALSE;
	if (m_traffic) { delete [] m_traffic; m_traffic = NULL; }
	if (m_claimTouch) { delete [] m_claimTouch; m_claimTouch = NULL; }
	if (m_trafficCells) { delete [] m_trafficCells; m_trafficCells = NULL; }
	if (m_claims) { delete [] m_claims; m_claims = NULL; }
	m_numTrafficCells = 0;
}

/**
 * Rebuild the clearance field.
 *
 * A chamfer distance transform, which is two linear passes over the map and no queue at all: the
 * forward pass carries the distance down and right, the backward pass carries it up and left, and
 * 5/7 is the integer stand-in for 1 and sqrt(2) that keeps the whole thing in bytes.  A breadth
 * first search would give the same answer for several times the work.
 */
/* (G85) The two passes below as a function of the map, writing where it is told: buildClearance's own walk,
	 unchanged, and the reference a check compares the helpers' answer with. */
static void clearanceTwoPass( PathfindCell **map, UnsignedByte *clearance, Int w, Int h )
{
	Int x, y;
	UnsignedByte *m_clearance = clearance;		// the walk below as it was written, on the field it is given
	PathfindCell **m_map = map;

	// seed: an impassable cell has no room at all, everything else starts at the ceiling
	for (x = 0; x < w; x++) {
		UnsignedByte *col = &m_clearance[x*h];
		for (y = 0; y < h; y++) {
			col[y] = clearanceBlocks(&m_map[x][y]) ? 0 : (UnsignedByte)PF_CLEARANCE_MAX;
		}
	}

	// the map edge is a wall as far as a body is concerned
	for (x = 0; x < w; x++) { m_clearance[x*h] = 0; m_clearance[x*h + h-1] = 0; }
	for (y = 0; y < h; y++) { m_clearance[y] = 0; m_clearance[(w-1)*h + y] = 0; }

	#define CLEAR_RELAX(dst, src, add) \
		do { Int cand = (Int)(src) + (add); if (cand < (Int)(dst)) (dst) = (UnsignedByte)cand; } while(0)

	for (x = 1; x < w-1; x++) {
		UnsignedByte *col = &m_clearance[x*h];
		const UnsignedByte *west = &m_clearance[(x-1)*h];
		for (y = 1; y < h-1; y++) {
			if (col[y] == 0) continue;
			CLEAR_RELAX(col[y], col[y-1], PF_CLEARANCE_ORTHO);
			CLEAR_RELAX(col[y], west[y], PF_CLEARANCE_ORTHO);
			CLEAR_RELAX(col[y], west[y-1], PF_CLEARANCE_DIAG);
			CLEAR_RELAX(col[y], west[y+1], PF_CLEARANCE_DIAG);
		}
	}
	for (x = w-2; x >= 1; x--) {
		UnsignedByte *col = &m_clearance[x*h];
		const UnsignedByte *east = &m_clearance[(x+1)*h];
		for (y = h-2; y >= 1; y--) {
			if (col[y] == 0) continue;
			CLEAR_RELAX(col[y], col[y+1], PF_CLEARANCE_ORTHO);
			CLEAR_RELAX(col[y], east[y], PF_CLEARANCE_ORTHO);
			CLEAR_RELAX(col[y], east[y+1], PF_CLEARANCE_DIAG);
			CLEAR_RELAX(col[y], east[y-1], PF_CLEARANCE_DIAG);
		}
	}
	#undef CLEAR_RELAX
}

/* (G85) A tall map's clearance field on the logic's helpers, the same bytes.  The field is the chamfer distance
	 (5 a step, 7 a diagonal) to the nearest cell no body stands on, or the map's edge, capped at
	 PF_CLEARANCE_MAX: the two passes give exactly that.  A distance under the cap reaches at most
	 CLEAR_HALO cells, and the shortest way to it stays inside the box between the two cells.  So each strip of
	 columns runs the same two passes on its own columns and CLEAR_HALO more on each side, and its own columns
	 come out as the whole map's walk gives them; the halo's are thrown away.  On Hotstepper the one-thread walk
	 over 2.7 million cells came round every second of a big match, whenever a building went up or down. */
enum { CLEAR_STRIPS = 8, CLEAR_HALO = ( PF_CLEARANCE_MAX + PF_CLEARANCE_ORTHO - 1 ) / PF_CLEARANCE_ORTHO };
static std::vector<UnsignedByte> s_clearWindow[ CLEAR_STRIPS ];

struct ClearanceJob
{
	PathfindCell **map;
	UnsignedByte *field;
	Int w, h;
};

static void clearanceStripJob( Int index, void *context )
{
	const ClearanceJob &c = *(const ClearanceJob *)context;
	const Int w = c.w, h = c.h;
	const Int core0 = (Int)( ( (Int64)w * index ) / CLEAR_STRIPS );
	const Int core1 = (Int)( ( (Int64)w * ( index + 1 ) ) / CLEAR_STRIPS ) - 1;
	if (core1 < core0) return;
	const Int a = core0 - CLEAR_HALO > 0 ? core0 - CLEAR_HALO : 0;
	const Int b = core1 + CLEAR_HALO < w - 1 ? core1 + CLEAR_HALO : w - 1;
	UnsignedByte *win = &s_clearWindow[ index ][ 0 ];
	Int x, y;
	// seed, and the map's edge a wall, as the whole-map walk does
	for (x = a; x <= b; x++) {
		UnsignedByte *col = &win[(x-a)*h];
		for (y = 0; y < h; y++)
			col[y] = clearanceBlocks(&c.map[x][y]) ? 0 : (UnsignedByte)PF_CLEARANCE_MAX;
		col[0] = 0;
		col[h-1] = 0;
		if (x == 0 || x == w-1)
			for (y = 0; y < h; y++) col[y] = 0;
	}

	#define CLEAR_RELAX(dst, src, add) \
		do { Int cand = (Int)(src) + (add); if (cand < (Int)(dst)) (dst) = (UnsignedByte)cand; } while(0)

	for (x = a; x <= b; x++) {
		if (x == 0 || x == w-1) continue;
		UnsignedByte *col = &win[(x-a)*h];
		const UnsignedByte *west = x > a ? &win[(x-1-a)*h] : NULL;
		for (y = 1; y < h-1; y++) {
			if (col[y] == 0) continue;
			CLEAR_RELAX(col[y], col[y-1], PF_CLEARANCE_ORTHO);
			if (west) {
				CLEAR_RELAX(col[y], west[y], PF_CLEARANCE_ORTHO);
				CLEAR_RELAX(col[y], west[y-1], PF_CLEARANCE_DIAG);
				CLEAR_RELAX(col[y], west[y+1], PF_CLEARANCE_DIAG);
			}
		}
	}
	for (x = b; x >= a; x--) {
		if (x == 0 || x == w-1) continue;
		UnsignedByte *col = &win[(x-a)*h];
		const UnsignedByte *east = x < b ? &win[(x+1-a)*h] : NULL;
		for (y = h-2; y >= 1; y--) {
			if (col[y] == 0) continue;
			CLEAR_RELAX(col[y], col[y+1], PF_CLEARANCE_ORTHO);
			if (east) {
				CLEAR_RELAX(col[y], east[y], PF_CLEARANCE_ORTHO);
				CLEAR_RELAX(col[y], east[y+1], PF_CLEARANCE_DIAG);
				CLEAR_RELAX(col[y], east[y-1], PF_CLEARANCE_DIAG);
			}
		}
	}
	#undef CLEAR_RELAX

	// the strip's own columns into the field
	for (x = core0; x <= core1; x++)
		memcpy( &c.field[x*h], &win[(x-a)*h], h );
}

Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );		// GameLogic.cpp

void Pathfinder::layClearance( UnsignedByte *field )
{
	if (field == NULL || m_map == NULL) return;
	const Int h = m_extent.hi.y + 1;
	const Int w = m_extent.hi.x + 1;
	const Int64 t0 = Clock_Ticks();
	if (g_pfWideZones && w > 2 && h > 2)
	{
		for (Int s = 0; s < CLEAR_STRIPS; ++s) {
			const Int core0 = (Int)( ( (Int64)w * s ) / CLEAR_STRIPS );
			const Int core1 = (Int)( ( (Int64)w * ( s + 1 ) ) / CLEAR_STRIPS ) - 1;
			const Int a = core0 - CLEAR_HALO > 0 ? core0 - CLEAR_HALO : 0;
			const Int b = core1 + CLEAR_HALO < w - 1 ? core1 + CLEAR_HALO : w - 1;
			const size_t need = (size_t)( b - a + 1 > 0 ? b - a + 1 : 1 ) * h;
			if (s_clearWindow[ s ].size() < need)
				s_clearWindow[ s ].resize( need );		// sized here: a job does not allocate
		}
		ClearanceJob job;
		job.map = m_map;
		job.field = field;
		job.w = w;
		job.h = h;
		LogicJobs::parallel_for( CLEAR_STRIPS, 1, clearanceStripJob, &job );
		// "88:1": the whole-map walk beside it, every byte compared (a test, never in a match)
		static Int s_check = -1;
		if (s_check < 0)
			s_check = GameLogic_autoTestCode( 88, NULL ) ? 1 : 0;
		if (s_check)
		{
			std::vector<UnsignedByte> reference( (size_t)w * h );
			clearanceTwoPass( m_map, &reference[0], w, h );
			Int differ = 0;
			for (size_t i = 0; i < reference.size(); ++i)
				if (reference[i] != field[i])
					++differ;
			DEBUG_LOG(("CLEARANCE CHECK frame %u: %d of %d cells differ from the one-thread walk\n",
				TheGameLogic ? TheGameLogic->getFrame() : 0, differ, w * h));
		}
	}
	else
		clearanceTwoPass( m_map, field, w, h );
	const Int64 freq = Clock_Ticks_Per_Second();
	const Real ms = freq > 0 ? 1000.0f * (Real)( Clock_Ticks() - t0 ) / (Real)freq : 0.0f;
	if (ms > 5.0f)
		DEBUG_LOG(("SLOW CLEARANCE frame %u: %.1f ms for %d x %d cells%s\n", TheGameLogic ? TheGameLogic->getFrame() : 0, ms, w, h,
			g_pfWideZones ? " on the helpers" : ""));
}

void Pathfinder::buildClearance( void )
{
	if (m_clearance == NULL || m_map == NULL) return;
	layClearance( m_clearance );
	m_clearanceAheadReady = FALSE;		// (G391) this one is the field now
	m_clearanceDirty = false;
	m_clearanceFrame = TheGameLogic ? TheGameLogic->getFrame() : 0;
}

void Pathfinder::updateClearanceIfDirty( void )
{
	if (!m_clearanceDirty || m_clearance == NULL) return;
	UnsignedInt now = TheGameLogic->getFrame();
	if (now - m_clearanceFrame < PF_CLEARANCE_REBUILD_FRAMES) return;
	if (m_clearanceAheadReady && m_clearanceAhead != NULL && m_clearanceAheadOf == g_pfKindChanges)
	{
		// (G391) laid before this tick, and no cell has become another kind of cell since: the same field, byte for byte
		static Int s_check = -1;
		if (s_check < 0)
			s_check = GameLogic_autoTestCode( 88, NULL ) ? 1 : 0;
		if (s_check)		// "88:1": beside the walk now
		{
			const size_t cells = (size_t)( m_extent.hi.x + 1 ) * ( m_extent.hi.y + 1 );
			std::vector<UnsignedByte> reference( cells );
			layClearance( &reference[0] );
			DEBUG_LOG(("CLEARANCE AHEAD CHECK frame %u: %s\n", now, memcmp( &reference[0], m_clearanceAhead, cells ) == 0 ? "the same" : "ANOTHER FIELD"));
		}
		UnsignedByte *old = m_clearance;
		m_clearance = m_clearanceAhead;
		m_clearanceAhead = old;
		m_clearanceAheadReady = FALSE;
		m_clearanceDirty = false;
		m_clearanceFrame = now;
		return;
	}
	buildClearance();
}

/** (G391) The rebuild the next tick is due for, in the pause before it: 4.7 of the tick's 33 ms, every 30th tick of a big match.  The walk
	* reads what kind of cell each cell is and nothing else, and the tick takes it only if none has changed since. */
void Pathfinder::readyClearanceBetweenTicks( void )
{
	m_clearanceAheadReady = FALSE;
	if (!worksBetweenTicks() || !m_clearanceDirty || m_clearance == NULL || m_map == NULL)
		return;
	if (TheGameLogic->getFrame() - m_clearanceFrame < PF_CLEARANCE_REBUILD_FRAMES)
		return;
	if (m_clearanceAhead == NULL)
		m_clearanceAhead = MSGNEW("PathfindFlowMaps") UnsignedByte[ (size_t)( m_extent.hi.x + 1 ) * ( m_extent.hi.y + 1 ) ];
	layClearance( m_clearanceAhead );
	m_clearanceAheadOf = g_pfKindChanges;
	m_clearanceAheadReady = TRUE;
}

//----------------------------------------------------------------------------------------------------------

void Pathfinder::noteTraffic( const Coord3D *pos, Int radiusInCells )
{
	if (m_traffic == NULL || pos == NULL) return;
	ICoord2D c;
	worldToCell(pos, &c);							// clamps to the map
	Int r = radiusInCells;
	if (r < 0) r = 0;
	if (r > 2) r = 2;
	const Int h = m_extent.hi.y + 1;
	for (Int dx = -r; dx <= r; dx++) {
		Int x = c.x + dx;
		if (x < m_extent.lo.x || x > m_extent.hi.x) continue;
		for (Int dy = -r; dy <= r; dy++) {
			Int y = c.y + dy;
			if (y < m_extent.lo.y || y > m_extent.hi.y) continue;
			Int i = x*h + y;
			if (m_traffic[i] == 0) {
				// full: the map already knows about four thousand jammed cells, one more says nothing
				if (m_numTrafficCells >= PF_TRAFFIC_CELLS) continue;
				m_trafficCells[m_numTrafficCells++] = i;
			}
			Int v = (Int)m_traffic[i] + PF_TRAFFIC_DEPOSIT;
			m_traffic[i] = (UnsignedByte)(v > PF_TRAFFIC_MAX ? PF_TRAFFIC_MAX : v);
		}
	}
}

void Pathfinder::decayTraffic( void )
{
	if (m_traffic == NULL || m_numTrafficCells == 0) return;
	UnsignedInt now = TheGameLogic->getFrame();
	if (now - m_trafficDecayFrame < PF_TRAFFIC_DECAY_FRAMES) return;
	m_trafficDecayFrame = now;
	Int keep = 0;
	for (Int k = 0; k < m_numTrafficCells; k++) {
		Int i = m_trafficCells[k];
		Int v = ((Int)m_traffic[i] * PF_TRAFFIC_DECAY_NUM) / PF_TRAFFIC_DECAY_DEN;
		m_traffic[i] = (UnsignedByte)v;
		if (v > 0) m_trafficCells[keep++] = i;		// order preserved: the list stays deterministic
	}
	m_numTrafficCells = keep;
}

//----------------------------------------------------------------------------------------------------------

/// Knuth multiplicative on the cell, mixed with the bucket, masked to the table.
static inline Int claimSlotOf( Int cell, UnsignedInt bucket )
{
	UnsignedInt hash = (UnsignedInt)cell * 2654435761u + bucket * 40503u;
	return (Int)((hash >> 11) & (PF_CLAIM_TABLE_SIZE - 1));
}

void Pathfinder::resetClaims( void )
{
	m_claimsLater.clear();		// (G155)
	if (m_claims == NULL) return;
	for (Int i = 0; i < PF_CLAIM_TABLE_SIZE; i++) {
		m_claims[i].m_cell = -1;
		m_claims[i].m_bucket = 0;
		m_claims[i].m_weight = 0;
	}
	if (m_claimTouch) {
		memset(m_claimTouch, 0, (m_extent.hi.x+1)*(m_extent.hi.y+1)*sizeof(UnsignedShort));
	}
}

/* A hint that a cache line is about to be read, as PM_PREFETCH in PartitionManager.cpp.  It decides
	 nothing, so no claim can depend on it. */
#if defined(__GNUC__) || defined(__clang__)
	#define PF_PREFETCH(addr) __builtin_prefetch(addr)
#elif defined(_M_X64) || defined(_M_IX86)
	#include <xmmintrin.h>
	#define PF_PREFETCH(addr) _mm_prefetch((const char *)(addr), _MM_HINT_T0)
#elif defined(_M_ARM64)
	#include <intrin.h>
	#define PF_PREFETCH(addr) __prefetch(addr)
#else
	#define PF_PREFETCH(addr) ((void)0)
#endif

/* The dead slot is only remembered during the walk and written after it.  Reusing the first dead
	 slot as soon as one turns up would let the same (cell, bucket) exist twice - the live copy further
	 along the window would never be found again - and the weight the search reads would then depend
	 on which of the two the probe happened to reach first.  Walking once and writing at the end gives
	 exactly what the old two passes gave: a live match anywhere wins, else the first dead slot. */
static inline void claimInto( PathClaim *claims, Int cell, UnsignedInt bucket, Int weight, UnsignedInt nowBucket )
{
	const Int base = claimSlotOf(cell, bucket);
	PathClaim *dead = NULL;
	for (Int p = 0; p < PF_CLAIM_PROBES; p++) {
		PathClaim& e = claims[(base + p) & (PF_CLAIM_TABLE_SIZE - 1)];
		if (e.m_cell == cell && e.m_bucket == bucket && e.m_weight > 0) {
			Int w = (Int)e.m_weight + weight;
			e.m_weight = (UnsignedShort)(w > 0xFFFF ? 0xFFFF : w);
			return;
		}
		if (dead == NULL && !(e.m_cell >= 0 && e.m_weight > 0 && e.m_bucket >= nowBucket))		// not still live
			dead = &e;
	}
	// the window is full of live claims: this one is simply not recorded.  Dropping it costs the
	// search a penalty it will not see, which is the harmless direction to fail in.
	if (dead == NULL) return;
	dead->m_cell = cell;
	dead->m_bucket = bucket;
	dead->m_weight = (UnsignedShort)weight;
}

void Pathfinder::addClaim( Int cell, UnsignedInt bucket, Int weight )
{
	if (m_claims == NULL || weight <= 0) return;
	claimInto(m_claims, cell, bucket, weight, TheGameLogic->getFrame() / PF_CLAIM_BUCKET_FRAMES);
}

Int Pathfinder::getClaims( Int x, Int y, UnsignedInt frame ) const
{
	if (m_claims == NULL || m_claimTouch == NULL) return 0;
	if (x < m_extent.lo.x || y < m_extent.lo.y || x > m_extent.hi.x || y > m_extent.hi.y) return 0;
	const Int cell = x*(m_extent.hi.y+1) + y;
	const UnsignedInt bucket = frame / PF_CLAIM_BUCKET_FRAMES;
	// the cheap screen: nobody has ever claimed this cell for a moment this late
	if ((UnsignedInt)m_claimTouch[cell] < bucket) return 0;
	const Int base = claimSlotOf(cell, bucket);
	for (Int p = 0; p < PF_CLAIM_PROBES; p++) {
		const PathClaim& e = m_claims[(base + p) & (PF_CLAIM_TABLE_SIZE - 1)];
		if (e.m_cell == cell && e.m_bucket == bucket) return e.m_weight;
	}
	return 0;
}

/* One sample of a plan: the cell the unit expects to be in, dilated over the body's own footprint,
	 in the bucket it expects to be there and at half strength in the two either side.  The spill is
	 not decoration - an arrival time estimated from a straight-line speed is only ever right to
	 about a bucket, and a claim with no spill prices nothing at all half the time. */
void Pathfinder::stampClaimAt( const Coord3D *pos, UnsignedInt frame, Int dilation )
{
	if (m_claims == NULL || m_claimTouch == NULL) return;
	ICoord2D c;
	worldToCell(pos, &c);
	const UnsignedInt bucket = frame / PF_CLAIM_BUCKET_FRAMES;
	const UnsignedInt nowBucket = TheGameLogic->getFrame() / PF_CLAIM_BUCKET_FRAMES;
	const Int h = m_extent.hi.y + 1;
	// the probe windows sit all over a 384 KB table: ask for every one first, so the misses overlap
	for (Int dx = -dilation; dx <= dilation; dx++) {
		Int x = c.x + dx;
		if (x < m_extent.lo.x || x > m_extent.hi.x) continue;
		for (Int dy = -dilation; dy <= dilation; dy++) {
			Int y = c.y + dy;
			if (y < m_extent.lo.y || y > m_extent.hi.y) continue;
			Int cell = x*h + y;
			PF_PREFETCH(&m_claims[claimSlotOf(cell, bucket)]);
			if (bucket > 0) PF_PREFETCH(&m_claims[claimSlotOf(cell, bucket-1)]);
			PF_PREFETCH(&m_claims[claimSlotOf(cell, bucket+1)]);
		}
	}
	for (Int dx = -dilation; dx <= dilation; dx++) {
		Int x = c.x + dx;
		if (x < m_extent.lo.x || x > m_extent.hi.x) continue;
		for (Int dy = -dilation; dy <= dilation; dy++) {
			Int y = c.y + dy;
			if (y < m_extent.lo.y || y > m_extent.hi.y) continue;
			Int cell = x*h + y;
			claimInto(m_claims, cell, bucket, 2, nowBucket);
			if (bucket > 0) claimInto(m_claims, cell, bucket-1, 1, nowBucket);
			claimInto(m_claims, cell, bucket+1, 1, nowBucket);
			UnsignedShort touch = (UnsignedShort)(bucket + 1);
			if (m_claimTouch[cell] < touch) m_claimTouch[cell] = touch;
		}
	}
}

/**
 * Stamp where this unit expects to be over the next few seconds.
 *
 * Called from the unit itself, about once a second, and it always starts from where the unit
 * actually is rather than from where the path says it should be by now.  That is the whole reason
 * nothing has to be released: a claim carries the absolute bucket it was made for, so it expires
 * by being in the past, and a unit that got held up simply re-stamps later times next second.
 */
void Pathfinder::claimPathTiming( const Object *obj, Path *path )
{
	if (m_claims == NULL || obj == NULL || path == NULL) return;

	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (ai == NULL) return;
	const Locomotor *loco = ai->getCurLocomotor();
	if (loco == NULL) return;
	Real speed = loco->getMaxSpeedForCondition(obj->getBodyModule()->getDamageState());
	if (speed < 0.01f) return;										// world units per logic frame

	Int radius = 0;
	Bool center = true;
	getRadiusAndCenter(obj, radius, center);
	/* Capped at one cell either side, not two. A claim is read by a search deciding whether a crossing
		 is busy, and three cells of a tank's width answer that as well as five; five cost 25 table
		 writes per sample against 9, three times a sample, for every vehicle once a second, and in a
		 530-unit battle the stamping was a twentieth of the game. */
	Int dilation = radius;
	if (dilation > 1) dilation = 1;
	if (dilation < 0) dilation = 0;
	// one sample per body width: a tank stamping every cell would claim the same ground five times
	const Int stride = dilation > 0 ? dilation : 1;

	const Coord3D *myPos = obj->getPosition();
	// where on the path we actually are.  The path is a line-of-sight skeleton after optimize(),
	// so this is a handful of nodes, not a cell walk.
	PathNode *from = path->getFirstNode();
	PathNode *node;
	Real bestSqr = FLT_MAX;
	for (node = path->getFirstNode(); node; node = node->getNext()) {
		const Coord3D *p = node->getPosition();
		Real dx = p->x - myPos->x, dy = p->y - myPos->y;
		Real d = dx*dx + dy*dy;
		if (d < bestSqr) { bestSqr = d; from = node; }
	}
	if (from == NULL) return;

	const UnsignedInt now = TheGameLogic->getFrame();
	const Real horizon = speed * (Real)(PF_CLAIM_BUCKETS * PF_CLAIM_BUCKET_FRAMES);
	Coord3D cur = *myPos;
	Real travelled = 0.0f;
	Int sample = 0, stamped = 0;

	for (node = from; node; node = node->getNext()) {
		const Coord3D *to = node->getPosition();
		Real dx = to->x - cur.x, dy = to->y - cur.y;
		Real segLen = (Real)sqrt(dx*dx + dy*dy);
		if (segLen < 0.01f) { cur = *to; continue; }
		Int steps = (Int)(segLen / PATHFIND_CELL_SIZE_F) + 1;
		for (Int s = 1; s <= steps; s++) {
			Real t = (Real)s / (Real)steps;
			travelled += segLen / (Real)steps;
			if (travelled > horizon) return;
			if ((sample++ % stride) != 0) continue;
			if (++stamped > PF_CLAIM_SAMPLES_MAX) return;
			Coord3D p;
			p.x = cur.x + dx*t;
			p.y = cur.y + dy*t;
			p.z = cur.z;
			stampClaimAt(&p, now + (UnsignedInt)(travelled / speed), dilation);
		}
		cur = *to;
	}
}

/** (G155, rules generation 48) The claims of the units whose second came in the tick that is over: 0.4 ms of a tick late in a big
	* match, for tables only the path searches read, and those run after this.  A unit gone, dead or off its path since has none. */
void Pathfinder::stampClaimsLater( void )
{
	for( size_t i = 0; i < m_claimsLater.size(); ++i )
	{
		const Object *obj = TheGameLogic->findObjectByID( m_claimsLater[ i ] );
		AIUpdateInterface *ai = obj != NULL && !obj->isEffectivelyDead() ? const_cast<AIUpdateInterface *>( obj->getAIUpdateInterface() ) : NULL;
		if( ai != NULL && ai->getPath() != NULL )
			claimPathTiming( obj, ai->getPath() );
	}
	m_claimsLater.clear();
}

/**
 * The travel speed the search now running should convert distance into time with, x256 so the
 * division in the inner loop stays integer.  Cost units per logic frame: a step of one cell is
 * COST_ORTHOGONAL, and a cell is PATHFIND_CELL_SIZE_F wide.
 */
Int Pathfinder::flowSpeedOf( const Object *obj )
{
	if (obj == NULL) return 0;
	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (ai == NULL) return 0;
	const Locomotor *loco = ai->getCurLocomotor();
	if (loco == NULL) return 0;
	Real speed = loco->getMaxSpeedForCondition(obj->getBodyModule()->getDamageState());
	if (speed < 0.01f) return 0;
	// the sandbox plans at four fifths of top speed, because nothing ever holds top speed
	Real costPerFrame = speed * 0.8f * (Real)COST_ORTHOGONAL / PATHFIND_CELL_SIZE_F;
	Int scaled = (Int)(costPerFrame * 256.0f);
	return scaled > 0 ? scaled : 0;
}

/**
 * The whole of the flow charge for one step, so both places that expand a cell price it the same
 * way and a test can hold the three parts against each other.
 *
 * This runs once per neighbour per expansion - low millions of times in a busy frame - so the
 * common case has to be cheap.  It is: one bounds check for all three maps, then a screen in
 * front of each of them that the overwhelming majority of cells fail.  Open ground reads one byte
 * and returns.  In particular the crossing charge's division is behind the claim screen, not in
 * front of it, because nearly every cell on the map has never been claimed by anybody.
 */
Int Pathfinder::flowStepCost( Int baseCost, Int cellX, Int cellY, Int radius, UnsignedInt travelSoFar )
{
	if (cellX < m_extent.lo.x || cellY < m_extent.lo.y || cellX > m_extent.hi.x || cellY > m_extent.hi.y)
		return 0;
	const Int cell = cellX*(m_extent.hi.y+1) + cellY;
	Int extra = 0;

	/* Exempting infantry from this charge was tried and is not in: over twenty four-player matches
		 it changed not one cell of one route, so it is a branch that buys nothing.  Every class
		 pays, which is also what the sandbox does. */
	// a body of radius r needs r+0.5 cells of room; clearance counts five to the cell
	const Int need = PF_CLEARANCE_ORTHO*radius + PF_CLEARANCE_ORTHO/2;
	const Int clearance = m_clearance[cell];
	if (clearance - need < PF_CLEARANCE_SOFT)
		extra += Pathfinder_wallHugCost(baseCost, clearance, need);

	if (m_numTrafficCells > 0) {
		const Int jam = m_traffic[cell];
		if (jam > 0)
			extra += Pathfinder_trafficCost(baseCost, jam);
	}

	if (m_flowSpeed > 0 && (UnsignedInt)m_claimTouch[cell] >= m_flowNowBucket) {
		const UnsignedInt eta = m_flowNow + ((UnsignedInt)travelSoFar * 256) / (UnsignedInt)m_flowSpeed;
		const UnsignedInt bucket = eta / PF_CLAIM_BUCKET_FRAMES;
		if ((UnsignedInt)m_claimTouch[cell] >= bucket) {
			const Int base = claimSlotOf(cell, bucket);
			for (Int p = 0; p < PF_CLAIM_PROBES; p++) {
				const PathClaim& e = m_claims[(base + p) & (PF_CLAIM_TABLE_SIZE - 1)];
				if (e.m_cell == cell && e.m_bucket == bucket) {
					extra += Pathfinder_crossingCost(baseCost, e.m_weight);
					break;
				}
			}
		}
	}
	return extra;
}

void Pathfinder::beginFlowSearch( const Object *obj )
{
	m_flowNow = TheGameLogic ? TheGameLogic->getFrame() : 0;
	m_flowNowBucket = m_flowNow / PF_CLAIM_BUCKET_FRAMES;
	m_flowCosts = obj != NULL &&
								m_clearance != NULL && m_traffic != NULL && m_claims != NULL && m_claimTouch != NULL;
	m_flowSpeed = m_flowCosts ? flowSpeedOf(obj) : 0;
	// and the estimate is raised to match what the charge adds, or the search stops steering
	thePathHeuristicNum = m_flowCosts ? PF_HEURISTIC_FLOW_NUM : 3;
	thePathHeuristicDen = m_flowCosts ? PF_HEURISTIC_FLOW_DEN : 2;

	/* Momentum is a separate question from the three maps and is switched separately: it is about
		 the hull, not about the ground or the traffic on it.  A search with no object behind it - is
		 there a way at all, how far apart are these two points, where can I shoot from - has no hull
		 and charges nothing. */
	thePathTurnChassis = 0;
	thePathStartDirValid = FALSE;
	if (obj != NULL)
	{
		const AIUpdateInterface *ai = obj->getAIUpdateInterface();
		const Locomotor *loco = ai ? ai->getCurLocomotor() : NULL;
		if (loco != NULL)
		{
			const BodyDamageType damage = obj->getBodyModule()->getDamageState();
			const Real speed = loco->getMaxSpeedForCondition( damage );
			const Real turn = loco->getMaxTurnRate( damage, obj );
			// per frame over per frame: world units of driving in the time it takes to turn a radian,
			// which is one cost unit per world unit here
			if (speed > 0.01f && turn > 0.0001f)
				thePathTurnChassis = REAL_TO_INT_FLOOR( speed / turn );
		}

		const Real facing = obj->getOrientation();
		thePathStartDirX = (Real)Cos( facing );
		thePathStartDirY = (Real)Sin( facing );
		thePathStartDirValid = (thePathTurnChassis > 0);
	}
}

/// (G310) the steepness of one of the two triangles a cell's ground is made of: upper, the one at its left and upper sides
static Real triangleSteepness( Int x, Int y, Bool upper )
{
	const Real NEAR_SIDE = 0.25f, FAR_SIDE = 0.75f;
	Coord2D up;
	TheTerrainLogic->getCellSteepness( ( (Real)x + ( upper ? NEAR_SIDE : FAR_SIDE ) ) * PATHFIND_CELL_SIZE_F,
		( (Real)y + ( upper ? FAR_SIDE : NEAR_SIDE ) ) * PATHFIND_CELL_SIZE_F, NULL, &up );
	return sqrtf( sqr( up.x ) + sqr( up.y ) );
}

static inline Real cornerHeight( Int x, Int y )
{
	return TheTerrainLogic->getGroundHeight( (Real)x * PATHFIND_CELL_SIZE_F, (Real)y * PATHFIND_CELL_SIZE_F );
}

static const Real WALL_LEVEL = 1.0f;		///< (G310) what is no higher than this is no climb

/** (G310) Whether the step from a cell of the ground to the one beside it goes up a wall.  A body as wide as a bike's drives from cell
	* corner to cell corner (adjustCoordToCell), so it is their ground that counts: along a side of the grid, or along the line in which
	* a cell's two triangles meet, the gentler of the two beside it, and across that line one after the other.  Down is free. */
Bool Pathfinder::climbsWall( Int fromX, Int fromY, Int toX, Int toY )
{
	const Real from = cornerHeight( fromX, fromY ), to = cornerHeight( toX, toY );
	const Int x = min( fromX, toX ), y = min( fromY, toY );
	if (fromX != toX && fromY != toY)
	{
		if (( fromX < toX ) == ( fromY < toY ))
			return to > from + WALL_LEVEL && triangleSteepness( x, y, FALSE ) > WALL_STEEPNESS && triangleSteepness( x, y, TRUE ) > WALL_STEEPNESS;
		const Real middle = ( cornerHeight( x, y ) + cornerHeight( x + 1, y + 1 ) ) * 0.5f;
		const Bool upperFirst = fromX < toX;
		return ( middle > from + WALL_LEVEL && triangleSteepness( x, y, upperFirst ) > WALL_STEEPNESS )
			|| ( to > middle + WALL_LEVEL && triangleSteepness( x, y, !upperFirst ) > WALL_STEEPNESS );
	}
	if (to <= from + WALL_LEVEL)
		return FALSE;
	if (fromY == toY)
		return triangleSteepness( x, y, FALSE ) > WALL_STEEPNESS && triangleSteepness( x, y - 1, TRUE ) > WALL_STEEPNESS;
	return triangleSteepness( x, y, TRUE ) > WALL_STEEPNESS && triangleSteepness( x - 1, y, FALSE ) > WALL_STEEPNESS;
}

/** (G310) Whether a straight way over the ground goes up a wall, triangle by triangle.  reach: no further than that, 0 all of it. */
Bool Pathfinder::climbsOnWay( const Coord3D *from, const Coord3D *to, Real reach )
{
	const Real SLIVER = 0.001f;		// of a cell
	const Real x0 = from->x / PATHFIND_CELL_SIZE_F, y0 = from->y / PATHFIND_CELL_SIZE_F;
	const Real dx = to->x / PATHFIND_CELL_SIZE_F - x0, dy = to->y / PATHFIND_CELL_SIZE_F - y0;
	const Real length = sqrtf( sqr( dx ) + sqr( dy ) );
	if (length < SLIVER)
		return FALSE;
	const Real end = ( reach > 0.0f && reach < length * PATHFIND_CELL_SIZE_F ) ? reach / ( length * PATHFIND_CELL_SIZE_F ) : 1.0f;
	// the sides of the grid, and the lines the cells' triangles meet in
	const Real start[ 3 ] = { x0, y0, x0 - y0 }, step[ 3 ] = { dx, dy, dx - dy };
	Real t = 0.0f;
	while (t < end)
	{
		Real next = end;
		for (Int i = 0; i < 3; ++i)
		{
			if (fabs( step[ i ] ) < SLIVER)
				continue;
			const Real at = start[ i ] + step[ i ] * t;
			const Real line = step[ i ] > 0.0f ? (Real)REAL_TO_INT_FLOOR( at + SLIVER ) + 1.0f : (Real)REAL_TO_INT_CEIL( at - SLIVER ) - 1.0f;
			const Real there = ( line - start[ i ] ) / step[ i ];
			if (there < next)
				next = there;
		}
		if (next <= t)
			next = t + SLIVER / length;
		Coord2D up;
		const Real middle = ( t + min( next, end ) ) * 0.5f;
		TheTerrainLogic->getCellSteepness( ( x0 + dx * middle ) * PATHFIND_CELL_SIZE_F, ( y0 + dy * middle ) * PATHFIND_CELL_SIZE_F, NULL, &up );
		if (sqr( up.x ) + sqr( up.y ) > sqr( WALL_STEEPNESS )
				&& ( up.x * dx + up.y * dy ) * ( next - t ) * PATHFIND_CELL_SIZE_F > WALL_LEVEL)
			return TRUE;
		t = next;
	}
	return FALSE;
}

Bool Pathfinder::overWall( const Coord3D *from, const Coord3D *to )
{
	return climbsOnWay( from, to ) || climbsOnWay( to, from );
}

/** (G310) A route's point of one who goes up no wall.  adjustCoordToCell's is half a unit into the cell from its corner; where that is a
	* wall's face already, it is the same beside the corner in the gentlest of the triangles around it. */
void Pathfinder::keepSpotOffWall( Int x, Int y, Coord3D &pos )
{
	static const Real AROUND[ 6 ][ 2 ] = { { 0.5f, 0.4f }, { 0.4f, 0.5f }, { -0.5f, 0.5f }, { -0.5f, -0.4f }, { -0.4f, -0.5f }, { 0.5f, -0.5f } };
	Coord2D up;
	TheTerrainLogic->getCellSteepness( pos.x, pos.y, NULL, &up );
	Real least = sqr( up.x ) + sqr( up.y );
	if (least <= sqr( WALL_STEEPNESS ))
		return;
	for (Int i = 0; i < 6; ++i)
	{
		const Real spotX = (Real)x * PATHFIND_CELL_SIZE_F + AROUND[ i ][ 0 ], spotY = (Real)y * PATHFIND_CELL_SIZE_F + AROUND[ i ][ 1 ];
		TheTerrainLogic->getCellSteepness( spotX, spotY, NULL, &up );
		const Real steep = sqr( up.x ) + sqr( up.y );
		if (steep >= least)
			continue;
		least = steep;
		pos.x = spotX;
		pos.y = spotY;
	}
	pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y );
}

/** (G310) The cell a way begins in for one who goes up no wall, as the spot its way begins at (climbsWall's corner): of his cell's four the
	* nearest that he can drive to.  Every other vehicle begins in the cell it stands in, and among cliffs that corner may be a wall's top
	* while he stands at its foot. */
const Coord3D *Pathfinder::wayBegins( LocomotorSurfaceTypeMask surfaces, PathfindLayerEnum layer, const Coord3D *at, Coord3D *corner )
{
	if (( surfaces & LOCOMOTORSURFACE_NO_WALL_UP ) == 0 || layer != LAYER_GROUND)
		return at;
	const Int x = REAL_TO_INT_FLOOR( at->x / PATHFIND_CELL_SIZE_F ), y = REAL_TO_INT_FLOOR( at->y / PATHFIND_CELL_SIZE_F );
	Bool cliffs = FALSE;
	Real nearest = -1.0f;
	Coord3D found = *at;
	for (Int i = 0; i < 4; ++i)
	{
		const Int cx = x + ( i & 1 ), cy = y + ( i >> 1 );
		const PathfindCell *cell = getCell( LAYER_GROUND, cx, cy );
		if (cell == NULL)
			return at;
		if (cell->getType() == PathfindCell::CELL_CLIFF)
			cliffs = TRUE;
		if (( validLocomotorSurfacesForCellType( cell->getType() ) & surfaces ) == 0)
			continue;
		Coord3D there = *at;
		there.x = (Real)cx * PATHFIND_CELL_SIZE_F;
		there.y = (Real)cy * PATHFIND_CELL_SIZE_F;
		const Real distance = sqr( there.x - at->x ) + sqr( there.y - at->y );
		if (( nearest >= 0.0f && distance >= nearest ) || climbsOnWay( at, &there ))
			continue;
		nearest = distance;
		found = there;
		found.x += 0.5f;
		found.y += 0.5f;
	}
	if (!cliffs || nearest < 0.0f)
		return at;
	*corner = found;
	return corner;
}

/** (G310) The corner a search began at (wayBegins) goes between his feet and the next point of his path where a wall is in the way. */
void Pathfinder::prependCorner( Path *path, const Coord3D *fromPos, Int x, Int y, PathfindLayerEnum layer, Bool center, LocomotorSurfaceTypeMask surfaces )
{
	if (( surfaces & LOCOMOTORSURFACE_NO_WALL_UP ) == 0 || layer != LAYER_GROUND || !climbsOnWay( fromPos, path->getFirstNode()->getPosition() ))
		return;
	Coord3D pos;
	adjustCoordToCell( x, y, center, pos, layer );
	if (!center)
		keepSpotOffWall( x, y, pos );
	path->getFirstNode()->setCanOptimize( FALSE );
	path->prependNode( &pos, layer );
	path->getFirstNode()->setCanOptimize( FALSE );
}

/** (G310) A straight line over the ground, from cell to cell: FALSE at the first step up a wall, or - with surfaces - onto a cell that
	* these do not drive on. */
Bool Pathfinder::straightWay( Int fromX, Int fromY, Int toX, Int toY, LocomotorSurfaceTypeMask surfaces, Bool crusher )
{
	const Int steps = max( IABS( toX - fromX ), IABS( toY - fromY ) );
	Int x = fromX, y = fromY;
	for (Int i = 1; i <= steps; ++i)
	{
		const Real t = (Real)i / (Real)steps;
		const Int nx = REAL_TO_INT_FLOOR( (Real)fromX + (Real)( toX - fromX ) * t + 0.5f ), ny = REAL_TO_INT_FLOOR( (Real)fromY + (Real)( toY - fromY ) * t + 0.5f );
		if (surfaces != 0 && !validMovementPosition( crusher, surfaces, getCell( LAYER_GROUND, nx, ny ) ))
			return FALSE;
		if (climbsWall( x, y, nx, ny ))
			return FALSE;
		x = nx;
		y = ny;
	}
	return TRUE;
}

/* How wide the ground is beside a point, on one side.  Half-cell steps, stopping at the first
	 position the body could not stand in.  Deliberately not the clearance map: that is a chamfer
	 distance to the nearest obstacle in any direction, so a route running along a wall reads as
	 narrow even when the whole field is open on the other side, and it is exactly that asymmetry
	 the band has to see.  Sixteen cell lookups, on a path recompute rather than every frame. */
Real Pathfinder::laneExtent( const Object *obj, const LocomotorSet& locomotorSet, PathfindLayerEnum layer,
														 const Coord3D *from, const Coord2D *dir )
{
	const Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;
	const Real step = PATHFIND_CELL_SIZE_F * 0.5f;
	const Real maxDist = PATHFIND_CELL_SIZE_F * (Real)PF_LANE_PROBE_CELLS;

	Real room = 0.0f;
	ICoord2D asked;			// (G136, exact) the cell asked last: half a cell on it is often the same one, with the same answer
	Bool hasAsked = FALSE;
	// (G310) a lane goes over no edge: whoever is led down there would have to go round by the ramp to come back to his route
	const Bool noWall = ( locomotorSet.getValidSurfaces() & LOCOMOTORSURFACE_NO_WALL_UP ) != 0 && layer == LAYER_GROUND;
	Coord3D before = *from;
	for (Real s = step; s <= maxDist; s += step)
	{
		Coord3D probe;
		probe.x = from->x + dir->x * s;
		probe.y = from->y + dir->y * s;
		probe.z = from->z;
		ICoord2D here;
		here.x = REAL_TO_INT( probe.x / PATHFIND_CELL_SIZE );		// as validMovementPosition takes it
		here.y = REAL_TO_INT( probe.y / PATHFIND_CELL_SIZE );
		if (!hasAsked || here.x != asked.x || here.y != asked.y)
		{
			if (!validMovementPosition(isCrusher, layer, locomotorSet, &probe))
				break;
			asked = here;
			hasAsked = TRUE;
		}
		if (noWall && overWall( &before, &probe ))
			break;
		before = probe;
		room = s;
	}

	// the body has to fit in whatever room was found, so it only owns the part past its own radius
	if (obj)
		room -= obj->getGeometryInfo().getBoundingCircleRadius();

	return room > 0.0f ? room : 0.0f;
}


void Pathfinder::resetProfile( void )
{
	static Int64 freq = 0;
	if( freq == 0 )
		freq = Clock_Ticks_Per_Second();
	const Int64 queue = thePFTicks[ PF_QUEUE ] - thePFTicks[ PF_ZONES ];
	if( queue * 1000 > freq * 3 )
		thePFQueueOver3++;
	if( queue * 1000 > freq * 5 )
		thePFQueueOver5++;
	for( Int i = 0; i < PF_SLOTS; i++ )
	{
		// the frame that is ending is the only place the match totals can pick this up
		thePFMatchTicks[ i ] += thePFTicks[ i ];
		thePFMatchCalls[ i ] += thePFCalls[ i ];
		thePFTicks[ i ] = 0;
		thePFCalls[ i ] = 0;
	}
	thePFDepth = 0;
}

void Pathfinder::resetMatchProfile( void )
{
	for( Int i = 0; i < PF_SLOTS; i++ )
	{
		thePFMatchTicks[ i ] = 0;
		thePFMatchCalls[ i ] = 0;
	}
	thePFOutOfCells = 0;
	thePFNoPath = 0;
	thePFBlockedFrames = 0;
	thePFStuckFrames = 0;
	thePFWedgeFrames = 0;
	thePFWedgeWorst = 0;
	thePFEscapes = 0;
	thePFCrowdRepaths = 0;
	thePFDithers = 0;
	thePFQueueOver3 = 0;
	thePFQueueOver5 = 0;
	thePFQServed = 0;
	thePFQWaitSum = 0;
	thePFQWaitMax = 0;
	thePFQLate = 0;
	thePFQPeak = 0;
	thePFQFull = 0;
	thePFQCapFrames = 0;
	thePFQCellFrames = 0;
}

void Pathfinder::bumpNoPath( void )
{
	thePFNoPath++;
}

void Pathfinder::bumpBlockedFrame( Bool stuck )
{
	thePFBlockedFrames++;
	if( stuck )
		thePFStuckFrames++;
}

void Pathfinder::bumpWedgeFrame( Int consecutive )
{
	thePFWedgeFrames++;
	/* And the longest any one unit was left like that, which is the number the rescue ladder is
		 promising something about: if nothing is ever ignored for longer than the ladder's own cycle,
		 this stays inside it, and if it does not, the promise is broken and the run says so. */
	if( consecutive > thePFWedgeWorst )
		thePFWedgeWorst = consecutive;
}

void Pathfinder::bumpEscape( void )
{
	thePFEscapes++;
}

void Pathfinder::bumpCrowdRepath( void )
{
	thePFCrowdRepaths++;
}

void Pathfinder::bumpDither( void )
{
	thePFDithers++;
}

const char *Pathfinder::getMatchProfileReport( void )
{
	Int64 freq = 0;
	freq = Clock_Ticks_Per_Second();
	thePFMatchReport[ 0 ] = 0;
	Int len = 0;
	for( Int i = 0; i < PF_SLOTS; i++ )
	{
		if( thePFMatchCalls[ i ] == 0 )
			continue;
		const Real ms = freq ? (Real)(thePFMatchTicks[ i ] * 1000.0 / (double)freq) : 0.0f;
		char one[ 64 ];
		if( i >= PF_MOVECHECK )		// the count-only group starts here
			sprintf( one, "%s %dx ", thePFSlotName[ i ], thePFMatchCalls[ i ] );
		else
			sprintf( one, "%s %dx/%.0f ", thePFSlotName[ i ], thePFMatchCalls[ i ], ms );
		Int oneLen = strlen( one );
		if( len + oneLen >= (Int)sizeof( thePFMatchReport ) - 1 )
			break;
		strcpy( thePFMatchReport + len, one );
		len += oneLen;
	}
	if( len < (Int)sizeof( thePFMatchReport ) - 192 )
		sprintf( thePFMatchReport + len,
						 "| nopath %d outofcells %d blocked %d stuck %d wedge %d worst %d escape %d repath %d dither %d queueover3ms %d queueover5ms %d",
						 thePFNoPath, thePFOutOfCells, thePFBlockedFrames, thePFStuckFrames,
						 thePFWedgeFrames, thePFWedgeWorst, thePFEscapes, thePFCrowdRepaths, thePFDithers,
						 thePFQueueOver3, thePFQueueOver5 );
	len = strlen( thePFMatchReport );
	if( len < (Int)sizeof( thePFMatchReport ) - 160 )
		sprintf( thePFMatchReport + len,
						 " | queued %d wait %.1f longest %d late %d peak %d full %d capped %d cellcapped %d",
						 thePFQServed, thePFQServed ? (double)thePFQWaitSum / thePFQServed : 0.0, thePFQWaitMax,
						 thePFQLate, thePFQPeak, thePFQFull, thePFQCapFrames, thePFQCellFrames );
	return thePFMatchReport;
}

const char *Pathfinder::getProfileReport( void )
{
	Int64 freq = 0;
	freq = Clock_Ticks_Per_Second();
	thePFReport[ 0 ] = 0;
	Int len = 0;
	for( Int i = 0; i < PF_SLOTS; i++ )
	{
		if( thePFCalls[ i ] == 0 )
			continue;
		const Real ms = freq ? (Real)(thePFTicks[ i ] * 1000.0 / (double)freq) : 0.0f;
		char one[ 64 ];
		if( i >= PF_MOVECHECK )		// the count-only group starts here
			sprintf( one, "%s %dx ", thePFSlotName[ i ], thePFCalls[ i ] );
		else
			sprintf( one, "%s %dx/%.1f ", thePFSlotName[ i ], thePFCalls[ i ], ms );
		Int oneLen = strlen( one );
		if( len + oneLen >= (Int)sizeof( thePFReport ) - 1 )
			break;
		strcpy( thePFReport + len, one );
		len += oneLen;
	}
	return thePFReport;
}


void Pathfinder::reset( void )
{
	m_betweenFrame = 0xFFFFFFFFu;		// (G129) nothing searched yet
	m_betweenReady = FALSE;
	dropSuspendedSearch();		// while its cells still exist
	dropSeaCells();						// (G461)
	m_standsInSea.clear();
	m_loadedStandsInSea.clear();		// (G574)
	m_loadedSeaAgain.clear();
	m_loadedSeaTop = 0;
	m_seaStatePending = FALSE;
	freeParallelRooms();			// (G81) the rooms are this map's
	m_loadedUnitMarks.clear();
	m_loadedUnitCells.clear();
	m_unitMarksPending = FALSE;
	m_loadedInfoCells.clear();
	m_infoCellsLoaded = FALSE;
	m_loadedMapState.clear();
	m_mapStatePending = FALSE;
	m_queueOwnerID = INVALID_ID;
	m_probeBestDistSqr = 0x7FFFFFFF;
	frameToShowObstacles = 0;
	DEBUG_LOG(("Pathfind cell is %d bytes, PathfindCellInfo is %d bytes\n", sizeof(PathfindCell), sizeof(PathfindCellInfo)));

	if (m_blockOfMapCells) {
		delete []m_blockOfMapCells;
		m_blockOfMapCells = NULL;
	}
	if (m_map) {
		delete [] m_map;
		m_map = NULL;
	}
	freeFlowMaps();
	m_flowCosts = false;
	m_flowSpeed = 0;

	Int i;
	for (i=0; i<=LAYER_LAST; i++) {
		m_layers[i].reset();
	}

	// reset the pathfind grid
	m_extent.lo.x=m_extent.lo.y=m_extent.hi.x=m_extent.hi.y=0;
	m_logicalExtent.lo.x=m_logicalExtent.lo.y=m_logicalExtent.hi.x=m_logicalExtent.hi.y=0;
	m_openList = NULL;
	m_closedList = NULL;

	m_ignoreObstacleID = INVALID_ID;
	m_ignoreUnderConstruction = false;
	m_ignoreUnderConstructionFor = NULL;
	m_isTunneling = false;

	m_moveAlliesDepth = 0;

	// pathfind grid cells have not been classified yet
	m_isMapReady = false;
	m_cumulativeCellsAllocated = 0;
	m_lastSearchRestricted = false;
	m_lastHierCount = 0;
	m_lastHierResult = HIER_REFUSED;
	m_lastHierMs = 0.0f;
	m_lastHierClosest = -1.0f;		// (G106)
	m_lastGoalObstacle = FALSE;
	m_lastFindCells = 0;		// (G124) diagnostics
	m_preSearchMayGrow = FALSE;

	debugPathPos.x = 0.0f;
	debugPathPos.y = 0.0f;
	debugPathPos.z = 0.0f;

	if (debugPath)
		debugPath->deleteInstance();

	debugPath = NULL;
	m_frameToShowObstacles = 0;

	for (m_queuePRHead=0; m_queuePRHead<PATHFIND_QUEUE_LEN; m_queuePRHead++) {
		m_queuedPathfindRequests[m_queuePRHead] = INVALID_ID;
	}
	m_queuePRHead = 0;
	m_queuePRTail = 0;
	m_isQueuedForPath.clear();

	m_numWallPieces = 0;
	for (i=0; i<MAX_WALL_PIECES; ++i)
	{
		m_wallPieces[i] = INVALID_ID;
	}

	if (TheAI && TheAI->getAiData()) {
		m_wallHeight = TheAI->getAiData()->m_wallHeight;
	}
	else
	{
		m_wallHeight = 0.0f;
	}
	m_zoneManager.reset();
}

/** 
 * Adds a piece of a wall. 
 */
void Pathfinder::addWallPiece(Object *wallPiece)
{
	if (m_numWallPieces<MAX_WALL_PIECES-1) {
		m_wallPieces[m_numWallPieces] = wallPiece->getID();
		m_numWallPieces++;
	}
}

/**
 * Removes a piece of a wall
 */
void Pathfinder::removeWallPiece(Object *wallPiece)
{

	// sanity
  if( wallPiece == NULL )
		return;

	// find entry
	for( Int i = 0; i < m_numWallPieces; ++i )
	{

		// match by id
		if( m_wallPieces[ i ] == wallPiece->getID() )
		{

			// put the last id in the wall piece array here
			m_wallPieces[ i ] = m_wallPieces[ m_numWallPieces - 1 ];

			// we now have one less entry
			m_numWallPieces--;

			// all done
			return;

		}  // end if

	}  // end for, i

}  // end removeWallPiece

/** 
 * Checks if a point is on the wall. 
 */
Bool Pathfinder::isPointOnWall(const Coord3D *pos)
{
	if (m_numWallPieces==0) return false;
	if (m_layers[LAYER_WALL].isUnused()) return false;
	PathfindLayerEnum layer = (PathfindLayerEnum)LAYER_WALL;
	PathfindCell *cell = getCell(layer, pos);
	// make sure the layer matches, since getCell can return ground layer cells if the pos is 'off' the bridge/wall
	if (cell && cell->getLayer() == layer) {
		if (cell->getType() == PathfindCell::CELL_CLEAR) {
			return true;
		}
	}
	return false;
}

/** 
 * Adds a bridge & returns the layer. 
 */
PathfindLayerEnum Pathfinder::addBridge(Bridge *theBridge)
{
	Int layer = LAYER_GROUND+1;
	while (layer<=LAYER_WALL) {
		if (m_layers[layer].isUnused()) {
			if (m_layers[layer].init(theBridge, (PathfindLayerEnum)layer) ) {
				return (PathfindLayerEnum)layer;
			}
			DEBUG_LOG(("WARNING: Bridge failed to init in pathfinder\n"));
			return LAYER_GROUND; // failed to init, usually cause off of the map.  jba.
		}
		layer++;
	}
	DEBUG_CRASH(("Ran out of bridge layers."));
	return LAYER_GROUND;
}

/** 
 * Updates an object's layer, making sure the object is actually on the bridge first. 
 */
void Pathfinder::updateLayer(Object *obj, PathfindLayerEnum layer)
{
	if (layer != LAYER_GROUND) {
		if (!TheTerrainLogic->objectInteractsWithBridgeLayer(obj, layer)) {
			layer = LAYER_GROUND;
		}
	}
	//DEBUG_LOG(("Object layer is %d\n", layer));
	obj->setLayer(layer);
}

/** 
 * Classify the cells under the given object
 * If 'insert' is true, object is being added 
 * If 'insert' is false, object is being removed 
 */
void Pathfinder::classifyFence( Object *obj, Bool insert )
{	
	const Coord3D *pos = obj->getPosition();
  Real angle = obj->getOrientation();
 
 	Real halfsizeX = obj->getTemplate()->getFenceWidth()/2;
 	Real halfsizeY = PATHFIND_CELL_SIZE_F/10.0f;
 	Real fenceOffset = obj->getTemplate()->getFenceXOffset();

 	Real c = (Real)Cos(angle);
 	Real s = (Real)Sin(angle);
 		
 	const Real STEP_SIZE = PATHFIND_CELL_SIZE_F * 0.5f;	// in theory, should be PATHFIND_CELL_SIZE_F exactly, but needs to be smaller to avoid aliasing problems
 	Real ydx = s * STEP_SIZE;
 	Real ydy = -c * STEP_SIZE;
 	Real xdx = c * STEP_SIZE;
 	Real xdy = s * STEP_SIZE;

 	Int numStepsX = REAL_TO_INT_CEIL(2.0f * halfsizeX / STEP_SIZE);
 	Int numStepsY = REAL_TO_INT_CEIL(2.0f * halfsizeY / STEP_SIZE);

 	Real tl_x = pos->x - fenceOffset*c - halfsizeY*s;
 	Real tl_y = pos->y + halfsizeY*c - fenceOffset*s;

	IRegion2D cellBounds;
	cellBounds.lo.x = REAL_TO_INT_FLOOR((pos->x + 0.5f)/PATHFIND_CELL_SIZE_F);
	cellBounds.lo.y = REAL_TO_INT_FLOOR((pos->y + 0.5f)/PATHFIND_CELL_SIZE_F);
	// hi was left holding whatever was on the stack, and the loop below only ever raises
	// it - so the zone update below covered a random rectangle
	cellBounds.hi.x = REAL_TO_INT_CEIL((pos->x + 0.5f)/PATHFIND_CELL_SIZE_F);
	cellBounds.hi.y = REAL_TO_INT_CEIL((pos->y + 0.5f)/PATHFIND_CELL_SIZE_F);
	Bool didAnything = false;

 	for (Int iy = 0; iy < numStepsY; ++iy, tl_x += ydx, tl_y += ydy)
 	{
 		Real x = tl_x;
 		Real y = tl_y;
 		for (Int ix = 0; ix < numStepsX; ++ix, x += xdx, y += xdy)
 		{
 			Int cx = REAL_TO_INT_FLOOR((x + 0.5f)/PATHFIND_CELL_SIZE_F);
 			Int cy = REAL_TO_INT_FLOOR((y + 0.5f)/PATHFIND_CELL_SIZE_F);
 			if (cx >= 0 && cy >= 0 && cx < m_extent.hi.x && cy < m_extent.hi.y)
 			{
 				if (insert) {
 					ICoord2D pos;
 					pos.x = cx;
 					pos.y = cy;
					if (m_map[cx][cy].setTypeAsObstacle( obj, true, pos )) {
						didAnything = true;
 						m_map[cx][cy].setZone(PathfindZoneManager::UNINITIALIZED_ZONE);
					}
 				}
				else {
					if (m_map[cx][cy].removeObstacle(obj)) {
						didAnything = true;
 						m_map[cx][cy].setZone(PathfindZoneManager::UNINITIALIZED_ZONE);
					}
				}
				if (cellBounds.lo.x>cx) cellBounds.lo.x = cx;
 				if (cellBounds.lo.y>cy) cellBounds.lo.y = cy;
 				if (cellBounds.hi.x<cx) cellBounds.hi.x = cx;
 				if (cellBounds.hi.y<cy) cellBounds.hi.y = cy;
 			} 			
 		}
 	}
	if (didAnything) {
		m_zoneManager.markZonesDirty( insert );
		m_zoneManager.updateZonesForModify(m_map, m_layers, cellBounds, m_extent);
		markClearanceDirty();
	}
#if 0 
	// Perhaps it would make more sense to use the iteratecellsalongpath() provided in this class,
	// but this way works well and is very traceable
	// neither one is true Bresenham
	// this one assumes zero fence thickness

	const Coord3D *fencePos = obj->getPosition();
	Coord3D fenceNorm;
	obj->getUnitDirectionVector2D( fenceNorm );
	Coord3D halfLength = fenceNorm;
	halfLength.scale( obj->getGeometryInfo().getMajorRadius() );

	Coord3D head = *fencePos;
	head.add( &halfLength );
	Coord3D tail = *fencePos;
	tail.sub( &halfLength );

	Real stepLength = 1.0f / ((halfLength.length()*2.0f) / PATHFIND_CELL_SIZE_F);

	for ( Real t = 0.0f; t <= 1.0f; t += stepLength )
	{
		Real lengthWalk_x = (head.x * t) + (tail.x * (1.0f-t));
		Real lengthWalk_y = (head.y * t) + (tail.y * (1.0f-t));

		Int cx = REAL_TO_INT_FLOOR( lengthWalk_x / PATHFIND_CELL_SIZE_F );
		Int cy = REAL_TO_INT_FLOOR( lengthWalk_y / PATHFIND_CELL_SIZE_F );
		if (cx >= 0 && cy >= 0 && cx < m_extent.hi.x && cy < m_extent.hi.y)
		{
			if (insert) {
				ICoord2D pos = { cx, cy };
				m_map[cx][cy].setTypeAsObstacle( obj, true, pos );
			}
			else
				m_map[cx][cy].removeObstacle(obj);
		}
	}
#endif

}

/** 
 * Classify the cells under the given object
 * If 'insert' is true, object is being added 
 * If 'insert' is false, object is being removed 
 */
void Pathfinder::classifyObjectFootprint( Object *obj, Bool insert )
{
	PathProfile pfProfile( PF_FOOTPRINT );
	if (obj->isKindOf(KINDOF_MINE)) {
		return;  // don't pathfind around mines.
	}

	if (obj->isKindOf(KINDOF_PROJECTILE)) {
		return;  // don't care about projectiles.
	}

	if (obj->isKindOf(KINDOF_BRIDGE_TOWER)) {
		return;  // It is important to not abuse bridge towers.
	}

	if (obj->getTemplate()->getFenceWidth() > 0.0f) 
	{
		if (!obj->isKindOf(KINDOF_DEFENSIVE_WALL))
		{
			classifyFence(obj, insert);
			return;
		}
	}

	if (!insert) {
		// Just in case, remove the object.  Remove checks that the object has been added before
		// removing, so it's safer to just remove it, as by the time some units "die", they've become
		// lifeless immobile husks of debris, but we still need to remove them.  jba.

    if ( obj->isKindOf( KINDOF_BLAST_CRATER ) ) // since these footprints are permanent, never remove them
      return;


		removeUnitFromPathfindMap(obj);
		if (obj->isKindOf(KINDOF_WALK_ON_TOP_OF_WALL)) { 
			if (!m_layers[LAYER_WALL].isUnused()) {
				Int i;
				ObjectID curID = obj->getID();
				for (i=0; i<m_numWallPieces; i++) {
					if (curID == m_wallPieces[i]) {
						m_wallPieces[i]=INVALID_ID;
					}
				}
				// Kill anybody on the wall.
				Object *obj;
				for (obj = TheGameLogic->getFirstObject(); obj; obj=obj->getNextObject()) {
					if (obj->getLayer() == LAYER_WALL) {
						if (m_layers[LAYER_WALL].isPointOnWall(&curID, 1, obj->getPosition())) 
						{
							// The object fell off the wall.
							// Destroy it.
							DamageInfo extraDamageInfo;
							extraDamageInfo.in.m_damageType = DAMAGE_FALLING;
							extraDamageInfo.in.m_deathType = DEATH_SPLATTED;
							extraDamageInfo.in.m_sourceID = obj->getID();
							extraDamageInfo.in.m_amount = HUGE_DAMAGE_AMOUNT;
							obj->attemptDamage(&extraDamageInfo);
						}
					}
				}
				// recalc the wall.
				dropSuspendedSearch();		// its cells are reset, infos and all
				m_layers[LAYER_WALL].classifyWallCells(m_wallPieces, m_numWallPieces);
			}
		}
	}
	if (!obj->isKindOf(KINDOF_STRUCTURE)) {
		return;  // Only path around structures.
	}
	if (obj->isMobile()) {
		return; // mobile aren't obstacles.
	}
	/// For now, all small objects will not be obstacles
	if (obj->getGeometryInfo().getIsSmall()) {
		return;
	}

	if (obj->getHeightAboveTerrain() > PATHFIND_CELL_SIZE_F && ( ! obj->isKindOf( KINDOF_BLAST_CRATER ) ) ) 
  {
		return; // Don't add bounds that are up in the air.... unless a blast crater wants to do just that
	}
	internal_classifyObjectFootprint(obj, insert);
}

void Pathfinder::internal_classifyObjectFootprint( Object *obj, Bool insert )
{
	IRegion2D cellBounds;
	const Coord3D *pos = obj->getPosition();
	cellBounds.lo.x = REAL_TO_INT_FLOOR((pos->x + 0.5f)/PATHFIND_CELL_SIZE_F);
	cellBounds.lo.y = REAL_TO_INT_FLOOR((pos->y + 0.5f)/PATHFIND_CELL_SIZE_F);
	cellBounds.hi = cellBounds.lo;
	Bool inSea = FALSE;		// (G461) some cell of it is under water, and has not become an obstacle

	switch(obj->getGeometryInfo().getGeomType())
	{
		case GEOMETRY_BOX:
		{
			m_zoneManager.markZonesDirty( insert );
      
			Real angle = obj->getOrientation();

			Real halfsizeX = obj->getGeometryInfo().getMajorRadius();
			Real halfsizeY = obj->getGeometryInfo().getMinorRadius();

			Real c = (Real)Cos(angle);
			Real s = (Real)Sin(angle);
				
			const Real STEP_SIZE = PATHFIND_CELL_SIZE_F * 0.5f;	// in theory, should be PATHFIND_CELL_SIZE_F exactly, but needs to be smaller to avoid aliasing problems
			Real ydx = s * STEP_SIZE;
			Real ydy = -c * STEP_SIZE;
			Real xdx = c * STEP_SIZE;
			Real xdy = s * STEP_SIZE;

			Int numStepsX = REAL_TO_INT_CEIL(2.0f * halfsizeX / STEP_SIZE);
			Int numStepsY = REAL_TO_INT_CEIL(2.0f * halfsizeY / STEP_SIZE);

			Real tl_x = pos->x - halfsizeX*c - halfsizeY*s;
			Real tl_y = pos->y + halfsizeY*c - halfsizeX*s;

			for (Int iy = 0; iy < numStepsY; ++iy, tl_x += ydx, tl_y += ydy)
			{
				Real x = tl_x;
				Real y = tl_y;
				for (Int ix = 0; ix < numStepsX; ++ix, x += xdx, y += xdy)
				{
					Int cx = REAL_TO_INT_FLOOR((x + 0.5f)/PATHFIND_CELL_SIZE_F);
					Int cy = REAL_TO_INT_FLOOR((y + 0.5f)/PATHFIND_CELL_SIZE_F);

					if (cx >= 0 && cy >= 0 && cx < m_extent.hi.x && cy < m_extent.hi.y)
					{
						if (insert) {
							ICoord2D pos;
							pos.x = cx;
							pos.y = cy;
							if (m_map[cx][cy].setTypeAsObstacle( obj, false, pos )) {
 								m_map[cx][cy].setZone(PathfindZoneManager::UNINITIALIZED_ZONE);
							}
							else if (m_map[cx][cy].getType() == PathfindCell::CELL_WATER) {
								inSea = TRUE;		// (G461)
							}
						}
						else {
							if (m_map[cx][cy].removeObstacle(obj)) {
 								m_map[cx][cy].setZone(PathfindZoneManager::UNINITIALIZED_ZONE);
							}
						}
 						if (cellBounds.lo.x>cx) cellBounds.lo.x = cx;
 						if (cellBounds.lo.y>cy) cellBounds.lo.y = cy;
 						if (cellBounds.hi.x<cx) cellBounds.hi.x = cx;
 						if (cellBounds.hi.y<cy) cellBounds.hi.y = cy;
					}
				}
			}
		}
		break;

		case GEOMETRY_SPHERE:	// not quite right, but close enough
		case GEOMETRY_CYLINDER:
		{
			m_zoneManager.markZonesDirty( insert );
			// fill in all cells that overlap as obstacle cells
			/// @todo This is a very inefficient circle-rasterizer
			ICoord2D topLeft, bottomRight;
			Coord2D center, delta;
			Real radius = obj->getGeometryInfo().getMajorRadius();
			Real r2, size;

			topLeft.x = REAL_TO_INT_FLOOR(0.5f + (pos->x - radius)/PATHFIND_CELL_SIZE_F)-1;
			topLeft.y = REAL_TO_INT_FLOOR(0.5f + (pos->y - radius)/PATHFIND_CELL_SIZE_F)-1;
			size = (radius/PATHFIND_CELL_SIZE_F);
			center.x = (pos->x/PATHFIND_CELL_SIZE_F);
			center.y = (pos->y/PATHFIND_CELL_SIZE_F);

			size += 0.4f;
			r2 = size*size;

			bottomRight.x = topLeft.x + 2*size + 2;
			bottomRight.y = topLeft.y + 2*size + 2;

			for( int j = topLeft.y; j < bottomRight.y; j++ )
			{
				for( int i = topLeft.x; i < bottomRight.x; i++ )
				{
					delta.x = i+0.5f - center.x;
					delta.y = j+0.5f - center.y;

					if (delta.x*delta.x + delta.y*delta.y <= r2)
					{
						if (i >= 0 && j >= 0 && i < m_extent.hi.x && j < m_extent.hi.y)
						{
							if (insert) {
								ICoord2D pos;
								pos.x = i;
								pos.y = j;
								if (m_map[i][j].setTypeAsObstacle( obj, false, pos )) {
 									m_map[i][j].setZone(PathfindZoneManager::UNINITIALIZED_ZONE);
								}
								else if (m_map[i][j].getType() == PathfindCell::CELL_WATER) {
									inSea = TRUE;		// (G461)
								}
							}
							else {
								if (m_map[i][j].removeObstacle(obj)) {
 									m_map[i][j].setZone(PathfindZoneManager::UNINITIALIZED_ZONE);
								}
							}
 							if (cellBounds.lo.x>i) cellBounds.lo.x = i;
 							if (cellBounds.lo.y>j) cellBounds.lo.y = j;
 							if (cellBounds.hi.x<i) cellBounds.hi.x = i;
 							if (cellBounds.hi.y<j) cellBounds.hi.y = j;
						}
					}
				} // for i
			} // for j
		} // cylinder
		break;
	} // switch
	m_zoneManager.updateZonesForModify(m_map, m_layers, cellBounds, m_extent);
	markClearanceDirty();
	if (inSea && std::find(m_standsInSea.begin(), m_standsInSea.end(), obj->getID()) == m_standsInSea.end())
		m_standsInSea.push_back(obj->getID());
	if (!insert && m_seaCells != NULL)
		cellsLeftFree(cellBounds);		// (G461) its ground may be under water: the next move of the sea looks

	Int i, j;
	cellBounds.lo.x -= 2;
	cellBounds.lo.y -= 2;
	cellBounds.hi.x += 2;
	cellBounds.hi.y += 2;
	if (cellBounds.lo.x < m_extent.lo.x) {
		cellBounds.lo.x = m_extent.lo.x;
	}
	if (cellBounds.lo.y < m_extent.lo.y) {
		cellBounds.lo.y = m_extent.lo.y;
	}
	if (cellBounds.lo.y < m_extent.lo.y) {
		cellBounds.lo.y = m_extent.lo.y;
	}
	if (cellBounds.hi.x > m_extent.hi.x) {
		cellBounds.hi.x = m_extent.hi.x;
	}
	if (cellBounds.hi.y > m_extent.hi.y) {
		cellBounds.hi.y = m_extent.hi.y;
	}



	// Expand building bounds 1 cell.
#define no_EXPAND_ONE_CELL
#ifdef EXPAND_ONE_CELL
	for( j=cellBounds.lo.y; j<=cellBounds.hi.y; j++ )
	{
		for( i=cellBounds.lo.x; i<=cellBounds.hi.x; i++ )
		{
			if (!insert) {
				if (m_map[i][j].getType() == PathfindCell::CELL_IMPASSABLE) {
					m_map[i][j].setType(PathfindCell::CELL_CLEAR);
				}
				m_map[i][j].setPinched(false);
			}
			if (!insert) {
				if (m_map[i][j].isObstaclePresent(obj->getID())) {
					m_map[i][j].removeObstacle( obj );
				}
				continue;
			}
			if (m_map[i][j].getType() == PathfindCell::CELL_CLEAR) {
				Bool obstacleAdjacent = false;
				Int k, l;
				for (k=i-1; k<i+2; k++) {
					if (k<m_extent.lo.x || k> m_extent.hi.x) continue;
					for (l=j-1; l<j+2; l++) {
						if (l<m_extent.lo.y || l> m_extent.hi.y) continue;
						if ((k==i) && (l==j)) continue;
						if ((k!=i) && (l!=j)) continue;
						if (m_map[k][l].getType()!=PathfindCell::CELL_CLEAR)) {	
							objectAdjacent = true;
							break;
						}

					}
				}
				if (obstacleAdjacent) {
					m_map[i][j].setPinched(true);
				}
				// If the total open cells are < 2
			}
		}
	}	 

	if (insert) {
		for( j=cellBounds.lo.y; j<=cellBounds.hi.y; j++ )
		{
			for( i=cellBounds.lo.x; i<=cellBounds.hi.x; i++ )
			{
				if (m_map[i][j].getPinched() && m_map[i][j].getType() == PathfindCell::CELL_CLEAR) {
					ICoord2D pos;
					pos.x = i;
					pos.y = j;
					m_map[i][j].setTypeAsObstacle( obj, false, pos );
					//m_map[i][j].setType(PathfindCell::CELL_CLIFF);
					m_map[i][j].setPinched(false);
				}
			}
		}
	}
#endif



	if (!insert) {
		for( j=cellBounds.lo.y; j<=cellBounds.hi.y; j++ )
		{
			for( i=cellBounds.lo.x; i<=cellBounds.hi.x; i++ )
			{
				// (G93c) a kill zone beside a building that goes stays as the map made it
				if (m_map[i][j].getType()==PathfindCell::CELL_IMPASSABLE && !isBlockedKillZoneCell(i, j)) {
					m_map[i][j].setType(PathfindCell::CELL_CLEAR);
				}
			}
		}
	}
	// Check for pinched cells, and close them off.

	for( j=cellBounds.lo.y; j<=cellBounds.hi.y; j++ )
	{
		for( i=cellBounds.lo.x; i<=cellBounds.hi.x; i++ )
		{
			m_map[i][j].setPinched(false);
			if (m_map[i][j].getType() == PathfindCell::CELL_CLEAR) {
				Int totalCount = 0;
				Int orthogonalCount = 0;
				Int k, l;
				for (k=i-1; k<i+2; k++) {
					if (k<m_extent.lo.x || k> m_extent.hi.x) continue;
					for (l=j-1; l<j+2; l++) {
						if (l<m_extent.lo.y || l> m_extent.hi.y) continue;
						if ((k==i) && (j==l)) continue;
						if (m_map[k][l].getType() == PathfindCell::CELL_CLEAR) {
							totalCount++;
							if ((k==i) || (l==j)) {
								orthogonalCount++;
							}
						}

					}
				}
				// If the total open cells are < 2 or total cells < 4, we are pinched.
				if (orthogonalCount<2 || totalCount<4) {
					m_map[i][j].setPinched(true);
				}
			}
		}
	}

	//
	// A pass here used to promote every pinched-but-clear cell to CELL_IMPASSABLE.  Pinched
	// cells already cannot be pathed through, so the promotion bought nothing - but it is
	// permanent, and it also blocks building, so a footprint change could quietly wall off
	// the ground around a structure for the rest of the match.
	//

	// Expand building bounds 1 cell.
#define MARK_BORDER_PINCHED
#ifdef MARK_BORDER_PINCHED
	for( j=cellBounds.lo.y; j<=cellBounds.hi.y; j++ )
	{
		for( i=cellBounds.lo.x; i<=cellBounds.hi.x; i++ )
		{
			if (m_map[i][j].getType() == PathfindCell::CELL_CLEAR) {
				Bool objectAdjacent = false;
				Int k, l;
				for (k=i-1; k<i+2; k++) {
					if (k<m_extent.lo.x || k> m_extent.hi.x) continue;
					for (l=j-1; l<j+2; l++) {
						if (l<m_extent.lo.y || l> m_extent.hi.y) continue;
						if ((k==i) && (l==j)) continue;
						if ((k!=i) && (l!=j)) continue;
						if (m_map[k][l].getType() == PathfindCell::CELL_OBSTACLE) {	
							objectAdjacent = true;
							break;
						}

					}
				}
				if (objectAdjacent) {
					m_map[i][j].setPinched(true);
				}
			}
		}
	}	
#endif



}

/**
 * Classify the given map cell as WATER, CLIFF, etc.
 * Note that this does NOT classify cells as OBSTACLES. 
 * OBSTACLE cells are classified only via objects.
 * @todo optimize this - lots of redundant computation
 */
void Pathfinder::classifyMapCell( Int i, Int j , PathfindCell *cell)
{
	Coord3D topLeftCorner, bottomRightCorner;


	Bool hasObstacle =  (cell->getType() == PathfindCell::CELL_OBSTACLE) ;

	topLeftCorner.y = (Real)j * PATHFIND_CELL_SIZE_F;
	bottomRightCorner.y = topLeftCorner.y + PATHFIND_CELL_SIZE_F;

	topLeftCorner.x = (Real)i * PATHFIND_CELL_SIZE_F;
	bottomRightCorner.x = topLeftCorner.x + PATHFIND_CELL_SIZE_F;

	cell->setPinched(false);

	PathfindCell::CellType type = PathfindCell::CELL_CLEAR;
	if (TheTerrainLogic->isCliffCell(topLeftCorner.x, topLeftCorner.y))
	{
		type = PathfindCell::CELL_CLIFF;
	}

	//
	// If any corners are underwater, this is a water cell
	//
	if (TheTerrainLogic->isUnderwater( topLeftCorner.x, topLeftCorner.y ) ) type = PathfindCell::CELL_WATER;
	if (TheTerrainLogic->isUnderwater( topLeftCorner.x, bottomRightCorner.y) ) type = PathfindCell::CELL_WATER;
	if (TheTerrainLogic->isUnderwater( bottomRightCorner.x, bottomRightCorner.y ) ) type = PathfindCell::CELL_WATER;
	if (TheTerrainLogic->isUnderwater( bottomRightCorner.x, topLeftCorner.y ) ) type = PathfindCell::CELL_WATER;

	if (hasObstacle) {
		type =  PathfindCell::CELL_OBSTACLE;
	}
	// (G93c) a kill zone: open to aircraft only, closed to every building (BuildAssistant: CELL_IMPASSABLE)
	else if (isForbiddenKillZoneCell(i, j)) {
		type = PathfindCell::CELL_IMPASSABLE;
	}
	cell->setType( type );
	cell->releaseInfo();
}

/**
 * Set up for a new map.
 */
void Pathfinder::newMap( void )
{
	m_betweenFrame = 0xFFFFFFFFu;		// (G129) nothing searched yet
	m_betweenReady = FALSE;
	dropSuspendedSearch();
	AIPlayer::forgetStartFields();		// (G125c) worked out from the cells laid anew here
	dropSeaCells();		// (G461)
	m_standsInSea.clear();
	// (G82) before any zone of this map is numbered: a tall map's zones in 32 bits, any other map's as EA counted them
	g_pfWideZones = TheTerrainLogic != NULL && TheTerrainLogic->isTallMap();
	if( g_pfWideZones )
		DEBUG_LOG(( "ZONES: a tall map, zones counted in 32 bits\n" ));
	m_wallHeight = TheAI->getAiData()->m_wallHeight; // may be updated by map.ini.
	Region3D terrainExtent;
	TheTerrainLogic->getMaximumPathfindExtent( &terrainExtent );
	IRegion2D bounds;
	bounds.lo.x = REAL_TO_INT_FLOOR(terrainExtent.lo.x / PATHFIND_CELL_SIZE_F);
	bounds.hi.x = REAL_TO_INT_FLOOR(terrainExtent.hi.x / PATHFIND_CELL_SIZE_F);
	bounds.lo.y = REAL_TO_INT_FLOOR(terrainExtent.lo.y / PATHFIND_CELL_SIZE_F);
	bounds.hi.y = REAL_TO_INT_FLOOR(terrainExtent.hi.y / PATHFIND_CELL_SIZE_F);
	bounds.hi.x--;
	bounds.hi.y--;
	Bool dataAllocated = false;
	if (m_extent.hi.x==bounds.hi.x && m_extent.hi.y==bounds.hi.y) {
		if (m_blockOfMapCells != NULL && m_map!=NULL) {
			dataAllocated = true;
		}
	}
	// For map load from file, we have to call newMap twice to do sequencing issues.
	// so the second time through, dataAllocated==TRUE, so we skip the allocate.
	if (!dataAllocated) {
		m_extent = bounds;
		DEBUG_ASSERTCRASH(m_map == NULL, ("Can't reallocate pathfind cells."));
 		m_zoneManager.allocateBlocks(m_extent);
		// Allocate cells.
		m_blockOfMapCells = MSGNEW("PathfindMapCells") PathfindCell[(bounds.hi.x+1)*(bounds.hi.y+1)];
		m_map = MSGNEW("PathfindMapCells") PathfindCellP[bounds.hi.x+1];
		Int i;
		for (i=0; i<=bounds.hi.x; i++) {
			m_map[i] = &m_blockOfMapCells[i*(bounds.hi.y+1)];
		}
		for (i=0; i<LAYER_LAST; i++) {
			if (!m_layers[i].isUnused()) {
				m_layers[i].allocateCells(&m_extent);
			}
		}
		if (m_numWallPieces>0) {
			m_layers[LAYER_WALL].init(NULL, LAYER_WALL);
			m_layers[LAYER_WALL].allocateCellsForWallLayer(&m_extent, m_wallPieces, m_numWallPieces);
		}
	}
	allocateFlowMaps();
	classifyMap();
	noteCellsAsLaid();		// (G572)
	// Add existing objects - (G34) a scaffold too: it is solid from the moment it is placed, as in EA's game
	Object *obj;
	for( obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		classifyObjectFootprint(obj, true);
	}

	// only now does the map hold the buildings, and clearance is a measure of the buildings
	buildClearance();

	m_isMapReady = true;
}

/** (G572) Called when the ground has been laid and nothing stands on it.  A new match and a save that is loaded both lay the map in frame 0,
	* with the sea as the map's file has it.  The save lays it a second time with its own sea, in its own frame: that is not the map's. */
void Pathfinder::noteCellsAsLaid( void )
{
	if( TheGameLogic->getFrame() != 0 )
		return;
	m_asLaid.clear();
	Int areas = 0;
	PolygonTrigger::getWaterAreas( &areas );
	if( areas <= 0 || m_extent.lo.x != 0 || m_extent.lo.y != 0 )
		return;
	const Int height = m_extent.hi.y + 1;
	m_asLaid.resize( (size_t)( m_extent.hi.x + 1 ) * height );
	for( Int i = 0; i <= m_extent.hi.x; ++i )
		for( Int j = 0; j < height; ++j )
		{
			const PathfindCell::CellType type = m_map[ i ][ j ].getType();
			m_asLaid[ (size_t)i * height + j ] = (UnsignedByte)( type == PathfindCell::CELL_CLEAR ? AS_LAID_OPEN :
				type == PathfindCell::CELL_WATER || type == PathfindCell::CELL_CLIFF ? AS_LAID_CLOSED : AS_LAID_UNKNOWN );
		}
}

/**
 * Classify all cells in grid as obstacles, etc.
 */
void Pathfinder::classifyMap(void)
{
	dropSuspendedSearch();		// cell->reset() below takes the infos out from under its lists

	Int i, j;
	// for now, sample cell corners and classify cell accordingly
	for( j=m_extent.lo.y; j<=m_extent.hi.y; j++ )
	{
		for( i=m_extent.lo.x; i<=m_extent.hi.x; i++ )
		{
			classifyMapCell( i, j, &m_map[i][j]);
		}
	}
#if 1
	// Expand all cliff cells one step (mark pinched)
	for( j=m_extent.lo.y; j<=m_extent.hi.y; j++ )
	{
		for( i=m_extent.lo.x; i<=m_extent.hi.x; i++ )
		{
			if (m_map[i][j].getType() & PathfindCell::CELL_CLIFF) {
				Int k, l;
				for (k=i-1; k<i+2; k++) {
					if (k<m_extent.lo.x || k> m_extent.hi.x) continue;
					for (l=j-1; l<j+2; l++) {
						if (l<m_extent.lo.y || l> m_extent.hi.y) continue;
						if (m_map[k][l].getType() == PathfindCell::CELL_CLEAR) {
							m_map[k][l].setPinched(true);	
						}

					}
				}
			}
		}
	}
	// Convert pinched to cliff.
	for( j=m_extent.lo.y; j<=m_extent.hi.y; j++ )
	{
		for( i=m_extent.lo.x; i<=m_extent.hi.x; i++ )
		{
			if (m_map[i][j].getPinched()) {
				if (m_map[i][j].getType()==PathfindCell::CELL_CLEAR) {
					m_map[i][j].setType(PathfindCell::CELL_CLIFF);
				}
			}
		}
	}
	// Add a border of pinched cells to cliffs.
	for( j=m_extent.lo.y; j<=m_extent.hi.y; j++ )
	{
		for( i=m_extent.lo.x; i<=m_extent.hi.x; i++ )
		{
			if (m_map[i][j].getType() & PathfindCell::CELL_CLIFF) {
				Int k, l;
				for (k=i-1; k<i+2; k++) {
					if (k<m_extent.lo.x || k> m_extent.hi.x) continue;
					for (l=j-1; l<j+2; l++) {
						if (l<m_extent.lo.y || l> m_extent.hi.y) continue;
						if (m_map[k][l].getType() == PathfindCell::CELL_CLEAR) {
							m_map[k][l].setPinched(true);	
						}

					}
				}
			}
		}
	}
#endif
	// (G93e) the cliff ring round a kill zone impassable too: a cliff climber (a combat bike, a saboteur) walked the
	// ring and cut a corner into the zone.  The pinched border round the ring was laid above, so every other unit's
	// way round a zone is as it was.
	if (TheTerrainLogic->hasKillZones()) {
		for( j=m_extent.lo.y; j<=m_extent.hi.y; j++ )
		{
			for( i=m_extent.lo.x; i<=m_extent.hi.x; i++ )
			{
				if (m_map[i][j].getType() == PathfindCell::CELL_CLIFF && isBlockedKillZoneCell(i, j)) {
					m_map[i][j].setType(PathfindCell::CELL_IMPASSABLE);
				}
			}
		}
	}
	for (i=0; i<LAYER_LAST; i++) {
		if (!m_layers[i].isUnused()) {
			m_layers[i].classifyCells();
		}
	}
	if (!m_layers[LAYER_WALL].isUnused()) {
		m_layers[LAYER_WALL].classifyWallCells(m_wallPieces, m_numWallPieces);
	}
	m_zoneManager.calculateZones(m_map, m_layers, m_extent);
}


/**
 * Force pathfind map recomputation.
 */
void Pathfinder::forceMapRecalculation( void )
{
	classifyMap( );
	buildClearance( );
}

//----------------------------------------------------------------------------------------------------------
/* (G461, rules generation 56) A MAP WHOSE SEA MOVES (a script's tide).  EA works the whole path map out anew each time the whole number of the sea's
	 height changes (forceMapRecalculation): 2.4 million cells on a map of 1,536 x 1,536, each asked four times whether it is under water, about three
	 times a second for as long as the tide runs.  Here every cell the sea can reach knows the height from which on it is under water - its lowest
	 corner's, as classifyMapCell asks the four of them - and the cells stand sorted by it.  So the ones the sea has just come over or left are a list,
	 and only they are judged anew: 18,000 a move on that map, on the logic's helpers.
	   - A cell gets the kind classifyMap gives it: water, a cliff, the ring round a cliff, clear; and the mark of the ring round that (pinched).
	   - What stands on the sea's floor (a wreck) is refused its footprint while the sea is over it, and nobody gave it one later: once the sea had
	     gone, paths led through it.  Now it gets it then (footprintsLeftDry).
	   - The marks round the buildings of dry land stay, where the whole recalculation wiped them off.
	   - The zones are due at once; where the queue works between two ticks they are worked out there (readyZonesBetweenTicks).  The clearance
	     follows as it does after a building, within a second.
	 Everything here follows from the ground, the sea's height and the obstacles alone, so a loaded game makes it again: the first move after that looks
	 at every cell once (`all`) for the few that `again` would have named.
	 A map with a bridge or a wall, a kill zone, a water grid or a second water area has it EA's way (readySeaCells). */
struct SeaCells
{
	enum { NEVER = 255, LEVELS = 256 };
	enum { CLIFF = 1, CLIFF_NEAR = 2, LOWERED = 4 };		///< `still`: a cliff; one within two cells; its height is no longer the one it is sorted by

	const WaterHandle *water;
	Int width, height;												///< of the path map
	Int top;																	///< the sea never stood higher than this since the cells were sorted
	std::vector< UnsignedByte > low;					///< per cell, [x * height + y]: under water while the sea is higher than this; NEVER: not up to `top`
	std::vector< UnsignedByte > still;				///< per cell: what stays as it is whatever the sea does
	std::vector< UnsignedInt > order;					///< the cells by their `low`, those of one height in the map's order
	Int start[ LEVELS + 1 ];									///< where a height's cells begin in it
	std::vector< UnsignedInt > lowered;				///< the cells marked LOWERED
	std::vector< UnsignedInt > again;					///< to be looked at when the sea moves next: their ground has gone lower, or what stood there is gone
	Bool all;																	///< look at every cell once: they were sorted just now
	// one move's work
	std::vector< UnsignedInt > work;
	std::vector< UnsignedByte > done;
	std::vector< UnsignedByte > corners;			///< while they are sorted
};

/// what one move's jobs need
struct SeaMove
{
	SeaCells *sea;
	PathfindCell *cells;
	const PolygonTrigger *area;
	Int level;							///< the sea's height now
};

/// (sorting) a column of corners: the whole number under each one's height, NEVER where the sea does not go
static void seaCornersJob( Int x, void *context )
{
	const SeaMove &m = *(const SeaMove *)context;
	SeaCells &sea = *m.sea;
	const Int rows = sea.height + 1;
	UnsignedByte *corner = &sea.corners[ (size_t)x * rows ];
	const Real wx = (Real)x * PATHFIND_CELL_SIZE_F;
	ICoord3D at;
	at.x = REAL_TO_INT_FLOOR( wx + 0.5f );
	at.z = 0;
	for( Int y = 0; y < rows; ++y )
	{
		const Real wy = (Real)y * PATHFIND_CELL_SIZE_F;
		at.y = REAL_TO_INT_FLOOR( wy + 0.5f );
		corner[ y ] = SeaCells::NEVER;
		if( !m.area->pointInTrigger( at ) )
			continue;
		const Real ground = TheTerrainLogic->getGroundHeight( wx, wy );
		if( ground < (Real)sea.top )
			corner[ y ] = (UnsignedByte)( ground > 0.0f ? REAL_TO_INT_FLOOR( ground ) : 0 );
	}
}

/// (sorting) a column of cells: the lowest of each one's corners, and whether it is a cliff
static void seaLowsJob( Int x, void *context )
{
	const SeaMove &m = *(const SeaMove *)context;
	SeaCells &sea = *m.sea;
	const Int rows = sea.height + 1;
	const UnsignedByte *west = &sea.corners[ (size_t)x * rows ], *east = west + rows;
	UnsignedByte *low = &sea.low[ (size_t)x * sea.height ], *still = &sea.still[ (size_t)x * sea.height ];
	for( Int y = 0; y < sea.height; ++y )
	{
		low[ y ] = min( min( west[ y ], west[ y + 1 ] ), min( east[ y ], east[ y + 1 ] ) );
		still[ y ] = TheTerrainLogic->isCliffCell( (Real)x * PATHFIND_CELL_SIZE_F, (Real)y * PATHFIND_CELL_SIZE_F ) ? SeaCells::CLIFF : 0;
	}
}

/// (sorting) a column of cells: is a cliff within two of them
static void seaCliffsNearJob( Int x, void *context )
{
	const SeaMove &m = *(const SeaMove *)context;
	SeaCells &sea = *m.sea;
	for( Int y = 0; y < sea.height; ++y )
	{
		Bool near2 = FALSE;
		for( Int k = max( 0, x - 2 ); k <= min( sea.width - 1, x + 2 ) && !near2; ++k )
			for( Int l = max( 0, y - 2 ); l <= min( sea.height - 1, y + 2 ); ++l )
				if( sea.still[ (size_t)k * sea.height + l ] & SeaCells::CLIFF )
				{
					near2 = TRUE;
					break;
				}
		if( near2 )
			sea.done[ (size_t)x * sea.height + y ] = 1;
	}
}

/// what the cell is before any ring is laid, as classifyMapCell says it; an obstacle is an obstacle
static inline PathfindCell::CellType seaBaseKind( const SeaMove &m, UnsignedInt cell )
{
	if( m.cells[ cell ].friend_holdsObstacle() )
		return PathfindCell::CELL_OBSTACLE;
	if( (Int)m.sea->low[ cell ] < m.level )
		return PathfindCell::CELL_WATER;
	return ( m.sea->still[ cell ] & SeaCells::CLIFF ) ? PathfindCell::CELL_CLIFF : PathfindCell::CELL_CLEAR;
}

/// and with the ring round the cliffs (classifyMap)
static PathfindCell::CellType seaKind( const SeaMove &m, Int x, Int y )
{
	const SeaCells &sea = *m.sea;
	const UnsignedInt cell = (UnsignedInt)( x * sea.height + y );
	const PathfindCell::CellType base = seaBaseKind( m, cell );
	if( base != PathfindCell::CELL_CLEAR || !( sea.still[ cell ] & SeaCells::CLIFF_NEAR ) )
		return base;
	for( Int k = max( 0, x - 1 ); k <= min( sea.width - 1, x + 1 ); ++k )
		for( Int l = max( 0, y - 1 ); l <= min( sea.height - 1, y + 1 ); ++l )
			if( seaBaseKind( m, (UnsignedInt)( k * sea.height + l ) ) == PathfindCell::CELL_CLIFF )
				return PathfindCell::CELL_CLIFF;
	return base;
}

/// a clear cell beside a cliff or its ring (classifyMap), or beside a building (internal_classifyObjectFootprint)
static Bool seaPinched( const SeaMove &m, Int x, Int y, PathfindCell::CellType kind )
{
	const SeaCells &sea = *m.sea;
	const UnsignedInt cell = (UnsignedInt)( x * sea.height + y );
	if( kind == PathfindCell::CELL_CLIFF )
		return !( sea.still[ cell ] & SeaCells::CLIFF );		// the ring keeps the mark that made it one
	if( kind != PathfindCell::CELL_CLEAR )
		return FALSE;
	Int clear = 0, clearBeside = 0;
	Bool building = FALSE;
	for( Int k = max( 0, x - 1 ); k <= min( sea.width - 1, x + 1 ); ++k )
		for( Int l = max( 0, y - 1 ); l <= min( sea.height - 1, y + 1 ); ++l )
		{
			if( k == x && l == y )
				continue;
			const PathfindCell::CellType other = seaKind( m, k, l );
			if( other == PathfindCell::CELL_CLIFF )
				return TRUE;
			if( other == PathfindCell::CELL_OBSTACLE )
			{
				building = TRUE;
				if( k == x || l == y )
					return TRUE;
			}
			else if( other == PathfindCell::CELL_CLEAR )
			{
				++clear;
				if( k == x || l == y )
					++clearBeside;
			}
		}
	return building && ( clearBeside < 2 || clear < 4 );
}

enum { SEA_CHANGED = 1, SEA_HAS_INFO = 2, SEA_RINGS = 4 };

/// one of the cells the sea has come over or left
static void seaMoveJob( Int index, void *context )
{
	const SeaMove &m = *(const SeaMove *)context;
	SeaCells &sea = *m.sea;
	const UnsignedInt cell = sea.work[ index ];
	PathfindCell &c = m.cells[ cell ];
	UnsignedByte done = 0;
	if( !c.friend_holdsObstacle() )
	{
		if( sea.still[ cell ] & SeaCells::CLIFF_NEAR )
			done = SEA_RINGS;		// its neighbours change with it: afterwards, on one thread
		else
		{
			const PathfindCell::CellType kind = (Int)sea.low[ cell ] < m.level ? PathfindCell::CELL_WATER : PathfindCell::CELL_CLEAR;
			const Int x = (Int)( cell / (UnsignedInt)sea.height ), y = (Int)( cell % (UnsignedInt)sea.height );
			Bool beside = FALSE;		// a building within reach of the marks round it
			if( kind == PathfindCell::CELL_CLEAR )
				for( Int k = max( 0, x - 1 ); k <= min( sea.width - 1, x + 1 ) && !beside; ++k )
					for( Int l = max( 0, y - 1 ); l <= min( sea.height - 1, y + 1 ); ++l )
						if( m.cells[ k * sea.height + l ].friend_holdsObstacle() )
						{
							beside = TRUE;
							break;
						}
			if( c.getType() != kind )
				done |= SEA_CHANGED;
			if( c.hasInfo() )
				done |= SEA_HAS_INFO;
			c.friend_setKind( kind, beside && seaPinched( m, x, y, kind ) );
		}
	}
	sea.done[ index ] = done;
}

/// (after a sort) a column of cells: is any not what the sea and the ground say it is
static void seaLookJob( Int x, void *context )
{
	const SeaMove &m = *(const SeaMove *)context;
	SeaCells &sea = *m.sea;
	const UnsignedInt first = (UnsignedInt)( x * sea.height );
	UnsignedByte found = 0;
	for( Int y = 0; y < sea.height && !found; ++y )
	{
		const UnsignedInt cell = first + (UnsignedInt)y;
		if( sea.low[ cell ] == SeaCells::NEVER || m.cells[ cell ].friend_holdsObstacle() )
			continue;
		const Bool wet = (Int)sea.low[ cell ] < m.level;
		if( wet != ( m.cells[ cell ].getType() == PathfindCell::CELL_WATER ) )
			found = 1;
	}
	sea.done[ x ] = found;
}

void Pathfinder::dropSeaCells( void )
{
	delete m_seaCells;
	m_seaCells = NULL;
}

/** The cells sorted for this sea, up to the height `top`: at its first move, and at the first one after a load.  FALSE: not on this map. */
Bool Pathfinder::readySeaCells( const WaterHandle *water, Int top )
{
	if( m_seaCells != NULL && m_seaCells->water == water && m_seaCells->top >= top && m_seaCells->width == m_extent.hi.x + 1 && m_seaCells->height == m_extent.hi.y + 1 )
		return TRUE;
	const Bool climbs = m_seaCells != NULL && m_seaCells->water == water;
	dropSeaCells();
	if( !m_isMapReady || m_map == NULL || m_extent.lo.x != 0 || m_extent.lo.y != 0 || water == NULL || water->m_polygon == NULL || top <= 0 || top >= SeaCells::NEVER )
		return FALSE;
	if( TheGameLogic->getRulesGeneration() < RULES_GENERATION_G461 || TheTerrainLogic->hasKillZones() || TheTerrainLogic->isWaterGridEnabled() )
		return FALSE;
	Int areas = 0;
	PolygonTrigger::getWaterAreas( &areas );
	if( areas != 1 )
		return FALSE;
	for( Int i = 0; i <= LAYER_LAST; ++i )
		if( !m_layers[ i ].isUnused() )
			return FALSE;

	// (G573) sorted once and the sea climbs higher: room for what may come, or every step of its way up sorts them all again (22 ms, three times a second)
	if( climbs )
		top = min( top + 64, SeaCells::NEVER - 1 );

	const Int64 t0 = Clock_Ticks();
	SeaCells *sea = m_seaCells = NEW SeaCells;
	sea->water = water;
	sea->width = m_extent.hi.x + 1;
	sea->height = m_extent.hi.y + 1;
	sea->top = top;
	sea->all = TRUE;
	const size_t count = (size_t)sea->width * sea->height;
	sea->corners.resize( (size_t)( sea->width + 1 ) * ( sea->height + 1 ) );
	sea->low.resize( count );
	sea->still.resize( count );
	sea->done.assign( count, 0 );
	SeaMove m;
	m.sea = sea;
	m.cells = m_blockOfMapCells;
	m.area = water->m_polygon;
	m.level = 0;
	ICoord3D anywhere;
	anywhere.x = anywhere.y = anywhere.z = 0;
	m.area->pointInTrigger( anywhere );		// it works its bounds out when it is asked first: here, not on eight threads
	LogicJobs::parallel_for( sea->width + 1, 8, seaCornersJob, &m );
	LogicJobs::parallel_for( sea->width, 8, seaLowsJob, &m );
	LogicJobs::parallel_for( sea->width, 8, seaCliffsNearJob, &m );
	std::vector< UnsignedByte >().swap( sea->corners );
	Int *start = sea->start;
	memset( start, 0, sizeof( sea->start ) );
	for( size_t c = 0; c < count; ++c )
	{
		if( sea->done[ c ] )
			sea->still[ c ] |= SeaCells::CLIFF_NEAR;
		if( sea->low[ c ] != SeaCells::NEVER )
			++start[ sea->low[ c ] + 1 ];
	}
	for( Int l = 0; l < SeaCells::LEVELS; ++l )
		start[ l + 1 ] += start[ l ];
	sea->order.resize( start[ SeaCells::NEVER ] );
	Int next[ SeaCells::LEVELS ];
	memcpy( next, start, sizeof( next ) );
	for( size_t c = 0; c < count; ++c )
		if( sea->low[ c ] != SeaCells::NEVER )
			sea->order[ next[ sea->low[ c ] ]++ ] = (UnsignedInt)c;
	const Int64 freq = Clock_Ticks_Per_Second();
	DEBUG_LOG(( "SEA CELLS frame %u: %d of %d cells lie under %d, sorted in %.1f ms\n", TheGameLogic->getFrame(), (Int)sea->order.size(), (Int)count, top,
		freq > 0 ? 1000.0 * (double)( Clock_Ticks() - t0 ) / (double)freq : 0.0 ));
	return TRUE;
}

/** The point (x, y) of the map's squares, a corner of four cells, has gone lower (a building has levelled its ground). */
void Pathfinder::noteGroundFlattened( Int x, Int y )
{
	SeaCells *sea = m_seaCells;
	if( sea == NULL )
		return;
	const Real ground = TheTerrainLogic->getGroundHeight( (Real)x * PATHFIND_CELL_SIZE_F, (Real)y * PATHFIND_CELL_SIZE_F );
	if( ground >= (Real)sea->top )
		return;
	ICoord3D at;
	at.x = x * PATHFIND_CELL_SIZE;
	at.y = y * PATHFIND_CELL_SIZE;
	at.z = 0;
	if( !sea->water->m_polygon->pointInTrigger( at ) )
		return;
	const UnsignedByte low = (UnsignedByte)( ground > 0.0f ? REAL_TO_INT_FLOOR( ground ) : 0 );
	for( Int k = max( 0, x - 1 ); k <= min( sea->width - 1, x ); ++k )
		for( Int l = max( 0, y - 1 ); l <= min( sea->height - 1, y ); ++l )
		{
			const UnsignedInt cell = (UnsignedInt)( k * sea->height + l );
			if( sea->low[ cell ] <= low )
				continue;
			sea->low[ cell ] = low;
			sea->again.push_back( cell );
			if( !( sea->still[ cell ] & SeaCells::LOWERED ) )
			{
				sea->still[ cell ] |= SeaCells::LOWERED;
				sea->lowered.push_back( cell );
			}
		}
}

/** What stood on these cells has gone, and left them clear whatever is over them. */
void Pathfinder::cellsLeftFree( const IRegion2D &bounds )
{
	SeaCells *sea = m_seaCells;
	if( sea == NULL )
		return;
	for( Int x = max( 0, bounds.lo.x ); x <= min( sea->width - 1, bounds.hi.x ); ++x )
		for( Int y = max( 0, bounds.lo.y ); y <= min( sea->height - 1, bounds.hi.y ); ++y )
			if( sea->low[ x * sea->height + y ] != SeaCells::NEVER )
				sea->again.push_back( (UnsignedInt)( x * sea->height + y ) );
}

/** The sea has gone from one height to another, both whole numbers: see SeaCells. */
Bool Pathfinder::moveTheSea( const WaterHandle *water, Real from, Real to )
{
	const Int before = REAL_TO_INT_FLOOR( from ), now = REAL_TO_INT_FLOOR( to );
	if( (Real)before != from || (Real)now != to || before < 0 || now < 0 || !readySeaCells( water, max( before, now ) ) )
		return FALSE;
	const Int64 t0 = Clock_Ticks();
	dropSuspendedSearch();		// as classifyMap does: its cells' records are given back below

	SeaCells &sea = *m_seaCells;
	SeaMove m;
	m.sea = &sea;
	m.cells = m_blockOfMapCells;
	m.area = water->m_polygon;
	m.level = now;
	const Int lo = min( before, now ), hi = max( before, now );
	std::vector< UnsignedInt > &work = sea.work;
	work.clear();
	for( Int k = sea.start[ lo ]; k < sea.start[ hi ]; ++k )
		if( !( sea.still[ sea.order[ k ] ] & SeaCells::LOWERED ) )
			work.push_back( sea.order[ k ] );
	for( size_t k = 0; k < sea.lowered.size(); ++k )
		if( (Int)sea.low[ sea.lowered[ k ] ] >= lo && (Int)sea.low[ sea.lowered[ k ] ] < hi )
			work.push_back( sea.lowered[ k ] );
	if( sea.all )
	{
		if( sea.done.size() < (size_t)sea.width )
			sea.done.resize( sea.width );
		LogicJobs::parallel_for( sea.width, 8, seaLookJob, &m );
		sea.again.clear();
		for( Int x = 0; x < sea.width; ++x )
			if( sea.done[ x ] )
				for( Int y = 0; y < sea.height; ++y )
					sea.again.push_back( (UnsignedInt)( x * sea.height + y ) );
		sea.all = FALSE;
	}
	else
	{
		std::sort( sea.again.begin(), sea.again.end() );
		sea.again.erase( std::unique( sea.again.begin(), sea.again.end() ), sea.again.end() );
	}
	for( size_t k = 0; k < sea.again.size(); ++k )
	{
		const UnsignedInt cell = sea.again[ k ];
		const Int low = sea.low[ cell ];
		if( low == SeaCells::NEVER || ( low >= lo && low < hi ) || m_blockOfMapCells[ cell ].friend_holdsObstacle() )
			continue;		// not the sea's, on the list already, or built on
		if( ( low < now ) != ( m_blockOfMapCells[ cell ].getType() == PathfindCell::CELL_WATER ) )
			work.push_back( cell );
	}
	sea.again.clear();

	const Int count = (Int)work.size();
	if( sea.done.size() < (size_t)count )
		sea.done.resize( count );
	if( count > 0 )
		LogicJobs::parallel_for( count, 512, seaMoveJob, &m );
	Int changed = 0, rings = 0;
	for( Int k = 0; k < count; ++k )
	{
		const UnsignedByte done = sea.done[ k ];
		if( done == 0 )
			continue;
		if( done & SEA_CHANGED )
			++changed;
		if( done & SEA_HAS_INFO )
			m_blockOfMapCells[ work[ k ] ].releaseInfo();
		if( done & SEA_RINGS )
		{
			// a cliff within two cells: its ring, and the ring round that, reach as far as this one's neighbours
			const Int x = (Int)( work[ k ] / (UnsignedInt)sea.height ), y = (Int)( work[ k ] % (UnsignedInt)sea.height );
			++rings;
			for( Int i = max( 0, x - 2 ); i <= min( sea.width - 1, x + 2 ); ++i )
				for( Int j = max( 0, y - 2 ); j <= min( sea.height - 1, y + 2 ); ++j )
				{
					PathfindCell &c = m_map[ i ][ j ];
					if( c.friend_holdsObstacle() || ( c.getType() == PathfindCell::CELL_RUBBLE && ( i != x || j != y ) ) )
						continue;
					const PathfindCell::CellType kind = seaKind( m, i, j );
					if( c.getType() != kind )
						++changed;
					c.friend_setKind( kind, seaPinched( m, i, j, kind ) );
					if( i == x && j == y )
						c.releaseInfo();
				}
		}
	}
	g_pfKindChanges += (UnsignedInt)changed;
	if( now < before )
		footprintsLeftDry( now, before );
	markClearanceDirty();
	m_zoneManager.setNextFrameToCalculateZones( TheGameLogic->getFrame() );

#ifdef DEBUG_LOGGING
	const Int64 freq = Clock_Ticks_Per_Second();
	const Real ms = freq > 0 ? 1000.0f * (Real)( Clock_Ticks() - t0 ) / (Real)freq : 0.0f;
	static Int s_check = -1;
	if( s_check < 0 )
		s_check = GameLogic_autoTestCode( 88, NULL ) ? 1 : 0;
	if( s_check || ms > 3.0f || now % 20 == 0 )
		DEBUG_LOG(( "SEA MOVES frame %u: %d to %d, %d cells looked at, %d changed, %d by a cliff, %d lowered, %d stand in it, %.2f ms\n", TheGameLogic->getFrame(), before, now,
			count, changed, rings, (Int)sea.lowered.size(), (Int)m_standsInSea.size(), ms ));
	if( s_check )
		checkSeaCells( now );
#endif
	return TRUE;
}

/** What stands on the sea's floor gets its footprint in the cells the sea has left. */
void Pathfinder::footprintsLeftDry( Int from, Int to )
{
	SeaCells &sea = *m_seaCells;
	SeaMove m;
	m.sea = &sea;
	m.cells = m_blockOfMapCells;
	m.area = NULL;
	m.level = from;
	std::vector< ICoord2D > cells;
	size_t kept = 0;
	for( size_t n = 0; n < m_standsInSea.size(); ++n )
	{
		Object *obj = TheGameLogic->findObjectByID( m_standsInSea[ n ] );
		if( obj == NULL )
			continue;
		cells.clear();
		footprintCells( obj, cells );
		Bool wet = FALSE;
		IRegion2D laid;
		laid.lo.x = laid.lo.y = 0x7FFFFFFF;
		laid.hi.x = laid.hi.y = -1;
		for( size_t k = 0; k < cells.size(); ++k )
		{
			PathfindCell &c = m_map[ cells[ k ].x ][ cells[ k ].y ];
			if( c.getType() == PathfindCell::CELL_WATER )
				wet = TRUE;
			else if( c.setTypeAsObstacle( obj, false, cells[ k ] ) )
			{
				laid.lo.x = min( laid.lo.x, cells[ k ].x );
				laid.lo.y = min( laid.lo.y, cells[ k ].y );
				laid.hi.x = max( laid.hi.x, cells[ k ].x );
				laid.hi.y = max( laid.hi.y, cells[ k ].y );
			}
		}
		// the marks round it, as a building's
		for( Int x = max( 0, laid.lo.x - 1 ); x <= min( sea.width - 1, laid.hi.x + 1 ); ++x )
			for( Int y = max( 0, laid.lo.y - 1 ); y <= min( sea.height - 1, laid.hi.y + 1 ); ++y )
			{
				PathfindCell &c = m_map[ x ][ y ];
				if( !c.friend_holdsObstacle() && c.getType() == PathfindCell::CELL_CLEAR )
					c.friend_setKind( PathfindCell::CELL_CLEAR, seaPinched( m, x, y, PathfindCell::CELL_CLEAR ) );
			}
		if( wet )
			m_standsInSea[ kept++ ] = m_standsInSea[ n ];
	}
	m_standsInSea.resize( kept );
}

/// the cells internal_classifyObjectFootprint gives the object, some of them more than once
void Pathfinder::footprintCells( Object *obj, std::vector< ICoord2D > &cells )
{
	const Coord3D *pos = obj->getPosition();
	ICoord2D at;
	if( obj->getGeometryInfo().getGeomType() == GEOMETRY_BOX )
	{
		const Real angle = obj->getOrientation();
		const Real halfsizeX = obj->getGeometryInfo().getMajorRadius();
		const Real halfsizeY = obj->getGeometryInfo().getMinorRadius();
		const Real c = (Real)Cos(angle);
		const Real s = (Real)Sin(angle);
		const Real STEP_SIZE = PATHFIND_CELL_SIZE_F * 0.5f;
		const Int numStepsX = REAL_TO_INT_CEIL(2.0f * halfsizeX / STEP_SIZE);
		const Int numStepsY = REAL_TO_INT_CEIL(2.0f * halfsizeY / STEP_SIZE);
		Real tl_x = pos->x - halfsizeX*c - halfsizeY*s;
		Real tl_y = pos->y + halfsizeY*c - halfsizeX*s;
		for( Int iy = 0; iy < numStepsY; ++iy, tl_x += s * STEP_SIZE, tl_y += -c * STEP_SIZE )
		{
			Real x = tl_x, y = tl_y;
			for( Int ix = 0; ix < numStepsX; ++ix, x += c * STEP_SIZE, y += s * STEP_SIZE )
			{
				at.x = REAL_TO_INT_FLOOR((x + 0.5f)/PATHFIND_CELL_SIZE_F);
				at.y = REAL_TO_INT_FLOOR((y + 0.5f)/PATHFIND_CELL_SIZE_F);
				if( at.x >= 0 && at.y >= 0 && at.x < m_extent.hi.x && at.y < m_extent.hi.y )
					cells.push_back( at );
			}
		}
	}
	else
	{
		const Real radius = obj->getGeometryInfo().getMajorRadius();
		const Int left = REAL_TO_INT_FLOOR(0.5f + (pos->x - radius)/PATHFIND_CELL_SIZE_F)-1;
		const Int below = REAL_TO_INT_FLOOR(0.5f + (pos->y - radius)/PATHFIND_CELL_SIZE_F)-1;
		const Real size = radius/PATHFIND_CELL_SIZE_F + 0.4f;
		const Real cx = pos->x/PATHFIND_CELL_SIZE_F, cy = pos->y/PATHFIND_CELL_SIZE_F;
		const Int right = left + 2*size + 2, above = below + 2*size + 2;
		for( at.y = below; at.y < above; ++at.y )
			for( at.x = left; at.x < right; ++at.x )
			{
				const Real dx = at.x + 0.5f - cx, dy = at.y + 0.5f - cy;
				if( dx*dx + dy*dy <= size*size && at.x >= 0 && at.y >= 0 && at.x < m_extent.hi.x && at.y < m_extent.hi.y )
					cells.push_back( at );
			}
	}
}

/** A test's "88:1": the kinds the whole recalculation would have laid, beside those the cells have. */
void Pathfinder::checkSeaCells( Int height )
{
#ifdef DEBUG_LOGGING
	const Int w = m_extent.hi.x + 1, h = m_extent.hi.y + 1;
	std::vector< UnsignedByte > kind( (size_t)w * h );
	Int x, y;
	for( x = 0; x < w; ++x )
		for( y = 0; y < h; ++y )
		{
			const Real x0 = (Real)x * PATHFIND_CELL_SIZE_F, y0 = (Real)y * PATHFIND_CELL_SIZE_F, x1 = x0 + PATHFIND_CELL_SIZE_F, y1 = y0 + PATHFIND_CELL_SIZE_F;
			UnsignedByte k = TheTerrainLogic->isCliffCell( x0, y0 ) ? PathfindCell::CELL_CLIFF : PathfindCell::CELL_CLEAR;
			if( TheTerrainLogic->isUnderwater( x0, y0 ) || TheTerrainLogic->isUnderwater( x0, y1 ) || TheTerrainLogic->isUnderwater( x1, y1 ) || TheTerrainLogic->isUnderwater( x1, y0 ) )
				k = PathfindCell::CELL_WATER;
			if( m_map[ x ][ y ].friend_holdsObstacle() )
				k = PathfindCell::CELL_OBSTACLE;
			kind[ (size_t)x * h + y ] = k;
		}
	Int differ = 0, rubble = 0, firstX = -1, firstY = -1, firstIs = 0, firstShould = 0;
	for( x = 0; x < w; ++x )
		for( y = 0; y < h; ++y )
		{
			UnsignedByte k = kind[ (size_t)x * h + y ];
			if( k == PathfindCell::CELL_CLEAR )
				for( Int i = max( 0, x - 1 ); i <= min( w - 1, x + 1 ) && k == PathfindCell::CELL_CLEAR; ++i )
					for( Int j = max( 0, y - 1 ); j <= min( h - 1, y + 1 ); ++j )
						if( kind[ (size_t)i * h + j ] == PathfindCell::CELL_CLIFF )
						{
							k = PathfindCell::CELL_CLIFF;
							break;
						}
			const Int is = m_map[ x ][ y ].getType();
			if( is == k )
				continue;
			if( is == PathfindCell::CELL_RUBBLE )
			{
				++rubble;
				continue;
			}
			if( differ++ == 0 )
			{
				firstX = x; firstY = y; firstIs = is; firstShould = k;
			}
		}
	DEBUG_LOG(( "SEA CHECK frame %u: the sea at %d, %d cells are not what the whole map's walk makes them (%d of rubble besides)", TheGameLogic->getFrame(), height, differ, rubble ));
	if( differ )
		DEBUG_LOG(( ", the first %d,%d is %d and should be %d", firstX, firstY, firstIs, firstShould ));
	DEBUG_LOG(( "\n" ));
#endif
}

/**
 * Show all cells touched in the last search
 */
void Pathfinder::debugShowSearch(  Bool pathFound  )
{
	if (!TheGlobalData->m_debugAI) {
		return;
	}
#if defined _DEBUG || defined _INTERNAL
	extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);

	// show all explored cells for debugging
	PathfindCell *s;

		
	RGBColor color;
	color.red = color.blue = color.green = 1;
	if (!pathFound) {
		addIcon(NULL, 0, 0, color);	 // erase.
	}

	for( s = m_openList; s; s=s->getNextOpen() )
	{
		// create objects to show path - they decay
		RGBColor color;
		color.red = color.green = 0;
		color.blue = 1;

		Coord3D pos;
		pos.x = ((Real)s->getXIndex() + 0.5f) * PATHFIND_CELL_SIZE_F;
		pos.y = ((Real)s->getYIndex() + 0.5f) * PATHFIND_CELL_SIZE_F;
		pos.z = TheTerrainLogic->getLayerHeight( pos.x, pos.y, s->getLayer() ) + 0.5f;
		addIcon(&pos, PATHFIND_CELL_SIZE_F*.6f, 200, color);
	}

	for( s = m_closedList; s; s=s->getNextOpen() )
	{
		// create objects to show path - they decay
		// create objects to show path - they decay
		RGBColor color;
		color.red = color.blue = 1;
		color.green = 0;
		if (!pathFound)	color.blue = 0;

		Int length=200;
		if (!pathFound) 
			length *= 2;

		Coord3D pos;
		pos.x = ((Real)s->getXIndex() + 0.5f) * PATHFIND_CELL_SIZE_F;
		pos.y = ((Real)s->getYIndex() + 0.5f) * PATHFIND_CELL_SIZE_F;
		pos.z = TheTerrainLogic->getLayerHeight( pos.x, pos.y, s->getLayer()) + 0.5f;
		addIcon(&pos, PATHFIND_CELL_SIZE_F*.6f, length, color);
	}
#endif
}

Locomotor* Pathfinder::chooseBestLocomotorForPosition(PathfindLayerEnum layer, LocomotorSet* locomotorSet, const Coord3D* pos )
{
	Int x = REAL_TO_INT_FLOOR(pos->x/PATHFIND_CELL_SIZE);
	Int y = REAL_TO_INT_FLOOR(pos->y/PATHFIND_CELL_SIZE);
	PathfindCell* cell = getCell(layer, x, y );
	// off the map? call it CELL_CLEAR...
	PathfindCell::CellType celltype = cell ? cell->getType() : PathfindCell::CELL_CLEAR;

	LocomotorSurfaceTypeMask acceptableSurfaces = validLocomotorSurfacesForCellType(celltype);
	return locomotorSet->findLocomotor(acceptableSurfaces);
}

/*static*/ LocomotorSurfaceTypeMask Pathfinder::validLocomotorSurfacesForCellType(PathfindCell::CellType t)
{
	if (t == PathfindCell::CELL_OBSTACLE) {
		return LOCOMOTORSURFACE_AIR;
	}
	if (t == PathfindCell::CELL_IMPASSABLE) {
		return LOCOMOTORSURFACE_AIR;
	}
	if (t == PathfindCell::CELL_BRIDGE_IMPASSABLE) {
		return LOCOMOTORSURFACE_AIR;
	}
	if (t==PathfindCell::CELL_CLEAR) {
		return LOCOMOTORSURFACE_GROUND | LOCOMOTORSURFACE_AIR;
	}
	if (t == PathfindCell::CELL_WATER) {
		return LOCOMOTORSURFACE_WATER | LOCOMOTORSURFACE_AIR;
	}
	if (t == PathfindCell::CELL_RUBBLE) {
		return LOCOMOTORSURFACE_RUBBLE | LOCOMOTORSURFACE_AIR;
	}
	if ( (t == PathfindCell::CELL_CLIFF) ) {
		return LOCOMOTORSURFACE_CLIFF | LOCOMOTORSURFACE_AIR;
	}
	return NO_SURFACES;
}

//
// Return true if we can move onto this position
//
Bool Pathfinder::validMovementTerrain( PathfindLayerEnum layer, const Locomotor* locomotor, const Coord3D *pos)
{
	Int x = REAL_TO_INT_FLOOR(pos->x/PATHFIND_CELL_SIZE);
	Int y = REAL_TO_INT_FLOOR(pos->y/PATHFIND_CELL_SIZE);

	PathfindCell *toCell = NULL;
	toCell = getCell( layer, x, y );

	if (toCell == NULL)
		return false;
	if (toCell->getType()==PathfindCell::CELL_OBSTACLE) return true;
	if (toCell->getType()==PathfindCell::CELL_IMPASSABLE) return true;
	if (toCell->getLayer()!=LAYER_GROUND && toCell->getLayer() == PathfindCell::CELL_CLEAR) {
		return true; 
	}
	// check validity of destination cell
	LocomotorSurfaceTypeMask acceptableSurfaces = validLocomotorSurfacesForCellType(toCell->getType());
	if ((locomotor->getLegalSurfaces() & acceptableSurfaces) == 0)
		return false;
	return true;
}

//
// Releases the cells on the open & closed lists.
//
void Pathfinder::cleanOpenAndClosedLists(void) {
	m_probeBestDistSqr = 0x7FFFFFFF;	// a new search gets a fresh probe budget
	PathfindCell::setOpenListSeed( NULL );
	Int count = 0;
	if (m_openList) {
		count += PathfindCell::releaseOpenList(m_openList);
		m_openList = NULL;
	}		 
	if (m_closedList) {
		count += PathfindCell::releaseClosedList(m_closedList);
		m_closedList = NULL;
	}		 
	m_cumulativeCellsAllocated += count;
	if (count)
		REPLAY_TRACE(( "cells +%d =%d", count, m_cumulativeCellsAllocated ));	// (v142) the replay trace
//#ifdef _DEBUG
#if 0
	// Check for dangling cells.
	for( int j=0; j<=m_extent.hi.y; j++ )
		for( int i=0; i<=m_extent.hi.x; i++ )
			if (m_map[ i ][ j ].hasInfo()) {
				DEBUG_ASSERTCRASH((m_map[i][j].getXIndex()==i && m_map[i][j].getYIndex()==j), ("Wrong cell coordinates"));
				Bool needInfo = (m_map[ i ][ j ].getType() == PathfindCell::CELL_OBSTACLE);
				if (m_map[i][j].isAircraftGoal()) {
					needInfo = true;
				}
				if (m_map[i][j].getFlags() != PathfindCell::NO_UNITS)  {
					needInfo = true;
				}				
				if (!needInfo) {
					DEBUG_LOG(("leaked cell %d, %d\n", m_map[i][j].getXIndex(), m_map[i][j].getYIndex()));
					m_map[i][j].releaseInfo();
				}
				DEBUG_ASSERTCRASH((needInfo), ("Minor temporary memory leak - Extra cell allocated.  Tell JBA steps if repeatable."));
			};
	//DEBUG_LOG(("Pathfind used %d cells.\n", count));
#endif
//#endif

}

/// the main search ended: its lists go back, and the cells it charged to earlier frames are not
/// charged again to this one
void Pathfinder::closeSearch( void )
{
	cleanOpenAndClosedLists();
	m_cumulativeCellsAllocated -= m_search.credited;
	m_search.credited = 0;
	m_search.owner = INVALID_ID;
}

/// a stopped search nobody is going to want, or one whose cells are about to be reclassified
void Pathfinder::dropSuspendedSearch( void )
{
	if (m_search.owner == INVALID_ID)
		return;
	if (m_search.done) {
		if (m_search.result)
			m_search.result->deleteInstance();
		m_search.result = NULL;
		m_search.done = FALSE;
		m_search.owner = INVALID_ID;
		return;
	}
	m_isTunneling = false;
	closeSearch();
	m_search.goalCell->releaseInfo();
}

/** Another search is about to use the open and closed lists while a stopped one still has its
	* cells on them.  So the stopped one is finished now, past the frame's budget, and the answer is
	* kept for its unit's next turn in the queue.  A unit that no longer wants that answer - gone,
	* asking for somewhere else, or itself the one asking now - just loses the search. */
void Pathfinder::settleSuspendedSearch( void )
{
	if (m_search.owner == INVALID_ID || m_search.done)
		return;
	Object *obj = TheGameLogic->findObjectByID( m_search.owner );
	AIUpdateInterface *ai = obj ? obj->getAIUpdateInterface() : NULL;
	const Coord3D *wanted = ai ? ai->friend_getRequestedDestination() : NULL;
	if (ai == NULL || !ai->isWaitingForPath() || m_search.owner == m_queueOwnerID ||
			wanted->x != m_search.rawTo.x || wanted->y != m_search.rawTo.y) {
		dropSuspendedSearch();
		return;
	}
	const ObjectID owner = m_search.owner;
	const ObjectID ignoreID = m_ignoreObstacleID;
	const Bool ignoreSites = m_ignoreUnderConstruction;
	const Player *sitesOf = m_ignoreUnderConstructionFor;
	const Bool restricted = m_lastSearchRestricted;
	Path *path = continueFindPath( obj, ai->getLocomotorSet(), FALSE );
	m_ignoreObstacleID = ignoreID;
	m_ignoreUnderConstruction = ignoreSites;
	m_ignoreUnderConstructionFor = sitesOf;
	m_lastSearchRestricted = restricted;
	m_search.owner = owner;
	m_search.done = TRUE;
	m_search.result = path;
}


//-------------------------------------------------------------------------------------------------
/** Is this obstacle cell one the builder now searching is allowed to walk over - a structure that
	* is still going up?  It is the one unit that has to be able to leave a site it has just filled
	* in: a row of structures laid across the only way out of a base used to shut the dozer in behind
	* its own work, and it can hardly demolish its way back out.  Only builders get this,
	* setIgnoreUnderConstruction is off for everyone else.
	*
	* Asked in two places that have to agree - whether the cell may be entered at all, and what
	* entering it costs.  If only the first said yes the search would open the cell and then price it
	* like a wall, and "allowed through" comes out as "walks all the way around it". */
//-------------------------------------------------------------------------------------------------
Bool Pathfinder::builderMayCross( const PathfindCell *cell ) const
{
	if (!m_ignoreUnderConstruction || cell == NULL || cell->getType() != PathfindCell::CELL_OBSTACLE)
		return false;

	Object *obstacle = TheGameLogic->findObjectByID( cell->getObstacleID() );
	// (G34c, 2026-12-12) its own player's sites only.  Any builder
	// walked through anybody's site, allies' and enemies'.
	return obstacle != NULL && obstacle->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) &&
				 m_ignoreUnderConstructionFor != NULL && obstacle->getControllingPlayer() == m_ignoreUnderConstructionFor;
}

//-------------------------------------------------------------------------------------------------
/** A footprint pinches the ring of clear cells around itself (MARK_BORDER_PINCHED in
	* internal_classifyObjectFootprint), and a pinched cell is where Path::optimize stops
	* straightening.  That ring is what a building leans on to keep straightened lines out of itself -
	* the line test has no cell-type check of its own - so it has to be lifted, and only lifted, where
	* the building is one this builder may walk over.  Left in place, the crossing came out of the
	* search as the raw cell staircase, and a turn every cell is the stall the player sees. */
//-------------------------------------------------------------------------------------------------
Bool Pathfinder::builderMayCrossPinch( Int cellX, Int cellY, PathfindLayerEnum layer )
{
	if (!m_ignoreUnderConstruction)
		return false;

	// the orthogonal neighbours, which are the ones that set the border pinch
	if (builderMayCross( getCell( layer, cellX - 1, cellY ) )) return true;
	if (builderMayCross( getCell( layer, cellX + 1, cellY ) )) return true;
	if (builderMayCross( getCell( layer, cellX, cellY - 1 ) )) return true;
	if (builderMayCross( getCell( layer, cellX, cellY + 1 ) )) return true;

	return false;
}

//
// Return true if we can move onto this position
//
/** (G390) */
Bool Pathfinder::validMovementPositionIgnoring( ObjectID obstacle, Bool sites, const Player *sitesFor, Bool isCrusher, PathfindLayerEnum layer,
	const LocomotorSet &locomotorSet, const Coord3D *pos )
{
	const ObjectID obstacleWas = m_ignoreObstacleID;
	const Bool sitesWere = m_ignoreUnderConstruction;
	const Player *sitesWereFor = m_ignoreUnderConstructionFor;
	setIgnoreObstacleID( obstacle );
	setIgnoreUnderConstruction( sites, sitesFor );
	const Bool valid = validMovementPosition( isCrusher, layer, locomotorSet, pos );
	m_ignoreObstacleID = obstacleWas;
	m_ignoreUnderConstruction = sitesWere;
	m_ignoreUnderConstructionFor = sitesWereFor;
	return valid;
}

Bool Pathfinder::validMovementPosition( Bool isCrusher, LocomotorSurfaceTypeMask acceptableSurfaces,
																			 PathfindCell *toCell, PathfindCell *fromCell )
{
	if (toCell == NULL)
		return false;

	// check if the destination cell is classified as an obstacle,
	// and we happen to be ignoring it
	if (toCell->isObstaclePresent( m_ignoreObstacleID ))
		return true;

	// a builder walks through anything that is still going up
	if (builderMayCross( toCell ))
		return true;

	if (isCrusher && toCell->isObstacleFence()) {
		return true;
	}

	// check validity of destination cell
	LocomotorSurfaceTypeMask cellSurfaces = validLocomotorSurfacesForCellType(toCell->getType());
	if ((cellSurfaces & acceptableSurfaces) == 0)
		return false;

#if 0	
	//
	// For diagonal moves, check neighboring vertical and horizontal
	// steps as well to avoid "squeezing through a crack".
	//
	if (fromCell)
	{
		ICoord2D delta;

		delta.x = toCell->getXIndex() - fromCell->getXIndex();
		delta.y = toCell->getYIndex() - fromCell->getYIndex();

		if (delta.x != 0 && delta.y != 0)
		{
			// test vertical movement
			PathfindCell *otherCell = getCell( toCell->getXIndex(), fromCell->getYIndex() );
			Bool open = true;

			// check if cell is on the map
			if (otherCell == NULL)
				open = false;

			// check if we can move onto this new cell
			if (validMovementPosition( locomotorSet, otherCell, fromCell ) == false)
				open = false;

			// test horizontal movement
			if (open == false)
			{
				otherCell = getCell( fromCell->getXIndex(), toCell->getYIndex() );

				// check if cell is on the map
				if (otherCell == NULL)
					return false;

				// check if we can move onto this new cell
				if (validMovementPosition( locomotorSet, otherCell, fromCell ) == false)
					return false;
			}
		}
	}
#endif

	return true;
}

/**
 * Checks to see if obj can occupy the pathfind cell at x,y.
 * Returns false if there is another unit's goal already there.
 * Assumes your locomotor already said you can go there.
 */
Bool Pathfinder::checkDestination(const Object *obj, Int cellX, Int cellY, PathfindLayerEnum layer, Int iRadius, Bool centerInCell)
{
	// If obj==NULL, means we are checking for any ground units present.  jba.
	Int numCellsAbove = iRadius;
	if (centerInCell) numCellsAbove++;
	Bool checkForAircraft = false;
	Int i, j;
	ObjectID ignoreId = INVALID_ID;
	ObjectID objID = INVALID_ID;
	if (obj && obj->getAIUpdateInterface()) {
		ignoreId =  pfUnitIgnoredObstacle(obj);		// (G105b) its own, or a fallback search's
		checkForAircraft = obj->getAI()->isAircraftThatAdjustsDestination();
		objID = obj->getID();
	}
	for (i=cellX-iRadius; i<cellX+numCellsAbove; i++) {
		for (j=cellY-iRadius; j<cellY+numCellsAbove; j++) {
			PathfindCell	*cell = getCell(layer, i, j);
			if (cell) {
				if (checkForAircraft) {
					if (!cell->isAircraftGoal()) continue;
					if (cell->getGoalAircraft()==objID) continue;
					REPLAY_TRACE(( "cd (%d,%d) at (%d,%d) air %u", cellX, cellY, i, j, (UnsignedInt)cell->getGoalAircraft() ));	// (2026-12-02)
					return false;
				}
				if (cell->getType()==PathfindCell::CELL_OBSTACLE) {
					if (cell->isObstaclePresent( ignoreId ))
						continue;
					REPLAY_TRACE(( "cd (%d,%d) at (%d,%d) obstacle %u", cellX, cellY, i, j, (UnsignedInt)cell->getObstacleID() ));	// (2026-12-02)
					return false;
				}
				if (IS_IMPASSABLE(cell->getType())) {
					REPLAY_TRACE(( "cd (%d,%d) at (%d,%d) type %d", cellX, cellY, i, j, (Int)cell->getType() ));	// (2026-12-02)
					return false;
				}
				if (cell->getFlags() == PathfindCell::NO_UNITS) {
					continue;  // Nobody is here, so it's ok.
				} 
				ObjectID goalUnitID = cell->getGoalUnit();
				if (goalUnitID==objID) {
					continue; // we got it.
				} else if (ignoreId==goalUnitID) {
					continue; // we are ignoring it.
				} else if (goalUnitID!=INVALID_ID) {
					if (obj==NULL) {
						return false;
					}
					Object *unit = TheGameLogic->findObjectByID(goalUnitID);
					if (unit) {
						// order matters: we want to know if I consider it to be an ally, not vice versa
						if (obj->getRelationship(unit) == ALLIES) {
							REPLAY_TRACE(( "cd (%d,%d) at (%d,%d) ally %u", cellX, cellY, i, j, (UnsignedInt)goalUnitID ));	// (2026-12-02)
							return false; 	// Don't usurp your allies goals.  jba.
						}	
						if (cell->getFlags()==PathfindCell::UNIT_PRESENT_FIXED) {
							Bool canCrush = obj->canCrushOrSquish(unit, TEST_CRUSH_OR_SQUISH);
							if (!canCrush) {
								REPLAY_TRACE(( "cd (%d,%d) at (%d,%d) fixed %u", cellX, cellY, i, j, (UnsignedInt)goalUnitID ));	// (2026-12-02)
								return false; // Don't move to an occupied cell.
							}							
						}
					}
				}
			} else {
				REPLAY_TRACE(( "cd (%d,%d) at (%d,%d) off", cellX, cellY, i, j ));	// (2026-12-02)
				return false; // off the map, so can't place here.
			}
		}
	}	

	return true;
}

/* (G121b) logging only: the cells from a unit that keeps asking the same path to its goal, one character a cell -
	 '.' open, 'I' the obstacle it is told to ignore, 'O' another obstacle, 'C' cliff, 'W' water, 'R' rubble, 'X' other
	 impassable; upper case where units stand or have their goal in it is not marked separately but 'u' replaces '.'
	 for a cell with a unit in it - and whether the unit could stand on each corner position around it (checkDestination) */
void Pathfinder::debugChronicArea( const Object *obj, const Coord3D *goal, ObjectID ignoreId )
{
#ifdef DEBUG_LOGGING
	if( obj == NULL || goal == NULL )
		return;
	Int radius = 0;
	Bool center = TRUE;
	getRadiusAndCenter( obj, radius, center );
	const PathfindLayerEnum layer = obj->getLayer();
	ICoord2D a, b;
	worldToCell( obj->getPosition(), &a );
	worldToCell( goal, &b );
	const Int x0 = ( a.x < b.x ? a.x : b.x ) - 3, x1 = ( a.x > b.x ? a.x : b.x ) + 3;
	const Int y0 = ( a.y < b.y ? a.y : b.y ) - 3, y1 = ( a.y > b.y ? a.y : b.y ) + 3;
	if( x1 - x0 > 24 || y1 - y0 > 24 )
	{
		DEBUG_LOG(( "CHRONIC CELLS: too far apart to draw, (%d,%d) to (%d,%d)\n", a.x, a.y, b.x, b.y ));
		return;
	}
	const ObjectID saved = m_ignoreObstacleID;
	m_ignoreObstacleID = ignoreId;
	DEBUG_LOG(( "CHRONIC CELLS: unit cell (%d,%d), goal cell (%d,%d), radius %d, centre in cell %d, ignoring %u; rows from y=%d up, columns from x=%d\n",
		a.x, a.y, b.x, b.y, radius, (Int)center, (UnsignedInt)ignoreId, y1, x0 ));
	for( Int y = y1; y >= y0; --y )
	{
		char row[ 64 ];
		Int n = 0;
		for( Int x = x0; x <= x1 && n < 60; ++x )
		{
			PathfindCell *cell = getCell( layer, x, y );
			char c = '?';
			if( cell )
			{
				switch( cell->getType() )
				{
					case PathfindCell::CELL_CLEAR: c = '.'; break;
					case PathfindCell::CELL_WATER: c = 'W'; break;
					case PathfindCell::CELL_CLIFF: c = 'C'; break;
					case PathfindCell::CELL_RUBBLE: c = 'R'; break;
					case PathfindCell::CELL_OBSTACLE: c = ( ignoreId != INVALID_ID && cell->isObstaclePresent( ignoreId ) ) ? 'I' : 'O'; break;
					default: c = 'X'; break;
				}
				if( c == '.' && cell->getFlags() != PathfindCell::NO_UNITS )
					c = 'u';
				if( x == a.x && y == a.y ) c = ( c == '.' || c == 'u' ) ? '@' : '&';
				if( x == b.x && y == b.y ) c = ( c == 'I' ) ? '*' : ( c == '.' ? '+' : '#' );
			}
			row[ n++ ] = c;
		}
		row[ n ] = 0;
		DEBUG_LOG(( "CHRONIC CELLS y=%4d %s\n", y, row ));
	}
	char stand[ 200 ];
	Int at = 0;
	stand[ 0 ] = 0;
	for( Int dy = -1; dy <= 1; ++dy )
		for( Int dx = -1; dx <= 1; ++dx )
		{
			const Int cx = a.x + dx, cy = a.y + dy;
			const Bool ok = checkDestination( obj, cx, cy, layer, radius, center );
			const Bool val = validMovementPosition( obj->getCrusherLevel() > 0, obj->getAIUpdateInterface() ? obj->getAIUpdateInterface()->getLocomotorSet().getValidSurfaces() : 0, getCell( layer, cx, cy ) );
			at += snprintf( stand + at, sizeof( stand ) - at, "%s(%d,%d)%c%c", at ? " " : "", dx, dy, ok ? 'S' : 's', val ? 'V' : 'v' );
		}
	const Bool goalOk = checkDestination( obj, b.x, b.y, layer, radius, center );
	DEBUG_LOG(( "CHRONIC CELLS: around the unit S=could stand there, V=valid movement: %s; at the goal cell %s\n", stand, goalOk ? "S" : "s" ));
	m_ignoreObstacleID = saved;
#endif
}

/**
 * Checks to see if obj can move through the pathfind cell at x,y.
 * Returns false if there are other units already there.
 * Assumes your locomotor already said you can go there.
 */
Bool Pathfinder::checkForMovement(const Object *obj, TCheckMovementInfo &info)	  
{
	pfBump( PF_MOVECHECK );		// counted, never timed: see the count-only group in the enum
	info.allyFixedCount = 0;
	info.allyMoving = false;
	info.allyGoal = false;
	info.enemyFixed = false;

	const Int		maxAlly = 5;
	ObjectID		allies[maxAlly];
	Int					numAlly = 0;

	if (!obj) return true; // not object can move there.
	ObjectID ignoreId = INVALID_ID;
	if (obj->getAIUpdateInterface()) {
		ignoreId =  pfUnitIgnoredObstacle(obj);		// (G105b) its own, or a fallback search's
	}

	/* An occupancy summary was built here and taken out again: one counter per four-by-four block of
		 cells, maintained on every transition between "nobody here" and "somebody here", so that this
		 function could answer for open ground with one read instead of twenty-five. It works - four
		 matches came back bit-identical, which is the proof the counters never drift - and it buys
		 nothing: the pathfinder's own time fell 2.5% and the mean logic frame did not move at all.

		 The reason is worth keeping. The twenty-five reads it skips are a contiguous walk of a small
		 array, which is the cheap case; what costs money in this function is the cells that DO hold a
		 unit, where it looks the object up, asks the relationship and asks whether it can be crushed.
		 Optimising the empty case optimised the half that was already free. */
	Int numCellsAbove = info.radius;
	if (info.centerInCell) numCellsAbove++;
	const ObjectID myId = obj->getID();
	/* A four-entry memo of the units already met in this window (object, relationship, crush answer)
		 was tried here on 2026-10-27 and taken out: on the 530-unit crowd it halved the time spent in
		 those three calls and added the same back in its own lookups, so the function cost what it did
		 before.  Each cell asks once instead, and a moving unit's relationship is not asked twice. */
	Int i, j;
//	Bool isInfantry = obj->isKindOf(KINDOF_INFANTRY);
	for (i=info.cell.x-info.radius; i<info.cell.x+numCellsAbove; i++) {
		for (j=info.cell.y-info.radius; j<info.cell.y+numCellsAbove; j++) {
			PathfindCell	*cell = getCell(info.layer,i, j);
			if (cell) {
				enum PathfindCell::CellFlags flags = cell->getFlags();
				if ((flags == PathfindCell::UNIT_GOAL) || (flags == PathfindCell::UNIT_GOAL_OTHER_MOVING)) {
					info.allyGoal = true;
				}
				if (flags == PathfindCell::NO_UNITS) {
					continue;  // Nobody is here, so it's ok.
				}
				// read only past the empty test: it goes through the cell's info, which every cell the running
				// search has visited carries, and an empty cell never needed it
				ObjectID posUnit = cell->getPosUnit();
				if (posUnit==myId) {
					continue; // we got it.
				} else if (posUnit==ignoreId) {
					// we are ignoring this one.  EA asked again further down whether the unit's own id was
					// the ignored obstacle; that id is posUnit, so the second ask never fired and is gone.
					continue;
				}	else {
					Bool check = false;
					Object *unit = NULL;
					Int rel = -1;		// asked at most once a cell
					if (flags==PathfindCell::UNIT_PRESENT_MOVING || flags==PathfindCell::UNIT_GOAL_OTHER_MOVING) {
						unit = TheGameLogic->findObjectByID(posUnit);
						// order matters: we want to know if I consider it to be an ally, not vice versa
						if (unit) {
							rel = obj->getRelationship(unit);
							if (rel == ALLIES) {
								info.allyMoving = true;
							}
						}
						if (info.considerTransient) {
							check = true;
						}
					}
					if (flags == PathfindCell::UNIT_PRESENT_FIXED) {
						check = true;
						unit = TheGameLogic->findObjectByID(posUnit);
					}
					if (check && unit) {
#ifdef INFANTRY_MOVES_THROUGH_INFANTRY
						if (obj->isKindOf(KINDOF_INFANTRY) && unit->isKindOf(KINDOF_INFANTRY)) {
							// Infantry can run through infantry.
							continue; //
						}
#endif
						// See if it is an ally.
						// order matters: we want to know if I consider it to be an ally, not vice versa
						if (rel < 0) rel = obj->getRelationship(unit);
						if (rel == ALLIES) {
							if (!unit->getAIUpdateInterface()) {
								return false; // can't path through not-idle units.
							}
#if 0
							if (!unit->getAIUpdateInterface()->isIdle()) {
								return false; // can't path through not-idle units.
							}
#endif
							Bool found = false;
							Int k;
							for (k=0; k<numAlly; k++) {
								if (allies[k] == unit->getID()) {
									found = true;
								}
							}
							if (!found) {
								info.allyFixedCount++;
								if (numAlly < maxAlly) {
									allies[numAlly] = unit->getID();
									numAlly++;
								}
							}
						}	else {
							Bool canCrush = obj->canCrushOrSquish( unit, TEST_CRUSH_OR_SQUISH );
							if (!canCrush) {
								info.enemyFixed = true;
							}
						}
					}
				}
			} else {
				return false; // off the map, so can't place here.
			}
		}
	}
	return true;
}

/**
 * Adjusts a coordinate to the center of it's cell.
 */
// Snaps the current position to it's grid location.
void Pathfinder::snapPosition(Object *obj, Coord3D *pos)
{
	Int iRadius;
	Bool center;
	getRadiusAndCenter(obj, iRadius, center);
	ICoord2D cell;
	Coord3D adjustDest = *pos;
	if (!center) {
		adjustDest.x += PATHFIND_CELL_SIZE_F/2;
		adjustDest.y += PATHFIND_CELL_SIZE_F/2;
	}
	worldToCell( &adjustDest, &cell );
	adjustCoordToCell(cell.x, cell.y,  center, *pos, LAYER_GROUND);
}

/**
 * Adjusts a goal position to the center of it's cell.
 */
// Snaps the current position to it's grid location.
void Pathfinder::snapClosestGoalPosition(Object *obj, Coord3D *pos)
{
	Int iRadius;
	Bool center;
	getRadiusAndCenter(obj, iRadius, center);
	ICoord2D cell;
	Coord3D adjustDest = *pos;
	if (!center) {
		adjustDest.x += PATHFIND_CELL_SIZE_F/2;
		adjustDest.y += PATHFIND_CELL_SIZE_F/2;
	}
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(pos);
	worldToCell( &adjustDest, &cell );
	adjustCoordToCell(cell.x, cell.y,  center, *pos, LAYER_GROUND);
	if (checkDestination(obj, cell.x, cell.y , layer, iRadius, center)) {
		return;
	}

	// Try adjusting by 1.
	Int i,j;
	for (i=cell.x-1; i<cell.x+2; i++) {
		for (j=cell.y-1; j<cell.y+2; j++) {
			if (checkDestination(obj, i, j, layer, iRadius, center)) {
				adjustCoordToCell(i, j,  center, *pos, layer);
				return;
			}
		}
	}
	if (iRadius==0) {
		// Try to find an unoccupied cell.
		for (i=cell.x-1; i<cell.x+2; i++) {
			for (j=cell.y-1; j<cell.y+2; j++) {
				PathfindCell	*newCell = getCell(layer,i, j);
				if (newCell) {
					if (newCell->getGoalUnit()==INVALID_ID || newCell->getGoalUnit()==obj->getID()) {
						adjustCoordToCell(i, j,  center, *pos, layer);
						return;
					}
				}
			}
		}
		// Try to find an unoccupied cell.
		for (i=cell.x-1; i<cell.x+2; i++) {
			for (j=cell.y-1; j<cell.y+2; j++) {
				PathfindCell	*newCell = getCell(layer,i, j);
				if (newCell) {
					if (newCell->getFlags()!=PathfindCell::UNIT_PRESENT_FIXED) {
						adjustCoordToCell(i, j,  center, *pos, layer);
						return;
					}
				}
			}
		}
	}
	//DEBUG_LOG(("Couldn't find goal.\n"));
}

/** 
 * Returns coordinates of goal.
 *
 */
Bool Pathfinder::goalPosition(Object *obj, Coord3D *pos)
{
	Int iRadius;
	Bool center;
	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (!ai) return false; // only consider ai objects.
	getRadiusAndCenter(obj, iRadius, center);
	ICoord2D cell = *ai->getPathfindGoalCell();
	pos->zero();
	if (cell.x<0 || cell.y<0) return false;
	adjustCoordToCell(cell.x, cell.y,  center, *pos, LAYER_GROUND);
	return true;
}

 
/* Set when checkForAdjust turns a cell down only because of groupDest (the cell is free and
	 reachable, but a long way round from the group's goal). adjustDestination reads it to tell a
	 group spiral that would pass without groupDest from one that would fail again cell for cell. */
static Bool theAdjustRejectedForGroup = false;

Bool Pathfinder::checkForAdjust(Object *obj, const LocomotorSet& locomotorSet, Bool isHuman,
																Int cellX, Int cellY, PathfindLayerEnum layer, 
																Int iRadius, Bool center, Coord3D *dest, const Coord3D *groupDest) 
{
	Coord3D adjustDest;
	PathfindCell *cellP = getCell(layer, cellX, cellY);
	if (cellP==NULL) return false;
	if (cellP && cellP->getType() == PathfindCell::CELL_CLIFF) {
		return false;  // no final destinations on cliffs.
	}
	if (isHuman) {
		// check if new cell is in logical map.	(computer can move off logical map)
		if (cellX < m_logicalExtent.lo.x ||
				cellY < m_logicalExtent.lo.y || 
				cellX > m_logicalExtent.hi.x || 
				cellY > m_logicalExtent.hi.y) return false; 
	}
	if (checkDestination(obj, cellX, cellY, layer, iRadius, center)) {
		adjustCoordToCell(cellX, cellY,  center, adjustDest, cellP->getLayer());
		Bool adjustedPathExists;
		if (obj->isKindOf(KINDOF_AIRCRAFT)) {
			adjustedPathExists = true;
		}	else {
			// The old form always ran both of the first two queries and then a third when the direct
			// path was blocked.  The answer is (from->adjusted) OR (direct blocked AND dest->adjusted),
			// so when the second term already decides it the first query is never needed - two zone
			// walks instead of three on exactly the case this function exists to handle.
			Bool pathExists = clientSafeQuickDoesPathExist( locomotorSet, obj->getPosition(), dest);
			if (!pathExists && clientSafeQuickDoesPathExist( locomotorSet, dest, &adjustDest)) {
				adjustedPathExists = true;
			} else {
				adjustedPathExists = clientSafeQuickDoesPathExist( locomotorSet, obj->getPosition(), &adjustDest);
			}
		}
		if ( adjustedPathExists	) {
			if (groupDest) {
				tightenPath(obj, locomotorSet, &adjustDest, groupDest);
				// Check to see if it is a long way to get to the adjusted destination.
				Int cost = checkPathCost(obj, locomotorSet, groupDest, &adjustDest);
				Int dx = IABS(groupDest->x-adjustDest.x);
				Int dy = IABS(groupDest->y-adjustDest.y);
				if (1.4f*(dx+dy)<cost) {
					theAdjustRejectedForGroup = true;
					return false;
				}
			}			
			*dest = adjustDest;
			return true;
		}
	}
	return false;
}

Bool Pathfinder::checkForLanding(Int cellX, Int cellY, PathfindLayerEnum layer, 
																Int iRadius, Bool center, Coord3D *dest) 
{
	Coord3D adjustDest;
	PathfindCell *cellP = getCell(layer, cellX, cellY);
	if (cellP==NULL) return false;
	switch (cellP->getType())
	{
		case PathfindCell::CELL_CLIFF:
		case PathfindCell::CELL_WATER:
		case PathfindCell::CELL_IMPASSABLE:
			return false;  // no final destinations on cliffs, water, etc.
	}
	if (checkDestination(NULL, cellX, cellY, layer, iRadius, center)) {
		adjustCoordToCell(cellX, cellY,  center, adjustDest, cellP->getLayer());
		*dest = adjustDest;
		return true;
	}
	return false;
}

/**
 * Find an unoccupied spot for a unit to land at.
 * Returns false if there are no spots available within a reasonable radius.
 */
Bool Pathfinder::adjustToLandingDestination(Object *obj, Coord3D *dest)
{
	PathProfile pfProfile( PF_ADJUST );
	Int iRadius;
	Bool center;
	getRadiusAndCenter(obj, iRadius, center);
	ICoord2D cell;
	Coord3D adjustDest = *dest;

	Region3D extent;
	TheTerrainLogic->getMaximumPathfindExtent(&extent);
	// If the object is off the map & the goal is off the map, it is a scripted setup, so just
	// go to the dest.
	if (!extent.isInRegionNoZ(dest)) {
		if (!extent.isInRegionNoZ(obj->getPosition())) {
			return true;
		}
	}

	if (!center) {
		adjustDest.x += PATHFIND_CELL_SIZE_F/2;
		adjustDest.y += PATHFIND_CELL_SIZE_F/2;
	}
	worldToCell( &adjustDest, &cell );

	enum {MAX_CELLS_TO_TRY=400};
	Int limit = MAX_CELLS_TO_TRY; 
	Int i, j;
	i = cell.x;
	j = cell.y;
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(dest);
	if (checkForLanding(i,j, layer, iRadius, center, dest)) {
		return true;
	}

	Int delta=1;
	Int count;
	while (limit>0) {
		for (count = delta; count>0; count--) {
			i++;
			limit--;
			if (checkForLanding(i,j, layer, iRadius, center, dest)) {
				return true;
			}
		}
		for (count = delta; count>0; count--) {
			j++;
			limit--;
			if (checkForLanding(i,j, layer, iRadius, center, dest)) {
				return true;
			}
		}
		delta++;
		for (count = delta; count>0; count--) {
			i--;
			limit--;
			if (checkForLanding(i,j, layer, iRadius, center, dest)) {
				return true;
			}
		}
		for (count = delta; count>0; count--) {
			j--;
			limit--;
			if (checkForLanding(i,j, layer, iRadius, center, dest)) {
				return true;
			}
		}
		delta++;
	}
	return false;
}	




/**
 * Find an unoccupied spot for a unit to move to.
 * Returns false if there are no spots available within a reasonable radius.
 */
Bool Pathfinder::adjustDestination(Object *obj, const LocomotorSet& locomotorSet, Coord3D *dest, const Coord3D *groupDest)
{
	PathProfile pfProfile( PF_ADJUST );
	if( obj->isKindOf(KINDOF_PROJECTILE) )
	{
		return true; // missiles can go wherever they want to. jba.
	}

	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}
	Int iRadius;
	Bool center;
	getRadiusAndCenter(obj, iRadius, center);
	ICoord2D cell;
	Coord3D cellDest = *dest;
	if (!center) {
		cellDest.x += PATHFIND_CELL_SIZE_F/2;
		cellDest.y += PATHFIND_CELL_SIZE_F/2;
	}
	worldToCell( &cellDest, &cell );
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(dest);
	if (groupDest) {
		layer = TheTerrainLogic->getLayerForDestination(groupDest);
	}
	REPLAY_TRACE(( "adj %u (%.2f,%.2f) cell (%d,%d) layer %d r%d c%d air%d human%d group%d", (UnsignedInt)obj->getID(), dest->x, dest->y,
		cell.x, cell.y, (Int)layer, iRadius, (Int)center, obj->getAI() ? (Int)obj->getAI()->isAircraftThatAdjustsDestination() : -1,
		(Int)isHuman, groupDest ? 1 : 0 ));	// (2026-12-02) the replay trace

	enum {MAX_CELLS_TO_TRY=400};
	Int limit = MAX_CELLS_TO_TRY; 
	Int i, j;
	i = cell.x;
	j = cell.y;
	//
	// The centre cell is checked first, and it snapped the order to the middle of that cell
	// even when nothing was in the way - which is why a lone Chinook never landed where you
	// clicked.  Keep the click for a single unit; a group still gets the tidy grid, because
	// without it the formation smears.
	//
	Coord3D adjustDest = *dest;
	theAdjustRejectedForGroup = false;
	if (checkForAdjust(obj, locomotorSet, isHuman, i,j, layer, iRadius, center, &adjustDest, groupDest)) {
		const Bool singleUnit = obj->getGroup() && obj->getGroup()->getCount() == 1;
		if (!(isHuman && singleUnit)) {
			*dest = adjustDest;
		}
		return true;
	}

	Int delta=1;
	Int count;
	while (limit>0) {
		for (count = delta; count>0; count--) {
			i++;
			limit--;
			if (checkForAdjust(obj, locomotorSet, isHuman, i,j, layer, iRadius, center, dest, groupDest)) {
				return true;
			}
		}
		for (count = delta; count>0; count--) {
			j++;
			limit--;
			if (checkForAdjust(obj, locomotorSet, isHuman, i,j, layer, iRadius, center, dest, groupDest)) {
				return true;
			}
		}
		delta++;
		for (count = delta; count>0; count--) {
			i--;
			limit--;
			if (checkForAdjust(obj, locomotorSet, isHuman, i,j, layer, iRadius, center, dest, groupDest)) {
				return true;
			}
		}
		for (count = delta; count>0; count--) {
			j--;
			limit--;
			if (checkForAdjust(obj, locomotorSet, isHuman, i,j, layer, iRadius, center, dest, groupDest)) {
				return true;
			}
		}
		delta++;
	}
	if (groupDest) {
		/* The simple adjust walks the same 400 cells round the same cell, and without groupDest a
			 cell passes on exactly the tests that already failed here, unless one was turned down only
			 for groupDest or the simple adjust reads another layer. Neither: it would fail again, and
			 in a big group order every member that found no slot paid for that second spiral. */
		if (!theAdjustRejectedForGroup && TheTerrainLogic->getLayerForDestination(dest) == layer) {
			return false;
		}
		// Didn't work, so just do simple adjust.
		return(adjustDestination(obj, locomotorSet, dest, NULL));
	}
	//DEBUG_LOG(("adjustDestination failed, dest (%f, %f), adj dest (%f,%f), %x %s\n", dest->x, dest->y, adjustDest.x, adjustDest.y,
		//obj, obj->getTemplate()->getName().str()));
	return false;
}

/** A member of a flooded group: how soon it gets somewhere, and which way it is coming from. */
struct FloodMember
{
	Object*	obj;
	Int			index;				///< its place in the members handed to floodGroupGoals
	Real		speed;
	Real		arrival;			///< seconds to the click, or to the cell being handed out
	Real		approachX;		///< unit vector from the click toward the member
	Real		approachY;
	Real		approachLength;
};

/** Soonest first. The member's place in the group breaks a tie, so every machine in a network game
		queues two members at the same distance in the same order. */
static Bool floodMemberArrivesFirst( const FloodMember& a, const FloodMember& b )
{
	if (a.arrival != b.arrival)
		return a.arrival < b.arrival;
	return a.index < b.index;
}

/**
 * Hand a whole group its goals from one flood out of the clicked cell.
 *
 * The spiral above runs once per unit and accepts any free cell a path reaches, so a click on the lip
 * of a cliff put half a group at its foot and sent it round by the ramp. Here the clicked cell opens
 * its eight neighbours, the cells opened hand themselves out and open theirs, until nobody is left
 * without a goal. Only ground a unit could stand on opens anything: a cliff, water or a structure ends
 * the flood where it is, so the group stays on the side that was clicked. The clicked cell always
 * opens its neighbours, which is why a click on the face of a cliff reaches both sides.
 *
 * Members queue by how soon they reach the click, straight distance over speed, and each cell goes to
 * whichever of the first few in that queue would reach the cell itself soonest. The click and the
 * cells round it therefore fill with the first to arrive and the slow ones take the edge.
 *
 * A member is never handed a cell on the far side of the click from where it is coming. That cell is
 * ground it would reach only by driving through everybody who got there first, and on a bridge it was
 * the last tank of a column forcing its way down the whole column to stand at the other end. A group
 * arriving from one side piles up on that side of the click; one arriving from all round fills all
 * round it.
 *
 * Every goal is reserved as it is handed out, so the move state's own adjustDestination finds the cell
 * already its own and keeps it. A member still without a goal when the flood runs dry keeps the click
 * and gets the spiral there, as before.
 */
void Pathfinder::floodGroupGoals(const Coord3D *dest, const std::vector<Object *>& members, std::vector<Coord3D>& goals)
{
	PathProfile pfProfile( PF_ADJUST );
	enum { MIN_FLOOD_CELLS = 400, FLOOD_CELLS_PER_MEMBER = 32 };
	// ponytail: a cell is offered to the few soonest members only, so a mixed group whose soonest
	// members all fail on one cell leaves it empty; offer it to everyone if that shows up as gaps.
	enum { MAX_MEMBERS_TRIED_PER_CELL = 8 };
	const Real PAST_CLICK_ALLOWANCE = PATHFIND_CELL_SIZE_F;		// how far past the click a member may still stop
	const Real MIN_MEMBER_SPEED = 1.0f;			// a member with no speed yet still queues, behind everybody

	const Int memberCount = (Int)members.size();
	goals.assign( memberCount, *dest );
	if (memberCount == 0)
		return;		// a selection with nothing on the ground, all aircraft

	const PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination( dest );
	ICoord2D start;
	worldToCell( dest, &start );
	if (getCell( layer, start.x, start.y ) == NULL)
		return;

	const Player *owner = members[0]->getControllingPlayer();
	const Bool isHuman = !(owner && owner->getPlayerType() == PLAYER_COMPUTER);

	std::vector<FloodMember> arrivals( memberCount );
	for (Int k = 0; k < memberCount; k++)
	{
		FloodMember& arrival = arrivals[k];
		arrival.obj = members[k];
		arrival.index = k;
		arrival.speed = MAX( members[k]->getAIUpdateInterface()->getCurLocomotorSpeed(), MIN_MEMBER_SPEED );
		arrival.approachX = members[k]->getPosition()->x - dest->x;
		arrival.approachY = members[k]->getPosition()->y - dest->y;
		arrival.approachLength = sqrt( arrival.approachX*arrival.approachX + arrival.approachY*arrival.approachY );
		arrival.arrival = arrival.approachLength / arrival.speed;
		if (arrival.approachLength > PAST_CLICK_ALLOWANCE)
		{
			arrival.approachX /= arrival.approachLength;
			arrival.approachY /= arrival.approachLength;
		}
	}
	std::sort( arrivals.begin(), arrivals.end(), floodMemberArrivesFirst );

	const Int extentWidth = m_extent.hi.x - m_extent.lo.x + 1;
	const Int extentHeight = m_extent.hi.y - m_extent.lo.y + 1;
	std::vector<bool> isOpened( extentWidth * extentHeight, false );
	std::vector<bool> isPlaced( memberCount, false );
	std::vector<FloodMember> candidates;
	std::vector<ICoord2D> wave;
	wave.push_back( start );
	isOpened[ (start.x - m_extent.lo.x) + (start.y - m_extent.lo.y) * extentWidth ] = true;

	Int unplacedCount = memberCount;
	const Int cellLimit = MIN_FLOOD_CELLS + FLOOD_CELLS_PER_MEMBER * memberCount;

	for (Int head = 0; head < (Int)wave.size() && head < cellLimit && unplacedCount > 0; head++)
	{
		const ICoord2D cell = wave[head];
		const PathfindCell::CellType type = getCell( layer, cell.x, cell.y )->getType();
		const Bool isStandable = type == PathfindCell::CELL_CLEAR || type == PathfindCell::CELL_RUBBLE;

		if (isStandable)
		{
			const Real cellX = ((Real)cell.x + 0.5f) * PATHFIND_CELL_SIZE_F;
			const Real cellY = ((Real)cell.y + 0.5f) * PATHFIND_CELL_SIZE_F;
			const Real offsetX = cellX - dest->x;
			const Real offsetY = cellY - dest->y;

			candidates.clear();
			for (Int a = 0; a < memberCount && (Int)candidates.size() < MAX_MEMBERS_TRIED_PER_CELL; a++)
			{
				if (isPlaced[arrivals[a].index])
					continue;
				FloodMember candidate = arrivals[a];
				if (candidate.approachLength > PAST_CLICK_ALLOWANCE)
				{
					const Real depthPastClick = -(offsetX*candidate.approachX + offsetY*candidate.approachY);
					if (depthPastClick > PAST_CLICK_ALLOWANCE)
						continue;
				}
				const Real dx = candidate.obj->getPosition()->x - cellX;
				const Real dy = candidate.obj->getPosition()->y - cellY;
				candidate.arrival = sqrt( dx*dx + dy*dy ) / candidate.speed;
				candidates.push_back( candidate );
			}
			std::sort( candidates.begin(), candidates.end(), floodMemberArrivesFirst );

			for (size_t c = 0; c < candidates.size(); c++)
			{
				Object *member = candidates[c].obj;
				Int iRadius;
				Bool center;
				getRadiusAndCenter( member, iRadius, center );
				Coord3D goal = *dest;
				if (!checkForAdjust( member, member->getAIUpdateInterface()->getLocomotorSet(), isHuman,
						cell.x, cell.y, layer, iRadius, center, &goal, NULL ))
					continue;

				if (memberCount == 1 && head == 0)
					goal = *dest;		// a lone unit stands where it was clicked, as adjustDestination lets it
				updateGoal( member, &goal, layer );
				goals[candidates[c].index] = goal;
				isPlaced[candidates[c].index] = true;
				unplacedCount--;
				break;
			}
		}

		/* Until somebody has a cell the flood goes through anything, because a click on a building
			 or into a lake has no standable neighbour and used to hand the whole group nothing: every
			 member was sent at the building itself. Once the first goal is out, a cliff stops it. */
		if (!isStandable && unplacedCount < memberCount)
			continue;
		for (Int dy = -1; dy <= 1; dy++)
		{
			for (Int dx = -1; dx <= 1; dx++)
			{
				ICoord2D next;
				next.x = cell.x + dx;
				next.y = cell.y + dy;
				if (getCell( layer, next.x, next.y ) == NULL)
					continue;
				const Int openedIndex = (next.x - m_extent.lo.x) + (next.y - m_extent.lo.y) * extentWidth;
				if (isOpened[openedIndex])
					continue;
				isOpened[openedIndex] = true;
				wave.push_back( next );
			}
		}
	}
}

Bool Pathfinder::checkForTarget(const Object *obj, 	Int cellX, Int cellY, const Weapon *weapon,
																const Object *victim, const Coord3D *victimPos,
																Int iRadius, Bool center,Coord3D *dest) 
{
	Coord3D adjustDest;
	if (checkDestination(obj, cellX, cellY, LAYER_GROUND, iRadius, center)) {
		adjustCoordToCell(cellX, cellY,  center, adjustDest, LAYER_GROUND);
		if (weapon->isGoalPosWithinAttackRange( obj, &adjustDest, victim, victimPos ))	{
			*dest = adjustDest;
			return true;
		}
	}
	return false;
}

/**
 * Find an unoccupied spot for a unit to move to that can fire at victim.
 * Returns false if there are no spots available within a reasonable radius.
 */
Bool Pathfinder::adjustTargetDestination(const Object *obj, const Object *target, const Coord3D *targetPos, 
																				 const Weapon *weapon, Coord3D *dest)
{
	PathProfile pfProfile( PF_ADJUST );
	Int iRadius;
	Bool center;
	getRadiusAndCenter(obj, iRadius, center);
	ICoord2D cell;
	Coord3D adjustDest = *dest;
	if (!center) {
		adjustDest.x += PATHFIND_CELL_SIZE_F/2;
		adjustDest.y += PATHFIND_CELL_SIZE_F/2;
	}
	if (worldToCell( &adjustDest, &cell )) {
		return false; // outside of bounds.
	}
	enum {MAX_CELLS_TO_TRY=400};
	Int limit = MAX_CELLS_TO_TRY; 
	Int i, j;
	i = cell.x;
	j = cell.y;
	if (checkForTarget(obj, i,j, weapon, target, targetPos, iRadius, center, dest)) {
		return true;
	}

	Int delta=1;
	Int count;
	while (limit>0) {
		for (count = delta; count>0; count--) {
			i++;
			limit--;
			if (checkForTarget(obj, i,j, weapon, target, targetPos, iRadius, center, dest)) {
				return true;
			}
		}
		for (count = delta; count>0; count--) {
			j++;
			limit--;
			if (checkForTarget(obj, i,j, weapon, target, targetPos, iRadius, center, dest)) {
				return true;
			}
		}
		delta++;
		for (count = delta; count>0; count--) {
			i--;
			limit--;
			if (checkForTarget(obj, i,j, weapon, target, targetPos, iRadius, center, dest)) {
				return true;
			}
		}
		for (count = delta; count>0; count--) {
			j--;
			limit--;
			if (checkForTarget(obj, i,j, weapon, target, targetPos, iRadius, center, dest)) {
				return true;
			}
		}
		delta++;
	}
	return false;
}

Bool Pathfinder::checkForPossible(Bool isCrusher, Int fromZone,  Bool center, const LocomotorSet& locomotorSet, 
																	Int cellX, Int cellY, PathfindLayerEnum layer, Coord3D *dest, Bool startingInObstacle) 
{
	PathfindCell *goalCell = getCell(layer, cellX, cellY);
	if (!goalCell) return false;
	if (IS_IMPASSABLE(goalCell->getType())) return false;
	Int zone2 =  m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, goalCell->getZone());
	if (startingInObstacle) {
		zone2 = m_zoneManager.getEffectiveTerrainZone(zone2);
	}
	if (fromZone==zone2) {
		adjustCoordToCell(cellX, cellY,  center, *dest, layer);
		return true;
	}
	return false;
}

/**
 * Find a pathable spot near the destination.
 * Returns false if there are no spots available within a reasonable radius.
 */
Bool Pathfinder::adjustToPossibleDestination(Object *obj, const LocomotorSet& locomotorSet, 
																						 Coord3D *dest)
{
	PathProfile pfProfile( PF_ADJUST );
	Int radius;
	Bool center;
	getRadiusAndCenter(obj, radius, center);
	ICoord2D goalCellNdx;
	Coord3D adjustDest = *dest;
	if (!center) {
		adjustDest.x += PATHFIND_CELL_SIZE_F/2;
		adjustDest.y += PATHFIND_CELL_SIZE_F/2;
	}
	if (worldToCell( &adjustDest, &goalCellNdx )) {
		return false; // outside of bounds.
	}

	// determine goal cell
	PathfindCell *goalCell;
	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(dest);
	
	goalCell = getCell(destinationLayer, goalCellNdx.x, goalCellNdx.y);


	Coord3D from = *obj->getPosition();

	// determine start cell
	ICoord2D startCellNdx;
	worldToCell(&from, &startCellNdx);
	PathfindLayerEnum layer = LAYER_GROUND;
	if (obj) {
		layer = obj->getLayer();
	}
	PathfindCell *parentCell = getClippedCell( layer, &from );
	if (parentCell == NULL) {
		return false;
	}

	//
	Int zone1, zone2;
	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;
	zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, parentCell->getZone()); 
	Bool isObstacle = false;
	if (parentCell->getType() == PathfindCell::CELL_OBSTACLE)	{
		isObstacle = true;
	}
	if (isObstacle) {
		zone1 = m_zoneManager.getEffectiveTerrainZone(zone1);
		zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, zone1);
	}

	zone2 =  m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, goalCell->getZone());

	if (zone1 == zone2) {
		if (checkDestination(obj, goalCellNdx.x, goalCellNdx.y, destinationLayer, radius, center)) {
			return true;
		}
	}

	enum {MAX_CELLS_TO_TRY=400};
	Int limit = MAX_CELLS_TO_TRY; 
	Int i, j;
	i = goalCellNdx.x;
	j = goalCellNdx.y;

	Int delta=1;
	Int count;
	while (limit>0) {
		for (count = delta; count>0; count--) {
			i++;
			limit--;
			if (checkForPossible(isCrusher, zone1, center, locomotorSet, i,j, destinationLayer, dest, isObstacle)) {
				if (checkDestination(obj, i, j, destinationLayer, radius, center)) {
					return true;
				}
			}
		}
		for (count = delta; count>0; count--) {
			j++;
			limit--;
			if (checkForPossible(isCrusher, zone1, center, locomotorSet, i,j, destinationLayer, dest, isObstacle)) {
				if (checkDestination(obj, i, j, destinationLayer, radius, center)) {
					return true;
				}
			}
		}
		delta++;
		for (count = delta; count>0; count--) {
			i--;
			limit--;
			if (checkForPossible(isCrusher, zone1, center, locomotorSet, i,j, destinationLayer, dest, isObstacle)) {
				if (checkDestination(obj, i, j, destinationLayer, radius, center)) {
					return true;
				}
			}
		}
		for (count = delta; count>0; count--) {
			j--;
			limit--;
			if (checkForPossible(isCrusher, zone1, center, locomotorSet, i,j, destinationLayer, dest, isObstacle)) {
				if (checkDestination(obj, i, j, destinationLayer, radius, center)) {
					return true;
				}
			}
		}
		delta++;
	}
	return false;
}


/**
 * Queues an object to do a pathfind.
 * It will call the object's ai update->doPathfind() during processPathfindQueue().
 */
/** (G118, rules generation 33) the Hotstepper v4 match: a USA barracks the AI built by the north edge, its door to
	the edge, sent every soldier it trained to its natural rally point 26 units past the edge.  They stood at the edge 20
	to 80 seconds each, and one stepped off it into the deadly border and died.  The first spot of a unit's way out of a
	building (DefaultProductionExitUpdate, QueueProductionExitUpdate, SupplyCenterProductionExitUpdate) is kept two cells
	inside the playable area, and a spot moved so is moved on to one the unit may stand on.  A spot inside the map is
	left as it was, so every other exit plays as before. */
void Pathfinder::keepExitPointOnMap( Object *unit, Coord3D *pt )
{
	if( unit == NULL || pt == NULL || TheGameLogic == NULL || TheTerrainLogic == NULL ||
			TheGameLogic->getRulesGeneration() < RULES_GENERATION_G118 )
		return;
	Region3D extent;
	TheTerrainLogic->getExtent( &extent );
	const Real margin = 2.0f * PATHFIND_CELL_SIZE_F;
	if( extent.hi.x - extent.lo.x <= 4.0f * margin || extent.hi.y - extent.lo.y <= 4.0f * margin )
		return;
	Coord3D p = *pt;
	if( p.x < extent.lo.x + margin )
		p.x = extent.lo.x + margin;
	if( p.x > extent.hi.x - margin )
		p.x = extent.hi.x - margin;
	if( p.y < extent.lo.y + margin )
		p.y = extent.lo.y + margin;
	if( p.y > extent.hi.y - margin )
		p.y = extent.hi.y - margin;
	if( p.x == pt->x && p.y == pt->y )
		return;
	p.z = TheTerrainLogic->getGroundHeight( p.x, p.y );
	AIUpdateInterface *ai = unit->getAIUpdateInterface();
	if( ai != NULL && ai->isDoingGroundMovement() )
		adjustDestination( unit, ai->getLocomotorSet(), &p );
#ifdef DEBUG_LOGGING
	static Int s_exitPointLines = 0;
	if( s_exitPointLines < 300 )
	{
		++s_exitPointLines;
		DEBUG_LOG(( "EXIT POINT frame %u: '%s' %u player %d leaving its building walks first to (%.0f,%.0f), not (%.0f,%.0f) off the map\n",
			TheGameLogic->getFrame(), unit->getTemplate()->getName().str(), (UnsignedInt)unit->getID(),
			unit->getControllingPlayer() ? unit->getControllingPlayer()->getPlayerIndex() : -1, p.x, p.y, pt->x, pt->y ));
	}
#endif
	*pt = p;
}

Int Pathfinder::debugQueueSlot( ObjectID id, Int *depth, Bool *marked ) const
{
	*depth = (m_queuePRTail - m_queuePRHead + PATHFIND_QUEUE_LEN) % PATHFIND_QUEUE_LEN;
	*marked = ((size_t)id < m_isQueuedForPath.size()) ? (Bool)m_isQueuedForPath[id] : FALSE;
	for (Int i = 0, k = m_queuePRHead; k != m_queuePRTail; ++i)
	{
		if (m_queuedPathfindRequests[k] == id)
			return i;
		if (++k >= PATHFIND_QUEUE_LEN)
			k = 0;
	}
	return -1;
}

Bool Pathfinder::queueForPath(ObjectID id)
{
	REPLAY_TRACE(( "pq+ %u", (UnsignedInt)id ));
	logSlowRepeat( id, "queued" );		// (G105c) diagnostics
#if defined(_DEBUG) || defined(_INTERNAL)
	{
		Object *tmpObj = TheGameLogic->findObjectByID(id);
		if (tmpObj) {
			AIUpdateInterface *tmpAI = tmpObj->getAIUpdateInterface();
			if (tmpAI) {
				const Coord3D* pos = tmpAI->friend_getRequestedDestination();
				DEBUG_ASSERTLOG(pos->x != 0.0 && pos->y != 0.0, ("Queueing pathfind to (0, 0), usually a bug. (Unit Name: '%s', Type: '%s' \n", tmpObj->getName().str(), tmpObj->getTemplate()->getName().str()));
			}
		}
	}
#endif
	
	/* Check & see if we are already queued. */
	if ((size_t)id < m_isQueuedForPath.size() && m_isQueuedForPath[id]) {
		return true;
	}

	// Tail is the first available slot.
	Int nextSlot = m_queuePRTail+1;
	if (nextSlot >= PATHFIND_QUEUE_LEN) {
		nextSlot = 0;
	}
	if (nextSlot==m_queuePRHead) {
		DEBUG_LOG(("PATHFIND QUEUE FULL: object %d asks again shortly\n", id));
		thePFQFull++;
		return false;
	}
	m_queuedPathfindRequests[m_queuePRTail] = id;
	theQueuedFrame[m_queuePRTail] = TheGameLogic->getFrame();
	m_queuePRTail = nextSlot;
	const Int depth = (m_queuePRTail - m_queuePRHead + PATHFIND_QUEUE_LEN) % PATHFIND_QUEUE_LEN;
	if (depth > thePFQPeak)
		thePFQPeak = depth;
	if ((size_t)id >= m_isQueuedForPath.size()) {
		m_isQueuedForPath.resize( (size_t)id + 1024, false );
	}
	m_isQueuedForPath[id] = true;
	return true;
}

#if defined _DEBUG || defined _INTERNAL
void Pathfinder::doDebugIcons(void) {
	const Int FRAMES_TO_SHOW_OBSTACLES = 100;
	extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
	// render AI debug information
	if (TheGlobalData->m_debugAI!=AI_DEBUG_CELLS && TheGlobalData->m_debugAI!=AI_DEBUG_TERRAIN) {
		return;
	}

		RGBColor color;
		color.red = color.green = color.blue = 0;	
		addIcon(NULL, 0, 0, color);	 // clear.
		Coord3D topLeftCorner;
		Bool showCells = TheGlobalData->m_debugAI==AI_DEBUG_CELLS;
		Int i;
		for (i=0; i<=LAYER_LAST; i++) {
			m_layers[i].doDebugIcons();
		}
		if (!showCells)	{
			frameToShowObstacles = TheGameLogic->getFrame()+FRAMES_TO_SHOW_OBSTACLES;
			//return;
		}	
		// show the pathfind grid
		for( int j=0; j<getExtent()->y; j++ )
		{
			topLeftCorner.y = (Real)j * PATHFIND_CELL_SIZE_F;

			for( int i=0; i<getExtent()->x; i++ )
			{
				topLeftCorner.x = (Real)i * PATHFIND_CELL_SIZE_F;
				
				color.red = color.green = color.blue = 0;	
				Bool empty = true;
				
				const PathfindCell *cell = TheAI->pathfinder()->getCell( LAYER_GROUND, i, j );
				if (cell)
				{
					switch (cell->getType())
					{
						case PathfindCell::CELL_CLIFF:
							color.red = 1;
							empty = false;
							break;
						case PathfindCell::CELL_BRIDGE_IMPASSABLE:
							color.blue = color.red = 1;
							empty = false;
							break;
						case PathfindCell::CELL_IMPASSABLE:
							color.green = 1;
							empty = false;
							break;

						case PathfindCell::CELL_WATER:
							color.blue = 1;
							empty = false;
							break;

						case PathfindCell::CELL_RUBBLE:
							color.red = 1;
							color.green = 0.5;
							empty = false;
							break;

						case PathfindCell::CELL_OBSTACLE:
							color.red = color.green = 1;
							empty = false;
							break;
						default:
							if (cell->getPinched()) {
								color.blue = color.green = 0.7f;
								empty = false;
							}
							break;
					}
				}
				if (showCells) {
					empty = true;
					color.red = color.green = color.blue = 0;	
					if (empty && cell) {
						if (cell->getFlags()!=PathfindCell::NO_UNITS) {
							empty = false;
							if (cell->getFlags() == PathfindCell::UNIT_GOAL) {
								color.red = 1;
							}	else if (cell->getFlags() == PathfindCell::UNIT_PRESENT_FIXED) {
								color.green = color.blue = color.red = 1;
							}	else if (cell->getFlags() == PathfindCell::UNIT_PRESENT_MOVING) {
								color.green = 1;
							}	else {
								color.green = color.red = 1;
							}
						}
						if (cell->isAircraftGoal()) {
							empty = false;
							color.red = 0;
							color.green = color.blue = 1;
						}
					}
				}
				if (!empty) {
					Coord3D loc;
					loc.x = topLeftCorner.x + PATHFIND_CELL_SIZE_F/2.0f;
					loc.y = topLeftCorner.y + PATHFIND_CELL_SIZE_F/2.0f;
					loc.z = TheTerrainLogic->getGroundHeight(loc.x , loc.y);
					addIcon(&loc, PATHFIND_CELL_SIZE_F*0.8f, FRAMES_TO_SHOW_OBSTACLES-1, color);
				}
			}

	}
}
#endif


//-------------------------------------------------------------------------------------------------
/**
 * Create an aircraft path.  Just jogs around tall buildings marked with KINDOF_AIRCRAFT_PATH_AROUND.
 */
Path *Pathfinder::getAircraftPath( const Object *obj, const Coord3D *to )
{
	PathProfile pfProfile( PF_FIND );
	// for now, quick path objects don't pathfind, generally airborne units
	// build a trivial one-node path containing destination, then avoid buildings.
	

	Path *thePath = newInstance(Path);
	const AIUpdateInterface *ai = obj->getAI();
	ObjectID avoidObject = INVALID_ID;
	if (ai) {
		avoidObject = ai->getBuildingToNotPathAround();
	}

	// If it is an aircraft that circles (like raptors & migs) we need to adjust the destination
	// to one that doesn't clip buildings.
	Bool checkClips = false;
	if (ai && ai->getCurLocomotor()) {
		if (ai->getCurLocomotor()->getAppearance() == LOCO_WINGS) {
			checkClips = true;
		}
	}

	Real radius = 100;
	Coord3D adjDest = *to;
	if (checkClips) {
		circleClipsTallBuilding(obj->getPosition(), to, radius, avoidObject, &adjDest);
	}
	thePath->prependNode(&adjDest, LAYER_GROUND);
	Coord3D pos = *obj->getPosition();
	pos.z = to->z;
	thePath->prependNode( &pos, LAYER_GROUND );
	Int limit = 20;
	PathNode *curNode = thePath->getFirstNode();
	while (curNode && curNode->getNext()) {
		Coord3D newPos1, newPos2, newPos3;
		if (segmentIntersectsTallBuilding(curNode, curNode->getNext(), avoidObject, &newPos1, &newPos2, &newPos3)) {
			PathNode *newNode3 = newInstance(PathNode);
			newNode3->setPosition( &newPos3 );
			newNode3->setLayer(LAYER_GROUND);	
			curNode->append(newNode3);
			PathNode *newNode2 = newInstance(PathNode);
			newNode2->setPosition( &newPos2 );
			newNode2->setLayer(LAYER_GROUND);	
			curNode->append(newNode2);
			PathNode *newNode1 = newInstance(PathNode);
			newNode1->setPosition( &newPos1 );
			newNode1->setLayer(LAYER_GROUND);	
			curNode->append(newNode1);
			curNode = newNode2;
		}
		curNode = curNode->getNext();
		limit--;
		if (limit<0) break;
	}

	curNode = thePath->getFirstNode();
	while (curNode && curNode->getNext()) {
		curNode->setNextOptimized(curNode->getNext());
		curNode = curNode->getNext();
	}
	thePath->markOptimized();
	if (TheGlobalData->m_debugAI==AI_DEBUG_PATHS) {
		TheAI->pathfinder()->setDebugPath(thePath);
	}

	return thePath;
}





/** 
 * Process some path requests in the pathfind queue.
 */
//DECLARE_PERF_TIMER(processPathfindQueue)
/** The logical extent as the terrain's active boundary gives it (processPathfindQueue, and a load of a save
	* older than GameLogic version 21). */
void Pathfinder::setLogicalExtentFromTerrain( void )
{
	Region3D terrainExtent;
	TheTerrainLogic->getExtent( &terrainExtent );
	IRegion2D bounds;
	bounds.lo.x = REAL_TO_INT_FLOOR(terrainExtent.lo.x / PATHFIND_CELL_SIZE_F);
	bounds.hi.x = REAL_TO_INT_FLOOR(terrainExtent.hi.x / PATHFIND_CELL_SIZE_F);
	bounds.lo.y = REAL_TO_INT_FLOOR(terrainExtent.lo.y / PATHFIND_CELL_SIZE_F);
	bounds.hi.y = REAL_TO_INT_FLOOR(terrainExtent.hi.y / PATHFIND_CELL_SIZE_F);
	bounds.hi.x--;
	bounds.hi.y--;
	m_logicalExtent = bounds;
}

void Pathfinder::processPathfindQueue(void)
{
	PathProfile pfProfile( PF_QUEUE );
	//USE_PERF_TIMER(processPathfindQueue)
	if (!m_isMapReady) {
		return;
	}
	// (G129) worked off between the ticks: searchBetweenTicks, answerBetweenTicks
	if (worksBetweenTicks() && ensureParallelRooms()) {
		return;
	}
#ifdef DEBUG_QPF
#if defined _DEBUG || defined _INTERNAL
	Int startTimeMS = Clock_Milliseconds_Coarse();
	Int64 startTime64;
	double timeToUpdate=0.0f;
	Int64 endTime64,freq64;
	freq64 = Clock_Ticks_Per_Second();
	startTime64 = Clock_Ticks();
#endif
#endif



	if (  
#ifdef forceRefreshCalling
#pragma message("AHHHH!, forced calls to pathzonerefresh still in code...  notify M Lorenzen")
    s_stopForceCalling==FALSE || 
#endif
    m_zoneManager.needToCalculateZones())
  {
		dropSuspendedSearch();		// its corridor is in the old zone numbers; the unit starts over
		m_zoneManager.calculateZones(m_map, m_layers, m_extent);
		return;
	}

	// (G81) the parallel engine answers a batch of turns, their searches on every core first
	if (TheGameLogic->isParallelEngine() && processPathfindQueueParallel()) {
		return;
	}

	// Get the current logical extent.
	setLogicalExtentFromTerrain();

	m_cumulativeCellsAllocated = 0;	// Number of pathfind cells examined.
#ifdef DEBUG_QPF
	Int pathsFound = 0;
#endif
	/* The cell budget bounds how much *searching* a frame does and says nothing about how many
		 requests it starts, which is where the bursts come from: a match averages under two path
		 requests a logic frame, and the frames that run long are the ones where a group order or a
		 wave of repaths puts ten of them in the queue at once and the frame answers all ten. A cap on
		 requests never bites the average - the queue drains at this rate every frame, which is many
		 times the demand - and clips the burst onto the next frame or two. */
	/* Three, fitted. Against no cap at all it is faster and drives better at the same time: mean
		 logic frame 1.37ms to 1.24, p99 5.13 to 4.69, blocked unit-frames 7,673 a match to 7,191, and
		 the searches themselves 25,202 to 21,995 - a unit whose request waits a frame often no longer
		 needs the second, third and fourth repath it used to make while jammed. Two is a shade faster
		 still and the movement gives way: blocked back up to 8,531, units left stuck 12 to 21. */
	/* Tried against an 841-unit order, 2026-09-19: one extra request a frame for every sixteen
		 waiting answered the backlog sooner and made the army leave later, the last unit 23.2 s after
		 the order against 19.1 s, with one of them never arriving. The back of a packed army waits for
		 the front to clear, not for its path, and more paths at once is more units shoving. */
	/* Kept at three per frame at 60 logic frames a second rather than halved: one and a half is not a
		 count, two was measured worse, and the cap is there to clip a burst within a frame, which a
		 frame half as long needs no less. */
	/* "Many times the demand" stops being true twenty minutes into a 4v4 between Hard computers: a
		 match then asks for close to three paths a frame, the cap holds 60% of all frames, the queue
		 stands 300 to 600 deep, and a unit given an order waits up to 239 frames (4 s) for its path.
		 So past 180 waiting, a second of draining at three, the cap rises by one for every 60 more,
		 to six at most, and the cell budget still bounds the frame. Iron Dragon, four seeds of 90000
		 frames on Hard: longest wait 239, 104, 164, 109 frames to 109, 88, 102, 97, blocked unit-frames
		 per 1000 frames 3,696 to 3,355, wedged 933 to 925, p99.9 35.9 to 36.6 ms with four matches on
		 the box (a one-frame control moved it to 34.6). Medium likewise, Easy never gets that deep.
		 Up to twelve a frame cut the wait further and drove worse (blocked 3,814 to 5,402). The
		 841-unit order is held by the cell budget, not by this, and leaves as it did. */
	enum { PATHFIND_REQUESTS_PER_FRAME = 3, PATHFIND_DEEP_QUEUE = 180, PATHFIND_DEEP_STEP = 60,
		PATHFIND_REQUESTS_PER_FRAME_DEEP = 6 };
	Int requestCap = PATHFIND_REQUESTS_PER_FRAME;
	const Int depth = (m_queuePRTail - m_queuePRHead + PATHFIND_QUEUE_LEN) % PATHFIND_QUEUE_LEN;
	if (depth > PATHFIND_DEEP_QUEUE)
		requestCap += (depth - PATHFIND_DEEP_QUEUE) / PATHFIND_DEEP_STEP;
	if (requestCap > PATHFIND_REQUESTS_PER_FRAME_DEEP)
		requestCap = PATHFIND_REQUESTS_PER_FRAME_DEEP;
	Int requestsThisFrame = 0;
	const UnsignedInt now = TheGameLogic->getFrame();

	while (m_cumulativeCellsAllocated < PATHFIND_CELLS_PER_FRAME &&
		requestsThisFrame < requestCap &&
		m_queuePRTail!=m_queuePRHead) {
		++requestsThisFrame;
		const ObjectID id = m_queuedPathfindRequests[m_queuePRHead];
		const Int waited = (Int)(now - theQueuedFrame[m_queuePRHead]);
		Object *obj = TheGameLogic->findObjectByID(id);
		m_isQueuedForPath[id] = false;
		m_queuedPathfindRequests[m_queuePRHead] = INVALID_ID;
		m_search.claimed = FALSE;
		REPLAY_TRACE(( "pq %u%s c%d", (UnsignedInt)id, obj == NULL ? " gone" : obj->isEffectivelyDead() ? " dead" : "",
			m_cumulativeCellsAllocated ));
		if (obj) {
			AIUpdateInterface *ai = obj->getAIUpdateInterface();
			if (ai) {
				m_queueOwnerID = id;
				ai->doPathfind(this);
				m_queueOwnerID = INVALID_ID;
				REPLAY_TRACE(( "pq. c%d%s", m_cumulativeCellsAllocated, m_search.owner != INVALID_ID ? " suspended" : "" ));
#ifdef DEBUG_QPF
				pathsFound++;
#endif
			}
		}
		// a stopped search its unit did not come back for: gone, or asking something else now
		if (m_search.owner != INVALID_ID && !m_search.claimed) {
			dropSuspendedSearch();
		}
		if (m_search.owner != INVALID_ID) {
			// the frame's cells ran out inside this unit's search: it keeps the head of the queue and
			// carries on from the same cell next frame, so nobody behind it is answered first
			m_queuedPathfindRequests[m_queuePRHead] = id;
			m_isQueuedForPath[id] = true;
			break;
		}
		// counted as it leaves the queue: a search carried over frames is one request, waiting until it ends
		thePFQServed++;
		thePFQWaitSum += waited;
		if (waited > thePFQWaitMax)
			thePFQWaitMax = waited;
		if (waited > LOGICFRAMES_PER_SECOND)
			thePFQLate++;
		m_queuePRHead = m_queuePRHead+1;
		if (m_queuePRHead >= PATHFIND_QUEUE_LEN) {
			m_queuePRHead = 0;
		}
	}
	if (m_queuePRTail != m_queuePRHead) {
		if (m_cumulativeCellsAllocated >= PATHFIND_CELLS_PER_FRAME)
			thePFQCellFrames++;
		else
			thePFQCapFrames++;
	}
	if (pathsFound>0) {
#ifdef DEBUG_QPF
#if defined _DEBUG || defined _INTERNAL
		endTime64 = Clock_Ticks();
		timeToUpdate = ((double)(endTime64-startTime64) / (double)(freq64));
		if (timeToUpdate>0.01f) 
		{
			DEBUG_LOG(("%d Pathfind queue: %d paths, %d cells", TheGameLogic->getFrame(), pathsFound, m_cumulativeCellsAllocated));
			DEBUG_LOG(("Time %f (%f)", timeToUpdate, (Clock_Milliseconds_Coarse()-startTimeMS)/1000.0f));
			DEBUG_LOG(("\n"));
		}
#endif
#endif
	}
#if defined _DEBUG || defined _INTERNAL
	doDebugIcons();
#endif

}


void Pathfinder::checkChangeLayers(PathfindCell *parentCell)
{
		ICoord2D newCellCoord;
		PathfindCell *newCell;
		if (parentCell->getConnectLayer() != LAYER_INVALID) {
			newCellCoord.x = parentCell->getXIndex();
			newCellCoord.y = parentCell->getYIndex();

			if (parentCell->getConnectLayer() == LAYER_GROUND) {
				newCell = getCell(LAYER_GROUND, newCellCoord.x, newCellCoord.y );
			}	else {
				newCell = getCell(parentCell->getConnectLayer(), newCellCoord.x, newCellCoord.y);
			}
			DEBUG_ASSERTCRASH(newCell, ("Couldn't find cell."));
			if (newCell) {
				Bool onList = false;
				if (newCell->hasInfo()) {
					if (newCell->getOpen() || newCell->getClosed())
					{
						// already on one of the lists 
						onList = true;
					}
				}
				if (!onList) {
					if (!newCell->allocateInfo(newCellCoord)) {
						// Out of cells for pathing...
						return;
					}
					// compute cost of path thus far
					// keep track of path we're building - point back to cell we moved here from
					newCell->setParentCell(parentCell) ;
					// store cost of this path
					newCell->setCostSoFar(parentCell->getCostSoFar()); // same as parent cost
					newCell->setTotalCost(parentCell->getTotalCost()) ;
					// insert newCell in open list such that open list is sorted, smallest total path cost first
					m_openList = newCell->putOnSortedOpenList( m_openList );

				}
			}
		}
}


struct ExamineCellsStruct
{
	Pathfinder					*thePathfinder;
	const LocomotorSet	*theLoco;
	Bool								centerInCell;
	Bool								isHuman;
	Bool								isCrusher;		///< worked out once per probe, not once per cell along it
	Int									radius;
	const Object				*obj;
	PathfindCell				*goalCell;
};

/*static*/ Int Pathfinder::examineCellsCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	ExamineCellsStruct* d = (ExamineCellsStruct*)userData;
	if (d->thePathfinder->m_isTunneling) return 1; // abort.
	if (from && to) {
			if (!d->thePathfinder->validMovementPosition( d->isCrusher, d->theLoco->getValidSurfaces(), to, from )) {
				return 1;
			}
			if ( (to->getLayer() == LAYER_GROUND) && !d->thePathfinder->m_zoneManager.isPassable(to_x, to_y) ) {
				return 1;
			}
			Bool onList = false;
			if (to->hasInfo()) {
				if (to->getOpen() || to->getClosed())
				{
					// already on one of the lists 
					onList = true;
				}
			}
			if (to->getPinched()) {
				return 1; // abort.
			}
			if (d->isHuman) {
				// check if new cell is in logical map.	(computer can move off logical map)
				if (to_x < d->thePathfinder->m_logicalExtent.lo.x) return 1; // abort
				if (to_y < d->thePathfinder->m_logicalExtent.lo.y) return 1; // abort 
				if (to_x > d->thePathfinder->m_logicalExtent.hi.x) return 1; // abort 
				if (to_y > d->thePathfinder->m_logicalExtent.hi.y) return 1; // abort 
			}
			TCheckMovementInfo info;
			info.cell.x = to_x;
			info.cell.y = to_y;
			info.layer = from->getLayer();
			info.centerInCell = d->centerInCell;
			info.radius = d->radius;
			info.considerTransient = false;
			info.acceptableSurfaces = d->theLoco->getValidSurfaces();
			pfBump( PF_MC_LINE );
			if (!d->thePathfinder->checkForMovement(d->obj, info) || info.enemyFixed) {
				return 1; //abort.
			}	
			if (info.enemyFixed) {
				return 1; //abort.
			}
			ICoord2D newCellCoord;
			newCellCoord.x = to_x;
			newCellCoord.y = to_y;

			UnsignedInt newCostSoFar = from->getCostSoFar( ) + 0.5f*COST_ORTHOGONAL;
			if (to->getType() == PathfindCell::CELL_CLIFF ) {
				return 1;
			}
			if (info.allyFixedCount) {
				return 1;
			} else if (info.enemyFixed) {
				return 1;
			}

			if (!to->allocateInfo(newCellCoord)) {
				// Out of cells for pathing...
 				return 1;
			}								
			to->setBlockedByAlly(false);
			/* The shortcut probe has to be priced the same way the ordinary expansion is, or it
				 undercuts it: a straight run at the goal that pays nothing for traffic would beat
				 every route the flow model just spent its cost steering units onto. */
			{
				const UnsignedInt travel = from->getTravelSoFar() + COST_ORTHOGONAL;
				to->setTravelSoFar(travel);
				if (d->thePathfinder->flowCostsOn() && to->getLayer()==LAYER_GROUND) {
					newCostSoFar += d->thePathfinder->flowStepCost(COST_ORTHOGONAL, to_x, to_y, d->radius, travel);
				}
			}
			Int costRemaining = 0;
			costRemaining = to->costToGoal( d->goalCell );
			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			if (onList)
			{
				// already on one of the lists - if existing costSoFar is less, 
				// the new cell is on a longer path, so skip it
				if (to->getCostSoFar() <= newCostSoFar)
					return 0; // keep going.
			}
			to->setCostSoFar(newCostSoFar);
			// keep track of path we're building - point back to cell we moved here from
			to->setParentCell(from) ;
			to->setTotalCost(to->getCostSoFar() + costRemaining) ;

			//DEBUG_LOG(("Cell (%d,%d), Parent cost %d, newCostSoFar %d, cost rem %d, tot %d\n", 
			//	to->getXIndex(), to->getYIndex(), 
			//	to->costSoFar(from), newCostSoFar, costRemaining, to->getCostSoFar() + costRemaining));

			// if to was on closed list, remove it from the list
			if (to->getClosed())
				d->thePathfinder->m_closedList = to->removeFromClosedList( d->thePathfinder->m_closedList );

			// if the to was already on the open list, remove it so it can be re-inserted in order
			if (to->getOpen())
				d->thePathfinder->m_openList = to->removeFromOpenList( d->thePathfinder->m_openList );

			// insert to in open list such that open list is sorted, smallest total path cost first
			d->thePathfinder->m_openList = to->putOnSortedOpenList( d->thePathfinder->m_openList );
	}

	return 0;	// keep going
}




Int Pathfinder::examineNeighboringCells(PathfindCell *parentCell, PathfindCell *goalCell, const LocomotorSet& locomotorSet, 
																				 Bool isHuman, Bool centerInCell, Int radius, const ICoord2D &startCellNdx,
																				 const Object *obj, Int attackDistance)
{
	pfBump( PF_EXPAND );
		Bool canPathThroughUnits = false;
		if (obj && obj->getAIUpdateInterface()) {
			canPathThroughUnits = obj->getAIUpdateInterface()->canPathThroughUnits();
		}
		Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;
		/* The straight-line-to-goal probe below walks every cell between this cell and the goal and
			 runs a full checkForMovement on each of them.  EA fired it from *every* cell the search
			 expanded, so an open map cost O(cells expanded * distance to goal) movement checks - a
			 single 5000-cell search was measured at 1.4 million of them, and that was the whole of the
			 pathfinder's frame time.  The probe only ever adds shortcut cells to the open list, so
			 skipping one costs nothing but a little more exploring; fire it only when this cell is
			 strictly closer to the goal than any cell we have probed from in this search, which is
			 exactly when the shortcut has a new chance of getting through.  Deterministic: the state
			 is a plain function of the search's own cell order and is cleared with the lists. */
		Bool probeToGoal = false;
		if (goalCell) {
			Int pdx = IABS(goalCell->getXIndex()-parentCell->getXIndex());
			Int pdy = IABS(goalCell->getYIndex()-parentCell->getYIndex());
			Int pdSqr = pdx*pdx + pdy*pdy;
			if (pdSqr < m_probeBestDistSqr) {
				m_probeBestDistSqr = pdSqr;
				probeToGoal = true;
			}
		}
		const Bool noWallUp = ( locomotorSet.getValidSurfaces() & LOCOMOTORSURFACE_NO_WALL_UP ) != 0;		// (G310)
		if (probeToGoal && attackDistance==NO_ATTACK && !m_isTunneling && !locomotorSet.isDownhillOnly() && goalCell
				&& !( noWallUp && parentCell->getType() == PathfindCell::CELL_CLIFF )) {
			ExamineCellsStruct info;
			info.thePathfinder = this;
			info.theLoco = &locomotorSet;
			info.centerInCell = centerInCell;
			info.radius = radius;
			info.obj = obj;
			info.isHuman = isHuman;
			info.isCrusher = isCrusher;
			info.goalCell = goalCell;
			ICoord2D start, end;
			start.x = parentCell->getXIndex();
			start.y = parentCell->getYIndex();
			end.x = goalCell->getXIndex();
			end.y = goalCell->getYIndex();
			iterateCellsAlongLine(start, end, parentCell->getLayer(), examineCellsCallback, &info);
		}

		Int cellCount = 0;
		// expand search to neighboring orthogonal cells
		static ICoord2D delta[] = 
		{ 
			{ 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, 
			{ 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } 
		};
		const Int numNeighbors = 8;
		const Int firstDiagonal = 4;
		ICoord2D newCellCoord;
		PathfindCell *newCell;
		const Int adjacent[5] = {0, 1, 2, 3, 0};
		Bool neighborFlags[8] = {false, false, false, false, false, false, false};

		UnsignedInt newCostSoFar;

		/* The parent's ground height is the same for all eight neighbours, so the downhill and cliff
			 checks below read it once per expansion rather than once per neighbour. Fetched only when
			 one of them first asks, because most expansions never need it. */
		Bool hasParentHeight = false;
		Real parentHeight = 0.0f;

		for( int i=0; i<numNeighbors; i++ )
		{
			neighborFlags[i] = false;
			// a diagonal needs one of its two orthogonal sides open; that is known before any lookup
			// (the orthogonals all ran first), so a closed corner costs nothing
			if (i>=firstDiagonal) {
				// make sure one of the adjacent sides is open.
				if (!neighborFlags[adjacent[i-4]] && !neighborFlags[adjacent[i-3]]) {
					continue;
				}
			}
			// determine neighbor cell to try
			newCellCoord.x = parentCell->getXIndex() + delta[i].x;
			newCellCoord.y = parentCell->getYIndex() + delta[i].y;

			if (isHuman) {
				// check if new cell is in logical map.	(computer can move off logical map)
				if (newCellCoord.x < m_logicalExtent.lo.x) continue;
				if (newCellCoord.y < m_logicalExtent.lo.y) continue;
				if (newCellCoord.x > m_logicalExtent.hi.x) continue;
				if (newCellCoord.y > m_logicalExtent.hi.y) continue;
			}

			// get the neighboring cell
			newCell = getCell(parentCell->getLayer(), newCellCoord.x, newCellCoord.y );

			// check if cell is on the map
			if (newCell == NULL)
				continue;

			// check if this neighbor cell is already on the open (waiting to be tried)
			// or closed (already tried) lists
			Bool onList = false;
			if (newCell->hasInfo()) {
				if (newCell->getOpen() || newCell->getClosed())
				{
					// already on one of the lists
					onList = true;
				}
			}
			if (onList) {
				// we have already examined this one, so continue.
				continue;
			}

			Bool notZonePassable = false;
			if ((newCell->getLayer()==LAYER_GROUND) && !m_zoneManager.isPassable(newCellCoord.x, newCellCoord.y)) {
				notZonePassable = true;
			}

			// do the gravity check here
			if ( locomotorSet.isDownhillOnly() )
			{
				if (!hasParentHeight) {
					parentHeight = TheTerrainLogic->getGroundHeight(parentCell->getXIndex() * PATHFIND_CELL_SIZE_F, parentCell->getYIndex() * PATHFIND_CELL_SIZE_F);
					hasParentHeight = true;
				}
				const Real toHeight = TheTerrainLogic->getGroundHeight(newCellCoord.x * PATHFIND_CELL_SIZE_F, newCellCoord.y * PATHFIND_CELL_SIZE_F);

				if ( parentHeight < toHeight )
					continue;
			}

			// (G310) up a wall goes nobody who may only go down it; and who has no goal but makes way for another does not go over an edge for that
			if ( noWallUp && newCell->getLayer() == LAYER_GROUND
					&& ( climbsWall( parentCell->getXIndex(), parentCell->getYIndex(), newCellCoord.x, newCellCoord.y )
						|| ( goalCell == NULL && climbsWall( newCellCoord.x, newCellCoord.y, parentCell->getXIndex(), parentCell->getYIndex() ) ) ) )
				continue;

			Bool movementValid = true;
			Bool dozerHack = false;
			if (validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), newCell, parentCell )) {
			}	else {
				movementValid = false;
				if (obj->isKindOf(KINDOF_DOZER)) {
					if (newCell->getType()==PathfindCell::CELL_OBSTACLE) {
						Object *obstacle = TheGameLogic->findObjectByID(newCell->getObstacleID());
						// (G34, 2026-12-11) a player's buildings, going up or standing, let through that player's
						// own builders only - nobody else's, whether player
						// or computer (not an ally's either: EA let any
						// builder not an enemy through); a neutral one, a civilian building, keeps EA's rule
						if (obstacle && ( obstacle->getControllingPlayer() == obj->getControllingPlayer() ||
															obj->getRelationship(obstacle) == NEUTRAL )) {
							movementValid = true;
							dozerHack = true;
						}
					}
				}
				if (!movementValid && !m_isTunneling) {
					continue;
				}
			}	
			if (!dozerHack) 
				neighborFlags[i] = true;

			TCheckMovementInfo info;
			info.cell = newCellCoord;
			info.layer = parentCell->getLayer();
			info.centerInCell = centerInCell;
			info.radius = radius;
			info.considerTransient = false;
			info.acceptableSurfaces = locomotorSet.getValidSurfaces();
			Int dx = newCellCoord.x-startCellNdx.x;
			Int dy = newCellCoord.y-startCellNdx.y;
			if (dx<0) dx = -dx;
			if (dy<0) dy = -dy;
			if (dx>1+radius) info.considerTransient = false;
			if (dy>1+radius) info.considerTransient = false;
			pfBump( PF_MC_EXPAND );
			if (!checkForMovement(obj, info) || info.enemyFixed) {
				if (!m_isTunneling) {
					continue;
				}
				movementValid = false;
			}	
			if (movementValid && !newCell->getPinched()) {
				//Note to self - only turn off tunneling after check for movement.jba. 
				m_isTunneling = false;
			}
			if (!newCell->hasInfo()) {
				if (!newCell->allocateInfo(newCellCoord)) {
					// Out of cells for pathing...
 					return cellCount;
				}								
				cellCount++;
			}

			newCostSoFar = newCell->costSoFar( parentCell );

			/* The flow charge.  Ground covered is tracked separately from cost paid, because the
				 crossing charge asks "when will we be standing here" and a detour taken to dodge
				 somebody does not slow the unit down - charging the penalties into the clock as well
				 would have the search believe it arrives whole seconds later than it does. */
			{
				const Int stepBase = (i>=firstDiagonal) ? COST_DIAGONAL : COST_ORTHOGONAL;
				const UnsignedInt travel = parentCell->getTravelSoFar() + stepBase;
				newCell->setTravelSoFar(travel);
				if (m_flowCosts && newCell->getLayer()==LAYER_GROUND) {
					newCostSoFar += flowStepCost(stepBase, newCellCoord.x, newCellCoord.y, radius, travel);
				}
			}

			if (info.allyMoving && dx<10 && dy<10) {
				newCostSoFar += 3*COST_DIAGONAL;
			}
			if (newCell->getType() == PathfindCell::CELL_CLIFF && !newCell->getPinched() ) {
				if (!hasParentHeight) {
					parentHeight = TheTerrainLogic->getGroundHeight(parentCell->getXIndex() * PATHFIND_CELL_SIZE_F, parentCell->getYIndex() * PATHFIND_CELL_SIZE_F);
					hasParentHeight = true;
				}
				const Real toHeight = TheTerrainLogic->getGroundHeight(newCellCoord.x * PATHFIND_CELL_SIZE_F, newCellCoord.y * PATHFIND_CELL_SIZE_F);

				if ( fabs(parentHeight - toHeight)<PATHFIND_CELL_SIZE_F) {
					newCostSoFar += 7*COST_DIAGONAL;
				}
			} else if (newCell->getPinched()) {
				// (a footprint-scaled penalty here was tried and reverted: along cliff and building
				// edges it inflated vehicle path costs the heuristic knows nothing about, so long
				// searches ballooned, exhausted the cell pool and hitched - retail flat cost)
				newCostSoFar += COST_ORTHOGONAL;
			}
			newCell->setBlockedByAlly(false);
			if (info.allyFixedCount>0) {
				Int costFactor = 3*COST_DIAGONAL;
				if (attackDistance != NO_ATTACK) {
					costFactor = 3*COST_DIAGONAL;
				}
				if (canPathThroughUnits) {
					newCostSoFar += costFactor;
				}	else {
					newCell->setBlockedByAlly(true);
					newCostSoFar += costFactor;
				}
			} 
			Int costRemaining = 0;
			if (goalCell) {
				if (attackDistance == NO_ATTACK)  {
					costRemaining = newCell->costToGoal( goalCell );
				}	else {
					dx = newCellCoord.x - goalCell->getXIndex();
					dy = newCellCoord.y - goalCell->getYIndex();
					costRemaining = COST_ORTHOGONAL*sqrt(dx*dx + dy*dy);
					costRemaining -= attackDistance/2;
					if (costRemaining<0) costRemaining=0;
					if (info.allyGoal) {
						if (obj->isKindOf(KINDOF_VEHICLE)) {
							newCostSoFar += 3*COST_ORTHOGONAL; 
						}	else {
							// Infantry can pass through infantry.
							newCostSoFar += COST_ORTHOGONAL;
						}
					}
				}
			}
			if (notZonePassable) {
				newCostSoFar += 100*COST_ORTHOGONAL;
			}
			//
			// A hundred cells of detour per obstacle cell - it buys "go round unless there is no
			// way round at all", which is right for a wall and wrong for a site the builder is
			// entitled to cross: a footprint is many cells, so the builder was walking the length
			// of the base to avoid its own half-built barracks.  It crosses at plain ground cost.
			//
			if (newCell->getType()==PathfindCell::CELL_OBSTACLE && !builderMayCross(newCell)) {
				newCostSoFar += 100*COST_ORTHOGONAL;
			}
			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			if (onList)
			{
				// already on one of the lists - if existing costSoFar is less, 
				// the new cell is on a longer path, so skip it
				if (newCell->getCostSoFar() <= newCostSoFar)
					continue;
			}
			if (m_isTunneling) {
				if (!validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), newCell, parentCell )) {
					newCostSoFar += 10*COST_ORTHOGONAL;
				}
			}
			newCell->setCostSoFar(newCostSoFar);
			// keep track of path we're building - point back to cell we moved here from
			newCell->setParentCell(parentCell) ;
			if (m_isTunneling) {
				costRemaining = 0; // find the closest valid cell.
			}
			newCell->setTotalCost(newCell->getCostSoFar() + costRemaining) ;

			//DEBUG_LOG(("Cell (%d,%d), Parent cost %d, newCostSoFar %d, cost rem %d, tot %d\n", 
			//	newCell->getXIndex(), newCell->getYIndex(), 
			//	newCell->costSoFar(parentCell), newCostSoFar, costRemaining, newCell->getCostSoFar() + costRemaining));

			// if newCell was on closed list, remove it from the list
			if (newCell->getClosed())
				m_closedList = newCell->removeFromClosedList( m_closedList );

			// if the newCell was already on the open list, remove it so it can be re-inserted in order
			if (newCell->getOpen())
				m_openList = newCell->removeFromOpenList( m_openList );

			// insert newCell in open list such that open list is sorted, smallest total path cost first
			m_openList = newCell->putOnSortedOpenList( m_openList );
		}
	return cellCount;
}


/// (G121b) diagnostics: why the last findPath asked on this thread came back as it did
static thread_local const char *t_lastFindWhy = "";
const char *Pathfinder_lastFindWhy( void ) { return t_lastFindWhy; }

/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
//-------------------------------------------------------------------------------------------------
/** (G126, rules generation 39) The way out of the obstacle a search starts in: its obstacle cells, nearest first, and the clear
	* cells round them a unit of these surfaces may stand on.  1 at the first of those in goalZone (exitX, exitY), 0 when the
	* obstacle has none, -1 when it has more than TUNNEL_BLOB_MAX cells (too big to tell; the search goes on as EA's).
	* (G201) The start comes as its place on the map: asked of the cell itself, that is read from the cell's search record, which
	* a cell under an obstacle has only while a unit is noted on it.  A unit that stood in one unnoted - the site of a building was
	* laid over it - ended the game there (an all-AI test match, minute 9:49). */
//-------------------------------------------------------------------------------------------------
Int Pathfinder::tunnelWayOut( const ICoord2D &start, Bool isCrusher, LocomotorSurfaceTypeMask surfaces, Int goalZone, Int *exitX, Int *exitY )
{
	enum { TUNNEL_BLOB_MAX = 200, SEEN_SIZE = 4096 };		// a cell and its 8 neighbours each: at most 1,800 keys, under half full
	ICoord2D blob[ TUNNEL_BLOB_MAX ];
	UnsignedInt seen[ SEEN_SIZE ];		// (x << 16 | y) + 1, 0 empty: an open-addressed set of the cells looked at
	for( Int i = 0; i < SEEN_SIZE; ++i )
		seen[ i ] = 0;
	Int head = 0, tail = 0;
	blob[ tail ] = start;
	++tail;
	{
		const UnsignedInt key = ( ( (UnsignedInt)blob[ 0 ].x << 16 ) | (UnsignedInt)( blob[ 0 ].y & 0xFFFF ) ) + 1;
		seen[ ( key * 2654435761u ) & ( SEEN_SIZE - 1 ) ] = key;
	}
	static const Int DX[ 8 ] = { 1, -1, 0, 0, 1, 1, -1, -1 };
	static const Int DY[ 8 ] = { 0, 0, 1, -1, 1, -1, 1, -1 };
	while( head < tail )
	{
		const ICoord2D at = blob[ head++ ];
		for( Int k = 0; k < 8; ++k )
		{
			const Int nx = at.x + DX[ k ], ny = at.y + DY[ k ];
			if( nx < m_extent.lo.x || nx > m_extent.hi.x || ny < m_extent.lo.y || ny > m_extent.hi.y )
				continue;
			const UnsignedInt key = ( ( (UnsignedInt)nx << 16 ) | (UnsignedInt)( ny & 0xFFFF ) ) + 1;
			UnsignedInt slot = ( key * 2654435761u ) & ( SEEN_SIZE - 1 );
			Bool already = FALSE;
			while( seen[ slot ] != 0 )
			{
				if( seen[ slot ] == key )
				{
					already = TRUE;
					break;
				}
				slot = ( slot + 1 ) & ( SEEN_SIZE - 1 );
			}
			if( already )
				continue;
			seen[ slot ] = key;
			PathfindCell *cell = getCell( LAYER_GROUND, nx, ny );
			if( cell == NULL )
				continue;
			if( cell->getType() == PathfindCell::CELL_OBSTACLE )
			{
				if( tail >= TUNNEL_BLOB_MAX )
					return -1;
				blob[ tail ].x = nx;
				blob[ tail ].y = ny;
				++tail;
				continue;
			}
			if( !validMovementPosition( isCrusher, surfaces, cell, NULL ) )
				continue;
			if( m_zoneManager.getEffectiveZone( surfaces, isCrusher, cell->getZone() ) == goalZone )
			{
				*exitX = nx;
				*exitY = ny;
				return 1;
			}
		}
	}
	return 0;
}

Path *Pathfinder::findPath( Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, 
													 const Coord3D *rawTo)
{
	PathProfile pfProfile( PF_FIND );
	// (G81) the parallel engine: the turn running now may have had this very search run on another core
	if (m_psApply != NULL) {
		Path *answer = NULL;
		if (takePrecomputedFind(obj, locomotorSet, from, rawTo, &answer)) {
			t_lastFindWhy = answer ? "a helper's search found a path" : "a helper's search found none";
			return answer;
		}
		/* (G387, rules generation 55) An attacker whose spot another one took a moment ago, in this same tick, looks for one more on the map
			 as it is now, and where there is none he asks for the way to his target's own place.  No helper has looked for that way: the
			 logic thread went over 33,000 cells for it, four times in one tick of a match of 64 - 26 ms, and the tick took 41 of the 33 it
			 has.  He keeps his place at the head of the queue instead, as a unit does whose search the tick has no more cells for, and the
			 helpers find the way before the next tick.  Once an attack: what he asks then is a way, not an attack. */
		if (m_psApply->pred.first == PathfindPrediction::ATTACK && obj != NULL && obj == m_psApply->obj && TheGameLogic != NULL &&
				TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G387 &&
				( m_queuePRTail - m_queuePRHead + PATHFIND_QUEUE_LEN ) % PATHFIND_QUEUE_LEN < PATHFIND_QUEUE_LEN - 4 * PathfindBatch::MAX_ITEMS) {
			m_putOff = obj->getID();
			t_lastFindWhy = "put off to the next tick, for a helper";
			return NULL;
		}
	}
	// the unit whose search the budget stopped, at the head of the queue again for the same goal:
	// carry on from the cell it stopped on, in the corridor it was laid in, or take the answer
	// another search finished for it in the meantime
	if (obj && obj->getID() == m_search.owner && m_search.owner == m_queueOwnerID &&
			rawTo->x == m_search.rawTo.x && rawTo->y == m_search.rawTo.y) {
		m_search.claimed = TRUE;
		if (m_search.done) {
			Path *path = m_search.result;
			m_search.result = NULL;
			m_search.done = FALSE;
			m_search.owner = INVALID_ID;
			return path;
		}
		t_lastFindWhy = "a stopped search carried on";
		return continueFindPath(obj, locomotorSet, TRUE);
	}
	// the main search's state is about to be laid out again; only the queue asks for it, so whatever
	// is held is the head unit's and it has just asked for something else
	dropSuspendedSearch();
	if (!clientSafeQuickDoesPathExist(locomotorSet, from, rawTo)) {
		t_lastFindWhy = "the quick zone check said no";
		return NULL;
	}
	t_lastFindWhy = "the cell search found none";

	/* the corridor the hierarchical search laid out used to get a second, unrestricted retry
		 when the cell search failed inside it - on the grounds that the corridor can be too
		 tight for the unit's footprint.  That retry searches the whole map, and the whole map
		 is what makes a logic frame take seconds: measured searches ran to 140513 cells / 285ms
		 against a 5000-cell-per-frame budget.  A corridor that is too tight is a corridor to
		 widen, not a reason to drop the corridor, so the retry is gone. */
	Path *pat = internalFindPath(obj, locomotorSet, from, rawTo);
	if (pat!=NULL) {
		return pat;
	}

/* hierarchical build path code.
	if (pat) {

		Path *path = newInstance(Path);
		PathNode *prior = NULL;
		for (PathNode *node = pat->getLastNode(); node; node=node->getPrevious()) {
			Bool unobstructed = true;
			if (prior!=NULL) {
				unobstructed = isLinePassable( obj, locomotorSet.getValidSurfaces(), 
				prior->getLayer(), *prior->getPosition(), *node->getPosition(), false, true);
			}
			if (unobstructed) {
				path->prependNode( node->getPosition(), node->getLayer() );
				path->getFirstNode()->setCanOptimize(node->getCanOptimize());	
				path->getFirstNode()->setNextOptimized(path->getFirstNode()->getNext());
			} else {
				Path *linkPath = findClosestPath(obj, locomotorSet, node->getPosition(), 
					prior->getPosition(), false, 0, true);
				if (linkPath==NULL) {
					DEBUG_LOG(("Couldn't find path - unexpected. jba.\n"));
					continue;
				}
				PathNode *linkNode = linkPath->getLastNode();
				if (linkNode==NULL) {
					DEBUG_LOG(("Empty path - unexpected. jba.\n"));
					continue;
				}
				for (linkNode=linkNode->getPrevious(); linkNode; linkNode=linkNode->getPrevious()) {
					path->prependNode( linkNode->getPosition(), linkNode->getLayer() );
					path->getFirstNode()->setCanOptimize(linkNode->getCanOptimize());
					path->getFirstNode()->setNextOptimized(path->getFirstNode()->getNext());
				}
				linkPath->deleteInstance();
			}
			prior = node;
		}
		pat->deleteInstance();
		path->optimize(obj, locomotorSet.getValidSurfaces(), false);
		if (TheGlobalData->m_debugAI) {
			setDebugPath(path);
		}
		return path;
	}
*/
	return NULL; 
}
/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
Path *Pathfinder::internalFindPath( Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, 
													 const Coord3D *rawTo)
{
	//CRCDEBUG_LOG(("Pathfinder::findPath()\n"));
#ifdef INTENSE_DEBUG
	DEBUG_LOG(("internal find path...\n"));
#endif

	Bool centerInCell = true;
	Int radius = 0;
	if (obj) {
		getRadiusAndCenter(obj, radius, centerInCell);
	}
	beginFlowSearch(obj);

	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}

	if (rawTo->x == 0.0f && rawTo->y == 0.0f) {
		DEBUG_LOG(("Attempting pathfind to 0,0, generally a bug.\n"));
		return NULL;
	}
	DEBUG_ASSERTCRASH(m_openList==NULL && m_closedList == NULL, ("Dangling lists."));
	if (m_isMapReady == false) {
		return NULL;
	}

	Coord3D adjustTo = *rawTo;
	Coord3D *to = &adjustTo;
	Coord3D corner;
	Coord3D clipFrom = *wayBegins( locomotorSet.getValidSurfaces(), obj ? obj->getLayer() : LAYER_GROUND, from, &corner );		// (G310)
	clip(&clipFrom, &adjustTo);

	if (!centerInCell) {
		adjustTo.x += PATHFIND_CELL_SIZE_F/2;
		adjustTo.y += PATHFIND_CELL_SIZE_F/2;
	}

	m_isTunneling = false;

	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	// determine goal cell
	PathfindCell *goalCell = getCell( destinationLayer, to );
	if (goalCell == NULL) {
		return NULL;
	}
	
	ICoord2D cell;
	worldToCell( to, &cell );

	if (!checkDestination(obj, cell.x, cell.y, destinationLayer, radius, centerInCell)) {
		t_lastFindWhy = "the goal cell is no place to stand (checkDestination)";
		return NULL;
	}
	// determine start cell
	ICoord2D startCellNdx;
	worldToCell(&clipFrom, &startCellNdx);
	PathfindLayerEnum layer = LAYER_GROUND;
	if (obj) {
		layer = obj->getLayer();
	}
	PathfindCell *parentCell = getClippedCell( layer,&clipFrom );
	if (parentCell == NULL) {
		return NULL;
	}

	//
	// Determine if this pathfind is "tunneling" or not.
	// A tunneling pathfind starts from within an obstacle, and is allowed
	// to ignore obstacle cells until it reaches a cell that is no longer
	// classified as an obstacle.  At that point, the pathfind behaves normally.
	//
	if (parentCell->getType() == PathfindCell::CELL_OBSTACLE)	{
		m_isTunneling = true;
	}
	else {
		m_isTunneling = false;
	}

	Int zone1, zone2;
	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;
	zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, parentCell->getZone()); 
	zone2 =  m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, goalCell->getZone());

	if (layer==LAYER_WALL && zone1 == 0) {
		return NULL;
	}

	if (destinationLayer==LAYER_WALL && zone2 == 0) {
		return NULL;
	}

	// the same screen again, inside the search: a builder crossing its own site is the third way of
	// "moving into or out of a building" that this test already knows about
	if (goalCell->isObstaclePresent(m_ignoreObstacleID) || m_isTunneling || m_ignoreUnderConstruction) {
		// Use terrain zones instead of building zones, since we are moving into or out of a building.
		zone2 = m_zoneManager.getEffectiveTerrainZone(zone2);
		zone2 =  m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, zone2);
		zone1 = m_zoneManager.getEffectiveTerrainZone(zone1);
		zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), isCrusher, zone1); 
	}																																 

	//DEBUG_LOG(("Zones %d to %d\n", zone1, zone2));

	if ( zone1 != zone2) {
		//DEBUG_LOG(("Intense Debug Info - Pathfind Zone screen failed-cannot reach desired location.\n"));
		t_lastFindWhy = "the zone screen said no";
		return NULL;
	}

	// sanity check - if destination is invalid, can't path there
	if (validMovementPosition( isCrusher, destinationLayer, locomotorSet, to ) == false)	{
		m_isTunneling = false;
		t_lastFindWhy = "the goal is no valid position";
		return NULL;
	}

	/* (G126, rules generation 39) A start inside an obstacle: the screen above compared the terrain's zones and let it through,
		 and the cell search tunnels out to the first clear cell and goes on from there as any search.  So the goal is in reach
		 only through the clear ground round the obstacle: none of it in the goal's zone, and the search would go over 40,000
		 cells for nothing; some of it, and the pre-search can lay its corridor from there. */
	Bool haveTunnelExit = FALSE;
	Coord3D tunnelExit;
	tunnelExit.zero();
	Int tunnelNoWayCap = 0;
	if( m_isTunneling && !m_ignoreUnderConstruction && m_ignoreObstacleID == INVALID_ID && TheGameLogic != NULL &&
			TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G126 &&
			parentCell->getLayer() == LAYER_GROUND && goalCell->getLayer() == LAYER_GROUND )
	{
		const Int goalZone = m_zoneManager.getEffectiveZone( locomotorSet.getValidSurfaces(), isCrusher, goalCell->getZone() );
		const Bool goalInObstacle = goalCell->getType() == PathfindCell::CELL_OBSTACLE || goalCell->isObstaclePresent( m_ignoreObstacleID );
		Int exitX = -1, exitY = -1;
		const Int wayOut = tunnelWayOut( startCellNdx, isCrusher, locomotorSet.getValidSurfaces(), goalZone, &exitX, &exitY );
		/* no way out reaches the goal's ground: the search still takes the unit out of its obstacle toward the goal, as
			 the partial route of a capped search, but stops after TUNNEL_NO_WAY_CELLS cells instead of the whole map's
			 40,000 (its next ask, from clear ground, the zone screen turns down at once) */
		enum { TUNNEL_NO_WAY_CELLS = 1000 };
		if( wayOut == 0 && !goalInObstacle )
			tunnelNoWayCap = TUNNEL_NO_WAY_CELLS;
		if( wayOut == 1 )
		{
			haveTunnelExit = TRUE;
			tunnelExit.x = ( exitX + 0.5f ) * PATHFIND_CELL_SIZE_F;
			tunnelExit.y = ( exitY + 0.5f ) * PATHFIND_CELL_SIZE_F;
			tunnelExit.z = TheTerrainLogic->getGroundHeight( tunnelExit.x, tunnelExit.y );
		}
	}

	/* (G507, rules generation 57, a big map) The same at the other end: the goal is the building the unit is sent to and may walk into (an oil
		 derrick to capture, a building to hack or to blow up).  The pre-search walks the blocks' zones, in which a building is an island of
		 its own, so there was no corridor, and the cell search went over the open map: a ranger below a wall with a derrick on top of it took
		 its 40,000 cells, found nothing and asked again, for the whole match - 1,944 of these searches in 20 minutes on the star fort, 10 ms
		 each.  Now the corridor goes to the clear ground at the building's side that the unit's own zone reaches. */
	Bool haveGoalDoor = FALSE;
	Coord3D goalDoor;
	goalDoor.zero();
	if( !m_isTunneling && !m_ignoreUnderConstruction && m_ignoreObstacleID != INVALID_ID && TheGameLogic != NULL &&
			TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G498 && bigMapPathRules() &&
			parentCell->getLayer() == LAYER_GROUND && goalCell->getLayer() == LAYER_GROUND && goalCell->isObstaclePresent( m_ignoreObstacleID ) )
	{
		const Int startZone = m_zoneManager.getEffectiveZone( locomotorSet.getValidSurfaces(), isCrusher, parentCell->getZone() );
		Int doorX = -1, doorY = -1;
		if( tunnelWayOut( cell, isCrusher, locomotorSet.getValidSurfaces(), startZone, &doorX, &doorY ) == 1 )
		{
			haveGoalDoor = TRUE;
			goalDoor.x = ( doorX + 0.5f ) * PATHFIND_CELL_SIZE_F;
			goalDoor.y = ( doorY + 0.5f ) * PATHFIND_CELL_SIZE_F;
			goalDoor.z = TheTerrainLogic->getGroundHeight( goalDoor.x, goalDoor.y );
		}
	}

	/* The hierarchical pre-search lays the corridor the cell search keeps to, and it used to run in
		 findPath before any of the screens above. A request one of them refuses needs no corridor, and
		 its pre-search was the frame's dearest work: on the minute-20 window of Twilight Flame with
		 eight Hard AIs a refused request's pre-search ran to 2.9 ms ahead of the closest-path fallback
		 that answered it instead. Run here, it is asked only for a search that will happen. The
		 screens read no corridor, the pre-search asks without a unit, and it clears the tunneling
		 flag, so both are put back for the cell search. */
	Int cellCapForSearch = 0;		// (G85) 0 = the classic 40000 cells
	{
		const Bool tunneling = m_isTunneling;
		m_lastGoalObstacle = goalCell->isObstaclePresent(m_ignoreObstacleID);	// (G85) diagnostics
		/* (G85) The same three cases the zone screen above judges by the terrain's zones: a goal under an obstacle, a
			 unit tunneling, a builder crossing its own site.  The pre-search walks the blocks' zones, in which such a
			 goal lies in a zone of its own that no corridor reaches, so it walks until its cap whatever the cap: with
			 the big map's 16000 a GLA worker one cell from its stash's site spent 16 ms in it, every time.  These keep
			 the classic cap, and the cell search after them its classic 40000. */
		/* (G118, rules generation 33) Every builder's search sets m_ignoreUnderConstruction, so every builder kept the
			 classic caps - and a dozer at the foot of a fortress (the Hotstepper v4 match, fortress 28) never found
			 the way up its ramp to a spot 16 cells above it: the pre-search stopped at 2500 fifteen cells short, the cell
			 search after it ended sixteen cells short, and six dozers tried for 40 minutes.  The walk there is 374 cells.
			 A goal that is no building's footprint is one a corridor can reach, so such a search gets the big map's cap;
			 a goal inside a site keeps the classic one.  A builder that still fails waits between its tries (G116a). */
		const Bool siteGoal = m_ignoreUnderConstruction &&
			!( TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G118 && goalCell->getType() != PathfindCell::CELL_OBSTACLE );
		const Bool corridorCanReach = !( ( m_lastGoalObstacle && !haveGoalDoor ) || ( m_isTunneling && !haveTunnelExit ) || siteGoal );	// (G126) from the way out, (G507) to the building's door
		m_preSearchMayGrow = corridorCanReach;
		const Int64 hierT0 = Clock_Ticks();
		m_zoneManager.clearPassableFlags();
		Path *hPat = findHierarchicalPath(isHuman, locomotorSet, haveTunnelExit ? &tunnelExit : from, haveGoalDoor ? &goalDoor : rawTo, false);	// (G126, G507)
		m_preSearchMayGrow = FALSE;
		if( hPat != NULL && haveTunnelExit )
		{
			// (G126) the corridor runs from the way out: the unit's own cell and the obstacle round it are in it too
			ICoord2D startCell;
			worldToCell( from, &startCell );
			m_zoneManager.setPassableWithNeighbors( startCell.x, startCell.y );
		}
		if( hPat != NULL && haveGoalDoor )
			m_zoneManager.setPassableWithNeighbors( cell.x, cell.y );		// (G507) the building's own cells, and the ground round it
		{
			const Int64 hierFreq = Clock_Ticks_Per_Second();
			m_lastHierMs = hierFreq > 0 ? 1000.0f * (Real)(Clock_Ticks() - hierT0) / (Real)hierFreq : 0.0f;
			if (m_lastHierMs > 5.0f)		// (G85) diagnostics: a pre-search that cost a frame its time, on whichever thread
				DEBUG_LOG(("PRE-SEARCH SLOW frame %u unit '%s': %s at %d, %.1f ms%s, (%.0f,%.0f)->(%.0f,%.0f)%s | surfaces 0x%x; crossings asked %d: edge cell in another block zone %d, its own zone not the block's %d, across in another map zone %d, across already looked at %d, taken %d\n",
					TheGameLogic->getFrame(), obj ? obj->getTemplate()->getName().str() : "?", hierResultName(m_lastHierResult),
					m_lastHierCount, m_lastHierMs, pfOnWorker() ? " on a helper" : " on the logic thread",
					from->x, from->y, rawTo->x, rawTo->y, m_lastGoalObstacle ? ", goal on an obstacle" : "",
					(UnsignedInt)locomotorSet.getValidSurfaces(), t_hierCross[ 0 ], t_hierCross[ 1 ], t_hierCross[ 2 ], t_hierCross[ 3 ],
					t_hierCross[ 4 ], t_hierCross[ 5 ]));
		}
		/* (G85, rules generation 1, a big map) A pre-search that ran and found no corridor has already looked
			 further than the cell search can: up to BIG_MAP_HIERARCHICAL_CAP crossings between blocks, against the
			 cell search's 40000 cells, which is about 400 blocks.  So the cell search after it would not find the goal
			 either; it hands back the partial route it got nearest with, and the unit asks again later.  It stops at
			 OPEN_MAP_CELLS_WITHOUT_CORRIDOR cells instead of 40000, and the partial route is just shorter. */
#ifdef DEBUG_LOGGING
		/* (G118b) logging only: a builder's pre-search under rules 33 that found no corridor - the goal cell, whether the
			 big map's cap applied, and how the pre-search ended (the fortress dozers of the v4 match) */
		if (hPat == NULL && m_ignoreUnderConstruction && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G118)
		{
			static Int s_builderNoCorridor = 0;
			if (s_builderNoCorridor < 400)
			{
				++s_builderNoCorridor;
				DEBUG_LOG(("BUILDER NO CORRIDOR frame %u '%s' %u: (%.0f,%.0f)->(%.0f,%.0f), goal cell type %d, %s, pre-search %s at %d (%.1f ms)%s\n",
					TheGameLogic->getFrame(), obj ? obj->getTemplate()->getName().str() : "?", obj ? (UnsignedInt)obj->getID() : 0u,
					from->x, from->y, rawTo->x, rawTo->y, (Int)goalCell->getType(), corridorCanReach ? "big cap" : "classic cap",
					hierResultName(m_lastHierResult), m_lastHierCount, m_lastHierMs, pfOnWorker() ? " on a helper" : ""));
			}
		}
#endif
		enum { OPEN_MAP_CELLS_WITHOUT_CORRIDOR = 10000 };
		cellCapForSearch = 0;
		if (hPat == NULL && corridorCanReach && (m_lastHierResult == HIER_CAPPED || m_lastHierResult == HIER_EXHAUSTED) &&
				bigMapPathRules())
			cellCapForSearch = OPEN_MAP_CELLS_WITHOUT_CORRIDOR;
		if( tunnelNoWayCap > 0 )
			cellCapForSearch = tunnelNoWayCap;		// (G126) out of its obstacle and no further
		if (hPat) {
			if (hPat != PF_WORKER_PATH) hPat->deleteInstance();	// (G81) a worker's corridor has no path
		}	else {
			m_zoneManager.setAllPassable();
		}
		m_lastSearchRestricted = (hPat != NULL);
		m_isTunneling = tunneling;
		beginFlowSearch(obj);
	}

	ICoord2D pos2d;
	worldToCell(to, &pos2d);
	if (!goalCell->allocateInfo(pos2d)) {
		m_isTunneling = false;
		return NULL;
	}
	if (parentCell!=goalCell) {
		worldToCell(&clipFrom, &pos2d);
		if (!parentCell->allocateInfo(pos2d)) {
			goalCell->releaseInfo();
			m_isTunneling = false;
			return NULL;
		}
	}

	// sanity check - if source is invalid, we have to cheat
	if (validMovementPosition( isCrusher, layer, locomotorSet, from ) == false)	{
		// somehow we got to an impassable location.
		m_isTunneling = true;
	}

	parentCell->startPathfind(goalCell);

	// initialize "open" list to contain start cell
	m_openList = parentCell;
	PathfindCell::setOpenListSeed( parentCell );

	// "closed" list is initially empty
	m_closedList = NULL;

	// what the cell search needs from here on, kept where it can be picked up again next frame
	ResumableSearch &s = m_search;
	s.from = *from;
	s.rawTo = *rawTo;
	s.to = adjustTo;
	s.goalCell = goalCell;
	s.parentCell = parentCell;
	s.closestCell = NULL;
	s.closestDistanceSqr = FLT_MAX;
	s.startCellNdx = startCellNdx;
	s.goalCellNdx = cell;
	s.radius = radius;
	s.centerInCell = centerInCell;
	s.isHuman = isHuman;
	s.cellCount = 0;
	s.credited = 0;
	s.cellCap = cellCapForSearch;			// (G85)
	s.hierCount = m_lastHierCount;		// (G85) diagnostics
	s.hierResult = m_lastHierResult;
	s.hierMs = m_lastHierMs;
	s.goalObstacle = m_lastGoalObstacle;
	// only the request at the head of the queue has a budget to run out of
	return continueFindPath(obj, locomotorSet, obj != NULL && obj->getID() == m_queueOwnerID);
}

/**
 * The A* loop of internalFindPath, from wherever the search last stopped.  With mayStop it stops
 * again once the queue's cells for this frame are spent: the lists stay as they are, the answer is
 * NULL and isSearchSuspended() says why.  The budget is a count of cells, so every machine stops
 * on the same one.
 */
Path *Pathfinder::continueFindPath( Object *obj, const LocomotorSet& locomotorSet, Bool mayStop )
{
	ResumableSearch &s = m_search;
	if (s.owner != INVALID_ID) {
		// a search stopped on an earlier frame: put back what it was searching with
		beginFlowSearch(obj);
		m_flowNow = s.flowNow;
		m_flowNowBucket = s.flowNowBucket;
		thePathStartDirX = s.startDirX;
		thePathStartDirY = s.startDirY;
		thePathStartDirValid = s.startDirValid;
		m_isTunneling = s.isTunneling;
		m_ignoreObstacleID = s.ignoreObstacleID;
		m_ignoreUnderConstruction = s.ignoreUnderConstruction;
		// (G34c) whose sites: the search's own unit's player (not saved with the search, it is that unit's)
		m_ignoreUnderConstructionFor = ( m_ignoreUnderConstruction && obj != NULL ) ? obj->getControllingPlayer() : NULL;
		m_lastSearchRestricted = s.restricted;
		m_lastHierCount = s.hierCount;		// (G85) diagnostics
		m_lastHierResult = s.hierResult;
		m_lastHierMs = s.hierMs;
		m_lastGoalObstacle = s.goalObstacle;
		/* Every cell the search owns is on its lists, which releaseInfo leaves alone - except the
			 goal, which holds an info from the start and joins a list only once it is reached.  A unit
			 clearing its goal or position there in between hands that info back, so it is fetched
			 again; nothing points at it, since the goal is nobody's parent yet. */
		if (!s.goalCell->allocateInfo(s.goalCellNdx)) {
			dropSuspendedSearch();
			return NULL;
		}
	}
#if defined _DEBUG || defined _INTERNAL
	Int startTimeMS = Clock_Milliseconds_Coarse();
#endif
	// release-visible timing (DebugLogFile.txt) for searches that cost a visible frame: how
	// much was the A* itself and how much the path build/optimize after it
	Int64 fpFreq64 = 0, fpT0 = 0;
	fpFreq64 = Clock_Ticks_Per_Second();
	fpT0 = Clock_Ticks();
	const Coord3D *from = &s.from;
	const Coord3D *rawTo = &s.rawTo;
	const Coord3D *to = &s.to;
	PathfindCell *goalCell = s.goalCell;
	PathfindCell *parentCell = s.parentCell;
	const Bool isHuman = s.isHuman;
	const Bool centerInCell = s.centerInCell;
	const Int radius = s.radius;
	const ICoord2D startCellNdx = s.startCellNdx;
	Int cellCount = s.cellCount;
	const Int cellsBefore = cellCount;

	/* Every other search in this file caps the cells it will look at - findClosestPath has
		 MAX_CELL_COUNT, patchPath has CELL_LIMIT, findAttackPath has ATTACK_CELL_LIMIT - and this
		 one, the main one, had none: it ran until the open list emptied, which on a failed search
		 means every reachable cell on the map.  The per-frame budget does not catch it either,
		 because PATHFIND_CELLS_PER_FRAME is only tested between queued requests and
		 m_cumulativeCellsAllocated is only credited once a search has already finished.  So one
		 request could spend the whole frame: 140513 cells / 285 ms measured, against a budget of
		 5000.  The cap is a fixed count, not a timer, so every machine and every replay stops the
		 search at the same cell. */
	/* Lowering this was tried twice, to bound the tail rather than the throughput: a search that
		 hits the cap hands back the partial route it has and the unit asks again later, so most
		 searches never notice. Both times it pulls in two directions and the movement one loses.

		 At 5000: 4v4 p99 7.08ms to 6.67 and stuck 149 to 87, but four players go blocked unit-frames
		 7,673 to 9,595, stuck 9.8 to 86.8, and a frame over 16.7ms where there had been none. At
		 10000, with the request cap below already in place: the worst frame of four matches 16.0ms
		 to 11.4, and blocked 7,191 to 9,908 with the mean and p99 both worse.

		 A truncated route is a unit walking at a wall it cannot see round, and it pays for that with
		 another search a second later. Three separate attempts to buy the tail with search capacity
		 (this, twice, and the queue's cell budget) all bought it with movement instead. */
	/* Since the search stops at the queue's cell budget and carries on next frame, this no longer
		 bounds a frame, so it is no longer the 20000 it was for that.  What is left for it to bound is
		 how long one request holds the head of the queue - 40000 cells is 16 frames at 2500 a frame -
		 and the cell-info pool, so a goal that cannot be reached still ends. */
	enum { MAX_INTERNAL_CELL_COUNT = 40000 };
	Bool hitCellCap = false;
	const Int cellCap = s.cellCap > 0 ? s.cellCap : (Int)MAX_INTERNAL_CELL_COUNT;	// (G85) less after a failed pre-search on a big map

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	while( m_openList != NULL )
	{
		if (cellCount > cellCap) {
			hitCellCap = true;
			break;
		}

		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = m_openList;
		m_openList = parentCell->removeFromOpenList(m_openList);

		if (parentCell == goalCell)
		{
			// success - found a path to the goal
			Bool show = TheGlobalData->m_debugAI==AI_DEBUG_PATHS;
#ifdef INTENSE_DEBUG
			DEBUG_LOG(("internal find path SUCCESS...\n"));
			Int count = 0;
			if (cellCount>1000 && obj) {
				show = true;
				DEBUG_LOG(("cells %d obj %s %x from (%f,%f) to(%f, %f)\n", count, obj->getTemplate()->getName().str(), obj, from->x, from->y, to->x, to->y));
#ifdef STATE_MACHINE_DEBUG
				if( obj->getAIUpdateInterface() )
				{
					DEBUG_LOG(("State %s\n",  obj->getAIUpdateInterface()->getCurrentStateName().str()));
				}
#endif
				TheScriptEngine->AppendDebugMessage("Big path", false);
			}
#endif
			if (show)
				debugShowSearch(true);

			m_lastFindCells = cellCount;		// (G124) diagnostics
			m_isTunneling = false;
			// construct and return path
			Int64 fpT1 = 0, fpT2 = 0;
			fpT1 = Clock_Ticks();
			Path *path =  buildActualPath( obj, locomotorSet.getValidSurfaces(), from, goalCell, centerInCell, false );
			fpT2 = Clock_Ticks();
			if (fpFreq64 > 0) {
				Real searchMs = 1000.0f * (Real)(fpT1 - fpT0) / (Real)fpFreq64;
				Real buildMs = 1000.0f * (Real)(fpT2 - fpT1) / (Real)fpFreq64;
				if (searchMs + buildMs > 2.0f && !pfOnWorker()) {	// (G81) a worker's path is built later
					Int nodes = 0;
					if (path)
						for (const PathNode *n = path->getFirstNode(); n; n = n->getNext())
							nodes++;
					DEBUG_LOG(("Pathfind frame %d '%s' [%s]: %d cells, search %.1f ms, build+optimize %.1f ms, %d nodes, (%.0f,%.0f)->(%.0f,%.0f) | pre-search %s at %d, %.1f ms%s | %s\n",
										 TheGameLogic->getFrame(), obj ? obj->getTemplate()->getName().str() : "?",
										 m_lastSearchRestricted ? "corridor" : "openmap",
										 cellCount, searchMs, buildMs, nodes, from->x, from->y, rawTo->x, rawTo->y,
										 hierResultName(m_lastHierResult), m_lastHierCount, m_lastHierMs,
										 m_lastGoalObstacle ? ", goal on an obstacle" : "", turnName().str()));
				}
			}
			closeSearch();
			parentCell->releaseInfo();
			return path;
		}	

		// put parent cell onto closed list - its evaluation is finished
		m_closedList = parentCell->putOnClosedList( m_closedList );

		/* remember the cell that got nearest the goal, so a search stopped by the cap can still
			 hand back the part of the route it did work out.  Reporting no path at all would leave
			 the unit standing there refusing the order. */
		{
			Int dx = IABS(goalCell->getXIndex()-parentCell->getXIndex());
			Int dy = IABS(goalCell->getYIndex()-parentCell->getYIndex());
			Real distSqr = (Real)(dx*dx+dy*dy);
			if (distSqr < s.closestDistanceSqr) {
				s.closestDistanceSqr = distSqr;
				s.closestCell = parentCell;
			}
		}

		// Check to see if we can change layers in this cell.
		checkChangeLayers(parentCell);

		cellCount += examineNeighboringCells(parentCell, goalCell, locomotorSet, isHuman, centerInCell, radius, startCellNdx, obj, NO_ATTACK);

		if (mayStop && m_openList != NULL &&
				m_cumulativeCellsAllocated + (cellCount - cellsBefore) >= PATHFIND_CELLS_PER_FRAME) {
			// the frame's cells are spent: keep the lists and carry on from here next frame, charging
			// this frame for the part it did
			m_cumulativeCellsAllocated += cellCount - cellsBefore;
			s.credited += cellCount - cellsBefore;
			s.cellCount = cellCount;
			s.parentCell = parentCell;
			s.owner = obj->getID();
			s.done = FALSE;
			s.claimed = TRUE;
			s.flowNow = m_flowNow;
			s.flowNowBucket = m_flowNowBucket;
			s.startDirX = thePathStartDirX;
			s.startDirY = thePathStartDirY;
			s.startDirValid = thePathStartDirValid;
			s.isTunneling = m_isTunneling;
			s.ignoreObstacleID = m_ignoreObstacleID;
			s.ignoreUnderConstruction = m_ignoreUnderConstruction;
			s.restricted = m_lastSearchRestricted;
			m_isTunneling = false;
			return NULL;
		}
	}
	m_lastFindCells = cellCount;		// (G124) diagnostics: the search ended without the goal (capped, or no way)

	/* the cap stopped the search - return the best partial route rather than nothing, so the unit
		 closes on the goal and the next request picks up from there.  The partial path is built the
		 same way a complete one is, so the caller cannot tell the difference and nothing downstream
		 needs to learn about capped searches. */
	if (hitCellCap && s.closestCell && s.closestCell != parentCell) {
		Path *partial = buildActualPath( obj, locomotorSet.getValidSurfaces(), from, s.closestCell, centerInCell, false );
		if (partial) {
			if (fpFreq64 > 0) {
				Int64 fpTCap = 0;
				fpTCap = Clock_Ticks();
				DEBUG_LOG(("Pathfind CAPPED frame %d unit '%s' %u [%s]: %d cells, %.1f ms, partial to %d cells short of goal, (%.0f,%.0f)->(%.0f,%.0f) | pre-search %s at %d, %.1f ms%s | %s\n",
									 TheGameLogic->getFrame(), obj ? obj->getTemplate()->getName().str() : "?", obj ? (UnsignedInt)obj->getID() : 0u,
									 m_lastSearchRestricted ? "corridor" : "openmap",
									 cellCount, 1000.0f * (Real)(fpTCap - fpT0) / (Real)fpFreq64,
									 (Int)sqrt(s.closestDistanceSqr), from->x, from->y, rawTo->x, rawTo->y,
									 hierResultName(m_lastHierResult), m_lastHierCount, m_lastHierMs,
									 m_lastGoalObstacle ? ", goal on an obstacle" : "", turnName().str()));
			}
			m_isTunneling = false;
			closeSearch();
			parentCell->releaseInfo();
			goalCell->releaseInfo();
			return partial;
		}
	}

	// failure - goal cannot be reached
#if defined _DEBUG || defined _INTERNAL
#ifdef INTENSE_DEBUG
	DEBUG_LOG(("internal find path FAILURE...\n"));
#endif
	if (TheGlobalData->m_debugAI == AI_DEBUG_PATHS)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		addIcon(NULL, 0, 0, color);
		debugShowSearch(false);
		Coord3D pos;
		pos = *from;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);
		pos = *to;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);	
		Real dx, dy;
		dx = from->x - to->x;
		dy = from->y - to->y;

		Int count = sqrt(dx*dx+dy*dy)/(PATHFIND_CELL_SIZE_F/2);
		if (count<2) count = 2;
		Int i;
		color.green = 0;
		for (i=1; i<count; i++) {
			pos.x = from->x + (to->x-from->x)*i/count;
			pos.y = from->y + (to->y-from->y)*i/count;
			pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
			addIcon(&pos, PATHFIND_CELL_SIZE_F/2, 60, color);

		}
	}	

	if (obj) {
		Bool valid;
		const Bool isCrusher = obj->getCrusherLevel() > 0;
		valid = validMovementPosition( isCrusher, obj->getLayer(), locomotorSet, to ) ;

		DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
		DEBUG_LOG(("Pathfind failed from (%f,%f) to (%f,%f), OV %d\n", from->x, from->y, to->x, to->y, valid));
		DEBUG_LOG(("Unit '%s', time %f, cells %d\n", obj->getTemplate()->getName().str(), (Clock_Milliseconds_Coarse()-startTimeMS)/1000.0f,cellCount));
#ifdef DUMP_PERF_STATS
		TheGameLogic->incrementOverallFailedPathfinds();
#endif
#ifdef STATE_MACHINE_DEBUG
		if( obj->getAIUpdateInterface() )
		{
			DEBUG_LOG(("state %s\n", obj->getAIUpdateInterface()->getCurrentStateName().str()));
		}
#endif
	}
#endif
	// release-visible trace (DebugLogFile.txt): a failed search is otherwise invisible outside
	// debug builds, and "no path" reports need the cell count to tell a dry pool from a real
	// dead end
	{
		Int64 fpTFail = 0;
		fpTFail = Clock_Ticks();
		const Real failMs = (fpFreq64 > 0) ? 1000.0f * (Real)(fpTFail - fpT0) / (Real)fpFreq64 : 0.0f;
		DEBUG_LOG(("Pathfind FAILED frame %d unit '%s' [%s] from (%.0f,%.0f) to (%.0f,%.0f), %d cells, %.1f ms | pre-search %s at %d, %.1f ms%s\n",
							 TheGameLogic->getFrame(), obj ? obj->getTemplate()->getName().str() : "?",
							 m_lastSearchRestricted ? "corridor" : "openmap",
							 from->x, from->y, to->x, to->y, cellCount, failMs,
							 hierResultName(m_lastHierResult), m_lastHierCount, m_lastHierMs,
							 m_lastGoalObstacle ? ", goal on an obstacle" : ""));
	}
	m_isTunneling = false;
	closeSearch();
	parentCell->releaseInfo();
	goalCell->releaseInfo();
	return NULL;
}

/**
 * Checks to see if there is enough path width at this cell for ground
 * movement.  Returns the width available.
 */
Int Pathfinder::clearCellForDiameter(Bool crusher, Int cellX, Int cellY, PathfindLayerEnum layer, Int pathDiameter)	  
{
	Int radius = pathDiameter/2;
	Int numCellsAbove = radius;
	if (radius==0) numCellsAbove++;
	Int i, j;
	Bool clear = true;
	Bool cutCorners = false;
	if (radius>1) {
		cutCorners = true;
		// We remove the outside corner cells from the check.
	}
	for (i=cellX-radius; i<cellX+numCellsAbove; i++) {
		Bool xMinOrMax = (i==cellX-radius) || (i==cellX+numCellsAbove-1);
		for (j=cellY-radius; j<cellY+numCellsAbove; j++) {
			Bool yMinOrMax = (j==cellY-radius) || (j==cellY+numCellsAbove-1);
			if (xMinOrMax && yMinOrMax && cutCorners) {
				continue; // this is an outside corner cell, and we are cutting corners. jba. :)
			}
			PathfindCell	*cell = getCell(layer, i, j);
			if (cell) {
				if (cell->getType() != PathfindCell::CELL_CLEAR) {
					if (cell->getType() == PathfindCell::CELL_OBSTACLE) {
						if (cell->isObstacleFence()) {
							if (!crusher) {
								clear = false;
							}
						} else if (!builderMayCross(cell)) {
							//
							// This width test is what Path::optimizeGroundPath asks before it straightens
							// a leg (buildGroundPath -> isGroundPathPassable -> here), so a site the
							// builder is allowed to walk over has to read as clear here too.  Left as an
							// obstacle, no leg across it could ever be straightened and the builder was
							// handed the raw cell-by-cell staircase the search came up with - a turn
							// every cell, which is the stall at each crossing.
							//
							clear = false;
						}
					} else {
						clear = false;
					}
				}
				if (cell->getFlags() == PathfindCell::UNIT_PRESENT_FIXED && pathDiameter>=2) {
					Object *obj = TheGameLogic->findObjectByID(cell->getPosUnit());
					if (obj) {
						if (crusher) {
							if (obj->getCrushableLevel()>1) {
								clear = false;
							}
						} else {
							if (obj->getCrushableLevel()>0) {
								clear = false;
							}
						}
					}
				}
			} else {
				return false; // off the map.
			}
			if (!clear) break;
		}
	}
	if (clear) {
		if (radius==0) return 1;
		return 2*radius;
	}
	if (pathDiameter < 2) return 0;
	return clearCellForDiameter(crusher, cellX, cellY, layer, pathDiameter-2);
}

/**
 * Work backwards from goal cell to construct final path.
 */
Path *Pathfinder::buildGroundPath(Bool isCrusher, const Coord3D *fromPos, PathfindCell *goalCell, Bool center, Int pathDiameter )
{
	DEBUG_ASSERTCRASH( goalCell, ("Pathfinder::buildActualPath: goalCell == NULL") );

	Path *path = newInstance(Path);

	prependCells(path, fromPos, goalCell, center);

	// cleanup the path by checking line of sight
	path->optimizeGroundPath( isCrusher, pathDiameter );


#if defined _DEBUG || defined _INTERNAL
	if (TheGlobalData->m_debugAI==AI_DEBUG_GROUND_PATHS)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		Coord3D pos;
		for( PathNode *node = path->getFirstNode(); node; node = node->getNext() )
		{

			// create objects to show path - they decay

			pos = *node->getPosition();
			color.red = color.green = 1;
			if (node->getLayer() != LAYER_GROUND) {
				color.red = 0;
			}
			addIcon(&pos, PATHFIND_CELL_SIZE_F*.25f, 200, color);
		}

		// show optimized path
		for( PathNode *node = path->getFirstNode(); node; node = node->getNextOptimized() )
		{
			pos = *node->getPosition();
			addIcon(&pos, PATHFIND_CELL_SIZE_F*.8f, 200, color);
		}
		setDebugPath(path);
	}
#endif
	return path;
}			 

/**
 * Work backwards from goal cell to construct final path.
 */
Path *Pathfinder::buildHierachicalPath( const Coord3D *fromPos, PathfindCell *goalCell )
{
	DEBUG_ASSERTCRASH( goalCell, ("Pathfinder::buildHierachicalPath: goalCell == NULL") );
	if( pfOnWorker() )
	{
		workerMarkHierarchicalCorridor( fromPos, goalCell );	// (G81) the corridor, and no path to allocate
		return PF_WORKER_PATH;
	}

	Path *path = newInstance(Path);

	prependCells(path, fromPos, goalCell, true);

	/* Widen the corridor by one zone block on every side, along its whole length.
		 EA did this around the starting point only - jba [8/24/2003], "This allows the unit to get
		 around friendly units that may be near it" - and the rest of the corridor stayed one block
		 wide.  A block is ZONE_BLOCK_SIZE cells, so a wide unit whose footprint does not fit that
		 ribbon failed the cell search, and findPath used to answer that by searching the whole map
		 instead (measured at 140513 cells / 285 ms against a 5000-cell-per-frame budget).  Widening
		 is the same rescue at the right level: the search stays bounded by the length of the path
		 rather than by the area of the map. */
	for( PathNode *node = path->getFirstNode(); node; node = node->getNext() )
	{
		ICoord2D cellNdx;
		worldToCell(node->getPosition(), &cellNdx);
		m_zoneManager.setPassableWithNeighbors(cellNdx.x, cellNdx.y);
	}

#if defined _DEBUG || defined _INTERNAL
	if (TheGlobalData->m_debugAI==AI_DEBUG_PATHS)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		Coord3D pos;
		Int i;
		for (i=0; i<3; i++)
		for( PathNode *node = path->getFirstNode(); node; node = node->getNext() )
		{

			// create objects to show path - they decay

			pos = *node->getPosition();
			color.red = 1;
			color.green = 0.4f;
			if (node->getLayer() != LAYER_GROUND) {
				color.red = 0;
			}
			addIcon(&pos, PATHFIND_CELL_SIZE_F, 200, color);
		}
		setDebugPath(path);
	}
#endif
	return path;
}			 


struct MADStruct
{
	Pathfinder					*thePathfinder;
	Object							*obj;
	ObjectID						ignoreID;
};

/*static*/ Int Pathfinder::moveAlliesDestinationCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	MADStruct* d = (MADStruct*)userData;
	if (to) {
		if (to->getPosUnit()==INVALID_ID) {
			return 0;
		}
		if (to->getPosUnit()==d->obj->getID()) { 
			return 0;	// It's us.
		}
		if (to->getPosUnit()==d->ignoreID) { 
			return 0;	 // It's the one we are ignoring.
		}
		Object *otherObj = TheGameLogic->findObjectByID(to->getPosUnit());
		if (otherObj==NULL) return 0;
		if (d->obj->getRelationship(otherObj)!=ALLIES) {
			return 0;  // Only move allies.
		}
		if( otherObj && otherObj->getAI() && !otherObj->getAI()->isMoving() ) 
		{
			//Kris: Patch 1.01 November 3, 2003
			//Black Lotus exploit fix -- moving while hacking.
			if( otherObj->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) || otherObj->getAI()->isBusy() )
			{
				return 0; // Packing or unpacking objects for example 
			}
			//DEBUG_LOG(("Moving ally\n"));
			otherObj->getAI()->aiMoveAwayFromUnit(d->obj, CMD_FROM_AI);
		}
	}

	return 0;	// keep going
}

void Pathfinder::moveAlliesAwayFromDestination(Object *obj,const Coord3D& destination)
{
	MADStruct info;
	info.obj = obj;
	info.ignoreID = obj->getAI()->getIgnoredObstacleID();
	info.thePathfinder = this;
	PathfindLayerEnum layer = obj->getLayer();
	if (layer==LAYER_GROUND) {
		layer = TheTerrainLogic->getLayerForDestination(&destination);
	}
	iterateCellsAlongLine(*obj->getPosition(), destination, layer, moveAlliesDestinationCallback, &info);

}


struct GroundCellsStruct
{
	Pathfinder					*thePathfinder;
	Bool								centerInCell;
	Int									pathDiameter;
	PathfindCell				*goalCell;
	Bool								crusher;
};

/*static*/ Int Pathfinder::groundCellsCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	GroundCellsStruct* d = (GroundCellsStruct*)userData;
	if (from && to) {
			if (to->hasInfo()) {
				if (to->getOpen() || to->getClosed())
				{
					// already on one of the lists 
					return 1; // abort.
				}
			}
			// See how wide the cell is.
			Int clearDiameter = d->thePathfinder->clearCellForDiameter(d->crusher, to_x, to_y, to->getLayer(), d->pathDiameter); 
			if (clearDiameter != d->pathDiameter) {
				return 1;
			}
			ICoord2D newCellCoord;
			newCellCoord.x = to_x;
			newCellCoord.y = to_y;
			if (!to->allocateInfo(newCellCoord)) {
				// Out of cells for pathing...
 				return 1;
			}								

			UnsignedInt newCostSoFar = from->getCostSoFar( ) + 0.5f*COST_ORTHOGONAL;
			to->setBlockedByAlly(false);

			Int costRemaining = 0;
			costRemaining = to->costToGoal( d->goalCell );
			to->setCostSoFar(newCostSoFar);
			// keep track of path we're building - point back to cell we moved here from
			to->setParentCell(from) ;
			to->setTotalCost(to->getCostSoFar() + costRemaining) ;

			// insert to in open list such that open list is sorted, smallest total path cost first
			d->thePathfinder->m_openList = to->putOnSortedOpenList( d->thePathfinder->m_openList );
	}

	return 0;	// keep going
}

/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
Path *Pathfinder::findGroundPath( const Coord3D *from, 
													 const Coord3D *rawTo, Int pathDiameter, Bool crusher)
{
	//CRCDEBUG_LOG(("Pathfinder::findGroundPath()\n"));
#if defined _DEBUG || defined _INTERNAL
	Int startTimeMS = Clock_Milliseconds_Coarse();
#endif
#ifdef INTENSE_DEBUG
	DEBUG_LOG(("Find ground path..."));
#endif	
	Bool centerInCell = false;
	settleSuspendedSearch();
	beginFlowSearch(NULL);		// the group corridor is terrain, and every member rides it

	m_zoneManager.clearPassableFlags();
	Bool isHuman = true;

	Path *hPat = internal_findHierarchicalPath(isHuman, LOCOMOTORSURFACE_GROUND, from, rawTo, false, false);
	if (hPat) {
		if (hPat != PF_WORKER_PATH) hPat->deleteInstance();	// (G81) a worker's corridor has no path
	}	else {
		m_zoneManager.setAllPassable();
	}

	if (rawTo->x == 0.0f && rawTo->y == 0.0f) {
		DEBUG_LOG(("Attempting pathfind to 0,0, generally a bug.\n"));
		return NULL;
	}
	DEBUG_ASSERTCRASH(m_openList==NULL && m_closedList == NULL, ("Dangling lists."));
	if (m_isMapReady == false) {
		return NULL;
	}

	Coord3D adjustTo = *rawTo;
	Coord3D *to = &adjustTo;
	Coord3D clipFrom = *from;
	clip(&clipFrom, &adjustTo);

	m_isTunneling = false;

	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	
	ICoord2D cell;
	worldToCell( to, &cell );

	if (pathDiameter!=clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)) {
		Int offset=1;
		ICoord2D newCell;
		const Int MAX_OFFSET = 8;
		while (offset<MAX_OFFSET) {
			newCell = cell;
			cell.x += offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.y += offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.x -= offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.x -= offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.y -= offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.y -= offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.x += offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			cell.x += offset;
			if (clearCellForDiameter(crusher, cell.x, cell.y, destinationLayer, pathDiameter)==pathDiameter) break;
			offset++;
			cell = newCell;
		}
		if (offset >= MAX_OFFSET) {
			return NULL;
		}
	}

	// determine goal cell
	PathfindCell *goalCell = getCell( destinationLayer, cell.x, cell.y );
	if (goalCell == NULL) {
		return NULL;
	}
	if (!goalCell->allocateInfo(cell)) {
		return NULL;
	}

	// determine start cell
	ICoord2D startCellNdx;
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(from);
	PathfindCell *parentCell = getClippedCell( layer,&clipFrom );
	if (parentCell == NULL) {
		goalCell->releaseInfo();
		return NULL;
	}
	if (parentCell!=goalCell) {
		worldToCell(&clipFrom, &startCellNdx);
		if (!parentCell->allocateInfo(startCellNdx)) {
			goalCell->releaseInfo();
			return NULL;
		}
	}


	Int zone1, zone2;
	// m_isCrusher = false;
	zone1 = m_zoneManager.getEffectiveZone(LOCOMOTORSURFACE_GROUND, false, parentCell->getZone()); 
	zone2 =  m_zoneManager.getEffectiveZone(LOCOMOTORSURFACE_GROUND, false, goalCell->getZone());

	//DEBUG_LOG(("Zones %d to %d\n", zone1, zone2));

	if ( zone1 != zone2) {
		goalCell->releaseInfo();
		parentCell->releaseInfo();
		return NULL;
	}
	parentCell->startPathfind(goalCell);

	// initialize "open" list to contain start cell
	m_openList = parentCell;
	PathfindCell::setOpenListSeed( parentCell );

	// "closed" list is initially empty
	m_closedList = NULL;

	/* The group corridor was the last search in this file with no ceiling on it, and it is the most
		 expensive one per cell: every neighbour it looks at runs clearCellForDiameter, which reads a
		 six-by-six block. A three-unit team crossing Twilight Flame cost 40.5ms in one logic frame,
		 measured, and that was the worst frame of a four-player match.

		 The cap is a fixed cell count, so it stops at the same cell on every machine and in every
		 replay. Hitting it means the group gets no corridor at that width: AIGroup then tries 4 and
		 3 cells wide, and if none of them answers, every member paths for itself, which is what
		 retail did whenever the ground was too tight. */
	enum { MAX_GROUND_PATH_CELLS = 3000 };

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	Int cellCount = 0;
	/* (G508) The goal is given no cost of its own below, but the last neighbour's, and where it is the first neighbour looked at there is
		 none yet in that round: what stood in the variable then - anything at all, as it was declared inside the loop without a value -
		 decided the group's route about once in three hundred.  Now it is always the round before's. */
	UnsignedInt newCostSoFar = 0;
	while( m_openList != NULL )
	{
		if (cellCount > MAX_GROUND_PATH_CELLS) {
			DEBUG_LOG(("GROUNDPATH probe: gave up at %d cells, diameter %d\n", cellCount, pathDiameter));
			break;
		}

		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = m_openList;
		m_openList = parentCell->removeFromOpenList(m_openList);

		if (parentCell == goalCell)
		{
			// success - found a path to the goal	 
#ifdef INTENSE_DEBUG
	DEBUG_LOG((" time %d msec %d cells", (Clock_Milliseconds_Coarse()-startTimeMS), cellCount));
	DEBUG_LOG((" SUCCESS\n"));
#endif	
#if defined _DEBUG || defined _INTERNAL
			Bool show = TheGlobalData->m_debugAI==AI_DEBUG_GROUND_PATHS;
			if (show)
				debugShowSearch(true);
#endif
			m_isTunneling = false;
			// construct and return path
			Path *path =  buildGroundPath(crusher, from, goalCell, centerInCell, pathDiameter );
			cleanOpenAndClosedLists();
			parentCell->releaseInfo();
			return path;
		}	

		// put parent cell onto closed list - its evaluation is finished
		m_closedList = parentCell->putOnClosedList( m_closedList );

		// Check to see if we can change layers in this cell.
		checkChangeLayers(parentCell);

		GroundCellsStruct info;
		info.thePathfinder = this;
		info.centerInCell = centerInCell;
		info.pathDiameter = pathDiameter;
		info.goalCell = goalCell;
		info.crusher = crusher;
		ICoord2D start, end;
		start.x = parentCell->getXIndex();
		start.y = parentCell->getYIndex();
		end.x = goalCell->getXIndex();
		end.y = goalCell->getYIndex();
		iterateCellsAlongLine(start, end, parentCell->getLayer(), groundCellsCallback, &info);

		// expand search to neighboring orthogonal cells
		static ICoord2D delta[] = 
		{ 
			{ 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, 
			{ 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } 
		};
		const Int numNeighbors = 8;
		const Int firstDiagonal = 4;
		ICoord2D newCellCoord;
		PathfindCell *newCell;
		const Int adjacent[5] = {0, 1, 2, 3, 0};
		Bool neighborFlags[8] = {false, false, false, false, false, false, false};

		for( int i=0; i<numNeighbors; i++ )
		{
			neighborFlags[i] = false;
			// determine neighbor cell to try
			newCellCoord.x = parentCell->getXIndex() + delta[i].x;
			newCellCoord.y = parentCell->getYIndex() + delta[i].y;

			// get the neighboring cell
			newCell = getCell(parentCell->getLayer(), newCellCoord.x, newCellCoord.y );

			// check if cell is on the map
			if (newCell == NULL)
				continue;

			if ((newCell->getLayer()==LAYER_GROUND) && !m_zoneManager.isPassable(newCellCoord.x, newCellCoord.y)) {
				// check if we are within 3.
				Bool passable = false;
				if (m_zoneManager.clipIsPassable(newCellCoord.x+3, newCellCoord.y+3)) passable = true;
				if (m_zoneManager.clipIsPassable(newCellCoord.x-3, newCellCoord.y+3)) passable = true;
				if (m_zoneManager.clipIsPassable(newCellCoord.x+3, newCellCoord.y-3)) passable = true;
				if (m_zoneManager.clipIsPassable(newCellCoord.x-3, newCellCoord.y-3)) passable = true;
				if (!passable) continue;
			}

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			Bool onList = false;
			if (newCell->hasInfo()) {
				if (newCell->getOpen() || newCell->getClosed())
				{
					// already on one of the lists 
					onList = true;
				}
			}
			Int clearDiameter = 0;
			if (newCell!=goalCell) {

				if (i>=firstDiagonal) {
					// make sure one of the adjacent sides is open.
					if (!neighborFlags[adjacent[i-4]] && !neighborFlags[adjacent[i-3]]) {
						continue;
					}
				}

				// See how wide the cell is.
				clearDiameter = clearCellForDiameter(crusher, newCellCoord.x, newCellCoord.y, newCell->getLayer(), pathDiameter); 
				if (newCell->getType() != PathfindCell::CELL_CLEAR) {
					continue;
				}
				if (newCell->getPinched()) {
					continue;
				}
				neighborFlags[i] = true;

				if (!newCell->allocateInfo(newCellCoord)) {
					// Out of cells for pathing...
 					continue;
				}								
				cellCount++;

				newCostSoFar = newCell->costSoFar( parentCell );
				if (clearDiameter<pathDiameter) {
					int delta = pathDiameter-clearDiameter;
					newCostSoFar += 0.6f*(delta*COST_ORTHOGONAL);
				}
				newCell->setBlockedByAlly(false);
			}
			Int costRemaining = 0;
			costRemaining = newCell->costToGoal( goalCell );

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			if (onList)
			{
				// already on one of the lists - if existing costSoFar is less, 
				// the new cell is on a longer path, so skip it
				if (newCell->getCostSoFar() <= newCostSoFar)
					continue;
			}
			//DEBUG_LOG(("CELL(%d,%d)L%d CD%d CSF %d, CR%d // ",newCell->getXIndex(), newCell->getYIndex(), 
			//	newCell->getLayer(), clearDiameter, newCostSoFar, costRemaining));
			//if ((cellCount&7)==0) DEBUG_LOG(("\n"));
			newCell->setCostSoFar(newCostSoFar);
			// keep track of path we're building - point back to cell we moved here from
			newCell->setParentCell(parentCell) ;
			newCell->setTotalCost(newCell->getCostSoFar() + costRemaining) ;

			//DEBUG_LOG(("Cell (%d,%d), Parent cost %d, newCostSoFar %d, cost rem %d, tot %d\n", 
			//	newCell->getXIndex(), newCell->getYIndex(), 
			//	newCell->costSoFar(parentCell), newCostSoFar, costRemaining, newCell->getCostSoFar() + costRemaining));

			// if newCell was on closed list, remove it from the list
			if (newCell->getClosed())
				m_closedList = newCell->removeFromClosedList( m_closedList );

			// if the newCell was already on the open list, remove it so it can be re-inserted in order
			if (newCell->getOpen())
				m_openList = newCell->removeFromOpenList( m_openList );

			// insert newCell in open list such that open list is sorted, smallest total path cost first
			m_openList = newCell->putOnSortedOpenList( m_openList );
		}


	}
	// failure - goal cannot be reached
#ifdef INTENSE_DEBUG
	DEBUG_LOG((" FAILURE\n"));
#endif	
#if defined _DEBUG || defined _INTERNAL
	if (TheGlobalData->m_debugAI)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		addIcon(NULL, 0, 0, color);
		debugShowSearch(false);
		Coord3D pos;
		pos = *from;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);
		pos = *to;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);	
		Real dx, dy;
		dx = from->x - to->x;
		dy = from->y - to->y;

		Int count = sqrt(dx*dx+dy*dy)/(PATHFIND_CELL_SIZE_F/2);
		if (count<2) count = 2;
		Int i;
		color.green = 0;
		for (i=1; i<count; i++) {
			pos.x = from->x + (to->x-from->x)*i/count;
			pos.y = from->y + (to->y-from->y)*i/count;
			pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
			addIcon(&pos, PATHFIND_CELL_SIZE_F/2, 60, color);

		}
	}	

	DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
	DEBUG_LOG(("FindGroundPath failed from (%f,%f) to (%f,%f)\n", from->x, from->y, to->x, to->y));
	DEBUG_LOG(("time %f\n", (Clock_Milliseconds_Coarse()-startTimeMS)/1000.0f));
#endif
#ifdef DUMP_PERF_STATS
	TheGameLogic->incrementOverallFailedPathfinds();
#endif
	m_isTunneling = false;
	cleanOpenAndClosedLists();
	parentCell->releaseInfo();
	goalCell->releaseInfo();
	return NULL;
}

/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
void Pathfinder::processHierarchicalCell( const ICoord2D &scanCell, const ICoord2D &delta, PathfindCell *parentCell, 
																				 PathfindCell *goalCell, zoneStorageType parentZone, 
																				 zoneStorageType *examinedZones, Int &numExZones,
																				 Bool crusher, Int &cellCount, Bool rootCrossing)
{
	if (scanCell.x<m_extent.lo.x || scanCell.x>m_extent.hi.x ||
		scanCell.y<m_extent.lo.y || scanCell.y>m_extent.hi.y) {
		return;
	}
	if (parentZone == PathfindZoneManager::UNINITIALIZED_ZONE) {
		return;
	}
	++t_hierCross[ 0 ];		// (G115k) diagnostics
	if (parentZone != m_zoneManager.getBlockZone(LOCOMOTORSURFACE_GROUND, crusher, scanCell.x, scanCell.y, m_map))
		++t_hierCross[ 1 ];
	if (parentZone == m_zoneManager.getBlockZone(LOCOMOTORSURFACE_GROUND,
		crusher, scanCell.x, scanCell.y, m_map)) {
		PathfindCell *newCell = getCell(LAYER_GROUND, scanCell.x, scanCell.y);
		if( newCell == NULL )
			return;

		//
		// The shipped code returned here unless the cell ALREADY had an info record - which
		// only a cell with a unit standing on it has - so the block-level search could never
		// step out of a block and every long path fell back to a full-map A* (a goal 23 cells
		// away across a ridge cost 55,000 cells).  Allocate the record as the rest of this
		// function does; release it again on the early-outs below so the pool does not bleed.
		//
		Bool allocatedHere = FALSE;
		if( !newCell->hasInfo() )
		{
			if( !newCell->allocateInfo(scanCell) )
				return;
			allocatedHere = TRUE;
		}

		if( newCell->getOpen() || newCell->getClosed() )
		{
			// (G115x, rules generation 30) but the zone's own cell - the one the search entered it by - crosses as any other:
			// nothing has crossed from it yet, and a zone entered at a cell of a side (a one-cell zone in a block's corner)
			// has no other cell there to cross from.  The side scans reach it from rules generation 30 on only.
			// (G116a) withdrawn: rules generation 30's matches only
			// (G124, rules generation 37) and the unit's own cell, the search's first: rootCrossing (the side scans of its block)
			if( !( rootCrossing && newCell == parentCell ) &&
					( newCell != parentCell || TheGameLogic == NULL || TheGameLogic->getRulesGeneration() != RULES_GENERATION_G115X ) )
				return; // already looked at this one.
		}

		ICoord2D adjacentCell = scanCell;
		//DEBUG_ASSERTCRASH(parentZone==newCell->getZone(), ("Different zones?"));
		if (parentZone!=newCell->getZone()) {
			++t_hierCross[ 2 ];		// (G115k)
			if (allocatedHere) newCell->releaseInfo();
			return;
		}
		adjacentCell.x += delta.x;
		adjacentCell.y += delta.y;
		if (adjacentCell.x<m_extent.lo.x || adjacentCell.x>m_extent.hi.x ||
			adjacentCell.y<m_extent.lo.y || adjacentCell.y>m_extent.hi.y) {
			if (allocatedHere) newCell->releaseInfo();
			return;
		}
		PathfindCell *adjNewCell = getCell(LAYER_GROUND, adjacentCell.x, adjacentCell.y);
		if (adjNewCell->hasInfo() && (adjNewCell->getOpen() || adjNewCell->getClosed())) {
			++t_hierCross[ 4 ];		// (G115k)
			if (allocatedHere) newCell->releaseInfo();
			return; // already looked at this one.
		}
		zoneStorageType parentGlobalZone = m_zoneManager.getEffectiveZone(LOCOMOTORSURFACE_GROUND, crusher, parentZone);

		/// @todo - somehow out of bounds or bogus newZone.
		zoneStorageType newZone = m_zoneManager.getBlockZone(LOCOMOTORSURFACE_GROUND,
							crusher, adjacentCell.x, adjacentCell.y, m_map);
		zoneStorageType newGlobalZone = m_zoneManager.getEffectiveZone(LOCOMOTORSURFACE_GROUND, crusher, newZone);
		if (newGlobalZone != parentGlobalZone) {
			++t_hierCross[ 3 ];		// (G115k)
			if (allocatedHere) newCell->releaseInfo();
			return; // can't step over. jba.
		}
		Int j;
		Bool found=false;
		for (j=0; j<numExZones; j++) {
			if (examinedZones[j] == newZone) {
				found = true;
				break;
			}
		}
		if (found) {
			if (allocatedHere) newCell->releaseInfo();
			return;
		}

		newCell->allocateInfo(scanCell);
		if (!newCell->getClosed() && !newCell->getOpen()) {
			m_closedList = newCell->putOnClosedList(m_closedList);
		}

		adjNewCell->allocateInfo(adjacentCell);
		if( adjNewCell->hasInfo() )
		{
			++t_hierCross[ 5 ];		// (G115k)

			cellCount++;
			Int curCost = adjNewCell->costToHierGoal(parentCell);
			Int remCost = adjNewCell->costToHierGoal(goalCell);
			if (adjNewCell->getPinched() || newCell->getPinched()) {
				curCost += 2*COST_ORTHOGONAL;
			}	else {
				examinedZones[numExZones] = newZone;
				numExZones++;
			}

			adjNewCell->setCostSoFar(parentCell->getCostSoFar() + curCost);
			adjNewCell->setTotalCost(adjNewCell->getCostSoFar()+remCost);
			adjNewCell->setParentCellHierarchical(parentCell);
			// insert newCell in open list such that open list is sorted, smallest total path cost first
			m_openList = adjNewCell->putOnSortedOpenList( m_openList );
		}

	}
}


/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
/// (G390) diagnostics: the queue's turn that is running and what was foreseen for it, for the same lines
AsciiString Pathfinder::turnName( void ) const
{
	static const char *const whyNames[ PathfindPrediction::WHY_COUNT ] =
		{ "searched ahead", "not waiting", "safe", "attack", "attack, no search", "patch", "quick", "off the map", "exit path", "crowd lane", "no unit" };
	static const char *const firstNames[ 4 ] = { "nothing", "a find", "a closest", "an attack" };
	AsciiString name;
	if( pfOnWorker() )
		name = "on a helper";
	else if( m_psApply == NULL )
		name = "no turn of the queue's";
	else
		name.format( "foreseen: %s (%s)%s%s%s", firstNames[ m_psApply->pred.first & 3 ],
			whyNames[ m_psApply->pred.why >= 0 && m_psApply->pred.why < PathfindPrediction::WHY_COUNT ? m_psApply->pred.why : 0 ],
			m_psApply->aborted ? ", stopped" : "", m_psApply->findDone ? ", a find answered" : "", m_psApply->findTaken ? " and taken" : "" );
	return name;
}

/// (G85) diagnostics: how a hierarchical search ended, for the slow-search lines
const char *Pathfinder::hierResultName( Int result )
{
	switch( result )
	{
		case HIER_FOUND: return "found";
		case HIER_CAPPED: return "capped";
		case HIER_EXHAUSTED: return "found no way";
		case HIER_CLOSEST: return "closest";
		default: return "not run";
	}
}

//-------------------------------------------------------------------------------------------------
/** (G310) What a unit that goes down walls but up none may cross out of a block besides the ground's own crossings: from parentCell in a
	* straight line over the cliffs of its block, up no wall, to a cell of one of the block's sides, and over that side.  As the
	* search's own scans, from each side's middle outwards, and one crossing a side into each zone. */
void Pathfinder::processWallCrossings( PathfindCell *parentCell, PathfindCell *goalCell, zoneStorageType parentZone,
																			 LocomotorSurfaceTypeMask surfaces, Bool isHuman, Bool crusher, Int &cellCount )
{
	enum { BLOCK = PathfindZoneManager::ZONE_BLOCK_SIZE };
	static const Int SIDE[ 4 ][ 2 ] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
	const Int fromX = parentCell->getXIndex(), fromY = parentCell->getYIndex();
	const Int x0 = fromX / BLOCK * BLOCK, y0 = fromY / BLOCK * BLOCK;
	const Bool fromCliff = parentCell->getType() == PathfindCell::CELL_CLIFF;
	const Real fromHeight = cornerHeight( fromX, fromY );
	for (Int side = 0; side < 4; ++side)
	{
		zoneStorageType taken[ BLOCK ];
		Int numTaken = 0;
		for (Int i = 1; i <= BLOCK; ++i)
		{
			Int offset = i >> 1;
			if (i & 1)
				offset = -offset;
			if (offset == BLOCK / 2)
				offset = -offset;
			ICoord2D at, across;
			at.x = side == 0 ? x0 : side == 1 ? x0 + BLOCK - 1 : x0 + BLOCK / 2 + offset;
			at.y = side == 2 ? y0 : side == 3 ? y0 + BLOCK - 1 : y0 + BLOCK / 2 + offset;
			across.x = at.x + SIDE[ side ][ 0 ];
			across.y = at.y + SIDE[ side ][ 1 ];
			if (at.x < m_extent.lo.x || at.x > m_extent.hi.x || at.y < m_extent.lo.y || at.y > m_extent.hi.y ||
					across.x < m_extent.lo.x || across.x > m_extent.hi.x || across.y < m_extent.lo.y || across.y > m_extent.hi.y)
				continue;
			if (isHuman && (at.x < m_logicalExtent.lo.x || at.x > m_logicalExtent.hi.x || at.y < m_logicalExtent.lo.y || at.y > m_logicalExtent.hi.y))
				continue;
			PathfindCell *next = getCell( LAYER_GROUND, across.x, across.y );
			const Bool levelWay = !fromCliff && m_zoneManager.getBlockZone( LOCOMOTORSURFACE_GROUND, crusher, at.x, at.y, m_map ) == parentZone;
			if (levelWay && next->getType() != PathfindCell::CELL_CLIFF)
				continue;		// the search's own scans cross there
			if (next->hasInfo() && (next->getOpen() || next->getClosed()))
				continue;
			if (!validMovementPosition( crusher, surfaces, next ))
				continue;
			const zoneStorageType zone = m_zoneManager.getBlockZone( LOCOMOTORSURFACE_GROUND, crusher, across.x, across.y, m_map );
			Int j = 0;
			while (j < numTaken && taken[ j ] != zone)
				++j;
			if (j < numTaken || climbsWall( at.x, at.y, across.x, across.y ))
				continue;
			if (!levelWay)
			{
				// a top seen from its foot: too high for any way that is no wall
				const Real atHeight = cornerHeight( at.x, at.y );
				const Int cells = max( IABS( at.x - fromX ), IABS( at.y - fromY ) );
				if (atHeight - fromHeight > WALL_STEEPNESS * 1.41421356f * PATHFIND_CELL_SIZE_F * (Real)cells)
					continue;
				if (!straightWay( fromX, fromY, at.x, at.y, surfaces, crusher ))
					continue;
			}
			if (!next->allocateInfo( across ))
				return;
			taken[ numTaken++ ] = zone;
			++cellCount;
			next->setCostSoFar( parentCell->getCostSoFar() + next->costToHierGoal( parentCell ) );
			next->setTotalCost( next->getCostSoFar() + next->costToHierGoal( goalCell ) );
			next->setParentCellHierarchical( parentCell );
			m_openList = next->putOnSortedOpenList( m_openList );
		}
	}
}

Path *Pathfinder::findHierarchicalPath( Bool isHuman, const LocomotorSet& locomotorSet, const Coord3D *from, 
													 const Coord3D *to, Bool crusher)
{
	PathProfile pfProfile( PF_HIER );
	/* findPath's pre-search runs ahead of the queue's cell budget and cannot stop for it, so it gets
		 a cap of its own. Each count is a scan cell and its neighbour across the block edge, two cells
		 on the lists, so this stops at about 5000. On Twilight Flame with eight Hard AIs, three seeds
		 to frame 42000, no pre-search that found its corridor listed 5000 cells (the largest of the 680
		 logged past 2500 was 4502), and every one that failed and listed more than 100 walked the whole
		 map, 9798 to 10853, for 4 to 7 ms; most were a builder a cell from its site, whose
		 under-construction footprint splits the block zones the search walks. A failed pre-search is a
		 cell search on the open map, so a capped one answers the same. */
	enum { MAX_HIERARCHICAL_CELL_COUNT = 2500 };
	return internal_findHierarchicalPath(isHuman, locomotorSet.getValidSurfaces(), from, to, crusher, FALSE,
		hierarchicalPreSearchCap( MAX_HIERARCHICAL_CELL_COUNT ));
}

/** (G85, rules generation 1) The pre-search's cap on a big map.  2500 was measured on Twilight Flame, a map
	* of about 2000 blocks; Hotstepper has 26896, and a unit there that has to go round a cliff to a spot thirteen
	* cells away needs a corridor 43 blocks long.  Its pre-search gave up at 2500, the cell search that follows a
	* failed pre-search walked the whole map up to its own cap of 40000 cells and handed back a partial route
	* that went nowhere, and the unit asked again a second or two later, for the whole match: 3504 such searches
	* in the first five minutes of a 56-player Hotstepper match, 6 to 10 ms each.  So past BIG_MAP_BLOCKS the cap
	* grows with the map, up to BIG_MAP_HIERARCHICAL_CAP.  A match from before rules generation 1 keeps the old
	* cap on every map, so its replays and saves play as they were recorded. */
enum { BIG_MAP_BLOCKS = 4096, BIG_MAP_HIERARCHICAL_CAP = 16000 };

Bool Pathfinder::bigMapPathRules( void )
{
	if( TheGameLogic == NULL || TheGameLogic->getRulesGeneration() < RULES_GENERATION_G85 )
		return FALSE;
	ICoord2D blocks;
	m_zoneManager.getExtent( blocks );
	return blocks.x * blocks.y > BIG_MAP_BLOCKS;
}

Int Pathfinder::hierarchicalPreSearchCap( Int classicCap )
{
	if( !m_preSearchMayGrow || !bigMapPathRules() )
		return classicCap;
	ICoord2D blocks;
	m_zoneManager.getExtent( blocks );
	const Int count = blocks.x * blocks.y;
	Int cap = (Int)( ( (Int64)classicCap * count ) / BIG_MAP_BLOCKS );
	if( cap > BIG_MAP_HIERARCHICAL_CAP )
		cap = BIG_MAP_HIERARCHICAL_CAP;
	return cap < classicCap ? classicCap : cap;
}


/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
Path *Pathfinder::findClosestHierarchicalPath( Bool isHuman, const LocomotorSet& locomotorSet, const Coord3D *from, 
													 const Coord3D *to, Bool crusher)
{
	PathProfile pfProfile( PF_HIER );
	return internal_findHierarchicalPath(isHuman, locomotorSet.getValidSurfaces(), from, to, crusher, TRUE);
}



//-------------------------------------------------------------------------------------------------
/** (G127) The block search asked from the goal's end.  A node is a zone of a block; from the goal's own, back over every
	* crossing the search could have come in by - processHierarchicalCell's tests, without those that only turn a crossing down
	* the second time.  TRUE when the nodes run out and the start's is not among them: no search from the start reaches the goal.
	* FALSE when it is, or when this cannot tell: more than GOAL_POCKET_NODES of them, a block a bridge comes down in, surfaces
	* whose zones are all one. */
//-------------------------------------------------------------------------------------------------
Bool Pathfinder::hierGoalClosedOff( LocomotorSurfaceTypeMask surfaces, Bool crusher, Int startX, Int startY, Int goalX, Int goalY )
{
	enum { GOAL_POCKET_NODES = 400, SEEN_SIZE = 1024, BLOCK = PathfindZoneManager::ZONE_BLOCK_SIZE };
	if( ( surfaces & LOCOMOTORSURFACE_AIR ) || ( ( surfaces & LOCOMOTORSURFACE_GROUND ) && ( surfaces & LOCOMOTORSURFACE_WATER ) &&
			( surfaces & LOCOMOTORSURFACE_CLIFF ) ) )
		return FALSE;
	struct Node { Int bx, by; UnsignedInt zone; };
	Node nodes[ GOAL_POCKET_NODES ];
	Int seen[ SEEN_SIZE ];					// index + 1 into nodes, 0 empty: open addressing, at most 400 of 1024 filled
	for( Int i = 0; i < SEEN_SIZE; ++i )
		seen[ i ] = 0;
	const Int startBX = startX / BLOCK, startBY = startY / BLOCK;
	const UnsignedInt startZone = (UnsignedInt)m_zoneManager.getBlockZone( surfaces, crusher, startX, startY, m_map );
	const UnsignedInt goalZone = (UnsignedInt)m_zoneManager.getBlockZone( surfaces, crusher, goalX, goalY, m_map );
	if( startZone == PathfindZoneManager::UNINITIALIZED_ZONE || goalZone == PathfindZoneManager::UNINITIALIZED_ZONE )
		return FALSE;
	for( Int layer = 0; layer <= LAYER_LAST; ++layer )		// a bridge's own zone ends the search too (the loop below)
		if( !m_layers[ layer ].isUnused() && !m_layers[ layer ].isDestroyed() && (UnsignedInt)m_layers[ layer ].getZone() == goalZone )
			return FALSE;
	Int count = 0;
	nodes[ count ].bx = goalX / BLOCK;
	nodes[ count ].by = goalY / BLOCK;
	nodes[ count ].zone = goalZone;
	if( nodes[ 0 ].bx == startBX && nodes[ 0 ].by == startBY && goalZone == startZone )
		return FALSE;
	seen[ ( ( nodes[ 0 ].bx * 73856093u ) ^ ( nodes[ 0 ].by * 19349663u ) ^ ( goalZone * 83492791u ) ) & ( SEEN_SIZE - 1 ) ] = 1;
	++count;
	static const Int SIDE[ 4 ][ 2 ] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 } };
	for( Int at = 0; at < count; ++at )
	{
		const Node node = nodes[ at ];
		const Int x0 = node.bx * BLOCK, y0 = node.by * BLOCK;
		if( m_zoneManager.interactsWithBridge( x0, y0 ) )
			return FALSE;
		for( Int side = 0; side < 4; ++side )
		{
			for( Int k = 0; k < BLOCK; ++k )
			{
				// b: a cell of this node's zone on the block's side; a: the cell across, which the search would have crossed from
				const Int bx = side == 0 ? x0 : side == 1 ? x0 + BLOCK - 1 : x0 + k;
				const Int by = side == 2 ? y0 : side == 3 ? y0 + BLOCK - 1 : y0 + k;
				const Int ax = bx + SIDE[ side ][ 0 ], ay = by + SIDE[ side ][ 1 ];
				if( bx < m_extent.lo.x || bx > m_extent.hi.x || by < m_extent.lo.y || by > m_extent.hi.y ||
						ax < m_extent.lo.x || ax > m_extent.hi.x || ay < m_extent.lo.y || ay > m_extent.hi.y )
					continue;
				if( (UnsignedInt)m_zoneManager.getBlockZone( surfaces, crusher, bx, by, m_map ) != node.zone )
					continue;
				const zoneStorageType za = m_zoneManager.getBlockZone( LOCOMOTORSURFACE_GROUND, crusher, ax, ay, m_map );
				if( za == PathfindZoneManager::UNINITIALIZED_ZONE || za != m_map[ ax ][ ay ].getZone() )
					continue;
				const zoneStorageType zb = m_zoneManager.getBlockZone( LOCOMOTORSURFACE_GROUND, crusher, bx, by, m_map );
				if( m_zoneManager.getEffectiveZone( LOCOMOTORSURFACE_GROUND, crusher, za ) !=
						m_zoneManager.getEffectiveZone( LOCOMOTORSURFACE_GROUND, crusher, zb ) )
					continue;
				Node from;
				from.bx = ax / BLOCK;
				from.by = ay / BLOCK;
				from.zone = (UnsignedInt)za;
				if( from.bx == startBX && from.by == startBY && from.zone == startZone )
					return FALSE;
				UnsignedInt slot = ( ( from.bx * 73856093u ) ^ ( from.by * 19349663u ) ^ ( from.zone * 83492791u ) ) & ( SEEN_SIZE - 1 );
				Bool already = FALSE;
				while( seen[ slot ] != 0 )
				{
					const Node &was = nodes[ seen[ slot ] - 1 ];
					if( was.bx == from.bx && was.by == from.by && was.zone == from.zone )
					{
						already = TRUE;
						break;
					}
					slot = ( slot + 1 ) & ( SEEN_SIZE - 1 );
				}
				if( already )
					continue;
				if( count >= GOAL_POCKET_NODES )
					return FALSE;
				nodes[ count ] = from;
				seen[ slot ] = ++count;
			}
		}
	}
	return TRUE;
}

/**
 * Find a short, valid path between given locations.
 * Uses A* algorithm.
 */
Path *Pathfinder::internal_findHierarchicalPath( Bool isHuman, const LocomotorSurfaceTypeMask unitSurfaces, const Coord3D *from,
													 const Coord3D *rawTo, Bool crusher, Bool closestOK, Int cellCap)
{
	//CRCDEBUG_LOG(("Pathfinder::findGroundPath()\n"));
#if defined _DEBUG || defined _INTERNAL
	Int startTimeMS = Clock_Milliseconds_Coarse();
#endif
	settleSuspendedSearch();
	beginFlowSearch(NULL);		// "is there a way at all" must not be talked out of it by traffic
	m_lastHierCount = 0;				// (G85) diagnostics: refused until the search gets going
	m_lastHierResult = HIER_REFUSED;
	for (Int k = 0; k < 6; ++k)	// (G115k) diagnostics
		t_hierCross[ k ] = 0;
	m_lastHierClosest = -1.0f;			// (G106) diagnostics
	Bool hierCapped = FALSE;

	if (rawTo->x == 0.0f && rawTo->y == 0.0f) {
		DEBUG_LOG(("Attempting pathfind to 0,0, generally a bug.\n"));
		return NULL;
	}
	DEBUG_ASSERTCRASH(m_openList==NULL && m_closedList == NULL, ("Dangling lists."));
	if (m_isMapReady == false) {
		return NULL;
	}

	Coord3D adjustTo = *rawTo;
	Coord3D *to = &adjustTo;
	Coord3D corner;
	Coord3D clipFrom = *wayBegins( unitSurfaces, TheTerrainLogic->getLayerForDestination(from), from, &corner );		// (G310)
	clip(&clipFrom, &adjustTo);

	m_isTunneling = false;

	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	
	ICoord2D cell;
	worldToCell( to, &cell );

	// determine goal cell
	PathfindCell *goalCell = getCell( destinationLayer, cell.x, cell.y );
	if (goalCell == NULL) {
		return NULL;
	}
	if (!goalCell->allocateInfo(cell)) {
		return NULL;
	}

	// determine start cell
	ICoord2D startCellNdx;
	PathfindLayerEnum layer = TheTerrainLogic->getLayerForDestination(from);
	PathfindCell *parentCell = getClippedCell( layer,&clipFrom );
	if (parentCell == NULL) {
		return NULL;
	}
	if (parentCell!=goalCell) {
		worldToCell(&clipFrom, &startCellNdx);
		if (!parentCell->allocateInfo(startCellNdx)) {
			goalCell->releaseInfo();
			return NULL;
		}
	}

	Int zone1, zone2;
	// m_isCrusher = false;
	zone1 = m_zoneManager.getEffectiveZone(unitSurfaces, false, parentCell->getZone()); 
	zone2 =  m_zoneManager.getEffectiveZone(unitSurfaces, false, goalCell->getZone());

	if ( zone1 != zone2) {
		goalCell->releaseInfo();
		parentCell->releaseInfo();
		return NULL;
	}

	/* (G310) Who goes down walls but up none is led over the ground, by the ramps, as every other vehicle, and the walls it may go down
		 are crossings of their own, each in its one direction (processWallCrossings).  The zones that join ground and cliffs, by which
		 EA's combat bikes are led, know no direction: a wall's foot and its top are the same to them. */
	const Bool downWalls = ( unitSurfaces & LOCOMOTORSURFACE_NO_WALL_UP ) != 0;
	const LocomotorSurfaceTypeMask locomotorSurface = downWalls
		? ( unitSurfaces & ~( LOCOMOTORSURFACE_CLIFF | LOCOMOTORSURFACE_NO_WALL_UP ) ) : unitSurfaces;

	parentCell->startPathfind(goalCell);

	// "closed" list is initially empty
	m_closedList = NULL;

	Int cellCount = 0;

	zoneStorageType goalBlockZone;
	ICoord2D goalBlockNdx;
	if (goalCell->getLayer()==LAYER_GROUND) {
		goalBlockZone = m_zoneManager.getBlockZone(locomotorSurface,
			crusher, goalCell->getXIndex(), goalCell->getYIndex(), m_map);
		
		goalBlockNdx.x = goalCell->getXIndex()/PathfindZoneManager::ZONE_BLOCK_SIZE;
		goalBlockNdx.y = goalCell->getYIndex()/PathfindZoneManager::ZONE_BLOCK_SIZE;
	}	else {
		goalBlockZone = goalCell->getZone();
		goalBlockNdx.x = -1;
		goalBlockNdx.y = -1;
	}

	if (parentCell->getLayer()==LAYER_GROUND) {
		// initialize "open" list to contain start cell
		m_openList = parentCell;
		PathfindCell::setOpenListSeed( parentCell );
	}	else {
		m_openList = parentCell;
		PathfindCell::setOpenListSeed( parentCell );
		PathfindLayerEnum layer = parentCell->getLayer();
		// We're starting on a bridge, so link to land at the bridge end points.
		ICoord2D ndx;
		ICoord2D toNdx;
		m_layers[layer].getStartCellIndex(&ndx);
		m_layers[layer].getEndCellIndex(&toNdx);
 		PathfindCell *cell = getCell(LAYER_GROUND, toNdx.x, toNdx.y);
		PathfindCell *startCell = getCell(LAYER_GROUND, ndx.x, ndx.y);
		if (cell && startCell) {
			// Close parent cell;
			m_openList = parentCell->removeFromOpenList(m_openList);
			m_closedList = parentCell->putOnClosedList(m_closedList);
			if (!startCell->allocateInfo(ndx)) {
				// out of cell infos - anything already linked into the lists has to come off
				// them before the start and goal cells hand their own records back
				cleanOpenAndClosedLists();
				parentCell->releaseInfo();
				goalCell->releaseInfo();
				return NULL;
			}
			startCell->setParentCellHierarchical(parentCell);
			cellCount++;
			Int curCost = startCell->costToHierGoal(parentCell);
			Int remCost = startCell->costToHierGoal(goalCell);
			startCell->setCostSoFar(curCost);
			startCell->setTotalCost(remCost);
			startCell->setParentCellHierarchical(parentCell);
			// insert newCell in open list such that open list is sorted, smallest total path cost first
			m_openList = startCell->putOnSortedOpenList( m_openList );

			cellCount++;
			if (!cell->allocateInfo(toNdx)) {
				// out of cell infos - anything already linked into the lists has to come off
				// them before the start and goal cells hand their own records back
				cleanOpenAndClosedLists();
				parentCell->releaseInfo();
				goalCell->releaseInfo();
				return NULL;
			}
			curCost = cell->costToHierGoal(parentCell);
			remCost = cell->costToHierGoal(goalCell);
			cell->setCostSoFar(curCost);
			cell->setTotalCost(remCost);
			cell->setParentCellHierarchical(parentCell);
			// insert newCell in open list such that open list is sorted, smallest total path cost first
			m_openList = cell->putOnSortedOpenList( m_openList );
		}
	}

	PathfindCell *closestCell = NULL;
	Real closestDistSqr = sqr(HUGE_DIST);
	/* (G115r, rules generation 29) EA's side scans step from a side's middle outwards ZONE_BLOCK_SIZE times, the last step
		 one past the far edge: every block's first row on its left and right sides and first column on its top and bottom
		 never offered a crossing.  A goal in a block's corner cell beside a building or a cliff - a rally point on round
		 numbers, (15400,4900) - had its only way in there: the search went over every block of the map, 16,000 of them,
		 16 ms on a helper, and gave up within five cells of it, some 17 times in a 20-minute match.  Now the last step is
		 that row or column, and it is tried even when the side's scan stopped at a cell it had been through.  A crossing
		 into a zone the side already crossed into is still turned down, so only a way found nowhere else on the side is
		 new. */
	const Bool cornerScan = TheGameLogic != NULL && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G115R;
	// (G115x, rules generation 30) a side's scan passes over nothing for being the zone's own cell (see below)
	// (G116a) withdrawn after its one match (a dozer trap): only a match recorded under rules generation 30 plays it
	const Bool ownCellScan = TheGameLogic != NULL && TheGameLogic->getRulesGeneration() == RULES_GENERATION_G115X;
	/* (G124, rules generation 37) the unit's own cell: the search starts there and entered its zone by no side, so the side
		 scans of its block cross from it as from any other cell of the side and go on past it.  EA's scans stopped at it as at
		 a zone's entry cell, and a unit standing in the middle of its block's side never crossed that side at all. */
	PathfindCell *const rootScanCell = ( TheGameLogic != NULL && TheGameLogic->getRulesGeneration() >= RULES_GENERATION_G124 &&
		parentCell->getLayer() == LAYER_GROUND ) ? parentCell : NULL;

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	/* (G127) exact, no rules change: a goal shut in - a clear cell in a cliff's face, a pocket between buildings - has no
		 crossing that leads to it, and the search went over every block it could reach, to its cap: 16,000 crossings, 14 ms, for
		 the answer it had to give.  Past HIER_ASK_GOAL_AT crossings it asks once from the goal's end (hierGoalClosedOff), and a
		 goal shut in ends it there, with the same answer. */
	enum { HIER_ASK_GOAL_AT = 1000 };
	const Bool mayAskGoal = !closestOK && parentCell->getLayer() == LAYER_GROUND && goalCell->getLayer() == LAYER_GROUND;
	const Int hierStartX = parentCell->getXIndex(), hierStartY = parentCell->getYIndex();
	Bool askedGoal = FALSE;

	while( m_openList != NULL )
	{
		if (cellCap > 0 && cellCount > cellCap) {
			hierCapped = TRUE;
			break;	// the lists come off in the failure path below, open list and all
		}
		if( mayAskGoal && !askedGoal && cellCount > HIER_ASK_GOAL_AT )
		{
			askedGoal = TRUE;
			if( hierGoalClosedOff( locomotorSurface, crusher, hierStartX, hierStartY, goalCell->getXIndex(), goalCell->getYIndex() ) )
			{
				if( !downWalls )
					break;		// (G127) as when the open list runs out
				// (G310) shut in on the ground, but a wall may lead down there: a little further, and no more
				if( cellCap <= 0 || cellCap > cellCount + HIER_ASK_GOAL_AT )
					cellCap = cellCount + HIER_ASK_GOAL_AT;
			}
		}
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = m_openList;
		m_openList = parentCell->removeFromOpenList(m_openList);

		zoneStorageType parentZone;
		if (parentCell->getLayer()==LAYER_GROUND) {
			parentZone = m_zoneManager.getBlockZone(locomotorSurface,
				crusher, parentCell->getXIndex(), parentCell->getYIndex(), m_map);
		}	else {
			parentZone = parentCell->getZone();
		}

		Bool reachedGoal = false;
		
		Int blockX = parentCell->getXIndex()/PathfindZoneManager::ZONE_BLOCK_SIZE;
		Int blockY = parentCell->getYIndex()/PathfindZoneManager::ZONE_BLOCK_SIZE;
		if (downWalls && goalBlockNdx.x != -1 && parentCell->getLayer()==LAYER_GROUND) {
			// (G310) in the goal's block, over its ground or straight down to it
			if (blockX==goalBlockNdx.x && blockY == goalBlockNdx.y)
				reachedGoal = (parentZone == goalBlockZone && parentCell->getType() != PathfindCell::CELL_CLIFF) ||
					straightWay(parentCell->getXIndex(), parentCell->getYIndex(), goalCell->getXIndex(), goalCell->getYIndex(), unitSurfaces, crusher);
		} else if (parentZone == goalBlockZone) {
			if (goalBlockNdx.x == -1 || (blockX==goalBlockNdx.x && blockY == goalBlockNdx.y)) {
				reachedGoal = true;
			} else {
				DEBUG_LOG(("Hmm, got match before correct cell."));
			}
		}

		ICoord2D zoneBlockExtent;
		m_zoneManager.getExtent(zoneBlockExtent);
		
		if (!reachedGoal && m_zoneManager.interactsWithBridge(parentCell->getXIndex(), parentCell->getYIndex())) {
			Int i;
			for (i=0; i<=LAYER_LAST; i++) {
				if (m_layers[i].isUnused() || m_layers[i].isDestroyed()) {
					continue;
				}
				ICoord2D ndx;
				ICoord2D toNdx;
				m_layers[i].getStartCellIndex(&ndx);
				m_layers[i].getEndCellIndex(&toNdx);
				if (ndx.x/PathfindZoneManager::ZONE_BLOCK_SIZE != blockX ||
						ndx.y/PathfindZoneManager::ZONE_BLOCK_SIZE != blockY) {
					m_layers[i].getStartCellIndex(&toNdx);
					m_layers[i].getEndCellIndex(&ndx);
				}
				if (ndx.x<0 || ndx.y<0) continue;
				if (toNdx.x<0 || toNdx.y<0) continue;
				if (ndx.x/PathfindZoneManager::ZONE_BLOCK_SIZE == blockX &&
						ndx.y/PathfindZoneManager::ZONE_BLOCK_SIZE == blockY) {
					// Bridge connects to this block.
					Int bridgeZone = m_zoneManager.getBlockZone(locomotorSurface, crusher, ndx.x, ndx.y, m_map);
					if (bridgeZone != parentZone) {
						continue;
					}
					// We have a winner.
					if (m_layers[i].getZone() == goalBlockZone) {
						reachedGoal = true;
						break;
					}
 					PathfindCell *cell = getCell(LAYER_GROUND, toNdx.x, toNdx.y);
					if (cell==NULL) continue;
					if (cell->hasInfo() && (cell->getClosed() || cell->getOpen())) {
						continue;
					}
					PathfindCell *startCell = getCell(LAYER_GROUND, ndx.x, ndx.y); 
					if (startCell==NULL) continue;
					if (startCell != parentCell) {
						if (!startCell->allocateInfo(ndx)) {
							cleanOpenAndClosedLists();
							parentCell->releaseInfo();
							goalCell->releaseInfo();
							return NULL;
						}
						startCell->setParentCellHierarchical(parentCell);
						if (!startCell->getClosed() && !startCell->getOpen()) {
							m_closedList = startCell->putOnClosedList(m_closedList);
						}
					}
					if (!cell->allocateInfo(toNdx)) {
						cleanOpenAndClosedLists();
						parentCell->releaseInfo();
						goalCell->releaseInfo();
						return NULL;
					}
					cell->setParentCellHierarchical(startCell);

					cellCount++;
					Int curCost = cell->costToHierGoal(startCell);
					Int remCost = cell->costToHierGoal(goalCell);

					cell->setCostSoFar(startCell->getCostSoFar() + curCost);
					cell->setTotalCost(cell->getCostSoFar()+remCost);
					cell->setParentCellHierarchical(startCell);
					// insert newCell in open list such that open list is sorted, smallest total path cost first
					m_openList = cell->putOnSortedOpenList( m_openList );

				}
			}
		}

		if (reachedGoal)
		{
			if (parentCell != goalCell) {
				goalCell->setParentCellHierarchical(parentCell);
			}
			// success - found a path to the goal	 

			m_isTunneling = false;
			m_lastHierCount = cellCount;		// (G85) diagnostics
			m_lastHierResult = HIER_FOUND;
			m_lastHierClosest = 0.0f;				// (G106) diagnostics
			// construct and return path
			Path *path =  buildHierachicalPath( from, goalCell );
#if defined _DEBUG || defined _INTERNAL
			Bool show = TheGlobalData->m_debugAI==AI_DEBUG_PATHS;
			show |= (TheGlobalData->m_debugAI==AI_DEBUG_GROUND_PATHS);
			if (show)	{
				debugShowSearch(true);
#if 0 // Show hierarchical blocks (big blue ones.)
				Int i, j;
				ICoord2D extent;
				m_zoneManager.getExtent(extent);
				for (i=0; i<extent.x; i++) {
					for (j=0; j<extent.y; j++) {
						extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 						RGBColor color;
						color.blue = 1;
						color.red = color.green = 0;
						Coord3D pos;
						pos.x = ((i+0.5f)*PathfindZoneManager::ZONE_BLOCK_SIZE)*PATHFIND_CELL_SIZE_F ;
						pos.y = ((j+0.5f)*PathfindZoneManager::ZONE_BLOCK_SIZE)*PATHFIND_CELL_SIZE_F ;
						pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
						if (m_zoneManager.isPassable(i*PathfindZoneManager::ZONE_BLOCK_SIZE, j*PathfindZoneManager::ZONE_BLOCK_SIZE)) {
							addIcon(&pos, 5*PATHFIND_CELL_SIZE_F, 300, color);
						}
					}
				}
#endif
			}
#endif
			cleanOpenAndClosedLists();
			parentCell->releaseInfo();
			goalCell->releaseInfo();
			return path;
		}	

#if defined _DEBUG || defined _INTERNAL
#if 0 
		Bool show = TheGlobalData->m_debugAI==AI_DEBUG_PATHS;
		show |= (TheGlobalData->m_debugAI==AI_DEBUG_GROUND_PATHS);
		if (show)	{
			extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 			RGBColor color;
			color.blue = 1;
			color.red = 1;
			color.green = 0;
			Coord3D pos;
			pos.x = ((blockX+0.5f)*PathfindZoneManager::ZONE_BLOCK_SIZE)*PATHFIND_CELL_SIZE_F ;
			pos.y = ((blockY+0.5f)*PathfindZoneManager::ZONE_BLOCK_SIZE)*PATHFIND_CELL_SIZE_F ;
			pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
			addIcon(&pos, 5*PATHFIND_CELL_SIZE_F, 300, color);
		}
#endif
#endif
		Real dx = IABS(goalCell->getXIndex()-parentCell->getXIndex());
		Real dy = IABS(goalCell->getYIndex()-parentCell->getYIndex());
		Real distSqr = dx*dx+dy*dy;
		if (distSqr < closestDistSqr) {
			closestCell = parentCell;
			closestDistSqr = distSqr;
		}

		// put parent cell onto closed list - its evaluation is finished
		m_closedList = parentCell->putOnClosedList( m_closedList );

		if (downWalls && parentCell->getLayer()==LAYER_GROUND && parentCell->getType()==PathfindCell::CELL_CLIFF) {
			// (G310) in a wall: the scans below would take all of its cells for level ground
			processWallCrossings(parentCell, goalCell, parentZone, unitSurfaces, isHuman, crusher, cellCount);
			continue;
		}

		Int i;
		zoneStorageType examinedZones[PathfindZoneManager::ZONE_BLOCK_SIZE];
		Int numExZones = 0;
		// Left side.
		if (blockX>0) {
			for (i=1; i<=PathfindZoneManager::ZONE_BLOCK_SIZE; i++) {
			ICoord2D scanCell;
				scanCell.x = blockX*PathfindZoneManager::ZONE_BLOCK_SIZE;
				scanCell.y = (blockY*PathfindZoneManager::ZONE_BLOCK_SIZE);
				scanCell.y += PathfindZoneManager::ZONE_BLOCK_SIZE/2;
				Int offset = i>>1;
				if (i&1) offset = -offset;
				// (G115r, rules generation 29) EA's last step lands one past the block's far edge, in the next block,
				// where nothing is ever its zone: it is the side's first row or column instead, which no step reached
				if (cornerScan && offset == PathfindZoneManager::ZONE_BLOCK_SIZE/2)
					offset = -offset;
				scanCell.y += offset;	
				ICoord2D delta;
				delta.x = -1; // left side moves -1.
				delta.y = 0;
				PathfindCell *cell = getCell(LAYER_GROUND, scanCell.x, scanCell.y);
				if (cell==NULL) continue;
				if (cell->hasInfo() && (cell->getClosed() || cell->getOpen())) {
					if (parentZone == m_zoneManager.getBlockZone(locomotorSurface,
						crusher, scanCell.x, scanCell.y, m_map)) { 
						// (G115x, rules generation 30) the zone's own cell - the one the search entered it by, closed just
						// above - crosses before the scan stops at it: nothing has crossed from it yet, and a zone entered
						// at a cell of this side (a one-cell zone in a block's corner) has no other cell here to cross from
						// (G124, rules generation 37) the unit's own cell crosses as any cell of the side does, and the scan goes on
						if (cell == rootScanCell && cell == parentCell) {
							if (!(isHuman &&
									(scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
									 scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y)))
								processHierarchicalCell(scanCell, delta, parentCell, 
									goalCell, parentZone, examinedZones, numExZones, crusher, cellCount, TRUE);
							continue;
						}
						if (ownCellScan && cell == parentCell && !(isHuman &&
								(scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
								 scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y))) {
							processHierarchicalCell(scanCell, delta, parentCell, 
								goalCell, parentZone, examinedZones, numExZones, crusher, cellCount);
						}
						// (G115r, rules generation 29) the side's scan stops here as EA's did, but for its first row or
						// column, still to come (the last step): a crossing found nowhere else on the side may be there
						if (cornerScan && i < PathfindZoneManager::ZONE_BLOCK_SIZE) {
							i = PathfindZoneManager::ZONE_BLOCK_SIZE - 1;
							continue;
						}
						break;
					}
				}
				if (isHuman) {
					if (scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
							scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y) {
						continue;
					}
				}
				processHierarchicalCell(scanCell, delta, parentCell, 
					goalCell, parentZone, examinedZones, numExZones, crusher, cellCount);
			}
		}
		// Right side.
		if (blockX<zoneBlockExtent.x-1) {
			numExZones = 0;
			for (i=1; i<=PathfindZoneManager::ZONE_BLOCK_SIZE; i++) {
			ICoord2D scanCell;
				scanCell.x = blockX*PathfindZoneManager::ZONE_BLOCK_SIZE;
				scanCell.x += PathfindZoneManager::ZONE_BLOCK_SIZE-1;
				scanCell.y = (blockY*PathfindZoneManager::ZONE_BLOCK_SIZE);
				scanCell.y += PathfindZoneManager::ZONE_BLOCK_SIZE/2;
				Int offset = i>>1;
				if (i&1) offset = -offset;
				// (G115r, rules generation 29) EA's last step lands one past the block's far edge, in the next block,
				// where nothing is ever its zone: it is the side's first row or column instead, which no step reached
				if (cornerScan && offset == PathfindZoneManager::ZONE_BLOCK_SIZE/2)
					offset = -offset;
				scanCell.y += offset;	
				ICoord2D delta;
				delta.x = 1; // right side moves +1.
				delta.y = 0;
				PathfindCell *cell = getCell(LAYER_GROUND, scanCell.x, scanCell.y);
				if (cell==NULL) continue;
				if (cell->hasInfo() && (cell->getClosed() || cell->getOpen())) {
					if (parentZone == m_zoneManager.getBlockZone(locomotorSurface,
						crusher, scanCell.x, scanCell.y, m_map)) { 
						// (G115x, rules generation 30) the zone's own cell - the one the search entered it by, closed just
						// above - crosses before the scan stops at it: nothing has crossed from it yet, and a zone entered
						// at a cell of this side (a one-cell zone in a block's corner) has no other cell here to cross from
						// (G124, rules generation 37) the unit's own cell crosses as any cell of the side does, and the scan goes on
						if (cell == rootScanCell && cell == parentCell) {
							if (!(isHuman &&
									(scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
									 scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y)))
								processHierarchicalCell(scanCell, delta, parentCell, 
									goalCell, parentZone, examinedZones, numExZones, crusher, cellCount, TRUE);
							continue;
						}
						if (ownCellScan && cell == parentCell && !(isHuman &&
								(scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
								 scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y))) {
							processHierarchicalCell(scanCell, delta, parentCell, 
								goalCell, parentZone, examinedZones, numExZones, crusher, cellCount);
						}
						// (G115r, rules generation 29) the side's scan stops here as EA's did, but for its first row or
						// column, still to come (the last step): a crossing found nowhere else on the side may be there
						if (cornerScan && i < PathfindZoneManager::ZONE_BLOCK_SIZE) {
							i = PathfindZoneManager::ZONE_BLOCK_SIZE - 1;
							continue;
						}
						break;
					}
				}
				if (isHuman) {
					if (scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
							scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y) {
						continue;
					}
				}
				processHierarchicalCell(scanCell, delta, parentCell, 
					goalCell, parentZone, examinedZones, numExZones, crusher, cellCount);
			}
		}
		// Top side.
		if (blockY>0) {
			numExZones = 0;
			for (i=1; i<=PathfindZoneManager::ZONE_BLOCK_SIZE; i++) {
			ICoord2D scanCell;
				scanCell.y = blockY*PathfindZoneManager::ZONE_BLOCK_SIZE;
				scanCell.x = (blockX*PathfindZoneManager::ZONE_BLOCK_SIZE);
				scanCell.x += PathfindZoneManager::ZONE_BLOCK_SIZE/2;
				Int offset = i>>1;
				if (i&1) offset = -offset;
				// (G115r, rules generation 29) EA's last step lands one past the block's far edge, in the next block,
				// where nothing is ever its zone: it is the side's first row or column instead, which no step reached
				if (cornerScan && offset == PathfindZoneManager::ZONE_BLOCK_SIZE/2)
					offset = -offset;
				scanCell.x += offset;	
				ICoord2D delta;
				delta.x = 0; 
				delta.y = -1;	// Top side moves -1.
				PathfindCell *cell = getCell(LAYER_GROUND, scanCell.x, scanCell.y);
				if (cell==NULL) continue;
				if (cell->hasInfo() && (cell->getClosed() || cell->getOpen())) {
					if (parentZone == m_zoneManager.getBlockZone(locomotorSurface,
						crusher, scanCell.x, scanCell.y, m_map)) { 
						// (G115x, rules generation 30) the zone's own cell - the one the search entered it by, closed just
						// above - crosses before the scan stops at it: nothing has crossed from it yet, and a zone entered
						// at a cell of this side (a one-cell zone in a block's corner) has no other cell here to cross from
						// (G124, rules generation 37) the unit's own cell crosses as any cell of the side does, and the scan goes on
						if (cell == rootScanCell && cell == parentCell) {
							if (!(isHuman &&
									(scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
									 scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y)))
								processHierarchicalCell(scanCell, delta, parentCell, 
									goalCell, parentZone, examinedZones, numExZones, crusher, cellCount, TRUE);
							continue;
						}
						if (ownCellScan && cell == parentCell && !(isHuman &&
								(scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
								 scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y))) {
							processHierarchicalCell(scanCell, delta, parentCell, 
								goalCell, parentZone, examinedZones, numExZones, crusher, cellCount);
						}
						// (G115r, rules generation 29) the side's scan stops here as EA's did, but for its first row or
						// column, still to come (the last step): a crossing found nowhere else on the side may be there
						if (cornerScan && i < PathfindZoneManager::ZONE_BLOCK_SIZE) {
							i = PathfindZoneManager::ZONE_BLOCK_SIZE - 1;
							continue;
						}
						break;
					}
				}
				if (isHuman) {
					if (scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
							scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y) {
						continue;
					}
				}
				processHierarchicalCell(scanCell, delta, parentCell, 
					goalCell, parentZone, examinedZones, numExZones, crusher, cellCount);
			}
		}
		// Bottom side.
		if (blockY<zoneBlockExtent.y-1) {
			numExZones = 0;
			for (i=1; i<=PathfindZoneManager::ZONE_BLOCK_SIZE; i++) {
			ICoord2D scanCell;
				scanCell.y = blockY*PathfindZoneManager::ZONE_BLOCK_SIZE;
				scanCell.y += PathfindZoneManager::ZONE_BLOCK_SIZE-1;
				scanCell.x = (blockX*PathfindZoneManager::ZONE_BLOCK_SIZE);
				scanCell.x += PathfindZoneManager::ZONE_BLOCK_SIZE/2;
				Int offset = i>>1;
				if (i&1) offset = -offset;
				// (G115r, rules generation 29) EA's last step lands one past the block's far edge, in the next block,
				// where nothing is ever its zone: it is the side's first row or column instead, which no step reached
				if (cornerScan && offset == PathfindZoneManager::ZONE_BLOCK_SIZE/2)
					offset = -offset;
				scanCell.x += offset;	
				ICoord2D delta;
				delta.x = 0; 
				delta.y = 1; // Top side moves +1.
				PathfindCell *cell = getCell(LAYER_GROUND, scanCell.x, scanCell.y);
				if (cell==NULL) continue;
				if (cell->hasInfo() && (cell->getClosed() || cell->getOpen())) {
					if (parentZone == m_zoneManager.getBlockZone(locomotorSurface,
						crusher, scanCell.x, scanCell.y, m_map)) { 
						// (G115x, rules generation 30) the zone's own cell - the one the search entered it by, closed just
						// above - crosses before the scan stops at it: nothing has crossed from it yet, and a zone entered
						// at a cell of this side (a one-cell zone in a block's corner) has no other cell here to cross from
						// (G124, rules generation 37) the unit's own cell crosses as any cell of the side does, and the scan goes on
						if (cell == rootScanCell && cell == parentCell) {
							if (!(isHuman &&
									(scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
									 scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y)))
								processHierarchicalCell(scanCell, delta, parentCell, 
									goalCell, parentZone, examinedZones, numExZones, crusher, cellCount, TRUE);
							continue;
						}
						if (ownCellScan && cell == parentCell && !(isHuman &&
								(scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
								 scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y))) {
							processHierarchicalCell(scanCell, delta, parentCell, 
								goalCell, parentZone, examinedZones, numExZones, crusher, cellCount);
						}
						// (G115r, rules generation 29) the side's scan stops here as EA's did, but for its first row or
						// column, still to come (the last step): a crossing found nowhere else on the side may be there
						if (cornerScan && i < PathfindZoneManager::ZONE_BLOCK_SIZE) {
							i = PathfindZoneManager::ZONE_BLOCK_SIZE - 1;
							continue;
						}
						break;
					}
				}
				if (isHuman) {
					if (scanCell.x < m_logicalExtent.lo.x || scanCell.x > m_logicalExtent.hi.x ||
							scanCell.y < m_logicalExtent.lo.y || scanCell.y > m_logicalExtent.hi.y) {
						continue;
					}
				}
				processHierarchicalCell(scanCell, delta, parentCell, 
					goalCell, parentZone, examinedZones, numExZones, crusher, cellCount);
			}
		}
		if (downWalls && parentCell->getLayer()==LAYER_GROUND)		// (G310)
			processWallCrossings(parentCell, goalCell, parentZone, unitSurfaces, isHuman, crusher, cellCount);
	}

	m_lastHierCount = cellCount;		// (G85) diagnostics
	m_lastHierResult = hierCapped ? HIER_CAPPED : HIER_EXHAUSTED;
	m_lastHierClosest = closestCell ? sqrtf( closestDistSqr ) : -1.0f;		// (G106) diagnostics: cells from the goal
	if (closestOK && closestCell) {
		m_isTunneling = false;
		m_lastHierResult = HIER_CLOSEST;
		// construct and return path
		Path *path =  buildHierachicalPath( from, closestCell );
#if defined _DEBUG || defined _INTERNAL
#if 0
		if (TheGlobalData->m_debugAI)
		{
			debugShowSearch(true);
			Int i, j;
			ICoord2D extent;
			m_zoneManager.getExtent(extent);
			for (i=0; i<extent.x; i++) {
				for (j=0; j<extent.y; j++) {
					extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 					RGBColor color;
					color.blue = 1;
					color.red = color.green = 0;
					Coord3D pos;
					pos.x = ((i+0.5f)*PathfindZoneManager::ZONE_BLOCK_SIZE)*PATHFIND_CELL_SIZE_F ;
					pos.y = ((j+0.5f)*PathfindZoneManager::ZONE_BLOCK_SIZE)*PATHFIND_CELL_SIZE_F ;
					pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
					if (m_zoneManager.isPassable(i*PathfindZoneManager::ZONE_BLOCK_SIZE, j*PathfindZoneManager::ZONE_BLOCK_SIZE)) {
						addIcon(&pos, 5*PATHFIND_CELL_SIZE_F, 300, color);
					}
				}
			}
		}
#endif
#endif
		cleanOpenAndClosedLists();
		parentCell->releaseInfo();
		goalCell->releaseInfo();
		return path;
	}

	// failure - goal cannot be reached
#if defined _DEBUG || defined _INTERNAL
	if (TheGlobalData->m_debugAI)
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		addIcon(NULL, 0, 0, color);
		debugShowSearch(false);
		Coord3D pos;
		pos = *from;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);
		pos = *to;
		pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
		addIcon(&pos, 3*PATHFIND_CELL_SIZE_F, 600, color);	
		Real dx, dy;
		dx = from->x - to->x;
		dy = from->y - to->y;

		Int count = sqrt(dx*dx+dy*dy)/(PATHFIND_CELL_SIZE_F/2);
		if (count<2) count = 2;
		Int i;
		color.green = 0;
		for (i=1; i<count; i++) {
			pos.x = from->x + (to->x-from->x)*i/count;
			pos.y = from->y + (to->y-from->y)*i/count;
			pos.z = TheTerrainLogic->getGroundHeight( pos.x, pos.y ) + 0.5f;
			addIcon(&pos, PATHFIND_CELL_SIZE_F/2, 60, color);

		}
	}	

	DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
	DEBUG_LOG(("FindHierarchicalPath failed from (%f,%f) to (%f,%f)\n", from->x, from->y, to->x, to->y));
	DEBUG_LOG(("time %f\n", (Clock_Milliseconds_Coarse()-startTimeMS)/1000.0f));
#endif
#ifdef DUMP_PERF_STATS
	TheGameLogic->incrementOverallFailedPathfinds();
#endif
	// (G115q) diagnostics: a capped search on a helper draws its goal's neighbourhood for the logic thread's line
	if( hierCapped && t_hierGrid != NULL && goalCell->getLayer() == LAYER_GROUND )
	{
		const Int SIDE = HIER_GRID_SIDE;
		const Int x0 = ( goalCell->getXIndex() / PathfindZoneManager::ZONE_BLOCK_SIZE - 1 ) * PathfindZoneManager::ZONE_BLOCK_SIZE;
		const Int y0 = ( goalCell->getYIndex() / PathfindZoneManager::ZONE_BLOCK_SIZE - 1 ) * PathfindZoneManager::ZONE_BLOCK_SIZE;
		char *out = t_hierGrid;
		for( Int row = 0; row < SIDE; ++row )
		{
			const Int y = y0 + row;
			for( Int col = 0; col < SIDE; ++col )
			{
				const Int x = x0 + col;
				char zoneChar = ' ', seenChar = ' ', typeChar = ' ';
				if( x >= m_extent.lo.x && x <= m_extent.hi.x && y >= m_extent.lo.y && y <= m_extent.hi.y )
				{
					const PathfindCell *c = getCell( LAYER_GROUND, x, y );
					zoneChar = hierGridLetter( (UnsignedInt)m_zoneManager.getBlockZone( locomotorSurface, crusher, x, y, m_map ) );
					seenChar = ( c != NULL && c->hasInfo() && ( c->getOpen() || c->getClosed() ) ) ? '+' : '.';
					if( c == goalCell )
						seenChar = 'G';
					static const char types[] = " wcr#bx";
					const Int t = c != NULL ? (Int)c->getType() : 6;
					typeChar = ( t >= 0 && t <= 6 ) ? types[ t ] : '?';
				}
				*out++ = zoneChar;
				*out++ = seenChar;
				*out++ = typeChar;
			}
			*out++ = '|';
		}
		*out = 0;
	}
	m_isTunneling = false;
	cleanOpenAndClosedLists();
	parentCell->releaseInfo();
	goalCell->releaseInfo();
	return NULL;
}


/**
 * Does any broken bridge join from and to?  
 * True means that if bridge BridgeID is repaired, there is a land path from to to..
 */
Bool Pathfinder::findBrokenBridge(const LocomotorSet& locoSet, 
																	const Coord3D *from, const Coord3D *to, ObjectID *bridgeID) 
{
	// See if terrain or building is blocking the destination.
	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	PathfindLayerEnum fromLayer = TheTerrainLogic->getLayerForDestination(from);

	Int zone1, zone2;
	*bridgeID = INVALID_ID;

	PathfindCell *parentCell = getClippedCell(fromLayer, from);
	PathfindCell *goalCell = getClippedCell(destinationLayer, to);
	zone1 = m_zoneManager.getEffectiveZone(locoSet.getValidSurfaces(), false, parentCell->getZone()); 
	zone2 =  m_zoneManager.getEffectiveZone(locoSet.getValidSurfaces(), false, goalCell->getZone());
	zone1 = m_zoneManager.getEffectiveTerrainZone(zone1);
	zone2 = m_zoneManager.getEffectiveTerrainZone(zone2);
	zone1 = m_zoneManager.getEffectiveZone(locoSet.getValidSurfaces(), false, zone1); 
	zone2 =  m_zoneManager.getEffectiveZone(locoSet.getValidSurfaces(), false, zone2);

	// If the terrain is connected using this locomotor set, we can path somehow.
	if (zone1 == zone2) {
		// There is not terrain blocking the from & to.
		return false;
	}

	// Check broken bridges.
	Int i;
	for (i=0; i<=LAYER_LAST; i++) {
		if (m_layers[i].isDestroyed()) {
			if (m_layers[i].connectsZones(&m_zoneManager, locoSet, zone1, zone2)) {
				*bridgeID = m_layers[i].getBridgeID();
				return true;
			}
		}
	}
	return false;
}

/**
 * (G107) The open ground cell nearest *spot, out to maxCells cells, in the terrain zone of the base at from: the nearest
 * ring of cells round *spot that has one, and in it the nearest, the lower row and then the lower column first.  The base's
 * zone is that of the open cell nearest from that has one: from, a start spot, lies under the command centre, and a
 * building's cells have no zone (UNINITIALIZED_ZONE) until the zones are worked out again - on a match's first frame all
 * the bases' are like that.  Terrain zones see through structures, as clientSafeQuickDoesPathExist's do, so a base's own
 * buildings do not cut it off.  A computer player's local-fight post stands there, so its ground guards never walk to a
 * cliff, a hole or lava they cannot reach.  Reads the map only.
 */
Bool Pathfinder::findOpenGroundNear( const Coord3D *from, Coord3D *spot, Int maxCells )
{
	if (m_map == NULL || from == NULL || spot == NULL)
		return FALSE;

	// the playable map, from the terrain as setLogicalExtentFromTerrain works it out: m_logicalExtent is set only once the
	// path queue has run, and a computer player asks on the match's first frame
	Region3D terrainExtent;
	TheTerrainLogic->getExtent( &terrainExtent );
	IRegion2D area;
	area.lo.x = REAL_TO_INT_FLOOR( terrainExtent.lo.x / PATHFIND_CELL_SIZE_F );
	area.lo.y = REAL_TO_INT_FLOOR( terrainExtent.lo.y / PATHFIND_CELL_SIZE_F );
	area.hi.x = REAL_TO_INT_FLOOR( terrainExtent.hi.x / PATHFIND_CELL_SIZE_F ) - 1;
	area.hi.y = REAL_TO_INT_FLOOR( terrainExtent.hi.y / PATHFIND_CELL_SIZE_F ) - 1;
	if (area.lo.x < m_extent.lo.x) area.lo.x = m_extent.lo.x;
	if (area.lo.y < m_extent.lo.y) area.lo.y = m_extent.lo.y;
	if (area.hi.x > m_extent.hi.x) area.hi.x = m_extent.hi.x;
	if (area.hi.y > m_extent.hi.y) area.hi.y = m_extent.hi.y;

	ICoord2D centres[ 2 ];
	worldToCell( from, &centres[ 0 ] );
	worldToCell( spot, &centres[ 1 ] );
	zoneStorageType home = PathfindZoneManager::UNINITIALIZED_ZONE;
	// pass 0: the base's zone, from the open cell nearest its start spot; pass 1: the open cell nearest the spot in it
	for (Int pass = 0; pass < 2; ++pass)
	{
		const ICoord2D &centre = centres[ pass ];
		Bool found = FALSE;
		for (Int r = 0; r <= maxCells && !found; ++r)
		{
			Int bestX = 0, bestY = 0, bestDistSqr = -1;
			zoneStorageType bestZone = PathfindZoneManager::UNINITIALIZED_ZONE;
			for (Int dy = -r; dy <= r; ++dy)
			{
				// the ring only: all of its top and bottom rows, the two ends of the rows between
				const Int step = ( r == 0 || dy == -r || dy == r ) ? 1 : 2 * r;
				for (Int dx = -r; dx <= r; dx += step)
				{
					const Int x = centre.x + dx, y = centre.y + dy;
					if (x < area.lo.x || y < area.lo.y || x > area.hi.x || y > area.hi.y)
						continue;
					PathfindCell *cell = getCell( LAYER_GROUND, x, y );
					if (cell == NULL || cell->getType() != PathfindCell::CELL_CLEAR
							|| cell->getZone() == PathfindZoneManager::UNINITIALIZED_ZONE)
						continue;
					zoneStorageType zone = m_zoneManager.getEffectiveTerrainZone( cell->getZone() );
					zone = m_zoneManager.getEffectiveZone( LOCOMOTORSURFACE_GROUND, false, zone );
					zone = m_zoneManager.getEffectiveTerrainZone( zone );
					if (pass == 1 && zone != home)
						continue;
					const Int distSqr = dx * dx + dy * dy;
					if (bestDistSqr < 0 || distSqr < bestDistSqr)
					{
						bestDistSqr = distSqr;
						bestX = x;
						bestY = y;
						bestZone = zone;
					}
				}
			}
			if (bestDistSqr < 0)
				continue;
			found = TRUE;
			if (pass == 0)
				home = bestZone;
			else
			{
				spot->x = ( (Real)bestX + 0.5f ) * PATHFIND_CELL_SIZE_F;
				spot->y = ( (Real)bestY + 0.5f ) * PATHFIND_CELL_SIZE_F;
				return TRUE;
			}
		}
		if (!found)
			return FALSE;
	}
	return FALSE;
}

/**
 * Does any path exist from 'from' to 'to' given the locomotor set
 * This is the quick check, only looks at whether the terrain is possible or
 * impossible to path over.  Doesn't take other units into account.
 * False means it is impossible to path.
 * True means it is possible given the terrain, but there may be units in the way.
 */
Bool Pathfinder::clientSafeQuickDoesPathExist( const LocomotorSet& locomotorSet, 
																const Coord3D *from, 
																const Coord3D *to ) 
{
	LogicThread::finishWritesBetweenTicks();		// (G129) the zones may be rebuilt just now
	PathProfile pfProfile( PF_EXIST );
	// See if terrain or building is blocking the destination.
	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	if (!validMovementPosition(false, destinationLayer, locomotorSet, to)) {
		return false;
	}
	PathfindLayerEnum fromLayer = TheTerrainLogic->getLayerForDestination(from);
	Int zone1, zone2;

	PathfindCell *parentCell = getClippedCell(fromLayer, from);
	PathfindCell *goalCell = getClippedCell(destinationLayer, to);
	if (goalCell->getType()==PathfindCell::CELL_CLIFF) {
		return false; // No goals on cliffs.
	}
	//
	// This zone screen is the front door of findPath and it runs before a single cell is looked at,
	// so for a builder it has to be asked in terrain zones - the ones that merge straight across a
	// structure.  Otherwise the row of half-built structures the builder is allowed to walk through
	// still cuts the base into two zones here, and the search it would have won is refused before
	// it starts.  Terrain zones ignore finished structures too, so this only makes the screen
	// optimistic: the cell search still turns those away, one A* later.
	//
	Bool doingTerrainZone = m_ignoreUnderConstruction;
	zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, parentCell->getZone());

	if (parentCell->getType() == PathfindCell::CELL_OBSTACLE) {
		doingTerrainZone = true;
		if (zone1 == PathfindZoneManager::UNINITIALIZED_ZONE) {
			// We are in a building that just got placed, and zones haven't been updated yet. [8/8/2003]
			// It is better to return a false positive than a false negative. jba.
			return true;
		}
	}
	zone2 =  m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, goalCell->getZone());
	if (goalCell->getType() == PathfindCell::CELL_OBSTACLE) {
		doingTerrainZone = true;
	}
	if (doingTerrainZone) {
		zone1 = parentCell->getZone();
		zone1 = m_zoneManager.getEffectiveTerrainZone(zone1);
		zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, zone1); 
		zone1 = m_zoneManager.getEffectiveTerrainZone(zone1);
		zone2 = goalCell->getZone();
		zone2 = m_zoneManager.getEffectiveTerrainZone(zone2);
		zone2 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, zone2); 
		zone2 = m_zoneManager.getEffectiveTerrainZone(zone2);
	}
	// If the terrain is connected using this locomotor set, we can path somehow.
	if (zone1 == zone2) {
		// There is not terrain blocking the from & to.
		return true;
	}
	return FALSE;  // no path exists

}

/**
 * Does any path exist from 'from' to 'to' given the locomotor set
 * This is the quick check, only looks at whether the terrain is possible or
 * impossible to path over.  Doesn't take other units into account.
 * False means it is impossible to path.
 * True means it is possible given the terrain, but there may be units in the way.
 */
Bool Pathfinder::clientSafeQuickDoesPathExistForUI( const LocomotorSet& locomotorSet, 
																const Coord3D *from, 
																const Coord3D *to ) 
{
	LogicThread::finishWritesBetweenTicks();		// (G129) the zones may be rebuilt just now
	PathProfile pfProfile( PF_EXIST );
	// See if terrain or building is blocking the destination.
	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	PathfindLayerEnum fromLayer = TheTerrainLogic->getLayerForDestination(from);
	Int zone1, zone2;

	PathfindCell *parentCell = getClippedCell(fromLayer, from);
	PathfindCell *goalCell = getClippedCell(destinationLayer, to);
	if (goalCell->getType()==PathfindCell::CELL_CLIFF) {
		return false; // No goals on cliffs.
	}

	zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, parentCell->getZone()); 
	zone2 =  m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, goalCell->getZone());

	if (zone1 == PathfindZoneManager::UNINITIALIZED_ZONE ||
			zone2 == PathfindZoneManager::UNINITIALIZED_ZONE) {
		// We are in a building that just got placed, and zones haven't been updated yet. [8/8/2003]
		// It is better to return a false positive than a false negative. jba.
		return true;
	}
	/* Do the effective terrain zone.  This feedback is for the ui, so we won't take structures into account, 
		beacuse if they are visible it will be obvious, and if they are stealthed they should be invisible to the 
		pathing as well. jba. */
	zone1 = parentCell->getZone();
	zone1 = m_zoneManager.getEffectiveTerrainZone(zone1);
	zone1 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, zone1); 
	zone1 = m_zoneManager.getEffectiveTerrainZone(zone1);
	zone2 = goalCell->getZone();
	zone2 = m_zoneManager.getEffectiveTerrainZone(zone2);
	zone2 = m_zoneManager.getEffectiveZone(locomotorSet.getValidSurfaces(), false, zone2); 
	zone2 = m_zoneManager.getEffectiveTerrainZone(zone2);

	if (zone1 == PathfindZoneManager::UNINITIALIZED_ZONE) {
		// We are in a building that just got placed, and zones haven't been updated yet. [8/8/2003]
		// It is better to return a false positive than a false negative. jba.
		return true;
	}
	// If the terrain is connected using this locomotor set, we can path somehow.
	if (zone1 == zone2) {
		// There is not terrain blocking the from & to.
		return true;
	}
	return FALSE;  // no path exists

}

/**
 * Does any path exist from 'from' to 'to' given the locomotor set
 * This is the careful check, looks at whether the terrain, buindings and units are possible or
 * impossible to path over.  Takes other units into account.
 * False means it is impossible to path.
 * True means it is possible to path.
 */
Bool Pathfinder::slowDoesPathExist( Object *obj, 
																const Coord3D *from, 
																const Coord3D *to,
																ObjectID ignoreObject)
{
	PathProfile pfProfile( PF_EXIST );
	AIUpdateInterface *ai = obj->getAI();
	if (ai==NULL) {
		return false;
	}
	const LocomotorSet &locoSet = ai->getLocomotorSet();
	m_ignoreObstacleID = ignoreObject;
	Path *path = findPath(obj, locoSet, from, to);
	m_ignoreObstacleID = INVALID_ID;
	Bool found = (path!=NULL);
	if (path) {
		path->deleteInstance();
		path = NULL;
	}
	return found;
}

void Pathfinder::clip( Coord3D *from, Coord3D *to )
{
	ICoord2D fromCell, toCell;
	ICoord2D clipFromCell, clipToCell;
	fromCell.x = REAL_TO_INT_FLOOR(from->x/PATHFIND_CELL_SIZE);
	fromCell.y = REAL_TO_INT_FLOOR(from->y/PATHFIND_CELL_SIZE);
	toCell.x = REAL_TO_INT_FLOOR(to->x/PATHFIND_CELL_SIZE);
	toCell.y = REAL_TO_INT_FLOOR(to->y/PATHFIND_CELL_SIZE);
	if (ClipLine2D(&fromCell, &toCell, &clipFromCell, &clipToCell,&m_extent)) {
		if (fromCell.x!=clipFromCell.x || fromCell.y != clipFromCell.y) {
			from->x = clipFromCell.x*PATHFIND_CELL_SIZE_F + 0.05f;
			from->y = clipFromCell.y*PATHFIND_CELL_SIZE_F + 0.05f;
		}
		if (toCell.x!=clipToCell.x || toCell.y != clipToCell.y) {
			to->x = clipToCell.x*PATHFIND_CELL_SIZE_F + 0.05f;
			to->y = clipToCell.y*PATHFIND_CELL_SIZE_F + 0.05f;
		}
	}

}

Bool Pathfinder::pathDestination( 	Object *obj, const LocomotorSet& locomotorSet, Coord3D *dest, 
		PathfindLayerEnum layer, const Coord3D *groupDest)
{
	//CRCDEBUG_LOG(("Pathfinder::pathDestination()\n"));
	if (m_isMapReady == false) return NULL;
	settleSuspendedSearch();
	beginFlowSearch(NULL);

	if (!obj) return false;

	Int cellCount = 0;
#define MAX_CELL_COUNT 500

	Coord3D adjustTo = *groupDest;
	Coord3D *to = &adjustTo;
	DEBUG_ASSERTCRASH(m_openList==NULL && m_closedList == NULL, ("Dangling lists."));
	// create unique "mark" values for open and closed cells for this pathfind invocation

	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;

	PathfindLayerEnum desiredLayer = TheTerrainLogic->getLayerForDestination(dest);
	// determine desired
	PathfindCell *desiredCell = getClippedCell( desiredLayer,  dest );
	if (desiredCell == NULL)
		return FALSE;

	PathfindLayerEnum goalLayer = TheTerrainLogic->getLayerForDestination(to);
	// determine goal cell
	PathfindCell *goalCell = getClippedCell( goalLayer,  to );
	if (goalCell == NULL)
		return FALSE;


	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}
	Bool center;
	Int radius;
	getRadiusAndCenter(obj, radius, center);

	// determine start cell
	ICoord2D startCellNdx; 
	worldToCell(dest, &startCellNdx);
	PathfindCell *parentCell = getCell( layer, startCellNdx.x, startCellNdx.y );
	if (parentCell == NULL)
		return FALSE;
	ICoord2D pos2d;
	worldToCell(to, &pos2d);
	if (!goalCell->allocateInfo(pos2d)) {
		return FALSE;
	}

	if (parentCell!=goalCell) {
		if (!parentCell->allocateInfo(startCellNdx)) {
			goalCell->releaseInfo();
			return FALSE;
		}
	}

	PathfindCell *closestCell = NULL;
	Real closestDistanceSqr = FLT_MAX;
	Coord3D closestPos;

	if (validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), parentCell ) == false) {
		parentCell->releaseInfo();
		goalCell->releaseInfo();
		return FALSE;
	}

	parentCell->startPathfind(goalCell);

	// initialize "open" list to contain start cell
	m_openList = parentCell;
	PathfindCell::setOpenListSeed( parentCell );

	// "closed" list is initially empty
	m_closedList = NULL;

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	while( m_openList != NULL )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = m_openList;
		m_openList = parentCell->removeFromOpenList(m_openList);

		Coord3D pos;
		// put parent cell onto closed list - its evaluation is finished
		m_closedList = parentCell->putOnClosedList( m_closedList );
		if (checkForAdjust(obj, locomotorSet, isHuman, parentCell->getXIndex(), parentCell->getYIndex(), parentCell->getLayer(), 
			radius, center, &pos, groupDest)) { 
			Int dx = IABS(goalCell->getXIndex()-parentCell->getXIndex());
			Int dy = IABS(goalCell->getYIndex()-parentCell->getYIndex());
			Real distSqr = dx*dx+dy*dy;
			//Real cost = (parentCell->getCostSoFar()*(parentCell->getCostSoFar()*COST_TO_DISTANCE_FACTOR))*0.5f;
			//distSqr += sqr(cost);
			if (distSqr < closestDistanceSqr) {
				closestCell = parentCell;
				closestDistanceSqr = distSqr;
				closestPos = pos;
			} else {
				continue;
			}
		} else {
			continue;
		}

		if (cellCount > MAX_CELL_COUNT) {
			continue;
		}
		// Check to see if we can change layers in this cell.
		checkChangeLayers(parentCell);

		// expand search to neighboring orthogonal cells
		static ICoord2D delta[] = 
		{ 
			{ 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, 
			{ 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } 
		};
		const Int numNeighbors = 8;
		const Int firstDiagonal = 4;
		ICoord2D newCellCoord;
		PathfindCell *newCell;
		const Int adjacent[5] = {0, 1, 2, 3, 0};
		Bool neighborFlags[8] = {false, false, false, false, false, false, false};

		UnsignedInt newCostSoFar;

		for( int i=0; i<numNeighbors; i++ )
		{
			neighborFlags[i] = false;
			// determine neighbor cell to try
			newCellCoord.x = parentCell->getXIndex() + delta[i].x;
			newCellCoord.y = parentCell->getYIndex() + delta[i].y;

			// get the neighboring cell
			newCell = getCell(parentCell->getLayer(), newCellCoord.x, newCellCoord.y );

			// check if cell is on the map
			if (newCell == NULL)
				continue;

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			Bool onList = false;
			if (newCell->hasInfo()) {
				if (newCell->getOpen() || newCell->getClosed())
				{
					// already on one of the lists 
					onList = true;
				}
			}
			if (i>=firstDiagonal) {
				// make sure one of the adjacent sides is open.
				if (!neighborFlags[adjacent[i-4]] && !neighborFlags[adjacent[i-3]]) {
					continue;
				}
			}

			if (!validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), newCell, parentCell )) {
				continue;
			}	
			// (G310) a spot beside another over an edge, up or down, is none: it would have to be driven to by the ramp
			if (( locomotorSet.getValidSurfaces() & LOCOMOTORSURFACE_NO_WALL_UP ) != 0 && newCell->getLayer() == LAYER_GROUND
					&& ( climbsWall( parentCell->getXIndex(), parentCell->getYIndex(), newCellCoord.x, newCellCoord.y )
						|| climbsWall( newCellCoord.x, newCellCoord.y, parentCell->getXIndex(), parentCell->getYIndex() ) ))
				continue;

			neighborFlags[i] = true;

			if (!newCell->allocateInfo(newCellCoord)) {
				// Out of cells for pathing - unwind the lists before walking out, or every
				// cell already linked into them keeps its record for good
				cleanOpenAndClosedLists();
				goalCell->releaseInfo();
 				return cellCount;
			}								
			cellCount++;

			newCostSoFar = newCell->costSoFar( parentCell );
			newCell->setBlockedByAlly(false);

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			if (onList)
			{
				// already on one of the lists - if existing costSoFar is less, 
				// the new cell is on a longer path, so skip it
				if (newCell->getCostSoFar() <= newCostSoFar)
					continue;
			}

			// keep track of path we're building - point back to cell we moved here from
			newCell->setParentCell(parentCell) ;

			// store cost of this path
			newCell->setCostSoFar(newCostSoFar);
			
			Int costRemaining = 0;
			if (goalCell) {
				costRemaining = newCell->costToGoal( goalCell );
			}

			newCell->setTotalCost(newCell->getCostSoFar() + costRemaining) ;

			//DEBUG_LOG(("Cell (%d,%d), Parent cost %d, newCostSoFar %d, cost rem %d, tot %d\n", 
			//	newCell->getXIndex(), newCell->getYIndex(), 
			//	newCell->costSoFar(parentCell), newCostSoFar, costRemaining, newCell->getCostSoFar() + costRemaining));

			// if newCell was on closed list, remove it from the list
			if (newCell->getClosed())
				m_closedList = newCell->removeFromClosedList( m_closedList );

			// if the newCell was already on the open list, remove it so it can be re-inserted in order
			if (newCell->getOpen())
				m_openList = newCell->removeFromOpenList( m_openList );

			// insert newCell in open list such that open list is sorted, smallest total path cost first
			m_openList = newCell->putOnSortedOpenList( m_openList );
		}
	}

#if defined _DEBUG || defined _INTERNAL
	if (closestCell) {
		debugShowSearch(true);
		*dest = closestPos;
	} else {
		debugShowSearch(true);
	}
#endif
	m_isTunneling = false;
	cleanOpenAndClosedLists();
	parentCell->releaseInfo();
	goalCell->releaseInfo();
	return false;
}

struct TightenPathStruct
{
	Object *obj;
	const LocomotorSet *locomotorSet;
	PathfindLayerEnum layer;
	Int		radius;
	Bool	center;
	Bool	foundNewDest;
	Coord3D orgDestPos;
	Coord3D newDestPos;
};


/*static*/ Int Pathfinder::tightenPathCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	TightenPathStruct* d = (TightenPathStruct*)userData;
	if (from == NULL || to==NULL) return 0;
	if (d->layer != to->getLayer()) {
		return 0; // abort.
	}
	// checkForAdjust reads pos as well as writing it, so it has to start from the
	// destination we are tightening towards rather than from stack litter
	Coord3D pos = d->orgDestPos;
	if (!TheAI->pathfinder()->checkForAdjust(d->obj, *d->locomotorSet, true, to_x, to_y, to->getLayer(), d->radius, d->center, &pos, NULL)) 
	{
		return 0;	// bail early
	}
	d->foundNewDest = true; 
	d->newDestPos = pos;

	return 0;	// keep going
}

/* Returns the cost, which is in the same units as coord3d distance. */
void Pathfinder::tightenPath(Object *obj, const LocomotorSet& locomotorSet, Coord3D *from, 
		const Coord3D *to)
{
	TightenPathStruct info;

	getRadiusAndCenter(obj, info.radius, info.center);
	info.layer = TheTerrainLogic->getLayerForDestination(from);
	info.obj = obj;
	info.locomotorSet = &locomotorSet;
	info.foundNewDest = false;
	info.orgDestPos = *to;
	iterateCellsAlongLine(*from, *to, info.layer, tightenPathCallback, &info);
	if (info.foundNewDest) {
		*from = info.newDestPos;
	}
}


/* Returns the cost, which is in the same units as coord3d distance. */
Int Pathfinder::checkPathCost(Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, 
		const Coord3D *rawTo)
{
	//CRCDEBUG_LOG(("Pathfinder::checkPathCost()\n"));
	if (m_isMapReady == false) return NULL;
	settleSuspendedSearch();
	beginFlowSearch(NULL);		// this is a yardstick between two points, not a route anybody drives
	enum {MAX_COST = 0x7fff0000};
	if (!obj) return MAX_COST;

	Int cellCount = 0;
#define MAX_CELL_COUNT 500

	Coord3D adjustTo = *rawTo;
	Coord3D *to = &adjustTo;
	DEBUG_ASSERTCRASH(m_openList==NULL && m_closedList == NULL, ("Dangling lists."));
	// create unique "mark" values for open and closed cells for this pathfind invocation

	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;

	PathfindLayerEnum goalLayer = TheTerrainLogic->getLayerForDestination(to);
	// determine goal cell
	PathfindCell *goalCell = getClippedCell( goalLayer,  to );
	if (goalCell == NULL)
		return MAX_COST;


	Bool center;
	Int radius;
	getRadiusAndCenter(obj, radius, center);

	// determine start cell
	ICoord2D startCellNdx; 
	worldToCell(from, &startCellNdx);
	PathfindLayerEnum fromLayer = TheTerrainLogic->getLayerForDestination(from);
	PathfindCell *parentCell = getCell( fromLayer, from );
	if (parentCell == NULL)
		return MAX_COST;
	ICoord2D pos2d;
	worldToCell(to, &pos2d);
	if (!goalCell->allocateInfo(pos2d)) {
		return MAX_COST;
	}

	if (parentCell!=goalCell) {
		if (!parentCell->allocateInfo(startCellNdx)) {
			goalCell->releaseInfo();
			return MAX_COST;
		}
	}

	if (validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), parentCell ) == false) {
		parentCell->releaseInfo();
		goalCell->releaseInfo();
		return MAX_COST;
	}

	parentCell->startPathfind(goalCell);

	// initialize "open" list to contain start cell
	m_openList = parentCell;
	PathfindCell::setOpenListSeed( parentCell );

	// "closed" list is initially empty
	m_closedList = NULL;

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	while( m_openList != NULL )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = m_openList;
		m_openList = parentCell->removeFromOpenList(m_openList);

		if (parentCell==goalCell) {	 
			Int cost = parentCell->getTotalCost();
			m_isTunneling = false;
			cleanOpenAndClosedLists();
			parentCell->releaseInfo();
			return cost;
		}

		// put parent cell onto closed list - its evaluation is finished
		m_closedList = parentCell->putOnClosedList( m_closedList );

		if (cellCount > MAX_CELL_COUNT) {
			continue;
		}
		// Check to see if we can change layers in this cell.
		checkChangeLayers(parentCell);

		// expand search to neighboring orthogonal cells
		static ICoord2D delta[] = 
		{ 
			{ 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 }, 
			{ 1, 1 }, { -1, 1 }, { -1, -1 }, { 1, -1 } 
		};
		const Int numNeighbors = 8;
		const Int firstDiagonal = 4;
		ICoord2D newCellCoord;
		PathfindCell *newCell;
		const Int adjacent[5] = {0, 1, 2, 3, 0};
		Bool neighborFlags[8] = {false, false, false, false, false, false, false};

		UnsignedInt newCostSoFar;

		for( int i=0; i<numNeighbors; i++ )
		{
			neighborFlags[i] = false;
			// determine neighbor cell to try
			newCellCoord.x = parentCell->getXIndex() + delta[i].x;
			newCellCoord.y = parentCell->getYIndex() + delta[i].y;

			// get the neighboring cell
			newCell = getCell(parentCell->getLayer(), newCellCoord.x, newCellCoord.y );

			// check if cell is on the map
			if (newCell == NULL)
				continue;

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			Bool onList = false;
			if (newCell->hasInfo()) {
				if (newCell->getOpen() || newCell->getClosed())
				{
					// already on one of the lists 
					onList = true;
				}
			}
			if (i>=firstDiagonal) {
				// make sure one of the adjacent sides is open.
				if (!neighborFlags[adjacent[i-4]] && !neighborFlags[adjacent[i-3]]) {
					continue;
				}
			}

			if (!validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), newCell, parentCell )) {
				continue;
			}	
			// (G310) a spot beside another over an edge, up or down, is none: it would have to be driven to by the ramp
			if (( locomotorSet.getValidSurfaces() & LOCOMOTORSURFACE_NO_WALL_UP ) != 0 && newCell->getLayer() == LAYER_GROUND
					&& ( climbsWall( parentCell->getXIndex(), parentCell->getYIndex(), newCellCoord.x, newCellCoord.y )
						|| climbsWall( newCellCoord.x, newCellCoord.y, parentCell->getXIndex(), parentCell->getYIndex() ) ))
				continue;

			neighborFlags[i] = true;

			if (!newCell->allocateInfo(newCellCoord)) {
				// Out of cells for pathing - unwind the lists before walking out
				cleanOpenAndClosedLists();
				parentCell->releaseInfo();
				goalCell->releaseInfo();
 				return cellCount;
			}								
			cellCount++;

			newCostSoFar = newCell->costSoFar( parentCell );
			newCell->setBlockedByAlly(false);

			// check if this neighbor cell is already on the open (waiting to be tried) 
			// or closed (already tried) lists
			if (onList)
			{
				// already on one of the lists - if existing costSoFar is less, 
				// the new cell is on a longer path, so skip it
				if (newCell->getCostSoFar() <= newCostSoFar)
					continue;
			}

			// keep track of path we're building - point back to cell we moved here from
			newCell->setParentCell(parentCell) ;

			// store cost of this path
			newCell->setCostSoFar(newCostSoFar);
			
			Int costRemaining = 0;
			if (goalCell) {
				costRemaining = newCell->costToGoal( goalCell );
			}

			newCell->setTotalCost(newCell->getCostSoFar() + costRemaining) ;

			//DEBUG_LOG(("Cell (%d,%d), Parent cost %d, newCostSoFar %d, cost rem %d, tot %d\n", 
			//	newCell->getXIndex(), newCell->getYIndex(), 
			//	newCell->costSoFar(parentCell), newCostSoFar, costRemaining, newCell->getCostSoFar() + costRemaining));

			// if newCell was on closed list, remove it from the list
			if (newCell->getClosed())
				m_closedList = newCell->removeFromClosedList( m_closedList );

			// if the newCell was already on the open list, remove it so it can be re-inserted in order
			if (newCell->getOpen())
				m_openList = newCell->removeFromOpenList( m_openList );

			// insert newCell in open list such that open list is sorted, smallest total path cost first
			m_openList = newCell->putOnSortedOpenList( m_openList );
		}
	}

	m_isTunneling = false;
	cleanOpenAndClosedLists();
	parentCell->releaseInfo();
	goalCell->releaseInfo();
	return MAX_COST;
}




/**
 * Find a short, valid path between the FROM location and a location NEAR the to location.
 * Uses A* algorithm.
 */
Path *Pathfinder::findClosestPath( Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from, 
																	Coord3D *rawTo, Bool blocked, Real pathCostMultiplier, Bool moveAllies)
{
	PathProfile pfProfile( PF_CLOSEST );
	// (G81) the parallel engine: the turn running now may have had this very search run on another core
	if (m_psApply != NULL) {
		Path *answer = NULL;
		if (takePrecomputedClosest(obj, locomotorSet, from, rawTo, blocked, pathCostMultiplier, moveAllies, &answer))
			return answer;
	}
	settleSuspendedSearch();
	beginFlowSearch(obj);
	//CRCDEBUG_LOG(("Pathfinder::findClosestPath()\n"));
#if defined _DEBUG || defined _INTERNAL
	Int startTimeMS = Clock_Milliseconds_Coarse();
#endif
	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}

	if (locomotorSet.getValidSurfaces() == 0) {
		DEBUG_CRASH(("Attempting to path immobile unit."));
		return NULL;
	}

	if (m_isMapReady == false) return NULL;

	m_isTunneling = false;

	if (!obj) return NULL;

	Bool canPathThroughUnits = false;
	if (obj && obj->getAIUpdateInterface()) {
		canPathThroughUnits = obj->getAIUpdateInterface()->canPathThroughUnits();
	}
	Bool centerInCell;
	Int radius;
	getRadiusAndCenter(obj, radius, centerInCell);

	Coord3D adjustTo = *rawTo;
	Coord3D *to = &adjustTo;
	if (!centerInCell) {
		adjustTo.x += PATHFIND_CELL_SIZE_F/2;
		adjustTo.y += PATHFIND_CELL_SIZE_F/2;
	}
	DEBUG_ASSERTCRASH(m_openList==NULL && m_closedList == NULL, ("Dangling lists."));
	// create unique "mark" values for open and closed cells for this pathfind invocation

	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;


	Coord3D corner;
	Coord3D clipFrom = *wayBegins( locomotorSet.getValidSurfaces(), obj->getLayer(), from, &corner );		// (G310)
	clip(&clipFrom, &adjustTo);

	PathfindLayerEnum destinationLayer = TheTerrainLogic->getLayerForDestination(to);
	// determine goal cell
	PathfindCell *goalCell = getClippedCell( destinationLayer,  to );
	if (goalCell == NULL)
		return NULL;

	if (goalCell->getZone()==0 && destinationLayer==LAYER_WALL) {
		return NULL;
	}

	Bool goalOnObstacle = false;
	if (m_ignoreObstacleID != INVALID_ID) {
		// Check for object on structure.
		// srj sez: check for obstacle on AIRFIELD... only want to do this for things
		// that are "parked" on the airfield, but not for things hovering over an obstacle
		// (eg, a chinook over a supply dock).
		Object *goalObj = TheGameLogic->findObjectByID(m_ignoreObstacleID);
		if (goalObj) {
			PathfindCell *ignoreCell = getClippedCell(goalObj->getLayer(), goalObj->getPosition());
			if ( (goalCell->getObstacleID()==ignoreCell->getObstacleID()) && (goalCell->getObstacleID() != INVALID_ID) ) {
				Object* newObstacle = TheGameLogic->findObjectByID(goalCell->getObstacleID());
				if (newObstacle != NULL && newObstacle->isKindOf(KINDOF_FS_AIRFIELD))
				{
					m_ignoreObstacleID = goalCell->getObstacleID();
					goalOnObstacle = true;
				}	
				else 
				{
					if (m_ignoreObstacleID == goalCell->getObstacleID()) {
						goalOnObstacle = true;
					}
				}
			}
		}
	}

	// determine start cell
	ICoord2D startCellNdx;
	worldToCell(&clipFrom, &startCellNdx);
 	PathfindCell *parentCell = getClippedCell( obj->getLayer(), &clipFrom );
	if (parentCell == NULL)
		return NULL;

	if (validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), parentCell ) == false) {
		m_isTunneling = true; // We can't move from our current location.  So relax the constraints.
	}
	TCheckMovementInfo info;
	info.cell = startCellNdx;
	info.layer = obj->getLayer();
	info.centerInCell = centerInCell;
	info.radius = radius;
	info.considerTransient = blocked;
	info.acceptableSurfaces = locomotorSet.getValidSurfaces();
	if (!checkForMovement(obj, info) || info.enemyFixed) {
		m_isTunneling = true; // We can't move from our current location.  So relax the constraints.
	}

	Bool gotHierarchicalPath = false;
	if (m_isTunneling) {
		m_zoneManager.setAllPassable(); // can't optimize.
	}	else {
		m_zoneManager.clearPassableFlags();
		// The block corridor is used only by findPath (which falls back to a full search when
		// the corridor fails).  Here a misleading corridor would make "closest" land on the wrong
		// side of an obstacle with no way to tell, so this stays on the full map - which is what
		// it always was: the shipped hierarchical search never succeeded (processHierarchicalCell).
		Path *hPat = NULL;	// was findClosestHierarchicalPath(isHuman, locomotorSet, from, rawTo, false)
		if (hPat) {
			if (hPat != PF_WORKER_PATH) hPat->deleteInstance();	// (G81) a worker's corridor has no path
			gotHierarchicalPath = true;
		}	else {
			m_zoneManager.setAllPassable();
		}
	}
	const Bool startedStuck = m_isTunneling;

	ICoord2D pos2d;
	worldToCell(to, &pos2d);
	if (!goalCell->allocateInfo(pos2d)) {
		return NULL;
	}
	if (parentCell!=goalCell) {
		worldToCell(&clipFrom, &pos2d);
		if (!parentCell->allocateInfo(pos2d)) {
			goalCell->releaseInfo();
			return NULL;
		}
	}
	parentCell->startPathfind(goalCell);

	PathfindCell *closesetCell = NULL;
	Real closestDistanceSqr = FLT_MAX;
	Real closestDistScreenSqr = FLT_MAX;

	// initialize "open" list to contain start cell
	m_openList = parentCell;
	PathfindCell::setOpenListSeed( parentCell );

	// "closed" list is initially empty
	m_closedList = NULL;
	Int count = 0;
	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//
	Bool foundGoal = false;
	while( m_openList != NULL )
	{
		Real dx;
		Real dy;
		Real distSqr;
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = m_openList;
		m_openList = parentCell->removeFromOpenList(m_openList);

		if (parentCell == goalCell)
		{
			// success - found a path to the goal
			if (!goalOnObstacle) {
				// See if the goal is a valid destination.  If not, accept closest cell.
				if (closesetCell!=NULL && !canPathThroughUnits && !checkDestination(obj, parentCell->getXIndex(), parentCell->getYIndex(), parentCell->getLayer(), radius, centerInCell)) {
					foundGoal = true;
					// Continue processing the open list to find a possibly closer cell. jba. [8/25/2003]
					continue;
				}
			}

			Bool show = TheGlobalData->m_debugAI;
#ifdef INTENSE_DEBUG
			Int count = 0;
			PathfindCell *cur;
			for (cur = m_closedList; cur; cur=cur->getNextOpen()) {
				count++;
			}
			if (count>1000) {
				show = true;
				DEBUG_LOG(("FCP - cells %d obj %s %x\n", count, obj->getTemplate()->getName().str(), obj));
#ifdef STATE_MACHINE_DEBUG
				if( obj->getAIUpdateInterface() )
				{
					DEBUG_LOG(("State %s\n",  obj->getAIUpdateInterface()->getCurrentStateName().str()));
				}
#endif
				TheScriptEngine->AppendDebugMessage("Big path FCP", false);
			}
#endif
			if (show)
				debugShowSearch(true);
			m_isTunneling = false;
			// construct and return path
			Path *path = buildActualPath( obj, locomotorSet.getValidSurfaces(), from, goalCell, centerInCell, blocked);
			cleanOpenAndClosedLists();
			parentCell->releaseInfo();
			goalCell->releaseInfo();
			return path;
		}	
		// put parent cell onto closed list - its evaluation is finished
		m_closedList = parentCell->putOnClosedList( m_closedList );
		if (!m_isTunneling && checkDestination(obj, parentCell->getXIndex(), parentCell->getYIndex(), parentCell->getLayer(), radius, centerInCell)) {
			if (!startedStuck || validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), parentCell )) {
				dx = IABS(goalCell->getXIndex()-parentCell->getXIndex());
				dy = IABS(goalCell->getYIndex()-parentCell->getYIndex());
				distSqr = dx*dx+dy*dy;		
				if (distSqr<closestDistScreenSqr) {
					closestDistScreenSqr = distSqr;
				}
				distSqr += (parentCell->getCostSoFar()*(parentCell->getCostSoFar()*COST_TO_DISTANCE_FACTOR_SQR))*pathCostMultiplier;
				if (distSqr < closestDistanceSqr) {
					closesetCell = parentCell;
					closestDistanceSqr = distSqr;
				}
			}
		}

		dx = IABS(goalCell->getXIndex()-parentCell->getXIndex());
		dy = IABS(goalCell->getYIndex()-parentCell->getYIndex());
		distSqr = dx*dx+dy*dy;
		// If we are 2x farther than the closest location already found, don't continue.
		if (distSqr > closestDistScreenSqr*4) {
			Bool skip = false;
			if (!gotHierarchicalPath) {
				skip = true;
			}
			if (count>2000) {
				skip = true;
			}
			if (closestDistScreenSqr < 10*10*PATHFIND_CELL_SIZE_F) {
				skip = true;
			}
			if (skip) {
				continue;
			}
		}
		// If we haven't already found the goal cell, continue examining. [8/25/2003]
		if (!foundGoal) {
			// Check to see if we can change layers in this cell.
			checkChangeLayers(parentCell);
			count += examineNeighboringCells(parentCell, goalCell, locomotorSet, isHuman, centerInCell, radius, startCellNdx, obj, NO_ATTACK);
		}
	}

	if (closesetCell) {
		// success - found a path to near the goal

		Bool show = TheGlobalData->m_debugAI;

#ifdef INTENSE_DEBUG
		if (count>5000) {
			show = true;
			DEBUG_LOG(("FCP CC cells %d obj %s %x\n", count, obj->getTemplate()->getName().str(), obj));
#ifdef STATE_MACHINE_DEBUG
			if( obj->getAIUpdateInterface() )
			{
				DEBUG_LOG(("State %s\n",  obj->getAIUpdateInterface()->getCurrentStateName().str()));
			}
#endif

			DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
			DEBUG_LOG(("Pathfind(findClosestPath) chugged from (%f,%f) to (%f,%f), --", from->x, from->y, to->x, to->y));
			DEBUG_LOG(("Unit '%s', time %f\n", obj->getTemplate()->getName().str(), (Clock_Milliseconds_Coarse()-startTimeMS)/1000.0f));
#ifdef INTENSE_DEBUG
			TheScriptEngine->AppendDebugMessage("Big path FCP CC", false);
#endif
		}
#endif
		if (show)
			debugShowSearch(true);

		m_isTunneling = false;
		rawTo->x = closesetCell->getXIndex()*PATHFIND_CELL_SIZE_F + PATHFIND_CELL_SIZE_F/2.0f;
		rawTo->y = closesetCell->getYIndex()*PATHFIND_CELL_SIZE_F + PATHFIND_CELL_SIZE_F/2.0f;
		// construct and return path
		Path *path = buildActualPath( obj, locomotorSet.getValidSurfaces(), from, closesetCell, centerInCell, blocked );
		cleanOpenAndClosedLists();
		parentCell->releaseInfo();
		goalCell->releaseInfo();
		return path;
	}

	// failure - goal cannot be reached
#if defined _DEBUG || defined _INTERNAL
	Bool valid;
	valid = validMovementPosition( isCrusher, obj->getLayer(), locomotorSet, to ) ;

	DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
	DEBUG_LOG(("Pathfind(findClosestPath) failed from (%f,%f) to (%f,%f), original valid %d --", from->x, from->y, to->x, to->y, valid));
	DEBUG_LOG(("Unit '%s', time %f\n", obj->getTemplate()->getName().str(), (Clock_Milliseconds_Coarse()-startTimeMS)/1000.0f));
	if (TheGlobalData->m_debugAI) 
		debugShowSearch(false);
#endif
#ifdef DUMP_PERF_STATS
	TheGameLogic->incrementOverallFailedPathfinds();
#endif
	m_isTunneling = false;
	cleanOpenAndClosedLists();
	parentCell->releaseInfo();
	goalCell->releaseInfo();
	return NULL;
}


void Pathfinder::adjustCoordToCell(Int cellX, Int cellY, Bool centerInCell, Coord3D &pos, PathfindLayerEnum layer)
{
	if (centerInCell) {
		pos.x = ((Real)cellX + 0.5f) * PATHFIND_CELL_SIZE_F;
		pos.y = ((Real)cellY + 0.5f) * PATHFIND_CELL_SIZE_F;
	} else {
		pos.x = ((Real)cellX+0.05) * PATHFIND_CELL_SIZE_F;
		pos.y = ((Real)cellY+0.05) * PATHFIND_CELL_SIZE_F;
	}
	pos.z = TheTerrainLogic->getLayerHeight( pos.x, pos.y, layer );
}




/**
 * Work backwards from goal cell to construct final path.
 */
Path *Pathfinder::buildActualPath( const Object *obj, LocomotorSurfaceTypeMask acceptableSurfaces, const Coord3D *fromPos, 
																	PathfindCell *goalCell, Bool center, Bool blocked )
{
	DEBUG_ASSERTCRASH( goalCell, ("Pathfinder::buildActualPath: goalCell == NULL") );
	if( pfOnWorker() )
		return workerRecordPath( goalCell, fromPos, acceptableSurfaces, center, blocked );	// (G81) built on the logic thread

	Path *path = newInstance(Path);

	if (goalCell->getPinched() && goalCell->getParentCell() && !goalCell->getParentCell()->getPinched()) {
		goalCell = goalCell->getParentCell();
	}

	prependCells(path, fromPos, goalCell, center, acceptableSurfaces);

	// cleanup the path by checking line of sight
	path->optimize(obj, acceptableSurfaces, blocked);

#if defined _DEBUG || defined _INTERNAL
	if (TheGlobalData->m_debugAI==AI_DEBUG_PATHS) 
	{
		extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
 		RGBColor color;
		color.blue = 0;
		color.red = color.green = 1;
		Coord3D pos;
		for( PathNode *node = path->getFirstNode(); node; node = node->getNext() )
		{

			// create objects to show path - they decay

			pos = *node->getPosition();
			color.red = color.green = 1;
			if (node->getLayer() != LAYER_GROUND) {
				color.red = 0;
			}
			addIcon(&pos, PATHFIND_CELL_SIZE_F*.25f, 200, color);
		}

		// show optimized path
		for( PathNode *node = path->getFirstNode(); node; node = node->getNextOptimized() )
		{
			pos = *node->getPosition();
			addIcon(&pos, PATHFIND_CELL_SIZE_F*.8f, 200, color);
		}
		setDebugPath(path);
	}
#endif
	return path;
}			 

/**
 * Work backwards from goal cell to construct final path.
 */
void Pathfinder::prependCells( Path *path, const Coord3D *fromPos, 
																	PathfindCell *goalCell, Bool center, LocomotorSurfaceTypeMask surfaces )
{
	// traverse path cells in REVERSE order, creating path in desired order
	// skip the LAST node, as that will be in the same cell as the unit itself - so use the unit's position
	Coord3D pos;
	PathfindCell *cell, *prevCell = NULL;
	Bool goalCellNull = (goalCell->getParentCell()==NULL);
	for( cell = goalCell; cell->getParentCell(); cell = cell->getParentCell() )
	{
		m_zoneManager.setPassable(cell->getXIndex(), cell->getYIndex(), true);
		adjustCoordToCell(cell->getXIndex(), cell->getYIndex(), center, pos, cell->getLayer());
		if (( surfaces & LOCOMOTORSURFACE_NO_WALL_UP ) != 0 && !center && cell->getLayer() == LAYER_GROUND)
			keepSpotOffWall(cell->getXIndex(), cell->getYIndex(), pos);		// (G310)
		if (prevCell && cell->getXIndex()==prevCell->getXIndex() && cell->getYIndex()==prevCell->getYIndex()) {
			// transitioning layers.
			PathfindLayerEnum layer = cell->getLayer();
			if (layer==LAYER_GROUND) {
				layer = prevCell->getLayer();
			}
			DEBUG_ASSERTCRASH(layer!=LAYER_GROUND, ("Should have at 1 non-ground layer. jba"));
			path->getFirstNode()->setLayer(layer);
			continue;
		}
		
		Bool canOptimize = true;
		if (cell->getType() == PathfindCell::CELL_CLIFF) {
			if (prevCell && prevCell->getType() != PathfindCell::CELL_CLIFF) {
				if (path->getFirstNode()) {
					path->getFirstNode()->setCanOptimize(false);
				}
			}
		}	else {
			if (prevCell && prevCell->getType() == PathfindCell::CELL_CLIFF) {
				canOptimize = false;
			}
		}

		path->prependNode( &pos, cell->getLayer() );
		path->getFirstNode()->setCanOptimize(canOptimize);
		if (cell->isBlockedByAlly()) {
			path->setBlockedByAlly(true);
		}
		if (prevCell) {
			prevCell->clearParentCell();
		}
		prevCell = cell;
	}
	m_zoneManager.setPassable(cell->getXIndex(), cell->getYIndex(), true);
	if (goalCellNull) {
		// Very short path.
		adjustCoordToCell(cell->getXIndex(), cell->getYIndex(), center, pos, cell->getLayer());
		path->prependNode( &pos, cell->getLayer() );
	}
	prependCorner( path, fromPos, cell->getXIndex(), cell->getYIndex(), cell->getLayer(), center, surfaces );
	// put actual start position as first node on the path, so it begins right at the unit's feet
	if (fromPos->x != path->getFirstNode()->getPosition()->x || fromPos->y != path->getFirstNode()->getPosition()->y) {
		path->prependNode( fromPos, cell->getLayer() );
	}

}			 

void Pathfinder::setDebugPath(Path *newDebugpath) 
{
	if (TheGlobalData->m_debugAI)
	{
		// copy the path for debugging
		if (debugPath)
			debugPath->deleteInstance();

		debugPath = newInstance(Path);
					
		for( PathNode *copyNode = newDebugpath->getFirstNode(); copyNode; copyNode = copyNode->getNextOptimized() )
			debugPath->appendNode( copyNode->getPosition(), copyNode->getLayer() );
	}

}

/**
 * Given two world-space points, call callback for each cell.
 * Uses Bresenham line algorithm from www.gamedev.net.
 */
Int Pathfinder::iterateCellsAlongLine( const Coord3D& startWorld, const Coord3D& endWorld, 
																			PathfindLayerEnum layer, CellAlongLineProc proc, void* userData )
{
	ICoord2D start, end;
	worldToCell( &startWorld, &start );
	worldToCell( &endWorld, &end );
	return iterateCellsAlongLine(start, end, layer, proc, userData);
}
/**
 * Given two world-space points, call callback for each cell.
 * Uses Bresenham line algorithm from www.gamedev.net.
 */
Int Pathfinder::iterateCellsAlongLine( const ICoord2D &start, const ICoord2D &end, 
																			PathfindLayerEnum layer, CellAlongLineProc proc, void* userData )
{
	Int delta_x = abs(end.x - start.x);			// The difference between the x's
	Int delta_y = abs(end.y - start.y);			// The difference between the y's
	Int x = start.x;												// Start x off at the first pixel
	Int y = start.y;												// Start y off at the first pixel

	Int xinc1, xinc2;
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

	Int yinc1, yinc2;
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
	Int den, num, numadd, numpixels;
	if (delta_x >= delta_y)							// There is at least one x-value for every y-value
	{
		xinc1 = 0;												// Don't change the x when numerator >= denominator
		yinc2 = 0;												// Don't change the y for every iteration
		den = delta_x;
		num = delta_x / 2;
		numadd = delta_y;
		numpixels = delta_x;							// There are more x-values than y-values
	}
	else																// There is at least one y-value for every x-value
	{
		checkY = false;
		xinc2 = 0;												// Don't change the x for every iteration
		yinc1 = 0;												// Don't change the y when numerator >= denominator
		den = delta_y;
		num = delta_y / 2;
		numadd = delta_x;
		numpixels = delta_y;							// There are more y-values than x-values
	}

	PathfindCell* from = NULL;
	for (Int curpixel = 0; curpixel <= numpixels; curpixel++)
	{
		PathfindCell* to = getCell( layer, x, y );
		if (to==NULL) return 0;
		
		Int ret = (*proc)(this, from, to, x, y, userData);
		if (ret != 0)
			return ret;

		num += numadd;										// Increase the numerator by the top of the fraction
		if (num >= den)										// Check if numerator >= denominator
		{
			num -= den;											// Calculate the new numerator value
			x += xinc1;											// Change the x as appropriate
			y += yinc1;											// Change the y as appropriate
			from = to;
			to = getCell( layer, x, y );
			if (to==NULL) return 0;
			Int ret = (*proc)(this, from, to, x, y, userData);
			if (ret != 0)
				return ret;
		}
		x += xinc2;												// Change the x as appropriate
		y += yinc2;												// Change the y as appropriate

		from = to;
	}

	return 0;
}

//-----------------------------------------------------------------------------

static ObjectID getSlaverID(const Object* o)
{
	for (BehaviorModule** update = o->getBehaviorModules(); *update; ++update)
	{
		SlavedUpdateInterface* sdu = (*update)->getSlavedUpdateInterface();
		if (sdu != NULL)
		{
			return sdu->getSlaverID();
		}
	}
	
	return INVALID_ID;
}

static ObjectID getContainerID(const Object* o)
{
	const Object* container = o ? o->getContainedBy() : NULL;
	return container ? container->getID() : INVALID_ID;
}

struct segmentIntersectsStruct
{
	Object *theTallBuilding;
	ObjectID ignoreBuilding;
};

/*static*/ Int Pathfinder::segmentIntersectsBuildingCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	segmentIntersectsStruct* d = (segmentIntersectsStruct*)userData;

	if (to != NULL && (to->getType() == PathfindCell::CELL_OBSTACLE))
	{
		Object *obj = TheGameLogic->findObjectByID(to->getObstacleID());
		if (obj && obj->isKindOf(KINDOF_AIRCRAFT_PATH_AROUND)) {
			if (obj->getID() == d->ignoreBuilding) {
				return 0;
			}
			d->theTallBuilding = obj;
			return 1;
		}
	}

	return 0;	// keep going
}



struct ViewBlockedStruct
{
	const Object *obj;
	const Object *objOther;
};


/*static*/ Int Pathfinder::lineBlockedByObstacleCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	const ViewBlockedStruct* d = (const ViewBlockedStruct*)userData;

	if (to != NULL && (to->getType() == PathfindCell::CELL_OBSTACLE))
	{

		// we never block our own view!
		if (to->isObstaclePresent(d->obj->getID()))
			return 0;

		// nor does the object we're trying to see!
		if (to->isObstaclePresent(d->objOther->getID()))
			return 0;

		// if the obstacle is our container, ignore it as an obstacle.
		if (to->isObstaclePresent(getContainerID(d->obj)))
			return 0;

		// @todo: if the obstacle is objOther's container, AND it's a "visible" container, ignore it.

		// if the obstacle is the item to which we are slaved, ignore it as an obstacle.
		if (to->isObstaclePresent(getSlaverID(d->obj)))
			return 0;

		// if the obstacle is the item to which objOther is slaved, ignore it as an obstacle.				
		if (to->isObstaclePresent(getSlaverID(d->objOther)))
			return 0;

		// if the obstacle is transparent, ignore it, since this callback is only used for line-of-sight. (srj)
		if (to->isObstacleTransparent())
			return 0;

		return 1;	// bail early
	}

	return 0;	// keep going
}

// A Patriot Battery does not have its line of fire blocked by another Patriot Battery of its own
// side: a row of them built shoulder to shoulder all fire.  Any other building in the way still
// blocks it.  The Laser General's battery is left as it was.
static Bool patriotSeesPastPatriot( const Object *attacker, ObjectID obstacleID )
{
	if( attacker == NULL || obstacleID == INVALID_ID )
		return FALSE;
	const char *name = attacker->getTemplate()->getName().str();
	if( strstr( name, "PatriotBattery" ) == NULL || strncmp( name, "Lazr_", 5 ) == 0 )
		return FALSE;
	const Object *obstacle = TheGameLogic->findObjectByID( obstacleID );
	if( obstacle == NULL || strstr( obstacle->getTemplate()->getName().str(), "PatriotBattery" ) == NULL )
		return FALSE;
	return attacker->getRelationship( obstacle ) == ALLIES;
}

struct ViewAttackBlockedStruct
{
	const Object *obj;
	const Object *victim;
	const PathfindCell *victimCell;
	Int		skipCount;
	ObjectID standingIn;	///< with no obj: a building whose cells the shooter would stand in, not in its way
};

/*static*/ Int Pathfinder::attackBlockedByObstacleCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	ViewAttackBlockedStruct* d = (ViewAttackBlockedStruct*)userData;

	if (d->skipCount>0) {
		d->skipCount--;
		return 0;
	}
	if (to != NULL && (to->getType() == PathfindCell::CELL_OBSTACLE))
	{
		// we never block our own view!  No obj is a shooter not standing yet (isGroundViewBlockedByObstacle),
		// which has no cells, container or slaver of its own.
		if (d->obj && to->isObstaclePresent(d->obj->getID()))
			return 0;
		if (!d->obj && d->standingIn != INVALID_ID && to->isObstaclePresent(d->standingIn))
			return 0;

		if (d->victim) {
			// nor does the object we're trying to attack!
			if (to->isObstaclePresent(d->victim->getID()))
				return 0;
			// if the obstacle is the item to which objOther is slaved, ignore it as an obstacle.				
			if (to->isObstaclePresent(getSlaverID(d->victim)))
				return 0;
		}

		// if the obstacle is our container, ignore it as an obstacle.
		if (to->isObstaclePresent(getContainerID(d->obj)))
			return 0;

		// @todo: if the obstacle is objOther's container, AND it's a "visible" container, ignore it.

		// if the obstacle is the item to which we are slaved, ignore it as an obstacle.
		if (d->obj && to->isObstaclePresent(getSlaverID(d->obj)))
			return 0;

		if (to->isObstacleTransparent())
			return 0;

		if (patriotSeesPastPatriot(d->obj, to->getObstacleID()))
			return 0;

		//Kris: Added the check for victimCell because in China01 -- after the intro, NW of your 
		//base is a cream colored building that lies in a negative coord. When you order units to 
		//force attack it, it crashes.
		if( d->victimCell && to->isObstaclePresent( d->victimCell->getObstacleID() ) ) 
		{
			// Victim is inside the bounds of another object.  We don't let this block us, 
			// as usually it is on the edge and it looks like we should be able to shoot it. jba.
			return 0;
		}
		return 1;	// bail early
	}

	return 0;	// keep going
}

//-----------------------------------------------------------------------------
Bool Pathfinder::isViewBlockedByObstacle(const Object* obj, const Object* objOther)
{
	ViewBlockedStruct info;
	info.obj = obj;
	info.objOther = objOther;
	if (objOther && objOther->isSignificantlyAboveTerrain()) {
		return false; // We don't check los to flying objects.  jba.
	}
#if 1
	return isAttackViewBlockedByObstacle(obj, *obj->getPosition(), objOther, *objOther->getPosition());
#else 
	PathfindLayerEnum layer = objOther->getLayer();
	if (layer==LAYER_GROUND) {
		layer = obj->getLayer();
	}
	Int ret = iterateCellsAlongLine(*obj->getPosition(), *objOther->getPosition(), 
		layer, lineBlockedByObstacleCallback, &info);
	return ret != 0;
#endif 
}


//-----------------------------------------------------------------------------
Bool Pathfinder::isAttackViewBlockedByObstacle(const Object* attacker, const Coord3D& attackerPos, const Object* victim, const Coord3D& victimPos)
{
	//CRCDEBUG_LOG(("Pathfinder::isAttackViewBlockedByObstacle() - attackerPos is (%g,%g,%g) (%X,%X,%X)\n",
	//	attackerPos.x, attackerPos.y, attackerPos.z,
	//	AS_INT(attackerPos.x),AS_INT(attackerPos.y),AS_INT(attackerPos.z)));
	//CRCDEBUG_LOG(("Pathfinder::isAttackViewBlockedByObstacle() - victimPos is (%g,%g,%g) (%X,%X,%X)\n",
	//	victimPos.x, victimPos.y, victimPos.z,
	//	AS_INT(victimPos.x),AS_INT(victimPos.y),AS_INT(victimPos.z)));
	// Global switch to turn this off in case it doesn't work.
	if (!TheAI->getAiData()->m_attackUsesLineOfSight) 
	{
		//CRCDEBUG_LOG(("Pathfinder::isAttackViewBlockedByObstacle() 1\n"));
		return false;
	}

	// If the attacker doesn't need line of sight, isn't blocked.
	if (!attacker->isKindOf(KINDOF_ATTACK_NEEDS_LINE_OF_SIGHT)) 
	{
		//CRCDEBUG_LOG(("Pathfinder::isAttackViewBlockedByObstacle() 2\n"));
		return false;
	}

	// An aircraft needs no line of sight and shoots down over the hill or the roof it hides behind, so
	// whatever it shoots at may shoot back the same way. isViewBlockedByObstacle let flyers through
	// already; the attack states call this directly and stood behind the hill instead of firing.
	//
	// 2026-11-14: not for a building.  In EA's game a base defence that needs line of sight
	// (a Patriot Battery) could not fire on an aircraft that came in behind its own power plants; the
	// line above let it, and closed approaches the original leaves open.  Units keep the rule above.
	if (victim && victim->isSignificantlyAboveTerrain() && !attacker->isKindOf(KINDOF_STRUCTURE))
		return false;

// srj sez: this is a good start at taking terrain into account for attacks, but findAttackPath needs to be smartened also
#define LOS_TERRAIN
#ifdef LOS_TERRAIN
	const Weapon* w = attacker->getCurrentWeapon();
	if (attacker->isKindOf(KINDOF_IMMOBILE)) {
		// Don't take terrain blockage into account, since we can't move around it. jba.
		w = NULL;
	}
	if (w)
	{
		// A contact weapon needs no line of sight: a suicide bomber pressed against a building's
		// geometry was told its view was blocked, went looking for a clear spot, and never went off.
		if (w->isContactWeapon())
			return false;

		Bool viewBlocked;
		if (victim)
			viewBlocked = !w->isClearGoalFiringLineOfSightTerrain(attacker, attackerPos, victim);
		else
		{
			// A point on open ground lies on the terrain itself, and the line test takes the highest
			// corner of every cell it crosses, so on any slope the cells just short of the point stood
			// above it and the shot read as blocked. A tank told to shell the ground in range then drove
			// off looking for a clear spot, turning its hull under its turret, before it fired. Look at
			// the point the way an object target is looked at: something standing there, as tall as the
			// shooter.
			Coord3D aimPos = victimPos;
			aimPos.z += attacker->getGeometryInfo().getMaxHeightAbovePosition();
			viewBlocked = !w->isClearGoalFiringLineOfSightTerrain(attacker, attackerPos, aimPos);
		}

		if (viewBlocked)
		{
			//CRCDEBUG_LOG(("Pathfinder::isAttackViewBlockedByObstacle() 3\n"));
			return true;
		}
	}
#endif

	ViewAttackBlockedStruct info;
	info.obj = attacker;
	info.victim = victim;
	PathfindLayerEnum layer = LAYER_GROUND;
	if (victim) {
		layer = victim->getLayer();
	}
	info.victimCell = getCell(layer, &victimPos);
	info.standingIn = INVALID_ID;

	info.skipCount = 0;
	if (attacker->getLayer() != LAYER_GROUND)
	{
		info.skipCount = 3;	/// srj -- someone wanna tell me what this magic number means?
												/// jba - Yes, it means that if someone is on a bridge, or rooftop, they can see 
												///      3 pathfind cells out of whatever they are standing on.  
												/// srj -- awesome! thank you very much :-)
		if (layer==LAYER_GROUND) {
			layer = attacker->getLayer();
		}
	}

	Int ret = iterateCellsAlongLine(attackerPos, victimPos, layer, attackBlockedByObstacleCallback, &info);
	//CRCDEBUG_LOG(("Pathfinder::isAttackViewBlockedByObstacle() 4\n"));
	return ret != 0;
}

//-----------------------------------------------------------------------------
/** The structure walk of isAttackViewBlockedByObstacle for a ground shooter that does not stand yet
	* (a defence on the placement cursor) and a ground target with no Object: the same cells, the same
	* callback.  standingIn is a building the shooter would stand in, whose cells are no more in its way
	* than a standing defence's own are (the reach proof puts the cursor's twin on a built defence).
	* Only the client's reach overlay asks; nothing in the simulation does. */
Bool Pathfinder::isGroundViewBlockedByObstacle(const Coord3D& attackerPos, const Coord3D& victimPos, ObjectID standingIn)
{
	ViewAttackBlockedStruct info;
	info.obj = NULL;
	info.victim = NULL;
	info.victimCell = getCell(LAYER_GROUND, &victimPos);
	info.skipCount = 0;
	info.standingIn = standingIn;
	return iterateCellsAlongLine(attackerPos, victimPos, LAYER_GROUND, attackBlockedByObstacleCallback, &info) != 0;
}

static void computeNormalRadialOffset(const Coord3D& from,	Coord3D& insert, const Coord3D& to, 
																			Object *obj, Real radius)
{
	Real crossProduct;
	Real dx = to.x - from.x;
	Real dy = to.y -from.y;
	Coord3D objPos = *obj->getPosition();


	Real objDx = objPos.x - from.x;
	Real objDy = objPos.y - from.y;

	crossProduct = dx*objDy - dy*objDx;

	Coord3D fromToNormal;
	fromToNormal.z = 0;
	if (crossProduct>0) {
		fromToNormal.x = dy;
		fromToNormal.y = -dx;
	}	else {
		fromToNormal.x = -dy;
		fromToNormal.y = dx;
	}
	fromToNormal.normalize();
	Real length = radius;
	insert = *obj->getPosition();
	insert.x += fromToNormal.x*length;
	insert.y += fromToNormal.y*length;

}

//-----------------------------------------------------------------------------
Bool Pathfinder::segmentIntersectsTallBuilding(const PathNode *curNode, 
										PathNode *nextNode,  ObjectID ignoreBuilding, Coord3D *insertPos1,  Coord3D *insertPos2,  Coord3D *insertPos3 )
{
	segmentIntersectsStruct info;
	info.theTallBuilding = NULL;
	info.ignoreBuilding = ignoreBuilding;

	Coord3D fromPos = *curNode->getPosition();
	Coord3D toPos = *nextNode->getPosition();

	Int i;
	for (i=0; i<2; i++) {
		Int ret = iterateCellsAlongLine(fromPos, toPos, LAYER_GROUND, segmentIntersectsBuildingCallback, &info);
		if (ret!=0 && info.theTallBuilding) {
			// see if toPos is inside the radius of the tall building.
			Coord3D bldgPos = *info.theTallBuilding->getPosition();
			Coord2D delta;
			Real radius = info.theTallBuilding->getGeometryInfo().getBoundingCircleRadius() + 2*PATHFIND_CELL_SIZE_F; 
			delta.x = toPos.x - bldgPos.x;
			delta.y = toPos.y - bldgPos.y;
			if (delta.length() <= radius*0.98) {
				if (delta.length() < 0.1) {
					delta.x = 1;
				}
				delta.normalize();
				delta.x *= radius;
				delta.y *= radius;
				toPos.x = bldgPos.x+delta.x;
				toPos.y = bldgPos.y+delta.y;
				nextNode->setPosition(&toPos);
				continue;
			}
			delta.x = fromPos.x - bldgPos.x;
			delta.y = fromPos.y - bldgPos.y;
			if (delta.length() <= radius*0.98) {
				if (delta.length() < 0.1) {
					delta.x = 1;
				}
				delta.normalize();
				delta.x *= radius;
				delta.y *= radius;
				fromPos.x = bldgPos.x+delta.x;
				fromPos.y = bldgPos.y+delta.y;
			}


			computeNormalRadialOffset(fromPos, *insertPos2, toPos, info.theTallBuilding, radius);
			computeNormalRadialOffset(fromPos, *insertPos1, *insertPos2, info.theTallBuilding, radius);
			computeNormalRadialOffset(*insertPos2, *insertPos3, toPos, info.theTallBuilding, radius);

			return true;
		}
	}

	return false;
}

//-----------------------------------------------------------------------------
Bool Pathfinder::circleClipsTallBuilding(	const Coord3D *from, const Coord3D *to, Real circleRadius, ObjectID ignoreBuilding, Coord3D *adjustTo)
{
	PartitionFilterAcceptByKindOf filterKindof(MAKE_KINDOF_MASK(KINDOF_AIRCRAFT_PATH_AROUND), KINDOFMASK_NONE);
	PartitionFilter *filters[] = { &filterKindof, NULL };
	Object* tallBuilding = ThePartitionManager->getClosestObject(to, circleRadius, FROM_BOUNDINGSPHERE_2D, filters);
	if (tallBuilding) {
		Real radius = tallBuilding->getGeometryInfo().getBoundingCircleRadius() + 2*PATHFIND_CELL_SIZE_F; 
		computeNormalRadialOffset(*from, *adjustTo, *to, tallBuilding, circleRadius+radius);
		Object* otherTallBuilding = ThePartitionManager->getClosestObject(adjustTo, circleRadius, FROM_BOUNDINGSPHERE_2D, filters);
		if (otherTallBuilding && otherTallBuilding!=tallBuilding) {
			radius = otherTallBuilding->getGeometryInfo().getBoundingCircleRadius() + 2*PATHFIND_CELL_SIZE_F; 
			Coord3D tmpTo = *adjustTo;
			computeNormalRadialOffset(*from, *adjustTo, tmpTo, otherTallBuilding, circleRadius+radius);
		}
		return true;
	}
	return false;
}

//-----------------------------------------------------------------------------

struct LinePassableStruct
{
	const Object *obj;
	LocomotorSurfaceTypeMask acceptableSurfaces;
	Int radius;
	Bool centerInCell;
	Bool blocked;
	Bool allowPinched;
	// (G136) the line's own
	ObjectID ignoreId;						///< the obstacle its unit ignores
	Bool isCrusher;
	Bool isInfantry;
	Bool hasLast;									///< a window of this line has been looked through and stopped nothing: the one round
	Int lastX, lastY;							///< this cell,
	PathfindLayerEnum lastLayer;	///< on this layer
};

/* (G136, exact) What checkForMovement asks round each cell of a straight line, for the line's one question: does anything in
	 the unit's window there stop it?  It does when a cell of the window is off the map, or a unit stands fixed in it (or moves
	 through it, for a line that minds those) that this one can neither walk through nor crush.  The window of a tank is five
	 cells by five and moves one cell at a time, so four fifths of it are cells the window before has just been through: those
	 are not read again. */
static Bool pfLineWindowStops( Pathfinder *pathfinder, const LinePassableStruct &d, Int x, Int y, PathfindLayerEnum layer )
{
	if (d.obj == NULL)
		return FALSE;
	const Int above = d.radius + (d.centerInCell ? 1 : 0);
	const Bool overlaps = d.hasLast && d.lastLayer == layer;
	const ObjectID myId = d.obj->getID();
	for (Int i = x - d.radius; i < x + above; ++i)
	{
		const Bool seenRow = overlaps && i >= d.lastX - d.radius && i < d.lastX + above;
		for (Int j = y - d.radius; j < y + above; ++j)
		{
			if (seenRow && j >= d.lastY - d.radius && j < d.lastY + above)
				continue;
			PathfindCell *cell = pathfinder->getCell( layer, i, j );
			if (cell == NULL)
				return TRUE;
			const PathfindCell::CellFlags flags = cell->getFlags();
			const Bool asks = flags == PathfindCell::UNIT_PRESENT_FIXED ||
				( d.blocked && ( flags == PathfindCell::UNIT_PRESENT_MOVING || flags == PathfindCell::UNIT_GOAL_OTHER_MOVING ) );
			if (!asks)
				continue;
			const ObjectID posUnit = cell->getPosUnit();
			if (posUnit == myId || posUnit == d.ignoreId)
				continue;
			Object *unit = TheGameLogic->findObjectByID( posUnit );
			if (unit == NULL)
				continue;
#ifdef INFANTRY_MOVES_THROUGH_INFANTRY
			if (d.isInfantry && unit->isKindOf( KINDOF_INFANTRY ))
				continue;
#endif
			if (d.obj->getRelationship( unit ) == ALLIES || !d.obj->canCrushOrSquish( unit, TEST_CRUSH_OR_SQUISH ))
				return TRUE;
		}
	}
	return FALSE;
}

/*static*/ Int Pathfinder::linePassableCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	LinePassableStruct* d = (LinePassableStruct*)userData;

	const Bool isCrusher = d->isCrusher;
	pfBump( PF_MC_LINEPASS );
	pfBump( PF_MOVECHECK );
	const PathfindLayerEnum toLayer = to->getLayer();
	if (pfLineWindowStops( pathfinder, *d, to_x, to_y, toLayer ))
	{
		return 1;	// bail out
	}
	d->hasLast = TRUE;
	d->lastX = to_x;
	d->lastY = to_y;
	d->lastLayer = toLayer;

	if (!d->allowPinched && to->getPinched() &&
			!pathfinder->builderMayCrossPinch( to_x, to_y, to->getLayer() )) {
		return 1; // bail out.
	}

	if (from && to->getLayer() != LAYER_GROUND && from->getLayer() == to->getLayer()) {
		if (to->getType() == PathfindCell::CELL_CLEAR) {
			return 0;
		}
	}

	if (pathfinder->validMovementPosition( isCrusher, d->acceptableSurfaces, to, from ) == false)
	{
		return 1;	// bail out
	}

	return 0;	// keep going
}

//-----------------------------------------------------------------------------

struct GroundPathPassableStruct
{
	Int		diameter;
	Bool	crusher;
};

/*static*/ Int Pathfinder::groundPathPassableCallback(Pathfinder* pathfinder, PathfindCell* from, PathfindCell* to, Int to_x, Int to_y, void* userData)
{
	const GroundPathPassableStruct* d = (const GroundPathPassableStruct*)userData;

	Int curDiameter = pathfinder->clearCellForDiameter(d->crusher, to_x, to_y, to->getLayer(), d->diameter);
	if (curDiameter==d->diameter) return 0;	//  good to go.
	if (from && to->getLayer() != LAYER_GROUND && from->getLayer() == to->getLayer()) {
		return 0;
	}

	return 1;	// failed.
}

//-----------------------------------------------------------------------------

/**
 * Given two world-space points, check the line of sight between them for any impassible cells.
 * Uses Bresenham line algorithm from www.gamedev.net.
 */
Bool Pathfinder::isLinePassable( const Object *obj, LocomotorSurfaceTypeMask acceptableSurfaces, 
																PathfindLayerEnum layer, const Coord3D& startWorld, 
																const Coord3D& endWorld, Bool blocked, 
																Bool allowPinched)
{
	LinePassableStruct info;
	//CRCDEBUG_LOG(("Pathfinder::isLinePassable(): %d %d %d \n", m_ignoreObstacleID, m_isMapReady, m_isTunneling));
	if (( acceptableSurfaces & LOCOMOTORSURFACE_NO_WALL_UP ) != 0 && layer == LAYER_GROUND && climbsOnWay( &startWorld, &endWorld ))
		return FALSE;		// (G310)

	info.obj = obj;
	info.acceptableSurfaces = acceptableSurfaces;
	getRadiusAndCenter(obj, info.radius, info.centerInCell);
	info.blocked = blocked;
	info.allowPinched = allowPinched;
	info.ignoreId = obj && obj->getAIUpdateInterface() ? pfUnitIgnoredObstacle( obj ) : INVALID_ID;		// (G136)
	info.isCrusher = obj ? obj->getCrusherLevel() > 0 : FALSE;
	info.isInfantry = obj ? obj->isKindOf( KINDOF_INFANTRY ) : FALSE;
	info.hasLast = FALSE;
	info.lastX = info.lastY = 0;
	info.lastLayer = LAYER_INVALID;

	Int ret = iterateCellsAlongLine(startWorld, endWorld, layer, linePassableCallback, (void*)&info);
	return ret == 0;
}

//-----------------------------------------------------------------------------

/**
 * Given two world-space points, check the line of sight between them for any impassible cells.
 * Uses Bresenham line algorithm from www.gamedev.net.
 */
Bool Pathfinder::isGroundPathPassable( Bool isCrusher, const Coord3D& startWorld, PathfindLayerEnum startLayer, 
		const Coord3D& endWorld, Int pathDiameter)
{
	GroundPathPassableStruct info;

	info.diameter = pathDiameter;
	info.crusher = isCrusher;

	Int ret = iterateCellsAlongLine(startWorld, endWorld, startLayer, groundPathPassableCallback, (void*)&info);
	return ret == 0;
}

/** 
 * Classify the cells under the bridge
 * If 'repaired' is true, bridge is repaired 
 * If 'repaired' is false, bridge has been damaged to be impassable 
 */
void Pathfinder::changeBridgeState( PathfindLayerEnum layer, Bool repaired)
{
	if (m_layers[layer].isUnused()) return;
	dropSuspendedSearch();		// the bridge's cells are reset, infos and all
	if (m_layers[layer].setDestroyed(!repaired)) {
		m_zoneManager.markZonesDirty( repaired );
	}
}

void Pathfinder::getRadiusAndCenter(const Object *obj, Int &iRadius, Bool &center)
{
	enum {MAX_RADIUS = 2};
	if (!obj) 
	{
		center = true;
		iRadius = 0;
		return;
	}
	Real diameter = 2*obj->getGeometryInfo().getBoundingCircleRadius();
	if (diameter>PATHFIND_CELL_SIZE_F && diameter<2.0f*PATHFIND_CELL_SIZE_F) {
		diameter = 2.0f*PATHFIND_CELL_SIZE_F;
	}
	iRadius = REAL_TO_INT_FLOOR(diameter/PATHFIND_CELL_SIZE_F+0.3f);
	center = false;	
	if (iRadius==0) iRadius++;
	if (iRadius&1) 
	{
		center = true;
	}
	iRadius /= 2;
	if (iRadius > MAX_RADIUS) 
	{
		iRadius = MAX_RADIUS;
		center = true;
	}
}

/** 
 * Updates the goal cell for an ai unit.
 */
void Pathfinder::updateGoal( Object *obj, const Coord3D *newGoalPos, PathfindLayerEnum layer)
{
	PathProfile pfProfile( PF_GOAL );
	if (obj->isKindOf(KINDOF_IMMOBILE)) {
		// Only consider mobile.
		return;
	}

	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (!ai) return; // only consider ai objects.
	REPLAY_TRACE(( "goal %u %.2f %.2f %d%s", (UnsignedInt)obj->getID(), newGoalPos->x, newGoalPos->y, (Int)layer,
		obj->isEffectivelyDead() ? " dead" : "" ));



  if (!ai->isDoingGroundMovement()) // exception:sniped choppers are on ground  
  {

    Bool isUnmannedHelicopter = ( obj->isKindOf( KINDOF_PRODUCED_AT_HELIPAD ) && obj->isDisabledByType( DISABLED_UNMANNED  ) ) ;
    if ( ! isUnmannedHelicopter )
    {
		  updateAircraftGoal(obj, newGoalPos);
		  return;
    }
	}

	PathfindLayerEnum originalLayer = obj->getDestinationLayer();

	//DEBUG_LOG(("Object Goal layer is %d\n", layer));
	Bool layerChanged = originalLayer != layer;

	Bool doGround=false;
	Bool doLayer=false;
	if (layer==LAYER_GROUND) {
		doGround = true;
	} else {
		doLayer = true;
		if (TheTerrainLogic->objectInteractsWithBridgeEnd(obj, layer)) {
			doGround = true;
		}
	}

	ICoord2D goalCell = *ai->getPathfindGoalCell();

	Bool centerInCell;
	Int radius;
	ICoord2D newCell;
	getRadiusAndCenter(obj, radius, centerInCell);
	Int numCellsAbove = radius;
	if (centerInCell) numCellsAbove++;
	if (centerInCell) {
		newCell.x = REAL_TO_INT_FLOOR(newGoalPos->x/PATHFIND_CELL_SIZE_F);
		newCell.y = REAL_TO_INT_FLOOR(newGoalPos->y/PATHFIND_CELL_SIZE_F);
	} else {
		newCell.x = REAL_TO_INT_FLOOR(0.5f+newGoalPos->x/PATHFIND_CELL_SIZE_F);
		newCell.y = REAL_TO_INT_FLOOR(0.5f+newGoalPos->y/PATHFIND_CELL_SIZE_F);
	}
	if (!layerChanged && newCell.x==goalCell.x && newCell.y == goalCell.y) {
		return;
	}
	noteGoalClaim(newCell.x, newCell.y, radius, numCellsAbove);		// (G105) for the attack paths searched ahead
	removeGoal(obj);

	obj->setDestinationLayer(layer);
	ai->setPathfindGoalCell(newCell);
	Int i,j;
	ICoord2D cellNdx;

	Bool warn = true;
	for (i=newCell.x-radius; i<newCell.x+numCellsAbove; i++) {
		for (j=newCell.y-radius; j<newCell.y+numCellsAbove; j++) {
			PathfindCell	*cell;
			if (doLayer) {
				cell = getCell(layer, i, j);
				if (cell) {
					if (warn && cell->getGoalUnit()!=INVALID_ID && cell->getGoalUnit() != obj->getID()) {
						warn = false;
						// jba intense debug
						//DEBUG_LOG(, ("Units got stuck close to each other.  jba\n"));
					}	
					cellNdx.x = i;
					cellNdx.y = j;
					cell->setGoalUnit(obj->getID(), cellNdx);
				}
			}
			if (doGround) {
				cell = getCell(LAYER_GROUND, i, j);
				if (cell) {
					if (warn && cell->getGoalUnit()!=INVALID_ID && cell->getGoalUnit() != obj->getID()) {
						warn = false;
						// jba intense debug
						//DEBUG_LOG(, ("Units got stuck close to each other.  jba\n"));
					}
					cellNdx.x = i;
					cellNdx.y = j;
					cell->setGoalUnit(obj->getID(), cellNdx);
				}
			}
		}
	}

}

/** 
 * Updates the goal cell for an ai unit.
 */
void Pathfinder::updateAircraftGoal( Object *obj, const Coord3D *newGoalPos)
{
	PathProfile pfProfile( PF_GOAL );
	if (obj->isKindOf(KINDOF_IMMOBILE)) {
		// Only consider mobile.
		return;
	}
	removeGoal(obj);
	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (!ai) return; // only consider ai objects.
	if (ai->isDoingGroundMovement()) {
		return;  // shouldn't really happen, but just in case.
	}

	// For now, we are only doing HOVER, and WINGS.
	if (!ai->isAircraftThatAdjustsDestination()) return;

	ICoord2D goalCell = *ai->getPathfindGoalCell();

	Bool centerInCell;
	Int radius;
	ICoord2D newCell;
	getRadiusAndCenter(obj, radius, centerInCell);
	Int numCellsAbove = radius;
	if (centerInCell) numCellsAbove++;
	if (centerInCell) {
		newCell.x = REAL_TO_INT_FLOOR(newGoalPos->x/PATHFIND_CELL_SIZE_F);
		newCell.y = REAL_TO_INT_FLOOR(newGoalPos->y/PATHFIND_CELL_SIZE_F);
	} else {
		newCell.x = REAL_TO_INT_FLOOR(0.5f+newGoalPos->x/PATHFIND_CELL_SIZE_F);
		newCell.y = REAL_TO_INT_FLOOR(0.5f+newGoalPos->y/PATHFIND_CELL_SIZE_F);
	}
	if (newCell.x==goalCell.x && newCell.y == goalCell.y) {
		return;
	}

	ai->setPathfindGoalCell(newCell);
	Int i,j;
	ICoord2D cellNdx;

	for (i=newCell.x-radius; i<newCell.x+numCellsAbove; i++) {
		for (j=newCell.y-radius; j<newCell.y+numCellsAbove; j++) {
			PathfindCell	*cell;
			cell = getCell(LAYER_GROUND, i, j);
			if (cell) {
				cellNdx.x = i;
				cellNdx.y = j;
				cell->setGoalAircraft(obj->getID(), cellNdx);
			}
		}
	}

}

/** 
 * Removes the goal cell for an ai unit.
 * Used for a unit that is going to be moving several times, like following a waypoint path, 
 * or intentionally collides with other units (like a car bomb). jba
 */
void Pathfinder::removeGoal( Object *obj)
{
	PathProfile pfProfile( PF_GOAL );
	if (obj->isKindOf(KINDOF_IMMOBILE)) {
		// Only consider mobile.
		return;
	}
	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (!ai) return; // only consider ai objects.
	ICoord2D goalCell = *ai->getPathfindGoalCell();
	REPLAY_TRACE(( "ungoal %u (%d,%d)%s", (UnsignedInt)obj->getID(), goalCell.x, goalCell.y, obj->isEffectivelyDead() ? " dead" : "" ));

	Bool centerInCell;
	Int radius;
	ICoord2D newCell;
	getRadiusAndCenter(obj, radius, centerInCell);
	if (radius==0) {
		radius++;
	}
	Int numCellsAbove = radius;
	if (centerInCell) numCellsAbove++;
	newCell.x = newCell.y = -1;
	if (newCell.x==goalCell.x && newCell.y == goalCell.y) {
		return;
	}
	ICoord2D cellNdx;
	ai->setPathfindGoalCell(newCell);
	Int i,j;
	if (goalCell.x>=0 && goalCell.y>=0) {
		for (i=goalCell.x-radius; i<goalCell.x+numCellsAbove; i++) {
			for (j=goalCell.y-radius; j<goalCell.y+numCellsAbove; j++) {
				PathfindCell	*cell = getCell(LAYER_GROUND, i, j);
				if (cell) {
					if (cell->getGoalUnit()==obj->getID()) {
						cellNdx.x = i;
						cellNdx.y = j;
						cell->setGoalUnit(INVALID_ID, cellNdx);
					}
					if (cell->getGoalAircraft()==obj->getID()) {
						cellNdx.x = i;
						cellNdx.y = j;
						cell->setGoalAircraft(INVALID_ID, cellNdx);
					}
				}
				if (obj->getDestinationLayer()!=LAYER_GROUND) {
					cell = getCell( obj->getDestinationLayer(), i, j);
					if (cell) {
						if (cell->getGoalUnit()==obj->getID()) {
							cellNdx.x = i;
							cellNdx.y = j;
							cell->setGoalUnit(INVALID_ID, cellNdx);
						}
					}
				}
			}
		}
	}
}

/** (G139) whether updatePos below would change anything; only reads, for the logic's helpers */
Bool Pathfinder::wouldChangePos( const Object *obj, const Coord3D *newPos )
{
	if( obj->isKindOf( KINDOF_IMMOBILE ) || !m_isMapReady )
		return FALSE;
	const AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if( !ai )
		return FALSE;
	const ICoord2D curCell = *ai->getCurPathfindCell();
	if( !ai->isDoingGroundMovement() )
		return curCell.x >= 0 && curCell.y >= 0;
	Bool centerInCell;
	Int radius;
	getRadiusAndCenter( obj, radius, centerInCell );
	ICoord2D newCell;
	if( centerInCell )
	{
		newCell.x = REAL_TO_INT_FLOOR( newPos->x / PATHFIND_CELL_SIZE_F );
		newCell.y = REAL_TO_INT_FLOOR( newPos->y / PATHFIND_CELL_SIZE_F );
	}
	else
	{
		newCell.x = REAL_TO_INT_FLOOR( 0.5f + newPos->x / PATHFIND_CELL_SIZE_F );
		newCell.y = REAL_TO_INT_FLOOR( 0.5f + newPos->y / PATHFIND_CELL_SIZE_F );
	}
	return newCell.x != curCell.x || newCell.y != curCell.y;
}

/** 
 * Updates the position cell for an ai unit.
 */
void Pathfinder::updatePos( Object *obj, const Coord3D *newPos)
{
	PathProfile pfProfile( PF_POS );
	if (obj->isKindOf(KINDOF_IMMOBILE)) 
	{
		// Only consider mobile.
		return;
	}
	if (!m_isMapReady) 
		return;

	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (!ai) 
		return; // only consider ai objects.

	ICoord2D curCell = *ai->getCurPathfindCell();
	if (!ai->isDoingGroundMovement()) 
	{
		if (curCell.x>=0 && curCell.y>=0) 
		{
			removePos(obj);
		}
		return;
	}

	Bool centerInCell;
	Int radius;
	ICoord2D newCell;
	getRadiusAndCenter(obj, radius, centerInCell);
	Int numCellsAbove = radius;
	if (centerInCell) 
		numCellsAbove++;
	if (centerInCell) 
	{
		newCell.x = REAL_TO_INT_FLOOR(newPos->x/PATHFIND_CELL_SIZE_F);
		newCell.y = REAL_TO_INT_FLOOR(newPos->y/PATHFIND_CELL_SIZE_F);
	} 
	else 
	{
		newCell.x = REAL_TO_INT_FLOOR(0.5f+newPos->x/PATHFIND_CELL_SIZE_F);
		newCell.y = REAL_TO_INT_FLOOR(0.5f+newPos->y/PATHFIND_CELL_SIZE_F);
	}
	if (newCell.x==curCell.x && newCell.y == curCell.y) 
	{
		return;
	}

	PathfindLayerEnum layer = obj->getLayer();
	Bool doGround=false;
	Bool doLayer=false;
	if (layer==LAYER_GROUND) {
		doGround = true;	// just have to do ground
	} else {
		doLayer = true; // have to do the layer
		if (TheTerrainLogic->objectInteractsWithBridgeEnd(obj, layer)) {
			doGround = true; // In this case, have to both layer & ground, as they overlap here.
		}
	}

	ai->setCurPathfindCell(newCell);
	Int i,j;
	ICoord2D cellNdx;
	//DEBUG_LOG(("Updating unit pos at cell %d, %d\n", newCell.x, newCell.y));
	if (curCell.x>=0 && curCell.y>=0) {
		for (i=curCell.x-radius; i<curCell.x+numCellsAbove; i++) {
			for (j=curCell.y-radius; j<curCell.y+numCellsAbove; j++) {
				cellNdx.x = i;
				cellNdx.y = j;
				PathfindCell	*cell = getCell(layer, i, j);
				if (cell) {
					if (cell->getPosUnit()==obj->getID()) {
						cell->setPosUnit(INVALID_ID, cellNdx);
					}
				}
				if (layer!=LAYER_GROUND) {
					// Remove from the ground, if present.
					cell = getCell(LAYER_GROUND, i, j);
					if (cell) {
						if (cell->getPosUnit()==obj->getID()) {
							cell->setPosUnit(INVALID_ID, cellNdx);
						}
					}
				}
			}
		}
	}
	for (i=newCell.x-radius; i<newCell.x+numCellsAbove; i++) {
		for (j=newCell.y-radius; j<newCell.y+numCellsAbove; j++) {
			PathfindCell	*cell;
			cellNdx.x = i;
			cellNdx.y = j;
			if (doLayer) {
				cell = getCell(layer, i, j);
				if (cell) {
					cell->setPosUnit(obj->getID(), cellNdx);
				}
			}
			if (doGround) {
				cell = getCell(LAYER_GROUND, i, j);
				if (cell) {
					cell->setPosUnit(obj->getID(), cellNdx);
				}
			}
		}
	}
}

/** 
 * Removes the position cell flags for an ai unit.
 */
void Pathfinder::removePos( Object *obj)
{
	PathProfile pfProfile( PF_POS );
	if (obj->isKindOf(KINDOF_IMMOBILE)) {
		// Only consider mobile.
		return;
	}
	if (!m_isMapReady) return;
	AIUpdateInterface *ai = obj->getAIUpdateInterface();
	if (!ai) return; // only consider ai objects.
	ICoord2D curCell = *ai->getCurPathfindCell();
	Bool centerInCell;
	Int radius;
	getRadiusAndCenter(obj, radius, centerInCell);
	Int numCellsAbove = radius;
	if (centerInCell) numCellsAbove++;
	PathfindLayerEnum layer = obj->getLayer();

	ICoord2D newCell;
	newCell.x = newCell.y = -1;
	ai->setCurPathfindCell(newCell);

	Int i,j;
	ICoord2D cellNdx;
	//DEBUG_LOG(("Updating unit pos at cell %d, %d\n", newCell.x, newCell.y));
	if (curCell.x>=0 && curCell.y>=0) {
		for (i=curCell.x-radius; i<curCell.x+numCellsAbove; i++) {
			for (j=curCell.y-radius; j<curCell.y+numCellsAbove; j++) {
				cellNdx.x = i;
				cellNdx.y = j;
				PathfindCell	*cell = getCell(layer, i, j);
				if (cell) {
					if (cell->getPosUnit()==obj->getID()) {
						cell->setPosUnit(INVALID_ID, cellNdx);
					}
				}
				if (layer!=LAYER_GROUND) {
					// Remove from the ground, if present.
					cell = getCell(LAYER_GROUND, i, j);
					if (cell) {
						if (cell->getPosUnit()==obj->getID()) {
							cell->setPosUnit(INVALID_ID, cellNdx);
						}
					}
				}
			}
		}
	}
}

/** 
 * Removes a mobile unit from the pathfind grid.
 */
void Pathfinder::removeUnitFromPathfindMap(  Object *obj )
{
	removePos(obj);
	removeGoal(obj);
}

Bool Pathfinder::moveAllies(Object *obj, Path *path)
{
	PathProfile pfProfile( PF_MOVEAWAY );
								 
#ifdef DO_UNIT_TIMINGS
#pragma MESSAGE("*** WARNING *** DOING DO_UNIT_TIMINGS!!!!")
extern Bool g_UT_startTiming;
if (g_UT_startTiming) return false;
#endif
	if (!obj->isKindOf(KINDOF_DOZER) && !obj->isKindOf(KINDOF_HARVESTER)) {
		// Harvesters & dozers want a clear path.
		if (!path->getBlockedByAlly()) return FALSE; // Only move units if it is required.
	}
	LatchRestore<Int> recursiveDepth(m_moveAlliesDepth, m_moveAlliesDepth+1);	
	if (m_moveAlliesDepth > 2) return false;

	Bool centerInCell;
	Int radius;
	getRadiusAndCenter(obj, radius, centerInCell);
	Int numCellsAbove = radius;
	if (centerInCell) numCellsAbove++;
	PathNode *node;
	ObjectID ignoreId = INVALID_ID;
	if (obj->getAIUpdateInterface()) {
		ignoreId = obj->getAIUpdateInterface()->getIgnoredObstacleID();
	}
	/* Collect first, move afterwards.  aiMoveAwayFromUnit can recurse into moveAllies and on into
		 a move that destroys this very path, and the walk used to carry on through the freed nodes
		 (upstream #3323): a crash, or a walk that reads whatever the allocator put there next, which
		 is not the same on two machines.  The allies are moved in the order the walk met them. */
	std::vector<ObjectID> alliesToMove;
	for( node = path->getLastNode(); node && node != path->getFirstNode(); node = node->getPrevious() )	{
		ICoord2D curCell;
		worldToCell(node->getPosition(), &curCell);
		Int i, j;
		for (i=curCell.x-radius; i<curCell.x+numCellsAbove; i++) {
			for (j=curCell.y-radius; j<curCell.y+numCellsAbove; j++) {
				PathfindCell	*cell = getCell(node->getLayer(), i, j);
				if (cell) {
					if (cell->getPosUnit()==INVALID_ID) {
						continue;
					}
					if (cell->getPosUnit()==obj->getID()) { 
						continue;	// It's us.
					}
					if (cell->getPosUnit()==ignoreId) { 
						continue;	 // It's the one we are ignoring.
					}
					Object *otherObj = TheGameLogic->findObjectByID(cell->getPosUnit());
					if (obj->getRelationship(otherObj)!=ALLIES) {
						continue;  // Only move allies.
					}
					if (otherObj==NULL) continue;
					if (obj->isKindOf(KINDOF_INFANTRY) && otherObj->isKindOf(KINDOF_INFANTRY)) {
						continue;  // infantry can walk through other infantry, so just let them.
					}
					if (obj->isKindOf(KINDOF_INFANTRY) && !otherObj->isKindOf(KINDOF_INFANTRY)) {
						// If this is a general clear operation, don't let infantry push vehicles.
						if (!path->getBlockedByAlly()) continue;
					}
					if (std::find(alliesToMove.begin(), alliesToMove.end(), otherObj->getID()) == alliesToMove.end()) {
						alliesToMove.push_back(otherObj->getID());
					}
				}
			}
		}
	}
	for (std::vector<ObjectID>::const_iterator it = alliesToMove.begin(); it != alliesToMove.end(); ++it) {
		Object *otherObj = TheGameLogic->findObjectByID(*it);
		if( otherObj && otherObj->getAI() && !otherObj->getAI()->isMoving() )
		{
			if( otherObj->getAI()->isAttacking() )
			{
				continue; // Don't move units that are attacking. [8/14/2003]
			}

			//Kris: Patch 1.01 November 3, 2003
			//Black Lotus exploit fix -- moving while hacking.
			if( otherObj->testStatus( OBJECT_STATUS_IS_USING_ABILITY ) || otherObj->getAI()->isBusy() )
			{
				continue; // Packing or unpacking objects for example
			}

			//DEBUG_LOG(("Moving ally\n"));
			otherObj->getAI()->aiMoveAwayFromUnit(obj, CMD_FROM_AI);
		}
	}
	return true;
}


/**
 * Moves an allied unit out of the path of another unit.
 * Uses A* algorithm.
 */
Path *Pathfinder::getMoveAwayFromPath(Object* obj, Object *otherObj,
											Path *pathToAvoid, Object *otherObj2, Path *pathToAvoid2)
{
	PathProfile pfProfile( PF_MOVEAWAY );
	settleSuspendedSearch();
	beginFlowSearch(NULL);
	if (m_isMapReady == false) return NULL; // Should always be ok.
#if defined _DEBUG || defined _INTERNAL
	Int startTimeMS = Clock_Milliseconds_Coarse();
#endif
	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}
	Bool otherCenter;
	Int otherRadius;
	getRadiusAndCenter(otherObj, otherRadius, otherCenter);

	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;

	m_zoneManager.setAllPassable();

	Bool centerInCell;
	Int radius;
	getRadiusAndCenter(obj, radius, centerInCell);

	DEBUG_ASSERTCRASH(m_openList==NULL && m_closedList == NULL, ("Dangling lists."));

	// determine start cell
	ICoord2D startCellNdx;
	Coord3D startPos = *obj->getPosition();
	if (!centerInCell) {
		startPos.x += PATHFIND_CELL_SIZE_F*0.5f;
		startPos.x += PATHFIND_CELL_SIZE_F*0.5f;
	}
	if (!obj->getAIUpdateInterface()) {
		return NULL; // shouldn't happen, but can't move it without an ai.
	}
	const LocomotorSet& locomotorSet = obj->getAIUpdateInterface()->getLocomotorSet();
	Coord3D corner;
	const Coord3D *begin = wayBegins( locomotorSet.getValidSurfaces(), obj->getLayer(), obj->getPosition(), &corner );		// (G310)
	if (begin == &corner)
		startPos = corner;
	worldToCell(&startPos, &startCellNdx);
	PathfindCell *parentCell = getClippedCell( obj->getLayer(), begin );
	if (parentCell == NULL)
		return NULL;

	m_isTunneling = false;
	if (validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), parentCell ) == false) {
		m_isTunneling = true; // We can't move from our current location.  So relax the constraints.
	}
	
	TCheckMovementInfo info;
	info.cell = startCellNdx;
	info.layer = obj->getLayer();
	info.centerInCell = centerInCell;
	info.radius = radius;
	info.considerTransient = false;
	info.acceptableSurfaces = locomotorSet.getValidSurfaces();
	if (!checkForMovement(obj, info) || info.enemyFixed) {
		m_isTunneling = true; // We can't move from our current location.  So relax the constraints.
	}

	if (!parentCell->allocateInfo(startCellNdx)) {
		return NULL;
	}
	parentCell->startPathfind(NULL);

	// initialize "open" list to contain start cell
	m_openList = parentCell;
	PathfindCell::setOpenListSeed( parentCell );

	// "closed" list is initially empty
	m_closedList = NULL;

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//

	Real boxHalfWidth = radius*PATHFIND_CELL_SIZE_F - (PATHFIND_CELL_SIZE_F/4.0f);
	if (centerInCell) boxHalfWidth+=PATHFIND_CELL_SIZE_F/2;
	boxHalfWidth += otherRadius*PATHFIND_CELL_SIZE_F;
	if (otherCenter) boxHalfWidth+=PATHFIND_CELL_SIZE_F/2;

	while( m_openList != NULL )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = m_openList;
		m_openList = parentCell->removeFromOpenList(m_openList);

		Region2D bounds;
		Coord3D cellCenter;
		adjustCoordToCell(parentCell->getXIndex(), parentCell->getYIndex(), centerInCell, cellCenter, parentCell->getLayer());
		bounds.lo.x = cellCenter.x-boxHalfWidth;
		bounds.lo.y = cellCenter.y-boxHalfWidth;
		bounds.hi.x = cellCenter.x+boxHalfWidth;
		bounds.hi.y = cellCenter.y+boxHalfWidth;
		PathNode *node;
		Bool overlap = false;
		if (obj) {
			if (bounds.lo.x<obj->getPosition()->x && bounds.hi.x>obj->getPosition()->x &&
				bounds.lo.y<obj->getPosition()->y && bounds.hi.y>obj->getPosition()->y)	{
					//overlap = true;
				}
		}
		for( node = pathToAvoid->getFirstNode(); node && node->getNextOptimized(); node = node->getNextOptimized() )	{
			Coord2D start, end;
			start.x = node->getPosition()->x;
			start.y = node->getPosition()->y;
			end.x = node->getNextOptimized()->getPosition()->x;
			end.y = node->getNextOptimized()->getPosition()->y;
			if (LineInRegion(&start, &end, &bounds)) {
				overlap = true;
				break;
			}
		}
		if (otherObj) {
			if (bounds.lo.x<otherObj->getPosition()->x && bounds.hi.x>otherObj->getPosition()->x &&
				bounds.lo.y<otherObj->getPosition()->y && bounds.hi.y>otherObj->getPosition()->y)	{
					//overlap = true;
				}
		}
		if (!overlap && pathToAvoid2) {
			for( node = pathToAvoid2->getFirstNode(); node && node->getNextOptimized(); node = node->getNextOptimized() )	{
				Coord2D start, end;
				start.x = node->getPosition()->x;
				start.y = node->getPosition()->y;
				end.x = node->getNextOptimized()->getPosition()->x;
				end.y = node->getNextOptimized()->getPosition()->y;
				if (LineInRegion(&start, &end, &bounds)) {
					overlap = true;
					break;
				}
			}
		}
		if (!overlap) {
			if (startCellNdx.x == parentCell->getXIndex() && startCellNdx.y == parentCell->getYIndex()) {
				// we didn't move. Always move at least 1 cell. jba.
				overlap = true;
			}
		}
		///@todo - Adjust cost intersecting path - closer to front is more expensive. jba.
		if (!overlap && checkDestination(obj, parentCell->getXIndex(), parentCell->getYIndex(), 
				parentCell->getLayer(), radius, centerInCell)) {
			// success - found a path to the goal
			if (false && TheGlobalData->m_debugAI)
				debugShowSearch(true);
			m_isTunneling = false;
			// construct and return path
			Path *newPath = buildActualPath( obj, locomotorSet.getValidSurfaces(), obj->getPosition(), parentCell, centerInCell, false);
			cleanOpenAndClosedLists();
			parentCell->releaseInfo();
			return newPath;
		}	
		// put parent cell onto closed list - its evaluation is finished
		m_closedList = parentCell->putOnClosedList( m_closedList );

		// Check to see if we can change layers in this cell.
		checkChangeLayers(parentCell);

		examineNeighboringCells(parentCell, NULL, locomotorSet, isHuman, centerInCell, radius, startCellNdx, obj, NO_ATTACK);

	}

#if defined _DEBUG || defined _INTERNAL
	debugShowSearch(true);
	DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
	DEBUG_LOG(("getMoveAwayFromPath pathfind failed  -- "));
	DEBUG_LOG(("Unit '%s', time %f\n", obj->getTemplate()->getName().str(), (Clock_Milliseconds_Coarse()-startTimeMS)/1000.0f));
#endif
	m_isTunneling = false;
	cleanOpenAndClosedLists();
	parentCell->releaseInfo();
	return NULL;
}



/** Patch to the exiting path from the current position, either because we became blocked, 
  or because we had to move off the path to avoid other units. */
Path *Pathfinder::patchPath( const Object *obj, const LocomotorSet& locomotorSet, 
		Path *originalPath, Bool blocked )
{
	PathProfile pfProfile( PF_PATCH );
	settleSuspendedSearch();
	beginFlowSearch(obj);
	//CRCDEBUG_LOG(("Pathfinder::patchPath()\n"));
#if defined _DEBUG || defined _INTERNAL
	Int startTimeMS = Clock_Milliseconds_Coarse();
#endif
	if (originalPath==NULL) return NULL;
	Bool centerInCell;
	Int radius;
	getRadiusAndCenter(obj, radius, centerInCell);
	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}

	m_zoneManager.setAllPassable();

	DEBUG_ASSERTCRASH(m_openList==NULL && m_closedList == NULL, ("Dangling lists."));

	enum {CELL_LIMIT = 2000}; // max cells to examine.
	Int cellCount = 0;
		 
	Coord3D currentPosition = *obj->getPosition();

	// determine start cell
	ICoord2D startCellNdx;
	Coord3D startPos = *obj->getPosition();
	if (!centerInCell) {
		startPos.x += PATHFIND_CELL_SIZE_F*0.5f;
		startPos.x += PATHFIND_CELL_SIZE_F*0.5f;
	}
	Coord3D corner;
	if (wayBegins( locomotorSet.getValidSurfaces(), obj->getLayer(), obj->getPosition(), &corner ) == &corner)		// (G310)
		startPos = currentPosition = corner;
	worldToCell(&startPos, &startCellNdx);
	//worldToCell(obj->getPosition(), &startCellNdx);
	PathfindCell *parentCell = getClippedCell( obj->getLayer(), &currentPosition); 
	if (parentCell == NULL)
		return NULL;
	if (!obj->getAIUpdateInterface()) {
		return NULL; // shouldn't happen, but can't move it without an ai.
	}

	m_isTunneling = false;
	
	if (!parentCell->allocateInfo(startCellNdx)) {
		return NULL;
	}
	parentCell->startPathfind( NULL);

	// initialize "open" list to contain start cell
	m_openList = parentCell;
	PathfindCell::setOpenListSeed( parentCell );

	// "closed" list is initially empty
	m_closedList = NULL;

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//

#if defined _DEBUG || defined _INTERNAL
	extern void addIcon(const Coord3D *pos, Real width, Int numFramesDuration, RGBColor color);
	if (TheGlobalData->m_debugAI) 
	{
		RGBColor color;
		color.setFromInt(0);
		addIcon(NULL, 0,0,color);
	}
#endif

	PathNode *startNode;
	Coord3D goalPos = *originalPath->getLastNode()->getPosition();
	Real goalDeltaSqr = sqr(goalPos.x-currentPosition.x) + sqr(goalPos.y - currentPosition.y);
	for( startNode = originalPath->getLastNode(); startNode != originalPath->getFirstNode(); startNode = startNode->getPrevious() )	{
		ICoord2D cellCoord;
		worldToCell(startNode->getPosition(), &cellCoord);
		TCheckMovementInfo info;
		info.cell = cellCoord;
		info.layer = startNode->getLayer();
		info.centerInCell = centerInCell;
		info.radius = radius;
		info.considerTransient = blocked;
		info.acceptableSurfaces = locomotorSet.getValidSurfaces();
#if defined _DEBUG || defined _INTERNAL
		if (TheGlobalData->m_debugAI) {
			RGBColor color;
			color.setFromInt(0);
			color.green = 1;
			addIcon(startNode->getPosition(), PATHFIND_CELL_SIZE_F*0.5f, 100, color);
		}
#endif
		Int dx = cellCoord.x-startCellNdx.x;
		Int dy = cellCoord.y-startCellNdx.y;
		if (dx<-2 || dx>2) info.considerTransient = false;
		if (dy<-2 || dy>2) info.considerTransient = false;
		if (!checkForMovement(obj, info)) {
			break;
		}
		if (info.allyFixedCount || info.enemyFixed) {
			break;	// Don't patch through cells that are occupied.
		}	
		Real curSqr = sqr(startNode->getPosition()->x-currentPosition.x) + sqr(startNode->getPosition()->y - currentPosition.y);
		if (curSqr < goalDeltaSqr) {
			goalPos = *startNode->getPosition();
			goalDeltaSqr = curSqr;
		}

	}	
	if (startNode == originalPath->getLastNode()) {
		parentCell->releaseInfo();
		return NULL; // no open nodes.
	}
	PathfindCell *candidateGoal;
	candidateGoal = getCell(LAYER_GROUND, &goalPos); // just using for cost estimates.
	ICoord2D goalCellNdx;
	worldToCell(&goalPos, &goalCellNdx);
	if (!candidateGoal->allocateInfo(goalCellNdx)) {
		parentCell->releaseInfo();
		return NULL;
	}

	while( m_openList != NULL )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = m_openList;
		m_openList = parentCell->removeFromOpenList(m_openList);

		Coord3D cellCenter;
		adjustCoordToCell(parentCell->getXIndex(), parentCell->getYIndex(), centerInCell, cellCenter, parentCell->getLayer());
		PathNode *matchNode;
		Bool found = false;
		for( matchNode = originalPath->getLastNode(); matchNode != startNode; matchNode = matchNode->getPrevious() )	{
			if (cellCenter.x == matchNode->getPosition()->x && cellCenter.y == matchNode->getPosition()->y)	{
				found = true;
				break;
			}
		}
		if (found ) {
			// success - found a path to the goal
			if ( TheGlobalData->m_debugAI)
				debugShowSearch(true);
			m_isTunneling = false;
			// construct and return path
			Path *path = newInstance(Path);
			PathNode *node;
			for( node = originalPath->getLastNode(); node != matchNode; node = node->getPrevious() )	{	
				path->prependNode(node->getPosition(), node->getLayer());
			}
			prependCells(path, obj->getPosition(), parentCell, centerInCell, locomotorSet.getValidSurfaces());

			// cleanup the path by checking line of sight
			path->optimize(obj, locomotorSet.getValidSurfaces(), blocked);
			cleanOpenAndClosedLists();
			parentCell->releaseInfo();
			candidateGoal->releaseInfo();

			return path;
		}	
		// put parent cell onto closed list - its evaluation is finished
		m_closedList = parentCell->putOnClosedList( m_closedList );

		if (cellCount < CELL_LIMIT) {
			// Check to see if we can change layers in this cell.
			checkChangeLayers(parentCell); 
			cellCount += examineNeighboringCells(parentCell, NULL, locomotorSet, isHuman, centerInCell, radius, startCellNdx, obj, NO_ATTACK);
		}
	}

#if defined _DEBUG || defined _INTERNAL
	DEBUG_LOG(("%d ", TheGameLogic->getFrame()));
	DEBUG_LOG(("patchPath Pathfind failed  -- "));
	DEBUG_LOG(("Unit '%s', time %f\n", obj->getTemplate()->getName().str(), (Clock_Milliseconds_Coarse()-startTimeMS)/1000.0f));
	if (TheGlobalData->m_debugAI) {
		debugShowSearch(true);
	}
#endif
	m_isTunneling = false;
	cleanOpenAndClosedLists();
	parentCell->releaseInfo();
	candidateGoal->releaseInfo();
	return NULL;
}


/** Find a short, valid path to a location that obj can attack victim from.  */
Path *Pathfinder::findAttackPath( const Object *obj, const LocomotorSet& locomotorSet, const Coord3D *from,
		const Object *victim, const Coord3D* victimPos, const Weapon *weapon ) 
{
	PathProfile pfProfile( PF_ATTACK );
	settleSuspendedSearch();
	beginFlowSearch(NULL);		// "where can I shoot from" is not a movement route
	// (G105) rules generation 15: the turn running now may have had this very search run on another core
	if (m_psApply != NULL) {
		Path *answer = NULL;
		if (takePrecomputedAttack(obj, locomotorSet, from, victim, victimPos, weapon, &answer))
			return answer;
	}
	/*
	CRCDEBUG_LOG(("Pathfinder::findAttackPath() for object %d (%s)\n", obj->getID(), obj->getTemplate()->getName().str()));
	XferCRC xferCRC;
	xferCRC.open("lightCRC");
	xferCRC.xferSnapshot((Object *)obj);
	xferCRC.close();
	CRCDEBUG_LOG(("obj CRC is %X\n", xferCRC.getCRC()));
	if (from)
	{
		CRCDEBUG_LOG(("from: (%g,%g,%g) (%X,%X,%X)\n",
			from->x, from->y, from->z,
			AS_INT(from->x), AS_INT(from->y), AS_INT(from->z)));
	}
	if (victim)
	{
		CRCDEBUG_LOG(("victim is %d (%s)\n", victim->getID(), victim->getTemplate()->getName().str()));
		XferCRC xferCRC;
		xferCRC.open("lightCRC");
		xferCRC.xferSnapshot((Object *)victim);
		xferCRC.close();
		CRCDEBUG_LOG(("victim CRC is %X\n", xferCRC.getCRC()));
	}
	if (victimPos)
	{
		CRCDEBUG_LOG(("from: (%g,%g,%g) (%X,%X,%X)\n",
			victimPos->x, victimPos->y, victimPos->z,
			AS_INT(victimPos->x), AS_INT(victimPos->y), AS_INT(victimPos->z)));
	}
	*/
	if (m_isMapReady == false) return NULL; // Should always be ok.
#if defined _DEBUG || defined _INTERNAL
//	Int startTimeMS = ::GetTickCount();
#endif

	Bool isCrusher = obj ? obj->getCrusherLevel() > 0 : false;
	Int radius;
	Bool centerInCell;
	getRadiusAndCenter(obj, radius, centerInCell);

	// Quick check:  See if moving couple of cells towards the victim will work.
	{
		Coord3D curPos = *obj->getPosition();
		Coord3D goalPos = victim?*victim->getPosition():*victimPos;
		const Bool noWallUp = ( locomotorSet.getValidSurfaces() & LOCOMOTORSURFACE_NO_WALL_UP ) != 0 && obj->getLayer() == LAYER_GROUND;
		Coord3D delta;
		delta.set(goalPos.x-curPos.x, goalPos.y-curPos.y, 0);
		delta.normalize();
		delta.x *= PATHFIND_CELL_SIZE_F;
		delta.y *= PATHFIND_CELL_SIZE_F;
		Int i;
		for (i=1; i<10; i++) {
			Coord3D testPos = curPos;
			testPos.x += delta.x*i*0.5f;
			testPos.y += delta.y*i*0.5f;

			ICoord2D cellNdx;
			worldToCell(&testPos, &cellNdx);
			PathfindCell *aCell = getCell(obj->getLayer(), cellNdx.x, cellNdx.y);
			if (aCell==NULL) break;
			if (!validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), aCell )) {
				break;
			}
			if (!checkDestination(obj, cellNdx.x, cellNdx.y, obj->getLayer(), radius, centerInCell)) {
				break;
			}
			if (noWallUp && climbsOnWay( &curPos, &testPos ))
				break;		// (G310)
			if (weapon->isGoalPosWithinAttackRange(obj, &testPos, victim, victimPos)) {
				if (!isAttackViewBlockedByObstacle(obj, testPos, victim, *victimPos)) {
					// return path.
					if (pfOnWorker())
						return workerRecordQuickPath(&curPos, &testPos, obj->getLayer());		// (G105) made on the logic thread
					Path *path = newInstance(Path);
					path->prependNode( &testPos, obj->getLayer() );
					path->prependNode( &curPos, obj->getLayer() );
					path->getFirstNode()->setNextOptimized(path->getFirstNode()->getNext());
					if (TheGlobalData->m_debugAI==AI_DEBUG_PATHS) {
						setDebugPath(path);
					}
					return path;
				}
			}
		}
	}



	const Int ATTACK_CELL_LIMIT = 2500; // this is a rather expensive operation, so limit the search.

	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}
	m_zoneManager.clearPassableFlags();
	// full map, as it always effectively was (see the note in findClosestPath): an attack path
	// confined to a wrong corridor would fail outright and the unit would refuse to approach
	Path *hPat = NULL;	// was findClosestHierarchicalPath(isHuman, locomotorSet, from, victimPos, isCrusher)
	if (hPat) {
		if (hPat != PF_WORKER_PATH) hPat->deleteInstance();	// (G81) a worker's corridor has no path
	}	else {
		m_zoneManager.setAllPassable();
	}

	Int cellCount = 0;
	m_lastAttackCells = m_lastAttackInRange = m_lastAttackLOS = 0;		// (G113h) diagnostics
	m_lastAttackLOSTicks = 0;

	DEBUG_ASSERTCRASH(m_openList==NULL && m_closedList == NULL, ("Dangling lists."));

	Int attackDistance = weapon->getAttackDistance(obj, victim, victimPos);
	attackDistance += 3*PATHFIND_CELL_SIZE;

		// determine start cell
	ICoord2D startCellNdx;
	Coord3D corner;
	Coord3D objPos = *wayBegins( locomotorSet.getValidSurfaces(), obj->getLayer(), obj->getPosition(), &corner );		// (G310)
	// since worldtocell truncates, add.
	if (centerInCell) {
		objPos.x += PATHFIND_CELL_SIZE_F/2.0f;
		objPos.y += PATHFIND_CELL_SIZE_F/2.0f;
	}	
	worldToCell(&objPos, &startCellNdx);
	PathfindCell *parentCell = getClippedCell( obj->getLayer(), &objPos ); 
	if (parentCell == NULL)
		return NULL;
	if (!obj->getAIUpdateInterface()) {
		return NULL; // shouldn't happen, but can't move it without an ai.
	}
	const PathfindCell *startCell = parentCell;

	if (!parentCell->allocateInfo(startCellNdx)) {
		return NULL;
	}
	parentCell->startPathfind(NULL);

	// determine start cell
	ICoord2D victimCellNdx;
	worldToCell(victim ? victim->getPosition() : victimPos, &victimCellNdx);

	// determine goal cell
	PathfindCell *goalCell = getCell( LAYER_GROUND, victimCellNdx.x, victimCellNdx.y );
	if (goalCell == NULL)
		return NULL;

 	if (!goalCell->allocateInfo(victimCellNdx)) {
		parentCell->releaseInfo();
		return NULL;
	}

	// initialize "open" list to contain start cell
	m_openList = parentCell;
	PathfindCell::setOpenListSeed( parentCell );

	// "closed" list is initially empty
	m_closedList = NULL;

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//

	PathfindCell *closestCell = NULL;
	Real closestDistanceSqr = FLT_MAX;
	Bool checkLOS = false;
	if (!victim) {
		checkLOS = true;
	}
	if (victim && !victim->isSignificantlyAboveTerrain()) {
		checkLOS = true;
	}
	
	while( m_openList != NULL )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = m_openList;
		m_openList = parentCell->removeFromOpenList(m_openList);

		Coord3D cellCenter;
		adjustCoordToCell(parentCell->getXIndex(), parentCell->getYIndex(), centerInCell, cellCenter, parentCell->getLayer());
		++m_lastAttackCells;		// (G113h) diagnostics

		///@todo - Adjust cost intersecting path - closer to front is more expensive. jba.
		if (weapon->isGoalPosWithinAttackRange(obj, &cellCenter, victim, victimPos) && 
			checkDestination(obj, parentCell->getXIndex(), parentCell->getYIndex(), 
				parentCell->getLayer(), radius, centerInCell)) {
			++m_lastAttackInRange;		// (G113h) diagnostics
			// check line of sight.
			Bool viewBlocked = false;
			if (checkLOS) 
			{
				const Int64 losStart = Clock_Ticks();		// (G113h) diagnostics
				viewBlocked = isAttackViewBlockedByObstacle(obj, cellCenter, victim, *victimPos);
				m_lastAttackLOSTicks += Clock_Ticks() - losStart;
				++m_lastAttackLOS;
			}
			if (startCell == parentCell) {
				// We never want to accept our starting cell.
				// If we could attack from there, we wouldn't be calling
				// FindAttackPath.  Usually happens cause the cell is valid for attack, but
				// a point near the cell center isn't, and that happens to be where the 
				// attacker is standing, and it's too close to move to.
				viewBlocked = true;
			} else {
				// If through some unfortunate rounding, we end up moving near ourselves, 
				// don't want it.
				Coord3D cellPos;
				adjustCoordToCell(parentCell->getXIndex(), parentCell->getYIndex(), centerInCell, cellPos, parentCell->getLayer());
				Real dx = (cellPos.x - objPos.x);
				Real dy = (cellPos.y - objPos.y);
				if (sqr(dx) + sqr(dy) < sqr(PATHFIND_CELL_SIZE_F*0.5f)) {
					viewBlocked = true;
				}
			}
			if (!viewBlocked) 
			{ 
				// success - found a path to the goal
				Bool show = TheGlobalData->m_debugAI;
	#ifdef INTENSE_DEBUG
				Int count = 0;
				PathfindCell *cur;
				for (cur = m_closedList; cur; cur=cur->getNextOpen()) {
					count++;
				}
				if (count>1000) {
					show = true;
					DEBUG_LOG(("FAP cells %d obj %s %x\n", count, obj->getTemplate()->getName().str(), obj));
	#ifdef STATE_MACHINE_DEBUG
					if( obj->getAIUpdateInterface() )
					{
						DEBUG_LOG(("State %s\n",  obj->getAIUpdateInterface()->getCurrentStateName().str()));
					}
	#endif
					TheScriptEngine->AppendDebugMessage("Big Attack path", false);
				}
	#endif
				if (show)
					debugShowSearch(true);
	#if defined _DEBUG || defined _INTERNAL
				//DEBUG_LOG(("Attack path took %d cells, %f sec\n", cellCount, (::GetTickCount()-startTimeMS)/1000.0f));
	#endif
				// put parent cell onto closed list - its evaluation is finished
				m_closedList = parentCell->putOnClosedList( m_closedList );
				// construct and return path
				if (obj->isKindOf(KINDOF_VEHICLE)) {
					// Strip backwards.
					PathfindCell *lastBlocked = NULL;
					PathfindCell *cur = parentCell;
					Bool useLargeRadius = false;
					Int cellLimit = 12; // Magic number, yes I know - jba.   It is about 4 * size of an average vehicle width (3 cells) [8/15/2003]
					while (cur) {
						cellLimit--;
						if (cellLimit<0) {
							break;
						}
						TCheckMovementInfo info;
						info.cell.x = cur->getXIndex();
						info.cell.y = cur->getYIndex();
						info.layer = cur->getLayer();
						if (useLargeRadius) {
							info.centerInCell = centerInCell;
							info.radius = radius;
						} else {
							info.centerInCell = true;
							info.radius = 0;
						}
						info.considerTransient = false;
						info.acceptableSurfaces = locomotorSet.getValidSurfaces();
						PathfindCell	*cell = getCell(info.layer,info.cell.x,info.cell.y);
						Bool unitIdle = false;
						if (cell) {
							ObjectID posUnit = cell->getPosUnit();
							Object *unit = TheGameLogic->findObjectByID(posUnit);
							if (unit && unit->getAI() && unit->getAI()->isIdle()) {
								unitIdle = true;
							}
						}
						Bool checkMovement = checkForMovement(obj, info);
						Bool blockedByEnemy = info.enemyFixed;
						Bool blockedByAllies = info.allyFixedCount || info.allyGoal;
						if (unitIdle) {
							// If the unit present is idle, it doesn't block allies. [8/18/2003]
							blockedByAllies = false;
						}
						

						if (!checkMovement || blockedByEnemy || blockedByAllies) {							
							lastBlocked = cur;
							useLargeRadius = true;
						} else {
							useLargeRadius = false;
						}
						cur = cur->getParentCell();
					}
					if (lastBlocked) {
						parentCell = lastBlocked;
						if (lastBlocked->getParentCell()) {
							parentCell = lastBlocked->getParentCell();
						} 
					}
				}
				Path *path = buildActualPath( obj, locomotorSet.getValidSurfaces(), obj->getPosition(), parentCell, centerInCell, false);
				cleanOpenAndClosedLists();
				parentCell->releaseInfo();
				goalCell->releaseInfo();
				return path;
			}
		}	
		if (checkDestination(obj, parentCell->getXIndex(), parentCell->getYIndex(), 
																parentCell->getLayer(), radius, centerInCell)) {
			if (validMovementPosition( isCrusher, locomotorSet.getValidSurfaces(), parentCell )) {
				Real dx = IABS(victimCellNdx.x-parentCell->getXIndex());
				Real dy = IABS(victimCellNdx.y-parentCell->getYIndex());
				Real distSqr = dx*dx+dy*dy;
				if (distSqr < closestDistanceSqr) {
					closestCell = parentCell;
					closestDistanceSqr = distSqr;
				}
			}
		}

		// put parent cell onto closed list - its evaluation is finished
		m_closedList = parentCell->putOnClosedList( m_closedList );

		if (cellCount < ATTACK_CELL_LIMIT) {
				// Check to see if we can change layers in this cell.
			checkChangeLayers(parentCell);
			cellCount += examineNeighboringCells(parentCell, goalCell, locomotorSet, isHuman, centerInCell, 
				radius, startCellNdx, obj, attackDistance);
		}

	}

#ifdef INTENSE_DEBUG
	DEBUG_LOG(("obj %s %x\n", obj->getTemplate()->getName().str(), obj));
#ifdef STATE_MACHINE_DEBUG
	if( obj->getAIUpdateInterface() )
	{
		DEBUG_LOG(("State %s\n",  obj->getAIUpdateInterface()->getCurrentStateName().str()));
	}
#endif
	debugShowSearch(true);
	TheScriptEngine->AppendDebugMessage("Overflowed attack path", false);
#endif
#if 0
	if (closestCell) {
		// construct and return path
		Path *path = buildActualPath( obj, locomotorSet, obj->getPosition(), closestCell, centerInCell, false);
		cleanOpenAndClosedLists();
		return path;
	}
#if defined _DEBUG || defined _INTERNAL
	DEBUG_LOG(("%d (%d cells)", TheGameLogic->getFrame(), cellCount));
	DEBUG_LOG(("Attack Pathfind failed from (%f,%f) to (%f,%f) -- \n", from->x, from->y, victim->getPosition()->x, victim->getPosition()->y));
	DEBUG_LOG(("Unit '%s', attacking '%s' time %f\n", obj->getTemplate()->getName().str(),  victim->getTemplate()->getName().str(), (Clock_Milliseconds_Coarse()-startTimeMS)/1000.0f));
#endif
#endif
#ifdef DUMP_PERF_STATS
	TheGameLogic->incrementOverallFailedPathfinds();
#endif
	m_isTunneling = false;
	cleanOpenAndClosedLists();
	parentCell->releaseInfo();
	goalCell->releaseInfo();
	return NULL;
}

/** Find a short, valid path to a location that is safe from the repulsors.  */
Path *Pathfinder::findSafePath( const Object *obj, const LocomotorSet& locomotorSet, 
		const Coord3D *from, const Coord3D* repulsorPos1, const Coord3D* repulsorPos2, Real repulsorRadius) 
{
	PathProfile pfProfile( PF_SAFE );
	settleSuspendedSearch();
	beginFlowSearch(NULL);		// running away prices danger, not traffic
	//CRCDEBUG_LOG(("Pathfinder::findSafePath()\n"));
	if (m_isMapReady == false) return NULL; // Should always be ok.
#if defined _DEBUG || defined _INTERNAL
//	Int startTimeMS = ::GetTickCount();
#endif

	const Int MAX_CELLS = 2000; // this is a rather expensive operation, so limit the search.

	Bool centerInCell;
	Int radius;
	getRadiusAndCenter(obj, radius, centerInCell);
	Real repulsorDistSqr = repulsorRadius*repulsorRadius;
	Int cellCount = 0;
	Bool isHuman = true;
	if (obj && obj->getControllingPlayer() && (obj->getControllingPlayer()->getPlayerType()==PLAYER_COMPUTER)) {
		isHuman = false; // computer gets to cheat.
	}

	DEBUG_ASSERTCRASH(m_openList==NULL && m_closedList == NULL, ("Dangling lists."));
	// create unique "mark" values for open and closed cells for this pathfind invocation

	m_zoneManager.setAllPassable();
	// determine start cell
	ICoord2D startCellNdx;
	Coord3D corner;
	const Coord3D *begin = wayBegins( locomotorSet.getValidSurfaces(), obj->getLayer(), obj->getPosition(), &corner );		// (G310)
	worldToCell(begin, &startCellNdx);
	PathfindCell *parentCell = getClippedCell( obj->getLayer(), begin );
	if (parentCell == NULL)
		return NULL;
	if (!obj->getAIUpdateInterface()) {
		return NULL; // shouldn't happen, but can't move it without an ai.
	}
	if (!parentCell->allocateInfo(startCellNdx)) {
		return NULL;
	}
	parentCell->startPathfind( NULL);

	// initialize "open" list to contain start cell
	m_openList = parentCell;
	PathfindCell::setOpenListSeed( parentCell );

	// "closed" list is initially empty
	m_closedList = NULL;

	//
	// Continue search until "open" list is empty, or
	// until goal is found.
	//

	Real farthestDistanceSqr = 0;

	while( m_openList != NULL )
	{
		// take head cell off of open list - it has lowest estimated total path cost
		parentCell = m_openList;
		m_openList = parentCell->removeFromOpenList(m_openList);

		Coord3D cellCenter;
		adjustCoordToCell(parentCell->getXIndex(), parentCell->getYIndex(), centerInCell, cellCenter, parentCell->getLayer());

		///@todo - Adjust cost intersecting path - closer to front is more expensive. jba.
		Real dx = cellCenter.x-repulsorPos1->x;
		Real dy = cellCenter.y-repulsorPos1->y;
		Bool ok = false;
		Real distSqr = dx*dx+dy*dy;
		dx = cellCenter.x-repulsorPos2->x;
		dy = cellCenter.y-repulsorPos2->y;
		Real distSqr2 = dx*dx+dy*dy;
		if (distSqr2<distSqr) {
			distSqr = distSqr2;
		}
		if (distSqr>repulsorDistSqr) {
			ok = true;
		}
		if (m_openList == NULL && cellCount>0) {
			ok = true; // exhausted the search space, just take the last cell.
		}
		if (distSqr > farthestDistanceSqr) {
			farthestDistanceSqr = distSqr;
			if (cellCount > MAX_CELLS) {
#ifdef INTENSE_DEBUG
				DEBUG_LOG(("Took intermediate path, dist %f, goal dist %f\n", sqrt(farthestDistanceSqr), repulsorRadius));
#endif
				ok = true; // Already a big search, just take this one.
			}
		}
		if ( ok && 
			checkDestination(obj, parentCell->getXIndex(), parentCell->getYIndex(), 
				parentCell->getLayer(), radius, centerInCell)) {
			// success - found a path to the goal
			Bool show = TheGlobalData->m_debugAI;
#ifdef INTENSE_DEBUG
			Int count = 0;
			PathfindCell *cur;
			for (cur = m_closedList; cur; cur=cur->getNextOpen()) {
				count++;
			}
			if (count>2000) {
				show = true;
				DEBUG_LOG(("cells %d obj %s %x\n", count, obj->getTemplate()->getName().str(), obj));
#ifdef STATE_MACHINE_DEBUG
				if( obj->getAIUpdateInterface() )
				{
					DEBUG_LOG(("State %s\n",  obj->getAIUpdateInterface()->getCurrentStateName().str()));
				}
#endif
				TheScriptEngine->AppendDebugMessage("Big Safe path", false);
			}
#endif
			if (show)
				debugShowSearch(true);
#if defined _DEBUG || defined _INTERNAL
			//DEBUG_LOG(("Attack path took %d cells, %f sec\n", cellCount, (::GetTickCount()-startTimeMS)/1000.0f));
#endif
			// construct and return path
			Path *path = buildActualPath( obj, locomotorSet.getValidSurfaces(), obj->getPosition(), parentCell, centerInCell, false);
			cleanOpenAndClosedLists();
			parentCell->releaseInfo();
			return path;
		}	

		// put parent cell onto closed list - its evaluation is finished
		m_closedList = parentCell->putOnClosedList( m_closedList );

		// Check to see if we can change layers in this cell.
		checkChangeLayers(parentCell);

		cellCount += examineNeighboringCells(parentCell, NULL, locomotorSet, isHuman, centerInCell, radius, startCellNdx, obj, NO_ATTACK);

	}

#ifdef INTENSE_DEBUG
	DEBUG_LOG(("obj %s %x count %d\n", obj->getTemplate()->getName().str(), obj, cellCount));
#ifdef STATE_MACHINE_DEBUG
	if( obj->getAIUpdateInterface() )
	{
		DEBUG_LOG(("State %s\n",  obj->getAIUpdateInterface()->getCurrentStateName().str()));
	}
#endif
	TheScriptEngine->AppendDebugMessage("Overflowed Safe path", false);
#endif
#if 0
#if defined _DEBUG || defined _INTERNAL
	DEBUG_LOG(("%d (%d cells)", TheGameLogic->getFrame(), cellCount));
	DEBUG_LOG(("Attack Pathfind failed from (%f,%f) to (%f,%f) -- \n", from->x, from->y, victim->getPosition()->x, victim->getPosition()->y));
	DEBUG_LOG(("Unit '%s', attacking '%s' time %f\n", obj->getTemplate()->getName().str(),  victim->getTemplate()->getName().str(), (Clock_Milliseconds_Coarse()-startTimeMS)/1000.0f));
#endif
#endif
#ifdef DUMP_PERF_STATS
	TheGameLogic->incrementOverallFailedPathfinds();
#endif
	m_isTunneling = false;
	cleanOpenAndClosedLists();
	parentCell->releaseInfo();
	return NULL;
}

//-----------------------------------------------------------------------------
void Pathfinder::crc( Xfer *xfer )
{
	CRCDEBUG_LOG(("Pathfinder::crc() on frame %d\n", TheGameLogic->getFrame()));
	CRCDEBUG_LOG(("beginning CRC: %8.8X\n", ((XferCRC *)xfer)->getCRC()));

	xfer->xferUser( &m_extent, sizeof(IRegion2D) );
	CRCDEBUG_LOG(("m_extent: %8.8X\n", ((XferCRC *)xfer)->getCRC()));

	xfer->xferBool( &m_isMapReady );
	CRCDEBUG_LOG(("m_isMapReady: %8.8X\n", ((XferCRC *)xfer)->getCRC()));
	xfer->xferBool( &m_isTunneling );
	CRCDEBUG_LOG(("m_isTunneling: %8.8X\n", ((XferCRC *)xfer)->getCRC()));

	Int obsolete1 = 0;
	xfer->xferInt( &obsolete1 );

	xfer->xferUser(&m_ignoreObstacleID, sizeof(ObjectID));
	CRCDEBUG_LOG(("m_ignoreObstacleID: %8.8X\n", ((XferCRC *)xfer)->getCRC()));

	xfer->xferUser(m_queuedPathfindRequests, sizeof(ObjectID)*PATHFIND_QUEUE_LEN);
	CRCDEBUG_LOG(("m_queuedPathfindRequests: %8.8X\n", ((XferCRC *)xfer)->getCRC()));
	xfer->xferInt(&m_queuePRHead);
	CRCDEBUG_LOG(("m_queuePRHead: %8.8X\n", ((XferCRC *)xfer)->getCRC()));
	xfer->xferInt(&m_queuePRTail);
	CRCDEBUG_LOG(("m_queuePRTail: %8.8X\n", ((XferCRC *)xfer)->getCRC()));

	xfer->xferInt(&m_numWallPieces);
	CRCDEBUG_LOG(("m_numWallPieces: %8.8X\n", ((XferCRC *)xfer)->getCRC()));
	// this used to loop MAX_WALL_PIECES times over &m_wallPieces[MAX_WALL_PIECES], which is one past
	// the end of the array and lands on m_numWallPieces - so the crc covered that member 128 times
	// and the wall pieces not at all.
	xfer->xferUser(m_wallPieces, sizeof(m_wallPieces));
	CRCDEBUG_LOG(("m_wallPieces: %8.8X\n", ((XferCRC *)xfer)->getCRC()));

	xfer->xferReal(&m_wallHeight);
	CRCDEBUG_LOG(("m_wallHeight: %8.8X\n", ((XferCRC *)xfer)->getCRC()));
	xfer->xferInt(&m_cumulativeCellsAllocated);
	CRCDEBUG_LOG(("m_cumulativeCellsAllocated: %8.8X\n", ((XferCRC *)xfer)->getCRC()));

}  // end crc

//-----------------------------------------------------------------------------
void Pathfinder::xfer( Xfer *xfer )
{

	// version
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

}  // end xfer

//-----------------------------------------------------------------------------
void Pathfinder::loadPostProcess( void )
{

}  // end loadPostProcess

//-----------------------------------------------------------------------------
/** 2026-11-20: a load builds the zones with the map before the objects were put back on it,
	* and the objects only mark them for a recalculation seconds later, which the game that was saved
	* never did.  Worked out now from the map as it stands, and the clock put back as it was saved. */
void Pathfinder::restoreZonesAfterLoad( UnsignedInt zoneClock )
{
	m_zoneManager.calculateZones( m_map, m_layers, m_extent );
	m_zoneManager.setNextFrameToCalculateZones( zoneClock );
}

//-----------------------------------------------------------------------------
PathfindCell *Pathfinder::getRawLayerCell( Int layer, Int x, Int y )
{
	if( layer == LAYER_GROUND )
	{
		if( m_map == NULL || x < m_extent.lo.x || x > m_extent.hi.x || y < m_extent.lo.y || y > m_extent.hi.y )
			return NULL;
		return &m_map[ x ][ y ];
	}
	if( layer <= LAYER_GROUND || layer > LAYER_LAST )
		return NULL;
	Int x0, y0, width, height;
	if( !m_layers[ layer ].getCellBounds( &x0, &y0, &width, &height ) )
		return NULL;
	return m_layers[ layer ].getCell( x, y );
}

//-----------------------------------------------------------------------------
void Pathfinder::xferUnitMarks( Xfer *xfer )
{
	LogicThread::finishBetweenTicks();		// (G129) before anything of it is written down or put back
	XferVersion currentVersion = 2;	// 2: 2026-11-22 (v143): the cells holding a search record between searches
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	if( xfer->getXferMode() != XFER_LOAD )
	{
		/* 2026-11-23 (Multi-Core 11): the marked cells and the cells holding a search record found in one
			 walk of the cells, where there were two, into lists this thread keeps: the same two lists in the same
			 order (layer, then x, then y), written as before.  The game stands still while it is saved. */
		static thread_local std::vector<SavedUnitMark> *t_marks = NULL;
		static thread_local std::vector<SavedInfoCell> *t_infos = NULL;
		static thread_local std::vector<SavedUnitCells> *t_units = NULL;
		if( t_marks == NULL )
		{
			t_marks = new std::vector<SavedUnitMark>();		// kept for the thread's life, their room used again
			t_infos = new std::vector<SavedInfoCell>();
			t_units = new std::vector<SavedUnitCells>();
		}
		std::vector<SavedUnitMark> &marks = *t_marks;
		std::vector<SavedInfoCell> &infos = *t_infos;
		marks.clear();
		infos.clear();
		for( Int layer = LAYER_GROUND; layer <= LAYER_LAST; ++layer )
		{
			Int x0 = m_extent.lo.x, y0 = m_extent.lo.y;
			Int width = m_extent.hi.x - m_extent.lo.x + 1, height = m_extent.hi.y - m_extent.lo.y + 1;
			if( layer == LAYER_GROUND )
			{
				if( m_map == NULL )
					continue;
			}
			else if( !m_layers[ layer ].getCellBounds( &x0, &y0, &width, &height ) )
				continue;
			for( Int x = x0; x < x0 + width; ++x )
			{
				for( Int y = y0; y < y0 + height; ++y )
				{
					PathfindCell *cell = getRawLayerCell( layer, x, y );
					if( cell == NULL )
						continue;
					if( cell->hasUnitMarks() )
					{
						SavedUnitMark mark;
						mark.layer = layer;
						mark.x = x;
						mark.y = y;
						mark.flags = (UnsignedByte)cell->getFlags();
						mark.aircraftGoal = cell->isAircraftGoal();
						mark.goalUnit = cell->getGoalUnit();
						mark.posUnit = cell->getPosUnit();
						mark.goalAircraft = cell->getGoalAircraft();
						marks.push_back( mark );
					}
					/* (v2) Every cell holding a search record that no search has on its lists: the obstacle cells
						 releaseInfo() will not give back, and the marked cells.  A search counts a cell that already
						 has a record as no new cell, so these decide when the frame's cell budget runs out. */
					if( cell->friend_hasIdleInfo() )
					{
						SavedInfoCell one;
						one.layer = layer;
						one.x = x;
						one.y = y;
						cell->friend_getInfoState( one.values );
						infos.push_back( one );
					}
				}
			}
		}
		UnsignedInt count = (UnsignedInt)marks.size();
		xfer->xferUnsignedInt( &count );
		for( size_t i = 0; i < marks.size(); ++i )
		{
			xfer->xferInt( &marks[ i ].layer );
			xfer->xferInt( &marks[ i ].x );
			xfer->xferInt( &marks[ i ].y );
			xfer->xferUnsignedByte( &marks[ i ].flags );
			xfer->xferBool( &marks[ i ].aircraftGoal );
			xfer->xferObjectID( &marks[ i ].goalUnit );
			xfer->xferObjectID( &marks[ i ].posUnit );
			xfer->xferObjectID( &marks[ i ].goalAircraft );
		}

		std::vector<SavedUnitCells> &units = *t_units;
		units.clear();
		for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
		{
			const AIUpdateInterface *ai = obj->getAIUpdateInterface();
			if( ai == NULL )
				continue;
			SavedUnitCells one;
			one.id = obj->getID();
			one.goalCell = *ai->getPathfindGoalCell();
			one.curCell = *ai->getCurPathfindCell();
			one.destinationLayer = (Int)obj->getDestinationLayer();
			units.push_back( one );
		}
		count = (UnsignedInt)units.size();
		xfer->xferUnsignedInt( &count );
		for( size_t i = 0; i < units.size(); ++i )
		{
			xfer->xferObjectID( &units[ i ].id );
			xfer->xferICoord2D( &units[ i ].goalCell );
			xfer->xferICoord2D( &units[ i ].curCell );
			xfer->xferInt( &units[ i ].destinationLayer );
		}

		count = (UnsignedInt)infos.size();
		xfer->xferUnsignedInt( &count );
		for( size_t i = 0; i < infos.size(); ++i )
		{
			xfer->xferInt( &infos[ i ].layer );
			xfer->xferInt( &infos[ i ].x );
			xfer->xferInt( &infos[ i ].y );
			for( Int v = 0; v < 4; ++v )
				xfer->xferUnsignedShort( &infos[ i ].values[ v ] );
		}
	}
	else
	{
		UnsignedInt count = 0;
		xfer->xferUnsignedInt( &count );
		m_loadedUnitMarks.resize( count );
		for( UnsignedInt i = 0; i < count; ++i )
		{
			SavedUnitMark &mark = m_loadedUnitMarks[ i ];
			xfer->xferInt( &mark.layer );
			xfer->xferInt( &mark.x );
			xfer->xferInt( &mark.y );
			xfer->xferUnsignedByte( &mark.flags );
			xfer->xferBool( &mark.aircraftGoal );
			xfer->xferObjectID( &mark.goalUnit );
			xfer->xferObjectID( &mark.posUnit );
			xfer->xferObjectID( &mark.goalAircraft );
		}
		xfer->xferUnsignedInt( &count );
		m_loadedUnitCells.resize( count );
		for( UnsignedInt i = 0; i < count; ++i )
		{
			SavedUnitCells &one = m_loadedUnitCells[ i ];
			xfer->xferObjectID( &one.id );
			xfer->xferICoord2D( &one.goalCell );
			xfer->xferICoord2D( &one.curCell );
			xfer->xferInt( &one.destinationLayer );
		}
		m_loadedInfoCells.clear();
		m_infoCellsLoaded = version >= 2;
		if( version >= 2 )
		{
			xfer->xferUnsignedInt( &count );
			m_loadedInfoCells.resize( count );
			for( UnsignedInt i = 0; i < count; ++i )
			{
				SavedInfoCell &one = m_loadedInfoCells[ i ];
				xfer->xferInt( &one.layer );
				xfer->xferInt( &one.x );
				xfer->xferInt( &one.y );
				for( Int v = 0; v < 4; ++v )
					xfer->xferUnsignedShort( &one.values[ v ] );
			}
		}
		m_unitMarksPending = TRUE;
	}
}

//-----------------------------------------------------------------------------
/** 2026-12-02: the replay trace - every cell marked as an aircraft's goal, and every aircraft's own
	* goal cell, so a run after a load can be laid beside the straight run.  Only writes. */
void Pathfinder::traceAircraftGoals( const char *where )
{
	if( !replayTraceIsOpen() || m_map == NULL )
		return;
	Int count = 0;
	for( Int x = m_extent.lo.x; x <= m_extent.hi.x; ++x )
		for( Int y = m_extent.lo.y; y <= m_extent.hi.y; ++y )
			if( m_map[ x ][ y ].isAircraftGoal() )
				++count;
	replayTrace( "AG %s %d", where, count );
	for( Int x = m_extent.lo.x; x <= m_extent.hi.x; ++x )
		for( Int y = m_extent.lo.y; y <= m_extent.hi.y; ++y )
			if( m_map[ x ][ y ].isAircraftGoal() )
				replayTrace( "ag (%d,%d) %u", x, y, (UnsignedInt)m_map[ x ][ y ].getGoalAircraft() );
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		const AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL || !obj->isKindOf( KINDOF_AIRCRAFT ) )
			continue;
		const ICoord2D *goal = ai->getPathfindGoalCell();
		replayTrace( "agc %u (%d,%d) adj%d ground%d", (UnsignedInt)obj->getID(), goal->x, goal->y,
			(Int)ai->isAircraftThatAdjustsDestination(), (Int)ai->isDoingGroundMovement() );
	}
}

//-----------------------------------------------------------------------------
/** After every object's loadPostProcess, which put each unit back on the map the way EA did: the marks
	* and the units' own cells as they were when the game was saved. */
void Pathfinder::restoreUnitMarksAfterLoad( void )
{
	if( !m_unitMarksPending )
		return;
	m_unitMarksPending = FALSE;

	for( Int layer = LAYER_GROUND; layer <= LAYER_LAST; ++layer )
	{
		Int x0 = m_extent.lo.x, y0 = m_extent.lo.y;
		Int width = m_extent.hi.x - m_extent.lo.x + 1, height = m_extent.hi.y - m_extent.lo.y + 1;
		if( layer == LAYER_GROUND )
		{
			if( m_map == NULL )
				continue;
		}
		else if( !m_layers[ layer ].getCellBounds( &x0, &y0, &width, &height ) )
			continue;
		for( Int x = x0; x < x0 + width; ++x )
		{
			for( Int y = y0; y < y0 + height; ++y )
			{
				PathfindCell *cell = getRawLayerCell( layer, x, y );
				if( cell && cell->hasUnitMarks() )
					cell->clearUnitMarks();
			}
		}
	}

	for( size_t i = 0; i < m_loadedUnitMarks.size(); ++i )
	{
		const SavedUnitMark &mark = m_loadedUnitMarks[ i ];
		PathfindCell *cell = getRawLayerCell( mark.layer, mark.x, mark.y );
		if( cell == NULL )
			continue;
		ICoord2D pos;
		pos.x = mark.x;
		pos.y = mark.y;
		cell->restoreUnitMarks( mark.flags, mark.aircraftGoal, mark.goalUnit, mark.posUnit, mark.goalAircraft, pos );
	}

	for( size_t i = 0; i < m_loadedUnitCells.size(); ++i )
	{
		const SavedUnitCells &one = m_loadedUnitCells[ i ];
		Object *obj = TheGameLogic->findObjectByID( one.id );
		AIUpdateInterface *ai = obj ? obj->getAIUpdateInterface() : NULL;
		if( ai == NULL )
			continue;
		ai->setPathfindGoalCell( one.goalCell );
		ai->setCurPathfindCell( one.curCell );
		obj->setDestinationLayer( (PathfindLayerEnum)one.destinationLayer );
	}

	/* (v143) The search records as the save had them: a record the saved game did not have goes back
		 (the obstacle cells the objects' own load marked and releaseInfo() kept), then every saved one is
		 made again with its numbers.  An older save has no list and keeps what the load made. */
	if( m_infoCellsLoaded )
	{
		std::set< std::pair< Int, std::pair< Int, Int > > > saved;
		for( size_t i = 0; i < m_loadedInfoCells.size(); ++i )
			saved.insert( std::make_pair( m_loadedInfoCells[ i ].layer, std::make_pair( m_loadedInfoCells[ i ].x, m_loadedInfoCells[ i ].y ) ) );
		for( Int layer = LAYER_GROUND; layer <= LAYER_LAST; ++layer )
		{
			Int x0 = m_extent.lo.x, y0 = m_extent.lo.y;
			Int width = m_extent.hi.x - m_extent.lo.x + 1, height = m_extent.hi.y - m_extent.lo.y + 1;
			if( layer == LAYER_GROUND )
			{
				if( m_map == NULL )
					continue;
			}
			else if( !m_layers[ layer ].getCellBounds( &x0, &y0, &width, &height ) )
				continue;
			for( Int x = x0; x < x0 + width; ++x )
			{
				for( Int y = y0; y < y0 + height; ++y )
				{
					PathfindCell *cell = getRawLayerCell( layer, x, y );
					if( cell && cell->friend_hasIdleInfo() && saved.find( std::make_pair( layer, std::make_pair( x, y ) ) ) == saved.end() )
						cell->friend_dropIdleInfo();
				}
			}
		}
		for( size_t i = 0; i < m_loadedInfoCells.size(); ++i )
		{
			const SavedInfoCell &one = m_loadedInfoCells[ i ];
			PathfindCell *cell = getRawLayerCell( one.layer, one.x, one.y );
			if( cell == NULL )
				continue;
			ICoord2D pos;
			pos.x = one.x;
			pos.y = one.y;
			if( !cell->friend_setInfoState( pos, one.values ) )
				DEBUG_CRASH(( "Ran out of pathfind cells putting a save's search records back" ));
		}
	}

	m_loadedUnitMarks.clear();
	m_loadedUnitCells.clear();
	m_loadedInfoCells.clear();
	m_infoCellsLoaded = FALSE;
}

//-----------------------------------------------------------------------------
/** 2026-11-21: a run of cells as (count, 8 bytes of map state) pairs; the map is mostly runs of
	* the same clear ground in one zone, so this keeps a big map's rewind points small and loses nothing. */
static void mapStatePutCells( std::vector<UnsignedByte> &out, PathfindCell *cells, Int count )
{
	mapStatePutValue( out, count );
	const Int stateBytes = PathfindCell::friend_mapStateBytes();	// (G82) 8, or 10 on a tall map
	Int i = 0;
	while( i < count )
	{
		UnsignedByte state[ PathfindCell::MAP_STATE_MAX_BYTES ];
		cells[ i ].friend_getMapState( state );		// the bytes written, as before
		// (Multi-Core 11) the run found by the cells' numbers, equal exactly when their bytes are: one compare a
		// cell where it was the 8 bytes made and compared
		const UnsignedInt64 key = cells[ i ].friend_getMapStateKey();
		Int run = 1;
		if( g_pfWideZones )
		{
			// (G82) and a tall map's zones' high halves, which the number leaves out
			const UnsignedInt high = cells[ i ].friend_getZoneHigh();
			while( i + run < count && cells[ i + run ].friend_getMapStateKey() == key && cells[ i + run ].friend_getZoneHigh() == high )
				++run;
		}
		else
		{
			while( i + run < count && cells[ i + run ].friend_getMapStateKey() == key )
				++run;
		}
		mapStatePutValue( out, run );
		mapStatePut( out, state, stateBytes );
		i += run;
	}
}

static Bool mapStateGetCells( const UnsignedByte *&p, const UnsignedByte *end, PathfindCell *cells, Int count )
{
	Int saved = 0;
	if( !mapStateGetValue( p, end, saved ) || saved != count )
		return FALSE;
	const Int stateBytes = PathfindCell::friend_mapStateBytes();	// (G82) 8, or 10 on a tall map
	Int i = 0;
	while( i < count )
	{
		Int run = 0;
		UnsignedByte state[ PathfindCell::MAP_STATE_MAX_BYTES ];
		if( !mapStateGetValue( p, end, run ) || run < 1 || run > count - i || !mapStateGet( p, end, state, stateBytes ) )
			return FALSE;
		for( Int k = 0; k < run; ++k )
			cells[ i + k ].friend_setMapState( state );
		i += run;
	}
	return TRUE;
}

//-----------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 32): xferMapState's layers part, which the truth's pieces and the save's
	* pieces make as well: each layer, the bridge decks and the wall tops, its cells as runs */
void Pathfinder::putMapStateLayers( std::vector<UnsignedByte> &out )
{
	for( Int layer = 0; layer <= LAYER_LAST; ++layer )
	{
		Int x0 = 0, y0 = 0, w = 0, h = 0;
		const UnsignedByte has = m_layers[ layer ].getCellBounds( &x0, &y0, &w, &h ) ? 1 : 0;
		mapStatePutValue( out, has );
		mapStatePutValue( out, (Int)m_layers[ layer ].getZone() );
		mapStatePutValue( out, (UnsignedByte)( m_layers[ layer ].isDestroyed() ? 1 : 0 ) );
		if( !has )
			continue;
		mapStatePutValue( out, x0 );
		mapStatePutValue( out, y0 );
		mapStatePutValue( out, w );
		mapStatePutValue( out, h );
		for( Int x = x0; x < x0 + w; ++x )
		{
			PathfindCell *column = m_layers[ layer ].friend_getRawCell( x, y0 );
			if( column == NULL )
				throw SC_INVALID_DATA;
			mapStatePutCells( out, column, h );
		}
	}
}

//-----------------------------------------------------------------------------
void Pathfinder::xferMapState( Xfer *xfer )
{
	LogicThread::finishBetweenTicks();		// (G129) before anything of it is written down or put back
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	if( xfer->getXferMode() != XFER_LOAD )
	{
		// three parts, so a replay's comparison can say which of them differs: the ground, the layers, the zones
		std::vector<UnsignedByte> out;
		// the ground: every cell the map has, in memory order
		const Int width = ( m_map != NULL ) ? m_extent.hi.x + 1 : 0;
		const Int height = ( m_map != NULL ) ? m_extent.hi.y + 1 : 0;
		mapStatePutValue( out, width );
		mapStatePutValue( out, height );
		if( m_map != NULL )
			mapStatePutCells( out, &m_map[ 0 ][ 0 ], width * height );
		Int size = (Int)out.size();
		xfer->xferInt( &size );
		if( size > 0 )
			xfer->xferUser( &out[ 0 ], size );
		out.clear();
		// each layer: the bridge decks and the wall tops
		putMapStateLayers( out );
		size = (Int)out.size();
		xfer->xferInt( &size );
		if( size > 0 )
			xfer->xferUser( &out[ 0 ], size );
		out.clear();
		// and the zones, blocks and all
		m_zoneManager.saveExact( out );
		size = (Int)out.size();
		xfer->xferInt( &size );
		if( size > 0 )
			xfer->xferUser( &out[ 0 ], size );
	}
	else
	{
		// the three parts one after the other, as restoreMapStateAfterLoad reads them
		m_loadedMapState.clear();
		for( Int part = 0; part < 3; ++part )
		{
			Int size = 0;
			xfer->xferInt( &size );
			if( size < 0 )
				throw SC_INVALID_DATA;
			const size_t at = m_loadedMapState.size();
			m_loadedMapState.resize( at + size );
			if( size > 0 )
				xfer->xferUser( &m_loadedMapState[ at ], size );
		}
		m_mapStatePending = TRUE;
	}
}

//-----------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 8): a piece of xferMapState for a replay's truth.  Piece p of n is the
	* ground's cells from p*N/n to (p+1)*N/n in memory order, as runs counted within the piece, and piece n the
	* layers and the zones as xferMapState writes them, so every cell is in exactly one piece. */
void Pathfinder::xferMapStatePiece( Xfer *xfer, Int piece, Int pieces )
{
	LogicThread::finishBetweenTicks();		// (G129) before anything of it is written down or put back
	static thread_local std::vector<UnsignedByte> *t_out = NULL;
	if( t_out == NULL )
		t_out = new std::vector<UnsignedByte>();		// kept for the thread's life, its room used again
	std::vector<UnsignedByte> &out = *t_out;
	out.clear();
	mapStatePutValue( out, piece );
	if( piece < pieces )
	{
		// a stretch of the ground, in memory order
		const Int width = ( m_map != NULL ) ? m_extent.hi.x + 1 : 0;
		const Int height = ( m_map != NULL ) ? m_extent.hi.y + 1 : 0;
		const Int count = width * height;
		const Int from = (Int)( (Int64)count * piece / pieces );
		const Int to = (Int)( (Int64)count * ( piece + 1 ) / pieces );
		mapStatePutValue( out, width );
		mapStatePutValue( out, height );
		mapStatePutValue( out, from );
		if( m_map != NULL && to > from )
			mapStatePutCells( out, &m_map[ 0 ][ 0 ] + from, to - from );
	}
	else
	{
		// each layer, as xferMapState writes them: the bridge decks and the wall tops
		putMapStateLayers( out );
		// and the zones, blocks and all
		m_zoneManager.saveExact( out );
	}
	Int size = (Int)out.size();
	xfer->xferInt( &size );
	if( size > 0 )
		xfer->xferUser( &out[ 0 ], size );
}

//-----------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 8): a piece of xferUnitMarks for a replay's truth.  Piece p of n is the
	* ground's columns from p*W/n to (p+1)*W/n, their marks and their search records found in one walk; piece n
	* the other layers' marks and records and every unit's cells.  Each mark and record is in exactly one piece. */
void Pathfinder::xferUnitMarksPiece( Xfer *xfer, Int piece, Int pieces )
{
	LogicThread::finishBetweenTicks();		// (G129) before anything of it is written down or put back
	static thread_local std::vector<SavedUnitMark> *t_marks = NULL;
	static thread_local std::vector<SavedInfoCell> *t_infos = NULL;
	static thread_local std::vector<SavedUnitCells> *t_units = NULL;
	if( t_marks == NULL )
	{
		t_marks = new std::vector<SavedUnitMark>();		// kept for the thread's life, their room used again
		t_infos = new std::vector<SavedInfoCell>();
		t_units = new std::vector<SavedUnitCells>();
	}
	std::vector<SavedUnitMark> &marks = *t_marks;
	std::vector<SavedInfoCell> &infos = *t_infos;
	marks.clear();
	infos.clear();
	for( Int layer = LAYER_GROUND; layer <= LAYER_LAST; ++layer )
	{
		if( ( layer == LAYER_GROUND ) != ( piece < pieces ) )
			continue;		// the ground in pieces 0 to n-1, the other layers in piece n
		Int x0 = m_extent.lo.x, y0 = m_extent.lo.y;
		Int width = m_extent.hi.x - m_extent.lo.x + 1, height = m_extent.hi.y - m_extent.lo.y + 1;
		if( layer == LAYER_GROUND )
		{
			if( m_map == NULL )
				continue;
		}
		else if( !m_layers[ layer ].getCellBounds( &x0, &y0, &width, &height ) )
			continue;
		Int xFrom = x0, xTo = x0 + width;
		if( layer == LAYER_GROUND )
		{
			xFrom = x0 + (Int)( (Int64)width * piece / pieces );
			xTo = x0 + (Int)( (Int64)width * ( piece + 1 ) / pieces );
		}
		for( Int x = xFrom; x < xTo; ++x )
		{
			for( Int y = y0; y < y0 + height; ++y )
			{
				PathfindCell *cell = getRawLayerCell( layer, x, y );
				if( cell == NULL )
					continue;
				if( cell->hasUnitMarks() )
				{
					SavedUnitMark mark;
					mark.layer = layer;
					mark.x = x;
					mark.y = y;
					mark.flags = (UnsignedByte)cell->getFlags();
					mark.aircraftGoal = cell->isAircraftGoal();
					mark.goalUnit = cell->getGoalUnit();
					mark.posUnit = cell->getPosUnit();
					mark.goalAircraft = cell->getGoalAircraft();
					marks.push_back( mark );
				}
				if( cell->friend_hasIdleInfo() )
				{
					SavedInfoCell one;
					one.layer = layer;
					one.x = x;
					one.y = y;
					cell->friend_getInfoState( one.values );
					infos.push_back( one );
				}
			}
		}
	}
	Int which = piece;
	xfer->xferInt( &which );
	UnsignedInt count = (UnsignedInt)marks.size();
	xfer->xferUnsignedInt( &count );
	for( size_t i = 0; i < marks.size(); ++i )
	{
		xfer->xferInt( &marks[ i ].layer );
		xfer->xferInt( &marks[ i ].x );
		xfer->xferInt( &marks[ i ].y );
		xfer->xferUnsignedByte( &marks[ i ].flags );
		xfer->xferBool( &marks[ i ].aircraftGoal );
		xfer->xferObjectID( &marks[ i ].goalUnit );
		xfer->xferObjectID( &marks[ i ].posUnit );
		xfer->xferObjectID( &marks[ i ].goalAircraft );
	}
	count = (UnsignedInt)infos.size();
	xfer->xferUnsignedInt( &count );
	for( size_t i = 0; i < infos.size(); ++i )
	{
		xfer->xferInt( &infos[ i ].layer );
		xfer->xferInt( &infos[ i ].x );
		xfer->xferInt( &infos[ i ].y );
		for( Int v = 0; v < 4; ++v )
			xfer->xferUnsignedShort( &infos[ i ].values[ v ] );
	}
	if( piece < pieces )
		return;

	// every unit's cells, as xferUnitMarks writes them
	std::vector<SavedUnitCells> &units = *t_units;
	units.clear();
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		const AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;
		SavedUnitCells one;
		one.id = obj->getID();
		one.goalCell = *ai->getPathfindGoalCell();
		one.curCell = *ai->getCurPathfindCell();
		one.destinationLayer = (Int)obj->getDestinationLayer();
		units.push_back( one );
	}
	count = (UnsignedInt)units.size();
	xfer->xferUnsignedInt( &count );
	for( size_t i = 0; i < units.size(); ++i )
	{
		xfer->xferObjectID( &units[ i ].id );
		xfer->xferICoord2D( &units[ i ].goalCell );
		xfer->xferICoord2D( &units[ i ].curCell );
		xfer->xferInt( &units[ i ].destinationLayer );
	}
}

//-----------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 32): a piece of xferUnitMarks for a rewind point's save.  Piece p of n is the
	* ground's columns from p*W/n to (p+1)*W/n, piece n the other layers, as xferUnitMarksPiece cuts them; each
	* piece's marks and search records are written into its own bytes as xferUnitMarks writes each one, so the
	* pieces' bytes one after the other are its lists' (layer, then x, then y). */
void Pathfinder::findUnitMarksForSave( Int piece, Int pieces, PathfinderSavePiece &found )
{
	LogicThread::finishBetweenTicks();		// (G129) before anything of it is written down or put back
	XferSave marks, infos;
	marks.openInMemory( AsciiString::TheEmptyString, &found.marks );
	infos.openInMemory( AsciiString::TheEmptyString, &found.infos );
	UnsignedInt markCount = 0, infoCount = 0;
	for( Int layer = LAYER_GROUND; layer <= LAYER_LAST; ++layer )
	{
		if( ( layer == LAYER_GROUND ) != ( piece < pieces ) )
			continue;		// the ground in pieces 0 to n-1, the other layers in piece n
		Int x0 = m_extent.lo.x, y0 = m_extent.lo.y;
		Int width = m_extent.hi.x - m_extent.lo.x + 1, height = m_extent.hi.y - m_extent.lo.y + 1;
		if( layer == LAYER_GROUND )
		{
			if( m_map == NULL )
				continue;
		}
		else if( !m_layers[ layer ].getCellBounds( &x0, &y0, &width, &height ) )
			continue;
		Int xFrom = x0, xTo = x0 + width;
		if( layer == LAYER_GROUND )
		{
			xFrom = x0 + (Int)( (Int64)width * piece / pieces );
			xTo = x0 + (Int)( (Int64)width * ( piece + 1 ) / pieces );
		}
		for( Int x = xFrom; x < xTo; ++x )
		{
			for( Int y = y0; y < y0 + height; ++y )
			{
				PathfindCell *cell = getRawLayerCell( layer, x, y );
				if( cell == NULL )
					continue;
				if( cell->hasUnitMarks() )
				{
					SavedUnitMark mark;
					mark.layer = layer;
					mark.x = x;
					mark.y = y;
					mark.flags = (UnsignedByte)cell->getFlags();
					mark.aircraftGoal = cell->isAircraftGoal();
					mark.goalUnit = cell->getGoalUnit();
					mark.posUnit = cell->getPosUnit();
					mark.goalAircraft = cell->getGoalAircraft();
					marks.xferInt( &mark.layer );
					marks.xferInt( &mark.x );
					marks.xferInt( &mark.y );
					marks.xferUnsignedByte( &mark.flags );
					marks.xferBool( &mark.aircraftGoal );
					marks.xferObjectID( &mark.goalUnit );
					marks.xferObjectID( &mark.posUnit );
					marks.xferObjectID( &mark.goalAircraft );
					++markCount;
				}
				if( cell->friend_hasIdleInfo() )
				{
					SavedInfoCell one;
					one.layer = layer;
					one.x = x;
					one.y = y;
					cell->friend_getInfoState( one.values );
					infos.xferInt( &one.layer );
					infos.xferInt( &one.x );
					infos.xferInt( &one.y );
					for( Int v = 0; v < 4; ++v )
						infos.xferUnsignedShort( &one.values[ v ] );
					++infoCount;
				}
			}
		}
	}
	marks.takeData( found.marks );
	infos.takeData( found.infos );
	found.markCount = markCount;
	found.infoCount = infoCount;
}

//-----------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 32): xferUnitMarks' bytes from the pieces findUnitMarksForSave found */
void Pathfinder::xferUnitMarksFound( Xfer *xfer, const std::vector< PathfinderSavePiece > &found )
{
	XferVersion currentVersion = 2;	// as xferUnitMarks
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	UnsignedInt count = 0;
	for( size_t p = 0; p < found.size(); ++p )
		count += found[ p ].markCount;
	xfer->xferUnsignedInt( &count );
	for( size_t p = 0; p < found.size(); ++p )
		if( !found[ p ].marks.empty() )
			xfer->xferUser( (void *)&found[ p ].marks[ 0 ], (Int)found[ p ].marks.size() );

	// every unit's cells, as xferUnitMarks writes them
	static thread_local std::vector<SavedUnitCells> *t_units = NULL;
	if( t_units == NULL )
		t_units = new std::vector<SavedUnitCells>();		// kept for the thread's life, its room used again
	std::vector<SavedUnitCells> &units = *t_units;
	units.clear();
	for( Object *obj = TheGameLogic->getFirstObject(); obj; obj = obj->getNextObject() )
	{
		const AIUpdateInterface *ai = obj->getAIUpdateInterface();
		if( ai == NULL )
			continue;
		SavedUnitCells one;
		one.id = obj->getID();
		one.goalCell = *ai->getPathfindGoalCell();
		one.curCell = *ai->getCurPathfindCell();
		one.destinationLayer = (Int)obj->getDestinationLayer();
		units.push_back( one );
	}
	count = (UnsignedInt)units.size();
	xfer->xferUnsignedInt( &count );
	for( size_t i = 0; i < units.size(); ++i )
	{
		xfer->xferObjectID( &units[ i ].id );
		xfer->xferICoord2D( &units[ i ].goalCell );
		xfer->xferICoord2D( &units[ i ].curCell );
		xfer->xferInt( &units[ i ].destinationLayer );
	}

	count = 0;
	for( size_t p = 0; p < found.size(); ++p )
		count += found[ p ].infoCount;
	xfer->xferUnsignedInt( &count );
	for( size_t p = 0; p < found.size(); ++p )
		if( !found[ p ].infos.empty() )
			xfer->xferUser( (void *)&found[ p ].infos[ 0 ], (Int)found[ p ].infos.size() );
}

//-----------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 32): a piece of xferMapState for a rewind point's save.  Piece p of n is the
	* ground's cells from p*N/n to (p+1)*N/n in memory order, as runs of cells whose state is the same; piece n
	* the layers' part and the zones' part, made as xferMapState makes them. */
void Pathfinder::findMapStateForSave( Int piece, Int pieces, PathfinderSavePiece &found )
{
	LogicThread::finishBetweenTicks();		// (G129) before anything of it is written down or put back
	found.ground.clear();
	found.cells = 0;
	found.layers.clear();
	found.zones.clear();
	if( piece >= pieces )
	{
		putMapStateLayers( found.layers );
		m_zoneManager.saveExact( found.zones );
		return;
	}
	if( m_map == NULL )
		return;
	const Int width = m_extent.hi.x + 1;
	const Int height = m_extent.hi.y + 1;
	const Int count = width * height;
	const Int from = (Int)( (Int64)count * piece / pieces );
	const Int to = (Int)( (Int64)count * ( piece + 1 ) / pieces );
	const PathfindCell *cells = &m_map[ 0 ][ 0 ];
	const Bool wide = g_pfWideZones;
	// (G358) each run is written here, where its cell is at hand: whoever put the pieces together asked half a million cells again for it,
	// 8 to 12 ms that nobody could share
	const Int stateBytes = PathfindCell::friend_mapStateBytes();	// (G82) 8, or 10 on a tall map
	const size_t record = sizeof( Int ) + stateBytes;
	size_t used = 0;
	found.ground.resize( found.ground.capacity() );
	Int i = from;
	while( i < to )
	{
		const UnsignedInt64 key = cells[ i ].friend_getMapStateKey();
		const UnsignedInt high = wide ? cells[ i ].friend_getZoneHigh() : 0;
		Int run = 1;
		if( wide )
		{
			// (G82) and a tall map's zones' high halves, as mapStatePutCells
			while( i + run < to && cells[ i + run ].friend_getMapStateKey() == key && cells[ i + run ].friend_getZoneHigh() == high )
				++run;
		}
		else
		{
			while( i + run < to && cells[ i + run ].friend_getMapStateKey() == key )
				++run;
		}
		if( used + record > found.ground.size() )
			found.ground.resize( MAX( found.ground.size() * 2, (size_t)65536 ) );
		UnsignedByte state[ PathfindCell::MAP_STATE_MAX_BYTES ];
		cells[ i ].friend_getMapState( state );
		memcpy( &found.ground[ used ], &run, sizeof( Int ) );
		memcpy( &found.ground[ used + sizeof( Int ) ], state, stateBytes );
		used += record;
		if( i == from )
		{
			found.firstKey = key;
			found.firstHigh = high;
		}
		found.lastKey = key;
		found.lastHigh = high;
		i += run;
	}
	found.ground.resize( used );
	found.cells = to - from;
}

//-----------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 32): xferMapState's bytes from the pieces findMapStateForSave found.  The
	* ground's runs are the pieces' one after the other, a run that goes on into the next piece joined with its
	* rest there, so every run ends where mapStatePutCells ends it; each run's state is its first cell's. */
void Pathfinder::xferMapStateFound( Xfer *xfer, const std::vector< PathfinderSavePiece > &found )
{
	XferVersion currentVersion = 1;	// as xferMapState
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );
	if( found.empty() )
		throw SC_INVALID_DATA;

	static thread_local std::vector<UnsignedByte> *t_out = NULL;
	if( t_out == NULL )
		t_out = new std::vector<UnsignedByte>();		// kept for the thread's life, its room used again
	std::vector<UnsignedByte> &out = *t_out;
	const Int width = ( m_map != NULL ) ? m_extent.hi.x + 1 : 0;
	const Int height = ( m_map != NULL ) ? m_extent.hi.y + 1 : 0;
	size_t groundBytes = 0;
	for( size_t p = 0; p + 1 < found.size(); ++p )
		groundBytes += found[ p ].ground.size();
	// room for the most the runs can take, written in place, then cut to what they took
	const size_t record = sizeof( Int ) + PathfindCell::friend_mapStateBytes();
	out.resize( 3 * sizeof( Int ) + groundBytes );
	size_t at = 0;
	memcpy( &out[ at ], &width, sizeof( Int ) );
	at += sizeof( Int );
	memcpy( &out[ at ], &height, sizeof( Int ) );
	at += sizeof( Int );
	if( m_map != NULL )
	{
		const Int count = width * height;
		memcpy( &out[ at ], &count, sizeof( Int ) );
		at += sizeof( Int );
		const PathfinderSavePiece *before = NULL;		// the last one that had any cells
		Int cell = 0;
		for( size_t p = 0; p + 1 < found.size(); ++p )
		{
			const PathfinderSavePiece &piece = found[ p ];
			if( piece.ground.empty() )
				continue;
			size_t skip = 0;
			// (G82) on a tall map a run joins on only where the zones' high halves agree too
			if( before != NULL && piece.firstKey == before->lastKey && piece.firstHigh == before->lastHigh )
			{
				Int run = 0, more = 0;
				memcpy( &run, &out[ at - record ], sizeof( Int ) );
				memcpy( &more, &piece.ground[ 0 ], sizeof( Int ) );
				run += more;
				memcpy( &out[ at - record ], &run, sizeof( Int ) );
				skip = record;
			}
			if( piece.ground.size() > skip )
				memcpy( &out[ at ], &piece.ground[ skip ], piece.ground.size() - skip );
			at += piece.ground.size() - skip;
			cell += piece.cells;
			before = &piece;
		}
		if( cell != count )
			throw SC_INVALID_DATA;		// the pieces did not cover the ground
	}
	out.resize( at );
	Int size = (Int)out.size();
	xfer->xferInt( &size );
	if( size > 0 )
		xfer->xferUser( &out[ 0 ], size );

	// the layers and the zones, as the last piece made them
	const PathfinderSavePiece &rest = found.back();
	size = (Int)rest.layers.size();
	xfer->xferInt( &size );
	if( size > 0 )
		xfer->xferUser( (void *)&rest.layers[ 0 ], size );
	size = (Int)rest.zones.size();
	xfer->xferInt( &size );
	if( size > 0 )
		xfer->xferUser( (void *)&rest.zones[ 0 ], size );
}

//-----------------------------------------------------------------------------
/** 2026-11-21: the saved map over the rebuilt one.  Anything that does not fit this map is left
	* as the load rebuilt it, and said so. */
void Pathfinder::restoreMapStateAfterLoad( void )
{
	if( !m_mapStatePending )
		return;
	m_mapStatePending = FALSE;
	if( m_loadedMapState.empty() )
		return;

	const UnsignedByte *p = &m_loadedMapState[ 0 ];
	const UnsignedByte *end = p + m_loadedMapState.size();
	Bool ok = TRUE;

	Int width = 0, height = 0;
	ok = mapStateGetValue( p, end, width ) && mapStateGetValue( p, end, height );
	if( ok && m_map != NULL && width == m_extent.hi.x + 1 && height == m_extent.hi.y + 1 )
		ok = mapStateGetCells( p, end, &m_map[ 0 ][ 0 ], width * height );
	else
		ok = FALSE;

	for( Int layer = 0; ok && layer <= LAYER_LAST; ++layer )
	{
		UnsignedByte has = 0, destroyed = 0;
		Int zone = 0;
		if( !mapStateGetValue( p, end, has ) || !mapStateGetValue( p, end, zone ) || !mapStateGetValue( p, end, destroyed ) )
		{
			ok = FALSE;
			break;
		}
		m_layers[ layer ].setZone( zone );
		m_layers[ layer ].friend_setDestroyedFlag( destroyed ? TRUE : FALSE );
		if( !has )
			continue;
		Int x0, y0, w, h;
		if( !mapStateGetValue( p, end, x0 ) || !mapStateGetValue( p, end, y0 ) || !mapStateGetValue( p, end, w ) || !mapStateGetValue( p, end, h ) )
		{
			ok = FALSE;
			break;
		}
		Int nx0 = 0, ny0 = 0, nw = 0, nh = 0;
		if( !m_layers[ layer ].getCellBounds( &nx0, &ny0, &nw, &nh ) || nx0 != x0 || ny0 != y0 || nw != w || nh != h )
		{
			DEBUG_LOG(( "Pathfinder::restoreMapStateAfterLoad - layer %d is not the size it was saved at\n", layer ));
			ok = FALSE;
			break;
		}
		for( Int x = x0; ok && x < x0 + w; ++x )
		{
			PathfindCell *column = m_layers[ layer ].friend_getRawCell( x, y0 );
			ok = column != NULL && mapStateGetCells( p, end, column, h );
		}
	}

	const UnsignedInt zoneClock = m_zoneManager.getNextFrameToCalculateZones();
	if( ok )
		ok = m_zoneManager.loadExact( p, end );

	if( !ok )
	{
		// a part went back and a part did not: the zones at least agree with the map as it now stands
		DEBUG_LOG(( "Pathfinder::restoreMapStateAfterLoad - the saved map does not fit this one; the zones are worked out again\n" ));
		m_zoneManager.calculateZones( m_map, m_layers, m_extent );
		m_zoneManager.setNextFrameToCalculateZones( zoneClock );
	}
	m_loadedMapState.clear();
}

//-----------------------------------------------------------------------------
/** (G574) What a moving sea keeps that the map's cells do not say (AIPathfind.h). */
void Pathfinder::xferSeaState( Xfer *xfer )
{
	XferVersion currentVersion = 1;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	const Bool load = xfer->getXferMode() == XFER_LOAD;
	std::vector< ObjectID > &stands = load ? m_loadedStandsInSea : m_standsInSea;
	Int count = (Int)stands.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	if( load )
		stands.resize( count );
	for( Int i = 0; i < count; ++i )
		xfer->xferObjectID( &stands[ i ] );

	Int top = m_seaCells != NULL ? m_seaCells->top : 0;
	xfer->xferInt( &top );
	if( load )
	{
		m_loadedSeaTop = top;
		m_loadedSeaAgain.clear();
		m_seaStatePending = TRUE;
	}
	if( top <= 0 )
		return;
	std::vector< UnsignedInt > &again = load ? m_loadedSeaAgain : m_seaCells->again;
	count = (Int)again.size();
	xfer->xferInt( &count );
	if( count < 0 )
		throw SC_INVALID_DATA;
	if( load )
		again.resize( count );
	if( count > 0 )
		xfer->xferUser( &again[ 0 ], count * sizeof( UnsignedInt ) );
}

/** (G574) after the map and every object: the saved game's own list in place of the one the load made, and its cells sorted again now, so what
	* stands up, falls or levels its ground before the sea moves next is noted as in the saved game */
void Pathfinder::restoreSeaStateAfterLoad( void )
{
	if( !m_seaStatePending )
		return;
	m_seaStatePending = FALSE;
	m_standsInSea.swap( m_loadedStandsInSea );
	m_loadedStandsInSea.clear();
	if( m_loadedSeaTop > 0 )
	{
		Int areas = 0;
		const PolygonTrigger * const *area = PolygonTrigger::getWaterAreas( &areas );
		if( areas == 1 && area != NULL && readySeaCells( area[ 0 ]->getWaterHandle(), m_loadedSeaTop ) )
		{
			const size_t cells = (size_t)m_seaCells->width * m_seaCells->height;
			for( size_t k = 0; k < m_loadedSeaAgain.size(); ++k )
				if( m_loadedSeaAgain[ k ] >= cells )
					throw SC_INVALID_DATA;
			m_seaCells->again.swap( m_loadedSeaAgain );
			m_seaCells->all = FALSE;		// the map's cells came with the save
		}
	}
	m_loadedSeaTop = 0;
	m_loadedSeaAgain.clear();
}

//-----------------------------------------------------------------------------
/** What the pathfinder carries from one frame to the next beyond the map itself: the queue of
	* units waiting for a path, and the three flow maps.  The map loads with the save and the objects
	* put themselves back on it, but these are history, and a loaded game that rebuilt them from
	* nothing chose other routes for the first seconds than the game that was saved.  GameLogic
	* writes this after the objects, since loading them touches the same maps. */
void Pathfinder::xferFlowState( Xfer *xfer )
{
	LogicThread::finishBetweenTicks();		// (G129) before anything of it is written down or put back
	// (G155) none is left once the work between two ticks is done; where that did not run, they are written down here, on the same game
	if( xfer->getXferMode() == XFER_SAVE )
		stampClaimsLater();
	else
		m_claimsLater.clear();
	xfer->xferUser( m_queuedPathfindRequests, sizeof( ObjectID ) * PATHFIND_QUEUE_LEN );
	xfer->xferInt( &m_queuePRHead );
	xfer->xferInt( &m_queuePRTail );
	xfer->xferInt( &m_cumulativeCellsAllocated );
	if( xfer->getXferMode() == XFER_LOAD )
	{
		m_betweenFrame = 0xFFFFFFFFu;		// (G129) the first tick searches for itself, on the game as it was saved
		m_betweenReady = FALSE;
		m_clearanceAheadReady = FALSE;		// (G391)
		// queueForPath turns away a unit already waiting by this, so it has to say who is
		m_isQueuedForPath.assign( m_isQueuedForPath.size(), false );
		for( Int slot = m_queuePRHead; slot != m_queuePRTail; slot = ( slot + 1 ) % PATHFIND_QUEUE_LEN )
		{
			const size_t id = (size_t)m_queuedPathfindRequests[ slot ];
			if( id >= m_isQueuedForPath.size() )
				m_isQueuedForPath.resize( id + 1024, false );
			m_isQueuedForPath[ id ] = true;
		}
	}

	const Int cells = (m_extent.hi.x+1) * (m_extent.hi.y+1);
	Int savedCells = cells;
	xfer->xferInt( &savedCells );
	if( savedCells != cells )
		throw SC_INVALID_DATA;

	xfer->xferUser( m_clearance, cells * sizeof( UnsignedByte ) );
	xfer->xferBool( &m_clearanceDirty );
	xfer->xferUnsignedInt( &m_clearanceFrame );

	xfer->xferUser( m_traffic, cells * sizeof( UnsignedByte ) );
	xfer->xferInt( &m_numTrafficCells );
	if( m_numTrafficCells < 0 || m_numTrafficCells > PF_TRAFFIC_CELLS )
		throw SC_INVALID_DATA;
	if( m_numTrafficCells > 0 )
		xfer->xferUser( m_trafficCells, m_numTrafficCells * sizeof( Int ) );
	xfer->xferUnsignedInt( &m_trafficDecayFrame );

	for( Int i = 0; i < PF_CLAIM_TABLE_SIZE; ++i )
	{
		xfer->xferInt( &m_claims[ i ].m_cell );
		xfer->xferUnsignedInt( &m_claims[ i ].m_bucket );
		xfer->xferUnsignedShort( &m_claims[ i ].m_weight );
	}
	xfer->xferUser( m_claimTouch, cells * sizeof( UnsignedShort ) );
}
