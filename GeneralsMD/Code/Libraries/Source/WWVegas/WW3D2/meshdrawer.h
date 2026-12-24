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

/*
** (G308) The rigid, opaque meshes of the scene's walk, drawn a kind at a time.
**
** What the card needs for it is in dx11drawer.h.  Here is who goes that way and how the helpers put a picture
** together while the main thread is at something else (RTS3DScene's walk, W3DScene.cpp):
**
** - a texture category that is opaque, and each polygon renderer of it, is got ready once: its textures onto the
**   shelves, its material into the table, its triangles into the store, and the kind it is of, which is all that
**   the wrapper would set for it but those three.  A kind with a mapper has that mapper's texture matrix;
** - while the walk is planned, a mesh with nothing of its own but its lights (and its treads' scroll) leaves a
**   record for each of its renderers instead of a task for the texture category;
** - (G311) a soldier's mesh hangs on its skeleton: it brings a place a bone, its vertices lie in the store as they
**   are without a pose, each with its bone's number, and the card bends them.  The processor did, for every
**   soldier in every picture;
** - the records of a stretch of objects are counted by kind there and then, the stretches' counts put together,
**   and each stretch then lays its tasks, clusters and places down where they belong;
** - the main thread sets each kind up once, from the first mesh of it, the way a texture category is set up, and
**   draws all of its clusters: one call, or one a player where the stencil takes the player's number.
**
** Everything else goes the way it always went: a record can be handed back as the task it was made from at any
** time (Give_Back), which is also what happens when the card would not draw a kind.
*/

#ifndef MESHDRAWER_H
#define MESHDRAWER_H

#include "dx11runtime.h"
#include "sortingrenderer.h"		// (G409) AheadPiece

#include <vector>

class DX8PolygonRendererClass;
class DX8TextureCategoryClass;
class HLodClass;
class HTreeClass;
class LightEnvironmentClass;
class LinearOffsetTextureMapperClass;
class MaterialPassClass;
class MeshClass;
class VertexBufferClass;

/// a texture category's (DX8TextureCategoryClass::Drawer): written by the main thread between the walks, read by a walk's jobs
struct DrawerCategory
{
	enum { UNKNOWN = 0, READY = 1, NEVER = 2 };
	unsigned Turn = 0;										///< the drawer's generation all of this is of
	unsigned State = UNKNOWN;
	unsigned long long Stamp = 0;				///< no texture on a shelf was written since (Direct3D11_Drawer_Stamp)
	const void * Shown[2] = { NULL, NULL };		///< the textures' Direct3D 9 selves whose copies lie on the shelves
	unsigned long long MaterialHash = 0;
	const LinearOffsetTextureMapperClass * Scrolls = NULL;		///< its material's, for a mesh that scrolls by itself
	unsigned Class = 0;
	unsigned Material = 0;
	unsigned Slices = 0;
	unsigned Used = 0;									///< the last picture that noted its textures' use (MeshDrawerClass::Get_Ready)
	unsigned Bar = 0;										///< for the log: what makes it NEVER (MeshDrawerClass::Bars)
	unsigned Late = 0;									///< (G314) 1: it blends or leaves the depth alone
	bool Tested = false;								///< (G317) by its alpha
	unsigned Serial = 0;								///< (G320) its own number, for the see-through pieces' groups
	unsigned Stood = 0;									///< (G415) the last plan that asked whether it is as it was got ready, << 1, and whether it was
	unsigned Fog = 0;										///< (G423) the fog's pass over what it is: that kind's number; 0: it leaves the depth alone, and the pass finds nothing of it
	int Formed = -1;										///< (G454) its vertex format's place among those there is a pass's kind for
	float Opacity = 1.0f;								///< the material's
};

/// a polygon renderer's (DX8PolygonRendererClass::Drawer)
struct DrawerPiece
{
	enum { UNKNOWN = 0, READY = 1, NEVER = 2 };
	unsigned Turn = 0;
	unsigned State = UNKNOWN;
	unsigned FirstCorner = 0;
	unsigned Corners = 0;
	unsigned BaseVertex = 0;
	unsigned Bones = 0;									///< (G311) a skin's: how many places its mesh brings, 0 for every other
	unsigned long long BonesUsed = 0;		///< which of them a vertex hangs on
};

