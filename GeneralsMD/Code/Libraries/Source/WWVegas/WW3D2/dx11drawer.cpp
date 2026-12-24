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

#include "dx11drawer.h"
#include "dx11resource.h"
#include "dx11runtime.h"

#include <d3d11.h>
#include <d3d9types.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

static const unsigned FIRST_SLICES = 16;
static const unsigned FIRST_VERTICES = 65536;
static const unsigned FIRST_INDICES = 262144;

/// a vertex as the program takes it (ffvertex.cpp): three rows of four words
struct DrawerVertex
{
	float Position[3];
	unsigned Bone;						///< added to its task's place
	float Normal[3];
	unsigned Diffuse;					///< a D3DCOLOR
	float Coordinates[4];			///< two sets
};
static_assert(sizeof(DrawerVertex) == 48, "three rows");

template <class T> static void let_go(T *& object)
{
	if (object != NULL) {
		object->Release();
		object = NULL;
	}
}

DX11DrawerClass::DX11DrawerClass() : Turn(1), Pictures(0), WritesOn(-1), TextureBytes(0), Opened(false), NumberStream(NULL), StoredPieces(0), AskedPieces(0)
{
	struct { Stream * Of; unsigned Stride; unsigned ViewFormat; unsigned ViewStride; } const kinds[] = {
		{ &Vertices, sizeof(DrawerVertex), DXGI_FORMAT_R32G32B32A32_UINT, 16 },
		{ &Indices, sizeof(unsigned short), DXGI_FORMAT_R16_UINT, 2 },
		{ &Materials, MATERIAL_ROWS * 16, DXGI_FORMAT_R32G32B32A32_FLOAT, 16 },
		{ &Places, PLACE_ROWS * 16, DXGI_FORMAT_R32G32B32A32_FLOAT, 16 },
		{ &Clusters, CLUSTER_WORDS * 4, DXGI_FORMAT_R32G32B32A32_UINT, 16 },
		{ &Tasks, TASK_WORDS * 4, DXGI_FORMAT_R32G32B32A32_UINT, 16 },
		{ &Lights, LIGHT_ROWS * 16, DXGI_FORMAT_R32G32B32A32_FLOAT, 16 },
		{ &PoolPlaces, sizeof(unsigned), DXGI_FORMAT_R32_UINT, 4 },		// (G336)
		{ &PoolRows, 16, DXGI_FORMAT_R32G32B32A32_UINT, 16 },
		{ &BegunCorners, 1, DXGI_FORMAT_UNKNOWN, 0 },		// (G412) the caller's bytes each
		{ &BegunNumbers, sizeof(unsigned), DXGI_FORMAT_R32_UINT, 4 },
		{ &BegunRows, 16, DXGI_FORMAT_R32G32B32A32_UINT, 16 },
		{ &BegunIndices, sizeof(unsigned), DXGI_FORMAT_UNKNOWN, 0 },
	};
	for (unsigned kind = 0; kind < sizeof(kinds) / sizeof(kinds[0]); ++kind) {
		memset(kinds[kind].Of, 0, sizeof(Stream));
		kinds[kind].Of->Stride = kinds[kind].Stride;
		kinds[kind].Of->ViewFormat = kinds[kind].ViewFormat;
		kinds[kind].Of->ViewStride = kinds[kind].ViewStride;
	}
}

DX11DrawerClass::~DX11DrawerClass()
{
	Release();
}

void DX11DrawerClass::Drop(Stream & stream)
{
	let_go(stream.View);
	let_go(stream.Buffer);
	for (unsigned rest = 0; rest < Stream::RESTS_MOST; ++rest) {		// (G424)
		let_go(stream.Rests[rest].View);
		let_go(stream.Rests[rest].Buffer);
	}
	stream.FirstRest = stream.RestCount = stream.Most = 0;
	stream.Used = stream.Capacity = 0;
	stream.Mapped = NULL;
}

