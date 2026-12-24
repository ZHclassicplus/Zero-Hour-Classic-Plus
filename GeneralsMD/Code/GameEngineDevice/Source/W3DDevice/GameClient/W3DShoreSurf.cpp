// Waves on the beaches, drawn on Direct3D 11.  See W3DShoreSurf.h.
// (surf) Claude, 2026-12-23.
// Distributed under the repository's GPL-3.0 terms; see LICENSE.md.
// Added for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)
//
// EA's wave tracks (W3DWaterTracks.cpp) are single quads the processor moves, locks, asks the water's height for and draws one by
// one, every one of them every picture, wherever the camera is.  This map's shore is 410,000 units long: some 15,000 of them.
//
// Here the processor moves nothing.  The card knows the ground's heights (the map's own samples, put into a texture once), the
// height of the sea and the time.  A point of the beach is so far from the water's edge as its height over the sea divided by the
// slope says; so the waves are right at every height of the sea, and go with the tide.  What a wave looks like at that distance and
// that time, each pixel works out for itself.  No vertex buffer, nothing remembered from picture to picture, nothing the logic
// reads.  Only where a building flattens the ground, that spot goes to the card again.  The processor picks the 16 by 16 cell squares that have a shore in them and are in view, and draws them with one call.
//
// It binds on the context behind the backend's back, as the reach overlay does, into the scene and its depth, which it tests and
// does not write; Forget_Bindings makes the backend bind everything else again.

#include "W3DDevice/GameClient/W3DShoreSurf.h"

#include "Common/Debug.h"
#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/GlobalData.h"
#include "GameLogic/TerrainLogic.h"
#include "W3DDevice/GameClient/BaseHeightMap.h"
#include "W3DDevice/GameClient/W3DShroud.h"
#include "W3DDevice/GameClient/WorldHeightMap.h"
#include "WW3D2/camera.h"
#include "WW3D2/rinfo.h"
#include "WW3D2/shader.h"
#include "WW3D2/texture.h"
#include "WW3D2/ww3d.h"

namespace
{

/// what the map asked for, and what the read point saw
struct Wish
{
	Bool on = FALSE;
	AsciiString area, picture;
	Real beat = 8.0f, reach = 14.0f, strength = 1.0f;
	const WaterHandle *water = NULL;
	Bool seaKnown = FALSE;
	Real sea = 0.0f;
};
Wish wish;

}

Bool W3DShoreSurf_SceneryLine( const char *line )
{
	char area[ 64 ] = { 0 }, picture[ 64 ] = { 0 };
	Real beat = 0.0f, reach = 0.0f, strength = 0.0f;
	if( sscanf( line, "%*s %63s %63s %f %f %f", area, picture, &beat, &reach, &strength ) < 2 )
		return FALSE;
	wish = Wish();
	wish.area = area;
	wish.picture = picture;
	if( beat > 0.0f )
		wish.beat = beat < 4.0f ? 4.0f : ( beat > 60.0f ? 60.0f : beat );
	if( reach > 0.0f )
		wish.reach = reach < 4.0f ? 4.0f : ( reach > 40.0f ? 40.0f : reach );
	if( strength > 0.0f )
		wish.strength = strength < 1.0f ? strength : 1.0f;
	wish.on = TRUE;
	return TRUE;
}

void W3DShoreSurf_TakeReads( Bool classicSea )
{
	wish.seaKnown = FALSE;
	if( !wish.on || !classicSea || TheTerrainLogic == NULL )
		return;
	if( wish.water == NULL )
		wish.water = TheTerrainLogic->getWaterHandleByName( wish.area );
	if( wish.water == NULL )
		return;
	wish.sea = TheTerrainLogic->getExactWaterHeight( wish.water );
	wish.seaKnown = TRUE;
}

#ifdef _WIN32

#include "Platform/HazardCloudCore.h"

#include "dx11backend.h"
#include "dx11device.h"
#include "dx11runtime.h"

#include <d3d11.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

namespace
{

template < class T > void drop( T *&object )
{
	if( object )
	{
		object->Release();
		object = nullptr;
	}
}

enum
{
	SIDE = 16,										// a square's cells to a side
	CORNERS = SIDE + 1,
	SQUARES_PER_DRAW = 1024,			// Squares below, two to a row
};

// Laid out as the programs' constant buffer: float4s only.
struct Constants
{
	float ViewProjection[ 16 ];
	float Eye[ 4 ];
	float Ground[ 4 ];
	float Scale[ 4 ];
	float Sea[ 4 ];
	float Light[ 4 ];
	float Fog[ 4 ];
	float Beat[ 4 ];
	float Swell[ 4 ];
	float Foam[ 4 ];
	float Squares[ SQUARES_PER_DRAW / 2 ][ 4 ];
};

// The look.  In the constants, so tuning one needs no new program in the shader cache.
namespace SurfLook
{
	const float Out = 76.0f;					///< a wave begins so far from the water's edge
	const float Speed = 13.5f;				///< and comes in so fast, units a second (EA's ocean waves: 15)
	const float LeastShore = 0.90f;		///< a wave takes the shore that looks its way within this angle's cosine at least
	const float MostShore = 0.42f;		///< ...and at most
	const float Patchy = 0.40f;				///< and of that only stretches: 0 all of it, 1 none
	const float Uneven = 2.2f;				///< seconds between its first and its last place along a stretch
	const float EdgeFoam = 0.92f, LaceFoam = 0.60f, Sheet = 0.25f, WetSand = 0.29f;
}

const char *const ConstantsSource = R"HLSL(
cbuffer Surf : register(b0)
{
    row_major float4x4 ViewProjection;
    float4 Eye;             // the camera's place; how strong all of it is, 0 to 1
    float4 Ground;          // the world x, y of the ground's first sample; 1 / samples across, 1 / samples up
    float4 Scale;           // 1 / the distance of two samples; world units of the samples' whole range; the light's way over the ground (x, y)
    float4 Sea;             // the sea's height; the height Shape counts from; seconds since the newest wave set off; its number
    float4 Light;           // white in this light; where the quiet water is in its breathing (radians)
    float4 Fog;             // the fog of war's picture: world x, y * xy + zw
    float4 Beat;            // seconds between two waves, how far out they begin, how fast they come, how far they run up the sand
    float4 Swell;           // the least and the most of a shore a wave takes (cosines), how patchy, how uneven it comes (seconds)
    float4 Foam;            // how strong: the edge, the lace, the water on the sand, the wet sand
    float4 Squares[512];    // two to a row: the first sample's column and row
};
)HLSL";

const char *const VertexSource = R"HLSL(
Texture2D<float> Heights : register(t0);    // the map's own samples, one at every corner of the terrain's cells
Texture2D<float4> Shape : register(t1);     // smoothed: the height, 1 / the slope, which way is up the beach (x, y)
Texture2D<float4> Picture : register(t2);   // the foam picture: lace, bubbles, two soft noises
SamplerState Wrap : register(s0);
SamplerState Edge : register(s1);

