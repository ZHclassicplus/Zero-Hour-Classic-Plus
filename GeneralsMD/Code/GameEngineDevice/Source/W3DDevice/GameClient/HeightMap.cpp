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

// FILE: Heightmap.cpp ////////////////////////////////////////////////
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
// File name: Heightmap.cpp
//
// Created:   Mark W., John Ahlquist, April/May 2001
//
// Desc:      Draw the terrain and scorchmarks in a scene.
//
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
//         Includes                                                      
//-----------------------------------------------------------------------------


#include "W3DDevice/GameClient/HeightMap.h"
#include "Lib/Clock.h"

#ifndef USE_FLAT_HEIGHT_MAP // Flat height map uses flattened textures. jba. [3/20/2003]

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assetmgr.h>
#include <texture.h>
#include <tri.h>
#include <colmath.h>
#include <coltest.h>
#include <rinfo.h>
#include <camera.h>
#include "d3dx9runtime.h"
#include "Common/GlobalData.h"
#include <optional>		// (G535)
#include "Common/JobSystem.h"		// (G143)
#include "Common/PerfTimer.h"

#include "GameClient/Display.h"
#include "GameClient/InGameUI.h"
#include "GameClient/TerrainVisual.h"
#include "GameClient/View.h"
#include "GameClient/Water.h"

#include "GameLogic/AIPathfind.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/TerrainLogic.h"
#include "W3DDevice/GameClient/TerrainTex.h"
#include "W3DDevice/GameClient/W3DDynamicLight.h"
#include "W3DDevice/GameClient/W3DScene.h"
#include "W3DDevice/GameClient/W3DTerrainTracks.h"
#include "W3DDevice/GameClient/W3DReachOverlay.h"
#include "W3DDevice/GameClient/W3DBibBuffer.h"
#include "W3DDevice/GameClient/W3DTreeBuffer.h"
#include "W3DDevice/GameClient/W3DPropBuffer.h"
#include "W3DDevice/GameClient/W3DRoadBuffer.h"
#include "W3DDevice/GameClient/W3DBridgeBuffer.h"
#include "W3DDevice/GameClient/W3DWaypointBuffer.h"
#include "W3DDevice/GameClient/W3DCustomEdging.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "W3DDevice/GameClient/W3DShaderManager.h"
#include "W3DDevice/GameClient/W3DShadow.h"
#include "W3DDevice/GameClient/W3DWater.h"
#include "W3DDevice/GameClient/W3DShroud.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/dx11runtime.h"
#include "WW3D2/light.h"
#include "WW3D2/scene.h"
#include "W3DDevice/GameClient/W3DPoly.h"
#include "W3DDevice/GameClient/W3DCustomScene.h"

#include "Common/PerfTimer.h"
#include "Common/UnitTimings.h" //Contains the DO_UNIT_TIMINGS define jba.		 

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

const Bool HALF_RES_MESH = false;

HeightMapRenderObjClass *TheHeightMap = NULL;
//-----------------------------------------------------------------------------
//         Private Data                                                     
//-----------------------------------------------------------------------------
#define SC_DETAIL_BLEND ( SHADE_CNST(ShaderClass::PASS_LEQUAL, ShaderClass::DEPTH_WRITE_ENABLE, ShaderClass::COLOR_WRITE_ENABLE, ShaderClass::SRCBLEND_ONE, \
	ShaderClass::DSTBLEND_ZERO, ShaderClass::FOG_DISABLE, ShaderClass::GRADIENT_MODULATE, ShaderClass::SECONDARY_GRADIENT_DISABLE, ShaderClass::TEXTURING_ENABLE, \
	ShaderClass::ALPHATEST_DISABLE, ShaderClass::CULL_MODE_ENABLE, ShaderClass::DETAILCOLOR_SCALE, ShaderClass::DETAILALPHA_DISABLE) )

static ShaderClass detailOpaqueShader(SC_DETAIL_BLEND);

#define DEFAULT_MAX_FRAME_EXTRABLEND_TILES		256	//default number of terrain tiles rendered per call (must fit in one VB)
#define DEFAULT_MAX_MAP_EXTRABLEND_TILES		2048	//default size of array allocated to hold all map extra blend tiles.
#define DEFAULT_MAX_BATCH_SHORELINE_TILES		512	//maximum number of terrain tiles rendered per call (must fit in one VB)
#define DEFAULT_MAX_MAP_SHORELINE_TILES		4096	//default size of array allocated to hold all map shoreline tiles.

#define ADJUST_FROM_INDEX_TO_REAL(k) ((k-m_map->getBorderSizeInline())*MAP_XY_FACTOR)
inline Int IABS(Int x) {	if (x>=0) return x; return -x;};

//-----------------------------------------------------------------------------
//         Private Functions                                               
//-----------------------------------------------------------------------------

//=============================================================================
// HeightMapRenderObjClass::freeIndexVertexBuffers
//=============================================================================
/** Frees the w3d resources used to draw the terrain. */
//=============================================================================
void HeightMapRenderObjClass::freeIndexVertexBuffers(void)
{
	REF_PTR_RELEASE(m_indexBuffer);
	REF_PTR_RELEASE(m_extraBlendVB);
	REF_PTR_RELEASE(m_extraBlendIB);
	m_extraBlendCapacity = 0;
	m_extraBlendMap = NULL;
	if (m_vertexBufferTiles) {
		for (int i=0; i<m_numVertexBufferTiles; i++)
			REF_PTR_RELEASE(m_vertexBufferTiles[i]);
		delete m_vertexBufferTiles;
		m_vertexBufferTiles = NULL;
	}
	if (m_vertexBufferBackup) {
		for (int i=0; i<m_numVertexBufferTiles; i++)
			delete m_vertexBufferBackup[i];
		delete m_vertexBufferBackup;
		m_vertexBufferBackup = NULL;
	}
	freeLodBuffers();
	m_numVertexBufferTiles = 0;
	m_tileBounds.clear();

}

//=============================================================================
// HeightMapRenderObjClass::freeLodBuffers
//=============================================================================
/** (G92e) The coarse tiles' buffers. */
//=============================================================================
void HeightMapRenderObjClass::freeLodBuffers(void)
{
	if (m_lodVertexBuffers) {
		for (Int i = 0; i < m_numVertexBufferTiles; i++)
			REF_PTR_RELEASE(m_lodVertexBuffers[i]);
		delete [] m_lodVertexBuffers;
		m_lodVertexBuffers = NULL;
	}
	for (Int level = 0; level < TERRAIN_LOD_LEVELS; level++) {
		REF_PTR_RELEASE(m_lodIndexBuffers[level]);
		m_lodIndexCount[level] = 0;
	}
	m_tileWrittenX.clear();
	m_tileWrittenY.clear();
	m_lodPixelsPerUnit = 0.0f;
}

//=============================================================================
// the coarse levels' triangles
//=============================================================================
/** (G92e) A triangle over the 33 x 33 corners, turned the way the full tile's are ((b - a) x (c - a) above 0 in the
	grid's x and y); one with no area is left out. */
static void lodAddTriangle(std::vector<UnsignedShort> &out, Int ax, Int ay, Int bx, Int by, Int cx, Int cy)
{
	const Int cross = (bx - ax)*(cy - ay) - (by - ay)*(cx - ax);
	if (cross == 0)
		return;
	if (cross < 0) {
		Int t = bx; bx = cx; cx = t;
		t = by; by = cy; cy = t;
	}
	const Int grid = VERTEX_BUFFER_TILE_LENGTH + 1;
	out.push_back((UnsignedShort)(ay*grid + ax));
	out.push_back((UnsignedShort)(by*grid + bx));
	out.push_back((UnsignedShort)(cy*grid + cx));
}

/** (G92e) The strip between a tile's rim (every corner) and the first line of its coarse inside (every step-th
	corner), both listed the same way along the side: each triangle takes the next corner of whichever line is less
	far along. */
static void lodZipper(std::vector<UnsignedShort> &out, const std::vector<ICoord2D> &rim, const std::vector<ICoord2D> &inner,
	Int dirX, Int dirY)
{
	size_t i = 0, k = 0;
	while (i + 1 < rim.size() || k + 1 < inner.size()) {
		Bool alongRim;
		if (i + 1 >= rim.size())
			alongRim = FALSE;
		else if (k + 1 >= inner.size())
			alongRim = TRUE;
		else
			alongRim = rim[i+1].x*dirX + rim[i+1].y*dirY <= inner[k+1].x*dirX + inner[k+1].y*dirY;
		if (alongRim) {
			lodAddTriangle(out, rim[i].x, rim[i].y, rim[i+1].x, rim[i+1].y, inner[k].x, inner[k].y);
			++i;
		} else {
			lodAddTriangle(out, rim[i].x, rim[i].y, inner[k+1].x, inner[k+1].y, inner[k].x, inner[k].y);
			++k;
		}
	}
}

/** (G92e) A level's triangles: the inside a quad every step corners, the rim every corner, joined by a strip down
	each side. */
static void lodLevelTriangles(Int step, std::vector<UnsignedShort> &out)
{
	const Int n = VERTEX_BUFFER_TILE_LENGTH;
	out.clear();
	for (Int y = step; y + step <= n - step; y += step)
		for (Int x = step; x + step <= n - step; x += step) {
			lodAddTriangle(out, x, y, x + step, y + step, x, y + step);
			lodAddTriangle(out, x, y, x + step, y, x + step, y + step);
		}
	for (Int side = 0; side < 4; side++) {
		std::vector<ICoord2D> rim, inner;
		ICoord2D c;
		Int dirX = 0, dirY = 0;
		for (Int t = 0; t <= n; t++) {
			switch (side) {
				case 0: c.x = t; c.y = 0; break;				// top, left to right
				case 1: c.x = n; c.y = t; break;				// right, down
				case 2: c.x = n - t; c.y = n; break;		// bottom, right to left
				default: c.x = 0; c.y = n - t; break;	// left, up
			}
			rim.push_back(c);
		}
		for (Int t = step; t <= n - step; t += step) {
			switch (side) {
				case 0: c.x = t; c.y = step; break;
				case 1: c.x = n - step; c.y = t; break;
				case 2: c.x = n - t; c.y = n - step; break;
				default: c.x = step; c.y = n - t; break;
			}
			inner.push_back(c);
		}
		switch (side) {
			case 0: dirX = 1; break;
			case 1: dirY = 1; break;
			case 2: dirX = -1; break;
			default: dirY = -1; break;
		}
		lodZipper(out, rim, inner, dirX, dirY);
	}
}

//=============================================================================
// HeightMapRenderObjClass::buildLodTile
//=============================================================================
/** (G92e) A corner is a corner of the full tile: the cell that holds it, and of that cell's four vertices the one
	at that corner (found by place, since FLIP_TRIANGLES turns some cells' vertices round).  A corner past what
	updateVB has written in a tile at the map's edge is the last written one, so the triangles there have no size. */
//=============================================================================
static const VERTEX_FORMAT *lodCornerVertex(const VERTEX_FORMAT *fine, Int gx, Int gy, Int writtenX, Int writtenY)
{
	if (gx > writtenX) gx = writtenX;
	if (gy > writtenY) gy = writtenY;
	const Int cx = gx < writtenX ? gx : writtenX - 1;
	const Int cy = gy < writtenY ? gy : writtenY - 1;
	const Bool right = gx > cx, down = gy > cy;
	const VERTEX_FORMAT *quad = fine + (cy*VERTEX_BUFFER_TILE_LENGTH + cx)*4;
	Real minX = quad[0].x, minY = quad[0].y;
	for (Int k = 1; k < 4; k++) {
		if (quad[k].x < minX) minX = quad[k].x;
		if (quad[k].y < minY) minY = quad[k].y;
	}
	for (Int k = 0; k < 4; k++) {
		if ((quad[k].x > minX) == right && (quad[k].y > minY) == down)
			return &quad[k];
	}
	return &quad[0];
}

void HeightMapRenderObjClass::buildLodTile(Int tile)
{
	if (m_lodVertexBuffers == NULL || m_vertexBufferBackup == NULL || tile < 0 || tile >= m_numVertexBufferTiles
		|| tile >= (Int)m_tileWrittenX.size())
		return;
	const Int writtenX = m_tileWrittenX[tile], writtenY = m_tileWrittenY[tile];
	if (writtenX == 0 || writtenY == 0)
		return;
	const VERTEX_FORMAT *fine = (const VERTEX_FORMAT *)m_vertexBufferBackup[tile];
	DX8VertexBufferClass::WriteLockClass lock(m_lodVertexBuffers[tile]);
	VERTEX_FORMAT *out = (VERTEX_FORMAT *)lock.Get_Vertex_Array();
	if (out == NULL)
		return;	// a device that has gone away; the next fill writes it
	for (Int gy = 0; gy < TERRAIN_LOD_GRID; gy++)
		for (Int gx = 0; gx < TERRAIN_LOD_GRID; gx++)
			*out++ = *lodCornerVertex(fine, gx, gy, writtenX, writtenY);
}

//=============================================================================
// HeightMapRenderObjClass::noteLodLight / writeLodLights
//=============================================================================
/** (G92e) A relight writes the full tile's vertices only; the shared corners take the same colours. */
//=============================================================================
void HeightMapRenderObjClass::noteLodLight(Int tile, Int cellX, Int cellY, const VERTEX_FORMAT *quadMirror,
	const UnsignedInt lit[4], std::vector<LodLightWrite> &writes) const
{
	if (m_lodVertexBuffers == NULL || tile < 0)
		return;
	Real minX = quadMirror[0].x, minY = quadMirror[0].y;
	for (Int k = 1; k < 4; k++) {
		if (quadMirror[k].x < minX) minX = quadMirror[k].x;
		if (quadMirror[k].y < minY) minY = quadMirror[k].y;
	}
	for (Int k = 0; k < 4; k++) {
		const Int gx = cellX + (quadMirror[k].x > minX ? 1 : 0);
		const Int gy = cellY + (quadMirror[k].y > minY ? 1 : 0);
		if (gx < 0 || gy < 0 || gx >= TERRAIN_LOD_GRID || gy >= TERRAIN_LOD_GRID)
			continue;
		LodLightWrite w;
		w.index = gy*TERRAIN_LOD_GRID + gx;
		w.color = lit[k];
		writes.push_back(w);
	}
}

void HeightMapRenderObjClass::writeLodLights(Int tile, std::vector<LodLightWrite> &writes)
{
	if (writes.empty() || m_lodVertexBuffers == NULL || tile < 0 || tile >= m_numVertexBufferTiles) {
		writes.clear();
		return;
	}
	Int lo = writes[0].index, hi = writes[0].index;
	for (size_t k = 1; k < writes.size(); k++) {
		if (writes[k].index < lo) lo = writes[k].index;
		if (writes[k].index > hi) hi = writes[k].index;
	}
	{
		DX8VertexBufferClass::AppendLockClass lock(m_lodVertexBuffers[tile], lo, hi - lo + 1);
		VERTEX_FORMAT *base = (VERTEX_FORMAT *)lock.Get_Vertex_Array();
		if (base != NULL) {
			for (size_t k = 0; k < writes.size(); k++)
				base[writes[k].index - lo].diffuse = writes[k].color;
		}
	}
	writes.clear();
}

//=============================================================================
// HeightMapRenderObjClass::beginTerrainLod / tileLod / setTileBuffers
//=============================================================================
/** (G92e) Each tile picks its level from how big one of its cells is on the screen: the eye's distance to the
	tile's box (the nearest any of it can be) and the camera's view.  Level 1 below TERRAIN_LOD_CELL_PIXELS, level 2
	below half of it, so a coarse quad inside a tile is never much more than 3 pixels across. */
//=============================================================================
static const Real TERRAIN_LOD_CELL_PIXELS = 1.6f;
void HeightMapRenderObjClass::beginTerrainLod(CameraClass &camera)
{
	static Int s_lodWanted = -1;
	if (s_lodWanted < 0) {
		extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
		std::vector< UnsignedInt > values;
		s_lodWanted = (GameLogic_autoTestCode( 98, &values ) && !values.empty() && values.back() == 0) ? 0 : 1;
	}
	m_lodPixelsPerUnit = 0.0f;
	if (!s_lodWanted || m_lodVertexBuffers == NULL || m_lodIndexBuffers[0] == NULL || m_map == NULL
		|| m_map->getGroundPictureTexture() == NULL || (Int)m_tileBounds.size() != m_numVBTilesX*m_numVBTilesY)
		return;
	Vector2 viewMin, viewMax;
	camera.Get_View_Plane(viewMin, viewMax);
	const Real tanHalfY = (viewMax.Y - viewMin.Y)*0.5f;
	// the screen's own pixels: what the eye sees, whatever the render scale draws behind them
	const Int height = TheDisplay ? (Int)TheDisplay->getHeight() : 0;
	if (tanHalfY <= 0.0f || height <= 0)
		return;
	m_lodPixelsPerUnit = 0.5f*(Real)height/tanHalfY;
	m_lodEye = camera.Get_Position();
}

Int HeightMapRenderObjClass::tileLod(Int tile) const
{
	if (m_lodPixelsPerUnit <= 0.0f || tile < 0 || tile >= (Int)m_tileBounds.size())
		return 0;
	const TileBounds &bounds = m_tileBounds[tile];
	Real d2 = 0.0f;
	for (Int axis = 0; axis < 3; axis++) {
		const Real v = m_lodEye[axis];
		Real d = 0.0f;
		if (v < bounds.lo[axis]) d = bounds.lo[axis] - v;
		else if (v > bounds.hi[axis]) d = v - bounds.hi[axis];
		d2 += d*d;
	}
	const Real dist = (Real)sqrt(d2);
	if (dist < MAP_XY_FACTOR)
		return 0;
	const Real cellPixels = MAP_XY_FACTOR*m_lodPixelsPerUnit/dist;
	if (cellPixels < TERRAIN_LOD_CELL_PIXELS*0.5f)
		return 2;
	if (cellPixels < TERRAIN_LOD_CELL_PIXELS)
		return 1;
	return 0;
}

void HeightMapRenderObjClass::setTileBuffers(Int tile, Int level, Int &numPolys, Int &numVertex)
{
	if (level > 0 && m_lodVertexBuffers != NULL && m_lodIndexBuffers[level-1] != NULL) {
		DX8Wrapper::Set_Index_Buffer(m_lodIndexBuffers[level-1], 0);
		DX8Wrapper::Set_Vertex_Buffer(m_lodVertexBuffers[tile]);
		numPolys = m_lodIndexCount[level-1]/3;
		numVertex = TERRAIN_LOD_GRID*TERRAIN_LOD_GRID;
		return;
	}
	DX8Wrapper::Set_Index_Buffer(m_indexBuffer, 0);
	DX8Wrapper::Set_Vertex_Buffer(m_vertexBufferTiles[tile]);
}

/* (G367) TILES_A_RUN tiles of a row lie side by side in one of the card's buffers, and the index buffers go on past the first tile's
	 triangles with the next one's: tiles beside one another at one level are one draw, in the order they had.  With a whole map in view they
	 were 2,200 draws a picture. */
