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

;////////////////////////////////////////////////////////////////////////////////
;//																																						 //
;//  (c) 2001-2003 Electronic Arts Inc.																				 //
;//																																						 //
;////////////////////////////////////////////////////////////////////////////////

// FILE: W3DTextureShadow.cpp ///////////////////////////////////////////////////////////
//
// Texture based shadow representation.
//
// Author: Mark Wilczynski, February 2002
//
//
///////////////////////////////////////////////////////////////////////////////

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "always.h"
#include <algorithm>
#include <functional>
#include <utility>
#include <vector>
#include "GameClient/View.h"
#include "WW3D2/camera.h"
#include "WW3D2/light.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/hlod.h"
#include "WW3D2/mesh.h"
#include "WW3D2/meshmdl.h"
#include "WW3D2/assetmgr.h"
#include "WW3D2/texproject.h"
#include "WW3D2/dx8renderer.h"
#include "WW3D2/ww3d.h"	// (G92g) WW3D::Get_Frame_Count for the DECAL PASS line
#include "Lib/BaseType.h"
#include "W3DDevice/GameClient/W3DGranny.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "d3dx9math.h"
#include "Common/GlobalData.h"
#include "Common/LogicThread.h"
#include "Common/JobSystem.h"		// (G250)
#include "Common/SideJobs.h"		// (G277)
#include "WW3D2/dx11runtime.h"		// (G250) TheDrawingAsBefore
#include "WW3D2/dx11twin.h"
#include "W3DDevice/GameClient/W3DProjectedShadow.h"
#include "WW3D2/statistics.h"
#include "Common/Debug.h"
#include "GameLogic/Object.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/TerrainLogic.h"
#include "GameClient/Drawable.h"
#include "W3DDevice/GameClient/Module/W3DModelDraw.h"
#include "W3DDevice/GameClient/W3DShadow.h"
#include "W3DDevice/GameClient/HeightMap.h"
#include "Platform/RenderTypes.h"

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

/** @todo: We're going to have a pool of a couple rendertargets to use
in rare cases when dynamic shadows need to be generated.  Maybe we can
even get away with a single one that gets used immediatly to render, then
recycled.  For most of the objects, we need to have a static texture that
is reused for all instances on the level.

Need to add support for loading textures from disk instead of generating them in
code.  Could allow for a single non-distinct blob to be used for everything.

Instead of projecting onto arbitrary geometry, could allow for terrain only.
Maybe project onto a deformed terrain patch that molds to trays/bibs.
*/

#define DEFAULT_RENDER_TARGET_WIDTH			512
#define DEFAULT_RENDER_TARGET_HEIGHT		512

W3DProjectedShadowManager *TheW3DProjectedShadowManager=NULL;	//global singleton
ProjectedShadowManager	*TheProjectedShadowManager;				//global singleton with simpler interface.
extern const FrustumClass *shadowCameraFrustum;	//defined in W3DShadow.
///@todo: Externs from volumetric shadow renderer - these need to be moved into W3DBufferManager
extern LPDIRECT3DVERTEXBUFFER9 shadowVertexBufferD3D;		///<D3D vertex buffer
extern LPDIRECT3DINDEXBUFFER9	shadowIndexBufferD3D;	///<D3D index buffer
extern int nShadowVertsInBuf;	//model vetices in vertex buffer
extern int nShadowStartBatchVertex;
extern int nShadowIndicesInBuf;	//model vetices in vertex buffer
extern int nShadowStartBatchIndex;
extern int SHADOW_VERTEX_SIZE;
extern int SHADOW_INDEX_SIZE;

//Bounding rectangle around rendered portion of terrain.
static Int drawEdgeX=0;
static Int drawEdgeY=0;
static Int drawStartX=0;
static Int drawStartY=0;

//Global streaming vertex buffer with x,y,z,u,v type.
struct SHADOW_DECAL_VERTEX	//vertex structure passed to D3D
{
		float x,y,z;
		UnsignedInt diffuse;
		float u,v;
}; 

#define SHADOW_DECAL_FVF	D3DFVF_XYZ|D3DFVF_TEX1|D3DFVF_DIFFUSE

LPDIRECT3DVERTEXBUFFER9 shadowDecalVertexBufferD3D=NULL;		///<D3D vertex buffer
LPDIRECT3DINDEXBUFFER9	shadowDecalIndexBufferD3D=NULL;	///<D3D index buffer

//The Direct3D 11 copies of the two above, and of the two the volumetric shadows own, which the
//terrain-projected pass borrows.  See W3DVolumetricShadow.cpp for why these are held by hand.
DX11BufferTwinClass *shadowDecalVertexTwin=NULL;
DX11BufferTwinClass *shadowDecalIndexTwin=NULL;
extern DX11BufferTwinClass *shadowVertexTwin;
extern DX11BufferTwinClass *shadowIndexTwin;
int nShadowDecalVertsInBuf=0;	//model vetices in vertex buffer
int nShadowDecalStartBatchVertex=0;
int nShadowDecalIndicesInBuf=0;	//model vetices in vertex buffer
int nShadowDecalStartBatchIndex=0;
int	nShadowDecalPolysInBatch=0;
int	nShadowDecalVertsInBatch=0;
//queueDecal lays the long axis of anything this high above the ground down the sun ray, and lets it
//grow to at most this many times the decal's own length doing it.
#define DECAL_AIRBORNE_HEIGHT 1.0f
#define DECAL_AIRBORNE_BLEND 10.0f
#define DECAL_MAX_STRETCH 4.0f
enum { SHADOW_DECAL_VERTEX_COUNT = 32768, SHADOW_DECAL_INDEX_COUNT = 65536 };	//what a batch holds
int SHADOW_DECAL_VERTEX_SIZE=SHADOW_DECAL_VERTEX_COUNT;
int SHADOW_DECAL_INDEX_SIZE=SHADOW_DECAL_INDEX_COUNT;
//(G250) what the buffers hold: a late picture's 900 decals are some 55,000 vertices and 250,000 indices, laid in one go
enum { SHADOW_DECAL_BUFFER_VERTICES = 131072, SHADOW_DECAL_BUFFER_INDICES = 524288 };

/* A batch of decals is written here and goes to the buffers in one lock when flushDecals draws it.
	 Locking the buffers once per decal, twice for each device, cost more than drawing them: a late
	 game puts a few hundred blobs and markers on the ground in a handful of batches.  The batch holds
	 the same vertices and indices the per-decal locks wrote, at the same places relative to its start,
	 so what is drawn does not change. */
static SHADOW_DECAL_VERTEX decalStageVertices[SHADOW_DECAL_VERTEX_COUNT];
static UnsignedShort decalStageIndices[SHADOW_DECAL_INDEX_COUNT];

/* (G92g) what the decal pass did this frame, for the DECAL PASS line: decals queued, batches drawn, and why a batch
	 was drawn (the texture or kind changed in the list, a gathered group ended, the batch was full) */
static Int s_decalQueued = 0, s_decalDraws = 0, s_decalFullFlushes = 0, s_decalVerts = 0, s_decalMaxVerts = 0;
static Int s_decalTypes[4] = { 0, 0, 0, 0 };	// plain, alpha, additive, other


class W3DShadowTexture;	//forward reference
class W3DShadowTextureManager;	//forward reference

/* (G250) The decals of a picture on the job pool.  A late picture has 900 of them, some 50,000 vertices and a quarter
	 of a million indices, which the main thread wrote into the stage above, a decal at a time, and copied from there.
	 While renderShadows has them laid by (s_layTogether), queueDecal only notes a decal and flushDecals ends a run of
	 one texture.  layDecals then has all of them worked out side by side (planDecal), gives out their places, has their
	 cells written side by side straight into the mapped buffers and draws the runs in their order: the same vertices
	 and the same triangles in the same order as before, and one mapping of each buffer instead of one a batch. */
struct DecalPatch
{
	Vector3 objPos;							//where the middle of the decal's picture lies
	Vector3 uVector, vVector;		//the picture's axes on the ground
	Real uOffset, vOffset;
	Real layerHeight;						//a bridge's height for a decal on one, nought on the ground
	Int startX, endX, startY, endY;	//the cells it covers, the map's border counted in
	Int borderSize;
	Int vertsPerRow;
	UnsignedInt diffuse;
	Int numVerts, numIndex;			//nought: none of it is on the drawn ground
	Int firstVertex, firstIndex;	//(layDecals) its place in the buffers
	Int firstInBatch;						//(layDecals) and its first vertex as the batch's indices count
};
struct DecalToLay
{
	W3DProjectedShadow *shadow;
	Bool sunCast;
};
struct DecalRun							//the decals from the last run's end to this one's, drawn with one texture
{
	W3DShadowTexture *texture;
	ShadowType type;
	Int end;
};
struct DecalBatch						//one draw of layDecals
{
	W3DShadowTexture *texture;
	ShadowType type;
	Int firstVertex, numVerts, firstIndex, numIndex;
};
static Bool s_layTogether = FALSE;
static std::vector< DecalToLay > s_decalsToLay;	//kept, so a picture allocates nothing
static std::vector< DecalPatch > s_decalPatches;
static std::vector< DecalRun > s_decalRuns;
static std::vector< DecalBatch > s_decalBatches;
static const Int DECALS_PER_CLAIM = 16;	//decals a helper takes at once


/** This class will manage shadow textures for each render object.  Shadow textures may
be based on render geometry but don't need to be.  This allows lower detail 'blob' textures
to be substituted to improve performance.*/
class W3DShadowTextureManager
{
public:
	W3DShadowTextureManager(void);
	~W3DShadowTextureManager(void);

	int			 		createTexture(RenderObjClass *robj, const char *name);
	W3DShadowTexture *		getTexture(const char * name);
	W3DShadowTexture *		peekTexture(const char * name);
	Bool					addTexture(W3DShadowTexture *new_texture);
	void			 		freeAllTextures(void);
	void					invalidateCachedLightPositions(void);

	void					registerMissing( const char * name );
	Bool					isMissing( const char * name );
	void					resetMissing( void );

private:

	HashTableClass	*	texturePtrTable;
	HashTableClass	*	missingTextureTable;

	friend	class		W3DShadowTextureManagerIterator;
};

class W3DShadowTexture : public RefCountClass, public	HashableClass
{

	public:

		W3DShadowTexture( void )
		{	m_lastLightPosition.Set(0,0,0); m_lastObjectOrientation.Make_Identity();
			m_shadowUV[0].Set(1.0f,0.0f,0.0f);	//u runs along world x axis
			m_shadowUV[1].Set(0.0f,-1.0f,0.0f);	//v runs along world -y axis
		}
		~W3DShadowTexture( void ) { REF_PTR_RELEASE(m_texture);}

		virtual	const char * Get_Key( void )	{ return m_namebuf;	}

		Int init (RenderObjClass *robj);

		const char *		Get_Name(void) const	{ return m_namebuf;}
		void				Set_Name(const char *name)
		{	memset(m_namebuf,0,sizeof(m_namebuf));	//pad with zero so always ends with null character.
			strncpy(m_namebuf,name,sizeof(m_namebuf)-1);
		}
		TextureClass	*getTexture(void)	{ return m_texture;}
		void					 setTexture(TextureClass *texture)	{m_texture = texture;}
		void					 setLightPosHistory(Vector3 &pos) {m_lastLightPosition=pos;}	///<updates the last position of light
		Vector3&			 getLightPosHistory(void) {return m_lastLightPosition;}
		void					 setObjectOrientationHistory(Matrix3x3 &mat) {m_lastObjectOrientation=mat;}	///<updates the last position of light
		Matrix3x3&			 getObjectOrientationHistory(void) {return m_lastObjectOrientation;}
		SphereClass&	 getBoundingSphere(void)	{return m_areaEffectSphere;}
		AABoxClass&		 getBoundingBox(void)		{return m_areaEffectBox;}
		void	 setBoundingSphere(SphereClass &sphere)	{m_areaEffectSphere=sphere;}
		void	 setBoundingBox(AABoxClass &box)		{m_areaEffectBox=box;}
		void	 updateBounds(Vector3 &lightPos, RenderObjClass *robj);	///<update extent of shadow
		void	 setDecalUVAxis(Vector3 &u, Vector3 &v)	{ m_shadowUV[0]=u; m_shadowUV[1]=v;}
		void	 getDecalUVAxis(Vector3 *u, Vector3 *v)	{ *u=m_shadowUV[0]; *v=m_shadowUV[1];}

	private:

		char m_namebuf[2*W3D_NAME_LEN];	///<name of model hierarchy

		TextureClass *m_texture; ///<texture holding the shadow for this renderobject
		Vector3		m_lastLightPosition;		///<position of light source at time of last texture update.
		Matrix3x3	m_lastObjectOrientation;	///<orientation of shadow casting object when texture was generated.
		AABoxClass	m_areaEffectBox;			///<boundary defining object-space volume affected by shadow.
		SphereClass	m_areaEffectSphere;			///<boundary defining object-space volume affected by shadow.
		Vector3		m_shadowUV[2];		///world-space vectors defining the u and v texture coordinate axis.
};

/*
** An Iterator to get to all loaded W3DShadowGeometries in a W3DShadowGeometryManager
*/
class W3DShadowTextureManagerIterator : public HashTableIteratorClass {
public:
	W3DShadowTextureManagerIterator( W3DShadowTextureManager & manager ) : HashTableIteratorClass( *manager.texturePtrTable ) {}
	W3DShadowTexture * getCurrentTexture( void ) { 	return (W3DShadowTexture *)Get_Current();}
};


/******************** Start of W3DProjectedShadowManager implementation ***********************/
W3DProjectedShadowManager::W3DProjectedShadowManager(void)
{
	m_shadowList = NULL;
	m_decalList = NULL;
	m_numDecalShadows = 0;
	m_numProjectionShadows  = 0;
	m_W3DShadowTextureManager = NULL;
	m_shadowCamera = NULL;
	m_shadowContext= NULL;
}

W3DProjectedShadowManager::~W3DProjectedShadowManager(void)
{

	ReleaseResources();
	m_dynamicRenderTarget = NULL;
	m_renderTargetHasAlpha = FALSE;
	delete m_shadowContext;
	REF_PTR_RELEASE(m_shadowCamera);
	delete m_W3DShadowTextureManager;
	m_W3DShadowTextureManager = NULL;

	//all shadows should be freed up at this point but check anyway
	DEBUG_ASSERTCRASH(m_shadowList == NULL, ("Destroy of non-empty projected shadow list"));
	DEBUG_ASSERTCRASH(m_decalList == NULL, ("Destroy of non-empty projected decal list"));
}

void W3DProjectedShadowManager::reset( void )
{
	dropBegunDecals();		// (G277)

	DEBUG_ASSERTCRASH(m_shadowList == NULL, ("Reset of non-empty projected shadow list"));
	DEBUG_ASSERTCRASH(m_decalList == NULL, ("Reset of non-empty projected decal list"));

	m_W3DShadowTextureManager->freeAllTextures();

}  // end Reset

Bool W3DProjectedShadowManager::init( void )
{
	m_W3DShadowTextureManager = NEW W3DShadowTextureManager;
	m_shadowCamera = NEW_REF( CameraClass, () );
	m_shadowContext= NEW SpecialRenderInfoClass(*m_shadowCamera,SpecialRenderInfoClass::RENDER_SHADOW);
	m_shadowContext->light_environment = &m_shadowLightEnv;

	return TRUE;
}


Bool W3DProjectedShadowManager::ReAcquireResources(void)
{
	//grab assets which don't survive a device reset and need
	//to be present for duration of game.

	///@todo: We should allocate our render target pool here.

	DEBUG_ASSERTCRASH(m_dynamicRenderTarget == NULL, ("Acquire of existing shadow render target"));

	m_renderTargetHasAlpha=TRUE;
	if ((m_dynamicRenderTarget=DX8Wrapper::Create_Render_Target (DEFAULT_RENDER_TARGET_WIDTH, DEFAULT_RENDER_TARGET_HEIGHT, WW3D_FORMAT_A8R8G8B8)) == NULL)
	{
			m_renderTargetHasAlpha=FALSE;

			//failed to get a render target with alpha.
			//try again without.
			m_dynamicRenderTarget=DX8Wrapper::Create_Render_Target (DEFAULT_RENDER_TARGET_WIDTH, DEFAULT_RENDER_TARGET_HEIGHT);
	}

	LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();

	DEBUG_ASSERTCRASH(m_pDev, ("Trying to ReAquireResources on W3DProjectedShadowManager without device"));
	DEBUG_ASSERTCRASH(shadowDecalIndexBufferD3D == NULL && shadowDecalIndexBufferD3D == NULL, ("ReAquireResources not released in W3DProjectedShadowManager"));

	//The result is logged because a failure here is what leaves the decal buffers null after a reset,
	//and which of lost device, video memory or a refused call it was is not something the code can
	//tell afterwards.
	RenderResult hr = m_pDev->CreateIndexBuffer
	(
		SHADOW_DECAL_BUFFER_INDICES*sizeof(WORD),
		D3DUSAGE_WRITEONLY|D3DUSAGE_DYNAMIC,
		D3DFMT_INDEX16,
		D3DPOOL_DEFAULT,
		&shadowDecalIndexBufferD3D,
		NULL	// pSharedHandle, D3D9's extra parameter, reserved and always null
	);
	if (Render_Failed(hr))
	{
		DEBUG_LOG(("SHADOW DECAL BUFFERS: index buffer refused, 0x%08X, cooperative level 0x%08X\n",
			(UnsignedInt)hr, (UnsignedInt)m_pDev->TestCooperativeLevel()));
		return FALSE;
	}

	shadowDecalIndexTwin = Direct3D11_Twin_Index_Buffer(SHADOW_DECAL_BUFFER_INDICES*sizeof(WORD), true);

	if (shadowDecalVertexBufferD3D == NULL)
	{	// Create vertex buffer

		hr = m_pDev->CreateVertexBuffer
		(
			SHADOW_DECAL_BUFFER_VERTICES*sizeof(SHADOW_DECAL_VERTEX),
			D3DUSAGE_WRITEONLY|D3DUSAGE_DYNAMIC,
			0,
			D3DPOOL_DEFAULT,
			&shadowDecalVertexBufferD3D,
			NULL	// pSharedHandle, D3D9's extra parameter, reserved and always null
		);
		if (Render_Failed(hr))
		{
			DEBUG_LOG(("SHADOW DECAL BUFFERS: vertex buffer refused, 0x%08X, cooperative level 0x%08X\n",
				(UnsignedInt)hr, (UnsignedInt)m_pDev->TestCooperativeLevel()));
			return FALSE;
		}

		shadowDecalVertexTwin = Direct3D11_Twin_Vertex_Buffer(
			SHADOW_DECAL_BUFFER_VERTICES*sizeof(SHADOW_DECAL_VERTEX), true);
	}

	return TRUE;
}

