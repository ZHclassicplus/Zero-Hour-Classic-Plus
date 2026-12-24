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

// (2026-12-04) Frosted Glass: the bar's pieces drawn as glass over the battlefield instead of a
// painting.  What is behind a piece shows through it, blurred (frosted), tinted and a little more
// colourful; near its edge the picture behind bends the way it does through the rounded edge of a thick
// pane; a thin light catches the top left of the edge; a soft shadow falls under it.  Nothing on the
// glass changes when the mouse is over it except a thin gold line round its edge.  An alarm's light
// spreads a little way into the glass round the lamp and catches the edge near it.
//
// A panel is up to GLASS_SHAPE_LIMIT rounded rectangles (a circle is a square with half its side as its
// radius) melted into one piece of glass: two that overlap, or come within the melt distance, flow into
// each other with a fillet rather than a corner.  Everything is in screen pixels.
//
// The looks are the replay bar's (round 3): Ice (its look A), Grey, Clear, Red (China), Blue (America),
// Light.  Each look has four kinds of glass: the slab a piece stands on, a well sunk into it (a picture's
// or an empty button's place), a button on it, and a button that is on (pressed in, the speed playing).
//
// Display::drawGlass draws one panel.  Only the Direct3D 11 renderer can read what is behind the
// interface; under Direct3D 9 (-d3d9) and on the other platforms a panel is a plain tinted backing.

#pragma once

#ifndef __GLASSPANEL_H_
#define __GLASSPANEL_H_

#include "Lib/BaseType.h"

enum
{
	GLASS_SHAPE_LIMIT = 16,		///< rounded rectangles in one panel
	GLASS_LIGHT_LIMIT = 2,		///< alarm lights in one panel
};

enum GlassKind
{
	GLASS_SLAB = 0,		///< the piece itself, on the battlefield: it bends the battlefield, never the glass beside it
	GLASS_WELL,				///< sunk into the slab: a picture's place, an empty button
	GLASS_BUTTON,			///< a button standing on the slab
	GLASS_ON,					///< a button that is on
	GLASS_MENU,				///< a window over everything (the General's Promotion, Edit Mode, a menu, a bubble): a slab
										///< with a heavier frost, so writing on it reads; it bends what is drawn under it

	GLASS_KINDS
};

enum GlassLookIndex
{
	GLASS_LOOK_ICE = 0,		///< the replay bar's look A: dark, a cool blue
	GLASS_LOOK_GREY,			///< no colour at all
	GLASS_LOOK_CLEAR,			///< very see-through
	GLASS_LOOK_RED,				///< China's
	GLASS_LOOK_BLUE,			///< America's
	GLASS_LOOK_LIGHT,			///< pale glass, dark writing

	GLASS_LOOKS
};

/// one rounded rectangle of a panel, in screen pixels
struct GlassShape
{
	Real x0, y0, x1, y1;
	Real radius;
};

/// an alarm's lamp on a panel: its light spreads into the glass round it and catches the edge near it
struct GlassLight
{
	Real x0, y0, x1, y1, radius;		///< the lamp itself
	Real reach;											///< how far into the glass its light goes, pixels
	Real r, g, b;										///< its colour, 0-1
	Real inside;										///< how strong it is in the glass (0.2-0.35 is subtle)
	Real rim;												///< how much of it the edge catches
};

/// how one kind of glass looks, in the replay bar's units: a unit is a 864th of the screen's height.  The edge is
/// round 6's (lg6.glass_pass_lens): u runs from 0 where the rounded edge starts, 'band' in from the edge, to 1 on
/// the edge itself; the picture behind is fetched from band * bend * (1 - sqrt(1 - (0.985 u)^2)) further out, red a
/// little further and blue a little less (dispersion); the middle is frosted ('blur'), the rounded edge clear
/// ('edgeBlur'), and the glass's tint thins toward the edge to tintKeep of itself.
struct GlassLook
{
	Real tint[ 3 ];			///< 0-1
	Real tintAlpha;
	Real tintKeep;			///< the tint left on the very edge, a share of tintAlpha
	Real saturation;
	Real gain;
	Real lift;
	Real blur;					///< units: how frosted the middle is
	Real edgeBlur;			///< units: how frosted the rounded edge is
	Real band;					///< units: how wide the rounded edge is
	Real bend;					///< how far the rounded edge bends the picture behind it, in bands
	Real dispersion;		///< the colours of the bent edge pulled a little apart
	Real spec;					///< the light catching the top left of the edge
	Real spec2;					///< ...and the bottom right
	Real spec0;					///< ...all round
	Real rimWidth;			///< units
	Real bevelLight;		///< the rounded edge lit toward the light
	Real bevelShade;		///< ...and shaded away from it
	Real edge;					///< a faint glow just inside the edge
	Real shadow;				///< the shadow under it (slabs and windows only), 0-1
	Real contour;				///< a faint dark line just outside its edge (slabs and windows only)
	Real innerShade;		///< how much of that shadow darkens its own middle: 1 as the pictures, less with less dark layer
	Real guard;					///< how much very bright ground behind it is toned down, so pale writing still reads; 0 none
	Real blurFull;			///< (2026-12-04 G4) the blur at Frost 100 %: the way a kind is frosted is chosen by it, never
											///< by the Frost slider, so moving Frost only ever changes how much
	// (2026-12-05 G10) the frost and the dark layer each stop at their own rounded edge, in units: how far in from the
	// glass's edge (0: the shader's older rule, from the rounded edge's depth), how soft, and their corners' least radius
	Real frostInset;		///< nearer the edge the more Frost
	Real frostFade;
	Real darkInset;
	Real darkFade;
	Real fillRound;
};

