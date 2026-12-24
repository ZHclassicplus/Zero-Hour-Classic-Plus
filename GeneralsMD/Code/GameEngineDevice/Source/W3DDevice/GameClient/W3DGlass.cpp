// (2026-12-04) Frosted Glass (GameClient/GlassPanel.h) drawn on Direct3D 11.
// Distributed under the repository's GPL-3.0 terms; see LICENSE.md.
// Added for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)
//
// The bar is drawn after the world (Direct3D11_Finish_Scene took the frame to the swap chain), so what is
// under a piece of the bar is already in the render target when the piece is drawn.  The first panel of a
// frame copies the target (CopyResource, or a resolve when it is multisampled) and makes a half size,
// blurred copy of it in three passes (down, across, down the screen).  A panel is then one full screen
// triangle scissored to its own rectangle: the program works out, for each pixel, how far it is from the
// panel's edge (the rounded rectangles melted together), and from that the bend near the edge, the frost,
// the tint, the light on the edge, the shadow under it and the gold line, and blends the result over the
// target premultiplied.  The same numbers as the pictures (lg.glass_pass in the design scripts).
//
// It binds on the context behind the backend's back, as the reach overlay does: the targets, viewport and
// scissor go back as they were, and Forget_Bindings makes the backend bind everything else again.

#include "W3DDevice/GameClient/W3DGlass.h"

#include "Common/Debug.h"
#include "GameClient/GlassPanel.h"
#include "WW3D2/render2d.h"
#include "WW3D2/ww3d.h"

#include <cmath>
#include <vector>

namespace
{
	struct KeptGlass			// (G269)
	{
		GlassPanel panel;
		IRegion2D clip;
		Bool clipped;
	};
	std::vector< KeptGlass > s_keptGlass, s_keptGlassBefore;
	UnsignedInt s_keptTurn = 0;			///< (G435) how often a row was begun
}
UnsignedInt TheGlassRows = 0, TheGlassRowPanels = 0, TheGlassRowCopies = 0;			///< (G435) for a test run's log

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

// Laid out as the programs' constant buffer: float4s only.
struct Constants
{
	float Target[ 4 ];			// target width, height, 1 / width, 1 / height
	float Params[ 4 ];			// shapes, melt (px), unit (px), mode (0: a copy and its frost texture, 1: a copy frosted here)
	float Tint[ 4 ];				// rgb, alpha
	float Look0[ 4 ];				// saturation, gain, lift, band (px)
	float Look1[ 4 ];				// bend (bands), dispersion, tint kept on the edge, inner glow
	float Look2[ 4 ];				// spec, spec2, spec0, rim width (px)
	float Look3[ 4 ];				// shadow, shadow drop (px), shadow sigma (px), contour
	float Look4[ 4 ];				// bevel light, bevel shade, edge blur (px), frost (mode 0: the frost texture's share; 1: radius px)
	float Outline[ 4 ];			// rgb, width (px); 0 none
	float Gold[ 4 ];				// on, top, bottom, 0
	float Box[ GLASS_SHAPE_LIMIT ][ 4 ];				// x0, y0, x1, y1 (target pixels)
	float Radius[ GLASS_SHAPE_LIMIT / 4 ][ 4 ];	// four radii to a row
	float LightBox[ GLASS_LIGHT_LIMIT ][ 4 ];		// the lamp
	float LightColour[ GLASS_LIGHT_LIMIT ][ 4 ];	// rgb, reach (px)
	float LightAmount[ GLASS_LIGHT_LIMIT ][ 4 ];	// inside, rim, radius, on
	float Blur[ 4 ];				// the blur passes: texel step x, y; sigma in texels; texels between taps
	float Look5[ 4 ];				// how much of its own shadow darkens its middle, the bright guard; (G10) the frost's fade, the dark layer's fade (px)
	float Colour[ 4 ];			// (G4) the bar's own glass colour: rgb, how much (0 none)
	float Look6[ 4 ];				// (G4) how far in from the edge the colour comes to its full (px); (G10) how far in the frost and the
													// dark layer start (px, 0: round 6's own rule), their corners' least radius (px)
};

const char *const ConstantsSource = R"HLSL(
cbuffer Glass : register(b0)
{
    float4 Target;
    float4 Params;
    float4 Tint;
    float4 Look0;
    float4 Look1;
    float4 Look2;
    float4 Look3;
    float4 Look4;
    float4 Outline;
    float4 Gold;
    float4 Box[16];
    float4 Radius[4];
    float4 LightBox[2];
    float4 LightColour[2];
    float4 LightAmount[2];
    float4 Blur;
    float4 Look5;
    float4 Colour;
    float4 Look6;
};
)HLSL";

// The glass (round 6's lg6.glass_pass_lens): the middle frosted, the rounded edge clear and bending the
// picture behind it in from outside along a quarter circle's sag, the colours a little apart there; the
// middle shows the ground darkened by the panel's own shadow, the edge mostly the ground itself.
const char *const GlassSource = R"HLSL(
Texture2D Sharp : register(t0);
Texture2D Frost : register(t1);
SamplerState Mirror : register(s0);

float roundBox(float2 p, float4 b, float r)
{
    float2 c = (b.xy + b.zw) * 0.5;
    float2 h = (b.zw - b.xy) * 0.5;
    r = min(r, min(h.x, h.y));
    float2 q = abs(p - c) - (h - r);
    return length(max(q, 0)) + min(max(q.x, q.y), 0) - r;
}

float meltMin(float a, float b, float k)
{
    float h = saturate(0.5 + 0.5 * (b - a) / k);
    return lerp(b, a, h) - k * h * (1 - h);
}

float panel(float2 p)
{
    uint count = (uint)Params.x;
    float k = Params.y;
    float d = 1.0e6;
    [loop] for (uint i = 0; i < 16; ++i)
    {
        if (i >= count) break;
        float e = roundBox(p, Box[i], Radius[i >> 2][i & 3]);
        d = (i == 0) ? e : (k > 0 ? meltMin(d, e, k) : min(d, e));
    }
    return d;
}

// (G10) where the frost or the dark layer stops: t in from the glass's edge, its corners never sharper than rmin even
// deep inside (the glass's own distance turns square deeper in than its corners' radius), each shape's edge joined to
// the next one's by the same melt as the shapes themselves, so a thin part (the money's crest) gets its share too;
// (G10c) never more than 0.6 of a shape's half thickness in, so however wide the edge is set, the glass keeps its middle
float fillAt(float2 p, float t, float rmin)
{
    uint count = (uint)Params.x;
    float k = Params.y;
    float d = 1.0e6;
    [loop] for (uint i = 0; i < 16; ++i)
    {
        if (i >= count) break;
        float4 b = Box[i];
        float2 h = (b.zw - b.xy) * 0.5;
        float m = min(h.x, h.y);
        float ti = min(t, 0.6 * m);
        float r = max(Radius[i >> 2][i & 3], ti + rmin);
        float e = roundBox(p, b, min(r, m)) + ti;
        d = (i == 0) ? e : (k > 0 ? meltMin(d, e, k) : min(d, e));
    }
    return d;
}

float3 sharpAt(float2 uv)
{
    return Sharp.SampleLevel(Mirror, uv, 0).rgb;
}

// the frosted middle: the copy's blurred twin (mode 0), or a ring of taps round the point (mode 1)
float3 frostAt(float2 uv)
{
    float3 c;
    if (Params.w < 0.5)
    {
        c = lerp(sharpAt(uv), Frost.SampleLevel(Mirror, uv, 0).rgb, Look4.w);
    }
    else
    {
        float2 r = Look4.w * Target.zw;
        float2 q = r * 0.7071;
        c = sharpAt(uv) * 0.2;
        c += (sharpAt(uv + float2(r.x, 0)) + sharpAt(uv - float2(r.x, 0)) + sharpAt(uv + float2(0, r.y)) + sharpAt(uv - float2(0, r.y))) * 0.1;
        c += (sharpAt(uv + q) + sharpAt(uv - q) + sharpAt(uv + float2(q.x, -q.y)) + sharpAt(uv + float2(-q.x, q.y))) * 0.1;
    }
    return c;
}

// the clear rounded edge: barely blurred
float3 clearAt(float2 uv)
{
    float2 r = Look4.z * 0.7071 * Target.zw;
    return (sharpAt(uv + r) + sharpAt(uv - r) + sharpAt(uv + float2(r.x, -r.y)) + sharpAt(uv + float2(-r.x, r.y))) * 0.25;
}

// the panel's own drop shadow at q: a blurred step, the gaussian's integral as a logistic curve
float shadeAt(float2 q)
{
    if (Look3.x <= 0)
        return 0;
    float s = panel(q - float2(0, Look3.y));
    return Look3.x / (1 + exp(clamp(1.702 * s / max(Look3.z, 1), -30, 30)));
}