void W3DProjectedShadowManager::ReleaseResources(void)
{
	dropBegunDecals();		// (G277)
	invalidateCachedLightPositions();	//textures need to be updated
	REF_PTR_RELEASE(m_dynamicRenderTarget);	//need to create a new render target
	if (shadowDecalIndexBufferD3D)
		shadowDecalIndexBufferD3D->Release();
	if (shadowDecalVertexBufferD3D)
		shadowDecalVertexBufferD3D->Release();
	shadowDecalIndexBufferD3D=NULL;
	shadowDecalVertexBufferD3D=NULL;
	delete shadowDecalIndexTwin;
	delete shadowDecalVertexTwin;
	shadowDecalIndexTwin=NULL;
	shadowDecalVertexTwin=NULL;
}

void W3DProjectedShadowManager::invalidateCachedLightPositions(void)
{
	m_W3DShadowTextureManager->invalidateCachedLightPositions();
}

void W3DProjectedShadowManager::updateRenderTargetTextures(void)
{
	///@todo: Don't update texture for shadows that can't be seen!!

	W3DProjectedShadow *shadow;
	if (!m_shadowList)
		return;	//there are no shadows to render.

	if (!TheGlobalData->m_useShadowDecals)
		return;

	if (m_numProjectionShadows)
	for( shadow = m_shadowList; shadow; shadow = shadow->m_next )
	{	//decals don't need any updates on a per-frame basis since
		//the image never changes.
		if (shadow->m_type != SHADOW_DECAL) 
			shadow->update();
	}
}

///Renders shadow on part of terrain covered by world-space bounding box.
Int W3DProjectedShadowManager::renderProjectedTerrainShadow(W3DProjectedShadow *shadow, AABoxClass &box)
{
	static	Matrix4x4 mWorld(true);	//initialize to identity matrix
	struct SHADOW_VOLUME_VERTEX	//vertex structure passed to D3D
	{
		float x,y,z;
	}; 

	Int i,j,k;
	UnsignedByte alpha[4];
	float UA[4], VA[4];
	Bool flipForBlend;


	#define SHADOW_VOLUME_FVF	D3DFVF_XYZ

	if (TheTerrainRenderObject)
	{
		WorldHeightMap *hmap=TheTerrainRenderObject->getMap();

		//Find size of heightmap sub-rectangle affected by shadow
		Real cx=box.Center.X;
		Real cy=box.Center.Y;
		Real dx=box.Extent.X;
		Real dy=box.Extent.Y;
		Real mapScaleInv=1.0f/MAP_XY_FACTOR;
		SHADOW_VOLUME_VERTEX* pvVertices;
		UnsignedShort *pvIndices;
		LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();

		if (!m_pDev)	return 0;

		//the volumetric manager's streaming buffers, null when its ReAcquireResources was refused (see queueDecal)
		if (shadowVertexBufferD3D == NULL || shadowIndexBufferD3D == NULL)	return 0;

		//Get terrain cell index for area with shadow
		Int startX=REAL_TO_INT_FLOOR(((cx - dx)*mapScaleInv));
		Int endX=REAL_TO_INT_CEIL(((cx + dx)*mapScaleInv));
		Int	startY=REAL_TO_INT_FLOOR(((cy - dy)*mapScaleInv));
		Int endY=REAL_TO_INT_CEIL(((cy + dy)*mapScaleInv));

		//clip bounds to extents of heightmap
		startX = __max(startX,0);
		endX = __min(endX,hmap->getXExtent()-1);
		startY = __max(startY,0);
		endY = __min(endY,hmap->getYExtent()-1);

		Int vertsPerRow=endX - startX+1;	//number of cells +1
		Int vertsPerColumn=endY-startY+1;	//number of cells +1

		if (vertsPerRow == 1 || vertsPerColumn == 1)
			return 0;	//nothing to render

		Int numVerts = vertsPerRow *vertsPerColumn;	//number of terrain vertices

		DX11BufferLockClass vertexLock;
		const UnsignedInt vertexStride = sizeof(SHADOW_VOLUME_VERTEX);
		UnsignedInt vertexOffset;
		UnsignedInt vertexFlags;
		if (nShadowVertsInBuf > (SHADOW_VERTEX_SIZE-numVerts))	//check if room for model verts
		{	//flush the buffer by drawing the contents and re-locking again
			vertexOffset=0;
			vertexFlags=D3DLOCK_DISCARD;
			if (shadowVertexBufferD3D->Lock(0,numVerts*vertexStride,(void**)&pvVertices,D3DLOCK_DISCARD) != D3D_OK)
				return 0;
			nShadowVertsInBuf=0;
			nShadowStartBatchVertex=0;
		}
		else
		{	vertexOffset=nShadowVertsInBuf*vertexStride;
			vertexFlags=D3DLOCK_NOOVERWRITE;
			if (shadowVertexBufferD3D->Lock(vertexOffset,numVerts*vertexStride, (void**)&pvVertices,D3DLOCK_NOOVERWRITE) != D3D_OK)
				return 0;
		}

		void *vertexTarget = vertexLock.Begin(shadowVertexTwin, pvVertices, vertexOffset,
			numVerts*vertexStride, vertexFlags);
		if (vertexTarget != NULL)
			pvVertices = (SHADOW_VOLUME_VERTEX *)vertexTarget;

		if(pvVertices)
		{
			//insert each cell's bottom/left edge vertex
			for (j=startY; j <= endY; j++)
			{
				float ycoord = (float)j * MAP_XY_FACTOR;

				for (i=startX; i <= endX; i++)
				{	
					pvVertices->x=(float)i*MAP_XY_FACTOR;
					pvVertices->y=ycoord;
					pvVertices->z=(float)hmap->getHeight(i,j)*MAP_HEIGHT_SCALE;
					pvVertices++;
				}
			}
		}

		vertexLock.End();
		shadowVertexBufferD3D->Unlock();

		Int numIndex=(endX - startX) * (endY-startY)*6;	//6 indices per terrain cell (2 triangles).

		DX11BufferLockClass indexLock;
		UnsignedInt indexOffset;
		UnsignedInt indexFlags;
		if (nShadowIndicesInBuf > (SHADOW_INDEX_SIZE-numIndex))	//check if room for model verts
		{	//flush the buffer by drawing the contents and re-locking again
			indexOffset=0;
			indexFlags=D3DLOCK_DISCARD;
			if (shadowIndexBufferD3D->Lock(0,numIndex*sizeof(short),(void**)&pvIndices,D3DLOCK_DISCARD) != D3D_OK)
				return 0;
			nShadowIndicesInBuf=0;
			nShadowStartBatchIndex=0;
		}
		else
		{	indexOffset=nShadowIndicesInBuf*sizeof(short);
			indexFlags=D3DLOCK_NOOVERWRITE;
			if (shadowIndexBufferD3D->Lock(indexOffset,numIndex*sizeof(short), (void**)&pvIndices,D3DLOCK_NOOVERWRITE) != D3D_OK)
				return 0;
		}

		void *indexTarget = indexLock.Begin(shadowIndexTwin, pvIndices, indexOffset,
			numIndex*sizeof(short), indexFlags);
		if (indexTarget != NULL)
			pvIndices = (UnsignedShort *)indexTarget;

		if(pvIndices)
		{		//fill each cell's vertex indices
				Int rowStart;
				for (j=startY,rowStart=0; j<endY; j++,rowStart+=vertsPerRow)
				{
					for (i=rowStart,k=startX; k<endX; i++,k++)
					{	///@todo: Fix this to deal with flipped triangles
						hmap->getAlphaUVData(k, j, UA, VA, alpha, &flipForBlend, false);
/*						if (flipForBlend)
						{	pvIndices[0]=i;
							pvIndices[1]=i+1;
							pvIndices[2]=i+vertsPerRow;
							pvIndices[3]=i+vertsPerRow;
							pvIndices[4]=i+1;
							pvIndices[5]=i+vertsPerRow+1;
						}
						else
						{	pvIndices[0]=i+vertsPerRow;
							pvIndices[4]=pvIndices[1]=i;
							pvIndices[3]=pvIndices[2]=i+vertsPerRow+1;
							pvIndices[5]=i+1;
						}*/
						///@todo: fix the winding order in heightmap to be in strip order like above!
						if (flipForBlend)
						{	pvIndices[0]=i+1;
							pvIndices[1]=i+vertsPerRow;
							pvIndices[2]=i;
							pvIndices[3]=i+1;
							pvIndices[4]=i+1+vertsPerRow;
							pvIndices[5]=i+vertsPerRow;
						}
						else
						{	pvIndices[0]=i;
							pvIndices[1]=i+1+vertsPerRow;
							pvIndices[2]=i+vertsPerRow;
							pvIndices[3]=i;
							pvIndices[4]=i+1;
							pvIndices[5]=i+1+vertsPerRow;
						}
						pvIndices += 6;
					}
				}
		}

		indexLock.End();
		shadowIndexBufferD3D->Unlock();

		// D3D9 takes the base vertex index on the draw call, not here.
		m_pDev->SetIndices(shadowIndexBufferD3D);
		Direct3D11_Mirror_Indices(shadowIndexTwin);

		DX8Wrapper::_Set_DX8_Transform_Now(D3DTS_WORLD,(const D3DMATRIX *)&mWorld);	// (2026-11-25) the wrapper keeps the device\'s transforms (dx8wrapper.h, D3D9Transforms)
		Direct3D11_Mirror_Transform(D3DTS_WORLD,(const float *)&mWorld);

		m_pDev->SetStreamSource(0,shadowVertexBufferD3D,0,vertexStride);
		Direct3D11_Mirror_Stream_Source(shadowVertexTwin, vertexStride, 0);
		DX8Wrapper::Set_Vertex_Format(SHADOW_VOLUME_FVF);

		Int numPolys = (endX - startX)*(endY - startY)*2;	//2 triangles per cell

		DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHATESTENABLE, TRUE);	//should reject background pixels
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILENABLE, TRUE );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILFUNC,     D3DCMP_ALWAYS );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILREF,      0x1 );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILMASK,     0xffffffff );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILWRITEMASK,0xffffffff );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILFAIL,  D3DSTENCILOP_KEEP );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILPASS,  D3DSTENCILOP_INCR );

		DX8Wrapper::Set_DX8_Render_State( D3DRS_LIGHTING, FALSE);
		DX8Wrapper::Set_DX8_Render_State( D3DRS_SRCBLEND,  D3DBLEND_DESTCOLOR);
		DX8Wrapper::Set_DX8_Render_State( D3DRS_DESTBLEND, D3DBLEND_ZERO );


		if (DX8Wrapper::_Is_Triangle_Draw_Enabled())
		{
			Debug_Statistics::Record_DX8_Polys_And_Vertices(numPolys,numVerts,ShaderClass::_PresetOpaqueShader);
			if (!Direct3D11_Present_Is_Enabled())
				m_pDev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,nShadowStartBatchVertex,0,numVerts,nShadowStartBatchIndex,numPolys);
			Direct3D11_Draw_Indexed_Triangles(numIndex,nShadowStartBatchIndex,nShadowStartBatchVertex);
		}

		DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHATESTENABLE, FALSE);	//should reject background pixels
		DX8Wrapper::Set_DX8_Render_State( D3DRS_STENCILENABLE, FALSE );
		DX8Wrapper::Set_DX8_Render_State( D3DRS_LIGHTING, TRUE);

		nShadowVertsInBuf += numVerts;
		nShadowStartBatchVertex=nShadowVertsInBuf;

		nShadowIndicesInBuf += numIndex;
		nShadowStartBatchIndex=nShadowIndicesInBuf;
		return 1;
	}
	return 0;
}

#if 0

TextureClass *snow=NULL;
TextureClass *grass=NULL;
TextureClass *ground=NULL;

#define V_COUNT  (4*4)	//4 vertices per cell
#define I_COUNT  (4*6)	//6 indices per cell
#define TILE_HEIGHT	10.1f
#define TILE_DIFFUSE 0x00b4b0a5

enum BlendDirection
{	B_A,	//visible on all sides
	B_R,	//visible on right
	B_L,	//visible on left
	B_T,	//visible on top
	B_B,	//visble on bottom
	B_TL,	//visible on top/left
	B_BR,	//visible on bottom/right
	B_TR,	//visible on top/right 
	B_BL	//visilbe on bottom/left
};

//Vertex alpha values for each blend direction assuming tile vertices
//start at top left corner and continue counter-clockwise
UnsignedInt BDToVA[9][4]=
{
	{0xff000000,0xff000000,0xff000000,0xff000000},
	{0,0,0xff000000,0xff000000},
	{0xff000000,0xff000000,0,0},
	{0xff000000,0,0,0xff000000},
	{0,0xff000000,0xff000000,0},
	{0xff000000,0,0,0},
	{0,0,0xff000000,0},
	{0,0,0,0xff000000},
	{0,0xff000000,0,0}
};

static void RenderVBTile(TextureClass *text, Real ox, Real oy, Real ou, Real ov, BlendDirection bd=B_A)
{
	DynamicVBAccessClass vb_access(BUFFER_TYPE_DYNAMIC_DX8,DX8_FVF_XYZNDUV2,4);
	DynamicIBAccessClass ib_access(BUFFER_TYPE_DYNAMIC_DX8,6);

	DynamicVBAccessClass::WriteLockClass lock(&vb_access);
	VertexFormatXYZNDUV2* vb= lock.Get_Formatted_Vertex_Array();
	DynamicIBAccessClass::WriteLockClass lockib(&ib_access);
	if (!vb) return;

	UnsignedShort *ib=lockib.Get_Index_Array();

	vb->x=ox;	 
	vb->y=oy;
	vb->z=TILE_HEIGHT;
	vb->diffuse=TILE_DIFFUSE|BDToVA[bd][0];
	vb->u1=ou;
	vb->v1=ov;
	vb++;

	vb->x=ox;	 
	vb->y=oy-10.0f;
	vb->z=TILE_HEIGHT;
	vb->diffuse=TILE_DIFFUSE|BDToVA[bd][1];
	vb->u1=ou;
	vb->v1=ov+0.25f;
	vb++;

	vb->x=ox+10.0f;	 
	vb->y=oy-10.0f;
	vb->z=TILE_HEIGHT;
	vb->diffuse=TILE_DIFFUSE|BDToVA[bd][2];
	vb->u1=ou+0.25f;
	vb->v1=ov+0.25f;
	vb++;

	vb->x=ox+10.0f;	 
	vb->y=oy;
	vb->z=TILE_HEIGHT;
	vb->diffuse=TILE_DIFFUSE|BDToVA[bd][3];
	vb->u1=ou+0.25f;
	vb->v1=ov;
	vb++;

	ib[0]=0;
	ib[1]=1;
	ib[2]=3;
	ib[3]=3;
	ib[4]=1;
	ib[5]=2;

	if (bd == B_TR || bd == B_BL)
	{	//need to flip triangles so alpha gradient doesn't follow diagonal edge
		ib[2]=2;
		ib[4]=0;
	}

	DX8Wrapper::Set_Index_Buffer(ib_access,0);
	DX8Wrapper::Set_Vertex_Buffer(vb_access);
	DX8Wrapper::Set_Texture(0, text);
	DX8Wrapper::Set_DX8_Render_State(D3DRS_SRCBLEND,  D3DBLEND_SRCALPHA );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA  );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHABLENDENABLE, TRUE );
	ShaderClass::Invalidate();	//invalidate to force shader to reset since we directly changed states
	DX8Wrapper::Draw_Triangles(	0,2, 0,	4);	//draw a quad, 2 triangles, 4 verts
}