void DX11DrawerClass::Release()
{
	for (size_t index = 0; index < Shelves.size(); ++index) {
		let_go(Shelves[index].View);
		let_go(Shelves[index].Texture);
	}
	Shelves.clear();
	TextureBytes = 0;
	Drop(Vertices);
	Drop(Indices);
	Drop(Materials);
	Drop(Places);
	Drop(Clusters);
	Drop(Tasks);
	Drop(Lights);
	Drop(PoolPlaces);
	Drop(PoolRows);
	Drop(BegunCorners);
	Drop(BegunNumbers);
	Drop(BegunRows);
	Drop(BegunIndices);
	Opened = false;
	WritesOn = -1;
	let_go(NumberStream);
	StoredPieces = AskedPieces = 0;
	KnownPieces.clear();
	KnownMaterials.clear();
	if (++Turn == 0) {
		Turn = 1;
	}
}

/// a bigger array for the shelf, with what the old one held in it
bool DX11DrawerClass::Make_Shelf(ID3D11Device * device, ID3D11DeviceContext * context, Shelf & shelf, unsigned capacity)
{
	D3D11_TEXTURE2D_DESC description;
	memset(&description, 0, sizeof(description));
	description.Width = shelf.Width;
	description.Height = shelf.Height;
	description.MipLevels = shelf.Levels;
	description.ArraySize = capacity;
	description.Format = static_cast<DXGI_FORMAT>(shelf.Format);
	description.SampleDesc.Count = 1;
	description.Usage = D3D11_USAGE_DEFAULT;
	description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	D3D11_SHADER_RESOURCE_VIEW_DESC reading;
	memset(&reading, 0, sizeof(reading));
	reading.Format = static_cast<DXGI_FORMAT>(shelf.ViewFormat);
	reading.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
	reading.Texture2DArray.MipLevels = shelf.Levels;
	reading.Texture2DArray.ArraySize = capacity;
	ID3D11Texture2D * texture = NULL;
	ID3D11ShaderResourceView * view = NULL;
	if (FAILED(device->CreateTexture2D(&description, NULL, &texture)) || FAILED(device->CreateShaderResourceView(texture, &reading, &view))) {
		let_go(view);
		let_go(texture);
		return false;
	}
	for (unsigned slice = 0; slice < shelf.Used; ++slice) {
		for (unsigned level = 0; level < shelf.Levels; ++level) {
			const UINT at = D3D11CalcSubresource(level, slice, shelf.Levels);
			context->CopySubresourceRegion(texture, at, 0, 0, 0, shelf.Texture, at, NULL);
		}
	}
	let_go(shelf.View);
	let_go(shelf.Texture);
	TextureBytes += (unsigned long long)(capacity - shelf.Capacity) * shelf.SliceBytes;
	shelf.Texture = texture;
	shelf.View = view;
	shelf.Capacity = capacity;
	return true;
}

/// what a slice takes, near enough for the log and the budget
static unsigned slice_bytes(DXGI_FORMAT format, unsigned width, unsigned height, unsigned levels)
{
	unsigned bits = 32;
	switch (format) {
	case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC1_UNORM_SRGB: case DXGI_FORMAT_BC1_TYPELESS: bits = 4; break;
	case DXGI_FORMAT_BC2_UNORM: case DXGI_FORMAT_BC2_UNORM_SRGB: case DXGI_FORMAT_BC2_TYPELESS:
	case DXGI_FORMAT_BC3_UNORM: case DXGI_FORMAT_BC3_UNORM_SRGB: case DXGI_FORMAT_BC3_TYPELESS: bits = 8; break;
	case DXGI_FORMAT_B5G6R5_UNORM: case DXGI_FORMAT_B5G5R5A1_UNORM: case DXGI_FORMAT_B4G4R4A4_UNORM: case DXGI_FORMAT_R8G8_UNORM: bits = 16; break;
	case DXGI_FORMAT_R8_UNORM: case DXGI_FORMAT_A8_UNORM: bits = 8; break;
	default: break;
	}
	unsigned long long bytes = 0;
	for (unsigned level = 0; level < levels; ++level) {
		bytes += (unsigned long long)width * height * bits / 8;
		width = width > 1 ? width / 2 : 1;
		height = height > 1 ? height / 2 : 1;
	}
	return (unsigned)bytes;
}

