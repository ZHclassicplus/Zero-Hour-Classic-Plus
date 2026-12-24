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

/*
** The one Direct3D 11 device and backend the process has, and the switch that asks for them.
**
** WW3D2 cannot see GlobalData, so -dx11 arrives the way -msaa and -ffshader do: pushed in from
** W3DDisplay::init before the device is made.  Asking for it is not the same as getting it - a
** machine with no Direct3D 11 driver and no WARP has neither - so Is_Active answers what actually
** happened rather than what was asked for, and everything that branches on the backend branches on
** that.
**
** The funnel is not finished while this is here: the engine still reaches the Direct3D 9 device
** past DX8Wrapper, and until those calls go through the wrapper a -dx11 run has a backend that
** only the wrapper's own state calls reach.
**
** Measured 2026-09-22, before the port changed the renderer: 125 references to _Get_D3D_Device()/_Get_D3D() in
** GeneralsMD/Code, 89 of them outside dx8wrapper.{cpp,h}, which between them make 148 calls on the
** device - 47 straight through the accessor and 101 through a pointer captured into a local or a
** member first.  There are 22 DX8CALL sites outside the wrapper on top of that.
**
** This comment used to say 236, counted on 2026-09-09 by bfb60e17, which is the same measure taken
** before ef8303a9 removed 111 of them the same day.  A call-site survey (D1) recorded the
** categories, the file list and the order the rest of them move in; re-measure rather than quoting
** either number.
**
** What the shutdown log reports - the refusal counters and the foreign shader list at the bottom
** of this header, written out by W3DDisplay - says how far that has got on any given run rather
** than leaving it to be guessed.  (An earlier draft of this comment named an Enable_Reports; there
** has never been one.)
*/

#ifndef DX11RUNTIME_H
#define DX11RUNTIME_H

#if defined(_WIN32)
#include <windows.h>
#endif
// RenderWindow, RenderRect and RenderPoint: on Windows HWND, RECT and POINT themselves (A0).  Off
// Windows there is no Direct3D 11, and dx11runtime_posix.cpp answers every call as a machine without
// it would: nothing is ever active.
#include "Platform/RenderTypes.h"

#include <string>

class DX11BackendClass;
class DX11BufferTwinClass;
class DX11DeviceClass;

// Asked for on the command line, before any device exists.
void Direct3D11_Enable(bool enabled);
bool Direct3D11_Is_Enabled();

// Built once the window and its size are known.  False means the machine could not make one, and
// the caller carries on with Direct3D 9 rather than failing to start.
bool Direct3D11_Create(RenderWindow window, unsigned width, unsigned height);
void Direct3D11_Release();

// The scene's multisampling, asked for before Create (DX11DeviceClass::Request_Sample_Count): 0 or 1
// is none, otherwise 2 to 16.  Sample_Count is what the device granted, 0 for none or no device.
void Direct3D11_Set_Sample_Count(unsigned samples);
unsigned Direct3D11_Sample_Count();

// The swap chain's buffers at a new resolution.  Nothing if they already are that size.
bool Direct3D11_Resize(unsigned width, unsigned height);

// True only between a successful Create and the Release that follows it.
bool Direct3D11_Is_Active();

// (G246) Test runs only ("900006:M", W3DDisplay.cpp): bits of the drawing done as it was before, so that both ways can take turns
// within one run.  0 in play.
enum { DRAWING_AS_BEFORE_2D = 1, DRAWING_AS_BEFORE_VIEW = 2, DRAWING_AS_BEFORE_ROWS = 4, DRAWING_AS_BEFORE_DECALS = 8, DRAWING_AS_BEFORE_ALONE = 16, DRAWING_AS_BEFORE_LOOKS = 32,
	DRAWING_AS_BEFORE_BLENDED = 64, DRAWING_AS_BEFORE_LIKE = 128, DRAWING_AS_BEFORE_MOTION = 256,
	DRAWING_AS_BEFORE_BESIDE = 512, DRAWING_AS_BEFORE_HUD = 1024,		// 2048 and 4096: a map's own walls (W3DDisplay.cpp, G272)
	DRAWING_AS_BEFORE_PLACED = 8192,		// 16384: the main thread's priority (W3DDisplay.cpp, G279)
	DRAWING_AS_BEFORE_SOONER = 32768,		// (G281) the poses, the walk and the decals begun when the ground is drawn already
	DRAWING_AS_BEFORE_NOTES = 65536,		// (G282) every drawable's fog noted anew for each picture (GameClient.cpp)
	DRAWING_AS_BEFORE_GROUND = 131072,	// (G289) the relit tiles of the ground sent to the card one after the other
	DRAWING_AS_BEFORE_POOLED = 262144,	// (G288) every model in view takes its step on the main thread (W3DView.cpp)
	DRAWING_AS_BEFORE_DUE = 524288,		// (G290) a hair before a whole tick the picture is blended, and the tick then runs behind it (W3DDisplay.cpp)
	DRAWING_AS_BEFORE_FOG = 1048576,		// (G292) the fog laid over every tile of the ground in view, the clear ones as well (HeightMap.cpp)
	DRAWING_AS_BEFORE_NUMBERED = 2097152,	// (G293) the units in a flush a player, not all in one (W3DScene.cpp)
	DRAWING_AS_BEFORE_POINTS = 4194304,	// (G294) the trails' points put together on the main thread (W3DParticleSys.cpp)
	DRAWING_AS_BEFORE_EVEN = 8388608,		// (G298) the models stand still in the pictures beside a tick (W3DDisplay.cpp)
	DRAWING_AS_BEFORE_SPREAD = 16777216,	// (G296) the particles take their step in a tick's first picture (W3DDisplay.cpp)
	DRAWING_AS_BEFORE_POSED = 33554432,	// (G299) the skeletons and the running textures move once a tick (W3DDisplay.cpp)
	DRAWING_AS_BEFORE_PUFFS = 67108864,	// (G300) and so do the particles (W3DParticleSys.cpp)
	DRAWING_AS_BEFORE_PLACES = 134217728,	// (G301) every walk of what is in view asks each drawable where it is (GameClient.cpp)
	DRAWING_AS_BEFORE_FROST = 268435456,	// (G307) the glass copies and frosts the whole screen (W3DGlass.cpp)
	DRAWING_AS_BEFORE_DRAWER = 536870912,	// (G308) the rigid models a draw a piece, not a draw a kind (W3DScene.cpp)
	DRAWING_AS_BEFORE_SOLDIERS = 1073741824 };	// (G311) the soldiers' models are bent by the processor (meshdrawer.cpp)
