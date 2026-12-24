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

#include "dx11runtime.h"
#include "Platform/SunShadow.h"

#include <algorithm>
#include <cstddef>
#include <map>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>

#include "dx11backend.h"
#include "dx11device.h"
#include "dx11post.h"
#include "dx11texture.h"
#include "dx11resource.h"
#include "dx11twin.h"
#include "sortingrenderer.h"		// (Multi-Core 15) Parallel_For, the job system's helpers for the instances

// render2d.cpp (G246), as in dx8wrapper.h: 2D geometry waiting to be drawn in one go is let out before anything else is drawn or set
extern bool TheRender2DWaits;
extern void Render2D_Draw_Waiting(void);
#define DRAW_WAITING_2D() do { if (TheRender2DWaits) Render2D_Draw_Waiting(); } while (0)

unsigned TheDrawingAsBefore = 0, TheDrawingAsBefore2 = 0;		///< dx11runtime.h

static bool Requested = false;
static bool PresentRequested = false;
// The first refused present of the session, handed out once so a frozen picture leaves one line.
static HRESULT PresentFailure = S_OK;
static bool PresentFailureReported = false;
static bool VSyncRequested = false;
static unsigned SamplesRequested = 1;
static bool Active = false;
static DX11DeviceClass Device;
static DX11BackendClass Backend;
static DX11PostProcessClass Post;
static unsigned TwinBuffers = 0;
static unsigned long long TwinBytes = 0;
static std::string DumpDirectory;

// The user's compiled programs: in the directory Direct3D11_Set_Shader_Cache_Directory names (the
// game's user data folder), or else the working directory, which for the game is Run/, next to the exe.
static const char * const SHADER_CACHE_FILE = "dx11shaders.cache";
static std::string ShaderCacheDirectory;
// The programs that ship with the game (DX11BackendClass::Load_Shipped_Programs), next to the exe.
static const char * const SHIPPED_SHADER_FILE = "dx11shaders.shipped";

// What -dx11post asked for, kept as the effects rather than as the text so a name nobody knows is
// refused when the switch is read and not once a frame.
static DX11PostEffect PostChain[DX11_POST_CHAIN_LIMIT];
static unsigned PostChainLength = 0;

// Which shipped shader each created Direct3D 9 shader came from.  Registered at load, read at every
// bind.  It outlives the shaders themselves, which cost the map an entry each and nothing else: the
// engine loads ten of them once and releases them when the game ends.
struct EngineShaderRecord
{
	EngineShaderProgram Program;
	std::string FileName;
};
static std::map<const void *, EngineShaderRecord> EngineShaders;

static const EngineShaderRecord & engine_shader_record(const void * shader)
{
	static const EngineShaderRecord UNKNOWN = { ENGINE_SHADER_NONE, "an unregistered shader" };

	std::map<const void *, EngineShaderRecord>::const_iterator entry = EngineShaders.find(shader);
	return (entry != EngineShaders.end()) ? entry->second : UNKNOWN;
}

// The GPU's own clock over every presented frame, read back without ever waiting for it.  A ring of
// GPU_TIMING_SLOTS disjoint brackets, each around four timestamps: the frame's first Begin_Scene since
// the last flip (so the water's reflection pass, which comes before the shadow map, counts as
// shadow), the end of the sun's depth map, the entry to Finish_Scene (the world is drawn, the post
// chain and the interface are not) and the last thing before Present.  Once a frame the oldest closed
// bracket is asked for its answer with DONOTFLUSH; one still unanswered when its slot comes round
// again is dropped, and so is one the driver says the clock jumped in.  Five queries a frame, cheap
// enough for every build; Direct3D11_Take_GPU_Report sums them.
enum GpuStamp { GPU_FRAME_BEGIN, GPU_SHADOW_END, GPU_SCENE_END, GPU_FRAME_END, GPU_STAMPS };
enum { GPU_TIMING_SLOTS = 4 };
enum { GPU_MARKS = 40 };				// (G88) the passes' marks a frame (Direct3D11_Mark_Pass)

struct GpuTimingSlot
{
	ID3D11Query * Clock;					// D3D11_QUERY_TIMESTAMP_DISJOINT around the stamps
	ID3D11Query * Stamps[GPU_STAMPS];
	bool Issued[GPU_STAMPS];
	bool Pending;							// closed, not read back yet
	unsigned Frame;
	// (G88) the passes' marks, in the order they were made
	ID3D11Query * Marks[GPU_MARKS];
	unsigned char MarkPass[GPU_MARKS];
	unsigned MarkCount;
};
static GpuTimingSlot GpuSlots[GPU_TIMING_SLOTS];
static bool GpuTiming = false;
static bool FrameOpen = false;				// a Begin_Scene since the last flip
static unsigned FrameNumber = 0;			// flips so far; frame n writes slot n % GPU_TIMING_SLOTS

// What the frames read back since the last report add up to.
struct GpuTotals
{
	unsigned Frames;
	unsigned Samples;
	unsigned DroppedBusy;
	unsigned DroppedDisjoint;
	unsigned BubblePairs;
	unsigned WaitTimeouts;
	unsigned long long ConstantWrites;
	unsigned long long ConstantRenames;
	double FrameMs;
	double FrameMaxMs;
	double ShadowMs;
	double SceneMs;
	double PostMs;
	double BubbleMs;
	double WaitMs;
	// (G88) the passes: GPU time over the samples, the main thread's time and the draws over every frame
	double PassMs[DX11_PASS_COUNT];
	double PassCpuMs[DX11_PASS_COUNT];
	unsigned long long PassDraws[DX11_PASS_COUNT];
	unsigned PassMarks[DX11_PASS_COUNT];
	double SceneRestMs;							// the world after its last mark
	double UiMs;										// after the post chain's mark: health bars, the interface
	unsigned MarkedSamples;
};
static GpuTotals GpuWindow;
// (G88) the frame's last mark on the main thread: its time and the draws by then
static LARGE_INTEGER LastMarkTime;
static unsigned long long LastMarkDraws = 0;
static char PassReport[1536];
static bool PassReportReady = false;
static LARGE_INTEGER GpuWindowStart;
/* (G89a) For the logic's catch-up (GameEngine.cpp): the card's own time a frame, smoothed over the last frames read
	 back, and how long the processor sat waiting for the card (the swap chain's queue at the frame's top, the present
	 at its end) since it was last taken. */
static double RecentGpuFrameMs = 0.0;
static double RecentPictureMs = 16.0;		// (G275) from one picture to the next (end_frame)
static double GpuWaitSinceTakenMs = 0.0;
// The last frame read back, for the gap between its end and the next one's start.
static bool HaveLastGpuFrame = false;
static unsigned LastGpuFrame = 0;
static UINT64 LastGpuFrameEnd = 0;

static const double GPU_REPORT_INTERVAL_MS = 1000.0;
// The longest the top of a frame waits for room in the swap chain's queue.  Two queued frames at
// 20 Hz fit in it; anything past it is a queue that will not drain (a window the compositor stopped
// taking frames from), and the frame goes ahead rather than holding the logic with it.
static const unsigned FRAME_WAIT_LIMIT_MS = 100;

static double elapsed_ms(const LARGE_INTEGER & from, const LARGE_INTEGER & to)
{
	static LARGE_INTEGER frequency = { 0 };
	if (frequency.QuadPart == 0) {
		QueryPerformanceFrequency(&frequency);
	}
	return (double)(to.QuadPart - from.QuadPart) * 1000.0 / (double)frequency.QuadPart;
}

static void release_query(ID3D11Query *& query)
{
	if (query != NULL) {
		query->Release();
		query = NULL;
	}
}

static void release_gpu_timing()
{
	for (unsigned slot = 0; slot < GPU_TIMING_SLOTS; ++slot) {
		release_query(GpuSlots[slot].Clock);
		for (unsigned stamp = 0; stamp < GPU_STAMPS; ++stamp) {
			release_query(GpuSlots[slot].Stamps[stamp]);
		}
		for (unsigned mark = 0; mark < GPU_MARKS; ++mark) {
			release_query(GpuSlots[slot].Marks[mark]);
		}
		GpuSlots[slot].MarkCount = 0;
		GpuSlots[slot].Pending = false;
	}
	GpuTiming = false;
	FrameOpen = false;
	HaveLastGpuFrame = false;
}

// A driver that refuses a timestamp query leaves the frame untimed and nothing else.
static void create_gpu_timing()
{
	ID3D11Device * device = Device.Get_Device();
	const D3D11_QUERY_DESC clock = { D3D11_QUERY_TIMESTAMP_DISJOINT, 0 };
	const D3D11_QUERY_DESC stamp = { D3D11_QUERY_TIMESTAMP, 0 };
	GpuTiming = true;
	for (unsigned slot = 0; slot < GPU_TIMING_SLOTS && GpuTiming; ++slot) {
		GpuTiming = SUCCEEDED(device->CreateQuery(&clock, &GpuSlots[slot].Clock));
		for (unsigned index = 0; index < GPU_STAMPS && GpuTiming; ++index) {
			GpuTiming = SUCCEEDED(device->CreateQuery(&stamp, &GpuSlots[slot].Stamps[index]));
		}
		for (unsigned mark = 0; mark < GPU_MARKS && GpuTiming; ++mark) {
			GpuTiming = SUCCEEDED(device->CreateQuery(&stamp, &GpuSlots[slot].Marks[mark]));
		}
		GpuSlots[slot].MarkCount = 0;
	}
	if (!GpuTiming) {
		release_gpu_timing();
	}
}