/// a renderer of a mesh in the picture
struct DrawerRecord
{
	MeshClass * Mesh;
	DX8PolygonRendererClass * Renderer;
	const float * World;									///< its rows, NULL for an identity
	const HTreeClass * Skeleton;					///< (G311) a skin's, in its place
	unsigned long long Key;							///< its list, kind and number, in the order they are drawn
	unsigned Tables;											///< the material and the light << 16
	unsigned Slices;
	unsigned Entry;											///< its key's place among its stretch's
	float Look[3];											///< the opacity and the scroll, where the kind reads them
};

/* (G415) A model as the drawer took it in the last picture, all of it: its records, which texture categories they are of, its pieces for the
	 sorting pool and which of its records bring a scroll, one behind the other in one piece of memory (HLodClass::Peek_Kept_Plan).  With a whole
	 map in view the plan went through 90,000 meshes a picture, some 30 MB, to find for nearly all of them what it had found before; this is
	 some 3 MB in rows.  It is taken again for the next picture as long as the model's parts, the drawer and those categories are what they
	 were, the object is lit and drawn as a plain one and all of it is in the view: then only its list, its number and its lights are new. */
struct DrawerKept
{
	struct Piece
	{
		MeshClass * Mesh;
		DX8PolygonRendererClass * Renderer;
	};
	void * Memory;											///< what is to be freed
	unsigned Room;											///< bytes for what lies behind this
	unsigned Walk;											///< the last plan it was in: only the next one may take it
	unsigned Version;										///< the model's Get_Parts_Version
	unsigned Epoch;
	unsigned Turn;
	unsigned long long Stamp;
	unsigned short Count;
	unsigned short Categories;
	unsigned short Pieces;
	unsigned short Scrolls;
	bool Fogged;												///< (G423) with the fog's pass
	enum { HEAD = 64 };
	DrawerRecord * Get_Records() { return reinterpret_cast<DrawerRecord *>(reinterpret_cast<char *>(this) + HEAD); }
	DX8TextureCategoryClass ** Get_Categories() { return reinterpret_cast<DX8TextureCategoryClass **>(Get_Records() + Count); }
	Piece * Get_Pieces() { return reinterpret_cast<Piece *>(Get_Categories() + Categories); }
	unsigned char * Get_Scrolls() { return reinterpret_cast<unsigned char *>(Get_Pieces() + Pieces); }
};
static_assert(sizeof(DrawerKept) <= DrawerKept::HEAD, "the records behind it on lines of their own");

/// what a mesh's plan needs to leave records (WalkMeshParams::Drawer): one an object
struct DrawerSeat
{
	DrawerRecord * Records;
	int Count;
	int Most;
	unsigned Light;											///< << 16
	unsigned long long Key;							///< the list, the lights' kinds and the number
	struct DrawerStretch * Stretch;
	float Opacity;											///< (G317) of all it has, for a see-through object; below 0: each material's own
	bool Later;													///< (G317) its meshes have another turn in this picture: nothing is written to them
	size_t SortedBefore;								///< (G409) how many of the stretch's Sorted are other objects'
	bool Fogged;												///< (G423) half in the fog: the fog's pass over all of it, and all of it with the drawer or none
	unsigned Level = 0;									///< (G428) while a mesh with a sort level is taken
	unsigned char Heat = 0;							///< (G454) MeshDrawerClass::HeatKind
	unsigned short HeatNumber = 0;			///< its place in the table of materials
	float HeatShare = 0.0f;							///< how much of its light is left
};

/// the records of some neighbouring objects of the walk: what one job of it leaves
struct DrawerStretch
{
	struct Entry
	{
		unsigned long long Key;
		const DrawerRecord * First;
		unsigned Tasks;
		unsigned Clusters;
		unsigned FirstTask;
		unsigned FirstCluster;
		unsigned Slot;									///< its place in Slots
		unsigned Forward;								///< (G320) where the first of it came in the order of the objects
	};
	std::vector<Entry> Entries;
	std::vector<unsigned short> Slots;			///< Entries' places + 1 by their keys
	std::vector<DX8PolygonRendererClass *> Asked;		///< renderers that are not ready yet
	std::vector<DX8TextureCategoryClass *> Used;		///< categories whose textures' use is to be noted
	std::vector<SortingRendererClass::AheadPiece> Sorted;		///< (G409) for the sorting pool (Stand_Sorted)
	unsigned FirstSorted;
	unsigned Places;
	unsigned FirstPlace;
	unsigned Why[8];										///< for the log: what a piece was not taken for (MeshDrawerClass::Take)
	unsigned Never[12];									///< and by DrawerCategory::Bar
	unsigned Kept[12];									///< meshes that never came to it (MeshDrawerClass::May_Take)
	unsigned Again[3];									///< (G415) models taken as they were, kept anew, and in a test run found to be other than they were
};