static const unsigned DRAWING_AS_BEFORE_HANDS = 2147483648u;	// (G312) the shadows on the second hand behind the walk's plan (W3DVolumetricShadow.cpp)
extern unsigned TheDrawingAsBefore;
// (G314) and the next thirty-two ("900018:M", with or without 900006 or 900008)
enum { DRAWING2_AS_BEFORE_LATE = 0,		// (G314) the pieces that blend a draw a piece (meshdrawer.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_TURNS = 0,			// (G424) a picture's own streams are emptied every picture (dx11drawer.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_KEPT_ORDER = 1,	// (G435) the kept interface is drawn piece by piece as it was asked for, and what lies under a glass is copied for each (render2d.cpp, W3DInGameUI.cpp)
	DRAWING2_AS_BEFORE_WHOLE = 0,			// (G411) what a lamp lights, a flag of two pictures and whatever finds one left over in the second stage stay out of the pool's one draw (sortingrenderer.cpp): no longer asked for, its bit is the one above
	DRAWING2_AS_BEFORE_WAIT = 0,				// (G315) the poses begun after the frame's updates, the walk's plan waited for before the outlines' boxes (W3DScene.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_STEALTH = 2,			// (G437) what stealth looks at takes its step on the main thread (Drawable.cpp)
	DRAWING2_AS_BEFORE_OPEN = 0,				// (G316) no drawer and no plan beside the picture where no building is in view (W3DScene.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_BEGUN = 4,				// (G412) the particles' quads written and the sorting pool put together by the main thread (sortingrenderer.cpp, W3DParticleSys.cpp)
	DRAWING2_AS_BEFORE_FADED = 0,			// (G317) the see-through objects one after the other on the main thread (W3DScene.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_PARTICLES = 8,		// (G427) the particles take their step before anything is recorded to be drawn over the models (W3DDisplay.cpp)
	DRAWING2_AS_BEFORE_PASSES = 0,			// (G413) a mesh of two passes goes to the texture categories, both of them (meshdrawer.cpp): no longer asked for, its bit is the one above
	DRAWING2_AS_BEFORE_WHEELS = 0,			// (G319) whatever has treads, wheels or wings takes its step on the main thread (Drawable.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_LEVELS = 16,			// (G428) the meshes with a sort level are drawn by the main thread, one after the other (mesh.cpp)
	DRAWING2_AS_BEFORE_OVER_WORLD = 0,	// (G414) what the interface draws over the world is put together when its turn comes (W3DView.cpp): no longer asked for, its bit is the one above
	DRAWING2_AS_BEFORE_QUIET = 0,			// (G321) so does whatever has a sound of its own, a mark or an end (Drawable.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_KEPT = 32,			// (G415) every model planned and its parts' bounds asked for anew in every picture (meshdrawer.cpp, W3DScene.cpp)
	DRAWING2_AS_BEFORE_GROUND_FIRST = 0,		// (G330) the ground takes its step before the walk's plan is begun (W3DScene.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_JOINED_HERE = 0,	// (G416) what was laid by for over the world is joined by the main thread (W3DDisplay.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_PLANTS = 64,			// (G463) a map's many plants are written anew whenever others come into view, not kept by area (W3DTreeBuffer.cpp)
	DRAWING2_AS_BEFORE_RESOLVE = 0,			// (G328) the scene's samples are added up by a program of ours on the way to the screen (dx11post.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_TINTED = 128,		// (G420) a tinted object is drawn by the main thread (W3DScene.cpp)
	DRAWING2_AS_BEFORE_FLOORS = 0,		// (G334) a house's shadow goes through the rock it stands on, down to the ground below (W3DVolumetricShadow.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_GLOWS = 0,		// (G454) what a detector sees glows by draws of the main thread's own, two a mesh (W3DScene.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_COLOURS = 0,		// (G459) the outlines' colours and boxes are the main thread's, and all that is in view is gone through once more (W3DScene.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_SHORE = 1024,		// (G462) the clear strip along the shore is squares of its own over the ground (HeightMap.cpp)
	DRAWING2_AS_BEFORE_DEPTHS = 0,			// (G338) the scene's depths made one a pixel also for nobody (Direct3D11_Occlude_Scene): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_ICONS = 65536,			// (G451) what the units wear is recorded by the main thread, one after the other (W3DView.cpp)
	DRAWING2_AS_BEFORE_UNDER = 0,					// (G337) the whole scene copied for the heat's smudges (dx11backend.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_SCENE = 32768,			// (G446) the scene's list is read from its links anew whenever something came or left (W3DScene.cpp)
	DRAWING2_AS_BEFORE_POOL = 16384,			// (G336) the sorting pool's quads and triangles class by class (sortingrenderer.cpp)
	DRAWING2_TEST_POOL_UNSEEN = 4096,		// (G335) a test run's: the sorting pool's draws go to the card and fill no pixel, for what the draws themselves cost it (sortingrenderer.cpp)
	DRAWING2_TEST_INTERFACE_UNSEEN = 8192,	// and the interface's (W3DDisplay.cpp)
	DRAWING2_AS_BEFORE_TRIMMED = 0,	// (G332) a particle's quad is as large as its picture, whatever the picture holds (W3DParticleSys.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_FAMILIES = 0,	// (G453) every kind of the mesh drawer's is set up from nothing, in the order they were first met (meshdrawer.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_RENEWED = 2048,			// (G457) a dynamic buffer that is written anew is given other memory by the driver each time (dx11twin.h)
	DRAWING2_AS_BEFORE_SQUARES = 0,		// (G331) the sun's darkening asks every pixel of the view, and draws over the lit ones too (W3DVolumetricShadow.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_CLIPS = 0,				// (G449) how many missiles a launcher shows is work for the main thread in every step (Drawable.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_FOURTH = 512,			// (G456) the decals stand before the lights on the third hand, and the icons are laid by while the walk's plan is waited for (W3DScene.cpp)
	DRAWING2_AS_BEFORE_ANYWHERE = 8388608,	// (G353) a save's helpers on any core (JobSystem.cpp)
	DRAWING2_AS_BEFORE_ROOM = 16777216,		// (G363) EA's 512 of a kind in the view's lists (W3DScene.cpp)
	DRAWING2_AS_BEFORE_REST = 33554432,		// (G426) the instanced draws' rows and the sun's casters are emptied every time (dx11backend.cpp)
	DRAWING2_AS_BEFORE_NEIGHBOURS = 0,			// (G375) every group of the mesh drawer's is a draw of its own (meshdrawer.cpp): no longer asked for, its bit is the one above
	DRAWING2_AS_BEFORE_AHEAD = 67108864,	// (G368) the walk's plan waits for every mesh's lines in memory one after the other (W3DScene.cpp, hlod.cpp, meshdrawer.cpp)
	DRAWING2_AS_BEFORE_ROWS = 134217728,	// (G419) the ground in runs of eight tiles, looked for in every pass, and every tile's fog asked for in every picture (HeightMap.cpp)
	DRAWING2_AS_BEFORE_LIGHTS = 0,				// (G371) the walk's lighting is the plan's own first step, behind the poses (W3DScene.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_TOLD = 268435456,	// (G421) what stays in a player's fog is told so by the main thread (GameClient.cpp)
	DRAWING2_AS_BEFORE_MEANWHILE = 0,			// (G377) what is drawn over the units is put together when its turn comes, not while the walk's plan is waited for (W3DView.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_GHOSTS = 1073741824,	// (G422) the buildings remembered in the fog are drawn by the main thread, one after the other (W3DScene.cpp)
	DRAWING2_AS_BEFORE_JOINED = 536870912,	// (G373) what is drawn over the units is a draw a piece, the interface's queue a draw a change of texture (W3DView.cpp, render2d.cpp)
	DRAWING2_AS_BEFORE_WAITED = 4194304,	// (G349) the picture waits for a long step of the game (LogicThread.cpp)
	DRAWING2_AS_BEFORE_FILL = 2097152,		// (G347) the outlines' fill over the box round every unit in view (W3DScene.cpp)
	DRAWING2_AS_BEFORE_PICTURE = 0,				// (G346) a map's own ground picture is read twice a pixel and blended with itself (W3DShaderManager.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_FOGGED = 1048576,	// (G423) what stands half in the fog is drawn by the main thread, and the fog's pass over it mesh by mesh (W3DScene.cpp)
	DRAWING2_AS_BEFORE_IN_VIEW = 0,				// (G344) the ground's passes ask every tile of the map whether it is in view (HeightMap.cpp): no longer asked for, its bit is the next one's
	DRAWING2_AS_BEFORE_SHARED = 524288,	// (G429) each hand has helpers of its own (JobSystem.cpp)
	DRAWING2_TEST_UNSEEN_AFTER = 262144,	// (G342) a test run's: what is drawn from the mark of pass TheUnseenAfterPass on to the next mark fills no pixel (Direct3D11_Mark_Pass)
	DRAWING2_AS_BEFORE_MARKS = 131072,		// (G340) the passes' marks on the card's clock send the picture off in twenty pieces (Direct3D11_Mark_Pass)
	DRAWING2_AS_BEFORE_SORTED = 0x80000000u,	// (G409) the models' see-through pieces go to the sorting pool one after the other, from the main thread's flushes (meshdrawer.cpp)
	DRAWING2_AS_BEFORE_SENT = 256 };		// (G329) a picture is sent off on the way from a card at 70% of the picture's time on (dx11runtime.cpp)
extern unsigned TheDrawingAsBefore2;

DX11DeviceClass * Direct3D11_Device();
DX11BackendClass * Direct3D11_Backend();

