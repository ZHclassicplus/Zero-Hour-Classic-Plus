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
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

#include "dx11twin.h"

#include "dx11resource.h"

#include <d3d11.h>
#include <string.h>
#include <vector>

// What the twin asks dx11resource for.  A buffer the engine fills once becomes a default-usage
// buffer the CPU never maps, written with UpdateSubresource; one it refills every frame keeps
// D3D9's own dynamic usage and is mapped, for the reason on Upload.
static const D3DPOOL STATIC_POOL = D3DPOOL_MANAGED;
static const DWORD STATIC_USAGE = 0;
static const D3DPOOL DYNAMIC_POOL = D3DPOOL_DEFAULT;
static const DWORD DYNAMIC_USAGE = D3DUSAGE_DYNAMIC|D3DUSAGE_WRITEONLY;

DX11BufferTwinClass::DX11BufferTwinClass(unsigned char * mirror, unsigned byte_count,
	ID3D11Buffer * buffer, ID3D11DeviceContext * context, bool dynamic, unsigned base)
	:
	Mirror_Bytes(mirror),
	Byte_Total(byte_count),
	D3D11Buffer(buffer),
	Context(context),
	Dynamic(dynamic),
	Base_Bytes(base),
	Turns(NULL)
{
}

DX11BufferTwinClass::~DX11BufferTwinClass()
{
	delete [] Mirror_Bytes;
	delete Turns;
	D3D11Buffer->Release();
}

unsigned DX11TurnsClass::Pictures = REST_PICTURES;
bool DX11TurnsClass::Used = true;

ID3D11Buffer * DX11TurnsClass::Next(ID3D11DeviceContext * context, ID3D11Buffer * now, bool & rested)
{
	rested = false;
	if (!Used) {
		return now;
	}
	ID3D11Buffer * next = NULL;
	if (Count != 0 && Pictures - Rests[First].Picture >= REST_PICTURES) {
		next = Rests[First].Buffer;
		First = (First + 1) % RESTS_MOST;
		--Count;
		rested = true;
	} else if (Count < RESTS_MOST) {
		D3D11_BUFFER_DESC its;
		now->GetDesc(&its);
		if ((unsigned long long)(Count + 2) * its.ByteWidth <= REST_BYTES_MOST) {
			DX11DriverCallClass timed("made for their turns", its.ByteWidth);
			ID3D11Device * device = NULL;
			context->GetDevice(&device);
			if (device == NULL || FAILED(device->CreateBuffer(&its, NULL, &next))) {
				next = NULL;
			}
			if (device != NULL) {
				device->Release();
			}
		}
	}
	if (next == NULL) {
		return now;
	}
	Rest & last = Rests[(First + Count++) % RESTS_MOST];
	last.Buffer = now;
	last.Picture = Pictures;		// drawn from until now
	return next;
}

void DX11TurnsClass::Let_Go()
{
	for (; Count != 0; --Count) {
		Rests[First].Buffer->Release();
		First = (First + 1) % RESTS_MOST;
	}
}

void (*DX11BufferTwinClass::Turned)(ID3D11Buffer * from, ID3D11Buffer * to) = NULL;

bool DX11BufferTwinClass::Take_Turn()
{
	if (Turned == NULL) {
		return false;
	}
	if (Turns == NULL) {
		Turns = new DX11TurnsClass;
	}
	bool rested;
	ID3D11Buffer * const last = D3D11Buffer;
	D3D11Buffer = Turns->Next(Context, last, rested);
	if (D3D11Buffer != last) {
		Turned(last, D3D11Buffer);
	}
	return rested;
}