float4 main(float4 position : SV_Position) : SV_Target
{
    float2 p = position.xy;
    float d = panel(p);
    float unit = Params.z;
    float cover = saturate(0.5 - d);

    // outside: only the shadow and the faint contour, never the glass
    float outside = 0;
    if (cover < 1)
    {
        outside = shadeAt(p);
        if (Look3.w > 0)
        {
            float c = (d - 0.7 * unit) / (0.6 * unit);
            outside = 1 - (1 - outside) * (1 - Look3.w * exp(-c * c));
        }
        outside *= 1 - cover;
    }
    if (cover <= 0)
    {
        if (outside <= 0.002)
            discard;
        return float4(0, 0, 0, outside);
    }

    // the rounded edge: u is 0 where it starts, 1 on the edge itself; the thin rim's light
    float band = max(Look0.w, 1);
    float u = saturate(1 + d / band);
    float rw = max(Look2.w, 0.5);
    float rr = (d + 0.9 * rw) / rw;

    // which way is out: the distance's slope, by its neighbours.  (G433) Only where something turns by it, on the rounded
    // edge and under the rim's light: deep inside nothing does, and there it was four more walks over the shapes a pixel
    float2 n = float2(0, -1);
    [branch] if (u > 0 || rr > -4)
    {
        float gx = panel(p + float2(1, 0)) - panel(p - float2(1, 0));
        float gy = panel(p + float2(0, 1)) - panel(p - float2(0, 1));
        float nl = length(float2(gx, gy));
        if (nl > 1.0e-5)
            n = float2(gx, gy) / nl;
    }
    float uu = u * 0.985;
    float off = band * Look1.x * (1 - sqrt(saturate(1 - uu * uu)));
    float2 uv = p * Target.zw;
    float w = saturate((u - 0.04) / 0.86);
    w = w * w * (3 - 2 * w);
    float shade = 0;
    [branch] if (Look6.z <= 0)		// (G433) with a dark layer of its own (below) nobody asks for this one
        shade = shadeAt(p + n * off) * Look5.x;

    // (G10) The frost reaches out toward the edge as Frost goes up, fading, its corners round; the dark layer one
    // piece with round corners that follows the glass's own outline (the money's crest too) a little in from its edge -
    // each from its own rounded edge (fillAt), never from the depth, which turns square deep inside and leaves a thin part
    // of the glass clear and light
    float darkIn = -1;
    if (Look6.y > 0)
        w = smoothstep(-Look5.z, Look5.z, fillAt(p, Look6.y, Look6.w));
    if (Look6.z > 0)
    {
        darkIn = 1 - smoothstep(-Look5.w, Look5.w, fillAt(p, Look6.z, Look6.w));
        shade = Look3.x * Look5.x * darkIn;
    }

    float3 colour;
    if (off < 0.05)
    {
        colour = frostAt(uv) * (1 - shade);
        if (w > 0.001)
            colour = lerp(colour, clearAt(uv) * (1 - 0.35 * shade), w);
    }
    else
    {
        float2 shift = n * off * Target.zw;
        float2 ur = uv + shift * (1 + Look1.y);
        float2 ug = uv + shift;
        float2 ub = uv + shift * (1 - Look1.y);
        colour = float3(frostAt(ur).r, frostAt(ug).g, frostAt(ub).b) * (1 - shade);
        if (w > 0.001)
        {
            float3 clear = float3(clearAt(ur).r, clearAt(ug).g, clearAt(ub).b) * (1 - 0.35 * shade);
            colour = lerp(colour, clear, w);
        }
    }

    // (19:38) with less of the dark layer, very bright ground behind the glass toned down a little so pale writing reads
    if (Look5.y > 0)
    {
        float bright = dot(colour, float3(0.2126, 0.7152, 0.0722));
        colour *= 1 - Look5.y * smoothstep(0.60, 1.00, bright);
    }

    // the glass's tint, thinner toward the edge; its colour
    float ta = darkIn >= 0 ? Tint.a * lerp(Look1.z, 1, darkIn) : Tint.a * (1 - (1 - Look1.z) * u * u);
    float3 ground = colour;
    colour = colour * (1 - ta) + Tint.rgb * ta;
    float grey = dot(colour, float3(0.299, 0.587, 0.114));
    colour = grey + (colour - grey) * Look0.x;
    colour = colour * Look0.y + Look0.z;

    // (G4) the bar's own glass colour: its tinted layer takes it, fully some way in from the edge and fading back to the
    // look's own tint out at the edge; the ground behind keeps the look's colour (Grey's none), the colour stays as picked
    if (Colour.w > 0)
    {
        float luma = dot(ground, float3(0.299, 0.587, 0.114));
        float3 tinted = ((luma + (ground - luma) * Look0.x) * (1 - ta) + Colour.rgb * ta) * Look0.y + Look0.z;
        float t = darkIn >= 0 ? darkIn : saturate(-d / max(Look6.x, 1));
        colour = lerp(colour, tinted, Colour.w * t * (2 - t));
    }

    // the light from the top left: a thin rim, the rounded edge lit toward it and shaded away from it
    float facing = dot(n, float2(-0.42, -0.91));
    float toward = saturate(facing);
    float away = saturate(-facing);
    float rim = exp(-rr * rr);
    float inside = d < 0 ? 1 : 0;
    float lit = rim * (Look2.x * pow(max(toward, 1.0e-6), 1.6) + Look2.y * pow(max(away, 1.0e-6), 1.6) + Look2.z);
    lit += Look4.x * pow(max(u, 1.0e-6), 2.2) * toward * inside;
    float e = -d / (band * 0.9);
    lit += exp(-e * e) * Look1.w;
    colour += lit;
    colour *= 1 - Look4.y * u * u * away * inside;
    colour = saturate(colour);

    // an alarm's light, spread a little into the glass and caught by the edge near it
    [unroll] for (uint l = 0; l < 2; ++l)
    {
        if (LightAmount[l].w > 0)
        {
            float dl = max(roundBox(p, LightBox[l], LightAmount[l].z), 0);
            float reach = max(LightColour[l].w, 1);
            float g = dl / reach;
            float glow = LightAmount[l].x * exp(-g * g);
            float re = (d + 1.05 * unit) / (1.05 * unit);
            float g2 = dl / (2.4 * reach);
            float caught = LightAmount[l].y * exp(-re * re) * exp(-g2 * g2);
            float3 add = saturate(glow + caught) * LightColour[l].rgb;
            colour = 1 - (1 - colour) * (1 - add);
        }
    }

    // a thin coloured line round the edge (a power that can be bought)
    if (Outline.w > 0)
    {
        float halfWidth = 0.5 * Outline.w;
        float ring = saturate(1 - abs(d + halfWidth + 0.25) / (halfWidth + 0.5));
        colour = lerp(colour, Outline.rgb, ring);
    }

    // the mouse is over it: a thin gold line on the very edge, nothing else changes
    if (Gold.x > 0)
    {
        float ring = saturate(1 - abs(d + 0.75 * unit) / (0.62 * unit));
        float f = saturate((p.y - Gold.y) / max(Gold.z - Gold.y, 1));
        float3 gold = lerp(float3(246, 214, 130) / 255.0, float3(188, 136, 48) / 255.0, f);
        colour = lerp(colour, gold, ring);
    }

    return float4(colour * cover, cover + outside);
}
)HLSL";

// Down: a box of four bilinear taps, the copy to half its size.
const char *const DownSource = R"HLSL(
Texture2D Source : register(t0);
SamplerState Mirror : register(s0);
float4 main(float4 position : SV_Position) : SV_Target
{
    // Blur.xy is the SOURCE's texel; the half size pixel at position covers two of them across
    float2 uv = position.xy * 2 * Blur.xy;
    float3 c = Source.SampleLevel(Mirror, uv + Blur.xy * float2(-0.5, -0.5), 0).rgb
             + Source.SampleLevel(Mirror, uv + Blur.xy * float2( 0.5, -0.5), 0).rgb
             + Source.SampleLevel(Mirror, uv + Blur.xy * float2(-0.5,  0.5), 0).rgb
             + Source.SampleLevel(Mirror, uv + Blur.xy * float2( 0.5,  0.5), 0).rgb;
    return float4(c * 0.25, 1);
}
)HLSL";

// One direction of a gaussian: Blur.xy one texel's step that way, Blur.z the sigma in texels, Blur.w the
// texels between two taps (more than one for a wide frost, so thirteen taps still reach two sigmas out).
const char *const BlurSource = R"HLSL(
Texture2D Source : register(t0);
SamplerState Mirror : register(s0);
float4 main(float4 position : SV_Position) : SV_Target
{
    float2 uv = position.xy * Target.zw;
    float sigma = max(Blur.z, 0.5);
    float spread = max(Blur.w, 1);
    float3 sum = 0;
    float weight = 0;
    [unroll] for (int i = -6; i <= 6; ++i)
    {
        float x = i * spread;
        float w = exp(-0.5 * (x * x) / (sigma * sigma));
        sum += Source.SampleLevel(Mirror, uv + Blur.xy * x, 0).rgb * w;
        weight += w;
    }
    return float4(sum / weight, 1);
}
)HLSL";

struct Target
{
	ID3D11Texture2D *texture = nullptr;
	ID3D11RenderTargetView *view = nullptr;
	ID3D11ShaderResourceView *resource = nullptr;
};

void dropTarget( Target &t )
{
	drop( t.resource );
	drop( t.view );
	drop( t.texture );
}

