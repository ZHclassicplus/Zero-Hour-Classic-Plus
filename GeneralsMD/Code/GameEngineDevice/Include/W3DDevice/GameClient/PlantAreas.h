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
// Added for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

// FILE: PlantAreas.h //////////////////////////////////////////////////////////////////////////////
// (G463) The plants of a map kept by area (W3DTreeBuffer): in which order they lie in the buffers, and
// which stretches of those a pass draws.  Only reckoning, no device and nothing of the game's, so that it
// can be tried by itself.
////////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __PLANT_AREAS_H_
#define __PLANT_AREAS_H_

#include <math.h>
#include <algorithm>
#include <vector>
#include "Lib/BaseType.h"
#include "wwmath.h"
#include "vector3.h"
#include "sphere.h"
#include "aabox.h"
#include "frustum.h"

enum { PLANT_AREA_SIZE = 640 };						///< an area's side on the ground: a view close to the ground looks at two or three each way
#define PLANT_BOX_SPARE 1.0f							///< a box is so much larger than what it holds, for what the reckoning far from the map's corner loses

/// A plant, for the one who lays them out in the buffers: what of it he must know, and where it then lies.
struct PlantPlace
{
	Int plant;							///< its number in the tree buffer
	SphereClass bounds;
	Real foot;							///< the height it stands at
	Int vertexCount;
	Int indexCount;
	Bool caster;						///< it casts a shadow
	Int patch;							///< told by layPlantsByArea, with the next two
	Int firstVertex;
	Int firstIndex;
	unsigned long long order;		///< its area, casters of shadows first, then its number
};

/** The plants of one area in one buffer.  In the list of the laid plants, and in the buffer's vertices, they are one stretch.  Of its indices they
	* have two: [0] those of the plants that cast a shadow, [1] the others'.  The first ones of all patches of a buffer lie side by side, and behind
	* them the second ones of all: so neighbours adjoin in a pass that draws only what casts a shadow as well as in one that draws everything. */
struct PlantPatch
{
	Int bufferNdx;
	Int firstIndex[2];
	Int indexCount[2];
	Int firstVertex;
	Int vertexCount;
	Int firstPlant;
	Int plantCount;
	Int casters;						///< how many of the plants cast a shadow, less those that went
	MinMaxAABoxClass box;		///< round its plants' bounds
	Real tallest;						///< the most a plant of it reaches over its own foot, which is how far its shadow drops
	Bool inView;						///< the screen's last pass saw it
	Bool inSun;							///< the sun's last pass saw it
	Bool plantsMoved;				///< some of its plants moved since their corners were written
	Bool plantsGone;				///< some of its plants went, and their triangles are still there
};

/// One draw: a stretch of a buffer's indices, and the corners it is made of.
struct PlantRun
{
	Int firstIndex;
	Int indexCount;
	Int firstVertex;
	Int vertexCount;
};

/** Where a square of the ground comes on a line that visits every square of a grid and only ever steps to the next one (Hilbert's).  Squares that
	* are near each other on the line are so on the ground, and mostly the other way round too, so that a view finds its plants in few buffers and in
	* few stretches of each.  side: the squares each way, a power of two. */
inline UnsignedInt plantAreaOrder( UnsignedInt side, UnsignedInt x, UnsignedInt y )
{
	UnsignedInt order = 0;
	for (UnsignedInt half = side / 2; half > 0; half /= 2)
	{
		const UnsignedInt right = (x & half) != 0 ? 1 : 0;
		const UnsignedInt up = (y & half) != 0 ? 1 : 0;
		order += half * half * ((3 * right) ^ up);
		if (up == 0)
		{
			if (right != 0)
			{
				x = side - 1 - x;
				y = side - 1 - y;
			}
			std::swap( x, y );
		}
	}
	return order;
}

/// The patch's box made large enough for this sphere too.
inline void growPlantPatch( PlantPatch &patch, const SphereClass &bounds )
{
	const Real reach = bounds.Radius + PLANT_BOX_SPARE;
	patch.box.MinCorner.Update_Min( Vector3( bounds.Center.X - reach, bounds.Center.Y - reach, bounds.Center.Z - reach ) );
	patch.box.MaxCorner.Update_Max( Vector3( bounds.Center.X + reach, bounds.Center.Y + reach, bounds.Center.Z + reach ) );
}

