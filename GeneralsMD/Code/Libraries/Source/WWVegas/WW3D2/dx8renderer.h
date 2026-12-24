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
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

/***********************************************************************************************
 ***              C O N F I D E N T I A L  ---  W E S T W O O D  S T U D I O S               ***
 ***********************************************************************************************
 *                                                                                             *
 *                 Project Name : ww3d                                                         *
 *                                                                                             *
 *                     $Archive:: /Commando/Code/ww3d2/dx8renderer.h                          $*
 *                                                                                             *
 *              Original Author:: Jani Penttinen                                               *
 *                                                                                             *
 *                       Author : Kenny Mitchell                                               * 
 *                                                                                             * 
 *                     $Modtime:: 06/27/02 1:27p                                              $*
 *                                                                                             *
 *                    $Revision:: 29                                                          $*
 *                                                                                             *
 * 06/27/02 KM Changes to max texture stage caps																*
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */


#if defined(_MSC_VER)
#pragma once
#endif

#ifndef DX8_RENDERER_H
#define DX8_RENDERER_H

#if defined(_MSC_VER)
#include <intrin.h>		// (G283)
#endif
#include <vector>
#include "always.h"
#include "wwstring.h"
#include "simplevec.h"
#include "refcount.h"
#include "Vector.H"
#include "dx8list.h"
#include "shader.h"
#include "dx8wrapper.h"
#include "meshmatdesc.h"
#include "meshdrawer.h"

class IndexBufferClass;
class VertexBufferClass;
class DX8RenderTypeArrayClass;
class MeshClass;
class MeshModelClass;
class DX8PolygonRendererClass;
class Vertex_Split_Table;
class DX8FVFCategoryContainer;
class DecalMeshClass;
class MaterialPassClass;
class MatPassTaskClass;
class TextureClass;
class VertexMaterialClass;
class CameraClass;
class LightEnvironmentClass;

#define RECORD_RENDER(I,P) render_stats[I].count++; render_stats[I].polys+=P;

/* (G260) A mesh queued to be drawn with a texture category's textures, material and shader.  These were list nodes from a pool: six
	 thousand of them in a late picture, made one by one in the scene's walk, written to by the helpers that group them and thrown
	 away one by one by the walk that draws, which waited for each to come back from the helper's core.  Now a category keeps an array,
	 the helpers write their groups beside it (dx8renderer.cpp, _InstancedTaskGroups), and what is drawn is struck out. */
struct PolyRenderTask
{
	DX8PolygonRendererClass *	Renderer;
	MeshClass *						Mesh;				///< with a reference of the task's own; NULL once drawn
	unsigned							Number;			///< (G293) what its pixels put into the stencil, in a numbered flush
};

/**
** DX8TextureCategoryClass
** This class is used for each Material-Texture-Shader combination that is encountered during rendering.
** Each polygon_renderer that uses the same 'TextureCategory' will be linked to the 'TextureCategory' object.
** Then, all polygons will be rendered in 'TextureCategory' batches to reduce the number of stage changes
** (and most importantly, texture changes) that we cause in DX8.
*/
/* (G283) What is wanted a little later, asked of memory now: to be read, or to be written.  The walk of what is in view puts some five
	 thousand meshes into their categories' lists a picture and the drawing takes them out again, and each waited twice for a line that
	 a helper's core had written last. */
#if defined(_MSC_VER)
#define WW3D_FETCH_AHEAD( address )				_mm_prefetch( (const char *)(address), _MM_HINT_T0 )
#define WW3D_FETCH_AHEAD_TO_WRITE( address )	_m_prefetchw( (const volatile void *)(address) )
#else
#define WW3D_FETCH_AHEAD( address )				__builtin_prefetch( (const void *)(address), 0 )
#define WW3D_FETCH_AHEAD_TO_WRITE( address )	__builtin_prefetch( (const void *)(address), 1 )
#endif

class DX8TextureCategoryClass : public MultiListObjectClass
{
	int												pass;
	TextureClass *									textures[MeshMatDescClass::MAX_TEX_STAGES];
	ShaderClass										shader;
	VertexMaterialClass *						material;					
	DX8PolygonRendererList						PolygonRendererList;
	DX8FVFCategoryContainer*					container;	

