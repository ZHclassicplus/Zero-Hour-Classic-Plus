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

/***********************************************************************************************
 ***              C O N F I D E N T I A L  ---  W E S T W O O D  S T U D I O S               ***
 ***********************************************************************************************
 *                                                                                             *
 *                 Project Name : ww3d                                                         *
 *                                                                                             *
 *                     $Archive:: /Commando/Code/ww3d2/sortingrenderer.cpp                    $*
 *                                                                                             *
 *              Original Author:: Greg Hjelstrom                                               *
 *                                                                                             *
 *                       Author : Kenny Mitchell                                               * 
 *                                                                                             * 
 *                     $Modtime:: 06/27/02 1:27p                                              $*
 *                                                                                             *
 *                    $Revision:: 2                                                           $*
 *                                                                                             *
 * 06/26/02 KM Matrix name change to avoid MAX conflicts                                       *
 * 06/27/02 KM Changes to max texture stage caps																*
 *---------------------------------------------------------------------------------------------*
 * Functions:                                                                                  *
 * - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - - */

#include "Platform/SunShadow.h"
#include "sortingrenderer.h"
#include "dx8vertexbuffer.h"
#include "dx8indexbuffer.h"
#include "dx8wrapper.h"
#include "vertmaterial.h"
#include "texture.h"
#include <d3d9.h>
#include "d3dx9math.h"
#include "statistics.h"
#include <wwprofile.h>
#include <algorithm>
#include <vector>
#include "Lib/Clock.h"		// Clock_Ticks: QueryPerformanceCounter on Windows, a monotonic clock elsewhere
#include "dx11runtime.h"
#include "ffshader.h"			// (G336) the number the pool's program goes by
#include "mapper.h"
#include "texturefilter.h"
#include "ww3d.h"
#include "dx8renderer.h"			// (G409)
#include "dx8polygonrenderer.h"
#include "lightenvironment.h"
#include "mesh.h"

#ifdef _INTERNAL
// for occasional debugging...
// #pragma optimize("", off)
// #pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

bool SortingRendererClass::_EnableTriangleDraw=true;
static unsigned DEFAULT_SORTING_POLY_COUNT = 16384;	// (count * 3) must be less than 65536
static unsigned DEFAULT_SORTING_VERTEX_COUNT = 32768;	// count must be less than 65536

void SortingRendererClass::SetMinVertexBufferSize( unsigned val )
{
	DEFAULT_SORTING_VERTEX_COUNT = val;
	DEFAULT_SORTING_POLY_COUNT = val/2;	//typically have 2:1 vertex:triangle ratio.
}

struct ShortVectorIStruct
{
	unsigned short i;
	unsigned short j;
	unsigned short k;
};

struct TempIndexStruct
{
	ShortVectorIStruct tri;
	unsigned short idx;
	float z;
};

// ----------------------------------------------------------------------------
// The pool's entries in depth order, nearest last, as three passes of eleven bits over each depth's
// sort key.  The quicksort that was here was a fifth of a hundred-thousand-particle frame on its
// own, two hundred thousand triangles compared several million times.  This touches each entry four
// times.  It is stable, so entries at exactly the same depth keep the order they were pooled in; the
// quicksort left those in whatever order partitioning did.  Returns whichever of the two arrays
// holds the result.

static const unsigned DEPTH_RADIX_BITS=11;
static const unsigned DEPTH_RADIX_BUCKETS=1<<DEPTH_RADIX_BITS;
static const unsigned DEPTH_RADIX_PASSES=3;

static TempIndexStruct* Sort_By_Depth(TempIndexStruct* items,TempIndexStruct* scratch,unsigned count)
{
	static unsigned histogram[DEPTH_RADIX_PASSES][DEPTH_RADIX_BUCKETS];
	memset(histogram,0,sizeof(histogram));
	for (unsigned i=0;i<count;++i) {
		const unsigned key=SortingRendererClass::_Depth_Sort_Key(items[i].z);
		for (unsigned pass=0;pass<DEPTH_RADIX_PASSES;++pass) {
			++histogram[pass][(key>>(pass*DEPTH_RADIX_BITS))&(DEPTH_RADIX_BUCKETS-1)];
		}
	}

	TempIndexStruct* from=items;
	TempIndexStruct* to=scratch;
	for (unsigned pass=0;pass<DEPTH_RADIX_PASSES;++pass) {
		unsigned* buckets=histogram[pass];
		unsigned offset=0;
		for (unsigned b=0;b<DEPTH_RADIX_BUCKETS;++b) {
			const unsigned in_bucket=buckets[b];
			buckets[b]=offset;
			offset+=in_bucket;
		}

		const unsigned shift=pass*DEPTH_RADIX_BITS;
		for (unsigned i=0;i<count;++i) {
			const unsigned key=SortingRendererClass::_Depth_Sort_Key(from[i].z);
			to[buckets[(key>>shift)&(DEPTH_RADIX_BUCKETS-1)]++]=from[i];
		}

		TempIndexStruct* swap=from;
		from=to;
		to=swap;
	}
	return from;
}

// ----------------------------------------------------------------------------

class SortingNodeStruct : public DLNodeClass<SortingNodeStruct>
{
	W3DMPO_GLUE(SortingNodeStruct)

public:
	RenderStateStruct sorting_state;
	bool excludeSunReceivers;
	SunShadow::CasterEffect casterEffect;

	SphereClass bounding_sphere;

	Vector3 transformed_center;
	unsigned short start_index;			// First index used in the ib
	unsigned short polygon_count;			// Polygon count to process (3 indices = one polygon)
	unsigned short min_vertex_index;		// First index used in the vb
	unsigned short vertex_count;			// Number of vertices used in vb
	bool quads;									// four vertices a quad, in order from min_vertex_index; the ib is not read
	bool glow;									// the normals hold a fire's glow (Insert_Quads)
	bool fire;									// a fire system's quads, age and seed in v2 (Insert_Quads)
	bool emissive;							// an Emissive system's quads: no shadow, no smoke shade (Insert_Quads)
	bool hard_edge;							// quads with no soft particle fade, a mine's flare (Insert_Quads)
	// The object's Direct3D 11 look (RTS3DScene::renderOneObject) as the mesh renderer had it set
	// when a sorted mesh queued its triangles; its draws come later, after the look is put back.
	unsigned draw_effect;
	float draw_effect_parameters[4];

	bool ahead;									// (G409) one of ahead_nodes: it holds no references and goes back to no list
	bool own_ambient;						// (G409) ambient holds what is around it: the device's own is that of whatever was lit last
	unsigned ambient;
	unsigned after;							// (G412) so many of the systems of a pool put together beside the picture had come before it
};

static unsigned begun_passed;			// (G412)

// Whether two nodes are drawn in the same look; the numbers differ per object.
static bool Same_Draw_Effect(const SortingNodeStruct* a,const SortingNodeStruct* b)
{
	return a->draw_effect==b->draw_effect
		&& (a->draw_effect==0 || memcmp(a->draw_effect_parameters,b->draw_effect_parameters,sizeof(a->draw_effect_parameters))==0);
}

static void No_Draw_Effect(SortingNodeStruct* state)
{
	state->draw_effect=0;
	state->draw_effect_parameters[0]=state->draw_effect_parameters[1]=0.0f;
	state->draw_effect_parameters[2]=state->draw_effect_parameters[3]=0.0f;
}

static DLListClass<SortingNodeStruct> sorted_list;
// Nodes that arrive with no bounding sphere have nothing to sort by; they wait here and go into
// the sorted list in one piece at flush time, instead of each walking it looking for a place.
static DLListClass<SortingNodeStruct> unsorted_list;
static DLListClass<SortingNodeStruct> clean_list;
static unsigned total_sorting_vertices;

// (Multi-Core 18) A node with a bounding sphere used to walk sorted_list from its head on arrival,
// to stand in front of the first node farther away than it, behind every node as near or nearer:
// a frame's thousands of translucent meshes and particle systems each walked half the list, on the
// main thread.  Now they wait here in the order they arrived, and the list is settled once, when it
// is read.  Walking in one at a time leaves the list deepest first, nodes at one depth in the order
// they came (minus nought and nought are one depth to that compare), which is exactly the order of a
// sort by depth that breaks ties by arrival; that is what Settle_Sorted_List does.  A depth that is
// not a number passes every compare false and so stands wherever its arrival left it, which no sort
// gives, so a list with one in it is walked in the old way, node by node, in the order they came.
static std::vector<SortingNodeStruct*> pending_sorted;
// "8:0" in a replay profile: each node walks in on arrival, as before, for comparison.
bool SortingRenderer_DeferredPlacement = true;
struct PendingDepth
{
	float z;
	unsigned order;	// the list's nodes first, in list order, then the pending ones as they came
};
static std::vector<PendingDepth> pending_depths;
static std::vector<SortingNodeStruct*> settle_nodes;

static void Walk_Into_Sorted_List(SortingNodeStruct* state)
{
	SortingNodeStruct* node=sorted_list.Head();
	while (node) {
		if (state->transformed_center.Z>node->transformed_center.Z) {
			if (sorted_list.Head()==sorted_list.Tail())
				sorted_list.Add_Head(state);
			else
				state->Insert_Before(node);
			break;
		}
		node=node->Succ();
	}
	if (!node) sorted_list.Add_Tail(state);
}

static void Settle_Sorted_List()
{
	if (pending_sorted.empty()) return;

	settle_nodes.clear();
	bool any_nan=false;
	for (SortingNodeStruct* node=sorted_list.Head();node;node=node->Succ()) {
		any_nan|=!(node->transformed_center.Z==node->transformed_center.Z);
		settle_nodes.push_back(node);
	}
	for (size_t i=0;i<pending_sorted.size();++i) {
		const float z=pending_sorted[i]->transformed_center.Z;
		any_nan|=!(z==z);
	}

	if (any_nan) {
		for (size_t i=0;i<pending_sorted.size();++i) {
			Walk_Into_Sorted_List(pending_sorted[i]);
		}
		pending_sorted.clear();
		return;
	}

	settle_nodes.insert(settle_nodes.end(),pending_sorted.begin(),pending_sorted.end());
	pending_sorted.clear();
	pending_depths.resize(settle_nodes.size());
	for (size_t i=0;i<settle_nodes.size();++i) {
		pending_depths[i].z=settle_nodes[i]->transformed_center.Z;
		pending_depths[i].order=(unsigned)i;
	}
	struct Deeper {
		bool operator()(const PendingDepth& a,const PendingDepth& b) const {
			if (a.z>b.z) return true;
			if (b.z>a.z) return false;
			return a.order<b.order;
		}
	};
	std::sort(pending_depths.begin(),pending_depths.end(),Deeper());
	while (SortingNodeStruct* node=sorted_list.Head()) {
		node->Remove();
	}
	for (size_t i=0;i<pending_depths.size();++i) {
		sorted_list.Add_Tail(settle_nodes[pending_depths[i].order]);
	}
}

static SortingNodeStruct* Get_Sorting_Struct()
{

	SortingNodeStruct* state=clean_list.Head();
	if (state) {
		state->Remove();
		state->after=begun_passed;			// (G412)
		return state;
	}
	state=W3DNEW SortingNodeStruct();
	state->ahead=false;
	state->own_ambient=false;
	state->after=begun_passed;
	return state;
}

// ----------------------------------------------------------------------------
//
// (G409) The models' see-through pieces, laid by while the walk of the scene is planned.  With a whole map of sixty-four players in view there
// are some eighteen hundred, a lamp, a beam or a pane each, and the main thread set the wrapper up for every one of them so that the node
// could copy the wrapper's state out again: more than a millisecond of the picture.
//
// ----------------------------------------------------------------------------

static std::vector<SortingNodeStruct*> ahead_nodes;		// made once and kept
static unsigned ahead_count;
static Matrix4x4 ahead_view;
static void (*ahead_wait)(void)=NULL;									// not NULL: they are waited for

void SortingRendererClass::Open_Ahead(unsigned count,const float* view)
{
	enum { AHEAD_A_PIECE=256 };
	while (ahead_nodes.size()<count) {
		// not from the pool the other nodes come from, which is the main thread's
		SortingNodeStruct* made=static_cast<SortingNodeStruct*>(malloc(sizeof(SortingNodeStruct)*AHEAD_A_PIECE));
		for (int index=0;index<AHEAD_A_PIECE;++index) {
			ahead_nodes.push_back(::new(static_cast<void*>(made+index)) SortingNodeStruct());
		}
	}
	ahead_count=count;
	memcpy(&ahead_view,view,sizeof(ahead_view));
}

void SortingRendererClass::Stand_Ahead(unsigned number,const AheadPiece& piece)
{
	SortingNodeStruct* node=ahead_nodes[number];
	RenderStateStruct& state=node->sorting_state;
	DX8TextureCategoryClass* category=piece.Renderer->Get_Texture_Category();
	DX8RigidFVFCategoryContainer* container=static_cast<DX8RigidFVFCategoryContainer*>(category->Get_Container());

	// DX8TextureCategoryClass::Stand_Up
	state.shader=category->Get_Shader();
	state.material=const_cast<VertexMaterialClass*>(category->Peek_Material());
	for (int stage=0;stage<MAX_TEXTURE_STAGES;++stage) {
		state.Textures[stage]=stage<MeshMatDescClass::MAX_TEX_STAGES ? category->Peek_Texture(stage) : NULL;
	}
	// DX8Wrapper::Set_Light_Environment
	const int lights=piece.Lighting->Get_Light_Count();
	for (int light=0;light<4;++light) {
		state.LightEnable[light]=light<lights;
		if (light<lights) {
			DX8Wrapper::Make_Environment_Light(*piece.Lighting,light,state.Lights[light]);
		}
	}
	node->own_ambient=true;
	node->ambient=DX8Wrapper::Convert_Color(piece.Lighting->Get_Equivalent_Ambient(),0.0f);
	if (piece.Mesh->Is_Transform_Identity_No_Validity_Check()) {
		state.world.Make_Identity();
	}
	else {
		state.world=Matrix4x4(piece.Mesh->Get_Transform_No_Validity_Check()).Transpose();
	}
	state.view=ahead_view;
	// DX8RigidFVFCategoryContainer::Render
	for (int stream=0;stream<MAX_VERTEX_STREAMS;++stream) {
		state.vertex_buffers[stream]=NULL;
		state.vertex_buffer_types[stream]=BUFFER_TYPE_INVALID;
	}
	state.vertex_buffers[0]=container->Peek_Vertex_Buffer();
	state.vertex_buffer_types[0]=state.vertex_buffers[0]->Type();
	state.index_buffer=container->Peek_Index_Buffer();
	state.index_buffer_type=state.index_buffer->Type();
	state.vba_offset=0;
	state.vba_count=0;
	state.iba_offset=0;
	state.index_base_offset=0;			// (MeshDrawerClass::Take_Sorted)

	node->excludeSunReceivers=false;
	node->casterEffect=SunShadow::CasterEffect();
	node->bounding_sphere=piece.Mesh->Get_Bounding_Sphere();
	node->start_index=(unsigned short)piece.Renderer->Get_Index_Offset();
	node->polygon_count=(unsigned short)(piece.Renderer->Get_Index_Count()/3);
	node->min_vertex_index=(unsigned short)piece.Renderer->Get_Min_Vertex_Index();
	node->vertex_count=(unsigned short)piece.Renderer->Get_Vertex_Index_Range();
	node->quads=false;
	node->glow=false;
	node->fire=false;
	node->emissive=false;
	node->hard_edge=false;
	node->ahead=true;
	node->after=0;
	No_Draw_Effect(node);

	// as Insert_Triangles finds it
	const D3DXMATRIX stands=(D3DXMATRIX&)state.world*(D3DXMATRIX&)state.view;
	D3DXVECTOR4 centre;
	D3DXVec3Transform(&centre,&(D3DXVECTOR3&)node->bounding_sphere.Center,&stands);
	node->transformed_center=Vector3(centre[0],centre[1],centre[2]);
}

void SortingRendererClass::Expect_Ahead(void (*wait)(void))
{
	ahead_wait=wait;
}

/// they came before everything the main thread has given since
static void Take_Ahead()
{
	if (ahead_wait==NULL || ShaderClass::Is_Backface_Culling_Inverted()) return;		// (G412) a water's mirror is drawn in between: they are not its
	void (*const wait)(void)=ahead_wait;
	ahead_wait=NULL;
	wait();
	static std::vector<SortingNodeStruct*> taken;
	taken.clear();
	for (unsigned index=0;index<ahead_count;++index) {
		SortingNodeStruct* node=ahead_nodes[index];
		if (node->bounding_sphere.Radius<=0.0f) {
			unsorted_list.Add_Tail(node);
		}
		else {
			taken.push_back(node);
		}
	}
	ahead_count=0;
	taken.insert(taken.end(),pending_sorted.begin(),pending_sorted.end());
	pending_sorted.swap(taken);
}

// ----------------------------------------------------------------------------
//
// Temporary arrays for the sorting system
//
// ----------------------------------------------------------------------------

static TempIndexStruct* temp_index_array;
static TempIndexStruct* temp_sort_scratch_array;	// the radix sort's second buffer, always the same size
static unsigned temp_index_array_count;

static TempIndexStruct* Get_Temp_Index_Array(unsigned count)
{
	if (count < DEFAULT_SORTING_POLY_COUNT)
		count = DEFAULT_SORTING_POLY_COUNT;
	if (count>temp_index_array_count) {
		delete[] temp_index_array;
		delete[] temp_sort_scratch_array;
		temp_index_array=W3DNEWARRAY TempIndexStruct[count];
		temp_sort_scratch_array=W3DNEWARRAY TempIndexStruct[count];
		temp_index_array_count=count;
	}
	return temp_index_array;
}

// ----------------------------------------------------------------------------
//
// Insert triangles to the sorting system.
//
// ----------------------------------------------------------------------------

