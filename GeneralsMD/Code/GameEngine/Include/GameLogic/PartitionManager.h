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

// FILE: PartitionManager.h //////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
//                                                                          
//                       Westwood Studios Pacific.                          
//                                                                          
//                       Confidential Information					         
//                Copyright (C) 2001 - All Rights Reserved                  
//                                                                          
//-----------------------------------------------------------------------------
//
// Project:    RTS3
//
// File name:  PartitionManager.h
//
// Created:    Steven Johnson, September 2001
//
// Desc:       Partition management, this system will allow us to partition the
//						 objects in space, iterate objects in specified volumes, 
//						 regions, by types and other properties.
//
//-----------------------------------------------------------------------------

#pragma once

#ifndef __PARTITIONMANAGER_H_
#define __PARTITIONMANAGER_H_

//-----------------------------------------------------------------------------
//           Includes                                                      
//-----------------------------------------------------------------------------
#include "Common/GameCommon.h"	// ensure we get DUMP_PERF_STATS, or not
#include "GameLogic/ObjectIter.h"
#include "Common/ObjectStatusTypes.h"
#include "Common/KindOf.h"
#include "Common/Snapshot.h"
#include "Common/Geometry.h"
#include "GameClient/Display.h"	// for ShroudLevel
#include <atomic>									// (G54) PartitionData::m_gatherMark
#include <vector>

//-----------------------------------------------------------------------------
//           defines                                                      
//-----------------------------------------------------------------------------

/*
	Note, this isn't very accurate currently, so use with caution. (srj)
*/
#define PM_CACHE_TERRAIN_HEIGHT

/*
	5% speed improvement, at cost of more memory.
*/
#define FASTER_GCO

const Real HUGE_DIST = 1000000.0f;

//-----------------------------------------------------------------------------
//           Type Definitions                                                      
//-----------------------------------------------------------------------------

struct Coord3D;

class CellAndObjectIntersection;
class Object;
class PartitionManager;

/* (G134) TRUE from the pause between two ticks until the next tick's units begin to move: whatever changes an object's place,
	 size, cells or player says so here (Partition_noteMoved), and a search answered ahead of time (PartitionManager::
	 answerQueriesAhead) with one of those in its reach is not taken. */
extern Bool ThePartitionMoveLogOn;
void Partition_noteMoved( const Object *obj, const Coord3D *oldPos );		///< oldPos: where it stood before, NULL if it did not move
class PartitionData;
class PartitionFilter;
class PartitionCell;
class Player;
class PolygonTrigger;
class Squad;
class Team;
class ThingTemplate;
class GhostObject;

// The scanline callbacks PartitionManager befriends, below.  Declared here so that its friend
// declarations name these functions and ordinary lookup finds them: MSVC found them through the
// friend declarations alone, which standard C++ does not, and then accepted their static
// definitions as the same functions.  They are defined in PartitionManager.cpp.
void hLineAddLooker(Int x1, Int x2, Int y, void *playerIndex);
void hLineRemoveLooker(Int x1, Int x2, Int y, void *playerIndex);
void hLineAddShrouder(Int x1, Int x2, Int y, void *playerIndex);
void hLineRemoveShrouder(Int x1, Int x2, Int y, void *playerIndex);
void hLineAddThreat(Int x1, Int x2, Int y, void *threatValueParms);
void hLineRemoveThreat(Int x1, Int x2, Int y, void *threatValueParms);
void hLineAddValue(Int x1, Int x2, Int y, void *threatValueParms);
void hLineRemoveValue(Int x1, Int x2, Int y, void *threatValueParms);
class CommandButton;

enum CommandSourceType : Int;

// ----------------------------------------------------------------------------------------------
enum ValueOrThreat
{
	VOT_CashValue = 1,
	VOT_ThreatValue,
	VOT_NumItems
};

// ----------------------------------------------------------------------------------------------
enum FindPositionFlags
{
	FPF_NONE															= 0x00000000,		// no options, default behavior
	FPF_IGNORE_WATER											= 0x00000001,		// a position found underwater is ok
	FPF_WATER_ONLY												= 0x00000002,		// find positions in the water only
	FPF_IGNORE_ALL_OBJECTS								= 0x00000004,		// ignore all objects, positions inside objects are ok
	FPF_IGNORE_ALLY_OR_NEUTRAL_UNITS			= 0x00000008,		// ignore friendly units (requires relationshipObject)
	FPF_IGNORE_ALLY_OR_NEUTRAL_STRUCTURES	= 0x00000010,		// ignore friendly structures (requires relationshipObject)
	FPF_IGNORE_ENEMY_UNITS								= 0x00000020,		// ignore enemy units (requires relationshipObject)
	FPF_IGNORE_ENEMY_STRUCTURES						= 0x00000040,		// ignore enemy structures (requires relationshipObject)
	FPF_USE_HIGHEST_LAYER									= 0x00000080,		// examine pos on highest layer at given xy (rather than on ground layer)
	FPF_CLEAR_CELLS_ONLY									= 0x00000100,		// Reject anything that is not PathFindCell::Clear
};
// ----------------------------------------------------------------------------------------------

const Real RANDOM_START_ANGLE = -99999.9f;			///< no start angle (an unlikely number to use for the start angle)

struct FindPositionOptions
{
	FindPositionOptions( void )
	{
		flags									= FPF_NONE;
		minRadius							= 0.0f;
		maxRadius							= 0.0f;
		startAngle						= RANDOM_START_ANGLE;
		maxZDelta							= 1e10f;	// ie, any z delta.
		ignoreObject					= NULL;
		sourceToPathToDest    = NULL;
		relationshipObject		= NULL;
	};
	FindPositionFlags flags;					///< flags for finding the legal position
	Real minRadius;										///< min radius to search around
	Real maxRadius;										///< max radius to search around
	Real startAngle;									///< use this angle to start the search at
	Real maxZDelta;										///< maximum delta-z we will allow
	const Object *ignoreObject;				///< ignore this object in legal position checks
	const Object *sourceToPathToDest;	///< object that must be able to path to the position chosen
	const Object *relationshipObject;	///< object to use for relationship tests
};

//=====================================
/** */
//=====================================
enum DistanceCalculationType
{
	FROM_CENTER_2D					= 0,	///< measure from Object center in 2d.
	FROM_CENTER_3D					= 1,	///< measure from Object center in 3d.
	FROM_BOUNDINGSPHERE_2D	= 2,	///< measure from Object bounding sphere in 2d.
	FROM_BOUNDINGSPHERE_3D	= 3		///< measure from Object bounding sphere in 3d.
};

//=====================================
/**
	a Plain Old Data structure that is used to get optional results from collidesWith().
*/
struct CollideLocAndNormal
{
	Coord3D loc;
	Coord3D normal;
};

//=====================================
/** 
	PartitionContactList is a utility class used by the Partition Manager
	to hold potential collisions as it updates objects in the partition.
	It stores pairs of potentially-colliding objects (eliminating duplicates)
	for processing after all partitions are updated.
*/
//=====================================
class PartitionContactList;


//=====================================
/** 
	This class (often called COI for short) is the abstraction
	of the intersection between an Object and a Partition Cell.
	For every Cell that an Object's geometry touches, even partially,
	we allocate a COI. This allows us to maintain an efficient two-way
	list, such that for every Object, we know the Cells that it touches;
	and, for every Cell, we know the Objects that touch it.
*/
//=====================================
class CellAndObjectIntersection	// not MPO: we allocate these in arrays
{
private:
	PartitionCell							*m_cell;									///< the cell being touched
	PartitionData							*m_module;								///< the module (and thus, Object) touching
	CellAndObjectIntersection *m_prevCoi, *m_nextCoi;		///< if in use, next/prev in this cell. if not in use, next/prev free in this module.

public:

	// Note, we allocate these in arrays, thus we must have a default ctor (and NOT descend from MPO)
	CellAndObjectIntersection();
	~CellAndObjectIntersection();

	/**
		make 'this' refer to the specified cell and module. Normally, this
		involves updated the member variables and adding 'this' to the Cell's
		list of COIs.
	*/
	void addCoverage(PartitionCell *cell, PartitionData *module);
	
	/**
		make 'this' refer to nothing at all. this involves resetting the member
		variables to null, and removing 'this' from the Cell's list of COI's.
	*/
	void removeAllCoverage();

	/**
		return the Cell for this COI (null if the COI is not in use)
	*/
	inline PartitionCell *getCell() { return m_cell; }
	inline const PartitionCell *getCell() const { return m_cell; }

	/**
		return the Module for this COI (null if the COI is not in use)
	*/
	inline PartitionData *getModule() { return m_module; }

	/**
		return the previous COI in the Cell's list of COIs.
	*/
	inline CellAndObjectIntersection *getPrevCoi() { return m_prevCoi; }

	/**
		return the next COI in the Cell's list of COIs.
	*/
	inline CellAndObjectIntersection *getNextCoi() { return m_nextCoi; }

	// only for use by PartitionCell.
	void friend_addToCellList(CellAndObjectIntersection **pListHead);
	void friend_removeFromCellList(CellAndObjectIntersection **pListHead);
};

/**
	This class encapsulates one area interaction with PartitionCells.  The user decides what to do with it.
*/
class SightingInfo : public MemoryPoolObject, public Snapshot
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE( SightingInfo, "SightingInfo" );

public:

	SightingInfo();
	void reset();
	Bool isInvalid() const;

	Coord3D					m_where;
	Real						m_howFar;
	PlayerMaskType	m_forWhom;	// ask not for whom the sighting is masked; it masks for thee

	/** For a sighting that hills and buildings cut short, the cells it actually revealed: one entry per
		cell of the square around m_where, row by row, nonzero for revealed. Kept rather than worked out
		again at undo time, because a building that went up or came down in between would hide a
		different set and the looker counts would never come back. Empty for a whole circle. */
	std::vector<UnsignedByte>	m_revealedCells;

	UnsignedInt			m_data;			// Threat and value use as the value.  Sighting uses it for a Timestamp

protected:

	// snapshot method
	virtual void crc( Xfer *xfer );
	virtual void xfer( Xfer *xfer );
	virtual void loadPostProcess();

};

/** How far each cell of a square around an eye sits above the steepest ground between it and the eye.
	heights and sightMargin are (2 * cellRadius + 1) cells a side, row by row, with the eye over the
	middle cell; a cell is in sight when its margin is zero or more. */
extern void PartitionManager_findSightMargins( const Real *heights, Int cellRadius, Real cellSize, Real eyeZ,
																							 Real *sightMargin, const Real *blockHeights = NULL );

/** What a hill-blocked sighting records for one cell: SIGHT_CELL_GROUND when the ground there is in
	sight, SIGHT_CELL_AIR when the air over it is. The air is in sight anywhere within the looker's flat
	range, whatever hill or roof stands between: an aircraft behind a ridge sees down over it, so the
	units it shoots at must see it back. */