struct Shared
{
	ID3D11Device *device = nullptr;
	Bool refused = false;
	ID3D11VertexShader *fullscreen = nullptr;
	ID3D11PixelShader *glass = nullptr;
	ID3D11PixelShader *down = nullptr;
	ID3D11PixelShader *blur = nullptr;
	ID3D11BlendState *premultiplied = nullptr;
	ID3D11BlendState *replace = nullptr;
	ID3D11RasterizerState *rasterizer = nullptr;
	ID3D11SamplerState *sampler = nullptr;
	ID3D11Buffer *constants = nullptr;
	ID3D11DeviceContext1 *offsets = nullptr;	// (G435) a part of a buffer as a program's constants, where the device can do that
	ID3D11Buffer *rows = nullptr;			// ...those of all the kept panels
	UINT rowsRoom = 0;
	Target copy;							// the target as the first slab of the frame found it: the battlefield
	Target half[ 2 ];					// ...half size and frosted: the last pass leaves it in half[ 0 ]
	Target under;							// the target as a panel lying on the interface found it, round that panel
	Target underHalf[ 2 ];		// ...half size and frosted, for a window
	UINT width = 0, height = 0;
	DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	unsigned copiedFrame = 0xFFFFFFFFu;
	Bool copied = false;
	float copiedFrost = 0.0f;	// the frost the frame's copy was blurred with, pixels
};
Shared shared;

/* (G307) Where the slabs of the last picture lay, with all that their edges and their frost reach (target pixels).  The copy of the
	 battlefield and its three passes of frost went over the whole screen, and the slabs cover a fifth of it: now they are made there, and
	 for a slab that lies somewhere else in this picture - a window opened, the bar moved - its own piece when its turn comes.  Areas that
	 touch are made as one, for one's edges must not lie in another's middle. */
std::vector< D3D11_RECT > slabAreas;			// of this picture so far
std::vector< D3D11_RECT > copiedAreas;		// what this picture's copy holds

Bool insideOneOf( const D3D11_RECT &a, const std::vector< D3D11_RECT > &areas )
{
	for( size_t i = 0; i < areas.size(); ++i )
	{
		const D3D11_RECT &b = areas[ i ];
		if( a.left >= b.left && a.top >= b.top && a.right <= b.right && a.bottom <= b.bottom )
			return true;
	}
	return false;
}

/// the areas grown together until none touches another
void joinAreas( std::vector< D3D11_RECT > &areas )
{
	for( size_t i = 0; i < areas.size(); )
	{
		Bool joined = FALSE;
		for( size_t j = i + 1; j < areas.size() && !joined; ++j )
		{
			D3D11_RECT &a = areas[ i ];
			const D3D11_RECT b = areas[ j ];
			if( a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom )
			{
				a.left = ( std::min )( a.left, b.left );
				a.top = ( std::min )( a.top, b.top );
				a.right = ( std::max )( a.right, b.right );
				a.bottom = ( std::max )( a.bottom, b.bottom );
				areas.erase( areas.begin() + j );
				joined = TRUE;
			}
		}
		i = joined ? 0 : i + 1;
	}
}

void releaseTargets()
{
	dropTarget( shared.copy );
	dropTarget( shared.half[ 0 ] );
	dropTarget( shared.half[ 1 ] );
	dropTarget( shared.under );
	dropTarget( shared.underHalf[ 0 ] );
	dropTarget( shared.underHalf[ 1 ] );
	shared.width = shared.height = 0;
	shared.format = DXGI_FORMAT_UNKNOWN;
	shared.copied = false;
}

void releaseShared()
{
	releaseTargets();
	drop( shared.fullscreen );
	drop( shared.glass );
	drop( shared.down );
	drop( shared.blur );
	drop( shared.premultiplied );
	drop( shared.replace );
	drop( shared.rasterizer );
	drop( shared.sampler );
	drop( shared.constants );
	drop( shared.offsets );
	drop( shared.rows );
	shared.rowsRoom = 0;
	shared.device = nullptr;
	shared.refused = false;
}

Bool compile( DX11BackendClass *backend, const char *body, const char *name, std::vector< unsigned char > &code )
{
	std::string source( ConstantsSource );
	source += body;
	return backend->Compile_Program( source.c_str(), name, "ps_5_0", code );
}

Bool makeShared( DX11BackendClass *backend, ID3D11Device *device )
{
	if( shared.device == device )
		return !shared.refused;
	releaseShared();
	shared.device = device;
	std::vector< unsigned char > code;
	// the hazard clouds' full screen triangle: the same text, so the same program in the cache
	Bool made = backend->Compile_Program( HazardCloud::vertexShader(), "glass fullscreen", "vs_5_0", code )
		&& SUCCEEDED( device->CreateVertexShader( code.data(), code.size(), nullptr, &shared.fullscreen ) );
	made = made && compile( backend, GlassSource, "frosted glass 6", code )
		&& SUCCEEDED( device->CreatePixelShader( code.data(), code.size(), nullptr, &shared.glass ) );
	made = made && compile( backend, DownSource, "frosted glass down 6", code )
		&& SUCCEEDED( device->CreatePixelShader( code.data(), code.size(), nullptr, &shared.down ) );
	made = made && compile( backend, BlurSource, "frosted glass blur 6", code )
		&& SUCCEEDED( device->CreatePixelShader( code.data(), code.size(), nullptr, &shared.blur ) );
	if( !made )
		DEBUG_LOG( ( "FROSTED GLASS: the Direct3D 11 program did not compile: %s\n", backend->First_Compiler_Error() ) );

	// premultiplied over the target, its alpha left alone
	D3D11_BLEND_DESC blend = {};
	D3D11_RENDER_TARGET_BLEND_DESC &over = blend.RenderTarget[ 0 ];
	over.BlendEnable = TRUE;
	over.SrcBlend = D3D11_BLEND_ONE;
	over.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
	over.BlendOp = over.BlendOpAlpha = D3D11_BLEND_OP_ADD;
	over.SrcBlendAlpha = D3D11_BLEND_ZERO;
	over.DestBlendAlpha = D3D11_BLEND_ONE;
	over.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
	made = made && SUCCEEDED( device->CreateBlendState( &blend, &shared.premultiplied ) );

	D3D11_BLEND_DESC plain = {};
	plain.RenderTarget[ 0 ].BlendEnable = FALSE;
	plain.RenderTarget[ 0 ].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
	made = made && SUCCEEDED( device->CreateBlendState( &plain, &shared.replace ) );

	D3D11_RASTERIZER_DESC rasterizer = {};
	rasterizer.FillMode = D3D11_FILL_SOLID;
	rasterizer.CullMode = D3D11_CULL_NONE;
	rasterizer.DepthClipEnable = TRUE;
	rasterizer.ScissorEnable = TRUE;
	made = made && SUCCEEDED( device->CreateRasterizerState( &rasterizer, &shared.rasterizer ) );

	// (round 6) what the bent edge fetches from past the screen's edge is mirrored back in
	D3D11_SAMPLER_DESC sampler = {};
	sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
	sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D11_TEXTURE_ADDRESS_MIRROR;
	sampler.MaxLOD = D3D11_FLOAT32_MAX;
	made = made && SUCCEEDED( device->CreateSamplerState( &sampler, &shared.sampler ) );

	D3D11_BUFFER_DESC buffer = {};
	buffer.Usage = D3D11_USAGE_DYNAMIC;
	buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
	buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
	buffer.ByteWidth = sizeof( Constants );
	made = made && SUCCEEDED( device->CreateBuffer( &buffer, nullptr, &shared.constants ) );
	if( made )		// (G435) without it each panel's constants are written when its turn comes
	{
		D3D11_FEATURE_DATA_D3D11_OPTIONS options = {};
		ID3D11DeviceContext *context = nullptr;
		device->GetImmediateContext( &context );
		if( context == nullptr || FAILED( device->CheckFeatureSupport( D3D11_FEATURE_D3D11_OPTIONS, &options, sizeof( options ) ) )
				|| !options.ConstantBufferOffsetting
				|| FAILED( context->QueryInterface( __uuidof( ID3D11DeviceContext1 ), (void **)&shared.offsets ) ) )
			shared.offsets = nullptr;
		drop( context );
	}
	if( !made )
	{
		DEBUG_LOG( ( "FROSTED GLASS: Direct3D 11 refused it; the plain backing draws instead\n" ) );
		releaseShared();
		shared.device = device;
		shared.refused = true;
	}
	return made;
}

Bool makeTarget( Target &t, UINT width, UINT height, DXGI_FORMAT format, Bool renderable )
{
	D3D11_TEXTURE2D_DESC description = {};
	description.Width = width;
	description.Height = height;
	description.MipLevels = 1;
	description.ArraySize = 1;
	description.Format = format;
	description.SampleDesc.Count = 1;
	description.Usage = D3D11_USAGE_DEFAULT;
	description.BindFlags = D3D11_BIND_SHADER_RESOURCE | ( renderable ? D3D11_BIND_RENDER_TARGET : 0 );
	if( FAILED( shared.device->CreateTexture2D( &description, nullptr, &t.texture ) )
			|| FAILED( shared.device->CreateShaderResourceView( t.texture, nullptr, &t.resource ) )
			|| ( renderable && FAILED( shared.device->CreateRenderTargetView( t.texture, nullptr, &t.view ) ) ) )
	{
		dropTarget( t );
		return false;
	}
	return true;
}