// The oldest closed bracket, if the GPU has answered it.  Never waits and never flushes: an answer
// that is not there yet is asked for again next frame.
static void read_oldest_gpu_frame()
{
	ID3D11DeviceContext * context = Device.Get_Context();
	for (unsigned age = GPU_TIMING_SLOTS; age > 0; --age) {
		GpuTimingSlot & slot = GpuSlots[(FrameNumber - age) % GPU_TIMING_SLOTS];
		if (!slot.Pending) {
			continue;
		}
		D3D11_QUERY_DATA_TIMESTAMP_DISJOINT clock;
		if (context->GetData(slot.Clock, &clock, sizeof(clock), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
			return;
		}
		UINT64 stamps[GPU_STAMPS];
		for (unsigned index = 0; index < GPU_STAMPS; ++index) {
			if (slot.Issued[index] && context->GetData(slot.Stamps[index], &stamps[index],
					sizeof(stamps[index]), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
				return;
			}
		}
		UINT64 marks[GPU_MARKS];
		for (unsigned mark = 0; mark < slot.MarkCount; ++mark) {
			if (context->GetData(slot.Marks[mark], &marks[mark], sizeof(marks[mark]), D3D11_ASYNC_GETDATA_DONOTFLUSH) != S_OK) {
				return;
			}
		}
		slot.Pending = false;
		if (clock.Disjoint) {
			GpuWindow.DroppedDisjoint++;
			HaveLastGpuFrame = false;
			return;
		}
		// A frame with no shadow map spent nothing on one, and a frame that never reached
		// Finish_Scene (a menu, a loading screen) was scene to the end.
		if (!slot.Issued[GPU_SHADOW_END]) {
			stamps[GPU_SHADOW_END] = stamps[GPU_FRAME_BEGIN];
		}
		if (!slot.Issued[GPU_SCENE_END]) {
			stamps[GPU_SCENE_END] = stamps[GPU_FRAME_END];
		}
		const double ms_per_tick = 1000.0 / (double)clock.Frequency;
		const double frame_ms = (double)(stamps[GPU_FRAME_END] - stamps[GPU_FRAME_BEGIN]) * ms_per_tick;
		GpuWindow.Samples++;
		GpuWindow.FrameMs += frame_ms;
		RecentGpuFrameMs = (RecentGpuFrameMs <= 0.0) ? frame_ms : RecentGpuFrameMs * 0.75 + frame_ms * 0.25;	// (G89a)
		if (frame_ms > GpuWindow.FrameMaxMs) {
			GpuWindow.FrameMaxMs = frame_ms;
		}
		GpuWindow.ShadowMs += (double)(stamps[GPU_SHADOW_END] - stamps[GPU_FRAME_BEGIN]) * ms_per_tick;
		GpuWindow.SceneMs += (double)(stamps[GPU_SCENE_END] - stamps[GPU_SHADOW_END]) * ms_per_tick;
		GpuWindow.PostMs += (double)(stamps[GPU_FRAME_END] - stamps[GPU_SCENE_END]) * ms_per_tick;
		// (G88) the passes: each mark's time from the one before it (the world's first from the shadow map's end, the
		// post chain's from the world's end); the world after its last mark, and everything after the chain's
		if (slot.MarkCount > 0) {
			GpuWindow.MarkedSamples++;
			UINT64 previous = stamps[GPU_SHADOW_END];
			UINT64 last_world = 0;
			bool any_world = false;
			bool post_seen = false;
			UINT64 post_end = 0;
			for (unsigned mark = 0; mark < slot.MarkCount; ++mark) {
				const unsigned pass = slot.MarkPass[mark];
				if (pass == DX11_PASS_POST) {
					previous = stamps[GPU_SCENE_END];
				}
				if (marks[mark] >= previous && pass < DX11_PASS_COUNT) {
					GpuWindow.PassMs[pass] += (double)(marks[mark] - previous) * ms_per_tick;
				}
				previous = marks[mark];
				if (pass == DX11_PASS_POST) {
					post_seen = true;
					post_end = marks[mark];
				} else if (!post_seen) {
					any_world = true;
					last_world = marks[mark];
				}
			}
			if (any_world && stamps[GPU_SCENE_END] >= last_world) {
				GpuWindow.SceneRestMs += (double)(stamps[GPU_SCENE_END] - last_world) * ms_per_tick;
			}
			if (post_seen && stamps[GPU_FRAME_END] >= post_end) {
				GpuWindow.UiMs += (double)(stamps[GPU_FRAME_END] - post_end) * ms_per_tick;
			}
		}
		// The GPU sat idle from the last frame's end to this one's start: the frame it had to wait for.
		if (HaveLastGpuFrame && slot.Frame == LastGpuFrame + 1 && stamps[GPU_FRAME_BEGIN] >= LastGpuFrameEnd) {
			GpuWindow.BubbleMs += (double)(stamps[GPU_FRAME_BEGIN] - LastGpuFrameEnd) * ms_per_tick;
			GpuWindow.BubblePairs++;
		}
		HaveLastGpuFrame = true;
		LastGpuFrame = slot.Frame;
		LastGpuFrameEnd = stamps[GPU_FRAME_END];
		return;
	}
}

static void stamp_gpu_frame(GpuStamp stamp)
{
	if (!GpuTiming || !FrameOpen) {
		return;
	}
	GpuTimingSlot & slot = GpuSlots[FrameNumber % GPU_TIMING_SLOTS];
	// The first of each per frame: a second view (the observer's split) draws its own shadow map and
	// finishes its own scene, and those count with what follows them.
	if (!slot.Issued[stamp]) {
		Device.Get_Context()->End(slot.Stamps[stamp]);
		slot.Issued[stamp] = true;
	}
}

/* 2026-12-03: the steps of a slow picture inside WW3D's begin, for GameEngine.cpp's SLOW PICTURE line
	 (GameEngine_markPass sets the hook with logging on; NULL: nothing is marked) */
extern void (*WW3D_PictureMarkHook)( const char *what );
extern bool WW3D_PictureMarksAll;
#define WW3D_PICTURE_MARK( what ) do { if ( WW3D_PictureMarkHook ) WW3D_PictureMarkHook( what ); } while ( 0 )

static const char * const PASS_NAMES[DX11_PASS_COUNT] = {
	"terrain", "walk", "decals", "opaque", "occluded/fills", "trees", "volumes", "water", "see-through", "particles", "post",
	"units", "props", "buildings", "sun map", "smoke's depth", "glass", "interface" };

/* (G252) How evenly the pictures come: the time from one picture's beginning to the next one's, for the report's line.  The
	 pictures a second alone do not show the one picture in a hundred that takes twice as long, and that is what is seen. */
enum { PICTURE_TIMES = 1024 };
static float PictureTimes[PICTURE_TIMES];
static unsigned PictureTimeCount = 0;
static LARGE_INTEGER LastPictureStart;

static void note_picture_time()
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	if (LastPictureStart.QuadPart != 0 && PictureTimeCount < PICTURE_TIMES) {
		PictureTimes[PictureTimeCount++] = (float)elapsed_ms(LastPictureStart, now);
	}
	LastPictureStart = now;
}

// (G407) A picture that is not to be shown is not presented, so nothing gives the swap chain back the room that was waited for in front of it:
// the next picture has it, and does not wait.
static bool PresentHeld = false;
static bool RoomKept = false;

void Direct3D11_Hold_Present(bool held)
{
	PresentHeld = held;
}

// The top of a presented frame, its first Begin_Scene since the last flip.  The swap chain's queue is
// waited on here, before the frame is built, and the GPU's clock starts.
static void begin_frame()
{
	WW3D_PICTURE_MARK( "dx11: before the frame wait" );
	const bool has_room = RoomKept;
	RoomKept = false;
	if (PresentRequested && !has_room) {
		LARGE_INTEGER before;
		LARGE_INTEGER after;
		QueryPerformanceCounter(&before);
		if (!Device.Wait_For_Frame(FRAME_WAIT_LIMIT_MS)) {
			GpuWindow.WaitTimeouts++;
		}
		QueryPerformanceCounter(&after);
		GpuWindow.WaitMs += elapsed_ms(before, after);
		GpuWaitSinceTakenMs += elapsed_ms(before, after);		// (G89a)
	}
	WW3D_PICTURE_MARK( "dx11: frame wait" );
	note_picture_time();
	FrameOpen = true;
	if (!GpuTiming) {
		return;
	}
	read_oldest_gpu_frame();
	GpuTimingSlot & slot = GpuSlots[FrameNumber % GPU_TIMING_SLOTS];
	if (slot.Pending) {
		slot.Pending = false;
		GpuWindow.DroppedBusy++;
	}
	ID3D11DeviceContext * context = Device.Get_Context();
	context->Begin(slot.Clock);
	context->End(slot.Stamps[GPU_FRAME_BEGIN]);
	for (unsigned index = 0; index < GPU_STAMPS; ++index) {
		slot.Issued[index] = (index == GPU_FRAME_BEGIN);
	}
	slot.Frame = FrameNumber;
	slot.MarkCount = 0;
	QueryPerformanceCounter(&LastMarkTime);		// (G88) the passes' main thread clock starts with the frame
	{
		unsigned pipelines = 0;
		unsigned long long made = 0, refused = 0;
		Backend.Statistics(pipelines, made, refused);
		LastMarkDraws = made;
	}
}

// (G337) see dx11runtime.h
bool Direct3D11_Take_Scene_Under(const float * spans, unsigned count)
{
	return Active && Backend.Take_Scene_Under(spans, count);
}

void Direct3D11_Let_Scene_Under()
{
	Backend.Let_Scene_Under();
}

void Direct3D11_Describe_Scene_Under(unsigned & times, double & share)
{
	times = Backend.SceneUnderTimes;
	share = times != 0 ? Backend.SceneUnderShare / times : 0.0;
	Backend.SceneUnderTimes = 0;
	Backend.SceneUnderShare = 0.0;
}

void Direct3D11_Test_Unseen(bool unseen)
{
	static D3D11_VIEWPORT kept;
	static UINT count = 0;
	ID3D11DeviceContext * const context = Active ? Device.Get_Context() : NULL;
	if (context == NULL) {
		return;
	}
	extern bool TheTestUnseen;		// dx11backend.cpp
	TheTestUnseen = unseen;
	if (unseen) {
		count = 1;
		context->RSGetViewports(&count, &kept);
		D3D11_VIEWPORT nowhere;
		memset(&nowhere, 0, sizeof(nowhere));
		nowhere.MaxDepth = 1.0f;
		context->RSSetViewports(1, &nowhere);
	} else if (count == 1) {
		context->RSSetViewports(1, &kept);
		count = 0;
	}
}

int TheUnseenAfterPass = -1;					///< (G342) dx11runtime.h
unsigned TheLastPassMarked = 0;				///< (G342) for the backend's count of what makes the scene's depths one a pixel

void Direct3D11_Mark_Pass(unsigned pass)
{
	if (!Active || !FrameOpen || pass >= DX11_PASS_COUNT) {
		return;
	}
	TheLastPassMarked = pass;
	if (WW3D_PictureMarksAll) {		// (G450)
		WW3D_PICTURE_MARK(PASS_NAMES[pass]);
	}
	if (TheUnseenAfterPass >= 0) {		// a test run's
		static bool unseen = false;
		if (unseen) {
			unseen = false;
			Direct3D11_Test_Unseen(false);
		}
		if ((int)pass == TheUnseenAfterPass && (TheDrawingAsBefore2 & DRAWING2_TEST_UNSEEN_AFTER) != 0) {
			unseen = true;
			Direct3D11_Test_Unseen(true);
		}
	}
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	if (LastMarkTime.QuadPart != 0) {
		GpuWindow.PassCpuMs[pass] += elapsed_ms(LastMarkTime, now);
	}
	LastMarkTime = now;
	unsigned pipelines = 0;
	unsigned long long made = 0, refused = 0;
	Backend.Statistics(pipelines, made, refused);
	if (made >= LastMarkDraws) {
		GpuWindow.PassDraws[pass] += made - LastMarkDraws;
	}
	LastMarkDraws = made;
	GpuWindow.PassMarks[pass]++;
	if (!GpuTiming) {
		return;
	}
	/* (G195) One picture in sixteen is timed pass by pass on the card.  Each mark's Flush costs the main thread a tenth of a
		 millisecond, a dozen of them a picture: a twelfth of the whole of it, late in a big match, for a line in the log.  The other
		 pictures are sent off once on the way, after the shadows' volumes, so that the card does not wait for the picture's end to
		 begin (G205: the sending off after the ground gave it next to nothing to begin with). */
	// (G248) One in sixty-four when nobody measures: those flushes alone were a tenth of a millisecond on the average picture.
	static const unsigned timed_one_in = getenv("ZH_REPLAY_AUTOTEST") != NULL ? 16u : 64u;
	if ((FrameNumber & (timed_one_in - 1)) != 0) {
		/* (G275) Sending the picture off on the way costs the main thread a tenth of a millisecond, and only a card that is the slower of
			 the two needs the head start: with the card done in half the picture's time it waits for the next one either way.
			 (G329) and so it does while it is the quicker one at all. */
		const double slower_from = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_SENT) != 0 ? 0.7 : 0.93;
		if (pass == DX11_PASS_VOLUMES && (RecentGpuFrameMs <= 0.0 || RecentGpuFrameMs > slower_from * RecentPictureMs)) {
			Device.Get_Context()->Flush();
		}
		return;
	}
	GpuTimingSlot & slot = GpuSlots[FrameNumber % GPU_TIMING_SLOTS];
	if (slot.MarkCount >= GPU_MARKS) {
		return;
	}
	Device.Get_Context()->End(slot.Marks[slot.MarkCount]);
	slot.MarkPass[slot.MarkCount] = (unsigned char)pass;
	slot.MarkCount++;
	if ((TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_MARKS) == 0) {
		/* (G340) The marks stand in the picture and do not send it off.  Sent at every mark, in twenty pieces, a picture took the card longer
			 than its neighbours, 7.1 milliseconds against 5.7 at twice the size and 4.9 against 3.6 at the screen's own, and what it was longer by
			 stood in the passes' lines as theirs: half a millisecond for a place where nothing at all is drawn.  And it held the main thread
			 up for as long as another picture takes, one picture in sixty-four of every match. */
		if (pass == DX11_PASS_VOLUMES && (RecentGpuFrameMs <= 0.0 || RecentGpuFrameMs > 0.93 * RecentPictureMs)) {
			Device.Get_Context()->Flush();
		}
		return;
	}
	/* (G88g) Sent to the card now: a stamp left in the driver's buffer waits there while the next pass's work is made
		 on the processor, and the card, idle by then, stamps it late - its pass came out as long as the next pass's
		 making (one match: the occluded flush 17.6 ms on the card beside the volumes' 17.5 ms on the processor).  Sent at
		 each mark the card also starts on a pass's draws while the next is being made. */
	Device.Get_Context()->Flush();
}