int DX11DrawerClass::Shelve(ID3D11Device * device, ID3D11DeviceContext * context, ID3D11ShaderResourceView * view, int place)
{
	if (device == NULL || view == NULL) {
		return -1;
	}
	D3D11_SHADER_RESOURCE_VIEW_DESC seen;
	view->GetDesc(&seen);
	if (seen.ViewDimension != D3D11_SRV_DIMENSION_TEXTURE2D) {
		return -1;
	}
	ID3D11Resource * resource = NULL;
	view->GetResource(&resource);
	ID3D11Texture2D * source = NULL;
	const bool flat = SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void **>(&source)));
	resource->Release();
	if (!flat || source == NULL) {
		return -1;
	}
	D3D11_TEXTURE2D_DESC held;
	source->GetDesc(&held);
	const unsigned first = seen.Texture2D.MostDetailedMip;
	int answer = -1;
	if (held.SampleDesc.Count == 1 && held.ArraySize == 1 && first < held.MipLevels && (held.BindFlags & D3D11_BIND_RENDER_TARGET) == 0) {
		Shelf like;
		memset(&like, 0, sizeof(like));
		like.Format = held.Format;
		like.ViewFormat = seen.Format;
		like.Width = (held.Width >> first) != 0 ? (held.Width >> first) : 1;
		like.Height = (held.Height >> first) != 0 ? (held.Height >> first) : 1;
		like.Levels = held.MipLevels - first;
		if (seen.Texture2D.MipLevels < like.Levels) {
			like.Levels = seen.Texture2D.MipLevels;
		}
		like.SliceBytes = slice_bytes(seen.Format, like.Width, like.Height, like.Levels);
		// its own place again, when that is of its kind; else the first shelf of its kind with room; else a new one
		unsigned shelf = (unsigned)Shelves.size();
		unsigned slice = 0;
		if (place >= 0 && (unsigned)(place >> SLICE_BITS) < Shelves.size()
				&& memcmp(&Shelves[place >> SLICE_BITS], &like, offsetof(Shelf, Used)) == 0) {
			shelf = (unsigned)(place >> SLICE_BITS);
			slice = (unsigned)place & (SLICES_MOST - 1);
		}
		bool ready = shelf < Shelves.size();
		if (!ready) {
			for (shelf = 0; shelf < Shelves.size(); ++shelf) {
				if (memcmp(&Shelves[shelf], &like, offsetof(Shelf, Used)) == 0 && Shelves[shelf].Used < SLICES_MOST) {
					break;
				}
			}
			if (shelf == Shelves.size()) {
				if (Shelves.size() < SHELVES_MOST && Make_Shelf(device, context, like, FIRST_SLICES)) {
					Shelves.push_back(like);
					ready = true;
				}
			} else {
				Shelf & old = Shelves[shelf];
				ready = old.Used < old.Capacity || Make_Shelf(device, context, old, old.Capacity * 2);
			}
			if (ready) {
				slice = Shelves[shelf].Used++;
			}
		}
		if (ready) {
			const Shelf & taken = Shelves[shelf];
			for (unsigned level = 0; level < taken.Levels; ++level) {
				context->CopySubresourceRegion(taken.Texture, D3D11CalcSubresource(level, slice, taken.Levels), 0, 0, 0,
					source, D3D11CalcSubresource(first + level, 0, held.MipLevels), NULL);
			}
			answer = (int)((shelf << SLICE_BITS) | slice);
		}
	}
	source->Release();
	return answer;
}