enum { SIGHT_CELL_GROUND = 0x01, SIGHT_CELL_AIR = 0x02 };
extern UnsignedByte PartitionManager_sightCellFlags( Bool groundRevealed, Int offsetX, Int offsetY, Int flatCellRadius );

/** Open the one-cell holes and streaks a tree or a bump in the ground leaves in a hill-blocked
	sighting, side cells a side: a hidden cell with SIGHT_GAP_SEEN_NEIGHBOURS of its eight neighbours
	in sight comes into sight. Judged on the sighting as it was, so one opened hole never opens the
	next, and the square's border is left alone, so the sight never grows past its edge. */
enum { SIGHT_GAP_SEEN_NEIGHBOURS = 6 };
extern void PartitionManager_closeSightGaps( UnsignedByte *revealedCells, Int side );

//=====================================
/**
	We sometimes need to save whether or not an area was fogged or permanently revealed through a 
	script. This helps us do so.
*/
//=====================================
enum
{
	STORE_DONTTOUCH = 0,
	STORE_FOG = 1,
	STORE_PERMANENTLY_REVEALED = 2
};

struct ShroudStatusStoreRestore
{
	std::vector<UnsignedByte> m_foggedOrRevealed[MAX_PLAYER_COUNT];
	Int m_cellsWide;	// m_cellsHigh is computed by m_foggedOrRevealed[0].size() / m_cellsWide 
};

//=====================================
/** 
	The world's terrain is partitioned into a large grid of Partition Cells.
	The Cell is the fundamental unit of space in the Partition Manager.
*/
//=====================================
class PartitionCell : public Snapshot	// not MPO: allocated in an array
{
private:
	// A cell is near 300 bytes and the walks over cells - range queries, collision passes, sight
	// tests, moving an Object's coverage - read only these first few fields of each, so they sit
	// together at the front where one cache line holds them; the per-player arrays follow.
	CellAndObjectIntersection*		m_firstCoiInCell;	///< list of COIs in this cell (may be null).
	Short													m_coiCount;					///< number of COIs in this cell.
	PlayerMaskType								m_playerCoiMask;		///< players whose m_playerCoiCount is nonzero
	Short													m_cellX;						///< x-coord of this cell within the Partition Mgr coords (NOT in world coords)
	Short													m_cellY;						///< y-coord of this cell within the Partition Mgr coords (NOT in world coords)
	UnsignedShort									m_sightBlockerCoiCount;	///< COIs here of structures and shrubbery, the things that can hide what is behind them
#ifdef PM_CACHE_TERRAIN_HEIGHT
	Real													m_loTerrainZ;			///< lowest terrain-pt in this cell
	Real													m_hiTerrainZ;			///< highest terrain-pt in this cell
#endif
	// (2026-11-25, the 64 player version) the per-player data is the game's player slots' worth, in five blocks the partition manager
	// holds, cell after cell: with 64 players' arrays in every cell a cell was 1 KB, and every walk over the
	// cells read four times the memory.  Now a cell is its hot fields and these pointers, and its shroud
	// levels lie next to the next cell's.
	UnsignedShort									*m_playerCoiCount;	///< COIs in this cell whose Object belongs to each player
	ShroudLevel										*m_shroudLevel;
	Short													*m_airLookers;	///< lookers whose circle takes in the air over this cell, hills and roofs or not
	Int														*m_threatValue;
	Int														*m_cashValue;

public:

	// Note, we allocate these in arrays, thus we must have a default ctor (and NOT descend from MPO)
	PartitionCell();
#ifdef PM_CACHE_TERRAIN_HEIGHT
	void init(Int x, Int y, Real loZ, Real hiZ) { m_cellX = x; m_cellY = y; m_loTerrainZ = loZ; m_hiTerrainZ = hiZ; }
	void friend_setTerrainHeights(Real loZ, Real hiZ) { m_loTerrainZ = loZ; m_hiTerrainZ = hiZ; }	///< 2026-12-02: as a save had them
#else
	void init(Int x, Int y) { m_cellX = x; m_cellY = y; }
#endif
	~PartitionCell();

	/// the game's player slots, the length of each cell's per-player data (PartitionManager::init sets it)
	static Int s_playerSlots;
	/** (G115m) the partition manager's dense copies of every cell's player mask and of whether any COI is in it, one entry
		a cell in the cells' order, kept by the cell itself as its list and mask change: a range walk asks them before it
		reads a cell, so the cells with nothing for it - three walks' cells in four in a big match - are never read */
	static PlayerMaskType *s_densePlayers;
	static UnsignedByte *s_denseAny;
	static Int s_denseWidth;
	/// point the cell at its per-player data and give it the starting values
	void attachPlayerData( UnsignedShort *coiCounts, ShroudLevel *shroud, Short *airLookers, Int *threat, Int *cash );

	// --------------- inherited from Snapshot interface --------------
	void crc( Xfer *xfer );
	void xfer( Xfer *xfer );
	void loadPostProcess( void );

	Int getCoiCount() const { return m_coiCount; }		///< return number of COIs touching this cell.
	Bool hasCoiOfPlayers( PlayerMaskType players ) const { return (m_playerCoiMask & players) != 0; }	///< does any Object of these players touch this cell?
	void addPlayerCoi( Int playerIndex );
	void removePlayerCoi( Int playerIndex );
	Bool hasSightBlockerCoi() const { return m_sightBlockerCoiCount != 0; }	///< false: no structure or shrub touches this cell
	void addSightBlockerCoi() { ++m_sightBlockerCoiCount; }
	void removeSightBlockerCoi() { DEBUG_ASSERTCRASH(m_sightBlockerCoiCount > 0, ("sight blocker coi count underflow")); --m_sightBlockerCoiCount; }
	Int getCellX() const { return m_cellX; }
	Int getCellY() const { return m_cellY; }

	void addLooker( Int playerIndex );
	void removeLooker( Int playerIndex );
	void addShrouder( Int playerIndex );
	void removeShrouder( Int playerIndex );
	CellShroudStatus getShroudStatusForPlayer( Int playerIndex ) const;
	void addAirLooker( Int playerIndex );
	void removeAirLooker( Int playerIndex );
	Bool isAirSeenByPlayer( Int playerIndex ) const { return m_airLookers[playerIndex] > 0; }

	// @todo: All of these are inline candidates
	UnsignedInt getThreatValue( Int playerIndex );
	void addThreatValue( Int playerIndex, UnsignedInt threatValue );
	void removeThreatValue( Int playerIndex, UnsignedInt threatValue );

	UnsignedInt getCashValue( Int playerIndex );
	void addCashValue( Int playerIndex, UnsignedInt cashValue );
	void removeCashValue( Int playerIndex, UnsignedInt cashValue );

	void invalidateShroudedStatusForAllCois(Int playerIndex);
	void sightChanged( Int playerIndex, CellShroudStatus oldShroud, CellShroudStatus newShroud );		///< to what stands in it, and to the screen of whoever looks
	void updateSeenStructures(Int playerIndex, CellShroudStatus oldShroud, CellShroudStatus newShroud);	///< this cell just changed for that player: who kept or lost sight of which structure

#ifdef PM_CACHE_TERRAIN_HEIGHT
	inline Real getLoTerrain() const { return m_loTerrainZ; }
	inline Real getHiTerrain() const { return m_hiTerrainZ; }
#endif

	void getCellCenterPos(Real& x, Real& y);

	inline CellAndObjectIntersection *getFirstCoiInCell() { return m_firstCoiInCell; }
	inline const void *getHotFieldsAddress() const { return &m_firstCoiInCell; }	///< for a prefetch hint only

	#ifdef _DEBUG
	void validateCoiList();
	#endif

	// intended only for CellAndObjectIntersection.
	void friend_addToCellList(CellAndObjectIntersection *coi);

	// intended only for CellAndObjectIntersection.
	void friend_removeFromCellList(CellAndObjectIntersection *coi);
};

//=====================================
/** 
	A PartitionData is the part of an Object that understands
	how to maintain the Object in the space partitioning system.
*/
//=====================================
class PartitionData : public MemoryPoolObject
{
	MEMORY_POOL_GLUE_WITH_USERLOOKUP_CREATE(PartitionData, "PartitionDataPool" )		

private:

	enum DirtyStatus
	{
		NOT_DIRTY,
		NEED_COLLISION_CHECK,
		NEED_CELL_UPDATE_AND_COLLISION_CHECK
	};

	Object											*m_object;								///< Object this module is for
	Int													m_doneFlag;								///< beside m_object: a range query reads both of every COI it walks
	Int													m_coiInUseCount;					///< number of COIs that are actually in use; the whole-map walk reads it with m_object and m_next
	GhostObject										*m_ghostObject;							///< Temporary object used when real object is gone but player thinks it's there because of fog.
	PartitionData								*m_next;									///< next module in master list
	PartitionData								*m_prev;									///< prev module in master list
	PartitionData								*m_nextDirty;
	PartitionData								*m_prevDirty;
	std::atomic<unsigned long long>	m_gatherMark;			///< (G54) a split gathering search's tag << 32 | the earliest walk position that met it; only that search reads it, and only for a module in more than one cell; after the hot fields, which the old walks read

	Int													m_coiArrayCount;					///< number of COIs allocated (may be more than are in use)
	CellAndObjectIntersection		*m_coiArray;							///< The array of COIs
	Int													m_countedPlayer;					///< player index this module's COIs are counted under in their cells, -1 for none
	Bool												m_sightBlocker;						///< its COIs count in their cells' m_sightBlockerCoiCount; fixed from attachToObject on
	Bool												m_noCollide;							///< its Object is KINDOF_NO_COLLIDE, for collidesWith
	UnsignedInt									m_moverStamp;							///< (G133) which update it was last a mover of (PartitionContactList::addMover)
	Int													m_moverOrder;							///< (G133) and its place among that update's
	DirtyStatus									m_dirtyStatus;
	const PartitionCell					*m_lastCell;							///< The last cell I thought my center was in.
	/* 2026-11-21: the fill that put an Object's module into its cells.  Every fill takes the
		 module out of all its cells and puts it at the front of each one, so every cell lists its objects
		 newest fill first, and the stamp is that order for all of them at once.  The place and the
		 facing are what that fill used: an object moved after the frame's partition update is still in
		 the cells of the place before, until the next update. */
	UnsignedInt									m_fillStamp;							///< which fill it was, in the partition manager's count; 0 = not filled yet
	Coord3D											m_fillPos;								///< where the object stood for it
	Real												m_fillAngle;							///< and which way it faced
	// (2026-11-25, the 64 player version) each player's view of the object, a byte a player (an ObjectShroudStatus is 0..6) and
	// after the fields above, so 64 players' worth does not push them apart
	UnsignedByte								m_shroudedness[MAX_PLAYER_COUNT];						
	UnsignedByte								m_shroudednessPrevious[MAX_PLAYER_COUNT];	///<previous frames value of m_shroudedness						
	Bool												m_everSeenByPlayer[MAX_PLAYER_COUNT];		///<whether this object has ever been seen by a given player.
	