/// (G10, the test build's pictures only) how far in the dark layer starts, a share of its usual distance (1: as played)
void GlassLook_setDarkInsetTest( Real share );
Real GlassLook_darkInsetTest( void );

/// (2026-12-05 G10c) how far in from
/// the glass's edge the frost and the dark layer start, percent: 0 right at the edge, 100 the whole rounded edge's width
/// in, and never so far that a thin part of the glass loses all of it (the shader keeps each shape's middle)
enum { GLASS_FROST_EDGE_DEFAULT = 40, GLASS_DARK_EDGE_DEFAULT = 30 };
void GlassLook_setFrostEdge( Int percent );
Int GlassLook_frostEdge( void );
void GlassLook_setDarkEdge( Int percent );
Int GlassLook_darkEdge( void );

struct GlassPanel
{
	GlassShape shape[ GLASS_SHAPE_LIMIT ];
	Int shapes;
	Real melt;											///< how far apart two shapes still flow into each other, pixels; 0 none
	Int kind;												///< GlassKind
	Int look;												///< GlassLookIndex
	Bool gold;											///< the mouse is over it: the thin gold line round its edge
	Bool over;											///< it lies on other glass or the interface: it bends what is drawn under it
																	///< now (GlassPanel_init: every kind but GLASS_SLAB)
	Real outline;										///< 0, or a thin coloured line round the edge (a tile that can be bought):
	UnsignedInt outlineColour;			///< ...this wide in units, in this colour (0xAARRGGBB)
	GlassLight light[ GLASS_LIGHT_LIMIT ];
	Int lights;
	UnsignedInt colour;							///< (2026-12-04 G4) 0, or the bar's own glass colour (0xFFRRGGBB): a slab's tinted
																	///< layer takes it, strongest in its middle and fading
																	///< out toward its edges (G61) 2026-12-14: TRUE, the
	/// panel is glass of its own design (the Strike Groups gauge with "Same glass as the
	/// HUD" off) - its Edge bending (GLASS_BENDING_*), Dark layer, Dark edge, Frost and Frost edge (percent) are these, not
	/// the HUD's.  GlassPanel_init: FALSE
	Bool own;
	Int ownBending, ownDark, ownDarkEdge, ownFrost, ownFrostEdge;
};

/// an empty panel of the kind and look given
extern void GlassPanel_init( GlassPanel *panel, Int kind, Int look );
/// a rounded rectangle added to it (FALSE when it is full)
extern Bool GlassPanel_addBox( GlassPanel *panel, Real x0, Real y0, Real x1, Real y1, Real radius );
extern Bool GlassPanel_addCircle( GlassPanel *panel, Real cx, Real cy, Real r );
/// an alarm's lamp on it, lit in the colour given (0xAARRGGBB)
extern Bool GlassPanel_addLight( GlassPanel *panel, Real x0, Real y0, Real x1, Real y1, Real radius, UnsignedInt argb,
																 Real reach, Real inside, Real rim );
/// how a kind of glass of a look looks
extern void GlassLook_get( Int look, Int kind, GlassLook *out );
/// (G61) the look a panel is drawn in: its own settings when it has them (GlassPanel::own), else the HUD's
extern void GlassLook_getFor( const GlassPanel &panel, Int kind, GlassLook *out );
extern Int GlassPanel_darkLayer( const GlassPanel &panel );		///< (G61) its Dark layer, percent: its own or the HUD's
/// the writing on a look's glass: the main colour and the quieter one, 0xAARRGGBB
extern UnsignedInt GlassLook_ink( Int look );
extern UnsignedInt GlassLook_subInk( Int look );
extern UnsignedInt GlassLook_accent( Int look );
/// "Ice", "Grey" ... and back (-1 for a name it does not know)
extern const char *GlassLook_name( Int look );
extern Int GlassLook_fromName( const char *name );
/// a unit of the replay bar's in pixels on a screen this many lines high
inline Real GlassUnit( Real screenHeight ) { return screenHeight / 864.0f; }