void DX11BufferTwinClass::Upload(unsigned byte_offset, unsigned byte_count, bool discard)
{
	if (byte_count == 0) {
		byte_count = Byte_Total - byte_offset;
	}
	if (byte_count == 0) {
		return;
	}

	if (Dynamic) {
		// NO_OVERWRITE promises the range being written is one no outstanding draw reads, which is
		// the same promise the engine already made to D3D9 when it passed D3DLOCK_NOOVERWRITE.
		const D3D11_MAP map_type = discard && !Take_Turn() ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE;
		D3D11_MAPPED_SUBRESOURCE mapped;
		DX11DriverCallClass timed(map_type == D3D11_MAP_WRITE_DISCARD ? "twins' copies afresh" : "twins' copies", map_type == D3D11_MAP_WRITE_DISCARD ? Byte_Total : 0);
		if (SUCCEEDED(Context->Map(D3D11Buffer, 0, map_type, 0, &mapped))) {
			memcpy((unsigned char *)mapped.pData + byte_offset, Mirror_Bytes + byte_offset,
				byte_count);
			Context->Unmap(D3D11Buffer, 0);
		}
		return;
	}

	D3D11_BOX box;
	box.left = Base_Bytes + byte_offset;
	box.right = box.left + byte_count;
	box.top = 0;
	box.bottom = 1;
	box.front = 0;
	box.back = 1;

	Context->UpdateSubresource(D3D11Buffer, 0, &box, Mirror_Bytes + byte_offset, 0, 0);
}

unsigned char * DX11BufferTwinClass::Map_Write(bool discard)
{
	const D3D11_MAP map_type = discard && !Take_Turn() ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE;
	D3D11_MAPPED_SUBRESOURCE mapped;
	DX11DriverCallClass timed(map_type == D3D11_MAP_WRITE_DISCARD ? "twins afresh" : "twins", map_type == D3D11_MAP_WRITE_DISCARD ? Byte_Total : 0);
	if (FAILED(Context->Map(D3D11Buffer, 0, map_type, 0, &mapped))) {
		return NULL;
	}
	return (unsigned char *)mapped.pData;
}

void DX11BufferTwinClass::Unmap()
{
	Context->Unmap(D3D11Buffer, 0);
}

static DX11BufferTwinClass * create(ID3D11Device * device, ID3D11DeviceContext * context,
	unsigned byte_count, bool dynamic, bool index_buffer)
{
	const D3DPOOL pool = dynamic ? DYNAMIC_POOL : STATIC_POOL;
	const DWORD usage = dynamic ? DYNAMIC_USAGE : STATIC_USAGE;

	ID3D11Buffer * buffer = NULL;
	const bool made = index_buffer
		? DX11Resource_Create_Index_Buffer(device, byte_count, pool, usage, NULL, &buffer)
		: DX11Resource_Create_Vertex_Buffer(device, byte_count, pool, usage, NULL, &buffer);
	if (!made) {
		return NULL;
	}

	return new DX11BufferTwinClass(new unsigned char[byte_count], byte_count, buffer, context,
		dynamic);
}

DX11BufferTwinClass * DX11Twin_Create_Vertex_Buffer(ID3D11Device * device,
	ID3D11DeviceContext * context, unsigned byte_count, bool dynamic)
{
	return create(device, context, byte_count, dynamic, false);
}

DX11BufferTwinClass * DX11Twin_Create_Index_Buffer(ID3D11Device * device,
	ID3D11DeviceContext * context, unsigned byte_count, bool dynamic)
{
	return create(device, context, byte_count, dynamic, true);
}

static ID3D11Buffer * TheTwinRoom = NULL;		// (G367)
static unsigned TheTwinRoomBytes = 0;
static unsigned TheTwinRoomTaken = 0;

void DX11TwinRoomClass::Begin(ID3D11Device * device, unsigned byte_count)
{
	End();
	if (device != NULL && DX11Resource_Create_Vertex_Buffer(device, byte_count, STATIC_POOL, STATIC_USAGE, NULL, &TheTwinRoom)) {
		TheTwinRoomBytes = byte_count;
	} else {
		TheTwinRoom = NULL;
	}
}

void DX11TwinRoomClass::End()
{
	if (TheTwinRoom != NULL) {
		TheTwinRoom->Release();		// each twin in it holds it as well
		TheTwinRoom = NULL;
	}
	TheTwinRoomBytes = TheTwinRoomTaken = 0;
}

DX11BufferTwinClass * DX11TwinRoomClass::Take(ID3D11DeviceContext * context, unsigned byte_count)
{
	if (TheTwinRoom == NULL || byte_count > TheTwinRoomBytes - TheTwinRoomTaken) {
		return NULL;
	}
	const unsigned base = TheTwinRoomTaken;
	TheTwinRoomTaken += byte_count;
	TheTwinRoom->AddRef();
	return new DX11BufferTwinClass(new unsigned char[byte_count], byte_count, TheTwinRoom, context, false, base);
}