static void layRunIndices(UnsignedShort *indices, Int count, Int corners, Int tiles)
{
	if (indices == NULL)
		return;		// a failed lock
	for (Int tile = 1; tile < tiles; tile++)
		for (Int k = 0; k < count; k++)
			indices[tile*count + k] = (UnsignedShort)(indices[k] + tile*corners);
}

/// before a tile's buffer is made: a new room at the first tile of a run
static void roomForRun(Int tile, Int tilesX, Int corners, Int tiles)
{
	const Int place = tile % tilesX;
	if (place % tiles == 0)
		Direct3D11_Twin_Room(min(tiles, tilesX - place)*corners*sizeof(VERTEX_FORMAT));
}

/** (G367) How many of the tiles from this place of the list on are one draw: beside one another in a row, at the same level, side by side
	in the card's memory.  tiles NULL: the list is every tile. */
Int HeightMapRenderObjClass::tilesInRun(const std::vector<Int> *tiles, Int first, Int level) const
{
	if (HALF_RES_MESH || tiles == NULL)
		return 1;
	const Bool coarse = level > 0 && m_lodVertexBuffers != NULL && m_lodIndexBuffers[level-1] != NULL;
	DX8VertexBufferClass *const *const buffers = coarse ? m_lodVertexBuffers : m_vertexBufferTiles;
	const Int tile = (*tiles)[first];
	const Int held = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_ROWS) != 0 ? 8 - tile % m_numVBTilesX % 8
		: coarse ? m_lodTilesARun[level-1] : (Int)TILES_A_RUN;
	const Int most = min(min(held, m_numVBTilesX - tile % m_numVBTilesX), (Int)tiles->size() - first);
	Int run = 1;
	while (run < most && (*tiles)[first + run] == tile + run && tileLod(tile + run) == level
			&& Direct3D11_Twins_Adjoin(buffers[tile + run - 1]->Get_DX11_Twin(), buffers[tile + run]->Get_DX11_Twin()))
		++run;
	return run;
}

//=============================================================================
// HeightMapRenderObjClass::freeMapResources
//=============================================================================
/** Frees the w3d resources used to draw the terrain. */
//=============================================================================
Int HeightMapRenderObjClass::freeMapResources(void)
{
	BaseHeightMapRenderObjClass::freeMapResources();
	freeIndexVertexBuffers();

	return 0;
}


//=============================================================================
// HeightMapRenderObjClass::doTheDynamicLight
//=============================================================================
/** Calculates the diffuse lighting as affected by dynamic lighting. */
//=============================================================================
UnsignedInt HeightMapRenderObjClass::doTheDynamicLight(VERTEX_FORMAT *vb, VERTEX_FORMAT *vbMirror, Vector3*light, Vector3*normal,  const DynamicLightInputs lights[], const Int lightsHere[], Int numHere)
{
#ifdef USE_NORMALS
	return;
#else
	Real shadeR, shadeG, shadeB;
	Int diffuse = vbMirror->diffuse;
#ifdef _DEBUG
	//vbMirror->diffuse += 30;	// Shows which vertexes are geting touched by dynamic light. debug only.
#endif
	
	// (gth) avoiding the extra divides (compiler unfortunately didn't do this automatically...)
	const float oo255 = (1.0f/255.0f);  
	shadeR = ((diffuse>>16)&0x00FF) * oo255;
	shadeG = ((diffuse>>8)&0x00FF) * oo255;
	shadeB = (diffuse&0x00FF) * oo255;

	Int alpha = (diffuse>>24)&0x00FF;
	Int k;
	for (k=0; k<numHere; k++) {
		const DynamicLightInputs &dl = lights[lightsHere[k]];
		if (!dl.enabled) {
			continue; // he is turned off.
		}
		Vector3 lightDirection(vbMirror->x, vbMirror->y, vbMirror->z);
		Real factor = 1.0f;
		switch(dl.type) {
		case LightClass::POINT:
		case LightClass::SPOT: {
				lightDirection -= dl.position;
				double range = dl.range, midRange = dl.midRange;
				Real dist = lightDirection.Length();
				if (dist >= range) continue;
				if (midRange < 0.1) continue;
				factor = 1.0f - (dist - midRange) / (range - midRange);
				factor = WWMath::Clamp(factor,0.0f,1.0f);

				// (gth) normalize here since we have the length
				lightDirection /= dist;
			} 
			break;
		case LightClass::DIRECTIONAL:
			lightDirection = dl.spotDirection;
			factor = 1.0;
			break;
		};
		
		// (gth) unneeded due to above normalization
		//lightDirection.Normalize();

		Vector3 lightRay(-lightDirection.X, -lightDirection.Y, -lightDirection.Z);
		Real shade = Vector3::Dot_Product(lightRay, *normal); 
		shade *= factor;
		const Vector3 &diffuse = dl.diffuse;
		const Vector3 &ambient = dl.ambient;
		if (shade > 1.0) shade = 1.0;
		if(shade < 0.0f) shade = 0.0f;
		shadeR += shade*diffuse.X;
		shadeG += shade*diffuse.Y;
		shadeB += shade*diffuse.Z;		
		shadeR += factor*ambient.X;
		shadeG += factor*ambient.Y;
		shadeB += factor*ambient.Z;		

	} 
	if (shadeR > 1.0) shadeR = 1.0;
	if(shadeR < 0.0f) shadeR = 0.0f;
	if (shadeG > 1.0) shadeG = 1.0;
	if(shadeG < 0.0f) shadeG = 0.0f;
	if (shadeB > 1.0) shadeB = 1.0;
	if(shadeB < 0.0f) shadeB = 0.0f;
	shadeR*=255.0f;
	shadeG*=255.0f;
	shadeB*=255.0f;

//	(gth) faster float to int conversion, return the result so we can re-use it.
//	vb->diffuse=REAL_TO_INT(shadeB) | (REAL_TO_INT(shadeG) << 8) | (REAL_TO_INT(shadeR) << 16) | ((int)alpha << 24);
	UnsignedInt light_val = WWMath::Float_To_Int_Chop(shadeB) | (WWMath::Float_To_Int_Chop(shadeG) << 8) | (WWMath::Float_To_Int_Chop(shadeR) << 16) | ((int)alpha << 24);
	vb->diffuse = light_val;
	return light_val;

#endif
}

/** A vertex's place on the map's own ground picture, in both UV sets (Classic +). */
static inline void layGroundPicture(WorldHeightMap *pMap, VERTEX_FORMAT *vb)
{
	pMap->getGroundPictureUV(vb->x, vb->y, vb->u1, vb->v1);
	vb->u2 = vb->u1;
	vb->v2 = vb->v1;
}

/* (G535) The whole ground is written once a match, as its map is loaded: a quarter of a second and more on one thread for a map of 1596 x 1596.  A
	 tile is put together in its own memory first and goes from there into the card's: all the tiles' first half is done by the helpers side by
	 side (FILL_MEMORY), the second by the main thread, which has the card (FILL_CARD).  Everywhere else updateVB does both, as ever. */
enum GroundFill { FILL_BOTH, FILL_MEMORY, FILL_CARD };
static GroundFill s_groundFill = FILL_BOTH;		///< updateBlock's; it stands still while the helpers are at work

//=============================================================================
// HeightMapRenderObjClass::updateVB
//=============================================================================
/** Update a rectangular block of the given Vertex Buffer. 
data is expected to be an array same dimensions as current heightmap
mapped into this VB.
*/
//=============================================================================
Int HeightMapRenderObjClass::updateVB(DX8VertexBufferClass	*pVB, char *data, Int x0, Int y0, Int x1, Int y1, Int originX, Int originY, WorldHeightMap *pMap, RefRenderObjListIterator *pLightsIterator)
{
	Int i,j;
	Vector3 lightRay[MAX_GLOBAL_LIGHTS];
	Int xCoord, yCoord;
	Int vn0,un0,vp1,up1;
	Vector3 l2r,n2f,normalAtTexel;
	Int	vertsPerRow=(VERTEX_BUFFER_TILE_LENGTH)*4;	//vertices per row of VB

	Int cellOffset = 1;
	if (HALF_RES_MESH) {
		cellOffset = 2;
	}

	const GroundFill part = s_groundFill;
	if (part != FILL_MEMORY) {
		REF_PTR_SET(m_map, pMap);	//update our heightmap pointer in case it changed since last call.
		m_lastRelightValid = false;	// the tile's diffuse goes back to static lighting, so the dynamic lights must be redone
	}
	// A map with its own ground picture (Classic +, ClassicPlusGround) lays the picture over every cell by
	// the vertex's place in the world, in both UV sets: the terrain program blends the picture with itself
	// and lights it as it lights the tiles.
	const Bool groundPicture = pMap != NULL && pMap->getGroundPictureTexture() != NULL;
	// The tile this fill writes, for its box (updateBlock hands the tile at originX, originY).
	TileBounds *bounds = NULL;
	{
		Int tile = (originY/VERTEX_BUFFER_TILE_LENGTH)*m_numVBTilesX + originX/VERTEX_BUFFER_TILE_LENGTH;
		if (part == FILL_MEMORY) {
			// a helper: its own tile's box and nothing else of the ground
			if (tile >= 0 && tile < (Int)m_tileBounds.size() && m_vertexBufferTiles && m_vertexBufferTiles[tile] == pVB)
				bounds = &m_tileBounds[tile];
		} else if (tile >= 0 && tile < (Int)m_tileBounds.size() && m_vertexBufferTiles && m_vertexBufferTiles[tile] == pVB) {
			bounds = &m_tileBounds[tile];
			m_squaresKnown = FALSE;		// (G344) it may grow
			if (tile < (Int)m_tileFog.size())
				m_tileFog[tile].version = 0;		// (G419)
		} else {
			m_tileBounds.clear();	// a tile somewhere else than expected: no culling from here on
			m_squaresKnown = FALSE;
		}
	}
	if (m_vertexBufferTiles && pMap)
	{
#ifdef _DEBUG
		assert(x0 >= originX && y0 >= originY && x1>x0 && y1>y0 && x1<=originX+VERTEX_BUFFER_TILE_LENGTH && y1<=originY+VERTEX_BUFFER_TILE_LENGTH);
#endif 

		// the global light directions do not change while one vertex buffer tile is being filled,
		// so build the rays once here instead of once per vertex - this loop used to sit inside
		// the i/j double loop and ran for every one of the tile's vertices.
		for (Int lightIndex=0; lightIndex < TheGlobalData->m_numGlobalLights; lightIndex++)
		{
			const Coord3D *lightPos = &TheGlobalData->m_terrainLightPos[lightIndex];
			lightRay[lightIndex].Set(-lightPos->x, -lightPos->y, -lightPos->z);
		}

		std::optional<DX8VertexBufferClass::WriteLockClass> lockVtxBuffer;
		VERTEX_FORMAT *vbHardware = NULL;
		if (part != FILL_MEMORY) {
			lockVtxBuffer.emplace(pVB);
			vbHardware = (VERTEX_FORMAT*)lockVtxBuffer->Get_Vertex_Array();
			// a failed lock - a device that has gone away - hands back nothing to copy the tile into
			if (vbHardware == NULL) {
				return 0;
			}
		}
		VERTEX_FORMAT *vBase = (VERTEX_FORMAT*)data;
		if (part == FILL_CARD) {	// (G535) the cells are in the memory already: these rows of them
			for (j=y0; j<y1; j++) {
				const Int first = (j-originY)*vertsPerRow + (x0-originX)*4;
				memcpy(vbHardware+first, vBase+first, (x1-x0)*4*sizeof(VERTEX_FORMAT));
			}
		}
		// Note that we are building the vertex buffer data in the memory buffer, data.
		// At the bottom, we will copy the final vertex data for one cell into the 
		// hardware vertex buffer. 
		
		for (j = part == FILL_CARD ? y1 : y0; j<y1; j++)
		{
			VERTEX_FORMAT *vb = vBase;
			if (HALF_RES_MESH) {
				if (j&1) continue;
				vb += ((j-originY)/2)*vertsPerRow/2;	//skip to correct row in vertex buffer
				vb += ((x0-originX)/2)*4;		//skip to correct vertex in row.
			} else {
				vb += (j-originY)*vertsPerRow;	//skip to correct row in vertex buffer
				vb += (x0-originX)*4;		//skip to correct vertex in row.
			}
			vn0 = getYWithOrigin(j)-cellOffset;
			if (vn0 < -pMap->getDrawOrgY())
				vn0=-pMap->getDrawOrgY();
			vp1 = getYWithOrigin(j+cellOffset)+cellOffset;
			if (vp1 >= pMap->getYExtent()-pMap->getDrawOrgY())
				vp1=pMap->getYExtent()-pMap->getDrawOrgY()-1;

			yCoord = getYWithOrigin(j)+pMap->getDrawOrgY();
			for (i=x0; i<x1; i++)
			{
				if (HALF_RES_MESH) {
					if (i&1) continue;
				}
				un0 = getXWithOrigin(i)-cellOffset;
				if (un0 < -pMap->getDrawOrgX())
					un0=-pMap->getDrawOrgX();
				up1 = getXWithOrigin(i+cellOffset)+cellOffset;
				if (up1 >= pMap->getXExtent()-pMap->getDrawOrgX())
					up1=pMap->getXExtent()-pMap->getDrawOrgX()-1;
				xCoord = getXWithOrigin(i)+pMap->getDrawOrgX();

				//update the 4 vertices in this block
				float U[4], V[4];
				UnsignedByte alpha[4];
				float UA[4], VA[4];
				Bool flipForBlend = false;			 // True if the blend needs the triangles flipped.

				if (pMap) {
					pMap->getUVData(getXWithOrigin(i),getYWithOrigin(j),U, V, HALF_RES_MESH);
					pMap->getAlphaUVData(getXWithOrigin(i),getYWithOrigin(j), UA, VA, alpha, &flipForBlend, HALF_RES_MESH);
				} 


				//top-left sample
				l2r.Set(2*MAP_XY_FACTOR,0,MAP_HEIGHT_SCALE*(pMap->getDisplayHeight(getXWithOrigin(i)+cellOffset, getYWithOrigin(j)) - pMap->getDisplayHeight(un0, getYWithOrigin(j))));
				n2f.Set(0,2*MAP_XY_FACTOR,MAP_HEIGHT_SCALE*(pMap->getDisplayHeight(getXWithOrigin(i), (getYWithOrigin(j)+cellOffset)) - pMap->getDisplayHeight(getXWithOrigin(i), vn0)));
				
#ifdef ALLOW_TEMPORARIES
				normalAtTexel= Normalize(Vector3::Cross_Product(l2r,n2f));
#else
				Vector3::Normalized_Cross_Product(l2r, n2f, &normalAtTexel);
#endif

				vb->x=xCoord;
				vb->y=yCoord;
				vb->z=  ((float)pMap->getDisplayHeight(getXWithOrigin(i), getYWithOrigin(j)))*MAP_HEIGHT_SCALE;
				vb->x = ADJUST_FROM_INDEX_TO_REAL(vb->x);
				vb->y = ADJUST_FROM_INDEX_TO_REAL(vb->y);
				vb->u1=U[0];
				vb->v1=V[0];
				vb->u2=UA[0];
				vb->v2=VA[0];
				if (groundPicture)
					layGroundPicture(pMap, vb);
				doTheLight(vb, lightRay, &normalAtTexel, pLightsIterator, alpha[0]);
				vb++;

				//top-right sample
				l2r.Set(2*MAP_XY_FACTOR,0,MAP_HEIGHT_SCALE*(pMap->getDisplayHeight(up1 , getYWithOrigin(j) ) - pMap->getDisplayHeight(getXWithOrigin(i) , getYWithOrigin(j) )));
				n2f.Set(0,2*MAP_XY_FACTOR,MAP_HEIGHT_SCALE*(pMap->getDisplayHeight(getXWithOrigin(i)+cellOffset , (getYWithOrigin(j)+cellOffset) ) - pMap->getDisplayHeight(getXWithOrigin(i)+cellOffset , vn0 )));
				
#ifdef ALLOW_TEMPORARIES
				normalAtTexel= Normalize(Vector3::Cross_Product(l2r,n2f));
#else
				Vector3::Normalized_Cross_Product(l2r, n2f, &normalAtTexel);
#endif

				vb->x=xCoord+cellOffset;
				vb->y=yCoord;
				vb->z=  ((float)pMap->getDisplayHeight(getXWithOrigin(i)+cellOffset, getYWithOrigin(j)))*MAP_HEIGHT_SCALE;
				vb->x = ADJUST_FROM_INDEX_TO_REAL(vb->x);
				vb->y = ADJUST_FROM_INDEX_TO_REAL(vb->y);
				vb->u1=U[1];
				vb->v1=V[1];
				vb->u2=UA[1];
				vb->v2=VA[1];
				if (groundPicture)
					layGroundPicture(pMap, vb);
				doTheLight(vb, lightRay, &normalAtTexel, pLightsIterator, alpha[1]);
				vb++;

				//bottom-right sample
				l2r.Set(2*MAP_XY_FACTOR,0,MAP_HEIGHT_SCALE*(pMap->getDisplayHeight(up1 , (getYWithOrigin(j)+cellOffset) ) - pMap->getDisplayHeight(getXWithOrigin(i) , (getYWithOrigin(j)+cellOffset) )));
				n2f.Set(0,2*MAP_XY_FACTOR,MAP_HEIGHT_SCALE*(pMap->getDisplayHeight(getXWithOrigin(i)+cellOffset , vp1 ) - pMap->getDisplayHeight(getXWithOrigin(i)+cellOffset , getYWithOrigin(j) )));
				
#ifdef ALLOW_TEMPORARIES
				normalAtTexel= Normalize(Vector3::Cross_Product(l2r,n2f));
#else
				Vector3::Normalized_Cross_Product(l2r, n2f, &normalAtTexel);
#endif

				vb->x=xCoord+cellOffset;
				if (yCoord + 1 == pMap->getDrawOrgY() + m_y - 1) { 
					vb->y=yCoord+1;
				} else {
					vb->y=yCoord+cellOffset;
				}
				vb->z=  ((float)pMap->getDisplayHeight(getXWithOrigin(i)+cellOffset, getYWithOrigin(j)+cellOffset))*MAP_HEIGHT_SCALE;
				vb->x = ADJUST_FROM_INDEX_TO_REAL(vb->x);
				vb->y = ADJUST_FROM_INDEX_TO_REAL(vb->y);
				vb->u1=U[2];
				vb->v1=V[2];
				vb->u2=UA[2];
				vb->v2=VA[2];
				if (groundPicture)
					layGroundPicture(pMap, vb);
				doTheLight(vb, lightRay, &normalAtTexel, pLightsIterator, alpha[2]);
				vb++;

				//bottom-left sample
				l2r.Set(2*MAP_XY_FACTOR,0,MAP_HEIGHT_SCALE*(pMap->getDisplayHeight(getXWithOrigin(i)+cellOffset , (getYWithOrigin(j)+cellOffset) ) - pMap->getDisplayHeight(un0 , (getYWithOrigin(j)+cellOffset) )));
				n2f.Set(0,2*MAP_XY_FACTOR,MAP_HEIGHT_SCALE*(pMap->getDisplayHeight(getXWithOrigin(i) , vp1 ) - pMap->getDisplayHeight(getXWithOrigin(i) , getYWithOrigin(j) )));
				
#ifdef ALLOW_TEMPORARIES
				normalAtTexel= Normalize(Vector3::Cross_Product(l2r,n2f));
#else
				Vector3::Normalized_Cross_Product(l2r, n2f, &normalAtTexel);
#endif

				if (xCoord == pMap->getDrawOrgX()) { 
					vb->x=xCoord;
					//if (vb->x < 0) vb->x = 0;
				} else {
					vb->x=xCoord;
				}
				if (yCoord + 1 == pMap->getDrawOrgY() + m_y - 1) { 
					vb->y=yCoord+1;
				} else {
					vb->y=yCoord+cellOffset;
				}
				vb->z=  ((float)pMap->getDisplayHeight(getXWithOrigin(i), getYWithOrigin(j)+cellOffset))*MAP_HEIGHT_SCALE;
				vb->x = ADJUST_FROM_INDEX_TO_REAL(vb->x);
				vb->y = ADJUST_FROM_INDEX_TO_REAL(vb->y);
				vb->u1=U[3];
				vb->v1=V[3];
				vb->u2=UA[3];
				vb->v2=VA[3];
				if (groundPicture)
					layGroundPicture(pMap, vb);
				doTheLight(vb, lightRay, &normalAtTexel, pLightsIterator, alpha[3]);
				vb++;

				VERTEX_FORMAT *pCurVertices = vb-4;
#ifdef FLIP_TRIANGLES // jba - reduces "diamonding" in some cases, not others.  Better cliffs, though.
				VERTEX_FORMAT tmpVertex;
				if (flipForBlend) {
					tmpVertex = pCurVertices[0];
					pCurVertices[0] = pCurVertices[1];
					pCurVertices[1] = pCurVertices[2];
					pCurVertices[2] = pCurVertices[3];
					pCurVertices[3] = tmpVertex;
				}
#endif

				if (m_showImpassableAreas) {
					// Color impassable cells "red"
					DEBUG_ASSERTCRASH(PATHFIND_CELL_SIZE_F == MAP_XY_FACTOR, ("Pathfind must be terrain cell size, or this code needs reworking.  John A."));
					Real borderHiX = (pMap->getXExtent()-2*pMap->getBorderSizeInline())*MAP_XY_FACTOR;
					Real borderHiY = (pMap->getYExtent()-2*pMap->getBorderSizeInline())*MAP_XY_FACTOR;
					Bool border = pCurVertices[0].x == -MAP_XY_FACTOR || pCurVertices[0].y == -MAP_XY_FACTOR;
					Bool cliffMapped = pMap->isCliffMappedTexture(getXWithOrigin(i), getYWithOrigin(j));
					if (pCurVertices[0].x == borderHiX) {
						border = true;
					}
					if (pCurVertices[0].y == borderHiY) {
						border = true;
					}
					Bool isCliff = pMap->getCliffState(getXWithOrigin(i)+pMap->getDrawOrgX(), getYWithOrigin(j)+pMap->getDrawOrgY())
												 || showAsVisibleCliff(getXWithOrigin(i) + pMap->getDrawOrgX(), getYWithOrigin(j)+pMap->getDrawOrgY());

					if ( isCliff || border || cliffMapped) {
						Int cellX, cellY;
						for (cellX=0; cellX<2; cellX++) {
							for (cellY=0; cellY<2; cellY++) {
								Int vertex = cellX+2*cellY;
								if (border) {
									Bool doBorder = false;
									if (pCurVertices[vertex].y >= 0 && pCurVertices[vertex].y <= borderHiY) {
										if (pCurVertices[vertex].x == 0 || pCurVertices[vertex].x == borderHiX) {
											doBorder = true;
										}
									}
									if (pCurVertices[vertex].x >= 0 && pCurVertices[vertex].x <= borderHiX) {
										if (pCurVertices[vertex].y == 0 || pCurVertices[vertex].y == borderHiY) {
											doBorder = true;
										}
									}
									if (doBorder) {
										pCurVertices[vertex].diffuse &= 0xFF0000ff; // blue with alpha.
									}
								} else if (isCliff) {
									pCurVertices[vertex].diffuse &= 0xFFFF0000; // red with alpha.
								}
								if (cliffMapped && vertex==0) {
									pCurVertices[vertex].diffuse &= 0xFF000000; // Black.
									pCurVertices[vertex].diffuse |= 0xff00; // Add green.
								}
							}
						}
					}
				}

				// Note - We have been building the vertex buffer in the memory location.
				// Now copy the set of vertices into the hardware buffer.
				// We don't copy the whole vertex buffer because we often update only
				// a couple of rows and its a lot faster to just copy the ones that change.
				Int offset = pCurVertices - vBase;
				if (vbHardware != NULL)
					memcpy(vbHardware+offset, pCurVertices, 4*sizeof(VERTEX_FORMAT));

				if (bounds) {
					for (Int corner = 0; corner < 4; ++corner) {
						const Vector3 at(pCurVertices[corner].x, pCurVertices[corner].y, pCurVertices[corner].z);
						if (!bounds->written) {
							bounds->lo = at;
							bounds->hi = at;
							bounds->written = true;
						} else {
							bounds->lo.Update_Min(at);
							bounds->hi.Update_Max(at);
						}
					}
				}
			}
		}
		// (G92e) how much of the tile is ground now, and its coarse corners again
		if (part != FILL_MEMORY)
		{
			const Int lodTile = (originY/VERTEX_BUFFER_TILE_LENGTH)*m_numVBTilesX + originX/VERTEX_BUFFER_TILE_LENGTH;
			if (!HALF_RES_MESH && lodTile >= 0 && lodTile < (Int)m_tileWrittenX.size() && lodTile < m_numVertexBufferTiles
				&& m_vertexBufferTiles[lodTile] == pVB) {
				if (x1 - originX > m_tileWrittenX[lodTile]) m_tileWrittenX[lodTile] = (UnsignedByte)(x1 - originX);
				if (y1 - originY > m_tileWrittenY[lodTile]) m_tileWrittenY[lodTile] = (UnsignedByte)(y1 - originY);
				buildLodTile(lodTile);
			}
		}
		return 0; //success.
	}
	return -1;
}