float Direct3D11_Recent_Gpu_Frame_Ms()
{
	return (Active && GpuTiming) ? (float)RecentGpuFrameMs : 0.0f;
}

float Direct3D11_Take_Gpu_Wait_Ms()
{
	const float waited = (float)GpuWaitSinceTakenMs;
	GpuWaitSinceTakenMs = 0.0;
	return waited;
}

const char * Direct3D11_Take_Pass_Report()
{
	if (!PassReportReady) {
		return NULL;
	}
	PassReportReady = false;
	return PassReport;
}

// The flip: the last stamp and the bracket close, and the next Begin_Scene opens a new frame.
static void end_frame()
{
	if (GpuTiming && FrameOpen) {
		stamp_gpu_frame(GPU_FRAME_END);
		GpuTimingSlot & slot = GpuSlots[FrameNumber % GPU_TIMING_SLOTS];
		Device.Get_Context()->End(slot.Clock);
		slot.Pending = true;
	}
	{	// (G275) from picture to picture, lately
		static LARGE_INTEGER last;
		LARGE_INTEGER now;
		QueryPerformanceCounter(&now);
		if (last.QuadPart != 0) {
			const double took = elapsed_ms(last, now);
			if (took < 250.0) {
				RecentPictureMs += 0.05 * (took - RecentPictureMs);
			}
		}
		last = now;
	}
	FrameOpen = false;
	FrameNumber++;
	Backend.Picture_Ended();		// (G418)
	DX11TurnsClass::Next_Picture();		// (G457)
	DX11TurnsClass::Used = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_RENEWED) == 0;
	GpuWindow.Frames++;
}

const char * Direct3D11_Take_GPU_Report()
{
	if (!Active) {
		return NULL;
	}
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	if (GpuWindowStart.QuadPart == 0) {
		GpuWindowStart = now;
		return NULL;
	}
	const double wall_ms = elapsed_ms(GpuWindowStart, now);
	if (wall_ms < GPU_REPORT_INTERVAL_MS) {
		return NULL;
	}

	const GpuTotals & window = GpuWindow;
	const double samples = (window.Samples > 0) ? (double)window.Samples : 1.0;
	const double frames = (window.Frames > 0) ? (double)window.Frames : 1.0;
	const double seconds = wall_ms / 1000.0;
	static char line[640];
	int line_length = snprintf(line, sizeof(line),
		"%.1f fps | gpu frame avg %.2f max %.2f ms | shadow %.2f scene %.2f post+ui %.2f ms | bubble %.2f ms"
		" | busy %.0f%% | %u samples, dropped %u busy %u disjoint | latency wait %.2f ms a frame, %u timed out"
		" | %.0f constant writes/s, %.0f renames/s",
		window.Frames / seconds, window.FrameMs / samples, window.FrameMaxMs,
		window.ShadowMs / samples, window.SceneMs / samples, window.PostMs / samples,
		(window.BubblePairs > 0) ? window.BubbleMs / window.BubblePairs : 0.0,
		100.0 * window.FrameMs / wall_ms, window.Samples, window.DroppedBusy, window.DroppedDisjoint,
		window.WaitMs / frames, window.WaitTimeouts,
		(double)window.ConstantWrites / seconds, (double)window.ConstantRenames / seconds);
	if (PictureTimeCount > 0 && line_length > 0 && line_length < (int)sizeof(line) - 120) {
		std::sort(PictureTimes, PictureTimes + PictureTimeCount);
		snprintf(line + line_length, sizeof(line) - line_length,
			" | from picture to picture half within %.1f, 95%% within %.1f, 99%% within %.1f, the longest %.1f ms",
			PictureTimes[PictureTimeCount / 2], PictureTimes[(PictureTimeCount * 95) / 100],
			PictureTimes[(PictureTimeCount * 99) / 100], PictureTimes[PictureTimeCount - 1]);
	}
	PictureTimeCount = 0;
	// (G88) the passes, for Direct3D11_Take_Pass_Report: GPU ms a read-back frame, main thread ms and draws a frame
	PassReportReady = false;
	if (window.MarkedSamples > 0) {
		const double marked = (double)window.MarkedSamples;
		int at = snprintf(PassReport, sizeof(PassReport), "gpu/cpu ms, draws a frame:");
		for (unsigned pass = 0; pass < DX11_PASS_COUNT && at > 0 && at < (int)sizeof(PassReport) - 64; ++pass) {
			if (window.PassMarks[pass] == 0) {
				continue;
			}
			at += snprintf(PassReport + at, sizeof(PassReport) - at, " %s %.2f/%.2f/%.0f", PASS_NAMES[pass],
				window.PassMs[pass] / marked, window.PassCpuMs[pass] / frames, (double)window.PassDraws[pass] / frames);
		}
		if (at > 0 && at < (int)sizeof(PassReport) - 64) {
			at += snprintf(PassReport + at, sizeof(PassReport) - at, " | world after its last mark %.2f, after the post chain %.2f, the depth brought to the screen %u times",
				window.SceneRestMs / marked, window.UiMs / marked, Backend.Take_Screen_Depths_Brought());
			bool told = false;
			for (unsigned pass = 0; pass < DX11_PASS_COUNT && at > 0 && at < (int)sizeof(PassReport) - 64; ++pass) {
				const unsigned made = Backend.Take_Depth_Resolves(pass);
				if (made != 0) {
					at += snprintf(PassReport + at, sizeof(PassReport) - at, "%s %s %.2f", told ? "," : ", the scene's depths made one a pixel a picture after", PASS_NAMES[pass], made / frames);
					told = true;
				}
			}
		}
		// (G88c) the shadow volumes a frame: dynamic and static, their draws and the merged ones
		unsigned passes = 0, dynamic_volumes = 0, static_volumes = 0, volume_draws = 0, merged_draws = 0;
		unsigned long long dynamic_vertices = 0, dynamic_indices = 0;
		Backend.Take_Volume_Statistics(passes, dynamic_volumes, static_volumes, volume_draws, merged_draws,
			dynamic_vertices, dynamic_indices);
		if (passes > 0 && at > 0 && at < (int)sizeof(PassReport) - 160) {
			snprintf(PassReport + at, sizeof(PassReport) - at,
				" | volumes a frame: %.0f dynamic (%.0f vertices, %.0f indices), %.0f static, %.0f draws, %.1f of them merged",
				dynamic_volumes / frames, (double)dynamic_vertices / frames, (double)dynamic_indices / frames,
				static_volumes / frames, volume_draws / frames, merged_draws / frames);
		}
		PassReportReady = true;
	}
	memset(&GpuWindow, 0, sizeof(GpuWindow));
	GpuWindowStart = now;
	return line;
}

bool Direct3D11_Has_Frame_Wait()
{
	return Active && Device.Has_Frame_Wait();
}

const char * Direct3D11_Constant_Path()
{
	return Active ? Backend.Constant_Path() : "";
}

void Direct3D11_Enable(bool enabled)
{
	Requested = enabled;
}

bool Direct3D11_Is_Enabled()
{
	return Requested;
}

/// (G457) a twin has taken its next buffer
static void source_turned(ID3D11Buffer * from, ID3D11Buffer * to)
{
	Backend.Source_Turned(from, to);
}

void Direct3D11_Time_Driver_Calls(bool on)
{
	DX11DriverCallClass::Timed = on;
}

bool Direct3D11_Take_Driver_Calls(char * text, unsigned size, unsigned pictures)
{
	DX11DriverCallClass::Describe(text, size, pictures);
	return text[0] != 0;
}

bool Direct3D11_Create(HWND window, unsigned width, unsigned height)
{
	if (!Requested || Active) {
		return Active;
	}

	Device.Request_Sample_Count(SamplesRequested);
	if (!Device.Create(window, width, height)) {
		return false;
	}
	if (!Backend.Initialise(&Device)) {
		Device.Release();
		return false;
	}

	Backend.Set_Dump_Directory(DumpDirectory.c_str());
	std::string cache_path = ShaderCacheDirectory;
	if (!cache_path.empty() && cache_path[cache_path.size() - 1] != '\\' && cache_path[cache_path.size() - 1] != '/') {
		cache_path += '\\';
	}
	cache_path += SHADER_CACHE_FILE;
	Backend.Set_Shader_Cache_Path(cache_path.c_str());
	Backend.Load_Shipped_Programs(SHIPPED_SHADER_FILE);
	Backend.Set_Compile_Off_Frame(true);
	if (Device.Get_Sample_Count() > 1 && !Backend.Make_Depth_Resolve()) {
		Device.Drop_Multisampling();
	}

	// The chain is the one thing here that is allowed to fail without taking the backend with it:
	// a machine whose compiler refuses the passes still gets the frame, just not the effect.
	if (Post.Initialise(&Device)) {
		Post.Set_Chain(PostChain, PostChainLength);
	}

	create_gpu_timing();
	DX11BufferTwinClass::Turned = source_turned;		// (G457)
	Active = true;
	return true;
}

void Direct3D11_Release()
{
	if (!Active) {
		return;
	}
	release_gpu_timing();
	Post.Shutdown();
	Device.Set_Scene_View(NULL);
	Backend.Shutdown();
	DX11TwinGathering::Release();		// (G289)
	Direct3D11_Release_Frame_Copies();
	Device.Release();
	Active = false;
}

void Direct3D11_Set_Sample_Count(unsigned samples)
{
	SamplesRequested = samples;
}

unsigned Direct3D11_Sample_Count()
{
	return (Active && Device.Get_Sample_Count() > 1) ? Device.Get_Sample_Count() : 0;
}

bool Direct3D11_Resize(unsigned width, unsigned height)
{
	if (!Active) {
		return false;
	}
	if (Device.Get_Width() == width && Device.Get_Height() == height) {
		return true;
	}
	return Device.Resize(width, height);
}

bool Direct3D11_Is_Active()
{
	return Active;
}

DX11DeviceClass * Direct3D11_Device()
{
	DRAW_WAITING_2D();
	return Active ? &Device : NULL;
}

/* (G489) Which card draws.  Without a driver, or on a card from before 2010, Windows gives its own software drawing without a word, and
	 with no driver at all it even calls its "Basic Render Driver" (maker 1414) hardware; and nothing in the log said which card drew. */
bool Direct3D11_Describe_Card(char * out, size_t size)
{
	if (size == 0) {
		return false;
	}
	out[0] = 0;
	ID3D11Device * device = Active ? Device.Get_Device() : NULL;
	if (device == NULL) {
		return false;
	}
	DXGI_ADAPTER_DESC about;
	memset(&about, 0, sizeof(about));
	IDXGIDevice * dxgi = NULL;
	IDXGIAdapter * card = NULL;
	if (SUCCEEDED(device->QueryInterface(__uuidof(IDXGIDevice), (void **)&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&card))) {
		card->GetDesc(&about);
	}
	if (card != NULL) {
		card->Release();
	}
	if (dxgi != NULL) {
		dxgi->Release();
	}
	const bool software = Device.Is_Software() || about.VendorId == 0x1414;
	snprintf(out, size, "%ls, maker %04X, %u MB of its own%s", about.Description, (unsigned)about.VendorId,
		(unsigned)(about.DedicatedVideoMemory >> 20), software ? ", SOFTWARE" : "");
	return software;
}

