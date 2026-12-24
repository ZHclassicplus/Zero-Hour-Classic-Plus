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
** (G308) See meshdrawer.h.
*/

#include "meshdrawer.h"

#include "dx11drawer.h"
#include "dx11twin.h"
#include "dx8indexbuffer.h"
#include "dx8polygonrenderer.h"
#include "dx8renderer.h"
#include "dx8vertexbuffer.h"
#include "dx8wrapper.h"
#include "hlod.h"		// (G415)
#include "htree.h"
#include "lightenvironment.h"
#include "mapper.h"
#include "matpass.h"
#include "mesh.h"
#include "meshmdl.h"
#include "sortingrenderer.h"
#include "texture.h"
#include "vertmaterial.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <string>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

MeshDrawerClass TheMeshDrawer;

/* A record's key: which list of the walk's it is of, its kind, whether it brings a scroll, which of its four lights shine from a point -
	 with those the wrapper is set up once - and its number, for which only the stencil's reference changes. */
static const unsigned KEY_LIST_SHIFT = 41;
static const unsigned KEY_LATE_SHIFT = 40;			// (G314) the list's second half
static const unsigned KEY_CATEGORY_SHIFT = 28;	// (G320) which texture category it is of, for see-through pieces alone
static const unsigned KEY_CLASS_SHIFT = 16;
static const unsigned KEY_PART_MASK = 0xfff;		// of either
static const unsigned KEY_FADED_SHIFT = 13;			// (G317) see-through as a whole; the number is then the alpha its pixels are tested against
static const unsigned KEY_SCROLLED_SHIFT = 12;
static const unsigned KEY_KINDS_SHIFT = 8;
static const unsigned KEY_NUMBER_MASK = 0xff;
static const unsigned long long KEY_OWN = ((1ULL << KEY_LIST_SHIFT) - 1) & ~(unsigned long long)((1u << KEY_SCROLLED_SHIFT) - 1);		// (G415) what the piece brings; the rest is its object's

static const unsigned FOG_KINDS = 16;							// (G423) the last of the kinds: the fog's pass over a format, behind all that blends
static const unsigned FOG_FIRST = KEY_PART_MASK - FOG_KINDS + 1;
static inline bool Is_Fog(unsigned long long key)
{
	return ((unsigned)(key >> KEY_CLASS_SHIFT) & KEY_PART_MASK) >= FOG_FIRST;
}
static const unsigned HEAT_FIRST = FOG_FIRST - 2 * FOG_KINDS;	// (G454) before them the glow's two passes, each over a format
static inline bool Is_Heat(unsigned long long key)
{
	const unsigned its_class = (unsigned)(key >> KEY_CLASS_SHIFT) & KEY_PART_MASK;
	return its_class >= HEAT_FIRST && its_class < FOG_FIRST;
}

/// (G415) a record's whole key: what it brings, in an object's list, with its number and its lights' kinds
static inline unsigned long long Key_In(unsigned long long own, unsigned list, unsigned number, unsigned kinds)
{
	own &= KEY_OWN;
	const unsigned level = list == MeshDrawerClass::WALK_SEE_THROUGH ? 0 : (unsigned)(own >> KEY_CATEGORY_SHIFT) & KEY_PART_MASK;		// (G428)
	if (level != 0) {
		return own | ((unsigned long long)(MeshDrawerClass::WALK_LEVELS + level) << KEY_LIST_SHIFT) | (kinds << KEY_KINDS_SHIFT);
	}
	return own | ((unsigned long long)list << KEY_LIST_SHIFT) | (Is_Fog(own) ? 0 : kinds << KEY_KINDS_SHIFT) | (number & KEY_NUMBER_MASK);
}

/// what the wrapper is set up by: the key without its number and without the category
static unsigned long long Set_Up_Of(unsigned long long key)
{
	return (key & ~((unsigned long long)KEY_PART_MASK << KEY_CATEGORY_SHIFT)) >> KEY_KINDS_SHIFT;
}

static unsigned Clusters_Of(unsigned corners)
{
	return (corners + DX11DrawerClass::CLUSTER_CORNERS - 1) / DX11DrawerClass::CLUSTER_CORNERS;
}

static unsigned Key_Slot(unsigned long long key, unsigned slots)
{
	return (unsigned)((key * 0x9e3779b97f4a7c15ULL) >> 40) & (slots - 1);
}

MeshDrawerClass::MeshDrawerClass() :
	FogPass(NULL),
	KeepsPlans(false),
	Walk(0),
	Begun(false),
	SortsAhead(false),
	Opened(false),
	Laid(false),
	Taken(false),
	Turn(0),
	Serials(0),
	Stamp(0),
	Picture(0),
	Pictures(0),
	Objects(0),
	TaskTotal(0),
	ClusterTotal(0),
	PlaceTotal(0),
	SkinFormat(NULL)
{
	memset(&Counted, 0, sizeof(Counted));
	memset(&Room, 0, sizeof(Room));
	memset(ListFirst, 0, sizeof(ListFirst));
	HeatPasses[0] = HeatPasses[1] = NULL;
	HeatWanted = false;
	memset(HeatNumbers, 0xff, sizeof(HeatNumbers));
	memset(HeatAsked, 0, sizeof(HeatAsked));
}

void MeshDrawerClass::Forget()
{
	Settle(false);
	if (Turn != 0 && Direct3D11_Drawer() != NULL && Direct3D11_Drawer()->Generation() == Turn) {
		Direct3D11_Drawer()->Release();
	}
	Turn = 0;
	Classes.clear(); Families.clear();
	memset(HeatNumbers, 0xff, sizeof(HeatNumbers));		// (G454)
	REF_PTR_RELEASE(SkinFormat);
	StretchList.clear();		// what it asked for may be gone
	Drop_Kept_Plans();
	Free_Let_Go();
	PlaceTotal = ClusterTotal = TaskTotal = 0;
}

bool MeshDrawerClass::Begin(int objects)
{
	Settle(false);
	DX11DrawerClass * const card = Direct3D11_Drawer();
	if (card == NULL || objects <= 0 || !Direct3D11_Present_Is_Enabled() || (TheDrawingAsBefore & DRAWING_AS_BEFORE_DRAWER) != 0
			|| DX8TextureCategoryClass::Is_Force_Multiply()) {
		return false;
	}
	#ifdef WWDEBUG
	if (WW3D::Expose_Prelit()) {
		return false;
	}
	#endif
	if (Turn != card->Generation()) {
		Turn = card->Generation();
		Classes.clear(); Families.clear();
		memset(HeatNumbers, 0xff, sizeof(HeatNumbers));
	}
	// room for as much as the last picture had and a quarter more
	if (!Direct3D11_Drawer_Open(std::max(PlaceTotal + PlaceTotal / 4, 4096u), std::max(ClusterTotal + ClusterTotal / 4, 16384u),
			std::max(TaskTotal + TaskTotal / 4, 8192u), std::max((unsigned)Lights.size() * 2, 256u), Room)) {
		return false;
	}
	Opened = true;
	TheDX8MeshRenderer.Number_Containers();			// (G320)
	Stamp = Direct3D11_Drawer_Stamp();
	KeepsPlans = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_KEPT) == 0;		// (G415)
	static unsigned ways[2] = { 0, 0 };		// a test's, by turns: what was kept is of the other way
	if (ways[0] != TheDrawingAsBefore || ways[1] != TheDrawingAsBefore2) {
		ways[0] = TheDrawingAsBefore;
		ways[1] = TheDrawingAsBefore2;
		Drop_Kept_Plans();
	}
	++Walk;
	Free_Let_Go();
	memcpy(View, DX8Wrapper::Peek_View(), sizeof(View));
	memcpy(Projection, Direct3D11_Drawer_Projection(), sizeof(Projection));
	++Pictures;
	Picture = (Pictures & 63) == 0 ? Pictures : 0;

	Objects = objects;
	if (StretchList.size() < (size_t)Stretches(objects)) {
		StretchList.resize(Stretches(objects));
	}
	// (G363) a piece of room a stretch: with a whole map in view it is 80 MB, which one array cleared and copied over whenever the view grew
	while (RecordRooms.size() < (size_t)Stretches(objects)) {
		RecordRooms.push_back(static_cast<DrawerRecord *>(malloc(sizeof(DrawerRecord) * OBJECTS_A_STRETCH * RECORDS_AN_OBJECT)));
	}
	if (RecordCounts.size() < (size_t)objects) {
		RecordCounts.resize(objects);
		RecordPlaces.resize(objects);
	}
	if (LightSlots.empty()) {
		LightSlots.assign(LIGHT_SLOTS, 0);
	}
	for (size_t used = 0; used < LightSlotsUsed.size(); ++used) {
		LightSlots[LightSlotsUsed[used]] = 0;
	}
	LightSlotsUsed.clear();
	Lights.clear();
	LightRows.clear();
	LightKinds.clear();
	SortsAhead = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_SORTED) == 0 && WW3D::Is_Sorting_Enabled();
	Begun = true;
	return true;
}

bool MeshDrawerClass::Light(const LightEnvironmentClass & lighting, unsigned & light, unsigned & kinds)
{
	const void * const key = lighting.Peek_Instanced_Key();
	if (key == NULL) {
		return false;
	}
	const unsigned long long hash = lighting.Get_Instanced_Key_Hash();
	unsigned at = (unsigned)(hash >> 20) & (LIGHT_SLOTS - 1);
	for (; LightSlots[at] != 0; at = (at + 1) & (LIGHT_SLOTS - 1)) {
		const unsigned known = LightSlots[at] - 1;
		if (Lights[known]->Get_Instanced_Key_Hash() == hash
				&& memcmp(Lights[known]->Peek_Instanced_Key(), key, DX8_Instanced_Light_Key_Bytes()) == 0) {
			light = known;
			kinds = LightKinds[known];
			return true;
		}
	}
	if (Lights.size() >= LIGHTS_MOST || Lights.size() >= Room.LightRoom) {
		return false;
	}
	light = (unsigned)Lights.size();
	kinds = 0;
	for (int index = 0; index < lighting.Get_Light_Count() && index < 4; ++index) {
		kinds |= lighting.isPointLight(index) ? 1u << index : 0;
	}
	LightSlots[at] = light + 1;
	LightSlotsUsed.push_back(at);
	Lights.push_back(&lighting);
	LightKinds.push_back(kinds);
	const size_t row = LightRows.size();
	LightRows.resize(row + DX11DrawerClass::LIGHT_ROWS * 4);
	DX8Wrapper::Environment_Rows(lighting, View, &LightRows[row]);
	return true;
}

