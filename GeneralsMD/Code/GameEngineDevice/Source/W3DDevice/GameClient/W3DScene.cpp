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

// FILE: W3DScene.cpp /////////////////////////////////////////////////////////
//
// Scene manger for display using W3DDispaly.  A scene manager can customize
// the rendering process, culling, material passes ...
//
// Author: Colin Day, April 2001
//
///////////////////////////////////////////////////////////////////////////////

// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
#include "Platform/SunShadow.h"
#include <atomic>
#include <stdlib.h>
#include "Lib/Clock.h"

// USER INCLUDES //////////////////////////////////////////////////////////////
#include "Lib/BaseType.h"
#include "Common/GlobalData.h"
#include "Common/PerfTimer.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "GameLogic/Object.h"
#include "GameLogic/GameLogic.h"
#include "GameClient/Drawable.h"
#include "GameClient/DrawableInfo.h"
#include "Common/SideJobs.h"		// (G267)
#include "GameClient/GameClient.h"		// mm27: TheMMOffMapBox
#include "GameClient/ObserverCamera.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/Color.h"
#include "GameClient/PlayerColorScheme.h"
#include "GameClient/View.h"
#include "GameLogic/GhostObject.h"	// tcdiag2: the ghosts' player, for the colour probe
#include "Common/ThingTemplate.h"		// tcdiag2: the colour probe names a building's template
#include <map>
#include <string>
#include <set>
#include "W3DDevice/GameClient/HeightMap.h"
#include "W3DDevice/GameClient/W3DScene.h"
#include "WW3D2/dx8vertexbuffer.h"		// mm27: MMOffMapBox_Render
#include "WW3D2/dx8indexbuffer.h"
#include "WW3D2/vertmaterial.h"
#include "W3DDevice/GameClient/W3DWater.h"
#include "W3DDevice/GameClient/W3DInGameUI.h"
#include "W3DDevice/GameClient/W3DDynamicLight.h"
#include "W3DDevice/GameClient/W3DParticleSys.h"
#include "W3DDevice/GameClient/FireLights.h"
#include "W3DDevice/GameClient/W3DGranny.h"
#include "W3DDevice/GameClient/W3DShadow.h"
#include "W3DDevice/GameClient/W3DProjectedShadow.h"		// (G277)
#include "W3DDevice/GameClient/W3DVolumetricShadow.h"
#include "W3DDevice/GameClient/W3DStatusCircle.h"
#include "W3DDevice/GameClient/W3DCustomScene.h"
#include "W3DDevice/GameClient/W3DShroud.h"
#include "WW3D2/camera.h"
#include "WW3D2/static_sort_list.h"
#include "WW3D2/meshdrawer.h"
#include "WW3D2/dx8renderer.h"
#include "WW3D2/dx8rendererdebugger.h"	// (Multi-Core 29) the planned walk asks it off
#include "WW3D2/hlod.h"
#include "WW3D2/mesh.h"				// (Multi-Core 25) the posed bounds
#include "WW3D2/meshmdl.h"
#include "WW3D2/sortingrenderer.h"
#include "WW3D2/dx8wrapper.h"
#include "WW3D2/light.h"
#include "WW3D2/matpass.h"
#include "WW3D2/shader.h"
#include "WW3D2/dx8caps.h"
#include "WW3D2/colorspace.h"

#include "WW3D2/shdlib.h"
#include "WW3D2/dx11runtime.h"
#include "WW3D2/ffshader.h"
#include "Platform/RenderTypes.h"
#include "W3DDevice/GameClient/Module/W3DModelDraw.h"
#include "W3DDevice/GameClient/W3DView.h"		// (G35c) the tactical view's camera, for the outline fills' screen boxes
#include "Common/JobSystem.h"

#include <algorithm>
#include <new>			// (Multi-Core 25) the held lightings, made in place
#include <chrono>
#include <vector>

/* A hint that a cache line is about to be read, as in PartitionManager.cpp: it reads nothing the
	 program sees, so no result depends on it. */
#if defined(__GNUC__) || defined(__clang__)
	#define SCENE_PREFETCH(addr) __builtin_prefetch(addr)
#elif defined(_M_X64) || defined(_M_IX86)
	#include <xmmintrin.h>
	#define SCENE_PREFETCH(addr) _mm_prefetch((const char *)(addr), _MM_HINT_T0)
#elif defined(_M_ARM64)
	#include <intrin.h>
	#define SCENE_PREFETCH(addr) __prefetch(addr)
#else
	#define SCENE_PREFETCH(addr) ((void)0)
#endif

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

///////////////////////////////////////////////////////////////////////////////
// DEFINITIONS ////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////
///@todo: Remove these globals since we no longer need W3D to call them for us.
extern void DoTrees(RenderInfoClass & rinfo);
extern void DoShadows(RenderInfoClass & rinfo, Bool stencilPass);
extern void DoParticles(RenderInfoClass & rinfo);

// The Direct3D 11 cloak goes by the stealthed state, not by the opacity, which a friendly stealth
// unit swings between about a half and one: drawn by the opacity it blinked on and off.  Such a
// unit always goes in the translucent pass, after the opaque world, because the cloak bends a copy
// of the scene taken at its first draw.  theTranslucentPass is up while that pass draws.
static Bool theTranslucentPass = FALSE;

// (G267) sortOccludeesByPlayer: the picture what may stand behind a building is sorted for, and how many there were (-1: not sorted)
/* (G363) How many of a kind the view's lists take: units that may stand behind a house, houses, what is neither, what is see-through.
	 EA's 512 of each were plenty for what its camera saw of 8 players.  With the whole of a 64 player map in the view there are 11,000
	 objects, and what found its list full was drawn one by one, the old way: two thirds of the main thread's picture, and no outline
	 behind a house for any of them. */
static const Int VIEW_LIST_ROOM = 32768;
/* (G450) the scene's steps in a test run's timeline of a picture (GameEngine.cpp) */
extern void (*WW3D_PictureMarkHook)( const char *what );
extern bool WW3D_PictureMarksAll;
#define SCENE_STEP( what ) do { if (WW3D_PictureMarksAll && WW3D_PictureMarkHook) WW3D_PictureMarkHook( what ); } while (0)

static inline Int viewListRoom( Int asked )
{
	return (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_ROOM) != 0 ? asked : max( asked, VIEW_LIST_ROOM );
}

static UnsignedInt s_occludeesSortedFor = 0xffffffffu;
static Int s_occludeesSortedCount = -1;

static Bool wearsCloak( const Drawable *draw )
{
	if( !Direct3D11_Draw_Effects() )
		return FALSE;
	const StealthLookType look = draw->getStealthDrawnLook();
	const Real fade = draw->getStealthFade();
	if( look == STEALTHLOOK_VISIBLE_FRIENDLY || look == STEALTHLOOK_VISIBLE_FRIENDLY_DETECTED )
	{
		// mines force opacity 0 and must not become a lens on the ground
		if( draw->isKindOf( KINDOF_MINE ) )
			return FALSE;
		// a frame that cannot draw the cloak (a screen filter holds the target) draws him by opacity
		return Direct3D11_Takes_Draw_Effect( DRAW_EFFECT_CLOAK );
	}
	// revealed fades in the translucent pass so the heat can come up from nothing
	if( look == STEALTHLOOK_VISIBLE_DETECTED && fade < 0.99f )
		return Direct3D11_Takes_Draw_Effect( DRAW_EFFECT_REVEALED );
	return FALSE;
}

// No texturing, no zbuffer reading/writing, primary gradient, no
// blending, no fogging - mostly for use in solid-colored opaque objects.
#define SC_PLAYER_COLOR ( SHADE_CNST(ShaderClass::PASS_ALWAYS, ShaderClass::DEPTH_WRITE_DISABLE, ShaderClass::COLOR_WRITE_ENABLE, \
	ShaderClass::SRCBLEND_ONE, ShaderClass::DSTBLEND_ZERO, ShaderClass::FOG_DISABLE, ShaderClass::GRADIENT_MODULATE, ShaderClass::SECONDARY_GRADIENT_DISABLE, \
	ShaderClass::TEXTURING_DISABLE, ShaderClass::ALPHATEST_DISABLE, ShaderClass::CULL_MODE_ENABLE, \
	ShaderClass::DETAILCOLOR_DISABLE, ShaderClass::DETAILALPHA_DISABLE) )
static ShaderClass PlayerColorShader(SC_PLAYER_COLOR);

// The player's option, gated by the stencil buffer the markers need. Asked per frame and never
// written back: a device reset that loses the stencil for a moment must not clear the option.
static Bool behindBuildingMarkersEnabled()
{
	return TheGlobalData->m_enableBehindBuildingMarkers && DX8Wrapper::Has_Stencil();
}

//=============================================================================
// RTS3DScene::RTS3DScene
//=============================================================================
/** */
//=============================================================================
RTS3DScene::RTS3DScene()
{
	m_sceneObjectsValid = FALSE;		// (G256)
	setName("RTS3DScene");
	m_drawTerrainOnly = false;
	m_numGlobalLights=0;
	Int i;	// VC6 for-scope leak
	for (i=0; i<LightEnvironmentClass::MAX_LIGHTS; i++)
	{	m_globalLight[i]=NULL;
		m_infantryLight[i]=NEW_REF( LightClass, (LightClass::DIRECTIONAL) );
	}

	m_scratchLight = NEW_REF( LightClass, (LightClass::DIRECTIONAL) );
//	REF_PTR_SET(m_globalLight[lightIndex], pLight);

#if defined(_DEBUG) || defined(_INTERNAL)
	if (TheGlobalData->m_shroudOn)
		m_shroudMaterialPass = NEW_REF(W3DShroudMaterialPassClass,());
	else
		m_shroudMaterialPass = NULL;
#else
	m_shroudMaterialPass = NEW_REF(W3DShroudMaterialPassClass,());
#endif

	m_maskMaterialPass = NEW_REF(W3DMaskMaterialPassClass,());
	m_customPassMode = SCENE_PASS_DEFAULT;

	m_heatVisionMaterialPass = NEW_REF(MaterialPassClass,());
	m_heatVisionOnlyPass = NEW_REF(MaterialPassClass,());
	VertexMaterialClass *heatVisionMtl = NEW_REF(VertexMaterialClass,());
	heatVisionMtl->Set_Lighting(true);
	heatVisionMtl->Set_Ambient(0,0,0);
	heatVisionMtl->Set_Diffuse(0.02f,0.01f,0.00f);
	heatVisionMtl->Set_Emissive(0.5f,0.2f,0.0f);
	m_heatVisionMaterialPass->Set_Material(heatVisionMtl);
	ShaderClass heatVisionShader=ShaderClass::_PresetAdditiveSolidShader;
	heatVisionShader.Set_Depth_Compare(ShaderClass::PASS_EQUAL);
	m_heatVisionMaterialPass->Set_Shader(heatVisionShader);
	heatVisionMtl->Release_Ref();
	heatVisionShader.Set_Depth_Compare(ShaderClass::PASS_LEQUAL);
	heatVisionShader.Set_Depth_Mask(ShaderClass::DEPTH_WRITE_DISABLE);
	m_heatVisionOnlyPass->Set_Material(heatVisionMtl);
	m_heatVisionOnlyPass->Set_Shader(heatVisionShader);


//	VertexMaterialClass *frenzyMtl = NEW_REF(VertexMaterialClass,());
//	frenzyMtl->Set_Lighting(TRUE);
//	frenzyMtl->Set_Ambient(  0, 0, 0 );
//	frenzyMtl->Set_Diffuse(  1.0f, 0.0f, 0.0f );
//	frenzyMtl->Set_Emissive( 1.0f, 0.0f, 0.0f );
//	m_frenzyMaterialPass = NEW_REF(MaterialPassClass,());
//	m_frenzyMaterialPass->Set_Material(frenzyMtl);
//	frenzyMtl->Release_Ref();
//	ShaderClass frenzyShader=ShaderClass::_PresetMultiplicativeShader;
//	frenzyShader.Set_Depth_Compare(ShaderClass::PASS_EQUAL);
//	frenzyShader.Set_Depth_Mask(ShaderClass::DEPTH_WRITE_DISABLE);
//	m_frenzyMaterialPass->Set_Shader(frenzyShader);

  
	//Allocate memory to hold queue of visible renderobjects that need to be drawn last
	//because they are forced translucent.
	m_translucentObjectsCount = 0;
	if (TheGlobalData && TheGlobalData->m_maxVisibleTranslucentObjects)
		m_translucentObjectsBuffer = NEW RenderObjClass* [viewListRoom(TheGlobalData->m_maxVisibleTranslucentObjects)];
	else
		m_translucentObjectsBuffer = NULL;

	m_numPotentialOccluders=0;
	m_numPotentialOccludees=0;
	m_numNonOccluderOrOccludee=0;
	m_occludedObjectsCount=0;

	m_potentialOccluders=NULL;
	m_potentialOccludees=NULL;
	m_nonOccludersOrOccludees=NULL;

	//Modify the shader to make occlusion transparent
	ShaderClass shader = PlayerColorShader;
	shader.Set_Src_Blend_Func(ShaderClass::SRCBLEND_SRC_ALPHA);
	shader.Set_Dst_Blend_Func(ShaderClass::DSTBLEND_ONE_MINUS_SRC_ALPHA);

    m_potentialOccluders = NEW RenderObjClass* [viewListRoom(TheGlobalData->m_maxVisibleOccluderObjects)];
	m_potentialOccludees = NEW RenderObjClass* [viewListRoom(TheGlobalData->m_maxVisibleOccludeeObjects)];
	m_nonOccludersOrOccludees = NEW RenderObjClass* [viewListRoom(TheGlobalData->m_maxVisibleNonOccluderOrOccludeeObjects)];

#ifdef USE_NON_STENCIL_OCCLUSION
	for (i=0; i<MAX_PLAYER_COUNT; i++)
	{	m_occludedMaterialPass[i]=NEW_REF(MaterialPassClass,());
		VertexMaterialClass * vmtl = NEW_REF(VertexMaterialClass,());
		vmtl->Set_Lighting(true);
		vmtl->Set_Ambient(0,0,0);	//we're only using emissive so kill all other lights.
		vmtl->Set_Diffuse(0,0,0);
		m_occludedMaterialPass[i]->Set_Material(vmtl);
		m_occludedMaterialPass[i]->Set_Shader(shader);
		vmtl->Release_Ref();	//material pass is holding the pointer so release ref.
	}
#else
	for (i=0; i<MAX_PLAYER_COUNT; i++)
		m_occludedMaterialPass[i]=NULL;
#endif

}  // end RTS3DScene

//=============================================================================
// RTS3DScene::~RTS3DScene
//=============================================================================
/** */
//=============================================================================
RTS3DScene::~RTS3DScene()
{
	Int i;	// VC6 for-scope leak
	for (i=0; i<LightEnvironmentClass::MAX_LIGHTS; i++)
	{
		REF_PTR_RELEASE(m_globalLight[i]);
		REF_PTR_RELEASE(m_infantryLight[i]);
	}

	REF_PTR_RELEASE(m_scratchLight);

	REF_PTR_RELEASE(m_shroudMaterialPass);

	REF_PTR_RELEASE(m_maskMaterialPass);

	REF_PTR_RELEASE(m_heatVisionMaterialPass);

	REF_PTR_RELEASE(m_heatVisionOnlyPass);

	if (m_translucentObjectsBuffer)
		delete [] m_translucentObjectsBuffer;

	if (m_nonOccludersOrOccludees)
		delete [] m_nonOccludersOrOccludees;

	if (m_potentialOccludees)
		delete [] m_potentialOccludees;

	if (m_potentialOccluders)
		delete [] m_potentialOccluders;

	for (i=0; i<MAX_PLAYER_COUNT; i++)
	{	REF_PTR_RELEASE(m_occludedMaterialPass[i]);
	}

	for (size_t spent = 0; spent < m_spentDynamicLights.size(); ++spent)
		m_spentDynamicLights[spent]->Release_Ref();

}  // end ~RTS3DScene


void	RTS3DScene::setGlobalLight(LightClass *pLight, Int lightIndex)
{
	if (m_numGlobalLights < (lightIndex+1))
		m_numGlobalLights=(lightIndex+1);
	REF_PTR_SET(m_globalLight[lightIndex], pLight);
}

/**Find all objects which need to be drawn in a special way because they are occluded by other
objects.
@todo:  Need some kind of scene subdivision or find way to use Partition manger to speed up the ray
intersection tests.  Maybe truncate the ray to terrain length before using it?
*/
void RTS3DScene::flagOccludedObjects(CameraClass * camera)
{
	Vector3 camPosition=camera->Get_Position();

	//Find which objects are actually occluded
	RenderObjClass **occludee=m_potentialOccludees;
	LineSegClass lineseg;
	CastResultStruct result;
	Bool hit=FALSE;
	Vector3 newEndPoint;
	result.ComputeContactPoint=false;
	RayCollisionTestClass raytest(lineseg,&result,COLL_TYPE_ALL,false,false);
	raytest.CollisionType=COLL_TYPE_ALL;

	m_occludedObjectsCount=0;

	for (Int i=0; i<m_numPotentialOccludees; i++,occludee++)
	{
		// Per occludee. This was declared once outside the loop and never cleared, so the first
		// object found to be behind a building made every object after it in the list "occluded"
		// too - whatever was actually in front of it, and with no occluder to point at. On a busy
		// screen that is most of the list drawn through the see-through path for nothing.
		hit=FALSE;
		result.StartBad = false;
		result.Fraction = 1.0f;

		raytest.Ray.Set(camPosition,(*occludee)->Get_Position());

		RenderObjClass **occluder=m_potentialOccluders;

		//Check this object against all other possible blocking objects
		for (Int j=0; j<m_numPotentialOccluders; j++,occluder++)
		{
			// Do a quick ray-sphere test (Graphics Gems I,  p388)
			RenderObjClass *robj=*occluder;

			const SphereClass *sphere = &robj->Get_Bounding_Sphere();

			// make a vector from the ray origin to the sphere center
			Vector3 sphere_vector(sphere->Center - raytest.Ray.Get_P0());
			
			// get the dot product between the sphere_vector and the ray vector
			Real Alpha = Vector3::Dot_Product(sphere_vector, raytest.Ray.Get_Dir());

			Real Beta = sphere->Radius * sphere->Radius - (Vector3::Dot_Product(sphere_vector, sphere_vector) - Alpha * Alpha);

			if(Beta < 0.0f)
				continue;	//no intersection
				
			//Do a more accurate test against object geometry
			if (robj->Cast_Ray(raytest))
			{
				//Found an object closer than last closest object
				//Adjust our results and refine search
				raytest.CollidedRenderObj = robj;
				hit=TRUE;
				//reset the result space for next test
				result.StartBad = false; result.Fraction = 1.0f;
				break;
			}
		}
		if (hit)
		{	//ocludee was blocked by something so flag it for custom rendering
			DrawableInfo *drawInfo=(DrawableInfo *)(*occludee)->Get_User_Data();
			drawInfo->m_flags |= DrawableInfo::ERF_IS_OCCLUDED;
			m_potentialOccludees[m_occludedObjectsCount++] = *occludee;
		}
	}
}

//=============================================================================
/** One object of castRay's walk: a quick ray-sphere test (Graphics Gems I, p388), then the geometry.
	* A hit shortens the ray to end on it, so a later object has to be nearer to count. */
static Bool castRayAgainst(RenderObjClass *robj, RayCollisionTestClass &tempRayTest, RayCollisionTestClass &raytest)
{
	const SphereClass *sphere = &robj->Get_Bounding_Sphere();
	Vector3 sphere_vector(sphere->Center - tempRayTest.Ray.Get_P0());
	Real Alpha = Vector3::Dot_Product(sphere_vector, tempRayTest.Ray.Get_Dir());
	Real Beta = sphere->Radius * sphere->Radius - (Vector3::Dot_Product(sphere_vector, sphere_vector) - Alpha * Alpha);
	if (Beta < 0.0f || !robj->Cast_Ray(tempRayTest))
		return FALSE;

	raytest.CollidedRenderObj = robj;
	Vector3 newEndPoint;
	tempRayTest.Ray.Compute_Point(tempRayTest.Result->Fraction,&newEndPoint);
	tempRayTest.Ray.Set(raytest.Ray.Get_P0(),newEndPoint);
	//intersection point is at the end of shortened ray, so adjust fraction to 1.0
	tempRayTest.Result->Fraction=1.0f;
	return TRUE;
}

//=============================================================================
// RTS3DScene::castRay
//=============================================================================
/** Does a ray intersection test against objects in our scene.
	By default, it only tests objects determined to be visible to the user.
	Setting testAll forces it to test all objects in the scene.
	CollisionType is used as a mask to ignore certain types of objects.
 */
//=============================================================================
Bool RTS3DScene::castRay(RayCollisionTestClass & raytest, Bool testAll, Int collisionType)
{
// this shouldn't be necessary here, and would be an undesirable performance hit.
// if you ever add or modify code here, it MIGHT become necessary... so do so with caution. (srj)
//#ifdef DIRTY_CONDITION_FLAGS
//	StDrawableDirtyStuffLocker lockDirtyStuff;
//#endif

	//temporary results for each object tested
	CastResultStruct result;
	RayCollisionTestClass tempRayTest(raytest.Ray,&result);
	Bool hit=FALSE;

	tempRayTest.CollisionType = COLL_TYPE_ALL;
	//check if a mesh is translucent before colliding with it. Skips headlights, etc.
	tempRayTest.CheckTranslucent = true;

	if (testAll)
	{
		RefRenderObjListIterator it(&RenderList);
		for (it.First(); !it.Is_Done(); it.Next())
		{
			RenderObjClass *robj = it.Peek_Obj();
			if ((robj->Get_Collision_Type() & collisionType) && castRayAgainst(robj, tempRayTest, raytest))
				hit = TRUE;
		}
	}
	else
	{
		// The visible ones only (m_visibleObjects, see Add_Render_Object): about 145 of 900 render
		// objects late in a 4-player match.  The mouse-over pick runs once a client frame, undrawn
		// frames included, and the walk past the other 750 was two thirds of its time.
		for (size_t i = 0; i < m_visibleObjects.size(); ++i)
		{
			RenderObjClass *robj = m_visibleObjects[i];
			if (robj && (robj->Get_Collision_Type() & collisionType) && robj->Is_Really_Visible() && castRayAgainst(robj, tempRayTest, raytest))
				hit = TRUE;
		}
	}

	//Store results of ray intersection test including a clipped ray that ends on object.
	raytest.Ray=tempRayTest.Ray;
	return hit;
}

//=============================================================================
// RTS3DScene::Add_Render_Object / Remove_Render_Object / Remove_All_Render_Objects
//=============================================================================
/** m_visibleObjects holds every object in the scene whose visible bit is set, in RenderList order,
	* so a walk over it that asks Is_Really_Visible meets what a walk over RenderList would.  An
	* object joins the scene without the bit (DEFAULT_BITS) and only Visibility_Check sets it, so the
	* list is what that check left, plus an object that comes back still carrying the bit from an
	* earlier stay.  A removed object is nulled rather than erased, keeping the order, which is the
	* tie-break of castRay and the order the render loop queues in; the scene's reference is what
	* kept it alive. */
//=============================================================================
static const size_t UNREADY_MOST = 32768;		// (G378)

void RTS3DScene::Add_Render_Object(RenderObjClass * obj)
{
	const bool listed = RenderList.Contains(obj);
	SimpleSceneClass::Add_Render_Object(obj);
	if (!listed && m_sceneObjectsValid)		// (G446)
	{
		obj->Set_Scene_Number(++m_sceneNumber);
		m_sceneObjects.push_back(obj);
		m_sceneNumbers.push_back(m_sceneNumber);
		m_sceneChanged = TRUE;
	}
	if (!listed && obj->Is_Visible())
	{
		m_visibleItself.push_back((UnsignedInt)m_visibleObjects.size());
		m_visibleObjects.push_back(obj);
	}
	if (!listed && (obj->Class_ID() == RenderObjClass::CLASSID_HLOD || obj->Class_ID() == RenderObjClass::CLASSID_MESH))		// (G378)
	{
		if (m_unready.size() >= UNREADY_MOST)		// nothing is drawn in this run: they need no getting ready
		{
			m_unready.clear();
			m_unreadyNext = 0;
		}
		m_unready.push_back(obj);
	}
}

/** (G446) All that is in the scene, read from the list's links, one after the other all over the memory: a third of a millisecond with ten thousand of
	* them, and that was so in every picture of a battle, because something always came or left.  Now only at the start of a map. */
void RTS3DScene::readSceneObjects( void )
{
	m_sceneObjects.clear();
	m_sceneNumbers.clear();
	RefRenderObjListIterator it(&RenderList);
	for (it.First(); !it.Is_Done(); it.Next())
		m_sceneObjects.push_back(it.Peek_Obj());
	std::reverse(m_sceneObjects.begin(), m_sceneObjects.end());
	m_sceneNumbers.reserve(m_sceneObjects.size());
	m_sceneNumber = 0;
	for (size_t i = 0; i < m_sceneObjects.size(); ++i)
	{
		m_sceneObjects[i]->Set_Scene_Number(++m_sceneNumber);
		m_sceneNumbers.push_back(m_sceneNumber);
	}
	m_sceneGone = 0;
	m_sceneObjectsValid = TRUE;
}

/** (G446) The places of what has left closed up; every one keeps its number, so nothing is written to the objects themselves. */
void RTS3DScene::closeUpSceneObjects( void )
{
	size_t to = 0;
	for (size_t i = 0; i < m_sceneObjects.size(); ++i)
	{
		if (m_sceneObjects[i] == NULL)
			continue;
		m_sceneObjects[to] = m_sceneObjects[i];
		m_sceneNumbers[to++] = m_sceneNumbers[i];
	}
	m_sceneObjects.resize(to);
	m_sceneNumbers.resize(to);
	m_sceneGone = 0;
}

/** (G378) At its first draw a mesh is registered with the renderer, its textures are made for Direct3D 11, and the mesh drawer lays it and
	* them on its shelves.  With the view moved to where a few players had built for ten minutes it was the first draw of a few hundred of
	* them at once: pictures of 15 to 25 milliseconds.  So all that comes into the scene, seen or not, is gone through once, a
	* little of it behind each picture, and is ready when the view gets there. */
void RTS3DScene::getReadyAhead( void )
{
	extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
	static Bool s_asked = FALSE, s_off = FALSE;
	if (!s_asked)
	{
		s_asked = TRUE;
		s_off = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900029, NULL );		// a test run without it
	}
	if (m_unreadyNext >= m_unready.size() || s_off)
	{
		m_unready.clear();
		m_unreadyNext = 0;
		return;
	}
	extern Bool TheMenuCurtainDown;		// (G407) nobody sees these pictures: all of it at once
	const Real BUDGET_MS = TheMenuCurtainDown ? 10000.0f : 0.3f;
	const Int LOOKED_AT_MOST = TheMenuCurtainDown ? (Int)UNREADY_MOST : 400;
	const Int64 begun = Clock_Ticks();
	Int looked = 0, made = 0;
	Real spent = 0.0f;
	while (m_unreadyNext < m_unready.size() && looked < LOOKED_AT_MOST && spent < BUDGET_MS)
	{
		RenderObjClass *const robj = m_unready[ m_unreadyNext++ ];
		if (robj == NULL)
			continue;		// it has left the scene
		const Int its = robj->Class_ID() == RenderObjClass::CLASSID_HLOD ? static_cast<HLodClass *>( robj )->Get_Ready_Ahead()
			: static_cast<MeshClass *>( robj )->Get_Ready_Ahead();
		made += its;
		if (its > 0 || (++looked & 15) == 0)
			spent = (Real)((Clock_Ticks() - begun) * 1000.0 / Clock_Ticks_Per_Second());
	}
#ifdef DEBUG_LOGGING
	static UnsignedInt s_made = 0, s_looked = 0, s_pictures = 0;
	static Real s_spent = 0.0f, s_longest = 0.0f;
	s_made += made;
	s_looked += looked;
	s_spent += (Real)((Clock_Ticks() - begun) * 1000.0 / Clock_Ticks_Per_Second());
	s_longest = __max( s_longest, (Real)((Clock_Ticks() - begun) * 1000.0 / Clock_Ticks_Per_Second()) );
	if (++s_pictures >= 2000 || (m_unreadyNext >= m_unready.size() && s_made > 200))
	{
		DEBUG_LOG(( "READY AHEAD: %u things made for the first draw of what came into the scene, in %u pictures, %.1f ms in all, %.2f ms the longest; %u of them still to look at\n",
			s_made, s_pictures, s_spent, s_longest, (UnsignedInt)( m_unready.size() - m_unreadyNext ) ));
		s_made = s_looked = s_pictures = 0;
		s_spent = s_longest = 0.0f;
	}
#endif
}

void RTS3DScene::Remove_Render_Object(RenderObjClass * obj)
{
	std::replace(m_visibleObjects.begin(), m_visibleObjects.end(), obj, (RenderObjClass *)NULL);
	if (m_unreadyNext < m_unready.size())		// (G378)
		std::replace(m_unready.begin() + m_unreadyNext, m_unready.end(), obj, (RenderObjClass *)NULL);
	if (m_sceneObjectsValid)		// (G446)
	{
		const size_t place = std::lower_bound(m_sceneNumbers.begin(), m_sceneNumbers.end(), obj->Get_Scene_Number()) - m_sceneNumbers.begin();
		if (place < m_sceneObjects.size() && m_sceneObjects[place] == obj)
		{
			m_sceneObjects[place] = NULL;
			++m_sceneGone;
			m_sceneChanged = TRUE;
		}
		else if (RenderList.Contains(obj))
			m_sceneObjectsValid = FALSE;
	}
	SimpleSceneClass::Remove_Render_Object(obj);
}

void RTS3DScene::Remove_All_Render_Objects(void)
{
	m_visibleObjects.clear();
	m_unready.clear();
	m_unreadyNext = 0;
	m_sceneObjectsValid = FALSE;
	SimpleSceneClass::Remove_All_Render_Objects();
}

//=============================================================================
// posedPartsInView
//=============================================================================
/** A model whose animation carries it out of its bind pose (W3DModelDraw's animLeavesBindPose) is
  * in view when its parts are, as they stand now. */
//=============================================================================
static Bool posedPartsInView(RenderObjClass *robj, CameraClass *camera)
{
	SphereClass posed;
	return W3DModelDraw::getPosedBoundingSphere(robj, posed) && !camera->Cull_Sphere(posed);
}

//=============================================================================
// chooseLODByScreenSize
//=============================================================================
/** A model with more than one level of detail draws the coarsest level whose MaxScreenSize still
  * holds the share of the screen its bounding sphere covers.  W3D keeps the levels coarsest first,
  * the full model last with no limit.  WW3D's own way, Prepare_LOD and the predictive optimizer's
  * polygon budget, only ever steps a model up, so it is not used.
  *
  * Only the draw follows the camera.  Bones are the HTree's, which every level shares; bounds and
  * sub-object lists take in every level and Cast_Ray the top one, so nothing the logic, a pick or
  * a bone lookup reads changes with the level drawn.  A single-level model, every retail one, is
  * left alone.
  *
  * A model standing on a limit flipped as the camera only turned, so a level is left only past a
  * margin: a coarser one is taken once the area is LOD_SCREEN_SIZE_MARGIN under its limit, and the
  * level drawn is kept until the area is that much over the level's own, so a coarse level can
  * draw 20% of area past the limit its art gives.  20% of the area is about 10% of the distance.  The level drawn, HLodClass::CurLod, is the only state. */
//=============================================================================
static const Real LOD_SCREEN_SIZE_MARGIN = 0.2f;

static Int coarsestLODHolding(HLodClass *hlod, Int count, Real area)
{
	Int lod = 0;
	while (lod < count - 1 && hlod->Get_Max_Screen_Size(lod) < area)
		++lod;
	return lod;
}

static void chooseLODByScreenSize(RenderObjClass *robj, CameraClass &camera)
{
	if (robj->Class_ID() != RenderObjClass::CLASSID_HLOD)
		return;
	HLodClass *hlod = (HLodClass *)robj;
	const Int count = hlod->Get_LOD_Count();
	if (count < 2)
		return;
	const Real area = hlod->Get_Screen_Size(camera);
	const Int drawn = hlod->Get_LOD_Level();
	// the coarsest level with the margin to spare, and the coarsest one still holding the area
	// stretched by the margin; the second is never finer than the first
	const Int withRoom = coarsestLODHolding(hlod, count, area / (1.0f - LOD_SCREEN_SIZE_MARGIN));
	const Int stretched = coarsestLODHolding(hlod, count, area / (1.0f + LOD_SCREEN_SIZE_MARGIN));
	if (withRoom < drawn)
		hlod->Set_LOD_Level(withRoom);
	else if (stretched > drawn)
		hlod->Set_LOD_Level(stretched);
}

/** Visibility_Check's walk is a linked list of objects scattered over the heap, most of them off the
	* screen and done with in a few tests, so the walk is mostly waiting for each one to arrive.  This
	* asks for the one two ahead: its vtable pointer and bits at the start, its cached bounding sphere
	* about 100 bytes in.  A layout change only makes the second hint miss. */