	/**
		Given a shape's geometry and size parameters, calculate the maximum number of COIs
		that the object could possibly occupy.
	*/
	Int calcMaxCoiForShape(GeometryType geom, Real majorRadius, Real minorRadius, Bool isSmall);

	/**
		Given an object's geometry and size parameters, calculate the maximum number of COIs
		that the object could possibly occupy. (This simply extracts the information from the object
		and calls calcMaxCoiForShape.)
	*/
	Int calcMaxCoiForObject();

	/**
		allocate the array of COIs (m_coiArray) for this module.
	*/
	void allocCoiArray();

	/** 
		free the array of COIs (m_coiArray) for this module (if any).
	*/
	void freeCoiArray();

	/**
			marks self as touching no cells. (and any previous cells as not touching self!)
	*/
	void removeAllTouchedCells();									

	/**
		this discards all current 'touch' information (via removeAllTouchedCells) and recalculates
		the cells touched by this module, based on the object's geometry. this will be called frequently and so
		needs to be as efficient as possible.
	*/
	void updateCellsTouched( const Coord3D *fillPos = NULL, Real fillAngle = 0.0f, UnsignedInt fillStamp = 0 );

	/** (G130, rules generation 42) TRUE when a fill here would touch the very cells this module is filed in, in the same order:
		* a unit on the move leaves its cells about one tick in ten, and was taken out of all of them and put back every tick. */
	Bool fillWouldBeTheSame( GeometryType geom, Bool isSmall, const Coord3D &pos, Real angle, Real majorRadius, Real minorRadius ) const;

	/**
		If you imagine the array of Partition Cells as pixels, then this method
		'sets' the pixel [cell] at cell coordinate (x, y).
	*/
	void addSubPixToCoverage(PartitionCell *cell);

	/**
		fill in the pixels covered by the given 'small' shape with the given
		center and radius. 'small' shapes are special in that they
		are always assumed to cover at most 4 Cells, and so we can use
		a more efficient special-purpose filler, rather than a general
		rasterizer.
	*/
	void doSmallFill(
		Real centerX,
		Real centerY,
		Real radius
	);

	/// helper function for doCircleFill.
	void hLineCircle(Int x1, Int x2, Int y);

	/**
		fill in the pixels covered by the given circular shape with the given
		center and radius. Note that this is used for both spheres and cylinders.
	*/
	/**
		The same fill, asking whether the circle actually reaches each cell rather than drawing a
		midpoint-circle outline and filling between its spans.
	*/
	void doCircleFillPrecise(Real centerX, Real centerY, Real radius);

	void doCircleFill(
		Real centerX,
		Real centerY,
		Real radius
	);

	/**
		fill in the pixels covered by the given rectangular shape with the given
		center, dimensions, and rotation.
	*/
	void doRectFill(
		Real centerX,
		Real centerY,
		Real halfsizeX,
		Real halfsizeY,
		Real angle
	);

	/**
		do a careful test of the geometries of 'this' and 'that', and return
		true iff the geometries touch (or intersect). if true is returned,
		loc will be filled in to the collision location, and normal will be
		filled in to the normal to the surface of 'this' at the collide location.
	*/
	Bool collidesWith(const PartitionData *that, CollideLocAndNormal *cinfo) const;

public:

	PartitionData();

	void attachToObject( Object* object );
	void detachFromObject( void );
	void attachToGhostObject(GhostObject* object);
	void detachFromGhostObject(void);

	void setNext( PartitionData *next ) { m_next = next; }			///< set next pointer
	PartitionData *getNext( void ) { return m_next; }						///< get the next pointer
	void setPrev( PartitionData *prev ) { m_prev = prev; }			///< set the prev pointer
	PartitionData *getPrev( void ) { return m_prev; }						///< get the prev pointer

	/// mark the given module as being "dirty", needing recalcing during next update phase.
	// if needToUpdateCells is true, we'll recalc the partition cells it touches and do collision testing.
	// if needToUpdateCells is false, we'll just do the collision testing.
	void makeDirty(Bool needToUpdateCells);

	Bool isInNeedOfUpdatingCells() const { return m_dirtyStatus == NEED_CELL_UPDATE_AND_COLLISION_CHECK; }
	Bool isInNeedOfCollisionCheck() const { return m_dirtyStatus != NOT_DIRTY; }

	void invalidateShroudedStatusForPlayer(Int playerIndex);
	void invalidateShroudedStatusForAllPlayers();

	Bool isInSightOf(Int playerIndex);	///< is any cell it touches clear for that player, read straight from the cells
	Bool isFullyShroudedFor(Int playerIndex);	///< is every cell it touches shrouded for that player

	ObjectShroudStatus getShroudedStatus(Int playerIndex);
	/// (G150) whether that would be CLEAR or PARTIAL_CLEAR, from the cells alone: nothing is kept, no ghost is made or let go, so a
	/// look between two ticks may ask it beside the client's work
	Bool isInSightOf(Int playerIndex) const;
	/// (G104) whether getShroudedStatus would only read for this player (its answer is cached): a pass on the job pool may ask then
	Bool isShroudedStatusCached(Int playerIndex) const;

	inline Int wasSeenByAnyPlayers() const	///<check if a player in the game has seen the object but is now looking at fogged version.
	{	
		// i is declared outside the loop because the trailing return reads it:
		// under VC6 for-scope that was MAX_PLAYER_COUNT, and callers treat any
		// value >= MAX_PLAYER_COUNT as "nobody".
		// (the 64 player version) the game's player slots; past them nobody has seen anything
		for (Int i=0; i<PartitionCell::s_playerSlots; i++)
			if (m_everSeenByPlayer[i] && m_shroudedness[i] == OBJECTSHROUD_FOGGED)
				return i;
		return MAX_PLAYER_COUNT;
	}


	Int getControllingPlayerIndex() const;

	/**
		enumerate the objects that share space with 'this' 
		(ie, the objects in the same Partition Cells) and
		add 'em to the given contact list. also, if self
		is intersecting the ground, add it to the list as a possible
		collide-with-ground.
	*/
	void addPossibleCollisions(PartitionContactList *ctList);

	Object *getObject() { return m_object; }				///< return the Object that owns this module
	const Object *getObject() const { return m_object; }				///< return the Object that owns this module
	void friend_setObject(Object *object) { m_object = object;}	///< to be used only by the partition manager.
	GhostObject *getGhostObject() const { return m_ghostObject; }	///< return the ghost object that serves as fogged memory of object.
	void friend_setGhostObject(GhostObject *object) {m_ghostObject=object;}	///<used by ghost object manager to free link to partition data.
	void friend_setShroudednessPrevious(Int playerIndex,ObjectShroudStatus status); ///<only used to restore state after map border resizing and/or xfer!
	/// (G137) the status for this player is worked out and stands: getShroudedStatus only hands it out
	Bool isShroudedStatusKnown( Int playerIndex ) const
	{
		return m_shroudedness[ playerIndex ] != OBJECTSHROUD_INVALID && m_shroudedness[ playerIndex ] != OBJECTSHROUD_INVALID_BUT_PREVIOUS_VALID;
	}
	ObjectShroudStatus friend_getShroudednessPrevious(Int playerIndex) {return (ObjectShroudStatus)m_shroudednessPrevious[playerIndex];}
	
	void friend_removeAllTouchedCells() { removeAllTouchedCells(); }	///< this is only for use by PartitionManager
	void friend_updateCellsTouched()	{ updateCellsTouched(); } ///< this is only for use by PartitionManager
	Bool stayInCells( void );					///< (G138) only for use by PartitionManager::update: updateCellsTouched when no cell changes, on a helper
	/// 2026-11-21: the fill the save had, made again where it was made, with its own stamp
	void friend_refillFromSave( const Coord3D *pos, Real angle, UnsignedInt stamp ) { updateCellsTouched( pos, angle, stamp ); }
	UnsignedInt friend_getFillStamp() const { return m_fillStamp; }	///< 0 = never filled
	void friend_setFillStamp( UnsignedInt stamp ) { m_fillStamp = stamp; }
	const Coord3D *friend_getFillPos() const { return &m_fillPos; }
	Real friend_getFillAngle() const { return m_fillAngle; }
	Int friend_getDirtyStatus() const { return (Int)m_dirtyStatus; }	///< 0 not dirty, 1 collision check, 2 cells and collision check
	PartitionData *friend_getNextDirty() const { return m_nextDirty; }
	const PartitionCell *friend_getLastCell() const { return m_lastCell; }	///< (G115b) for PartitionManager::update's early look recordings
	void friend_restoreDirty( Int status );	///< back on the dirty list, at its head, as the save had it
	Int friend_getCoiInUseCount() { return m_coiInUseCount; } ///< this is only for use by PartitionManager
	/// (G132) reads a byte of its hot lines and of each line of its COIs, for GameLogic::warmUpForTick; the result means nothing
	UnsignedInt touchForSearches( void ) const
	{
		const volatile UnsignedByte *own = (const volatile UnsignedByte *)this;
		UnsignedInt sum = own[ 0 ] + own[ 64 ] + own[ 128 ];
		const volatile UnsignedByte *coi = (const volatile UnsignedByte *)m_coiArray;
		for( Int at = 0, end = m_coiInUseCount * (Int)sizeof( CellAndObjectIntersection ); coi != NULL && at < end; at += 64 )
			sum += coi[ at ];
		return sum;
	}
	Int friend_getCountedPlayer() const { return m_countedPlayer; } ///< only for CellAndObjectIntersection
	Bool friend_isSightBlocker() const { return m_sightBlocker; } ///< only for CellAndObjectIntersection
	void refreshCountedPlayer();	///< move this module's per-player cell counts to its Object's current controlling player
	Bool friend_collidesWith(const PartitionData *that, CollideLocAndNormal *cinfo) const { return collidesWith(that, cinfo); }	///< this is only for use by PartitionContactList
	// (G133) for PartitionContactList and PartitionManager::update only
	inline Bool friend_isNoCollide( void ) const { return m_noCollide; }
	inline void friend_setMover( UnsignedInt stamp, Int order ) { m_moverStamp = stamp; m_moverOrder = order; }
	inline Bool friend_isMoverBefore( UnsignedInt stamp, Int order ) const { return m_moverStamp == stamp && m_moverOrder < order; }
	inline CellAndObjectIntersection *friend_getCoiArray( void ) const { return m_coiArray; }

	// these are only for use by getClosestObjects.
	// (note, if we ever use other bits in this, smarten this up...)
	Int friend_getDoneFlag() { return m_doneFlag; }
	void friend_setDoneFlag(Int i) { m_doneFlag = i; }

