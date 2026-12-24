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

// FILE: GlassMenus.cpp ////////////////////////////////////////////////////////////////////////////
// (2026-12-04 G4) The windows the in-game Escape menu opens, in Frosted Glass (GameClient/GlassMenus.h).
//
// The windows stay the game's own - OptionsMenuClassic.wnd, PopupSaveLoad.wnd, MessageBox.wnd, QuitMessageBox.wnd -
// laid out as they are, every control the gadget it was, with its callbacks, its values and its keys.  Only the draw
// function of each is ours, and ours hands back to the window's own whenever the glass is off.  Each window is given a
// part by what it is, drawn as HUD Edit Mode draws its glass windows (QuitMenu.cpp, picture 3598cca8):
//   a window (a dialog's body)   a pane of glass (GLASS_MENU); the glass of every control on it is drawn with it, a kind
//                                at a time (the wells, the buttons, the ones that are on), as Edit Mode draws its own
//   a push button                a glass pill, its words in Inter; the one that says yes (Accept, Yes, OK, the Save /
//                                Load questions' own) on the blue pill with dark words, as Edit Mode's Save
//   Options' page buttons        one well along them, the open page's pill blue in it, as the Glass window's Edge bending
//   a tick box                   a small glass square, blue with the tick when ticked, its words beside it
//   a slider                     a thin track, the part up to the knob in the look's accent, a round white knob
//   a drop-down list             a well with its choice and a chevron; open, the heavier glass hanging from it, the choice
//                                on a blue pill with its tick, and what it lies over left out, as Edit Mode's lists
//   a list                       a well, the picked row on a blue pill, the row under the mouse with the gold line
//   a box to type in             a well, the words and the caret
//   the writing                  Inter: the title across the window's middle, the groups' headings in spaced capitals
// The veil behind a dialog and the pictures (the Exit question's logo) keep their own drawing.  Sizes are in the
// layouts' own 600-line units, at the one scale a match fits these 800x600 layouts at (GameWindowManagerScript.cpp).

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "Common/NameKeyGenerator.h"
#include "GameClient/ControlBar.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindow.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetSlider.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GlassMenus.h"
#include "GameClient/GlassPanel.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/IMEManager.h"
#include "GameClient/Image.h"
#include "GameClient/InGameUI.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Mouse.h"
#include "GameClient/Shell.h"
#include "GameClient/WindowLayout.h"
#include "GameLogic/GameLogic.h"

#include <map>
#include <set>
#include <vector>
#include <math.h>
#include <wctype.h>

namespace
{

//-------------------------------------------------------------------------------------------------
// What each window is under the glass
//-------------------------------------------------------------------------------------------------
enum MenuRole
{
	ROLE_OWN = -1,				///< its own drawing always (the veil behind a dialog, a picture): not dressed at all
	ROLE_NONE = 0,				///< nothing under the glass: a line, a frame, a page, a part its gadget draws for it
	ROLE_PANEL,						///< a window: a pane of glass, the glass of the controls on it drawn with it
	ROLE_BUTTON,					///< a push button: a glass pill (MenuButtonKind)
	ROLE_CHECK,						///< a tick box and its words
	ROLE_RADIO,						///< a round one
	ROLE_SLIDER,					///< a horizontal slider: a thin track, a round knob
	ROLE_COMBO,						///< a drop-down list's field: a well, its choice, a chevron
	ROLE_DROP_LIST,				///< ...its list, open: heavier glass hanging from the field
	ROLE_LIST,						///< a list: a well and its rows
	ROLE_ENTRY,						///< a box to type in (MenuEntryKind)
	ROLE_SCROLLBAR,				///< a list's scroll bar: a faint track
	ROLE_SCROLL_THUMB,		///< ...its thumb
	ROLE_SCROLL_UP,				///< ...its arrows
	ROLE_SCROLL_DOWN,
	ROLE_TEXT,						///< writing (MenuTextKind)
};

enum MenuTextKind
{
	TEXT_LABEL = 0,				///< a setting's name, anything not below
	TEXT_TITLE,						///< the window's title: across its middle
	TEXT_HEADING,					///< a group's heading: spaced capitals, quieter (Options' GroupHeading*)
	TEXT_NOTE,						///< a note under a setting, quieter and smaller (Options' *Note)
	TEXT_VALUE,						///< a slider's readout (Options' Value*)
	TEXT_SMALL,						///< the version line
	TEXT_MESSAGE,					///< a question or a message in a dialog
};

enum MenuButtonKind
{
	BUTTON_PLAIN = 0,
	BUTTON_PRIMARY,				///< the one that says yes: the blue pill
	BUTTON_TAB,						///< one of Options' page buttons: the open page's is the disabled one
};

enum MenuEntryKind
{
	ENTRY_WELL = 0,				///< in a well of its own
	ENTRY_BARE,						///< the field of a drop-down list one can type in: the list draws the well
};

//-------------------------------------------------------------------------------------------------
// The sizes, in the layouts' 600-line units (at 1440 lines a unit is 2.4 pixels): Edit Mode's at 1440 lines over 2.4
//-------------------------------------------------------------------------------------------------
const Real PANEL_CORNER		= 12.5f;	///< a window's corners (Edit Mode's 30)
const Real PILL_HEIGHT		= 21.0f;	///< a button's pill at most (Edit Mode's 50)
const Real FIELD_HEIGHT		= 20.0f;	///< a well to pick or type in, at most (Edit Mode's 42 to 48)
const Real FIELD_CORNER		= 5.0f;		///< (Edit Mode's 12)
const Real FIELD_INSET		= 4.0f;		///< its words in from its left
const Real LIST_CORNER		= 6.0f;
const Real BOX_SIDE				= 11.5f;	///< a tick box (Edit Mode's 28)
const Real BOX_CORNER			= 3.0f;		///< (Edit Mode's 7)
const Real BOX_GAP				= 5.0f;		///< from the box to its words (Edit Mode's 12)
const Real TRACK					= 2.1f;		///< a slider's track (Edit Mode's 5)
const Real KNOB						= 5.4f;		///< its knob's radius (Edit Mode's 13)
const Real TAB_HEIGHT			= 22.0f;	///< the page buttons' well, at most
const Real TAB_INSET			= 1.8f;		///< the open page's pill in from the well's edge
const Real CHEVRON				= 9.5f;		///< (Edit Mode's 22 to 28)
const Real SCROLL_TRACK		= 2.2f;
const Real SCROLL_THUMB		= 3.4f;

// the writing, Inter: its size in units; the weights are at each use (600 semibold, 700 bold, 800 extra bold)
const Real TITLE_SIZE			= 14.0f;	///< Edit Mode's 31
const Real HEADING_SIZE		= 8.6f;		///< Edit Mode's 20, spaced capitals
const Real HEADING_SPACE	= 1.0f;		///< between its letters (Edit Mode's 2.4)
const Real LABEL_SIZE			= 10.2f;	///< Edit Mode's 23
const Real CHECK_SIZE			= 10.0f;	///< Edit Mode's 21.5
const Real FIELD_SIZE			= 10.0f;
const Real BUTTON_SIZE		= 10.0f;	///< Edit Mode's 22.5
const Real TAB_SIZE				= 9.4f;
const Real VALUE_SIZE			= 10.0f;
const Real NOTE_SIZE			= 8.8f;
const Real MESSAGE_SIZE		= 10.0f;
const Real SMALL_SIZE			= 7.6f;
const Real LIST_SIZE			= 9.4f;		///< never more than the row allows
const Real SMALLEST_SIZE	= 6.0f;		///< a caption is set no smaller to fit

/// pixels to a 600-line unit this frame: the one scale a match fits the 800x600 layouts at
Real theScale = 1.0f;

//-------------------------------------------------------------------------------------------------
// The windows we draw, each with what it needs from frame to frame
//-------------------------------------------------------------------------------------------------
struct CellString
{
	Int key;									///< row * 64 + column
	DisplayString *string;
};

struct Skin
{
	GameWindow *window;
	GameWinDrawFunc own;				///< its own drawing, for every moment the glass is off
	Int role;										///< MenuRole
	Int kind;										///< MenuTextKind, MenuButtonKind or MenuEntryKind
	GameWindow *panel;					///< the window whose glass draws this one's with it, NULL none
	UnsignedInt stamp;					///< ...that window's serial when it last did
	UnsignedInt serial;					///< (a window) one more at each of its draws
	Bool hasCover;							///< (a window) an open drop-down list lies over some of what is on it, this frame
	IRegion2D cover;						///< ...where
	GameWindow *coverOwner;			///< ...whose
	DisplayString *text[ 3 ];		///< its writing: [0] its words, [1] a title over a list, [2] measuring a caption
	std::vector< CellString > cells;	///< (a list) its rows' words
	GameFont *fitFont;					///< a caption's font, fitted to its room
	UnicodeString fitText;			///< ...for these words
	Int fitRoom;								///< ...this many pixels
	Real fitPixels;							///< ...from this size
	Int fitWeight;

