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

// (2026-12-04) Frosted Glass: the looks, and the small helpers that build a panel.  The numbers are
// the ones the round 3-6 pictures were drawn with (the replay bar's look A and its presets), in the replay
// bar's units: a unit is a 864th of the screen's height, 1.667 pixels at 1440 lines.

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "Common/LocalFileSystem.h"		// (G475) which of a family's two font files is there

#include "GameClient/GlassPanel.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GlobalLanguage.h"
#include "GameClient/Image.h"

#include <string.h>

namespace
{

struct LookColours
{
	const char *name;
	Real slab[ 3 ], slabAlpha, saturation, gain, lift, blur, refraction;
	Real button[ 3 ];		///< the buttons' tint
	Real on[ 3 ];				///< an on button's tint
	Bool light;					///< pale glass, dark writing
	UnsignedInt ink, subInk, accent;
};

// Ice is look A; the others are its presets from the replay bar's Glass page
const LookColours theLooks[ GLASS_LOOKS ] =
{
	{ "Ice",   {   8,  20,  33 }, 0.50f, 1.30f, 1.00f, 0.00f, 3.0f, 1.10f, { 170, 215, 245 }, {  60, 200, 255 }, FALSE, 0xFFF2F8FC, 0xADE1F0FC, 0xFF5AD3FF },
	{ "Grey",  {  22,  23,  25 }, 0.52f, 0.00f, 1.00f, 0.00f, 3.0f, 1.10f, { 235, 235, 235 }, { 255, 255, 255 }, FALSE, 0xFFF4F6F8, 0xA8ECEFF2, 0xFFE8ECEF },
	{ "Clear", {   8,  20,  33 }, 0.20f, 1.12f, 0.96f, 0.00f, 1.3f, 1.15f, { 170, 215, 245 }, {  60, 200, 255 }, FALSE, 0xFFFFFFFF, 0xD1FFFFFF, 0xFF5AD3FF },
	{ "Red",   {  70,   9,  11 }, 0.52f, 1.10f, 1.00f, 0.00f, 3.0f, 1.10f, { 255, 195, 190 }, { 255,  70,  60 }, FALSE, 0xFFFFF3F2, 0xB3FFE4E1, 0xFFFF6A5C },
	{ "Blue",  {   6,  22,  66 }, 0.52f, 1.15f, 1.00f, 0.00f, 3.0f, 1.10f, { 185, 208, 255 }, {  70, 140, 255 }, FALSE, 0xFFF2F6FF, 0xB3E1EAFF, 0xFF5AA9FF },
	{ "Light", { 255, 255, 255 }, 0.30f, 1.18f, 1.03f, 0.03f, 3.2f, 1.10f, { 255, 255, 255 }, { 255, 255, 255 }, TRUE,  0xFF0E1115, 0x9E0E1115, 0xFF0E1115 },
};

void setTint( GlassLook *out, const Real rgb[ 3 ], Real alpha )
{
	for( Int i = 0; i < 3; ++i )
		out->tint[ i ] = rgb[ i ] / 255.0f;
	out->tintAlpha = alpha;
}

/// (round 6, lg6.LENS) the rounded edge of each kind of glass, in units (the pictures' pixels at 1440 lines / 1.667)
struct Edge
{
	Real band, bend, dispersion, edgeBlur, tintKeep, rimWidth, spec, spec2, spec0, bevelLight, bevelShade, edge;
};
const Edge theEdges[ GLASS_KINDS ] =
{
	//  band   bend  disp  edgeBlur keep  rim   spec  spec2 spec0  light shade glow
	{ 25.2f, 1.35f, 0.07f, 0.84f, 0.66f, 0.70f, 0.70f, 0.24f, 0.035f, 0.13f, 0.10f, 0.012f },	// slab
	{  6.0f, 0.55f, 0.03f, 0.48f, 0.95f, 0.60f, 0.45f, 0.18f, 0.03f,  0.05f, 0.06f, 0.008f },	// well
	{  9.6f, 1.00f, 0.06f, 0.54f, 0.80f, 0.62f, 0.62f, 0.20f, 0.03f,  0.10f, 0.07f, 0.010f },	// button
	{  7.2f, 0.90f, 0.05f, 0.42f, 0.85f, 0.60f, 0.55f, 0.20f, 0.04f,  0.08f, 0.05f, 0.010f },	// on
	{ 25.2f, 1.35f, 0.07f, 0.84f, 0.66f, 0.70f, 0.70f, 0.24f, 0.035f, 0.13f, 0.10f, 0.012f },	// window
};

Int theBending = GLASS_BENDING_NORMAL;
Int theDarkLayer = GLASS_SHARE_FULL;		///< percent
Int theFrost = GLASS_SHARE_FULL;				///< percent
Real theDarkInsetTest = 1.0f;						///< (G10) the test build's pictures: the dark layer's distance in, as a share
Int theFrostEdge = GLASS_FROST_EDGE_DEFAULT;	///< (G10c) percent of the rounded edge's width
Int theDarkEdge = GLASS_DARK_EDGE_DEFAULT;		///< (G10c) percent of the rounded edge's width

Int sharePercent( Int percent )
{
	return percent < 0 ? 0 : ( percent > GLASS_SHARE_FULL ? GLASS_SHARE_FULL : percent );
}

void setEdge( GlassLook *out, Int kind, Int bending )
{
	const Edge &e = theEdges[ ( kind >= 0 && kind < GLASS_KINDS ) ? kind : GLASS_SLAB ];
	out->band = e.band;
	out->bend = e.bend;
	out->dispersion = e.dispersion;
	out->edgeBlur = e.edgeBlur;
	out->tintKeep = e.tintKeep;
	out->rimWidth = e.rimWidth;
	out->spec = e.spec;
	out->spec2 = e.spec2;
	out->spec0 = e.spec0;
	out->bevelLight = e.bevelLight;
	out->bevelShade = e.bevelShade;
	out->edge = e.edge;
	if( bending == GLASS_BENDING_STRONG )
	{
		// lg6.STRONG: the slabs' edge wider and bending further, the buttons' a little
		if( kind == GLASS_SLAB || kind == GLASS_MENU )
		{
			out->band = 32.4f;
			out->bend = 1.75f;
			out->tintKeep = 0.55f;
			out->bevelLight = 0.15f;
			out->bevelShade = 0.11f;
			out->dispersion = 0.045f;
		}
		else if( kind == GLASS_BUTTON )
		{
			out->band = 12.0f;
			out->bend = 1.2f;
		}
	}
	else if( bending == GLASS_BENDING_OFF )
	{
		// flat: the same glass, the picture behind it not bent
		out->bend = 0.0f;
		out->dispersion = 0.0f;
	}
}

}	// namespace