	/** (G54) Only for a big gathering search split over the logic's helpers (getClosestObjects): TRUE when
		* walk position `at` is the earliest of this module's cells the search `tag` has met so far, which the
		* search then looks at; FALSE when a cell earlier in the walk already has it.  Atomic: several helpers
		* walk at once.  Nothing but that search reads the mark. */
	Bool friend_claimGatherMark( UnsignedInt tag, UnsignedInt at )
	{
		const unsigned long long mine = ( (unsigned long long)tag << 32 ) | (unsigned long long)at;
		unsigned long long seen = m_gatherMark.load( std::memory_order_relaxed );
		for( ;; )
		{
			if( (UnsignedInt)( seen >> 32 ) == tag && (UnsignedInt)( seen & 0xffffffffull ) <= at )
				return FALSE;
			if( m_gatherMark.compare_exchange_weak( seen, mine, std::memory_order_relaxed, std::memory_order_relaxed ) )
				return TRUE;
		}
	}
	/** (G54) after the helpers are done: did walk position `at` keep this module for search `tag`? */
	Bool friend_isGatherMark( UnsignedInt tag, UnsignedInt at ) const
	{
		return m_gatherMark.load( std::memory_order_relaxed ) == ( ( (unsigned long long)tag << 32 ) | (unsigned long long)at );
	}

	inline Bool isInListDirtyModules(PartitionData* const* pListHead) const
	{
		Bool result = (*pListHead == this || m_prevDirty || m_nextDirty);
		DEBUG_ASSERTCRASH(result == (m_dirtyStatus != NOT_DIRTY), ("dirty flag mismatch"));
		return result;
	}
	inline void prependToDirtyModules(PartitionData** pListHead)
	{
		DEBUG_ASSERTCRASH((m_dirtyStatus != NOT_DIRTY), ("dirty flag mismatch"));
		m_nextDirty = *pListHead;
		if (*pListHead)
			(*pListHead)->m_prevDirty = this;
		*pListHead = this;
	}
	void removeFromDirtyModules(PartitionData** pListHead)
	{
		m_dirtyStatus = NOT_DIRTY;
		if (m_nextDirty)
			m_nextDirty->m_prevDirty = m_prevDirty;
		if (m_prevDirty)
			m_prevDirty->m_nextDirty = m_nextDirty;
		else
			*pListHead = m_nextDirty;
		m_prevDirty = 0;
		m_nextDirty = 0;
	}

};

//=====================================
/**
	this is an ABC. PartitionData::iterate allows you to pass multiple filters
	to filter out objects you don't want. it calls this method on the objects
	in question; any that get false returned, are not iterated. Note that
	either modMain or posMain will be null, but not both: the filter must be aware
	of this, and respond appropriately. (ie, the filter may be used for filtering
	against an object, or against a position.)
*/
class PartitionFilter
{
public:
	virtual Bool allow(Object *objOther) = 0;
	/** (G54) TRUE only for a filter whose allow() reads and never writes - no cache filled, no counter,
		* no search of its own - and calls nothing that does, so the logic's helpers may run it on several
		* objects at once (a big gathering search, getClosestObjects).  The default is FALSE. */
	virtual Bool isParallelSafe() const { return FALSE; }
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() = 0;
#endif
};

//=====================================
/** 
	Reject any objects that aren't currently flying.
*/
class PartitionFilterIsFlying : public PartitionFilter
{
public:
	PartitionFilterIsFlying() { }
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterIsFlying"; }
#endif
};

//=====================================
class PartitionFilterWouldCollide : public PartitionFilter
{
private:
	Coord3D m_position;
	GeometryInfo m_geom;
	Real m_angle;
  Bool m_desiredCollisionResult;  // collision must match this for allow to return true
public:
	PartitionFilterWouldCollide(const Coord3D& pos, const GeometryInfo& geom, Real angle, Bool desired);
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterWouldCollide"; }
#endif
};

//=====================================
/** 
	Reject any objects that aren't controlled by the same player.
*/
class PartitionFilterSamePlayer : public PartitionFilter
{
private:
	const Player *m_player;
public:
	PartitionFilterSamePlayer(const Player *player) : m_player(player) { }
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterSamePlayer"; }
#endif
};

//=====================================
/** 
	Reject any objects that don't match the alliance
	affiliations compared with 'm_obj'. You 
	may reject objects that are allied, neutral,
	or enemy with respect to it.
*/
class PartitionFilterRelationship : public PartitionFilter
{
private:
	const Object *m_obj;
	Int m_flags;
public:
	enum RelationshipAllowTypes
	{
		ALLOW_ALLIES					= (1<<ALLIES),		///< allow objects that m_obj considers allies
		ALLOW_ENEMIES					= (1<<ENEMIES),		///< allow objects that m_obj considers enemy 
		ALLOW_NEUTRAL					= (1<<NEUTRAL)		///< allow objects that m_obj considers neutral
	};
	PartitionFilterRelationship(const Object *obj, Int flags) : m_obj(obj), m_flags(flags) { }
	virtual Bool isParallelSafe() const { return TRUE; }	///< (G54c) Object::getRelationship, read only
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterRelationship"; }
#endif
};

//=====================================
/**
	Reject any objects that aren't on the specific 
	team.
*/
class PartitionFilterAcceptOnTeam : public PartitionFilter
{
private:
	const Team *m_team;
public:
	PartitionFilterAcceptOnTeam(const Team *team);
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterAcceptOnTeam"; }
#endif
};

//=====================================
/**
	Reject any objects that aren't on the specific 
	squad.
*/
class PartitionFilterAcceptOnSquad : public PartitionFilter
{
private:
	const Squad *m_squad;
public:
	PartitionFilterAcceptOnSquad(const Squad *squad);
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterAcceptOnSquad"; }
#endif
};

//=====================================
/** 
	Reject any objects that are not within clear line-of-sight
	of a given object. "Line of sight" takes into account
	terrain (ie, no hills between 'em) but does not
	yet take into account structures. Note that this
	requires more computation that other filters, so
	this should generally put toward the end of the filter
	list so that simpler filters can reject other (simpler)
	cases earlier.
*/
class PartitionFilterLineOfSight : public PartitionFilter
{
private:
	const Object *m_obj;
public:
	PartitionFilterLineOfSight(const Object *obj);
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterLineOfSight"; }
#endif
};

//=====================================
/**
	Only objects that Can Possibly be attacked by the given object
*/
class PartitionFilterPossibleToAttack : public PartitionFilter
{
private:
	const Object *m_obj;
	CommandSourceType m_commandSource;
	AbleToAttackType m_attackType;
public:
	PartitionFilterPossibleToAttack(AbleToAttackType t, const Object *obj, CommandSourceType commandSource);
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterPossibleToAttack"; }
#endif
};

//=====================================
/**
	Only objects that Can Possibly be entered by the given object
*/
class PartitionFilterPossibleToEnter : public PartitionFilter
{
private:
	const Object *m_obj;
	CommandSourceType m_commandSource;

public:
	PartitionFilterPossibleToEnter(const Object *obj, CommandSourceType commandSource);
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterPossibleToEnter"; }
#endif
};

//=====================================
/**
	Only objects that Can Possibly be hijacked by the given object
*/
class PartitionFilterPossibleToHijack : public PartitionFilter
{
private:
	const Object *m_obj;
	CommandSourceType m_commandSource;

public:
	PartitionFilterPossibleToHijack(const Object *obj, CommandSourceType commandSource);
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterPossibleToHijack"; }
#endif
};

//=====================================
/**
 * Accept only the last object who attacked me. Very fast.
 */
class PartitionFilterLastAttackedBy : public PartitionFilter
{
private:
	ObjectID m_lastAttackedBy;
public:
	PartitionFilterLastAttackedBy(Object *obj);
	virtual Bool allow(Object *other);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterLastAttackedBy"; }
#endif
};

//=====================================
/** 
	Only objects that match the given masks are accepted.
*/
class PartitionFilterAcceptByObjectStatus : public PartitionFilter
{
private:
	ObjectStatusMaskType m_mustBeSet, m_mustBeClear;
public:
	PartitionFilterAcceptByObjectStatus( ObjectStatusMaskType mustBeSet, ObjectStatusMaskType mustBeClear) : m_mustBeSet(mustBeSet), m_mustBeClear(mustBeClear) { }
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterAcceptByObjectStatus"; }
#endif
};

//=====================================
/** 
	Just like PartitionFilterAcceptByObjectStatus, except that objects
	that match the given masks are REJECTED.
*/
class PartitionFilterRejectByObjectStatus : public PartitionFilter
{
private:
	ObjectStatusMaskType m_mustBeSet, m_mustBeClear;
public:
	PartitionFilterRejectByObjectStatus( ObjectStatusMaskType mustBeSet, ObjectStatusMaskType mustBeClear ) 
		: m_mustBeSet(mustBeSet), m_mustBeClear(mustBeClear) 
	{ 
	}
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterRejectByObjectStatus"; }
#endif
};

//=====================================
/** 
	Objects that are stealthed and not detected or disguised are accepted or rejected based on allow bool.
*/
class PartitionFilterStealthedAndUndetected : public PartitionFilter
{
private:
	const Object *m_obj;
	Bool m_allow;
public:
	PartitionFilterStealthedAndUndetected( const Object *obj, Bool allow ) { m_obj = obj; m_allow = allow; } 
	/// (G54c) status bits, the disguise (StealthUpdate's two getters), the players' relations and a container's
	/// passengers, all read only
	virtual Bool isParallelSafe() const { return TRUE; }
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterStealthedAndUndetected"; }
#endif
};

//=====================================
/** 
	Only objects that match the given masks are accepted.
*/
class PartitionFilterAcceptByKindOf : public PartitionFilter
{
private:
	KindOfMaskType m_mustBeSet, m_mustBeClear;
public:
	PartitionFilterAcceptByKindOf(const KindOfMaskType& mustBeSet, const KindOfMaskType& mustBeClear) : m_mustBeSet(mustBeSet), m_mustBeClear(mustBeClear) { }
	virtual Bool allow(Object *objOther);
	virtual Bool isParallelSafe() const { return TRUE; }	///< (G109) the template's kinds, read only
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterAcceptByKindOf"; }
#endif
};

//=====================================
/**
	(G109) Reject one object, by its id: a unit's own target picks pass over the target its last attack path found no
	firing spot for (AIUpdateInterface::getUnreachableVictim, rules generation 20).
*/
class PartitionFilterRejectObjectID : public PartitionFilter
{
private:
	ObjectID m_id;
public:
	PartitionFilterRejectObjectID(ObjectID id) : m_id(id) { }
	virtual Bool allow(Object *objOther);
	virtual Bool isParallelSafe() const { return TRUE; }
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterRejectObjectID"; }
#endif
};