// (G489) the card that really draws, for the log (Direct3D 9's "adapter" names the twin's); true: Windows' own software drawing, the
// processor, far too slow to play with
bool Direct3D11_Describe_Card(char * out, size_t size);

// (tcdiag8, 2026-12-04) the colour probe: the lighting the backend would draw with now, as text; empty when
// there is no backend.  Reading only.
void Direct3D11_Probe_Describe_Lighting(char * out, size_t size);

// The state the wrapper is setting on the Direct3D 9 device, copied into the backend as it goes.
// Cheap enough to be unconditional - a comparison against a bool and a return when there is no
// backend - and it is what makes a -dx11 run's backend hold the same state the frame was drawn
// with, which is the thing every later step is measured against.  Declared here rather than on
// DX11BackendClass so dx8wrapper.h does not have to include the D3D11 headers.
void Direct3D11_Mirror_Render_State(unsigned state, unsigned value);
void Direct3D11_Mirror_Texture_Stage_State(unsigned stage, unsigned state, unsigned value);
void Direct3D11_Mirror_Sampler_State(unsigned sampler, unsigned state, unsigned value);

// The rest of what the fixed-function vertex pipeline reads.  The matrix is sixteen floats in the
// order D3D9 stores them, which is by rows; the material is five colours and a power; a light is
// the seven four-float fields ffvertex declares, and a null one disables that index.
void Direct3D11_Mirror_Transform(unsigned transform, const float matrix[16]);
void Direct3D11_Mirror_Material(const float ambient[4], const float diffuse[4],
	const float specular[4], const float emissive[4], float power);
void Direct3D11_Mirror_Light(unsigned index, unsigned type, const float position[4],
	const float direction[4], const float diffuse[4], const float specular[4],
	const float attenuation[4], const float spot[4], const float ambient[4]);
void Direct3D11_Mirror_Light_Disabled(unsigned index);

// The Direct3D 11 copy of a vertex or index buffer the engine is about to create, or null on an
// ordinary run.  The buffer classes own what comes back and free it with themselves.
DX11BufferTwinClass * Direct3D11_Twin_Vertex_Buffer(unsigned byte_count, bool dynamic);
// (G367) The static vertex buffers made from here on lie side by side in one of so many bytes; 0 ends it.  Whether two do.
void Direct3D11_Twin_Room(unsigned byte_count);
bool Direct3D11_Twins_Adjoin(const DX11BufferTwinClass * first, const DX11BufferTwinClass * next);
DX11BufferTwinClass * Direct3D11_Twin_Index_Buffer(unsigned byte_count, bool dynamic);

// The texture bound to a stage.  The Direct3D 11 copy is built from the Direct3D 9 texture on the
// first bind and kept on it, so nothing in the loaders has to know this exists.
void Direct3D11_Mirror_Texture(unsigned stage, struct IDirect3DBaseTexture9 * texture);

// (2026-11-25) Called after every SetLOD the engine makes on a Direct3D 9 texture: the mirror asks
// a bound texture's level again only after one (dx11texture.cpp, TheTextureLodGeneration).
void Direct3D11_Note_Texture_Lod_Change();

// The shroud texture the terrain draws its fog with, handed to the Warm Light haze with the
// terrain's world to texture mapping (DX11Post_Set_Haze_Shroud).  Null reads everything as in sight.
void Direct3D11_Set_Haze_Shroud(struct IDirect3DBaseTexture9 * texture, const float rect[4]);

// The Atmosphere option's fade and sky for this frame (DX11Post_Set_Atmosphere), with the sky's D3D9
// texture.  Strength zero is no pass.
void Direct3D11_Set_Atmosphere(const float horizon[3], const float tint[3], float start, float scale,
	float strength, float ground, float map_width, float map_height, struct IDirect3DBaseTexture9 * sky);
// That sky, over the whole frame, before anything is drawn on it.  The fade goes on with the haze.
void Direct3D11_Atmosphere_Sky();

// The vehicle headlights for the frame, nearest the camera first, eight floats each: world
// position, reach, world direction, cosine of the cone's edge; and what a pixel gains per channel
// per unit of their light.  A Direct3D 9 run ignores them.
void Direct3D11_Set_Headlights(const float * lights, unsigned count, const float gain[3]);

// The scene's dynamic point lights for the frame, nearest the camera first, twelve floats each
// (BLAST_LIGHT_FLOATS): world position and far reach, diffuse over the map's terrain light and near
// reach, ambient over the same and one unused.  A Direct3D 9 run ignores them.
void Direct3D11_Set_Blast_Lights(const float * lights, unsigned count);

// True while the Direct3D 11 frame's shadow-receiving programs are lighting the dynamic lights per
// pixel, which is when the engine's own vertex lighting has to leave them out or light them twice.
// False under -d3d9, -headless and the Classic graphics setting.
bool Direct3D11_Lights_Per_Pixel();

// The draws that follow are sorted particle billboards, which fade where they meet the scene's
// depth.  The sorting pool sets it around the billboards' runs.
void Direct3D11_Set_Soft_Particles(bool soft);

// Copy the scene's depth for the soft particles, if anything wrote it since the last copy.  The
// sorting pool calls it at the top of each flush, before any particle run resolves its program.
void Direct3D11_Take_Scene_Depth();
void Direct3D11_Set_Smoke_Depth_Copied(bool copied);		///< (G236) test runs: a copy of it made as before

// Whether the soft particles run at all.  Off under the Classic graphics setting, so its picture
// matches -d3d9's.  On by default.
void Direct3D11_Allow_Soft_Particles(bool allowed);

// The sun's depth buffer.  Between Begin and End every draw lands in it and nowhere else, which is
// how the caster pass is written without the engine knowing what a render target is.  False from
// Begin means there is no Direct3D 11 backend or the device refused the surface, and the caller
// draws nothing rather than drawing the casters over the frame.  SHADOW-MAP-PLAN.md.
bool Direct3D11_Begin_Shadow_Map(unsigned size);
void Direct3D11_End_Shadow_Map();
bool Direct3D11_Shadow_Map_Bound();
std::string Direct3D11_Shadow_Map_Report();

// What turns the map into a shadow: the matrix that takes a pixel's clip space position into the
// sun's clip space, the depth bias that keeps a surface from shadowing itself, how dark a fully
// blocked pixel goes and how wide the filter reaches, in texels.  Set once a frame, cleared when
// the frame has no map.
void Direct3D11_Set_Shadow_Parameters(float bias, float strength, float widest_radius_in_texels,
	float narrowest_radius_in_texels, float texels_per_unit_of_gap, float units_per_unit_of_depth,
	float sky_fill);
void Direct3D11_Clear_Shadow_Parameters();

// The smoke in the sun's light, after Direct3D11_End_Shadow_Map and from the sun it drew with: five
// floats a caster (world x, y, z, radius, optical depth through its middle) and how dark the
// thickest smoke leaves what is behind it.  Called every frame the map is drawn; no casters is a
// frame without smoke.  False when there is no backend or the device cannot hold the map, and the
// caller keeps its older shade under the clouds.
bool Direct3D11_Fill_Smoke_Map(const float * casters, unsigned count, float strength);

// The sun's opaque casters, depth only and instanced, while the map is bound
// (DX11BackendClass::Upload_Shadow_Casters and Draw_Shadow_Casters): the pass's instances go up
// once, a world an instance as the three rows of its Matrix3D (NULL for an identity world) and the
// first bone of a skinned one, with the pass's bones, three rows of a Matrix3D each.  A run is
// one piece of one mesh model drawn once for each of its instances.  An alpha tested run samples
// the texture set on stage 0, so the runs are drawn a texture at a time.  False with nothing drawn
// when there is no backend, it refused a program or a buffer, or alpha tested runs find no texture
// on stage 0, and the caller draws those casters the old way.
enum DX11ShadowCasterKind
{
	DX11_SHADOW_CASTER_RIGID,
	DX11_SHADOW_CASTER_ALPHA_TESTED,
	DX11_SHADOW_CASTER_SKINNED
};
struct DX11ShadowCasterRun
{
	DX11ShadowCasterKind Kind;
	DX11BufferTwinClass * Vertices;		///< NULL for a skinned run, which reads the skin source
	unsigned Stride;
	unsigned TextureOffset;					///< bytes into a vertex to stage 0's coordinates
	DX11BufferTwinClass * Indices;
	unsigned StartIndex;
	unsigned IndexCount;
	unsigned BaseVertex;
	bool Strip;
	unsigned long CullMode;			///< D3DCULL
	unsigned long DepthFunction;	///< D3DCMPFUNC
	unsigned FirstInstance;
	unsigned InstanceCount;
};
bool Direct3D11_Upload_Shadow_Casters(const float * const * worlds, const unsigned * first_bones,
	unsigned instance_count, const float * const * bones, unsigned bone_count);