// a format a shader can read and a copy can land in: the target's own, unless it is typeless
DXGI_FORMAT readable( DXGI_FORMAT format )
{
	switch( format )
	{
		case DXGI_FORMAT_R8G8B8A8_TYPELESS: return DXGI_FORMAT_R8G8B8A8_UNORM;
		case DXGI_FORMAT_B8G8R8A8_TYPELESS: return DXGI_FORMAT_B8G8R8A8_UNORM;
		case DXGI_FORMAT_R10G10B10A2_TYPELESS: return DXGI_FORMAT_R10G10B10A2_UNORM;
		case DXGI_FORMAT_R16G16B16A16_TYPELESS: return DXGI_FORMAT_R16G16B16A16_FLOAT;
		default: return format;
	}
}

Bool makeTargets( UINT width, UINT height, DXGI_FORMAT format )
{
	if( shared.width == width && shared.height == height && shared.format == format && shared.copy.texture )
		return true;
	releaseTargets();
	const UINT hw = ( std::max )( 1u, width / 2 ), hh = ( std::max )( 1u, height / 2 );
	const Bool made = makeTarget( shared.copy, width, height, format, false )
		&& makeTarget( shared.half[ 0 ], hw, hh, DXGI_FORMAT_R8G8B8A8_UNORM, true )
		&& makeTarget( shared.half[ 1 ], hw, hh, DXGI_FORMAT_R8G8B8A8_UNORM, true )
		&& makeTarget( shared.under, width, height, format, false )
		&& makeTarget( shared.underHalf[ 0 ], hw, hh, DXGI_FORMAT_R8G8B8A8_UNORM, true )
		&& makeTarget( shared.underHalf[ 1 ], hw, hh, DXGI_FORMAT_R8G8B8A8_UNORM, true );
	if( !made )
	{
		releaseTargets();
		DEBUG_LOG( ( "FROSTED GLASS: no room for the copies at %ux%u\n", width, height ) );
		return false;
	}
	shared.width = width;
	shared.height = height;
	shared.format = format;
	return true;
}

void upload( ID3D11DeviceContext *context, const Constants &constants )
{
	D3D11_MAPPED_SUBRESOURCE mapped;
	if( SUCCEEDED( context->Map( shared.constants, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ) )
	{
		memcpy( mapped.pData, &constants, sizeof( constants ) );
		context->Unmap( shared.constants, 0 );
	}
}

unsigned TheFrostPasses = 0;			// (G435) how many of them there were: they bind a pipeline of their own

/// a pass over 'destination' (width x height), only inside the areas of it
void fullscreenPass( ID3D11DeviceContext *context, ID3D11PixelShader *shader, ID3D11ShaderResourceView *source,
										 Target &destination, UINT width, UINT height, const std::vector< D3D11_RECT > &areas )
{
	++TheFrostPasses;
	ID3D11ShaderResourceView *none = nullptr;
	context->PSSetShaderResources( 0, 1, &none );
	context->OMSetRenderTargets( 1, &destination.view, nullptr );
	const D3D11_VIEWPORT viewport = { 0.0f, 0.0f, (float)width, (float)height, 0.0f, 1.0f };
	context->RSSetViewports( 1, &viewport );
	context->PSSetShader( shader, nullptr, 0 );
	context->PSSetShaderResources( 0, 1, &source );
	for( size_t i = 0; i < areas.size(); ++i )
	{
		context->RSSetScissorRects( 1, &areas[ i ] );
		context->Draw( 3, 0 );
	}
}

/// (2026-12-04 G4) how far the passes really frost for a frost of 'frostPixels' (screen pixels, the gaussian's
/// sigma): never less than their narrowest, three quarters of a half size texel.  Under it a panel shows only a share of
/// the frosted copy over the sharp one, so Frost fades in from the sharp copy instead of jumping to the narrowest frost.
float frostMade( float frostPixels )
{
	return ( std::max )( 1.5f, frostPixels );
}

/// the frost of 'source' (full size) into 'halves' (half size; the result in halves[ 0 ]), inside the areas (full size pixels).  (G439) Each of
/// the three passes over all of them, where each area had its three: the card stops where one pass reads what the last wrote
void frost( ID3D11DeviceContext *context, ID3D11ShaderResourceView *source, Target *halves, float frostPixels, const std::vector< D3D11_RECT > &areas )
{
	const UINT hw = ( std::max )( 1u, shared.width / 2 ), hh = ( std::max )( 1u, shared.height / 2 );
	static std::vector< D3D11_RECT > halfAreas;
	halfAreas.clear();
	for( size_t i = 0; i < areas.size(); ++i )
	{
		const D3D11_RECT &area = areas[ i ];
		D3D11_RECT halfArea = { area.left / 2, area.top / 2, ( area.right + 1 ) / 2, ( area.bottom + 1 ) / 2 };
		halfArea.right = ( std::min )( halfArea.right, (LONG)hw );
		halfArea.bottom = ( std::min )( halfArea.bottom, (LONG)hh );
		if( halfArea.right > halfArea.left && halfArea.bottom > halfArea.top )
			halfAreas.push_back( halfArea );
	}
	if( halfAreas.empty() )
		return;
	// (2026-12-04 G4) the passes' own pipeline, as the hazard clouds bind theirs.  They ran on whatever the backend
	// had left bound - its vertex program and input layout, its constants, its sampler, its rasterizer - so their
	// triangle never covered the copy and the frosted copy stayed black.  Every slab's middle showed that black under
	// its tint (it looked like dark paper), and a window turned dark the moment its frost moved onto these passes (Frost
	// 32 % -> 33 %).  Forget_Bindings after the glass makes the backend bind all of it again.
	context->IASetInputLayout( nullptr );
	context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
	context->VSSetShader( shared.fullscreen, nullptr, 0 );
	context->RSSetState( shared.rasterizer );
	context->OMSetDepthStencilState( nullptr, 0 );
	context->PSSetSamplers( 0, 1, &shared.sampler );
	context->PSSetConstantBuffers( 0, 1, &shared.constants );
	Constants constants = {};
	constants.Target[ 0 ] = (float)hw;
	constants.Target[ 1 ] = (float)hh;
	constants.Target[ 2 ] = 1.0f / hw;
	constants.Target[ 3 ] = 1.0f / hh;
	constants.Blur[ 0 ] = 1.0f / shared.width;
	constants.Blur[ 1 ] = 1.0f / shared.height;
	upload( context, constants );
	context->OMSetBlendState( shared.replace, nullptr, 0xffffffff );
	fullscreenPass( context, shared.down, source, halves[ 0 ], hw, hh, halfAreas );
	// the sigma in half size texels; past three texels the taps spread so thirteen of them reach two sigmas
	const float sigma = frostMade( frostPixels ) * 0.5f;
	const float spread = ( std::max )( 1.0f, sigma / 3.0f );
	constants.Blur[ 0 ] = 1.0f / hw;
	constants.Blur[ 1 ] = 0.0f;
	constants.Blur[ 2 ] = sigma;
	constants.Blur[ 3 ] = spread;
	upload( context, constants );
	fullscreenPass( context, shared.blur, halves[ 0 ].resource, halves[ 1 ], hw, hh, halfAreas );
	constants.Blur[ 0 ] = 0.0f;
	constants.Blur[ 1 ] = 1.0f / hh;
	upload( context, constants );
	fullscreenPass( context, shared.blur, halves[ 1 ].resource, halves[ 0 ], hw, hh, halfAreas );
	ID3D11ShaderResourceView *none = nullptr;
	context->PSSetShaderResources( 0, 1, &none );
}

ID3D11Texture2D *targetTexture( ID3D11RenderTargetView *view, D3D11_TEXTURE2D_DESC *description )
{
	ID3D11Resource *resource = nullptr;
	view->GetResource( &resource );
	if( resource == nullptr )
		return nullptr;
	ID3D11Texture2D *texture = nullptr;
	if( FAILED( resource->QueryInterface( __uuidof( ID3D11Texture2D ), (void **)&texture ) ) )
		texture = nullptr;
	resource->Release();
	if( texture )
		texture->GetDesc( description );
	return texture;
}

/** The battlefield: the target as the first slab of the frame finds it, and its frost.  Once a frame, so a slab
	* bends the battlefield behind it and never the slab beside it.  'area': what of it this slab can show (G307). */
Bool copyFrame( ID3D11DeviceContext *context, ID3D11RenderTargetView *view, float frostPixels, const D3D11_RECT &area )
{
	const unsigned frame = WW3D::Get_Frame_Count();
	const Bool again = shared.copied && shared.copiedFrame == frame;
	std::vector< D3D11_RECT > wanted;
	if( !again )
	{	// the last picture's slabs say where this one's will be
		copiedAreas.swap( slabAreas );
		slabAreas.clear();
		if( ( TheDrawingAsBefore & DRAWING_AS_BEFORE_FROST ) != 0 )
		{
			const D3D11_RECT all = { 0, 0, 1 << 20, 1 << 20 };
			copiedAreas.assign( 1, all );
		}
		if( !insideOneOf( area, copiedAreas ) )
			copiedAreas.push_back( area );
		joinAreas( copiedAreas );
		wanted = copiedAreas;
	}
	if( !insideOneOf( area, slabAreas ) )
		slabAreas.push_back( area );
	if( again )
	{
		if( insideOneOf( area, copiedAreas ) )
			return true;
		// where no slab was in the last picture: its own piece, for this one picture as the slabs before it left the target
		copiedAreas.push_back( area );
		wanted.push_back( area );
	}
	D3D11_TEXTURE2D_DESC description = {};
	ID3D11Texture2D *texture = targetTexture( view, &description );
	if( texture == nullptr )
		return false;
	const DXGI_FORMAT format = readable( description.Format );
	if( !makeTargets( description.Width, description.Height, format ) )
	{
		texture->Release();
		return false;
	}
	for( size_t i = 0; i < wanted.size(); ++i )
	{
		wanted[ i ].right = ( std::min )( (LONG)shared.width, wanted[ i ].right );
		wanted[ i ].bottom = ( std::min )( (LONG)shared.height, wanted[ i ].bottom );
	}
	if( description.SampleDesc.Count > 1 )
		context->ResolveSubresource( shared.copy.texture, 0, texture, 0, format );
	else for( size_t i = 0; i < wanted.size(); ++i )
	{
		const D3D11_BOX box = { (UINT)wanted[ i ].left, (UINT)wanted[ i ].top, 0, (UINT)wanted[ i ].right, (UINT)wanted[ i ].bottom, 1 };
		if( box.right > box.left && box.bottom > box.top )
			context->CopySubresourceRegion( shared.copy.texture, 0, box.left, box.top, 0, texture, 0, &box );
	}
	texture->Release();
	// Frost Off: nothing to blur
	if( frostPixels > 0.05f )
		frost( context, shared.copy.resource, shared.half, frostPixels, wanted );
	shared.copied = true;
	shared.copiedFrame = frame;
	shared.copiedFrost = frostPixels;
	Direct3D11_Mark_Pass( DX11_PASS_GLASS );		// (G328)
	return true;
}

/** What is drawn under a panel lying on the interface, round the panel ('area', target pixels), and its frost when
	* it is a window's (frostPixels > 0). */
Bool copyUnder( ID3D11DeviceContext *context, ID3D11RenderTargetView *view, const D3D11_RECT &area, float frostPixels )
{
	D3D11_TEXTURE2D_DESC description = {};
	ID3D11Texture2D *texture = targetTexture( view, &description );
	if( texture == nullptr )
		return false;
	const DXGI_FORMAT format = readable( description.Format );
	if( !makeTargets( description.Width, description.Height, format ) )
	{
		texture->Release();
		return false;
	}
	if( description.SampleDesc.Count > 1 )
		context->ResolveSubresource( shared.under.texture, 0, texture, 0, format );
	else
	{
		D3D11_BOX box;
		box.left = (UINT)( std::max )( 0L, area.left );
		box.top = (UINT)( std::max )( 0L, area.top );
		box.right = (UINT)( std::min )( (LONG)shared.width, area.right );
		box.bottom = (UINT)( std::min )( (LONG)shared.height, area.bottom );
		box.front = 0;
		box.back = 1;
		if( box.right > box.left && box.bottom > box.top )
			context->CopySubresourceRegion( shared.under.texture, 0, box.left, box.top, 0, texture, 0, &box );
	}
	texture->Release();
	if( frostPixels > 0.0f )
	{
		static std::vector< D3D11_RECT > one;
		one.assign( 1, area );
		frost( context, shared.under.resource, shared.underHalf, frostPixels, one );
	}
	return true;
}

/// (G435) the same for many panels at once, none of them frosted in passes
Bool copyUnderAll( ID3D11DeviceContext *context, ID3D11RenderTargetView *view, const std::vector< D3D11_RECT > &areas )
{
	D3D11_TEXTURE2D_DESC description = {};
	ID3D11Texture2D *texture = targetTexture( view, &description );
	if( texture == nullptr )
		return false;
	const DXGI_FORMAT format = readable( description.Format );
	if( !makeTargets( description.Width, description.Height, format ) )
	{
		texture->Release();
		return false;
	}
	if( description.SampleDesc.Count > 1 )
		context->ResolveSubresource( shared.under.texture, 0, texture, 0, format );
	else for( size_t i = 0; i < areas.size(); ++i )
	{
		const D3D11_BOX box = { (UINT)areas[ i ].left, (UINT)areas[ i ].top, 0, (UINT)areas[ i ].right, (UINT)areas[ i ].bottom, 1 };
		if( box.right > box.left && box.bottom > box.top )
		{
			context->CopySubresourceRegion( shared.under.texture, 0, box.left, box.top, 0, texture, 0, &box );
			++TheGlassRowCopies;
		}
	}
	texture->Release();
	return true;
}

Bool supported( DX11DeviceClass *device )
{
	return Direct3D11_Present_Is_Enabled() && Direct3D11_Backend() && device && device->Get_Device()
		&& device->Get_Device()->GetFeatureLevel() >= D3D_FEATURE_LEVEL_11_0;
}

LONG clampLong( LONG v, LONG lo, LONG hi )
{
	return v < lo ? lo : ( v > hi ? hi : v );
}

}	// namespace