void MeshDrawerClass::Open_Stretch(int stretch)
{
	DrawerStretch & its = StretchList[stretch];
	if (its.Slots.empty()) {
		its.Slots.assign(STRETCH_SLOTS, 0);
	} else {
		for (size_t index = 0; index < its.Entries.size(); ++index) {
			its.Slots[its.Entries[index].Slot] = 0;
		}
	}
	its.Entries.clear();
	its.Asked.clear();
	its.Used.clear();
	its.Sorted.clear();
	its.Places = 0;
	its.FirstPlace = 0;
	memset(its.Why, 0, sizeof(its.Why));
	memset(its.Never, 0, sizeof(its.Never));
	memset(its.Kept, 0, sizeof(its.Kept));
	memset(its.Again, 0, sizeof(its.Again));
}

void MeshDrawerClass::Seat(int object, unsigned list, unsigned number, unsigned light, unsigned kinds, DrawerSeat & seat, float opacity, bool later,
	bool fogged)
{
	seat.Fogged = fogged;
	seat.Records = RecordPlaces[object] = Room_Of(object);
	seat.Count = 0;
	seat.Most = RECORDS_AN_OBJECT;
	seat.Light = light << 16;
	seat.Key = ((unsigned long long)list << KEY_LIST_SHIFT) | (kinds << KEY_KINDS_SHIFT) | (number & KEY_NUMBER_MASK);
	seat.Stretch = &StretchList[object / OBJECTS_A_STRETCH];
	seat.Opacity = opacity;
	seat.Later = later;
	seat.Heat = HEAT_NONE;
	seat.SortedBefore = seat.Stretch->Sorted.size();
}

VertexBufferClass * MeshDrawerClass::Peek_Skin_Format()
{
	if (SkinFormat == NULL) {
		SkinFormat = NEW_REF(DX8VertexBufferClass, (dynamic_fvf_type, 3));
	}
	return SkinFormat;
}

bool MeshDrawerClass::May_Take(const DrawerSeat & seat, MeshClass * mesh, Stand & stand)
{
	const int own = MeshGeometryClass::ALIGNED | MeshGeometryClass::ORIENTED | MeshGeometryClass::SORT | MeshGeometryClass::TEAM_GLOW;
	MeshModelClass * const model = mesh->Peek_Model();
	const bool skin = model->Get_Flag(MeshGeometryClass::SKIN) != 0;
	// a model with more passes than one draws the others where the depth is what the first left: all of them the one way.
	// (G413) Of two, and the second one that blends over the first, both are taken, or none (MeshClass::Plan_Walk_Render): the first is with what is
	// opaque, the second after that and after all that the texture categories draw of the list.
	// a skin's offset is its last fill's and means nothing here
	// (G317) what the mesh was given for its turn is asked only when this is it; what adds to the picture fades by its colour, not its alpha
	const int kept = seat.Count >= seat.Most ? 1 : !seat.Later && mesh->Get_Draw_Effect() != 0 ? 2
		: !seat.Later && mesh->Get_Alpha_Override() != 1.0f ? 3 : seat.Opacity >= 0.0f && mesh->Is_Additive() ? 10
		: model->Get_Flag((MeshGeometryClass::FlagsType)own) != 0 ? model->Get_Flag(MeshGeometryClass::SORT) != 0 ? 4
		: model->Get_Flag(MeshGeometryClass::TEAM_GLOW) != 0 ? 8 : 9
		: model->Get_Pass_Count() != 1 && (model->Get_Pass_Count() != 2 || seat.Later || seat.Opacity >= 0.0f || (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_PASSES) != 0) ? 5
		: !skin && mesh->Get_Base_Vertex_Offset() != 0 ? 6 : 0;
	if (kept != 0) {
		++seat.Stretch->Kept[kept];
		return false;
	}
	for (RenderObjClass * above = mesh->Get_Container(); above != NULL; above = above->Get_Container()) {
		if (above->Are_Sub_Object_Transforms_Dirty()) {
			++seat.Stretch->Kept[7];
			return false;			// the main thread's to bring up to date
		}
	}
	stand.Skeleton = NULL;
	stand.World = NULL;
	if (skin) {
		stand.Skeleton = mesh->Get_Container() != NULL ? mesh->Get_Container()->Get_HTree() : NULL;
		return stand.Skeleton != NULL && (TheDrawingAsBefore & DRAWING_AS_BEFORE_SOLDIERS) == 0;
	}
	if (!mesh->Is_Transform_Identity_No_Validity_Check()) {
		stand.World = (const float *)&mesh->Get_Transform_No_Validity_Check();
	}
	return true;
}

bool MeshDrawerClass::Take_Sorted(const DrawerSeat & seat, MeshClass * mesh, const LightEnvironmentClass * lighting)
{
	MeshModelClass * const model = mesh->Peek_Model();
	const int own = MeshGeometryClass::ALIGNED | MeshGeometryClass::ORIENTED | MeshGeometryClass::SKIN;
	// what fades is not asked: the sorted pieces never did (DX8TextureCategoryClass::Render)
	if (!TheMeshDrawer.SortsAhead || seat.Later || lighting == NULL || mesh->Get_Draw_Effect() != 0 || model->Get_Flag((MeshGeometryClass::FlagsType)own) != 0
			|| model->Get_Pass_Count() != 1 || mesh->Get_Base_Vertex_Offset() != 0) {
		return false;
	}
	for (RenderObjClass * above = mesh->Get_Container(); above != NULL; above = above->Get_Container()) {
		if (above->Are_Sub_Object_Transforms_Dirty()) {
			return false;			// as May_Take
		}
	}
	std::vector<SortingRendererClass::AheadPiece> & sorted = seat.Stretch->Sorted;
	const size_t before = sorted.size();
	for (DX8PolygonRendererListIterator it(&model->Get_Polygon_Renderer_List()); !it.Is_Done(); it.Next()) {
		DX8PolygonRendererClass * const renderer = it.Peek_Obj();
		DX8FVFCategoryContainer * const container = renderer->Get_Texture_Category()->Get_Container();
		if (seat.Fogged && renderer->Get_Texture_Category()->Get_Shader().Get_Depth_Mask() == ShaderClass::DEPTH_WRITE_ENABLE) {
			sorted.resize(before);
			return false;			// (G423) the fog's pass finds it: the old way, all of the object
		}
		if (renderer->Is_Strip() || !container->Is_Sorting() || !container->Is_Rigid() || container->Peek_Index_Buffer() == NULL
				|| static_cast<DX8RigidFVFCategoryContainer *>(container)->Peek_Vertex_Buffer() == NULL) {
			sorted.resize(before);
			return false;
		}
		const SortingRendererClass::AheadPiece piece = { mesh, renderer, lighting };
		sorted.push_back(piece);
	}
	return true;
}

void MeshDrawerClass::Stand_Sorted_Stretch(int stretch, void * context)
{
	const DrawerStretch & its = static_cast<MeshDrawerClass *>(context)->StretchList[stretch];
	for (size_t index = 0; index < its.Sorted.size(); ++index) {
		SortingRendererClass::Stand_Ahead(its.FirstSorted + (unsigned)index, its.Sorted[index]);
	}
}

void MeshDrawerClass::Stand_Sorted()
{
	const int stretches = Stretches(Objects);
	unsigned total = 0;
	for (int index = 0; index < stretches; ++index) {
		StretchList[index].FirstSorted = total;
		total += (unsigned)StretchList[index].Sorted.size();
	}
	SortingRendererClass::Open_Ahead(total, View);
	if (total != 0) {
		SortingRendererClass::Parallel_For(stretches, 2, Stand_Sorted_Stretch, this);
	}
	Counted.Sorted += total;
}

/// a mesh that scrolls by itself brings its scroll
static inline void Look_At_Scroll(DrawerRecord & record, const DrawerCategory & kind)
{
	const void * const own = record.Mesh->Get_User_Data();
	if (own != NULL && *(const int *)own == RenderObjClass::USER_DATA_MATERIAL_OVERRIDE) {
		record.Key |= 1u << KEY_SCROLLED_SHIFT;
		kind.Scrolls->Offset_As_Applied(((const RenderObjClass::Material_Override *)own)->customUVOffset, record.Look[1], record.Look[2]);
	}
}

/* (G415) see meshdrawer.h */
volatile unsigned MeshDrawerClass::KeptEpoch = 1;
static std::mutex LetGoLock;
static std::vector<DrawerKept *> LetGo;			// a picture may still be made of what is kept of a model that goes: freed when the next plan begins
static std::vector<std::string> Said;				// a test run's

bool MeshDrawerClass::Take_Said(char * text, unsigned size)
{
	std::lock_guard<std::mutex> lock(LetGoLock);
	if (Said.empty()) {
		return false;
	}
	snprintf(text, size, "%s", Said.front().c_str());
	Said.erase(Said.begin());
	return true;
}

void MeshDrawerClass::Let_Go(DrawerKept * kept)
{
	std::lock_guard<std::mutex> lock(LetGoLock);
	LetGo.push_back(kept);
}

void MeshDrawerClass::Free_Let_Go()
{
	std::lock_guard<std::mutex> lock(LetGoLock);
	for (size_t index = 0; index < LetGo.size(); ++index) {
		free(LetGo[index]->Memory);
	}
	LetGo.clear();
}

void MeshDrawerClass::Fetch_Kept(const DrawerKept * kept, bool categories)
{
	const char * const lines = reinterpret_cast<const char *>(kept) + DrawerKept::HEAD;
	const unsigned records = kept->Count;
	if (categories) {
		if (kept->Categories != 0) {
			WW3D_FETCH_AHEAD(lines + (size_t)records * sizeof(DrawerRecord));
		}
		return;
	}
	for (unsigned index = std::min(records, 12u); index > 0; --index) {		// what comes behind them the processor asks for by itself
		WW3D_FETCH_AHEAD_TO_WRITE(lines + (size_t)(index - 1) * sizeof(DrawerRecord));
	}
}

/// what Take asks of a category, once a plan, by whoever needs it first
bool MeshDrawerClass::Stands(DX8TextureCategoryClass * category) const
{
	DrawerCategory & kind = category->Drawer;
	const unsigned stood = kind.Stood;
	if ((stood ^ (Walk << 1)) <= 1u) {
		return (stood & 1) != 0;
	}
	bool good = kind.Turn == Turn && kind.State == DrawerCategory::READY && kind.Stamp == Stamp && category->Peek_Material()->Is_Applied_As(kind.MaterialHash);
	for (int stage = 0; stage < 2 && good; ++stage) {
		const TextureClass * const texture = category->Peek_Texture(stage);
		good = texture == NULL || (texture->Is_Initialized() && texture->Is_Showing(kind.Shown[stage]));
	}
	kind.Stood = (Walk << 1) | (good ? 1u : 0u);
	return good;
}