void GlassLook_setBending( Int bending )
{
	theBending = ( bending >= 0 && bending < GLASS_BENDINGS ) ? bending : GLASS_BENDING_NORMAL;
}

Int GlassLook_bending( void )
{
	return theBending;
}

const char *GlassLook_bendingName( Int bending )
{
	static const char *const names[ GLASS_BENDINGS ] = { "Off", "Normal", "Strong" };
	return ( bending >= 0 && bending < GLASS_BENDINGS ) ? names[ bending ] : "Normal";
}

void GlassLook_setDarkLayer( Int percent )
{
	theDarkLayer = sharePercent( percent );
}

Int GlassLook_darkLayer( void )
{
	return theDarkLayer;
}

void GlassLook_setFrost( Int percent )
{
	theFrost = sharePercent( percent );
}

Int GlassLook_frost( void )
{
	return theFrost;
}

Real GlassLook_writingRing( void )
{
	return (Real)( GLASS_SHARE_FULL - theDarkLayer ) / (Real)GLASS_SHARE_FULL;
}

/** (G61) 2026-12-14: the Strike Groups gauge follows the HUD's glass, the one design for all of it,
	* or with that off a design of its own - its own Edge bending, Dark layer, Dark edge, Frost and
	* Frost edge, carried in its panel (GlassPanel::own) so the panel is drawn with them whenever it is drawn.  The look is
	* worked out from these five; GlassLook_get passes the HUD's. */