struct Corner
{
    float4 position : SV_Position;
    float3 at : TEXCOORD0;          // world x, y; the ground over the sea
    float4 ages : TEXCOORD1;        // of the four waves that can be seen, seconds
    float4 sizes : TEXCOORD2;       // 0 to 1
    float2 band : SV_CullDistance0; // what is far out at sea or far up the land is not drawn at all
};

uint stir(uint v)
{
    v ^= v >> 16; v *= 0x7feb352du; v ^= v >> 15; v *= 0x846ca68bu; v ^= v >> 16;
    return v;
}
float chance(uint wave, uint what)
{
    return (float)(stir(wave * 7919u + what * 104729u + 17u) >> 8) / 16777216.0;
}

Corner main(uint corner : SV_VertexID, uint square : SV_InstanceID)
{
    float4 pair = Squares[square >> 1];
    float2 cell = ((square & 1u) != 0u ? pair.zw : pair.xy) + float2((float)(corner % 17u), (float)(corner / 17u));
    float2 at = Ground.xy + cell / Scale.x;
    float2 spot = (cell + 0.5) * Ground.zw;
    float sea = Sea.x;
    float ground = Heights.Load(int3((int2)cell, 0)) * Scale.y;
    float4 shape = Shape.SampleLevel(Edge, spot, 0);

    Corner o;
    float d = (shape.x + Sea.y - sea) * shape.y;            // from the water's edge: + up the sand, - out to sea
    o.at = float3(at, ground - sea);
    o.band = float2(d + Beat.y + 6, Beat.w + 14 - d);

    // the bigger lie of the land: which way this stretch of the shore looks
    float2 facing = normalize(Shape.SampleLevel(Edge, spot, 3).zw + float2(1.0e-5, 0));

    // four waves at a time: the newest, which some shores have not got yet, and the three before it
    float ages[4];
    float sizes[4];
    [unroll] for (uint i = 0u; i < 4u; ++i)
    {
        uint wave = (uint)Sea.w - i;
        float2 shift = float2(chance(wave, 1u), chance(wave, 2u));
        float4 slow = Picture.SampleLevel(Wrap, at / 15000.0 + shift, 3);
        // it comes from one side; round an island only the shore that looks that way gets it, and of that a stretch
        float turn = 6.2832 * (chance(wave, 3u) + 1.3 * slow.b);
        float2 way = float2(cos(turn), sin(turn));
        float broad = lerp(Swell.x, Swell.y, chance(wave, 4u) * 0.55 + 0.45 * slow.a);
        float hit = smoothstep(broad - 0.10, broad + 0.16, dot(facing, way));
        float stretch = smoothstep(Swell.z - 0.10, Swell.z + 0.14, Picture.SampleLevel(Wrap, at / 4600.0 + shift.yx, 2).b);
        // with open water before it; in a narrow channel it is small
        float open = saturate((sea - 6 - Sea.y - Shape.SampleLevel(Edge, spot - way * 210 * Scale.x * Ground.zw, 3).x) / 14);
        sizes[i] = hit * stretch * (0.30 + 0.70 * open) * (0.55 + 0.45 * chance(wave, 5u));
        // every shore has its own beat, and along a shore it does not come quite at the same time
        float late = 5.0 * slow.a + Swell.w * Picture.SampleLevel(Wrap, at / 2100.0 + shift, 2).a;
        ages[i] = Sea.z + (float)i * Beat.x - late;
    }
    o.ages = float4(ages[0], ages[1], ages[2], ages[3]);
    o.sizes = float4(sizes[0], sizes[1], sizes[2], sizes[3]) * Eye.w;

    // on the ground where it is dry, on the sea where it is not; a little toward the camera, so it never fights with them
    float3 place = float3(at, max(ground, sea));
    float3 look = Eye.xyz - place;
    float away = length(look);
    place += look / away * (1.2 + away * 0.0022);
    o.position = mul(float4(place, 1), ViewProjection);
    return o;
}
)HLSL";

const char *const PixelSource = R"HLSL(
Texture2D<float4> Shape : register(t1);
Texture2D<float4> Picture : register(t2);
Texture2D<float4> FogOfWar : register(t3);
SamplerState Wrap : register(s0);
SamplerState Edge : register(s1);

struct Corner
{
    float4 position : SV_Position;
    float3 at : TEXCOORD0;
    float4 ages : TEXCOORD1;
    float4 sizes : TEXCOORD2;
};

// laid over what is there: premultiplied
float4 over(float4 under, float3 colour, float alpha)
{
    alpha = saturate(alpha);
    return under * (1 - alpha) + float4(colour * alpha, alpha);
}

// so much of the lace: little foam is a few threads, much foam closes up.  From far away, where the threads are thinner than
// a pixel, it is an even veil of the same amount
float lace(float amount, float net, float blur)
{
    float threads = saturate((net - 1 + amount) / (0.10 + 0.22 * amount));
    return lerp(threads, amount * (0.35 + 0.65 * amount), saturate(blur));
}

// the ground's shape between its samples without a corner in it (a cubic B-spline out of four looks)
float4 shape(float2 at)
{
    float2 g = (at - Ground.xy) * Scale.x;
    float2 b = floor(g);
    float2 f = g - b;
    float2 f2 = f * f;
    float2 f3 = f2 * f;
    float2 w0 = (1 - f) * (1 - f) * (1 - f) / 6;
    float2 w1 = (4 - 6 * f2 + 3 * f3) / 6;
    float2 w3 = f3 / 6;
    float2 w2 = 1 - w0 - w1 - w3;
    float2 s0 = w0 + w1;
    float2 s1 = w2 + w3;
    float2 p0 = (b - 0.5 + w1 / s0) * Ground.zw;
    float2 p1 = (b + 1.5 + w3 / s1) * Ground.zw;
    return (Shape.SampleLevel(Edge, float2(p0.x, p0.y), 0) * s0.x + Shape.SampleLevel(Edge, float2(p1.x, p0.y), 0) * s1.x) * s0.y
         + (Shape.SampleLevel(Edge, float2(p0.x, p1.y), 0) * s0.x + Shape.SampleLevel(Edge, float2(p1.x, p1.y), 0) * s1.x) * s1.y;
}