DrawerKept * MeshDrawerClass::Stand_Kept(HLodClass * model, unsigned list, unsigned number, unsigned light, unsigned kinds, bool fogged)
{
	DrawerKept * const kept = model->Peek_Kept_Plan();
	if (kept == NULL || kept->Fogged != fogged || kept->Walk + 1 != Walk || kept->Version != model->Get_Parts_Version() || kept->Epoch != KeptEpoch || kept->Turn != Turn
			|| kept->Stamp != Stamp || (kept->Pieces != 0 && !SortsAhead) || model->Are_Sub_Object_Transforms_Dirty()) {
		return NULL;
	}
	DX8TextureCategoryClass * const * const categories = kept->Get_Categories();
	for (unsigned index = 0; index < kept->Categories; ++index) {
		if (!Stands(categories[index])) {
			return NULL;
		}
	}
	DrawerRecord * const records = kept->Get_Records();
	for (unsigned index = 0; index < kept->Count; ++index) {
		records[index].Key = Key_In(records[index].Key, list, number, kinds);
		records[index].Tables = (records[index].Tables & 0xffff) | (light << 16);
	}
	const unsigned char * const scrolls = kept->Get_Scrolls();
	for (unsigned index = 0; index < kept->Scrolls; ++index) {
		DrawerRecord & record = records[scrolls[index]];
		record.Key &= ~(unsigned long long)(1u << KEY_SCROLLED_SHIFT);
		record.Look[1] = record.Look[2] = 0.0f;
		Look_At_Scroll(record, record.Renderer->Get_Texture_Category()->Drawer);
	}
	return kept;
}

bool MeshDrawerClass::Take_Kept(int object, HLodClass * model, unsigned list, unsigned number, unsigned light, unsigned kinds, const LightEnvironmentClass * lighting,
	bool fogged)
{
	DrawerKept * const kept = Stand_Kept(model, list, number, light, kinds, fogged);
	if (kept == NULL) {
		return false;
	}
	DrawerStretch & stretch = StretchList[object / OBJECTS_A_STRETCH];
	DrawerSeat seat;
	seat.Records = RecordPlaces[object] = kept->Get_Records();
	seat.Count = kept->Count;
	seat.Stretch = &stretch;
	seat.SortedBefore = stretch.Sorted.size();
	const DrawerKept::Piece * const pieces = kept->Get_Pieces();
	for (unsigned index = 0; index < kept->Pieces; ++index) {
		const SortingRendererClass::AheadPiece piece = { pieces[index].Mesh, pieces[index].Renderer, lighting };
		stretch.Sorted.push_back(piece);
	}
	if (Picture != 0) {		// as Take notes it
		DX8TextureCategoryClass * const * const categories = kept->Get_Categories();
		for (unsigned index = 0; index < kept->Categories; ++index) {
			if (categories[index]->Drawer.Used != Picture) {
				categories[index]->Drawer.Used = Picture;
				stretch.Used.push_back(categories[index]);
			}
		}
	}
	Count(object, seat, true);
	kept->Walk = Walk;
	++stretch.Again[0];
	return true;
}

void MeshDrawerClass::Keep(HLodClass * model, const DrawerSeat & seat)
{
	DX8TextureCategoryClass * categories[RECORDS_AN_OBJECT];
	unsigned char scrolls[RECORDS_AN_OBJECT];
	unsigned kinds = 0, scrolling = 0;
	for (int index = 0; index < seat.Count; ++index) {
		DX8TextureCategoryClass * const category = seat.Records[index].Renderer->Get_Texture_Category();
		unsigned at = 0;
		while (at < kinds && categories[at] != category) {
			++at;
		}
		if (at == kinds) {
			categories[kinds++] = category;
		}
		if (category->Drawer.Scrolls != NULL && !Is_Fog(seat.Records[index].Key)) {
			scrolls[scrolling++] = (unsigned char)index;
		}
	}
	const std::vector<SortingRendererClass::AheadPiece> & sorted = seat.Stretch->Sorted;
	const unsigned pieces = (unsigned)(sorted.size() - seat.SortedBefore);
	const unsigned room = (unsigned)(seat.Count * sizeof(DrawerRecord) + kinds * sizeof(categories[0]) + pieces * sizeof(DrawerKept::Piece)) + scrolling;
	if (pieces > 0xffff) {
		return;
	}
	DrawerKept * kept = model->Peek_Kept_Plan();
	if (kept == NULL || kept->Room < room) {
		if (kept != NULL) {
			free(kept->Memory);			// nothing of this picture's is in it: a model that was taken as it was is not kept anew
		}
		const unsigned whole = (room + 127) & ~63u;
		void * const memory = malloc(DrawerKept::HEAD + whole + 64);
		if (memory == NULL) {
			model->Set_Kept_Plan(NULL);
			return;
		}
		kept = reinterpret_cast<DrawerKept *>(((size_t)memory + 63) & ~(size_t)63);
		kept->Memory = memory;
		kept->Room = whole;
		model->Set_Kept_Plan(kept);
	}
	kept->Walk = Walk;
	kept->Version = model->Get_Parts_Version();
	kept->Epoch = KeptEpoch;
	kept->Turn = Turn;
	kept->Stamp = Stamp;
	kept->Count = (unsigned short)seat.Count;
	kept->Categories = (unsigned short)kinds;
	kept->Pieces = (unsigned short)pieces;
	kept->Scrolls = (unsigned short)scrolling;
	kept->Fogged = seat.Fogged;
	DrawerRecord * const records = kept->Get_Records();
	memcpy(records, seat.Records, seat.Count * sizeof(DrawerRecord));
	for (int index = 0; index < seat.Count; ++index) {
		if (records[index].World == NULL && records[index].Skeleton == NULL) {		// where it stands now is no matter of its own
			records[index].World = (const float *)&records[index].Mesh->Get_Transform_No_Validity_Check();
		}
	}
	memcpy(kept->Get_Categories(), categories, kinds * sizeof(categories[0]));
	DrawerKept::Piece * const own = kept->Get_Pieces();
	for (unsigned index = 0; index < pieces; ++index) {
		own[index].Mesh = const_cast<MeshClass *>(sorted[seat.SortedBefore + index].Mesh);
		own[index].Renderer = const_cast<DX8PolygonRendererClass *>(sorted[seat.SortedBefore + index].Renderer);
	}
	memcpy(kept->Get_Scrolls(), scrolls, scrolling);
	++seat.Stretch->Again[1];
}

bool MeshDrawerClass::Compare_Kept(DrawerKept * kept, HLodClass * model, const DrawerSeat & seat, bool planned)
{
	const std::vector<SortingRendererClass::AheadPiece> & sorted = seat.Stretch->Sorted;
	bool same = planned && kept->Count == seat.Count && kept->Pieces == sorted.size() - seat.SortedBefore;
	const DrawerRecord * const records = kept->Get_Records();
	int differs = -1;
	for (int index = 0; index < seat.Count && same; ++index) {
		const DrawerRecord & one = records[index];
		const DrawerRecord & other = seat.Records[index];
		same = one.Mesh == other.Mesh && one.Renderer == other.Renderer && one.Skeleton == other.Skeleton && one.Key == other.Key && one.Tables == other.Tables
			&& one.Slices == other.Slices && memcmp(one.Look, other.Look, sizeof(one.Look)) == 0
			&& (other.World == one.World || (other.World == NULL && one.World == (const float *)&other.Mesh->Get_Transform_No_Validity_Check()));
		differs = same ? -1 : index;
	}
	const DrawerKept::Piece * const pieces = kept->Get_Pieces();
	for (unsigned index = 0; index < kept->Pieces && same; ++index) {
		same = pieces[index].Mesh == sorted[seat.SortedBefore + index].Mesh && pieces[index].Renderer == sorted[seat.SortedBefore + index].Renderer;
	}
	if (same) {
		kept->Walk = Walk;			// and not anew: what is kept grows as old as it would
		++seat.Stretch->Again[0];
	} else {
		++seat.Stretch->Again[2];
		static volatile int said = 0;
		if (said < 40) {
			++said;
			char text[400];
			const DrawerRecord * const one = differs >= 0 ? &records[differs] : NULL;
			const DrawerRecord * const other = differs >= 0 ? &seat.Records[differs] : NULL;
			snprintf(text, sizeof(text), "%s, planned %d, records %d and %d, sorted %u and %u, the first at %d (%s: key %llx %llx tables %x %x look %f %f)", model->Get_Name(),
				planned ? 1 : 0, (int)kept->Count, seat.Count, (unsigned)kept->Pieces, (unsigned)(sorted.size() - seat.SortedBefore), differs,
				other != NULL ? other->Mesh->Get_Name() : "", one != NULL ? one->Key : 0ULL, other != NULL ? other->Key : 0ULL, one != NULL ? one->Tables : 0u,
				other != NULL ? other->Tables : 0u, one != NULL ? one->Look[1] : 0.0f, other != NULL ? other->Look[1] : 0.0f);
			std::lock_guard<std::mutex> lock(LetGoLock);
			Said.push_back(text);
		}
	}
	return same;
}