namespace
{
struct GlassSettings
{
	Int bending, dark, frost, darkEdge, frostEdge;
};

GlassSettings glassSettingsOf( const GlassPanel *panel )
{
	GlassSettings s;
	if( panel != NULL && panel->own )
	{
		s.bending = ( panel->ownBending >= 0 && panel->ownBending < GLASS_BENDINGS ) ? panel->ownBending : GLASS_BENDING_NORMAL;
		s.dark = sharePercent( panel->ownDark );
		s.frost = sharePercent( panel->ownFrost );
		s.darkEdge = sharePercent( panel->ownDarkEdge );
		s.frostEdge = sharePercent( panel->ownFrostEdge );
		return s;
	}
	s.bending = theBending;
	s.dark = theDarkLayer;
	s.frost = theFrost;
	s.darkEdge = theDarkEdge;
	s.frostEdge = theFrostEdge;
	return s;
}

void glassLookWith( Int look, Int kind, const GlassSettings &set, GlassLook *out )
{
	if( look < 0 || look >= GLASS_LOOKS )
		look = GLASS_LOOK_ICE;
	const LookColours &c = theLooks[ look ];
	memset( out, 0, sizeof( *out ) );
	setEdge( out, kind, set.bending );
	switch( kind )
	{
		default:
		case GLASS_SLAB:
		case GLASS_MENU:
			setTint( out, c.slab, c.slabAlpha );
			out->saturation = c.saturation;
			out->gain = c.gain;
			out->lift = c.lift;
			out->blur = c.blur;
			out->shadow = 0.30f;
			out->contour = 0.035f;
			if( kind == GLASS_MENU )
			{
				// (round 6) a window over everything: ice at 0.62 and frost 4.6, so its writing reads
				if( c.light )
					out->tintAlpha = 0.50f;
				else if( look == GLASS_LOOK_CLEAR )
					out->tintAlpha = 0.45f;
				else
					out->tintAlpha = c.slabAlpha > 0.62f ? c.slabAlpha : 0.62f;
				out->blur = look == GLASS_LOOK_CLEAR ? 3.0f : 4.6f;
			}
			break;
		case GLASS_WELL:
			if( c.light )
			{
				static const Real dark[ 3 ] = { 20, 24, 30 };
				setTint( out, dark, 0.62f );
			}
			else
			{
				static const Real deep[ 3 ] = { 4, 10, 18 };
				setTint( out, deep, 0.35f );
			}
			out->saturation = c.saturation < 1.0f ? c.saturation : 1.1f;
			out->gain = 1.0f;
			out->blur = 1.2f;
			break;
		case GLASS_BUTTON:
			setTint( out, c.button, c.light ? 0.22f : 0.10f );
			out->saturation = c.saturation < 1.0f ? c.saturation : 1.1f;
			out->gain = c.light ? 1.02f : 1.04f;
			out->lift = c.light ? 0.02f : 0.015f;
			out->blur = 0.8f;
			break;
		case GLASS_ON:
			setTint( out, c.on, c.light ? 0.72f : 0.34f );
			out->saturation = c.saturation < 1.0f ? c.saturation : 1.2f;
			out->gain = c.light ? 1.0f : 1.05f;
			out->lift = c.light ? 0.02f : 0.03f;
			out->blur = c.light ? 0.5f : 0.6f;
			break;
	}

	// the dark layer: the slab's, a window's and a well's tint, their middle darkened by their own shadow and
	// their richer colour, all thinned together; with less of it, very bright ground behind them is toned down a little
	// so pale writing still reads.  A button keeps its own light tint and an on button its colour.  The frost: every
	// kind's blur.  The rounded edge (setEdge) is untouched.
	out->innerShade = 1.0f;
	out->guard = 0.0f;
	if( kind != GLASS_BUTTON && kind != GLASS_ON )
	{
		const Real dark = (Real)set.dark / (Real)GLASS_SHARE_FULL;
		out->tintAlpha *= dark;
		out->saturation = 1.0f + ( out->saturation - 1.0f ) * dark;
		out->gain = 1.0f + ( out->gain - 1.0f ) * dark;
		out->lift *= dark;
		out->innerShade = dark;
		out->guard = 0.35f * ( 1.0f - dark );
	}
	// (2026-12-04 G4) the whole frost first: the renderer picks the way it frosts this kind by it, so the slider
	// never switches that way partway (a window's moved from one to the other at 32-33 %)
	out->blurFull = out->blur;
	out->blur *= (Real)set.frost / (Real)GLASS_SHARE_FULL;

	// (2026-12-05 G10) with more Frost the frost should reach out toward the edges, fading, with round
	// corners (it was square, and ended far from the edge); the dark layer one piece that follows the glass's
	// outline a little in from its edge, the money's crest with it (one section, with no light line in the middle),
	// its corners round.  On the slabs and the windows; a well, a button and an on button keep the older rule
	if( kind == GLASS_SLAB || kind == GLASS_MENU )
	{
		// (G10c) each as far in as its own setting says (Frost edge, Dark edge), whatever the frost or the dark layer
		out->frostInset = out->band * (Real)set.frostEdge / (Real)GLASS_SHARE_FULL;
		out->frostFade = out->band * 0.22f;
		out->darkInset = out->band * (Real)set.darkEdge / (Real)GLASS_SHARE_FULL * theDarkInsetTest;
		out->darkFade = out->band * 0.14f;
		out->fillRound = out->band * 0.55f;
	}
}
}	// namespace