	std::vector<PolyRenderTask>				render_tasks;				// (G260) queued for rendering as they came; drawn from the last to the first, the order of the list it was
	bool												ListedVisible;				// (G260) it stands in its container's visible list
	unsigned											InstancedGroupBase;		// (Multi-Core 30) the flush's number of this category's first instanced group
	unsigned											InstancedTaskBase;		// (G260) where its tasks' groups begin in _InstancedTaskGroups
	unsigned											InstancedTaskPass;		// (G260) ...and the flush they are for
	static bool											m_gForceMultiply;  // Forces opaque materials to use the multiply blend - pseudo transparent effect.  jba.

public:

	DX8TextureCategoryClass(DX8FVFCategoryContainer* container,TextureClass** textures, ShaderClass shd, VertexMaterialClass* mat,int pass);
	~DX8TextureCategoryClass();

	void									Add_Render_Task(DX8PolygonRendererClass * p_renderer,MeshClass * p_mesh);

	void									Render(void);
	// (G99a) the task and the skins queued right after it that light and draw the same, as one draw; false
	// (nothing drawn) when no such run of two or more starts here
	bool									Draw_Skin_Run(int index);
	// (G264) Render's set-up, put off until something is drawn the whole way
	void									Stand_Up(VertexMaterialClass * vmaterial,ShaderClass & theShader);
	// (Multi-Core 15) Group the queued tasks that can be drawn instanced, at the start of a flush
	// (dx8renderer.cpp, Prepare_Instanced_Draws); Render draws each group as one.  (Multi-Core 18) A job
	// on the helpers: work_index is the category's place in the flush's list, which holds its slices.
	void									Collect_Instanced_Groups(unsigned work_index);
	void									Set_Instanced_Groups(unsigned pass_number,unsigned group_base,unsigned task_base)		// (Multi-Core 30)
	{
		InstancedTaskPass = pass_number;
		InstancedGroupBase = group_base;
		InstancedTaskBase = task_base;
	}
	unsigned								Get_Render_Task_Count(void) const { return (unsigned)render_tasks.size(); }
	// (G283) for Add_Render_Task a little later: first where the list is, then, that being here, where its next entry goes
	void									Fetch_Task_List(void) const { WW3D_FETCH_AHEAD_TO_WRITE(&render_tasks); }
	void									Fetch_Task_Room(void) const { if (!render_tasks.empty()) WW3D_FETCH_AHEAD_TO_WRITE(render_tasks.data() + render_tasks.size()); }
	void									Set_Listed_Visible(bool listed) { ListedVisible = listed; }		// (G260)

	TextureClass *						Peek_Texture(int stage)	{ return textures[stage]; }
	const VertexMaterialClass *	Peek_Material() { return material; }	
	ShaderClass							Get_Shader() { return shader; }

	DX8PolygonRendererList&			Get_Polygon_Renderer_List() { return PolygonRendererList; }

	unsigned Add_Mesh(
		Vertex_Split_Table& split_buffer,
		unsigned vertex_offset,
		unsigned index_offset,
		IndexBufferClass* index_buffer,
		unsigned pass);
	void Log(bool only_visible);

	void Remove_Polygon_Renderer(DX8PolygonRendererClass* p_renderer);
	void Add_Polygon_Renderer(DX8PolygonRendererClass* p_renderer,DX8PolygonRendererClass* add_after_this=NULL);
	

	DX8FVFCategoryContainer * Get_Container(void) { return container; }

	// Force multiply blend on all objects inserted from now on. (Doesn't affect the objects that are already in the lists)
	static void						SetForceMultiply(bool multiply) { m_gForceMultiply=multiply; }
	static bool						Is_Force_Multiply() { return m_gForceMultiply; }

	// (G308) The drawer's (meshdrawer.h): what it knows of the category, and a draw of its clusters with everything set as Render sets it
	// for mesh, which is of this category and lit from its environment; the textures come from the shelves.  scrolled: each task brings
	// its own scroll and opacity.
	DrawerCategory				Drawer;
	int										Get_Pass() const { return pass; }
	bool									Draw_Pulled(LightEnvironmentClass * lighting, bool scrolled, int faded_reference, unsigned first_cluster, unsigned clusters, const unsigned shelves[2], unsigned stages);
	enum { ALPHA_REFERENCE = 0x60 };		///< what the pixels' alpha is tested against, where nothing fades

};

// ----------------------------------------------------------------------------

/**
** DX8FVFCategoryContainer
*/

class DX8FVFCategoryContainer : public MultiListObjectClass
{
public:
	enum {
		MAX_PASSES=4
	};
protected:

	TextureCategoryList									texture_category_list[MAX_PASSES];
	TextureCategoryList									visible_texture_category_list[MAX_PASSES];
	
	MatPassTaskClass *									visible_matpass_head;
	MatPassTaskClass *									visible_matpass_tail;
	
	IndexBufferClass *									index_buffer;
	int														used_indices;
	unsigned													FVF;
	unsigned													passes;
	unsigned													uv_coordinate_channels;
	bool														sorting;
	bool														AnythingToRender;
	bool														AnyDelayedPassesToRender;

	void Generate_Texture_Categories(Vertex_Split_Table& split_table,unsigned vertex_offset);
	void Insert_To_Texture_Category(
		Vertex_Split_Table& split_table,
		TextureClass** textures,
		VertexMaterialClass* mat,
		ShaderClass shader,
		int pass,
		unsigned vertex_offset);

	inline bool Anything_To_Render()					{ return AnythingToRender; }
	inline bool Any_Delayed_Passes_To_Render()	{ return AnyDelayedPassesToRender; }

	void Render_Procedural_Material_Passes(void);

	DX8TextureCategoryClass* Find_Matching_Texture_Category(
		TextureClass* texture,
		unsigned pass,
		unsigned stage,
		DX8TextureCategoryClass* ref_category);

	DX8TextureCategoryClass* Find_Matching_Texture_Category(
		VertexMaterialClass* vmat,
		unsigned pass,		
		DX8TextureCategoryClass* ref_category);

public:
	
	DX8FVFCategoryContainer(unsigned FVF,bool sorting);
	virtual ~DX8FVFCategoryContainer();

	static unsigned Define_FVF(MeshModelClass* mmc,bool enable_lighting);
	bool Is_Sorting() const { return sorting; }
	unsigned FlushOrder;							///< (G320) its turn in DX8MeshRendererClass::Flush (Number_Containers)
	virtual bool Is_Rigid() const { return false; }		///< (G308) a DX8RigidFVFCategoryContainer
	/// (G99a) the index buffer its texture categories draw from (DX8TextureCategoryClass::Draw_Skin_Run)
	IndexBufferClass * Peek_Index_Buffer(void) { return index_buffer; }

	// (Multi-Core 15) Each visible texture category's instanced groups, when anything is to be drawn
	// (dx8renderer.cpp, Prepare_Instanced_Draws).
	void Collect_Instanced_Groups(void);

	void Change_Polygon_Renderer_Texture(
		DX8PolygonRendererList& polygon_renderer_list,
		TextureClass* texture,
		TextureClass* new_texture,
		unsigned pass,
		unsigned stage);

	void Change_Polygon_Renderer_Material(
		DX8PolygonRendererList& polygon_renderer_list,
		VertexMaterialClass* vmat,
		VertexMaterialClass* new_vmat,
		unsigned pass);

	void Remove_Texture_Category(DX8TextureCategoryClass* tex_category);

	virtual void Render(void)=0;
	virtual void Add_Mesh(MeshModelClass* mmc)=0;
	virtual void Log(bool only_visible)=0;
	virtual bool Check_If_Mesh_Fits(MeshModelClass* mmc)=0;

	inline unsigned Get_FVF() const { return FVF; }
	IndexBufferClass * Peek_Index_Buffer() const { return index_buffer; }

	inline void Add_Visible_Texture_Category(DX8TextureCategoryClass * tex_category,int pass) 
	{
		WWASSERT(pass<MAX_PASSES);
		WWASSERT(tex_category != NULL);
		WWASSERT(texture_category_list[pass].Contains(tex_category));
		visible_texture_category_list[pass].Add(tex_category);
		AnythingToRender=true;
	}

	/*
	** Material pass rendering.  The following two functions allow procedural material passes
	** to be applied to meshes in this FVF category.  In certain cases, the game will *only* render
	** the procedural pass and not the base materials for the mesh.  When this happens there can
	** be rendering errors unless these procedural passes are rendered after all of the meshes in 
	** the scene.  The virtual method Add_Delayed_Material_Pass is used in this case.  
	*/
	void Add_Visible_Material_Pass(MaterialPassClass * pass,MeshClass * mesh);
	virtual void Add_Delayed_Visible_Material_Pass(MaterialPassClass * pass, MeshClass * mesh) = 0;
	virtual void Render_Delayed_Procedural_Material_Passes(void) = 0;
};