//=============================================================================
// HeightMapRenderObjClass::lightTileRow
//=============================================================================
/** (G193) The cells of one row of a tile that a light covers now or did before: their corners' own colour and the lights'.  Reads the
	* map and the lights and writes the row's own vertices and notes, so any thread may do it. */
//=============================================================================
void HeightMapRenderObjClass::lightTileRow(const RelitTile &tile, Int j, std::vector<LodLightWrite> &lod)
{
	const Int vertsPerRow=(VERTEX_BUFFER_TILE_LENGTH)*4;	//vertices per row of VB
	const Int x0 = tile.x0, x1 = tile.x1, y0 = tile.y0, originX = tile.originX, originY = tile.originY;
	const Int numLights = tile.numLights;
	Int i, k;
	Int vn0, un0, vp1, up1;
	Vector3 l2r, n2f, normalAtTexel;
	VERTEX_FORMAT *vb;
	const UnsignedInt quads = tile.quadsInRow[j-y0];
	if (quads == 0) {
		return;
	}
	vn0 = getYWithOrigin(j)-1;
	if (vn0 < -m_map->getDrawOrgY())
		vn0=-m_map->getDrawOrgY();
	vp1 = getYWithOrigin(j+1)+1;
	if (vp1 >= m_map->getYExtent()-m_map->getDrawOrgY())
		vp1=m_map->getYExtent()-m_map->getDrawOrgY()-1;

	for (i=x0; i<x1; i++)
	{
		if (!(quads & (1u<<(i-x0)))) {
			continue;
		}
		Int lightsHere[MAX_ENABLED_DYNAMIC_LIGHTS];
		Int numHere = 0;
		UnsignedInt lit[4];	// (G92e) the colours this quad's corners get, for the coarse tiles
		for (k=0; k<numLights; k++) {
			if ((tile.rowsNow[k] & (1u<<(j-y0))) && (tile.colsNow[k] & (1u<<(i-x0)))) {
				lightsHere[numHere++] = tile.light[k];
			}
		}
		// vb is the pointer to the vertex in the hardware dx8 vertex buffer.
		Int offset = (j-originY)*vertsPerRow+4*(i-originX);
		if (HALF_RES_MESH) {
			offset = (j-originY)*vertsPerRow/4+2*(i-originX);
		}
		vb = tile.base + offset;	//skip to correct row in vertex buffer
		// vbMirror is the pointer to the vertex in our memory based copy.
		// The important point is that we can read out of our copy to get the original
		// diffuse color, and xyz location.  It is VERY SLOW to read out of the
		// hardware vertex buffer, possibly worse... jba.
		VERTEX_FORMAT *vbMirror = tile.mirror + offset;
		un0 = getXWithOrigin(i)-1;
		if (un0 < -m_map->getDrawOrgX())
			un0=-m_map->getDrawOrgX();
		up1 = getXWithOrigin(i+1)+1;
		if (up1 >= m_map->getXExtent()-m_map->getDrawOrgX())
			up1=m_map->getXExtent()-m_map->getDrawOrgX()-1;

		Vector3 lightRay(0,0,0);

		//top-left sample
		l2r.Set(2*MAP_XY_FACTOR,0,MAP_HEIGHT_SCALE*(m_map->getDisplayHeight(getXWithOrigin(i)+1, getYWithOrigin(j)) - m_map->getDisplayHeight(un0, getYWithOrigin(j))));
		n2f.Set(0,2*MAP_XY_FACTOR,MAP_HEIGHT_SCALE*(m_map->getDisplayHeight(getXWithOrigin(i), (getYWithOrigin(j)+1)) - m_map->getDisplayHeight(getXWithOrigin(i), vn0)));
		
#ifdef ALLOW_TEMPORARIES
		normalAtTexel= Normalize(Vector3::Cross_Product(l2r,n2f));
#else
		Vector3::Normalized_Cross_Product(l2r, n2f, &normalAtTexel);
#endif

		lit[0] = doTheDynamicLight(vb, vbMirror, &lightRay, &normalAtTexel, m_lastRelight.lights, lightsHere, numHere);
		vb++;	vbMirror++;

		//top-right sample
		l2r.Set(2*MAP_XY_FACTOR,0,MAP_HEIGHT_SCALE*(m_map->getDisplayHeight(up1 , getYWithOrigin(j) ) - m_map->getDisplayHeight(getXWithOrigin(i) , getYWithOrigin(j) )));
		n2f.Set(0,2*MAP_XY_FACTOR,MAP_HEIGHT_SCALE*(m_map->getDisplayHeight(getXWithOrigin(i)+1 , (getYWithOrigin(j)+1) ) - m_map->getDisplayHeight(getXWithOrigin(i)+1 , vn0 )));
		
#ifdef ALLOW_TEMPORARIES
		normalAtTexel= Normalize(Vector3::Cross_Product(l2r,n2f));
#else
		Vector3::Normalized_Cross_Product(l2r, n2f, &normalAtTexel);
#endif

		lit[1] = doTheDynamicLight(vb, vbMirror, &lightRay, &normalAtTexel, m_lastRelight.lights, lightsHere, numHere);
		vb++;	vbMirror++;

		//bottom-right sample
		l2r.Set(2*MAP_XY_FACTOR,0,MAP_HEIGHT_SCALE*(m_map->getDisplayHeight(up1 , (getYWithOrigin(j)+1) ) - m_map->getDisplayHeight(getXWithOrigin(i) , (getYWithOrigin(j)+1) )));
		n2f.Set(0,2*MAP_XY_FACTOR,MAP_HEIGHT_SCALE*(m_map->getDisplayHeight(getXWithOrigin(i)+1 , vp1 ) - m_map->getDisplayHeight(getXWithOrigin(i)+1 , getYWithOrigin(j) )));
		
#ifdef ALLOW_TEMPORARIES
		normalAtTexel= Normalize(Vector3::Cross_Product(l2r,n2f));
#else
		Vector3::Normalized_Cross_Product(l2r, n2f, &normalAtTexel);
#endif

		lit[2] = doTheDynamicLight(vb, vbMirror, &lightRay, &normalAtTexel, m_lastRelight.lights, lightsHere, numHere);
		vb++;	vbMirror++;

		//bottom-left sample
		l2r.Set(2*MAP_XY_FACTOR,0,MAP_HEIGHT_SCALE*(m_map->getDisplayHeight(getXWithOrigin(i)+1 , (getYWithOrigin(j)+1) ) - m_map->getDisplayHeight(un0 , (getYWithOrigin(j)+1) )));
		n2f.Set(0,2*MAP_XY_FACTOR,MAP_HEIGHT_SCALE*(m_map->getDisplayHeight(getXWithOrigin(i) , vp1 ) - m_map->getDisplayHeight(getXWithOrigin(i) , getYWithOrigin(j) )));
		
#ifdef ALLOW_TEMPORARIES
		normalAtTexel= Normalize(Vector3::Cross_Product(l2r,n2f));
#else
		Vector3::Normalized_Cross_Product(l2r, n2f, &normalAtTexel);
#endif

		lit[3] = doTheDynamicLight(vb, vbMirror, &lightRay, &normalAtTexel, m_lastRelight.lights, lightsHere, numHere);
		vb++;	vbMirror++;
		noteLodLight(tile.lodTile, i-originX, j-originY, vbMirror-4, lit, lod);	// (G92e)
	}
}

void HeightMapRenderObjClass::relitRowJob(Int index, void *context)
{
	HeightMapRenderObjClass *map = (HeightMapRenderObjClass *)context;
	RelitRow &row = map->m_relitRows[index];
	map->lightTileRow(map->m_relitTiles[row.tile], row.row, row.lod);
}

//=============================================================================
// HeightMapRenderObjClass::lightRelitTiles
//=============================================================================
/** (G193) The tiles updateVBForLight opened: all their rows on the job pool, then each tile's coarse corners, and it is closed. */
//=============================================================================
void HeightMapRenderObjClass::lightRelitTiles(void)
{
	if (m_relitTiles.empty())
		return;
	JobSystem::parallel_for(m_relitRowCount, 4, relitRowJob, this);
	const Bool together = (TheDrawingAsBefore & DRAWING_AS_BEFORE_GROUND) == 0;		// (G289) their bytes to the card at once
	if (together)
		Direct3D11_Gather_Uploads();
	static std::vector<LodLightWrite> lodWrites;
	size_t at = 0;
	for (size_t t = 0; t < m_relitTiles.size(); t++)
	{
		lodWrites.clear();
		for (; at < (size_t)m_relitRowCount && m_relitRows[at].tile == (Int)t; at++)
			lodWrites.insert(lodWrites.end(), m_relitRows[at].lod.begin(), m_relitRows[at].lod.end());
		writeLodLights(m_relitTiles[t].lodTile, lodWrites);	// (G92e) the coarse tiles' corners take the same light
		delete m_relitTiles[t].lock;
	}
	if (together)
		Direct3D11_Send_Uploads();
	m_relitTiles.clear();
	m_relitRowCount = 0;
}

//=============================================================================
// HeightMapRenderObjClass::updateVBForLight
//=============================================================================
/** Update the dynamic lighting values only in a rectangular block of the given Vertex Buffer. 
The vertex locations and texture coords are unchanged.
*/
Int HeightMapRenderObjClass::updateVBForLight(DX8VertexBufferClass	*pVB, char *data, Int x0, Int y0, Int x1, Int y1, Int originX, Int originY,
	const LightBits &cols, const LightBits &rows, Int numLights)
{
	Int j,k;
	Int	vertsPerRow=(VERTEX_BUFFER_TILE_LENGTH)*4;	//vertices per row of VB

	if (m_vertexBufferTiles && m_map)
	{
#ifdef _DEBUG
		assert(x0 >= originX && y0 >= originY && x1>x0 && y1>y0 && x1<=originX+VERTEX_BUFFER_TILE_LENGTH && y1<=originY+VERTEX_BUFFER_TILE_LENGTH);
#endif 

		// The tile's columns and rows each light covers, one bit each, where it is now and where it was
		// at the last relight.  A quad under either rectangle of any light is rewritten, the old rectangle
		// so it goes back to its own colour.  Only the lights whose new rectangle holds a quad can reach
		// its corners: that rectangle is the light's whole range rounded out to cells.  Asking every light
		// at every quad and every corner was a third of the render on a crowded Classic frame.
		Int lights[MAX_ENABLED_DYNAMIC_LIGHTS];		// (G199) the ones on this tile, in the pass's order
		Int onTile = 0;
		for (k=0; k<numLights; k++) {
			if ((cols.now[k] != 0 && rows.now[k] != 0) || (cols.prev[k] != 0 && rows.prev[k] != 0))
				lights[onTile++] = k;
		}
		if (onTile == 0)
			return 0;

		// Lock only from the first quad the loop below writes to the end of the last one.  The
		// whole tile is 4096 vertices, and with Direct3D 11 its unlock copied every byte into the
		// D3D9 buffer and again into the D3D11 one for a light a few cells wide.  The bytes outside
		// the range are untouched, and every copy of them already holds the same thing.
		UnsignedInt quadsInRow[VERTEX_BUFFER_TILE_LENGTH];
		Int firstVertex = -1;
		Int endVertex = 0;
		for (j=y0; j<y1; j++)
		{
			UnsignedInt quads = 0;
			for (k=0; k<onTile; k++) {
				if (rows.now[lights[k]] & (1u<<(j-y0))) quads |= cols.now[lights[k]];
				if (rows.prev[lights[k]] & (1u<<(j-y0))) quads |= cols.prev[lights[k]];
			}
			quadsInRow[j-y0] = quads;
			if (quads == 0)
				continue;
			Int first = 0, last = VERTEX_BUFFER_TILE_LENGTH-1;
			while (!(quads & (1u<<first))) ++first;
			while (!(quads & (1u<<last))) --last;
			first += x0;
			last += x0;
			if (firstVertex < 0)
				firstVertex = HALF_RES_MESH ? (j-originY)*vertsPerRow/4+2*(first-originX) : (j-originY)*vertsPerRow+4*(first-originX);
			endVertex = (HALF_RES_MESH ? (j-originY)*vertsPerRow/4+2*(last-originX) : (j-originY)*vertsPerRow+4*(last-originX)) + 4;
		}
		if (firstVertex < 0)
			return 0;	// no quad under a light: the loop below would write nothing

		// (G92e) the tile this is, for its coarse corners
		Int lodTile = (originY/VERTEX_BUFFER_TILE_LENGTH)*m_numVBTilesX + originX/VERTEX_BUFFER_TILE_LENGTH;
		if (lodTile < 0 || lodTile >= m_numVertexBufferTiles || m_vertexBufferTiles[lodTile] != pVB)
			lodTile = -1;

		DX8VertexBufferClass::AppendLockClass *lock = new DX8VertexBufferClass::AppendLockClass(pVB, firstVertex, endVertex-firstVertex);
		VERTEX_FORMAT *vLocked = (VERTEX_FORMAT*)lock->Get_Vertex_Array();
		// a failed lock - a device that has gone away - hands back nothing to light
		if (vLocked == NULL) {
			delete lock;
			m_lastRelightValid = false;	// nothing written, so the next pass tries again
			return 0;
		}

		/* (G193) Opened, and its rows put with the other tiles': lightRelitTiles lights them all at once.  (G143) gave the job pool the
			 rows of one tile at a time, when a tile had a hundred cells to light; but a shot's flash lights a few cells of a tile or
			 two, and late in a big match it was dozens of such tiles a picture, lit here one after the other: a millisecond and a half. */
		RelitTile tile;
		tile.lock = lock;
		tile.base = vLocked - firstVertex;	// offsets below stay tile-relative
		tile.mirror = (VERTEX_FORMAT*)data;
		tile.x0 = x0;
		tile.x1 = x1;
		tile.y0 = y0;
		tile.originX = originX;
		tile.originY = originY;
		tile.lodTile = lodTile;
		tile.numLights = onTile;
		tile.firstRow = m_relitRowCount;
		for (k=0; k<onTile; k++) {
			tile.light[k] = lights[k];
			tile.colsNow[k] = cols.now[lights[k]];
			tile.rowsNow[k] = rows.now[lights[k]];
		}
		for (j=y0; j<y1; j++)
		{
			tile.quadsInRow[j-y0] = quadsInRow[j-y0];
			if (quadsInRow[j-y0] == 0)
				continue;
			if (m_relitRowCount == (Int)m_relitRows.size())
				m_relitRows.push_back(RelitRow());
			RelitRow &row = m_relitRows[m_relitRowCount++];
			row.tile = (Int)m_relitTiles.size();
			row.row = j;
			row.lod.clear();
		}
		m_relitTiles.push_back(tile);
		return 0; //success.
	}
	return -1;
}