static inline void prefetchAhead(RefRenderObjListIterator it)
{
	it.Next();
	if (it.Is_Done())
		return;
	it.Next();
	if (it.Is_Done())
		return;
	const char *obj = (const char *)it.Peek_Obj();
	SCENE_PREFETCH(obj);
	SCENE_PREFETCH(obj + 100);
}

/** Mirror Madness mm27: a ghost - a building as the fog keeps it, last seen - standing under the lid of an off-map box
	* (GameClient.h, MMOffMapBox).  Its object is hidden there by GameClient::update; the ghost has no drawable to hide. */
static inline Bool mmOffMapBoxHidesGhost(const DrawableInfo *drawInfo, RenderObjClass *robj)
{
	if (TheMMOffMapBox.count == 0 || drawInfo == NULL || drawInfo->m_drawable != NULL || drawInfo->m_ghostObject == NULL)
		return FALSE;
	const Vector3 at = robj->Get_Position();
	return TheMMOffMapBox.covers(at.X, at.Y, at.Z);
}

/* (G247) The view test on the job pool.  The scene holds some nine thousand objects late in a big match, scattered over the heap, and
	 one in six is in view: the walk above was half a millisecond of every picture, nearly all of it waiting for objects that are not.
	 The helpers ask each its sphere and hide what is out of view; the main thread goes on, in the list's order, with those left, and
	 fills the lists as ever. */
enum ViewAnswer
{
	VIEW_OUT,
	VIEW_IN,						///< in view, the rest for the main thread to ask
	VIEW_BY_POSE,				///< out by its sphere, but it culls by its posed parts, which only the main thread asks
	/* (G256) In view and sorted: its visible bit and its flags are set, and the main thread only puts it into the lists these bits
		 name.  What the walk asked of each of the 1,500 objects in view - its drawable, the look of it, its kinds - came from a dozen
		 places in memory each, and the walk was a quarter of a millisecond of the picture for it. */
	VIEW_SORTED					= 0x80,
	VIEW_TRANSLUCENT		= 0x40,
	VIEW_OCCLUDER				= 0x20,
	VIEW_OCCLUDEE				= 0x10,
	VIEW_NEITHER				= 0x08
};
static const Int VIEW_TEST_CHUNK = 256;

/* (G422) What a player remembers of the buildings in his fog are models without a drawable, all of them lit the one way.  The main thread
	 drew every one of them itself: late in a match of 64, with the whole map in view, 4 ms of a picture's 10.  They go with what neither
	 hides nor is hidden: the walk's plan, and the mesh drawer, for which most of them are in every picture as they were in the last. */
/// a detected thing's glow alone, as an enemy sees it; "900049:2" in a test shows every glow so (what a replay's watcher sees has its model too)
static Bool glowsAlone( const Drawable *draw )
{
#ifdef DEBUG_LOGGING
	static Int s_all = -1;
	if (s_all < 0)
	{
		extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
		std::vector< UnsignedInt > values;
		s_all = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900049, &values ) && !values.empty() && values.back() == 2 ? 1 : 0;
	}
	if (s_all)
		return TRUE;
#endif
	return draw->getStealthLook() == STEALTHLOOK_VISIBLE_DETECTED;
}

static Bool s_ghostsWithTheWalk = FALSE;		///< in the view that was tested last
static void dropBegunOutlines( void );		///< (G459) before the lists they are worked out from change
static inline Bool isGhost( const DrawableInfo *drawInfo )
{
	return drawInfo != NULL && drawInfo->m_drawable == NULL && drawInfo->m_ghostObject != NULL;
}

struct ViewTest
{
	RenderObjClass **objects;
	UnsignedByte *answers;
	Int count;
	const CameraClass *camera;
	Bool sorts;						///< the helpers sort too
	Bool markers;					///< the behind-building markers are on
	Int currentFrame;			///< for them: Visibility_Check's
};

/** (G256) One object in view as Visibility_Check's walk sorts it when there is room in every list; the walk does it over when
	* there is none.  Writes only the object's visible bit and its drawable's flags. */
static UnsignedByte sortInView(RenderObjClass *robj, const ViewTest &test)
{
	if (robj->Class_ID() == RenderObjClass::CLASSID_HLOD && ((HLodClass *)robj)->Get_LOD_Count() > 1)
		return VIEW_IN;			// it picks a level by the camera: the main thread's
	DrawableInfo *drawInfo = (DrawableInfo *)robj->Get_User_Data();
	Drawable *draw = drawInfo ? drawInfo->m_drawable : NULL;
	if (draw == NULL)
	{
		if (drawInfo != NULL && drawInfo->m_ghostObject != NULL)
		{
			if (!s_ghostsWithTheWalk)
				return VIEW_IN;		// mmOffMapBoxHidesGhost
			robj->Set_Visible(true);
			return VIEW_SORTED | VIEW_NEITHER;		// (G422)
		}
		robj->Set_Visible(true);
		return VIEW_SORTED;
	}
	if (draw->isDrawableEffectivelyHidden() || draw->getFullyObscuredByShroud())
	{
		drawInfo->m_flags = DrawableInfo::ERF_IS_NORMAL;
		robj->Set_Visible(false);
		return VIEW_OUT;
	}
	Int flags = DrawableInfo::ERF_IS_NORMAL;
	UnsignedByte answer = VIEW_SORTED;
	if (draw->getEffectiveOpacity() != 1.0f)
	{
		flags |= DrawableInfo::ERF_IS_TRANSLUCENT;
		answer |= VIEW_TRANSLUCENT;
	}
	if (test.markers)
	{
		if (draw->isKindOf(KINDOF_STRUCTURE))
		{
			flags |= DrawableInfo::ERF_POTENTIAL_OCCLUDER;
			answer |= VIEW_OCCLUDER;
		}
		else if (draw->getObjectForDraw().hasObject &&
				(draw->isKindOf(KINDOF_SCORE) || draw->isKindOf(KINDOF_SCORE_CREATE) || draw->isKindOf(KINDOF_SCORE_DESTROY) || draw->isKindOf(KINDOF_MP_COUNT_FOR_VICTORY)) &&
				draw->getObjectForDraw().safeOcclusionFrame <= test.currentFrame)
		{
			flags |= DrawableInfo::ERF_POTENTIAL_OCCLUDEE;
			answer |= VIEW_OCCLUDEE;
		}
		else if (flags == DrawableInfo::ERF_IS_NORMAL)
		{
			flags |= DrawableInfo::ERF_IS_NON_OCCLUDER_OR_OCCLUDEE;
			answer |= VIEW_NEITHER;
		}
	}
	drawInfo->m_flags = flags;
	robj->Set_Visible(true);
	return answer;
}

static void viewTestJob(Int chunk, void *context)
{
	const ViewTest &test = *(const ViewTest *)context;
	const Int end = min(test.count, (chunk + 1) * VIEW_TEST_CHUNK);
	for (Int i = chunk * VIEW_TEST_CHUNK; i < end; ++i)
	{
		if (i + 6 < end)
		{
			SCENE_PREFETCH((const char *)test.objects[i + 6]);
			SCENE_PREFETCH((const char *)test.objects[i + 6] + 100);
		}
		RenderObjClass *robj = test.objects[i];
		UnsignedByte answer = VIEW_OUT;
		if (robj == NULL)		// (G446) it has left
		{
			test.answers[i] = VIEW_OUT;
			continue;
		}
		if (robj->Is_Force_Visible())
			answer = VIEW_IN;
		else if (!robj->Is_Hidden())
		{
			if (!test.camera->Cull_Sphere(robj->Get_Bounding_Sphere()))
				answer = test.sorts ? sortInView(robj, test) : (UnsignedByte)VIEW_IN;
			else if (W3DModelDraw::isPosedCullModel(robj))
				answer = VIEW_BY_POSE;
		}
		if (answer == VIEW_OUT)
			robj->Set_Visible(false);
		test.answers[i] = answer;
	}
}

/** (G404) Beside a step the answer is the one taken for the picture (Drawable::takeLookForDraw). */
static inline Bool seenInTheWater( const Drawable *draw )
{
	extern Bool Drawable_seenInTheWater( const Drawable *draw );
	return LogicThread::isInsideWindow() ? draw->getDrawsInMirror() : Drawable_seenInTheWater( draw );
}

//=============================================================================
// RTS3DScene::Visibility_Check
//=============================================================================
/** Custom visibility check method for the RTS3DScene, we can put optimized
  * culling methods in here */
//=============================================================================
void RTS3DScene::Visibility_Check(CameraClass * camera)
{
#ifdef DIRTY_CONDITION_FLAGS
	StDrawableDirtyStuffLocker lockDirtyStuff;
#endif

	RefRenderObjListIterator it(&RenderList);
	DrawableInfo *drawInfo = NULL;
	Drawable	*draw = NULL;
	RenderObjClass * robj;

	dropBegunOutlines();
	m_numPotentialOccluders=0;
	m_numPotentialOccludees=0;
	m_translucentObjectsCount=0;
	m_numNonOccluderOrOccludee=0;
	m_visibleObjects.clear();
	m_visibleItself.clear();
	s_ghostsWithTheWalk = !ShaderClass::Is_Backface_Culling_Inverted() && TheMMOffMapBox.count == 0 && DX8Wrapper::Has_Stencil()
		&& (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_GHOSTS) == 0;		// (G422)

	Int currentFrame=0;
	if (TheGameLogic) currentFrame = TheGameLogic->getFrame();
	if (currentFrame <= TheGlobalData->m_defaultOcclusionDelay)
		currentFrame = TheGlobalData->m_defaultOcclusionDelay+1;	//make sure occlusion is enabled when game starts (frame 0).


	if (ShaderClass::Is_Backface_Culling_Inverted()) 
	{	//we are rendering reflections
		///@todo: Have better flag to detect reflection pass
		const Bool modernFullMirror = TheWaterRenderObj && TheWaterRenderObj->isModernFullMirror();

		// Loop over all top-level RenderObjects in this scene. If the bounding sphere is not in front
		// of all the frustum planes, it is invisible.
		for (it.First(); !it.Is_Done(); it.Next()) {

			robj = it.Peek_Obj();
			prefetchAhead(it);

			draw=NULL;
			drawInfo = (DrawableInfo *)robj->Get_User_Data();
			if (drawInfo)
				draw=drawInfo->m_drawable;

			// The Modern mirror admits ordinary scene models, but the cursor and order feedback
			// are still UI even when their models live in the world scene.
			if (modernFullMirror && (robj == TheWaterRenderObj ||
				(draw && draw->isNoSaveForDraw()) ||
				(TheInGameUI && ((W3DInGameUI *)TheInGameUI)->isWorldSpaceUI(robj, draw))))
			{
				robj->Set_Visible(false);
				continue;
			}

			if( draw )
			{
				// The flags are last frame's.  Customized_Render leaves an occluder, and any drawable
				// the behind-building markers delay, for the occlusion lists to draw, and this pass
				// fills no lists, so a stale flag keeps the object out of the mirror altogether.
				drawInfo->m_flags = DrawableInfo::ERF_IS_NORMAL;
				if (robj->Is_Force_Visible()) {
					robj->Set_Visible(true);
				} else {
					// The same test the main pass hides a drawable by, or a unit under the fog of war,
					// or a building standing in for its own ghost, shows up in the water and nowhere else.
					Bool hidden = robj->Is_Hidden() || draw->isDrawableEffectivelyHidden() || draw->getFullyObscuredByShroud();
					robj->Set_Visible(!hidden && (modernFullMirror || seenInTheWater( draw )) && (!camera->Cull_Sphere(robj->Get_Bounding_Sphere()) || posedPartsInView(robj, camera)));
				}
			}
			else
			{	//perform normal culling on non-drawables
				if (robj->Is_Force_Visible()) {
					robj->Set_Visible(true);
				} else {
					robj->Set_Visible(!camera->Cull_Sphere(robj->Get_Bounding_Sphere()) && !mmOffMapBoxHidesGhost(drawInfo, robj));
				}
			}
			if (robj->Is_Visible())
			{
				m_visibleItself.push_back((UnsignedInt)m_visibleObjects.size());
				m_visibleObjects.push_back(robj);
			}
		}
	}
	else
	{

		// Loop over all top-level RenderObjects in this scene. If the bounding sphere is not in front
		// of all the frustum planes, it is invisible.
		if (!m_sceneObjectsValid || (TheDrawingAsBefore & DRAWING_AS_BEFORE_VIEW) != 0
				|| (m_sceneChanged && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_SCENE) != 0))
			readSceneObjects();
		else if (m_sceneGone > 256 + (Int)m_sceneObjects.size() / 8)
			closeUpSceneObjects();
		m_sceneChanged = FALSE;
		const Int sceneObjects = (Int)m_sceneObjects.size();
		m_viewAnswers.resize(m_sceneObjects.size());
		if (sceneObjects > 0)
		{
			camera->Get_Frustum();		// worked out here, once: the helpers only read it
			ViewTest test;
			test.objects = &m_sceneObjects[0];
			test.answers = &m_viewAnswers[0];
			test.count = sceneObjects;
			test.camera = camera;
			// (G256) the drawn looks of Direct3D 11 (the cloak) ask the device's side what it can draw: the main thread's
			test.sorts = !Direct3D11_Draw_Effects() && (TheDrawingAsBefore & DRAWING_AS_BEFORE_VIEW) == 0;
			test.markers = behindBuildingMarkersEnabled() && TheGameLogic->getShowBehindBuildingMarkers();
			test.currentFrame = currentFrame;
			const Int chunks = (sceneObjects + VIEW_TEST_CHUNK - 1) / VIEW_TEST_CHUNK;
			if ((TheDrawingAsBefore & DRAWING_AS_BEFORE_VIEW) == 0)
				JobSystem::parallel_for(chunks, 1, viewTestJob, &test);
			else
				for (Int chunk = 0; chunk < chunks; ++chunk)
					viewTestJob(chunk, &test);
		}
		for (Int object = sceneObjects - 1; object >= 0; --object) {		// (G446) RenderList's own order: the last that came first

			const UnsignedByte answer = m_viewAnswers[object];
			if (answer == VIEW_OUT)
				continue;		// hidden, or out of view: the job has said so to the object
			robj = m_sceneObjects[object];

			// (G256) sorted by the job; with a list full it is asked again below, as ever
			if ((answer & VIEW_SORTED)
					&& (!(answer & VIEW_TRANSLUCENT) || m_translucentObjectsCount < viewListRoom(TheGlobalData->m_maxVisibleTranslucentObjects))
					&& (!(answer & VIEW_OCCLUDER) || m_numPotentialOccluders < viewListRoom(TheGlobalData->m_maxVisibleOccluderObjects))
					&& (!(answer & VIEW_OCCLUDEE) || m_numPotentialOccludees < viewListRoom(TheGlobalData->m_maxVisibleOccludeeObjects))
					&& (!(answer & VIEW_NEITHER) || m_numNonOccluderOrOccludee < viewListRoom(TheGlobalData->m_maxVisibleNonOccluderOrOccludeeObjects)))
			{
				if (answer & VIEW_TRANSLUCENT)
					m_translucentObjectsBuffer[m_translucentObjectsCount++] = robj;
				if (answer & VIEW_OCCLUDER)
				{
					if (!(answer & VIEW_TRANSLUCENT))		// it is drawn once, with the see-through ones
						m_potentialOccluders[m_numPotentialOccluders++] = robj;
				}
				else if (answer & VIEW_OCCLUDEE)
					m_potentialOccludees[m_numPotentialOccludees++] = robj;
				else if (answer & VIEW_NEITHER)
					m_nonOccludersOrOccludees[m_numNonOccluderOrOccludee++] = robj;
				if (!(answer & (VIEW_TRANSLUCENT | VIEW_OCCLUDER | VIEW_OCCLUDEE | VIEW_NEITHER)))		// (G459) none of the lists has it
					m_visibleItself.push_back((UnsignedInt)m_visibleObjects.size());
				m_visibleObjects.push_back(robj);
				continue;
			}

			if (robj->Is_Force_Visible()) {
				robj->Set_Visible(true);
			} else {

				bool isVisible=answer != VIEW_BY_POSE || posedPartsInView(robj, camera);

				if (isVisible)
				{	//need to keep track of occluders and ocludees for subsequent code.
					drawInfo = (DrawableInfo *)robj->Get_User_Data();
					// Mirror Madness mm27: a ghost under the lid of an off-map box is not drawn, as its object is not
					if (mmOffMapBoxHidesGhost(drawInfo, robj))
						isVisible = FALSE;
					if (drawInfo && (draw=drawInfo->m_drawable) != NULL)
					{
						if (draw->isDrawableEffectivelyHidden() || draw->getFullyObscuredByShroud())
						{	
							isVisible = FALSE;
						  robj->Set_Visible(isVisible);
            }
						//assume normal rendering.
						drawInfo->m_flags = DrawableInfo::ERF_IS_NORMAL;	//clear any rendering flags that may be in effect.

            if ( ! isVisible )
              continue;

						if ((draw->getEffectiveOpacity() != 1.0f || wearsCloak(draw)) && m_translucentObjectsCount < viewListRoom(TheGlobalData->m_maxVisibleTranslucentObjects))
						{	drawInfo->m_flags |= DrawableInfo::ERF_IS_TRANSLUCENT;	//object is translucent
							m_translucentObjectsBuffer[m_translucentObjectsCount++] = robj;
						}
						if (behindBuildingMarkersEnabled() && TheGameLogic->getShowBehindBuildingMarkers())
						{
							//visible drawable. Check if it's either an occluder or occludee
							if (draw->isKindOf(KINDOF_STRUCTURE) && m_numPotentialOccluders < viewListRoom(TheGlobalData->m_maxVisibleOccluderObjects))
							{	//object which could occlude other objects that need to be visible.
								//Make sure this object is not translucent so it's not rendered twice (from m_potentialOccluders and m_translucentObjectsBuffer)
								// a bit test, not an exclusive or.  The two happen to agree today only
								// because m_flags is cleared to ERF_IS_NORMAL a few lines up and
								// ERF_IS_TRANSLUCENT is the one bit that can be set before this point;
								// the moment anything else sets a flag first, the xor says "not
								// translucent" for an object that is, and it gets drawn twice.
								if (!(drawInfo->m_flags & DrawableInfo::ERF_IS_TRANSLUCENT))
									m_potentialOccluders[m_numPotentialOccluders++]=robj;
								drawInfo->m_flags |= DrawableInfo::ERF_POTENTIAL_OCCLUDER;
							}
							else
							if (draw->getObjectForDraw().hasObject &&
									(draw->isKindOf(KINDOF_SCORE) || draw->isKindOf(KINDOF_SCORE_CREATE) || draw->isKindOf(KINDOF_SCORE_DESTROY) || draw->isKindOf(KINDOF_MP_COUNT_FOR_VICTORY)) &&
									draw->getObjectForDraw().safeOcclusionFrame <= currentFrame && m_numPotentialOccludees < viewListRoom(TheGlobalData->m_maxVisibleOccludeeObjects))
							{	//object which could be occluded but still needs to be visible.
								//We process transucent units twice (also in m_translucentObjectsBuffer) because we need to see them when occluded.
								m_potentialOccludees[m_numPotentialOccludees++]=robj;
								drawInfo->m_flags |= DrawableInfo::ERF_POTENTIAL_OCCLUDEE;
							}
							else
							if (drawInfo->m_flags == DrawableInfo::ERF_IS_NORMAL && m_numNonOccluderOrOccludee < viewListRoom(TheGlobalData->m_maxVisibleNonOccluderOrOccludeeObjects))
							{	//regular object with no custom effects but still needs to be delayed to get the occlusion feature to work correctly.
								//Make sure this object is not translucent so it's not rendered twice (from m_potentialOccluders and m_translucentObjectsBuffer)
								// a bit test, not an exclusive or.  The two happen to agree today only
								// because m_flags is cleared to ERF_IS_NORMAL a few lines up and
								// ERF_IS_TRANSLUCENT is the one bit that can be set before this point;
								// the moment anything else sets a flag first, the xor says "not
								// translucent" for an object that is, and it gets drawn twice.
								if (!(drawInfo->m_flags & DrawableInfo::ERF_IS_TRANSLUCENT))	//make sure not translucent
									m_nonOccludersOrOccludees[m_numNonOccluderOrOccludee++]=robj;
								drawInfo->m_flags |= DrawableInfo::ERF_IS_NON_OCCLUDER_OR_OCCLUDEE;
							}
						}
					}
				}

				robj->Set_Visible(isVisible);
			}
			if (robj->Is_Visible())
			{
				m_visibleItself.push_back((UnsignedInt)m_visibleObjects.size());
				m_visibleObjects.push_back(robj);
				if (s_ghostsWithTheWalk && isGhost((const DrawableInfo *)robj->Get_User_Data())
						&& m_numNonOccluderOrOccludee < viewListRoom(TheGlobalData->m_maxVisibleNonOccluderOrOccludeeObjects))
					m_nonOccludersOrOccludees[m_numNonOccluderOrOccludee++] = robj;		// (G422)
			}

			// the main pass only: a reflection draws the level this camera chose
			if (robj->Is_Really_Visible())
				chooseLODByScreenSize(robj, *camera);
		}
	}

   Visibility_Checked = true;
}

//============================================================================
// RTS3DScene::renderSingleDrawable
//=============================================================================
/** Renders a single drawable entity. */
//=============================================================================
void RTS3DScene::renderSpecificDrawables(RenderInfoClass &rinfo, Int numDrawable, Drawable **theDrawables)
{
#ifdef DIRTY_CONDITION_FLAGS
	StDrawableDirtyStuffLocker lockDirtyStuff;
#endif
	Int localPlayerIndex = ThePlayerList ? TheObserverCamera.getShroudPlayerIndex() : 0;
	RefRenderObjListIterator it(&UpdateList);	
	// loop through all render objects in the list:
	for (it.First(&RenderList); !it.Is_Done();) 
	{
		RenderObjClass *robj;
		// get the render object
		robj = it.Peek_Obj();

		it.Next();	//advance to next object in case this one gets deleted during renderOneObject().

		DrawableInfo *drawInfo = (DrawableInfo *)robj->Get_User_Data();
		Drawable *draw=NULL;
		if (drawInfo)
			draw = drawInfo->m_drawable;
		if (!draw) continue;
		Bool match = false;
		for (Int i = 0; i<numDrawable; i++) {
			if (theDrawables[i] == draw) {
				match = true;
				break;
			}
		}
		if (match) {
			renderOneObject(rinfo, robj, localPlayerIndex);
		}
	}
}

//=============================================================================
/** Which of the Direct3D 11 frame's own looks a drawable wears this frame, and its four numbers
	* (DRAW_EFFECT_SAMPLING in ffshader.h): seconds, strength, a seed from the drawable's id and the
	* drawable's opacity.  The object's half is the sync point's copy (Drawable::getObjectForDraw);
	* nothing here goes back into the logic.  None under -d3d9, -headless or Classic graphics, where the heat
	* vision pass and the disabled tint draw what they always drew.
	*
	* An enemy a detector found is revealed, and an own stealthed unit is cloaked whatever its opacity
	* (wearsCloak), with the detector's pulse in the strength of both.  The cloak only in the
	* translucent pass: the scene's copy it bends is taken at its first draw, and the behind-building
	* markers draw an occluded unit early, mid-way through the opaque world.  Mines keep the heat vision's old exception.
	* An EMP takes precedence over power: an EMP'd building is out of power as well. */
//=============================================================================
static unsigned chooseDrawEffect( const Drawable *draw, Bool translucentPass, float parameters[4] )
{
	if ( !Direct3D11_Draw_Effects() )
		return DRAW_EFFECT_NONE;

	unsigned effect = DRAW_EFFECT_NONE;
	const StealthLookType look = draw->getStealthDrawnLook();
	const Real pulse = draw->getSecondMaterialPassOpacity();
	const Real fade = draw->getStealthFade();
	Real opacity = draw->getStealthSolid();
	Real strength = 1.0f;

	if ( look == STEALTHLOOK_VISIBLE_DETECTED && !draw->isKindOf( KINDOF_MINE )
		&& ( translucentPass || fade >= 0.99f ) )
	{
		effect = DRAW_EFFECT_REVEALED;
		strength = pulse;
		opacity = fade;
	}
	else if ( translucentPass && wearsCloak( draw )
		&& look != STEALTHLOOK_VISIBLE_DETECTED )
	{
		// Detected, the amber stays on and the detector's sweep brightens it; on the pulse alone it
		// showed for a few frames a sweep and was never seen.
		effect = DRAW_EFFECT_CLOAK;
		strength = ( look == STEALTHLOOK_VISIBLE_FRIENDLY_DETECTED ) ? MAX( 0.6f, pulse ) : 0.0f;
	}
	else if ( draw->getObjectForDraw().hasObject && !draw->isObjectDeadForDraw() )
	{
		if ( draw->getObjectForDraw().empDisabled )
			effect = DRAW_EFFECT_EMP;
		else if ( draw->getObjectForDraw().outage )
			effect = DRAW_EFFECT_OUTAGE;
	}

	// A frame the backend would draw the look in nowhere (a screen filter or a mirror holds the
	// target, or the device made no copy for the cloak) keeps the heat vision and the tint instead.
	if ( effect != DRAW_EFFECT_NONE && !Direct3D11_Takes_Draw_Effect( effect ) )
		return DRAW_EFFECT_NONE;

	if ( effect != DRAW_EFFECT_NONE )
	{
		// an hour of seconds keeps the sines' arguments small enough for single precision
		parameters[0] = (float)( WW3D::Get_Sync_Time() % 3600000u ) * 0.001f;
		parameters[1] = strength;
		parameters[2] = (float)fmod( (double)draw->getID() * 0.6180339887, 1.0 );
		parameters[3] = opacity;
	}
	return effect;
}

//============================================================================
// RTS3DScene::renderOneObject
//=============================================================================
/** Renders a single drawable entity. */
//=============================================================================
/* (Multi-Core 25) Each object's lighting, held for the picture so its meshes can point at it instead of
	 each copying it (MeshClass::Take_Lighting_Environment).  The meshes read it until the picture's flushes
	 are done - the occluded flush and the see-through pass draw objects of this picture after this - so a
	 slot is used once a picture and the slots are given out again from the next picture's start
	 (W3DScene_beginPictureLighting, from W3DDisplay::draw).  A slot is made new each time, as the local
	 it stands for was.  Past HELD_LIGHTINGS_MOST in one picture an object lights from a local of its own
	 and its meshes copy it, as before.  "13:0" in a replay profile: every object that way. */
Bool TheHeldLightings = TRUE;
static const size_t HELD_LIGHTINGS_A_CHUNK = 256;
static const size_t HELD_LIGHTINGS_MOST = 32768;
static std::vector<LightEnvironmentClass *> s_heldLightingChunks;
static size_t s_heldLightingsUsed = 0;

void W3DScene_beginPictureLighting( void )
{
	s_heldLightingsUsed = 0;
}

/* (2026-11-25) Beside each held slot, room for its lighting's instanced light key (dx8renderer.cpp), made
	 once with the lighting by its job (planWalkLighting) instead of once for every mesh that points at it. */
static std::vector<unsigned char *> s_heldLightKeyChunks;

/** (Multi-Core 29) A held slot given out for the planned walk, made in place by its job; and its key's room. */
static LightEnvironmentClass *holdLightingSlot( void **key )
{
	*key = NULL;
	if (!TheHeldLightings || s_heldLightingsUsed >= HELD_LIGHTINGS_MOST)
		return NULL;
	const size_t chunk = s_heldLightingsUsed / HELD_LIGHTINGS_A_CHUNK;
	if (chunk == s_heldLightingChunks.size())
		s_heldLightingChunks.push_back( (LightEnvironmentClass *)::operator new( sizeof( LightEnvironmentClass ) * HELD_LIGHTINGS_A_CHUNK ) );
	const size_t keyBytes = DX8_Instanced_Light_Key_Bytes();
	while (s_heldLightKeyChunks.size() <= chunk)
		s_heldLightKeyChunks.push_back( (unsigned char *)::operator new( keyBytes * HELD_LIGHTINGS_A_CHUNK ) );
	LightEnvironmentClass *slot = s_heldLightingChunks[ chunk ] + s_heldLightingsUsed % HELD_LIGHTINGS_A_CHUNK;
	*key = s_heldLightKeyChunks[ chunk ] + keyBytes * ( s_heldLightingsUsed % HELD_LIGHTINGS_A_CHUNK );
	++s_heldLightingsUsed;
	return slot;
}

static LightEnvironmentClass *holdLighting( void )
{
	if (!TheHeldLightings || s_heldLightingsUsed >= HELD_LIGHTINGS_MOST)
		return NULL;
	const size_t chunk = s_heldLightingsUsed / HELD_LIGHTINGS_A_CHUNK;
	if (chunk == s_heldLightingChunks.size())
		s_heldLightingChunks.push_back( (LightEnvironmentClass *)::operator new( sizeof( LightEnvironmentClass ) * HELD_LIGHTINGS_A_CHUNK ) );
	LightEnvironmentClass *slot = s_heldLightingChunks[ chunk ] + s_heldLightingsUsed % HELD_LIGHTINGS_A_CHUNK;
	++s_heldLightingsUsed;
	return new (slot) LightEnvironmentClass();
}