bool MeshDrawerClass::Take(DrawerSeat & seat, MeshClass * mesh, DX8PolygonRendererClass * renderer, const Stand & stand)
{
	const MeshDrawerClass & drawer = TheMeshDrawer;
	DX8TextureCategoryClass * const category = renderer->Get_Texture_Category();
	DrawerCategory & kind = category->Drawer;
	const DrawerPiece & piece = renderer->Drawer;
	const bool known = kind.Turn == drawer.Turn && piece.Turn == drawer.Turn;
	if ((kind.Turn == drawer.Turn && kind.State == DrawerCategory::NEVER) || (known && piece.State == DrawerPiece::NEVER)) {
		++seat.Stretch->Why[0];
		++seat.Stretch->Never[kind.State == DrawerCategory::NEVER ? kind.Bar : (unsigned)BAR_PIECE];
		return false;
	}
	if (kind.Late != 0 && known && category->Get_Pass() == 0 && mesh->Peek_Model()->Get_Pass_Count() != 1) {
		return false;			// (G413) its passes would stand side by side
	}
	unsigned why = !known || kind.State != DrawerCategory::READY || piece.State != DrawerPiece::READY ? 1 : kind.Stamp != drawer.Stamp ? 2
		: !category->Peek_Material()->Is_Applied_As(kind.MaterialHash) ? 3 : 0;
	for (int stage = 0; stage < 2 && why == 0; ++stage) {
		const TextureClass * const texture = category->Peek_Texture(stage);
		if (texture != NULL) {
			why = !texture->Is_Initialized() ? 4 : !texture->Is_Showing(kind.Shown[stage]) ? 5 : 0;
		}
	}
	if (why != 0) {
		++seat.Stretch->Why[why];
		seat.Stretch->Asked.push_back(renderer);
		return false;
	}
	const bool fog = seat.Fogged && kind.Fog != 0 && renderer->Get_Pass() == 0 && seat.Level == 0;		// (G423)
	const bool glow = seat.Heat != HEAT_NONE && renderer->Get_Pass() == 0 && seat.Level == 0;		// (G454)
	if (seat.Count + (fog || glow ? 1 : 0) >= seat.Most || (piece.Bones != 0) != (stand.Skeleton != NULL)
			|| (stand.Skeleton != NULL && piece.Bones > (unsigned)stand.Skeleton->Num_Pivots()) || (glow && kind.Formed < 0)) {
		return false;
	}
	DrawerRecord & record = seat.Records[seat.Count++];
	record.Mesh = mesh;
	record.Renderer = renderer;
	record.World = stand.World;
	record.Skeleton = stand.Skeleton;
	record.Key = seat.Key | ((unsigned long long)kind.Class << KEY_CLASS_SHIFT)
		| (seat.Opacity >= 0.0f ? (unsigned long long)(kind.Serial & KEY_PART_MASK) << KEY_CATEGORY_SHIFT : (unsigned long long)kind.Late << KEY_LATE_SHIFT);
	if (seat.Level != 0) {		// (G428)
		record.Key = Key_In(record.Key | ((unsigned long long)seat.Level << KEY_CATEGORY_SHIFT), 0, 0, (unsigned)(record.Key >> KEY_KINDS_SHIFT) & 0xf);
	}
	record.Tables = kind.Material | seat.Light;
	record.Slices = kind.Slices;
	record.Entry = 0;
	record.Look[0] = kind.Opacity;
	record.Look[1] = record.Look[2] = 0.0f;
	if (seat.Opacity >= 0.0f) {			// (G317) as DX8TextureCategoryClass::Render does it: in place of the material's, and the test goes with it
		const int reference = DX8TextureCategoryClass::ALPHA_REFERENCE;
		record.Look[0] = seat.Opacity;
		record.Key |= (1u << KEY_FADED_SHIFT) | (unsigned)(kind.Tested ? (int)((float)reference * seat.Opacity) : reference);
	}
	if (kind.Scrolls != NULL) {
		Look_At_Scroll(record, kind);
	}
	if (fog) {
		DrawerRecord & over = seat.Records[seat.Count++];
		over = record;
		over.Key = (seat.Key & ~(unsigned long long)(0xf << KEY_KINDS_SHIFT)) | (1ULL << KEY_LATE_SHIFT) | ((unsigned long long)kind.Fog << KEY_CLASS_SHIFT);
		over.Slices = 0;
		over.Look[1] = over.Look[2] = 0.0f;
	}
	if (seat.Heat != HEAT_NONE && seat.Level == 0) {		// (G454)
		if (seat.Heat == HEAT_ONLY) {
			--seat.Count;			// in its place; and nothing of its later passes
		}
		if (glow) {
			const DrawerRecord its = record;
			DrawerRecord & over = seat.Records[seat.Count++];
			over = its;
			over.Key = seat.Key | (1ULL << KEY_LATE_SHIFT) | ((unsigned long long)(HEAT_FIRST + (seat.Heat == HEAT_ONLY ? FOG_KINDS : 0) + (unsigned)kind.Formed) << KEY_CLASS_SHIFT);
			over.Tables = seat.HeatNumber | seat.Light;
			over.Slices = 0;
			over.Look[0] = 1.0f;
			over.Look[1] = seat.HeatShare;			// the kind reads none of these: for Give_Back
			over.Look[2] = 0.0f;
		}
	}
	if (drawer.Picture != 0 && kind.Used != drawer.Picture) {
		kind.Used = drawer.Picture;			// two helpers at once: noted twice
		seat.Stretch->Used.push_back(category);
	}
	return true;
}

bool MeshDrawerClass::Take_Level(DrawerSeat & seat, MeshClass * mesh, unsigned level)
{
	Stand stand;
	if (level > LEVELS_MOST || seat.Later || seat.Opacity >= 0.0f || mesh->Peek_Model()->Get_Polygon_Renderer_List().Is_Empty() || !May_Take(seat, mesh, stand)) {
		return false;
	}
	const int before = seat.Count;
	bool all = true;
	seat.Level = level;
	for (DX8PolygonRendererListIterator it(&mesh->Peek_Model()->Get_Polygon_Renderer_List()); !it.Is_Done(); it.Next()) {
		all = Take(seat, mesh, it.Peek_Obj(), stand) && all;		// each asks for what it lacks
	}
	seat.Level = 0;
	if (!all) {
		seat.Count = before;
	}
	return all;
}

bool MeshDrawerClass::Takes_Levels()
{
	return (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_LEVELS) == 0;
}

void MeshDrawerClass::Draw_Level(unsigned level)
{
	const unsigned list = (WALK_LEVELS + level) * 2;
	bool given = level <= LEVELS_MOST && TheMeshDrawer.Has(list) && TheMeshDrawer.Draw(list, NULL);
	given = (level <= LEVELS_MOST && TheMeshDrawer.Has(list + 1) && TheMeshDrawer.Draw(list + 1, NULL)) || given;
	if (given) {
		TheDX8MeshRenderer.Flush();
	}
}

void MeshDrawerClass::Count(int object, const DrawerSeat & seat, bool planned)
{
	const int count = planned ? seat.Count : 0;
	if (!planned && seat.Stretch->Sorted.size() > seat.SortedBefore) {
		seat.Stretch->Sorted.resize(seat.SortedBefore);		// (G409) the object goes the old way, all of it
	}
	RecordCounts[object] = (unsigned char)count;
	static_assert(RECORDS_AN_OBJECT < 256 && RECORDS_AN_OBJECT * OBJECTS_A_STRETCH * 2 < STRETCH_SLOTS, "an object's records counted, a stretch's kinds in its slots");
	DrawerStretch & stretch = *seat.Stretch;
	const MeshClass * last = NULL;
	for (int index = 0; index < count; ++index) {
		DrawerRecord & record = seat.Records[index];
		if (record.Mesh != last) {
			last = record.Mesh;
			stretch.Places += record.Skeleton != NULL ? record.Renderer->Drawer.Bones : 1;
		}
		unsigned at = Key_Slot(record.Key, STRETCH_SLOTS);
		for (; stretch.Slots[at] != 0 && stretch.Entries[stretch.Slots[at] - 1].Key != record.Key; at = (at + 1) & (STRETCH_SLOTS - 1)) {
		}
		if (stretch.Slots[at] == 0) {
			const DrawerStretch::Entry made = { record.Key, &record, 0, 0, 0, 0, at, ~0u };
			stretch.Entries.push_back(made);
			stretch.Slots[at] = (unsigned short)stretch.Entries.size();
		}
		record.Entry = stretch.Slots[at] - 1;
		DrawerStretch::Entry & entry = stretch.Entries[record.Entry];
		entry.Forward = std::min(entry.Forward, ((unsigned)(Objects - object) << 8) | (unsigned)index);		// (G320) the last object first
		++entry.Tasks;
		entry.Clusters += Clusters_Of(record.Renderer->Drawer.Corners);
	}
}

MeshDrawerClass::Group * MeshDrawerClass::Find_Group(unsigned long long key)
{
	for (unsigned at = Key_Slot(key, GROUP_SLOTS); GroupSlots[at] != 0; at = (at + 1) & (GROUP_SLOTS - 1)) {
		if (Groups[GroupSlots[at] - 1].Key == key) {
			return &Groups[GroupSlots[at] - 1];
		}
	}
	return NULL;
}

/// (G415) two rows of words, a part at a time
struct CopyWords
{
	enum { PART = 32768 };
	const unsigned * From[2];
	unsigned * To[2];
	size_t Words[2];
	static int Parts_Of(size_t words) { return (int)((words + PART - 1) / PART); }
};

static void Copy_Part(int part, void * context)
{
	const CopyWords & copy = *static_cast<const CopyWords *>(context);
	const int first = CopyWords::Parts_Of(copy.Words[0]);
	const int row = part < first ? 0 : 1;
	const size_t at = (size_t)(part - (row != 0 ? first : 0)) * CopyWords::PART;
	memcpy(copy.To[row] + at, copy.From[row] + at, std::min((size_t)CopyWords::PART, copy.Words[row] - at) * sizeof(unsigned));
}

