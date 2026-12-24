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


#pragma once


#ifndef __HEIGHTMAP_H_
#define __HEIGHTMAP_H_

#include "always.h"
#include "rendobj.h"
#include "w3d_file.h"
#include "dx8vertexbuffer.h"
#include "dx8indexbuffer.h"
#include "dx8wrapper.h"
#include "shader.h"
#include "vertmaterial.h"
#include "Lib/BaseType.h"
#include "Common/GameType.h"
#include "WorldHeightMap.h"
#include "BaseHeightMap.h"

#define VERTEX_BUFFER_TILE_LENGTH	32		//tiles of side length 32 (grid of 33x33 vertices).

// Adjust the triangles to make cliff sides most attractive.  jba.
#define FLIP_TRIANGLES 1


/// Custom render object that draws the heightmap and handles intersection tests.
/**
Custom W3D render object that's used to process the terrain.  It handles
virtually everything to do with the terrain, including: drawing, lighting,
scorchmarks and intersection tests.
*/



class HeightMapRenderObjClass : public BaseHeightMapRenderObjClass
{	

public:

	enum { TILES_A_RUN = 10, LOD_TILES_A_RUN = 60 };		///< (G367) so many tiles of a row are one draw at most: 16-bit triangles and corners; (G419) more of the coarse ones

	HeightMapRenderObjClass(void);
	virtual ~HeightMapRenderObjClass(void);

	// DX8_CleanupHook methods
	virtual void ReleaseResources(void);	///< Release all dx8 resources so the device can be reset.
	virtual void ReAcquireResources(void);  ///< Reacquire all resources after device reset.


	/////////////////////////////////////////////////////////////////////////////
	// Render Object Interface (W3D methods)
	/////////////////////////////////////////////////////////////////////////////
	virtual void					Render(RenderInfoClass & rinfo);
	virtual void					On_Frame_Update(void); 

	///allocate resources needed to render heightmap
	virtual int initHeightData(Int width, Int height, WorldHeightMap *pMap, RefRenderObjListIterator *pLightsIterator, Bool updateExtraPassTiles=TRUE);
	virtual Int freeMapResources(void);	///< free resources used to render heightmap
	virtual void updateCenter(CameraClass *camera, RefRenderObjListIterator *pLightsIterator);

	void renderExtraBlendTiles(void);			///< render 3-way blend tiles that have blend of 3 textures.


	virtual void staticLightingChanged(void);
	virtual	void adjustTerrainLOD(Int adj);
	virtual void reset(void);
	virtual void doPartialUpdate(const IRegion2D &partialRange, WorldHeightMap *htMap, RefRenderObjListIterator *pLightsIterator);

	virtual void oversizeTerrain(Int tilesToOversize);

	virtual int updateBlock(Int x0, Int y0, Int x1, Int y1, WorldHeightMap *pMap, RefRenderObjListIterator *pLightsIterator);

protected:
	Int *m_extraBlendTilePositions;	///<array holding x,y tile positions of all extra blend tiles. (used for 3 textures per tile).
	Int m_numExtraBlendTiles;		///<number of blend tiles in m_extraBlendTilePositions.
	Int	m_numVisibleExtraBlendTiles; ///<number rendered last frame.	
	Int m_extraBlendTilePositionsSize;	//<total size of array including unused memory.