void RTS3DScene::renderOneObject(RenderInfoClass &rinfo, RenderObjClass *robj, Int localPlayerIndex)
{

	Drawable *draw = NULL;
	DrawableInfo *drawInfo = NULL;
	Bool drawableHidden=FALSE;
	ObjectShroudStatus ss=OBJECTSHROUD_INVALID;
	Bool doExtraMaterialPop=FALSE;
	Bool doExtraFlagsPop=FALSE;
	LightClass **sceneLights=m_globalLight;



	if (robj->Class_ID() == RenderObjClass::CLASSID_IMAGE3D	)
	{
		if (TheWaterRenderObj && TheWaterRenderObj->isModernFullMirror())
			return;	//ground decals belong to the main view, not the coloured mirror
		robj->Render(rinfo);	//notify decals system that this track is visible
		return;	//decals are not lit by this system yet so skip rest of lighting
	}

	LightEnvironmentClass localLightEnv;
	LightEnvironmentClass *heldLightEnv = holdLighting();		// (Multi-Core 25)
	LightEnvironmentClass &lightEnv = heldLightEnv ? *heldLightEnv : localLightEnv;
	SphereClass sph = robj->Get_Bounding_Sphere();
	drawInfo = (DrawableInfo *)robj->Get_User_Data();
	if (drawInfo)
	{	draw = drawInfo->m_drawable;
		//If we have a drawInfo but not drawable, we must be dealing with
		//a ghost object which is always fogged.
		if (!draw)
			ss = OBJECTSHROUD_FOGGED;
	}

	// all this ambient business no longer handles the tinting and flashing stuff,
	// but it does still light the drawable explicitly, and can be fudged like this
	// infantry test does, here...
	// the tint has been delegated to the getTint() stuff, below... MLorenzen
	Vector3 ambient = Get_Ambient_Light();
	if (draw && (drawableHidden=draw->isDrawableEffectivelyHidden()) != TRUE)
	{
#ifdef NOT_IN_USE
		const Vector3* drawAmbient = draw->getAmbientLight();
		if (drawAmbient)
			ambient.Add(ambient, *drawAmbient, &ambient);
#endif
		// the shroud as GameClient::update's pass asked it for this player, ahead of the draw
		// (LOGIC-THREAD.md phase 3: the draw does not call into the partition, nor into the object)
		if (draw->getObjectForDraw().hasObject) {
			ss = draw->getShroudForDraw();
			// For objects like planes, that pop out of the shroud, fire, then head back,
			// we keep drawing them for 2 seconds after they return to the fogged area,
			// so the player can see them and missiles chasing them.  jba.
			if (ss == OBJECTSHROUD_CLEAR) {
				draw->setShroudClearFrame(TheGameLogic->getFrame());
			}	else if (ss >= OBJECTSHROUD_FOGGED && draw->getShroudClearFrame()!=0) {
				UnsignedInt limit = 2*LOGICFRAMES_PER_SECOND;
				if (draw->isObjectDeadForDraw()) {
					limit += 3*LOGICFRAMES_PER_SECOND;
				}
				if (TheGameLogic->getFrame() < limit + draw->getShroudClearFrame()) {
					// It's been less than 2 seconds since we could see them clear, so keep showing them.
					ss = OBJECTSHROUD_PARTIAL_CLEAR;
				}
			}
		}
		else
		{	//drawable with no object so no way to know if it's shrouded.
			//Unless another unrelated object controls the shroud status
			//(Hack for prison camps which contain enemy prisoner drawables): we will assume that drawables
			//without objects are 'particle' like and therefore don't need drawing if fogged/shrouded.
			ss = draw->getShroudForDraw() >= OBJECTSHROUD_FOGGED ? OBJECTSHROUD_SHROUDED : OBJECTSHROUD_CLEAR;
		}

		if (draw->isKindOf(KINDOF_INFANTRY))
		{	//ambient = m_infantryAmbient;  //has no effect - see comment on m_infantryAmbient
			sceneLights = m_infantryLight;
		}

		lightEnv.Reset(sph.Center, ambient);


		// The Direct3D 11 frame's own look for this object, if it is in one of the four states that
		// have one.  The two that replace the disabled tint skip it: the dark grey under them only
		// muddied the cold grey they draw.
		rinfo.drawEffect = chooseDrawEffect( draw, theTranslucentPass, rinfo.drawEffectParameters );

		// HANDLE THE SPECIAL DRAWABLE-LEVEL COLORING SETTINGS FIRST

		const Vector3 *tintColor = NULL;
		const Vector3 *selectionColor = NULL;

		if ( rinfo.drawEffect != DRAW_EFFECT_OUTAGE && rinfo.drawEffect != DRAW_EFFECT_EMP )
			tintColor = draw->getTintColor();
		if (!TheWaterRenderObj || !TheWaterRenderObj->isModernFullMirror())
			selectionColor = draw->getSelectionColor();

		if ( tintColor || selectionColor )
		{
			Vector3 sumTint, temp, restore;
			
			sumTint.Set(0,0,0); 
			
			if (tintColor)
				Vector3::Add(sumTint, *tintColor, &sumTint);
			if (selectionColor)
				Vector3::Add(sumTint, *selectionColor, &sumTint);

			for (Int globalLightIndex = 0; globalLightIndex < m_numGlobalLights; globalLightIndex++)
			{
				sceneLights[globalLightIndex]->Get_Diffuse( &temp );
				restore = temp;

				Vector3::Add(temp, sumTint, &temp);

				sceneLights[globalLightIndex]->Set_Diffuse( temp );
				lightEnv.Add_Light(*sceneLights[globalLightIndex]);
				sceneLights[globalLightIndex]->Set_Diffuse( restore );

			} // next light
			
			temp = lightEnv.Get_Equivalent_Ambient();
			Vector3::Add(sumTint, temp, &temp );

			lightEnv.Set_Output_Ambient( temp );

		}
		else // no funny coloring going on, so just add the lights normally
		{
			for (Int globalLightIndex = 0; globalLightIndex < m_numGlobalLights; globalLightIndex++)
			{
				lightEnv.Add_Light(*sceneLights[globalLightIndex]);
			}
		}

		//Apply custom render pass for any drawables with heatvision enabled.  The cloak and the
		//revealed look draw the detector's pulse themselves, over the unit's own paint.
		if (draw->getSecondMaterialPassOpacity() != 0
			&& rinfo.drawEffect != DRAW_EFFECT_CLOAK && rinfo.drawEffect != DRAW_EFFECT_REVEALED )
		{
			rinfo.materialPassEmissiveOverride = draw->getSecondMaterialPassOpacity();

      //if ( draw->testTintStatus( TINT_STATUS_FRENZY ) )
      //{
			//	rinfo.Push_Material_Pass(m_heatVisionMaterialPass);
      //}
			//else 
      if (glowsAlone( draw ))
			{
			  rinfo.materialPassEmissiveOverride = draw->getSecondMaterialPassOpacity();
				// THIS WILL EXPLICITLY SKIP THE FIRST PASS SO THAT HEATVISION ONLY WILL RENDER
				rinfo.Push_Override_Flags(RenderInfoClass::RINFO_OVERRIDE_ADDITIONAL_PASSES_ONLY);
				rinfo.Push_Material_Pass(m_heatVisionOnlyPass);
        doExtraFlagsPop = TRUE;
			}
			else
			{
				//THIS CALLS FOR THE HEATVISION TO RENDER
			  rinfo.materialPassEmissiveOverride = draw->getSecondMaterialPassOpacity();
				rinfo.Push_Material_Pass(m_heatVisionMaterialPass);
			}

			doExtraMaterialPop = TRUE;
		}
	}
	else
	{	//either no drawable or it is hidden
		if (drawableHidden)
			return;	//don't bother with anything else

		//Render object without a drawable.  Must be either some fluff/debug object or a ghostObject.
		if (ss == OBJECTSHROUD_FOGGED)
		{	//Must be ghost object because we don't fog normal things.  Fogged objects always have a predefined
			//lighting environment applied which emulates the look of fog.
			rinfo.light_environment = &m_foggedLightEnv;
			rinfo.light_environment_held = false;
			robj->Render(rinfo);
			rinfo.light_environment = NULL;
			return;
		}
		else
		{	lightEnv.Reset(sph.Center, ambient);
			for (Int globalLightIndex = 0; globalLightIndex < m_numGlobalLights; globalLightIndex++)
				lightEnv.Add_Light(*m_globalLight[globalLightIndex]);
		}
	}

	if (!drawableHidden)
	{
		//standard scene lights
		RefRenderObjListIterator it2(&LightList);	
		for (it2.First(); !it2.Is_Done(); it2.Next())
		{	
			LightClass *pLight = (LightClass*)it2.Peek_Obj();
			SphereClass lSph = pLight->Get_Bounding_Sphere();
			Bool cull = (pLight->Get_Type() == LightClass::POINT && !Spheres_Intersect(sph, lSph));
			if (!cull) {
				lightEnv.Add_Light(*pLight);
			}
		}

    // On the Direct3D 11 frame the dynamic lights reach every pixel instead (handBlastLights), and
    // added here as well they would light the model twice.
    if( draw && draw->getReceivesDynamicLights() && !Direct3D11_Lights_Per_Pixel() )
    {
		  // dynamic lights
		  RefRenderObjListIterator dynaLightIt(&m_dynamicLightList);	
		  for (dynaLightIt.First(); !dynaLightIt.Is_Done(); dynaLightIt.Next())
		  {	
			  W3DDynamicLight* pDyna = (W3DDynamicLight*)dynaLightIt.Peek_Obj();
			  if (!pDyna->isEnabled()) {
				  continue;
			  }
			  SphereClass lSph = pDyna->Get_Bounding_Sphere();
			  if (pDyna->Get_Type() == LightClass::POINT && !Spheres_Intersect(sph, lSph)) {
				  continue;
			  }
			  lightEnv.Add_Light(*(LightClass*)dynaLightIt.Peek_Obj());
		  }
    }
		
		lightEnv.Pre_Render_Update(rinfo.Camera.Get_Transform());
		rinfo.light_environment = &lightEnv;
		rinfo.light_environment_held = (heldLightEnv != NULL);

		if (drawInfo)
		{
#if defined(_DEBUG) || defined(_INTERNAL)
			if (!TheGlobalData->m_shroudOn)
				ss = OBJECTSHROUD_CLEAR;
#endif
			
			if (m_customPassMode == SCENE_PASS_DEFAULT)	
			{
				if (ss <= OBJECTSHROUD_CLEAR)
					robj->Render(rinfo);
				else
				{	
						rinfo.Push_Material_Pass(m_shroudMaterialPass);
						robj->Render(rinfo);
						rinfo.Pop_Material_Pass();
				}
			}
			else
			if (m_maskMaterialPass)
			{	rinfo.Push_Material_Pass(m_maskMaterialPass);
				rinfo.Push_Override_Flags(RenderInfoClass::RINFO_OVERRIDE_ADDITIONAL_PASSES_ONLY);
				robj->Render(rinfo);
				rinfo.Pop_Override_Flags();
				rinfo.Pop_Material_Pass();
			}
		}//drawInfo exists so rendering a drawable.
		else
		{
			robj->Render(rinfo);
		}
	}//drawable or robj is not hidden

	rinfo.light_environment = NULL;
	rinfo.light_environment_held = false;
	rinfo.drawEffect = DRAW_EFFECT_NONE;
	if (doExtraMaterialPop)	//check if there is an extra material on the stack from the add'l material effect.
		rinfo.Pop_Material_Pass();
	if (doExtraFlagsPop)
		rinfo.Pop_Override_Flags();	//flags used to disable base pass and only render custom heat vision pass.
}

DECLARE_PERF_TIMER(translucentRender)

#ifdef DEBUG_LOGGING
extern Real TheTranslucentMS;
extern UnsignedInt TheTranslucentDraws;
extern UnsignedInt TheSortingPolygonsRefused;
extern Real TheSortingSortMS;
extern Real TheSortingCopyMS;
extern Real TheSortingDrawMS;
extern UnsignedInt TheSortingEntries;
// (Multi-Core 14b) the scene's own parts (GameClient.cpp)
extern Real TheSceneVisibilityMS;
extern Real TheSceneFrameUpdateMS;
extern Real TheSceneTerrainMS;
extern Real TheSceneObjectsMS;
extern Real TheSceneFlushMS;
extern UnsignedInt TheSceneVisibleObjects;

static Real sceneElapsedMS( const Int64 &from, const Int64 &to )
{
	Int64 freq;
	freq = Clock_Ticks_Per_Second();
	if( freq < 1 )
		return 0.0f;
	return (Real)((double)(to - from) * 1000.0 / (double)freq);
}
#endif

/**Draw everything that was submitted from this scene*/
/* (G88) the world's passes on the GPU's clock (Direct3D11_Mark_Pass): the frame's own view only, not a mirror's
	 or a custom pass's */
#define SCENE_GPU_MARK( pass ) do { if (m_customPassMode == SCENE_PASS_DEFAULT && Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE \
	&& !ShaderClass::Is_Backface_Culling_Inverted()) Direct3D11_Mark_Pass( pass ); } while (0)

static void flushSortLevels(RenderInfoClass & rinfo);		// (G428) below, where the walk's plan is

void RTS3DScene::Flush(RenderInfoClass & rinfo)
{
	SCENE_GPU_MARK( DX11_PASS_WALK );		// (G88) what the visible objects' walk drew itself, since the terrain
	const Bool modernFullMirror = TheWaterRenderObj && TheWaterRenderObj->isModernFullMirror();
	//don't draw shadows in this mode because they interfere with destination alpha or are invisible (wireframe)
	if (m_customPassMode == SCENE_PASS_DEFAULT && Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE && !modernFullMirror)
		DoShadows(rinfo, false);	//draw all non-stencil shadows (decals) since they fall under other objects.
	SCENE_GPU_MARK( DX11_PASS_DECALS );
	TheDX8MeshRenderer.Flush();	//draw all non-translucent objects.
	SCENE_GPU_MARK( DX11_PASS_OPAQUE );

	//draw all non-translucent objects which were separated because they are hidden and need custom rendering.
#ifdef USE_NON_STENCIL_OCCLUSION
	flushOccludedObjects(rinfo);
#else
	if (DX8Wrapper::Has_Stencil())
		flushOccludedObjectsIntoStencil(rinfo);
#endif
	SCENE_GPU_MARK( DX11_PASS_OCCLUDED );

	// (gth) CNC3 Flush the shader meshes	
	SHD_FLUSH;

	// Draw the trees last so they alpha blend onto everything correctly.
	DoTrees(rinfo);
	SCENE_GPU_MARK( DX11_PASS_TREES );

	//don't draw shadows in this mode because they interfere with destination alpha
	if (m_customPassMode == SCENE_PASS_DEFAULT && Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE && !modernFullMirror)
		DoShadows(rinfo, true);	//draw all stencil shadows
	SCENE_GPU_MARK( DX11_PASS_VOLUMES );

	// The Ambient Occlusion option goes on under the water and every translucent draw, none of which
	// writes depth: the water takes no corner's shade from its bed and only the bed's shows through it.
	if (TheGlobalData->m_ambientOcclusion && !TheGlobalData->m_classicGraphics && m_customPassMode == SCENE_PASS_DEFAULT && Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE)
		Direct3D11_Ambient_Occlusion();

	flushSortLevels(rinfo);	//draws things like water
	SCENE_GPU_MARK( DX11_PASS_WATER );

	if (m_customPassMode == SCENE_PASS_DEFAULT && Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE)
		flushTranslucentObjects(rinfo);	//draw all translucent meshes which don't need per-poly sorting.
	{	// (G417) measured: 2.1 million vertices by the sixteenth minute of a match of 64
		const Int players = ThePlayerList ? ThePlayerList->getPlayerCount() : 0;
		Direct3D11_Drawer_Expect( players > 34 ? 4194304 : players > 18 ? 2097152 : players > 10 ? 1048576 : 524288 );
	}
	TheMeshDrawer.Get_Ready();		// (G308) for the pictures to come: (G317) behind the last that this one draws with it
	getReadyAhead();		// (G378)
	SCENE_GPU_MARK( DX11_PASS_TRANSLUCENT );

	{
		USE_PERF_TIMER(translucentRender)
#ifdef DEBUG_LOGGING
		// Timed as one block: the heat smudges at the end of DoParticles flush the sorting pool
		// themselves, so the line between building the quads and drawing them is not here.
		// doParticles times its own system loop into TheParticleFillMS.
		Int64 tTranslucentStart, tTranslucentEnd;
		const unsigned drawsBefore = DX8Wrapper::Get_Draw_Calls();
		const unsigned refusedBefore = SortingRendererClass::Get_Refused_Polygon_Count();
		SortingRendererClass::Reset_Flush_Profile();
		tTranslucentStart = Clock_Ticks();
#endif

		//don't draw transparent in this mode because they interfere with destination alpha
		if (m_customPassMode == SCENE_PASS_DEFAULT && Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE)
		{
			// The Direct3D 11 chain's ambient occlusion goes on here, over the world with every
			// corner in its depth and under the fire and smoke, which write none: put on the
			// finished frame it shaded a fireball by the chimneys and trees behind it.
			Direct3D11_Occlude_Scene();
			extern Bool TheParticlesInParts;		// (G339) W3DParticleSys.cpp
			if (TheParticlesInParts)
				SCENE_GPU_MARK( DX11_PASS_SMOKE_DEPTH );
			DoParticles(rinfo);	//queue up particles for rendering.
		}

		SortingRendererClass::Flush();	//draw sorted translucent polys like particles.
		SCENE_GPU_MARK( DX11_PASS_PARTICLES );
#ifdef DEBUG_LOGGING
		tTranslucentEnd = Clock_Ticks();
		TheTranslucentMS += sceneElapsedMS( tTranslucentStart, tTranslucentEnd );
		TheTranslucentDraws += DX8Wrapper::Get_Draw_Calls() - drawsBefore;
		TheSortingPolygonsRefused += SortingRendererClass::Get_Refused_Polygon_Count() - refusedBefore;
		{
			unsigned entries = 0;
			float sortMS = 0.0f, copyMS = 0.0f, drawMS = 0.0f;
			SortingRendererClass::Get_Flush_Profile( entries, sortMS, copyMS, drawMS );
			TheSortingEntries += entries;
			TheSortingSortMS += sortMS;
			TheSortingCopyMS += copyMS;
			TheSortingDrawMS += drawMS;
		}
#endif
	}
	TheDX8MeshRenderer.Clear_Pending_Delete_Lists();
}

/**Generate a predefined light environment(s) that will be applied to many objects.  Useful for things like totally fogged
objects and most generaic map objects that are not lit by dynamic lights.*/
void RTS3DScene::updateFixedLightEnvironments(RenderInfoClass & rinfo)
{
	//Figure out how dimly lit fogged objects should be compared to fully lit.
	Real foggedLightFrac = (Real)TheGlobalData->m_fogAlpha/(Real)TheGlobalData->m_clearAlpha;
	Real infantryLightScale;
	if( TheGlobalData->m_scriptOverrideInfantryLightScale != -1.0f )
		infantryLightScale = TheGlobalData->m_scriptOverrideInfantryLightScale;
	else
		infantryLightScale = TheGlobalData->m_infantryLightScale[TheGlobalData->m_timeOfDay];
	
	//Generate the default light environment
	m_defaultLightEnv.Reset(Vector3(0,0,0), Get_Ambient_Light());
	m_foggedLightEnv.Reset(Vector3(0,0,0), Get_Ambient_Light()*foggedLightFrac);

	Vector3 oldDiffuse, oldAmbient;
	for (Int globalLightIndex = 0; globalLightIndex < m_numGlobalLights; globalLightIndex++)
	{	m_defaultLightEnv.Add_Light(*m_globalLight[globalLightIndex]);
		//copy default lighting for infantry so we can tweak it.
		*m_infantryLight[globalLightIndex]=*m_globalLight[globalLightIndex];
		m_infantryLight[globalLightIndex]->Set_Transform(m_globalLight[globalLightIndex]->Get_Transform());

		m_globalLight[globalLightIndex]->Get_Diffuse(&oldDiffuse);
		m_globalLight[globalLightIndex]->Get_Ambient(&oldAmbient);
    oldDiffuse *= infantryLightScale; 
    oldAmbient *= infantryLightScale; 
    static Vector3 id (1.0f, 1.0f, 1.0f);
    oldDiffuse.Cap_Absolute_To(id);
    oldAmbient.Cap_Absolute_To(id);
		m_infantryLight[globalLightIndex]->Set_Ambient(oldAmbient);//CLAMPED
		m_infantryLight[globalLightIndex]->Set_Diffuse(oldDiffuse);//CLAMPED

		//copy the normal light for fog so we can modify it
		m_scratchLight->Set_Transform(m_globalLight[globalLightIndex]->Get_Transform());
		//modify light with attenuated value to adjust for fog.
		m_globalLight[globalLightIndex]->Get_Diffuse(&oldDiffuse);
		m_scratchLight->Set_Diffuse(oldDiffuse*foggedLightFrac);
		m_globalLight[globalLightIndex]->Get_Ambient(&oldAmbient);
		m_scratchLight->Set_Ambient(oldAmbient*foggedLightFrac);
		m_foggedLightEnv.Add_Light(*m_scratchLight);
	}

	m_defaultLightEnv.Pre_Render_Update(rinfo.Camera.Get_Transform());
	m_foggedLightEnv.Pre_Render_Update(rinfo.Camera.Get_Transform());

	m_infantryAmbient = Get_Ambient_Light();// * infantryLightScale;	//for now don't adjust ambient so that we don't lose directional lighting.
}

/**Generate custom rendering passes for each potential player color.  This is currently only used
to render occluded objects using the color of the player*/
void RTS3DScene::updatePlayerColorPasses(void)
{
#ifdef USE_NON_STENCIL_OCCLUSION
	Vector3 hsv,rgb;

	if (behindBuildingMarkersEnabled() && TheGameLogic->getShowBehindBuildingMarkers())
	{
		Int numPlayers=ThePlayerList->getPlayerCount();

		for (Int i=0; i<numPlayers; i++)
		{	Player *player=ThePlayerList->getNthPlayer(i);
			Int playerIndex=player->getPlayerIndex();
			Real red,green,blue,alpha;
			GameGetColorComponentsReal(clientPlayerColor(player),&red,&green,&blue,&alpha);
			RGB_To_HSV(hsv,Vector3(red,green,blue));
			hsv.Z*=TheGlobalData->m_occludedLuminanceScale;
			HSV_To_RGB(rgb,hsv);
			VertexMaterialClass *vmat=m_occludedMaterialPass[playerIndex]->Peek_Material();
			vmat->Set_Emissive(rgb);
		}
	}
#endif
}

#define ZBias 0.0001f

DECLARE_PERF_TIMER(NonTerrainRender)
extern void MMScenery_RenderSky( RenderInfoClass &rinfo );		// W3DDisplay.cpp, Mirror Madness mm26

static inline void mmOffMapBoxVertex( VertexFormatXYZNDUV2 *&vb, Real x, Real y, Real z )
{
	vb->x = x;
	vb->y = y;
	vb->z = z;
	vb->nx = 0.0f;
	vb->ny = 0.0f;
	vb->nz = 1.0f;
	vb->diffuse = 0xFF000000;		// black: unlit, untextured, unfogged
	vb->u1 = 0.0f;
	vb->v1 = 0.0f;
	vb->u2 = 0.0f;
	vb->v2 = 0.0f;
	++vb;
}

/// the corner of a box's lid at step s of the walk round its edge: east along the south side, north up the east one,
/// west along the north one and south down the west one, back where it started at 2 * (nx + ny)
static void mmOffMapBoxEdgeCorner( const MMOffMapBox::Box &k, Int s, Int &i, Int &j )
{
	if( s <= k.nx )
	{	i = s; j = 0; }
	else if( s <= k.nx + k.ny )
	{	i = k.nx; j = s - k.nx; }
	else if( s <= 2 * k.nx + k.ny )
	{	i = k.nx - ( s - k.nx - k.ny ); j = k.ny; }
	else
	{	i = 0; j = k.ny - ( s - 2 * k.nx - k.ny ); }
}

/** Mirror Madness mm27 (2026-11-28): the off-map boxes (GameClient.h, MMOffMapBox) - a black lid over the
	* corner and black walls down to under the ground round it - in every pass that draws the picture: the player's view,
	* the radar window's film and the water's mirror, never a shadow.  First, after the sky: the depth they leave hides
	* the ground under the lid, and anything standing behind a wall, from all that is drawn after. */
/** mm30: a box cut along a slant (GameClient.h), from what GameClient made of it: its lid's triangles, in runs that fit
	* the dynamic buffers, and its walls round the closed loop of points. */
static void mmOffMapBoxRenderCut( const MMOffMapBox::Box &k )
{
	const Int corners = (Int)( k.lidTris.size() / 3 );
	for( Int first = 0; first < corners; first += 15000 )
	{
		const Int count = corners - first < 15000 ? corners - first : 15000;
		DynamicVBAccessClass vbAccess( BUFFER_TYPE_DYNAMIC_DX8, DX8_FVF_XYZNDUV2, count );
		DynamicIBAccessClass ibAccess( BUFFER_TYPE_DYNAMIC_DX8, count );
		{
			DynamicVBAccessClass::WriteLockClass vbLock( &vbAccess );
			DynamicIBAccessClass::WriteLockClass ibLock( &ibAccess );
			VertexFormatXYZNDUV2 *vb = vbLock.Get_Formatted_Vertex_Array();
			UnsignedShort *ib = ibLock.Get_Index_Array();
			if( vb == NULL || ib == NULL )
				return;
			for( Int c = 0; c < count; ++c )
			{
				const Real *p = &k.lidTris[ (size_t)( first + c ) * 3 ];
				mmOffMapBoxVertex( vb, p[ 0 ], p[ 1 ], p[ 2 ] );
				*ib++ = (UnsignedShort)c;
			}
		}
		DX8Wrapper::Set_Index_Buffer( ibAccess, 0 );
		DX8Wrapper::Set_Vertex_Buffer( vbAccess );
		DX8Wrapper::Draw_Triangles( 0, (UnsignedShort)( count / 3 ), 0, (UnsignedShort)count );
	}

	const Int points = (Int)( k.wall.size() / 4 );
	if( points < 3 || points > 16000 )
		return;
	DynamicVBAccessClass vbAccess( BUFFER_TYPE_DYNAMIC_DX8, DX8_FVF_XYZNDUV2, 2 * ( points + 1 ) );
	DynamicIBAccessClass ibAccess( BUFFER_TYPE_DYNAMIC_DX8, points * 6 );
	{
		DynamicVBAccessClass::WriteLockClass vbLock( &vbAccess );
		DynamicIBAccessClass::WriteLockClass ibLock( &ibAccess );
		VertexFormatXYZNDUV2 *vb = vbLock.Get_Formatted_Vertex_Array();
		UnsignedShort *ib = ibLock.Get_Index_Array();
		if( vb == NULL || ib == NULL )
			return;
		for( Int s = 0; s <= points; ++s )
		{
			const Real *p = &k.wall[ (size_t)( s % points ) * 4 ];
			mmOffMapBoxVertex( vb, p[ 0 ], p[ 1 ], p[ 2 ] );
			mmOffMapBoxVertex( vb, p[ 0 ], p[ 1 ], p[ 3 ] );
		}
		for( Int s = 0; s < points; ++s )
		{
			const UnsignedShort at = (UnsignedShort)( 2 * s );
			*ib++ = at; *ib++ = (UnsignedShort)( at + 2 ); *ib++ = (UnsignedShort)( at + 3 );
			*ib++ = at; *ib++ = (UnsignedShort)( at + 3 ); *ib++ = (UnsignedShort)( at + 1 );
		}
	}
	DX8Wrapper::Set_Index_Buffer( ibAccess, 0 );
	DX8Wrapper::Set_Vertex_Buffer( vbAccess );
	DX8Wrapper::Draw_Triangles( 0, (UnsignedShort)( points * 2 ), 0, (UnsignedShort)( 2 * ( points + 1 ) ) );
}

static void MMOffMapBox_Render( RenderInfoClass &rinfo )
{
	if( TheMMOffMapBox.count == 0 )
		return;
	if( rinfo.Current_Override_Flags() & RenderInfoClass::RINFO_OVERRIDE_SHADOW_RENDERING )
		return;
	ShaderClass shader = ShaderClass::_PresetOpaqueSolidShader;		// depth tested and written, no texture, no blend, no fog
	shader.Set_Cull_Mode( ShaderClass::CULL_MODE_DISABLE );				// either side of a wall, and the mirror's turned frame
	VertexMaterialClass *material = VertexMaterialClass::Get_Preset( VertexMaterialClass::PRELIT_DIFFUSE );
	DX8Wrapper::Set_Material( material );
	REF_PTR_RELEASE( material );
	DX8Wrapper::Set_Shader( shader );
	DX8Wrapper::Set_Texture( 0, NULL );
	DX8Wrapper::Set_Texture( 1, NULL );
	DX8Wrapper::Set_Transform( D3DTS_WORLD, Matrix3D( 1 ) );
	for( Int b = 0; b < TheMMOffMapBox.count; ++b )
	{
		const MMOffMapBox::Box &k = TheMMOffMapBox.box[ b ];
		const Int row = k.nx + 1;
		if( k.nx < 1 || k.ny < 1 || (Int)k.lid.size() != row * ( k.ny + 1 ) || k.foot.size() != k.lid.size() )
			continue;
		if( k.cut )
		{
			mmOffMapBoxRenderCut( k );
			continue;
		}

		// the lid, in bands of rows whose corners and 16 bit indices fit the dynamic buffers
		Int rowsPerBand = 16000 / row - 1;
		if( rowsPerBand * k.nx * 6 > 60000 )
			rowsPerBand = 60000 / ( k.nx * 6 );
		if( rowsPerBand < 1 )
			rowsPerBand = 1;
		for( Int start = 0; start < k.ny; start += rowsPerBand )
		{
			const Int end = start + rowsPerBand < k.ny ? start + rowsPerBand : k.ny;
			const Int rows = end - start;
			const Int verts = ( rows + 1 ) * row;
			DynamicVBAccessClass vbAccess( BUFFER_TYPE_DYNAMIC_DX8, DX8_FVF_XYZNDUV2, verts );
			DynamicIBAccessClass ibAccess( BUFFER_TYPE_DYNAMIC_DX8, rows * k.nx * 6 );
			{
				DynamicVBAccessClass::WriteLockClass vbLock( &vbAccess );
				DynamicIBAccessClass::WriteLockClass ibLock( &ibAccess );
				VertexFormatXYZNDUV2 *vb = vbLock.Get_Formatted_Vertex_Array();
				UnsignedShort *ib = ibLock.Get_Index_Array();
				if( vb == NULL || ib == NULL )
					return;
				for( Int j = start; j <= end; ++j )
					for( Int i = 0; i <= k.nx; ++i )
						mmOffMapBoxVertex( vb, k.x0 + i * k.stepX, k.y0 + j * k.stepY, k.lid[ j * row + i ] );
				for( Int j = 0; j < rows; ++j )
					for( Int i = 0; i < k.nx; ++i )
					{
						const UnsignedShort at = (UnsignedShort)( j * row + i );
						*ib++ = at; *ib++ = (UnsignedShort)( at + 1 ); *ib++ = (UnsignedShort)( at + 1 + row );
						*ib++ = at; *ib++ = (UnsignedShort)( at + 1 + row ); *ib++ = (UnsignedShort)( at + row );
					}
			}
			DX8Wrapper::Set_Index_Buffer( ibAccess, 0 );
			DX8Wrapper::Set_Vertex_Buffer( vbAccess );
			DX8Wrapper::Draw_Triangles( 0, (UnsignedShort)( rows * k.nx * 2 ), 0, (UnsignedShort)verts );
		}

		// the walls, all the way round: from each edge corner's foot up to its lid
		const Int around = 2 * ( k.nx + k.ny );
		DynamicVBAccessClass vbAccess( BUFFER_TYPE_DYNAMIC_DX8, DX8_FVF_XYZNDUV2, 2 * ( around + 1 ) );
		DynamicIBAccessClass ibAccess( BUFFER_TYPE_DYNAMIC_DX8, around * 6 );
		{
			DynamicVBAccessClass::WriteLockClass vbLock( &vbAccess );
			DynamicIBAccessClass::WriteLockClass ibLock( &ibAccess );
			VertexFormatXYZNDUV2 *vb = vbLock.Get_Formatted_Vertex_Array();
			UnsignedShort *ib = ibLock.Get_Index_Array();
			if( vb == NULL || ib == NULL )
				return;
			for( Int s = 0; s <= around; ++s )
			{
				Int i, j;
				mmOffMapBoxEdgeCorner( k, s, i, j );
				const Real x = k.x0 + i * k.stepX, y = k.y0 + j * k.stepY;
				mmOffMapBoxVertex( vb, x, y, k.foot[ j * row + i ] );
				mmOffMapBoxVertex( vb, x, y, k.lid[ j * row + i ] );
			}
			for( Int s = 0; s < around; ++s )
			{
				const UnsignedShort at = (UnsignedShort)( 2 * s );
				*ib++ = at; *ib++ = (UnsignedShort)( at + 2 ); *ib++ = (UnsignedShort)( at + 3 );
				*ib++ = at; *ib++ = (UnsignedShort)( at + 3 ); *ib++ = (UnsignedShort)( at + 1 );
			}
		}
		DX8Wrapper::Set_Index_Buffer( ibAccess, 0 );
		DX8Wrapper::Set_Vertex_Buffer( vbAccess );
		DX8Wrapper::Draw_Triangles( 0, (UnsignedShort)( around * 2 ), 0, (UnsignedShort)( 2 * ( around + 1 ) ) );
	}
	DX8Wrapper::Set_Texture( 0, NULL );
	ShaderClass::Invalidate();
}

//=============================================================================
/* 2026-12-04 (tcdiag2): the colour probe's look at the scene, once a game second, from the main
	 view's pass (the logic leaves the models alone while it runs).  Each once, it logs:
	 - who "me" is: the local player, the player whose fog is drawn and the ghosts' player, when any of
	   them changes; and every player's colour at the start of a game;
	 - a building of mine whose model is in another colour than its owner's;
	 - any other model standing in the middle of a building of mine (two models in one place flicker
	   between their colours wherever they differ).
	 Reading only. */