void MeshDrawerClass::Lay_Out()
{
	Laid = false;
	const std::chrono::steady_clock::time_point begun = std::chrono::steady_clock::now();
	const unsigned stretches = (unsigned)Stretches(Objects);
	Groups.clear();
	GroupSlots.assign(GROUP_SLOTS, 0);
	PlaceTotal = TaskTotal = ClusterTotal = 0;
	const bool families = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_FAMILIES) == 0;
	for (unsigned index = 0; index < stretches; ++index) {
		DrawerStretch & stretch = StretchList[index];
		stretch.FirstPlace = PlaceTotal;
		PlaceTotal += stretch.Places;
		for (size_t number = 0; number < stretch.Entries.size(); ++number) {
			DrawerStretch::Entry & entry = stretch.Entries[number];
			unsigned at = Key_Slot(entry.Key, GROUP_SLOTS);
			for (; GroupSlots[at] != 0 && Groups[GroupSlots[at] - 1].Key != entry.Key; at = (at + 1) & (GROUP_SLOTS - 1)) {
			}
			if (GroupSlots[at] == 0) {
				if (Groups.size() >= GROUP_SLOTS / 2) {
					return;
				}
				Group made = { entry.Key, entry.First, 0, 0, 0, 0, 0, false, entry.Key };
				if (families && !Is_Fog(entry.Key) && !Is_Heat(entry.Key)) {		// (G453) list, level, family, look, class, number
					const unsigned long long low = entry.Key & ((1ULL << KEY_CATEGORY_SHIFT) - 1);
					const unsigned its_class = (unsigned)(low >> KEY_CLASS_SHIFT) & KEY_PART_MASK;
					const unsigned long long look = (low >> KEY_KINDS_SHIFT) & ((1u << (KEY_CLASS_SHIFT - KEY_KINDS_SHIFT)) - 1);
					made.Order = ((entry.Key >> KEY_CATEGORY_SHIFT) << 40) | ((unsigned long long)Families[its_class] << 28) | (look << 20)
						| ((unsigned long long)its_class << 8) | (low & KEY_NUMBER_MASK);
				} else if (families) {		// the passes over the others come last in their list, as they do by their class
					made.Order = ((entry.Key >> KEY_CATEGORY_SHIFT) << 40) | (0xfffULL << 28) | (entry.Key & ((1ULL << KEY_CATEGORY_SHIFT) - 1));
				}
				Groups.push_back(made);
				GroupSlots[at] = (unsigned)Groups.size();
			}
			Group & group = Groups[GroupSlots[at] - 1];
			group.Tasks += entry.Tasks;
			group.Clusters += entry.Clusters;
			// (G320) its container's turn, and then the later it came first the sooner; (G415) only what is see-through is asked for it
			if (entry.Key >> KEY_LATE_SHIFT == WALK_SEE_THROUGH * 2) {
				group.Place = std::max(group.Place, ((unsigned long long)entry.First->Renderer->Get_Texture_Category()->Get_Container()->FlushOrder << 32)
					| (0xffffffffu - entry.Forward));
			}
			entry.FirstTask = GroupSlots[at] - 1;		// for the round below
		}
	}

	const std::chrono::steady_clock::time_point together = std::chrono::steady_clock::now();
	// in the order of their keys, one after another
	GroupOrder.resize(Groups.size());
	for (unsigned index = 0; index < GroupOrder.size(); ++index) {
		GroupOrder[index] = index;
	}
	const std::vector<Group> & groups = Groups;
	std::sort(GroupOrder.begin(), GroupOrder.end(), [&groups](unsigned left, unsigned right) {
		const Group & one = groups[left];
		const Group & other = groups[right];
		if (one.Key >> KEY_LATE_SHIFT == WALK_SEE_THROUGH * 2 && other.Key >> KEY_LATE_SHIFT == WALK_SEE_THROUGH * 2 && one.Place != other.Place) {
			return one.Place < other.Place;			// (G320)
		}
		return one.Order < other.Order;
	});
	GroupNext.resize(Groups.size() * 2);
	unsigned list = 0;
	ListFirst[0] = 0;
	for (unsigned index = 0; index < GroupOrder.size(); ++index) {
		Group & group = Groups[GroupOrder[index]];
		while (list < (unsigned)(group.Key >> KEY_LATE_SHIFT)) {
			ListFirst[++list] = index;
		}
		group.FirstTask = GroupNext[GroupOrder[index] * 2] = TaskTotal;
		group.FirstCluster = GroupNext[GroupOrder[index] * 2 + 1] = ClusterTotal;
		TaskTotal += group.Tasks;
		ClusterTotal += group.Clusters;
	}
	while (list < LISTS) {
		ListFirst[++list] = (unsigned)GroupOrder.size();
	}
	if (PlaceTotal > Room.PlaceRoom || TaskTotal > Room.TaskRoom || ClusterTotal > Room.ClusterRoom || ClusterTotal > DX11DrawerClass::NUMBERS_MOST) {
		return;			// the next picture opens a bigger one
	}
	for (unsigned index = 0; index < stretches; ++index) {
		DrawerStretch & stretch = StretchList[index];
		for (size_t number = 0; number < stretch.Entries.size(); ++number) {
			DrawerStretch::Entry & entry = stretch.Entries[number];
			unsigned * const next = &GroupNext[entry.FirstTask * 2];
			entry.FirstTask = next[0];
			entry.FirstCluster = next[1];
			next[0] += entry.Tasks;
			next[1] += entry.Clusters;
		}
	}

	// the tasks and the clusters lie scattered over the kinds: here first, then in one go into the card's memory, which wants it so
	if (TaskWords.size() < TaskTotal * DX11DrawerClass::TASK_WORDS) {
		TaskWords.resize(TaskTotal * DX11DrawerClass::TASK_WORDS);
	}
	if (ClusterWords.size() < ClusterTotal * DX11DrawerClass::CLUSTER_WORDS) {
		ClusterWords.resize(ClusterTotal * DX11DrawerClass::CLUSTER_WORDS);
	}
	const std::chrono::steady_clock::time_point ordered = std::chrono::steady_clock::now();
	SortingRendererClass::Parallel_For((int)stretches, 1, Lay_Stretch, this);
	const std::chrono::steady_clock::time_point laid = std::chrono::steady_clock::now();
	if (TaskTotal != 0) {
		CopyWords copy;
		copy.From[0] = &TaskWords[0];
		copy.To[0] = Room.Tasks;
		copy.Words[0] = (size_t)TaskTotal * DX11DrawerClass::TASK_WORDS;
		copy.From[1] = &ClusterWords[0];
		copy.To[1] = Room.Clusters;
		copy.Words[1] = (size_t)ClusterTotal * DX11DrawerClass::CLUSTER_WORDS;
		const int parts = CopyWords::Parts_Of(copy.Words[0]) + CopyWords::Parts_Of(copy.Words[1]);
		if (parts <= 4) {
			for (int part = 0; part < parts; ++part) {
				Copy_Part(part, &copy);
			}
		} else {
			SortingRendererClass::Parallel_For(parts, 1, Copy_Part, &copy);		// (G415) 3 MB with a whole map in view
		}
	}
	if (!LightRows.empty()) {
		memcpy(Room.Lights, &LightRows[0], LightRows.size() * sizeof(float));
	}
	Laid = true;
	Counted.PlanMS[3] += std::chrono::duration<double, std::milli>(together - begun).count();
	Counted.PlanMS[4] += std::chrono::duration<double, std::milli>(ordered - together).count();
	Counted.PlanMS[5] += std::chrono::duration<double, std::milli>(laid - ordered).count();
	Counted.PlanMS[6] += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - laid).count();
}

/// (G368) where a record's mesh stands, or the first of its bones
static inline void Fetch_Place(const DrawerRecord & record)
{
	const char * const rows = record.World != NULL ? (const char *)record.World : (const char *)record.Skeleton;
	if (rows != NULL) {
		WW3D_FETCH_AHEAD(rows);
		WW3D_FETCH_AHEAD(rows + 47);
	}
}

void MeshDrawerClass::Lay_Stretch(int index, void * context)
{
	enum { LAY_AHEAD = 8 };
	MeshDrawerClass & drawer = *static_cast<MeshDrawerClass *>(context);
	DrawerStretch & stretch = drawer.StretchList[index];
	const int end = std::min((index + 1) * (int)OBJECTS_A_STRETCH, drawer.Objects);
	unsigned place = stretch.FirstPlace, next_place = place;
	const bool ahead = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_AHEAD) == 0;		// (G368) the next objects' places asked of memory meanwhile
	for (int object = index * OBJECTS_A_STRETCH; object < end; ++object) {
		const DrawerRecord * const records = drawer.Records_Of(object);
		const MeshClass * last = NULL;
		const unsigned count = drawer.RecordCounts[object];
		if (ahead && object + 4 < end) {
			const DrawerRecord * const next = drawer.Records_Of(object + 4);
			for (unsigned number = std::min((unsigned)drawer.RecordCounts[object + 4], (unsigned)LAY_AHEAD); number > 0; --number) {
				WW3D_FETCH_AHEAD(next + number - 1);
			}
		}
		if (ahead && object + 2 < end) {
			const DrawerRecord * const next = drawer.Records_Of(object + 2);
			for (unsigned number = std::min((unsigned)drawer.RecordCounts[object + 2], (unsigned)LAY_AHEAD); number > 0; --number) {
				Fetch_Place(next[number - 1]);
			}
		}
		// (G317) a texture category draws its last task first, and see-through pieces of one model tell in which order they come
		const bool backwards = count != 0 && (records[0].Key >> KEY_LIST_SHIFT) == WALK_SEE_THROUGH;
		for (unsigned number = 0; number < count; ++number) {
			const DrawerRecord & record = records[backwards ? count - 1 - number : number];
			if (ahead && !backwards && number + LAY_AHEAD < count) {
				Fetch_Place(records[number + LAY_AHEAD]);
			}
			if (record.Mesh != last) {
				last = record.Mesh;
				place = next_place;
				float * const rows = drawer.Room.Places + (size_t)place * DX11DrawerClass::PLACE_ROWS * 4;
				if (record.Skeleton == NULL) {
					Direct3D11_Drawer_Place_Rows(record.World, drawer.View, drawer.Projection, rows);
					++next_place;
				} else {		// (G311) all the pieces of a model bring the same bones
					const DrawerPiece & piece = record.Renderer->Drawer;
					for (unsigned bone = 0; bone < piece.Bones; ++bone) {
						if ((piece.BonesUsed >> bone) & 1) {
							Direct3D11_Drawer_Place_Rows((const float *)&record.Skeleton->Get_Transform((int)bone), drawer.View, drawer.Projection,
								rows + (size_t)bone * DX11DrawerClass::PLACE_ROWS * 4);
						}
					}
					next_place += piece.Bones;
				}
			}
			DrawerStretch::Entry & entry = stretch.Entries[record.Entry];
			const unsigned task = entry.FirstTask++;
			unsigned * const words = &drawer.TaskWords[(size_t)task * DX11DrawerClass::TASK_WORDS];
			words[0] = place;
			words[1] = record.Tables;
			words[2] = record.Slices;
			words[3] = 0;
			memcpy(words + 4, record.Look, sizeof(record.Look));
			words[7] = 0;
			const DrawerPiece & piece = record.Renderer->Drawer;
			for (unsigned from = 0; from < piece.Corners; from += DX11DrawerClass::CLUSTER_CORNERS) {
				unsigned * const cluster = &drawer.ClusterWords[(size_t)entry.FirstCluster++ * DX11DrawerClass::CLUSTER_WORDS];
				cluster[0] = piece.FirstCorner + from;
				cluster[1] = piece.BaseVertex;
				cluster[2] = task;
				cluster[3] = std::min(piece.Corners - from, (unsigned)DX11DrawerClass::CLUSTER_CORNERS) - 1;
			}
		}
	}
}

void MeshDrawerClass::Settle(bool taken)
{
	if (Opened) {
		Direct3D11_Drawer_Close();
		Opened = false;
	}
	if (taken && Begun) {
		Taken = true;
		++Counted.Pictures;
		Counted.Tasks += TaskTotal;
		Counted.Clusters += ClusterTotal;
		Counted.Places += PlaceTotal;
		Counted.Kinds += (unsigned)Groups.size();
		Counted.Lights += (unsigned)Lights.size();
		Counted.NotLaid += Laid ? 0 : 1;
	} else {
		Taken = false;
		Laid = false;
	}
	Begun = false;
}