void W3DGlass_Release( void )
{
	releaseShared();
}

namespace
{
/// where the interface is drawn: the target bound now, through the viewport the backend set for it
struct Place
{
	ID3D11RenderTargetView *view = nullptr;
	ID3D11DepthStencilView *depth = nullptr;
	D3D11_VIEWPORT saved[ D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE ];
	UINT viewports = 0;
	D3D11_RECT savedScissor[ D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE ];
	UINT scissors = 0;
	float ox = 0.0f, oy = 0.0f, scale = 1.0f;		// the display's pixels on the target: the viewport's corner (Direct3D 9's half pixel taken off) and its scale.  With no viewport, the target itself
	LONG tw = 0, th = 0;
};

Bool takePlace( ID3D11DeviceContext *context, Int displayWidth, Place &place )
{
	context->OMGetRenderTargets( 1, &place.view, &place.depth );
	if( place.view == nullptr )
	{
		drop( place.depth );
		return FALSE;
	}
	place.viewports = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
	context->RSGetViewports( &place.viewports, place.saved );
	place.scissors = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
	context->RSGetScissorRects( &place.scissors, place.savedScissor );
	D3D11_TEXTURE2D_DESC description = {};
	ID3D11Texture2D *texture = targetTexture( place.view, &description );
	drop( texture );
	place.tw = (LONG)description.Width;
	place.th = (LONG)description.Height;
	place.ox = place.oy = 0.0f;
	place.scale = 1.0f;
	if( place.viewports > 0 && place.saved[ 0 ].Width > 1.0f )
	{
		place.ox = floorf( place.saved[ 0 ].TopLeftX + 0.25f );
		place.oy = floorf( place.saved[ 0 ].TopLeftY + 0.25f );
		place.scale = place.saved[ 0 ].Width / (float)displayWidth;
	}
	else if( description.Width > 0 )
		place.scale = (float)description.Width / (float)displayWidth;
	return TRUE;
}

/// everything as the backend left it
void leavePlace( DX11BackendClass *backend, ID3D11DeviceContext *context, Place &place )
{
	context->OMSetRenderTargets( 1, &place.view, place.depth );
	if( place.viewports > 0 )
		context->RSSetViewports( place.viewports, place.saved );
	if( place.scissors > 0 )
		context->RSSetScissorRects( place.scissors, place.savedScissor );
	drop( place.view );
	drop( place.depth );
	backend->Forget_Bindings();
}

/// what a panel comes to on the target
struct Piece
{
	Constants c;
	D3D11_RECT rect;				// all it can touch
	D3D11_RECT area;				// all it can show of the battlefield, or of what lies under it
	float look;							// its own frost in pixels
	float passes;						// how far the passes over `area` frost it, pixels; 0 none
	Bool nothing;						// off the screen, clipped away
	Bool over;							// it lies on other glass or the interface (GlassPanel::over)
	Bool frosted;						// over, and what lies under it is frosted in passes
};

/// a slab's share of the frosted copy, by the frost that copy was made with.  A frame copied without frost (Frost Off): the sharp
/// copy, never its half size twin.  (G4) ...and under the passes' narrowest frost only a share of the frosted copy, so Frost fades in from
/// the sharp one
float slabsShare( const Piece &piece, float copiedFrost )
{
	return copiedFrost > 0.05f ? ( std::min )( 1.0f, piece.look / frostMade( copiedFrost ) ) : 0.0f;
}

void workOut( const GlassPanel &panel, const IRegion2D *clip, const Place &place, Int displayHeight, Piece &piece )
{
	const float ox = place.ox, oy = place.oy, scale = place.scale;
	const LONG tw = place.tw, th = place.th;
	const float unit = GlassUnit( (Real)displayHeight ) * scale;

	// (G61) its own glass settings when it has them (the Strike Groups gauge), else the HUD's
	GlassLook look;
	GlassLook_getFor( panel, panel.kind, &look );
	GlassLook slab;
	GlassLook_getFor( panel, GLASS_SLAB, &slab );

	// the panel on the target, and the rectangle it can touch: the shapes, the shadow under them
	memset( &piece, 0, sizeof( piece ) );
	Constants &c = piece.c;
	float lo[ 2 ] = { 1.0e30f, 1.0e30f }, hi[ 2 ] = { -1.0e30f, -1.0e30f };
	for( Int i = 0; i < panel.shapes && i < GLASS_SHAPE_LIMIT; ++i )
	{
		const GlassShape &s = panel.shape[ i ];
		c.Box[ i ][ 0 ] = ox + s.x0 * scale;
		c.Box[ i ][ 1 ] = oy + s.y0 * scale;
		c.Box[ i ][ 2 ] = ox + s.x1 * scale;
		c.Box[ i ][ 3 ] = oy + s.y1 * scale;
		c.Radius[ i >> 2 ][ i & 3 ] = s.radius * scale;
		lo[ 0 ] = ( std::min )( lo[ 0 ], c.Box[ i ][ 0 ] );
		lo[ 1 ] = ( std::min )( lo[ 1 ], c.Box[ i ][ 1 ] );
		hi[ 0 ] = ( std::max )( hi[ 0 ], c.Box[ i ][ 2 ] );
		hi[ 1 ] = ( std::max )( hi[ 1 ], c.Box[ i ][ 3 ] );
	}
	const Bool shadowed = panel.kind == GLASS_SLAB || panel.kind == GLASS_MENU;
	const float drop6 = 2.2f * unit, sigma = 5.0f * unit;
	const float margin = shadowed ? drop6 + 3.0f * sigma + 2.0f : 3.0f * unit;
	D3D11_RECT &rect = piece.rect;
	rect.left = (LONG)floorf( lo[ 0 ] - margin );
	rect.top = (LONG)floorf( lo[ 1 ] - margin );
	rect.right = (LONG)ceilf( hi[ 0 ] + margin );
	rect.bottom = (LONG)ceilf( hi[ 1 ] + margin );
	if( clip != NULL )
	{
		rect.left = ( std::max )( rect.left, (LONG)floorf( ox + clip->lo.x * scale ) );
		rect.top = ( std::max )( rect.top, (LONG)floorf( oy + clip->lo.y * scale ) );
		rect.right = ( std::min )( rect.right, (LONG)ceilf( ox + clip->hi.x * scale ) );
		rect.bottom = ( std::min )( rect.bottom, (LONG)ceilf( oy + clip->hi.y * scale ) );
	}

	// what it bends: the battlefield (a slab), or what is drawn under it now, frosted here (a button, a well) or
	// in passes (a window, or anything frosted wider than a few pixels)
	const float frostPixels = look.blur * unit;
	// (2026-12-04 G4) which of the two a kind gets goes by its whole frost (Frost 100 %), never by the slider: the
	// slider moved a window from the taps here onto the passes between Frost 32 and 33 %
	const float fullFrostPixels = look.blurFull * unit;
	Int mode = 0;
	float frostShare = 1.0f;
	rect.left = clampLong( rect.left, 0, tw );
	rect.top = clampLong( rect.top, 0, th );
	rect.right = clampLong( rect.right, 0, tw );
	rect.bottom = clampLong( rect.bottom, 0, th );
	piece.look = frostPixels;
	piece.over = panel.over;
	piece.nothing = !( rect.right > rect.left && rect.bottom > rect.top );
	if( !piece.nothing )
	{
		if( !panel.over )
		{
			const float slabFrost = slab.blur * unit;
			// (G307) as far as the bent edge and the frost can reach from the panel's rectangle, as below
			const float slabReach = look.band * unit * look.bend * 0.85f + look.edgeBlur * unit + slabFrost + 4.0f
				+ 24.0f * ( std::max )( 1.0f, slabFrost * 0.5f / 3.0f ) + 3.0f * slabFrost + 8.0f;
			piece.area.left = clampLong( (LONG)floorf( rect.left - slabReach ), 0, tw );
			piece.area.top = clampLong( (LONG)floorf( rect.top - slabReach ), 0, th );
			piece.area.right = clampLong( (LONG)ceilf( rect.right + slabReach ), 0, tw );
			piece.area.bottom = clampLong( (LONG)ceilf( rect.bottom + slabReach ), 0, th );
			piece.passes = slabFrost;
			frostShare = slabsShare( piece, slabFrost );		// as if the copy were its own: slabsShare again when that is made
		}
		else
		{
			// as far as the bent edge and the frost can reach from the panel's rectangle
			const float reach = look.band * unit * look.bend * 0.85f + look.edgeBlur * unit + frostPixels + 4.0f;
			const Bool passes = fullFrostPixels > 2.5f * scale;
			// (G4) Frost Off on a kind frosted in passes: no passes, the sharp copy
			const Bool frosted = passes && frostPixels > 0.05f;
			const float frostReach = frosted ? 24.0f * ( std::max )( 1.0f, frostPixels * 0.5f / 3.0f ) + 3.0f * frostPixels + 8.0f : 0.0f;
			piece.area.left = clampLong( (LONG)floorf( rect.left - reach - frostReach ), 0, tw );
			piece.area.top = clampLong( (LONG)floorf( rect.top - reach - frostReach ), 0, th );
			piece.area.right = clampLong( (LONG)ceilf( rect.right + reach + frostReach ), 0, tw );
			piece.area.bottom = clampLong( (LONG)ceilf( rect.bottom + reach + frostReach ), 0, th );
			piece.passes = frosted ? frostPixels : 0.0f;
			piece.frosted = frosted;
			mode = passes ? 0 : 1;
			// (G4) the frosted copy's share, as a slab's (before: all of it, however little the frost)
			frostShare = frosted ? ( std::min )( 1.0f, frostPixels / frostMade( frostPixels ) ) : 0.0f;
		}
	}

	c.Target[ 0 ] = (float)tw;
	c.Target[ 1 ] = (float)th;
	c.Target[ 2 ] = tw > 0 ? 1.0f / tw : 0.0f;
	c.Target[ 3 ] = th > 0 ? 1.0f / th : 0.0f;
	c.Params[ 0 ] = (float)( std::min )( panel.shapes, (Int)GLASS_SHAPE_LIMIT );
	c.Params[ 1 ] = panel.melt * scale;
	c.Params[ 2 ] = unit;
	c.Params[ 3 ] = (float)mode;
	c.Tint[ 0 ] = look.tint[ 0 ];
	c.Tint[ 1 ] = look.tint[ 1 ];
	c.Tint[ 2 ] = look.tint[ 2 ];
	c.Tint[ 3 ] = look.tintAlpha;
	c.Look0[ 0 ] = look.saturation;
	c.Look0[ 1 ] = look.gain;
	c.Look0[ 2 ] = look.lift;
	c.Look0[ 3 ] = look.band * unit;
	c.Look1[ 0 ] = look.bend;
	c.Look1[ 1 ] = look.dispersion;
	c.Look1[ 2 ] = look.tintKeep;
	c.Look1[ 3 ] = look.edge;
	c.Look2[ 0 ] = look.spec;
	c.Look2[ 1 ] = look.spec2;
	c.Look2[ 2 ] = look.spec0;
	c.Look2[ 3 ] = look.rimWidth * unit;
	c.Look3[ 0 ] = shadowed ? look.shadow : 0.0f;
	c.Look3[ 1 ] = drop6;
	c.Look3[ 2 ] = sigma;
	c.Look3[ 3 ] = shadowed ? look.contour : 0.0f;
	c.Look4[ 0 ] = look.bevelLight;
	c.Look4[ 1 ] = look.bevelShade;
	c.Look4[ 2 ] = look.edgeBlur * unit;
	c.Look4[ 3 ] = mode == 1 ? frostPixels : frostShare;
	c.Look5[ 0 ] = look.innerShade;
	c.Look5[ 1 ] = look.guard;
	// (G10) the frost's and the dark layer's own rounded edges (GlassLook_get); 0 keeps round 6's depth rule
	c.Look5[ 2 ] = ( std::max )( 0.5f, look.frostFade * unit );
	c.Look5[ 3 ] = ( std::max )( 0.5f, look.darkFade * unit );
	c.Look6[ 1 ] = look.frostInset * unit;
	c.Look6[ 2 ] = look.darkInset * unit;
	c.Look6[ 3 ] = look.fillRound * unit;
	// (G4) the bar's own glass colour, on a slab (or a window): full from some way in, faded back to the look's own tint
	// out at the edge - from half the panel's depth (the deepest of its boxes), but at least its rounded edge's width in
	if( ( panel.colour >> 24 ) != 0 && shadowed )
	{
		float depth = 1.0f;
		for( Int i = 0; i < panel.shapes && i < GLASS_SHAPE_LIMIT; ++i )
			depth = ( std::max )( depth, 0.5f * ( std::min )( c.Box[ i ][ 2 ] - c.Box[ i ][ 0 ], c.Box[ i ][ 3 ] - c.Box[ i ][ 1 ] ) );
		c.Colour[ 0 ] = ( ( panel.colour >> 16 ) & 0xFF ) / 255.0f;
		c.Colour[ 1 ] = ( ( panel.colour >> 8 ) & 0xFF ) / 255.0f;
		c.Colour[ 2 ] = ( panel.colour & 0xFF ) / 255.0f;
		c.Colour[ 3 ] = 1.0f;
		c.Look6[ 0 ] = ( std::min )( depth, ( std::max )( 0.5f * depth, look.band * unit ) );
	}
	if( panel.outline > 0.0f )
	{
		c.Outline[ 0 ] = ( ( panel.outlineColour >> 16 ) & 0xFF ) / 255.0f;
		c.Outline[ 1 ] = ( ( panel.outlineColour >> 8 ) & 0xFF ) / 255.0f;
		c.Outline[ 2 ] = ( panel.outlineColour & 0xFF ) / 255.0f;
		c.Outline[ 3 ] = ( std::max )( 1.0f, panel.outline * unit );
	}
	c.Gold[ 0 ] = panel.gold ? 1.0f : 0.0f;
	c.Gold[ 1 ] = lo[ 1 ];
	c.Gold[ 2 ] = hi[ 1 ];
	for( Int l = 0; l < panel.lights && l < GLASS_LIGHT_LIMIT; ++l )
	{
		const GlassLight &g = panel.light[ l ];
		c.LightBox[ l ][ 0 ] = ox + g.x0 * scale;
		c.LightBox[ l ][ 1 ] = oy + g.y0 * scale;
		c.LightBox[ l ][ 2 ] = ox + g.x1 * scale;
		c.LightBox[ l ][ 3 ] = oy + g.y1 * scale;
		c.LightColour[ l ][ 0 ] = g.r;
		c.LightColour[ l ][ 1 ] = g.g;
		c.LightColour[ l ][ 2 ] = g.b;
		c.LightColour[ l ][ 3 ] = g.reach * scale;
		c.LightAmount[ l ][ 0 ] = g.inside;
		c.LightAmount[ l ][ 1 ] = g.rim;
		c.LightAmount[ l ][ 2 ] = g.radius * scale;
		c.LightAmount[ l ][ 3 ] = 1.0f;
	}
}

/// all that every panel is drawn with
void bindGlass( ID3D11DeviceContext *context, const Place &place )
{
	context->IASetInputLayout( nullptr );
	context->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
	context->VSSetShader( shared.fullscreen, nullptr, 0 );
	context->PSSetConstantBuffers( 0, 1, &shared.constants );
	context->PSSetSamplers( 0, 1, &shared.sampler );
	context->OMSetDepthStencilState( nullptr, 0 );
	context->RSSetState( shared.rasterizer );
	context->OMSetRenderTargets( 1, &place.view, nullptr );
	context->OMSetBlendState( shared.premultiplied, nullptr, 0xffffffff );
	const D3D11_VIEWPORT whole = { 0.0f, 0.0f, (float)shared.width, (float)shared.height, 0.0f, 1.0f };
	context->RSSetViewports( 1, &whole );
	context->PSSetShader( shared.glass, nullptr, 0 );
}

/// the device, the programs: what is under the glass is on the target already
Bool readyToDraw( Int displayWidth, Int displayHeight )
{
	DX11DeviceClass *device = Direct3D11_Device();
	if( !supported( device ) || displayWidth <= 0 || displayHeight <= 0 )
	{
		if( shared.device )
			releaseShared();
		return FALSE;
	}
	return makeShared( Direct3D11_Backend(), device->Get_Device() );
}
}	// namespace