DX11BackendClass * Direct3D11_Backend()
{
	DRAW_WAITING_2D();
	return Active ? &Backend : NULL;
}

void Direct3D11_Probe_Describe_Lighting(char * out, size_t size)
{
	if (size == 0) {
		return;
	}
	out[0] = 0;
	if (Active) {
		Backend.Probe_Describe_Lighting(out, size);
	}
}

void Direct3D11_Mirror_Render_State(unsigned state, unsigned value)
{
	if (Active) {
		Backend.Set_Render_State(static_cast<D3DRENDERSTATETYPE>(state), value);
	}
}

void Direct3D11_Mirror_Texture_Stage_State(unsigned stage, unsigned state, unsigned value)
{
	if (Active) {
		Backend.Set_Texture_Stage_State(stage, static_cast<D3DTEXTURESTAGESTATETYPE>(state), value);
	}
}

void Direct3D11_Mirror_Sampler_State(unsigned sampler, unsigned state, unsigned value)
{
	if (Active) {
		Backend.Set_Sampler_State(sampler, static_cast<D3DSAMPLERSTATETYPE>(state), value);
	}
}

void Direct3D11_Mirror_Transform(unsigned transform, const float matrix[16])
{
	if (Active) {
		Backend.Set_Transform(static_cast<D3DTRANSFORMSTATETYPE>(transform), matrix);
	}
}

void Direct3D11_Mirror_Material(const float ambient[4], const float diffuse[4],
	const float specular[4], const float emissive[4], float power)
{
	if (Active) {
		Backend.Set_Material(ambient, diffuse, specular, emissive, power);
	}
}

void Direct3D11_Mirror_Light(unsigned index, unsigned type, const float position[4],
	const float direction[4], const float diffuse[4], const float specular[4],
	const float attenuation[4], const float spot[4], const float ambient[4])
{
	if (Active) {
		Backend.Set_Light(index, type, position, direction, diffuse, specular, attenuation, spot, ambient);
	}
}

void Direct3D11_Mirror_Light_Disabled(unsigned index)
{
	if (Active) {
		Backend.Disable_Light(index);
	}
}

static DX11BufferTwinClass * count_twin(DX11BufferTwinClass * twin, unsigned byte_count)
{
	if (twin != NULL) {
		TwinBuffers++;
		TwinBytes += byte_count;
	}
	return twin;
}

DX11BufferTwinClass * Direct3D11_Twin_Vertex_Buffer(unsigned byte_count, bool dynamic)
{
	if (!Active) {
		return NULL;
	}
	DX11BufferTwinClass * const taken = dynamic ? NULL : DX11TwinRoomClass::Take(Device.Get_Context(), byte_count);		// (G367)
	if (taken != NULL) {
		return count_twin(taken, byte_count);
	}
	return count_twin(
		DX11Twin_Create_Vertex_Buffer(Device.Get_Device(), Device.Get_Context(), byte_count,
			dynamic),
		byte_count);
}

void Direct3D11_Twin_Room(unsigned byte_count)
{
	if (Active && byte_count != 0) {
		DX11TwinRoomClass::Begin(Device.Get_Device(), byte_count);
	} else {
		DX11TwinRoomClass::End();
	}
}

bool Direct3D11_Twins_Adjoin(const DX11BufferTwinClass * first, const DX11BufferTwinClass * next)
{
	return DX11TwinRoomClass::Adjoin(first, next);
}

DX11BufferTwinClass * Direct3D11_Twin_Index_Buffer(unsigned byte_count, bool dynamic)
{
	if (!Active) {
		return NULL;
	}
	return count_twin(
		DX11Twin_Create_Index_Buffer(Device.Get_Device(), Device.Get_Context(), byte_count,
			dynamic),
		byte_count);
}

void Direct3D11_Mark_Surface_Dirty(struct IDirect3DSurface9 * surface)
{
	DRAW_WAITING_2D();
	if (!Active || surface == NULL) {
		return;
	}
	DX11Texture_Mark_Dirty(surface);
}

// Direct3D11_Set_Scene_Stand_In's texture and surface.
static struct IDirect3DBaseTexture9 * SceneStandInTexture = NULL;
static struct IDirect3DSurface9 * SceneStandInSurface = NULL;

void Direct3D11_Note_Texture_Lod_Change()
{
	// counted whether or not this device is active: the answers outlive a switch of it
	DX11Texture_Note_Lod_Change();
}

void Direct3D11_Mirror_Texture(unsigned stage, struct IDirect3DBaseTexture9 * texture)
{
	if (!Active) {
		return;
	}
	ID3D11ShaderResourceView * view = texture == NULL
		? NULL
		: DX11Texture_Mirror(Device.Get_Device(), Device.Get_Context(), texture);
	if (texture != NULL && texture == SceneStandInTexture) {
		Backend.Set_Scene_Stand_In(view);
	}
	Backend.Set_Texture(stage, view);
	Backend.Set_Texture_Missing(stage, texture != NULL && view == NULL);
}

void Direct3D11_Set_Haze_Shroud(struct IDirect3DBaseTexture9 * texture, const float rect[4])
{
	DRAW_WAITING_2D();
	if (!Active) {
		return;
	}
	DX11Post_Set_Haze_Shroud(texture == NULL
		? NULL
		: DX11Texture_Mirror(Device.Get_Device(), Device.Get_Context(), texture), rect);
}

void Direct3D11_Set_Atmosphere(const float horizon[3], const float tint[3], float start, float scale,
	float strength, float ground, float map_width, float map_height, struct IDirect3DBaseTexture9 * sky)
{
	DRAW_WAITING_2D();
	if (!Active) {
		return;
	}
	DX11Post_Set_Atmosphere(horizon, tint, start, scale, strength, ground, map_width, map_height, sky == NULL
		? NULL
		: DX11Texture_Mirror(Device.Get_Device(), Device.Get_Context(), sky));
}

void Direct3D11_Set_Headlights(const float * lights, unsigned count, const float gain[3])
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Headlights(lights, count, gain);
	}
}

void Direct3D11_Set_Blast_Lights(const float * lights, unsigned count)
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Blast_Lights(lights, count);
	}
}

bool Direct3D11_Lights_Per_Pixel()
{
	return Active && Backend.Lights_Per_Pixel();
}

void Direct3D11_Set_Soft_Particles(bool soft)
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Soft_Particles(soft);
	}
}

void Direct3D11_Set_Smoke_Depth_Copied(bool copied)
{
	Backend.Set_Smoke_Depth_Copied(copied);
}

void Direct3D11_Take_Scene_Depth()
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Take_Scene_Depth();
	}
}

void Direct3D11_Allow_Soft_Particles(bool allowed)
{
	DRAW_WAITING_2D();
	Backend.Allow_Soft_Particles(allowed);
}

bool Direct3D11_Begin_Shadow_Map(unsigned size)
{
	return Active ? Backend.Begin_Shadow_Map(size) : false;
}

void Direct3D11_End_Shadow_Map()
{
	if (Active) {
		Backend.End_Shadow_Map();
		stamp_gpu_frame(GPU_SHADOW_END);
	}
}

bool Direct3D11_Shadow_Map_Bound()
{
	return Active ? Backend.Shadow_Map_Bound() : false;
}

void Direct3D11_Set_Shadow_Parameters(float bias, float strength, float widest_radius_in_texels,
	float narrowest_radius_in_texels, float texels_per_unit_of_gap, float units_per_unit_of_depth,
	float sky_fill)
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Shadow_Parameters(bias, strength, widest_radius_in_texels,
			narrowest_radius_in_texels, texels_per_unit_of_gap, units_per_unit_of_depth, sky_fill);
	}
}

bool Direct3D11_Fill_Smoke_Map(const float * casters, unsigned count, float strength)
{
	return Active ? Backend.Fill_Smoke_Map(casters, count, strength) : false;
}

bool Direct3D11_Upload_Shadow_Casters(const float * const * worlds, const unsigned * first_bones,
	unsigned instance_count, const float * const * bones, unsigned bone_count)
{
	return Active && Backend.Upload_Shadow_Casters(worlds, first_bones, instance_count, bones, bone_count);
}

void Direct3D11_Set_Instance_Worlds(const float * const * worlds, unsigned count, const float * looks)
{
	// The instances' products go to the job system's helpers, which only this side of the backend sees.
	Backend.Set_Parallel_For(SortingRendererClass::Parallel_For);
	Backend.Set_Instance_Worlds(worlds, count, looks);
}

// (G308) see dx11runtime.h
DX11DrawerClass * Direct3D11_Drawer()
{
	return Active ? &Backend.Drawer : NULL;
}

int Direct3D11_Drawer_Shelve(ID3D11ShaderResourceView * view, int place)
{
	return Active ? Backend.Drawer.Shelve(Device.Get_Device(), Device.Get_Context(), view, place) : -1;
}

// (G336) see dx11runtime.h
bool Direct3D11_Pool_Plain()
{
	return Active && Backend.Pool_Plain();
}

bool Direct3D11_Pool_Resolves()
{
	return Active && Backend.Pool_Resolves();
}

unsigned Direct3D11_Pool_Refused()
{
	return Backend.PoolRefused;
}

void Direct3D11_Set_Pool_Draw(bool on)
{
	Backend.Set_Pool_Draw(on);
}

unsigned * Direct3D11_Open_Pool(bool rows, unsigned count)
{
	return Active ? Backend.Drawer.Open_Pool(Device.Get_Device(), Device.Get_Context(), rows, count) : NULL;
}

void Direct3D11_Close_Pool(bool rows)
{
	if (Active) {
		Backend.Drawer.Close_Pool(Device.Get_Context(), rows);
	}
}

void Direct3D11_Bind_Pool(const unsigned * shelves, unsigned count)
{
	if (Active) {
		Backend.Bind_Pool(shelves, count);
	}
}

unsigned Direct3D11_Drawer_Generation()
{
	return Backend.Drawer.Generation();
}

bool Direct3D11_Open_Begun_Pool(unsigned corners, unsigned corner_bytes, unsigned rows, DX11BegunRoom & room)		// (G412)
{
	static_assert(sizeof(DX11BegunRoom) == sizeof(DX11DrawerClass::BegunRoom), "the same room");
	return Active && Backend.Drawer.Open_Begun(Device.Get_Device(), Device.Get_Context(), corners, corner_bytes, rows,
		reinterpret_cast<DX11DrawerClass::BegunRoom &>(room));
}

void Direct3D11_Close_Begun_Pool()
{
	if (Active) {
		Backend.Drawer.Close_Begun(Device.Get_Context());
	}
}

unsigned * Direct3D11_Open_Begun_Indices(unsigned count)
{
	return Active ? Backend.Drawer.Open_Begun_Indices(Device.Get_Device(), Device.Get_Context(), count) : NULL;
}

void Direct3D11_Close_Begun_Indices()
{
	if (Active) {
		Backend.Drawer.Close_Begun_Indices(Device.Get_Context());
	}
}

bool Direct3D11_Draw_Begun_Pool(unsigned index_count, unsigned corner_bytes, const unsigned * shelves, unsigned count)
{
	return Active && Backend.Draw_Begun_Pool(index_count, corner_bytes, shelves, count);
}

extern void DX11Backend_Pool_Place_Rows(const float world[16], const float view[16], const float projection[16], float rows[48]);
void Direct3D11_Pool_Place_Rows(const float world[16], const float view[16], const float projection[16], float rows[48])
{
	DX11Backend_Pool_Place_Rows(world, view, projection, rows);
}

void Direct3D11_Drawer_Expect(unsigned vertices)
{
	Backend.Drawer.Expect(vertices);
}

