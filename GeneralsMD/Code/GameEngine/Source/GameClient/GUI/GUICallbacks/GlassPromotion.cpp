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

// FILE: GlassPromotion.cpp ////////////////////////////////////////////////////////////////////////
// (2026-12-04, round 6) The General's Promotion window in Frosted Glass (GameClient/GlassPromotion.h).
//
// The windows of GeneralsExpPoints.wnd stay what they are - the same buttons buy the same powers, the same
// keys pick them, the same static texts are filled by ControlBar::populatePurchaseScience - and only their
// drawing is ours while the bar wears Frosted Glass: every window keeps its own draw function and tooltip,
// and ours hands back to them under every other style.  So does their place: under glass the tiles, the
// points, Done and the texts stand where the picture "R6 B - General's Promotion in glass" has them (the
// design's numbers below, at 1440 lines, measured from the window's top left and scaled with it), and they
// go back to where the layout put them the moment the bar wears another style.
//
// The picture's layers, in the order drawn:
//   GenExpParent   the window as a pane of glass (GLASS_MENU), a well sunk into it for every tile's place
//                  (an empty place stays a dark glass tile), and - the mouse over a tile - the glass bubble
//                  over the window with the power's name, its cost and what it does
//   a tile         its picture with rounded corners; bought: a green tick in its corner; can be bought now:
//                  a thin blue edge; not yet: grey and dark, with a lock; the key that buys it in its corner
//                  as on the command bar; the mouse over it: the thin gold line round it, nothing lights up
//   the points     a glass box, the number big and yellow, "Points" under it
//   Done           a glass pill (ButtonExit), the gold line under the mouse
//   the labels     "RANK REQUIRED (middle dot) 1 STAR GENERAL", spaced capitals
//   the title      the rank ("3 Star General", SCIENCE:Rank%d) and five stars, as many gold as the rank
// Watching somebody else (a replay, an observer) it is the read-out it always was: every button stays
// disabled by ControlBar, and the tiles show that general's own state.
// (2026-12-05) HUD Edit Mode places and sizes the window as one of its pieces (ControlBar::
// placePurchaseScienceForHud, GlassPromotion_relaid) and gives its pane and its bubble a glass colour of their
// own (PromotionsGlassColour); everything here goes by the window's size, so it all comes along.
// (2026-12-11; G19) The powers path (GeneralsExpPoints.cpp): two buttons of ours in the window, made here as it
// is laid out - Path (Save while picking) at the right end of the rank's line, Clear (only while picking) at its left
// end; glass pills like Done under glass, plain buttons under every other style - and on every power on the path its
// place in it, a small plate in the tile's bottom right corner: gold for the one the next point buys, dark for the
// rest (quieter once bought).  Under every style.
// (G69) The window's lights, under every style: the path's glow behind the picked pictures, the frame lights on them, the
// points' pulse and a promotion's star (drawPathGlow, drawFrameLights, drawPointsPulse, drawTitle).  (G70) The path's
// profiles: Profile beside Clear while picking, and its menu over the window (profileMenu*).

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "Common/NameKeyGenerator.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/Science.h"
#include "GameClient/Color.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GlassPanel.h"
#include "GameClient/GlassPromotion.h"
#include "GameClient/Image.h"
#include "GameClient/Mouse.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/InGameUI.h"
#include "GameClient/KeyDefs.h"
#include "Common/AudioEventRTS.h"
#include "Common/GameAudio.h"

#include <math.h>
#include <wctype.h>

namespace
{

//-------------------------------------------------------------------------------------------------
// The design (round 6): pixels on a 1440 line screen, where GenExpParent is
// 722.67 x 797.33 (542 x 598 at 1920x1080, at the command bar's scale); from the window's top left.
//-------------------------------------------------------------------------------------------------
const Real DESIGN_HEIGHT		= 797.3333f;
const Real WINDOW_CORNER		= 30.0f;

const Real TILE_X0					= 26.0f;		///< the first column's left
const Real TILE_PITCH_X			= 136.0f;		///< one column to the next
const Real TILE_W						= 124.0f;
const Real TILE_H						= 98.0f;
const Real TILE_CORNER			= 14.0f;
const Real ROW_1_Y					= 56.0f;		///< the 1 point row
const Real ROW_3_Y					= 208.0f;		///< the 3 point block's first row
const Real ROW_3_PITCH			= 110.0f;
const Real ROW_8_Y					= 580.0f;		///< the 5 star row

const Real LABEL_X					= 28.0f;
const Real LABEL_W					= 600.0f;
const Real LABEL_H					= 28.0f;
const Real LABEL_Y[ 3 ]			= { 18.0f, 170.0f, 542.0f };
const Real LABEL_PX					= 17.0f;		///< Inter 800, letter spaced .12em
const Real LABEL_SPACING		= 0.12f;

const Real POINTS_X0				= 576.0f;
const Real POINTS_Y0				= 56.0f;
const Real POINTS_X1				= 696.0f;
const Real POINTS_Y1				= 154.0f;
const Real POINTS_CORNER		= 18.0f;

const Real DONE_X0					= 576.0f;
const Real DONE_Y0					= 605.0f;
const Real DONE_X1					= 696.0f;
const Real DONE_Y1					= 653.0f;
const Real DONE_CORNER			= 24.0f;

// (2026-12-11; G19) the powers path's pills, in the rank's band at the window's foot: Path under Done in the right
// corner, Clear in the left one while picking; the rank and its stars keep the middle between them
const Real PATH_X0					= 576.0f;
const Real PATH_X1					= 696.0f;
const Real CLEAR_X0					= 26.0f;
const Real CLEAR_X1					= 120.0f;		///< (G70) narrower, the Profile button beside it, both clear of the rank and its stars
const Real PROFILE_X0				= 128.0f;		///< (G70) the profiles' button
const Real PROFILE_X1				= 236.0f;
const Real PATH_Y0					= 706.0f;
const Real PATH_Y1					= 754.0f;
const Real ORDER_SIZE				= 27.0f;		///< a power's place on the path: its plate, from the tile's bottom right corner
const Real ORDER_INSET			= 4.0f;
const Real ORDER_CORNER			= 7.0f;

const Real TITLE_Y					= 700.0f;
const Real TITLE_H					= 34.0f;
const Real STARS_Y					= 740.0f;
const Real STAR_SIZE				= 28.0f;
const Real STAR_STEP				= 35.0f;		///< a star and the gap to the next
const Real TITLE_BOX_H			= 74.0f;		///< the title window under glass: the rank and its stars

const Real BUBBLE_W					= 400.0f;
const Real BUBBLE_GAP				= 14.0f;		///< from its foot to the window's top
const Real BUBBLE_CORNER		= 20.0f;
const Real BUBBLE_PAD_X			= 16.0f;
const Real BUBBLE_PAD_TOP		= 10.0f;
const Real BUBBLE_NAME_H		= 32.0f;
const Real BUBBLE_LINE_H		= 22.0f;
const Real BUBBLE_PAD_FOOT	= 6.0f;
const Real BUBBLE_TAIL			= 6.0f;			///< the little round tail under it, melted in
const Real BUBBLE_TAIL_Y		= 4.0f;			///< its middle under the bubble's foot

// the writing (lg3's ice look: ink #f2f8fc, sub rgba(225,240,252,.68))
const Color INK							= GameMakeColor( 242, 248, 252, 255 );
const Color SUB							= GameMakeColor( 225, 240, 252, 173 );
const Color COST						= GameMakeColor( 126, 240, 168, 255 );	///< "1 point", #7ef0a8
const Color YELLOW					= GameMakeColor( 255, 210, 31, 255 );		///< the points, the key, the stars, #ffd21f
const Color STAR_OFF				= GameMakeColor( 255, 255, 255, 56 );		///< a star not yet earned
const Color LOCKED_SHADE		= GameMakeColor( 0, 0, 0, 148 );				///< not yet: brightness .42
const Color ORDER_PLATE			= GameMakeColor( 12, 16, 22, 222 );			///< (G19) a place on the path
const Color ORDER_PLATE_DONE	= GameMakeColor( 12, 16, 22, 150 );		///< ...bought already
const Color ORDER_INK_NEXT		= GameMakeColor( 16, 20, 26, 255 );		///< ...the next one's number, on gold
const Color NO_SHADOW				= 0;

enum Role
{
	ROLE_TILE = 0,		///< a power (index into the 23: the 1 point row, the 3 point block, the 5 star row)
	ROLE_LABEL,				///< "RANK REQUIRED - n Star General" (index 0..2)
	ROLE_POINTS,			///< StaticTextRankPointsAvailable
	ROLE_DONE,				///< ButtonExit
	ROLE_TITLE,				///< StaticTextTitle
	ROLE_PATH,				///< (G19) ButtonPowersPath, ours: Path, Save while picking
	ROLE_CLEAR,				///< (G19) ButtonPowersPathClear, ours: Clear, only while picking
	ROLE_PROFILE,			///< (G70) ButtonPowersPathProfile, ours: Profile, beside Clear, only while picking
};

enum
{
	TILES = MAX_PURCHASE_SCIENCE_RANK_1 + MAX_PURCHASE_SCIENCE_RANK_3 + MAX_PURCHASE_SCIENCE_RANK_8,
	CHILD_LIMIT = TILES + 3 + 3 + 3,
	LABEL_CHARS = 64,
};

enum TileState
{
	TILE_EMPTY = 0,		///< no power in this place (its window hidden)
	TILE_BOUGHT,			///< the general has it
	TILE_BUY,					///< it can be bought now
	TILE_LOCKED,			///< not yet: the rank, the power before it, or the points are missing
};

struct Child
{
	GameWindow *window;
	Int role;
	Int index;
	GameWinDrawFunc ownDraw;					///< its own drawing, for every other style
	GameWinTooltipFunc ownTooltip;		///< its own tooltip (a tile's is the build card)
	ICoord2D ownPos, ownSize;					///< where the layout put it, in its parent
	ICoord2D gluedPos, gluedSize;			///< where we put it last
	Bool glued;												///< it stands where we put it
};

/// a line of capitals letter spaced: a string to each letter, laid out again when the text or the size changes
struct SpacedLine
{
	UnicodeString text;
	GameFont *font;
	Int count;
	DisplayString *letter[ LABEL_CHARS ];
	Int advance[ LABEL_CHARS ];
};

struct Glass
{
	GameWindow *parent;
	GameWinDrawFunc parentOwnDraw;
	Child child[ CHILD_LIMIT ];
	Int children;
	Real scale;												///< the window's size over the design's
	GameWindow *hover;								///< the window under the mouse this frame (a tile, Done), or NULL