	/** The 3-way tiles' vertices, kept from one pass to the next.  They used to be rebuilt into the
		shared dynamic buffer on every pass, and they only change with what m_extraBlendKey holds:
		the terrain's content version, the drawn rectangle, the buffer's capacity, the map and how
		its tiles sit in the terrain texture. */
	enum { EXTRA_BLEND_KEY_SIZE = 8 };
	DX8VertexBufferClass *m_extraBlendVB;
	DX8IndexBufferClass *m_extraBlendIB;
	Int m_extraBlendCapacity;		///< tiles the two buffers hold
	WorldHeightMap *m_extraBlendMap;	///< map the buffers were filled from; NULL means refill
	Int m_extraBlendKey[EXTRA_BLEND_KEY_SIZE];
	Int m_extraBlendVertexCount;
	Int m_extraBlendIndexCount;
	DX8VertexBufferClass	**m_vertexBufferTiles;	///<collection of smaller vertex buffers that make up 1 heightmap
	char	**m_vertexBufferBackup;	///< In memory copy of the vertex buffer data for quick update of dynamic lighting.
	Int m_originX; ///<  Origin point in the grid.  Slides around.
	Int m_originY; ///< Origin point in the grid.  Slides around.
	DX8IndexBufferClass			*m_indexBuffer;	///<indices defining triangles in a VB tile.
	Int	m_numVBTilesX;	///<dimensions of array containing all the vertex buffers 
	Int	m_numVBTilesY;	///<dimensions of array containing all the vertex buffers
	Int m_numVertexBufferTiles;	///<number of vertex buffers needed to store this heightmap
	Int	m_numBlockColumnsInLastVB;///<a VB tile may be partially filled, this indicates how many 2x2 vertex blocks are filled.
	Int	m_numBlockRowsInLastVB;///<a VB tile may be partially filled, this indicates how many 2x2 vertex blocks are filled.

	/** Classic + (2026-12-18): a box per vertex buffer tile around every vertex updateVB has written into
		it, so a pass leaves out the tiles its camera cannot see.  The whole map has been drawn in every
		pass since "Always draw the entire terrain", which on the big maps (the Beyond All Reason ones are
		1700 cells a side) is thousands of tiles a pass.  A box only grows until the next whole-map fill:
		a tile whose ground is lowered keeps its old top and is drawn when it need not be, never the
		other way round.  A tile nothing was written into holds no ground and is not drawn. */
	struct TileBounds
	{
		Vector3 lo;
		Vector3 hi;
		Bool written;
	};
	std::vector<TileBounds> m_tileBounds;	///< m_numVertexBufferTiles of them; empty, and nothing culled, until the first fill

	/** (G92e, 2026-12-19: zoomed out over a Beyond All Reason map the ground took 20 ms a frame on the card -
		every tile drawn whole, about 2,000 triangles of a pixel or two each.)  A map with its own ground picture also
		keeps each tile as its 33 x 33 corners, shared (place, picture coordinates and light copied from the full tile's
		vertices, relights too).  A tile whose cells are smaller than TERRAIN_LOD_CELL_PIXELS on the screen is drawn
		from them: inside every 2nd corner (level 1) or every 4th (level 2), its rim with every corner, so a tile's edge
		is the same line whatever level it or its neighbour is drawn at and no gap opens between them.  The picture is
		laid by the world position, so a coarse quad shows the same picture; only the shape between the kept corners
		is straightened, by less than a pixel at that size.  "98:0" in a replay profile always draws the full tiles. */
	enum { TERRAIN_LOD_LEVELS = 2, TERRAIN_LOD_GRID = VERTEX_BUFFER_TILE_LENGTH + 1 };
	DX8VertexBufferClass **m_lodVertexBuffers;	///< per tile, its 33 x 33 corners; NULL on a tiled map
	DX8IndexBufferClass *m_lodIndexBuffers[TERRAIN_LOD_LEVELS];	///< level 1 and level 2's triangles over those corners
	Int m_lodIndexCount[TERRAIN_LOD_LEVELS];
	Int m_lodTilesARun[TERRAIN_LOD_LEVELS];		///< (G419) what a level's index buffer holds
	std::vector<UnsignedByte> m_tileWrittenX;	///< per tile: how many of its cells across updateVB has written (0..32)
	std::vector<UnsignedByte> m_tileWrittenY;	///< per tile: how many of its cells down
	Real m_lodPixelsPerUnit;	///< this pass: screen pixels a world unit spans one unit from the eye; 0, the full tiles only
	Vector3 m_lodEye;	///< this pass's camera
	Int m_lodTilesDrawn[TERRAIN_LOD_LEVELS + 1];	///< the main pass's tiles at each level, for the log
	void freeLodBuffers(void);
	void buildLodTile(Int tile);	///< the tile's corners, from m_vertexBufferBackup
	void beginTerrainLod(CameraClass &camera);
	Int tileLod(Int tile) const;	///< the level this pass draws the tile at: 0 (the full tile), 1 or 2
	void setTileBuffers(Int tile, Int level, Int &numPolys, Int &numVertex);
	/// the colour a relight gave one corner, for the shared corners
	struct LodLightWrite { Int index; UnsignedInt color; };
	void noteLodLight(Int tile, Int cellX, Int cellY, const VERTEX_FORMAT *quadMirror, const UnsignedInt lit[4],
		std::vector<LodLightWrite> &writes) const;
	void writeLodLights(Int tile, std::vector<LodLightWrite> &writes);