void SortingRendererClass::Insert_Triangles(
	const SphereClass& bounding_sphere,
	unsigned short start_index, 
	unsigned short polygon_count,
	unsigned short min_vertex_index,
	unsigned short vertex_count)
{
	if (!WW3D::Is_Sorting_Enabled()) {
		DX8Wrapper::Draw_Triangles(start_index,polygon_count,min_vertex_index,vertex_count);
		return;
	}

	SNAPSHOT_SAY(("SortingRenderer::Insert(start_i: %d, polygons : %d, min_vi: %d, vertex_count: %d)\n",
		start_index,polygon_count,min_vertex_index,vertex_count));


	DX8_RECORD_SORTING_RENDER(polygon_count,vertex_count);

	SortingNodeStruct* state=Get_Sorting_Struct();

	DX8Wrapper::Get_Render_State(state->sorting_state);
	state->excludeSunReceivers = SunShadow::ReceiversExcluded(DX8Wrapper::_Get_D3D_Device());
	state->casterEffect = SunShadow::GetCasterEffect(DX8Wrapper::_Get_D3D_Device());

 	WWASSERT(
		((state->sorting_state.index_buffer_type==BUFFER_TYPE_SORTING || state->sorting_state.index_buffer_type==BUFFER_TYPE_DYNAMIC_SORTING) &&
		(state->sorting_state.vertex_buffer_types[0]==BUFFER_TYPE_SORTING || state->sorting_state.vertex_buffer_types[0]==BUFFER_TYPE_DYNAMIC_SORTING)));


	state->bounding_sphere=bounding_sphere;
	state->start_index=start_index;
	state->polygon_count=polygon_count;
	state->min_vertex_index=min_vertex_index;
	state->vertex_count=vertex_count;
	state->quads=false;
	state->glow=false;
	state->fire=false;
	state->emissive=false;
	state->hard_edge=false;
	state->draw_effect=Direct3D11_Requested_Draw_Effect(state->draw_effect_parameters);

	SortingVertexBufferClass* vertex_buffer=static_cast<SortingVertexBufferClass*>(state->sorting_state.vertex_buffers[0]);
	WWASSERT(vertex_buffer);
	WWASSERT(state->vertex_count<=vertex_buffer->Get_Vertex_Count());

	if (state->bounding_sphere.Radius <= 0.0f) {
		// Nothing to sort by, so do not pay the walk down the list looking for a place.
		state->transformed_center=Vector3(0.0f,0.0f,0.0f);
		unsorted_list.Add_Tail(state);
	}
	else {
	D3DXMATRIX mtx=(D3DXMATRIX&)state->sorting_state.world*(D3DXMATRIX&)state->sorting_state.view;
	D3DXVECTOR3 vec=(D3DXVECTOR3&)state->bounding_sphere.Center;
	D3DXVECTOR4 transformed_vec;
	D3DXVec3Transform(
		&transformed_vec,
		&vec,
		&mtx);
	state->transformed_center=Vector3(transformed_vec[0],transformed_vec[1],transformed_vec[2]);


	/// @todo lorenzen sez use a bucket sort here... and stop copying so much data so many times

	// Its place in sorted_list is found when the list is read (Settle_Sorted_List).
	if (SortingRenderer_DeferredPlacement) {
		pending_sorted.push_back(state);
	}
	else {
		Settle_Sorted_List();		// nothing waits, unless the switch was thrown since the last flush
		Walk_Into_Sorted_List(state);
	}
	}

#ifdef WWDEBUG
	unsigned short* indices=NULL;
	SortingIndexBufferClass* index_buffer=static_cast<SortingIndexBufferClass*>(state->sorting_state.index_buffer);
	WWASSERT(index_buffer);
	indices=index_buffer->index_buffer;
	WWASSERT(indices);
	indices+=state->start_index;
	indices+=state->sorting_state.iba_offset;

	for (int i=0;i<state->polygon_count;++i) {
		unsigned short idx1=indices[i*3]-state->min_vertex_index;
		unsigned short idx2=indices[i*3+1]-state->min_vertex_index;
		unsigned short idx3=indices[i*3+2]-state->min_vertex_index;
		WWASSERT(idx1<state->vertex_count);
		WWASSERT(idx2<state->vertex_count);
		WWASSERT(idx3<state->vertex_count);
	}
#endif // WWDEBUG
}

// ----------------------------------------------------------------------------
//
// Insert triangles to the sorting system, with no bounding information.
//
// ----------------------------------------------------------------------------

void SortingRendererClass::Insert_Triangles(
	unsigned short start_index, 
	unsigned short polygon_count,
	unsigned short min_vertex_index,
	unsigned short vertex_count)
{
	SphereClass sphere(Vector3(0.0f,0.0f,0.0f),0.0f);
	Insert_Triangles(sphere,start_index,polygon_count,min_vertex_index,vertex_count);
}

// ----------------------------------------------------------------------------
//
// Insert quads laid out four vertices each, in order, from min_vertex_index in the vertex buffer
// that is set.  The pool sorts and writes a quad as one piece: a billboard's four corners share one
// depth, so its two triangles always had the same key, and a quad is four vertices and six indices
// where two loose triangles were six and six.  No bounding information, like the call above.
//
// ----------------------------------------------------------------------------

void SortingRendererClass::Insert_Quads(
	unsigned short quad_count,
	unsigned short min_vertex_index,
	unsigned short vertex_count,
	bool glow,
	bool fire,
	bool emissive,
	bool hard_edge)
{
	const unsigned short polygon_count=quad_count*2;
	if (!WW3D::Is_Sorting_Enabled()) {
		DX8Wrapper::Draw_Triangles(0,polygon_count,min_vertex_index,vertex_count);
		return;
	}

	DX8_RECORD_SORTING_RENDER(polygon_count,vertex_count);

	SortingNodeStruct* state=Get_Sorting_Struct();
	DX8Wrapper::Get_Render_State(state->sorting_state);
	state->excludeSunReceivers = SunShadow::ReceiversExcluded(DX8Wrapper::_Get_D3D_Device());
	state->casterEffect = SunShadow::GetCasterEffect(DX8Wrapper::_Get_D3D_Device());

 	WWASSERT(
		((state->sorting_state.index_buffer_type==BUFFER_TYPE_SORTING || state->sorting_state.index_buffer_type==BUFFER_TYPE_DYNAMIC_SORTING) &&
		(state->sorting_state.vertex_buffer_types[0]==BUFFER_TYPE_SORTING || state->sorting_state.vertex_buffer_types[0]==BUFFER_TYPE_DYNAMIC_SORTING)));
	WWASSERT(vertex_count==quad_count*4);

	state->bounding_sphere=SphereClass(Vector3(0.0f,0.0f,0.0f),0.0f);
	state->start_index=0;
	state->polygon_count=polygon_count;
	state->min_vertex_index=min_vertex_index;
	state->vertex_count=vertex_count;
	state->quads=true;
	state->glow=glow;
	state->fire=fire;
	state->emissive=emissive;
	state->hard_edge=hard_edge;
	No_Draw_Effect(state);
	state->transformed_center=Vector3(0.0f,0.0f,0.0f);
	unsorted_list.Add_Tail(state);
}

// ----------------------------------------------------------------------------
//
// Flush all sorting polygons.
//
// ----------------------------------------------------------------------------

/// the node has been drawn
static void Give_Back_Node(SortingNodeStruct* state);

void Release_Refs(SortingNodeStruct* state)
{
	int i;
	for (i=0;i<MAX_VERTEX_STREAMS;++i) {
		REF_PTR_RELEASE(state->sorting_state.vertex_buffers[i]);
	}
	REF_PTR_RELEASE(state->sorting_state.index_buffer);
	REF_PTR_RELEASE(state->sorting_state.material);
	for (i=0;i<DX8Wrapper::Get_Current_Caps()->Get_Max_Textures_Per_Pass();++i) 
	{
		REF_PTR_RELEASE(state->sorting_state.Textures[i]);
	}
}

static void Give_Back_Node(SortingNodeStruct* state)
{
	if (state->ahead) return;			// (G409)
	Release_Refs(state);
	clean_list.Add_Head(state);
}

static unsigned overlapping_node_count;
static unsigned overlapping_entry_count;	// sort entries: a triangle each, or a quad each for a quad node
// (G364) was 4096: a whole map of sixty-four players in view has more.  Under SORT_STATE_FIXED, the bit beside a node's number.
static const unsigned MAX_OVERLAPPING_NODES=16384;
static_assert(MAX_OVERLAPPING_NODES<=SortingRendererClass::SORT_STATE_FIXED,"a node's number and its flag share sixteen bits");
// One batch of the flush: a 16 bit index names 65535 vertices, and the index buffer holds 65535.
static const unsigned MAX_BATCH_VERTICES=65535;
static const unsigned MAX_BATCH_INDICES=65535;
// A sort entry whose third index is this is a quad; its first index is the quad's first vertex.
static const unsigned short QUAD_ENTRY=0xFFFF;
static SortingNodeStruct* overlapping_nodes[MAX_OVERLAPPING_NODES];
// Where each pooled node's first vertex sits, worked out once in the sort pass for the copy pass.
static VertexFormatXYZNDUV2* overlapping_node_vertices[MAX_OVERLAPPING_NODES];
// Where each pooled node's sort entries begin, worked out in order before the nodes fill them in parallel.
static unsigned overlapping_node_entry_offsets[MAX_OVERLAPPING_NODES];
static unsigned refused_polygon_count;

unsigned SortingRendererClass::Get_Refused_Polygon_Count()
{
	return refused_polygon_count;
}

static unsigned flush_profile_entries;
static float flush_profile_sort_ms;
static float flush_profile_copy_ms;
static float flush_profile_draw_ms;

static float flushProfileElapsedMS(long long from, long long to)
{
	static long long freq = 0;
	if (freq == 0)
		freq = Clock_Ticks_Per_Second();
	if (freq < 1)
		return 0.0f;
	return (float)((double)(to - from) * 1000.0 / (double)freq);
}

void SortingRendererClass::Reset_Flush_Profile()
{
	flush_profile_entries = 0;
	flush_profile_sort_ms = 0.0f;
	flush_profile_copy_ms = 0.0f;
	flush_profile_draw_ms = 0.0f;
}

void SortingRendererClass::Get_Flush_Profile(unsigned &entries, float &sort_ms, float &copy_ms, float &draw_ms)
{
	entries = flush_profile_entries;
	sort_ms = flush_profile_sort_ms;
	copy_ms = flush_profile_copy_ms;
	draw_ms = flush_profile_draw_ms;
}

static SortingRendererClass::ParallelForFunc parallel_for_hook=NULL;

void SortingRendererClass::Set_Parallel_For(ParallelForFunc parallel_for)
{
	parallel_for_hook=parallel_for;
}

static void Run_Parallel(int count,int granularity,void (*work)(int,void*),void* context)
{
	if (count<=0) return;
	if (parallel_for_hook) {
		parallel_for_hook(count,granularity,work,context);
		return;
	}
	for (int i=0;i<count;++i) {
		work(i,context);
	}
}

void SortingRendererClass::Parallel_For(int count,int granularity,void (*work)(int,void*),void* context)
{
	Run_Parallel(count,granularity,work,context);
}

// nodes a thread claims at once in the depth pass; a particle node is a few hundred quads
static const int NODES_PER_CLAIM=4;
// entries one job copies into a batch at once
static const unsigned ENTRIES_PER_COPY_CHUNK=512;	// (Multi-Core 25) was 2048: six chunks for nine threads, and the fork waited a chunk at its end

// ----------------------------------------------------------------------------

void SortingRendererClass::Insert_To_Sorting_Pool(SortingNodeStruct* state)
{
	if (overlapping_node_count>=MAX_OVERLAPPING_NODES) {
		refused_polygon_count+=state->polygon_count;
		Give_Back_Node(state);		// (G364) it was let go of for good: a new one was made for each refused, every picture
		WWASSERT(0);
		return;
	}

	overlapping_nodes[overlapping_node_count]=state;
	overlapping_entry_count+=state->quads ? state->polygon_count/2 : state->polygon_count;
	overlapping_node_count++;
}

// ----------------------------------------------------------------------------
//static unsigned prevLight = 0xffffffff;

static void Apply_Render_State(RenderStateStruct& render_state)
{



	DX8Wrapper::Set_Shader(render_state.shader);

	DX8Wrapper::Set_Material(render_state.material);

	for (int i=0;i<DX8Wrapper::Get_Current_Caps()->Get_Max_Textures_Per_Pass();++i) 
	{
		DX8Wrapper::Set_Texture(i,render_state.Textures[i]);
	}

	DX8Wrapper::_Set_DX8_Transform(D3DTS_WORLD,render_state.world);
	DX8Wrapper::_Set_DX8_Transform(D3DTS_VIEW,render_state.view);



  if (!render_state.material->Get_Lighting())
    return;
  //prevLight = render_state.lightsHash;

	// (2026-12-04) The node's lights, in order, and every light past its last one switched off.
	// This used to switch off only the first light the node lacked, so the lights after it stayed as
	// the see-through draw before it had left them: an object lit by the sun alone took that draw's
	// second and third lights as well.  The Superweapon General's command center emblem, its one
	// see-through mesh, came out blue instead of the owner's pink that way whenever the camera was high
	// enough for another object's tinted lights to be drawn just before it.  A draw that is not
	// see-through sets all four itself (DX8Wrapper::Set_Light_Environment), so it never showed there.
	int light_index=0;
	for (;light_index<4 && render_state.LightEnable[light_index];++light_index) {
		DX8Wrapper::Set_DX8_Light(light_index,&render_state.Lights[light_index]);
	}
	for (;light_index<4;++light_index) {
		DX8Wrapper::Set_DX8_Light(light_index,NULL);
	}


}

// ----------------------------------------------------------------------------
// Would Apply_Render_State leave the device exactly as it is?  Byte compares on the lights and the
// matrices can only say no to two states that are really the same, which costs a draw and nothing
// else.

static bool Same_Draw_State(const RenderStateStruct& a, const RenderStateStruct& b)
{
	if (a.shader.Get_Bits()!=b.shader.Get_Bits() || a.material!=b.material) return false;
	for (int i=0;i<DX8Wrapper::Get_Current_Caps()->Get_Max_Textures_Per_Pass();++i) {
		if (a.Textures[i]!=b.Textures[i]) return false;
	}
	if (memcmp(&a.world,&b.world,sizeof(a.world))!=0 || memcmp(&a.view,&b.view,sizeof(a.view))!=0) return false;
	if (a.material && a.material->Get_Lighting()) {
		if (memcmp(a.LightEnable,b.LightEnable,sizeof(a.LightEnable))!=0) return false;
		if (memcmp(a.Lights,b.Lights,sizeof(a.Lights))!=0) return false;
	}
	return true;
}

// Whether two nodes draw in one run: the device state above and every look the flush sets per run.
// A billboard run fades into the depth behind it and a mesh run does not, so the two never share one.
static bool Same_Run_State(const SortingNodeStruct* a,const SortingNodeStruct* b)
{
	return a->glow==b->glow && a->fire==b->fire && a->emissive==b->emissive && a->quads==b->quads
		&& Same_Draw_Effect(a,b) && a->excludeSunReceivers==b->excludeSunReceivers
		&& a->casterEffect==b->casterEffect && Same_Draw_State(a->sorting_state,b->sorting_state);
}

// ----------------------------------------------------------------------------
// Each pooled node's run state, named by the first node in pool order that has it, so a run break
// is one compare and not Same_Run_State's matrices and lights.  The hash covers only fields that
// Same_Run_State compares byte for byte, so equal states always hash alike.

static unsigned short overlapping_node_class[MAX_OVERLAPPING_NODES];
// (2026-11-25) Each node's Run_State_Hash and Run_Stays_In_Order, made beside its depths on the
// helpers (NodeDepthJob), so the classification only looks its classes up: the same numbers, made
// earlier and elsewhere.  classify_textures: the passes' texture count they are made with.
static unsigned overlapping_node_hash[MAX_OVERLAPPING_NODES];
static bool overlapping_node_fixed[MAX_OVERLAPPING_NODES];
static int classify_textures;
static const unsigned CLASS_TABLE_SIZE=2*MAX_OVERLAPPING_NODES;
static unsigned short class_table[CLASS_TABLE_SIZE];	// a class's node plus one; nought is empty
static unsigned class_table_hash[CLASS_TABLE_SIZE];

static unsigned Hash_Words(unsigned hash,const void* bytes,unsigned byte_count)
{
	const unsigned char* at=(const unsigned char*)bytes;
	for (unsigned offset=0;offset+sizeof(unsigned)<=byte_count;offset+=sizeof(unsigned)) {
		unsigned word;
		memcpy(&word,at+offset,sizeof(word));
		hash=(hash^word)*16777619u;
	}
	return hash;
}

static unsigned Run_State_Hash(const SortingNodeStruct* node,int textures)
{
	const RenderStateStruct& state=node->sorting_state;
	const unsigned fields[3]={
		state.shader.Get_Bits(),
		node->draw_effect,
		(node->glow?1u:0u)|(node->fire?2u:0u)|(node->emissive?4u:0u)|(node->quads?8u:0u)|(node->excludeSunReceivers?16u:0u) };
	unsigned hash=Hash_Words(2166136261u,fields,sizeof(fields));
	hash=Hash_Words(hash,&state.material,sizeof(state.material));
	hash=Hash_Words(hash,state.Textures,sizeof(state.Textures[0])*textures);
	hash=Hash_Words(hash,&state.world,sizeof(state.world));
	return Hash_Words(hash,&state.view,sizeof(state.view));
}

// A node nothing may pass, nor it anything: a look that reads the scene's copy, a sun caster
// effect, or a texture in the default pool, which is where every render target lives and so where a
// draw sampling the picture under it would find it.
static bool Run_Stays_In_Order(const SortingNodeStruct* node,int textures)
{
	if (node->draw_effect!=0 || node->casterEffect.Effect!=0) return true;
	for (int i=0;i<textures;++i) {
		const TextureBaseClass* texture=node->sorting_state.Textures[i];
		if (texture && texture->Get_Pool()==TextureBaseClass::POOL_DEFAULT) return true;
	}
	return false;
}

static void Classify_Nodes(unsigned node_count,unsigned short* states)
{
	memset(class_table,0,sizeof(class_table));
	for (unsigned node=0;node<node_count;++node) {
		const SortingNodeStruct* state=overlapping_nodes[node];
		const unsigned hash=overlapping_node_hash[node];
		unsigned slot=hash&(CLASS_TABLE_SIZE-1);
		while (class_table[slot]!=0
			&& (class_table_hash[slot]!=hash || !Same_Run_State(overlapping_nodes[class_table[slot]-1],state))) {
			slot=(slot+1)&(CLASS_TABLE_SIZE-1);
		}
		if (class_table[slot]==0) {
			class_table[slot]=(unsigned short)(node+1);
			class_table_hash[slot]=hash;
		}
		overlapping_node_class[node]=(unsigned short)(class_table[slot]-1);
		states[node]=overlapping_node_class[node]
			| (overlapping_node_fixed[node] ? (unsigned short)SortingRendererClass::SORT_STATE_FIXED : 0);
	}
}