class MeshDrawerClass
{
public:
	MeshDrawerClass();

	/* (G314) A list of the walk's is two of these: what is opaque, and what blends or leaves the depth alone, which goes after it and after
		 what the texture categories drew of that list.  Among themselves such pieces never had an order (G257).
		 (G317) The see-through objects, which come at the picture's end, are a list of their own, and those of them that may stand behind a
		 building one more: there they only write their player's number into the stencil.
		 (G320) What is see-through shows in which order it was drawn: a net over what is under it lets it be seen only when that was there
		 first.  So these groups are of one texture category each, in the order a flush of the mesh renderer would take them: container by
		 container, the category that came last first - and a category's own last task first (Lay_Stretch).
		 (G428) The meshes an artist gave a sort level come behind the shadows, the highest level first (DefaultStaticSortListClass): each level is a
		 list of its own, WALK_LEVELS + the level.  They are 800 a picture with a whole map in view, nearly all of them of different kinds, and
		 were put into those lists, rendered into the texture categories and drawn one by one by the main thread. */
	enum { LEVELS_MOST = 32, OBJECTS_A_STRETCH = 32, RECORDS_AN_OBJECT = 112, LISTS = (5 + LEVELS_MOST + 1) * 2, NUMBERS = 256 };
	enum { WALK_UNITS = 0, WALK_OTHERS = 1, WALK_BUILDINGS = 2, WALK_SEE_THROUGH = 3, WALK_MARKS = 4, WALK_LEVELS = 5 };
	/// for the log: why a category goes the old way for good
	enum Bars { BAR_NONE, BAR_BLENDED, BAR_NO_DEPTH, BAR_LATER_PASS, BAR_SORTED, BAR_FORMAT, BAR_STAGES, BAR_NO_VIEW, BAR_NO_SHELF, BAR_MAPPER, BAR_TABLE, BAR_PIECE };

	// Main thread, before the walk is planned: false, and the walk goes without.  The camera is the one the wrapper has.
	bool Begin(int objects);
	bool Is_Begun() const { return Begun; }

	// The planning thread, one after the other: the lighting's number and its kinds' bits, false when it has none.
	bool Light(const LightEnvironmentClass & lighting, unsigned & light, unsigned & kinds);

	// A job of the walk's, each stretch its own: the stretch emptied; an object's seat, before its meshes are planned; its records
	// counted, after (none of them when its plan came to nothing).
	void Open_Stretch(int stretch);
	void Seat(int object, unsigned list, unsigned number, unsigned light, unsigned kinds, DrawerSeat & seat, float opacity = -1.0f, bool later = false,
		bool fogged = false);
	/* (G423) The material pass that darkens what stands half in the fog, for this picture; NULL: such objects are not planned.  A piece of theirs
		 that writes the depth is two records, itself and the pass over it: that one draws where the depth is the piece's, as the texture
		 categories' containers have it (Render_Procedural_Material_Passes), last of its list, and one draw is all of them of a format. */
	void Set_Fog(const MaterialPassClass * pass) { FogPass = pass; }
	bool Has_Fog() const { return Begun && FogPass != NULL; }
	/* (G454) The glow of what stealth hides and a detector sees: one more pass over all of its meshes, lit by next to nothing but a light of
		 its own that fades until the detector's next sweep.  HEAT_OVER: over what is drawn, where the depth is its own; HEAT_ONLY: in its
		 place.  Seventy such buildings and soldiers in view were 1,450 draws of the main thread's own, two a mesh.  Now a record a renderer
		 more, last of its list, and one draw is all of them of a format: how much of the light is left is a row of the table of materials.
		 Heat: that row, by a job of the walk's; -1: it is not there, and will be for the next picture. */
	enum HeatKind { HEAT_NONE = 0, HEAT_OVER = 1, HEAT_ONLY = 2 };
	void Set_Heat(const MaterialPassClass * over, const MaterialPassClass * only) { HeatPasses[0] = over; HeatPasses[1] = only; }
	int Heat(float share);
	void Count(int object, const DrawerSeat & seat, bool planned);
	static int Stretches(int objects) { return (objects + OBJECTS_A_STRETCH - 1) / OBJECTS_A_STRETCH; }

