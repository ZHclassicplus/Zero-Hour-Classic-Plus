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
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////


#pragma once

#ifndef __W3DVOLUMETRICSHADOW_H_
#define __W3DVOLUMETRICSHADOW_H_

#include "matrix4.h"
#include "W3DDevice/GameClient/W3DBufferManager.h"
#include "GameClient/Shadow.h"

#include <vector>

///@todo Make the 100 below a 'better' number. Was 32, increased because of overcomplex models.
#define MAX_SHADOW_CASTER_MESHES	160	//number of meshes allowed in animated hierarchy (must be <256 since index is a byte).

class W3DShadowGeometry;	//forward reference
class W3DShadowGeometryManager;	//forward reference
struct Geometry;	//forward reference
struct PolyNeighbor;	//forward reference
class W3DVolumetricShadow;	//forward reference
struct DX11StencilVolume;		// (Multi-Core 16) WW3D2/dx11runtime.h
class Drawable;	//forward reference
class MeshClass;	//forward reference
class W3DShadowGeometryMesh;	//forward reference

struct W3DVolumetricShadowRenderTask : public W3DBufferManager::W3DRenderTask
{
	W3DVolumetricShadow	*m_parentShadow;		///<main casting object to which this volume belongs.
	UnsignedByte		m_meshIndex;		///<mesh index of volume within parent to render.
	UnsignedByte		m_lightIndex;		///<light index of volume within parent to render.
};

// ShadowManager -------------------------------------------------------------
class W3DVolumetricShadowManager
{

public:
	
	W3DVolumetricShadowManager( void );
	~W3DVolumetricShadowManager( void );
	Bool init( void );	///<initialize resources used by manager, must have valid D3D device.
	// shadow list management
	void reset( void );
	W3DVolumetricShadow* addShadow( RenderObjClass *robj, Shadow::ShadowTypeInfo *shadowInfo, Drawable *draw);	///< adds shadow caster to rendering system.
	void removeShadow(W3DVolumetricShadow *shadow);	///< removed shadow from rendering system and frees its resources.
	void removeAllShadows(void); ///< Remove all shadows.
	/// queues up a dynamic shadow caster for rendering - only used internally by shadow system.
	void addDynamicShadowTask(W3DVolumetricShadowRenderTask *task)
	{	W3DBufferManager::W3DRenderTask *oldTask=m_dynamicShadowVolumesToRender;
		m_dynamicShadowVolumesToRender=task;
		m_dynamicShadowVolumesToRender->m_nextTask=oldTask;
	}
	void invalidateCachedLightPositions(void);	///<forces shadow volumes to update regardless of last lightposition
	void loadTerrainShadows(void);

	// rendering
	void renderShadows( Bool forceStencilFill, CameraClass &camera );
	/** (G233) The processor's half of the volumes begun beside the main thread's drawing (SideJobs), once the picture's models
		* stand in their poses and with nothing of them drawn yet; renderShadows takes it up when it comes to the volumes. */
	void beginShadows( CameraClass &camera, UnsignedInt poses );
	/// ...waited for and thrown away, before a shadow comes or goes
	void dropBegunShadows( void );

	/// Draw every caster into the sun's depth buffer, before the frame itself is drawn.  Nothing
	/// reads that buffer yet; SHADOW-MAP-PLAN.md phase 2 is what makes it a shadow.
	void renderShadowMap( CameraClass &sceneCamera );
	void ReleaseResources(void);
	Bool ReAcquireResources(void);

protected:

		// to render the stencil buffer polygon to the screen
		void renderStencilShadows( void );