//=====================================
/**
	(G113) Reject a few objects, by their ids: a unit's own target picks pass over every target its attack paths found no
	firing spot for lately (AIUpdateInterface::getUnreachableVictims, rules generation 24: up to 17; one id before it).
*/
class PartitionFilterRejectObjectIDs : public PartitionFilter
{
public:
	enum { MAX_IDS = 17 };
private:
	ObjectID m_ids[ MAX_IDS ];
	Int m_count;
public:
	PartitionFilterRejectObjectIDs(const ObjectID *ids, Int count) : m_count(0)
	{
		for (Int i = 0; i < count && i < MAX_IDS; ++i)
			m_ids[ m_count++ ] = ids[ i ];
	}
	virtual Bool allow(Object *objOther);
	virtual Bool isParallelSafe() const { return TRUE; }
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterRejectObjectIDs"; }
#endif
};

//=====================================
/** 
	Just like PartitionFilterAcceptByKindOf, except that objects
	that match the given masks are REJECTED.
*/
class PartitionFilterRejectByKindOf : public PartitionFilter
{
private:
	KindOfMaskType m_mustBeSet, m_mustBeClear;
public:
	PartitionFilterRejectByKindOf(const KindOfMaskType& mustBeSet, const KindOfMaskType& mustBeClear) 
		: m_mustBeSet(mustBeSet), m_mustBeClear(mustBeClear) 
	{ 
	}
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterRejectByKindOf"; }
#endif
};

//=====================================
/** 
 * Reject any objects "behind" the given object.
 * This is a 3D check.
 */
class PartitionFilterRejectBehind: public PartitionFilter
{
private:
	Object *m_obj;
public:
	PartitionFilterRejectBehind( Object *obj );
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterRejectBehind"; }
#endif
};

//=====================================
/**
 * Allow only living victims
 */
class PartitionFilterAlive : public PartitionFilter
{
public:
	PartitionFilterAlive(void) { }
	virtual Bool isParallelSafe() const { return TRUE; }	///< (G54c) a status bit
protected:
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterAlive"; }
#endif
};

//=====================================
/**
 * If obj is on the map, reject all off-map objects.
 * If obj is off the map, reject all on-map objects.
 */
class PartitionFilterSameMapStatus : public PartitionFilter
{
private:
	const Object *m_obj;
public:
	PartitionFilterSameMapStatus(const Object *obj) : m_obj(obj) { }
	virtual Bool isParallelSafe() const { return TRUE; }	///< (G54c) two status bits
protected:
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterSameMapStatus"; }
#endif
};

//=====================================
/**
 * If obj is on the map, accept it.
 */
class PartitionFilterOnMap : public PartitionFilter
{
public:
	PartitionFilterOnMap() { }
protected:
	virtual Bool allow(Object *objOther);
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterOnMap"; }
#endif
};

//=====================================
/**
 * Reject buildings, unless they can attack, or 
 * we are the computer-controlled AI and the building
 * is owned by the enemy.
 */
class PartitionFilterRejectBuildings : public PartitionFilter
{
private:
	const Object *m_self;
	Bool m_acquireEnemies;
public:
	PartitionFilterRejectBuildings(const Object *o);
	/** (G54) allow() reads the two objects, their players' relations, a garrison's apparent owner and
		* Object::isAbleToAttack, which reads status, the container's seats, the slaver and the turrets. */
	virtual Bool isParallelSafe() const { return TRUE; }
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterRejectBuildings"; }
#endif
};

//=====================================
/**
 * Accept/Reject Insignificant buildings
 * Note: This will allow things that 
 */
class PartitionFilterInsignificantBuildings : public PartitionFilter
{
private:
	Bool m_allowNonBuildings;
	Bool m_allowInsignificant;
public:
	PartitionFilterInsignificantBuildings(Bool allowNonBuildings, Bool allowInsignificant) : 
			m_allowNonBuildings(allowNonBuildings), m_allowInsignificant(allowInsignificant) {}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterInsignificantBuildings"; }
#endif
};

//=====================================
/**
 * Accept if they are at least partly clear, not wholly fogged or shrouded, or, given a radar
 * player, if that player's radar tracks them in the fog (RadarCoverageBehavior::isTracked)
 */
class PartitionFilterFreeOfFog : public PartitionFilter
{
private:
	Int m_comparisonIndex;
	const Player *m_radar;
public:
	PartitionFilterFreeOfFog(Int toWhom, const Player *radar = NULL) :
			m_comparisonIndex(toWhom), m_radar(radar){}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterFreeOfFog"; }
#endif
};

//=====================================
/**
 * Accept repulsor (enemies, or flagged as repulsor).
 */
class PartitionFilterRepulsor : public PartitionFilter
{
private:
	const Object *m_self;
public:
	PartitionFilterRepulsor(const Object *o) : m_self(o) { }
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterRepulsor"; }
#endif
};

//=====================================
/**
 * Reject all objects outside of the irregularly shaped area defined by the set of points
 * passed in at creation. This is done using the even-odd rule against the points, assuming
 * that the area is closed.
 */
class PartitionFilterIrregularArea : public PartitionFilter
{
private:
	Coord3D *m_area;
	Int m_numPointsInArea;

public:
	PartitionFilterIrregularArea(Coord3D* area, Int numPointsInArea) : m_area(area), m_numPointsInArea(numPointsInArea) {}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterIrregularArea"; }
#endif
};

//=====================================
/**
 * Reject all objects inside the irregularly trigger area
 * passed in at creation. This is done using the even-odd rule against the points, assuming
 * that the area is closed.
 */
class PartitionFilterPolygonTrigger : public PartitionFilter
{
private:
	const PolygonTrigger *m_trigger;

public:
	PartitionFilterPolygonTrigger(const PolygonTrigger *trigger) : m_trigger(trigger) {}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterPolygonTrigger"; }
#endif
};

//=====================================
/**
 * Reject all objects that aren't (or are) the player
 * passed in at creation. .
 */
class PartitionFilterPlayer : public PartitionFilter
{
private:
	const Player *m_player;
	Bool  m_match;

public:
	PartitionFilterPlayer(const Player *player, Bool match) : m_player(player), m_match(match) {}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterPlayer"; }
#endif
};

//=====================================
/**
 * Allow or reject (based on match) all Objects whose affiliation matches one of those
 * specified by 
 */
class PartitionFilterPlayerAffiliation : public PartitionFilter
{
private:
	const Player *m_player;
	Bool  m_match;
	UnsignedInt m_affiliation;

public:
	// whichAffiliation should use AllowPlayerRelationship flags specified in PlayerList.h
	PartitionFilterPlayerAffiliation(const Player *player, UnsignedInt whichAffiliation, Bool match)
		: m_player(player), m_affiliation(whichAffiliation), m_match(match) 
	{
	}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterPlayerAffiliation"; }
#endif
};

//=====================================
/**
 * Accept all objects that aren't (or are) the thing
 * passed in at creation. .
 */
class PartitionFilterThing : public PartitionFilter
{
private:
	const ThingTemplate *m_tThing;
	Bool  m_match;

public:
	PartitionFilterThing(const ThingTemplate *thing, Bool match) : m_tThing(thing), m_match(match) {}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterThing"; }
#endif
};

//=====================================
/**
 * Accept all objects that can/cannot be garrisoned by anyone.
 */
class PartitionFilterGarrisonable : public PartitionFilter
{
private:
	Player *m_player;
	Bool  m_match;

public:
	PartitionFilterGarrisonable( Bool match ) : m_match(match) 
	{
		//Added By Sadullah Nader
		//Initializations 
		m_player = NULL;
		//
	}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterGarrisonable"; }
#endif
};

//=====================================
/**
 * Accept all objects that can/cannot be garrisoned by source *Player*.
 */
class PartitionFilterGarrisonableByPlayer : public PartitionFilter
{
private:
	Player *m_player;
	Bool  m_match;
	CommandSourceType m_commandSource;

public:
	PartitionFilterGarrisonableByPlayer( Player *player, Bool match, CommandSourceType commandSource ):
			m_player(player), m_match(match), m_commandSource(commandSource) 
	{
	}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterGarrisonableByPlayer"; }
#endif
};

//=====================================
/**
 * Accept all objects that are/n't unmanned. 
 */
class PartitionFilterUnmannedObject : public PartitionFilter
{
private:
	Bool  m_match;

public:
	PartitionFilterUnmannedObject( Bool match ) : m_match(match) {}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterUnmannedObject"; }
#endif
};

//=====================================
/**
 * Accept all objects that can/cannot have object X perform a command ability on them
 */
class PartitionFilterValidCommandButtonTarget : public PartitionFilter
{
private:
	Object *m_source;
	const CommandButton *m_commandButton;
	Bool m_match;
	CommandSourceType m_commandSource;

public:
	PartitionFilterValidCommandButtonTarget( Object *source, const CommandButton *commandButton, Bool match, CommandSourceType commandSource) : 
		m_source(source), m_commandButton(commandButton), m_match(match), m_commandSource(commandSource) {}
protected:
	virtual Bool allow( Object *other );
#if defined(_DEBUG) || defined(_INTERNAL)
	virtual const char* debugGetName() { return "PartitionFilterValidCommandButtonTarget"; }
#endif
};

//=====================================
/** 
	PartitionManager is the singleton class that manages the entire partition/collision
	system. It maintains the set of PartitionCells that correspond to the world system,
	and updates the PartitionDatas as needed during update phase.
*/
class PartitionManager : public SubsystemInterface, public Snapshot
{

private:

#ifdef FASTER_GCO
	typedef std::vector<ICoord2D>		OffsetVec;
	typedef std::vector<OffsetVec>	RadiusVec;
#endif

	PartitionData		*m_moduleList;		///< master partition module list

	Region3D				m_worldExtents;		///< should be same as TheTerrainLogic->getExtents()
	Real						m_cellSize;				///< edge size of each cell, in world coord space
	Real						m_cellSizeInv;		///< 1/cellSize (used for efficiency)
	Int							m_cellCountX;			///< number of cells, x
	Int							m_cellCountY;			///< number of cells, y
	Int							m_totalCellCount;	///< x * y
	PartitionCell*	m_cells;					///< array of cells
	// (2026-11-25, the 64 player version) the cells' per-player data, cell after cell, the game's player slots' worth each
	UnsignedShort*	m_cellCoiCounts;
	PlayerMaskType*	m_densePlayers;		///< (G115m) every cell's player mask, as PartitionCell::s_densePlayers
	UnsignedByte*		m_denseAny;				///< (G115m) 1 where a cell holds any COI, as PartitionCell::s_denseAny
	ShroudLevel*		m_cellShroud;
	Short*					m_cellAirLookers;
	Int*						m_cellThreat;
	Int*						m_cellCash;
	PartitionData*	m_dirtyModules;
	Bool						m_updatedSinceLastReset;	///< Used to force a return of OBJECTSHROUD_INVALID before update has been called.
	Bool						m_cellsFromSave;					///< see isKeepingCellsFromSave

	std::deque<SightingInfo *> m_pendingUndoShroudReveals;	///< Undos waiting for their frame, sorted by it: an unlook waits a constant and goes on the back, a timed reveal is inserted in order