	Skin( void ) : window( NULL ), own( NULL ), role( ROLE_NONE ), kind( 0 ), panel( NULL ), stamp( 0 ), serial( 0 ),
		hasCover( FALSE ), coverOwner( NULL ), fitFont( NULL ), fitRoom( 0 ), fitPixels( 0.0f ), fitWeight( 0 )
	{
		cover.lo.x = cover.lo.y = cover.hi.x = cover.hi.y = 0;
		text[ 0 ] = text[ 1 ] = text[ 2 ] = NULL;
	}
};

typedef std::map< GameWindow *, Skin > SkinMap;
SkinMap theSkins;

/// a letter of the spaced capitals, kept: a heading is drawn a letter at a time
struct Letter
{
	GameFont *font;
	WideChar c;
	DisplayString *string;
};
std::vector< Letter > theLetters;

/// the strings above were made by this manager: those of one since replaced are not ours to touch
DisplayStringManager *theStringOwner = NULL;

void glassDraw( GameWindow *window, WinInstanceData *instData );

//-------------------------------------------------------------------------------------------------
// Little helpers
//-------------------------------------------------------------------------------------------------
Int U( Real units )
{
	return REAL_TO_INT_FLOOR( units * theScale + 0.5f );
}

Real UR( Real units )
{
	return units * theScale;
}

void measureScale( void )
{
	theScale = 1.0f;
	if( TheDisplay == NULL )
		return;
	const Real across = (Real)TheDisplay->getWidth() / 800.0f;
	const Real down = (Real)TheDisplay->getHeight() / 600.0f;
	theScale = MIN( across, down );
	if( theScale < 0.1f )
		theScale = 1.0f;
}

IRegion2D makeRect( Int x, Int y, Int w, Int h )
{
	IRegion2D r;
	r.lo.x = x;
	r.lo.y = y;
	r.hi.x = x + ( w > 0 ? w : 0 );
	r.hi.y = y + ( h > 0 ? h : 0 );
	return r;
}

IRegion2D windowRect( GameWindow *w )
{
	IRegion2D r;
	ICoord2D size;
	w->winGetScreenPosition( &r.lo.x, &r.lo.y );
	w->winGetSize( &size.x, &size.y );
	r.hi.x = r.lo.x + size.x;
	r.hi.y = r.lo.y + size.y;
	return r;
}

Int midX( const IRegion2D &r )
{
	return ( r.lo.x + r.hi.x ) / 2;
}

Int midY( const IRegion2D &r )
{
	return ( r.lo.y + r.hi.y ) / 2;
}

Bool rectsMeet( const IRegion2D &a, const IRegion2D &b )
{
	return a.lo.x < b.hi.x && b.lo.x < a.hi.x && a.lo.y < b.hi.y && b.lo.y < a.hi.y;
}

Bool pointIn( const IRegion2D &r, Int x, Int y )
{
	return x >= r.lo.x && x < r.hi.x && y >= r.lo.y && y < r.hi.y;
}

Color withAlpha( Color c, Int alpha )
{
	const UnsignedInt a = (UnsignedInt)( alpha < 0 ? 0 : ( alpha > 255 ? 255 : alpha ) );
	return (Color)( ( (UnsignedInt)c & 0x00FFFFFFu ) | ( a << 24 ) );
}

Bool isEnabled( GameWindow *w )
{
	return BitTest( w->winGetStatus(), WIN_STATUS_ENABLED );
}

Bool isHilited( GameWindow *w )
{
	return BitTest( w->winGetInstanceData()->getState(), WIN_STATE_HILITED );
}

Bool isSelected( GameWindow *w )
{
	return BitTest( w->winGetInstanceData()->getState(), WIN_STATE_SELECTED );
}

/// 'w' is 'ancestor' or one of the windows in it
Bool isWithin( GameWindow *w, GameWindow *ancestor )
{
	if( ancestor == NULL )
		return FALSE;
	for( ; w != NULL; w = w->winGetParent() )
		if( w == ancestor )
			return TRUE;
	return FALSE;
}

/// the window under the mouse (a disabled one too), and where the mouse is
GameWindow *underMouse( ICoord2D *at )
{
	at->x = at->y = -100000;
	if( TheMouse == NULL || TheWindowManager == NULL )
		return NULL;
	const MouseIO *io = TheMouse->getMouseStatus();
	if( io == NULL )
		return NULL;
	*at = io->pos;
	return TheWindowManager->getWindowUnderCursor( at->x, at->y, TRUE );
}

/// the part of a window's name after its file's ("Tab Display" of "OptionsMenu.wnd:TabDisplay")
const char *ownName( GameWindow *w )
{
	const char *name = w->winGetInstanceData()->m_decoratedNameString.str();
	const char *colon = strchr( name, ':' );
	return colon != NULL ? colon + 1 : name;
}

Bool nameIs( GameWindow *w, const char *full )
{
	return w->winGetInstanceData()->m_decoratedNameString.compareNoCase( full ) == 0;
}

Bool endsWithNoCase( const char *text, const char *end )
{
	const size_t n = strlen( text ), m = strlen( end );
	return n >= m && strcasecmp( text + n - m, end ) == 0;
}

Bool startsWithNoCase( const char *text, const char *start )
{
	return strncasecmp( text, start, strlen( start ) ) == 0;
}

/// what we keep for a window, as it was kept
Skin *entryOf( GameWindow *w )
{
	if( w == NULL )
		return NULL;
	SkinMap::iterator it = theSkins.find( w );
	return it == theSkins.end() ? NULL : &it->second;
}

/// ...and only while it wears our drawing: a window made since in the place of one gone (the windows come from a
/// pool) is not taken for the one gone, nor is one whose drawing something else has set since
Skin *skinOf( GameWindow *w )
{
	Skin *s = entryOf( w );
	return s != NULL && w->winGetDrawFunc() == glassDraw ? s : NULL;
}

//-------------------------------------------------------------------------------------------------
// The inks of the glass
//-------------------------------------------------------------------------------------------------
struct Inks
{
	Int look;
	Color ink;					///< the writing
	Color sub;					///< the quieter writing
	Color accent;				///< the look's accent: a slider's filled part
	Color dark;					///< the writing on a blue pill
	Color dim;					///< a greyed control's writing
	Bool light;					///< the Light look's pale glass
};

Inks inksNow( void )
{
	Inks k;
	k.look = HudGlass_menuLook();
	if( k.look < 0 || k.look >= GLASS_LOOKS )
		k.look = GLASS_LOOK_ICE;
	k.ink = (Color)GlassLook_ink( k.look );
	k.sub = (Color)GlassLook_subInk( k.look );
	k.accent = (Color)GlassLook_accent( k.look );
	k.dark = GameMakeColor( 4, 18, 29, 255 );
	k.dim = withAlpha( k.ink, 115 );		// a greyed row: 45%, as Edit Mode's
	k.light = k.look == GLASS_LOOK_LIGHT;
	return k;
}

/// a list row's own colour on the glass: white the glass's ink, the quiet grey its quieter one, the layouts' green its
/// accent; a colour that says something (gold, red, the saves' tints) as it is.  On the Light look all of it is its ink
Color rowInk( Color own, const Inks &k )
{
	UnsignedByte r, g, b, a;
	GameGetColorComponents( own, &r, &g, &b, &a );
	if( k.light )
		return k.ink;
	if( r >= 235 && g >= 235 && b >= 235 )
		return k.ink;
	if( r == 0xa4 && g == 0xaa && b == 0xbe )		// UIStyle::MUTED
		return k.sub;
	if( r == 0xba && g == 0xff && b == 0x0c )		// UIStyle::ACTIVE, the layouts' green
		return k.accent;
	return withAlpha( own, 255 );
}

//-------------------------------------------------------------------------------------------------
// The writing
//-------------------------------------------------------------------------------------------------
void forgetStrings( Skin &s )
{
	s.text[ 0 ] = s.text[ 1 ] = s.text[ 2 ] = NULL;
	s.cells.clear();
	s.fitFont = NULL;
}

void freeOne( DisplayString *&string )
{
	if( string != NULL && TheDisplayStringManager != NULL && theStringOwner == TheDisplayStringManager )
		TheDisplayStringManager->freeDisplayString( string );
	string = NULL;
}

void freeStrings( Skin &s )
{
	for( Int i = 0; i < 3; ++i )
		freeOne( s.text[ i ] );
	for( size_t i = 0; i < s.cells.size(); ++i )
		freeOne( s.cells[ i ].string );
	s.cells.clear();
	s.fitFont = NULL;
}

/// at the top of every draw: the strings of a manager since replaced are forgotten, never freed
void checkStringOwner( void )
{
	if( theStringOwner == TheDisplayStringManager )
		return;
	for( SkinMap::iterator it = theSkins.begin(); it != theSkins.end(); ++it )
		forgetStrings( it->second );
	theLetters.clear();
	theStringOwner = TheDisplayStringManager;
}

/// a string kept in 'slot', holding 'text' in 'font': made once, set again only when the words or the font change (a
/// string set every frame is a sentence built every frame)
DisplayString *kept( DisplayString *&slot, const UnicodeString &text, GameFont *font )
{
	if( TheDisplayStringManager == NULL || font == NULL )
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

/// a list row's words in a cell, kept with the list
DisplayString *cellString( Skin &s, Int row, Int column, const UnicodeString &text, GameFont *font )
{
	const Int key = row * 64 + column;
	for( size_t i = 0; i < s.cells.size(); ++i )
		if( s.cells[ i ].key == key )
			return kept( s.cells[ i ].string, text, font );
	CellString cell;
	cell.key = key;
	cell.string = NULL;
	s.cells.push_back( cell );
	return kept( s.cells.back().string, text, font );
}

/// one letter of the spaced capitals
DisplayString *letterString( GameFont *font, WideChar c )
{
	for( size_t i = 0; i < theLetters.size(); ++i )
		if( theLetters[ i ].font == font && theLetters[ i ].c == c )
			return theLetters[ i ].string;
	if( theLetters.size() > 512 || TheDisplayStringManager == NULL || font == NULL )
		return NULL;
	Letter one;
	one.font = font;
	one.c = c;
	one.string = NULL;
	WideChar text[ 2 ] = { c, 0 };
	kept( one.string, UnicodeString( text ), font );
	if( one.string == NULL )
		return NULL;
	theLetters.push_back( one );
	return one.string;
}

GameFont *fontOf( Real units, Int weight )
{
	return GlassFont_get( UR( units ), weight );
}

void sizeOf( DisplayString *d, Int *w, Int *h )
{
	*w = *h = 0;
	if( d != NULL )
		d->getSize( w, h );
}

/// writing at x - its left edge (-1), its middle (0) or its right edge (+1) - its middle on cy, with the soft ring the
/// glass gives writing when it has less of its dark layer
void drawWords( DisplayString *d, Int x, Int cy, Color colour, Int align )
{
	if( d == NULL || d->getTextLength() == 0 )
		return;
	Int w = 0, h = 0;
	sizeOf( d, &w, &h );
	const Int left = align < 0 ? x : ( align == 0 ? x - w / 2 : x - w );
	GlassText_draw( d, left, cy - h / 2, (UnsignedInt)colour );
}

/// a caption's font: the largest from 'size' down that fits 'room' pixels, kept while the words and the room stay
GameFont *fittedFont( Skin &s, const UnicodeString &text, Int room, Real size, Int weight )
{
	const Real pixels = UR( size );
	if( s.fitFont != NULL && s.fitRoom == room && s.fitWeight == weight && s.fitPixels == pixels && s.fitText.compare( text ) == 0 )
		return s.fitFont;
	GameFont *font = fontOf( size, weight );
	for( Real at = size; at >= SMALLEST_SIZE; at -= 0.5f )
	{
		font = fontOf( at, weight );
		DisplayString *d = kept( s.text[ 2 ], text, font );
		if( d == NULL )
			break;
		Int w = 0, h = 0;
		sizeOf( d, &w, &h );
		if( w <= room )
			break;
	}
	s.fitFont = font;
	s.fitText = text;
	s.fitRoom = room;
	s.fitPixels = pixels;
	s.fitWeight = weight;
	return font;
}

WideChar upperCase( WideChar c )
{
	if( c >= u'a' && c <= u'z' )
		return (WideChar)( c - u'a' + u'A' );
	if( c < 0x80 )
		return c;
	return (WideChar)towupper( (wint_t)c );
}

/// capitals spaced apart, as Edit Mode's group headings: a letter at a time, from x, their middle on cy
void drawSpaced( const UnicodeString &text, GameFont *font, Int x, Int cy, Color colour, Int spacing, Int right )
{
	DisplayString *n = letterString( font, u'n' );
	Int nw = 0, nh = 0;
	sizeOf( n, &nw, &nh );
	const Int space = MAX( 1, nw * 55 / 100 );
	Int at = x;
	for( Int i = 0; i < text.getLength() && at < right; ++i )
	{
		const WideChar c = upperCase( text.getCharAt( i ) );
		if( c == u' ' )
		{
			at += space + spacing;
			continue;
		}
		DisplayString *d = letterString( font, c );
		if( d == NULL )
			continue;
		Int w = 0, h = 0;
		sizeOf( d, &w, &h );
		GlassText_draw( d, at, cy - h / 2, (UnsignedInt)colour );
		at += w + spacing;
	}
}

//-------------------------------------------------------------------------------------------------
// What is painted on the glass: Edit Mode's own small pictures (Frames\FrostedGlass\Images\edit, Glass_Edit<name>),
// or the same drawn in lines and rows where the style has not brought them
//-------------------------------------------------------------------------------------------------
Bool menuIcon( const char *name, Int cx, Int cy, Int w, Int h, Color tint )
{
	if( w <= 0 || h <= 0 )
		return FALSE;
	AsciiString full;
	full.format( "Edit%s", name );
	const Image *image = GlassIcon_get( full.str() );
	if( image == NULL )
		return FALSE;
	const Int x = cx - w / 2, y = cy - h / 2;
	if( GlassIcon_isGlyph( name ) )
		GlassIcon_draw( image, x, y, x + w, y + h, (UnsignedInt)tint );
	else
		TheDisplay->drawImage( image, x, y, x + w, y + h, tint );
	return TRUE;
}

/// a row of a filled shape with soft ends: [left, right) at row y
void softRow( Int y, Real left, Real right, Color c )
{
	if( right <= left )
		return;
	UnsignedByte r, g, b, a;
	GameGetColorComponents( c, &r, &g, &b, &a );
	const Int l = REAL_TO_INT_CEIL( left ), rr = REAL_TO_INT_FLOOR( right );
	if( rr > l )
		TheDisplay->drawFillRect( l, y, rr - l, 1, c );
	if( rr < l )
	{
		TheDisplay->drawFillRect( rr, y, 1, 1, GameMakeColor( r, g, b, (UnsignedByte)REAL_TO_INT( a * ( right - left ) ) ) );
		return;
	}
	const Real fl = (Real)l - left, fr = right - (Real)rr;
	if( fl > 0.02f )
		TheDisplay->drawFillRect( l - 1, y, 1, 1, GameMakeColor( r, g, b, (UnsignedByte)REAL_TO_INT( a * fl ) ) );
	if( fr > 0.02f )
		TheDisplay->drawFillRect( rr, y, 1, 1, GameMakeColor( r, g, b, (UnsignedByte)REAL_TO_INT( a * fr ) ) );
}

/// a box with rounded corners, filled, its edges smooth
void fillRound( const IRegion2D &rect, Real radius, Color c )
{
	const Int w = rect.hi.x - rect.lo.x, h = rect.hi.y - rect.lo.y;
	if( w <= 0 || h <= 0 )
		return;
	const Real r = MIN( radius, (Real)MIN( w, h ) * 0.5f );
	const Int band = MIN( REAL_TO_INT_CEIL( r ), ( h + 1 ) / 2 );
	if( h > 2 * band )
		TheDisplay->drawFillRect( rect.lo.x, rect.lo.y + band, w, h - 2 * band, c );
	for( Int y = 0; y < h; y++ )
	{
		if( y >= band && y < h - band )
			continue;
		const Real fromEdge = MIN( (Real)y + 0.5f, (Real)h - ( (Real)y + 0.5f ) );
		Real inset = 0.0f;
		if( fromEdge < r )
		{
			const Real dy = r - fromEdge;
			inset = r - (Real)sqrt( MAX( 0.0f, r * r - dy * dy ) );
		}
		softRow( rect.lo.y + y, (Real)rect.lo.x + inset, (Real)rect.hi.x - inset, c );
	}
}

/// a round spot: the style's own picture when it brought it, else drawn row by row
void fillDisc( Int cx, Int cy, Int radius, Color c )
{
	if( radius <= 0 )
		return;
	const Int d = REAL_TO_INT_FLOOR( 2.0f * radius * 64.0f / 62.0f + 0.5f );		// the picture's disc stands a pixel in from its 64
	if( menuIcon( "Disc", cx, cy, d, d, c ) )
		return;
	fillRound( makeRect( cx - radius, cy - radius, 2 * radius, 2 * radius ), (Real)radius, c );
}

/// Edit Mode's tick (a 24 box's path, stroked), in its box
void drawTick( const IRegion2D &box, Color c )
{
	const Int w = box.hi.x - box.lo.x;
	if( menuIcon( "Tick", midX( box ), midY( box ), w, w, c ) )
		return;
	const Real k = w / 24.0f;
	const Real width = MAX( 1.5f, 2.8f * k );
	const Int ax = box.lo.x + REAL_TO_INT( 6.0f * k ), ay = box.lo.y + REAL_TO_INT( 12.5f * k );
	const Int bx = box.lo.x + REAL_TO_INT( 10.2f * k ), by = box.lo.y + REAL_TO_INT( 16.5f * k );
	const Int ex = box.lo.x + REAL_TO_INT( 18.0f * k ), ey = box.lo.y + REAL_TO_INT( 7.8f * k );
	TheDisplay->drawLine( ax, ay, bx, by, width, c );
	TheDisplay->drawLine( bx, by, ex, ey, width, c );
}

/// a drop-down list's chevron, pointing down (up while its list is open), or a scroll arrow; size across
void drawChevron( Int cx, Int cy, Int size, Bool up, Color c )
{
	if( menuIcon( up ? "ChevronUp" : "ChevronDown", cx, cy, size, size, c ) )
		return;
	const Real k = size / 24.0f;
	const Real width = MAX( 1.5f, 2.4f * k );
	const Int dy = REAL_TO_INT( 2.5f * k ) * ( up ? -1 : 1 );
	TheDisplay->drawLine( cx - REAL_TO_INT( 5.0f * k ), cy - dy, cx, cy + dy, width, c );
	TheDisplay->drawLine( cx, cy + dy, cx + REAL_TO_INT( 5.0f * k ), cy - dy, width, c );
}

/// a slider's knob: white with its soft shadow, greyed with its slider
void drawKnob( Int cx, Int cy, Int radius, Bool enabled )
{
	const Color tint = enabled ? (Color)0xFFFFFFFF : GameMakeColor( 150, 156, 162, 255 );
	const Int size = REAL_TO_INT_FLOOR( radius * 40.0f / 13.0f + 0.5f );
	if( menuIcon( "Knob", cx, cy, size, size, tint ) )
		return;
	fillDisc( cx, cy + MAX( 1, radius / 6 ), radius + 1, GameMakeColor( 0, 0, 0, 90 ) );
	fillDisc( cx, cy, radius, tint );
}

//-------------------------------------------------------------------------------------------------
// The glass
//-------------------------------------------------------------------------------------------------
void glassBox( Int kind, Int look, const IRegion2D &r, Real radius, Bool gold = FALSE )
{
	if( r.hi.x <= r.lo.x || r.hi.y <= r.lo.y || TheDisplay == NULL )
		return;
	GlassPanel panel;
	GlassPanel_init( &panel, kind, look );
	panel.gold = gold;
	GlassPanel_addBox( &panel, (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y, radius );
	TheDisplay->drawGlass( panel );
}

/// the glass of many controls, drawn as Edit Mode draws its own: the wells, then the buttons, then the ones that are on,
/// each kind in panels of up to GLASS_SHAPE_LIMIT shapes, the ones with the gold line (the mouse over them) apart
class GlassBatch
{
public:
	explicit GlassBatch( Int look ) : m_look( look ) {}
	~GlassBatch( void ) { flush(); }

	void add( Int kind, const IRegion2D &r, Real radius, Bool gold = FALSE )
	{
		if( r.hi.x <= r.lo.x || r.hi.y <= r.lo.y )
			return;
		Shape shape;
		shape.r = r;
		shape.radius = radius;
		shape.gold = gold;
		if( kind == GLASS_WELL )
			m_wells.push_back( shape );
		else if( kind == GLASS_ON )
			m_ons.push_back( shape );
		else
			m_buttons.push_back( shape );
	}

	void flush( void )
	{
		drawKind( GLASS_WELL, m_wells );
		drawKind( GLASS_BUTTON, m_buttons );
		drawKind( GLASS_ON, m_ons );
	}

private:
	struct Shape
	{
		IRegion2D r;
		Real radius;
		Bool gold;
	};

	void drawKind( Int kind, std::vector< Shape > &shapes )
	{
		if( shapes.empty() || TheDisplay == NULL )
		{
			shapes.clear();
			return;
		}
		for( Int pass = 0; pass < 2; ++pass )
		{
			const Bool gold = pass == 1;
			GlassPanel panel;
			GlassPanel_init( &panel, kind, m_look );
			panel.gold = gold;
			for( size_t i = 0; i < shapes.size(); ++i )
			{
				if( shapes[ i ].gold != gold )
					continue;
				if( panel.shapes >= GLASS_SHAPE_LIMIT )
				{
					TheDisplay->drawGlass( panel );
					GlassPanel_init( &panel, kind, m_look );
					panel.gold = gold;
				}
				const Shape &s = shapes[ i ];
				GlassPanel_addBox( &panel, (Real)s.r.lo.x, (Real)s.r.lo.y, (Real)s.r.hi.x, (Real)s.r.hi.y, s.radius );
			}
			if( panel.shapes > 0 )
				TheDisplay->drawGlass( panel );
		}
		shapes.clear();
	}

	Int m_look;
	std::vector< Shape > m_wells, m_buttons, m_ons;
};

//-------------------------------------------------------------------------------------------------
// Where things are on a control
//-------------------------------------------------------------------------------------------------
/// a button's pill: as wide as its window, at most PILL_HEIGHT high, in its middle
IRegion2D pillRect( const IRegion2D &r )
{
	const Int h = MAX( 2, MIN( r.hi.y - r.lo.y - 2, U( PILL_HEIGHT ) ) );
	const Int in = MIN( U( 1.0f ), ( r.hi.x - r.lo.x ) / 12 );
	return makeRect( r.lo.x + in, midY( r ) - h / 2, r.hi.x - r.lo.x - 2 * in, h );
}

/// a well to pick or type in: as wide as its window, at most FIELD_HEIGHT high, in its middle
IRegion2D fieldRect( const IRegion2D &r )
{
	const Int h = MAX( 2, MIN( r.hi.y - r.lo.y, U( FIELD_HEIGHT ) ) );
	return makeRect( r.lo.x, midY( r ) - h / 2, r.hi.x - r.lo.x, h );
}

/// a tick box's square, at the left of its row
IRegion2D tickBoxRect( const IRegion2D &r )
{
	const Int side = MAX( 4, MIN( U( BOX_SIDE ), r.hi.y - r.lo.y - 4 ) );
	return makeRect( r.lo.x + U( 1.0f ), midY( r ) - side / 2, side, side );
}

/// a drop-down list's field: its window as it is closed (open, the window takes in the list under it)
IRegion2D comboFieldRect( GameWindow *combo )
{
	IRegion2D r = windowRect( combo );
	ComboBoxData *data = (ComboBoxData *)combo->winGetUserData();
	if( data != NULL && data->editBox != NULL )
	{
		ICoord2D size;
		data->editBox->winGetSize( &size.x, &size.y );
		if( size.y > 0 && size.y < r.hi.y - r.lo.y )
			r.hi.y = r.lo.y + size.y;
	}
	return r;
}

/// the page buttons' well: as high as they are, at most TAB_HEIGHT
Int tabWellHeight( Int tabHeight )
{
	return MAX( 2, MIN( tabHeight - 2, U( TAB_HEIGHT ) ) );
}

/// the mouse is over a drop-down list's field (not its open list)
Bool comboHovered( GameWindow *combo )
{
	ICoord2D at;
	GameWindow *under = underMouse( &at );
	if( under == NULL || !isWithin( under, combo ) )
		return FALSE;
	ComboBoxData *data = (ComboBoxData *)combo->winGetUserData();
	if( data != NULL && data->listBox != NULL && isWithin( under, data->listBox ) )
		return FALSE;
	return pointIn( comboFieldRect( combo ), at.x, at.y );
}

/// its glass was drawn this frame by the window it is on
Bool batched( const Skin &s )
{
	const Skin *p = skinOf( s.panel );
	return p != NULL && p->role == ROLE_PANEL && s.stamp != 0 && p->serial == s.stamp;
}

/// mostly under the open drop-down list lying over the window it is on (and not that list's own): left out, as Edit Mode
/// leaves out what its open lists cover
Bool covered( const Skin &s, const IRegion2D &r )
{
	const Skin *p = skinOf( s.panel );
	if( p == NULL || !p->hasCover || p->coverOwner == NULL || isWithin( s.window, p->coverOwner ) )
		return FALSE;
	const Int x0 = MAX( r.lo.x, p->cover.lo.x ), x1 = MIN( r.hi.x, p->cover.hi.x );
	const Int y0 = MAX( r.lo.y, p->cover.lo.y ), y1 = MIN( r.hi.y, p->cover.hi.y );
	if( x1 <= x0 || y1 <= y0 )
		return FALSE;
	const Real area = (Real)( r.hi.x - r.lo.x ) * (Real)( r.hi.y - r.lo.y );
	return area <= 0.0f || (Real)( x1 - x0 ) * (Real)( y1 - y0 ) >= 0.5f * area;
}

/// the glass a control stands on, added to a batch: the window it is on draws it, or the control itself
void addControlGlass( Skin &s, GlassBatch &b )
{
	GameWindow *w = s.window;
	const Bool enabled = isEnabled( w );
	const Bool hover = enabled && isHilited( w );
	const IRegion2D r = windowRect( w );
	switch( s.role )
	{
		case ROLE_BUTTON:
		{
			if( s.kind == BUTTON_TAB )
			{
				// on its own, with no window to lay the page buttons' well: a pill each, the open page's blue
				const Int h = tabWellHeight( r.hi.y - r.lo.y );
				const IRegion2D pill = makeRect( r.lo.x + 1, midY( r ) - h / 2, r.hi.x - r.lo.x - 2, h );
				b.add( enabled ? GLASS_BUTTON : GLASS_ON, pill, h * 0.5f, hover );
				break;
			}
			const IRegion2D pill = pillRect( r );
			const Real radius = ( pill.hi.y - pill.lo.y ) * 0.5f;
			b.add( s.kind == BUTTON_PRIMARY && enabled ? GLASS_ON : GLASS_BUTTON, pill, radius, hover );
			break;
		}
		case ROLE_CHECK:
		case ROLE_RADIO:
		{
			const IRegion2D box = tickBoxRect( r );
			const Real radius = s.role == ROLE_RADIO ? ( box.hi.x - box.lo.x ) * 0.5f : UR( BOX_CORNER );
			if( !enabled )
				b.add( GLASS_WELL, box, radius );		// greyed: sunk into the glass, its tick (if ticked) quieter
			else if( isSelected( w ) )
				b.add( GLASS_ON, box, radius, hover );
			else
				b.add( GLASS_BUTTON, box, radius, hover );
			break;
		}
		case ROLE_COMBO:
			b.add( GLASS_WELL, fieldRect( comboFieldRect( w ) ), UR( FIELD_CORNER ), enabled && comboHovered( w ) );
			break;
		case ROLE_ENTRY:
			if( s.kind == ENTRY_WELL )
				b.add( GLASS_WELL, fieldRect( r ), UR( FIELD_CORNER ) );
			break;
		case ROLE_LIST:
			b.add( GLASS_WELL, r, UR( LIST_CORNER ) );
			break;
		default:
			break;
	}
}

Bool hasControlGlass( Int role )
{
	return role == ROLE_BUTTON || role == ROLE_CHECK || role == ROLE_RADIO || role == ROLE_COMBO || role == ROLE_ENTRY
		|| role == ROLE_LIST;
}

/// the control's glass, drawn now unless the window it is on drew it already this frame
void ownGlass( Skin &s, const Inks &k )
{
	if( batched( s ) )
		return;
	GlassBatch b( k.look );
	addControlGlass( s, b );
}

//-------------------------------------------------------------------------------------------------
// A window: a pane of glass, and the glass of everything on it
//-------------------------------------------------------------------------------------------------
/// an open drop-down list among its windows: what it lies over is left out this frame
void findCover( Skin &panel, GameWindow *container )
{
	for( GameWindow *child = container->winGetChild(); child != NULL; child = child->winGetNext() )
	{
		if( child->winIsHidden() )
			continue;
		const Skin *c = skinOf( child );
		if( c != NULL && c->role == ROLE_PANEL )
			continue;
		if( c != NULL && c->role == ROLE_COMBO )
		{
			ComboBoxData *data = (ComboBoxData *)child->winGetUserData();
			if( data != NULL && data->listBox != NULL && !data->listBox->winIsHidden() )
			{
				panel.hasCover = TRUE;
				panel.cover = windowRect( data->listBox );
				panel.coverOwner = child;
			}
			continue;
		}
		findCover( panel, child );
	}
}

/// the glass of the controls on a window, into its batch; its page buttons gathered for their well
void collectGlass( Skin &panel, GameWindow *container, GlassBatch &b, std::vector< Skin * > &tabs )
{
	for( GameWindow *child = container->winGetChild(); child != NULL; child = child->winGetNext() )
	{
		if( child->winIsHidden() )
			continue;
		Skin *c = skinOf( child );
		if( c == NULL || c->role == ROLE_NONE || c->role == ROLE_TEXT )
		{
			// a frame, a page, a window keeping its own drawing: what is in it may stand on this glass
			collectGlass( panel, child, b, tabs );
			continue;
		}
		if( c->role == ROLE_PANEL || !hasControlGlass( c->role ) )
			continue;		// a window over this one draws its own glass, when it is drawn; a slider, a list hanging open
		if( c->panel != panel.window || covered( *c, windowRect( child ) ) )
			continue;
		if( c->role == ROLE_BUTTON && c->kind == BUTTON_TAB )
		{
			tabs.push_back( c );
			c->stamp = panel.serial;
			continue;
		}
		addControlGlass( *c, b );
		c->stamp = panel.serial;
	}
}

/// Options' page buttons: one well along them, the open page's pill blue in it, the one under the mouse with the gold
/// line, as the Glass window's Edge bending
void addPageButtons( std::vector< Skin * > &tabs, GlassBatch &b )
{
	if( tabs.empty() )
		return;
	IRegion2D all = windowRect( tabs[ 0 ]->window );
	Int least = all.hi.y - all.lo.y;
	for( size_t i = 1; i < tabs.size(); ++i )
	{
		const IRegion2D r = windowRect( tabs[ i ]->window );
		all.lo.x = MIN( all.lo.x, r.lo.x );
		all.lo.y = MIN( all.lo.y, r.lo.y );
		all.hi.x = MAX( all.hi.x, r.hi.x );
		all.hi.y = MAX( all.hi.y, r.hi.y );
		least = MIN( least, r.hi.y - r.lo.y );
	}
	const Int h = tabWellHeight( least );
	const IRegion2D well = makeRect( all.lo.x, midY( all ) - h / 2, all.hi.x - all.lo.x, h );
	b.add( GLASS_WELL, well, h * 0.5f );
	const Int in = MAX( 1, U( TAB_INSET ) );
	const Int ph = MAX( 2, h - 2 * in );
	for( size_t i = 0; i < tabs.size(); ++i )
	{
		GameWindow *w = tabs[ i ]->window;
		const IRegion2D r = windowRect( w );
		const Int x0 = MAX( r.lo.x, well.lo.x + in ), x1 = MIN( r.hi.x, well.hi.x - in );
		const IRegion2D pill = makeRect( x0, well.lo.y + in, x1 - x0, ph );
		if( !isEnabled( w ) )
			b.add( GLASS_ON, pill, ph * 0.5f );					// the open page's button is the disabled one
		else if( isHilited( w ) )
			b.add( GLASS_BUTTON, pill, ph * 0.5f, TRUE );
	}
}

void drawPanel( Skin &s, const Inks &k )
{
	GameWindow *w = s.window;
	if( ++s.serial == 0 )
		s.serial = 1;
	s.hasCover = FALSE;
	s.coverOwner = NULL;
	findCover( s, w );
	const IRegion2D r = windowRect( w );
	const Real corner = MIN( UR( PANEL_CORNER ), (Real)MIN( r.hi.x - r.lo.x, r.hi.y - r.lo.y ) * 0.25f );
	glassBox( GLASS_MENU, k.look, r, corner );
	GlassBatch b( k.look );
	std::vector< Skin * > tabs;
	collectGlass( s, w, b, tabs );
	addPageButtons( tabs, b );
	b.flush();
}

//-------------------------------------------------------------------------------------------------
// The controls
//-------------------------------------------------------------------------------------------------
void drawButton( Skin &s, WinInstanceData *inst, const Inks &k )
{
	GameWindow *w = s.window;
	const IRegion2D r = windowRect( w );
	if( covered( s, r ) )
		return;
	ownGlass( s, k );
	const UnicodeString caption = inst->getText();
	if( caption.isEmpty() )
		return;
	const Bool enabled = isEnabled( w );
	Color ink;
	Int weight = 700;
	Real size = BUTTON_SIZE;
	IRegion2D room = pillRect( r );
	if( s.kind == BUTTON_TAB )
	{
		ink = enabled ? k.ink : k.dark;		// the open page's: dark on its blue pill
		size = TAB_SIZE;
		room = makeRect( r.lo.x, r.lo.y, r.hi.x - r.lo.x, r.hi.y - r.lo.y );
	}
	else if( s.kind == BUTTON_PRIMARY && enabled )
	{
		ink = k.dark;
		weight = 800;
	}
	else
		ink = enabled ? k.ink : k.dim;
	GameFont *font = fittedFont( s, caption, room.hi.x - room.lo.x - U( 4.0f ), size, weight );
	drawWords( kept( s.text[ 0 ], caption, font ), midX( room ), midY( r ), ink, 0 );
}

void drawCheck( Skin &s, WinInstanceData *inst, const Inks &k )
{
	GameWindow *w = s.window;
	const IRegion2D r = windowRect( w );
	if( covered( s, r ) )
		return;
	ownGlass( s, k );
	const Bool enabled = isEnabled( w );
	const IRegion2D box = tickBoxRect( r );
	if( isSelected( w ) )
	{
		if( s.role == ROLE_RADIO )
			fillDisc( midX( box ), midY( box ), MAX( 2, ( box.hi.x - box.lo.x ) * 22 / 100 ), enabled ? k.dark : k.dim );
		else
			drawTick( box, enabled ? k.dark : k.dim );
	}
	const UnicodeString caption = inst->getText();
	if( caption.isEmpty() )
		return;
	drawWords( kept( s.text[ 0 ], caption, fontOf( CHECK_SIZE, 600 ) ), box.hi.x + U( BOX_GAP ), midY( r ), enabled ? k.ink : k.dim, -1 );
}

/// a slider: its thin track, the part up to the knob in the look's accent, the round knob where its thumb is
void drawSlider( Skin &s, const Inks &k )
{
	GameWindow *w = s.window;
	const IRegion2D r = windowRect( w );
	if( covered( s, r ) )
		return;
	SliderData *data = (SliderData *)w->winGetUserData();
	if( data == NULL )
		return;
	const Bool enabled = isEnabled( w );
	Real t = data->maxVal > data->minVal ? (Real)( data->position - data->minVal ) / (Real)( data->maxVal - data->minVal ) : 0.0f;
	t = t < 0.0f ? 0.0f : ( t > 1.0f ? 1.0f : t );
	// the knob's middle is the thumb's: the slider moves its thumb along its width less the thumb's
	const Int half = HORIZONTAL_SLIDER_THUMB_WIDTH / 2;
	const Int x0 = r.lo.x + half, x1 = MAX( x0 + 1, r.hi.x - half );
	const Int cy = midY( r );
	const Int th = MAX( 2, U( TRACK ) );
	const IRegion2D bar = makeRect( x0, cy - th / 2, x1 - x0, th );
	const Int kx = x0 + REAL_TO_INT_FLOOR( ( x1 - x0 ) * t + 0.5f );
	TheDisplay->beginBatch2D();
	fillRound( bar, th * 0.5f, GameMakeColor( 255, 255, 255, enabled ? 56 : 30 ) );
	if( kx > x0 )
		fillRound( makeRect( x0, bar.lo.y, kx - x0, th ), th * 0.5f, enabled ? k.accent : withAlpha( k.sub, 110 ) );
	TheDisplay->endBatch2D();
	drawKnob( kx, cy, MAX( 3, MIN( U( KNOB ), ( r.hi.y - r.lo.y ) / 2 ) ), enabled );
}

/// a drop-down list's field: a well, its choice, its chevron (up while its list is open)
void drawCombo( Skin &s, const Inks &k )
{
	GameWindow *w = s.window;
	ComboBoxData *data = (ComboBoxData *)w->winGetUserData();
	// its field is a box to type in that the glass leaves undrawn: what that box's own drawing does each frame besides
	// drawing - the note that a character came in goes back - done here
	EntryData *entry = data != NULL && data->editBox != NULL ? (EntryData *)data->editBox->winGetUserData() : NULL;
	if( entry != NULL && !data->isEditable )
		entry->receivedUnichar = FALSE;
	const IRegion2D field = comboFieldRect( w );
	if( covered( s, field ) )
		return;
	ownGlass( s, k );
	const Bool enabled = isEnabled( w );
	const Bool open = data != NULL && data->listBox != NULL && !data->listBox->winIsHidden();
	const IRegion2D well = fieldRect( field );
	const Int cy = midY( well );
	const Int chevron = MAX( 4, MIN( U( CHEVRON ), well.hi.y - well.lo.y ) );
	const Int chevronX = well.hi.x - U( 4.0f ) - chevron / 2;
	drawChevron( chevronX, cy, chevron, open, enabled ? k.sub : k.dim );
	if( data != NULL && data->isEditable )
		return;		// one to type in: its field writes its own words (ENTRY_BARE)
	const UnicodeString choice = GadgetComboBoxGetText( w );
	if( choice.isEmpty() )
		return;
	DisplayString *d = kept( s.text[ 0 ], choice, fontOf( FIELD_SIZE, 600 ) );
	if( d == NULL )
		return;
	IRegion2D clip = makeRect( well.lo.x + U( 1.0f ), well.lo.y, chevronX - chevron / 2 - U( 1.0f ) - ( well.lo.x + U( 1.0f ) ), well.hi.y - well.lo.y );
	d->setClipRegion( &clip );
	drawWords( d, well.lo.x + U( FIELD_INSET ), cy, enabled ? k.ink : k.dim, -1 );
}

Bool rowPicked( const ListboxData *list, Int row )
{
	if( !list->multiSelect )
		return row == list->selectPos;
	if( list->selections == NULL )
		return FALSE;
	for( Int j = 0; j < list->listLength && list->selections[ j ] >= 0; ++j )
		if( list->selections[ j ] == row )
			return TRUE;
	return FALSE;
}

/// a list's rows, where the list's own drawing puts them (its clicks find them there): the picked one on a blue pill
/// with dark words (a drop-down list's with its tick), the one under the mouse with the gold line; in a list an open
/// drop-down list lies over, the rows under it left out
void drawRows( Skin &s, const Inks &k, Bool dropDown )
{
	GameWindow *w = s.window;
	ListboxData *list = (ListboxData *)w->winGetUserData();
	if( list == NULL || list->listData == NULL || list->columnWidth == NULL )
		return;
	WinInstanceData *inst = w->winGetInstanceData();
	Int x = 0, y = 0;
	ICoord2D size;
	w->winGetScreenPosition( &x, &y );
	w->winGetSize( &size.x, &size.y );
	Int width = size.x, height = size.y;
	const Bool enabled = isEnabled( w );
	if( inst->getTextLength() )
	{
		// a title over the rows
		const Int fontHeight = TheWindowManager->winFontHeight( inst->getFont() );
		drawWords( kept( s.text[ 1 ], inst->getText(), fontOf( LABEL_SIZE, 600 ) ), x + 1, y + fontHeight / 2, enabled ? k.ink : k.dim, -1 );
		y += fontHeight + 1;
		height -= fontHeight + 1;
	}
	if( list->slider != NULL && !list->slider->winIsHidden() )
	{
		ICoord2D slider;
		list->slider->winGetSize( &slider.x, &slider.y );
		width -= slider.x + 3;
	}
	const Int top = y + 4, area = height - 4;
	IRegion2D clip;
	clip.lo.x = x + 1;
	clip.lo.y = top - 3;
	clip.hi.x = x + width - 1;
	clip.hi.y = top + area - 1;

	// the rows in sight, as W3DListBox's drawListBoxText walks them
	struct Row
	{
		Int index, top, height;
		Bool picked;
	};
	std::vector< Row > rows;
	Int drawY = top - list->displayPos;
	for( Int i = 0; i < list->endPos; ++i )
	{
		if( i > 0 && list->listData[ i - 1 ].listHeight > list->displayPos + list->displayHeight )
			break;
		const Int line = list->listData[ i ].height + 1;
		if( list->listData[ i ].listHeight < list->displayPos )
		{
			drawY += line;
			continue;
		}
		Row row;
		row.index = i;
		row.top = drawY;
		row.height = line;
		row.picked = rowPicked( list, i );
		rows.push_back( row );
		drawY += line;
	}
	if( rows.empty() )
		return;

	// the row under the mouse
	Int hoverRow = -1;
	if( enabled )
	{
		ICoord2D at;
		if( underMouse( &at ) == w && at.x >= x && at.x < x + width )
			for( size_t i = 0; i < rows.size(); ++i )
				if( at.y >= rows[ i ].top && at.y < rows[ i ].top + rows[ i ].height && at.y >= clip.lo.y && at.y < clip.hi.y )
					hoverRow = rows[ i ].index;
	}
	// the rows left out: under an open drop-down list, or under a window drawn after the list over it (one of Save /
	// Load's questions)
	std::vector< IRegion2D > covers;
	const Skin *panel = skinOf( s.panel );
	if( !dropDown && panel != NULL && panel->hasCover && panel->coverOwner != NULL && !isWithin( w, panel->coverOwner ) )
		covers.push_back( panel->cover );
	if( !dropDown )
	{
		// a window's children are drawn from the last to the first: those before the list are drawn after it
		for( GameWindow *other = w->winGetPrev(); other != NULL; other = other->winGetPrev() )
		{
			const Skin *o = skinOf( other );
			if( o != NULL && o->role == ROLE_PANEL && !other->winIsHidden() )
				covers.push_back( windowRect( other ) );
		}
	}
	std::vector< Bool > hidden( rows.size(), FALSE );
	for( size_t i = 0; i < rows.size(); ++i )
	{
		const IRegion2D line = makeRect( x, rows[ i ].top, width, rows[ i ].height );
		for( size_t c = 0; c < covers.size() && !hidden[ i ]; ++c )
			if( rectsMeet( line, covers[ c ] ) )
				hidden[ i ] = TRUE;
	}

	// the picked row's blue pill and the gold line under the mouse, cut to the list
	TheDisplay->setClipRegion( &clip );
	{
		GlassBatch b( k.look );
		const Int in = MIN( U( 1.2f ), width / 20 );
		for( size_t i = 0; i < rows.size(); ++i )
		{
			if( hidden[ i ] )
				continue;
			const Row &row = rows[ i ];
			const IRegion2D pill = makeRect( x + in, row.top, width - 2 * in, row.height );
			const Real radius = MIN( row.height * 0.5f, UR( LIST_CORNER ) );
			if( row.picked )
				b.add( GLASS_ON, pill, radius, row.index == hoverRow );
			else if( row.index == hoverRow )
				b.add( GLASS_BUTTON, pill, radius, TRUE );
		}
	}
	TheDisplay->enableClipping( FALSE );

	// the words and pictures in each row's cells
	const Bool oneLine = BitTest( w->winGetStatus(), WIN_STATUS_ONE_LINE );
	for( size_t i = 0; i < rows.size(); ++i )
	{
		if( hidden[ i ] )
			continue;
		const Row &row = rows[ i ];
		ListEntryCell *cells = list->listData[ row.index ].cell;
		if( cells == NULL )
			continue;
		const Int rowHeight = list->listData[ row.index ].height;
		GameFont *font = fontOf( MIN( LIST_SIZE, ( rowHeight * 0.62f ) / theScale ), 600 );
		Int columnX = x;
		for( Int j = 0; j < list->columns; ++j )
		{
			IRegion2D column;
			column.lo.x = columnX;
			column.lo.y = MAX( row.top, clip.lo.y );
			if( list->columns == 1 && list->slider != NULL && list->slider->winIsHidden() )
				column.hi.x = columnX + width - 3;
			else
				column.hi.x = columnX + list->columnWidth[ j ];
			column.hi.y = MIN( row.top + rowHeight, clip.hi.y );
			if( dropDown && row.picked && j == list->columns - 1 )
				column.hi.x -= U( 12.0f );		// room for the tick
			if( cells[ j ].cellType == LISTBOX_TEXT && cells[ j ].data != NULL )
			{
				DisplayString *own = (DisplayString *)cells[ j ].data;
				// what the list's own drawing sets on its strings, set the same: something may measure them
				if( oneLine )
					own->setWordWrap( 0 );
				if( own->getFont() != w->winGetFont() )
					own->setFont( w->winGetFont() );
				DisplayString *d = cellString( s, row.index, j, own->peekText(), font );
				if( d != NULL && column.hi.x > column.lo.x && column.hi.y > column.lo.y )
				{
					d->setClipRegion( &column );
					Color ink = row.picked ? k.dark : rowInk( (Color)cells[ j ].color, k );
					if( !enabled )
						ink = withAlpha( ink, 150 );
					const Int inset = j == 0 ? MAX( (Int)TEXT_X_OFFSET, U( 3.5f ) ) : (Int)TEXT_X_OFFSET;
					drawWords( d, columnX + inset, row.top + row.height / 2, ink, -1 );
				}
			}
			else if( cells[ j ].cellType == LISTBOX_IMAGE && cells[ j ].data != NULL )
			{
				// a picture, as the list's own drawing puts it
				Int iw = cells[ j ].width > 0 ? cells[ j ].width : list->columnWidth[ j ];
				const Int ih = cells[ j ].height > 0 ? cells[ j ].height : rowHeight;
				if( j == 0 )
					iw--;
				Int ox = iw < list->columnWidth[ j ] ? columnX + ( list->columnWidth[ j ] - iw ) / 2 : columnX;
				Int oy = ih < rowHeight ? row.top + ( rowHeight - ih ) / 2 : row.top;
				oy++;
				if( ox < x + 1 )
					ox = x + 1;
				TheDisplay->setClipRegion( &column );
				TheWindowManager->winDrawImage( (const Image *)cells[ j ].data, ox, oy, ox + iw, oy + ih, cells[ j ].color );
				TheDisplay->enableClipping( FALSE );
			}
			columnX += list->columnWidth[ j ];
		}
		if( dropDown && row.picked )
		{
			const Int side = MAX( 4, MIN( U( 10.0f ), row.height - 2 ) );
			drawTick( makeRect( x + width - U( 3.0f ) - side, row.top + ( row.height - side ) / 2, side, side ), k.dark );
		}
	}
}

/// a list: a well, its rows
void drawList( Skin &s, const Inks &k )
{
	if( covered( s, windowRect( s.window ) ) )
		return;
	ownGlass( s, k );
	drawRows( s, k, FALSE );
}

/// a drop-down list's open list: the heavier glass of a window hanging from its field, its rows
void drawDropList( Skin &s, const Inks &k )
{
	const IRegion2D r = windowRect( s.window );
	glassBox( GLASS_MENU, k.look, r, UR( LIST_CORNER ) );
	drawRows( s, k, TRUE );
}

/// a list's scroll bar: a faint thin track
void drawScrollbar( Skin &s, const Inks &k )
{
	const IRegion2D r = windowRect( s.window );
	if( covered( s, r ) )
		return;
	const Int half = MAX( 1, U( SCROLL_TRACK ) / 2 );
	const Int in = MIN( U( 1.0f ), ( r.hi.y - r.lo.y ) / 4 );
	fillRound( makeRect( midX( r ) - half, r.lo.y + in, 2 * half, r.hi.y - r.lo.y - 2 * in ), (Real)half, withAlpha( k.ink, 40 ) );
}

/// ...its thumb: a brighter pill on the track
void drawScrollThumb( Skin &s, const Inks &k )
{
	GameWindow *w = s.window;
	const IRegion2D r = windowRect( w );
	if( covered( s, r ) )
		return;
	const Int half = MAX( 1, U( SCROLL_THUMB ) / 2 );
	const Int alpha = !isEnabled( w ) ? 60 : ( isHilited( w ) ? 230 : 150 );
	fillRound( makeRect( midX( r ) - half, r.lo.y + 1, 2 * half, r.hi.y - r.lo.y - 2 ), (Real)half, withAlpha( k.ink, alpha ) );
}

/// ...its arrows: a chevron, brighter under the mouse
void drawScrollArrow( Skin &s, const Inks &k, Bool up )
{
	GameWindow *w = s.window;
	const IRegion2D r = windowRect( w );
	if( covered( s, r ) )
		return;
	const Int size = MAX( 4, MIN( MIN( r.hi.x - r.lo.x, r.hi.y - r.lo.y ), U( CHEVRON ) ) );
	const Color ink = !isEnabled( w ) ? k.dim : ( isHilited( w ) ? k.ink : k.sub );
	drawChevron( midX( r ), midY( r ), size, up, ink );
}

/// a box to type in: a well, the words (scrolled as the box's own drawing scrolls them), the caret while it has the keys
void drawEntry( Skin &s, const Inks &k )
{
	GameWindow *w = s.window;
	EntryData *e = (EntryData *)w->winGetUserData();
	if( e == NULL )
		return;
	// as the box's own drawing does each frame: the note that a character came in goes back
	e->receivedUnichar = FALSE;
	const IRegion2D r = windowRect( w );
	if( covered( s, r ) )
		return;
	if( s.kind == ENTRY_WELL )
		ownGlass( s, k );
	const Bool enabled = isEnabled( w );
	const IRegion2D well = s.kind == ENTRY_WELL ? fieldRect( r ) : r;

	// what is typed: stars for a secret, and what the IME is composing after it, as the box's own drawing shows them
	UnicodeString shown;
	if( e->secretText && e->sText != NULL )
		shown = e->sText->peekText();
	else if( e->text != NULL )
		shown = e->text->peekText();
	if( e->constructText != NULL )
		e->constructText->setText( UnicodeString::TheEmptyString );
	if( TheIMEManager != NULL && TheIMEManager->isAttachedTo( w ) && TheIMEManager->isComposing() )
	{
		UnicodeString composition;
		TheIMEManager->getCompositionString( composition );
		if( e->secretText && e->sText != NULL && e->text != NULL )
		{
			e->sText->setText( UnicodeString::TheEmptyString );
			const Int stars = composition.getLength() + e->text->getTextLength();
			for( Int i = 0; i < stars; ++i )
				e->sText->appendChar( u'*' );
			shown = e->sText->peekText();
		}
		else
		{
			if( e->constructText != NULL )
				e->constructText->setText( composition );
			shown.concat( composition );
		}
	}

	DisplayString *d = kept( s.text[ 0 ], shown, fontOf( FIELD_SIZE, 600 ) );
	const Int inset = U( FIELD_INSET );
	const Int x0 = well.lo.x + inset, room = MAX( 2, well.hi.x - well.lo.x - 2 * inset );
	Int textW = 0, textH = 0;
	if( d != NULL && shown.getLength() > 0 )
		sizeOf( d, &textW, &textH );
	Int drawX = x0;
	if( !e->drawTextFromStart && textW >= room )
	{
		// the end of a long text in sight, half a box at a time, as the box's own drawing scrolls it
		const Int half = MAX( 1, room / 2 );
		drawX = x0 - ( textW / half - 1 ) * half;
	}
	const Int caretX = drawX + textW;
	if( d != NULL && shown.getLength() > 0 )
	{
		IRegion2D clip = makeRect( well.lo.x + 1, well.lo.y, well.hi.x - well.lo.x - 2, well.hi.y - well.lo.y );
		d->setClipRegion( &clip );
		drawWords( d, drawX, midY( well ), enabled ? k.ink : k.dim, -1 );
	}
	// the caret, blinking while the box has the keys (or the drop-down list it is the field of has them)
	GameWindow *parent = w->winGetParent();
	if( parent != NULL && !BitTest( parent->winGetStyle(), GWS_COMBO_BOX ) )
		parent = NULL;
	static UnsignedInt blink = 0;
	GameWindow *focus = TheWindowManager->winGetFocus();
	if( ( w == focus || ( parent != NULL && parent == focus ) ) && ( ( blink++ >> 3 ) & 0x1 ) )
	{
		const Int caretW = MAX( 2, U( 0.8f ) );
		const Int in = MIN( U( 4.0f ), ( well.hi.y - well.lo.y ) / 4 );
		TheDisplay->drawFillRect( caretX, well.lo.y + in, caretW, well.hi.y - well.lo.y - 2 * in, k.ink );
	}
	// where the IME's candidates open, as the box's own drawing sets it
	w->winSetCursorPosition( caretX + 2 - r.lo.x, 0 );
}

/// writing: the title across its window's middle, a group's heading in spaced capitals, the rest as the window's own
/// drawing places it (its margins, its centring), in Inter
void drawText( Skin &s, const Inks &k )
{
	GameWindow *w = s.window;
	TextData *t = (TextData *)w->winGetUserData();
	if( t == NULL || t->text == NULL )
		return;
	const IRegion2D r = windowRect( w );
	const UnsignedInt status = w->winGetStatus();
	const Bool enabled = BitTest( status, WIN_STATUS_ENABLED );
	const Int wrap = BitTest( status, WIN_STATUS_ONE_LINE ) ? 0 : ( r.hi.x - r.lo.x ) - 10;
	const Bool wrapCentred = BitTest( status, WIN_STATUS_WRAP_CENTERED );
	const Bool hotkey = BitTest( status, WIN_STATUS_HOTKEY_TEXT );
	// what the window's own drawing sets on its string, set the same: something may measure it
	t->text->setWordWrap( wrap );
	t->text->setWordWrapCentered( wrapCentred );
	t->text->setUseHotkey( hotkey );
	if( covered( s, r ) )
		return;
	if( ( enabled ? w->winGetEnabledTextColor() : w->winGetDisabledTextColor() ) == WIN_COLOR_UNDEFINED )
		return;		// as the window's own drawing: no colour, no words
	const UnicodeString &words = t->text->peekText();
	if( words.isEmpty() )
		return;

	if( s.kind == TEXT_HEADING )
	{
		drawSpaced( words, fontOf( HEADING_SIZE, 800 ), r.lo.x + 1, midY( r ), enabled ? k.sub : k.dim, MAX( 1, U( HEADING_SPACE ) ), r.hi.x );
		return;
	}
	Real size = LABEL_SIZE;
	Int weight = 600;
	Color ink = k.ink;
	switch( s.kind )
	{
		case TEXT_TITLE:		size = TITLE_SIZE;		weight = 800;										break;
		case TEXT_NOTE:			size = NOTE_SIZE;			weight = 500;		ink = k.sub;		break;
		case TEXT_VALUE:		size = VALUE_SIZE;		weight = 700;										break;
		case TEXT_SMALL:		size = SMALL_SIZE;		weight = 500;		ink = k.sub;		break;
		case TEXT_MESSAGE:	size = MESSAGE_SIZE;	weight = 600;										break;
		default:																														break;
	}
	if( !enabled )
		ink = k.dim;
	DisplayString *d = kept( s.text[ 0 ], words, fontOf( size, weight ) );
	if( d == NULL )
		return;
	d->setWordWrap( s.kind == TEXT_TITLE ? 0 : wrap );
	d->setWordWrapCentered( wrapCentred );
	d->setUseHotkey( hotkey );
	Int w0 = 0, h0 = 0;
	sizeOf( d, &w0, &h0 );

	if( s.kind == TEXT_TITLE )
	{
		// across the middle of the window it heads
		const GameWindow *panel = s.panel;
		const IRegion2D across = panel != NULL && w->winGetParent() == panel ? windowRect( s.panel ) : r;
		drawWords( d, midX( across ), midY( r ), ink, 0 );
		return;
	}
	IRegion2D clip = r;
	d->setClipRegion( &clip );
	const Int x = t->centered ? midX( r ) - w0 / 2 : r.lo.x + t->leftMargin;
	// a line in a box of a line or so stands in its middle (the glass's lettering is smaller than the layout's)
	const Int lineH = TheWindowManager->winFontHeight( d->getFont() );
	Int y;
	if( t->centeredVertically || ( r.hi.y - r.lo.y ) < 2 * MAX( 1, lineH ) )
		y = midY( r ) - h0 / 2;
	else
		y = r.lo.y + t->topMargin;
	GlassText_draw( d, x, y, (UnsignedInt)ink );
}

//-------------------------------------------------------------------------------------------------
// The draw function every dressed window wears
//-------------------------------------------------------------------------------------------------
void glassDraw( GameWindow *window, WinInstanceData *instData )
{
	Skin *s = entryOf( window );
	if( s == NULL )
		return;
	if( !GlassMenus_isOn() || TheDisplay == NULL || TheWindowManager == NULL )
	{
		// the glass is off: the window as it always was
		if( s->own != NULL )
			s->own( window, instData );
		return;
	}
	checkStringOwner();
	measureScale();
	const Inks k = inksNow();
	switch( s->role )
	{
		case ROLE_PANEL:				drawPanel( *s, k );										break;
		case ROLE_BUTTON:				drawButton( *s, instData, k );				break;
		case ROLE_CHECK:
		case ROLE_RADIO:				drawCheck( *s, instData, k );					break;
		case ROLE_SLIDER:				drawSlider( *s, k );									break;
		case ROLE_COMBO:				drawCombo( *s, k );										break;
		case ROLE_DROP_LIST:		drawDropList( *s, k );								break;
		case ROLE_LIST:					drawList( *s, k );										break;
		case ROLE_ENTRY:				drawEntry( *s, k );										break;
		case ROLE_SCROLLBAR:		drawScrollbar( *s, k );								break;
		case ROLE_SCROLL_THUMB:	drawScrollThumb( *s, k );							break;
		case ROLE_SCROLL_UP:		drawScrollArrow( *s, k, TRUE );				break;
		case ROLE_SCROLL_DOWN:	drawScrollArrow( *s, k, FALSE );			break;
		case ROLE_TEXT:					drawText( *s, k );										break;
		default:																											break;		// ROLE_NONE: nothing
	}
}

//-------------------------------------------------------------------------------------------------
// Dressing: each window's part, by what it is and what it is in
//-------------------------------------------------------------------------------------------------
Bool hasGadgets( GameWindow *w )
{
	for( GameWindow *child = w->winGetChild(); child != NULL; child = child->winGetNext() )
		if( ( child->winGetStyle() & GWS_GADGET_WINDOW ) != 0 || hasGadgets( child ) )
			return TRUE;
	return FALSE;
}

/// a plain window: a dialog's body, a line, a frame, the veil behind it, a picture
Int userRole( GameWindow *w )
{
	if( BitTest( w->winGetStatus(), WIN_STATUS_SEE_THRU ) )
		return ROLE_NONE;		// never drawn: a page, a container
	static const char *const panels[] =
	{
		"OptionsMenu.wnd:OptionsMenuParentOld", "MessageBox.wnd:MessageBoxParent", "QuitMessageBox.wnd:MessageBoxParent",
		"PopupSaveLoad.wnd:SaveLoadMenu", "PopupSaveLoad.wnd:LoadConfirmParent", "PopupSaveLoad.wnd:OverwriteConfirmParent",
		"PopupSaveLoad.wnd:SaveDescParent", "PopupSaveLoad.wnd:DeleteConfirmParent",
	};
	for( Int i = 0; i < (Int)( sizeof( panels ) / sizeof( panels[ 0 ] ) ); ++i )
		if( nameIs( w, panels[ i ] ) )
			return ROLE_PANEL;
	static const char *const nothing[] = { "OptionsMenu.wnd:Line", "PopupSaveLoad.wnd:line", "PopupSaveLoad.wnd:MenuButtonFrame" };
	for( Int i = 0; i < (Int)( sizeof( nothing ) / sizeof( nothing[ 0 ] ) ); ++i )
		if( nameIs( w, nothing[ i ] ) )
			return ROLE_NONE;
	ICoord2D size;
	w->winGetSize( &size.x, &size.y );
	if( size.x <= 4 || size.y <= 4 )
		return ROLE_NONE;		// a line: the title's rule
	if( w->winGetParent() == NULL )
		return ROLE_OWN;		// the veil behind a dialog
	const Image *image = BitTest( w->winGetStatus(), WIN_STATUS_IMAGE ) ? w->winGetEnabledImage( 0 ) : NULL;
	const Bool backing = image != NULL || ( ( (UnsignedInt)w->winGetEnabledColor( 0 ) >> 24 ) & 0xFF ) != 0;
	if( !backing )
		return ROLE_NONE;		// only a frame: the message box's title strip
	const Bool controls = hasGadgets( w );
	if( image != NULL && image->getName().compareNoCase( "BlackSquare" ) != 0 && !controls )
		return ROLE_OWN;		// a picture: the Exit question's logo
	return controls ? ROLE_PANEL : ROLE_OWN;
}

/// the parts a gadget makes for itself: the list's own arrows and scroll bar, a slider's thumb, a drop-down list's field,
/// button and list.  -2: not a part
Int partRole( GameWindow *w, const Skin *parent )
{
	if( parent == NULL )
		return -2;
	GameWindow *p = w->winGetParent();
	switch( parent->role )
	{
		case ROLE_COMBO:
		{
			ComboBoxData *data = p != NULL ? (ComboBoxData *)p->winGetUserData() : NULL;
			if( data != NULL && w == data->listBox )
				return ROLE_DROP_LIST;
			if( data != NULL && w == data->editBox && data->isEditable )
				return ROLE_ENTRY;		// ENTRY_BARE: the field's well is the list's
			return ROLE_NONE;				// its button and its field: the list draws its well, its choice and its chevron
		}
		case ROLE_LIST:
		case ROLE_DROP_LIST:
		{
			ListboxData *data = p != NULL ? (ListboxData *)p->winGetUserData() : NULL;
			if( data != NULL && w == data->upButton )
				return ROLE_SCROLL_UP;
			if( data != NULL && w == data->downButton )
				return ROLE_SCROLL_DOWN;
			if( data != NULL && w == data->slider )
				return ROLE_SCROLLBAR;
			return ROLE_OWN;
		}
		case ROLE_SLIDER:
			return ROLE_NONE;					// its thumb: the slider draws the knob where it is
		case ROLE_SCROLLBAR:
			return ROLE_SCROLL_THUMB;
		default:
			return -2;
	}
}

Int roleOf( GameWindow *w, const Skin *parent )
{
	const Int part = partRole( w, parent );
	if( part != -2 )
		return part;
	const UnsignedInt style = w->winGetStyle();
	if( BitTest( style, GWS_PUSH_BUTTON ) )
		return ROLE_BUTTON;
	if( BitTest( style, GWS_CHECK_BOX ) )
		return ROLE_CHECK;
	if( BitTest( style, GWS_RADIO_BUTTON ) )
		return ROLE_RADIO;
	if( BitTest( style, GWS_HORZ_SLIDER ) )
		return ROLE_SLIDER;
	if( BitTest( style, GWS_COMBO_BOX ) )
		return ROLE_COMBO;
	if( BitTest( style, GWS_SCROLL_LISTBOX ) )
		return ROLE_LIST;
	if( BitTest( style, GWS_ENTRY_FIELD ) )
		return ROLE_ENTRY;
	if( BitTest( style, GWS_STATIC_TEXT ) )
		return ROLE_TEXT;
	if( ( style & GWS_GADGET_WINDOW ) != 0 )
		return ROLE_OWN;		// a lone vertical slider, a progress bar, a tab control: none in these windows
	return userRole( w );
}

Int kindOf( GameWindow *w, Int role, const Skin *parent, GameWindow *panel )
{
	const char *own = ownName( w );
	switch( role )
	{
		case ROLE_BUTTON:
			if( startsWithNoCase( own, "Tab" ) )
				return BUTTON_TAB;
			if( strcasecmp( own, "ButtonAccept" ) == 0 || strcasecmp( own, "ButtonYes" ) == 0 || strcasecmp( own, "ButtonOk" ) == 0
					|| endsWithNoCase( own, "Confirm" ) )
				return BUTTON_PRIMARY;
			return BUTTON_PLAIN;
		case ROLE_ENTRY:
			return parent != NULL && parent->role == ROLE_COMBO ? ENTRY_BARE : ENTRY_WELL;
		case ROLE_TEXT:
		{
			if( endsWithNoCase( own, "Title" ) )
				return TEXT_TITLE;
			if( startsWithNoCase( own, "GroupHeading" ) )
				return TEXT_HEADING;
			if( endsWithNoCase( own, "Note" ) )
				return TEXT_NOTE;
			if( startsWithNoCase( own, "Value" ) )
				return TEXT_VALUE;
			if( strcasecmp( own, "LabelVersion" ) == 0 )
				return TEXT_SMALL;
			if( strcasecmp( own, "StaticTextMessage" ) == 0 )
				return TEXT_MESSAGE;
			if( own[ 0 ] == 0 && panel != NULL )
			{
				// writing with no name of its own, straight on a window: at the top of the outermost one, its title (Save /
				// Load's "Select a game"); else a question in one of its boxes
				const Skin *panelSkin = skinOf( panel );
				const Bool outermost = panelSkin == NULL || panelSkin->panel == NULL;
				const IRegion2D p = windowRect( panel ), r = windowRect( w );
				if( outermost && w->winGetParent() == panel && r.lo.y - p.lo.y < ( p.hi.y - p.lo.y ) * 14 / 100 )
					return TEXT_TITLE;
				return TEXT_MESSAGE;
			}
			return TEXT_LABEL;
		}
		default:
			return 0;
	}
}

void dressTree( GameWindow *window, Skin *parent, GameWindow *panel )
{
	if( window == NULL )
		return;
	const Int role = roleOf( window, parent );
	Skin *s = NULL;
	if( role == ROLE_OWN )
	{
		// its own drawing always: nothing kept for it (what was kept for a window gone from this place goes)
		SkinMap::iterator it = theSkins.find( window );
		if( it != theSkins.end() && window->winGetDrawFunc() != glassDraw )
		{
			freeStrings( it->second );
			theSkins.erase( it );
		}
	}
	else
	{
		s = &theSkins[ window ];
		const GameWinDrawFunc current = window->winGetDrawFunc();
		if( current != glassDraw )
			s->own = current;			// dressed again (a layout kept from an earlier opening): its own drawing stays the one kept
		s->window = window;
		s->role = role;
		s->panel = panel;
		s->kind = kindOf( window, role, parent, panel );
		window->winSetDrawFunc( glassDraw );
	}
	GameWindow *inner = role == ROLE_PANEL ? window : panel;
	for( GameWindow *child = window->winGetChild(); child != NULL; child = child->winGetNext() )
		dressTree( child, s, inner );
}

/// the windows gone since: what we kept for them goes too (a window made since at the same place starts afresh)
void gatherLive( GameWindow *w, std::set< GameWindow * > &live )
{
	for( ; w != NULL; w = w->winGetNext() )
	{
		live.insert( w );
		gatherLive( w->winGetChild(), live );
	}
}

void purge( void )
{
	if( theSkins.empty() || TheWindowManager == NULL )
		return;
	checkStringOwner();
	std::set< GameWindow * > live;
	gatherLive( TheWindowManager->winGetWindowList(), live );
	for( SkinMap::iterator it = theSkins.begin(); it != theSkins.end(); )
	{
		if( live.find( it->first ) == live.end() )
		{
			freeStrings( it->second );
			it = theSkins.erase( it );
		}
		else
			++it;
	}
}

//-------------------------------------------------------------------------------------------------
// The test build's pictures
//-------------------------------------------------------------------------------------------------
GameWindow *theTestBox = NULL;				///< a message box a scene opened
Bool theTestSaveLoad = FALSE;					///< a scene opened Save / Load

Int testStyleNamed( const char *name )
{
	for( Int i = 0; i < HudStyle_count(); i++ )
		if( HudStyle_key( i ).compareNoCase( name ) == 0 )
			return i;
	return 0;
}

GameWindow *testWindow( const char *name )
{
	return TheWindowManager->winGetWindowFromId( NULL, NAMEKEY( name ) );
}

/// whatever the last scene opened, shut as its own button shuts it
void testCloseAll( void )
{
	if( theTestBox != NULL )
	{
		TheWindowManager->winDestroy( theTestBox );
		theTestBox = NULL;
	}
	if( theTestSaveLoad && TheShell != NULL )
	{
		static const char *const boxes[] = { "PopupSaveLoad.wnd:LoadConfirmParent", "PopupSaveLoad.wnd:OverwriteConfirmParent",
																					"PopupSaveLoad.wnd:SaveDescParent", "PopupSaveLoad.wnd:DeleteConfirmParent" };
		for( Int i = 0; i < 4; ++i )
			if( GameWindow *box = testWindow( boxes[ i ] ) )
				box->winHide( TRUE );
		if( GameWindow *list = testWindow( "PopupSaveLoad.wnd:ListboxGames" ) )
			list->winEnable( TRUE );
		WindowLayout *layout = TheShell->getSaveLoadMenuLayout();
		if( layout != NULL )
			layout->hide( TRUE );
		theTestSaveLoad = FALSE;
	}
	WindowLayout *options = TheShell != NULL ? TheShell->getOptionsLayout( FALSE ) : NULL;
	if( options != NULL )
	{
		GameWindow *first = options->getFirstWindow();
		GameWindow *back = first != NULL ? TheWindowManager->winGetWindowFromId( first, NAMEKEY( "OptionsMenu.wnd:ButtonBack" ) ) : NULL;
		if( back != NULL )
			TheWindowManager->winSendSystemMsg( first, GBM_SELECTED, (WindowMsgData)back, 0 );
	}
	// the Escape menu stays: every scene has it under its window (opened again it would fly in again)
}

/// the Escape menu, as Escape opens it; the pause it holds let go, so the replay plays on to its picture
void testEscapeMenu( void )
{
	if( TheInGameUI != NULL && !TheInGameUI->isQuitMenuVisible() )
		ToggleQuitMenu();
	if( TheGameLogic != NULL && TheGameLogic->isGamePaused() )
		TheGameLogic->setGamePaused( FALSE );
}

/// Options as the Escape menu's button opens it, turned to a page as its button turns it
GameWindow *testOptions( const char *tab )
{
	WindowLayout *layout = TheShell != NULL ? TheShell->getOptionsLayout( TRUE ) : NULL;
	if( layout == NULL )
		return NULL;
	layout->runInit();
	layout->hide( FALSE );
	layout->bringForward();
	GameWindow *first = layout->getFirstWindow();
	if( tab != NULL && first != NULL )
	{
		GameWindow *button = TheWindowManager->winGetWindowFromId( first, NAMEKEY( tab ) );
		if( button != NULL )
			TheWindowManager->winSendSystemMsg( first, GBM_SELECTED, (WindowMsgData)button, 0 );
	}
	return first;
}

/// the mouse taken to be over a window, for the gold line in a picture
void testHover( const char *name )
{
	GameWindow *w = testWindow( name );
	if( w != NULL )
		BitSet( w->winGetInstanceData()->m_state, WIN_STATE_HILITED );
}

/// a drop-down list opened, as its button opens it
void testOpenList( const char *name )
{
	GameWindow *combo = testWindow( name );
	GameWindow *button = combo != NULL ? GadgetComboBoxGetDropDownButton( combo ) : NULL;
	if( button != NULL )
		TheWindowManager->winSendSystemMsg( combo, GBM_SELECTED, (WindowMsgData)button, 0 );
}

/// Save / Load as the Escape menu's button opens it; with its box for a new save's name up as Save Game puts it up
void testSaveLoad( Bool nameBox )
{
	WindowLayout *layout = TheShell != NULL ? TheShell->getSaveLoadMenuLayout() : NULL;
	if( layout == NULL )
		return;
	layout->runInit();
	layout->hide( FALSE );
	layout->bringForward();
	theTestSaveLoad = TRUE;
	if( !nameBox )
		return;
	GameWindow *box = testWindow( "PopupSaveLoad.wnd:SaveDescParent" );
	GameWindow *entry = testWindow( "PopupSaveLoad.wnd:EntryDesc" );
	GameWindow *list = testWindow( "PopupSaveLoad.wnd:ListboxGames" );
	if( box != NULL )
		box->winHide( FALSE );
	if( entry != NULL )
	{
		GadgetTextEntrySetText( entry, UnicodeString( u"Before the bridge" ) );
		TheWindowManager->winSetFocus( entry );
	}
	if( list != NULL )
		list->winEnable( FALSE );
}

}	// namespace

//-------------------------------------------------------------------------------------------------
Bool GlassMenus_isOn( void )
{
	// a match only: the main menus, and the shell's map behind them, keep their own look
	if( TheGameLogic == NULL || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() )
		return FALSE;
	return HudGlass_menuLook() >= 0;
}

//-------------------------------------------------------------------------------------------------
void GlassMenus_dress( GameWindow *root )
{
	if( root == NULL || TheWindowManager == NULL || !GlassMenus_isOn() )
		return;
	purge();
	GameWindow *panel = NULL;
	for( GameWindow *up = root->winGetParent(); up != NULL && panel == NULL; up = up->winGetParent() )
	{
		const Skin *s = skinOf( up );
		if( s != NULL && s->role == ROLE_PANEL )
			panel = up;
	}
	dressTree( root, skinOf( root->winGetParent() ), panel );
	DEBUG_LOG(( "GLASS MENUS: %s dressed in the glass (%d windows in all)\n",
							root->winGetInstanceData()->m_decoratedNameString.str(), (Int)theSkins.size() ));
}

//-------------------------------------------------------------------------------------------------
void GlassMenus_dressLayout( WindowLayout *layout )
{
	if( layout == NULL || !GlassMenus_isOn() )
		return;
	for( GameWindow *w = layout->getFirstWindow(); w != NULL; w = w->winGetNextInLayout() )
		GlassMenus_dress( w );
}

//-------------------------------------------------------------------------------------------------
/** The test build's pictures (ZH_REPLAY_AUTOTEST "32:9xx", in turn with the pictures as Edit Mode's scenes): in Frosted
	* Glass, 900 the Escape menu and over it Options on its first page (Display), as their buttons open them; 901 Options on
	* Graphics, 902 on Effects with the mouse taken to be over a tick box and over Accept, 903 on Audio, 904 on Interface
	* with its Health Bars drop-down list open, 905 on Hotkeys, 906 on Profiles, 913 on Network; 907 the Exit question over
	* the Escape menu, 908 the Restart question; 909 Save / Load, 910 Save / Load with the box for a new save's name.  For
	* the comparison, in ControlBar Pro: 911 Options on Display, 912 the Exit question - as they always were.  Each scene
	* shuts what the one before opened, as their own buttons shut them.  Nothing is saved. */
//-------------------------------------------------------------------------------------------------
void GlassMenus_testScene( Int scene )
{
	DEBUG_LOG(( "GLASS MENUS TEST: scene %d\n", scene ));
	if( TheWindowManager == NULL || TheShell == NULL )
		return;
	if( HudEditMode_isOn() )
		DEBUG_LOG(( "GLASS MENUS TEST: HUD Edit Mode is open; the scene is drawn under it\n" ));
	testCloseAll();
	const Bool glass = scene != 911 && scene != 912;
	HudStyle_choose( testStyleNamed( glass ? "FrostedGlass" : "ControlBarPro" ) );
	switch( scene )
	{
		case 900:
		case 911:
			testEscapeMenu();
			testOptions( "OptionsMenu.wnd:TabDisplay" );
			break;
		case 901:
			testEscapeMenu();
			testOptions( "OptionsMenu.wnd:TabGraphics" );
			break;
		case 902:
			testEscapeMenu();
			testOptions( "OptionsMenu.wnd:TabEffects" );
			testHover( "OptionsMenu.wnd:CheckBehindBuilding" );		// one a match leaves on (the detail boxes are greyed)
			testHover( "OptionsMenu.wnd:ButtonAccept" );
			break;
		case 903:
			testEscapeMenu();
			testOptions( "OptionsMenu.wnd:TabAudio" );
			break;
		case 904:
			testEscapeMenu();
			testOptions( "OptionsMenu.wnd:TabInterface" );
			testOpenList( "OptionsMenu.wnd:ComboBoxHealthBars" );
			break;
		case 905:
			testEscapeMenu();
			testOptions( "OptionsMenu.wnd:TabHotkeys" );
			break;
		case 906:
			testEscapeMenu();
			testOptions( "OptionsMenu.wnd:TabProfiles" );
			break;
		case 907:
		case 912:
			testEscapeMenu();
			theTestBox = QuitMessageBoxYesNo( TheGameText->fetch( "GUI:QuitPopupTitle" ), TheGameText->fetch( "GUI:QuitPopupMessage" ), NULL, NULL );
			break;
		case 908:
			testEscapeMenu();
			theTestBox = MessageBoxYesNo( TheGameText->fetch( "GUI:RestartConfirmationTitle" ), TheGameText->fetch( "GUI:RestartConfirmation" ),
																		NULL, NULL );
			break;
		case 909:
			testEscapeMenu();
			testSaveLoad( FALSE );
			break;
		case 910:
			testEscapeMenu();
			testSaveLoad( TRUE );
			break;
		case 913:
			testEscapeMenu();
			testOptions( "OptionsMenu.wnd:TabNetwork" );
			break;
		default:
			break;
	}
	DEBUG_LOG(( "GLASS MENUS TEST: scene %d: %s, the glass %s, %d windows dressed\n", scene, glass ? "Frosted Glass" : "ControlBar Pro",
							GlassMenus_isOn() ? "on" : "off", (Int)theSkins.size() ));
}