float4 main(Corner i) : SV_Target
{
    float2 at = i.at.xy;
    float4 beach = shape(at);
    float d = (beach.x + Sea.y - Sea.x) * beach.y;  // from the water's edge: + up the sand, - out to sea
    float2 up = normalize(beach.zw + float2(1.0e-5, 0));
    float px = sqrt(length(ddx(at)) * length(ddy(at)));     // the world's units in a pixel
    float level = log2(max(px, 0.01) * 512.0);              // the picture's size for it, less the tile's own
    float blur = (px - 0.45) / 1.8;
    float land = smoothstep(-0.12, 0.22, i.at.z);           // the ground is over the sea here
    float2 foot = at - up * clamp(d, -70, 30);              // the place on the water's edge next to this one

    float4 bulge = Picture.SampleLevel(Wrap, foot / 310.0, level - 8.28);
    float4 small = Picture.SampleLevel(Wrap, foot / 88.0 + 0.37, level - 6.46);

    float wet = smoothstep(6.5, 0.0, d) * 0.45;             // the strip the sea never quite leaves
    float sheet = 0;                                        // water on the sand
    float light = 0, dark = 0;                              // the swell before it breaks
    float edge = 0, veil = 0;                               // foam
    float ages[4] = { i.ages.x, i.ages.y, i.ages.z, i.ages.w };
    float sizes[4] = { i.sizes.x, i.sizes.y, i.sizes.z, i.sizes.w };
    float sunny = -dot(up, Scale.zw);                         // + the sun shines on the wave's front

    [unroll] for (uint k = 0u; k < 4u; ++k)
    {
        float size = sizes[k];
        float age = ages[k];
        if (size > 0.02 && age > 0)
        {
            // the wave's front: it comes in at one speed, slows on the last stretch, stops, and its water runs back
            float speed = Beat.z;
            float reach = Beat.w * (0.22 + 0.78 * size);
            float brake = 22;
            float t1 = (Beat.y - brake) / speed;
            float t2 = t1 + 2 * (brake + reach) / speed;
            float u = clamp(age - t1, 0, t2 - t1);
            float front = age < t1 ? -Beat.y + speed * age : -brake + speed * u - 0.25 * speed * speed / (brake + reach) * u * u;
            float after = max(age - t2, 0);
            float back = smoothstep(0, 1, after / 6.0);
            float water = after > 0 ? reach - (reach + 12) * back : front;      // the water's own edge, once it runs back

            float near = smoothstep(-56, -8, front);            // the nearer the beach, the more the line bulges and breaks
            float odd = (bulge.b - 0.5) * 14 + (abs(bulge.a * 2 - 1) - 0.5) * 8 + (abs(small.a * 2 - 1) - 0.5) * 3.5 + (small.b - 0.5) * 2.5;    // round tongues with sharp nicks between them
            odd *= (0.30 + 0.70 * near) * (0.55 + 0.45 * size);
            float behind = front + odd - d;                     // behind the front: +
            float full = smoothstep(-46 - 12 * size, -16, front + (small.b - 0.5) * 18);        // how far it has broken

            // out at sea a low ridge of water: bright where it leans toward the sun, dark where it leans away
            float rise = smoothstep(0, 2.4, age) * (1 - 0.65 * full) * (1 - smoothstep(-14, 0, front));
            float a = (behind - 7) / 7.5;
            float ridge = exp(-a * a);
            float lean = -a * ridge * 1.6;                      // + its front, - its back
            light += size * rise * (max(lean * sunny, 0) * 0.34 + ridge * 0.11);
            dark += size * rise * (max(-lean * sunny, 0) * 0.30 + max(lean, 0) * 0.10);
            // and the shade under the foam as it falls over
            float s = (behind + 2.2) / 1.7;
            dark += size * full * exp(-s * s) * 0.22 * (1 - smoothstep(-9, 1, front));

            // the edge: a thin bright line, sharp in front, soft and torn behind
            float fade = exp(-after / 2.8);
            float2 drawn = foot + up * (front - 0.72 * behind);
            float4 fine = Picture.SampleLevel(Wrap, drawn / 27.0 + 0.19 * (float)k, level - 4.75);
            float wide = lerp(1.3, 3.0, full) * (0.55 + 0.9 * fine.g) + px * 0.3;
            float rim = smoothstep(-0.45 - px * 0.55, 0.3 + px * 0.35, behind) * exp(-max(behind - 0.4, 0) / wide);
            edge = max(edge, size * full * fade * rim * (0.80 + 0.35 * fine.g));

            // the veil behind it: lace, drawn out in threads by the water that runs back
            float drift = after > 0 ? (reach - water) * 0.7 : 0;
            float2 grain = foot + up * (-lerp(0.80, 0.42, back) * behind + drift);
            float4 net = Picture.SampleLevel(Wrap, grain / 66.0 + float2(0.13, 0.71) * (float)k, level - 6.04);
            float tail = 10 + 20 * full * size;
            float amount = smoothstep(-0.4, 2.5, behind) * exp(-max(behind, 0) / tail) * full * (0.45 + 0.55 * size) * smoothstep(0.02, 0.3, size) * exp(-after / 4.4);
            amount *= 0.72 + 0.56 * bulge.a;
            amount *= lerp(1, smoothstep(-16, -2, water + odd * 0.8 - d) * 0.72 + 0.28, smoothstep(0, 1, after));      // little stays on the sand
            amount = saturate(amount * 1.12);
            veil = max(veil, lace(amount, net.r * 0.72 + fine.r * 0.28, blur) * (0.50 + 0.50 * amount));

            // the water on the sand, and the sand it has made dark: it dries from the top
            float spread = water + odd * 0.9;
            sheet = max(sheet, size * smoothstep(0, 1.5 + px, spread - d) * smoothstep(-6, 6, front));
            float top = (after > 0 ? reach - after * 0.55 : front) + odd * 0.9;
            wet = max(wet, saturate(size * 1.5) * smoothstep(-2.4, 2.4, top - d) * exp(-after / 9.0) * 0.9);
        }
    }

    // where no wave comes in, the sea still breathes
    float calm = sin(Light.w + bulge.a * 19 + at.x * 0.004) * 1.5 + (small.a - 0.5) * 4;
    float c = (d - calm + 0.8) / (1.1 + px * 0.5);
    float quiet = exp(-c * c) * (0.25 + 0.75 * Picture.SampleLevel(Wrap, at / 41.0, level - 5.36).g);

    float3 white = Light.rgb;
    float4 result = float4(0, 0, 0, 0);
    result = over(result, float3(0.05, 0.035, 0.02), wet * Foam.w * land);
    result = over(result, white * float3(0.66, 0.83, 0.88), sheet * Foam.z * land);
    result = over(result, float3(0.02, 0.12, 0.16), dark * (1 - land));
    result = over(result, white * float3(0.88, 0.98, 1.0), light * (1 - land));
    result = over(result, white, quiet * 0.24);
    result = over(result, white, veil * Foam.y);
    result = over(result, white, edge * Foam.x);

    float seen = FogOfWar.SampleLevel(Edge, at * Fog.xy + Fog.zw, 0).r;
    return float4(result.rgb * seen, result.a);
}
)HLSL";

struct Range
{
	float low, high;
};

/// a piece of the ground that changed after the card got it: its first and last column and row
struct Patch
{
	Int x0, y0, x1, y1;
};

struct Shared
{
	ID3D11Device *device = nullptr;
	Bool refused = false;
	ID3D11VertexShader *vertex = nullptr;
	ID3D11PixelShader *pixel = nullptr;
	ID3D11BlendState *blend = nullptr;
	ID3D11DepthStencilState *depth = nullptr;
	ID3D11RasterizerState *rasterizer = nullptr;
	ID3D11SamplerState *wrap = nullptr;
	ID3D11SamplerState *edge = nullptr;
	ID3D11Buffer *constants = nullptr;
	ID3D11Buffer *indices = nullptr;
	ID3D11ShaderResourceView *white = nullptr;		// for a map with no fog of war