bool Direct3D11_Draw_Shadow_Casters(const DX11ShadowCasterRun * runs, unsigned run_count);

// (Multi-Core 15) The texture category walk's instanced draws (DX11BackendClass::Set_Instance_Worlds
// and Draw_Indexed_Instanced): the flush's instances, a Matrix3D's three rows each (NULL for an
// identity world), kept by the caller until set again or cleared with (NULL, 0); and the indexed draw
// with every state as it stands, once an instance from first_instance on.  False, with nothing drawn,
// when there is no backend or it could not draw them so; the caller draws the meshes one at a time.
void Direct3D11_Set_Instance_Worlds(const float * const * worlds, unsigned count, const float * looks = NULL);		// (G257) looks: DX11BackendClass
/* (G308) The drawer's card half (dx11drawer.h) for the one who decides what goes into it (meshdrawer.cpp).  All on the main thread but
	 the last three, which only reckon.  Drawer: NULL while Direct3D 11 does not present. */
class DX11DrawerClass * Direct3D11_Drawer();
int Direct3D11_Drawer_Shelve(struct ID3D11ShaderResourceView * view, int place);
/* (G336) The sorting pool's classes in one draw (sortingrenderer.cpp, DX11BackendClass::Pool_Plain).  Its program reads by each vertex'
	 number, counted from the batch's first, the first of its class' rows, and there, four numbers a row: the number for the pixel program
	 (ffshader.h, POOL_ARRAY_STAGES), the switches, the first of its lights' rows and ((G411) nought where there is none) the number of the
	 picture that has its shape; the three matrices, four rows each, as
	 Direct3D11_Pool_Place_Rows makes them; the first stage's texture matrix; the material's ambient, diffuse, specular, emissive and power.
	 The lights' rows are the scene's ambient and four lights of seven rows, as Direct3D11_Drawer_Light_Rows makes them; (G411) the fourth of
	 a light's spot is 1 for a lamp. */
enum { POOL_CLASS_ROWS = 22, POOL_LIGHT_ROWS = 29 };
enum PoolSwitch
{
	POOL_DIFFUSE_OF_VERTEX = 1, POOL_AMBIENT_OF_VERTEX = 2, POOL_EMISSIVE_OF_VERTEX = 4,		///< the material's colour is the vertex'
	POOL_GLOWS = 8,					///< the normal is a glow to be added (Direct3D11_Set_Smoke_Glow)
	POOL_IS_LIT = 16,				///< the normal is a normal
	POOL_SECOND_SET = 32,		///< the texture goes by the second set of coordinates
	POOL_SHAPE_BY_SECOND_SET = 64,		///< (G411) the picture with its shape does
};
bool Direct3D11_Pool_Plain();
bool Direct3D11_Pool_Resolves();
unsigned Direct3D11_Pool_Refused();
void Direct3D11_Set_Pool_Draw(bool on);
unsigned * Direct3D11_Open_Pool(bool rows, unsigned count);
void Direct3D11_Close_Pool(bool rows);
void Direct3D11_Bind_Pool(const unsigned * shelves, unsigned count);
/* (G412) The same for a pool put together beside the picture, from buffers of its own: corners of the sorting pool's format, a number for
	 each and the rows of its classes, open from the one call to the other for any thread to write; then the indices, and the one draw. */
struct DX11BegunRoom
{
	unsigned char * Corners;
	unsigned * Numbers;
	unsigned * Rows;
	unsigned CornerRoom;
	unsigned RowRoom;
};
bool Direct3D11_Open_Begun_Pool(unsigned corners, unsigned corner_bytes, unsigned rows, DX11BegunRoom & room);
void Direct3D11_Close_Begun_Pool();
unsigned * Direct3D11_Open_Begun_Indices(unsigned count);
void Direct3D11_Close_Begun_Indices();
bool Direct3D11_Draw_Begun_Pool(unsigned index_count, unsigned corner_bytes, const unsigned * shelves, unsigned count);
unsigned Direct3D11_Drawer_Generation();		///< every place on a shelf given out under another one is void
void Direct3D11_Drawer_Expect(unsigned vertices);		///< (G417) before the first of a match is stored: DX11DrawerClass::Expect
void Direct3D11_Pool_Place_Rows(const float world[16], const float view[16], const float projection[16], float rows[48]);
bool Direct3D11_Drawer_Store(unsigned format, unsigned stride, const unsigned char * vertices, unsigned vertex_total,
	const unsigned short * indices, unsigned index_count, bool strip, const unsigned short * bones, unsigned & first_corner, unsigned & corners,
	unsigned & base_vertex);
int Direct3D11_Drawer_Material(const float values[17]);
struct DX11DrawerRoom
{
	float * Places;
	unsigned * Clusters;
	unsigned * Tasks;
	float * Lights;
	unsigned PlaceRoom;
	unsigned ClusterRoom;
	unsigned TaskRoom;
	unsigned LightRoom;
};
bool Direct3D11_Drawer_Open(unsigned places, unsigned clusters, unsigned tasks, unsigned lights, DX11DrawerRoom & room);
void Direct3D11_Drawer_Close();
bool Direct3D11_Draw_Pulled(unsigned first_cluster, unsigned clusters, const unsigned shelves[2], unsigned stages, bool look);
bool Direct3D11_Draw_Pulled_Again(unsigned first_cluster, unsigned clusters);
bool Direct3D11_Draw_Pulled_Like(unsigned first_cluster, unsigned clusters, const unsigned shelves[2], unsigned stages);		// (G453)
const float * Direct3D11_Drawer_Projection();
unsigned long long Direct3D11_Drawer_Stamp();		///< the same for as long as no texture that lies on a shelf was written
void Direct3D11_Drawer_Place_Rows(const float * world_rows, const float * view, const float * projection, float * target);
void Direct3D11_Drawer_Light_Rows(const float position[4], const float direction[4], const float diffuse[4], const float specular[4],
	const float attenuation[4], const float spot[4], const float ambient[4], const float * view, float * rows);
bool Direct3D11_Draw_Indexed_Instanced(unsigned index_count, unsigned start_index, unsigned base_vertex,
	bool strip, unsigned first_instance, unsigned instance_count, bool look = false);
// (G249) another piece of the same geometry straight after such a draw, nothing set in between
bool Direct3D11_Draw_Indexed_Instanced_Again(unsigned index_count, unsigned start_index, unsigned base_vertex,
	bool strip, unsigned first_instance, unsigned instance_count);
// The time the instances' products took on the helpers since the last call, and how many makes.
void Direct3D11_Take_Instance_Statistics(double & milliseconds, unsigned & uploads);

// (Multi-Core 16) The classic stencil shadows' volumes, drawn lean (DX11BackendClass::
// Prepare_Stencil_Volumes and Draw_Stencil_Volumes): the pass's volumes once, a dynamic one's vertices
// and indices from memory, a static one's from its buffers' twins, each with its world (a Matrix3D's
// rows, NULL for an identity world); then each pass draws them in the order given, with the depth,
// stencil and cull of the render states as they stand.  False, with nothing drawn, when there is no
// backend or it refused; the caller then draws them the old way.
struct DX11StencilVolume
{
	const void * DynamicVertices;				///< NULL for a static volume
	const unsigned short * DynamicIndices;
	DX11BufferTwinClass * Vertices;				///< a static volume's
	DX11BufferTwinClass * Indices;
	unsigned Stride;
	unsigned VertexCount;
	unsigned BaseVertex;
	unsigned StartIndex;
	unsigned IndexCount;
	const float * World;
};
bool Direct3D11_Prepare_Stencil_Volumes(const DX11StencilVolume * volumes, unsigned count);
bool Direct3D11_Draw_Stencil_Volumes(const unsigned * order, unsigned count);
// (G88d) 0: a draw a volume; 1: the dynamic ones merged into a draw a pass; 2: the static ones too (the default)
void Direct3D11_Set_Volume_Merge(unsigned mode);
/* (G232) How the volumes are counted in the stencil.  0: one walk counts the faces turned to the viewer up, a second one the others
	 down, as EA drew them.  1: both in one walk, the first ones down and the others up, on the stencil's low seven bits and
	 round their end, so that bit 6 is set exactly where more of the first than of the others lie in front: the same samples
	 dark, the volumes laid once.  For the times alone: 2 only half the samples counted, 3 no pixel (the corners' work
	 alone), 4 nothing drawn (the darkening alone). */