	/** What doTheDynamicLight reads from one light, taken once per relight instead of once per
		vertex.  The relight reads these, the heights and m_vertexBufferBackup, and never the vertex
		buffer it writes, so a pass whose inputs match the last relight's would write the same bytes
		again.  Lights change on logic frames and the terrain draws more often than that. */
	struct DynamicLightInputs
	{
		Int type;
		Int enabled;
		Vector3 position;
		Vector3 spotDirection;
		Vector3 diffuse;
		Vector3 ambient;
		double midRange;	///< double, the way Get_Far_Attenuation_Range hands it to the falloff
		double range;
		Int bounds[8];	///< m_minX, m_minY, m_maxX, m_maxY, then the four m_prev bounds
	};
	struct DynamicLightPass
	{
		WorldHeightMap *map;
		Int drawOrgX;
		Int drawOrgY;
		Int originX;
		Int originY;
		Int numLights;
		DynamicLightInputs lights[MAX_ENABLED_DYNAMIC_LIGHTS];
	};
	DynamicLightPass m_lastRelight;	///< compared with memcmp, so only ever written by memset and memcpy
	Bool m_lastRelightValid;	///< false once anything has rewritten the vertex buffers since that relight

	UnsignedInt doTheDynamicLight(VERTEX_FORMAT *vb, VERTEX_FORMAT *vbMirror, Vector3*light, Vector3*normal, const DynamicLightInputs lights[], const Int lightsHere[], Int numHere);
	//
	// Gets the index that corresponds to the data.  For example, if the columns are shifted by 3,
	// index 3 is actually the first row of polygons, or 0.  Yes it is confusing, but it makes
	// sliding the map 10x faster.
	//
	// Inline because the vertex fill loops call these eight or more times per vertex, on a whole
	// tile at a time.  Out of line they were real calls, and the compiler could not see that the
	// repeated calls with the same argument all return the same thing.
	//
	Int getXWithOrigin(Int x) const
	{
		x -= m_originX;
		if (x<0) x+= m_x-1;
		if (x>= m_x-1) x-=m_x-1;
		if (x<0) x = 0;
		if (x>= m_x-1) x=m_x-1;
		return x;
	}

