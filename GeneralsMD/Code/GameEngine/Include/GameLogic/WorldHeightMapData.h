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
// Modified 2026 by İlyas Akın for the macOS/Linux port: moved here from GeneralsMD/Code/GameEngineDevice/Include/W3DDevice/GameClient/WorldHeightMap.h; see NOTICE.md and the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

// FILE: WorldHeightMapData.h /////////////////////////////////////////////////////////////////////
// Desc:   A map's terrain as the simulation reads it: heights, cells, cliff bits, and the chunks the
//         map file holds them in.
///////////////////////////////////////////////////////////////////////////////////////////////////

/* WorldHeightMap's data half (T1).  The simulation's ground - every getGroundHeight, cliff test and
	 line of sight - is sampled from a WorldHeightMap's heights and cliff bits, and until T1 all of it
	 lived in GameEngineDevice's W3D code.  This class is that data and its parsing, moved out verbatim;
	 WorldHeightMap derives from it and keeps everything that draws (tiles, textures, blends).

	 Every member is declared here in the order it had in WorldHeightMap, and every function body is the
	 text it had there, only the class name in front changed.  Two things are new:

	 - parseBlendTileCells is the first half of WorldHeightMap::ParseBlendTileData, cut where the terrain
		 textures start (everything the simulation reads from that chunk comes before);
		 WorldHeightMap::ParseBlendTileData calls it and goes on to the textures.
	 - parseHeightsAndCells and parseLogicalMap read a map file into this class alone, for an engine
		 with no W3D terrain.  Their chunk callbacks are this class's own: DataChunkInput hands each
		 callback back the pointer parse() was given, and with WorldHeightMap deriving from RefCountClass
		 first, a WorldHeightMap* and this class's part of it are not the same address, so each class casts
		 back only what it passed in.

	 No virtual functions: this is a data base, and a WorldHeightMap is never deleted through it. */

#pragma once

#ifndef WORLDHEIGHTMAPDATA_H
#define WORLDHEIGHTMAPDATA_H

#include "Lib/BaseType.h"

#include <vector>

typedef std::vector<ICoord2D> VecICoord2D;

#define K_MIN_HEIGHT  0
#define K_MAX_HEIGHT  255
#define K_MAX_TALL_HEIGHT  65535	///< a Classic + tall map's highest step (ClassicPlusHeights)

/** One height map sample.  A map file's HeightMapData holds bytes and every classic map keeps those
	* values; a tall map's ClassicPlusHeights chunk fills the same array with up to 65535 steps of its own
	* size (MAP_HEIGHT_SCALE).  Wider than a byte so both fit one array: every reader does on a classic
	* map the arithmetic it always did on the same numbers. */
typedef UnsignedShort HeightSampleType;

class ChunkInputStream;
class DataChunkInput;
struct DataChunkInfo;

class WorldHeightMapData
{
public:
	WorldHeightMapData(void);
	~WorldHeightMapData(void);

	/// Read a map file's HeightMapData and BlendTileData cells into this object alone.
	Bool parseHeightsAndCells(ChunkInputStream *pStrm);
	/// parseHeightsAndCells, and the chunks W3DTerrainLogic's logical-data-only map read: the world
	/// dictionary, the map objects, the polygon triggers and the sides, into their globals.
	Bool parseLogicalMap(ChunkInputStream *pStrm);

protected:
	Int m_width;				///< Height map width.
	Int m_height;				///< Height map height (y size of array).
	Int m_borderSize;		///< Non-playable border area.
	VecICoord2D m_boundaries;	///< the in-game boundaries
	Int m_dataSize;			///< size of m_data.
	HeightSampleType *m_data;	///< array of z(height) values in the height map.
	Int m_maxHeightValue;	///< K_MAX_HEIGHT, or K_MAX_TALL_HEIGHT on a tall map

  UnsignedByte *m_seismicUpdateFlag;  ///< array of bits to prevent ovelapping physics-update regions from doubling effects on shared cells
  UnsignedInt   m_seismicUpdateWidth; ///< width of the array holding SeismicUpdateFlags
  Real         *m_seismicZVelocities; ///< how fast is the dirt rising/falling at this location

  UnsignedByte *m_cellFlipState;	///< array of bits to indicate the flip state of each cell.
	Int m_flipStateWidth;			///< with of the array holding cellFlipState
	UnsignedByte *m_cellCliffState;	///< array of bits to indicate the cliff state of each cell.
	std::vector<UnsignedByte> m_killZones;	///< (G93c) ClassicPlusKillZones: a byte per cell, KILL_ZONE_* bits; empty: none