//Debug code used to draw some dummy polygons.
void TestBlendRender(RenderInfoClass & rinfo)
{
	static Int doInit=1;

	if (doInit)
	{	doInit = 0;
		snow = WW3DAssetManager::Get_Instance()->Get_Texture("TXSnow04a.tga");
		grass = WW3DAssetManager::Get_Instance()->Get_Texture("TMGras23a.tga");
		ground = WW3DAssetManager::Get_Instance()->Get_Texture("TXAsph01a.tga");
	}

	VertexMaterialClass *vmat=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
	DX8Wrapper::Set_Material(vmat);
	REF_PTR_RELEASE(vmat);
	DX8Wrapper::Set_Shader(ShaderClass::_PresetOpaqueShader);

	Matrix3D tm(1);	//identity
	DX8Wrapper::Set_Transform(D3DTS_WORLD,tm);

	//grass
	RenderVBTile(grass,580.0f,480.0f,0.0f,0.0f);	RenderVBTile(grass,590.0f,480.0f,0.25f,0.0f);
	RenderVBTile(grass,580.0f,470.0f,0.0f,0.25f);	RenderVBTile(grass,590.0f,470.0f,0.25f,0.25f);
	RenderVBTile(grass,580.0f,460.0f,0.0f,0.5f);	RenderVBTile(grass,590.0f,460.0f,0.25f,0.5f,B_L);
	RenderVBTile(grass,580.0f,450.0f,0.0f,0.75f);	RenderVBTile(grass,590.0f,450.0f,0.25f,0.75f,B_L);
	RenderVBTile(grass,580.0f,440.0f,0.0f,0.0f);	RenderVBTile(grass,590.0f,440.0f,0.25f,0.0f,B_L);

	RenderVBTile(grass,610.0f,460.0f,0.0f,0.5f, B_B);
	RenderVBTile(grass,610.0f,450.0f,0.0f,0.75f);
	RenderVBTile(grass,610.0f,440.0f,0.0f,0.0f);


	//snow
	RenderVBTile(snow,590.0f,480.0f,0.0f,0.0f, B_R);	RenderVBTile(snow,600.0f,480.0f,0.25f,0.0f);	RenderVBTile(snow,610.0f,480.0f,0.5f,0.0f);
	RenderVBTile(snow,590.0f,470.0f,0.0f,0.25f, B_R);	RenderVBTile(snow,600.0f,470.0f,0.25f,0.25f);	RenderVBTile(snow,610.0f,470.0f,0.5f,0.25f);
	RenderVBTile(snow,590.0f,460.0f,0.0f,0.5f, B_TR);	RenderVBTile(snow,600.0f,460.0f,0.25f,0.5f,B_T); RenderVBTile(snow,610.0f,460.0f,0.5f,0.5f,B_T);
}
#endif

static void drawDecals(W3DShadowTexture *texture, ShadowType type, Bool uploaded, Int firstVertex, Int numVerts, Int firstIndex, Int numPolys);

static void keepDecalsApart( void );

void W3DProjectedShadowManager::flushDecals(W3DShadowTexture *texture, ShadowType type)
{
	keepDecalsApart();
	if (s_layTogether)
	{	// (G250) the run's end; its decals are laid with all the others
		const Int end = (Int)s_decalsToLay.size();
		if (end > (s_decalRuns.empty() ? 0 : s_decalRuns.back().end))
		{
			DecalRun run;
			run.texture = texture;
			run.type = type;
			run.end = end;
			s_decalRuns.push_back( run );
		}
		return;
	}

	if (nShadowDecalVertsInBatch == 0 && nShadowDecalPolysInBatch == 0)
	{	//nothing to render
		return;
	}

	LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();
	if (!m_pDev)	return;	//no D3D Device to render

	//The staged batch goes after what this frame already drew, or to the front of a fresh buffer when
	//it does not fit.  renderShadows starts each frame past the end, so its first batch discards.
	const Int numIndex = nShadowDecalPolysInBatch*3;
	UnsignedInt vertexFlags = D3DLOCK_NOOVERWRITE;
	if (nShadowDecalVertsInBuf > (SHADOW_DECAL_BUFFER_VERTICES-nShadowDecalVertsInBatch))
	{	nShadowDecalVertsInBuf = 0;
		vertexFlags = D3DLOCK_DISCARD;
	}
	UnsignedInt indexFlags = D3DLOCK_NOOVERWRITE;
	if (nShadowDecalIndicesInBuf > (SHADOW_DECAL_BUFFER_INDICES-numIndex))
	{	nShadowDecalIndicesInBuf = 0;
		indexFlags = D3DLOCK_DISCARD;
	}
	nShadowDecalStartBatchVertex = nShadowDecalVertsInBuf;
	nShadowDecalStartBatchIndex = nShadowDecalIndicesInBuf;
	const Bool uploaded =
		uploadStreamingRange(shadowDecalVertexBufferD3D, shadowDecalVertexTwin, decalStageVertices,
			nShadowDecalVertsInBuf*sizeof(SHADOW_DECAL_VERTEX), nShadowDecalVertsInBatch*sizeof(SHADOW_DECAL_VERTEX),
			vertexFlags)
		&& uploadStreamingRange(shadowDecalIndexBufferD3D, shadowDecalIndexTwin, decalStageIndices,
			nShadowDecalIndicesInBuf*sizeof(UnsignedShort), numIndex*sizeof(UnsignedShort), indexFlags);
	nShadowDecalVertsInBuf += nShadowDecalVertsInBatch;
	nShadowDecalIndicesInBuf += numIndex;

	drawDecals(texture, type, uploaded, nShadowDecalStartBatchVertex, nShadowDecalVertsInBatch, nShadowDecalStartBatchIndex, nShadowDecalPolysInBatch);

	nShadowDecalPolysInBatch=0;	//reset number of polys in texture batch
	nShadowDecalVertsInBatch=0;
}

/** Decals that are in the buffers already, drawn: one texture, one kind. */
static void drawDecals(W3DShadowTexture *texture, ShadowType type, Bool uploaded, Int firstVertex, Int numVerts, Int firstIndex, Int numPolys)
{
	static	Matrix4x4 mWorld(true);	//initialize to identity matrix

	LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();
	if (!m_pDev)	return;	//no D3D Device to render

	VertexMaterialClass *vmat=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
	DX8Wrapper::Set_Material(vmat);
	REF_PTR_RELEASE(vmat);
	DX8Wrapper::Set_Texture(0,texture->getTexture());

//	DX8Wrapper::Set_Shader(ShaderClass::_PresetOpaqueShader);	//good for debugging, draws without alpha
	switch (type)
	{
		case SHADOW_DECAL:
			//Multiplied onto the ground (dest * texture), as EA drew it: the blob's shape is in its
			//colour, white where the ground is left alone.  A blob texture need not fade its alpha
			//at all - one opaque edge to edge is valid data - so alpha blending it laid a dark
			//square under every unit that named it.
			DX8Wrapper::Set_Shader(ShaderClass::_PresetMultiplicativeShader);
			break;
		case SHADOW_ALPHA_DECAL:
			DX8Wrapper::Set_Shader(ShaderClass::_PresetAlphaShader);
			break;
		case SHADOW_ADDITIVE_DECAL:
			DX8Wrapper::Set_Shader(ShaderClass::_PresetAdditiveShader);
			break;
	}

//	DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHAREF,0x60);
//	DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHAFUNC,D3DCMP_GREATEREQUAL);
	//_PresetAlphaSpriteShader

	DX8Wrapper::Apply_Render_State_Changes();	//force update of view and projection matrices

//Alpha Blended Shadows
//	m_pDev->SetRenderState( D3DRS_SRCBLEND,  D3DBLEND_SRCALPHA );
//	m_pDev->SetRenderState( D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA  );
/*	UnsignedInt color=TheW3DShadowManager->getShadowColor();
	m_pDev->SetRenderState( D3DRS_TEXTUREFACTOR, 0xff000000 | color);
	m_pDev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_MODULATE);
	m_pDev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	m_pDev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_TFACTOR);

	m_pDev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_MODULATE);
	m_pDev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
	m_pDev->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_TFACTOR);
*/
	 

	// D3D9 takes the base vertex index on the draw call, not here.
	m_pDev->SetIndices(shadowDecalIndexBufferD3D);
	Direct3D11_Mirror_Indices(shadowDecalIndexTwin);

	DX8Wrapper::_Set_DX8_Transform_Now(D3DTS_WORLD,(const D3DMATRIX *)&mWorld);	// (2026-11-25) the wrapper keeps the device\'s transforms (dx8wrapper.h, D3D9Transforms)
	Direct3D11_Mirror_Transform(D3DTS_WORLD,(const float *)&mWorld);

	m_pDev->SetStreamSource(0,shadowDecalVertexBufferD3D,0,sizeof(SHADOW_DECAL_VERTEX));
	Direct3D11_Mirror_Stream_Source(shadowDecalVertexTwin, sizeof(SHADOW_DECAL_VERTEX), 0);
	DX8Wrapper::Set_Vertex_Format(SHADOW_DECAL_FVF);

//Hard Shadows using stencil
/*	m_pDev->SetRenderState( D3DRS_SRCBLEND,  D3DBLEND_ZERO);
	m_pDev->SetRenderState( D3DRS_DESTBLEND, D3DBLEND_ONE );
	m_pDev->SetRenderState(D3DRS_ALPHATESTENABLE, TRUE);	//should reject background pixels
	m_pDev->SetRenderState( D3DRS_STENCILENABLE, TRUE );
*/
/*	m_pDev->SetRenderState( D3DRS_STENCILFUNC,     D3DCMP_ALWAYS );
	m_pDev->SetRenderState( D3DRS_STENCILREF,      0x1 );
	m_pDev->SetRenderState( D3DRS_STENCILMASK,     0xffffffff );
	m_pDev->SetRenderState( D3DRS_STENCILWRITEMASK,0xffffffff );
	m_pDev->SetRenderState( D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP );
	m_pDev->SetRenderState( D3DRS_STENCILFAIL,  D3DSTENCILOP_KEEP );
	m_pDev->SetRenderState( D3DRS_STENCILPASS,  D3DSTENCILOP_INCR );
*/
//m_pDev->SetRenderState( D3DRS_ALPHABLENDENABLE, FALSE );	//useful to see bounds

	if (uploaded && DX8Wrapper::_Is_Triangle_Draw_Enabled())
	{
		Debug_Statistics::Record_DX8_Polys_And_Vertices(numPolys,numVerts,ShaderClass::_PresetOpaqueShader);
		if (!Direct3D11_Present_Is_Enabled())
			m_pDev->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,firstVertex,0,numVerts,firstIndex,numPolys);
		Direct3D11_Draw_Indexed_Triangles(numPolys*3,firstIndex,firstVertex);
		++s_decalDraws;	// (G92g)
	}

//	m_pDev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);	//should reject background pixels
//	m_pDev->SetRenderState( D3DRS_STENCILENABLE, FALSE );
//m_pDev->SetRenderState( D3DRS_ALPHABLENDENABLE, TRUE );


	//Restore multiplicative sprite shader
//	m_pDev->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_SRCCOLOR);	//restore W3D state
//	m_pDev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ZERO);

/*	m_pDev->SetTextureStageState(0, D3DTSS_COLOROP, D3DTOP_SELECTARG1);
	m_pDev->SetTextureStageState(0, D3DTSS_COLORARG1, D3DTA_TEXTURE);
	m_pDev->SetTextureStageState(0, D3DTSS_COLORARG2, D3DTA_CURRENT);
	m_pDev->SetTextureStageState(0, D3DTSS_ALPHAOP, D3DTOP_SELECTARG1);
	m_pDev->SetTextureStageState(0, D3DTSS_ALPHAARG1, D3DTA_TEXTURE);
	m_pDev->SetTextureStageState(0, D3DTSS_ALPHAARG2, D3DTA_CURRENT);
*/
}

/*
void testShadowDecal(void)
{
	Shadow::ShadowTypeInfo decalInfo;
	decalInfo.allowUpdates = FALSE;	//shadow image will never update
	decalInfo.allowWorldAlign = TRUE;	//shadow image will wrap around world objects
	decalInfo.m_type = SHADOW_ALPHA_DECAL;
	strcpy(decalInfo.m_ShadowName,"exwave256");
	decalInfo.m_sizeX = 1280.0f;
	decalInfo.m_sizeY = 1280.0f;
	decalInfo.m_offsetX = 0;
	decalInfo.m_offsetY = 0;
	Shadow *shadow=TheProjectedShadowManager->addDecal(&decalInfo);
	shadow->setPosition(600,600,600);
	shadow->setAngle(0.0f);
	shadow->setColor(0xffff0000);
}
*/

/** Whether a caster the camera does not see would be drawn if it were on the screen.  A shadow decal
		lies where the sun puts it, and that need not be on the screen with its caster: a Scud climbing
		off the top of the picture at full zoom-out lays its streak across the middle of it, and
		gating the decal on the caster's own visibility took the streak away the moment the missile
		left the frame.  This is the scene's visibility test (RTS3DScene::Visibility_Check) less its
		frustum cull: hidden, stealthed and fogged casters still cast nothing.  A decal that lands off
		the screen too costs what its cells inside the drawn terrain cost, and queueDecal clips it to
		that. */
static Bool isShownOffScreen(RenderObjClass *robj)
{
	if (!robj->Is_Not_Hidden_At_All() || robj->Get_User_Data() == NULL)
		return FALSE;
	Drawable *draw = ((DrawableInfo *)robj->Get_User_Data())->m_drawable;
	return !draw->isDrawableEffectivelyHidden() && !draw->getFullyObscuredByShroud();
}