	/* 2026-11-21: how the objects sit in the partition, which a load used to rebuild in the
		 order it happened to load them.  The master list is what a whole-map search walks; the order in
		 each cell is the order a search and the collision test find things in; and the dirty list holds
		 every object that touched another, put back so the next frame tests it again.  A load put each
		 of them in a different order, or emptied it, so a jump in a replay and the match played on with
		 different collisions and different finds where two things were as near.  Saved from version 4. */
	UnsignedInt			m_fillCount;							///< fills of objects' cells so far: the latest stamp
	struct LoadedLayoutEntry
	{
		ObjectID			id;
		UnsignedInt		stamp;
		Coord3D				pos;
		Real					angle;
	};
	std::vector< LoadedLayoutEntry >					m_loadedLayout;		///< the master list as saved, objects only, head first
	std::vector< std::pair< ObjectID, Int > >	m_loadedDirty;		///< the dirty list as saved, objects only, head first
	UnsignedInt			m_loadedFillCount;
	Bool						m_loadedLayoutPending;		///< a load has the above, for the update that ends it

	/* 2026-12-02: each cell keeps the lowest and highest ground in it (PM_CACHE_TERRAIN_HEIGHT), worked out
		 when the partition is set up - at the start of a game, and again whenever a script moves the border - and
		 never again, though a building flattens its ground and a crater digs one.  A load set the partition up from
		 the map before the save's heights were back, so after a jump the sight over a base saw the ground as it was
		 before the base went up (Mirror Madness, whose border moves).  The cells whose ground changed since the
		 partition was set up are marked; a save holds what those cells keep and a hash of every cell's two heights,
		 and a load works every other cell out from the ground the save brought back (version 5). */
	std::vector< UnsignedByte >	m_terrainChangedSinceInit;	///< per cell: its ground changed after its heights were worked out
	struct LoadedTerrainCell
	{
		Int index;
		Real loZ, hiZ;
	};
	std::vector< LoadedTerrainCell >	m_loadedTerrainCells;
	UnsignedInt			m_loadedTerrainHash;
	Bool						m_terrainCachePending;		///< a load has the above, for loadPostProcess
	Bool						m_terrainCacheFromGround;	///< an older save: every cell from the ground the save brought back
	void restoreLayoutFromSave( void );				///< the saved fills, oldest first, before the rest
	void finishLayoutFromSave( void );				///< the master list and the dirty list as saved
	void renumberFillStamps( void );					///< before the count runs out: the same order, from 1

#ifdef FASTER_GCO
	Int							m_maxGcoRadius;
	RadiusVec				m_radiusVec;
	/* (G54) m_radiusVec laid out end to end, ring after ring, and where each ring ends in it: a stretch of
		 the walk for each of the logic's helpers in a big gathering search (getClosestObjects) */
	std::vector<ICoord2D>	m_ringOffsets;
	std::vector<Int>			m_ringEnd;
#endif

	/* (G93) what walkRingsNearToFar needs to know how near a cell left unwalked could still put an object: the
		 widest object ever filled, how far anything has moved from where its cells were filled since the last
		 refill (this frame's moves), and how far anything ever sat from its fill without a refill coming (the
		 moves too small to dirty it, and a load's fills).  Never smaller than the truth; logic only. */
	Real						m_rwMaxRadius;
	Real						m_rwMaxRadiusOfPlayer[ MAX_PLAYER_COUNT ];	///< the widest of each player's: a search for some players' objects
	Real						m_rwFrameDrift;
	Real						m_rwCreepDrift;
	Bool						m_rwDriftKnown;			///< FALSE after a reset or a load: the first walk measures every object once
	void rwMeasureAll( void );

	/// (G54) a big gathering search on the logic's helpers: PG_SEARCHED, or the caller searches the old way
	enum { PG_SEARCHED, PG_NOT_BIG, PG_BIG_OLD_WAY };
	Int gatherRingInParallel( const Object *obj, const Coord3D *objPos, const Object *objToUse, Int cellCenterX, Int cellCenterY,
		Int maxRadiusLimit, Real maxDistSqr, Int distCalc, PartitionFilter **filters, SimpleObjectIterator *iterArg, PlayerMaskType onlyPlayers );
	Int gatherWholeMapInParallel( const Object *obj, const Coord3D *objPos, const Object *objToUse, Real maxDistSqr, Int distCalc,
		PartitionFilter **filters, SimpleObjectIterator *iterArg );

protected:

	/**
		This is an internal function that is used to implement the public 
		getClosestObject and iterateObjects calls. 
	*/
	Object *getClosestObjects(
		const Object *obj, 
		const Coord3D *pos, 
		Real maxDist, 
		DistanceCalculationType dc, 
		PartitionFilter **filters, 
		SimpleObjectIterator *iter,	// if nonnull, append ALL satisfactory objects to the iterator (not just the single closest)
		Real *closestDistArg,
		Coord3D *closestVecArg,
		PlayerMaskType onlyPlayers = PLAYERMASK_ALL
	);

	void shutdown( void );

	/// used to validate the positions for findPositionAround family of methods
	Bool tryPosition( const Coord3D *center, Real dist, Real angle,
										const FindPositionOptions *options, Coord3D *result );

	typedef Int (*CellAlongLineProc)(PartitionCell* cell, void* userData);

	Int iterateCellsAlongLine(const Coord3D& pos, const Coord3D& posOther, CellAlongLineProc proc, void* userData);
	
	// note iterateCellsBreadthFirst returns the cell index that made the CellBreadthFirstProc return
	// non-Zero.
	typedef Int (*CellBreadthFirstProc)(PartitionCell* cell, void* userData);
	Int iterateCellsBreadthFirst(const Coord3D *pos, CellBreadthFirstProc proc, void *userData);

#ifdef FASTER_GCO
	Int calcMinRadius(const ICoord2D& cur);
	void calcRadiusVec();
#endif

	// These are all friend functions now. They will continue to function as before, but can be passed into 
	// the DiscreteCircle::drawCircle function.
	friend void hLineAddLooker(Int x1, Int x2, Int y, void *playerIndex);
	friend void hLineRemoveLooker(Int x1, Int x2, Int y, void *playerIndex);
	friend void hLineAddShrouder(Int x1, Int x2, Int y, void *playerIndex);
	friend void hLineRemoveShrouder(Int x1, Int x2, Int y, void *playerIndex);

	friend void hLineAddThreat(Int x1, Int x2, Int y, void *threatValueParms);
	friend void hLineRemoveThreat(Int x1, Int x2, Int y, void *threatValueParms);
	friend void hLineAddValue(Int x1, Int x2, Int y, void *threatValueParms);
	friend void hLineRemoveValue(Int x1, Int x2, Int y, void *threatValueParms);

	/// add or take away a looker on every cell a sighting recorded as revealed
	void applyRecordedReveal( const SightingInfo *sighting, Bool reveal );

	/* (G173, exact) What the objects that changed cells mean to the cells round them - who looks at each, how much threat and worth lies
		 there - is only written down while they are filed, and then counted into the cells by the helpers, a strip of the map each. */
	void beginCellChanges( void );
	void makeCellChanges( void );
	void keepCellChange( Int what, Bool more, Int x, Int y, Int radius, const UnsignedByte *revealed, UnsignedInt amount, PlayerMaskType players );
	static void cellChangeStripJob( Int index, void *context );

	void processPendingUndoShroudRevealQueue(Bool considerTimestamp = TRUE);				///< keep popping and processing untill you get to one that is in the future
	void resetPendingUndoShroudRevealQueue();					///< Just delete everything in the queue without doing anything with them

public:

	void traceShroudState( void );		///< 2026-12-02: the replay trace - a hash of every cell's shroud and the undo queue
	void noteTerrainChanged( Real loX, Real loY, Real hiX, Real hiY );	///< 2026-12-02: the ground in this world rectangle has just changed
	void xferCellsPacked( Xfer *xfer );												///< (G216) every cell's fog, each cell as what differs from the one before it
	UnsignedInt terrainCacheHash( void ) const;							///< 2026-12-02: every cell's two kept heights, hashed

	PartitionManager( void );
	virtual ~PartitionManager( void );

	// --------------- inherited from Subsystem interface -------------
	virtual void init( void );			///< initialize
	virtual void reset( void );			///< system reset
	virtual void update( void );		///< system update

	/* Range queries made this logic frame, and objects looked at inside them. getClosestObjects is
		 the most expensive single function in an eight-player match; these say whether that is a few
		 huge queries or a great many small ones, which is not something a sampling profile can tell
		 you. GameLogic zeroes them at the top of its frame and the slow-frame log reads them. */
	static Int getQueryCountThisFrame( void );
	static Int getGatherCountThisFrame( void );		///< of those, the ones that keep every hit in a sorted iterator
	static Int getQueryObjectCountThisFrame( void );
	static void resetQueryCounts( void );
	/** (G54) the big gathering searches since the game started: split over the helpers (G54b: and of those, the
		* ones whose filters ran on the calling thread), done the old way (the helpers off), given back by a chunk
		* that ran out of room, the objects they found, and the time in them all (Clock_Ticks) */
	static void getBigGatherCounts( UnsignedInt &parallel, UnsignedInt &filteredHere, UnsignedInt &sequential,
		UnsignedInt &overflows, unsigned long long &found, long long &parallelTicks, long long &sequentialTicks );
	// ----------------------------------------------------------------

	// --------------- inherited from Snapshot interface --------------
	void crc( Xfer *xfer );
	void xfer( Xfer *xfer );
	void loadPostProcess( void );
	/// (G86f) the cells from..to of crc's walk, as crc checksums them (GameLogic::getCRC's runs, rules generation 2)
	void crcCells( Xfer *xfer, Int from, Int to );
	Int getTotalCellCount( void ) const { return m_totalCellCount; }

	inline Bool getUpdatedSinceLastReset( void ) const { return m_updatedSinceLastReset; }