	AsciiString pictureName;
	Bool pictureTried = false;
	ID3D11ShaderResourceView *picture = nullptr;

	// of the loaded map
	const void *map = nullptr, *samples = nullptr;
	Bool groundTried = false;
	ID3D11ShaderResourceView *heights = nullptr;
	ID3D11ShaderResourceView *shape = nullptr;
	Int width = 0, height = 0, border = 0;
	float middle = 0.0f;						// Shape's heights count from here, where its numbers are finest
	Int across = 0, up = 0;					// squares
	std::vector< Range > ranges;		// the lowest and the highest ground in each
	std::vector< Patch > patches;		// what changed since

	std::vector< unsigned > seen;		// this picture's squares
};
Shared shared;

void releaseGround()
{
	drop( shared.heights );
	drop( shared.shape );
	shared.map = shared.samples = nullptr;
	shared.groundTried = false;
	shared.ranges.clear();
	shared.patches.clear();
}

void releasePicture()
{
	drop( shared.picture );
	shared.pictureName.clear();
	shared.pictureTried = false;
}

void releaseShared()
{
	releaseGround();
	releasePicture();
	drop( shared.vertex );
	drop( shared.pixel );
	drop( shared.blend );
	drop( shared.depth );
	drop( shared.rasterizer );
	drop( shared.wrap );
	drop( shared.edge );
	drop( shared.constants );
	drop( shared.indices );
	drop( shared.white );
	shared.device = nullptr;
	shared.refused = false;
}

ID3D11ShaderResourceView *makeTexture( ID3D11DeviceContext *context, UINT width, UINT height, DXGI_FORMAT format, const void *texels, UINT pitch, Bool levels )
{
	D3D11_TEXTURE2D_DESC description = {};
	description.Width = width;
	description.Height = height;
	description.MipLevels = levels ? 0 : 1;
	description.ArraySize = 1;
	description.Format = format;
	description.SampleDesc.Count = 1;
	description.Usage = D3D11_USAGE_DEFAULT;
	description.BindFlags = D3D11_BIND_SHADER_RESOURCE | ( levels ? D3D11_BIND_RENDER_TARGET : 0 );
	description.MiscFlags = levels ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
	ID3D11Texture2D *texture = nullptr;
	ID3D11ShaderResourceView *view = nullptr;
	if( FAILED( shared.device->CreateTexture2D( &description, nullptr, &texture ) ) )
		return nullptr;
	if( SUCCEEDED( shared.device->CreateShaderResourceView( texture, nullptr, &view ) ) )
	{
		context->UpdateSubresource( texture, 0, nullptr, texels, pitch, 0 );
		if( levels )
			context->GenerateMips( view );
	}
	texture->Release();		// the view keeps it
	return view;
}

Bool makeShared( DX11BackendClass *backend, ID3D11Device *device, ID3D11DeviceContext *context )
{
	if( shared.device == device )
		return !shared.refused;
	releaseShared();
	shared.device = device;
	std::vector< unsigned char > code;
	Bool made = backend->Compile_Program( std::string( ConstantsSource ) + VertexSource, "shore surf corners", "vs_5_0", code )
		&& SUCCEEDED( device->CreateVertexShader( code.data(), code.size(), nullptr, &shared.vertex ) );
	made = made && backend->Compile_Program( std::string( ConstantsSource ) + PixelSource, "shore surf", "ps_5_0", code )
		&& SUCCEEDED( device->CreatePixelShader( code.data(), code.size(), nullptr, &shared.pixel ) );
	if( !made )
		DEBUG_LOG( ( "SHORE SURF: the Direct3D 11 program did not compile: %s\n", backend->First_Compiler_Error() ) );

	// premultiplied over the scene, its alpha left alone
	D3D11_BLEND_DESC blend = {};
	D3D11_RENDER_TARGET_BLEND_DESC &target = blend.RenderTarget[ 0 ];
	target.BlendEnable = TRUE;
	target.SrcBlend = D3D11_BLEND_ONE;
	target.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	target.BlendOp = target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	target.SrcBlendAlpha = D3D11_BLEND_ZERO;
	target.DestBlendAlpha = D3D11_BLEND_ONE;
	target.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
	made = made && SUCCEEDED( device->CreateBlendState( &blend, &shared.blend ) );

	// behind whatever stands on the beach; the depth stays as it is
	D3D11_DEPTH_STENCIL_DESC depth = {};
	depth.DepthEnable = TRUE;
	depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
	depth.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
	made = made && SUCCEEDED( device->CreateDepthStencilState( &depth, &shared.depth ) );

	D3D11_RASTERIZER_DESC rasterizer = {};
	rasterizer.FillMode = D3D11_FILL_SOLID;
	rasterizer.CullMode = D3D11_CULL_NONE;
	rasterizer.DepthClipEnable = TRUE;
	rasterizer.MultisampleEnable = TRUE;
	made = made && SUCCEEDED( device->CreateRasterizerState( &rasterizer, &shared.rasterizer ) );

	D3D11_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
	sampler.MaxLOD = D3D11_FLOAT32_MAX;
	made = made && SUCCEEDED( device->CreateSamplerState( &sampler, &shared.wrap ) );
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
	made = made && SUCCEEDED( device->CreateSamplerState( &sampler, &shared.edge ) );

	D3D11_BUFFER_DESC buffer = {};
	buffer.Usage = D3D11_USAGE_DYNAMIC;
	buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	buffer.ByteWidth = sizeof( Constants );
	made = made && SUCCEEDED( device->CreateBuffer( &buffer, nullptr, &shared.constants ) );

	// one square's triangles; its corners are numbers the vertex program makes places of
	std::vector< unsigned short > indices;
	for( unsigned y = 0; y < SIDE; ++y )
		for( unsigned x = 0; x < SIDE; ++x )
		{
			const unsigned short a = (unsigned short)( y * CORNERS + x ), c = (unsigned short)( a + CORNERS );
			const unsigned short cell[ 6 ] = { a, (unsigned short)( a + 1 ), c, (unsigned short)( a + 1 ), (unsigned short)( c + 1 ), c };
			indices.insert( indices.end(), cell, cell + 6 );
		}
	D3D11_BUFFER_DESC list = {};
	list.Usage = D3D11_USAGE_IMMUTABLE;
	list.BindFlags = D3D11_BIND_INDEX_BUFFER;
	list.ByteWidth = (UINT)( indices.size() * sizeof( indices[ 0 ] ) );
	D3D11_SUBRESOURCE_DATA data = {};
	data.pSysMem = indices.data();
	made = made && SUCCEEDED( device->CreateBuffer( &list, &data, &shared.indices ) );

	const UnsignedInt white = 0xFFFFFFFFu;
	shared.white = makeTexture( context, 1, 1, DXGI_FORMAT_R8G8B8A8_UNORM, &white, 4, FALSE );
	made = made && shared.white != nullptr;
	if( !made )
	{
		DEBUG_LOG( ( "SHORE SURF: Direct3D 11 refused it; no waves on the beaches\n" ) );
		releaseShared();
		shared.device = device;
		shared.refused = true;
	}
	return made;
}