Bool W3DGlass_Draw( const GlassPanel &panel, const IRegion2D *clip, Int displayWidth, Int displayHeight )
{
	if( panel.shapes <= 0 )
		return TRUE;
	if( !readyToDraw( displayWidth, displayHeight ) )
		return FALSE;
	DX11BackendClass *backend = Direct3D11_Backend();
	ID3D11DeviceContext *context = Direct3D11_Device()->Get_Context();
	Place place;
	if( !takePlace( context, displayWidth, place ) )
		return FALSE;
	Piece piece;
	workOut( panel, clip, place, displayHeight, piece );

	Bool ready = FALSE;
	ID3D11ShaderResourceView *views[ 2 ] = {};
	if( !piece.nothing && !piece.over )
	{
		ready = copyFrame( context, place.view, piece.passes, piece.area );
		piece.c.Look4[ 3 ] = slabsShare( piece, shared.copiedFrost );
		views[ 0 ] = shared.copy.resource;
		views[ 1 ] = shared.half[ 0 ].resource;
	}
	else if( !piece.nothing )
	{
		ready = copyUnder( context, place.view, piece.area, piece.passes );
		views[ 0 ] = shared.under.resource;
		views[ 1 ] = piece.frosted ? shared.underHalf[ 0 ].resource : shared.under.resource;
	}

	Bool drawn = FALSE;
	if( ready )
	{
		upload( context, piece.c );
		bindGlass( context, place );
		context->RSSetScissorRects( 1, &piece.rect );
		context->PSSetShaderResources( 0, 2, views );
		context->Draw( 3, 0 );
		ID3D11ShaderResourceView *none[ 2 ] = {};
		context->PSSetShaderResources( 0, 2, none );
		drawn = TRUE;
	}
	leavePlace( backend, context, place );

	static Bool logged = FALSE;
	if( drawn && !logged )
	{
		logged = TRUE;
		DEBUG_LOG( ( "FROSTED GLASS: Direct3D 11 glass drawn (copy %ux%u)\n", shared.width, shared.height ) );
	}
	// an empty rectangle (off the screen, clipped away) is drawn too: nothing to draw
	return drawn || piece.nothing;
}