void GlassLook_get( Int look, Int kind, GlassLook *out )
{
	glassLookWith( look, kind, glassSettingsOf( NULL ), out );
}

void GlassLook_getFor( const GlassPanel &panel, Int kind, GlassLook *out )
{
	glassLookWith( panel.look, kind, glassSettingsOf( &panel ), out );
}

Int GlassPanel_darkLayer( const GlassPanel &panel )
{
	return glassSettingsOf( &panel ).dark;
}

void GlassLook_setFrostEdge( Int percent )
{
	theFrostEdge = sharePercent( percent );
}

Int GlassLook_frostEdge( void )
{
	return theFrostEdge;
}

void GlassLook_setDarkEdge( Int percent )
{
	theDarkEdge = sharePercent( percent );
}

Int GlassLook_darkEdge( void )
{
	return theDarkEdge;
}

void GlassLook_setDarkInsetTest( Real share )
{
	theDarkInsetTest = share > 0.0f ? share : 1.0f;
}

Real GlassLook_darkInsetTest( void )
{
	return theDarkInsetTest;
}

UnsignedInt GlassLook_ink( Int look ) { return theLooks[ ( look >= 0 && look < GLASS_LOOKS ) ? look : 0 ].ink; }
UnsignedInt GlassLook_subInk( Int look ) { return theLooks[ ( look >= 0 && look < GLASS_LOOKS ) ? look : 0 ].subInk; }
UnsignedInt GlassLook_accent( Int look ) { return theLooks[ ( look >= 0 && look < GLASS_LOOKS ) ? look : 0 ].accent; }

const char *GlassLook_name( Int look )
{
	return ( look >= 0 && look < GLASS_LOOKS ) ? theLooks[ look ].name : "";
}

Int GlassLook_fromName( const char *name )
{
	if( name == NULL )
		return -1;
	for( Int i = 0; i < GLASS_LOOKS; ++i )
	{
		const char *a = name, *b = theLooks[ i ].name;
		while( *a && *b && ( *a | 0x20 ) == ( *b | 0x20 ) )
		{
			++a;
			++b;
		}
		if( *a == 0 && *b == 0 )
			return i;
	}
	return -1;
}

void GlassPanel_init( GlassPanel *panel, Int kind, Int look )
{
	memset( panel, 0, sizeof( *panel ) );
	panel->kind = kind;
	panel->look = look;
	// a slab stands on the battlefield; everything else lies on the glass or the interface drawn already
	panel->over = kind != GLASS_SLAB;
}

Bool GlassPanel_addBox( GlassPanel *panel, Real x0, Real y0, Real x1, Real y1, Real radius )
{
	if( panel->shapes >= GLASS_SHAPE_LIMIT || x1 <= x0 || y1 <= y0 )
		return FALSE;
	GlassShape &s = panel->shape[ panel->shapes++ ];
	s.x0 = x0;
	s.y0 = y0;
	s.x1 = x1;
	s.y1 = y1;
	const Real half = ( x1 - x0 < y1 - y0 ? x1 - x0 : y1 - y0 ) * 0.5f;
	s.radius = radius < 0.0f ? 0.0f : ( radius > half ? half : radius );
	return TRUE;
}