#define BRIDGE_OFFSET_FACTOR 1.5f
/**Decals have a low poly count so its better to render large numbers at once.  This system will queue them
up until the buffers fill up.  It will then flush the buffer (draw decals) and be ready for new decals.  This
is an optimized system that only uses the render objects bounding box to determine shadow visibility.
*/
Bool W3DProjectedShadowManager::planDecal(W3DProjectedShadow *shadow, Bool sunCast, DecalPatch &patch)
{
	patch.numVerts = 0;
	patch.numIndex = 0;
	Vector3 objPos;
	AABoxClass box;
	Matrix3D   objXform(1);
	Real cx,cy,dx,dy;
	Real mapScaleInv=1.0f/MAP_XY_FACTOR;
	static Vector3 objCenter(0,0,0);
	Vector3 uVector,vVector;
	Real uOffset,vOffset,vecLength;
	Int borderSize;
	RenderObjClass *robj=shadow->m_robj;
	Real layerHeight=0;

	if (TheTerrainRenderObject)
	{
		WorldHeightMap *hmap=TheTerrainRenderObject->getMap();
		borderSize=hmap->getBorderSizeInline();
		if (robj)
		{
			objPos=robj->Get_Position();
			objXform=robj->Get_Transform();
			if (robj->Get_User_Data())
			{
				Drawable *draw=((DrawableInfo *)robj->Get_User_Data())->m_drawable;
				// the object's layer and its height under the drawable, as the sync point took them
				const Drawable::ObjectForDraw &forDraw = draw->getObjectForDraw();
				if (forDraw.hasObject && forDraw.layer != LAYER_GROUND)
				{	//check if object that this decal belongs to is not on the ground (bridge?)
					layerHeight=BRIDGE_OFFSET_FACTOR+forDraw.layerHeight;
				}
			}
		}
		else
		{	//no render object so use shadow's local position and default orientation
			objPos.Set(shadow->m_x,shadow->m_y,shadow->m_z);
			objXform.Rotate_Z(shadow->m_localAngle);
		}

		//Find size of heightmap sub-rectangle affected by shadow
		//If user supplied size values, ignore bounding box

		/* An aircraft's shadow belongs where the sun puts it, not underneath the aircraft. A decal is
			 laid flat on the terrain and this used to throw the object's height away, so a Raptor at a
			 hundred feet towed its shadow along directly below itself - the one place the sun cannot
			 put it outside of noon on the equator, and the thing that makes a plane read as a sticker
			 on the map rather than as something flying over it.

			 So the decal slides down the ray to the sun by as much as the object's height asks for.
			 Anything standing on the ground is unmoved, because its height is nought; a helicopter
			 drifts its shadow out to the side, and a plane's shadow runs along well ahead of or behind
			 it depending on the hour the map is set at.

			 Not for something on a bridge: that decal is already drawn at the bridge's own height, and
			 sliding it sideways would drop the shadow in the river. */
		Bool sunCasts = FALSE;
		Vector3 toSun(0.0f, 0.0f, 1.0f);
		Real heightAboveGround = 0.0f;
		if (layerHeight == 0.0f && TheW3DShadowManager != NULL && TheTerrainLogic != NULL)
		{
			heightAboveGround = objPos.Z - TheTerrainRenderObject->getDrawHeight(objPos.X, objPos.Y);
			toSun = TheW3DShadowManager->getLightPosWorld(0);
			const Real MIN_SUN_HEIGHT = 0.01f;		// a sun on the horizon casts a shadow of infinite length
			sunCasts = sunCast && toSun.Z > MIN_SUN_HEIGHT;	//a marker ring stays under its object
			if (heightAboveGround > 0.0f && sunCasts)
			{
				const Real alongRay = heightAboveGround / toSun.Z;
				objPos.X -= toSun.X * alongRay;
				objPos.Y -= toSun.Y * alongRay;
			}
		}

		objPos.Z=0.0f;	//the decal itself is flat on the terrain

		uVector=objXform.Get_X_Vector();

		/* The decal's long axis goes down the sun ray too, not straight down.  Dropping the axis's
			 height and normalising what was left laid every shadow down as if its object were level: a
			 Scud climbing nose up threw a missile lying on its side, and since the level part of an
			 axis pointing at the sky is nothing but the locomotor's wobble, that lying missile swung
			 to a new heading every frame.  Projected along the ray, a vertical missile throws the
			 streak a pole throws, pointing away from the sun and as long as the sun makes it, and the
			 shadow of the model's middle rather than of its tail is what sits at the decal's centre.
			 Only for something in the air: a unit on a slope is pitched as well, and its decal is a
			 footprint on that slope, not a shadow on a level floor.  The change is eased in over
			 DECAL_AIRBORNE_BLEND above that height, so a tank bouncing on its suspension or riding over
			 a crushed car, and a Scud leaving its silo, do not flip between the two from frame to frame.

			 Under a low sun the streak is capped at DECAL_MAX_STRETCH and the centre is pulled in by the
			 same fraction, so a capped streak still starts at the shadow of the tail rather than
			 floating off it. */
		Real stretch = 1.0f;
		if (sunCasts && heightAboveGround > DECAL_AIRBORNE_HEIGHT && !TheGlobalData->m_classicGraphics)
		{
			const Real lift = __min((heightAboveGround - DECAL_AIRBORNE_HEIGHT) / DECAL_AIRBORNE_BLEND, 1.0f);
			const Real axisLength = uVector.Length();
			const Real fullDown = uVector.Z / toSun.Z;
			Real down = lift * fullDown;
			if (axisLength > 0.0f)
			{
				const Real projectedX = uVector.X - toSun.X * fullDown;
				const Real projectedY = uVector.Y - toSun.Y * fullDown;
				const Real ratio = WWMath::Sqrt(projectedX * projectedX + projectedY * projectedY) / axisLength;
				//never narrower than the decal is wide, unless it was that already
				const Real minStretch = __min(1.0f, fabs(shadow->m_decalSizeY) / shadow->m_decalSizeX);
				const Real capped = __max(__min(ratio, DECAL_MAX_STRETCH), minStretch);
				stretch = 1.0f + lift * (capped - 1.0f);
				const Real centreDown = (ratio > DECAL_MAX_STRETCH) ? down * DECAL_MAX_STRETCH / ratio : down;
				objPos.X -= toSun.X * centreDown * shadow->m_decalCenterU;
				objPos.Y -= toSun.Y * centreDown * shadow->m_decalCenterU;
			}
			uVector.X -= toSun.X * down;
			uVector.Y -= toSun.Y * down;
			uVector.Z = 0.0f;
		}

		uVector.Z=0.0f;
		vecLength=uVector.Length();
		if (vecLength != 0.0f)	//prevent divide by zero
		{	uVector *= 1.0f/vecLength;
			vVector = uVector;
			vVector.Rotate_Z(-1.0f,0.0f);	//rotate u vector by -90 degress to get v vector.
		}
		else
		{
			vVector=objXform.Get_Y_Vector();
			vVector.Z=0.0f;
			vecLength=vVector.Length();
			if (vecLength != 0.0f)	//prevent divide by zero
				vVector *= 1.0f/vecLength;
			else
				vVector.Set(0.0f,-1.0f,0.0f); //Point uvector in default direction

			uVector = vVector;
			uVector.Rotate_Z(1.0f,0.0f);	//rotate v vector by 90 degress to get u vector.
		}

		//Compute bounding box of projection
		Vector3 boxCorners[4];	//top-left, top-right, bottom-right, bottom-left
		dx = shadow->m_decalSizeX * stretch;
		dy = shadow->m_decalSizeY;
		Vector3 left_x=-dx * (uVector * (0.5f + shadow->m_decalOffsetU));
		Vector3 right_x = dx * (uVector * (0.5f - shadow->m_decalOffsetU));
		Vector3 top_y = -dy * (vVector * (0.5f + shadow->m_decalOffsetV));
		Vector3 bottom_y = dy * (vVector * (0.5f - shadow->m_decalOffsetV));
		///@todo: Optimize this bounding box calculation to use transformed extents
		//Also skip bounding box calculation if object has not moved.
		boxCorners[0] = left_x + top_y;
		boxCorners[1] = right_x + top_y;
		boxCorners[2] = right_x + bottom_y;
		boxCorners[3] = left_x + bottom_y;

		Real min_x,max_x,min_y,max_y;
		max_x=min_x=boxCorners[0].X;
		max_y=min_y=boxCorners[0].Y;

		for (Int bi=1; bi<4; bi++)
		{	max_x = __max(max_x,boxCorners[bi].X);
			min_x = __min(min_x,boxCorners[bi].X);
			max_y = __max(max_y,boxCorners[bi].Y);
			min_y = __min(min_y,boxCorners[bi].Y);
		}

		uVector *= shadow->m_oowDecalSizeX / stretch;
		vVector *= shadow->m_oowDecalSizeY;
		uOffset = shadow->m_decalOffsetU + 0.5f;
		vOffset = shadow->m_decalOffsetV + 0.5f;

/*		{	//This version will stretch to fit orientation of object
			///@todo: Most of the values below can be cached in shadow object
			shadow->m_robj->Get_Obj_Space_Bounding_Box(box);
			decalSizeX=box.Extent.X*2.0f;	//use local space bounding box to determine shadow size
			decalSizeY=box.Extent.Y*2.0f;
//			box=shadow->m_robj->Get_Bounding_Box();	//get world-space bounding box
			objPos = box.Center;
			box.Init(objCenter,Vector3(decalSizeX*0.5f,decalSizeY*0.5f,1.0f));
			box.Transform(objXform);	//transform box from object space to world space
			box.Translate(objPos=objXform.Rotate_Vector(objPos));
			objPos += shadow->m_robj->Get_Position();
		}
*/
//	  Experimental code to try and get a better fitting bounding box around shadow
	/*  Experimental code to try and get a better fitting bounding box around shadow
	{	//use the object's bounding box to determine shadow extent
		///@todo: Most of the values below can be cached in shadow object
		uVector=objXform.Get_X_Vector();
		uVector.Z=0;
		uVector.Normalize();

		vVector=objXform.Get_Y_Vector();	//invert direction since v axis runs right relative to u.
		vVector.Z=0;
		vVector.Normalize();

		shadow->m_robj->Get_Obj_Space_Bounding_Box(box);
		decalSizeX = box.Extent.X * 2.0f;
		decalSizeY = box.Extent.Y * 2.0f;

		Real newExtentX = fabs(uVector * box.Extent) + fabs(uVector * box.Center);	//get new extent for object orientation
		Real newExtentY = fabs(vVector * box.Extent) + fabs(vVector * box.Center);  //get new extent for object orientation

		objPos += uVector * box.Center.X;
		objPos += vVector * box.Center.Y;
//			objPos.Y = objPos.Y + vVector * box.Center;
		objPos.Z = 0.0f;

		//set new oriented bounding box extents
		box.Extent.Set(newExtentX, newExtentY, 0);
		box.Center.Set(objPos.X,objPos.Y,objPos.Z);
	}
*/

		cx=box.Center.X;
		cy=box.Center.Y;
		dx=box.Extent.X;
		dy=box.Extent.Y;

		//Get terrain cell index for area with shadow
		Int startX=REAL_TO_INT_FLOOR(((objPos.X+min_x)*mapScaleInv)) + borderSize;
		Int endX=REAL_TO_INT_CEIL(((objPos.X+max_x)*mapScaleInv)) + borderSize;
		Int	startY=REAL_TO_INT_FLOOR(((objPos.Y+min_y)*mapScaleInv)) + borderSize;
		Int endY=REAL_TO_INT_CEIL(((objPos.Y+max_y)*mapScaleInv)) + borderSize;

		startX = __max(startX,drawStartX);
		startX = __min(startX,drawEdgeX);
		startY = __max(startY,drawStartY);
		startY = __min(startY,drawEdgeY);

		endX = __max(endX,drawStartX);
		endX = __min(endX,drawEdgeX);
		endY = __max(endY,drawStartY);
		endY = __min(endY,drawEdgeY);

		/* The drawn extents are statics renderShadows sets, and the tree buffer queues its blobs from the
			 terrain draw before that: on the first frame of a map smaller than the last one they are the
			 last map's.  The fill below reads heights and flip bits unchecked, so the cells are kept on this
			 map as well.  The extents never go below nought (setDrawOrg), so only the top needs it. */
		const Int lastX = hmap->getXExtent()-1;
		const Int lastY = hmap->getYExtent()-1;
		startX = __min(startX,lastX);
		endX = __min(endX,lastX);
		startY = __min(startY,lastY);
		endY = __min(endY,lastY);

		//Check if decal too large to fit inside 65536 index buffer.
		//try clipping each direction to < 104 since that's more than
		//enough to cover typical map.
		Int numExtraX=(endX - startX+1)-104;
		if (numExtraX > 0)
		{	//figure out how much to clip out at each edge of decal
			Int numStartExtraX=REAL_TO_INT_FLOOR((float)numExtraX/2.0f);
			Int numEdgeExtraX=numExtraX-numStartExtraX;
			startX+=numStartExtraX;
			endX-=numEdgeExtraX;
		}
		Int numExtraY=(endY - startY+1)-104;
		if (numExtraY > 0)
		{
			Int numStartExtraY=REAL_TO_INT_FLOOR((float)numExtraY/2.0f);
			Int numEdgeExtraY=numExtraY-numStartExtraY;

			startY+=numStartExtraY;
			endY-=numEdgeExtraY;
		}

		Int vertsPerRow=endX - startX+1;	//number of cells +1
		Int vertsPerColumn=endY-startY+1;	//number of cells +1

		if (vertsPerRow <= 1 || vertsPerColumn <= 1)
			return FALSE;	//nothing to render

		patch.objPos = objPos;
		patch.uVector = uVector;
		patch.vVector = vVector;
		patch.uOffset = uOffset;
		patch.vOffset = vOffset;
		patch.layerHeight = layerHeight;
		patch.startX = startX;
		patch.endX = endX;
		patch.startY = startY;
		patch.endY = endY;
		patch.borderSize = borderSize;
		patch.vertsPerRow = vertsPerRow;
		patch.diffuse = shadow->m_diffuse;
		patch.numVerts = vertsPerRow *vertsPerColumn;	//number of terrain vertices
		patch.numIndex = (endX - startX) * (endY-startY)*6;	//6 indices per terrain cell (2 triangles).
		return TRUE;
	}
	return FALSE;
}

/** (G92g) one decal more for the DECAL PASS line */
static void countDecal(ShadowType type, Int numVerts)
{
	++s_decalQueued;
	s_decalVerts += numVerts;
	if (numVerts > s_decalMaxVerts) s_decalMaxVerts = numVerts;
	s_decalTypes[type == SHADOW_DECAL ? 0 : type == SHADOW_ALPHA_DECAL ? 1 : type == SHADOW_ADDITIVE_DECAL ? 2 : 3]++;
}

/** The cells of a decal planDecal has worked out, written to pvVertices and pvIndices; firstVertex is what the batch's
	indices call its first vertex.  Only writes, and in order: the memory may be a mapped buffer. */
static void layDecal(const DecalPatch &patch, SHADOW_DECAL_VERTEX *pvVertices, UnsignedShort *pvIndices, const Int firstVertex)
{
	int i,j,k;
	const Vector3 objPos=patch.objPos, uVector=patch.uVector, vVector=patch.vVector;
	const Real uOffset=patch.uOffset, vOffset=patch.vOffset, layerHeight=patch.layerHeight;
	const Int startX=patch.startX, endX=patch.endX, startY=patch.startY, endY=patch.endY;
	const Int borderSize=patch.borderSize, vertsPerRow=patch.vertsPerRow;
	WorldHeightMap *hmap=TheTerrainRenderObject->getMap();
	{

		//code to deal with rotated shadows based on sun direction, fix this later.  For now shadow rotates with object rotation.
		//shadow->m_shadowTexture[0]->getDecalUVAxis(&uVector,&vVector);
		//uVector *= 20.0f/dx;//shadow->m_decalRadius;	//scale texture to fit object
		//vVector *= 20.0f/dy;//1.2f;//shadow->m_decalRadius;	//scale texture to fit object
/*		uVector=objXform.Get_X_Vector();
		uVector.Normalize();
		uVector /= decalSizeX + (1.0f+4.0f/64.0f);	//texture has 1 pixel transparent border so we strtech up to make sure solid pixels reach extent..
		vVector=objXform.Get_Y_Vector() * -1.0f;	//invert direction since v axis runs right relative to u.
		vVector.Normalize();
		vVector /= decalSizeY + (1.0f+4.0f/64.0f);
*/
		DEBUG_ASSERTCRASH(patch.numVerts == ((endY-startY+1)*(endX-startX+1)), ("queueDecal VB size mismatch"));

		/* Every decal's cells are laid again every pass.  A cache of them per decal was tried on
			 2026-10-27 and saved next to nothing: most of a late game's decals turn or drift every pass
			 (aura rings, the shade under smoke), and reading a cached copy back cost what the arithmetic
			 it skipped did.  The fill is cheap instead.  What the loops read is taken into locals first,
			 since a store through a vertex pointer otherwise makes the compiler fetch the members behind
			 getHeight and m_diffuse again for every vertex. */
		const UnsignedInt diffuse=patch.diffuse;
		const HeightSampleType *heights=hmap->getDataPtr();
		const Int heightRow=hmap->getXExtent();
		const Real lift=0.01f * MAP_XY_FACTOR;

		/* A vertex's texture coordinates are its dot products with the decal's axes.  The column's term
			 and the row's are taken once each and summed in Vector3::Dot_Product's order, so every bit
			 comes out as it did per vertex. */
		Real columnX[104], columnU[104], columnV[104];	//the clip above keeps a row to 104 vertices
		for (i=0; i<vertsPerRow; i++)
		{
			columnX[i]=(float)(startX+i-borderSize)*MAP_XY_FACTOR;
			columnU[i]=uVector.X*(columnX[i]-objPos.X);
			columnV[i]=vVector.X*(columnX[i]-objPos.X);
		}

		//the clamp to the drawn terrain above keeps every cell inside the map, so heights and flip bits are read unchecked
		for (j=startY; j <= endY; j++)
		{
			const Real y=(float)(j-borderSize) * MAP_XY_FACTOR;
			const Real rowU=uVector.Y*(y-objPos.Y);
			const Real rowV=vVector.Y*(y-objPos.Y);
			const HeightSampleType *height=heights + j*heightRow + startX;
			for (i=0; i<vertsPerRow; i++)
			{
				Real z=(float)height[i]*MAP_HEIGHT_SCALE;
				z = layerHeight ? __max(z,layerHeight) : z+lift;	//off a bridge, each cell's bottom/left edge vertex lifted off the ground
				pvVertices->x=columnX[i];
				pvVertices->y=y;
				pvVertices->z=z;
				pvVertices->diffuse=diffuse;
				pvVertices->u=columnU[i]+rowU+uVector.Z*(z-objPos.Z)+uOffset;
				pvVertices->v=columnV[i]+rowV+vVector.Z*(z-objPos.Z)+vOffset;
				pvVertices++;
			}
		}

		//fill each cell's vertex indices
		Int rowStart;
		for (j=startY,rowStart=firstVertex; j<endY; j++,rowStart+=vertsPerRow)
		{
			for (i=rowStart,k=startX; k<endX; i++,k++)
			{
				///@todo: fix the winding order in heightmap to be in strip order like above!
				if (hmap->getQuickFlipState(k,j))
				{	pvIndices[0]=i+1;
					pvIndices[1]=i+vertsPerRow;
					pvIndices[2]=i;
					pvIndices[3]=i+1;
					pvIndices[4]=i+1+vertsPerRow;
					pvIndices[5]=i+vertsPerRow;
				}
				else
				{	pvIndices[0]=i;
					pvIndices[1]=i+1+vertsPerRow;
					pvIndices[2]=i+vertsPerRow;
					pvIndices[3]=i;
					pvIndices[4]=i+1;
					pvIndices[5]=i+1+vertsPerRow;
				}
				pvIndices += 6;
			}
		}
	}
}

void W3DProjectedShadowManager::queueDecal(W3DProjectedShadow *shadow, Bool sunCast)
{
	keepDecalsApart();
	//ReAcquireResources leaves these null when the device refuses the allocation after a reset (it
	//logs SHADOW DECAL BUFFERS with the HRESULT).  A v2.4.0 player locked the null one right after a
	//resolution change; without them there is no decal to draw this frame.
	if (shadowDecalVertexBufferD3D == NULL || shadowDecalIndexBufferD3D == NULL)
		return;
	if (!DX8Wrapper::_Get_D3D_Device())
		return;	//no D3D Device to render

	if (s_layTogether)
	{	// (G250) laid with the picture's other decals
		DecalToLay decal;
		decal.shadow = shadow;
		decal.sunCast = sunCast;
		s_decalsToLay.push_back( decal );
		return;
	}

	DecalPatch patch;
	if (!planDecal(shadow, sunCast, patch))
		return;	//nothing to render

	//a batch that cannot take this decal is drawn first
	if (nShadowDecalVertsInBatch > (SHADOW_DECAL_VERTEX_SIZE-patch.numVerts) ||
		nShadowDecalPolysInBatch*3 > (SHADOW_DECAL_INDEX_SIZE-patch.numIndex))
	{
		++s_decalFullFlushes;	// (G92g)
		flushDecals(shadow->m_shadowTexture[0], shadow->m_type);
	}
	countDecal(shadow->m_type, patch.numVerts);
	layDecal(patch, decalStageVertices + nShadowDecalVertsInBatch, decalStageIndices + nShadowDecalPolysInBatch*3, nShadowDecalVertsInBatch);
	nShadowDecalPolysInBatch += patch.numIndex/3;
	nShadowDecalVertsInBatch += patch.numVerts;
}

static void planDecalJob(Int index, void *context)
{
	W3DProjectedShadowManager::planDecal(s_decalsToLay[index].shadow, s_decalsToLay[index].sunCast, s_decalPatches[index]);
}

struct DecalLayJob
{
	const DecalPatch *patches;
	SHADOW_DECAL_VERTEX *vertices;
	UnsignedShort *indices;
};

static void layDecalJob(Int index, void *context)
{
	const DecalLayJob *job = (const DecalLayJob *)context;
	const DecalPatch &patch = job->patches[index];
	if (patch.numVerts > 0)
		layDecal(patch, job->vertices + patch.firstVertex, job->indices + patch.firstIndex, patch.firstInBatch);
}