bool MeshDrawerClass::Draw(unsigned list, const int * stencil)
{
	if (!Taken) {
		return false;
	}
	if (!Laid || memcmp(View, DX8Wrapper::Peek_View(), sizeof(View)) != 0
			|| memcmp(Projection, Direct3D11_Drawer_Projection(), sizeof(Projection)) != 0) {
		return Give_Back(list, stencil, true);
	}
	bool refused = false;
	unsigned long long stands = ~0ULL;		// what the wrapper is set up for
	unsigned long long stands_key = ~0ULL;		// (G453) by the key of the last drawn
	int stands_reference = -1;
	const bool families = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_FAMILIES) == 0;
	bool fogged = false;			// (G423) the pass's materials are installed
	int glowing = -1;					// (G454) and which one of the glow's
	const bool alone = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_NEIGHBOURS) != 0;
	unsigned past = 0;
	for (unsigned index = ListFirst[list]; index < ListFirst[list + 1]; index = past) {
		Group & group = Groups[GroupOrder[index]];
		const bool faded = ((group.Key >> KEY_FADED_SHIFT) & 1) != 0;
		const int reference = faded ? (int)(group.Key & KEY_NUMBER_MASK) : -1;
		/* (G375) The clusters lie in the order the groups are drawn in, so what comes next and needs nothing set anew is the same draw's:
			 the see-through pieces, one group a piece because the far ones come first, were a thousand draws with the whole map in view. */
		unsigned clusters = group.Clusters;
		for (past = index + 1; !alone && past < ListFirst[list + 1]; ++past) {
			const Group & next = Groups[GroupOrder[past]];
			if (Set_Up_Of(next.Key) != Set_Up_Of(group.Key) || next.FirstCluster != group.FirstCluster + clusters
					|| ((faded || stencil != NULL) && ((next.Key ^ group.Key) & KEY_NUMBER_MASK) != 0)) {
				break;
			}
			clusters += next.Clusters;
		}
		if (stencil != NULL) {
			DX8Wrapper::Set_DX8_Render_State(D3DRS_STENCILREF, stencil[group.Key & KEY_NUMBER_MASK]);
		}
		if (Set_Up_Of(group.Key) == stands && reference == stands_reference
				&& DX8Wrapper::Draw_Pulled_Again(group.FirstCluster, clusters)) {
			++Counted.Draws;
			continue;
		}
		if (families && stands != ~0ULL && reference == stands_reference && Alike(group.Key, stands_key)) {		// (G453)
			const ClassKey & like = Classes[(unsigned)(group.Key >> KEY_CLASS_SHIFT) & KEY_PART_MASK];
			if (DX8Wrapper::Draw_Pulled_Like(group.FirstCluster, clusters, like.Shelves, like.Stages)) {
				stands = Set_Up_Of(group.Key);
				stands_key = group.Key;
				++Counted.Draws;
				++Counted.Alike;
				continue;
			}
		}
		if (Is_Fog(group.Key)) {
			if (fogged) {
				FogPass->UnInstall_Materials();
			}
			fogged = true;
			if (Draw_Fog(group, clusters)) {
				stands = Set_Up_Of(group.Key);
				stands_key = group.Key;
				stands_reference = reference;
				++Counted.Draws;
				continue;
			}
			stands = ~0ULL;
			for (unsigned one = index; one < past; ++one) {
				Groups[GroupOrder[one]].Refused = true;
			}
			refused = true;
			continue;
		}
		if (Is_Heat(group.Key)) {		// (G454)
			const int pass = (((unsigned)(group.Key >> KEY_CLASS_SHIFT) & KEY_PART_MASK) - HEAT_FIRST) / FOG_KINDS;
			if (glowing >= 0 && glowing != pass) {
				HeatPasses[glowing]->UnInstall_Materials();
			}
			glowing = pass;
			if (Draw_Heat(group, clusters)) {
				stands = Set_Up_Of(group.Key);
				stands_key = group.Key;
				stands_reference = reference;
				++Counted.Draws;
				++Counted.Glows;
				continue;
			}
			stands = ~0ULL;
			for (unsigned one = index; one < past; ++one) {
				Groups[GroupOrder[one]].Refused = true;
			}
			refused = true;
			continue;
		}
		const ClassKey & kind = Classes[(unsigned)(group.Key >> KEY_CLASS_SHIFT) & KEY_PART_MASK];
		if (group.First->Renderer->Get_Texture_Category()->Draw_Pulled(const_cast<LightEnvironmentClass *>(Lights[group.First->Tables >> 16]),
				((group.Key >> KEY_SCROLLED_SHIFT) & 1) != 0, reference, group.FirstCluster, clusters, kind.Shelves, kind.Stages)) {
			stands = Set_Up_Of(group.Key);
			stands_key = group.Key;
			stands_reference = reference;
			++Counted.Draws;
			continue;
		}
		stands = ~0ULL;
		for (unsigned one = index; one < past; ++one) {
			Groups[GroupOrder[one]].Refused = true;
		}
		refused = true;
	}
	if (fogged) {
		FogPass->UnInstall_Materials();
	}
	if (glowing >= 0) {
		HeatPasses[glowing]->UnInstall_Materials();
	}
	return refused && Give_Back(list, stencil, false);
}

/// (G454) the glow over the pieces of one format whose lights are of the same kinds
bool MeshDrawerClass::Draw_Heat(const Group & group, unsigned clusters)
{
	const unsigned none[2] = { 0, 0 };
	DX8FVFCategoryContainer * const container = group.First->Renderer->Get_Texture_Category()->Get_Container();
	DX8Wrapper::Set_Vertex_Buffer(container->Is_Rigid() ? static_cast<DX8RigidFVFCategoryContainer *>(container)->Peek_Vertex_Buffer() : Peek_Skin_Format());
	DX8Wrapper::Set_Index_Buffer(container->Peek_Index_Buffer(), 0);
	HeatPasses[(((unsigned)(group.Key >> KEY_CLASS_SHIFT) & KEY_PART_MASK) - HEAT_FIRST) / FOG_KINDS]->Install_Materials();
	DX8Wrapper::Set_Light_Environment(const_cast<LightEnvironmentClass *>(Lights[group.First->Tables >> 16]));
	return DX8Wrapper::Draw_Pulled(group.FirstCluster, clusters, none, 0, false);
}

int MeshDrawerClass::Heat(float share)
{
	if (!Begun || HeatPasses[0] == NULL || !(share > 0.0f)) {
		return -1;
	}
	const int step = std::min((int)(share * HEAT_STEPS + 0.5f), (int)HEAT_STEPS);
	if (HeatNumbers[step] < 0) {
		HeatAsked[step] = 1;			// more than one helper at once may write the same
		HeatWanted = true;
	}
	return HeatNumbers[step];
}

/// the main thread's: the rows of the table that were asked for
void MeshDrawerClass::Get_Heat_Ready()
{
	if (!HeatWanted || HeatPasses[0] == NULL || HeatPasses[0]->Peek_Material() == NULL) {
		return;
	}
	HeatWanted = false;
	VertexMaterialClass::Applied applied;
	HeatPasses[0]->Peek_Material()->Get_Applied(applied);
	const int emissive = offsetof(D3DMATERIAL9, Emissive) / sizeof(float);
	float own[3];
	memcpy(own, applied.Values + emissive, sizeof(own));
	for (int step = 0; step <= HEAT_STEPS; ++step) {
		if (HeatAsked[step] == 0) {
			continue;
		}
		HeatAsked[step] = 0;
		for (int colour = 0; colour < 3; ++colour) {
			applied.Values[emissive + colour] = own[colour] * ((float)step / (float)HEAT_STEPS);
		}
		HeatNumbers[step] = Direct3D11_Drawer_Material(applied.Values);
	}
}

/// (G423) the fog's pass over the pieces of one format, where they are seen
bool MeshDrawerClass::Draw_Fog(const Group & group, unsigned clusters)
{
	const unsigned none[2] = { 0, 0 };
	DX8FVFCategoryContainer * const container = group.First->Renderer->Get_Texture_Category()->Get_Container();
	DX8Wrapper::Set_Vertex_Buffer(container->Is_Rigid() ? static_cast<DX8RigidFVFCategoryContainer *>(container)->Peek_Vertex_Buffer() : Peek_Skin_Format());
	DX8Wrapper::Set_Index_Buffer(container->Peek_Index_Buffer(), 0);
	FogPass->Install_Materials();
	return DX8Wrapper::Draw_Pulled(group.FirstCluster, clusters, none, 0, false);
}

/// (G423) the number of the fog's kind for a vertex format, 0 when there are too many of them
unsigned MeshDrawerClass::Find_Fog(unsigned format)
{
	unsigned index = 0;
	while (index < FogFormats.size() && FogFormats[index] != format) {
		++index;
	}
	if (index == FogFormats.size()) {
		if (index >= FOG_KINDS) {
			return 0;
		}
		FogFormats.push_back(format);
	}
	return FOG_FIRST + index;
}

/// true: there was something
bool MeshDrawerClass::Give_Back(unsigned list, const int * stencil, bool all)
{
	bool given = false;
	const MeshClass * bent = NULL;		// (G311) a skin handed to its container already
	const MeshClass * darkened = NULL;		// (G423) and a mesh with the fog's pass
	const MeshClass * glowing = NULL;			// (G454) and one with the glow's
	for (int index = 0; index < Objects; ++index) {
		const int object = list >> 1 == WALK_SEE_THROUGH ? Objects - 1 - index : index;		// (G320) they lie here the last one first
		const DrawerRecord * const records = Records_Of(object);
		for (unsigned number = 0; number < RecordCounts[object]; ++number) {
			const DrawerRecord & record = records[number];
			if ((unsigned)(record.Key >> KEY_LIST_SHIFT) != list >> 1) {
				continue;		// an object is of one list of the walk's, (G428) but for its meshes with a level
			}
			if ((unsigned)(record.Key >> KEY_LATE_SHIFT) != list) {
				continue;
			}
			given = true;
			if (!all) {
				const Group * const group = Find_Group(record.Key);
				if (group == NULL || !group->Refused) {
					continue;
				}
			}
			if (stencil != NULL) {
				TheDX8MeshRenderer.Set_Flush_Number(stencil[record.Key & KEY_NUMBER_MASK]);
			}
			if (list >> 1 >= WALK_SEE_THROUGH || records != Room_Of(object)) {		// (G317) nothing was written to it: now it is its turn; (G415) nor when it was taken as it was
				record.Mesh->Stand_For_Tasks(const_cast<LightEnvironmentClass *>(Lights[record.Tables >> 16]),
					((record.Key >> KEY_FADED_SHIFT) & 1) != 0 ? record.Look[0] : 1.0f);
			}
			DX8TextureCategoryClass * const category = record.Renderer->Get_Texture_Category();
			if (Is_Heat(record.Key)) {		// (G454)
				if (record.Mesh != glowing) {
					glowing = record.Mesh;
					record.Mesh->Set_Material_Pass_Emissive(record.Look[1]);
					category->Get_Container()->Add_Visible_Material_Pass(const_cast<MaterialPassClass *>(
						HeatPasses[(((unsigned)(record.Key >> KEY_CLASS_SHIFT) & KEY_PART_MASK) - HEAT_FIRST) / FOG_KINDS]), record.Mesh);
				}
			} else if (!Is_Fog(record.Key)) {
				category->Add_Render_Task(record.Renderer, record.Mesh);
			} else if (record.Mesh != darkened) {
				darkened = record.Mesh;
				category->Get_Container()->Add_Visible_Material_Pass(const_cast<MaterialPassClass *>(FogPass), record.Mesh);
			}
			if (record.Skeleton != NULL && record.Mesh != bent) {
				bent = record.Mesh;
				static_cast<DX8SkinFVFCategoryContainer *>(category->Get_Container())->Add_Visible_Skin(record.Mesh);
			}
			++Counted.GivenBack;
		}
	}
	return given;
}