void Direct3D11_Set_Volume_Count(unsigned mode);
/* (G234) The casters of the classic shadows as the sun sees them, the shapes the shadow volumes are made from.  A model's shape goes
	 into the card's own store once (Direct3D11_Upload_Sun_Shape: its points, each with the block of the model that places it, and three
	 indices a face counted from its first point) and stays there until Direct3D11_Forget_Sun_Shapes; Direct3D11_Sun_Shapes_Generation
	 says when the store began anew and every shape has to go in again.  Direct3D11_Draw_Sun_Map draws the picture, or two of them, each
	 from a sun of its own and one under the other (G236): a sun's picture into the first Width by Height texels of its room in a map
	 made once at MapWidth by MapHeight a sun, every run one model at each of its places, the faces turned to the sun alone.  A place is
	 the number of its first block, a block three rows of four floats that take a point into the world (a mesh's place, a bone's), all
	 noughts for a mesh that is hidden.  SunFromWorld is the sun's view, a point times four rows; UnitOfHeight over its w is the depth of
	 one unit of height.  FALSE: the card would not, and nothing may be read from the map.

	 (G334) A place's top eight bits say how deep its shadow goes: nought, as deep as there is ground; else, one less than that times
	 FloorStep under the picture's top.  What shades a place is written beside the depths, and what lies deeper is left lit. */
struct DX11SunShapeRun
{
	unsigned StartIndex;
	unsigned IndexCount;
	unsigned BaseVertex;
	unsigned FirstPlace;
	unsigned PlaceCount;
};
enum { DX11_SUN_AIMS = 2 };		///< (G236) the map's own sun, and one raised for what is not to cast long shadows
struct DX11SunAim
{
	unsigned Width;
	unsigned Height;
	const float * SunFromWorld;
	float UnitOfHeight;
	float FloorStep;
	unsigned FirstRun;
	unsigned RunCount;
};
struct DX11SunPicture
{
	unsigned MapWidth;
	unsigned MapHeight;
	DX11SunAim Aims[DX11_SUN_AIMS];
	unsigned AimCount;
	const float * Blocks;
	unsigned BlockCount;
	const unsigned * Places;
	unsigned PlaceCount;
	const DX11SunShapeRun * Runs;
};
struct DX11ShadowSkinVertex;
bool Direct3D11_Upload_Sun_Shape(const DX11ShadowSkinVertex * vertices, unsigned vertex_count, const unsigned * indices,
	unsigned index_count, unsigned & first_vertex, unsigned & first_index);
void Direct3D11_Forget_Sun_Shapes();
unsigned Direct3D11_Sun_Shapes_Generation();
/* (G289) Between the two, the ranges of static buffers whose locks end are noted instead of sent; Direct3D11_Send_Uploads then sends
	 them all at once, their bytes copied by the helpers.  Main thread, and nothing drawn from those buffers in between. */
void Direct3D11_Gather_Uploads();
void Direct3D11_Send_Uploads();
/* (G284) The blocks' own room on the card, for at least that many (`room` says for how many): any thread may write it until
	 Direct3D11_Close_Sun_Blocks, and nobody read it.  A picture whose Blocks are NULL is drawn from what was written there. */
float * Direct3D11_Open_Sun_Blocks(unsigned block_count, unsigned & room);
void Direct3D11_Close_Sun_Blocks();
bool Direct3D11_Draw_Sun_Map(const DX11SunPicture & picture);
/* (G234) The classic shadows read from the sun's map: every sample of the picture that has something between it and the sun is multiplied
	 by `colour` (red, green, blue, alpha, 0 to 1) through the blending the current states ask for, as the volumes' darkening is.  A pixel
	 whose samples all lie on one surface is asked once, `taps` times (1 or 4) half a texel apart; where an edge runs through it, once
	 for the samples before the edge and once for those behind it.  The samples the stencil test of the current states turns away (a
	 soldier's outline behind a house) are left alone.
	 `test_way` is for test runs: 1, the pixels an edge runs through in red; 2, every sample of every pixel asked; 3, the second asking
	 over the whole view.  FALSE: nothing was drawn. */
bool Direct3D11_Shade_From_Sun_Map(const float colour[4], unsigned taps, unsigned test_way);
/* (G331) Before it, for that one time: the squares of the view a shadow can reach, a byte each, row by row, `side` of the view's own
	 `width` by `height` pixels wide; the others are left as they are. */
void Direct3D11_Set_Sun_Squares(const unsigned char * marks, unsigned columns, unsigned rows, unsigned side, unsigned width, unsigned height);
// (G88f) the behind-building outlines' colour fills in one pass (DX11BackendClass::Draw_Outline_Fills): palette is 256
// colours (D3DCOLOR) by the stencil's byte, 0 for none; rects the quads in the view's pixels (left, top, right, bottom), up to 256,
// none of them over another: (G347) each sample is to be filled once
bool Direct3D11_Draw_Outline_Fills(const unsigned * palette, const float (*rects)[4], unsigned count);
// (G89a) the card's own time a frame, smoothed over the frames last read back (0: not known), and how long the
// processor waited for the card (the swap chain's queue, the present) since the last take
float Direct3D11_Recent_Gpu_Frame_Ms();
float Direct3D11_Take_Gpu_Wait_Ms();

// (Multi-Core 19) The sorted flush's runs drawn from their class's first run (DX11BackendClass::
// Arm_Run_Capture): armed in front of a class's first run, the draw it makes keeps what it bound in
// the packet; a later run of the class is then drawn with exactly that.  Disarm says whether the
// packet was filled; Draw_Run_Packet false, with nothing drawn, means draw the run the old way.
struct DX11RunPacket
{
	unsigned long long Storage[64];		///< DX11BackendClass::RUN_PACKET_BYTES
};
void Direct3D11_Arm_Run_Capture(DX11RunPacket & packet, unsigned run_first_index);
bool Direct3D11_Disarm_Run_Capture();
bool Direct3D11_Draw_Run_Packet(const DX11RunPacket & packet, unsigned index_count, unsigned run_first_index);
// (Multi-Core 23) A dry capture: the class's first run resolves, writes its constants and binds, and
// fills the packet without drawing.  Then the batch's runs, every one from its packet, recorded on the
// job system's helpers into command lists and executed in order (DX11BackendClass::
// Draw_Packet_Runs_Deferred); false, with nothing drawn, means draw them the old way.
struct DX11PacketRun
{
	const DX11RunPacket * Packet;
	unsigned IndexCount;
	unsigned FirstIndex;
};
void Direct3D11_Arm_Run_Capture_Dry(DX11RunPacket & packet, unsigned run_first_index);
bool Direct3D11_Draw_Packet_Runs_Deferred(const DX11PacketRun * runs, unsigned count, unsigned segments);
void Direct3D11_Take_Deferred_Statistics(unsigned & runs, unsigned & lists);
// (G264) An instanced draw like the one a packet was filled by, but for its textures (DX11BackendClass::Draw_Instanced_Like); and the
// view of a texture that keeps it, good for as long as the stamp is the same (dx11texture.h).
bool Direct3D11_Draw_Instanced_Like(DX11RunPacket & packet, struct ID3D11ShaderResourceView * const * views, unsigned view_count,
	unsigned index_count, unsigned start_index, unsigned base_vertex, bool strip, unsigned first_instance, unsigned instance_count);