/** The foam picture, beside the map (TheMapOwnFolder, G226) or in Art\Textures: a plain 32 bit TGA, a power of two to a side.
	* Read here and not through the asset manager, which may make it smaller or fill it in later. */
Bool makePicture( ID3D11DeviceContext *context )
{
	if( shared.pictureTried && shared.pictureName == wish.picture )
		return shared.picture != nullptr;
	releasePicture();
	shared.pictureName = wish.picture;
	shared.pictureTried = true;
	char path[ _MAX_PATH ];
	File *file = NULL;
	if( TheMapOwnFolder[ 0 ] != 0 )
	{
		snprintf( path, sizeof( path ), "%s%s", TheMapOwnFolder, wish.picture.str() );
		file = TheFileSystem->openFile( path, File::READ | File::BINARY );
	}
	if( file == NULL )
	{
		snprintf( path, sizeof( path ), "Art\\Textures\\%s", wish.picture.str() );
		file = TheFileSystem->openFile( path, File::READ | File::BINARY );
	}
	std::vector< UnsignedByte > bytes;
	if( file != NULL )
	{
		const Int size = file->size();
		if( size > 18 && size < 32 * 1024 * 1024 )
		{
			bytes.resize( size );
			if( file->read( bytes.data(), size ) != size )
				bytes.clear();
		}
		file->close();
	}
	const Int width = bytes.size() > 18 ? bytes[ 12 ] | bytes[ 13 ] << 8 : 0, height = bytes.size() > 18 ? bytes[ 14 ] | bytes[ 15 ] << 8 : 0;
	const Bool reads = width > 0 && height > 0 && bytes[ 0 ] == 0 && bytes[ 2 ] == 2 && bytes[ 16 ] == 32 && ( bytes[ 17 ] & 0x20 ) != 0
		&& bytes.size() >= 18 + (size_t)width * height * 4;
	if( reads )
		shared.picture = makeTexture( context, width, height, DXGI_FORMAT_B8G8R8A8_UNORM, &bytes[ 18 ], width * 4, TRUE );
	if( shared.picture == nullptr )
		DEBUG_LOG( ( "SHORE SURF: no picture %s; no waves on the beaches\n", wish.picture.str() ) );
	return shared.picture != nullptr;
}

UnsignedShort half( float value )
{
	unsigned bits;
	memcpy( &bits, &value, sizeof( bits ) );
	const unsigned sign = ( bits >> 16 ) & 0x8000u;
	const int exponent = (int)( ( bits >> 23 ) & 0xFF ) - 112;
	const unsigned fraction = bits & 0x7FFFFFu;
	if( exponent <= 0 )
		return (UnsignedShort)( exponent < -10 ? sign : sign | ( ( ( fraction | 0x800000u ) >> ( 1 - exponent ) ) + 0x1000u ) >> 13 );
	if( exponent >= 31 )
		return (UnsignedShort)( sign | 0x7BFFu );
	return (UnsignedShort)( sign | ( ( (unsigned)exponent << 23 | fraction ) + 0x1000u ) >> 13 );
}

/// 1 4 6 4 1 along the rows and up the columns
void smooth( const std::vector< float > &from, std::vector< float > &to, Int width, Int height )
{
	std::vector< float > across( from.size() );
	for( Int y = 0; y < height; ++y )
	{
		const float *row = &from[ (size_t)y * width ];
		float *out = &across[ (size_t)y * width ];
		for( Int x = 0; x < width; ++x )
			out[ x ] = ( row[ ( std::max )( x - 2, 0 ) ] + row[ ( std::min )( x + 2, width - 1 ) ]
				+ 4.0f * ( row[ ( std::max )( x - 1, 0 ) ] + row[ ( std::min )( x + 1, width - 1 ) ] ) + 6.0f * row[ x ] ) * 0.0625f;
	}
	to.resize( from.size() );
	for( Int y = 0; y < height; ++y )
	{
		const float *a = &across[ (size_t)( std::max )( y - 2, 0 ) * width ], *b = &across[ (size_t)( std::max )( y - 1, 0 ) * width ];
		const float *c = &across[ (size_t)y * width ];
		const float *d = &across[ (size_t)( std::min )( y + 1, height - 1 ) * width ], *e = &across[ (size_t)( std::min )( y + 2, height - 1 ) * width ];
		float *out = &to[ (size_t)y * width ];
		for( Int x = 0; x < width; ++x )
			out[ x ] = ( a[ x ] + e[ x ] + 4.0f * ( b[ x ] + d[ x ] ) + 6.0f * c[ x ] ) * 0.0625f;
	}
}

/** Shape's numbers for the columns x0 to x1 and the rows y0 to y1 (without x1 and y1).  They hang on the ground up to five
	* samples round about: twice smoothed by two, and one for the slope. */
void workOut( const HeightSampleType *samples, Int x0, Int y0, Int x1, Int y1, std::vector< UnsignedShort > &texels )
{
	const Int left = ( std::max )( x0 - 5, 0 ), bottom = ( std::max )( y0 - 5, 0 );
	const Int width = ( std::min )( x1 + 5, shared.width ) - left, height = ( std::min )( y1 + 5, shared.height ) - bottom;
	const float unit = MAP_HEIGHT_SCALE;
	std::vector< float > ground( (size_t)width * height ), once, twice;
	for( Int y = 0; y < height; ++y )
		for( Int x = 0; x < width; ++x )
			ground[ (size_t)y * width + x ] = (float)samples[ (size_t)( bottom + y ) * shared.width + left + x ] * unit - shared.middle;
	smooth( ground, once, width, height );		// the height the waves go by
	smooth( once, twice, width, height );			// and the slope
	texels.resize( (size_t)( x1 - x0 ) * ( y1 - y0 ) * 4 );
	UnsignedShort *texel = texels.data();
	for( Int y = y0; y < y1; ++y )
		for( Int x = x0; x < x1; ++x, texel += 4 )
		{
			const size_t i = (size_t)( y - bottom ) * width + ( x - left );
			const float gx = x > 0 && x < shared.width - 1 ? ( twice[ i + 1 ] - twice[ i - 1 ] ) / ( 2.0f * MAP_XY_FACTOR ) : 0.0f;
			const float gy = y > 0 && y < shared.height - 1 ? ( twice[ i + width ] - twice[ i - width ] ) / ( 2.0f * MAP_XY_FACTOR ) : 0.0f;
			const float slope = sqrtf( gx * gx + gy * gy );
			texel[ 0 ] = half( once[ i ] );
			texel[ 1 ] = half( 1.0f / ( std::max )( slope, 0.05f ) );
			texel[ 2 ] = half( gx );
			texel[ 3 ] = half( gy );
		}
}