// ----------------------------------------------------------------------------
// (G336) The pool in one draw.
//
// Late in a match of sixty-four bases a view holds two to three and a half thousand quads and triangles that blend, of
// a hundred and thirty to two hundred and forty classes: some twenty-five kinds of smoke and fire, and for the rest the
// little see-through meshes of the models - a lamp, a beam, a muzzle flash - each a class of its own because each has a
// matrix of its own.  In the order of their depths they went out in four hundred to nine hundred and fifty draws, and
// drawing them where no pixel was seen cost the card just as much: it is the changing between them that is paid for.
//
// None of what changes has to.  Each class brings its numbers as rows of a table: its matrices, its texture's matrix,
// its material and its lights, and where its texture lies on the drawer's shelves (dx11drawer.h); each vertex brings
// where the rows of its class begin.  The blend's two factors come out of the program (ffshader.h, POOL_ARRAY_STAGES),
// and the faces a class does not show are thrown away in it.  So whatever the class, it is the same draw, and the entries
// lie in it in the order of the sort: every pixel blends the same colours in the same order as before.
//
// A class goes into it that is drawn with one texture, whole or added or multiplied over what is there, by the depth and
// without writing it, with no look of its own (Run_Stays_In_Order), lit by suns alone.  What does not is drawn as it was,
// between two parts of the one draw where they share a pixel.  Only the Classic picture's looks (Direct3D11_Pool_Plain).

void (*SortingRenderer_PoolDump)(const char* line) = NULL;			// a test run's (Dump_Pool)
static D3DXMATRIX sort_projection;			// the draws' projection, which no run sets
static unsigned short overlapping_node_state[MAX_OVERLAPPING_NODES];

static const unsigned NO_POOL=0xffffffffu;

struct PooledClass
{
	unsigned node;
	unsigned rows;							// where its rows begin
	unsigned light_rows;
	unsigned place;							// for the pixel program: shelf, slice, blend, faces
	unsigned shape;							// (G411) and shelf and slice of the picture that has its shape
	unsigned switches;
	bool own_lights;
	bool own_coordinates;				// texture holds its texture's matrix, as the device takes it
	Matrix4x4 texture;
	VertexMaterialClass::Applied material;
};
static std::vector<PooledClass> pooled_classes;
static unsigned pooled_class=NO_POOL;									// the class all of them are drawn as: the first of them
static unsigned pooled_nodes;
static unsigned overlapping_node_rows[MAX_OVERLAPPING_NODES];	// what each vertex of a node brings
static unsigned class_rows[MAX_OVERLAPPING_NODES];			// by a class' node: where its rows begin, 0 when it is not in the pool's draw
static unsigned pool_shelves[POOL_SHELVES];
static unsigned pool_shelf_count;
static unsigned pool_candidate=NO_POOL;								// the program is not there yet: this class asks for it
static bool pool_ready;
static bool pool_lost;																	// no room for a batch's numbers: its part of the pool is left out
static unsigned pool_refused_seen;

// Why a class stays out, summed for the log.
enum { POOL_IN, POOL_OUT_FIXED, POOL_OUT_SHADER, POOL_OUT_TEXTURES, POOL_OUT_LOADING, POOL_OUT_SHELF, POOL_OUT_SAMPLER, POOL_OUT_MAPPER,
	POOL_OUT_LIGHT, POOL_OUT_COUNT };
static unsigned pool_told[POOL_OUT_COUNT];
static unsigned pool_flushes,pool_flushes_in,pool_flushes_whole,pool_runs,pool_entries;

static void Describe_Begun(char* text,unsigned size);			// (G412)

void SortingRenderer_Describe_Pool(char* text,unsigned size)
{
	const float each=1.0f/(float)MAX(pool_flushes,1u);
	snprintf(text,size,"%u flushes, %u with the pool in one, %u of them whole; each %.0f entries in %.1f runs, %.1f classes in it; out: %.1f a look, %.1f shader, "
		"%.1f textures, %.1f loading, %.1f no shelf, %.1f sampler, %.1f mapper, %.1f light",pool_flushes,pool_flushes_in,pool_flushes_whole,pool_entries*each,pool_runs*each,
		pool_told[POOL_IN]*each,pool_told[POOL_OUT_FIXED]*each,pool_told[POOL_OUT_SHADER]*each,pool_told[POOL_OUT_TEXTURES]*each,pool_told[POOL_OUT_LOADING]*each,
		pool_told[POOL_OUT_SHELF]*each,pool_told[POOL_OUT_SAMPLER]*each,pool_told[POOL_OUT_MAPPER]*each,pool_told[POOL_OUT_LIGHT]*each);
	const unsigned told=(unsigned)strlen(text);
	Describe_Begun(text+told,size-told);
	memset(pool_told,0,sizeof(pool_told));
	pool_flushes=pool_flushes_in=pool_flushes_whole=pool_runs=pool_entries=0;
}

static unsigned Pool_Place_Of(TextureClass* texture,unsigned long long views,unsigned generation)
{
	ID3D11ShaderResourceView* view=texture->Peek_Kept_View(views);
	if (view==NULL) return NO_POOL;
	TextureBaseClass::ShelfPlace& shelf=texture->Shelf;
	const unsigned long long written=texture->Get_Kept_Written();
	if (shelf.Turn!=generation || shelf.Written!=written) {
		shelf.Place=Direct3D11_Drawer_Shelve(view,shelf.Turn==generation ? shelf.Place : -1);
		shelf.Turn=generation;
		shelf.Written=written;
	}
	if (shelf.Place<0) return NO_POOL;
	const unsigned at=(unsigned)shelf.Place>>POOL_SLICE_BITS;
	unsigned slot=0;
	while (slot<pool_shelf_count && pool_shelves[slot]!=at) {
		++slot;
	}
	if (slot==pool_shelf_count) {
		if (slot==POOL_SHELVES) return NO_POOL;
		pool_shelves[pool_shelf_count++]=at;
	}
	return (slot<<POOL_SHELF_SHIFT)|((unsigned)shelf.Place&((1u<<POOL_SLICE_BITS)-1));
}

// (G412) What of a class' look any thread can tell: whether it can be in the one draw, all but where its pictures lie on the drawer's
// shelves and what its mapper says at this moment, which the render thread asks.
struct PoolLook
{
	TextureClass* texture;
	TextureClass* shape;									// (G411) the picture that has its shape, NULL when its own has
	TextureMapperClass* mapper;						// NULL: none
	int samples;
};

static int Pool_Samples(TextureClass* texture)
{
	const TextureFilterClass& filter=texture->Get_Filter();
	return (int)filter.Get_Min_Filter()|((int)filter.Get_Mag_Filter()<<4)|((int)filter.Get_Mip_Mapping()<<8)
		|((int)filter.Get_U_Addr_Mode()<<12)|((int)filter.Get_V_Addr_Mode()<<16);
}

static unsigned Pool_Look(PooledClass& pooled,PoolLook& its,const RenderStateStruct& look,bool glow,bool inverted)
{
	static const unsigned FREE=ShaderClass::MASK_SRCBLEND|ShaderClass::MASK_DSTBLEND|ShaderClass::MASK_CULLMODE|ShaderClass::MASK_GLOW;
	static const unsigned WANTED=(ShaderClass::PASS_LEQUAL<<SHIFT_DEPTHCOMPARE)|(ShaderClass::COLOR_WRITE_ENABLE<<SHIFT_COLORMASK)
		|(ShaderClass::GRADIENT_MODULATE<<SHIFT_PRIGRADIENT)|(ShaderClass::TEXTURING_ENABLE<<SHIFT_TEXTURING);
	const unsigned bits=look.shader.Get_Bits();
	/* (G411) What stayed out cut the one draw in two wherever it lay: a hundred to two hundred draws with a whole map in view, and thousands
		 from the moment a flag of two pictures had been drawn last before the smoke was handed in, for the second of them stayed in the second
		 stage and every kind of smoke was told to be of two pictures.  Which stages a shader reads is in its bits. */
	const bool all=(TheDrawingAsBefore2&DRAWING2_AS_BEFORE_WHOLE)==0;
	static const unsigned SHAPE=(unsigned)ShaderClass::DETAILALPHA_DETAIL<<SHIFT_POSTDETAILALPHAFUNC;
	const bool shaped=all && (bits&~FREE)==(WANTED|SHAPE);
	if ((!shaped && (bits&~FREE)!=WANTED) || look.material==NULL) return POOL_OUT_SHADER;
	for (int i=1;i<classify_textures && !all;++i) {
		if (look.Textures[i]!=NULL) return POOL_OUT_TEXTURES;
	}
	its.shape=shaped && classify_textures>1 && look.Textures[1]!=NULL ? look.Textures[1]->As_TextureClass() : NULL;
	if (shaped && its.shape==NULL) return POOL_OUT_TEXTURES;
	if (its.shape!=NULL && !its.shape->Is_Initialized()) return POOL_OUT_LOADING;
	its.texture=look.Textures[0]!=NULL ? look.Textures[0]->As_TextureClass() : NULL;
	if (its.texture==NULL) return POOL_OUT_TEXTURES;
	if (!its.texture->Is_Initialized()) return POOL_OUT_LOADING;

	pooled.own_coordinates=false;
	look.material->Get_Applied(pooled.material);
	const VertexMaterialClass::Applied& material=pooled.material;
	const bool lit=material.Sources[3]!=0;
	pooled.own_lights=lit;
	if (material.UV[0]>1) return POOL_OUT_MAPPER;
	pooled.switches=(material.UV[0]==1 ? POOL_SECOND_SET : 0)|(glow && !lit ? POOL_GLOWS : 0);
	if (lit) {
		for (int light=0;light<4 && look.LightEnable[light];++light) {
			if (look.Lights[light].Type!=D3DLIGHT_DIRECTIONAL && (!all || look.Lights[light].Type!=D3DLIGHT_POINT)) return POOL_OUT_LIGHT;
		}
		// a second colour is the material's: no vertex here has one
		pooled.switches|=POOL_IS_LIT|(material.Sources[0]==D3DMCS_COLOR1 ? POOL_AMBIENT_OF_VERTEX : 0)
			|(material.Sources[1]==D3DMCS_COLOR1 ? POOL_DIFFUSE_OF_VERTEX : 0)|(material.Sources[2]==D3DMCS_COLOR1 ? POOL_EMISSIVE_OF_VERTEX : 0);
	}
	else {
		pooled.switches|=POOL_DIFFUSE_OF_VERTEX|POOL_EMISSIVE_OF_VERTEX;
	}

	its.samples=Pool_Samples(its.texture);
	pooled.shape=0;
	if (its.shape!=NULL) {			// (G411)
		if (Pool_Samples(its.shape)!=its.samples) return POOL_OUT_SAMPLER;
		if (material.Mappers[1]!=NULL || material.UV[1]>1) return POOL_OUT_MAPPER;
		pooled.shape=POOL_IS_THERE;
		pooled.switches|=material.UV[1]==1 ? POOL_SHAPE_BY_SECOND_SET : 0;
	}
	pooled.place=((unsigned)look.shader.Get_Src_Blend_Func()<<POOL_SOURCE_SHIFT)|((unsigned)look.shader.Get_Dst_Blend_Func()<<POOL_DESTINATION_SHIFT)
		|(look.shader.Get_Cull_Mode()==ShaderClass::CULL_MODE_DISABLE ? 0
			: inverted ? POOL_NOT_COUNTERCLOCKWISE : POOL_NOT_CLOCKWISE);

	its.mapper=const_cast<TextureMapperClass*>(material.Mappers[0]);
	if (its.mapper!=NULL) {
		// those that make a matrix for the texture's own coordinates (ScaleTextureMapperClass::Apply and GridTextureMapperClass::Apply)
		switch (its.mapper->Mapper_ID()) {
		case TextureMapperClass::MAPPER_ID_SCALE: case TextureMapperClass::MAPPER_ID_LINEAR_OFFSET: case TextureMapperClass::MAPPER_ID_GRID:
		case TextureMapperClass::MAPPER_ID_ROTATE: case TextureMapperClass::MAPPER_ID_SINE_LINEAR_OFFSET:
		case TextureMapperClass::MAPPER_ID_STEP_LINEAR_OFFSET: case TextureMapperClass::MAPPER_ID_ZIGZAG_LINEAR_OFFSET:
		case TextureMapperClass::MAPPER_ID_RANDOM:
			break;
		default:
			return POOL_OUT_MAPPER;
		}
	}
	return POOL_IN;
}

static void Pool_Mapped(PooledClass& pooled,TextureMapperClass* mapper)
{
	Matrix4x4 made;
	mapper->Calculate_Texture_Matrix(made);
	pooled.texture=made.Transpose();
	pooled.own_coordinates=true;
}

// Whether a class can be in the one draw, and what it brings.  On the render thread: it asks the texture and the mapper.
static unsigned Pool_Class(PooledClass& pooled,unsigned node,int& sampling,unsigned long long views,unsigned generation)
{
	const SortingNodeStruct* state=overlapping_nodes[node];
	if (overlapping_node_fixed[node]) return POOL_OUT_FIXED;
	pooled.node=node;
	PoolLook its;
	const unsigned told=Pool_Look(pooled,its,state->sorting_state,state->glow,ShaderClass::Is_Backface_Culling_Inverted());
	if (told!=POOL_IN) return told;
	if (sampling>=0 && its.samples!=sampling) return POOL_OUT_SAMPLER;
	if (its.shape!=NULL) {
		const unsigned second=Pool_Place_Of(its.shape,views,generation);
		if (second==NO_POOL) return POOL_OUT_SHELF;
		pooled.shape|=second;
	}
	const unsigned place=Pool_Place_Of(its.texture,views,generation);
	if (place==NO_POOL) return POOL_OUT_SHELF;
	pooled.place|=place;
	if (its.mapper!=NULL) Pool_Mapped(pooled,its.mapper);
	sampling=its.samples;
	return POOL_IN;
}

struct PoolRowsJob
{
	unsigned* rows;							// the table: written, never read
	const float* projection;
	float ambient[4];
};

static void Black_Lights(float* rows,unsigned first)
{
	memset(rows+4+first*28,0,(4-first)*28*sizeof(float));
	for (unsigned light=first;light<4;++light) {
		rows[4+light*28+6]=1.0f;			// black, from above
	}
}

static void Write_Black_Lights(unsigned* rows)
{
	float black[POOL_LIGHT_ROWS*4];
	memset(black,0,4*sizeof(float));
	Black_Lights(black,0);
	memcpy(rows,black,sizeof(black));
}

static void Write_Class_Rows(const PooledClass& pooled,const SortingNodeStruct* node,const PoolRowsJob* job)
{
	const RenderStateStruct& look=node->sorting_state;
	const float* view=(const float*)&look.view;
	float made[POOL_CLASS_ROWS*4];
	const unsigned head[4]={ pooled.place, pooled.switches, pooled.light_rows, pooled.shape };
	memcpy(made,head,sizeof(head));
	Direct3D11_Pool_Place_Rows((const float*)&look.world,view,job->projection,made+4);
	static const float AS_IT_IS[16]={ 1.0f,0.0f,0.0f,0.0f, 0.0f,1.0f,0.0f,0.0f, 0.0f,0.0f,1.0f,0.0f, 0.0f,0.0f,0.0f,1.0f };
	memcpy(made+52,pooled.own_coordinates ? (const float*)&pooled.texture : AS_IT_IS,sizeof(AS_IT_IS));
	float* material=made+68;
	memset(material,0,20*sizeof(float));
	if (pooled.own_lights) {			// a D3DMATERIAL9: diffuse, ambient, specular, emissive, power
		memcpy(material,pooled.material.Values+4,4*sizeof(float));
		memcpy(material+4,pooled.material.Values,4*sizeof(float));
		memcpy(material+8,pooled.material.Values+8,8*sizeof(float));
		material[16]=pooled.material.Values[16];
	}
	memcpy(job->rows+pooled.rows*4,made,sizeof(made));
	if (pooled.own_lights) {
		float lights[POOL_LIGHT_ROWS*4];
		memcpy(lights,job->ambient,sizeof(job->ambient));
		if (node->own_ambient) {			// (G409)
			lights[0]=(float)((node->ambient>>16)&0xff)/255.0f;
			lights[1]=(float)((node->ambient>>8)&0xff)/255.0f;
			lights[2]=(float)(node->ambient&0xff)/255.0f;
		}
		unsigned count=0;
		for (;count<4 && look.LightEnable[count];++count) {
			// as DX8Wrapper::Set_DX8_Light packs it
			const D3DLIGHT9& light=look.Lights[count];
			const float position[4]={ light.Position.x, light.Position.y, light.Position.z, 1.0f };
			const float direction[4]={ light.Direction.x, light.Direction.y, light.Direction.z, 0.0f };
			const float attenuation[4]={ light.Attenuation0, light.Attenuation1, light.Attenuation2, light.Range };
			const float spot[4]={ 1.0f, 1.0f, light.Falloff, light.Type==D3DLIGHT_POINT ? 1.0f : 0.0f };			// no light with a cone is here
			Direct3D11_Drawer_Light_Rows(position,direction,(const float*)&light.Diffuse,(const float*)&light.Specular,attenuation,spot,
				(const float*)&light.Ambient,view,lights+4+count*28);
		}
		Black_Lights(lights,count);
		memcpy(job->rows+pooled.light_rows*4,lights,sizeof(lights));
	}
}

static void Write_Pool_Rows(int index,void* context)
{
	const PooledClass& pooled=pooled_classes[index];
	Write_Class_Rows(pooled,overlapping_nodes[pooled.node],(const PoolRowsJob*)context);
}

// The classes that go into the one draw are one class from here on, the first of them.
// (G412) begun: these are what came late to a pool that was put together beside the picture; their rows go behind its own.
struct BegunRows
{
	unsigned* rows;
	unsigned first;				// row
	unsigned most;
	int sampling;
};