//=============================================================================
static void colorProbeScene( RefRenderObjListClass &renderList )
{
	extern Bool GameLogic_colorProbe( void );
	extern const char *GameLogic_colorProbeWhen( void );
	if( TheGameLogic == NULL || ThePlayerList == NULL || !TheGameLogic->isInGame() || !GameLogic_colorProbe() )
		return;
	static UnsignedInt s_lastSecond = 0xFFFFFFFF;
	static UnsignedInt s_lastFrame = 0;
	static Int s_local = -2, s_shroud = -2, s_ghost = -2;
	static std::set< std::pair< UnsignedInt, UnsignedInt > > s_logged;		///< (drawable, what), each logged once
	const UnsignedInt frame = TheGameLogic->getFrame();
	const Bool newGame = s_lastSecond == 0xFFFFFFFF || frame < s_lastFrame;
	s_lastFrame = frame;
	const UnsignedInt second = frame / LOGICFRAMES_PER_SECOND;
	if( !newGame && second == s_lastSecond )
		return;
	s_lastSecond = second;

	if( newGame )
	{
		s_logged.clear();
		s_local = s_shroud = s_ghost = -2;
		for( Int i = 0; i < ThePlayerList->getPlayerCount(); ++i )
		{
			Player *p = ThePlayerList->getNthPlayer( i );
			if( p != NULL )
				DEBUG_LOG(( "COLORDIAG %s: player %d has colour %06X, %s, side %s\n", GameLogic_colorProbeWhen(), p->getPlayerIndex(),
					(UnsignedInt)p->getPlayerColor() & 0xFFFFFF, p->getPlayerType() == PLAYER_HUMAN ? "human" : "computer",
					p->getSide().str() ));
		}
	}

	const Int local = ThePlayerList->getLocalPlayer() ? ThePlayerList->getLocalPlayer()->getPlayerIndex() : -1;
	const Int shroud = TheObserverCamera.getShroudPlayerIndex();
	// (tcdiag3) a helper test can have another player's buildings watched: "74:P"
	static Int s_watched = -2;
	if( s_watched == -2 )
	{
		extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
		std::vector< UnsignedInt > which;
		s_watched = ( GameLogic_autoTestCode( 74, &which ) && !which.empty() ) ? (Int)which[ 0 ] : -1;
	}
	const Int watched = s_watched >= 0 ? s_watched : local;
	const Int ghost = TheGhostObjectManager ? TheGhostObjectManager->getLocalPlayerIndex() : -1;
	if( local != s_local || shroud != s_shroud || ghost != s_ghost )
	{
		DEBUG_LOG(( "COLORDIAG %s: me is player %d, the fog drawn is player %d's, the ghosts are player %d's\n",
			GameLogic_colorProbeWhen(), local, shroud, ghost ));
		s_local = local;
		s_shroud = shroud;
		s_ghost = ghost;
	}

	// my buildings, and their models' colours
	struct Mine { RenderObjClass *robj; Drawable *draw; Vector3 at; };
	std::vector< Mine > mine;
	RefRenderObjListIterator it( &renderList );
	for( it.First(); !it.Is_Done(); it.Next() )
	{
		RenderObjClass *robj = it.Peek_Obj();
		DrawableInfo *info = robj != NULL ? (DrawableInfo *)robj->Get_User_Data() : NULL;
		Drawable *draw = info != NULL ? info->m_drawable : NULL;
		if( draw == NULL || !draw->getObjectForDraw().hasObject || draw->getObjectForDraw().playerIndex != watched
				|| !draw->isKindOf( KINDOF_STRUCTURE ) )
			continue;
		Mine m;
		m.robj = robj;
		m.draw = draw;
		m.at = robj->Get_Position();
		mine.push_back( m );
		const UnsignedInt drawn = (UnsignedInt)robj->Get_ObjectColor() & 0xFFFFFF;
		const UnsignedInt owner = (UnsignedInt)draw->getObjectForDraw().playerColor & 0xFFFFFF;
		if( drawn != 0 && drawn != owner && s_logged.insert( std::make_pair( (UnsignedInt)draw->getID(), drawn ) ).second )
			DEBUG_LOG(( "COLORDIAG %s: my %s %u (model %s) is in colour %06X, but its owner's colour is %06X\n", GameLogic_colorProbeWhen(),
				draw->getTemplate()->getName().str(), (UnsignedInt)draw->getID(), robj->Get_Name() ? robj->Get_Name() : "?", drawn, owner ));
	}
	// (tcdiag6) every model each of these buildings is drawn with right now - its draw modules' own too, which the
	// look below passes over - with its colour, its level of detail and whether it is drawn; logged when it changes
	{
		static std::map< UnsignedInt, std::string > s_models;
		if( newGame )
			s_models.clear();
		std::map< UnsignedInt, std::string > now;
		std::map< UnsignedInt, const Drawable * > whose;
		for( size_t k = 0; k < mine.size(); ++k )
		{
			RenderObjClass *robj = mine[ k ].robj;
			char one[ 160 ];
			Int level = -1, levels = 1;
			if( robj->Class_ID() == RenderObjClass::CLASSID_HLOD )
			{
				level = ( (HLodClass *)robj )->Get_LOD_Level();
				levels = ( (HLodClass *)robj )->Get_LOD_Count();
			}
			snprintf( one, sizeof( one ), "%s%s %06X lod %d/%d %s", now[ (UnsignedInt)mine[ k ].draw->getID() ].empty() ? "" : " | ",
				robj->Get_Name() ? robj->Get_Name() : "?", (UnsignedInt)robj->Get_ObjectColor() & 0xFFFFFF, level, levels,
				robj->Is_Really_Visible() ? "drawn" : "hidden" );
			now[ (UnsignedInt)mine[ k ].draw->getID() ] += one;
			whose[ (UnsignedInt)mine[ k ].draw->getID() ] = mine[ k ].draw;
		}
		for( std::map< UnsignedInt, std::string >::iterator m = now.begin(); m != now.end(); ++m )
		{
			if( s_models[ m->first ] == m->second )
				continue;
			s_models[ m->first ] = m->second;
			DEBUG_LOG(( "COLORDIAG %s: my %s %u is drawn with: %s\n", GameLogic_colorProbeWhen(),
				whose[ m->first ]->getTemplate()->getName().str(), m->first, m->second.c_str() ));
		}
	}
	if( mine.empty() )
		return;

	// anything else standing in the middle of one of them
	for( it.First(); !it.Is_Done(); it.Next() )
	{
		RenderObjClass *robj = it.Peek_Obj();
		if( robj == NULL || robj->Class_ID() == RenderObjClass::CLASSID_TILEMAP || robj->Class_ID() == RenderObjClass::CLASSID_IMAGE3D )
			continue;
		const Vector3 at = robj->Get_Position();
		DrawableInfo *info = (DrawableInfo *)robj->Get_User_Data();
		Drawable *draw = info != NULL ? info->m_drawable : NULL;
		for( size_t k = 0; k < mine.size(); ++k )
		{
			if( robj == mine[ k ].robj || ( draw != NULL && draw == mine[ k ].draw ) )
				continue;
			const Real dx = at.X - mine[ k ].at.X;
			const Real dy = at.Y - mine[ k ].at.Y;
			if( dx * dx + dy * dy > 2.0f * 2.0f )
				continue;
			const UnsignedInt which = (UnsignedInt)( (uintptr_t)robj >> 4 );
			if( !s_logged.insert( std::make_pair( (UnsignedInt)mine[ k ].draw->getID() | 0x80000000u, which ) ).second )
				continue;
			DEBUG_LOG(( "COLORDIAG %s: on my %s %u stands another model %s in colour %06X, %s %s %u of player %d, %s\n", GameLogic_colorProbeWhen(),
				mine[ k ].draw->getTemplate()->getName().str(), (UnsignedInt)mine[ k ].draw->getID(),
				robj->Get_Name() ? robj->Get_Name() : "?", (UnsignedInt)robj->Get_ObjectColor() & 0xFFFFFF,
				draw != NULL ? "part of" : ( info != NULL && info->m_ghostObject != NULL ? "a ghost (a remembered picture)" : "with no drawable" ),
				draw != NULL ? draw->getTemplate()->getName().str() : "-", draw != NULL ? (UnsignedInt)draw->getID() : 0,
				draw != NULL ? draw->getObjectForDraw().playerIndex : -1, robj->Is_Really_Visible() ? "drawn" : "hidden" ));
		}
	}
}

void RTS3DScene::Render(RenderInfoClass & rinfo)
{
	// Covers both submission and Flush, including sorted draws. Nested reflections and
	// custom passes cannot borrow the main view's map or its stencil ownership.
	SunShadow::SceneScope sunScene(DX8Wrapper::_Get_D3D_Device(),
		m_customPassMode == SCENE_PASS_DEFAULT && !ShaderClass::Is_Backface_Culling_Inverted()
		&& Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE);
	USE_PERF_TIMER(NonTerrainRender)
	DX8Wrapper::Set_Fog(FogEnabled, FogColor, FogStart, FogEnd);

	if (Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE)
	{
		if (m_customPassMode == SCENE_PASS_DEFAULT)
		{	//Regular rendering pass with no effects
			updatePlayerColorPasses();///@todo: this probably doesn't need to be done each frame.
			if (!ShaderClass::Is_Backface_Culling_Inverted())
				colorProbeScene( RenderList );		// tcdiag2: the colour probe, once a game second
			updateFixedLightEnvironments(rinfo);
			MMScenery_RenderSky(rinfo);		// Mirror Madness mm26: the Arctic sky first, behind everything
			MMOffMapBox_Render(rinfo);		// mm27: then the black box over an off-map corner, in front of all behind it
			Customized_Render(rinfo);
#ifdef DEBUG_LOGGING
			const Int64 tFlushStart = Clock_Ticks();		// (Multi-Core 14b)
#endif
			Flush(rinfo);
#ifdef DEBUG_LOGGING
			TheSceneFlushMS += sceneElapsedMS( tFlushStart, Clock_Ticks() );
#endif
		}
		else
		if (m_customPassMode == SCENE_PASS_ALPHA_MASK)
		{
			//a projected alpha texture which will later be used to determine where
			//wireframe should be visible.
			///@todo: Clearing to black may not be needed if the scene already did the clear.
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_ALPHA);
			DX8Wrapper::Set_DX8_ZBias(0);
			//Since all objects will be rendered with same material, disable resetting until all are done.
			m_maskMaterialPass->setAllowUninstall(FALSE);

			Customized_Render(rinfo);	//render mask into alpha channel and fill z-buffer with depth values.
			Flush(rinfo);
			m_maskMaterialPass->setAllowUninstall(TRUE);
			m_maskMaterialPass->UnInstall_Materials();

			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_BLUE|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_RED);

			ShaderClass::Invalidate();
		}
	}
	else
	{
		Bool old_enable=WW3D::Is_Texturing_Enabled();
		if (Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_CLEAR_LINE)
		{	//render scene with solid black color but have destination alpha store
			//a projected alpha texture which will later be used to determine where
			//wireframe should be visible.
			///@todo: Clearing to black may not be needed if the scene already did the clear.
			DX8Wrapper::Clear(true, false, Vector3(0.0f,0.0f,0.0f),1.0f);	// Clear color but not z
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_ALPHA);
			DX8Wrapper::Set_DX8_ZBias(0);
			
			//We're only filling the z-buffer so ignore normal textures and state changes to speed things up.
			m_customPassMode = SCENE_PASS_ALPHA_MASK;
			m_maskMaterialPass->setAllowUninstall(FALSE);

			Customized_Render(rinfo);	//render mask into alpha channel and fill z-buffer with depth values.
			Flush(rinfo);

			m_maskMaterialPass->setAllowUninstall(TRUE);
			m_maskMaterialPass->UnInstall_Materials();
			
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_BLUE|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_RED);
			WW3D::Enable_Coloring(0xff008000);
			WW3D::Enable_Texturing(false);
			DX8Wrapper::Set_DX8_Render_State(D3DRS_FILLMODE,D3DFILL_WIREFRAME);

			//Move maximum z-buffer value in a little to shift all z-values closer
			//and thus forcing line to appear on top of previous pass.
			Real nearZ,farZ;
			rinfo.Camera.Get_Zbuffer_Range(nearZ, farZ);
			rinfo.Camera.Set_Zbuffer_Range(nearZ, farZ-ZBias);
			rinfo.Camera.Apply();

//			DX8Wrapper::Set_DX8_Render_State (D3DRS_ZBIAS, 4);
			Customized_Render(rinfo);	//render wireframe where z-test passes
			Flush(rinfo);
			DX8Wrapper::Set_DX8_Render_State(D3DRS_FILLMODE,D3DFILL_SOLID);

			rinfo.Camera.Set_Zbuffer_Range(nearZ, farZ);
			rinfo.Camera.Apply();

//			DX8Wrapper::Set_DX8_ZBias(0);
			WW3D::Enable_Texturing(old_enable);
			WW3D::Enable_Coloring(0);

			ShaderClass::Invalidate();
		}
		else
		{	//old W3D custom rendering code.

			//Disable writes to color buffer to save memory bandwidth - we only need Z.
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,0);
			DX8Wrapper::Set_DX8_ZBias(0);
			Customized_Render(rinfo);
			Flush(rinfo);
			//Re-enable writes to color buffer.
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,D3DCOLORWRITEENABLE_BLUE|D3DCOLORWRITEENABLE_GREEN|D3DCOLORWRITEENABLE_RED);

			switch (Get_Extra_Pass_Polygon_Mode()) {
			case EXTRA_PASS_LINE:
				WW3D::Enable_Texturing(false);
				DX8Wrapper::Set_DX8_Render_State(D3DRS_FILLMODE,D3DFILL_WIREFRAME);
				DX8Wrapper::Set_DX8_ZBias(7);
				Customized_Render(rinfo);
				break;
			case EXTRA_PASS_CLEAR_LINE:
				DX8Wrapper::Clear(true, false, Vector3(0.0f,0.0f,0.0f), 0.0f);	// Clear color but not z
				WW3D::Enable_Texturing(false);
				WW3D::Enable_Coloring(0xff008000);
				DX8Wrapper::Set_DX8_Render_State(D3DRS_FILLMODE,D3DFILL_WIREFRAME);
				DX8Wrapper::Set_DX8_ZBias(7);
				Customized_Render(rinfo);
				break;
			}
			Flush(rinfo);
			DX8Wrapper::Set_DX8_Render_State(D3DRS_FILLMODE,D3DFILL_SOLID);
			DX8Wrapper::Set_DX8_ZBias(0);
			WW3D::Enable_Texturing(old_enable);
			WW3D::Enable_Coloring(0);
			ShaderClass::Invalidate();
		}
	}
}

//=============================================================================
// RTS3DScene::Customized_Renderer
//=============================================================================
/** Custom render method for the RTS3DScene, custom render properties for our
  * particular game go here */
//=============================================================================
//-------------------------------------------------------------------------------------------------
/** The dynamic point lights (explosions, muzzle flashes, burning wrecks) for the Direct3D 11 frame
		to light per pixel (BLAST_LIGHT_SAMPLING), the BLAST_LIGHT_SLOTS nearest the camera.  The
		colours go over divided by the map's terrain light, the way the headlights' gain is worked out
		(W3DModelDraw::lightHeadlights), so the shader multiplies the lit pixel by one plus the sum.
		Lights the terrain relight would skip (a near reach under a tenth of a unit) are skipped here
		too.  Client only: the lights are what FX lists put up and nothing in logic reads them. */
static void handBlastLights(RefRenderObjListClass &dynamicLights, const Vector3 &camera)
{
	if (!Direct3D11_Lights_Per_Pixel())
		return;

	static std::vector< std::pair<Real, W3DDynamicLight*> > nearest;
	nearest.clear();
	RefRenderObjListIterator it(&dynamicLights);
	for (it.First(); !it.Is_Done(); it.Next())
	{
		W3DDynamicLight *light = (W3DDynamicLight*)it.Peek_Obj();
		if (!light->isEnabled() || light->Get_Type() != LightClass::POINT)
			continue;
		float nearReach, farReach;
		light->Get_Far_Attenuation_Range(nearReach, farReach);
		if (nearReach < 0.1f || farReach <= 0.0f)
			continue;
		const Vector3 d = light->Get_Position() - camera;
		nearest.push_back(std::make_pair(d.Length2(), light));
	}
	// ponytail: nearest the camera, not nearest the screen's middle; weigh by on-screen reach if a
	// barrage just off the edge ever steals slots from the fight in view.
	std::sort(nearest.begin(), nearest.end(),
		[](const std::pair<Real, W3DDynamicLight*> &a, const std::pair<Real, W3DDynamicLight*> &b)
		{ return a.first < b.first; });

	const RGBColor &ambient = TheGlobalData->m_terrainAmbient[0];
	const RGBColor &diffuse = TheGlobalData->m_terrainDiffuse[0];
	const Real map[3] = { ambient.red + diffuse.red, ambient.green + diffuse.green, ambient.blue + diffuse.blue };
	const Real mean = (map[0] + map[1] + map[2]) / 3.0f;
	Real base[3];
	for (Int c = 0; c < 3; ++c)
		base[c] = sqrtf((map[c] > 0.15f ? map[c] : 0.15f) * (mean > 0.15f ? mean : 0.15f));

	static float lights[BLAST_LIGHT_SLOTS][BLAST_LIGHT_FLOATS];
	unsigned count = 0;
	// The Firelight option's fires come first, so a barrage's muzzle flashes cannot take a burning base
	// off the ground for a frame and give it back the next; FireLights::MAX_LIGHTS leaves the pulses the rest.
	Int fireCount;
	const FireLights::Light *fires = getFirelights(&fireCount);
	for (Int i = 0; i < fireCount; ++i)
	{
		const FireLights::Light &fire = fires[i];
		float *slot = lights[count++];
		slot[0] = fire.x; slot[1] = fire.y; slot[2] = fire.z; slot[3] = fire.reach;
		slot[4] = fire.red / base[0]; slot[5] = fire.green / base[1]; slot[6] = fire.blue / base[2];
		slot[7] = fire.inner;
		slot[8] = slot[4] * FireLights::AMBIENT_SHARE; slot[9] = slot[5] * FireLights::AMBIENT_SHARE; slot[10] = slot[6] * FireLights::AMBIENT_SHARE;
		slot[11] = 0.0f;
	}
	for (size_t i = 0; i < nearest.size() && count < BLAST_LIGHT_SLOTS; ++i)
	{
		W3DDynamicLight *light = nearest[i].second;
		float nearReach, farReach;
		light->Get_Far_Attenuation_Range(nearReach, farReach);
		Vector3 position = light->Get_Position(), lightDiffuse, lightAmbient;
		light->Get_Diffuse(&lightDiffuse);
		light->Get_Ambient(&lightAmbient);
		float *slot = lights[count++];
		slot[0] = position.X; slot[1] = position.Y; slot[2] = position.Z; slot[3] = farReach;
		slot[4] = lightDiffuse.X / base[0]; slot[5] = lightDiffuse.Y / base[1]; slot[6] = lightDiffuse.Z / base[2];
		slot[7] = nearReach;
		slot[8] = lightAmbient.X / base[0]; slot[9] = lightAmbient.Y / base[1]; slot[10] = lightAmbient.Z / base[2];
		slot[11] = 0.0f;
	}
	Direct3D11_Set_Blast_Lights(&lights[0][0], count);
}

// (Multi-Core 21) The visible models posed on the helpers before the scene is walked.  Render's first half
// (Animatable3DObjClass::Pose_For_Render: the animation clock moved on, then the bones and the parts' transforms
// when the hierarchy is out of date) was the main thread's for every model, one after another, as the walk drew
// them.  It reads the model, its HTree and the shared animation data and writes only the model and its parts -
// the same analysis the sun's shadow pass makes for its casters (W3DVolumetricShadow.cpp, gatherCaster) - so each
// model is a job item, and Render then finds the pose current at the same W3D time, exactly as the shadow pass,
// the scene and the occluded flush find each other's within one frame.  Only models the frame draws are posed:
// every visible one is drawn, by the walk, the occluded flush or the see-through pass, except that the occluded
// flush draws at most POSE_OCCLUDEE_CAP of one player's potential occludees; a frame past that is posed where it
// is drawn, as before, so no model's clock moves on a frame it is not drawn.  A part of another model is left to
// its container.  "10:0" in a replay profile poses every model where it is drawn.
Bool TheParallelPoses = TRUE;
static const Int POSE_OCCLUDEE_CAP = 4096;		// MAX_VISIBLE_OCCLUDED_PLAYER_OBJECTS, below ((G363) 512: the lists' room)
static std::vector<RenderObjClass *> s_poseModels;

// (Multi-Core 25) And then the bounds the drawn level's rigid meshes test against the view in
// MeshClass::Render, from the transforms just made: each mesh caches its own (Get_Bounding_Box), which
// the walk then finds current - the same box, made from the same transform, made earlier.  "14:0" in a
// replay profile leaves them to the walk.
Bool ThePosedBounds = TRUE;

static void poseVisibleModel( Int index, void * )
{
	HLodClass *hlod = (HLodClass *)s_poseModels[ index ];
	hlod->Pose_For_Render();
	// (G415) the bounds of what stands where it stood are there already
	if (ThePosedBounds && (!hlod->Are_Bounds_Settled() || (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_KEPT) != 0))
	{
		hlod->Note_Bounds_Settled();
		/* (G233) the skins' bounds as well, and those of the last level, which the shadows are made from: while the picture is drawn
			 the shadows are worked out beside it, and both ask these models where they are; from here on they only read it. */
		const int drawn = hlod->Get_LOD_Level();
		const int last = hlod->Get_LOD_Count() - 1;
		for (int lod = drawn; ; lod = last)
		{
			const int count = hlod->Get_Lod_Model_Count( lod );
			const int fetched = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_AHEAD) == 0 ? count - HLodClass::PLAN_PARTS_AHEAD : 0;		// (G370)
			for (int i = 0; i < count; ++i)
			{
				if (i < fetched)
					static_cast<const MeshClass *>( hlod->Peek_Lod_Model( lod, i + HLodClass::PLAN_PARTS_AHEAD ) )->Fetch_For_Plan();
				RenderObjClass *model = hlod->Peek_Lod_Model( lod, i );
				if (model != NULL && model->Class_ID() == RenderObjClass::CLASSID_MESH && model->Is_Not_Hidden_At_All()
						&& ((MeshClass *)model)->Peek_Model() != NULL)
					(void)model->Get_Bounding_Box();
			}
			if (lod == last)
				break;
		}
	}
}

/// (G415) nothing of the parts of one that stands where it stood
static inline void fetchForPose( Int index, Int step )
{
	const HLodClass *const hlod = (const HLodClass *)s_poseModels[ index ];
	if (step == 0 || (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_KEPT) != 0 || !hlod->Is_Pose_Settled() || !hlod->Are_Bounds_Settled())
		hlod->Fetch_For_Plan( step );
}

/// (G370) the same for some neighbours, the next ones asked of memory while the ones before them are posed, as planWalkStretch does it
enum { POSES_A_STRETCH = 16 };
static void poseModelsStretch( Int index, void * )
{
	const Int first = index * POSES_A_STRETCH;
	const Int end = min( first + (Int)POSES_A_STRETCH, (Int)s_poseModels.size() );
	const Bool ahead = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_AHEAD) == 0;
	if (ahead)
		for (Int step = 0; step < 4; ++step)
			for (Int model = first; model < min( end, first + 8 - 2 * step ); ++model)
				fetchForPose( model, step );
	for (Int model = first; model < end; ++model)
	{
		if (ahead)
			for (Int step = 0; step < 4; ++step)
				if (model + 8 - 2 * step < end)
					fetchForPose( model + 8 - 2 * step, step );
		poseVisibleModel( model, NULL );
	}
}

/// (G281) the models to pose, into s_poseModels.  FALSE: the models are posed where they are drawn
static Bool collectPoses( const std::vector<RenderObjClass *> &visible, RenderObjClass *const *occludees,
	Int occludeeCount, Int occluderCount )
{
	if (occludeeCount && occluderCount)
	{
		Int perPlayer[ MAX_PLAYER_COUNT ];
		memset( perPlayer, 0, sizeof( perPlayer ) );
		for (Int i = 0; i < occludeeCount; ++i)
		{
			const Drawable *draw = ((DrawableInfo *)occludees[ i ]->Get_User_Data())->m_drawable;
			if (++perPlayer[ draw->getObjectForDraw().playerIndex ] > POSE_OCCLUDEE_CAP)
				return FALSE;
		}
	}
	s_poseModels.clear();
	for (size_t v = 0; v < visible.size(); ++v)
	{
		RenderObjClass *robj = visible[ v ];
		if (robj == NULL || robj->Class_ID() != RenderObjClass::CLASSID_HLOD || !robj->Is_Really_Visible()
				|| robj->Get_Container() != NULL)
			continue;
		s_poseModels.push_back( robj );
	}
	return TRUE;
}

/// on the helpers of the thread it runs on: the main thread's, or (G281) the second hand's
static void posesTask( void * )
{
	JobSystem::parallel_for( ((Int)s_poseModels.size() + POSES_A_STRETCH - 1) / POSES_A_STRETCH, 1, poseModelsStretch, NULL );
}

/// (G233) from the poses on until the shadows' turn the models are only read: the volumes are worked out meanwhile, and (G267) before
/// them the walk of the objects themselves, which comes sooner
void RTS3DScene::beginBesidePicture( RenderInfoClass &rinfo, UnsignedInt poses )
{
	beginWalkPlan( rinfo );
	beginOutlines( rinfo, poses );
	if (TheW3DVolumetricShadowManager && !(TheWaterRenderObj && TheWaterRenderObj->isModernFullMirror()))
		TheW3DVolumetricShadowManager->beginShadows( rinfo.Camera, poses );
}

static Bool beginSorted( Bool aside );		// (G409)

void RTS3DScene::Customized_Render( RenderInfoClass &rinfo )
{
#ifdef DIRTY_CONDITION_FLAGS
	StDrawableDirtyStuffLocker lockDirtyStuff;
#endif

	RenderObjClass *terrainObject=NULL,*robj;
	const Bool ghostsWithTheWalk = s_ghostsWithTheWalk;		// (G422) this view's: a mirror's test may come in between
	s_occludeesSortedCount = -1;		// (G267) of another view
	m_translucentObjectsCount = 0;	//start of new frame so no translucent objects
	m_occludedObjectsCount = 0;

	/* The sun's depth pass runs before the frame rather than with the shadows, because it flushes
		 the mesh renderer and drains the sort lists: run in the middle of a frame it drew the
		 helicopters' rotor discs into the shadow map instead of onto the screen, and they went
		 missing from both.  Here nothing is queued yet.  SHADOW-MAP-PLAN.md phase 1.

		 "Here" is the frame's own pass and no other.  A map whose water reflects draws the scene a
		 second time into the mirror texture, from inside WaterRenderObjClass::Render, which is
		 itself inside the frame this function started - so that second Customized_Render reached
		 this line with the whole frame already queued, and the drain took the surf and the
		 helicopters off the screen and into a depth buffer.  The main menu's shell map is a water
		 map, which is where it showed.  The guards are the ones queueShadows uses further down. */
	if (TheW3DVolumetricShadowManager != NULL && m_customPassMode == SCENE_PASS_DEFAULT &&
		!ShaderClass::Is_Backface_Culling_Inverted() &&
		Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE)
	{
		TheW3DVolumetricShadowManager->renderShadowMap(rinfo.Camera);
		// Before the frame for the same reason: it has to lie under all of it.  The pass above has just
		// handed the backend the camera it needs.
		if (TheGlobalData->m_atmosphere)
			Direct3D11_Atmosphere_Sky();
	}

	Int localPlayerIndex = ThePlayerList ? TheObserverCamera.getShroudPlayerIndex() : 0;

#define USE_LIGHT_ENV 1

#ifdef DEBUG_LOGGING
	Int64 tPartStart = Clock_Ticks();		// (Multi-Core 14b) the scene's own parts
#endif
   if (!Visibility_Checked) {
      // set the visibility bit in all render objects in all layers.
	   Visibility_Check(&rinfo.Camera);
#ifdef USE_NON_STENCIL_OCCLUSION
	   flagOccludedObjects(&rinfo.Camera);
#endif
   }
   Visibility_Checked = false;
	SCENE_STEP( "scene: in view" );
#ifdef DEBUG_LOGGING
	{
		const Int64 now = Clock_Ticks();
		TheSceneVisibilityMS += sceneElapsedMS( tPartStart, now );
		tPartStart = now;
	}
#endif

	/* (G281) What the picture needs of the things standing on the ground is made while the ground itself is drawn: the third hand lays
		 the decals from here (they ask where a model stands, which is settled), and the second one makes the poses, the plan of the
		 walk and the shadows once the lights have stepped.  They were begun behind the ground before, and the main thread, with little
		 to do until the decals' turn, waited for them. */
	const Bool posesApart = TheParallelPoses && m_customPassMode == SCENE_PASS_DEFAULT && !ShaderClass::Is_Backface_Culling_Inverted()
		&& Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE;
	const Bool sooner = posesApart && SideJobs::isReady() && TheTerrainRenderObject != NULL && !m_drawTerrainOnly
		&& (TheDrawingAsBefore & DRAWING_AS_BEFORE_SOONER) == 0;
	Bool posing = FALSE;
	Bool fillsAside = FALSE;		// (G412)
	UnsignedInt poseTask = 0;
	// (G315) the poses at once: what steps below - the lights and the ground - has nothing to do with them, and the plan of the walk, which
	// the picture waits for, comes behind them
	const Bool posesFirst = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_WAIT) == 0;
	if (sooner && posesFirst && collectPoses( m_visibleObjects, m_potentialOccludees, m_numPotentialOccludees, m_numPotentialOccluders ))
	{
		posing = TRUE;
		poseTask = SideJobs::start( posesTask, NULL, SideJobs::SECOND_HAND, "poses" );
	}

	if (m_customPassMode == SCENE_PASS_DEFAULT && !ShaderClass::Is_Backface_Culling_Inverted())
	{
		parkSpentDynamicLights();
		if (sooner && TheW3DProjectedShadowManager)
			TheW3DProjectedShadowManager->beginDecals( rinfo );		// (G277)
		// (G267) the pools of poison and fire on the ground, laid until the smoke's turn
		if (!posesFirst && TheParticleSystemManager != NULL && Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE)
			static_cast<W3DParticleSystemManager *>( TheParticleSystemManager )->beginFields( rinfo );
	}

	// (G330) the ground's own step waits until the walk's plan is begun, which asks the lights and nothing of the ground: the picture waits for it
	const Bool groundLater = sooner;
	RefRenderObjListIterator it(&UpdateList);
	// allow all objects in the update list to do their "every frame" processing
	for (it.First(); !it.Is_Done(); it.Next()) {
		RenderObjClass * robj = it.Peek_Obj();
		if (robj->Class_ID() == RenderObjClass::CLASSID_TILEMAP)
		{
			terrainObject=robj;	//found terrain object, store for later.
			if (groundLater)
				continue;
		}
		if (!ShaderClass::Is_Backface_Culling_Inverted()) {
			// If we are doing water mirror, we draw with backface culling inverted.  In this case, 
			// we only want to call On_Frame_Update if we aren't drawing water, as otherwise
			// we get 2 frame updates per frame, and it screws up the particle emitters.
			// The Modern mirror also reuses the terrain textures, visibility and LOD from that update.
			it.Peek_Obj()->On_Frame_Update();
		}
	}
	SCENE_STEP( "scene: frame updates" );
#ifdef DEBUG_LOGGING
	{
		const Int64 now = Clock_Ticks();
		TheSceneFrameUpdateMS += sceneElapsedMS( tPartStart, now );
		tPartStart = now;
	}
#endif

	Direct3D11_Set_Hemi_Ambient(TheGlobalData->m_hemiAmbient);

	// After the lights' fade has stepped and before the terrain and the models are lit.
	if (m_customPassMode == SCENE_PASS_DEFAULT && !ShaderClass::Is_Backface_Culling_Inverted())
		handBlastLights(m_dynamicLightList, rinfo.Camera.Get_Position());

	if (sooner && terrainObject)
	{	// (G281)
		rinfo.light_environment = NULL;		// as the ground's turn sets it: the walk's plan asks
		if (!posesFirst && collectPoses( m_visibleObjects, m_potentialOccludees, m_numPotentialOccludees, m_numPotentialOccluders ))
		{
			posing = TRUE;
			poseTask = SideJobs::start( posesTask, NULL, SideJobs::SECOND_HAND, "poses" );
		}
		if (posing && ThePosedBounds)
			beginBesidePicture( rinfo, poseTask );
	}
	if (groundLater && terrainObject)
		terrainObject->On_Frame_Update();		// (G330)
	// (G318) the third hand lays the pools last: their turn comes with the smoke, long after the decals' and the shadows'
	if (posesFirst && m_customPassMode == SCENE_PASS_DEFAULT && !ShaderClass::Is_Backface_Culling_Inverted()
			&& TheParticleSystemManager != NULL && Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE)
		static_cast<W3DParticleSystemManager *>( TheParticleSystemManager )->beginFields( rinfo );
	if (sooner && m_customPassMode == SCENE_PASS_DEFAULT && !ShaderClass::Is_Backface_Culling_Inverted())
	{
		// (G412) the smoke's quads, and the sorting pool out of them and the models' see-through pieces, behind the walk's plan
		fillsAside = posing && TheParticleSystemManager != NULL && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_BEGUN) == 0
			&& Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE;
		const Bool pieces = beginSorted( fillsAside );		// (G409)
		if (fillsAside)
			static_cast<W3DParticleSystemManager *>( TheParticleSystemManager )->beginFillsAside( rinfo, pieces );
	}

	SCENE_STEP( "scene: begun beside" );
	//terrain needs to be rendered first
	if (terrainObject)	// Don't check visibility - terrain is always visible. jba.
	{		
		robj=terrainObject;
		rinfo.light_environment = NULL;		// Terrain is self lit.
		rinfo.Camera.Set_User_Data(this);	//pass the scene to terrain via user data.
		if (m_customPassMode == SCENE_PASS_DEFAULT && m_shroudMaterialPass)
		{
			rinfo.Push_Material_Pass(m_shroudMaterialPass);
			robj->Render(rinfo);
			rinfo.Pop_Material_Pass();
		}
		else
		if (m_customPassMode == SCENE_PASS_ALPHA_MASK && m_maskMaterialPass)
		{
			rinfo.Push_Material_Pass(m_maskMaterialPass);
			robj->Render(rinfo);
			rinfo.Pop_Material_Pass();
		}
		else
		robj->Render(rinfo);
	}
	SCENE_GPU_MARK( DX11_PASS_TERRAIN );		// (G88)
#ifdef DEBUG_LOGGING
	{
		const Int64 now = Clock_Ticks();
		TheSceneTerrainMS += sceneElapsedMS( tPartStart, now );
		tPartStart = now;
	}
#endif

	if (m_drawTerrainOnly) {
		return;
	}
#ifdef EXTENDED_STATS
	if (DX8Wrapper::stats.m_disableObjects) { 
		return;
	}