		W3DVolumetricShadow *m_shadowList;
		/* (G144) the list's shadows, the oldest first, a removed one's place empty until the next tidying up: a picture asks
			 the thousands of shadows of a big battle on the helpers what they need, where the walk of the list waited on each. */
		std::vector<W3DVolumetricShadow *> m_shadowSlots;
		Int m_shadowHoles;
		static void lookAtSlotJob( Int slot, void *manager );
		void prepareVolumes( void );								///< (G233) what turned, what is in view, the new silhouettes and volumes, the lists of what to draw
		static void prepareVolumesTask( void *manager );
		void finishBegunVolumes( void );						///< (G233) what of them had to wait for the main thread
		void setVisibleGround( void );							///< (G233) the box round the ground in view, which the casters are held against
		/* (G234) the shadows from a picture the sun takes (W3DVolumetricShadow.cpp, "The shadows from the sun's picture") */
		Bool aimSunPicture( CameraClass &camera );	///< where the sun stands and what it has to see: FALSE where the volumes do it
		void prepareSunCasters( void );							///< every caster whose shadow can reach the view, and where each of its meshes stands
		static void prepareSunCastersTask( void *manager );
		Bool drawSunShadows( void );								///< the picture taken, the ground and all that stands on it darkened from it
		static void lookAtSunSlotJob( Int slot, void *manager );
		static void askSunFlierJob( Int which, void *manager );		///< (G331)
		static Bool lookAtSunCaster( W3DVolumetricShadow *shadow, struct SunLook &look );
		static void placeSunCasterJob( Int index, void *manager );
		Bool m_begun;																///< (G233) beginShadows has, and nobody took it up yet
		Bool m_begunFromSun;												///< (G234) and it is the sun's casters, not the volumes
		UnsignedInt m_begunPicture;
		W3DVolumetricShadowRenderTask *m_dynamicShadowVolumesToRender;
		W3DShadowGeometryManager *m_W3DShadowGeometryManager;
};  // end class W3DVolumetricShadowManager

extern W3DVolumetricShadowManager *TheW3DVolumetricShadowManager;

// W3DVolumetricShadow ---------------------------------------------------------------------
class W3DVolumetricShadow	: public Shadow
{
	friend class W3DVolumetricShadowManager;
	friend Bool storeSunShape( W3DShadowGeometry *geometry, RenderObjClass *caster );		// (G234)
	friend void layOutSunBlocks( W3DShadowGeometry *geometry, RenderObjClass *caster );		///< (G398)

	enum														
	{
		SHADOW_DYNAMIC	=	0x1			//flag indicating a dynamic shadow caster (animated mesh).
	};

	public:

		W3DVolumetricShadow( void );
		~W3DVolumetricShadow( void );

	protected:

		virtual void release(void)	{TheW3DVolumetricShadowManager->removeShadow(this);}	///<release shadow from manager

		#if defined(_DEBUG) || defined(_INTERNAL)	
		virtual void getRenderCost(RenderCost & rc) const;
		#endif

		// tie in geometry and transformation for this shadow
		void SetGeometry( W3DShadowGeometry *geometry );
		void setShadowLengthScale(Real value) {m_shadowLengthScale = value;}
		void updateOptimalExtrusionPadding(void);	///<for immobile objects, figure out the length of extrusion needed to hit ground - expensive!
		void setOptimalExtrusionPadding(Real value)	{m_extraExtrusionPadding=value;}
		const W3DShadowGeometry *getGeometry(void) {return m_geometry;}

		void setRenderObject( RenderObjClass	*robj) {assert(m_robj==NULL); m_robj=robj;}
		RenderObjClass *getRenderObject( void ) {return m_robj;}	///< the mesh this shadow is of, for the sun's depth pass
 		void setRenderObjExtent ( Real extent) { m_robjExtent = extent; }