/**
** DX8RigidFVFCategoryContainer
** This is an FVFCategoryContainer for rigid (non-skin) meshes
*/
class DX8RigidFVFCategoryContainer : public DX8FVFCategoryContainer
{
public:
	DX8RigidFVFCategoryContainer(unsigned FVF,bool sorting);
	~DX8RigidFVFCategoryContainer();

	void Add_Mesh(MeshModelClass* mmc);
	void Log(bool only_visible);
	bool Check_If_Mesh_Fits(MeshModelClass* mmc);

	void Render(void);	// Generic render function

	/* 
	** This method adds a material pass which must be rendered after all of the other rendering is complete. 
	** This is needed whenever a mesh turns off its base passes and renders a translucent pass on its geometry.
	*/
	virtual void Add_Delayed_Visible_Material_Pass(MaterialPassClass * pass, MeshClass * mesh);
	virtual void Render_Delayed_Procedural_Material_Passes(void);

	VertexBufferClass * Peek_Vertex_Buffer() const { return vertex_buffer; }
	virtual bool Is_Rigid() const { return true; }		///< (G308)

protected:


	VertexBufferClass *	vertex_buffer;
	int						used_vertices;

	MatPassTaskClass *	delayed_matpass_head;
	MatPassTaskClass *	delayed_matpass_tail;

};


/**
** DX8SkinFVFCategoryContainer
** This is an FVFCategoryContainer for skin meshes
*/
class DX8SkinFVFCategoryContainer: public DX8FVFCategoryContainer
{
public:
	DX8SkinFVFCategoryContainer(bool sorting);
	~DX8SkinFVFCategoryContainer();

	void Render(void);
	void Add_Mesh(MeshModelClass* mmc);
	void Log(bool only_visible);
	bool Check_If_Mesh_Fits(MeshModelClass* mmc);

	void Add_Visible_Skin(MeshClass * mesh);

	/* 
	** Since skins are already rendered after the rigid meshes, the Add_Delayed_Material_Pass function simply
	** routes into the Add_Visible_Material_Pass method and no extra overhead is added.
	*/
	virtual void Add_Delayed_Visible_Material_Pass(MaterialPassClass * pass, MeshClass * mesh) { Add_Visible_Material_Pass(pass,mesh); }
	virtual void Render_Delayed_Procedural_Material_Passes(void) { }

private:

	void Reset();
 	void clearVisibleSkinList();

	unsigned int								VisibleVertexCount;
	MeshClass *									VisibleSkinHead;
	MeshClass *									VisibleSkinTail;

};



/**
** DX8MeshRendererClass
** This object is controller for the entire DX8 mesh rendering system.  It organizes mesh
** fragments into groups based on FVF, texture, and material.  During rendering, a list of 
** the visible mesh fragments is composed and rendered.  There is a global instance of this
** class called TheDX8MeshRenderer that should be used for all mesh rendering.
*/
class DX8MeshRendererClass
{
public:
	DX8MeshRendererClass();
	~DX8MeshRendererClass();

	void						Init();
	void						Shutdown();

	void						Flush();
	/* (G264) The flushes from Begin to End differ in the stencil's reference alone: what the first of a class of texture categories
		 bound in one of them (dx8renderer.cpp, LikeClass) holds for the next.  Outside them every flush starts anew. */
	void					Number_Containers(void);
	void					Begin_Like_Flushes(void);
	void					End_Like_Flushes(void);
	/* (G293) From Begin to End every mesh that is queued keeps the number set last, and its draws put that into the stencil: so what
		 differs in the number alone goes out in one flush. */
	void					Begin_Numbered_Flush(void);
	void					Set_Flush_Number(unsigned number);
	void					End_Numbered_Flush(void);
	void						Clear_Pending_Delete_Lists();

	void						Log_Statistics_String(bool only_visible);
	static void				Request_Log_Statistics();

	void						Register_Mesh_Type(MeshModelClass* mmc);
	void						Unregister_Mesh_Type(MeshModelClass* mmc);
	void						Set_Camera(CameraClass* cam) { camera=cam; }
	CameraClass *			Peek_Camera(void)	{ return camera; }
	void						Add_To_Render_List(DecalMeshClass * decalmesh);

	// Enable or disable lighting on all objects inserted from now on. (Doesn't affect the objects that are already in the lists)
	void						Enable_Lighting(bool enable) { enable_lighting=enable; }