	/* (G415) A job of the walk's, instead of Seat and the model's plan: true when the model was taken as it was in the last picture.  whole: all
		 of it is in the view, as it was then.  Keep: after its plan, when nothing of it went anywhere but to the drawer.
		 A test run ("900042:1") plans every model and has Stand_Kept and Compare say whether what is kept would have been the same. */
	bool Keeps() const { return Begun && KeepsPlans; }
	bool Take_Kept(int object, HLodClass * model, unsigned list, unsigned number, unsigned light, unsigned kinds, const LightEnvironmentClass * lighting,
		bool fogged);
	DrawerKept * Stand_Kept(HLodClass * model, unsigned list, unsigned number, unsigned light, unsigned kinds, bool fogged);
	void Keep(HLodClass * model, const DrawerSeat & seat);
	bool Compare_Kept(DrawerKept * kept, HLodClass * model, const DrawerSeat & seat, bool planned);
	static bool Take_Said(char * text, unsigned size);		///< what Compare_Kept found, a line at a time, for the log
	static void Let_Go(DrawerKept * kept);				///< its model is gone
	static void Drop_Kept_Plans() { ++KeptEpoch; }		///< something they name is no more
	static void Fetch_Kept(const DrawerKept * kept, bool categories);

	// The planning thread: the stretches put together and laid down (on the helpers of the thread it runs on).
	void Lay_Out();

	// A mesh's renderer in the plan (MeshClass::Plan_Walk_Render): true when it left a record.  May_Take: what is asked of the mesh, once.
	struct Stand
	{
		const float * World;
		const HTreeClass * Skeleton;
	};
	static bool May_Take(const DrawerSeat & seat, MeshClass * mesh, Stand & stand);
	/* (G409) A mesh whose triangles are sorted one by one: true when all of it is noted for the sorting pool, and nothing of it left for the
		 texture categories.  Stand_Sorted, once the walk is planned: its nodes (SortingRendererClass::Stand_Ahead), on the helpers of the thread
		 it runs on. */
	static bool Take_Sorted(const DrawerSeat & seat, MeshClass * mesh, const LightEnvironmentClass * lighting);
	bool Sorts_Ahead() const { return Begun && SortsAhead; }
	void Stand_Sorted();
	static bool Take(DrawerSeat & seat, MeshClass * mesh, DX8PolygonRendererClass * renderer, const Stand & stand);
	static bool Takes_Levels();
	/// (G428) all of a mesh with a sort level, or nothing of it
	static bool Take_Level(DrawerSeat & seat, MeshClass * mesh, unsigned level);
	/// (G428) between a level's meshes and the next: what the drawer has of it (DefaultStaticSortListClass::LevelDone)
	static void Draw_Level(unsigned level);

	// (G311) an empty buffer of the format a skin's vertices have in the store, for the wrapper to know it by
	VertexBufferClass * Peek_Skin_Format();

	// Main thread: the plan is taken, or dropped with nothing drawn.
	void Settle(bool taken);
	bool Is_Taken() const { return Taken; }
	/// false: Draw has nothing to do for this list
	bool Has(unsigned list) const { return Taken && (!Laid || ListFirst[list] != ListFirst[list + 1]); }
	// Main thread: a list's kinds.  stencil: NULL, or the reference for each number.  What is not drawn is handed back to the texture
	// categories: true, and the flush that follows draws it.
	bool Draw(unsigned list, const int * stencil);
	// Main thread, once the lists are drawn: some of what was asked for is got ready.
	void Get_Ready();
	/// (G378) the same for a piece that nobody has asked for yet; true: there was something to do
	bool Ready_Ahead(DX8PolygonRendererClass * renderer);

	void Forget();			///< everything, at the end of a match

	// for the log of a test run
	struct Counts
	{
		unsigned Pictures, Records, Tasks, Clusters, Places, Kinds, Draws, Lights, GivenBack, Readied, Asked, NotLaid, Sorted;
		unsigned Glows;						///< (G454)
		double ReadyMS;
		unsigned Why[8];
		unsigned Never[12];
		unsigned Kept[12];
		unsigned Again[3];				///< (G415)
		unsigned Alike;						///< (G453) draws for which the shelves were all that was set
		double PlanMS[8];					///< the walk's lighting, what is carried on, its meshes; the kinds put together, put in order, laid down, copied
	};
	Counts Counted;
	void Describe(char * text, unsigned size) const;

private:
	struct ClassKey
	{
		unsigned Shader;
		unsigned Format;
		unsigned Stages;					///< a bit a stage with a texture
		unsigned Sampling[2];
		unsigned Shelves[2];
		unsigned Sources[4];
		unsigned UV[2];
		unsigned Padding;
		const void * Mappers[2];
	};
	struct Group
	{
		unsigned long long Key;
		const DrawerRecord * First;
		unsigned Tasks;
		unsigned Clusters;
		unsigned FirstTask;
		unsigned FirstCluster;
		unsigned long long Place;			///< (G320) among the see-through groups
		bool Refused;
		unsigned long long Order;			///< (G453) its key with the family of its class before the class itself
	};
	enum { LIGHTS_MOST = 1024, LIGHT_SLOTS = 4096, GROUP_SLOTS = 16384, STRETCH_SLOTS = 8192 };