bool DX11TwinRoomClass::Adjoin(const DX11BufferTwinClass * first, const DX11BufferTwinClass * next)
{
	return first != NULL && next != NULL && first->Buffer() == next->Buffer() && next->Base() == first->Base() + first->Byte_Count();
}

DX11BufferLockClass::DX11BufferLockClass()
	:
	Twin(NULL),
	D3D9Memory(NULL),
	ByteOffset(0),
	ByteCount(0),
	Discard(false),
	CopyToD3D9(true),
	Mapped(false)
{
}

void * DX11BufferLockClass::Begin(DX11BufferTwinClass * twin, void * d3d9_memory,
	unsigned byte_offset, unsigned byte_count, unsigned lock_flags, bool copy_to_d3d9, bool through_mirror)
{
	Twin = twin;
	if (Twin == NULL) {
		return NULL;
	}

	D3D9Memory = d3d9_memory;
	ByteOffset = byte_offset;
	ByteCount = byte_count == 0 ? Twin->Byte_Count() - byte_offset : byte_count;
	// A lock with neither flag is a discard on a dynamic buffer, the way DX11Resource_Translate_Lock
	// reads it.  Mapped NO_OVERWRITE it wrote over vertices a draw from the last pass could still be
	// reading: the edging and the sea patch write their whole buffer with flags 0, the tank tracks
	// a run from the start of theirs.
	Discard = (lock_flags & (D3DLOCK_DISCARD | D3DLOCK_NOOVERWRITE)) != D3DLOCK_NOOVERWRITE;
	CopyToD3D9 = copy_to_d3d9;
	Mapped = false;

	// Nothing reads the D3D9 copy and a dynamic buffer is written again every frame, so the write
	// can land straight in the mapped D3D11 buffer: no mirror to fill, no copy out of it on End.  The
	// mirror goes stale for this range, which costs nothing, because an upload only ever copies the
	// range its own lock wrote.
	if (!copy_to_d3d9 && !through_mirror && Twin->Is_Dynamic()) {
		unsigned char * mapped = Twin->Map_Write(Discard);
		if (mapped != NULL) {
			Mapped = true;
			return mapped + ByteOffset;
		}
	}

	return Twin->Mirror() + ByteOffset;
}

void DX11BufferLockClass::End()
{
	if (Twin == NULL) {
		return;
	}

	if (Mapped) {
		Twin->Unmap();
		Mapped = false;
		Twin = NULL;
		return;
	}

	if (CopyToD3D9) {
		memcpy(D3D9Memory, Twin->Mirror() + ByteOffset, ByteCount);
	}
	if (Twin->Is_Dynamic() || !DX11TwinGathering::Note(Twin, ByteOffset, ByteCount)) {
		Twin->Upload(ByteOffset, ByteCount, Discard);
	}
	Twin = NULL;
}