Bool GlassPanel_addCircle( GlassPanel *panel, Real cx, Real cy, Real r )
{
	return GlassPanel_addBox( panel, cx - r, cy - r, cx + r, cy + r, r );
}

Bool GlassPanel_addLight( GlassPanel *panel, Real x0, Real y0, Real x1, Real y1, Real radius, UnsignedInt argb,
													Real reach, Real inside, Real rim )
{
	if( panel->lights >= GLASS_LIGHT_LIMIT )
		return FALSE;
	GlassLight &l = panel->light[ panel->lights++ ];
	l.x0 = x0;
	l.y0 = y0;
	l.x1 = x1;
	l.y1 = y1;
	l.radius = radius;
	l.reach = reach > 1.0f ? reach : 1.0f;
	l.r = ( ( argb >> 16 ) & 0xFF ) / 255.0f;
	l.g = ( ( argb >> 8 ) & 0xFF ) / 255.0f;
	l.b = ( argb & 0xFF ) / 255.0f;
	l.inside = inside;
	l.rim = rim;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
// The lettering and the pictures
//-------------------------------------------------------------------------------------------------
namespace
{
Bool theFontsTried = FALSE;
Bool theFontsIn = FALSE;

void installFonts( void )
{
	if( theFontsTried || TheGlobalLanguageData == NULL )
		return;
	theFontsTried = TRUE;
	static const char *const files[] =
	{
		"Inter-Regular.otf", "Inter-Medium.otf", "Inter-SemiBold.otf", "Inter-Bold.otf", "Inter-ExtraBold.otf",
	};
	Int in = 0;
	for( Int i = 0; i < (Int)( sizeof( files ) / sizeof( files[ 0 ] ) ); ++i )
	{
		AsciiString path;
		path.format( "Frames\\FrostedGlass\\Fonts\\%s", files[ i ] );
		if( TheGlobalLanguageData->installFont( path ) )
			++in;
	}
	theFontsIn = in > 0;
	DEBUG_LOG( ( "FROSTED GLASS: %d of the Inter font files installed\n", in ) );
}

/** (2026-12-11 G23) The HUD's font families: a face for each weight the pictures ask for (400, 500, 600, 700, 800),
	* whether that one is drawn bold, and a font file of the family's own that the game brings (Frames\Fonts) and installs
	* the first time the family is picked - a family without one is the game's or Windows' own.  Inter's are its own
	* families (Regular and Bold one, the other weights each their own); one weight of its own (Montserrat Alternates
	* SemiBold, Marmelad) takes the bold the font system makes for the heavier ones. */
struct GlassFamily
{
	const char *key;
	const WideChar *name;
	const char *face[ 5 ];
	Bool bold[ 5 ];
	const char *file;
};
const GlassFamily theGlassFamilies[] =
{
	{ "Inter", u"Inter (default)", { "Inter", "Inter Medium", "Inter SemiBold", "Inter", "Inter ExtraBold" }, { FALSE, FALSE, FALSE, TRUE, FALSE }, NULL },
	{ "Arial", u"Arial", { "Arial", "Arial", "Arial", "Arial", "Arial" }, { FALSE, FALSE, TRUE, TRUE, TRUE }, NULL },
	{ "Generals", u"Generals", { "Generals", "Generals", "Generals", "Generals", "Generals" }, { FALSE, FALSE, TRUE, TRUE, TRUE }, NULL },
	{ "TimesNewRoman", u"Times New Roman", { "Times New Roman", "Times New Roman", "Times New Roman", "Times New Roman", "Times New Roman" },
		{ FALSE, FALSE, TRUE, TRUE, TRUE }, NULL },
	{ "CourierNew", u"Courier New", { "Courier New", "Courier New", "Courier New", "Courier New", "Courier New" },
		{ FALSE, FALSE, TRUE, TRUE, TRUE }, NULL },
	// (G475) free fonts (OFL) in the places of three that may not be passed on (theGlassFamiliesBefore), under the keys those
	// were saved by, so that a HudLayout.ini of before still finds its font's nearest
	{ "Revans", u"Philosopher", { "Philosopher", "Philosopher", "Philosopher", "Philosopher", "Philosopher" },
		{ TRUE, TRUE, TRUE, TRUE, TRUE }, "Philosopher_700Bold.ttf" },
	{ "Lequire", u"Montserrat Alternates", { "Montserrat Alternates SemiBold", "Montserrat Alternates SemiBold", "Montserrat Alternates SemiBold",
		"Montserrat Alternates SemiBold", "Montserrat Alternates SemiBold" }, { FALSE, FALSE, FALSE, TRUE, TRUE }, "MontserratAlternates_600SemiBold.ttf" },
	{ "QuadratSerialLight", u"Marmelad", { "Marmelad", "Marmelad", "Marmelad", "Marmelad", "Marmelad" },
		{ FALSE, FALSE, FALSE, TRUE, TRUE }, "Marmelad_400Regular.ttf" },
};
const Int GLASS_FAMILIES = (Int)( sizeof( theGlassFamilies ) / sizeof( theGlassFamilies[ 0 ] ) );
/// (G475) the three fonts of before: used on, name and all, on a PC where their files still lie in Frames\Fonts
const GlassFamily theGlassFamiliesBefore[] =
{
	{ "Revans", u"Revans Medium", { "Revans Medium", "Revans Medium", "Revans Medium", "Revans Medium", "Revans Medium" },
		{ FALSE, FALSE, FALSE, TRUE, TRUE }, "Revans-Medium.otf" },
	{ "Lequire", u"Lequire", { "Lequire DEMO", "Lequire DEMO", "Lequire DEMO", "Lequire DEMO", "Lequire DEMO" },
		{ FALSE, FALSE, FALSE, TRUE, TRUE }, "Lequire.otf" },
	{ "QuadratSerialLight", u"Quadrat Serial Light", { "Quadrat-Serial-Light", "Quadrat-Serial-Light", "Quadrat-Serial-Light",
		"Quadrat-Serial-Light", "Quadrat-Serial-Light" }, { FALSE, FALSE, FALSE, TRUE, TRUE }, "quadrat-serial-light-regular.ttf" },
};

/// (G475) the family as this PC has it: the one of before where its file is there, else the one in the list.  Looked up once
const GlassFamily &glassFamily( Int family )
{
	static const GlassFamily *chosen[ GLASS_FAMILIES ];
	if( chosen[ family ] == NULL )
	{
		const GlassFamily *pick = &theGlassFamilies[ family ];
		for( size_t i = 0; i < sizeof( theGlassFamiliesBefore ) / sizeof( theGlassFamiliesBefore[ 0 ] ); ++i )
		{
			AsciiString path;
			path.format( "Frames\\Fonts\\%s", theGlassFamiliesBefore[ i ].file );
			if( strcmp( theGlassFamiliesBefore[ i ].key, pick->key ) == 0 && TheLocalFileSystem != NULL
				&& TheLocalFileSystem->doesFileExist( path.str() ) )
				pick = &theGlassFamiliesBefore[ i ];
		}
		chosen[ family ] = pick;
	}
	return *chosen[ family ];
}
Int theGlassFamily = 0;
Bool theGlassFamilyFileTried[ 16 ];

Int glassWeightSlot( Int weight )
{
	return weight >= 800 ? 4 : ( weight >= 700 ? 3 : ( weight >= 600 ? 2 : ( weight >= 500 ? 1 : 0 ) ) );
}

/// the family's own file, installed for the game once (its face is Windows' if the file is not there)
void installFamily( Int family )
{
	if( family <= 0 || family >= GLASS_FAMILIES || family >= 16 || theGlassFamilyFileTried[ family ] || TheGlobalLanguageData == NULL )
		return;
	theGlassFamilyFileTried[ family ] = TRUE;
	if( glassFamily( family ).file == NULL )
		return;
	AsciiString path;
	path.format( "Frames\\Fonts\\%s", glassFamily( family ).file );
	const Bool in = TheGlobalLanguageData->installFont( path );
	DEBUG_LOG( ( "HUD FONT: %s %s\n", path.str(), in ? "installed" : "not there - Windows' own face, if it has one" ) );
}
}	// namespace

Int GlassFont_families( void )
{
	return GLASS_FAMILIES;
}

const WideChar *GlassFont_familyName( Int family )
{
	return family >= 0 && family < GLASS_FAMILIES ? glassFamily( family ).name : u"";
}

const char *GlassFont_familyKey( Int family )
{
	return family >= 0 && family < GLASS_FAMILIES ? theGlassFamilies[ family ].key : "";
}

Int GlassFont_familyOfKey( const char *key )
{
	if( key != NULL )
	{
		const AsciiString wanted( key );
		for( Int i = 0; i < GLASS_FAMILIES; i++ )
			if( wanted.compareNoCase( theGlassFamilies[ i ].key ) == 0 )
				return i;
	}
	return 0;
}

Int GlassFont_family( void )
{
	return theGlassFamily;
}

void GlassFont_setFamily( Int family )
{
	if( family < 0 || family >= GLASS_FAMILIES || family == theGlassFamily )
		return;
	theGlassFamily = family;
	DEBUG_LOG( ( "HUD FONT: %s\n", theGlassFamilies[ family ].key ) );
}

extern void HudFont_ensureLoaded( void );		// ControlBar.cpp: HudLayout.ini read, its "Font" picked

GameFont *GlassFont_getIn( Int family, Real pixels, Int weight )
{
	if( TheWindowManager == NULL )
		return NULL;
	installFonts();
	if( family < 0 || family >= GLASS_FAMILIES )
		family = 0;
	installFamily( family );
	// GDI's em at 96 dots an inch: a point is 4/3 of a pixel
	Int points = REAL_TO_INT_FLOOR( pixels * 0.75f + 0.5f );
	if( points < 4 )
		points = 4;
	if( family == 0 && !theFontsIn )
		return TheWindowManager->winFindFont( TheGlobalLanguageData->m_defaultWindowFont.name, points, weight >= 600 );
	const Int slot = glassWeightSlot( weight );
	return TheWindowManager->winFindFont( AsciiString( glassFamily( family ).face[ slot ] ), points, glassFamily( family ).bold[ slot ] );
}

GameFont *GlassFont_get( Real pixels, Int weight )
{
	static Bool asked = FALSE;
	if( !asked )
	{
		asked = TRUE;
		HudFont_ensureLoaded();
	}
	return GlassFont_getIn( theGlassFamily, pixels, weight );
}

GameFont *HudFont_plain( const char *face, Int points, Bool bold )
{
	if( TheFontLibrary == NULL )
		return NULL;
	static Bool asked = FALSE;
	if( !asked )
	{
		asked = TRUE;
		HudFont_ensureLoaded();
	}
	if( theGlassFamily <= 0 || theGlassFamily >= GLASS_FAMILIES )
		return TheFontLibrary->getFont( AsciiString( face ), points, bold );
	installFamily( theGlassFamily );
	const Int slot = glassWeightSlot( bold ? 700 : 400 );
	return TheFontLibrary->getFont( AsciiString( glassFamily( theGlassFamily ).face[ slot ] ), points, glassFamily( theGlassFamily ).bold[ slot ] );
}

const Image *GlassIcon_get( const char *name )
{
	if( TheMappedImageCollection == NULL || name == NULL )
		return NULL;
	/* (G268) The same few names every picture, dozens of times each: the last answers by where the name stands.  The collection keeps
		 its images for as long as it is there. */
	struct IconMemo
	{
		const char *asked;
		const ImageCollection *collection;
		const Image *image;
		char name[ 40 ];
	};
	static IconMemo s_memos[ 128 ];
	const size_t place = (size_t)name;
	IconMemo &memo = s_memos[ ( ( place >> 3 ) ^ ( place >> 10 ) ) & 127 ];
	if( memo.asked == name && memo.collection == TheMappedImageCollection && strcmp( memo.name, name ) == 0 )
		return memo.image;
	AsciiString full( "Glass_" );
	full.concat( name );
	const Image *image = TheMappedImageCollection->findImageByName( full );
	const size_t length = strlen( name );
	if( image != NULL && length < sizeof( memo.name ) )
	{
		memo.asked = name;
		memo.collection = TheMappedImageCollection;
		memo.image = image;
		memcpy( memo.name, name, length + 1 );
	}
	return image;
}

//-------------------------------------------------------------------------------------------------
// The writing and the glyphs on clear glass
//-------------------------------------------------------------------------------------------------
namespace
{
const Int theAround[ 8 ][ 2 ] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };

/// the soft dark ring for something drawn in 'colour': its step (about six tenths of a unit - a pixel at 1440 lines,
/// two on a 4K screen), the ring's alpha and the alpha of the copy a little under it; FALSE when it needs none: the
/// glass keeps all its dark layer, or the colour is itself dark (dark writing stands on an on button's colour, or on
/// the Light look's pale glass)
Bool glassRing( UnsignedInt colour, Real ringStrength, Real underStrength, Int *step, UnsignedInt *ringAlpha, UnsignedInt *underAlpha )
{
	const Real need = GlassLook_writingRing();
	const UnsignedInt alpha = colour >> 24;
	const UnsignedInt r = ( colour >> 16 ) & 0xFF, g = ( colour >> 8 ) & 0xFF, b = colour & 0xFF;
	if( need <= 0.01f || alpha == 0 || r * 299 + g * 587 + b * 114 < 64000u )
		return FALSE;
	const Real share = need * (Real)alpha / 255.0f;
	*ringAlpha = (UnsignedInt)REAL_TO_INT_FLOOR( ringStrength * share + 0.5f );
	*underAlpha = (UnsignedInt)REAL_TO_INT_FLOOR( underStrength * share + 0.5f );
	*step = 1;
	if( TheDisplay != NULL && TheDisplay->getHeight() > 0 )
		*step = MAX( 1, REAL_TO_INT_FLOOR( 0.6f * GlassUnit( (Real)TheDisplay->getHeight() ) + 0.5f ) );
	return *ringAlpha > 0 || *underAlpha > 0;
}
}	// namespace