/// below 0: there are too many already
int MeshDrawerClass::Find_Class(const ClassKey & key)
{
	for (unsigned index = 0; index < Classes.size(); ++index) {
		if (memcmp(&Classes[index], &key, sizeof(key)) == 0) {
			return (int)index;
		}
	}
	if (Classes.size() >= HEAT_FIRST) {
		return -1;
	}
	unsigned family = 0;		// (G453)
	for (; family < Classes.size(); ++family) {
		ClassKey other = Classes[family];
		memcpy(other.Shelves, key.Shelves, sizeof(other.Shelves));
		if (memcmp(&other, &key, sizeof(key)) == 0) {
			break;
		}
	}
	Families.push_back(family);
	Classes.push_back(key);
	return (int)Classes.size() - 1;
}

/// (G453) both are set up the same but for their shelves
bool MeshDrawerClass::Alike(unsigned long long key, unsigned long long other) const
{
	if (Is_Fog(key) || Is_Fog(other) || Is_Heat(key) || Is_Heat(other) || (((key ^ other) >> KEY_KINDS_SHIFT) & ((1u << (KEY_CLASS_SHIFT - KEY_KINDS_SHIFT)) - 1)) != 0) {
		return false;
	}
	return Families[(unsigned)(key >> KEY_CLASS_SHIFT) & KEY_PART_MASK] == Families[(unsigned)(other >> KEY_CLASS_SHIFT) & KEY_PART_MASK];
}

/// a texture category's half: its textures onto the shelves, its material into the table, its kind
bool MeshDrawerClass::Get_Category_Ready(DX8TextureCategoryClass * category)
{
	DrawerCategory & kind = category->Drawer;
	kind.Turn = Turn;
	kind.State = DrawerCategory::NEVER;
	kind.Bar = BAR_NONE;
	const ShaderClass shader = category->Get_Shader();
	const VertexMaterialClass * const material = category->Peek_Material();
	DX8FVFCategoryContainer * const container = category->Get_Container();
	const unsigned format = container->Is_Rigid() ? container->Get_FVF() : dynamic_fvf_type;
	kind.Late = shader.Get_Src_Blend_Func() != ShaderClass::SRCBLEND_ONE || shader.Get_Dst_Blend_Func() != ShaderClass::DSTBLEND_ZERO
		|| shader.Get_Depth_Mask() != ShaderClass::DEPTH_WRITE_ENABLE ? 1 : 0;
	kind.Tested = shader.Get_Alpha_Test() == ShaderClass::ALPHATEST_ENABLE;
	kind.Bar = material == NULL || category->Get_Pass() > 1 || (category->Get_Pass() == 1 && kind.Late == 0) ? BAR_LATER_PASS : container->Is_Sorting() ? BAR_SORTED		// (G413)
		: !DX11DrawerClass::Takes_Format(format) ? BAR_FORMAT : BAR_NONE;
	if (kind.Bar != BAR_NONE) {
		return false;
	}
	ClassKey key;
	memset(&key, 0, sizeof(key));
	key.Shader = shader.Get_Bits();
	key.Format = format;
	unsigned slices = 0;
	const unsigned long long views = Direct3D11_Kept_View_Stamp();
	for (int stage = 0; stage < MeshMatDescClass::MAX_TEX_STAGES; ++stage) {
		TextureClass * const texture = category->Peek_Texture(stage);
		if (texture == NULL) {
			continue;
		}
		if (stage >= 2) {
			kind.Bar = BAR_STAGES;
			return false;
		}
		if (!texture->Is_Initialized()) {
			kind.State = DrawerCategory::UNKNOWN;			// it is still loading: another time
			return false;
		}
		ID3D11ShaderResourceView * const view = texture->Peek_Kept_View(views);
		if (view == NULL) {
			kind.Bar = BAR_NO_VIEW;
			return false;
		}
		TextureBaseClass::ShelfPlace & shelf = texture->Shelf;
		if (shelf.Turn != Turn || shelf.Place < 0 || shelf.Written != texture->Get_Kept_Written()) {
			shelf.Place = Direct3D11_Drawer_Shelve(view, shelf.Turn == Turn ? shelf.Place : -1);
			shelf.Turn = Turn;
			shelf.Written = texture->Get_Kept_Written();
		}
		if (shelf.Place < 0) {
			kind.Bar = BAR_NO_SHELF;
			return false;
		}
		kind.Shown[stage] = texture->Peek_Shown();
		const TextureFilterClass & filter = texture->Get_Filter();
		key.Stages |= 1u << stage;
		key.Shelves[stage] = (unsigned)shelf.Place >> DX11DrawerClass::SLICE_BITS;
		slices |= ((unsigned)shelf.Place & (DX11DrawerClass::SLICES_MOST - 1)) << (stage * 16);
		key.Sampling[stage] = (unsigned)filter.Get_Min_Filter() | ((unsigned)filter.Get_Mag_Filter() << 4)
			| ((unsigned)filter.Get_Mip_Mapping() << 8) | ((unsigned)filter.Get_U_Addr_Mode() << 12) | ((unsigned)filter.Get_V_Addr_Mode() << 16);
	}
	VertexMaterialClass::Applied applied;
	const unsigned long long hash = material->Get_Applied_Hash();
	material->Get_Applied(applied);
	memcpy(key.Sources, applied.Sources, sizeof(key.Sources));
	for (int stage = 0; stage < MeshBuilderClass::MAX_STAGES; ++stage) {
		if (stage >= 2) {
			if (applied.Mappers[stage] != NULL) {
				kind.Bar = BAR_MAPPER;
				return false;
			}
			continue;
		}
		key.UV[stage] = applied.UV[stage];
		key.Mappers[stage] = applied.Mappers[stage];
	}
	const int number = Direct3D11_Drawer_Material(applied.Values);
	const int its_class = Find_Class(key);
	if (number < 0 || its_class < 0) {
		kind.Bar = BAR_TABLE;
		return false;
	}
	TextureMapperClass * const mapper = const_cast<VertexMaterialClass *>(material)->Peek_Mapper();
	kind.Scrolls = mapper != NULL && mapper->Mapper_ID() == TextureMapperClass::MAPPER_ID_LINEAR_OFFSET
		? static_cast<const LinearOffsetTextureMapperClass *>(mapper) : NULL;
	kind.Opacity = material->Get_Opacity();
	kind.MaterialHash = hash;
	kind.Material = (unsigned)number;
	kind.Slices = slices;
	kind.Class = (unsigned)its_class;
	const unsigned over = Find_Fog(format);
	kind.Formed = over != 0 ? (int)(over - FOG_FIRST) : -1;		// (G454)
	kind.Fog = 0;
	if (shader.Get_Depth_Mask() == ShaderClass::DEPTH_WRITE_ENABLE) {		// (G423)
		kind.Fog = over;
		if (kind.Fog == 0) {
			kind.Bar = BAR_TABLE;
			return false;
		}
	}
	if (kind.Serial == 0) {
		kind.Serial = ++Serials;
	}
	kind.Stamp = Stamp;
	kind.State = DrawerCategory::READY;
	return true;
}

/// a polygon renderer's: its triangles into the store
bool MeshDrawerClass::Get_Piece_Ready(DX8PolygonRendererClass * renderer)
{
	DrawerPiece & piece = renderer->Drawer;
	piece.Turn = Turn;
	piece.State = DrawerPiece::NEVER;
	DX8FVFCategoryContainer * const container = renderer->Get_Texture_Category()->Get_Container();
	if (!container->Is_Rigid()) {
		return Get_Skin_Piece_Ready(renderer);
	}
	VertexBufferClass * const vertices = static_cast<DX8RigidFVFCategoryContainer *>(container)->Peek_Vertex_Buffer();
	IndexBufferClass * const indices = container->Peek_Index_Buffer();
	if (vertices == NULL || indices == NULL || vertices->Type() != BUFFER_TYPE_DX8 || indices->Type() != BUFFER_TYPE_DX8) {
		return false;
	}
	const DX11BufferTwinClass * const vertex_twin = static_cast<DX8VertexBufferClass *>(vertices)->Get_DX11_Twin();
	const DX11BufferTwinClass * const index_twin = static_cast<DX8IndexBufferClass *>(indices)->Get_DX11_Twin();
	if (vertex_twin == NULL || index_twin == NULL || vertex_twin->Mirror() == NULL || index_twin->Mirror() == NULL
			|| (renderer->Get_Index_Offset() + renderer->Get_Index_Count()) * sizeof(unsigned short) > index_twin->Byte_Count()) {
		return false;
	}
	const unsigned stride = vertices->FVF_Info().Get_FVF_Size();
	if (!Direct3D11_Drawer_Store(container->Get_FVF(), stride, vertex_twin->Mirror(), vertex_twin->Byte_Count() / stride,
			reinterpret_cast<const unsigned short *>(index_twin->Mirror()) + renderer->Get_Index_Offset(), renderer->Get_Index_Count(),
			renderer->Is_Strip(), NULL, piece.FirstCorner, piece.Corners, piece.BaseVertex)) {
		return false;
	}
	piece.Bones = 0;
	piece.State = DrawerPiece::READY;
	return true;
}

/** (G311) a skin's: the model's own vertices as DX8SkinFVFCategoryContainer's fill writes them (Fill_Skin), but without a pose, and each
	* one's bone.  Its indices count from the model's first vertex: the container puts every skin at none. */