//=============================================================================
// HeightMapRenderObjClass::doPartialUpdate
//=============================================================================
/** Updates a partial block of vertices from [x0,y0 to x1,y1]
The coordinates in partialRange are map cell coordinates, relative to the entire map.
The vertex coordinates and texture coordinates, as well as static lighting are updated.
*/
void HeightMapRenderObjClass::doPartialUpdate(const IRegion2D &partialRange, WorldHeightMap *htMap, RefRenderObjListIterator *pLightsIterator)
{	
	// Adjust range into the current drawn map range.
	Int minX = partialRange.lo.x - htMap->getDrawOrgX();
	Int maxX = partialRange.hi.x - htMap->getDrawOrgX();
	Int minY = partialRange.lo.y - htMap->getDrawOrgY();
	Int maxY = partialRange.hi.y - htMap->getDrawOrgY();
	if (minX<0) minX = 0;
	if (minY<0) minY = 0;
	if (maxX > m_x-1) maxX = m_x-1;
	if (maxY > m_y-1) maxY = m_y-1;
	if (maxX < minX) return;
	if (maxY < minY) return;
	if (m_originX == 0 && m_originY == 0) {
		// simple case.
		updateBlock(minX, minY, maxX, maxY,
								htMap, pLightsIterator);
	}
	else
	{
		minY = minY+m_originY;
		maxY = maxY+m_originY;

		if (minY> m_y-1) {
			minY -= m_y-1;
 			maxY -= m_y-1;
		}
		if (maxY > m_y-1) {
			maxY -= m_y-1;
			updateBlock(0, minY, m_x-1, m_y-1, htMap, pLightsIterator);
			updateBlock(0, 0, m_x-1, maxY, htMap, pLightsIterator);
		} else {
			updateBlock(0, minY, m_x-1, maxY, htMap, pLightsIterator);
		}
	}

	if (!m_extraBlendTilePositions)
	{	//Need to allocate memory
		m_extraBlendTilePositions = NEW Int[DEFAULT_MAX_MAP_EXTRABLEND_TILES];
		m_extraBlendTilePositionsSize = DEFAULT_MAX_MAP_EXTRABLEND_TILES;
	}
	
	//Find list of all extra blend tiles used on map.  These are tiles with 3 materials/textures
	//over the same tile and require an extra render pass.

	Int i, j;
	m_terrainContentVersion++;	// the 3-way list below changes
	//First remove any existing extra blend tiles within this partial region.
	// (G86f) In one pass that keeps the rest in their order, as the shifts did: a shift of the whole list for
	// each tile taken out was a pass per tile, 12 ms for one building's patch on Hotstepper's list
	{
		Int kept = 0;
		for (j=0; j<m_numExtraBlendTiles; j++)
		{	Int x = m_extraBlendTilePositions[j] & 0xffff;
			Int y = m_extraBlendTilePositions[j] >> 16;
			if (x >= partialRange.lo.x && x < partialRange.hi.x &&
				y >= partialRange.lo.y && y < partialRange.hi.y)
				continue;	//this tile is inside region being updated so remove it
			m_extraBlendTilePositions[kept++] = m_extraBlendTilePositions[j];
		}
		m_numExtraBlendTiles = kept;
	}

	for (j=partialRange.lo.y; j<partialRange.hi.y; j++)
		for (i=partialRange.lo.x; i<partialRange.hi.x; i++)
		{
			if (j<0 || i<0) continue;
			Real U[4],V[4];
			UnsignedByte alpha[4];
			Bool flipState,cliffState;
			if (htMap->getExtraAlphaUVData(i,j,U,V,alpha,&flipState, &cliffState))
			{	if (m_numExtraBlendTiles >= m_extraBlendTilePositionsSize)
				{	//no more room to store extra blend tiles so enlarge the buffer.
					Int *tempPositions=NEW Int[m_extraBlendTilePositionsSize+512];
					memcpy(tempPositions, m_extraBlendTilePositions, m_extraBlendTilePositionsSize*sizeof(Int));
					delete [] m_extraBlendTilePositions;
					//enlarge by more tiles to reduce memory trashing
					m_extraBlendTilePositions = tempPositions;
					m_extraBlendTilePositionsSize += 512;
				}
				//Pack x and y position into single integer since maps are limited in size
				m_extraBlendTilePositions[m_numExtraBlendTiles]=i | (j <<16);
				m_numExtraBlendTiles++;
			}
		}
	updateShorelineTiles(partialRange.lo.x,partialRange.lo.y,partialRange.hi.x,partialRange.hi.y,htMap);

	updateViewImpassableAreas(TRUE, minX, maxX, minY, maxY);
}

//=============================================================================
// HeightMapRenderObjClass::updateBlock
//=============================================================================
/** Updates a block of vertices from [x0,y0 to x1,y1]
The vertex coordinates and texture coordinates, as well as static lighting are updated.
*/
Int HeightMapRenderObjClass::updateBlock(Int x0, Int y0, Int x1, Int y1,  WorldHeightMap *pMap, RefRenderObjListIterator *pLightsIterator)
{	
#ifdef _DEBUG
	DEBUG_ASSERTCRASH(x0>=0,  ("HeightMapRenderObjClass::UpdateBlock parameters extend beyond left edge."));
	DEBUG_ASSERTCRASH(y0>=0,  ("HeightMapRenderObjClass::UpdateBlock parameters extend beyond bottom edge."));
	DEBUG_ASSERTCRASH(x1<m_x, ("HeightMapRenderObjClass::UpdateBlock parameters extend beyond right edge."));
	DEBUG_ASSERTCRASH(y1<m_y, ("HeightMapRenderObjClass::UpdateBlock parameters extend beyond top edge."));
	DEBUG_ASSERTCRASH(x0<=x1, ("HeightMapRenderObjClass::UpdateBlock parameters have inside-out rectangle (on X)."));
	DEBUG_ASSERTCRASH(y0<=y1, ("HeightMapRenderObjClass::UpdateBlock parameters have inside-out rectangle (on Y)."));
#endif
	Invalidate_Cached_Bounding_Volumes();
	if (pMap) {
		REF_PTR_SET(m_stageZeroTexture, pMap->getTerrainTexture());
		REF_PTR_SET(m_stageOneTexture, pMap->getAlphaTerrainTexture());
	}

	// (G535) the whole ground, with no lights of the map's own on it (their list is walked by one thread at a time)
	const Int tiles = m_numVBTilesX*m_numVBTilesY;
	Bool side_by_side = pMap != NULL && m_vertexBufferTiles != NULL && x0 <= 0 && y0 <= 0 && x1 >= m_x-1 && y1 >= m_y-1 && tiles >= 64
		&& !HALF_RES_MESH && !m_showImpassableAreas && JobSystem::workerCount() > 1;
	if (side_by_side && pLightsIterator != NULL) {
		pLightsIterator->First();
		side_by_side = pLightsIterator->Is_Done();
	}
	if (side_by_side) {
		struct GroundJob {
			HeightMapRenderObjClass *Ground;
			WorldHeightMap *Map;
			Int X1, Y1;
		} job = { this, pMap, x1, y1 };
		const JobSystem::JobFunc fillTile = []( Int tile, void *context ) {
			const GroundJob *work = (const GroundJob *)context;
			HeightMapRenderObjClass *ground = work->Ground;
			const Int left = (tile % ground->m_numVBTilesX)*VERTEX_BUFFER_TILE_LENGTH, top = (tile / ground->m_numVBTilesX)*VERTEX_BUFFER_TILE_LENGTH;
			const Int right = left + VERTEX_BUFFER_TILE_LENGTH < work->X1 ? left + VERTEX_BUFFER_TILE_LENGTH : work->X1;
			const Int bottom = top + VERTEX_BUFFER_TILE_LENGTH < work->Y1 ? top + VERTEX_BUFFER_TILE_LENGTH : work->Y1;
			if (left < right && top < bottom)
				ground->updateVB(ground->m_vertexBufferTiles[tile], ground->m_vertexBufferBackup[tile], left, top, right, bottom, left, top, work->Map, NULL);
		};
		pMap->getGroundPictureTexture();		// read from the disk when it is first asked for: here, not by a helper
		s_groundFill = FILL_MEMORY;
		JobSystem::parallel_for(tiles, 4, fillTile, &job);
		s_groundFill = FILL_CARD;
		for (Int tile = 0; tile < tiles; ++tile)
			fillTile(tile, &job);
		s_groundFill = FILL_BOTH;
		return 0;
	}

	Int i,j;
	DX8VertexBufferClass	**pVB;
	Int originX,originY;
	//step through each vertex buffer that needs updating
	for (j=0; j<m_numVBTilesY; j++)
	{
		originY=j*VERTEX_BUFFER_TILE_LENGTH;	//location of this VB on the large full-size heightmap
		Int yMin, yMax;
		yMin = originY;
		if (y0>yMin) yMin = y0;
		yMax = originY+VERTEX_BUFFER_TILE_LENGTH;
		if (y1<yMax) yMax = y1;
		if (yMin >= yMax) {
			continue;
		}
		for (i=0; i<m_numVBTilesX; i++)
		{	
			originX=i*VERTEX_BUFFER_TILE_LENGTH;	//location of this VB on the large full-size heightmap
			Int xMin, xMax;
			xMin = originX;
			if (xMin<x0) xMin = x0;
			xMax = originX+VERTEX_BUFFER_TILE_LENGTH;
			if (xMax>x1) xMax = x1;
			if (xMin >= xMax) {
				continue;
			}
			pVB=m_vertexBufferTiles+j*m_numVBTilesX+i;	//point to correct row/column of vertex buffers 
			char **pData = m_vertexBufferBackup+j*m_numVBTilesX+i;
			updateVB(*pVB, *pData, xMin, yMin, xMax, yMax, originX, originY, pMap, pLightsIterator);
		}
	}

	return 0;
}


//-----------------------------------------------------------------------------
//         Public Functions                                                
//-----------------------------------------------------------------------------

//=============================================================================
// HeightMapRenderObjClass::~HeightMapRenderObjClass
//=============================================================================
/** Destructor. Releases w3d assets. */
//=============================================================================
HeightMapRenderObjClass::~HeightMapRenderObjClass(void)
{
	W3DReachOverlay_Release();
	freeMapResources();
	if (m_extraBlendTilePositions) {
		delete [] m_extraBlendTilePositions;
		m_extraBlendTilePositions = NULL;
	}
}

//=============================================================================
// HeightMapRenderObjClass::HeightMapRenderObjClass
//=============================================================================
/** Constructor. Mostly nulls out the member variables. */
//=============================================================================
HeightMapRenderObjClass::HeightMapRenderObjClass(void):
m_extraBlendTilePositions(NULL),
m_numExtraBlendTiles(0),
m_numVisibleExtraBlendTiles(0),
m_extraBlendTilePositionsSize(0),
m_extraBlendVB(NULL),
m_extraBlendIB(NULL),
m_extraBlendCapacity(0),
m_extraBlendMap(NULL),
m_extraBlendVertexCount(0),
m_extraBlendIndexCount(0),
m_vertexBufferTiles(NULL),
m_vertexBufferBackup(NULL),
m_originX(0),
m_originY(0),
m_indexBuffer(NULL),
m_numVBTilesX(0),
m_numVBTilesY(0),
m_numVertexBufferTiles(0),
m_numBlockColumnsInLastVB(0),
m_numBlockRowsInLastVB(0),
m_lastRelightValid(false),
m_relitRowCount(0),
m_lodVertexBuffers(NULL),
m_lodPixelsPerUnit(0.0f)
{
	for (Int level = 0; level < TERRAIN_LOD_LEVELS; level++) {
		m_lodIndexBuffers[level] = NULL;
		m_lodIndexCount[level] = 0;
	}
	for (Int level = 0; level <= TERRAIN_LOD_LEVELS; level++)
		m_lodTilesDrawn[level] = 0;
	m_lodEye.Set(0.0f, 0.0f, 0.0f);
	TheHeightMap = this;
}


//=============================================================================
// HeightMapRenderObjClass::adjustTerrainLOD
//=============================================================================
/** Adjust the terrain Level Of Detail.  If adj > 0 , increases LOD 1 step, if 
adj < 0 decreases it one step, if adj==0, then just sets up for the current LOD */
//=============================================================================
void HeightMapRenderObjClass::adjustTerrainLOD(Int adj) 
{
	BaseHeightMapRenderObjClass::adjustTerrainLOD(adj);

	return;

#if 0
	if (adj>0 && TheGlobalData->m_terrainLOD<TERRAIN_LOD_MAX) TheWritableGlobalData->m_terrainLOD=(TerrainLOD)(TheGlobalData->m_terrainLOD+1);
	if (adj<0 && TheGlobalData->m_terrainLOD>TERRAIN_LOD_MIN) TheWritableGlobalData->m_terrainLOD=(TerrainLOD)(TheGlobalData->m_terrainLOD-1);

	switch (TheGlobalData->m_terrainLOD) {
		case	TERRAIN_LOD_MIN: TheWritableGlobalData->m_useCloudMap = false;
									TheWritableGlobalData->m_useLightMap = false ;
									TheWritableGlobalData->m_stretchTerrain = false;
									TheWritableGlobalData->m_useHalfHeightMap = true;
									break;
		case TERRAIN_LOD_HALF_CLOUDS: TheWritableGlobalData->m_useCloudMap = true;
									TheWritableGlobalData->m_useLightMap = true;
									TheWritableGlobalData->m_stretchTerrain = false;
									TheWritableGlobalData->m_useHalfHeightMap = true;
									break;
		case TERRAIN_LOD_STRETCH_NO_CLOUDS: TheWritableGlobalData->m_useCloudMap = false;
									TheWritableGlobalData->m_useLightMap = false;
									TheWritableGlobalData->m_stretchTerrain = true;
									TheWritableGlobalData->m_useHalfHeightMap = false;
									break;
		case TERRAIN_LOD_STRETCH_CLOUDS: TheWritableGlobalData->m_useCloudMap = true;
									TheWritableGlobalData->m_useLightMap = true;
									TheWritableGlobalData->m_stretchTerrain = true;
									TheWritableGlobalData->m_useHalfHeightMap = false;
									break;
		case TERRAIN_LOD_NO_CLOUDS: TheWritableGlobalData->m_useCloudMap = false;
									TheWritableGlobalData->m_useLightMap = false;
									TheWritableGlobalData->m_stretchTerrain = false;
									TheWritableGlobalData->m_useHalfHeightMap = false;
									break;
		default:
		case TERRAIN_LOD_NO_WATER: TheWritableGlobalData->m_useCloudMap = true;
									TheWritableGlobalData->m_useLightMap = true;
									TheWritableGlobalData->m_stretchTerrain = false;
									TheWritableGlobalData->m_useHalfHeightMap = false;
									break;
		case TERRAIN_LOD_MAX: TheWritableGlobalData->m_useCloudMap = true;
									TheWritableGlobalData->m_useLightMap = true;
									TheWritableGlobalData->m_stretchTerrain = false;
									TheWritableGlobalData->m_useHalfHeightMap = false;
									break;
	}
	if (m_map==NULL) return;
	m_map->setDrawOrg(m_map->getDrawOrgX(), m_map->getDrawOrgX());
	if (m_shroud)
		m_shroud->reset();	//need reset here since initHeightData will load new shroud.
	this->initHeightData(m_map->getDrawWidth(), 
											m_map->getDrawHeight(), m_map, NULL);
	staticLightingChanged();
	if (TheTacticalView) {
		TheTacticalView->setAngle(TheTacticalView->getAngle() + 1);
		TheTacticalView->setAngle(TheTacticalView->getAngle() - 1);
	}
#endif 
}

//=============================================================================
// HeightMapRenderObjClass::ReleaseResources
//=============================================================================
/** Releases all w3d assets, to prepare for Reset device call. */
//=============================================================================
void HeightMapRenderObjClass::ReleaseResources(void)
{
	W3DReachOverlay_Release();
	BaseHeightMapRenderObjClass::ReleaseResources();
}

//=============================================================================
// HeightMapRenderObjClass::ReAcquireResources
//=============================================================================
/** Reallocates all W3D assets after a reset.. */
//=============================================================================
void HeightMapRenderObjClass::ReAcquireResources(void)
{
	BaseHeightMapRenderObjClass::ReAcquireResources();
}

//=============================================================================
// HeightMapRenderObjClass::reset
//=============================================================================
/** Updates the macro noise/lightmap texture (pass 3) */
//=============================================================================
void HeightMapRenderObjClass::reset(void)
{
	BaseHeightMapRenderObjClass::reset();
}

//=============================================================================
// HeightMapRenderObjClass::oversizeTerrain
//=============================================================================
/** Sets the terrain oversize amount. */
//=============================================================================
void HeightMapRenderObjClass::oversizeTerrain(Int tilesToOversize)
{
	// Nothing left to widen: WorldHeightMap now draws the whole map on every map, so the 129x129
	// window this used to push out to 129+32n no longer exists.  Running the old arithmetic
	// anyway set the draw size to 161..257 vertices, which on any map bigger than that took
	// terrain away from the script that asked for more of it.
}