	// the strings, kept from frame to frame
	SpacedLine label[ 3 ];
	DisplayString *points;
	DisplayString *pointsWord;
	DisplayString *done;
	DisplayString *title;
	DisplayString *bubbleName;
	DisplayString *bubbleCost;
	DisplayString *bubbleLine[ 2 ];
	DisplayString *key[ TILES ];
	DisplayString *order[ TILES ];					///< (G19) a power's place on the powers path
	DisplayString *pathLabel;								///< (G19) Path / Save
	DisplayString *clearLabel;							///< (G19) Clear
	DisplayString *profileLabel;						///< (G70) Profile
};

Glass theGlass;

void glassParentDraw( GameWindow *window, WinInstanceData *instData );
void glassChildDraw( GameWindow *window, WinInstanceData *instData );
void glassTileTooltip( GameWindow *window, WinInstanceData *instData, UnsignedInt mouse );

//-------------------------------------------------------------------------------------------------
Int px( Real v )
{
	return REAL_TO_INT_FLOOR( v + 0.5f );
}

Bool glassOn( void )
{
	return HudGlass_menuLook() >= 0;
}

Child *childOf( GameWindow *window )
{
	for( Int i = 0; i < theGlass.children; i++ )
		if( theGlass.child[ i ].window == window )
			return &theGlass.child[ i ];
	return NULL;
}

/// a string kept in 'slot', holding 'text' in 'font'
DisplayString *kept( DisplayString *&slot, const UnicodeString &text, GameFont *font )
{
	if( TheDisplayStringManager == NULL )
		return NULL;
	if( slot == NULL )
		slot = TheDisplayStringManager->newDisplayString();
	if( slot == NULL )
		return NULL;
	if( slot->getFont() != font )
		slot->setFont( font );
	if( slot->peekText().compare( text ) != 0 )
		slot->setText( text );
	return slot;
}

/// 'text' in the box x, y, w, h: 0 from the left, 1 in the middle, 2 to the right; always in the middle down
void drawIn( DisplayString *text, Real x, Real y, Real w, Real h, Int align, Color colour )
{
	if( text == NULL || text->getTextLength() == 0 )
		return;
	Int tw = 0, th = 0;
	text->getSize( &tw, &th );
	Real left = x;
	if( align == 1 )
		left = x + ( w - tw ) * 0.5f;
	else if( align == 2 )
		left = x + w - tw;
	GlassText_draw( text, px( left ), px( y + ( h - th ) * 0.5f ), (UnsignedInt)colour );	// its soft ring on clear glass
}

WideChar upper( WideChar c )
{
	if( c >= 'a' && c <= 'z' )
		return (WideChar)( c - 'a' + 'A' );
	if( c < 0x80 )
		return c;
	return (WideChar)towupper( (wint_t)c );
}

/// "RANK REQUIRED - 1 Star General" as the picture writes it: "RANK REQUIRED (middle dot) 1 STAR GENERAL"
UnicodeString labelText( const UnicodeString &own )
{
	UnicodeString out;
	const Int n = own.getLength();
	for( Int i = 0; i < n; i++ )
	{
		const WideChar c = own.getCharAt( i );
		if( c == '-' && i > 0 && i + 1 < n && own.getCharAt( i - 1 ) == ' ' && own.getCharAt( i + 1 ) == ' ' )
			out.concat( (WideChar)0x00B7 );
		else
			out.concat( upper( c ) );
	}
	return out;
}

/// the text a static text window holds
UnicodeString staticText( GameWindow *window )
{
	return window ? GadgetStaticTextGetText( window ) : UnicodeString::TheEmptyString;
}

/// a string of the game's, or 'fallback' when the game has none by that name
UnicodeString gameText( const char *label, const WideChar *fallback )
{
	Bool exists = FALSE;
	UnicodeString text = TheGameText ? TheGameText->fetch( label, &exists ) : UnicodeString::TheEmptyString;
	if( !exists || text.isEmpty() )
		return UnicodeString( fallback );
	return text;
}

//-------------------------------------------------------------------------------------------------
/** An image drawn into a rounded rectangle.  The rows through the corners are clipped to the arc, and the
	* pixel where the arc crosses a row is drawn as much as the arc covers it (only plain alpha drawing can
	* fade it; the grey drawing ignores alpha).  The display clips quads and their UVs on the CPU, so the rows
	* of one picture still go to the device as one batch. */
//-------------------------------------------------------------------------------------------------
void drawRoundedImage( const Image *image, Int x0, Int y0, Int x1, Int y1, Real radius, Color colour,
											 Display::DrawImageMode mode )
{
	if( image == NULL || TheDisplay == NULL || x1 <= x0 || y1 <= y0 )
		return;
	const Int w = x1 - x0, h = y1 - y0;
	const Int r = MIN( px( radius ), MIN( w, h ) / 2 );
	// a clip somebody else has up stays theirs: square corners rather than lose it
	if( r <= 0 || TheDisplay->isClippingEnabled() )
	{
		TheDisplay->drawImage( image, x0, y0, x1, y1, colour, mode );
		return;
	}
	IRegion2D clip;
	clip.lo.x = x0;
	clip.hi.x = x1;
	clip.lo.y = y0 + r;
	clip.hi.y = y1 - r;
	TheDisplay->setClipRegion( &clip );
	TheDisplay->drawImage( image, x0, y0, x1, y1, colour, mode );

	const Bool fade = mode == Display::DRAW_IMAGE_ALPHA;
	const UnsignedInt alpha = ( (UnsignedInt)colour >> 24 ) & 0xFF;
	for( Int row = 0; row < r; row++ )
	{
		const Real dy = (Real)r - (Real)row - 0.5f;
		const Real inset = (Real)r - sqrtf( MAX( 0.0f, (Real)( r * r ) - dy * dy ) );
		const Int full = REAL_TO_INT_CEIL( inset );		// the first pixel in from the edge wholly inside
		const Real cover = (Real)full - inset;					// how much of the pixel before it the arc takes in
		for( Int side = 0; side < 2; side++ )
		{
			const Int y = side == 0 ? y0 + row : y1 - 1 - row;
			clip.lo.y = y;
			clip.hi.y = y + 1;
			clip.lo.x = x0 + full;
			clip.hi.x = x1 - full;
			if( clip.hi.x > clip.lo.x )
			{
				TheDisplay->setClipRegion( &clip );
				TheDisplay->drawImage( image, x0, y0, x1, y1, colour, mode );
			}
			if( fade && full > 0 && cover > 0.03f )
			{
				const Color edge = (Color)( ( (UnsignedInt)colour & 0x00FFFFFFu )
					| ( (UnsignedInt)px( alpha * cover ) << 24 ) );
				clip.lo.x = x0 + full - 1;
				clip.hi.x = x0 + full;
				TheDisplay->setClipRegion( &clip );
				TheDisplay->drawImage( image, x0, y0, x1, y1, edge, mode );
				clip.lo.x = x1 - full;
				clip.hi.x = x1 - full + 1;
				TheDisplay->setClipRegion( &clip );
				TheDisplay->drawImage( image, x0, y0, x1, y1, edge, mode );
			}
		}
	}
	TheDisplay->enableClipping( FALSE );
}

/// a rounded rectangle filled flat (the darkening over a tile not yet to be had)
void fillRounded( Int x0, Int y0, Int x1, Int y1, Real radius, Color colour )
{
	if( TheDisplay == NULL || x1 <= x0 || y1 <= y0 )
		return;
	const Int w = x1 - x0, h = y1 - y0;
	const Int r = MIN( px( radius ), MIN( w, h ) / 2 );
	TheDisplay->drawFillRect( x0, y0 + r, w, h - 2 * r, colour );
	const UnsignedInt alpha = ( (UnsignedInt)colour >> 24 ) & 0xFF;
	for( Int row = 0; row < r; row++ )
	{
		const Real dy = (Real)r - (Real)row - 0.5f;
		const Real inset = (Real)r - sqrtf( MAX( 0.0f, (Real)( r * r ) - dy * dy ) );
		const Int full = REAL_TO_INT_CEIL( inset );
		const Real cover = (Real)full - inset;
		const Color edge = (Color)( ( (UnsignedInt)colour & 0x00FFFFFFu ) | ( (UnsignedInt)px( alpha * cover ) << 24 ) );
		for( Int side = 0; side < 2; side++ )
		{
			const Int y = side == 0 ? y0 + row : y1 - 1 - row;
			if( w - 2 * full > 0 )
				TheDisplay->drawFillRect( x0 + full, y, w - 2 * full, 1, colour );
			if( full > 0 && cover > 0.03f )
			{
				TheDisplay->drawFillRect( x0 + full - 1, y, 1, 1, edge );
				TheDisplay->drawFillRect( x1 - full, y, 1, 1, edge );
			}
		}
	}
}

/// one of the glass style's pictures (Glass_<name>), drawn in the box given
void drawIcon( const char *name, Real x0, Real y0, Real x1, Real y1, Color colour = 0xFFFFFFFF )
{
	const Image *image = GlassIcon_get( name );
	if( image == NULL || TheDisplay == NULL )
		return;
	// a glyph with its soft ring on clear glass; a tile's gloss or frame, a key plate as it is
	if( GlassIcon_isGlyph( name ) )
		GlassIcon_draw( image, px( x0 ), px( y0 ), px( x1 ), px( y1 ), (UnsignedInt)colour );
	else
		TheDisplay->drawImage( image, px( x0 ), px( y0 ), px( x1 ), px( y1 ), colour );
}

/// the window's rectangle on the screen
IRegion2D screenRect( GameWindow *window )
{
	IRegion2D r;
	ICoord2D size;
	window->winGetScreenPosition( &r.lo.x, &r.lo.y );
	window->winGetSize( &size.x, &size.y );
	r.hi.x = r.lo.x + size.x;
	r.hi.y = r.lo.y + size.y;
	return r;
}

//-------------------------------------------------------------------------------------------------
/** Where a tile stands, as ControlBar_purchaseScienceRank numbers them: the 1 point row's four across the
	* top, the 3 point block three to a column, the 5 star row's four along the bottom. */
//-------------------------------------------------------------------------------------------------
void tilePlace( Int index, Real *x, Real *y )
{
	Int column = 0;
	Real top = ROW_1_Y;
	if( index < MAX_PURCHASE_SCIENCE_RANK_1 )
		column = index;
	else if( index < MAX_PURCHASE_SCIENCE_RANK_1 + MAX_PURCHASE_SCIENCE_RANK_3 )
	{
		const Int slot = index - MAX_PURCHASE_SCIENCE_RANK_1;
		column = slot / PURCHASE_SCIENCE_RANK_3_PER_COLUMN;
		top = ROW_3_Y + ( slot % PURCHASE_SCIENCE_RANK_3_PER_COLUMN ) * ROW_3_PITCH;
	}
	else
	{
		column = index - MAX_PURCHASE_SCIENCE_RANK_1 - MAX_PURCHASE_SCIENCE_RANK_3;
		top = ROW_8_Y;
	}
	*x = TILE_X0 + column * TILE_PITCH_X;
	*y = top;
}

/// where the glass puts a window in its parent: the design's box, at the window's scale
void glassBox( const Child &c, Real *x0, Real *y0, Real *x1, Real *y1 )
{
	const Real k = theGlass.scale;
	Real ax = 0.0f, ay = 0.0f, bx = 0.0f, by = 0.0f;
	switch( c.role )
	{
		case ROLE_TILE:
			tilePlace( c.index, &ax, &ay );
			bx = ax + TILE_W;
			by = ay + TILE_H;
			break;
		case ROLE_LABEL:
			ax = LABEL_X;
			ay = LABEL_Y[ c.index ];
			bx = ax + LABEL_W;
			by = ay + LABEL_H;
			break;
		case ROLE_POINTS:
			ax = POINTS_X0;
			ay = POINTS_Y0;
			bx = POINTS_X1;
			by = POINTS_Y1;
			break;
		case ROLE_DONE:
			ax = DONE_X0;
			ay = DONE_Y0;
			bx = DONE_X1;
			by = DONE_Y1;
			break;
		case ROLE_PATH:
			ax = PATH_X0;
			ay = PATH_Y0;
			bx = PATH_X1;
			by = PATH_Y1;
			break;
		case ROLE_CLEAR:
			ax = CLEAR_X0;
			ay = PATH_Y0;
			bx = CLEAR_X1;
			by = PATH_Y1;
			break;
		case ROLE_PROFILE:
			ax = PROFILE_X0;
			ay = PATH_Y0;
			bx = PROFILE_X1;
			by = PATH_Y1;
			break;
		case ROLE_TITLE:
		default:
		{
			Int w = 0, h = 0;
			theGlass.parent->winGetSize( &w, &h );
			ax = 0.0f;
			ay = TITLE_Y;
			bx = (Real)w / k;
			by = ay + TITLE_BOX_H;
			break;
		}
	}
	*x0 = ax * k;
	*y0 = ay * k;
	*x1 = bx * k;
	*y1 = by * k;
}

//-------------------------------------------------------------------------------------------------
/** Under glass every window stands where the picture has it.  A window something else has moved since we
	* put it (a new layout of the bar, a new screen size) has its new place taken as its own first. */
//-------------------------------------------------------------------------------------------------
void glueLayout( void )
{
	for( Int i = 0; i < theGlass.children; i++ )
	{
		Child &c = theGlass.child[ i ];
		ICoord2D pos, size;
		c.window->winGetPosition( &pos.x, &pos.y );
		c.window->winGetSize( &size.x, &size.y );
		if( !c.glued || pos.x != c.gluedPos.x || pos.y != c.gluedPos.y || size.x != c.gluedSize.x || size.y != c.gluedSize.y )
		{
			c.ownPos = pos;
			c.ownSize = size;
		}
		Real x0, y0, x1, y1;
		glassBox( c, &x0, &y0, &x1, &y1 );
		const ICoord2D at = { px( x0 ), px( y0 ) };
		const ICoord2D extent = { MAX( 1, px( x1 ) - at.x ), MAX( 1, px( y1 ) - at.y ) };
		if( pos.x != at.x || pos.y != at.y )
			c.window->winSetPosition( at.x, at.y );
		if( size.x != extent.x || size.y != extent.y )
			c.window->winSetSize( extent.x, extent.y );
		c.gluedPos = at;
		c.gluedSize = extent;
		c.glued = TRUE;
	}
}

/// every other style: each window back where its layout put it (unless something has placed it since)
void unglueLayout( void )
{
	for( Int i = 0; i < theGlass.children; i++ )
	{
		Child &c = theGlass.child[ i ];
		if( !c.glued )
			continue;
		ICoord2D pos, size;
		c.window->winGetPosition( &pos.x, &pos.y );
		c.window->winGetSize( &size.x, &size.y );
		if( pos.x == c.gluedPos.x && pos.y == c.gluedPos.y && size.x == c.gluedSize.x && size.y == c.gluedSize.y )
		{
			c.window->winSetPosition( c.ownPos.x, c.ownPos.y );
			c.window->winSetSize( c.ownSize.x, c.ownSize.y );
		}
		c.glued = FALSE;
	}
}

/// ours again where something has put its own drawing or tooltip back (populate gives a tile the build card's)
void keepHooks( void )
{
	for( Int i = 0; i < theGlass.children; i++ )
	{
		Child &c = theGlass.child[ i ];
		const GameWinDrawFunc draw = c.window->winGetDrawFunc();
		if( draw != glassChildDraw )
		{
			c.ownDraw = draw;
			c.window->winSetDrawFunc( glassChildDraw );
		}
		if( c.role == ROLE_TILE )
		{
			const GameWinTooltipFunc tooltip = c.window->winGetTooltipFunc();
			if( tooltip != glassTileTooltip )
			{
				c.ownTooltip = tooltip;
				c.window->winSetTooltipFunc( glassTileTooltip );
			}
		}
	}
}

/// the window under the mouse, if it is one of ours and shown; disabled windows count (a locked power)
GameWindow *underMouse( void )
{
	if( TheMouse == NULL || TheWindowManager == NULL )
		return NULL;
	const MouseIO *io = TheMouse->getMouseStatus();
	if( io == NULL )
		return NULL;
	GameWindow *window = TheWindowManager->getWindowUnderCursor( io->pos.x, io->pos.y, TRUE );
	const Child *c = window ? childOf( window ) : NULL;
	if( c == NULL || ( c->role != ROLE_TILE && c->role != ROLE_DONE && c->role != ROLE_PATH && c->role != ROLE_CLEAR
										 && c->role != ROLE_PROFILE ) || window->winIsHidden() )
		return NULL;
	return window;
}

//-------------------------------------------------------------------------------------------------
/** What a tile shows.  ControlBar::populatePurchaseScienceRank already worked it out for the local player's
	* own screen: a bought power is drawn in colour although disabled (WIN_STATUS_ALWAYS_COLOR), and exactly
	* the powers he can buy now are enabled.  Watching somebody else every button is disabled, so what that
	* general could buy now is worked out from his own sciences, by the same rules. */
//-------------------------------------------------------------------------------------------------
Int tileState( GameWindow *window )
{
	if( window == NULL || window->winIsHidden() )
		return TILE_EMPTY;
	const CommandButton *command = (const CommandButton *)GadgetButtonGetData( window );
	if( command == NULL )
		return TILE_EMPTY;
	if( BitTest( window->winGetStatus(), WIN_STATUS_ALWAYS_COLOR ) )
		return TILE_BOUGHT;
	if( BitTest( window->winGetStatus(), WIN_STATUS_ENABLED ) )
		return TILE_BUY;
	Player *player = TheControlBar ? TheControlBar->getWatchedPlayer() : NULL;
	if( player != NULL && ThePlayerList != NULL && player != ThePlayerList->getLocalPlayer()
			&& !command->getScienceVec().empty() && TheScienceStore != NULL )
	{
		const ScienceType science = command->getScienceVec()[ 0 ];
		if( player->hasScience( science ) )
			return TILE_BOUGHT;
		if( !player->isScienceDisabled( science ) && TheScienceStore->playerHasPrereqsForScience( player, science )
				&& TheScienceStore->getSciencePurchaseCost( science ) <= player->getSciencePurchasePoints() )
			return TILE_BUY;
	}
	return TILE_LOCKED;
}

//-------------------------------------------------------------------------------------------------
// the drawing
//-------------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------------
/** (2026-12-11; G19) A power's place on the powers path, in its tile's bottom right corner (the key has the top
	* left, the tick the top right, the lock the middle): a small rounded plate with the number, gold with the number dark
	* for the power the next point buys, dark with the number light for the rest, quieter once bought.  'unit' is a
	* design pixel on this screen (the glass's scale; under every other style the tile's own height over the design's). */
//-------------------------------------------------------------------------------------------------
void drawOrder( Child &c, const IRegion2D &r, Real unit )
{
	// the local player's own path, on his own general's window only (watching somebody else it is not his)
	if( c.window->winIsHidden() || !PowersPath_allowed() )
		return;
	const CommandButton *command = (const CommandButton *)GadgetButtonGetData( c.window );
	if( command == NULL || command->getScienceVec().empty() )
		return;
	const ScienceType science = command->getScienceVec()[ 0 ];
	const Int place = PowersPath_place( science );
	if( place <= 0 )
		return;
	const Bool next = PowersPath_isNext( science );
	const Bool bought = BitTest( c.window->winGetStatus(), WIN_STATUS_ALWAYS_COLOR );
	WideChar digits[ 8 ];
	Int n = 0;
	if( place >= 10 )
		digits[ n++ ] = (WideChar)( u'0' + ( place / 10 ) % 10 );
	digits[ n++ ] = (WideChar)( u'0' + place % 10 );
	digits[ n ] = 0;
	const Real h = ORDER_SIZE * unit;
	const Real w = place >= 10 ? h * 1.35f : h;
	const Real x1 = r.hi.x - ORDER_INSET * unit, y1 = r.hi.y - ORDER_INSET * unit;
	const Real x0 = x1 - w, y0 = y1 - h;
	fillRounded( px( x0 ), px( y0 ), px( x1 ), px( y1 ), ORDER_CORNER * unit, next ? YELLOW : ( bought ? ORDER_PLATE_DONE : ORDER_PLATE ) );
	DisplayString *number = kept( theGlass.order[ c.index ], UnicodeString( digits ), GlassFont_get( 18.0f * unit, 800 ) );
	drawIn( number, x0, y0, w, h, 1, next ? ORDER_INK_NEXT : ( bought ? SUB : INK ) );
}

//-------------------------------------------------------------------------------------------------
/** (G69) 2026-12-16, the window's lights (ControlBar.h, Promotions_*), under every style:
	*   the path's glow   behind the pictures on the powers path, a soft light round each that runs from the
	*                     first pick to the next in the path's order, dies out and starts again; each of the
	*                     three ranks' groups on its own, never on from one group into the next, the
	*                     places in a group as they come, one pick glowing up and down on its own
	*   the frame lights  on every picked picture's frame, two soft lights opposite each other - one on the top while the
	*                     other is on the bottom - running round it, or standing on the top and the bottom, or none
	*   the points' pulse round the points while some are left to spend (a path spends them at once)
	*   a promotion       the new star filling from its foot, a light going out from it (drawTitle)
	* Their pictures: Frames\FrostedGlass\Images\promotion\PromoGlow.tga, 256 square, white with the light in its alpha (tinted
	* as drawn) - a round soft light at 128, 64, 32 and 16 along the top, and the glow round a rounded shape at the bottom left,
	* cut in nine as it is drawn: its corners and the strips through its middle, dark inside, brightest on the shape's edge and
	* fading out beyond it.  Drawn on the wall clock (::GetTickCount()); nothing of it is the game's. */
//-------------------------------------------------------------------------------------------------
const char *const GLOW_TEXTURE = "..\\..\\Frames\\FrostedGlass\\Images\\promotion\\PromoGlow.tga";
const char *const GLOW_TEXTURE_ON_DISK = "Frames\\FrostedGlass\\Images\\promotion\\PromoGlow.tga";
enum { GLOW_ATLAS = 256, GLOW_DOTS = 4 };
enum { RING_TL = 0, RING_TR, RING_BL, RING_BR, RING_TOP, RING_BOTTOM, RING_LEFT, RING_RIGHT, RING_PIECES };
const Int GLOW_DOT_SIZE[ GLOW_DOTS ] = { 128, 64, 32, 16 };
const Int GLOW_DOT_X[ GLOW_DOTS ] = { 0, 128, 192, 224 };
/// the glow round a shape reaches this far out from its edge, its corners' arcs the shape's when the shape's corner is to
/// this as the picture's 14 is to 16 (a tile's corner)
const Real RING_REACH_PER_CORNER = 16.0f / 14.0f;
const Real PATH_HOP_MS			= 550.0f;		///< the path's glow from one pick to the next, at 100% speed
const Real PATH_REST_MS			= 1000.0f;	///< dark between two runs
const Real PATH_GLOW_FULL		= 0.85f;		///< the glow's alpha at 100% strength
const Real LIGHTS_LAP_MS		= 4000.0f;	///< the frame lights once round, at 100% speed
const Real LIGHTS_SPAN			= 0.20f;		///< a frame light's tail, a share of the way round
const Real LIGHTS_GLOW_SIZE	= 22.0f;		///< a frame light's soft glow (design pixels)...
const Real LIGHTS_CORE_SIZE	= 10.0f;		///< ...and its bright core
const Real PULSE_MS					= 1400.0f;	///< the points' pulse, once
const Real STAR_STAGGER_MS	= 160.0f;		///< a promotion of more than one rank: the next star a little after
const Real STAR_FILL_MS			= 450.0f;		///< a new star filling from its foot
const Real STAR_POP_MS			= 600.0f;		///< ...growing a little and back
const Real STAR_BURST_MS		= 1600.0f;	///< ...its light going out from it

const Image *theGlowDot[ GLOW_DOTS ];
const Image *theRing[ RING_PIECES ];
Bool theGlowMade = FALSE;
Bool theGlowThere = FALSE;		///< the picture file is there

const Image *glowImage( const char *name, Real x, Real y, Real w, Real h )
{
	Image *image = newInstance( Image );
	image->setName( AsciiString( name ) );
	image->setFilename( AsciiString( GLOW_TEXTURE ) );
	Region2D uv;
	uv.lo.x = x / (Real)GLOW_ATLAS;
	uv.lo.y = y / (Real)GLOW_ATLAS;
	uv.hi.x = ( x + w ) / (Real)GLOW_ATLAS;
	uv.hi.y = ( y + h ) / (Real)GLOW_ATLAS;
	image->setUV( &uv );
	image->setTextureWidth( GLOW_ATLAS );
	image->setTextureHeight( GLOW_ATLAS );
	ICoord2D size;
	size.x = MAX( 1, REAL_TO_INT_CEIL( w ) );
	size.y = MAX( 1, REAL_TO_INT_CEIL( h ) );
	image->setImageSize( &size );
	TheMappedImageCollection->addImage( image );
	return image;
}

/// the lights' pictures, made the first time they are wanted; FALSE: the picture file is not there (no lights then)
Bool glowReady( void )
{
	if( theGlowMade )
		return theGlowThere;
	if( TheMappedImageCollection == NULL || TheDisplay == NULL )
		return FALSE;
	theGlowMade = TRUE;
	FILE *there = fopen( GLOW_TEXTURE_ON_DISK, "rb" );
	theGlowThere = there != NULL;
	if( there != NULL )
		fclose( there );
	if( !theGlowThere )
	{
		DEBUG_LOG(( "PROMOTIONS: %s is missing; the window has no lights\n", GLOW_TEXTURE_ON_DISK ));
		return FALSE;
	}
	char name[ 48 ];
	for( Int i = 0; i < GLOW_DOTS; i++ )
	{
		sprintf( name, "PromoGlow:dot%d", GLOW_DOT_SIZE[ i ] );
		theGlowDot[ i ] = glowImage( name, (Real)GLOW_DOT_X[ i ], 0.0f, (Real)GLOW_DOT_SIZE[ i ], (Real)GLOW_DOT_SIZE[ i ] );
	}
	// the ring's middle is at 64, 192: a strip through it is one texel's width across that line (the two texels either side
	// are the same, the ring being even about it), so it is the same all along as it is stretched
	theRing[ RING_TL ] = glowImage( "PromoGlow:ringTL", 0.0f, 128.0f, 64.0f, 64.0f );
	theRing[ RING_TR ] = glowImage( "PromoGlow:ringTR", 64.0f, 128.0f, 64.0f, 64.0f );
	theRing[ RING_BL ] = glowImage( "PromoGlow:ringBL", 0.0f, 192.0f, 64.0f, 64.0f );
	theRing[ RING_BR ] = glowImage( "PromoGlow:ringBR", 64.0f, 192.0f, 64.0f, 64.0f );
	theRing[ RING_TOP ] = glowImage( "PromoGlow:ringTop", 63.5f, 128.0f, 1.0f, 64.0f );
	theRing[ RING_BOTTOM ] = glowImage( "PromoGlow:ringBottom", 63.5f, 192.0f, 1.0f, 64.0f );
	theRing[ RING_LEFT ] = glowImage( "PromoGlow:ringLeft", 0.0f, 191.5f, 64.0f, 1.0f );
	theRing[ RING_RIGHT ] = glowImage( "PromoGlow:ringRight", 64.0f, 191.5f, 64.0f, 1.0f );
	return TRUE;
}

/// 0xRRGGBB at 'alpha' (0..1); 'white' of the way to white
Color glowColour( Int rgb, Real alpha, Real white = 0.0f )
{
	Real c[ 3 ] = { (Real)( ( rgb >> 16 ) & 255 ), (Real)( ( rgb >> 8 ) & 255 ), (Real)( rgb & 255 ) };
	for( Int i = 0; i < 3; i++ )
		c[ i ] += ( 255.0f - c[ i ] ) * white;
	alpha = MAX( 0.0f, MIN( 1.0f, alpha ) );
	return GameMakeColor( px( c[ 0 ] ), px( c[ 1 ] ), px( c[ 2 ] ), px( alpha * 255.0f ) );
}

/// how far through a repeating span of 'periodMs' the wall clock is, 0..1
Real wallPhase( Real periodMs )
{
	const UnsignedInt period = (UnsignedInt)MAX( 1.0f, periodMs );
	return (Real)( ::GetTickCount() % period ) / (Real)period;
}

/// a round soft light 'size' across in the middle of x, y (the smallest picture at least as big as it is drawn)
void drawDot( Real x, Real y, Real size, Color colour )
{
	if( size < 1.0f || ( (UnsignedInt)colour >> 24 ) == 0 )
		return;
	Int pick = 0;
	for( Int i = GLOW_DOTS - 1; i >= 0; i-- )
		if( (Real)GLOW_DOT_SIZE[ i ] >= size )
		{
			pick = i;
			break;
		}
	const Real half = size * 0.5f;
	TheDisplay->drawImage( theGlowDot[ pick ], px( x - half ), px( y - half ), px( x + half ), px( y + half ), colour );
}

/// the glow round a rounded box: brightest on its edge, fading out 'reach' beyond it, nothing inside
void drawRing( Real x0, Real y0, Real x1, Real y1, Real corner, Color colour )
{
	if( ( (UnsignedInt)colour >> 24 ) == 0 )
		return;
	const Real reach = corner * RING_REACH_PER_CORNER;
	const Real X0 = x0 - reach, Y0 = y0 - reach, X1 = x1 + reach, Y1 = y1 + reach;
	const Real r = MIN( reach + corner, MIN( X1 - X0, Y1 - Y0 ) * 0.5f );
	if( r < 1.0f )
		return;
	const Int ax = px( X0 ), bx = px( X0 + r ), cx = px( X1 - r ), dx = px( X1 );
	const Int ay = px( Y0 ), by = px( Y0 + r ), cy = px( Y1 - r ), dy = px( Y1 );
	TheDisplay->drawImage( theRing[ RING_TL ], ax, ay, bx, by, colour );
	TheDisplay->drawImage( theRing[ RING_TR ], cx, ay, dx, by, colour );
	TheDisplay->drawImage( theRing[ RING_BL ], ax, cy, bx, dy, colour );
	TheDisplay->drawImage( theRing[ RING_BR ], cx, cy, dx, dy, colour );
	if( cx > bx )
	{
		TheDisplay->drawImage( theRing[ RING_TOP ], bx, ay, cx, by, colour );
		TheDisplay->drawImage( theRing[ RING_BOTTOM ], bx, cy, cx, dy, colour );
	}
	if( cy > by )
	{
		TheDisplay->drawImage( theRing[ RING_LEFT ], ax, by, bx, cy, colour );
		TheDisplay->drawImage( theRing[ RING_RIGHT ], cx, by, dx, cy, colour );
	}
}

/// a point on a rounded box's edge, 'u' of the way round it (any number: once round is 1), from the left end of the top's
/// straight, clockwise
void edgePoint( Real x0, Real y0, Real x1, Real y1, Real r, Real u, Real *x, Real *y )
{
	const Real w = x1 - x0, h = y1 - y0;
	const Real arc = 0.5f * PI * r;
	const Real lengths[ 8 ] = { w - 2.0f * r, arc, h - 2.0f * r, arc, w - 2.0f * r, arc, h - 2.0f * r, arc };
	Real total = 0.0f;
	for( Int i = 0; i < 8; i++ )
		total += lengths[ i ];
	u -= floorf( u );
	Real t = u * total;
	for( Int i = 0; i < 8; i++ )
	{
		if( t > lengths[ i ] && i < 7 )
		{
			t -= lengths[ i ];
			continue;
		}
		const Real f = lengths[ i ] > 0.0f ? MIN( 1.0f, t / lengths[ i ] ) : 0.0f;
		switch( i )
		{
			case 0: *x = x0 + r + f * ( w - 2.0f * r );	*y = y0;	return;
			case 2: *x = x1;	*y = y0 + r + f * ( h - 2.0f * r );	return;
			case 4: *x = x1 - r - f * ( w - 2.0f * r );	*y = y1;	return;
			case 6: *x = x0;	*y = y1 - r - f * ( h - 2.0f * r );	return;
			default:
			{
				// the corners: top right, bottom right, bottom left, top left, each a quarter turn on from straight up
				const Real cxs[ 4 ] = { x1 - r, x1 - r, x0 + r, x0 + r }, cys[ 4 ] = { y0 + r, y1 - r, y1 - r, y0 + r };
				const Int corner = i / 2;
				const Real angle = -0.5f * PI + 0.5f * PI * ( corner + f );
				*x = cxs[ corner ] + r * cosf( angle );
				*y = cys[ corner ] + r * sinf( angle );
				return;
			}
		}
	}
	*x = x0;
	*y = y0;
}

/// how long a rounded box's edge is
Real edgeLength( Real w, Real h, Real r )
{
	return 2.0f * ( w + h ) - ( 8.0f - 2.0f * PI ) * r;
}

/// the picked picture's frame lights: two opposite each other on its frame (a rounded box, 'corner' its corners), running
/// round it with their tails behind them, or standing on the top and the bottom with their light either side
void drawFrameLights( const IRegion2D &r, Real corner, Real unit )
{
	const Int mode = Promotions_frameLights();
	const Real strength = Promotions_lightsStrength() / 100.0f;
	if( mode == PROMO_LIGHTS_OFF || strength <= 0.0f || !glowReady() )
		return;
	const Real x0 = (Real)r.lo.x, y0 = (Real)r.lo.y, x1 = (Real)r.hi.x, y1 = (Real)r.hi.y;
	const Real w = x1 - x0, h = y1 - y0;
	corner = MAX( 0.0f, MIN( corner, MIN( w, h ) * 0.5f ) );
	const Real length = edgeLength( w, h, corner );
	if( length <= 1.0f || unit <= 0.0f )
		return;
	const Int rgb = Promotions_shownRgb( PROMO_COLOUR_FRAME );
	const Bool still = mode == PROMO_LIGHTS_STILL;
	// the top's middle, and the bottom's half way round from it
	const Real top = ( w * 0.5f - corner ) / length;
	const Real head = still ? top : top + wallPhase( LIGHTS_LAP_MS * 100.0f / Promotions_speed() );
	const Real tail = LIGHTS_SPAN * ( still ? 0.5f : 1.0f );
	const Int cores = MAX( 8, MIN( 64, REAL_TO_INT_FLOOR( tail * length / ( 2.5f * unit ) ) ) );
	const Int glows = MAX( 4, MIN( 24, REAL_TO_INT_FLOOR( tail * length / ( 7.0f * unit ) ) ) );
	for( Int light = 0; light < 2; light++ )
	{
		const Real at = head + 0.5f * light;
		for( Int layer = 0; layer < 2; layer++ )
		{
			const Bool glow = layer == 0;
			const Int count = glow ? glows : cores;
			for( Int j = 0; j < count; j++ )
			{
				const Real f = (Real)j / (Real)( count - 1 );
				const Real fade = glow ? powf( 1.0f - f, 1.5f ) * 0.45f : powf( 1.0f - f, 2.0f ) * 0.55f;
				const Color colour = glowColour( rgb, fade * strength, glow ? 0.0f : 0.55f );
				const Real size = ( glow ? LIGHTS_GLOW_SIZE : LIGHTS_CORE_SIZE ) * unit;
				for( Int side = 0; side < ( still ? 2 : 1 ); side++ )
				{
					if( still && side == 1 && j == 0 )
						continue;
					Real x = 0.0f, y = 0.0f;
					edgePoint( x0, y0, x1, y1, corner, at + ( side == 0 ? -f : f ) * tail, &x, &y );
					drawDot( x, y, size, colour );
				}
			}
		}
	}
}

/// a tile's power on the local player's own powers path: its place on it, 0 not
Int pathPlaceOf( const Child &c )
{
	if( c.role != ROLE_TILE || c.window->winIsHidden() )
		return 0;
	const CommandButton *command = (const CommandButton *)GadgetButtonGetData( c.window );
	if( command == NULL || command->getScienceVec().empty() )
		return 0;
	return PowersPath_place( command->getScienceVec()[ 0 ] );
}

/// the group of ranks a tile is in: the 1 point row, the 3 point block, the 5 star row
Int tileGroup( Int index )
{
	if( index < MAX_PURCHASE_SCIENCE_RANK_1 )
		return 0;
	return index < MAX_PURCHASE_SCIENCE_RANK_1 + MAX_PURCHASE_SCIENCE_RANK_3 ? 1 : 2;
}

/// the path's glow behind the picked pictures, group by group; 'unit' a design pixel on this screen
void drawPathGlow( Real unit )
{
	if( !Promotions_pathGlow() || !PowersPath_allowed() || !glowReady() )
		return;
	const Real strength = Promotions_glowStrength() / 100.0f;
	if( strength <= 0.0f )
		return;
	const Int rgb = Promotions_shownRgb( PROMO_COLOUR_PATH );
	const Real speed = Promotions_speed() / 100.0f;
	const Real hop = PATH_HOP_MS / speed, rest = PATH_REST_MS / speed;
	for( Int group = 0; group < 3; group++ )
	{
		// its picks in the path's order
		const Child *picks[ TILES ];
		Int places[ TILES ];
		Int count = 0;
		for( Int i = 0; i < theGlass.children; i++ )
		{
			const Child &c = theGlass.child[ i ];
			if( c.role != ROLE_TILE || tileGroup( c.index ) != group )
				continue;
			const Int place = pathPlaceOf( c );
			if( place <= 0 || tileState( c.window ) == TILE_EMPTY )
				continue;
			Int at = count++;
			while( at > 0 && places[ at - 1 ] > place )
			{
				places[ at ] = places[ at - 1 ];
				picks[ at ] = picks[ at - 1 ];
				at--;
			}
			places[ at ] = place;
			picks[ at ] = &c;
		}
		if( count == 0 )
			continue;
		// where the light is: before the first (rising), on a pick, between two, past the last (dying out), then dark a while
		const Real cycle = ( count + 1 ) * hop + rest;
		const Real p = wallPhase( cycle ) * cycle / hop - 1.0f;
		for( Int i = 0; i < count; i++ )
		{
			const Real d = p - (Real)i;
			if( d <= -1.0f || d >= 1.0f )
				continue;
			const Real light = cosf( 0.5f * PI * d );
			const IRegion2D r = screenRect( picks[ i ]->window );
			drawRing( (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y, TILE_CORNER * unit,
								glowColour( rgb, PATH_GLOW_FULL * strength * light * light ) );
		}
	}
}

/// the points' pulse round them while some are left to spend (and a moment as Edit Mode turns it on)
void drawPointsPulse( Real unit )
{
	const Bool preview = Promotions_pulsePreview();
	if( !preview && !Promotions_unspentPulse() )
		return;
	if( !glowReady() )
		return;
	if( !preview )
	{
		Player *player = TheControlBar ? TheControlBar->getWatchedPlayer() : NULL;
		if( player == NULL || !PowersPath_allowed() || player->getSciencePurchasePoints() <= 0 )
			return;
	}
	for( Int i = 0; i < theGlass.children; i++ )
	{
		const Child &c = theGlass.child[ i ];
		if( c.role != ROLE_POINTS || c.window->winIsHidden() )
			continue;
		const Real beat = 0.5f - 0.5f * cosf( 2.0f * PI * wallPhase( PULSE_MS ) );
		const IRegion2D r = screenRect( c.window );
		drawRing( (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y, POINTS_CORNER * unit,
							glowColour( 0xFFD21F, 0.15f + 0.65f * beat ) );
	}
}

/// a power in its tile: picture, state, key, the gold line under the mouse
void drawTile( Child &c )
{
	GameWindow *window = c.window;
	const Real k = theGlass.scale;
	const IRegion2D r = screenRect( window );
	const Int state = tileState( window );
	if( state == TILE_EMPTY )
		return;
	const CommandButton *command = (const CommandButton *)GadgetButtonGetData( window );
	const Image *picture = command ? command->getButtonImage() : NULL;
	if( picture == NULL )
		picture = GadgetButtonGetEnabledImage( window );

	// the picture: in colour; not yet to be had grey and dark (grayscale .85, brightness .42 in the picture)
	if( state == TILE_LOCKED )
	{
		drawRoundedImage( picture, r.lo.x, r.lo.y, r.hi.x, r.hi.y, TILE_CORNER * k, 0xFFFFFFFF, Display::DRAW_IMAGE_GRAYSCALE );
		fillRounded( r.lo.x, r.lo.y, r.hi.x, r.hi.y, TILE_CORNER * k, LOCKED_SHADE );
	}
	else
		drawRoundedImage( picture, r.lo.x, r.lo.y, r.hi.x, r.hi.y, TILE_CORNER * k, 0xFFFFFFFF, Display::DRAW_IMAGE_ALPHA );

	// the glass over it: a light along its top, a faint edge, a little shade at its foot
	drawIcon( "PromoTileGloss", (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y );

	if( state == TILE_BUY )
		drawIcon( "PromoTileBuy", r.lo.x + 1.0f * k, r.lo.y + 1.0f * k, r.hi.x - 1.0f * k, r.hi.y - 1.0f * k );
	// (G69) on the powers path: its frame lights, under the tick, the lock, the key and its place
	if( PowersPath_allowed() && pathPlaceOf( c ) > 0 )
		drawFrameLights( r, TILE_CORNER * k, k );
	if( state == TILE_BOUGHT )
	{
		// the green tick, 28 across in the top right corner (its picture is 42 across, its shadow round it)
		const Real cx = r.hi.x - 20.0f * k, cy = r.lo.y + 20.0f * k;
		drawIcon( "PromoTick", cx - 21.0f * k, cy - 21.0f * k, cx + 21.0f * k, cy + 21.0f * k );
	}
	else if( state == TILE_LOCKED )
	{
		const Real cx = ( r.lo.x + r.hi.x ) * 0.5f, cy = ( r.lo.y + r.hi.y ) * 0.5f;
		drawIcon( "PromoLock", cx - 22.0f * k, cy - 22.0f * k, cx + 22.0f * k, cy + 22.0f * k );
	}

	// the key that buys it while the window is open (ControlBar::updatePurchaseScienceHotKeys puts it in the
	// button's text): the command bar's dark badge with the yellow letter, in the top left corner
	const UnicodeString key = window->winGetText();
	if( !key.isEmpty() )
	{
		const Real bx = r.lo.x + 4.0f * k, by = r.lo.y + 4.0f * k, bw = 27.0f * k;
		drawIcon( "PromoKeyBadge", bx, by, bx + bw, by + bw );
		DisplayString *letter = kept( theGlass.key[ c.index ], key, GlassFont_get( 19.0f * k, 800 ) );
		drawIn( letter, bx, by, bw, bw, 1, YELLOW );
	}

	// (G19) its place on the powers path
	drawOrder( c, r, k );

	// the mouse over it: the thin gold line just outside it, as everywhere on the glass
	if( theGlass.hover == window )
		drawIcon( "PromoTileGold", r.lo.x - 4.0f * k, r.lo.y - 4.0f * k, r.hi.x + 4.0f * k, r.hi.y + 4.0f * k );
}

/// "RANK REQUIRED (middle dot) 1 STAR GENERAL": capitals, a little apart, in the quiet colour
void drawLabel( Child &c )
{
	const Real k = theGlass.scale;
	const IRegion2D r = screenRect( c.window );
	SpacedLine &line = theGlass.label[ c.index ];
	const UnicodeString text = labelText( staticText( c.window ) );
	GameFont *font = GlassFont_get( LABEL_PX * k, 800 );
	if( line.font != font || line.text.compare( text ) != 0 )
	{
		line.font = font;
		line.text = text;
		line.count = MIN( text.getLength(), (Int)LABEL_CHARS );
		for( Int i = 0; i < line.count; i++ )
		{
			const WideChar one[ 2 ] = { text.getCharAt( i ), 0 };
			DisplayString *letter = kept( line.letter[ i ], UnicodeString( one ), font );
			line.advance[ i ] = letter ? letter->getWidth( -1 ) : 0;
		}
	}
	const Real spacing = LABEL_SPACING * LABEL_PX * k;
	Real x = (Real)r.lo.x;
	Int th = 0;
	if( line.count > 0 && line.letter[ 0 ] )
		line.letter[ 0 ]->getSize( NULL, &th );
	const Int y = px( r.lo.y + ( ( r.hi.y - r.lo.y ) - th ) * 0.5f );
	for( Int i = 0; i < line.count; i++ )
	{
		if( line.letter[ i ] && line.text.getCharAt( i ) != ' ' )
			GlassText_draw( line.letter[ i ], px( x ), y, (UnsignedInt)SUB );
		x += line.advance[ i ] + spacing;
	}
}

/// the points left: a glass box, the number big and yellow, "Points" under it
void drawPoints( Child &c )
{
	const Real k = theGlass.scale;
	const IRegion2D r = screenRect( c.window );
	GlassPanel box;
	GlassPanel_init( &box, GLASS_BUTTON, HudGlass_menuLook() );
	box.over = TRUE;
	GlassPanel_addBox( &box, (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y, POINTS_CORNER * k );
	TheDisplay->drawGlass( box );
	const Real w = (Real)( r.hi.x - r.lo.x );
	drawIn( kept( theGlass.points, staticText( c.window ), GlassFont_get( 46.0f * k, 800 ) ),
					(Real)r.lo.x, r.lo.y + 8.0f * k, w, 52.0f * k, 1, YELLOW );
	drawIn( kept( theGlass.pointsWord, gameText( "GUI:RemainingSkillPoints", u"Points" ), GlassFont_get( 18.0f * k, 700 ) ),
					(Real)r.lo.x, r.lo.y + 58.0f * k, w, 26.0f * k, 1, INK );
}

/// Done: a glass pill, the gold line under the mouse
void drawDone( Child &c )
{
	const Real k = theGlass.scale;
	const IRegion2D r = screenRect( c.window );
	GlassPanel pill;
	GlassPanel_init( &pill, GLASS_BUTTON, HudGlass_menuLook() );
	pill.over = TRUE;
	pill.gold = theGlass.hover == c.window;
	GlassPanel_addBox( &pill, (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y, DONE_CORNER * k );
	TheDisplay->drawGlass( pill );
	drawIn( kept( theGlass.done, gameText( "GUI:CloseExpScreen", u"Done" ), GlassFont_get( 21.0f * k, 800 ) ),
					(Real)r.lo.x, (Real)r.lo.y, (Real)( r.hi.x - r.lo.x ), (Real)( r.hi.y - r.lo.y ), 1, INK );
}

Bool profileMenuIsOpen( void );		// (G70) below

/// (G19) Path / Save and Clear: glass pills like Done; Path while picking wears the gold line all the time, it is on; (G70) and
/// Profile, while its menu is open
void drawPathPill( Child &c )
{
	const Real k = theGlass.scale;
	const IRegion2D r = screenRect( c.window );
	const Bool picking = PowersPath_editing();
	const Bool lit = ( c.role == ROLE_PATH && picking ) || ( c.role == ROLE_PROFILE && profileMenuIsOpen() );
	GlassPanel pill;
	GlassPanel_init( &pill, GLASS_BUTTON, HudGlass_menuLook() );
	pill.over = TRUE;
	pill.gold = theGlass.hover == c.window || lit;
	GlassPanel_addBox( &pill, (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y, DONE_CORNER * k );
	TheDisplay->drawGlass( pill );
	DisplayString *label = NULL;
	if( c.role == ROLE_PATH )
		label = kept( theGlass.pathLabel, UnicodeString( picking ? u"Save" : u"Path" ), GlassFont_get( 21.0f * k, 800 ) );
	else if( c.role == ROLE_PROFILE )
		label = kept( theGlass.profileLabel, UnicodeString( u"Profile" ), GlassFont_get( 21.0f * k, 800 ) );
	else
		label = kept( theGlass.clearLabel, UnicodeString( u"Clear" ), GlassFont_get( 21.0f * k, 800 ) );
	drawIn( label, (Real)r.lo.x, (Real)r.lo.y, (Real)( r.hi.x - r.lo.x ), (Real)( r.hi.y - r.lo.y ), 1, lit ? YELLOW : INK );
}

/// the rank, "3 Star General", and five stars under it, as many gold as the rank
void drawTitle( Child &c )
{
	const Real k = theGlass.scale;
	const IRegion2D r = screenRect( c.window );
	const Real w = (Real)( r.hi.x - r.lo.x );
	drawIn( kept( theGlass.title, staticText( c.window ), GlassFont_get( 27.0f * k, 800 ) ),
					(Real)r.lo.x, (Real)r.lo.y, w, TITLE_H * k, 1, INK );
	Player *player = TheControlBar ? TheControlBar->getWatchedPlayer() : NULL;
	const Int rank = player ? player->getRankLevel() : 0;
	// (G69) at the size the Edit Mode window has them, still in the middle of their line and of the window
	const Real grow = Promotions_starSize() / 100.0f;
	const Real size = STAR_SIZE * grow * k, step = STAR_STEP * grow * k;
	const Real left = r.lo.x + w * 0.5f - ( 4.0f * step + size ) * 0.5f;
	const Real middle = r.lo.y + ( STARS_Y - TITLE_Y + STAR_SIZE * 0.5f ) * k;
	// (G69) a promotion: each new star, one a little after the other, fills from its foot, grows a little and back, a light
	// going out from it (Edit Mode's showing of it: the rank's own star)
	UnsignedInt started = 0;
	Int from = -1, to = -1;
	const Bool promoted = Promotions_rankUpGlow() && Promotions_rankUpShown( &started, &from, &to );
	if( promoted && from < 0 )
	{
		from = MAX( 0, rank - 1 );
		to = MAX( 1, rank );
	}
	const Real since = promoted ? (Real)( ::GetTickCount() - started ) : 0.0f;
	for( Int i = 0; i < 5; i++ )
	{
		const Real x = left + i * step + size * 0.5f;
		const Bool rising = promoted && i >= from && i < to && i < rank;
		const Real t = rising ? since - STAR_STAGGER_MS * ( i - from ) : 0.0f;
		if( !rising || t >= STAR_BURST_MS )
		{
			drawIcon( "PromoStar", x - size * 0.5f, middle - size * 0.5f, x + size * 0.5f, middle + size * 0.5f, i < rank ? YELLOW : STAR_OFF );
			continue;
		}
		const Real e = MAX( 0.0f, t ) / STAR_BURST_MS;
		const Real pop = t > 0.0f && t < STAR_POP_MS ? 0.3f * sinf( PI * t / STAR_POP_MS ) : 0.0f;
		const Real half = size * 0.5f * ( 1.0f + pop );
		// its light going out, behind it
		if( t > 0.0f && glowReady() )
			drawDot( x, middle, size * ( 1.4f + 2.4f * e ), glowColour( 0xFFD21F, 0.9f * ( 1.0f - e ) * ( 1.0f - e ) ) );
		// grey, filling gold from its foot
		drawIcon( "PromoStar", x - half, middle - half, x + half, middle + half, STAR_OFF );
		const Real fill = MAX( 0.0f, MIN( 1.0f, t / STAR_FILL_MS ) );
		if( fill <= 0.0f )
			continue;
		if( fill >= 1.0f || TheDisplay->isClippingEnabled() )
		{
			// a clip somebody else has up stays theirs: the star brightens instead
			drawIcon( "PromoStar", x - half, middle - half, x + half, middle + half,
								fill >= 1.0f ? YELLOW : (Color)( ( (UnsignedInt)YELLOW & 0x00FFFFFFu ) | ( (UnsignedInt)px( 255.0f * fill ) << 24 ) ) );
			continue;
		}
		IRegion2D clip;
		clip.lo.x = px( x - half - 4.0f * k );
		clip.hi.x = px( x + half + 4.0f * k );
		clip.hi.y = px( middle + half + 4.0f * k );
		clip.lo.y = px( middle + half - ( 2.0f * half ) * fill );
		TheDisplay->setClipRegion( &clip );
		drawIcon( "PromoStar", x - half, middle - half, x + half, middle + half, YELLOW );
		TheDisplay->enableClipping( FALSE );
	}
}

//-------------------------------------------------------------------------------------------------
/** The bubble over the window for the tile under the mouse: the power's name, its cost in points, and what
	* it does - the science's own name and description, as the build card has them (the first science of the
	* button's the general has not got, as ControlBar::populateBuildTooltipLayout picks it).  The first line
	* of the description in the writing's colour, the rest in the quieter one. */
//-------------------------------------------------------------------------------------------------
void drawBubble( GameWindow *tile )
{
	const CommandButton *command = (const CommandButton *)GadgetButtonGetData( tile );
	if( command == NULL || TheScienceStore == NULL )
		return;
	Player *player = TheControlBar ? TheControlBar->getWatchedPlayer() : NULL;
	ScienceType science = SCIENCE_INVALID;
	const ScienceVec &sciences = command->getScienceVec();
	for( size_t i = 0; i < sciences.size(); i++ )
	{
		science = sciences[ i ];
		if( player == NULL || !player->hasScience( science ) )
			break;
	}
	UnicodeString name, description;
	if( science == SCIENCE_INVALID || !TheScienceStore->getNameAndDescription( science, name, description ) )
	{
		if( TheGameText && command->getTextLabel().isNotEmpty() )
			name = TheGameText->fetch( command->getTextLabel() );
		if( TheGameText && command->getDescriptionLabel().isNotEmpty() )
			description = TheGameText->fetch( command->getDescriptionLabel() );
	}
	if( name.isEmpty() )
		return;
	const Int cost = science != SCIENCE_INVALID ? TheScienceStore->getSciencePurchaseCost( science ) : 0;
	UnicodeString costText;
	if( cost == 1 )
		costText = UnicodeString( u"1 point" );
	else if( cost > 1 )
		costText.format( u"%d points", cost );

	// the description: its first line, and what comes after it
	UnicodeString first, rest;
	{
		const Int n = description.getLength();
		Int i = 0;
		while( i < n && description.getCharAt( i ) != '\n' )
			first.concat( description.getCharAt( i++ ) );
		if( i < n )
			i++;
		while( i < n )
			rest.concat( description.getCharAt( i++ ) );
	}

	const Real k = theGlass.scale;
	const IRegion2D tileRect = screenRect( tile );
	const IRegion2D window = screenRect( theGlass.parent );
	const Real textW = ( BUBBLE_W - 2.0f * BUBBLE_PAD_X ) * k;

	DisplayString *lines[ 2 ] = { NULL, NULL };
	Real lineH[ 2 ] = { 0.0f, 0.0f };
	const UnicodeString parts[ 2 ] = { first, rest };
	const Real sizes[ 2 ] = { 17.0f, 16.0f };
	for( Int l = 0; l < 2; l++ )
	{
		if( parts[ l ].isEmpty() || TheDisplayStringManager == NULL )
			continue;
		GameFont *font = GlassFont_get( sizes[ l ] * k, 500 );
		DisplayString *&slot = theGlass.bubbleLine[ l ];
		if( slot == NULL )
			slot = TheDisplayStringManager->newDisplayString();
		if( slot == NULL )
			continue;
		if( slot->getFont() != font )
			slot->setFont( font );
		slot->setWordWrap( px( textW ) );		// lays it out again only when the width is new
		if( slot->peekText().compare( parts[ l ] ) != 0 )
			slot->setText( parts[ l ] );
		Int tw = 0, th = 0;
		slot->getSize( &tw, &th );
		lines[ l ] = slot;
		// a line of the picture is 22 high; a description that wraps takes as many as it needs
		lineH[ l ] = MAX( BUBBLE_LINE_H * k, (Real)th );
	}

	Real height = ( BUBBLE_PAD_TOP + BUBBLE_NAME_H + BUBBLE_PAD_FOOT ) * k;
	if( lines[ 0 ] )
		height += 2.0f * k + lineH[ 0 ];
	if( lines[ 1 ] )
		height += lineH[ 1 ] + ( lines[ 0 ] ? 0.0f : 2.0f * k );

	// over the tile's column, its foot a little above the window, never off the screen's sides
	Real cx = ( tileRect.lo.x + tileRect.hi.x ) * 0.5f;
	const Real half = BUBBLE_W * 0.5f * k;
	if( TheDisplay )
	{
		const Real screenW = (Real)TheDisplay->getWidth();
		cx = MAX( half + 4.0f * k, MIN( screenW - half - 4.0f * k, cx ) );
	}
	// (2026-12-05) a window HUD Edit Mode has put against the top of the screen has no room over it: the bubble hangs
	// under it then, its tail on its top; with no room under it either it stays on the screen, over the window's top
	Real top = window.lo.y - BUBBLE_GAP * k - height;
	Bool under = FALSE;
	if( top < 0.0f && TheDisplay != NULL )
	{
		if( window.hi.y + BUBBLE_GAP * k + height <= (Real)TheDisplay->getHeight() )
		{
			top = window.hi.y + BUBBLE_GAP * k;
			under = TRUE;
		}
		else
			top = 0.0f;
	}
	const Real foot = top + height;

	GlassPanel bubble;
	GlassPanel_init( &bubble, GLASS_MENU, HudGlass_menuLook() );
	bubble.over = TRUE;
	bubble.melt = BUBBLE_TAIL * k;
	bubble.colour = HudGlass_panelColour( HUD_ELEMENT_PROMOTIONS );		// (2026-12-05) the window's own glass colour
	GlassPanel_addBox( &bubble, cx - half, top, cx + half, foot, BUBBLE_CORNER * k );
	// the tail under the tile's column, on the bubble's straight foot (hanging under the window: on its top)
	const Real tailX = MAX( cx - half + BUBBLE_CORNER * k, MIN( cx + half - BUBBLE_CORNER * k, ( tileRect.lo.x + tileRect.hi.x ) * 0.5f ) );
	GlassPanel_addCircle( &bubble, tailX, under ? top - BUBBLE_TAIL_Y * k : foot + BUBBLE_TAIL_Y * k, BUBBLE_TAIL * k );
	TheDisplay->drawGlass( bubble );

	const Real left = cx - half + BUBBLE_PAD_X * k;
	Real y = top + BUBBLE_PAD_TOP * k;
	drawIn( kept( theGlass.bubbleName, name, GlassFont_get( 22.0f * k, 800 ) ), left, y, textW, BUBBLE_NAME_H * k, 0, INK );
	if( !costText.isEmpty() )
		drawIn( kept( theGlass.bubbleCost, costText, GlassFont_get( 16.0f * k, 700 ) ), left, y, textW, BUBBLE_NAME_H * k, 2, COST );
	y += BUBBLE_NAME_H * k + 2.0f * k;
	const Color colours[ 2 ] = { INK, SUB };
	for( Int l = 0; l < 2; l++ )
	{
		if( lines[ l ] == NULL )
			continue;
		Int tw = 0, th = 0;
		lines[ l ]->getSize( &tw, &th );
		// one line sits in the middle of its 22; more start where the first would
		Int fontH = th;
		GameFont *font = lines[ l ]->getFont();
		if( font )
			fontH = MIN( th, font->height );
		GlassText_draw( lines[ l ], px( left ), px( y + ( BUBBLE_LINE_H * k - fontH ) * 0.5f ), (UnsignedInt)colours[ l ] );
		y += lineH[ l ];
	}
}

//-------------------------------------------------------------------------------------------------
/** GenExpParent: the window as a pane of glass, a well for every tile's place, the bubble.  Under every
	* other style its own drawing, every window back where its layout put it. */
//-------------------------------------------------------------------------------------------------
void glassParentDraw( GameWindow *window, WinInstanceData *instData )
{
	if( window != theGlass.parent )
	{
		// a window we were not told about wears our drawing: a new layout, take it on
		GlassPromotion_attach( window );
		if( window != theGlass.parent )
			return;
	}
	keepHooks();
	if( !glassOn() || TheDisplay == NULL )
	{
		unglueLayout();
		theGlass.hover = NULL;
		if( theGlass.parentOwnDraw )
			theGlass.parentOwnDraw( window, instData );
		// (G69) the path's glow behind the picked powers, the points' pulse round them: under every style
		if( TheDisplay != NULL )
		{
			ICoord2D size;
			window->winGetSize( &size.x, &size.y );
			const Real unit = size.y > 0 ? (Real)size.y / DESIGN_HEIGHT : 1.0f;
			drawPathGlow( unit );
			drawPointsPulse( unit );
		}
		return;
	}

	ICoord2D size;
	window->winGetSize( &size.x, &size.y );
	theGlass.scale = size.y > 0 ? (Real)size.y / DESIGN_HEIGHT : 1.0f;
	glueLayout();
	theGlass.hover = underMouse();

	const Real k = theGlass.scale;
	const Int look = HudGlass_menuLook();
	const IRegion2D r = screenRect( window );

	// the window: a pane of glass, more frosted than the bar so its writing reads over a busy battlefield; (2026-12-05)
	// in its own glass colour when HUD Edit Mode gave it one (PromotionsGlassColour), as each bar has its own
	GlassPanel pane;
	GlassPanel_init( &pane, GLASS_MENU, look );
	pane.over = TRUE;
	pane.colour = HudGlass_panelColour( HUD_ELEMENT_PROMOTIONS );
	GlassPanel_addBox( &pane, (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y, WINDOW_CORNER * k );
	TheDisplay->drawGlass( pane );

	// a well for every place a power can stand, the empty ones too: two panels, a panel holds sixteen
	GlassPanel wells;
	GlassPanel_init( &wells, GLASS_WELL, look );
	wells.over = TRUE;
	for( Int i = 0; i < TILES; i++ )
	{
		Real x = 0.0f, y = 0.0f;
		tilePlace( i, &x, &y );
		if( wells.shapes >= GLASS_SHAPE_LIMIT )
		{
			TheDisplay->drawGlass( wells );
			GlassPanel_init( &wells, GLASS_WELL, look );
			wells.over = TRUE;
		}
		GlassPanel_addBox( &wells, r.lo.x + x * k, r.lo.y + y * k, r.lo.x + ( x + TILE_W ) * k, r.lo.y + ( y + TILE_H ) * k,
											 TILE_CORNER * k );
	}
	if( wells.shapes > 0 )
		TheDisplay->drawGlass( wells );

	// (G69) the powers path's glow round the picked powers' wells, behind their pictures; the points' pulse round their box
	drawPathGlow( k );
	drawPointsPulse( k );

	// the mouse over a power: the bubble over the window
	if( theGlass.hover != NULL )
	{
		const Child *c = childOf( theGlass.hover );
		if( c != NULL && c->role == ROLE_TILE && tileState( theGlass.hover ) != TILE_EMPTY )
			drawBubble( theGlass.hover );
	}
}

/// a window in the promotion window: ours under glass, its own under every other style
void glassChildDraw( GameWindow *window, WinInstanceData *instData )
{
	Child *c = childOf( window );
	if( c == NULL )
		return;
	if( !glassOn() || TheDisplay == NULL || !c->glued )
	{
		if( c->ownDraw )
			c->ownDraw( window, instData );
		// (G19) a power's place on the powers path, under every style; (G69) and its frame lights, round its square frame
		if( c->role == ROLE_TILE && TheDisplay != NULL )
		{
			const IRegion2D r = screenRect( window );
			const Real unit = (Real)( r.hi.y - r.lo.y ) / TILE_H;
			if( PowersPath_allowed() && pathPlaceOf( *c ) > 0 )
				drawFrameLights( r, 0.0f, unit );
			drawOrder( *c, r, unit );
		}
		return;
	}
	switch( c->role )
	{
		case ROLE_TILE:		drawTile( *c );		break;
		case ROLE_LABEL:	drawLabel( *c );	break;
		case ROLE_POINTS:	drawPoints( *c );	break;
		case ROLE_DONE:		drawDone( *c );		break;
		case ROLE_TITLE:	drawTitle( *c );	break;
		case ROLE_PATH:
		case ROLE_CLEAR:
		case ROLE_PROFILE:	drawPathPill( *c );	break;
	}
}

/// a tile's tooltip: under glass the bubble says it all, so the build card stays away
void glassTileTooltip( GameWindow *window, WinInstanceData *instData, UnsignedInt mouse )
{
	if( glassOn() )
		return;
	const Child *c = childOf( window );
	if( c != NULL && c->ownTooltip != NULL )
		c->ownTooltip( window, instData, mouse );
}

void addChild( GameWindow *parent, const char *name, Int role, Int index )
{
	if( theGlass.children >= CHILD_LIMIT )
		return;
	GameWindow *window = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( name ) );
	if( window == NULL )
		return;
	Child &c = theGlass.child[ theGlass.children++ ];
	c.window = window;
	c.role = role;
	c.index = index;
	c.ownDraw = window->winGetDrawFunc();
	if( c.ownDraw == glassChildDraw )
		c.ownDraw = NULL;		// ours from a layout that went before: keepHooks cannot tell, so no drawing of its own
	c.ownTooltip = window->winGetTooltipFunc();
	if( c.ownTooltip == glassTileTooltip )
		c.ownTooltip = NULL;
	window->winGetPosition( &c.ownPos.x, &c.ownPos.y );
	window->winGetSize( &c.ownSize.x, &c.ownSize.y );
	c.gluedPos = c.ownPos;
	c.gluedSize = c.ownSize;
	c.glued = FALSE;
	window->winSetDrawFunc( glassChildDraw );
	if( role == ROLE_TILE )
		window->winSetTooltipFunc( glassTileTooltip );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11; G19) One of the powers path's two buttons, made once in the window (GeneralsExpPoints.wnd has no
	* such buttons): where every other style shows it, a plain button at one end of the rank's line under the window's foot
	* - EA's window is 542 x 598 and the line runs 553 to 581 down it, the title centred in it - in the colours of the
	* window's own lettering; under glass a pill like Done (glassBox). */
//-------------------------------------------------------------------------------------------------
GameWindow *pathButton( GameWindow *parent, const char *name, Real x0, Real x1, const WideChar *label, const WideChar *tip )
{
	GameWindow *button = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( name ) );
	if( button != NULL )
		return button;
	Int pw = 0, ph = 0;
	parent->winGetSize( &pw, &ph );
	if( pw <= 0 || ph <= 0 )
		return NULL;
	const Real sx = (Real)pw / 542.0f, sy = (Real)ph / 598.0f;
	GameWindow *model = TheWindowManager->winGetWindowFromId( parent, NAMEKEY( "GeneralsExpPoints.wnd:ButtonExit" ) );
	WinInstanceData instData;
	instData.init();
	instData.m_style = GWS_PUSH_BUTTON | GWS_MOUSE_TRACK;
	instData.m_decoratedNameString = AsciiString( name );
	instData.m_id = TheNameKeyGenerator->nameToKey( instData.m_decoratedNameString );
	for( Int i = 0; i < 2; i++ )
	{
		instData.m_enabledDrawData[ i ].color = GameMakeColor( 14, 18, 26, 210 );
		instData.m_enabledDrawData[ i ].borderColor = GameMakeColor( 132, 144, 166, 255 );
		instData.m_hiliteDrawData[ i ].color = GameMakeColor( 34, 42, 58, 225 );
		instData.m_hiliteDrawData[ i ].borderColor = YELLOW;
		instData.m_disabledDrawData[ i ].color = GameMakeColor( 14, 18, 26, 150 );
		instData.m_disabledDrawData[ i ].borderColor = GameMakeColor( 70, 76, 88, 255 );
	}
	instData.m_enabledText.color = GameMakeColor( 255, 255, 255, 255 );
	instData.m_enabledText.borderColor = GameMakeColor( 0, 0, 0, 255 );
	instData.m_hiliteText.color = YELLOW;
	instData.m_hiliteText.borderColor = GameMakeColor( 0, 0, 0, 255 );
	instData.m_disabledText.color = GameMakeColor( 120, 124, 132, 255 );
	instData.m_disabledText.borderColor = GameMakeColor( 0, 0, 0, 255 );
	button = TheWindowManager->gogoGadgetPushButton( parent, WIN_STATUS_ENABLED, px( x0 * sx ), px( 553.0f * sy ),
																									 MAX( 1, px( ( x1 - x0 ) * sx ) ), MAX( 1, px( 28.0f * sy ) ),
																									 &instData, model ? model->winGetFont() : NULL, FALSE );
	if( button == NULL )
		return NULL;
	GadgetButtonSetText( button, UnicodeString( label ) );
	button->winSetTooltip( UnicodeString( tip ) );
	button->winHide( TRUE );		// GlassPromotion_pathButtons shows it where the path can be picked
	return button;
}

const WideChar *const PATH_TIP = u"Pick your powers in advance: each new promotion buys the next one on your path.";
const WideChar *const PATH_TIP_PICKING = u"Click powers to put them on your path or take them off. Save when it is done.";
const WideChar *const CLEAR_TIP = u"Empty the path: no more powers are bought by it.";

const WideChar *const PROFILE_TIP = u"Keep this path under a name for this general, or put back one you kept.";

void makePathButtons( GameWindow *parent )
{
	pathButton( parent, "GeneralsExpPoints.wnd:ButtonPowersPath", 450.0f, 524.0f, u"Path", PATH_TIP );
	// (G70) Clear a little narrower, Profile beside it, both clear of the rank's line in the middle
	pathButton( parent, "GeneralsExpPoints.wnd:ButtonPowersPathClear", 18.0f, 82.0f, u"Clear", CLEAR_TIP );
	pathButton( parent, "GeneralsExpPoints.wnd:ButtonPowersPathProfile", 88.0f, 158.0f, u"Profile", PROFILE_TIP );
}

//-------------------------------------------------------------------------------------------------
/** (G70) 2026-12-16: the powers path's profiles.  The Profile button beside Clear (while picking) opens their
	* menu over the window's lower left, its foot just above the two buttons: "Profiles for <the general>", his profiles by name
	* - a click puts that path back and shuts the menu, the cross at a row's right end deletes it, the one the path is now
	* written in gold - and under them a box to type a name in, Save beside it (Enter saves too): the path as it stands under
	* that name, for this general only (his own name again keeps the path over it).  While it is open the keys type into the
	* box, not the powers' keys; Escape, a click anywhere else, the path saved or the window shut close it.  A window of ours
	* over everything (WIN_STATUS_ABOVE: drawn last, the first to be clicked) with the name's box in it - so the keys the box
	* lets by (Escape, the modifiers) go on to the game as they always do - drawn as glass under glass, plain under every other
	* style; its size goes by the promotion window's. */
//-------------------------------------------------------------------------------------------------
const char *const PROFILE_MENU_NAME = "GeneralsExpPoints.wnd:PowersPathProfileMenu";
const char *const PROFILE_ENTRY_NAME = "GeneralsExpPoints.wnd:PowersPathProfileName";
const Real MENU_W						= 380.0f;
const Real MENU_PAD					= 14.0f;
const Real MENU_TITLE_H			= 32.0f;
const Real MENU_ROW_H				= 34.0f;
const Real MENU_ROW_STEP		= 39.0f;
const Real MENU_GAP					= 12.0f;		///< the list to the name's box
const Real MENU_ENTRY_H			= 40.0f;
const Real MENU_SAVE_W			= 92.0f;
const Real MENU_CORNER			= 22.0f;
const Real MENU_ROW_CORNER	= 17.0f;
const Real MENU_CROSS_W			= 36.0f;		///< a row's cross, at its right end
const Real MENU_ABOVE				= 10.0f;		///< its foot above the Clear and Profile buttons
const UnsignedInt MENU_FLASH_MS = 1400;	///< a profile just saved: its row lit
const Color MENU_CROSS_HOT	= GameMakeColor( 255, 120, 96, 255 );

struct ProfileMenu
{
	GameWindow *menu;			///< its window (top level, above), NULL until made or once the window system lets it go
	GameWindow *entry;		///< the name's box in it
	Bool open;
	Real unit;						///< a design pixel on this screen: the promotion window's
	Int rows;							///< the list's rows: the profiles, or one for the note when there are none
	Bool pressed;					///< the left button was down last frame (a press anywhere else shuts it)
	UnsignedInt flashAt;	///< ::GetTickCount() when a profile was saved, 0 none
	Int flashRow;
	DisplayString *title;
	DisplayString *note;
	DisplayString *save;
	DisplayString *typed;
	DisplayString *hint;
	DisplayString *cross[ PATH_PROFILE_LIMIT ];
	DisplayString *name[ PATH_PROFILE_LIMIT ];
	UnicodeString nameFrom[ PATH_PROFILE_LIMIT ];		///< what each row's name was cut from, and how wide it was let be
	Int nameWidth[ PATH_PROFILE_LIMIT ];
	UnicodeString titleFrom;												///< ...and the title's
	Int titleWidth;
};
ProfileMenu theMenu;

/// a part of the menu on the screen, 'x', 'y', 'w', 'h' design pixels from its top left
IRegion2D menuPart( const IRegion2D &menu, Real x, Real y, Real w, Real h )
{
	const Real u = theMenu.unit;
	IRegion2D r;
	r.lo.x = menu.lo.x + px( x * u );
	r.lo.y = menu.lo.y + px( y * u );
	r.hi.x = menu.lo.x + px( ( x + w ) * u );
	r.hi.y = menu.lo.y + px( ( y + h ) * u );
	return r;
}

Real menuEntryTop( Int rows )
{
	return MENU_PAD + MENU_TITLE_H + rows * MENU_ROW_STEP - ( MENU_ROW_STEP - MENU_ROW_H ) + MENU_GAP;
}

Real menuHeight( Int rows )
{
	return menuEntryTop( rows ) + MENU_ENTRY_H + MENU_PAD;
}

IRegion2D menuRow( const IRegion2D &menu, Int i )
{
	return menuPart( menu, MENU_PAD, MENU_PAD + MENU_TITLE_H + i * MENU_ROW_STEP, MENU_W - 2.0f * MENU_PAD, MENU_ROW_H );
}

IRegion2D menuCross( const IRegion2D &menu, Int i )
{
	return menuPart( menu, MENU_W - MENU_PAD - MENU_CROSS_W, MENU_PAD + MENU_TITLE_H + i * MENU_ROW_STEP, MENU_CROSS_W, MENU_ROW_H );
}

/// the name's box, relative to the menu
IRegion2D menuEntryPart( void )
{
	const IRegion2D origin = { { 0, 0 }, { 0, 0 } };
	return menuPart( origin, MENU_PAD, menuEntryTop( theMenu.rows ), MENU_W - 2.0f * MENU_PAD - MENU_SAVE_W - 8.0f, MENU_ENTRY_H );
}

IRegion2D menuSave( const IRegion2D &menu )
{
	return menuPart( menu, MENU_W - MENU_PAD - MENU_SAVE_W, menuEntryTop( theMenu.rows ), MENU_SAVE_W, MENU_ENTRY_H );
}

Bool inRect( const IRegion2D &r, Int x, Int y )
{
	return x >= r.lo.x && x < r.hi.x && y >= r.lo.y && y < r.hi.y;
}

ICoord2D mousePos( void )
{
	ICoord2D at = { -10000, -10000 };
	const MouseIO *io = TheMouse ? TheMouse->getMouseStatus() : NULL;
	if( io != NULL )
		at = io->pos;
	return at;
}

void menuSound( void )
{
	if( TheAudio != NULL )
	{
		AudioEventRTS click( "GUIGenShortcutClick" );
		TheAudio->addAudioEvent( &click );
	}
}

/// one of our windows of the promotion window (Clear, Profile), shown, its rectangle; FALSE none
Bool childRect( Int role, IRegion2D *r )
{
	for( Int i = 0; i < theGlass.children; i++ )
		if( theGlass.child[ i ].role == role && !theGlass.child[ i ].window->winIsHidden() )
		{
			*r = screenRect( theGlass.child[ i ].window );
			return TRUE;
		}
	return FALSE;
}

/// 'text' cut to 'width' in 'font' with an ellipsis where it stops, kept in 'slot' (cut again only when the text, the font or
/// the width is new: 'from' and 'fromWidth' are what it was cut from)
DisplayString *fitted( DisplayString *&slot, UnicodeString &from, Int &fromWidth, const UnicodeString &text, GameFont *font, Int width )
{
	if( slot != NULL && slot->getFont() == font && fromWidth == width && from.compare( text ) == 0 )
		return slot;
	from = text;
	fromWidth = width;
	UnicodeString shown = text;
	DisplayString *s = kept( slot, shown, font );
	if( s == NULL )
		return NULL;
	while( shown.getLength() > 1 && s->getWidth( -1 ) > width )
	{
		UnicodeString shorter;
		for( Int i = 0; i < shown.getLength() - 2 && i < text.getLength(); i++ )
			shorter.concat( shown.getCharAt( i ) );
		shorter.concat( (WideChar)0x2026 );
		if( shorter.getLength() >= shown.getLength() )
			break;
		shown = shorter;
		s = kept( slot, shown, font );
	}
	return s;
}

void profileMenuClose( void )
{
	if( !theMenu.open )
		return;
	theMenu.open = FALSE;
	if( theMenu.menu != NULL )
		theMenu.menu->winHide( TRUE );
	if( TheWindowManager != NULL && theMenu.entry != NULL && TheWindowManager->winGetFocus() == theMenu.entry )
		TheWindowManager->winSetFocus( NULL );
}

/// Save, or Enter in the name's box: the path under the name typed
void profileMenuSave( void )
{
	if( !theMenu.open || theMenu.entry == NULL )
		return;
	const UnicodeString typed = GadgetTextEntryGetText( theMenu.entry );
	const Int result = PowersPathProfiles_save( typed );
	menuSound();
	switch( result )
	{
		case PATH_PROFILE_SAVED:
		case PATH_PROFILE_SAVED_OVER:
		{
			// its row lit a moment, the box empty for the next
			theMenu.flashAt = ::GetTickCount() | 1;
			theMenu.flashRow = -1;
			for( Int i = 0; i < PowersPathProfiles_count(); i++ )
				if( PowersPathProfiles_isCurrent( i ) )
					theMenu.flashRow = i;
			if( TheInGameUI )
				TheInGameUI->message( UnicodeString( result == PATH_PROFILE_SAVED ? u"Powers path kept as \"%ls\"" : u"Powers path kept as \"%ls\" (over the one before)" ),
															theMenu.flashRow >= 0 ? PowersPathProfiles_name( theMenu.flashRow ).str() : typed.str() );
			GadgetTextEntrySetText( theMenu.entry, UnicodeString::TheEmptyString );
			break;
		}
		case PATH_PROFILE_NO_NAME:
			if( TheInGameUI )
				TheInGameUI->message( UnicodeString( u"Type a name for this path first." ) );
			break;
		case PATH_PROFILE_NO_PATH:
			if( TheInGameUI )
				TheInGameUI->message( UnicodeString( u"Pick powers for the path first: an empty path is not kept." ) );
			break;
		case PATH_PROFILE_FULL:
			if( TheInGameUI )
				TheInGameUI->message( UnicodeString( u"This general has %d profiles already: delete one first." ), (Int)PATH_PROFILE_LIMIT );
			break;
		default:
			break;
	}
}

void profileMenuClick( Int x, Int y )
{
	if( !theMenu.open || theMenu.menu == NULL )
		return;
	const IRegion2D r = screenRect( theMenu.menu );
	const Int count = PowersPathProfiles_count();
	for( Int i = 0; i < count; i++ )
	{
		if( inRect( menuCross( r, i ), x, y ) )
		{
			const UnicodeString name = PowersPathProfiles_name( i );
			PowersPathProfiles_remove( i );
			menuSound();
			if( TheInGameUI )
				TheInGameUI->message( UnicodeString( u"Profile \"%ls\" deleted" ), name.str() );
			theMenu.flashAt = 0;
			break;
		}
		if( inRect( menuRow( r, i ), x, y ) )
		{
			const UnicodeString name = PowersPathProfiles_name( i );
			PowersPathProfiles_load( i );
			menuSound();
			if( TheInGameUI )
				TheInGameUI->message( UnicodeString( u"Powers path: profile \"%ls\" put back" ), name.str() );
			profileMenuClose();
			return;
		}
	}
	if( inRect( menuSave( r ), x, y ) )
		profileMenuSave();
	// the keys go on typing into the box
	if( theMenu.open && theMenu.entry != NULL && TheWindowManager != NULL )
		TheWindowManager->winSetFocus( theMenu.entry );
}

void profileMenuDraw( GameWindow *window, WinInstanceData * )
{
	if( !theMenu.open || TheDisplay == NULL )
		return;
	const IRegion2D r = screenRect( window );
	const Real u = theMenu.unit;
	const Bool glass = glassOn();
	const Int count = PowersPathProfiles_count();
	const ICoord2D mouse = mousePos();
	const UnsignedInt now = ::GetTickCount();
	const Bool flashing = theMenu.flashAt != 0 && now - theMenu.flashAt < MENU_FLASH_MS;

	// the pane: the window's own glass, or plain
	if( glass )
	{
		GlassPanel pane;
		GlassPanel_init( &pane, GLASS_MENU, HudGlass_menuLook() );
		pane.over = TRUE;
		pane.colour = HudGlass_panelColour( HUD_ELEMENT_PROMOTIONS );
		GlassPanel_addBox( &pane, (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y, MENU_CORNER * u );
		TheDisplay->drawGlass( pane );
	}
	else
	{
		TheDisplay->drawFillRect( r.lo.x, r.lo.y, r.hi.x - r.lo.x, r.hi.y - r.lo.y, GameMakeColor( 10, 14, 20, 236 ) );
		TheDisplay->drawOpenRect( r.lo.x, r.lo.y, r.hi.x - r.lo.x, r.hi.y - r.lo.y, 1.0f, GameMakeColor( 132, 144, 166, 255 ) );
	}

	// whose they are
	UnicodeString title;
	const UnicodeString general = PowersPathProfiles_general();
	if( general.isEmpty() )
		title = UnicodeString( u"Profiles" );
	else
		title.format( u"Profiles for %ls", general.str() );
	const IRegion2D head = menuPart( r, MENU_PAD + 4.0f, MENU_PAD, MENU_W - 2.0f * MENU_PAD - 8.0f, MENU_TITLE_H - 6.0f );
	drawIn( fitted( theMenu.title, theMenu.titleFrom, theMenu.titleWidth, title, GlassFont_get( 18.0f * u, 800 ), head.hi.x - head.lo.x ),
					(Real)head.lo.x, (Real)head.lo.y, (Real)( head.hi.x - head.lo.x ), (Real)( head.hi.y - head.lo.y ), 0, SUB );

	// the profiles, or a word on how to keep one
	GameFont *nameFont = GlassFont_get( 19.0f * u, 700 );
	for( Int i = 0; i < count && i < PATH_PROFILE_LIMIT; i++ )
	{
		const IRegion2D row = menuRow( r, i ), cross = menuCross( r, i );
		const Bool overCross = inRect( cross, mouse.x, mouse.y );
		const Bool overRow = inRect( row, mouse.x, mouse.y ) && !overCross;
		const Bool lit = flashing && theMenu.flashRow == i;
		const Bool current = PowersPathProfiles_isCurrent( i );
		if( glass )
		{
			GlassPanel pill;
			GlassPanel_init( &pill, GLASS_BUTTON, HudGlass_menuLook() );
			pill.over = TRUE;
			pill.gold = overRow || lit;
			GlassPanel_addBox( &pill, (Real)row.lo.x, (Real)row.lo.y, (Real)row.hi.x, (Real)row.hi.y, MENU_ROW_CORNER * u );
			TheDisplay->drawGlass( pill );
		}
		else
		{
			TheDisplay->drawFillRect( row.lo.x, row.lo.y, row.hi.x - row.lo.x, row.hi.y - row.lo.y,
																overRow ? GameMakeColor( 34, 42, 58, 230 ) : GameMakeColor( 18, 22, 30, 220 ) );
			TheDisplay->drawOpenRect( row.lo.x, row.lo.y, row.hi.x - row.lo.x, row.hi.y - row.lo.y, 1.0f,
																overRow || lit ? YELLOW : GameMakeColor( 70, 78, 92, 255 ) );
		}
		const Int textX = row.lo.x + px( 14.0f * u );
		const Int textW = cross.lo.x - px( 6.0f * u ) - textX;
		DisplayString *name = fitted( theMenu.name[ i ], theMenu.nameFrom[ i ], theMenu.nameWidth[ i ], PowersPathProfiles_name( i ),
																	nameFont, MAX( 8, textW ) );
		drawIn( name, (Real)textX, (Real)row.lo.y, (Real)textW, (Real)( row.hi.y - row.lo.y ), 0, current ? YELLOW : INK );
		DisplayString *x = kept( theMenu.cross[ i ], UnicodeString( u"×" ), GlassFont_get( 24.0f * u, 800 ) );
		drawIn( x, (Real)cross.lo.x, (Real)cross.lo.y, (Real)( cross.hi.x - cross.lo.x ), (Real)( cross.hi.y - cross.lo.y ), 1,
						overCross ? MENU_CROSS_HOT : SUB );
	}
	if( count == 0 )
	{
		const IRegion2D row = menuRow( r, 0 );
		drawIn( kept( theMenu.note, UnicodeString( u"None yet: type a name and Save." ), GlassFont_get( 17.0f * u, 600 ) ),
						row.lo.x + 4.0f * u, (Real)row.lo.y, (Real)( row.hi.x - row.lo.x ), (Real)( row.hi.y - row.lo.y ), 0, SUB );
	}

	// Save
	const IRegion2D save = menuSave( r );
	const Bool ready = theMenu.entry != NULL && !GadgetTextEntryGetText( theMenu.entry ).isEmpty();
	const Bool overSave = inRect( save, mouse.x, mouse.y );
	if( glass )
	{
		GlassPanel pill;
		GlassPanel_init( &pill, GLASS_BUTTON, HudGlass_menuLook() );
		pill.over = TRUE;
		pill.gold = overSave && ready;
		GlassPanel_addBox( &pill, (Real)save.lo.x, (Real)save.lo.y, (Real)save.hi.x, (Real)save.hi.y, MENU_ENTRY_H * 0.5f * u );
		TheDisplay->drawGlass( pill );
	}
	else
	{
		TheDisplay->drawFillRect( save.lo.x, save.lo.y, save.hi.x - save.lo.x, save.hi.y - save.lo.y,
															overSave && ready ? GameMakeColor( 34, 42, 58, 230 ) : GameMakeColor( 14, 18, 26, 210 ) );
		TheDisplay->drawOpenRect( save.lo.x, save.lo.y, save.hi.x - save.lo.x, save.hi.y - save.lo.y, 1.0f,
															overSave && ready ? YELLOW : GameMakeColor( 132, 144, 166, 255 ) );
	}
	drawIn( kept( theMenu.save, UnicodeString( u"Save" ), GlassFont_get( 20.0f * u, 800 ) ), (Real)save.lo.x, (Real)save.lo.y,
					(Real)( save.hi.x - save.lo.x ), (Real)( save.hi.y - save.lo.y ), 1, ready ? INK : SUB );
}

/// the name's box: a well with what is typed, or a hint while it is empty, and the caret while it has the keys
void profileEntryDraw( GameWindow *window, WinInstanceData * )
{
	if( !theMenu.open || TheDisplay == NULL )
		return;
	const IRegion2D r = screenRect( window );
	const Real u = theMenu.unit;
	const Bool focused = TheWindowManager != NULL && TheWindowManager->winGetFocus() == window;
	if( glassOn() )
	{
		GlassPanel well;
		GlassPanel_init( &well, GLASS_WELL, HudGlass_menuLook() );
		well.over = TRUE;
		well.gold = focused;
		GlassPanel_addBox( &well, (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y, 14.0f * u );
		TheDisplay->drawGlass( well );
	}
	else
	{
		TheDisplay->drawFillRect( r.lo.x, r.lo.y, r.hi.x - r.lo.x, r.hi.y - r.lo.y, GameMakeColor( 4, 6, 10, 235 ) );
		TheDisplay->drawOpenRect( r.lo.x, r.lo.y, r.hi.x - r.lo.x, r.hi.y - r.lo.y, 1.0f, focused ? YELLOW : GameMakeColor( 90, 98, 112, 255 ) );
	}
	const UnicodeString text = GadgetTextEntryGetText( window );
	GameFont *font = GlassFont_get( 19.0f * u, 600 );
	const Real x = r.lo.x + 12.0f * u, w = ( r.hi.x - r.lo.x ) - 24.0f * u;
	Int textW = 0;
	if( text.isEmpty() )
	{
		if( !focused )
			drawIn( kept( theMenu.hint, UnicodeString( u"Name, e.g. Skirmish" ), font ), x, (Real)r.lo.y, w, (Real)( r.hi.y - r.lo.y ), 0, SUB );
	}
	else
	{
		DisplayString *s = kept( theMenu.typed, text, font );
		if( s != NULL )
			textW = s->getWidth( -1 );
		drawIn( s, x, (Real)r.lo.y, w, (Real)( r.hi.y - r.lo.y ), 0, INK );
	}
	if( focused && ( ::GetTickCount() / 530 ) % 2 == 0 )
	{
		const Int h = px( 22.0f * u );
		const Int cx = px( x ) + MIN( textW, px( w ) ) + MAX( 1, px( 1.0f * u ) );
		TheDisplay->drawFillRect( cx, ( r.lo.y + r.hi.y - h ) / 2, MAX( 1, px( 2.0f * u ) ), h, YELLOW );
	}
}

WindowMsgHandledType profileMenuInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{
		case GWM_LEFT_UP:
			profileMenuClick( LOLONGTOSHORT( mData1 ), HILONGTOSHORT( mData1 ) );
			return MSG_HANDLED;
		case GWM_CHAR:
			// Escape, let by the name's box: the menu shuts, the promotion window stays
			if( mData1 == KEY_ESC )
			{
				if( BitTest( mData2, KEY_STATE_DOWN ) )
				{
					profileMenuClose();
					menuSound();
				}
				return MSG_HANDLED;
			}
			return MSG_IGNORED;
		case GWM_LEFT_DOWN:
		case GWM_LEFT_DRAG:
		case GWM_LEFT_DOUBLE_CLICK:
		case GWM_RIGHT_DOWN:
		case GWM_RIGHT_UP:
		case GWM_RIGHT_DRAG:
		case GWM_MIDDLE_DOWN:
		case GWM_MIDDLE_UP:
		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
		case GWM_MOUSE_ENTERING:
		case GWM_MOUSE_LEAVING:
		case GWM_MOUSE_POS:
			return MSG_HANDLED;
	}
	return MSG_IGNORED;
}

WindowMsgHandledType profileMenuSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg )
	{
		case GWM_INPUT_FOCUS:
			// the keys are the name's box's, not the menu's
			if( mData1 == TRUE )
				*(Bool *)mData2 = FALSE;
			return MSG_HANDLED;
		case GEM_EDIT_DONE:
			profileMenuSave();
			return MSG_HANDLED;
		case GWM_DESTROY:
			// the window system lets it go (a new match's screens): made again when it is wanted
			if( window == theMenu.menu )
			{
				theMenu.menu = theMenu.entry = NULL;
				theMenu.open = FALSE;
			}
			return MSG_HANDLED;
		case GGM_FOCUS_CHANGE:
		case GEM_UPDATE_TEXT:
		case GBM_MOUSE_ENTERING:
		case GBM_MOUSE_LEAVING:
		case GGM_LEFT_DRAG:
			return MSG_HANDLED;
	}
	return MSG_IGNORED;
}

/// the menu's window and its name's box, made the first time they are wanted
Bool profileMenuMake( void )
{
	if( TheWindowManager == NULL || TheNameKeyGenerator == NULL )
		return FALSE;
	if( theMenu.menu == NULL )
	{
		WinInstanceData instData;
		instData.init();
		instData.m_style = GWS_USER_WINDOW;
		instData.m_decoratedNameString = AsciiString( PROFILE_MENU_NAME );
		instData.m_id = TheNameKeyGenerator->nameToKey( instData.m_decoratedNameString );
		theMenu.menu = TheWindowManager->winCreate( NULL, WIN_STATUS_ENABLED | WIN_STATUS_ABOVE | WIN_STATUS_HIDDEN, 0, 0, 100, 100,
																								profileMenuSystem, &instData );
		theMenu.entry = NULL;
		if( theMenu.menu == NULL )
			return FALSE;
		theMenu.menu->winSetInputFunc( profileMenuInput );
		theMenu.menu->winSetDrawFunc( profileMenuDraw );
	}
	if( theMenu.entry == NULL )
	{
		WinInstanceData instData;
		instData.init();
		instData.m_style = GWS_ENTRY_FIELD | GWS_MOUSE_TRACK;
		instData.m_decoratedNameString = AsciiString( PROFILE_ENTRY_NAME );
		instData.m_id = TheNameKeyGenerator->nameToKey( instData.m_decoratedNameString );
		EntryData entryData;
		memset( &entryData, 0, sizeof( entryData ) );
		entryData.maxTextLen = PATH_PROFILE_NAME_CHARS + 1;
		theMenu.entry = TheWindowManager->gogoGadgetTextEntry( theMenu.menu, WIN_STATUS_ENABLED, 0, 0, 100, 30, &instData, &entryData,
																												 GlassFont_get( 19.0f, 600 ), FALSE );
		if( theMenu.entry == NULL )
			return FALSE;
		theMenu.entry->winSetDrawFunc( profileEntryDraw );
	}
	return TRUE;
}

/// while it is open, once a frame: where it stands - its foot above Clear and Profile, inside the promotion window - and how
/// big, the name's box in it; shut by a press anywhere else
void profileMenuUpdate( Bool allowed, Bool picking )
{
	if( !theMenu.open )
		return;
	IRegion2D anchor, parent;
	if( !allowed || !picking || theGlass.parent == NULL || theMenu.menu == NULL || theGlass.parent->winIsHidden()
			|| !childRect( ROLE_CLEAR, &anchor ) )
	{
		profileMenuClose();
		return;
	}
	parent = screenRect( theGlass.parent );
	ICoord2D size;
	theGlass.parent->winGetSize( &size.x, &size.y );
	theMenu.unit = size.y > 0 ? (Real)size.y / DESIGN_HEIGHT : 1.0f;
	theMenu.rows = MAX( 1, MIN( PowersPathProfiles_count(), (Int)PATH_PROFILE_LIMIT ) );
	const Real u = theMenu.unit;
	const Int w = px( MENU_W * u ), h = px( menuHeight( theMenu.rows ) * u );
	Int left = MAX( parent.lo.x, MIN( anchor.lo.x, parent.hi.x - w ) );
	Int top = MAX( parent.lo.y + px( 6.0f * u ), anchor.lo.y - px( MENU_ABOVE * u ) - h );
	ICoord2D at, now;
	theMenu.menu->winGetPosition( &at.x, &at.y );
	theMenu.menu->winGetSize( &now.x, &now.y );
	if( at.x != left || at.y != top )
		theMenu.menu->winSetPosition( left, top );
	if( now.x != w || now.y != h )
		theMenu.menu->winSetSize( w, h );
	if( theMenu.entry != NULL )
	{
		const IRegion2D e = menuEntryPart();
		theMenu.entry->winGetPosition( &at.x, &at.y );
		theMenu.entry->winGetSize( &now.x, &now.y );
		if( at.x != e.lo.x || at.y != e.lo.y )
			theMenu.entry->winSetPosition( e.lo.x, e.lo.y );
		if( now.x != e.hi.x - e.lo.x || now.y != e.hi.y - e.lo.y )
			theMenu.entry->winSetSize( e.hi.x - e.lo.x, e.hi.y - e.lo.y );
	}
	// a press anywhere but on it and on the Profile button (whose own click shuts it) shuts it
	const MouseIO *io = TheMouse ? TheMouse->getMouseStatus() : NULL;
	const Bool down = io != NULL && io->leftState != MBS_Up;
	if( down && !theMenu.pressed )
	{
		IRegion2D menu = screenRect( theMenu.menu ), profile;
		const Bool onProfile = childRect( ROLE_PROFILE, &profile ) && inRect( profile, io->pos.x, io->pos.y );
		if( !inRect( menu, io->pos.x, io->pos.y ) && !onProfile )
		{
			theMenu.pressed = down;
			profileMenuClose();
			return;
		}
	}
	theMenu.pressed = down;
}

Bool profileMenuIsOpen( void )
{
	return theMenu.open;
}

void profileMenuOpen( void )
{
	if( theMenu.open || theGlass.parent == NULL || !PowersPath_allowed() || !PowersPath_editing() || !profileMenuMake() )
		return;
	theMenu.open = TRUE;
	theMenu.flashAt = 0;
	const MouseIO *io = TheMouse ? TheMouse->getMouseStatus() : NULL;
	theMenu.pressed = io != NULL && io->leftState != MBS_Up;
	GadgetTextEntrySetText( theMenu.entry, UnicodeString::TheEmptyString );
	profileMenuUpdate( TRUE, TRUE );
	if( !theMenu.open )
		return;
	theMenu.menu->winHide( FALSE );
	theMenu.menu->winBringToTop();
	TheWindowManager->winSetFocus( theMenu.entry );
}

}	// namespace

//-------------------------------------------------------------------------------------------------
void GlassPromotion_attach( GameWindow *parent )
{
	if( parent == NULL || TheWindowManager == NULL )
		return;

	// the windows of a layout that went before are gone with it: start again (the strings stay)
	GameWinDrawFunc parentDraw = parent->winGetDrawFunc();
	if( parentDraw == glassParentDraw )
		parentDraw = ( parent == theGlass.parent ) ? theGlass.parentOwnDraw : NULL;
	theGlass.parent = parent;
	theGlass.parentOwnDraw = parentDraw;
	theGlass.children = 0;
	theGlass.hover = NULL;
	theGlass.scale = 1.0f;
	parent->winSetDrawFunc( glassParentDraw );

	AsciiString name;
	Int index = 0;
	for( Int i = 0; i < MAX_PURCHASE_SCIENCE_RANK_1; i++ )
	{
		name.format( "GeneralsExpPoints.wnd:ButtonRank1Number%d", i );
		addChild( parent, name.str(), ROLE_TILE, index++ );
	}
	for( Int i = 0; i < MAX_PURCHASE_SCIENCE_RANK_3; i++ )
	{
		name.format( "GeneralsExpPoints.wnd:ButtonRank3Number%d", i );
		addChild( parent, name.str(), ROLE_TILE, index++ );
	}
	for( Int i = 0; i < MAX_PURCHASE_SCIENCE_RANK_8; i++ )
	{
		name.format( "GeneralsExpPoints.wnd:ButtonRank8Number%d", i );
		addChild( parent, name.str(), ROLE_TILE, index++ );
	}
	addChild( parent, "GeneralsExpPoints.wnd:StaticTextRank1Required", ROLE_LABEL, 0 );
	addChild( parent, "GeneralsExpPoints.wnd:StaticTextRank3Required", ROLE_LABEL, 1 );
	addChild( parent, "GeneralsExpPoints.wnd:StaticTextRank8Required", ROLE_LABEL, 2 );
	addChild( parent, "GeneralsExpPoints.wnd:StaticTextRankPointsAvailable", ROLE_POINTS, 0 );
	addChild( parent, "GeneralsExpPoints.wnd:ButtonExit", ROLE_DONE, 0 );
	addChild( parent, "GeneralsExpPoints.wnd:StaticTextTitle", ROLE_TITLE, 0 );
	// (G19) the powers path's buttons, ours: made already (GlassPromotion_makePathButtons), or here at the latest
	makePathButtons( parent );
	addChild( parent, "GeneralsExpPoints.wnd:ButtonPowersPath", ROLE_PATH, 0 );
	addChild( parent, "GeneralsExpPoints.wnd:ButtonPowersPathClear", ROLE_CLEAR, 0 );
	addChild( parent, "GeneralsExpPoints.wnd:ButtonPowersPathProfile", ROLE_PROFILE, 0 );		// (G70)
}

//-------------------------------------------------------------------------------------------------
Bool GlassPromotion_isOpen( void )
{
	if( TheControlBar == NULL || !TheControlBar->isPurchaseScienceVisible() )
		return FALSE;
	// a layout made without anyone telling us: take it on now
	if( glassOn() && TheWindowManager != NULL )
	{
		GameWindow *parent = TheWindowManager->winGetWindowFromId( NULL, NAMEKEY( "GeneralsExpPoints.wnd:GenExpParent" ) );
		if( parent != NULL && parent->winGetDrawFunc() != glassParentDraw )
			GlassPromotion_attach( parent );
	}
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05) HUD Edit Mode has put the window where the player wants it and at his size, and every window in it
	* where the layout puts it at that size.  So each one's own place is where it stands now (glueLayout takes it as such when
	* it is not glued; one glued that happens to stand just where the glass had it would otherwise keep the place it had at
	* the old size), and the glass puts them where the picture has them at the new size the next time it is drawn. */
//-------------------------------------------------------------------------------------------------
void GlassPromotion_relaid( void )
{
	for( Int i = 0; i < theGlass.children; i++ )
		theGlass.child[ i ].glued = FALSE;
}

//-------------------------------------------------------------------------------------------------
void GlassPromotion_makePathButtons( GameWindow *parent )
{
	if( parent != NULL && TheWindowManager != NULL )
		makePathButtons( parent );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11; G19) The powers path's buttons as the path has them now: Path shown where the window shows the local
	* player's own general live (not watching anybody, not a replay), reading Save while picking - under every other style
	* with the gold edge as well - and Clear shown only while picking. */
//-------------------------------------------------------------------------------------------------
void GlassPromotion_pathButtons( void )
{
	const Bool allowed = PowersPath_allowed();
	const Bool picking = PowersPath_editing();
	for( Int i = 0; i < theGlass.children; i++ )
	{
		Child &c = theGlass.child[ i ];
		if( c.role != ROLE_PATH && c.role != ROLE_CLEAR && c.role != ROLE_PROFILE )
			continue;
		const Bool show = c.role == ROLE_PATH ? allowed : ( allowed && picking );		// (G70) Profile as Clear
		if( c.window->winIsHidden() == show )
			c.window->winHide( !show );
		if( c.role != ROLE_PATH )
			continue;
		const UnicodeString label( picking ? u"Save" : u"Path" );
		if( c.window->winGetText().compare( label ) != 0 )
		{
			GadgetButtonSetText( c.window, label );
			c.window->winSetTooltip( UnicodeString( picking ? PATH_TIP_PICKING : PATH_TIP ) );
			for( Int k = 0; k < 2; k++ )
			{
				c.window->winSetEnabledBorderColor( k, picking ? YELLOW : GameMakeColor( 132, 144, 166, 255 ) );
				c.window->winSetEnabledColor( k, picking ? GameMakeColor( 40, 34, 10, 225 ) : GameMakeColor( 14, 18, 26, 210 ) );
			}
		}
	}
	// (G70) the profiles' menu, while it is open
	profileMenuUpdate( allowed, picking );
}

//-------------------------------------------------------------------------------------------------
/** (G70) the powers path's profiles' menu: the Profile button opens it or shuts it again; anything else the window does shuts
	* it */
//-------------------------------------------------------------------------------------------------
void GlassPromotion_toggleProfileMenu( void )
{
	if( theMenu.open )
		profileMenuClose();
	else
		profileMenuOpen();
}

void GlassPromotion_closeProfileMenu( void )
{
	profileMenuClose();
}

Bool GlassPromotion_profileMenuOpen( void )
{
	return theMenu.open;
}

//-------------------------------------------------------------------------------------------------
/** (G19) The power's tile at a point of the screen, shown, enabled or not (a disabled one lets its clicks through to the
	* window, GeneralsExpPointsInput); NULL none. */
//-------------------------------------------------------------------------------------------------
GameWindow *GlassPromotion_tileAt( Int x, Int y )
{
	for( Int i = 0; i < theGlass.children; i++ )
	{
		Child &c = theGlass.child[ i ];
		if( c.role != ROLE_TILE || c.window->winIsHidden() )
			continue;
		const IRegion2D r = screenRect( c.window );
		if( x >= r.lo.x && x < r.hi.x && y >= r.lo.y && y < r.hi.y )
			return c.window;
	}
	return NULL;
}