namespace
{

struct GatheredRange
{
	DX11BufferTwinClass * Twin;
	unsigned Offset;
	unsigned Count;
	unsigned At;			// its place in the buffer the ranges are copied through
};

struct CopyRangesJob
{
	const GatheredRange * Ranges;
	unsigned char * Target;
};

bool TheGathering = false;
std::vector<GatheredRange> TheGatheredRanges;

// Written round and round: a range lies where no copy still under way reads, else the driver is asked for a fresh one.
ID3D11Buffer * TheUploadRoom = NULL;
DX11TurnsClass TheUploadTurns;
unsigned TheUploadRoomBytes = 0;
unsigned TheUploadRoomFilled = 0;

enum { UPLOAD_ROOM_LEAST = 8 * 1024 * 1024, UPLOAD_ROOM_MOST = 64 * 1024 * 1024 };

unsigned char * open_upload_room(ID3D11Device * device, ID3D11DeviceContext * context, unsigned byte_count, unsigned & at)
{
	if (byte_count > (unsigned)UPLOAD_ROOM_MOST) {
		return NULL;
	}
	if (TheUploadRoom == NULL || TheUploadRoomBytes < byte_count) {
		DX11TwinGathering::Release();
		unsigned size = UPLOAD_ROOM_LEAST;
		while (size < byte_count) {
			size *= 2;
		}
		D3D11_BUFFER_DESC buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.ByteWidth = size;
		buffer.Usage = D3D11_USAGE_DYNAMIC;
		buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;		// a dynamic buffer has to be bindable somewhere
		buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		if (FAILED(device->CreateBuffer(&buffer, NULL, &TheUploadRoom))) {
			TheUploadRoom = NULL;
			return NULL;
		}
		TheUploadRoomBytes = size;
		TheUploadRoomFilled = size;
	}
	const bool afresh = TheUploadRoomFilled + byte_count > TheUploadRoomBytes;
	bool rested = !afresh;
	if (afresh) {		// (G458)
		TheUploadRoom = TheUploadTurns.Next(context, TheUploadRoom, rested);
	}
	D3D11_MAPPED_SUBRESOURCE mapped;
	DX11DriverCallClass timed(rested ? "the ground's" : "the ground's afresh", rested ? 0 : TheUploadRoomBytes);
	if (FAILED(context->Map(TheUploadRoom, 0, rested ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		return NULL;
	}
	at = afresh ? 0 : TheUploadRoomFilled;
	TheUploadRoomFilled = at + byte_count;
	return (unsigned char *)mapped.pData + at;
}

void copy_range(int index, void * context)
{
	const CopyRangesJob & job = *(const CopyRangesJob *)context;
	const GatheredRange & range = job.Ranges[index];
	memcpy(job.Target + range.At, range.Twin->Mirror() + range.Offset, range.Count);
}

}	// namespace

void DX11TwinGathering::Gather()
{
	TheGathering = true;
}

bool DX11TwinGathering::Note(DX11BufferTwinClass * twin, unsigned byte_offset, unsigned byte_count)
{
	if (!TheGathering) {
		return false;
	}
	if (byte_count != 0) {
		const GatheredRange range = { twin, byte_offset, byte_count, 0 };
		TheGatheredRanges.push_back(range);
	}
	return true;
}

void DX11TwinGathering::Send(ID3D11Device * device, ID3D11DeviceContext * context, ParallelForPtr parallel_for)
{
	TheGathering = false;
	const unsigned count = (unsigned)TheGatheredRanges.size();
	if (count == 0) {
		return;
	}
	unsigned byte_count = 0;
	for (unsigned index = 0; index < count; ++index) {
		TheGatheredRanges[index].At = byte_count;
		byte_count += (TheGatheredRanges[index].Count + 63) & ~63u;		// each on lines of its own
	}
	unsigned at = 0;
	unsigned char * target = count > 1 && parallel_for != NULL && device != NULL && context != NULL
		? open_upload_room(device, context, byte_count, at) : NULL;
	if (target == NULL) {
		for (unsigned index = 0; index < count; ++index) {
			const GatheredRange & range = TheGatheredRanges[index];
			range.Twin->Upload(range.Offset, range.Count, false);
		}
		TheGatheredRanges.clear();
		return;
	}
	CopyRangesJob job = { &TheGatheredRanges[0], target };
	parallel_for((int)count, 1, copy_range, &job);
	context->Unmap(TheUploadRoom, 0);
	for (unsigned index = 0; index < count; ++index) {
		const GatheredRange & range = TheGatheredRanges[index];
		D3D11_BOX box;
		box.left = at + range.At;
		box.right = box.left + range.Count;
		box.top = 0;
		box.bottom = 1;
		box.front = 0;
		box.back = 1;
		context->CopySubresourceRegion(range.Twin->Buffer(), 0, range.Twin->Base() + range.Offset, 0, 0, TheUploadRoom, 0, &box);
	}
	TheGatheredRanges.clear();
}

void DX11TwinGathering::Release()
{
	TheUploadTurns.Let_Go();
	if (TheUploadRoom != NULL) {
		TheUploadRoom->Release();
		TheUploadRoom = NULL;
	}
	TheUploadRoomBytes = TheUploadRoomFilled = 0;
}