//=============================================================================
// HeightMapRenderObjClass::initHeightData
//=============================================================================
/** Allocate a heightmap of x by y vertices and fill with initial height values.
Also allocates all rendering resources such as vertex buffers, index buffers, 
shaders, and materials.*/
//=============================================================================
Int HeightMapRenderObjClass::initHeightData(Int x, Int y, WorldHeightMap *pMap, RefRenderObjListIterator *pLightsIterator, Bool updateExtraPassTiles)
{	
	BaseHeightMapRenderObjClass::initHeightData(x, y, pMap, pLightsIterator, updateExtraPassTiles);
	Int i,j;
//	Int	vertsPerRow=x*2-2;
//	Int	vertsPerColumn=y*2-2;

	HeightSampleType *data = NULL;
	if (pMap) {
		data = pMap->getDataPtr();
	}

	if (updateExtraPassTiles)
	{
		m_numExtraBlendTiles = 0;
		//Do some preprocessing on map to extract useful data
		if (pMap)
		{
			Int m_mapDX=pMap->getXExtent();
			Int m_mapDY=pMap->getYExtent();
			if (!m_extraBlendTilePositions)
			{	//Need to allocate memory
				m_extraBlendTilePositions = NEW Int[DEFAULT_MAX_MAP_EXTRABLEND_TILES];
				m_extraBlendTilePositionsSize = DEFAULT_MAX_MAP_EXTRABLEND_TILES;
			}
			
			//Find list of all extra blend tiles used on map.  These are tiles with 3 materials/textures
			//over the same tile and require an extra render pass.
			for (j=0; j<(m_mapDY-1); j++)
				for (i=0; i<(m_mapDX-1); i++)
				{
					Real U[4],V[4];
					UnsignedByte alpha[4];
					Bool flipState,cliffState;
					if (pMap->getExtraAlphaUVData(i,j,U,V,alpha,&flipState, &cliffState))
					{	if (m_numExtraBlendTiles >= m_extraBlendTilePositionsSize)
						{	//no more room to store extra blend tiles so enlarge the buffer.
							Int *tempPositions=NEW Int[m_extraBlendTilePositionsSize+512];
							memcpy(tempPositions, m_extraBlendTilePositions, m_extraBlendTilePositionsSize*sizeof(Int));
							delete [] m_extraBlendTilePositions;
							//enlarge by more tiles to reduce memory trashing
							m_extraBlendTilePositions = tempPositions;
							m_extraBlendTilePositionsSize += 512;
						}
						//Pack x and y position into single integer since maps are limited in size
						m_extraBlendTilePositions[m_numExtraBlendTiles]=i | (j <<16);
						m_numExtraBlendTiles++;
					}
				}
		}
	}

	m_originX = 0;
	m_originY = 0;
	m_needFullUpdate = true;

	// If the size changed, we need to allocate.
	Bool needToAllocate = (x != m_x || y != m_y);
	// If the textures aren't allocated (usually because of a hardware reset) need to allocate.
	if (m_stageOneTexture == NULL) {
		needToAllocate = true;
	}
	if (data && needToAllocate)
	{	//requested heightmap different from old one.
		freeIndexVertexBuffers();
		//Create static index buffers.  These will index the vertex buffers holding the map.
		// (G367) for so many tiles side by side: the first tile's, then the next one's
		const Int tileIndices = VERTEX_BUFFER_TILE_LENGTH*VERTEX_BUFFER_TILE_LENGTH*2*3;
		static_assert(tileIndices*TILES_A_RUN <= 65535, "a run's triangles and corners in 16 bits");
		m_indexBuffer=NEW_REF(DX8IndexBufferClass,(tileIndices*TILES_A_RUN));

		// Fill up the IB
		DX8IndexBufferClass::WriteLockClass lockIdxBuffer(m_indexBuffer);
		UnsignedShort *ib=lockIdxBuffer.Get_Index_Array();

		// a failed lock leaves nothing to write the indices into
		for (j=0; ib != NULL && j<(VERTEX_BUFFER_TILE_LENGTH*VERTEX_BUFFER_TILE_LENGTH*4); j+=VERTEX_BUFFER_TILE_LENGTH*4)
		{
			for (i=j; i<(j+VERTEX_BUFFER_TILE_LENGTH*4); i+=4)	//4 vertices per 2x2 block
			{
				ib[0]=i;
				ib[1]=i+2;
				ib[2]=i+3;

				ib[3]=i;
				ib[4]=i+1;
				ib[5]=i+2;

				ib+=6;	//skip the 6 indices we just filled
			}
		}
		layRunIndices(lockIdxBuffer.Get_Index_Array(), tileIndices, VERTEX_BUFFER_TILE_LENGTH*2*VERTEX_BUFFER_TILE_LENGTH*2, TILES_A_RUN);

		//Get number of vertex buffers needed to hold current map
		//First round dimensions to next multiple of VERTEX_BUFFER_TILE_LENGTH since that's our
		//blocksize
		m_numVBTilesX=1;
		for (i=VERTEX_BUFFER_TILE_LENGTH+1; i<x;)
		{	i+=VERTEX_BUFFER_TILE_LENGTH;
			m_numVBTilesX++;
		}
		m_numVBTilesY=1;
		for (j=VERTEX_BUFFER_TILE_LENGTH+1; j<y;)
		{	j+=VERTEX_BUFFER_TILE_LENGTH;
			m_numVBTilesY++;
		}

		m_numBlockColumnsInLastVB=(x-1)%VERTEX_BUFFER_TILE_LENGTH;	//right border within last VB
		m_numBlockRowsInLastVB=(y-1)%VERTEX_BUFFER_TILE_LENGTH;	//bottom border within last VB

		m_numVertexBufferTiles=m_numVBTilesX*m_numVBTilesY;
		m_x=x;
		m_y=y;
		m_vertexBufferTiles = NEW DX8VertexBufferClass*[m_numVertexBufferTiles];
		m_vertexBufferBackup = NEW char *[m_numVertexBufferTiles];

		Int numVertex = VERTEX_BUFFER_TILE_LENGTH*2*VERTEX_BUFFER_TILE_LENGTH*2;

		for (i=0; i<m_numVertexBufferTiles; i++) {
			roomForRun(i, m_numVBTilesX, numVertex, TILES_A_RUN);		// (G367)
#ifdef USE_NORMALS	 
			m_vertexBufferTiles[i]=NEW_REF(DX8VertexBufferClass,(DX8_FVF_XYZNUV2,numVertex,DX8VertexBufferClass::USAGE_DEFAULT));
#else
			m_vertexBufferTiles[i]=NEW_REF(DX8VertexBufferClass,(DX8_VERTEX_FORMAT,numVertex,DX8VertexBufferClass::USAGE_DEFAULT));
#endif
			m_vertexBufferBackup[i] = NEW char[numVertex*sizeof(VERTEX_FORMAT)];
		} 
		Direct3D11_Twin_Room(0);

		// (G92e) the shared corners, on a map with its own ground picture (the picture is laid by place, so a coarse
		// quad shows what the full ones show; a tiled map's cells each hold their own piece of the tile texture)
		if (pMap->getGroundPictureTexture() != NULL) {
			for (Int level = 0; level < TERRAIN_LOD_LEVELS; level++) {
				std::vector<UnsignedShort> lodIndices;
				lodLevelTriangles(2 << level, lodIndices);
				m_lodIndexCount[level] = (Int)lodIndices.size();
				static_assert(TERRAIN_LOD_GRID*TERRAIN_LOD_GRID*LOD_TILES_A_RUN <= 65535, "a run's corners in 16 bits");
				m_lodTilesARun[level] = max(1, min((Int)LOD_TILES_A_RUN, 65535/m_lodIndexCount[level]));		// (G419)
				m_lodIndexBuffers[level] = NEW_REF(DX8IndexBufferClass, (m_lodIndexCount[level]*m_lodTilesARun[level]));
				DX8IndexBufferClass::WriteLockClass lockLodIndices(m_lodIndexBuffers[level]);
				UnsignedShort *lodIb = lockLodIndices.Get_Index_Array();
				if (lodIb != NULL)
					memcpy(lodIb, &lodIndices[0], lodIndices.size()*sizeof(UnsignedShort));
				layRunIndices(lodIb, m_lodIndexCount[level], TERRAIN_LOD_GRID*TERRAIN_LOD_GRID, m_lodTilesARun[level]);
			}
			m_lodVertexBuffers = NEW DX8VertexBufferClass*[m_numVertexBufferTiles];
			for (i=0; i<m_numVertexBufferTiles; i++) {
				roomForRun(i, m_numVBTilesX, TERRAIN_LOD_GRID*TERRAIN_LOD_GRID, LOD_TILES_A_RUN);		// (G367)
				m_lodVertexBuffers[i] = NEW_REF(DX8VertexBufferClass,(DX8_VERTEX_FORMAT,TERRAIN_LOD_GRID*TERRAIN_LOD_GRID,DX8VertexBufferClass::USAGE_DEFAULT));
			}
			Direct3D11_Twin_Room(0);
		}

		//go with a preset material for now.
	}

	// Every tile is written below: the boxes start again from nothing.
	{
		TileBounds none;
		none.lo.Set(0.0f, 0.0f, 0.0f);
		none.hi.Set(0.0f, 0.0f, 0.0f);
		none.written = false;
		m_tileBounds.assign(m_numVertexBufferTiles, none);
		m_tileFog.clear();		// (G419)
		m_squaresKnown = FALSE;
	}
	m_tileWrittenX.assign(m_numVertexBufferTiles, 0);	// (G92e) and how much of each tile is ground
	m_tileWrittenY.assign(m_numVertexBufferTiles, 0);
	updateBlock(0,0,x-1,y-1,pMap,pLightsIterator);

	return 0;
}


/* (G254) Which of a tile's 32 cells a light's range from low to high reaches, a bit each: cell c when low <= coords[c]+1 and
	 high >= coords[c].  The cells of a tile follow one another except where the drawn ground's rectangle wraps round, once at most;
	 so each stretch is asked for its ends alone when the light covers none of it, which is nearly always: every light was asked at
	 every cell of every column and row, two hundred thousand comparisons a picture late in a big match. */
static inline UnsignedInt coveredCells(const Int *coords, Real low, Real high)
{
	UnsignedInt bits = 0;
	Int c = 0;
	while (c < VERTEX_BUFFER_TILE_LENGTH)
	{
		// the stretch from c on that counts up by one: the whole tile, or up to the wrap
		Int end = VERTEX_BUFFER_TILE_LENGTH;
		if (coords[VERTEX_BUFFER_TILE_LENGTH-1]-coords[c] != VERTEX_BUFFER_TILE_LENGTH-1-c)
			for (end = c+1; end < VERTEX_BUFFER_TILE_LENGTH && coords[end] == coords[end-1]+1; end++) {}
		if (low <= coords[end-1]+1 && high >= coords[c])
			for (Int at = c; at < end; at++)
			{
				if (HALF_RES_MESH && (at&1)) continue;
				if (low <= coords[at]+1 && high >= coords[at]) bits |= 1u<<at;
			}
		c = end;
	}
	return bits;
}

//=============================================================================
// HeightMapRenderObjClass::On_Frame_Update
//=============================================================================
/** Updates the diffuse color values in the vertices as affected by the dynamic lights.*/
//=============================================================================
void HeightMapRenderObjClass::On_Frame_Update(void)
{	
	BaseHeightMapRenderObjClass::On_Frame_Update();
	Int i,j,k;
	DX8VertexBufferClass	**pVB;
	Int originX,originY;
	if (Scene==NULL) return;
	RTS3DScene *pMyScene = (RTS3DScene *)Scene;


	RefRenderObjListIterator pDynamicLightsIterator(pMyScene->getDynamicLights());
	if (m_map == NULL) {
		return;
	}

#ifdef DO_UNIT_TIMINGS  		  
#pragma MESSAGE("*** WARNING *** DOING DO_UNIT_TIMINGS!!!!")
	return;
#endif

#ifdef EXTENDED_STATS
	if (DX8Wrapper::stats.m_disableTerrain) {
		return;
	}
#endif

	Int numDynaLights=0;
	W3DDynamicLight *enabledLights[MAX_ENABLED_DYNAMIC_LIGHTS];

	// A light's min/max come from its world position over MAP_XY_FACTOR, which is the map's
	// non-playable border already subtracted.  This rectangle used to be built without doing the
	// same, so it sat a whole border away from the lights it was testing: a light within that
	// distance of the low edge was dropped and never lit anything, and one that far past the high
	// edge was processed for nothing.  The per-tile tests further down (getYWithOrigin(...) -
	// getBorderSizeInline()) always had it right, which is what the two disagreed about.
	const Int xCoordMin = m_map->getDrawOrgX() - m_map->getBorderSizeInline();
	const Int yCoordMin = m_map->getDrawOrgY() - m_map->getBorderSizeInline();
	const Int xCoordMax = xCoordMin + m_map->getDrawWidth();
	const Int yCoordMax = yCoordMin + m_map->getDrawHeight();

	// On the Direct3D 11 frame every pixel of the ground takes these lights itself
	// (BLAST_LIGHT_SAMPLING, RTS3DScene's handBlastLights); relit here as well it took them twice, in
	// ten-unit steps.  A light lit into the tiles at the moment that turns on stays there until the
	// tiles are next rebuilt; it only turns on with the shadow map, at the match's first frame or
	// from the options.
	const Bool lightsPerPixel = Direct3D11_Lights_Per_Pixel();

	for (pDynamicLightsIterator.First(); !pDynamicLightsIterator.Is_Done(); pDynamicLightsIterator.Next())
	{
		W3DDynamicLight *pLight = (W3DDynamicLight*)pDynamicLightsIterator.Peek_Obj();
		pLight->m_processMe = false;
		if (lightsPerPixel) {
			pLight->m_priorEnable = false;
			continue;
		}
		if (pLight->m_enabled || pLight->m_priorEnable) {
			Real range = pLight->Get_Attenuation_Range();
			if (pLight->m_priorEnable) {
				pLight->m_prevMinX = pLight->m_minX;
				pLight->m_prevMinY = pLight->m_minY;
				pLight->m_prevMaxX = pLight->m_maxX;
				pLight->m_prevMaxY = pLight->m_maxY;
			} 
			Vector3	pos = pLight->Get_Position();
			pLight->m_minX = (pos.X-range)/MAP_XY_FACTOR;
			pLight->m_maxX = (pos.X+range)/MAP_XY_FACTOR+1.0f;
			pLight->m_minY = (pos.Y-range)/MAP_XY_FACTOR;
			pLight->m_maxY = (pos.Y+range)/MAP_XY_FACTOR+1.0f;
			if (!pLight->m_priorEnable) {
				pLight->m_prevMinX = pLight->m_minX;
				pLight->m_prevMinY = pLight->m_minY;
				pLight->m_prevMaxX = pLight->m_maxX;
				pLight->m_prevMaxY = pLight->m_maxY;
			} 

			if (pLight->m_minX < xCoordMax && 
					pLight->m_minY < yCoordMax &&
					pLight->m_maxX > xCoordMin && 
					pLight->m_maxY > yCoordMin) {
				pLight->m_processMe = TRUE;
			} else if (pLight->m_prevMinX < xCoordMax && 
					pLight->m_prevMinY < yCoordMax &&
					pLight->m_prevMaxX > xCoordMin && 
					pLight->m_prevMaxY > yCoordMin) {
				pLight->m_processMe = TRUE;
			} else {
				pLight->m_processMe = false;
			}
			if (pLight->m_processMe) {
				enabledLights[numDynaLights] = pLight;
				numDynaLights++;
				if (numDynaLights == MAX_ENABLED_DYNAMIC_LIGHTS) {
					break;
				}
			}
		}
		pLight->m_priorEnable = pLight->m_enabled;
	}
	if (numDynaLights > 0) {
		DynamicLightPass pass;
		memset((void *)&pass, 0, sizeof(pass));
		pass.map = m_map;
		pass.drawOrgX = m_map->getDrawOrgX();
		pass.drawOrgY = m_map->getDrawOrgY();
		pass.originX = m_originX;
		pass.originY = m_originY;
		pass.numLights = numDynaLights;
		for (k=0; k<numDynaLights; k++) {
			W3DDynamicLight *pLight = enabledLights[k];
			DynamicLightInputs &in = pass.lights[k];
			in.type = pLight->Get_Type();
			in.enabled = pLight->isEnabled();
			in.position = pLight->Get_Position();
			pLight->Get_Spot_Direction(in.spotDirection);
			pLight->Get_Diffuse(&in.diffuse);
			pLight->Get_Ambient(&in.ambient);
			pLight->Get_Far_Attenuation_Range(in.midRange, in.range);
			in.bounds[0] = pLight->m_minX;		in.bounds[1] = pLight->m_minY;
			in.bounds[2] = pLight->m_maxX;		in.bounds[3] = pLight->m_maxY;
			in.bounds[4] = pLight->m_prevMinX;	in.bounds[5] = pLight->m_prevMinY;
			in.bounds[6] = pLight->m_prevMaxX;	in.bounds[7] = pLight->m_prevMaxY;
		}
		// Same inputs as the last relight and no vertex buffer rewritten since: the tiles already
		// hold what this pass would write.  Ground that moved and is waiting for its rebuild, or a
		// full rebuild pending, changes the normals first, so those passes relight as before.
		if (m_lastRelightValid && m_numDirtyRegions == 0 && !m_needFullUpdate &&	// (G86d) no rectangle waiting
				memcmp(&pass, &m_lastRelight, sizeof(pass)) == 0) {
			return;
		}
		memcpy((void *)&m_lastRelight, &pass, sizeof(pass));
		m_lastRelightValid = true;

		/* (G199) The columns and the rows each light covers, once for each place across and each place down.  Every tile worked its own
			 out, 64 of them against every light twice over, and nearly every tile was asked: a light somewhere in its column of tiles and
			 another in its row are enough.  Late in a big match that was a millisecond of the picture, with no light on most of them. */
		m_lightCols.resize(m_numVBTilesX);
		for (i=0; i<m_numVBTilesX; i++)
		{
			LightBits &bits = m_lightCols[i];
			memset(&bits, 0, sizeof(bits));
			Int coords[VERTEX_BUFFER_TILE_LENGTH];
			for (Int c=0; c<VERTEX_BUFFER_TILE_LENGTH; c++)
				coords[c] = getXWithOrigin(i*VERTEX_BUFFER_TILE_LENGTH+c)+m_map->getDrawOrgX()-m_map->getBorderSizeInline();
			for (k=0; k<numDynaLights; k++) {
				bits.now[k] = coveredCells(coords, enabledLights[k]->m_minX, enabledLights[k]->m_maxX);
				bits.prev[k] = coveredCells(coords, enabledLights[k]->m_prevMinX, enabledLights[k]->m_prevMaxX);
			}
		}
		m_lightRows.resize(m_numVBTilesY);
		for (j=0; j<m_numVBTilesY; j++)
		{
			LightBits &bits = m_lightRows[j];
			memset(&bits, 0, sizeof(bits));
			Int coords[VERTEX_BUFFER_TILE_LENGTH];
			for (Int c=0; c<VERTEX_BUFFER_TILE_LENGTH; c++)
				coords[c] = getYWithOrigin(j*VERTEX_BUFFER_TILE_LENGTH+c)+m_map->getDrawOrgY()-m_map->getBorderSizeInline();
			for (k=0; k<numDynaLights; k++) {
				bits.now[k] = coveredCells(coords, enabledLights[k]->m_minY, enabledLights[k]->m_maxY);
				bits.prev[k] = coveredCells(coords, enabledLights[k]->m_prevMinY, enabledLights[k]->m_prevMaxY);
			}
		}

		//step through each vertex buffer that needs updating
		for (j=0; j<m_numVBTilesY; j++)
		{
			originY=j*VERTEX_BUFFER_TILE_LENGTH;	//location of this VB on the large full-size heightmap
			Int yMin, yMax;
			yMin = originY;
			yMax = originY+VERTEX_BUFFER_TILE_LENGTH;
			Bool intersect = false;
			Int yCoordMin = getYWithOrigin(yMin)+m_map->getDrawOrgY()-m_map->getBorderSizeInline();
			Int yCoordMax = getYWithOrigin(yMax-1)+m_map->getDrawOrgY()+1-m_map->getBorderSizeInline();
			if (yCoordMax>yCoordMin) {
				// no wrap occurred.
				for (k=0; k<numDynaLights; k++) {
					if (enabledLights[k]->m_minY < yCoordMax && 
						enabledLights[k]->m_maxY > yCoordMin) {
						intersect = true;
						break;
					}
					if (enabledLights[k]->m_prevMinY < yCoordMax && 
						enabledLights[k]->m_prevMaxY > yCoordMin) {
						intersect = true;
						break;
					}
				}
			} else {
				// wrap occurred, so we are outside of this range.
				int tmp=yCoordMin;
				yCoordMin = yCoordMax;
				yCoordMax = tmp;
				for (k=0; k<numDynaLights; k++) {
					if (enabledLights[k]->m_minY <=  yCoordMin || 
						enabledLights[k]->m_maxY >= yCoordMax) {
						intersect = true;
						break;
					}
					if (enabledLights[k]->m_prevMinY <=  yCoordMin || 
						enabledLights[k]->m_prevMaxY >= yCoordMax) {
						intersect = true;
						break;
					}
				}
			}
			if (!intersect) {
				continue;
			}

			for (i=0; i<m_numVBTilesX; i++)
			{	
				originX=i*VERTEX_BUFFER_TILE_LENGTH;	//location of this VB on the large full-size heightmap
				Int xMin, xMax;
				xMin = originX;
				xMax = originX+VERTEX_BUFFER_TILE_LENGTH;

				Bool intersect = false;
				Int xCoordMin = getXWithOrigin(xMin)+m_map->getDrawOrgX()-m_map->getBorderSizeInline();
				Int xCoordMax = getXWithOrigin(xMax-1)+m_map->getDrawOrgX()+1-m_map->getBorderSizeInline();
				if (xCoordMax>xCoordMin) {
					// no wrap occurred.
					for (k=0; k<numDynaLights; k++) {
						if (enabledLights[k]->m_minX < xCoordMax && 
							enabledLights[k]->m_maxX > xCoordMin) {
							intersect = true;
							break;
						}
						if (enabledLights[k]->m_prevMinX < xCoordMax && 
							enabledLights[k]->m_prevMaxX > xCoordMin) {
							intersect = true;
							break;
						}
					}
				} else {
					// wrap occurred, so we are outside of this range.
					int tmp=xCoordMin;
					xCoordMin = xCoordMax;
					xCoordMax = tmp;
					for (k=0; k<numDynaLights; k++) {
						if (enabledLights[k]->m_minX <=  xCoordMin || 
							enabledLights[k]->m_maxX >= xCoordMax) {
							intersect = true;
							break;
						}
						if (enabledLights[k]->m_prevMinX <=  xCoordMin ||
							enabledLights[k]->m_prevMaxX >= xCoordMax) {
							intersect = true;
							break;
						}
					}
				}
				if (!intersect) {
					continue;
				}
				pVB=m_vertexBufferTiles+j*m_numVBTilesX+i;	//point to correct row/column of vertex buffers 
				char **pData = m_vertexBufferBackup+j*m_numVBTilesX+i;
				updateVBForLight(*pVB, *pData, xMin, yMin, xMax, yMax, originX,originY, m_lightCols[i], m_lightRows[j], numDynaLights);
			}
		}
		lightRelitTiles();		// (G193)
	}
}