static void Pool_Classes(const BegunRows* begun=NULL)
{
	pooled_class=pool_candidate=NO_POOL;
	pooled_nodes=0;
	if (begun==NULL) {
		++pool_flushes;
		pool_entries+=overlapping_entry_count;
	}
	if ((TheDrawingAsBefore2&DRAWING2_AS_BEFORE_POOL)!=0 || !Direct3D11_Present_Is_Enabled() || !Direct3D11_Pool_Plain() || WW3D::Is_Coloring_Enabled()) {
		return;
	}
	if (Direct3D11_Pool_Refused()!=pool_refused_seen) {			// a new device: its programs are made anew
		pool_refused_seen=Direct3D11_Pool_Refused();
		pool_ready=false;
	}
	const unsigned long long views=Direct3D11_Kept_View_Stamp();
	const unsigned generation=Direct3D11_Drawer_Generation();
	pooled_classes.clear();
	int sampling=-1;
	unsigned rows=POOL_LIGHT_ROWS;			// the black lights of all that are not lit come first
	if (begun!=NULL) {
		sampling=begun->sampling;
		rows=begun->first;
	}
	else {
		pool_shelf_count=0;
	}
	for (unsigned node=0;node<overlapping_node_count;++node) {
		if (overlapping_node_class[node]!=node) continue;
		pooled_classes.push_back(PooledClass());
		PooledClass& pooled=pooled_classes.back();
		const unsigned told=Pool_Class(pooled,node,sampling,views,generation);
		++pool_told[told];
		class_rows[node]=0;
		if (told!=POOL_IN) {
			pooled_classes.pop_back();
			continue;
		}
		pooled.rows=rows;
		rows+=POOL_CLASS_ROWS;
		pooled.light_rows=0;
		if (pooled.own_lights) {
			pooled.light_rows=rows;
			rows+=POOL_LIGHT_ROWS;
		}
		class_rows[node]=pooled.rows;
	}
	if (begun!=NULL ? pooled_classes.empty() || rows>begun->most : pooled_classes.size()<2) return;
	if (!pool_ready) {
		pool_candidate=pooled_classes[0].node;
		return;
	}
	PoolRowsJob job;
	job.rows=begun!=NULL ? begun->rows : Direct3D11_Open_Pool(true,rows);
	if (job.rows==NULL) return;
	job.projection=(const float*)&sort_projection;
	const unsigned ambient=DX8Wrapper::Get_DX8_Render_State(D3DRS_AMBIENT);		// as DX11BackendClass::Upload_Vertex_Constants takes it
	job.ambient[0]=(float)((ambient>>16)&0xff)/255.0f;
	job.ambient[1]=(float)((ambient>>8)&0xff)/255.0f;
	job.ambient[2]=(float)(ambient&0xff)/255.0f;
	job.ambient[3]=(float)((ambient>>24)&0xff)/255.0f;
	if (begun==NULL) {
		Write_Black_Lights(job.rows);
	}
	Run_Parallel((int)pooled_classes.size(),8,Write_Pool_Rows,&job);
	if (begun==NULL) {
		Direct3D11_Close_Pool(true);
	}

	pooled_class=pooled_classes[0].node;
	for (unsigned node=0;node<overlapping_node_count;++node) {
		const unsigned at=class_rows[overlapping_node_class[node]];
		overlapping_node_rows[node]=at;
		if (at!=0) {
			++pooled_nodes;
		}
	}
	for (unsigned node=0;node<overlapping_node_count;++node) {			// (a class is told by its first node: not while others look at it)
		if (overlapping_node_rows[node]!=0) {
			overlapping_node_class[node]=(unsigned short)pooled_class;
			overlapping_node_state[node]=(unsigned short)pooled_class;
		}
	}
	if (begun!=NULL) return;
	++pool_flushes_in;
	if (pooled_nodes==overlapping_node_count) {
		++pool_flushes_whole;
	}
}

// ----------------------------------------------------------------------------

static inline bool Entry_Is_Quad(const TempIndexStruct& entry)
{
	return entry.tri.k==QUAD_ENTRY;
}

static inline unsigned Entry_Vertex_Count(const TempIndexStruct& entry)
{
	return Entry_Is_Quad(entry) ? 4 : 3;
}

static inline unsigned Entry_Index_Count(const TempIndexStruct& entry)
{
	return Entry_Is_Quad(entry) ? 6 : 3;
}

// Where each entry of a batch writes its vertices and indices.  Worked out in order on the render
// thread so the copy can be split across threads; the array only grows, and only there.
struct BatchEntryOffset
{
	unsigned vertex;
	unsigned index;
};

static BatchEntryOffset* batch_offsets;
static unsigned batch_offsets_count;

static const BatchEntryOffset* Compute_Batch_Offsets(const TempIndexStruct* entries,unsigned entry_count)
{
	if (entry_count>batch_offsets_count) {
		delete[] batch_offsets;
		batch_offsets=W3DNEWARRAY BatchEntryOffset[entry_count];
		batch_offsets_count=entry_count;
	}
	unsigned vertex=0;
	unsigned index=0;
	for (unsigned e=0;e<entry_count;++e) {
		batch_offsets[e].vertex=vertex;
		batch_offsets[e].index=index;
		vertex+=Entry_Vertex_Count(entries[e]);
		index+=Entry_Index_Count(entries[e]);
	}
	return batch_offsets;
}

struct BatchCopyJob
{
	const TempIndexStruct* entries;
	const BatchEntryOffset* offsets;
	unsigned entry_count;
	VertexFormatXYZNDUV2* vertices;
	unsigned short* indices;
	unsigned* numbers;		// (G336) a vertex: where the rows of its class begin; NULL when none is asked for
};

static void Copy_Batch_Vertices(int chunk,void* context)
{
	const BatchCopyJob* job=(const BatchCopyJob*)context;
	const unsigned first=(unsigned)chunk*ENTRIES_PER_COPY_CHUNK;
	const unsigned last=MIN(first+ENTRIES_PER_COPY_CHUNK,job->entry_count);
	for (unsigned e=first;e<last;++e) {
		const TempIndexStruct& entry=job->entries[e];
		const VertexFormatXYZNDUV2* src_verts=overlapping_node_vertices[entry.idx];
		VertexFormatXYZNDUV2* dest_verts=job->vertices+job->offsets[e].vertex;
		if (job->numbers) {
			unsigned* numbers=job->numbers+job->offsets[e].vertex;
			const unsigned number=overlapping_node_rows[entry.idx];
			numbers[0]=numbers[1]=numbers[2]=number;
			if (Entry_Is_Quad(entry)) numbers[3]=number;
		}
		if (Entry_Is_Quad(entry)) {
			const VertexFormatXYZNDUV2* quad=src_verts+entry.tri.i;
			memcpy(dest_verts,quad,sizeof(VertexFormatXYZNDUV2)*4);
			// The billboard's half width, the longest its soft fade may take (SOFT_PARTICLE_SAMPLING):
			// the first two corners are one side apart.  A billboard reads one coordinate set.
			const float dx=quad[1].x-quad[0].x;
			const float dy=quad[1].y-quad[0].y;
			const float dz=quad[1].z-quad[0].z;
			// A hard edged node's quads (a mine's flare on the ground) fade over a thousandth of a
			// unit, which is the plain depth test -d3d9 draws them with.
			const float half_width=overlapping_nodes[entry.idx]->hard_edge
				? 0.001f : 0.5f*sqrtf(dx*dx+dy*dy+dz*dz);
			dest_verts[0].u2=half_width;
			dest_verts[1].u2=half_width;
			dest_verts[2].u2=half_width;
			dest_verts[3].u2=half_width;
		}
		else {
			dest_verts[0]=src_verts[entry.tri.i];
			dest_verts[1]=src_verts[entry.tri.j];
			dest_verts[2]=src_verts[entry.tri.k];
		}
	}
}

static void Write_Batch_Indices(int chunk,void* context)
{
	const BatchCopyJob* job=(const BatchCopyJob*)context;
	const unsigned first=(unsigned)chunk*ENTRIES_PER_COPY_CHUNK;
	const unsigned last=MIN(first+ENTRIES_PER_COPY_CHUNK,job->entry_count);
	for (unsigned e=first;e<last;++e) {
		const unsigned short vertex=(unsigned short)job->offsets[e].vertex;
		unsigned short* index_array=job->indices+job->offsets[e].index;
		if (Entry_Is_Quad(job->entries[e])) {
			index_array[0]=vertex;
			index_array[1]=vertex+1;
			index_array[2]=vertex+2;
			index_array[3]=vertex+2;
			index_array[4]=vertex+3;
			index_array[5]=vertex;
		}
		else {
			index_array[0]=vertex;
			index_array[1]=vertex+1;
			index_array[2]=vertex+2;
		}
	}
}

// ----------------------------------------------------------------------------
// Runs.  Nearly every sorted entry was a draw of its own in a big battle: two fires a screen apart
// burn at the same depths, the sort interleaves their quads, and the state flipped at every one.
// Blending orders only the draws that land on one pixel, so an entry may move back past entries
// that share no pixel with it and join the last run of its own state; every pixel still blends the
// same draws in the same order, so the picture is the same to the bit.  Where an entry can reach is
// worked out on SORT_TILE_GRID by SORT_TILE_GRID tiles of the viewport: an entry's tiles hold every
// pixel it can touch, found from its corners through the projection with a margin, and anything
// whose corners cannot be put on the screen that way covers all of it.

static const unsigned TILE_GRID=SortingRendererClass::SORT_TILE_GRID;
// How many runs back an entry looks for its own state.
static const unsigned RUN_LOOK_BACK=64;
// Past the rasterizer's snapping (a 256th of a pixel) and the CPU's rounding of the corners against
// the GPU's (a millionth of the width), in the viewport's own units, two across: 1.3 pixels at 1280.
static const float TILE_MARGIN=0.002f;
// A corner this close to the eye, or behind it, puts the entry on the whole screen.
static const float TILE_NEAREST_W=1.0e-3f;

// Each pooled node's world, view and projection in one, for its entries' tiles.
static D3DXMATRIX overlapping_node_clip[MAX_OVERLAPPING_NODES];

// The arrays only grow, and only on the render thread.
static unsigned short* entry_states;
static SortingRendererClass::SortTiles* entry_tiles;
static unsigned* entry_order;
static unsigned entry_arrays_count;
static unsigned* group_entry_run;
static unsigned* group_run_start;
static unsigned group_arrays_count;

static void Reserve_Entry_Arrays(unsigned count)
{
	if (count<=entry_arrays_count) return;
	delete[] entry_states;
	delete[] entry_tiles;
	delete[] entry_order;
	entry_states=W3DNEWARRAY unsigned short[count];
	entry_tiles=W3DNEWARRAY SortingRendererClass::SortTiles[count];
	entry_order=W3DNEWARRAY unsigned[count];
	entry_arrays_count=count;
}

static void Release_Entry_Arrays()
{
	delete[] entry_states;
	delete[] entry_tiles;
	delete[] entry_order;
	delete[] group_entry_run;
	delete[] group_run_start;
	entry_states=NULL;
	entry_tiles=NULL;
	entry_order=NULL;
	group_entry_run=NULL;
	group_run_start=NULL;
	entry_arrays_count=0;
	group_arrays_count=0;
}

// NaN goes to the screen's edge on either side, so a broken corner widens the range.
static inline unsigned char Low_Tile(float ndc)
{
	const float tile=(ndc-TILE_MARGIN+1.0f)*(0.5f*TILE_GRID);
	if (!(tile>0.0f)) return 0;
	return (tile<(float)(TILE_GRID-1)) ? (unsigned char)tile : (unsigned char)(TILE_GRID-1);
}

static inline unsigned char High_Tile(float ndc)
{
	const float tile=(ndc+TILE_MARGIN+1.0f)*(0.5f*TILE_GRID);
	if (!(tile<(float)(TILE_GRID-1))) return (unsigned char)(TILE_GRID-1);
	return (tile>0.0f) ? (unsigned char)tile : 0;
}

static SortingRendererClass::SortTiles Whole_Grid()
{
	SortingRendererClass::SortTiles tiles;
	tiles.x0=0;
	tiles.x1=(unsigned char)(TILE_GRID-1);
	tiles.y0=0;
	tiles.y1=(unsigned char)(TILE_GRID-1);
	return tiles;
}

// The corners go through the same three matrices the draw's vertex program multiplies them by.  With
// every corner in front of the eye a triangle's picture is the triangle of its corners' pictures, and
// clipping only takes from it.
SortingRendererClass::SortTiles SortingRendererClass::_Entry_Tiles(const float* const* corners,
	unsigned corner_count,const float* clip)
{
	float min_x=1.0e30f,max_x=-1.0e30f,min_y=1.0e30f,max_y=-1.0e30f;
	for (unsigned c=0;c<corner_count;++c) {
		const float x=corners[c][0],y=corners[c][1],z=corners[c][2];
		const float w=x*clip[3]+y*clip[7]+z*clip[11]+clip[15];
		if (!(w>TILE_NEAREST_W)) return Whole_Grid();
		const float screen_x=(x*clip[0]+y*clip[4]+z*clip[8]+clip[12])/w;
		const float screen_y=(x*clip[1]+y*clip[5]+z*clip[9]+clip[13])/w;
		if (!(screen_x==screen_x) || !(screen_y==screen_y)) return Whole_Grid();
		min_x=MIN(min_x,screen_x);
		max_x=MAX(max_x,screen_x);
		min_y=MIN(min_y,screen_y);
		max_y=MAX(max_y,screen_y);
	}
	SortTiles tiles;
	tiles.x0=Low_Tile(min_x);
	tiles.x1=High_Tile(max_x);
	tiles.y0=Low_Tile(min_y);
	tiles.y1=High_Tile(max_y);
	return tiles;
}

struct EntryTileJob
{
	const TempIndexStruct* entries;
	unsigned entry_count;
};

static void Find_Entry_Tiles(int chunk,void* context)
{
	const EntryTileJob* job=(const EntryTileJob*)context;
	const unsigned first=(unsigned)chunk*ENTRIES_PER_COPY_CHUNK;
	const unsigned last=MIN(first+ENTRIES_PER_COPY_CHUNK,job->entry_count);
	for (unsigned e=first;e<last;++e) {
		const TempIndexStruct& entry=job->entries[e];
		const VertexFormatXYZNDUV2* src_verts=overlapping_node_vertices[entry.idx];
		const float* corners[4];
		unsigned corner_count=3;
		if (Entry_Is_Quad(entry)) {
			for (unsigned c=0;c<4;++c) {
				corners[c]=&src_verts[entry.tri.i+c].x;
			}
			corner_count=4;
		}
		else {
			corners[0]=&src_verts[entry.tri.i].x;
			corners[1]=&src_verts[entry.tri.j].x;
			corners[2]=&src_verts[entry.tri.k].x;
		}
		entry_tiles[e]=SortingRendererClass::_Entry_Tiles(corners,corner_count,&overlapping_node_clip[entry.idx]._11);
		entry_states[e]=overlapping_node_state[entry.idx];
	}
}

struct OpenRun
{
	unsigned short state;
	// (2026-11-25) the rows its entries reach, y0 to y1, and every column they reach in any
	// row: rows outside y0..y1 are empty and not kept, and an entry none of whose columns are among
	// them shares no tile with it, so neither is looked at
	unsigned char y0, y1;
	unsigned long long columns;
	unsigned long long rows[TILE_GRID];	// the tiles its entries cover, a bit a column (rows y0 to y1)
};

unsigned SortingRendererClass::_Group_Runs(const unsigned short* states,const SortTiles* tiles,
	unsigned count,unsigned* order)
{
	if (count>group_arrays_count) {
		delete[] group_entry_run;
		delete[] group_run_start;
		group_entry_run=W3DNEWARRAY unsigned[count];
		group_run_start=W3DNEWARRAY unsigned[count];
		group_arrays_count=count;
	}
	static OpenRun open_runs[RUN_LOOK_BACK];
	unsigned runs=0;
	for (unsigned e=0;e<count;++e) {
		const unsigned short state=states[e];
		const SortTiles& at=tiles[e];
		const unsigned long long columns=(2ull<<at.x1)-(1ull<<at.x0);
		unsigned run=runs;
		const unsigned oldest=(runs>RUN_LOOK_BACK) ? runs-RUN_LOOK_BACK : 0;
		for (unsigned r=runs;r-->oldest;) {
			const OpenRun& open=open_runs[r%RUN_LOOK_BACK];
			if (open.state==state) {
				run=r;
				break;
			}
			if ((state|open.state)&SORT_STATE_FIXED) break;
			bool shared=false;
			if ((open.columns&columns)!=0) {
				const unsigned from=MAX(at.y0,open.y0);
				const unsigned to=MIN(at.y1,open.y1);
				for (unsigned y=from;y<=to && !shared;++y) {
					shared=(open.rows[y]&columns)!=0;
				}
			}
			if (shared) break;
		}
		OpenRun& target=open_runs[run%RUN_LOOK_BACK];
		if (run==runs) {
			target.state=state;
			target.y0=at.y0;
			target.y1=at.y1;
			target.columns=columns;
			for (unsigned y=at.y0;y<=at.y1;++y) {
				target.rows[y]=columns;
			}
			group_run_start[run]=0;
			++runs;
		}
		else {
			// the rows the run reaches now and did not before start empty
			for (unsigned y=at.y0;y<target.y0;++y) {
				target.rows[y]=0;
			}
			for (unsigned y=target.y1+1u;y<=at.y1;++y) {
				target.rows[y]=0;
			}
			target.y0=MIN(target.y0,at.y0);
			target.y1=MAX(target.y1,at.y1);
			target.columns|=columns;
			for (unsigned y=at.y0;y<=at.y1;++y) {
				target.rows[y]|=columns;
			}
		}
		group_entry_run[e]=run;
		++group_run_start[run];
	}

	// Each run's entries in the order the sort gave them, the runs in the order they opened.
	unsigned start=0;
	for (unsigned r=0;r<runs;++r) {
		const unsigned entries_in_run=group_run_start[r];
		group_run_start[r]=start;
		start+=entries_in_run;
	}
	for (unsigned e=0;e<count;++e) {
		order[group_run_start[group_entry_run[e]]++]=e;
	}
	return runs;
}

// (Multi-Core 19) A class's later runs drawn from what its first run bound (DX11BackendClass::
// Arm_Run_Capture): the same device state every time, which the old way built from the render states
// again on each.  A packet holds for the batch it was taken in, since the next batch draws from other
// buffers.  A class that stays in order (Run_Stays_In_Order: a draw effect, a sun caster effect, or a
// texture that may be a render target) takes something from the picture under it and is drawn the old
// way every time.  "9:0" in a replay profile draws every run the old way, for comparison.
bool SortingRenderer_RunPackets = true;
unsigned SortingRenderer_PacketDraws = 0;		///< runs drawn from a packet, summed by the profile and zeroed each pass
static unsigned run_packet_generation = 0;
static unsigned class_packet_generation[MAX_OVERLAPPING_NODES];
static unsigned short class_packet_slot[MAX_OVERLAPPING_NODES];
static bool class_packet_filled[MAX_OVERLAPPING_NODES];
static std::vector<DX11RunPacket> run_packets;
static unsigned run_packets_used;
// (Multi-Core 23) The batch in which a class's first run was counted by its dry run (Draw_Runs_Deferred).
static unsigned class_dry_generation[MAX_OVERLAPPING_NODES];

static void Begin_Run_Packets()
{
	if (++run_packet_generation == 0) {
		memset(class_packet_generation,0,sizeof(class_packet_generation));
		run_packet_generation = 1;
	}
	run_packets_used = 0;
}

static DX11RunPacket* Run_Packet_Of(unsigned run_class)
{
	if (class_packet_generation[run_class] != run_packet_generation) {
		class_packet_generation[run_class] = run_packet_generation;
		class_packet_slot[run_class] = (unsigned short)run_packets_used;
		class_packet_filled[run_class] = false;
		if (run_packets.size() <= run_packets_used) {
			run_packets.resize(run_packets_used + 64);
		}
		++run_packets_used;
	}
	return &run_packets[class_packet_slot[run_class]];
}