/// the stream's buffer and view anew, with what the old one held in it (never a dynamic one's) or with `filled`
bool DX11DrawerClass::Make_Stream(ID3D11Device * device, ID3D11DeviceContext * context, Stream & stream, unsigned capacity, bool dynamic, const void * filled)
{
	D3D11_BUFFER_DESC description;
	memset(&description, 0, sizeof(description));
	description.ByteWidth = capacity * stream.Stride;
	description.Usage = dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT;
	description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	description.CPUAccessFlags = dynamic ? D3D11_CPU_ACCESS_WRITE : 0;
	D3D11_SHADER_RESOURCE_VIEW_DESC reading;
	memset(&reading, 0, sizeof(reading));
	reading.Format = static_cast<DXGI_FORMAT>(stream.ViewFormat);
	reading.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
	reading.Buffer.NumElements = capacity * (stream.Stride / stream.ViewStride);
	D3D11_SUBRESOURCE_DATA first;
	memset(&first, 0, sizeof(first));
	first.pSysMem = filled;
	ID3D11Buffer * buffer = NULL;
	ID3D11ShaderResourceView * view = NULL;
	if (FAILED(device->CreateBuffer(&description, filled != NULL ? &first : NULL, &buffer)) || FAILED(device->CreateShaderResourceView(buffer, &reading, &view))) {
		let_go(view);
		let_go(buffer);
		return false;
	}
	if (!dynamic && filled == NULL && stream.Buffer != NULL && stream.Used != 0) {
		const D3D11_BOX held = { 0, 0, 0, stream.Used * stream.Stride, 1, 1 };
		context->CopySubresourceRegion(buffer, 0, 0, 0, 0, stream.Buffer, 0, &held);
	}
	let_go(stream.View);
	let_go(stream.Buffer);
	stream.Buffer = buffer;
	stream.View = view;
	stream.Capacity = capacity;
	return true;
}

/// room for `more` elements behind those that are there, in a buffer of twice the size if need be
bool DX11DrawerClass::Make_Room(ID3D11Device * device, ID3D11DeviceContext * context, Stream & stream, unsigned more, unsigned first)
{
	if (stream.Buffer != NULL && stream.Used + more <= stream.Capacity) {
		return true;
	}
	unsigned capacity = stream.Capacity != 0 ? stream.Capacity * 2 : first;
	while (capacity < stream.Used + more) {
		capacity *= 2;
	}
	return Make_Stream(device, context, stream, capacity, false);
}

static void mark(unsigned long long & a, unsigned long long & b, const void * data, size_t size)
{
	const unsigned char * bytes = static_cast<const unsigned char *>(data);
	while (size != 0) {
		unsigned long long word = 0;
		const size_t step = size < sizeof(word) ? size : sizeof(word);
		memcpy(&word, bytes, step);
		bytes += step;
		size -= step;
		a = (a ^ word) * 0x9e3779b97f4a7c15ULL;
		a ^= a >> 29;
		b = (b ^ (word + step)) * 0xc2b2ae3d27d4eb4fULL;
		b ^= b >> 31;
	}
}