//-------------------------------------------------------------------------------------------------
/* (G435) The kept panels in rows.  Between two steps of the game they are the same in every picture, all but the battlefield behind them:
	 what each comes to on the target is worked out once, their constants lie in one buffer, and a row of them is one setting of all that they
	 share, then a rectangle and a draw for each. */
//-------------------------------------------------------------------------------------------------
namespace
{
enum { ROW_STRIDE = ( sizeof( Constants ) + 255 ) & ~255 };		// a part of a buffer begins and ends at sixteen constants
std::vector< Piece > keptPieces;
UnsignedInt keptPiecesOf = 0xFFFFFFFFu;			// the turn they are of (s_keptTurn)
Place keptPlace;									// and where the interface was then: only its numbers
float keptFrost = -1.0f;					// the frost their slabs' shares are for
Bool keptWritten = FALSE;					// the buffer holds them
struct Row
{
	Bool open = FALSE;
	Bool bound = FALSE;
	Place place;
} row;

void writeRows( ID3D11DeviceContext *context, ID3D11Device *device )
{
	keptWritten = TRUE;			// or it is asked for again with every panel
	if( shared.offsets == nullptr )
		return;
	const UINT count = (UINT)keptPieces.size();
	if( shared.rows == nullptr || shared.rowsRoom < count )
	{
		drop( shared.rows );
		shared.rowsRoom = ( count + count / 2 + 15 ) & ~15u;
		D3D11_BUFFER_DESC buffer = {};
		buffer.Usage = D3D11_USAGE_DYNAMIC;
		buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
		buffer.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
		buffer.ByteWidth = shared.rowsRoom * ROW_STRIDE;
		if( FAILED( device->CreateBuffer( &buffer, nullptr, &shared.rows ) ) )
		{
			shared.rows = nullptr;
			shared.rowsRoom = 0;
			return;
		}
	}
	D3D11_MAPPED_SUBRESOURCE mapped;
	if( FAILED( context->Map( shared.rows, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped ) ) )
	{
		drop( shared.rows );
		shared.rowsRoom = 0;
		return;
	}
	for( UINT i = 0; i < count; ++i )
		memcpy( (unsigned char *)mapped.pData + i * ROW_STRIDE, &keptPieces[ i ].c, sizeof( Constants ) );
	context->Unmap( shared.rows, 0 );
}
}	// namespace