	/// Texture indices.
	Short  *m_tileNdxes;  ///< matches m_Data, indexes into m_SourceTiles.
	Short  *m_blendTileNdxes;  ///< matches m_Data, indexes into m_blendedTiles.  0 means no blend info.
	Short  *m_cliffInfoNdxes;  ///< matches m_Data, indexes into m_cliffInfo.	 0 means no cliff info.
	Short  *m_extraBlendTileNdxes;  ///< matches m_Data, indexes into m_extraBlendedTiles.  0 means no blend info.

protected:
	void initCliffFlagsFromHeights(void);
	void setCellCliffFlagFromHeights(Int xIndex, Int yIndex);
	void setCliffState(Int xIndex, Int yIndex, Bool state);

protected:	 // file readers, WorldHeightMap's as they were
	Bool ParseHeightMapData(DataChunkInput &file, DataChunkInfo *info, void *userData);
	Bool ParseSizeOnly(DataChunkInput &file, DataChunkInfo *info, void *userData);
	Bool ParseTallHeights(DataChunkInput &file, DataChunkInfo *info, void *userData);	///< ClassicPlusHeights, after HeightMapData
	Bool ParseKillZones(DataChunkInput &file, DataChunkInfo *info, void *userData);	///< (G93c) ClassicPlusKillZones, after HeightMapData
	void readHeightBytes(DataChunkInput &file);	///< HeightMapData's bytes into m_data, widened
	Bool parseBlendTileCells(DataChunkInput &file, DataChunkInfo *info);
	static Bool ParseWorldDictDataChunk(DataChunkInput &file, DataChunkInfo *info, void *userData);
	Bool ParseObjectData(DataChunkInput &file, DataChunkInfo *info, void *userData, Bool readDict);

private:	 // this class's own chunk callbacks, for parseHeightsAndCells and parseLogicalMap
	static Bool parseHeightMapDataChunk(DataChunkInput &file, DataChunkInfo *info, void *userData);
	static Bool parseTallHeightsChunk(DataChunkInput &file, DataChunkInfo *info, void *userData);
	static Bool parseKillZonesChunk(DataChunkInput &file, DataChunkInfo *info, void *userData);
	static Bool parseBlendTileCellsChunk(DataChunkInput &file, DataChunkInfo *info, void *userData);
	static Bool parseObjectsDataChunk(DataChunkInput &file, DataChunkInfo *info, void *userData);
	static Bool parseObjectDataChunk(DataChunkInput &file, DataChunkInfo *info, void *userData);

public:  // Boundary info
	const VecICoord2D& getAllBoundaries(void) const { return m_boundaries; }

public:  // height map info.
	static Int getMinHeightValue(void) {return K_MIN_HEIGHT;}
	Int getMaxHeightValue(void) const {return m_maxHeightValue;}	///< 255, or 65535 on a tall map
	Bool isTallMap(void) const {return m_maxHeightValue != K_MAX_HEIGHT;}	///< heights from a ClassicPlusHeights chunk

	HeightSampleType *getDataPtr(void) {return m_data;}

	Int getXExtent(void) {return m_width;}	///<number of vertices in x
	Int getYExtent(void) {return m_height;}	///<number of vertices in y

  inline Int getBorderSizeInline(void) const { return m_borderSize; }

	/// Get height in normal coordinates.
	inline HeightSampleType getHeight(Int xIndex, Int yIndex)
	{
		Int ndx = (yIndex*m_width)+xIndex;
		if ((ndx>=0) && (ndx<m_dataSize) && m_data)
			return(m_data[ndx]);
		else
			return(0);
	};

	static void freeListOfMapObjects(void);

public:  // cell bits
	Bool getFlipState(Int xIndex, Int yIndex) const;
	///Faster version of above function without all the safety checks - For people that do checks externally.
	inline Bool getQuickFlipState(Int xIndex, Int yIndex) const
	{
		return m_cellFlipState[yIndex*m_flipStateWidth + (xIndex >> 3)] & (1<<(xIndex&0x7));
	}
	void setFlipState(Int xIndex, Int yIndex, Bool value);
	void clearFlipStates(void);

	Bool getCliffState(Int xIndex, Int yIndex) const;

	/** (G93c, 2026-12-18/19, Hotstepper) the cells no ground unit may enter and that kill whatever stands in
		* them: the holes, dry or full of lava, the lava creeks, the lava past the map's edge (ClassicPlusKillZones) */
	enum { KILL_ZONE_FORBIDDEN = 0x01, KILL_ZONE_DEADLY = 0x02, KILL_ZONE_LAVA = 0x04,
		KILL_ZONE_DEADLY_CORE = 0x40,	///< the engine's own (TerrainLogic::buildKillZones): deadly, and so is every cell round it
		KILL_ZONE_BLOCKED = 0x80		///< the engine's own (TerrainLogic::buildKillZones): forbidden, or beside a forbidden cell
	};
	Bool hasKillZones(void) const { return !m_killZones.empty(); }
	UnsignedByte getKillZone(Int xIndex, Int yIndex) const
	{
		if (m_killZones.empty() || xIndex < 0 || yIndex < 0 || xIndex >= m_width || yIndex >= m_height)
			return 0;
		return m_killZones[yIndex * m_width + xIndex];
	}

  Bool getSeismicUpdateFlag(Int xIndex, Int yIndex) const;
  void setSeismicUpdateFlag(Int xIndex, Int yIndex, Bool value);
  void clearSeismicUpdateFlags(void) ;
  void fillSeismicZVelocities( Real value );

public:  // modify height value
	void setRawHeight(Int xIndex, Int yIndex, HeightSampleType height) {
		Int ndx = (yIndex*m_width)+xIndex;
		if ((ndx>=0) && (ndx<m_dataSize) && m_data) m_data[ndx]=height;
	};
};

#endif // WORLDHEIGHTMAPDATA_H