/** (G250) See s_layTogether.  What the buffers cannot hold goes in a second part, a mapping of its own. */
void W3DProjectedShadowManager::layDecals( void )
{
	s_layTogether = FALSE;
	const Int count = s_decalRuns.empty() ? 0 : s_decalRuns.back().end;	// what comes after the last run's end waits for its own
	if (count > 0)
	{
		s_decalPatches.resize( count );
		JobSystem::parallel_for( count, DECALS_PER_CLAIM, planDecalJob, NULL );

		size_t run = 0;
		Int from = 0;
		while (from < count)
		{
			// places for as many decals as the buffers hold, and a batch for each run, or two when the run has more
			// vertices than sixteen bits count
			s_decalBatches.clear();
			Int verts = 0, indices = 0, to = from;
			Bool newBatch = TRUE;
			for (; to < count; ++to)
			{
				while (to >= s_decalRuns[ run ].end)
				{
					++run;
					newBatch = TRUE;
				}
				DecalPatch &patch = s_decalPatches[ to ];
				if (patch.numVerts == 0)
					continue;
				if (verts + patch.numVerts > SHADOW_DECAL_BUFFER_VERTICES || indices + patch.numIndex > SHADOW_DECAL_BUFFER_INDICES)
					break;
				if (newBatch || verts + patch.numVerts - s_decalBatches.back().firstVertex > 65536)
				{
					if (!newBatch)
						++s_decalFullFlushes;	// (G92g)
					DecalBatch batch;
					batch.texture = s_decalRuns[ run ].texture;
					batch.type = s_decalRuns[ run ].type;
					batch.firstVertex = verts;
					batch.firstIndex = indices;
					batch.numVerts = batch.numIndex = 0;
					s_decalBatches.push_back( batch );
					newBatch = FALSE;
				}
				DecalBatch &batch = s_decalBatches.back();
				patch.firstVertex = verts;
				patch.firstIndex = indices;
				patch.firstInBatch = verts - batch.firstVertex;
				batch.numVerts += patch.numVerts;
				batch.numIndex += patch.numIndex;
				verts += patch.numVerts;
				indices += patch.numIndex;
				countDecal( s_decalRuns[ run ].type, patch.numVerts );
			}
			if (verts == 0)
				break;	//none of the rest is on the drawn ground (one decal always fits: planDecal keeps it to 104 by 104 cells)

			DX11BufferLockClass vertexLock, indexLock;
			DecalLayJob job;
			job.patches = &s_decalPatches[ from ];
			job.vertices = (SHADOW_DECAL_VERTEX *)vertexLock.Begin( shadowDecalVertexTwin, NULL, 0, verts*sizeof(SHADOW_DECAL_VERTEX), D3DLOCK_DISCARD, FALSE );
			job.indices = (UnsignedShort *)indexLock.Begin( shadowDecalIndexTwin, NULL, 0, indices*sizeof(UnsignedShort), D3DLOCK_DISCARD, FALSE );
			JobSystem::parallel_for( to - from, DECALS_PER_CLAIM, layDecalJob, &job );
			indexLock.End();
			vertexLock.End();
			nShadowDecalVertsInBuf = verts;
			nShadowDecalIndicesInBuf = indices;

			for (size_t b = 0; b < s_decalBatches.size(); ++b)
			{
				const DecalBatch &batch = s_decalBatches[ b ];
				drawDecals( batch.texture, batch.type, TRUE, batch.firstVertex, batch.numVerts, batch.firstIndex, batch.numIndex/3 );
			}
			from = to;
		}
	}
	s_decalsToLay.erase( s_decalsToLay.begin(), s_decalsToLay.begin() + count );
	s_decalRuns.clear();
}

/**Simpler/faster decal system that always uses 2 triangles that are roughly oriented
to terrain.  Since they are not projected onto terrain, there may be clipping
artifacts in certain situations.
TODO: Too much clipping.  Need to check terrain heights at all 4 corners and adjust tilt to match*/
///@todo: We should have a pre-made static filled index buffer since we always send down 2 triangles.
void W3DProjectedShadowManager::queueSimpleDecal(W3DProjectedShadow *shadow)
{
	Vector3 objPos;
	Matrix3D   objXform;
	Vector3 uVector,vVector;
	Coord3D normal;

	//see queueDecal
	if (shadowDecalVertexBufferD3D == NULL || shadowDecalIndexBufferD3D == NULL)
		return;

	if (TheTerrainRenderObject)
	{
		LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();

		if (!m_pDev)	return;	//no D3D Device to render

		objPos=shadow->m_robj->Get_Position();
		objXform=shadow->m_robj->Get_Transform();
		Real groundHeight=TheTerrainRenderObject->getHeightMapHeight(objPos.X, objPos.Y, &normal);
		Vector3 groundNormal(normal.x,normal.y,normal.z);

		//Find new tu vector parallel to terrain by projecting existing x_vector onto
		//terrain normal and subtracting the result.
		uVector=objXform.Get_X_Vector();
		Real uVectorAlongNormal = Vector3::Dot_Product(uVector,groundNormal);
		uVector -= uVectorAlongNormal * groundNormal;
		uVector.Normalize();
		//Find new tv vector parallel to terrain by crossing new tu vector with terrain normal.
		Vector3::Cross_Product(uVector,groundNormal,&vVector);

		Int numVerts = 4;	//number of decal vertices
		Int numIndex=6;	//(2 triangles).

		//see queueDecal
		if (nShadowDecalVertsInBatch > (SHADOW_DECAL_VERTEX_SIZE-numVerts) ||
			nShadowDecalPolysInBatch*3 > (SHADOW_DECAL_INDEX_SIZE-numIndex))
		{
			++s_decalFullFlushes;	// (G92g)
			flushDecals(shadow->m_shadowTexture[0], shadow->m_type);
		}
		++s_decalQueued;	// (G92g)
		s_decalVerts += numVerts;
		s_decalTypes[shadow->m_type == SHADOW_DECAL ? 0 : shadow->m_type == SHADOW_ALPHA_DECAL ? 1 : shadow->m_type == SHADOW_ADDITIVE_DECAL ? 2 : 3]++;

		SHADOW_DECAL_VERTEX* pvVertices = decalStageVertices + nShadowDecalVertsInBatch;
		UnsignedShort *pvIndices = decalStageIndices + nShadowDecalPolysInBatch*3;

		objPos.Z=groundHeight;	//force decal to ground level
		objPos += groundNormal * 1.0f;	//offset decal slightly above terrain to reduce z-fighting.
		Vector3 vertex;

		if(pvVertices)
		{
			//Top-left
			vertex = objPos + vVector * shadow->m_decalSizeY * -0.5f - uVector * shadow->m_decalSizeX * 0.5f;
			pvVertices->x=vertex.X;
			pvVertices->y=vertex.Y;
			pvVertices->z=vertex.Z;
			pvVertices->u=0.0f;
			pvVertices->v=0.0f;
			pvVertices++;

			//Bottom-left
			vertex += vVector * shadow->m_decalSizeY;
			pvVertices->x=vertex.X;
			pvVertices->y=vertex.Y;
			pvVertices->z=vertex.Z;
			pvVertices->u=0.0f;
			pvVertices->v=1.0f;
			pvVertices++;

			//Bottom-right
			vertex += uVector * shadow->m_decalSizeX;
			pvVertices->x=vertex.X;
			pvVertices->y=vertex.Y;
			pvVertices->z=vertex.Z;
			pvVertices->u=1.0f;
			pvVertices->v=1.0f;
			pvVertices++;

			//Top-right
			vertex -= vVector * shadow->m_decalSizeY;
			pvVertices->x=vertex.X;
			pvVertices->y=vertex.Y;
			pvVertices->z=vertex.Z;
			pvVertices->u=1.0f;
			pvVertices->v=0.0f;
			pvVertices++;
		}

		pvIndices[0]=nShadowDecalVertsInBatch;
		pvIndices[1]=nShadowDecalVertsInBatch+1;
		pvIndices[2]=nShadowDecalVertsInBatch+2;
		pvIndices[3]=nShadowDecalVertsInBatch;
		pvIndices[4]=nShadowDecalVertsInBatch+2;
		pvIndices[5]=nShadowDecalVertsInBatch+3;

		Int numPolys = 2;	//2 triangles per decal
		nShadowDecalPolysInBatch += numPolys;
		nShadowDecalVertsInBatch += numVerts;
		return;
	}

}

/** (G92a) The plain shadow decals renderShadows gathered, drawn a texture at a time: sorted by texture (stable, so
	one texture's decals keep the list's order among themselves), queued, and flushed when the texture changes and
	at the end.  queueDecal still flushes a batch that is full, with the same texture.  Empties the group. */
void W3DProjectedShadowManager::flushDecalGroup( std::vector< std::pair< W3DShadowTexture *, W3DProjectedShadow * > > &group )
{
	if (group.empty())
		return;
	struct ByTexture
	{
		bool operator()( const std::pair< W3DShadowTexture *, W3DProjectedShadow * > &a,
										 const std::pair< W3DShadowTexture *, W3DProjectedShadow * > &b ) const
		{
			return std::less< W3DShadowTexture * >()( a.first, b.first );
		}
	};
	std::stable_sort( group.begin(), group.end(), ByTexture() );
	W3DShadowTexture *current = NULL;
	for (size_t k = 0; k < group.size(); ++k)
	{
		if (current != NULL && group[k].first != current)
			flushDecals( current, SHADOW_DECAL );
		current = group[k].first;
		queueDecal( group[k].second );
	}
	if (current != NULL)
		flushDecals( current, SHADOW_DECAL );
	group.clear();
}

/// the stretch of ground that is drawn, as the decals and the projected shadows are cut to it
static Bool findDrawnGround( void )
{
	if (!TheTerrainRenderObject || !TheTerrainRenderObject->getMap())
		return FALSE;
	WorldHeightMap *hmap=TheTerrainRenderObject->getMap();
	drawEdgeY=hmap->getDrawOrgY()+hmap->getDrawHeight()-1;
	drawEdgeX=hmap->getDrawOrgX()+hmap->getDrawWidth()-1;
	if (drawEdgeX > (hmap->getXExtent()-1))
		drawEdgeX = hmap->getXExtent()-1;
	if (drawEdgeY > (hmap->getYExtent()-1))
		drawEdgeY = hmap->getYExtent()-1;
	drawStartX=hmap->getDrawOrgX();
	drawStartY=hmap->getDrawOrgY();
	return TRUE;
}

static void tellDecalPass( void );
static Bool isShownOffScreen(RenderObjClass *robj);

/// "97:0" in a replay profile draws the plain shadow decals in the list's order instead of a texture at a time (G92a)
static Bool groupsDecals( void )
{
	static Int s_groups = -1;
	if (s_groups < 0)
	{
		extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
		std::vector< UnsignedInt > values;
		s_groups = (GameLogic_autoTestCode( 97, &values ) && !values.empty() && values.back() == 0) ? 0 : 1;
	}
	return s_groups != 0;
}

/* (G277) A picture's decals begun beside it.  Late in a big match the walk over some thousand shadows, where each decal lies and its
	 cells were a quarter of a millisecond on the main thread, most of it spent waiting for its helpers.  From when it is known what of
	 the picture's models can be seen until the shadows' turn everything a decal asks is only read (where its model stands, not how it
	 is posed), so (G281) the third hand does all of it while the ground is drawn, into the card's buffers, mapped for it, and the main
	 thread finds batches to draw.  With a projected shadow in the list, or more decals than the buffers hold, the picture's are made at
	 the shadows' turn as before; and so they are when somebody else lays a decal meanwhile (keepDecalsApart). */
struct BegunDecals
{
	Bool begun = FALSE;
	Bool good = FALSE;
	UnsignedInt task = 0;
	UnsignedInt picture = 0;
	Int projections = 0;
};
static BegunDecals s_begunDecals;
static DX11BufferLockClass s_begunVertexLock, s_begunIndexLock;
static SHADOW_DECAL_VERTEX *s_begunVertices = NULL;
static UnsignedShort *s_begunIndices = NULL;
UnsignedInt TheDecalsBegun = 0, TheDecalsTaken = 0;			///< for a test run's log

Bool W3DProjectedShadowManager::gatherDecals( Int &projectionCount )
{
	static std::vector< std::pair< W3DShadowTexture *, W3DProjectedShadow * > > s_group;
	W3DProjectedShadow *shadow;
	s_group.clear();
	if (TheGlobalData->m_useShadowDecals)
	{
		W3DShadowTexture *lastTexture = NULL;
		ShadowType lastType = SHADOW_NONE;
		for (shadow = m_shadowList; shadow; shadow = shadow->m_next)
		{
			if (!shadow->m_isEnabled || shadow->m_isInvisibleEnabled)
				continue;
			if ((shadow->m_type & SHADOW_DECAL) == 0)
			{
				if (shadow->m_type == SHADOW_PROJECTION)
					return FALSE;
				continue;
			}
			if (shadow->m_type == SHADOW_DECAL)
			{
				if (shadow->m_robj->Is_Really_Visible() || isShownOffScreen(shadow->m_robj))
				{
					s_group.push_back( std::make_pair( shadow->m_shadowTexture[0], shadow ) );
					projectionCount++;
				}
				continue;
			}
			if (!s_group.empty())
			{	// as in renderShadows: what the list put before this decal goes down first
				flushDecals(lastTexture,lastType);
				flushDecalGroup( s_group );
				lastTexture = shadow->m_shadowTexture[0];
				lastType = shadow->m_type;
			}
			if (lastTexture == NULL)
				lastTexture=m_shadowList->m_shadowTexture[0];
			if (lastType == SHADOW_NONE)
				lastType = m_shadowList->m_type;
			if (shadow->m_shadowTexture[0] != lastTexture || shadow->m_type != lastType)
			{
				flushDecals(lastTexture,lastType);
				lastTexture=shadow->m_shadowTexture[0];
				lastType=shadow->m_type;
			}
			if (shadow->m_robj->Is_Really_Visible() || isShownOffScreen(shadow->m_robj))
			{
				queueDecal(shadow);
				projectionCount++;
			}
		}
		flushDecals(lastTexture,lastType);
		flushDecalGroup( s_group );
	}
	if (m_decalList)
	{
		W3DShadowTexture *lastTexture = m_decalList->m_shadowTexture[0];
		ShadowType lastType = m_decalList->m_type;
		for (shadow = m_decalList; shadow; shadow = shadow->m_next)
		{
			if (!shadow->m_isEnabled || shadow->m_isInvisibleEnabled)
				continue;
			if (shadow->m_shadowTexture[0] != lastTexture || shadow->m_type != lastType)
			{
				flushDecals(lastTexture,lastType);
				lastTexture=shadow->m_shadowTexture[0];
				lastType=shadow->m_type;
			}
			if (!(shadow->m_robj && !shadow->m_robj->Is_Really_Visible()))
			{
				queueDecal(shadow, FALSE);
				projectionCount++;
			}
		}
		flushDecals(lastTexture,lastType);
	}
	return TRUE;
}

/// where each gathered decal goes, and their cells written there; FALSE when the buffers do not hold all of them
static Bool placeBegunDecals( void )
{
	const Int count = s_decalRuns.empty() ? 0 : s_decalRuns.back().end;
	s_decalBatches.clear();
	if (count == 0)
		return TRUE;
	s_decalPatches.resize( count );
	JobSystem::parallel_for( count, DECALS_PER_CLAIM, planDecalJob, NULL );
	size_t run = 0;
	Int verts = 0, indices = 0;
	Bool newBatch = TRUE;
	for (Int to = 0; to < count; ++to)
	{	// as layDecals gives them out
		while (to >= s_decalRuns[ run ].end)
		{
			++run;
			newBatch = TRUE;
		}
		DecalPatch &patch = s_decalPatches[ to ];
		if (patch.numVerts == 0)
			continue;
		if (verts + patch.numVerts > SHADOW_DECAL_BUFFER_VERTICES || indices + patch.numIndex > SHADOW_DECAL_BUFFER_INDICES)
			return FALSE;
		if (newBatch || verts + patch.numVerts - s_decalBatches.back().firstVertex > 65536)
		{
			if (!newBatch)
				++s_decalFullFlushes;
			DecalBatch batch;
			batch.texture = s_decalRuns[ run ].texture;
			batch.type = s_decalRuns[ run ].type;
			batch.firstVertex = verts;
			batch.firstIndex = indices;
			batch.numVerts = batch.numIndex = 0;
			s_decalBatches.push_back( batch );
			newBatch = FALSE;
		}
		DecalBatch &batch = s_decalBatches.back();
		patch.firstVertex = verts;
		patch.firstIndex = indices;
		patch.firstInBatch = verts - batch.firstVertex;
		batch.numVerts += patch.numVerts;
		batch.numIndex += patch.numIndex;
		verts += patch.numVerts;
		indices += patch.numIndex;
		countDecal( s_decalRuns[ run ].type, patch.numVerts );
	}
	DecalLayJob job;
	job.patches = &s_decalPatches[ 0 ];
	job.vertices = s_begunVertices;
	job.indices = s_begunIndices;
	JobSystem::parallel_for( count, DECALS_PER_CLAIM, layDecalJob, &job );
	return TRUE;
}

static void decalsTask( void *manager )
{
	s_layTogether = TRUE;
	s_begunDecals.good = ((W3DProjectedShadowManager *)manager)->gatherDecals( s_begunDecals.projections ) && placeBegunDecals();
	s_layTogether = FALSE;
}

/// the second hand is done with them; the buffers are closed, and what it gathered is forgotten
static void endBegunDecals( void )
{
	SideJobs::waitFor( s_begunDecals.task );
	s_begunDecals.begun = FALSE;
	if (s_begunVertices)
		s_begunVertexLock.End();
	if (s_begunIndices)
		s_begunIndexLock.End();
	s_begunVertices = NULL;
	s_begunIndices = NULL;
	s_decalsToLay.clear();
	s_decalRuns.clear();
}

/// (G281) the lists and the buffers are the hand's while it lays the picture's: a decal of the main thread's (the trees') ends that
static void keepDecalsApart( void )
{
	if (s_begunDecals.begun && !SideJobs::isSideThread())
		endBegunDecals();
}