		// called once per frame, updates shadow volume when necessary
		void Update();
		void updateVolumes(Real zoffset);	///<update shadow volumes of all meshes in this model
		void updateMeshVolume(Int meshIndex, Int lightIndex, MeshClass *mesh, const Matrix3D *meshXform, const AABoxClass &meshBox, float floorZ);///<update shadow volume of this mesh.
		///(Multi-Core 17) whether a skinned mesh can be posed for its shadow (the checks poseSkinMesh made).
		static Bool canPoseSkinMesh(W3DShadowGeometryMesh *geomMesh, MeshClass *mesh);
		///pose a skinned mesh into the given arrays, its vertices and its face normals, so its silhouette
		///can be built from the current frame; nothing shared is touched, so helpers can pose at once.
		static void poseSkinMeshInto(W3DShadowGeometryMesh *geomMesh, MeshClass *mesh, Vector3 *verts, Vector3 *normals);
		static void releaseSkinScratch(void);	///<free the skinning scratch buffers.
		///(Multi-Core 17) a dynamic volume's silhouette and extrusion, rebuilt where updateMeshVolume left
		///it (on a helper, beside other shadows'): the pose into verts and normals for a skin, then the
		///silhouette with status for its polygons' flags, then the volume.
		void runRebuild(Int meshIndex, Int lightIndex, MeshClass *mesh, Bool skin, const Vector3 &lightPosObject,
			Real extrudeDistance, Vector3 *verts, Vector3 *normals, Byte *status);
		static void rebuildJob(Int index, void *context);	///< one deferred rebuild, a job system item
		///(Multi-Core 27) Update in two halves (W3DVolumetricShadow.cpp, above planUpdate): what Update,
		///updateVolumes and updateMeshVolume work out from this shadow and its own model alone, as a job,
		///then what they do to anything shared, in the list's order.
	public:
		struct MeshVolumePlan;
	protected:
		Int planCount(void) const;
		Bool planUpdate(MeshVolumePlan *plans, UnsignedByte *actions, Bool &parentVis);
		void commitUpdate(const MeshVolumePlan *plans, const UnsignedByte *actions, Bool parentVis);
		void planMeshVolume(MeshVolumePlan &plan, Int meshIndex, Int lightIndex, MeshClass *mesh,
			const Matrix3D *meshXform, const AABoxClass &meshBox, float floorZ);
		Bool commitMeshVolume(const MeshVolumePlan &plan, Int meshIndex, Int lightIndex);		///< (G233) TRUE: its volume is left for the main thread
		void rebuildAtOnce(Int meshIndex, Int lightIndex, MeshClass *mesh, Bool skin, const Vector3 &lightPosObject, Real extrudeDistance);	///< (G233)
		void listVolume(Int lightIndex, Int meshIndex);		///< (G233) a volume in view into the lists of what to draw
	public:
		static void planJob(Int index, void *context);	///< (Multi-Core 27) one shadow's first half, a job system item
		static void planShadow(Int index);					///< (Multi-Core 28) the same, called directly
	protected:
	public:
		///(Multi-Core 17) the manager's update pass: start deferring the dynamic rebuilds, then run them
		///all on the helpers (in no order: each writes only its own volume), before any volume is drawn.
		static void beginDeferredRebuilds(void);
		static void runDeferredRebuilds(void);
	protected:

		// rendering interface
		void RenderVolume(Int meshIndex, Int lightIndex);	///<renders a specifc volume from the model hierarchy
		///(Multi-Core 16) RenderVolume's lookups for one volume, without its draw: what the lean volume
		///draws take (W3DVolumetricShadowManager::renderShadows).  FALSE where RenderVolume draws nothing.
		Bool gatherLeanVolume(Int meshIndex, Int lightIndex, DX11StencilVolume &volume);
	public:
		/// (Multi-Core 26) W3DVolumetricShadowManager::renderShadows' gather as a job: task `index` of its list
		static void gatherLeanJob(Int index, void *context);
	protected:
		///render single mesh which could belong to a larger hierarchy (optimized for static meshes).
		void RenderMeshVolume(Int meshIndex, Int lightIndex, const Matrix3D *meshXform);
		///render single mesh which could belong to a larger hierarchy (optimized for animated meshes).
		void RenderDynamicMeshVolume(Int meshIndex, Int lightIndex, const Matrix3D *meshXform);
		void RenderMeshVolumeBounds(Int meshIndex, Int lightIndex, const Matrix3D *meshXform);	///<render bounding volume around shadow volume - for debug use.

		void setLightPosHistory(Int lightIndex, Int meshIndex, Vector3 &pos) {m_lightPosHistory[lightIndex][meshIndex]=pos;}	///<updates the last position of light
		W3DVolumetricShadow *m_next;	/// for the shadow manager list
		W3DVolumetricShadow *m_prev;	///< (G144) and back, so that one leaves it without a walk
		Int m_slot;										///< (G144) its place in the manager's m_shadowSlots