bool DX11DrawerClass::Takes_Format(unsigned format)
{
	const unsigned known = D3DFVF_XYZ | D3DFVF_NORMAL | D3DFVF_DIFFUSE | D3DFVF_TEXCOUNT_MASK;
	return (format & ~known) == 0 && (format & D3DFVF_POSITION_MASK) == D3DFVF_XYZ
		&& ((format & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT) <= 2;
}

bool DX11DrawerClass::Store(ID3D11Device * device, ID3D11DeviceContext * context, unsigned format, unsigned stride,
	const unsigned char * vertices, unsigned vertex_total, const unsigned short * indices, unsigned index_count, bool strip,
	const unsigned short * bones, Piece & piece)
{
	const unsigned sets = (format & D3DFVF_TEXCOUNT_MASK) >> D3DFVF_TEXCOUNT_SHIFT;
	const unsigned normal_at = 12;
	const unsigned diffuse_at = normal_at + ((format & D3DFVF_NORMAL) != 0 ? 12 : 0);
	const unsigned sets_at = diffuse_at + ((format & D3DFVF_DIFFUSE) != 0 ? 4 : 0);
	if (device == NULL || !Takes_Format(format) || stride != sets_at + sets * 8 || vertex_total == 0 || index_count < 3) {
		return false;
	}
	for (unsigned index = 0; index < index_count; ++index) {
		if (indices[index] >= vertex_total) {
			return false;
		}
	}
	++AskedPieces;
	// all of these are the main thread's alone
	static std::vector<unsigned short> list;
	list.clear();
	if (strip) {
		for (unsigned index = 0; index + 2 < index_count; ++index) {
			const unsigned short a = indices[index];
			const unsigned short b = indices[index + 1 + (index & 1)];		// every other one runs the other way round
			const unsigned short c = indices[index + 2 - (index & 1)];
			if (a != b && b != c && a != c) {
				list.push_back(a);
				list.push_back(b);
				list.push_back(c);
			}
		}
	} else {
		list.assign(indices, indices + index_count / 3 * 3);
	}
	if (list.empty()) {
		return false;
	}
	static std::vector<unsigned> renumbered;		// a vertex of the buffer: its number in the piece + 1
	static std::vector<DrawerVertex> made;
	renumbered.assign(vertex_total, 0);
	made.clear();
	for (size_t corner = 0; corner < list.size(); ++corner) {
		unsigned & number = renumbered[list[corner]];
		if (number == 0) {
			const unsigned char * const from = vertices + (size_t)list[corner] * stride;
			DrawerVertex to;
			memset(&to, 0, sizeof(to));
			memcpy(to.Position, from, 12);
			to.Bone = bones != NULL ? bones[list[corner]] : 0;
			if ((format & D3DFVF_NORMAL) != 0) {
				memcpy(to.Normal, from + normal_at, 12);
			}
			if ((format & D3DFVF_DIFFUSE) != 0) {
				memcpy(&to.Diffuse, from + diffuse_at, 4);
			}
			memcpy(to.Coordinates, from + sets_at, sets * 8);
			made.push_back(to);
			number = (unsigned)made.size();
		}
		list[corner] = (unsigned short)(number - 1);
	}
	const unsigned vertex_count = (unsigned)made.size();
	const unsigned head[2] = { vertex_count, (unsigned)list.size() };
	Mark is(14695981039346656037ULL, 0x27d4eb2f165667c5ULL);
	mark(is.first, is.second, head, sizeof(head));
	mark(is.first, is.second, &list[0], list.size() * sizeof(list[0]));
	mark(is.first, is.second, &made[0], made.size() * sizeof(made[0]));
	const std::map<Mark, Piece>::const_iterator known = KnownPieces.find(is);
	if (known != KnownPieces.end()) {
		piece = known->second;
		return true;
	}
	const unsigned corners = (unsigned)list.size();
	const unsigned padded = (corners + 1) & ~1u;		// whole words
	if (padded != corners) {
		list.push_back(0);
	}
	const unsigned expected = ExpectedVertices > FIRST_VERTICES ? ExpectedVertices : FIRST_VERTICES;		// (G417) there are about one and a half corners to a vertex
	if (!Make_Room(device, context, Vertices, vertex_count, expected)
			|| !Make_Room(device, context, Indices, padded, expected * 2 > FIRST_INDICES ? expected * 2 : FIRST_INDICES)) {
		return false;
	}
	const D3D11_BOX their_vertices = { Vertices.Used * Vertices.Stride, 0, 0, (Vertices.Used + vertex_count) * Vertices.Stride, 1, 1 };
	context->UpdateSubresource(Vertices.Buffer, 0, &their_vertices, &made[0], 0, 0);
	const D3D11_BOX their_indices = { Indices.Used * Indices.Stride, 0, 0, (Indices.Used + padded) * Indices.Stride, 1, 1 };
	context->UpdateSubresource(Indices.Buffer, 0, &their_indices, &list[0], 0, 0);
	piece.FirstCorner = Indices.Used;
	piece.Corners = corners;
	piece.BaseVertex = Vertices.Used;
	Vertices.Used += vertex_count;
	Indices.Used += padded;
	++StoredPieces;
	KnownPieces[is] = piece;
	return true;
}

bool DX11DrawerClass::MaterialValues::operator<(const MaterialValues & other) const
{
	return memcmp(Values, other.Values, sizeof(Values)) < 0;
}

int DX11DrawerClass::Material(ID3D11Device * device, ID3D11DeviceContext * context, const float values[17])
{
	MaterialValues wanted;
	memcpy(wanted.Values, values, sizeof(wanted.Values));
	const std::map<MaterialValues, unsigned>::const_iterator known = KnownMaterials.find(wanted);
	if (known != KnownMaterials.end()) {
		return (int)known->second;
	}
	if (Materials.Used >= MATERIALS_MOST || device == NULL
			|| (Materials.Buffer == NULL && !Make_Stream(device, context, Materials, MATERIALS_MOST, false))) {
		return -1;
	}
	float rows[MATERIAL_ROWS * 4];
	memset(rows, 0, sizeof(rows));
	memcpy(rows, values, 17 * sizeof(float));
	const D3D11_BOX its = { Materials.Used * Materials.Stride, 0, 0, (Materials.Used + 1) * Materials.Stride, 1, 1 };
	context->UpdateSubresource(Materials.Buffer, 0, &its, rows, 0, 0);
	KnownMaterials[wanted] = Materials.Used;
	return (int)Materials.Used++;
}

bool DX11DrawerClass::Open(ID3D11Device * device, ID3D11DeviceContext * context, unsigned places, unsigned clusters, unsigned tasks,
	unsigned lights, Room & room)
{
	Close(context);
	if (device == NULL) {
		return false;
	}
	struct { Stream * Of; unsigned Wanted; } const wanted[4] = { { &Places, places }, { &Clusters, clusters }, { &Tasks, tasks }, { &Lights, lights } };
	bool all = true;
	for (unsigned kind = 0; kind < 4 && all; ++kind) {
		all = Open_Stream(device, context, *wanted[kind].Of, wanted[kind].Wanted, 256, D3D11_BIND_SHADER_RESOURCE) != NULL;
		Opened = Opened || all;
	}
	if (!all) {
		Close(context);
		return false;
	}
	room.Places = static_cast<float *>(Places.Mapped);
	room.Clusters = static_cast<unsigned *>(Clusters.Mapped);
	room.Tasks = static_cast<unsigned *>(Tasks.Mapped);
	room.Lights = static_cast<float *>(Lights.Mapped);
	room.PlaceRoom = Places.Capacity;
	room.ClusterRoom = Clusters.Capacity;
	room.TaskRoom = Tasks.Capacity;
	room.LightRoom = Lights.Capacity;
	return true;
}

// (G336)
unsigned * DX11DrawerClass::Open_Pool(ID3D11Device * device, ID3D11DeviceContext * context, bool rows, unsigned count)
{
	return count == 0 ? NULL : static_cast<unsigned *>(Open_Stream(device, context, rows ? PoolRows : PoolPlaces, count, 4096, D3D11_BIND_SHADER_RESOURCE));
}

void DX11DrawerClass::Close_Pool(ID3D11DeviceContext * context, bool rows)
{
	Stream & stream = rows ? PoolRows : PoolPlaces;
	if (stream.Mapped != NULL) {
		context->Unmap(stream.Buffer, 0);
		stream.Mapped = NULL;
	}
}

/// (G424) Direct3D 11.1 and a driver that says so; what is a stream of corners or indices alone always may
bool DX11DrawerClass::Writes_On(ID3D11Device * device)
{
	if (WritesOn < 0) {
		D3D11_FEATURE_DATA_D3D11_OPTIONS options;
		memset(&options, 0, sizeof(options));
		WritesOn = SUCCEEDED(device->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof(options)))
			&& options.MapNoOverwriteOnDynamicBufferSRV ? 1 : 0;
	}
	return WritesOn != 0;
}