struct ID3D11ShaderResourceView * Direct3D11_Kept_View(struct IDirect3DBaseTexture9 * texture, unsigned long long * written = NULL);		// (G308) written: a number of its own for what it holds now
unsigned long long Direct3D11_Kept_View_Stamp();
extern bool TheLikeCheck;			///< test runs only: every such draw weighed against the whole way (DX11BackendClass::Compare_Like)
unsigned Direct3D11_Compare_Like(const DX11RunPacket & packet, struct ID3D11ShaderResourceView * const * views, unsigned view_count,
	const DX11RunPacket & whole);
const char * Direct3D11_Deferred_Path();

// A skin's bind pose for the depth pass to skin on the GPU (DX11BackendClass::Upload_Shadow_Skin):
// a position in its bone's space and the bone, a vertex at a time.  The first vertex comes back
// with the generation it is good for; a model uploaded under an older one uploads again.
struct DX11ShadowSkinVertex
{
	float Position[3];
	unsigned Bone;
};
bool Direct3D11_Upload_Shadow_Skin(const DX11ShadowSkinVertex * vertices, unsigned count,
	unsigned & first_vertex);
unsigned Direct3D11_Shadow_Skin_Generation();

// The scene camera's view, in the device's layout, set by the shadow pass once the frame's camera is
// back.  A draw made in camera space (identity view, perspective projection: the sorted particles)
// looks its shadow up through it.
void Direct3D11_Set_Scene_View(const float view[16]);

// The draws that follow carry a fire's glow in their normals, to be added after the shade
// (DX11BackendClass::Set_Smoke_Glow).  The sorting pool sets it around the smoke billboards' runs.
void Direct3D11_Set_Smoke_Glow(bool glow);

// The draws that follow are a fire or explosion system's billboards, with each particle's age and
// seed in the second coordinate set (DX11BackendClass::Set_Fire_Look).  The sorting pool sets it.
void Direct3D11_Set_Fire_Look(bool fire);

// -heathaze: the flames in view as heat splats for this frame, consumed by the next
// Direct3D11_Finish_Scene (DX11PostProcessClass::Heat_Haze_Scene).  Each splat is
// DIRECT3D11_HEAT_SPLAT_FLOATS floats: centre x, y and half width, half height in the frame's
// clip space; the hardware depth that hides it, its strongest shift in texture coordinates, the
// time in seconds, 0; the near and far planes, then in world units how far behind the flame a
// surface starts to bend and over how much further it comes up to full; last, for a laser's
// splat, the beam's direction in the frame's clip space, then the half width of the band along it
// left still and the width over which the bending comes up beyond it, both as shares of the
// frame's height (all four nought for a flame).  Past DIRECT3D11_HEAT_SPLAT_LIMIT the rest are
// dropped.  A count of zero clears them.
const unsigned DIRECT3D11_HEAT_SPLAT_FLOATS = 16;
const unsigned DIRECT3D11_HEAT_SPLAT_LIMIT = 2048;
void Direct3D11_Set_Heat_Splats(const float * splats, unsigned count);

// The draws that follow are an Emissive particle system's billboards, which take no shadow and no
// smoke shade (DX11BackendClass::Set_Emissive).  The sorting pool sets it.
void Direct3D11_Set_Emissive(bool emissive);

// The draws that follow are a house colour mesh that glows past white for the bloom
// (DX11BackendClass::Set_Team_Glow, the Team Glow option).  The mesh renderer sets it around the mesh.
void Direct3D11_Set_Team_Glow(bool glow);

// The Hemispheric Ambient option (DX11BackendClass::Set_Hemi_Ambient): lit models take the scene
// ambient from the sky above and the ground below.  The scene hands it over every frame.  -d3d9,
// -headless and the SDL3 port keep the flat ambient.
void Direct3D11_Set_Hemi_Ambient(bool hemi);

// The look one object's draws are dressed in (DRAW_EFFECT_* in ffshader.h) and its four numbers
// (DX11BackendClass::Set_Draw_Effect).  The mesh renderer sets it around a mesh's draws and puts
// zero back after them.  -d3d9, -headless and the SDL3 port draw the object as they always did.
void Direct3D11_Set_Draw_Effect(unsigned effect, const float parameters[4]);

// Whether the looks are drawn at all: a Direct3D 11 frame is presenting and the Classic graphics
// setting is off.
bool Direct3D11_Draw_Effects();
void Direct3D11_Allow_Draw_Effects(bool allowed);

// Whether one look asked for now would be drawn (DX11BackendClass::Takes_Draw_Effect).  The scene
// asks before it leaves the heat vision pass or the disabled tint out for it.
bool Direct3D11_Takes_Draw_Effect(unsigned effect);

// The look the mesh renderer has set and its numbers, zero and zeros with none.  The sorting pool
// keeps it with a sorted mesh's triangles and sets it again when it draws them.
unsigned Direct3D11_Requested_Draw_Effect(float parameters[4]);

// The post chain's ambient occlusion, applied to the scene where it stands, once a frame: called
// after the opaque world and before the particles, so fire and smoke, which write no depth, are
// not shaded by the corners of what is behind them.  The chain then skips its own occlusion pass.
// Nothing happens without "ao" in the chain or while a filter or a mirror holds the target.
void Direct3D11_Occlude_Scene();
// (G346) The ground's two stages hold the same picture at the same places, from here until it is taken back: the terrain programs read one.
void Direct3D11_Ground_Is_One_Picture(bool one);
// (G462) The programs of a ground of one picture put the clear strip along the shore into the alpha, from here until it is taken back.
void Direct3D11_Ground_Lays_Shore(bool shore);

// The Ambient Occlusion option (DX11PostProcessClass::World_Occlude_Scene), called once the opaque world
// is down and before the water.  The chain's own occlusion stands down for the frame.  -d3d9, Classic
// graphics, -headless and the SDL3 port draw nothing here.
void Direct3D11_Ambient_Occlusion();

// Whether the draws that follow take the Glow option's additive gain (DX11BackendClass::
// Set_Glow_Draw).  ShaderClass::Apply sends it from the shader's GLOW_ENABLE bit.
void Direct3D11_Set_Glow_Draw(bool glow);

// The texture and its level-zero surface the engine redirects the scene into for its screen
// filters (W3DShaderManager's render texture), or both NULL.  The Direct3D 11 frame keeps the scene
// in its own target while that surface is bound, and a draw sampling the texture samples a copy of
// the scene (DX11BackendClass::Set_Scene_Stand_In).
void Direct3D11_Set_Scene_Stand_In(struct IDirect3DBaseTexture9 * texture,
	struct IDirect3DSurface9 * surface);

// The CPU has just written this surface.  The next bind of its texture fills the Direct3D 11 copy
// again.  A no-op when the backend is not running.
void Direct3D11_Mark_Surface_Dirty(struct IDirect3DSurface9 * surface);

// Send the draws into the copy of whatever texture this surface belongs to.  A null surface, or one
// with no texture behind it, is the back buffer.
void Direct3D11_Mirror_Render_Target(struct IDirect3DSurface9 * surface);

// One of the engine's surface copies, carried into the copy of the destination texture.  This is
// how a default-pool texture the CPU cannot read - the shroud - reaches D3D11 at all.
void Direct3D11_Mirror_Surface_Copy(struct IDirect3DSurface9 * destination,
	struct IDirect3DSurface9 * source, const RenderRect * source_rectangle,
	const RenderPoint * destination_point);

// 2026-11-24: rows written straight into the D3D11 copy of a texture, for a picture that
// changes every frame (the replay's advance load screen).  `rows` are B8G8R8A8 with their alpha (the
// copy of an X8R8G8B8 texture reads its fourth byte as alpha), `width` x `height` of them at
// (left, top), `pitch` bytes apart.  One UpdateSubresource of just that box: no D3D9 lock, no
// conversion, no upload of the whole texture.  The D3D9 texture is neither written nor marked dirty,
// so its copy is never refreshed from it behind this; the caller must not lock it afterwards.  False
// when Direct3D 11 is not running or the texture has no copy, and the caller writes it the usual way.
bool Direct3D11_Write_Texture_Rows(struct IDirect3DBaseTexture9 * texture, unsigned left, unsigned top,
	unsigned width, unsigned height, const void * rows, unsigned pitch);