/// the lowest and the highest ground of one square
void measure( const HeightSampleType *samples, Int i, Int j )
{
	HeightSampleType low = 0xFFFF, high = 0;
	for( Int y = j * SIDE; y <= ( j + 1 ) * SIDE; ++y )
		for( Int x = i * SIDE; x <= ( i + 1 ) * SIDE; ++x )
		{
			const HeightSampleType h = samples[ (size_t)y * shared.width + x ];
			low = ( std::min )( low, h );
			high = ( std::max )( high, h );
		}
	Range &range = shared.ranges[ (size_t)j * shared.across + i ];
	range.low = low * MAP_HEIGHT_SCALE;
	range.high = high * MAP_HEIGHT_SCALE;
}

/// once a map: the ground for the card, and what the processor needs to pick the squares with a shore in them
Bool makeGround( ID3D11DeviceContext *context, WorldHeightMap *map )
{
	const HeightSampleType *samples = map->getDataPtr();
	if( shared.groundTried && shared.map == map && shared.samples == samples && shared.width == map->getXExtent() && shared.height == map->getYExtent() )
		return shared.shape != nullptr;
	releaseGround();
	shared.map = map;
	shared.samples = samples;
	shared.groundTried = true;
	shared.width = map->getXExtent();
	shared.height = map->getYExtent();
	shared.border = map->getBorderSize();
	shared.middle = wish.sea;
	const Int width = shared.width, height = shared.height;
	if( samples == NULL || width < CORNERS || height < CORNERS || width > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION || height > D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION )
		return FALSE;
	std::vector< UnsignedShort > texels;
	workOut( samples, 0, 0, width, height, texels );
	shared.heights = makeTexture( context, width, height, DXGI_FORMAT_R16_UNORM, samples, width * sizeof( HeightSampleType ), FALSE );
	shared.shape = shared.heights != nullptr ? makeTexture( context, width, height, DXGI_FORMAT_R16G16B16A16_FLOAT, texels.data(), width * 8, TRUE ) : nullptr;
	if( shared.shape == nullptr )
	{
		drop( shared.heights );
		DEBUG_LOG( ( "SHORE SURF: no room for the ground, %dx%d\n", width, height ) );
		return FALSE;
	}

	shared.across = ( width - 1 ) / SIDE;
	shared.up = ( height - 1 ) / SIDE;
	shared.ranges.resize( (size_t)shared.across * shared.up );
	for( Int j = 0; j < shared.up; ++j )
		for( Int i = 0; i < shared.across; ++i )
			measure( samples, i, j );
	DEBUG_LOG( ( "SHORE SURF: the ground is on the card, %dx%d, the sea \"%s\" at %.1f\n", width, height, wish.area.str(), wish.sea ) );
	return TRUE;
}

void send( ID3D11DeviceContext *context, ID3D11ShaderResourceView *view, const D3D11_BOX &box, const void *texels, UINT pitch )
{
	ID3D11Resource *texture = nullptr;
	view->GetResource( &texture );
	context->UpdateSubresource( texture, 0, &box, texels, pitch, 0 );
	texture->Release();
}

/// where the ground changed, the card gets it anew: one place a picture, so ten buildings at once are no hitch either
void mendGround( ID3D11DeviceContext *context, const HeightSampleType *samples )
{
	if( shared.patches.empty() )
		return;
	const Patch patch = shared.patches.back();
	shared.patches.pop_back();
	const Int x0 = ( std::max )( patch.x0 - 5, 0 ), y0 = ( std::max )( patch.y0 - 5, 0 );
	const Int x1 = ( std::min )( patch.x1 + 6, shared.width ), y1 = ( std::min )( patch.y1 + 6, shared.height );
	std::vector< UnsignedShort > texels;
	workOut( samples, x0, y0, x1, y1, texels );
	const D3D11_BOX box = { (UINT)x0, (UINT)y0, 0, (UINT)x1, (UINT)y1, 1 };
	send( context, shared.heights, box, samples + (size_t)y0 * shared.width + x0, shared.width * sizeof( HeightSampleType ) );
	send( context, shared.shape, box, texels.data(), ( x1 - x0 ) * 8 );
	context->GenerateMips( shared.shape );
	// a sample on the line between two squares belongs to both
	for( Int j = ( std::max )( patch.y0 - 1, 0 ) / SIDE; j <= patch.y1 / SIDE && j < shared.up; ++j )
		for( Int i = ( std::max )( patch.x0 - 1, 0 ) / SIDE; i <= patch.x1 / SIDE && i < shared.across; ++i )
			measure( samples, i, j );
}

/// the squares of the ground as the picking needs them
struct Field
{
	const Range *ranges;
	Int across, up;
	float x, y;					// the world's place of the first one's corner
};

/** The squares that have a shore in them and that the camera can see, each as column | row << 16.  viewProjection: a row vector
	* times it is the place on the screen.  First the ground the view can hold - where the rays of its corners meet the sea - then,
	* of the squares in that, the heights, then the view's four sides. */