// The run's state is any of its nodes': they are all one class.
static void Draw_Run(SortingNodeStruct* state,unsigned run_class,unsigned first_index,unsigned triangles,
	unsigned first_vertex,unsigned vertex_count)
{
	DX11RunPacket* packet=NULL;
	if (run_class==pooled_class && pool_lost) return;
	if (SortingRenderer_RunPackets && Direct3D11_Present_Is_Enabled()
			&& !(overlapping_node_state[run_class] & SortingRendererClass::SORT_STATE_FIXED)) {
		packet=Run_Packet_Of(run_class);
		if (class_packet_filled[run_class]) {
			if (Direct3D11_Draw_Run_Packet(*packet,triangles*3,first_index)) {
				// (Multi-Core 23) a class's first run whose dry run was counted already, the way
				// Draw_Runs_Deferred counts it, when that batch came back here after all
				if (class_dry_generation[run_class]==run_packet_generation) {
					class_dry_generation[run_class]=0;
				}
				else {
					DX8Wrapper::Count_Replayed_Draw(triangles,vertex_count,state->sorting_state.shader);
				}
				++SortingRenderer_PacketDraws;
				return;
			}
			class_packet_filled[run_class]=false;
		}
		Direct3D11_Arm_Run_Capture(*packet,first_index);
	}
	if (run_class==pooled_class) {			// (G336)
		RenderStateStruct& look=state->sorting_state;
		const ShaderClass own=look.shader;
		look.shader.Set_Cull_Mode(ShaderClass::CULL_MODE_DISABLE);			// the program's
		Apply_Render_State(look);
		look.shader=own;
		SunShadow::SetSmokeGlow(DX8Wrapper::_Get_D3D_Device(),false);
		Direct3D11_Set_Fire_Look(false);
		Direct3D11_Set_Emissive(false);
		Direct3D11_Set_Soft_Particles(false);
		static const float no_effect[4]={0.0f,0.0f,0.0f,0.0f};
		Direct3D11_Set_Draw_Effect(0,no_effect);
		Direct3D11_Set_Pool_Draw(true);
		DX8Wrapper::Draw_Triangles(first_index,triangles,first_vertex,vertex_count);
		Direct3D11_Set_Pool_Draw(false);
		if (packet) {
			class_packet_filled[run_class]=Direct3D11_Disarm_Run_Capture();
		}
		return;
	}
	Apply_Render_State(state->sorting_state);
	SunShadow::SetSmokeGlow(DX8Wrapper::_Get_D3D_Device(),state->glow);
	Direct3D11_Set_Fire_Look(state->fire);
	Direct3D11_Set_Emissive(state->emissive);
	Direct3D11_Set_Soft_Particles(state->quads);
	Direct3D11_Set_Draw_Effect(state->draw_effect,state->draw_effect_parameters);
	SunShadow::ReceiverExclusion sunReceivers(DX8Wrapper::_Get_D3D_Device(), state->excludeSunReceivers);
	SunShadow::CasterEffectScope casterEffect(DX8Wrapper::_Get_D3D_Device(), state->casterEffect);
	DX8Wrapper::Draw_Triangles(first_index,triangles,first_vertex,vertex_count);
	if (packet) {
		class_packet_filled[run_class]=Direct3D11_Disarm_Run_Capture();
	}
}

// (Multi-Core 23, 2026-11-23: helpers that prepare the GPU's work.)  A batch's runs drawn from
// command lists the helpers record (DX11BackendClass::Draw_Packet_Runs_Deferred) instead of a call at a
// time here.  First a dry run: each class's first run, in the order the loop in Flush_Sorting_Batch
// meets them, sets its state exactly as Draw_Run does and goes through the draw, which resolves the
// program, writes the constants and binds, keeps all of it in the class's packet, and draws nothing.
// The device state each first run sees is the one it saw before: only first runs ever changed the
// wrapper's state, and they still do, in the same order.  Then every run - first runs included - is
// drawn from its class's packet, the runs in the loop's order, cut into a few lists.  The GPU gets the
// same draws with the same states in the same order.  A batch with a class that stays in order (it
// reads the picture under it) is drawn here as before, and so is one whose packets cannot all be made
// or kept, or that the lists refuse.  "12:0" in a replay profile draws every batch here.
bool SortingRenderer_DeferredRuns = true;
unsigned SortingRenderer_DeferredBatches = 0;		///< batches drawn from the helpers' lists, summed by the profile
unsigned SortingRenderer_BatchesDrawnHere = 0;		///< batches big enough for the lists drawn here after all
unsigned SortingRenderer_DeferredRunsDrawn = 0;		///< runs drawn from the lists
unsigned SortingRenderer_DeferredLists = 0;			///< and the lists they took
static const unsigned DEFERRED_RUNS_LEAST = 768;	///< a batch with fewer runs is drawn here
static const unsigned DEFERRED_RUNS_A_LIST = 1024;	///< about this many runs to a list

struct PendingRun
{
	unsigned run_class;
	unsigned first_index;
	unsigned triangles;
	unsigned first_vertex;
	unsigned vertex_count;
};
static std::vector<PendingRun> pending_runs;
static std::vector<DX11PacketRun> pending_packet_runs;

static bool Draw_Runs_Deferred(const TempIndexStruct* entries,unsigned entry_count)
{
	if (!SortingRenderer_DeferredRuns || !SortingRenderer_RunPackets || !Direct3D11_Present_Is_Enabled()
			|| pooled_class!=NO_POOL			// (G336) few runs, and the lists do not know its tables
			|| entry_count<DEFERRED_RUNS_LEAST) {
		return false;
	}
	// The runs as the loop in Flush_Sorting_Batch cuts them.
	pending_runs.clear();
	{
		PendingRun run;
		run.run_class=overlapping_node_class[entries[0].idx];
		run.first_index=0;
		run.first_vertex=0;
		run.triangles=0;
		unsigned index_cursor=0;
		unsigned vertex_cursor=0;
		for (unsigned e=0;e<entry_count;++e) {
			const unsigned entry_class=overlapping_node_class[entries[e].idx];
			if (entry_class!=run.run_class) {
				run.vertex_count=vertex_cursor-run.first_vertex;
				pending_runs.push_back(run);
				run.first_index=index_cursor;
				run.first_vertex=vertex_cursor;
				run.triangles=0;
				run.run_class=entry_class;
			}
			run.triangles+=Entry_Is_Quad(entries[e]) ? 2 : 1;
			index_cursor+=Entry_Index_Count(entries[e]);
			vertex_cursor+=Entry_Vertex_Count(entries[e]);
		}
		run.vertex_count=vertex_cursor-run.first_vertex;
		pending_runs.push_back(run);
	}
	const unsigned run_count=(unsigned)pending_runs.size();
	if (run_count<DEFERRED_RUNS_LEAST) {
		return false;
	}
	for (unsigned r=0;r<run_count;++r) {
		if (overlapping_node_state[pending_runs[r].run_class] & SortingRendererClass::SORT_STATE_FIXED) {
			++SortingRenderer_BatchesDrawnHere;
			return false;
		}
	}

	// The dry run, each class's first run as Draw_Run draws it.
	for (unsigned r=0;r<run_count;++r) {
		const PendingRun& run=pending_runs[r];
		if (class_packet_generation[run.run_class]==run_packet_generation) {
			continue;
		}
		DX11RunPacket* packet=Run_Packet_Of(run.run_class);
		SortingNodeStruct* state=overlapping_nodes[run.run_class];
		Direct3D11_Arm_Run_Capture_Dry(*packet,run.first_index);
		Apply_Render_State(state->sorting_state);
		SunShadow::SetSmokeGlow(DX8Wrapper::_Get_D3D_Device(),state->glow);
		Direct3D11_Set_Fire_Look(state->fire);
		Direct3D11_Set_Emissive(state->emissive);
		Direct3D11_Set_Soft_Particles(state->quads);
		Direct3D11_Set_Draw_Effect(state->draw_effect,state->draw_effect_parameters);
		{
			SunShadow::ReceiverExclusion sunReceivers(DX8Wrapper::_Get_D3D_Device(), state->excludeSunReceivers);
			SunShadow::CasterEffectScope casterEffect(DX8Wrapper::_Get_D3D_Device(), state->casterEffect);
			DX8Wrapper::Draw_Triangles(run.first_index,run.triangles,run.first_vertex,run.vertex_count);
		}
		class_packet_filled[run.run_class]=Direct3D11_Disarm_Run_Capture();
		if (!class_packet_filled[run.run_class]) {
			++SortingRenderer_BatchesDrawnHere;
			return false;
		}
		class_dry_generation[run.run_class]=run_packet_generation;
	}

	// Every run from its packet, through the lists.
	pending_packet_runs.resize(run_count);
	for (unsigned r=0;r<run_count;++r) {
		const PendingRun& run=pending_runs[r];
		DX11PacketRun& packet_run=pending_packet_runs[r];
		packet_run.Packet=&run_packets[class_packet_slot[run.run_class]];
		packet_run.IndexCount=run.triangles*3;
		packet_run.FirstIndex=run.first_index;
	}
	unsigned lists=(run_count+DEFERRED_RUNS_A_LIST/2)/DEFERRED_RUNS_A_LIST;
	if (lists<2) {
		lists=2;
	}
	if (!Direct3D11_Draw_Packet_Runs_Deferred(&pending_packet_runs[0],run_count,lists)) {
		++SortingRenderer_BatchesDrawnHere;
		return false;
	}

	// Counted as Draw_Run counts them: a class's first run was counted by its dry run.
	for (unsigned r=0;r<run_count;++r) {
		const PendingRun& run=pending_runs[r];
		if (class_dry_generation[run.run_class]==run_packet_generation) {
			class_dry_generation[run.run_class]=0;
		}
		else {
			DX8Wrapper::Count_Replayed_Draw(run.triangles,run.vertex_count,overlapping_nodes[run.run_class]->sorting_state.shader);
		}
		++SortingRenderer_PacketDraws;
	}
	++SortingRenderer_DeferredBatches;
	SortingRenderer_DeferredRunsDrawn+=run_count;
	SortingRenderer_DeferredLists+=lists;
	return true;
}

// Draw one batch of the entries, in the order _Group_Runs gave them.
//
// Each entry's vertices are copied out of its node on their own - three for a triangle, four for a
// quad - so a run of entries covers one contiguous stretch of the batch's vertices and indices.  A
// quad's indices are the pattern PointGroupClass's own quad index buffers use.
//
// A run carries on across nodes of one class and ends where the class changes.  Thirty inferno
// cannons each with its own fire system on the same texture, interleaved in depth, used to be a
// draw every few triangles; _Group_Runs has already moved each entry back past the entries in
// other tiles to the last run of its class, so every pixel blends the same draws in the depth
// sort's order and the picture does not change.
static void Flush_Sorting_Batch(const TempIndexStruct* entries,unsigned entry_count,unsigned vertex_count,unsigned index_count)
{
	BatchCopyJob job;
	job.entries=entries;
	job.offsets=Compute_Batch_Offsets(entries,entry_count);
	job.entry_count=entry_count;
	job.vertices=NULL;
	job.indices=NULL;
	job.numbers=pooled_class!=NO_POOL ? Direct3D11_Open_Pool(false,vertex_count) : NULL;
	pool_lost=pooled_class!=NO_POOL && job.numbers==NULL;
	const int chunks=(int)((entry_count+ENTRIES_PER_COPY_CHUNK-1)/ENTRIES_PER_COPY_CHUNK);

	long long tCopyStart, tCopyEnd, tDrawEnd;
	tCopyStart = Clock_Ticks();

	DynamicVBAccessClass dyn_vb_access(BUFFER_TYPE_DYNAMIC_DX8,dynamic_fvf_type,(unsigned short)vertex_count);
	{
		DynamicVBAccessClass::WriteLockClass lock(&dyn_vb_access);

		// If you have a crash in here and "dest_verts" points to illegal memory area,
		// it is because D3D is in illegal state, and the only known cure is rebooting.
		// This illegal state is usually caused by Quake3-engine powered games such as MOHAA.
		job.vertices=(VertexFormatXYZNDUV2 *)lock.Get_Formatted_Vertex_Array();
		Run_Parallel(chunks,1,Copy_Batch_Vertices,&job);
	}
	if (job.numbers) {
		Direct3D11_Close_Pool(false);
		Direct3D11_Bind_Pool(pool_shelves,pool_shelf_count);
	}

	DynamicIBAccessClass dyn_ib_access(BUFFER_TYPE_DYNAMIC_DX8,(unsigned short)index_count);
	{
		DynamicIBAccessClass::WriteLockClass lock(&dyn_ib_access);
		job.indices=lock.Get_Index_Array();

		try {
		Run_Parallel(chunks,1,Write_Batch_Indices,&job);
		IndexBufferExceptionFunc();
		} catch(...) {
			IndexBufferExceptionFunc();
		}
	}

	DX8Wrapper::Set_Index_Buffer(dyn_ib_access,0); // Override with this buffer (do something to prevent need for this!)
	DX8Wrapper::Set_Vertex_Buffer(dyn_vb_access); // Override with this buffer (do something to prevent need for this!)

	tCopyEnd = Clock_Ticks();
	flush_profile_copy_ms += flushProfileElapsedMS(tCopyStart, tCopyEnd);

	DX8Wrapper::Apply_Render_State_Changes();
	Begin_Run_Packets();

	if (!Draw_Runs_Deferred(entries,entry_count)) {
	unsigned run_first_index=0;
	unsigned run_first_vertex=0;
	unsigned run_triangles=0;
	unsigned index_cursor=0;
	unsigned vertex_cursor=0;
	unsigned run_class=overlapping_node_class[entries[0].idx];
	for (unsigned e=0;e<entry_count;++e) {
		const unsigned entry_class=overlapping_node_class[entries[e].idx];
		if (entry_class!=run_class) {
			Draw_Run(overlapping_nodes[run_class],run_class,run_first_index,run_triangles,run_first_vertex,vertex_cursor-run_first_vertex);
			run_first_index=index_cursor;
			run_first_vertex=vertex_cursor;
			run_triangles=0;
			run_class=entry_class;
		}
		run_triangles+=Entry_Is_Quad(entries[e]) ? 2 : 1;
		index_cursor+=Entry_Index_Count(entries[e]);
		vertex_cursor+=Entry_Vertex_Count(entries[e]);
	}
	Draw_Run(overlapping_nodes[run_class],run_class,run_first_index,run_triangles,run_first_vertex,vertex_cursor-run_first_vertex);
	}
	SunShadow::SetSmokeGlow(DX8Wrapper::_Get_D3D_Device(),false);
	Direct3D11_Set_Fire_Look(false);
	Direct3D11_Set_Emissive(false);
	Direct3D11_Set_Soft_Particles(false);
	static const float no_effect[4]={0.0f,0.0f,0.0f,0.0f};
	Direct3D11_Set_Draw_Effect(0,no_effect);
	if (pool_candidate!=NO_POOL && !pool_ready) {			// (G336) the vertices are of the format its program takes: have it made
		RenderStateStruct& look=overlapping_nodes[pool_candidate]->sorting_state;
		const ShaderClass own=look.shader;
		look.shader.Set_Cull_Mode(ShaderClass::CULL_MODE_DISABLE);
		Apply_Render_State(look);
		look.shader=own;
		DX8Wrapper::Apply_Render_State_Changes();
		pool_ready=Direct3D11_Pool_Resolves();
		pool_candidate=NO_POOL;
	}

	tDrawEnd = Clock_Ticks();
	flush_profile_draw_ms += flushProfileElapsedMS(tCopyEnd, tDrawEnd);
}

// ----------------------------------------------------------------------------
//
// The pool used to go out as one dynamic vertex buffer and one 16 bit index buffer, so a node that
// would have taken either past 65535 was refused and not drawn: a screen with a hundred thousand
// particles on it drew about sixteen thousand of them.  EA had left the batching as a @todo right
// here.  Every triangle is still sorted against every other, back to front, and only then written out
// in batches, in that order.
//
// ----------------------------------------------------------------------------

// (G336) A test run's: the pool's entries as they come from the sort, for trying the grouping out by itself.
// It is where the lines go, NULL when none are asked for; this library has no log of its own.
static void Dump_Pool(const TempIndexStruct* sorted,unsigned runs)
{
	char line[1024];
	sprintf(line,"POOLDUMP FLUSH entries %u nodes %u runs %u",overlapping_entry_count,overlapping_node_count,runs);
	SortingRenderer_PoolDump(line);
	for (unsigned node=0;node<overlapping_node_count;++node) {
		if (overlapping_node_class[node]!=node) continue;
		const SortingNodeStruct* state=overlapping_nodes[node];
		char textures[400];
		unsigned at=0;
		textures[0]=0;
		for (int t=0;t<classify_textures && at<sizeof(textures)-120;++t) {
			TextureBaseClass* texture=state->sorting_state.Textures[t];
			if (texture) {
				at+=sprintf(textures+at," [%d %.60s %dx%d]",t,texture->Get_Texture_Name().Peek_Buffer(),texture->Get_Width(),texture->Get_Height());
			}
		}
		const D3DXMATRIX view=(D3DXMATRIX&)state->sorting_state.world*(D3DXMATRIX&)state->sorting_state.view;
		sprintf(line,"POOLDUMP CLASS %u shader %08x look %d%d%d%d%d effect %u fixed %d plain %d%s",node,state->sorting_state.shader.Get_Bits(),(int)state->quads,(int)state->glow,
			(int)state->fire,(int)state->emissive,(int)state->excludeSunReceivers,state->draw_effect,(int)overlapping_node_fixed[node],(int)(view._11==1.0f && view._22==1.0f && view._33==1.0f),textures);
		SortingRenderer_PoolDump(line);
	}
	unsigned at=(unsigned)sprintf(line,"POOLDUMP E");
	for (unsigned e=0;e<overlapping_entry_count;++e) {
		const TempIndexStruct& entry=sorted[e];
		const VertexFormatXYZNDUV2* src_verts=overlapping_node_vertices[entry.idx];
		const float* clip=&overlapping_node_clip[entry.idx]._11;
		float reach[4]={1.0e30f,1.0e30f,-1.0e30f,-1.0e30f};
		const unsigned corners=Entry_Is_Quad(entry) ? 4 : 3;
		for (unsigned c=0;c<corners;++c) {
			const VertexFormatXYZNDUV2& v=src_verts[Entry_Is_Quad(entry) ? entry.tri.i+c : c==0 ? entry.tri.i : c==1 ? entry.tri.j : entry.tri.k];
			const float w=v.x*clip[3]+v.y*clip[7]+v.z*clip[11]+clip[15];
			const float x=(v.x*clip[0]+v.y*clip[4]+v.z*clip[8]+clip[12])/w;
			const float y=(v.x*clip[1]+v.y*clip[5]+v.z*clip[9]+clip[13])/w;
			if (!(w>1.0e-3f) || !(x==x) || !(y==y)) { reach[0]=reach[1]=-2.0f; reach[2]=reach[3]=2.0f; break; }
			reach[0]=MIN(reach[0],x); reach[1]=MIN(reach[1],y); reach[2]=MAX(reach[2],x); reach[3]=MAX(reach[3],y);
		}
		int put[4];
		for (unsigned r=0;r<4;++r) put[r]=(int)(MAX(-2.0f,MIN(2.0f,reach[r]))*16384.0f);
		at+=sprintf(line+at," %u:%d,%d,%d,%d",(unsigned)overlapping_node_class[entry.idx],put[0],put[1],put[2],put[3]);
		if ((e&15)==15 || e+1==overlapping_entry_count) {
			SortingRenderer_PoolDump(line);
			at=(unsigned)sprintf(line,"POOLDUMP E");
		}
	}
}