bool Direct3D11_Drawer_Store(unsigned format, unsigned stride, const unsigned char * vertices, unsigned vertex_total,
	const unsigned short * indices, unsigned index_count, bool strip, const unsigned short * bones, unsigned & first_corner, unsigned & corners,
	unsigned & base_vertex)
{
	DX11DrawerClass::Piece piece;
	if (!Active || !Backend.Drawer.Store(Device.Get_Device(), Device.Get_Context(), format, stride, vertices, vertex_total, indices, index_count,
			strip, bones, piece)) {
		return false;
	}
	first_corner = piece.FirstCorner;
	corners = piece.Corners;
	base_vertex = piece.BaseVertex;
	return true;
}

int Direct3D11_Drawer_Material(const float values[17])
{
	return Active ? Backend.Drawer.Material(Device.Get_Device(), Device.Get_Context(), values) : -1;
}

bool Direct3D11_Drawer_Open(unsigned places, unsigned clusters, unsigned tasks, unsigned lights, DX11DrawerRoom & room)
{
	static_assert(sizeof(DX11DrawerRoom) == sizeof(DX11DrawerClass::Room), "the same room");
	if (Active) {
		Backend.Let_Go_Of_Pulled_Views();
	}
	return Active && Backend.Drawer.Open(Device.Get_Device(), Device.Get_Context(), places, clusters, tasks, lights,
		reinterpret_cast<DX11DrawerClass::Room &>(room));
}

void Direct3D11_Drawer_Close()
{
	if (Active) {
		Backend.Drawer.Close(Device.Get_Context());
	}
}

bool Direct3D11_Draw_Pulled(unsigned first_cluster, unsigned clusters, const unsigned shelves[2], unsigned stages, bool look)
{
	return Active && Backend.Draw_Pulled(first_cluster, clusters, shelves, stages, look);
}

bool Direct3D11_Draw_Pulled_Again(unsigned first_cluster, unsigned clusters)
{
	return Active && Backend.Draw_Pulled_Again(first_cluster, clusters);
}

bool Direct3D11_Draw_Pulled_Like(unsigned first_cluster, unsigned clusters, const unsigned shelves[2], unsigned stages)
{
	return Active && Backend.Draw_Pulled_Like(first_cluster, clusters, shelves, stages);
}

const float * Direct3D11_Drawer_Projection()
{
	return Backend.Get_Projection();
}

void DX11Backend_Place_Rows(const float * world_rows, const float * view, const float * projection, float * target);
void DX11Backend_Light_Rows(const float position[4], const float direction[4], const float diffuse[4], const float specular[4],
	const float attenuation[4], const float spot[4], const float ambient[4], const float * view, float * rows);

void Direct3D11_Drawer_Place_Rows(const float * world_rows, const float * view, const float * projection, float * target)
{
	DX11Backend_Place_Rows(world_rows, view, projection, target);
}

void Direct3D11_Drawer_Light_Rows(const float position[4], const float direction[4], const float diffuse[4], const float specular[4],
	const float attenuation[4], const float spot[4], const float ambient[4], const float * view, float * rows)
{
	DX11Backend_Light_Rows(position, direction, diffuse, specular, attenuation, spot, ambient, view, rows);
}

bool Direct3D11_Draw_Indexed_Instanced(unsigned index_count, unsigned start_index, unsigned base_vertex,
	bool strip, unsigned first_instance, unsigned instance_count, bool look)
{
	return Active && Backend.Draw_Indexed_Instanced(index_count, start_index, base_vertex, strip,
		first_instance, instance_count, look);
}

bool Direct3D11_Draw_Indexed_Instanced_Again(unsigned index_count, unsigned start_index, unsigned base_vertex,
	bool strip, unsigned first_instance, unsigned instance_count)
{
	return Active && Backend.Draw_Indexed_Instanced_Again(index_count, start_index, base_vertex, strip,
		first_instance, instance_count);
}

void Direct3D11_Take_Instance_Statistics(double & milliseconds, unsigned & uploads)
{
	Backend.Take_Instance_Statistics(milliseconds, uploads);
}

bool Direct3D11_Prepare_Stencil_Volumes(const DX11StencilVolume * volumes, unsigned count)
{
	if (!Active) {
		return false;
	}
	static std::vector<DX11BackendClass::StencilVolume> backend_volumes;
	backend_volumes.resize(count);
	for (unsigned index = 0; index < count; ++index) {
		const DX11StencilVolume & volume = volumes[index];
		DX11BackendClass::StencilVolume & backend_volume = backend_volumes[index];
		backend_volume.DynamicVertices = volume.DynamicVertices;
		backend_volume.DynamicIndices = volume.DynamicIndices;
		backend_volume.Vertices = (volume.Vertices != NULL) ? volume.Vertices->Buffer() : NULL;
		backend_volume.Indices = (volume.Indices != NULL) ? volume.Indices->Buffer() : NULL;
		backend_volume.Stride = volume.Stride;
		backend_volume.VertexCount = volume.VertexCount;
		backend_volume.BaseVertex = volume.BaseVertex;
		backend_volume.StartIndex = volume.StartIndex;
		backend_volume.IndexCount = volume.IndexCount;
		backend_volume.World = volume.World;
		/* (G88d) a static volume's vertices and indices as its buffers hold them: each twin keeps the bytes it uploads
			 (its mirror), so the merged draw can lay the volume out with the dynamic ones */
		backend_volume.StaticVertices = NULL;
		backend_volume.StaticIndices = NULL;
		if (volume.DynamicVertices == NULL && volume.Vertices != NULL && volume.Indices != NULL && volume.Stride != 0) {
			const unsigned char * const vertex_bytes = volume.Vertices->Mirror();
			const unsigned char * const index_bytes = volume.Indices->Mirror();
			const unsigned long long vertex_end = (unsigned long long)(volume.BaseVertex + volume.VertexCount) * volume.Stride;
			const unsigned long long index_end = (unsigned long long)(volume.StartIndex + volume.IndexCount) * sizeof(unsigned short);
			if (vertex_bytes != NULL && index_bytes != NULL && vertex_end <= volume.Vertices->Byte_Count()
					&& index_end <= volume.Indices->Byte_Count()) {
				backend_volume.StaticVertices = vertex_bytes + (size_t)volume.BaseVertex * volume.Stride;
				backend_volume.StaticIndices = (const unsigned short *)(index_bytes + (size_t)volume.StartIndex * sizeof(unsigned short));
			}
		}
	}
	// The copies and the products go to the job system's helpers, which only this side sees.
	Backend.Set_Parallel_For(SortingRendererClass::Parallel_For);
	return Backend.Prepare_Stencil_Volumes(count != 0 ? &backend_volumes[0] : NULL, count);
}

bool Direct3D11_Draw_Stencil_Volumes(const unsigned * order, unsigned count)
{
	return Active && Backend.Draw_Stencil_Volumes(order, count);
}

bool Direct3D11_Upload_Sun_Shape(const DX11ShadowSkinVertex * vertices, unsigned vertex_count, const unsigned * indices,
	unsigned index_count, unsigned & first_vertex, unsigned & first_index)
{
	static_assert(sizeof(DX11ShadowSkinVertex) == sizeof(DX11BackendClass::ShadowSkinVertex), "one layout on both sides");
	return Active && Backend.Upload_Sun_Shape(reinterpret_cast<const DX11BackendClass::ShadowSkinVertex *>(vertices), vertex_count,
		indices, index_count, first_vertex, first_index);
}

void Direct3D11_Forget_Sun_Shapes()
{
	Backend.Forget_Sun_Shapes();
}

unsigned Direct3D11_Sun_Shapes_Generation()
{
	return Backend.Sun_Shapes_Generation();
}

float * Direct3D11_Open_Sun_Blocks(unsigned block_count, unsigned & room)
{
	return Active ? Backend.Open_Sun_Blocks(block_count, room) : NULL;
}

void Direct3D11_Close_Sun_Blocks()
{
	Backend.Close_Sun_Blocks();
}

void Direct3D11_Gather_Uploads()
{
	if (Active) {
		DX11TwinGathering::Gather();
	}
}

void Direct3D11_Send_Uploads()
{
	DX11TwinGathering::Send(Device.Get_Device(), Device.Get_Context(), Backend.Parallel_For());
}

bool Direct3D11_Draw_Sun_Map(const DX11SunPicture & picture)
{
	static_assert(sizeof(DX11SunShapeRun) == sizeof(DX11BackendClass::SunShapeRun) && sizeof(DX11SunAim) == sizeof(DX11BackendClass::SunAim)
		&& (int)DX11_SUN_AIMS == (int)DX11BackendClass::SUN_AIMS, "one layout on both sides");
	return Active && Backend.Draw_Sun_Map(picture.MapWidth, picture.MapHeight,
		reinterpret_cast<const DX11BackendClass::SunAim *>(picture.Aims), picture.AimCount, picture.Blocks, picture.BlockCount, picture.Places,
		picture.PlaceCount, reinterpret_cast<const DX11BackendClass::SunShapeRun *>(picture.Runs));
}

bool Direct3D11_Shade_From_Sun_Map(const float colour[4], unsigned taps, unsigned test_way)
{
	return Active && Backend.Shade_From_Sun_Map(colour, taps, test_way);
}

void Direct3D11_Set_Sun_Squares(const unsigned char * marks, unsigned columns, unsigned rows, unsigned side, unsigned width, unsigned height)
{
	if (Active) {
		Backend.Set_Sun_Squares(marks, columns, rows, side, width, height);
	}
}

void Direct3D11_Set_Volume_Count(unsigned mode)
{
	Backend.Set_Volume_Count(mode);
}

void Direct3D11_Set_Volume_Merge(unsigned mode)
{
	Backend.Set_Volume_Merge(mode);
}

bool Direct3D11_Draw_Outline_Fills(const unsigned * palette, const float (*rects)[4], unsigned count)
{
	DRAW_WAITING_2D();
	return Active && Backend.Draw_Outline_Fills(palette, rects, count);
}

static_assert(sizeof(DX11RunPacket) == DX11BackendClass::RUN_PACKET_BYTES, "the run packet's storage");

void Direct3D11_Arm_Run_Capture(DX11RunPacket & packet, unsigned run_first_index)
{
	if (Active) {
		Backend.Arm_Run_Capture(packet.Storage, run_first_index);
	}
}

bool Direct3D11_Disarm_Run_Capture()
{
	return Active && Backend.Disarm_Run_Capture();
}

bool Direct3D11_Draw_Run_Packet(const DX11RunPacket & packet, unsigned index_count, unsigned run_first_index)
{
	return Active && Backend.Draw_Run_Packet(packet.Storage, index_count, run_first_index);
}

void Direct3D11_Arm_Run_Capture_Dry(DX11RunPacket & packet, unsigned run_first_index)
{
	if (Active) {
		Backend.Arm_Run_Capture_Dry(packet.Storage, run_first_index);
	}
}

bool Direct3D11_Draw_Instanced_Like(DX11RunPacket & packet, ID3D11ShaderResourceView * const * views, unsigned view_count,
	unsigned index_count, unsigned start_index, unsigned base_vertex, bool strip, unsigned first_instance, unsigned instance_count)
{
	return Active && Backend.Draw_Instanced_Like(packet.Storage, views, view_count, index_count, start_index, base_vertex, strip,
		first_instance, instance_count);
}

ID3D11ShaderResourceView * Direct3D11_Kept_View(IDirect3DBaseTexture9 * texture, unsigned long long * written)
{
	return (Active && texture != NULL && texture != SceneStandInTexture)
		? DX11Texture_Kept_View(Device.Get_Device(), Device.Get_Context(), texture, written) : NULL;
}

unsigned long long Direct3D11_Drawer_Stamp()
{
	return DX11Texture_Written_Stamp();
}

unsigned long long Direct3D11_Kept_View_Stamp()
{
	return DX11Texture_Kept_Stamp();
}