/** Lays the plants out, one area after the other, and as many to a buffer as fit in; an area that a buffer ends in goes on in the next one, as a
	* patch of its own.  FALSE when so many buffers do not hold them all: then there are no patches. */
inline Bool layPlantsByArea( std::vector<PlantPlace> &plants, std::vector<PlantPatch> &patches, Int vertexRoom, Int indexRoom, Int buffers )
{
	patches.clear();
	if (plants.empty())
		return TRUE;
	Real lowX = plants[0].bounds.Center.X, highX = lowX;
	Real lowY = plants[0].bounds.Center.Y, highY = lowY;
	for (const PlantPlace &place : plants)
	{
		lowX = WWMath::Min( lowX, place.bounds.Center.X );
		highX = WWMath::Max( highX, place.bounds.Center.X );
		lowY = WWMath::Min( lowY, place.bounds.Center.Y );
		highY = WWMath::Max( highY, place.bounds.Center.Y );
	}
	const UnsignedInt MOST_AREAS = 1024;			// each way
	UnsignedInt side = 1;
	while (side < MOST_AREAS && (Real)side * PLANT_AREA_SIZE <= WWMath::Max( highX - lowX, highY - lowY ))
		side *= 2;
	for (PlantPlace &place : plants)
	{
		const UnsignedInt x = (UnsignedInt)WWMath::Min( (place.bounds.Center.X - lowX) / PLANT_AREA_SIZE, (Real)(side - 1) );
		const UnsignedInt y = (UnsignedInt)WWMath::Min( (place.bounds.Center.Y - lowY) / PLANT_AREA_SIZE, (Real)(side - 1) );
		place.order = ((unsigned long long)plantAreaOrder( side, x, y ) << 33) | ((unsigned long long)(place.caster ? 0 : 1) << 32) | (UnsignedInt)place.plant;
	}
	std::sort( plants.begin(), plants.end(), []( const PlantPlace &a, const PlantPlace &b ) { return a.order < b.order; } );

	Int bufferNdx = 0;
	Int vertices = 0;
	Int indices = 0;
	unsigned long long area = 0;
	for (size_t p = 0; p < plants.size(); ++p)
	{
		PlantPlace &place = plants[p];
		Bool another = patches.empty() || place.order >> 33 != area;
		if (vertices + place.vertexCount > vertexRoom || indices + place.indexCount > indexRoom)
		{
			if (++bufferNdx >= buffers || place.vertexCount > vertexRoom || place.indexCount > indexRoom)
			{
				patches.clear();
				return FALSE;
			}
			vertices = 0;
			indices = 0;
			another = TRUE;
		}
		if (another)
		{
			area = place.order >> 33;
			PlantPatch patch;
			patch.bufferNdx = bufferNdx;
			patch.firstVertex = vertices;
			patch.firstPlant = (Int)p;
			patch.firstIndex[0] = patch.firstIndex[1] = patch.indexCount[0] = patch.indexCount[1] = 0;
			patch.vertexCount = patch.plantCount = patch.casters = 0;
			patch.box.MinCorner = patch.box.MaxCorner = place.bounds.Center;
			patch.tallest = 0.0f;
			patch.inView = TRUE;			// nobody has looked yet
			patch.inSun = FALSE;
			patch.plantsMoved = patch.plantsGone = FALSE;
			patches.push_back( patch );
		}
		PlantPatch &patch = patches.back();
		place.patch = (Int)patches.size() - 1;
		place.firstVertex = vertices;
		vertices += place.vertexCount;
		indices += place.indexCount;
		patch.vertexCount += place.vertexCount;
		patch.indexCount[ place.caster ? 0 : 1 ] += place.indexCount;
		patch.plantCount++;
		if (place.caster)
			patch.casters++;
		growPlantPatch( patch, place.bounds );
		patch.tallest = WWMath::Max( patch.tallest, place.bounds.Center.Z + place.bounds.Radius - place.foot );
	}

	// now that a buffer's patches are known: where in its indices each has its two stretches, and each plant its own
	for (size_t first = 0, end; first < patches.size(); first = end)
	{
		for (end = first; end < patches.size() && patches[end].bufferNdx == patches[first].bufferNdx; )
			++end;
		indices = 0;
		for (Int stretch = 0; stretch < 2; ++stretch)
		{
			for (size_t p = first; p < end; ++p)
			{
				patches[p].firstIndex[stretch] = indices;
				indices += patches[p].indexCount[stretch];
			}
		}
	}
	for (const PlantPatch &patch : patches)
	{
		Int next[2] = { patch.firstIndex[0], patch.firstIndex[1] };
		for (Int p = patch.firstPlant; p < patch.firstPlant + patch.plantCount; ++p)
		{
			Int &index = next[ plants[p].caster ? 0 : 1 ];
			plants[p].firstIndex = index;
			index += plants[p].indexCount;
		}
	}
	return TRUE;
}