	// This should be called at the beginning of a game or menu or after a major modifications to the scene...
	void						Invalidate(bool shutdown=false);	// Added flag so it doesn't allocate more mem when shutting down. -MW

	/* The sun's depth pass on Direct3D 11 (MeshClass::Shadow_Lean_Casters).  Add_Shadow_Caster takes
		 an opaque mesh's base pass (rigid, alpha tested or a skin, which is skinned on the GPU) for an
		 instanced depth-only draw and answers true, or answers false having taken nothing, and the
		 mesh goes to its texture categories as before; a skin with material passes to draw stays
		 there.  Flush_Shadow_Casters draws what was taken, sorted so each piece of each model is one
		 draw however many of it stand in the sun's box; it runs before Flush.  The counts are the
		 pass's, zeroed by Reset_Shadow_Caster_Counts: draws and instances of each kind, and the
		 meshes left to the old way by the first reason each failed on. */
	enum ShadowOldReason
	{
		SHADOW_OLD_SORTED,
		SHADOW_OLD_CAMERA_FACING,
		SHADOW_OLD_DRAW_EFFECT,
		SHADOW_OLD_FADING,
		SHADOW_OLD_DEBUG,
		SHADOW_OLD_STREAMING,
		SHADOW_OLD_SKIN_PASSES,
		SHADOW_OLD_BLENDED,
		SHADOW_OLD_ALPHA_TEST,
		SHADOW_OLD_SKIN_ALPHA_TEST,
		SHADOW_OLD_FORMAT,
		SHADOW_OLD_NO_BASE_PASS,
		SHADOW_OLD_REFUSED,
		SHADOW_OLD_REASON_COUNT
	};
	bool						Add_Shadow_Caster(MeshClass * mesh, bool has_material_passes);
	void						Flush_Shadow_Casters();
	static void				Reset_Shadow_Caster_Counts();
	static const char *	Shadow_Old_Reason_Name(int reason);
	static int				Shadow_Lean_Draws;
	static int				Shadow_Lean_Instances;
	static int				Shadow_Lean_Alpha_Tested;
	static int				Shadow_Lean_Skinned;
	static int				Shadow_Old_Meshes[SHADOW_OLD_REASON_COUNT];

protected:

	void Render_Decal_Meshes(void);

	bool													enable_lighting;
	CameraClass *										camera;

	SimpleDynVecClass<FVFCategoryList *>		texture_category_container_lists_rigid;
	FVFCategoryList *									texture_category_container_list_skin;

	DecalMeshClass *									visible_decal_meshes;


};

extern DX8MeshRendererClass TheDX8MeshRenderer;

/* (G99d, logging only) the replay profile's view of the meshes still drawn one at a time (dx8renderer.cpp;
	 GameEngine.cpp keeps its own copy of these numbers) */
enum
{
	DX8_DRAW_NAMES_NO_INSTANCING,
	DX8_DRAW_NAMES_BLENDED,
	DX8_DRAW_NAMES_ALONE,
	DX8_DRAW_NAMES_MESH_KIND,
	DX8_DRAW_NAMES_UNIQUE_PIECE,
	DX8_DRAW_NAMES_UNIQUE_LIGHT,
	DX8_DRAW_NAMES_FADE,
	DX8_DRAW_NAMES_MATERIAL,
	DX8_DRAW_NAMES_SORTED,
	DX8_DRAW_NAMES_INSTANCED,
	DX8_DRAW_NAME_CLASSES
};
enum
{
	DX8_NO_INSTANCING_OFF,
	DX8_NO_INSTANCING_D3D9,
	DX8_NO_INSTANCING_SUN,
	DX8_NO_INSTANCING_NONE_TWICE,
	DX8_NO_INSTANCING_AFTER,
	DX8_NO_INSTANCING_WHYS
};
enum { DX8_DRAW_FLUSH_SLOTS = 16 };

// (2026-11-25) An instanced draw's light key (dx8renderer.cpp), made for a lighting once: its size, and
// the key itself into that many bytes (false: a lighting no key stands for).  LightEnvironmentClass::
// Set_Instanced_Key keeps it with the lighting.
unsigned DX8_Instanced_Light_Key_Bytes(void);
bool DX8_Make_Instanced_Light_Key(const LightEnvironmentClass & lenv, void * key, unsigned long long & key_hash);

#endif