unsigned Direct3D11_Compare_Like(const DX11RunPacket & packet, ID3D11ShaderResourceView * const * views, unsigned view_count,
	const DX11RunPacket & whole)
{
	return Active ? Backend.Compare_Like(packet.Storage, views, view_count, whole.Storage) : 0;
}

static_assert(sizeof(DX11PacketRun) == sizeof(DX11BackendClass::PacketRun), "a packet run's layout");
static_assert(offsetof(DX11PacketRun, IndexCount) == offsetof(DX11BackendClass::PacketRun, IndexCount), "a packet run's layout");
static_assert(offsetof(DX11PacketRun, FirstIndex) == offsetof(DX11BackendClass::PacketRun, FirstIndex), "a packet run's layout");

bool Direct3D11_Draw_Packet_Runs_Deferred(const DX11PacketRun * runs, unsigned count, unsigned segments)
{
	if (!Active) {
		return false;
	}
	// The lists are recorded on the job system's helpers, which only this side of the backend sees.
	Backend.Set_Parallel_For(SortingRendererClass::Parallel_For);
	// DX11PacketRun's Packet points at a DX11RunPacket, whose Storage is the backend's packet.
	return Backend.Draw_Packet_Runs_Deferred(reinterpret_cast<const DX11BackendClass::PacketRun *>(runs), count, segments);
}

void Direct3D11_Take_Deferred_Statistics(unsigned & runs, unsigned & lists)
{
	Backend.Take_Deferred_Statistics(runs, lists);
}

const char * Direct3D11_Deferred_Path()
{
	return Backend.Deferred_Path();
}

bool Direct3D11_Upload_Shadow_Skin(const DX11ShadowSkinVertex * vertices, unsigned count,
	unsigned & first_vertex)
{
	return Active && Backend.Upload_Shadow_Skin(
		reinterpret_cast<const DX11BackendClass::ShadowSkinVertex *>(vertices), count, first_vertex);
}

unsigned Direct3D11_Shadow_Skin_Generation()
{
	return Backend.Shadow_Skin_Generation();
}

bool Direct3D11_Draw_Shadow_Casters(const DX11ShadowCasterRun * runs, unsigned run_count)
{
	if (!Active) {
		return false;
	}
	static std::vector<DX11BackendClass::ShadowCasterRun> backend_runs;
	backend_runs.resize(run_count);
	for (unsigned index = 0; index < run_count; ++index) {
		const DX11ShadowCasterRun & run = runs[index];
		DX11BackendClass::ShadowCasterRun & backend_run = backend_runs[index];
		backend_run.Kind = static_cast<DX11BackendClass::ShadowCasterKind>(run.Kind);
		backend_run.Vertices = (run.Vertices != NULL) ? run.Vertices->Buffer() : NULL;
		backend_run.Stride = run.Stride;
		backend_run.TextureOffset = run.TextureOffset;
		backend_run.Indices = run.Indices->Buffer();
		backend_run.StartIndex = run.StartIndex;
		backend_run.IndexCount = run.IndexCount;
		backend_run.BaseVertex = run.BaseVertex;
		backend_run.Strip = run.Strip;
		backend_run.CullMode = run.CullMode;
		backend_run.DepthFunction = run.DepthFunction;
		backend_run.FirstInstance = run.FirstInstance;
		backend_run.InstanceCount = run.InstanceCount;
	}
	return Backend.Draw_Shadow_Casters(run_count ? &backend_runs[0] : NULL, run_count);
}

void Direct3D11_Set_Scene_View(const float view[16])
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Scene_View(view);
	}
}

void Direct3D11_Set_Smoke_Glow(bool glow)
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Smoke_Glow(glow);
	}
}

void Direct3D11_Set_Fire_Look(bool fire)
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Fire_Look(fire);
	}
}

void Direct3D11_Set_Heat_Splats(const float * splats, unsigned count)
{
	if (!Active) {
		return;
	}
	// Called every particle pass while the switch is on, fires or none, so the programs are made on
	// the first one (the shell map, a match's first frame) and through the cache.
	if (Post.Wants_Heat_Haze_Programs()) {
		for (unsigned index = 0; index < DX11PostProcessClass::HEAT_HAZE_PROGRAMS; ++index) {
			std::vector<unsigned char> code;
			if (Backend.Compile_Program(Post.Heat_Haze_Program_Source(index), "dx11heat",
					Post.Heat_Haze_Program_Profile(index), code) && !code.empty()) {
				Post.Load_Heat_Haze_Program(index, &code[0], code.size());
			} else {
				Post.Load_Heat_Haze_Program(index, NULL, 0);
			}
		}
	}
	Post.Set_Heat_Splats(splats, count);
}

void Direct3D11_Set_Emissive(bool emissive)
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Emissive(emissive);
	}
}

void Direct3D11_Set_Team_Glow(bool glow)
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Team_Glow(glow);
	}
}

void Direct3D11_Set_Hemi_Ambient(bool hemi)
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Hemi_Ambient(hemi);
	}
}

static bool DrawEffectsAllowed = true;

void Direct3D11_Set_Draw_Effect(unsigned effect, const float parameters[4])
{
	DRAW_WAITING_2D();
	if (Active && DrawEffectsAllowed) {
		Backend.Set_Draw_Effect(effect, parameters);
	}
}

bool Direct3D11_Draw_Effects()
{
	return Active && DrawEffectsAllowed;
}

bool Direct3D11_Takes_Draw_Effect(unsigned effect)
{
	return Active && DrawEffectsAllowed && Backend.Takes_Draw_Effect(effect);
}

unsigned Direct3D11_Requested_Draw_Effect(float parameters[4])
{
	if (Active && DrawEffectsAllowed) {
		return Backend.Requested_Draw_Effect(parameters);
	}
	parameters[0] = parameters[1] = parameters[2] = parameters[3] = 0.0f;
	return 0;
}

// The haze's program, from the backend's cache or compiled the first time it is wanted.
static bool haze_program_ready(bool samples)
{
	if (Post.Wants_Haze_Program(samples)) {
		std::vector<unsigned char> code;
		// the samples' own is a program of a later kind: an unsized multisampled texture is not one of ps_4_0's
		if ((samples ? Backend.Compile_Program(Post.Haze_Program_Source(true), "dx11hazesamples", "ps_5_0", code)
				: Backend.Compile_Pixel_Program(Post.Haze_Program_Source(false), "dx11haze", code)) && !code.empty()) {
			Post.Load_Haze_Program(&code[0], code.size(), samples);
		} else {
			Post.Load_Haze_Program(NULL, 0, samples);
		}
	}
	return Post.Has_Haze_Program(samples);
}

void Direct3D11_Occlude_Scene()
{
	DRAW_WAITING_2D();
	if (!Active || !Backend.Draws_Into_Scene()) {
		return;
	}
	/* (G338) The depths of a multisampled scene were made one a pixel here for what covers the world, in every picture and also when nothing
		 did: at 5120 by 1440 and eight samples .8 of the card's 3.6 milliseconds a picture, at twice the size and four 1.1 of 5.8.  Who
		 reads them later makes them himself (Resolve_Scene_Depth). */
	if (!Post.Covers_World() && !Post.Has_Heat_Splats() && (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_DEPTHS) == 0) {
		return;
	}
	float world_from_clip[16];
	/* (G343) The Warm Light's haze is all there is over the world in most pictures, and it read depths made one a pixel for it alone.  It
		 takes the samples' own, the same first one of each pixel, and nobody makes any. */
	if ((TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_DEPTHS) == 0 && Post.Only_Hazes() && Device.Scene_Is_Multisampled()
			&& Device.Get_Multisampled_Depth_Texture() != NULL && haze_program_ready(true)) {
		if (Backend.Scene_World_From_Clip(world_from_clip)
				&& Post.Haze_Scene(NULL, world_from_clip, Device.Get_Multisampled_Depth_Texture())) {
			Backend.Resume_Scene();
		}
		return;
	}
	Backend.Resolve_Scene_Depth();
	bool drew = Post.Occlude_Scene(Device.Get_Depth_Texture());
	// The prototype ground haze goes on at the same moment, over the occlusion and under the fire.
	haze_program_ready(false);
	if (Backend.Scene_World_From_Clip(world_from_clip)) {
		drew = Post.Haze_Scene(Device.Get_Depth_Texture(), world_from_clip) || drew;
		drew = Post.Atmosphere_Scene(Device.Get_Depth_Texture(), world_from_clip) || drew;
	}
	if (drew) {
		Backend.Resume_Scene();
	}
}

void Direct3D11_Ground_Is_One_Picture(bool one)
{
	Backend.Set_One_Picture(one);
}

void Direct3D11_Ground_Lays_Shore(bool shore)
{
	Backend.Set_Ground_Shore(shore);
}

void Direct3D11_Atmosphere_Sky()
{
	DRAW_WAITING_2D();
	if (!Active || !DrawEffectsAllowed || !Backend.Draws_Into_Scene()) {
		return;
	}
	if (Post.Wants_Atmosphere_Programs()) {
		for (unsigned index = 0; index < DX11PostProcessClass::ATMOSPHERE_PROGRAMS; ++index) {
			std::vector<unsigned char> code;
			if (Backend.Compile_Pixel_Program(Post.Atmosphere_Program_Source(index), "dx11atmosphere", code) && !code.empty()) {
				Post.Load_Atmosphere_Program(index, &code[0], code.size());
			} else {
				Post.Load_Atmosphere_Program(index, NULL, 0);
			}
		}
	}
	float world_from_clip[16];
	if (Backend.Scene_World_From_Clip(world_from_clip) && Post.Sky_Scene(world_from_clip)) {
		Backend.Resume_Scene();
	}
}

void Direct3D11_Ambient_Occlusion()
{
	DRAW_WAITING_2D();
	if (!Active || !DrawEffectsAllowed || !Backend.Draws_Into_Scene()) {
		return;
	}
	if (Post.Wants_World_Ao_Programs()) {
		for (unsigned index = 0; index < DX11PostProcessClass::WORLD_AO_PROGRAMS; ++index) {
			std::vector<unsigned char> code;
			if (Backend.Compile_Pixel_Program(Post.World_Ao_Program_Source(index), "dx11worldao", code) && !code.empty()) {
				Post.Load_World_Ao_Program(index, &code[0], code.size());
			} else {
				Post.Load_World_Ao_Program(index, NULL, 0);
			}
		}
	}
	float world_from_clip[16];
	if (!Backend.Scene_World_From_Clip(world_from_clip)) {
		return;
	}
	Backend.Resolve_Scene_Depth();
	float projection_x = 0.0f;
	float projection_y = 0.0f;
	Backend.Scene_Projection_Scale(projection_x, projection_y);
	if (Post.World_Occlude_Scene(Device.Get_Depth_Texture(), world_from_clip, projection_x, projection_y)) {
		Backend.Resume_Scene();
	}
}

void Direct3D11_Allow_Draw_Effects(bool allowed)
{
	DRAW_WAITING_2D();
	DrawEffectsAllowed = allowed;
}

void Direct3D11_Set_Glow_Draw(bool glow)
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Set_Glow_Draw(glow);
	}
}

void Direct3D11_Set_Scene_Stand_In(struct IDirect3DBaseTexture9 * texture,
	struct IDirect3DSurface9 * surface)
{
	DRAW_WAITING_2D();
	SceneStandInTexture = texture;
	SceneStandInSurface = surface;
	if (Active && texture == NULL) {
		Backend.Set_Scene_Stand_In(NULL);
	}
}

void Direct3D11_Clear_Shadow_Parameters()
{
	DRAW_WAITING_2D();
	if (Active) {
		Backend.Clear_Shadow_Parameters();
	}
}

std::string Direct3D11_Shadow_Map_Report()
{
	return Active ? Backend.Shadow_Map_Report() : std::string("no Direct3D 11 backend");
}