#endif

	if (posing)
	{
		if (TheParticleSystemManager != NULL && !fillsAside)		// (G313) meanwhile
			static_cast<W3DParticleSystemManager *>( TheParticleSystemManager )->beginFills( rinfo );
		if ((TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_FOURTH) == 0)		// (G456) here first: the poses are waited for as well, and now the plan is there sooner
			doMeanwhile();
		SideJobs::waitFor( poseTask );
	}
	else if (posesApart && !(sooner && terrainObject)
			&& collectPoses( m_visibleObjects, m_potentialOccludees, m_numPotentialOccludees, m_numPotentialOccluders ))
	{
		posesTask( NULL );
		if (ThePosedBounds && terrainObject)
		{
			if (TheW3DProjectedShadowManager)
				TheW3DProjectedShadowManager->beginDecals( rinfo );		// (G277)
			beginBesidePicture( rinfo );
		}
		else if (ThePosedBounds)
			beginWalkPlan( rinfo );
	}

	SCENE_STEP( "scene: poses there" );
	// loop through the visible render objects: m_visibleObjects is RenderList's visible ones in its
	// order (Add_Render_Object), and the ~85% of the list off the screen cost this walk most of its
	// time.  By index, so an object removed during renderOneObject() only leaves a null behind.
	// (G459) and of them only the ones that the test of the view did not put in one of its lists, which is all but a few
	const Bool itself = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_COLOURS) == 0;
	for (size_t v = 0; v < (itself ? m_visibleItself.size() : m_visibleObjects.size()); ++v)
	{
		robj = m_visibleObjects[itself ? m_visibleItself[v] : v];
		if (robj == NULL || robj->Class_ID() == RenderObjClass::CLASSID_TILEMAP)
			continue;	//we already rendered terrain

		if (robj->Is_Really_Visible()) {
			DrawableInfo *drawInfo = (DrawableInfo *)robj->Get_User_Data();
			Drawable *draw=NULL;
			if (drawInfo)
				draw = drawInfo->m_drawable;
			if (ghostsWithTheWalk && isGhost(drawInfo))
				continue;		// (G422)
#ifdef USE_NON_STENCIL_OCCLUSION
			if (!(draw && drawInfo->m_flags & DrawableInfo::ERF_DELAYED_RENDER))	//model rendering is delayed for some reason until end of normal scene
#else
			if (!(draw && drawInfo->m_flags & (DrawableInfo::ERF_DELAYED_RENDER|DrawableInfo::ERF_POTENTIAL_OCCLUDER|DrawableInfo::ERF_IS_NON_OCCLUDER_OR_OCCLUDEE)))	//in this mode we delay almost all objects in order to do correct sorting with stencil.
#endif
				renderOneObject(rinfo, robj, localPlayerIndex);
		}
	}
#ifdef DEBUG_LOGGING
	TheSceneObjectsMS += sceneElapsedMS( tPartStart, Clock_Ticks() );
	TheSceneVisibleObjects += (UnsignedInt)m_visibleObjects.size();
#endif

#ifdef	INCLUDE_GRANNY_IN_BUILD
	if (TheGrannyRenderObjSystem)
	{	//we only want to update granny animations once per frame, so only queue
		//them up if this is not a mirror pass.
		if (!ShaderClass::Is_Backface_Culling_Inverted())
			TheGrannyRenderObjSystem->queueUpdate();
		TheGrannyRenderObjSystem->Flush();
	}
#endif
	
	//Tell shadow manager to render shadows at the end of this frame
	//Don't draw shadows if there is no terrain present.
	if (TheW3DShadowManager && terrainObject && !ShaderClass::Is_Backface_Culling_Inverted() &&
		Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE)
		TheW3DShadowManager->queueShadows(TRUE);

	// only render particles once per frame
	if (terrainObject != NULL && TheParticleSystemManager != NULL &&
		Get_Extra_Pass_Polygon_Mode() == EXTRA_PASS_DISABLE)
	{	TheParticleSystemManager->queueParticleRender();
	}

}  // end Customized_Renderer

/**Convert a player index to a color index, we use this because color indices are
assigned in left-right binary flipped fashion so as not to occupy lower bits unless
necessary.  This is used because lower bits are free for use by stencil shadow
rendering*/
#define NUMBER_PLAYER_COLOR_BITS 4	//need 4 bits to encode 8 players because indices start at 1 (not 0).
Int playerIndexToColorIndex(Int playerIndex)
{
	Int tmp=playerIndex;
	Int result=0;
	Int flippedPosition;

	//Player index is stored in 4 bits
	for (Int i=0; i<NUMBER_PLAYER_COLOR_BITS; i++)
	{
		flippedPosition = NUMBER_PLAYER_COLOR_BITS-1-i;	//correct position of bit after it's flipped left/right

		if (flippedPosition > i)
		{	//shifting left
			result |= (tmp & (1<<i))<<(flippedPosition-i);
		}
		else
		{	//shifting right
			result |= (tmp & (1<<i))>>(i-flippedPosition);
		}
	}
	return result;
}

/** (G35b, 2026-12-12: maps of 32 players and more) The behind-building outline's colour number as stencil
	* bits: the number bit-reversed over 7 bits, the top bits first, so that few colours leave the low bits to the shadows.
	* For 1-15 these are EA's own values, playerIndexToColorIndex( n ) << 3 (bits 3-6); 16-127 reach into bits 0-2, the
	* shadows' - then the occluded flush clears the stencil before it starts and leaves only bit 7 after it (see there).
	* 127 numbers: every one of 64 players can have a colour of his own. */
#define OUTLINE_COLOR_BITS 7
static Int outlineStencilBits( Int colorNumber )
{
	Int result = 0;
	for (Int i=0; i<OUTLINE_COLOR_BITS; i++)
		if (colorNumber & (1<<i))
			result |= 1 << (OUTLINE_COLOR_BITS-1-i);
	DEBUG_ASSERTCRASH( colorNumber > 15 || result == (playerIndexToColorIndex( colorNumber ) << 3), ("outline colour numbers 1-15 must be EA's") );
	return result;
}

extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );		///< GameLogic.cpp
/** (G35b, test runs only) ZH_REPLAY_AUTOTEST "79:S": the outline colour numbers start at S, as if S-1 colours were
	* on the screen already, so the numbers of 16 and up (the stencil's low bits, the clear before and after) are drawn
	* with the colours a test replay has; "80:N": N fills more, with numbers nothing carries, to time 32 colours and more.
	* Read once; a game played at the screen has neither (1 and 0). */
static void outlineTestNumbers( Int &firstColorNumber, Int &extraFills, Bool &screenBoxes )
{
	static Int s_first = -1, s_extra = 0;
	static Bool s_boxes = TRUE;
	if (s_first < 0)
	{
		std::vector< UnsignedInt > values;
		s_first = ( GameLogic_autoTestCode( 79, &values ) && !values.empty() && values[ 0 ] >= 1 && values[ 0 ] <= 120 ) ? (Int)values[ 0 ] : 1;
		values.clear();
		if ( GameLogic_autoTestCode( 80, &values ) && !values.empty() )
			s_extra = values[ 0 ] > 127 ? 127 : (Int)values[ 0 ];
		values.clear();
		// (G35c) "81:0": every fill over the whole view again, EA's way, to set the boxes against
		if ( GameLogic_autoTestCode( 81, &values ) && !values.empty() && values[ 0 ] == 0 )
			s_boxes = FALSE;
		if (s_first != 1 || s_extra != 0 || !s_boxes)
			DEBUG_LOG(( "OUTLINE TEST: colour numbers from %d, %d fills more, fills %s\n", s_first, s_extra,
				s_boxes ? "over their colours' screen boxes" : "over the whole view" ));
	}
	firstColorNumber = s_first;
	extraFills = s_extra;
	screenBoxes = s_boxes;
}

/** (G35c, 2026-12-12) Where an occludee can have pixels on the screen: its bounding sphere, with its posed one
	* when it has one (the two the culling goes by), seen through the camera - the box round the eight corners of the cube
	* round that sphere, in the tactical view's pixels (left, top, right, bottom).  FALSE when a corner is behind the near
	* plane: then its colour's fill takes the whole view, as EA's always did.
	* Why: a colour's fill is a quad of the whole view, and with a render scale of 200% (10240x2880) and 8x multisampling
	* each costs about 0.32 ms a picture (measured: 24 more fills, 18.8 -> 26.5 ms a picture, 24 cores / 32
	* threads), every colour in view, every picture.  A colour's outline can only be where that colour's occludees were
	* drawn, which is inside this box. */
static Bool occludeeScreenBox( RenderObjClass *robj, const CameraClass &camera, Int originX, Int originY,
	Int width, Int height, Real box[ 4 ] )
{
	SphereClass sphere = robj->Get_Bounding_Sphere();
	SphereClass posed;
	if (W3DModelDraw::getPosedBoundingSphere(robj, posed))
		sphere.Add_Sphere(posed);
	Real minX = 1.0e30f, minY = 1.0e30f, maxX = -1.0e30f, maxY = -1.0e30f;
	for (Int k=0; k<8; k++)
	{
		const Vector3 corner( sphere.Center.X + ((k & 1) ? sphere.Radius : -sphere.Radius),
			sphere.Center.Y + ((k & 2) ? sphere.Radius : -sphere.Radius),
			sphere.Center.Z + ((k & 4) ? sphere.Radius : -sphere.Radius) );
		Vector3 ndc;
		if (camera.Project(ndc, corner) == CameraClass::OUTSIDE_NEAR_CLIP)
			return FALSE;
		if (ndc.X < minX) minX = ndc.X;
		if (ndc.X > maxX) maxX = ndc.X;
		if (ndc.Y < minY) minY = ndc.Y;
		if (ndc.Y > maxY) maxY = ndc.Y;
	}
	// (-1,-1) is the view's bottom left and (1,1) its top right (W3DView::worldToScreenTriReturn)
	box[ 0 ] = (Real)originX + (minX + 1.0f) * 0.5f * (Real)width;
	box[ 2 ] = (Real)originX + (maxX + 1.0f) * 0.5f * (Real)width;
	box[ 1 ] = (Real)originY + (1.0f - maxY) * 0.5f * (Real)height;
	box[ 3 ] = (Real)originY + (1.0f - minY) * 0.5f * (Real)height;
	return TRUE;
}

/* (G363) The boxes of a list's objects, on the helpers when there are many: with the whole map in view it is thousands of them. */
struct ScreenBox
{
	Real box[ 4 ];
	Bool good;			///< FALSE: some of it is behind the camera's near plane
};
struct ScreenBoxJob
{
	RenderObjClass *const *objects;
	ScreenBox *boxes;
	const CameraClass *camera;
	Int originX, originY, width, height;
};

static void screenBoxStep( Int index, void *context )
{
	const ScreenBoxJob *job = (const ScreenBoxJob *)context;
	ScreenBox &its = job->boxes[ index ];
	its.good = occludeeScreenBox( job->objects[ index ], *job->camera, job->originX, job->originY, job->width, job->height, its.box );
}

static const ScreenBox *screenBoxesOf( std::vector<ScreenBox> &room, RenderObjClass *const *objects, Int count, const CameraClass &camera,
	Int originX, Int originY, Int width, Int height )
{
	enum { FEW = 128, BOXES_A_CLAIM = 32 };
	if (room.size() < (size_t)count)
		room.resize( count );
	if (count == 0)
		return NULL;
	ScreenBoxJob job = { objects, &room[ 0 ], &camera, originX, originY, width, height };
	// a model whose bounds are asked of its pose is changed by the question: the main thread's
	if (count < FEW || W3DModelDraw::hasPosedBoundingSpheres())
		for (Int index = 0; index < count; ++index)
			screenBoxStep( index, &job );
	else
		JobSystem::parallel_for( count, BOXES_A_CLAIM, screenBoxStep, &job );
	return &room[ 0 ];
}

/**Utility function used to render a full screen quad with the specified color and
stencil mask*/
/// (G35c) box: left, top, right, bottom in the view's pixels, to fill only that part (NULL: the whole view, as EA did)
void renderStenciledPlayerColor( UnsignedInt color, UnsignedInt stencilRef, Bool clear=FALSE, const Real *box=NULL)
{
	struct _TRANSLITVERTEX {
	    Vector4 p;
		UnsignedInt color;   // diffuse color    
	} v[4];

	Int xpos, ypos, width, height;

	TheTacticalView->getOrigin(&xpos,&ypos);
	width=TheTacticalView->getWidth();
	height=TheTacticalView->getHeight();

	if (box)
	{
	    v[0].p.Set(box[2], box[3], 0.0f, 1.0f );
	    v[1].p.Set(box[2], box[1], 0.0f, 1.0f );
	    v[2].p.Set(box[0], box[3], 0.0f, 1.0f );
	    v[3].p.Set(box[0], box[1], 0.0f, 1.0f );
	}
	else
	{
    v[0].p.Set(xpos+width, ypos+height, 0.0f, 1.0f );
    v[1].p.Set(xpos+width, 0, 0.0f, 1.0f );
    v[2].p.Set(xpos, ypos+height, 0.0f, 1.0f );
    v[3].p.Set(xpos,  0, 0.0f, 1.0f );
	}
    v[0].color = color;
    v[1].color = color;
    v[2].color = color;
    v[3].color = color;

	DX8Wrapper::Set_Shader(PlayerColorShader);
	VertexMaterialClass *vmat=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
	DX8Wrapper::Set_Material(vmat);
	REF_PTR_RELEASE(vmat);
	DX8Wrapper::Apply_Render_State_Changes();	//force update all renderstates

	LPDIRECT3DDEVICE9 m_pDev=DX8Wrapper::_Get_D3D_Device();

	if (!m_pDev)
		return;	//need device to render anything.

	//draw polygons like this is very inefficient but for only 2 triangles, it's
	//not worth bothering with index/vertex buffers.
	// Through the wrapper rather than on the device: _Draw_DX8_Primitive_UP mirrors the strip into
	// the Direct3D 11 backend, which reads the format the wrapper last set and would otherwise
	// build the layout out of whatever the previous pass left behind.
	DX8Wrapper::Set_Vertex_Format(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);

	// Set stencil states
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, TRUE );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_ZENABLE, TRUE );
	RenderUInt32	oldColorWriteEnable=0x12345678;
	if (clear)
	{	//we want to clear the stencil buffer to some known value whereever a player index is stored
		Int occludedMask=TheW3DShadowManager->getStencilShadowMask();
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILREF,      0x80808080 );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILMASK,     occludedMask );	//isolate bits containing occluder|playerIndex
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILWRITEMASK,0xffffffff );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFUNC,  D3DCMP_LESS );	//only draw to pixels that match the reference value
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILZFAIL, D3DSTENCILOP_REPLACE );	
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILPASS,  D3DSTENCILOP_REPLACE );	//pixels which had occluded player colors, get MSB set.
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFAIL,  D3DSTENCILOP_ZERO );	//pixels which had no occluded player colors are cleared.
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ZFUNC, D3DCMP_NEVER  );	//fail all access to the frame buffer to improve memory bandwidth

		//disable writes to color buffer
		if (DX8Wrapper::Get_Current_Caps()->Get_DX8_Caps().PrimitiveMiscCaps & D3DPMISCCAPS_COLORWRITEENABLE)
		{	DX8Wrapper::_Get_D3D_Device()->GetRenderState(D3DRS_COLORWRITEENABLE, &oldColorWriteEnable);
			DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,0);
		}
		else
		{	//device does not support disabling writes to color buffer so fake it through alpha blending
			DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHABLENDENABLE, TRUE);
			DX8Wrapper::Set_DX8_Render_State(D3DRS_SRCBLEND, D3DBLEND_ZERO );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_DESTBLEND, D3DBLEND_ONE );
		}
	}
	else
	{	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILREF,      stencilRef );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILMASK,     0xffffffff );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILWRITEMASK,0xffffffff );	
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFUNC,  D3DCMP_EQUAL );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILPASS,  D3DSTENCILOP_KEEP );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFAIL,  D3DSTENCILOP_KEEP );

		//Make occluded pixels transparent
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHABLENDENABLE, TRUE);
		DX8Wrapper::Set_DX8_Render_State(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA );
	}

	if (DX8Wrapper::_Is_Triangle_Draw_Enabled())
		DX8Wrapper::_Draw_DX8_Primitive_UP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(_TRANSLITVERTEX));

	// turn off the stencil buffer
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, FALSE );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHABLENDENABLE, FALSE);	//restore shader state
	DX8Wrapper::Set_DX8_Render_State(D3DRS_SRCBLEND, D3DBLEND_ONE );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_DESTBLEND, D3DBLEND_ZERO );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_ZFUNC, D3DCMP_ALWAYS);

	if (oldColorWriteEnable != 0x12345678)
		DX8Wrapper::Set_DX8_Render_State(D3DRS_COLORWRITEENABLE,oldColorWriteEnable);

}  // end renderStencilShadows

/* (G88f) Every colour's fill at once (Direct3D11_Draw_Outline_Fills), set up as renderStenciledPlayerColor sets up one
	 colour's and put back as it puts back.  palette: 256 colours by the stencil's byte, 0 for none; rect the quad in the
	 view's pixels, (G347) or several beside each other.  FALSE when the backend cannot: the caller then fills a colour at a time. */
static Bool renderStenciledPlayerColorsOnce( const UnsignedInt *palette, const Real (*rects)[4], Int count )
{
	if (!DX8Wrapper::_Is_Triangle_Draw_Enabled() || DX8Wrapper::_Get_D3D_Device() == NULL)
		return FALSE;
	DX8Wrapper::Set_Shader(PlayerColorShader);
	VertexMaterialClass *vmat=VertexMaterialClass::Get_Preset(VertexMaterialClass::PRELIT_DIFFUSE);
	DX8Wrapper::Set_Material(vmat);
	REF_PTR_RELEASE(vmat);
	DX8Wrapper::Apply_Render_State_Changes();
	DX8Wrapper::Set_Vertex_Format(D3DFVF_XYZRHW | D3DFVF_DIFFUSE);
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, TRUE );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_ZENABLE, TRUE );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILMASK,     0xffffffff );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILWRITEMASK,0xffffffff );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFUNC,  D3DCMP_EQUAL );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILPASS,  D3DSTENCILOP_KEEP );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFAIL,  D3DSTENCILOP_KEEP );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHABLENDENABLE, TRUE);
	DX8Wrapper::Set_DX8_Render_State(D3DRS_SRCBLEND, D3DBLEND_SRCALPHA );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_DESTBLEND, D3DBLEND_INVSRCALPHA );
	DX8Wrapper::Apply_Render_State_Changes();
	const Bool drawn = Direct3D11_Draw_Outline_Fills( palette, rects, (unsigned)count ) ? TRUE : FALSE;
	// as renderStenciledPlayerColor leaves them
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, FALSE );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_ALPHABLENDENABLE, FALSE);
	DX8Wrapper::Set_DX8_Render_State(D3DRS_SRCBLEND, D3DBLEND_ONE );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_DESTBLEND, D3DBLEND_ZERO );
	DX8Wrapper::Set_DX8_Render_State(D3DRS_ZFUNC, D3DCMP_ALWAYS);
	return drawn;
}

/* (G347) The squares of the view a unit can stand behind a house on: those that both a unit's box and a house's reach.  Nothing else has
	 an outline.  The fill lay over the box round every unit in view, which late in a big match is the view, and the card asked the stencil
	 of every sample in it: a fifth of a millisecond at twice the size, for a few hundred that have one. */
class OutlineSquares
{
public:
	enum { WIDE = 32, COLUMNS_MOST = 256, ROWS_MOST = 128, RECTS_MOST = 256 };

	void begin( Real left, Real top, Real width, Real height )
	{
		m_left = left;
		m_top = top;
		m_right = left + width;
		m_bottom = top + height;
		m_wide = WIDE;
		while (width > (Real)(m_wide * COLUMNS_MOST) || height > (Real)(m_wide * ROWS_MOST))
			m_wide *= 2;
		m_columns = REAL_TO_INT_CEIL( width / (Real)m_wide );
		m_rows = REAL_TO_INT_CEIL( height / (Real)m_wide );
		memset( m_houses, 0, sizeof( m_houses ) );
		memset( m_fill, 0, sizeof( m_fill ) );
	}

	/// boxes in the view's pixels, taken two wider as the fills' own are; the houses first
	void addHouse( const Real *box ) { mark( box, TRUE ); }
	void addUnit( const Real *box ) { mark( box, FALSE ); }
	void housesEverywhere( void ) { memset( m_houses, 0xff, sizeof( m_houses ) ); }

	/// the marked squares as quads that do not overlap; how many, or -1: more than RECTS_MOST
	Int makeRects( Real (*rects)[4] ) const
	{
		Int count = 0;
		Int bottoms[ RECTS_MOST ];		// the row each ends before
		for (Int row=0; row<m_rows; row++)
		{
			Int column = 0;
			while (column < m_columns)
			{
				if (!isMarked( column, row ))
				{
					++column;
					continue;
				}
				const Int first = column;
				while (column < m_columns && isMarked( column, row ))
					++column;
				const Real left = m_left + (Real)(first * m_wide);
				const Real right = WWMath::Min( m_left + (Real)(column * m_wide), m_right );
				const Real bottom = WWMath::Min( m_top + (Real)((row + 1) * m_wide), m_bottom );
				Bool carried = FALSE;
				for (Int r=0; r<count; r++)
					if (bottoms[r] == row && rects[r][0] == left && rects[r][2] == right)
					{	// the same stretch of the row above: that one a row longer
						rects[r][3] = bottom;
						bottoms[r] = row + 1;
						carried = TRUE;
						break;
					}
				if (carried)
					continue;
				if (count == RECTS_MOST)
					return -1;
				rects[count][0] = left;
				rects[count][1] = m_top + (Real)(row * m_wide);
				rects[count][2] = right;
				rects[count][3] = bottom;
				bottoms[count] = row + 1;
				++count;
			}
		}
		return count;
	}

private:
	Bool isMarked( Int column, Int row ) const { return ((m_fill[row][column >> 6] >> (column & 63)) & 1) != 0; }

	void mark( const Real *box, Bool house )
	{
		if (box[2] + 2.0f <= m_left || box[3] + 2.0f <= m_top || box[0] - 2.0f >= m_right || box[1] - 2.0f >= m_bottom)
			return;
		const Int x0 = WWMath::Max( REAL_TO_INT_FLOOR( (box[0] - 2.0f - m_left) / (Real)m_wide ), 0 );
		const Int y0 = WWMath::Max( REAL_TO_INT_FLOOR( (box[1] - 2.0f - m_top) / (Real)m_wide ), 0 );
		const Int x1 = WWMath::Min( REAL_TO_INT_FLOOR( (box[2] + 2.0f - m_left) / (Real)m_wide ), m_columns - 1 );
		const Int y1 = WWMath::Min( REAL_TO_INT_FLOOR( (box[3] + 2.0f - m_top) / (Real)m_wide ), m_rows - 1 );
		for (Int word=x0 >> 6; word<=(x1 >> 6); word++)
		{
			const Int from = WWMath::Max( x0 - word * 64, 0 );
			const Int to = WWMath::Min( x1 - word * 64, 63 );
			const unsigned long long bits = (~0ull >> (63 - (to - from))) << from;
			for (Int row=y0; row<=y1; row++)
			{
				if (house)
					m_houses[row][word] |= bits;
				else
					m_fill[row][word] |= bits & m_houses[row][word];
			}
		}
	}

	Real m_left, m_top, m_right, m_bottom;
	Int m_wide, m_columns, m_rows;
	unsigned long long m_houses[ ROWS_MOST ][ COLUMNS_MOST / 64 ];
	unsigned long long m_fill[ ROWS_MOST ][ COLUMNS_MOST / 64 ];
};
static OutlineSquares s_outlineSquares;

#define MAX_VISIBLE_OCCLUDED_PLAYER_OBJECTS	4096 //maximum number of occluded objects permitted per player ((G363) was 512)
static_assert( MAX_VISIBLE_OCCLUDED_PLAYER_OBJECTS == POSE_OCCLUDEE_CAP, "poseVisibleModels keeps the occluded flush's cap" );
/* (Multi-Core 29, 2026-11-23: more cores into the scene's walk.)  The occluded flush walks every object the
	 picture draws, one after another, and renderOneObject did all of each on the main thread: the object's lighting
	 (the sun, the scene's lights, the dynamic lights near it), its look, and through HLodClass::Render and
	 MeshClass::Render each part's visibility, its lighting and looks, and its polygon renderers' texture categories.
	 Only the last of that touches anything the objects share - the categories' render task lists, the static sort
	 lists, the skins' list - and those have to be filled in the walk's order, between the walk's flushes.  So the
	 walk is planned first, on the helpers, in two forks:
	 - planWalkLighting, an object apiece: renderOneObject up to robj->Render - the shroud and its clear frame, the
	   look (chooseDrawEffect), and the lighting, made in a held lighting slot of its own (renderOneObject's
	   holdLighting, given out before the fork);
	 - here, in the walk's order: what the render info carries from one object to the next.  renderOneObject leaves
	   a look's four numbers in it after an object with a look, and heat vision's emissive after a unit seen by a
	   detector, and every later mesh takes them (Take_Draw_Effect, the overrides); each object's are worked out;
	 - planWalkMeshes, an object apiece: HLodClass/MeshClass::Plan_Walk_Render, Render's own half from those, each
	   shared list's entry left as a WalkStep, in Render's order.
	 Then the walk itself (walkOne, where it called renderOneObject) puts each planned object's steps in the lists, in
	 its turn, and leaves its look's numbers in the render info as renderOneObject did.  Everything the plan cannot
	 do the same - a decal, a ghost, a hidden or tinted object, heat vision, the shroud's pass, a part that is not a
	 mesh, a model drawn for the first time, more steps than an object's room - goes the old way in its turn, from
	 the render info as it stands, and the next objects' plans already counted with what it leaves there.  Every
	 mesh ends the walk as it did; the lists get the same entries in the same order.  A walk with override flags or
	 passes, a custom pass, a mirror, the sun's lean casters or the renderer's debugger is not planned.  "16:0" in
	 a replay profile walks the old way. */
Bool TheParallelWalk = TRUE;
UnsignedInt TheWalkPlanned = 0;		// objects planned, and the objects walked, while a profile counts
UnsignedInt TheWalkObjects = 0;

namespace
{
	enum { WALK_OLD = 0, WALK_PLANNED = 1 };
	enum { WALK_STEPS_AN_OBJECT = 48, WALK_LEAST_OBJECTS = 64 };
	struct WalkObject
	{
		RenderObjClass *Robj;
		LightEnvironmentClass *Lighting;	///< its held slot, made in planWalkLighting
		void *LightKey;							///< (2026-11-25) the slot's room for its instanced light key
		unsigned DrawEffect;
		float Parameters[ 4 ];				///< its look's, when it has one (SetsEffect)
		float InParameters[ 4 ];			///< the render info's as the walk reaches it
		float Emissive;							///< heat vision's (SetsEmissive)
		float InEmissive;
		Int Steps;
		unsigned char Kind;
		unsigned char SetsEffect;
		unsigned char SetsEmissive;
		unsigned char SeeThrough;			///< (G308) an occludee the picture's end draws: here it only marks the stencil
		unsigned char Number;					///< (G308) an occludee's player
		unsigned char Drawer;					///< (G308) it may leave its pieces for the drawer (TheMeshDrawer): with these lights
		unsigned char LightKinds;
		unsigned char Fogged;					///< (G423) half in the fog: the fog's pass goes over it
		unsigned char Heat;						///< (G454) MeshDrawerClass::HeatKind: the glow of what a detector sees over it, or in its place
		unsigned short HeatNumber;
		UnsignedInt Light;
		float Opacity;								///< (G317) a see-through object's
	};
}
static std::vector<WalkObject> s_walkObjects;
/* (G363) The steps' room, a piece for so many objects each: with a whole map in view it is 20 MB, which one array cleared, and copied over,
	 whenever the view grew.  A step is written before it is read. */
enum { WALK_ROOM_OBJECTS = 64 };
static std::vector<WalkStep *> s_walkStepRooms;
static inline WalkStep *walkStepsOf( size_t index )
{
	return s_walkStepRooms[ index / WALK_ROOM_OBJECTS ] + (index % WALK_ROOM_OBJECTS) * WALK_STEPS_AN_OBJECT;
}
static void makeWalkStepRoom( Int objects )
{
	while (s_walkStepRooms.size() * WALK_ROOM_OBJECTS < (size_t)objects)
		s_walkStepRooms.push_back( (WalkStep *)malloc( sizeof( WalkStep ) * WALK_ROOM_OBJECTS * WALK_STEPS_AN_OBJECT ) );
}
static size_t s_walkCount = 0;
static size_t s_walkCursor = 0;
static Bool s_walkPlanned = FALSE;
static RTS3DScene *s_walkScene = NULL;
static const RenderInfoClass *s_walkInfo = NULL;
/// (G267) what the jobs need of the render info but its camera, taken when the plan is begun: the main thread may be drawing with it
struct WalkInfo
{
	float AlphaOverride;
	float MaterialPassAlphaOverride;
	float Parameters[ 4 ];			///< a look's numbers and heat vision's emissive, as the walk finds them
	float Emissive;
};
static WalkInfo s_walkGiven;
/* (G308) How many of the walk's objects come first of all: those that may stand behind a building, and with them those that neither
	 hide nor are hidden; the rest are the buildings.  -1: the walk is not in this order, and nothing of it goes to the drawer. */
static Int s_walkStretched = 0;			///< the objects the stretches are cut from
static Int s_walkOccludees = -1;
static Int s_walkBeforeBuildings = -1;
/* (G317) Behind the walk's objects come the see-through ones, which flushTranslucentObjects draws at the picture's end, the last of them
	 first: a texture category draws its last task first, and so does the drawer with these.  Late in a big match with many hidden units they
	 were a tenth of the main thread's picture: walked one after the other, and those that may stand behind a building a flush of their own
	 each, twice, to write their number into the stencil. */
static Int s_walkMain = 0;							///< the walk's own objects
static std::vector<RenderObjClass *> s_walkSeeThrough;
struct SeeThroughPlan
{
	Bool taken;
	UnsignedInt picture;
	const RenderInfoClass *info;
};
static SeeThroughPlan s_seeThroughPlan = { FALSE, 0, NULL };
UnsignedInt TheSeeThroughPlanned = 0;		///< for a test run's log
static_assert( MAX_PLAYER_COUNT <= MeshDrawerClass::NUMBERS, "a player's number in the drawer's keys" );

static LightEnvironmentClass *s_ghostLighting = NULL;		///< (G422) m_foggedLightEnv for this picture's walk, with its key; NULL: no room for it

/// for a test run's log: the objects that go the old way, and why
enum { LEFT_NO_DRAWABLE = 0, LEFT_LOOK, LEFT_PASSES, LEFT_FOG, LEFT_TINT, LEFT_NO_ROOM, LEFT_KIND, LEFT_MESHES, LEFT_STEPS, LEFT_REASONS };
std::atomic<UnsignedInt> TheWalkLeft[ LEFT_REASONS ];

/** renderOneObject up to robj->Render, for an object of the walk: FALSE in Kind is the old way.  What it leaves in the
	* render info for the next objects (a look's numbers, heat vision's emissive) is noted whichever way it goes. */
void RTS3DScene::planWalkLighting( Int index, void * )
{
	RTS3DScene *scene = s_walkScene;
	const RenderInfoClass &rinfo = *s_walkInfo;
	WalkObject &plan = s_walkObjects[ index ];
	RenderObjClass *robj = plan.Robj;
	plan.Kind = WALK_OLD;
	plan.SetsEffect = 0;
	plan.SetsEmissive = 0;
	plan.SeeThrough = 0;
	plan.Fogged = 0;
	plan.Heat = MeshDrawerClass::HEAT_NONE;
	plan.Number = 0;
	plan.Drawer = 0;
	plan.Steps = 0;
	plan.DrawEffect = DRAW_EFFECT_NONE;
	const Bool later = index >= s_walkMain;		// (G317)

	// a decal, a ghost (fogged), a render object of no drawable and a hidden drawable leave the render info as it was
	if (robj->Class_ID() == RenderObjClass::CLASSID_IMAGE3D)
	{
		++TheWalkLeft[ LEFT_NO_DRAWABLE ];
		return;
	}
	DrawableInfo *drawInfo = (DrawableInfo *)robj->Get_User_Data();
	Drawable *draw = drawInfo ? drawInfo->m_drawable : NULL;
	if (isGhost( drawInfo ) && s_ghostLighting != NULL && !later && robj->Get_Container() == NULL
			&& (robj->Class_ID() == RenderObjClass::CLASSID_HLOD || robj->Class_ID() == RenderObjClass::CLASSID_MESH))
	{	// (G422) as renderOneObject draws it: the fog's own light and nothing else
		plan.Lighting = s_ghostLighting;
		plan.Kind = WALK_PLANNED;
		return;
	}
	if (draw == NULL || draw->isDrawableEffectivelyHidden())
	{
		++TheWalkLeft[ LEFT_NO_DRAWABLE ];
		return;
	}
	plan.SeeThrough = (drawInfo->m_flags & DrawableInfo::ERF_IS_TRANSLUCENT) != 0 ? 1 : 0;		// (G308)
	plan.Number = (unsigned char)draw->getObjectForDraw().playerIndex;

	ObjectShroudStatus ss = OBJECTSHROUD_INVALID;
	if (draw->getObjectForDraw().hasObject) {
		ss = draw->getShroudForDraw();
		if (ss == OBJECTSHROUD_CLEAR) {
			draw->setShroudClearFrame(TheGameLogic->getFrame());
		}	else if (ss >= OBJECTSHROUD_FOGGED && draw->getShroudClearFrame()!=0) {
			UnsignedInt limit = 2*LOGICFRAMES_PER_SECOND;
			if (draw->isObjectDeadForDraw()) {
				limit += 3*LOGICFRAMES_PER_SECOND;
			}
			if (TheGameLogic->getFrame() < limit + draw->getShroudClearFrame()) {
				ss = OBJECTSHROUD_PARTIAL_CLEAR;
			}
		}
	}
	else
	{
		ss = draw->getShroudForDraw() >= OBJECTSHROUD_FOGGED ? OBJECTSHROUD_SHROUDED : OBJECTSHROUD_CLEAR;
	}

	float parameters[ 4 ];
	const unsigned effect = chooseDrawEffect( draw, theTranslucentPass || later, parameters );
	plan.DrawEffect = effect;
	if (later)
	{
		plan.Opacity = draw->getEffectiveOpacity();
		if (effect != DRAW_EFFECT_NONE)
		{
			++TheWalkLeft[ LEFT_LOOK ];
			return;
		}
	}
	if (effect != DRAW_EFFECT_NONE)
	{
		plan.SetsEffect = 1;
		memcpy( plan.Parameters, parameters, sizeof( parameters ) );
	}
	if (draw->getSecondMaterialPassOpacity() != 0 && effect != DRAW_EFFECT_CLOAK && effect != DRAW_EFFECT_REVEALED)
	{
		plan.SetsEmissive = 1;
		plan.Emissive = draw->getSecondMaterialPassOpacity();
		const int glow = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_GLOWS) == 0 ? TheMeshDrawer.Heat( plan.Emissive ) : -1;		// (G454)
		if (glow < 0)
		{
			++TheWalkLeft[ LEFT_PASSES ];
			return;		// its passes: the old way
		}
		plan.HeatNumber = (unsigned short)glow;
		plan.Heat = glowsAlone( draw ) ? MeshDrawerClass::HEAT_ONLY : MeshDrawerClass::HEAT_OVER;
	}