//=============================================================================
// HeightMapRenderObjClass::staticLightingChanged
//=============================================================================
/** Notification that all lighting needs to be recalculated. */
//=============================================================================
void HeightMapRenderObjClass::staticLightingChanged( void )
{
	BaseHeightMapRenderObjClass::staticLightingChanged();
}

#define CENTER_LIMIT 2
#define BIG_JUMP 16
#define WIDE_STEP 32

static Int visMinX, visMinY, visMaxX, visMaxY;
static Bool check(const FrustumClass & frustum, WorldHeightMap *pMap, Int x, Int y) 
{
	if (x<0 || y<0) return(false);
	if (x>= pMap->getXExtent() || y>= pMap->getYExtent()) return(false);
	if (x >= visMinX && y >= visMinY && x <=visMaxX && y <= visMaxY) {
		return(true);
	}
	Int height = pMap->getHeight(x, y);
	Vector3 loc((x-pMap->getBorderSizeInline())*MAP_XY_FACTOR, (y-pMap->getBorderSizeInline())*MAP_XY_FACTOR, height*MAP_HEIGHT_SCALE);
	if (CollisionMath::Overlap_Test(frustum,loc) == CollisionMath::INSIDE) {
		if (x<visMinX) visMinX=x;
		if (x>visMaxX) visMaxX=x;
		if (y<visMinY) visMinY=y;
		if (y>visMaxY) visMaxY=y;
		return(true);
	}
	return(false);
}

static void calcVis(const FrustumClass & frustum, WorldHeightMap *pMap, Int minX, Int minY, Int maxX, Int maxY, Int limit)
{
	if (maxX-minX<2) return;
	if (maxY-minY<2) return;
	if (minX >=visMinX && minY >= visMinY && maxX <=visMaxX && maxY <= visMaxY) {
		return;
	}
	Int midX = (minX+maxX)/2;
	Int midY = (minY+maxY)/2;
	Bool recurse1 = maxX-minX>=limit;
	Bool recurse2 = recurse1;
	Bool recurse3 = recurse1;
	Bool recurse4 = recurse1;	 
	/* boxes are:

			1     2


			3			4 */

	if (check(frustum, pMap, midX, maxY)) {
		recurse1=true;
		recurse2=true;
	}
	if (check(frustum, pMap, midX, minY)) {
		recurse3=true;
		recurse4=true;
	}
	if (check(frustum, pMap, midX, midY)) {
		recurse1=true;
		recurse2=true;
		recurse3=true;
		recurse4=true;
	}
	if (check(frustum, pMap, minX, midY)) {
		recurse1=true;
		recurse3=true;
	}
	if (check(frustum, pMap, maxX, midY)) {
		recurse2=true;
		recurse4=true;
	}
	if (recurse1) {
		calcVis(frustum, pMap, minX, midY, midX, maxY, limit);
	}
	if (recurse2) {
		calcVis(frustum, pMap, midX, midY, maxX, maxY, limit);
	}
	if (recurse3) {
		calcVis(frustum, pMap, minX, minY, midX, midY, limit);
	}
	if (recurse4) {
		calcVis(frustum, pMap, midX, minY, maxX, midY, limit);
	}
}





//=============================================================================
// HeightMapRenderObjClass::updateCenter
//=============================================================================
/** Updates the positioning of the drawn portion of the height map in the 
heightmap.  As the view slides around, this determines what is the actually
rendered portion of the terrain.  Only a 96x96 section is rendered at any time, 
even though maps can be up to 1024x1024.  This function determines which subset
is rendered. */
//=============================================================================
void HeightMapRenderObjClass::updateCenter(CameraClass *camera , RefRenderObjListIterator *pLightsIterator)
{
	if (m_map==NULL) {
		return;
	}
	if (m_updating) {
		return;
	}
	if (m_vertexBufferTiles ==NULL)
		return;		//did not initialize resources yet.

	BaseHeightMapRenderObjClass::updateCenter(camera, pLightsIterator);

	m_updating = true;
	if (m_needFullUpdate)
  {
		m_needFullUpdate = false;
		/* Rebuilding and re-lighting every rendered vertex of the terrain.  This is tens of
			 milliseconds - a visible stutter - and something as small as one grid cell being lowered
			 by a building foundation asks for it (W3DTerrainVisual::setRawMapHeight).  Logged with
			 its cost so a stutter report can be tied to it instead of guessed at. */
		const UnsignedInt fullUpdateStart = Clock_Milliseconds();
		updateBlock(0, 0, m_x-1, m_y-1, m_map, pLightsIterator);
		DEBUG_LOG(("TERRAIN FULL UPDATE: %d ms at frame %d\n",
							 (Int)(Clock_Milliseconds() - fullUpdateStart),
							 TheGameLogic ? TheGameLogic->getFrame() : 0));
		m_updating = false;
		return;
	}

	if (m_x >= m_map->getXExtent() && m_y >= m_map->getYExtent()) 
  {
		m_updating = false;
		return; // no need to center. 
	}

	Int cellOffset = 1;
	if (HALF_RES_MESH) {
		cellOffset = 2;
	}
	// determine the ray corresponding to the camera and distance to projection plane
	Matrix3D camera_matrix = camera->Get_Transform();
	
	Vector3 camera_location  = camera->Get_Position();

	Vector3 rayLocation;
	Vector3 rayDirection;
	Vector3 rayDirectionPt;
	// the projected ray has the same origin as the camera
	rayLocation = camera_location; 
	// determine the location of the screen coordinate in camera-model space
	const ViewportClass &viewport = camera->Get_Viewport();
	Int i, j, minHt;

	Real intersectionZ;
	minHt = m_map->getMaxHeightValue();
	// row major: getDisplayHeight indexes x + width*y, so y belongs on the outside.  The answer is
	// a minimum and does not care about the order; the cache does.
	for (j=0; j<m_y; j++) {
		for (i=0; i<m_x; i++) {
			Int cur = m_map->getDisplayHeight(i,j);	// Int: tall maps
			if (cur<minHt) minHt = cur;
		}
	}
	intersectionZ = (float)minHt;
//	float aspect = camera->Get_Aspect_Ratio();

	Vector2 min,max;
	camera->Get_View_Plane(min,max);
	float xscale = (max.X - min.X);
	float yscale = (max.Y - min.Y);

	float zmod = -1.0; // Scene->vpd; // Note: view plane distance is now always 1.0 from the camera
	float minX = 200000;
	float maxX = -minX;
	float minY = 200000;
	float maxY = -minY;
	for (i=0; i<2; i++) {
		for (j=0; j<2; j++) {
			float xmod = (-i + 0.5 + viewport.Min.X) * zmod * xscale;// / aspect;
			float ymod = (j - 0.5 - viewport.Min.Y) * zmod * yscale;// * aspect;

			// transform the screen coordinates by the camera's matrix into world coordinates.
			float x = zmod * camera_matrix[0][2] + xmod * camera_matrix[0][0] + ymod * camera_matrix[0][1];
			float y = zmod * camera_matrix[1][2] + xmod * camera_matrix[1][0] + ymod * camera_matrix[1][1];
			float z = zmod * camera_matrix[2][2] + xmod * camera_matrix[2][0] + ymod * camera_matrix[2][1];

			rayDirection.Set(x,y,z);
			rayDirection.Normalize();
			rayDirectionPt = rayLocation+rayDirection;

			x = Vector3::Find_X_At_Z(intersectionZ, rayLocation, rayDirectionPt);
			y = Vector3::Find_Y_At_Z(intersectionZ, rayLocation, rayDirectionPt);
			if (x<minX) minX = x;
			if (x>maxX) maxX = x;
			if (y<minY) minY = y;
			if (y>maxY) maxY = y;
		}
	}

	// convert back to cell indexes.
	minX /= MAP_XY_FACTOR;
	maxX /= MAP_XY_FACTOR;
	minY /= MAP_XY_FACTOR;
	maxY /= MAP_XY_FACTOR;

	minX += m_map->getBorderSizeInline();
	maxX += m_map->getBorderSizeInline();
	minY += m_map->getBorderSizeInline();
	maxY += m_map->getBorderSizeInline();

	visMinX = m_map->getXExtent();
	visMinY = m_map->getYExtent();
	visMaxX = 0;
	visMaxY = 0;

	///< @todo find out why values go out of range
	if (minX<0) minX=0;
	if (minY<0) minY=0;
	if (maxX > visMinX) maxX = visMinX;
	if (maxY > visMinY) maxY = visMinY;

	const FrustumClass & frustum = camera->Get_Frustum();
	Int limit = (maxX-minX)/2;
	if (limit > WIDE_STEP/2) {
		limit=WIDE_STEP/2;
	}
	calcVis(frustum, m_map, minX-WIDE_STEP/2, minY-WIDE_STEP/2, maxX+WIDE_STEP/2, maxY+WIDE_STEP/2, limit);

	if (m_map) {
		Int newOrgX;
		if (visMaxX-visMinX > m_x) {
			newOrgX = (maxX+minX)/2-m_x/2.0;	
		} else {
			newOrgX = (visMaxX+visMinX)/2-m_x/2.0;
		}

		Int newOrgY;
		if (visMaxY - visMinY > m_y) {
			newOrgY = visMinY+1;	
		}	else {
			newOrgY = (visMaxY+visMinY)/2-m_y/2.0;
		}																															  
		if (TheTacticalView->getFieldOfView() != 0) {
			newOrgX = (visMaxX+visMinX)/2-m_x/2.0;
			newOrgY = (visMaxY+visMinY)/2-m_y/2.0;
		}
		if (HALF_RES_MESH) {
			newOrgX &= 0xFFFFFFFE;
			newOrgY &= 0xFFFFFFFE;
		}
		Int deltaX = newOrgX - m_map->getDrawOrgX();
		Int deltaY = newOrgY - m_map->getDrawOrgY();
		if (IABS(deltaX) > m_x/2 || IABS(deltaY)>m_x/2) {
			m_map->setDrawOrg(newOrgX, newOrgY);
			m_originY = 0;
			m_originX = 0;
			updateBlock(0, 0, m_x-1, m_y-1, m_map, pLightsIterator); 
			m_updating = false;
			return;
		}

		if (abs(deltaX)>CENTER_LIMIT || abs(deltaY)>CENTER_LIMIT) {
			// The row test was >= where the guard above and the column test below are both >, so a
			// sideways scroll of exactly CENTER_LIMIT rows also rebuilt the rows - and then took
			// the early return below and left the columns for the next frame.
			if (abs(deltaY) > CENTER_LIMIT) {
				if (m_map->setDrawOrg(m_map->getDrawOrgX(), newOrgY)) {
					Int minY = 0;
					Int maxY = 0;
					deltaY -= newOrgY - m_map->getDrawOrgY(); 
					m_originY += deltaY;
					if (m_originY >= m_y-1) m_originY -= m_y-1;
					if (deltaY<0) {
						minY = m_originY;
						maxY = m_originY-deltaY;
					} else {
						minY = m_originY - deltaY;
						maxY = m_originY;
					}
					minY-=cellOffset;
					if (m_originY < 0) m_originY += m_y-1;
					if (minY<0) {
						minY += m_y-1;
						if (minY<0) minY = 0;
						updateBlock(0, minY, m_x-1, m_y-1, m_map, pLightsIterator);
						updateBlock(0, 0, m_x-1, maxY, m_map, pLightsIterator);
					} else {
						updateBlock(0, minY, m_x-1, maxY, m_map, pLightsIterator);
					}
				}
				// It is much more efficient to update a cople of columns one frame, and then
				// a couple of rows.  So if we aren't "jumping" to a new view, and have done X
				// recently, return.
				if (abs(deltaX) < BIG_JUMP && !m_doXNextTime) {
					m_updating = false;
					m_doXNextTime = true;
					return;	// Only do the y this frame.  Do x next frame.  jba.
				}
			}
			if (abs(deltaX) > CENTER_LIMIT) {
				m_doXNextTime = false;
				newOrgX = m_map->getDrawOrgX() + deltaX;
				if (m_map->setDrawOrg(newOrgX, m_map->getDrawOrgY())) {
					Int minX = 0;
					Int maxX = 0;
					deltaX -= newOrgX - m_map->getDrawOrgX(); 
					m_originX += deltaX;
					if (m_originX >= m_x-1) m_originX -= m_x-1;
					if (deltaX<0) {
						minX = m_originX;
						maxX = m_originX-deltaX;
					} else {
						minX = m_originX - deltaX;
						maxX = m_originX;
					}
					minX-=cellOffset;
					maxX+=cellOffset;
					if (m_originX < 0) m_originX += m_x-1;
					if (minX<0) {
						minX += m_x-1;
						if (minX<0) minX = 0;
						updateBlock(minX,0,m_x-1, m_y-1, m_map, pLightsIterator);
						updateBlock(0,0,maxX, m_y-1, m_map, pLightsIterator);
					} else {
						updateBlock(minX,0,maxX, m_y-1, m_map, pLightsIterator);
					}
				}
			} 
		}
	}
	m_updating = false;
}

//=============================================================================
// HeightMapRenderObjClass::Render
//=============================================================================
// HeightMapRenderObjClass::findTilesUnderFog
//=============================================================================
/** (G292) An observer sees the whole map, and a player his own ground: there the fog's pass drew every tile once more to darken it by
	* nothing.  Late in a match of 64 those were 250 draws of a picture's 550 for the ground, and as many of its pixels again. */
//=============================================================================
Bool HeightMapRenderObjClass::findTilesUnderFog(CameraClass &camera, std::vector<Int> &tiles, const std::vector<Int> *inView) const
{
	const Int count = m_numVBTilesX*m_numVBTilesY;
	tiles.clear();
	if (m_shroud == NULL || (Int)m_tileBounds.size() != count)
		return FALSE;
	if (inView != NULL) {		// (G344) the ground's pass of this very camera has asked already
		const UnsignedInt version = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_ROWS) != 0 ? 0 : m_shroud->getClearVersion();
		if (m_tileFog.size() != m_tileBounds.size())
			m_tileFog.assign(m_tileBounds.size(), TileFog{ 0, FALSE });
		for (size_t n = 0; n < inView->size(); n++) {
			const Int tile = (*inView)[n];
			TileFog &fog = m_tileFog[tile];
			if (version == 0 || fog.version != version) {		// (G419) 2,500 tiles' cells were gone over in every picture
				const TileBounds &bounds = m_tileBounds[tile];
				fog.clear = m_shroud->isClear(bounds.lo.X, bounds.lo.Y, bounds.hi.X, bounds.hi.Y);
				fog.version = version;
			}
			if (!fog.clear)
				tiles.push_back(tile);
		}
		return TRUE;
	}
	for (Int tile = 0; tile < count; tile++) {
		const TileBounds &bounds = m_tileBounds[tile];
		if (!bounds.written)
			continue;
		AABoxClass box;
		box.Init_Min_Max(bounds.lo, bounds.hi);
		if (camera.Cull_Box(box) || m_shroud->isClear(bounds.lo.X, bounds.lo.Y, bounds.hi.X, bounds.hi.Y))
			continue;
		tiles.push_back(tile);
	}
	return TRUE;
}