	static void Lay_Stretch(int stretch, void * context);
	Group * Find_Group(unsigned long long key);
	bool Get_Piece_Ready(DX8PolygonRendererClass * renderer);
	bool Get_Skin_Piece_Ready(DX8PolygonRendererClass * renderer);
	bool Get_Category_Ready(DX8TextureCategoryClass * category);
	bool Give_Back(unsigned list, const int * stencil, bool all);
	int Find_Class(const ClassKey & key);
	unsigned Find_Fog(unsigned format);
	bool Draw_Fog(const Group & group, unsigned clusters);
	bool Draw_Heat(const Group & group, unsigned clusters);
	void Get_Heat_Ready();
	enum { HEAT_STEPS = 1024 };						///< (G454) a step is a sixteenth of the least that shows
	const MaterialPassClass * HeatPasses[2];
	int HeatNumbers[HEAT_STEPS + 1];
	unsigned char HeatAsked[HEAT_STEPS + 1];
	bool HeatWanted;
	const MaterialPassClass * FogPass;		///< (G423)
	std::vector<unsigned> FogFormats;			///< the vertex formats there is a kind of it for

	static void Stand_Sorted_Stretch(int stretch, void * context);
	bool Stands(DX8TextureCategoryClass * category) const;
	static void Free_Let_Go();
	static volatile unsigned KeptEpoch;

	bool KeepsPlans;						///< (G415)
	unsigned Walk;							///< (G415) counts up with every plan
	bool Begun;									///< the plan leaves records
	bool SortsAhead;						///< (G409) and pieces for the sorting pool
	bool Opened;								///< the card's room is open
	bool Laid;									///< and everything lies in it
	bool Taken;									///< the walk goes by it
	unsigned Turn;
	unsigned Serials;						///< (G320) given out
	unsigned long long Stamp;
	unsigned Picture;						///< counts up while it notes the textures' use, else 0
	unsigned Pictures;
	int Objects;
	float View[16];
	float Projection[16];
	DX11DrawerRoom Room;
	DrawerRecord * Records_Of(int object) const { return RecordPlaces[object]; }
	DrawerRecord * Room_Of(int object) const
	{
		return RecordRooms[object / OBJECTS_A_STRETCH] + (size_t)(object % OBJECTS_A_STRETCH) * RECORDS_AN_OBJECT;
	}
	std::vector<DrawerRecord *> RecordPlaces;		///< (G415) an object's: in its stretch's room, or kept with its model
	std::vector<DrawerRecord *> RecordRooms;		///< (G363) a stretch's each, never cleared: a record is written before it is read
	std::vector<unsigned char> RecordCounts;
	std::vector<DrawerStretch> StretchList;
	std::vector<Group> Groups;
	std::vector<unsigned> GroupSlots;
	std::vector<unsigned> GroupOrder;
	std::vector<unsigned> GroupNext;			///< where the next stretch's tasks and clusters of a group go
	unsigned ListFirst[LISTS + 1];
	unsigned TaskTotal;
	unsigned ClusterTotal;
	unsigned PlaceTotal;
	std::vector<unsigned> TaskWords;
	std::vector<unsigned> ClusterWords;
	std::vector<const LightEnvironmentClass *> Lights;
	std::vector<float> LightRows;
	std::vector<unsigned> LightKinds;
	std::vector<unsigned> LightSlots;
	std::vector<unsigned> LightSlotsUsed;
	std::vector<ClassKey> Classes;
	/* (G453) A class's family: the first class that differs from it in nothing but the shelves its textures lie on.  With the whole map in
		 view 300 kinds a picture were set up from nothing, 3 us each of the main thread's, in the order they were first met; now a family's come one
		 behind the other, and from one to the next the shelves are all that is set. */
	std::vector<unsigned> Families;
	bool Alike(unsigned long long key, unsigned long long other) const;
	VertexBufferClass * SkinFormat;
};

extern MeshDrawerClass TheMeshDrawer;

#endif // MESHDRAWER_H