/** Whether anything in the box, or anything that slides out of it along run, can be in the view.  run is how far, and which way, a shadow lies from
	* the top of the tallest plant, nothing where the plants' own shapes cast none.  onlySides: past the near and the far end counts as in view, as
	* shadowCanReachView has it.  It can let in what is not to be seen, never leave out what is. */
inline Bool plantsReachView( const FrustumClass &view, const MinMaxAABoxClass &bounds, const Vector3 &run, Bool onlySides )
{
	const AABoxClass box( bounds );
	for (Int side = onlySides ? 1 : 0; side <= (onlySides ? 4 : 5); ++side)
	{
		const PlaneClass &plane = view.Planes[ side ];
		const Real reach = fabsf( plane.N.X ) * box.Extent.X + fabsf( plane.N.Y ) * box.Extent.Y + fabsf( plane.N.Z ) * box.Extent.Z;
		const Real outside = Vector3::Dot_Product( plane.N, box.Center ) - plane.D - reach;
		if (outside > 0.0f && outside + Vector3::Dot_Product( plane.N, run ) > 0.0f)
			return FALSE;
	}
	return TRUE;
}

/** The sides of what a camera without perspective sees.  Its own frustum (CameraClass::Get_Frustum) opens with the distance as if it had one: the
	* sun's holds the whole map.  In the order of FrustumClass: near, the four sides, far. */
inline void sidesOfFlatView( const Matrix3D &camera, const Vector2 &low, const Vector2 &high, Real nearest, Real farthest, FrustumClass &view )
{
	const Vector3 right( camera[0][0], camera[1][0], camera[2][0] );
	const Vector3 up( camera[0][1], camera[1][1], camera[2][1] );
	const Vector3 back( camera[0][2], camera[1][2], camera[2][2] );
	const Vector3 eye( camera[0][3], camera[1][3], camera[2][3] );
	view.Planes[0].Set( back, Vector3::Dot_Product( back, eye ) - nearest );
	view.Planes[1].Set( up, Vector3::Dot_Product( up, eye ) + high.Y );
	view.Planes[2].Set( -right, -low.X - Vector3::Dot_Product( right, eye ) );
	view.Planes[3].Set( -up, -low.Y - Vector3::Dot_Product( up, eye ) );
	view.Planes[4].Set( right, Vector3::Dot_Product( right, eye ) + high.X );
	view.Planes[5].Set( -back, farthest - Vector3::Dot_Product( back, eye ) );
}

/** The draws of one buffer's patches: those with the mark `seen`, of the casters of shadows only or of all plants, one draw for as many as adjoin.
	* They are added to runs. */
inline void joinPlantPatches( const PlantPatch *patches, Int count, Bool PlantPatch::*seen, Bool onlyCasters, std::vector<PlantRun> &runs )
{
	const size_t first = runs.size();
	for (Int stretch = 0; stretch < (onlyCasters ? 1 : 2); ++stretch)
	{
		for (Int p = 0; p < count; ++p)
		{
			const PlantPatch &patch = patches[p];
			if (!(patch.*seen) || patch.indexCount[stretch] == 0)
				continue;
			if (runs.size() > first && runs.back().firstIndex + runs.back().indexCount == patch.firstIndex[stretch])
			{
				PlantRun &run = runs.back();
				const Int runEnd = run.firstVertex + run.vertexCount;
				const Int patchEnd = patch.firstVertex + patch.vertexCount;
				if (patch.firstVertex < run.firstVertex)
					run.firstVertex = patch.firstVertex;		// from the last patch's casters on to the first one's others
				run.vertexCount = (patchEnd > runEnd ? patchEnd : runEnd) - run.firstVertex;
				run.indexCount += patch.indexCount[stretch];
				continue;
			}
			const PlantRun run = { patch.firstIndex[stretch], patch.indexCount[stretch], patch.firstVertex, patch.vertexCount };
			runs.push_back( run );
		}
	}
}

#endif // __PLANT_AREAS_H_