// The frame, alongside Direct3D 9's own.  Begin binds the back buffer and the viewport, Clear
// takes the same arguments DX8Wrapper::Clear was given, and End presents only when the run asked
// to see the Direct3D 11 picture - otherwise the frame is drawn into a back buffer nothing shows,
// which is what makes it safe to leave both paths running.
void Direct3D11_Begin_Scene();
void Direct3D11_Mirror_Clear(bool colour, bool depth, float red, float green, float blue,
	float alpha);
void Direct3D11_End_Scene(bool flip_frames);
// (G407) While held, a picture is finished like any other and not shown: the window keeps the last one that was.
void Direct3D11_Hold_Present(bool held);

// -dx11present: show the Direct3D 11 frame in the window instead of Direct3D 9's, and read
// screenshots back from it.  Without it nothing on screen changes when -dx11 is passed.
// -dx11dump: write every generated program to this directory as it is built.
void Direct3D11_Dump_Programs_To(const char * directory);
// Where the user's compiled programs are kept (the game's user data folder); before the device exists.
// Unset, the working directory.
void Direct3D11_Set_Shader_Cache_Directory(const char * directory);

void Direct3D11_Present_Enable(bool enabled);
bool Direct3D11_Present_Is_Enabled();
// The swap chain is the flip model with tearing, so vsync off runs past the monitor's refresh.
bool Direct3D11_Can_Tear();
// True once, the first time a present was refused, with the HRESULT it was refused with.  WW3D2
// has no logging in a shipping build, so the display asks and writes the line.
bool Direct3D11_Take_Present_Failure(long & result);
// After a refused present, why the device went: DXGI's removed reason (a driver reset, a hung or
// removed card), or 0 while the device is alive.  A removed device never comes back.
long Direct3D11_Device_Removed_Reason();

// Wait for the monitor on the Direct3D 11 present.  DXGI takes the interval per Present, so this
// does not need a device reset the way Direct3D 9's presentation interval does.
void Direct3D11_Set_VSync(bool enabled);

// -dx11post: the effects run over the finished frame, named in the order they run, as in "fxaa" or
// "fxaa,sharpen".  "off" or an empty chain draws straight into the swap chain the way the backend
// always has.  Returns false for a name it does not know and turns the chain off, so a misspelt
// switch is a plain frame and a report line rather than a different picture.
//
// This is the first thing in the backend that draws a frame Direct3D 9 does not draw.  The game
// hands it "bloom,fxaa,sharpen" unless -dx11post names another chain; dx11-check.ps1's exit
// measurement passes "-dx11post off".
bool Direct3D11_Post_Chain(const char * chain);

// The chain and the size it runs at, for the shutdown report, or why there is no chain.
const char * Direct3D11_Post_Diagnostic();

// 2026-11-23: the render scale, in percent of the back buffer's size on each side: 100 draws
// the scene at the screen's size as it always was; 125, 150 and 200 draw it that much bigger and
// filter it down to the screen before the chain and the interface (supersampling).  Read at the
// top of each frame, so a change shows on the next one; the game pushes it every frame, and 100
// while a replay is run through for its rewind points.  A device that refuses the bigger targets
// draws at 100 until the scale asked for changes.
void Direct3D11_Set_Render_Scale(unsigned percent);
const unsigned long long * Direct3D11_Screen_Depth_Asker(unsigned index);		// (G306) 24 places of the program, 0 past the last; NULL: no more
void Direct3D11_Test_Scene_Way(unsigned samples, unsigned as_before);		// (G304-G306) test runs only: at most so many samples from 150% on (4); 1: the scene to the screen step by step, 2: its depth in every picture
// What the last frame drew at, in percent: 100 unless a scaled scene was drawn.
unsigned Direct3D11_Render_Scale();

// Run the chain into the swap chain's back buffer, now, because the world is drawn and the command
// bar is about to go on top of it.  Everything drawn after this lands in the swap chain directly.
// An edge filter over a bitmap font does not antialias the letters, it doubles them, so where this
// is called from is as much a part of the feature as the shader is.
void Direct3D11_Finish_Scene();

// The scene in front of the player with nothing over it, for a frame that never reached the world:
// a menu, a loading screen. The present path and the screenshot path both call it and neither knows
// whether the other has, so the first one to ask pays and the second finds the work done.
void Direct3D11_Finish_Frame();

// The back buffer as it stands, in the eight-bit blue-green-red-alpha order the screenshot writer
// wants, top row first.  Has to be called before the present that discards it.  Null when there is
// nothing to read; what comes back is freed with Direct3D11_Release_Capture and nothing else.
unsigned char * Direct3D11_Capture_Back_Buffer(unsigned & width, unsigned & height,
	unsigned & pitch);
void Direct3D11_Release_Capture(unsigned char * pixels);

// The same back buffer for a recording, without waiting for it.  Queue copies it into one of
// DX11_FRAME_COPY_SLOTS staging textures kept from call to call; Map hands that copy back a frame
// later, by when the GPU has long made it, and is null for a slot that holds nothing.  A Map is
// followed by an Unmap of the same slot before the slot is queued again.
enum { DX11_FRAME_COPY_SLOTS = 16 };
bool Direct3D11_Queue_Frame_Copy(unsigned slot);
const unsigned char * Direct3D11_Map_Frame_Copy(unsigned slot, unsigned & width, unsigned & height,
	unsigned & pitch);
void Direct3D11_Unmap_Frame_Copy(unsigned slot);
void Direct3D11_Release_Frame_Copies();

// The buffers and the vertex format a draw is about to read, mirrored as DX8Wrapper binds them.
// A null twin unbinds, which is what a stream with no buffer means.  Index buffers in this engine
// are 16-bit without exception, so the format is not a parameter.
void Direct3D11_Mirror_Stream_Source(DX11BufferTwinClass * twin, unsigned stride, unsigned offset);
void Direct3D11_Mirror_Indices(DX11BufferTwinClass * twin);
void Direct3D11_Mirror_Vertex_Format(unsigned fvf);

// Whether the engine has one of its own Direct3D 9 shaders bound.  The backend generates its own
// programs out of the fixed-function state, so a draw made with a shipped .vso or .pso is a draw it
// has no equivalent for: it refuses that one rather than drawing the fixed-function approximation,
// which is how the terrain came out white instead of missing.  The exceptions are the shaders
// engineshader transcribes, which is why the vertex half is mirrored by pointer: the pointer is the
// only thing that says which file a bound shader came from.
void Direct3D11_Mirror_Pixel_Shader(const void * shader);
void Direct3D11_Mirror_Vertex_Shader(const void * shader);

// The engine loaded a shader out of the big archives and the device made it.  Registering it here
// is what lets a later bind name it; a shader that is never registered is foreign, which is the
// state everything was in before this existed.
void Direct3D11_Register_Engine_Shader(const void * shader, const char * file_path);

// The float4 register bank the engine's own shaders read, mirrored as DX8Wrapper sets it.
void Direct3D11_Mirror_Vertex_Shader_Constant(unsigned first_register, const float * values,
	unsigned count);

// The Modern water's pixel registers, c0 to the last hull packet (DX11_WATER_REGISTERS), which
// W3DWater sets for its own draws and nothing else reads; and what its draws did, for the log.
void Direct3D11_Set_Water_Constants(unsigned first_register, const float * values, unsigned count);
std::string Direct3D11_Water_Report();

// The draw, made alongside the Direct3D 9 one rather than instead of it: phase 2 is finished when
// the D3D11 picture can replace the D3D9 one, and until then both have to be able to produce it.
// False means the backend could not resolve a pipeline for this state and drew nothing, which is
// counted and reported rather than asserted.
bool Direct3D11_Draw_Indexed_Triangles(unsigned index_count, unsigned start_index,
	unsigned base_vertex);

// The same draw over a triangle strip, which is the topology both water grids are indexed for.
bool Direct3D11_Draw_Indexed_Strip(unsigned index_count, unsigned start_index,
	unsigned base_vertex);