void pick( const Field &field, const float *viewProjection, float sea, float out, float reach, std::vector< unsigned > &seen )
{
	seen.clear();
	// as heights: a beach climbs some 0.25 a unit
	const float low = sea - out * 0.30f, high = sea + reach * 0.40f;
	float worldFromClip[ 16 ];
	if( !HazardCloud::inverse( viewProjection, worldFromClip ) )
		return;
	float minX = 1.0e30f, minY = 1.0e30f, maxX = -1.0e30f, maxY = -1.0e30f;
	for( int corner = 0; corner < 4; ++corner )
	{
		const float cx = corner & 1 ? 1.0f : -1.0f, cy = corner & 2 ? 1.0f : -1.0f;
		float ends[ 2 ][ 3 ];
		for( int end = 0; end < 2; ++end )
		{
			float p[ 4 ];
			for( int column = 0; column < 4; ++column )
				p[ column ] = cx * worldFromClip[ column ] + cy * worldFromClip[ 4 + column ] + (float)end * worldFromClip[ 8 + column ] + worldFromClip[ 12 + column ];
			const float w = fabsf( p[ 3 ] ) < 1.0e-12f ? 1.0e-12f : p[ 3 ];
			for( int k = 0; k < 3; ++k )
				ends[ end ][ k ] = p[ k ] / w;
		}
		const float levels[ 2 ] = { low, high };
		for( int l = 0; l < 2; ++l )
		{
			const float fall = ends[ 1 ][ 2 ] - ends[ 0 ][ 2 ];
			float t = fabsf( fall ) < 1.0e-6f ? 1.0f : ( levels[ l ] - ends[ 0 ][ 2 ] ) / fall;
			t = t < 0.0f || t > 1.0f ? 1.0f : t;
			const float x = ends[ 0 ][ 0 ] + ( ends[ 1 ][ 0 ] - ends[ 0 ][ 0 ] ) * t, y = ends[ 0 ][ 1 ] + ( ends[ 1 ][ 1 ] - ends[ 0 ][ 1 ] ) * t;
			minX = ( std::min )( minX, x );
			maxX = ( std::max )( maxX, x );
			minY = ( std::min )( minY, y );
			maxY = ( std::max )( maxY, y );
		}
	}
	const float side = SIDE * MAP_XY_FACTOR;
	const Int i0 = (Int)floorf( ( std::min )( ( std::max )( ( minX - field.x ) / side, 0.0f ), (float)field.across ) );
	const Int j0 = (Int)floorf( ( std::min )( ( std::max )( ( minY - field.y ) / side, 0.0f ), (float)field.up ) );
	const Int i1 = (Int)ceilf( ( std::min )( ( std::max )( ( maxX - field.x ) / side, 0.0f ), (float)field.across ) );
	const Int j1 = (Int)ceilf( ( std::min )( ( std::max )( ( maxY - field.y ) / side, 0.0f ), (float)field.up ) );

	// left, right, bottom, top: inside where a x + b y + c z + d >= 0
	float planes[ 4 ][ 4 ];
	for( int p = 0; p < 4; ++p )
		for( int row = 0; row < 4; ++row )
			planes[ p ][ row ] = viewProjection[ row * 4 + 3 ] + ( p & 1 ? -1.0f : 1.0f ) * viewProjection[ row * 4 + ( p >> 1 ) ];
	const float middleZ = 0.5f * ( low + high ), halfZ = 0.5f * ( high - low ), half = 0.5f * side;
	float grown[ 4 ];
	for( int p = 0; p < 4; ++p )
		grown[ p ] = planes[ p ][ 2 ] * middleZ + planes[ p ][ 3 ] + ( fabsf( planes[ p ][ 0 ] ) + fabsf( planes[ p ][ 1 ] ) ) * half + fabsf( planes[ p ][ 2 ] ) * halfZ;
	for( Int j = j0; j < j1; ++j )
	{
		const Range *row = field.ranges + (size_t)j * field.across;
		const float y = field.y + ( j + 0.5f ) * side;
		for( Int i = i0; i < i1; ++i )
		{
			if( row[ i ].low > high || row[ i ].high < low )
				continue;
			const float x = field.x + ( i + 0.5f ) * side;
			Bool inside = TRUE;
			for( int p = 0; p < 4 && inside; ++p )
				inside = planes[ p ][ 0 ] * x + planes[ p ][ 1 ] * y + grown[ p ] >= 0.0f;
			if( inside )
				seen.push_back( (unsigned)i | (unsigned)j << 16 );
		}
	}
}

Bool supported( DX11DeviceClass *device )
{
	return Direct3D11_Present_Is_Enabled() && Direct3D11_Backend() && device && device->Get_Device()
		&& device->Get_Device()->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_0;
}

/// white in the light of the map, as bright as the ground takes it and without its colour (as the Olympia's wake, wake2)
float brightness()
{
	Real r = TheGlobalData->m_terrainAmbient[ 0 ].red, g = TheGlobalData->m_terrainAmbient[ 0 ].green, b = TheGlobalData->m_terrainAmbient[ 0 ].blue;
	for( Int i = 0; i < TheGlobalData->m_numGlobalLights; ++i )
	{
		const Real down = -TheGlobalData->m_terrainLightPos[ i ].z;
		if( down <= 0.0f )
			continue;
		r += down * TheGlobalData->m_terrainDiffuse[ i ].red;
		g += down * TheGlobalData->m_terrainDiffuse[ i ].green;
		b += down * TheGlobalData->m_terrainDiffuse[ i ].blue;
	}
	return ( std::min )( ( std::max )( 0.30f * r + 0.59f * g + 0.11f * b, 0.3f ), 1.0f );
}

}	// namespace

void W3DShoreSurf_Forget( void )
{
	wish = Wish();
	releaseGround();
	releasePicture();
}

void W3DShoreSurf_Release( void )
{
	releaseShared();
}

void W3DShoreSurf_GroundChanged( Int x, Int y )
{
	// before the card has the ground there is nothing to mend: it gets it as it is then
	if( shared.shape == nullptr || x < 0 || y < 0 || x >= shared.width || y >= shared.height )
		return;
	// a building's samples come one by one, and make one patch
	for( size_t i = 0; i < shared.patches.size(); ++i )
	{
		Patch &patch = shared.patches[ i ];
		if( x < patch.x0 - 4 || x > patch.x1 + 4 || y < patch.y0 - 4 || y > patch.y1 + 4 )
			continue;
		patch.x0 = ( std::min )( patch.x0, x );
		patch.y0 = ( std::min )( patch.y0, y );
		patch.x1 = ( std::max )( patch.x1, x );
		patch.y1 = ( std::max )( patch.y1, y );
		return;
	}
	if( shared.patches.size() >= 256 )
	{
		releaseGround();		// nobody has drawn for a long time (the Modern water): all of it anew when it comes to that
		return;
	}
	const Patch patch = { x, y, x, y };
	shared.patches.push_back( patch );
}