void Direct3D11_Mirror_Render_Target(struct IDirect3DSurface9 * surface)
{
	DRAW_WAITING_2D();
	if (!Active) {
		return;
	}
	// The scene's stand-in is not drawn into here: the scene stays where the gain and the bloom are.
	Backend.Set_Render_Target((surface != NULL && surface == SceneStandInSurface)
		? NULL
		: DX11Texture_Target(Device.Get_Device(), Device.Get_Context(), surface));
}

void Direct3D11_Mirror_Surface_Copy(struct IDirect3DSurface9 * destination,
	struct IDirect3DSurface9 * source, const struct tagRECT * source_rectangle,
	const struct tagPOINT * destination_point)
{
	DRAW_WAITING_2D();
	if (!Active) {
		return;
	}
	DX11Texture_Update(Device.Get_Device(), Device.Get_Context(), destination, source,
		source_rectangle, destination_point);
}

bool Direct3D11_Write_Texture_Rows(struct IDirect3DBaseTexture9 * texture, unsigned left, unsigned top,
	unsigned width, unsigned height, const void * rows, unsigned pitch)
{
	DRAW_WAITING_2D();
	if (!Active || texture == NULL || rows == NULL || width == 0 || height == 0) {
		return false;
	}
	ID3D11ShaderResourceView * view = DX11Texture_Mirror(Device.Get_Device(), Device.Get_Context(), texture);
	if (view == NULL) {
		return false;
	}
	ID3D11Resource * resource = NULL;
	view->GetResource(&resource);
	if (resource == NULL) {
		return false;
	}
	D3D11_BOX box;
	box.left = left;
	box.top = top;
	box.front = 0;
	box.right = left + width;
	box.bottom = top + height;
	box.back = 1;
	Device.Get_Context()->UpdateSubresource(resource, 0, &box, rows, pitch, 0);
	resource->Release();
	return true;
}

void Direct3D11_Texture_Statistics(unsigned & textures_made, unsigned & textures_reused,
	unsigned & textures_refused)
{
	DX11Texture_Statistics(textures_made, textures_reused, textures_refused);
}

const char * Direct3D11_Texture_First_Refusal()
{
	return DX11Texture_First_Refusal();
}

unsigned Direct3D11_Texture_Note_Count()
{
	return DX11Texture_Note_Count();
}

const char * Direct3D11_Texture_Note(unsigned index)
{
	return DX11Texture_Note(index);
}

unsigned Direct3D11_Texture_Copy_Shape_Count()
{
	return DX11Texture_Copy_Shape_Count();
}

const char * Direct3D11_Texture_Copy_Shape(unsigned index)
{
	return DX11Texture_Copy_Shape(index);
}

void Direct3D11_Set_Shader_Cache_Directory(const char * directory)
{
	ShaderCacheDirectory = (directory == NULL) ? "" : directory;
}

void Direct3D11_Dump_Programs_To(const char * directory)
{
	DumpDirectory = directory == NULL ? "" : directory;
	if (Active) {
		Backend.Set_Dump_Directory(DumpDirectory.c_str());
	}
}

void Direct3D11_Present_Enable(bool enabled)
{
	PresentRequested = enabled;
}

void Direct3D11_Set_VSync(bool enabled)
{
	VSyncRequested = enabled;
}

bool Direct3D11_Present_Is_Enabled()
{
	return PresentRequested && Active;
}

bool Direct3D11_Can_Tear()
{
	return Active && Device.Can_Tear();
}

bool Direct3D11_Post_Chain(const char * chain)
{
	const bool understood = DX11Post_Parse_Chain(chain, PostChain, PostChainLength);
	if (Active) {
		Post.Set_Chain(PostChain, PostChainLength);
	}
	return understood;
}

const char * Direct3D11_Post_Diagnostic()
{
	return Active ? Post.Diagnostic_Line() : "post-process off";
}

void Direct3D11_Set_Render_Scale(unsigned percent)
{
	DRAW_WAITING_2D();
	DX11Post_Set_Render_Scale(percent);
}


unsigned Direct3D11_Render_Scale()
{
	return Active ? Post.Scene_Scale_Percent() : 100;
}

// Whatever put the frame in front of the player, the swap chain is where everything after it has to
// be drawn.  Rebinding through the backend rather than by hand is what gets the depth buffer and the
// scene's own viewport offset back at the same time.
static void take_the_frame_to_the_screen()
{
	Device.Set_Scene_View(NULL);
	Backend.Set_Additive_Gain(1.0f);	// eight bits from here on: a boosted interface draw would only clip
	Backend.Begin_Scene();
}

static bool DepthToScreenAsBefore = false;		///< (G306) a test run's

// The chain binds its own shaders, states and views on the context the backend's draws use.
void Direct3D11_Finish_Scene()
{
	DRAW_WAITING_2D();
	if (Active) {
		stamp_gpu_frame(GPU_SCENE_END);
		if (DepthToScreenAsBefore || Post.Reads_Depth()) {
			// The chain's occlusion and whatever tests against the depth over the interface read it
			// single-sampled.
			Backend.Resolve_Scene_Depth();
			// and with the render scale up, at the back buffer's size as well (2026-11-23)
			Backend.Downsample_Scene_Depth();
		} else {
			Backend.Owe_Screen_Depth();		// (G306)
		}
		// -heathaze bends the finished world in its own target before the chain reads it.  With no
		// splats set (the switch off) it returns before touching anything.
		if (Post.Has_Heat_Splats()) {
			Backend.Resolve_Scene_Depth();		// (G338)
		}
		Post.Heat_Haze_Scene(Device.Get_Depth_Texture());
	}
	if (Active && Post.Run_Chain()) {
		take_the_frame_to_the_screen();
	}
	Backend.Forget_Bindings();
	if (Active) {
		Direct3D11_Mark_Pass(DX11_PASS_POST);		// (G88) the post chain's end
	}
}

const unsigned long long * Direct3D11_Screen_Depth_Asker(unsigned index)
{
	return Active ? Backend.Screen_Depth_Asker(index) : NULL;
}

void Direct3D11_Test_Scene_Way(unsigned samples, unsigned as_before)
{
	DX11Post_Set_Scaled_Samples(samples);
	DX11Post_Set_Straight_As_Before((as_before & 1) != 0);
	DepthToScreenAsBefore = (as_before & 2) != 0;
}

void Direct3D11_Finish_Frame()
{
	DRAW_WAITING_2D();
	if (Active && Post.Copy_Through()) {
		take_the_frame_to_the_screen();
	}
	Backend.Forget_Bindings();
}

void Direct3D11_Begin_Scene()
{
	DRAW_WAITING_2D();
	if (Active) {
		// A frame draws the water's reflection and then itself, a Begin_Scene each, and only the
		// first of them is the top of the frame.
		if (!FrameOpen) {
			begin_frame();
			WW3D_PICTURE_MARK( "dx11: gpu clock" );
			Post.Open_Frame();
			WW3D_PICTURE_MARK( "dx11: post open" );
			Backend.Open_Frame();
			WW3D_PICTURE_MARK( "dx11: backend open" );
		}
		// Before the backend binds anything: the scene goes wherever this says it goes, and a frame
		// that asked for a chain and could not have one falls back to the swap chain here rather
		// than half way through.
		Post.Begin_Frame();
		Backend.Forget_Owed_Depth();		// (G306) another scene: a second view's, or the next picture's
		WW3D_PICTURE_MARK( "dx11: post begin" );
		ID3D11RenderTargetView * scene = Post.Scene_View();
		// with the render scale up, at its size over the device's depth at the same size
		Device.Set_Scene_View(scene, scene != NULL && Post.Scene_Is_Scaled());
		// The Glow option's boost needs the half float scene: in eight bits it would only clip.
		Backend.Set_Additive_Gain((scene != NULL && Post.Scene_Is_Float())
			? DX11Post_Additive_Gain() : 1.0f);
		Backend.Begin_Scene();
	}
}

void Direct3D11_Mirror_Clear(bool colour, bool depth, float red, float green, float blue,
	float alpha)
{
	DRAW_WAITING_2D();
	if (Active) {
		const float value[4] = { red, green, blue, alpha };
		Backend.Clear(colour, depth, value);
	}
}

// A texture the CPU can read that the back buffer copies into whole.
static D3D11_TEXTURE2D_DESC staging_description_of(ID3D11Resource * back_buffer)
{
	D3D11_TEXTURE2D_DESC description;
	((ID3D11Texture2D *)back_buffer)->GetDesc(&description);
	description.Usage = D3D11_USAGE_STAGING;
	description.BindFlags = 0;
	description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	description.MiscFlags = 0;
	// A multisampled back buffer cannot be copied into a single-sample staging texture, and this
	// swap chain never asks for one, so the copy is the whole of it.
	description.SampleDesc.Count = 1;
	description.SampleDesc.Quality = 0;
	return description;
}