Bool W3DGlass_DrawKeptRow( const int *numbers, int count, Bool more, Int displayWidth, Int displayHeight )
{
	DX11BackendClass *backend = Direct3D11_Backend();
	if( !row.open )
	{
		if( !readyToDraw( displayWidth, displayHeight ) || !takePlace( Direct3D11_Device()->Get_Context(), displayWidth, row.place ) )
			return FALSE;
		row.open = TRUE;
		row.bound = FALSE;
	}
	ID3D11DeviceContext *context = Direct3D11_Device()->Get_Context();
	const Place &at = row.place;
	if( keptPiecesOf != s_keptTurn || keptPieces.size() != s_keptGlass.size() || at.ox != keptPlace.ox || at.oy != keptPlace.oy || at.scale != keptPlace.scale
			|| at.tw != keptPlace.tw || at.th != keptPlace.th )
	{
		keptPieces.resize( s_keptGlass.size() );
		for( size_t i = 0; i < keptPieces.size(); ++i )
			workOut( s_keptGlass[ i ].panel, s_keptGlass[ i ].clipped ? &s_keptGlass[ i ].clip : NULL, at, displayHeight, keptPieces[ i ] );
		keptPiecesOf = s_keptTurn;
		keptPlace.ox = at.ox;
		keptPlace.oy = at.oy;
		keptPlace.scale = at.scale;
		keptPlace.tw = at.tw;
		keptPlace.th = at.th;
		keptFrost = -1.0f;
		keptWritten = FALSE;
	}
	++TheGlassRows;

	// what they show: the battlefield, or what lies under them now
	Bool ready = TRUE, slabs = FALSE, under = FALSE;
	static std::vector< D3D11_RECT > areas;
	areas.clear();
	ID3D11ShaderResourceView *none[ 2 ] = {};
	const unsigned copiesBefore = TheFrostPasses;
	for( int i = 0; i < count; ++i )
	{
		if( numbers[ i ] < 0 || numbers[ i ] >= (int)keptPieces.size() )
			continue;
		const Piece &piece = keptPieces[ numbers[ i ] ];
		if( piece.nothing )
			continue;
		if( !piece.over )
		{
			slabs = TRUE;
			ready = copyFrame( context, at.view, piece.passes, piece.area ) && ready;
		}
		else if( !piece.frosted )
			areas.push_back( piece.area );
		else
			under = TRUE;
	}
	if( !areas.empty() )
	{
		joinAreas( areas );
		ready = copyUnderAll( context, at.view, areas ) && ready;
	}
	if( TheFrostPasses != copiesBefore )
		row.bound = FALSE;			// the passes have bound their own
	if( slabs && shared.copiedFrost != keptFrost )
	{
		keptFrost = shared.copiedFrost;
		for( size_t i = 0; i < keptPieces.size(); ++i )
			if( !keptPieces[ i ].over )
				keptPieces[ i ].c.Look4[ 3 ] = slabsShare( keptPieces[ i ], keptFrost );
		keptWritten = FALSE;
	}
	if( !keptWritten )
		writeRows( context, Direct3D11_Device()->Get_Device() );

	const ID3D11ShaderResourceView *shown = nullptr;
	for( int i = 0; ready && i < count; ++i )
	{
		if( numbers[ i ] < 0 || numbers[ i ] >= (int)keptPieces.size() )
			continue;
		const Piece &piece = keptPieces[ numbers[ i ] ];
		if( piece.nothing )
			continue;
		if( piece.frosted )
		{
			context->PSSetShaderResources( 0, 2, none );
			shown = nullptr;
			if( !copyUnder( context, at.view, piece.area, piece.passes ) )
				continue;
			row.bound = FALSE;
		}
		if( !row.bound )
		{
			bindGlass( context, at );
			row.bound = TRUE;
			shown = nullptr;
		}
		ID3D11ShaderResourceView * const views[ 2 ] = { piece.over ? shared.under.resource : shared.copy.resource,
			piece.frosted ? shared.underHalf[ 0 ].resource : ( piece.over ? shared.under.resource : shared.half[ 0 ].resource ) };
		if( views[ 0 ] != shown || piece.frosted )
		{
			context->PSSetShaderResources( 0, 2, views );
			shown = views[ 0 ];
		}
		if( shared.rows != nullptr && shared.offsets != nullptr )
		{
			const UINT first = (UINT)numbers[ i ] * ( ROW_STRIDE / 16 ), wide = ROW_STRIDE / 16;
			shared.offsets->PSSetConstantBuffers1( 0, 1, &shared.rows, &first, &wide );
		}
		else
			upload( context, piece.c );
		context->RSSetScissorRects( 1, &piece.rect );
		context->Draw( 3, 0 );
		++TheGlassRowPanels;
	}
	context->PSSetShaderResources( 0, 2, none );
	if( !more )
	{
		leavePlace( backend, context, row.place );
		row.open = FALSE;
	}
	return ready;
}

Int W3DGlass_KeptKind( const GlassPanel &panel, const IRegion2D *clip, Int displayWidth, Int displayHeight, Real draws[ 4 ], Real reads[ 4 ] )
{
	Place place;			// the display's own pixels
	place.tw = displayWidth;
	place.th = displayHeight;
	Piece piece;
	workOut( panel, clip, place, displayHeight, piece );
	const Bool shadowed = panel.kind == GLASS_SLAB || panel.kind == GLASS_MENU;
	Real box[ 4 ] = { 1.0e30f, 1.0e30f, -1.0e30f, -1.0e30f };
	for( Int i = 0; i < panel.shapes && i < GLASS_SHAPE_LIMIT; ++i )
	{
		box[ 0 ] = ( std::min )( box[ 0 ], piece.c.Box[ i ][ 0 ] );
		box[ 1 ] = ( std::min )( box[ 1 ], piece.c.Box[ i ][ 1 ] );
		box[ 2 ] = ( std::max )( box[ 2 ], piece.c.Box[ i ][ 2 ] );
		box[ 3 ] = ( std::max )( box[ 3 ], piece.c.Box[ i ][ 3 ] );
	}
	draws[ 0 ] = (Real)piece.rect.left;
	draws[ 1 ] = (Real)piece.rect.top;
	draws[ 2 ] = (Real)piece.rect.right;
	draws[ 3 ] = (Real)piece.rect.bottom;
	if( !shadowed && ( panel.shapes == 1 || panel.melt <= 0.0f ) )
	{	// nothing of it is outside its shapes but the half pixel of their smooth edge: the button beside it is not under it
		draws[ 0 ] = ( std::max )( draws[ 0 ], box[ 0 ] - 1.0f );
		draws[ 1 ] = ( std::max )( draws[ 1 ], box[ 1 ] - 1.0f );
		draws[ 2 ] = ( std::min )( draws[ 2 ], box[ 2 ] + 1.0f );
		draws[ 3 ] = ( std::min )( draws[ 3 ], box[ 3 ] + 1.0f );
	}
	for( Int i = 0; i < 4; ++i )
		reads[ i ] = draws[ i ];
	if( !panel.over )
		return Render2DClass::OWN_ALONE;
	if( !piece.frosted )
		return Render2DClass::OWN_READS;
	// a window: its frost takes in what lies far beside it
	reads[ 0 ] = (Real)piece.area.left;
	reads[ 1 ] = (Real)piece.area.top;
	reads[ 2 ] = (Real)piece.area.right;
	reads[ 3 ] = (Real)piece.area.bottom;
	return Render2DClass::OWN_READS_ALONE;
}

Bool W3DGlass_CanDraw( void )
{
	DX11DeviceClass *device = Direct3D11_Device();
	return supported( device ) && !( shared.device == device->Get_Device() && shared.refused );
}

#else	// no Direct3D 11 off Windows: the display draws its plain backing

void W3DGlass_Release( void )
{
}

Bool W3DGlass_Draw( const GlassPanel &, const IRegion2D *, Int, Int )
{
	return FALSE;
}

Bool W3DGlass_DrawKeptRow( const int *, int, Bool, Int, Int )
{
	return FALSE;
}

Int W3DGlass_KeptKind( const GlassPanel &, const IRegion2D *, Int, Int, Real [ 4 ], Real [ 4 ] )
{
	return 0;
}

Bool W3DGlass_CanDraw( void )
{
	return FALSE;
}

#endif

//-------------------------------------------------------------------------------------------------
// (G269) What is kept of the interface's glass
//-------------------------------------------------------------------------------------------------
void W3DGlass_BeginKeeping( void )
{
	s_keptGlassBefore.swap( s_keptGlass );
	s_keptGlass.clear();
	++s_keptTurn;
}

Int W3DGlass_Keep( const GlassPanel &panel, const IRegion2D *clip )
{
	KeptGlass kept;
	kept.panel = panel;
	kept.clipped = clip != NULL;
	if( clip != NULL )
		kept.clip = *clip;
	else
		kept.clip.lo.x = kept.clip.lo.y = kept.clip.hi.x = kept.clip.hi.y = 0;
	s_keptGlass.push_back( kept );
	return (Int)s_keptGlass.size() - 1;
}

Bool W3DGlass_DrawKept( Int number, Int displayWidth, Int displayHeight )
{
	if( number < 0 || number >= (Int)s_keptGlass.size() )
		return FALSE;
	const KeptGlass &kept = s_keptGlass[ number ];
	return W3DGlass_Draw( kept.panel, kept.clipped ? &kept.clip : NULL, displayWidth, displayHeight );
}

Bool W3DGlass_KeptMoved( void )
{
	if( s_keptGlass.size() != s_keptGlassBefore.size() )
		return FALSE;		// one more, or one less: something came or went, nothing moved
	const Real TICKS_ALONG = 1.5f;		// a replay's thumb creeps on by itself
	for( size_t index = 0; index < s_keptGlass.size(); ++index )
	{
		const GlassPanel &now = s_keptGlass[ index ].panel, &before = s_keptGlassBefore[ index ].panel;
		if( now.shapes != before.shapes )
			continue;
		for( Int each = 0; each < now.shapes; ++each )
			if( fabsf( now.shape[ each ].x0 - before.shape[ each ].x0 ) > TICKS_ALONG || fabsf( now.shape[ each ].y0 - before.shape[ each ].y0 ) > TICKS_ALONG )
				return TRUE;
	}
	return FALSE;
}

void W3DGlass_ForgetKept( void )
{
	std::vector< KeptGlass >().swap( s_keptGlass );
	std::vector< KeptGlass >().swap( s_keptGlassBefore );
}