		// silhouette tools
		///(Multi-Core 17) posedVerts and posedNormals: a skin's pose (NULL for the mesh's own), status: one
		///flag byte a polygon, the caller's (they were kept in the model's shared neighbor list).
		void buildSilhouette(Int meshIndex, Vector3 *lightPosWorld, const Vector3 *posedVerts, const Vector3 *posedNormals, Byte *status);
		void addSilhouetteEdge(Int meshIndex, PolyNeighbor *visible, PolyNeighbor *hidden );
		void addNeighborlessEdges(Int meshIndex, PolyNeighbor *us );
		void addSilhouetteIndices(Int meshIndex, Short edgeStart, Short edgeEnd );
		Bool allocateSilhouette(Int meshIndex, Int numVertices );  // allocate memory for sil
		void deleteSilhouette(Int meshIndex );  // resets and frees silhouette memory
		void resetSilhouette( Int meshIndex );  // reset silhouette to empty

		// shadow volume access
		void constructVolume( Vector3 *lightPos, Real shadowExtrudeDistance, Int volumeIndex, Int meshIndex, const Vector3 *posedVerts );
		void constructVolumeVB( Vector3 *lightPosObject,Real shadowExtrudeDistance, Int volumeIndex, Int meshIndex );
		Bool allocateShadowVolume( Int volumeIndex, Int meshIndex );  // allocate mem
		void deleteShadowVolume( Int volumeIndex );  // delete all volume data
		void resetShadowVolume( Int volumeIndex, Int meshIndex );  // reset shadow volume

		// this is our current geometry we will derive the shadow from
		W3DShadowGeometry *m_geometry;
		
		RenderObjClass	*m_robj;	///<render object belonging to model casting shadow

		Real	m_shadowLengthScale;	///<scale factor used to reduce/clamp shadow length
		Bool	m_sunStands;				///< (G334) it cannot move: a house, whatever the ground under it does
		Real	m_sunLengthScale;			///< (G236) as its template has it, for the sun's picture: the volumes raise theirs at a cliff's edge
 		Real	m_robjExtent;			///<maximum possible horizontal reach of shadow from center of object.
		Real	m_extraExtrusionPadding;	///<amount to extrude shadow beyond where it would normally stop (ground level below object).

		//
		// this geometry is our actual shadow volume data, we have an array
		// of them so we can have separate shadow volume for each light source
		// casting shadows
		//

		static Geometry m_tempShadowVolume;	//scratch buffer to use by all shadows during volume construction.
		Geometry *m_shadowVolume[ MAX_SHADOW_LIGHTS ][MAX_SHADOW_CASTER_MESHES];
		W3DBufferManager::W3DVertexBufferSlot *m_shadowVolumeVB[ MAX_SHADOW_LIGHTS ][MAX_SHADOW_CASTER_MESHES];
		W3DBufferManager::W3DIndexBufferSlot *m_shadowVolumeIB[ MAX_SHADOW_LIGHTS ][MAX_SHADOW_CASTER_MESHES];
		W3DVolumetricShadowRenderTask m_shadowVolumeRenderTask[ MAX_SHADOW_LIGHTS ][MAX_SHADOW_CASTER_MESHES];
		Int m_shadowVolumeCount[MAX_SHADOW_CASTER_MESHES];  // how man shadows are valid in m_shadowVolume
		Vector3 m_lightPosHistory[ MAX_SHADOW_LIGHTS ][MAX_SHADOW_CASTER_MESHES];
		Matrix4x4 m_objectXformHistory[ MAX_SHADOW_LIGHTS ][MAX_SHADOW_CASTER_MESHES];
		UnsignedInt m_skinRebuiltOnFrame[ MAX_SHADOW_LIGHTS ][MAX_SHADOW_CASTER_MESHES];	///< render frame a skinned volume was last rebuilt on

		// silhouette building space
		Short *m_silhouetteIndex[MAX_SHADOW_CASTER_MESHES];  // silhouette vertex index list, edges occur
									 // as disjoint pairs.  The acutal size of this
									 // piece of memory must accomodate #vertices*2
		Short m_numSilhouetteIndices[MAX_SHADOW_CASTER_MESHES];  // total number of edge indices in the index
									   // array, these are pairs and therefore 
									   // always a multiple of two
		Short m_maxSilhouetteEntries[MAX_SHADOW_CASTER_MESHES];  // how big the silhouette index can hold max

		Int	  m_numIndicesPerMesh[MAX_SHADOW_CASTER_MESHES];	///<silhouette indices from each mesh.

};  // end class W3DVolumetricShadow

#endif	//__W3DVOLUMETRICSHADOW_H_