#if defined(_DEBUG) || defined(_INTERNAL)
	if (!TheGlobalData->m_shroudOn)
		ss = OBJECTSHROUD_CLEAR;
#endif
	if (ss > OBJECTSHROUD_CLEAR)
	{
		if (later || plan.SeeThrough || plan.Heat != MeshDrawerClass::HEAT_NONE || !TheMeshDrawer.Has_Fog() || (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_FOGGED) != 0)
		{
			++TheWalkLeft[ LEFT_FOG ];
			return;		// the shroud's pass: the old way
		}
		plan.Fogged = 1;		// (G423)
	}
	const Vector3 *tintColor = NULL;
	const Vector3 *selectionColor = NULL;
	if ( effect != DRAW_EFFECT_OUTAGE && effect != DRAW_EFFECT_EMP )
		tintColor = draw->getTintColor();
	selectionColor = draw->getSelectionColor();	// (no full mirror: the planned walk's condition)
	/* (G420) The tint is nothing but this object's lighting.  Sixty buildings without power, with the whole map in view, were 800 draws
		 of the main thread's own. */
	const Bool tinted = tintColor != NULL || selectionColor != NULL;
	if (tinted)
	{
		Bool directional = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_TINTED) == 0;
		for (Int globalLightIndex = 0; directional && globalLightIndex < scene->m_numGlobalLights; globalLightIndex++)
			directional = scene->m_globalLight[globalLightIndex]->Get_Type() == LightClass::DIRECTIONAL
				&& scene->m_infantryLight[globalLightIndex]->Get_Type() == LightClass::DIRECTIONAL;
		if (!directional)
		{
			++TheWalkLeft[ LEFT_TINT ];
			return;		// the tinted lights: the old way
		}
	}
	if (plan.Lighting == NULL)
	{
		++TheWalkLeft[ LEFT_NO_ROOM ];
		return;		// no held lighting left
	}
	const Int classID = robj->Class_ID();
	if ((classID != RenderObjClass::CLASSID_HLOD && classID != RenderObjClass::CLASSID_MESH) || robj->Get_Container() != NULL)
	{
		++TheWalkLeft[ LEFT_KIND ];
		return;
	}

	LightClass **sceneLights = draw->isKindOf(KINDOF_INFANTRY) ? scene->m_infantryLight : scene->m_globalLight;
	LightEnvironmentClass &lightEnv = *new (plan.Lighting) LightEnvironmentClass();		// as holdLighting makes it
	const SphereClass sph = robj->Get_Bounding_Sphere();
	lightEnv.Reset(sph.Center, scene->Get_Ambient_Light());
	if (tinted)
	{	// as renderOneObject does it
		Vector3 sumTint, temp;
		sumTint.Set(0,0,0);
		if (tintColor)
			Vector3::Add(sumTint, *tintColor, &sumTint);
		if (selectionColor)
			Vector3::Add(sumTint, *selectionColor, &sumTint);
		for (Int globalLightIndex = 0; globalLightIndex < scene->m_numGlobalLights; globalLightIndex++)
			lightEnv.Add_Tinted_Light(*sceneLights[globalLightIndex], sumTint);
		temp = lightEnv.Get_Equivalent_Ambient();
		Vector3::Add(sumTint, temp, &temp );
		lightEnv.Set_Output_Ambient( temp );
	}
	else
	for (Int globalLightIndex = 0; globalLightIndex < scene->m_numGlobalLights; globalLightIndex++)
		lightEnv.Add_Light(*sceneLights[globalLightIndex]);

	RefRenderObjListIterator it2(&scene->LightList);
	for (it2.First(); !it2.Is_Done(); it2.Next())
	{
		LightClass *pLight = (LightClass*)it2.Peek_Obj();
		SphereClass lSph = pLight->Get_Bounding_Sphere();
		Bool cull = (pLight->Get_Type() == LightClass::POINT && !Spheres_Intersect(sph, lSph));
		if (!cull) {
			lightEnv.Add_Light(*pLight);
		}
	}
	if( draw->getReceivesDynamicLights() && !Direct3D11_Lights_Per_Pixel() )
	{
		RefRenderObjListIterator dynaLightIt(&scene->m_dynamicLightList);
		for (dynaLightIt.First(); !dynaLightIt.Is_Done(); dynaLightIt.Next())
		{
			W3DDynamicLight* pDyna = (W3DDynamicLight*)dynaLightIt.Peek_Obj();
			if (!pDyna->isEnabled()) {
				continue;
			}
			SphereClass lSph = pDyna->Get_Bounding_Sphere();
			if (pDyna->Get_Type() == LightClass::POINT && !Spheres_Intersect(sph, lSph)) {
				continue;
			}
			lightEnv.Add_Light(*(LightClass*)dynaLightIt.Peek_Obj());
		}
	}
	lightEnv.Pre_Render_Update(rinfo.Camera.Get_Transform());
	// (2026-11-25) its instanced light key, once, here on the helpers, for every mesh that points at it
	unsigned long long keyHash = 0;
	if (plan.LightKey != NULL && DX8_Make_Instanced_Light_Key( lightEnv, plan.LightKey, keyHash ))
		lightEnv.Set_Instanced_Key( plan.LightKey, keyHash );
	plan.Kind = WALK_PLANNED;
}

static Bool s_keptCompared = FALSE;			///< (G415) a test run's: every kept plan beside a new one

/** robj->Render for a planned object, from the lighting and looks its turn gives it. */
void RTS3DScene::planWalkMeshes( Int index, void * )
{
	WalkObject &plan = s_walkObjects[ index ];
	if (plan.Kind != WALK_PLANNED)
		return;
	const RenderInfoClass &rinfo = *s_walkInfo;
	WalkMeshParams params;
	params.Lighting = plan.Lighting;
	params.Frustum = &rinfo.Camera.Get_Frustum();
	params.AlphaOverride = s_walkGiven.AlphaOverride;
	params.MaterialPassAlphaOverride = s_walkGiven.MaterialPassAlphaOverride;
	params.MaterialPassEmissiveOverride = plan.InEmissive;
	params.DrawEffect = plan.DrawEffect;
	memcpy( params.DrawEffectParameters, plan.SetsEffect ? plan.Parameters : plan.InParameters, sizeof( params.DrawEffectParameters ) );
	HLodClass *const model = plan.Robj->Class_ID() == RenderObjClass::CLASSID_HLOD ? (HLodClass *)plan.Robj : NULL;
	params.Whole = model != NULL && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_KEPT) == 0
		&& CollisionMath::Overlap_Test( *params.Frustum, model->Get_Bounding_Sphere() ) == CollisionMath::INSIDE;		// (G415) what sticks out of its sphere may be drawn for nothing
	Bool keeps = FALSE;
	DrawerKept *kept = NULL;
	DrawerSeat seat;
	params.Drawer = NULL;
	if (plan.Drawer)		// (G308)
	{
		// (G317) or see-through: in the units' turn only its number in the stencil, and at the picture's end the object itself
		const Bool later = index >= s_walkMain;
		const Bool marks = !later && plan.SeeThrough && index < s_walkOccludees;
		const Int list = later ? MeshDrawerClass::WALK_SEE_THROUGH : marks ? MeshDrawerClass::WALK_MARKS : index < s_walkOccludees ? MeshDrawerClass::WALK_UNITS
			: index < s_walkBeforeBuildings ? MeshDrawerClass::WALK_OTHERS : MeshDrawerClass::WALK_BUILDINGS;
		/* (G415) A plain object that is all in the view: as it was in the last picture, when nothing of it has changed.  Its meshes are not
			 told of it, and neither is what they were given for a picture before. */
		if (params.Whole && !later && !marks && plan.DrawEffect == DRAW_EFFECT_NONE && params.AlphaOverride == 1.0f && TheMeshDrawer.Keeps()
				&& plan.Heat == MeshDrawerClass::HEAT_NONE && model->Is_Not_Hidden_At_All())
		{
			const Int number = index < s_walkOccludees ? plan.Number : 0;
			model->Pose_For_Render();		// where the poses were not made ahead: otherwise it finds itself posed
			if (!s_keptCompared && TheMeshDrawer.Take_Kept( index, model, list, number, plan.Light, plan.LightKinds, plan.Lighting, plan.Fogged != 0 ))
			{
				plan.Steps = 0;
				return;
			}
			if (s_keptCompared)
				kept = TheMeshDrawer.Stand_Kept( model, list, number, plan.Light, plan.LightKinds, plan.Fogged != 0 );
			keeps = TRUE;
		}
		TheMeshDrawer.Seat( index, list, index < s_walkOccludees ? plan.Number : 0, plan.Light, plan.LightKinds, seat, later ? plan.Opacity : -1.0f,
			later || marks, plan.Fogged != 0 );
		if (!marks)		// (G454)
		{
			seat.Heat = plan.Heat;
			seat.HeatNumber = plan.HeatNumber;
			seat.HeatShare = plan.Emissive;
		}
		if (later)
			params.AlphaOverride = plan.Opacity;
		params.Drawer = &seat;
	}
	else if (index >= s_walkMain || plan.Fogged || plan.Heat != MeshDrawerClass::HEAT_NONE)
	{
		plan.Kind = WALK_OLD;
		return;
	}
	WalkStep *steps = walkStepsOf( (size_t)index );
	int count = 0;
	bool planned;
	if (model != NULL)
		planned = model->Plan_Walk_Render( params, steps, count, WALK_STEPS_AN_OBJECT );
	else
		planned = ((MeshClass *)plan.Robj)->Plan_Walk_Render( params, steps, count, WALK_STEPS_AN_OBJECT );
	plan.Steps = count;
	if (count != 0 && planned)
		TheWalkLeft[ LEFT_STEPS ] += (UnsignedInt)count;
	if (!planned)
	{
		plan.Kind = WALK_OLD;
		++TheWalkLeft[ LEFT_MESHES ];
	}
	if (keeps)		// (G415) from the second picture on in which it is the same: what changes all the time is not kept
	{
		const Bool alike = model->Is_Planned_Alike();
		if ((kept == NULL || !TheMeshDrawer.Compare_Kept( kept, model, seat, planned && count == 0 )) && alike && planned && count == 0)
			TheMeshDrawer.Keep( model, seat );
	}
	if (plan.Drawer)
		TheMeshDrawer.Count( index, seat, planned );
}

/// (G370) what planWalkLighting reads and writes, asked of memory in three steps: the object and the lighting's room; what the object
/// says of its drawable; the drawable
static inline void fetchForLight( Int object, Int step )
{
	const WalkObject &plan = s_walkObjects[ object ];
	const char *const robj = (const char *)plan.Robj;
	if (step == 0)
	{
		WW3D_FETCH_AHEAD( robj );
		WW3D_FETCH_AHEAD( robj + 128 );
		WW3D_FETCH_AHEAD( robj + 192 );
		if (plan.Lighting != NULL)
			for (size_t line = 0; line < sizeof( LightEnvironmentClass ); line += 64)
				WW3D_FETCH_AHEAD_TO_WRITE( (const char *)plan.Lighting + line );
		return;
	}
	const DrawableInfo *const info = (const DrawableInfo *)plan.Robj->Get_User_Data();
	if (info == NULL)
		return;
	if (step == 1)
	{
		WW3D_FETCH_AHEAD( info );
		return;
	}
	const Drawable *const draw = info->m_drawable;
	if (draw != NULL)
	{
		const char *const given = (const char *)&draw->getObjectForDraw();		// what the draw is given of a drawable lies together
		WW3D_FETCH_AHEAD( draw );
		WW3D_FETCH_AHEAD( given - 16 );
		WW3D_FETCH_AHEAD( given + 48 );
		WW3D_FETCH_AHEAD( given + 112 );
	}
}

/// (G370) planWalkLighting for some neighbours, the next ones asked of memory meanwhile: an object took .6 us of a core, nearly all of
/// it spent waiting for these lines one after the other
enum { LIGHTS_A_STRETCH = 32 };
static Int s_walkLit = 0;		///< how many objects
static void lightWalkStretch( Int index, void *job )
{
	const Int first = index * LIGHTS_A_STRETCH, end = min( first + (Int)LIGHTS_A_STRETCH, s_walkLit );
	const Bool ahead = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_AHEAD) == 0;
	if (ahead)
		for (Int step = 0; step < 3; ++step)
			for (Int object = first; object < min( end, first + 9 - 3 * step ); ++object)
				fetchForLight( object, step );
	for (Int object = first; object < end; ++object)
	{
		if (ahead)
			for (Int step = 0; step < 3; ++step)
				if (object + 9 - 3 * step < end)
					fetchForLight( object + 9 - 3 * step, step );
		((void (*)( Int, void * ))job)( object, NULL );
	}
}

/// (G368) what planning an object will read, asked of memory: a model in four steps
static inline void fetchForPlan( Int object, Int step )
{
	const RenderObjClass *robj = s_walkObjects[ object ].Robj;
	if (step == 0)
		static_cast<const HLodClass *>( robj )->Fetch_For_Plan( 0 );		// a mesh by itself: some of its lines too
	else if (s_walkObjects[ object ].Kind == WALK_PLANNED && robj->Class_ID() == RenderObjClass::CLASSID_HLOD)
	{
		const HLodClass *const model = static_cast<const HLodClass *>( robj );
		if (model->Peek_Kept_Plan() != NULL && TheMeshDrawer.Keeps())		// (G415) those lines instead: nearly every one of them stands
			model->Fetch_Kept_Plan( step );
		else
			model->Fetch_For_Plan( step );
	}
}

/// (G308) the same for some neighbours, whose pieces for the drawer are counted together
void RTS3DScene::planWalkStretch( Int index, void * )
{
	TheMeshDrawer.Open_Stretch( index );
	const Int end = min( (index + 1) * (Int)MeshDrawerClass::OBJECTS_A_STRETCH, s_walkStretched );
	/* (G368) With a whole map in view the plan visits 90,000 meshes a picture, some 30 MB that no core has at hand, and nearly all of its time
		 was waiting for their lines one after the other.  They are asked for while the objects before them are planned: 8, 6, 4 and 2 objects
		 ahead (HLodClass::Fetch_For_Plan), and an object's later parts while its first are planned. */
	const Bool ahead = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_AHEAD) == 0;
	const Int first = index * MeshDrawerClass::OBJECTS_A_STRETCH;
	if (ahead)
		for (Int step = 0; step < 4; ++step)
			for (Int object = first; object < min( end, first + 8 - 2 * step ); ++object)
				fetchForPlan( object, step );
	for (Int object = first; object < end; ++object)
	{
		if (ahead)
			for (Int step = 0; step < 4; ++step)
				if (object + 8 - 2 * step < end)
					fetchForPlan( object + 8 - 2 * step, step );
		if (!s_walkObjects[ object ].Drawer || s_walkObjects[ object ].Kind != WALK_PLANNED)
		{
			DrawerSeat seat;
			TheMeshDrawer.Seat( object, 0, 0, 0, 0, seat );
			TheMeshDrawer.Count( object, seat, FALSE );
		}
		planWalkMeshes( object, NULL );
	}
}

static void takeWalkInfo( const RenderInfoClass &rinfo, WalkInfo &given )
{
	memset( &given, 0, sizeof( given ) );
	given.AlphaOverride = rinfo.alphaOverride;
	given.MaterialPassAlphaOverride = rinfo.materialPassAlphaOverride;
	memcpy( given.Parameters, rinfo.drawEffectParameters, sizeof( given.Parameters ) );
	given.Emissive = rinfo.materialPassEmissiveOverride;
}

/** What planning the walk's objects needs of this thread before the jobs may begin; FALSE: this walk goes the old way. */
Bool RTS3DScene::prepareWalk( RenderInfoClass &rinfo, RenderObjClass *const *order, Int count )
{
#ifdef DEBUG_LOGGING
	{	// (G415) "900042:1" in a test: every kept plan is held against a new one, and what differs is written down
		static Bool s_asked = FALSE;
		if (!s_asked)
		{
			s_asked = TRUE;
			extern Bool GameLogic_autoTestCode( Int code, std::vector<UnsignedInt> *values );
			std::vector<UnsignedInt> values;
			s_keptCompared = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900042, &values ) && !values.empty() && values.back() != 0;
		}
		char said[ 512 ];
		while (s_keptCompared && MeshDrawerClass::Take_Said( said, sizeof( said ) ))
			DEBUG_LOG(( "KEPT PLAN DIFFERS frame %u: %s\n", TheGameLogic->getFrame(), said ));
	}
#endif
	s_walkPlanned = FALSE;
	s_walkCount = 0;
	s_walkCursor = 0;
	if (!TheParallelWalk || count < WALK_LEAST_OBJECTS || m_customPassMode != SCENE_PASS_DEFAULT
			|| ShaderClass::Is_Backface_Culling_Inverted() || Get_Extra_Pass_Polygon_Mode() != EXTRA_PASS_DISABLE
			|| (TheWaterRenderObj && TheWaterRenderObj->isModernFullMirror())
			|| rinfo.Current_Override_Flags() != 0 || rinfo.Additional_Pass_Count() != 0
			|| rinfo.light_environment != NULL || rinfo.drawEffect != DRAW_EFFECT_NONE
			|| MeshClass::Shadow_Lean_Casters || DX8RendererDebugger::Is_Enabled() || !TheHeldLightings)
		return FALSE;

	s_walkMain = count;
	s_walkSeeThrough.clear();
	s_seeThroughPlan.taken = FALSE;
	if (s_walkOccludees >= 0 && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_FADED) == 0)		// (G317)
		for (Int index = m_translucentObjectsCount - 1; index >= 0; --index)
			s_walkSeeThrough.push_back( m_translucentObjectsBuffer[ index ] );
	const Int all = count + (Int)s_walkSeeThrough.size();
	{	// (G422)
		void *key = NULL;
		s_ghostLighting = holdLightingSlot( &key );
		if (s_ghostLighting != NULL)
		{
			new (s_ghostLighting) LightEnvironmentClass( m_foggedLightEnv );
			unsigned long long hash = 0;
			if (key != NULL && DX8_Make_Instanced_Light_Key( *s_ghostLighting, key, hash ))
				s_ghostLighting->Set_Instanced_Key( key, hash );
		}
	}
	if (s_walkObjects.size() < (size_t)all)
		s_walkObjects.resize( all );
	makeWalkStepRoom( all );
	for (Int index = 0; index < all; ++index)
	{
		WalkObject &plan = s_walkObjects[ index ];
		plan.Robj = index < count ? order[ index ] : s_walkSeeThrough[ index - count ];
		plan.Lighting = holdLightingSlot( &plan.LightKey );
	}

	// what the jobs read and would otherwise bring up to date themselves: the camera's frustum, the lights' bounds
	(void)rinfo.Camera.Get_Frustum();
	{
		RefRenderObjListIterator it(&LightList);
		for (it.First(); !it.Is_Done(); it.Next())
			(void)((LightClass *)it.Peek_Obj())->Get_Bounding_Sphere();
		RefRenderObjListIterator dynaIt(&m_dynamicLightList);
		for (dynaIt.First(); !dynaIt.Is_Done(); dynaIt.Next())
			(void)((LightClass *)dynaIt.Peek_Obj())->Get_Bounding_Sphere();
	}

	s_walkScene = this;
	s_walkInfo = &rinfo;
	takeWalkInfo( rinfo, s_walkGiven );
	TheMeshDrawer.Set_Fog( TheTerrainRenderObject != NULL && TheTerrainRenderObject->getShroud() != NULL ? m_shroudMaterialPass : NULL );		// (G423)
	TheMeshDrawer.Set_Heat( m_heatVisionMaterialPass, m_heatVisionOnlyPass );		// (G454)
	// (G308) not for a walk in another order, nor where each player's units are a flush of their own
	if (s_walkOccludees < 0 || (TheDrawingAsBefore & DRAWING_AS_BEFORE_NUMBERED) != 0 || !TheMeshDrawer.Begin( all ))
	{
		TheMeshDrawer.Settle( FALSE );
		s_walkSeeThrough.clear();			// (G317) without the drawer they are drawn as they come
	}
	return TRUE;
}

/// each object's lighting, and what else the plan asks of its drawable
void RTS3DScene::lightWalk( Int all )
{
	s_walkLit = all;
	JobSystem::parallel_for( (all + LIGHTS_A_STRETCH - 1) / LIGHTS_A_STRETCH, 1, lightWalkStretch, (void *)planWalkLighting );
}

/// (G415) what the next objects' lighting was written to by other cores, asked of memory in time: this loop is one thread's
static inline void fetchForCarrying( Int index, Int all )
{
	enum { CARRY_FAR = 16, CARRY_NEAR = 8 };
	if (index + CARRY_FAR < all)
	{
		const char *const plan = (const char *)&s_walkObjects[ index + CARRY_FAR ];
		WW3D_FETCH_AHEAD_TO_WRITE( plan );
		WW3D_FETCH_AHEAD_TO_WRITE( plan + 64 );
	}
	if (index + CARRY_NEAR < all)
	{
		const WalkObject &next = s_walkObjects[ index + CARRY_NEAR ];
		if (next.Lighting != NULL)
			WW3D_FETCH_AHEAD( next.Lighting->Peek_Instanced_Key_Line() );
		if (next.LightKey != NULL)
		{
			WW3D_FETCH_AHEAD( next.LightKey );
			WW3D_FETCH_AHEAD( (const char *)next.LightKey + 64 );
		}
	}
}

/** The plans of the objects prepareWalk took down, on the helpers of the thread it runs on.  lit: (G371) lightWalk has been. */
void RTS3DScene::workWalkOut( Int count, Bool lightsDone )
{
	enum { WALK_OBJECTS_A_CLAIM = 8 };
	const Int all = count + (Int)s_walkSeeThrough.size();		// (G317)
	const std::chrono::steady_clock::time_point begun = std::chrono::steady_clock::now();
	if (!lightsDone)
		lightWalk( all );
	const std::chrono::steady_clock::time_point lit = std::chrono::steady_clock::now();

	// what the render info carries from object to object, in the walk's order
	float parameters[ 4 ];
	memcpy( parameters, s_walkGiven.Parameters, sizeof( parameters ) );
	float emissive = s_walkGiven.Emissive;
	for (Int index = 0; index < count; ++index)
	{
		fetchForCarrying( index, all );
		WalkObject &plan = s_walkObjects[ index ];
		memcpy( plan.InParameters, parameters, sizeof( parameters ) );
		plan.InEmissive = emissive;
		if (plan.SetsEffect)
			memcpy( parameters, plan.Parameters, sizeof( parameters ) );
		if (plan.SetsEmissive)
			emissive = plan.Emissive;
		// (G317) a see-through unit's marks as well, if it has no look of its own
		if (TheMeshDrawer.Is_Begun() && plan.Kind == WALK_PLANNED && !(plan.SeeThrough && index < s_walkOccludees
				&& (plan.SetsEffect || (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_FADED) != 0)))		// (G308)
		{
			unsigned light = 0, kinds = 0;
			plan.Drawer = TheMeshDrawer.Light( *plan.Lighting, light, kinds );
			plan.Light = light;
			plan.LightKinds = (unsigned char)kinds;
		}
	}
	for (Int index = count; index < all; ++index)		// (G317) nothing of theirs is carried on: they have no looks, or go the old way
	{
		fetchForCarrying( index, all );
		WalkObject &plan = s_walkObjects[ index ];
		if (plan.Kind == WALK_PLANNED)
		{
			unsigned light = 0, kinds = 0;
			plan.Drawer = TheMeshDrawer.Light( *plan.Lighting, light, kinds );
			plan.Light = light;
			plan.LightKinds = (unsigned char)kinds;
		}
	}

	if (TheMeshDrawer.Is_Begun())
	{
		const std::chrono::steady_clock::time_point carried = std::chrono::steady_clock::now();
		s_walkStretched = all;
		JobSystem::parallel_for( MeshDrawerClass::Stretches( all ), 1, planWalkStretch, NULL );
		TheMeshDrawer.Counted.PlanMS[ 0 ] += std::chrono::duration< double, std::milli >( lit - begun ).count();
		TheMeshDrawer.Counted.PlanMS[ 1 ] += std::chrono::duration< double, std::milli >( carried - lit ).count();
		TheMeshDrawer.Counted.PlanMS[ 2 ] += std::chrono::duration< double, std::milli >( std::chrono::steady_clock::now() - carried ).count();
		TheMeshDrawer.Lay_Out();
	}
	else
		JobSystem::parallel_for( count, WALK_OBJECTS_A_CLAIM, planWalkMeshes, NULL );
}

/* (G267) The walk of the scene's own objects - what may stand behind a building, what neither hides nor is hidden, the buildings -
	 planned beside the picture: once the models are posed nothing the plans read changes any more, and the main thread draws the
	 decals under them meanwhile instead of planning them with its helpers when it comes to them. */
struct BegunWalk
{
	Bool begun = FALSE;
	Bool lightsApart = FALSE;		///< (G371) their lighting is a task of the third hand
	UnsignedInt task = 0;
	UnsignedInt sorted = 0;				///< (G409) its see-through pieces' nodes, behind it: sortedTask
	Bool sorts = FALSE;
	UnsignedInt picture = 0;
	RTS3DScene *scene = NULL;
	const RenderInfoClass *info = NULL;
	std::vector< RenderObjClass * > order;
};
static BegunWalk s_begunWalk;
UnsignedInt TheWalksBegun = 0, TheWalksTaken = 0;			///< for a test run's log

static void begunWalkTask( void *context )
{
	((RTS3DScene *)context)->workWalkOut( (Int)s_begunWalk.order.size(), s_begunWalk.lightsApart );
}

/// (G371) see beginWalkPlan
static void begunLightsTask( void *context )
{
	((RTS3DScene *)context)->lightWalk( (Int)(s_begunWalk.order.size() + s_walkSeeThrough.size()) );
}

/// (G409) the models' see-through pieces the walk's plan has noted, made into the sorting pool's nodes: they are drawn with the smoke, last of all
static void sortedTask( void * )
{
	TheMeshDrawer.Stand_Sorted();
}

/// begun behind everything else the third hand has to do for this picture.  (G412) aside: or right behind the walk's plan on the second one,
/// for a sorting pool that is put together there; TRUE: it is
static Bool beginSorted( Bool aside )
{
	if (!s_begunWalk.begun || !s_begunWalk.sorts || s_begunWalk.sorted != 0)
		return FALSE;
	s_begunWalk.sorted = aside ? SideJobs::start( sortedTask, NULL, SideJobs::SECOND_HAND, "sorted" )
		: SideJobs::start( sortedTask, NULL, SideJobs::THIRD_HAND, "sorted", s_begunWalk.task );
	return aside;
}

static void waitForSorted( void )
{
	if (s_begunWalk.sorted != 0)
		SideJobs::waitFor( s_begunWalk.sorted );
	s_begunWalk.sorted = 0;
}
static void sortedAreThere( void ) { }

static void dropBegunWalk( void )
{
	if (!s_begunWalk.begun)
		return;
	SideJobs::waitFor( s_begunWalk.task );
	s_begunWalk.begun = FALSE;
	// (G308) TheMeshDrawer's room stays open for the plan that is taken: planWalk settles it either way
}

/* (G428) The picture and the view whose walk's plan was taken: what it has of the meshes with a sort level is drawn when their levels come,
	 once. */
static UnsignedInt s_levelsPicture = ~0u;
static const RenderInfoClass *s_levelsInfo = NULL;

/// (G317) the plan was taken: is there one for the see-through objects
static void noteSeeThroughPlan( const RenderInfoClass &rinfo )
{
	s_levelsPicture = WW3D::Get_Frame_Count();
	s_levelsInfo = &rinfo;
	s_seeThroughPlan.taken = !s_walkSeeThrough.empty() && TheMeshDrawer.Is_Taken();
	s_seeThroughPlan.picture = WW3D::Get_Frame_Count();
	s_seeThroughPlan.info = &rinfo;
}

/// (G428) the lists of the meshes with a sort level, and behind each level what the mesh drawer has of it
static void flushSortLevels(RenderInfoClass & rinfo)
{
	const Bool drawers = TheMeshDrawer.Is_Taken() && s_levelsInfo == &rinfo && s_levelsPicture == WW3D::Get_Frame_Count();
	s_levelsInfo = NULL;
	DefaultStaticSortListClass::LevelDone = drawers ? MeshDrawerClass::Draw_Level : NULL;
	WW3D::Render_And_Clear_Static_Sort_Lists(rinfo);
	DefaultStaticSortListClass::LevelDone = NULL;
}

/// (G377) what setMeanwhile gave the main thread to do while it waits for one of the hands
void RTS3DScene::doMeanwhile( void )
{
	if (m_meanwhile == NULL)
		return;
	void (*const what)( void * ) = m_meanwhile;
	m_meanwhile = NULL;
	what( m_meanwhileWith );
	SCENE_STEP( "scene: laid meanwhile" );
}

/** Plan the walk's objects, given in the order the walk takes them; walkOne then takes the plans in that order. */
void RTS3DScene::planWalk( RenderInfoClass &rinfo, RenderObjClass *const *order, Int count, Int occludees, Int beforeBuildings )
{
	SCENE_STEP( "scene: up to the plan" );
	if (s_begunWalk.begun)
	{
		doMeanwhile();		// (G377)
		dropBegunWalk();
		SCENE_STEP( "scene: the plan there" );
		WalkInfo now;
		takeWalkInfo( rinfo, now );
		if (s_begunWalk.picture == WW3D::Get_Frame_Count() && s_begunWalk.scene == this && s_begunWalk.info == &rinfo
				&& (Int)s_begunWalk.order.size() == count && memcmp( &s_begunWalk.order[ 0 ], order, count * sizeof( order[ 0 ] ) ) == 0
				&& memcmp( &now, &s_walkGiven, sizeof( now ) ) == 0 && s_walkOccludees == occludees && s_walkBeforeBuildings == beforeBuildings
				&& rinfo.Current_Override_Flags() == 0 && rinfo.Additional_Pass_Count() == 0
				&& rinfo.light_environment == NULL && rinfo.drawEffect == DRAW_EFFECT_NONE)
		{
			++TheWalksTaken;
			s_walkScene = NULL;
			s_walkInfo = NULL;
			s_walkCursor = 0;
			s_walkCount = (size_t)count;
			s_walkPlanned = TRUE;
			if (s_begunWalk.sorts)		// (G409) with the smoke, or whatever flushes the sorting pool before it
			{
				if (s_begunWalk.sorted == 0)
				{
					s_begunWalk.sorted = SideJobs::start( sortedTask, NULL, SideJobs::THIRD_HAND, "sorted" );
				}
				SortingRendererClass::Expect_Ahead( waitForSorted );
			}
			TheMeshDrawer.Settle( TRUE );
			noteSeeThroughPlan( rinfo );
			return;
		}
		waitForSorted();
		if (TheParticleSystemManager != NULL)		// (G412) the pool that was begun has the pieces of the plan that is not taken
			static_cast<W3DParticleSystemManager *>( TheParticleSystemManager )->letGoOfPool();
		TheMeshDrawer.Settle( FALSE );
	}
	s_walkOccludees = occludees;
	s_walkBeforeBuildings = beforeBuildings;
	if (!prepareWalk( rinfo, order, count ))
		return;
	workWalkOut( count, FALSE );
	if (TheMeshDrawer.Sorts_Ahead())		// (G409)
	{
		TheMeshDrawer.Stand_Sorted();
		SortingRendererClass::Expect_Ahead( sortedAreThere );
	}
	TheMeshDrawer.Settle( TRUE );
	noteSeeThroughPlan( rinfo );
	s_walkScene = NULL;
	s_walkInfo = NULL;
	s_walkCount = (size_t)count;
	s_walkPlanned = TRUE;
}