//=============================================================================
// HeightMapRenderObjClass::findTilesInView
//=============================================================================
/** (G344) The tiles CameraClass::Cull_Box would keep, found by their squares first (m_squareBounds). */
//=============================================================================
void HeightMapRenderObjClass::findTilesInView(const CameraClass &camera, std::vector<Int> &tiles)
{
	const Int squaresX = (m_numVBTilesX + TILES_A_SQUARE - 1) / TILES_A_SQUARE;
	const Int squaresY = (m_numVBTilesY + TILES_A_SQUARE - 1) / TILES_A_SQUARE;
	if (!m_squaresKnown || (Int)m_squareBounds.size() != squaresX * squaresY) {
		TileBounds none;
		none.lo.Set(0.0f, 0.0f, 0.0f);
		none.hi.Set(0.0f, 0.0f, 0.0f);
		none.written = FALSE;
		m_squareBounds.assign(squaresX * squaresY, none);
		for (Int j = 0; j < m_numVBTilesY; j++)
			for (Int i = 0; i < m_numVBTilesX; i++) {
				const TileBounds &bounds = m_tileBounds[j*m_numVBTilesX+i];
				if (!bounds.written)
					continue;
				TileBounds &square = m_squareBounds[(j / TILES_A_SQUARE) * squaresX + i / TILES_A_SQUARE];
				if (!square.written) {
					square = bounds;
				} else {
					square.lo.Update_Min(bounds.lo);
					square.hi.Update_Max(bounds.hi);
				}
			}
		m_squaresKnown = TRUE;
	}
	tiles.clear();
	const FrustumClass &frustum = camera.Get_Frustum();
	std::vector<UnsignedByte> &how = m_squareHow;
	how.resize(squaresX);
	for (Int squareY = 0; squareY < squaresY; squareY++) {
		Bool any = FALSE;
		for (Int squareX = 0; squareX < squaresX; squareX++) {
			const TileBounds &square = m_squareBounds[squareY * squaresX + squareX];
			how[squareX] = SQUARE_OUT;
			if (!square.written)
				continue;
			AABoxClass box;
			box.Init_Min_Max(square.lo, square.hi);
			const CollisionMath::OverlapType overlap = CollisionMath::Overlap_Test(frustum, box);
			if (overlap == CollisionMath::OUTSIDE)
				continue;
			how[squareX] = overlap == CollisionMath::INSIDE ? SQUARE_IN : SQUARE_PARTLY;
			any = TRUE;
		}
		if (!any)
			continue;
		const Int lastJ = min(m_numVBTilesY, (squareY + 1) * TILES_A_SQUARE);
		for (Int j = squareY * TILES_A_SQUARE; j < lastJ; j++)
			for (Int squareX = 0; squareX < squaresX; squareX++) {
				if (how[squareX] == SQUARE_OUT)
					continue;
				const Int lastI = min(m_numVBTilesX, (squareX + 1) * TILES_A_SQUARE);
				for (Int i = squareX * TILES_A_SQUARE; i < lastI; i++) {
					const Int tile = j*m_numVBTilesX+i;
					const TileBounds &bounds = m_tileBounds[tile];
					if (!bounds.written)
						continue;
					if (how[squareX] == SQUARE_PARTLY) {
						AABoxClass box;
						box.Init_Min_Max(bounds.lo, bounds.hi);
						if (camera.Cull_Box(box))
							continue;
					}
					tiles.push_back(tile);
				}
			}
	}
}

//=============================================================================
/** Renders (draws) the terrain. */
//=============================================================================
DECLARE_PERF_TIMER(Terrain_Render)

void HeightMapRenderObjClass::Render(RenderInfoClass & rinfo)
{
	USE_PERF_TIMER(Terrain_Render)
	const Bool modernFullMirror = TheWaterRenderObj && TheWaterRenderObj->isModernFullMirror();
	const Bool drawGround = !ShaderClass::Is_Backface_Culling_Inverted() || modernFullMirror;
	
	Int i,j,devicePasses;
	W3DShaderManager::ShaderTypes st;
	Bool doCloud = TheGlobalData->m_useCloudMap;

	Matrix3D tm(Transform);
#if 0 // There is some weirdness sometimes with the dx8 static buffers.
			// This usually fixes terrain flashing.  jba.
	static Int delay = 1;
	delay --;
	if (delay<1) {
		delay = 1;
		static Int ndx = -1;
		ndx++;
		if (ndx>=m_numVertexBufferTiles) {
			ndx = 0;
		}
		DX8VertexBufferClass::WriteLockClass lockVtxBuffer(m_vertexBufferTiles[ndx]);
		VERTEX_FORMAT *vb = (VERTEX_FORMAT*)lockVtxBuffer.Get_Vertex_Array();	
		vb = 0;
	}
#endif
	// If there are trees, tell them to draw at the transparent time to draw.
	if (m_treeBuffer) {
		m_treeBuffer->setIsTerrain();
	}


#ifdef DO_UNIT_TIMINGS
#pragma MESSAGE("*** WARNING *** DOING DO_UNIT_TIMINGS!!!!")
	return;
#endif

#ifdef EXTENDED_STATS
	if (DX8Wrapper::stats.m_disableTerrain) {
		return;
	}
#endif

	DX8Wrapper::Set_Light_Environment(rinfo.light_environment);

	// Force shaders to update.
	m_stageTwoTexture->restore();
	DX8Wrapper::Set_Texture(0,NULL);
	DX8Wrapper::Set_Texture(1,NULL);
	ShaderClass::Invalidate();

	//	tm.Scale(ObjSpaceExtent);
	DX8Wrapper::Set_Transform(D3DTS_WORLD,tm);

	//Apply the shader and material

	// (G92e) this camera's eye and view, for each tile's level
	beginTerrainLod(rinfo.Camera);
	DX8Wrapper::Set_Index_Buffer(m_indexBuffer,0);

	Bool doMultiPassWireFrame=FALSE;
	Bool laysShore = FALSE;		// (G462) the ground's own program makes the clear strip along the shore in this pass

	if (((RTS3DScene *)rinfo.Camera.Get_User_Data())->getCustomPassMode() == SCENE_PASS_ALPHA_MASK ||
		((SceneClass *)rinfo.Camera.Get_User_Data())->Get_Extra_Pass_Polygon_Mode() == SceneClass::EXTRA_PASS_CLEAR_LINE)
	{
			if (WW3D::Is_Texturing_Enabled())
			{	//first pass where we just fill the z-buffer

				devicePasses=1;	//one pass solid, next in wireframe.
				doMultiPassWireFrame=TRUE;

				if (rinfo.Additional_Pass_Count())
				{
					rinfo.Peek_Additional_Pass(0)->Install_Materials();
					renderTerrainPass(&rinfo.Camera);
					rinfo.Peek_Additional_Pass(0)->UnInstall_Materials();
					return;
				}
			}
			else
			{	//wireframe pass
				//Set to vertex diffuse lighting
				DX8Wrapper::Set_Material(m_vertexMaterialClass);
				//Set shader to non-textured solid color from vertex
				DX8Wrapper::Set_Shader(ShaderClass::_PresetOpaqueSolidShader);
				devicePasses=1;	//one pass solid, next in wireframe.
				DX8Wrapper::Apply_Render_State_Changes();
				DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLORARG2, D3DTA_TFACTOR );
				DX8Wrapper::Set_DX8_Render_State(D3DRS_TEXTUREFACTOR,0xff808080);
				doMultiPassWireFrame=TRUE;
				renderTerrainPass(&rinfo.Camera);
				DX8Wrapper::Set_DX8_Render_State(D3DRS_TEXTUREFACTOR,0xff008000);
				return;
			}
	}
	else
	{
		DX8Wrapper::Set_Material(m_vertexMaterialClass);
		// The reflected camera is below the banks. Draw both sides of the ground in Modern's
		// coloured mirror; the water plane still clips away everything below the surface.
		ShaderClass terrainShader(m_shaderClass);
		if (modernFullMirror)
			terrainShader.Set_Cull_Mode(ShaderClass::CULL_MODE_DISABLE);
		DX8Wrapper::Set_Shader(terrainShader);

		if (TheGlobalData->m_timeOfDay == TIME_OF_DAY_NIGHT) {
			doCloud = false;
		}

 		st=W3DShaderManager::ST_TERRAIN_BASE; //set default shader
 		
 		//set correct shader based on current settings
		if (drawGround)
		{	//the main view and Modern mirror use the normal lit terrain
			extern Real MMScenery_GroundLighting;		// (look) W3DDisplay.cpp: a map may do without the noise
			const Bool groundLighting = TheGlobalData->m_useLightMap && MMScenery_GroundLighting > 0.0f;
			if (groundLighting && doCloud)
 			{	st=W3DShaderManager::ST_TERRAIN_BASE_NOISE12;
 			}
 			else
			if (groundLighting)
 			{	//lightmap only
 				st=W3DShaderManager::ST_TERRAIN_BASE_NOISE2;
 			}
 			else
 			if (doCloud)
 			{	//cloudmap only
 				st=W3DShaderManager::ST_TERRAIN_BASE_NOISE1;
 			}
 		}
 		else
 		{	//reflection pass, just do base texture
 			st=W3DShaderManager::ST_TERRAIN_BASE;
 		}
 
 		//Find number of passes required to render current shader
 		devicePasses=W3DShaderManager::getShaderPasses(st);
 
 		if (m_disableTextures)
 			devicePasses=1;	//force to 1 lighting-only pass
 
 		//Specify all textures that this shader may need.
		// A map with its own ground picture (Classic +) draws the picture in both stages, its UVs laid by
		// updateVB, and the terrain program filters it as one big picture seen at a slant.
		TextureClass *groundPicture = m_map ? m_map->getGroundPictureTexture() : NULL;
 		W3DShaderManager::setTexture(0,groundPicture ? groundPicture : m_stageZeroTexture);
 		W3DShaderManager::setTexture(1,groundPicture ? groundPicture : m_stageZeroTexture);
		W3DShaderManager::setGroundPicture(groundPicture != NULL);
 		W3DShaderManager::setTexture(2,m_stageTwoTexture);	//cloud
 		W3DShaderManager::setTexture(3,m_stageThreeTexture);//noise
		//Disable writes to destination alpha channel (if there is one)
		if (DX8Wrapper::getBackBufferFormat() == WW3D_FORMAT_A8R8G8B8)
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_BLUE|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_RED);
		// (G462) but for the shore's strip, which is alpha: BaseHeightMapRenderObjClass::groundLaysShore
		Real seaHeight = 0.0f;
		laysShore = !ShaderClass::Is_Backface_Culling_Inverted() && !modernFullMirror && groundPicture != NULL && !m_disableTextures
			&& (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_SHORE) == 0 && DX8Wrapper::getBackBufferFormat() == WW3D_FORMAT_A8R8G8B8 && groundLaysShore( &seaHeight );
		if (laysShore) {
			W3DShaderManager::setGroundShore( seaHeight, TheWaterTransparency->m_transparentWaterDepth * TheWaterTransparency->m_minWaterOpacity, TheWaterTransparency->m_minWaterOpacity );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_BLUE|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_RED|D3DCOLORWRITEENABLE_ALPHA);
		}
	}

	Int pass;
	Bool tilesInViewFound = FALSE;		// (G344) m_tilesInView
	for (pass=0; pass<devicePasses && drawGround; pass++) {	//Classic water leaves the ground out, see the shorelines below
#ifdef TIMING_TESTS
#endif
		if (!doMultiPassWireFrame)	//multi-pass wireframe doesn't use regular shaders.
		{
 			if (m_disableTextures ) {
				ShaderClass shader=ShaderClass::_PresetOpaque2DShader;
				if (modernFullMirror)
					shader.Set_Cull_Mode(ShaderClass::CULL_MODE_DISABLE);
				DX8Wrapper::Set_Shader(shader);
 				DX8Wrapper::Set_Texture(0,NULL);
   			} else {
 				W3DShaderManager::setShader(st, pass);
			}
		}

		// The tiles this pass's camera can see (m_tileBounds): the main view, a water mirror's.
		const Bool cullTiles = (Int)m_tileBounds.size() == m_numVBTilesX*m_numVBTilesY;
		// (G344) found once, for all the passes of this camera
		const Bool inView = cullTiles;
		if (inView && !tilesInViewFound) {
			findTilesInView(rinfo.Camera, m_tilesInView);
			tilesInViewFound = TRUE;
			m_runsInView.clear();
		}
		if (inView && (m_runsInView.empty() || (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_ROWS) != 0)) {		// (G419)
			m_runsInView.clear();
			for (Int n = 0; n < (Int)m_tilesInView.size(); n += m_runsInView.back().tiles) {
				const Int level = tileLod(m_tilesInView[n]);
				m_runsInView.push_back(TileRun{ m_tilesInView[n], level, tilesInRun(&m_tilesInView, n, level) });
			}
		}
		const Int tileCount = inView ? (Int)m_runsInView.size() : m_numVBTilesX*m_numVBTilesY;
		for (Int n=0; n<tileCount; n++)
			{
				const Int walked = inView ? m_runsInView[n].tile : n;
				i = walked % m_numVBTilesX;
				j = walked / m_numVBTilesX;
				if (cullTiles && !inView) {
					const TileBounds &bounds = m_tileBounds[j*m_numVBTilesX+i];
					if (!bounds.written) {
						continue;
					}
					AABoxClass box;
					box.Init_Min_Max(bounds.lo, bounds.hi);
					if (rinfo.Camera.Cull_Box(box)) {
						continue;
					}
				}
				static int count = 0;
				count++;
				Int numPolys = VERTEX_BUFFER_TILE_LENGTH*VERTEX_BUFFER_TILE_LENGTH*2;
				Int numVertex = (VERTEX_BUFFER_TILE_LENGTH*2)*(VERTEX_BUFFER_TILE_LENGTH*2);
				if (HALF_RES_MESH) {
					numPolys /= 4;
					numVertex /= 4;
				}
				{	// (G92e) the tile at its level
					const Int lodLevel = inView ? m_runsInView[n].level : tileLod(j*m_numVBTilesX+i);
					const Int run = inView ? m_runsInView[n].tiles : 1;		// (G367) and those that go on from it
					if (pass == 0)
						m_lodTilesDrawn[lodLevel] += run;
					setTileBuffers(j*m_numVBTilesX+i, lodLevel, numPolys, numVertex);
					numPolys *= run;
					numVertex *= run;
				}
#ifdef PRE_TRANSFORM_VERTEX
				if (m_xformedVertexBuffer && pass==0) {
					// Note - m_xformedVertexBuffer should only be used for non T&L hardware.  jba.
					DX8Wrapper::Apply_Render_State_Changes();
					int code = DX8Wrapper::_Get_D3D_Device()->ProcessVertices(0, 0, numVertex, m_xformedVertexBuffer[j*m_numVBTilesX+i], 0); 
					::OutputDebugString("did process vertex\n");
				}
				if (m_xformedVertexBuffer) {
					// Note - m_xformedVertexBuffer should only be used for non T&L hardware.  jba.
					DX8Wrapper::Apply_Render_State_Changes();
					DX8Wrapper::_Get_D3D_Device()->SetStreamSource(
						0,
						m_xformedVertexBuffer[j*m_numVBTilesX+i],
						0,
						Get_FVF_Vertex_Size(D3DFVF_XYZRHW |D3DFVF_DIFFUSE|D3DFVF_TEX2));
					DX8Wrapper::_Get_D3D_Device()->SetFVF(D3DFVF_XYZRHW |D3DFVF_DIFFUSE|D3DFVF_TEX2);
				}
#endif				
				if (Is_Hidden() == 0) {
					DX8Wrapper::Draw_Triangles(	0,numPolys, 0,	numVertex);
				}

			}
	}		

	// (G92e) now and then, how many tiles each level drew in the ground's pass
	if (m_lodTilesDrawn[1] + m_lodTilesDrawn[2] > 0) {
		static UnsignedInt s_lodLogFrame = 0;
		static Int s_lodLogs = 0;
		const UnsignedInt now = WW3D::Get_Frame_Count();
		if (s_lodLogs < 400 && (s_lodLogs == 0 || now - s_lodLogFrame >= 600)) {
			++s_lodLogs;
			s_lodLogFrame = now;
			DEBUG_LOG(("TERRAIN LOD: %d tiles whole, %d at every 2nd corner, %d at every 4th (%.1f screen pixels a unit at 1 unit away)\n",
				m_lodTilesDrawn[0], m_lodTilesDrawn[1], m_lodTilesDrawn[2], m_lodPixelsPerUnit));
		}
	}
	for (Int level = 0; level <= TERRAIN_LOD_LEVELS; level++)
		m_lodTilesDrawn[level] = 0;

	if (!doMultiPassWireFrame)
	{
		if (pass)	//shader was applied at least once?
 			W3DShaderManager::resetShader(st);
		W3DShaderManager::setGroundPicture(false);

		// Classic water leaves the ground out: its mirror darkens the water wherever anything
		// stands in it, so the banks would lay a dark band along every shore. Modern needs the
		// coloured ground, including its third blend layer, but not the feather painted over water.
		if (laysShore)
		{	// (G462) it is there already
			W3DShaderManager::setGroundShore( 0.0f, 0.0f, 0.0f );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_BLUE|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_RED);
			forgetShoreLineTiles();
		}
		else if (!ShaderClass::Is_Backface_Culling_Inverted())
		{
			//Draw feathered shorelines
			renderShoreLines(&rinfo.Camera);
		}

		if (drawGround)
		{
			//Do additional pass over any tiles that have 3 textures blended together.
			if (TheGlobalData->m_use3WayTerrainBlends)
				renderExtraBlendTiles();
		}

		Int yCoordMin = m_map->getDrawOrgY();
		Int yCoordMax = m_y+m_map->getDrawOrgY()-1;
		Int xCoordMin = m_map->getDrawOrgX();
		Int xCoordMax = m_x+m_map->getDrawOrgX()-1;	
	#ifdef TEST_CUSTOM_EDGING
		// Draw edging just before last pass.
		DX8Wrapper::Set_Texture(0,NULL);
		DX8Wrapper::Set_Texture(1,NULL);
		m_stageTwoTexture->restore();
		m_customEdging->drawEdging(m_map, xCoordMin, xCoordMax, yCoordMin, yCoordMax, 
			m_stageZeroTexture, doCloud?m_stageTwoTexture:NULL, TheGlobalData->m_useLightMap?m_stageThreeTexture:NULL);
	#endif
	#ifdef DO_ROADS
		DX8Wrapper::Set_Texture(0,NULL);
		DX8Wrapper::Set_Texture(1,NULL);
		m_stageTwoTexture->restore();

		ShaderClass::Invalidate();
		if (!ShaderClass::Is_Backface_Culling_Inverted()) {
			DX8Wrapper::Set_Material(m_vertexMaterialClass);
			if (Scene) {
				RTS3DScene *pMyScene = (RTS3DScene *)Scene;
				RefRenderObjListIterator pDynamicLightsIterator(pMyScene->getDynamicLights());
				m_roadBuffer->drawRoads(&rinfo.Camera, doCloud?m_stageTwoTexture:NULL, TheGlobalData->m_useLightMap?m_stageThreeTexture:NULL,
					m_disableTextures,xCoordMin-m_map->getBorderSizeInline(), xCoordMax-m_map->getBorderSizeInline(), yCoordMin-m_map->getBorderSizeInline(), yCoordMax-m_map->getBorderSizeInline(), &pDynamicLightsIterator);
			}
		}
	#endif
		// A defence's hittable ground goes on the bare ground and its roads, read back from their depth
		// on Direct3D 11: so before the props and the bridges, which stand on it, and before the shroud,
		// which darkens it with the ground.  Every model is drawn over it.  Not into a mirror.
		if (!ShaderClass::Is_Backface_Culling_Inverted())
			W3DReachOverlay_Draw(rinfo.Camera);

	if (m_propBuffer) {
		m_propBuffer->drawProps(rinfo);
	}
	#ifdef DO_SCORCH
		DX8Wrapper::Set_Texture(0,NULL);
		DX8Wrapper::Set_Texture(1,NULL);
		m_stageTwoTexture->restore();

		ShaderClass::Invalidate();
		if (!ShaderClass::Is_Backface_Culling_Inverted()) {
			drawScorches();
		}
	#endif
		DX8Wrapper::Set_Texture(0,NULL);
		DX8Wrapper::Set_Texture(1,NULL);
		m_stageTwoTexture->restore();
		ShaderClass::Invalidate();
		DX8Wrapper::Apply_Render_State_Changes();

		m_bridgeBuffer->drawBridges(&rinfo.Camera, m_disableTextures, doCloud?m_stageTwoTexture:NULL);

		if (TheTerrainTracksRenderObjClassSystem)
			TheTerrainTracksRenderObjClassSystem->flush();

		// Modern reflects the ground's own shroud too. Classic leaves that ground out and the
		// water it lands on is already shrouded, so there is no second terrain pass there.
		// (G292) the tiles it darkens: where all is seen it multiplied the picture by one, a second time over the whole ground
		const Bool onlyFogged = m_shroud && rinfo.Additional_Pass_Count() && drawGround && (TheDrawingAsBefore & DRAWING_AS_BEFORE_FOG) == 0
			&& ((RTS3DScene *)rinfo.Camera.Get_User_Data())->getCustomPassMode() == SCENE_PASS_DEFAULT
			&& findTilesUnderFog(rinfo.Camera, m_tilesUnderFog, tilesInViewFound ? &m_tilesInView : NULL);
		if (m_shroud && rinfo.Additional_Pass_Count() && drawGround && !(onlyFogged && m_tilesUnderFog.empty()))
		{
			rinfo.Peek_Additional_Pass(0)->Install_Materials();
			// The shroud installs its own culling state. Keep it on the same faces as the base.
			if (modernFullMirror)
			{
				DX8Wrapper::Apply_Render_State_Changes();
				DX8Wrapper::Set_DX8_Render_State(D3DRS_CULLMODE,D3DCULL_NONE);
			}
			renderTerrainPass(&rinfo.Camera, onlyFogged ? &m_tilesUnderFog : NULL);
			rinfo.Peek_Additional_Pass(0)->UnInstall_Materials();
		}

		ShaderClass::Invalidate();
		DX8Wrapper::Apply_Render_State_Changes();
	}
	else
			m_bridgeBuffer->drawBridges(&rinfo.Camera, m_disableTextures, m_stageTwoTexture);

  if ( m_waypointBuffer && !modernFullMirror )
	  m_waypointBuffer->drawWaypoints(rinfo);

	if (!modernFullMirror)
		m_bibBuffer->renderBibs();

	// the build grid goes down with the ground it describes: drawn here it is depth tested against
	// the terrain and covered by everything drawn after it, so it reads as paint on the map rather
	// than as a wireframe floating over the scene
	if( TheInGameUI && !modernFullMirror )
	{
		TheInGameUI->drawBuildGrid();

		// and the wash inside an attack circle, for the same reason: the units it is sweeping up
		// have to stand on top of it
		TheInGameUI->drawAttackCircleFill();
	}

	// We do some custom blending, so tell the shader class to reset everything.
	DX8Wrapper::Set_Texture(0,NULL);
	DX8Wrapper::Set_Texture(1,NULL);
	m_stageTwoTexture->restore();
	ShaderClass::Invalidate();
	DX8Wrapper::Set_Material(NULL);

}