/// (2026-12-04, round 6) how far the rounded edges bend the picture behind them: 0 not at all, 1 normal,
/// 2 strong (HUD Edit Mode's "Edge bending", saved with the layout)
enum { GLASS_BENDING_OFF = 0, GLASS_BENDING_NORMAL, GLASS_BENDING_STRONG, GLASS_BENDINGS };
extern void GlassLook_setBending( Int bending );
extern Int GlassLook_bending( void );
extern const char *GlassLook_bendingName( Int bending );		///< "Off", "Normal", "Strong"

/// (2026-12-04) the glass can be made as good as clear and
/// still be seen to be glass: the dark layer and the frost of all the
/// glass, each 0-100 percent, 100 the look as it is (HUD Edit Mode's Glass window and the replay bar's Glass page,
/// saved with the layout as GlassDarkLayer and GlassFrost).  The dark layer is the tint inside the glass, its middle
/// darkened by its own shadow and its richer colour; at 0 there is none and the glass is clear.  The frost is how
/// blurred its middle is; at 0 the middle is sharp.  The rounded edge, its bend, its light and the shadow under the
/// glass stay as they are.  The buttons' own light tint and an on button's colour stay too.
enum { GLASS_SHARE_FULL = 100 };
extern void GlassLook_setDarkLayer( Int percent );
extern Int GlassLook_darkLayer( void );
extern void GlassLook_setFrost( Int percent );
extern Int GlassLook_frost( void );
/// how much the writing on the glass needs its soft ring to read, 0-1: 0 while the glass keeps all its dark layer
extern Real GlassLook_writingRing( void );

/// the writing on the glass, at x, y (DisplayString::draw's corner), in 'colour' (0xAARRGGBB) with its own shadow as
/// given: when the glass has less of its dark layer, a soft dark ring goes under the writing first - eight copies
/// about a pixel round it and one a little under it - so it reads on the ground behind the clear glass (writing that
/// is itself dark stands on an on button's colour, or the Light look's pale glass, and gets none).  With all of the
/// dark layer it is exactly the plain draw.
class DisplayString;
extern void GlassText_draw( DisplayString *text, Int x, Int y, UnsignedInt colour, UnsignedInt dropColour = 0,
														Int dropX = 0, Int dropY = 0 );

/// the pictures' lettering: Inter (SIL Open Font License), which the glass style brings in Frames\FrostedGlass\Fonts
/// and installs for the game the first time it is asked for.  'pixels' is the letters' size as the pictures give it
/// (CSS px, the em), on this screen; 'weight' 400 regular, 500 medium, 600 semibold, 700 bold, 800 extra bold.
/// Never NULL while the window manager is up: without the files it is the game's own window font.
class GameFont;
extern GameFont *GlassFont_get( Real pixels, Int weight );

/// (2026-12-11 G23) one font for the whole interface, picked by the player, the small menus with it; what is in
/// capitals and what is not stays as it was.  The HUD's lettering in one family of a few: Inter (default), the
/// games' own (Arial, Generals, Times New Roman, Courier New) and three more (G475: Philosopher, Montserrat Alternates,
/// Marmelad, or the three of before where their files still are); the sizes stay.
/// HUD Edit Mode's main window picks it (HudLayout.ini "Font"); every glass word (GlassFont_get) and Edit Mode's plain
/// look's words (HudFont_plain) are in it.
extern Int GlassFont_families( void );
extern const WideChar *GlassFont_familyName( Int family );		///< as the menu says it: "Inter (default)", "Arial", ...
extern const char *GlassFont_familyKey( Int family );				///< as HudLayout.ini keeps it
extern Int GlassFont_familyOfKey( const char *key );				///< 0 (the default) for one not known
extern Int GlassFont_family( void );
extern void GlassFont_setFamily( Int family );
extern GameFont *GlassFont_getIn( Int family, Real pixels, Int weight );	///< in that family, whichever is picked (the list's own)
/// a word the HUD writes in a face of the game's own (Edit Mode's plain look in Arial): that face with the default family,
/// the family's own with any other
extern GameFont *HudFont_plain( const char *face, Int points, Bool bold );

/// a picture of the glass style's own, MappedImage Glass_<name> in Frames\FrostedGlass\Style.ini (white on
/// transparent unless its name says otherwise), NULL when there is none
class Image;
extern const Image *GlassIcon_get( const char *name );
/// such a picture drawn in the box given, tinted 'colour', with the same soft ring as the writing when the
/// glass has less of its dark layer (its own shape in black, a pixel or so round it); with all of the dark layer it is
/// exactly Display::drawImage
extern void GlassIcon_draw( const Image *image, Int x0, Int y0, Int x1, Int y1, UnsignedInt colour );
/// whether the style's picture of this name (with or without "Glass_") is a glyph, which gets that ring, rather than a
/// shape of the glass's own, which does not: a knob, a switch, a glow, a tile's gloss or frame, a key plate, a lamp
extern Bool GlassIcon_isGlyph( const char *name );

#endif // __GLASSPANEL_H_