	/** (G93) The ring walk of a gathering search (getClosestObjects with an iterator, iterateObjectsInRange's
		* ITER_FASTEST order), handing each object that passes the filters to visit() in the order the walk meets
		* it - the order such a gathering inserts them in - and asking canStop() before each ring whether anything
		* the walk has not met yet could still matter, given a distance (the dc distance) nothing unmet can be
		* nearer than.  The visitor's answer is its own; the walk changes nothing the game keeps. */
	class RingWalkVisitor
	{
	public:
		virtual ~RingWalkVisitor() {}
		virtual void visit( Object *other, Real distSqr ) = 0;
		virtual Bool canStop( Real nothingUnmetNearer ) = 0;
	};
	enum { RW_WALKED, RW_STOPPED, RW_NOT_RINGS, RW_GAVE_UP };
	/** RW_WALKED: every ring the gathering would have walked; RW_STOPPED: the visitor stopped it; RW_NOT_RINGS:
		* the gathering would have walked the master list instead (a whole-map search), nothing visited;
		* RW_GAVE_UP: past giveUpAfterRings rings and still not stopped, the visitor's answer is incomplete. */
	Int walkRingsNearToFar( const Object *obj, Real maxDist, DistanceCalculationType dc, PartitionFilter **filters,
		PlayerMaskType onlyPlayers, RingWalkVisitor &visitor, Int giveUpAfterRings );
	/// (G93) Object::reactToTransformChange: an object now stands drift from where its cells were filled
	void noteMoveDrift( Real drift, Bool refills );
	/// (G93) PartitionData::updateCellsTouched: a fill of an object this wide, this far from where it stands, of this player (-1 none)
	void noteFill( Real boundingRadius, Real drift, Int playerIndex );
	/// (G138) noteFill would raise a width it keeps: none of this player's, or none at all, has been this wide
	Bool isWidestOfPlayer( Real boundingRadius, Int playerIndex ) const
	{
		return boundingRadius > m_rwMaxRadius
			|| ( playerIndex >= 0 && playerIndex < MAX_PLAYER_COUNT && boundingRadius > m_rwMaxRadiusOfPlayer[ playerIndex ] );
	}
	/// (G93) PartitionData::refreshCountedPlayer: an object this wide now counts as this player's
	void noteRadiusOfPlayer( Real boundingRadius, Int playerIndex );

	void registerObject( Object *object );				///< add thing to system
	void unRegisterObject( Object *object );			///< remove thing from system
	void registerGhostObject( GhostObject* object);	///<recreate partition data needed to hold object (only used to restore after PM reset).
	void unRegisterGhostObject (GhostObject *object);	///< release partition data held for ghost object.

	void processEntirePendingUndoShroudRevealQueue(); ///< process every pending one regardless of timestamp

	/** A load of a save from version 3 on has every cell's shroud, air sight, threat and value as
			saved, each object's last look, shroud, threat and value with them, and the undo queue.  The
			first update after it only notes the cell each object stands in: the cell change it sees for
			every object would otherwise undo each sighting late, through the queue, and do it again at
			once, so every looker counted twice for a few seconds and a look the save did not have was
			added.  GameState clears it again after that update. */
	Bool isKeepingCellsFromSave( void ) const { return m_cellsFromSave; }
	UnsignedInt friend_nextFillStamp( void );	///< the stamp for an Object's fill being made now
	void stopKeepingCellsFromSave( void ) { m_cellsFromSave = FALSE; }

	/// return the number of PartitionCells in the x-dimension.
	Int getCellCountX() { DEBUG_ASSERTCRASH(m_cellCountX != 0, ("partition not inited")); return m_cellCountX; }

	/// return the number of PartitionCells in the y-dimension.
	Int getCellCountY() { DEBUG_ASSERTCRASH(m_cellCountY != 0, ("partition not inited")); return m_cellCountY; }

	/// return the PartitionCell located at cell coordinates (x,y).
	PartitionCell *getCellAt(Int x, Int y);
	const PartitionCell *getCellAt(Int x, Int y) const;
	/* (G156) a player's part of what a cell (one of the map's) holds, found without reading the cell itself: the per-player data
		 lies in blocks of its own, cell after cell, so the next cell's is PartitionCell::s_playerSlots further on */
	inline size_t friend_playerDataAt( Int x, Int y, Int player ) const { return (size_t)( y * m_cellCountX + x ) * PartitionCell::s_playerSlots + player; }
	inline ShroudLevel *friend_getShroudData( void ) const { return m_cellShroud; }
	inline Short *friend_getAirLookerData( void ) const { return m_cellAirLookers; }
	inline Int *friend_getThreatData( void ) const { return m_cellThreat; }
	inline Int *friend_getCashData( void ) const { return m_cellCash; }
	/* (G134, exact) The searches that come back at an even pace - an idle unit looking round, a guard its post, a moving one
		 those about it - are walked on the logic's helpers in the pause before the tick that will ask them, and the tick takes
		 the objects in range from there (PartitionManager.cpp). */
	void answerQueriesAhead( void );
	void forgetQueriesAhead( void );		///< a new match, a loaded one
	void endQueriesAhead( void );				///< (G139) no answer of the pause is taken any more this tick
	void answerQueriesLate( void );			///< (G140) once the units have moved: the searches the rest of the sweep is to ask
	static void answerQueryJob( Int index, void *context );
	Bool takeQueryAhead( const Object *obj, const Coord3D *objPos, Real maxDist, Int dc, PartitionFilter **filters,
		SimpleObjectIterator *iterArg, PlayerMaskType onlyPlayers );
	/// while it lives, a search round a place on this thread is this object's (a guard's round its post)
	class QueryAsker
	{
	public:
		QueryAsker( const Object *asker );
		~QueryAsker();
	};
	/// (G171) while it lives, this thread walks every search itself: one of many that do so at once, the logic thread among them
	class WalksItself
	{
	public:
		WalksItself( void );
		~WalksItself();
	};

	/// (G115m) the cell at (x, y) when it can hold an answer for these players - any COI at all for PLAYERMASK_ALL - else
	/// NULL, off the map too; asked of the dense copies, so a cell with nothing for the walk is never read
	inline PartitionCell *getCellWorthAWalk(Int x, Int y, PlayerMaskType onlyPlayers)
	{
		if (x < 0 || y < 0 || x >= m_cellCountX || y >= m_cellCountY)
			return NULL;
		const Int i = y * m_cellCountX + x;
		if (onlyPlayers != PLAYERMASK_ALL ? (m_densePlayers[i] & onlyPlayers) == 0 : m_denseAny[i] == 0)
			return NULL;
		return &m_cells[i];
	}

	/// A convenience funtion to reveal shroud at some location 
	// Queueing does not give you control of the timestamp to enforce the queue.  I own the delay, you don't.
	void doShroudReveal( Real centerX, Real centerY, Real radius, PlayerMaskType playerMask);
	void undoShroudReveal( Real centerX, Real centerY, Real radius, PlayerMaskType playerMask);
	void queueUndoShroudReveal( SightingInfo *sighting );	///< takes the sighting's recorded cells with it
	void doTimedShroudReveal( const Coord3D *center, Real radius, PlayerMaskType playerMask, UnsignedInt frames );	///< reveal now, undone after frames

	/** Reveal the circle around an eye except where a hill or a building stands between the eye and
		the ground, and record in the sighting which cells that was. The looker never hides behind
		itself or the building it sits in. The sighting's range is the furthest the looker could see
		from high ground; a cell lies inside it only as far as flatRange stretches from the height the
		looker stands above that cell. */
	void doBlockedShroudReveal( SightingInfo *sighting, const Object *looker, Real flatRange );

	void doShroudCover( Real centerX, Real centerY, Real radius, PlayerMaskType playerMask);
	void undoShroudCover( Real centerX, Real centerY, Real radius, PlayerMaskType playerMask);

	/// Perform threat map and value map updates.
	void doThreatAffect( Real centerX, Real centerY, Real radius, UnsignedInt threatVal, PlayerMaskType playerMask);
	void undoThreatAffect( Real centerX, Real centerY, Real radius, UnsignedInt threatVal, PlayerMaskType playerMask);
	void doValueAffect( Real centerX, Real centerY, Real radius, UnsignedInt valueVal, PlayerMaskType playerMask);
	void undoValueAffect( Real centerX, Real centerY, Real radius, UnsignedInt valueVal, PlayerMaskType playerMask);

	void getCellCenterPos(Int x, Int y, Real& xx, Real& yy);

	// find the cell that covers the world coords (wx,wy) and return its coords.
	void worldToCell(Real wx, Real wy, Int *cx, Int *cy);

	// given a distance in world coords, return the number of cells needed to cover that distance (rounding up)
	Int worldToCellDist(Real w);

	/** onlyPlayers, here and on the overloads below that take it, skips every cell no Object of those
		players touches. Pass it only when the filters already reject every Object outside them (an
		ALLOW_ENEMIES relationship filter with the asker's Team::getEnemyPlayerMask), so the answer is
		the one a full search gives. */
	Object *getClosestObject(
		const Object *obj,
		Real maxDist,
		DistanceCalculationType dc,
		PartitionFilter **filters = NULL,
		Real *closestDist = NULL,
		Coord3D *closestDistVec = NULL,
		PlayerMaskType onlyPlayers = PLAYERMASK_ALL
	);
	Object *getClosestObject(
		const Coord3D *pos,
		Real maxDist,
		DistanceCalculationType dc,
		PartitionFilter **filters = NULL,
		Real *closestDist = NULL,
		Coord3D *closestDistVec = NULL,
		PlayerMaskType onlyPlayers = PLAYERMASK_ALL
	);

	/** (G113f) The nearest object of each of up to CLOSEST_EACH_MAX templates from one spot, in one walk: for each,
		exactly what getClosestObject( pos, maxDist, dc, { PartitionFilterThing( template, TRUE ), otherFilters... } )
		gives, closestDist included (maxDist when none is found). */
	enum { CLOSEST_EACH_MAX = 16 };
	void getClosestObjectOfEachTemplate(
		const Coord3D *pos,
		Real maxDist,
		DistanceCalculationType dc,
		const ThingTemplate *const *templates,
		Int count,
		PartitionFilter **otherFilters,
		Object **closest,
		Real *closestDist
	);

	Real getRelativeAngle2D( const Object *obj, const Object *otherObj );
	Real getRelativeAngle2D( const Object *obj, const Coord3D *pos );

	void getVectorTo(const Object *obj, const Object *otherObj, DistanceCalculationType dc, Coord3D& vec);
	void getVectorTo(const Object *obj, const Coord3D *pos, DistanceCalculationType dc, Coord3D& vec);

	// just like 'getDistance', but return the dist-sqr, meaning we save a sqrt() call if you don't need it.
	Real getDistanceSquared(const Object *obj, const Object *otherObj, DistanceCalculationType dc, Coord3D *vec = NULL);
	Real getDistanceSquared(const Object *obj, const Coord3D *pos, DistanceCalculationType dc, Coord3D *vec = NULL);

	// just like 'getDistanceSquared', but return the dist-sqr where the obj is at goalPos.
	Real getGoalDistanceSquared(const Object *obj, const Coord3D *goalPos, const Object *otherObj, DistanceCalculationType dc, Coord3D *vec = NULL);
	Real getGoalDistanceSquared(const Object *obj, const Coord3D *goalPos, const Coord3D *otherPos, DistanceCalculationType dc, Coord3D *vec = NULL);

#ifdef PM_CACHE_TERRAIN_HEIGHT
	// note that the 2d positions aren't guaranteed to be the actual spot within the cell where the terrain
	// is lowest or highest.... just the center of the relevant cell. this function is used for rough-n-quick
	// estimates only.
	Bool estimateTerrainExtremesAlongLine(const Coord3D& startWorld, const Coord3D& endWorld, Real* minZ, Real* maxZ, Coord2D* minZPos, Coord2D* maxZPos);
#endif

#ifdef DUMP_PERF_STATS
	void getPMStats(double& gcoTimeThisFrameTotal, double& gcoTimeThisFrameAvg);
#endif

