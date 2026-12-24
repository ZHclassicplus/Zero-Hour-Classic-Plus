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

// FILE: W3DVolumetricShadow.cpp ///////////////////////////////////////////////////////////
//
// Real time shadow volume representations
//
// Author: Colin Day, January 2001
// Adapted for W3D: Mark Wilczynski October 2001
//
//
///////////////////////////////////////////////////////////////////////////////
///@todo: Must cap shadow volumes if we ever allow camera inside the volumes.
///@todo: Find better way to determine when shadow volumes need updating - lights move, objects move.

// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
#include <assert.h>

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "always.h"
#include "GameClient/View.h"
#include "WW3D2/camera.h"
#include "WW3D2/light.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/hlod.h"
#include "WW3D2/mesh.h"
#include "WW3D2/meshmdl.h"
#include "Lib/BaseType.h"
#include "W3DDevice/GameClient/W3DGranny.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/W3DBridgeBuffer.h"
#include "W3DDevice/GameClient/W3DWater.h"
#include "GameLogic/PolygonTrigger.h"
#include "d3dx9math.h"
#include "Common/GlobalData.h"
#include "Common/DrawModule.h"
#include "W3DDevice/GameClient/W3DVolumetricShadow.h"
#include "W3DDevice/GameClient/W3DShadow.h"
#include "W3DDevice/GameClient/SunShadowCasterCull.h"
#include "WW3D2/statistics.h"
#include "Common/PerfTimer.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"		// (G144) OBJECT_PREFETCH
#include "WW3D2/dx8caps.h"
#include "GameClient/Drawable.h"
#include "wwshade/shdmesh.h"
#include "wwshade/shdsubmesh.h"
#include "WW3D2/camera.h"
#include "WW3D2/dx8renderer.h"
#include "WW3D2/dx11runtime.h"
#include "WW3D2/ffshader.h"
#include "WW3D2/sortingrenderer.h"
#include "GameClient/View.h"
#include "GameClient/Display.h"
#include "Platform/RenderTypes.h"
#include "Platform/SunShadow.h"
#include "Lib/Clock.h"		// Clock_Ticks: QueryPerformanceCounter on Windows, a monotonic clock elsewhere
#include "GameClient/ParticleSys.h"
#include "W3DDevice/GameClient/W3DParticleSys.h"
#include "W3DDevice/GameClient/Module/W3DModelDraw.h"
#include "Common/JobSystem.h"
#include "Common/SideJobs.h"		// (G233)
#include "Common/LogicThread.h"
#include <algorithm>
#include <atomic>
#include <cstddef>
#include <mutex>
#include <vector>
#include <emmintrin.h>		// (G331)
#include <memory>

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

// Global Variables and Functions /////////////////////////////////////////////

W3DVolumetricShadowManager	*TheW3DVolumetricShadowManager=NULL;
extern const FrustumClass *shadowCameraFrustum;	//defined in W3DShadow.

// The sphere a caster's shadow is reckoned from: the bind pose, or its parts as they stand now when
// its animation has carried it out of that pose (GLA 1's escape plane flies its whole takeoff in its
// bones, and cast nothing once the runway spot it stands on left the frame).
static SphereClass casterSphere(RenderObjClass *robj)
{
	SphereClass sphere = robj->Get_Bounding_Sphere();
	W3DModelDraw::getPosedBoundingSphere(robj, sphere);
	return sphere;
}

///////////////////////////////////////////////////////////////////////////////
// DEFINITIONS ////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

// when the change in angle from the object to the light source
// (represented in degrees in the first number below)
// is large enough the shadow info will be reconstructed
const Real cosAngleToCare = cos ((0.2 * PI) / 180.0);	//1.5 degree difference
#define MAX_SILHOUETTE_EDGES	1024	//maximum number of shadov volume sides or edges in silhoutte
#define	SHADOW_EXTRUSION_BUFFER	0.1f		//amount to extend shadow volume beyond what's required to hit ground.
#define AIRBORNE_UNIT_GROUND_DELTA 2.0f
#define MAX_SHADOW_LENGTH_SCALE_FACTOR	1.0f //amount shadow can extend beyond the objects normal bounding sphere
#define MAX_SHADOW_LENGTH_EXTRA_AIRBORNE_SCALE_FACTOR 1.5f	//scales MAX_SHADOW_LENGTH_SCALE_FACTOR a little more for flying units
#define MAX_EXTRUSION_LENGTH (512.0f*MAP_XY_FACTOR)	//maximum length of a shadow extrusion - assumed as 512x512 cell map for now.
#define MAX_SHADOW_EXTRUSION_UNDER_OBJECT_BEFORE_CLAMP	5.0f		//maximum amount that shadow can reach below object base (z-position) before we clamp it's length to reduce artifacts.
#define SHADOW_SAMPLING_INTERVAL (MAP_XY_FACTOR * 2.0f)				//stepsize along ray used to find lowest point on terrain within shadow's reach.
#define OVERHANGING_OBJECT_CLAMP_ANGLE	(80.0f/180.0f*PI)				//for objects that are right on a cliff edge, clamp light angle to cast a nearly vertical shadow.

// The sun's depth buffer and the box it covers.  2048 texels over 1800 world units is about one
// texel to the metre at the game's own scale, which is finer than the stencil edge it replaces.
// The box goes round the ground the tactical camera sees and is never narrower than that; it opens
// once a zoom or a tilt shows more (shadowMapHalfWidth), because at full zoom-out the top of the
// screen is about 1100 units past the look point and the ground there had no shadow at all.  The
// widest it goes is the cap below, 2.3 units a texel.
#define SHADOW_MAP_TEXELS 2048
#define SHADOW_MAP_HALF_WIDTH 900.0f
#define SHADOW_MAP_WIDEST_HALF_WIDTH 2400.0f
// The box grows in these steps, so the texel grid holds still while the zoom does.
#define SHADOW_MAP_HALF_WIDTH_STEP 64.0f
// How far the box stays past the frame's ground: the filter at its widest reads about 16 units beside
// a pixel, and a read off the map's edge would smear its last texel along the frame's corner.
#define SHADOW_MAP_FIT_MARGIN 32.0f
// How far above the highest ground the frame's receivers reach: a roof at the bottom of the frame is
// nearer the camera than the ground under it, and past the box it would read as a lit strip.
#define SHADOW_MAP_RECEIVER_HEADROOM 150.0f
#define SHADOW_MAP_SUN_DISTANCE 2000.0f
#define SHADOW_MAP_NEAR_CLIP 10.0f
#define SHADOW_MAP_FAR_CLIP 4000.0f
// The console's freecam can look across the whole map at once, so its box is the whole map rather
// than the ground around a look point, and the map is four times as wide to keep the texels about
// the size they are at the usual zoom: a 6000 unit map is a box about 8500 across, a unit a texel.
// 8192 square at 32 bits is 256 MB of video memory while the freecam flies; a device that refuses
// it gets the usual 2048 over the same box, coarser.  Aircraft fly up to this far above the highest
// ground and still have to be inside the box's depth.
#define SHADOW_MAP_WHOLE_MAP_TEXELS 8192
#define SHADOW_MAP_WHOLE_MAP_HEADROOM 600.0f
#define SHADOW_MAP_WHOLE_MAP_DEPTH_MARGIN 200.0f
// How far a surface has to be behind what the map holds before it counts as shadowed, how dark a
// fully blocked pixel goes, and how far the filter reaches in texels.  The first is the one that
// decides between a surface shadowing itself in stripes and a shadow lifting off its own caster.
#define SHADOW_MAP_DEPTH_BIAS 0.0015f
// How far a bridge deck is pushed back in the map, in multiples of its own depth slope across one
// texel.  The decks are the one caster drawn with both faces, so this is their only guard against
// shadowing themselves.
#define SHADOW_MAP_BRIDGE_SLOPE_BIAS 2.0f
// 0.55 was picked on a frame with one base in it; over fourteen buildings a wide shadow on the
// ground read at a quarter of the sunlit sand, black in front of every wall, and the owner took
// 0.45 from three panels of the same base on 2026-09-21.
#define SHADOW_MAP_STRENGTH 0.45f
// The Reforged lighting style moves light from the ambient to the sun, and a shadow is the share
// the sun brought: on the rebalanced maps sun over sun plus ambient comes out 0.6 to 0.7 by day
// and by night alike.  Held short of that and of the 0.55 found black in front of every wall.
#define SHADOW_MAP_REFORGED_STRENGTH 0.52f
// How wide the filter may open and how narrow it stays on the ground, in texels of the map, and how
// much penumbra a unit of gap between a caster and what its shadow falls on is worth.  The last is
// the number the whole picture turns on: a tank's tracks are on the ground and keep a hard edge, a
// helicopter twenty metres up spreads.  It is not the sun's own half degree, which at this scale
// would be under a pixel; it is what the sky filling a shadow back in looks like.  It was 0.04,
// chosen on a frame of tanks, and a Comanche hovering 150 units up then cast nothing at all: the
// filter spread a fuselage four units wide over fourteen.  At 0.01 its blades read as a star.
#define SHADOW_MAP_WIDEST_TEXELS 9.0f
#define SHADOW_MAP_NARROWEST_TEXELS 0.9f
#define SHADOW_MAP_PENUMBRA_PER_UNIT 0.01f
#define SHADOW_MAP_SKY_FILL 0.12f
// The smoke in the sun's light.  The strength is how dark the thickest cloud leaves the ground and
// the smoke behind it, under the solid casters' 0.45 because the sky still lights the ground under a
// cloud and the smoke itself scatters some of the sun on; it held up on Golden Oasis on 2026-10-03.
// How thick each particle is to the sun is particleSunMapOpticalDepth's, and how a particle shades
// itself is the backend's (SMOKE_SELF_SHADOW_* in dx11backend.cpp).
#define SMOKE_SHADOW_STRENGTH 0.4f

// Whether the sun's map took this frame.  The volumes read it to know whether to stand down, and it
// is false on a machine with no Direct3D 11 device, which is what keeps that machine's shadows.


//#define SV_DEBUG
//#define SV_DEBUG_BOUNDS

struct SHADOW_STATIC_VOLUME_VERTEX	//vertex structure passed to D3D
{
		float x,y,z;
}; 
#define SHADOW_STATIC_VOLUME_FVF	D3DFVF_XYZ

#ifdef SV_DEBUG	//in debug mode, dynamic shadows are rendered with random diffuse color
	struct SHADOW_DYNAMIC_VOLUME_VERTEX	//vertex structure passed to D3D
	{
			float x,y,z;
			UnsignedInt diffuse;
	}; 
	#define SHADOW_DYNAMIC_VOLUME_FVF	D3DFVF_XYZ|D3DFVF_DIFFUSE
#else
	typedef struct SHADOW_STATIC_VOLUME_VERTEX	SHADOW_DYNAMIC_VOLUME_VERTEX;
	#define SHADOW_DYNAMIC_VOLUME_FVF	D3DFVF_XYZ
#endif

LPDIRECT3DVERTEXBUFFER9 shadowVertexBufferD3D=NULL;		///<D3D vertex buffer
LPDIRECT3DINDEXBUFFER9	shadowIndexBufferD3D=NULL;	///<D3D index buffer

//The Direct3D 11 copies of those two, null on a run without -dx11.  These buffers are made with
//CreateVertexBuffer straight on the device rather than through DX8VertexBufferClass, so they get
//none of the mirroring that class does and the twins are held here instead.  A write-only D3D9
//buffer cannot be read back, so the lock is redirected into the twin's own heap block and the
//unlock writes it into both - which is what DX11BufferLockClass is for.
DX11BufferTwinClass *shadowVertexTwin=NULL;
DX11BufferTwinClass *shadowIndexTwin=NULL;
int nShadowVertsInBuf=0;	//model vetices in vertex buffer
int nShadowStartBatchVertex=0;
int nShadowIndicesInBuf=0;	//model vetices in vertex buffer
int nShadowStartBatchIndex=0;
int SHADOW_VERTEX_SIZE=4096;
int SHADOW_INDEX_SIZE=8192;

//Rough bounding box around visible portion of the terrain
//useful for quick culling
static Real bcX;
static Real bcY;
static Real bcZ;
static Real beX;
static Real beY;
static Real beZ;

static LPDIRECT3DVERTEXBUFFER9 lastActiveVertexBuffer=NULL;

/** A simple structure to hold random geometry (vertices, polygons, etc.).  We'll use this
* to store shadow volumes. */
struct Geometry
{
	enum VisibleState {
		STATE_UNKNOWN = CollisionMath::BOTH,
		STATE_VISIBLE = CollisionMath::INSIDE,
		STATE_INVISIBLE = CollisionMath::OUTSIDE,
	};

	Geometry(void) : m_verts(NULL),m_indices(NULL),m_numPolygon(0),m_numVertex(0),m_flags(0) {}
	~Geometry(void) { Release();}

	Int Create( Int numVertices, Int numPolygons )
	{
		if (numVertices)
			if((m_verts=NEW Vector3[numVertices]) == 0)
				return FALSE;
		if (numPolygons)
			if((m_indices=NEW UnsignedShort[numPolygons*3]) == 0)
				return FALSE;
		m_numPolygon=numPolygons;
		m_numVertex=numVertices;
		m_numActivePolygon=0;
		m_numActiveVertex=0;
		return TRUE;
	}
	void Release(void)
	{	if (m_verts)
		{	delete [] m_verts;
			m_verts=NULL;
		}
		if (m_indices)
		{	delete [] m_indices;
			m_indices=NULL;
		}
		m_numActivePolygon=m_numPolygon=0;
		m_numActiveVertex=m_numVertex=0;
	}
	Int GetFlags (void) { return m_flags;}
	void SetFlags (Int flags) { m_flags = flags;}
	Int GetNumPolygon (void) { return m_numPolygon;}
	Int GetNumVertex (void)	{ return m_numVertex;}
	Int GetNumActivePolygon (void) { return m_numActivePolygon;}
	Int GetNumActiveVertex (void)	{ return m_numActiveVertex;}
	Int SetNumActivePolygon (Int numPolygons) { return m_numActivePolygon=numPolygons;}
	Int SetNumActiveVertex (Int numVertices)	{ return m_numActiveVertex=numVertices;}
	UnsignedShort *GetPolygonIndex (long dwPolyId, short *psIndexList) const
	{
		*psIndexList++ = m_indices[dwPolyId*3];
		*psIndexList++ = m_indices[dwPolyId*3+1];
		*psIndexList++ = m_indices[dwPolyId*3+2];
		return &m_indices[dwPolyId];
	}
	Int SetPolygonIndex (long dwPolyId, short *psIndexList)
	{
		m_indices[dwPolyId*3]=psIndexList[0];
		m_indices[dwPolyId*3+1]=psIndexList[1];
		m_indices[dwPolyId*3+2]=psIndexList[2];
		return 3;
	}
	Vector3 *GetVertex (int dwVertId)
	{
		return &m_verts[dwVertId];
	}
	const Vector3 *SetVertex (int dwVertId, const Vector3 *pvVertex)
	{
		m_verts[dwVertId]=*pvVertex;
		return 	pvVertex;
	}
	///Find a vertex within given range
	Int	FindVertexInRange (Int start, Int end, Vector3 *pvVertex)
	{
		for (Int i=start; i<end; i++)
		{
			if ((m_verts[i]-*pvVertex).Length2() == 0)
				return i;
		}
		return -1;
	}

	AABoxClass &getBoundingBox(void) {return m_boundingBox;}
	void	setBoundingBox(const AABoxClass &box)	{m_boundingBox=box;}
	void	setBoundingSphere(const SphereClass &sphere) {m_boundingSphere=sphere;}
	SphereClass &getBoundingSphere(void) {return m_boundingSphere;}
	void	setVisibleState(VisibleState state)	{m_visibleState=state;}
	VisibleState	getVisibleState(void) {return m_visibleState;}

private:
	Vector3	*m_verts;
	UnsignedShort *m_indices;
	Int m_numPolygon;
	Int m_numVertex;
	Int m_numActivePolygon;	///<number of polygons filled with valid data
	Int m_numActiveVertex;		///<number of vertices filled with valid data
	Int	m_flags;				///<geometry attribute flags - static vs. dynamic, etc.
	AABoxClass m_boundingBox;	///<object space bounding box of shadow volume
	SphereClass m_boundingSphere;	///<object space bounding sphere of shadow volume
	VisibleState	m_visibleState;		///<flag if this geometry was visible in this frame.
};

// CONST //////////////////////////////////////////////////////////////////////
const Int MAX_POLYGON_NEIGHBORS = 3;  // we use nothing but triangles for 
																			// geometry polygons so we have at 
																			// most 3 neighbors
const Int NO_NEIGHBOR = -1;  // entry value for neighbor when there isn't one

const Byte POLY_VISIBLE	  = 0x01;  // polygon is visible from light
const Byte POLY_PROCESSED = 0x02;  // this poly has been processed

// STRUCT /////////////////////////////////////////////////////////////////////

// NeighborEdge ---------------------------------------------------------------
typedef struct _NeighborEdge
{

	Short neighborIndex;  // index of polygon who is our neighbor, if there is
												// not a neighbor it contains NO_NEIGHBOR
	Short neighborEdgeIndex[ 2 ];  // the two vertex indices that represent the
																 // shared edge

} NeighborEdge;

// PolygonNeighbor ------------------------------------------------------------
struct  PolyNeighbor
{

	Short myIndex;  // our polygon index so we know who we are
	Byte status;  // status flags used when processing neighbors
	NeighborEdge neighbor[ MAX_POLYGON_NEIGHBORS ];

};

/**This class holds original mesh specific data and geometry.  The meshes stored in this
class have been cleaned to remove replicated vertices and also cache mesh data needed for
faster silhouette computation.  A model can contain many meshes for which we need to store
separate data so they can move relative to each other.*/
class W3DShadowGeometryMesh
{
	//for the sake of speed, give direct access to classes that need this data.
	friend class W3DShadowGeometry;
	friend class W3DVolumetricShadow;
	friend class W3DVolumetricShadowManager;		// (G234)
	friend Bool storeSunShape( W3DShadowGeometry *geometry, RenderObjClass *caster );
	friend Bool markSunGiant( W3DShadowGeometry *geometry, RenderObjClass *caster, const struct SunShadowCasterCull &cull, struct SunLook &look );	///< (G399)
	friend void layOutSunBlocks( W3DShadowGeometry *geometry, RenderObjClass *caster );
	
public:
	W3DShadowGeometryMesh( void );
#ifdef DO_TERRAIN_SHADOW_VOLUMES
	virtual
#endif
	~W3DShadowGeometryMesh( void );

	/// @todo: Cache/Store face normals someplace so they are not recomputed when lights move.
	const Vector3& GetPolygonNormal(long dwPolyNormId) const
	{
		if (m_posedNormals)
			return m_posedNormals[dwPolyNormId];	//skin: normals rebuilt from this frame's pose
		WWASSERT(m_polygonNormals);
		return m_polygonNormals[dwPolyNormId];
	}
	int GetNumPolygon (void) const {return m_numPolygons;}
	/// given loaded geometry this builds the polygon neighbor information
	void buildPolygonNeighbors( void );
	void buildPolygonNormals(void)
	{
		if (!m_polygonNormals)
		{	//need to allocate storage
			Vector3 *tempVec = NEW Vector3[m_numPolygons];
			for (int i=0; i<m_numPolygons; i++)
			{
				buildPolygonNormal(i,&tempVec[i]);
			}
			m_polygonNormals = tempVec;
		}
	}
protected:
	Vector3 *buildPolygonNormal (long dwPolyNormId, Vector3 *pvNorm) const
	{
		if (m_polygonNormals)
			return &(*pvNorm=m_polygonNormals[dwPolyNormId]);
		short indexList[3];
//		Vector3 vertexList[3];
		//get vertex indices for this polygon
		GetPolygonIndex(dwPolyNormId,indexList);
		//get the vertices	
//		GetVertex(indexList[0],&vertexList[0]);
//		GetVertex(indexList[1],&vertexList[1]);
//		GetVertex(indexList[2],&vertexList[2]);
		const Vector3& v0=GetVertex(indexList[0]);
		const Vector3& v1=GetVertex(indexList[1]);
		const Vector3& v2=GetVertex(indexList[2]);

		//compute triangle normal by crossing 2 edges
		Vector3 edge1=v1-v0;
		Vector3 edge2=v1-v2;
#ifdef ALLOW_TEMPORARIES
		*pvNorm=Vector3::Cross_Product(edge2,edge1);
		pvNorm->Normalize();
#else
		Vector3::Normalized_Cross_Product(edge2,edge1, pvNorm);
#endif
		return pvNorm;
	}

	/// creating and deleting storage for the polygon neighbors
	Bool allocateNeighbors( Int numPolys );
	void deleteNeighbors( void );

	// geometry shadow data access
	PolyNeighbor *GetPolyNeighbor( Int polyIndex );
	int GetNumVertex (void)	const {	return m_numVerts;}
	///Get indices to the 3 vertices of this face.
#ifdef DO_TERRAIN_SHADOW_VOLUMES
	virtual
#endif
	void GetPolygonIndex (long dwPolyId, short *psIndexList) const
	{	const TriIndex *polyi=&m_polygons[dwPolyId];
		*psIndexList++ = m_parentVerts[polyi->I];
		*psIndexList++ = m_parentVerts[polyi->J];
		*psIndexList++ = m_parentVerts[polyi->K];
	}
#ifdef DO_TERRAIN_SHADOW_VOLUMES
	virtual
#endif
	const Vector3& GetVertex (int dwVertId) const
	{
		if (m_posedVerts)
			return m_posedVerts[dwVertId];	//skin: this frame's deformed vertices
		return m_verts[dwVertId];
	}

	Bool isSkin (void) const { return m_isSkin;}
	Int getNumSourceVerts (void) const { return m_numSourceVerts;}
	/**Point the vertex and face normal accessors at externally owned, per-frame data.  Used while a
	skinned mesh's silhouette and shadow volume are built; cleared again right after.*/
	void setPosedData (const Vector3 *verts, const Vector3 *normals)
	{	m_posedVerts = verts;
		m_posedNormals = normals;
	}

	MeshClass *m_mesh;	///< W3D mesh for this geometry
	Int m_meshRobjIndex;	///<index of this mesh within hlod robj
	const Vector3	*m_verts;		///<array of vertices
	Vector3	*m_polygonNormals;	///<array of face normals
	Int m_numVerts;	 ///< number of actual vertices after duplicates are removed.
	Int m_numPolygons; ///<number of polygons in source geometry
	const TriIndex	*m_polygons;	///<array of 3 vertex indices per face
	UnsignedShort *m_parentVerts;	///<array of parent vertex indices for each vertex.
	/// the neighbor info indexed by polygon id
	PolyNeighbor *m_polyNeighbors;
	Int m_numPolyNeighbors;  // length of m_polyNeighbors and the number of polygons
							 // in our current geometry.
	W3DShadowGeometry *m_parentGeometry; // mesh hierarchy containing this mesh.
	Bool m_isSkin;	///<mesh deforms with the skeleton, so its silhouette must be rebuilt from the current pose.
	Int m_numSourceVerts;	///<vertex count before duplicates were merged - the range m_parentVerts indexes into.
	const Vector3 *m_posedVerts;	///<this frame's deformed vertices, NULL unless a skin is being updated.
	const Vector3 *m_posedNormals;	///<face normals matching m_posedVerts, NULL unless a skin is being updated.

	UnsignedInt m_sunBlock;	///< (G234) the first of its blocks among its model's, W3DShadowGeometry::m_sunBlocks
	Bool m_sunOnly;					///< (G397) too many points for a volume: it casts in the sun's picture and in no other way
	UnsignedInt m_sunBoneFirst;	///< (G398) a skin's: the bones its points hang on, W3DShadowGeometry::m_sunBones from here,
	UnsignedInt m_sunBoneCount;	///< so many, a block apiece

};	//end of meshInfo

#ifdef DO_TERRAIN_SHADOW_VOLUMES

//Custom version of W3DShadowGeometryMesh for meshes stored as heightmap
class W3DShadowGeometryHeightmapMesh : public W3DShadowGeometryMesh
{

public:
	virtual int GetPolygonIndex (long dwPolyId, short *psIndexList) const;
	virtual Vector3 *GetVertex (int dwVertId, Vector3 *pvVertex);
	W3DShadowGeometryHeightmapMesh(void) : m_patchOriginX(0),m_patchOriginY(0) { }
	void setPatchOrigin(Int x, Int y) {m_patchOriginX=x; m_patchOriginY=y;}
	void getPatchOrigin(Int *x, Int *y) {*x=m_patchOriginX; *y=m_patchOriginY;}
	void setPatchSize(Int size)	{m_width=size; m_numPolygons=(size-1)*(size-1)*2;}
	Int getPatchSize(void)	{return m_width;}

	protected:

		Int m_heightmapPitch;	///<width of full heightmap of which this mesh is a sub-rectangle
		Int m_width;			///<patch width
		Int m_patchOriginX;		///<location of patch within parent heightmap
		Int m_patchOriginY;		///<location of patch within parent heightmap
};

int W3DShadowGeometryHeightmapMesh::GetPolygonIndex (long dwPolyId, short *psIndexList) const
{
	//Find top left vertex of cell containing polygon
	WorldHeightMap *map=NULL;
	if (TheTerrainRenderObject)
		map=TheTerrainRenderObject->getMap();
	if (!map)
		return 0;

	Int row=dwPolyId/((m_width-1)<<1);
	Int column=(dwPolyId>>1)-row*((m_width-1));

#ifdef FLIP_TRIANGLES
	UnsignedByte alpha[4];
	float UA[4], VA[4];
	Bool flipForBlend;
	map->getAlphaUVData(column+m_patchOriginX, row+m_patchOriginY, UA, VA, alpha, &flipForBlend, false);
	if (flipForBlend)
	{
		if (dwPolyId &1)
		{	psIndexList[0]=row*m_width+column+1;
			psIndexList[1]=(row+1)*m_width+column+1;
			psIndexList[2]=(row+1)*m_width+column;
		}
		else
		{	psIndexList[0]=row*m_width+column;
			psIndexList[1]=row*m_width+column+1;
			psIndexList[2]=(row+1)*m_width+column;
		}
	}
	else
#endif
	{	if (dwPolyId &1)
		{	psIndexList[0]=row*m_width+column;
			psIndexList[1]=row*m_width+column+1;
			psIndexList[2]=(row+1)*m_width+column+1;
		}
		else
		{	psIndexList[0]=row*m_width+column;
			psIndexList[1]=(row+1)*m_width+column+1;
			psIndexList[2]=(row+1)*m_width+column;
		}
	}

	return 3;
}

Vector3 *W3DShadowGeometryHeightmapMesh::GetVertex (int dwVertId, Vector3 *pvVertex)
{
	WorldHeightMap *map=NULL;

	if (TheTerrainRenderObject)
		map=TheTerrainRenderObject->getMap();

	if (!map)
		return NULL;

	Int row=dwVertId/m_width;
	Int column=dwVertId-row*m_width;

	HeightSampleType *data=map->getDataPtr();
	pvVertex->X=(m_patchOriginX+column)*MAP_XY_FACTOR;
	pvVertex->Y=(m_patchOriginY+row)*MAP_XY_FACTOR;
	pvVertex->Z=(Real)data[(m_patchOriginX+column)+(m_patchOriginY+row)*map->getXExtent()]*MAP_HEIGHT_SCALE;

	return pvVertex;
}

Bool isPatchShadowed(W3DShadowGeometryHeightmapMesh	*hm_mesh)
{
	WorldHeightMap *map=NULL;
	Short poly[ 3 ];
	Vector3 vertex;
	Vector3 normal,lightVector;
	Int firstVisible=0;
	Int testVisible;

	if (TheTerrainRenderObject)
		map=TheTerrainRenderObject->getMap();

	if (!map)
		return NULL;

	hm_mesh->buildPolygonNormal( 0, &normal );

	// get the vertex indices at this polygon
	hm_mesh->GetPolygonIndex( 0, poly, 3 );

	//
	// find out "lightVector" to this polygon
	//
	// since our light source could be very close to the object and that
	// would change the shadow we are going to say that the light vector
	// is from the light position to one of the vertices in the polygon.
	// To be more correct we should use the center of the polygon but
	// this is a good approximation ... an ever broader approximation that
	// we could use would be the object center
	//
	hm_mesh->GetVertex( poly[ 0 ], &vertex );
	lightVector= vertex - LightPosWorld[0];

	//
	// dot the light vector with the normal of the polygon to see if the
	// poly is visible from this location
	//
	if( Vector3::Dot_Product( lightVector, normal ) < 0.0f )
		firstVisible=1;

	for (Int i=1; i<hm_mesh->GetNumPolygon(); i++)
	{
		hm_mesh->buildPolygonNormal( i, &normal );

		// get the vertex indices at this polygon
		hm_mesh->GetPolygonIndex( i, poly, 3 );

		//
		// find out "lightVector" to this polygon
		//
		// since our light source could be very close to the object and that
		// would change the shadow we are going to say that the light vector
		// is from the light position to one of the vertices in the polygon.
		// To be more correct we should use the center of the polygon but
		// this is a good approximation ... an ever broader approximation that
		// we could use would be the object center
		//
		hm_mesh->GetVertex( poly[ 0 ], &vertex );
		lightVector= vertex - LightPosWorld[0];

		//
		// dot the light vector with the normal of the polygon to see if the
		// poly is visible from this location
		//
		testVisible=0;
		if( Vector3::Dot_Product( lightVector, normal ) < 0.0f )
			testVisible=1;

//		if (testVisible ^ firstVisible)
//			return TRUE;	//found polys facing different directions to sun, will cast shadow
		if (!testVisible)
			return TRUE;	//some part of mesh not facing light, so it could cast a shadow
	}
	return FALSE;
}

#define SV_MAX_TERRAIN_MESHES	16

static W3DShadowGeometryHeightmapMesh terrainMeshes[SV_MAX_TERRAIN_MESHES];
static Int numTerrainMeshes=0;

void W3DVolumetricShadowManager::loadTerrainShadows(void)
{
	WorldHeightMap *map=NULL;
	Int patchSize=3;

	if (TheTerrainRenderObject)
		map=TheTerrainRenderObject->getMap();

	if (!map)
		return;

	for (Int y=0; y<map->getYExtent(); y += patchSize-1)
	{
		for (Int x=0; x<map->getXExtent(); x += patchSize-1)
		{
			W3DShadowGeometryHeightmapMesh	*hm_mesh=&terrainMeshes[numTerrainMeshes];
			hm_mesh->setPatchOrigin(x,y);
			hm_mesh->setPatchSize(patchSize);

			if(isPatchShadowed(hm_mesh))
			{	//some polygons in this patch cast shadows, need to generate a mesh
//				hm_mesh->buildPolygonNeighbors();
				numTerrainMeshes++;
			}
		}
	}

/*	W3DShadowGeometryHeightmapMesh	hm_mesh;
	short indexList[3];
	Vector3 vertexList[3];
*/
/*	W3DShadow *shadow = NEW W3DShadow;
	// add to our shadow list through the shadow next links
	shadow->m_next = m_shadowList;
	m_shadowList = shadow;	
*/
}

#endif //DO_TERRAIN_SHADOW_VOLUMES

/** This class will wrap any shadow casting geometry with additional
data needed for efficient shadow volume generation.  The W3DVolumetricShadowManager
will allocate these structures and hash them for quick re-use on other
models sharing the same geometry.*/
class W3DShadowGeometry : public RefCountClass, public	HashableClass
{

	public:

		W3DShadowGeometry( void ) : m_sunBlocks(0), m_sunPivots(0), m_sunShapeGeneration(0), m_sunFirstVertex(0), m_sunFirstIndex(0),
			m_sunIndexCount(0), m_sunPicture(0) { };
		~W3DShadowGeometry( void ) { };

		virtual	const char * Get_Key( void )	{ return m_namebuf;	}

		Int init (RenderObjClass *robj);
		Int initFromHLOD (RenderObjClass *robj);	///<initialize the geometry from a W3D HLOD object.
		Int initFromMesh (RenderObjClass *robj);///<initialize the geometry from a W3D Mesh object.

		const char *		Get_Name(void) const	{ return m_namebuf;}
		void				Set_Name(const char *name)
		{	memset(m_namebuf,0,sizeof(m_namebuf));	//pad with zero so always ends with null character.
			strncpy(m_namebuf,name,sizeof(m_namebuf)-1);
		}
		Int					getMeshCount(void)	{ return m_meshCount;}
		W3DShadowGeometryMesh	*getMesh(Int index)	{ return &m_meshList[index];}

		
		int GetNumTotalVertex (void)	{	return m_numTotalsVerts;}	///<total number of vertices in all meshes of this geometry

		/* (G398) The menu's own great models, a city's people or an airport's hall, whose volumes would cost more than all else in the picture
			 and more memory than there is: there they cast in the sun's picture and in no other way. */
		Bool tooMuchForVolumes( void )
		{
			enum { MOST_POINTS_IN_THE_MENU = 4096 };
			if (!TheGameLogic->isInShellGame())
				return FALSE;
			Int points = 0;
			for (Int i = 0; i < m_meshCount; ++i)
				points += m_meshList[ i ].m_numSourceVerts;
			return points > MOST_POINTS_IN_THE_MENU;
		}

		/* (G234) The model as the sun draws it (W3DVolumetricShadow.cpp, "The shadows from the sun's picture"): the blocks that place its
			 points, one a rigid mesh and one a bone for a skin, its shape in the card's store, and this picture's run of its places. */
		UnsignedInt m_sunBlocks;						///< nought until a caster of it was seen
		UnsignedInt m_sunPivots;						///< its skeleton's bones, where it has a skin
		UnsignedInt m_sunShapeGeneration;		///< the store's generation it went in under, nought before it did
		UnsignedInt m_sunFirstVertex;
		UnsignedInt m_sunFirstIndex;
		UnsignedInt m_sunIndexCount;
		UnsignedInt m_sunPicture;						///< the last picture that had one of it
		Int m_sunRun[ DX11_SUN_AIMS ];			///< its casters' run in each sun's picture, -1: none
		std::vector<UnsignedShort> m_sunBones;	///< (G398) the bones its skins' points hang on, one skin's after the other's

	private:

		char m_namebuf[2*W3D_NAME_LEN];	///<name of model hierarchy

		W3DShadowGeometryMesh m_meshList[MAX_SHADOW_CASTER_MESHES]; ///<collection of meshes for this geometry.
		Int m_meshCount;							///<number of meshes in hierarchy
		Int m_numTotalsVerts;						///<number of verts in entire hierarchy
};
  
#define MAX_SHADOW_VOLUME_VERTS 16384
#define MAX_SHADOW_MESH_VERTS 0xffff		///< (G397) of a mesh the sun's picture alone may draw; past that a vertex has no number in 16 bits

/* (G397, 2026-12-23) Which of a mesh's points lie on the very place of an earlier one: parent[i] is the first there, itself if it is.
	 Every point was held against every other, which is a hundredth of a second for a tank and two for an airport's hall; the first at each
	 place is found by the place now, and it is the same one.  Returns how many places there are. */
static Int weldSamePlaces( const Vector3 *verts, Int count, UnsignedShort *parent )
{
	UnsignedInt size = 64;
	while (size < (UnsignedInt)count * 2)
		size *= 2;
	std::vector<Int> first( size, -1 );
	Int places = 0;
	for (Int i = 0; i < count; ++i)
	{
		const Real at[ 3 ] = { verts[ i ].X + 0.0f, verts[ i ].Y + 0.0f, verts[ i ].Z + 0.0f };		// no minus nought
		UnsignedInt bits[ 3 ];
		memcpy( bits, at, sizeof( bits ) );
		UnsignedInt slot = ( bits[ 0 ] * 73856093u ) ^ ( bits[ 1 ] * 19349663u ) ^ ( bits[ 2 ] * 83492791u );
		slot = ( slot ^ ( slot >> 15 ) ) & ( size - 1 );
		while (first[ slot ] >= 0 && (verts[ first[ slot ] ] - verts[ i ]).Length2() != 0)
			slot = ( slot + 1 ) & ( size - 1 );
		if (first[ slot ] < 0)
		{
			first[ slot ] = i;
			++places;
		}
		parent[ i ] = (UnsignedShort)first[ slot ];
	}
	return places;
}

Int W3DShadowGeometry::initFromHLOD(RenderObjClass *robj)
{
	HLodClass *hlod=(HLodClass *)robj;
	//locations of parent vertices inside the vertex array after duplicate
	//vertices are removed.
	std::vector<UnsignedShort> vertParent;

	Int i,newVertexCount;

	Int top = hlod->Get_LOD_Count()-1;
	W3DShadowGeometryMesh *geomMesh=&m_meshList[m_meshCount];

	m_numTotalsVerts=0;

	for (i = 0; i < hlod->Get_Lod_Model_Count(top); i++)
	{
		if (hlod->Peek_Lod_Model(top,i) && hlod->Peek_Lod_Model(top,i)->Class_ID() == RenderObjClass::CLASSID_MESH)
		{
			if (m_meshCount >= MAX_SHADOW_CASTER_MESHES)
			{	// (G372) the list is full: EA wrote on behind its end.  The model casts with what is in it.
				DEBUG_LOG(("SHADOWS: '%s' has more than %d meshes, the rest of them casts none\n", robj->Get_Name(), MAX_SHADOW_CASTER_MESHES));
				break;
			}

			geomMesh->m_mesh = (MeshClass *)hlod->Peek_Lod_Model(top,i);
			geomMesh->m_meshRobjIndex=i;

//			if (!geomMesh->m_mesh->Peek_Model()->Get_Flag(MeshGeometryClass::CAST_SHADOW))
//				continue; // CNC3 (gth) Only cast shadows from meshes with the shadow flag ENABLED!

			if ((geomMesh->m_mesh->Is_Alpha() || geomMesh->m_mesh->Is_Translucent()) && !geomMesh->m_mesh->Peek_Model()->Get_Flag(MeshGeometryClass::CAST_SHADOW))
				continue; //transparent meshes that don't have forced shadows will not cast volumetric shadows
			// CNC3 (gth) skin meshes should never cast a volumetric shadow
			if (geomMesh->m_mesh->Peek_Model()->Get_Flag(MeshGeometryClass::SKIN)) 
				continue;

			MeshModelClass *mm = geomMesh->m_mesh->Peek_Model();
			geomMesh->m_numVerts=mm->Get_Vertex_Count();
			geomMesh->m_numSourceVerts=geomMesh->m_numVerts;
			geomMesh->m_verts=mm->Get_Vertex_Array();
			geomMesh->m_numPolygons=mm->Get_Polygon_Count();
			geomMesh->m_polygons=mm->Get_Polygon_Array();

			if (geomMesh->m_numVerts > MAX_SHADOW_MESH_VERTS)
				return FALSE;	//too many vertices to process
			geomMesh->m_sunOnly = geomMesh->m_numVerts > MAX_SHADOW_VOLUME_VERTS;		// (G397)

			vertParent.resize( geomMesh->m_numVerts > 0 ? geomMesh->m_numVerts : 1 );		// (G397)
			newVertexCount = weldSamePlaces( geomMesh->m_verts, geomMesh->m_numVerts, &vertParent[ 0 ] );
			geomMesh->m_parentVerts = NEW UnsignedShort[geomMesh->m_numVerts];
			memcpy(geomMesh->m_parentVerts,&vertParent[0],sizeof(UnsignedShort)*geomMesh->m_numVerts);
			geomMesh->m_numVerts=newVertexCount;	//adjust actual vertex count to ignore duplicates
			m_numTotalsVerts += newVertexCount;
			geomMesh->m_parentGeometry = this;

			// build our neighboring polygon information
//			geomMesh->buildPolygonNeighbors();
			
			geomMesh++;
			m_meshCount++;
		}

		
// ponytail: off, because wwshade is not built (no .dsp ever linked wwshade.lib
// either, and its bump shaders need the missing shdpp/NVASM tools).  ShdMeshClass
// is the only thing that returns CLASSID_SHDMESH, so with wwshade absent this test
// can never be true - keeping it on only costs two unresolved externals at link.
// Turn it back to 1 the day wwshade builds.
#if (0) //(cnc3)(gth) Support for ShaderMeshes!
// I'm coding this as a completely independent block rather than re-factoring the code above
// because it will probably save us pain in future merges.
		if (hlod->Peek_Lod_Model(top,i) && hlod->Peek_Lod_Model(top,i)->Class_ID() == RenderObjClass::CLASSID_SHDMESH)
		{
			DEBUG_ASSERTCRASH(m_meshCount < MAX_SHADOW_CASTER_MESHES, ("Too many shadow sub-meshes"));

			ShdMeshClass * shd_mesh = (ShdMeshClass *)hlod->Peek_Lod_Model(top,i);

			for (int sub_mesh_index=0; sub_mesh_index < shd_mesh->Get_Sub_Mesh_Count(); sub_mesh_index++) {
				ShdSubMeshClass * sub_mesh = shd_mesh->Peek_Sub_Mesh(sub_mesh_index);

				if (!sub_mesh->Get_Flag(MeshGeometryClass::CAST_SHADOW))
					continue; // CNC3 (gth) Only cast shadows from meshes with the shadow flag ENABLED!

				//transparent meshes that don't have forced shadows will not cast volumetric shadows
				if (shd_mesh->Is_Translucent() && !sub_mesh->Get_Flag(MeshGeometryClass::CAST_SHADOW))
					continue; 

				// skin meshes should never cast a volumetric shadow
				if (sub_mesh->Get_Flag(MeshGeometryClass::SKIN)) 
					continue;

				geomMesh->m_mesh = NULL; //hope this doesn't cause problems!
				geomMesh->m_meshRobjIndex=i;

				// Count the polygons and vertices 
				geomMesh->m_numVerts = sub_mesh->Get_Vertex_Count();
				geomMesh->m_numPolygons = sub_mesh->Get_Polygon_Count();

				geomMesh->m_verts=sub_mesh->Get_Vertex_Array();
				geomMesh->m_polygons=sub_mesh->Get_Polygon_Array();

				if (geomMesh->m_numVerts > MAX_SHADOW_MESH_VERTS)
					return FALSE;	//too many vertices to process
				geomMesh->m_sunOnly = geomMesh->m_numVerts > MAX_SHADOW_VOLUME_VERTS;		// (G397)

				vertParent.resize( geomMesh->m_numVerts > 0 ? geomMesh->m_numVerts : 1 );		// (G397)
				newVertexCount = weldSamePlaces( geomMesh->m_verts, geomMesh->m_numVerts, &vertParent[ 0 ] );
				geomMesh->m_parentVerts = new UnsignedShort[geomMesh->m_numVerts];
				memcpy(geomMesh->m_parentVerts,&vertParent[0],sizeof(UnsignedShort)*geomMesh->m_numVerts);
				geomMesh->m_numVerts=newVertexCount;	//adjust actual vertex count to ignore duplicates
				m_numTotalsVerts += newVertexCount;
				geomMesh->m_parentGeometry = this;

				// build our neighboring polygon information
//				geomMesh->buildPolygonNeighbors();
				
				geomMesh++;
				m_meshCount++;

			}
		}
#endif //(cnc3)(gth) Support for ShaderMeshes!
	
	}
	
	//Second pass: the skinned meshes the loop above deliberately skipped.  Their vertices move with
	//the skeleton, so the silhouette has to be rebuilt from the posed vertices every frame instead of
	//once here - but the topology (polygons, neighbors, welded vertex indices) never changes, so it is
	//shared exactly like a rigid mesh's.  These are taken from the top LOD, the full model, like the
	//rigid ones above, because that is the LOD updateVolumes() and RenderVolume() fetch the live mesh
	//from, and Get_Deformed_Vertices() must be called on the same mesh the indices were built from.
	if (TheGlobalData && TheGlobalData->m_useShadowVolumesForSkins)
	{
		for (i = 0; i < hlod->Get_Lod_Model_Count(top); i++)
		{
			RenderObjClass *lodModel=hlod->Peek_Lod_Model(top,i);

			if (!lodModel || lodModel->Class_ID() != RenderObjClass::CLASSID_MESH)
				continue;

			MeshClass *skinMesh=(MeshClass *)lodModel;

			if (!skinMesh->Peek_Model()->Get_Flag(MeshGeometryClass::SKIN))
				continue;	//rigid meshes were handled above

			if ((skinMesh->Is_Alpha() || skinMesh->Is_Translucent()) && !skinMesh->Peek_Model()->Get_Flag(MeshGeometryClass::CAST_SHADOW))
				continue;	//transparent meshes that don't have forced shadows will not cast volumetric shadows

			if (m_meshCount >= MAX_SHADOW_CASTER_MESHES)
			{	DEBUG_ASSERTCRASH(m_meshCount < MAX_SHADOW_CASTER_MESHES, ("Too many shadow sub-meshes"));
				break;
			}

			geomMesh->m_mesh = skinMesh;
			geomMesh->m_meshRobjIndex = i;
			geomMesh->m_isSkin = TRUE;

			MeshModelClass *mm = skinMesh->Peek_Model();
			geomMesh->m_numVerts=mm->Get_Vertex_Count();
			geomMesh->m_numSourceVerts=geomMesh->m_numVerts;
			geomMesh->m_verts=mm->Get_Vertex_Array();	//bind pose, only used to weld duplicates below
			geomMesh->m_numPolygons=mm->Get_Polygon_Count();
			geomMesh->m_polygons=mm->Get_Polygon_Array();

			if (geomMesh->m_numVerts > MAX_SHADOW_MESH_VERTS)
				return FALSE;	//too many vertices to process
			geomMesh->m_sunOnly = geomMesh->m_numVerts > MAX_SHADOW_VOLUME_VERTS;		// (G397)

			vertParent.resize( geomMesh->m_numVerts > 0 ? geomMesh->m_numVerts : 1 );		// (G397)
			newVertexCount = weldSamePlaces( geomMesh->m_verts, geomMesh->m_numVerts, &vertParent[ 0 ] );
			geomMesh->m_parentVerts = NEW UnsignedShort[geomMesh->m_numVerts];
			memcpy(geomMesh->m_parentVerts,&vertParent[0],sizeof(UnsignedShort)*geomMesh->m_numVerts);
			geomMesh->m_numVerts=newVertexCount;	//adjust actual vertex count to ignore duplicates
			m_numTotalsVerts += newVertexCount;
			geomMesh->m_parentGeometry = this;

			geomMesh++;
			m_meshCount++;
		}
	}

//	for (i = 0; i < AdditionalModels.Count(); i++) {
//		res |= AdditionalModels[i].Model->Cast_Ray(raytest);
//	}

	return m_meshCount != 0;
}

Int W3DShadowGeometry::initFromMesh(RenderObjClass *robj)
{
	//locations of parent vertices inside the vertex array after duplicate
	//vertices are removed.
	std::vector<UnsignedShort> vertParent;

	Int newVertexCount;
	W3DShadowGeometryMesh *geomMesh=&m_meshList[m_meshCount];

	assert (m_meshCount < MAX_SHADOW_CASTER_MESHES);

	geomMesh->m_mesh = (MeshClass *)robj;
	geomMesh->m_meshRobjIndex = -1;	//robj is the mesh so no index needed.
	if (((geomMesh->m_mesh->Is_Alpha() || geomMesh->m_mesh->Is_Translucent()) && !geomMesh->m_mesh->Peek_Model()->Get_Flag(MeshGeometryClass::CAST_SHADOW)))
		return FALSE; //transparent meshes that don't have forced shadows will not cast volumetric shadows

	MeshModelClass *mm = geomMesh->m_mesh->Peek_Model();
	geomMesh->m_numVerts=mm->Get_Vertex_Count();
	geomMesh->m_numSourceVerts=geomMesh->m_numVerts;
	geomMesh->m_isSkin=mm->Get_Flag(MeshGeometryClass::SKIN);
	geomMesh->m_verts=mm->Get_Vertex_Array();
	geomMesh->m_numPolygons=mm->Get_Polygon_Count();
	geomMesh->m_polygons=mm->Get_Polygon_Array();

	if (geomMesh->m_numVerts > MAX_SHADOW_MESH_VERTS)
		return FALSE;	//too many vertices to process
	geomMesh->m_sunOnly = geomMesh->m_numVerts > MAX_SHADOW_VOLUME_VERTS;		// (G397)

	vertParent.resize( geomMesh->m_numVerts > 0 ? geomMesh->m_numVerts : 1 );		// (G397)
	newVertexCount = weldSamePlaces( geomMesh->m_verts, geomMesh->m_numVerts, &vertParent[ 0 ] );

	geomMesh->m_parentVerts = NEW UnsignedShort[geomMesh->m_numVerts];
	memcpy(geomMesh->m_parentVerts,&vertParent[0],sizeof(UnsignedShort)*geomMesh->m_numVerts);
	geomMesh->m_numVerts=newVertexCount;	//adjust actual vertex count to ignore duplicates
	geomMesh->m_parentGeometry = this;

	m_meshCount=1;
	m_numTotalsVerts=newVertexCount;

	// build our neighboring polygon information
//	geomMesh->buildPolygonNeighbors();

	return TRUE;
}

Int W3DShadowGeometry::init(RenderObjClass *robj)
{
	return TRUE;
//	m_robj=robj;
/*	//code to deal with granny - don't think we'll use shadow volumes on these!?
	granny_file *fileInfo=robj->getPrototype().m_file;

	for (Int modelIndex=0; modelIndex<fileInfo->ModelCount; modelIndex++)
	{
		granny_model *sourceModel =  fileInfo->Models[modelIndex];
		if (strcasecmp(sourceModel->Name,"AABOX") == 0)
		{	//found a collision box, copy out data
			int MeshCount = sourceModel->MeshBindingCount;
			if (MeshCount==1)
			{
				granny_mesh *sourceMesh = sourceModel->MeshBindings[0].Mesh;
				granny_pn33_vertex *Vertices = (granny_pn33_vertex *)sourceMesh->PrimaryVertexData->Vertices;
				Vector3 points[24];

				assert (sourceMesh->PrimaryVertexData->VertexCount <= 24);

				for (Int boxVertex=0; boxVertex<sourceMesh->PrimaryVertexData->VertexCount; boxVertex++)
				{	points[boxVertex].Set(Vertices[boxVertex].Position[0],
										  Vertices[boxVertex].Position[1],
										  Vertices[boxVertex].Position[2]);
				}
				box.Init(points,sourceMesh->PrimaryVertexData->VertexCount);
			}
		}
		else
		{	//mesh is part of model
			int meshCount = sourceModel->MeshBindingCount;
			for (Int meshIndex=0; meshIndex<meshCount; meshIndex++)
			{
				granny_mesh *sourceMesh = sourceModel->MeshBindings[meshIndex].Mesh;
				if (sourceMesh->PrimaryVertexData)
					vertexCount+=sourceMesh->PrimaryVertexData->VertexCount;
			}
		}
	}*/
}

///////////////////////////////////////////////////////////////////////////////
// MEMBER DEFINITIONS /////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

// W3DShadowGeometry =============================================================
// ============================================================================
W3DShadowGeometryMesh::W3DShadowGeometryMesh( void )
{	
	// init polygon neighbor information
	m_polyNeighbors = NULL;
	m_numPolyNeighbors = 0;
	m_parentVerts = NULL;
	m_polygonNormals = NULL;
	m_mesh = NULL;
	m_meshRobjIndex = -1;
	m_verts = NULL;
	m_polygons = NULL;
	m_sunOnly = FALSE;		// (G397)
	m_sunBoneFirst = 0;
	m_sunBoneCount = 0;
	m_numVerts = 0;
	m_numPolygons = 0;
	m_parentGeometry = NULL;
	m_isSkin = FALSE;
	m_numSourceVerts = 0;
	m_posedVerts = NULL;
	m_posedNormals = NULL;
	m_sunBlock = 0;
}  // end W3DShadowGeometry

// ~W3DShadowGeometry ============================================================
// ============================================================================
W3DShadowGeometryMesh::~W3DShadowGeometryMesh( void )
{
	// remove our neighbor list information allocated
	deleteNeighbors();
	if (m_parentVerts) {
		delete [] m_parentVerts;
	}
	if (m_polygonNormals)
		delete [] m_polygonNormals;

}  // end ~W3DShadowGeometry

// GetPolyNeighbor ============================================================
// Return the poly neighbor structure at the given index
// ============================================================================
PolyNeighbor *W3DShadowGeometryMesh::GetPolyNeighbor( Int polyIndex )
{
if (!m_polyNeighbors) {
	buildPolygonNeighbors();
}

	// sanity
	if( polyIndex < 0 || polyIndex >= m_numPolyNeighbors )
	{

//		DBGPRINTF(( "Invalid neighbor index '%d'\n", polyIndex ));
		assert( 0 );
		return NULL;

	}  // en dif

	return &m_polyNeighbors[ polyIndex ];

}  // end GetPolyNeighbor

// buildPolygonNeighbors ======================================================
// Whenever we set a new geometry we want to build some information about
// the faces in the new geometry so that we can efficienty traverse across
// the surface to neighboring polygons
// ============================================================================
void W3DShadowGeometryMesh::buildPolygonNeighbors( void )
{
	Int numPolys;
	Int i, j;
	// Jani: Make sure we have polygon normals BEFORE we need them...
	buildPolygonNormals();

	// how many polygons are in our geometry
	numPolys = GetNumPolygon();

	//
	// if there are no polygons for this geometry then we should have no
	// neighbor information
	//
	if( numPolys == 0 )
	{

		//
		// if our geometry has somehow deformed and we used to have polygon
		// neighbor information we should delete it before we bail
		//
		if( m_numPolyNeighbors != 0 )
			deleteNeighbors();

		return;  // nothing to see here people, move along

	}  // end if

	//
	// in the event that this geometry can deform on the fly or we are
	// building our neighbor information for the very first time ...
	// if our current geometry has a different number of polygons than
	// we had previously calculated we need to delete and reallocate a
	// new storate space for the neighbor information
	//
	if( numPolys != m_numPolyNeighbors )
	{

		// delete the old neighbor storage
		deleteNeighbors();

		// allocate a new pool for neighbor information
		if( allocateNeighbors( numPolys ) == FALSE )
			return;

	}  // end if

	//
	// initialize all polygon neighbor information to none and assign our
	// own reference to myIndex so we know who we are
	//
	for( i = 0; i < m_numPolyNeighbors; i++ )
	{

		// assign our own identification
		m_polyNeighbors[ i ].myIndex = i;

		// assign our neighbors to none
		for( j = 0; j < MAX_POLYGON_NEIGHBORS; j++ )
			m_polyNeighbors[ i ].neighbor[ j ].neighborIndex = NO_NEIGHBOR;

	}  // end for i

	// assign polygon data for each of our polygons
	for( i = 0; i < m_numPolyNeighbors; i++ )
	{
		Short poly[ 3 ];  // vertex indices for this polygon
		Short otherPoly[ 3 ];  // vertex indices for other polygon

		// get the indices of the three triangle points for this polygon
		GetPolygonIndex( i, poly );
		const Vector3& vNorm=GetPolygonNormal(i);

		// find the neighbors of this polygon
		for( j = 0; j < m_numPolyNeighbors; j++ )
		{
			Int a, b;
			Int index1, index2;
			Int index1Pos[2]; //positions of shared edge vertices in triangle list. (0,1 or 2)
			Int diff1,diff2;

			// ignore our own polygon
			if( i == j )
				continue;

			// get the vertex index information for this other polygon
			GetPolygonIndex( j, otherPoly );

			//
			// if 2 of the 3 vertex indices are the same then these polygons
			// are neighbors
			//
			//Also check if winding order of vertices on edge is opposite.
			//If vertices are in same order as our polygon, then it's
			//not a valid edge because the neighbor is flipped.

			index1 = -1;
			index2 = -1;
			for( a = 0; a < 3; a++ )
				for( b = 0; b < 3; b++ )
					if( poly[ a ] == otherPoly[ b ] )
					{

						if( index1 == -1 )
						{	index1 = poly[ a ];  // record matching index1
							index1Pos[0]=a;
							index1Pos[1]=b;
						}
						else if( index2 == -1 )
						{	//Check direction of edge in each polygon.  If they are same direction skip it.
							diff1 = a-index1Pos[0];
							diff2 = b-index1Pos[1];
							if ( ((diff1&0x80000000)^((abs(diff1)&2)<<30)) != ((diff2&0x80000000)^((abs(diff2)&2)<<30)))
							{

								const Vector3& vOtherNorm=GetPolygonNormal(j);
								
								//Check if the 2 polygons face in exactly opposite directions - don't allow this type of neighbor.
								if (fabs(Vector3::Dot_Product(vOtherNorm,vNorm) + 1.0f) <= 0.01f)
									continue;

								index2 = poly[ a ];  // record matching index2
							}
							else
								continue;
						}
						else
						{//This is the same poly facing opposite direction.	//assert( 0 );  // should never match 3 vertices!
							index1=index2=-1;
							continue; 
						}
					}  // end if
			if( index1 != -1 && index2 != -1  )
			{
				//
				// the polygon j is a neighbor of our polygon i, put the j
				// index into the first free neighbor slot for polygon i
				//
				for( a = 0; a < MAX_POLYGON_NEIGHBORS; a++ )
					if( m_polyNeighbors[ i ].neighbor[ a ].neighborIndex == NO_NEIGHBOR )
					{

						// record the neighbor index
						m_polyNeighbors[ i ].neighbor[ a ].neighborIndex = j;

						// record the sharded edge vertex indices
						m_polyNeighbors[ i ].neighbor[ a ].neighborEdgeIndex[ 0 ] = index1;
						m_polyNeighbors[ i ].neighbor[ a ].neighborEdgeIndex[ 1 ] = index2;

						break;  // exit for a

					}  // end if

				//
				// error condition, if our counter a is at the max number
				// of neighbors, which is 3 for a triangle mesh, we did something
				// wrong here because that would mean we found a 4th match!
				//
				if (a == MAX_POLYGON_NEIGHBORS)
				{
//					Vector3 pv[3];
//					char errorText[255];

//					GetVertex (poly[0], &pv[0]);
//					GetVertex (poly[1], &pv[1]);
//					GetVertex (poly[2], &pv[2]);

//					pv[0] = pv[0] + pv[1] + pv[2];
//					pv[0] /= 3.0f;	//find center of polygon

//					sprintf(errorText,"%s: Shadow Polygon with too many neighbors at %f,%f,%f",m_parentGeometry->Get_Name(),pv[0].X,pv[0].Y,pv[0].Z);
//					DEBUG_LOG(("****%s Shadow Polygon with too many neighbors at %f,%f,%f\n",m_parentGeometry->Get_Name(),pv[0].X,pv[0].Y,pv[0].Z));
//					DEBUG_ASSERTCRASH(a != MAX_POLYGON_NEIGHBORS,(errorText));
				}

			}  // end if

		}  // end for j

	}  // end for i

}  // end buildPolygonNeighbors

// allocateNeighbors ==========================================================
// Allocate storage for the polygon neighbors and record its size
// ============================================================================
Bool W3DShadowGeometryMesh::allocateNeighbors( Int numPolys )
{

	// assure we're not re-allocating without deleting
	assert( m_numPolyNeighbors == 0 );
	assert( m_polyNeighbors == NULL );

	// allocate the list
	m_polyNeighbors = NEW PolyNeighbor[ numPolys ];
	if( m_polyNeighbors == NULL )
	{

//		DBGPRINTF(( "Unable to allocate polygon neighbors\n" ));
		assert( 0 );
		return FALSE;

	}  // end if

	// list is now acutally allocated
	m_numPolyNeighbors = numPolys;

	return TRUE;  // success!

}  // end allocateNeighbors

// deleteNeighbors ============================================================
// Delete all polygon neighbor storage and information
// ============================================================================
void W3DShadowGeometryMesh::deleteNeighbors( void )
{

	// delete list
	if( m_polyNeighbors )
	{

		delete [] m_polyNeighbors;
		m_polyNeighbors = NULL;
		m_numPolyNeighbors = 0;

	}  // end if

	// sanity error checking
	assert( m_numPolyNeighbors == 0 );
	assert( m_polyNeighbors == NULL );

}  // end deleteNeighbors

//#include "Common/ThingTemplate.h"

// updateOptimalExtrusionPadding ==============================================
// Use raycasting to figure out a shadow extrusion length that guarantees that
// the highest point of the object is extruded long enough to hit some ground.
// This is a very slow operation so only do once for static non-moving objects.
// ============================================================================
/* (G212) a test only: "79:1" in a replay profile casts every ray both ways and writes down where they differ, and what each took */
static Bool readCheckGroundRays( void )
{
	extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
	std::vector< UnsignedInt > values;
	return GameLogic_autoTestCode( 79, &values ) && !values.empty() && values.back() != 0;
}
static const Bool s_checkGroundRays = readCheckGroundRays();
static std::atomic<Int> s_groundPaddings( 0 );			///< (G212) logging: objects whose shadow's length was worked out since the last pass
static std::atomic<Int64> s_groundPaddingTicks( 0 );

static void checkGroundRay( const RayCollisionTestClass &along, Bool meets )
{
	static std::mutex s_lock;
	static Int s_asked = 0, s_differ = 0, s_lines = 0;
	static Int64 s_alongTicks = 0, s_oldTicks = 0;
	CastResultStruct oldResult, again;
	LineSegClass line = along.Ray;
	RayCollisionTestClass old( line, &oldResult ), second( line, &again );
	const Int64 t0 = Clock_Ticks();
	const Bool oldMeets = TheTerrainRenderObject->Cast_Ray( old );
	const Int64 t1 = Clock_Ticks();
	TheTerrainRenderObject->Cast_Ray_Along( second );
	const Int64 t2 = Clock_Ticks();
	std::lock_guard<std::mutex> hold( s_lock );
	++s_asked;
	s_oldTicks += t1 - t0;
	s_alongTicks += t2 - t1;
	if( oldMeets != meets || ( meets && memcmp( &oldResult.ContactPoint, &along.Result->ContactPoint, sizeof( Vector3 ) ) != 0 ) )
	{
		++s_differ;
		if( ++s_lines <= 60 )
			DEBUG_LOG(( "SHADOW RAY DIFFERS: from %.3f %.3f %.3f to %.3f %.3f %.3f: %d at %.4f %.4f %.4f, before %d at %.4f %.4f %.4f\n",
				line.Get_P0().X, line.Get_P0().Y, line.Get_P0().Z, line.Get_P1().X, line.Get_P1().Y, line.Get_P1().Z,
				(Int)meets, along.Result->ContactPoint.X, along.Result->ContactPoint.Y, along.Result->ContactPoint.Z,
				(Int)oldMeets, oldResult.ContactPoint.X, oldResult.ContactPoint.Y, oldResult.ContactPoint.Z ));
	}
	if( ( s_asked & 2047 ) == 0 )
	{
		const double perUs = (double)Clock_Ticks_Per_Second() / 1000000.0;
		DEBUG_LOG(( "SHADOW RAYS: %d cast both ways, %d differ; %.1f us each before, %.1f along the ray\n", s_asked, s_differ,
			(double)s_oldTicks / perUs / s_asked, (double)s_alongTicks / perUs / s_asked ));
	}
}

void W3DVolumetricShadow::updateOptimalExtrusionPadding(void)
{
	const Int64 started = Clock_Ticks();		// (G212) logging
	if (m_robj)
	{
//		DrawableInfo *drawInfo=(DrawableInfo *)m_robj->Get_User_Data();
//		Drawable *draw = drawInfo->m_drawable;

//		if (strstr(draw->getTemplate()->getName().str(),"Right02") != 0)
//			draw = draw;	//debug code for China06 wacky bridge shadow

		// get the light
		Vector3 lightPosWorld=TheW3DShadowManager->getLightPosWorld(0);

		// check if object has a limit/clamp on shadow length and adjust light
		// position of necessary.
		if (m_shadowLengthScale)
		{	//Find light's distance from origin in xy plane
			Real lightXYDistance = sqrt(lightPosWorld.X*lightPosWorld.X + lightPosWorld.Y * lightPosWorld.Y);
			Real newZ=lightXYDistance*m_shadowLengthScale;

			if (newZ > lightPosWorld.Z)
			{	//clamped z component is higher than actual light position allows so adjust it.
				lightPosWorld.Z = newZ;
			}
		}

		// find maximum shadow length which will not cause any corners of the object's bounding box
		// to cast shadows that drop significantly below the object's base.  This will help avoid
		// artifacts when we have an object on a cliff/hill casting shadows onto the ground below.
		// We need this hack because the terrain does not cast shadows and looks weird when objects
		//	sitting on an incline cast shadows down below.
		Vector3 objPos=m_robj->Get_Position();
		Vector3 lastValidTerrainPoint = objPos;
		Real baseGroundHeight=objPos.Z;
		const AABoxClass &box=m_robj->Get_Bounding_Box();
		Vector3 lightRay,shadowRay;
		LineSegClass lineseg;
		CastResultStruct result;
		Vector3 Corners[4];

		RayCollisionTestClass raytest(lineseg,&result);

		//Get vertices of top of bounding box since they will generate the longest shadow
		Corners[0]=box.Center+box.Extent;	//top right corner
		Corners[1]=Corners[0];
		Corners[1].X -= 2.0f*box.Extent.X;		//top left corner
		Corners[2]=Corners[1];
		Corners[2].Y -= 2.0f*box.Extent.Y;		//bottom left corner
		Corners[3]=Corners[2];
		Corners[3].X += 2.0f*box.Extent.X;		//bottom right corner

		//find the corner that causes the longest shadow projection
		//and clamp light position to make sure it falls on even ground about
		//the same height as the object's base.
		for (Int i=0; i<4; i++)
		{
			//Cast ray from top volume corners onto ground plane
			lightRay = Corners[i] - lightPosWorld;	//vector light to corner
			lightRay.Normalize();

			raytest.Ray.Set(Corners[i],Corners[i]+lightRay*MAX_EXTRUSION_LENGTH);
			result.Reset();

			//find out where this ray intersects terrain.
			const Bool meetsGround = TheTerrainRenderObject->Cast_Ray_Along(raytest);		// (G212)
			if (s_checkGroundRays)
				checkGroundRay(raytest, meetsGround);
			if (meetsGround && !raytest.Result->StartBad)
			{	//Found intersection point where shadow has its maximum length.  Do a quick
				//search to see if terrain falls significantly below the height of the object
				//anywhere between the base and the intersection point.  If so, we either need
				//to extend shadow extrusion or make the light angle more vertical.

				shadowRay.Set(result.ContactPoint-Corners[i]);	//vector from object corner to terrain intersection.
				shadowRay.Z = 0;	//remove z-component since we'll be sampling along the xy plane.

				//walk along the shadow/light direction vector looking for large dips - indicating object
				//is on hill or cliff.
				Real len=shadowRay.Length();
				Int  numSteps=REAL_TO_INT_CEIL(len/SHADOW_SAMPLING_INTERVAL);
				Real stepSize = 1.0f/(Real)numSteps;
				Vector3 terrainPoint;

				Real t=stepSize;
				for (Int j=0; j<numSteps; j++)
				{
					terrainPoint = Corners[i] + shadowRay*t;
					terrainPoint.Z=0;	//ignore height
					
					Real terrainHeight=TheTerrainRenderObject->getHeightMapHeight(terrainPoint.X,terrainPoint.Y,NULL);
					if (terrainHeight < (objPos.Z - MAX_SHADOW_EXTRUSION_UNDER_OBJECT_BEFORE_CLAMP))	//check if terrain dips more than 10 units under object.
					{	
						if (j == 0)	//this is the initial point so object must be right on the edge of a cliff.
						{	baseGroundHeight = terrainHeight;	//force extrusion all the way down cliff.
							Real tanAngle=tan(OVERHANGING_OBJECT_CLAMP_ANGLE);	//clamp to about 89 degrees or close to vertical lightpos.
							setShadowLengthScale(tanAngle);	//update the clamp angle to shorted shadow enough so this corner on flat ground.
							break;
						}

						//Find ray from last valid terrain contact point to object box corner.
						Vector3 clampRay(Corners[i]-lastValidTerrainPoint);
						Real clampAngle=asin(clampRay.Z/clampRay.Length());
						if (clampAngle >= (PI/2.0f) || clampAngle <= 0)
							clampAngle = OVERHANGING_OBJECT_CLAMP_ANGLE;	//clamp to about 89 degrees or close to vertical lightpos.
						Real tanAngle=tan(clampAngle);
						if (tanAngle > m_shadowLengthScale)
							setShadowLengthScale(tanAngle);	//update the clamp angle to shorted shadow enough so this corner on flat ground.
						break;
					}

					if (terrainHeight < baseGroundHeight)
					{	baseGroundHeight = terrainHeight;	//point was below object but within safety margin so record it's position.
						lastValidTerrainPoint = terrainPoint;
						lastValidTerrainPoint.Z = baseGroundHeight;
					}

					t+=stepSize;
				}
			}
		}


		m_extraExtrusionPadding = objPos.Z - baseGroundHeight + SHADOW_EXTRUSION_BUFFER;

		DEBUG_ASSERTCRASH(m_extraExtrusionPadding <= ((Real)TheMapHighestHeightStep*MAP_HEIGHT_SCALE),("Warning: Volumetric Shadow UpdateOptimalExtrusionPadding too large"));
	}
	s_groundPaddings.fetch_add( 1, std::memory_order_relaxed );
	s_groundPaddingTicks.fetch_add( Clock_Ticks() - started, std::memory_order_relaxed );
}

// getRenderCost ============================================================
// Returns number of draw calls for this shadow.
// ============================================================================
#if defined(_DEBUG) || defined(_INTERNAL)	
void W3DVolumetricShadow::getRenderCost(RenderCost & rc) const
{
	Int drawCount = 0;

	if (m_geometry && m_isEnabled && !m_isInvisibleEnabled && TheGlobalData->m_useShadowVolumes)
	{
		Int i,j;

		HLodClass *hlod=(HLodClass *)m_robj;
		MeshClass *mesh;
		Int meshIndex;

		for( i = 0; i < MAX_SHADOW_LIGHTS; i++ )
		{
			for (j=0; j<m_geometry->getMeshCount(); j++)
			{
				meshIndex=m_geometry->getMesh(j)->m_meshRobjIndex;

				if (meshIndex >= 0)
					mesh = (MeshClass *)hlod->Peek_Lod_Model(hlod->Get_LOD_Count()-1,meshIndex);
				else
					mesh = (MeshClass *)m_robj;

				if (mesh && mesh->Is_Not_Hidden_At_All())
						drawCount++;
			}
		}
	}

	rc.addShadowDrawCalls(drawCount*2);
}
#endif

/************************************ New Buffered Rendering Code ************************/
void W3DVolumetricShadow::RenderVolume(Int meshIndex, Int lightIndex)
{
	HLodClass *hlod=(HLodClass *)m_robj;
	MeshClass *mesh=NULL;

	//RenderDynamicMeshVolume and RenderMeshVolumeBounds lock these, and ReAcquireResources leaves
	//them null when the device refuses the allocation after a reset (it logs SHADOW VOLUME BUFFERS).
	//The projected decals locked their own null buffer that way after a resolution change in v2.4.0.
	if (shadowVertexBufferD3D == NULL || shadowIndexBufferD3D == NULL)
		return;

	Int meshRobjIndex=m_geometry->getMesh(meshIndex)->m_meshRobjIndex;

	// the top LOD, which initFromHLOD built the geometry from
	if (meshRobjIndex >= 0)
		mesh = (MeshClass *)hlod->Peek_Lod_Model(hlod->Get_LOD_Count()-1,meshRobjIndex);
	else
		mesh = (MeshClass *)m_robj;

	if (mesh)
	{
			//Skinned volumes were built in world space (see updateVolumes), so they render with an
			//identity world transform just like the skinned mesh itself.
			static const Matrix3D identityXform(1);
			const Matrix3D *meshXform = m_geometry->getMesh(meshIndex)->isSkin() ? &identityXform : &mesh->Get_Transform();

#ifdef SV_DEBUG_BOUNDS
			RenderMeshVolumeBounds(meshIndex,lightIndex, meshXform);
#endif
			if (m_shadowVolume[0][ meshIndex ]->GetFlags() & SHADOW_DYNAMIC)
				RenderDynamicMeshVolume(meshIndex,lightIndex,meshXform);
			else
				RenderMeshVolume(meshIndex,lightIndex,meshXform);
	}
}

/** (Multi-Core 16) RenderVolume's lookups for one volume, and RenderMeshVolume's or
		RenderDynamicMeshVolume's own, without the draw: the volume, its world and where its vertices and
		indices are, for the lean volume draws.  FALSE wherever those draw nothing. */
Bool TheLeanShadowVolumes = TRUE;		///< (Multi-Core 16) the replay profile's step "4:0" draws them the old way (InGameUI.cpp)

/* (Multi-Core 26) The lean pass's gather on the helpers.  The walks in renderShadows list the tasks in their
	 order; each task's volume is gathered into a slot of its own - gatherLeanVolume reads only its shadow, its
	 mesh, the mesh's transform (made current by the update pass, which asked for it for every task it queued)
	 and the buffers' twins, and writes only the slot - and the slots kept are laid out in the walks' order, as
	 the walks laid them out.  "5:0" in a replay profile gathers them here. */
static std::vector<W3DVolumetricShadowRenderTask *> s_leanTasks;
static std::vector<DX11StencilVolume> s_leanSlots;
static std::vector<UnsignedByte> s_leanKept;

void W3DVolumetricShadow::gatherLeanJob(Int index, void *)
{
	W3DVolumetricShadowRenderTask *task = s_leanTasks[ index ];
	s_leanKept[ index ] = task->m_parentShadow->gatherLeanVolume(task->m_meshIndex, task->m_lightIndex, s_leanSlots[ index ]) ? 1 : 0;
}

Bool W3DVolumetricShadow::gatherLeanVolume(Int meshIndex, Int lightIndex, DX11StencilVolume &volume)
{
	HLodClass *hlod=(HLodClass *)m_robj;
	MeshClass *mesh=NULL;
	const Int meshRobjIndex=m_geometry->getMesh(meshIndex)->m_meshRobjIndex;
	if (meshRobjIndex >= 0)
		mesh = (MeshClass *)hlod->Peek_Lod_Model(hlod->Get_LOD_Count()-1,meshRobjIndex);
	else
		mesh = (MeshClass *)m_robj;
	if (!mesh)
		return FALSE;
	Geometry *geometry = m_shadowVolume[lightIndex][ meshIndex ];
	if (!geometry)
		return FALSE;
	const Int numVerts = geometry->GetNumActiveVertex();
	const Int numPolys = geometry->GetNumActivePolygon();
	if( numVerts == 0 || numPolys == 0 )
		return FALSE;
	//Skinned volumes were built in world space (see updateVolumes) and render with an identity world.
	volume.World = m_geometry->getMesh(meshIndex)->isSkin() ? NULL : (const float *)&mesh->Get_Transform();
	volume.VertexCount = numVerts;
	volume.IndexCount = numPolys * 3;
	if (m_shadowVolume[0][ meshIndex ]->GetFlags() & SHADOW_DYNAMIC)
	{
		short firstPolygonIndices[3];
		volume.DynamicVertices = geometry->GetVertex(0);
		volume.DynamicIndices = geometry->GetPolygonIndex(0,firstPolygonIndices);
		volume.Vertices = NULL;
		volume.Indices = NULL;
		volume.Stride = sizeof(SHADOW_DYNAMIC_VOLUME_VERTEX);
		volume.BaseVertex = 0;
		volume.StartIndex = 0;
		return TRUE;
	}
	W3DBufferManager::W3DVertexBufferSlot *vbSlot=m_shadowVolumeVB[lightIndex][ meshIndex ];
	W3DBufferManager::W3DIndexBufferSlot *ibSlot=m_shadowVolumeIB[lightIndex][ meshIndex ];
	if (!vbSlot || !ibSlot)
		return FALSE;
	volume.DynamicVertices = NULL;
	volume.DynamicIndices = NULL;
	volume.Vertices = vbSlot->m_VB->m_DX8VertexBuffer->Get_DX11_Twin();
	volume.Indices = ibSlot->m_IB->m_DX8IndexBuffer->Get_DX11_Twin();
	if (volume.Vertices == NULL || volume.Indices == NULL)
		return FALSE;
	volume.Stride = vbSlot->m_VB->m_DX8VertexBuffer->FVF_Info().Get_FVF_Size();
	volume.BaseVertex = vbSlot->m_start;
	volume.StartIndex = ibSlot->m_start;
	return TRUE;
}

void W3DVolumetricShadow::RenderMeshVolume(Int meshIndex, Int lightIndex, const Matrix3D *meshXform)
{
	Geometry *geometry;
	Int numVerts, numPolys, numIndex;

	//Get D3D Device used by W3D for quicker access.
	LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();

	if (!m_pDev)
		return;

	geometry = m_shadowVolume[lightIndex][ meshIndex ];

	//
	// if our count is out of sync with our geometry data something
	// is wrong here
	//
	assert( geometry );

	// get geometry requirements
	numVerts = geometry->GetNumActiveVertex();
	numPolys = geometry->GetNumActivePolygon();
	numIndex = numPolys * 3;

	// reject shadows with no data
	if( numVerts == 0 || numPolys == 0 )
		return;

	Matrix4x4 mWorld(*meshXform);

	///@todo: W3D always does transpose on all of matrix sets.  Slow???  Better to hack view matrix.
	//
	// Set on the device rather than through DX8Wrapper on purpose.  The wrapper's setter writes its
	// own DX8Transforms copy, which Apply_Render_State_Changes and _Get_DX8_Transform both read,
	// and this pass sets a world matrix per mesh and never puts the old one back.  The Direct3D 11
	// backend is told separately, which is all it needs.
	Matrix4x4 mWorldTransposed = mWorld.Transpose();
	DX8Wrapper::_Set_DX8_Transform_Now(D3DTS_WORLD,(const D3DMATRIX *)&mWorldTransposed);	// (2026-11-25) the wrapper keeps the device\'s transforms (dx8wrapper.h, D3D9Transforms)
	Direct3D11_Mirror_Transform(D3DTS_WORLD,(const float *)&mWorldTransposed);

	W3DBufferManager::W3DVertexBufferSlot *vbSlot=m_shadowVolumeVB[lightIndex][ meshIndex ];
	if (!vbSlot)
		return;
	const UnsignedInt vertexSize = vbSlot->m_VB->m_DX8VertexBuffer->FVF_Info().Get_FVF_Size();
	if (vbSlot->m_VB->m_DX8VertexBuffer->Get_DX8_Vertex_Buffer() != lastActiveVertexBuffer)
	{	lastActiveVertexBuffer=vbSlot->m_VB->m_DX8VertexBuffer->Get_DX8_Vertex_Buffer();
		m_pDev->SetStreamSource(0,lastActiveVertexBuffer,0,vertexSize);	//12 bytes per vertex.
	}

	// The stream is set behind DX8Wrapper's back above, so the Direct3D 11 backend is told about it
	// here.  Unconditionally, not only when the buffer changes: the backend's stream is set by
	// everything else that draws between two shadow volumes.
	Direct3D11_Mirror_Stream_Source(vbSlot->m_VB->m_DX8VertexBuffer->Get_DX11_Twin(), vertexSize, 0);

	DEBUG_ASSERTCRASH(vbSlot->m_size >= numVerts,("Overflowing Shadow Vertex Buffer Slot"));

	W3DBufferManager::W3DIndexBufferSlot *ibSlot=m_shadowVolumeIB[lightIndex][ meshIndex ];
	if (!ibSlot)
		return;

	DEBUG_ASSERTCRASH(ibSlot->m_size >= numIndex,("Overflowing Shadow Index Buffer Slot"));

	// D3D9 takes the base vertex index on the draw call, not here.
	m_pDev->SetIndices(ibSlot->m_IB->m_DX8IndexBuffer->Get_DX8_Index_Buffer());
	Direct3D11_Mirror_Indices(ibSlot->m_IB->m_DX8IndexBuffer->Get_DX11_Twin());

	if (DX8Wrapper::_Is_Triangle_Draw_Enabled())
	{
		Debug_Statistics::Record_DX8_Polys_And_Vertices(numPolys,numVerts,ShaderClass::_PresetOpaqueShader);
		if (!Direct3D11_Present_Is_Enabled())
			m_pDev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,vbSlot->m_start,0,numVerts,ibSlot->m_start,numPolys);
		Direct3D11_Draw_Indexed_Triangles(numIndex,ibSlot->m_start,vbSlot->m_start);
	}

}

void W3DVolumetricShadow::RenderDynamicMeshVolume(Int meshIndex, Int lightIndex, const Matrix3D *meshXform)
{
	Geometry *geometry;
	Int numVerts, numPolys, numIndex;

	//Get D3D Device used by W3D for quicker access.
	LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();

	if (!m_pDev)
		return;


	geometry = m_shadowVolume[lightIndex][ meshIndex ];

	//
	// if our count is out of sync with our geometry data something
	// is wrong here
	//
	assert( geometry );

	// get geometry requirements
	numVerts = geometry->GetNumActiveVertex();
	numPolys = geometry->GetNumActivePolygon();
	numIndex = numPolys * 3;

	// reject shadows with no data
	if( numVerts == 0 || numPolys == 0 )
		return;


	/* Classic's stencil shadows hand over a volume per mesh, twice a picture, and these were a Direct3D 9
		 lock, a copy into a block, a copy into the D3D9 buffer and a copy into the D3D11 one for each of
		 them, with Direct3D 9 drawing nothing: a quarter of the shadow pass went in d3d9.dll alone. */
	const UnsignedInt vertexStride = sizeof(SHADOW_DYNAMIC_VOLUME_VERTEX);
	const Bool vertexDiscard = nShadowVertsInBuf > (SHADOW_VERTEX_SIZE-numVerts);	//check if room for model verts
	if (!uploadStreamingRange(shadowVertexBufferD3D, shadowVertexTwin, geometry->GetVertex(0),
			vertexDiscard ? 0 : nShadowVertsInBuf*vertexStride, numVerts*vertexStride,
			vertexDiscard ? D3DLOCK_DISCARD : D3DLOCK_NOOVERWRITE))
		return;
	if (vertexDiscard)
	{
		nShadowVertsInBuf=0;
		nShadowStartBatchVertex=0;
	}

	short firstPolygonIndices[3];
	const Bool indexDiscard = nShadowIndicesInBuf > (SHADOW_INDEX_SIZE-numIndex);	//check if room for model verts
	if (!uploadStreamingRange(shadowIndexBufferD3D, shadowIndexTwin, geometry->GetPolygonIndex(0,firstPolygonIndices),
			indexDiscard ? 0 : nShadowIndicesInBuf*sizeof(short), numIndex*sizeof(short),
			indexDiscard ? D3DLOCK_DISCARD : D3DLOCK_NOOVERWRITE))
		return;
	if (indexDiscard)
	{
		nShadowIndicesInBuf=0;
		nShadowStartBatchIndex=0;
	}

	Matrix4x4 mWorld(*meshXform);
	Matrix4x4 mWorldTransposed = mWorld.Transpose();

	// D3D9 takes the base vertex index on the draw call, not here.
	if (!Direct3D11_Present_Is_Enabled())
	{
		m_pDev->SetIndices(shadowIndexBufferD3D);
		DX8Wrapper::_Set_DX8_Transform_Now(D3DTS_WORLD,(const D3DMATRIX *)&mWorldTransposed);	// (2026-11-25) the wrapper keeps the device\'s transforms (dx8wrapper.h, D3D9Transforms)
		if (shadowVertexBufferD3D != lastActiveVertexBuffer)
		{	m_pDev->SetStreamSource(0,shadowVertexBufferD3D,0,vertexStride);
			lastActiveVertexBuffer = shadowVertexBufferD3D;
		}
	}
	Direct3D11_Mirror_Indices(shadowIndexTwin);
	Direct3D11_Mirror_Transform(D3DTS_WORLD,(const float *)&mWorldTransposed);
	Direct3D11_Mirror_Stream_Source(shadowVertexTwin, vertexStride, 0);

	if (DX8Wrapper::_Is_Triangle_Draw_Enabled())
	{
		Debug_Statistics::Record_DX8_Polys_And_Vertices(numPolys,numVerts,ShaderClass::_PresetOpaqueShader);
		if (!Direct3D11_Present_Is_Enabled())
			m_pDev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,nShadowStartBatchVertex,0,numVerts,nShadowStartBatchIndex,numPolys);
		Direct3D11_Draw_Indexed_Triangles(numIndex,nShadowStartBatchIndex,nShadowStartBatchVertex);
	}

	nShadowVertsInBuf += numVerts;
	nShadowStartBatchVertex=nShadowVertsInBuf;

	nShadowIndicesInBuf += numIndex;
	nShadowStartBatchIndex=nShadowIndicesInBuf;
}

/** Debug function to draw bounding boxes around shadow volumes */
void W3DVolumetricShadow::RenderMeshVolumeBounds(Int meshIndex, Int lightIndex, const Matrix3D *meshXform)
{
	Geometry *geometry;
	Int numVerts, numPolys, numIndex;
	SHADOW_DYNAMIC_VOLUME_VERTEX* pvVertices;
	UnsignedShort *pvIndices;
	// Vertex Positions as a function of the box extents
	static Vector3						_BoxVerts[8] = 
	{
		Vector3(  1.0f, 1.0f, 1.0f ),		// +z ring of 4 verts
		Vector3( -1.0f, 1.0f, 1.0f ),
		Vector3( -1.0f,-1.0f, 1.0f ),
		Vector3(  1.0f,-1.0f, 1.0f ),

		Vector3(  1.0f, 1.0f,-1.0f ),		// -z ring of 4 verts;
		Vector3( -1.0f, 1.0f,-1.0f ),
		Vector3( -1.0f,-1.0f,-1.0f ),
		Vector3(  1.0f,-1.0f,-1.0f ),
	};
	// Face Connectivity
	static Vector3i					_BoxFaces[12] = 
	{
		Vector3i( 0,1,2 ),		// +z faces
		Vector3i( 0,2,3 ),		
		Vector3i( 4,7,6 ),		// -z faces
		Vector3i( 4,6,5 ),
		Vector3i( 0,3,7 ),		// +x faces
		Vector3i( 0,7,4 ),
		Vector3i( 1,5,6 ),		// -x faces
		Vector3i( 1,6,2 ),
		Vector3i( 4,5,1 ),		// +y faces
		Vector3i( 4,1,0 ),
		Vector3i( 3,2,6 ),		// -y faces
		Vector3i( 3,6,7 )
	};

	static Vector3 verts[8];

	//Get D3D Device used by W3D for quicker access.
	LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();

	if (!m_pDev)
		return;

	Vector3 meshPosition;
	meshXform->Get_Translation(&meshPosition);	//current mesh position

	geometry = m_shadowVolume[lightIndex][ meshIndex ];
	AABoxClass &aab=geometry->getBoundingBox();

	// compute the vertex positions
	meshPosition += aab.Center;	//get world space position of bounding box

	for (int ivert=0; ivert<8; ivert++)
	{
		verts[ivert].X = meshPosition.X + _BoxVerts[ivert][0] * aab.Extent.X;
		verts[ivert].Y = meshPosition.Y + _BoxVerts[ivert][1] * aab.Extent.Y;
		verts[ivert].Z = meshPosition.Z + _BoxVerts[ivert][2] * aab.Extent.Z;
	}

	//
	// if our count is out of sync with our geometry data something
	// is wrong here
	//
	assert( geometry );

	// get geometry requirements
	numVerts = 8;
	numPolys = 12;
	numIndex = numPolys * 3;

	// reject shadows with no data
	if( numVerts == 0 || numPolys == 0 )
		return;


	if (nShadowVertsInBuf > (SHADOW_VERTEX_SIZE-numVerts))	//check if room for model verts
	{	//flush the buffer by drawing the contents and re-locking again
		if (shadowVertexBufferD3D->Lock(0,numVerts*sizeof(SHADOW_DYNAMIC_VOLUME_VERTEX),(void**)&pvVertices,D3DLOCK_DISCARD) != D3D_OK)
			return;
		nShadowVertsInBuf=0;
		nShadowStartBatchVertex=0;
	}
	else
	{	if (shadowVertexBufferD3D->Lock(nShadowVertsInBuf*sizeof(SHADOW_DYNAMIC_VOLUME_VERTEX),numVerts*sizeof(SHADOW_DYNAMIC_VOLUME_VERTEX), (void**)&pvVertices,D3DLOCK_NOOVERWRITE) != D3D_OK)
			return;
	}
	srand(0x1345465);
	if(pvVertices)
	{	for (Int i=0; i<8; i++)
		{
			pvVertices->x=verts[i][0];
			pvVertices->y=verts[i][1];
			pvVertices->z=verts[i][2];
#ifdef SV_DEBUG
			pvVertices->diffuse=(rand()%255) | ((rand()%255)<<8) | ((rand()%255)<<16);
#endif
			pvVertices++;
		}
	}

	shadowVertexBufferD3D->Unlock();

	if (nShadowIndicesInBuf > (SHADOW_INDEX_SIZE-numIndex))	//check if room for model verts
	{	//flush the buffer by drawing the contents and re-locking again
		if (shadowIndexBufferD3D->Lock(0,numIndex*sizeof(short),(void**)&pvIndices,D3DLOCK_DISCARD) != D3D_OK)
			return;;
		nShadowIndicesInBuf=0;
		nShadowStartBatchIndex=0;
	}
	else
	{	if (shadowIndexBufferD3D->Lock(nShadowIndicesInBuf*sizeof(short),numIndex*sizeof(short), (void**)&pvIndices,D3DLOCK_NOOVERWRITE) != D3D_OK)
			return;
	}


	if(pvIndices)
	{
		for (Int i=0; i<numPolys; i++,pvIndices+=3)
		{
			pvIndices[0] = _BoxFaces[i][0];
			pvIndices[1] = _BoxFaces[i][1];
			pvIndices[2] = _BoxFaces[i][2];
		}
	}

	shadowIndexBufferD3D->Unlock();

	// D3D9 takes the base vertex index on the draw call, not here.
	m_pDev->SetIndices(shadowIndexBufferD3D);


	//todo: replace this with mesh transform
	Matrix4x4 mWorld(1);	//identity since boxes are pre-transformed to world space.

	Matrix4x4 mWorldT = mWorld.Transpose();	// a named copy: ISO C++ takes no address of a temporary
	DX8Wrapper::_Set_DX8_Transform_Now(D3DTS_WORLD,(const D3DMATRIX *)&mWorldT);	// (2026-11-25) the wrapper keeps the device\'s transforms (dx8wrapper.h, D3D9Transforms)
	
	m_pDev->SetStreamSource(0,shadowVertexBufferD3D,0,sizeof(SHADOW_DYNAMIC_VOLUME_VERTEX));
	m_pDev->SetFVF(SHADOW_DYNAMIC_VOLUME_FVF);

	if (!Direct3D11_Present_Is_Enabled())
		m_pDev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,nShadowStartBatchVertex,0,numVerts,nShadowStartBatchIndex,numPolys);

	nShadowVertsInBuf += numVerts;
	nShadowStartBatchVertex=nShadowVertsInBuf;

	nShadowIndicesInBuf += numIndex;
	nShadowStartBatchIndex=nShadowIndicesInBuf;
}

// Shadow =====================================================================
// Shadow default constructor
// ============================================================================
W3DVolumetricShadow::W3DVolumetricShadow( void )
{
	Int i,j;

	m_next = NULL;
	m_prev = NULL;
	m_slot = -1;
	m_geometry = NULL;
	m_shadowLengthScale = 0.0f;
	m_sunLengthScale = 0.0f;
	m_sunStands = FALSE;
	m_extraExtrusionPadding = 0.0f;
	m_robj = NULL;
	m_isEnabled = TRUE;
	m_isInvisibleEnabled = FALSE;

	for (j=0; j < MAX_SHADOW_CASTER_MESHES; j++)
	{	m_numSilhouetteIndices[j] = 0;
		m_maxSilhouetteEntries[j] = 0;
		m_silhouetteIndex[j] = NULL;
		m_shadowVolumeCount[j] = 0;
	}

	for( i = 0; i < MAX_SHADOW_LIGHTS; i++ )
	{
		for (j=0; j < MAX_SHADOW_CASTER_MESHES; j++)
		{
			m_shadowVolume[ i ][j] = NULL;
			m_shadowVolumeVB[i][j] = NULL;
			m_shadowVolumeIB[i][j] = NULL;
			m_shadowVolumeRenderTask[i][j].m_parentShadow = this;
			m_shadowVolumeRenderTask[i][j].m_meshIndex = (UnsignedByte)j;
			m_shadowVolumeRenderTask[i][j].m_lightIndex = (UnsignedByte)i;
			m_objectXformHistory[ i ][j].Make_Identity();
			m_lightPosHistory[ i ][j] = Vector3(0,0,0);
			m_skinRebuiltOnFrame[ i ][j] = 0;
		}
	}  // end for i

}  // end W3DVolumetricShadow

// ~W3DVolumetricShadow ====================================================================
// W3DVolumetricShadow destructor
// ============================================================================
W3DVolumetricShadow::~W3DVolumetricShadow( void )
{
	Int i,j;

	// we must free any silhouette data allocated
	for (j = 0; j < MAX_SHADOW_CASTER_MESHES; j++)
		deleteSilhouette(j);

	// free any shadow volume data
	for( i = 0; i < MAX_SHADOW_LIGHTS; i++ )
	{	for (j = 0; j < MAX_SHADOW_CASTER_MESHES; j++)
		{	if( m_shadowVolume[ i ][j] )
				delete m_shadowVolume[ i ][j];
			if( m_shadowVolumeVB[i][j])
				TheW3DBufferManager->releaseSlot(m_shadowVolumeVB[i][j]);
			if( m_shadowVolumeIB[i][j])
				TheW3DBufferManager->releaseSlot(m_shadowVolumeIB[i][j]);
		}
	}

	if (m_geometry)
		REF_PTR_RELEASE(m_geometry);

	m_geometry=NULL;
	m_robj=NULL;

}  // end ~W3DVolumetricShadow

void W3DVolumetricShadow::SetGeometry( W3DShadowGeometry *geometry )
{

	Short numPrevVertices = 0;
	Short numNewVertices = 0;

	//
	// our geometry has changed, we need to allocate enough memory for the
	// silhouette data.  If silhouette data is present it must be reallocated
	// to accomoddate the new size if smaller
	//

	// if we had previous geometry how many vertices did it have

	for (Int i=0; i<MAX_SHADOW_CASTER_MESHES; i++)
	{
		if( m_geometry )
			numPrevVertices = m_geometry->getMesh(i)->GetNumVertex();

		// now many vertices does our new geometry have
		if( geometry )
			numNewVertices = geometry->getMesh(i)->GetNumVertex();

		//
		// TODO: Colin, may want to change this in the future
		// if our new geometry requires more memory allocate it, if it requires
		// less we'll leave it around for future switches in geometry
		//
		if( numNewVertices > numPrevVertices )
		{

			deleteSilhouette(i);
			if( allocateSilhouette(i, numNewVertices ) == FALSE )
				return;

		}  // end if
	}

	// assign the new geometry, possible over an old geometry
	m_geometry = geometry;

}  // end SetGeometry

/**Called once per frame for each object, when necessary it will reconstruct
 the shadow volume for this shadow from the silhouette of the geometry
 and any light sources
*/
void W3DVolumetricShadow::Update()
{
	static Int currentTime, lastTime, delay = 0;
	// OBJECT_PILE
	// static Vector3 originCompareVector(0,0,9999);
	static Vector3 originCompareVector(0,0,0);
	Vector3 pos;

	// sanity
	if( m_geometry == NULL || m_geometry->tooMuchForVolumes())		// (G398)
		return;

	//
	// for now we will just rebuild a shadow volume every so often, this
	// should be changed to be built only when the light angle sufficiently
	// changes or when the object rotation sufficiently changes
	//

//	currentTime = timeGetTime();
//	if( currentTime - lastTime >= delay )
	{
		pos=m_robj->Get_Position();
		if (pos == originCompareVector)
		{	//the transform on this object was never set so we can't make any determination
			//if it's visible or what the shadow looks like.
			return;
		}
		//Check if this is a "flying" unit.  Flying units are defined as anything that moves more than
		//AIRBORNE_UNIT_GROUND_DELTA world units above ground.  This will allow "jumping" units like rocket
		//buggies from being flagged as "flying".  We minimize the number of flying units because their shadow
		//volumes are extruded longer to reach the lowest point on the map.  Regular shadows only extend far
		//enough to reach the base of the model (presumes base is already touching the ground).
		// the drawn map's copy, since this runs beside a tick; only a seismic effect moves it apart from the logic's
		const Real groundHeight = TheTerrainRenderObject->getDrawHeight(pos.X,pos.Y);
   		if (fabs(pos.Z - groundHeight) >= AIRBORNE_UNIT_GROUND_DELTA)
   		{	
 			Real extent = MAX_SHADOW_LENGTH_EXTRA_AIRBORNE_SCALE_FACTOR * m_robjExtent;

			//a shadow cast by the real sun lands off to one side of the aircraft, as far out as its
			//height asks for, so an aircraft just off screen can still have its shadow on it
			const Vector3 &lightPos = TheW3DShadowManager->getLightPosWorld(0);
			const Real lightXY = sqrt(lightPos.X*lightPos.X + lightPos.Y*lightPos.Y);
			Real lightZ = lightPos.Z;
			if (lightXY * m_shadowLengthScale > lightZ)
				lightZ = lightXY * m_shadowLengthScale;
			if (lightZ > 0.0f)
				extent += fabs(pos.Z - groundHeight) * lightXY / lightZ;
 			if (WWMath::Fabs(pos.X - bcX) > (beX + extent) ||
 				WWMath::Fabs(pos.Y - bcY) > (beY + extent) ||
 				WWMath::Fabs(pos.Z - bcZ) > (beZ + extent))
			{
				if (!volumeShadowCanReachView( *shadowCameraFrustum, casterSphere(m_robj), TheTerrainRenderObject->getMinHeight() ))
					return;	//shadow can't be visible so no point in updating.
			}

			//this unit is above ground, extend shadow volume to reach lowest point on the terrain plus extra bit to make
			//sure shadow goes under ground.
   			updateVolumes(fabs(pos.Z - TheTerrainRenderObject->getMinHeight()) + SHADOW_EXTRUSION_BUFFER);
   		}
   		else
 		{	//normal object that is not floating above ground so we don't need to extend the shadow lower than the object's
			//base since it should be sitting directly at ground level.

			/* The box around the visible terrain plus the caster's own radius is quick, and it is not
				 enough: a building's shadow under a low sun runs further than the building is wide, and one
				 standing just past that box laid its shadow in view and lost it all at once.  What fails
				 the box gets the slower question, whether its shadow can reach the view at all. */
 			if (WWMath::Fabs(pos.X - bcX) > (beX + m_robjExtent) ||
 				WWMath::Fabs(pos.Y - bcY) > (beY + m_robjExtent) ||
 				WWMath::Fabs(pos.Z - bcZ) > (beZ + m_robjExtent))
			{
				if (!volumeShadowCanReachView( *shadowCameraFrustum, casterSphere(m_robj), TheTerrainRenderObject->getMinHeight() ))
					return;	//shadow can't be visible so no point in updating.
			}

				//check if this object has never had it's extrusion length updated.  Will only be true for
				//immobile objects because finding an optimal extrusion length is expensive.
				if (!m_extraExtrusionPadding)
					updateOptimalExtrusionPadding();

   			updateVolumes(m_extraExtrusionPadding);
 		}


	//	floorZ = 2.0f;	//lower slightly so shadows go under ground.

	
		// update delay time
		lastTime = currentTime;
	}  // end if

}  // end Update

/** Update shadow volumes belonging to all meshes of this shadow caster.
*	Use zoffset to extend shadows below object's base by given amount.
*/
void W3DVolumetricShadow::updateVolumes(Real zoffset)
{
	Int i,j;

	HLodClass *hlod=(HLodClass *)m_robj;
	MeshClass *mesh;
	static AABoxClass aaBox;
	static SphereClass sphere;
	Int meshIndex;
	//A skinned mesh is drawn with an identity world transform - the skinning already put its
	//vertices in world space - so its shadow volume is built and rendered in world space too.
	static const Matrix3D identityXform(1);

	DEBUG_ASSERTCRASH(hlod != NULL,("updateVolumes : hlod is NULL!"));

	Bool parentVis=m_robj->Is_Really_Visible();

	for( i = 0; i < MAX_SHADOW_LIGHTS; i++ )
	{
		for (j=0; j<m_geometry->getMeshCount(); j++)
		{
			if (m_geometry->getMesh(j)->m_sunOnly)		// (G397)
				continue;
			meshIndex=m_geometry->getMesh(j)->m_meshRobjIndex;

			if (meshIndex >= 0)
				mesh = (MeshClass *)hlod->Peek_Lod_Model(hlod->Get_LOD_Count()-1,meshIndex);
			else
				mesh = (MeshClass *)m_robj;

			if (mesh)
			{
				if (!mesh->Is_Not_Hidden_At_All())
					continue;

				const Matrix3D *meshXform = m_geometry->getMesh(j)->isSkin() ? &identityXform : &mesh->Get_Transform();

				/**@todo: Getting the transform of the mesh may be forcing a full hierarchy evaluation.
					Expensive for off-screen models... do we really need this?	*/
				//Extend floor of model by 'zoffset' to compensate for flying units.
				updateMeshVolume(j, i, mesh, meshXform, mesh->Get_Bounding_Box(),m_robj->Get_Position().Z - zoffset);
				//update visibility if not set yet
				if (m_shadowVolume[i][j])
				{
					if(m_shadowVolume[i][j]->getVisibleState() ==	Geometry::STATE_UNKNOWN)
					{	//Updating the mesh volume didn't update the visibility, must do it here.
						//First check against bounding sphere
						if (parentVis)
 						{ //parent is visible so most likely all sub_objects are also visible so probably all shadows also visible.
 						  //skip additional visibility tests
 							m_shadowVolume[i][j]->setVisibleState(Geometry::STATE_VISIBLE);
 						}
 						else
						{	sphere=m_shadowVolume[i][j]->getBoundingSphere();
							sphere.Center += meshXform->Get_Translation();
							CollisionMath::OverlapType result=CollisionMath::Overlap_Test(*shadowCameraFrustum,sphere);
							if (result == CollisionMath::OVERLAPPED)
							{	//do a more accurate test against bounding box.
								aaBox=m_shadowVolume[i][j]->getBoundingBox();
								aaBox.Translate(meshXform->Get_Translation());	//translate bounding box to world space.
								if (CollisionMath::Overlap_Test(*shadowCameraFrustum,aaBox) != CollisionMath::OUTSIDE)
									m_shadowVolume[i][j]->setVisibleState(Geometry::STATE_VISIBLE);
								else
									m_shadowVolume[i][j]->setVisibleState(Geometry::STATE_INVISIBLE);
							}
							else
								m_shadowVolume[i][j]->setVisibleState((Geometry::VisibleState)result);
						}
					}
					if (m_shadowVolume[i][j]->getVisibleState() ==	Geometry::STATE_VISIBLE)
					{	//shadow volume is visible.  Add it to list of rendertasks.
						W3DBufferManager::W3DVertexBufferSlot *vbSlot=m_shadowVolumeVB[i][j];
						if (vbSlot)
						{	//add to static mesh volume list.
							W3DBufferManager::W3DRenderTask *oldTask=vbSlot->m_VB->m_renderTaskList;
							vbSlot->m_VB->m_renderTaskList=&m_shadowVolumeRenderTask[i][j];
							vbSlot->m_VB->m_renderTaskList->m_nextTask=oldTask;
						}
						else
						{
							TheW3DVolumetricShadowManager->addDynamicShadowTask(&m_shadowVolumeRenderTask[i][j]);
						}
					}
				}
			}
		}	// end for j
	}  // end for, i
}

/* (Multi-Core 17, 2026-11-23: more cores into the game's own work.)  Sampled zoomed out in a
	 battle, rebuilding the shadow volumes (a silhouette and an extrusion for every caster that turned or
	 moved, every soldier every frame) was the biggest part of the shadow pass still on the main thread.
	 Each rebuild is its own: it writes only its own silhouette and its own volume.  So the manager's
	 update pass (renderShadows) runs every decision as before, in the list's order - whether a volume
	 is rebuilt at all, the skin budget, the allocations, the static volumes that go into vertex
	 buffers - and only the dynamic rebuilds themselves are left in s_rebuildJobs, to run on the job
	 system's helpers once the pass is through, before anything is drawn.  What used to be shared while a
	 rebuild ran is now each rebuild's own: a skin's pose (it was one scratch hung on the model's shared
	 geometry) and the polygons' silhouette flags (they were kept in the model's shared neighbor list).
	 Nothing in a job allocates: every pose, normal and flag has its place in s_rebuildVerts,
	 s_rebuildNormals and s_rebuildStatus, sized on the main thread before the fork.  The volumes come out
	 as the old order made them: each depends only on its own mesh, its own light position and its own
	 extrusion, which the pass worked out before deferring it. */
struct ShadowRebuildJob
{
	W3DVolumetricShadow *Shadow;
	MeshClass *Mesh;
	Int MeshIndex;
	Int LightIndex;
	Vector3 LightPosObject;
	Real ExtrudeDistance;
	Bool Skin;
	UnsignedInt VertexOffset;	///< a skin's pose in s_rebuildVerts
	UnsignedInt NormalOffset;	///< a skin's face normals in s_rebuildNormals
	UnsignedInt StatusOffset;	///< its polygons' flags in s_rebuildStatus
};
Bool TheParallelShadowRebuilds = TRUE;		///< (Multi-Core 17) the replay profile's step "5:0" rebuilds them on the main thread
static Bool s_deferRebuilds = FALSE;
static std::vector<ShadowRebuildJob> s_rebuildJobs;
/* (G210) logging only: where a picture's shadow volumes spend their time.  In a big match their part of the main thread is 1.6 ms a
	 picture, and for a second or three at a time 5 to 9 with as many volumes as before: the pictures fall from 75 a second to 45.
	 A pass that takes more than SLOW_VOLUMES_MS is written down part by part; the rebuilds one by one only while the pass before was
	 a slow one. */
enum { VT_LOOKS, VT_PLANS, VT_COMMITS, VT_REBUILDS, VT_GATHER, VT_PREPARE, VT_DRAW, VT_PARTS };
static Int64 s_volumeTicks[ VT_PARTS ];
static Bool s_watchRebuilds = FALSE;
static std::vector<Int64> s_rebuildTicks;
static Int s_atOnceCount = 0;			///< the volumes rebuilt at once on the main thread by the commits
static Int s_atOncePolys = 0;
static Int64 s_atOnceTicks = 0;
static Int64 s_atOnceLongest = 0;
static char s_atOnceName[ 64 ] = "";
static Int s_rebuildCount = 0, s_rebuildSkins = 0, s_rebuildPolys = 0;
static Int64 s_rebuildLongest = 0, s_rebuildSum = 0;
static Int s_rebuildLongestPolys = 0;
static char s_rebuildName[ 64 ] = "";
static Real s_slowVolumesMs = 4.0f;
static std::vector<Vector3> s_rebuildVerts;
static std::vector<Vector3> s_rebuildNormals;
static std::vector<Byte> s_rebuildStatus;
//The main thread's own, for a rebuild made at once (a static volume, or rebuilds not deferred).
static std::vector<Vector3> s_serialVerts;
static std::vector<Vector3> s_serialNormals;
static std::vector<Byte> s_serialStatus;

void W3DVolumetricShadow::releaseSkinScratch(void)
{
	std::vector<Vector3>().swap(s_serialVerts);
	std::vector<Vector3>().swap(s_serialNormals);
	std::vector<Byte>().swap(s_serialStatus);
	std::vector<Vector3>().swap(s_rebuildVerts);
	std::vector<Vector3>().swap(s_rebuildNormals);
	std::vector<Byte>().swap(s_rebuildStatus);
	std::vector<ShadowRebuildJob>().swap(s_rebuildJobs);
}

/**Whether a skinned mesh can be posed for its shadow: the checks the pose used to make before it
touched anything.*/
Bool W3DVolumetricShadow::canPoseSkinMesh(W3DShadowGeometryMesh *geomMesh, MeshClass *mesh)
{
	Int numVerts = geomMesh->getNumSourceVerts();
	Int numPolys = geomMesh->GetNumPolygon();

	if (numVerts <= 0 || numPolys <= 0 || mesh == NULL)
		return FALSE;

	//The polygon indices were welded against this exact vertex array.  If the mesh we are being asked
	//to pose is a different one (a different LOD, say) the indices would run off the end of the
	//scratch, so bail instead of corrupting memory.  Class_ID first: updateVolumes casts whatever sits
	//at the index, and a box's name lies where a mesh keeps its Model.
	//A rigid mesh has no bone links for Get_Deformed_Vertices to read.
	if (mesh->Class_ID() != RenderObjClass::CLASSID_MESH || mesh->Peek_Model() == NULL || !mesh->Peek_Model()->Get_Flag(MeshGeometryClass::SKIN) || mesh->Peek_Model()->Get_Vertex_Count() != numVerts)
	{	static Bool reported = FALSE;	//the same mismatch comes back every frame
		DEBUG_ASSERTCRASH(reported, ("shadow skin mesh at this index is not the one the geometry was built from"));
		reported = TRUE;
		return FALSE;
	}
	return TRUE;
}

/**Pose a skinned mesh into the given arrays: getNumSourceVerts() vertices and GetNumPolygon() face
normals.  Get_Deformed_Vertices() hands back world-space positions - the same ones the renderer draws
with an identity world transform - so the silhouette and the extruded volume come out in world space.
The normals are the ones buildPolygonNormal() makes, from the posed vertices.*/
void W3DVolumetricShadow::poseSkinMeshInto(W3DShadowGeometryMesh *geomMesh, MeshClass *mesh, Vector3 *verts, Vector3 *normals)
{
	//world-space positions for the current animation frame
	mesh->Get_Deformed_Vertices(verts);

	const Int numPolys = geomMesh->GetNumPolygon();
	for (Int i=0; i<numPolys; i++)
	{
		short indexList[3];
		geomMesh->GetPolygonIndex(i,indexList);

		const Vector3& v0=verts[indexList[0]];
		const Vector3& v1=verts[indexList[1]];
		const Vector3& v2=verts[indexList[2]];

		//same winding convention as buildPolygonNormal()
		Vector3 edge1=v1-v0;
		Vector3 edge2=v1-v2;
		Vector3::Normalized_Cross_Product(edge2,edge1,&normals[i]);
	}
}

void W3DVolumetricShadow::runRebuild(Int meshIndex, Int lightIndex, MeshClass *mesh, Bool skin,
	const Vector3 &lightPosObject, Real extrudeDistance, Vector3 *verts, Vector3 *normals, Byte *status)
{
	W3DShadowGeometryMesh *geomMesh = m_geometry->getMesh(meshIndex);
	const Vector3 *posedVerts = NULL;
	const Vector3 *posedNormals = NULL;
	if (skin)
	{
		poseSkinMeshInto(geomMesh, mesh, verts, normals);
		posedVerts = verts;
		posedNormals = normals;
	}
	Vector3 lightPos = lightPosObject;
	resetSilhouette(meshIndex);
	buildSilhouette(meshIndex, &lightPos, posedVerts, posedNormals, status);
	if (m_shadowVolume[ lightIndex ][meshIndex]->GetFlags() & SHADOW_DYNAMIC)
		constructVolume( &lightPos, extrudeDistance, lightIndex, meshIndex, posedVerts );
	else
		constructVolumeVB( &lightPos, extrudeDistance, lightIndex, meshIndex );		// only ever at once, on the main thread
}

void W3DVolumetricShadow::beginDeferredRebuilds(void)
{
	s_rebuildJobs.clear();
	s_deferRebuilds = TheParallelShadowRebuilds;
}

void W3DVolumetricShadow::rebuildJob(Int index, void *context)
{
	const ShadowRebuildJob &job = s_rebuildJobs[ index ];
	const Int64 started = s_watchRebuilds ? Clock_Ticks() : 0;		// (G210)
	job.Shadow->runRebuild(job.MeshIndex, job.LightIndex, job.Mesh, job.Skin, job.LightPosObject,
		job.ExtrudeDistance, job.Skin ? &s_rebuildVerts[ job.VertexOffset ] : NULL,
		job.Skin ? &s_rebuildNormals[ job.NormalOffset ] : NULL, &s_rebuildStatus[ job.StatusOffset ]);
	if (s_watchRebuilds)
		s_rebuildTicks[ index ] = Clock_Ticks() - started;
}

void W3DVolumetricShadow::runDeferredRebuilds(void)
{
	s_deferRebuilds = FALSE;
	const Int count = (Int)s_rebuildJobs.size();
	s_rebuildCount = count;		// (G210)
	s_rebuildSkins = s_rebuildPolys = s_rebuildLongestPolys = 0;
	s_rebuildLongest = s_rebuildSum = 0;
	s_rebuildName[ 0 ] = 0;
	if (count == 0)
		return;
	if (s_watchRebuilds)
		s_rebuildTicks.assign(count, 0);
	// every job's room, on this thread, before the fork
	UnsignedInt verts = 0, normals = 0, status = 0;
	for (Int index = 0; index < count; ++index)
	{
		ShadowRebuildJob &job = s_rebuildJobs[ index ];
		W3DShadowGeometryMesh *geomMesh = job.Shadow->m_geometry->getMesh(job.MeshIndex);
		const UnsignedInt numPolys = (UnsignedInt)geomMesh->GetNumPolygon();
		job.StatusOffset = status;
		status += numPolys > 0 ? numPolys : 1;
		job.VertexOffset = verts;
		job.NormalOffset = normals;
		s_rebuildPolys += (Int)numPolys;
		if (job.Skin)
		{
			++s_rebuildSkins;
			verts += (UnsignedInt)geomMesh->getNumSourceVerts();
			normals += numPolys;
		}
	}
	if (s_rebuildVerts.size() < verts + 1)
		s_rebuildVerts.resize(verts + 1);
	if (s_rebuildNormals.size() < normals + 1)
		s_rebuildNormals.resize(normals + 1);
	if (s_rebuildStatus.size() < status + 1)
		s_rebuildStatus.resize(status + 1);
	JobSystem::parallel_for(count, 1, rebuildJob, NULL);
	if (s_watchRebuilds)
	{
		Int longest = 0;
		for (Int index = 0; index < count; ++index)
		{
			s_rebuildSum += s_rebuildTicks[ index ];
			if (s_rebuildTicks[ index ] > s_rebuildTicks[ longest ])
				longest = index;
		}
		const ShadowRebuildJob &job = s_rebuildJobs[ longest ];
		s_rebuildLongest = s_rebuildTicks[ longest ];
		s_rebuildLongestPolys = job.Shadow->m_geometry->getMesh(job.MeshIndex)->GetNumPolygon();
		snprintf(s_rebuildName, sizeof(s_rebuildName), "%s%s", job.Mesh ? job.Mesh->Get_Name() : "?", job.Skin ? " (skin)" : "");
	}
	s_rebuildJobs.clear();
}

/*floorZ is the assumed ground height below the model.  The code will try to extrude shadows just long enough to hit this point in order
to reduce fill rate usage.*/
void W3DVolumetricShadow::updateMeshVolume(Int meshIndex, Int lightIndex, MeshClass *mesh, const Matrix3D *meshXform, const AABoxClass &meshBox, float floorZ )
{
	Vector3 lightPosObject;
	Matrix4x4 worldToObject;
	Vector3 objectCenter;
	Vector3 toLight;
	Vector3 toPrevLight;
	Vector3 prevPosToLight;
	Vector3 lightPosWorld;
	Vector3 prevObjPosition;
	//Figuring out if mesh has rotated is cheaper (no normalization) than figuring out if light angle has changed.
	//So we divide the 2 tests.  Also, our light (sun) almost never moves so no second test needed at all.
	Bool isMeshRotating = false;	//flag if mesh has rotated since last update. Translation doesn't matter for infinite light source.
	Bool isLightMoving = false;	//flag if light has moved since last update.

	Matrix4x4 objectToWorld(*meshXform);
	Matrix4x4 *prevXForm=&m_objectXformHistory[ lightIndex ][meshIndex];
	W3DShadowGeometryMesh *geomMesh=m_geometry->getMesh(meshIndex);
	Bool isSkin=geomMesh->isSkin();

	//
	// build the shadow silhouette and construct shadow volume from
	// this light location.  The for loop wrapped around this is 
	// theoretical code for future enhancements of multiple lights that
	// cast shadows
	//

#ifdef CNC3 //(gth) numerical error requires that the axis vectors be normalized...

	//When dealing with infinite light sources, we can assume that the shadow doesn't
	//change much based on object position.  Only the orientation to light matters.
	Vector3 va = (Vector3 &)(*prevXForm)[0];
	Vector3 vb = (Vector3 &)objectToWorld[0];
	va.Normalize();
	vb.Normalize();
	Real cosAngle = WWMath::Fabs(Vector3::Dot_Product(va,vb));

	if (cosAngle >= cosAngleToCare)
	{	
		
		va = (Vector3 &)(*prevXForm)[1];
		vb = (Vector3 &)objectToWorld[1];
		va.Normalize();
		vb.Normalize();
		cosAngle = WWMath::Fabs(Vector3::Dot_Product(va,vb));

		if (cosAngle >= cosAngleToCare)
		{
			va = (Vector3 &)(*prevXForm)[2];
			vb = (Vector3 &)objectToWorld[2];
			va.Normalize();
			vb.Normalize();
			cosAngle = WWMath::Fabs(Vector3::Dot_Product(va,vb));
			if (cosAngle < cosAngleToCare)
				isMeshRotating=true;
		}
		else
			isMeshRotating =true;
	}
	else
		isMeshRotating =true;


#else // CNC3 (old generals code)

#ifdef ASSUME_NEAR_LIGHTSOURCE
	if (memcmp(&objectToWorld,prevXForm,sizeof(objectToWorld)))
		isMeshRotating = true; //mesh transform has not changed since last update.
#else
	//When dealing with infinite light sources, we can assume that the shadow doesn't
	//change much based on object position.  Only the orientation to light matters.
	Real cosAngle = fabs (Vector3::Dot_Product((Vector3 &)(prevXForm->operator [](0)),(Vector3 &)(objectToWorld.operator [](0))));
	if (cosAngle >= cosAngleToCare)
	{	cosAngle = fabs (Vector3::Dot_Product((Vector3 &)(prevXForm->operator [](1)),(Vector3 &)(objectToWorld.operator [](1))));
		if (cosAngle >= cosAngleToCare)
		{
			cosAngle = fabs (Vector3::Dot_Product((Vector3 &)(prevXForm->operator [](2)),(Vector3 &)(objectToWorld.operator [](2))));
			if (cosAngle < cosAngleToCare)
				isMeshRotating=true;
		}
		else
			isMeshRotating =true;
	}
	else
		isMeshRotating =true;
#endif	//near light source
#endif // CNC3

	// get the light
	lightPosWorld = TheW3DShadowManager->getLightPosWorld(lightIndex);

	// get the object
	meshXform->Get_Translation(&objectCenter);	//current mesh position

	// check if object has a limit/clamp on shadow length and adjust light
	// position of necessary.
	if (m_shadowLengthScale)
	{	//Find light's distance from origin in xy plane
		Real lightXYDistance = sqrt(lightPosWorld.X*lightPosWorld.X + lightPosWorld.Y * lightPosWorld.Y);
		Real newZ=lightXYDistance*m_shadowLengthScale;

		if (newZ > lightPosWorld.Z)
		{	//clamped z component is higher than actual light position allows so adjust it.
			lightPosWorld.Z = newZ;
		}
	}

	if (lightPosWorld != m_lightPosHistory[ lightIndex ][meshIndex])
	{	//Light position has moved, see if enough to matter

		// compute vector from the light to the current object position
		toLight = objectCenter - lightPosWorld;
		toLight.Normalize();

		// compute vector from the previous light to the object position
		toPrevLight = objectCenter - m_lightPosHistory[ lightIndex ][meshIndex];
		toPrevLight.Normalize();

		Real cosAngle = fabs (Vector3::Dot_Product(toLight,toPrevLight));
		if (cosAngle < cosAngleToCare)	//less than 45 degree change
			isLightMoving =true;
	}
	else
	///@todo: Find a better way to deal with this - use maximum extrusion once!  Also avoid hit for units climbing hills.
	if (fabs(objectCenter.Z - prevXForm->operator [](2).W) > SHADOW_EXTRUSION_BUFFER)
		isLightMoving = true;	//treat model rising just like rotation since volume needs update for longer extrusion.

	//A skinned mesh's vertices move with the skeleton while its transform stays put, so none of the
	//tests above can see the change - the silhouette has to be rebuilt every time.
	if (isSkin)
		isMeshRotating = true;

	/* That rebuild is the most expensive thing a shadow does, and an army of infantry asks for it
		 once per soldier per frame: 420 Rangers on screen were a tenth of the frame in shadows alone.
		 So a frame rebuilds at most SKIN_SHADOW_REBUILDS_PER_FRAME skinned volumes, and any past that
		 keep last frame's pose, but never one older than SKIN_SHADOW_MAX_AGE_FRAMES: a stale one is
		 rebuilt whatever the budget says, which bounds how far a shadow's arms can lag its body. The
		 volume still moves with the unit either way; only the pose waits. Drawing only, so the logic
		 never sees it. */
	if (isSkin && !isLightMoving && m_shadowVolume[ lightIndex ][meshIndex])
	{
		enum { SKIN_SHADOW_REBUILDS_PER_FRAME = 64, SKIN_SHADOW_MAX_AGE_FRAMES = 6 };
		static UnsignedInt s_budgetFrame = 0;
		static Int s_rebuildsThisFrame = 0;
		const UnsignedInt frame = WW3D::Get_Frame_Count();
		if (frame != s_budgetFrame)
		{
			s_budgetFrame = frame;
			s_rebuildsThisFrame = 0;
		}
		const Bool isStale = frame - m_skinRebuiltOnFrame[ lightIndex ][meshIndex] >= SKIN_SHADOW_MAX_AGE_FRAMES;
		if (!isStale && s_rebuildsThisFrame >= SKIN_SHADOW_REBUILDS_PER_FRAME)
			isMeshRotating = false;
		else
		{
			++s_rebuildsThisFrame;
			m_skinRebuiltOnFrame[ lightIndex ][meshIndex] = frame;
		}
	}

	// reconstruct if needed
	if (isLightMoving || isMeshRotating)
	{
		//
		// transform the light in the world to object space, we
		// care only about the rotation of components for the coordinate
		// system change, not the translations
		//
		Real det;
		D3DXMatrixInverse((D3DXMATRIX*)&worldToObject, &det, (D3DXMATRIX*)&objectToWorld);

		// find out light position in object space
		Matrix4x4::Transform_Vector(worldToObject,lightPosWorld,&lightPosObject);

		//Updating shadow volumes is expensive, so verify that this volume is even visible.

		//Generate bounding box around shadow volume by extruding AABB corners
		AABoxClass box(meshBox);	//copy current mesh bounding box (will be smaller than shadow box).
		SphereClass sphere;			//rough bounding sphere of shadow volume - based on box.
		Vector3 Corners[8];
		Vector3 lightRay;
		Real vectorScale,vectorScaleTemp, vectorScaleMax;
		Real length;

		//Get vertices of top of bounding box
		Corners[0]=box.Center+box.Extent;	//top right corner
		Corners[1]=Corners[0];
		Corners[1].X -= 2.0f*box.Extent.X;		//top left corner
		Corners[2]=Corners[1];
		Corners[2].Y -= 2.0f*box.Extent.Y;		//bottom left corner
		Corners[3]=Corners[2];
		Corners[3].X += 2.0f*box.Extent.X;		//bottom right corner

		//Project top volume corners onto ground plane
		lightRay = Corners[0] - lightPosWorld;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScaleMax=vectorScale=(Real)fabs((Corners[0].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[4]=Corners[0]+lightRay*vectorScale;
		vectorScaleMax *= length;

		lightRay = Corners[1] - lightPosWorld;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScaleTemp=(Real)fabs((Corners[1].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[5]=Corners[1]+lightRay*vectorScaleTemp;
		vectorScaleTemp *= length;

		if (vectorScaleTemp > vectorScaleMax)
			vectorScaleMax=vectorScaleTemp;	//keep track of maximum required extrusion length.

		lightRay = Corners[2] - lightPosWorld;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScale=(Real)fabs((Corners[2].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[6]=Corners[2]+lightRay*vectorScale;
		vectorScale *= length;

		if (vectorScale > vectorScaleMax)
			vectorScaleMax=vectorScale;	//keep track of maximum required extrusion length.

		lightRay = Corners[3] - lightPosWorld;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScaleTemp=(Real)fabs((Corners[3].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[7]=Corners[3]+lightRay*vectorScaleTemp;
		vectorScaleTemp *= length;

		if (vectorScaleTemp > vectorScaleMax)
			vectorScaleMax=vectorScaleTemp;	//keep track of maximum required extrusion length.

		box.Init(Corners, 8);	//generate a new bounding box
		sphere.Init(box.Center,box.Extent.Length());	//generate object space bounding sphere containing box.

		CollisionMath::OverlapType result=CollisionMath::Overlap_Test(*shadowCameraFrustum,sphere);
		if (result == CollisionMath::OVERLAPPED)	//do a more accurate test
			result=CollisionMath::Overlap_Test(*shadowCameraFrustum, box);
		
		if (result != CollisionMath::OUTSIDE)
		{
			//
			// reset the silhouette data and build a new one from this light
			// source perspective
			//

			if (isSkin)
			{	// (Multi-Core 17) whether it can be posed is asked here; the pose itself is made with the
				// rebuild, into the rebuild's own room (runRebuild).
				if (!canPoseSkinMesh(geomMesh, mesh))
					return;
			}
			else
			if (m_numSilhouetteIndices[meshIndex] != 0)
			{	//this silhouette was built before and is being updated.
				//this probably means it will change again in the future.
				//make future updates faster by pre-caching face normals.
				geomMesh->buildPolygonNormals();
			}
			// (Multi-Core 17) the model's neighbor list, which every silhouette of the model reads, is made
			// here on this thread if it never was, not by whichever helper reached it first.
			if (!geomMesh->m_polyNeighbors)
				geomMesh->buildPolygonNeighbors();

			// (Multi-Core 17) the allocations come before the silhouette now: they read only its largest
			// size (m_maxSilhouetteEntries), never the silhouette, so the silhouette can be built later.
			//
			// in a multiple shadow situation we would be allocating a volume
			// for this current shadow light, not the 0 index volume all the time
			//
			if (!m_shadowVolume[ lightIndex ][meshIndex])
				allocateShadowVolume( lightIndex,meshIndex );
			if (isSkin && !(m_shadowVolume[ lightIndex ][meshIndex]->GetFlags() & SHADOW_DYNAMIC))
			{	//a skin is animated by definition - never bother with static vertex buffers
				m_shadowVolume[ lightIndex ][meshIndex]->SetFlags(
					m_shadowVolume[ lightIndex ][meshIndex]->GetFlags() | SHADOW_DYNAMIC);
				resetShadowVolume( lightIndex,meshIndex );
				allocateShadowVolume( lightIndex,meshIndex );	//now allocates system memory for the volume
			}
			if( m_shadowVolumeVB[ lightIndex ][meshIndex] )
			{	//Updating an existing vertex buffer shadow volume.  This means we're
				//probably dealing with an animated mesh.  Update flags to reflect this fact.
				if (isMeshRotating || isLightMoving)
				{
					if (isMeshRotating)
					{	//rotating meshes will most likely need updates each frame, so stop using static vertex buffers.
						m_shadowVolume[ lightIndex ][meshIndex]->SetFlags(
							m_shadowVolume[ lightIndex ][meshIndex]->GetFlags() | SHADOW_DYNAMIC);
					}
					//release memory used to store vertices/polygons
					resetShadowVolume( lightIndex,meshIndex );	//free vertex buffers since not used for dynamic.
					//Resize the shadow volume since we'll need room to store the vertices in memory instead of VB.
					allocateShadowVolume( lightIndex,meshIndex );
				}
			}

			//
			// construct the shadow volume at this light position in the
			// passed shadow volume geometry index: (Multi-Core 17) a dynamic volume on the helpers once the
			// update pass is through (runDeferredRebuilds), a static one here at once, as before
			//
			if ((m_shadowVolume[ lightIndex ][meshIndex]->GetFlags() & SHADOW_DYNAMIC) && s_deferRebuilds)
			{
				ShadowRebuildJob job;
				job.Shadow = this;
				job.Mesh = mesh;
				job.MeshIndex = meshIndex;
				job.LightIndex = lightIndex;
				job.LightPosObject = lightPosObject;
				job.ExtrudeDistance = vectorScaleMax;
				job.Skin = isSkin;
				job.VertexOffset = 0;
				job.NormalOffset = 0;
				job.StatusOffset = 0;
				s_rebuildJobs.push_back(job);
			}
			else
			{
				const UnsignedInt numPolys = geomMesh->GetNumPolygon() > 0 ? (UnsignedInt)geomMesh->GetNumPolygon() : 1;
				if (s_serialStatus.size() < numPolys)
					s_serialStatus.resize(numPolys);
				if (isSkin)
				{
					if (s_serialVerts.size() < (UnsignedInt)geomMesh->getNumSourceVerts())
						s_serialVerts.resize(geomMesh->getNumSourceVerts());
					if (s_serialNormals.size() < numPolys)
						s_serialNormals.resize(numPolys);
				}
				runRebuild(meshIndex, lightIndex, mesh, isSkin, lightPosObject, vectorScaleMax,
					isSkin ? &s_serialVerts[0] : NULL, isSkin ? &s_serialNormals[0] : NULL, &s_serialStatus[0]);
			}

			//
			// store the current light position and orientation that
			// we constructed shadow info at
			//
			m_objectXformHistory[ lightIndex ][meshIndex] = objectToWorld;
			m_lightPosHistory[lightIndex][meshIndex] = lightPosWorld;

			box.Translate(-objectCenter);	//translate box to object space.
			m_shadowVolume[ lightIndex ][meshIndex]->setBoundingBox(box);
			sphere.Center -= objectCenter;
			m_shadowVolume[ lightIndex ][meshIndex]->setBoundingSphere(sphere);
			m_shadowVolume[ lightIndex ][meshIndex]->setVisibleState(Geometry::STATE_VISIBLE);	//this volume needs rendering.
		}//end if inside view frustum
		else
		if (m_shadowVolume[ lightIndex ][meshIndex])
		{	//outside view frustum, shadow wasn't updated.
			box.Translate(-objectCenter);	//translate box to object space.
			m_shadowVolume[ lightIndex ][meshIndex]->setBoundingBox(box);
			sphere.Center -= objectCenter;
			m_shadowVolume[ lightIndex ][meshIndex]->setBoundingSphere(sphere);
			m_shadowVolume[ lightIndex ][meshIndex]->setVisibleState(Geometry::STATE_INVISIBLE);
		}
	}  // end if
	else
	{	//not reconstructing volume, so don't know if visible or not.
		if (m_shadowVolume[ lightIndex ][meshIndex])
			m_shadowVolume[ lightIndex ][meshIndex]->setVisibleState(Geometry::STATE_UNKNOWN);
	}
}

/* (Multi-Core 27, 2026-11-23: more cores into the shadows.)  The update pass's decisions, for every caster on
	 the map every picture, were the largest part of the shadows left on the main thread: where the caster stands and
	 whether its shadow can reach the view, its meshes' transforms and bounds, whether each turned or the light moved,
	 and for a rebuild the light in the mesh's space and the volume's extruded bounds.  All of that reads only the
	 shadow's own state, its own model (whose transforms and bounds it may bring up to date, as the walk does), the
	 terrain, the light and the view, and writes only the shadow's own state (an immobile caster's extrusion padding,
	 once), so it is worked out first, a shadow a job item (planUpdate).  Then, in the list's order and on this thread,
	 everything the old pass did that anything else can see is done from the plans (commitUpdate): the skin budget,
	 the volumes' allocations, the models' shared normals and neighbors, the rebuilds queued or made, the histories,
	 the volumes' bounds and visible states and the render task lists.  Each step reads what it read before and comes
	 out as it did; a skin's planned rebuild the budget turns down is simply not used, and a volume left as it was is
	 tested against the view from the bounds it kept, which nothing in between changes.  The plans and commits are the
	 old functions' own code, cut at the point where they first touch anything shared.  "15:0" in a replay profile
	 updates the shadows the old way (Update). */
struct W3DVolumetricShadow::MeshVolumePlan
{
	MeshClass *mesh;						///< NULL: missing or hidden (updateVolumes' continue)
	const Matrix3D *meshXform;
	Bool isSkin;
	Bool isMeshRotating;					///< before the skin budget
	Bool isLightMoving;
	Vector3 lightPosWorld;
	Vector3 objectCenter;
	Matrix4x4 objectToWorld;
	Bool rebuildPlanned;				///< the rebuild's light and bounds below were worked out
	Vector3 lightPosObject;
	AABoxClass box;						///< the extruded bounds, world space
	SphereClass sphere;
	Real vectorScaleMax;
	CollisionMath::OverlapType view;	///< those bounds against the view
	Bool keptTested;					///< keptState was worked out
	Geometry::VisibleState keptState;	///< a volume left as it was, against the view from the bounds it kept
};

/* (Multi-Core 28) What the commit has to do for a mesh, a byte apiece so the main thread reads one line of
	 them a shadow instead of the plans.  A mesh that is not rebuilt, the light and its turn both too small (never a
	 skin, which always asks), has nothing shared left to do but join its render task list: the old pass marked its
	 volume unknown and then tested it, from the bounds it kept, or took it as seen when its model was, and that is
	 settled in the plan, on the volume (this shadow's own).  So it is PLAN_NOTHING (no volume, or not in view) or
	 PLAN_LIST (in view); a rebuild asked for is PLAN_COMMIT, the old way through commitMeshVolume. */
enum { PLAN_NOTHING = 0, PLAN_LIST = 1, PLAN_COMMIT = 2 };

static const Vector3 s_planOrigin(0,0,0);		///< Update's originCompareVector
static const Matrix3D s_planIdentity(1);		///< updateVolumes' identityXform
Bool TheParallelShadowPlans = TRUE;

Int W3DVolumetricShadow::planCount(void) const
{
	return m_geometry ? MAX_SHADOW_LIGHTS * m_geometry->getMeshCount() : 0;
}

/** Update's and updateVolumes' first half: FALSE where Update returns before updateVolumes. */
Bool W3DVolumetricShadow::planUpdate(MeshVolumePlan *plans, UnsignedByte *actions, Bool &parentVis)
{
	parentVis = FALSE;
	if( m_geometry == NULL || m_geometry->tooMuchForVolumes())		// (G398)
		return FALSE;

	Vector3 pos=m_robj->Get_Position();
	if (pos == s_planOrigin)
		return FALSE;
	Real zoffset;
	const Real groundHeight = TheTerrainRenderObject->getDrawHeight(pos.X,pos.Y);
	if (fabs(pos.Z - groundHeight) >= AIRBORNE_UNIT_GROUND_DELTA)
	{
		Real extent = MAX_SHADOW_LENGTH_EXTRA_AIRBORNE_SCALE_FACTOR * m_robjExtent;
		const Vector3 &lightPos = TheW3DShadowManager->getLightPosWorld(0);
		const Real lightXY = sqrt(lightPos.X*lightPos.X + lightPos.Y*lightPos.Y);
		Real lightZ = lightPos.Z;
		if (lightXY * m_shadowLengthScale > lightZ)
			lightZ = lightXY * m_shadowLengthScale;
		if (lightZ > 0.0f)
			extent += fabs(pos.Z - groundHeight) * lightXY / lightZ;
		if (WWMath::Fabs(pos.X - bcX) > (beX + extent) ||
			WWMath::Fabs(pos.Y - bcY) > (beY + extent) ||
			WWMath::Fabs(pos.Z - bcZ) > (beZ + extent))
		{
			if (!volumeShadowCanReachView( *shadowCameraFrustum, casterSphere(m_robj), TheTerrainRenderObject->getMinHeight() ))
				return FALSE;
		}
		zoffset = fabs(pos.Z - TheTerrainRenderObject->getMinHeight()) + SHADOW_EXTRUSION_BUFFER;
	}
	else
	{
		if (WWMath::Fabs(pos.X - bcX) > (beX + m_robjExtent) ||
			WWMath::Fabs(pos.Y - bcY) > (beY + m_robjExtent) ||
			WWMath::Fabs(pos.Z - bcZ) > (beZ + m_robjExtent))
		{
			if (!volumeShadowCanReachView( *shadowCameraFrustum, casterSphere(m_robj), TheTerrainRenderObject->getMinHeight() ))
				return FALSE;
		}
		if (!m_extraExtrusionPadding)
			updateOptimalExtrusionPadding();
		zoffset = m_extraExtrusionPadding;
	}

	// updateVolumes, up to updateMeshVolume's first touch of anything shared
	HLodClass *hlod=(HLodClass *)m_robj;
	parentVis = m_robj->Is_Really_Visible();
	const Int meshCount = m_geometry->getMeshCount();
	for (Int i = 0; i < MAX_SHADOW_LIGHTS; i++)
	{
		for (Int j=0; j<meshCount; j++)
		{
			MeshVolumePlan &plan = plans[ i * meshCount + j ];
			UnsignedByte &action = actions[ i * meshCount + j ];
			action = PLAN_NOTHING;
			plan.mesh = NULL;
			plan.rebuildPlanned = FALSE;
			plan.keptTested = FALSE;
			if (m_geometry->getMesh(j)->m_sunOnly)		// (G397)
				continue;
			const Int meshIndex=m_geometry->getMesh(j)->m_meshRobjIndex;
			MeshClass *mesh;
			if (meshIndex >= 0)
				mesh = (MeshClass *)hlod->Peek_Lod_Model(hlod->Get_LOD_Count()-1,meshIndex);
			else
				mesh = (MeshClass *)m_robj;
			if (!mesh || !mesh->Is_Not_Hidden_At_All())
				continue;
			const Matrix3D *meshXform = m_geometry->getMesh(j)->isSkin() ? &s_planIdentity : &mesh->Get_Transform();
			plan.mesh = mesh;
			plan.meshXform = meshXform;
			planMeshVolume(plan, j, i, mesh, meshXform, mesh->Get_Bounding_Box(), m_robj->Get_Position().Z - zoffset);
			// a volume the commit leaves as it was is then tested from the bounds it kept, as updateVolumes does
			if (m_shadowVolume[i][j] && !parentVis)
			{
				SphereClass keptSphere=m_shadowVolume[i][j]->getBoundingSphere();
				keptSphere.Center += meshXform->Get_Translation();
				CollisionMath::OverlapType result=CollisionMath::Overlap_Test(*shadowCameraFrustum,keptSphere);
				if (result == CollisionMath::OVERLAPPED)
				{
					AABoxClass keptBox=m_shadowVolume[i][j]->getBoundingBox();
					keptBox.Translate(meshXform->Get_Translation());
					if (CollisionMath::Overlap_Test(*shadowCameraFrustum,keptBox) != CollisionMath::OUTSIDE)
						plan.keptState = Geometry::STATE_VISIBLE;
					else
						plan.keptState = Geometry::STATE_INVISIBLE;
				}
				else
					plan.keptState = (Geometry::VisibleState)result;
				plan.keptTested = TRUE;
			}
			if (plan.rebuildPlanned)
				action = PLAN_COMMIT;
			else if (m_shadowVolume[i][j])
			{	// (Multi-Core 28) not rebuilt: commitMeshVolume's unknown and commitUpdate's test, settled here
				const Geometry::VisibleState state = parentVis ? Geometry::STATE_VISIBLE : plan.keptState;
				m_shadowVolume[i][j]->setVisibleState(state);
				if (state == Geometry::STATE_VISIBLE)
					action = PLAN_LIST;
			}
		}
	}
	return TRUE;
}

/** updateMeshVolume up to its first touch of anything shared (the skin budget). */
void W3DVolumetricShadow::planMeshVolume(MeshVolumePlan &plan, Int meshIndex, Int lightIndex, MeshClass *mesh, const Matrix3D *meshXform, const AABoxClass &meshBox, float floorZ )
{
	Vector3 lightPosObject;
	Matrix4x4 worldToObject;
	Vector3 objectCenter;
	Vector3 toLight;
	Vector3 toPrevLight;
	Vector3 prevPosToLight;
	Vector3 lightPosWorld;
	Vector3 prevObjPosition;
	//Figuring out if mesh has rotated is cheaper (no normalization) than figuring out if light angle has changed.
	//So we divide the 2 tests.  Also, our light (sun) almost never moves so no second test needed at all.
	Bool isMeshRotating = false;	//flag if mesh has rotated since last update. Translation doesn't matter for infinite light source.
	Bool isLightMoving = false;	//flag if light has moved since last update.

	Matrix4x4 objectToWorld(*meshXform);
	Matrix4x4 *prevXForm=&m_objectXformHistory[ lightIndex ][meshIndex];
	W3DShadowGeometryMesh *geomMesh=m_geometry->getMesh(meshIndex);
	Bool isSkin=geomMesh->isSkin();

	//
	// build the shadow silhouette and construct shadow volume from
	// this light location.  The for loop wrapped around this is 
	// theoretical code for future enhancements of multiple lights that
	// cast shadows
	//

#ifdef CNC3 //(gth) numerical error requires that the axis vectors be normalized...

	//When dealing with infinite light sources, we can assume that the shadow doesn't
	//change much based on object position.  Only the orientation to light matters.
	Vector3 va = (Vector3 &)(*prevXForm)[0];
	Vector3 vb = (Vector3 &)objectToWorld[0];
	va.Normalize();
	vb.Normalize();
	Real cosAngle = WWMath::Fabs(Vector3::Dot_Product(va,vb));

	if (cosAngle >= cosAngleToCare)
	{	
		
		va = (Vector3 &)(*prevXForm)[1];
		vb = (Vector3 &)objectToWorld[1];
		va.Normalize();
		vb.Normalize();
		cosAngle = WWMath::Fabs(Vector3::Dot_Product(va,vb));

		if (cosAngle >= cosAngleToCare)
		{
			va = (Vector3 &)(*prevXForm)[2];
			vb = (Vector3 &)objectToWorld[2];
			va.Normalize();
			vb.Normalize();
			cosAngle = WWMath::Fabs(Vector3::Dot_Product(va,vb));
			if (cosAngle < cosAngleToCare)
				isMeshRotating=true;
		}
		else
			isMeshRotating =true;
	}
	else
		isMeshRotating =true;


#else // CNC3 (old generals code)

#ifdef ASSUME_NEAR_LIGHTSOURCE
	if (memcmp(&objectToWorld,prevXForm,sizeof(objectToWorld)))
		isMeshRotating = true; //mesh transform has not changed since last update.
#else
	//When dealing with infinite light sources, we can assume that the shadow doesn't
	//change much based on object position.  Only the orientation to light matters.
	Real cosAngle = fabs (Vector3::Dot_Product((Vector3 &)(prevXForm->operator [](0)),(Vector3 &)(objectToWorld.operator [](0))));
	if (cosAngle >= cosAngleToCare)
	{	cosAngle = fabs (Vector3::Dot_Product((Vector3 &)(prevXForm->operator [](1)),(Vector3 &)(objectToWorld.operator [](1))));
		if (cosAngle >= cosAngleToCare)
		{
			cosAngle = fabs (Vector3::Dot_Product((Vector3 &)(prevXForm->operator [](2)),(Vector3 &)(objectToWorld.operator [](2))));
			if (cosAngle < cosAngleToCare)
				isMeshRotating=true;
		}
		else
			isMeshRotating =true;
	}
	else
		isMeshRotating =true;
#endif	//near light source
#endif // CNC3

	// get the light
	lightPosWorld = TheW3DShadowManager->getLightPosWorld(lightIndex);

	// get the object
	meshXform->Get_Translation(&objectCenter);	//current mesh position

	// check if object has a limit/clamp on shadow length and adjust light
	// position of necessary.
	if (m_shadowLengthScale)
	{	//Find light's distance from origin in xy plane
		Real lightXYDistance = sqrt(lightPosWorld.X*lightPosWorld.X + lightPosWorld.Y * lightPosWorld.Y);
		Real newZ=lightXYDistance*m_shadowLengthScale;

		if (newZ > lightPosWorld.Z)
		{	//clamped z component is higher than actual light position allows so adjust it.
			lightPosWorld.Z = newZ;
		}
	}

	if (lightPosWorld != m_lightPosHistory[ lightIndex ][meshIndex])
	{	//Light position has moved, see if enough to matter

		// compute vector from the light to the current object position
		toLight = objectCenter - lightPosWorld;
		toLight.Normalize();

		// compute vector from the previous light to the object position
		toPrevLight = objectCenter - m_lightPosHistory[ lightIndex ][meshIndex];
		toPrevLight.Normalize();

		Real cosAngle = fabs (Vector3::Dot_Product(toLight,toPrevLight));
		if (cosAngle < cosAngleToCare)	//less than 45 degree change
			isLightMoving =true;
	}
	else
	///@todo: Find a better way to deal with this - use maximum extrusion once!  Also avoid hit for units climbing hills.
	if (fabs(objectCenter.Z - prevXForm->operator [](2).W) > SHADOW_EXTRUSION_BUFFER)
		isLightMoving = true;	//treat model rising just like rotation since volume needs update for longer extrusion.

	//A skinned mesh's vertices move with the skeleton while its transform stays put, so none of the
	//tests above can see the change - the silhouette has to be rebuilt every time.
	if (isSkin)
		isMeshRotating = true;

	plan.isSkin = isSkin;
	plan.isMeshRotating = isMeshRotating;
	plan.isLightMoving = isLightMoving;
	plan.lightPosWorld = lightPosWorld;
	plan.objectCenter = objectCenter;
	plan.objectToWorld = objectToWorld;
	plan.rebuildPlanned = FALSE;

	// the rebuild's light and bounds, whenever one is asked for before the budget
	if (isLightMoving || isMeshRotating)
	{
		//
		// transform the light in the world to object space, we
		// care only about the rotation of components for the coordinate
		// system change, not the translations
		//
		Real det;
		D3DXMatrixInverse((D3DXMATRIX*)&worldToObject, &det, (D3DXMATRIX*)&objectToWorld);

		// find out light position in object space
		Matrix4x4::Transform_Vector(worldToObject,lightPosWorld,&lightPosObject);

		//Updating shadow volumes is expensive, so verify that this volume is even visible.

		//Generate bounding box around shadow volume by extruding AABB corners
		AABoxClass box(meshBox);	//copy current mesh bounding box (will be smaller than shadow box).
		SphereClass sphere;			//rough bounding sphere of shadow volume - based on box.
		Vector3 Corners[8];
		Vector3 lightRay;
		Real vectorScale,vectorScaleTemp, vectorScaleMax;
		Real length;

		//Get vertices of top of bounding box
		Corners[0]=box.Center+box.Extent;	//top right corner
		Corners[1]=Corners[0];
		Corners[1].X -= 2.0f*box.Extent.X;		//top left corner
		Corners[2]=Corners[1];
		Corners[2].Y -= 2.0f*box.Extent.Y;		//bottom left corner
		Corners[3]=Corners[2];
		Corners[3].X += 2.0f*box.Extent.X;		//bottom right corner

		//Project top volume corners onto ground plane
		lightRay = Corners[0] - lightPosWorld;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScaleMax=vectorScale=(Real)fabs((Corners[0].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[4]=Corners[0]+lightRay*vectorScale;
		vectorScaleMax *= length;

		lightRay = Corners[1] - lightPosWorld;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScaleTemp=(Real)fabs((Corners[1].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[5]=Corners[1]+lightRay*vectorScaleTemp;
		vectorScaleTemp *= length;

		if (vectorScaleTemp > vectorScaleMax)
			vectorScaleMax=vectorScaleTemp;	//keep track of maximum required extrusion length.

		lightRay = Corners[2] - lightPosWorld;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScale=(Real)fabs((Corners[2].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[6]=Corners[2]+lightRay*vectorScale;
		vectorScale *= length;

		if (vectorScale > vectorScaleMax)
			vectorScaleMax=vectorScale;	//keep track of maximum required extrusion length.

		lightRay = Corners[3] - lightPosWorld;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScaleTemp=(Real)fabs((Corners[3].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[7]=Corners[3]+lightRay*vectorScaleTemp;
		vectorScaleTemp *= length;

		if (vectorScaleTemp > vectorScaleMax)
			vectorScaleMax=vectorScaleTemp;	//keep track of maximum required extrusion length.

		box.Init(Corners, 8);	//generate a new bounding box
		sphere.Init(box.Center,box.Extent.Length());	//generate object space bounding sphere containing box.

		CollisionMath::OverlapType result=CollisionMath::Overlap_Test(*shadowCameraFrustum,sphere);
		if (result == CollisionMath::OVERLAPPED)	//do a more accurate test
			result=CollisionMath::Overlap_Test(*shadowCameraFrustum, box);
		
		plan.rebuildPlanned = TRUE;
		plan.lightPosObject = lightPosObject;
		plan.box = box;
		plan.sphere = sphere;
		plan.vectorScaleMax = vectorScaleMax;
		plan.view = result;
	}
}

/* (G233, 2026-12-22) The planning, the commits and the rebuilds of the volumes were 1.4 of the 13.9 milliseconds a picture of a big
	 battle took on the main thread (64 computer players, minute 17), and they need nothing of what the main thread does while it draws
	 the ground, the units and the buildings: so they run beside it (SideJobs), from the moment the picture's models stand in their
	 poses until the volumes' turn comes.  Two things are left for the main thread then: a volume kept in a vertex buffer of the card,
	 which is made anew when a building goes up or the sun moves (s_lateVolumes), and a caster whose model may be written by whoever
	 asks where it is - a part of another model, one of the few whose bounds are taken from its pose (s_lateShadows). */
struct LateShadowVolume
{
	W3DVolumetricShadow *Shadow;
	MeshClass *Mesh;
	Int MeshIndex;
	Int LightIndex;
	Vector3 LightPosObject;
	Real ExtrudeDistance;
	Bool Skin;
};
static Bool s_besideDrawing = FALSE;		///< the volumes are being prepared beside the main thread's drawing
static std::vector<LateShadowVolume> s_lateVolumes;
static std::vector<W3DVolumetricShadow *> s_lateShadows;

/** A rebuild made at once, on the main thread, with its own scratch. */
void W3DVolumetricShadow::rebuildAtOnce(Int meshIndex, Int lightIndex, MeshClass *mesh, Bool isSkin, const Vector3 &lightPosObject, Real extrudeDistance)
{
	W3DShadowGeometryMesh *geomMesh=m_geometry->getMesh(meshIndex);
	const UnsignedInt numPolys = geomMesh->GetNumPolygon() > 0 ? (UnsignedInt)geomMesh->GetNumPolygon() : 1;
	if (s_serialStatus.size() < numPolys)
		s_serialStatus.resize(numPolys);
	if (isSkin)
	{
		if (s_serialVerts.size() < (UnsignedInt)geomMesh->getNumSourceVerts())
			s_serialVerts.resize(geomMesh->getNumSourceVerts());
		if (s_serialNormals.size() < numPolys)
			s_serialNormals.resize(numPolys);
	}
	const Int64 atOnce = Clock_Ticks();		// (G210)
	runRebuild(meshIndex, lightIndex, mesh, isSkin, lightPosObject, extrudeDistance,
		isSkin ? &s_serialVerts[0] : NULL, isSkin ? &s_serialNormals[0] : NULL, &s_serialStatus[0]);
	const Int64 took = Clock_Ticks() - atOnce;
	++s_atOnceCount;
	s_atOncePolys += (Int)numPolys;
	s_atOnceTicks += took;
	if (took > s_atOnceLongest)
	{
		s_atOnceLongest = took;
		snprintf(s_atOnceName, sizeof(s_atOnceName), "%s", mesh ? mesh->Get_Name() : "?");
	}
}

void W3DVolumetricShadow::listVolume(Int lightIndex, Int meshIndex)
{
	W3DBufferManager::W3DVertexBufferSlot *vbSlot=m_shadowVolumeVB[ lightIndex ][ meshIndex ];
	if (vbSlot)
	{	//add to static mesh volume list.
		W3DBufferManager::W3DRenderTask *oldTask=vbSlot->m_VB->m_renderTaskList;
		vbSlot->m_VB->m_renderTaskList=&m_shadowVolumeRenderTask[ lightIndex ][ meshIndex ];
		vbSlot->m_VB->m_renderTaskList->m_nextTask=oldTask;
	}
	else
	{
		TheW3DVolumetricShadowManager->addDynamicShadowTask(&m_shadowVolumeRenderTask[ lightIndex ][ meshIndex ]);
	}
}

/** updateMeshVolume from its first touch of anything shared, from the plan. */
Bool W3DVolumetricShadow::commitMeshVolume(const MeshVolumePlan &plan, Int meshIndex, Int lightIndex)
{
	Bool late = FALSE;		// (G233)
	MeshClass *mesh = plan.mesh;
	W3DShadowGeometryMesh *geomMesh=m_geometry->getMesh(meshIndex);
	const Bool isSkin = plan.isSkin;
	Bool isMeshRotating = plan.isMeshRotating;
	const Bool isLightMoving = plan.isLightMoving;
	const Vector3 lightPosWorld = plan.lightPosWorld;
	const Vector3 objectCenter = plan.objectCenter;
	const Matrix4x4 objectToWorld = plan.objectToWorld;

	/* That rebuild is the most expensive thing a shadow does, and an army of infantry asks for it
		 once per soldier per frame: 420 Rangers on screen were a tenth of the frame in shadows alone.
		 So a frame rebuilds at most SKIN_SHADOW_REBUILDS_PER_FRAME skinned volumes, and any past that
		 keep last frame's pose, but never one older than SKIN_SHADOW_MAX_AGE_FRAMES: a stale one is
		 rebuilt whatever the budget says, which bounds how far a shadow's arms can lag its body. The
		 volume still moves with the unit either way; only the pose waits. Drawing only, so the logic
		 never sees it. */
	if (isSkin && !isLightMoving && m_shadowVolume[ lightIndex ][meshIndex])
	{
		enum { SKIN_SHADOW_REBUILDS_PER_FRAME = 64, SKIN_SHADOW_MAX_AGE_FRAMES = 6 };
		static UnsignedInt s_budgetFrame = 0;		// (Multi-Core 27) this path's own: a picture takes one path or the other
		static Int s_rebuildsThisFrame = 0;
		const UnsignedInt frame = WW3D::Get_Frame_Count();
		if (frame != s_budgetFrame)
		{
			s_budgetFrame = frame;
			s_rebuildsThisFrame = 0;
		}
		const Bool isStale = frame - m_skinRebuiltOnFrame[ lightIndex ][meshIndex] >= SKIN_SHADOW_MAX_AGE_FRAMES;
		if (!isStale && s_rebuildsThisFrame >= SKIN_SHADOW_REBUILDS_PER_FRAME)
			isMeshRotating = false;
		else
		{
			++s_rebuildsThisFrame;
			m_skinRebuiltOnFrame[ lightIndex ][meshIndex] = frame;
		}
	}

	if (isLightMoving || isMeshRotating)
	{
		Vector3 lightPosObject = plan.lightPosObject;
		AABoxClass box(plan.box);
		SphereClass sphere(plan.sphere);
		const Real vectorScaleMax = plan.vectorScaleMax;
		const CollisionMath::OverlapType result = plan.view;
		if (result != CollisionMath::OUTSIDE)
		{
			//
			// reset the silhouette data and build a new one from this light
			// source perspective
			//

			if (isSkin)
			{	// (Multi-Core 17) whether it can be posed is asked here; the pose itself is made with the
				// rebuild, into the rebuild's own room (runRebuild).
				if (!canPoseSkinMesh(geomMesh, mesh))
					return FALSE;
			}
			else
			if (m_numSilhouetteIndices[meshIndex] != 0)
			{	//this silhouette was built before and is being updated.
				//this probably means it will change again in the future.
				//make future updates faster by pre-caching face normals.
				geomMesh->buildPolygonNormals();
			}
			// (Multi-Core 17) the model's neighbor list, which every silhouette of the model reads, is made
			// here on this thread if it never was, not by whichever helper reached it first.
			if (!geomMesh->m_polyNeighbors)
				geomMesh->buildPolygonNeighbors();

			// (Multi-Core 17) the allocations come before the silhouette now: they read only its largest
			// size (m_maxSilhouetteEntries), never the silhouette, so the silhouette can be built later.
			//
			// in a multiple shadow situation we would be allocating a volume
			// for this current shadow light, not the 0 index volume all the time
			//
			if (!m_shadowVolume[ lightIndex ][meshIndex])
				allocateShadowVolume( lightIndex,meshIndex );
			if (isSkin && !(m_shadowVolume[ lightIndex ][meshIndex]->GetFlags() & SHADOW_DYNAMIC))
			{	//a skin is animated by definition - never bother with static vertex buffers
				m_shadowVolume[ lightIndex ][meshIndex]->SetFlags(
					m_shadowVolume[ lightIndex ][meshIndex]->GetFlags() | SHADOW_DYNAMIC);
				resetShadowVolume( lightIndex,meshIndex );
				allocateShadowVolume( lightIndex,meshIndex );	//now allocates system memory for the volume
			}
			if( m_shadowVolumeVB[ lightIndex ][meshIndex] )
			{	//Updating an existing vertex buffer shadow volume.  This means we're
				//probably dealing with an animated mesh.  Update flags to reflect this fact.
				if (isMeshRotating || isLightMoving)
				{
					if (isMeshRotating)
					{	//rotating meshes will most likely need updates each frame, so stop using static vertex buffers.
						m_shadowVolume[ lightIndex ][meshIndex]->SetFlags(
							m_shadowVolume[ lightIndex ][meshIndex]->GetFlags() | SHADOW_DYNAMIC);
					}
					//release memory used to store vertices/polygons
					resetShadowVolume( lightIndex,meshIndex );	//free vertex buffers since not used for dynamic.
					//Resize the shadow volume since we'll need room to store the vertices in memory instead of VB.
					allocateShadowVolume( lightIndex,meshIndex );
				}
			}

			//
			// construct the shadow volume at this light position in the
			// passed shadow volume geometry index: (Multi-Core 17) a dynamic volume on the helpers once the
			// update pass is through (runDeferredRebuilds), a static one here at once, as before
			//
			if ((m_shadowVolume[ lightIndex ][meshIndex]->GetFlags() & SHADOW_DYNAMIC) && s_deferRebuilds)
			{
				ShadowRebuildJob job;
				job.Shadow = this;
				job.Mesh = mesh;
				job.MeshIndex = meshIndex;
				job.LightIndex = lightIndex;
				job.LightPosObject = lightPosObject;
				job.ExtrudeDistance = vectorScaleMax;
				job.Skin = isSkin;
				job.VertexOffset = 0;
				job.NormalOffset = 0;
				job.StatusOffset = 0;
				s_rebuildJobs.push_back(job);
			}
			else if (s_besideDrawing)
			{	// (G233) it goes into a vertex buffer of the card: the main thread's
				LateShadowVolume volume;
				volume.Shadow = this;
				volume.Mesh = mesh;
				volume.MeshIndex = meshIndex;
				volume.LightIndex = lightIndex;
				volume.LightPosObject = lightPosObject;
				volume.ExtrudeDistance = vectorScaleMax;
				volume.Skin = isSkin;
				s_lateVolumes.push_back(volume);
				late = TRUE;
			}
			else
				rebuildAtOnce(meshIndex, lightIndex, mesh, isSkin, lightPosObject, vectorScaleMax);

			//
			// store the current light position and orientation that
			// we constructed shadow info at
			//
			m_objectXformHistory[ lightIndex ][meshIndex] = objectToWorld;
			m_lightPosHistory[lightIndex][meshIndex] = lightPosWorld;

			box.Translate(-objectCenter);	//translate box to object space.
			m_shadowVolume[ lightIndex ][meshIndex]->setBoundingBox(box);
			sphere.Center -= objectCenter;
			m_shadowVolume[ lightIndex ][meshIndex]->setBoundingSphere(sphere);
			m_shadowVolume[ lightIndex ][meshIndex]->setVisibleState(Geometry::STATE_VISIBLE);	//this volume needs rendering.
		}//end if inside view frustum
		else
		if (m_shadowVolume[ lightIndex ][meshIndex])
		{	//outside view frustum, shadow wasn't updated.
			box.Translate(-objectCenter);	//translate box to object space.
			m_shadowVolume[ lightIndex ][meshIndex]->setBoundingBox(box);
			sphere.Center -= objectCenter;
			m_shadowVolume[ lightIndex ][meshIndex]->setBoundingSphere(sphere);
			m_shadowVolume[ lightIndex ][meshIndex]->setVisibleState(Geometry::STATE_INVISIBLE);
		}
	}  // end if
	else
	{	//not reconstructing volume, so don't know if visible or not.
		if (m_shadowVolume[ lightIndex ][meshIndex])
			m_shadowVolume[ lightIndex ][meshIndex]->setVisibleState(Geometry::STATE_UNKNOWN);
	}
	return late;
}

/** updateVolumes' rest, mesh by mesh after its commit: the visible state and the render task lists. */
void W3DVolumetricShadow::commitUpdate(const MeshVolumePlan *plans, const UnsignedByte *actions, Bool parentVis)
{
	const Int meshCount = m_geometry->getMeshCount();
	for (Int i = 0; i < MAX_SHADOW_LIGHTS; i++)
	{
		for (Int j=0; j<meshCount; j++)
		{
			const UnsignedByte action = actions[ i * meshCount + j ];
			if (action == PLAN_NOTHING)
				continue;
			if (action == PLAN_LIST)
			{	// (Multi-Core 28) a volume left as it was and in view: only its place in the lists
				listVolume(i, j);
				continue;
			}
			const MeshVolumePlan &plan = plans[ i * meshCount + j ];
			if (commitMeshVolume(plan, j, i))
				continue;		// (G233) made and listed by the main thread (finishBegunVolumes)
			if (m_shadowVolume[i][j])
			{
				if(m_shadowVolume[i][j]->getVisibleState() ==	Geometry::STATE_UNKNOWN)
				{
					if (parentVis)
						m_shadowVolume[i][j]->setVisibleState(Geometry::STATE_VISIBLE);
					else if (plan.keptTested)
						m_shadowVolume[i][j]->setVisibleState(plan.keptState);
					else
					{	// not reached: a volume left unknown was there when it was planned
						SphereClass keptSphere=m_shadowVolume[i][j]->getBoundingSphere();
						keptSphere.Center += plan.meshXform->Get_Translation();
						CollisionMath::OverlapType result=CollisionMath::Overlap_Test(*shadowCameraFrustum,keptSphere);
						if (result == CollisionMath::OVERLAPPED)
						{
							AABoxClass keptBox=m_shadowVolume[i][j]->getBoundingBox();
							keptBox.Translate(plan.meshXform->Get_Translation());
							if (CollisionMath::Overlap_Test(*shadowCameraFrustum,keptBox) != CollisionMath::OUTSIDE)
								m_shadowVolume[i][j]->setVisibleState(Geometry::STATE_VISIBLE);
							else
								m_shadowVolume[i][j]->setVisibleState(Geometry::STATE_INVISIBLE);
						}
						else
							m_shadowVolume[i][j]->setVisibleState((Geometry::VisibleState)result);
					}
				}
				if (m_shadowVolume[i][j]->getVisibleState() ==	Geometry::STATE_VISIBLE)
				{	//shadow volume is visible.  Add it to list of rendertasks.
					listVolume(i, j);
				}
			}
		}
	}
}

// (Multi-Core 27) the manager's shadows, their plans' places, and what each plan said
static std::vector<W3DVolumetricShadow *> s_planShadows;
static std::vector<UnsignedInt> s_planFirst;
static std::vector<W3DVolumetricShadow::MeshVolumePlan> s_meshPlans;
static std::vector<UnsignedByte> s_meshActions;		///< (Multi-Core 28) PLAN_NOTHING, PLAN_LIST or PLAN_COMMIT, a mesh apiece
static std::vector<UnsignedByte> s_planUpdates;		///< (Multi-Core 28) whether the shadow's commit has anything to do
static std::vector<UnsignedByte> s_planParentVis;
/* A caster that is a part of another model (its render object has a container) brings that container's parts up
	 to date when its meshes' transforms are asked for (Validate_Transform walks up to the top container), and the
	 container may be another shadow's caster: its plan is made here, before the fork, so no two jobs ever bring the
	 same model's parts up to date.  The pose jobs leave such parts to their containers the same way. */
static std::vector<UnsignedByte> s_planHere;

/** (Multi-Core 28) A shadow's plan, and whether its commit has anything to do: a shadow out of reach of the view
	 (Update's early returns), and one whose meshes all say PLAN_NOTHING, is passed over without being looked at. */
void W3DVolumetricShadow::planShadow(Int index)
{
	W3DVolumetricShadow *shadow = s_planShadows[ index ];
	const UnsignedInt first = s_planFirst[ index ];
	Bool parentVis = FALSE;
	UnsignedByte work = 0;
	if (shadow->planUpdate(s_meshPlans.data() + first, s_meshActions.data() + first, parentVis))
	{
		const UnsignedInt plans = (UnsignedInt)shadow->planCount();
		for (UnsignedInt plan = 0; plan < plans; ++plan)
			work |= s_meshActions[ first + plan ];
	}
	s_planUpdates[ index ] = work != 0 ? 1 : 0;
	s_planParentVis[ index ] = parentVis ? 1 : 0;
}

void W3DVolumetricShadow::planJob(Int index, void *)
{
	if (s_planHere[ index ])
		return;
	planShadow(index);
}

/** (G144) what a picture needs of the shadow in a slot of the manager's, looked at on a helper: 0 where nothing is drawn of it,
	* else its plans' count plus one, with SLOT_PLANNED_HERE for one the main thread plans. */
static std::vector<UnsignedShort> s_slotLooks;
enum { SLOT_PLANNED_HERE = 0x8000, SLOT_PLANS_MASK = 0x7fff, SLOT_LATE = 0xffff };		// SLOT_LATE: (G233) the whole shadow is the main thread's

void W3DVolumetricShadowManager::lookAtSlotJob( Int slot, void *manager )
{
	const std::vector<W3DVolumetricShadow *> &slots = ((W3DVolumetricShadowManager *)manager)->m_shadowSlots;
	enum { SLOTS_AHEAD = 6 };
	if (slot + SLOTS_AHEAD < (Int)slots.size() && slots[ slot + SLOTS_AHEAD ])
	{
		OBJECT_PREFETCH(slots[ slot + SLOTS_AHEAD ]);
		OBJECT_PREFETCH(&slots[ slot + SLOTS_AHEAD ]->m_geometry);
	}
	UnsignedShort look = 0;
	W3DVolumetricShadow *shadow = slots[ slot ];
	if (shadow && shadow->m_isEnabled && !shadow->m_isInvisibleEnabled)
	{
		RenderObjClass *caster = shadow->m_robj;
		look = (UnsignedShort)(1 + shadow->planCount());
		if (caster == NULL || caster->Get_Container() != NULL)
			look |= SLOT_PLANNED_HERE;
		if (s_besideDrawing && ((look & SLOT_PLANNED_HERE) || W3DModelDraw::isPosedCullModel(caster)))
			look = SLOT_LATE;
	}
	s_slotLooks[ slot ] = look;
}

// addSilhouetteEdge ==========================================================
// It has been determined that the polygon neighbor in the "neighborIndex"
// of "visible" needs to be added to the silhouette.  We will add those two
// vertex indices to the silhouette in the order they were specified in 
// "visible" to assure that the constructed edge is in counter clockwise order
// ============================================================================
void W3DVolumetricShadow::addSilhouetteEdge(Int meshIndex, PolyNeighbor *visible, PolyNeighbor *hidden )
{
	Int i;
	Int neighborIndex = 0;
	Short visibleIndexList[ 3 ];
	Short edgeStart, edgeEnd;

	W3DShadowGeometryMesh *geomMesh=m_geometry->getMesh(meshIndex);

	// sanity
	assert( visible && hidden );

	//
	// which index in the neighbor list of "visible" refers to the 
	// polygon "hidden"
	//
	for( i = 0; i < MAX_POLYGON_NEIGHBORS; i++ )
	{

		if( visible->neighbor[ i ].neighborIndex == hidden->myIndex )
		{

			neighborIndex = i;
			break;  // exit for

		}  // end if

	}  // end for i

	// get the three vertex indices of "visible"
	geomMesh->GetPolygonIndex( visible->myIndex, visibleIndexList );

	//
	// we know that 2 of the 3 vertex indices will be present in the edge.
	// will construct the edge as follows to ensure we have counter 
	// clockwise order.  note that this assumes the vertices of the
	// polygons specified in the geometry are in counter clockwise order,
	// which they are
	//
	// 1) [ v1  Absent, v2 Present, v3 Present ] -> edge = (v2, v3)
	// 2) [ v1 Present, v2  Absent, v3 Present ] -> edge = (v3, v1)
	// 3) [ v1 Present, v2 Present, v3 Absent  ] -> edge = (v1, v2)
	//
	if( (visibleIndexList[ 0 ] != 
			 visible->neighbor[ neighborIndex ].neighborEdgeIndex[ 0 ]) &&
			(visibleIndexList[ 0 ] != 
			visible->neighbor[ neighborIndex ].neighborEdgeIndex[ 1 ]) )
	{

		// case 1 above
		edgeStart = visibleIndexList[ 1 ];
		edgeEnd = visibleIndexList[ 2 ];

	}  // end if
	else if( (visibleIndexList[ 1 ] != 
					 visible->neighbor[ neighborIndex ].neighborEdgeIndex[ 0 ]) &&
					 (visibleIndexList[ 1 ] != 
					 visible->neighbor[ neighborIndex ].neighborEdgeIndex[ 1 ]) )
	{

		// case 2 above
		edgeStart = visibleIndexList[ 2 ];
		edgeEnd = visibleIndexList[ 0 ];

	}  // end if
	else
	{

		// case 3 above
		edgeStart = visibleIndexList[ 0 ];
		edgeEnd = visibleIndexList[ 1 ];

	}  // end if

	// add to silhouette edge list
	addSilhouetteIndices(meshIndex, edgeStart, edgeEnd );

}  // end addSilhouetteEdge

// addNeighborlessEdges =======================================================
// Given a polygon neighbor information, it has been determined that this
// polygon is visible and has edges which are not connected to other 
// polygons, these edges need to be added to the silhouette.  The edge(s)
// must be added in such an order that we create silhouette edges in a
// counter clockwise order.
// ============================================================================
void W3DVolumetricShadow::addNeighborlessEdges(Int meshIndex, PolyNeighbor *us )
{
	Short vertexIndexList[ 3 ];
	Int i, j;
	Short edgeStart, edgeEnd;
	Bool addEdge;

	// sanity
	assert( us );

	W3DShadowGeometryMesh *geomMesh = m_geometry->getMesh(meshIndex);

	// get the vertex index list from the geometry
	geomMesh->GetPolygonIndex( us->myIndex, vertexIndexList );

	//
	// go through each edge, if these indices to NOT appear TOGETHER in
	// neighbor list then we must add it.
	//
	for( i = 0; i < 3; i++ )
	{

		// get the edge start and end vertex indices
		edgeStart = vertexIndexList[ i ];
		if( i == 2 )
			edgeEnd = vertexIndexList[ 0 ];  // wraps to begging of list
		else
			edgeEnd = vertexIndexList[ i + 1 ];

		// do these two vertices appear in a neighbor list of the poly?
		addEdge = TRUE;
		for( j = 0; j < MAX_POLYGON_NEIGHBORS; j++ )
		{

			if( us->neighbor[ j ].neighborIndex != NO_NEIGHBOR )
			{

				if( (us->neighbor[ j ].neighborEdgeIndex[ 0 ] == edgeStart &&
						 us->neighbor[ j ].neighborEdgeIndex[ 1 ] == edgeEnd) ||
						(us->neighbor[ j ].neighborEdgeIndex[ 1 ] == edgeStart &&
						 us->neighbor[ j ].neighborEdgeIndex[ 0 ] == edgeEnd) )
				{

					addEdge = FALSE;
					break;  // exit for j, no need to search on

				}  // end if

			}  // end if

		}  // end for j

		// add the edge if no neighbors have that edge
		if( addEdge == TRUE )
		{

			addSilhouetteIndices(meshIndex, edgeStart, edgeEnd );

		}  // end if

	}  // end for i

}  // end addNeighborlessEdges

// addSilhouetteIndices =======================================================
// Add these two indices to the silhouette data
// ============================================================================
void W3DVolumetricShadow::addSilhouetteIndices(Int meshIndex, Short edgeStart, Short edgeEnd )
{

//	DBGPRINTF(( "addSilhouetteIndices: Adding (%d,%d), the storage before the add is = (%d/%d)\n",
//							edgeStart, edgeEnd, m_numSilhouetteIndices, m_maxSilhouetteEntries ));

	// add to silhouette edge list
	assert( m_numSilhouetteIndices[meshIndex] < m_maxSilhouetteEntries[meshIndex] );
	m_silhouetteIndex[meshIndex][ m_numSilhouetteIndices[meshIndex]++ ] = edgeStart;
	assert( m_numSilhouetteIndices[meshIndex] < m_maxSilhouetteEntries[meshIndex] );
	m_silhouetteIndex[meshIndex][ m_numSilhouetteIndices[meshIndex]++ ] = edgeEnd;

}  // end if

// buildSilhouette ============================================================
// Given a light position, and our polygon neighbor information this will
// build the silhouette of the object edges from the given light position
// ============================================================================
void W3DVolumetricShadow::buildSilhouette(Int meshIndex, Vector3 *lightPosObject, const Vector3 *posedVerts, const Vector3 *posedNormals, Byte *status)
{
	PolyNeighbor *polyNeighbor;  // the poly we're looking at right now
	Vector3 lightVector;  // vector from light to polygon
	Bool visibleNeighborless;
	Int numPolys;  // number of polys in our geometry
	W3DShadowGeometryMesh *geomMesh;
	Int i, j;
	Int meshEdgeStart=0; //index to first edge contributed by specific mesh

	//
	// go through each of our shadow geometry polygon info and find out
	// which polys are visible from this light source and which ones are not
	//

	geomMesh = m_geometry->getMesh(meshIndex);

	//record where this meshes indices will begin.
	meshEdgeStart=m_numSilhouetteIndices[meshIndex];

	numPolys = geomMesh->GetNumPolygon();
	for( i = 0; i < numPolys; i++ )
	{
		Short poly[ 3 ];

		// take this opportunity to initialize our processing flags to zero.  (Multi-Core 17) The flags
		// are the caller's, one a polygon: in the model's shared neighbor list two shadows of the same
		// model built at once would read each other's.
		status[ i ] = 0;

		// get the normal for this polygon (a skin's from its pose)
		const Vector3& normal = posedNormals ? posedNormals[ i ] : geomMesh->GetPolygonNormal(i);

		// get the vertex indices at this polygon
		geomMesh->GetPolygonIndex( i, poly );

		//
		// find out "lightVector" to this polygon
		//
		// since our light source could be very close to the object and that
		// would change the shadow we are going to say that the light vector
		// is from the light position to one of the vertices in the polygon.
		// To be more correct we should use the center of the polygon but
		// this is a good approximation ... an ever broader approximation that
		// we could use would be the object center
		//
		const Vector3& vertex = posedVerts ? posedVerts[ poly[ 0 ] ] : geomMesh->GetVertex( poly[ 0 ] );
		lightVector= vertex - *lightPosObject;

		//
		// dot the light vector with the normal of the polygon to see if the
		// poly is visible from this location
		//
		if( Vector3::Dot_Product( lightVector, normal ) < 0.0f )
			BitSet( status[ i ], POLY_VISIBLE );

	}  // end for i

	//
	// check all our polys using our poly neighbors, where one poly neighbor
	// is not the same visible status as a neighbor that represents a
	// silhouette edge
	//
	for( i = 0; i < numPolys; i++ )
	{
		PolyNeighbor *otherNeighbor;

		// get this poly neighbor ... this is "us"
		polyNeighbor = geomMesh->GetPolyNeighbor( i );

		// initialize ourselves to not be a visible edge
		visibleNeighborless = FALSE;

		// check our 3 potential neighbors
		for( j = 0; j < MAX_POLYGON_NEIGHBORS; j++ )
		{

			// initialize this neighbor to nuttin
			otherNeighbor = NULL;
			Int otherIndex = 0;

			// get our neighbor if present and cull them if processed
			if( polyNeighbor->neighbor[ j ].neighborIndex != NO_NEIGHBOR )
			{

				// get the jth polygon neighbor ... this is "them"
				otherIndex = polyNeighbor->neighbor[ j ].neighborIndex;
				otherNeighbor = 
					geomMesh->GetPolyNeighbor( otherIndex );

				//
				// ignore neighbors that are marked as processed as those
				// onces have already detected edges if present
				//
				if( BitTest( status[ otherIndex ], POLY_PROCESSED ) )
					continue;  // for j

			}  // end if

			//
			// finally, if our own visible status is different from our 
			// neighbor visible status then that defines an edge we must
			// add to the silhouette.  Also, a visible polygon that has
			// no neighbor automatically makes a silhouette edge.  Note that
			// if we have no neighbor we just record the fact that we have
			// real model end edges to add after this inner j loop;
			//
			if( BitTest( status[ i ], POLY_VISIBLE ) )
			{

				// check for no neighbor edges
				if( otherNeighbor == NULL )
				{

					visibleNeighborless = TRUE;

				}  // end if
				else if( BitTest( status[ otherIndex ], POLY_VISIBLE ) == FALSE )
				{

					// "we" are visible and "they" are not
					addSilhouetteEdge(meshIndex, polyNeighbor, otherNeighbor );

				}  // end if

			}  // end if
			else if( otherNeighbor != NULL &&
							 BitTest( status[ otherIndex ], POLY_VISIBLE ) )
			{

				// "they" are visible and "we" are not
				addSilhouetteEdge(meshIndex, otherNeighbor, polyNeighbor );

			}  // end else

		}  // end for j

		//
		// if this polygon is visible, add any edges that are not
		// neighbors of adjacent polygons.
		//
		if( visibleNeighborless == TRUE )
		{

			addNeighborlessEdges(meshIndex, polyNeighbor );

		}  // end if

		//
		// this polyNeighbor is now considered "processed", any other
		// polygons that reference back to this one can ignore their
		// processing cause any edges were already detected
		//
		BitSet( status[ i ], POLY_PROCESSED );

	}  // end for i
	
	//record number of edge indices contrinuted by this mesh
	m_numIndicesPerMesh[meshIndex]=m_numSilhouetteIndices[meshIndex]-meshEdgeStart;
	
}  // end buildSilhouette

// constructVolume ============================================================
// Given a fresh new geometry class called "shadowVolume" to hold the actual
// shadow volume data, this method will create the shadow volume polygons
// given the information in the current silhouette of this Shadow and the
// light source position.  
//
// The light source should be in object space and the shadow volume polygon 
// data is also constructed in object space.
//
// The polygon we will create for a given edge will be that edge extruded
// out in the direction away from the light source.  This conceptual 4 sided
// polygon is however broken up into two triangles for storage.
//
// This version is designed to construct the volume inside a system memory
// buffer - to be rendered via a dynamic vertex buffer.
//
// ============================================================================
void W3DVolumetricShadow::constructVolume( Vector3 *lightPosObject,Real shadowExtrudeDistance, Int volumeIndex, Int meshIndex, const Vector3 *posedVerts )
{
	Geometry *shadowVolume;
	Vector3 extrude2;  // the polypoints extruded from edge and light
	Short indexList[ 3 ];
	Int i,k;
	Int vertexCount;
	Int polygonCount;
	Int indicesPerMesh;
	W3DShadowGeometryMesh *geomMesh;

	// sanity
	if( volumeIndex < 0 || 
			volumeIndex >= MAX_SHADOW_LIGHTS ||
			lightPosObject == NULL )
	{

		assert( 0 );
		return;

	}  // end if

	// get the geometry struct we're storing the actual shadow volume data in
	shadowVolume = m_shadowVolume[ volumeIndex ][meshIndex];

	if( shadowVolume == NULL )
	{

//		DBGPRINTF(( "No volume allocated at index '%d'\n", volumeIndex ));
		assert( 0 );
		return;

	}  // end if

	// step through each of the silhouette pairs
	vertexCount = 0;
	polygonCount = 0;

	indicesPerMesh=m_numIndicesPerMesh[meshIndex];
	if (!indicesPerMesh)
		return;	//nothing to draw

	geomMesh = m_geometry->getMesh(meshIndex);

	shadowVolume->SetNumActivePolygon(0);
	shadowVolume->SetNumActiveVertex(0);

#ifdef RECORD_SHADOW_STRIP_STATS
	Int numStrips=0;	//keeps track of number of strips generated.
	Int stripLength=1;	//keeps track of segments in strip (each being 2 triangles).
	Int maxStripLength=0;	//keeps track of longest strip generated.
#endif

	Short *silhouetteIndices=m_silhouetteIndex[meshIndex];

	//Initialize first strip info
	Short stripStartIndex=silhouetteIndices[ 0 ];
	Short stripStartVertex=0;

	//Insert the first vertex and extrusion into strip.
	// get edge point
	const Vector3& ev2=  // second edge of silhouette
		(posedVerts ? posedVerts[ silhouetteIndices[ 0 ] ] : geomMesh->GetVertex( silhouetteIndices[ 0 ] ));

	// take one edge point and extrude away from the light
	extrude2 = ev2 - *lightPosObject;
	extrude2 *= shadowExtrudeDistance;
	extrude2 += ev2;

	shadowVolume->SetVertex( vertexCount, &ev2 );
	shadowVolume->SetVertex( vertexCount + 1, &extrude2 );

	vertexCount=2;
	Int lastEdgeVertex2Index=0;
	Int lastExtrude2Index=1;

	for( i = 0; i < indicesPerMesh; i += 2 )
	{
		Short currentEdgeEnd=silhouetteIndices[i+1];

		//look for edge connected to this one and move it next to this edge
		//in index list.  Rendering edges back-to-back improves vertex cache usage.
		for (k=i+2; k<indicesPerMesh; k+=2)
			if (silhouetteIndices[k]==currentEdgeEnd)
			{	//swap the two edges
				Int tempIndex=*(Int *)(&silhouetteIndices[i+2]);
				*(Int *)&silhouetteIndices[i+2]=*(Int *)&silhouetteIndices[k];
				*(Int *)&silhouetteIndices[k]=tempIndex;
				break;
			}

		if (k >= indicesPerMesh)
		{	//reached end of strip. Insert final edge.
			//Check if last edge wraps around to start.
			if (currentEdgeEnd == stripStartIndex)
			{	//add end of strip that wraps around to start (forming closed cylinder/shape)
				//
				// add the polygon consisting of the two edge vertices and the
				// first extruded point
				//
				indexList[ 0 ] = lastEdgeVertex2Index;  // lastedgeVertex2 index
				indexList[ 1 ] = lastExtrude2Index;  // lastextrude2 index
				indexList[ 2 ] = stripStartVertex;  // edgeVertex2 index
				shadowVolume->SetPolygonIndex( polygonCount, indexList );

				indexList[ 0 ] = stripStartVertex;  // edgeVertex2 index
				indexList[ 1 ] = lastExtrude2Index;  // extrude1 index
				indexList[ 2 ] = stripStartVertex+1;  // extrude2 index
				shadowVolume->SetPolygonIndex( polygonCount + 1, indexList );
			}
			else
			{	//add end of strip.  Finishes the last 2 polygons.
				const Vector3& ev=(posedVerts ? posedVerts[ currentEdgeEnd ] : geomMesh->GetVertex(currentEdgeEnd));
				shadowVolume->SetVertex( vertexCount, &ev );

				//
				// add the polygon consisting of the two edge vertices and the
				// first extruded point
				//
				indexList[ 0 ] = lastEdgeVertex2Index;  // lastedgeVertex2 index
				indexList[ 1 ] = lastExtrude2Index;  // lastextrude2 index
				indexList[ 2 ] = vertexCount;  // edgeVertex2 index
				shadowVolume->SetPolygonIndex( polygonCount, indexList );

				// take the other edge point and extrude away from light
				extrude2 = ev - *lightPosObject;
				extrude2 *= shadowExtrudeDistance;
				extrude2 += ev;
				// add the one new vertex
				shadowVolume->SetVertex( vertexCount + 1, &extrude2 );

				indexList[ 0 ] = vertexCount;  // edgeVertex2 index
				indexList[ 1 ] = lastExtrude2Index;  // extrude1 index
				indexList[ 2 ] = vertexCount+1;  // extrude2 index
				shadowVolume->SetPolygonIndex( polygonCount + 1, indexList );

				lastEdgeVertex2Index=vertexCount;
				lastExtrude2Index=vertexCount+1;
				vertexCount += 2;
			}

			if ((i+2) >= indicesPerMesh)
			{	//finished with all silhouette edges
				polygonCount += 2;
#ifdef RECORD_SHADOW_STRIP_STATS
				numStrips++;
#endif
				break;	//reached end of all edges
			}
	
			//Start a new strip by adding first vertex and extrusion.
			const Vector3& ev=(posedVerts ? posedVerts[ silhouetteIndices[ i+2 ] ] : geomMesh->GetVertex( silhouetteIndices[ i+2 ] ));
			// take one edge point and extrude away from the light
			extrude2 = ev - *lightPosObject;
			extrude2 *= shadowExtrudeDistance;
			extrude2 += ev;

			lastEdgeVertex2Index=vertexCount;
			lastExtrude2Index=vertexCount + 1;
			//record start of new strip info
			stripStartIndex=silhouetteIndices[ i+2 ];
			stripStartVertex=lastEdgeVertex2Index;

			shadowVolume->SetVertex( lastEdgeVertex2Index, &ev );
			shadowVolume->SetVertex( lastExtrude2Index, &extrude2 );
			vertexCount += 2;

			polygonCount += 2;
#ifdef RECORD_SHADOW_STRIP_STATS
			numStrips++;
			stripLength=1;
#endif
			continue;
		}
		else
		{	//continue existing strip by adding extra vertex and extrusion

			const Vector3& ev=(posedVerts ? posedVerts[ currentEdgeEnd ] : geomMesh->GetVertex( currentEdgeEnd ));
			shadowVolume->SetVertex( vertexCount, &ev );
			//
			// add the polygon consisting of the two edge vertices and the
			// first extruded point
			//
			indexList[ 0 ] = lastEdgeVertex2Index;  // lastedgeVertex2 index
			indexList[ 1 ] = lastExtrude2Index;  // lastextrude2 index
			indexList[ 2 ] = vertexCount;  // edgeVertex2 index
			shadowVolume->SetPolygonIndex( polygonCount, indexList );

			// take the other edge point and extrude away from light
			extrude2 = ev - *lightPosObject;
			extrude2 *= shadowExtrudeDistance;
			extrude2 += ev;

			// add the one new vertex
			shadowVolume->SetVertex( vertexCount + 1, &extrude2 );

			indexList[ 0 ] = vertexCount;  // edgeVertex2 index
			indexList[ 1 ] = lastExtrude2Index;  // extrude1 index
			indexList[ 2 ] = vertexCount+1;  // extrude2 index
			shadowVolume->SetPolygonIndex( polygonCount + 1, indexList );

			lastEdgeVertex2Index=vertexCount;
			lastExtrude2Index=vertexCount+1;

			vertexCount += 2;
			polygonCount += 2;
		}
#ifdef RECORD_SHADOW_STRIP_STATS
		//Continuing strip.
		stripLength++;
		maxStripLength=__max(maxStripLength,stripLength);
#endif
	}

	shadowVolume->SetNumActivePolygon(polygonCount);
	shadowVolume->SetNumActiveVertex(vertexCount);
}  // end constructVolume

// constructVolumeVB ==========================================================
// Given a fresh new geometry class called "shadowVolume" to hold the actual
// shadow volume data, this method will create the shadow volume polygons
// given the information in the current silhouette of this Shadow and the
// light source position.  
//
// The light source should be in object space and the shadow volume polygon 
// data is also constructed in object space.
//
// The polygon we will create for a given edge will be that edge extruded
// out in the direction away from the light source.  This conceptual 4 sided
// polygon is however broken up into two triangles for storage.
//
// This version is designed to construct the volume directly inside a vertex
// buffer so it's optimal for static geometry.  Since it's assumed to be called
// only once per model, we can use some more expensive computations to generate
// the volume.
//
// ============================================================================
void W3DVolumetricShadow::constructVolumeVB( Vector3 *lightPosObject,Real shadowExtrudeDistance, Int volumeIndex, Int meshIndex )
{
	Geometry *shadowVolume;
	Vector3 extrude2;  // the polypoints extruded from edge and light
	Vector3 edgeVertex2;  // second edge of silhouette
	Int i,k;
	Int vertexCount;
	Int polygonCount;
	Int indicesPerMesh;
	W3DShadowGeometryMesh *geomMesh;

	W3DBufferManager::W3DVertexBufferSlot *vbSlot;
	W3DBufferManager::W3DIndexBufferSlot *ibSlot;

	// sanity
	if( volumeIndex < 0 || 
			volumeIndex >= MAX_SHADOW_LIGHTS ||
			lightPosObject == NULL )
	{

		assert( 0 );
		return;

	}  // end if

	// get the geometry struct we're storing the actual shadow volume data in
	shadowVolume = m_shadowVolume[ volumeIndex ][meshIndex];

	if( shadowVolume == NULL )
	{

//		DBGPRINTF(( "No volume allocated at index '%d'\n", volumeIndex ));
		assert( 0 );
		return;

	}  // end if

	//*****************************************************************************************/
	//Do an initial pass through silhouette data to determine the actual vertex/polygon counts.
	//This number can't be determined any other way since it depends on degree of vertex sharing
	//in model.  We don't want to overallocate because vertex buffer space is limited.
	//This pass is also used to sort the edges so they are all connected in strip order.
	{
		#ifdef RECORD_SHADOW_STRIP_STATS
			Int numStrips=0;	//keeps track of number of strips generated.
			Int stripLength=1;	//keeps track of segments in strip (each being 2 triangles).
			Int maxStripLength=0;	//keeps track of longest strip generated.
		#endif

		// step through each of the silhouette pairs
		vertexCount = 0;
		polygonCount = 0;

		indicesPerMesh=m_numIndicesPerMesh[meshIndex];
		if (!indicesPerMesh)
			return;	//nothing to draw

		Short *silhouetteIndices=m_silhouetteIndex[meshIndex];

		//Initialize first strip info
		Short stripStartIndex=silhouetteIndices[ 0 ];
		Short stripStartVertex=0;

		vertexCount=2;
		Int lastEdgeVertex2Index=0;
		Int lastExtrude2Index=1;

		for( i = 0; i < indicesPerMesh; i += 2 )
		{
			Short currentEdgeEnd=silhouetteIndices[i+1];

			//look for edge connected to this one and move it next to this edge
			//in index list.  Rendering edges back-to-back improves vertex cache usage.
			for (k=i+2; k<indicesPerMesh; k+=2)
				if (silhouetteIndices[k]==currentEdgeEnd)
				{	//swap the two edges
					Int tempIndex=*(Int *)(&silhouetteIndices[i+2]);
					*(Int *)&silhouetteIndices[i+2]=*(Int *)&silhouetteIndices[k];
					*(Int *)&silhouetteIndices[k]=tempIndex;
					break;
				}

			if (k >= indicesPerMesh)
			{	//reached end of strip. Insert final edge.
				//Check if last edge wraps around to start.
				if (currentEdgeEnd == stripStartIndex)
				{	//add end of strip that wraps around to start (forming closed cylinder/shape)
					//
					// add the polygon consisting of the two edge vertices and the
					// first extruded point
					//
				}
				else
				{	//add end of strip.  Finishes the last 2 polygons.
					lastEdgeVertex2Index=vertexCount;
					lastExtrude2Index=vertexCount+1;
					vertexCount += 2;
				}

				if ((i+2) >= indicesPerMesh)
				{	//finished with all silhouette edges
					polygonCount += 2;
	#ifdef RECORD_SHADOW_STRIP_STATS
					numStrips++;
	#endif
					break;	//reached end of all edges
				}
		
				lastEdgeVertex2Index=vertexCount;
				lastExtrude2Index=vertexCount + 1;
				//record start of new strip info
				stripStartIndex=silhouetteIndices[ i+2 ];
				stripStartVertex=lastEdgeVertex2Index;

				vertexCount += 2;

				polygonCount += 2;
	#ifdef RECORD_SHADOW_STRIP_STATS
				numStrips++;
				stripLength=1;
	#endif
				continue;
			}
			else
			{	//continue existing strip by adding extra vertex and extrusion

				lastEdgeVertex2Index=vertexCount;
				lastExtrude2Index=vertexCount+1;

				vertexCount += 2;
				polygonCount += 2;
			}
	#ifdef RECORD_SHADOW_STRIP_STATS
			//Continuing strip.
			stripLength++;
			maxStripLength=__max(maxStripLength,stripLength);
	#endif
		}
	}	//initial pass to determine vertex/polygon counts.
	//***********************************************************************************************

	DEBUG_ASSERTCRASH(m_shadowVolumeVB[ volumeIndex ][meshIndex] == NULL,("Updating Existing Static Vertex Buffer Shadow"));
	vbSlot=m_shadowVolumeVB[ volumeIndex ][meshIndex] = TheW3DBufferManager->getSlot(W3DBufferManager::VBM_FVF_XYZ,
		vertexCount);

	DEBUG_ASSERTCRASH(vbSlot != NULL, ("Can't allocate vertex buffer slot for shadow volume"));

	DEBUG_ASSERTCRASH(vbSlot->m_size >= vertexCount,("Overflowing Shadow Vertex Buffer Slot"));

	DEBUG_ASSERTCRASH(m_shadowVolume[ volumeIndex ][meshIndex]->GetNumPolygon() == 0,("Updating Existing Static Shadow Volume"));

	DEBUG_ASSERTCRASH(m_shadowVolumeIB[ volumeIndex ][meshIndex] == NULL,("Updating Existing Static Index Buffer Shadow"));
	ibSlot=m_shadowVolumeIB[ volumeIndex ][meshIndex] = TheW3DBufferManager->getSlot(polygonCount*3);

	DEBUG_ASSERTCRASH(ibSlot != NULL, ("Can't allocate index buffer slot for shadow volume"));

	DEBUG_ASSERTCRASH(ibSlot->m_size >= (polygonCount*3),("Overflowing Shadow Index Buffer Slot"));

	if (!ibSlot || !vbSlot)
	{	//could not allocate storage to hold buffers
		if (ibSlot)
			TheW3DBufferManager->releaseSlot(ibSlot);
		if (vbSlot)
			TheW3DBufferManager->releaseSlot(vbSlot);

		m_shadowVolumeIB[ volumeIndex ][meshIndex]=NULL;
		m_shadowVolumeVB[ volumeIndex ][meshIndex]=NULL;
		return; 
	}

	geomMesh = m_geometry->getMesh(meshIndex);

	DX8VertexBufferClass::AppendLockClass lockVtxBuffer(vbSlot->m_VB->m_DX8VertexBuffer,vbSlot->m_start,vertexCount);
	VertexFormatXYZ *vb = (VertexFormatXYZ*)lockVtxBuffer.Get_Vertex_Array();

	if (vb == NULL)
		return;

	DX8IndexBufferClass::AppendLockClass lockIdxBuffer(ibSlot->m_IB->m_DX8IndexBuffer,ibSlot->m_start,polygonCount*3);
	UnsignedShort *ib = (UnsignedShort*)lockIdxBuffer.Get_Index_Array();

	if (ib == NULL)
		return;

	shadowVolume->SetNumActivePolygon(polygonCount);
	shadowVolume->SetNumActiveVertex(vertexCount);

	Short *silhouetteIndices=m_silhouetteIndex[meshIndex];

	//Initialize first strip info
	Short stripStartIndex=silhouetteIndices[ 0 ];
	Short stripStartVertex=0;

	//Insert the first vertex and extrusion into strip.
	// get edge point
	const Vector3& ev=geomMesh->GetVertex( silhouetteIndices[ 0 ] );

	// take one edge point and extrude away from the light
	extrude2 = ev - *lightPosObject;
	extrude2 *= shadowExtrudeDistance;
	extrude2 += ev;

	*vb++ = *(VertexFormatXYZ *)&ev;
	*vb++ = *(VertexFormatXYZ *)&extrude2;

	vertexCount=2;
	polygonCount=0;
	Int lastEdgeVertex2Index=0;
	Int lastExtrude2Index=1;

	for( i = 0; i < indicesPerMesh; i += 2 )
	{
		Short currentEdgeEnd=silhouetteIndices[i+1];

		//Check if another edge is connected to this one, edges were sorted in initial
		//pass so only need to check the next one.
		if (((i+2) >= indicesPerMesh) || silhouetteIndices[i+2] != currentEdgeEnd)
		{	//reached end of strip. Insert final edge.
			//Check if last edge wraps around to start.
			if (currentEdgeEnd == stripStartIndex)
			{	//add end of strip that wraps around to start (forming closed cylinder/shape)
				//
				// add the polygon consisting of the two edge vertices and the
				// first extruded point
				//
				ib[ 0 ] = lastEdgeVertex2Index;  // lastedgeVertex2 index
				ib[ 4 ] = ib[ 1 ] = lastExtrude2Index;  // lastextrude2 index
				ib[ 3 ] = ib[ 2 ] = stripStartVertex;  // edgeVertex2 index
				ib[ 5 ] = stripStartVertex+1;  // extrude2 index
				ib += 6;	//skip past 2 triangles just added.
			}
			else
			{	//add end of strip.  Finishes the last 2 polygons.
				const Vector3& ev=geomMesh->GetVertex( currentEdgeEnd );
				*vb++ = *(VertexFormatXYZ *)&ev;

				//
				// add the polygon consisting of the two edge vertices and the
				// first extruded point
				//
				ib[ 0 ] = lastEdgeVertex2Index;  // lastedgeVertex2 index
				ib[ 4 ] = ib[ 1 ] = lastExtrude2Index;  // lastextrude2 index
				ib[ 3 ] = ib[ 2 ] = vertexCount;  // edgeVertex2 index
				ib[ 5 ] = vertexCount+1;  // extrude2 index
				ib += 6;	//skip past 2 triangles just added.

				// take the other edge point and extrude away from light
				extrude2 = ev - *lightPosObject;
				extrude2 *= shadowExtrudeDistance;
				extrude2 += ev;
				// add the one new vertex
				*vb++ = *(VertexFormatXYZ *)&extrude2;

				lastEdgeVertex2Index=vertexCount;
				lastExtrude2Index=vertexCount+1;
				vertexCount += 2;
			}

			if ((i+2) >= indicesPerMesh)
			{	//finished with all silhouette edges
				polygonCount += 2;
				break;	//reached end of all edges
			}
	
			//Start a new strip by adding first vertex and extrusion.
			const Vector3& evb=geomMesh->GetVertex( silhouetteIndices[ i+2 ] );
			// take one edge point and extrude away from the light
			extrude2 = evb - *lightPosObject;
			extrude2 *= shadowExtrudeDistance;
			extrude2 += evb;

			lastEdgeVertex2Index=vertexCount;
			lastExtrude2Index=vertexCount + 1;
			//record start of new strip info
			stripStartIndex=silhouetteIndices[ i+2 ];
			stripStartVertex=lastEdgeVertex2Index;

			*vb++ = *(VertexFormatXYZ *)&evb;
			*vb++ = *(VertexFormatXYZ *)&extrude2;
			vertexCount += 2;

			polygonCount += 2;
			continue;
		}
		else
		{	//continue existing strip by adding extra vertex and extrusion

			const Vector3& ev=geomMesh->GetVertex( currentEdgeEnd );
			*vb++ = *(VertexFormatXYZ *)&ev;
			//
			// add the polygon consisting of the two edge vertices and the
			// first extruded point
			//
			ib[ 0 ] = lastEdgeVertex2Index;  // lastedgeVertex2 index
			ib[ 4 ] = ib[ 1 ] = lastExtrude2Index;  // lastextrude2 index
			ib[ 3 ] = ib[ 2 ] = vertexCount;  // edgeVertex2 index
			ib[ 5 ] = vertexCount+1;  // extrude2 index
			ib += 6;	//skip past 2 triangles just added

			// take the other edge point and extrude away from light
			extrude2 = ev - *lightPosObject;
			extrude2 *= shadowExtrudeDistance;
			extrude2 += ev;

			// add the one new vertex
			*vb++ = *(VertexFormatXYZ *)&extrude2;
			
			lastEdgeVertex2Index=vertexCount;
			lastExtrude2Index=vertexCount+1;

			vertexCount += 2;
			polygonCount += 2;
		}
	}

//	DEBUG_ASSERTLOG(polygonCount == vertexCount, ("WARNING***Shadow volume mesh not optimal: %s\n",m_geometry->Get_Name()));
}  // end constructVolume

// allocateShadowVolume =======================================================
// Allocate a space for us to construct the shadow volume in
// ============================================================================
Bool W3DVolumetricShadow::allocateShadowVolume( Int volumeIndex, Int meshIndex )
{
	Int numVertices, numPolygons;
	Geometry *shadowVolume;

	// sanity
	if( volumeIndex < 0 || volumeIndex >= MAX_SHADOW_LIGHTS )
	{

//		DBGPRINTF(( "Illegal allocate shadow volume index '%d'\n", volumeIndex ));
		assert( 0 );
		return FALSE;

	}  // end if

	if ((shadowVolume = m_shadowVolume[ volumeIndex ][meshIndex]) == 0)
	{	
		// poolify
		shadowVolume = NEW Geometry;		// create the new geometry
		// we now have one more valid geometry volume
		m_shadowVolumeCount[meshIndex]++;
	}

	if( shadowVolume == NULL )
	{

//		DBGPRINTF(( "Unable to allocate '%d' shadow volume\n", volumeIndex ));
		assert( 0 );
		// we now have one more valid geometry volume
		m_shadowVolumeCount[meshIndex]--;
		return FALSE;

	}  // end if

	// assign to list
	m_shadowVolume[ volumeIndex ][meshIndex] = shadowVolume;

	//
	// polygons are determined from the edges extruded from the light.
	// since we have a list of disjoint edge pairs we will have a 4 sided
	// polygon for each edge pair, however we will be splitting the
	// 4 sided polys into 2 triangles so it just works out that num polys
	// is the number of silhouette indices
	//
	numPolygons = m_maxSilhouetteEntries[meshIndex];

	//
	// vertices are an extrusion of the edges, and since we have disjoint
	// pairs of edge indices we will have num indices * 2 actual vertex
	// points.  it may be a good future optimization to not duplicate
	// any vertices that appear twice here, but then again the cost over
	// optimizing this routine over the rendering and transformation
	// optimization may not be worth it
	//
	numVertices = m_maxSilhouetteEntries[meshIndex] * 2;

	//Only allocate space here for dynamic shadows.  Shadows for static/non-animated
	//models will be stored in vertex buffers which are allocated once exact size
	//is known.
	if (shadowVolume->GetFlags() & SHADOW_DYNAMIC)
	{
		//for dynamic shadow casters, we need to allocate the maximum amount of vertices that could ever be required.
//		if (m_shadowVolumeVB[ volumeIndex ][meshIndex])
//			TheW3DBufferManager->releaseSlot(m_shadowVolumeVB[ volumeIndex ][meshIndex]);
//		m_shadowVolumeVB[ volumeIndex ][meshIndex] = TheW3DVertexBufferManager->getSlot(W3DVertexBufferManager::VBM_FVF_XYZ, numVertices);

		// allocate memory for the vertices and polygons
		if( shadowVolume->Create( numVertices, numPolygons ) == FALSE )
		{

	//		DBGPRINTF(( "Unable to create shadow volume\n" ));
			assert( 0 );
			delete shadowVolume;
			return FALSE;

		}  // end if
	}

	return TRUE;  // success

}  // end allocateShadowVolume

// deleteShadowVolume =========================================================
// Free all resources allocated to the shadow volume(s)
// ============================================================================
void W3DVolumetricShadow::deleteShadowVolume( Int volumeIndex )
{

	// sanity
	if( volumeIndex < 0 || volumeIndex >= MAX_SHADOW_LIGHTS )
	{

//		DBGPRINTF(( "Illegal delete shadow volume index '%d'\n", volumeIndex ));
		assert( 0 );
		return;

	}  // end if

	// delete it!
	for (Int meshIndex=0; meshIndex<MAX_SHADOW_CASTER_MESHES; meshIndex++)
	{
		if( m_shadowVolume[ volumeIndex ][meshIndex] )
		{

			delete m_shadowVolume[ volumeIndex ][meshIndex];
			m_shadowVolume[ volumeIndex ][meshIndex] = NULL;

			// we now have one less shadow volume
			m_shadowVolumeCount[meshIndex]--;

		}  // end if
	}

}  // end deleteShadowVolume

// resetShadowVolume ==========================================================
// Reset the contents of the shadow volume information.  Since we're using
// a geometry class it would be ideal if these structures had a reset
// option where their resoures were released back to a pool rather than
// delete and allocate new storage space
// ============================================================================
void W3DVolumetricShadow::resetShadowVolume( Int volumeIndex, Int meshIndex )
{
	Geometry *geometry;

	// sanity
	if( volumeIndex < 0 || volumeIndex >= MAX_SHADOW_LIGHTS )
	{

//		DBGPRINTF(( "Illegal reset shadow volume index '%d'\n", volumeIndex ));
		assert( 0 );
		return;

	}  // end if

	geometry = m_shadowVolume[ volumeIndex ][meshIndex];

	//Release buffers used to hold shadow volume geometry
	if (geometry)
	{	if (m_shadowVolumeVB[volumeIndex][meshIndex])
		{	TheW3DBufferManager->releaseSlot(m_shadowVolumeVB[volumeIndex][meshIndex]);
			m_shadowVolumeVB[volumeIndex][meshIndex]=NULL;
		}
		if (m_shadowVolumeIB[ volumeIndex ][meshIndex])
		{	TheW3DBufferManager->releaseSlot(m_shadowVolumeIB[volumeIndex][meshIndex]);
			m_shadowVolumeIB[volumeIndex][meshIndex]=NULL;
		}
		geometry->Release();
	}

}  // end resetShadowVolume

// allocateSilhouette =========================================================
// Allocate space for new silhouette storage, the number of vertices passed
// in is the total vertices in the model, a silhouette must be able to
// accomodate that as a series of disjoint edge pairs, otherwise known
// as numVertices * 2
// ============================================================================
Bool W3DVolumetricShadow::allocateSilhouette(Int meshIndex, Int numVertices )
{
	Int numEntries = numVertices * 5;	///@todo: HACK, HACK... Should be 2!

	// sanity
	assert( m_silhouetteIndex[meshIndex] == NULL && 
					m_numSilhouetteIndices[meshIndex] == 0 &&
					numEntries > 0 );

	// allocate memory
	m_silhouetteIndex[meshIndex] = NEW short[ numEntries ];
	if( m_silhouetteIndex[meshIndex] == NULL )
	{
	
//		DBGPRINTF(( "Unable to allcoate silhouette storage '%d'\n", numEntries ));
		assert( 0 );
		return FALSE;

	}  // end if
		
	// set our list to empty just to be clean
	m_numSilhouetteIndices[meshIndex] = 0;
	
	// save the size of our silhouette list
	m_maxSilhouetteEntries[meshIndex] = numEntries;

	return TRUE;  // success

}  // end allocateSilhouette

// deleteSilhouette ===========================================================
// Delete all silhouette data and memory allocated
// ============================================================================
void W3DVolumetricShadow::deleteSilhouette( Int meshIndex )
{

	if( m_silhouetteIndex[meshIndex])
		delete [] m_silhouetteIndex[meshIndex];
	m_silhouetteIndex[meshIndex] = NULL;
	m_numSilhouetteIndices[meshIndex] = 0;

}  // end deletesilhouette

// resetSilhouette ============================================================
// Resets the silhouette to empty, it does NOT free any of the memory
// allocated for silhouette data
// ============================================================================
void W3DVolumetricShadow::resetSilhouette( Int meshIndex )
{

	m_numSilhouetteIndices[meshIndex] = 0;

}  // end resetSilhouette

// renderStencilShadows =======================================================
// The stencil buffer now has our shadow information in it, take that
// info and draw a big transparent rectangle over the screen for the final
// shadow pass wherever there is data in the stencil buffer
// ============================================================================
static Bool s_volumesInOneWalk = FALSE;		///< (G232) this picture's volumes were (Direct3D11_Set_Volume_Count)
UnsignedInt TheVolumeCountTest = 0xffffffffu;	///< (G232) test runs only, ZH_REPLAY_AUTOTEST "64:N": the way asked for, 99: each in turn, one between two GPU lines of the log

/** (G234) How this picture's shadows are made: 0 to 4 the volumes and the ways to count them (Direct3D11_Set_Volume_Count), 5 from the
	* sun's picture.  "64:98" in a test run: the volumes and the sun's picture by turns. */
/* 5: as it is meant; 6: the pixels an edge runs through in red; 7: one look a pixel; 8: every pixel asked sample by sample; 9: the
	 samples behind an edge looked for over the whole view. */
enum { SHADOWS_FROM_THE_SUN = 5, SHADOWS_FROM_THE_SUN_EDGES = 6, SHADOWS_FROM_THE_SUN_AT_ONCE = 7, SHADOWS_FROM_THE_SUN_EVERY_SAMPLE = 8,
	SHADOWS_FROM_THE_SUN_WHOLE_VIEW = 9 };
static UnsignedInt shadowWay( void )
{
	static Bool s_read = FALSE;
	if (!s_read)
	{
		s_read = TRUE;
		extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
		std::vector< UnsignedInt > values;
		if (GameLogic_autoTestCode( 64, &values ) && !values.empty())
			TheVolumeCountTest = values.back() == 99 ? 100 : values.back() == 98 ? 200 : values.back() == 97 ? 305 : values.back() == 96 ? 505 : values.back();
	}
	return TheVolumeCountTest != 0xffffffffu ? TheVolumeCountTest % 100 : TheGlobalData->m_sunShadows ? (UnsignedInt)SHADOWS_FROM_THE_SUN : 0;
}
static inline Bool shadowsFromTheSun( void ) { return shadowWay() >= SHADOWS_FROM_THE_SUN; }

void W3DVolumetricShadowManager::renderStencilShadows( void )
{
	LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();

	if (!m_pDev)
		return;	//need device to render anything.

	struct _TRANSLITVERTEX {
	    D3DXVECTOR4 p;
		UnsignedInt color;   // diffuse color    
	} v[4];

	Int xpos, ypos, width, height;

	TheTacticalView->getOrigin(&xpos,&ypos);
	width=TheTacticalView->getWidth();
	height=TheTacticalView->getHeight();

    v[0].p = D3DXVECTOR4( xpos+width, ypos+height, 0.0f, 1.0f );
    v[1].p = D3DXVECTOR4( xpos+width, 0, 0.0f, 1.0f );
    v[2].p = D3DXVECTOR4(  xpos, ypos+height, 0.0f, 1.0f );
    v[3].p = D3DXVECTOR4(  xpos,  0, 0.0f, 1.0f );
    v[0].color = TheW3DShadowManager->getShadowColor();
    v[1].color = TheW3DShadowManager->getShadowColor();
    v[2].color = TheW3DShadowManager->getShadowColor();
    v[3].color = TheW3DShadowManager->getShadowColor();

	//draw polygons like this is very inefficient but for only 2 triangles, it's
	//not worth bothering with index/vertex buffers.
	DX8Wrapper::Set_Vertex_Format(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);

	// Use alpha blending to draw the transparent shadow
    DX8Wrapper::Set_DX8_Render_State( D3DRS_ALPHABLENDENABLE, TRUE );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_SRCBLEND,  D3DBLEND_DESTCOLOR);
		DX8Wrapper::Set_DX8_Render_State( D3DRS_DESTBLEND, D3DBLEND_ZERO );


	// Set stencil states
    DX8Wrapper::Set_DX8_Render_State( D3DRS_ZENABLE,          TRUE );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ZFUNC, D3DCMP_ALWAYS);

	// Only write where stencil val >= 1 (count indicates # of shadows that
	// overlap that pixel)
    DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILENABLE, TRUE );
    DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILFUNC, D3DCMP_LESSEQUAL );	//reference value is less or equal to stencil
    DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILPASS, D3DSTENCILOP_KEEP );
	//Upper bits of stencil could be used for storing occluded models which are player colored.  So we mask out those
	//pixels and only use the lower bits for shadow calculations.
	DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILMASK,     ~TheW3DShadowManager->getStencilShadowMask());
    DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILREF,      0x1 );
	if (s_volumesInOneWalk)
	{	// (G232) counted in one walk: bit 6 stands where more faces turned to the viewer than others lie in front
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILFUNC, D3DCMP_EQUAL );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILMASK, 0x40 );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILREF,  0x40 );
	}


	DX8Wrapper::Set_DX8_Render_State(D3DRS_SHADEMODE, D3DSHADE_FLAT);

	if (DX8Wrapper::_Is_Triangle_Draw_Enabled())
		DX8Wrapper::_Draw_DX8_Primitive_UP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(_TRANSLITVERTEX));

	DX8Wrapper::Set_DX8_Render_State(D3DRS_SHADEMODE, D3DSHADE_GOURAUD);
	DX8Wrapper::Set_DX8_Render_State( D3DRS_ALPHABLENDENABLE, FALSE );
	// turn off the stencil buffer
	DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILENABLE, FALSE );

}  // end renderStencilShadows

// THREADING-ROADMAP.md section 0 step 2: the stencil shadow pass had no gather at all, which is
// exactly the number section 3.2 has to be argued with.  shadowVolumeUpdate/-Submit inside split
// it into the CPU half and the D3D half.
DECLARE_PERF_TIMER(stencilShadows)
DECLARE_PERF_TIMER(shadowVolumeUpdate)
DECLARE_PERF_TIMER(shadowVolumeSubmit)

/** Nothing of this frame's smoke is in the map: every system keeps its blob.  A new stamp drops every
		mark at once; finding each system the last fill marked was a list walk and a map lookup apiece. */
static void forgetSmokeInSunMap( void )
{
	ParticleSystem::forgetAllInSunMap();
}

/** One particle on its way into the smoke map, with the system it came from and how far it is from
		what the camera looks at, which decides who goes in when there are more than the map takes. */
struct SmokeCaster
{
	Real x, y, z, radius, opticalDepth;
	Real distanceSqr;
	ParticleSystem *system;
	bool operator<( const SmokeCaster &other ) const { return distanceSqr < other.distanceSqr; }
};
// the smoke cull copies the five floats the backend reads straight out of both
static_assert( offsetof( SmokeCaster, opticalDepth ) == 4 * sizeof(Real), "SmokeCaster leads with the backend's five floats" );
static_assert( offsetof( W3DParticleSystemManager::SunMapCaster, opticalDepth ) == 4 * sizeof(Real),
	"SunMapCaster leads with the backend's five floats" );

/** The smoke into the sun's light: every alpha-blended billboard particle as a soft ball, its optical
		depth the one its own alpha implies (particleSunMapOpticalDepth), handed to the backend's smoke
		map.  The systems are read as the last client update left them, because the pass runs before
		the frame's particles are drawn.  Fire is additive and casts nothing; a ground-aligned system is
		a decal already.  Only what stands in the sun's box counts, and past the map's limit the
		particles nearest the camera's focus win, so a new fire on screen is never starved by old smoke
		at the edge.  Every system with a particle in the map is marked, and those lose their blob;
		with the option off, or the map refused, none is. */
struct SmokeMapJob
{
	const W3DParticleSystemManager::SunMapCaster *candidates;
	size_t count;
	Int chunks;
	Matrix3D sunTransform;
	Real halfWidth, farClip;
	Real *packed;							///< five floats a candidate, each chunk at its own candidates' offset
	ParticleSystem **runs;		///< each chunk's runs of one system, at its own candidates' offset
	UnsignedInt *kept;				///< particles each chunk kept
	UnsignedInt *noted;				///< runs each chunk noted
};
static SmokeMapJob s_smoke;
static std::vector<Real> s_smokePacked;					// kept, and never shrunk, so not filled again each frame
static std::vector<ParticleSystem *> s_smokeRuns;
static std::vector<UnsignedInt> s_smokeChunkCounts;
#define SMOKE_CANDIDATES_PER_CHUNK 512		// short enough that no chunk is the fork's long pole

/** The box the depth map covers, in the sun's own frame: it looks down its -Z. */
static inline Bool inSunBox( const W3DParticleSystemManager::SunMapCaster &candidate )
{
	const Real radius = candidate.radius;
	Vector3 inSun;
	Matrix3D::Inverse_Transform_Vector( s_smoke.sunTransform, Vector3( candidate.x, candidate.y, candidate.z ), &inSun );
	const Real reach = s_smoke.halfWidth + radius;
	return !(inSun.X < -reach || inSun.X > reach || inSun.Y < -reach || inSun.Y > reach
		|| -inSun.Z < SHADOW_MAP_NEAR_CLIP - radius || -inSun.Z > s_smoke.farClip + radius);
}

/** The smoke map's CPU half, before the fork: the old marks dropped, the candidates taken and every
		buffer the chunks write sized here, because a job does not allocate.  The particles are walked
		once a particle update (getSunMapCasters, its own fork); a pass drawn in between, half of them
		late in a match and most of them early, only culls that list to its own sun. */
static void beginSmokeMap( const Matrix3D &sunTransform, Real halfWidth, Real farClip )
{
	forgetSmokeInSunMap();
	s_smoke.count = 0;
	s_smoke.chunks = 0;
	if (!TheGlobalData->m_volumetricSmokeShadows || TheParticleSystemManager == NULL)
		return;
	const std::vector<W3DParticleSystemManager::SunMapCaster> &candidates =
		((W3DParticleSystemManager *)TheParticleSystemManager)->getSunMapCasters();
	if (candidates.empty())
		return;
	const size_t count = candidates.size();
	const Int chunks = (Int)((count + SMOKE_CANDIDATES_PER_CHUNK - 1) / SMOKE_CANDIDATES_PER_CHUNK);
	if (s_smokePacked.size() < count * 5)
		s_smokePacked.resize( count * 5 );
	if (s_smokeRuns.size() < count)
		s_smokeRuns.resize( count );
	if (s_smokeChunkCounts.size() < (size_t)chunks * 2)
		s_smokeChunkCounts.resize( (size_t)chunks * 2 );
	s_smoke.candidates = &candidates[ 0 ];
	s_smoke.count = count;
	s_smoke.chunks = chunks;
	s_smoke.sunTransform = sunTransform;
	s_smoke.halfWidth = halfWidth;
	s_smoke.farClip = farClip;
	s_smoke.packed = &s_smokePacked[ 0 ];
	s_smoke.runs = &s_smokeRuns[ 0 ];
	s_smoke.kept = &s_smokeChunkCounts[ 0 ];
	s_smoke.noted = &s_smokeChunkCounts[ chunks ];
}

/** One chunk of the cull, on any thread: the in-box particles straight into what the backend reads
		(x, y, z, radius and optical depth lead a SunMapCaster in that order), and a system noted when it
		changes rather than with every particle, since a list's particles come a system at a time.  The
		distance to the focus only decides anything past the limit, which endSmokeMap handles. */
static void cullSmokeChunk( Int chunk )
{
	const size_t first = (size_t)chunk * SMOKE_CANDIDATES_PER_CHUNK;
	const size_t end = (std::min)( first + (size_t)SMOKE_CANDIDATES_PER_CHUNK, s_smoke.count );
	Real *out = s_smoke.packed + first * 5;
	ParticleSystem **runs = s_smoke.runs + first;
	UnsignedInt kept = 0;
	UnsignedInt noted = 0;
	ParticleSystem *last = NULL;
	for (size_t i = first; i < end; ++i)
	{
		const W3DParticleSystemManager::SunMapCaster &candidate = s_smoke.candidates[ i ];
		if (!inSunBox( candidate ))
			continue;
		memcpy( out + kept * 5, &candidate.x, 5 * sizeof(Real) );
		++kept;
		if (candidate.system != last)
		{
			last = candidate.system;
			runs[ noted++ ] = last;
		}
	}
	s_smoke.kept[ chunk ] = kept;
	s_smoke.noted[ chunk ] = noted;
}

/** The smoke into the sun's light: every alpha-blended billboard particle as a soft ball, its optical
		depth the one its own alpha implies (particleSunMapOpticalDepth), handed to the backend's smoke
		map.  The systems are read as the last client update left them, because the pass runs before
		the frame's particles are drawn.  Fire is additive and casts nothing; a ground-aligned system is
		a decal already.  Only what stands in the sun's box counts, and past the map's limit the
		particles nearest the camera's focus win, so a new fire on screen is never starved by old smoke
		at the edge.  Every system with a particle in the map is marked, and those lose their blob;
		with the option off, or the map refused, none is.  The chunks culled beside the casters' poses;
		here they close up in list order, which is the order one walk wrote, and go to the device. */
static void endSmokeMap( const Vector3 &focus )
{
	static std::vector<SmokeCaster> found;	// kept: a burning base is thousands of particles every frame
	static Bool reported = FALSE;
	static UnsignedInt nextReportFrame = 0;
	const size_t mostCasters = 16384;		// the backend's own SMOKE_MOST_CASTERS

	// a chunk's output never sits before where it closes up to, so both moves only go down
	size_t inBox = 0;
	size_t runCount = 0;
	ParticleSystem *last = NULL;
	for (Int chunk = 0; chunk < s_smoke.chunks; ++chunk)
	{
		const size_t first = (size_t)chunk * SMOKE_CANDIDATES_PER_CHUNK;
		const UnsignedInt kept = s_smoke.kept[ chunk ];
		if (kept != 0 && first != inBox)
			memmove( s_smoke.packed + inBox * 5, s_smoke.packed + first * 5, kept * 5 * sizeof(Real) );
		inBox += kept;
		for (UnsignedInt r = 0; r < s_smoke.noted[ chunk ]; ++r)
		{
			ParticleSystem *system = s_smoke.runs[ first + r ];
			if (system != last)
			{
				last = system;
				s_smoke.runs[ runCount++ ] = system;
			}
		}
	}
	size_t casters = inBox;

	// past the limit the particles nearest the camera's focus win, picked as they always were
	if (inBox > mostCasters)
	{
		found.clear();
		for (size_t i = 0; i < s_smoke.count; ++i)
		{
			const W3DParticleSystemManager::SunMapCaster &candidate = s_smoke.candidates[ i ];
			if (!inSunBox( candidate ))
				continue;
			SmokeCaster caster;
			caster.x = candidate.x;
			caster.y = candidate.y;
			caster.z = candidate.z;
			caster.radius = candidate.radius;
			caster.opticalDepth = candidate.opticalDepth;
			const Real dx = candidate.x - focus.X;
			const Real dy = candidate.y - focus.Y;
			caster.distanceSqr = dx * dx + dy * dy;
			caster.system = candidate.system;
			found.push_back( caster );
		}
		std::nth_element( found.begin(), found.begin() + mostCasters, found.end() );
		found.resize( mostCasters );
		casters = mostCasters;
		runCount = 0;
		last = NULL;
		for (size_t i = 0; i < casters; ++i)
		{
			memcpy( s_smoke.packed + i * 5, &found[ i ].x, 5 * sizeof(Real) );
			if (found[ i ].system != last)
			{
				last = found[ i ].system;
				s_smoke.runs[ runCount++ ] = last;
			}
		}
	}

	const Bool held = SunShadow::FillSmoke(DX8Wrapper::_Get_D3D_Device(), casters ? s_smoke.packed : NULL,
		(unsigned)casters, SMOKE_SHADOW_STRENGTH );
	if (!held)
		return;

	Int systemsHeld = 0;
	for (size_t i = 0; i < runCount; ++i)
	{
		ParticleSystem *system = s_smoke.runs[ i ];
		if (!system->isInSunMap())
		{
			system->setInSunMap( TRUE );
			++systemsHeld;
		}
	}

	// A run's log says whether the smoke was in the map at all: the first frame it held any, and
	// every ten seconds while it does.
	const UnsignedInt frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
	if (casters && (!reported || frame >= nextReportFrame))
	{
		nextReportFrame = frame + 10 * LOGICFRAMES_PER_SECOND;
		reported = TRUE;
		DEBUG_LOG(("SMOKEMAP: frame %u, %d casters from %d systems in the sun's map, %d more past its limit;"
			" fire light %s\n",
			frame, (Int)casters, systemsHeld, (Int)( inBox - casters ),
			TheGlobalData->m_smokeFireLighting ? "on" : "off"));
	}
}

/* The 2D scene (W3DView::draw, last) is drawn through its own camera at (0, 0, 1) with a view plane
	 of 2 by 1.5 at unit distance (W3DView.cpp, m_2DCamera), so its quads - the script fade and the
	 team dot of W3DStatusCircle - lie on z = 0 inside |x| <= 1, |y| <= 0.75.  Render2DClass draws
	 the interface's quads and text with identity world, view and projection (render2d.cpp), so a
	 pixel of those comes back out at its own NDC: |x|, |y| <= 1 and a depth from 0 to 1.  Those that
	 blend by source alpha or multiply by source colour go through the shadow program like any world
	 draw, and their pixels land at those world positions: at the corner of the map, which the sun's
	 box covers whenever the camera is near it.  The reach is the corner of that unit cube from the
	 origin, the square root of three; the filter's own reach is added by the caller. */
#define SHADOW_MAP_OVERLAY_REACH 1.75f
// ponytail: a constant pad on every caster's bounding sphere, because an HLod's sphere comes from
// its model and need not cover what a deployed state swings out (a raised Scud, the Nuke Cannon's
// barrel, a crane arm).  The ceiling is a part reaching more than this past its sphere; the upgrade
// is a sphere per condition state, or the sphere of the posed sub-objects.
#define SHADOW_MAP_CASTER_PAD 30.0f

/** Whether a water mirror will read the map this pass fills.  WaterRenderObjClass::renderMirror
		draws the reflected scene before the next frame's depth pass, through that frame's camera,
		while the map still holds this frame's casters, and the legacy frame buffer mirror draws one
		inside this frame through a reflected camera.  Neither is a frustum known here, so a map that
		can reflect at all keeps every caster in the box.  Translucent water mirrors only through its
		water areas; the grid mesh never does. */
static Bool waterMirrorReadsTheMap()
{
#if defined(__linux__)
	// SDL gives reflections a separate, excluded scene scope and never samples this
	// capture through their camera. Keep culling against the actual receiving view.
	return FALSE;
#else
	if (TheWaterRenderObj == NULL)
		return FALSE;
	if (TheGlobalData->m_waterType == WaterRenderObjClass::WATER_TYPE_3_GRIDMESH)
		return FALSE;
	if (TheGlobalData->m_waterType != WaterRenderObjClass::WATER_TYPE_0_TRANSLUCENT)
		return TRUE;
	for (PolygonTrigger *area = PolygonTrigger::getFirstPolygonTrigger(); area; area = area->getNext())
	{
		if (area->isWaterArea() && area->getNumPoints() >= 3)
			return TRUE;
	}
	return FALSE;
#endif
}

/** Render() is not only a draw.  Animatable3DObjClass::Render moves a playing animation on to the
		frame the clock says, and W3DModelDraw reads that frame back (Is_Animation_Complete,
		Peek_Animation_And_Info) to step its states and carry a frame across them.  The depth pass
		used to do that for every caster in the box every frame, and the frame is a running float sum,
		so a caster the pass leaves out still has its clock moved here exactly as Render would, which
		keeps every frame number what it was.  The pose is what the pass no longer pays for: Render
		posed the bones and the meshes on them, and here they are only marked stale, so whatever draws
		the model or reads a bone or a sub-object's transform next poses it from the same frame and
		the same transform the pass would have used. */
class CasterAnimationClock : public Animatable3DObjClass
{
public:
	static void advance( RenderObjClass *robj )
	{
		if (robj->Class_ID() != RenderObjClass::CLASSID_HLOD || !robj->Is_Not_Hidden_At_All())
			return;
		HLodClass *hlod = (HLodClass *)robj;
		if (hlod->Get_HTree() == NULL)
			return;
		float frame, multiplier;
		int frames, mode;
		if (hlod->Peek_Animation_And_Info( frame, frames, mode, multiplier ) != NULL
				&& mode != RenderObjClass::ANIM_MODE_MANUAL)
		{
			void (Animatable3DObjClass::*progress)( void ) = &CasterAnimationClock::Single_Anim_Progress;
			(hlod->*progress)();
		}
		hlod->Set_Sub_Object_Transforms_Dirty( true );
	}
};

/** Every enabled caster in list order, and what the gather decided for each.  Kept: five hundred
		casters every frame in a fight. */
enum CasterVerdict
{
	CASTER_OUT_OF_BOX,		///< not in the sun's box
	CASTER_OUT_OF_VIEW,		///< in the box, its shadow reaching nothing drawn
	CASTER_DRAWN,
	CASTER_ON_MAIN,				///< a part of another model: gathered on the main thread after the fork
};
static std::vector<RenderObjClass *> s_casters;
static std::vector<UnsignedByte> s_casterVerdicts;

/** What goes into the map is what stands in the sun's box, not what the tactical camera can see.
		Culling by the camera meant a tank just off the left of the screen stopped casting, so its shadow
		blinked out while the shadow of the tank beside it stayed - and scrolling turned that into a row
		of shadows flickering along the edge of the frame.  That tank is still in the map, because its
		shadow sweeps onto the screen.  What can be left out is a caster whose shadow, followed downwind
		to the lowest ground and widened by the filter, never meets the frame: no pixel drawn this frame
		reads a texel it is nearest the sun in, so the map reads the same everywhere it is read.  A
		caster drawn is posed here as well (Render's own first half, the clock and the bones), so the
		whole of a caster's CPU work is one job item. */
static UnsignedByte gatherCaster( RenderObjClass *robj, const Matrix3D &sun, Real halfWidth,
	const SunShadowCasterCull &casterCull )
{
	SphereClass bound = robj->Get_Bounding_Sphere();
	const Bool posed = W3DModelDraw::getPosedBoundingSphere( robj, bound );	// see casterSphere
	Vector3 inSun;
	Matrix3D::Inverse_Transform_Vector( sun, posed ? bound.Center : robj->Get_Position(), &inSun );
	const Real reach = halfWidth + bound.Radius;
	if (inSun.X < -reach || inSun.X > reach || inSun.Y < -reach || inSun.Y > reach)
		return CASTER_OUT_OF_BOX;
	if (!casterCull.Visible(bound))
	{
		CasterAnimationClock::advance(robj);
		return CASTER_OUT_OF_VIEW;
	}
	if (robj->Class_ID() == RenderObjClass::CLASSID_HLOD)
		((HLodClass *)robj)->Pose_For_Render();
	return CASTER_DRAWN;
}

/** One fork for the pass's CPU work, so the main thread works through it with the pool instead of
		waiting on it: the smoke cull's chunks first, the heaviest items, then one caster an item, so
		no thread is left holding a long group at the end.  A caster's gather reads it, its HTree and
		the shared animation data, and writes only the caster and its sub-objects: the motion channels'
		shared caches are safe across threads and decode the same values from any cache state
		(motchan.cpp), the combo motions are peeked rather than counted, and an embedded animation sound
		never plays because nothing hands AnimatedSoundMgrClass a sound library, so Trigger_Sound
		returns its frame untouched.  A part of another model is left to the main thread, since its
		transform reaches up into a container a second caster may share.  Each verdict goes to the
		caster's own slot, and Render then draws in list order as before, the pose current. */
struct ShadowPassJob
{
	Int smokeChunks;
	const Matrix3D *sun;
	Real halfWidth;
	const SunShadowCasterCull *casterCull;
};

static void shadowPassItem( Int index, void *context )
{
	const ShadowPassJob &job = *(const ShadowPassJob *)context;
	if (index < job.smokeChunks)
	{
		cullSmokeChunk( index );
		return;
	}
	const Int c = index - job.smokeChunks;
	RenderObjClass *robj = s_casters[ c ];
	s_casterVerdicts[ c ] = robj->Get_Container() != NULL ? (UnsignedByte)CASTER_ON_MAIN
		: gatherCaster( robj, *job.sun, job.halfWidth, *job.casterCull );
}

/** Where an edge of the view crosses the level z, held to the stretch between its near and far
		planes. */
static Vector3 viewEdgeAtHeight( const Vector3 &nearPoint, const Vector3 &farPoint, Real z )
{
	if (nearPoint.Z <= z)
		return nearPoint;
	if (farPoint.Z >= z)
		return farPoint;
	return nearPoint + (farPoint - nearPoint) * ((nearPoint.Z - z) / (nearPoint.Z - farPoint.Z));
}

/** What the frame wants of the sun's box, for -shadowmapreport: half the width the box goes round, and
		what the same ground would ask of a box centred on the look point. */
static Real s_sunBoxWanted = 0.0f;
static Real s_sunBoxWantedCentred = 0.0f;

/** How wide the sun's box has to be to hold the ground the tactical camera sees, and where its middle
		goes.  Every ground point in view lies on an edge-bounded stretch of the view between the highest
		and the lowest ground on the map, so each edge is cut at both heights and the eight points are
		taken into the sun's frame around the look point.  The lowest level alone would miss a hill at
		the bottom of the screen, whose point sits much nearer the camera and can land outside all four
		low ones in the sun's frame.  The look point is nowhere near the middle of that shape, the far
		side of the frame reaching further than the near one, so a box centred on it spends texels on
		ground no pixel reads.  The box goes round the shape instead. */
static Real shadowMapHalfWidth( const CameraClass &sceneCamera, const Matrix3D &sunAtFocus, Real lowestGround,
	Real highestGround, Vector3 *middle )
{
	const Vector3 *corners = sceneCamera.Get_Frustum().Corners;
	Real loX = 0.0f, hiX = 0.0f, loY = 0.0f, hiY = 0.0f;
	Real centred = 0.0f;
	for (Int i = 0; i < 8; ++i)
	{
		const Vector3 ground = viewEdgeAtHeight( corners[ i & 3 ], corners[ (i & 3) + 4 ],
			(i < 4) ? lowestGround : highestGround + SHADOW_MAP_RECEIVER_HEADROOM );
		Vector3 inSun;
		Matrix3D::Inverse_Transform_Vector( sunAtFocus, ground, &inSun );
		loX = WWMath::Min( loX, inSun.X );
		hiX = WWMath::Max( hiX, inSun.X );
		loY = WWMath::Min( loY, inSun.Y );
		hiY = WWMath::Max( hiY, inSun.Y );
		centred = WWMath::Max( centred, WWMath::Max( WWMath::Fabs( inSun.X ), WWMath::Fabs( inSun.Y ) ) );
	}
	loX -= SHADOW_MAP_FIT_MARGIN;
	hiX += SHADOW_MAP_FIT_MARGIN;
	loY -= SHADOW_MAP_FIT_MARGIN;
	hiY += SHADOW_MAP_FIT_MARGIN;
	const Real needed = WWMath::Max( hiX - loX, hiY - loY ) * 0.5f;
	s_sunBoxWanted = needed;
	s_sunBoxWantedCentred = centred;
	/* It grows at once and shrinks only a whole step late.  The look point's own ground height moves
		 the footprint in the sun's frame as the camera scrolls over hills, and a box that followed it
		 both ways would hop across a step and back, and every shadow edge on the screen with it. */
	static Real held = SHADOW_MAP_HALF_WIDTH;
	if (needed > held || needed < held - SHADOW_MAP_HALF_WIDTH_STEP)
	{
		const Real stepped = WWMath::Ceil( needed / SHADOW_MAP_HALF_WIDTH_STEP ) * SHADOW_MAP_HALF_WIDTH_STEP;
		held = WWMath::Clamp( stepped, SHADOW_MAP_HALF_WIDTH, SHADOW_MAP_WIDEST_HALF_WIDTH );
	}
	Matrix3D::Transform_Vector( sunAtFocus, Vector3( SunBoxMiddle( loX, hiX, held ), SunBoxMiddle( loY, hiY, held ), 0.0f ), middle );
	return held;
}

/** The freecam's box: the whole map.  Its middle at the lowest ground, and its eight corners at the
		lowest ground and at the highest plus aircraft headroom, taken into the sun's frame, give the half
		width and how far the box reaches toward the sun and away from it.  The sun's seat is set back
		past the nearest corner and the far plane past the furthest, so nothing on the map falls out of
		the box's depth however low the sun is. */
static void wholeMapSunBox( const Vector3 &toSun, Vector3 *focus, Real *halfWidth, Real *sunDistance, Real *farClip )
{
	Region3D extent;
	TheTerrainRenderObject->getDrawnExtent( &extent );	// the border ring is drawn, so it takes shadows too
	const Real lowest = extent.lo.z;
	const Real highest = extent.hi.z + SHADOW_MAP_WHOLE_MAP_HEADROOM;
	focus->Set( (extent.lo.x + extent.hi.x) * 0.5f, (extent.lo.y + extent.hi.y) * 0.5f, lowest );

	Matrix3D sunAtFocus;
	sunAtFocus.Look_At( *focus + toSun, *focus, 0.0f );
	Real across = 0.0f;
	Real towardSun = 0.0f;
	Real awayFromSun = 0.0f;
	for (Int corner = 0; corner < 8; ++corner)
	{
		const Vector3 at( (corner & 1) ? extent.hi.x : extent.lo.x, (corner & 2) ? extent.hi.y : extent.lo.y,
			(corner & 4) ? highest : lowest );
		Vector3 inSun;
		Matrix3D::Inverse_Transform_Vector( sunAtFocus, at, &inSun );
		across = WWMath::Max( across, WWMath::Max( WWMath::Fabs( inSun.X ), WWMath::Fabs( inSun.Y ) ) );
		const Real along = Vector3::Dot_Product( at - *focus, toSun );
		towardSun = WWMath::Max( towardSun, along );
		awayFromSun = WWMath::Max( awayFromSun, -along );
	}
	*halfWidth = WWMath::Ceil( across / SHADOW_MAP_HALF_WIDTH_STEP ) * SHADOW_MAP_HALF_WIDTH_STEP;
	*sunDistance = towardSun + SHADOW_MAP_WHOLE_MAP_DEPTH_MARGIN + SHADOW_MAP_NEAR_CLIP;
	*farClip = *sunDistance + awayFromSun + SHADOW_MAP_WHOLE_MAP_DEPTH_MARGIN;
}

/** The sun's depth pass.  The casters are the ones that cast a volume today, drawn again from the
		sun into a depth buffer nothing samples yet, so this phase can be proved on its own: with it
		off the frame is what it was, and with it on the map has the world in it and the frame is
		still what it was.  The box is square and goes round what the tactical camera can see,
		which is the ground the player can see; a cascade is only worth it once the box has to cover
		more than one view.  SHADOW-MAP-PLAN.md phase 1. */
void W3DVolumetricShadowManager::renderShadowMap( CameraClass &sceneCamera )
{
	// A failed, disabled or empty pass must not expose the previous view's shadow.
	SunShadow::Clear(DX8Wrapper::_Get_D3D_Device());
#if defined(__linux__)
	// The SDL device reads the D3D9 state it was handed.  Under Direct3D 11 nothing reads it back,
	// and a flush here would send every held-back state to a device that draws nothing, every frame.
	DX8Wrapper::Flush_Deferred_D3D9_State();
#endif
	// Trees historically cast under either shadow option. Smoke has its own option;
	// it may keep an otherwise empty depth capture alive without enabling geometry.
#if defined(__linux__)
	const Bool geometryShadows = TheGlobalData->m_useShadowVolumes || TheGlobalData->m_useShadowDecals;
	const Bool captureShadows = geometryShadows || TheGlobalData->m_volumetricSmokeShadows;
#else
	const Bool geometryShadows = TRUE;
	const Bool captureShadows = m_shadowList != NULL;
#endif

	/* The freecam asks for a map four times as wide and makes do with the usual one if refused.  A
		 refusal is remembered until the freecam lands: asking again every frame released the usual
		 map, failed the large one and made the usual one again, a texture rebuild a frame. */
	const Bool wholeMap = TheTacticalView != NULL && TheTacticalView->isFreeCamera();
	static Bool wholeMapRefused = FALSE;
	if (!wholeMap)
		wholeMapRefused = FALSE;
	/* The ShadowQuality option halves or doubles the usual map: 1024, 2048 or 4096 a side.  The filter
		 below is held in ground units against the 2048 map, so a level changes how sharp an edge is
		 and not how wide its penumbra is. */
	const UnsignedInt chosenTexels = (SHADOW_MAP_TEXELS / 2) << TheGlobalData->m_shadowQuality;
	UnsignedInt texels = chosenTexels;
	Bool begun = FALSE;
	if (TheGlobalData->m_shadowMap && captureShadows && TheTacticalView != NULL)
	{
		if (wholeMap && !wholeMapRefused && SunShadow::Begin( DX8Wrapper::_Get_D3D_Device(), SHADOW_MAP_WHOLE_MAP_TEXELS ))
		{
			texels = SHADOW_MAP_WHOLE_MAP_TEXELS;
			begun = TRUE;
		}
		else
		{
			if (wholeMap)
				wholeMapRefused = TRUE;
			begun = SunShadow::Begin( DX8Wrapper::_Get_D3D_Device(), chosenTexels );
		}
	}
	if (!begun)
	{
		//no Direct3D 11 device, or it refused the surface: the volumes keep the frame, no smoke is
		//read out of a map the last frame filled, and every cloud keeps its blob
		SunShadow::FillSmoke(DX8Wrapper::_Get_D3D_Device(), NULL, 0, 0.0f );
		forgetSmokeInSunMap();
		return;
	}

#ifdef DEBUG_LOGGING
	// The scene timer includes this pass and cannot say so.
	extern Real TheShadowMapMS;
	extern Int TheShadowMapCasters;
	extern UnsignedInt TheShadowMapDraws;
	Int castersCounted = 0;
	Int64 tShadowStart;
	const unsigned shadowDrawsBefore = DX8Wrapper::Get_Draw_Calls();
	tShadowStart = Clock_Ticks();
#endif

	Vector3 toSun = TheW3DShadowManager->getLightPosWorld( 0 );
	toSun.Normalize();

	Vector3 focus;
	Vector3 boxMiddle;
	Real halfWidth;
	Real sunDistance = SHADOW_MAP_SUN_DISTANCE;
	Real farClip = SHADOW_MAP_FAR_CLIP;
	Matrix3D transform;
	const Real lowestReceiver = TheTerrainRenderObject->getMinHeight();
	if (wholeMap)
	{
		wholeMapSunBox( toSun, &focus, &halfWidth, &sunDistance, &farClip );
		transform.Look_At( focus + toSun * sunDistance, focus, 0.0f );
		boxMiddle = focus;
		s_sunBoxWanted = s_sunBoxWantedCentred = halfWidth;
	}
	else
	{
		Coord3D look;
		TheTacticalView->getPosition( &look );
		focus.Set( look.x, look.y, TheTerrainRenderObject->getDrawHeight( look.x, look.y ) );
		transform.Look_At( focus + toSun * sunDistance, focus, 0.0f );
		Vector3 middle;
		halfWidth = shadowMapHalfWidth( sceneCamera, transform, lowestReceiver,
			TheTerrainRenderObject->getMaxHeight(), &middle );
		// Slid along the sun's own ray back to the look point's height, which moves nothing on the map
		// and keeps the box's depth, below, reckoned from the height it always was.
		boxMiddle = middle + toSun * ((focus.Z - middle.Z) / WWMath::Max( toSun.Z, 0.01f ));
		/* The box's depth has to hold the ground its width holds.  Level ground a distance across the
			 box toward or away from the sun sits that distance times the sun's cotangent nearer or further
			 along the ray, so a box opened for the zoom with a low sun put the top of the screen past the
			 far plane, lit, and clipped the casters at the near one.  The usual depth stays wherever it
			 already covers that.  Aircraft above the highest ground count, as in wholeMapSunBox, and the
		 sun is held where the frame's caster cull stops sweeping, so a very low sun deepens the box
		 rather than cutting it short. */
		const Real horizontal = WWMath::Sqrt( toSun.X * toSun.X + toSun.Y * toSun.Y );
		const Real along = (halfWidth * horizontal + TheTerrainRenderObject->getMaxHeight()
			+ SHADOW_MAP_WHOLE_MAP_HEADROOM - lowestReceiver) / WWMath::Max( toSun.Z, 0.01f )
			+ SHADOW_MAP_WHOLE_MAP_DEPTH_MARGIN;
		sunDistance = WWMath::Max( SHADOW_MAP_SUN_DISTANCE, along + SHADOW_MAP_NEAR_CLIP );
		farClip = sunDistance + WWMath::Max( SHADOW_MAP_FAR_CLIP - SHADOW_MAP_SUN_DISTANCE, along );
	}

	CameraClass sun;
	sun.Set_Projection_Type( CameraClass::ORTHO );
	sun.Set_View_Plane( Vector2( -halfWidth, -halfWidth ), Vector2( halfWidth, halfWidth ) );
	sun.Set_Clip_Planes( SHADOW_MAP_NEAR_CLIP, farClip );

	/* The box has to sit on whole texels of its own map, or every scroll of the camera slides the
		 grid under the world by a fraction of a texel and every shadow edge crawls and sparkles.  The
		 box's middle is taken into the sun's own frame, rounded to the texel it lands in, and taken back
		 out: the box then moves in texel steps and a shadow that did not move does not shimmer.  The
		 frame it is rounded in has to stay put in the world.  Rounded in the box's own frame, which is
		 centred on that middle, the middle is always at zero and rounds to itself: the grid
		 slid on every scroll all the same.  The sun's frame on the world's origin turns the same way,
		 since only the sun's direction decides that, and holds still. */
	const Real texelWidth = (2.0f * halfWidth) / (Real)texels;
	Matrix3D sunAtOrigin;
	sunAtOrigin.Look_At( toSun, Vector3( 0.0f, 0.0f, 0.0f ), 0.0f );
	Vector3 focusInSun;
	Matrix3D::Inverse_Transform_Vector( sunAtOrigin, boxMiddle, &focusInSun );
	focusInSun.X = WWMath::Floor( focusInSun.X / texelWidth + 0.5f ) * texelWidth;
	focusInSun.Y = WWMath::Floor( focusInSun.Y / texelWidth + 0.5f ) * texelWidth;
	Vector3 snapped;
	Matrix3D::Transform_Vector( sunAtOrigin, focusInSun, &snapped );
	transform.Look_At( snapped + toSun * sunDistance, snapped, 0.0f );

	sun.Set_Transform( transform );

	Matrix4x4 projection;
	sun.Get_D3D_Projection_Matrix( &projection );
	DX8Wrapper::Set_Projection_Transform_With_Z_Bias( projection, SHADOW_MAP_NEAR_CLIP, farClip );
	Matrix3D view;
	transform.Get_Orthogonal_Inverse( view );
	DX8Wrapper::Set_Transform( D3DTS_VIEW, view );

	// Depth is the whole point of the pass and colour is the whole cost of it.
	DX8Wrapper::Set_DX8_Render_State( D3DRS_COLORWRITEENABLE, 0 );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_ZENABLE, TRUE );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_ZWRITEENABLE, TRUE );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_ZFUNC, D3DCMP_LESSEQUAL );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_ALPHABLENDENABLE, FALSE );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILENABLE, FALSE );
	/* Back faces only.  What the map holds is then the far side of every caster, which is behind
		 the surface that receives the light by the thickness of the object: a hull cannot shadow
		 itself, and the bias has only the map's own texel to cover rather than a whole tank. */
	DX8Wrapper::Set_DX8_Render_State( D3DRS_CULLMODE, D3DCULL_CW );

	RenderInfoClass sunInfo( sun );
	// MeshClass::Render leaves the light pieces (beams, glows) out under this hint.
	sunInfo.Push_Override_Flags( RenderInfoClass::RINFO_OVERRIDE_SHADOW_RENDERING );
	MeshClass::Shadow_Pass_Light_Meshes = 0;
	/* On Direct3D 11 the opaque casters (rigid, alpha tested and skins, the last skinned on the GPU)
		 skip the texture categories and go into instanced depth-only draws, one a piece of a model
		 (DX8MeshRendererClass::Flush_Shadow_Casters).  The SDL device has no such draw, and
		 -shadowmapoldcasters keeps the old way for an A/B. */
#if defined(__linux__)
	MeshClass::Shadow_Lean_Casters = false;
#else
	MeshClass::Shadow_Lean_Casters = Direct3D11_Shadow_Map_Bound() && !TheGlobalData->m_shadowMapOldCasters;
#endif
	DX8MeshRendererClass::Reset_Shadow_Caster_Counts();
	const unsigned shadowOldDrawsBefore = DX8Wrapper::Get_Draw_Calls();
#ifndef DEBUG_LOGGING
	Int castersCounted = 0;
#endif
	Int castersOutOfView = 0;

	/* The filter's limits were chosen in texels of the 900 box.  Held at the same width on the ground
		 as the box opens, a tank's edge stays as hard and a helicopter's shadow as pale from full height
		 as it does at the usual one; counted in texels they would both spread with the zoom.  The
		 freecam's larger map is the same rule: it is the width of a texel on the ground that counts. */
	const Real texelsPerBoxTexel = (2.0f * SHADOW_MAP_HALF_WIDTH / (Real)SHADOW_MAP_TEXELS) / texelWidth;
	const Real widest = texelsPerBoxTexel * ((TheGlobalData->m_shadowMapWidest > 0.0f)
		? TheGlobalData->m_shadowMapWidest : SHADOW_MAP_WIDEST_TEXELS);
	const Real narrowest = texelsPerBoxTexel * SHADOW_MAP_NARROWEST_TEXELS;

	/* How far across the map a pixel reads, which is how far beside a caster's own outline its
		 shadow can still darken one.  sun_reaching in ffshader.h: the blocker search's corner tap is
		 widest times the square root of two away, the filter's turned corner the same at its widest,
		 the normal offset at most 0.6 of a texel, and a point sampled tap reads the texel whose centre
		 is up to 0.71 away.  1.5 and 2 cover those with room.  Receivers sit no lower than the
		 lowest ground on the map: anything under it is seen through the ground, which is drawn and
		 writes depth in front of it.  A sun at the horizon sweeps forever, so then nothing is left
		 out, and nothing is while a water mirror can read this map through a camera other than this
		 one. */
	const FrustumClass &seen = sceneCamera.Get_Frustum();
	const Real filterReach = (widest * 1.5f + 2.0f) * texelWidth;
	const Bool cullToFrame = toSun.Z > 0.01f && !waterMirrorReadsTheMap();
	const SunShadowCasterCull casterCull={seen,toSun,lowestReceiver,SHADOW_MAP_CASTER_PAD,filterReach,SHADOW_MAP_OVERLAY_REACH,cullToFrame};

#if defined(__linux__)
	W3DVolumetricShadow *firstCaster = TheGlobalData->m_useShadowVolumes ? m_shadowList : NULL;
#else
	W3DVolumetricShadow *firstCaster = m_shadowList;
#endif
	beginSmokeMap( transform, halfWidth, farClip );
	/* A tick running beside the render (-logicthread 1 and 2) can reach a live model through
		 getDrawModulesFlushed and set its state or read its bones, so it waits here from the casters'
		 gathering to the end of their poses (LogicThread::g_liveModelLock). */
	std::unique_lock<std::recursive_mutex> liveModels( LogicThread::g_liveModelLock );
	s_casters.clear();
	for (W3DVolumetricShadow *shadow = firstCaster; shadow; shadow = shadow->m_next)
	{
		RenderObjClass *robj = shadow->getRenderObject();
		if (robj != NULL && shadow->isRenderEnabled() && !shadow->isInvisibleEnabled())
			s_casters.push_back( robj );
	}
	s_casterVerdicts.resize( s_casters.size() );

	{
		ShadowPassJob job;
		job.smokeChunks = s_smoke.chunks;
		job.sun = &transform;
		job.halfWidth = halfWidth;
		job.casterCull = &casterCull;
		const Int items = job.smokeChunks + (Int)s_casters.size();
		if (items > 0)
			JobSystem::parallel_for( items, 1, shadowPassItem, &job );
	}

	// the parts of other models, their containers posed by now
	for (size_t c = 0; c < s_casters.size(); ++c)
	{
		if (s_casterVerdicts[ c ] == CASTER_ON_MAIN)
			s_casterVerdicts[ c ] = gatherCaster( s_casters[ c ], transform, halfWidth, casterCull );
		if (s_casterVerdicts[ c ] == CASTER_OUT_OF_VIEW)
			++castersOutOfView;
	}
	liveModels.unlock();

	for (size_t c = 0; c < s_casters.size(); ++c)
	{
		if (s_casterVerdicts[ c ] != CASTER_DRAWN)
			continue;
		RenderObjClass *robj = s_casters[ c ];

		/* An own stealthed unit casts only a share of its shadow, breathing with its fade, the way
			 the cloak lets the ground show through its body (effect_cloak_shadow in ffshader.h).  A
			 render object with no drawable behind it, a ghost or a prop, casts in full. */
		sunInfo.drawEffect = DRAW_EFFECT_NONE;
		const DrawableInfo *casterInfo = (const DrawableInfo *)robj->Get_User_Data();
		const Drawable *caster = casterInfo ? casterInfo->m_drawable : NULL;
		if (caster && SunShadow::CasterEffects(DX8Wrapper::_Get_D3D_Device())
			&& (caster->getStealthDrawnLook() == STEALTHLOOK_VISIBLE_FRIENDLY
				|| caster->getStealthDrawnLook() == STEALTHLOOK_VISIBLE_FRIENDLY_DETECTED)
			&& !caster->isKindOf( KINDOF_MINE )
			&& caster->getStealthFade() > 0.001f)
		{
			sunInfo.drawEffect = DRAW_EFFECT_CLOAK_SHADOW;
			sunInfo.drawEffectParameters[3] = caster->getStealthSolid();
		}

		robj->Render( sunInfo );
		++castersCounted;
	}
	// Trees have no volume-shadow entry: batched foliage and object palms used
	// separate flattened silhouettes. Capture their actual geometry in the sun map.
	sunInfo.drawEffect = DRAW_EFFECT_NONE;
	// Use the trees actually present. The loader can override ShowTrees for multiplayer,
	// and changing that preference does not remove trees from an already loaded map.
	if (geometryShadows)
		castersCounted += TheTerrainRenderObject->renderTreeShadowCasters(sunInfo, &sceneCamera, casterCull);
	// Off before anything below renders a mesh: the sort lists' meshes come through Render again,
	// after the instanced casters have gone.
	TheDX8MeshRenderer.Flush_Shadow_Casters();
	MeshClass::Shadow_Lean_Casters = false;
	TheDX8MeshRenderer.Flush();
	/* A mesh the material system calls translucent goes to the sort lists rather than to the mesh
		 renderer, and a helicopter's rotor disc is one of them: without this the map holds the
		 fuselage alone, and a fuselage is too thin a thing to read as a shadow once the filter opens.
		 Draining them here is safe because the pass runs before the frame queues anything of its
		 own, so everything in those lists was put there by the loop above. */
	WW3D::Render_And_Clear_Static_Sort_Lists( sunInfo );
	/* And the rotor itself goes further still: its mesh carries the SORT flag, so the mesh renderer
		 hands it to the sorting renderer, which holds it for the end of the scene and would draw it
		 onto the screen rather than into the map.  The backend writes depth for a blended caster
		 while the pass runs and cuts it at its alpha, which keeps the blades. */
	SortingRendererClass::Flush();

	/* The bridge decks are not casters in the list above and have to be in the map all the same:
		 without them the sun reached through a deck, and a tank crossing it laid one shadow on the
		 deck and a second on the ground under the bridge.  Drawn last so the bias below reaches no
		 other caster.  A deck goes in with both faces, so the map holds its top, and a top that
		 tilts away from the sun would shadow its own far edge in stripes; the slope bias pushes it
		 back by what its tilt across a texel or two is worth, which is nothing next to the height
		 of a bridge over the ground and leaves a unit on the deck nearer the sun than the deck.
		 Nothing else in the game sets this state, so it goes back to zero rather than to the
		 wrapper's cached value, which an invalidate leaves as a sentinel. */
	const float bridgeSlopeBias = SHADOW_MAP_BRIDGE_SLOPE_BIAS;
	DX8Wrapper::Set_DX8_Render_State( D3DRS_SLOPESCALEDEPTHBIAS, *(const uint32 *)&bridgeSlopeBias );
	if (geometryShadows)
		TheTerrainRenderObject->getBridgeBuffer()->drawBridgeShadowCasters();
	DX8Wrapper::Set_DX8_Render_State( D3DRS_SLOPESCALEDEPTHBIAS, 0 );

	DX8Wrapper::Set_DX8_Render_State( D3DRS_COLORWRITEENABLE,
		D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN | D3DCOLORWRITEENABLE_BLUE
		| D3DCOLORWRITEENABLE_ALPHA );

	// Invalidate the engine caches before restoring the device snapshot: invalidation itself
	// unbinds textures and flushes deferred states. The restored scene must be the last writer.
#if defined(__linux__)
	DX8Wrapper::Invalidate_Cached_Render_States();
	const bool captured = SunShadow::End(DX8Wrapper::_Get_D3D_Device());
#else
	SunShadow::End(DX8Wrapper::_Get_D3D_Device());	// Direct3D 11 carries on whether or not it bound
#endif

	// The smoke goes into a map of its own through the sun the casters were just drawn with.
	// past the map's limit the smoke nearest the camera wins: the freecam's box is centred on the
	// map's middle, which is not where it is looking from
	// The cull ran beside the casters' poses (beginSmokeMap, cullSmokeChunk).
#if defined(__linux__)
	if (captured)
		endSmokeMap( wholeMap ? sceneCamera.Get_Position() : focus );
	else {
		SunShadow::FillSmoke(DX8Wrapper::_Get_D3D_Device(), NULL, 0, 0.0f );
		forgetSmokeInSunMap();
	}
#else
	// Direct3D 11 fills the smoke map whether or not the depth capture bound, as it always has.
	endSmokeMap( wholeMap ? sceneCamera.Get_Position() : focus );
#endif

	// The frame's own camera, put back: the view, the projection and the viewport all went with the
	// sun.  Without this everything drawn after the pass is drawn from the sun's seat, which is the
	// whole picture rather than a corner of it.
	sceneCamera.Apply();

	/* And its view said to the backend outright.  The sorted particles are written in this camera's
		 space and drawn with an identity view, and their pixels go back to the world through this
		 matrix; a guess at it from whatever perspective draw came last picked up the camera-relative
		 view the aligned spheres draw with.  In the layout DX8Wrapper hands the device. */
	{
		Matrix4x4 view;
		DX8Wrapper::Get_Transform( D3DTS_VIEW, view );
		const Matrix4x4 deviceView = view.Transpose();
#if defined(__linux__)
		// Camera::Apply defers the view in render_state, outside the D3D9 state
		// queue. Publish this one transform before snapshotting receiver coordinates.
		DX8Wrapper::_Set_DX8_Transform(D3DTS_VIEW, deviceView);
#endif
		Direct3D11_Set_Scene_View( (const float *)&deviceView );
	}

	/* And what turns the map into a shadow.  The matrix that takes a pixel from the frame's clip
		 space into the sun's is built in the backend, out of the sun's own view and projection as it
		 held them during the pass and the frame's as it holds them now: both are already there, in
		 one convention, and a matrix assembled on this side would have to agree with a layout it
		 cannot see.  SHADOW-MAP-PLAN.md phase 2. */
	/* The two conversions the filter needs, both of them the box's own arithmetic.  A texel is this
		 many world units across, and a unit of depth is the whole of the near to far range, because
		 an orthographic projection puts depth on a straight line. */
	const Real worldPerTexel = texelWidth;
	const Real unitsPerUnitOfDepth = farClip - SHADOW_MAP_NEAR_CLIP;
	/* The bias is a share of that range, picked for the usual 3990 units.  The freecam's deeper box,
		 or the usual one deepened for a low sun, would stretch it to tens of units and lift every
		 shadow off its caster, so it is held at the same distance in the world: six units. */
	const Real depthBias = SHADOW_MAP_DEPTH_BIAS * (SHADOW_MAP_FAR_CLIP - SHADOW_MAP_NEAR_CLIP) / unitsPerUnitOfDepth;

	// -shadowtune overrules any of the four that it was given; a zero leaves the build's own.
	const Real penumbra = (TheGlobalData->m_shadowMapPenumbra > 0.0f)
		? TheGlobalData->m_shadowMapPenumbra : SHADOW_MAP_PENUMBRA_PER_UNIT;
	const Real skyFill = (TheGlobalData->m_shadowMapSkyFill > 0.0f)
		? TheGlobalData->m_shadowMapSkyFill : SHADOW_MAP_SKY_FILL;
	Real strength = (TheGlobalData->m_shadowMapStrength > 0.0f)
		? TheGlobalData->m_shadowMapStrength : SHADOW_MAP_STRENGTH;
	if (TheGlobalData->m_lightingStyle == LIGHTING_STYLE_REFORGED && TheGlobalData->m_shadowMapStrength <= 0.0f)
		strength = SHADOW_MAP_REFORGED_STRENGTH;

	/* Said last, and only on the way out: everything above can bail, and the volumes have to know
		 whether this frame's shadows are in the map or still theirs to draw.  The count of casters is
		 not part of that answer.  It was, and a frame that happened to hold none - a camera over open
		 ground - handed the frame back to the volumes for that one frame, so the whole scene's
		 shadows changed style and back again as the camera moved. Backend scene ownership is
		 installed only after successful parameters. */
#if defined(__linux__)
	DX8Wrapper::Flush_Deferred_D3D9_State();	// as at the top: only the SDL device reads it
	if (captured)
		SunShadow::Parameters(DX8Wrapper::_Get_D3D_Device(), depthBias, strength, widest,
			narrowest, penumbra / worldPerTexel, unitsPerUnitOfDepth, skyFill);
#else
	// Direct3D 11 takes the parameters whether or not the depth capture bound, as it always has.
	SunShadow::Parameters(DX8Wrapper::_Get_D3D_Device(), depthBias, strength, widest,
		narrowest, penumbra / worldPerTexel, unitsPerUnitOfDepth, skyFill);
#endif

#ifdef DEBUG_LOGGING
	{
		Int64 tShadowEnd, freq;
		tShadowEnd = Clock_Ticks();
		freq = Clock_Ticks_Per_Second();
		if( freq > 0 )
			TheShadowMapMS += (Real)((double)(tShadowEnd - tShadowStart) * 1000.0 / (double)freq);
		TheShadowMapCasters += castersCounted;
		// the instanced casters' draws went past the wrapper's count
		TheShadowMapDraws += DX8Wrapper::Get_Draw_Calls() - shadowDrawsBefore + DX8MeshRendererClass::Shadow_Lean_Draws;
	}
#endif

	// The report costs a full stall of the pipeline, so it is one line a second rather than one a
	// frame: what it answers is whether the pass draws the world at all, and that does not change
	// thirty times a second.
#if defined(__linux__)
	// Foliage, bridges and smoke do not increment the volume-caster count.
	// Report any completed capture so those settings remain diagnosable.
	const bool hasReportableCapture = captured;
#else
	const bool hasReportableCapture = castersCounted > 0;
#endif
	if (TheGlobalData->m_shadowMapReport && hasReportableCapture)
	{
		static UnsignedInt nextReportFrame = 0;
		const UnsignedInt frame = TheGameLogic ? TheGameLogic->getFrame() : 0;
		if (frame >= nextReportFrame)
		{
			nextReportFrame = frame + LOGICFRAMES_PER_SECOND;
			// The meshes the lean path left to the old one, by the first reason each failed on.
			AsciiString oldMeshes;
			for (Int reason = 0; reason < DX8MeshRendererClass::SHADOW_OLD_REASON_COUNT; ++reason)
			{
				if (DX8MeshRendererClass::Shadow_Old_Meshes[reason] != 0)
				{
					AsciiString entry;
					entry.format(" %s %d", DX8MeshRendererClass::Shadow_Old_Reason_Name(reason),
						DX8MeshRendererClass::Shadow_Old_Meshes[reason]);
					oldMeshes.concat(entry);
				}
			}
			DEBUG_LOG(("SHADOWMAP: box half width %.0f, frame wants %.0f (%.0f centred on the look point), %.2f units a texel, %d casters, %d left out as reaching nothing in view, %d light meshes left out, lean %d draws %d instances (%d alpha tested, %d skinned), old %u draws, old meshes:%s, %s\n",
				halfWidth, s_sunBoxWanted, s_sunBoxWantedCentred, texelWidth,
				castersCounted, castersOutOfView, MeshClass::Shadow_Pass_Light_Meshes,
				DX8MeshRendererClass::Shadow_Lean_Draws, DX8MeshRendererClass::Shadow_Lean_Instances,
				DX8MeshRendererClass::Shadow_Lean_Alpha_Tested, DX8MeshRendererClass::Shadow_Lean_Skinned,
				DX8Wrapper::Get_Draw_Calls() - shadowOldDrawsBefore,
				oldMeshes.isEmpty() ? " none" : oldMeshes.str(),
				SunShadow::Report(DX8Wrapper::_Get_D3D_Device()).c_str()));
		}
	}
}

/// (G210) logging only: the part of the pass that has just ended
static void volumesLap( Int64 &at, Int part )
{
	const Int64 now = Clock_Ticks();
	s_volumeTicks[ part ] += now - at;
	at = now;
}

#if defined(_WIN32)
extern long long TheVolumeMapTicks, TheVolumeFillTicks, TheVolumeUnmapTicks;		// dx11backend.cpp
#else
static long long TheVolumeMapTicks = 0, TheVolumeFillTicks = 0, TheVolumeUnmapTicks = 0;
#endif

static void logSlowVolumes( Int shadows, Int dynamicVolumes, Int staticVolumes )
{
	const Real perMs = (Real)Clock_Ticks_Per_Second() / 1000.0f;
	Int64 total = 0;
	for (Int part = 0; part < VT_PARTS; ++part)
		total += s_volumeTicks[ part ];
	const Real ms = (Real)total / perMs;
	const Bool watched = s_watchRebuilds;
	s_watchRebuilds = ms > s_slowVolumesMs * 0.7f;
	static Int s_lines = 0, s_unsaid = 0;
	static UnsignedInt s_lastPicture = 0;
	if (ms < s_slowVolumesMs || s_lines >= 1500)
		return;
	const UnsignedInt picture = WW3D::Get_Frame_Count();
	if (picture - s_lastPicture < 4 || !watched)
	{
		++s_unsaid;
		return;
	}
	s_lastPicture = picture;
	++s_lines;
	DEBUG_LOG(( "SLOW VOLUMES frame %u: %.1f ms | %d shadows looked at %.2f planned %.2f (the ground under %d in %.2f) put down %.2f (%d of them made at once, %d polygons, %.2f, the longest %.2f '%s') | "
		"%d made on the pool %.2f (%d skins, %d polygons, %.2f in all, the longest %.2f, %d polygons, '%s') | gathered %.2f | to the card %.2f (map %.2f, fill %.2f, unmap %.2f) | drawn %.2f | "
		"%d dynamic, %d static | %d more since the last line\n",
		TheGameLogic->getFrame(), ms, shadows, s_volumeTicks[ VT_LOOKS ] / perMs, s_volumeTicks[ VT_PLANS ] / perMs,
		s_groundPaddings.load( std::memory_order_relaxed ), s_groundPaddingTicks.load( std::memory_order_relaxed ) / perMs, s_volumeTicks[ VT_COMMITS ] / perMs,
		s_atOnceCount, s_atOncePolys, s_atOnceTicks / perMs, s_atOnceLongest / perMs, s_atOnceName,
		s_rebuildCount, s_volumeTicks[ VT_REBUILDS ] / perMs, s_rebuildSkins, s_rebuildPolys, s_rebuildSum / perMs, s_rebuildLongest / perMs, s_rebuildLongestPolys, s_rebuildName,
		s_volumeTicks[ VT_GATHER ] / perMs, s_volumeTicks[ VT_PREPARE ] / perMs, TheVolumeMapTicks / perMs, TheVolumeFillTicks / perMs, TheVolumeUnmapTicks / perMs,
		s_volumeTicks[ VT_DRAW ] / perMs, dynamicVolumes, staticVolumes, s_unsaid ));
	s_unsaid = 0;
}

//Get a bounding box around our visible universe.  Bounded by terrain and the sky
//so much tighter fitting volume than what's actually visible.  This will cull
//particles falling under the ground.
void W3DVolumetricShadowManager::setVisibleGround( void )
{
	AABoxClass bbox;
	TheTerrainRenderObject->getMaximumVisibleBox(*shadowCameraFrustum, &bbox, TRUE);

	bcX = bbox.Center.X;
	bcY = bbox.Center.Y;
	bcZ = bbox.Center.Z;
	beX = bbox.Extent.X;
	beY = bbox.Extent.Y;
	beZ = bbox.Extent.Z;
}

/** (G233) The processor's half of the volumes: every caster's plan, the commits in the list's order, the dynamic volumes' rebuilds,
	* and with them the lists of what is to be drawn.  Touches nothing of the card's but for the volumes kept in its buffers, which it
	* leaves to the main thread when it runs beside it (s_besideDrawing). */
void W3DVolumetricShadowManager::prepareVolumes( void )
{
	W3DVolumetricShadow *shadow;
	Int64 volumesAt = 0;		// (G210)
	m_dynamicShadowVolumesToRender=NULL;	//clear list of pending dynamic shadows
	s_lateVolumes.clear();
	s_lateShadows.clear();
	// (Multi-Core 17) every decision here in the list's order; the dynamic volumes' rebuilds
	// then all at once on the helpers, before anything below reads a volume
	memset(s_volumeTicks, 0, sizeof(s_volumeTicks));		// (G210) logging only, to the end of the pass
	s_groundPaddings.store(0, std::memory_order_relaxed);
	s_groundPaddingTicks.store(0, std::memory_order_relaxed);
	s_atOnceCount = s_atOncePolys = 0;
	s_atOnceTicks = s_atOnceLongest = 0;
	s_atOnceName[ 0 ] = 0;
	volumesAt = Clock_Ticks();
	W3DVolumetricShadow::beginDeferredRebuilds();
	extern Bool TheParallelShadowPlans;
	if (TheParallelShadowPlans)
	{
		// (Multi-Core 27) the shadows' first halves on the helpers, then their commits here, in order
		s_planShadows.clear();
		s_planFirst.clear();
		s_planHere.clear();
		UnsignedInt plans = 0;
		// (G144) looked at by the helpers, then put down here in the list's order: the newest first
		const Int slots = (Int)m_shadowSlots.size();
		if ((Int)s_slotLooks.size() < slots)
			s_slotLooks.resize(slots + slots / 4 + 64);
		enum { SLOTS_A_CLAIM = 64, SLOTS_TO_FORK = 256 };
		if (slots >= SLOTS_TO_FORK)
			JobSystem::parallel_for(slots, SLOTS_A_CLAIM, lookAtSlotJob, this);
		else
			for (Int slot = 0; slot < slots; ++slot)
				lookAtSlotJob(slot, this);
		for (Int slot = slots - 1; slot >= 0; --slot)
		{
			const UnsignedShort look = s_slotLooks[ slot ];
			if (look == 0)
				continue;
			if (look == SLOT_LATE)
			{	// (G233)
				s_lateShadows.push_back(m_shadowSlots[ slot ]);
				continue;
			}
			s_planShadows.push_back(m_shadowSlots[ slot ]);
			s_planFirst.push_back(plans);
			s_planHere.push_back((look & SLOT_PLANNED_HERE) ? 1 : 0);
			plans += (UnsignedInt)((look & SLOT_PLANS_MASK) - 1);
		}
		volumesLap(volumesAt, VT_LOOKS);
		const Int shadows = (Int)s_planShadows.size();
		if (s_meshPlans.size() < plans + 1)
		{
			s_meshPlans.resize(plans + 1);
			s_meshActions.resize(plans + 1);
		}
		if ((Int)s_planUpdates.size() < shadows)
		{
			s_planUpdates.resize(shadows);
			s_planParentVis.resize(shadows);
		}
		for (Int index = 0; index < shadows; ++index)
		{
			if (s_planHere[ index ])
				W3DVolumetricShadow::planShadow(index);
		}
		enum { SHADOW_PLANS_A_CLAIM = 8 };
		JobSystem::parallel_for(shadows, SHADOW_PLANS_A_CLAIM, W3DVolumetricShadow::planJob, NULL);
		volumesLap(volumesAt, VT_PLANS);
		for (Int index = 0; index < shadows; ++index)
		{
			if (s_planUpdates[ index ])
				s_planShadows[ index ]->commitUpdate(s_meshPlans.data() + s_planFirst[ index ],
					s_meshActions.data() + s_planFirst[ index ], s_planParentVis[ index ] != 0);
		}
	}
	else
	{
		for( shadow = m_shadowList; shadow; shadow = shadow->m_next )
		{
			if (shadow->m_isEnabled && !shadow->m_isInvisibleEnabled)
				shadow->Update();
		}
	}
	volumesLap(volumesAt, VT_COMMITS);
	W3DVolumetricShadow::runDeferredRebuilds();
	volumesLap(volumesAt, VT_REBUILDS);
}

void W3DVolumetricShadowManager::prepareVolumesTask( void *manager )
{
	((W3DVolumetricShadowManager *)manager)->prepareVolumes();
}

/* (G284) Where the blocks are written: the card's own room for them, opened as the shadows are begun, or s_sun.Blocks, which the main
	 thread copies there.  It was a megabyte and a half a picture late in a big match, a ninth of a millisecond.  The card's memory is
	 written and never read. */
static Real *s_sunRows = NULL;
static Real *s_sunRowsOpen = NULL;			///< the card's, while it is open
static UnsignedInt s_sunRoom = 0;
static UnsignedInt s_sunBlocksBefore = 0;		///< the last picture's
static UnsignedInt s_sunBlocksLate = 0;			///< (G398) and what those looked at late took of it
enum { SUN_BLOCKS_KEPT_FOR_THE_LATE = 1024 };
static inline UnsignedInt sunBlocksForTheLate( void ) { return max( (UnsignedInt)SUN_BLOCKS_KEPT_FOR_THE_LATE, s_sunBlocksLate + s_sunBlocksLate / 8 ); }

static void closeSunRows( void )
{
	if (s_sunRowsOpen)
		Direct3D11_Close_Sun_Blocks();
	s_sunRowsOpen = NULL;
}

static UnsignedInt s_begunShadowsTask = 0;		///< (G280) while m_begun

void W3DVolumetricShadowManager::beginShadows( CameraClass &camera, UnsignedInt poses )
{
	static Int s_wanted = -1;
	if (s_wanted < 0)
	{	// test runs: "69:0" the volumes where they always were, "69:1" begun early but on the main thread itself
		extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
		std::vector< UnsignedInt > values;
		s_wanted = GameLogic_autoTestCode( 69, &values ) && !values.empty() ? (Int)values.back() : 2;
	}
	extern Bool TheParallelShadowPlans;
	if (s_wanted == 0 || !SideJobs::isReady() || !TheParallelShadowPlans || !m_shadowList || !TheGlobalData->m_useShadowVolumes
			|| TheTerrainRenderObject == NULL || DX8Wrapper::_Get_D3D_Device() == NULL
			|| (TheGlobalData->m_shadowMapOnly && SunShadow::OwnsSceneShadows(DX8Wrapper::_Get_D3D_Device())))
		return;
	dropBegunShadows();
	shadowCameraFrustum = &camera.Get_Frustum();
	m_begunFromSun = shadowsFromTheSun() && aimSunPicture( camera );		// (G234)
	if (!m_begunFromSun)
		setVisibleGround();
	m_begun = TRUE;
	m_begunPicture = WW3D::Get_Frame_Count();
	s_besideDrawing = !m_begunFromSun;
	if (m_begunFromSun && (TheDrawingAsBefore & DRAWING_AS_BEFORE_SOONER) == 0)
		s_sunRowsOpen = Direct3D11_Open_Sun_Blocks( s_sunBlocksBefore + s_sunBlocksBefore / 8 + sunBlocksForTheLate(), s_sunRoom );		// (G284)
	/* (G312) On the third hand, behind the decals and the pools: they need the models' poses, which are the second hand's first task, but
		 nothing of its second, the plan of the walk, which is what the picture waits for. */
	s_begunShadowsTask = SideJobs::start(m_begunFromSun ? prepareSunCastersTask : prepareVolumesTask, this,
		(TheDrawingAsBefore & DRAWING_AS_BEFORE_HANDS) != 0 ? SideJobs::SECOND_HAND : SideJobs::THIRD_HAND, "shadows", poses);
	if (s_wanted == 1)
		SideJobs::waitFor( s_begunShadowsTask );
}

void W3DVolumetricShadowManager::finishBegunVolumes( void )
{
	const Int64 started = Clock_Ticks();
	s_besideDrawing = FALSE;
	for (size_t index = 0; index < s_lateVolumes.size(); ++index)
	{
		const LateShadowVolume &volume = s_lateVolumes[ index ];
		volume.Shadow->rebuildAtOnce(volume.MeshIndex, volume.LightIndex, volume.Mesh, volume.Skin, volume.LightPosObject, volume.ExtrudeDistance);
		Geometry *made = volume.Shadow->m_shadowVolume[ volume.LightIndex ][ volume.MeshIndex ];
		if (made && made->getVisibleState() == Geometry::STATE_VISIBLE)
			volume.Shadow->listVolume(volume.LightIndex, volume.MeshIndex);
	}
	for (size_t index = 0; index < s_lateShadows.size(); ++index)
		s_lateShadows[ index ]->Update();
	s_volumeTicks[ VT_COMMITS ] += Clock_Ticks() - started;
#ifdef DEBUG_LOGGING
	// how much of it waits for the main thread, and how long the main thread waits for the rest: a line a minute
	static UnsignedInt s_pictures = 0, s_lateV = 0, s_lateS = 0, s_told = 0;
	++s_pictures;
	s_lateV += (UnsignedInt)s_lateVolumes.size();
	s_lateS += (UnsignedInt)s_lateShadows.size();
	const UnsignedInt now = Clock_Milliseconds();
	if (now - s_told > 15000)
	{
		UnsignedInt tasks = 0, waited = 0;
		SideJobs::takeCounts(tasks, waited);
		if (s_told != 0 && s_pictures > 0)
			DEBUG_LOG(( "SHADOWS BESIDE THE DRAWING: %u pictures, the main thread waited %.3f ms a picture for them; left for it %.2f volumes and %.2f whole shadows a picture\n",
				s_pictures, (Real)waited / 1000.0f / (Real)s_pictures, (Real)s_lateV / (Real)s_pictures, (Real)s_lateS / (Real)s_pictures ));
		s_told = now;
		s_pictures = s_lateV = s_lateS = 0;
	}
#endif
}

void W3DVolumetricShadowManager::dropBegunShadows( void )
{
	if (!m_begun)
		return;
	SideJobs::waitFor( s_begunShadowsTask );
	m_begun = FALSE;
	s_besideDrawing = FALSE;
	closeSunRows();		// (G284)
	if (m_begunFromSun)
	{	// (G234) it left nothing behind but lists of its own, made anew by the next preparation
		m_begunFromSun = FALSE;
		return;
	}
	/* What it made stands, a volume left for the main thread apart: that one is asked for again, its history forgotten.  The lists
		 of what to draw are the next preparation's. */
	for (size_t index = 0; index < s_lateVolumes.size(); ++index)
	{
		const LateShadowVolume &volume = s_lateVolumes[ index ];
		Vector3 nowhere(0,0,0);
		volume.Shadow->setLightPosHistory(volume.LightIndex, volume.MeshIndex, nowhere);
	}
	s_lateVolumes.clear();
	s_lateShadows.clear();
	m_dynamicShadowVolumesToRender = NULL;
	for (W3DBufferManager::W3DVertexBuffer *vb=TheW3DBufferManager->getNextVertexBuffer(NULL,W3DBufferManager::VBM_FVF_XYZ); vb != NULL;
			 vb=TheW3DBufferManager->getNextVertexBuffer(vb,W3DBufferManager::VBM_FVF_XYZ))
		vb->m_renderTaskList=NULL;
}

/* (G234, 2026-12-22) The shadows from the sun's picture.

	 A shadow volume is the shape of a thing drawn out along the light to the ground, and the picture's samples count how many of its
	 faces lie in front of them: every one of a battle's thousands of volumes is worked out anew whenever its unit turns and filled
	 twice over, and at eight samples a pixel that was a third to a half of all the card did.  Here the sun takes a picture of what
	 casts a shadow instead (Direct3D11_Draw_Sun_Map), and the finished picture is asked once a pixel whether something stands between
	 what it shows and the sun (Direct3D11_Shade_From_Sun_Map).

	 It is made to look as the volumes did.  The same meshes cast (the ones W3DShadowGeometry kept), by their shape alone; the faces
	 turned to the sun make the shadow, so a wall turned away from it is as dark as it was; and what is dark is multiplied by the map's
	 own shadow colour, once.

	 Its edges are as sharp as the screen's.  The sun's picture is not laid out over the ground in even squares, which gives the ground
	 at the camera's feet too few and the ground far off too many: it is laid out as the camera sees the ground.  A point goes down the
	 sun's ray to the level of the ground in view, and from there to where the camera would see it; two texels of the sun's picture
	 stand for every pixel of the screen, near and far.  On one ray of the sun the higher point is the nearer to it, so a point's depth
	 is its height, measured down from above the highest that can be in view: exact everywhere, and nothing at all across a flat roof.

	 (G236) EA holds most vehicles to a sun of 45 degrees at the least (ShadowSizeX), or a low sun would throw a tank's shadow three
	 tanks long; so does the volume's builder (m_shadowLengthScale).  Such things stand in a second picture, from a sun raised on the
	 same bearing, and a pixel is dark that either picture has in shadow: the ground under a tank, and the tank's own far side, come
	 out as the volumes have them.  The few held to another height (a train, a drone, an aircraft) lean in the nearer of the two
	 pictures, over the ground under them, until their shadow on it falls where that height puts it. */
#define SUN_PICTURE_TEXELS_A_PIXEL 2.0
#define SUN_PICTURE_CASTER_PAD 30.0f				///< SHADOW_MAP_CASTER_PAD: what a deployed state swings out of its bounds
#define SUN_PICTURE_LOWEST_SUN 0.05f				///< the sine of its height: a sun on the horizon is the volumes'
#define SUN_PICTURE_RAISED_SUN 1.0f					///< the tangent of the raised sun's height, EA's 45 degrees
#define SUN_PICTURE_LEAST_RECEIVERS 40.0f		///< how high above the ground a shadow is looked for at the least, and at the most;
#define SUN_PICTURE_MOST_RECEIVERS 400.0f		///< between the two the highest thing that stands near the view says it
#define SUN_PICTURE_FLOOR_UNDER 30.0f				///< (G334) so far under its own ground and half its height falls the shadow of what stands, and no further
#define SUN_NO_FLOOR -1.0e9f
#define SUN_PICTURE_ABOVE 250.0							///< how far above that heights are told apart; what flies higher casts from there
#define SUN_PICTURE_BELOW 30.0
#define SUN_PICTURE_FURTHEST 14000.0				///< units along an edge of the view that never comes down to the ground

struct SunRun
{
	W3DShadowGeometry *Geometry;
	W3DVolumetricShadow *Shadow;		///< one that stands in this picture, for its model's bone links
	UnsignedInt First;
	UnsignedInt Count;
	UnsignedInt Filled;
};

/** One of the two suns, and its picture. */
struct SunAim
{
	Vector3 ToSun;
	Real Tangent;								///< of its height
	Real SunFromWorld[ 16 ];		///< a point times these four rows is its place in the picture
	Real UnitOfHeight;					///< a unit of height as depth there, times the last of the four
	UnsignedInt Width, Height;
	Real PixelsLost;						///< (log) the share of it that shows nothing in view
	Bool Used;
	std::vector<SunRun> Runs;
};

/** What a slot's shadow is to this picture (W3DVolumetricShadowManager::lookAtSunCaster). */
struct SunLook
{
	UnsignedByte Seen;
	UnsignedByte Aim;						///< whose picture it stands in
	UnsignedByte Flies;					///< in the air, or on a deck or a bridge
	Real Lean;									///< how far it leans in it, units along the light for one of height
	Real Base;									///< from this height up
	Real Top;										///< how high above the ground it stands, nought for what flies
	Real Floor;									///< (G334) no deeper than that goes its shadow, or SUN_NO_FLOOR
};
enum { SUN_LOOK_NOTHING = 0, SUN_LOOK_SEEN = 1, SUN_LOOK_LATE = 2 };		///< late: the main thread has to say

struct SunCaster
{
	W3DVolumetricShadow *Shadow;
	UnsignedInt FirstBlock;
	Int Aim;
	Real Lean, Base, Floor;
};

/** What the suns see this picture, and everything the preparation leaves for the drawing. */
struct SunPicture
{
	FrustumClass View;				///< the camera's: whose shadows reach it
	Vector3 From, Right, Up, Ahead;
	double Wide, High;				///< how far it sees to the side and up, a unit ahead
	Real LowestGround;
	Real AlongX, AlongY;			///< the way the light goes over the ground
	SunAim Aims[ DX11_SUN_AIMS ];
	Bool Fits;								///< the view is one the pictures can be laid out for; else the volumes do it
	UnsignedInt MapWidth, MapHeight;
	Real Receivers;						///< (log)
	Real Top, FloorStep;			///< (G334) the height the pictures' depths begin at, and the step a caster's Floor is given to the card in
	UnsignedInt Number;
	std::vector<SunLook> Looks;
	std::vector<SunCaster> Casters;
	std::vector<W3DVolumetricShadow *> Late;		///< the main thread's: their models may be written by whoever asks where they are
	UnsignedInt BlockCount;
	std::vector<Real> Blocks;								///< twelve numbers each: three rows
	std::vector<UnsignedInt> Places;				///< the casters' first blocks, run after run
	std::vector<DX11SunShapeRun> Draws;
};
static SunPicture s_sun;

/* (G331) The darkening asked every pixel of the view what stands between it and the sun, and over most of the ground nothing can: with
	 the picture drawn at twice the screen's size that was 1.3 of the card's 7 milliseconds.  So the view is laid out in squares, and each
	 caster notes those its shadow can reach: its box slid down the light until the last of it has come down to the ground, as the camera
	 sees it at both ends and all that lies between.  The rest of the view is left as it is, and a caster that reaches none is none. */
enum { SUN_SQUARE_PIXELS = 32, SUN_GROUND_CELL = 4 };
struct SunGround { Real Low, High; };			///< of so many cells by so many
struct SunSquares
{
	Bool Wanted;
	Int Columns, Rows;
	UnsignedInt Width, Height;							///< the view's, in the window's pixels
	Real ToX[ 4 ], ToY[ 4 ], ToDeep[ 4 ];		///< a point's place in squares across and down, times how deep it lies in the view; and that
	std::vector<UnsignedByte> Marks;
	const WorldHeightMap *Of;								///< the map whose ground `Ground` holds
	Int Across, Down, Next, Border;
	std::vector<SunGround> Ground;
	std::unique_ptr<std::atomic<UnsignedInt64>[]> Standing;		///< how high what stands in a cell reaches: the picture's number, and the height below it
	Real LeastStanding;											///< what may stand anywhere without a shadow of its own: a tree, where there are any
	std::atomic<Int> OutOfView;							///< (log) casters that reach nothing of the view after all
	std::vector<Int> FlierSlots;						///< whose place in the view is asked when all that stands is noted
	std::atomic<Int> Fliers;
};
static SunSquares s_squares;
static const Real SUN_SQUARE_PAD = 10.0f / SUN_SQUARE_PIXELS;		///< for the looks beside a pixel and what a model's animation puts out of its box

static void layOutSunSquares( CameraClass &camera )
{
	SunSquares &q = s_squares;
	q.Wanted = FALSE;
	if ((TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_SQUARES) != 0)
		return;
	Vector2 lo, hi;
	camera.Get_Viewport( lo, hi );
	q.Width = (UnsignedInt)((hi.X - lo.X) * TheDisplay->getWidth() + 0.5f);
	q.Height = (UnsignedInt)((hi.Y - lo.Y) * TheDisplay->getHeight() + 0.5f);
	if (q.Width < 64 || q.Height < 64 || q.Width > 16384 || q.Height > 16384)
		return;
	// a camera that sees as far to the one side as to the other
	for (Int corner = 0; corner < 4; ++corner)
	{
		const Vector3 edge = s_sun.View.Corners[ corner + 4 ] - s_sun.From;
		const double deep = Vector3::Dot_Product( edge, s_sun.Ahead );
		if (fabs( fabs( (double)Vector3::Dot_Product( edge, s_sun.Right ) ) / deep - s_sun.Wide ) > 0.0005 * s_sun.Wide
				|| fabs( fabs( (double)Vector3::Dot_Product( edge, s_sun.Up ) ) / deep - s_sun.High ) > 0.0005 * s_sun.High)
			return;
	}
	q.Columns = (Int)(q.Width + SUN_SQUARE_PIXELS - 1) / SUN_SQUARE_PIXELS;
	q.Rows = (Int)(q.Height + SUN_SQUARE_PIXELS - 1) / SUN_SQUARE_PIXELS;
	const double halfWide = 0.5 * q.Width / SUN_SQUARE_PIXELS, halfHigh = 0.5 * q.Height / SUN_SQUARE_PIXELS;
	const Vector3 across = s_sun.Ahead * (Real)halfWide + s_sun.Right * (Real)(halfWide / s_sun.Wide);
	const Vector3 down = s_sun.Ahead * (Real)halfHigh - s_sun.Up * (Real)(halfHigh / s_sun.High);
	const Vector3 *rows[ 3 ] = { &across, &down, &s_sun.Ahead };
	Real *to[ 3 ] = { q.ToX, q.ToY, q.ToDeep };
	for (Int way = 0; way < 3; ++way)
	{
		to[ way ][ 0 ] = rows[ way ]->X;
		to[ way ][ 1 ] = rows[ way ]->Y;
		to[ way ][ 2 ] = rows[ way ]->Z;
		to[ way ][ 3 ] = -Vector3::Dot_Product( *rows[ way ], s_sun.From );
	}
	q.Marks.assign( (size_t)q.Columns * q.Rows, 0 );
	q.Wanted = TRUE;
}

/** The lowest and the highest ground of every so many cells: all of a new map at once, and then a part of it a picture, for what is built
	* levels some. */
static void lookForLowGround( void )
{
	SunSquares &q = s_squares;
	if (!q.Wanted)
		return;
	WorldHeightMap *map = TheTerrainRenderObject->getMap();
	const HeightSampleType *heights = map ? map->getDataPtr() : NULL;
	if (heights == NULL || map->getXExtent() < 2 || map->getYExtent() < 2)
	{
		q.Of = NULL;
		q.Wanted = FALSE;
		return;
	}
	const Int wide = map->getXExtent(), high = map->getYExtent();
	const Int across = (wide + SUN_GROUND_CELL - 1) / SUN_GROUND_CELL, down = (high + SUN_GROUND_CELL - 1) / SUN_GROUND_CELL;
	Int rows = max( 1, down / 64 );
	q.Border = map->getBorderSizeInline();
	q.LeastStanding = TheTerrainRenderObject->hasTrees() ? 60.0f : 20.0f;
	q.OutOfView.store( 0, std::memory_order_relaxed );
	if (q.Of != map || q.Across != across || q.Down != down)
	{
		q.Of = map;
		q.Across = across;
		q.Down = down;
		q.Next = 0;
		q.Ground.resize( (size_t)across * down );
		q.Standing.reset( new std::atomic<UnsignedInt64>[ (size_t)across * down ]() );
		rows = down;
	}
	for (Int r = 0; r < rows; ++r)
	{
		const Int row = q.Next;
		q.Next = (row + 1) % down;
		const Int lastY = min( (row + 1) * SUN_GROUND_CELL, high - 1 );
		for (Int cell = 0; cell < across; ++cell)
		{
			const Int lastX = min( (cell + 1) * SUN_GROUND_CELL, wide - 1 );
			HeightSampleType least = heights[ (size_t)lastY * wide + lastX ], most = least;
			for (Int y = row * SUN_GROUND_CELL; y <= lastY; ++y)
				for (Int x = cell * SUN_GROUND_CELL; x <= lastX; ++x)
				{
					const HeightSampleType one = heights[ (size_t)y * wide + x ];
					least = min( least, one );
					most = max( most, one );
				}
			SunGround &ground = q.Ground[ (size_t)row * across + cell ];
			ground.Low = least * MAP_HEIGHT_SCALE;
			ground.High = most * MAP_HEIGHT_SCALE;
		}
	}
}

struct SunCells { Int X0, X1, Y0, Y1; };
static inline SunCells cellsUnder( Real loX, Real loY, Real hiX, Real hiY )
{
	const SunSquares &q = s_squares;
	const SunCells cells = {
		max( 0, min( q.Across - 1, (REAL_TO_INT_FLOOR( loX / MAP_XY_FACTOR ) + q.Border) / SUN_GROUND_CELL ) ),
		max( 0, min( q.Across - 1, (REAL_TO_INT_FLOOR( hiX / MAP_XY_FACTOR ) + q.Border) / SUN_GROUND_CELL ) ),
		max( 0, min( q.Down - 1, (REAL_TO_INT_FLOOR( loY / MAP_XY_FACTOR ) + q.Border) / SUN_GROUND_CELL ) ),
		max( 0, min( q.Down - 1, (REAL_TO_INT_FLOOR( hiY / MAP_XY_FACTOR ) + q.Border) / SUN_GROUND_CELL ) ) };
	return cells;
}

/** What stands somewhere takes the shadows of what flies, up to its top. */
static void noteWhatStands( const AABoxClass &box )
{
	SunSquares &q = s_squares;
	const SunCells cells = cellsUnder( box.Center.X - box.Extent.X, box.Center.Y - box.Extent.Y, box.Center.X + box.Extent.X, box.Center.Y + box.Extent.Y );
	const UnsignedInt64 mine = ((UnsignedInt64)s_sun.Number << 32) | (UnsignedInt)max( 0.0f, (box.Center.Z + box.Extent.Z + 4096.0f) * 16.0f );
	for (Int y = cells.Y0; y <= cells.Y1; ++y)
		for (Int x = cells.X0; x <= cells.X1; ++x)
		{
			std::atomic<UnsignedInt64> &held = q.Standing[ (size_t)y * q.Across + x ];
			UnsignedInt64 was = held.load( std::memory_order_relaxed );
			while (was < mine && !held.compare_exchange_weak( was, mine, std::memory_order_relaxed ))
				;
		}
}

static inline Real leastOfFour( __m128 four )
{
	four = _mm_min_ps( four, _mm_movehl_ps( four, four ) );
	return _mm_cvtss_f32( _mm_min_ss( four, _mm_shuffle_ps( four, four, 1 ) ) );
}

static inline Real mostOfFour( __m128 four )
{
	four = _mm_max_ps( four, _mm_movehl_ps( four, four ) );
	return _mm_cvtss_f32( _mm_max_ss( four, _mm_shuffle_ps( four, four, 1 ) ) );
}

/** A box, `lean` further along the light's way over the ground for each unit it is higher than `base`. */
struct SunBox { Vector3 Lo, Hi; Real LeanX, LeanY, Base; };

/** Marks the squares of the view where a box is seen, or anything between it and itself further down the light: its lower and its upper side,
	* each at first and at last so far down.  FALSE: none of them.  On any thread: a mark is only ever set. */
static Bool markSlidBox( const SunBox &box, Real alongX, Real alongY, const Real drops[ 4 ] )
{
	SunSquares &q = s_squares;
	/* Its corners as the camera sees them, four at a time: the same four of a side at the four heights, for a height moves a corner by its
		 lean and by its way down the light alone. */
	const __m128 sidesX = _mm_setr_ps( box.Lo.X, box.Hi.X, box.Lo.X, box.Hi.X ), sidesY = _mm_setr_ps( box.Lo.Y, box.Lo.Y, box.Hi.Y, box.Hi.Y );
	const Real plane = MAP_XY_FACTOR * 0.98f;			// the camera's nearest
	const __m128 nearest = _mm_set1_ps( plane );
	__m128 cornersX[ 4 ], cornersY[ 4 ], cornersDeep[ 4 ];
	Int behind = 0;
	for (Int at = 0; at < 4; ++at)
	{
		const Real height = (at & 1) ? box.Hi.Z : box.Lo.Z, drop = drops[ at ];
		const Real moveX = box.LeanX * (height - box.Base) + alongX * drop, moveY = box.LeanY * (height - box.Base) + alongY * drop, z = height - drop;
		cornersX[ at ] = _mm_add_ps( _mm_add_ps( _mm_mul_ps( sidesX, _mm_set1_ps( q.ToX[ 0 ] ) ), _mm_mul_ps( sidesY, _mm_set1_ps( q.ToX[ 1 ] ) ) ),
			_mm_set1_ps( q.ToX[ 0 ] * moveX + q.ToX[ 1 ] * moveY + q.ToX[ 2 ] * z + q.ToX[ 3 ] ) );
		cornersY[ at ] = _mm_add_ps( _mm_add_ps( _mm_mul_ps( sidesX, _mm_set1_ps( q.ToY[ 0 ] ) ), _mm_mul_ps( sidesY, _mm_set1_ps( q.ToY[ 1 ] ) ) ),
			_mm_set1_ps( q.ToY[ 0 ] * moveX + q.ToY[ 1 ] * moveY + q.ToY[ 2 ] * z + q.ToY[ 3 ] ) );
		cornersDeep[ at ] = _mm_add_ps( _mm_add_ps( _mm_mul_ps( sidesX, _mm_set1_ps( q.ToDeep[ 0 ] ) ), _mm_mul_ps( sidesY, _mm_set1_ps( q.ToDeep[ 1 ] ) ) ),
			_mm_set1_ps( q.ToDeep[ 0 ] * moveX + q.ToDeep[ 1 ] * moveY + q.ToDeep[ 2 ] * z + q.ToDeep[ 3 ] ) );
		behind |= _mm_movemask_ps( _mm_cmplt_ps( cornersDeep[ at ], nearest ) ) << (at * 4);
	}
	if (behind == 0xffff)
		return FALSE;
	// sixteen spots; or those before the camera's nearest plane, and where the lines from them to the others cross it
	__m128 spotsX[ 20 ], spotsY[ 20 ];
	Int fours = 4;
	if (behind == 0)
	{
		for (Int at = 0; at < 4; ++at)
		{
			const __m128 part = _mm_div_ps( _mm_set1_ps( 1.0f ), cornersDeep[ at ] );
			spotsX[ at ] = _mm_mul_ps( cornersX[ at ], part );
			spotsY[ at ] = _mm_mul_ps( cornersY[ at ], part );
		}
	}
	else
	{
		const Real *x = (const Real *)cornersX, *y = (const Real *)cornersY, *deep = (const Real *)cornersDeep;
		Real *toX = (Real *)spotsX, *toY = (Real *)spotsY;
		Int count = 0;
		for (Int before = 0; before < 16; ++before)
		{
			if ((behind >> before) & 1)
				continue;
			toX[ count ] = x[ before ] / deep[ before ];
			toY[ count++ ] = y[ before ] / deep[ before ];
			for (Int beyond = 0; beyond < 16; ++beyond)
			{
				if (((behind >> beyond) & 1) == 0)
					continue;
				const Real part = (deep[ before ] - plane) / (deep[ before ] - deep[ beyond ]);
				toX[ count ] = (x[ before ] + (x[ beyond ] - x[ before ]) * part) / plane;
				toY[ count++ ] = (y[ before ] + (y[ beyond ] - y[ before ]) * part) / plane;
			}
		}
		while ((count & 3) != 0)
		{
			toX[ count ] = toX[ 0 ];
			toY[ count++ ] = toY[ 0 ];
		}
		fours = count / 4;
	}

	/* What lies between them is held by the straight box round them and the two lines along the shadow's way that touch them. */
	const Real wayX = behind == 0 ? _mm_cvtss_f32( spotsX[ 3 ] ) - _mm_cvtss_f32( spotsX[ 1 ] ) : 0.0f;
	const Real wayY = behind == 0 ? _mm_cvtss_f32( spotsY[ 3 ] ) - _mm_cvtss_f32( spotsY[ 1 ] ) : 0.0f;
	const __m128 alongTheWayX = _mm_set1_ps( wayX ), alongTheWayY = _mm_set1_ps( wayY );
	__m128 leastX = spotsX[ 0 ], mostX = spotsX[ 0 ], leastY = spotsY[ 0 ], mostY = spotsY[ 0 ];
	__m128 leastSide = _mm_set1_ps( 1e30f ), mostSide = _mm_set1_ps( -1e30f );
	for (Int four = 0; four < fours; ++four)
	{
		const __m128 side = _mm_sub_ps( _mm_mul_ps( alongTheWayX, spotsY[ four ] ), _mm_mul_ps( alongTheWayY, spotsX[ four ] ) );
		leastX = _mm_min_ps( leastX, spotsX[ four ] );
		mostX = _mm_max_ps( mostX, spotsX[ four ] );
		leastY = _mm_min_ps( leastY, spotsY[ four ] );
		mostY = _mm_max_ps( mostY, spotsY[ four ] );
		leastSide = _mm_min_ps( leastSide, side );
		mostSide = _mm_max_ps( mostSide, side );
	}
	const Real minX = leastOfFour( leastX ) - SUN_SQUARE_PAD, maxX = mostOfFour( mostX ) + SUN_SQUARE_PAD;
	const Real minY = leastOfFour( leastY ) - SUN_SQUARE_PAD, maxY = mostOfFour( mostY ) + SUN_SQUARE_PAD;
	if (maxX < 0.0f || maxY < 0.0f || minX > q.Columns || minY > q.Rows)
		return FALSE;
	const Int firstRow = REAL_TO_INT_FLOOR( max( 0.0f, minY ) ), lastRow = min( q.Rows - 1, REAL_TO_INT_FLOOR( min( maxY, 1e6f ) ) );
	const Real mostLeft = max( 0.0f, minX ), mostRight = min( maxX, (Real)q.Columns );
	volatile UnsignedByte *marks = &q.Marks[ 0 ];
	const Bool slanted = fabs( wayY ) > 0.25f && maxX - minX > 2.0f;
	/* wayX * y - wayY * x lies between the two sides: at a height y, x lies between (wayX * y - side) / wayY of the one and of the other. */
	const Real slope = slanted ? wayX / wayY : 0.0f;
	const Real wide = SUN_SQUARE_PAD * (1.0f + (Real)fabs( slope ));
	const Real sideA = slanted ? -leastOfFour( leastSide ) / wayY : 0.0f, sideB = slanted ? -mostOfFour( mostSide ) / wayY : 0.0f;
	const Real left = min( sideA, sideB ) - wide + min( slope, 0.0f ), right = max( sideA, sideB ) + wide + max( slope, 0.0f );
	Bool any = FALSE;
	for (Int row = firstRow; row <= lastRow; ++row)
	{
		Real from = mostLeft, to = mostRight;
		if (slanted)
		{
			from = max( from, slope * row + left );
			to = min( to, slope * row + right );
		}
		if (from > to)
			continue;
		const Int first = (Int)from, last = min( q.Columns - 1, (Int)to );
		any |= first <= last;
		for (Int column = first; column <= last; ++column)
			marks[ (size_t)row * q.Columns + column ] = 1;
	}
	return any;
}

/** Marks where the light that passes a caster meets the ground or what stands on it: followed over the ground a cell at a time, as deep as the
	* caster's shadow goes.  It does not end where the light goes into a hill: the ground casts no shadow, and what lies behind gets it again.
	* FALSE: nowhere in view. */
static Bool followTheLight( const SunBox &slid, Real alongX, Real alongY, Bool flies, Real floorHeight )
{
	const SunSquares &q = s_squares;
	const Vector3 &lo = slid.Lo, &hi = slid.Hi;
	const Real lowX = slid.LeanX * (lo.Z - slid.Base), highX = slid.LeanX * (hi.Z - slid.Base), lowY = slid.LeanY * (lo.Z - slid.Base), highY = slid.LeanY * (hi.Z - slid.Base);
	const Real loX = lo.X + min( lowX, highX ), hiX = hi.X + max( lowX, highX ), loY = lo.Y + min( lowY, highY ), hiY = hi.Y + max( lowY, highY );
	const Real down = SUN_GROUND_CELL * MAP_XY_FACTOR / max( (Real)max( fabs( alongX ), fabs( alongY ) ), 0.05f );		// so much height takes the light a cell on
	const Real deepest = max( floorHeight, s_sun.LowestGround ) - 1.0f;
	Bool any = FALSE;
	Real begin = -1.0f, low = 0.0f, gone = 0.0f;
	for (Int step = 0; ; ++step, gone += down)
	{
		const Real then = gone + down;
		const Bool over = hi.Z - gone < deepest || step > 512;
		Bool meets = FALSE;
		Real least = 1e9f, most = -1e9f;
		if (!over)
		{
			const SunCells cells = cellsUnder( loX + min( alongX * gone, alongX * then ), loY + min( alongY * gone, alongY * then ),
				hiX + max( alongX * gone, alongX * then ), hiY + max( alongY * gone, alongY * then ) );
			for (Int y = cells.Y0; y <= cells.Y1; ++y)
				for (Int x = cells.X0; x <= cells.X1; ++x)
				{
					const SunGround &ground = q.Ground[ (size_t)y * q.Across + x ];
					least = min( least, ground.Low );
					most = max( most, ground.High );
					if (flies)
					{
						const UnsignedInt64 held = q.Standing[ (size_t)y * q.Across + x ].load( std::memory_order_relaxed );
						if ((UnsignedInt)(held >> 32) == s_sun.Number)
							most = max( most, (Real)(UnsignedInt)held / 16.0f - 4096.0f - q.LeastStanding );
					}
				}
			most += q.LeastStanding;
			meets = (hi.Z - gone >= least && lo.Z - then <= most) || (step == 0 && !flies);		// what stands is in its own light
		}
		if (meets)
		{
			if (begin < 0.0f)
			{
				begin = flies ? max( gone, lo.Z - most ) : gone;
				low = least;
			}
			low = min( low, least );
		}
		else if (begin >= 0.0f)
		{
			const Real bottom = max( low - 1.0f, deepest ), end = min( gone, hi.Z - bottom );
			const Real drops[ 4 ] = { begin, begin, max( begin, end < hi.Z - bottom ? end : lo.Z - bottom ), max( begin, end ) };
			any |= markSlidBox( slid, alongX, alongY, drops );
			begin = -1.0f;
		}
		if (over)
			return any;
	}
}

static Bool markSunPart( RenderObjClass *caster, const SunLook &look, const SphereClass &sphere, Bool late );

/** Marks what of the view a caster's shadow can reach.  FALSE: nothing, and it can be left out.  On any thread; but what flies only when all that
	* stands has been noted. */
static Bool markSunSquares( RenderObjClass *caster, const SunLook &look, const SphereClass &sphere, Bool late )
{
	if (!s_squares.Wanted)
		return TRUE;
	const Int parts = late && W3DModelDraw::isPosedCullModel( caster ) ? caster->Get_Num_Sub_Objects() : 0;
	if (parts > 0)
	{	// what flies its way in its bones: each part where it stands now, for one of them can be far from the others
		Bool any = FALSE;
		for (Int i = 0; i < parts; ++i)
		{
			RenderObjClass *part = caster->Get_Sub_Object( i );
			any |= markSunPart( part, look, part->Get_Bounding_Sphere(), TRUE );
			part->Release_Ref();
		}
		return any;
	}
	return markSunPart( caster, look, sphere, late );
}

static Bool markSunPart( RenderObjClass *caster, const SunLook &look, const SphereClass &sphere, Bool late )
{
	const SunAim &aim = s_sun.Aims[ look.Aim ];
	const Real alongX = -aim.ToSun.X / aim.ToSun.Z, alongY = -aim.ToSun.Y / aim.ToSun.Z;		// so far the light goes over the ground for one of height

	/* What turns on a model - a turret with its barrel, a rotor, a soldier's arms - goes round inside the model's sphere, not its box; what
		 is as big as a house stands still, and its sphere would be far too much of it. */
	SunBox slid;
	Vector3 &lo = slid.Lo, &hi = slid.Hi;
	const AABoxClass &box = caster->Get_Bounding_Box();
	if (late || sphere.Radius < 45.0f)
	{
		const Real reach = sphere.Radius * 1.1f + 2.0f;
		lo.Set( sphere.Center.X - reach, sphere.Center.Y - reach, sphere.Center.Z - reach );
		hi.Set( sphere.Center.X + reach, sphere.Center.Y + reach, sphere.Center.Z + reach );
		if (!late)
		{
			lo.Z = max( lo.Z, box.Center.Z - box.Extent.Z - 3.0f );
			hi.Z = min( hi.Z, box.Center.Z + box.Extent.Z + 4.0f );
		}
	}
	else
	{
		lo = box.Center - box.Extent - Vector3( 5.0f, 5.0f, 5.0f );
		hi = box.Center + box.Extent + Vector3( 5.0f, 5.0f, 5.0f );
	}
	// as it leans in the picture: the higher, the further along
	slid.LeanX = look.Lean * s_sun.AlongX;
	slid.LeanY = look.Lean * s_sun.AlongY;
	slid.Base = look.Base;
	Bool any = FALSE;
	if (look.Flies)
	{	// on itself
		const Real itself[ 4 ] = { 0.0f, 0.0f, 0.0f, hi.Z - lo.Z };
		any = markSlidBox( slid, alongX, alongY, itself );
	}
	any |= followTheLight( slid, alongX, alongY, look.Flies, look.Floor );
	return any;
}

/** Everything of the camera's and the sun's the preparation needs, while both stand still.  FALSE: the volumes do this picture. */
Bool W3DVolumetricShadowManager::aimSunPicture( CameraClass &camera )
{
	if (!Direct3D11_Present_Is_Enabled() || TheTerrainRenderObject == NULL || TheDisplay == NULL)
		return FALSE;
	Vector3 toSun = TheW3DShadowManager->getLightPosWorld( 0 );
	toSun.Normalize();
	if (toSun.Z < SUN_PICTURE_LOWEST_SUN)
		return FALSE;
	const Real flat = (Real)sqrt( toSun.X * toSun.X + toSun.Y * toSun.Y );
	s_sun.AlongX = flat > 0.0001f ? -toSun.X / flat : 0.0f;
	s_sun.AlongY = flat > 0.0001f ? -toSun.Y / flat : 0.0f;
	s_sun.Aims[ 0 ].ToSun = toSun;
	s_sun.Aims[ 0 ].Tangent = toSun.Z / max( flat, 0.0001f );
	s_sun.Aims[ 1 ].Tangent = max( s_sun.Aims[ 0 ].Tangent, SUN_PICTURE_RAISED_SUN );
	s_sun.Aims[ 1 ].ToSun.Set( -s_sun.AlongX, -s_sun.AlongY, s_sun.Aims[ 1 ].Tangent );
	s_sun.Aims[ 1 ].ToSun.Normalize();

	// the camera: where it stands, its three directions, and how wide it sees
	s_sun.View = camera.Get_Frustum();
	const Matrix3D &stand = camera.Get_Transform();
	s_sun.From = stand.Get_Translation();
	s_sun.Right = stand.Get_X_Vector();
	s_sun.Up = stand.Get_Y_Vector();
	s_sun.Ahead = -stand.Get_Z_Vector();
	s_sun.Wide = s_sun.High = 0.0;
	for (Int corner = 0; corner < 4; ++corner)
	{
		const Vector3 edge = s_sun.View.Corners[ corner + 4 ] - s_sun.From;
		const double deep = Vector3::Dot_Product( edge, s_sun.Ahead );
		if (deep <= 1.0)
			return FALSE;
		s_sun.Wide = max( s_sun.Wide, fabs( (double)Vector3::Dot_Product( edge, s_sun.Right ) ) / deep );
		s_sun.High = max( s_sun.High, fabs( (double)Vector3::Dot_Product( edge, s_sun.Up ) ) / deep );
	}
	if (s_sun.Wide < 0.001 || s_sun.High < 0.001)
		return FALSE;
	s_sun.LowestGround = TheTerrainRenderObject->getMinHeight();
	const double screenWide = max( 1, TheDisplay->getWidth() ), screenHigh = max( 1, TheDisplay->getHeight() );
	s_sun.MapWidth = (UnsignedInt)min( 16384.0, ceil( screenWide * SUN_PICTURE_TEXELS_A_PIXEL * 1.15 / 64.0 ) * 64.0 );
	s_sun.MapHeight = (UnsignedInt)min( 16384.0 / DX11_SUN_AIMS, ceil( screenHigh * SUN_PICTURE_TEXELS_A_PIXEL * 1.5 / 64.0 ) * 64.0 );
	++s_sun.Number;
	layOutSunSquares( camera );
	return TRUE;
}

/** Lays the pictures out for what they have to hold: the ground in view, and what stands on it up to so high. */
static Bool layOutSunPictures( Real receivers )
{
	/* A net of lines of sight is followed out over the screen, each from where it comes that near to the ground to where it meets it. */
	enum { NET_ACROSS = 11, NET_DOWN = 9, NET_LINES = NET_ACROSS * NET_DOWN };
	const Vector3 &from = s_sun.From, &right = s_sun.Right, &up = s_sun.Up, &ahead = s_sun.Ahead;
	const double wide = s_sun.Wide, high = s_sun.High;
	const double lowestOfAll = s_sun.LowestGround, highestOfAll = TheTerrainRenderObject->getMaxHeight();
	double lowest = 1e9, highest = -1e9, level = lowestOfAll;
	double points[ NET_LINES * 2 ][ 3 ], alongs[ NET_LINES * 2 ];
	for (Int line = 0; line < NET_LINES; ++line)
	{
		const Int column = line % NET_ACROSS, row = line / NET_ACROSS;
		const double u = ((double)column / (NET_ACROSS - 1) * 2.0 - 1.0) * wide, v = ((double)row / (NET_DOWN - 1) * 2.0 - 1.0) * high;
		const double dx = ahead.X + right.X * u + up.X * v, dy = ahead.Y + right.Y * u + up.Y * v, dz = ahead.Z + right.Z * u + up.Z * v;
		const double furthest = dz < -0.001 ? min( ((double)from.Z - lowestOfAll) / -dz, SUN_PICTURE_FURTHEST ) : SUN_PICTURE_FURTHEST;
		double along = dz < -0.001 ? max( ((double)from.Z - highestOfAll - receivers) / -dz, 0.0 ) : 0.0;
		double begin = -1.0, ground = lowestOfAll;
		for (Int step = 0; step < 200; ++step)
		{
			ground = TheTerrainRenderObject->getDrawHeight( (Real)(from.X + dx * along), (Real)(from.Y + dy * along) );
			const double above = from.Z + dz * along - ground;
			if (begin < 0.0 && above <= receivers)
				begin = along;
			if (above <= 0.0 || along >= furthest)
				break;
			along = min( along + max( 60.0, (above - receivers) * 0.8 ), furthest );
		}
		begin = begin < 0.0 ? along : max( begin, along * 0.35 );		// what stands right before the camera does not count
		for (Int end = 0; end < 2; ++end)
		{
			const double at = end == 0 ? begin : along;
			alongs[ line * 2 + end ] = at;
			points[ line * 2 + end ][ 0 ] = from.X + dx * at;
			points[ line * 2 + end ][ 1 ] = from.Y + dy * at;
			points[ line * 2 + end ][ 2 ] = from.Z + dz * at;
		}
		lowest = min( lowest, ground );
		highest = max( highest, ground );
		if (column == NET_ACROSS / 2 && row == NET_DOWN / 2)
			level = ground;
	}
	lowest -= SUN_PICTURE_BELOW;
	const double top = highest + receivers + SUN_PICTURE_ABOVE, range = top - lowest;
	s_sun.Top = (Real)top;
	s_sun.FloorStep = (Real)(range / 253.0);
	const double screenWide = max( 1, TheDisplay->getWidth() ), screenHigh = max( 1, TheDisplay->getHeight() );

	for (Int which = 0; which < DX11_SUN_AIMS; ++which)
	{
		SunAim &aim = s_sun.Aims[ which ];
		if (!aim.Used)
			continue;
		/* A point down the sun's ray to the level, then as the camera sees it there.  Each of the three is a sum of the point's own
			 co-ordinates and a number: across the view, up it, and into it. */
		const double leanX = (double)aim.ToSun.X / aim.ToSun.Z, leanY = (double)aim.ToSun.Y / aim.ToSun.Z;
		double sum[ 3 ][ 4 ];
		for (Int way = 0; way < 3; ++way)
		{
			const Vector3 &axis = way == 0 ? right : way == 1 ? up : ahead;
			const double share = way == 0 ? 1.0 / wide : way == 1 ? 1.0 / high : 1.0;
			const double nx = axis.X * share, ny = axis.Y * share, nz = axis.Z * share;
			const double lean = leanX * nx + leanY * ny;
			sum[ way ][ 0 ] = nx;
			sum[ way ][ 1 ] = ny;
			sum[ way ][ 2 ] = -lean;
			sum[ way ][ 3 ] = level * (lean + nz) - (from.X * nx + from.Y * ny + from.Z * nz);
		}
		double loX = 0.0, hiX = 0.0, loY = 0.0, hiY = 0.0, nearest = 0.0;
		Int held = 0;
		for (Int i = 0; i < NET_LINES * 2; ++i)
		{
			double at[ 3 ];
			for (Int way = 0; way < 3; ++way)
				at[ way ] = sum[ way ][ 0 ] * points[ i ][ 0 ] + sum[ way ][ 1 ] * points[ i ][ 1 ] + sum[ way ][ 2 ] * points[ i ][ 2 ] + sum[ way ][ 3 ];
			if (at[ 2 ] < 0.1 * alongs[ i ] || at[ 2 ] < 10.0)
				continue;			// its shadow would come from behind the camera
			const double x = at[ 0 ] / at[ 2 ], y = at[ 1 ] / at[ 2 ];
			loX = held == 0 ? x : min( loX, x );
			hiX = held == 0 ? x : max( hiX, x );
			loY = held == 0 ? y : min( loY, y );
			hiY = held == 0 ? y : max( hiY, y );
			nearest = held == 0 ? at[ 2 ] : min( nearest, at[ 2 ] );
			++held;
		}
		if (held < NET_LINES)
			return FALSE;			// a camera like that is the volumes'
		// a little more all round for the ground between the lines, and never wastefully much
		loX = max( loX - 0.02, -4.0 );
		hiX = min( hiX + 0.02, 4.0 );
		loY = max( loY - 0.02, -4.0 );
		hiY = min( hiY + 0.02, 4.0 );
		nearest *= 0.7;

		// so many texels a pixel, and the map's own size at the most
		aim.Width = (UnsignedInt)min( (double)s_sun.MapWidth, ceil( screenWide * SUN_PICTURE_TEXELS_A_PIXEL * (hiX - loX) * 0.5 ) );
		aim.Height = (UnsignedInt)min( (double)s_sun.MapHeight, ceil( screenHigh * SUN_PICTURE_TEXELS_A_PIXEL * (hiY - loY) * 0.5 ) );
		aim.PixelsLost = (Real)(1.0 - 4.0 / ((hiX - loX) * (hiY - loY)));
		const double stretchX = 2.0 / (hiX - loX), moveX = -(hiX + loX) / (hiX - loX);
		const double stretchY = 2.0 / (hiY - loY), moveY = -(hiY + loY) / (hiY - loY);
		const double depth[ 4 ] = { 0.0, 0.0, -nearest / range, top * nearest / range };
		for (Int i = 0; i < 4; ++i)
		{
			aim.SunFromWorld[ i * 4 + 0 ] = (Real)(sum[ 0 ][ i ] * stretchX + sum[ 2 ][ i ] * moveX);
			aim.SunFromWorld[ i * 4 + 1 ] = (Real)(sum[ 1 ][ i ] * stretchY + sum[ 2 ][ i ] * moveY);
			aim.SunFromWorld[ i * 4 + 2 ] = (Real)depth[ i ];
			aim.SunFromWorld[ i * 4 + 3 ] = (Real)sum[ 2 ][ i ];
		}
		aim.UnitOfHeight = (Real)(nearest / range);
	}
	s_sun.Receivers = receivers;
	return TRUE;
}

/* (G399, 2026-12-23) An airliner of the menu's airport is one model with the whole of its way in its bones, and so are the caravan, the ship and
	 the city's people: a box of up to thirteen thousand units, whose light was followed over the ground a cell at a time, forty milliseconds a
	 picture.  What is as wide as that is asked part by part, each where it stands now: a mesh by its own box, a skin by its bones, those
	 near each other together.  A part as high as a tower and wider than a house is none, it only keeps the model from being left out. */
enum { SUN_GIANT = 800, SUN_GIANT_PART = 600, SUN_GIANT_PART_HEIGHT = 200, SUN_GIANT_NEAR = 40 };
static Bool isSunGiant( RenderObjClass *caster, W3DShadowGeometry *geometry )
{
	if (caster->Class_ID() != RenderObjClass::CLASSID_HLOD || geometry->getMeshCount() < 2)
		return FALSE;
	const AABoxClass &box = caster->Get_Bounding_Box();
	return box.Extent.X + box.Extent.Y > (Real)SUN_GIANT;
}

/** A part's box, lo to hi. */
static Bool markSunGiantPart( const SunShadowCasterCull &cull, SunLook &look, SunBox &slid )
{
	const SphereClass sphere( (slid.Lo + slid.Hi) * 0.5f, (slid.Hi - slid.Lo).Length() * 0.5f );
	if (!cull.Visible( sphere ))
		return FALSE;
	const Real ground = TheTerrainRenderObject->getDrawHeight( sphere.Center.X, sphere.Center.Y );
	const Bool up = slid.Lo.Z > ground + 40.0f;
	if (!up)
		look.Top = max( look.Top, slid.Hi.Z - ground );
	if (!s_squares.Wanted)
		return TRUE;
	const SunAim &aim = s_sun.Aims[ look.Aim ];
	const Real alongX = -aim.ToSun.X / aim.ToSun.Z, alongY = -aim.ToSun.Y / aim.ToSun.Z;
	Bool any = FALSE;
	if (up)
	{
		const Real itself[ 4 ] = { 0.0f, 0.0f, 0.0f, slid.Hi.Z - slid.Lo.Z };
		any = markSlidBox( slid, alongX, alongY, itself );
	}
	any |= followTheLight( slid, alongX, alongY, FALSE, look.Floor );
	return any;
}

Bool markSunGiant( W3DShadowGeometry *geometry, RenderObjClass *caster, const SunShadowCasterCull &cull, SunLook &look )
{
	SunSquares &q = s_squares;
	if (geometry->m_sunBlocks == 0)
	{	// its bones are not looked up yet: the whole view this once
		volatile UnsignedByte *marks = q.Marks.empty() ? NULL : &q.Marks[ 0 ];
		for (size_t m = 0; q.Wanted && m < q.Marks.size(); ++m)
			marks[ m ] = 1;
		return TRUE;
	}
	SunBox slid;
	slid.LeanX = look.Lean * s_sun.AlongX;
	slid.LeanY = look.Lean * s_sun.AlongY;
	slid.Base = look.Base;
	HLodClass *hlod = (HLodClass *)caster;
	const HTreeClass *tree = caster->Get_HTree();
	Bool any = FALSE;
	for (Int j = 0; j < geometry->getMeshCount(); ++j)
	{
		W3DShadowGeometryMesh *geom = geometry->getMesh( j );
		MeshClass *mesh = (MeshClass *)hlod->Peek_Lod_Model( hlod->Get_LOD_Count() - 1, geom->m_meshRobjIndex );
		if (mesh == NULL || !mesh->Is_Not_Hidden_At_All())
			continue;
		const Matrix3D &stand = mesh->Get_Transform();		// and its skeleton brought up to date
		if (geom->isSkin())
		{
			const Vector3 pad( 12.0f, 12.0f, 12.0f );
			Vector3 lo, hi;
			Bool open = FALSE;		// (lo to hi is somebody)
			for (UnsignedInt bone = 0; tree && bone < geom->m_sunBoneCount; ++bone)
			{
				const Int pivot = geometry->m_sunBones[ geom->m_sunBoneFirst + bone ];
				if (pivot >= tree->Num_Pivots())
					continue;
				const Vector3 at = tree->Get_Transform( pivot ).Get_Translation();
				const Real close = (Real)SUN_GIANT_NEAR;
				if (open && (at.X < lo.X - close || at.Y < lo.Y - close || at.Z < lo.Z - close || at.X > hi.X + close || at.Y > hi.Y + close || at.Z > hi.Z + close))
				{	// somebody else's
					slid.Lo = lo - pad;
					slid.Hi = hi + pad;
					any |= markSunGiantPart( cull, look, slid );
					open = FALSE;
				}
				if (!open)
					lo = hi = at;
				open = TRUE;
				lo.Update_Min( at );
				hi.Update_Max( at );
			}
			if (open)
			{
				slid.Lo = lo - pad;
				slid.Hi = hi + pad;
				any |= markSunGiantPart( cull, look, slid );
			}
			continue;
		}
		AABoxClass own, box;
		mesh->Get_Obj_Space_Bounding_Box( own );
		if (own.Extent.X + own.Extent.Y > (Real)SUN_GIANT_PART && own.Extent.Z > (Real)SUN_GIANT_PART_HEIGHT)
			continue;
		AABoxClass::Transform( stand, own, &box );
		const Vector3 pad( 3.0f, 3.0f, 3.0f );
		slid.Lo = box.Center - box.Extent - pad;
		slid.Hi = box.Center + box.Extent + pad;
		any |= markSunGiantPart( cull, look, slid );
	}
	return any;
}

/** Whether a caster's shadow can fall into the view, which sun it takes, and how high it stands.  FALSE: it has no part in the picture. */
Bool W3DVolumetricShadowManager::lookAtSunCaster( W3DVolumetricShadow *shadow, SunLook &look )
{
	RenderObjClass *caster = shadow->m_robj;
	const Vector3 position = caster->Get_Position();
	if (position == s_planOrigin)
		return FALSE;			// not placed yet, as the volumes have it
	const Real ground = TheTerrainRenderObject->getDrawHeight( position.X, position.Y );
	const Bool flies = (Real)fabs( position.Z - ground ) >= AIRBORNE_UNIT_GROUND_DELTA;
	look.Aim = 0;
	look.Lean = 0.0f;
	look.Base = flies ? ground : position.Z;
	Vector3 toSun = s_sun.Aims[ 0 ].ToSun;
	const Real held = shadow->m_sunLengthScale;
	if (held > s_sun.Aims[ 0 ].Tangent * 1.0001f)
	{
		// the nearer of the two suns by where the shadow falls, and the rest by leaning
		const Real wanted = 1.0f / held, low = 1.0f / s_sun.Aims[ 0 ].Tangent, raised = 1.0f / s_sun.Aims[ 1 ].Tangent;
		look.Aim = fabs( wanted - raised ) < fabs( wanted - low ) ? 1 : 0;
		look.Lean = wanted - (look.Aim ? raised : low);
		if (fabs( look.Lean ) < 0.001f)
			look.Lean = 0.0f;
		toSun.Set( -s_sun.AlongX, -s_sun.AlongY, held );
		toSun.Normalize();
	}
	const SunShadowCasterCull cull = { s_sun.View, toSun, s_sun.LowestGround, SUN_PICTURE_CASTER_PAD, 4.0f, 0.0f, true };
	const SphereClass sphere = casterSphere( caster );
	if (!cull.Visible( sphere ))
		return FALSE;
	/* (G334) A shadow of the old kind ends at the foot of what casts it, for the ground casts none: a house's went on through the hill it
		 stands on and lay on the plain below, far from any house.  What is in the air has no foot. */
	look.Flies = flies && !shadow->m_sunStands;
	look.Floor = SUN_NO_FLOOR;
	if (!look.Flies && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_FLOORS) == 0)
	{	// down a gentle slope a shadow goes on below the foot, a house's further than a tank's
		const AABoxClass &box = caster->Get_Bounding_Box();
		look.Floor = min( position.Z, ground ) - SUN_PICTURE_FLOOR_UNDER - 0.5f * max( 0.0f, box.Center.Z + box.Extent.Z - ground );
	}
	look.Top = 0.0f;
	if (!look.Flies && isSunGiant( caster, shadow->m_geometry ))
	{	// (G399)
		if (markSunGiant( shadow->m_geometry, caster, cull, look ))
			return TRUE;
		s_squares.OutOfView.fetch_add( 1, std::memory_order_relaxed );
		return FALSE;
	}
	if (!look.Flies)
	{
		if (!markSunSquares( caster, look, sphere, caster->Get_Container() != NULL || W3DModelDraw::isPosedCullModel( caster ) ))		// (G331)
		{
			s_squares.OutOfView.fetch_add( 1, std::memory_order_relaxed );
			return FALSE;
		}
		const AABoxClass &box = caster->Get_Bounding_Box();
		if (!flies)
			look.Top = box.Center.Z + box.Extent.Z - ground;
		if (s_squares.Wanted)
			noteWhatStands( box );
	}
	return TRUE;
}

/** (G331) What flies is asked when all that stands is known.  FALSE: nothing of its shadow is in view. */
static Bool flierReachesTheView( RenderObjClass *caster, const SunLook &look )
{
	return markSunSquares( caster, look, casterSphere( caster ), caster->Get_Container() != NULL || W3DModelDraw::isPosedCullModel( caster ) );
}

void W3DVolumetricShadowManager::lookAtSunSlotJob( Int slot, void *manager )
{
	const std::vector<W3DVolumetricShadow *> &slots = ((W3DVolumetricShadowManager *)manager)->m_shadowSlots;
	enum { SLOTS_AHEAD = 6 };
	if (slot + SLOTS_AHEAD < (Int)slots.size() && slots[ slot + SLOTS_AHEAD ])
	{
		OBJECT_PREFETCH(slots[ slot + SLOTS_AHEAD ]);
		OBJECT_PREFETCH(&slots[ slot + SLOTS_AHEAD ]->m_geometry);
	}
	SunLook &look = s_sun.Looks[ slot ];
	look.Seen = SUN_LOOK_NOTHING;
	W3DVolumetricShadow *shadow = slots[ slot ];
	if (shadow && shadow->m_isEnabled && !shadow->m_isInvisibleEnabled && shadow->m_geometry && shadow->m_robj)
	{
		RenderObjClass *caster = shadow->m_robj;
		if (caster->Get_Container() != NULL || W3DModelDraw::isPosedCullModel( caster ))
			look.Seen = SUN_LOOK_LATE;
		else if (lookAtSunCaster( shadow, look ))
		{
			look.Seen = SUN_LOOK_SEEN;
			if (look.Flies && s_squares.Wanted)
				s_squares.FlierSlots[ s_squares.Fliers.fetch_add( 1, std::memory_order_relaxed ) ] = slot;
		}
	}
}

void W3DVolumetricShadowManager::askSunFlierJob( Int which, void *manager )
{
	const Int slot = s_squares.FlierSlots[ which ];
	SunLook &look = s_sun.Looks[ slot ];
	if (!flierReachesTheView( ((W3DVolumetricShadowManager *)manager)->m_shadowSlots[ slot ]->m_robj, look ))
	{
		look.Seen = SUN_LOOK_NOTHING;
		s_squares.OutOfView.fetch_add( 1, std::memory_order_relaxed );
	}
}

/** Which blocks a model's meshes are placed by: a rigid mesh by one, a skin by one a bone, each skin its own, for one can be hidden and
	* another not.  (G398) A bone none of the skin's points hangs on has none: the people and the traffic of the menu's city are sixty-three
	* skins on one skeleton of sixteen hundred bones, five megabytes a picture of places nothing stood at. */
void layOutSunBlocks( W3DShadowGeometry *geometry, RenderObjClass *caster )
{
	const HTreeClass *tree = caster->Class_ID() == RenderObjClass::CLASSID_HLOD ? caster->Get_HTree() : NULL;
	const UnsignedInt pivots = tree ? (UnsignedInt)tree->Num_Pivots() : 0;
	HLodClass *hlod = (HLodClass *)caster;
	std::vector<UnsignedByte> hung;
	geometry->m_sunBones.clear();
	UnsignedInt blocks = 0;
	for (Int j = 0; j < geometry->getMeshCount(); ++j)
	{
		W3DShadowGeometryMesh *geom = geometry->getMesh( j );
		geom->m_sunBlock = blocks;
		if (!geom->isSkin())
		{
			++blocks;
			continue;
		}
		geom->m_sunBoneFirst = (UnsignedInt)geometry->m_sunBones.size();
		MeshClass *mesh = geom->m_meshRobjIndex >= 0 ? (MeshClass *)hlod->Peek_Lod_Model( hlod->Get_LOD_Count() - 1, geom->m_meshRobjIndex ) : (MeshClass *)caster;
		const uint16 *bones = pivots != 0 && mesh != NULL && W3DVolumetricShadow::canPoseSkinMesh( geom, mesh ) ? mesh->Peek_Model()->Get_Vertex_Bone_Links() : NULL;
		if (bones != NULL)
		{
			hung.assign( pivots, 0 );
			for (Int v = 0; v < geom->m_numSourceVerts; ++v)
				hung[ bones[ v ] < pivots ? bones[ v ] : 0 ] = 1;
			for (UnsignedInt pivot = 0; pivot < pivots; ++pivot)
				if (hung[ pivot ])
					geometry->m_sunBones.push_back( (UnsignedShort)pivot );
		}
		geom->m_sunBoneCount = (UnsignedInt)geometry->m_sunBones.size() - geom->m_sunBoneFirst;
		blocks += geom->m_sunBoneCount;
	}
	geometry->m_sunPivots = pivots;
	geometry->m_sunBlocks = max( blocks, 1u );
}

/** A block: where a mesh or a bone stands, leaning with its caster. */
static inline void placeSunBlock( Real *rows, const Matrix3D &stand, const SunCaster &caster )
{
	if (caster.Lean == 0.0f)
	{
		memcpy( rows, &stand, 12 * sizeof( Real ) );
		return;
	}
	Real leaning[ 12 ];
	memcpy( leaning, &stand, sizeof( leaning ) );
	const Real x = caster.Lean * s_sun.AlongX, y = caster.Lean * s_sun.AlongY;
	for (Int i = 0; i < 4; ++i)
	{
		const Real height = leaning[ 8 + i ] - (i == 3 ? caster.Base : 0.0f);
		leaning[ i ] += x * height;
		leaning[ 4 + i ] += y * height;
	}
	memcpy( rows, leaning, sizeof( leaning ) );
}

/** A caster's meshes to their places; one it does not show gets noughts, which leave it no size. */
void W3DVolumetricShadowManager::placeSunCasterJob( Int index, void * )
{
	const SunCaster &caster = s_sun.Casters[ index ];
	W3DVolumetricShadow *shadow = caster.Shadow;
	W3DShadowGeometry *geometry = shadow->m_geometry;
	Real *blocks = s_sunRows + (size_t)caster.FirstBlock * 12;
	HLodClass *hlod = (HLodClass *)shadow->m_robj;
	const Int meshes = geometry->getMeshCount();
	for (Int j = 0; j < meshes; ++j)
	{
		W3DShadowGeometryMesh *geom = geometry->getMesh( j );
		const Int meshIndex = geom->m_meshRobjIndex;
		MeshClass *mesh = meshIndex >= 0 ? (MeshClass *)hlod->Peek_Lod_Model( hlod->Get_LOD_Count() - 1, meshIndex ) : (MeshClass *)shadow->m_robj;
		Real *rows = blocks + geom->m_sunBlock * 12;
		const Bool shown = mesh && mesh->Is_Not_Hidden_At_All();
		if (!geom->isSkin())
		{
			if (shown)
				placeSunBlock( rows, mesh->Get_Transform(), caster );
			else
				memset( rows, 0, 12 * sizeof( Real ) );
			continue;
		}
		const HTreeClass *tree = NULL;
		if (shown && W3DVolumetricShadow::canPoseSkinMesh( geom, mesh ) && mesh->Get_Container())
		{
			mesh->Get_Transform();			// its skeleton brought up to date
			tree = mesh->Get_Container()->Get_HTree();
		}
		for (UnsignedInt bone = 0; bone < geom->m_sunBoneCount; ++bone, rows += 12)		// (G398)
		{
			const Int pivot = geometry->m_sunBones[ geom->m_sunBoneFirst + bone ];
			if (tree && pivot < tree->Num_Pivots())
				placeSunBlock( rows, tree->Get_Transform( pivot ), caster );
			else
				memset( rows, 0, 12 * sizeof( Real ) );
		}
	}
}

/** (G334) A caster's place as the card is told it: its first block, and how deep its shadow goes (dx11runtime.h). */
static inline UnsignedInt placeOfSunCaster( const SunCaster &caster )
{
	const UnsignedInt deepest = caster.Floor <= SUN_NO_FLOOR ? 0 : 1 + (UnsignedInt)min( 254.0, max( 0.0, ceil( (double)(s_sun.Top - caster.Floor) / s_sun.FloorStep ) ) );
	return (caster.FirstBlock & 0xffffff) | (deepest << 24);
}

/** Every caster whose shadow can fall into the view, and where each of its meshes stands.  Touches nothing of the card's, and nothing
	* the main thread writes while it draws: it runs beside it (beginShadows). */
void W3DVolumetricShadowManager::prepareSunCasters( void )
{
	const Int slots = (Int)m_shadowSlots.size();
	if ((Int)s_sun.Looks.size() < slots)
		s_sun.Looks.resize( slots + slots / 4 + 64 );
	enum { SLOTS_A_CLAIM = 64, CASTERS_A_CLAIM = 8, FLIERS_A_CLAIM = 4 };
	lookForLowGround();		// (G331)
	if ((Int)s_squares.FlierSlots.size() < slots)
		s_squares.FlierSlots.resize( slots + slots / 4 + 64 );
	s_squares.Fliers.store( 0, std::memory_order_relaxed );
	JobSystem::parallel_for( slots, SLOTS_A_CLAIM, lookAtSunSlotJob, this );
	if (s_squares.Fliers.load( std::memory_order_relaxed ) > 0)
		JobSystem::parallel_for( s_squares.Fliers.load( std::memory_order_relaxed ), FLIERS_A_CLAIM, askSunFlierJob, this );
	s_sun.Casters.clear();
	s_sun.Late.clear();
	for (Int which = 0; which < DX11_SUN_AIMS; ++which)
	{
		s_sun.Aims[ which ].Runs.clear();
		s_sun.Aims[ which ].Used = which == 0;
	}
	UnsignedInt blocks = 0;
	Real top = SUN_PICTURE_LEAST_RECEIVERS;
	for (Int slot = 0; slot < slots; ++slot)
	{
		const SunLook &look = s_sun.Looks[ slot ];
		if (look.Seen == SUN_LOOK_NOTHING)
			continue;
		W3DVolumetricShadow *shadow = m_shadowSlots[ slot ];
		if (look.Seen == SUN_LOOK_LATE)
		{
			s_sun.Late.push_back( shadow );
			continue;
		}
		W3DShadowGeometry *geometry = shadow->m_geometry;
		if (geometry->m_sunBlocks == 0)
			layOutSunBlocks( geometry, shadow->m_robj );
		if (geometry->m_sunPicture != s_sun.Number)
		{
			geometry->m_sunPicture = s_sun.Number;
			for (Int which = 0; which < DX11_SUN_AIMS; ++which)
				geometry->m_sunRun[ which ] = -1;
		}
		SunAim &aim = s_sun.Aims[ look.Aim ];
		aim.Used = TRUE;
		if (geometry->m_sunRun[ look.Aim ] < 0)
		{
			geometry->m_sunRun[ look.Aim ] = (Int)aim.Runs.size();
			const SunRun run = { geometry, shadow, 0, 0, 0 };
			aim.Runs.push_back( run );
		}
		++aim.Runs[ geometry->m_sunRun[ look.Aim ] ].Count;
		const SunCaster caster = { shadow, blocks, look.Aim, look.Lean, look.Base, look.Floor };
		s_sun.Casters.push_back( caster );
		blocks += geometry->m_sunBlocks;
		top = max( top, look.Top );
	}
	if (!s_sun.Late.empty())
	{	// what they are is not known yet
		s_sun.Aims[ 1 ].Used = TRUE;
		top = max( top, 100.0f );
	}
	s_sun.BlockCount = blocks;
	s_sun.Fits = layOutSunPictures( min( top + 5.0f, SUN_PICTURE_MOST_RECEIVERS ) );
	if (!s_sun.Fits)
		return;
	s_sunBlocksBefore = blocks;
	if (s_sunRowsOpen != NULL && blocks + sunBlocksForTheLate() <= s_sunRoom)
		s_sunRows = s_sunRowsOpen;		// (G284)
	else
	{
		if (s_sun.Blocks.size() < ((size_t)blocks + 1) * 12)
			s_sun.Blocks.resize( ((size_t)blocks + blocks / 4 + 1) * 12 );
		s_sunRows = &s_sun.Blocks[ 0 ];
	}
	JobSystem::parallel_for( (Int)s_sun.Casters.size(), CASTERS_A_CLAIM, placeSunCasterJob, this );

	// a model's casters side by side, one draw for them all
	UnsignedInt next = 0;
	for (Int which = 0; which < DX11_SUN_AIMS; ++which)
	{
		std::vector<SunRun> &runs = s_sun.Aims[ which ].Runs;
		for (size_t r = 0; r < runs.size(); ++r)
		{
			runs[ r ].First = next;
			next += runs[ r ].Count;
		}
	}
	s_sun.Places.resize( next );
	for (size_t c = 0; c < s_sun.Casters.size(); ++c)
	{
		const SunCaster &caster = s_sun.Casters[ c ];
		SunRun &run = s_sun.Aims[ caster.Aim ].Runs[ caster.Shadow->m_geometry->m_sunRun[ caster.Aim ] ];
		s_sun.Places[ run.First + run.Filled++ ] = placeOfSunCaster( caster );
	}
}

void W3DVolumetricShadowManager::prepareSunCastersTask( void *manager )
{
	((W3DVolumetricShadowManager *)manager)->prepareSunCasters();
}

/** A model's shape into the card's store: every mesh's own points and faces, each point with its block. */
Bool storeSunShape( W3DShadowGeometry *geometry, RenderObjClass *caster )
{
	static std::vector<DX11ShadowSkinVertex> vertices;
	static std::vector<UnsignedInt> indices;
	static std::vector<UnsignedInt> blockOf;		// (G398) a bone's among its skin's
	vertices.clear();
	indices.clear();
	HLodClass *hlod = (HLodClass *)caster;
	for (Int j = 0; j < geometry->getMeshCount(); ++j)
	{
		W3DShadowGeometryMesh *geom = geometry->getMesh( j );
		const uint16 *bones = NULL;
		if (geom->m_isSkin)
		{
			MeshClass *mesh = geom->m_meshRobjIndex >= 0 ? (MeshClass *)hlod->Peek_Lod_Model( hlod->Get_LOD_Count() - 1, geom->m_meshRobjIndex ) : (MeshClass *)caster;
			if (mesh == NULL || !W3DVolumetricShadow::canPoseSkinMesh( geom, mesh ))
				continue;
			bones = mesh->Peek_Model()->Get_Vertex_Bone_Links();
			if (bones == NULL)
				continue;
			blockOf.assign( max( geometry->m_sunPivots, 1u ), 0 );
			for (UnsignedInt bone = 0; bone < geom->m_sunBoneCount; ++bone)
				blockOf[ geometry->m_sunBones[ geom->m_sunBoneFirst + bone ] ] = bone;
		}
		const UnsignedInt first = (UnsignedInt)vertices.size();
		for (Int v = 0; v < geom->m_numSourceVerts; ++v)
		{
			DX11ShadowSkinVertex vertex;
			vertex.Position[ 0 ] = geom->m_verts[ v ].X;
			vertex.Position[ 1 ] = geom->m_verts[ v ].Y;
			vertex.Position[ 2 ] = geom->m_verts[ v ].Z;
			vertex.Bone = geom->m_sunBlock + (bones ? blockOf[ bones[ v ] < geometry->m_sunPivots ? bones[ v ] : 0 ] : 0);
			vertices.push_back( vertex );
		}
		for (Int p = 0; p < geom->m_numPolygons; ++p)
		{
			indices.push_back( first + (UnsignedShort)geom->m_polygons[ p ].I );
			indices.push_back( first + (UnsignedShort)geom->m_polygons[ p ].J );
			indices.push_back( first + (UnsignedShort)geom->m_polygons[ p ].K );
		}
	}
	geometry->m_sunIndexCount = (UnsignedInt)indices.size();
	return indices.empty() || Direct3D11_Upload_Sun_Shape( &vertices[ 0 ], (unsigned)vertices.size(), &indices[ 0 ], (unsigned)indices.size(),
		geometry->m_sunFirstVertex, geometry->m_sunFirstIndex );
}

Bool W3DVolumetricShadowManager::drawSunShadows( void )
{
	// the few left for this thread, each a run of its own
	const UnsignedInt early = (UnsignedInt)s_sun.Casters.size();
	UnsignedInt lateBlocks = 0;		// (G398)
	for (size_t l = 0; l < s_sun.Late.size(); ++l)
	{
		W3DVolumetricShadow *shadow = s_sun.Late[ l ];
		SunLook look;
		if (!lookAtSunCaster( shadow, look ) || (look.Flies && !flierReachesTheView( shadow->m_robj, look )))
			continue;
		if (shadow->m_geometry->m_sunBlocks == 0)
			layOutSunBlocks( shadow->m_geometry, shadow->m_robj );
		const SunCaster caster = { shadow, s_sun.BlockCount, look.Aim, look.Lean, look.Base, look.Floor };
		lateBlocks += shadow->m_geometry->m_sunBlocks;
		if (s_sunRowsOpen != NULL && s_sunRows == s_sunRowsOpen && s_sun.BlockCount + shadow->m_geometry->m_sunBlocks > s_sunRoom)		// (G284)
			continue;		// (G398) more of them than there is room for: this one without a shadow this once, and room for it in the next picture
		s_sun.BlockCount += shadow->m_geometry->m_sunBlocks;
		if (s_sunRowsOpen == NULL || s_sunRows != s_sunRowsOpen)
		{
			if (s_sun.Blocks.size() < (size_t)s_sun.BlockCount * 12)
				s_sun.Blocks.resize( ((size_t)s_sun.BlockCount + 256) * 12 );
			s_sunRows = &s_sun.Blocks[ 0 ];
		}
		s_sun.Casters.push_back( caster );
		placeSunCasterJob( (Int)s_sun.Casters.size() - 1, this );
		const SunRun run = { shadow->m_geometry, shadow, (UnsignedInt)s_sun.Places.size(), 1, 1 };
		s_sun.Aims[ caster.Aim ].Runs.push_back( run );
		s_sun.Places.push_back( placeOfSunCaster( caster ) );
	}

	s_sunBlocksLate = lateBlocks;		// (G398)

	// the shapes the card has not seen yet go in; then the runs as it draws them, one sun's after the other's
	const UnsignedInt generation = Direct3D11_Sun_Shapes_Generation();
	s_sun.Draws.clear();
	UnsignedInt stored = 0, triangles = 0;
	DX11SunPicture picture;
	memset( &picture, 0, sizeof( picture ) );
	for (Int which = 0; which < DX11_SUN_AIMS; ++which)
	{
		const SunAim &aim = s_sun.Aims[ which ];
		if (!aim.Used)
			continue;
		DX11SunAim &drawn = picture.Aims[ picture.AimCount++ ];		// the map's own sun is always the first
		drawn.Width = aim.Width;
		drawn.Height = aim.Height;
		drawn.SunFromWorld = aim.SunFromWorld;
		drawn.UnitOfHeight = aim.UnitOfHeight;
		drawn.FloorStep = s_sun.FloorStep;
		drawn.FirstRun = (unsigned)s_sun.Draws.size();
		for (size_t r = 0; r < aim.Runs.size(); ++r)
		{
			const SunRun &run = aim.Runs[ r ];
			if (run.Geometry->m_sunShapeGeneration != generation)
			{
				if (!storeSunShape( run.Geometry, run.Shadow->m_robj ))
					return FALSE;
				run.Geometry->m_sunShapeGeneration = generation;
				++stored;
			}
			if (run.Geometry->m_sunIndexCount == 0)
				continue;
			DX11SunShapeRun draw;
			draw.StartIndex = run.Geometry->m_sunFirstIndex;
			draw.IndexCount = run.Geometry->m_sunIndexCount;
			draw.BaseVertex = run.Geometry->m_sunFirstVertex;
			draw.FirstPlace = run.First;
			draw.PlaceCount = run.Count;
			s_sun.Draws.push_back( draw );
			triangles += run.Count * (run.Geometry->m_sunIndexCount / 3);
		}
		drawn.RunCount = (unsigned)s_sun.Draws.size() - drawn.FirstRun;
	}
	picture.MapWidth = s_sun.MapWidth;
	picture.MapHeight = s_sun.MapHeight;
	picture.Blocks = s_sun.BlockCount && !(s_sunRowsOpen != NULL && s_sunRows == s_sunRowsOpen) ? &s_sun.Blocks[ 0 ] : NULL;
	closeSunRows();
	picture.BlockCount = s_sun.BlockCount;
	picture.Places = s_sun.Places.empty() ? NULL : &s_sun.Places[ 0 ];
	picture.PlaceCount = (unsigned)s_sun.Places.size();
	picture.Runs = s_sun.Draws.empty() ? NULL : &s_sun.Draws[ 0 ];
	if (!Direct3D11_Draw_Sun_Map( picture ))
		return FALSE;
	Direct3D11_Mark_Pass( DX11_PASS_SUN_MAP );

	/* Darkened as renderStencilShadows darkens what the volumes counted: multiplied by the map's shadow colour, but for the outlines
		 of soldiers behind a house, which the stencil's upper bits hold (renderShadows says how). */
	DX8Wrapper::Set_DX8_Render_State( D3DRS_ALPHABLENDENABLE, TRUE );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_SRCBLEND, D3DBLEND_DESTCOLOR );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_DESTBLEND, D3DBLEND_ZERO );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILENABLE, TRUE );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILFUNC,
		TheW3DShadowManager->getStencilShadowMask() == 0x80808080 ? D3DCMP_NOTEQUAL : D3DCMP_GREATEREQUAL );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILREF, 0x80808080 );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILMASK, TheW3DShadowManager->getStencilShadowMask() );
	const UnsignedInt colour = TheW3DShadowManager->getShadowColor();
	const float shade[ 4 ] = { ((colour >> 16) & 0xff) / 255.0f, ((colour >> 8) & 0xff) / 255.0f, (colour & 0xff) / 255.0f, ((colour >> 24) & 0xff) / 255.0f };
	if (s_squares.Wanted)		// (G331)
		Direct3D11_Set_Sun_Squares( &s_squares.Marks[ 0 ], (unsigned)s_squares.Columns, (unsigned)s_squares.Rows, SUN_SQUARE_PIXELS, s_squares.Width, s_squares.Height );
	const Bool shaded = Direct3D11_Shade_From_Sun_Map( shade, shadowWay() == SHADOWS_FROM_THE_SUN_AT_ONCE ? 1 : 4,
		shadowWay() == SHADOWS_FROM_THE_SUN_EDGES ? 1 : shadowWay() == SHADOWS_FROM_THE_SUN_EVERY_SAMPLE ? 2 : shadowWay() == SHADOWS_FROM_THE_SUN_WHOLE_VIEW ? 3 : 0 );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILENABLE, FALSE );
	DX8Wrapper::Set_DX8_Render_State( D3DRS_ALPHABLENDENABLE, FALSE );
#ifdef DEBUG_LOGGING
	static UnsignedInt s_pictures = 0, s_told = 0, s_stored = 0;
	++s_pictures;
	extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
	extern void (*SortingRenderer_PoolDump)( const char *line );		// (G336) sortingrenderer.cpp
	struct PoolDump { static void line( const char *text ) { DEBUG_LOG(( "%s\n", text )); } };
	SortingRenderer_PoolDump = (s_pictures == 400 || s_pictures == 1000 || s_pictures == 1600) && getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900022, NULL )
		? PoolDump::line : NULL;
	if (s_pictures == 400 && s_squares.Wanted && getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900021, NULL ))
	{	// a test run's: all the marking goes by, to try it out by itself
		const SunSquares &q = s_squares;
		DEBUG_LOG(( "SUNDUMP VIEW %d %d %u %u from %.3f %.3f %.3f along %.5f %.5f tangents %.5f %.5f lowest %.2f cells %d %d border %d\n", q.Columns, q.Rows, q.Width, q.Height,
			s_sun.From.X, s_sun.From.Y, s_sun.From.Z, s_sun.AlongX, s_sun.AlongY, s_sun.Aims[ 0 ].Tangent, s_sun.Aims[ 1 ].Tangent, s_sun.LowestGround, q.Across, q.Down, q.Border ));
		DEBUG_LOG(( "SUNDUMP TO %.6f %.6f %.6f %.4f  %.6f %.6f %.6f %.4f  %.8f %.8f %.8f %.4f\n", q.ToX[ 0 ], q.ToX[ 1 ], q.ToX[ 2 ], q.ToX[ 3 ],
			q.ToY[ 0 ], q.ToY[ 1 ], q.ToY[ 2 ], q.ToY[ 3 ], q.ToDeep[ 0 ], q.ToDeep[ 1 ], q.ToDeep[ 2 ], q.ToDeep[ 3 ] ));
		for (size_t c = 0; c < s_sun.Casters.size(); ++c)
		{
			const SunCaster &one = s_sun.Casters[ c ];
			RenderObjClass *robj = one.Shadow->m_robj;
			const SphereClass sphere = casterSphere( robj );
			const AABoxClass &box = robj->Get_Bounding_Box();
			DEBUG_LOG(( "SUNDUMP CASTER %d %.4f %.2f %d %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f %s\n", one.Aim, one.Lean, one.Base,
				(Int)(robj->Get_Container() != NULL || W3DModelDraw::isPosedCullModel( robj )), one.Floor, sphere.Center.X, sphere.Center.Y, sphere.Center.Z, sphere.Radius,
				box.Center.X, box.Center.Y, box.Center.Z, box.Extent.X, box.Extent.Y, box.Extent.Z, robj->Get_Name() ? robj->Get_Name() : "?" ));
		}
		for (Int y = 0; y < q.Down; ++y)
		{
			AsciiString line, one;
			for (Int x = 0; x < q.Across; ++x)
			{
				one.format( "%d,%d ", REAL_TO_INT_FLOOR( q.Ground[ (size_t)y * q.Across + x ].Low ), REAL_TO_INT_CEIL( q.Ground[ (size_t)y * q.Across + x ].High ) );
				line.concat( one );
				if (x % 50 == 49 || x + 1 == q.Across)
				{
					DEBUG_LOG(( "SUNDUMP GROUND %d %d %s\n", y, x - x % 50, line.str() ));
					line.clear();
				}
			}
		}
	}
	s_stored += stored;
	const UnsignedInt now = Clock_Milliseconds();
	if (now - s_told > 15000)
	{
		UnsignedInt tasks = 0, waited = 0;
		SideJobs::takeCounts( tasks, waited );
		const SunAim &low = s_sun.Aims[ 0 ], &raised = s_sun.Aims[ 1 ];
		UnsignedInt inRaised = 0, leaning = 0;
		for (size_t c = 0; c < s_sun.Casters.size(); ++c)
		{
			inRaised += s_sun.Casters[ c ].Aim;
			leaning += s_sun.Casters[ c ].Lean != 0.0f;
		}
		{
			UnsignedInt marked = 0;
			for (size_t m = 0; m < s_squares.Marks.size(); ++m)
				marked += s_squares.Marks[ m ];
			DEBUG_LOG(( "SHADOWS FROM THE SUN: %u of the view's %d by %d squares asked for a shadow%s; %d casters left out by them, %d fly\n", marked, s_squares.Columns,
				s_squares.Rows, s_squares.Wanted ? "" : " (not wanted)", s_squares.OutOfView.load(), s_squares.Fliers.load() ));
		}
		DEBUG_LOG(( "SHADOWS FROM THE SUN: %u pictures%s: %u casters of %u, %u late, %u blocks, %u draws, %u triangles; %u shapes stored so far; the sun %.1f degrees high (%.3f %.3f %.3f), its picture %u by %u of %u by %u, %.0f%% of it out of view; raised for %u of them, %u leaning, %u by %u, %.0f%%; looked for up to %.0f above the ground; the main thread waited %.3f ms a picture\n",
			s_pictures, shaded ? "" : " (NOT SHADED)", early, (UnsignedInt)m_shadowSlots.size(), (UnsignedInt)s_sun.Casters.size() - early,
			s_sun.BlockCount, (UnsignedInt)s_sun.Draws.size(), triangles, s_stored, atan( (double)low.Tangent ) * 180.0 / PI, low.ToSun.X, low.ToSun.Y, low.ToSun.Z,
			low.Width, low.Height, s_sun.MapWidth, s_sun.MapHeight, 100.0f * low.PixelsLost, inRaised, leaning,
			raised.Used ? raised.Width : 0, raised.Used ? raised.Height : 0, raised.Used ? 100.0f * raised.PixelsLost : 0.0f, s_sun.Receivers,
			(Real)waited / 1000.0f / (Real)s_pictures ));
		s_told = now;
		s_pictures = 0;
	}
#endif
	return shaded;
}

/// (G240) whether the shadows come from the sun's picture, for who shares the stencil with them (W3DScene.cpp)
Bool W3DVolumetricShadows_areTheSuns( void )
{
	return shadowsFromTheSun() && TheGlobalData->m_useShadowVolumes;
}

void W3DVolumetricShadowManager::renderShadows( Bool forceStencilFill, CameraClass &camera )
{
	USE_PERF_TIMER(stencilShadows)
	Int numRenderedShadows = 0;

	/* The volumes stand down only where the sun's map has actually taken this frame.  The casters
		 stay registered either way, which is what keeps them in the map; what stops is the volumes'
		 own darkening pass.  A machine with no Direct3D 11 device fills no map and keeps the volumes,
		 so nobody ends up with no shadows at all. */
	if (TheGlobalData->m_shadowMapOnly && SunShadow::OwnsSceneShadows(DX8Wrapper::_Get_D3D_Device()))
		return;

	// (G233) what beginShadows began for this picture, if it did
	if (m_begun)
		SideJobs::waitFor( s_begunShadowsTask );
	if (m_begun && m_begunPicture != WW3D::Get_Frame_Count())
		dropBegunShadows();
	const Bool begunFromSun = m_begun && m_begunFromSun;		// (G234)
	const Bool begun = m_begun && !m_begunFromSun;
	m_begun = FALSE;
	m_begunFromSun = FALSE;
	struct RowsClosed { ~RowsClosed() { closeSunRows(); } } rowsClosed;		// (G284) whichever way this picture's shadows are drawn
	if (!begun)
		setVisibleGround();

	// (G234) from the sun's picture; where the card will not, the volumes below
	if (shadowsFromTheSun() && !begun && m_shadowList && TheGlobalData->m_useShadowVolumes && (begunFromSun || aimSunPicture( camera )))
	{
		VertexMaterialClass *vmat=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
		DX8Wrapper::Set_Material(vmat);
		REF_PTR_RELEASE(vmat);
		DX8Wrapper::Set_Shader(ShaderClass::_PresetOpaqueShader);
		DX8Wrapper::Set_Texture(0,NULL);
		DX8Wrapper::Set_Texture(1,NULL);
		DX8Wrapper::Apply_Render_State_Changes();	//force update of view and projection matrices
		if (!begunFromSun)
			prepareSunCasters();
		const Bool drawn = s_sun.Fits && drawSunShadows();
		DX8Wrapper::Invalidate_Cached_Render_States();
		if (drawn)
			return;
	}

	if (m_shadowList && TheGlobalData->m_useShadowVolumes)
	{
		extern void W3DScene_clearStencilForVolumes( void );
		W3DScene_clearStencilForVolumes();		// (G240) where it was put off for the sun's picture

		LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();

		if (!m_pDev)
			return;	//need device to render anything.

 		//According to Nvidia there's a D3D bug that happens if you don't start with a
 		//new dynamic VB each frame - so we force a DISCARD by overflowing the counter.
 		nShadowIndicesInBuf = 0xffff;
 		nShadowVertsInBuf = 0xffff;

		//Set W3D to some known state
		VertexMaterialClass *vmat=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
		DX8Wrapper::Set_Material(vmat);
		REF_PTR_RELEASE(vmat);

		DX8Wrapper::Set_Shader(ShaderClass::_PresetOpaqueShader);
		DX8Wrapper::Set_Texture(0,NULL);	//turn off textures
		DX8Wrapper::Set_Texture(1,NULL);	//turn off textures
		DX8Wrapper::Apply_Render_State_Changes();	//force update of view and projection matrices

		// turn off z writing
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	  DX8Wrapper::Set_DX8_Render_State( D3DRS_ZENABLE,          TRUE );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ZWRITEENABLE , FALSE);
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHATESTENABLE, FALSE);
		DX8Wrapper::Set_DX8_Render_State(D3DRS_FOGENABLE, FALSE);


		// setup the TMU to default
		DX8Wrapper::Set_DX8_Render_State(D3DRS_SHADEMODE, D3DSHADE_FLAT);
		DX8Wrapper::Set_DX8_Render_State(D3DRS_LIGHTING, FALSE);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLORARG1, D3DTA_TEXTURE );
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLORARG2, D3DTA_DIFFUSE );
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_COLOROP,   D3DTOP_SELECTARG2);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_ALPHAOP,   D3DTOP_DISABLE );
		DX8Wrapper::Set_DX8_Texture_Stage_State( 0, D3DTSS_TEXCOORDINDEX, 0 );

		DX8Wrapper::Set_DX8_Texture_Stage_State( 1, D3DTSS_COLOROP,   D3DTOP_DISABLE);
		DX8Wrapper::Set_DX8_Texture_Stage_State( 1, D3DTSS_ALPHAOP,   D3DTOP_DISABLE );
		DX8Wrapper::Set_DX8_Texture_Stage_State( 1, D3DTSS_TEXCOORDINDEX, 1 );
		DX8Wrapper::Set_DX8_Texture(0,NULL);
		DX8Wrapper::Set_DX8_Texture(1,NULL);

		RenderUInt32 oldColorWriteEnable=0x12345678;

	#ifdef SV_DEBUG
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHABLENDENABLE , TRUE);
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILENABLE, FALSE );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_SRCBLEND, /*D3DBLEND_DESTCOLOR*/D3DBLEND_ONE );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_DESTBLEND, D3DBLEND_ZERO );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
	#else
		//disable writes to color buffer
		if (DX8Wrapper::Get_Current_Caps()->Get_DX8_Caps().PrimitiveMiscCaps & D3DPMISCCAPS_COLORWRITEENABLE)
		{	DX8Wrapper::_Get_D3D_Device()->GetRenderState(D3DRS_COLORWRITEENABLE, &oldColorWriteEnable);
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,0);
		}
		else
		{	//device does not support disabling writes to color buffer so fake it through alpha blending
			DX8Wrapper::Set_DX8_Render_State( D3DRS_SRCBLEND, D3DBLEND_ZERO );
			DX8Wrapper::Set_DX8_Render_State( D3DRS_DESTBLEND, D3DBLEND_ONE );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHABLENDENABLE , TRUE);
		}
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILENABLE, TRUE );
	#endif
		//Any pixels with stencil already set to 128 contains a potential occluder.  If this pixels also has any of the player
		//color stencil bits also set, it means that it's an occluded player color and we need to NOT render shadows here.  We
		//do this determination by comparing the value in the combined bits against a value containing only a potential occluder.
		//If the value of just the potential occluder bit is >= than the combined bits, then we know none of the player color
		//bits were set and it's okay to render shadow.
		if (TheW3DShadowManager->getStencilShadowMask() == 0x80808080)
			DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILFUNC,     D3DCMP_NOTEQUAL );	//in this mode, MSB indicates occluded player pixels.
		else
			DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILFUNC,     D3DCMP_GREATEREQUAL );	//in this mode, multiple bits indicate occluded player pixels.
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILREF,      0x80808080 );			//isolate MSB, it's used to indicate pixels containing potential occluders.
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILMASK,     TheW3DShadowManager->getStencilShadowMask());	//isolate upper bits containing PotentialOccluderBit|PlayerColorBits
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILWRITEMASK,0xffffffff );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILFAIL,  D3DSTENCILOP_KEEP );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILPASS,  D3DSTENCILOP_INCR );
		
		DX8Wrapper::Set_Vertex_Format(SHADOW_DYNAMIC_VOLUME_FVF);

		DX8Wrapper::Set_DX8_Render_State(D3DRS_CULLMODE,D3DCULL_CW);
//		DX8Wrapper::Set_DX8_Render_State(D3DRS_ZBIAS,1);	///@todo: See if this helps or makes things worse.
		//DX8Wrapper::Set_DX8_Render_State(D3DRS_FILLMODE,D3DFILL_WIREFRAME);


		lastActiveVertexBuffer=NULL;	//reset

		W3DVolumetricShadowRenderTask *shadowDynamicTask;

		/* THREADING-ROADMAP.md 3.2 step 1.  This used to be one loop that alternated between
			 rebuilding a caster's silhouette on the CPU and submitting the volumes it had just
			 produced to D3D.  Interleaved like that the CPU half can never be measured on its own,
			 let alone moved off this thread.  The two passes below do exactly what the one loop did;
			 nothing about the geometry or the submitted volumes changes.

			 Deferring the submit is safe because RenderVolume reads only m_shadowVolume[light][mesh],
			 which Update() finished writing, and the mesh transform, which nothing here moves. */
		Int64 volumesAt = 0;		// (G210)
		{
			// CPU: silhouette and extrusion for every enabled caster.  Touches no D3D state.
			USE_PERF_TIMER(shadowVolumeUpdate)
			// (G233) begun beside the drawing (beginShadows), or all of it here
			if (begun)
				finishBegunVolumes();
			else
				prepareVolumes();
			volumesAt = Clock_Ticks();
		}

		W3DBufferManager::W3DVertexBuffer *nextVb;
		W3DVolumetricShadowRenderTask *nextTask;

		/* (Multi-Core 16) 2026-11-23: helpers for the parts of the picture that hold the main
			 thread.  Sampled, this pass was a quarter of it in a battle: every volume went through the
			 whole draw path twice, and the dynamic ones were copied twice through a 4096-vertex ring.
			 Under Direct3D 11 the volumes are gathered once here - the dynamic ones in their list's order,
			 then the static ones a vertex buffer at a time, the same walks as below - and the backend lays
			 the dynamic ones out in one buffer and makes every volume's world, view and projection on the
			 helpers (Direct3D11_Prepare_Stencil_Volumes).  Each pass then draws them in the order the walks
			 below draw them, with the states this function sets for it.  A volume the walks below would
			 skip (no geometry, no slot, no buffer) is skipped here too.  What reaches the stencil buffer is
			 what the walks below put there; when the backend cannot do it, they do it. */
		extern Bool TheLeanShadowVolumes;
		/* (G88c, G88d) the volumes merged into a draw a pass: "94:0" in a replay profile draws a volume at a time (as
			 before), "94:1" merges the dynamic ones only, anything else (the default) the static ones too */
		{
			static Int s_volumeMerge = -1;
			if (s_volumeMerge < 0)
			{
				extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
				std::vector< UnsignedInt > values;
				s_volumeMerge = (GameLogic_autoTestCode( 94, &values ) && !values.empty() && values.back() < 2) ? (Int)values.back() : 2;
				Direct3D11_Set_Volume_Merge( (unsigned)s_volumeMerge );
			}
		}
		static std::vector<DX11StencilVolume> leanVolumes;
		static std::vector<unsigned> leanIncrement;
		static std::vector<unsigned> leanDecrement;
		Bool lean = FALSE;
		if (TheLeanShadowVolumes && Direct3D11_Present_Is_Enabled() && DX8Wrapper::_Is_Triangle_Draw_Enabled()
			&& shadowVertexBufferD3D != NULL && shadowIndexBufferD3D != NULL)
		{
			leanVolumes.clear();
			Int dynamicTasks = 0, staticTasks = 0;
			// (Multi-Core 26) the walks list the tasks; the volumes are gathered on the helpers (gatherLeanJob)
			s_leanTasks.clear();
			for( shadowDynamicTask = m_dynamicShadowVolumesToRender; shadowDynamicTask;
					 shadowDynamicTask = (W3DVolumetricShadowRenderTask *)shadowDynamicTask->m_nextTask )
			{
				s_leanTasks.push_back(shadowDynamicTask);
				++dynamicTasks;
			}
			for (nextVb=TheW3DBufferManager->getNextVertexBuffer(NULL,W3DBufferManager::VBM_FVF_XYZ);nextVb != NULL; nextVb=TheW3DBufferManager->getNextVertexBuffer(nextVb,W3DBufferManager::VBM_FVF_XYZ))
			{
				for (nextTask=(W3DVolumetricShadowRenderTask *)nextVb->m_renderTaskList; nextTask;
						 nextTask=(W3DVolumetricShadowRenderTask *)nextTask->m_nextTask)
				{
					s_leanTasks.push_back(nextTask);
					++staticTasks;
				}
			}
			const Int leanTaskCount = (Int)s_leanTasks.size();
			if ((Int)s_leanSlots.size() < leanTaskCount)
			{
				s_leanSlots.resize(leanTaskCount);
				s_leanKept.resize(leanTaskCount);
			}
			enum { LEAN_GATHERS_A_CLAIM = 16, LEAN_GATHERS_TO_FORK = 64 };
			if (TheParallelShadowRebuilds && leanTaskCount >= LEAN_GATHERS_TO_FORK)
				JobSystem::parallel_for(leanTaskCount, LEAN_GATHERS_A_CLAIM, W3DVolumetricShadow::gatherLeanJob, NULL);
			else
				for (Int index = 0; index < leanTaskCount; ++index)
					W3DVolumetricShadow::gatherLeanJob(index, NULL);
			unsigned dynamicVolumes = 0;
			for (Int index = 0; index < leanTaskCount; ++index)
			{
				if (!s_leanKept[ index ])
					continue;
				leanVolumes.push_back(s_leanSlots[ index ]);
				if (index < dynamicTasks)
					++dynamicVolumes;
			}
			// counting up: the dynamic volumes, then the static ones; counting down: the static ones, then
			// the dynamic ones - the order of the walks below
			const unsigned volumeCount = (unsigned)leanVolumes.size();
			leanIncrement.resize(volumeCount);
			leanDecrement.resize(volumeCount);
			for (unsigned index = 0; index < volumeCount; ++index)
			{
				leanIncrement[index] = index;
				leanDecrement[index] = (index < volumeCount - dynamicVolumes) ? dynamicVolumes + index : index - (volumeCount - dynamicVolumes);
			}
			// (G232) in one walk where the seven low bits of the stencil are the volumes' own (more than 15 colours in the match)
			const UnsignedInt countMode = shadowWay() < SHADOWS_FROM_THE_SUN ? shadowWay() : 0;
			s_volumesInOneWalk = countMode == 1 && TheW3DShadowManager->getStencilShadowMask() == 0x80808080;
			Direct3D11_Set_Volume_Count( countMode == 1 && !s_volumesInOneWalk ? 0 : countMode );
			volumesLap(volumesAt, VT_GATHER);
			const Bool prepared = Direct3D11_Prepare_Stencil_Volumes(volumeCount ? &leanVolumes[0] : NULL, volumeCount);
			volumesLap(volumesAt, VT_PREPARE);
			if (prepared && Direct3D11_Draw_Stencil_Volumes(volumeCount ? &leanIncrement[0] : NULL, volumeCount))
			{
				lean = TRUE;
				numRenderedShadows += dynamicTasks + staticTasks;
				// change the stencil op to decrement, and invert the volumes' faces, as below
				DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILPASS,  D3DSTENCILOP_DECRSAT);
				DX8Wrapper::Set_DX8_Render_State(D3DRS_CULLMODE,D3DCULL_CCW);
				Direct3D11_Draw_Stencil_Volumes(volumeCount ? &leanDecrement[0] : NULL, volumeCount);
			}
			volumesLap(volumesAt, VT_DRAW);
			logSlowVolumes((Int)s_planShadows.size(), dynamicTasks, staticTasks);		// (G210)
		}

		if (!lean)
		{
			{
				/* D3D: submit the dynamic volumes the pass above accumulated.  They do not have to wait
					 in the static queue - they all share one vertex buffer - so they go out here.

					 addDynamicShadowTask prepends, so this walk is reverse creation order.  That is the
					 same order the decrement pass further down already walks the list in, and it is
					 decided by the list alone, never by the order the CPU pass happened to run in -
					 which is what step 2 needs before it can put that pass on more than one thread. */
				USE_PERF_TIMER(shadowVolumeSubmit)
				for( shadowDynamicTask = m_dynamicShadowVolumesToRender; shadowDynamicTask;
						 shadowDynamicTask = (W3DVolumetricShadowRenderTask *)shadowDynamicTask->m_nextTask )
				{
					shadowDynamicTask->m_parentShadow->RenderVolume( shadowDynamicTask->m_meshIndex,
																													shadowDynamicTask->m_lightIndex );
					numRenderedShadows++;
				}
			}

			// Set vertex format to that used by static shadow volumes
			DX8Wrapper::Set_Vertex_Format(W3DBufferManager::getDX8Format(W3DBufferManager::VBM_FVF_XYZ));

			//Empty queue of static shadow volumes to render.
			for (nextVb=TheW3DBufferManager->getNextVertexBuffer(NULL,W3DBufferManager::VBM_FVF_XYZ);nextVb != NULL; nextVb=TheW3DBufferManager->getNextVertexBuffer(nextVb,W3DBufferManager::VBM_FVF_XYZ))
			{
				nextTask=(W3DVolumetricShadowRenderTask *)nextVb->m_renderTaskList;
				while (nextTask)
				{
					nextTask->m_parentShadow->RenderVolume(nextTask->m_meshIndex,nextTask->m_lightIndex);
					nextTask=(W3DVolumetricShadowRenderTask *)nextTask->m_nextTask;
					numRenderedShadows++;
				}
			}

			// change the stencil op to decrement
			DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILPASS,  D3DSTENCILOP_DECRSAT);

			//
			// invert normals of shadow volumes so we can decrement in the
			// stencil buffer and render
			//

			DX8Wrapper::Set_DX8_Render_State(D3DRS_CULLMODE,D3DCULL_CCW);

			for (nextVb=TheW3DBufferManager->getNextVertexBuffer(NULL,W3DBufferManager::VBM_FVF_XYZ);nextVb != NULL; nextVb=TheW3DBufferManager->getNextVertexBuffer(nextVb,W3DBufferManager::VBM_FVF_XYZ))
			{
				nextTask=(W3DVolumetricShadowRenderTask *)nextVb->m_renderTaskList;
				while (nextTask)
				{
					nextTask->m_parentShadow->RenderVolume(nextTask->m_meshIndex,nextTask->m_lightIndex);
					nextTask=(W3DVolumetricShadowRenderTask *)nextTask->m_nextTask;
				}
			}

			DX8Wrapper::Set_Vertex_Format(SHADOW_DYNAMIC_VOLUME_FVF);
			//flush any dynamic shadow volumes
			shadowDynamicTask=m_dynamicShadowVolumesToRender;
			while (shadowDynamicTask)
			{	//dynamic shadow columes don't need to wait in queue since they
				//all use the same vertex buffer.  Flush them ASAP.
				shadowDynamicTask->m_parentShadow->RenderVolume(shadowDynamicTask->m_meshIndex,shadowDynamicTask->m_lightIndex);
				shadowDynamicTask=(W3DVolumetricShadowRenderTask *)shadowDynamicTask->m_nextTask;
			}

		}

		//Reset all render tasks for next frame.
		for (nextVb=TheW3DBufferManager->getNextVertexBuffer(NULL,W3DBufferManager::VBM_FVF_XYZ);nextVb != NULL; nextVb=TheW3DBufferManager->getNextVertexBuffer(nextVb,W3DBufferManager::VBM_FVF_XYZ))
		{
			nextVb->m_renderTaskList=NULL;
		}

		DX8Wrapper::Set_DX8_Render_State(D3DRS_CULLMODE,D3DCULL_CW);
//		DX8Wrapper::Set_DX8_Render_State(D3DRS_ZBIAS,0);	///@todo: See if this helps or makes things worse.
		//DX8Wrapper::Set_DX8_Render_State(D3DRS_FILLMODE,D3DFILL_SOLID);


		if (oldColorWriteEnable != 0x12345678)
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,oldColorWriteEnable);

		//
		// render the big transparent square of shadows in the stencil buffer
		// to the screen
		//
///@todo: Put this check back in after water is fixed so it doesn't require shadow rendering to fix alpha.
//		if (numRenderedShadows)
			if (!lean)
				s_volumesInOneWalk = FALSE;		// (G232) drawn one by one, in two walks
			renderStencilShadows();
			s_volumesInOneWalk = FALSE;

		DX8Wrapper::Set_DX8_Render_State(D3DRS_SHADEMODE, D3DSHADE_GOURAUD);
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHABLENDENABLE , FALSE);
		DX8Wrapper::Set_DX8_Render_State(D3DRS_LIGHTING, FALSE);

		DX8Wrapper::Invalidate_Cached_Render_States();
	}
	else
	if (forceStencilFill)
	{	//no shadows to render, but still need to fill stencil buffer
		//for other effects.

		//Set W3D to some known state
		VertexMaterialClass *vmat=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
		DX8Wrapper::Set_Material(vmat);
		REF_PTR_RELEASE(vmat);
		DX8Wrapper::Set_Shader(ShaderClass::_PresetOpaqueShader);
		DX8Wrapper::Set_Texture(0,NULL);
		DX8Wrapper::Apply_Render_State_Changes();	//force update of view and projection matrices

		renderStencilShadows();

		DX8Wrapper::Invalidate_Cached_Render_States();
	}

}  // end RenderShadows

/** This class will manage shadow geometry for each render object.  Shadow geometry may
be the same as render geometry but doesn't need to be.  This allows lower LOD versions of
the geometry to be used in shadow calculations.  Shadow geometry also keeps extended vertex
connectivity information that's not used during rendering.
*/
class W3DShadowGeometryManager
{
public:
	W3DShadowGeometryManager(void);
	~W3DShadowGeometryManager(void);

	int			 		Load_Geom(RenderObjClass *robj, const char *name);
	W3DShadowGeometry *		Get_Geom(const char * name);
	W3DShadowGeometry *		Peek_Geom(const char * name);
	Bool					Add_Geom(W3DShadowGeometry *new_anim);
	void			 		Free_All_Geoms(void);

	void					Register_Missing( const char * name );
	Bool					Is_Missing( const char * name );
	void					Reset_Missing( void );

private:

	HashTableClass	*	GeomPtrTable;
	HashTableClass	*	MissingGeomTable;

	friend	class		W3DShadowGeometryManagerIterator;
};

/*
** An Iterator to get to all loaded W3DShadowGeometries in a W3DShadowGeometryManager
*/
class W3DShadowGeometryManagerIterator : public HashTableIteratorClass {
public:
	W3DShadowGeometryManagerIterator( W3DShadowGeometryManager & manager ) : HashTableIteratorClass( *manager.GeomPtrTable ) {}
	W3DShadowGeometry * Get_Current_Geom( void );
};

/** Used to cause a rebuild of all shadow volumes*/
void W3DVolumetricShadowManager::invalidateCachedLightPositions(void)
{
	dropBegunShadows();		// (G233)

	if (!m_shadowList)
		return;	//there are no shadows to render.

	W3DVolumetricShadow *shadow;
	Vector3 vec(0,0,0);

	// step through each of our shadows and update previous light position.
	for( shadow = m_shadowList; shadow; shadow = shadow->m_next )
	{
		for(Int i = 0; i < MAX_SHADOW_LIGHTS; i++ )
		{
			for (Int meshIndex=0; meshIndex<MAX_SHADOW_CASTER_MESHES; meshIndex++)
			{
				shadow->setLightPosHistory(i,meshIndex,vec);
			}
		}
	}  // end for
}

// W3DVolumetricShadowManager =============================================================
// ============================================================================
W3DVolumetricShadowManager::W3DVolumetricShadowManager( void )
{

	m_shadowList = NULL;
	m_shadowHoles = 0;
	m_begun = FALSE;
	m_begunFromSun = FALSE;
	m_begunPicture = 0;
	m_dynamicShadowVolumesToRender = NULL;

	m_W3DShadowGeometryManager = NEW W3DShadowGeometryManager;

	TheW3DBufferManager = NEW W3DBufferManager;

}  // end ShadowManager

// ~W3DVolumetricShadowManager ============================================================
// ============================================================================
W3DVolumetricShadowManager::~W3DVolumetricShadowManager( void )
{
	ReleaseResources();
	W3DVolumetricShadow::releaseSkinScratch();
	delete m_W3DShadowGeometryManager;
	m_W3DShadowGeometryManager = NULL;
	delete TheW3DBufferManager;
	TheW3DBufferManager=NULL;

	//all shadows should be freed up at this point but check anyway
	assert(m_shadowList==NULL);

}  // end ~W3DVolumetricShadowManager

/** Releases all W3D/D3D assets before a reset.. */
void W3DVolumetricShadowManager::ReleaseResources(void)
{
	dropBegunShadows();		// (G233)
	if (shadowIndexBufferD3D)
		shadowIndexBufferD3D->Release();
	if (shadowVertexBufferD3D)
		shadowVertexBufferD3D->Release();
	shadowIndexBufferD3D=NULL;
	shadowVertexBufferD3D=NULL;
	delete shadowIndexTwin;
	delete shadowVertexTwin;
	shadowIndexTwin=NULL;
	shadowVertexTwin=NULL;
	if (TheW3DBufferManager)
	{	TheW3DBufferManager->ReleaseResources();
		invalidateCachedLightPositions();	//vertex buffers need to be refilled.
	}
}

/** (Re)allocates all W3D/D3D assets after a reset.. */
Bool W3DVolumetricShadowManager::ReAcquireResources(void)
{
	ReleaseResources();

	LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();

	DEBUG_ASSERTCRASH(m_pDev, ("Trying to ReAquireResources on W3DVolumetricShadowManager without device"));

	// Logged for the reason W3DProjectedShadowManager::ReAcquireResources gives.
	RenderResult hr = m_pDev->CreateIndexBuffer
	(
		SHADOW_INDEX_SIZE*sizeof(WORD),
		D3DUSAGE_WRITEONLY|D3DUSAGE_DYNAMIC,
		D3DFMT_INDEX16,
		D3DPOOL_DEFAULT,
		&shadowIndexBufferD3D,
		NULL	// pSharedHandle, D3D9's extra parameter, reserved and always null
	);
	if (Render_Failed(hr))
	{
		DEBUG_LOG(("SHADOW VOLUME BUFFERS: index buffer refused, 0x%08X, cooperative level 0x%08X\n",
			(UnsignedInt)hr, (UnsignedInt)m_pDev->TestCooperativeLevel()));
		return FALSE;
	}

	shadowIndexTwin = Direct3D11_Twin_Index_Buffer(SHADOW_INDEX_SIZE*sizeof(WORD), true);

	if (shadowVertexBufferD3D == NULL)
	{	// Create vertex buffer

		hr = m_pDev->CreateVertexBuffer
		(
			SHADOW_VERTEX_SIZE*sizeof(SHADOW_DYNAMIC_VOLUME_VERTEX),
			D3DUSAGE_WRITEONLY|D3DUSAGE_DYNAMIC,
			0,
			D3DPOOL_DEFAULT,
			&shadowVertexBufferD3D,
			NULL	// pSharedHandle, D3D9's extra parameter, reserved and always null
		);
		if (Render_Failed(hr))
		{
			DEBUG_LOG(("SHADOW VOLUME BUFFERS: vertex buffer refused, 0x%08X, cooperative level 0x%08X\n",
				(UnsignedInt)hr, (UnsignedInt)m_pDev->TestCooperativeLevel()));
			return FALSE;
		}

		shadowVertexTwin = Direct3D11_Twin_Vertex_Buffer(
			SHADOW_VERTEX_SIZE*sizeof(SHADOW_DYNAMIC_VOLUME_VERTEX), true);
	}

	if (TheW3DBufferManager)
		if (!TheW3DBufferManager->ReAcquireResources())
			return FALSE;

	return TRUE;
}

// Init =======================================================================
// User called initialization
// ============================================================================
Bool W3DVolumetricShadowManager::init( void )
{
	return TRUE;
}  // end Init

// Reset ======================================================================
// Reset our list of shadows to empty
// ============================================================================
void W3DVolumetricShadowManager::reset( void )
{
	dropBegunShadows();		// (G233)

	assert (m_shadowList == NULL);
	Direct3D11_Forget_Sun_Shapes();		// (G234) with the shapes they were made from
	m_W3DShadowGeometryManager->Free_All_Geoms();
	TheW3DBufferManager->freeAllBuffers();

}  // end Reset

// addShadow ==================================================================
// Add the shadows for this hierarchy to the shadow management for
// rendering.
// ============================================================================
W3DVolumetricShadow* W3DVolumetricShadowManager::addShadow(RenderObjClass *robj, Shadow::ShadowTypeInfo *shadowInfo, Drawable *draw)
{
	dropBegunShadows();		// (G233)
	if (!DX8Wrapper::Has_Stencil() || !robj || !TheGlobalData->m_useShadowVolumes)
		return NULL;	//right now we require a stencil buffer

	W3DShadowGeometry *sg=NULL;
	if (!robj)
		return NULL;	//must have a render object in order to read shadow geometry

	const char *name=robj->Get_Name();

	if (!name)
		return NULL;

	sg=m_W3DShadowGeometryManager->Get_Geom(name);

	if (sg==NULL)
	{	//did not find a cached copy of the shadow geometry, create a new one
		m_W3DShadowGeometryManager->Load_Geom(robj,name);
		//try loading again
		sg=m_W3DShadowGeometryManager->Get_Geom(name);
		if (sg==NULL)
			return NULL;	//could not create the shadow geometry
	}

	W3DVolumetricShadow *shadow = NEW W3DVolumetricShadow;	// poolify

	// sanity
	if( shadow == NULL )
		return NULL;

	shadow->setRenderObject(robj);
	shadow->SetGeometry(sg);
 	SphereClass sphere;
 	robj->Get_Obj_Space_Bounding_Sphere(sphere);
 	shadow->setRenderObjExtent(sphere.Radius*MAX_SHADOW_LENGTH_SCALE_FACTOR);

	/* Every aircraft EA shipped asks for ShadowSizeX = 89, a sun no lower than 89 degrees, so every
		 plane and helicopter cast its shadow straight down and towed it along underneath itself at any
		 height - while the tank beside it was lit by the map's real sun and threw its shadow off to the
		 side.  An aircraft takes the same sun as everything else now, so its shadow lands where the
		 sun puts it and slides out from under it as it climbs.  The floor only lifts a sun lower than
		 AIRCRAFT_MIN_SUN_ELEVATION, so a dusk map does not throw a Comanche's shadow across half the
		 screen. */
	const Real AIRCRAFT_MIN_SUN_ELEVATION = 30.0f;
	Drawable *owner = draw;
	if (owner == NULL && robj->Get_User_Data())
		owner = ((DrawableInfo *)robj->Get_User_Data())->m_drawable;

	Real sunElevation = shadowInfo->m_sizeX;
	if (owner && owner->isKindOf(KINDOF_AIRCRAFT) && sunElevation > AIRCRAFT_MIN_SUN_ELEVATION)
		sunElevation = AIRCRAFT_MIN_SUN_ELEVATION;

	Real sunElevationAngleTan = 0;
	if (sunElevation)
	{	//need to adjust sun elevation for this model in order to limit shadow length
		sunElevationAngleTan=tan(sunElevation/180.0f*PI);
	}
	shadow->setShadowLengthScale(sunElevationAngleTan);
	shadow->m_sunLengthScale = sunElevationAngleTan;		// (G236)

	if (!draw || !draw->isKindOf(KINDOF_IMMOBILE))
		shadow->setOptimalExtrusionPadding(SHADOW_EXTRUSION_BUFFER);
	else
		shadow->m_sunStands = TRUE;		// (G334)

	// add to our shadow list through the shadow next links
	shadow->m_next = m_shadowList;
	if (m_shadowList)
		m_shadowList->m_prev = shadow;
	m_shadowList = shadow;	
	shadow->m_slot = (Int)m_shadowSlots.size();
	m_shadowSlots.push_back(shadow);
	return shadow;
}

/** removeShadow ===========================================================
 Removes the shadows for this hierarchy from the shadow manger.  No further
 shadows from this caster will be rendered.
 ===========================================================================
*/
void W3DVolumetricShadowManager::removeShadow(W3DVolumetricShadow *shadow)
{
	dropBegunShadows();		// (G233)
	// (G144) it knows its neighbours and its slot; the walk from the head waited on every newer shadow of the battle
	const Int slot = shadow ? shadow->m_slot : -1;
	if (slot < 0 || slot >= (Int)m_shadowSlots.size() || m_shadowSlots[ slot ] != shadow)
		return;		// not in the list, as the walk found
	if (shadow->m_prev)
		shadow->m_prev->m_next = shadow->m_next;
	else
		m_shadowList = shadow->m_next;
	if (shadow->m_next)
		shadow->m_next->m_prev = shadow->m_prev;
	m_shadowSlots[ slot ] = NULL;
	++m_shadowHoles;
	delete shadow;

	// the empty slots closed up now and then, the order kept
	if (m_shadowHoles > 256 && m_shadowHoles * 4 > (Int)m_shadowSlots.size())
	{
		Int to = 0;
		for (Int from = 0; from < (Int)m_shadowSlots.size(); ++from)
		{
			W3DVolumetricShadow *kept = m_shadowSlots[ from ];
			if (!kept)
				continue;
			kept->m_slot = to;
			m_shadowSlots[ to++ ] = kept;
		}
		m_shadowSlots.resize(to);
		m_shadowHoles = 0;
	}
}

/** removeAllShadows ===========================================================
 Removes all shadows from the shadow manger.  No further
 shadows will be rendered.
 ===========================================================================
*/
void W3DVolumetricShadowManager::removeAllShadows(void)
{
	dropBegunShadows();		// (G233)
	W3DVolumetricShadow *cur_shadow=NULL;
	W3DVolumetricShadow *next_shadow=m_shadowList;
	m_shadowList = NULL;
	m_shadowSlots.clear();
	m_shadowHoles = 0;

	//search for this shadow
	for( cur_shadow = next_shadow; cur_shadow; cur_shadow = next_shadow )
	{
		next_shadow = cur_shadow->m_next;
		cur_shadow->m_next = NULL;
		delete cur_shadow;
	}  // end for
}

W3DShadowGeometryManager::W3DShadowGeometryManager(void) 
{
	// Create the hash tables
	GeomPtrTable = NEW HashTableClass( 2048 );
	MissingGeomTable = NEW HashTableClass( 2048 );
}

W3DShadowGeometryManager::~W3DShadowGeometryManager(void)
{
	Free_All_Geoms();

	delete GeomPtrTable;
	GeomPtrTable = NULL;

	delete MissingGeomTable;
	MissingGeomTable = NULL;
}

/** Release all loaded animations */
void W3DShadowGeometryManager::Free_All_Geoms(void)
{
	// Make an iterator, and release all ptrs
	W3DShadowGeometryManagerIterator it( *this );
	for( it.First(); !it.Is_Done(); it.Next() ) {
		W3DShadowGeometry *geom = it.Get_Current_Geom();
		geom->Release_Ref();
	}

	// Then clear the table
	GeomPtrTable->Reset();
}

/** Find animation in cache */
W3DShadowGeometry * W3DShadowGeometryManager::Peek_Geom(const char * name)
{
	return (W3DShadowGeometry*)GeomPtrTable->Find( name );
}

/** Get animation from cache and increment its reference count */
W3DShadowGeometry * W3DShadowGeometryManager::Get_Geom(const char * name)
{	
	W3DShadowGeometry * geom = Peek_Geom( name );
	if ( geom != NULL ) {
		geom->Add_Ref();
	}
	return geom;
}

/** Add animation to cache */
Bool W3DShadowGeometryManager::Add_Geom(W3DShadowGeometry *new_geom)
{
	WWASSERT (new_geom != NULL);

	// Increment the refcount on the new animation and add it to our table.
	new_geom->Add_Ref ();
	GeomPtrTable->Add( new_geom );

	return true;
}

/*
** An entry for a table of anims not found, so we can quickly determine their loss
*/
class MissingGeomClass : public HashableClass {

public:
	MissingGeomClass( const char * name ) : Name( name ) {}
	virtual	~MissingGeomClass( void ) {}

	virtual	const char * Get_Key( void )	{ return Name;	}

private:
	StringClass	Name;

};

/*
** Missing Geoms
**
** The idea here, allow the system to register which anims are determined to be missing
** so that if they are asked for again, we can quickly return NULL, without searching the
** disk again.
*/
void	W3DShadowGeometryManager::Register_Missing( const char * name )
{
	MissingGeomTable->Add( NEW MissingGeomClass( name ) );
}

Bool	W3DShadowGeometryManager::Is_Missing( const char * name )
{
	return ( MissingGeomTable->Find( name ) != NULL );
}

/** Create shadow geometry from a reference W3D RenderObject*/
int W3DShadowGeometryManager::Load_Geom(RenderObjClass *robj, const char *name)
{
	Bool res=FALSE;

	W3DShadowGeometry * newgeom = NEW W3DShadowGeometry;

	if (newgeom == NULL) {
		goto Error;
	}

	SET_REF_OWNER( newgeom );

	newgeom->Set_Name(name);

	switch (robj->Class_ID())
	{
		case RenderObjClass::CLASSID_HLOD:
			res=newgeom->initFromHLOD(robj);
			break;
		case RenderObjClass::CLASSID_MESH:
			res=newgeom->initFromMesh(robj);
			break;
		default:
			break;	//unknown render object type
	};

	if (res != TRUE)
	{	// load failed!
		newgeom->Release_Ref();
		//DEBUG_LOG(("****Shadow Volume Creation Failed on %s\n",name));
		goto Error;
	} else if (Peek_Geom(newgeom->Get_Name()) != NULL)
	{	// duplicate exists!
		newgeom->Release_Ref();	// Release the one we just loaded
		goto Error;
	} else
	{	Add_Geom( newgeom );
		newgeom->Release_Ref();
	}

	return 0;

Error:
	return 1;
}

/*
** Iterator converter from HashableClass to GrannyAnimClass
*/
W3DShadowGeometry * W3DShadowGeometryManagerIterator::Get_Current_Geom( void )	
{ 
	return (W3DShadowGeometry *)Get_Current(); 
}