void GlassText_draw( DisplayString *text, Int x, Int y, UnsignedInt colour, UnsignedInt dropColour, Int dropX, Int dropY )
{
	if( text == NULL )
		return;
	Int step = 1;
	UnsignedInt ringAlpha = 0, underAlpha = 0;
	if( glassRing( colour, 150.0f, 90.0f, &step, &ringAlpha, &underAlpha ) )
	{
		if( underAlpha > 0 )
			text->draw( x, y + 2 * step, (Color)( underAlpha << 24 ), (Color)0, 0, 0 );
		if( ringAlpha > 0 )
			for( Int i = 0; i < 8; ++i )
				text->draw( x + theAround[ i ][ 0 ] * step, y + theAround[ i ][ 1 ] * step, (Color)( ringAlpha << 24 ), (Color)0, 0, 0 );
	}
	text->draw( x, y, (Color)colour, (Color)dropColour, dropX, dropY );
}

Bool GlassIcon_isGlyph( const char *name )
{
	if( name == NULL )
		return FALSE;
	static const char *const shapes[] = { "Knob", "Switch", "Glow", "Tile", "Badge", "RackDot" };
	for( Int i = 0; i < (Int)( sizeof( shapes ) / sizeof( shapes[ 0 ] ) ); ++i )
		if( strstr( name, shapes[ i ] ) != NULL )
			return FALSE;
	return TRUE;
}

void GlassIcon_draw( const Image *image, Int x0, Int y0, Int x1, Int y1, UnsignedInt colour )
{
	if( image == NULL || TheDisplay == NULL )
		return;
	Int step = 1;
	UnsignedInt ringAlpha = 0, underAlpha = 0;
	if( glassRing( colour, 110.0f, 70.0f, &step, &ringAlpha, &underAlpha ) )
	{
		// the glyph in black at the ring's alpha: its own shape, a pixel or so round it
		if( underAlpha > 0 )
			TheDisplay->drawImage( image, x0, y0 + 2 * step, x1, y1 + 2 * step, (Color)( underAlpha << 24 ) );
		if( ringAlpha > 0 )
			for( Int i = 0; i < 8; ++i )
			{
				const Int dx = theAround[ i ][ 0 ] * step, dy = theAround[ i ][ 1 ] * step;
				TheDisplay->drawImage( image, x0 + dx, y0 + dy, x1 + dx, y1 + dy, (Color)( ringAlpha << 24 ) );
			}
	}
	TheDisplay->drawImage( image, x0, y0, x1, y1, (Color)colour );
}