void W3DProjectedShadowManager::dropBegunDecals( void )
{
	if (s_begunDecals.begun)
		endBegunDecals();
}

void W3DProjectedShadowManager::beginDecals( RenderInfoClass &rinfo )
{
	dropBegunDecals();
	if (!SideJobs::isReady() || (!m_shadowList && !m_decalList) || shadowDecalVertexTwin == NULL || shadowDecalIndexTwin == NULL
			|| shadowDecalVertexBufferD3D == NULL || shadowDecalIndexBufferD3D == NULL || !Direct3D11_Present_Is_Enabled() || !groupsDecals()
			|| (TheDrawingAsBefore & (DRAWING_AS_BEFORE_DECALS | DRAWING_AS_BEFORE_PLACED)) != 0 || !findDrawnGround())
		return;
	s_decalsToLay.clear();
	s_decalRuns.clear();
	s_begunVertices = (SHADOW_DECAL_VERTEX *)s_begunVertexLock.Begin( shadowDecalVertexTwin, NULL, 0, SHADOW_DECAL_BUFFER_VERTICES*sizeof(SHADOW_DECAL_VERTEX), D3DLOCK_DISCARD, FALSE );
	s_begunIndices = (UnsignedShort *)s_begunIndexLock.Begin( shadowDecalIndexTwin, NULL, 0, SHADOW_DECAL_BUFFER_INDICES*sizeof(UnsignedShort), D3DLOCK_DISCARD, FALSE );
	s_begunDecals.good = FALSE;
	s_begunDecals.projections = 0;
	s_begunDecals.picture = WW3D::Get_Frame_Count();
	if (s_begunVertices == NULL || s_begunIndices == NULL)
	{	// refused: whichever was opened is closed again
		if (s_begunVertices)
			s_begunVertexLock.End();
		if (s_begunIndices)
			s_begunIndexLock.End();
		s_begunVertices = NULL;
		s_begunIndices = NULL;
		return;
	}
	s_begunDecals.begun = TRUE;
	++TheDecalsBegun;
	// (G456) the lights, which the plan of the walk waits for, stood behind them on the third hand
	s_begunDecals.task = SideJobs::start( decalsTask, this,
		(TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_FOURTH) == 0 ? SideJobs::FOURTH_HAND : SideJobs::THIRD_HAND, "decals" );
}

Int W3DProjectedShadowManager::renderShadows(RenderInfoClass & rinfo)
{
	///@todo: implement this method.
	W3DProjectedShadow *shadow;
	static AABoxClass aaBox;
	static SphereClass sphere;
	Int projectionCount=0;

	if (!m_shadowList && !m_decalList)
	{
		dropBegunDecals();
		return	projectionCount;	//there are no shadows to render.
	}

	if (s_begunDecals.begun)
	{	// (G277) made beside the picture so far
		const Bool mine = s_begunDecals.picture == WW3D::Get_Frame_Count() && !ShaderClass::Is_Backface_Culling_Inverted();
		endBegunDecals();
		if (mine && s_begunDecals.good)
		{
			++TheDecalsTaken;
			//the buffers were written anew: whoever writes into them next this picture starts a fresh one
			nShadowDecalVertsInBuf = SHADOW_DECAL_BUFFER_VERTICES;
			nShadowDecalIndicesInBuf = SHADOW_DECAL_BUFFER_INDICES;
			if (TheGlobalData->m_useShadowDecals)
			{
				TheDX8MeshRenderer.Set_Camera(&rinfo.Camera);
				TheDX8MeshRenderer.Flush();
			}
			for (size_t b = 0; b < s_decalBatches.size(); ++b)
			{
				const DecalBatch &batch = s_decalBatches[ b ];
				drawDecals( batch.texture, batch.type, TRUE, batch.firstVertex, batch.numVerts, batch.firstIndex, batch.numIndex/3 );
			}
			tellDecalPass();
			return s_begunDecals.projections;
		}
	}

	//Find extents of visible terrain
	if (!findDrawnGround())
		return projectionCount;

	//According to Nvidia there's a D3D bug that happens if you don't start with a
 	//new dynamic VB each frame - so we force a DISCARD by overflowing the counter.
 	nShadowDecalVertsInBuf = SHADOW_DECAL_BUFFER_VERTICES;
 	nShadowDecalIndicesInBuf = SHADOW_DECAL_BUFFER_INDICES;

	// (G250) laid by and laid together, while Direct3D 11 presents (its buffers are written in place)
	s_layTogether = Direct3D11_Present_Is_Enabled() && shadowDecalVertexTwin != NULL && shadowDecalIndexTwin != NULL
		&& !(TheDrawingAsBefore & DRAWING_AS_BEFORE_DECALS);

	if (TheGlobalData->m_useShadowDecals)
	{
		// Render the object
		TheDX8MeshRenderer.Set_Camera(&rinfo.Camera);

		//keep track of active decal texture so we can render all decals at once.
		W3DShadowTexture *lastShadowDecalTexture=NULL;
		ShadowType lastShadowType = SHADOW_NONE;

		/* (G92a, 2026-12-19: zoomed out over a 56-player battle the decals took 8,000 draws and 13 ms a frame
			 on each of the processor and the card) The list is in the order the shadows were made, not by texture, so
			 an army of mixed units changed texture every few blobs and each change drew what was queued.  A plain
			 shadow decal is multiplied onto the ground (dest * texture, flushDecals), and multiplying does not care
			 about order, so the visible ones are gathered here and drawn a texture at a time: a draw for each
			 texture on the screen.  Any other kind of decal keeps its place: the gathered ones go down before it.
			 "97:0" in a replay profile draws them in the list's order as before. */
		const Bool s_groupDecals = groupsDecals();
		static std::vector< std::pair< W3DShadowTexture *, W3DProjectedShadow * > > s_decalGroup;
		s_decalGroup.clear();

		for( shadow = m_shadowList; shadow; shadow = shadow->m_next )
		{		
			if (shadow->m_isEnabled && !shadow->m_isInvisibleEnabled)
			{
				if (shadow->m_type & SHADOW_DECAL)
				{
					if (s_groupDecals && shadow->m_type == SHADOW_DECAL)
					{
						if (shadow->m_robj->Is_Really_Visible() || isShownOffScreen(shadow->m_robj))
						{
							s_decalGroup.push_back( std::make_pair( shadow->m_shadowTexture[0], shadow ) );
							projectionCount++;
						}
						continue;
					}
					if (!s_decalGroup.empty())
					{	// what the list put before this decal goes down first, then this one starts its own batch
						flushDecals(lastShadowDecalTexture,lastShadowType);
						flushDecalGroup( s_decalGroup );
						lastShadowDecalTexture = shadow->m_shadowTexture[0];
						lastShadowType = shadow->m_type;
					}
					if (lastShadowDecalTexture == NULL)
						lastShadowDecalTexture=m_shadowList->m_shadowTexture[0];
					if (lastShadowType == SHADOW_NONE)
						lastShadowType = m_shadowList->m_type;

					if (shadow->m_shadowTexture[0] != lastShadowDecalTexture ||
						shadow->m_type != lastShadowType)
					{	flushDecals(lastShadowDecalTexture,lastShadowType);	//switched to a new texture, need to render polys using last texture.
						lastShadowDecalTexture=shadow->m_shadowTexture[0];
						lastShadowType=shadow->m_type;
					}
					if (shadow->m_robj->Is_Really_Visible() || isShownOffScreen(shadow->m_robj))
					{	//queueSimpleDecal(shadow);
						queueDecal(shadow);
						projectionCount++;
					}
					continue;
				}

				//First test if shadow is visible on screen
				sphere=shadow->m_shadowTexture[0]->getBoundingSphere();
				sphere.Center += shadow->m_robj->Get_Position();

				CollisionMath::OverlapType result=CollisionMath::Overlap_Test(*shadowCameraFrustum,sphere);
				if (result == CollisionMath::OVERLAPPED)
				{	//do a more accurate test against bounding box.
					aaBox=shadow->m_shadowTexture[0]->getBoundingBox();
					aaBox.Translate(shadow->m_robj->Get_Position());	//translate bounding box to world space.
					if (CollisionMath::Overlap_Test(*shadowCameraFrustum,aaBox) == CollisionMath::OUTSIDE)
						continue;
				}
				else
				if (result == CollisionMath::OUTSIDE)
					continue;

				//Shadow is visible on screen.  Figure out which visible objects it may affect.

				//Check if bounding sphere was inside so bounding box never initialized
				if (result == CollisionMath::INSIDE)
				{		aaBox=shadow->m_shadowTexture[0]->getBoundingBox();
						aaBox.Translate(shadow->m_robj->Get_Position());	//translate bounding box to world space.
				}

				if (shadow->m_type == SHADOW_PROJECTION)
				{
					if (s_layTogether && !s_decalRuns.empty())
					{	// (G250) the runs the list put before this one go down first
						layDecals();
						s_layTogether = TRUE;
					}
					//build inverse camera/view transforms needed for projection
					shadow->updateProjectionParameters(rinfo.Camera.Get_Transform());
					TexProjectClass *projector=shadow->getShadowProjector();

					//terrain is always visible and affected by all shadows so must render
					projector->Peek_Material_Pass()->Install_Materials();
					DX8Wrapper::Apply_Render_State_Changes();	//force update of view and projection matrices
					if (renderProjectedTerrainShadow(shadow, aaBox))
						projectionCount++;
					projector->Peek_Material_Pass()->UnInstall_Materials();

					/* The objects the shadow falls on come from the partition, whose scans share iteration flags
						 with the tick's (a desync) and whose modules the tick frees beside the render.  The window
						 is open for every picture at every -logicthread setting, so the shadow falls on the
						 terrain alone and every setting draws the same picture.
						 ponytail: receivers lost for any SHADOW_PROJECTION (the fork's INI has none); the
						 upgrade is the receivers gathered at W3DDisplay's takeReadsForRender. */
					if (LogicThread::isInsideWindow())
						continue;

					SimpleObjectIterator *iter;
					Object *obj;

					iter = ThePartitionManager->iterateObjectsInRange((const Coord3D*)&sphere.Center,sphere.Radius, FROM_CENTER_3D);
					MemoryPoolObjectHolder hold( iter );

					AABoxIntersectionTestClass boxtest(aaBox,COLL_TYPE_ALL);

					for( obj = iter->first(); obj; obj = iter->next() )
					{
							Drawable *draw = obj->getDrawable();

							for (DrawModule ** dm = draw->getDrawModules(); *dm; ++dm)
							{
								const ObjectDrawInterface* di = (*dm)->getObjectDrawInterface();
								if (di)
								{
									W3DModelDraw *w3dDraw= (W3DModelDraw *)di;
									RenderObjClass *robj=NULL;

									///@todo: don't apply shadows to translcuent objects unless they are MOBILE - hack to get tanks to work.
									if ((robj=w3dDraw->getRenderObject()) != 0 && (!robj->Is_Alpha() || !obj->isKindOf(KINDOF_IMMOBILE)) && robj != shadow->m_robj && robj->Is_Really_Visible())
									{
											//do a more accurate test against W3D render bounding boxes.
											if (robj->Intersect_AABox(boxtest))
											{
												//Shadow reached a visible object so it needs to be rendered with shadow applied.
												rinfo.Push_Material_Pass(projector->Peek_Material_Pass());
												rinfo.Push_Override_Flags(RenderInfoClass::RINFO_OVERRIDE_ADDITIONAL_PASSES_ONLY);
												robj->Render(rinfo);	//WW3D::Render(*robj,rinfo);
												rinfo.Pop_Override_Flags();
												rinfo.Pop_Material_Pass();
												projectionCount++;	//keep track of number of shadow projections
											}
									}//robj
								}//di
							}	// end for drawmodule 
					}  // end for obj
				}
			}//shadow is enabled
		}

		flushDecals(lastShadowDecalTexture,lastShadowType);	//make sure there are not any unrendered decals left over.
		flushDecalGroup( s_decalGroup );	// (G92a) the gathered plain shadow decals, a texture at a time
		TheDX8MeshRenderer.Flush();	//draw all the shadow receiving objects
	}//rendering shadows
	if (m_decalList)
	{
		//keep track of active decal texture so we can render all decals at once.
		W3DShadowTexture *lastShadowDecalTexture=NULL;
		ShadowType lastShadowType = SHADOW_NONE;

		for( shadow = m_decalList; shadow; shadow = shadow->m_next )
		{		
			if (shadow->m_isEnabled && !shadow->m_isInvisibleEnabled)
			{
				if (lastShadowDecalTexture == NULL)
					lastShadowDecalTexture=m_decalList->m_shadowTexture[0];
				if (lastShadowType == SHADOW_NONE)
					lastShadowType = m_decalList->m_type;

				if (shadow->m_shadowTexture[0] != lastShadowDecalTexture ||
					shadow->m_type != lastShadowType)
				{	flushDecals(lastShadowDecalTexture,lastShadowType);	//switched to a new texture, need to render polys using last texture.
					lastShadowDecalTexture=shadow->m_shadowTexture[0];
					lastShadowType=shadow->m_type;
				}
				///@todo: may need to fix this if shadows are large enough to be seen while object is not visible
				if (!(shadow->m_robj && !shadow->m_robj->Is_Really_Visible()))
				{	//queueSimpleDecal(shadow);
					queueDecal(shadow, FALSE);	//a marker (horde ring, crate glow), not a shadow: the sun does not move it
					projectionCount++;
				}
			}//shadow is enabled
		}

		flushDecals(lastShadowDecalTexture,lastShadowType);	//make sure there are not any unrendered decals left over.
	}
	if (s_layTogether)
		layDecals();	// (G250)
	tellDecalPass();
	return projectionCount;
}

/// (G92g) now and then, what the pass did
static void tellDecalPass( void )
{
	{
		static UnsignedInt s_lastLog = 0;
		static Int s_logs = 0;
		const UnsignedInt now = WW3D::Get_Frame_Count();
		if (s_decalQueued > 0 && s_logs < 300 && (s_logs == 0 || now - s_lastLog >= 600))
		{
			++s_logs;
			s_lastLog = now;
			DEBUG_LOG(("DECAL PASS: %d decals queued (%d plain shadows, %d alpha, %d additive, %d other), %d vertices (largest %d), %d draws, %d of them for a full batch\n",
				s_decalQueued, s_decalTypes[0], s_decalTypes[1], s_decalTypes[2], s_decalTypes[3], s_decalVerts, s_decalMaxVerts, s_decalDraws, s_decalFullFlushes));
		}
		s_decalQueued = s_decalDraws = s_decalFullFlushes = s_decalVerts = s_decalMaxVerts = 0;
		s_decalTypes[0] = s_decalTypes[1] = s_decalTypes[2] = s_decalTypes[3] = 0;
	}
}

/** Generic function which can be used to create arbitrary decals that don't have to be used for shadows.
Some examples: Scorch marks, blood, stains, selection/status indicators, etc.*/
Shadow* W3DProjectedShadowManager::addDecal(Shadow::ShadowTypeInfo *shadowInfo)
{
	dropBegunDecals();		// (G277)
	W3DShadowTexture *st=NULL;
	ShadowType shadowType=SHADOW_NONE;		/// type of projection
	Bool	allowWorldAlign=FALSE;	/// wrap shadow around world geometry - else align perpendicular to local z-axis.
	Real	decalSizeX=0.0f;
	Real	decalSizeY=0.0f;

	Bool	allowSunDirection=FALSE;
	Char	texture_name[64];
	Int nameLen;

	if (!shadowInfo)
		return NULL;	//right now we require hardware render-to-texture support

	//simple decal using the premade texture specified.
	//can be always perpendicular to model's z-axis or projected
	//onto world geometry.
	nameLen=strlen(shadowInfo->m_ShadowName);
	strncpy(texture_name,shadowInfo->m_ShadowName,nameLen);
	strcpy(texture_name+nameLen,".tga");	//append texture extension
	
	//Check if we previously added a decal using this texture
	st=m_W3DShadowTextureManager->getTexture(texture_name);
	if (st == NULL)
	{
		//Adding a new decal texture
		TextureClass *w3dTexture=WW3DAssetManager::Get_Instance()->Get_Texture(texture_name);
		w3dTexture->Get_Filter().Set_U_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_CLAMP);
		w3dTexture->Get_Filter().Set_V_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_CLAMP);
		w3dTexture->Get_Filter().Set_Mip_Mapping(TextureFilterClass::FILTER_TYPE_NONE);

		DEBUG_ASSERTCRASH(w3dTexture != NULL, ("Could not load decal texture: %s\n",texture_name));

		if (!w3dTexture)
			return NULL;

		st = NEW W3DShadowTexture;	// poolify
		SET_REF_OWNER( st );
		st->Set_Name(texture_name);
		m_W3DShadowTextureManager->addTexture( st );
		st->setTexture(w3dTexture);
	}

	shadowType=shadowInfo->m_type;
	allowWorldAlign=shadowInfo->allowWorldAlign;
	allowSunDirection=shadowInfo->m_type & SHADOW_DIRECTIONAL_PROJECTION;
	decalSizeX=shadowInfo->m_sizeX;
	decalSizeY=shadowInfo->m_sizeY;

	W3DProjectedShadow *shadow = NEW W3DProjectedShadow;	// poolify

	// sanity
	if( shadow == NULL )
		return NULL;

	shadow->setRenderObject(NULL);
	shadow->setTexture(0,st);	///@todo: Fix projected shadows to allow multiple lights
	shadow->m_type = shadowType;		/// type of projection
	shadow->m_allowWorldAlign=allowWorldAlign;	/// wrap shadow around world geometry - else align perpendicular to local z-axis.

	shadow->m_oowDecalSizeX = 1.0f/decalSizeX;	//one over width
	shadow->m_oowDecalSizeY = 1.0f/decalSizeY;	//one over height

	//Prestore some values used during projection to optimize out division.
	shadow->m_decalSizeX = decalSizeX;	//width
	shadow->m_decalSizeY = decalSizeY;	//height

	shadow->m_decalOffsetU=0;
	shadow->m_decalOffsetV=0;

	shadow->m_flags	= allowSunDirection;

	shadow->init();

	// add to our shadow list through the shadow next links, insert next to other shadows using same texture

	W3DProjectedShadow *nextShadow=NULL,*prevShadow=NULL;
	for( nextShadow = m_decalList; nextShadow; prevShadow=nextShadow,nextShadow = nextShadow->m_next )
	{
		if (nextShadow->m_shadowTexture[0]==st)
		{	//found start of other shadows using same texture, insert new shadow here.
			shadow->m_next=nextShadow;
			if (prevShadow)
			{	prevShadow->m_next=shadow;
			}
			else
				m_decalList=shadow;
			break;
		}
	}

	if (nextShadow==NULL)
	{	//shadow with new texture. Add to top of list.
		shadow->m_next = m_decalList;
		m_decalList = shadow;
	}

	switch (shadow->m_type)
	{
		case SHADOW_DECAL:
		case SHADOW_ALPHA_DECAL:
		case SHADOW_ADDITIVE_DECAL:
			m_numDecalShadows++;
			break;
		case SHADOW_PROJECTION:
			m_numProjectionShadows++;
		default:
			break;
	}

	return shadow;
}