void W3DShoreSurf_Render( RenderInfoClass &rinfo )
{
	// never in a reflection, and a map without waves pays nothing but this line
	if( !wish.on || !wish.seaKnown || ShaderClass::Is_Backface_Culling_Inverted() || TheTerrainRenderObject == NULL || TheGlobalData == NULL )
		return;
	WorldHeightMap *map = TheTerrainRenderObject->getMap();
	DX11DeviceClass *device = Direct3D11_Device();
	DX11BackendClass *backend = Direct3D11_Backend();
	if( map == NULL || !supported( device ) )
	{
		if( shared.device )
			releaseShared();
		return;
	}
	ID3D11DeviceContext *context = device->Get_Context();
	ID3D11RenderTargetView *scene = backend->Scene_Target();		// NULL: a mirror's or the sun's own target is bound
	if( scene == NULL || !makeShared( backend, device->Get_Device(), context ) || !makePicture( context ) || !makeGround( context, map ) )
		return;
	mendGround( context, map->getDataPtr() );

	// the camera as the scene is drawn from it (DX11ReachOverlay.cpp)
	Matrix4x4 projection;
	rinfo.Camera.Get_D3D_Projection_Matrix( &projection );
	Matrix3D view;
	rinfo.Camera.Get_View_Matrix( &view );
	const Matrix4x4 d3dProjection = projection.Transpose();
	const Matrix4x4 d3dView = Matrix4x4( view ).Transpose();
	float viewRows[ 16 ], projectionRows[ 16 ];
	memcpy( viewRows, &d3dView, sizeof( viewRows ) );
	memcpy( projectionRows, &d3dProjection, sizeof( projectionRows ) );

	static Constants constants;
	HazardCloud::multiply( viewRows, projectionRows, constants.ViewProjection );
	const Field field = { &shared.ranges[ 0 ], shared.across, shared.up, -(float)shared.border * MAP_XY_FACTOR, -(float)shared.border * MAP_XY_FACTOR };
	pick( field, constants.ViewProjection, wish.sea, SurfLook::Out, wish.reach, shared.seen );
	if( shared.seen.empty() )
		return;

	const Vector3 eye = rinfo.Camera.Get_Position();
	constants.Eye[ 0 ] = eye.X;
	constants.Eye[ 1 ] = eye.Y;
	constants.Eye[ 2 ] = eye.Z;
	constants.Eye[ 3 ] = wish.strength;
	constants.Ground[ 0 ] = field.x;
	constants.Ground[ 1 ] = field.y;
	constants.Ground[ 2 ] = 1.0f / shared.width;
	constants.Ground[ 3 ] = 1.0f / shared.height;
	const Coord3D &light = TheGlobalData->m_terrainLightPos[ 0 ];
	const float flat = sqrtf( light.x * light.x + light.y * light.y );
	constants.Scale[ 0 ] = 1.0f / MAP_XY_FACTOR;
	constants.Scale[ 1 ] = 65535.0f * MAP_HEIGHT_SCALE;
	constants.Scale[ 2 ] = flat > 0.001f ? light.x / flat : 0.0f;
	constants.Scale[ 3 ] = flat > 0.001f ? light.y / flat : 0.0f;
	// the picture's clock, not the logic's: only looks hang on it.  Whole milliseconds, so it is as smooth after ten hours
	const unsigned now = WW3D::Get_Sync_Time(), beat = (unsigned)( wish.beat * 1000.0f );
	constants.Sea[ 0 ] = wish.sea;
	constants.Sea[ 1 ] = shared.middle;
	constants.Sea[ 2 ] = (float)( now % beat ) * 0.001f;
	constants.Sea[ 3 ] = (float)( now / beat + 16u );
	constants.Light[ 0 ] = constants.Light[ 1 ] = constants.Light[ 2 ] = brightness();
	constants.Light[ 3 ] = (float)( now % 5984u ) * ( 6.2831853f / 5984.0f );
	constants.Beat[ 0 ] = beat * 0.001f;
	constants.Beat[ 1 ] = SurfLook::Out;
	constants.Beat[ 2 ] = SurfLook::Speed;
	constants.Beat[ 3 ] = wish.reach;
	constants.Swell[ 0 ] = SurfLook::LeastShore;
	constants.Swell[ 1 ] = SurfLook::MostShore;
	constants.Swell[ 2 ] = SurfLook::Patchy;
	constants.Swell[ 3 ] = SurfLook::Uneven;
	constants.Foam[ 0 ] = SurfLook::EdgeFoam;
	constants.Foam[ 1 ] = SurfLook::LaceFoam;
	constants.Foam[ 2 ] = SurfLook::Sheet;
	constants.Foam[ 3 ] = SurfLook::WetSand;

	// the fog of war's picture and where it lies on the world (ShroudTextureShader::set)
	ID3D11ShaderResourceView *fog = shared.white;
	constants.Fog[ 0 ] = constants.Fog[ 1 ] = 0.0f;
	constants.Fog[ 2 ] = constants.Fog[ 3 ] = 0.5f;
	W3DShroud *shroud = TheTerrainRenderObject->getShroud();
	if( shroud != NULL && shroud->getShroudTexture() != NULL )
	{
		ID3D11ShaderResourceView *kept = Direct3D11_Kept_View( shroud->getShroudTexture()->Peek_D3D_Base_Texture() );
		if( kept != NULL )
		{
			fog = kept;
			const float w = 1.0f / ( shroud->getCellWidth() * shroud->getTextureWidth() ), h = 1.0f / ( shroud->getCellHeight() * shroud->getTextureHeight() );
			constants.Fog[ 0 ] = w;
			constants.Fog[ 1 ] = h;
			constants.Fog[ 2 ] = ( shroud->getCellWidth() - shroud->getDrawOriginX() ) * w;
			constants.Fog[ 3 ] = ( shroud->getCellHeight() - shroud->getDrawOriginY() ) * h;
		}
	}

	// the viewport is the scene's own, as the sea before it left it
	context->OMSetRenderTargets( 1, &scene, backend->Scene_Depth_Target() );
	context->OMSetBlendState( shared.blend, nullptr, 0xffffffff );
	context->OMSetDepthStencilState( shared.depth, 0 );
	context->RSSetState( shared.rasterizer );
	context->IASetInputLayout( nullptr );
	context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
	context->IASetIndexBuffer( shared.indices, DXGI_FORMAT_R16_UINT, 0 );
	context->VSSetShader( shared.vertex, nullptr, 0 );
	context->PSSetShader( shared.pixel, nullptr, 0 );
	context->VSSetConstantBuffers( 0, 1, &shared.constants );
	context->PSSetConstantBuffers( 0, 1, &shared.constants );
	ID3D11SamplerState *const samplers[ 2 ] = { shared.wrap, shared.edge };
	context->VSSetSamplers( 0, 2, samplers );
	context->PSSetSamplers( 0, 2, samplers );
	ID3D11ShaderResourceView *const views[ 4 ] = { shared.heights, shared.shape, shared.picture, fog };
	context->VSSetShaderResources( 0, 3, views );
	context->PSSetShaderResources( 0, 4, views );

	for( size_t start = 0; start < shared.seen.size(); start += SQUARES_PER_DRAW )
	{
		const unsigned count = (unsigned)( std::min )( shared.seen.size() - start, (size_t)SQUARES_PER_DRAW );
		for( unsigned i = 0; i < count; ++i )
		{
			const unsigned square = shared.seen[ start + i ];
			constants.Squares[ i >> 1 ][ ( i & 1 ) * 2 ] = (float)( ( square & 0xFFFFu ) * SIDE );
			constants.Squares[ i >> 1 ][ ( i & 1 ) * 2 + 1 ] = (float)( ( square >> 16 ) * SIDE );
		}
		D3D11_MAPPED_SUBRESOURCE mapped;
		if( FAILED( context->Map( shared.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ) )
			break;
		memcpy( mapped.pData, &constants, offsetof( Constants, Squares ) + ( ( count + 1 ) >> 1 ) * sizeof( constants.Squares[ 0 ] ) );
		context->Unmap( shared.constants, 0 );
		context->DrawIndexedInstanced( SIDE * SIDE * 6, count, 0, 0, 0 );
	}

	ID3D11ShaderResourceView *const none[ 4 ] = {};
	context->VSSetShaderResources( 0, 3, none );
	context->PSSetShaderResources( 0, 4, none );
	backend->Forget_Bindings();
	static Bool logged = false;
	if( !logged )
	{
		logged = true;
		DEBUG_LOG( ( "SHORE SURF: drawn, %u squares of %u\n", (unsigned)shared.seen.size(), (unsigned)shared.ranges.size() ) );
	}
}

#else

void W3DShoreSurf_Forget( void ) { wish = Wish(); }
void W3DShoreSurf_Release( void ) {}
void W3DShoreSurf_GroundChanged( Int, Int ) {}
void W3DShoreSurf_Render( RenderInfoClass & ) {}

#endif // _WIN32