bool MeshDrawerClass::Get_Skin_Piece_Ready(DX8PolygonRendererClass * renderer)
{
	const unsigned bones_most = 64;		// the pieces' mask
	DrawerPiece & piece = renderer->Drawer;
	MeshModelClass * const model = renderer->Get_Mesh_Model_Class();
	IndexBufferClass * const indices = renderer->Get_Texture_Category()->Get_Container()->Peek_Index_Buffer();
	if (model == NULL || model->Get_Flag(MeshGeometryClass::SKIN) == 0 || indices == NULL || indices->Type() != BUFFER_TYPE_DX8) {
		return false;
	}
	const DX11BufferTwinClass * const index_twin = static_cast<DX8IndexBufferClass *>(indices)->Get_DX11_Twin();
	const unsigned short * const bones = model->Get_Vertex_Bone_Links();
	const Vector3 * const places = model->Get_Vertex_Array();
	const Vector3 * const normals = model->Get_Vertex_Normal_Array();
	const int count = model->Get_Vertex_Count();
	if (index_twin == NULL || index_twin->Mirror() == NULL || bones == NULL || places == NULL || normals == NULL || count <= 0
			|| (renderer->Get_Index_Offset() + renderer->Get_Index_Count()) * sizeof(unsigned short) > index_twin->Byte_Count()) {
		return false;
	}
	const Vector2 * const first = model->Get_UV_Array_By_Index(0);
	const Vector2 * const second = model->Get_UV_Array_By_Index(1);
	const unsigned * const colours = model->Get_Color_Array(0, false);
	std::vector<VertexFormatXYZNDUV2> vertices(count);
	unsigned long long used = 0;
	unsigned most = 0;
	for (int index = 0; index < count; ++index) {
		if (bones[index] >= bones_most) {
			return false;
		}
		used |= 1ULL << bones[index];
		most = std::max(most, bones[index] + 1u);
		VertexFormatXYZNDUV2 & vertex = vertices[index];
		vertex.x = places[index].X;
		vertex.y = places[index].Y;
		vertex.z = places[index].Z;
		vertex.nx = normals[index].X;
		vertex.ny = normals[index].Y;
		vertex.nz = normals[index].Z;
		vertex.diffuse = colours != NULL ? colours[index] : 0;
		vertex.u1 = first != NULL ? first[index].X : 0.0f;
		vertex.v1 = first != NULL ? first[index].Y : 0.0f;
		vertex.u2 = second != NULL ? second[index].X : 0.0f;
		vertex.v2 = second != NULL ? second[index].Y : 0.0f;
	}
	if (!Direct3D11_Drawer_Store(dynamic_fvf_type, sizeof(VertexFormatXYZNDUV2), (const unsigned char *)&vertices[0], (unsigned)count,
			reinterpret_cast<const unsigned short *>(index_twin->Mirror()) + renderer->Get_Index_Offset(), renderer->Get_Index_Count(),
			renderer->Is_Strip(), bones, piece.FirstCorner, piece.Corners, piece.BaseVertex)) {
		return false;
	}
	piece.Bones = most;
	piece.BonesUsed = used;
	piece.State = DrawerPiece::READY;
	return true;
}

void MeshDrawerClass::Get_Ready()
{
	if (!Taken) {
		return;
	}
	Taken = false;
	Get_Heat_Ready();		// (G454)
	const std::chrono::steady_clock::time_point begun = std::chrono::steady_clock::now();
	const double budget_ms = 0.4;			// a picture: what comes new is few pieces, but at the start or after a jump it is all of them
	unsigned done = 0;
	double spent = 0.0;
	const unsigned stretches = std::min((unsigned)Stretches(Objects), (unsigned)StretchList.size());
	for (unsigned index = 0; index < stretches; ++index) {
		DrawerStretch & stretch = StretchList[index];
		for (size_t used = 0; used < stretch.Used.size(); ++used) {
			for (int stage = 0; stage < 2; ++stage) {
				TextureClass * const texture = stretch.Used[used]->Peek_Texture(stage);
				if (texture != NULL) {
					texture->Peek_D3D_Base_Texture();		// it is in use, though nothing binds it: or it would be let go of
				}
			}
		}
		stretch.Used.clear();
		Counted.Asked += (unsigned)stretch.Asked.size();
		for (unsigned why = 0; why < 8; ++why) {
			Counted.Why[why] += stretch.Why[why];
		}
		for (unsigned bar = 0; bar < 12; ++bar) {
			Counted.Never[bar] += stretch.Never[bar];
			Counted.Kept[bar] += stretch.Kept[bar];
		}
		for (unsigned what = 0; what < 3; ++what) {		// (G415)
			Counted.Again[what] += stretch.Again[what];
			stretch.Again[what] = 0;
		}
		for (size_t asked = 0; asked < stretch.Asked.size() && spent < budget_ms; ++asked) {
			DX8PolygonRendererClass * const renderer = stretch.Asked[asked];
			DX8TextureCategoryClass * const category = renderer->Get_Texture_Category();
			DrawerCategory & kind = category->Drawer;
			bool worked = false;
			// asked for again by another mesh of it, and got ready since
			bool ready = kind.Turn == Turn && kind.State != DrawerCategory::UNKNOWN && kind.Stamp == Stamp;
			if (ready && kind.State == DrawerCategory::READY) {
				ready = category->Peek_Material()->Is_Applied_As(kind.MaterialHash);
				for (int stage = 0; stage < 2 && ready; ++stage) {
					const TextureClass * const texture = category->Peek_Texture(stage);
					ready = texture == NULL || texture->Is_Showing(kind.Shown[stage]);
				}
			}
			if (!ready) {
				Get_Category_Ready(category);
				worked = true;
			}
			if (kind.State == DrawerCategory::READY && (renderer->Drawer.Turn != Turn || renderer->Drawer.State == DrawerPiece::UNKNOWN)) {
				Get_Piece_Ready(renderer);
				worked = true;
			}
			if (worked && (++done & 3) == 0) {
				spent = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count();
			}
		}
		stretch.Asked.clear();
	}
	Counted.Readied += done;
	if (done != 0) {
		Counted.ReadyMS += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begun).count();
	}
}

bool MeshDrawerClass::Ready_Ahead(DX8PolygonRendererClass * renderer)
{
	DX8TextureCategoryClass * const category = renderer->Get_Texture_Category();
	if (category == NULL || Direct3D11_Drawer() == NULL) {
		return false;
	}
	const DrawerCategory & kind = category->Drawer;
	bool worked = false;
	if (kind.Turn != Turn || kind.State == DrawerCategory::UNKNOWN) {
		Get_Category_Ready(category);
		worked = true;
	}
	if (kind.State == DrawerCategory::READY && (renderer->Drawer.Turn != Turn || renderer->Drawer.State == DrawerPiece::UNKNOWN)) {
		Get_Piece_Ready(renderer);
		worked = true;
	}
	return worked;
}

void MeshDrawerClass::Describe(char * text, unsigned size) const
{
	const double pictures = std::max(Counted.Pictures, 1u);
	const int at = snprintf(text, size, "%u pictures, each %.0f pieces of %.0f models in %.0f clusters, %.1f groups in %.1f draws (%.1f of them with other shelves alone), %.1f lights, %.1f handed back, "
		"%.1f asked for, %u got ready in %.1f ms, %u without room; %u kinds; %.1f pieces for the sorting pool, %.1f draws of a glow; ", Counted.Pictures, Counted.Tasks / pictures, Counted.Places / pictures,
		Counted.Clusters / pictures, Counted.Kinds / pictures, Counted.Draws / pictures, Counted.Alike / pictures, Counted.Lights / pictures, Counted.GivenBack / pictures,
		Counted.Asked / pictures, Counted.Readied, Counted.ReadyMS, Counted.NotLaid, (unsigned)Classes.size(), Counted.Sorted / pictures, Counted.Glows / pictures);
	int more = at > 0 && (unsigned)at < size ? snprintf(text + at, size - at, "not taken: %.1f never, %.1f not ready, %.1f since a texture was written, %.1f changed "
		"materials, %.1f textures not there, %.1f others; the plan: lighting %.3f ms, carried on %.3f, meshes %.3f, put together %.3f, in order %.3f, "
		"laid down %.3f, copied %.3f; ", Counted.Why[0] / pictures, Counted.Why[1] / pictures, Counted.Why[2] / pictures, Counted.Why[3] / pictures,
		Counted.Why[4] / pictures, Counted.Why[5] / pictures, Counted.PlanMS[0] / pictures, Counted.PlanMS[1] / pictures, Counted.PlanMS[2] / pictures,
		Counted.PlanMS[3] / pictures, Counted.PlanMS[4] / pictures, Counted.PlanMS[5] / pictures, Counted.PlanMS[6] / pictures) : 0;
	if (more > 0 && (unsigned)(at + more) < size) {
		const int bars = snprintf(text + at + more, size - at - more, "never: %.1f blended, %.1f without depth, %.1f later passes, %.1f sorted, %.1f format, "
			"%.1f stages, %.1f no view, %.1f no shelf, %.1f mapper, %.1f table, %.1f pieces; meshes kept: %.1f full, %.1f effects, %.1f faded, %.1f sorted, "
			"%.1f glowing, %.1f facing, %.1f passes, %.1f waiting, %.1f unposed, %.1f fading by colour; ", Counted.Never[1] / pictures, Counted.Never[2] / pictures, Counted.Never[3] / pictures,
			Counted.Never[4] / pictures, Counted.Never[5] / pictures, Counted.Never[6] / pictures, Counted.Never[7] / pictures, Counted.Never[8] / pictures,
			Counted.Never[9] / pictures, Counted.Never[10] / pictures, Counted.Never[11] / pictures, Counted.Kept[1] / pictures, Counted.Kept[2] / pictures,
			Counted.Kept[3] / pictures, Counted.Kept[4] / pictures, Counted.Kept[8] / pictures, Counted.Kept[9] / pictures, Counted.Kept[5] / pictures,
			Counted.Kept[6] / pictures, Counted.Kept[7] / pictures, Counted.Kept[10] / pictures);
		more += bars > 0 ? bars : 0;
	}
	if (more > 0 && (unsigned)(at + more) < size) {		// (G415)
		const int again = snprintf(text + at + more, size - at - more, "models as they were: %.1f, kept anew %.1f, other than kept %u in all; ", Counted.Again[0] / pictures,
			Counted.Again[1] / pictures, Counted.Again[2]);
		more += again > 0 ? again : 0;
	}
	if (more > 0 && (unsigned)(at + more) < size && Direct3D11_Drawer() != NULL) {
		Direct3D11_Drawer()->Describe(text + at + more, size - at - more);
	}
}