/** (G308) The next object of the walk was planned and leaves nothing to put anywhere - all of it went to the drawer, or it is out of the
	* picture: passed over, before anything of it is read. */
static inline Bool walkPassesOver( const RenderObjClass *robj )
{
	if (!s_walkPlanned || s_walkCursor >= s_walkCount)
		return FALSE;
	const WalkObject &plan = s_walkObjects[ s_walkCursor ];
	if (plan.Robj != robj || plan.Kind != WALK_PLANNED || plan.Steps != 0 || plan.SetsEffect)
		return FALSE;
	if (s_walkCursor + 4 < s_walkCount)
		SCENE_PREFETCH( &s_walkObjects[ s_walkCursor + 4 ] );
	++s_walkCursor;
	++TheWalkPlanned;
	++TheWalkObjects;
	return TRUE;
}

/** The walk's renderOneObject: a planned object's steps into the lists, in its turn, or the old way. */
void RTS3DScene::walkOne( RenderInfoClass &rinfo, RenderObjClass *robj, Int localPlayerIndex )
{
	if (s_walkPlanned)
	{
		if (s_walkCursor < s_walkCount && s_walkObjects[ s_walkCursor ].Robj == robj)
		{
			const WalkObject &plan = s_walkObjects[ s_walkCursor ];
			const WalkStep *steps = walkStepsOf( s_walkCursor );
			// (G283) the objects behind it in the walk: the steps of the sixth, what the third's write to, and the next one's lists' ends
			if (s_walkCursor + 6 < s_walkCount)
			{
				SCENE_PREFETCH( &s_walkObjects[ s_walkCursor + 6 ] );
				const char *ahead = (const char *)walkStepsOf( s_walkCursor + 6 );
				SCENE_PREFETCH( ahead );
				SCENE_PREFETCH( ahead + 64 );
				const WalkObject &third = s_walkObjects[ s_walkCursor + 3 ];
				if (third.Kind == WALK_PLANNED)
				{
					const WalkStep *its = walkStepsOf( s_walkCursor + 3 );
					for (Int step = 0; step < third.Steps; ++step)
						MeshClass::Fetch_Walk_Step( its[ step ] );
				}
				const WalkObject &next = s_walkObjects[ s_walkCursor + 1 ];
				if (next.Kind == WALK_PLANNED)
				{
					const WalkStep *its = walkStepsOf( s_walkCursor + 1 );
					for (Int step = 0; step < next.Steps; ++step)
						MeshClass::Fetch_Walk_Step_Room( its[ step ] );
				}
			}
			++s_walkCursor;
			if (plan.Kind == WALK_PLANNED)
			{
				for (Int step = 0; step < plan.Steps; ++step)
					MeshClass::Commit_Walk_Step( steps[ step ] );
				if (plan.SetsEffect)		// renderOneObject left its look's numbers in the render info
					memcpy( rinfo.drawEffectParameters, plan.Parameters, sizeof( plan.Parameters ) );
				++TheWalkPlanned;
				++TheWalkObjects;
				return;
			}
		}
		else
		{
			DEBUG_LOG(( "WALK: the planned walk out of step at object %u of %u; the rest the old way\n",
				(UnsignedInt)s_walkCursor, (UnsignedInt)s_walkCount ));
			s_walkPlanned = FALSE;
		}
	}
	++TheWalkObjects;
	renderOneObject( rinfo, robj, localPlayerIndex );
}

/** (G240) The clear that leaves the stencil's low bits to the shadow volumes' counting and the highest to the outlines.  The shadows from
	* the sun's picture count nothing, and the colours' own bits tell them the outlines as well: then it is put off, every sample of the
	* view written to for nothing, and made up for only where the volumes have to do that picture after all. */
static Bool s_stencilClearOwed = FALSE;
extern Bool W3DVolumetricShadows_areTheSuns( void );		///< W3DVolumetricShadow.cpp
void W3DScene_clearStencilForVolumes( void )
{
	if (!s_stencilClearOwed)
		return;
	s_stencilClearOwed = FALSE;
	renderStenciledPlayerColor(0,0, TRUE);
	TheW3DShadowManager->setStencilShadowMask(0x80808080);
	DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, FALSE );
}

/// (G88e) the colours' outline fills since W3DDisplay's last pass line: flushes, fills, and their area in views
UnsignedInt TheOutlineFlushes = 0, TheOutlineFills = 0, TheOutlineFlushFrames = 0;
Real TheOutlineFillViews = 0.0f;

/* (2026-11-25, the 64 player version) static: 64 players' worth is 256 KB, too much for the stack; only the render thread runs this.
	 (G267) Sorted once a picture, by whoever needs them first: the plan begun beside the picture (beginWalkPlan) or the flush. */
static RenderObjClass *playerObjects[MAX_PLAYER_COUNT][MAX_VISIBLE_OCCLUDED_PLAYER_OBJECTS];
static RenderObjClass **lastPlayerObject[MAX_PLAYER_COUNT];

void RTS3DScene::sortOccludeesByPlayer( void )
{
	dropBegunOutlines();
	for (Int i=0; i<MAX_PLAYER_COUNT; i++)
		lastPlayerObject[i]=&playerObjects[i][0];
	//bucket sort all possibly occluded objects by player index/color.
	for (Int i=0; i<m_numPotentialOccludees; i++)
	{
		RenderObjClass *robj=m_potentialOccludees[i];

		Drawable *draw = ((DrawableInfo *)robj->Get_User_Data())->m_drawable;
		Int index=draw->getObjectForDraw().playerIndex;

		if ((lastPlayerObject[index]-&playerObjects[index][0]) >= MAX_VISIBLE_OCCLUDED_PLAYER_OBJECTS)
		{
			DEBUG_ASSERTCRASH(FALSE,("Exceeded Maximum Number of potentially occluded models"));
			continue;
		}

		*lastPlayerObject[index] = robj;
		lastPlayerObject[index]++;	//increment to next object
	}
}

/// the order the flush below walks them in, and (G308) how many of them come before what neither hides nor is hidden, and before the buildings
void RTS3DScene::orderOfWalk( std::vector<RenderObjClass *> &order, Int &occludees, Int &beforeBuildings )
{
	order.clear();
	if (m_numPotentialOccludees == 0 || m_numPotentialOccluders == 0)
	{	// (G316) nothing to hide behind, or nothing to be hidden: one list, without the see-through units, which the picture's end draws
		for (Int n=0; n<m_numPotentialOccludees; n++)
			if (!(((const DrawableInfo *)m_potentialOccludees[n]->Get_User_Data())->m_flags & DrawableInfo::ERF_IS_TRANSLUCENT))
				order.push_back(m_potentialOccludees[n]);
		order.insert( order.end(), m_potentialOccluders, m_potentialOccluders + m_numPotentialOccluders );
		order.insert( order.end(), m_nonOccludersOrOccludees, m_nonOccludersOrOccludees + m_numNonOccluderOrOccludee );
		occludees = 0;
		beforeBuildings = (Int)order.size();
		if ((TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_OPEN) != 0)
			occludees = beforeBuildings = -1;
		return;
	}
	for (Int p=0; p<MAX_PLAYER_COUNT; p++)
		order.insert( order.end(), &playerObjects[p][0], lastPlayerObject[p] );
	occludees = (Int)order.size();
	order.insert( order.end(), m_nonOccludersOrOccludees, m_nonOccludersOrOccludees + m_numNonOccluderOrOccludee );
	beforeBuildings = (Int)order.size();
	order.insert( order.end(), m_potentialOccluders, m_potentialOccluders + m_numPotentialOccluders );
}


void RTS3DScene::beginWalkPlan( RenderInfoClass &rinfo )
{
	dropBegunWalk();
	waitForSorted();		// (G409)
	SortingRendererClass::Expect_Ahead( NULL );
	const Bool open = m_numPotentialOccludees == 0 || m_numPotentialOccluders == 0;
	if (!SideJobs::isReady() || (TheDrawingAsBefore & DRAWING_AS_BEFORE_BESIDE) != 0 || !DX8Wrapper::Has_Stencil()
			|| (open && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_OPEN) != 0))
		return;
	if (!open)
	{
		sortOccludeesByPlayer();
		s_occludeesSortedFor = WW3D::Get_Frame_Count();
		s_occludeesSortedCount = m_numPotentialOccludees;
	}
	orderOfWalk( s_begunWalk.order, s_walkOccludees, s_walkBeforeBuildings );
	if (!prepareWalk( rinfo, s_begunWalk.order.empty() ? NULL : &s_begunWalk.order[ 0 ], (Int)s_begunWalk.order.size() ))
		return;
	++TheWalksBegun;
	s_begunWalk.picture = WW3D::Get_Frame_Count();
	s_begunWalk.scene = this;
	s_begunWalk.info = &rinfo;
	s_begunWalk.begun = TRUE;
	/* (G371) Where an object stands and how it is lit has nothing to do with how its parts are posed: the third hand works the lighting out
		 while the second one is at the poses, and the plan, which the picture waits for, is shorter by it.  The bounds it asks for are those the
		 view was tested with, and only read. */
	s_begunWalk.lightsApart = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_LIGHTS) == 0;
	const UnsignedInt lights = s_begunWalk.lightsApart ? SideJobs::start( begunLightsTask, this, SideJobs::THIRD_HAND, "lights" ) : 0;
	s_begunWalk.sorts = TheMeshDrawer.Sorts_Ahead();		// (G409)
	s_begunWalk.task = SideJobs::start( begunWalkTask, this, SideJobs::SECOND_HAND, "walk", lights );
}

/* (G459) The outlines of the units behind buildings: each player's colour number in the stencil, and where on the screen each colour can show.
	 With the whole of a big map in view that is some thousand boxes and the squares they cover, and it asks nothing of the plan of the walk:
	 the fourth hand works it out behind the poses, whose bounds it goes by, and the main thread, when it comes to the units, finds it done. */
struct OutlineColours
{
	Int playerColorIndex[MAX_PLAYER_COUNT];
	Int playerColorSlot[MAX_PLAYER_COUNT];		///< (G35c) which of visiblePlayerColors is his, -1: none
	Int visiblePlayerColors[MAX_PLAYER_COUNT];	///<color assigned to each of the visible players
	Real colorBoxes[MAX_PLAYER_COUNT][4];		///< (G35c) each visible colour's occludees' screen box (occludeeScreenBox)
	Bool colorBoxWhole[MAX_PLAYER_COUNT];		///< (G35c) its fill takes the whole view after all
	Bool squaresKnown;											///< (G347) s_outlineSquares holds every one of theirs
	Int numVisiblePlayerColors;
	Int firstColorNumber, extraFills;				///< 1 and 0, but in a test
};
static OutlineColours s_outlines;

struct BegunOutlines
{
	Bool begun = FALSE;
	UnsignedInt task = 0;
	UnsignedInt picture = 0;
	const RTS3DScene *scene = NULL;
	RenderInfoClass *info = NULL;
	Int occludees = 0;
};
static BegunOutlines s_begunOutlines;

void RTS3DScene::colourOutlines( RenderInfoClass &rinfo, RenderObjClass *const *order, Int occludees )
{
	Int (&playerColorIndex)[MAX_PLAYER_COUNT] = s_outlines.playerColorIndex;
	Int (&playerColorSlot)[MAX_PLAYER_COUNT] = s_outlines.playerColorSlot;
	Int (&visiblePlayerColors)[MAX_PLAYER_COUNT] = s_outlines.visiblePlayerColors;
	Real (&colorBoxes)[MAX_PLAYER_COUNT][4] = s_outlines.colorBoxes;
	Bool (&colorBoxWhole)[MAX_PLAYER_COUNT] = s_outlines.colorBoxWhole;
	Bool &squaresKnown = s_outlines.squaresKnown;
	Int &numVisiblePlayerColors = s_outlines.numVisiblePlayerColors;
	Int &firstColorNumber = s_outlines.firstColorNumber, &extraFills = s_outlines.extraFills;
	Drawable *draw;
	Vector3 hsv,rgb;

	for (Int i=0; i<MAX_PLAYER_COUNT; i++)
	{
		playerColorIndex[i]=-1;
		playerColorSlot[i]=-1;
	}
	squaresKnown = FALSE;
	numVisiblePlayerColors = 0;
	const Int localPlayerIndex = ThePlayerList ? TheObserverCamera.getShroudPlayerIndex() : 0;

	/* The colour numbers (G35, 2026-12-12: whole bases turned one colour when the camera went up, in Mirror
		 Madness and in big skirmishes).  EA kept 4 bits of the stencil for them (bits 3-6; bit 7 marks an occluder
		 drawn in front, bits 0-2 count shadows), 15 colours - plenty for EA's 8 players.  EA gave every player in view
		 an index of his own, in turn, and the 16th got index 0 (16 has none of the 4 low bits set): his units wrote 0,
		 and his colour's fill went onto stencil 1 0000 000, which is every pixel of every building drawn in the
		 occluder pass, so the whole of a base in view took that player's colour at half strength the moment the
		 camera saw units of 16 players at once (Townes' Mirror Madness level 3 has 47 sides, 45 of them gold, and a
		 16 player skirmish 16); the 17th on reused the first ones' indices.
		 G35: one number per COLOUR, which is what the fill draws anyway (two players of one colour got two fills of
		 the same colour), the shown player's colour first.  G35b (maps of 32 players and more): up to
		 127 numbers in 7 bits (outlineStencilBits), so every colour has its outline.  Numbers 1-15 are EA's values,
		 so wherever 15 colours or fewer are in view the stencil holds what EA's code put there, bit for bit, and the
		 shadows go on as they did.  16 and up use bits 0-2 too: then the stencil is cleared before the occludees
		 (nothing below may have left a shadow count there to be read as a colour) and after the fills only bit 7 is
		 left, EA's own way with 8 colours and more, so the shadows count in bits 0-6 under every outline as before. */
	Bool screenBoxes;
	outlineTestNumbers( firstColorNumber, extraFills, screenBoxes );		// 1, 0 and TRUE, but in a test
	{
		const Int maxColorNumber = (1 << OUTLINE_COLOR_BITS) - 1;
		Color indexedColors[(1 << OUTLINE_COLOR_BITS) - 1];
		Int numIndexedColors = 0;
		for (Int pass=0; pass<2; pass++)
		{
			for (Int p=0; p<MAX_PLAYER_COUNT; p++)
			{
				// the shown player's own colour first, then the others in player order, as EA went
				if (pass == 0 ? (p != localPlayerIndex) : (p == localPlayerIndex))
					continue;
				if (lastPlayerObject[p] == &playerObjects[p][0])
					continue;	// nothing of his in view that could be behind a building
				//the color comes from the controlling player of the first object in this list, as EA took it.
				draw = ((DrawableInfo *)playerObjects[p][0]->Get_User_Data())->m_drawable;
				const Color color=draw->getObjectForDraw().playerColor;
				Int c;
				for (c=0; c<numIndexedColors; c++)
					if (indexedColors[c] == color)
						break;
				if (c == numIndexedColors)
				{
					if (firstColorNumber + numIndexedColors > maxColorNumber)
					{	playerColorIndex[p]=0;	// no number left (a test's start only): no outline for this colour
						continue;
					}
					indexedColors[numIndexedColors++]=color;
					RGB_To_HSV(hsv,Vector3(((color>>16)&0xff)/255.0f,((color>>8)&0xff)/255.0f,(color &0xff)/255.0f));
					hsv.Z*=TheGlobalData->m_occludedLuminanceScale;
					HSV_To_RGB(rgb,hsv);
					visiblePlayerColors[numVisiblePlayerColors++]=DX8Wrapper::Convert_Color(rgb,0.5f);
				}
				playerColorIndex[p]=outlineStencilBits(firstColorNumber + c);	// the stencil value; visiblePlayerColors[c]'s fill
				playerColorSlot[p]=c;
			}
		}
	}
	/* (G35c) each colour's fill over the screen box of that colour's occludees only (occludeeScreenBox), when the
		 camera is the tactical view's: the boxes are in its pixels, as the fill's quad.  Any other camera (a film into a
		 texture) keeps EA's quad of the whole view. */
	{
		Int originX, originY;
		TheTacticalView->getOrigin(&originX, &originY);
		const Int viewWidth = TheTacticalView->getWidth();
		const Int viewHeight = TheTacticalView->getHeight();
		const Bool boxesWanted = screenBoxes && ((W3DView *)TheTacticalView)->get3DCamera() == &rinfo.Camera;
		for (Int c=0; c<numVisiblePlayerColors; c++)
		{
			colorBoxes[c][0] = colorBoxes[c][1] = 1.0e30f;
			colorBoxes[c][2] = colorBoxes[c][3] = -1.0e30f;
			colorBoxWhole[c] = !boxesWanted;
		}
		// (G347) and where a house's box is, before the units'
		squaresKnown = boxesWanted && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_FILL) == 0;
		if (squaresKnown)
		{
			s_outlineSquares.begin((Real)originX, (Real)originY, (Real)viewWidth, (Real)viewHeight);
			static std::vector<ScreenBox> s_houseBoxes;
			const ScreenBox *houses = screenBoxesOf( s_houseBoxes, m_potentialOccluders, m_numPotentialOccluders, rinfo.Camera,
				originX, originY, viewWidth, viewHeight );		// (G363)
			for (Int h=0; h<m_numPotentialOccluders; h++)
			{
				if (!houses[h].good)
				{	s_outlineSquares.housesEverywhere();
					break;
				}
				s_outlineSquares.addHouse(houses[h].box);
			}
		}
		if (boxesWanted)
		{
			// (G363) the walk's order begins with these units, one player's after another's
			static std::vector<ScreenBox> s_unitBoxes;
			const ScreenBox *unitBoxes = screenBoxesOf( s_unitBoxes, order, occludees, rinfo.Camera,
				originX, originY, viewWidth, viewHeight );
			for (Int p=0; p<MAX_PLAYER_COUNT; p++)
			{
				const Int c = playerColorSlot[p];
				const Int units = (Int)(lastPlayerObject[p] - &playerObjects[p][0]);
				const ScreenBox *its = unitBoxes;
				unitBoxes += units;
				if (c < 0 || colorBoxWhole[c])
					continue;
				for (Int o=0; o<units; ++o)
				{
					const Real *box = its[o].box;
					if (!its[o].good)
					{	colorBoxWhole[c] = TRUE;
						break;
					}
					if (squaresKnown)
						s_outlineSquares.addUnit(box);
					if (box[0] < colorBoxes[c][0]) colorBoxes[c][0] = box[0];
					if (box[1] < colorBoxes[c][1]) colorBoxes[c][1] = box[1];
					if (box[2] > colorBoxes[c][2]) colorBoxes[c][2] = box[2];
					if (box[3] > colorBoxes[c][3]) colorBoxes[c][3] = box[3];
				}
			}
			// two pixels more all round, then inside the view
			for (Int c=0; c<numVisiblePlayerColors; c++)
			{
				if (colorBoxWhole[c])
					continue;
				colorBoxes[c][0] = WWMath::Max(colorBoxes[c][0] - 2.0f, (Real)originX);
				colorBoxes[c][1] = WWMath::Max(colorBoxes[c][1] - 2.0f, (Real)originY);
				colorBoxes[c][2] = WWMath::Min(colorBoxes[c][2] + 2.0f, (Real)(originX + viewWidth));
				colorBoxes[c][3] = WWMath::Min(colorBoxes[c][3] + 2.0f, (Real)(originY + viewHeight));
			}
		}
	}
}

/// the fourth hand's
static void outlinesTask( void *scene )
{
	((RTS3DScene *)scene)->colourOutlines( *s_begunOutlines.info, s_begunWalk.order.empty() ? NULL : &s_begunWalk.order[ 0 ], s_begunOutlines.occludees );
}

static void dropBegunOutlines( void )
{
	if (!s_begunOutlines.begun)
		return;
	SideJobs::waitFor( s_begunOutlines.task );
	s_begunOutlines.begun = FALSE;
}

/// the plan of the walk is begun, whose order they go by, and the poses are that task
void RTS3DScene::beginOutlines( RenderInfoClass &rinfo, UnsignedInt poses )
{
	dropBegunOutlines();
	if (!SideJobs::hasHand( SideJobs::FOURTH_HAND ) || !s_begunWalk.begun || m_numPotentialOccludees == 0 || m_numPotentialOccluders == 0
			|| s_walkOccludees <= 0 || W3DModelDraw::hasPosedBoundingSpheres() || (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_COLOURS) != 0)
		return;
	Int first, extra;
	Bool boxes;
	outlineTestNumbers( first, extra, boxes );		// reads a test's codes once: here
	s_begunOutlines.picture = WW3D::Get_Frame_Count();
	s_begunOutlines.scene = this;
	s_begunOutlines.info = &rinfo;
	s_begunOutlines.occludees = s_walkOccludees;
	s_begunOutlines.begun = TRUE;
	s_begunOutlines.task = SideJobs::start( outlinesTask, this, SideJobs::FOURTH_HAND, "outlines", poses );
}

Bool RTS3DScene::takeBegunOutlines( RenderInfoClass &rinfo, const std::vector<RenderObjClass *> &order, Int occludees )
{
	if (!s_begunOutlines.begun)
		return FALSE;
	dropBegunOutlines();
	return s_begunOutlines.picture == WW3D::Get_Frame_Count() && s_begunOutlines.scene == this && s_begunOutlines.info == &rinfo
		&& s_begunOutlines.occludees == occludees && s_begunWalk.order.size() == order.size()
		&& memcmp( &s_begunWalk.order[ 0 ], &order[ 0 ], order.size() * sizeof( order[ 0 ] ) ) == 0;
}

void RTS3DScene::flushOccludedObjectsIntoStencil(RenderInfoClass & rinfo)
{
	const Int (&playerColorIndex)[MAX_PLAYER_COUNT] = s_outlines.playerColorIndex;		// (G459) colourOutlines
	const Int (&visiblePlayerColors)[MAX_PLAYER_COUNT] = s_outlines.visiblePlayerColors;
	const Real (&colorBoxes)[MAX_PLAYER_COUNT][4] = s_outlines.colorBoxes;
	const Bool (&colorBoxWhole)[MAX_PLAYER_COUNT] = s_outlines.colorBoxWhole;
	const Bool &squaresKnown = s_outlines.squaresKnown;
	const Int &numVisiblePlayerColors = s_outlines.numVisiblePlayerColors;
	const Int &firstColorNumber = s_outlines.firstColorNumber, &extraFills = s_outlines.extraFills;
	Int numObjects;
	Int i;	// VC6 leaked it out to every loop below

	//Assume no player colors are visible and all stencil bits are free for use by shadows.
	TheW3DShadowManager->setStencilShadowMask(0);
	s_stencilClearOwed = FALSE;

	Int localPlayerIndex = ThePlayerList ? TheObserverCamera.getShroudPlayerIndex() : 0;

	if (m_numPotentialOccludees && m_numPotentialOccluders)
	{
		// (G267) unless the plan begun beside the picture has sorted them, and nothing has come to them since
		if (s_occludeesSortedFor != WW3D::Get_Frame_Count() || s_occludeesSortedCount != m_numPotentialOccludees)
			sortOccludeesByPlayer();
		s_occludeesSortedCount = -1;		// once: a mirror's picture has others

		// (Multi-Core 29) the walk below, in its order, planned on the helpers
		// (G315) taken up as late as can be: the colours' numbers and boxes ask nothing of the plan, and it may still be in the making
		static std::vector<RenderObjClass *> s_walkOrder;
		Int occludees, beforeBuildings;
		orderOfWalk( s_walkOrder, occludees, beforeBuildings );
		const Bool planLater = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_WAIT) == 0;
		if (!planLater)
			planWalk(rinfo, s_walkOrder.empty() ? NULL : &s_walkOrder[0], (Int)s_walkOrder.size(), occludees, beforeBuildings);

		if (!takeBegunOutlines( rinfo, s_walkOrder, occludees ))		// (G459)
			colourOutlines( rinfo, s_walkOrder.empty() ? NULL : &s_walkOrder[0], occludees );
		if (planLater)
			planWalk(rinfo, s_walkOrder.empty() ? NULL : &s_walkOrder[0], (Int)s_walkOrder.size(), occludees, beforeBuildings);

		// the highest number a fill uses; past 15 the low bits are the colours' too
		const Int lastColorNumber = firstColorNumber + numVisiblePlayerColors + extraFills - 1;
		const Bool wideColorNumbers = lastColorNumber > 15;
		if (wideColorNumbers)
			renderStenciledPlayerColor(0,0, TRUE);	// the shadow mask is 0 here (above), so this clears every pixel's stencil to 0

		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, TRUE );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ZENABLE, TRUE );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILMASK, 0xffffffff);
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILWRITEMASK, 0xffffffff);
		//Always store player index into stencil unless it is occluded by another
		//player's potentially occluded objects.
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFUNC,  D3DCMP_ALWAYS );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFAIL,  D3DSTENCILOP_KEEP );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILPASS,  D3DSTENCILOP_REPLACE );

		//Render all objects using the same color index at once.
		//We render potential occludees first because this allows them to z-sort correctly
		//when they are behind an occluder.
		// (G264) from one player's flush to the next only the stencil's reference changes
		TheDX8MeshRenderer.Begin_Like_Flushes();
		// (G293) so they are one flush, each mesh with its player's number; one after another in the order they had when a flush has to
		// come between them (a see-through unit, below)
		const Bool oneFlush = (TheDrawingAsBefore & DRAWING_AS_BEFORE_NUMBERED) == 0;
		if (oneFlush)
			TheDX8MeshRenderer.Begin_Numbered_Flush();
		// (G308) first of all what goes a kind at a time.  A see-through unit below puts its number over that of what it stands in front of
		// as before, and now also over what was drawn after it: only where an outline shows two colours can that be told.
		int references[ MeshDrawerClass::NUMBERS ];
		if (TheMeshDrawer.Is_Taken())
		{
			for (Int p=0; p<MeshDrawerClass::NUMBERS; p++)
				references[p] = p < MAX_PLAYER_COUNT ? playerColorIndex[p] : 0;
			TheMeshDrawer.Draw( 0, references );
		}
		for (i=0; i<MAX_PLAYER_COUNT; i++)
		{
			if ((numObjects=lastPlayerObject[i]-&playerObjects[i][0]) != 0)
			{
				Int thisPlayerColorIndex=playerColorIndex[i];

				//Store this object's colour number into the stencil buffer (bits 3-6 up to 15 colours, 0-6 past; 0: no
				//outline, see above)
				DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILREF, thisPlayerColorIndex);
				if (oneFlush)
					TheDX8MeshRenderer.Set_Flush_Number(thisPlayerColorIndex);

				//Render all of this player's objects for which we care when they are occluded.
				RenderObjClass **renderList=&playerObjects[i][0];
				for (Int j=0; j<numObjects; j++)
				{
					if (walkPassesOver(*renderList))		// (G308)
					{
						renderList++;
						continue;
					}
					DrawableInfo *drawInfo=((DrawableInfo *)(*renderList)->Get_User_Data());
					if (drawInfo->m_flags & DrawableInfo::ERF_IS_TRANSLUCENT)
					{
						TheDX8MeshRenderer.Flush();	//render all the submitted meshes using current stencil function
						SHD_FLUSH;
						TheDX8MeshRenderer.End_Like_Flushes();		// (G264) the one below has a stencil function of its own
						//Disable writing to color buffer since translucent objects are rendered at end of frame.
						DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFUNC,  D3DCMP_NEVER );	//never allow frame buffer writes.
						DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFAIL,  D3DSTENCILOP_REPLACE );	//always replace existing stencil value
						walkOne(rinfo, (*renderList), localPlayerIndex);
						TheDX8MeshRenderer.Flush();	//render all the submitted meshes using current stencil function
						SHD_FLUSH;
						DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFAIL,  D3DSTENCILOP_KEEP );
						DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFUNC,  D3DCMP_ALWAYS );
						TheDX8MeshRenderer.Begin_Like_Flushes();
					}
					else
						walkOne(rinfo, (*renderList), localPlayerIndex);
					renderList++;	//advance to next object
				}

				if (oneFlush)
					continue;
				TheDX8MeshRenderer.Flush();	//render all the submitted meshes using current stencil function
				if (m_customPassMode == SCENE_PASS_DEFAULT && !ShaderClass::Is_Backface_Culling_Inverted())
					++TheOutlineFlushes;		// (G88e)
			}
		}
		if (oneFlush)
		{
			TheDX8MeshRenderer.Flush();
			if (m_customPassMode == SCENE_PASS_DEFAULT && !ShaderClass::Is_Backface_Culling_Inverted())
				++TheOutlineFlushes;
			if (TheMeshDrawer.Draw( 1, references ))		// (G314) what blends of them
				TheDX8MeshRenderer.Flush();
			if (TheMeshDrawer.Has( 8 ) || TheMeshDrawer.Has( 9 ))
			{	// (G317) the see-through ones, which the picture's end draws: here their number only, as below
				TheDX8MeshRenderer.End_Like_Flushes();
				DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFUNC,  D3DCMP_NEVER );
				DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFAIL,  D3DSTENCILOP_REPLACE );
				Bool given = TheMeshDrawer.Draw( 8, references );
				given = TheMeshDrawer.Draw( 9, references ) || given;
				if (given)
					TheDX8MeshRenderer.Flush();
				DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFAIL,  D3DSTENCILOP_KEEP );
				DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFUNC,  D3DCMP_ALWAYS );
			}
			TheDX8MeshRenderer.End_Numbered_Flush();
		}
		TheDX8MeshRenderer.End_Like_Flushes();
		SCENE_GPU_MARK( DX11_PASS_UNITS );		// (G88e) the occludees, a flush a player
		//Stencil buffer is now filled with color indices of potentially occluded objects.  We now draw
		//non-occluder or occludee objects such as small rocks, shrubs, etc. which we don't care about
		//but need to render here so that they don't interfere with building occlusion.
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, FALSE );	//these objects are not stored in stencil
		TheMeshDrawer.Draw( 2, NULL );		// (G308)
		RenderObjClass **nonOccluderOrOccludeeList=m_nonOccludersOrOccludees;
		for (i=0; i<m_numNonOccluderOrOccludee; i++)
		{
			if (!walkPassesOver(*nonOccluderOrOccludeeList))
				walkOne(rinfo, (*nonOccluderOrOccludeeList), localPlayerIndex);
			nonOccluderOrOccludeeList++;	//advance to next one
		}
		TheDX8MeshRenderer.Flush();	//render all the submitted meshes using current stencil function
		if (TheMeshDrawer.Draw( 3, NULL ))		// (G314)
			TheDX8MeshRenderer.Flush();
		SCENE_GPU_MARK( DX11_PASS_PROPS );		// (G88e)

		//Stencil buffer is now filled with color indices of potentially occluded objects.  We now draw
		//occluder objects so they cover up and modify stencil MSB wherever they are in front of other objects.
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, TRUE );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_ZENABLE, TRUE );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILREF, 0xffffffff);
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILMASK, 0xffffffff);	//isolate lowest player color
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILWRITEMASK, 0x80);	//only write to MSB
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFUNC,  D3DCMP_ALWAYS );	//check if player colors stored in pixel
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFAIL,  D3DSTENCILOP_KEEP );
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILPASS,  D3DSTENCILOP_REPLACE );

		//Render all potential occluders on top of already rendered potential occludees.
		TheMeshDrawer.Draw( 4, NULL );		// (G308)
		RenderObjClass **occluderList=m_potentialOccluders;
		for (i=0; i<m_numPotentialOccluders; i++)
		{
			if (!walkPassesOver(*occluderList))
				walkOne(rinfo, (*occluderList), localPlayerIndex);
			occluderList++;	//advance to next one
		}

		TheDX8MeshRenderer.Flush();	//render all the submitted meshes using current stencil function
		if (TheMeshDrawer.Draw( 5, NULL ))		// (G314)
			TheDX8MeshRenderer.Flush();
		SCENE_GPU_MARK( DX11_PASS_BUILDINGS );		// (G88e) the occluders; the colours' fills after this are DX11_PASS_OCCLUDED

		//We now have a stencil buffer where pixels that are occluded have a bit pattern of 1INDX000.
		//INDX contains the occluded player's color index.  We walk through all the player colors and
		//draw them wherever the stencil matches the color's index.
		// (G35b) 1 NNNNNNN with 16 colours or more: the 7 bits of outlineStencilBits
		Int usedPlayerColorBits=0;
		const Bool countFills = m_customPassMode == SCENE_PASS_DEFAULT && !ShaderClass::Is_Backface_Culling_Inverted();
		if (countFills)
			++TheOutlineFlushFrames;
		const Real viewPixels = (Real)TheTacticalView->getWidth() * (Real)TheTacticalView->getHeight();
		/* (G88f) Every colour's fill in one pass when there are two or more: each fill passes only where the stencil holds
			 its own colour's number, so a sample takes one at most, and one quad over all of them, each sample given its
			 colour's fill by its stencil, puts the same colour on the same samples.  The same colours are in it as below:
			 those whose box is the whole view or on it.  "95:0" in a replay profile fills a colour at a time. */
		static Int s_oneFill = -1;
		if (s_oneFill < 0)
		{
			extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
			std::vector< UnsignedInt > values;
			s_oneFill = (GameLogic_autoTestCode( 95, &values ) && !values.empty() && values.back() == 0) ? 0 : 1;
		}
		Bool filledOnce = FALSE;
		if (s_oneFill && numVisiblePlayerColors + extraFills > 1)
		{
			static UnsignedInt palette[ 256 ];
			memset( palette, 0, sizeof( palette ) );
			Real rect[ 4 ] = { 1.0e30f, 1.0e30f, -1.0e30f, -1.0e30f };
			Bool whole = FALSE, any = FALSE;
			Int fills = 0;
			Real views = 0.0f;
			for (Int c=0; c<numVisiblePlayerColors; c++)
			{
				const UnsignedInt ref = (UnsignedInt)(outlineStencilBits(firstColorNumber+c)|0x80) & 0xff;
				if (colorBoxWhole[c])
				{	palette[ ref ] = (UnsignedInt)visiblePlayerColors[c];
					whole = any = TRUE;
					++fills;
					views += 1.0f;
				}
				else if (colorBoxes[c][0] < colorBoxes[c][2] && colorBoxes[c][1] < colorBoxes[c][3])
				{	palette[ ref ] = (UnsignedInt)visiblePlayerColors[c];
					any = TRUE;
					++fills;
					if (viewPixels > 0.0f)
						views += (colorBoxes[c][2] - colorBoxes[c][0]) * (colorBoxes[c][3] - colorBoxes[c][1]) / viewPixels;
					if (colorBoxes[c][0] < rect[0]) rect[0] = colorBoxes[c][0];
					if (colorBoxes[c][1] < rect[1]) rect[1] = colorBoxes[c][1];
					if (colorBoxes[c][2] > rect[2]) rect[2] = colorBoxes[c][2];
					if (colorBoxes[c][3] > rect[3]) rect[3] = colorBoxes[c][3];
				}
			}
			for (Int extra=0; extra<extraFills; extra++)
			{
				const Int number = firstColorNumber + numVisiblePlayerColors + extra;
				if (number > (1 << OUTLINE_COLOR_BITS) - 1)
					break;
				palette[ (outlineStencilBits(number)|0x80) & 0xff ] = 0x80ff00ff;
				whole = any = TRUE;		// the test's fills are quads of the whole view
				++fills;
			}
			if (any)
			{
				if (whole)
				{	// renderStenciledPlayerColor's quad of the whole view
					Int xpos, ypos;
					TheTacticalView->getOrigin(&xpos,&ypos);
					rect[0] = (Real)xpos;
					rect[1] = 0.0f;
					rect[2] = (Real)(xpos + TheTacticalView->getWidth());
					rect[3] = (Real)(ypos + TheTacticalView->getHeight());
				}
				// (G347) of all that, only where a unit's box and a house's meet: often nowhere
				static Real s_fillRects[ OutlineSquares::RECTS_MOST ][ 4 ];
				Int quads = !whole && squaresKnown ? s_outlineSquares.makeRects( s_fillRects ) : -1;
				if (quads < 0)
				{
					memcpy( s_fillRects[0], rect, sizeof( rect ) );
					quads = 1;
				}
				else if (countFills && viewPixels > 0.0f)
				{
					views = 0.0f;
					for (Int q=0; q<quads; q++)
						views += (s_fillRects[q][2] - s_fillRects[q][0]) * (s_fillRects[q][3] - s_fillRects[q][1]) / viewPixels;
				}
				filledOnce = quads == 0 || renderStenciledPlayerColorsOnce( palette, s_fillRects, quads );
				if (filledOnce && countFills)
				{	++TheOutlineFills;		// one pass for all of them
					TheOutlineFillViews += views;
				}
			}
			else
				filledOnce = TRUE;		// nothing on the view to fill
			if (filledOnce)
				for (Int c=0; c<numVisiblePlayerColors; c++)
					usedPlayerColorBits |= outlineStencilBits(firstColorNumber+c)|0x80;
		}
		for (i=0; i<numVisiblePlayerColors && !filledOnce; i++)
		{
			Int color=visiblePlayerColors[i];
			Int stencilRef=outlineStencilBits(firstColorNumber+i)|0x80;
			usedPlayerColorBits |= stencilRef;	//keep track of all bits used for occlusion/player colors.
			// (G35c) over the colour's occludees' screen box; a box off the view: none of its pixels can be on the screen
			if (colorBoxWhole[i])
			{
				renderStenciledPlayerColor(color,stencilRef);
				if (countFills)
				{	++TheOutlineFills;
					TheOutlineFillViews += 1.0f;
				}
			}
			else if (colorBoxes[i][0] < colorBoxes[i][2] && colorBoxes[i][1] < colorBoxes[i][3])
			{
				renderStenciledPlayerColor(color,stencilRef,FALSE,colorBoxes[i]);
				if (countFills)
				{	++TheOutlineFills;
					if (viewPixels > 0.0f)
						TheOutlineFillViews += (colorBoxes[i][2] - colorBoxes[i][0]) * (colorBoxes[i][3] - colorBoxes[i][1]) / viewPixels;
				}
			}
		}
		// (G35b, test runs only, "80:N") fills with numbers nothing carries: they draw nothing, only what they cost
		for (Int extra=0; extra<extraFills && !filledOnce; extra++)
		{
			const Int number = firstColorNumber + numVisiblePlayerColors + extra;
			if (number > (1 << OUTLINE_COLOR_BITS) - 1)
				break;
			renderStenciledPlayerColor(0x80ff00ff, outlineStencilBits(number)|0x80);
		}

		TheW3DShadowManager->setStencilShadowMask(usedPlayerColorBits);
		// (G35b) with 16 colours or more the low bits hold colour numbers, not shadow counts: always the clear then
		if ((numVisiblePlayerColors >= 8 && TheGlobalData->m_useShadowVolumes) || wideColorNumbers)
		{	//for cases where we have 8 or more visible players, we're only left with 3 bits to store
			//stencil shadows.  That's probably not enough since it will only allow 7 overlapping shadows.
			//So we clear the stencil buffer, leaving only the MSB set on any occluded player pixels so that
			//shadow code knows not to overwrite these pixels.
			s_stencilClearOwed = TRUE;
			if (!W3DVolumetricShadows_areTheSuns())		// (G240)
				W3DScene_clearStencilForVolumes();
		}

		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, FALSE );
	}
	else
	if (m_numNonOccluderOrOccludee || m_numPotentialOccluders || m_numPotentialOccludees)
	{	//no occluded objects so don't need to render anything special.  Just draw the queued up
		//objects like normal because they were skipped in the main scene traversal.

		// (Multi-Core 29) the walk below, in its order, planned on the helpers
		{
			static std::vector<RenderObjClass *> s_walkOrder;
			Int occludees, beforeBuildings;
			orderOfWalk( s_walkOrder, occludees, beforeBuildings );
			planWalk(rinfo, s_walkOrder.empty() ? NULL : &s_walkOrder[0], (Int)s_walkOrder.size(), occludees, beforeBuildings);
		}
		TheMeshDrawer.Draw( 2, NULL );		// (G316)

		// A translucent occludee is drawn by the translucent pass; drawn here as well it came out
		// solid, a stealthed unit under its own see-through copy, whenever no building was in view.
		RenderObjClass **occludeeList=m_potentialOccludees;
		for (i=0; i<m_numPotentialOccludees; i++)
		{
			const DrawableInfo *occludeeInfo = (const DrawableInfo *)(*occludeeList)->Get_User_Data();
			if (!(occludeeInfo->m_flags & DrawableInfo::ERF_IS_TRANSLUCENT) && !walkPassesOver(*occludeeList))
				walkOne(rinfo, (*occludeeList), localPlayerIndex);
			occludeeList++;	//advance to next one
		}

		RenderObjClass **occluderList=m_potentialOccluders;
		for (i=0; i<m_numPotentialOccluders; i++)
		{
			if (!walkPassesOver(*occluderList))
				walkOne(rinfo, (*occluderList), localPlayerIndex);
			occluderList++;	//advance to next one
		}

		RenderObjClass **nonOccluderOrOccludeeList=m_nonOccludersOrOccludees;
		for (i=0; i<m_numNonOccluderOrOccludee; i++)
		{
			if (!walkPassesOver(*nonOccluderOrOccludeeList))
				walkOne(rinfo, (*nonOccluderOrOccludeeList), localPlayerIndex);
			nonOccluderOrOccludeeList++;	//advance to next one
		}
		TheDX8MeshRenderer.Flush();	//render all the submitted meshes using current stencil function
		if (TheMeshDrawer.Draw( 3, NULL ))		// (G316)
			TheDX8MeshRenderer.Flush();
	}

	s_walkPlanned = FALSE;		// (Multi-Core 29) every other walk renders the old way

	//Reset scene ambient because we sometimes mess around with it to make objects
	//glow, etc. when processing drawables.  This is a good place to do it because this
	//function gets called right after we flush regular render objects.
	DX8Wrapper::Set_DX8_Render_State(D3DRS_AMBIENT,DX8Wrapper::Convert_Color(this->Get_Ambient_Light(),0.0f));
}