// The pooled nodes' entries by their depths, nearest last, and the nodes' classes.
const TempIndexStruct* SortingRendererClass::Sort_Pool()
{
	TempIndexStruct* tis=Get_Temp_Index_Array(overlapping_entry_count);

	// Every entry's depth, with its indices kept relative to its own node's first vertex.  Each node
	// writes only its own entries, so once the offsets are known the nodes fill them in parallel.
	struct NodeDepthJob {
		static void Run(int node_id,void* context) {
		TempIndexStruct* tis=(TempIndexStruct*)context;
		SortingNodeStruct* state=overlapping_nodes[node_id];
		const VertexFormatXYZNDUV2* src_verts=overlapping_node_vertices[node_id];
		const unsigned polygon_array_offset=overlapping_node_entry_offsets[node_id];
		overlapping_node_hash[node_id]=Run_State_Hash(state,classify_textures);
		overlapping_node_fixed[node_id]=Run_Stays_In_Order(state,classify_textures);

		D3DXMATRIX d3d_mtx=(D3DXMATRIX&)state->sorting_state.world*(D3DXMATRIX&)state->sorting_state.view;
		const Matrix4x4& mtx=(const Matrix4x4&)d3d_mtx;
		const bool camera_space=(mtx[0][2] == 0.0f && mtx[1][2] == 0.0f && mtx[3][2] == 0.0f && mtx[2][2] == 1.0f);
		overlapping_node_clip[node_id]=d3d_mtx*sort_projection;

		if (state->quads) {
			const int quad_count=state->polygon_count/2;
			for (int q=0;q<quad_count;++q) {
				const VertexFormatXYZNDUV2 *v = src_verts + q*4;
				TempIndexStruct *tis_ptr = tis + polygon_array_offset + q;
				tis_ptr->tri.i = (unsigned short)(q*4);
				tis_ptr->tri.j = 0;
				tis_ptr->tri.k = QUAD_ENTRY;
				tis_ptr->idx = node_id;
				if (camera_space) {
					tis_ptr->z = (v[0].z + v[1].z + v[2].z + v[3].z)*0.25f;
				} else {
					tis_ptr->z = (mtx[0][2]*(v[0].x + v[1].x + v[2].x + v[3].x) +
												mtx[1][2]*(v[0].y + v[1].y + v[2].y + v[3].y) +
												mtx[2][2]*(v[0].z + v[1].z + v[2].z + v[3].z))*0.25f + mtx[3][2];
				}
				DEBUG_ASSERTCRASH((! _isnan(tis_ptr->z) && _finite(tis_ptr->z)), ("Quad has invalid center"));
			}
			return;
		}

		unsigned short* indices=NULL;
		SortingIndexBufferClass* index_buffer=static_cast<SortingIndexBufferClass*>(state->sorting_state.index_buffer);
		WWASSERT(index_buffer);
		indices=index_buffer->index_buffer;
		WWASSERT(indices);
		indices+=state->start_index;
		indices+=state->sorting_state.iba_offset;

		if (camera_space) {
			// The common case for particle systems.
			for (int i=0;i<state->polygon_count;++i) {
				unsigned short idx1=indices[i*3]-state->min_vertex_index;
				unsigned short idx2=indices[i*3+1]-state->min_vertex_index;
				unsigned short idx3=indices[i*3+2]-state->min_vertex_index;
				WWASSERT(idx1<state->vertex_count);
				WWASSERT(idx2<state->vertex_count);
				WWASSERT(idx3<state->vertex_count);
				const VertexFormatXYZNDUV2 *v1 = src_verts + idx1;
				const VertexFormatXYZNDUV2 *v2 = src_verts + idx2;
				const VertexFormatXYZNDUV2 *v3 = src_verts + idx3;
				unsigned array_index=i+polygon_array_offset;
				WWASSERT(array_index<overlapping_entry_count);
				TempIndexStruct *tis_ptr = tis + array_index;
				tis_ptr->tri.i = idx1;
				tis_ptr->tri.j = idx2;
				tis_ptr->tri.k = idx3;
				tis_ptr->idx = node_id;
				tis_ptr->z = (v1->z + v2->z + v3->z)/3.0f;
				DEBUG_ASSERTCRASH((! _isnan(tis_ptr->z) && _finite(tis_ptr->z)), ("Triangle has invalid center"));
			}
		} else {
			for (int i=0;i<state->polygon_count;++i) {
				unsigned short idx1=indices[i*3]-state->min_vertex_index;
				unsigned short idx2=indices[i*3+1]-state->min_vertex_index;
				unsigned short idx3=indices[i*3+2]-state->min_vertex_index;
				WWASSERT(idx1<state->vertex_count);
				WWASSERT(idx2<state->vertex_count);
				WWASSERT(idx3<state->vertex_count);
				const VertexFormatXYZNDUV2 *v1 = src_verts + idx1;
				const VertexFormatXYZNDUV2 *v2 = src_verts + idx2;
				const VertexFormatXYZNDUV2 *v3 = src_verts + idx3;
				unsigned array_index=i+polygon_array_offset;
				WWASSERT(array_index<overlapping_entry_count);
				TempIndexStruct *tis_ptr = tis + array_index;
				tis_ptr->tri.i = idx1;
				tis_ptr->tri.j = idx2;
				tis_ptr->tri.k = idx3;
				tis_ptr->idx = node_id;
				tis_ptr->z = (mtx[0][2]*(v1->x + v2->x + v3->x) +
											mtx[1][2]*(v1->y + v2->y + v3->y) +
											mtx[2][2]*(v1->z + v2->z + v3->z))/3.0f + mtx[3][2];
				DEBUG_ASSERTCRASH((! _isnan(tis_ptr->z) && _finite(tis_ptr->z)), ("Triangle has invalid center"));
			}
		}
		}
	};

	unsigned entry_offset=0;
	for (unsigned node_id=0;node_id<overlapping_node_count;++node_id) {
		SortingNodeStruct* state=overlapping_nodes[node_id];
		SortingVertexBufferClass* vertex_buffer=static_cast<SortingVertexBufferClass*>(state->sorting_state.vertex_buffers[0]);
		WWASSERT(vertex_buffer);
		VertexFormatXYZNDUV2* src_verts=vertex_buffer->VertexBuffer;
		WWASSERT(src_verts);
		src_verts+=state->sorting_state.vba_offset;
		src_verts+=state->sorting_state.index_base_offset;
		src_verts+=state->min_vertex_index;
		overlapping_node_vertices[node_id]=src_verts;
		overlapping_node_entry_offsets[node_id]=entry_offset;
		entry_offset+=state->quads ? state->polygon_count/2 : state->polygon_count;
	}
	classify_textures=DX8Wrapper::Get_Current_Caps()->Get_Max_Textures_Per_Pass();
	Run_Parallel((int)overlapping_node_count,NODES_PER_CLAIM,NodeDepthJob::Run,tis);

	/* (2026-11-25) The depth sort and the nodes' classes, which need nothing of each other, as two
		 items of one fork: whichever thread takes either, each writes only its own arrays. */
	struct SortAndClassifyJob {
		TempIndexStruct* items;
		const TempIndexStruct* sorted;
		static void Run(int part,void* context) {
			SortAndClassifyJob* job=(SortAndClassifyJob*)context;
			if (part==0) {
				job->sorted=Sort_By_Depth(job->items,temp_sort_scratch_array,overlapping_entry_count);
			} else {
				Classify_Nodes(overlapping_node_count,overlapping_node_state);
			}
		}
	};
	SortAndClassifyJob sort_and_classify;
	sort_and_classify.items=tis;
	sort_and_classify.sorted=NULL;
	Run_Parallel(2,1,SortAndClassifyJob::Run,&sort_and_classify);
	return sort_and_classify.sorted;
}

// ----------------------------------------------------------------------------
// (G412) The pool put together beside the picture.
//
// With the smoke of sixty-four bases in view the pool was the largest piece of a picture the main thread still made by itself, a quarter of
// its time at the usual camera: it had the particles' quads written and waited for them, told the wrapper each system's look so that its node
// could be filled out of the wrapper, sorted, told the classes apart and had the corners copied.  None of that needs the card, and all it is
// made from is settled once the walk of the models is planned: their see-through pieces (Stand_Ahead) and the particle systems.  So all of it
// is done on the picture's second hand now, into memory of the card's that the main thread has opened for it (Direct3D11_Open_Begun_Pool).
// What has come by other ways since - beams, streaks, what was not planned - the main thread puts between the others by its depths: the
// corners lie where they lie, and only the indices, which it lays last, say in what order they are drawn.
//
// The order is the pool's: the nodes as Settle_Sorted_List and Flush would have them, their entries by depth, those of one depth in the order
// of their nodes.  It stands only when all of the pool goes into the one draw.  When something does not, or anything it was made from is not
// what it was, the systems are inserted one by one and the pool goes the way it went before.
// ----------------------------------------------------------------------------

static const unsigned BEGUN_LATE_CORNERS=16384;			// room for what comes late
static const unsigned BEGUN_LATE_ROWS=512*(POOL_CLASS_ROWS+POOL_LIGHT_ROWS);
static const unsigned BEGUN_KINDS_MOST=256;					// the systems' looks

enum { BEGUN_RIGHT, BEGUN_NOT_BUILT, BEGUN_NO_ROOM, BEGUN_NO_DEPTH, BEGUN_LOOK, BEGUN_SHELF, BEGUN_CHANGED, BEGUN_LATE, BEGUN_WHYS };

struct BegunNode
{
	const VertexFormatXYZNDUV2* corners;
	const unsigned short* indices;		// NULL: quads, four corners each
	unsigned corner_count;
	unsigned entries;
	unsigned corner;									// the first of its corners in the room
	unsigned entry;										// the first of its entries
	unsigned kind;										// its class
	unsigned after;										// a system: which, counted from one; nought: a model's piece
	unsigned min_corner;							// what its indices are counted from
	float z;
	unsigned char group;							// nought: sorted, behind the eye; one: with nothing to be sorted by; two: sorted
};

struct BegunClass
{
	PooledClass pooled;
	PoolLook look;
	const SortingNodeStruct* node;
	unsigned told;
	unsigned bits;										// pooled.place without the picture's place
	int texture;											// in begun_textures
	int shape;												// or -1
};

struct BegunTexture
{
	TextureClass* texture;
	unsigned number;									// as Pool_Place_Of gives it; NO_POOL: the main thread has to ask
	bool moved;
};

struct BegunKey
{
	unsigned key;
	unsigned entry;
};

struct BegunEntry
{
	unsigned i,j,k;										// its corners in the room; k: NO_POOL for a quad, whose first is i
};

struct BegunPool
{
	bool open;
	bool expected;
	bool pieces;
	unsigned why;
	DX11BegunRoom room;
	unsigned corners_wanted;
	unsigned rows_wanted;
	D3DXMATRIX projection;
	unsigned long long views;
	unsigned generation;
	int sampling;
	unsigned node_count,class_count,entry_count,index_count,corner_count,row_count;
	unsigned shelves[POOL_SHELVES];
	unsigned shelf_count;
	const BegunKey* sorted;
	void (*insert)(void);
	void (*over)(void);
	// for the log
	unsigned asked,late_nodes,late_entries,nodes,entries,textures_asked,mapped;
	unsigned whys[BEGUN_WHYS];
};
static BegunPool begun;
static SortingNodeStruct* begun_quads_node=NULL;				// what the systems' looks are told from: made once and kept
static std::vector<BegunNode> begun_nodes;
static std::vector<BegunClass> begun_classes;
static std::vector<BegunTexture> begun_textures;
static std::vector<unsigned> begun_mapped;
static std::vector<BegunKey> begun_keys[2];
static std::vector<BegunEntry> begun_entries;
static std::vector<unsigned> begun_first;								// where each sorted entry's indices begin, and where all end
static std::vector<unsigned> begun_indices;
static std::vector<PendingDepth> begun_depths;

static void Describe_Begun(char* text,unsigned size)
{
	const float each=1.0f/(float)MAX(begun.whys[BEGUN_RIGHT],1u);
	snprintf(text,size,"; put together beside the picture %u of %u (not built %u, no room %u, no depth %u, a look %u, a shelf %u, changed %u, late %u): each %.0f entries of %.0f nodes, "
		"late %.1f of %.1f; %.1f textures asked again, %.1f mapped",begun.whys[BEGUN_RIGHT],begun.asked,begun.whys[BEGUN_NOT_BUILT],begun.whys[BEGUN_NO_ROOM],
		begun.whys[BEGUN_NO_DEPTH],begun.whys[BEGUN_LOOK],begun.whys[BEGUN_SHELF],begun.whys[BEGUN_CHANGED],begun.whys[BEGUN_LATE],begun.entries*each,begun.nodes*each,
		begun.late_entries*each,begun.late_nodes*each,begun.textures_asked*each,begun.mapped*each);
	begun.asked=begun.late_nodes=begun.late_entries=begun.nodes=begun.entries=begun.textures_asked=begun.mapped=0;
	memset(begun.whys,0,sizeof(begun.whys));
}

void SortingRendererClass::Drop_Begun()
{
	if (begun.open) {
		Direct3D11_Close_Begun_Pool();
	}
	begun.open=false;
	begun.expected=false;
	begun.why=BEGUN_NOT_BUILT;
	begun_passed=0;
}

bool SortingRendererClass::Open_Begun(VertexMaterialClass* material)
{
	Drop_Begun();
	if ((TheDrawingAsBefore2&(DRAWING2_AS_BEFORE_BEGUN|DRAWING2_AS_BEFORE_POOL|DRAWING2_AS_BEFORE_WHOLE))!=0 || material==NULL || !WW3D::Is_Sorting_Enabled()
			|| !Direct3D11_Present_Is_Enabled() || !Direct3D11_Pool_Plain() || WW3D::Is_Coloring_Enabled() || SortingRenderer_PoolDump!=NULL
			|| !pool_ready || Direct3D11_Pool_Refused()!=pool_refused_seen) {			// the pool as it was sees to its program
		return false;
	}
	if (begun_quads_node==NULL) {
		begun_quads_node=::new(malloc(sizeof(SortingNodeStruct))) SortingNodeStruct();
		RenderStateStruct& state=begun_quads_node->sorting_state;
		for (int stage=0;stage<MAX_TEXTURE_STAGES;++stage) {
			state.Textures[stage]=NULL;
		}
		for (int light=0;light<4;++light) {
			state.LightEnable[light]=false;
		}
		state.world.Make_Identity();			// the corners are in the view's space already
		state.view.Make_Identity();
		begun_quads_node->own_ambient=false;
	}
	begun_quads_node->sorting_state.material=material;			// it is there as long as the game is
	begun.corners_wanted=MAX(begun.corners_wanted,2*BEGUN_LATE_CORNERS);
	begun.rows_wanted=MAX(begun.rows_wanted,BEGUN_LATE_ROWS+4096u);
	if (!Direct3D11_Open_Begun_Pool(begun.corners_wanted,sizeof(VertexFormatXYZNDUV2),begun.rows_wanted,begun.room)) {
		return false;
	}
	begun.open=true;
	Matrix4x4 projection;
	DX8Wrapper::_Get_DX8_Transform(D3DTS_PROJECTION,projection);
	begun.projection=(D3DXMATRIX&)projection;
	begun.views=Direct3D11_Kept_View_Stamp();
	begun.generation=Direct3D11_Drawer_Generation();
	classify_textures=DX8Wrapper::Get_Current_Caps()->Get_Max_Textures_Per_Pass();
	return true;
}

// Where a texture's number lies in begun_textures, each once.
static int Begun_Texture_Of(TextureClass* texture)
{
	static const unsigned TABLE=1024;
	static unsigned short table[TABLE];			// one more than its number
	if (texture==NULL) {			// begin anew
		memset(table,0,sizeof(table));
		begun_textures.clear();
		return -1;
	}
	unsigned slot=(unsigned)(((size_t)texture>>4)*2654435761u>>16)&(TABLE-1);
	while (table[slot]!=0 && begun_textures[table[slot]-1].texture!=texture) {
		slot=(slot+1)&(TABLE-1);
	}
	if (table[slot]==0) {
		if (begun_textures.size()>=TABLE/2) return -1;
		BegunTexture its;
		its.texture=texture;
		its.number=NO_POOL;
		its.moved=false;
		/* This only reads what the main thread keeps in the texture, which may be putting another one on its shelf meanwhile: where any of
			 the three does not fit, and that is what the order they are written in makes sure of, the main thread is asked, and it asks again
			 for every one of them before the pool is drawn. */
		const TextureBaseClass::ShelfPlace& shelf=texture->Shelf;
		if (texture->Is_Kept_View(begun.views) && shelf.Turn==begun.generation && shelf.Written==texture->Get_Kept_Written() && shelf.Place>=0) {
			const unsigned at=(unsigned)shelf.Place>>POOL_SLICE_BITS;
			unsigned number=0;
			while (number<begun.shelf_count && begun.shelves[number]!=at) {
				++number;
			}
			if (number==begun.shelf_count && number<POOL_SHELVES) {
				begun.shelves[begun.shelf_count++]=at;
			}
			if (number<POOL_SHELVES) {
				its.number=(number<<POOL_SHELF_SHIFT)|((unsigned)shelf.Place&((1u<<POOL_SLICE_BITS)-1));
			}
		}
		begun_textures.push_back(its);
		table[slot]=(unsigned short)begun_textures.size();
	}
	return table[slot]-1;
}

