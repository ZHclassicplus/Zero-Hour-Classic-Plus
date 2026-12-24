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

#include "dx11backend.h"

#include "dx11layout.h"
#include "dx11resource.h"
#include "dx11runtime.h"

#include <d3dcommon.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <set>
#include <thread>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#if defined(_M_X64) || defined(_M_IX86) || defined(__SSE__)
#include <xmmintrin.h>
#endif
#include <cstddef>

typedef HRESULT (WINAPI *D3DCompileFunction)(LPCVOID source_data, SIZE_T source_size,
	LPCSTR source_name, const D3D_SHADER_MACRO * defines, ID3DInclude * include,
	LPCSTR entry_point, LPCSTR target, UINT flags1, UINT flags2, ID3DBlob ** code,
	ID3DBlob ** error_messages);

// d3dcompiler_47.dll ships with Windows.  Binding it by hand rather than linking it keeps a machine
// without it running the Direct3D 9 device instead of failing to start.
static const char * const COMPILER_MODULE = "d3dcompiler_47.dll";
static const char * const ENTRY_POINT = "main";
static const char * const VERTEX_PROFILE = "vs_4_0";
static const char * const PIXEL_PROFILE = "ps_4_0";

// The three stage counts are one count in three headers.  The vertex constant block is copied
// wholesale out of the backend's own texture transforms, the generated pixel shader declares one
// sampler per texture the backend binds, and a mismatch is a silent overrun rather than a build
// failure.  Both blocks are declared in the header, because the backend keeps a copy of each.
static_assert(MAXIMUM_VERTEX_STAGES == DX11_BACKEND_TEXTURE_STAGES,
	"ffvertex declares one texture matrix per stage and the backend uploads one per stage");
static_assert(MAXIMUM_COMBINER_STAGES == DX11_BACKEND_TEXTURE_STAGES,
	"ffshader declares one sampler per stage and the backend binds one per stage");

static D3DCompileFunction compiler_function()
{
	static D3DCompileFunction compiler = NULL;
	static bool attempted = false;
	if (!attempted) {
		attempted = true;
		HMODULE module = LoadLibraryA(COMPILER_MODULE);
		if (module != NULL) {
			compiler = reinterpret_cast<D3DCompileFunction>(GetProcAddress(module, "D3DCompile"));
		}
	}
	return compiler;
}

// The cache file is this marker, then one record a program: the hash, the byte count, the bytes.
// The shipped file (Load_Shipped_Programs) is the same format.
static const char SHADER_CACHE_MAGIC[8] = { 'D', 'X', '1', '1', 'S', 'C', '1', '\0' };
static std::atomic<bool> ShaderCacheIsWritten(false);		// (G381) by a thread of its own, just now
static const unsigned SHADER_CACHE_LARGEST_PROGRAM = 1u << 20;
static const unsigned long SHADER_CACHE_SAVE_INTERVAL_MS = 10000;

// Every record of a cache file into programs, a record whole or not at all: a file cut short by a
// crash while it was written loses its last record and nothing else.  Returns how many were read.
static unsigned read_program_file(const char * path,
	std::map<unsigned long long, std::vector<unsigned char> > & programs)
{
	FILE * file = fopen(path, "rb");
	if (file == NULL) {
		return 0;
	}
	unsigned count = 0;
	char magic[sizeof(SHADER_CACHE_MAGIC)];
	if (fread(magic, sizeof(magic), 1, file) == 1
		&& memcmp(magic, SHADER_CACHE_MAGIC, sizeof(magic)) == 0) {
		unsigned long long hash = 0;
		unsigned int size = 0;
		while (fread(&hash, sizeof(hash), 1, file) == 1 && fread(&size, sizeof(size), 1, file) == 1
			&& size > 0 && size <= SHADER_CACHE_LARGEST_PROGRAM) {
			std::vector<unsigned char> bytecode(size);
			if (fread(&bytecode[0], size, 1, file) != 1) {
				break;
			}
			programs[hash].swap(bytecode);
			++count;
		}
	}
	fclose(file);
	return count;
}

// FNV-1a over the profile, the source and the compiler flags, which between them decide the
// bytecode.  The generated text is the key rather than the pipeline's state key, so a build that
// changes what a state generates compiles again instead of drawing with the previous build's
// program.  Default flags add nothing, so every key from before the flags existed still matches.
static unsigned long long program_hash(const char * profile, const std::string & source, unsigned flags)
{
	const unsigned long long FNV_OFFSET = 14695981039346656037ULL;
	const unsigned long long FNV_PRIME = 1099511628211ULL;
	const unsigned BITS_PER_BYTE = 8;

	unsigned long long hash = FNV_OFFSET;
	for (const char * cursor = profile; *cursor != '\0'; ++cursor) {
		hash = (hash ^ static_cast<unsigned char>(*cursor)) * FNV_PRIME;
	}
	for (size_t index = 0; index < source.size(); ++index) {
		hash = (hash ^ static_cast<unsigned char>(source[index])) * FNV_PRIME;
	}
	for (unsigned remaining = flags; remaining != 0; remaining >>= BITS_PER_BYTE) {
		hash = (hash ^ static_cast<unsigned char>(remaining)) * FNV_PRIME;
	}
	return hash;
}

static void set_identity(float matrix[16])
{
	memset(matrix, 0, sizeof(float) * 16);
	matrix[0] = 1.0f;
	matrix[5] = 1.0f;
	matrix[10] = 1.0f;
	matrix[15] = 1.0f;
}

// Row major throughout, the way D3D9 stores a matrix and the way the generated shaders declare one.
static void multiply(const float left[16], const float right[16], float result[16])
{
	for (unsigned row = 0; row < 4; ++row) {
		for (unsigned column = 0; column < 4; ++column) {
			float sum = 0.0f;
			for (unsigned index = 0; index < 4; ++index) {
				sum += left[row * 4 + index] * right[index * 4 + column];
			}
			result[row * 4 + column] = sum;
		}
	}
}

// A light is handed to Direct3D 9 in world space and lit in camera space: the fixed-function
// pipeline carries its position and direction through the view matrix itself, once per light rather
// than once per vertex.  The generated shader lights in camera space too, so the same two products
// happen here.  Without them a world space light direction is dotted against a camera space normal
// and every lit model is shaded from the wrong angle - which reads as a lighting mood, not as a
// bug, and cost the whole of Alpine Assault's remaining 9.23%.
static void transform_point(const float source[4], const float matrix[16], float result[4])
{
	for (unsigned column = 0; column < 4; ++column) {
		result[column] = source[0] * matrix[column]
			+ source[1] * matrix[4 + column]
			+ source[2] * matrix[8 + column]
			+ matrix[12 + column];
	}
}

static void transform_direction(const float source[4], const float matrix[16], float result[4])
{
	for (unsigned column = 0; column < 4; ++column) {
		result[column] = source[0] * matrix[column]
			+ source[1] * matrix[4 + column]
			+ source[2] * matrix[8 + column];
	}
}

// A normal is transformed by the inverse transpose of the upper three by three, not by the matrix
// itself.  With a uniform scale the two differ only by a factor that normalize removes, but the
// engine scales models unevenly and a normal carried through the matrix itself comes out pointing
// off the surface, which is a lighting error that looks like a modelling error.
static void inverse_transpose(const float source[16], float result[16])
{
	const float a = source[0], b = source[1], c = source[2];
	const float d = source[4], e = source[5], f = source[6];
	const float g = source[8], h = source[9], i = source[10];

	const float determinant = a * (e * i - f * h) - b * (d * i - f * g) + c * (d * h - e * g);

	set_identity(result);
	if (determinant == 0.0f) {
		return;
	}
	const float scale = 1.0f / determinant;

	// The inverse is the adjugate over the determinant; transposing it is the same as reading the
	// cofactors along the rows instead of down the columns, which is what this does.
	result[0] = (e * i - f * h) * scale;
	result[1] = (f * g - d * i) * scale;
	result[2] = (d * h - e * g) * scale;
	result[4] = (c * h - b * i) * scale;
	result[5] = (a * i - c * g) * scale;
	result[6] = (b * g - a * h) * scale;
	result[8] = (b * f - c * e) * scale;
	result[9] = (c * d - a * f) * scale;
	result[10] = (a * e - b * d) * scale;
}

DX11BackendClass::DX11BackendClass()
	: Device(NULL)
	, VertexFormat(0)
	, StreamBuffer(NULL)
	, StreamStride(0)
	, StreamOffset(0)
	, IndexBuffer(NULL)
	, IndexFormat(DXGI_FORMAT_R16_UINT)
	, MaterialPower(0.0f)
	, OffsetContext(NULL)
	, FrameConstantWrites(0)
	, FrameConstantRenames(0)
	, ConstantPath("")
	, VertexProgram(ENGINE_SHADER_NONE)
	, PixelProgram(ENGINE_SHADER_NONE)
	, UserBuffer(NULL)
	, UserBufferBytes(0)
	, PipelinesBuilt(0)
	, FrameBuildMilliseconds(0.0)
	, FrameBuildCount(0)
	, Worker(NULL)
	, CompileOffFrame(false)
	, ProgramsCompiledOffFrame(0)
	, LongestOffFrameMilliseconds(0.0)
	, DrawsWaitedForProgram(0)
	, ShaderCacheChanged(false)
	, ShippedPrograms(0)
	, LastShaderCacheSave(0)
	, TracedUserStrip(false)
	, MaskWhileTargeted(0)
	, TargetsBound(0)
	, TargetsRestored(0)
	, DrawsIntoTargets(0)
	, CurrentTarget(NULL)
	, CurrentDepth(NULL)
	, CurrentTargetResource(NULL)
	, TargetCopy(NULL)
	, TargetCopyView(NULL)
	, ShadowMapSurface(NULL)
	, ShadowMapDepth(NULL)
	, ShadowMapTexture(NULL)
	, ShadowMapSize(0)
	, ShadowMapBound(false)
	, ShadowMapSavedWidth(0)
	, ShadowMapSavedHeight(0)
	, ShadowMapSavedTarget(NULL)
	, ShadowMapSampler(NULL)
	, ShadowBias(0.0f)
	, ShadowStrength(0.0f)
	, ShadowRadius(1.0f)
	, ShadowNarrowestRadius(1.0f)
	, ShadowTexelsPerGap(0.0f)
	, ShadowUnitsPerDepth(0.0f)
	, ShadowSkyFill(0.0f)
	, ShadowReceiving(false)
	, SmokeGlow(false)
	, FireLook(false)
	, Emissive(false)
	, TeamGlow(false)
	, HemiAmbient(false)
	, AdditiveGain(1.0f)
	, GlowDraw(false)
	, SceneStandIn(NULL)
	, DrawsMade(0)
	, DrawsRefused(0)
	, RefusedNoBuffer(0)
	, RefusedNoStage(0)
	, RefusedNoLayout(0)
	, RefusedNoProgram(0)
	, RefusedNoObject(0)
	, RefusedForeignShader(0)
	, RefusedNoTexture(0)
	, ForeignPixelShader(false)
	, ForeignVertexShader(false)
{
	memset(Memos, 0, sizeof(Memos));
	LastMemo = 0;
	NextMemo = 0;
	memset(&VertexConstantRing, 0, sizeof(VertexConstantRing));
	memset(&PixelConstantRing, 0, sizeof(PixelConstantRing));
	memset(&EngineConstantRing, 0, sizeof(EngineConstantRing));
	Forget_Last_State_Objects();
	memset(&HeldVertexConstants, 0, sizeof(HeldVertexConstants));
	memset(&HeldPixelConstants, 0, sizeof(HeldPixelConstants));
	memset(RecentPixelDiscards, 0, sizeof(RecentPixelDiscards));	// no ring is at nought once made
	NextRecentPixel = 0;
	memset(HeldEngineConstants, 0, sizeof(HeldEngineConstants));
	VertexConstantsHeld = false;
	PixelConstantsHeld = false;
	EngineConstantsHeld = false;
	ConstantsChanged = true;
	VertexConstantsChanged = false;
	PixelConstantsChanged = false;
	PixelBlendChanged = false;
	HeldPixelBlendKey = 0;
	WorldChanged = false;
	ViewProjectionChanged = false;		// (2026-11-25) ConstantsChanged above builds both blocks
	VertexViewProjectionHeld = false;
	PixelViewProjectionHeld = false;
	memset(HeldVertexView, 0, sizeof(HeldVertexView));
	memset(HeldVertexProjection, 0, sizeof(HeldVertexProjection));
	memset(HeldPixelView, 0, sizeof(HeldPixelView));
	memset(HeldPixelProjection, 0, sizeof(HeldPixelProjection));
	TexturesChanged = true;
	PipelineChanged = true;
	StateObjectsChanged = true;
	for (unsigned sampler = 0; sampler < DX11_BACKEND_TEXTURE_STAGES; ++sampler) {
		SamplerChanged[sampler] = true;
	}
	LastResolveHeld = false;
	memset(StageStates, 0, sizeof(StageStates));
	memset(Textures, 0, sizeof(Textures));
	memset(EngineConstants, 0, sizeof(EngineConstants));
	memset(MissingTexture, 0, sizeof(MissingTexture));
	memset(Lights, 0, sizeof(Lights));
	memset(MaterialAmbient, 0, sizeof(MaterialAmbient));
	memset(MaterialDiffuse, 0, sizeof(MaterialDiffuse));
	memset(MaterialSpecular, 0, sizeof(MaterialSpecular));
	memset(MaterialEmissive, 0, sizeof(MaterialEmissive));

	set_identity(World);
	set_identity(View);
	set_identity(Projection);
	set_identity(SceneView);
	set_identity(SceneProjection);
	SceneViewKnown = false;
	SceneViewThisFrame = false;
	SmokeMapSurface = NULL;
	SmokeMapTarget = NULL;
	SmokeMapTexture = NULL;
	SmokeMapSampler = NULL;
	SmokeSplatVertexShader = NULL;
	SmokeSplatPixelShader = NULL;
	SmokeSplatLayout = NULL;
	SmokeSplatBlend = NULL;
	SmokeSplatRasterizer = NULL;
	SmokeSplatInstances = NULL;
	SmokeSplatCapacity = 0;
	SmokeMapRefused = false;
	SmokeMapFilled = false;
	SmokeStrength = 0.0f;
	memset(ShadowCasterVertexShaders, 0, sizeof(ShadowCasterVertexShaders));
	memset(ShadowCasterLayouts, 0, sizeof(ShadowCasterLayouts));
	ShadowCasterAlphaTest = NULL;
	ShadowCasterInstances = NULL;
	ShadowCasterCapacity = 0;
	ShadowCasterBones = NULL;
	ShadowCasterBonesView = NULL;
	ShadowCasterBonesCapacity = 0;
	ShadowCasterRefused = false;
	ShadowSkinSource = NULL;
	ShadowSkinCapacity = 0;
	ShadowSkinUsed = 0;
	ShadowSkinGeneration = 1;
	InstancedDraw = false;
	InstancedLook = false;
	ResolvedLook = false;
	InstanceLookValues = NULL;
	InstanceLooks = NULL;
	InstanceLooksView = NULL;
	ResolvedInstanced = false;
	InstanceWorlds = NULL;
	InstanceWorldCount = 0;
	InstanceBase = InstanceFill = 0;
	InstanceLooksTurned = false;
	InstancesUploaded = false;
	memset(InstanceView, 0, sizeof(InstanceView));
	memset(InstanceProjection, 0, sizeof(InstanceProjection));
	InstanceRows = NULL;
	InstanceRowsView = NULL;
	InstanceIndices = NULL;
	InstanceCapacity = 0;
	InstanceRefused = false;
	InstanceMilliseconds = 0.0;
	InstanceUploads = 0;
	ParallelFor = NULL;
	RunCapture = NULL;
	RunCaptureFirstIndex = 0;
	RunCaptureFilled = false;
	RunCaptureDry = false;
	DeferredPath = "the sorted runs drawn here: not asked for yet";
	memset(DeferredContexts, 0, sizeof(DeferredContexts));
	DeferredContextCount = 0;
	DeferredContextsTried = false;
	DeferredRunsMade = 0;
	DeferredListsMade = 0;
	VolumeVertices = NULL;
	VolumeVertexCapacity = 0;
	VolumeIndices = NULL;
	VolumeIndexCapacity = 0;
	VolumeInstances = NULL;
	VolumeInstanceCapacity = 0;
	VolumesRefused = false;
	VolumeOwners = NULL;				// (G88c)
	VolumeOwnerCapacity = 0;
	VolumeMergedIndices = NULL;
	VolumeMergedIndexCapacity = 0;
	VolumeInstancesView = NULL;
	VolumeInstancesViewOf = NULL;
	VolumeMergedShader = NULL;
	VolumeMergedLayout = NULL;
	VolumeMergeRefused = false;
	VolumeMergeMode = 2;
	VolumeCountMode = 0;
	SunShapeVertices = NULL;
	SunShapeVertexCapacity = 0;
	SunShapeVertexCount = 0;
	SunShapeIndices = NULL;
	SunShapeIndexCapacity = 0;
	SunShapeIndexCount = 0;
	SunShapesGeneration = 1;
	SunCasterShader = NULL;
	SunFloorShader = NULL;
	SunFloorSurface = NULL;
	SunFloorTarget = NULL;
	SunFloorTexture = NULL;
	SunCasterLayout = NULL;
	SunCasterConstants = NULL;
	SunBlocks = NULL;
	SunBlocksView = NULL;
	SunBlockCapacity = 0;
	SunBlocksOpen = false;
	SunPlaces = NULL;
	SunPlaceCapacity = 0;
	SunMapSurface = NULL;
	SunMapDepth = NULL;
	SunMapTexture = NULL;
	SunMapWidth = SunMapHeight = 0;
	SunMapAims = SunMapDrawn = 0;
	memset(SunMapDrawnWidth, 0, sizeof(SunMapDrawnWidth));
	memset(SunMapDrawnHeight, 0, sizeof(SunMapDrawnHeight));
	SunMapRefused = false;
	memset(SunFromWorld, 0, sizeof(SunFromWorld));
	memset(SunUnitOfHeight, 0, sizeof(SunUnitOfHeight));
	memset(SunFloorStep, 0, sizeof(SunFloorStep));
	SunShadeVertexShader = NULL;
	for (unsigned program = 0; program < SUN_SHADE_PROGRAMS; ++program) {
		SunShadePixelShader[program] = NULL;
	}
	SunShadeConstants = NULL;
	SunShadeTileShader = NULL;
	SunShadeTiles = NULL;
	SunShadeTilesNoted = NULL;
	SunShadeTilesRead = NULL;
	SunShadeTileCapacity = 0;
	SunShadeSquareShader = NULL;
	SunShadeSquares = NULL;
	SunShadeSquaresRead = NULL;
	SunShadeSquareCapacity = 0;
	SunSquaresGiven = false;
	SunSquareSide = SunSquareWidth = SunSquareHeight = 0;
	SunShadeSampler = NULL;
	SunShadeRasterizer = NULL;
	SunShadeDepthOf = NULL;
	SunShadeDepthView = NULL;
	SunShadeReadOnlyDepth = NULL;
	SunShadeSampleCount = 0;
	SunShadeRefused = false;
	OutlineQuadShader = NULL;			// (G88f)
	OutlineFillShader[0] = OutlineFillShader[1] = NULL;
	OutlineQuadConstants = NULL;
	OutlinePalette = NULL;
	OutlinePaletteView = NULL;
	OutlineDepthOf = NULL;
	OutlineStencilView = NULL;
	OutlineReadOnlyDepth = NULL;
	OutlineStencilMultisampled = false;
	OutlineRefused = false;
	OutlineDepthStencil = NULL;
	OutlineRasterizer = NULL;
	memset(&OutlineRasterizerDescription, 0, sizeof(OutlineRasterizerDescription));
	VolumeMerged = false;
	VolumeMergedIndexTotal = 0;
	VolumeMergedVertexTotal = 0;
	VolumeStatPasses = VolumeStatDynamic = VolumeStatStatic = VolumeStatDraws = VolumeStatMerged = 0;
	VolumeStatDynamicVertices = VolumeStatDynamicIndices = 0;
	memset(Headlights, 0, sizeof(Headlights));
	HeadlightCount = 0;
	memset(HeadlightGain, 0, sizeof(HeadlightGain));
	memset(BlastLights, 0, sizeof(BlastLights));
	BlastLightCount = 0;
	SoftParticles = false;
	SoftParticlesAllowed = true;
	SceneDepthCopy = NULL;
	SceneDepthCopyView = NULL;
	SceneDepthDirect = false;
	SmokeDepthCopied = false;
	SceneDepthStale = true;
	SceneDepthRefused = false;
	FrameDepthCopies = 0;
	DepthResolveVertexShader = NULL;
	DepthResolvePixelShader = NULL;
	DepthResolveState = NULL;
	DepthResolveRasterizer = NULL;
	DepthResolveStale = true;
	DepthResolveRefused = false;
	DepthDownsampleVertexShader = NULL;
	DepthDownsamplePixelShader = NULL;
	DepthDownsampleRefused = false;
	DepthStraightPixelShader = NULL;
	DepthStraightRefused = false;
	DrawEffect = DRAW_EFFECT_NONE;
	memset(DrawEffectNumbers, 0, sizeof(DrawEffectNumbers));
	SceneColourCopy = NULL;
	SceneColourCopyView = NULL;
	SceneColourStale = true;
	SceneColourRefused = false;
	set_identity(WorldFromClip);
	for (unsigned stage = 0; stage < DX11_BACKEND_TEXTURE_STAGES; ++stage) {
		set_identity(TextureTransforms[stage]);
	}
	ViewportWidth = 1;
	ViewportHeight = 1;
	ViewportX = 0;
	ViewportY = 0;
	TargetViewport[0] = 0.5f;
	TargetViewport[1] = 0.5f;
	TargetViewport[2] = 1.0f;
	TargetViewport[3] = 1.0f;
	Water = Create_Water();

	// The device's own defaults, so a stage nobody has written to is a stage that is off.
	for (unsigned stage = 0; stage < DX11_BACKEND_TEXTURE_STAGES; ++stage) {
		StageStates[stage][D3DTSS_COLOROP] = (stage == 0) ? D3DTOP_MODULATE : D3DTOP_DISABLE;
		StageStates[stage][D3DTSS_ALPHAOP] = (stage == 0) ? D3DTOP_SELECTARG1 : D3DTOP_DISABLE;
		StageStates[stage][D3DTSS_COLORARG1] = D3DTA_TEXTURE;
		StageStates[stage][D3DTSS_COLORARG2] = D3DTA_CURRENT;
		StageStates[stage][D3DTSS_ALPHAARG1] = D3DTA_TEXTURE;
		StageStates[stage][D3DTSS_ALPHAARG2] = D3DTA_CURRENT;
		StageStates[stage][D3DTSS_TEXCOORDINDEX] = stage;
	}
}

DX11BackendClass::~DX11BackendClass()
{
	Shutdown();
	Destroy_Water(Water);
}

bool DX11BackendClass::Initialise(DX11DeviceClass * device)
{
	Device = device;
	Forget_Bindings();

	// New buffers hold nothing the copies below know about.
	VertexConstantsHeld = false;
	PixelConstantsHeld = false;
	EngineConstantsHeld = false;

	// The rings want both halves of 11.1: binding at an offset, and a constant buffer mapped without
	// a discard.  The 11.0 runtime refuses the question, and an old driver answers no to either.
	D3D11_FEATURE_DATA_D3D11_OPTIONS options;
	memset(&options, 0, sizeof(options));
	ConstantPath = "one entry a kind, a discard every write: no 11.1 offset binding";
	if (SUCCEEDED(Device->Get_Device()->CheckFeatureSupport(D3D11_FEATURE_D3D11_OPTIONS, &options,
			sizeof(options)))
		&& options.ConstantBufferOffsetting && options.MapNoOverwriteOnDynamicConstantBuffer) {
		Device->Get_Context()->QueryInterface(__uuidof(ID3D11DeviceContext1),
			reinterpret_cast<void **>(&OffsetContext));
	}

	auto create_rings = [this]() {
		return Create_Constant_Ring(VertexConstantRing, sizeof(VertexConstantBlock))
			&& Create_Constant_Ring(PixelConstantRing, sizeof(PixelConstantBlock))
			&& Create_Constant_Ring(EngineConstantRing, sizeof(EngineConstants));
	};
	if (OffsetContext != NULL) {
		if (create_rings()) {
			ConstantPath = "a 4 MB ring a kind, written NO_OVERWRITE and bound at offsets";
			return true;
		}
		// A driver that says yes to offsets can still refuse a constant buffer this large, and
		// losing the Direct3D 11 frame over it would be the wrong trade: the one-entry rings below
		// are how every write went before the rings.
		Release_Constant_Ring(VertexConstantRing);
		Release_Constant_Ring(PixelConstantRing);
		Release_Constant_Ring(EngineConstantRing);
		OffsetContext->Release();
		OffsetContext = NULL;
		ConstantPath = "one entry a kind, a discard every write: the device refused a 4 MB ring";
	}
	return create_rings();
}

// A ring's size.  A heavy frame writes about three thousand blocks across the three rings, a
// kilobyte to two and a half each, so four megabytes a ring holds most of a frame and wraps about
// once a frame where every write used to discard.
static const unsigned CONSTANT_RING_BYTES = 4u << 20;
// An offset and a count are both in whole sixteen-constant steps of sixteen bytes a constant.
static const unsigned CONSTANT_BYTES = 16;
static const unsigned CONSTANT_ENTRY_ALIGNMENT = 16 * CONSTANT_BYTES;

bool DX11BackendClass::Create_Constant_Ring(ConstantRing & ring, unsigned block_bytes)
{
	ring.EntryBytes = (block_bytes + CONSTANT_ENTRY_ALIGNMENT - 1) & ~(CONSTANT_ENTRY_ALIGNMENT - 1);
	ring.Bytes = (OffsetContext != NULL)
		? (CONSTANT_RING_BYTES / ring.EntryBytes) * ring.EntryBytes : ring.EntryBytes;
	// Full, so the first write discards: the buffer has never been mapped.
	ring.Next = ring.Bytes;
	ring.Current = 0;
	++ring.Discards;

	D3D11_BUFFER_DESC description;
	memset(&description, 0, sizeof(description));
	description.ByteWidth = ring.Bytes;
	description.Usage = D3D11_USAGE_DYNAMIC;
	description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	if (FAILED(Device->Get_Device()->CreateBuffer(&description, NULL, &ring.Buffer))) {
		return false;
	}
	ring.Turn = 0;
	ring.Turns[0] = ring.Buffer;
	for (unsigned turn = 1; turn < ConstantRing::TURNS && OffsetContext != NULL; ++turn) {		// (G418) without one of them it is discarded in its turn, as ever
		if (FAILED(Device->Get_Device()->CreateBuffer(&description, NULL, &ring.Turns[turn]))) {
			ring.Turns[turn] = NULL;
		}
	}
	return true;
}

// NO_OVERWRITE is the promise that nothing a queued draw reads is written, which holds because a
// write only ever lands past every entry written since the last discard.  A failed Map leaves the
// ring where it was, so a retry neither skips a discard nor writes over an entry in flight.
bool TheLikeCheck = false;		///< (G264) "900009:1" in a test run: every draw from a like draw's packet is weighed against the whole way

bool DX11BackendClass::Write_Constants(ConstantRing & ring, const void * block, unsigned bytes)
{
	const bool wraps = ring.Next + ring.EntryBytes > ring.Bytes;
	const unsigned offset = wraps ? 0 : ring.Next;
	bool discards = wraps;
	if (wraps) {		// (G418)
		const unsigned next = (ring.Turn + 1) % ConstantRing::TURNS;
		if (ring.Turns[next] != NULL) {
			ring.LastPicture[ring.Turn] = (ring.Written >> ring.Turn) & 1 ? Pictures : 0;
			ring.Turn = next;
			ring.Buffer = ring.Turns[next];
			discards = ring.LastPicture[next] == 0 || Pictures - ring.LastPicture[next] < ConstantRing::TURN_PICTURES;
		}
	}
	ID3D11DeviceContext * context = Device->Get_Context();
	D3D11_MAPPED_SUBRESOURCE mapped;
	DX11DriverCallClass timed(discards ? "constants afresh" : "constants", discards ? ring.Bytes : 0);
	if (FAILED(context->Map(ring.Buffer, 0,
			discards ? D3D11_MAP_WRITE_DISCARD : D3D11_MAP_WRITE_NO_OVERWRITE, 0, &mapped))) {
		return false;
	}
	memcpy(static_cast<unsigned char *>(mapped.pData) + offset, block, bytes);
	context->Unmap(ring.Buffer, 0);
	if (TheLikeCheck) {		// (G264) test runs only
		if (ring.Copy == NULL) {
			ring.Copy = new unsigned char[ring.Bytes];
			memset(ring.Copy, 0, ring.Bytes);
		}
		memcpy(ring.Copy + offset, block, bytes);
	}
	ring.Current = offset;
	ring.Next = offset + ring.EntryBytes;
	++FrameConstantWrites;
	if (wraps) {
		ring.Written |= 1u << ring.Turn;
		FrameConstantRenames += discards ? 1 : 0;
		++ring.Discards;
	}
	return true;
}

void DX11BackendClass::Let_Rests_Go(RestingBuffers & rests)
{
	for (unsigned rest = 0; rest < RestingBuffers::MOST; ++rest) {
		if (rests.Rests[rest].View != NULL) {
			rests.Rests[rest].View->Release();
		}
		if (rests.Rests[rest].Buffer != NULL) {
			rests.Rests[rest].Buffer->Release();
		}
	}
	rests = RestingBuffers();
}

/// (G426) see RestingBuffers
bool DX11BackendClass::Map_In_Turn(RestingBuffers & rests, ID3D11Buffer *& buffer, ID3D11ShaderResourceView ** view, D3D11_MAPPED_SUBRESOURCE & mapped)
{
	ID3D11DeviceContext * const context = Device->Get_Context();
	DX11DriverCallClass timed(&rests == &InstanceRowsRests ? "instances" : &rests == &InstanceLooksRests ? "instances' looks" : "the sun's", 0);
	bool rested = false;
	if ((TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_REST) == 0 && (view == NULL || Drawer.Writes_On(Device->Get_Device()))) {
		D3D11_BUFFER_DESC now;
		buffer->GetDesc(&now);
		if (rests.Bytes != now.ByteWidth) {		// its owner has made a bigger one
			Let_Rests_Go(rests);
			rests.Bytes = now.ByteWidth;
			rests.Picture = Pictures;
		}
		RestingBuffers::Rest next = { NULL, NULL, 0 };
		if (rests.Count != 0 && Pictures - rests.Rests[rests.First].Picture >= RestingBuffers::FOR_PICTURES) {
			next = rests.Rests[rests.First];
			memset(&rests.Rests[rests.First], 0, sizeof(next));
			rests.First = (rests.First + 1) % RestingBuffers::MOST;
			--rests.Count;
			rested = true;
		} else if (rests.Count < RestingBuffers::MOST && (unsigned long long)(rests.Count + 2) * rests.Bytes <= RestingBuffers::BYTES_MOST) {
			D3D11_SHADER_RESOURCE_VIEW_DESC reading;
			if (view != NULL) {
				(*view)->GetDesc(&reading);
			}
			if (FAILED(Device->Get_Device()->CreateBuffer(&now, NULL, &next.Buffer))) {
				next.Buffer = NULL;
			} else if (view != NULL && FAILED(Device->Get_Device()->CreateShaderResourceView(next.Buffer, &reading, &next.View))) {
				next.Buffer->Release();
				next.Buffer = NULL;
				next.View = NULL;
			}
		}
		if (next.Buffer != NULL) {
			RestingBuffers::Rest & last = rests.Rests[(rests.First + rests.Count++) % RestingBuffers::MOST];
			last.Buffer = buffer;
			last.View = view != NULL ? *view : NULL;
			last.Picture = rests.Picture;
			buffer = next.Buffer;
			if (view != NULL) {
				*view = next.View;
			}
		}
		rests.Picture = Pictures;
	}
	return SUCCEEDED(context->Map(buffer, 0, rested ? D3D11_MAP_WRITE_NO_OVERWRITE : D3D11_MAP_WRITE_DISCARD, 0, &mapped));
}

void DX11BackendClass::Release_Constant_Ring(ConstantRing & ring)
{
	for (unsigned turn = 0; turn < ConstantRing::TURNS; ++turn) {		// (G418) Buffer is one of them
		if (ring.Turns[turn] != NULL) {
			ring.Turns[turn]->Release();
		}
	}
	const unsigned discards = ring.Discards;
	delete [] ring.Copy;
	memset(&ring, 0, sizeof(ring));
	ring.Discards = discards + 1;
}

void DX11BackendClass::Release_Cached()
{
	// The memos hold copies of these pipelines and state objects, so they go first.
	for (unsigned entry = 0; entry < RESOLVE_MEMO_ENTRIES; ++entry) {
		Memos[entry].Valid = false;
	}
	LastMemo = 0;
	NextMemo = 0;
	LastResolveHeld = false;
	Resolutions.clear();
	Forget_Last_State_Objects();

	for (std::map<std::string, Pipeline>::iterator entry = Pipelines.begin();
			entry != Pipelines.end(); ++entry) {
		entry->second.VertexShader->Release();
		entry->second.PixelShader->Release();
		entry->second.Layout->Release();
	}
	Pipelines.clear();

	for (BlendStateMap::iterator entry = BlendStates.begin();
			entry != BlendStates.end(); ++entry) {
		entry->second->Release();
	}
	BlendStates.clear();
	for (unsigned mask = 0; mask < 16; ++mask) {		// (G336)
		if (PoolBlends[mask] != NULL) {
			PoolBlends[mask]->Release();
			PoolBlends[mask] = NULL;
		}
	}

	for (DepthStencilStateMap::iterator entry
			= DepthStencilStates.begin(); entry != DepthStencilStates.end(); ++entry) {
		entry->second->Release();
	}
	DepthStencilStates.clear();

	for (RasterizerStateMap::iterator entry = RasterizerStates.begin();
			entry != RasterizerStates.end(); ++entry) {
		entry->second->Release();
	}
	RasterizerStates.clear();

	for (std::map<unsigned long long, ID3D11DepthStencilView *>::iterator entry
			= TargetDepths.begin(); entry != TargetDepths.end(); ++entry) {
		if (entry->second != NULL) {
			entry->second->Release();
		}
	}
	TargetDepths.clear();
	CurrentTarget = NULL;
	CurrentDepth = NULL;

	for (SamplerStateMap::iterator entry = SamplerStates.begin();
			entry != SamplerStates.end(); ++entry) {
		entry->second->Release();
	}
	SamplerStates.clear();
}

void DX11BackendClass::Shutdown()
{
	// Before the save, so what the worker finished goes into the file.
	Stop_Compile_Worker();
	if (ShaderCacheChanged) {
		Save_Shader_Cache(false);
		ShaderCacheChanged = false;
	}
	while (ShaderCacheIsWritten.load()) {		// (G381) or the file would stay half written beside the old one
		Sleep(1);
	}
	Release_Cached();
	Release_Water();

	Release_Deferred_Contexts();
	Release_Constant_Ring(EngineConstantRing);
	Release_Constant_Ring(PixelConstantRing);
	Release_Constant_Ring(VertexConstantRing);
	if (OffsetContext != NULL) {
		OffsetContext->Release();
		OffsetContext = NULL;
	}
	if (UserBuffer != NULL) {
		UserBuffer->Release();
		UserBuffer = NULL;
		UserBufferBytes = 0;
	}
	if (TargetCopy != NULL) {
		TargetCopyView->Release();
		TargetCopy->Release();
		TargetCopyView = NULL;
		TargetCopy = NULL;
	}
	Release_Scene_Under();		// (G337)
	SceneStandIn = NULL;
	if (ShadowMapTexture != NULL) {
		ShadowMapTexture->Release();
		ShadowMapTexture = NULL;
	}
	if (ShadowMapDepth != NULL) {
		ShadowMapDepth->Release();
		ShadowMapDepth = NULL;
	}
	if (ShadowMapSurface != NULL) {
		ShadowMapSurface->Release();
		ShadowMapSurface = NULL;
	}
	if (ShadowMapSampler != NULL) {
		ShadowMapSampler->Release();
		ShadowMapSampler = NULL;
	}
	ShadowMapSize = 0;
	ShadowMapBound = false;
	Release_Smoke_Map();
	Release_Shadow_Casters();
	Release_Instances();
	Drawer.Release();			// (G308)
	Release_Stencil_Volumes();
	Release_Sun_Shade();
	Release_Sun_Map();
	Release_Sun_Shapes();
	Release_Outline_Fills();		// (G88f)
	Release_Scene_Depth();
	Release_Depth_Resolve();
	Release_Scene_Colour();
	RenderStates.Set_Shadow_Caster_Pass(false);
	Note_Shadow_State_Changed();
	Device = NULL;
}

/** The sun's depth buffer.  One surface with two views of it, because a depth buffer that is also
		sampled cannot be made as a depth format: the surface is typeless and each view says how its
		bits are to be read.  Made at the size asked for and kept while that is what is asked for; the
		console's freecam asks for a larger one over the whole map, and the surface is made again at
		whichever size the frame wants.  The views are dropped with it; a draw that still has the old
		texture view bound holds its own reference until the unbind below. */
bool DX11BackendClass::Begin_Shadow_Map(unsigned size)
{
	if (Device == NULL || size == 0 || ShadowMapBound) {
		return false;
	}

	if (ShadowMapSurface != NULL && ShadowMapSize != size) {
		ShadowMapTexture->Release();
		ShadowMapTexture = NULL;
		ShadowMapDepth->Release();
		ShadowMapDepth = NULL;
		ShadowMapSurface->Release();
		ShadowMapSurface = NULL;
		ShadowMapSize = 0;
	}

	if (ShadowMapSurface == NULL) {
		D3D11_TEXTURE2D_DESC description;
		memset(&description, 0, sizeof(description));
		description.Width = size;
		description.Height = size;
		description.MipLevels = 1;
		description.ArraySize = 1;
		description.Format = DXGI_FORMAT_R24G8_TYPELESS;
		description.SampleDesc.Count = 1;
		description.Usage = D3D11_USAGE_DEFAULT;
		description.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
		if (FAILED(Device->Get_Device()->CreateTexture2D(&description, NULL, &ShadowMapSurface))) {
			Note_Refusal("the device refused the sun's depth buffer");
			return false;
		}

		D3D11_DEPTH_STENCIL_VIEW_DESC depth_description;
		memset(&depth_description, 0, sizeof(depth_description));
		depth_description.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
		depth_description.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
		if (FAILED(Device->Get_Device()->CreateDepthStencilView(ShadowMapSurface, &depth_description,
				&ShadowMapDepth))) {
			Note_Refusal("the device refused a depth view of the sun's depth buffer");
			ShadowMapSurface->Release();
			ShadowMapSurface = NULL;
			return false;
		}

		D3D11_SHADER_RESOURCE_VIEW_DESC texture_description;
		memset(&texture_description, 0, sizeof(texture_description));
		texture_description.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
		texture_description.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		texture_description.Texture2D.MipLevels = 1;
		if (FAILED(Device->Get_Device()->CreateShaderResourceView(ShadowMapSurface,
				&texture_description, &ShadowMapTexture))) {
			Note_Refusal("the device refused a texture view of the sun's depth buffer");
			ShadowMapDepth->Release();
			ShadowMapDepth = NULL;
			ShadowMapSurface->Release();
			ShadowMapSurface = NULL;
			return false;
		}

		ShadowMapSize = size;
	}

	// The map cannot be read and written at once, and the frame before this one left it bound to
	// whichever sampler reads it.
	ID3D11ShaderResourceView * const none[DX11_BACKEND_TEXTURE_STAGES] = { NULL };
	Device->Get_Context()->PSSetShaderResources(0, DX11_BACKEND_TEXTURE_STAGES, none);

	Device->Get_Context()->OMSetRenderTargets(0, NULL, ShadowMapDepth);
	Device->Get_Context()->ClearDepthStencilView(ShadowMapDepth,
		D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);

	ShadowMapSavedWidth = ViewportWidth;
	ShadowMapSavedHeight = ViewportHeight;
	ShadowMapSavedTarget = CurrentTarget;
	ShadowMapBound = true;
	RenderStates.Set_Shadow_Caster_Pass(true);
	Note_Shadow_State_Changed();
	Set_Viewport(0, 0, ShadowMapSize, ShadowMapSize);
	Forget_Bindings();
	return true;
}

void DX11BackendClass::End_Shadow_Map()
{
	if (!ShadowMapBound) {
		return;
	}

	ShadowMapBound = false;
	RenderStates.Set_Shadow_Caster_Pass(false);
	Note_Shadow_State_Changed();
	// What the sun was looking through, kept for the draws that will read the map.
	multiply(View, Projection, SunViewProjection);
	ShadowFromClipValid = false;
	// Back to whatever the frame was drawing into, which is a texture the post chain shows and not
	// the back buffer.
	const bool back_to_scene = ShadowMapSavedTarget == NULL;
	Set_Render_Target(ShadowMapSavedTarget);
	ShadowMapSavedTarget = NULL;
	if (ShadowMapSavedWidth != 0 && ShadowMapSavedHeight != 0) {
		Set_Viewport(0, 0, ShadowMapSavedWidth, ShadowMapSavedHeight, back_to_scene);
	}
	Forget_Bindings();
}

void DX11BackendClass::Set_Shadow_Parameters(float bias, float strength,
	float widest_radius_in_texels, float narrowest_radius_in_texels, float texels_per_unit_of_gap,
	float units_per_unit_of_depth, float sky_fill)
{
	if (ShadowMapTexture == NULL) {
		Clear_Shadow_Parameters();
		return;
	}
	ShadowBias = bias;
	ShadowStrength = strength;
	ShadowRadius = widest_radius_in_texels;
	ShadowNarrowestRadius = narrowest_radius_in_texels;
	ShadowTexelsPerGap = texels_per_unit_of_gap;
	ShadowUnitsPerDepth = units_per_unit_of_depth;
	ShadowSkyFill = sky_fill;
	ShadowReceiving = true;
	Note_Shadow_State_Changed();
}

void DX11BackendClass::Clear_Shadow_Parameters()
{
	ShadowReceiving = false;
	ShadowFromClipValid = false;
	Note_Shadow_State_Changed();
}

/* The smoke's map.  A quarter of the depth map's width is plenty: 3.5 world units a texel over the
	 1800 unit box, and nothing in a smoke cloud is that sharp.  Four 32-bit channels because the third
	 sum is a square, and in half floats a plume 200 units deep vanished into the rounding of a depth
	 near 0.5 squared.  512 square of that is 4 MB. */
static const unsigned SMOKE_MAP_TEXELS = 512;
static const unsigned SMOKE_MAP_SLOT = DX11_BACKEND_TEXTURE_STAGES + 2;		///< t6 and s6, after the depth map's
static const unsigned SMOKE_SPLAT_FLOATS = 6;		///< per caster: sun clip x, y, z, radius, optical depth, depth spread
static const unsigned SMOKE_MOST_CASTERS = 16384;
// How a smoke particle shades itself (VOLUMETRIC_SAMPLING, smoke_reaching): how dark one on its
// plume's far side goes, and the power on the share of the plume ahead of it that keeps the sun
// side lit.  The 2026-10-04 sweep: at 16 white smoke's sun side came out 6.2% under the unshaded
// plume and its far side 0.85 of the sun side, soot 2.4% and 0.87; at 8 white lost 10.8% on its sun
// side, and at 32 soot went flat.
static const float SMOKE_SELF_SHADOW_GAIN = 0.8f;
static const float SMOKE_SELF_SHADOW_CURVE = 16.0f;
// How far in front of what is behind it a particle sprite has fully faded in, in world units.  A
// tank is about thirty long; a smoke puff is ten to forty across.  At two, a sprite still met the
// ground over a pixel or two at the default zoom: a nuke's haze and the Scud's grey smoke came out as
// stacked stair-stepped terraces and every toxin puff as a hard-rimmed island, the posterized
// blastcheck frames of 2026-10-06, and at zero it is the unfaded game's cut lines outright.  Twelve
// on the smoothstep (SOFT_PARTICLE_SAMPLING) is smooth in both and keeps the toxin carpet whole; the
// islands once blamed on twelve were the straight ramp's creases, which the smoothstep took away.
// Twenty starts to thin the carpet.  It is the longest fade and not the only one: a sprite fades
// over its own half width where that is shorter, so a small spark close to the ground keeps its
// light.  A mine's flare, which sits on the ground, takes no fade at all (hard_edge in the sorting
// renderer).
static const float SOFT_PARTICLE_FADE_UNITS = 12.0f;

// Each caster is a disc facing the sun, drawn as a four corner strip whose corners come from the
// vertex number, so the only buffer is the one holding the casters.
static const char SMOKE_SPLAT_VERTEX_PROGRAM[] =
	"struct Caster\n"
	"{\n"
	"    float4 Centre : CENTRE;\n"	// the sun's clip x, y and depth, and the radius in clip units
	"    float2 Shape  : SHAPE;\n"	// optical depth through the middle, and the spread in depth
	"};\n"
	"struct Splat\n"
	"{\n"
	"    float4 Position : SV_Position;\n"
	"    float2 Corner   : TEXCOORD0;\n"
	"    float3 Moment   : TEXCOORD1;\n"
	"};\n"
	"Splat main(Caster caster, uint corner : SV_VertexID)\n"
	"{\n"
	"    Splat splat;\n"
	"    splat.Corner = float2((corner & 1u) ? 1.0 : -1.0, (corner & 2u) ? 1.0 : -1.0);\n"
	"    splat.Position = float4(caster.Centre.xy + splat.Corner * caster.Centre.w, 0.5, 1.0);\n"
	"    splat.Moment = float3(caster.Shape.x, caster.Centre.z, caster.Shape.y);\n"
	"    return splat;\n"
	"}\n";

// The three sums VOLUMETRIC_SAMPLING reads back, added up by the blend, and in alpha the depth of
// the particle nearest the sun, kept by a minimum blend: the plume's own front, which a particle
// with nothing ahead of it is measured from.  The disc is thickest in its middle and thins to
// nothing at its rim, which is the shape every smoke sprite in the game has; outside it the quad's
// corners leave the front alone.
static const char SMOKE_SPLAT_PIXEL_PROGRAM[] =
	"struct Splat\n"
	"{\n"
	"    float4 Position : SV_Position;\n"
	"    float2 Corner   : TEXCOORD0;\n"
	"    float3 Moment   : TEXCOORD1;\n"
	"};\n"
	"float4 main(Splat splat) : SV_Target\n"
	"{\n"
	"    float rim = saturate(1.0 - dot(splat.Corner, splat.Corner));\n"
	"    float thickness = splat.Moment.x * rim * rim;\n"
	"    float depth = splat.Moment.y;\n"
	"    float spread = splat.Moment.z;\n"
	"    return float4(thickness, thickness * depth, thickness * (depth * depth + spread * spread),\n"
	"        rim > 0.0 ? depth : 1.0);\n"
	"}\n";

void DX11BackendClass::Release_Smoke_Map()
{
	IUnknown ** const held[] = {
		(IUnknown **)&SmokeMapTexture, (IUnknown **)&SmokeMapTarget, (IUnknown **)&SmokeMapSurface,
		(IUnknown **)&SmokeMapSampler, (IUnknown **)&SmokeSplatVertexShader,
		(IUnknown **)&SmokeSplatPixelShader, (IUnknown **)&SmokeSplatLayout,
		(IUnknown **)&SmokeSplatBlend, (IUnknown **)&SmokeSplatRasterizer,
		(IUnknown **)&SmokeSplatInstances,
	};
	for (unsigned index = 0; index < sizeof(held) / sizeof(held[0]); ++index) {
		if (*held[index] != NULL) {
			(*held[index])->Release();
			*held[index] = NULL;
		}
	}
	SmokeSplatCapacity = 0;
	SmokeMapRefused = false;
	SmokeMapFilled = false;
}

bool DX11BackendClass::Make_Smoke_Map()
{
	if (SmokeMapTarget != NULL) {
		return true;
	}
	if (SmokeMapRefused) {
		return false;
	}

	ID3D11Device * device = Device->Get_Device();
	const UINT wanted = D3D11_FORMAT_SUPPORT_TEXTURE2D | D3D11_FORMAT_SUPPORT_RENDER_TARGET
		| D3D11_FORMAT_SUPPORT_BLENDABLE | D3D11_FORMAT_SUPPORT_SHADER_SAMPLE;
	UINT support = 0;
	if (FAILED(device->CheckFormatSupport(DXGI_FORMAT_R32G32B32A32_FLOAT, &support))
		|| (support & wanted) != wanted) {
		Note_Refusal("the device cannot blend and filter the smoke's 32-bit float map");
		SmokeMapRefused = true;
		return false;
	}

	D3D11_TEXTURE2D_DESC description;
	memset(&description, 0, sizeof(description));
	description.Width = SMOKE_MAP_TEXELS;
	description.Height = SMOKE_MAP_TEXELS;
	description.MipLevels = 1;
	description.ArraySize = 1;
	description.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	description.SampleDesc.Count = 1;
	description.Usage = D3D11_USAGE_DEFAULT;
	description.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

	D3D11_SAMPLER_DESC sampler;
	memset(&sampler, 0, sizeof(sampler));
	sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
	sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
	sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
	sampler.MaxLOD = D3D11_FLOAT32_MAX;

	D3D11_BLEND_DESC blend;
	memset(&blend, 0, sizeof(blend));
	blend.RenderTarget[0].BlendEnable = TRUE;
	blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
	blend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
	blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
	blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
	blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
	blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_MIN;		// the front, nearest the sun
	blend.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;

	D3D11_RASTERIZER_DESC rasterizer;
	memset(&rasterizer, 0, sizeof(rasterizer));
	rasterizer.FillMode = D3D11_FILL_SOLID;
	rasterizer.CullMode = D3D11_CULL_NONE;
	rasterizer.DepthClipEnable = FALSE;

	const D3D11_INPUT_ELEMENT_DESC elements[] = {
		{ "CENTRE", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "SHAPE", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
	};

	std::vector<unsigned char> vertex_code;
	std::vector<unsigned char> pixel_code;
	const bool made = SUCCEEDED(device->CreateTexture2D(&description, NULL, &SmokeMapSurface))
		&& SUCCEEDED(device->CreateRenderTargetView(SmokeMapSurface, NULL, &SmokeMapTarget))
		&& SUCCEEDED(device->CreateShaderResourceView(SmokeMapSurface, NULL, &SmokeMapTexture))
		&& SUCCEEDED(device->CreateSamplerState(&sampler, &SmokeMapSampler))
		&& SUCCEEDED(device->CreateBlendState(&blend, &SmokeSplatBlend))
		&& SUCCEEDED(device->CreateRasterizerState(&rasterizer, &SmokeSplatRasterizer))
		&& Compile_Program(SMOKE_SPLAT_VERTEX_PROGRAM, "smokesplat", VERTEX_PROFILE, vertex_code)
		&& Compile_Program(SMOKE_SPLAT_PIXEL_PROGRAM, "smokesplat", PIXEL_PROFILE, pixel_code)
		&& SUCCEEDED(device->CreateVertexShader(&vertex_code[0], vertex_code.size(), NULL,
			&SmokeSplatVertexShader))
		&& SUCCEEDED(device->CreatePixelShader(&pixel_code[0], pixel_code.size(), NULL,
			&SmokeSplatPixelShader))
		&& SUCCEEDED(device->CreateInputLayout(elements, 2, &vertex_code[0], vertex_code.size(),
			&SmokeSplatLayout));
	if (!made) {
		Note_Refusal("the device would not make the smoke's map or the program that fills it");
		Release_Smoke_Map();
		SmokeMapRefused = true;
		return false;
	}
	return true;
}

bool DX11BackendClass::Fill_Smoke_Map(const float * casters, unsigned count, float strength)
{
	if (SmokeMapFilled) {
		SmokeMapFilled = false;
		ConstantsChanged = true;
	}
	if (Device == NULL || ShadowMapBound) {
		return false;
	}
	// Nothing to draw is not a reason to make the map; whether it could be made is answered the
	// first time there is.  A ground strength of nought still fills it for the smoke's own shade.
	if (casters == NULL || count == 0) {
		return !SmokeMapRefused;
	}
	if (!Make_Smoke_Map()) {
		return false;
	}
	if (count > SMOKE_MOST_CASTERS) {
		count = SMOKE_MOST_CASTERS;
	}

	/* Into the sun's clip space through the matrix the depth pass drew with, on the CPU: the sun is
		 orthographic, so a sphere's radius is the same number of clip units wherever it stands and
		 the disc needs no projection of its own.  How many clip units a world unit is comes off the
		 matrix's own columns. */
	const float * sun = SunViewProjection;
	const float across = sqrtf(sun[0] * sun[0] + sun[4] * sun[4] + sun[8] * sun[8]);
	const float deep = sqrtf(sun[2] * sun[2] + sun[6] * sun[6] + sun[10] * sun[10]);

	SmokeSplats.resize(count * SMOKE_SPLAT_FLOATS);
	unsigned splats = 0;
	for (unsigned index = 0; index < count; ++index) {
		const float * caster = casters + index * 5;
		const float w = caster[0] * sun[3] + caster[1] * sun[7] + caster[2] * sun[11] + sun[15];
		if (w <= 0.0f || caster[3] <= 0.0f || caster[4] <= 0.0f) {
			continue;
		}
		const float x = (caster[0] * sun[0] + caster[1] * sun[4] + caster[2] * sun[8] + sun[12]) / w;
		const float y = (caster[0] * sun[1] + caster[1] * sun[5] + caster[2] * sun[9] + sun[13]) / w;
		const float z = (caster[0] * sun[2] + caster[1] * sun[6] + caster[2] * sun[10] + sun[14]) / w;
		const float radius = caster[3] * across;
		// A ball's depth along the ray spreads about half its radius either side of its middle.
		const float spread = 0.5f * caster[3] * deep;
		if (x < -1.0f - radius || x > 1.0f + radius || y < -1.0f - radius || y > 1.0f + radius
			|| z < -spread || z > 1.0f + spread) {
			continue;
		}
		float * splat = &SmokeSplats[splats * SMOKE_SPLAT_FLOATS];
		splat[0] = x;
		splat[1] = y;
		splat[2] = z;
		splat[3] = radius;
		splat[4] = caster[4];
		splat[5] = spread;
		++splats;
	}
	if (splats == 0) {
		return true;
	}

	ID3D11Device * device = Device->Get_Device();
	ID3D11DeviceContext * context = Device->Get_Context();
	if (SmokeSplatCapacity < splats) {
		if (SmokeSplatInstances != NULL) {
			SmokeSplatInstances->Release();
			SmokeSplatInstances = NULL;
		}
		SmokeSplatCapacity = 0;
		unsigned capacity = 1024;
		while (capacity < splats) {
			capacity *= 2;
		}
		D3D11_BUFFER_DESC buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.ByteWidth = capacity * SMOKE_SPLAT_FLOATS * sizeof(float);
		buffer.Usage = D3D11_USAGE_DYNAMIC;
		buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		if (FAILED(device->CreateBuffer(&buffer, NULL, &SmokeSplatInstances))) {
			Note_Refusal("the device refused the smoke casters' buffer");
			SmokeSplatInstances = NULL;
			return false;
		}
		SmokeSplatCapacity = capacity;
	}
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context->Map(SmokeSplatInstances, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		return false;
	}
	memcpy(mapped.pData, &SmokeSplats[0], splats * SMOKE_SPLAT_FLOATS * sizeof(float));
	context->Unmap(SmokeSplatInstances, 0);

	// The map is still bound for reading from the frame before, and a view cannot be both.  What the
	// frame is drawing into comes back afterwards, the way End_Shadow_Map puts it back.
	ID3D11ShaderResourceView * const none = NULL;
	context->PSSetShaderResources(SMOKE_MAP_SLOT, 1, &none);
	ID3D11RenderTargetView * const saved_target = CurrentTarget;
	const unsigned saved_width = ViewportWidth;
	const unsigned saved_height = ViewportHeight;

	const float empty[4] = { 0.0f, 0.0f, 0.0f, 1.0f };		// no smoke, and its front at the far plane
	context->OMSetRenderTargets(1, &SmokeMapTarget, NULL);
	context->ClearRenderTargetView(SmokeMapTarget, empty);
	Set_Viewport(0, 0, SMOKE_MAP_TEXELS, SMOKE_MAP_TEXELS);

	const UINT stride = SMOKE_SPLAT_FLOATS * sizeof(float);
	const UINT offset = 0;
	context->IASetInputLayout(SmokeSplatLayout);
	context->IASetVertexBuffers(0, 1, &SmokeSplatInstances, &stride, &offset);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	context->VSSetShader(SmokeSplatVertexShader, NULL, 0);
	context->PSSetShader(SmokeSplatPixelShader, NULL, 0);
	context->OMSetBlendState(SmokeSplatBlend, NULL, 0xffffffff);
	context->OMSetDepthStencilState(NULL, 0);
	context->RSSetState(SmokeSplatRasterizer);
	context->DrawInstanced(4, splats, 0, 0);

	Set_Render_Target(saved_target);
	if (saved_width != 0 && saved_height != 0) {
		Set_Viewport(0, 0, saved_width, saved_height, saved_target == NULL);
	}
	Forget_Bindings();

	SmokeMapFilled = true;
	SmokeStrength = strength;
	ConstantsChanged = true;
	return true;
}

// A caster's depth and nothing else.  The position goes through the instance's product of world,
// view and projection the way the generated vertex programs take it through theirs
// (ffvertex.cpp: mul of the model position by a row major matrix), so the same vertex lands on the
// same depth.  No pixel program for an opaque caster: the pass writes no colour, and it discards
// nothing.
#define SHADOW_CASTER_INSTANCE_INPUT \
	"    float4 Row0 : WORLDVIEWPROJECTION0;\n" \
	"    float4 Row1 : WORLDVIEWPROJECTION1;\n" \
	"    float4 Row2 : WORLDVIEWPROJECTION2;\n" \
	"    float4 Row3 : WORLDVIEWPROJECTION3;\n"
#define SHADOW_CASTER_PROJECT(position) \
	"    float4x4 world_view_projection = float4x4(caster.Row0, caster.Row1, caster.Row2, caster.Row3);\n" \
	"    return mul(float4(" position ", 1.0), world_view_projection);\n"

static const char SHADOW_CASTER_VERTEX_PROGRAM[] =
	"struct Caster\n"
	"{\n"
	"    float3 Position : POSITION;\n"
	SHADOW_CASTER_INSTANCE_INPUT
	"};\n"
	"float4 main(Caster caster) : SV_Position\n"
	"{\n"
	SHADOW_CASTER_PROJECT("caster.Position")
	"}\n";

// An alpha tested caster carries stage 0's coordinates to the pixel program, untransformed, as the
// generated programs pass them for a stage without a mapper.
static const char SHADOW_CASTER_ALPHA_VERTEX_PROGRAM[] =
	"struct Caster\n"
	"{\n"
	"    float3 Position : POSITION;\n"
	"    float2 TexCoord : TEXCOORD;\n"
	SHADOW_CASTER_INSTANCE_INPUT
	"};\n"
	"struct Output\n"
	"{\n"
	"    float4 Position : SV_Position;\n"
	"    float2 TexCoord : TEXCOORD0;\n"
	"};\n"
	"Output main(Caster caster)\n"
	"{\n"
	"    Output output;\n"
	"    float4x4 world_view_projection = float4x4(caster.Row0, caster.Row1, caster.Row2, caster.Row3);\n"
	"    output.Position = mul(float4(caster.Position, 1.0), world_view_projection);\n"
	"    output.TexCoord = caster.TexCoord;\n"
	"    return output;\n"
	"}\n";

// A skin's vertex through its bone the way MeshGeometryClass::get_deformed_vertices takes it
// (Matrix3D::Transform_Vector: each row's dot with the position plus its translation), then through
// view and projection with the identity world the texture category's walk gives a skin.  The
// bones are three rows each, the pass's skins one after another.
static const char SHADOW_CASTER_SKIN_VERTEX_PROGRAM[] =
	"Buffer<float4> Bones : register(t0);\n"
	"struct Caster\n"
	"{\n"
	"    float3 Position : POSITION;\n"
	"    uint Bone : BONE;\n"
	SHADOW_CASTER_INSTANCE_INPUT
	"    uint FirstBone : FIRSTBONE;\n"
	"};\n"
	"float4 main(Caster caster) : SV_Position\n"
	"{\n"
	"    uint row = (caster.FirstBone + caster.Bone) * 3;\n"
	"    float4 x = Bones[row];\n"
	"    float4 y = Bones[row + 1];\n"
	"    float4 z = Bones[row + 2];\n"
	"    float3 p = caster.Position;\n"
	"    float3 skinned = float3(x.x * p.x + x.y * p.y + x.z * p.z + x.w,\n"
	"        y.x * p.x + y.y * p.y + y.z * p.z + y.w,\n"
	"        z.x * p.x + z.y * p.y + z.z * p.z + z.w);\n"
	SHADOW_CASTER_PROJECT("skinned")
	"}\n";

// ShaderClass::Apply's test for an opaque material (reference 0x60, greater or equal) on stage 0's
// alpha, rounded to a level first as ffshader.cpp's ALPHA_LEVEL does.  The material's diffuse
// alpha that stage 0 multiplies by is one for every caster taken (Add_Shadow_Caster).
static const char SHADOW_CASTER_ALPHA_PIXEL_PROGRAM[] =
	"Texture2D Texture0 : register(t0);\n"
	"SamplerState Sampler0 : register(s0);\n"
	"struct Input\n"
	"{\n"
	"    float4 Position : SV_Position;\n"
	"    float2 TexCoord : TEXCOORD0;\n"
	"};\n"
	"void main(Input input)\n"
	"{\n"
	"    float alpha_level = floor(Texture0.Sample(Sampler0, input.TexCoord).a * 255.0 + 0.5);\n"
	"    clip(alpha_level - 96.0);\n"
	"}\n";

#undef SHADOW_CASTER_INSTANCE_INPUT
#undef SHADOW_CASTER_PROJECT

static const unsigned SHADOW_CASTER_MATRIX_FLOATS = 16;
// The matrix, the first bone and three floats of padding.
static const unsigned SHADOW_CASTER_INSTANCE_FLOATS = 20;
static const unsigned SHADOW_CASTER_FIRST_BONE_BYTES = SHADOW_CASTER_MATRIX_FLOATS * sizeof(float);
static const unsigned SHADOW_CASTER_ROWS_A_BONE = 3;
static const unsigned SHADOW_CASTER_FIRST_INSTANCES = 1024;
static const unsigned SHADOW_CASTER_FIRST_BONE_ROWS = 4096;
static const unsigned SHADOW_SKIN_FIRST_VERTICES = 65536;

void DX11BackendClass::Release_Shadow_Casters()
{
	IUnknown ** const held[] = {
		(IUnknown **)&ShadowCasterVertexShaders[0], (IUnknown **)&ShadowCasterVertexShaders[1],
		(IUnknown **)&ShadowCasterVertexShaders[2], (IUnknown **)&ShadowCasterLayouts[0],
		(IUnknown **)&ShadowCasterLayouts[1], (IUnknown **)&ShadowCasterLayouts[2],
		(IUnknown **)&ShadowCasterAlphaTest, (IUnknown **)&ShadowCasterInstances,
		(IUnknown **)&ShadowCasterBonesView, (IUnknown **)&ShadowCasterBones,
		(IUnknown **)&ShadowSkinSource,
	};
	for (unsigned index = 0; index < sizeof(held) / sizeof(held[0]); ++index) {
		if (*held[index] != NULL) {
			(*held[index])->Release();
			*held[index] = NULL;
		}
	}
	ShadowCasterCapacity = 0;
	ShadowCasterBonesCapacity = 0;
	ShadowCasterRefused = false;
	ShadowSkinCapacity = 0;
	ShadowSkinUsed = 0;
	++ShadowSkinGeneration;
}

bool DX11BackendClass::Make_Shadow_Caster_Program()
{
	if (ShadowCasterAlphaTest != NULL) {
		return true;
	}
	if (ShadowCasterRefused) {
		return false;
	}
	const D3D11_INPUT_ELEMENT_DESC rigid[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "WORLDVIEWPROJECTION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "WORLDVIEWPROJECTION", 1, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 16, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "WORLDVIEWPROJECTION", 2, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 32, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		{ "WORLDVIEWPROJECTION", 3, DXGI_FORMAT_R32G32B32A32_FLOAT, 1, 48, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
	};
	// The coordinates come from the vertex buffer bound a second time at slot 2, its offset moved on
	// to the stage's set, so one layout serves every vertex format.
	const D3D11_INPUT_ELEMENT_DESC alpha_tested[] = {
		rigid[0], rigid[1], rigid[2], rigid[3], rigid[4],
		{ "TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 2, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	};
	const D3D11_INPUT_ELEMENT_DESC skinned[] = {
		rigid[0], rigid[1], rigid[2], rigid[3], rigid[4],
		{ "BONE", 0, DXGI_FORMAT_R32_UINT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "FIRSTBONE", 0, DXGI_FORMAT_R32_UINT, 1, SHADOW_CASTER_FIRST_BONE_BYTES, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
	};
	struct Program
	{
		const char * Source;
		const char * Name;
		const D3D11_INPUT_ELEMENT_DESC * Elements;
		unsigned ElementCount;
	};
	const Program programs[3] = {
		{ SHADOW_CASTER_VERTEX_PROGRAM, "shadowcaster", rigid, sizeof(rigid) / sizeof(rigid[0]) },
		{ SHADOW_CASTER_ALPHA_VERTEX_PROGRAM, "shadowcasteralpha", alpha_tested,
			sizeof(alpha_tested) / sizeof(alpha_tested[0]) },
		{ SHADOW_CASTER_SKIN_VERTEX_PROGRAM, "shadowcasterskin", skinned, sizeof(skinned) / sizeof(skinned[0]) },
	};
	ID3D11Device * device = Device->Get_Device();
	std::vector<unsigned char> code;
	bool made = true;
	for (unsigned kind = 0; kind < 3 && made; ++kind) {
		made = Compile_Program(programs[kind].Source, programs[kind].Name, VERTEX_PROFILE, code)
			&& SUCCEEDED(device->CreateVertexShader(&code[0], code.size(), NULL, &ShadowCasterVertexShaders[kind]))
			&& SUCCEEDED(device->CreateInputLayout(programs[kind].Elements, programs[kind].ElementCount,
				&code[0], code.size(), &ShadowCasterLayouts[kind]));
	}
	made = made && Compile_Program(SHADOW_CASTER_ALPHA_PIXEL_PROGRAM, "shadowcasteralphatest", PIXEL_PROFILE, code)
		&& SUCCEEDED(device->CreatePixelShader(&code[0], code.size(), NULL, &ShadowCasterAlphaTest));
	if (!made) {
		Note_Refusal("the device would not make the instanced shadow caster programs");
		Release_Shadow_Casters();
		ShadowCasterRefused = true;
		return false;
	}
	return true;
}

bool DX11BackendClass::Upload_Shadow_Skin(const ShadowSkinVertex * vertices, unsigned count,
	unsigned & first_vertex)
{
	if (Device == NULL) {
		return false;
	}
	ID3D11Device * device = Device->Get_Device();
	if (ShadowSkinSource == NULL || ShadowSkinUsed + count > ShadowSkinCapacity) {
		unsigned capacity = (ShadowSkinCapacity != 0) ? ShadowSkinCapacity * 2 : SHADOW_SKIN_FIRST_VERTICES;
		while (capacity < count) {
			capacity *= 2;
		}
		if (ShadowSkinSource != NULL) {
			ShadowSkinSource->Release();
			ShadowSkinSource = NULL;
		}
		ShadowSkinCapacity = 0;
		ShadowSkinUsed = 0;
		++ShadowSkinGeneration;
		D3D11_BUFFER_DESC buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.ByteWidth = capacity * sizeof(ShadowSkinVertex);
		buffer.Usage = D3D11_USAGE_DEFAULT;
		buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		if (FAILED(device->CreateBuffer(&buffer, NULL, &ShadowSkinSource))) {
			Note_Refusal("the device refused the shadow skin source");
			ShadowSkinSource = NULL;
			return false;
		}
		ShadowSkinCapacity = capacity;
	}
	D3D11_BOX box;
	box.left = ShadowSkinUsed * sizeof(ShadowSkinVertex);
	box.right = (ShadowSkinUsed + count) * sizeof(ShadowSkinVertex);
	box.top = 0;
	box.bottom = 1;
	box.front = 0;
	box.back = 1;
	Device->Get_Context()->UpdateSubresource(ShadowSkinSource, 0, &box, vertices, 0, 0);
	first_vertex = ShadowSkinUsed;
	ShadowSkinUsed += count;
	return true;
}

// The world matrix the texture category's walk puts on the device for a Matrix3D's three rows:
// Matrix4x4(Matrix3D).Transpose(), Direct3D 9's layout, the translation in the last row.
static void world_from_rows(const float rows[12], float world[16])
{
	for (unsigned row = 0; row < 3; ++row) {
		world[row * 4 + 0] = rows[0 * 4 + row];
		world[row * 4 + 1] = rows[1 * 4 + row];
		world[row * 4 + 2] = rows[2 * 4 + row];
		world[row * 4 + 3] = 0.0f;
	}
	world[12] = rows[3];
	world[13] = rows[7];
	world[14] = rows[11];
	world[15] = 1.0f;
}

#if defined(_M_X64) || defined(_M_IX86) || defined(__SSE__)
// multiply()'s product a row of four columns at a time: every element still starts from nought
// and adds its four products in index order, each a multiply and then an add, never a fused
// multiply-add, so the floats are multiply()'s to the bit.
static void multiply_rows(const float left[16], const float right[16], float result[16])
{
	const __m128 right0 = _mm_loadu_ps(right);
	const __m128 right1 = _mm_loadu_ps(right + 4);
	const __m128 right2 = _mm_loadu_ps(right + 8);
	const __m128 right3 = _mm_loadu_ps(right + 12);
	for (unsigned row = 0; row < 4; ++row) {
		const float * const factors = left + row * 4;
		__m128 sum = _mm_setzero_ps();
		sum = _mm_add_ps(sum, _mm_mul_ps(_mm_set1_ps(factors[0]), right0));
		sum = _mm_add_ps(sum, _mm_mul_ps(_mm_set1_ps(factors[1]), right1));
		sum = _mm_add_ps(sum, _mm_mul_ps(_mm_set1_ps(factors[2]), right2));
		sum = _mm_add_ps(sum, _mm_mul_ps(_mm_set1_ps(factors[3]), right3));
		_mm_storeu_ps(result + row * 4, sum);
	}
}
#else
static void multiply_rows(const float left[16], const float right[16], float result[16])
{
	multiply(left, right, result);
}
#endif

static const float IDENTITY_ROWS[12] ={ 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };

bool DX11BackendClass::Upload_Shadow_Casters(const float * const * worlds, const unsigned * first_bones,
	unsigned instance_count, const float * const * bones, unsigned bone_count)
{
	if (Device == NULL || !ShadowMapBound || !Make_Shadow_Caster_Program()) {
		return false;
	}
	if (instance_count == 0) {
		return true;
	}

	ID3D11Device * device = Device->Get_Device();
	ID3D11DeviceContext * context = Device->Get_Context();
	if (ShadowCasterCapacity < instance_count) {
		if (ShadowCasterInstances != NULL) {
			ShadowCasterInstances->Release();
			ShadowCasterInstances = NULL;
		}
		ShadowCasterCapacity = 0;
		unsigned capacity = SHADOW_CASTER_FIRST_INSTANCES;
		while (capacity < instance_count) {
			capacity *= 2;
		}
		D3D11_BUFFER_DESC buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.ByteWidth = capacity * SHADOW_CASTER_INSTANCE_FLOATS * sizeof(float);
		buffer.Usage = D3D11_USAGE_DYNAMIC;
		buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		if (FAILED(device->CreateBuffer(&buffer, NULL, &ShadowCasterInstances))) {
			Note_Refusal("the device refused the shadow casters' instance buffer");
			ShadowCasterInstances = NULL;
			return false;
		}
		ShadowCasterCapacity = capacity;
	}
	const unsigned row_count = bone_count * SHADOW_CASTER_ROWS_A_BONE;
	if (ShadowCasterBonesCapacity < row_count) {
		if (ShadowCasterBonesView != NULL) {
			ShadowCasterBonesView->Release();
			ShadowCasterBonesView = NULL;
		}
		if (ShadowCasterBones != NULL) {
			ShadowCasterBones->Release();
			ShadowCasterBones = NULL;
		}
		ShadowCasterBonesCapacity = 0;
		unsigned capacity = SHADOW_CASTER_FIRST_BONE_ROWS;
		while (capacity < row_count) {
			capacity *= 2;
		}
		D3D11_BUFFER_DESC buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.ByteWidth = capacity * 4 * sizeof(float);
		buffer.Usage = D3D11_USAGE_DYNAMIC;
		buffer.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		D3D11_SHADER_RESOURCE_VIEW_DESC view;
		memset(&view, 0, sizeof(view));
		view.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
		view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
		view.Buffer.FirstElement = 0;
		view.Buffer.NumElements = capacity;
		if (FAILED(device->CreateBuffer(&buffer, NULL, &ShadowCasterBones))
				|| FAILED(device->CreateShaderResourceView(ShadowCasterBones, &view, &ShadowCasterBonesView))) {
			Note_Refusal("the device refused the shadow casters' bone buffer");
			if (ShadowCasterBones != NULL) {
				ShadowCasterBones->Release();
				ShadowCasterBones = NULL;
			}
			ShadowCasterBonesView = NULL;
			return false;
		}
		ShadowCasterBonesCapacity = capacity;
	}

	/* Each instance's matrix as Upload_Vertex_Constants makes it, world times view, then times the
		 projection, written straight into the mapped buffer.  The same two products in the same order
		 are the same floats.  Every identity world (the skins, and meshes at the origin) has the same
		 product, made once. */
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context->Map(ShadowCasterInstances, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		return false;
	}
	float identity[16];
	world_from_rows(IDENTITY_ROWS, identity);
	float identity_view[16];
	float identity_product[16];
	multiply(identity, View, identity_view);
	multiply(identity_view, Projection, identity_product);
	float * target = static_cast<float *>(mapped.pData);
	for (unsigned instance = 0; instance < instance_count; ++instance, target += SHADOW_CASTER_INSTANCE_FLOATS) {
		if (worlds[instance] == NULL) {
			memcpy(target, identity_product, sizeof(identity_product));
		} else {
			float world[16];
			float world_view[16];
			world_from_rows(worlds[instance], world);
			multiply_rows(world, View, world_view);
			multiply_rows(world_view, Projection, target);
		}
		// The padding too: a write-combined buffer left with gaps goes out in pieces.
		const unsigned tail[SHADOW_CASTER_INSTANCE_FLOATS - SHADOW_CASTER_MATRIX_FLOATS] ={ first_bones[instance], 0, 0, 0 };
		memcpy(target + SHADOW_CASTER_MATRIX_FLOATS, tail, sizeof(tail));
	}
	context->Unmap(ShadowCasterInstances, 0);

	if (row_count != 0) {
		if (FAILED(context->Map(ShadowCasterBones, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
			return false;
		}
		float * rows = static_cast<float *>(mapped.pData);
		for (unsigned bone = 0; bone < bone_count; ++bone, rows += SHADOW_CASTER_ROWS_A_BONE * 4) {
			memcpy(rows, bones[bone], SHADOW_CASTER_ROWS_A_BONE * 4 * sizeof(float));
		}
		context->Unmap(ShadowCasterBones, 0);
	}
	return true;
}

bool DX11BackendClass::Draw_Shadow_Casters(const ShadowCasterRun * runs, unsigned run_count)
{
	if (run_count == 0) {
		return true;
	}
	ID3D11DeviceContext * context = Device->Get_Context();
	bool alpha_tested = false;
	for (unsigned index = 0; index < run_count && !alpha_tested; ++index) {
		alpha_tested = runs[index].Kind == SHADOW_CASTER_ALPHA_TESTED;
	}
	if (alpha_tested) {
		if (Textures[0] == NULL) {
			return false;
		}
		ID3D11SamplerState * const sampler = Sampler_State(0);
		context->PSSetShaderResources(0, 1, &Textures[0]);
		context->PSSetSamplers(0, 1, &sampler);
	}
	context->VSSetShaderResources(0, 1, &ShadowCasterBonesView);

	/* The cull and the depth test are each run's own, the rest of the rasterizer and depth state
		 (the bias, the clipping, the depth writes the caster pass forces) is what the pass holds, which
		 is what the mesh renderer's draws would have read.  Built through the render states so a
		 state object is the one those draws would have been given; both go back as they were. */
	const DWORD held_cull = RenderStates.Get_Stored_Render_State(D3DRS_CULLMODE);
	const DWORD held_depth = RenderStates.Get_Stored_Render_State(D3DRS_ZFUNC);
	ID3D11Buffer * bound_vertices = NULL;
	unsigned bound_stride = 0;
	unsigned bound_texture_offset = 0;
	ID3D11Buffer * bound_indices = NULL;
	bool bound_strip = false;
	bool states_known = false;
	ShadowCasterKind bound_kind = SHADOW_CASTER_RIGID;
	for (unsigned index = 0; index < run_count; ++index) {
		const ShadowCasterRun & run = runs[index];
		if (!states_known || run.CullMode != RenderStates.Get_Stored_Render_State(D3DRS_CULLMODE)
				|| run.DepthFunction != RenderStates.Get_Stored_Render_State(D3DRS_ZFUNC)) {
			Set_Render_State(D3DRS_CULLMODE, run.CullMode);
			Set_Render_State(D3DRS_ZFUNC, run.DepthFunction);
			context->RSSetState(Rasterizer_State());
			context->OMSetDepthStencilState(Depth_Stencil_State(), RenderStates.Get_Stencil_Reference());
			states_known = true;
		}
		if (index == 0 || run.Kind != bound_kind) {
			context->IASetInputLayout(ShadowCasterLayouts[run.Kind]);
			context->VSSetShader(ShadowCasterVertexShaders[run.Kind], NULL, 0);
			context->PSSetShader((run.Kind == SHADOW_CASTER_ALPHA_TESTED) ? ShadowCasterAlphaTest : NULL, NULL, 0);
			bound_kind = run.Kind;
			bound_vertices = NULL;
		}
		ID3D11Buffer * const vertices = (run.Kind == SHADOW_CASTER_SKINNED) ? ShadowSkinSource : run.Vertices;
		const unsigned stride = (run.Kind == SHADOW_CASTER_SKINNED) ? sizeof(ShadowSkinVertex) : run.Stride;
		if (vertices != bound_vertices || stride != bound_stride || run.TextureOffset != bound_texture_offset) {
			ID3D11Buffer * const buffers[3] = { vertices, ShadowCasterInstances, vertices };
			const UINT strides[3] = { stride, SHADOW_CASTER_INSTANCE_FLOATS * sizeof(float), stride };
			const UINT offsets[3] = { 0, 0, run.TextureOffset };
			context->IASetVertexBuffers(0, 3, buffers, strides, offsets);
			bound_vertices = vertices;
			bound_stride = stride;
			bound_texture_offset = run.TextureOffset;
		}
		if (index == 0 || run.Indices != bound_indices) {
			context->IASetIndexBuffer(run.Indices, DXGI_FORMAT_R16_UINT, 0);
			bound_indices = run.Indices;
		}
		if (index == 0 || run.Strip != bound_strip) {
			context->IASetPrimitiveTopology(run.Strip
				? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
			bound_strip = run.Strip;
		}
		context->DrawIndexedInstanced(run.IndexCount, run.InstanceCount, run.StartIndex,
			static_cast<INT>(run.BaseVertex), run.FirstInstance);
		++DrawsMade;
	}
	Set_Render_State(D3DRS_CULLMODE, held_cull);
	Set_Render_State(D3DRS_ZFUNC, held_depth);
	ID3D11ShaderResourceView * const no_view = NULL;
	context->VSSetShaderResources(0, 1, &no_view);
	Forget_Bindings();
	return true;
}

/* (Multi-Core 15, 2026-11-23: work the helpers can do and hand to the graphics card) The
	 texture category walk's instanced draws.  The flush's instances are set once; their
	 products are made on the first draw that needs them, through the view and projection standing
	 then, a job of INSTANCES_A_JOB instances each on the job system's helpers (ParallelFor, which
	 dx11runtime.cpp installs: this library cannot see the job pool; inline without it), written
	 straight into the mapped rows: each job writes only its own instances' rows, and nothing in a job
	 allocates or touches the device. */
static const unsigned INSTANCE_FIRST_CAPACITY = 4096;
static const unsigned INSTANCE_FLOATS = VERTEX_INSTANCE_ROWS * 4;
static const unsigned INSTANCES_A_JOB = 64;

struct InstanceProductJob
{
	const float * const * Worlds;
	unsigned Count;
	const float * View;
	const float * Projection;
	float * Target;
};

// One job's instances: the three products Upload_Vertex_Constants puts in the block for a world, in the
// block's order, the world made from the Matrix3D's rows as the walk's Set_Transform makes it.
static void make_instance_products(int job, void * context)
{
	const InstanceProductJob & products = *static_cast<const InstanceProductJob *>(context);
	const unsigned first = static_cast<unsigned>(job) * INSTANCES_A_JOB;
	const unsigned last = (first + INSTANCES_A_JOB < products.Count) ? first + INSTANCES_A_JOB : products.Count;
	for (unsigned instance = first; instance < last; ++instance) {
		const float * const rows = products.Worlds[instance];
		float world[16];
		world_from_rows((rows != NULL) ? rows : IDENTITY_ROWS, world);
		float made[INSTANCE_FLOATS];
		multiply_rows(world, products.View, made + 16);
		multiply_rows(made + 16, products.Projection, made);
		inverse_transpose(made + 16, made + 32);
		// Whole and in order: a write-combined buffer left with gaps goes out in pieces.
		memcpy(products.Target + instance * INSTANCE_FLOATS, made, sizeof(made));
	}
}

// (G308) The same for the drawer's places (dx11drawer.h), made while the picture goes on.
void DX11Backend_Place_Rows(const float * world_rows, const float * view, const float * projection, float * target)
{
	float world[16];
	world_from_rows((world_rows != NULL) ? world_rows : IDENTITY_ROWS, world);
	float made[INSTANCE_FLOATS];
	static_assert(INSTANCE_FLOATS == DX11DrawerClass::PLACE_ROWS * 4, "a place is an instance's rows");
	multiply_rows(world, view, made + 16);
	multiply_rows(made + 16, projection, made);
	inverse_transpose(made + 16, made + 32);
	memcpy(target, made, sizeof(made));
}

// (G336) The same for a class of the sorting pool, whose world is a whole matrix as the device takes it.
void DX11Backend_Pool_Place_Rows(const float world[16], const float view[16], const float projection[16], float rows[48])
{
	multiply_rows(world, view, rows + 16);
	multiply_rows(rows + 16, projection, rows);
	inverse_transpose(rows + 16, rows + 32);
}

// (G308) A light as Upload_Vertex_Constants puts it in the block, for the drawer's table.
void DX11Backend_Light_Rows(const float position[4], const float direction[4], const float diffuse[4], const float specular[4],
	const float attenuation[4], const float spot[4], const float ambient[4], const float * view, float * rows)
{
	transform_point(position, view, rows);
	transform_direction(direction, view, rows + 4);
	memcpy(rows + 8, diffuse, sizeof(float) * 4);
	memcpy(rows + 12, specular, sizeof(float) * 4);
	memcpy(rows + 16, attenuation, sizeof(float) * 4);
	memcpy(rows + 20, spot, sizeof(float) * 4);
	memcpy(rows + 24, ambient, sizeof(float) * 4);
}

bool DX11BackendClass::Draw_Pulled(unsigned first_cluster, unsigned clusters, const unsigned shelves[2], unsigned stages, bool look)
{
	ID3D11ShaderResourceView * views[DX11DrawerClass::VIEW_COUNT];
	if (clusters == 0 || first_cluster + clusters > DX11DrawerClass::NUMBERS_MOST || Device == NULL || !Drawer.Views(views)) {
		return false;
	}
	ID3D11Buffer * const numbers = Drawer.Numbers(Device->Get_Device());
	// what an instanced draw would refuse (Draw_Indexed_Instanced)
	if (numbers == NULL || ForeignPixelShader || ForeignVertexShader || VertexProgram != ENGINE_SHADER_NONE || PixelProgram != ENGINE_SHADER_NONE
			|| ShadowMapBound || (VertexFormat & D3DFVF_XYZRHW) != 0 || Any_Missing_Texture()) {
		return false;
	}
	ArrayStages = stages & 3;
	for (unsigned stage = 0; stage < 2; ++stage) {
		ShelfViews[stage] = (ArrayStages >> stage) & 1 ? Drawer.Shelf_View(shelves[stage]) : NULL;
		if (((ArrayStages >> stage) & 1) != 0 && ShelfViews[stage] == NULL) {
			ArrayStages = 0;
			return false;
		}
	}
	TexturesChanged = true;
	Pipeline pipeline;
	InstancedDraw = true;
	InstancedLook = look;
	PulledDraw = true;
	const bool resolved = Resolve(pipeline);
	InstancedDraw = false;
	InstancedLook = false;
	PulledDraw = false;
	if (resolved) {
		ID3D11DeviceContext * context = Device->Get_Context();
		Upload_Constants(true);
		Bind_State_Objects();
		const bool known = Bound.Known;			// the streams of a model's own are left where they are: the program reads none
		Bind_Pipeline(pipeline, known ? Bound.VertexBuffer : NULL, known ? Bound.VertexStride : 0, known ? Bound.VertexOffset : 0,
			NULL, DXGI_FORMAT_UNKNOWN, D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		if (!Bound.PulledViews) {
			const UINT number_stride = sizeof(unsigned);
			const UINT number_offset = 0;
			context->IASetVertexBuffers(1, 1, &numbers, &number_stride, &number_offset);
			context->VSSetShaderResources(0, DX11DrawerClass::VIEW_COUNT, views);
			Bound.PulledViews = true;
			PulledViewsStood = true;
			Bound.InstanceViews = 0;		// the others' are not there
		}
		context->DrawInstanced(DX11DrawerClass::CLUSTER_CORNERS, clusters, 0, first_cluster);
		++DrawsMade;
		if (RenderStates.Get_Render_State(D3DRS_ZWRITEENABLE) != FALSE
			&& (CurrentTarget == NULL || CurrentDepth == Device->Get_Depth_Stencil_View())) {
			SceneDepthStale = true;
			DepthResolveStale = DepthResolveStale || CurrentTarget == NULL;
		}
		if (CurrentTarget != NULL) {
			++DrawsIntoTargets;
			MaskWhileTargeted |= RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE);
		}
	}
	ArrayStages = 0;
	TexturesChanged = true;		// the stages hold the shelves: the next draw that is not the drawer's looks again
	return resolved;
}

void DX11BackendClass::Let_Go_Of_Pulled_Views()
{
	if (PulledViewsStood && Device != NULL && Device->Get_Context() != NULL) {
		ID3D11ShaderResourceView * const none[DX11DrawerClass::VIEW_COUNT] = {};
		Device->Get_Context()->VSSetShaderResources(0, DX11DrawerClass::VIEW_COUNT, none);
		PulledViewsStood = false;
		Bound.PulledViews = false;
		Bound.InstanceViews = 0;
	}
}

bool DX11BackendClass::Draw_Pulled_Again(unsigned first_cluster, unsigned clusters)
{
	if (clusters == 0 || first_cluster + clusters > DX11DrawerClass::NUMBERS_MOST || !Bound.Known || !Bound.PulledViews) {
		return false;
	}
	ID3D11DeviceContext * context = Device->Get_Context();
	const UINT stencil_reference = RenderStates.Get_Stencil_Reference();
	if (stencil_reference != Bound.StencilReference) {		// another player's
		context->OMSetDepthStencilState(Bound.DepthStencil, stencil_reference);
		Bound.StencilReference = stencil_reference;
	}
	context->DrawInstanced(DX11DrawerClass::CLUSTER_CORNERS, clusters, 0, first_cluster);
	++DrawsMade;
	if (CurrentTarget != NULL) {
		++DrawsIntoTargets;
	}
	return true;
}

/** (G453) The same again with other shelves behind the stages: the kinds of the drawer's that differ in nothing else are drawn one behind
	* the other. */
bool DX11BackendClass::Draw_Pulled_Like(unsigned first_cluster, unsigned clusters, const unsigned shelves[2], unsigned stages)
{
	if (clusters == 0 || first_cluster + clusters > DX11DrawerClass::NUMBERS_MOST || !Bound.Known || !Bound.PulledViews) {
		return false;
	}
	ID3D11ShaderResourceView * views[2] = { NULL, NULL };
	for (unsigned stage = 0; stage < 2; ++stage) {
		if (((stages >> stage) & 1) != 0) {
			views[stage] = Drawer.Shelf_View(shelves[stage]);
			if (views[stage] == NULL) {
				return false;
			}
		}
	}
	for (unsigned stage = 0; stage < 2; ++stage) {
		if (views[stage] != NULL && views[stage] != Bound.Textures[stage]) {
			Device->Get_Context()->PSSetShaderResources(stage, 1, &views[stage]);
			Bound.Textures[stage] = views[stage];
		}
	}
	return Draw_Pulled_Again(first_cluster, clusters);
}

void DX11BackendClass::Release_Instances()
{
	IUnknown ** const held[] = {
		(IUnknown **)&InstanceRowsView, (IUnknown **)&InstanceRows, (IUnknown **)&InstanceIndices,
		(IUnknown **)&InstanceLooksView, (IUnknown **)&InstanceLooks,
	};
	for (unsigned index = 0; index < sizeof(held) / sizeof(held[0]); ++index) {
		if (*held[index] != NULL) {
			(*held[index])->Release();
			*held[index] = NULL;
		}
	}
	InstanceCapacity = 0;
	InstanceBase = InstanceFill = 0;
	InstanceLooksTurned = false;
	InstanceRefused = false;
	InstancesUploaded = false;
	Let_Rests_Go(InstanceRowsRests);		// (G426)
	Let_Rests_Go(InstanceLooksRests);
	Bound.InstanceViews = 0;		// (G259)
	Bound.PulledViews = false;		// (G308)
}

bool DX11BackendClass::Make_Instance_Buffers(unsigned count)
{
	if (InstanceRows != NULL && InstanceCapacity >= count) {
		return true;
	}
	if (InstanceRefused || Device == NULL) {
		return false;
	}
	Release_Instances();
	unsigned capacity = INSTANCE_FIRST_CAPACITY;
	while (capacity < count) {
		capacity *= 2;
	}
	ID3D11Device * device = Device->Get_Device();
	D3D11_BUFFER_DESC buffer;
	memset(&buffer, 0, sizeof(buffer));
	buffer.ByteWidth = capacity * INSTANCE_FLOATS * sizeof(float);
	buffer.Usage = D3D11_USAGE_DYNAMIC;
	buffer.BindFlags = D3D11_BIND_SHADER_RESOURCE;
	buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	D3D11_SHADER_RESOURCE_VIEW_DESC view;
	memset(&view, 0, sizeof(view));
	view.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
	view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
	view.Buffer.FirstElement = 0;
	view.Buffer.NumElements = capacity * VERTEX_INSTANCE_ROWS;
	// The instance numbers never change: instance i of a draw from first_instance reads number
	// first_instance + i, which StartInstanceLocation gives a per-instance stream and SV_InstanceID does not.
	std::vector<unsigned> numbers(capacity);
	for (unsigned number = 0; number < capacity; ++number) {
		numbers[number] = number;
	}
	D3D11_BUFFER_DESC stream;
	memset(&stream, 0, sizeof(stream));
	stream.ByteWidth = capacity * sizeof(unsigned);
	stream.Usage = D3D11_USAGE_IMMUTABLE;
	stream.BindFlags = D3D11_BIND_VERTEX_BUFFER;
	D3D11_SUBRESOURCE_DATA initial;
	memset(&initial, 0, sizeof(initial));
	initial.pSysMem = &numbers[0];
	D3D11_BUFFER_DESC look_buffer = buffer;		// (G257)
	look_buffer.ByteWidth = capacity * 4 * sizeof(float);
	D3D11_SHADER_RESOURCE_VIEW_DESC look_view = view;
	look_view.Buffer.NumElements = capacity;
	if (FAILED(device->CreateBuffer(&buffer, NULL, &InstanceRows))
			|| FAILED(device->CreateShaderResourceView(InstanceRows, &view, &InstanceRowsView))
			|| FAILED(device->CreateBuffer(&look_buffer, NULL, &InstanceLooks))
			|| FAILED(device->CreateShaderResourceView(InstanceLooks, &look_view, &InstanceLooksView))
			|| FAILED(device->CreateBuffer(&stream, &initial, &InstanceIndices))) {
		Note_Refusal("the device refused the instanced draws' buffers");
		Release_Instances();
		InstanceRefused = true;
		return false;
	}
	InstanceCapacity = capacity;
	return true;
}

void DX11BackendClass::Set_Instance_Worlds(const float * const * worlds, unsigned count, const float * looks)
{
	InstanceWorlds = (count != 0) ? worlds : NULL;
	InstanceWorldCount = (worlds != NULL) ? count : 0;
	InstanceLookValues = (InstanceWorldCount != 0) ? looks : NULL;
	InstancesUploaded = false;
}

bool DX11BackendClass::Upload_Instances()
{
	if (InstancesUploaded && memcmp(InstanceView, View, sizeof(InstanceView)) == 0
			&& memcmp(InstanceProjection, Projection, sizeof(InstanceProjection)) == 0) {
		return true;
	}
	InstancesUploaded = false;
	/* (G458) One upload stands behind the other in the buffer, and the next buffer's turn comes when it is full.  Each upload took a
	   whole buffer before, and with a hundred players' whole map in view there are thirty of them a picture: more than rest. */
	const bool appends = (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_RENEWED) == 0 && Drawer.Writes_On(Device->Get_Device());
	if (InstanceWorldCount == 0 || !Make_Instance_Buffers(appends ? InstanceWorldCount * 4 : InstanceWorldCount)) {
		return false;
	}
	const double started = DX11Resource_Milliseconds_Now();
	ID3D11DeviceContext * context = Device->Get_Context();
	D3D11_MAPPED_SUBRESOURCE mapped;
	Bound.InstanceViews = 0;		// (G426) others may stand there from here on
	const bool behind = appends && InstanceFill != 0 && InstanceFill + InstanceWorldCount <= InstanceCapacity;
	InstanceRowsRests.Picture = InstanceLooksRests.Picture = Pictures;		// they are drawn from until they are full
	if (behind ? FAILED(context->Map(InstanceRows, 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &mapped))
			: !Map_In_Turn(InstanceRowsRests, InstanceRows, &InstanceRowsView, mapped)) {
		return false;
	}
	InstanceBase = behind ? InstanceFill : 0;
	InstanceFill = InstanceBase + InstanceWorldCount;
	InstanceLooksTurned = behind && InstanceLooksTurned;
	InstanceProductJob job;
	job.Worlds = InstanceWorlds;
	job.Count = InstanceWorldCount;
	job.View = View;
	job.Projection = Projection;
	job.Target = static_cast<float *>(mapped.pData) + (size_t)InstanceBase * INSTANCE_FLOATS;
	const int jobs = static_cast<int>((InstanceWorldCount + INSTANCES_A_JOB - 1) / INSTANCES_A_JOB);
	if (ParallelFor != NULL) {
		ParallelFor(jobs, 1, make_instance_products, &job);
	} else {
		for (int index = 0; index < jobs; ++index) {
			make_instance_products(index, &job);
		}
	}
	context->Unmap(InstanceRows, 0);
	if (InstanceLookValues != NULL) {		// (G257)
		if (InstanceLooksTurned ? FAILED(context->Map(InstanceLooks, 0, D3D11_MAP_WRITE_NO_OVERWRITE, 0, &mapped))
				: !Map_In_Turn(InstanceLooksRests, InstanceLooks, &InstanceLooksView, mapped)) {
			return false;
		}
		InstanceLooksTurned = appends;
		memcpy(static_cast<float *>(mapped.pData) + (size_t)InstanceBase * 4, InstanceLookValues, InstanceWorldCount * 4 * sizeof(float));
		context->Unmap(InstanceLooks, 0);
	}
	memcpy(InstanceView, View, sizeof(InstanceView));
	memcpy(InstanceProjection, Projection, sizeof(InstanceProjection));
	InstancesUploaded = true;
	InstanceMilliseconds += DX11Resource_Milliseconds_Now() - started;
	++InstanceUploads;
	return true;
}

bool DX11BackendClass::Draw_Indexed_Instanced(unsigned index_count, unsigned start_index,
	unsigned base_vertex, bool strip, unsigned first_instance, unsigned instance_count, bool look)
{
	if (instance_count == 0 || first_instance + instance_count > InstanceWorldCount
			|| first_instance + instance_count < first_instance || (look && InstanceLookValues == NULL)) {
		return false;
	}
	// What Draw_Indexed would refuse, and what an instance cannot take: an engine program, a
	// pretransformed format, the sun's depth pass, the water.
	if (StreamBuffer == NULL || IndexBuffer == NULL || ForeignPixelShader || ForeignVertexShader
			|| VertexProgram != ENGINE_SHADER_NONE || PixelProgram != ENGINE_SHADER_NONE
			|| ShadowMapBound || (VertexFormat & D3DFVF_XYZRHW) != 0 || Any_Missing_Texture()) {
		return false;
	}
	if (!Upload_Instances()) {
		return false;
	}
	// Resolve with the instanced form, and resolve the next draw again without it.
	Pipeline pipeline;
	InstancedDraw = true;
	InstancedLook = look;
	const bool resolved = Resolve(pipeline);
	InstancedDraw = false;
	InstancedLook = false;
	if (!resolved) {
		return false;
	}

	ID3D11DeviceContext * context = Device->Get_Context();
	Upload_Constants(true);
	Bind_State_Objects();
	const D3D11_PRIMITIVE_TOPOLOGY topology = strip
		? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
	Bind_Pipeline(pipeline, StreamBuffer, StreamStride, StreamOffset, IndexBuffer, IndexFormat, topology);
	// Slot 1 and the vertex stage's t0 are this draw's own: no other pipeline's layout reads slot 1,
	// no generated program reads t0, and the sun's casters set both for themselves.
	Bind_Instance_Views(look ? 2 : 1);		// (G257) t1 only with look
	if (RunCaptureDry) {		// (G264) as in Draw_Indexed: it keeps what it bound and draws nothing
		if (RunCapture != NULL) {
			Fill_Run_Capture(start_index, base_vertex);
		}
		RunCapture = NULL;
		return true;
	}
	context->DrawIndexedInstanced(index_count, instance_count, start_index, static_cast<INT>(base_vertex),
		InstanceBase + first_instance);
	// (G264) the first of a class keeps what it bound, for those that differ in their textures alone (Draw_Instanced_Like)
	if (RunCapture != NULL) {
		Fill_Run_Capture(start_index, base_vertex);
		RunCapture = NULL;
	}

	++DrawsMade;
	// As Draw_Indexed keeps them for what it drew.
	if (RenderStates.Get_Render_State(D3DRS_ZWRITEENABLE) != FALSE
		&& (CurrentTarget == NULL || CurrentDepth == Device->Get_Depth_Stencil_View())) {
		SceneDepthStale = true;
		DepthResolveStale = DepthResolveStale || CurrentTarget == NULL;
	}
	if (CurrentTarget != NULL) {
		++DrawsIntoTargets;
		MaskWhileTargeted |= RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE);
	}
	return true;
}

// (G259) They stand until somebody else has had the context, whoever draws one mesh in between.
void DX11BackendClass::Bind_Instance_Views(unsigned views)
{
	if (Bound.InstanceViews >= views) {
		return;
	}
	ID3D11DeviceContext * context = Device->Get_Context();
	const UINT number_stride = sizeof(unsigned);
	const UINT number_offset = 0;
	context->IASetVertexBuffers(1, 1, &InstanceIndices, &number_stride, &number_offset);
	ID3D11ShaderResourceView * const instance_views[2] = { InstanceRowsView, InstanceLooksView };
	context->VSSetShaderResources(0, views, instance_views);
	Bound.InstanceViews = views;
	Bound.PulledViews = false;		// (G308) its stream and its views were there
}

bool DX11BackendClass::Draw_Instanced_Like(void * stored, ID3D11ShaderResourceView * const * views, unsigned view_count,
	unsigned index_count, unsigned start_index, unsigned base_vertex, bool strip, unsigned first_instance, unsigned instance_count)
{
	RunPacket & packet = *static_cast<RunPacket *>(stored);
	if (instance_count == 0 || first_instance + instance_count > InstanceWorldCount || first_instance + instance_count < first_instance
			|| StreamBuffer == NULL || IndexBuffer == NULL || StreamStride != packet.Bindings.VertexStride
			|| view_count > DX11_BACKEND_TEXTURE_STAGES || !Packet_Drawable(packet) || packet.ViewTurn != ViewTurn || !Upload_Instances()) {
		return false;
	}
	// what is this draw's own goes into the packet itself: every draw from it brings its own
	for (unsigned stage = 0; stage < view_count; ++stage) {
		packet.Bindings.Textures[stage] = views[stage];
	}
	packet.Bindings.VertexBuffer = StreamBuffer;
	packet.Bindings.VertexOffset = StreamOffset;
	packet.Bindings.IndexBuffer = IndexBuffer;
	packet.Bindings.IndexFormat = IndexFormat;
	packet.Bindings.Topology = strip ? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
	packet.Bindings.StencilReference = RenderStates.Get_Stencil_Reference();		// the players' flushes differ in it

	ID3D11DeviceContext * context = Device->Get_Context();
	Bind_Run_Packet(context, OffsetContext, Bound, packet, AdditiveGain);
	// as after Draw_Run_Packet: the stages hold this draw's, and the next one that goes the whole way looks again
	TexturesChanged = true;
	Bind_Instance_Views(1);
	context->DrawIndexedInstanced(index_count, instance_count, start_index, static_cast<INT>(base_vertex), InstanceBase + first_instance);

	++DrawsMade;
	if (packet.WritesDepth && (CurrentTarget == NULL || CurrentDepth == Device->Get_Depth_Stencil_View())) {
		SceneDepthStale = true;
		DepthResolveStale = DepthResolveStale || CurrentTarget == NULL;
	}
	if (CurrentTarget != NULL) {
		++DrawsIntoTargets;
		MaskWhileTargeted |= packet.ColourMask;
	}
	return true;
}

unsigned DX11BackendClass::Compare_Like(const void * stored, ID3D11ShaderResourceView * const * views, unsigned view_count,
	const void * stored_whole) const
{
	const RunPacket & packet = *static_cast<const RunPacket *>(stored);
	const RunPacket & whole = *static_cast<const RunPacket *>(stored_whole);
	if (!packet.Valid || !whole.Valid) {
		return LIKE_NO_PACKET;
	}
	const ContextBindings & a = packet.Bindings;
	const ContextBindings & b = whole.Bindings;
	unsigned bits = 0;
	if (a.Blend != b.Blend || packet.Glow != whole.Glow) bits |= LIKE_BLEND;
	if (a.DepthStencil != b.DepthStencil || b.StencilReference != RenderStates.Get_Stencil_Reference()) bits |= LIKE_DEPTH;
	if (a.Rasterizer != b.Rasterizer) bits |= LIKE_RASTER;
	if (memcmp(a.Samplers, b.Samplers, sizeof(a.Samplers)) != 0) bits |= LIKE_SAMPLERS;
	for (unsigned stage = 0; stage < DX11_BACKEND_TEXTURE_STAGES; ++stage) {
		if ((stage < view_count ? views[stage] : a.Textures[stage]) != b.Textures[stage]) bits |= LIKE_TEXTURES;
	}
	if (packet.UsesMaps != whole.UsesMaps || (whole.UsesMaps && (memcmp(a.Maps, b.Maps, sizeof(a.Maps)) != 0
			|| memcmp(a.MapSamplers, b.MapSamplers, sizeof(a.MapSamplers)) != 0))
			|| packet.UsesSceneDepth != whole.UsesSceneDepth) bits |= LIKE_MAPS;
	if (a.Layout != b.Layout || a.VertexShader != b.VertexShader || a.PixelShader != b.PixelShader) bits |= LIKE_PROGRAMS;
	if (StreamBuffer != b.VertexBuffer || StreamOffset != b.VertexOffset || a.VertexStride != b.VertexStride || IndexBuffer != b.IndexBuffer
			|| IndexFormat != b.IndexFormat) bits |= LIKE_BUFFERS;
	if (packet.WritesDepth != whole.WritesDepth || packet.ColourMask != whole.ColourMask || packet.Target != whole.Target
			|| packet.Depth != whole.Depth || !Packet_Drawable(packet)) bits |= LIKE_NOTED;
	if (a.VertexConstants != b.VertexConstants || a.PixelConstants != b.PixelConstants || VertexConstantRing.Copy == NULL
			|| PixelConstantRing.Copy == NULL || a.VertexConstants != VertexConstantRing.Buffer) {
		return bits | LIKE_NO_PACKET;
	}
	// the worlds that lead the block are not read by an instanced draw
	const VertexConstantBlock & va = *reinterpret_cast<const VertexConstantBlock *>(VertexConstantRing.Copy + a.VertexConstantsOffset);
	const VertexConstantBlock & vb = *reinterpret_cast<const VertexConstantBlock *>(VertexConstantRing.Copy + b.VertexConstantsOffset);
	if (memcmp(va.TextureMatrix, vb.TextureMatrix, sizeof(va.TextureMatrix)) != 0) bits |= LIKE_TEXTURE_MATRICES;
	if (memcmp(va.MaterialAmbient, vb.MaterialAmbient, offsetof(VertexConstantBlock, LightFields) - offsetof(VertexConstantBlock, MaterialAmbient)) != 0) bits |= LIKE_MATERIAL;
	if (memcmp(va.LightFields, vb.LightFields, sizeof(va.LightFields)) != 0) bits |= LIKE_LIGHTS;
	const PixelConstantBlock & pa = *reinterpret_cast<const PixelConstantBlock *>(PixelConstantRing.Copy + a.PixelConstantsOffset);
	const PixelConstantBlock & pb = *reinterpret_cast<const PixelConstantBlock *>(PixelConstantRing.Copy + b.PixelConstantsOffset);
	if (memcmp(pa.AlphaReference, pb.AlphaReference, sizeof(pa.AlphaReference)) != 0) bits |= LIKE_ALPHA_REFERENCE;
	if (memcmp(&pa, &pb, offsetof(PixelConstantBlock, AlphaReference)) != 0
			|| memcmp(pa.NormalLightDirection, pb.NormalLightDirection, sizeof(pa) - offsetof(PixelConstantBlock, NormalLightDirection)) != 0) bits |= LIKE_PIXEL;
	return bits;
}

bool DX11BackendClass::Draw_Indexed_Instanced_Again(unsigned index_count, unsigned start_index,
	unsigned base_vertex, bool strip, unsigned first_instance, unsigned instance_count)
{
	if (instance_count == 0 || !InstancesUploaded || !Bound.Known
			|| first_instance + instance_count > InstanceWorldCount || first_instance + instance_count < first_instance) {
		return false;
	}
	ID3D11DeviceContext * context = Device->Get_Context();
	const D3D11_PRIMITIVE_TOPOLOGY topology = strip
		? D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP : D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST;
	if (topology != Bound.Topology) {
		context->IASetPrimitiveTopology(topology);
		Bound.Topology = topology;
	}
	const UINT stencil_reference = RenderStates.Get_Stencil_Reference();
	if (stencil_reference != Bound.StencilReference) {		// (G293) another player's
		context->OMSetDepthStencilState(Bound.DepthStencil, stencil_reference);
		Bound.StencilReference = stencil_reference;
	}
	context->DrawIndexedInstanced(index_count, instance_count, start_index, static_cast<INT>(base_vertex), InstanceBase + first_instance);
	++DrawsMade;		// what the draw before it left noted of the depth and the target holds for this one
	if (CurrentTarget != NULL) {
		++DrawsIntoTargets;
	}
	return true;
}

void DX11BackendClass::Take_Instance_Statistics(double & milliseconds, unsigned & uploads)
{
	milliseconds = InstanceMilliseconds;
	uploads = InstanceUploads;
	InstanceMilliseconds = 0.0;
	InstanceUploads = 0;
}

/* (Multi-Core 16) The stencil shadows' volumes.  Prepare_Stencil_Volumes lays the dynamic volumes'
	 vertices and indices out one after another, then a job of VOLUMES_A_JOB volumes each on the helpers
	 copies them into the mapped buffers and makes every volume's product into its instance; each job
	 writes only its own volumes' bytes.  Draw_Stencil_Volumes draws each volume as one instance of
	 itself, its product found by its place in the list. */
static const unsigned VOLUME_FIRST_BYTES = 1u << 20;
static const unsigned VOLUME_INSTANCE_FLOATS = 16;
static const unsigned VOLUMES_A_JOB = 32;

/// (G210) logging only (W3DVolumetricShadow.cpp, SLOW VOLUMES): the last pass's buffers opened, filled and handed over
long long TheVolumeMapTicks = 0, TheVolumeFillTicks = 0, TheVolumeUnmapTicks = 0;
static long long volume_ticks()
{
	LARGE_INTEGER now;
	QueryPerformanceCounter(&now);
	return now.QuadPart;
}

struct VolumeFillJob
{
	const DX11BackendClass::StencilVolume * Volumes;
	unsigned Count;
	const unsigned char * InMerge;		///< (G88d) laid out in the per-frame buffers: every dynamic volume, and a static one merged
	const unsigned * VertexOffsets;		///< bytes, a dynamic volume's
	const unsigned * IndexOffsets;		///< indices, a dynamic volume's
	unsigned char * Vertices;
	unsigned short * Indices;			///< a volume at a time: its own indices, from its first vertex
	unsigned * MergedIndices;			///< (G88c) merged: absolute indices, from the buffer's first vertex
	unsigned * Owners;					///< (G88c) merged: each vertex's volume
	unsigned Stride;
	float * Instances;
	const float * View;
	const float * Projection;
};

static void fill_volumes(int job, void * context)
{
	const VolumeFillJob & fill = *static_cast<const VolumeFillJob *>(context);
	const unsigned first = static_cast<unsigned>(job) * VOLUMES_A_JOB;
	const unsigned last = (first + VOLUMES_A_JOB < fill.Count) ? first + VOLUMES_A_JOB : fill.Count;
	for (unsigned index = first; index < last; ++index) {
		const DX11BackendClass::StencilVolume & volume = fill.Volumes[index];
		if (fill.InMerge[index]) {
			// (G88d) a static volume's bytes from its buffer's mirror, a dynamic one's from its own memory
			const void * const source_vertices = (volume.DynamicVertices != NULL) ? volume.DynamicVertices : volume.StaticVertices;
			const unsigned short * const source_indices = (volume.DynamicVertices != NULL) ? volume.DynamicIndices : volume.StaticIndices;
			memcpy(fill.Vertices + fill.VertexOffsets[index], source_vertices, volume.VertexCount * volume.Stride);
			if (fill.MergedIndices != NULL) {
				// (G88c) the same indices, moved on by the volume's first vertex in the buffer; and its vertices' owner
				const unsigned first_vertex = fill.VertexOffsets[index] / fill.Stride;
				unsigned * const target = fill.MergedIndices + fill.IndexOffsets[index];
				for (unsigned i = 0; i < volume.IndexCount; ++i) {
					target[i] = first_vertex + source_indices[i];
				}
				unsigned * const owner = fill.Owners + first_vertex;
				for (unsigned v = 0; v < volume.VertexCount; ++v) {
					owner[v] = index;
				}
			} else {
				memcpy(fill.Indices + fill.IndexOffsets[index], source_indices, volume.IndexCount * sizeof(unsigned short));
			}
		}
		// The world the volume pass mirrored for it (Matrix4x4(Matrix3D).Transpose()), through the view
		// and the projection as Upload_Vertex_Constants takes them.
		float world[16];
		world_from_rows((volume.World != NULL) ? volume.World : IDENTITY_ROWS, world);
		float world_view[16];
		multiply_rows(world, fill.View, world_view);
		float product[16];
		multiply_rows(world_view, fill.Projection, product);
		memcpy(fill.Instances + index * VOLUME_INSTANCE_FLOATS, product, sizeof(product));
	}
}

void DX11BackendClass::Release_Stencil_Volumes()
{
	IUnknown ** const held[] = {
		(IUnknown **)&VolumeVertices, (IUnknown **)&VolumeIndices, (IUnknown **)&VolumeInstances,
		(IUnknown **)&VolumeOwners, (IUnknown **)&VolumeMergedIndices, (IUnknown **)&VolumeInstancesView,
		(IUnknown **)&VolumeMergedShader, (IUnknown **)&VolumeMergedLayout,
	};
	for (unsigned index = 0; index < sizeof(held) / sizeof(held[0]); ++index) {
		if (*held[index] != NULL) {
			(*held[index])->Release();
			*held[index] = NULL;
		}
	}
	VolumeVertexCapacity = 0;
	VolumeIndexCapacity = 0;
	VolumeInstanceCapacity = 0;
	VolumeOwnerCapacity = 0;
	VolumeMergedIndexCapacity = 0;
	VolumeInstancesViewOf = NULL;
	VolumeMergeRefused = false;
	VolumeMerged = false;
	VolumeRuns.clear();
	VolumesRefused = false;
}

/* (G88c) The merged volumes' program: the rigid caster's, with the product read by the vertex's volume number
	 instead of from the instance's stream - the same four rows, the same mul, so the same position. */
static const char VOLUME_MERGED_VERTEX_PROGRAM[] =
	"Buffer<float4> Products : register(t0);\n"
	"struct Caster\n"
	"{\n"
	"    float3 Position : POSITION;\n"
	"    uint Owner : OWNER;\n"
	"};\n"
	"float4 main(Caster caster) : SV_Position\n"
	"{\n"
	"    uint row = caster.Owner * 4;\n"
	"    float4x4 world_view_projection = float4x4(Products[row], Products[row + 1], Products[row + 2], Products[row + 3]);\n"
	"    return mul(float4(caster.Position, 1.0), world_view_projection);\n"
	"}\n";

bool DX11BackendClass::Make_Volume_Merged_Program()
{
	if (VolumeMergedShader != NULL && VolumeMergedLayout != NULL) {
		return true;
	}
	if (VolumeMergeRefused || Device == NULL) {
		return false;
	}
	const D3D11_INPUT_ELEMENT_DESC merged[] = {
		{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
		{ "OWNER", 0, DXGI_FORMAT_R32_UINT, 1, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
	};
	std::vector<unsigned char> code;
	ID3D11Device * device = Device->Get_Device();
	const bool made = Compile_Program(VOLUME_MERGED_VERTEX_PROGRAM, "shadowvolumesmerged", VERTEX_PROFILE, code)
		&& SUCCEEDED(device->CreateVertexShader(&code[0], code.size(), NULL, &VolumeMergedShader))
		&& SUCCEEDED(device->CreateInputLayout(merged, sizeof(merged) / sizeof(merged[0]), &code[0], code.size(),
			&VolumeMergedLayout));
	if (!made) {
		Note_Refusal("the device would not make the merged shadow volumes' program");
		if (VolumeMergedShader != NULL) {
			VolumeMergedShader->Release();
			VolumeMergedShader = NULL;
		}
		if (VolumeMergedLayout != NULL) {
			VolumeMergedLayout->Release();
			VolumeMergedLayout = NULL;
		}
		VolumeMergeRefused = true;
		return false;
	}
	return true;
}

void DX11BackendClass::Take_Volume_Statistics(unsigned & passes, unsigned & dynamic_volumes, unsigned & static_volumes,
	unsigned & draws, unsigned & merged_draws, unsigned long long & dynamic_vertices, unsigned long long & dynamic_indices)
{
	passes = VolumeStatPasses;
	dynamic_volumes = VolumeStatDynamic;
	static_volumes = VolumeStatStatic;
	draws = VolumeStatDraws;
	merged_draws = VolumeStatMerged;
	dynamic_vertices = VolumeStatDynamicVertices;
	dynamic_indices = VolumeStatDynamicIndices;
	VolumeStatPasses = VolumeStatDynamic = VolumeStatStatic = VolumeStatDraws = VolumeStatMerged = 0;
	VolumeStatDynamicVertices = VolumeStatDynamicIndices = 0;
}

bool DX11BackendClass::Grow_Volume_Buffer(ID3D11Buffer *& buffer, unsigned & capacity, unsigned wanted, UINT bind)
{
	if (buffer != NULL && capacity >= wanted) {
		return true;
	}
	if (buffer != NULL) {
		buffer->Release();
		buffer = NULL;
	}
	capacity = 0;
	unsigned bytes = VOLUME_FIRST_BYTES;
	while (bytes < wanted) {
		bytes *= 2;
	}
	D3D11_BUFFER_DESC description;
	memset(&description, 0, sizeof(description));
	description.ByteWidth = bytes;
	description.Usage = D3D11_USAGE_DYNAMIC;
	description.BindFlags = bind;
	description.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	if (FAILED(Device->Get_Device()->CreateBuffer(&description, NULL, &buffer))) {
		Note_Refusal("the device refused a buffer for the stencil shadows' volumes");
		buffer = NULL;
		VolumesRefused = true;
		return false;
	}
	capacity = bytes;
	return true;
}

bool DX11BackendClass::Prepare_Stencil_Volumes(const StencilVolume * volumes, unsigned count)
{
	VolumeRuns.clear();
	VolumeMerged = false;
	VolumeDynamicOrder.clear();
	VolumeMergedIndexTotal = 0;
	VolumeMergedVertexTotal = 0;
	if (Device == NULL || VolumesRefused || !Make_Shadow_Caster_Program()) {
		return false;
	}
	if (count == 0) {
		return true;
	}
	// (G88c) the dynamic volumes laid out for one draw, when the program for it can be had; (G88d) and the static
	// ones whose buffer's bytes are at hand, unless Set_Volume_Merge says otherwise
	const bool merged = VolumeMergeMode > 0 && Make_Volume_Merged_Program();
	const bool merge_static = merged && VolumeMergeMode > 1;
	VolumeInMerge.assign(count, 0);

	// Where each dynamic volume goes: one after another, every one with the same vertex size.
	static std::vector<unsigned> vertex_offsets;
	static std::vector<unsigned> index_offsets;
	vertex_offsets.resize(count);
	index_offsets.resize(count);
	unsigned long long vertex_bytes = 0;
	unsigned long long index_total = 0;
	unsigned long long vertex_total = 0;
	unsigned stride = 0;
	unsigned statics = 0;
	// (G88d) the stride every laid out volume shares: the dynamic ones', or the first static one's to be laid out
	for (unsigned index = 0; index < count && stride == 0; ++index) {
		if (volumes[index].DynamicVertices != NULL) {
			stride = volumes[index].Stride;
		}
	}
	for (unsigned index = 0; index < count; ++index) {
		const StencilVolume & volume = volumes[index];
		vertex_offsets[index] = 0;
		index_offsets[index] = 0;
		if (volume.DynamicVertices == NULL) {
			if (volume.Vertices == NULL || volume.Indices == NULL || volume.Stride == 0) {
				return false;
			}
			++statics;
			if (!merge_static || volume.StaticVertices == NULL || volume.StaticIndices == NULL
					|| (stride != 0 && volume.Stride != stride)) {
				continue;		// drawn by itself, from its own buffers
			}
			stride = volume.Stride;
		} else if (volume.DynamicIndices == NULL || volume.Stride == 0 || (stride != 0 && volume.Stride != stride)) {
			return false;
		} else {
			VolumeDynamicOrder.push_back(index);
		}
		stride = volume.Stride;
		vertex_offsets[index] = static_cast<unsigned>(vertex_bytes);
		index_offsets[index] = static_cast<unsigned>(index_total);
		vertex_bytes += static_cast<unsigned long long>(volume.VertexCount) * volume.Stride;
		vertex_total += volume.VertexCount;
		index_total += volume.IndexCount;
		VolumeInMerge[index] = 1;
	}
	const unsigned index_size = merged ? sizeof(unsigned) : sizeof(unsigned short);
	if (vertex_bytes > (1ull << 30) || index_total * index_size > (1ull << 30) || vertex_total * sizeof(unsigned) > (1ull << 30)
			|| static_cast<unsigned long long>(count) * VOLUME_INSTANCE_FLOATS * sizeof(float) > (1ull << 30)) {
		return false;
	}
	// (G88c) the products are read by the merged program as well, through a view of the same buffer
	if (!Grow_Volume_Buffer(VolumeInstances, VolumeInstanceCapacity,
			count * VOLUME_INSTANCE_FLOATS * sizeof(float), D3D11_BIND_VERTEX_BUFFER | D3D11_BIND_SHADER_RESOURCE)) {
		return false;
	}
	if (merged && VolumeInstancesViewOf != VolumeInstances) {
		if (VolumeInstancesView != NULL) {
			VolumeInstancesView->Release();
			VolumeInstancesView = NULL;
		}
		VolumeInstancesViewOf = NULL;
		D3D11_SHADER_RESOURCE_VIEW_DESC view;
		memset(&view, 0, sizeof(view));
		view.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
		view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
		view.Buffer.FirstElement = 0;
		view.Buffer.NumElements = VolumeInstanceCapacity / (4 * sizeof(float));
		if (FAILED(Device->Get_Device()->CreateShaderResourceView(VolumeInstances, &view, &VolumeInstancesView))) {
			VolumeInstancesView = NULL;
			Note_Refusal("the device refused a view of the shadow volumes' products");
			return false;
		}
		VolumeInstancesViewOf = VolumeInstances;
	}
	if (vertex_bytes != 0) {
		if (!Grow_Volume_Buffer(VolumeVertices, VolumeVertexCapacity, static_cast<unsigned>(vertex_bytes),
				D3D11_BIND_VERTEX_BUFFER)) {
			return false;
		}
		if (merged) {
			if (!Grow_Volume_Buffer(VolumeMergedIndices, VolumeMergedIndexCapacity,
					static_cast<unsigned>(index_total * sizeof(unsigned)), D3D11_BIND_INDEX_BUFFER)
				|| !Grow_Volume_Buffer(VolumeOwners, VolumeOwnerCapacity,
					static_cast<unsigned>(vertex_total * sizeof(unsigned)), D3D11_BIND_VERTEX_BUFFER)) {
				return false;
			}
		} else if (!Grow_Volume_Buffer(VolumeIndices, VolumeIndexCapacity,
				static_cast<unsigned>(index_total * sizeof(unsigned short)), D3D11_BIND_INDEX_BUFFER)) {
			return false;
		}
	}

	ID3D11DeviceContext * context = Device->Get_Context();
	const long long map_at = volume_ticks();		// (G210) logging only
	D3D11_MAPPED_SUBRESOURCE instances;
	D3D11_MAPPED_SUBRESOURCE vertices;
	D3D11_MAPPED_SUBRESOURCE indices;
	D3D11_MAPPED_SUBRESOURCE owners;
	memset(&vertices, 0, sizeof(vertices));
	memset(&indices, 0, sizeof(indices));
	memset(&owners, 0, sizeof(owners));
	DX11DriverCallClass timed("volumes afresh", VolumeInstanceCapacity + (vertex_bytes == 0 ? 0 : VolumeVertexCapacity
		+ (merged ? VolumeMergedIndexCapacity + VolumeOwnerCapacity : VolumeIndexCapacity)));
	if (FAILED(context->Map(VolumeInstances, 0, D3D11_MAP_WRITE_DISCARD, 0, &instances))) {
		return false;
	}
	ID3D11Buffer * const index_buffer = merged ? VolumeMergedIndices : VolumeIndices;
	if (vertex_bytes != 0) {
		if (FAILED(context->Map(VolumeVertices, 0, D3D11_MAP_WRITE_DISCARD, 0, &vertices))) {
			context->Unmap(VolumeInstances, 0);
			return false;
		}
		if (FAILED(context->Map(index_buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &indices))) {
			context->Unmap(VolumeVertices, 0);
			context->Unmap(VolumeInstances, 0);
			return false;
		}
		if (merged && FAILED(context->Map(VolumeOwners, 0, D3D11_MAP_WRITE_DISCARD, 0, &owners))) {
			context->Unmap(index_buffer, 0);
			context->Unmap(VolumeVertices, 0);
			context->Unmap(VolumeInstances, 0);
			return false;
		}
	}
	VolumeFillJob fill;
	fill.Volumes = volumes;
	fill.Count = count;
	fill.InMerge = &VolumeInMerge[0];
	fill.VertexOffsets = &vertex_offsets[0];
	fill.IndexOffsets = &index_offsets[0];
	fill.Vertices = static_cast<unsigned char *>(vertices.pData);
	fill.Indices = merged ? NULL : static_cast<unsigned short *>(indices.pData);
	fill.MergedIndices = merged ? static_cast<unsigned *>(indices.pData) : NULL;
	fill.Owners = merged ? static_cast<unsigned *>(owners.pData) : NULL;
	fill.Stride = stride;
	fill.Instances = static_cast<float *>(instances.pData);
	fill.View = View;
	fill.Projection = Projection;
	const int jobs = static_cast<int>((count + VOLUMES_A_JOB - 1) / VOLUMES_A_JOB);
	const long long fill_at = volume_ticks();
	if (ParallelFor != NULL) {
		ParallelFor(jobs, 1, fill_volumes, &fill);
	} else {
		for (int job = 0; job < jobs; ++job) {
			fill_volumes(job, &fill);
		}
	}
	const long long unmap_at = volume_ticks();
	if (vertex_bytes != 0) {
		if (merged) {
			context->Unmap(VolumeOwners, 0);
		}
		context->Unmap(index_buffer, 0);
		context->Unmap(VolumeVertices, 0);
	}
	context->Unmap(VolumeInstances, 0);
	TheVolumeMapTicks = fill_at - map_at;
	TheVolumeFillTicks = unmap_at - fill_at;
	TheVolumeUnmapTicks = volume_ticks() - unmap_at;

	VolumeRuns.resize(count);
	for (unsigned index = 0; index < count; ++index) {
		const StencilVolume & volume = volumes[index];
		StencilVolumeRun & run = VolumeRuns[index];
		run.IndexCount = volume.IndexCount;
		if (VolumeInMerge[index]) {
			run.Vertices = VolumeVertices;
			run.Stride = volume.Stride;
			run.Indices = index_buffer;
			run.StartIndex = index_offsets[index];
			// (G88c) merged: the indices are absolute, counted from the buffer's first vertex
			run.BaseVertex = merged ? 0 : vertex_offsets[index] / volume.Stride;
			run.IndexFormat = merged ? DXGI_FORMAT_R32_UINT : DXGI_FORMAT_R16_UINT;
			run.Dynamic = true;		///< laid out in the merged buffers (G88d: a static one too)
		} else {
			run.Vertices = volume.Vertices;
			run.Stride = volume.Stride;
			run.Indices = volume.Indices;
			run.StartIndex = volume.StartIndex;
			run.BaseVertex = volume.BaseVertex;
			run.IndexFormat = DXGI_FORMAT_R16_UINT;
			run.Dynamic = false;
		}
	}
	VolumeMerged = merged && vertex_bytes != 0;
	VolumeMergedIndexTotal = static_cast<unsigned>(index_total);
	VolumeMergedVertexTotal = static_cast<unsigned>(vertex_total);
	++VolumeStatPasses;
	VolumeStatDynamic += static_cast<unsigned>(VolumeDynamicOrder.size());
	VolumeStatStatic += statics;
	VolumeStatDynamicVertices += vertex_total;
	VolumeStatDynamicIndices += index_total;
	return true;
}

bool DX11BackendClass::Draw_Stencil_Volumes(const unsigned * order, unsigned count)
{
	if (count == 0) {
		return true;
	}
	if (Device == NULL || VolumeInstances == NULL || ShadowCasterLayouts[SHADOW_CASTER_RIGID] == NULL
			|| ShadowCasterVertexShaders[SHADOW_CASTER_RIGID] == NULL) {
		return false;
	}
	for (unsigned index = 0; index < count; ++index) {
		if (order[index] >= VolumeRuns.size()) {
			return false;
		}
	}
	// The pass's own states, as the generated draws would have had them built: no colour is written
	// (no pixel program), and the stencil counts and the cull are the render states'.
	ID3D11BlendState * const blend = Blend_State(false, false);
	ID3D11DepthStencilState * depth_stencil = NULL;
	ID3D11RasterizerState * rasterizer = NULL;
	if (VolumeCountMode == 4) {
		return true;
	}
	if (VolumeCountMode == 1) {
		// (G232) both faces in the first walk; the second has nothing left to draw
		D3D11_DEPTH_STENCIL_DESC counts;
		D3D11_RASTERIZER_DESC faces;
		RenderStates.Build_Depth_Stencil_Description(counts);
		RenderStates.Build_Rasterizer_Description(faces);
		if (RenderStates.Get_Render_State(D3DRS_STENCILPASS) != D3DSTENCILOP_INCR) {
			return true;
		}
		const bool first_are_front = faces.CullMode == D3D11_CULL_BACK;		///< what the first walk draws, in this device's words
		counts.StencilWriteMask = 0x7f;
		counts.FrontFace.StencilPassOp = first_are_front ? D3D11_STENCIL_OP_DECR : D3D11_STENCIL_OP_INCR;
		counts.BackFace.StencilPassOp = first_are_front ? D3D11_STENCIL_OP_INCR : D3D11_STENCIL_OP_DECR;
		faces.CullMode = D3D11_CULL_NONE;
		depth_stencil = Depth_Stencil_State_Of(counts);
		rasterizer = Rasterizer_State_Of(faces);
	} else {
		depth_stencil = Depth_Stencil_State();
		rasterizer = Rasterizer_State();
	}
	if (blend == NULL || depth_stencil == NULL || rasterizer == NULL) {
		return false;
	}
	ID3D11DeviceContext * context = Device->Get_Context();
	context->OMSetBlendState(blend, NULL, VolumeCountMode == 2 ? 0x55555555 : 0xffffffff);
	D3D11_VIEWPORT whole_view;
	UINT whole_views = 1;
	if (VolumeCountMode == 3) {
		context->RSGetViewports(&whole_views, &whole_view);
		D3D11_VIEWPORT no_view = whole_view;
		no_view.Width = no_view.Height = 1.0f;
		context->RSSetViewports(1, &no_view);
	}
	context->OMSetDepthStencilState(depth_stencil, RenderStates.Get_Stencil_Reference());
	context->RSSetState(rasterizer);
	context->PSSetShader(NULL, NULL, 0);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	ID3D11Buffer * bound_vertices = NULL;
	unsigned bound_stride = 0;
	ID3D11Buffer * bound_indices = NULL;
	DXGI_FORMAT bound_format = DXGI_FORMAT_UNKNOWN;
	bool rigid_bound = false;
	unsigned draws = 0;
	for (unsigned index = 0; index < count; ++index) {
		const unsigned volume = order[index];
		const StencilVolumeRun & run = VolumeRuns[volume];
		/* (G88c, G88d) Volumes laid out one after another in the merged buffers and drawn one after another here - the
			 dynamic ones' run and the static ones' run in both of the volume pass's walks - as one draw: the same
			 triangles through the same products in the same order, so the same stencil. */
		if (VolumeMerged && run.Dynamic && run.IndexFormat == DXGI_FORMAT_R32_UINT && VolumeMergedShader != NULL
				&& VolumeMergedLayout != NULL && VolumeInstancesView != NULL && VolumeOwners != NULL) {
			unsigned last = index;
			while (last + 1 < count) {
				const StencilVolumeRun & previous = VolumeRuns[order[last]];
				const StencilVolumeRun & next = VolumeRuns[order[last + 1]];
				if (!next.Dynamic || next.IndexFormat != DXGI_FORMAT_R32_UINT
						|| next.StartIndex != previous.StartIndex + previous.IndexCount) {
					break;
				}
				++last;
			}
			const StencilVolumeRun & end_run = VolumeRuns[order[last]];
			ID3D11Buffer * const buffers[2] = { VolumeVertices, VolumeOwners };
			const UINT strides[2] = { run.Stride, sizeof(unsigned) };
			const UINT offsets[2] = { 0, 0 };
			context->IASetInputLayout(VolumeMergedLayout);
			context->VSSetShader(VolumeMergedShader, NULL, 0);
			context->VSSetShaderResources(0, 1, &VolumeInstancesView);
			context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
			context->IASetIndexBuffer(VolumeMergedIndices, DXGI_FORMAT_R32_UINT, 0);
			context->DrawIndexed(end_run.StartIndex + end_run.IndexCount - run.StartIndex, run.StartIndex, 0);
			++draws;
			++VolumeStatMerged;
			rigid_bound = false;
			bound_vertices = NULL;
			bound_indices = NULL;
			index = last;
			continue;
		}
		if (!rigid_bound) {
			context->IASetInputLayout(ShadowCasterLayouts[SHADOW_CASTER_RIGID]);
			context->VSSetShader(ShadowCasterVertexShaders[SHADOW_CASTER_RIGID], NULL, 0);
			rigid_bound = true;
			bound_vertices = NULL;
			bound_indices = NULL;
		}
		if (bound_vertices == NULL || run.Vertices != bound_vertices || run.Stride != bound_stride) {
			ID3D11Buffer * const buffers[2] = { run.Vertices, VolumeInstances };
			const UINT strides[2] = { run.Stride, VOLUME_INSTANCE_FLOATS * sizeof(float) };
			const UINT offsets[2] = { 0, 0 };
			context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
			bound_vertices = run.Vertices;
			bound_stride = run.Stride;
		}
		if (bound_indices == NULL || run.Indices != bound_indices || run.IndexFormat != bound_format) {
			context->IASetIndexBuffer(run.Indices, run.IndexFormat, 0);
			bound_indices = run.Indices;
			bound_format = run.IndexFormat;
		}
		context->DrawIndexedInstanced(run.IndexCount, 1, run.StartIndex, static_cast<INT>(run.BaseVertex), volume);
		++draws;
	}
	if (VolumeCountMode == 3 && whole_views == 1) {
		context->RSSetViewports(1, &whole_view);
	}
	DrawsMade += draws;
	VolumeStatDraws += draws;
	if (CurrentTarget != NULL) {
		DrawsIntoTargets += draws;
		MaskWhileTargeted |= RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE);
	}
	Forget_Bindings();
	return true;
}

/* (G88f) The outline fills' programs.  The quad from four corners in clip space, made from the view's pixels as
	 the pretransformed program makes a vertex's (ffvertex.cpp); then each sample's colour by its stencil byte. */
static const char OUTLINE_QUAD_VERTEX_PROGRAM[] =
	"cbuffer Quads : register(b0)\n"		// (G347) as many as DX11BackendClass::OUTLINE_QUADS
	"{\n"
	"    float4 Corners[256];\n"
	"};\n"
	"float4 main(uint id : SV_VertexID, uint quad : SV_InstanceID) : SV_Position\n"
	"{\n"
	"    float4 corners = Corners[quad];\n"
	"    float x = ((id & 1) != 0) ? corners.z : corners.x;\n"
	"    float y = ((id & 2) != 0) ? corners.w : corners.y;\n"
	"    return float4(x, y, 0.0, 1.0);\n"
	"}\n";
static const char OUTLINE_FILL_PIXEL_PROGRAM_ONE[] =
	"Texture2D<uint2> Stencil : register(t0);\n"
	"Buffer<float4> Palette : register(t1);\n"
	"float4 main(float4 position : SV_Position) : SV_Target\n"
	"{\n"
	"    uint value = Stencil.Load(int3(int2(position.xy), 0)).g;\n"
	"    float4 colour = Palette[value & 255];\n"
	"    if (colour.a == 0.0)\n"
	"        discard;\n"
	"    return colour;\n"
	"}\n";
static const char OUTLINE_FILL_PIXEL_PROGRAM_SAMPLES[] =
	"Texture2DMS<uint2> Stencil : register(t0);\n"
	"Buffer<float4> Palette : register(t1);\n"
	"float4 main(float4 position : SV_Position, uint sample_index : SV_SampleIndex) : SV_Target\n"
	"{\n"
	"    uint value = Stencil.Load(int2(position.xy), sample_index).g;\n"
	"    float4 colour = Palette[value & 255];\n"
	"    if (colour.a == 0.0)\n"
	"        discard;\n"
	"    return colour;\n"
	"}\n";

void DX11BackendClass::Release_Outline_Fills()
{
	IUnknown ** const held[] = {
		(IUnknown **)&OutlineQuadShader, (IUnknown **)&OutlineFillShader[0], (IUnknown **)&OutlineFillShader[1],
		(IUnknown **)&OutlineQuadConstants, (IUnknown **)&OutlinePaletteView, (IUnknown **)&OutlinePalette,
		(IUnknown **)&OutlineStencilView, (IUnknown **)&OutlineReadOnlyDepth,
		(IUnknown **)&OutlineDepthStencil, (IUnknown **)&OutlineRasterizer,
	};
	for (unsigned index = 0; index < sizeof(held) / sizeof(held[0]); ++index) {
		if (*held[index] != NULL) {
			(*held[index])->Release();
			*held[index] = NULL;
		}
	}
	OutlineDepthOf = NULL;
	OutlineStencilMultisampled = false;
	OutlineRefused = false;
}

bool DX11BackendClass::Draw_Outline_Fills(const unsigned * palette, const float (*rects)[4], unsigned count)
{
	if (Device == NULL || OutlineRefused || palette == NULL || rects == NULL || count == 0 || count > OUTLINE_QUADS) {
		return false;
	}
	ID3D11Device * device = Device->Get_Device();
	ID3D11DeviceContext * context = Device->Get_Context();
	if (OutlineQuadShader == NULL) {
		std::vector<unsigned char> code;
		bool made = Compile_Program(OUTLINE_QUAD_VERTEX_PROGRAM, "outlinequad", VERTEX_PROFILE, code)
			&& SUCCEEDED(device->CreateVertexShader(&code[0], code.size(), NULL, &OutlineQuadShader));
		made = made && Compile_Program(OUTLINE_FILL_PIXEL_PROGRAM_ONE, "outlinefill", PIXEL_PROFILE, code)
			&& SUCCEEDED(device->CreatePixelShader(&code[0], code.size(), NULL, &OutlineFillShader[0]));
		// a program run for each sample (SV_SampleIndex) wants shader model 4.1 or later
		made = made && Compile_Program(OUTLINE_FILL_PIXEL_PROGRAM_SAMPLES, "outlinefillsamples", "ps_4_1", code)
			&& SUCCEEDED(device->CreatePixelShader(&code[0], code.size(), NULL, &OutlineFillShader[1]));
		D3D11_BUFFER_DESC constants;
		memset(&constants, 0, sizeof(constants));
		constants.ByteWidth = OUTLINE_QUADS * 4 * sizeof(float);
		constants.Usage = D3D11_USAGE_DYNAMIC;
		constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		constants.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		made = made && SUCCEEDED(device->CreateBuffer(&constants, NULL, &OutlineQuadConstants));
		D3D11_BUFFER_DESC colours;
		memset(&colours, 0, sizeof(colours));
		colours.ByteWidth = 256 * 4;
		colours.Usage = D3D11_USAGE_DYNAMIC;
		colours.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		colours.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		made = made && SUCCEEDED(device->CreateBuffer(&colours, NULL, &OutlinePalette));
		if (made) {
			D3D11_SHADER_RESOURCE_VIEW_DESC view;
			memset(&view, 0, sizeof(view));
			view.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
			view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
			view.Buffer.FirstElement = 0;
			view.Buffer.NumElements = 256;
			made = SUCCEEDED(device->CreateShaderResourceView(OutlinePalette, &view, &OutlinePaletteView));
		}
		if (!made) {
			Note_Refusal("the device would not make the one-pass outline fill");
			Release_Outline_Fills();
			OutlineRefused = true;
			return false;
		}
	}

	// The depth surface the scene is drawn against now: its stencil as a texture, and a read-only view of it to test
	// against while that texture is bound.
	ID3D11RenderTargetView * target = NULL;
	ID3D11DepthStencilView * depth = NULL;
	context->OMGetRenderTargets(1, &target, &depth);
	if (target == NULL || depth == NULL) {
		if (target != NULL) target->Release();
		if (depth != NULL) depth->Release();
		return false;
	}
	ID3D11Resource * surface = NULL;
	depth->GetResource(&surface);
	bool ready = (surface != NULL);
	if (ready && surface != OutlineDepthOf) {
		// a surface that cannot be read leaves the views of the one that can as they are: the next frame's scene
		D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
		surface->GetType(&dimension);
		D3D11_TEXTURE2D_DESC texture;
		memset(&texture, 0, sizeof(texture));
		if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
			static_cast<ID3D11Texture2D *>(surface)->GetDesc(&texture);
		}
		ready = dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D && texture.Format == DXGI_FORMAT_R24G8_TYPELESS
			&& (texture.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0 && texture.ArraySize == 1;
		if (ready) {
			const bool samples = texture.SampleDesc.Count > 1;
			D3D11_SHADER_RESOURCE_VIEW_DESC stencil;
			memset(&stencil, 0, sizeof(stencil));
			stencil.Format = DXGI_FORMAT_X24_TYPELESS_G8_UINT;
			stencil.ViewDimension = samples ? D3D11_SRV_DIMENSION_TEXTURE2DMS : D3D11_SRV_DIMENSION_TEXTURE2D;
			stencil.Texture2D.MipLevels = 1;
			D3D11_DEPTH_STENCIL_VIEW_DESC read_only;
			memset(&read_only, 0, sizeof(read_only));
			read_only.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
			read_only.ViewDimension = samples ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
			read_only.Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL;
			ID3D11ShaderResourceView * stencil_view = NULL;
			ID3D11DepthStencilView * read_only_view = NULL;
			ready = SUCCEEDED(device->CreateShaderResourceView(surface, &stencil, &stencil_view))
				&& SUCCEEDED(device->CreateDepthStencilView(surface, &read_only, &read_only_view));
			if (ready) {
				if (OutlineStencilView != NULL) {
					OutlineStencilView->Release();
				}
				if (OutlineReadOnlyDepth != NULL) {
					OutlineReadOnlyDepth->Release();
				}
				OutlineStencilView = stencil_view;
				OutlineReadOnlyDepth = read_only_view;
				OutlineDepthOf = surface;
				OutlineStencilMultisampled = samples;
			} else {
				if (stencil_view != NULL) {
					stencil_view->Release();
				}
				if (read_only_view != NULL) {
					read_only_view->Release();
				}
			}
		}
	}
	if (surface != NULL) {
		surface->Release();
	}
	// the fill's states as the render states build them, the depth's own below
	const bool glow = Additive_Glow();
	ID3D11BlendState * const blend = ready ? Blend_State(glow, Alpha_To_Coverage()) : NULL;
	if (ready && OutlineDepthStencil == NULL) {
		/* a sample with bit 7 set and a colour's number under it (past 0x80: a building's own samples, 0x80 and nothing
			 under, have no fill and need no program), and nothing written; the depth is not tested (the quads' depth test
			 was ALWAYS) */
		D3D11_DEPTH_STENCIL_DESC description;
		memset(&description, 0, sizeof(description));
		description.DepthEnable = FALSE;
		description.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
		description.DepthFunc = D3D11_COMPARISON_ALWAYS;
		description.StencilEnable = TRUE;
		description.StencilReadMask = 0xff;
		description.StencilWriteMask = 0x00;
		description.FrontFace.StencilFailOp = D3D11_STENCIL_OP_KEEP;
		description.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
		description.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
		description.FrontFace.StencilFunc = D3D11_COMPARISON_LESS;	// 0x80 < the sample's byte
		description.BackFace = description.FrontFace;
		if (FAILED(device->CreateDepthStencilState(&description, &OutlineDepthStencil))) {
			OutlineDepthStencil = NULL;
		}
	}
	ID3D11RasterizerState * rasterizer = NULL;
	if (ready) {
		D3D11_RASTERIZER_DESC description;
		RenderStates.Build_Rasterizer_Description(description);
		description.CullMode = D3D11_CULL_NONE;		// the quad's own corners, whichever way round they come out
		if (OutlineRasterizer == NULL || memcmp(&description, &OutlineRasterizerDescription, sizeof(description)) != 0) {
			if (OutlineRasterizer != NULL) {
				OutlineRasterizer->Release();
				OutlineRasterizer = NULL;
			}
			if (SUCCEEDED(device->CreateRasterizerState(&description, &OutlineRasterizer))) {
				OutlineRasterizerDescription = description;
			} else {
				OutlineRasterizer = NULL;
			}
		}
		rasterizer = OutlineRasterizer;
	}
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (!ready || blend == NULL || OutlineDepthStencil == NULL || rasterizer == NULL
			|| FAILED(context->Map(OutlinePalette, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		target->Release();
		depth->Release();
		return false;
	}
	// the colours as a quad's vertex colour carried them (D3DCOLOR, 0xAARRGGBB), in the palette's R, G, B, A order
	unsigned char * const bytes = static_cast<unsigned char *>(mapped.pData);
	for (unsigned entry = 0; entry < 256; ++entry) {
		const unsigned colour = palette[entry];
		bytes[entry * 4 + 0] = static_cast<unsigned char>((colour >> 16) & 0xff);
		bytes[entry * 4 + 1] = static_cast<unsigned char>((colour >> 8) & 0xff);
		bytes[entry * 4 + 2] = static_cast<unsigned char>(colour & 0xff);
		bytes[entry * 4 + 3] = static_cast<unsigned char>((colour >> 24) & 0xff);
	}
	context->Unmap(OutlinePalette, 0);
	if (FAILED(context->Map(OutlineQuadConstants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		target->Release();
		depth->Release();
		return false;
	}
	{
		// as the pretransformed program: the pixels by the viewport's inverse, then into clip space
		const float inverse_x = 1.0f / static_cast<float>(ViewportWidth);
		const float inverse_y = 1.0f / static_cast<float>(ViewportHeight);
		float (* const quads)[4] = static_cast<float (*)[4]>(mapped.pData);
		for (unsigned quad = 0; quad < count; ++quad) {
			const float * const rect = rects[quad];
			const float corners[4] = {
				(rect[0] * inverse_x) * 2.0f - 1.0f, 1.0f - (rect[1] * inverse_y) * 2.0f,
				(rect[2] * inverse_x) * 2.0f - 1.0f, 1.0f - (rect[3] * inverse_y) * 2.0f };
			memcpy(quads[quad], corners, sizeof(corners));
		}
	}
	context->Unmap(OutlineQuadConstants, 0);

	const float gain[4] = { AdditiveGain, AdditiveGain, AdditiveGain, 1.0f };
	context->OMSetRenderTargets(1, &target, OutlineReadOnlyDepth);
	context->OMSetBlendState(blend, glow ? gain : NULL, 0xffffffff);
	context->OMSetDepthStencilState(OutlineDepthStencil, 0x80);
	context->RSSetState(rasterizer);
	context->IASetInputLayout(NULL);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	context->VSSetShader(OutlineQuadShader, NULL, 0);
	context->VSSetConstantBuffers(0, 1, &OutlineQuadConstants);
	context->PSSetShader(OutlineFillShader[OutlineStencilMultisampled ? 1 : 0], NULL, 0);
	ID3D11ShaderResourceView * const views[2] = { OutlineStencilView, OutlinePaletteView };
	context->PSSetShaderResources(0, 2, views);
	context->DrawInstanced(4, count, 0, 0);
	// the stencil's view off before the depth can be written again, and the depth put back
	ID3D11ShaderResourceView * const none[2] = { NULL, NULL };
	context->PSSetShaderResources(0, 2, none);
	context->OMSetRenderTargets(1, &target, depth);
	target->Release();
	depth->Release();
	++DrawsMade;
	if (CurrentTarget != NULL) {
		++DrawsIntoTargets;
		MaskWhileTargeted |= RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE);
	}
	Forget_Bindings();
	return true;
}

/* (G234, 2026-12-22) The classic shadows out of a picture the sun takes.  Of the 14 milliseconds the card took for a picture of a big
	 battle at twice the screen's size (64 computer players, eight samples a pixel) the shadow volumes were 6.4: thousands of tall
	 shapes, each filled twice, the samples of the stencil counted up and down.  Here the sun's casters are drawn once, small, and the
	 finished picture is asked once a pixel: is something nearer the sun than what stands here?  What is darkened, and by how much, is as
	 the volumes have it.

	 First the shapes the casters are drawn from, one after another in two buffers of the card's.  They are the shadow volumes' own:
	 every mesh a volume is made from, and nothing else, so the same things cast a shadow. */
static const unsigned SUN_SHAPE_FIRST_VERTICES = 262144;
static const unsigned SUN_SHAPE_FIRST_INDICES = 524288;
static const unsigned SUN_FIRST_BLOCKS = 32768;
static const unsigned SUN_FIRST_PLACES = 4096;
static const unsigned SUN_ROWS_A_BLOCK = 3;

void DX11BackendClass::Release_Sun_Shapes()
{
	if (SunShapeVertices != NULL) {
		SunShapeVertices->Release();
		SunShapeVertices = NULL;
	}
	if (SunShapeIndices != NULL) {
		SunShapeIndices->Release();
		SunShapeIndices = NULL;
	}
	SunShapeVertexCapacity = SunShapeIndexCapacity = 0;
	Forget_Sun_Shapes();
}

void DX11BackendClass::Forget_Sun_Shapes()
{
	SunShapeVertexCount = SunShapeIndexCount = 0;
	++SunShapesGeneration;
}

bool DX11BackendClass::Grow_Sun_Shapes(ID3D11Buffer ** buffer, unsigned & capacity, unsigned used, unsigned wanted, unsigned first,
	unsigned bytes, unsigned bind)
{
	if (*buffer != NULL && wanted <= capacity) {
		return true;
	}
	unsigned grown = (capacity != 0) ? capacity : first;
	while (grown < wanted) {
		grown *= 2;
	}
	D3D11_BUFFER_DESC description;
	memset(&description, 0, sizeof(description));
	description.ByteWidth = grown * bytes;
	description.Usage = D3D11_USAGE_DEFAULT;
	description.BindFlags = bind;
	ID3D11Buffer * larger = NULL;
	if (FAILED(Device->Get_Device()->CreateBuffer(&description, NULL, &larger))) {
		Note_Refusal("the device refused a buffer for the sun's casters");
		return false;
	}
	if (*buffer != NULL) {
		if (used != 0) {
			D3D11_BOX box;
			box.left = 0;
			box.right = used * bytes;
			box.top = box.front = 0;
			box.bottom = box.back = 1;
			Device->Get_Context()->CopySubresourceRegion(larger, 0, 0, 0, 0, *buffer, 0, &box);
		}
		(*buffer)->Release();
	}
	*buffer = larger;
	capacity = grown;
	return true;
}

bool DX11BackendClass::Upload_Sun_Shape(const ShadowSkinVertex * vertices, unsigned vertex_count, const unsigned * indices,
	unsigned index_count, unsigned & first_vertex, unsigned & first_index)
{
	if (Device == NULL || vertex_count == 0 || index_count == 0
		|| !Grow_Sun_Shapes(&SunShapeVertices, SunShapeVertexCapacity, SunShapeVertexCount, SunShapeVertexCount + vertex_count,
			SUN_SHAPE_FIRST_VERTICES, sizeof(ShadowSkinVertex), D3D11_BIND_VERTEX_BUFFER)
		|| !Grow_Sun_Shapes(&SunShapeIndices, SunShapeIndexCapacity, SunShapeIndexCount, SunShapeIndexCount + index_count,
			SUN_SHAPE_FIRST_INDICES, sizeof(unsigned), D3D11_BIND_INDEX_BUFFER)) {
		return false;
	}
	D3D11_BOX box;
	box.top = box.front = 0;
	box.bottom = box.back = 1;
	box.left = SunShapeVertexCount * sizeof(ShadowSkinVertex);
	box.right = (SunShapeVertexCount + vertex_count) * sizeof(ShadowSkinVertex);
	Device->Get_Context()->UpdateSubresource(SunShapeVertices, 0, &box, vertices, 0, 0);
	box.left = SunShapeIndexCount * sizeof(unsigned);
	box.right = (SunShapeIndexCount + index_count) * sizeof(unsigned);
	Device->Get_Context()->UpdateSubresource(SunShapeIndices, 0, &box, indices, 0, 0);
	first_vertex = SunShapeVertexCount;
	first_index = SunShapeIndexCount;
	SunShapeVertexCount += vertex_count;
	SunShapeIndexCount += index_count;
	return true;
}

/* A caster is one draw however many meshes it has: each of its points names the block that places it, a mesh's or a bone's, and the
	 caster's own blocks begin where its instance says.  A hidden mesh's block is all noughts, which leaves its faces no size. */
#define SUN_CASTER_SEEN "struct Seen { float4 Position : SV_Position; nointerpolation float Deepest : DEEPEST; };\n"
static const char SUN_CASTER_VERTEX_PROGRAM[] =
	SUN_CASTER_SEEN
	"Buffer<float4> Blocks : register(t0);\n"
	"cbuffer Sun : register(b0) { row_major float4x4 SunFromWorld; };\n"
	"struct Caster\n"
	"{\n"
	"    float3 Position : POSITION;\n"
	"    uint Block : BLOCK;\n"
	"    uint First : FIRSTBLOCK;\n"
	"};\n"
	"Seen main(Caster caster)\n"
	"{\n"
	"    Seen seen;\n"
	"    uint row = ((caster.First & 0xffffff) + caster.Block) * 3;\n"
	"    float4 p = float4(caster.Position, 1.0);\n"
	"    float4 world = float4(dot(Blocks[row], p), dot(Blocks[row + 1], p), dot(Blocks[row + 2], p), 1.0);\n"
	"    seen.Position = mul(world, SunFromWorld);\n"
	"    seen.Deepest = float(caster.First >> 24) / 255.0;\n"
	"    return seen;\n"
	"}\n";

/* (G334) The ground casts no shadow in this game, so the light that passes a house went on through the rock the house stands on, and
	 where the ground lies far below, as beside Hotstepper's stars, houses nobody saw lay as dark shapes on open ground.  EA's volumes end
	 at the foot of what casts them.  So each caster writes beside its depths how deep its shadow may go. */
static const char SUN_FLOOR_PIXEL_PROGRAM[] =
	SUN_CASTER_SEEN
	"float4 main(Seen seen) : SV_Target\n"
	"{\n"
	"    return float4(seen.Deepest, 0.0, 0.0, 0.0);\n"
	"}\n";

void DX11BackendClass::Release_Sun_Map()
{
	IUnknown ** const held[] = {
		(IUnknown **)&SunFloorShader, (IUnknown **)&SunFloorTexture, (IUnknown **)&SunFloorTarget, (IUnknown **)&SunFloorSurface,
		(IUnknown **)&SunCasterShader, (IUnknown **)&SunCasterLayout, (IUnknown **)&SunCasterConstants, (IUnknown **)&SunBlocksView,
		(IUnknown **)&SunBlocks, (IUnknown **)&SunPlaces, (IUnknown **)&SunMapTexture, (IUnknown **)&SunMapDepth,
		(IUnknown **)&SunMapSurface,
	};
	for (unsigned index = 0; index < sizeof(held) / sizeof(held[0]); ++index) {
		if (*held[index] != NULL) {
			(*held[index])->Release();
			*held[index] = NULL;
		}
	}
	Let_Rests_Go(SunBlocksRests);		// (G426)
	Let_Rests_Go(SunPlacesRests);
	SunBlockCapacity = SunPlaceCapacity = 0;
	SunBlocksOpen = false;
	SunMapWidth = SunMapHeight = SunMapAims = SunMapDrawn = 0;
	SunMapRefused = false;
}

bool DX11BackendClass::Make_Sun_Map(unsigned width, unsigned height, unsigned aims)
{
	if (SunMapRefused) {
		return false;
	}
	ID3D11Device * device = Device->Get_Device();
	bool made = true;
	if (SunCasterShader == NULL) {
		const D3D11_INPUT_ELEMENT_DESC elements[] = {
			{ "POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "BLOCK", 0, DXGI_FORMAT_R32_UINT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0 },
			{ "FIRSTBLOCK", 0, DXGI_FORMAT_R32_UINT, 1, 0, D3D11_INPUT_PER_INSTANCE_DATA, 1 },
		};
		std::vector<unsigned char> code;
		D3D11_BUFFER_DESC constants;
		memset(&constants, 0, sizeof(constants));
		constants.ByteWidth = 16 * sizeof(float);
		constants.Usage = D3D11_USAGE_DYNAMIC;
		constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		constants.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		made = Compile_Program(SUN_CASTER_VERTEX_PROGRAM, "suncaster", VERTEX_PROFILE, code)
			&& SUCCEEDED(device->CreateVertexShader(&code[0], code.size(), NULL, &SunCasterShader))
			&& SUCCEEDED(device->CreateInputLayout(elements, sizeof(elements) / sizeof(elements[0]), &code[0], code.size(), &SunCasterLayout))
			&& SUCCEEDED(device->CreateBuffer(&constants, NULL, &SunCasterConstants))
			&& Compile_Program(SUN_FLOOR_PIXEL_PROGRAM, "sunfloor", PIXEL_PROFILE, code)
			&& SUCCEEDED(device->CreatePixelShader(&code[0], code.size(), NULL, &SunFloorShader));
	}
	// room for the second sun's picture once there was one: the vehicles it is for come and go with the view
	if (made && (SunMapSurface == NULL || SunMapWidth != width || SunMapHeight != height || SunMapAims < aims)) {
		IUnknown ** const held[] = { (IUnknown **)&SunMapTexture, (IUnknown **)&SunMapDepth, (IUnknown **)&SunMapSurface,
			(IUnknown **)&SunFloorTexture, (IUnknown **)&SunFloorTarget, (IUnknown **)&SunFloorSurface };
		for (unsigned index = 0; index < 6; ++index) {
			if (*held[index] != NULL) {
				(*held[index])->Release();
				*held[index] = NULL;
			}
		}
		D3D11_TEXTURE2D_DESC surface;
		memset(&surface, 0, sizeof(surface));
		surface.Width = width;
		surface.Height = height * aims;
		surface.MipLevels = 1;
		surface.ArraySize = 1;
		surface.Format = DXGI_FORMAT_R16_TYPELESS;		// a step of it is a twentieth of a unit of height, and at the screen's size it is 100 megabytes a sun
		surface.SampleDesc.Count = 1;
		surface.Usage = D3D11_USAGE_DEFAULT;
		surface.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
		D3D11_DEPTH_STENCIL_VIEW_DESC drawing;
		memset(&drawing, 0, sizeof(drawing));
		drawing.Format = DXGI_FORMAT_D16_UNORM;
		drawing.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
		D3D11_SHADER_RESOURCE_VIEW_DESC reading;
		memset(&reading, 0, sizeof(reading));
		reading.Format = DXGI_FORMAT_R16_UNORM;
		reading.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		reading.Texture2D.MipLevels = 1;
		made = SUCCEEDED(device->CreateTexture2D(&surface, NULL, &SunMapSurface))
			&& SUCCEEDED(device->CreateDepthStencilView(SunMapSurface, &drawing, &SunMapDepth))
			&& SUCCEEDED(device->CreateShaderResourceView(SunMapSurface, &reading, &SunMapTexture));
		surface.Format = DXGI_FORMAT_R8_UNORM;		// (G334)
		surface.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
		made = made && SUCCEEDED(device->CreateTexture2D(&surface, NULL, &SunFloorSurface))
			&& SUCCEEDED(device->CreateRenderTargetView(SunFloorSurface, NULL, &SunFloorTarget))
			&& SUCCEEDED(device->CreateShaderResourceView(SunFloorSurface, NULL, &SunFloorTexture));
		SunMapWidth = width;
		SunMapHeight = height;
		SunMapAims = aims;
	}
	if (!made) {
		Note_Refusal("the device would not make the sun's picture");
		Release_Sun_Map();
		SunMapRefused = true;
	}
	return made;
}

bool DX11BackendClass::Make_Sun_Room(unsigned block_count, unsigned place_count)
{
	ID3D11Device * device = Device->Get_Device();
	bool made = true;
	if (SunBlockCapacity < block_count || SunBlocks == NULL) {
		if (SunBlocksView != NULL) {
			SunBlocksView->Release();
			SunBlocksView = NULL;
		}
		if (SunBlocks != NULL) {
			SunBlocks->Release();
			SunBlocks = NULL;
		}
		unsigned capacity = SUN_FIRST_BLOCKS;
		while (capacity < block_count) {
			capacity *= 2;
		}
		D3D11_BUFFER_DESC buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.ByteWidth = capacity * SUN_ROWS_A_BLOCK * 4 * sizeof(float);
		buffer.Usage = D3D11_USAGE_DYNAMIC;
		buffer.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		D3D11_SHADER_RESOURCE_VIEW_DESC view;
		memset(&view, 0, sizeof(view));
		view.Format = DXGI_FORMAT_R32G32B32A32_FLOAT;
		view.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
		view.Buffer.FirstElement = 0;
		view.Buffer.NumElements = capacity * SUN_ROWS_A_BLOCK;
		made = SUCCEEDED(device->CreateBuffer(&buffer, NULL, &SunBlocks))
			&& SUCCEEDED(device->CreateShaderResourceView(SunBlocks, &view, &SunBlocksView));
		SunBlockCapacity = made ? capacity : 0;
	}
	if (made && (SunPlaceCapacity < place_count || SunPlaces == NULL)) {
		if (SunPlaces != NULL) {
			SunPlaces->Release();
			SunPlaces = NULL;
		}
		unsigned capacity = SUN_FIRST_PLACES;
		while (capacity < place_count) {
			capacity *= 2;
		}
		D3D11_BUFFER_DESC buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.ByteWidth = capacity * sizeof(unsigned);
		buffer.Usage = D3D11_USAGE_DYNAMIC;
		buffer.BindFlags = D3D11_BIND_VERTEX_BUFFER;
		buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		made = SUCCEEDED(device->CreateBuffer(&buffer, NULL, &SunPlaces));
		SunPlaceCapacity = made ? capacity : 0;
	}
	if (!made) {
		Note_Refusal("the device refused the sun's casters' places");
		SunMapRefused = true;
	}
	return made;
}

float * DX11BackendClass::Open_Sun_Blocks(unsigned block_count, unsigned & room)
{
	Close_Sun_Blocks();
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (Device == NULL || SunMapRefused || !Make_Sun_Room(block_count, 1)
		|| !Map_In_Turn(SunBlocksRests, SunBlocks, &SunBlocksView, mapped)) {
		return NULL;
	}
	SunBlocksOpen = true;
	room = SunBlockCapacity;
	return static_cast<float *>(mapped.pData);
}

void DX11BackendClass::Close_Sun_Blocks()
{
	if (SunBlocksOpen) {
		SunBlocksOpen = false;
		if (Device != NULL && SunBlocks != NULL) {
			Device->Get_Context()->Unmap(SunBlocks, 0);
		}
	}
}

bool DX11BackendClass::Draw_Sun_Map(unsigned map_width, unsigned map_height, const SunAim * aims, unsigned aim_count, const float * blocks,
	unsigned block_count, const unsigned * places, unsigned place_count, const SunShapeRun * runs)
{
	Close_Sun_Blocks();
	unsigned run_count = 0;
	bool fits = Device != NULL && aim_count != 0 && aim_count <= SUN_AIMS;
	for (unsigned which = 0; which < aim_count && fits; ++which) {
		fits = aims[which].Width != 0 && aims[which].Height != 0 && aims[which].Width <= map_width && aims[which].Height <= map_height;
		run_count += aims[which].RunCount;
	}
	if (!fits || !Make_Sun_Map(map_width, map_height, aim_count) || !Make_Sun_Room(block_count, place_count)
		|| (run_count != 0 && (SunShapeVertices == NULL || SunShapeIndices == NULL))) {
		return false;
	}

	/* The faces turned to the sun alone, as a volume has its silhouette from them alone: a building's far wall lies behind its roof
		 and is dark, and so is a plate's underside.  Each lies where it stands: that nothing shades itself is seen to where it is asked
		 (SUN_SHADE_COMMON).  What stands higher than the picture reaches is drawn at its top, not cut away. */
	D3D11_RASTERIZER_DESC faces;
	memset(&faces, 0, sizeof(faces));
	faces.FillMode = D3D11_FILL_SOLID;
	faces.CullMode = D3D11_CULL_FRONT;		// Direct3D 9's D3DCULL_CW, the models' own
	faces.DepthClipEnable = FALSE;
	D3D11_DEPTH_STENCIL_DESC nearest;
	memset(&nearest, 0, sizeof(nearest));
	nearest.DepthEnable = TRUE;
	nearest.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	nearest.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	nearest.StencilReadMask = nearest.StencilWriteMask = 0xff;
	nearest.FrontFace.StencilFailOp = nearest.FrontFace.StencilDepthFailOp = nearest.FrontFace.StencilPassOp = D3D11_STENCIL_OP_KEEP;
	nearest.FrontFace.StencilFunc = D3D11_COMPARISON_ALWAYS;
	nearest.BackFace = nearest.FrontFace;
	ID3D11RasterizerState * const rasterizer = Rasterizer_State_Of(faces);
	ID3D11DepthStencilState * const depth_stencil = Depth_Stencil_State_Of(nearest);
	if (rasterizer == NULL || depth_stencil == NULL) {
		return false;
	}

	ID3D11DeviceContext * context = Device->Get_Context();
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (block_count != 0 && blocks != NULL) {		// (G284) NULL: they are there already
		if (!Map_In_Turn(SunBlocksRests, SunBlocks, &SunBlocksView, mapped)) {
			return false;
		}
		memcpy(mapped.pData, blocks, block_count * SUN_ROWS_A_BLOCK * 4 * sizeof(float));
		context->Unmap(SunBlocks, 0);
	}
	if (place_count != 0) {
		if (!Map_In_Turn(SunPlacesRests, SunPlaces, NULL, mapped)) {
			return false;
		}
		memcpy(mapped.pData, places, place_count * sizeof(unsigned));
		context->Unmap(SunPlaces, 0);
	}

	ID3D11RenderTargetView * target = NULL;
	ID3D11DepthStencilView * depth = NULL;
	context->OMGetRenderTargets(1, &target, &depth);
	D3D11_VIEWPORT saved;
	UINT saved_count = 1;
	context->RSGetViewports(&saved_count, &saved);
	ID3D11ShaderResourceView * const none[DX11_BACKEND_TEXTURE_STAGES] = { NULL };
	context->PSSetShaderResources(0, DX11_BACKEND_TEXTURE_STAGES, none);
	const float nought[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	context->OMSetRenderTargets(1, &SunFloorTarget, SunMapDepth);		// (G334)
	context->OMSetBlendState(NULL, NULL, 0xffffffff);
	context->ClearRenderTargetView(SunFloorTarget, nought);
	context->ClearDepthStencilView(SunMapDepth, D3D11_CLEAR_DEPTH, 1.0f, 0);
	context->OMSetDepthStencilState(depth_stencil, 0);
	context->RSSetState(rasterizer);
	context->IASetInputLayout(SunCasterLayout);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->VSSetShader(SunCasterShader, NULL, 0);
	context->PSSetShader(SunFloorShader, NULL, 0);
	context->VSSetConstantBuffers(0, 1, &SunCasterConstants);
	context->VSSetShaderResources(0, 1, &SunBlocksView);
	ID3D11Buffer * const buffers[2] = { SunShapeVertices, SunPlaces };
	const UINT strides[2] = { sizeof(ShadowSkinVertex), sizeof(unsigned) };
	const UINT offsets[2] = { 0, 0 };
	context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
	context->IASetIndexBuffer(SunShapeIndices, DXGI_FORMAT_R32_UINT, 0);
	bool drawn = true;
	for (unsigned which = 0; which < aim_count; ++which) {
		const SunAim & aim = aims[which];
		drawn = drawn && SUCCEEDED(context->Map(SunCasterConstants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
		if (!drawn) {
			break;
		}
		memcpy(mapped.pData, aim.SunFromWorld, 16 * sizeof(float));
		context->Unmap(SunCasterConstants, 0);
		D3D11_VIEWPORT viewport;
		viewport.TopLeftX = 0.0f;
		viewport.TopLeftY = static_cast<float>(which * SunMapHeight);
		viewport.Width = static_cast<float>(aim.Width);
		viewport.Height = static_cast<float>(aim.Height);
		viewport.MinDepth = 0.0f;
		viewport.MaxDepth = 1.0f;
		context->RSSetViewports(1, &viewport);
		for (unsigned index = 0; index < aim.RunCount; ++index) {
			const SunShapeRun & run = runs[aim.FirstRun + index];
			context->DrawIndexedInstanced(run.IndexCount, run.PlaceCount, run.StartIndex, static_cast<INT>(run.BaseVertex), run.FirstPlace);
		}
		memcpy(SunFromWorld[which], aim.SunFromWorld, sizeof(SunFromWorld[which]));
		SunUnitOfHeight[which] = aim.UnitOfHeight;
		SunFloorStep[which] = aim.FloorStep;
		SunMapDrawnWidth[which] = aim.Width;
		SunMapDrawnHeight[which] = aim.Height;
	}
	SunMapDrawn = drawn ? aim_count : 0;
	DrawsMade += run_count;
	ID3D11ShaderResourceView * const no_view = NULL;
	context->VSSetShaderResources(0, 1, &no_view);
	context->OMSetRenderTargets(1, &target, depth);
	if (saved_count == 1) {
		context->RSSetViewports(1, &saved);
	}
	if (target != NULL) {
		target->Release();
	}
	if (depth != NULL) {
		depth->Release();
	}
	Forget_Bindings();
	return drawn;
}

static const char SUN_SHADE_VERTEX_PROGRAM[] =
	"float4 main(uint id : SV_VertexID) : SV_Position\n"
	"{\n"
	"    return float4((id & 1) ? 3.0 : -1.0, (id & 2) ? -3.0 : 1.0, 0.0, 1.0);\n"
	"}\n";
#define SUN_SHADE_CONSTANTS \
	"cbuffer SunShade : register(b0)\n" \
	"{\n" \
	"    row_major float4x4 SunFromClip[2];\n" \
	"    float4 Unit[2];\n"		/* a place in clip space times this, over its w before the sun: a unit of height, as depth of the picture */ \
	"    float4 Map[2];\n"			/* of each sun's picture: the share of the map it is drawn into, across and down, and where its part begins */ \
	"    float4 Texels[2];\n"	/* half its texels across and down, how many units of the world one is wide a unit of w, and (G334) the step of the depths a shadow ends at */ \
	"    float4 View;\n"			/* one over the target's width and height, and its corner */ \
	"    float4 Shade;\n"		/* the shadow's colour and alpha */ \
	"    float4 Step;\n"		/* a texel of the map across and down; z: four looks a pixel; w: there is a second picture */ \
	"    float4 Plain;\n"		/* how far from flat a pixel may be: a share of (y minus the depth); z: the edges in red; w: texels squared a pixel, by which a face near the sun's rays is measured */ \
	"    uint4 Tiles;\n"			/* the squares of the target the edges are noted by: how many in a row, and how many pixels wide; z: what is lit is drawn over as well (a test); w: how wide the squares of Set_Sun_Squares are */ \
	"};\n"
/* (G238) The squares an edge runs through, and none of the others: an instance is a square. */
static const char SUN_SHADE_TILE_PROGRAM[] =
	SUN_SHADE_CONSTANTS
	"Buffer<uint> EdgeTiles : register(t0);\n"
	"float4 main(uint corner : SV_VertexID, uint tile : SV_InstanceID) : SV_Position\n"
	"{\n"
	"    if (EdgeTiles[tile] == 0) return float4(-2.0, -2.0, 0.0, 1.0);\n"
	"    float2 at = float2(tile % Tiles.x + (corner & 1), tile / Tiles.x + (corner >> 1)) * float(Tiles.y);\n"
	"    return float4((at.x - View.z) * View.x * 2.0 - 1.0, 1.0 - (at.y - View.w) * View.y * 2.0, 0.0, 1.0);\n"
	"}\n";
/* (G331) The squares a shadow can reach, and none of the others: an instance is a stretch of them in one row. */
static const char SUN_SHADE_SQUARE_PROGRAM[] =
	SUN_SHADE_CONSTANTS
	"Buffer<uint> Stretches : register(t0);\n"
	"float4 main(uint corner : SV_VertexID, uint which : SV_InstanceID) : SV_Position\n"
	"{\n"
	"    uint stretch = Stretches[which];\n"
	"    float2 at = float2((corner & 1) ? (stretch >> 10) & 1023 : stretch & 1023, (stretch >> 20) + (corner >> 1)) * float(Tiles.w);\n"
	"    return float4(at.x * View.x * 2.0 - 1.0, 1.0 - at.y * View.y * 2.0, 0.0, 1.0);\n"
	"}\n";
/* What a pixel shows is a piece of some flat face, and how that face lies to the sun is as good as known: its samples' depths say how it
	 runs away across the pixel, and so where the pixel's neighbours on it lie in the sun's picture (`across` and `down`, in texels and
	 depth).  Two things come from it (G236).

	 How far the face climbs from one texel to the next: each of the texels looked at is held against the face as it is there, not against
	 the pixel's own depth, so that a face does not shade itself in stripes and yet every shadow begins at the very foot of what casts it.

	 And whether the sun sees this side of it at all.  A fence has no thickness: the side turned to the sun and the one behind it are the
	 same face of the picture, and which of the two is asked for only the pixel knows.  The one turned away is asked from a little behind
	 itself instead, where its own other side stands before the sun, and is dark, as a shadow volume leaves it: dark as soon as one of the
	 texels says so, for along such a wall there may be only one of them.

	 (G243) A wall that stands along the sun's rays is a line in the sun's picture, its own roof on the one side of it and nothing on the
	 other, and whichever texel is asked says one or the other: it came out stippled.  There are many, for houses stand at 45 degrees to
	 the map as its sun does.  So the nearer a face comes to that, the further before itself it is asked (`shift`: across the line, on the
	 side the light comes along), and the less its climb counts, which is endless there.  Then it is light unless something else stands
	 before it.  Turned away a little more than its depths can be wrong about (`edge`), such a wall is dark, found by the texels along its
	 line, for of a fence with no thickness little more than the line is in the picture; between the two the one answer goes over into the
	 other.  And how such a face lies is asked of the pixels eight or three away on either hand as well, where the three lie on one face: of
	 its own eight depths, a sixteen millionth apart, it is not sure enough. */
#define SUN_SHADE_COMMON \
	"Texture2D<float> SunMap : register(t1);\n" \
	"Texture2D<float> SunFloors : register(t2);\n"		/* (G334) how deep the shadow of what stands there goes: nought, for ever; else one less than its 255th times FloorStep under the picture's top */ \
	"static float Below = 0.0;\n"			/* how far under that top the place asked for lies */ \
	"static float FloorStep = 1.0;\n" \
	"SamplerState SunTexels : register(s0);\n" \
	SUN_SHADE_CONSTANTS \
	"struct Lie { float3 place; float w; float unit; float turned; float2 rise; };\n"		/* where the face is in the sun's picture, a unit of height there, how it is turned (texels squared a pixel, under nought: away) and its climb times that */ \
	"Lie lie_to(uint aim, float4 seen, float2 slope)\n" \
	"{\n" \
	"    Lie lie;\n" \
	"    float4 sun = mul(seen, SunFromClip[aim]);\n" \
	"    lie.w = sun.w;\n" \
	"    lie.place = sun.xyz / sun.w;\n" \
	"    lie.unit = dot(seen, Unit[aim]) / sun.w;\n" \
	"    float4 right = SunFromClip[aim][0] * (2.0 * View.x) + SunFromClip[aim][2] * slope.x;\n" \
	"    float4 below = SunFromClip[aim][1] * (-2.0 * View.y) + SunFromClip[aim][2] * slope.y;\n" \
	"    float3 texels = float3(Texels[aim].x, -Texels[aim].y, 1.0) / sun.w;\n" \
	"    float3 across = (right.xyz - lie.place * right.w) * texels;\n" \
	"    float3 down = (below.xyz - lie.place * below.w) * texels;\n" \
	"    lie.turned = across.x * down.y - across.y * down.x;\n" \
	"    lie.rise = float2(across.z * down.y - down.z * across.y, down.z * across.x - across.z * down.x);\n" \
	"    return lie;\n" \
	"}\n" \
	"float2 slope_by(int2 at, int apart, float depth, float2 slope, out float2 same)\n"		/* by the pixels so far away on either hand, where both show the very same face: the three lie in one line then */ \
	"{\n" \
	"    float2 ahead = float2(middle_of(at + int2(apart, 0)), middle_of(at + int2(0, apart))) - depth;\n" \
	"    float2 back = depth - float2(middle_of(at - int2(apart, 0)), middle_of(at - int2(0, apart)));\n" \
	"    same = step(abs(ahead - back), 1.5e-7) * step(abs(ahead - float(apart) * slope), 1.5e-7 * float(apart));\n" \
	"    return (ahead + back) / (2.0 * float(apart));\n" \
	"}\n" \
	"float2 sure_slope(int2 at, float depth, float2 slope)\n" \
	"{\n" \
	"    float2 same;\n" \
	"    float2 surer = slope_by(at, 8, depth, slope, same);\n" \
	"    [branch] if (min(same.x, same.y) < 1.0) {\n" \
	"        float2 nearer;\n" \
	"        float2 by = slope_by(at, 3, depth, slope, nearer);\n" \
	"        surer = lerp(lerp(slope, by, nearer), surer, same);\n" \
	"    }\n" \
	"    return surer;\n" \
	"}\n" \
	"float lit_look(float2 texel, float2 from_asked, float asked, float2 climb, bool away)\n"		/* four texels, weighed by how near each lies */ \
	"{\n" \
	"    float2 first = floor(texel - 0.5);\n" \
	"    float2 share = texel - 0.5 - first;\n" \
	"    float4 held = SunMap.Gather(SunTexels, (first + 1.0) * Step.xy);\n" \
	"    float2 beside = from_asked - share;\n" \
	"    float4 face = asked + climb.x * (beside.x + float4(0.0, 1.0, 1.0, 0.0)) + climb.y * (beside.y + float4(1.0, 1.0, 0.0, 0.0));\n" \
	"    float4 lit = step(away ? face : min(face, asked), held);\n"		/* what is lower than the place itself shades it from nowhere */ \
	"    [branch] if (dot(lit, float4(1.0, 1.0, 1.0, 1.0)) < 4.0) {\n" \
	"        float4 floors = SunFloors.Gather(SunTexels, (first + 1.0) * Step.xy) * 255.0;\n" \
	"        lit = max(lit, step(0.5, floors) * step((floors - 1.0) * FloorStep, float4(Below, Below, Below, Below)));\n" \
	"    }\n" \
	"    return away ? min(min(lit.x, lit.y), min(lit.z, lit.w)) : lerp(lerp(lit.w, lit.z, share.x), lerp(lit.x, lit.y, share.x), share.y);\n" \
	"}\n" \
	"float lit_looks(float2 at, float asked, float2 climb, bool away, bool four, float2 one, float2 other)\n" \
	"{\n" \
	"    float lit;\n" \
	"    [branch] if (four) {\n" \
	"        float4 each = float4(lit_look(at - one, -one, asked, climb, away),\n" \
	"            lit_look(at + other, other, asked, climb, away),\n" \
	"            lit_look(at - other, -other, asked, climb, away),\n" \
	"            lit_look(at + one, one, asked, climb, away));\n" \
	"        lit = away ? min(min(each.x, each.y), min(each.z, each.w)) : dot(each, float4(0.25, 0.25, 0.25, 0.25));\n" \
	"    } else {\n" \
	"        lit = lit_look(at, float2(0.0, 0.0), asked, climb, away);\n" \
	"    }\n" \
	"    return lit;\n" \
	"}\n" \
	"float lit_by(uint aim, Lie lie, bool known, bool four)\n" \
	"{\n" \
	"    Below = lie.place.z / lie.unit;\n" \
	"    FloorStep = Texels[aim].w;\n" \
	"    float2 at = (float2(0.5 * lie.place.x + 0.5, 0.5 - 0.5 * lie.place.y) * Map[aim].xy + Map[aim].zw) / Step.xy;\n" \
	"    float lit;\n" \
	"    [branch] if (known) {\n" \
	"        float turned = lie.turned / Plain.w;\n" \
	"        float edge = max(0.25, 0.85 * lie.w * Texels[aim].z);\n" \
	"        float along = saturate(0.5 * (max(2.0, 3.0 * edge) + 2.0 - abs(turned)));\n"		/* one: along the rays */ \
	"        float dark = saturate(0.5 * (-turned / edge - 1.0));\n" \
	"        float loose = 0.03 + 0.4 / max(abs(turned), 1.0);\n" \
	"        float steep = length(lie.rise);\n" \
	"        float2 across = lie.rise / max(steep, 1e-20);\n" \
	"        float2 climb = across * clamp(steep / (abs(lie.turned) < 1e-6 ? 1e-6 : lie.turned), -100.0 * lie.unit, 100.0 * lie.unit);\n" \
	"        float2 trace = float2(-across.y, across.x);\n" \
	"        float before = 1.0;\n" \
	"        float behind = 0.0;\n" \
	"        [branch] if (dark < 1.0) {\n" \
	"            float2 less = climb * (1.0 - along);\n" \
	"            float2 shift = across * ((four ? 4.0 : 3.4) * along);\n" \
	"            before = lit_looks(at + shift, lie.place.z - 0.1 * lie.unit - (abs(less.x) + abs(less.y)) * loose, less, false, four, float2(0.5, 0.5), float2(0.5, -0.5));\n" \
	"        }\n" \
	"        [branch] if (dark > 0.0) {\n" \
	"            behind = lit_looks(at, lie.place.z + 0.1 * lie.unit + (abs(climb.x) + abs(climb.y)) * loose, climb, true, four || turned > -4.0, lerp(float2(0.5, 0.5), trace * 1.0, along), lerp(float2(0.5, -0.5), trace * 3.0, along));\n" \
	"        }\n" \
	"        lit = lerp(before, behind, dark);\n" \
	"    } else {\n" \
	"        lit = lit_looks(at, lie.place.z - 0.3 * lie.unit, float2(0.0, 0.0), false, four, float2(0.5, 0.5), float2(0.5, -0.5));\n" \
	"    }\n" \
	"    return max(abs(lie.place.x), abs(lie.place.y)) <= 1.0 ? lit : 1.0;\n"		/* beyond the picture nothing is known to be dark */ \
	"}\n" \
	"float lit_at(float2 at, float depth, float2 slope, bool known, bool four, bool whole)\n"		/* whole: the pixels beside it may be asked how the face lies */ \
	"{\n" \
	"    float4 seen = float4((at.x - View.z) * View.x * 2.0 - 1.0, 1.0 - (at.y - View.w) * View.y * 2.0, depth, 1.0);\n" \
	"    bool two = Step.w > 0.0;\n" \
	"    Lie lie = lie_to(0, seen, slope);\n" \
	"    Lie second = lie;\n" \
	"    [branch] if (two) second = lie_to(1, seen, slope);\n" \
	"    [branch] if (whole && min(abs(lie.turned), abs(second.turned)) < 4.0 * Plain.w) {\n" \
	"        float2 surer = sure_slope(int2(at), depth, slope);\n" \
	"        lie = lie_to(0, seen, surer);\n" \
	"        second = lie_to(1, seen, surer);\n" \
	"    }\n" \
	"    float lit = lit_by(0, lie, known, four);\n" \
	"    [branch] if (two) lit = min(lit, lit_by(1, second, known, four));\n" \
	"    return depth >= 1.0 ? 1.0 : lit;\n"		/* nothing stands there: the sky */ \
	"}\n" \
	"float4 shaded(float lit) { return lerp(Shade, float4(1.0, 1.0, 1.0, 1.0), lit); }\n"
/* At one sample a pixel, or at a number of them the groups below are not made for, the pixels beside it say how a face runs: the nearer
	 in depth of the two on either hand. */
#define SUN_SHADE_BESIDE(read) \
	"float2 slope_beside(int2 at, uint index, float depth)\n" \
	"{\n" \
	"    float2 back = depth - float2(" read("at + int2(-1, 0)") ", " read("at + int2(0, -1)") ");\n" \
	"    float2 ahead = float2(" read("at + int2(1, 0)") ", " read("at + int2(0, 1)") ") - depth;\n" \
	"    return float2(abs(back.x) < abs(ahead.x) ? back.x : ahead.x, abs(back.y) < abs(ahead.y) ? back.y : ahead.y);\n" \
	"}\n"
#define SUN_SHADE_READ_ONE(at) "SceneDepth.Load(int3(" at ", 0))"
#define SUN_SHADE_READ_SAMPLE(at) "SceneDepth.Load(" at ", index)"
static const char SUN_SHADE_PROGRAM_ONE[] =
	"Texture2D<float> SceneDepth : register(t0);\n"
	"float middle_of(int2 at) { return SceneDepth.Load(int3(at, 0)); }\n"
	SUN_SHADE_COMMON
	SUN_SHADE_BESIDE(SUN_SHADE_READ_ONE)
	"float4 main(float4 position : SV_Position) : SV_Target\n"
	"{\n"
	"    int2 at = int2(position.xy);\n"
	"    float depth = SceneDepth.Load(int3(at, 0));\n"
	"    return shaded(lit_at(position.xy, depth, slope_beside(at, 0, depth), true, Step.z > 0.0, true));\n"
	"}\n";
static const char SUN_SHADE_PROGRAM_SAMPLES[] =
	"Texture2DMS<float> SceneDepth : register(t0);\n"
	"static uint Which = 0;\n"
	"float middle_of(int2 at) { return SceneDepth.Load(at, Which); }\n"
	SUN_SHADE_COMMON
	SUN_SHADE_BESIDE(SUN_SHADE_READ_SAMPLE)
	"float4 main(linear noperspective sample float4 position : SV_Position, uint index : SV_SampleIndex) : SV_Target\n"
	"{\n"
	"    int2 at = int2(position.xy);\n"
	"    float depth = SceneDepth.Load(at, index);\n"
	"    Which = index;\n"
	"    return shaded(lit_at(position.xy, depth, slope_beside(at, index, depth), true, false, true));\n"
	"}\n";
/* A pixel whose samples all lie on one flat face is asked once, in its middle.  The depths of a flat face run straight across the
	 screen, so any few samples whose places balance out round the pixel's middle give the middle's depth, and give the same one: the
	 weights are the standard patterns' (Direct3D 11's own, in sixteenths of a pixel).  Where they do not agree, or the depth jumps
	 further than any ground or wall runs away in one pixel, an edge goes through it.

	 (G243) Where the depths bend but do not jump, two faces meet in the pixel, a roof and its wall.  Each is asked as the pixel on its own
	 side has it, and each counts by how many of the samples lie on it.

	 (G236) Where they jump, the pixel's samples are two groups, those before the edge and those behind it, and each group is asked once,
	 in its own middle: the first program answers for the nearer group and says which samples that answer is for, the second for the rest.
	 How a group's face runs its own samples say, where there are three of them and not in one line; of a smaller one, or one that may lie
	 along the sun's rays, the pixel next to it on that side, if the face it shows comes to where the group is.

	 (G238) The first program notes the squares of the screen it met an edge in, and the second is drawn over those alone; it finds the
	 pixels in them again by the same sums.  Marking them in the stencil instead was the dearest part of it all: every sample of the
	 picture written to, a millisecond at twice the screen's size, more than the asking. */
#define SUN_SHADE_SAMPLES_OF(count, places, opposite) \
	"Texture2DMS<float, " count "> SceneDepth : register(t0);\n" \
	"float middle_of(int2 at) { return 0.5 * (SceneDepth.Load(at, 0) + SceneDepth.Load(at, " opposite ")); }\n" \
	SUN_SHADE_COMMON \
	"static const uint COUNT = " count ";\n" \
	"static const float2 PLACES[" count "] = { " places " };\n" \
	"float2 slope_of(int2 at, float first)\n"		/* how the face a pixel shows runs away */ \
	"{\n" \
	"    float2 with = float2(0.0, 0.0);\n" \
	"    [unroll] for (uint i = 0; i < COUNT; ++i) with += PLACES[i] * (SceneDepth.Load(at, i) - first) / 16.0;\n" \
	"    return SLOPES(with);\n" \
	"}\n" \
	"float lit_crease(int2 at, float first, float depth, float steps[" count "], bool four)\n"		/* a pixel where two faces meet: each asked as the pixel on its side has it, and each counts by the samples that lie on it */ \
	"{\n" \
	"    float2 bend = abs(float2(middle_of(at + int2(1, 0)) + middle_of(at - int2(1, 0)), middle_of(at + int2(0, 1)) + middle_of(at - int2(0, 1))) - 2.0 * depth);\n" \
	"    int2 way = bend.x > bend.y ? int2(1, 0) : int2(0, 1);\n" \
	"    float there = SceneDepth.Load(at + way, 0);\n" \
	"    float2 slope = slope_of(at + way, there);\n" \
	"    float middle = middle_of(at + way) - first - dot(slope, float2(way));\n" \
	"    there = SceneDepth.Load(at - way, 0);\n" \
	"    float2 other_slope = slope_of(at - way, there);\n" \
	"    float other = middle_of(at - way) - first + dot(other_slope, float2(way));\n" \
	"    float share = 0.0;\n" \
	"    [unroll] for (uint i = 0; i < COUNT; ++i) share += step(abs(middle + dot(slope, PLACES[i]) / 16.0 - steps[i]), abs(other + dot(other_slope, PLACES[i]) / 16.0 - steps[i])) / float(COUNT);\n" \
	"    float2 at_middle = float2(at) + 0.5;\n" \
	"    float lit = 0.0;\n" \
	"    [loop] for (uint side = 0; side < 2; ++side) {\n" \
	"        float counts = side == 0 ? share : 1.0 - share;\n" \
	"        [branch] if (counts > 0.0) lit += counts * lit_at(at_middle, depth, side == 0 ? slope : other_slope, true, four, false);\n" \
	"    }\n" \
	"    return lit;\n" \
	"}\n" \
	"float4 shaded_group(float2 position, float first, float steps[" count "], float split, bool behind, out uint covered)\n" \
	"{\n" \
	"    float number = 0.0;\n" \
	"    float depth = 0.0;\n" \
	"    float2 place = float2(0.0, 0.0);\n" \
	"    covered = 0;\n" \
	"    uint i;\n" \
	"    [unroll] for (i = 0; i < COUNT; ++i) {\n" \
	"        bool mine = (steps[i] > split) == behind;\n" \
	"        number += mine ? 1.0 : 0.0;\n" \
	"        depth += mine ? steps[i] : 0.0;\n" \
	"        place += mine ? PLACES[i] / 16.0 : float2(0.0, 0.0);\n" \
	"        covered |= mine ? (1u << i) : 0u;\n" \
	"    }\n" \
	"    if (Plain.z > 0.0) return float4(1.0, 0.0, 0.0, 1.0);\n" \
	"    depth /= max(number, 1.0);\n" \
	"    place /= max(number, 1.0);\n" \
	"    float3 spread = float3(0.0, 0.0, 0.0);\n" \
	"    float2 with = float2(0.0, 0.0);\n" \
	"    [unroll] for (i = 0; i < COUNT; ++i) {\n" \
	"        float2 from = ((steps[i] > split) == behind) ? PLACES[i] / 16.0 - place : float2(0.0, 0.0);\n" \
	"        spread += float3(from * from, from.x * from.y);\n" \
	"        with += from * (steps[i] - depth);\n" \
	"    }\n" \
	"    float whole = spread.x * spread.y - spread.z * spread.z;\n" \
	"    bool known = whole > 0.002;\n" \
	"    float2 slope = float2(spread.y * with.x - spread.z * with.y, spread.x * with.y - spread.z * with.x) / max(whole, 0.002);\n" \
	"    float2 at = position + place;\n" \
	"    float4 seen = float4((at.x - View.z) * View.x * 2.0 - 1.0, 1.0 - (at.y - View.w) * View.y * 2.0, first + depth, 1.0);\n" \
	"    float least = known ? min(abs(lie_to(0, seen, slope).turned), Step.w > 0.0 ? abs(lie_to(1, seen, slope).turned) : 1e9) : 0.0;\n" \
	"    [branch] if (least < 4.0 * Plain.w) {\n"		/* unknown, or near the sun's rays, where so few are not sure enough */ \
	"        float2 toward = abs(place.x) > abs(place.y) ? float2(sign(place.x), 0.0) : float2(0.0, sign(place.y));\n" \
	"        int2 next = int2(position) + int2(toward);\n" \
	"        float there = SceneDepth.Load(next, 0);\n" \
	"        float2 beside = slope_of(next, there);\n" \
	"        bool same = abs(middle_of(next) - first + dot(beside, place - toward) - depth) <= 3.0 * Plain.x * (Plain.y - first);\n" \
	"        slope = same ? beside : slope;\n" \
	"        known = known || same;\n" \
	"    }\n" \
	"    float lit = lit_at(at, first + depth, slope, known, false, false);\n" \
	"    if (lit > 0.9998 && Tiles.z == 0) covered = 0;\n"		/* (G331) lit: nothing to write */ \
	"    return shaded(lit);\n" \
	"}\n"
#define SUN_SHADE_READ_SAMPLES \
	"    int2 at = int2(position.xy);\n" \
	"    float first = SceneDepth.Load(at, 0);\n" \
	"    float steps[COUNT];\n" \
	"    float least = 0.0;\n" \
	"    float most = 0.0;\n" \
	"    float2 with = float2(0.0, 0.0);\n" \
	"    [unroll] for (uint i = 0; i < COUNT; ++i) {\n" \
	"        steps[i] = SceneDepth.Load(at, i) - first;\n" \
	"        least = min(least, steps[i]);\n" \
	"        most = max(most, steps[i]);\n" \
	"        with += PLACES[i] * steps[i] / 16.0;\n" \
	"    }\n"
#define SUN_SHADE_FLAT(middles) \
	"    float4 middle = " middles ";\n" \
	"    float spread = max(max(middle.x, middle.y), max(middle.z, middle.w)) - min(min(middle.x, middle.y), min(middle.z, middle.w));\n" \
	"    float flat = Plain.x * (Plain.y - first);\n" \
	"    bool whole = most - least <= 14.0 * flat;\n"		/* no edge with something behind it: one face, or two that meet */
/* (G245) `looks`: "true" for the picture at the window's own size, "false" for one drawn so much larger that a texel of the sun's map
	 is as wide as a pixel (Shade_From_Sun_Map): one look is enough there, and a crease is asked once, by the slope its samples have
	 taken together.  Four of its pixels make one that is seen. */
#define SUN_SHADE_NEAR(count, places, opposite, middles, slopes, looks) \
	"#define SLOPES(with) (" slopes ")\n" \
	"static const bool FOUR = " looks ";\n" \
	SUN_SHADE_SAMPLES_OF(count, places, opposite) \
	"RWBuffer<uint> EdgeTiles : register(u1);\n" \
	"float4 main(float4 position : SV_Position, out uint covered : SV_Coverage) : SV_Target\n" \
	"{\n" \
	SUN_SHADE_READ_SAMPLES \
	SUN_SHADE_FLAT(middles) \
	"    [branch] if (whole) {\n" \
	"        float lit;\n" \
	"        [branch] if (FOUR && spread > flat) lit = lit_crease(at, first, first + middle.x, steps, FOUR);\n" \
	"        else lit = lit_at(position.xy, first + middle.x, SLOPES(with), true, FOUR, true);\n" \
	"        covered = lit > 0.9998 && Tiles.z == 0 ? 0 : 0xffffffff;\n"		/* (G331) lit: nothing to write */ \
	"        return shaded(lit);\n" \
	"    }\n" \
	"    EdgeTiles[uint(at.y) / Tiles.y * Tiles.x + uint(at.x) / Tiles.y] = 1;\n" \
	"    return shaded_group(position.xy, first, steps, 0.5 * (least + most), false, covered);\n" \
	"}\n"
#define SUN_SHADE_FAR(count, places, opposite, middles, slopes) \
	"#define SLOPES(with) (" slopes ")\n" \
	SUN_SHADE_SAMPLES_OF(count, places, opposite) \
	"float4 main(float4 position : SV_Position, out uint covered : SV_Coverage) : SV_Target\n" \
	"{\n" \
	SUN_SHADE_READ_SAMPLES \
	SUN_SHADE_FLAT(middles) \
	"    if (whole) discard;\n" \
	"    return shaded_group(position.xy, first, steps, 0.5 * (least + most), true, covered);\n" \
	"}\n"
#define SUN_SHADE_PLACES_8 "float2(1, -3), float2(-1, 3), float2(5, 1), float2(-3, -5), float2(-5, 5), float2(-7, -1), float2(3, 7), float2(7, -7)"
#define SUN_SHADE_PLACES_4 "float2(-2, -6), float2(6, -2), float2(-6, 2), float2(2, 6)"
// the straightest plane through all the samples (SLOPES): their places' squares sum up to 0.65625 either way and their products to -0.125 (0.3125 and nought)
#define SUN_SHADE_MIDDLES_8 \
	"float4((steps[0] + steps[1]) / 2.0, (7.0 * steps[2] + 5.0 * steps[5]) / 12.0, (7.0 * steps[4] + 5.0 * steps[7]) / 12.0,\n" \
	"        (8.0 * steps[3] + 7.0 * steps[6] + 3.0 * steps[0]) / 18.0)"
#define SUN_SHADE_MIDDLES_4 "float4(steps[0] + steps[3], steps[1] + steps[2], steps[0] + steps[3], steps[1] + steps[2]) / 2.0"
#define SUN_SHADE_SLOPES_8 "(0.65625 * (with) + 0.125 * (with).yx) / 0.415039"
#define SUN_SHADE_SLOPES_4 "(with) / 0.3125"
static const char SUN_SHADE_PROGRAM_NEAR_8[] = SUN_SHADE_NEAR("8", SUN_SHADE_PLACES_8, "1", SUN_SHADE_MIDDLES_8, SUN_SHADE_SLOPES_8, "true");
static const char SUN_SHADE_PROGRAM_NEAR_FINE_8[] = SUN_SHADE_NEAR("8", SUN_SHADE_PLACES_8, "1", SUN_SHADE_MIDDLES_8, SUN_SHADE_SLOPES_8, "false");
static const char SUN_SHADE_PROGRAM_FAR_8[] = SUN_SHADE_FAR("8", SUN_SHADE_PLACES_8, "1", SUN_SHADE_MIDDLES_8, SUN_SHADE_SLOPES_8);
static const char SUN_SHADE_PROGRAM_NEAR_4[] = SUN_SHADE_NEAR("4", SUN_SHADE_PLACES_4, "3", SUN_SHADE_MIDDLES_4, SUN_SHADE_SLOPES_4, "true");
static const char SUN_SHADE_PROGRAM_NEAR_FINE_4[] = SUN_SHADE_NEAR("4", SUN_SHADE_PLACES_4, "3", SUN_SHADE_MIDDLES_4, SUN_SHADE_SLOPES_4, "false");
static const char SUN_SHADE_PROGRAM_FAR_4[] = SUN_SHADE_FAR("4", SUN_SHADE_PLACES_4, "3", SUN_SHADE_MIDDLES_4, SUN_SHADE_SLOPES_4);

/* The picture's clip space into the sun's.  In doubles: a camera ten thousand units from the world's corner and depths a millionth
	 apart leave a float inverse a third of a unit wrong, and wrong another way every picture the camera moves.  `unit` is what a unit
	 of height is there: over the w before the sun, `unit_of_height` as the sun's own depth has it. */
static bool sun_from_clip(const float view[16], const float projection[16], const float sun[16], float unit_of_height, float result[16],
	float unit[4])
{
	double grid[4][8];
	for (unsigned row = 0; row < 4; ++row) {
		for (unsigned column = 0; column < 4; ++column) {
			double sum = 0.0;
			for (unsigned index = 0; index < 4; ++index) {
				sum += (double)view[row * 4 + index] * (double)projection[index * 4 + column];
			}
			grid[row][column] = sum;
			grid[row][column + 4] = (row == column) ? 1.0 : 0.0;
		}
	}
	// the inverse, by elimination, the largest left in the column each time
	for (unsigned column = 0; column < 4; ++column) {
		unsigned largest = column;
		for (unsigned row = column + 1; row < 4; ++row) {
			if (fabs(grid[row][column]) > fabs(grid[largest][column])) {
				largest = row;
			}
		}
		if (fabs(grid[largest][column]) < 1e-30) {
			return false;
		}
		for (unsigned index = 0; index < 8; ++index) {
			const double held = grid[column][index];
			grid[column][index] = grid[largest][index];
			grid[largest][index] = held;
		}
		const double scale = 1.0 / grid[column][column];
		for (unsigned index = 0; index < 8; ++index) {
			grid[column][index] *= scale;
		}
		for (unsigned row = 0; row < 4; ++row) {
			const double factor = grid[row][column];
			if (row == column || factor == 0.0) {
				continue;
			}
			for (unsigned index = 0; index < 8; ++index) {
				grid[row][index] -= factor * grid[column][index];
			}
		}
	}
	for (unsigned row = 0; row < 4; ++row) {
		for (unsigned column = 0; column < 4; ++column) {
			double sum = 0.0;
			for (unsigned index = 0; index < 4; ++index) {
				sum += grid[row][4 + index] * (double)sun[index * 4 + column];
			}
			result[row * 4 + column] = (float)sum;
		}
		unit[row] = (float)(grid[row][7] * (double)unit_of_height);
	}
	return true;
}

void DX11BackendClass::Release_Sun_Shade()
{
	for (unsigned program = 0; program < SUN_SHADE_PROGRAMS; ++program) {
		if (SunShadePixelShader[program] != NULL) {
			SunShadePixelShader[program]->Release();
			SunShadePixelShader[program] = NULL;
		}
	}
	IUnknown ** const held[] = {
		(IUnknown **)&SunShadeVertexShader, (IUnknown **)&SunShadeConstants, (IUnknown **)&SunShadeSampler,
		(IUnknown **)&SunShadeRasterizer, (IUnknown **)&SunShadeDepthView, (IUnknown **)&SunShadeReadOnlyDepth,
		(IUnknown **)&SunShadeTileShader, (IUnknown **)&SunShadeTilesNoted, (IUnknown **)&SunShadeTilesRead, (IUnknown **)&SunShadeTiles,
		(IUnknown **)&SunShadeSquareShader, (IUnknown **)&SunShadeSquaresRead, (IUnknown **)&SunShadeSquares,
	};
	for (unsigned index = 0; index < sizeof(held) / sizeof(held[0]); ++index) {
		if (*held[index] != NULL) {
			(*held[index])->Release();
			*held[index] = NULL;
		}
	}
	SunShadeDepthOf = NULL;
	SunShadeSampleCount = 0;
	SunShadeTileCapacity = 0;
	SunShadeSquareCapacity = 0;
	SunShadeRefused = false;
}

void DX11BackendClass::Set_Sun_Squares(const unsigned char * marks, unsigned columns, unsigned rows, unsigned side, unsigned width, unsigned height)
{
	SunSquareRuns.clear();
	SunSquaresGiven = marks != NULL && columns != 0 && columns < 1024 && rows < 2048 && width != 0 && height != 0;
	SunSquareSide = side;
	SunSquareWidth = width;
	SunSquareHeight = height;
	for (unsigned row = 0; row < rows && SunSquaresGiven; ++row, marks += columns) {
		for (unsigned column = 0; column < columns; ++column) {
			if (marks[column] == 0) {
				continue;
			}
			const unsigned first = column;
			while (column < columns && marks[column] != 0) {
				++column;
			}
			SunSquareRuns.push_back(first | (column << 10) | (row << 20));
		}
	}
}

static const unsigned SUN_SHADE_CONSTANT_FLOATS = 76;
static const unsigned SUN_SHADE_TILE_PIXELS = 16;

/// One of the darkening's programs, compiled when it is first needed: a picture needs two of the eight at the most.
ID3D11PixelShader * DX11BackendClass::Sun_Shade_Program(unsigned program)
{
	if (SunShadePixelShader[program] == NULL) {
		struct Program
		{
			const char * Source;
			const char * Name;
		};
		static const Program programs[SUN_SHADE_PROGRAMS] = {
			{ SUN_SHADE_PROGRAM_ONE, "sunshadeone" },
			{ SUN_SHADE_PROGRAM_SAMPLES, "sunshadesamples" },
			{ SUN_SHADE_PROGRAM_NEAR_4, "sunshadenear4" },
			{ SUN_SHADE_PROGRAM_NEAR_FINE_4, "sunshadenearfine4" },
			{ SUN_SHADE_PROGRAM_FAR_4, "sunshadefar4" },
			{ SUN_SHADE_PROGRAM_NEAR_8, "sunshadenear8" },
			{ SUN_SHADE_PROGRAM_NEAR_FINE_8, "sunshadenearfine8" },
			{ SUN_SHADE_PROGRAM_FAR_8, "sunshadefar8" },
		};
		std::vector<unsigned char> code;
		if (!Compile_Program(programs[program].Source, programs[program].Name, "ps_5_0", code)
			|| FAILED(Device->Get_Device()->CreatePixelShader(&code[0], code.size(), NULL, &SunShadePixelShader[program]))) {
			SunShadePixelShader[program] = NULL;
		}
	}
	return SunShadePixelShader[program];
}

bool DX11BackendClass::Shade_From_Sun_Map(const float colour[4], unsigned taps, unsigned test_way)
{
	if (Device == NULL || SunShadeRefused || colour == NULL || SunMapTexture == NULL || SunMapDrawn == 0) {
		return false;
	}
	ID3D11Device * device = Device->Get_Device();
	ID3D11DeviceContext * context = Device->Get_Context();
	if (SunShadeVertexShader == NULL) {
		std::vector<unsigned char> code;
		bool made = Compile_Program(SUN_SHADE_VERTEX_PROGRAM, "sunshade", VERTEX_PROFILE, code)
			&& SUCCEEDED(device->CreateVertexShader(&code[0], code.size(), NULL, &SunShadeVertexShader))
			&& Compile_Program(SUN_SHADE_TILE_PROGRAM, "sunshadetile", "vs_5_0", code)
			&& SUCCEEDED(device->CreateVertexShader(&code[0], code.size(), NULL, &SunShadeTileShader))
			&& Compile_Program(SUN_SHADE_SQUARE_PROGRAM, "sunshadesquare", "vs_5_0", code)
			&& SUCCEEDED(device->CreateVertexShader(&code[0], code.size(), NULL, &SunShadeSquareShader));
		D3D11_BUFFER_DESC constants;
		memset(&constants, 0, sizeof(constants));
		constants.ByteWidth = SUN_SHADE_CONSTANT_FLOATS * sizeof(float);
		constants.Usage = D3D11_USAGE_DYNAMIC;
		constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		constants.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		made = made && SUCCEEDED(device->CreateBuffer(&constants, NULL, &SunShadeConstants));
		D3D11_SAMPLER_DESC sampler;
		memset(&sampler, 0, sizeof(sampler));
		sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
		sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_BORDER;
		sampler.BorderColor[0] = sampler.BorderColor[1] = sampler.BorderColor[2] = sampler.BorderColor[3] = 1.0f;
		sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
		sampler.MaxLOD = D3D11_FLOAT32_MAX;
		made = made && SUCCEEDED(device->CreateSamplerState(&sampler, &SunShadeSampler));
		D3D11_RASTERIZER_DESC rasterizer;
		memset(&rasterizer, 0, sizeof(rasterizer));
		rasterizer.FillMode = D3D11_FILL_SOLID;
		rasterizer.CullMode = D3D11_CULL_NONE;
		rasterizer.DepthClipEnable = TRUE;
		rasterizer.MultisampleEnable = TRUE;
		made = made && SUCCEEDED(device->CreateRasterizerState(&rasterizer, &SunShadeRasterizer));
		if (!made) {
			Note_Refusal("the device would not make the sun map's darkening");
			Release_Sun_Shade();
			SunShadeRefused = true;
			return false;
		}
	}

	// The depth the picture is drawn against now: read by the program, and a view of it that writes no depth beside it.
	ID3D11RenderTargetView * target = NULL;
	ID3D11DepthStencilView * depth = NULL;
	context->OMGetRenderTargets(1, &target, &depth);
	ID3D11Resource * surface = NULL;
	if (depth != NULL) {
		depth->GetResource(&surface);
	}
	bool ready = target != NULL && surface != NULL;
	if (ready && surface != SunShadeDepthOf) {
		D3D11_RESOURCE_DIMENSION dimension = D3D11_RESOURCE_DIMENSION_UNKNOWN;
		surface->GetType(&dimension);
		D3D11_TEXTURE2D_DESC texture;
		memset(&texture, 0, sizeof(texture));
		if (dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
			static_cast<ID3D11Texture2D *>(surface)->GetDesc(&texture);
		}
		ready = dimension == D3D11_RESOURCE_DIMENSION_TEXTURE2D && texture.Format == DXGI_FORMAT_R24G8_TYPELESS
			&& (texture.BindFlags & D3D11_BIND_SHADER_RESOURCE) != 0 && texture.ArraySize == 1;
		if (ready) {
			const bool samples = texture.SampleDesc.Count > 1;
			D3D11_SHADER_RESOURCE_VIEW_DESC reading;
			memset(&reading, 0, sizeof(reading));
			reading.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
			if (samples) {
				reading.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
			} else {
				reading.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
				reading.Texture2D.MipLevels = 1;
			}
			D3D11_DEPTH_STENCIL_VIEW_DESC read_only;
			memset(&read_only, 0, sizeof(read_only));
			read_only.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
			read_only.ViewDimension = samples ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
			read_only.Flags = D3D11_DSV_READ_ONLY_DEPTH | D3D11_DSV_READ_ONLY_STENCIL;
			ID3D11ShaderResourceView * depth_view = NULL;
			ID3D11DepthStencilView * read_only_view = NULL;
			ready = SUCCEEDED(device->CreateShaderResourceView(surface, &reading, &depth_view))
				&& SUCCEEDED(device->CreateDepthStencilView(surface, &read_only, &read_only_view));
			if (ready) {
				if (SunShadeDepthView != NULL) {
					SunShadeDepthView->Release();
				}
				if (SunShadeReadOnlyDepth != NULL) {
					SunShadeReadOnlyDepth->Release();
				}
				SunShadeDepthView = depth_view;		// each holds the surface: it is not freed, and made anew at its place, under them
				SunShadeReadOnlyDepth = read_only_view;
				SunShadeDepthOf = surface;
				SunShadeSampleCount = texture.SampleDesc.Count;
			} else {
				if (depth_view != NULL) {
					depth_view->Release();
				}
				if (read_only_view != NULL) {
					read_only_view->Release();
				}
			}
		}
		if (!ready) {
			Note_Refusal("the picture's depth cannot be read for the sun map's darkening");
		}
	}
	if (surface != NULL) {
		surface->Release();
	}

	// The stencil's own test as the volumes' counting had it (the outlines of soldiers behind a house stay as bright as they are), no depth,
	// and neither is written to.
	D3D11_DEPTH_STENCIL_DESC test;
	RenderStates.Build_Depth_Stencil_Description(test);
	test.DepthEnable = FALSE;
	test.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	test.DepthFunc = D3D11_COMPARISON_ALWAYS;
	if (test.StencilReadMask == 0) {
		test.StencilEnable = FALSE;
	}
	test.StencilWriteMask = 0;
	test.FrontFace.StencilPassOp = test.FrontFace.StencilFailOp = test.FrontFace.StencilDepthFailOp = D3D11_STENCIL_OP_KEEP;
	test.BackFace = test.FrontFace;
	ID3D11DepthStencilState * const stencil = Depth_Stencil_State_Of(test);
	const bool in_groups = test_way != 2 && (SunShadeSampleCount == 8 || SunShadeSampleCount == 4);
	const bool eight = SunShadeSampleCount == 8;
	ready = ready && stencil != NULL && TargetViewport[2] > 0.0f && TargetViewport[3] > 0.0f;
	// the map has two texels for a pixel of the window: where the picture is drawn larger than that one look is as smooth as four
	const float across = ready ? 2.0f * (float)ViewportWidth / TargetViewport[2] : 2.0f;
	const bool four_looks = taps > 1 && across > 1.34f;
	ID3D11PixelShader * first_program = NULL;
	ID3D11PixelShader * second_program = NULL;
	if (ready) {
		const unsigned near_program = four_looks ? (eight ? SUN_SHADE_NEAR_8 : SUN_SHADE_NEAR_4) : (eight ? SUN_SHADE_NEAR_FINE_8 : SUN_SHADE_NEAR_FINE_4);
		first_program = Sun_Shade_Program(in_groups ? near_program : (SunShadeSampleCount > 1 ? SUN_SHADE_SAMPLES : SUN_SHADE_ONE));
		second_program = in_groups ? Sun_Shade_Program(eight ? SUN_SHADE_FAR_8 : SUN_SHADE_FAR_4) : NULL;
		if (test_way == 1) {
			for (unsigned program = 0; program < SUN_SHADE_PROGRAMS; ++program) {
				Sun_Shade_Program(program);		// a test run hears of a text the compiler will not take, whatever the samples are
			}
		}
		if (first_program == NULL || (in_groups && second_program == NULL)) {
			Note_Refusal("the device would not make the sun map's darkening");
			SunShadeRefused = true;
			ready = false;
		}
	}

	// the squares the edges are noted by
	const unsigned columns = ((unsigned)(TargetViewport[0] + TargetViewport[2]) + SUN_SHADE_TILE_PIXELS) / SUN_SHADE_TILE_PIXELS;
	const unsigned rows = ((unsigned)(TargetViewport[1] + TargetViewport[3]) + SUN_SHADE_TILE_PIXELS) / SUN_SHADE_TILE_PIXELS;
	if (ready && in_groups && SunShadeTileCapacity < columns * rows) {
		IUnknown ** const held[] = { (IUnknown **)&SunShadeTilesNoted, (IUnknown **)&SunShadeTilesRead, (IUnknown **)&SunShadeTiles };
		for (unsigned index = 0; index < 3; ++index) {
			if (*held[index] != NULL) {
				(*held[index])->Release();
				*held[index] = NULL;
			}
		}
		D3D11_BUFFER_DESC buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.ByteWidth = columns * rows * sizeof(unsigned);
		buffer.Usage = D3D11_USAGE_DEFAULT;
		buffer.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
		D3D11_UNORDERED_ACCESS_VIEW_DESC noting;
		memset(&noting, 0, sizeof(noting));
		noting.Format = DXGI_FORMAT_R32_UINT;
		noting.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
		noting.Buffer.NumElements = columns * rows;
		D3D11_SHADER_RESOURCE_VIEW_DESC reading;
		memset(&reading, 0, sizeof(reading));
		reading.Format = DXGI_FORMAT_R32_UINT;
		reading.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
		reading.Buffer.NumElements = columns * rows;
		ready = SUCCEEDED(device->CreateBuffer(&buffer, NULL, &SunShadeTiles))
			&& SUCCEEDED(device->CreateUnorderedAccessView(SunShadeTiles, &noting, &SunShadeTilesNoted))
			&& SUCCEEDED(device->CreateShaderResourceView(SunShadeTiles, &reading, &SunShadeTilesRead));
		SunShadeTileCapacity = ready ? columns * rows : 0;
		if (!ready) {
			Note_Refusal("the device refused the sun map's squares with an edge in them");
		}
	}

	/* (G331) The squares a shadow can reach, if one of theirs is a whole number of the target's pixels wide: then no two of them share a
		 pixel, which would be darkened twice. */
	unsigned square_side = 0;
	const bool squares = SunSquaresGiven && test_way == 0;
	SunSquaresGiven = false;
	if (ready && squares) {
		const double wide = (double)TargetViewport[2] * SunSquareSide / SunSquareWidth;
		const double high = (double)TargetViewport[3] * SunSquareSide / SunSquareHeight;
		const unsigned side = (unsigned)(wide + 0.5);
		if (side != 0 && fabs(wide - side) < 1e-6 && fabs(high - side) < 1e-6) {
			square_side = side;
		}
	}
	const unsigned stretches = (unsigned)SunSquareRuns.size();
	const bool nowhere = square_side != 0 && stretches == 0;		// no shadow in view
	if (square_side != 0 && stretches != 0) {
		if (SunShadeSquareCapacity < stretches) {
			IUnknown ** const held[] = { (IUnknown **)&SunShadeSquaresRead, (IUnknown **)&SunShadeSquares };
			for (unsigned index = 0; index < 2; ++index) {
				if (*held[index] != NULL) {
					(*held[index])->Release();
					*held[index] = NULL;
				}
			}
			const unsigned capacity = stretches * 2 > 2048 ? stretches * 2 : 2048;
			D3D11_BUFFER_DESC buffer;
			memset(&buffer, 0, sizeof(buffer));
			buffer.ByteWidth = capacity * sizeof(unsigned);
			buffer.Usage = D3D11_USAGE_DYNAMIC;
			buffer.BindFlags = D3D11_BIND_SHADER_RESOURCE;
			buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
			D3D11_SHADER_RESOURCE_VIEW_DESC reading;
			memset(&reading, 0, sizeof(reading));
			reading.Format = DXGI_FORMAT_R32_UINT;
			reading.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
			reading.Buffer.NumElements = capacity;
			SunShadeSquareCapacity = SUCCEEDED(device->CreateBuffer(&buffer, NULL, &SunShadeSquares))
				&& SUCCEEDED(device->CreateShaderResourceView(SunShadeSquares, &reading, &SunShadeSquaresRead)) ? capacity : 0;
		}
		D3D11_MAPPED_SUBRESOURCE mapped;
		if (SunShadeSquareCapacity != 0 && SUCCEEDED(context->Map(SunShadeSquares, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
			memcpy(mapped.pData, &SunSquareRuns[0], stretches * sizeof(unsigned));
			context->Unmap(SunShadeSquares, 0);
		} else {
			square_side = 0;
		}
	}

	float block[SUN_SHADE_CONSTANT_FLOATS];
	memset(block, 0, sizeof(block));
	ready = ready && Projection[11] != 0.0f && Projection[5] != 0.0f;
	for (unsigned which = 0; which < SunMapDrawn; ++which) {
		ready = ready && sun_from_clip(View, Projection, SunFromWorld[which], SunUnitOfHeight[which], block + which * 16, block + 32 + which * 4);
	}
	if (ready) {
		const float whole = (float)(SunMapHeight * SunMapAims);
		for (unsigned which = 0; which < SunMapDrawn; ++which) {
			block[40 + which * 4] = (float)SunMapDrawnWidth[which] / (float)SunMapWidth;
			block[41 + which * 4] = (float)SunMapDrawnHeight[which] / whole;
			block[43 + which * 4] = (float)(which * SunMapHeight) / whole;
			block[48 + which * 4] = 0.5f * (float)SunMapDrawnWidth[which];
			block[49 + which * 4] = 0.5f * (float)SunMapDrawnHeight[which];
			block[50 + which * 4] = 1.0f / (fabsf(Projection[0]) * (float)ViewportWidth);		// half a pixel of the window
			block[51 + which * 4] = SunFloorStep[which];
		}
		block[56] = 1.0f / TargetViewport[2];
		block[57] = 1.0f / TargetViewport[3];
		block[58] = TargetViewport[0];
		block[59] = TargetViewport[1];
		memcpy(block + 60, colour, 4 * sizeof(float));
		block[64] = 1.0f / (float)SunMapWidth;
		block[65] = 1.0f / whole;
		block[66] = four_looks ? 1.0f : 0.0f;
		block[67] = SunMapDrawn > 1 ? 1.0f : 0.0f;
		/* How far from flat: three tenths of a pixel's width of depth.  A pixel at distance z is 2 z / (P11 height) wide, and a step of
			 dz there is B dz / z^2 of depth, where the depth is A - B / z: so it comes to a share of (A - depth). */
		block[68] = 0.6f / (fabsf(Projection[5]) * TargetViewport[3]);
		block[69] = Projection[10] / Projection[11];
		block[70] = test_way == 1 ? 1.0f : 0.0f;
		block[71] = 0.06f * across * across;
		const unsigned tiles[4] = { columns, SUN_SHADE_TILE_PIXELS, (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_SQUARES) != 0 ? 1u : 0u, square_side };
		memcpy(block + 72, tiles, sizeof(tiles));
		D3D11_MAPPED_SUBRESOURCE mapped;
		ready = SUCCEEDED(context->Map(SunShadeConstants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped));
		if (ready) {
			memcpy(mapped.pData, block, sizeof(block));
			context->Unmap(SunShadeConstants, 0);
		}
	}
	if (ready && !nowhere) {
		ID3D11UnorderedAccessView * const no_notes = NULL;
		if (in_groups) {
			const UINT nought[4] = { 0, 0, 0, 0 };
			context->ClearUnorderedAccessViewUint(SunShadeTilesNoted, nought);
			context->OMSetRenderTargetsAndUnorderedAccessViews(1, &target, SunShadeReadOnlyDepth, 1, 1, &SunShadeTilesNoted, NULL);
		} else {
			context->OMSetRenderTargets(1, &target, SunShadeReadOnlyDepth);
		}
		context->OMSetBlendState(Blend_State(false, false), NULL, 0xffffffff);
		context->RSSetState(SunShadeRasterizer);
		context->IASetInputLayout(NULL);
		context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		context->VSSetShader(SunShadeVertexShader, NULL, 0);
		context->PSSetConstantBuffers(0, 1, &SunShadeConstants);
		context->PSSetSamplers(0, 1, &SunShadeSampler);
		context->OMSetDepthStencilState(stencil, RenderStates.Get_Stencil_Reference());
		ID3D11ShaderResourceView * const views[3] = { SunShadeDepthView, SunMapTexture, SunFloorTexture };
		context->PSSetShaderResources(0, 3, views);
		context->PSSetShader(first_program, NULL, 0);
		if (square_side != 0) {
			context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
			context->VSSetShader(SunShadeSquareShader, NULL, 0);
			context->VSSetConstantBuffers(0, 1, &SunShadeConstants);
			context->VSSetShaderResources(0, 1, &SunShadeSquaresRead);
			context->DrawInstanced(4, stretches, 0, 0);
			ID3D11ShaderResourceView * const no_view = NULL;
			context->VSSetShaderResources(0, 1, &no_view);
		} else {
			context->Draw(3, 0);
		}
		++DrawsMade;
		if (in_groups) {
			context->OMSetRenderTargetsAndUnorderedAccessViews(1, &target, SunShadeReadOnlyDepth, 1, 1, &no_notes, NULL);
			context->PSSetShader(second_program, NULL, 0);
			if (test_way == 3) {
				context->Draw(3, 0);		// test runs: over the whole view, for what the squares save
			} else {
				context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
				context->VSSetShader(SunShadeTileShader, NULL, 0);
				context->VSSetConstantBuffers(0, 1, &SunShadeConstants);
				context->VSSetShaderResources(0, 1, &SunShadeTilesRead);
				context->DrawInstanced(4, columns * rows, 0, 0);
				ID3D11ShaderResourceView * const no_view = NULL;
				context->VSSetShaderResources(0, 1, &no_view);
			}
			++DrawsMade;
		}
		if (CurrentTarget != NULL) {
			DrawsIntoTargets += in_groups ? 2 : 1;
		}
		if (CurrentTarget != NULL) {
			MaskWhileTargeted |= RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE);
		}
		ID3D11ShaderResourceView * const none[3] = { NULL, NULL, NULL };
		context->PSSetShaderResources(0, 3, none);
		context->OMSetRenderTargets(1, &target, depth);
		Forget_Bindings();
	}
	if (target != NULL) {
		target->Release();
	}
	if (depth != NULL) {
		depth->Release();
	}
	return ready;
}

bool DX11BackendClass::Camera_Space_Draw() const
{
	static const float IDENTITY[16] = {
		1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f };
	// A perspective projection's third column ends in one; an orthographic one, the interface's and
	// the sun's own, ends in nought.
	return Projection[11] != 0.0f && memcmp(View, IDENTITY, sizeof(IDENTITY)) == 0;
}

void DX11BackendClass::Set_Scene_View(const float view[16])
{
	if (!SceneViewKnown || memcmp(SceneView, view, sizeof(SceneView)) != 0) {
		memcpy(SceneView, view, sizeof(SceneView));
		SceneViewKnown = true;
		ConstantsChanged = true;
	}
	memcpy(SceneProjection, Projection, sizeof(SceneProjection));
	SceneViewThisFrame = true;
}

void DX11BackendClass::Open_Frame()
{
	SceneViewThisFrame = false;
}

void DX11BackendClass::Set_Smoke_Glow(bool glow)
{
	if (SmokeGlow != glow) {
		SmokeGlow = glow;
		PipelineChanged = true;
	}
}

void DX11BackendClass::Set_Fire_Look(bool fire)
{
	if (FireLook != fire) {
		FireLook = fire;
		PipelineChanged = true;
	}
}

void DX11BackendClass::Set_Emissive(bool emissive)
{
	if (Emissive != emissive) {
		Emissive = emissive;
		PipelineChanged = true;
	}
}

void DX11BackendClass::Set_Team_Glow(bool glow)
{
	if (TeamGlow != glow) {
		TeamGlow = glow;
		PipelineChanged = true;
	}
}

void DX11BackendClass::Set_Hemi_Ambient(bool hemi)
{
	if (HemiAmbient != hemi) {
		HemiAmbient = hemi;
		PipelineChanged = true;
		VertexConstantsChanged = true;
	}
}

/** An opaque fixed-function draw into the scene's own target, under no other look: blended, the
		stripe would add light behind a fading or cloaked body, and a mirror, a portrait or the sun's
		map has no bloom to feed.  Like Additive_Glow it wants the half float scene (a gain off one)
		and not Classic, whose picture is -d3d9's (SoftParticlesAllowed carries that setting). */
bool DX11BackendClass::Team_Glow() const
{
	return TeamGlow && AdditiveGain != 1.0f && SoftParticlesAllowed
		&& !ShadowMapBound && CurrentTarget == NULL
		&& VertexProgram == ENGINE_SHADER_NONE && PixelProgram == ENGINE_SHADER_NONE
		&& (VertexFormat & D3DFVF_XYZRHW) == 0
		&& RenderStates.Get_Render_State(D3DRS_ALPHABLENDENABLE) == FALSE
		&& Draw_Effect() == DRAW_EFFECT_NONE;
}

/** Which way a fire billboard wears its look: through the colour for a blend that adds it
		unweighted, through the alpha otherwise.  Off under Classic, whose picture is -d3d9's
		(SoftParticlesAllowed carries that setting), and off for anything but a one-stage fixed-function
		draw with a second coordinate set to read, and for a multiplicative blend, which a burnt-away
		flame would darken rather than leave. */
unsigned DX11BackendClass::Fire_Look() const
{
	if (!FireLook || !SoftParticlesAllowed || ShadowMapBound
		|| VertexProgram != ENGINE_SHADER_NONE || PixelProgram != ENGINE_SHADER_NONE
		|| (VertexFormat & D3DFVF_XYZRHW) != 0
		|| (VertexFormat & D3DFVF_TEXCOUNT_MASK) < D3DFVF_TEX2
		|| StageStates[1][D3DTSS_COLOROP] != D3DTOP_DISABLE
		|| RenderStates.Get_Render_State(D3DRS_ALPHABLENDENABLE) == FALSE) {
		return FIRE_LOOK_NONE;
	}
	const DWORD source = RenderStates.Get_Render_State(D3DRS_SRCBLEND);
	const DWORD destination = RenderStates.Get_Render_State(D3DRS_DESTBLEND);
	if (source == D3DBLEND_DESTCOLOR || source == D3DBLEND_ZERO || destination == D3DBLEND_SRCCOLOR) {
		return FIRE_LOOK_NONE;
	}
	return (source == D3DBLEND_ONE) ? FIRE_LOOK_COLOUR : FIRE_LOOK_ALPHA;
}

void DX11BackendClass::Set_Additive_Gain(float gain)
{
	if (AdditiveGain != gain) {
		AdditiveGain = gain;
		// The factor goes with the blend state when it is bound, so the next draw binds again.
		StateObjectsChanged = true;
		Bound.Blend = NULL;
		if (TeamGlow) {
			PipelineChanged = true;		// Team_Glow reads it
		}
	}
}

/** An additive draw into the scene that opted in, the one blend the Glow option boosts: fire and
		explosion particles, laser lines, and the additive meshes the art ships (muzzle flashes, glows).
		A source alpha blend into ONE is left alone, since the blend factor would replace the alpha it
		weighs by. */
bool DX11BackendClass::Additive_Glow() const
{
	return AdditiveGain != 1.0f && GlowDraw && CurrentTarget == NULL && !ShadowMapBound
		&& (VertexFormat & D3DFVF_XYZRHW) == 0
		&& RenderStates.Get_Render_State(D3DRS_ALPHABLENDENABLE) != FALSE
		&& RenderStates.Get_Render_State(D3DRS_SRCBLEND) == D3DBLEND_ONE
		&& RenderStates.Get_Render_State(D3DRS_DESTBLEND) == D3DBLEND_ONE
		&& RenderStates.Get_Render_State(D3DRS_BLENDOP) == D3DBLENDOP_ADD;
}

void DX11BackendClass::Set_Draw_Effect(unsigned effect, const float parameters[4])
{
	if (effect >= DRAW_EFFECT_COUNT) {
		effect = DRAW_EFFECT_NONE;
	}
	if (DrawEffect != effect) {
		DrawEffect = effect;
		PipelineChanged = true;
		ConstantsChanged = true;
		TexturesChanged = true;		// the cloak binds the scene's copy with the stages
	}
	if (effect != DRAW_EFFECT_NONE && memcmp(DrawEffectNumbers, parameters, sizeof(DrawEffectNumbers)) != 0) {
		memcpy(DrawEffectNumbers, parameters, sizeof(DrawEffectNumbers));
		ConstantsChanged = true;
	}
	// Before any of the object's draws resolves: a copy the device refuses has to be known before a
	// cloak program is chosen, or that program reads nothing at t8 and draws the unit black.
	if (effect == DRAW_EFFECT_CLOAK && CurrentTarget == NULL && !ShadowMapBound) {
		Take_Scene_Colour();
	}
}

unsigned DX11BackendClass::Requested_Draw_Effect(float parameters[4]) const
{
	if (DrawEffect == DRAW_EFFECT_NONE) {
		memset(parameters, 0, sizeof(DrawEffectNumbers));
	} else {
		memcpy(parameters, DrawEffectNumbers, sizeof(DrawEffectNumbers));
	}
	return DrawEffect;
}

bool DX11BackendClass::Draws_Into_Scene() const
{
	return CurrentTarget == NULL && !ShadowMapBound;
}

ID3D11RenderTargetView * DX11BackendClass::Scene_Target() const
{
	if (ShadowMapBound) {
		return NULL;
	}
	if (CurrentTarget == NULL) {
		return Device->Get_Scene_View();
	}
	return CurrentDepth == Device->Get_Depth_Stencil_View() ? CurrentTarget : NULL;
}

ID3D11DepthStencilView * DX11BackendClass::Scene_Depth_Target() const
{
	return (CurrentTarget != NULL) ? CurrentDepth : Device->Get_Scene_Depth_View();
}

/** The black and white view, the motion blur and the cross fade draw the whole scene into a target
		of their own, and Draw_Effect refuses every look there; asked first, the scene keeps the heat
		vision and the disabled tint for those frames instead of drawing the object plain. */
bool DX11BackendClass::Takes_Draw_Effect(unsigned effect)
{
	if (!Draws_Into_Scene()) {
		return false;
	}
	return effect != DRAW_EFFECT_CLOAK || Make_Scene_Colour();
}

void DX11BackendClass::Resume_Scene()
{
	const unsigned width = ViewportWidth;
	const unsigned height = ViewportHeight;
	Set_Render_Target(NULL);
	Set_Viewport(0, 0, width, height, true);
}

/** Which look the current draw takes.  Only the scene's own world draws, and in the sun's map only
		the cloak's thinned shadow: not a mirror or a filter target, not a screen space quad and not a transcribed program.  A draw
		adding light (ONE as either factor) takes the outage alone, which puts a building's glow cards
		out with it; dressed in arcs or a rim, the card's whole quad would show.  A multiplying pass
		takes none.  The cloak needs the scene's copy, and without one the object keeps its plain
		translucency. */
unsigned DX11BackendClass::Draw_Effect() const
{
	// The cloak's shadow is the one look the sun's map takes, and the only place it is drawn.
	if (ShadowMapBound != (DrawEffect == DRAW_EFFECT_CLOAK_SHADOW)) {
		return DRAW_EFFECT_NONE;
	}
	if (DrawEffect == DRAW_EFFECT_NONE || CurrentTarget != NULL
		|| (VertexFormat & D3DFVF_XYZRHW) != 0
		|| VertexProgram != ENGINE_SHADER_NONE || PixelProgram != ENGINE_SHADER_NONE) {
		return DRAW_EFFECT_NONE;
	}
	if (RenderStates.Get_Render_State(D3DRS_ALPHABLENDENABLE) != FALSE) {
		const DWORD source = RenderStates.Get_Render_State(D3DRS_SRCBLEND);
		const DWORD destination = RenderStates.Get_Render_State(D3DRS_DESTBLEND);
		if (source == D3DBLEND_ZERO || source == D3DBLEND_DESTCOLOR || destination == D3DBLEND_SRCCOLOR) {
			return DRAW_EFFECT_NONE;
		}
		if (source == D3DBLEND_ONE || destination == D3DBLEND_ONE) {
			return (DrawEffect == DRAW_EFFECT_OUTAGE) ? DRAW_EFFECT_OUTAGE : DRAW_EFFECT_NONE;
		}
	}
	if (DrawEffect == DRAW_EFFECT_CLOAK && SceneColourRefused) {
		return DRAW_EFFECT_NONE;
	}
	return DrawEffect;
}

void DX11BackendClass::Release_Scene_Colour()
{
	if (SceneColourCopyView != NULL) {
		SceneColourCopyView->Release();
		SceneColourCopyView = NULL;
	}
	if (SceneColourCopy != NULL) {
		SceneColourCopy->Release();
		SceneColourCopy = NULL;
	}
	SceneColourStale = true;
}

/** The texture the cloak's copy of the scene goes into, made at the scene target's own size and
		format and made again when a resize changes either.  One sample: a multisampled scene is
		resolved into it.  Asked by the scene for each cloaked object before it decides on the look
		(Takes_Draw_Effect), so a refusal is known before the first such object goes without its heat
		vision. */
bool DX11BackendClass::Make_Scene_Colour()
{
	if (SceneColourRefused) {
		return false;
	}
	ID3D11Resource * source = NULL;
	Device->Get_Scene_View()->GetResource(&source);
	D3D11_TEXTURE2D_DESC description;
	static_cast<ID3D11Texture2D *>(source)->GetDesc(&description);
	if (SceneColourCopy != NULL) {
		D3D11_TEXTURE2D_DESC held;
		SceneColourCopy->GetDesc(&held);
		if (held.Width != description.Width || held.Height != description.Height
				|| held.Format != description.Format) {
			Release_Scene_Colour();
		}
	}
	if (SceneColourCopy == NULL) {
		description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		description.MiscFlags = 0;
		description.Usage = D3D11_USAGE_DEFAULT;
		description.CPUAccessFlags = 0;
		description.SampleDesc.Count = 1;
		description.SampleDesc.Quality = 0;
		// Read the copy the way the scene is written, which also covers a typeless surface.
		D3D11_RENDER_TARGET_VIEW_DESC written;
		Device->Get_Scene_View()->GetDesc(&written);
		D3D11_SHADER_RESOURCE_VIEW_DESC view;
		memset(&view, 0, sizeof(view));
		view.Format = written.Format;
		view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		view.Texture2D.MipLevels = 1;
		if (FAILED(Device->Get_Device()->CreateTexture2D(&description, NULL, &SceneColourCopy))
			|| FAILED(Device->Get_Device()->CreateShaderResourceView(SceneColourCopy, &view,
				&SceneColourCopyView))) {
			Note_Refusal("the device refused a copy of the scene's colour for the cloak");
			Release_Scene_Colour();
			SceneColourRefused = true;
			source->Release();
			return false;
		}
	}
	source->Release();
	return true;
}

/** The scene's colour for the cloak, copied once a frame at the first cloaked draw. */
bool DX11BackendClass::Take_Scene_Colour()
{
	if (!Make_Scene_Colour()) {
		return false;
	}
	if (!SceneColourStale) {
		return true;
	}
	ID3D11Resource * source = NULL;
	Device->Get_Scene_View()->GetResource(&source);
	DX11Resource_Copy_Readable(Device->Get_Context(), SceneColourCopy, source);
	SceneColourStale = false;
	++FrameDepthCopies;		// counted with the depth copies, so DX11 FRAME COST sees it
	source->Release();
	return true;
}

bool DX11BackendClass::Smoke_Glow() const
{
	return SmokeGlow && VertexProgram == ENGINE_SHADER_NONE && PixelProgram == ENGINE_SHADER_NONE
		&& RenderStates.Get_Render_State(D3DRS_LIGHTING) == FALSE
		&& (VertexFormat & D3DFVF_NORMAL) != 0 && (VertexFormat & D3DFVF_XYZRHW) == 0;
}

void DX11BackendClass::Set_Soft_Particles(bool soft)
{
	if (SoftParticles != soft) {
		SoftParticles = soft;
		PipelineChanged = true;
		ConstantsChanged = true;
	}
}

/** Which fade a draw takes.  Only the sorted billboards, which the sorting pool marks, and only
		while the depth being tested against is the scene's own: a mirror or a filter target of another
		size has a depth buffer of its own that nothing here copies.  A multiplicative blend is left
		hard, because faded towards zero it would darken rather than vanish. */
unsigned DX11BackendClass::Soft_Particle() const
{
	if (!SoftParticles || !SoftParticlesAllowed || Scene_Depth_To_Read() == NULL || ShadowMapBound) {
		return SOFT_PARTICLE_NONE;
	}
	if (VertexProgram != ENGINE_SHADER_NONE || PixelProgram != ENGINE_SHADER_NONE
		|| (VertexFormat & D3DFVF_XYZRHW) != 0 || !Camera_Space_Draw()) {
		return SOFT_PARTICLE_NONE;
	}
	if (CurrentTarget != NULL && CurrentDepth != Device->Get_Depth_Stencil_View()) {
		return SOFT_PARTICLE_NONE;
	}
	if (Device->Get_Depth_Texture() == NULL
		|| RenderStates.Get_Render_State(D3DRS_ALPHABLENDENABLE) == FALSE) {
		return SOFT_PARTICLE_NONE;
	}
	const DWORD source = RenderStates.Get_Render_State(D3DRS_SRCBLEND);
	const DWORD destination = RenderStates.Get_Render_State(D3DRS_DESTBLEND);
	if (source == D3DBLEND_DESTCOLOR || source == D3DBLEND_ZERO || destination == D3DBLEND_SRCCOLOR) {
		return SOFT_PARTICLE_NONE;
	}
	return (source == D3DBLEND_ONE) ? SOFT_PARTICLE_COLOUR : SOFT_PARTICLE_ALPHA;
}

void DX11BackendClass::Release_Scene_Depth()
{
	if (SceneDepthCopyView != NULL) {
		SceneDepthCopyView->Release();
		SceneDepthCopyView = NULL;
	}
	if (SceneDepthCopy != NULL) {
		SceneDepthCopy->Release();
		SceneDepthCopy = NULL;
	}
	SceneDepthStale = true;
}

/** The scene's depth as the soft particles read it, taken once at the top of each sorted flush and
		before any of its draws resolves a pipeline: a sorted mesh that writes depth between two
		particle runs would otherwise cost a full copy per run, and a copy the device refuses would be
		found only after a fading program was chosen, which then read nothing and drew nothing.  The
		copy is made at the depth buffer's own size and typeless format, made again when a resize
		changes either, and refreshed only when a draw has written depth since the last one. */
void DX11BackendClass::Take_Scene_Depth()
{
	if (SceneDepthRefused || !SoftParticlesAllowed || Device == NULL) {
		return;
	}
	const bool resolving = DepthResolveStale;
	Resolve_Scene_Depth();
	ID3D11ShaderResourceView * const source_view = Device->Get_Depth_Texture();
	if (source_view == NULL) {
		return;
	}
	/* (G236) A multisampled scene is drawn against its own depth, not against the single-sample one the resolve has just filled: that
		 one can be read as it is, where at one sample the draws would read what they are tested against.  The copy was 120 megabytes
		 read and written at twice the screen's size, more than once a picture. */
	const bool direct = !SmokeDepthCopied && CurrentTarget == NULL && Device->Scene_Is_Multisampled();
	if (direct != SceneDepthDirect) {
		SceneDepthDirect = direct;
		PipelineChanged = true;
	}
	if (direct) {
		if (resolving) {
			Direct3D11_Mark_Pass(DX11_PASS_SMOKE_DEPTH);
		}
		return;
	}
	ID3D11Resource * source = NULL;
	source_view->GetResource(&source);
	if (source == NULL) {
		return;
	}

	D3D11_TEXTURE2D_DESC description;
	static_cast<ID3D11Texture2D *>(source)->GetDesc(&description);
	if (SceneDepthCopy != NULL) {
		D3D11_TEXTURE2D_DESC held;
		SceneDepthCopy->GetDesc(&held);
		if (held.Width != description.Width || held.Height != description.Height
				|| held.Format != description.Format) {
			Release_Scene_Depth();
		}
	}
	if (SceneDepthCopy == NULL) {
		description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		description.MiscFlags = 0;
		description.Usage = D3D11_USAGE_DEFAULT;
		description.CPUAccessFlags = 0;
		D3D11_SHADER_RESOURCE_VIEW_DESC view;
		source_view->GetDesc(&view);
		if (FAILED(Device->Get_Device()->CreateTexture2D(&description, NULL, &SceneDepthCopy))
			|| FAILED(Device->Get_Device()->CreateShaderResourceView(SceneDepthCopy, &view,
				&SceneDepthCopyView))) {
			Note_Refusal("the device refused a copy of the scene's depth for the soft particles");
			Release_Scene_Depth();
			SceneDepthRefused = true;
			PipelineChanged = true;
			source->Release();
			return;
		}
		SceneDepthStale = true;
		PipelineChanged = true;		// Soft_Particle reads whether the copy exists
	}
	if (SceneDepthStale) {
		Device->Get_Context()->CopyResource(SceneDepthCopy, source);
		SceneDepthStale = false;
		++FrameDepthCopies;
		Direct3D11_Mark_Pass(DX11_PASS_SMOKE_DEPTH);
	}
	source->Release();
}

unsigned DX11BackendClass::Take_Frame_Depth_Copies()
{
	const unsigned copies = FrameDepthCopies;
	FrameDepthCopies = 0;
	return copies;
}

// A triangle over the whole target out of the vertex number, and each pixel's first sample written
// as its depth.  The test is ALWAYS, so the triangle's own depth never decides anything.
static const char DEPTH_RESOLVE_VERTEX_PROGRAM[] =
	"float4 main(uint vertex : SV_VertexID) : SV_Position\n"
	"{\n"
	"    float2 corner = float2((vertex << 1) & 2, vertex & 2);\n"
	"    return float4(corner * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);\n"
	"}\n";

static const char DEPTH_RESOLVE_PIXEL_PROGRAM[] =
	"Texture2DMS<float> SceneDepth : register(t0);\n"
	"float main(float4 position : SV_Position) : SV_Depth\n"
	"{\n"
	"    return SceneDepth.Load(int2(position.xy), 0);\n"
	"}\n";

bool DX11BackendClass::Make_Depth_Resolve()
{
	if (DepthResolvePixelShader != NULL) {
		return true;
	}
	if (DepthResolveRefused) {
		return false;
	}
	ID3D11Device * device = Device->Get_Device();

	D3D11_DEPTH_STENCIL_DESC depth;
	memset(&depth, 0, sizeof(depth));
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
	depth.DepthFunc = D3D11_COMPARISON_ALWAYS;

	D3D11_RASTERIZER_DESC rasterizer;
	memset(&rasterizer, 0, sizeof(rasterizer));
	rasterizer.FillMode = D3D11_FILL_SOLID;
	rasterizer.CullMode = D3D11_CULL_NONE;
	rasterizer.DepthClipEnable = TRUE;

	// Shader model 5: 4.0 wants the sample count in the texture's type.
	std::vector<unsigned char> vertex_code;
	std::vector<unsigned char> pixel_code;
	const bool made = SUCCEEDED(device->CreateDepthStencilState(&depth, &DepthResolveState))
		&& SUCCEEDED(device->CreateRasterizerState(&rasterizer, &DepthResolveRasterizer))
		&& Compile_Program(DEPTH_RESOLVE_VERTEX_PROGRAM, "depthresolve", VERTEX_PROFILE, vertex_code)
		&& Compile_Program(DEPTH_RESOLVE_PIXEL_PROGRAM, "depthresolve", "ps_5_0", pixel_code)
		&& SUCCEEDED(device->CreateVertexShader(&vertex_code[0], vertex_code.size(), NULL,
			&DepthResolveVertexShader))
		&& SUCCEEDED(device->CreatePixelShader(&pixel_code[0], pixel_code.size(), NULL,
			&DepthResolvePixelShader));
	if (!made) {
		Note_Refusal("the device would not make the pass that resolves the multisampled scene's depth");
		Release_Depth_Resolve();
		DepthResolveRefused = true;
		return false;
	}
	return true;
}

void DX11BackendClass::Release_Depth_Resolve()
{
	IUnknown ** const held[] = {
		(IUnknown **)&DepthResolveVertexShader, (IUnknown **)&DepthResolvePixelShader,
		(IUnknown **)&DepthResolveState, (IUnknown **)&DepthResolveRasterizer,
		(IUnknown **)&DepthDownsampleVertexShader, (IUnknown **)&DepthDownsamplePixelShader,
		(IUnknown **)&DepthStraightPixelShader,
	};
	for (unsigned index = 0; index < sizeof(held) / sizeof(held[0]); ++index) {
		if (*held[index] != NULL) {
			(*held[index])->Release();
			*held[index] = NULL;
		}
	}
	DepthResolveRefused = false;
	DepthResolveStale = true;
	DepthDownsampleRefused = false;
	DepthStraightRefused = false;
}

void DX11BackendClass::Resolve_Scene_Depth()
{
	if (!DepthResolveStale || !Draws_Into_Scene() || !Device->Scene_Is_Multisampled()
			|| !Make_Depth_Resolve()) {
		return;
	}
	DepthResolveStale = false;
	extern unsigned TheLastPassMarked;		// (G342) dx11runtime.cpp
	if (TheLastPassMarked < DEPTH_RESOLVE_PLACES) {
		++DepthResolves[TheLastPassMarked];
	}

	ID3D11DeviceContext * context = Device->Get_Context();
	// The draws' viewport carries Direct3D 9's half pixel (Set_Viewport); this pass wants each
	// pixel's own sample, so it sets a plain one and puts the draws' back afterwards.
	D3D11_VIEWPORT saved;
	UINT saved_count = 1;
	context->RSGetViewports(&saved_count, &saved);
	D3D11_VIEWPORT viewport;
	viewport.TopLeftX = 0.0f;
	viewport.TopLeftY = 0.0f;
	viewport.Width = static_cast<float>(Device->Get_Scene_Width());
	viewport.Height = static_cast<float>(Device->Get_Scene_Height());
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;

	// the device's single-sample depth, or with the render scale up the scaled scene's own
	context->OMSetRenderTargets(0, NULL, Device->Get_Resolved_Depth_View());
	context->RSSetViewports(1, &viewport);
	context->RSSetState(DepthResolveRasterizer);
	context->OMSetDepthStencilState(DepthResolveState, 0);
	context->OMSetBlendState(NULL, NULL, 0xffffffff);
	context->IASetInputLayout(NULL);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->VSSetShader(DepthResolveVertexShader, NULL, 0);
	context->PSSetShader(DepthResolvePixelShader, NULL, 0);
	ID3D11ShaderResourceView * samples = Device->Get_Multisampled_Depth_Texture();
	context->PSSetShaderResources(0, 1, &samples);
	context->Draw(3, 0);
	// Unbound before the same surface goes back on as the scene's depth.
	samples = NULL;
	context->PSSetShaderResources(0, 1, &samples);

	ID3D11RenderTargetView * target = Device->Get_Scene_View();
	context->OMSetRenderTargets(1, &target, Device->Get_Scene_Depth_View());
	if (saved_count == 1) {
		context->RSSetViewports(1, &saved);
	}
	Forget_Bindings();
	++FrameDepthCopies;
}

// The same triangle with the back buffer's pixel as a share of the frame beside it, so the scaled
// depth's own texel under each pixel's centre can be read without a constant saying the scale.
static const char DEPTH_DOWNSAMPLE_VERTEX_PROGRAM[] =
	"struct Output { float4 Position : SV_Position; float2 Share : TEXCOORD0; };\n"
	"Output main(uint vertex : SV_VertexID)\n"
	"{\n"
	"    float2 corner = float2((vertex << 1) & 2, vertex & 2);\n"
	"    Output output;\n"
	"    output.Position = float4(corner * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);\n"
	"    output.Share = corner;\n"
	"    return output;\n"
	"}\n";

static const char DEPTH_DOWNSAMPLE_PIXEL_PROGRAM[] =
	"Texture2D<float> SceneDepth : register(t0);\n"
	"float main(float4 position : SV_Position, float2 share : TEXCOORD0) : SV_Depth\n"
	"{\n"
	"    uint width, height;\n"
	"    SceneDepth.GetDimensions(width, height);\n"
	"    int2 texel = min(int2(share * float2(width, height)), int2(width, height) - 1);\n"
	"    return SceneDepth.Load(int3(texel, 0));\n"
	"}\n";

// (G343) The same straight from the samples: of the pixel the copy above would be read at, the first, which is what the copy holds.
static const char DEPTH_STRAIGHT_PIXEL_PROGRAM[] =
	"Texture2DMS<float> SceneDepth : register(t0);\n"
	"float main(float4 position : SV_Position, float2 share : TEXCOORD0) : SV_Depth\n"
	"{\n"
	"    uint width, height, samples;\n"
	"    SceneDepth.GetDimensions(width, height, samples);\n"
	"    int2 texel = min(int2(share * float2(width, height)), int2(width, height) - 1);\n"
	"    return SceneDepth.Load(texel, 0);\n"
	"}\n";

void DX11BackendClass::Downsample_Scene_Depth()
{
	if (!Device->Scene_Is_Scaled() || DepthDownsampleRefused || !Draws_Into_Scene()) {
		return;
	}
	if (DepthResolveState == NULL || DepthResolveRasterizer == NULL) {
		// the resolve's state, made with its programs; a scene without samples never made them
		if (DepthResolveRefused || !Make_Depth_Resolve()) {
			DepthDownsampleRefused = true;
			return;
		}
	}
	if (DepthDownsamplePixelShader == NULL) {
		std::vector<unsigned char> vertex_code;
		std::vector<unsigned char> pixel_code;
		ID3D11Device * device = Device->Get_Device();
		const bool made = Compile_Program(DEPTH_DOWNSAMPLE_VERTEX_PROGRAM, "depthdownsample", VERTEX_PROFILE, vertex_code)
			&& Compile_Program(DEPTH_DOWNSAMPLE_PIXEL_PROGRAM, "depthdownsample", "ps_5_0", pixel_code)
			&& SUCCEEDED(device->CreateVertexShader(&vertex_code[0], vertex_code.size(), NULL,
				&DepthDownsampleVertexShader))
			&& SUCCEEDED(device->CreatePixelShader(&pixel_code[0], pixel_code.size(), NULL,
				&DepthDownsamplePixelShader));
		if (!made) {
			Note_Refusal("the device would not make the pass that takes the scaled scene's depth down");
			if (DepthDownsampleVertexShader != NULL) {
				DepthDownsampleVertexShader->Release();
				DepthDownsampleVertexShader = NULL;
			}
			if (DepthDownsamplePixelShader != NULL) {
				DepthDownsamplePixelShader->Release();
				DepthDownsamplePixelShader = NULL;
			}
			DepthDownsampleRefused = true;
			return;
		}
	}
	/* (G343) The scene's depths made one a pixel nobody else has asked for: at twice the size that is four pixels for each one the screen
		 takes.  Then straight from the samples. */
	ID3D11ShaderResourceView * depth = NULL;
	ID3D11PixelShader * program = DepthDownsamplePixelShader;
	if ((TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_DEPTHS) == 0 && DepthResolveStale && Device->Scene_Is_Multisampled() && !DepthStraightRefused) {
		if (DepthStraightPixelShader == NULL) {
			std::vector<unsigned char> code;
			if (!Compile_Program(DEPTH_STRAIGHT_PIXEL_PROGRAM, "depthstraight", "ps_5_0", code)
					|| FAILED(Device->Get_Device()->CreatePixelShader(&code[0], code.size(), NULL, &DepthStraightPixelShader))) {
				DepthStraightPixelShader = NULL;
				DepthStraightRefused = true;
			}
		}
		if (DepthStraightPixelShader != NULL) {
			depth = Device->Get_Multisampled_Depth_Texture();
			if (depth != NULL) {
				program = DepthStraightPixelShader;
			}
		}
	}
	if (depth == NULL) {
		// With samples, the resolve's single-sample copy, made current first; without, the scene's own.
		Resolve_Scene_Depth();
		depth = Device->Get_Depth_Texture();
	}
	if (depth == NULL) {
		return;
	}

	ID3D11DeviceContext * context = Device->Get_Context();
	D3D11_VIEWPORT saved;
	UINT saved_count = 1;
	context->RSGetViewports(&saved_count, &saved);
	D3D11_VIEWPORT viewport;
	viewport.TopLeftX = 0.0f;
	viewport.TopLeftY = 0.0f;
	viewport.Width = static_cast<float>(Device->Get_Width());
	viewport.Height = static_cast<float>(Device->Get_Height());
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;

	context->OMSetRenderTargets(0, NULL, Device->Get_Depth_Stencil_View());
	context->RSSetViewports(1, &viewport);
	context->RSSetState(DepthResolveRasterizer);
	context->OMSetDepthStencilState(DepthResolveState, 0);
	context->OMSetBlendState(NULL, NULL, 0xffffffff);
	context->IASetInputLayout(NULL);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->VSSetShader(DepthDownsampleVertexShader, NULL, 0);
	context->PSSetShader(program, NULL, 0);
	context->PSSetShaderResources(0, 1, &depth);
	context->Draw(3, 0);
	depth = NULL;
	context->PSSetShaderResources(0, 1, &depth);

	ID3D11RenderTargetView * target = Device->Get_Scene_View();
	context->OMSetRenderTargets(1, &target, Device->Get_Scene_Depth_View());
	if (saved_count == 1) {
		context->RSSetViewports(1, &saved);
	}
	Forget_Bindings();
	++FrameDepthCopies;
}

void DX11BackendClass::Owe_Screen_Depth()
{
	OwedSceneView = Device->Get_Scene_View();
	OwedScaled = Device->Scene_Is_Scaled();
	ScreenDepthOwed = OwedSceneView != Device->Get_Back_Buffer_View() && (OwedScaled || Device->Scene_Is_Multisampled());
}

void DX11BackendClass::Bring_Screen_Depth()
{
	ScreenDepthOwed = false;
	// the first, and one now and then: who asks at a match's start is not who asks late in it
	if (ScreenDepthsEver++ % SCREEN_DEPTH_ASKED_EVERY == 0 && ScreenDepthAskers < SCREEN_DEPTH_ASKERS) {
		void * places[SCREEN_DEPTH_PLACES] = { NULL };
		const unsigned count = CaptureStackBackTrace(0, SCREEN_DEPTH_PLACES, places, NULL);
		const unsigned long long base = (unsigned long long)GetModuleHandleA(NULL);
		for (unsigned place = 0; place < count; ++place) {
			ScreenDepthPlaces[ScreenDepthAskers][place] = (unsigned long long)places[place] - base;
		}
		// the first is this function itself: the states instead
		ScreenDepthPlaces[ScreenDepthAskers][0] = 0xd0000000ull | RenderStates.Get_Render_State(D3DRS_ZENABLE)
			| (RenderStates.Get_Render_State(D3DRS_ZWRITEENABLE) << 4) | (RenderStates.Get_Render_State(D3DRS_ZFUNC) << 8)
			| (RenderStates.Get_Render_State(D3DRS_ALPHABLENDENABLE) << 12);
		++ScreenDepthAskers;
	}
	Device->Set_Scene_View(OwedSceneView, OwedScaled);
	if (!Device->Scene_Is_Scaled() || (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_DEPTHS) != 0) {		// (G343) else it does so itself, if it has to
		Resolve_Scene_Depth();
	}
	Downsample_Scene_Depth();
	Device->Set_Scene_View(NULL);
	// the screen again, under the draw that asked
	ID3D11RenderTargetView * const screen = Device->Get_Back_Buffer_View();
	Device->Get_Context()->OMSetRenderTargets(1, &screen, Device->Get_Depth_Stencil_View());
	Forget_Bindings();
	++ScreenDepthsBrought;
}

bool DX11BackendClass::Reads_Depth_Now() const
{
	return RenderStates.Get_Render_State(D3DRS_ZENABLE) != FALSE && (RenderStates.Get_Render_State(D3DRS_ZWRITEENABLE) != FALSE
		|| RenderStates.Get_Render_State(D3DRS_ZFUNC) != D3DCMP_ALWAYS);
}

void DX11BackendClass::Set_Blast_Lights(const float * lights, unsigned count)
{
	if (count > BLAST_LIGHT_SLOTS) {
		count = BLAST_LIGHT_SLOTS;
	}
	if (count == BlastLightCount
		&& (count == 0 || memcmp(BlastLights, lights, sizeof(float) * BLAST_LIGHT_FLOATS * count) == 0)) {
		return;
	}
	if (count > 0) {
		memcpy(BlastLights, lights, sizeof(float) * BLAST_LIGHT_FLOATS * count);
	}
	BlastLightCount = count;
	ConstantsChanged = true;
}

bool DX11BackendClass::Views_Current_Target(unsigned stage, ID3D11ShaderResourceView * texture) const
{
	if (texture != NULL && texture == SceneStandIn) {
		return true;
	}
	if (texture == NULL || CurrentTarget == NULL) {
		return false;
	}
	// The whole scene is drawn into a target when the screen filters are on, and asking every
	// texture of every draw which resource it views went through the runtime twice a stage: 4% of
	// the fireball frame. The answer only changes with the view or the target, and a new target
	// calls Forget_Bindings, which clears these.
	if (texture != TargetCheckedViews[stage]) {
		ID3D11Resource * resource = NULL;
		texture->GetResource(&resource);
		resource->Release();
		TargetCheckedViews[stage] = texture;
		TargetCheckedIsTarget[stage] = resource == CurrentTargetResource;
	}
	return TargetCheckedIsTarget[stage];
}

bool DX11BackendClass::Samples_Current_Target() const
{
	for (unsigned stage = 0; stage < DX11_BACKEND_TEXTURE_STAGES; ++stage) {
		if (Views_Current_Target(stage, Textures[stage])) {
			return true;
		}
	}
	return false;
}

/** The inverse of a four by four, by cofactors.  Nothing else in the backend needed one: every
		other matrix it holds arrives ready to use, and this is the one journey that goes the other
		way, out of the frame's clip space and back into the world. */
static bool invert(const float in[16], float out[16])
{
	const float a00 = in[0],  a01 = in[1],  a02 = in[2],  a03 = in[3];
	const float a10 = in[4],  a11 = in[5],  a12 = in[6],  a13 = in[7];
	const float a20 = in[8],  a21 = in[9],  a22 = in[10], a23 = in[11];
	const float a30 = in[12], a31 = in[13], a32 = in[14], a33 = in[15];

	const float b00 = a00 * a11 - a01 * a10;
	const float b01 = a00 * a12 - a02 * a10;
	const float b02 = a00 * a13 - a03 * a10;
	const float b03 = a01 * a12 - a02 * a11;
	const float b04 = a01 * a13 - a03 * a11;
	const float b05 = a02 * a13 - a03 * a12;
	const float b06 = a20 * a31 - a21 * a30;
	const float b07 = a20 * a32 - a22 * a30;
	const float b08 = a20 * a33 - a23 * a30;
	const float b09 = a21 * a32 - a22 * a31;
	const float b10 = a21 * a33 - a23 * a31;
	const float b11 = a22 * a33 - a23 * a32;

	const float determinant = b00 * b11 - b01 * b10 + b02 * b09 + b03 * b08 - b04 * b07 + b05 * b06;
	if (determinant > -1e-12f && determinant < 1e-12f) {
		return false;
	}
	const float scale = 1.0f / determinant;

	out[0]  = ( a11 * b11 - a12 * b10 + a13 * b09) * scale;
	out[1]  = (-a01 * b11 + a02 * b10 - a03 * b09) * scale;
	out[2]  = ( a31 * b05 - a32 * b04 + a33 * b03) * scale;
	out[3]  = (-a21 * b05 + a22 * b04 - a23 * b03) * scale;
	out[4]  = (-a10 * b11 + a12 * b08 - a13 * b07) * scale;
	out[5]  = ( a00 * b11 - a02 * b08 + a03 * b07) * scale;
	out[6]  = (-a30 * b05 + a32 * b02 - a33 * b01) * scale;
	out[7]  = ( a20 * b05 - a22 * b02 + a23 * b01) * scale;
	out[8]  = ( a10 * b10 - a11 * b08 + a13 * b06) * scale;
	out[9]  = (-a00 * b10 + a01 * b08 - a03 * b06) * scale;
	out[10] = ( a30 * b04 - a31 * b02 + a33 * b00) * scale;
	out[11] = (-a20 * b04 + a21 * b02 - a23 * b00) * scale;
	out[12] = (-a10 * b09 + a11 * b07 - a12 * b06) * scale;
	out[13] = ( a00 * b09 - a01 * b07 + a02 * b06) * scale;
	out[14] = (-a30 * b03 + a31 * b01 - a32 * b00) * scale;
	out[15] = ( a20 * b03 - a21 * b01 + a22 * b00) * scale;
	return true;
}

bool DX11BackendClass::Scene_World_From_Clip(float world_from_clip[16]) const
{
	// The scene camera the shadow pass handed over at the top of the frame, not whatever the last
	// draw left: a camera space particle run leaves an identity view, the interface an orthographic
	// projection.  Every perspective draw of the scene shares the camera's projection.
	// Its projection too, not the one the last draw left: the haze goes on after the water and the
	// translucent meshes, and depth read back through any other projection lands the pixel at
	// another distance along its own ray.
	if (!SceneViewThisFrame || SceneProjection[11] == 0.0f) {
		return false;
	}
	float scene_clip[16];
	multiply(SceneView, SceneProjection, scene_clip);
	return invert(scene_clip, world_from_clip);
}

/** What is in the map, read back once.  A caster pass that drew nothing leaves every texel at the
		clear value, which no draw count tells apart from a pass that drew the whole world. */
std::string DX11BackendClass::Shadow_Map_Report()
{
	if (ShadowMapSurface == NULL) {
		return "no shadow map";
	}

	D3D11_TEXTURE2D_DESC description;
	ShadowMapSurface->GetDesc(&description);
	description.Usage = D3D11_USAGE_STAGING;
	description.BindFlags = 0;
	description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	description.MiscFlags = 0;

	ID3D11Texture2D * staging = NULL;
	if (FAILED(Device->Get_Device()->CreateTexture2D(&description, NULL, &staging))) {
		return "no staging copy of the shadow map";
	}

	Device->Get_Context()->CopyResource(staging, ShadowMapSurface);

	std::string answer = "unreadable shadow map";
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (SUCCEEDED(Device->Get_Context()->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
		const unsigned DEPTH_BITS = 24;
		const float FURTHEST = (float)((1u << DEPTH_BITS) - 1);
		unsigned drawn = 0;
		float nearest = 1.0f;
		double sum = 0.0;
		for (unsigned row = 0; row < description.Height; ++row) {
			const unsigned * line = (const unsigned *)((const unsigned char *)mapped.pData
				+ row * mapped.RowPitch);
			for (unsigned column = 0; column < description.Width; ++column) {
				const float depth = (float)(line[column] & 0x00FFFFFF) / FURTHEST;
				if (depth < 1.0f) {
					++drawn;
					sum += depth;
					if (depth < nearest) {
						nearest = depth;
					}
				}
			}
		}
		Device->Get_Context()->Unmap(staging, 0);

		char line[160];
		const unsigned texels = description.Width * description.Height;
		snprintf(line, sizeof(line),
			"%ux%u, %u texels drawn into (%.1f%%), nearest %.4f, mean %.4f",
			description.Width, description.Height, drawn, 100.0f * (float)drawn / (float)texels,
			nearest, (drawn > 0) ? sum / drawn : 1.0);
		answer = line;
	}

	staging->Release();
	return answer;
}

void DX11BackendClass::Set_Render_State(D3DRENDERSTATETYPE state, DWORD value)
{
	// The raw value, not Get_Render_State: that one answers for the caster pass while it runs.
	if (RenderStates.Get_Stored_Render_State(state) != value) {
		RenderStates.Set_Render_State(state, value);
		// Only these reach the constant blocks; see Upload_Vertex_Constants and
		// Upload_Pixel_Constants.  The blend switch is there because the caster pass's alpha
		// reference depends on it.  A blend, depth or cull change used to rebuild and compare both
		// blocks to find the same bytes.
		// The first two groups are read by a constant block and by nothing else: no description and
		// no state object is built from them, so they leave both alone.  Every object sets its own
		// ambient, and a scaled one turns NORMALIZENORMALS, which nothing here reads, on and off
		// around its draws; each of those sent the next draw down the whole Resolve.
		switch (state) {
		case D3DRS_AMBIENT:
		case D3DRS_FOGSTART:
		case D3DRS_FOGEND:
		case D3DRS_FOGDENSITY:
			VertexConstantsChanged = true;
			return;
		case D3DRS_FOGCOLOR:
		case D3DRS_TEXTUREFACTOR:
		case D3DRS_ALPHAREF:
			PixelConstantsChanged = true;
			return;
		case D3DRS_NORMALIZENORMALS:
			return;
		case D3DRS_STENCILREF:		// (G293) the call's own number, in no description
			StateObjectsChanged = true;
			return;
		case D3DRS_ALPHABLENDENABLE:
		case D3DRS_SRCBLEND:		// a multiply pass takes no blast light (Upload_Pixel_Constants)
		case D3DRS_DESTBLEND:
			PixelBlendChanged = true;
			break;
		default:
			break;
		}
		PipelineChanged = true;
		StateObjectsChanged = true;
	}
}

void DX11BackendClass::Set_Texture_Stage_State(unsigned stage, D3DTEXTURESTAGESTATETYPE state,
	DWORD value)
{
	if (stage < DX11_BACKEND_TEXTURE_STAGES && static_cast<unsigned>(state) < DX11_BACKEND_STAGE_STATES
			&& StageStates[stage][state] != value) {
		StageStates[stage][state] = value;
		PipelineChanged = true;
	}
}

void DX11BackendClass::Set_Sampler_State(unsigned sampler, D3DSAMPLERSTATETYPE state, DWORD value)
{
	if (sampler < DX11_BACKEND_TEXTURE_STAGES
			&& Samplers[sampler].Get_Sampler_State(state) != value) {
		Samplers[sampler].Set_Sampler_State(state, value);
		SamplerChanged[sampler] = true;
	}
}

// Only whether a stage has a texture reaches a description; which one is bound is read at bind time.
void DX11BackendClass::Set_Texture(unsigned stage, ID3D11ShaderResourceView * texture)
{
	if (stage < DX11_BACKEND_TEXTURE_STAGES) {
		if ((Textures[stage] == NULL) != (texture == NULL)) {
			PipelineChanged = true;
		}
		// Sampling the current target takes a draw off the shadow receivers (Shadow_Receiving), so a
		// change into or out of that is a change of pipeline.  The old view's answer is in the cache
		// when it was drawn with; when it is not, it is taken as yes.
		else if (texture != Textures[stage] && (CurrentTarget != NULL || texture == SceneStandIn
				|| Textures[stage] == SceneStandIn)) {
			const bool was_target = (TargetCheckedViews[stage] == Textures[stage])
				? TargetCheckedIsTarget[stage] : true;
			if (was_target || Views_Current_Target(stage, texture)) {
				PipelineChanged = true;
			}
		}
		if (texture != Textures[stage]) {
			TexturesChanged = true;
		}
		Textures[stage] = texture;
	}
	else {
		Set_Water_Texture(stage, texture);
	}
}

void DX11BackendClass::Set_Headlights(const float * lights, unsigned count, const float gain[3])
{
	if (count > HEADLIGHT_SLOTS) {
		count = HEADLIGHT_SLOTS;
	}
	if (count == HeadlightCount && memcmp(HeadlightGain, gain, sizeof(HeadlightGain)) == 0
		&& (count == 0 || memcmp(Headlights, lights, sizeof(float) * 8 * count) == 0)) {
		return;
	}
	if (count > 0) {
		memcpy(Headlights, lights, sizeof(float) * 8 * count);
	}
	memcpy(HeadlightGain, gain, sizeof(HeadlightGain));
	HeadlightCount = count;
	ConstantsChanged = true;
}

void DX11BackendClass::Set_Vertex_Format(DWORD fvf)
{
	if (VertexFormat != fvf) {
		VertexFormat = fvf;
		PipelineChanged = true;
	}
}

void DX11BackendClass::Set_Pixel_Program(EngineShaderProgram program, bool bound,
	const char * file_name)
{
	// The wrapper clears both programs on every vertex buffer it applies, so only a different one
	// counts.  A foreign shader is refused before Resolve and is no input to it.
	const EngineShaderProgram ground = !bound ? ENGINE_SHADER_NONE : OnePicture ? EngineShader_One_Picture(program) : program;
	const EngineShaderProgram resolved = GroundShore ? EngineShader_With_Shore(ground) : ground;		// (G462)
	if (PixelProgram != resolved) {
		PipelineChanged = true;
	}
	PixelProgram = resolved;
	ForeignPixelShader = bound && program == ENGINE_SHADER_NONE;
	ForeignPixelName = ForeignPixelShader ? file_name : "";
}

void DX11BackendClass::Set_Vertex_Program(EngineShaderProgram program, bool bound,
	const char * file_name)
{
	const EngineShaderProgram resolved = bound ? program : ENGINE_SHADER_NONE;
	if (VertexProgram != resolved) {
		PipelineChanged = true;
	}
	VertexProgram = resolved;
	ForeignVertexShader = bound && program == ENGINE_SHADER_NONE;
	ForeignVertexName = ForeignVertexShader ? file_name : "";
}

// Named by whichever half has no program, and by both when neither does.
void DX11BackendClass::Note_Foreign_Refusal()
{
	std::string which = ForeignVertexShader ? ForeignVertexName : std::string();
	if (ForeignPixelShader) {
		if (!which.empty()) {
			which += " with ";
		}
		which += ForeignPixelName;
	}
	++ForeignRefusals[which];
}

unsigned DX11BackendClass::Foreign_Report_Count() const
{
	return (unsigned)ForeignRefusals.size();
}

const char * DX11BackendClass::Foreign_Report(unsigned index)
{
	std::map<std::string, unsigned long long>::const_iterator entry = ForeignRefusals.begin();
	for (unsigned step = 0; step < index && entry != ForeignRefusals.end(); ++step) {
		++entry;
	}
	if (entry == ForeignRefusals.end()) {
		return "";
	}

	char tail[64];
	snprintf(tail, sizeof(tail), " -> %llu draws", entry->second);
	ReportLine = entry->first + tail;
	return ReportLine.c_str();
}

void DX11BackendClass::Set_Vertex_Program_Constant(unsigned first_register, const float * values,
	unsigned count)
{
	if (first_register + count > ENGINE_SHADER_CONSTANTS) {
		return;
	}
	memcpy(EngineConstants[first_register], values, sizeof(float) * 4 * count);
}

void DX11BackendClass::Set_Stream_Source(ID3D11Buffer * buffer, unsigned stride, unsigned offset)
{
	StreamBuffer = buffer;
	StreamStride = stride;
	StreamOffset = offset;
}

void DX11BackendClass::Set_Indices(ID3D11Buffer * buffer, DXGI_FORMAT format)
{
	IndexBuffer = buffer;
	IndexFormat = format;
}

void DX11BackendClass::Set_Transform(D3DTRANSFORMSTATETYPE state, const float matrix[16])
{
	float * held = NULL;
	switch (state) {
	case D3DTS_WORLD:       held = World; break;
	case D3DTS_VIEW:        held = View; break;
	case D3DTS_PROJECTION:  held = Projection; break;
	default:
		if (state >= D3DTS_TEXTURE0
			&& state < D3DTS_TEXTURE0 + (int)DX11_BACKEND_TEXTURE_STAGES) {
			held = TextureTransforms[state - D3DTS_TEXTURE0];
		}
		break;
	}
	if (held != NULL && memcmp(held, matrix, sizeof(float) * 16) != 0) {
		memcpy(held, matrix, sizeof(float) * 16);
		// The pixel block reads the view and the projection; the world and the texture transforms
		// are the vertex block's alone.  (2026-11-25) The view and the projection are weighed
		// against the ones each block was built with (Upload_Constants), not against the last set.
		if (held == View || held == Projection) {
			ViewProjectionChanged = true;
			++ViewTurn;		// (G264)
		} else if (held == World) {
			WorldChanged = true;
		} else {
			VertexConstantsChanged = true;
		}
	}
}

// (tcdiag8, 2026-12-04) the colour probe; see the header.  Every blast light is listed, with the world position
// RTS3DScene handed over, while the line has room.
void DX11BackendClass::Probe_Describe_Lighting(char * out, size_t size) const
{
	int at = snprintf(out, size, "d3d11 material d %.2f %.2f %.2f a %.2f %.2f %.2f e %.2f %.2f %.2f; ambient %08lx;"
		" lighting %lu diffuse from %lu ambient from %lu vertex colour %lu fvf %lx; %u blast lights; changed: vertex constants %d,"
		" constants %d, pipeline %d; instanced %d;",
		MaterialDiffuse[0], MaterialDiffuse[1], MaterialDiffuse[2], MaterialAmbient[0], MaterialAmbient[1], MaterialAmbient[2],
		MaterialEmissive[0], MaterialEmissive[1], MaterialEmissive[2],
		(unsigned long)RenderStates.Get_Render_State(D3DRS_AMBIENT), (unsigned long)RenderStates.Get_Render_State(D3DRS_LIGHTING),
		(unsigned long)RenderStates.Get_Render_State(D3DRS_DIFFUSEMATERIALSOURCE),
		(unsigned long)RenderStates.Get_Render_State(D3DRS_AMBIENTMATERIALSOURCE),
		(unsigned long)RenderStates.Get_Render_State(D3DRS_COLORVERTEX), (unsigned long)VertexFormat, BlastLightCount,
		VertexConstantsChanged ? 1 : 0, ConstantsChanged ? 1 : 0, PipelineChanged ? 1 : 0, InstancedDraw ? 1 : 0);
	for (unsigned i = 0; i < MAXIMUM_VERTEX_LIGHTS && at > 0 && at < (int)size - 160; ++i) {
		const Light & light = Lights[i];
		if (!light.Enabled) {
			at += snprintf(out + at, size - at, " light %u off;", i);
			continue;
		}
		at += snprintf(out + at, size - at, " light %u type %lu d %.2f %.2f %.2f a %.2f %.2f %.2f to %.2f %.2f %.2f at %.0f %.0f %.0f;",
			i, (unsigned long)light.Type, light.Diffuse[0], light.Diffuse[1], light.Diffuse[2], light.Ambient[0], light.Ambient[1],
			light.Ambient[2], light.Direction[0], light.Direction[1], light.Direction[2], light.Position[0], light.Position[1],
			light.Position[2]);
	}
	for (unsigned i = 0; i < BlastLightCount && at > 0 && at < (int)size - 160; ++i) {
		at += snprintf(out + at, size - at, " blast %u at %.0f %.0f %.0f reach %.0f d %.2f %.2f %.2f a %.2f %.2f %.2f;", i,
			BlastLights[i][0], BlastLights[i][1], BlastLights[i][2], BlastLights[i][3], BlastLights[i][4], BlastLights[i][5],
			BlastLights[i][6], BlastLights[i][8], BlastLights[i][9], BlastLights[i][10]);
	}
}

void DX11BackendClass::Set_Material(const float ambient[4], const float diffuse[4],
	const float specular[4], const float emissive[4], float power)
{
	// The wrapper reapplies the material on every mesh whether or not it changed.
	if (memcmp(MaterialAmbient, ambient, sizeof(MaterialAmbient)) == 0
		&& memcmp(MaterialDiffuse, diffuse, sizeof(MaterialDiffuse)) == 0
		&& memcmp(MaterialSpecular, specular, sizeof(MaterialSpecular)) == 0
		&& memcmp(MaterialEmissive, emissive, sizeof(MaterialEmissive)) == 0
		&& memcmp(&MaterialPower, &power, sizeof(MaterialPower)) == 0) {
		return;
	}
	memcpy(MaterialAmbient, ambient, sizeof(MaterialAmbient));
	memcpy(MaterialDiffuse, diffuse, sizeof(MaterialDiffuse));
	memcpy(MaterialSpecular, specular, sizeof(MaterialSpecular));
	memcpy(MaterialEmissive, emissive, sizeof(MaterialEmissive));
	MaterialPower = power;
	VertexConstantsChanged = true;
}

void DX11BackendClass::Set_Light(unsigned index, DWORD type, const float position[4],
	const float direction[4], const float diffuse[4], const float specular[4],
	const float attenuation[4], const float spot[4], const float ambient[4])
{
	if (index >= MAXIMUM_VERTEX_LIGHTS) {
		return;
	}

	// Set_Light_Environment marks all four lights on every object it lights, so most of these
	// arrive unchanged.  Only whether a light is on and its type reach the pipeline description.
	Light & light = Lights[index];
	const bool pipeline_changed = !light.Enabled || light.Type != type;
	if (!pipeline_changed
		&& memcmp(light.Position, position, sizeof(light.Position)) == 0
		&& memcmp(light.Direction, direction, sizeof(light.Direction)) == 0
		&& memcmp(light.Diffuse, diffuse, sizeof(light.Diffuse)) == 0
		&& memcmp(light.Specular, specular, sizeof(light.Specular)) == 0
		&& memcmp(light.Attenuation, attenuation, sizeof(light.Attenuation)) == 0
		&& memcmp(light.Spot, spot, sizeof(light.Spot)) == 0
		&& memcmp(light.Ambient, ambient, sizeof(light.Ambient)) == 0) {
		return;
	}
	light.Enabled = true;
	light.Type = type;
	memcpy(light.Position, position, sizeof(light.Position));
	memcpy(light.Direction, direction, sizeof(light.Direction));
	memcpy(light.Diffuse, diffuse, sizeof(light.Diffuse));
	memcpy(light.Specular, specular, sizeof(light.Specular));
	memcpy(light.Attenuation, attenuation, sizeof(light.Attenuation));
	memcpy(light.Spot, spot, sizeof(light.Spot));
	memcpy(light.Ambient, ambient, sizeof(light.Ambient));
	// The lights are the vertex block's alone; the pixel block's lamps and blasts are its own.
	VertexConstantsChanged = true;
	if (pipeline_changed) {
		PipelineChanged = true;
	}
}

void DX11BackendClass::Disable_Light(unsigned index)
{
	if (index < MAXIMUM_VERTEX_LIGHTS && Lights[index].Enabled) {
		Lights[index].Enabled = false;
		VertexConstantsChanged = true;
		PipelineChanged = true;
	}
}

void DX11BackendClass::Set_Texture_Missing(unsigned stage, bool missing)
{
	if (stage < DX11_BACKEND_TEXTURE_STAGES) {
		MissingTexture[stage] = missing;
	}
}

// A stage only matters while its colour operation is on: the engine leaves textures bound at stages
// it has switched off, and refusing for one of those would refuse most of the frame.
bool DX11BackendClass::Any_Missing_Texture() const
{
	for (unsigned stage = 0; stage < DX11_BACKEND_TEXTURE_STAGES; ++stage) {
		if (StageStates[stage][D3DTSS_COLOROP] == D3DTOP_DISABLE) {
			break;
		}
		if (MissingTexture[stage]) {
			return true;
		}
	}
	return false;
}

void DX11BackendClass::Set_Dump_Directory(const char * directory)
{
	DumpDirectory = directory == NULL ? "" : directory;

	// fopen will not make the directory, and a dump that writes nothing looks exactly like a run
	// that built no pipelines.  An existing one comes back as an error and is ignored.
	if (!DumpDirectory.empty()) {
		CreateDirectoryA(DumpDirectory.c_str(), NULL);
	}
}

void DX11BackendClass::Set_Shader_Cache_Path(const char * path)
{
	ShaderCachePath = (path == NULL) ? "" : path;
	if (ShaderCachePath.empty()) {
		return;
	}
	read_program_file(ShaderCachePath.c_str(), CompiledPrograms);
}

void DX11BackendClass::Load_Shipped_Programs(const char * path)
{
	if (path != NULL && path[0] != '\0') {
		ShippedPrograms = read_program_file(path, CompiledPrograms);
	}
}

void DX11BackendClass::Save_Shader_Cache_If_Due()
{
	// Once a frame, so a program whose effect was gone before it landed still reaches the file.
	Take_Off_Frame_Programs();
	if (!ShaderCacheChanged) {
		return;
	}
	const unsigned long now = GetTickCount();
	if (LastShaderCacheSave != 0 && now - LastShaderCacheSave < SHADER_CACHE_SAVE_INTERVAL_MS) {
		return;
	}
	if (!Save_Shader_Cache(true)) {
		return;			// the last one is still on its way: at the next picture
	}
	ShaderCacheChanged = false;
	LastShaderCacheSave = now;
}

static void write_shader_cache_file(const std::string & path, const std::vector<unsigned char> & bytes)
{
	// Into a file beside it, then over it: a run killed while writing leaves the previous cache whole.
	const std::string writing = path + ".writing";
	FILE * file = fopen(writing.c_str(), "wb");
	if (file == NULL) {
		return;
	}
	fwrite(&bytes[0], bytes.size(), 1, file);
	const bool written = ferror(file) == 0;
	fclose(file);
	if (!written || !MoveFileExA(writing.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
		DeleteFileA(writing.c_str());
	}
}

/* (G381) A new program in the middle of a match had the whole file written by the thread that draws: seven milliseconds of one picture.  Its
	 bytes are put together here, the disk is a thread's of its own.  False: one is writing still. */
bool DX11BackendClass::Save_Shader_Cache(bool aside) const
{
	if (ShaderCachePath.empty()) {
		return true;
	}
	if (aside && ShaderCacheIsWritten.load()) {
		return false;
	}
	while (ShaderCacheIsWritten.load()) {
		Sleep(1);			// the last word is this one's
	}
	size_t total = sizeof(SHADER_CACHE_MAGIC);
	std::map<unsigned long long, std::vector<unsigned char> >::const_iterator entry;
	for (entry = CompiledPrograms.begin(); entry != CompiledPrograms.end(); ++entry) {
		total += sizeof(entry->first) + sizeof(unsigned int) + entry->second.size();
	}
	std::vector<unsigned char> bytes;
	bytes.reserve(total);
	const unsigned char * part = reinterpret_cast<const unsigned char *>(&SHADER_CACHE_MAGIC);
	bytes.insert(bytes.end(), part, part + sizeof(SHADER_CACHE_MAGIC));
	for (entry = CompiledPrograms.begin(); entry != CompiledPrograms.end(); ++entry) {
		const unsigned int size = static_cast<unsigned int>(entry->second.size());
		part = reinterpret_cast<const unsigned char *>(&entry->first);
		bytes.insert(bytes.end(), part, part + sizeof(entry->first));
		part = reinterpret_cast<const unsigned char *>(&size);
		bytes.insert(bytes.end(), part, part + sizeof(size));
		bytes.insert(bytes.end(), entry->second.begin(), entry->second.end());
	}
	if (!aside) {
		write_shader_cache_file(ShaderCachePath, bytes);
		return true;
	}
	ShaderCacheIsWritten = true;
	const std::string path = ShaderCachePath;
	std::thread writer([path](std::vector<unsigned char> what) {
		write_shader_cache_file(path, what);
		ShaderCacheIsWritten = false;
	}, std::move(bytes));
	writer.detach();
	return true;
}

bool DX11BackendClass::Compile_Program(const std::string & source, const char * name,
	const char * profile, std::vector<unsigned char> & bytecode, unsigned flags)
{
	const unsigned long long hash = program_hash(profile, source, flags);
	std::map<unsigned long long, std::vector<unsigned char> >::const_iterator known
		= CompiledPrograms.find(hash);
	if (known != CompiledPrograms.end()) {
		bytecode = known->second;
		return true;
	}

	D3DCompileFunction compiler = compiler_function();
	if (compiler == NULL) {
		return false;
	}

	ID3DBlob * code = NULL;
	ID3DBlob * errors = NULL;
	if (FAILED(compiler(source.c_str(), source.size(), name, NULL, NULL, ENTRY_POINT, profile, flags, 0,
			&code, &errors))) {
		Record_Compiler_Error(name, errors);
		return false;
	}
	if (errors != NULL) {
		errors->Release();
	}

	const unsigned char * bytes = static_cast<const unsigned char *>(code->GetBufferPointer());
	bytecode.assign(bytes, bytes + code->GetBufferSize());
	code->Release();

	CompiledPrograms[hash] = bytecode;
	ShaderCacheChanged = true;
	return true;
}

// Jobs waiting at once.  A frame meets a handful of new programs at most; past this a program
// compiles on the spot, as before.
static const size_t COMPILE_QUEUE_LIMIT = 64;

// Two threads, because one left the last of a match's first eight new programs waiting 0.9 s.
static const unsigned COMPILE_THREADS = 2;

// Threads that run D3DCompile, which d3dcompiler_47 allows from any thread.  They never see the
// device, the context or the backend's maps: jobs go in and bytecode comes out under one lock, and
// the render thread moves the bytecode into CompiledPrograms.
struct DX11BackendClass::CompileWorker
{
	struct Job
	{
		unsigned long long Hash;
		std::string Source;
		std::string Name;
		std::string Profile;
		unsigned Flags;
		double Queued;
	};
	struct Done
	{
		unsigned long long Hash;
		bool Compiled;
		std::vector<unsigned char> Bytecode;
		double Milliseconds;
	};

	explicit CompileWorker(D3DCompileFunction compiler)
		: Compiler(compiler), Stopping(false)
	{
		for (unsigned index = 0; index < COMPILE_THREADS; ++index) {
			Threads[index] = std::thread(&CompileWorker::Run, this);
		}
	}

	void Run()
	{
		for (;;) {
			Job job;
			{
				std::unique_lock<std::mutex> hold(Lock);
				Wake.wait(hold, [this] { return Stopping || !Jobs.empty(); });
				if (Stopping) {
					return;
				}
				job = std::move(Jobs.front());
				Jobs.pop_front();
			}
			Done done;
			done.Hash = job.Hash;
			ID3DBlob * code = NULL;
			ID3DBlob * errors = NULL;
			done.Compiled = SUCCEEDED(Compiler(job.Source.c_str(), job.Source.size(), job.Name.c_str(), NULL,
				NULL, ENTRY_POINT, job.Profile.c_str(), job.Flags, 0, &code, &errors));
			if (done.Compiled) {
				const unsigned char * bytes = static_cast<const unsigned char *>(code->GetBufferPointer());
				done.Bytecode.assign(bytes, bytes + code->GetBufferSize());
				code->Release();
			}
			if (errors != NULL) {
				errors->Release();
			}
			done.Milliseconds = DX11Resource_Milliseconds_Now() - job.Queued;
			std::lock_guard<std::mutex> hold(Lock);
			Finished.push_back(std::move(done));
		}
	}

	D3DCompileFunction Compiler;
	std::mutex Lock;
	std::condition_variable Wake;
	std::deque<Job> Jobs;
	std::vector<Done> Finished;
	std::set<unsigned long long> Queued;	// queued, running or finished and not yet taken
	bool Stopping;
	std::thread Threads[COMPILE_THREADS];
};

bool DX11BackendClass::Compiles_Off_Frame() const
{
	if (!CompileOffFrame || VertexProgram != ENGINE_SHADER_NONE || PixelProgram != ENGINE_SHADER_NONE
		|| CurrentTarget != NULL || ShadowMapBound || (VertexFormat & D3DFVF_XYZRHW) != 0) {
		return false;
	}
	// A perspective projection has nought in its corner; Render2D's identity and an orthographic
	// overlay have one, and those are the interface.  Camera-space particles keep the perspective.
	if (Projection[15] != 0.0f) {
		return false;
	}
	if (RenderStates.Get_Render_State(D3DRS_ALPHABLENDENABLE) != FALSE) {
		const DWORD source = RenderStates.Get_Render_State(D3DRS_SRCBLEND);
		const DWORD destination = RenderStates.Get_Render_State(D3DRS_DESTBLEND);
		if (source == D3DBLEND_DESTCOLOR || source == D3DBLEND_ZERO || destination == D3DBLEND_SRCCOLOR) {
			return false;
		}
	}
	return true;
}

bool DX11BackendClass::Queue_Off_Frame(unsigned long long hash, const std::string & source,
	const char * name, const char * profile, unsigned flags)
{
	if (Worker == NULL) {
		D3DCompileFunction compiler = compiler_function();
		if (compiler == NULL) {
			return false;
		}
		Worker = new CompileWorker(compiler);
	}
	std::lock_guard<std::mutex> hold(Worker->Lock);
	if (Worker->Queued.count(hash) != 0) {
		return true;
	}
	if (Worker->Jobs.size() >= COMPILE_QUEUE_LIMIT) {
		return false;
	}
	CompileWorker::Job job = { hash, source, name, profile, flags, DX11Resource_Milliseconds_Now() };
	Worker->Jobs.push_back(std::move(job));
	Worker->Queued.insert(hash);
	Worker->Wake.notify_one();
	return true;
}

void DX11BackendClass::Take_Off_Frame_Programs()
{
	if (Worker == NULL) {
		return;
	}
	std::vector<CompileWorker::Done> finished;
	{
		std::lock_guard<std::mutex> hold(Worker->Lock);
		finished.swap(Worker->Finished);
		for (size_t index = 0; index < finished.size(); ++index) {
			Worker->Queued.erase(finished[index].Hash);
		}
	}
	for (size_t index = 0; index < finished.size(); ++index) {
		CompileWorker::Done & done = finished[index];
		if (!done.Compiled) {
			FailedOffFrame[done.Hash] = true;
			continue;
		}
		CompiledPrograms[done.Hash].swap(done.Bytecode);
		ShaderCacheChanged = true;
		++ProgramsCompiledOffFrame;
		if (done.Milliseconds > LongestOffFrameMilliseconds) {
			LongestOffFrameMilliseconds = done.Milliseconds;
		}
	}
}

void DX11BackendClass::Stop_Compile_Worker()
{
	if (Worker == NULL) {
		return;
	}
	{
		std::lock_guard<std::mutex> hold(Worker->Lock);
		Worker->Stopping = true;
	}
	Worker->Wake.notify_all();
	// At most the compile each thread is in the middle of; the jobs behind them are dropped and
	// queued again by the next draw that wants them.
	for (unsigned index = 0; index < COMPILE_THREADS; ++index) {
		Worker->Threads[index].join();
	}
	Take_Off_Frame_Programs();
	delete Worker;
	Worker = NULL;
	PendingPipelines.clear();
}

bool DX11BackendClass::Compile_Pixel_Program(const std::string & source, const char * name,
	std::vector<unsigned char> & bytecode)
{
	return Compile_Program(source, name, PIXEL_PROFILE, bytecode);
}

// The key has characters a file name cannot carry, so it becomes the file's first line and the
// name is a number.  Both programs of one pipeline go in one file, in the order they run.
void DX11BackendClass::Dump_Program(const std::string & key, const std::string & vertex_hlsl,
	const std::string & pixel_hlsl)
{
	if (DumpDirectory.empty()) {
		return;
	}

	char path[512];
	snprintf(path, sizeof(path), "%s/pipeline%03u.hlsl", DumpDirectory.c_str(), PipelinesBuilt);
	FILE * file = fopen(path, "wb");
	if (file == NULL) {
		return;
	}

	fprintf(file, "// state: %s\n\n// ---- vertex ----\n%s\n// ---- pixel ----\n%s\n",
		key.c_str(), vertex_hlsl.c_str(), pixel_hlsl.c_str());
	fclose(file);
}

void DX11BackendClass::Begin_Scene()
{
	SceneDepthStale = true;
	SceneColourStale = true;
	Water_Scene_Changed(NULL);

	// A scene can begin with a render target already set: the water's reflection and the shadow
	// projector both set theirs and then call WW3D::Begin_Render, and forcing the back buffer here
	// sent the reflection scene, and its clear, over the picture that was already drawn.
	if (CurrentTarget != NULL) {
		return;
	}

	ID3D11RenderTargetView * target = Device->Get_Scene_View();
	if (target == NULL) {
		return;
	}

	Device->Get_Context()->OMSetRenderTargets(1, &target, Device->Get_Scene_Depth_View());
	Forget_Bindings();
	Set_Viewport(0, 0, Device->Get_Width(), Device->Get_Height(), true);
}

ID3D11DepthStencilView * DX11BackendClass::Depth_For(unsigned width, unsigned height)
{
	// A target the size of the back buffer shares the back buffer's depth, because that is what
	// the Direct3D 9 device does: the screen filters redirect the scene into a texture and hand
	// SetRenderTarget the depth surface the frame's Begin_Render already cleared.  Made separately
	// here, nothing ever cleared it, every triangle in the scene failed the depth test, and the
	// texture the composite sampled held its clear colour and nothing else - a black world under a
	// live command bar, which is what the bloom looked like for two sessions.
	if (width == Device->Get_Width() && height == Device->Get_Height()) {
		return Device->Get_Depth_Stencil_View();
	}

	const unsigned long long key = (static_cast<unsigned long long>(width) << 32) | height;
	std::map<unsigned long long, ID3D11DepthStencilView *>::const_iterator existing
		= TargetDepths.find(key);
	if (existing != TargetDepths.end()) {
		return existing->second;
	}

	ID3D11Texture2D * texture = NULL;
	ID3D11ShaderResourceView * unused = NULL;
	if (!DX11Resource_Create_Texture(Device->Get_Device(), width, height, 1, D3DFMT_D24S8,
			D3DPOOL_DEFAULT, D3DUSAGE_DEPTHSTENCIL, &texture, &unused)) {
		Note_Refusal("the device refused a depth buffer for a render target");
		TargetDepths[key] = NULL;
		return NULL;
	}

	ID3D11DepthStencilView * view = NULL;
	if (FAILED(Device->Get_Device()->CreateDepthStencilView(texture, NULL, &view))) {
		Note_Refusal("the device refused a depth view for a render target");
		view = NULL;
	}
	else {
		// A new depth texture holds whatever the driver left in it, which reads as everything being
		// nearer than anything about to be drawn.  Nothing else clears this one: the engine's own
		// clear goes to whichever surface Direct3D 9 has bound, and this surface has no D3D9 twin.
		Device->Get_Context()->ClearDepthStencilView(view,
			D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
	}
	texture->Release();

	TargetDepths[key] = view;
	return view;
}

// The last few target changes rather than the first few: the first are the loading screen's, and
// the question is which target the scene itself is drawn into.
void DX11BackendClass::Trace_Target(const char * what, unsigned width, unsigned height)
{
	char line[80];
	if (width == 0) {
		snprintf(line, sizeof(line), "%s after %llu draws", what, DrawsMade);
	}
	else {
		snprintf(line, sizeof(line), "%s %ux%u after %llu draws", what, width, height, DrawsMade);
	}
	TargetTrace.push_back(line);
	if (TargetTrace.size() > TARGET_TRACE_LIMIT) {
		TargetTrace.erase(TargetTrace.begin());
	}
}

void DX11BackendClass::Set_Render_Target(ID3D11RenderTargetView * target)
{
	if (target == NULL) {
		++TargetsRestored;
		Trace_Target("back buffer", 0, 0);
		CurrentTarget = NULL;
		CurrentDepth = NULL;
		ID3D11RenderTargetView * back_buffer = Device->Get_Scene_View();
		if (back_buffer != NULL) {
			Device->Get_Context()->OMSetRenderTargets(1, &back_buffer,
				Device->Get_Scene_Depth_View());
			Forget_Bindings();
			Set_Viewport(0, 0, Device->Get_Width(), Device->Get_Height(), true);
		}
		return;
	}

	ID3D11Resource * resource = NULL;
	target->GetResource(&resource);
	if (resource == NULL) {
		return;
	}

	unsigned width = 0;
	unsigned height = 0;
	ID3D11Texture2D * texture = NULL;
	if (SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&texture))) {
		D3D11_TEXTURE2D_DESC description;
		texture->GetDesc(&description);
		width = description.Width;
		height = description.Height;
		texture->Release();
	}
	resource->Release();

	if (width == 0 || height == 0) {
		return;
	}

	++TargetsBound;
	Trace_Target("texture", width, height);
	CurrentTarget = target;
	CurrentTargetResource = resource;
	CurrentDepth = Depth_For(width, height);
	Device->Get_Context()->OMSetRenderTargets(1, &CurrentTarget, CurrentDepth);
	Forget_Bindings();
	Set_Viewport(0, 0, width, height);
}

bool TheTestUnseen = false;		// (G335) Direct3D11_Test_Unseen

// (G336) The sorting pool's quads and triangles of many textures, blends and matrices in one draw (sortingrenderer.cpp).
//
// Whether every look its classes can have is one the pool's program has: the Classic picture's.  The others' soft edges, burning
// flames and shades read more than a class' rows hold; their pools are drawn a class at a time as before.
bool DX11BackendClass::Pool_Plain() const
{
	return Device != NULL && !SoftParticlesAllowed && !ShadowMapBound && AdditiveGain == 1.0f && (!ShadowReceiving || ShadowMapTexture == NULL)
		&& RenderStates.Get_Render_State(D3DRS_COLORVERTEX) != FALSE;
}

void DX11BackendClass::Set_Pool_Draw(bool on)
{
	if (on != PoolDraw) {
		PoolDraw = on;
		PipelineChanged = true;
		TexturesChanged = true;
		StateObjectsChanged = true;
	}
}

// Whether the pool's program is there for what is set now; asked for, it is made (Resolve), beside the picture where that is allowed.
bool DX11BackendClass::Pool_Resolves()
{
	Set_Pool_Draw(true);
	Pipeline pipeline;
	const bool resolved = Resolve(pipeline);
	Set_Pool_Draw(false);
	return resolved;
}

// What the vertex half reads of a batch and the shelves of the flush, where no other program has its own.
void DX11BackendClass::Bind_Pool(const unsigned * shelves, unsigned count, bool begun)
{
	if (Device == NULL) {
		return;
	}
	ID3D11DeviceContext * context = Device->Get_Context();
	ID3D11ShaderResourceView * const tables[2] = { begun ? Drawer.Begun_View(false) : Drawer.Pool_View(false), begun ? Drawer.Begun_View(true) : Drawer.Pool_View(true) };
	context->VSSetShaderResources(8, 2, tables);
	if (count != 0) {
		ID3D11ShaderResourceView * views[POOL_SHELVES];
		for (unsigned shelf = 0; shelf < POOL_SHELVES; ++shelf) {
			views[shelf] = shelf < count ? Drawer.Shelf_View(shelves[shelf]) : NULL;
		}
		context->PSSetShaderResources(POOL_SHELF_REGISTER, POOL_SHELVES, views);
	}
}

// (G412) A pool put together beside the picture (sortingrenderer.cpp): the whole of it, from buffers of its own.
bool DX11BackendClass::Draw_Begun_Pool(unsigned index_count, unsigned corner_bytes, const unsigned * shelves, unsigned count)
{
	Bind_Pool(shelves, count, true);
	Set_Stream_Source(Drawer.Begun_Corners(), corner_bytes, 0);
	Set_Indices(Drawer.Begun_Indices(), DXGI_FORMAT_R32_UINT);
	Set_Pool_Draw(true);
	const bool drawn = Draw_Indexed_Triangles(index_count, 0, 0);
	Set_Pool_Draw(false);
	Set_Stream_Source(NULL, 0, 0);
	Set_Indices(NULL, DXGI_FORMAT_R16_UINT);
	return drawn;
}

// The colour as the program gives it, and what is under it by the program's second output.
ID3D11BlendState * DX11BackendClass::Pool_Blend_State()
{
	const unsigned mask = RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE) & 15;
	if (PoolBlends[mask] == NULL) {
		D3D11_BLEND_DESC description;
		memset(&description, 0, sizeof(description));
		D3D11_RENDER_TARGET_BLEND_DESC & target = description.RenderTarget[0];
		target.BlendEnable = TRUE;
		target.SrcBlend = target.SrcBlendAlpha = D3D11_BLEND_ONE;
		target.DestBlend = D3D11_BLEND_SRC1_COLOR;
		target.DestBlendAlpha = D3D11_BLEND_SRC1_ALPHA;
		target.BlendOp = target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
		target.RenderTargetWriteMask = static_cast<UINT8>(mask);
		if (FAILED(Device->Get_Device()->CreateBlendState(&description, &PoolBlends[mask]))) {
			PoolBlends[mask] = NULL;
			Note_Refusal("the device refused the pool's blend state");
		}
	}
	return PoolBlends[mask];
}

void DX11BackendClass::Set_Viewport(unsigned x, unsigned y, unsigned width, unsigned height,
	bool scene)
{
	// Half a pixel to the right and down, which is the whole of the difference between where
	// Direct3D 9 draws a triangle and where Direct3D 11 draws the same one.  D3D9 tests coverage at
	// a pixel's integer coordinate and D3D10 onwards at the half-integer, so an edge that D3D9 puts
	// at screen x 32.25 covers column 32 there and column 31 here.  Every account of this is written
	// about screen space quads and texel alignment; it is the projected geometry that carries the
	// error into a whole frame, and moving the viewport is the only place that catches the generated
	// programs and the transcribed .vso shaders in one edit.
	//
	// test_pixelcentre draws that edge on both runtimes in one binary and reads back the column.
	// Take this out and it says 32 against 31.
	const float PIXEL_CENTRE_OFFSET = 0.5f;
	D3D11_VIEWPORT viewport;
	viewport.TopLeftX = static_cast<float>(x) + PIXEL_CENTRE_OFFSET;
	viewport.TopLeftY = static_cast<float>(y) + PIXEL_CENTRE_OFFSET;
	viewport.Width = static_cast<float>(width);
	viewport.Height = static_cast<float>(height);
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;
	// 2026-11-23: the render scale.  The scene's target is the back buffer's size times the
	// scale, and the rectangle the engine gave in the back buffer's pixels is the same rectangle on
	// it, the half pixel included: one back buffer pixel's worth of the bigger target is centred where
	// that pixel's own sample was, so the filter that takes the scene down (DX11PostProcessClass)
	// hands each pixel back a picture centred where it was drawn at the back buffer's size.
	if (scene && Device->Scene_Is_Scaled()) {
		const float across = Device->Scene_Scale_X();
		const float down = Device->Scene_Scale_Y();
		viewport.TopLeftX *= across;
		viewport.TopLeftY *= down;
		viewport.Width *= across;
		viewport.Height *= down;
	}
	if (TheTestUnseen) {		// (G335)
		viewport.Width = viewport.Height = 0.0f;
	}
	Device->Get_Context()->RSSetViewports(1, &viewport);

	ViewportX = x;
	ViewportY = y;
	ViewportWidth = (width == 0) ? 1 : width;
	ViewportHeight = (height == 0) ? 1 : height;
	TargetViewport[0] = viewport.TopLeftX;
	TargetViewport[1] = viewport.TopLeftY;
	TargetViewport[2] = (viewport.Width > 0.0f) ? viewport.Width : 1.0f;
	TargetViewport[3] = (viewport.Height > 0.0f) ? viewport.Height : 1.0f;
	ConstantsChanged = true;
}

void DX11BackendClass::Clear(bool colour, bool depth, const float colour_value[4])
{
	// Whatever the draws are landing in is what a clear clears; a pass that clears its own render
	// target and then draws into it would otherwise clear the picture instead.
	ID3D11RenderTargetView * target = (CurrentTarget != NULL)
		? CurrentTarget : Device->Get_Scene_View();
	ID3D11DepthStencilView * depth_view = Scene_Depth_Target();

	if (colour && target != NULL) {
		Device->Get_Context()->ClearRenderTargetView(target, colour_value);
		ID3D11Resource * cleared = CurrentTargetResource;
		if (CurrentTarget == NULL) {
			target->GetResource(&cleared);
			cleared->Release();	// the device holds the scene target for as long as it lives
		}
		Water_Scene_Changed(cleared);
	}
	if (depth && depth_view != NULL) {
		Device->Get_Context()->ClearDepthStencilView(depth_view,
			D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
		if (depth_view != Device->Get_Depth_Stencil_View() && CurrentTarget == NULL) {
			// The single-sample depth too: a screen filter binds it for its own texture after this
			// clear (Depth_For), and it still holds the last frame's resolve and stencil.
			Device->Get_Context()->ClearDepthStencilView(Device->Get_Depth_Stencil_View(),
				D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL, 1.0f, 0);
		}
		SceneDepthStale = true;
		DepthResolveStale = DepthResolveStale || CurrentTarget == NULL;
	}
}

bool DX11BackendClass::Build_Combiner_Description(CombinerDescription & description) const
{
	memset(&description, 0, sizeof(description));

	// The alpha test and the fog are pipeline state under D3D9 and shader instructions here, so
	// they are read off the render states and handed to the generator as part of the program.
	description.PixelPipeline.AlphaTestEnabled =
		RenderStates.Get_Render_State(D3DRS_ALPHATESTENABLE) != FALSE;
	description.PixelPipeline.AlphaFunction = RenderStates.Get_Render_State(D3DRS_ALPHAFUNC);
	description.PixelPipeline.FogEnabled = RenderStates.Get_Render_State(D3DRS_FOGENABLE) != FALSE;
	description.PixelPipeline.AlphaToCoverage = Alpha_To_Coverage();
	description.SpecularAdd = RenderStates.Get_Render_State(D3DRS_SPECULARENABLE) != FALSE;

	description.StageCount = 0;
	for (unsigned stage = 0; stage < MAXIMUM_COMBINER_STAGES; ++stage) {
		if (StageStates[stage][D3DTSS_COLOROP] == D3DTOP_DISABLE) {
			break;
		}

		CombinerStage & target = description.Stages[stage];
		target.ColourOperation = StageStates[stage][D3DTSS_COLOROP];
		target.ColourArgument0 = StageStates[stage][D3DTSS_COLORARG0];
		target.ColourArgument1 = StageStates[stage][D3DTSS_COLORARG1];
		target.ColourArgument2 = StageStates[stage][D3DTSS_COLORARG2];
		target.AlphaOperation = StageStates[stage][D3DTSS_ALPHAOP];
		target.AlphaArgument0 = StageStates[stage][D3DTSS_ALPHAARG0];
		target.AlphaArgument1 = StageStates[stage][D3DTSS_ALPHAARG1];
		target.AlphaArgument2 = StageStates[stage][D3DTSS_ALPHAARG2];
		target.TextureCoordinateIndex = StageStates[stage][D3DTSS_TEXCOORDINDEX];
		target.TextureBound = Textures[stage] != NULL;
		description.StageCount = stage + 1;
	}
	description.ShadowReceiving = description.StageCount > 0 && Shadow_Receiving();
	description.SmokeGlow = Smoke_Glow();
	description.SoftParticle = Soft_Particle();
	description.DrawEffect = Draw_Effect();
	description.FireLook = Fire_Look();
	description.TeamGlow = Team_Glow();
	if (PoolDraw) {		// (G336) one stage, no fog and no test (sortingrenderer.cpp), and a glow for all: nought where there is none
		description.ArrayStages = POOL_ARRAY_STAGES;
		description.SmokeGlow = true;
		return description.StageCount == 1 && description.Stages[0].TextureBound && !description.PixelPipeline.AlphaTestEnabled
			&& !description.PixelPipeline.FogEnabled && description.DrawEffect == DRAW_EFFECT_NONE;
	}
	description.ArrayStages = 0;		// (G308) the stages that read a shelf and have a texture
	for (unsigned stage = 0; stage < description.StageCount && stage < 2; ++stage) {
		if (((ArrayStages >> stage) & 1) != 0 && description.Stages[stage].TextureBound) {
			description.ArrayStages |= 1u << stage;
		}
	}
	return description.StageCount > 0;
}

/** Which draws take a shadow.  The world's, and only while the sun's map holds this frame's casters:
		a screen space quad has no place in the world to look up, a draw that is adding light to the
		frame rather than painting it would come out darker rather than shadowed, and the pass that
		fills the map must not shadow itself. */
bool DX11BackendClass::Shadow_Receiving() const
{
	if (!ShadowReceiving || ShadowMapBound || ShadowMapTexture == NULL) {
		return false;
	}
	if (Emissive) {
		return false;		// a fireball's body blended over the frame: it gives light, it takes no shade
	}
	// A transcribed terrain or road program takes one too: the ground is where a shadow is seen,
	// and those programs carry the sampling whether a frame has a map or not.  The water and the
	// trees keep their own shadows for now.
	if (PixelProgram != ENGINE_SHADER_NONE && !EngineShader_Paints_Ground(PixelProgram)) {
		return false;
	}
	if (VertexProgram != ENGINE_SHADER_NONE && PixelProgram == ENGINE_SHADER_NONE) {
		return false;
	}
	if ((VertexFormat & D3DFVF_XYZRHW) != 0) {
		return false;		// already in screen space: the interface, the filters, the darkening quad
	}
	if (Samples_Current_Target()) {
		return false;		// the heat haze: a copy of a picture that took its shadows already
	}
	if (RenderStates.Get_Render_State(D3DRS_ALPHABLENDENABLE) != FALSE) {
		const DWORD source = RenderStates.Get_Render_State(D3DRS_SRCBLEND);
		const DWORD destination = RenderStates.Get_Render_State(D3DRS_DESTBLEND);
		if (destination == D3DBLEND_ONE || source == D3DBLEND_ONE
			|| destination == D3DBLEND_DESTCOLOR || source == D3DBLEND_DESTCOLOR
			|| destination == D3DBLEND_SRCCOLOR) {
			return false;	// additive and multiplicative passes: fire, glow, the shadows themselves
		}
		if (destination == D3DBLEND_INVSRCCOLOR) {
			return false;	// the toxin field's stain: its colour is light taken away, and shaded it ran backwards
		}
	}
	return true;
}

bool DX11BackendClass::Build_Vertex_Description(VertexPipelineDescription & description) const
{
	memset(&description, 0, sizeof(description));
	description.FVF = VertexFormat;
	description.LightingEnabled = RenderStates.Get_Render_State(D3DRS_LIGHTING) != FALSE;
	description.SpecularEnabled = RenderStates.Get_Render_State(D3DRS_SPECULARENABLE) != FALSE;
	description.LocalViewer = RenderStates.Get_Render_State(D3DRS_LOCALVIEWER) != FALSE;
	description.ColourVertexEnabled = RenderStates.Get_Render_State(D3DRS_COLORVERTEX) != FALSE;
	description.DiffuseMaterialSource = RenderStates.Get_Render_State(D3DRS_DIFFUSEMATERIALSOURCE);
	description.AmbientMaterialSource = RenderStates.Get_Render_State(D3DRS_AMBIENTMATERIALSOURCE);
	description.EmissiveMaterialSource = RenderStates.Get_Render_State(D3DRS_EMISSIVEMATERIALSOURCE);
	description.SpecularMaterialSource = RenderStates.Get_Render_State(D3DRS_SPECULARMATERIALSOURCE);

	// (G431) A vertex that is on the screen already is never lit, whatever D3DRS_LIGHTING was left at by the draw before: Direct3D 9
	// leaves the transform and the lighting out for it.  The screen's filters (motion blur, cross fade, black and white) draw such quads
	// behind the scene's lit meshes; with the lighting still on, the generator had no program for them ("the vertex half would not
	// generate this description") and the picture a filter had to bring to the screen never came.
	const bool on_screen = (VertexFormat & D3DFVF_POSITION_MASK) == D3DFVF_XYZRHW;
	if (on_screen) {
		description.LightingEnabled = false;
	}

	// The lights have to be contiguous in the shader, so an enabled light after a disabled one
	// moves down.  Which register a light ends up in is the shader's business and the constants
	// are packed to match below.
	description.LightCount = 0;
	for (unsigned index = 0; index < MAXIMUM_VERTEX_LIGHTS && !on_screen; ++index) {
		if (Lights[index].Enabled) {
			description.Lights[description.LightCount].Type = Lights[index].Type;
			++description.LightCount;
		}
	}

	// With a pixel shader bound the colour operations mean nothing - the shader replaces the
	// combiners and reads whatever coordinate sets it likes - so the walk cannot stop at a
	// disabled one.  The water leaves stages one to three disabled and samples all four.
	const bool every_stage = PixelProgram != ENGINE_SHADER_NONE;

	description.StageCount = 0;
	for (unsigned stage = 0; stage < MAXIMUM_VERTEX_STAGES; ++stage) {
		if (!every_stage && StageStates[stage][D3DTSS_COLOROP] == D3DTOP_DISABLE) {
			break;
		}
		description.Stages[stage].TextureCoordinateIndex = StageStates[stage][D3DTSS_TEXCOORDINDEX];
		description.Stages[stage].TextureTransformFlags =
			StageStates[stage][D3DTSS_TEXTURETRANSFORMFLAGS];
		description.StageCount = stage + 1;
	}

	description.FogEnabled = RenderStates.Get_Render_State(D3DRS_FOGENABLE) != FALSE;
	description.FogVertexMode = RenderStates.Get_Render_State(D3DRS_FOGVERTEXMODE);
	description.SmokeGlow = Smoke_Glow();
	description.SoftParticle = Soft_Particle() != SOFT_PARTICLE_NONE;
	description.FireLook = Fire_Look() != FIRE_LOOK_NONE;
	// SoftParticlesAllowed carries the Classic setting, and the sun's caster pass writes depth alone.
	description.HemiAmbient = HemiAmbient && SoftParticlesAllowed && !ShadowMapBound
		&& description.LightingEnabled && (VertexFormat & D3DFVF_XYZRHW) == 0;
	if (PoolDraw) {
		// (G336) one program for all: each class brings its material, its lights and its matrices, and one that is not lit brings
		// what makes the lighting give its vertex' colour (sortingrenderer.cpp)
		description.PoolPlaces = true;
		description.LightingEnabled = true;
		description.SpecularEnabled = false;
		description.ColourVertexEnabled = true;
		description.DiffuseMaterialSource = description.AmbientMaterialSource = D3DMCS_MATERIAL;
		description.EmissiveMaterialSource = description.SpecularMaterialSource = D3DMCS_MATERIAL;
		memset(description.Lights, 0, sizeof(description.Lights));
		description.LightCount = MAXIMUM_VERTEX_LIGHTS;
		for (unsigned index = 0; index < MAXIMUM_VERTEX_LIGHTS; ++index) {
			description.Lights[index].Type = FF_LIGHT_EITHER;		// (G411)
		}
		memset(description.Stages, 0, sizeof(description.Stages));
		description.StageCount = 1;
		description.Stages[0].TextureCoordinateIndex = D3DTSS_TCI_PASSTHRU;
		description.Stages[0].TextureTransformFlags = D3DTTFF_COUNT2;
		description.SmokeGlow = description.SoftParticle = description.FireLook = description.HemiAmbient = false;
		return !description.FogEnabled;
	}
	description.Instanced = InstancedDraw;		// (Multi-Core 15)
	description.InstanceLook = InstancedDraw && InstancedLook;		// (G257)
	if (PulledDraw) {
		// (G308) room for every light an object can have: a task with fewer brings black ones for the rest
		description.Pulled = true;
		for (; description.LightCount < MAXIMUM_VERTEX_LIGHTS; ++description.LightCount) {
			description.Lights[description.LightCount].Type = D3DLIGHT_DIRECTIONAL;
		}
	}
	return true;
}

bool DX11BackendClass::Resolve(Pipeline & pipeline)
{
	// (G249) An instanced draw takes another vertex program than one mesh alone (Build_Vertex_Description reads InstancedDraw), so the
	// first of either kind after the other resolves anew; between two of a kind nothing has changed.
	if (InstancedDraw != ResolvedInstanced || InstancedLook != ResolvedLook || PulledDraw != ResolvedPulled || ArrayStages != ResolvedArrays) {
		ResolvedPulled = PulledDraw;			// (G308)
		ResolvedArrays = ArrayStages;
		ResolvedInstanced = InstancedDraw;
		ResolvedLook = InstancedLook;		// (G257)
		PipelineChanged = true;
	}
	// Nothing either description is built from has been set since the last draw resolved.  Alpha to
	// coverage is read off the target as well as the states, and a target change sets nothing.
	if (!PipelineChanged && LastResolveHeld
		&& Memos[LastMemo].Combiner.PixelPipeline.AlphaToCoverage == Alpha_To_Coverage()) {
		ResolveMemo & memo = Memos[LastMemo];
		pipeline = memo.Resolved;
		++memo.Use->Draws;
		return true;
	}
	PipelineChanged = false;
	LastResolveHeld = false;

	VertexPipelineDescription vertex_description;
	CombinerDescription combiner_description;
	const bool built_combiners = Build_Combiner_Description(combiner_description);
	if (!Build_Vertex_Description(vertex_description)
		|| (!built_combiners && PixelProgram == ENGINE_SHADER_NONE)) {
		// Stage zero's colour operation is disabled, so there is no texture stage to write a
		// program from.  A transcribed pixel program does not need one: it is the combiners.  There
		// is no key yet at this point.
		++RefusedNoStage;
		return false;
	}

	// Nothing below this line runs for a draw that asks for a pipeline one of the last few draws
	// did, which is nearly all of them: the renderer walks its texture categories, so a category's
	// meshes arrive in a row, and sorted particles go back and forth between a few pipelines.  See
	// ResolveMemo in the header for what building the key costs and why memcmp is safe here.
	for (unsigned probe = 0; probe < RESOLVE_MEMO_ENTRIES; ++probe) {
		const unsigned entry = (LastMemo + probe) % RESOLVE_MEMO_ENTRIES;
		ResolveMemo & memo = Memos[entry];
		if (memo.Valid
			&& memo.Format == VertexFormat
			&& memo.VertexProgram == VertexProgram
			&& memo.PixelProgram == PixelProgram
			&& memcmp(&memo.Vertex, &vertex_description, sizeof(vertex_description)) == 0
			&& memcmp(&memo.Combiner, &combiner_description, sizeof(combiner_description)) == 0) {
			pipeline = memo.Resolved;
			++memo.Use->Draws;
			LastMemo = entry;
			LastResolveHeld = true;
			return true;
		}
	}

	ResolveKey resolve_key;
	memset(&resolve_key, 0, sizeof(resolve_key));
	resolve_key.Format = VertexFormat;
	resolve_key.VertexProgram = VertexProgram;
	resolve_key.PixelProgram = PixelProgram;
	memcpy(&resolve_key.Vertex, &vertex_description, sizeof(vertex_description));
	memcpy(&resolve_key.Combiner, &combiner_description, sizeof(combiner_description));
	ResolutionMap::iterator resolved = Resolutions.find(resolve_key);
	if (resolved != Resolutions.end()) {
		if (resolved->second.Refused) {
			Refuse(resolved->second.Key, static_cast<RefusalReason>(resolved->second.Reason));
			return false;
		}
		pipeline = resolved->second.Resolved;
		++resolved->second.Use->Draws;
		Remember_Resolution(resolved->second.Use, pipeline, vertex_description, combiner_description);
		return true;
	}

	char format[32];
	snprintf(format, sizeof(format), "|%lu", VertexFormat);

	// A transcribed program is the whole half it replaces: the fixed-function description says
	// nothing about it and two draws with the same shader and different stage state are the same
	// program, so its name replaces that description in the key rather than joining it.  The alpha
	// test and the fog stay in the pixel one, because they are still written into the program.
	const std::string vertex_key = (VertexProgram != ENGINE_SHADER_NONE)
		? std::string(EngineShader_Name(VertexProgram))
		: VertexShader_Key(vertex_description);
	const std::string pixel_key = (PixelProgram != ENGINE_SHADER_NONE)
		? EngineShader_Name(PixelProgram)
			+ CombinerShader_Pipeline_Key(combiner_description.PixelPipeline)
		: CombinerShader_Key(combiner_description);
	const std::string key = vertex_key + pixel_key + format;

	std::map<std::string, Pipeline>::const_iterator existing = Pipelines.find(key);
	if (existing != Pipelines.end()) {
		pipeline = existing->second;
		PipelineUse * const use = Record_Use(key);
		const Resolution resolution = { false, 0, pipeline, use, key };
		Resolutions[resolve_key] = resolution;
		Remember_Resolution(use, pipeline, vertex_description, combiner_description);
		return true;
	}
	std::map<std::string, unsigned>::const_iterator refused = RefusedPipelines.find(key);
	if (refused != RefusedPipelines.end()) {
		// A refusal is kept once it has been seen here, not where it is first made: the paths
		// below refuse in several places and the next draw of the same state lands here anyway.
		const Pipeline none = { NULL, NULL, NULL };
		const Resolution resolution = { true, refused->second, none, NULL, key };
		Resolutions[resolve_key] = resolution;
		Refuse(key, static_cast<RefusalReason>(refused->second));
		return false;
	}
	// The same key drawn where it may not wait (into a texture, say) compiles on the spot below.
	const bool off_frame = Compiles_Off_Frame();
	if (off_frame && !PendingPipelines.empty()) {
		std::map<std::string, std::pair<unsigned long long, unsigned long long> >::iterator pending
			= PendingPipelines.find(key);
		if (pending != PendingPipelines.end()) {
			Take_Off_Frame_Programs();
			if (!Program_Settled(pending->second.first) || !Program_Settled(pending->second.second)) {
				++DrawsWaitedForProgram;
				return false;
			}
			PendingPipelines.erase(pending);
		}
	}

	const double build_started = DX11Resource_Milliseconds_Now();
	std::string vertex_hlsl;
	std::string pixel_hlsl;
	const bool wrote_vertex = (VertexProgram != ENGINE_SHADER_NONE)
		? EngineShader_Vertex_Program(VertexProgram, vertex_hlsl)
		: VertexShader_Generate(vertex_description, VERTEX_SHADER_TARGET_D3D11, vertex_hlsl);
	if (!wrote_vertex) {
		Note_Refusal("the vertex half would not generate this description");
		Refuse(key, REFUSED_NO_PROGRAM);
		return false;
	}
	const bool wrote_pixel = (PixelProgram != ENGINE_SHADER_NONE)
		? EngineShader_Pixel_Program(PixelProgram, combiner_description.PixelPipeline, pixel_hlsl)
		: CombinerShader_Generate(combiner_description, COMBINER_SHADER_TARGET_D3D11, pixel_hlsl);
	if (!wrote_pixel) {
		Note_Refusal("the pixel half would not generate this description");
		Refuse(key, REFUSED_NO_PROGRAM);
		return false;
	}

	Dump_Program(key, vertex_hlsl, pixel_hlsl);

	// One more than the vertex format can need, for an instanced program's instance number.
	D3D11_INPUT_ELEMENT_DESC elements[MAXIMUM_LAYOUT_ELEMENTS + 1];
	unsigned element_count = 0;
	unsigned stride = 0;
	if (!DX11Layout_From_FVF(VertexFormat, elements, element_count, stride)) {
		Refuse(key, REFUSED_NO_LAYOUT);
		return false;
	}
	if (vertex_description.Pulled) {
		element_count = 0;		// (G308) its program fetches the vertices itself
	}
	// (Multi-Core 15) The instance number, from the stream of them at slot 1, one an instance
	// (Draw_Indexed_Instanced binds it), which the program finds its rows of InstanceRows by.
	if (vertex_description.Instanced) {
		D3D11_INPUT_ELEMENT_DESC & instance = elements[element_count++];
		instance.SemanticName = "INSTANCEINDEX";
		instance.SemanticIndex = 0;
		instance.Format = DXGI_FORMAT_R32_UINT;
		instance.InputSlot = 1;
		instance.AlignedByteOffset = 0;
		instance.InputSlotClass = D3D11_INPUT_PER_INSTANCE_DATA;
		instance.InstanceDataStepRate = 1;
	}

	std::vector<unsigned char> vertex_code;
	std::vector<unsigned char> pixel_code;
	// The Modern water writes a dynamically indexed array, which shader model 4 refuses; every other
	// program keeps the profile and flags its cached and shipped bytecode was compiled with.
	const bool modern_water = EngineShader_Is_Modern_Water(PixelProgram);
	const char * const pixel_profile = modern_water ? "ps_5_0" : PIXEL_PROFILE;
	const unsigned pixel_flags = modern_water ? DX11_MODERN_WATER_COMPILE_FLAGS : 0;
	// A scene draw of a generated program neither cache holds waits for the worker (the header has
	// which draws do not).  A full queue compiles here, as before.
	if (off_frame) {
		const unsigned long long vertex_hash = program_hash(VERTEX_PROFILE, vertex_hlsl, 0);
		const unsigned long long pixel_hash = program_hash(pixel_profile, pixel_hlsl, pixel_flags);
		const bool vertex_missing = !Program_Settled(vertex_hash);
		const bool pixel_missing = !Program_Settled(pixel_hash);
		if ((vertex_missing || pixel_missing)
			&& (!vertex_missing || Queue_Off_Frame(vertex_hash, vertex_hlsl, "ffvertex", VERTEX_PROFILE, 0))
			&& (!pixel_missing || Queue_Off_Frame(pixel_hash, pixel_hlsl, "ffshader", pixel_profile, pixel_flags))) {
			PendingPipelines[key] = std::make_pair(vertex_hash, pixel_hash);
			++DrawsWaitedForProgram;
			return false;
		}
	}
	if (!Compile_Program(vertex_hlsl, "ffvertex", VERTEX_PROFILE, vertex_code)
		|| !Compile_Program(pixel_hlsl, "ffshader", pixel_profile, pixel_code, pixel_flags)) {
		Refuse(key, REFUSED_NO_PROGRAM);
		return false;
	}

	Pipeline built;
	built.VertexShader = NULL;
	built.PixelShader = NULL;
	built.Layout = NULL;

	ID3D11Device * device = Device->Get_Device();
	const bool created = SUCCEEDED(device->CreateVertexShader(&vertex_code[0], vertex_code.size(),
			NULL, &built.VertexShader))
		&& SUCCEEDED(device->CreatePixelShader(&pixel_code[0], pixel_code.size(), NULL,
			&built.PixelShader))
		&& SUCCEEDED(device->CreateInputLayout(elements, element_count, &vertex_code[0],
			vertex_code.size(), &built.Layout));

	if (!created) {
		if (built.Layout != NULL) {
			built.Layout->Release();
		}
		if (built.PixelShader != NULL) {
			built.PixelShader->Release();
		}
		if (built.VertexShader != NULL) {
			built.VertexShader->Release();
		}
		Note_Refusal("the device would not make the shaders or the input layout");
		Refuse(key, REFUSED_NO_OBJECT);
		return false;
	}

	Pipelines[key] = built;
	++PipelinesBuilt;
	FrameBuildMilliseconds += DX11Resource_Milliseconds_Now() - build_started;
	++FrameBuildCount;
	pipeline = built;
	PipelineUse * const use = Record_Use(key);
	const Resolution resolution = { false, 0, pipeline, use, key };
	Resolutions[resolve_key] = resolution;
	Remember_Resolution(use, pipeline, vertex_description, combiner_description);
	return true;
}

size_t DX11BackendClass::ResolveKey_Hash::operator()(const ResolveKey & key) const
{
	// FNV-1a a word at a time; the key is all four byte fields and zeroed padding.
	static_assert(sizeof(ResolveKey) % sizeof(unsigned) == 0, "the key hashes whole words");
	unsigned words[sizeof(ResolveKey) / sizeof(unsigned)];
	memcpy(words, &key, sizeof(words));
	unsigned long long hash = 14695981039346656037ULL;
	for (unsigned index = 0; index < sizeof(words) / sizeof(words[0]); ++index) {
		hash = (hash ^ words[index]) * 1099511628211ULL;
	}
	return static_cast<size_t>(hash);
}

void DX11BackendClass::Remember_Resolution(PipelineUse * use, const Pipeline & resolved,
	const VertexPipelineDescription & vertex, const CombinerDescription & combiner)
{
	ResolveMemo & memo = Memos[NextMemo];
	memo.Valid = true;
	memo.Vertex = vertex;
	memo.Combiner = combiner;
	memo.Format = VertexFormat;
	memo.VertexProgram = VertexProgram;
	memo.PixelProgram = PixelProgram;
	memo.Resolved = resolved;
	memo.Use = use;
	LastResolveHeld = true;
	LastMemo = NextMemo;
	NextMemo = (NextMemo + 1) % RESOLVE_MEMO_ENTRIES;
}

DX11BackendClass::PipelineUse * DX11BackendClass::Record_Use(const std::string & key)
{
	PipelineUse & use = PipelineUses[key];
	if (use.Draws++ != 0) {
		return &use;
	}

	use.TextureWidth = 0;
	use.TextureHeight = 0;
	if (Textures[0] == NULL) {
		return &use;
	}

	ID3D11Resource * resource = NULL;
	Textures[0]->GetResource(&resource);
	if (resource == NULL) {
		return &use;
	}

	ID3D11Texture2D * texture = NULL;
	if (SUCCEEDED(resource->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&texture))) {
		D3D11_TEXTURE2D_DESC description;
		texture->GetDesc(&description);
		use.TextureWidth = description.Width;
		use.TextureHeight = description.Height;
		texture->Release();
	}
	resource->Release();
	return &use;
}

unsigned DX11BackendClass::Pipeline_Report_Count() const
{
	return (unsigned)PipelineUses.size();
}

const char * DX11BackendClass::Pipeline_Report(unsigned index)
{
	std::map<std::string, PipelineUse>::const_iterator entry = PipelineUses.begin();
	for (unsigned step = 0; step < index && entry != PipelineUses.end(); ++step) {
		++entry;
	}
	if (entry == PipelineUses.end()) {
		return "";
	}

	char tail[96];
	snprintf(tail, sizeof(tail), " -> %llu draws, stage 0 texture %ux%u",
		entry->second.Draws, entry->second.TextureWidth, entry->second.TextureHeight);
	ReportLine = entry->first + tail;
	return ReportLine.c_str();
}

void DX11BackendClass::Upload_Constants(bool instanced)
{
	// A transcribed program reads the engine's own register bank instead of the block below, so
	// that bank goes up only on the draws that take one.
	if (VertexProgram != ENGINE_SHADER_NONE
		&& (!EngineConstantsHeld
			|| memcmp(HeldEngineConstants, EngineConstants, sizeof(EngineConstants)) != 0)
		&& Write_Constants(EngineConstantRing, EngineConstants, sizeof(EngineConstants))) {
		memcpy(HeldEngineConstants, EngineConstants, sizeof(EngineConstants));
		EngineConstantsHeld = true;
	}

	// Each block is built only when something it is built from has been set since its buffer was
	// last written.  (2026-11-25) The view and the projection count only when they differ from
	// the ones the block was last built with: a 2D draw's identities and the scene's put back after
	// it come and go between two 2D draws without either block's inputs being any different.
	bool view_projection_vertex = false;
	bool view_projection_pixel = false;
	if (ViewProjectionChanged) {
		view_projection_vertex = !VertexViewProjectionHeld
			|| memcmp(View, HeldVertexView, sizeof(View)) != 0
			|| memcmp(Projection, HeldVertexProjection, sizeof(Projection)) != 0;
		view_projection_pixel = !PixelViewProjectionHeld
			|| memcmp(View, HeldPixelView, sizeof(View)) != 0
			|| memcmp(Projection, HeldPixelProjection, sizeof(Projection)) != 0;
		ViewProjectionChanged = false;
	}
	const bool vertex_due = ConstantsChanged || VertexConstantsChanged || !VertexConstantsHeld || view_projection_vertex;
	// (G249) an instanced draw's program takes each world from the instances: this one waits for a draw that reads it
	const bool world_waits = instanced && !vertex_due && WorldChanged;
	const bool world_due = !vertex_due && WorldChanged && !instanced;
	bool pixel_due = ConstantsChanged || PixelConstantsChanged || !PixelConstantsHeld || view_projection_pixel;
	// A blend change rebuilt the pixel block on every sorted run, and nearly always to the same
	// bytes: the block reads the blend only through Pixel_Blend_Key.
	if (!pixel_due && PixelBlendChanged) {
		pixel_due = Pixel_Blend_Key() != HeldPixelBlendKey;
	}
	ConstantsChanged = false;
	VertexConstantsChanged = false;
	PixelConstantsChanged = false;
	PixelBlendChanged = false;
	WorldChanged = world_waits;
	if (vertex_due) {
		Upload_Vertex_Constants();
		memcpy(HeldVertexView, View, sizeof(HeldVertexView));
		memcpy(HeldVertexProjection, Projection, sizeof(HeldVertexProjection));
		VertexViewProjectionHeld = true;
	} else if (world_due) {
		Upload_World_Constants();
	}
	if (pixel_due) {
		Upload_Pixel_Constants();
		memcpy(HeldPixelView, View, sizeof(HeldPixelView));
		memcpy(HeldPixelProjection, Projection, sizeof(HeldPixelProjection));
		PixelViewProjectionHeld = true;
	}
}

// What the pixel block takes from the blend, and from the vertex format and the programs, which raise
// no flag of their own: the look Draw_Effect picks, the multiply test that keeps the blast lights off
// a pass multiplying what is under it, whether the program reads the scene's depth, and the alpha
// reference, which the sun's caster pass answers by the blend switch.  The same key is the same block.
unsigned DX11BackendClass::Pixel_Blend_Key() const
{
	return Draw_Effect() | (Multiplies_Below() ? 0x100u : 0u)
		| (EngineShader_Reads_Scene_Depth(PixelProgram) ? 0x200u : 0u)
		| ((RenderStates.Get_Render_State(D3DRS_ALPHAREF) & 0xffu) << 10);
}

bool DX11BackendClass::Multiplies_Below() const
{
	return RenderStates.Get_Render_State(D3DRS_ALPHABLENDENABLE) != FALSE
		&& (RenderStates.Get_Render_State(D3DRS_SRCBLEND) == D3DBLEND_ZERO
			|| RenderStates.Get_Render_State(D3DRS_DESTBLEND) == D3DBLEND_SRCCOLOR);
}

void DX11BackendClass::Upload_Vertex_Constants()
{
	VertexConstantBlock vertex_block;
	memset(&vertex_block, 0, sizeof(vertex_block));

	float world_view[16];
	multiply(World, View, world_view);
	multiply(world_view, Projection, vertex_block.WorldViewProjection);
	memcpy(vertex_block.WorldView, world_view, sizeof(world_view));
	inverse_transpose(world_view, vertex_block.NormalTransform);
	vertex_block.ViewportInverse[0] = 1.0f / static_cast<float>(ViewportWidth);
	vertex_block.ViewportInverse[1] = 1.0f / static_cast<float>(ViewportHeight);

	memcpy(vertex_block.TextureMatrix, TextureTransforms, sizeof(vertex_block.TextureMatrix));

	memcpy(vertex_block.MaterialAmbient, MaterialAmbient, sizeof(MaterialAmbient));
	memcpy(vertex_block.MaterialDiffuse, MaterialDiffuse, sizeof(MaterialDiffuse));
	memcpy(vertex_block.MaterialSpecular, MaterialSpecular, sizeof(MaterialSpecular));
	memcpy(vertex_block.MaterialEmissive, MaterialEmissive, sizeof(MaterialEmissive));
	vertex_block.MaterialPower[0] = MaterialPower;
	if (HemiAmbient) {
		// The world's up through the view, for the HemiAmbient programs.  Without the option these
		// stay nought, so the block's bytes are what they always were.
		memcpy(&vertex_block.MaterialPower[1], &View[8], sizeof(float) * 3);
	}

	const DWORD ambient = RenderStates.Get_Render_State(D3DRS_AMBIENT);
	vertex_block.GlobalAmbient[0] = static_cast<float>((ambient >> 16) & 0xff) / 255.0f;
	vertex_block.GlobalAmbient[1] = static_cast<float>((ambient >> 8) & 0xff) / 255.0f;
	vertex_block.GlobalAmbient[2] = static_cast<float>(ambient & 0xff) / 255.0f;
	vertex_block.GlobalAmbient[3] = static_cast<float>((ambient >> 24) & 0xff) / 255.0f;

	// The fog start, end and density, in the order the generated shader reads them.  D3D9 carries
	// all three as floats inside a DWORD render state.
	const DWORD fog_start = RenderStates.Get_Render_State(D3DRS_FOGSTART);
	const DWORD fog_end = RenderStates.Get_Render_State(D3DRS_FOGEND);
	const DWORD fog_density = RenderStates.Get_Render_State(D3DRS_FOGDENSITY);
	memcpy(&vertex_block.FogParameters[0], &fog_start, sizeof(float));
	memcpy(&vertex_block.FogParameters[1], &fog_end, sizeof(float));
	memcpy(&vertex_block.FogParameters[2], &fog_density, sizeof(float));

	// Packed the way the shader declares them, and only the enabled ones, in order: the shader was
	// generated from the same walk.
	unsigned slot = 0;
	for (unsigned index = 0; index < MAXIMUM_VERTEX_LIGHTS; ++index) {
		if (!Lights[index].Enabled) {
			continue;
		}
		transform_point(Lights[index].Position, View, vertex_block.LightFields[slot][0]);
		transform_direction(Lights[index].Direction, View, vertex_block.LightFields[slot][1]);
		memcpy(vertex_block.LightFields[slot][2], Lights[index].Diffuse, sizeof(float) * 4);
		memcpy(vertex_block.LightFields[slot][3], Lights[index].Specular, sizeof(float) * 4);
		memcpy(vertex_block.LightFields[slot][4], Lights[index].Attenuation, sizeof(float) * 4);
		memcpy(vertex_block.LightFields[slot][5], Lights[index].Spot, sizeof(float) * 4);
		memcpy(vertex_block.LightFields[slot][6], Lights[index].Ambient, sizeof(float) * 4);
		++slot;
	}

	// See HeldVertexConstants in the header: the buffer is only written through when the bytes
	// going into it differ from the bytes already there.
	// A failed Map leaves the buffer unknown, which also keeps the next draw off the early return.
	if (!VertexConstantsHeld
			|| memcmp(&HeldVertexConstants, &vertex_block, sizeof(vertex_block)) != 0) {
		VertexConstantsHeld = false;
		if (Write_Constants(VertexConstantRing, &vertex_block, sizeof(vertex_block))) {
			HeldVertexConstants = vertex_block;
			VertexConstantsHeld = true;
		}
	}
}

// Everything but the world came from the same inputs as the held block (only WorldChanged is up),
// so the held block with its three world products made again is what Upload_Vertex_Constants would
// build, byte for byte, without its light transforms, colour conversions and kilobyte compare.
void DX11BackendClass::Upload_World_Constants()
{
	float world[3][16];
	multiply(World, View, world[1]);
	multiply(world[1], Projection, world[0]);
	inverse_transpose(world[1], world[2]);
	// Set back to the matrices it holds, the block would be the one already in the buffer.
	if (memcmp(HeldVertexConstants.WorldViewProjection, world, sizeof(world)) == 0) {
		return;
	}
	static_assert(offsetof(VertexConstantBlock, WorldView) == sizeof(float) * 16
		&& offsetof(VertexConstantBlock, NormalTransform) == sizeof(float) * 32,
		"the three world products lead the block");
	memcpy(HeldVertexConstants.WorldViewProjection, world, sizeof(world));
	VertexConstantsHeld = Write_Constants(VertexConstantRing, &HeldVertexConstants,
		sizeof(HeldVertexConstants));
}

void DX11BackendClass::Upload_Pixel_Constants()
{
	// The held block is this one once the compare or the write below is done, or it is not held.
	HeldPixelBlendKey = Pixel_Blend_Key();
	PixelConstantBlock pixel_block;
	memset(&pixel_block, 0, sizeof(pixel_block));
	RenderStates.Get_Texture_Factor(pixel_block.TextureFactor);

	const DWORD fog_colour = RenderStates.Get_Render_State(D3DRS_FOGCOLOR);
	pixel_block.FogColour[0] = static_cast<float>((fog_colour >> 16) & 0xff) / 255.0f;
	pixel_block.FogColour[1] = static_cast<float>((fog_colour >> 8) & 0xff) / 255.0f;
	pixel_block.FogColour[2] = static_cast<float>(fog_colour & 0xff) / 255.0f;
	pixel_block.FogColour[3] = static_cast<float>((fog_colour >> 24) & 0xff) / 255.0f;

	// D3DRS_ALPHAREF is an eight bit level and it goes up as one, not as a fraction: the generated
	// clip rounds the pixel's alpha to a level first, because that is the comparison Direct3D 9 made
	// and comparing fractions instead moves every alpha tested edge by up to half a level.
	pixel_block.AlphaReference[0] =
		static_cast<float>(RenderStates.Get_Render_State(D3DRS_ALPHAREF) & 0xff);

	// A camera space draw's pixels go back to the world through the scene camera's view, not through
	// the identity it was drawn with; see Set_Scene_View in the header.
	const bool camera_space = Camera_Space_Draw();
	const float * const world_to_camera = (camera_space && SceneViewKnown) ? SceneView : View;

	// A look takes its pixel back to the world the same way, with or without a sun's map, and so
	// does a program that reads the scene's depth (the foam water).
	const unsigned effect = Draw_Effect();
	const bool reads_depth = EngineShader_Reads_Scene_Depth(PixelProgram);
	if (ShadowReceiving || effect != DRAW_EFFECT_NONE || reads_depth) {
		if (!ShadowFromClipValid
			|| memcmp(ShadowFromClipView, world_to_camera, sizeof(View)) != 0
			|| memcmp(ShadowFromClipProjection, Projection, sizeof(Projection)) != 0) {
			float scene_clip[16];
			float clip_to_world[16];
			multiply(world_to_camera, Projection, scene_clip);
			if (invert(scene_clip, clip_to_world)) {
				multiply(clip_to_world, SunViewProjection, ShadowFromClip);
				memcpy(WorldFromClip, clip_to_world, sizeof(WorldFromClip));
				memcpy(ShadowFromClipView, world_to_camera, sizeof(View));
				memcpy(ShadowFromClipProjection, Projection, sizeof(Projection));
				ShadowFromClipValid = true;
			}
		}
	}
	if (effect != DRAW_EFFECT_NONE || reads_depth) {
		// the rasteriser's pixels, which with the render scale up are the scaled target's
		pixel_block.ShadowViewport[0] = 1.0f / TargetViewport[2];
		pixel_block.ShadowViewport[1] = 1.0f / TargetViewport[3];
		memcpy(pixel_block.WorldFromClip, WorldFromClip, sizeof(pixel_block.WorldFromClip));
		memcpy(pixel_block.DrawEffectParameters, DrawEffectNumbers, sizeof(DrawEffectNumbers));
	}

	if (ShadowReceiving) {
		pixel_block.VolumeParameters[0] = SmokeMapFilled ? SmokeStrength : 0.0f;
		pixel_block.VolumeParameters[1] = SmokeMapFilled ? SMOKE_SELF_SHADOW_GAIN : 0.0f;
		pixel_block.VolumeParameters[2] = camera_space ? 1.0f : 0.0f;
		pixel_block.VolumeParameters[3] = SMOKE_SELF_SHADOW_CURVE;
		memcpy(pixel_block.ShadowFromClip, ShadowFromClip, sizeof(pixel_block.ShadowFromClip));
		pixel_block.ShadowParameters[0] = (ShadowMapSize > 0)
			? 1.0f / static_cast<float>(ShadowMapSize) : 0.0f;
		pixel_block.ShadowParameters[1] = ShadowBias;
		pixel_block.ShadowParameters[2] = ShadowStrength;
		pixel_block.ShadowParameters[3] = ShadowRadius;
		// the rasteriser's pixels, which with the render scale up are the scaled target's
		pixel_block.ShadowViewport[0] = 1.0f / TargetViewport[2];
		pixel_block.ShadowViewport[1] = 1.0f / TargetViewport[3];
		pixel_block.ShadowSoftness[0] = ShadowNarrowestRadius;
		pixel_block.ShadowSoftness[1] = ShadowTexelsPerGap;
		pixel_block.ShadowSoftness[2] = ShadowUnitsPerDepth;
		pixel_block.ShadowSoftness[3] = ShadowSkyFill;
		memcpy(pixel_block.WorldFromClip, WorldFromClip, sizeof(pixel_block.WorldFromClip));
		pixel_block.HeadlightParameters[0] = static_cast<float>(HeadlightCount);
		memcpy(&pixel_block.HeadlightParameters[1], HeadlightGain, sizeof(HeadlightGain));
		for (unsigned slot = 0; slot < HeadlightCount; ++slot) {
			memcpy(pixel_block.HeadlightPosition[slot], &Headlights[slot][0], sizeof(float) * 4);
			memcpy(pixel_block.HeadlightDirection[slot], &Headlights[slot][4], sizeof(float) * 4);
		}
		// None for a particle: the smoke takes these lights on the CPU (BLAST_LIGHT_SAMPLING).  None
		// for a pass that multiplies what is under it (ZERO, SRCCOLOR): the base pass took the light
		// already, and gained again the surface came out lit twice.
		const unsigned blasts = (camera_space || Multiplies_Below()) ? 0 : BlastLightCount;
		pixel_block.BlastLightParameters[0] = static_cast<float>(blasts);
		for (unsigned slot = 0; slot < blasts; ++slot) {
			memcpy(pixel_block.BlastLightPosition[slot], &BlastLights[slot][0], sizeof(float) * 4);
			memcpy(pixel_block.BlastLightDiffuse[slot], &BlastLights[slot][4], sizeof(float) * 4);
			memcpy(pixel_block.BlastLightAmbient[slot], &BlastLights[slot][8], sizeof(float) * 4);
		}
	}

	// The particles' projection, the one the world behind them was drawn with: the distance from a
	// depth is SoftParticleDepth.x / (depth * .y - .z) (SOFT_PARTICLE_SAMPLING).  Written only around
	// the sorted billboards, so every other draw keeps the bytes it had.
	if (SoftParticles && camera_space) {
		pixel_block.SoftParticleDepth[0] = Projection[11] * Projection[14];
		pixel_block.SoftParticleDepth[1] = Projection[11];
		pixel_block.SoftParticleDepth[2] = Projection[10];
		pixel_block.SoftParticleDepth[3] = 1.0f / SOFT_PARTICLE_FADE_UNITS;
	}

	if (!PixelConstantsHeld
			|| memcmp(&HeldPixelConstants, &pixel_block, sizeof(pixel_block)) != 0) {
		if (Rebind_Recent_Pixel_Constants(pixel_block)) {
			return;
		}
		PixelConstantsHeld = false;
		if (Write_Constants(PixelConstantRing, &pixel_block, sizeof(pixel_block))) {
			HeldPixelConstants = pixel_block;
			PixelConstantsHeld = true;
			RecentPixelConstants[NextRecentPixel] = pixel_block;
			RecentPixelOffset[NextRecentPixel] = PixelConstantRing.Current;
			RecentPixelDiscards[NextRecentPixel] = PixelConstantRing.Discards;
			NextRecentPixel = (NextRecentPixel + 1) % RECENT_PIXEL_BLOCKS;
		}
	}
}

// A block one of the last few writes left in the ring, in the buffer as it is now, bound again where
// it lies: the draws read the same bytes from an older entry.  The tail first, where a billboard
// run's block and a streak's differ, so a block that is not there costs a short compare.
bool DX11BackendClass::Rebind_Recent_Pixel_Constants(const PixelConstantBlock & block)
{
	const size_t tail = offsetof(PixelConstantBlock, SoftParticleDepth);
	const unsigned char * const wanted = reinterpret_cast<const unsigned char *>(&block);
	for (unsigned index = 0; index < RECENT_PIXEL_BLOCKS; ++index) {
		const unsigned char * const recent =
			reinterpret_cast<const unsigned char *>(&RecentPixelConstants[index]);
		if (RecentPixelDiscards[index] == PixelConstantRing.Discards
			&& memcmp(recent + tail, wanted + tail, sizeof(block) - tail) == 0
			&& memcmp(recent, wanted, tail) == 0) {
			PixelConstantRing.Current = RecentPixelOffset[index];
			HeldPixelConstants = block;
			PixelConstantsHeld = true;
			return true;
		}
	}
	return false;
}

void DX11BackendClass::Forget_Last_State_Objects()
{
	memset(&LastBlendDescription, 0, sizeof(LastBlendDescription));
	memset(&LastDepthStencilDescription, 0, sizeof(LastDepthStencilDescription));
	memset(&LastRasterizerDescription, 0, sizeof(LastRasterizerDescription));
	memset(LastSamplerDescriptions, 0, sizeof(LastSamplerDescriptions));
	LastBlendState = NULL;
	LastBlendGlow = false;
	LastBlendCoverage = false;
	LastDepthStencilState = NULL;
	LastRasterizerState = NULL;
	memset(LastSamplerStates, 0, sizeof(LastSamplerStates));
	// A released state object's address can come back as a new one, so what is bound goes too.
	Forget_Bindings();
}

bool DX11BackendClass::Alpha_To_Coverage() const
{
	const unsigned function = RenderStates.Get_Render_State(D3DRS_ALPHAFUNC);
	return Device->Scene_Is_Multisampled() && Draws_Into_Scene() && SoftParticlesAllowed
		&& RenderStates.Get_Render_State(D3DRS_ALPHATESTENABLE) != FALSE
		&& RenderStates.Get_Render_State(D3DRS_ALPHABLENDENABLE) == FALSE
		&& (function == D3DCMP_GREATER || function == D3DCMP_GREATEREQUAL);
}

ID3D11BlendState * DX11BackendClass::Blend_State(bool glow, bool coverage)
{
	D3D11_BLEND_DESC description;
	RenderStates.Build_Blend_Description(description);
	description.AlphaToCoverageEnable = coverage ? TRUE : FALSE;
	if (glow) {
		// The source term becomes the blend factor, which Bind_State_Objects passes as the gain.
		// A float target takes a factor past one unclamped; that is the whole of the boost.
		description.RenderTarget[0].SrcBlend = D3D11_BLEND_BLEND_FACTOR;
		description.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_BLEND_FACTOR;
	}
	if (LastBlendState != NULL
		&& memcmp(&LastBlendDescription, &description, sizeof(description)) == 0) {
		return LastBlendState;
	}

	BlendStateMap::const_iterator existing = BlendStates.find(description);
	if (existing != BlendStates.end()) {
		LastBlendDescription = description;
		LastBlendState = existing->second;
		return existing->second;
	}

	ID3D11BlendState * state = NULL;
	if (FAILED(Device->Get_Device()->CreateBlendState(&description, &state))) {
		// A null blend state is not a refused draw: the draw goes ahead with the default state,
		// which blends nothing, so a pass that was multiplying itself into the frame buffer paints
		// over it instead.  That is invisible in every count, hence the line.
		Note_Refusal("the device refused a blend state");
		return NULL;
	}
	BlendStates[description] = state;
	LastBlendDescription = description;
	LastBlendState = state;
	return state;
}

ID3D11DepthStencilState * DX11BackendClass::Depth_Stencil_State()
{
	D3D11_DEPTH_STENCIL_DESC description;
	RenderStates.Build_Depth_Stencil_Description(description);
	return Depth_Stencil_State_Of(description);
}

ID3D11DepthStencilState * DX11BackendClass::Depth_Stencil_State_Of(const D3D11_DEPTH_STENCIL_DESC & description)
{
	if (LastDepthStencilState != NULL
		&& memcmp(&LastDepthStencilDescription, &description, sizeof(description)) == 0) {
		return LastDepthStencilState;
	}

	DepthStencilStateMap::const_iterator existing = DepthStencilStates.find(description);
	if (existing != DepthStencilStates.end()) {
		LastDepthStencilDescription = description;
		LastDepthStencilState = existing->second;
		return existing->second;
	}

	ID3D11DepthStencilState * state = NULL;
	if (FAILED(Device->Get_Device()->CreateDepthStencilState(&description, &state))) {
		Note_Refusal("the device refused a depth stencil state");
		return NULL;
	}
	DepthStencilStates[description] = state;
	LastDepthStencilDescription = description;
	LastDepthStencilState = state;
	return state;
}

ID3D11RasterizerState * DX11BackendClass::Rasterizer_State()
{
	D3D11_RASTERIZER_DESC description;
	RenderStates.Build_Rasterizer_Description(description);
	return Rasterizer_State_Of(description);
}

ID3D11RasterizerState * DX11BackendClass::Rasterizer_State_Of(const D3D11_RASTERIZER_DESC & description)
{
	if (LastRasterizerState != NULL
		&& memcmp(&LastRasterizerDescription, &description, sizeof(description)) == 0) {
		return LastRasterizerState;
	}

	RasterizerStateMap::const_iterator existing = RasterizerStates.find(description);
	if (existing != RasterizerStates.end()) {
		LastRasterizerDescription = description;
		LastRasterizerState = existing->second;
		return existing->second;
	}

	ID3D11RasterizerState * state = NULL;
	if (FAILED(Device->Get_Device()->CreateRasterizerState(&description, &state))) {
		Note_Refusal("the device refused a rasterizer state");
		return NULL;
	}
	RasterizerStates[description] = state;
	LastRasterizerDescription = description;
	LastRasterizerState = state;
	return state;
}

ID3D11SamplerState * DX11BackendClass::Sampler_State(unsigned sampler)
{
	// Nothing set on this stage since its object was last looked up.  Forget_Last_State_Objects
	// nulls the object, which sends the next draw down the whole path.
	if (!SamplerChanged[sampler] && LastSamplerStates[sampler] != NULL) {
		return LastSamplerStates[sampler];
	}
	SamplerChanged[sampler] = false;

	D3D11_SAMPLER_DESC description;
	Samplers[sampler].Build_Sampler_Description(description);
	if (LastSamplerStates[sampler] != NULL
		&& memcmp(&LastSamplerDescriptions[sampler], &description, sizeof(description)) == 0) {
		return LastSamplerStates[sampler];
	}

	SamplerStateMap::const_iterator existing = SamplerStates.find(description);
	if (existing != SamplerStates.end()) {
		LastSamplerDescriptions[sampler] = description;
		LastSamplerStates[sampler] = existing->second;
		return existing->second;
	}

	ID3D11SamplerState * state = NULL;
	if (FAILED(Device->Get_Device()->CreateSamplerState(&description, &state))) {
		Note_Refusal("the device refused a sampler state");
		SamplerChanged[sampler] = true;
		return NULL;
	}
	SamplerStates[description] = state;
	LastSamplerDescriptions[sampler] = description;
	LastSamplerStates[sampler] = state;
	return state;
}

const DX11BackendClass::ConstantRing & DX11BackendClass::Vertex_Constants() const
{
	return (VertexProgram != ENGINE_SHADER_NONE) ? EngineConstantRing : VertexConstantRing;
}

void DX11BackendClass::Forget_Bindings()
{
	memset(&Bound, 0, sizeof(Bound));
	memset(TargetCheckedViews, 0, sizeof(TargetCheckedViews));
	memset(TargetCheckedIsTarget, 0, sizeof(TargetCheckedIsTarget));
	// Whether a draw samples its own target is part of its pipeline (Shadow_Receiving), and every
	// target change comes through here.
	PipelineChanged = true;
}

void DX11BackendClass::Bind_State_Objects()
{
	if (ScreenDepthOwed && Draws_Into_Scene() && Device->Get_Scene_View() == Device->Get_Back_Buffer_View() && Reads_Depth_Now()) {
		Bring_Screen_Depth();		// (G306)
	}
	ID3D11DeviceContext * context = Device->Get_Context();
	const bool known = Bound.Known;

	// The memos stand for what the render states would build while none of them has changed; a
	// lookup that came back null keeps the flag up, so the next draw asks again as it always did.
	ID3D11BlendState * blend = LastBlendState;
	ID3D11DepthStencilState * depth_stencil = LastDepthStencilState;
	ID3D11RasterizerState * rasterizer = LastRasterizerState;
	// Whether the glow applies hangs on the target and the vertex format as well as the render
	// states, and neither of those raises StateObjectsChanged, so it is asked every draw.
	const bool glow = Additive_Glow();
	const bool coverage = Alpha_To_Coverage();
	if (StateObjectsChanged || glow != LastBlendGlow || coverage != LastBlendCoverage || blend == NULL
			|| depth_stencil == NULL || rasterizer == NULL) {
		blend = Blend_State(glow, coverage);
		LastBlendGlow = glow;
		LastBlendCoverage = coverage;
		depth_stencil = Depth_Stencil_State();
		rasterizer = Rasterizer_State();
		StateObjectsChanged = blend == NULL || depth_stencil == NULL || rasterizer == NULL;
	}

	if (PoolDraw) {		// (G336) the program has the two factors
		blend = Pool_Blend_State();
	}
	if (!known || blend != Bound.Blend) {
		const float gain[4] = { AdditiveGain, AdditiveGain, AdditiveGain, 1.0f };
		context->OMSetBlendState(blend, glow ? gain : NULL, 0xffffffff);
		Bound.Blend = blend;
	}
	const UINT stencil_reference = RenderStates.Get_Stencil_Reference();
	if (!known || depth_stencil != Bound.DepthStencil || stencil_reference != Bound.StencilReference) {
		context->OMSetDepthStencilState(depth_stencil, stencil_reference);
		Bound.DepthStencil = depth_stencil;
		Bound.StencilReference = stencil_reference;
	}
	if (!known || rasterizer != Bound.Rasterizer) {
		context->RSSetState(rasterizer);
		Bound.Rasterizer = rasterizer;
	}

	// The stages are what the last draw bound unless a texture or a sampler state was set since, or
	// that draw read a copy of the target, which has to be taken again for this one.
	bool stages_changed = !known || TexturesChanged;
	for (unsigned sampler = 0; sampler < DX11_BACKEND_TEXTURE_STAGES && !stages_changed; ++sampler) {
		stages_changed = SamplerChanged[sampler];
	}
	if (stages_changed) {
		TexturesChanged = false;
		ID3D11SamplerState * samplers[DX11_BACKEND_TEXTURE_STAGES];
		ID3D11ShaderResourceView * textures[DX11_BACKEND_TEXTURE_STAGES];
		for (unsigned sampler = 0; sampler < DX11_BACKEND_TEXTURE_STAGES; ++sampler) {
			samplers[sampler] = Sampler_State(sampler);
			textures[sampler] = ((ArrayStages >> sampler) & 1) != 0 ? ShelfViews[sampler]		// (G308)
				: Readable_Texture(sampler, Textures[sampler]);
			if (textures[sampler] != Textures[sampler]) {
				TexturesChanged = true;
			}
		}
		if (!known || memcmp(samplers, Bound.Samplers, sizeof(samplers)) != 0) {
			context->PSSetSamplers(0, DX11_BACKEND_TEXTURE_STAGES, samplers);
			memcpy(Bound.Samplers, samplers, sizeof(samplers));
		}
		if (!known || memcmp(textures, Bound.Textures, sizeof(textures)) != 0) {
			context->PSSetShaderResources(0, DX11_BACKEND_TEXTURE_STAGES, textures);
			memcpy(Bound.Textures, textures, sizeof(textures));
		}
	}

	// The sun's map at t5 with a sampler of its own at s5, clamped so a pixel past the edge of the
	// box reads the edge rather than wrapping the far side of the map over it.
	if (ShadowReceiving && ShadowMapTexture != NULL) {
		if (ShadowMapSampler == NULL) {
			D3D11_SAMPLER_DESC description;
			memset(&description, 0, sizeof(description));
			description.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
			description.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
			description.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
			description.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
			description.ComparisonFunc = D3D11_COMPARISON_NEVER;
			description.MaxLOD = D3D11_FLOAT32_MAX;
			Device->Get_Device()->CreateSamplerState(&description, &ShadowMapSampler);
		}
		// The smoke's map beside it at t6 and s6, or nothing on a frame without smoke, which the
		// program never reads: its strength is zero then.
		// Both were bound again on every receiving draw, which is most of the frame.
		ID3D11ShaderResourceView * const maps[2] = { ShadowMapTexture, Smoke_Map() };
		if (!known || maps[0] != Bound.Maps[0] || maps[1] != Bound.Maps[1]) {
			context->PSSetShaderResources(DX11_BACKEND_TEXTURE_STAGES + 1, 2, maps);
			Bound.Maps[0] = maps[0];
			Bound.Maps[1] = maps[1];
		}
		if (ShadowMapSampler != NULL) {
			ID3D11SamplerState * const samplers_of_maps[2] = { ShadowMapSampler, SmokeMapSampler };
			if (!known || samplers_of_maps[0] != Bound.MapSamplers[0]
					|| samplers_of_maps[1] != Bound.MapSamplers[1]) {
				context->PSSetSamplers(DX11_BACKEND_TEXTURE_STAGES + 1,
					(SmokeMapSampler != NULL) ? 2 : 1, samplers_of_maps);
				Bound.MapSamplers[0] = samplers_of_maps[0];
				Bound.MapSamplers[1] = samplers_of_maps[1];
			}
		}
	}

	// The scene's depth at t7 for a soft particle, read with Load, so it wants no sampler.  The copy
	// was taken at the top of the sorted flush (Take_Scene_Depth) and is refreshed in place.
	if (SoftParticles && Soft_Particle() != SOFT_PARTICLE_NONE) {
		ID3D11ShaderResourceView * const depth = Scene_Depth_To_Read();
		if (!known || depth != Bound.SceneDepth) {
			context->PSSetShaderResources(DX11_BACKEND_TEXTURE_STAGES + 3, 1, &depth);
			Bound.SceneDepth = depth;
		}
	}
	// The foam water reads the same copy, which W3DWater takes before it draws.  Into another
	// target's depth it reads none, and a null view reads zero, which the program takes as deep.
	if (EngineShader_Reads_Scene_Depth(PixelProgram)) {
		ID3D11ShaderResourceView * const depth =
			(CurrentTarget == NULL || CurrentDepth == Device->Get_Depth_Stencil_View())
			? Scene_Depth_To_Read() : NULL;
		if (!known || depth != Bound.SceneDepth) {
			context->PSSetShaderResources(DX11_BACKEND_TEXTURE_STAGES + 3, 1, &depth);
			Bound.SceneDepth = depth;
		}
	}

	// The scene's colour at t8 for the cloak, read with Load.  Set_Draw_Effect took the copy.
	if (Draw_Effect() == DRAW_EFFECT_CLOAK) {
		ID3D11ShaderResourceView * const colour = SceneColourCopyView;
		if (!known || colour != Bound.SceneColour) {
			context->PSSetShaderResources(DX11_BACKEND_TEXTURE_STAGES + 4, 1, &colour);
			Bound.SceneColour = colour;
		}
	}
}

void DX11BackendClass::Bind_Pipeline(const Pipeline & pipeline, ID3D11Buffer * vertices, UINT stride,
	UINT offset, ID3D11Buffer * indices, DXGI_FORMAT index_format, D3D11_PRIMITIVE_TOPOLOGY topology)
{
	ID3D11DeviceContext * context = Device->Get_Context();
	const bool known = Bound.Known;

	if (!known || pipeline.Layout != Bound.Layout) {
		context->IASetInputLayout(pipeline.Layout);
		Bound.Layout = pipeline.Layout;
	}
	if (!known || vertices != Bound.VertexBuffer || stride != Bound.VertexStride
			|| offset != Bound.VertexOffset) {
		context->IASetVertexBuffers(0, 1, &vertices, &stride, &offset);
		Bound.VertexBuffer = vertices;
		Bound.VertexStride = stride;
		Bound.VertexOffset = offset;
	}
	// A draw with no index buffer leaves the last one bound, as it always did.
	if (indices != NULL && (!known || indices != Bound.IndexBuffer || index_format != Bound.IndexFormat)) {
		context->IASetIndexBuffer(indices, index_format, 0);
		Bound.IndexBuffer = indices;
		Bound.IndexFormat = index_format;
	}
	if (!known || topology != Bound.Topology) {
		context->IASetPrimitiveTopology(topology);
		Bound.Topology = topology;
	}
	if (!known || pipeline.VertexShader != Bound.VertexShader) {
		context->VSSetShader(pipeline.VertexShader, NULL, 0);
		Bound.VertexShader = pipeline.VertexShader;
	}
	// Each block at the entry its last write went to, which a draw that wrote nothing still reads.
	// The window is the entry: a program declares at most the block, which the entry holds.
	const ConstantRing & vertex_constants = Vertex_Constants();
	if (!known || vertex_constants.Buffer != Bound.VertexConstants
			|| vertex_constants.Current != Bound.VertexConstantsOffset) {
		if (OffsetContext != NULL) {
			const UINT first = vertex_constants.Current / CONSTANT_BYTES;
			const UINT count = vertex_constants.EntryBytes / CONSTANT_BYTES;
			OffsetContext->VSSetConstantBuffers1(0, 1, &vertex_constants.Buffer, &first, &count);
		} else {
			context->VSSetConstantBuffers(0, 1, &vertex_constants.Buffer);
		}
		Bound.VertexConstants = vertex_constants.Buffer;
		Bound.VertexConstantsOffset = vertex_constants.Current;
	}
	if (!known || pipeline.PixelShader != Bound.PixelShader) {
		context->PSSetShader(pipeline.PixelShader, NULL, 0);
		Bound.PixelShader = pipeline.PixelShader;
	}
	if (!known || PixelConstantRing.Buffer != Bound.PixelConstants
			|| PixelConstantRing.Current != Bound.PixelConstantsOffset) {
		if (OffsetContext != NULL) {
			const UINT first = PixelConstantRing.Current / CONSTANT_BYTES;
			const UINT count = PixelConstantRing.EntryBytes / CONSTANT_BYTES;
			OffsetContext->PSSetConstantBuffers1(0, 1, &PixelConstantRing.Buffer, &first, &count);
		} else {
			context->PSSetConstantBuffers(0, 1, &PixelConstantRing.Buffer);
		}
		Bound.PixelConstants = PixelConstantRing.Buffer;
		Bound.PixelConstantsOffset = PixelConstantRing.Current;
	}
	Bound.Known = true;
}

/* (G337) The heat over a flame or an engine bends the picture behind it: its smudges read the scene they are drawn into, and for that the
	 whole of it was copied, every sample of a multisampled one made one: near a millisecond of the card's on a wide screen, in every picture
	 with a smudge somewhere, and late in a match of sixty-four bases that is every picture.  They cover a hundredth of it.

	 So only the squares of the scene that a smudge reads are taken into the copy, by a program that makes a pixel's samples one as the
	 card does; the rest of the copy is left as it is, which nobody reads. */
static const unsigned UNDER_SQUARE = 32;
static const char SCENE_UNDER_VERTEX_PROGRAM[] =
	"cbuffer Under : register(b0)\n"
	"{\n"
	"    float4 Square;\n"		/* a square's share of the target, across and down */
	"};\n"
	"Buffer<uint> Stretches : register(t0);\n"
	"float4 main(uint corner : SV_VertexID, uint which : SV_InstanceID) : SV_Position\n"
	"{\n"
	"    uint stretch = Stretches[which];\n"
	"    float2 at = float2((corner & 1) ? (stretch >> 10) & 1023 : stretch & 1023, (stretch >> 20) + (corner >> 1)) * Square.xy;\n"
	"    return float4(at.x * 2.0 - 1.0, 1.0 - at.y * 2.0, 0.0, 1.0);\n"
	"}\n";

void DX11BackendClass::Release_Scene_Under()
{
	IUnknown ** const held[] = {
		(IUnknown **)&TargetCopyTarget, (IUnknown **)&SceneUnderVertexShader, (IUnknown **)&SceneUnderPixelShader, (IUnknown **)&SceneUnderConstants,
		(IUnknown **)&SceneUnderStretches, (IUnknown **)&SceneUnderStretchesRead, (IUnknown **)&SceneUnderRasterizer, (IUnknown **)&SceneUnderDepth,
	};
	for (unsigned index = 0; index < sizeof(held) / sizeof(held[0]); ++index) {
		if (*held[index] != NULL) {
			(*held[index])->Release();
			*held[index] = NULL;
		}
	}
	SceneUnderTaken = SceneUnderRefused = false;
	SceneUnderSamples = SceneUnderCapacity = 0;
}

// spans: four shares of the scene for each, its left, top, right and bottom.  False: nothing is taken, and a draw that reads the scene
// copies the whole of it as it did.
bool DX11BackendClass::Take_Scene_Under(const float * spans, unsigned count)
{
	SceneUnderTaken = false;
	if (Device == NULL || count == 0 || SceneStandIn == NULL || !Draws_Into_Scene() || SceneUnderRefused
			|| (TheDrawingAsBefore2 & DRAWING2_AS_BEFORE_UNDER) != 0 || Device->Get_Scene_View() == NULL) {
		return false;
	}
	ID3D11Resource * resource = NULL;
	Device->Get_Scene_View()->GetResource(&resource);
	if (resource == NULL) {
		return false;
	}
	resource->Release();		// the device holds the scene target for as long as it lives
	D3D11_TEXTURE2D_DESC scene;
	static_cast<ID3D11Texture2D *>(resource)->GetDesc(&scene);
	const unsigned columns = (scene.Width + UNDER_SQUARE - 1) / UNDER_SQUARE;
	const unsigned rows = (scene.Height + UNDER_SQUARE - 1) / UNDER_SQUARE;
	if (columns >= 1024 || rows >= 2048 || (scene.BindFlags & D3D11_BIND_SHADER_RESOURCE) == 0) {
		return false;
	}

	// which squares: a smudge reads its span, and between two texels of the edge the one outside
	SceneUnderMarks.assign(columns * rows, 0);
	const float outside = 3.0f;
	for (unsigned span = 0; span < count; ++span, spans += 4) {
		const float left = spans[0] * (float)scene.Width - outside;
		const float top = spans[1] * (float)scene.Height - outside;
		const float right = spans[2] * (float)scene.Width + outside;
		const float bottom = spans[3] * (float)scene.Height + outside;
		// (outside of the view the edge's own texels are read)
		const float last_x = (float)(scene.Width - 1), last_y = (float)(scene.Height - 1);
		const unsigned x0 = (unsigned)(left > 0.0f ? (left < last_x ? left : last_x) : 0.0f) / UNDER_SQUARE;
		const unsigned y0 = (unsigned)(top > 0.0f ? (top < last_y ? top : last_y) : 0.0f) / UNDER_SQUARE;
		const unsigned x1 = (unsigned)(right > 0.0f ? (right < last_x ? right : last_x) : 0.0f) / UNDER_SQUARE;
		const unsigned y1 = (unsigned)(bottom > 0.0f ? (bottom < last_y ? bottom : last_y) : 0.0f) / UNDER_SQUARE;
		for (unsigned y = y0; y <= y1; ++y) {
			memset(&SceneUnderMarks[y * columns + x0], 1, x1 - x0 + 1);
		}
	}
	SceneUnderRuns.clear();
	unsigned taken = 0;
	for (unsigned row = 0; row < rows; ++row) {
		const unsigned char * const marks = &SceneUnderMarks[row * columns];
		for (unsigned column = 0; column < columns; ++column) {
			if (marks[column] == 0) {
				continue;
			}
			const unsigned first = column;
			while (column < columns && marks[column] != 0) {
				++column;
			}
			SceneUnderRuns.push_back(first | (column << 10) | (row << 20));
			taken += column - first;
		}
	}
	if (taken * 2 > columns * rows) {
		return false;		// the card's own way is the quicker one then
	}

	ID3D11Device * device = Device->Get_Device();
	ID3D11DeviceContext * context = Device->Get_Context();
	if (!Make_Target_Copy(resource)) {
		return false;
	}
	bool ready = TargetCopyTarget != NULL || SUCCEEDED(device->CreateRenderTargetView(TargetCopy, NULL, &TargetCopyTarget));
	if (ready && SceneUnderVertexShader == NULL) {
		D3D11_RASTERIZER_DESC rasterizer;
		memset(&rasterizer, 0, sizeof(rasterizer));
		rasterizer.FillMode = D3D11_FILL_SOLID;
		rasterizer.CullMode = D3D11_CULL_NONE;
		rasterizer.DepthClipEnable = TRUE;
		D3D11_DEPTH_STENCIL_DESC depth;
		memset(&depth, 0, sizeof(depth));
		D3D11_BUFFER_DESC block;
		memset(&block, 0, sizeof(block));
		block.ByteWidth = 4 * sizeof(float);
		block.Usage = D3D11_USAGE_DEFAULT;
		block.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		std::vector<unsigned char> code;
		ready = Compile_Program(SCENE_UNDER_VERTEX_PROGRAM, "sceneunder", VERTEX_PROFILE, code)
			&& SUCCEEDED(device->CreateVertexShader(&code[0], code.size(), NULL, &SceneUnderVertexShader))
			&& SUCCEEDED(device->CreateRasterizerState(&rasterizer, &SceneUnderRasterizer))
			&& SUCCEEDED(device->CreateDepthStencilState(&depth, &SceneUnderDepth))
			&& SUCCEEDED(device->CreateBuffer(&block, NULL, &SceneUnderConstants));
	}
	if (ready && (SceneUnderPixelShader == NULL || SceneUnderSamples != scene.SampleDesc.Count)) {
		if (SceneUnderPixelShader != NULL) {
			SceneUnderPixelShader->Release();
			SceneUnderPixelShader = NULL;
		}
		SceneUnderSamples = scene.SampleDesc.Count;
		char text[512];
		if (SceneUnderSamples > 1) {
			snprintf(text, sizeof(text),
				"Texture2DMS<float4, %u> Scene : register(t0);\n"
				"float4 main(float4 position : SV_Position) : SV_Target\n"
				"{\n"
				"    float4 sum = 0.0;\n"
				"    [unroll] for (int index = 0; index < %u; ++index) {\n"
				"        sum += Scene.Load(int2(position.xy), index);\n"
				"    }\n"
				"    return sum / %u.0;\n"
				"}\n", SceneUnderSamples, SceneUnderSamples, SceneUnderSamples);
		} else {
			snprintf(text, sizeof(text),
				"Texture2D<float4> Scene : register(t0);\n"
				"float4 main(float4 position : SV_Position) : SV_Target\n"
				"{\n"
				"    return Scene.Load(int3(position.xy, 0));\n"
				"}\n");
		}
		std::vector<unsigned char> code;
		ready = Compile_Program(text, "sceneunder", "ps_5_0", code)
			&& SUCCEEDED(device->CreatePixelShader(&code[0], code.size(), NULL, &SceneUnderPixelShader));
	}
	const unsigned stretches = (unsigned)SceneUnderRuns.size();
	if (ready && SceneUnderCapacity < stretches) {
		if (SceneUnderStretchesRead != NULL) {
			SceneUnderStretchesRead->Release();
			SceneUnderStretchesRead = NULL;
		}
		if (SceneUnderStretches != NULL) {
			SceneUnderStretches->Release();
			SceneUnderStretches = NULL;
		}
		const unsigned capacity = stretches * 2 > 1024 ? stretches * 2 : 1024;
		D3D11_BUFFER_DESC buffer;
		memset(&buffer, 0, sizeof(buffer));
		buffer.ByteWidth = capacity * sizeof(unsigned);
		buffer.Usage = D3D11_USAGE_DYNAMIC;
		buffer.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		D3D11_SHADER_RESOURCE_VIEW_DESC reading;
		memset(&reading, 0, sizeof(reading));
		reading.Format = DXGI_FORMAT_R32_UINT;
		reading.ViewDimension = D3D11_SRV_DIMENSION_BUFFER;
		reading.Buffer.NumElements = capacity;
		ready = SUCCEEDED(device->CreateBuffer(&buffer, NULL, &SceneUnderStretches))
			&& SUCCEEDED(device->CreateShaderResourceView(SceneUnderStretches, &reading, &SceneUnderStretchesRead));
		SceneUnderCapacity = ready ? capacity : 0;
	}
	ID3D11ShaderResourceView * source = NULL;		// made for this once: kept, it would hold on to a scene of another size
	ready = ready && SUCCEEDED(device->CreateShaderResourceView(resource, NULL, &source));
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (ready && SUCCEEDED(context->Map(SceneUnderStretches, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		memcpy(mapped.pData, &SceneUnderRuns[0], stretches * sizeof(unsigned));
		context->Unmap(SceneUnderStretches, 0);
	} else {
		ready = false;
	}
	if (!ready) {
		if (source != NULL) {
			source->Release();
		}
		Note_Refusal("the device would not make the pass that takes what the heat's smudges bend of the scene");
		SceneUnderRefused = true;
		return false;
	}

	const float square[4] = { (float)UNDER_SQUARE / (float)scene.Width, (float)UNDER_SQUARE / (float)scene.Height, 0.0f, 0.0f };
	context->UpdateSubresource(SceneUnderConstants, 0, NULL, square, 0, 0);
	D3D11_VIEWPORT saved;
	UINT saved_count = 1;
	context->RSGetViewports(&saved_count, &saved);
	D3D11_VIEWPORT viewport;
	viewport.TopLeftX = 0.0f;
	viewport.TopLeftY = 0.0f;
	viewport.Width = static_cast<float>(scene.Width);
	viewport.Height = static_cast<float>(scene.Height);
	viewport.MinDepth = 0.0f;
	viewport.MaxDepth = 1.0f;
	context->OMSetRenderTargets(1, &TargetCopyTarget, NULL);
	context->RSSetViewports(1, &viewport);
	context->RSSetState(SceneUnderRasterizer);
	context->OMSetDepthStencilState(SceneUnderDepth, 0);
	context->OMSetBlendState(NULL, NULL, 0xffffffff);
	context->IASetInputLayout(NULL);
	context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
	context->VSSetShader(SceneUnderVertexShader, NULL, 0);
	context->VSSetConstantBuffers(0, 1, &SceneUnderConstants);
	context->VSSetShaderResources(0, 1, &SceneUnderStretchesRead);
	context->PSSetShader(SceneUnderPixelShader, NULL, 0);
	context->PSSetShaderResources(0, 1, &source);
	context->DrawInstanced(4, stretches, 0, 0);
	ID3D11ShaderResourceView * const no_view = NULL;
	context->VSSetShaderResources(0, 1, &no_view);
	context->PSSetShaderResources(0, 1, &no_view);
	source->Release();
	ID3D11RenderTargetView * target = Device->Get_Scene_View();
	context->OMSetRenderTargets(1, &target, Device->Get_Scene_Depth_View());
	if (saved_count == 1) {
		context->RSSetViewports(1, &saved);
	}
	Let_Go_Of_Pulled_Views();
	Forget_Bindings();
	++DrawsMade;
	SceneUnderShare += (double)taken / (double)(columns * rows);
	++SceneUnderTimes;
	SceneUnderTaken = true;
	return true;
}

ID3D11ShaderResourceView * DX11BackendClass::Readable_Texture(unsigned stage,
	ID3D11ShaderResourceView * texture)
{
	if (!Views_Current_Target(stage, texture)) {
		return texture;
	}
	if (SceneUnderTaken && texture == SceneStandIn && CurrentTarget == NULL && TargetCopyView != NULL) {
		return TargetCopyView;		// (G337)
	}
	ID3D11Resource * resource = CurrentTargetResource;
	if (texture == SceneStandIn) {
		Device->Get_Scene_View()->GetResource(&resource);
		resource->Release();	// the device holds the scene target for as long as it lives
	}

	if (!Make_Target_Copy(resource)) {
		return texture;
	}
	DX11Resource_Copy_Readable(Device->Get_Context(), TargetCopy, resource);
	return TargetCopyView;
}

bool DX11BackendClass::Make_Target_Copy(ID3D11Resource * resource)
{
	// Set_Render_Target keeps only a target that is a two dimensional texture.
	D3D11_TEXTURE2D_DESC description;
	static_cast<ID3D11Texture2D *>(resource)->GetDesc(&description);
	if (TargetCopy != NULL) {
		D3D11_TEXTURE2D_DESC held;
		TargetCopy->GetDesc(&held);
		if (held.Width != description.Width || held.Height != description.Height
				|| held.Format != description.Format) {
			TargetCopyView->Release();
			TargetCopy->Release();
			TargetCopyView = NULL;
			TargetCopy = NULL;
			if (TargetCopyTarget != NULL) {
				TargetCopyTarget->Release();
				TargetCopyTarget = NULL;
			}
		}
	}

	if (TargetCopy == NULL) {
		description.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;		// (G337) its squares are drawn into it
		description.MiscFlags = 0;
		// The multisampled scene is resolved into it.
		description.SampleDesc.Count = 1;
		description.SampleDesc.Quality = 0;
		if (FAILED(Device->Get_Device()->CreateTexture2D(&description, NULL, &TargetCopy))) {
			Note_Refusal("the device refused a copy of the render target a draw samples");
			TargetCopy = NULL;
			return false;
		}
		if (FAILED(Device->Get_Device()->CreateShaderResourceView(TargetCopy, NULL, &TargetCopyView))) {
			Note_Refusal("the device refused a view of the render target's copy");
			TargetCopy->Release();
			TargetCopy = NULL;
			return false;
		}
	}
	return true;
}

// (Multi-Core 19) The sorted runs drawn from their class's first run: see Arm_Run_Capture.
void DX11BackendClass::Arm_Run_Capture(void * packet, unsigned run_first_index)
{
	static_assert(sizeof(RunPacket) <= RUN_PACKET_BYTES, "a run packet outgrew its storage");
	RunCapture = static_cast<RunPacket *>(packet);
	RunCapture->Valid = false;
	RunCaptureFirstIndex = run_first_index;
	RunCaptureFilled = false;
	RunCaptureDry = false;
}

// (Multi-Core 23) The same, for a draw that only resolves, writes its constants and binds: the indexed
// draw fills the packet as it would have after drawing, and draws nothing.  The deferred lists draw
// the run later, in its place among the others (Draw_Packet_Runs_Deferred).
void DX11BackendClass::Arm_Run_Capture_Dry(void * packet, unsigned run_first_index)
{
	Arm_Run_Capture(packet, run_first_index);
	RunCaptureDry = true;
}

bool DX11BackendClass::Disarm_Run_Capture()
{
	RunCapture = NULL;
	RunCaptureDry = false;
	const bool filled = RunCaptureFilled;
	RunCaptureFilled = false;
	return filled;
}

const DX11BackendClass::ConstantRing * DX11BackendClass::Ring_Of(ID3D11Buffer * buffer) const
{
	if (buffer == NULL) {
		return NULL;
	}
	if (buffer == VertexConstantRing.Buffer) {
		return &VertexConstantRing;
	}
	if (buffer == EngineConstantRing.Buffer) {
		return &EngineConstantRing;
	}
	if (buffer == PixelConstantRing.Buffer) {
		return &PixelConstantRing;
	}
	return NULL;
}

// Right after the armed draw, with everything it bound still in Bound.  A draw that sampled a copy of
// its own target (TexturesChanged: the copy is taken again for the next one) or carries a draw effect
// takes something from the picture under it, so it is drawn the old way every time.
void DX11BackendClass::Fill_Run_Capture(unsigned start_index, unsigned base_vertex)
{
	RunPacket & packet = *RunCapture;
	packet.Valid = false;
	if (!Bound.Known || TexturesChanged || Draw_Effect() != 0) {
		return;
	}
	const ConstantRing * vertex_ring = Ring_Of(Bound.VertexConstants);
	const ConstantRing * pixel_ring = Ring_Of(Bound.PixelConstants);
	if (vertex_ring == NULL || pixel_ring == NULL || pixel_ring != &PixelConstantRing) {
		return;
	}
	packet.Glow = LastBlendGlow;
	packet.UsesMaps = ShadowReceiving && ShadowMapTexture != NULL;
	packet.UsesSceneDepth = (SoftParticles && Soft_Particle() != SOFT_PARTICLE_NONE)
		|| EngineShader_Reads_Scene_Depth(PixelProgram);
	packet.WritesDepth = RenderStates.Get_Render_State(D3DRS_ZWRITEENABLE) != FALSE;
	packet.ReadsDepth = Reads_Depth_Now();		// (G306)
	packet.ColourMask = RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE);
	packet.Target = CurrentTarget;
	packet.Depth = CurrentDepth;
	packet.VertexConstantsDiscards = vertex_ring->Discards;
	packet.PixelConstantsDiscards = pixel_ring->Discards;
	packet.VertexConstantsCount = vertex_ring->EntryBytes / CONSTANT_BYTES;
	packet.PixelConstantsCount = pixel_ring->EntryBytes / CONSTANT_BYTES;
	packet.IndexOffset = (int)start_index - (int)RunCaptureFirstIndex;
	packet.BaseVertex = base_vertex;
	packet.ViewTurn = ViewTurn;
	memcpy(&packet.Bindings, &Bound, sizeof(Bound));
	packet.Valid = true;
	RunCaptureFilled = true;
}

// (Multi-Core 23) The binding calls Bind_State_Objects and Bind_Pipeline make, in their order and on
// their tests, with the values the class's first run computed for them: on the immediate context for
// Draw_Run_Packet, and on a deferred one for Draw_Packet_Runs_Deferred, each against its own bindings.
void DX11BackendClass::Bind_Run_Packet(ID3D11DeviceContext * context, ID3D11DeviceContext1 * offset_context,
	ContextBindings & bound, const RunPacket & packet, float additive_gain)
{
	const ContextBindings & want = packet.Bindings;
	const bool known = bound.Known;

	if (!known || want.Blend != bound.Blend) {
		const float gain[4] = { additive_gain, additive_gain, additive_gain, 1.0f };
		context->OMSetBlendState(want.Blend, packet.Glow ? gain : NULL, 0xffffffff);
		bound.Blend = want.Blend;
	}
	if (!known || want.DepthStencil != bound.DepthStencil || want.StencilReference != bound.StencilReference) {
		context->OMSetDepthStencilState(want.DepthStencil, want.StencilReference);
		bound.DepthStencil = want.DepthStencil;
		bound.StencilReference = want.StencilReference;
	}
	if (!known || want.Rasterizer != bound.Rasterizer) {
		context->RSSetState(want.Rasterizer);
		bound.Rasterizer = want.Rasterizer;
	}
	if (!known || memcmp(want.Samplers, bound.Samplers, sizeof(want.Samplers)) != 0) {
		ID3D11SamplerState * samplers[DX11_BACKEND_TEXTURE_STAGES];
		memcpy(samplers, want.Samplers, sizeof(samplers));
		context->PSSetSamplers(0, DX11_BACKEND_TEXTURE_STAGES, samplers);
		memcpy(bound.Samplers, want.Samplers, sizeof(want.Samplers));
	}
	if (!known || memcmp(want.Textures, bound.Textures, sizeof(want.Textures)) != 0) {
		ID3D11ShaderResourceView * textures[DX11_BACKEND_TEXTURE_STAGES];
		memcpy(textures, want.Textures, sizeof(textures));
		context->PSSetShaderResources(0, DX11_BACKEND_TEXTURE_STAGES, textures);
		memcpy(bound.Textures, want.Textures, sizeof(want.Textures));
	}
	if (packet.UsesMaps) {
		if (!known || want.Maps[0] != bound.Maps[0] || want.Maps[1] != bound.Maps[1]) {
			ID3D11ShaderResourceView * const maps[2] = { want.Maps[0], want.Maps[1] };
			context->PSSetShaderResources(DX11_BACKEND_TEXTURE_STAGES + 1, 2, maps);
			bound.Maps[0] = want.Maps[0];
			bound.Maps[1] = want.Maps[1];
		}
		if (want.MapSamplers[0] != NULL && (!known || want.MapSamplers[0] != bound.MapSamplers[0]
				|| want.MapSamplers[1] != bound.MapSamplers[1])) {
			ID3D11SamplerState * const samplers_of_maps[2] = { want.MapSamplers[0], want.MapSamplers[1] };
			context->PSSetSamplers(DX11_BACKEND_TEXTURE_STAGES + 1,
				(want.MapSamplers[1] != NULL) ? 2 : 1, samplers_of_maps);
			bound.MapSamplers[0] = want.MapSamplers[0];
			bound.MapSamplers[1] = want.MapSamplers[1];
		}
	}
	if (packet.UsesSceneDepth && (!known || want.SceneDepth != bound.SceneDepth)) {
		ID3D11ShaderResourceView * const depth = want.SceneDepth;
		context->PSSetShaderResources(DX11_BACKEND_TEXTURE_STAGES + 3, 1, &depth);
		bound.SceneDepth = depth;
	}

	if (!known || want.Layout != bound.Layout) {
		context->IASetInputLayout(want.Layout);
		bound.Layout = want.Layout;
	}
	if (!known || want.VertexBuffer != bound.VertexBuffer || want.VertexStride != bound.VertexStride
			|| want.VertexOffset != bound.VertexOffset) {
		ID3D11Buffer * const vertices = want.VertexBuffer;
		const UINT stride = want.VertexStride;
		const UINT offset = want.VertexOffset;
		context->IASetVertexBuffers(0, 1, &vertices, &stride, &offset);
		bound.VertexBuffer = vertices;
		bound.VertexStride = stride;
		bound.VertexOffset = offset;
	}
	if (want.IndexBuffer != NULL && (!known || want.IndexBuffer != bound.IndexBuffer
			|| want.IndexFormat != bound.IndexFormat)) {
		context->IASetIndexBuffer(want.IndexBuffer, want.IndexFormat, 0);
		bound.IndexBuffer = want.IndexBuffer;
		bound.IndexFormat = want.IndexFormat;
	}
	if (!known || want.Topology != bound.Topology) {
		context->IASetPrimitiveTopology(want.Topology);
		bound.Topology = want.Topology;
	}
	if (!known || want.VertexShader != bound.VertexShader) {
		context->VSSetShader(want.VertexShader, NULL, 0);
		bound.VertexShader = want.VertexShader;
	}
	if (!known || want.VertexConstants != bound.VertexConstants
			|| want.VertexConstantsOffset != bound.VertexConstantsOffset) {
		ID3D11Buffer * const buffer = want.VertexConstants;
		if (offset_context != NULL) {
			const UINT first = want.VertexConstantsOffset / CONSTANT_BYTES;
			const UINT count = packet.VertexConstantsCount;
			offset_context->VSSetConstantBuffers1(0, 1, &buffer, &first, &count);
		} else {
			context->VSSetConstantBuffers(0, 1, &buffer);
		}
		bound.VertexConstants = buffer;
		bound.VertexConstantsOffset = want.VertexConstantsOffset;
	}
	if (!known || want.PixelShader != bound.PixelShader) {
		context->PSSetShader(want.PixelShader, NULL, 0);
		bound.PixelShader = want.PixelShader;
	}
	if (!known || want.PixelConstants != bound.PixelConstants
			|| want.PixelConstantsOffset != bound.PixelConstantsOffset) {
		ID3D11Buffer * const buffer = want.PixelConstants;
		if (offset_context != NULL) {
			const UINT first = want.PixelConstantsOffset / CONSTANT_BYTES;
			const UINT count = packet.PixelConstantsCount;
			offset_context->PSSetConstantBuffers1(0, 1, &buffer, &first, &count);
		} else {
			context->PSSetConstantBuffers(0, 1, &buffer);
		}
		bound.PixelConstants = buffer;
		bound.PixelConstantsOffset = want.PixelConstantsOffset;
	}
	bound.Known = true;
}

// Whether Draw_Run_Packet would draw from this packet now: it was filled, the target and the depth are
// the ones it was filled on, and its constants are still where it left them.
bool DX11BackendClass::Packet_Drawable(const RunPacket & packet) const
{
	if (!packet.Valid || packet.Target != CurrentTarget || packet.Depth != CurrentDepth
			|| (ScreenDepthOwed && packet.ReadsDepth)) {		// (G306) the whole way, which has the depth brought
		return false;
	}
	const ContextBindings & want = packet.Bindings;
	const ConstantRing * vertex_ring = Ring_Of(want.VertexConstants);
	const ConstantRing * pixel_ring = Ring_Of(want.PixelConstants);
	return vertex_ring != NULL && pixel_ring != NULL
		&& vertex_ring->Discards == packet.VertexConstantsDiscards
		&& pixel_ring->Discards == packet.PixelConstantsDiscards;
}

// The draw a later run of the class makes from the packet, and what a draw leaves noted.
bool DX11BackendClass::Draw_Run_Packet(const void * stored, unsigned index_count, unsigned run_first_index)
{
	const RunPacket & packet = *static_cast<const RunPacket *>(stored);
	if (!Packet_Drawable(packet)) {
		return false;
	}

	ID3D11DeviceContext * context = Device->Get_Context();
	Bind_Run_Packet(context, OffsetContext, Bound, packet, AdditiveGain);
	// Bind_State_Objects takes the stages as the last draw it made left them unless a texture or a
	// sampler was set since, and the stages now hold this class's: the next draw that way looks again.
	TexturesChanged = true;

	context->DrawIndexed(index_count, (UINT)((int)run_first_index + packet.IndexOffset), packet.BaseVertex);

	++DrawsMade;
	if (packet.WritesDepth && (CurrentTarget == NULL || CurrentDepth == Device->Get_Depth_Stencil_View())) {
		SceneDepthStale = true;
		DepthResolveStale = DepthResolveStale || CurrentTarget == NULL;
	}
	if (CurrentTarget != NULL) {
		++DrawsIntoTargets;
		MaskWhileTargeted |= packet.ColourMask;
	}
	return true;
}

/* (Multi-Core 23, 2026-11-23: helpers that prepare the GPU's work.)  In a big battle the sorted
	 flush draws fifteen thousand runs a picture, nearly every one from its class's packet, and the calls
	 behind them - the runtime's and the driver's - were the largest single thing left on the main
	 thread.  Here the runs of a batch are cut into a few stretches, each stretch recorded by a helper on
	 a deferred context of its own into a command list, and the lists executed here in their order.  A
	 command list carries exactly the calls the immediate context would have made, so the GPU draws the
	 same runs with the same states in the same order.  Each stretch begins with what no packet binds -
	 the target, the depth, the viewport and scissors, the maps, the scene's depth and colour copies and
	 the vertex program's view, as the immediate context holds them now - and then binds every packet
	 as Bind_Run_Packet does from nothing known.  Every list is executed with the immediate context's
	 own state put back after it, so Bound stays true; what the draws leave noted (the depth gone stale,
	 the draws into a target) is noted here, run by run, as Draw_Run_Packet notes it. */
bool DX11BackendClass::Deferred_Contexts_Ready()
{
	if (DeferredContextCount != 0) {
		return true;
	}
	if (DeferredContextsTried || Device == NULL || Device->Get_Device() == NULL || OffsetContext == NULL) {
		return false;
	}
	DeferredContextsTried = true;
	// Emulated command lists would cost more than the calls they carry.
	D3D11_FEATURE_DATA_THREADING threading;
	memset(&threading, 0, sizeof(threading));
	if (FAILED(Device->Get_Device()->CheckFeatureSupport(D3D11_FEATURE_THREADING, &threading, sizeof(threading)))
			|| !threading.DriverCommandLists) {
		DeferredPath = "the sorted runs drawn here: the driver makes no command lists of its own";
		return false;
	}
	ID3D11Device1 * device = NULL;
	if (FAILED(Device->Get_Device()->QueryInterface(__uuidof(ID3D11Device1), reinterpret_cast<void **>(&device)))
			|| device == NULL) {
		DeferredPath = "the sorted runs drawn here: no 11.1 device";
		return false;
	}
	for (unsigned index = 0; index < MAX_DEFERRED_CONTEXTS; ++index) {
		if (FAILED(device->CreateDeferredContext1(0, &DeferredContexts[index])) || DeferredContexts[index] == NULL) {
			DeferredContexts[index] = NULL;
			break;
		}
		++DeferredContextCount;
	}
	device->Release();
	DeferredPath = (DeferredContextCount != 0)
		? "the sorted runs recorded on the helpers' deferred contexts"
		: "the sorted runs drawn here: the device made no deferred context (a single-threaded device?)";
	return DeferredContextCount != 0;
}

void DX11BackendClass::Release_Deferred_Contexts()
{
	for (unsigned index = 0; index < MAX_DEFERRED_CONTEXTS; ++index) {
		if (DeferredContexts[index] != NULL) {
			DeferredContexts[index]->Release();
			DeferredContexts[index] = NULL;
		}
	}
	DeferredContextCount = 0;
	DeferredContextsTried = false;
}

void DX11BackendClass::Take_Deferred_Statistics(unsigned & runs, unsigned & lists)
{
	runs = DeferredRunsMade;
	lists = DeferredListsMade;
	DeferredRunsMade = 0;
	DeferredListsMade = 0;
}

// One stretch, on a helper: its context starts empty, so the state of the batch's start first, then
// every run as Draw_Run_Packet would bind and draw it.  Nothing here allocates the game's memory or
// touches the backend's own state.
void DX11BackendClass::Record_Deferred_Segment(int segment, void * context)
{
	DeferredJob & job = *static_cast<DeferredJob *>(context);
	ID3D11DeviceContext1 * deferred = job.Contexts[segment];
	const unsigned first = (unsigned)((unsigned long long)job.Count * (unsigned)segment / job.Segments);
	const unsigned last = (unsigned)((unsigned long long)job.Count * (unsigned)(segment + 1) / job.Segments);

	deferred->OMSetRenderTargets(1, &job.Target, job.Depth);
	if (job.ViewportCount != 0) {
		deferred->RSSetViewports(job.ViewportCount, job.Viewports);
	}
	if (job.ScissorCount != 0) {
		deferred->RSSetScissorRects(job.ScissorCount, job.Scissors);
	}
	deferred->PSSetShaderResources(DX11_BACKEND_TEXTURE_STAGES + 1, 4, job.Views);
	deferred->PSSetSamplers(DX11_BACKEND_TEXTURE_STAGES + 1, 2, job.MapSamplers);
	deferred->VSSetShaderResources(0, 1, &job.VertexView);

	ContextBindings bound;
	memset(&bound, 0, sizeof(bound));
	bound.Known = false;
	for (unsigned index = first; index < last; ++index) {
		const PacketRun & run = job.Runs[index];
		const RunPacket & packet = *static_cast<const RunPacket *>(run.Packet);
		Bind_Run_Packet(deferred, deferred, bound, packet, job.AdditiveGain);
		deferred->DrawIndexed(run.IndexCount, (UINT)((int)run.FirstIndex + packet.IndexOffset), packet.BaseVertex);
	}
	job.Lists[segment] = NULL;
	if (FAILED(deferred->FinishCommandList(FALSE, &job.Lists[segment]))) {
		job.Lists[segment] = NULL;
	}
}

bool DX11BackendClass::Draw_Packet_Runs_Deferred(const PacketRun * runs, unsigned count, unsigned segments)
{
	if (count == 0 || segments < 2 || ParallelFor == NULL || !Deferred_Contexts_Ready()) {
		return false;
	}
	if (segments > DeferredContextCount) {
		segments = DeferredContextCount;
	}
	if (segments < 2) {
		return false;
	}
	// Every run as Draw_Run_Packet would take it; one it would refuse keeps the batch on the old way.
	for (unsigned index = 0; index < count; ++index) {
		if (!Packet_Drawable(*static_cast<const RunPacket *>(runs[index].Packet))) {
			return false;
		}
	}

	ID3D11DeviceContext * context = Device->Get_Context();
	DeferredJob job;
	memset(&job, 0, sizeof(job));
	job.Runs = runs;
	job.Count = count;
	job.Segments = segments;
	job.AdditiveGain = AdditiveGain;
	for (unsigned index = 0; index < segments; ++index) {
		job.Contexts[index] = DeferredContexts[index];
	}
	// What no packet binds, as the immediate context holds it (each Get takes a reference).
	context->OMGetRenderTargets(1, &job.Target, &job.Depth);
	job.ViewportCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
	context->RSGetViewports(&job.ViewportCount, job.Viewports);
	job.ScissorCount = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
	context->RSGetScissorRects(&job.ScissorCount, job.Scissors);
	context->PSGetShaderResources(DX11_BACKEND_TEXTURE_STAGES + 1, 4, job.Views);
	context->PSGetSamplers(DX11_BACKEND_TEXTURE_STAGES + 1, 2, job.MapSamplers);
	context->VSGetShaderResources(0, 1, &job.VertexView);

	ParallelFor((int)segments, 1, Record_Deferred_Segment, &job);

	bool recorded = true;
	for (unsigned index = 0; index < segments; ++index) {
		recorded = recorded && job.Lists[index] != NULL;
	}
	for (unsigned index = 0; index < segments; ++index) {
		if (job.Lists[index] != NULL) {
			if (recorded) {
				context->ExecuteCommandList(job.Lists[index], TRUE);
			}
			job.Lists[index]->Release();
		}
	}
	if (job.Target != NULL) {
		job.Target->Release();
	}
	if (job.Depth != NULL) {
		job.Depth->Release();
	}
	for (unsigned index = 0; index < 4; ++index) {
		if (job.Views[index] != NULL) {
			job.Views[index]->Release();
		}
	}
	for (unsigned index = 0; index < 2; ++index) {
		if (job.MapSamplers[index] != NULL) {
			job.MapSamplers[index]->Release();
		}
	}
	if (job.VertexView != NULL) {
		job.VertexView->Release();
	}
	if (!recorded) {
		return false;
	}

	// What each draw leaves noted, as Draw_Run_Packet notes it.
	const bool scene_depth = CurrentTarget == NULL || CurrentDepth == Device->Get_Depth_Stencil_View();
	for (unsigned index = 0; index < count; ++index) {
		const RunPacket & packet = *static_cast<const RunPacket *>(runs[index].Packet);
		++DrawsMade;
		if (packet.WritesDepth && scene_depth) {
			SceneDepthStale = true;
			DepthResolveStale = DepthResolveStale || CurrentTarget == NULL;
		}
		if (CurrentTarget != NULL) {
			++DrawsIntoTargets;
			MaskWhileTargeted |= packet.ColourMask;
		}
	}
	DeferredRunsMade += count;
	DeferredListsMade += segments;
	return true;
}

bool DX11BackendClass::Draw_Indexed_Triangles(unsigned index_count, unsigned start_index,
	unsigned base_vertex)
{
	return Draw_Indexed(index_count, start_index, base_vertex,
		D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

bool DX11BackendClass::Draw_Indexed_Strip(unsigned index_count, unsigned start_index,
	unsigned base_vertex)
{
	return Draw_Indexed(index_count, start_index, base_vertex,
		D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
}

bool DX11BackendClass::Draw_Indexed(unsigned index_count, unsigned start_index,
	unsigned base_vertex, D3D11_PRIMITIVE_TOPOLOGY topology)
{
	Pipeline pipeline;
	struct PoolCount		// (G336) one of the pool's that is not made here is told: its flush goes back to the old way
	{
		DX11BackendClass & Backend;
		const unsigned long long Made;
		PoolCount(DX11BackendClass & backend) : Backend(backend), Made(backend.DrawsMade) {}
		~PoolCount() { if (Backend.PoolDraw && Backend.DrawsMade == Made) ++Backend.PoolRefused; }
	} pool_count(*this);
	if (StreamBuffer == NULL || IndexBuffer == NULL) {
		++RefusedNoBuffer;
		++DrawsRefused;
		return false;
	}
	if (ForeignPixelShader || ForeignVertexShader) {
		Note_Foreign_Refusal();
		++RefusedForeignShader;
		++DrawsRefused;
		return false;
	}
	if (Any_Missing_Texture()) {
		++RefusedNoTexture;
		++DrawsRefused;
		return false;
	}
	if (!Resolve(pipeline)) {
		++DrawsRefused;
		return false;
	}
	// The sun's map has no water in it, and a water program there only writes its depth.
	const bool water = EngineShader_Is_Modern_Water(PixelProgram) && !ShadowMapBound;
	// (Multi-Core 23) a dry run never prepares the water: the packet stays empty and the batch is
	// drawn the old way
	if (water && RunCaptureDry) {
		RunCapture = NULL;
		return true;
	}
	if (water && !Prepare_Water()) {
		++DrawsRefused;
		return false;
	}

	ID3D11DeviceContext * context = Device->Get_Context();
	Upload_Constants();
	Bind_State_Objects();

	Bind_Pipeline(pipeline, StreamBuffer, StreamStride, StreamOffset, IndexBuffer, IndexFormat, topology);
	// (Multi-Core 23) a dry run keeps what it bound, as after the draw below, and draws nothing; until
	// it is disarmed no draw is made at all
	if (RunCaptureDry) {
		if (RunCapture != NULL) {
			Fill_Run_Capture(start_index, base_vertex);
		}
		RunCapture = NULL;
		return true;
	}
	if (water) {
		Bind_Water();
	}
	context->DrawIndexed(index_count, start_index, base_vertex);
	if (water) {
		Unbind_Water();
	}
	// (Multi-Core 19) a sorted class's first run keeps what it bound (Arm_Run_Capture)
	if (RunCapture != NULL) {
		if (!water) {
			Fill_Run_Capture(start_index, base_vertex);
		}
		RunCapture = NULL;
	}

	++DrawsMade;
	// The soft particles' copy of the depth is behind whatever this wrote into the scene's depth
	// (Take_Scene_Depth); a mirror or a filter target's own depth is not what they read.
	if (RenderStates.Get_Render_State(D3DRS_ZWRITEENABLE) != FALSE
		&& (CurrentTarget == NULL || CurrentDepth == Device->Get_Depth_Stencil_View())) {
		SceneDepthStale = true;
		DepthResolveStale = DepthResolveStale || CurrentTarget == NULL;
	}
	if (CurrentTarget != NULL) {
		++DrawsIntoTargets;
		MaskWhileTargeted |= RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE);
	}
	return true;
}

bool DX11BackendClass::Draw_Triangles(unsigned vertex_count, unsigned start_vertex)
{
	Pipeline pipeline;
	// (Multi-Core 23) a dry run is for an indexed run: anything else is left undrawn and unkept
	if (RunCaptureDry) {
		RunCapture = NULL;
		return true;
	}
	if (StreamBuffer == NULL) {
		++RefusedNoBuffer;
		++DrawsRefused;
		return false;
	}
	if (ForeignPixelShader || ForeignVertexShader) {
		Note_Foreign_Refusal();
		++RefusedForeignShader;
		++DrawsRefused;
		return false;
	}
	if (Any_Missing_Texture()) {
		++RefusedNoTexture;
		++DrawsRefused;
		return false;
	}
	if (!Resolve(pipeline)) {
		++DrawsRefused;
		return false;
	}
	const bool water = EngineShader_Is_Modern_Water(PixelProgram) && !ShadowMapBound;
	if (water && !Prepare_Water()) {
		++DrawsRefused;
		return false;
	}

	ID3D11DeviceContext * context = Device->Get_Context();
	Upload_Constants();
	Bind_State_Objects();

	Bind_Pipeline(pipeline, StreamBuffer, StreamStride, StreamOffset, NULL, DXGI_FORMAT_UNKNOWN,
		D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	if (water) {
		Bind_Water();
	}
	context->Draw(vertex_count, start_vertex);
	if (water) {
		Unbind_Water();
	}

	++DrawsMade;
	// The soft particles' copy of the depth is behind whatever this wrote into the scene's depth
	// (Take_Scene_Depth); a mirror or a filter target's own depth is not what they read.
	if (RenderStates.Get_Render_State(D3DRS_ZWRITEENABLE) != FALSE
		&& (CurrentTarget == NULL || CurrentDepth == Device->Get_Depth_Stencil_View())) {
		SceneDepthStale = true;
		DepthResolveStale = DepthResolveStale || CurrentTarget == NULL;
	}
	if (CurrentTarget != NULL) {
		++DrawsIntoTargets;
		MaskWhileTargeted |= RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE);
	}
	return true;
}

// What is actually in the texture bound at a stage, read back through a staging copy.  A draw that
// samples a texture nobody filled looks exactly like a draw that never happened, and no count tells
// them apart.  This costs a full stall and is only ever called once.
std::string DX11BackendClass::Texture_Average(unsigned stage)
{
	if (stage >= DX11_BACKEND_TEXTURE_STAGES || Textures[stage] == NULL) {
		return "no texture";
	}

	ID3D11Resource * resource = NULL;
	Textures[stage]->GetResource(&resource);
	if (resource == NULL) {
		return "no resource";
	}

	ID3D11Texture2D * texture = NULL;
	if (FAILED(resource->QueryInterface(__uuidof(ID3D11Texture2D), (void **)&texture))) {
		resource->Release();
		return "not a 2D texture";
	}

	D3D11_TEXTURE2D_DESC description;
	texture->GetDesc(&description);
	description.Usage = D3D11_USAGE_STAGING;
	description.BindFlags = 0;
	description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	description.MiscFlags = 0;
	description.MipLevels = 1;

	ID3D11Texture2D * staging = NULL;
	if (FAILED(Device->Get_Device()->CreateTexture2D(&description, NULL, &staging))) {
		texture->Release();
		resource->Release();
		return "no staging copy";
	}

	Device->Get_Context()->CopySubresourceRegion(staging, 0, 0, 0, 0, resource, 0, NULL);

	std::string answer = "unreadable";
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (SUCCEEDED(Device->Get_Context()->Map(staging, 0, D3D11_MAP_READ, 0, &mapped))) {
		double blue = 0.0, green = 0.0, red = 0.0, alpha = 0.0;
		const unsigned pixels = description.Width * description.Height;
		for (unsigned row = 0; row < description.Height; ++row) {
			const unsigned char * line = (const unsigned char *)mapped.pData + row * mapped.RowPitch;
			for (unsigned column = 0; column < description.Width; ++column) {
				blue  += line[column * 4 + 0];
				green += line[column * 4 + 1];
				red   += line[column * 4 + 2];
				alpha += line[column * 4 + 3];
			}
		}
		Device->Get_Context()->Unmap(staging, 0);

		char line[128];
		snprintf(line, sizeof(line), "%ux%u average rgba %.0f,%.0f,%.0f,%.0f",
			description.Width, description.Height, red / pixels, green / pixels, blue / pixels,
			alpha / pixels);
		answer = line;
	}

	staging->Release();
	texture->Release();
	resource->Release();
	return answer;
}

// The screen-space quads the engine draws with DrawPrimitiveUP - the filter that puts the rendered
// scene back on the screen, the smudges, the shadow volume's darkening pass - come as four
// vertices in a strip and no buffer at all.  D3D11 has no equivalent, so they are copied into a
// dynamic buffer the backend owns and drawn as a list, which is also what turns the strip's
// alternating winding into triangles.
bool DX11BackendClass::Draw_User_Strip(const void * vertices, unsigned primitive_count,
	unsigned stride)
{
	if (vertices == NULL || primitive_count == 0 || stride == 0) {
		return false;
	}

	Pipeline pipeline;
	if (ForeignPixelShader || ForeignVertexShader) {
		Note_Foreign_Refusal();
		++RefusedForeignShader;
		++DrawsRefused;
		return false;
	}
	if (Any_Missing_Texture()) {
		++RefusedNoTexture;
		++DrawsRefused;
		return false;
	}

	// Not the first quad of the run: that one is the loading screen's, drawn before anything has
	// been rendered into the texture it samples, and reading it back proves nothing.
	const unsigned long long DRAWS_BEFORE_TRACING = 50000;
	const DWORD SCREEN_QUAD_FVF = D3DFVF_XYZRHW | D3DFVF_DIFFUSE | D3DFVF_TEX1;
	if (!TracedUserStrip && DrawsMade > DRAWS_BEFORE_TRACING && Textures[0] != NULL
		&& VertexFormat == SCREEN_QUAD_FVF) {
		TracedUserStrip = true;
		const float * corner = static_cast<const float *>(vertices);
		char line[192];
		snprintf(line, sizeof(line),
			"quad %.0f,%.0f fvf %lu viewport %ux%u, colour write %lu, into targets %lu, stage 0 %s",
			corner[0], corner[1], VertexFormat, ViewportWidth, ViewportHeight,
			(unsigned long)RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE),
			(unsigned long)MaskWhileTargeted, Texture_Average(0).c_str());
		Diagnostic = line;
	}

	const unsigned list_vertex_count = primitive_count * 3;
	const unsigned byte_count = list_vertex_count * stride;
	if (!Reserve_User_Buffer(byte_count)) {
		++RefusedNoBuffer;
		++DrawsRefused;
		return false;
	}

	ID3D11DeviceContext * context = Device->Get_Context();
	D3D11_MAPPED_SUBRESOURCE mapped;
	if (FAILED(context->Map(UserBuffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
		++RefusedNoBuffer;
		++DrawsRefused;
		return false;
	}

	const unsigned char * source = static_cast<const unsigned char *>(vertices);
	unsigned char * destination = static_cast<unsigned char *>(mapped.pData);
	for (unsigned primitive = 0; primitive < primitive_count; ++primitive) {
		// A strip alternates winding: the odd triangle takes its first two vertices the other way
		// round, which is what keeps every triangle facing the same way.
		const unsigned order[3] = {
			(primitive % 2 == 0) ? primitive : primitive + 1,
			(primitive % 2 == 0) ? primitive + 1 : primitive,
			primitive + 2 };
		for (unsigned corner = 0; corner < 3; ++corner) {
			memcpy(destination + (primitive * 3 + corner) * stride,
				source + order[corner] * stride, stride);
		}
	}
	context->Unmap(UserBuffer, 0);

	// The pipeline is resolved after the copy so a refusal does not leave a mapped buffer behind.
	if (!Resolve(pipeline)) {
		++DrawsRefused;
		return false;
	}

	Upload_Constants();
	Bind_State_Objects();

	Bind_Pipeline(pipeline, UserBuffer, stride, 0, NULL, DXGI_FORMAT_UNKNOWN,
		D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
	context->Draw(list_vertex_count, 0);

	++DrawsMade;
	// The soft particles' copy of the depth is behind whatever this wrote into the scene's depth
	// (Take_Scene_Depth); a mirror or a filter target's own depth is not what they read.
	if (RenderStates.Get_Render_State(D3DRS_ZWRITEENABLE) != FALSE
		&& (CurrentTarget == NULL || CurrentDepth == Device->Get_Depth_Stencil_View())) {
		SceneDepthStale = true;
		DepthResolveStale = DepthResolveStale || CurrentTarget == NULL;
	}
	if (CurrentTarget != NULL) {
		++DrawsIntoTargets;
		MaskWhileTargeted |= RenderStates.Get_Render_State(D3DRS_COLORWRITEENABLE);
	}
	return true;
}

bool DX11BackendClass::Reserve_User_Buffer(unsigned byte_count)
{
	if (UserBuffer != NULL && UserBufferBytes >= byte_count) {
		return true;
	}

	if (UserBuffer != NULL) {
		UserBuffer->Release();
		UserBuffer = NULL;
		UserBufferBytes = 0;
	}

	if (!DX11Resource_Create_Vertex_Buffer(Device->Get_Device(), byte_count, D3DPOOL_DEFAULT,
			D3DUSAGE_DYNAMIC, NULL, &UserBuffer)) {
		Note_Refusal("the device refused the buffer the screen quads are copied into");
		return false;
	}
	UserBufferBytes = byte_count;
	return true;
}

// The first thing the compiler complained about, kept whole.  A generated program that will not
// compile is a defect in the generator, and the message names the line of it.
void DX11BackendClass::Record_Compiler_Error(const char * which, ID3DBlob * errors)
{
	if (!CompilerError.empty()) {
		return;
	}
	CompilerError = which;
	CompilerError += ": ";
	if (errors != NULL) {
		CompilerError.append((const char *)errors->GetBufferPointer(), errors->GetBufferSize());
		errors->Release();
	}
	else {
		CompilerError += "no message";
	}
}

unsigned DX11BackendClass::Refused_Description_Count() const
{
	return (unsigned)RefusedPipelines.size();
}

const char * DX11BackendClass::Refused_Description(unsigned index) const
{
	std::map<std::string, unsigned>::const_iterator entry = RefusedPipelines.begin();
	for (unsigned step = 0; step < index && entry != RefusedPipelines.end(); ++step) {
		++entry;
	}
	return entry == RefusedPipelines.end() ? "" : entry->first.c_str();
}

// The first refusal that was not the compiler's doing, in the same field the compiler's message
// uses: a generator that declines a description and a device that declines the program it produced
// are different defects and the count alone tells them apart from nothing.
void DX11BackendClass::Note_Refusal(const char * reason)
{
	if (CompilerError.empty()) {
		CompilerError = reason;
	}
}

void DX11BackendClass::Refuse(const std::string & key, RefusalReason reason)
{
	RefusedPipelines[key] = reason;
	switch (reason) {
	case REFUSED_NO_STAGE:   ++RefusedNoStage; break;
	case REFUSED_NO_LAYOUT:  ++RefusedNoLayout; break;
	case REFUSED_NO_PROGRAM: ++RefusedNoProgram; break;
	case REFUSED_NO_OBJECT:  ++RefusedNoObject; break;
	}
}

void DX11BackendClass::Refusals(unsigned long long & no_buffer, unsigned long long & no_stage,
	unsigned long long & no_layout, unsigned long long & no_program,
	unsigned long long & no_object, unsigned long long & foreign_shader,
	unsigned long long & no_texture) const
{
	no_buffer = RefusedNoBuffer;
	no_stage = RefusedNoStage;
	no_layout = RefusedNoLayout;
	no_program = RefusedNoProgram;
	no_object = RefusedNoObject;
	foreign_shader = RefusedForeignShader;
	no_texture = RefusedNoTexture;
}

void DX11BackendClass::Statistics(unsigned & pipelines_built, unsigned long long & draws_made,
	unsigned long long & draws_refused) const
{
	pipelines_built = PipelinesBuilt;
	draws_made = DrawsMade;
	draws_refused = DrawsRefused;
}

void DX11BackendClass::Take_Frame_Build_Cost(double & milliseconds, unsigned & pipelines)
{
	milliseconds = FrameBuildMilliseconds;
	pipelines = FrameBuildCount;
	FrameBuildMilliseconds = 0.0;
	FrameBuildCount = 0;
}

void DX11BackendClass::Take_Frame_Constant_Writes(unsigned & writes, unsigned & renames)
{
	writes = FrameConstantWrites;
	renames = FrameConstantRenames;
	FrameConstantWrites = 0;
	FrameConstantRenames = 0;
}