/** Generic function which can be used to create arbitrary decals that follow the renderObject but don't have to be used for shadows.
Some examples: Scorch marks, blood, stains, selection/status indicators, etc.*/
Shadow* W3DProjectedShadowManager::addDecal(RenderObjClass *robj, Shadow::ShadowTypeInfo *shadowInfo)
{
	dropBegunDecals();		// (G277)
	W3DShadowTexture *st=NULL;
	ShadowType shadowType=SHADOW_NONE;		/// type of projection
	Bool	allowWorldAlign=FALSE;	/// wrap shadow around world geometry - else align perpendicular to local z-axis.
	Real	decalSizeX=0.0f;
	Real	decalSizeY=0.0f;
	Real	decalOffsetX=0.0f;
	Real	decalOffsetY=0.0f;

	Bool	allowSunDirection=FALSE;
	Char	texture_name[64];
	Int nameLen;

	if (!robj || !shadowInfo)
		return NULL;	//right now we require hardware render-to-texture support

	//simple decal using the premade texture specified.
	//can be always perpendicular to model's z-axis or projected
	//onto world geometry.
	nameLen=strlen(shadowInfo->m_ShadowName);
	strncpy(texture_name,shadowInfo->m_ShadowName,nameLen);
	strcpy(texture_name+nameLen,".tga");	//append texture extension
	
	//Check if we previously added a decal using this texture
	st=m_W3DShadowTextureManager->getTexture(texture_name);
	if (st == NULL)
	{
		//Adding a new decal texture
		TextureClass *w3dTexture=WW3DAssetManager::Get_Instance()->Get_Texture(texture_name);
		w3dTexture->Get_Filter().Set_U_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_CLAMP);
		w3dTexture->Get_Filter().Set_V_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_CLAMP);
		w3dTexture->Get_Filter().Set_Mip_Mapping(TextureFilterClass::FILTER_TYPE_NONE);

		DEBUG_ASSERTCRASH(w3dTexture != NULL, ("Could not load decal texture: %s\n",texture_name));

		if (!w3dTexture)
			return NULL;

		st = NEW W3DShadowTexture;
		SET_REF_OWNER( st );
		st->Set_Name(texture_name);
		m_W3DShadowTextureManager->addTexture( st );
		st->setTexture(w3dTexture);
	}

	shadowType=shadowInfo->m_type;
	allowWorldAlign=shadowInfo->allowWorldAlign;
	allowSunDirection=shadowInfo->m_type & SHADOW_DIRECTIONAL_PROJECTION;
	decalSizeX=shadowInfo->m_sizeX;
	decalSizeY=shadowInfo->m_sizeY;
	decalOffsetX=shadowInfo->m_offsetX;
	decalOffsetY=shadowInfo->m_offsetY;

	W3DProjectedShadow *shadow = NEW W3DProjectedShadow;

	// sanity
	if( shadow == NULL )
		return NULL;

	shadow->setRenderObject(robj);
	shadow->setTexture(0,st);	///@todo: Fix projected shadows to allow multiple lights
	shadow->m_type = shadowType;		/// type of projection
	shadow->m_allowWorldAlign=allowWorldAlign;	/// wrap shadow around world geometry - else align perpendicular to local z-axis.

	AABoxClass box;

	robj->Get_Obj_Space_Bounding_Box(box);

	//Check if app is overriding any of the default texture stretch factors.
	if (!decalSizeX)
		decalSizeX=box.Extent.X*2.0f;//use bounding box to determine size
	shadow->m_oowDecalSizeX = 1.0f/decalSizeX;	//one over width

	if (!decalSizeY)
		decalSizeY=box.Extent.Y*2.0f;//world space distance to stretch full texture
	shadow->m_oowDecalSizeY = 1.0f/decalSizeY;	//one over height

	if (decalOffsetX)
		decalOffsetX=decalOffsetX*shadow->m_oowDecalSizeX;

	if (decalOffsetY)
		decalOffsetY=decalOffsetY*shadow->m_oowDecalSizeY;

	//Prestore some values used during projection to optimize out division.
	shadow->m_decalSizeX = decalSizeX;	//width
	shadow->m_decalSizeY = decalSizeY;	//height

	shadow->m_decalOffsetU= decalOffsetX;
	shadow->m_decalOffsetV= decalOffsetY;

	shadow->m_flags	= allowSunDirection;

	shadow->init();

	// add to our shadow list through the shadow next links, insert next to other shadows using same texture

	W3DProjectedShadow *nextShadow=NULL,*prevShadow=NULL;
	for( nextShadow = m_decalList; nextShadow; prevShadow=nextShadow,nextShadow = nextShadow->m_next )
	{
		if (nextShadow->m_shadowTexture[0]==st)
		{	//found start of other shadows using same texture, insert new shadow here.
			shadow->m_next=nextShadow;
			if (prevShadow)
			{	prevShadow->m_next=shadow;
			}
			else
				m_decalList=shadow;
			break;
		}
	}

	if (nextShadow==NULL)
	{	//shadow with new texture. Add to top of list.
		shadow->m_next = m_decalList;
		m_decalList = shadow;
	}

	switch (shadow->m_type)
	{
		case SHADOW_DECAL:
		case SHADOW_ALPHA_DECAL:
		case SHADOW_ADDITIVE_DECAL:
			m_numDecalShadows++;
			break;
		case SHADOW_PROJECTION:
			m_numProjectionShadows++;
		default:
			break;
	}

	return shadow;
}

W3DProjectedShadow* W3DProjectedShadowManager::addShadow(RenderObjClass *robj, Shadow::ShadowTypeInfo *shadowInfo, Drawable *draw)
{
	dropBegunDecals();		// (G277)
	W3DShadowTexture *st=NULL;
	static char	defaultDecalName[]={"shadow.tga"};
	ShadowType shadowType=SHADOW_NONE;		/// type of projection
	Bool	allowWorldAlign=FALSE;	/// wrap shadow around world geometry - else align perpendicular to local z-axis.
	Real	decalSizeX=0.0f;
	Real	decalSizeY=0.0f;
	Real	decalOffsetX=0.0f;
	Real	decalOffsetY=0.0f;

	Bool	allowSunDirection=FALSE;
	Char	texture_name[64];
	Int nameLen;


	if (!m_dynamicRenderTarget || !robj || !TheGlobalData->m_useShadowDecals)
		return NULL;	//right now we require hardware render-to-texture support


	if (shadowInfo)
	{
		//determine what kind of shadow is needed
		if (shadowInfo->m_type==SHADOW_DECAL)
		{		//simple decal using the premade texture specified.
				//can be always perpendicular to model's z-axis or projected
				//onto world geometry.
				nameLen=strlen(shadowInfo->m_ShadowName);
				if (nameLen <= 1)	//no texture name given, use same as object
				{	strcpy(texture_name,defaultDecalName);
				}
				else
				{	strncpy(texture_name,shadowInfo->m_ShadowName,nameLen);
					strcpy(texture_name+nameLen,".tga");	//append texture extension
				}
					
				st=m_W3DShadowTextureManager->getTexture(texture_name);
				if (st == NULL)
				{
					//need to add this texture without creating it from a real renderobject
					TextureClass *w3dTexture=WW3DAssetManager::Get_Instance()->Get_Texture(texture_name);
					w3dTexture->Get_Filter().Set_U_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_CLAMP);
					w3dTexture->Get_Filter().Set_V_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_CLAMP);
					w3dTexture->Get_Filter().Set_Mip_Mapping(TextureFilterClass::FILTER_TYPE_NONE);

					DEBUG_ASSERTCRASH(w3dTexture != NULL, ("Could not load decal texture"));

					if (!w3dTexture)
						return NULL;

					st = NEW W3DShadowTexture;	// poolify
					SET_REF_OWNER( st );
					st->Set_Name(texture_name);
					m_W3DShadowTextureManager->addTexture( st );
					st->setTexture(w3dTexture);
				}
				shadowType=SHADOW_DECAL;
				allowSunDirection=shadowInfo->m_type & SHADOW_DIRECTIONAL_PROJECTION;
				decalSizeX=shadowInfo->m_sizeX;
				decalSizeY=shadowInfo->m_sizeY;
				decalOffsetX=shadowInfo->m_offsetX;
				decalOffsetY=shadowInfo->m_offsetY;
		}
		else
		if (shadowInfo->m_type==SHADOW_PROJECTION)
		{		//projection of object geometry into a texture.
				//can be applied on a plane horizontal to model's z-axis or
				//projected onto world geometry.
				if (shadowInfo->m_ShadowName[0] != '\0')
				{	//the shadow will be based on another render object
					//to allow multiple models to share same shadow - for
					//example, all trees could use same shadow even if slightly
					//different color, etc.
					strcpy(texture_name,shadowInfo->m_ShadowName);
				}
				else
					strcpy(texture_name,robj->Get_Name());	//not texture name give, assume model name.
					
				st=m_W3DShadowTextureManager->getTexture(texture_name);
				if (st == NULL)
				{	//texture doesn't exist, use current render object to create it
					m_W3DShadowTextureManager->createTexture(robj,texture_name);
					//try loading again
					st=m_W3DShadowTextureManager->getTexture(texture_name);

					DEBUG_ASSERTCRASH(st != NULL, ("Could not create shadow texture"));

					if (st==NULL)
						return NULL;	//could not create the shadow texture
				}
				shadowType=SHADOW_PROJECTION;
		}//SHADOW_PROJECTION
	}
	else
	{	//no shadow info, assume user wants a projected shadow
		strcpy(texture_name,robj->Get_Name());

		st=m_W3DShadowTextureManager->getTexture(texture_name);

		if (st==NULL)
		{	//did not find a cached copy of the shadow geometry, create a new one
			m_W3DShadowTextureManager->createTexture(robj,texture_name);
			//try loading again
			st=m_W3DShadowTextureManager->getTexture(texture_name);
			if (st==NULL)
				return NULL;	//could not create the shadow texture
		}
		shadowType=SHADOW_PROJECTION;
	}

	W3DProjectedShadow *shadow = NEW W3DProjectedShadow;

	// sanity
	if( shadow == NULL )
		return NULL;

	shadow->setRenderObject(robj);
	shadow->setTexture(0,st);	///@todo: Fix projected shadows to allow multiple lights
	shadow->m_type = shadowType;		/// type of projection
	shadow->m_allowWorldAlign=allowWorldAlign;	/// wrap shadow around world geometry - else align perpendicular to local z-axis.

	AABoxClass box;

	robj->Get_Obj_Space_Bounding_Box(box);

	//Check if app is overriding any of the default texture stretch factors.
	if (decalSizeX)
		decalSizeX=1.0f/decalSizeX; //world space distance to stretch full texture scale
	else
		decalSizeX=1.0f/(box.Extent.X*2.0f);//use bounding box to determine size

	if (decalSizeY)
		decalSizeY=-1.0f/decalSizeY;
	else
		decalSizeY=-1.0f/(box.Extent.Y*2.0f);//world space distance to stretch full texture

	if (decalOffsetX)
		decalOffsetX=-decalOffsetX*decalSizeX;
	else
		decalOffsetX=0.0f;//-box.Center.X*decalSizeX;

	if (decalOffsetY)
		decalOffsetY=-decalOffsetY*decalSizeY;
	else
		decalOffsetY=0.0f;//-box.Center.Y*decalSizeY;

	//Prestore some values used during projection to optimize out division.
	shadow->m_oowDecalSizeX = decalSizeX;	//one over width
	shadow->m_oowDecalSizeY = decalSizeY;	//one over height
	shadow->m_decalSizeX = 1.0f/decalSizeX;	//width
	shadow->m_decalSizeY = 1.0f/decalSizeY;	//height

	shadow->m_decalOffsetU= decalOffsetX;
	shadow->m_decalOffsetV= decalOffsetY;
	shadow->m_decalCenterU= box.Center.X;

	shadow->m_flags	= allowSunDirection;

	shadow->init();

	// add to our shadow list through the shadow next links, insert next to other shadows using same texture

	W3DProjectedShadow *nextShadow=NULL,*prevShadow=NULL;
	for( nextShadow = m_shadowList; nextShadow; prevShadow=nextShadow,nextShadow = nextShadow->m_next )
	{
		if (nextShadow->m_shadowTexture[0]==st)
		{	//found start of other shadows using same texture, insert new shadow here.
			shadow->m_next=nextShadow;
			if (prevShadow)
			{	prevShadow->m_next=shadow;
			}
			else
				m_shadowList=shadow;
			break;
		}
	}

	if (nextShadow==NULL)
	{	//shadow with new texture. Add to top of list.
		shadow->m_next = m_shadowList;
		m_shadowList = shadow;
	}

	switch (shadow->m_type)
	{
		// same three kinds the two addDecal paths count, so that adding and removing agree
		case SHADOW_DECAL:
		case SHADOW_ALPHA_DECAL:
		case SHADOW_ADDITIVE_DECAL:
			m_numDecalShadows++;
			break;
		case SHADOW_PROJECTION:
			m_numProjectionShadows++;
		default:
			break;
	}

	return shadow;
}

W3DProjectedShadow* W3DProjectedShadowManager::createDecalShadow(Shadow::ShadowTypeInfo *shadowInfo)
{
	W3DShadowTexture *st=NULL;
	static char	defaultDecalName[]={"shadow.tga"};
	ShadowType shadowType=SHADOW_DECAL;		/// type of projection
	Bool	allowWorldAlign=FALSE;	/// wrap shadow around world geometry - else align perpendicular to local z-axis.
	Real	decalSizeX=0.0f;
	Real	decalSizeY=0.0f;
	Real	decalOffsetX=0.0f;
	Real	decalOffsetY=0.0f;
	const Real defaultWidth = 10.0f;

	Char	texture_name[64];
	Int nameLen;

	//simple decal using the premade texture specified.
	//can be always perpendicular to model's z-axis or projected
	//onto world geometry.
	nameLen=strlen(shadowInfo->m_ShadowName);
	if (nameLen <= 1)	//no texture name given, use same as object
	{	strcpy(texture_name,defaultDecalName);
	}
	else
	{	strncpy(texture_name,shadowInfo->m_ShadowName,nameLen);
		strcpy(texture_name+nameLen,".tga");	//append texture extension
	}
		
	st=m_W3DShadowTextureManager->getTexture(texture_name);
	if (st == NULL)
	{
		//need to add this texture without creating it from a real renderobject
		TextureClass *w3dTexture=WW3DAssetManager::Get_Instance()->Get_Texture(texture_name);
		w3dTexture->Get_Filter().Set_U_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_CLAMP);
		w3dTexture->Get_Filter().Set_V_Addr_Mode(TextureFilterClass::TEXTURE_ADDRESS_CLAMP);
		w3dTexture->Get_Filter().Set_Mip_Mapping(TextureFilterClass::FILTER_TYPE_NONE);

		DEBUG_ASSERTCRASH(w3dTexture != NULL, ("Could not load decal texture"));

		if (!w3dTexture)
			return NULL;

		st = NEW W3DShadowTexture;	// poolify
		SET_REF_OWNER( st );
		st->Set_Name(texture_name);
		m_W3DShadowTextureManager->addTexture( st );
		st->setTexture(w3dTexture);
	}
	shadowType=SHADOW_DECAL;
	decalSizeX=shadowInfo->m_sizeX;
	decalSizeY=shadowInfo->m_sizeY;
	decalOffsetX=shadowInfo->m_offsetX;
	decalOffsetY=shadowInfo->m_offsetY;

	W3DProjectedShadow *shadow = NEW W3DProjectedShadow;

	// sanity
	if( shadow == NULL )
		return NULL;

	shadow->setTexture(0,st);	
	shadow->m_type = shadowType;		/// type of projection
	shadow->m_allowWorldAlign=allowWorldAlign;	/// wrap shadow around world geometry - else align perpendicular to local z-axis.


	//Check if app is overriding any of the default texture stretch factors.
	if (decalSizeX)
		decalSizeX=1.0f/decalSizeX; //world space distance to stretch full texture scale
	else
		decalSizeX=1.0f/(defaultWidth*2.0f);//use bounding box to determine size

	if (decalSizeY)
		decalSizeY=-1.0f/decalSizeY;
	else
		decalSizeY=-1.0f/(defaultWidth*2.0f);//world space distance to stretch full texture

	if (decalOffsetX)
		decalOffsetX=-decalOffsetX*decalSizeX;
	else
		decalOffsetX=0.0f;//-box.Center.X*decalSizeX;

	if (decalOffsetY)
		decalOffsetY=-decalOffsetY*decalSizeY;
	else
		decalOffsetY=0.0f;//-box.Center.Y*decalSizeY;

	//Prestore some values used during projection to optimize out division.
	shadow->m_oowDecalSizeX = decalSizeX;	//one over width
	shadow->m_oowDecalSizeY = decalSizeY;	//one over height
	shadow->m_decalSizeX = 1.0f/decalSizeX;	//width
	shadow->m_decalSizeY = 1.0f/decalSizeY;	//height

	shadow->m_decalOffsetU= decalOffsetX;
	shadow->m_decalOffsetV= decalOffsetY;

	shadow->m_flags	= 0;

	shadow->init();

	return shadow;
}