static BegunKey* Sort_Begun_Keys(unsigned count)
{
	static unsigned histogram[DEPTH_RADIX_PASSES][DEPTH_RADIX_BUCKETS];
	memset(histogram,0,sizeof(histogram));
	BegunKey* from=begun_keys[0].data();
	BegunKey* to=begun_keys[1].data();
	for (unsigned i=0;i<count;++i) {
		for (unsigned pass=0;pass<DEPTH_RADIX_PASSES;++pass) {
			++histogram[pass][(from[i].key>>(pass*DEPTH_RADIX_BITS))&(DEPTH_RADIX_BUCKETS-1)];
		}
	}
	for (unsigned pass=0;pass<DEPTH_RADIX_PASSES;++pass) {
		unsigned* buckets=histogram[pass];
		unsigned offset=0;
		for (unsigned b=0;b<DEPTH_RADIX_BUCKETS;++b) {
			const unsigned in_bucket=buckets[b];
			buckets[b]=offset;
			offset+=in_bucket;
		}
		const unsigned shift=pass*DEPTH_RADIX_BITS;
		for (unsigned i=0;i<count;++i) {
			to[buckets[(from[i].key>>shift)&(DEPTH_RADIX_BUCKETS-1)]++]=from[i];
		}
		BegunKey* swap=from;
		from=to;
		to=swap;
	}
	return from;
}

struct BegunLookJob
{
	static void Run(int index,void*)
	{
		BegunClass& its=begun_classes[index];
		its.node=ahead_nodes[index];
		its.told=Pool_Look(its.pooled,its.look,its.node->sorting_state,false,false);
	}
};

// A node's corners into the room, each with its class' number, its entries by their depths, and the rows of a class that is its alone.
struct BegunNodeJob
{
	static void Run(int index,void* context)
	{
		const BegunNode& node=begun_nodes[index];
		const BegunClass& its=begun_classes[node.kind];
		memcpy(begun.room.Corners+(size_t)node.corner*sizeof(VertexFormatXYZNDUV2),node.corners,node.corner_count*sizeof(VertexFormatXYZNDUV2));
		unsigned* const numbers=begun.room.Numbers+node.corner;
		const unsigned number=its.pooled.rows;
		for (unsigned corner=0;corner<node.corner_count;++corner) {
			numbers[corner]=number;
		}
		BegunKey* const keys=begun_keys[0].data()+node.entry;
		BegunEntry* const entries=begun_entries.data()+node.entry;
		const VertexFormatXYZNDUV2* const corners=node.corners;
		if (node.indices==NULL) {
			for (unsigned quad=0;quad<node.entries;++quad) {
				const VertexFormatXYZNDUV2* const v=corners+quad*4;
				keys[quad].key=SortingRendererClass::_Depth_Sort_Key((v[0].z+v[1].z+v[2].z+v[3].z)*0.25f);
				keys[quad].entry=node.entry+quad;
				entries[quad].i=node.corner+quad*4;
				entries[quad].j=0;
				entries[quad].k=NO_POOL;
			}
			return;
		}
		Write_Class_Rows(its.pooled,its.node,(const PoolRowsJob*)context);
		// as the pool's own job finds them (Sort_Pool)
		const RenderStateStruct& state=its.node->sorting_state;
		const D3DXMATRIX d3d_mtx=(const D3DXMATRIX&)state.world*(const D3DXMATRIX&)state.view;
		const Matrix4x4& mtx=(const Matrix4x4&)d3d_mtx;
		const bool camera_space=(mtx[0][2]==0.0f && mtx[1][2]==0.0f && mtx[3][2]==0.0f && mtx[2][2]==1.0f);
		for (unsigned triangle=0;triangle<node.entries;++triangle) {
			const unsigned i=(unsigned short)(node.indices[triangle*3]-node.min_corner);
			const unsigned j=(unsigned short)(node.indices[triangle*3+1]-node.min_corner);
			const unsigned k=(unsigned short)(node.indices[triangle*3+2]-node.min_corner);
			const VertexFormatXYZNDUV2* const v1=corners+i;
			const VertexFormatXYZNDUV2* const v2=corners+j;
			const VertexFormatXYZNDUV2* const v3=corners+k;
			const float z=camera_space ? (v1->z+v2->z+v3->z)/3.0f
				: (mtx[0][2]*(v1->x+v2->x+v3->x)+
					mtx[1][2]*(v1->y+v2->y+v3->y)+
					mtx[2][2]*(v1->z+v2->z+v3->z))/3.0f+mtx[3][2];
			keys[triangle].key=SortingRendererClass::_Depth_Sort_Key(z);
			keys[triangle].entry=node.entry+triangle;
			entries[triangle].i=node.corner+i;
			entries[triangle].j=node.corner+j;
			entries[triangle].k=node.corner+k;
		}
	}
};

static const unsigned BEGUN_INDEX_CHUNK=1024;
struct BegunIndexJob
{
	static void Run(int chunk,void*)
	{
		const unsigned first=(unsigned)chunk*BEGUN_INDEX_CHUNK;
		const unsigned last=MIN(first+BEGUN_INDEX_CHUNK,begun.entry_count);
		for (unsigned at=first;at<last;++at) {
			const BegunEntry& entry=begun_entries[begun.sorted[at].entry];
			unsigned* const to=begun_indices.data()+begun_first[at];
			to[0]=entry.i;
			if (entry.k==NO_POOL) {
				to[1]=entry.i+1;
				to[2]=entry.i+2;
				to[3]=entry.i+2;
				to[4]=entry.i+3;
				to[5]=entry.i;
			}
			else {
				to[1]=entry.j;
				to[2]=entry.k;
			}
		}
	}
};

template <class T> static void Begun_Room_For(std::vector<T>& array,size_t count)
{
	if (array.size()<count) {
		array.resize(count+count/4+64);
	}
}

void SortingRendererClass::Build_Begun(const BegunQuads* systems,unsigned count,bool pieces)
{
	const unsigned piece_count=pieces ? ahead_count : 0;
	begun.pieces=pieces;
	begun.why=BEGUN_NOT_BUILT;
	begun.shelf_count=0;
	begun.sampling=-1;
	begun_mapped.clear();
	Begun_Texture_Of(NULL);

	// ---- the looks: a piece of a model has one of its own, the systems share a few
	Begun_Room_For(begun_classes,piece_count+BEGUN_KINDS_MOST);
	Begun_Room_For(begun_nodes,piece_count+count);
	Run_Parallel((int)piece_count,32,BegunLookJob::Run,NULL);
	unsigned classes=piece_count;
	static unsigned short kinds[1024];			// one more than the class' number
	memset(kinds,0,sizeof(kinds));

	// ---- the nodes in the pool's order: sorted and behind the eye, then those that have nothing to be sorted by as they came, then the others
	begun_depths.clear();
	for (unsigned piece=0;piece<piece_count;++piece) {
		const SortingNodeStruct* node=ahead_nodes[piece];
		if (node->bounding_sphere.Radius<=0.0f) continue;
		PendingDepth its;
		its.z=node->transformed_center.Z;
		its.order=piece;
		if (!(its.z==its.z)) {
			begun.why=BEGUN_NO_DEPTH;
			return;
		}
		begun_depths.push_back(its);
	}
	struct Deeper {
		bool operator()(const PendingDepth& a,const PendingDepth& b) const {
			if (a.z>b.z) return true;
			if (b.z>a.z) return false;
			return a.order<b.order;
		}
	};
	std::sort(begun_depths.begin(),begun_depths.end(),Deeper());

	unsigned nodes=0,corner=0,entry=0,index=0;
	struct Piece {			// a model's
		static void Add(BegunNode& to,unsigned piece,unsigned group,unsigned& corner,unsigned& entry,unsigned& index) {
			const SortingNodeStruct* node=ahead_nodes[piece];
			const RenderStateStruct& state=node->sorting_state;
			const SortingVertexBufferClass* vertex_buffer=static_cast<const SortingVertexBufferClass*>(state.vertex_buffers[0]);
			const SortingIndexBufferClass* index_buffer=static_cast<const SortingIndexBufferClass*>(state.index_buffer);
			to.corners=vertex_buffer->VertexBuffer+state.vba_offset+state.index_base_offset+node->min_vertex_index;
			to.indices=index_buffer->index_buffer+node->start_index+state.iba_offset;
			to.corner_count=node->vertex_count;
			to.entries=node->polygon_count;
			to.corner=corner;
			to.entry=entry;
			to.kind=piece;
			to.after=0;
			to.min_corner=node->min_vertex_index;
			to.z=node->transformed_center.Z;
			to.group=(unsigned char)group;
			corner+=to.corner_count;
			entry+=to.entries;
			index+=to.entries*3;
		}
	};
	size_t sphere=0;
	for (;sphere<begun_depths.size() && begun_depths[sphere].z>0.0f;++sphere) {
		Piece::Add(begun_nodes[nodes++],begun_depths[sphere].order,0,corner,entry,index);
	}
	if (begun_depths.size()<piece_count) {
		for (unsigned piece=0;piece<piece_count;++piece) {
			if (ahead_nodes[piece]->bounding_sphere.Radius<=0.0f) {
				Piece::Add(begun_nodes[nodes++],piece,1,corner,entry,index);
			}
		}
	}
	for (unsigned system=0;system<count;++system) {
		const BegunQuads& its=systems[system];
		if (its.Quads==0) continue;
		unsigned slot=((unsigned)((size_t)its.Texture>>4)*2654435761u^its.Shader*40503u^(its.Glow ? 977u : 0u))>>12&1023u;
		while (kinds[slot]!=0) {
			const BegunClass& kind=begun_classes[kinds[slot]-1];
			if (kind.look.texture==its.Texture && kind.bits==its.Shader && ((kind.pooled.switches&POOL_GLOWS)!=0)==its.Glow) break;
			slot=(slot+1)&1023u;
		}
		if (kinds[slot]==0) {
			if (classes-piece_count>=BEGUN_KINDS_MOST) {
				begun.why=BEGUN_LOOK;
				return;
			}
			BegunClass& kind=begun_classes[classes++];
			begun_quads_node->sorting_state.shader=ShaderClass(its.Shader);
			begun_quads_node->sorting_state.Textures[0]=its.Texture;
			kind.node=begun_quads_node;
			kind.told=Pool_Look(kind.pooled,kind.look,begun_quads_node->sorting_state,its.Glow,false);
			if (kind.told!=POOL_IN) {
				++pool_told[kind.told];
				begun.why=BEGUN_LOOK;
				return;
			}
			kind.bits=its.Shader;			// until its rows are told, below
			kinds[slot]=(unsigned short)classes;
		}
		BegunNode& to=begun_nodes[nodes++];
		to.corners=its.Corners;
		to.indices=NULL;
		to.corner_count=its.Quads*4;
		to.entries=its.Quads;
		to.corner=corner;
		to.entry=entry;
		to.kind=kinds[slot]-1u;
		to.after=system+1;
		to.min_corner=0;
		to.z=0.0f;
		to.group=1;
		corner+=to.corner_count;
		entry+=to.entries;
		index+=to.entries*6;
	}
	for (;sphere<begun_depths.size();++sphere) {
		Piece::Add(begun_nodes[nodes++],begun_depths[sphere].order,2,corner,entry,index);
	}

	// ---- where each class' rows lie, and its picture on the shelves
	unsigned rows=POOL_LIGHT_ROWS;			// the black lights of all that are not lit come first
	for (unsigned at=0;at<classes;++at) {
		BegunClass& its=begun_classes[at];
		if (its.told!=POOL_IN || (begun.sampling>=0 && its.look.samples!=begun.sampling)) {
			++pool_told[its.told!=POOL_IN ? its.told : (unsigned)POOL_OUT_SAMPLER];
			begun.why=BEGUN_LOOK;
			return;
		}
		begun.sampling=its.look.samples;
		its.bits=its.pooled.place;
		its.texture=Begun_Texture_Of(its.look.texture);
		its.shape=its.look.shape!=NULL ? Begun_Texture_Of(its.look.shape) : -1;
		if (its.texture<0 || (its.look.shape!=NULL && its.shape<0)) {
			begun.why=BEGUN_SHELF;
			return;
		}
		its.pooled.place=its.bits|(begun_textures[its.texture].number!=NO_POOL ? begun_textures[its.texture].number : 0);
		if (its.shape>=0 && begun_textures[its.shape].number!=NO_POOL) {
			its.pooled.shape=POOL_IS_THERE|begun_textures[its.shape].number;
		}
		its.pooled.rows=rows;
		rows+=POOL_CLASS_ROWS;
		its.pooled.light_rows=0;
		if (its.pooled.own_lights) {
			its.pooled.light_rows=rows;
			rows+=POOL_LIGHT_ROWS;
		}
		if (its.look.mapper!=NULL) {
			begun_mapped.push_back(at);
		}
	}
	begun.node_count=nodes;
	begun.class_count=classes;
	begun.entry_count=entry;
	begun.index_count=index;
	begun.corner_count=corner;
	begun.row_count=rows;
	if (corner+BEGUN_LATE_CORNERS>begun.room.CornerRoom || rows+BEGUN_LATE_ROWS>begun.room.RowRoom) {
		begun.corners_wanted=corner+corner/4+BEGUN_LATE_CORNERS;			// the next one has it
		begun.rows_wanted=rows+rows/4+BEGUN_LATE_ROWS;
		begun.why=BEGUN_NO_ROOM;
		return;
	}

	// ---- all of it into the room, and the entries by their depths
	Begun_Room_For(begun_keys[0],entry);
	Begun_Room_For(begun_keys[1],entry);
	Begun_Room_For(begun_entries,entry);
	Begun_Room_For(begun_first,(size_t)entry+1);
	Begun_Room_For(begun_indices,index);
	PoolRowsJob job;
	job.rows=begun.room.Rows;
	job.projection=(const float*)&begun.projection;
	job.ambient[0]=job.ambient[1]=job.ambient[2]=job.ambient[3]=0.0f;			// a piece has its own
	Write_Black_Lights(job.rows);
	for (unsigned at=piece_count;at<classes;++at) {
		Write_Class_Rows(begun_classes[at].pooled,begun_quads_node,&job);
	}
	Run_Parallel((int)nodes,8,BegunNodeJob::Run,&job);
	begun.sorted=Sort_Begun_Keys(entry);
	unsigned where=0;
	for (unsigned at=0;at<entry;++at) {
		begun_first[at]=where;
		where+=begun_entries[begun.sorted[at].entry].k==NO_POOL ? 6 : 3;
	}
	begun_first[entry]=where;
	Run_Parallel((int)((entry+BEGUN_INDEX_CHUNK-1)/BEGUN_INDEX_CHUNK),1,BegunIndexJob::Run,NULL);
	begun.why=BEGUN_RIGHT;
}

void SortingRendererClass::Expect_Begun(void (*insert)(void),void (*over)(void))
{
	begun.expected=true;
	begun.insert=insert;
	begun.over=over;
	begun_passed=0;
}

void SortingRendererClass::Pass_Begun()
{
	++begun_passed;
}

static inline bool Is_For_The_Pool(const SortingNodeStruct* node)
{
	const RenderStateStruct& state=node->sorting_state;
	return (state.index_buffer_type==BUFFER_TYPE_SORTING || state.index_buffer_type==BUFFER_TYPE_DYNAMIC_SORTING)
		&& (state.vertex_buffer_types[0]==BUFFER_TYPE_SORTING || state.vertex_buffer_types[0]==BUFFER_TYPE_DYNAMIC_SORTING);
}

// Of two entries at one depth: whether the one of the begun pool is the first, as the order of their nodes has it.
static bool Begun_Is_First(unsigned entry,const SortingNodeStruct* late)
{
	unsigned low=0,high=begun.node_count;			// the last node that begins at it or before
	while (high-low>1) {
		const unsigned middle=(low+high)/2;
		if (begun_nodes[middle].entry<=entry) low=middle; else high=middle;
	}
	const BegunNode& node=begun_nodes[low];
	const unsigned group=late->bounding_sphere.Radius<=0.0f ? 1 : late->transformed_center.Z>0.0f ? 0 : 2;
	if (node.group!=group) return node.group<group;
	if (group!=1 && node.z!=late->transformed_center.Z) return node.z>late->transformed_center.Z;
	return node.after<=late->after;
}

static void Place_Unsorted();

/// the late ones go back into the list in the order they stood in
static void Put_Back_Late()
{
	for (unsigned node=0;node<overlapping_node_count;++node) {
		sorted_list.Add_Tail(overlapping_nodes[node]);
	}
	overlapping_node_count=0;
	overlapping_entry_count=0;
}