// How many twins the run made and what they cost in video memory, counted as they are created.  A
// -dx11 run that mirrors nothing draws exactly like one that mirrors everything until the draws
// move over, so the count is the only thing that says the buffers went across.
void Direct3D11_Twin_Statistics(unsigned & buffers_made, unsigned long long & bytes_made);

// The same for textures: how many were copied, how many binds reused a copy, and how many could
// not be copied.
void Direct3D11_Texture_Statistics(unsigned & textures_made, unsigned & textures_reused,
	unsigned & textures_refused);
const char * Direct3D11_Texture_First_Refusal();

// One line per sixteen bit colour texture copied, naming its size and the average colour of its top
// level.  The terrain atlas is one of these, and its average is what says whether the copy holds
// the ground.
unsigned Direct3D11_Texture_Note_Count();
const char * Direct3D11_Texture_Note(unsigned index);

// The texture shapes copied most often, most first.  Count before reading the lines.
unsigned Direct3D11_Texture_Copy_Shape_Count();
const char * Direct3D11_Texture_Copy_Shape(unsigned index);

// What the run did, for the log: how many pipelines were built and how many draws the backend
// refused.  A backend that refuses most of the draws looks like a renderer with a lot missing and
// says nothing about it otherwise.
void Direct3D11_Statistics(unsigned & pipelines_built, unsigned long long & draws_made,
	unsigned long long & draws_refused);

// How many compiled programs came with the game (dx11shaders.shipped) and how many the backend holds now,
// shipped, cached and compiled together: a run whose held count exceeds the shipped one compiled something.
// Of those compiled, how many the worker built off the frame, the longest one from queue to landing, and
// the draws left out while they were built.
void Direct3D11_Program_Statistics(unsigned & shipped, unsigned & held, unsigned & off_frame,
	double & longest_milliseconds, unsigned long long & draws_waited);

// What the frame since the last call spent building pipelines and copying textures, and how many
// of each, how many times the soft particles copied the scene's depth, and how many constant blocks
// were written and how many of those writes renamed their buffer.  Taking it resets it.
void Direct3D11_Take_Frame_Cost(double & pipeline_milliseconds, unsigned & pipelines,
	double & texture_milliseconds, unsigned & textures, unsigned & depth_copies,
	unsigned & constant_writes, unsigned & constant_renames);

// One line for the log once a second, null in between: the frame rate, the GPU's own time for a
// presented frame (average and worst, split into shadow map, world, and post chain with interface),
// the GPU's idle gap between two frames, busy as GPU time over wall time, how many frames were read
// back and how many were dropped, the time the top of the frame waited for the swap chain's queue,
// and the constant writes and renames a second.  Timestamp queries read back a few frames late and
// never waited on, so it costs the frame nothing it can measure.  Taking it resets it.
const char * Direct3D11_Take_GPU_Report();

/* (G88) The frame's passes on the GPU's clock: a mark at the end of each pass of the world (in the order the frame
	 draws them; a pass met twice, as a second view's, counts twice) and one after the post chain.  Each mark is a
	 timestamp read back with the frame's others, and the GPU time between it and the mark before it is the pass's;
	 the main thread's time and the backend's draws since the mark before it are counted as it is made. */
enum Direct3D11GpuPass
{
	DX11_PASS_TERRAIN, DX11_PASS_WALK, DX11_PASS_DECALS, DX11_PASS_OPAQUE, DX11_PASS_OCCLUDED, DX11_PASS_TREES,
	DX11_PASS_VOLUMES, DX11_PASS_WATER, DX11_PASS_TRANSLUCENT, DX11_PASS_PARTICLES, DX11_PASS_POST,
	DX11_PASS_UNITS, DX11_PASS_PROPS, DX11_PASS_BUILDINGS,		///< (G88e) the occluded flush's parts; its fills are DX11_PASS_OCCLUDED
	DX11_PASS_SUN_MAP,				///< (G234) the casters into the sun's map; the darkening from it is DX11_PASS_VOLUMES
	DX11_PASS_SMOKE_DEPTH,		///< (G236) the scene's depth at one sample a pixel, for what fades where it meets something
	DX11_PASS_GLASS,					///< (G328) behind the post chain: the battlefield copied and frosted for the interface's glass
	DX11_PASS_INTERFACE,			///< (G328) and the interface
	DX11_PASS_COUNT
};
void Direct3D11_Mark_Pass(unsigned pass);
/* (G342) What a pass costs the card.  The stamps alone do not say: each waits for what is still on its way through the card, so a pass's
	 time has the end of the passes before it in it (two stamps with nothing between them stand half a millisecond apart at twice the size).
	 A test run ("900025:P" beside "900018:262144") leaves out by turns the pixels of what is drawn from pass P's mark on to the next, and the
	 whole picture's time says what they were. */
extern int TheUnseenAfterPass;
/* (G337) Of the scene, what the draws to come read of it (DX11BackendClass::Take_Scene_Under): four shares of it for each span, its left,
	 top, right and bottom.  Let go of when they are drawn. */
bool Direct3D11_Take_Scene_Under(const float * spans, unsigned count);
void Direct3D11_Let_Scene_Under();
void Direct3D11_Describe_Scene_Under(unsigned & times, double & share);		///< since it was asked last
/* (G335) A test run's: what is drawn between the two falls outside of every pixel. */
void Direct3D11_Test_Unseen(bool unseen);
// The passes' line for the same window as the last Direct3D11_Take_GPU_Report, null when it had no marks.
const char * Direct3D11_Take_Pass_Report();
/// (G457) a test run's: how long the main thread stood in the calls that ask the driver for memory (dx11resource.h), since the last time
void Direct3D11_Time_Driver_Calls(bool on);
bool Direct3D11_Take_Driver_Calls(char * text, unsigned size, unsigned pictures);

// The swap chain holds its queue with a wait at the top of the frame rather than inside Present.
bool Direct3D11_Has_Frame_Wait();

// How the backend writes its constant blocks (DX11BackendClass::Constant_Path), for the shutdown
// report.  Empty with no backend.
const char * Direct3D11_Constant_Path();

// The refusals split by cause: no buffer bound, no texture stage enabled, a vertex format with no
// input layout, and a program that could not be generated or compiled.
void Direct3D11_Refusals(unsigned long long & no_buffer, unsigned long long & no_stage,
	unsigned long long & no_layout, unsigned long long & no_program,
	unsigned long long & no_object, unsigned long long & foreign_shader,
	unsigned long long & no_texture);

// The distinct refused states, as the keys the backend cached them under, and the first thing the
// shader compiler objected to.  Both are strings for the log and nothing else reads them.
unsigned Direct3D11_Refused_Description_Count();
const char * Direct3D11_Refused_Description(unsigned index);

// The same listing for the pipelines that did draw, with the draws each took and the size of the
// texture bound at stage zero the first time it was taken.
// How many times a texture was bound as the render target, and how many draws landed in one.
void Direct3D11_Target_Statistics(unsigned long long & bound, unsigned long long & restored,
	unsigned long long & draws);

// A screen-space quad handed over as vertices rather than as a buffer.  Returns false when the
// backend refused it, the way the other draw mirrors do.
bool Direct3D11_Draw_User_Strip(const void * vertices, unsigned primitive_count, unsigned stride);

// One line about the first screen-space quad drawn: where it was, and what was in the texture it
// sampled.  Empty when none was drawn.
const char * Direct3D11_Diagnostic();

// The first few target changes in order, each with the draw count when it happened.
unsigned Direct3D11_Target_Trace_Count();
const char * Direct3D11_Target_Trace(unsigned index);

unsigned Direct3D11_Pipeline_Report_Count();
const char * Direct3D11_Pipeline_Report(unsigned index);

// One line per shipped shader the refused draws had bound, with what each cost.  This is the list
// of what is still to be transcribed, and nothing else in the run names them.
unsigned Direct3D11_Foreign_Report_Count();
const char * Direct3D11_Foreign_Report(unsigned index);
const char * Direct3D11_First_Compiler_Error();

#endif // DX11RUNTIME_H