	Int getYWithOrigin(Int y) const
	{
		y -= m_originY;
		if (y<0) y+= m_y-1;
		if (y>= m_y-1) y-=m_y-1;
		if (y<0) y = 0;
		if (y>= m_y-1) y=m_y-1;
		return y;
	}
	/** (G193) A tile under a light, open for writing, and what its rows need to be lit; and one such row, with the coarse tile's
		* corners it lights.  A relight opens all its tiles (updateVBForLight), lights all rows on the job pool at once and closes them. */
	struct RelitTile
	{
		DX8VertexBufferClass::AppendLockClass *lock;
		VERTEX_FORMAT *base;		///< where the tile's first vertex would lie, were all of it open
		VERTEX_FORMAT *mirror;		///< the tile's own colours and places
		Int x0, x1, y0, originX, originY, lodTile, numLights, firstRow;
		Int light[MAX_ENABLED_DYNAMIC_LIGHTS];		///< (G199) which of the pass's lights they are: only those on the tile
		UnsignedInt colsNow[MAX_ENABLED_DYNAMIC_LIGHTS], rowsNow[MAX_ENABLED_DYNAMIC_LIGHTS];
		UnsignedInt quadsInRow[VERTEX_BUFFER_TILE_LENGTH];
	};
	struct RelitRow
	{
		Int tile, row;
		std::vector<LodLightWrite> lod;
	};
	/** (G199) Which of the 32 columns of the tiles in one place across the map (or of the 32 rows of those in one place down) each light
		* covers, a bit each: now, and at the last relight. */
	struct LightBits
	{
		UnsignedInt now[MAX_ENABLED_DYNAMIC_LIGHTS], prev[MAX_ENABLED_DYNAMIC_LIGHTS];
	};
	std::vector<LightBits> m_lightCols, m_lightRows;
	std::vector<RelitTile> m_relitTiles;
	std::vector<RelitRow> m_relitRows;
	Int m_relitRowCount;
	void lightTileRow(const RelitTile &tile, Int j, std::vector<LodLightWrite> &lod);
	static void relitRowJob(Int index, void *context);
	void lightRelitTiles(void);
	///update vertex diffuse color for dynamic lights inside given rectangle
	Int updateVBForLight(DX8VertexBufferClass *pVB, char *data, Int x0, Int y0, Int x1, Int y1, Int originX, Int originY, const LightBits &cols, const LightBits &rows, Int numLights);
	///update vertex buffer vertices inside given rectangle
	Int updateVB(DX8VertexBufferClass	*pVB, char *data, Int x0, Int y0, Int x1, Int y1, Int originX, Int originY, WorldHeightMap *pMap, RefRenderObjListIterator *pLightsIterator);
	///upate vertex buffers associated with the given rectangle
	void initDestAlphaLUT(void);	///<initialize water depth LUT stored in m_destAlphaTexture
	void renderTerrainPass(CameraClass *pCamera, const std::vector<Int> *tiles = NULL);	///< renders additional terrain pass.  (G292) of these tiles alone, if given
	Bool findTilesUnderFog(CameraClass &camera, std::vector<Int> &tiles, const std::vector<Int> *inView = NULL) const;	///< (G292) those in the camera's view that the fog darkens anywhere; FALSE: not known yet
	std::vector<Int> m_tilesUnderFog;		///< (G292) of the pass being drawn
	/** (G344) The tiles in squares of eight by eight, each with a box round its tiles' own: a square outside the view leaves
		sixty-four out at once and one wholly inside keeps them all.  The view holds some two hundred of a big map's three
		thousand, and the ground's pass and the fog's behind it asked every one of them, every picture. */
	enum { TILES_A_SQUARE = 8 };
	Int tilesInRun(const std::vector<Int> *tiles, Int first, Int level) const;		// (G367)
	struct TileRun { Int tile, level, tiles; };		///< (G419) of m_tilesInView, for every pass of the camera it was found for
	std::vector<TileRun> m_runsInView;
	struct TileFog { UnsignedInt version; Bool clear; };		///< (G419) W3DShroud::isClear's answer for a tile, and getClearVersion's then
	mutable std::vector<TileFog> m_tileFog;
	std::vector<TileBounds> m_squareBounds;
	Bool m_squaresKnown = FALSE;		///< the boxes hold what the tiles' do now
	std::vector<Int> m_tilesInView;		///< of the ground's pass, in the tiles' order
	enum { SQUARE_OUT, SQUARE_PARTLY, SQUARE_IN };
	std::vector<UnsignedByte> m_squareHow;	///< of the row of squares being looked at
	void findTilesInView(const CameraClass &camera, std::vector<Int> &tiles);
	Int	getNumExtraBlendTiles(Bool visible) { return visible?m_numVisibleExtraBlendTiles:m_numExtraBlendTiles;}
	void freeIndexVertexBuffers(void);


  
};

#endif  // end __HEIGHTMAP_H_