unsigned SortingRendererClass::Flush_Begun()
{
	if (begun.why!=BEGUN_RIGHT) return begun.why;
	Matrix4x4 projection;
	DX8Wrapper::_Get_DX8_Transform(D3DTS_PROJECTION,projection);
	if (!begun.open || (begun.pieces && ahead_wait==NULL) || !Direct3D11_Pool_Plain() || WW3D::Is_Coloring_Enabled() || Direct3D11_Pool_Refused()!=pool_refused_seen
			|| memcmp(&projection,&begun.projection,sizeof(begun.projection))!=0 || overlapping_node_count!=0) {
		return BEGUN_CHANGED;
	}

	// ---- where the pictures lie now
	const unsigned long long views=Direct3D11_Kept_View_Stamp();
	const unsigned generation=Direct3D11_Drawer_Generation();
	pool_shelf_count=begun.shelf_count;
	memcpy(pool_shelves,begun.shelves,sizeof(pool_shelves));
	unsigned moved=0;
	for (size_t at=0;at<begun_textures.size();++at) {
		BegunTexture& its=begun_textures[at];
		const unsigned number=Pool_Place_Of(its.texture,views,generation);
		if (number==NO_POOL) return BEGUN_SHELF;
		its.moved=number!=its.number;
		its.number=number;
		moved+=its.moved ? 1 : 0;
	}
	begun.textures_asked+=moved;
	if (moved!=0) {
		for (unsigned at=0;at<begun.class_count;++at) {
			const BegunClass& its=begun_classes[at];
			if (begun_textures[its.texture].moved) {
				begun.room.Rows[its.pooled.rows*4]=its.bits|begun_textures[its.texture].number;
			}
			if (its.shape>=0 && begun_textures[its.shape].moved) {
				begun.room.Rows[its.pooled.rows*4+3]=POOL_IS_THERE|begun_textures[its.shape].number;
			}
		}
	}

	// ---- what came late
	sort_projection=begun.projection;
	Settle_Sorted_List();
	unsigned late=0;
	for (SortingNodeStruct* node=sorted_list.Head();node;node=node->Succ()) {
		if (!Is_For_The_Pool(node)) return BEGUN_LATE;
		++late;
	}
	for (SortingNodeStruct* node=unsorted_list.Head();node;node=node->Succ()) {
		if (!Is_For_The_Pool(node)) return BEGUN_LATE;
		++late;
	}
	if (late>MAX_OVERLAPPING_NODES) return BEGUN_LATE;
	const TempIndexStruct* sorted=NULL;
	static std::vector<unsigned> late_corner;
	unsigned corners=begun.corner_count;
	unsigned late_indices=0;
	if (late!=0) {
		Place_Unsorted();
		while (SortingNodeStruct* node=sorted_list.Head()) {
			node->Remove();
			Insert_To_Sorting_Pool(node);
		}
		sorted=Sort_Pool();
		BegunRows rows;
		rows.rows=begun.room.Rows;
		rows.first=begun.row_count;
		rows.most=begun.room.RowRoom;
		rows.sampling=begun.sampling;
		Pool_Classes(&rows);
		late_corner.resize(overlapping_node_count);
		for (unsigned node=0;node<overlapping_node_count;++node) {
			late_corner[node]=corners;
			corners+=overlapping_nodes[node]->vertex_count;
			late_indices+=overlapping_nodes[node]->polygon_count*3;
		}
		if (pooled_class==NO_POOL || pooled_nodes!=overlapping_node_count || corners>begun.room.CornerRoom) {
			Put_Back_Late();
			return BEGUN_LATE;
		}
		for (unsigned node=0;node<overlapping_node_count;++node) {
			const unsigned count=overlapping_nodes[node]->vertex_count;
			memcpy(begun.room.Corners+(size_t)late_corner[node]*sizeof(VertexFormatXYZNDUV2),overlapping_node_vertices[node],count*sizeof(VertexFormatXYZNDUV2));
			for (unsigned corner=0;corner<count;++corner) {
				begun.room.Numbers[late_corner[node]+corner]=overlapping_node_rows[node];
			}
		}
	}
	const unsigned total=begun.index_count+late_indices;
	unsigned* const indices=total!=0 ? Direct3D11_Open_Begun_Indices(total) : NULL;
	if (indices==NULL) {
		Put_Back_Late();
		return total!=0 ? BEGUN_NO_ROOM : BEGUN_NOT_BUILT;
	}

	// ---- what the textures' own movement says at this moment, which is the main thread's to ask: it notes the time
	for (size_t at=0;at<begun_mapped.size();++at) {
		BegunClass& its=begun_classes[begun_mapped[at]];
		Pool_Mapped(its.pooled,its.look.mapper);
		memcpy(begun.room.Rows+(its.pooled.rows+13)*4,&its.pooled.texture,sizeof(its.pooled.texture));
	}

	// ---- the late ones between the others
	unsigned* to=indices;
	unsigned taken=0;
	for (unsigned l=0;l<overlapping_entry_count;++l) {
		const TempIndexStruct& entry=sorted[l];
		const unsigned key=_Depth_Sort_Key(entry.z);
		const unsigned from=taken;
		while (taken<begun.entry_count && (begun.sorted[taken].key<key
				|| (begun.sorted[taken].key==key && Begun_Is_First(begun.sorted[taken].entry,overlapping_nodes[entry.idx])))) {
			++taken;
		}
		if (taken!=from) {
			const unsigned stretch=begun_first[taken]-begun_first[from];
			memcpy(to,begun_indices.data()+begun_first[from],stretch*sizeof(unsigned));
			to+=stretch;
		}
		const unsigned corner=late_corner[entry.idx];
		if (Entry_Is_Quad(entry)) {
			const unsigned first=corner+entry.tri.i;
			to[0]=first;
			to[1]=first+1;
			to[2]=first+2;
			to[3]=first+2;
			to[4]=first+3;
			to[5]=first;
			to+=6;
		}
		else {
			to[0]=corner+entry.tri.i;
			to[1]=corner+entry.tri.j;
			to[2]=corner+entry.tri.k;
			to+=3;
		}
	}
	memcpy(to,begun_indices.data()+begun_first[taken],(begun.index_count-begun_first[taken])*sizeof(unsigned));
	Direct3D11_Close_Begun_Indices();
	Direct3D11_Close_Begun_Pool();
	begun.open=false;

	// ---- and the one draw, in the look of the pool's program (Draw_Run)
	if (begun.class_count>(begun.pieces ? ahead_count : 0)) {
		Direct3D11_Take_Scene_Depth();			// there are quads: as Flush_Sorting_Pool
	}
	DX8Wrapper::Set_Index_Buffer((const IndexBufferClass*)NULL,0);
	DX8Wrapper::Set_Vertex_Buffer((const VertexBufferClass*)NULL);
	SortingNodeStruct* const any=begun.class_count!=0 ? const_cast<SortingNodeStruct*>(begun_classes[0].node) : overlapping_nodes[0];
	RenderStateStruct& look=any->sorting_state;
	const ShaderClass own=look.shader;
	look.shader.Set_Cull_Mode(ShaderClass::CULL_MODE_DISABLE);			// the program's
	Apply_Render_State(look);
	look.shader=own;
	SunShadow::SetSmokeGlow(DX8Wrapper::_Get_D3D_Device(),false);
	Direct3D11_Set_Fire_Look(false);
	Direct3D11_Set_Emissive(false);
	Direct3D11_Set_Soft_Particles(false);
	static const float no_effect[4]={0.0f,0.0f,0.0f,0.0f};
	Direct3D11_Set_Draw_Effect(0,no_effect);
	DX8Wrapper::Apply_Render_State_Changes();
	DX8Wrapper::Set_Vertex_Format(dynamic_fvf_type);
	if (DX8Wrapper::_Is_Triangle_Draw_Enabled()) {
		Direct3D11_Draw_Begun_Pool(total,sizeof(VertexFormatXYZNDUV2),pool_shelves,pool_shelf_count);
		DX8Wrapper::Count_Replayed_Draw((unsigned short)MIN(total/3,65535u),(unsigned short)MIN(corners,65535u),look.shader);
	}

	flush_profile_entries+=begun.entry_count+overlapping_entry_count;
	++pool_flushes;
	++pool_flushes_in;
	++pool_flushes_whole;
	++pool_runs;
	pool_entries+=begun.entry_count+overlapping_entry_count;
	pool_told[POOL_IN]+=begun.class_count;
	begun.late_nodes+=overlapping_node_count;
	begun.late_entries+=overlapping_entry_count;
	begun.nodes+=begun.node_count;
	begun.entries+=begun.entry_count;
	begun.mapped+=(unsigned)begun_mapped.size();
	for (unsigned node=0;node<overlapping_node_count;++node) {
		Give_Back_Node(overlapping_nodes[node]);
	}
	overlapping_node_count=0;
	overlapping_entry_count=0;
	if (begun.pieces) {			// they were in it
		ahead_wait=NULL;
		ahead_count=0;
	}
	return BEGUN_RIGHT;
}

void SortingRendererClass::Flush_Sorting_Pool()
{
	if (!overlapping_node_count) return;

	SNAPSHOT_SAY(("SortingSystem - Flush \n"));

	// The draws' projection, which no run sets, for the entries' tiles.
	Matrix4x4 projection;
	DX8Wrapper::_Get_DX8_Transform(D3DTS_PROJECTION,projection);
	sort_projection=(D3DXMATRIX&)projection;

	// Before any run resolves its program: the soft particles fade into this copy of the depth, and
	// a sorted mesh writing depth between two of their runs costs no second one.  A pool with no
	// billboards in it takes none.
	for (unsigned node=0;node<overlapping_node_count;++node) {
		if (overlapping_nodes[node]->quads) {
			Direct3D11_Take_Scene_Depth();
			break;
		}
	}

	flush_profile_entries += overlapping_entry_count;
	long long tSortStart, tSortEnd;
	tSortStart = Clock_Ticks();

	const TempIndexStruct* sorted=Sort_Pool();
	Pool_Classes();			// (G336)
	const bool whole=pooled_class!=NO_POOL && pooled_nodes==overlapping_node_count;

	// The runs, drawn from the radix sort's other buffer.  (G336) All of one class, they lie as the sort gave them.
	const TempIndexStruct* grouped=sorted;
	if (whole) {
		++pool_runs;
	}
	else {
		Reserve_Entry_Arrays(overlapping_entry_count);
		EntryTileJob tile_job;
		tile_job.entries=sorted;
		tile_job.entry_count=overlapping_entry_count;
		Run_Parallel((int)((overlapping_entry_count+ENTRIES_PER_COPY_CHUNK-1)/ENTRIES_PER_COPY_CHUNK),1,Find_Entry_Tiles,&tile_job);
		const unsigned run_total=_Group_Runs(entry_states,entry_tiles,overlapping_entry_count,entry_order);
		pool_runs+=run_total;
		if (SortingRenderer_PoolDump) Dump_Pool(sorted,run_total);
		TempIndexStruct* in_runs=(sorted==temp_index_array) ? temp_sort_scratch_array : temp_index_array;
		for (unsigned e=0;e<overlapping_entry_count;++e) {
			in_runs[e]=sorted[entry_order[e]];
		}
		grouped=in_runs;
	}

	tSortEnd = Clock_Ticks();
	flush_profile_sort_ms += flushProfileElapsedMS(tSortStart, tSortEnd);

	unsigned batch_start=0;
	while (batch_start<overlapping_entry_count) {
		unsigned batch_end=batch_start;
		unsigned batch_vertices=0;
		unsigned batch_indices=0;
		while (batch_end<overlapping_entry_count) {
			const unsigned vertices=Entry_Vertex_Count(grouped[batch_end]);
			const unsigned indices=Entry_Index_Count(grouped[batch_end]);
			if (batch_vertices+vertices>MAX_BATCH_VERTICES || batch_indices+indices>MAX_BATCH_INDICES) {
				break;
			}
			batch_vertices+=vertices;
			batch_indices+=indices;
			++batch_end;
		}
		Flush_Sorting_Batch(grouped+batch_start,batch_end-batch_start,batch_vertices,batch_indices);
		batch_start=batch_end;
	}

	// Release all references and return nodes back to the clean list for the frame...
	for (unsigned node_id=0;node_id<overlapping_node_count;++node_id) {
		Give_Back_Node(overlapping_nodes[node_id]);
	}
	overlapping_node_count=0;
	overlapping_entry_count=0;

	SNAPSHOT_SAY(("SortingSystem - Done flushing\n"));

}

// ----------------------------------------------------------------------------

// Put the unsorted nodes in where the sorted ones cross behind the camera, in the order they
// arrived.  Insert_Before takes care of the head, so the boundary node can be the head.
static void Place_Unsorted()
{
	if (unsorted_list.Head()) {
		SortingNodeStruct* at=sorted_list.Head();
		while (at && at->transformed_center.Z > 0.0f)
			at=at->Succ();

		while (SortingNodeStruct* state=unsorted_list.Head()) {
			state->Remove();
			if (at)
				state->Insert_Before(at);
			else
				sorted_list.Add_Tail(state);
		}
	}
}

void SortingRendererClass::Flush()
{
	WWPROFILE("SortingRenderer::Flush");
	Matrix4x4 old_view;
	Matrix4x4 old_world;
	DX8Wrapper::Get_Transform(D3DTS_VIEW,old_view);
	DX8Wrapper::Get_Transform(D3DTS_WORLD,old_world);
	const bool unseen=(TheDrawingAsBefore2 & DRAWING2_TEST_POOL_UNSEEN)!=0;		// (G335)
	if (unseen) Direct3D11_Test_Unseen(true);

	if (begun.expected && !ShaderClass::Is_Backface_Culling_Inverted()) {			// (G412)
		begun.expected=false;
		if (!begun.pieces) Take_Ahead();
		const bool old_enable=DX8Wrapper::_Is_Triangle_Draw_Enabled();
		DX8Wrapper::_Enable_Triangle_Draw(_EnableTriangleDraw);
		const unsigned why=Flush_Begun();
		DX8Wrapper::_Enable_Triangle_Draw(old_enable);
		++begun.asked;
		++begun.whys[why];
		void (*const insert)(void)=begun.insert;
		void (*const over)(void)=begun.over;
		Drop_Begun();
		if (why==BEGUN_RIGHT) over(); else insert();
	}

	Take_Ahead();			// (G409)
	Settle_Sorted_List();

	Place_Unsorted();

	while (SortingNodeStruct* state=sorted_list.Head()) {
		state->Remove();
		
		if ((state->sorting_state.index_buffer_type==BUFFER_TYPE_SORTING || state->sorting_state.index_buffer_type==BUFFER_TYPE_DYNAMIC_SORTING) &&
			(state->sorting_state.vertex_buffer_types[0]==BUFFER_TYPE_SORTING || state->sorting_state.vertex_buffer_types[0]==BUFFER_TYPE_DYNAMIC_SORTING)) {
			if (overlapping_node_count>=MAX_OVERLAPPING_NODES) {
				// (G364) full: what is in it, the farther ones, is drawn, and there is room again.  What found it full was not drawn at all.
				const bool was_enabled=DX8Wrapper::_Is_Triangle_Draw_Enabled();
				DX8Wrapper::_Enable_Triangle_Draw(_EnableTriangleDraw);
				Flush_Sorting_Pool();
				DX8Wrapper::_Enable_Triangle_Draw(was_enabled);
			}
			Insert_To_Sorting_Pool(state);
		}
		else {
			DX8Wrapper::Set_Render_State(state->sorting_state);
			SunShadow::ReceiverExclusion sunReceivers(DX8Wrapper::_Get_D3D_Device(), state->excludeSunReceivers);
			SunShadow::CasterEffectScope casterEffect(DX8Wrapper::_Get_D3D_Device(), state->casterEffect);
			DX8Wrapper::Draw_Triangles(state->start_index,state->polygon_count,state->min_vertex_index,state->vertex_count);
			DX8Wrapper::Release_Render_State();
			Release_Refs(state);
			clean_list.Add_Head(state);
		}
	}

	bool old_enable=DX8Wrapper::_Is_Triangle_Draw_Enabled();
	DX8Wrapper::_Enable_Triangle_Draw(_EnableTriangleDraw);
	Flush_Sorting_Pool();
	DX8Wrapper::_Enable_Triangle_Draw(old_enable);
	if (unseen) Direct3D11_Test_Unseen(false);

	DX8Wrapper::Set_Index_Buffer(0,0);
	DX8Wrapper::Set_Vertex_Buffer(0);
	total_sorting_vertices=0;

	DynamicIBAccessClass::_Reset(false);
	DynamicVBAccessClass::_Reset(false);


	DX8Wrapper::Set_Transform(D3DTS_VIEW,old_view);
	DX8Wrapper::Set_Transform(D3DTS_WORLD,old_world);

}

// ----------------------------------------------------------------------------

void SortingRendererClass::Deinit()
{
	SortingNodeStruct *head = NULL;

	Settle_Sorted_List();

	//
	//	Flush the sorted list
	//
	while ((head = sorted_list.Head ()) != NULL) {
		sorted_list.Remove_Head ();
		delete head;
	}

	//
	//	Flush the unsorted list
	//
	while ((head = unsorted_list.Head ()) != NULL) {
		unsorted_list.Remove_Head ();
		delete head;
	}

	//
	//	Flush the clean list
	//
	while ((head = clean_list.Head ()) != NULL) {
		clean_list.Remove_Head ();
		delete head;
	}

	delete[] temp_index_array;
	temp_index_array=NULL;
	delete[] temp_sort_scratch_array;
	temp_sort_scratch_array=NULL;
	temp_index_array_count=0;
	delete[] batch_offsets;
	batch_offsets=NULL;
	batch_offsets_count=0;
	Release_Entry_Arrays();
}


// ----------------------------------------------------------------------------
//
// Insert a VolumeParticle triangle into the sorting system.
//
// ----------------------------------------------------------------------------

void SortingRendererClass::Insert_VolumeParticle(
	const SphereClass& bounding_sphere,
	unsigned short start_index, 
	unsigned short polygon_count,
	unsigned short min_vertex_index,
	unsigned short vertex_count,
	unsigned short layerCount)
{
	if (!WW3D::Is_Sorting_Enabled()) {
		DX8Wrapper::Draw_Triangles(start_index,polygon_count,min_vertex_index,vertex_count);
		return;
	}

	//FOR VOLUME_PARTICLE LOGIC:
	// WE MUST MULTIPLY THE VERTCOUNT AND POLYCOUNT BY THE VOLUME_PARTICLE DEPTH
	DX8_RECORD_SORTING_RENDER( polygon_count * layerCount,vertex_count * layerCount);//THIS IS VOLUME_PARTICLE SPECIFIC

	SortingNodeStruct* state=Get_Sorting_Struct();
	DX8Wrapper::Get_Render_State(state->sorting_state);
	state->excludeSunReceivers = SunShadow::ReceiversExcluded(DX8Wrapper::_Get_D3D_Device());
	state->casterEffect = SunShadow::GetCasterEffect(DX8Wrapper::_Get_D3D_Device());

 	WWASSERT(
		((state->sorting_state.index_buffer_type==BUFFER_TYPE_SORTING || state->sorting_state.index_buffer_type==BUFFER_TYPE_DYNAMIC_SORTING) &&
		(state->sorting_state.vertex_buffer_types[0]==BUFFER_TYPE_SORTING || state->sorting_state.vertex_buffer_types[0]==BUFFER_TYPE_DYNAMIC_SORTING)));

	state->bounding_sphere=bounding_sphere;
	state->start_index=start_index;
	state->min_vertex_index=min_vertex_index;
	state->polygon_count=polygon_count * layerCount;//THIS IS VOLUME_PARTICLE SPECIFIC
	state->vertex_count=vertex_count * layerCount;//THIS IS VOLUME_PARTICLE SPECIFIC
	state->quads=false;
	state->glow=false;
	state->fire=false;
	state->emissive=false;
	state->hard_edge=false;
	No_Draw_Effect(state);

	SortingVertexBufferClass* vertex_buffer=static_cast<SortingVertexBufferClass*>(state->sorting_state.vertex_buffers[0]);
	WWASSERT(vertex_buffer);
	WWASSERT(state->vertex_count<=vertex_buffer->Get_Vertex_Count());

	// Transform the center point to view space for sorting

	D3DXMATRIX mtx=(D3DXMATRIX&)state->sorting_state.world*(D3DXMATRIX&)state->sorting_state.view;
	D3DXVECTOR3 vec=(D3DXVECTOR3&)state->bounding_sphere.Center;
	D3DXVECTOR4 transformed_vec;
	D3DXVec3Transform(
		&transformed_vec,
		&vec,
		&mtx); 
	state->transformed_center=Vector3(transformed_vec[0],transformed_vec[1],transformed_vec[2]);


	// BUT WHAT IS THE DEAL WITH THE VERTCOUNT AND POLYCOUNT BEING N BUT TRANSFORMED CENTER COUNT == 1

	//THE TRANSFORMED CENTER[2] IS THE ZBUFFER DEPTH
	
	/// @todo lorenzen sez use a bucket sort here... and stop copying so much data so many times

	// Its place in sorted_list is found when the list is read (Settle_Sorted_List).
	if (SortingRenderer_DeferredPlacement) {
		pending_sorted.push_back(state);
	}
	else {
		Settle_Sorted_List();		// nothing waits, unless the switch was thrown since the last flush
		Walk_Into_Sorted_List(state);
	}
}