/*Version which does not require stencil buffer*/
void RTS3DScene::flushOccludedObjects(RenderInfoClass & rinfo)
{
	RenderObjClass *robj;
	Drawable *draw;

	TheW3DShadowManager->setStencilShadowMask(0);

	if (m_occludedObjectsCount)
	{
		Int localPlayerIndex = ThePlayerList ? TheObserverCamera.getShroudPlayerIndex() : 0;

		if (DX8Wrapper::Has_Stencil())	//just in case we have shadows, disable them over occluded pixels.
		{
			//Set all stencil pixels of potentially occluded objects to 128.
			DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, TRUE );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_ZENABLE, TRUE );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILREF,      128 );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILMASK,     0xffffffff );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILWRITEMASK,0xffffffff );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILZFAIL, D3DSTENCILOP_KEEP );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFAIL,  D3DSTENCILOP_KEEP );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILPASS,  D3DSTENCILOP_REPLACE );
			DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILFUNC,  D3DCMP_ALWAYS );
		}

		//First draw all the solid colored models
		///@todo: Optimize this so that the extra passes don't actually install the material since it's all the same.
		rinfo.Push_Override_Flags(RenderInfoClass::RINFO_OVERRIDE_ADDITIONAL_PASSES_ONLY);	//disable textures
		Int i;	// VC6 leaked it out to the second pass below
		for (i=0; i<m_occludedObjectsCount; i++)
		{
			robj=m_potentialOccludees[i];

			draw = ((DrawableInfo *)robj->Get_User_Data())->m_drawable;
			Int index=draw->getObjectForDraw().playerIndex;

			rinfo.Push_Material_Pass(m_occludedMaterialPass[index]);
			robj->Render(rinfo);
			rinfo.Pop_Material_Pass();
		}
		rinfo.Pop_Override_Flags();
		TheDX8MeshRenderer.Flush();

		//Now draw the normal models so they cover up the colored models on any pixels that

		//Now draw the normal models so they cover up the colored models on any pixels that
		//Normal models will clear stencil value from 128 back to 0 where the object pixels are
		//not occluded but will leave  128 in stencil where still occluded.
		if (DX8Wrapper::Has_Stencil())
			DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILREF,      0 );

		for (i=0; i<m_occludedObjectsCount; i++)
		{
			robj=m_potentialOccludees[i];
			renderOneObject(rinfo, robj, localPlayerIndex);//WW3D::Render(*robj,rinfo);
		}

		//Flush all the submitted translucent objects.
		TheDX8MeshRenderer.Flush();
		m_occludedObjectsCount = 0;
		DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILENABLE, FALSE );
		TheW3DShadowManager->setStencilShadowMask(0x80808080);	//upper MSB always contains flag indicating occluded player color.
	}

	//Reset scene ambient because we sometimes mess around with it to make objects
	//glow, etc. when processing drawables.  This is a good place to do it because this
	//function gets called right after we flush regular render objects.
	DX8Wrapper::Set_DX8_Render_State(D3DRS_AMBIENT,DX8Wrapper::Convert_Color(this->Get_Ambient_Light(),0.0f));
}

#ifdef DEBUG_LOGGING
/// for a test run's log: the see-through objects of its pictures by kind - buildings, foot soldiers, vehicles, mines, others -, and which of
/// them have a look of their own
UnsignedInt TheSeeThrough[ 6 ] = { 0 };
#endif

void RTS3DScene::flushTranslucentObjects(RenderInfoClass & rinfo)
{
	RenderObjClass *robj;
	Drawable *draw;

	if (m_translucentObjectsCount)
	{
		Int localPlayerIndex = ThePlayerList ? TheObserverCamera.getShroudPlayerIndex() : 0;

		// (G317) planned with the walk, if they are the same ones still and nothing hangs on the render info
		Bool planned = s_seeThroughPlan.taken && s_seeThroughPlan.picture == WW3D::Get_Frame_Count() && s_seeThroughPlan.info == &rinfo
			&& (Int)s_walkSeeThrough.size() == m_translucentObjectsCount && m_customPassMode == SCENE_PASS_DEFAULT
			&& rinfo.Current_Override_Flags() == 0 && rinfo.Additional_Pass_Count() == 0 && rinfo.light_environment == NULL
			&& rinfo.drawEffect == DRAW_EFFECT_NONE && rinfo.materialPassAlphaOverride == 1.0f;
		for (Int i=0; planned && i<m_translucentObjectsCount; i++)
			planned = s_walkSeeThrough[ m_translucentObjectsCount - 1 - i ] == m_translucentObjectsBuffer[ i ];
		s_seeThroughPlan.taken = FALSE;
#ifdef DEBUG_LOGGING
		{	// (G454) a test run's, "900049:1": where what a detector sees stands, some of it every hundredth picture
			extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
			static Int s_tell = -1;
			static UnsignedInt s_pictures = 0;
			if (s_tell < 0)
				s_tell = getenv( "ZH_REPLAY_AUTOTEST" ) != NULL && GameLogic_autoTestCode( 900049, NULL ) ? 1 : 0;
			for (Int i=0, told=0; s_tell && s_pictures % 100 == 0 && i<m_translucentObjectsCount && told<40; i++)
			{
				const Drawable *one = ((DrawableInfo *)m_translucentObjectsBuffer[i]->Get_User_Data())->m_drawable;
				if (one != NULL && one->getSecondMaterialPassOpacity() > 0.0f)
				{
					++told;
					DEBUG_LOG(( "GLOWS: %s at %.0f %.0f, %.3f of its light, look %d\n", one->getTemplate()->getName().str(), one->getPosition()->x, one->getPosition()->y,
						one->getSecondMaterialPassOpacity(), (Int)one->getStealthLook() ));
				}
			}
			++s_pictures;
		}
#endif
		if (planned)
			TheMeshDrawer.Draw( 6, NULL );

		for (Int i=0; i<m_translucentObjectsCount; i++)
		{
			robj=m_translucentObjectsBuffer[i];
			if (planned)
			{
				const size_t index = (size_t)s_walkMain + m_translucentObjectsCount - 1 - i;
				const WalkObject &plan = s_walkObjects[ index ];
				if (plan.Kind == WALK_PLANNED)
				{
					rinfo.alphaOverride = plan.Opacity;
					for (Int step = 0; step < plan.Steps; ++step)
						MeshClass::Commit_Walk_Step( walkStepsOf( index )[ step ] );
					++TheSeeThroughPlanned;
					continue;
				}
			}
			draw = ((DrawableInfo *)robj->Get_User_Data())->m_drawable;

			rinfo.alphaOverride = draw->getEffectiveOpacity();
#ifdef DEBUG_LOGGING
			++TheSeeThrough[ draw->isKindOf( KINDOF_STRUCTURE ) ? 0 : draw->isKindOf( KINDOF_INFANTRY ) ? 1 : draw->isKindOf( KINDOF_VEHICLE ) ? 2
				: draw->isKindOf( KINDOF_MINE ) ? 3 : 4 ];
			if (wearsCloak( draw ))
				++TheSeeThrough[ 5 ];
#endif

			theTranslucentPass = TRUE;
			renderOneObject(rinfo, robj, localPlayerIndex);//WW3D::Render(*robj,rinfo);
			theTranslucentPass = FALSE;
		}

		//Flush all the submitted translucent objects.
		TheDX8MeshRenderer.Flush();
		if (planned && TheMeshDrawer.Draw( 7, NULL ))		// (G454) the glow over them comes when all of them are drawn
			TheDX8MeshRenderer.Flush();
		WW3D::Render_And_Clear_Static_Sort_Lists(rinfo);	//draws things like water
		rinfo.alphaOverride = 1.0f;	//disable forced alpha
		m_translucentObjectsCount = 0;
	}

	//Reset scene ambient because we sometimes mess around with it to make objects
	//glow, etc. when processing drawables.  This is a good place to do it because this
	//function gets called right after we flush regular render objects.
	DX8Wrapper::Set_DX8_Render_State(D3DRS_AMBIENT,DX8Wrapper::Convert_Color(this->Get_Ambient_Light(),0.0f));
}

//=============================================================================
// RTS3DScene::createLightsIterator
//=============================================================================
/** Returns an iterator of the lights in the scene. */
//=============================================================================
RefRenderObjListIterator * RTS3DScene::createLightsIterator(void)
{
	RefRenderObjListIterator * it = NEW RefRenderObjListIterator(&LightList);	// poolify
	return it;
}


//=============================================================================
// RTS3DScene::destroyLightsIterator
//=============================================================================
/** Destroys the iterator returned by createLightsIterator. */
//=============================================================================
void RTS3DScene::destroyLightsIterator(RefRenderObjListIterator * it)
{
	delete it;
}


//=============================================================================
// RTS3DScene::addDynamicLight
//=============================================================================
/** Adds a dynamic light. */
//=============================================================================
void RTS3DScene::addDynamicLight(W3DDynamicLight * obj)
{
	m_dynamicLightList.Add(obj);
	UpdateList.Add(obj);
}

//=============================================================================
// RTS3DScene::addDynamicLight
//=============================================================================
/** Adds a dynamic light. */
//=============================================================================
W3DDynamicLight * RTS3DScene::getADynamicLight(void)
{
		RefRenderObjListIterator dynaLightIt(&m_dynamicLightList);
		W3DDynamicLight *pLight;
		for (dynaLightIt.First(); !dynaLightIt.Is_Done(); dynaLightIt.Next())
		{		
			pLight = (W3DDynamicLight*)dynaLightIt.Peek_Obj();
			if (!pLight->isEnabled()) {
				pLight->setEnabled(true);
				return(pLight);
			}
		}
		if (m_spentDynamicLights.empty())
			pLight = NEW_REF(W3DDynamicLight, ());
		else
		{
			pLight = m_spentDynamicLights.back();
			m_spentDynamicLights.pop_back();
		}
		addDynamicLight( pLight );
		pLight->Release_Ref();
		pLight->setEnabled(true);
		return(pLight);
}

//=============================================================================
// RTS3DScene::parkSpentDynamicLights
//=============================================================================
/** Takes the lights that are off and out of the terrain's tiles out of both lists.  The pool used
	* to keep every light the busiest moment of the match had needed, mostly off, and the five walks
	* over it a frame (the fade, the terrain, the blast lights, the smoke's pulses, a model's own
	* lights under -d3d9) read each one: a late match had thousands to step over, all of it cache
	* misses the logic thread's own walks then had to share the memory with. */
//=============================================================================
void RTS3DScene::parkSpentDynamicLights(void)
{
	RefRenderObjListIterator dynaLightIt(&m_dynamicLightList);
	for (dynaLightIt.First(); !dynaLightIt.Is_Done(); )
	{
		W3DDynamicLight *pLight = (W3DDynamicLight*)dynaLightIt.Peek_Obj();
		dynaLightIt.Next();
		if (!pLight->isSpent())
			continue;
		pLight->Add_Ref();
		m_spentDynamicLights.push_back(pLight);
		UpdateList.Remove(pLight);
		m_dynamicLightList.Remove(pLight);
	}
}

//=============================================================================
// RTS3DScene::stepDynamicLights
//=============================================================================
/** The lights' half of Customized_Render, in its order, for a pass whose draw is skipped: -headless,
	* the undrawn stretch of -jumpToFrame, a minimised window, a lost device, a replay's fast forward and
	* seek (29 passes in 30 skip the draw).  Only the render stepped a light's fade and parked it, so
	* those runs kept every light pulse of the match switched on and getADynamicLight walked all of
	* them for each new one: 28 to 37% of the main thread late in a
	* headless match, and a -jumpToFrame's first drawn frame lit by every muzzle flash of the jump.  The
	* fade counts logic frames and is gated on the client frame, so a later render steps nothing twice,
	* and a light the terrain still holds is not spent and waits for it. */
//=============================================================================
void RTS3DScene::stepDynamicLights(void)
{
	parkSpentDynamicLights();
	RefRenderObjListIterator dynaLightIt(&m_dynamicLightList);
	for (dynaLightIt.First(); !dynaLightIt.Is_Done(); dynaLightIt.Next())
		dynaLightIt.Peek_Obj()->On_Frame_Update();
}

//=============================================================================
// RTS3DScene::removeDynamicLight
//=============================================================================
/** Removes a dynamic light. */
//=============================================================================
void RTS3DScene::removeDynamicLight(W3DDynamicLight * obj)
{
	m_dynamicLightList.Remove(obj);
}

//=============================================================================
// RTS3DScene::doRender
//=============================================================================
/** Render the scene */
//=============================================================================
void RTS3DScene::doRender( CameraClass * cam )
{
	m_camera = cam;
	DRAW();
	m_camera = NULL;

}  // end Customized_Render

//=============================================================================
// RTS3DScene::draw
//=============================================================================
/** Customized render for the 2d scene management */
//=============================================================================
void RTS3DScene::draw( )
{

	if (m_camera == NULL) {
		DEBUG_CRASH(("Null m_camera in RTS3DScene::draw"));
		return;
	}
	WW3D::Render( this, m_camera );


}  // end Customized_Render


///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

//=============================================================================
// RTS2DScene::RTS2DScene
//=============================================================================
/** */
//=============================================================================
RTS2DScene::RTS2DScene()
{
	setName("RTS2DScene");
	m_status = NEW_REF( W3DStatusCircle, () );
	Add_Render_Object( m_status );
}  // end RTS2DScene

//=============================================================================
// RTS2DScene::~RTS2DScene
//=============================================================================
/** */
//=============================================================================
RTS2DScene::~RTS2DScene()
{
	this->Remove_Render_Object(m_status);
	REF_PTR_RELEASE(m_status);
}  // end ~RTS2DScene

//=============================================================================
// RTS2DScene::Custimized_Render
//=============================================================================
/** Customized render for the 2d scene management */
//=============================================================================
void RTS2DScene::Customized_Render( RenderInfoClass &rinfo )
{

	// call simple scene class renderer
	SimpleSceneClass::Customized_Render( rinfo );

}  // end Customized_Render

//=============================================================================
// RTS2DScene::doRender
//=============================================================================
/** Render the scene */
//=============================================================================
void RTS2DScene::doRender( CameraClass * cam )
{

	m_camera = cam;
	DRAW();
	m_camera = NULL;

}  // end Customized_Render

//=============================================================================
// RTS2DScene::draw
//=============================================================================
/** Customized render for the 2d scene management */
//=============================================================================
void RTS2DScene::draw( )
{

	if (m_camera == NULL) {
		DEBUG_CRASH(("Null m_camera in RTS2DScene::draw"));
		return;
	}
	WW3D::Render( this, m_camera );


}  // end Customized_Render



///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

//=============================================================================
// RTS3DInterfaceScene::RTS3DInterfaceScene
//=============================================================================
/** */
//=============================================================================
RTS3DInterfaceScene::RTS3DInterfaceScene()
{
}  // end RTS3DInterfaceScene

//=============================================================================
// RTS3DInterfaceScene::~RTS3DInterfaceScene
//=============================================================================
/** */
//=============================================================================
RTS3DInterfaceScene::~RTS3DInterfaceScene()
{
}  // end ~RTS3DInterfaceScene

//=============================================================================
// RTS3DInterfaceScene::Custimized_Render
//=============================================================================
/** Customized render for the 3d interface scene management */
//=============================================================================
void RTS3DInterfaceScene::Customized_Render( RenderInfoClass &rinfo )
{

	// call simple scene class renderer
	SimpleSceneClass::Customized_Render( rinfo );

}  // end Customized_Render



/// The following is an :archive" of a partial attempt at detecting the mapshroud hack
/*
 *
	
void RTS3DScene::Visibility_Check(CameraClass * camera)
{
#ifdef DIRTY_CONDITION_FLAGS
	StDrawableDirtyStuffLocker lockDirtyStuff;
#endif

	RefRenderObjListIterator it(&RenderList);
	DrawableInfo *drawInfo = NULL;
	Drawable	*draw = NULL;
	RenderObjClass * robj;

	m_numPotentialOccluders=0;
	m_numPotentialOccludees=0;
	m_translucentObjectsCount=0;
	m_numNonOccluderOrOccludee=0;

	Int currentFrame=0;
	if (TheGameLogic) currentFrame = TheGameLogic->getFrame();
	if (currentFrame <= TheGlobalData->m_defaultOcclusionDelay)
		currentFrame = TheGlobalData->m_defaultOcclusionDelay+1;	//make sure occlusion is enabled when game starts (frame 0).


	if (ShaderClass::Is_Backface_Culling_Inverted()) 
	{	//we are rendering reflections
		///@todo: Have better flag to detect reflection pass
		const Bool modernFullMirror = TheWaterRenderObj && TheWaterRenderObj->isModernFullMirror();

		// Loop over all top-level RenderObjects in this scene. If the bounding sphere is not in front
		// of all the frustum planes, it is invisible.
		for (it.First(); !it.Is_Done(); it.Next()) {

			robj = it.Peek_Obj();

			draw=NULL;
			drawInfo = (DrawableInfo *)robj->Get_User_Data();
			if (drawInfo)
				draw=drawInfo->m_drawable;

			// The Modern mirror admits ordinary scene models, but the cursor and order feedback
			// are still UI even when their models live in the world scene.
			if (modernFullMirror && (robj == TheWaterRenderObj ||
				(draw && draw->isNoSaveForDraw()) ||
				(TheInGameUI && ((W3DInGameUI *)TheInGameUI)->isWorldSpaceUI(robj, draw))))
			{
				robj->Set_Visible(false);
				continue;
			}

			if( draw )
			{
				if (robj->Is_Force_Visible()) {
					robj->Set_Visible(true);
				} else {
					Bool hidden = modernFullMirror && (robj->Is_Hidden() || draw->isDrawableEffectivelyHidden() || draw->getFullyObscuredByShroud());
					robj->Set_Visible(!hidden && (modernFullMirror || seenInTheWater( draw )) && !camera->Cull_Sphere(robj->Get_Bounding_Sphere()));
				}
			}
			else
			{	//perform normal culling on non-drawables
				if (robj->Is_Force_Visible()) {
					robj->Set_Visible(true);
				} else {
					robj->Set_Visible(!camera->Cull_Sphere(robj->Get_Bounding_Sphere()));
				}
			}
		}
	}
	else
	{

		// Loop over all top-level RenderObjects in this scene. If the bounding sphere is not in front
		// of all the frustum planes, it is invisible.
		for (it.First(); !it.Is_Done(); it.Next()) {

			robj = it.Peek_Obj();

			if (robj->Is_Force_Visible()) {
				robj->Set_Visible(true);
			} else if (robj->Is_Hidden()) {
				robj->Set_Visible(false);
			} else {

				UnsignedByte isVisible = 0;
        

        //Cheater Foil
        isVisible |= (UnsignedByte)(camera->Cull_Sphere(robj->Get_Bounding_Sphere()) == FALSE);
        isVisible |= (UnsignedByte)(draw->isDrawableEffectivelyHidden());
        isVisible |= (draw->getFullyObscuredByShroudWithCheatSpy());
				robj->Set_VisibleWithCheatSpy(isVisible);
				if (robj->Is_VisibleWithCheatSpy())//this will clear for the bit set above
          
				{	//need to keep track of occluders and ocludees for subsequent code.
					drawInfo = (DrawableInfo *)robj->Get_User_Data();
					if (drawInfo && (draw=drawInfo->m_drawable) != NULL)
					{

//            now handled above in the cheater foil <<<<<<<<<<<<
//						if (draw->isDrawableEffectivelyHidden() || draw->getFullyObscuredByShroud())
//						{	robj->Set_Visible(false);
//							continue;
//						}
						//assume normal rendering.
						drawInfo->m_flags = DrawableInfo::ERF_IS_NORMAL;	//clear any rendering flags that may be in effect.


						if ((draw->getEffectiveOpacity() != 1.0f || wearsCloak(draw)) && m_translucentObjectsCount < viewListRoom(TheGlobalData->m_maxVisibleTranslucentObjects))
						{	drawInfo->m_flags |= DrawableInfo::ERF_IS_TRANSLUCENT;	//object is translucent
							m_translucentObjectsBuffer[m_translucentObjectsCount++] = robj;
						}
						if (behindBuildingMarkersEnabled() && TheGameLogic->getShowBehindBuildingMarkers())
						{
							//visible drawable. Check if it's either an occluder or occludee
							if (draw->isKindOf(KINDOF_STRUCTURE) && m_numPotentialOccluders < viewListRoom(TheGlobalData->m_maxVisibleOccluderObjects))
							{	//object which could occlude other objects that need to be visible.
								//Make sure this object is not translucent so it's not rendered twice (from m_potentialOccluders and m_translucentObjectsBuffer)
								// a bit test, not an exclusive or.  The two happen to agree today only
								// because m_flags is cleared to ERF_IS_NORMAL a few lines up and
								// ERF_IS_TRANSLUCENT is the one bit that can be set before this point;
								// the moment anything else sets a flag first, the xor says "not
								// translucent" for an object that is, and it gets drawn twice.
								if (!(drawInfo->m_flags & DrawableInfo::ERF_IS_TRANSLUCENT))
									m_potentialOccluders[m_numPotentialOccluders++]=robj;
								drawInfo->m_flags |= DrawableInfo::ERF_POTENTIAL_OCCLUDER;
							}
							else
							if (draw->getObjectForDraw().hasObject &&
									(draw->isKindOf(KINDOF_SCORE) || draw->isKindOf(KINDOF_SCORE_CREATE) || draw->isKindOf(KINDOF_SCORE_DESTROY) || draw->isKindOf(KINDOF_MP_COUNT_FOR_VICTORY)) &&
									draw->getObjectForDraw().safeOcclusionFrame <= currentFrame && m_numPotentialOccludees < viewListRoom(TheGlobalData->m_maxVisibleOccludeeObjects))
							{	//object which could be occluded but still needs to be visible.
								//We process transucent units twice (also in m_translucentObjectsBuffer) because we need to see them when occluded.
								m_potentialOccludees[m_numPotentialOccludees++]=robj;
								drawInfo->m_flags |= DrawableInfo::ERF_POTENTIAL_OCCLUDEE;
							}
							else
							if (drawInfo->m_flags == DrawableInfo::ERF_IS_NORMAL && m_numNonOccluderOrOccludee < viewListRoom(TheGlobalData->m_maxVisibleNonOccluderOrOccludeeObjects))
							{	//regular object with no custom effects but still needs to be delayed to get the occlusion feature to work correctly.
								//Make sure this object is not translucent so it's not rendered twice (from m_potentialOccluders and m_translucentObjectsBuffer)
								// a bit test, not an exclusive or.  The two happen to agree today only
								// because m_flags is cleared to ERF_IS_NORMAL a few lines up and
								// ERF_IS_TRANSLUCENT is the one bit that can be set before this point;
								// the moment anything else sets a flag first, the xor says "not
								// translucent" for an object that is, and it gets drawn twice.
								if (!(drawInfo->m_flags & DrawableInfo::ERF_IS_TRANSLUCENT))	//make sure not translucent
									m_nonOccludersOrOccludees[m_numNonOccluderOrOccludee++]=robj;
								drawInfo->m_flags |= DrawableInfo::ERF_IS_NON_OCCLUDER_OR_OCCLUDEE;
							}
						}


					}
				}

//				robj->Set_Visible(isVisible); //now handled above in the cheater foil
			}

			///@todo: We're not using LOD yet so I disabled this code. MW
			// Also, should check how multiple passes (reflections) get along
			// with the LOD manager - we're rendering double the load it thinks we are.
			// Prepare visible objects for LOD:
			//	if (robj->Is_Really_Visible()) {
			//			robj->Prepare_LOD(*camera);
			//		}
		}
	}

   Visibility_Checked = true;
}


 *
 */