	/** (G355) A save's threads pack the cells' fog a piece each, 0 to pieces - 1, before one of them writes the block: xferCellsPacked takes
		* what is there, once, and packs it all itself where nothing is. */
	void packFogForSave( Int piece, Int pieces );

	/** (G348) Each object with a part in the grid's cells within `reach` of a place, straight out of the cells: for a question of the
		* drawing's, which is not to wait for the logic's searches between two steps, nor to leave a mark in their way.  One that lies in
		* several of the cells comes once for each. */
	template <class Visit> void visitObjectsNear( const Coord3D &pos, Real reach, Visit visit );

	SimpleObjectIterator *iterateObjectsInRange(
		const Object *obj,
		Real maxDist,
		DistanceCalculationType dc,
		PartitionFilter **filters = NULL,
		IterOrderType order = ITER_FASTEST,
		PlayerMaskType onlyPlayers = PLAYERMASK_ALL	///< as for getClosestObject
	);

	SimpleObjectIterator *iterateObjectsInRange(
		const Coord3D *pos,
		Real maxDist,
		DistanceCalculationType dc,
		PartitionFilter **filters = NULL,
		IterOrderType order = ITER_FASTEST,
		PlayerMaskType onlyPlayers = PLAYERMASK_ALL	///< as for getClosestObject
	);

	SimpleObjectIterator *iterateAllObjects(PartitionFilter **filters = NULL);		

	/**
		return the Objects that would (or would not) collide with the given
		geometry.
	*/
	SimpleObjectIterator* iteratePotentialCollisions(
		const Coord3D* pos, 
		const GeometryInfo& geom,
		Real angle,
		Bool use2D = false
	);
	
	Bool isColliding( const Object *a, const Object *b ) const;

	/** (G87i) TRUE when iteratePotentialCollisions( pos, geom, angle, use2D ) would hand obj back: the same distance (its
		bounding sphere within 1.1 of the geometry's) and the same collision test, without the walk over the cells.  For a
		caller that has the objects round a whole search in hand already (BuildAssistant::FixedBlockers). */
	Bool wouldBeAmongPotentialCollisions( const Coord3D *pos, const GeometryInfo &geom, Real angle, Object *obj, Bool use2D = false ) const;

	/// Checks a geometry against an arbitrary geometry. 
	Bool geomCollidesWithGeom( const Coord3D* pos1, 
							const GeometryInfo& geom1,
							Real angle1, 
							const Coord3D* pos2, 
							const GeometryInfo& geom2,
							Real angle2 
  ) const;

	/// finding legal positions in the world
	Bool findPositionAround( const Coord3D *center,
													 const FindPositionOptions *options, 
													 Coord3D *result );

	/// return the size of a PartitionCell, in world coords.
	Real getCellSize() { return m_cellSize; }				// only for the use of PartitionData!

	/// return (1.0 / getCellSize); this is used frequently, so we cache it for efficiency
	Real getCellSizeInv() { return m_cellSizeInv; }

	/** 
		return true iff there is clear line-of-sight between the two positions.
		this only takes terrain into account; it does not consider objects, units, 
		trees, buildings, etc. 
	*/
	Bool isClearLineOfSightTerrain(const Object* obj, const Coord3D& objPos, const Object* other, const Coord3D& otherPos);

	inline Bool isInListDirtyModules(PartitionData* o) const
	{
		return o->isInListDirtyModules(&m_dirtyModules);
	}
	inline void prependToDirtyModules(PartitionData* o)
	{
		o->prependToDirtyModules(&m_dirtyModules);
	}
	inline void removeFromDirtyModules(PartitionData* o)
	{
		o->removeFromDirtyModules(&m_dirtyModules);
	}
	inline void removeAllDirtyModules()
	{
		while (m_dirtyModules)
		{
			PartitionData *tmp = m_dirtyModules;
			removeFromDirtyModules(tmp);
		}
	}

	/** 
		Reveals the map for the given player, but does not override Shroud generation.  (Script)
		*/
	void revealMapForPlayer( Int playerIndex );

	/** 
		Reveals the map for the given player, AND permanently disables all Shroud generation (Observer Mode).
		*/
	void revealMapForPlayerPermanently( Int playerIndex );

	/** 
		Adds a layer of permanent blindness.  Used solely to undo the permanent reveal for debugging
		*/
	void undoRevealMapForPlayerPermanently( Int playerIndex );

	/** 
		Resets the shroud for the given player with passive shroud (can re-explore).
		*/
	void shroudMapForPlayer( Int playerIndex );

	/** this doesn't change the actual shroud values in logic, just pushes them
		back out to the display... this should generally only be used when the local
		player changes.
		*/
	void refreshShroudForLocalPlayer();

	/** (2026-12-03, rc3) refreshShroudForLocalPlayer's drawing alone: the display's and the radar's shroud
		made again from the logic's cells, and nothing of the logic's own touched.  Take Command and Conquer's: the
		full refresh also marks every object's shroud status for the player as to be worked out again, which then
		works out its "seen before" and its fogged memory on a frame of its own - in the match that took command
		and never in its watcher. */
	void refreshShroudDrawingOnly();

	/**
		Shrouded has no absolute meaning.  It only makes sense to say "Shrouded for him".
	*/
	CellShroudStatus getShroudStatusForPlayer( Int playerIndex, Int x, Int y ) const;
	CellShroudStatus getShroudStatusForPlayer( Int playerIndex, const Coord3D *loc ) const;

	ObjectShroudStatus getPropShroudStatusForPlayer(Int playerIndex, const Coord3D *loc ) const; 

	Real getGroundOrStructureHeight(Real posx, Real posy);

	void getMostValuableLocation( Int playerIndex, UnsignedInt whichPlayerTypes, ValueOrThreat valType, Coord3D *outLocation );

	/** The same question, asked only of ground this player has actually seen.
		*
		* The influence map is kept per player and does no fog checking of its own, so the plain
		* getMostValuableLocation above answers out of the whole map - which is fine for a script action
		* the map author wrote deliberately, and is omniscience for an AI that is supposed to have to
		* scout (AI-ROADMAP.md A2, B4).  Returns FALSE when nothing it can see has any value, which is
		* the honest answer for an AI that has not looked yet. */
	Bool getMostValuableVisibleLocation( Int playerIndex, UnsignedInt whichPlayerTypes, ValueOrThreat valType, Coord3D *outLocation );
	void getNearestGroupWithValue( Int playerIndex, UnsignedInt whichPlayerTypes, ValueOrThreat valType, const Coord3D *sourceLocation,
																 Int valueRequired, Bool greaterThan, Coord3D *outLocation );

	// If saveToFog is true, then we are writing STORE_FOG. 
	// If saveToFog is false, then we are writing STORE_PERMENANT_REVEAL
	void storeFoggedCells(ShroudStatusStoreRestore &outPartitionStore, Bool storeToFog) const;
	void restoreFoggedCells(const ShroudStatusStoreRestore &inPartitionStore, Bool restoreToFog);
};  // end class PartitionManager

// -----------------------------------------------------------------------------
inline void PartitionManager::worldToCell(Real wx, Real wy, Int *cx, Int *cy)
{
	*cx = REAL_TO_INT_FLOOR((wx - m_worldExtents.lo.x) * m_cellSizeInv);
	*cy = REAL_TO_INT_FLOOR((wy - m_worldExtents.lo.y) * m_cellSizeInv);
}

//-----------------------------------------------------------------------------
inline Int PartitionManager::worldToCellDist(Real w)
{
	// A map object can carry any vision or shroud range, and a circle a million cells wide is a
	// float-to-int overflow and then a loop over the square of it.  Twice the grid's width plus
	// height reaches every cell from a centre well off the map, so a reveal that big touches
	// exactly the cells it touched unclamped.  The threat and value falloff divides by the radius
	// and would move, but the one retail object that sees 99999 (ChinaArtilleryCannon) has no
	// shroud range and so never draws one.  NaN fails the first test and lands on the limit.
	// Before init the counts are zero and so is m_cellSizeInv.
	const Real limit = (Real)(2 * (m_cellCountX + m_cellCountY));
	Real cells = w * m_cellSizeInv;
	if (!(cells <= limit))
		cells = limit;
	else if (cells < -limit)
		cells = -limit;
	return REAL_TO_INT_CEIL(cells);
}

//-----------------------------------------------------------------------------
template <class Visit> void PartitionManager::visitObjectsNear( const Coord3D &pos, Real reach, Visit visit )
{
	Int x0, y0, x1, y1;
	worldToCell( pos.x - reach, pos.y - reach, &x0, &y0 );
	worldToCell( pos.x + reach, pos.y + reach, &x1, &y1 );
	for( Int y = y0; y <= y1; ++y )
		for( Int x = x0; x <= x1; ++x )
			if( PartitionCell *cell = getCellAt( x, y ) )
				for( CellAndObjectIntersection *coi = cell->getFirstCoiInCell(); coi != NULL; coi = coi->getNextCoi() )
					if( coi->getModule() != NULL && coi->getModule()->getObject() != NULL )
						visit( coi->getModule()->getObject() );
}

inline PartitionCell *PartitionManager::getCellAt(Int x, Int y)
{
	return (x < 0 || y < 0 || x >= m_cellCountX || y >= m_cellCountY) ? NULL : &m_cells[y * m_cellCountX + x];
}
	
//-----------------------------------------------------------------------------
inline const PartitionCell *PartitionManager::getCellAt(Int x, Int y) const
{
	return (x < 0 || y < 0 || x >= m_cellCountX || y >= m_cellCountY) ? NULL : &m_cells[y * m_cellCountX + x];
}

//-----------------------------------------------------------------------------

#ifdef FASTER_GCO
// nothing
#else
class CellOutwardIterator
{
private:
	PartitionManager	*m_mgr;
	Int								m_cellCenterX, m_cellCenterY;
	Int								m_maxRadius;
	Int								m_cellRadius;
	Int								m_delta[2];
	Int								m_inc;
	Int								m_cnt;
	Int								m_axis;
	Int								m_iter;
	PartitionCell *nextCell(Bool skipEmpties);
public:
	CellOutwardIterator(PartitionManager *mgr, Int x, Int y);
	~CellOutwardIterator();
	PartitionCell *next() { return nextCell(false); }
	PartitionCell *nextNonEmpty() { return nextCell(true); }
	Int getCurCellRadius() const { return m_cellRadius; }
	Int getMaxRadius() const { return m_maxRadius; }
	void setMaxRadius(Int max) { m_maxRadius = max; }
};
#endif

//-----------------------------------------------------------------------------
//           Inlining                                                       
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
//           Externals                                                     
//-----------------------------------------------------------------------------
extern PartitionManager *ThePartitionManager;  ///< object manager singleton

#endif // __PARTITIONMANAGER_H_