/// (G412) one of a picture's own, open to be written, all of it; kind: what it is bound as
void * DX11DrawerClass::Open_Stream(ID3D11Device * device, ID3D11DeviceContext * context, Stream & stream, unsigned count, unsigned first, unsigned kind)
{
	if (device == NULL || stream.Mapped != NULL) {
		return NULL;
	}
	unsigned capacity = stream.Most != 0 ? stream.Most : first;
	while (capacity < count) {
		capacity *= 2;
	}
	stream.Most = capacity;
	bool rested = false;			// (G424) the card is done with what is in it
	if (stream.Buffer != NULL && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_TURNS) == 0 && (kind != D3D11_BIND_SHADER_RESOURCE || Writes_On(device))) {
		Stream::Rest next = { NULL, NULL, 0, 0 };
		rested = stream.RestCount != 0 && Pictures - stream.Rests[stream.FirstRest].Picture >= Stream::RESTS_FOR;
		if (rested) {
			next = stream.Rests[stream.FirstRest];
			memset(&stream.Rests[stream.FirstRest], 0, sizeof(Stream::Rest));
			stream.FirstRest = (stream.FirstRest + 1) % Stream::RESTS_MOST;
			--stream.RestCount;
		}
		if (stream.RestCount < Stream::RESTS_MOST) {		// else it is opened so often a picture that this one is emptied, as ever
			Stream::Rest & last = stream.Rests[(stream.FirstRest + stream.RestCount++) % Stream::RESTS_MOST];
			last.Buffer = stream.Buffer;
			last.View = stream.View;
			last.Capacity = stream.Capacity;
			last.Picture = stream.Picture;
			stream.Buffer = next.Buffer;
			stream.View = next.View;
			stream.Capacity = next.Capacity;
		}
	}
	if (stream.Capacity < count || stream.Buffer == NULL) {
		rested = false;
		if (kind == D3D11_BIND_SHADER_RESOURCE) {
			if (!Make_Stream(device, context, stream, capacity, true)) {
				return NULL;
			}
		}
		else {
			D3D11_BUFFER_DESC description;
			memset(&description, 0, sizeof(description));
			description.ByteWidth = capacity * stream.Stride;
			description.Usage = D3D11_USAGE_DYNAMIC;
			description.BindFlags = kind;
			description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
			ID3D11Buffer * buffer = NULL;
			if (FAILED(device->CreateBuffer(&description, NULL, &buffer))) {
				return NULL;
			}
			let_go(stream.Buffer);
			stream.Buffer = buffer;
			stream.Capacity = capacity;
		}
	}
	D3D11_MAPPED_SUBRESOURCE mapped;
	DX11DriverCallClass timed(rested ? "the drawer's" : "the drawer's afresh", rested ? 0 : stream.Capacity * stream.Stride);
	if (FAILED(context->Map(stream.Buffer, 0, rested ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		return NULL;
	}
	stream.Picture = Pictures;
	stream.Mapped = mapped.pData;
	return mapped.pData;
}

void DX11DrawerClass::Close_Stream(ID3D11DeviceContext * context, Stream & stream)
{
	if (stream.Mapped != NULL) {
		context->Unmap(stream.Buffer, 0);
		stream.Mapped = NULL;
	}
}

bool DX11DrawerClass::Open_Begun(ID3D11Device * device, ID3D11DeviceContext * context, unsigned corners, unsigned corner_bytes, unsigned rows, BegunRoom & room)
{
	Close_Begun(context);
	if (BegunCorners.Stride != corner_bytes) {
		Drop(BegunCorners);
		BegunCorners.Stride = corner_bytes;
	}
	room.Corners = static_cast<unsigned char *>(Open_Stream(device, context, BegunCorners, corners, 65536, D3D11_BIND_VERTEX_BUFFER));
	room.Numbers = static_cast<unsigned *>(Open_Stream(device, context, BegunNumbers, corners, 65536, D3D11_BIND_SHADER_RESOURCE));
	room.Rows = static_cast<unsigned *>(Open_Stream(device, context, BegunRows, rows, 32768, D3D11_BIND_SHADER_RESOURCE));
	if (room.Corners == NULL || room.Numbers == NULL || room.Rows == NULL) {
		Close_Begun(context);
		return false;
	}
	room.CornerRoom = BegunCorners.Capacity < BegunNumbers.Capacity ? BegunCorners.Capacity : BegunNumbers.Capacity;
	room.RowRoom = BegunRows.Capacity;
	return true;
}

void DX11DrawerClass::Close_Begun(ID3D11DeviceContext * context)
{
	Close_Stream(context, BegunCorners);
	Close_Stream(context, BegunNumbers);
	Close_Stream(context, BegunRows);
}

unsigned * DX11DrawerClass::Open_Begun_Indices(ID3D11Device * device, ID3D11DeviceContext * context, unsigned count)
{
	return static_cast<unsigned *>(Open_Stream(device, context, BegunIndices, count, 131072, D3D11_BIND_INDEX_BUFFER));
}

void DX11DrawerClass::Close_Begun_Indices(ID3D11DeviceContext * context)
{
	Close_Stream(context, BegunIndices);
}

void DX11DrawerClass::Close(ID3D11DeviceContext * context)
{
	if (!Opened) {
		return;
	}
	Opened = false;
	Stream * const all[4] = { &Places, &Clusters, &Tasks, &Lights };
	for (unsigned kind = 0; kind < 4; ++kind) {
		if (all[kind]->Mapped != NULL) {
			context->Unmap(all[kind]->Buffer, 0);
			all[kind]->Mapped = NULL;
		}
	}
}

bool DX11DrawerClass::Views(ID3D11ShaderResourceView * views[VIEW_COUNT]) const
{
	const Stream * const in_order[VIEW_COUNT] = { &Places, &Clusters, &Tasks, &Vertices, &Indices, &Materials, &Lights };
	for (unsigned index = 0; index < VIEW_COUNT; ++index) {
		views[index] = in_order[index]->View;
		if (views[index] == NULL) {
			return false;
		}
	}
	return !Opened;
}

ID3D11Buffer * DX11DrawerClass::Numbers(ID3D11Device * device)
{
	if (NumberStream == NULL && device != NULL) {
		std::vector<unsigned> numbers(NUMBERS_MOST);
		for (unsigned index = 0; index < NUMBERS_MOST; ++index) {
			numbers[index] = index;
		}
		D3D11_BUFFER_DESC description;
		memset(&description, 0, sizeof(description));
		description.ByteWidth = NUMBERS_MOST * sizeof(unsigned);
		description.Usage = D3D11_USAGE_IMMUTABLE;
		description.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		D3D11_SUBRESOURCE_DATA first;
		memset(&first, 0, sizeof(first));
		first.pSysMem = &numbers[0];
		if (FAILED(device->CreateBuffer(&description, &first, &NumberStream))) {
			NumberStream = NULL;
		}
	}
	return NumberStream;
}

void DX11DrawerClass::Describe(char * text, unsigned size) const
{
	unsigned slices = 0;
	for (size_t index = 0; index < Shelves.size(); ++index) {
		slices += Shelves[index].Used;
	}
	snprintf(text, size, "%u textures on %u shelves (%.1f MB); %u pieces of %u asked for, %u vertices, %u corners (%.1f MB); %u materials",
		slices, (unsigned)Shelves.size(), TextureBytes / 1048576.0, StoredPieces, AskedPieces, Vertices.Used, Indices.Used,
		((double)Vertices.Capacity * Vertices.Stride + (double)Indices.Capacity * Indices.Stride) / 1048576.0, Materials.Used);
}