unsigned char * Direct3D11_Capture_Back_Buffer(unsigned & width, unsigned & height,
	unsigned & pitch)
{
	DRAW_WAITING_2D();
	width = 0;
	height = 0;
	pitch = 0;
	if (!Active || Device.Get_Back_Buffer_View() == NULL) {
		return NULL;
	}

	// A screenshot is of what the player sees, so the chain runs first.  The present path asks for
	// the same thing a moment later and gets it for nothing, because the second Resolve of a frame
	// does not run.
	Direct3D11_Finish_Frame();

	ID3D11Resource * back_buffer = NULL;
	Device.Get_Back_Buffer_View()->GetResource(&back_buffer);

	const D3D11_TEXTURE2D_DESC description = staging_description_of(back_buffer);
	ID3D11Texture2D * staging = NULL;
	if (FAILED(Device.Get_Device()->CreateTexture2D(&description, NULL, &staging))) {
		back_buffer->Release();
		return NULL;
	}

	Device.Get_Context()->CopyResource(staging, back_buffer);

	D3D11_MAPPED_SUBRESOURCE mapped;
	unsigned char * pixels = NULL;
	if (SUCCEEDED(Device.Get_Context()->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
		width = description.Width;
		height = description.Height;
		pitch = description.Width * 4;
		pixels = new unsigned char[pitch * height];
		for (unsigned row = 0; row < height; ++row) {
			memcpy(pixels + row * pitch,
				(const unsigned char *)mapped.pData + row * mapped.RowPitch, pitch);
		}
		Device.Get_Context()->Unmap(staging, 0);
	}

	staging->Release();
	back_buffer->Release();
	return pixels;
}

void Direct3D11_Release_Capture(unsigned char * pixels)
{
	delete [] pixels;
}

static ID3D11Texture2D * FrameCopies[DX11_FRAME_COPY_SLOTS];

bool Direct3D11_Queue_Frame_Copy(unsigned slot)
{
	DRAW_WAITING_2D();
	if (!Active || Device.Get_Back_Buffer_View() == NULL) {
		return false;
	}

	// what the player sees, the way a screenshot takes it
	Direct3D11_Finish_Frame();

	ID3D11Resource * back_buffer = NULL;
	Device.Get_Back_Buffer_View()->GetResource(&back_buffer);
	const D3D11_TEXTURE2D_DESC description = staging_description_of(back_buffer);

	ID3D11Texture2D *& copy = FrameCopies[slot];
	if (copy != NULL) {
		D3D11_TEXTURE2D_DESC held;
		copy->GetDesc(&held);
		if (held.Width != description.Width || held.Height != description.Height
				|| held.Format != description.Format) {
			copy->Release();
			copy = NULL;
		}
	}
	if (copy == NULL && FAILED(Device.Get_Device()->CreateTexture2D(&description, NULL, &copy))) {
		copy = NULL;
		back_buffer->Release();
		return false;
	}

	Device.Get_Context()->CopyResource(copy, back_buffer);
	back_buffer->Release();
	return true;
}

const unsigned char * Direct3D11_Map_Frame_Copy(unsigned slot, unsigned & width, unsigned & height,
	unsigned & pitch)
{
	width = 0;
	height = 0;
	pitch = 0;
	ID3D11Texture2D * copy = FrameCopies[slot];
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (!Active || copy == NULL || FAILED(Device.Get_Context()->Map(copy, 0, D3D11_MAP_READ, 0, &mapped))) {
		return NULL;
	}

	D3D11_TEXTURE2D_DESC description;
	copy->GetDesc(&description);
	width = description.Width;
	height = description.Height;
	pitch = mapped.RowPitch;
	return (const unsigned char *)mapped.pData;
}

void Direct3D11_Unmap_Frame_Copy(unsigned slot)
{
	Device.Get_Context()->Unmap(FrameCopies[slot], 0);
}

void Direct3D11_Release_Frame_Copies()
{
	for (unsigned slot = 0; slot < DX11_FRAME_COPY_SLOTS; ++slot) {
		if (FrameCopies[slot] != NULL) {
			FrameCopies[slot]->Release();
			FrameCopies[slot] = NULL;
		}
	}
}

void Direct3D11_End_Scene(bool flip_frames)
{
	DRAW_WAITING_2D();
	if (!Active || !flip_frames) {
		return;
	}
	if (PresentRequested) {
		Direct3D11_Finish_Frame();
	}
	end_frame();
	LARGE_INTEGER before_present;
	QueryPerformanceCounter(&before_present);
	if (PresentRequested && PresentHeld) {
		RoomKept = true;
	} else if (PresentRequested && !Device.Present(VSyncRequested ? 1 : 0) && PresentFailure == S_OK) {
		PresentFailure = Device.Last_Present_Result();
	}
	if (PresentRequested) {
		// (G89a) a present the card is behind on holds the processor here until it catches up
		LARGE_INTEGER after_present;
		QueryPerformanceCounter(&after_present);
		GpuWaitSinceTakenMs += elapsed_ms(before_present, after_present);
	}
	Backend.Save_Shader_Cache_If_Due();
}

bool Direct3D11_Take_Present_Failure(long & result)
{
	if (PresentFailure == S_OK || PresentFailureReported) {
		return false;
	}
	PresentFailureReported = true;
	result = PresentFailure;
	return true;
}

long Direct3D11_Device_Removed_Reason()
{
	if (!Active || SUCCEEDED(Device.Last_Present_Result())) {
		return S_OK;
	}
	return Device.Device_Removed_Reason();
}

void Direct3D11_Mirror_Stream_Source(DX11BufferTwinClass * twin, unsigned stride, unsigned offset)
{
	if (Active) {
		Backend.Set_Stream_Source(twin ? twin->Buffer() : NULL, stride, twin ? twin->Base() + offset : offset);
	}
}

void Direct3D11_Mirror_Indices(DX11BufferTwinClass * twin)
{
	if (Active) {
		Backend.Set_Indices(twin ? twin->Buffer() : NULL, DXGI_FORMAT_R16_UINT);
	}
}

void Direct3D11_Mirror_Vertex_Format(unsigned fvf)
{
	if (Active) {
		Backend.Set_Vertex_Format(fvf);
	}
}

void Direct3D11_Mirror_Pixel_Shader(const void * shader)
{
	if (Active) {
		const EngineShaderRecord & record = engine_shader_record(shader);
		Backend.Set_Pixel_Program(record.Program, shader != NULL, record.FileName.c_str());
	}
}

void Direct3D11_Register_Engine_Shader(const void * shader, const char * file_path)
{
	if (shader == NULL || file_path == NULL) {
		return;
	}

	// The whole path, not the file name alone, so a report line reads the way the loader's own
	// argument does and can be grepped for as it stands.
	EngineShaderRecord record;
	record.Program = EngineShader_From_File(file_path);
	record.FileName = file_path;
	EngineShaders[shader] = record;
}

void Direct3D11_Mirror_Vertex_Shader(const void * shader)
{
	if (Active) {
		const EngineShaderRecord & record = engine_shader_record(shader);
		Backend.Set_Vertex_Program(record.Program, shader != NULL, record.FileName.c_str());
	}
}

void Direct3D11_Mirror_Vertex_Shader_Constant(unsigned first_register, const float * values,
	unsigned count)
{
	if (Active) {
		Backend.Set_Vertex_Program_Constant(first_register, values, count);
	}
}

void Direct3D11_Set_Water_Constants(unsigned first_register, const float * values, unsigned count)
{
	if (Active) {
		Backend.Set_Water_Constants(first_register, values, count);
	}
}

std::string Direct3D11_Water_Report()
{
	return Active ? Backend.Water_Report() : std::string("no Direct3D 11 backend");
}

bool Direct3D11_Draw_Indexed_Triangles(unsigned index_count, unsigned start_index,
	unsigned base_vertex)
{
	if (!Active) {
		return false;
	}
	return Backend.Draw_Indexed_Triangles(index_count, start_index, base_vertex);
}

bool Direct3D11_Draw_Indexed_Strip(unsigned index_count, unsigned start_index,
	unsigned base_vertex)
{
	if (!Active) {
		return false;
	}
	return Backend.Draw_Indexed_Strip(index_count, start_index, base_vertex);
}

bool Direct3D11_Draw_User_Strip(const void * vertices, unsigned primitive_count, unsigned stride)
{
	DRAW_WAITING_2D();
	if (!Active) {
		return false;
	}
	return Backend.Draw_User_Strip(vertices, primitive_count, stride);
}

void Direct3D11_Twin_Statistics(unsigned & buffers_made, unsigned long long & bytes_made)
{
	buffers_made = TwinBuffers;
	bytes_made = TwinBytes;
}

void Direct3D11_Refusals(unsigned long long & no_buffer, unsigned long long & no_stage,
	unsigned long long & no_layout, unsigned long long & no_program,
	unsigned long long & no_object, unsigned long long & foreign_shader,
	unsigned long long & no_texture)
{
	no_buffer = 0;
	no_stage = 0;
	no_layout = 0;
	no_program = 0;
	no_object = 0;
	foreign_shader = 0;
	no_texture = 0;
	if (Active) {
		Backend.Refusals(no_buffer, no_stage, no_layout, no_program, no_object, foreign_shader,
			no_texture);
	}
}

unsigned Direct3D11_Refused_Description_Count()
{
	return Active ? Backend.Refused_Description_Count() : 0;
}

const char * Direct3D11_Refused_Description(unsigned index)
{
	return Active ? Backend.Refused_Description(index) : "";
}

void Direct3D11_Target_Statistics(unsigned long long & bound, unsigned long long & restored,
	unsigned long long & draws)
{
	bound = 0;
	restored = 0;
	draws = 0;
	if (Active) {
		Backend.Target_Statistics(bound, restored, draws);
	}
}

const char * Direct3D11_Diagnostic()
{
	return Active ? Backend.Diagnostic_Line() : "";
}

unsigned Direct3D11_Target_Trace_Count()
{
	return Active ? Backend.Target_Trace_Count() : 0;
}

const char * Direct3D11_Target_Trace(unsigned index)
{
	return Active ? Backend.Target_Trace(index) : "";
}

unsigned Direct3D11_Pipeline_Report_Count()
{
	return Active ? Backend.Pipeline_Report_Count() : 0;
}

const char * Direct3D11_Pipeline_Report(unsigned index)
{
	return Active ? Backend.Pipeline_Report(index) : "";
}

unsigned Direct3D11_Foreign_Report_Count()
{
	return Active ? Backend.Foreign_Report_Count() : 0;
}

const char * Direct3D11_Foreign_Report(unsigned index)
{
	return Active ? Backend.Foreign_Report(index) : "";
}

const char * Direct3D11_First_Compiler_Error()
{
	return Active ? Backend.First_Compiler_Error() : "";
}

void Direct3D11_Statistics(unsigned & pipelines_built, unsigned long long & draws_made,
	unsigned long long & draws_refused)
{
	pipelines_built = 0;
	draws_made = 0;
	draws_refused = 0;
	if (Active) {
		Backend.Statistics(pipelines_built, draws_made, draws_refused);
	}
}

void Direct3D11_Program_Statistics(unsigned & shipped, unsigned & held, unsigned & off_frame,
	double & longest_milliseconds, unsigned long long & draws_waited)
{
	shipped = Active ? Backend.Shipped_Program_Count() : 0;
	held = Active ? Backend.Compiled_Program_Count() : 0;
	Backend.Compile_Statistics(off_frame, longest_milliseconds, draws_waited);
}

void Direct3D11_Take_Frame_Cost(double & pipeline_milliseconds, unsigned & pipelines,
	double & texture_milliseconds, unsigned & textures, unsigned & depth_copies,
	unsigned & constant_writes, unsigned & constant_renames)
{
	pipeline_milliseconds = 0.0;
	pipelines = 0;
	depth_copies = 0;
	constant_writes = 0;
	constant_renames = 0;
	if (Active) {
		Backend.Take_Frame_Build_Cost(pipeline_milliseconds, pipelines);
		depth_copies = Backend.Take_Frame_Depth_Copies();
		Backend.Take_Frame_Constant_Writes(constant_writes, constant_renames);
		// the frame cost line prints only past its threshold; the once a second line takes every frame
		GpuWindow.ConstantWrites += constant_writes;
		GpuWindow.ConstantRenames += constant_renames;
	}
	DX11Texture_Take_Frame_Cost(texture_milliseconds, textures);
}

// Shadow-only dispatch; does not change per-pixel lighting capability.
namespace SunShadow {
bool FillSmoke(IDirect3DDevice9 *,const float *c,unsigned n,float s) { return Direct3D11_Fill_Smoke_Map(c,n,s); }
bool CasterEffects(IDirect3DDevice9 *) { return Direct3D11_Draw_Effects(); }
void SetCasterEffect(IDirect3DDevice9 *,unsigned e,const float p[4]) { Direct3D11_Set_Draw_Effect(e,p); }
CasterEffect GetCasterEffect(IDirect3DDevice9 *) {
    CasterEffect effect;
    // Queued caster coverage is Linux-only; preserve Windows sorting behavior.
    return effect;
}
void SetSmokeGlow(IDirect3DDevice9 *,bool g) { Direct3D11_Set_Smoke_Glow(g); }
static bool receiving = false;
bool Begin(IDirect3DDevice9 *, unsigned size) { return Direct3D11_Begin_Shadow_Map(size); }
bool End(IDirect3DDevice9 *) {
    const bool bound = Direct3D11_Shadow_Map_Bound();
    Direct3D11_End_Shadow_Map();
    return bound;
}
// The pass's start only hands the frame back to the volumes, as theShadowMapHoldsTheFrame did.
void Clear(IDirect3DDevice9 *) { receiving = false; }
bool Parameters(IDirect3DDevice9 *, float bias, float strength, float widest, float narrowest,
    float texelsPerGap, float unitsPerDepth, float skyFill) {
    if (!Direct3D11_Is_Active()) return false;
    Direct3D11_Set_Shadow_Parameters(bias,strength,widest,narrowest,texelsPerGap,unitsPerDepth,skyFill);
    receiving = true;
    return true;
}
bool ReceivesView(IDirect3DDevice9 *) { return receiving && Direct3D11_Is_Active(); }
bool OwnsSceneShadows(IDirect3DDevice9 *d) { return ReceivesView(d); }
bool EnterScene(IDirect3DDevice9 *,bool eligible) { return eligible; }
void LeaveScene(IDirect3DDevice9 *,bool) {}
void ExcludeReceivers(IDirect3DDevice9 *, bool) {} // SDL phase-one exclusions; existing D3D11 behavior unchanged.
bool ReceiversExcluded(IDirect3DDevice9 *) { return false; }
std::string Report(IDirect3DDevice9 *) { return Direct3D11_Shadow_Map_Report(); }
}