///Performs additional terrain rendering pass, blending in the black shroud texture.
void HeightMapRenderObjClass::renderTerrainPass(CameraClass *pCamera, const std::vector<Int> *tiles)
{
	DX8Wrapper::Set_Transform(D3DTS_WORLD,Matrix3D(1));

	//Apply the shader and material
	
	DX8Wrapper::Set_Index_Buffer(m_indexBuffer,0);

	/* (G88b, 2026-12-19: the big fights' card time) The tiles this pass's camera can see, as the ground's own
		 pass culls them (Render, m_tileBounds).  This pass - the shroud over the ground, and the extra passes' fill - drew
		 every tile of the map each frame: since the whole ground is in the tiles (DrawEntireTerrain, WorldHeightMap),
		 3,136 draws and 6.4 million triangles a frame on Hotstepper, nearly all of them outside the view, where they
		 were clipped away.  A tile outside the camera's frustum puts nothing on the screen, so the picture is the same. */
	const Bool cullTiles = pCamera != NULL && (Int)m_tileBounds.size() == m_numVBTilesX*m_numVBTilesY;
	const Int tileCount = tiles != NULL ? (Int)tiles->size() : m_numVBTilesX*m_numVBTilesY;
	for (Int n=0; n<tileCount; n++)
		{
			const Int walked = tiles != NULL ? (*tiles)[n] : n;		// (G292) (G344)
			const Int i = walked % m_numVBTilesX;
			const Int j = walked / m_numVBTilesX;
			if (tiles == NULL && cullTiles) {
				const TileBounds &bounds = m_tileBounds[j*m_numVBTilesX+i];
				if (!bounds.written) {
					continue;
				}
				AABoxClass box;
				box.Init_Min_Max(bounds.lo, bounds.hi);
				if (pCamera->Cull_Box(box)) {
					continue;
				}
			}
			static int count = 0;
			count++;
			Int numPolys = VERTEX_BUFFER_TILE_LENGTH*VERTEX_BUFFER_TILE_LENGTH*2;
			Int numVertex = (VERTEX_BUFFER_TILE_LENGTH*2)*(VERTEX_BUFFER_TILE_LENGTH*2);
			if (HALF_RES_MESH) {
				numPolys /= 4;
				numVertex /= 4;
			}
			{
				const Int lodLevel = tileLod(j*m_numVBTilesX+i);
				const Int run = tilesInRun(tiles, n, lodLevel);		// (G367)
				setTileBuffers(j*m_numVBTilesX+i, lodLevel, numPolys, numVertex);	// (G92e) at the ground pass's level
				numPolys *= run;
				numVertex *= run;
				n += run - 1;
			}
#ifdef PRE_TRANSFORM_VERTEX
			if (m_xformedVertexBuffer && pass==0) {
				// Note - m_xformedVertexBuffer should only be used for non T&L hardware.  jba.
				DX8Wrapper::Apply_Render_State_Changes();
				int code = DX8Wrapper::_Get_D3D_Device()->ProcessVertices(0, 0, numVertex, m_xformedVertexBuffer[j*m_numVBTilesX+i], 0); 
				::OutputDebugString("did process vertex\n");
			}
			if (m_xformedVertexBuffer) {
				// Note - m_xformedVertexBuffer should only be used for non T&L hardware.  jba.
				DX8Wrapper::Apply_Render_State_Changes();
				DX8Wrapper::_Get_D3D_Device()->SetStreamSource(
					0,
					m_xformedVertexBuffer[j*m_numVBTilesX+i],
					Get_FVF_Vertex_Size(D3DFVF_XYZRHW |D3DFVF_DIFFUSE|D3DFVF_TEX2));
				DX8Wrapper::_Get_D3D_Device()->SetFVF(D3DFVF_XYZRHW |D3DFVF_DIFFUSE|D3DFVF_TEX2);
			}
#endif				
			if (Is_Hidden() == 0) {
				DX8Wrapper::Draw_Triangles(	0,numPolys, 0,	numVertex);
			}
		}
}

//=============================================================================
// HeightMapRenderObjClass::renderExtraBlendTiles
//=============================================================================
/** Renders an additoinal terrain pass including only those tiles which have more than 2 textures
blended together.  Used primarily for corner cases where 3 different textures meet.*/
void HeightMapRenderObjClass::renderExtraBlendTiles(void)
{
	// The ground picture is the whole ground: no tile is laid over it.
	if (m_map->getGroundPictureTexture() != NULL)
		return;
	Int vertexCount = 0;
	Int indexCount = 0;
	Int xExtent = m_map->getXExtent();
	Int border = m_map->getBorderSizeInline();
	static Int maxBlendTiles = DEFAULT_MAX_FRAME_EXTRABLEND_TILES;

	m_numVisibleExtraBlendTiles = 0;

	if (!m_numExtraBlendTiles)
		return;	//nothing to draw

	if (maxBlendTiles > 10000)	//we can only fit about 10000 tiles into a single VB.
		maxBlendTiles = 10000;

	//Loop over visible terrain and extract all the tiles that need extra blend
	Int drawEdgeY=m_map->getDrawOrgY()+m_map->getDrawHeight()-1;
	Int drawEdgeX=m_map->getDrawOrgX()+m_map->getDrawWidth()-1;
	if (drawEdgeX > (m_map->getXExtent()-1))
		drawEdgeX = m_map->getXExtent()-1;
	if (drawEdgeY > (m_map->getYExtent()-1))
		drawEdgeY = m_map->getYExtent()-1;
	Int drawStartX=m_map->getDrawOrgX();
	Int drawStartY=m_map->getDrawOrgY();

	// Everything the fill below reads, apart from the 3-way list, the heights and the lights, which
	// all move m_terrainContentVersion.  The lights are checked here, once a pass.
	refreshStaticDiffuseInputs();
	const Int key[EXTRA_BLEND_KEY_SIZE] = { m_terrainContentVersion, drawStartX, drawStartY,
		drawEdgeX, drawEdgeY, maxBlendTiles, m_map->getExtraBlendUVGeneration(),
		TheGlobalData->m_adjustCliffTextures };
	if (m_extraBlendMap != m_map || memcmp(key, m_extraBlendKey, sizeof(key)) != 0)
	{
		m_extraBlendMap = NULL;
		if (m_extraBlendCapacity != maxBlendTiles)
		{
			REF_PTR_RELEASE(m_extraBlendVB);
			REF_PTR_RELEASE(m_extraBlendIB);
			m_extraBlendVB = NEW_REF(DX8VertexBufferClass,(DX8_FVF_XYZNDUV2,maxBlendTiles*4,DX8VertexBufferClass::USAGE_DEFAULT));
			m_extraBlendIB = NEW_REF(DX8IndexBufferClass,(maxBlendTiles*6));
			m_extraBlendCapacity = maxBlendTiles;
		}

		DX8VertexBufferClass::WriteLockClass lock(m_extraBlendVB);
		VertexFormatXYZNDUV2* vb=(VertexFormatXYZNDUV2*)lock.Get_Vertex_Array();
		DX8IndexBufferClass::WriteLockClass lockib(m_extraBlendIB);
		UnsignedShort *ib=lockib.Get_Index_Array();

		if (!vb || !ib) return;

		const HeightSampleType* data = m_map->getDataPtr();

		try {
		for (Int j=0; j<m_numExtraBlendTiles; j++)
		{
			if (vertexCount >= (maxBlendTiles*4))
				break;	//no room in vertex buffer

			Real U[4],V[4];
			UnsignedByte alpha[4];
			Bool flipState,cliffState;
			Int x = m_extraBlendTilePositions[j] & 0xffff;
			Int y = m_extraBlendTilePositions[j] >> 16;

			if (x >= drawStartX && x < drawEdgeX &&
				y >= drawStartY && y < drawEdgeY &&
				m_map->getExtraAlphaUVData(x,y,U,V,alpha,&flipState, &cliffState))
			{	//this tile is inside visible region and has 3rd blend layer.

				Int idx = x+y*xExtent;

				Real p0=data[idx]*MAP_HEIGHT_SCALE;
				Real p1=data[idx+1]*MAP_HEIGHT_SCALE;
				Real p2=data[idx + 1 + xExtent]*MAP_HEIGHT_SCALE;
				Real p3=data[idx + xExtent]*MAP_HEIGHT_SCALE;
				if (cliffState && abs(p0-p2) > abs(p1-p3))	//cliffs sometimes force a flip
					flipState = TRUE;

				vb->x=(x-border)*MAP_XY_FACTOR;	 
				vb->y=(y-border)*MAP_XY_FACTOR;
				vb->z=p0;
				vb->nx=0;
				vb->ny=0;
				vb->nz=0;
				vb->diffuse=(alpha[0]<<24)|(getStaticDiffuse(x,y) & 0x00ffffff);
				vb->u1=U[0];
				vb->v1=V[0];
				vb->u2=0;
				vb->v2=0;
				vb++;

				vb->x=(x+1-border)*MAP_XY_FACTOR;	 
				vb->y=(y-border)*MAP_XY_FACTOR;
				vb->z=p1;
				vb->nx=0;
				vb->ny=0;
				vb->nz=0;
				vb->diffuse=(alpha[1]<<24)|(getStaticDiffuse(x+1,y) & 0x00ffffff);
				vb->u1=U[1];
				vb->v1=V[1];
				vb->u2=0;
				vb->v2=0;
				vb++;

				vb->x=(x+1-border)*MAP_XY_FACTOR;	 
				vb->y=(y+1-border)*MAP_XY_FACTOR;
				vb->z=p2;
				vb->nx=0;
				vb->ny=0;
				vb->nz=0;
				vb->diffuse=(alpha[2]<<24)|(getStaticDiffuse(x+1,y+1) & 0x00ffffff);
				vb->u1=U[2];
				vb->v1=V[2];
				vb->u2=0;
				vb->v2=0;
				vb++;

				vb->x=(x-border)*MAP_XY_FACTOR;	 
				vb->y=(y+1-border)*MAP_XY_FACTOR;
				vb->z=p3;
				vb->nx=0;
				vb->ny=0;
				vb->nz=0;
				vb->diffuse=(alpha[3]<<24)|(getStaticDiffuse(x,y+1) & 0x00ffffff);
				vb->u1=U[3];
				vb->v1=V[3];
				vb->u2=0;
				vb->v2=0;
				vb++;
				
				if (flipState)
				{
					ib[0]=1+vertexCount;
					ib[1]=3+vertexCount;
					ib[2]=0+vertexCount;
					ib[3]=1+vertexCount;
					ib[4]=2+vertexCount;
					ib[5]=3+vertexCount;
				}
				else
				{
					ib[0]=0+vertexCount;
					ib[1]=2+vertexCount;
					ib[2]=3+vertexCount;
					ib[3]=0+vertexCount;
					ib[4]=1+vertexCount;
					ib[5]=2+vertexCount;
				}
				ib += 6;
				vertexCount +=4;
				indexCount +=6;
			}//tile has 3rd blend layer and is visible
		}	//for all extre blend tiles
		IndexBufferExceptionFunc();
		} catch(...) {
			IndexBufferExceptionFunc();
		}

		memcpy(m_extraBlendKey, key, sizeof(key));
		m_extraBlendMap = m_map;
		m_extraBlendVertexCount = vertexCount;
		m_extraBlendIndexCount = indexCount;
	}//unlock vertex buffer
	vertexCount = m_extraBlendVertexCount;
	indexCount = m_extraBlendIndexCount;

	if (vertexCount)
	{
		//Check if we couldn't fit all blend tiles into vertex buffer so we can enlarge it for next frame.
		// Only the main view grows it; the mirror reuses this frame's terrain buffers.
		if (vertexCount == (maxBlendTiles*4) && (!TheWaterRenderObj || !TheWaterRenderObj->isModernFullMirror()))
			maxBlendTiles += 16;	//enlarge by 16 to reduce trashing.

		ShaderClass::Invalidate();	//invalidate to force shader to reset since we directly changed states
		DX8Wrapper::Set_Index_Buffer(m_extraBlendIB,0);
		DX8Wrapper::Set_Vertex_Buffer(m_extraBlendVB);
		VertexMaterialClass *vmat=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
		DX8Wrapper::Set_Material(vmat);
		REF_PTR_RELEASE(vmat);
		ShaderClass shader=ShaderClass::_PresetOpaqueShader;
		shader.Set_Depth_Mask(ShaderClass::DEPTH_WRITE_DISABLE);	//disable writes to z
		if (TheWaterRenderObj && TheWaterRenderObj->isModernFullMirror())
			shader.Set_Cull_Mode(ShaderClass::CULL_MODE_DISABLE);
		DX8Wrapper::Set_Shader(shader);

		if (TheGlobalData->m_use3WayTerrainBlends == 2)
		{
			shader.Set_Primary_Gradient(ShaderClass::GRADIENT_DISABLE);	//disable lighting.
			shader.Set_Texturing(ShaderClass::TEXTURING_DISABLE);		//disable texturing.
			DX8Wrapper::Set_Shader(shader);
			DX8Wrapper::Set_Texture(0,NULL);	//debug mode which draws terrain tiles in white.
			if (Is_Hidden() == 0) {
				DX8Wrapper::Draw_Triangles(	0,indexCount/3, 0,	vertexCount);	//draw a quad, 2 triangles, 4 verts
				m_numVisibleExtraBlendTiles += indexCount/6;
			}
		}
		else
		{
			W3DShaderManager::setTexture(0,m_stageOneTexture);
			W3DShaderManager::setTexture(1,m_stageTwoTexture);	//cloud
			W3DShaderManager::setTexture(2,m_stageThreeTexture);	//noise/lightmap

			W3DShaderManager::ShaderTypes st = W3DShaderManager::ST_ROAD_BASE;

			Bool doCloud = TheGlobalData->m_useCloudMap;
			if (TheGlobalData->m_timeOfDay == TIME_OF_DAY_NIGHT) {
				doCloud = false;
			}

			if (TheGlobalData->m_useLightMap && doCloud)
 			{	
				st = W3DShaderManager::ST_ROAD_BASE_NOISE12;
 			}
 			else if (TheGlobalData->m_useLightMap)
 			{	//lightmap only
 				st = W3DShaderManager::ST_ROAD_BASE_NOISE2;
 			}
 			else if (doCloud)
 			{	//cloudmap only
 				st = W3DShaderManager::ST_ROAD_BASE_NOISE1;
 			}

			Int devicePasses=W3DShaderManager::getShaderPasses(st);

			for (Int pass=0; pass < devicePasses; pass++)
			{
				W3DShaderManager::setShader(st, pass);
				if (Is_Hidden() == 0) {
					DX8Wrapper::Draw_Triangles(	0,indexCount/3, 0,	vertexCount);	//draw a quad, 2 triangles, 4 verts
					m_numVisibleExtraBlendTiles += indexCount/6;
				}
			}
			W3DShaderManager::resetShader(st);
		}
  }
}
#endif