void W3DProjectedShadowManager::removeShadow (W3DProjectedShadow *shadow)
{
	dropBegunDecals();		// (G277)
	W3DProjectedShadow *prev_shadow=NULL;
	W3DProjectedShadow *next_shadow=NULL;

	if (shadow->m_type & (SHADOW_ALPHA_DECAL|SHADOW_ADDITIVE_DECAL))
	{
		for( next_shadow = m_decalList; next_shadow; prev_shadow=next_shadow, next_shadow = next_shadow->m_next )
		{
			if (next_shadow == shadow)
			{
				if (prev_shadow)
					prev_shadow->m_next=shadow->m_next;
				else
					m_decalList=shadow->m_next;
				switch (shadow->m_type)
				{
					// addDecal counts all three decal kinds; this only ever counted one of them
					// back down, and this loop is entered only for the other two - so the decal
					// count climbed for the whole match and never came back.
					case SHADOW_DECAL:
					case SHADOW_ALPHA_DECAL:
					case SHADOW_ADDITIVE_DECAL:
						m_numDecalShadows--;
						break;
					case SHADOW_PROJECTION:
						m_numProjectionShadows--;
					default:
						break;
				}
				delete shadow;
				return;
			}
		}  // end for
	}
		
	//search for this shadow
	for( next_shadow = m_shadowList; next_shadow; prev_shadow=next_shadow, next_shadow = next_shadow->m_next )
	{
		if (next_shadow == shadow)
		{
			if (prev_shadow)
				prev_shadow->m_next=shadow->m_next;
			else
				m_shadowList=shadow->m_next;
			switch (shadow->m_type)
			{
				case SHADOW_DECAL:
				case SHADOW_ALPHA_DECAL:
				case SHADOW_ADDITIVE_DECAL:
					m_numDecalShadows--;
					break;
				case SHADOW_PROJECTION:
					m_numProjectionShadows--;
				default:
					break;
			}
			delete shadow;
			return;
		}
	}  // end for
}

void W3DProjectedShadowManager::removeAllShadows(void)
{
	dropBegunDecals();		// (G277)

	W3DProjectedShadow *cur_shadow=NULL;
	W3DProjectedShadow *next_shadow=m_shadowList;
	m_shadowList = NULL;
	m_numDecalShadows  = 0;
	m_numProjectionShadows = 0;

	//search for this shadow
	for( cur_shadow = next_shadow; cur_shadow; cur_shadow = next_shadow )
	{
		next_shadow = cur_shadow->m_next;
		cur_shadow->m_next = NULL;
		delete cur_shadow;
	}  // end for

	next_shadow=m_decalList;
	cur_shadow=NULL;
	m_decalList=NULL;
	for( cur_shadow = next_shadow; cur_shadow; cur_shadow = next_shadow )
	{
		next_shadow = cur_shadow->m_next;
		cur_shadow->m_next = NULL;
		delete cur_shadow;
	}  // end for
}

#if defined(_DEBUG) || defined(_INTERNAL)	
void W3DProjectedShadow::getRenderCost(RenderCost & rc) const
{
	if (TheGlobalData->m_useShadowDecals && m_isEnabled && !m_isInvisibleEnabled)
		rc.addShadowDrawCalls(1);
}
#endif

W3DProjectedShadow::W3DProjectedShadow(void)
{
	m_diffuse=0xffffffff;
	m_shadowProjector=NULL;
	m_lastObjPosition.Set(0,0,0);
	m_type = SHADOW_NONE;		/// type of projection
	m_allowWorldAlign = FALSE;	/// wrap shadow around world geometry - else align perpendicular to local z-axis.
	m_decalCenterU = 0.0f;
	m_isEnabled = TRUE;
	m_isInvisibleEnabled = FALSE;
	for (Int i=0; i<MAX_SHADOW_LIGHTS; i++)
		m_shadowTexture[i]=NULL;
}

W3DProjectedShadow::~W3DProjectedShadow(void)
{
	REF_PTR_RELEASE(m_shadowProjector);
	for (Int i=0; i<MAX_SHADOW_LIGHTS; i++)
		REF_PTR_RELEASE(m_shadowTexture[i]);
}

void W3DProjectedShadow::init(void)
{

	DEBUG_ASSERTCRASH(m_shadowProjector == NULL, ("Init of existing shadow projector"));

	if (m_type == SHADOW_PROJECTION)
	{
		m_shadowProjector = NEW_REF(TexProjectClass,());
		m_shadowProjector->Set_Intensity(0.4f,true);
		m_shadowProjector->Set_Texture(m_shadowTexture[0]->getTexture());
	}
}

#define DECAL_TEXELS_PER_WORLD_UNIT	(64.0f/20.0f)	//64 texels per 2 terrain cells (20 units)

void W3DProjectedShadow::updateTexture(Vector3 &lightPos)
{
	SpecialRenderInfoClass *context;
	//default uv coordinates before rotation starting at top/left going clockwise
	static Vector2 uvData[4]={Vector2(-0.5,-0.5f),Vector2(-0.5,0.5f),Vector2(0.5f,0.5f),Vector2(-0.5f,0.5f)};

	//force light always 2000 units from object - for some reason projection fails if
	//light is too far.
	///@todo: See why infinite light sources don't project shadows correctly.

	if (m_type == SHADOW_PROJECTION)
	{	//projected shadows use custom runtime generated textures based on object geometry
		Vector3 objPos=m_robj->Get_Position();
		if (objPos == Vector3(0,0,0))
			return; //render object does not have a valid position (never rendered).
		Vector3 objToLight=lightPos - objPos;
		objToLight.Normalize();
		objToLight =  objPos + objToLight * 2000.0f;

		m_shadowProjector->Compute_Perspective_Projection(m_robj,objToLight);
		m_shadowProjector->Set_Render_Target(TheW3DProjectedShadowManager->getRenderTarget());

		//Set ambient to 0, so we get a black shadow on solid backgroud

		context=TheW3DProjectedShadowManager->getRenderContext();

		context->light_environment->Reset(m_robj->Get_Position(), Vector3(0,0,0));

		m_shadowProjector->Compute_Texture(m_robj,context);

		//Need to copy generated texture into permanent texture.
		SurfaceClass *oldSurface=m_shadowTexture[0]->getTexture()->Get_Surface_Level();
		SurfaceClass *newSurface=TheW3DProjectedShadowManager->getRenderTarget()->Get_Surface_Level();
		
		//Copy shadow from temporary video-memory surface into a permanent texture
		oldSurface->Copy(0,0,0,0,DEFAULT_RENDER_TARGET_WIDTH,DEFAULT_RENDER_TARGET_HEIGHT,newSurface);
		REF_PTR_RELEASE(newSurface);
		REF_PTR_RELEASE(oldSurface);
		m_shadowTexture[0]->updateBounds(TheW3DShadowManager->getLightPosWorld(0),m_robj);	//update local shadow bounds
	}
	else
	if (m_type == SHADOW_DECAL)
	{	//decal shadows use artist supplied textures.  We just need to tweak the uv coordinates to match
		//the light direction.
		Vector3 objPos=m_robj->Get_Position();
		Vector3 objectToLight;
		if (m_flags & SHADOW_DIRECTIONAL_PROJECTION)
		{	objectToLight=lightPos-objPos;
			//we're ignoring sun's distance from horizon, so drop vertical component
			objectToLight.Z=0;
			objectToLight.Normalize();
		}
		else
			objectToLight.Set(1.0f,0.0f,0.0f);

		SurfaceClass::SurfaceDescription surface_desc;
		m_shadowTexture[0]->getTexture()->Get_Level_Description(surface_desc);
		//default shadow texture points along world -x axis (west).  Rotate uv coordinates to fit actual light direction
		Vector3 uVec = objectToLight * DECAL_TEXELS_PER_WORLD_UNIT / (float)surface_desc.Width;
		objectToLight.Rotate_Z(-1.0f,0.0f);	//rotate u vector by -90 degress to get v vector.
		Vector3 vVec = objectToLight * DECAL_TEXELS_PER_WORLD_UNIT / (float)surface_desc.Height;

		m_shadowTexture[0]->setDecalUVAxis(uVec, vVec);

		///@todo: tweak decal bounding volumes to something sensible
		AABoxClass	box;
		SphereClass	sphere;
		m_robj->Get_Obj_Space_Bounding_Box(box);	//shadow uses same bounding box as object
		m_robj->Get_Obj_Space_Bounding_Sphere(sphere);

		m_shadowTexture[0]->setBoundingSphere(sphere);
		m_shadowTexture[0]->setBoundingBox(box);
	}

	m_shadowTexture[0]->setLightPosHistory(lightPos);	//store position of light at time of texture update.

}


void W3DProjectedShadow::updateProjectionParameters(const Matrix3D &cameraXform)
{
		m_shadowProjector->Pre_Render_Update(cameraXform);
}

void W3DProjectedShadow::update(void)
{
	if (m_shadowTexture[0]->getLightPosHistory() != TheW3DShadowManager->getLightPosWorld(0))
	{	//light has moved since last time this shadow was calculated. Need update
		updateTexture(TheW3DShadowManager->getLightPosWorld(0));
	}
	if (m_lastObjPosition != m_robj->Get_Position())
	{	//object has moved.  Texture stays the same but projection matrix needs updating.
		//force light always 2000 units from object - for some reason projection fails if
		//light is too far.
		///@todo: See why infinite light sources don't project shadows correctly.
		if (m_type == SHADOW_PROJECTION)
		{
			Vector3 objToLight=TheW3DShadowManager->getLightPosWorld(0) - m_robj->Get_Position();
			objToLight.Normalize();
			objToLight =  m_robj->Get_Position() + objToLight * 2000.0f;

			m_shadowProjector->Compute_Perspective_Projection(m_robj,objToLight);
		}
		setObjPosHistory(m_robj->Get_Position());
	}
}

Int W3DShadowTexture::init(RenderObjClass *robj)
{
	///@todo: implement this function
	SurfaceClass::SurfaceDescription surface_desc;

	TheW3DProjectedShadowManager->getRenderTarget()->Get_Level_Description(surface_desc);

	TextureClass *new_texture = MSGNEW("TextureClass") TextureClass(surface_desc.Width,surface_desc.Height,surface_desc.Format,MIP_LEVELS_1);

	setTexture(new_texture);

	return TRUE;
}

void W3DShadowTexture::updateBounds(Vector3 &lightPos, RenderObjClass *robj)
{
		AABoxClass	&box=m_areaEffectBox;	///@todo: fix for multiple lights
		Vector3			objPos;
		Vector3 Corners[8];
		Vector3 lightRay;
		Real floorZ;
		Real vectorScale,vectorScaleTemp, vectorScaleMax,length;
		
		//calculate local bounding box of shadow projection
		objPos=robj->Get_Position();
		box=robj->Get_Bounding_Box();
		floorZ = objPos.Z - 2.0f;	//lower slightly so shadows go under ground.

		//project each box corner to base of object to determine rough extent of shadow
		//Get vertices of top of bounding box
		Corners[0]=box.Center+box.Extent;	//top right corner
		Corners[1]=Corners[0];
		Corners[1].X -= 2.0f*box.Extent.X;		//top left corner
		Corners[2]=Corners[1];
		Corners[2].Y -= 2.0f*box.Extent.Y;		//bottom left corner
		Corners[3]=Corners[2];
		Corners[3].X += 2.0f*box.Extent.X;		//bottom right corner

		//Project top volume corners onto ground plane
		lightRay = Corners[0] - lightPos;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScaleMax=vectorScale=(Real)fabs((Corners[0].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[4]=Corners[0]+lightRay*vectorScale;
		vectorScaleMax *= length;

		lightRay = Corners[1] - lightPos;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScaleTemp=(Real)fabs((Corners[1].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[5]=Corners[1]+lightRay*vectorScaleTemp;
		vectorScaleTemp *= length;

		if (vectorScaleTemp > vectorScaleMax)
			vectorScaleMax=vectorScaleTemp;	//keep track of maximum required extrusion length.

		lightRay = Corners[2] - lightPos;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScale=(Real)fabs((Corners[2].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[6]=Corners[2]+lightRay*vectorScale;
		vectorScale *= length;

		if (vectorScale > vectorScaleMax)
			vectorScaleMax=vectorScale;	//keep track of maximum required extrusion length.

		lightRay = Corners[3] - lightPos;	//vector light to corner
		length= 1.0f/lightRay.Length();
		lightRay *= length;
		vectorScaleTemp=(Real)fabs((Corners[3].Z-floorZ)/lightRay.Z);	//length of vector from top corner to ground.
		Corners[7]=Corners[3]+lightRay*vectorScaleTemp;
		vectorScaleTemp *= length;

		if (vectorScaleTemp > vectorScaleMax)
			vectorScaleMax=vectorScaleTemp;	//keep track of maximum required extrusion length.

		box.Init(Corners, 8);	//generate a new bounding box to fit the shadow projection
		m_areaEffectSphere.Init(box.Center,box.Extent.Length());

		m_areaEffectSphere.Center -= objPos;	//translate sphere to object space.
		box.Translate(-objPos);	//translate box to object space.
}

W3DShadowTextureManager::W3DShadowTextureManager(void) 
{
	// Create the hash tables
	texturePtrTable = NEW HashTableClass( 2048 );
	missingTextureTable = NEW HashTableClass( 2048 );
}

W3DShadowTextureManager::~W3DShadowTextureManager(void)
{
	freeAllTextures();

	delete texturePtrTable;
	texturePtrTable = NULL;

	delete missingTextureTable;
	missingTextureTable = NULL;
}

/** Release all loaded textures */
void W3DShadowTextureManager::freeAllTextures(void)
{
	// Make an iterator, and release all ptrs
	W3DShadowTextureManagerIterator it( *this );
	for( it.First(); !it.Is_Done(); it.Next() ) {
		W3DShadowTexture *text = it.getCurrentTexture();
		text->Release_Ref();
	}

	// Then clear the table
	texturePtrTable->Reset();
}

/** Find texture in cache */
W3DShadowTexture * W3DShadowTextureManager::peekTexture(const char * name)
{
	return (W3DShadowTexture*)texturePtrTable->Find( name );
}

/** Get texture from cache and increment its reference count */
W3DShadowTexture * W3DShadowTextureManager::getTexture(const char * name)
{	
	W3DShadowTexture * text = peekTexture( name );
	if ( text != NULL ) {
		text->Add_Ref();
	}
	return text;
}

/** Add texture to cache */
Bool W3DShadowTextureManager::addTexture(W3DShadowTexture *newTexture)
{
	WWASSERT (newTexture != NULL);

	// Increment the refcount on the new texture and add it to our table.
	newTexture->Add_Ref ();
	texturePtrTable->Add( newTexture );

	return true;
}

void W3DShadowTextureManager::invalidateCachedLightPositions(void)
{
	// step through each of our shadow textures and update previous light position.
	Vector3 idVec(0,0,0);

	W3DShadowTextureManagerIterator it( *this );
	for( it.First(); !it.Is_Done(); it.Next() )
	{
		W3DShadowTexture *text = it.getCurrentTexture();
		text->setLightPosHistory(idVec);
	}
}

/*
** An entry for a table of textures not found, so we can quickly determine their loss
*/
class MissingTextureClass : public HashableClass {

public:
	MissingTextureClass( const char * name ) : Name( name ) {}
	virtual	~MissingTextureClass( void ) {}

	virtual	const char * Get_Key( void )	{ return Name;	}

private:
	StringClass	Name;

};

/*
** Missing Textures
**
** The idea here, allow the system to register which textures are determined to be missing
** so that if they are asked for again, we can quickly return NULL, without searching again.
*/
void	W3DShadowTextureManager::registerMissing( const char * name )
{
	missingTextureTable->Add( NEW MissingTextureClass( name ) );
}

Bool	W3DShadowTextureManager::isMissing( const char * name )
{
	return ( missingTextureTable->Find( name ) != NULL );
}

/** Create shadow geometry from a reference W3D RenderObject*/
int W3DShadowTextureManager::createTexture(RenderObjClass *robj, const char *name)
{
	Bool res=FALSE;

	W3DShadowTexture * newTexture = NEW W3DShadowTexture;

	if (newTexture == NULL) {
		goto Error;
	}

	SET_REF_OWNER( newTexture );
	newTexture->Set_Name(name);

	res=newTexture->init(robj);

	if (res != TRUE)
	{	// load failed!
		newTexture->Release_Ref();
		goto Error;
	} else if (peekTexture(newTexture->Get_Name()) != NULL)
	{	// duplicate exists!
		newTexture->Release_Ref();	// Release the one we just loaded
		goto Error;
	} else
	{	addTexture( newTexture );
		newTexture->Release_Ref();
	}

	return 0;

Error:
	return 1;
}
