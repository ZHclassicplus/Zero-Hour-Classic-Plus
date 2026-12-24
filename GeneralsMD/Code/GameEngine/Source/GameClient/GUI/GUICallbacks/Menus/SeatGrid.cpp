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

// FILE: SeatGrid.cpp ////////////////////////////////////////////////////////////////////////////
// Zero Hour Classic + (G560, 2026-12-24): a staging room's seats past eight (see SeatGrid.h).
///////////////////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "GameClient/SeatGrid.h"
#include "Lib/Clock.h"

#include "Common/AudioEventRTS.h"
#include "Common/GameAudio.h"
#include "Common/MapObject.h"				// (G48) MAP_XY_FACTOR
#include "Common/MapReaderWriterInfo.h"	// (G48) CachedFileInputStream: the map's own cells
#include "Common/PlayerTemplate.h"
#include "Common/UserPreferences.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GameFont.h"
#include "GameClient/GameText.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Mouse.h"
#include "GameClient/UIStyle.h"
#include "GameLogic/WorldHeightMapData.h"	// (G48)
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/GUIUtil.h"
#include <algorithm>

// ------------------------------------------------------------------------------------------------
// 2026-12-03: seats past eight.  The layout holds MAX_GAME_SLOTS seats (lobbyroom_layout.py).  A map
// of eight players or fewer shows the first eight in the table the room always had, one row a seat.  A bigger
// map shows as many seats as it has - more, if seats past them are still taken - each one a card of two lines,
// the player, the computer's personality and the colour over the army, the team and the handicap: two cards
// to a row on a 16:9 or 21:9 screen, three on 32:9 and four on anything wider, the room widened for them.
// When the rows do not fit, a scroll bar stands beside them and the mouse wheel over them scrolls.  A seat out
// of view is moved off the screen rather than hidden, so the hiding the rest of the room does (the map list
// over the seats, a human seat's personality) never fights it.  Everything here is in the room's own units,
// the 1920x1080 grid the layout is authored on; the room's panel gives the scale.
// (G560, 2026-12-24) Taken out of the skirmish room's file (SkirmishGameOptionsMenu.cpp), for the network room
// (LanGameOptionsMenu.cpp) shows its seats with it too.  What differs between the two is in their SeatGridRoom: there
// the chat stands under the cards, which end higher for it, people sit in the first eight seats only, and a change goes to
// everybody at once or, when it does not fit into what is sent, is taken back.
// ------------------------------------------------------------------------------------------------

/// the room that is up, and the seats its layout has; NULL while none is
static const SeatGridRoom *theRoom = NULL;
static Int theSeatWindows = 0;
static GameWindow **theSeatPersona = NULL;			///< the room's list of its computers' character boxes
static Bool theGridLocked = FALSE;							///< the match is about to start (SeatGrid_lock)

static GameInfo *roomGame( void )
{
	return theRoom != NULL ? theRoom->game() : NULL;
}

/// the seats, the Mode and all: a skirmish's player and a network room's host change them, a guest looks on
static Bool mayChangeSeats( void )
{
	return !theGridLocked && roomGame() != NULL && theRoom->mayChange();
}

/// the seats before a change, for a room that cannot send the new ones (tellRoom): what the grid may change of a seat
struct KeptSeat
{
	SlotState state;
	Int color, spot, army, team, persona, handicap;
};
static KeptSeat theSeatsBefore[ MAX_GAME_SLOTS ];
static Int theSeatsKept = 0;

static void keepSeats( void )
{
	const GameInfo *game = roomGame();
	theSeatsKept = game != NULL ? min( game->getSlotCount(), (Int)MAX_GAME_SLOTS ) : 0;
	for ( Int i = 0; i < theSeatsKept; ++i )
	{
		const GameSlot *slot = game->getConstSlot( i );
		KeptSeat &kept = theSeatsBefore[ i ];
		kept.state = slot->getState();
		kept.color = slot->getColor();
		kept.spot = slot->getStartPos();
		kept.army = slot->getPlayerTemplate();
		kept.team = slot->getTeamNumber();
		kept.persona = slot->getAIPersonality();
		kept.handicap = slot->getHandicap();
	}
}

/** Seats were changed, one or ninety-two of them: the room hears of it once.  When it cannot send them they go back to what keepSeats kept, and FALSE
	* comes back.  (A person's seat never changes its state here, only its team and its spot, so who he is stays with it.) */
static Bool tellRoom( void )
{
	if ( theRoom->seatsChanged() )
		return TRUE;
	GameInfo *game = roomGame();
	for ( Int i = 0; game != NULL && i < game->getSlotCount() && i < theSeatsKept; ++i )
	{
		GameSlot *slot = game->getSlot( i );
		const KeptSeat &kept = theSeatsBefore[ i ];
		if ( slot->getState() != kept.state )
			slot->setState( kept.state );
		slot->setPlayerTemplate( kept.army );		// first: an observer's clears the spot and the handicap
		slot->setColor( kept.color );
		slot->setStartPos( kept.spot );
		slot->setTeamNumber( kept.team );
		slot->setAIPersonality( kept.persona );
		slot->setHandicap( kept.handicap );
	}
	theRoom->showSeats();
	DEBUG_LOG(( "%s: the change does not fit into what the room can send, and is taken back\n", theRoom->log ));
	return FALSE;
}

enum SeatWindowKind
{
	SEAT_CARD, SEAT_BAR, SEAT_SWATCH, SEAT_TEAM_SWATCH,
	SEAT_PLAYER, SEAT_PERSONA, SEAT_ARMY, SEAT_COLOR, SEAT_TEAM, SEAT_HANDICAP,
	SEAT_KIND_COUNT
};

struct HomeRect
{
	GameWindow *window;
	ICoord2D pos;		///< where the layout put it, in its parent
	ICoord2D size;
};

// the panel (lobbyroom_layout.py: FRAME, INNER_LEFT, SEAT_RIGHT, HEADER_TOP, UNDER_SEATS_BOTTOM)
static const Int GRID_FRAME_LEFT = 96;
static const Int GRID_FRAME_TOP = 72;
static const Int GRID_FRAME_HEIGHT = 936;
static const Int GRID_LEFT = 124;
static const Int GRID_RIGHT = 1284;
static const Int GRID_TOP = 158;				// where the column headings stand; a card says what each box is
static const Int GRID_MAP_COLUMN = 1290;		// a window of the panel's starting right of this is the map column's
// a card: the layout's controls and gaps, two lines of them
static const Int CARD_GAP = 16;
static const Int CARD_ROW_GAP = 6;
static const Int CARD_PAD = 3;
static const Int CARD_LINE = 40;				// the layout's combo box height, so no box changes height
static const Int CARD_HEIGHT = 3 * CARD_PAD + 2 * CARD_LINE;
static const Int CARD_PITCH = CARD_HEIGHT + CARD_ROW_GAP;
static const Int CARD_WIDTH = (GRID_RIGHT - GRID_LEFT - CARD_GAP) / 2;
static const Int CARD_BAR = 8;
static const Int CARD_INSET = CARD_BAR + 16;
static const Int CARD_PLAYER = 142;			// as the table's, so the personality's narrowing of the player box holds
static const Int CARD_PERSONA = 150;			// the table's 186 less what the seat's number takes (2026-12-03)
static const Int CARD_SWATCH = 26;
static const Int CARD_SWATCH_GAP = 6;
static const Int CARD_TEAM = 99;
static const Int CARD_HANDICAP = 110;
static const Int CARD_NUMBER = CARD_HEIGHT - 2 * CARD_PAD;	// the seat's number: a square as tall as the card's two lines
static const Int CARD_CONTROL_GAP = 8;
static const Int SCROLL_GAP = 4;
static const Int SCROLL_WIDTH = 14;
static const Int SCROLL_MIN_THUMB = 40;
// (G560) the chat under the cards: this far from them, and its foot where the layout has it (lobbyroom_layout.py: place_chat)
static const Int CHAT_GAP = 10;
static const Int CHAT_BOTTOM = 864;

static const char *const theSeatHeadingNames[] =
{
	"StaticTextPlayers", "StaticTextFaction", "StaticTextColor", "StaticTextTeam", "StaticTextHandicap",
};
static const Int SEAT_HEADING_COUNT = (Int)ARRAY_SIZE( theSeatHeadingNames );

static Bool theGridReady = FALSE;
static Real theGridScale = 1.0f;
static HomeRect theSeatHome[ MAX_GAME_SLOTS ][ SEAT_KIND_COUNT ];
static HomeRect theHeadingHome[ SEAT_HEADING_COUNT ];
static HomeRect thePanelHome;
static HomeRect theRulerHome;
static HomeRect theRuleHome;
static HomeRect theVeilHome;
static HomeRect theChatHome;
static HomeRect theChatEntryHome;
static HomeRect theChatButtonHome;
static std::vector<HomeRect> theMapColumnHome;
static GameWindow *theSeatScroll = NULL;
static GameWinInputFunc theSeatComboInput[ MAX_GAME_SLOTS ][ SEAT_KIND_COUNT ];
static Int theFirstRow = 0;
static Int theMaxFirstRow = 0;
static Int theRows = 0;
static Int theRowsInView = 0;
static Int theThumbGrab = -1;
static Int theGridKey[ 7 ];
static Int theTestColumns = 0;							///< a room's test's columns in place of the screen's, 0: the screen's
static IRegion2D theGridScreenBox;					///< the seats' area on the screen, where the wheel scrolls
static Bool theGridShown = FALSE;						///< the cards are up (past eight seats), each with its seat's number
static GameWinDrawFunc theSeatCardDraw = NULL;	///< a card's own draw, the layout's plain fill
static DisplayString *theSeatNumberText[ MAX_GAME_SLOTS ];
// 2026-12-03: the room's two choices over the seats, "Fill all seats" and "Columns" (see roomChoices)
static GameWindow *theFillSeatsBox = NULL;
static GameWindow *theSeatColumnsBox = NULL;
static NameKeyType theFillSeatsBoxID = NAMEKEY_INVALID;
static NameKeyType theSeatColumnsBoxID = NAMEKEY_INVALID;
static HomeRect theFillSeatsHome;
static HomeRect theSeatColumnsHome;
static Int theSeatColumnsChoice = 0;				///< columns the player asked for, 0: by the screen's shape (SeatColumns in the room's preferences)
/// TRUE while this file sets the two boxes itself: setting a box's selection tells the room it was picked
/// (GCM_SELECTED, synchronously), and the Fill box going back to its title from its own handler recursed until
/// the stack ran out - the room's opening crashed in ms2c
static Bool theRoomChoicesQuiet = FALSE;
static const Int CHOICE_TOP = 100;						// Tools/lobbyroom_layout.py: CHOICE_TOP, FILL_WIDTH, COLUMNS_WIDTH
static const Int CHOICE_GAP = 8;
static const Int FILL_BOX_WIDTH = 200;
static const Int COLUMNS_BOX_WIDTH = 200;			// 150 cut "Columns: Auto" short
const char *const SEAT_COLUMNS_KEY = "SeatColumns";
/* 2026-12-11 (G26): two more choices beside them, and the rows in bands.  "Mode":
	 free for all, or the players in 2 up to half as many teams as there are players (16 players: 2 to 8 teams, 20
	 players: 2 to 10), the seats grouped in order (8 against 8 is seats 1-8 against 9-16; an odd split as even as it
	 goes, 16 in 3 teams 6, 5, 5); the teams made again when players come or go, and left alone ("Custom teams") once
	 the player picks a seat's team himself.  "Computers": every computer seat's level at once, Easy, Medium or Hard
	 (no personalities: each seat keeps its own box for that), and the level a seat's clicked number puts in.  Both
	 are kept in the room's preferences, as Columns is.  A seat's number on its card answers a click: closed, open, a computer,
	 closed again; the player's own seat stays his. */
static GameWindow *theGameModeBox = NULL;
static GameWindow *theComputerLevelBox = NULL;
static NameKeyType theGameModeBoxID = NAMEKEY_INVALID;
static NameKeyType theComputerLevelBoxID = NAMEKEY_INVALID;
static HomeRect theGameModeHome;
static HomeRect theComputerLevelHome;
static HomeRect theFillBlanksHome;
static const Int GAME_MODE_CUSTOM = -1;			///< the player's own teams, left as they are
static const Int GAME_MODE_FREE = 0;				///< every seat on no team
static Int theGameMode = GAME_MODE_FREE;		///< GAME_MODE_CUSTOM, GAME_MODE_FREE, or the teams asked for, 2 up
static Int theGameModeAsked = GAME_MODE_FREE;	///< the preferences', for the seats to be read against once they are in
static Bool theGameModeToRead = FALSE;			///< the room is new: the Mode its seats stand in is read from them
static Bool theGameModeStale = FALSE;				///< the Mode list is made again at the next update
static Int theGameModePlayers = -1;					///< the players the Mode list was made for
static SlotState theComputerLevel = SLOT_BRUTAL_AI;
static const Int MODE_BOX_WIDTH = 230;
static const Int LEVEL_BOX_WIDTH = 230;
const char *const SEAT_GAME_MODE_KEY = "SeatGameMode";
const char *const SEAT_COMPUTER_LEVEL_KEY = "SeatComputerLevel";
// the rows of cards in bands, every other one a soft grey blue, so the eye can tell the rows
// apart: behind the row, the gaps and all, and over its cards, which are see-through black
static const Int BAND_PAD = 6;
static GameWinDrawFunc theRoomPanelDraw = NULL;	///< the panel's own draw, the layout's
static Int theGridColumns = 0;							///< the columns the cards stand in; 0 with EA's table
static Int theGridShownSeats = 0;						///< the seats laid out
static Int theNumberPressed = -1;						///< the seat whose number the mouse went down on

static void layoutSeats( Bool force );

static Int gridPixels( Int units )
{
	return REAL_TO_INT_FLOOR( (Real)units * theGridScale + 0.5f );
}

static void keepHome( HomeRect &home, GameWindow *window )
{
	home.window = window;
	home.pos.x = home.pos.y = home.size.x = home.size.y = 0;
	if ( window )
	{
		window->winGetPosition( &home.pos.x, &home.pos.y );
		window->winGetSize( &home.size.x, &home.size.y );
	}
}

static GameWindow *roomWindow( const char *name, Int seat = -1 )
{
	AsciiString full;
	if ( seat >= 0 )
		full.format( "%s:%s%d", theRoom->layout, name, seat );
	else
		full.format( "%s:%s", theRoom->layout, name );
	return TheWindowManager->winGetWindowFromId( NULL, NAMEKEY( full ) );
}

static void placeAt( GameWindow *window, Int x, Int y )
{
	if ( !window )
		return;
	Int oldX, oldY;
	window->winGetPosition( &oldX, &oldY );
	if ( oldX != x || oldY != y )
		window->winSetPosition( x, y );
}

static void sizeTo( GameWindow *window, Int width, Int height )
{
	if ( !window )
		return;
	Int oldWidth, oldHeight;
	window->winGetSize( &oldWidth, &oldHeight );
	if ( oldWidth != width || oldHeight != height )
		window->winSetSize( width, height );
}

/// where the layout put it; a player box keeps the width the personality gave it
static void placeHome( const HomeRect &home, Bool size )
{
	placeAt( home.window, home.pos.x, home.pos.y );
	if ( size )
		sizeTo( home.window, home.size.x, home.size.y );
}

/// out of view, below the screen: not hidden, so whoever shows and hides it still can
static void placeAway( const HomeRect &home )
{
	placeAt( home.window, home.pos.x, 4 * (Int)TheDisplay->getHeight() );
}

/// a seat's window at a spot of the 1920x1080 grid, in the panel's pixels
static void placeOnGrid( GameWindow *window, Int left, Int top, Int width, Int height, Bool size )
{
	if ( !window )
		return;
	placeAt( window, gridPixels( left - GRID_FRAME_LEFT ), gridPixels( top - GRID_FRAME_TOP ) );
	if ( size )
		sizeTo( window, gridPixels( left + width - GRID_FRAME_LEFT ) - gridPixels( left - GRID_FRAME_LEFT ),
						gridPixels( top + height - GRID_FRAME_TOP ) - gridPixels( top - GRID_FRAME_TOP ) );
}

static void closeSeatLists( void )
{
	for ( Int i = 0; i < theSeatWindows; ++i )
		for ( Int kind = SEAT_PLAYER; kind < SEAT_KIND_COUNT; ++kind )
		{
			GameWindow *window = theSeatHome[ i ][ kind ].window;
			if ( window && BitTest( window->winGetStyle(), GWS_COMBO_BOX ) )
				GadgetComboBoxHideList( window );
		}
}

static void scrollSeatsTo( Int firstRow )
{
	firstRow = max( 0, min( firstRow, theMaxFirstRow ) );
	if ( firstRow == theFirstRow )
		return;
	theFirstRow = firstRow;
	closeSeatLists();
	layoutSeats( FALSE );
}

/// the wheel anywhere over the seats; FALSE when there is nothing to scroll or the mouse is elsewhere
static Bool seatWheel( UnsignedInt msg, WindowMsgData mData1 )
{
	if ( theMaxFirstRow <= 0 || ( msg != GWM_WHEEL_UP && msg != GWM_WHEEL_DOWN ) )
		return FALSE;
	const Int x = (Int)( mData1 & 0xFFFF );
	const Int y = (Int)( ( mData1 >> 16 ) & 0xFFFF );
	if ( x < theGridScreenBox.lo.x || x >= theGridScreenBox.hi.x || y < theGridScreenBox.lo.y || y >= theGridScreenBox.hi.y )
		return FALSE;
	scrollSeatsTo( theFirstRow + ( msg == GWM_WHEEL_UP ? -1 : 1 ) );
	return TRUE;
}

/// a seat's box eats the wheel; over the seats it scrolls them, an open list still takes its own
static WindowMsgHandledType seatComboInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	if ( seatWheel( msg, mData1 ) )
		return MSG_HANDLED;
	for ( Int i = 0; i < theSeatWindows; ++i )
		for ( Int kind = SEAT_PLAYER; kind < SEAT_KIND_COUNT; ++kind )
			if ( theSeatHome[ i ][ kind ].window == window && theSeatComboInput[ i ][ kind ] )
				return theSeatComboInput[ i ][ kind ]( window, msg, mData1, mData2 );
	return MSG_IGNORED;
}

static Int seatThumbHeight( Int track )
{
	return min( track, max( gridPixels( SCROLL_MIN_THUMB ), track * theRowsInView / max( 1, theRows ) ) );
}

static Int seatThumbTop( Int track, Int thumb )
{
	return theMaxFirstRow > 0 ? ( track - thumb ) * theFirstRow / theMaxFirstRow : 0;
}

static void drawSeatScroll( GameWindow *window, WinInstanceData *instData )
{
	if ( theMaxFirstRow <= 0 )
		return;
	Int x, y, width, height;
	window->winGetScreenPosition( &x, &y );
	window->winGetSize( &width, &height );
	UIStyle::panel( x, y, width, height, UIStyle::CARD );
	const Int thumb = seatThumbHeight( height );
	const Int top = y + seatThumbTop( height, thumb );
	UIStyle::button( x, top, width, thumb );
	const ICoord2D mouse = TheMouse->getMouseStatus()->pos;
	if ( theThumbGrab >= 0 || ( mouse.x >= x && mouse.x < x + width && mouse.y >= top && mouse.y < top + thumb ) )
		TheDisplay->drawFillRect( x, top, width, thumb, UIStyle::withAlpha( UIStyle::EDGE, 80 ) );
}

static void dragSeatThumb( GameWindow *window, Int mouseY )
{
	Int x, y, width, height;
	window->winGetScreenPosition( &x, &y );
	window->winGetSize( &width, &height );
	const Int room = height - seatThumbHeight( height );
	if ( room <= 0 )
		return;
	const Int top = max( 0, min( mouseY - y - theThumbGrab, room ) );
	scrollSeatsTo( ( top * theMaxFirstRow + room / 2 ) / room );	// the nearest row
}

/// on the thumb a press takes hold of it where it is; on the track the thumb comes to the mouse
static WindowMsgHandledType seatScrollInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	const Int mouseY = (Int)( ( mData1 >> 16 ) & 0xFFFF );
	switch ( msg )
	{
		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
			scrollSeatsTo( theFirstRow + ( msg == GWM_WHEEL_UP ? -1 : 1 ) );
			return MSG_HANDLED;
		case GWM_LEFT_DOWN:
		{
			if ( theMaxFirstRow <= 0 )
				return MSG_HANDLED;
			Int x, y, width, height;
			window->winGetScreenPosition( &x, &y );
			window->winGetSize( &width, &height );
			const Int thumb = seatThumbHeight( height );
			const Int top = y + seatThumbTop( height, thumb );
			const Bool onThumb = mouseY >= top && mouseY < top + thumb;
			theThumbGrab = onThumb ? mouseY - top : thumb / 2;
			if ( !onThumb )
				dragSeatThumb( window, mouseY );
			return MSG_HANDLED;
		}
		case GWM_LEFT_DRAG:
			if ( theThumbGrab >= 0 )
				dragSeatThumb( window, mouseY );
			return MSG_HANDLED;
		case GWM_LEFT_UP:
			theThumbGrab = -1;
			return MSG_HANDLED;
	}
	return MSG_IGNORED;
}

/// (G26) a row's tint: the first row almost no colour, the next a soft grey blue, and so on; a band behind the
/// row, or over a card in it and its number's square, which are see-through black and so take less.  (G26b) The
/// first try's blue (alpha 44 and 34) left a blue row 8 steps brighter than a plain one in the gaps (28,30,38
/// against 22,21,19): hard to tell apart.  Now about 42,47,64 against 23,22,21 there.
static Color rowTint( Int row, Bool band )
{
	if ( row % 2 == 0 )
		return band ? GameMakeColor( 255, 255, 255, 14 ) : GameMakeColor( 255, 255, 255, 10 );
	return band ? GameMakeColor( 112, 132, 188, 80 ) : GameMakeColor( 112, 132, 188, 60 );
}

/// (G26) the square at a card's right end that holds its seat's number, on the screen
static Bool seatNumberSquare( GameWindow *card, IRegion2D &square )
{
	Int x, y, width, height;
	card->winGetScreenPosition( &x, &y );
	card->winGetSize( &width, &height );
	const Int pad = gridPixels( CARD_PAD );
	const Int side = height - 2 * pad;
	if ( side <= 0 )
		return FALSE;
	square.lo.x = x + width - pad - side;
	square.lo.y = y + pad;
	square.hi.x = square.lo.x + side;
	square.hi.y = square.lo.y + side;
	return TRUE;
}

/// (G26) the mouse on a seat's number that answers a click: a seat laid out on the cards, not the player's own; (G560) nor
/// another person's, and only where this player may change the seats
static Bool overSeatNumber( GameWindow *card, Int seat, Int mouseX, Int mouseY )
{
	IRegion2D square;
	if ( !theGridShown || seat <= 0 || seat >= theGridShownSeats || !mayChangeSeats() || !seatNumberSquare( card, square ) )
		return FALSE;
	const GameSlot *slot = roomGame()->getConstSlot( seat );
	if ( slot == NULL || slot->isHuman() )
		return FALSE;
	return mouseX >= square.lo.x && mouseX < square.hi.x && mouseY >= square.lo.y && mouseY < square.hi.y;
}

/// 2026-12-03: the seat's number on its card, in a square at the card's right end as tall as its two
/// lines, in the seat's colour (lifted where it is too dark to read on the panel); an empty seat's is muted.
/// Only on the cards: eight seats or fewer keep EA's table as it was.
static void drawSeatCard( GameWindow *window, WinInstanceData *instData )
{
	if ( theSeatCardDraw )
		theSeatCardDraw( window, instData );
	const Int seat = (Int)(intptr_t)window->winGetUserData() - 1;
	const GameInfo *game = roomGame();
	if ( !theGridShown || game == NULL || seat < 0 || seat >= game->getSlotCount() )
		return;
	const GameSlot *slot = game->getConstSlot( seat );
	if ( slot == NULL )
		return;
	Int x, y, width, height;
	window->winGetScreenPosition( &x, &y );
	window->winGetSize( &width, &height );
	// (G26) the row's tint over the card, inside its edge
	if ( theGridColumns > 0 && width > 2 && height > 2 )
		TheDisplay->drawFillRect( x + 1, y + 1, width - 2, height - 2, rowTint( seat / theGridColumns, FALSE ) );
	IRegion2D square;
	if ( !seatNumberSquare( window, square ) )
		return;
	const Int side = square.hi.x - square.lo.x;
	const Int left = square.lo.x;
	const Int top = square.lo.y;
	UIStyle::panel( left, top, side, side, UIStyle::CARD );
	// (G26b) the number's square in its row's tint too, inside its edge: it is a good part of the card
	if ( theGridColumns > 0 && side > 2 )
		TheDisplay->drawFillRect( left + 1, top + 1, side - 2, side - 2, rowTint( seat / theGridColumns, FALSE ) );
	// (G26) the number answers a click (seatCardInput): lit under the mouse
	const ICoord2D mouse = TheMouse->getMouseStatus()->pos;
	if ( overSeatNumber( window, seat, mouse.x, mouse.y ) )
		TheDisplay->drawFillRect( left, top, side, side, UIStyle::withAlpha( UIStyle::EDGE, 80 ) );
	DisplayString *&text = theSeatNumberText[ seat ];
	if ( text == NULL )
	{
		text = TheDisplayStringManager->newDisplayString();
		UnicodeString number;
		number.format( u"%d", seat + 1 );
		text->setText( number );
	}
	// between the room's title and its one big word, so two digits sit in the square with room around them
	GameFont *font = UIStyle::font( 20, TRUE );
	if ( text->getFont() != font )
		text->setFont( font );
	Int textWidth, textHeight;
	text->getSize( &textWidth, &textHeight );
	const Color color = slot->isOccupied() ? UIStyle::readable( LobbySeatColor( slot ) ) : UIStyle::MUTED;
	text->draw( left + ( side - textWidth ) / 2, top + ( side - textHeight ) / 2, color, UIStyle::SHADOW );
}

/* ------------------------------------------------------------------------------------------------
	 2026-12-03: two choices over the seats, the seats' own combo boxes cloned (Tools/lobbyroom_layout.py).
	 "Fill all seats" puts one choice - open, closed, or a computer of a level - in every seat of the map but the
	 player's own, and goes back to its title; any seat can be changed after.  "Columns", shown with the cards
	 past eight seats, sets how many columns of them the room lays out: Auto (by the screen's shape, as before)
	 or as many as the screen holds; kept in the room's preferences.
	 ------------------------------------------------------------------------------------------------ */

/// the columns of cards the screen holds: the room widens a card and a gap for each column past two, and stays on it
static Int mostSeatColumns( void )
{
	if ( theGridScale <= 0.0f )
		return 2;
	const Real across = (Real)TheDisplay->getWidth() / theGridScale;		// the screen, in the room's units
	const Real room = UIStyle::ROOM_PANEL_RIGHT - UIStyle::ROOM_PANEL_LEFT;
	const Int most = 2 + REAL_TO_INT_FLOOR( ( across - room ) / (Real)( CARD_WIDTH + CARD_GAP ) );
	return max( 2, min( most, 6 ) );
}

/// a box's list long enough for every entry, all of them shown when it opens (PopulatePlayerSlotComboBox's way)
static void makeRoomForEntries( GameWindow *combo, Int entries )
{
	GameWindow *listBox = GadgetComboBoxGetListBox( combo );
	if ( listBox )
	{
		ListboxData *listData = (ListboxData *)listBox->winGetUserData();
		if ( listData && listData->listLength < entries )
			GadgetListBoxSetListLength( listBox, entries );
	}
	GadgetComboBoxSetMaxDisplay( combo, entries );
}

/* ------------------------------------------------------------------------------------------------
	 (G26) the room's Mode and Computers, and a seat's number clicked (see their declarations)
	 ------------------------------------------------------------------------------------------------ */

/// a seat in the match: a player or a computer, not an observer
static Bool seatPlays( const GameSlot *slot )
{
	return slot != NULL && slot->isOccupied() && slot->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER;
}

static Int seatsPlaying( void )
{
	const GameInfo *game = roomGame();
	Int players = 0;
	for ( Int i = 0; game != NULL && i < game->getSlotCount(); ++i )
		if ( seatPlays( game->getConstSlot( i ) ) )
			++players;
	return players;
}

/// the most teams the Mode box offers: two players a team, and no more than the seats' team boxes hold
static Int mostTeams( Int players )
{
	const GameInfo *game = roomGame();
	const Int held = game != NULL ? game->getSlotCount() / 2 : MAX_SLOTS / 2;	// PopulateTeamComboBox
	return min( max( 2, players / 2 ), held );
}

/// the teams a Mode makes of so many players: none for free for all, and never more teams than players
static Int teamsFor( Int mode, Int players )
{
	if ( mode < 2 )
		return 0;
	const Int teams = min( min( mode, mostTeams( players ) ), players );
	return teams >= 2 ? teams : 0;
}

/// the team of the n-th player of so many in so many teams: the seats in order, the bigger teams first
static Int blockTeam( Int n, Int players, Int teams )
{
	const Int base = players / teams;
	const Int extra = players % teams;
	const Int inBig = extra * ( base + 1 );
	if ( n < inBig )
		return n / ( base + 1 );
	return extra + ( n - inBig ) / max( 1, base );
}

/// the Mode's teams in the seats; TRUE when a seat's team changed
static Bool applyGameMode( void )
{
	GameInfo *game = roomGame();
	if ( game == NULL || theGameMode == GAME_MODE_CUSTOM )
		return FALSE;
	const Int players = seatsPlaying();
	const Int teams = teamsFor( theGameMode, players );
	Bool changed = FALSE;
	Int n = 0;
	for ( Int i = 0; i < game->getSlotCount(); ++i )
	{
		GameSlot *slot = game->getSlot( i );
		if ( !seatPlays( slot ) )
			continue;
		const Int team = teams > 0 ? blockTeam( n, players, teams ) : -1;
		++n;
		if ( slot->getTeamNumber() != team )
		{
			slot->setTeamNumber( team );
			changed = TRUE;
		}
	}
	return changed;
}

/// the Mode the seats stand in: free for all when no one is on a team, the teams asked for when the seats are in
/// exactly them, else the player's own
static Int gameModeOfSeats( Int asked )
{
	const GameInfo *game = roomGame();
	if ( game == NULL )
		return GAME_MODE_FREE;
	Bool anyTeam = FALSE;
	for ( Int i = 0; i < game->getSlotCount(); ++i )
	{
		const GameSlot *slot = game->getConstSlot( i );
		if ( seatPlays( slot ) && slot->getTeamNumber() >= 0 )
			anyTeam = TRUE;
	}
	if ( !anyTeam )
		return GAME_MODE_FREE;
	const Int players = seatsPlaying();
	const Int teams = teamsFor( asked, players );
	if ( teams == 0 )
		return GAME_MODE_CUSTOM;
	Int n = 0;
	for ( Int i = 0; i < game->getSlotCount(); ++i )
	{
		const GameSlot *slot = game->getConstSlot( i );
		if ( !seatPlays( slot ) )
			continue;
		if ( slot->getTeamNumber() != blockTeam( n, players, teams ) )
			return GAME_MODE_CUSTOM;
		++n;
	}
	return teams;
}

/// a team picked by hand in a seat's box: the Mode follows what the seats now stand in
static void noteTeamPicked( void )
{
	const Int mode = gameModeOfSeats( theGameMode );
	if ( mode != theGameMode )
	{
		DEBUG_LOG(( "%s: a team picked by hand: mode %d becomes %d\n", theRoom->log, theGameMode, mode ));
		theGameMode = mode;
		theGameModeStale = TRUE;
	}
}

/// the Mode list for the players there are: free for all, 2 teams up to half the players, "Custom teams" only
/// while the teams are the player's own
static void populateGameModeBox( void )
{
	if ( theGameModeBox == NULL )
		return;
	const Int players = seatsPlaying();
	const Int most = mostTeams( players );
	theGameModePlayers = players;
	makeRoomForEntries( theGameModeBox, 2 + most );
	GadgetComboBoxReset( theGameModeBox );
	const Color color = theGameModeBox->winGetEnabledTextColor();
	Int index = GadgetComboBoxAddEntry( theGameModeBox, TheGameText->fetch( "GUI:SeatGameModeFree" ), color );
	GadgetComboBoxSetItemData( theGameModeBox, index, (void *)(intptr_t)GAME_MODE_FREE );
	Int selected = theGameMode == GAME_MODE_FREE ? index : -1;
	for ( Int teams = 2; teams <= most && players >= 2; ++teams )
	{
		const Int fewest = players / teams;		// not "small": a macro in the Windows headers
		const Int largest = fewest + ( players % teams != 0 ? 1 : 0 );
		UnicodeString label;
		if ( fewest == largest )
			label.format( TheGameText->fetch( "GUI:SeatGameModeTeams" ), teams, fewest );
		else
			label.format( TheGameText->fetch( "GUI:SeatGameModeTeamsUneven" ), teams, fewest, largest );
		index = GadgetComboBoxAddEntry( theGameModeBox, label, color );
		GadgetComboBoxSetItemData( theGameModeBox, index, (void *)(intptr_t)teams );
		if ( teams == theGameMode )
			selected = index;
	}
	if ( selected < 0 )
	{
		index = GadgetComboBoxAddEntry( theGameModeBox, TheGameText->fetch( "GUI:SeatGameModeCustom" ), color );
		GadgetComboBoxSetItemData( theGameModeBox, index, (void *)(intptr_t)GAME_MODE_CUSTOM );
		selected = index;
	}
	GadgetComboBoxSetSelectedPos( theGameModeBox, selected, TRUE );
}

static void populateComputerLevelBox( void )
{
	if ( theComputerLevelBox == NULL )
		return;
	static const SlotState levels[] = { SLOT_EASY_AI, SLOT_MED_AI, SLOT_BRUTAL_AI };
	static const char *const names[] = { "GUI:SeatComputersEasy", "GUI:SeatComputersMedium", "GUI:SeatComputersHard" };
	makeRoomForEntries( theComputerLevelBox, (Int)ARRAY_SIZE( levels ) );
	GadgetComboBoxReset( theComputerLevelBox );
	const Color color = theComputerLevelBox->winGetEnabledTextColor();
	Int selected = 0;
	for ( Int i = 0; i < (Int)ARRAY_SIZE( levels ); ++i )
	{
		const Int index = GadgetComboBoxAddEntry( theComputerLevelBox, TheGameText->fetch( names[ i ] ), color );
		GadgetComboBoxSetItemData( theComputerLevelBox, index, (void *)(intptr_t)levels[ i ] );
		if ( levels[ i ] == theComputerLevel )
			selected = index;
	}
	GadgetComboBoxSetSelectedPos( theComputerLevelBox, selected, TRUE );
}

/// this key alone: the skirmish room's own state goes to the same file when a match starts, as before
static void writeRoomChoice( const char *key, Int value )
{
	UserPreferences prefs;
	prefs.load( theRoom->preferences );
	prefs.setInt( key, value );
	prefs.write();
}

/// who plays has changed: the Mode's teams for the new number of players; TRUE when a seat's team changed
static Bool modeFollowsPlayers( void )
{
	const Int players = seatsPlaying();
	if ( players == theGameModePlayers || theGameMode < 2 || theGameModeToRead )
		return FALSE;
	if ( players < 2 )
		theGameMode = GAME_MODE_FREE;		// nobody to be in a team with
	else
		theGameMode = min( theGameMode, mostTeams( players ) );
	return applyGameMode();
}

static void handleGameModeSelection( void )
{
	if ( theRoomChoicesQuiet || !mayChangeSeats() )
		return;
	Int pos = -1;
	GadgetComboBoxGetSelectedPos( theGameModeBox, &pos );
	if ( pos < 0 )
		return;
	const Int mode = (Int)(intptr_t)GadgetComboBoxGetItemData( theGameModeBox, pos );
	if ( mode == GAME_MODE_CUSTOM )
		return;		// "Custom teams" only says the teams are the player's own: picking it changes nothing
	const Int was = theGameMode;
	keepSeats();
	theGameMode = mode;
	theGameModeToRead = FALSE;
	writeRoomChoice( SEAT_GAME_MODE_KEY, theGameMode );
	if ( applyGameMode() && !tellRoom() )
		theGameMode = was;
	theGameModeStale = TRUE;		// "Custom teams" goes from the list (made again outside the box's own message)
	DEBUG_LOG(( "%s: mode %d picked, %d players\n", theRoom->log, theGameMode, seatsPlaying() ));
}

static void handleComputerLevelSelection( void )
{
	if ( theRoomChoicesQuiet || !mayChangeSeats() )
		return;
	Int pos = -1;
	GadgetComboBoxGetSelectedPos( theComputerLevelBox, &pos );
	if ( pos < 0 )
		return;
	theComputerLevel = (SlotState)(Int)(intptr_t)GadgetComboBoxGetItemData( theComputerLevelBox, pos );
	writeRoomChoice( SEAT_COMPUTER_LEVEL_KEY, (Int)theComputerLevel );
	GameInfo *game = roomGame();
	keepSeats();
	Int changed = 0;
	for ( Int i = 1; i < game->getSlotCount(); ++i )
	{
		GameSlot *slot = game->getSlot( i );
		if ( slot != NULL && slot->isAI() && slot->getState() != theComputerLevel )
		{
			slot->setState( theComputerLevel );		// a computer stays one: its army, colour, team and handicap stay
			++changed;
		}
	}
	if ( changed > 0 )
		tellRoom();
	DEBUG_LOG(( "%s: computers set to seat state %d, %d seats changed\n", theRoom->log, (Int)theComputerLevel, changed ));
}

/// (G560) a guest's Mode and Computers say what the host's seats stand in
static void readHostsChoices( void )
{
	const GameInfo *game = roomGame();
	Bool used[ MAX_GAME_SLOTS ] = { FALSE };
	Int teams = 0;
	SlotState level = theComputerLevel;
	Bool levelRead = FALSE;
	for ( Int i = 0; i < game->getSlotCount(); ++i )
	{
		const GameSlot *slot = game->getConstSlot( i );
		if ( !seatPlays( slot ) )
			continue;
		const Int team = slot->getTeamNumber();
		if ( team >= 0 && team < MAX_GAME_SLOTS && !used[ team ] )
		{
			used[ team ] = TRUE;
			++teams;
		}
		if ( !levelRead && slot->isAI() )
		{
			level = slot->getState();
			levelRead = TRUE;
		}
	}
	const Int mode = gameModeOfSeats( teams );
	if ( mode != theGameMode )
	{
		theGameMode = mode;
		theGameModeStale = TRUE;
	}
	if ( level != theComputerLevel )
	{
		theComputerLevel = level;
		theRoomChoicesQuiet = TRUE;
		populateComputerLevelBox();
		theRoomChoicesQuiet = FALSE;
	}
}

/// players come or go: the Mode's teams made again for them, and its list made for them
static void followSeatsForMode( void )
{
	if ( !theGridReady || roomGame() == NULL )
		return;
	if ( !theGridShown && !theRoom->choicesOverTable )
	{
		// EA's table with no choices over it: the teams are the seats' own, and the Mode is read from them when the cards come back
		theGameModeAsked = max( theGameMode, GAME_MODE_FREE );
		theGameModeToRead = TRUE;
		return;
	}
	if ( !theRoom->mayChange() )
	{
		theGameModeToRead = FALSE;
		readHostsChoices();
	}
	else if ( theGameModeToRead )
	{
		// the room is new: the Mode its seats, from the preferences or the last match, stand in
		theGameMode = gameModeOfSeats( theGameModeAsked );
		theGameModeToRead = FALSE;
		theGameModeStale = TRUE;
		DEBUG_LOG(( "%s: the seats stand in mode %d (%s asked %d)\n", theRoom->log, theGameMode, theRoom->preferences, theGameModeAsked ));
	}
	const Int players = seatsPlaying();
	if ( players == theGameModePlayers && !theGameModeStale )
		return;
	if ( mayChangeSeats() )
	{
		const Int was = theGameMode;
		keepSeats();
		if ( modeFollowsPlayers() && !tellRoom() )
			theGameMode = gameModeOfSeats( was );
	}
	theRoomChoicesQuiet = TRUE;
	populateGameModeBox();
	theRoomChoicesQuiet = FALSE;
	theGameModeStale = FALSE;
}

/// a seat's number clicked: closed, open, a computer of the Computers box's level, closed again; (G560) a seat no person can sit
/// in, past a network room's eighth, is never open: closed or a computer
static void cycleSeat( Int seat )
{
	GameInfo *game = mayChangeSeats() ? roomGame() : NULL;
	GameSlot *slot = game != NULL ? game->getSlot( seat ) : NULL;
	if ( slot == NULL || seat == 0 || slot->isHuman() )
		return;
	keepSeats();
	SlotState next = SLOT_CLOSED;
	if ( slot->getState() == SLOT_CLOSED && seat < theRoom->openSeats )
		next = SLOT_OPEN;
	else if ( slot->getState() == SLOT_CLOSED || slot->getState() == SLOT_OPEN )
		next = theComputerLevel;		// as a new computer: Normal, random army and colour, no team, full health
	slot->setState( next );
	DEBUG_LOG(( "%s: seat %d's number clicked: seat state %d\n", theRoom->log, seat + 1, (Int)next ));
	AudioEventRTS sound( "GUIClick" );
	TheAudio->addAudioEvent( &sound );
	modeFollowsPlayers();
	tellRoom();
	followSeatsForMode();
}

/// a card: a click on its seat's number (down and up on it) changes the seat; the wheel scrolls the seats; all
/// else goes on to the panel as before, when the card took no input
static WindowMsgHandledType seatCardInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	if ( seatWheel( msg, mData1 ) )
		return MSG_HANDLED;
	const Int seat = (Int)(intptr_t)window->winGetUserData() - 1;
	const Int mouseX = (Int)( mData1 & 0xFFFF );
	const Int mouseY = (Int)( ( mData1 >> 16 ) & 0xFFFF );
	switch ( msg )
	{
		case GWM_LEFT_DOWN:
			theNumberPressed = overSeatNumber( window, seat, mouseX, mouseY ) ? seat : -1;
			return theNumberPressed >= 0 ? MSG_HANDLED : MSG_IGNORED;
		case GWM_LEFT_UP:
		{
			const Bool click = theNumberPressed == seat && overSeatNumber( window, seat, mouseX, mouseY );
			const Bool wasPressed = theNumberPressed >= 0;
			theNumberPressed = -1;
			if ( click )
				cycleSeat( seat );
			return click || wasPressed ? MSG_HANDLED : MSG_IGNORED;
		}
	}
	return MSG_IGNORED;
}

/// the panel's own draw, then a band behind each row of cards in view, the gaps between its cards and all
static void drawRoomPanel( GameWindow *window, WinInstanceData *instData )
{
	if ( theRoomPanelDraw )
		theRoomPanelDraw( window, instData );
	if ( !theGridShown || theGridColumns <= 0 )
		return;
	Int panelX, panelY;
	window->winGetScreenPosition( &panelX, &panelY );
	const Int right = GRID_LEFT + theGridColumns * ( CARD_WIDTH + CARD_GAP ) - CARD_GAP;
	const Int x0 = panelX + gridPixels( GRID_LEFT - BAND_PAD - GRID_FRAME_LEFT );
	const Int x1 = panelX + gridPixels( right + BAND_PAD - GRID_FRAME_LEFT );
	const Int rows = min( theRowsInView, theRows - theFirstRow );
	for ( Int r = 0; r < rows; ++r )
	{
		const Int top = GRID_TOP + r * CARD_PITCH - CARD_ROW_GAP / 2;
		const Int y0 = panelY + gridPixels( top - GRID_FRAME_TOP );
		const Int y1 = panelY + gridPixels( top + CARD_PITCH - GRID_FRAME_TOP );
		TheDisplay->drawFillRect( x0, y0, x1 - x0, y1 - y0, rowTint( theFirstRow + r, TRUE ) );
	}
}

/* ------------------------------------------------------------------------------------------------
	 (G48, 2026-12-13) "Fill in the blanks": every player and computer without a start spot gets one,
	 each team as close together as the map lets it.  Close
	 is the way a unit walks, from the map's own no-walk
	 cells: a mountain between two spots keeps them apart however near they look (Rebirth Valley's joins).  The
	 spots taken by hand stay, and the teams are fitted around them; a seat the button put on a spot is the
	 button's to place anew when it is pressed again (the teams changed, say), a seat moved by hand after is not.
	 The teams' spots are those that make the walks between teammates shortest over all teams together: a first
	 fit team by team, then seats of two teams swapped, and a seat moved to a free spot, while that shortens them,
	 from a few first fits; a player on no team gets the free spot farthest from the others.  On Rebirth Valley v1
	 24 Players six teams of four are each part's bottom four and top four (1 2 5 6, 3 4 7 8, 9 10 13 14, ...) and
	 twelve teams of two each corner with the spot inside it (1 5, 2 6, 3 7, 4 8, ...).
	 ------------------------------------------------------------------------------------------------ */
static NameKeyType theFillBlanksButtonID = NAMEKEY_INVALID;
static Int theFillBlanksSpot[ MAX_GAME_SLOTS ];			///< the spot the button put each seat on, -1 for none
static AsciiString theFillBlanksMap;								///< the map those spots are on
static Bool theFillBlanksSpotsReset = FALSE;

/// walking distances between a map's start spots, in world units, made once a map
static AsciiString theSpotWalkMap;
static Int theSpotWalkSpots = 0;
static Bool theSpotWalkFromCells = FALSE;				///< from the map's cells; else straight lines
static std::vector< Real > theSpotWalk;

static void fillBlanksForget( void )
{
	for ( Int i = 0; i < MAX_GAME_SLOTS; ++i )
		theFillBlanksSpot[ i ] = -1;
	theFillBlanksMap.clear();
	theFillBlanksSpotsReset = TRUE;
}

static Real spotWalk( Int a, Int b )
{
	return theSpotWalk[ a * theSpotWalkSpots + b ];
}

/// the walks between the map's spots: two to a step along a side, three across a corner (only past two open sides),
/// over the playable cells the map marks walkable; a spot no walk reaches is four times its straight line away
static void makeSpotWalks( const MapMetaData *md, Int spots )
{
	if ( theSpotWalkMap == md->m_fileName && theSpotWalkSpots == spots && !theSpotWalk.empty() )
		return;
	const UnsignedInt began = Clock_Milliseconds();
	theSpotWalkMap = md->m_fileName;
	theSpotWalkSpots = spots;
	theSpotWalkFromCells = FALSE;
	theSpotWalk.assign( spots * spots, 0.0f );
	std::vector< Coord3D > at( spots );
	for ( Int i = 0; i < spots; ++i )
	{
		AsciiString name;
		name.format( "Player_%d_Start", i + 1 );
		WaypointMap::const_iterator it = md->m_waypoints.find( name );
		at[ i ].zero();
		if ( it != md->m_waypoints.end() )
			at[ i ] = it->second;
	}
	std::vector< Real > straight( spots * spots );
	for ( Int a = 0; a < spots; ++a )
		for ( Int b = 0; b < spots; ++b )
		{
			const Real dx = at[ a ].x - at[ b ].x, dy = at[ a ].y - at[ b ].y;
			straight[ a * spots + b ] = theSpotWalk[ a * spots + b ] = (Real)sqrt( dx * dx + dy * dy );
		}

	WorldHeightMapData cells;
	Bool read = FALSE;
	try
	{
		CachedFileInputStream stream;
		if ( stream.open( md->m_fileName ) )
			read = cells.parseHeightsAndCells( &stream );
	}
	catch ( ... )
	{
		read = FALSE;
	}
	const Int border = read ? cells.getBorderSizeInline() : 0;
	Int across = read ? cells.getXExtent() - 2 * border : 0;
	Int down = read ? cells.getYExtent() - 2 * border : 0;
	if ( read && !cells.getAllBoundaries().empty() )
	{
		across = min( across, (Int)cells.getAllBoundaries()[ 0 ].x );
		down = min( down, (Int)cells.getAllBoundaries()[ 0 ].y );
	}
	if ( !read || across <= 1 || down <= 1 )
	{
		DEBUG_LOG(( "FILL IN THE BLANKS: the map's cells of '%s' not read: straight lines between its %d spots\n",
			md->m_fileName.str(), spots ));
		return;
	}
	std::vector< UnsignedByte > open( across * down );
	for ( Int y = 0; y < down; ++y )
		for ( Int x = 0; x < across; ++x )
			open[ y * across + x ] = cells.getCliffState( border + x, border + y ) ? 0 : 1;
	// each spot's cell, or the nearest open one to it
	std::vector< Int > spotCell( spots, -1 );
	std::vector< UnsignedByte > isSpot( across * down, 0 );
	for ( Int i = 0; i < spots; ++i )
	{
		const Int cx = max( 0, min( across - 1, (Int)floor( at[ i ].x / MAP_XY_FACTOR ) ) );
		const Int cy = max( 0, min( down - 1, (Int)floor( at[ i ].y / MAP_XY_FACTOR ) ) );
		for ( Int r = 0; r <= 12 && spotCell[ i ] < 0; ++r )
			for ( Int y = cy - r; y <= cy + r && spotCell[ i ] < 0; ++y )
				for ( Int x = cx - r; x <= cx + r; ++x )
					if ( x >= 0 && y >= 0 && x < across && y < down && ( abs( x - cx ) == r || abs( y - cy ) == r ) && open[ y * across + x ] )
					{
						spotCell[ i ] = y * across + x;
						break;
					}
		if ( spotCell[ i ] >= 0 )
			isSpot[ spotCell[ i ] ] = 1;
	}
	std::vector< Int > dist( across * down );
	std::vector< Int > bucket[ 4 ];
	static const Int stepX[ 8 ] = { 1, -1, 0, 0, 1, 1, -1, -1 };
	static const Int stepY[ 8 ] = { 0, 0, 1, -1, 1, -1, 1, -1 };
	std::vector< Real > walk( spots * spots, -1.0f );
	for ( Int s = 0; s < spots; ++s )
	{
		if ( spotCell[ s ] < 0 )
			continue;
		std::fill( dist.begin(), dist.end(), INT_MAX );
		Int left = 0;		// the spots' cells not reached yet
		for ( Int t = 0; t < spots; ++t )
			if ( spotCell[ t ] >= 0 && isSpot[ spotCell[ t ] ] == 1 )
			{
				isSpot[ spotCell[ t ] ] = 2;
				++left;
			}
		for ( Int k = 0; k < 4; ++k )
			bucket[ k ].clear();
		dist[ spotCell[ s ] ] = 0;
		bucket[ 0 ].push_back( spotCell[ s ] );
		Int pending = 1;
		for ( Int d = 0; pending > 0 && left > 0; ++d )
		{
			std::vector< Int > &here = bucket[ d & 3 ];
			for ( size_t k = 0; k < here.size() && left > 0; ++k )
			{
				const Int c = here[ k ];
				--pending;
				if ( dist[ c ] != d )
					continue;
				if ( isSpot[ c ] == 2 )
				{
					isSpot[ c ] = 1;
					--left;
				}
				const Int cx = c % across, cy = c / across;
				for ( Int n = 0; n < 8; ++n )
				{
					const Int nx = cx + stepX[ n ], ny = cy + stepY[ n ];
					if ( nx < 0 || ny < 0 || nx >= across || ny >= down || !open[ ny * across + nx ] )
						continue;
					if ( n >= 4 && ( !open[ cy * across + nx ] || !open[ ny * across + cx ] ) )
						continue;
					const Int nd = d + ( n >= 4 ? 3 : 2 );
					if ( nd < dist[ ny * across + nx ] )
					{
						dist[ ny * across + nx ] = nd;
						bucket[ nd & 3 ].push_back( ny * across + nx );
						++pending;
					}
				}
			}
			here.clear();
		}
		for ( Int t = 0; t < spots; ++t )
			if ( spotCell[ t ] >= 0 && dist[ spotCell[ t ] ] != INT_MAX )
				walk[ s * spots + t ] = (Real)dist[ spotCell[ t ] ] * MAP_XY_FACTOR * 0.5f;
		for ( Int t = 0; t < spots; ++t )
			if ( spotCell[ t ] >= 0 )
				isSpot[ spotCell[ t ] ] = 1;
	}
	Int unreached = 0;
	for ( Int a = 0; a < spots; ++a )
		for ( Int b = 0; b < spots; ++b )
		{
			const Real ab = walk[ a * spots + b ], ba = walk[ b * spots + a ];
			if ( a == b )
				theSpotWalk[ a * spots + b ] = 0.0f;
			else if ( ab >= 0.0f && ba >= 0.0f )
				theSpotWalk[ a * spots + b ] = 0.5f * ( ab + ba );
			else
			{
				theSpotWalk[ a * spots + b ] = 4.0f * straight[ a * spots + b ];
				++unreached;
			}
		}
	theSpotWalkFromCells = TRUE;
	DEBUG_LOG(( "FILL IN THE BLANKS: the walks between the %d spots of '%s' from its %d x %d playable cells in %u ms (%d pairs "
		"no walk reaches)\n", spots, md->m_fileName.str(), across, down, Clock_Milliseconds() - began, unreached / 2 ));
}

/// a seat the button places: its slot, its team, its spot
struct FillSeat
{
	Int slot;
	Int team;
	Int spot;
	Bool fixed;		///< on a spot taken by hand
};

/// the walks between teammates, every pair once
static Real fillTeamsCost( const std::vector< FillSeat > &seats )
{
	Real cost = 0.0f;
	for ( size_t a = 0; a < seats.size(); ++a )
		for ( size_t b = a + 1; b < seats.size(); ++b )
			if ( seats[ a ].team >= 0 && seats[ a ].team == seats[ b ].team && seats[ a ].spot >= 0 && seats[ b ].spot >= 0 )
				cost += spotWalk( seats[ a ].spot, seats[ b ].spot );
	return cost;
}

/// a seat's walks to its teammates, were it on this spot
static Real fillSeatCost( const std::vector< FillSeat > &seats, size_t who, Int spot )
{
	Real cost = 0.0f;
	for ( size_t q = 0; q < seats.size(); ++q )
		if ( q != who && seats[ q ].team == seats[ who ].team && seats[ q ].spot >= 0 )
			cost += spotWalk( spot, seats[ q ].spot );
	return cost;
}

/// the teams placed one after another in this order, each grown from the spot that keeps it closest
static void fillFirstFit( std::vector< FillSeat > &seats, const std::vector< Int > &order, std::vector< Bool > &taken )
{
	const Int spots = theSpotWalkSpots;
	for ( size_t o = 0; o < order.size(); ++o )
	{
		const Int team = order[ o ];
		std::vector< size_t > waiting;
		std::vector< Int > placed;
		for ( size_t i = 0; i < seats.size(); ++i )
			if ( seats[ i ].team == team )
			{
				if ( seats[ i ].spot >= 0 )
					placed.push_back( seats[ i ].spot );
				else
					waiting.push_back( i );
			}
		if ( waiting.empty() )
			continue;
		if ( placed.empty() )
		{
			// no spot yet: the free spot this team grows from closest
			Int bestSeed = -1;
			Real bestCost = 0.0f;
			for ( Int seed = 0; seed < spots; ++seed )
			{
				if ( taken[ seed ] )
					continue;
				std::vector< Int > grown( 1, seed );
				std::vector< Bool > used( taken );
				used[ seed ] = TRUE;
				Real cost = 0.0f;
				for ( size_t k = 1; k < waiting.size(); ++k )
				{
					Int pick = -1;
					Real pickCost = 0.0f;
					for ( Int s = 0; s < spots; ++s )
					{
						if ( used[ s ] )
							continue;
						Real c = 0.0f;
						for ( size_t g = 0; g < grown.size(); ++g )
							c += spotWalk( s, grown[ g ] );
						if ( pick < 0 || c < pickCost )
						{
							pick = s;
							pickCost = c;
						}
					}
					if ( pick < 0 )
						break;
					grown.push_back( pick );
					used[ pick ] = TRUE;
					cost += pickCost;
				}
				if ( bestSeed < 0 || cost < bestCost )
				{
					bestSeed = seed;
					bestCost = cost;
				}
			}
			if ( bestSeed < 0 )
				return;		// no spot left
			seats[ waiting[ 0 ] ].spot = bestSeed;
			taken[ bestSeed ] = TRUE;
			placed.push_back( bestSeed );
			waiting.erase( waiting.begin() );
		}
		for ( size_t k = 0; k < waiting.size(); ++k )
		{
			Int pick = -1;
			Real pickCost = 0.0f;
			for ( Int s = 0; s < spots; ++s )
			{
				if ( taken[ s ] )
					continue;
				Real c = 0.0f;
				for ( size_t p = 0; p < placed.size(); ++p )
					c += spotWalk( s, placed[ p ] );
				if ( pick < 0 || c < pickCost )
				{
					pick = s;
					pickCost = c;
				}
			}
			if ( pick < 0 )
				return;
			seats[ waiting[ k ] ].spot = pick;
			taken[ pick ] = TRUE;
			placed.push_back( pick );
		}
	}
}

/// two seats of one team swapped with two seats of another, while that shortens the walks between teammates: a fit
/// where no single swap helps, two teams of four each holding one side of two pairs (the 40-player map's last part:
/// its halves left and right instead of its fours, G49b); one seat's walks to a team are kept per seat, so a swap
/// costs no more than a few sums
static Bool fillSwapTwo( std::vector< FillSeat > &seats )
{
	std::vector< Int > teams;
	for ( size_t i = 0; i < seats.size(); ++i )
		if ( seats[ i ].team >= 0 && std::find( teams.begin(), teams.end(), seats[ i ].team ) == teams.end() )
			teams.push_back( seats[ i ].team );
	Bool better = FALSE;
	for ( size_t ta = 0; ta < teams.size(); ++ta )
		for ( size_t tb = ta + 1; tb < teams.size(); ++tb )
		{
			for ( Int sweep = 0; sweep < 100; ++sweep )
			{
				// each seat's walks to every seat of team A and of team B (its own spot counts nothing)
				std::vector< size_t > seatsA, seatsB;
				std::vector< Real > toA( seats.size(), 0.0f ), toB( seats.size(), 0.0f );
				for ( size_t i = 0; i < seats.size(); ++i )
				{
					if ( seats[ i ].spot < 0 )
						continue;
					if ( !seats[ i ].fixed && seats[ i ].team == teams[ ta ] )
						seatsA.push_back( i );
					else if ( !seats[ i ].fixed && seats[ i ].team == teams[ tb ] )
						seatsB.push_back( i );
				}
				if ( seatsA.size() < 2 || seatsB.size() < 2 )
					break;
				for ( size_t i = 0; i < seats.size(); ++i )
				{
					if ( seats[ i ].spot < 0 || ( seats[ i ].team != teams[ ta ] && seats[ i ].team != teams[ tb ] ) )
						continue;
					for ( size_t q = 0; q < seats.size(); ++q )
					{
						if ( seats[ q ].spot < 0 || q == i )
							continue;
						if ( seats[ q ].team == teams[ ta ] )
							toA[ i ] += spotWalk( seats[ i ].spot, seats[ q ].spot );
						else if ( seats[ q ].team == teams[ tb ] )
							toB[ i ] += spotWalk( seats[ i ].spot, seats[ q ].spot );
					}
				}
				Bool swapped = FALSE;
				for ( size_t i1 = 0; i1 < seatsA.size() && !swapped; ++i1 )
					for ( size_t i2 = i1 + 1; i2 < seatsA.size() && !swapped; ++i2 )
						for ( size_t j1 = 0; j1 < seatsB.size() && !swapped; ++j1 )
							for ( size_t j2 = j1 + 1; j2 < seatsB.size() && !swapped; ++j2 )
							{
								const size_t a1 = seatsA[ i1 ], a2 = seatsA[ i2 ], b1 = seatsB[ j1 ], b2 = seatsB[ j2 ];
								const Int sa1 = seats[ a1 ].spot, sa2 = seats[ a2 ].spot, sb1 = seats[ b1 ].spot, sb2 = seats[ b2 ].spot;
								const Real cross = spotWalk( sb1, sa1 ) + spotWalk( sb1, sa2 ) + spotWalk( sb2, sa1 ) + spotWalk( sb2, sa2 );
								// team A: B's two spots in, its own two out; team B the other way (the walk inside each
								// moved pair is the same before and after, so it drops out)
								const Real change = ( toA[ b1 ] + toA[ b2 ] - cross ) - ( toA[ a1 ] + toA[ a2 ] - 2.0f * spotWalk( sa1, sa2 ) )
									+ ( toB[ a1 ] + toB[ a2 ] - cross ) - ( toB[ b1 ] + toB[ b2 ] - 2.0f * spotWalk( sb1, sb2 ) );
								if ( change < -0.5f )
								{
									seats[ a1 ].spot = sb1;
									seats[ a2 ].spot = sb2;
									seats[ b1 ].spot = sa1;
									seats[ b2 ].spot = sa2;
									swapped = TRUE;
								}
							}
				if ( !swapped )
					break;
				better = TRUE;
			}
		}
	return better;
}

/// seats of two teams swapped, and a seat moved to a free spot, while the walks between teammates get shorter
static void fillImprove( std::vector< FillSeat > &seats, std::vector< Bool > &taken )
{
	const Int spots = theSpotWalkSpots;
	for ( Int pass = 0; pass < 200; ++pass )
	{
		Bool better = FALSE;
		for ( size_t a = 0; a < seats.size(); ++a )
		{
			if ( seats[ a ].fixed || seats[ a ].team < 0 || seats[ a ].spot < 0 )
				continue;
			for ( size_t b = a + 1; b < seats.size(); ++b )
			{
				if ( seats[ b ].fixed || seats[ b ].team < 0 || seats[ b ].spot < 0 || seats[ b ].team == seats[ a ].team )
					continue;
				const Int sa = seats[ a ].spot, sb = seats[ b ].spot;
				const Real change = fillSeatCost( seats, a, sb ) - fillSeatCost( seats, a, sa )
					+ fillSeatCost( seats, b, sa ) - fillSeatCost( seats, b, sb );
				if ( change < -0.5f )
				{
					seats[ a ].spot = sb;
					seats[ b ].spot = sa;
					better = TRUE;
				}
			}
			for ( Int s = 0; s < spots; ++s )
			{
				if ( taken[ s ] )
					continue;
				const Int from = seats[ a ].spot;
				if ( fillSeatCost( seats, a, s ) - fillSeatCost( seats, a, from ) < -0.5f )
				{
					taken[ from ] = FALSE;
					taken[ s ] = TRUE;
					seats[ a ].spot = s;
					better = TRUE;
				}
			}
		}
		if ( !better && fillSwapTwo( seats ) )
			better = TRUE;
		if ( !better )
			break;
	}
}

/// a long search for shorter walks: a seat of one team swapped with a seat of another, or a seat moved to a free
/// spot, taken when it shortens the walks between teammates - and, while the search is young, now and then when it
/// lengthens them a little (simulated annealing), so that a fit stuck where no single swap helps (two teams paired
/// across a mountain, say) still finds its way out; a fixed seed, so the same room gives the same spots
static void fillAnneal( std::vector< FillSeat > &seats, std::vector< Bool > &taken, UnsignedInt seed )
{
	const Int spots = theSpotWalkSpots;
	std::vector< size_t > movers;
	for ( size_t i = 0; i < seats.size(); ++i )
		if ( !seats[ i ].fixed && seats[ i ].team >= 0 && seats[ i ].spot >= 0 )
			movers.push_back( i );
	if ( movers.empty() )
		return;
	Real mean = 0.0f;
	for ( Int a = 0; a < spots; ++a )
		for ( Int b = 0; b < spots; ++b )
			mean += spotWalk( a, b );
	mean /= (Real)max( 1, spots * spots );
	// as long as G48's for a room of 24 or fewer, longer with more seats (a seat's swaps grow with the seats)
	const Int steps = 30000 * max( 1, (Int)( movers.size() * movers.size() ) / ( 24 * 24 ) );
	const Real hot = max( 1.0f, mean ), cold = 1.0f;
	UnsignedInt r = seed ? seed : 1u;
	#define FILL_RANDOM() ( r ^= r << 13, r ^= r >> 17, r ^= r << 5, r )
	Real cost = fillTeamsCost( seats ), bestCost = cost;
	std::vector< FillSeat > best( seats );
	std::vector< Bool > bestTaken( taken );
	for ( Int step = 0; step < steps; ++step )
	{
		const Real heat = hot * (Real)pow( (double)( cold / hot ), (double)step / (double)steps );
		const size_t a = movers[ FILL_RANDOM() % movers.size() ];
		if ( FILL_RANDOM() & 1 )
		{
			// a seat of another team: swapped
			const size_t b = movers[ FILL_RANDOM() % movers.size() ];
			if ( seats[ b ].team == seats[ a ].team )
				continue;
			const Int sa = seats[ a ].spot, sb = seats[ b ].spot;
			const Real change = fillSeatCost( seats, a, sb ) - fillSeatCost( seats, a, sa )
				+ fillSeatCost( seats, b, sa ) - fillSeatCost( seats, b, sb );
			if ( change < 0.0f || (Real)( FILL_RANDOM() % 1000000u ) < 1000000.0f * (Real)exp( -change / heat ) )
			{
				seats[ a ].spot = sb;
				seats[ b ].spot = sa;
				cost += change;
			}
		}
		else
		{
			// a free spot: moved there
			const Int s = (Int)( FILL_RANDOM() % (UnsignedInt)spots );
			if ( taken[ s ] )
				continue;
			const Int from = seats[ a ].spot;
			const Real change = fillSeatCost( seats, a, s ) - fillSeatCost( seats, a, from );
			if ( change < 0.0f || (Real)( FILL_RANDOM() % 1000000u ) < 1000000.0f * (Real)exp( -change / heat ) )
			{
				taken[ from ] = FALSE;
				taken[ s ] = TRUE;
				seats[ a ].spot = s;
				cost += change;
			}
		}
		if ( cost < bestCost - 0.5f )
		{
			bestCost = cost;
			best = seats;
			bestTaken = taken;
		}
	}
	#undef FILL_RANDOM
	seats = best;
	taken = bestTaken;
}

/// the button: the seats with no spot (and those the button placed last time) placed, the rest as they are
static void fillInTheBlanks( void )
{
	if ( !mayChangeSeats() || TheMapCache == NULL )
		return;
	GameInfo *game = roomGame();
	const MapMetaData *md = TheMapCache->findMap( game->getMap() );
	if ( md == NULL )
		return;
	const Int spots = min( md->m_numPlayers, (Int)MAX_GAME_SLOTS );
	if ( spots <= 0 )
		return;
	if ( !theFillBlanksSpotsReset )
		fillBlanksForget();
	makeSpotWalks( md, spots );
	const Bool sameMap = theFillBlanksMap == md->m_fileName;

	std::vector< FillSeat > seats;
	std::vector< Bool > taken( spots, FALSE );
	Int movable = 0;
	for ( Int i = 0; i < game->getSlotCount() && i < MAX_GAME_SLOTS; ++i )
	{
		GameSlot *slot = game->getSlot( i );
		if ( !seatPlays( slot ) )
		{
			theFillBlanksSpot[ i ] = -1;
			continue;
		}
		Int spot = slot->getStartPos();
		if ( spot >= spots )
			spot = -1;
		const Bool mine = sameMap && spot >= 0 && theFillBlanksSpot[ i ] == spot;
		FillSeat seat;
		seat.slot = i;
		seat.team = slot->getTeamNumber();
		seat.fixed = spot >= 0 && !mine;
		seat.spot = seat.fixed ? spot : -1;
		if ( seat.fixed )
			taken[ spot ] = TRUE;
		else
			++movable;
		theFillBlanksSpot[ i ] = -1;
		seats.push_back( seat );
	}
	if ( movable == 0 )
	{
		DEBUG_LOG(( "FILL IN THE BLANKS: every player has a spot already\n" ));
		return;
	}

	// the teams: those with seats on spots first, then the bigger first, then in number
	std::vector< Int > teams;
	for ( size_t i = 0; i < seats.size(); ++i )
		if ( seats[ i ].team >= 0 && std::find( teams.begin(), teams.end(), seats[ i ].team ) == teams.end() )
			teams.push_back( seats[ i ].team );
	struct TeamRank { Int team, fixedCount, size; };
	std::vector< TeamRank > ranks;
	for ( size_t t = 0; t < teams.size(); ++t )
	{
		TeamRank r = { teams[ t ], 0, 0 };
		for ( size_t i = 0; i < seats.size(); ++i )
			if ( seats[ i ].team == teams[ t ] )
			{
				++r.size;
				if ( seats[ i ].fixed )
					++r.fixedCount;
			}
		ranks.push_back( r );
	}
	for ( size_t a = 0; a < ranks.size(); ++a )
		for ( size_t b = a + 1; b < ranks.size(); ++b )
		{
			const TeamRank &x = ranks[ a ], &y = ranks[ b ];
			const Bool before = y.fixedCount != x.fixedCount ? y.fixedCount > x.fixedCount
				: ( y.size != x.size ? y.size > x.size : y.team < x.team );
			if ( before )
				std::swap( ranks[ a ], ranks[ b ] );
		}
	std::vector< Int > order;
	Int firstFree = 0;
	for ( size_t t = 0; t < ranks.size(); ++t )
	{
		order.push_back( ranks[ t ].team );
		if ( ranks[ t ].fixedCount > 0 )
			firstFree = (Int)t + 1;
	}

	// a few first fits - the order above, then the teams without a seat on a spot in other orders - each
	// improved, searched long (fillAnneal) and improved again; the one with the shortest walks between teammates kept
	std::vector< FillSeat > best;
	std::vector< Bool > bestTaken;
	Real bestCost = 0.0f;
	UnsignedInt mix = 12345u;
	for ( Int attempt = 0; attempt < 4; ++attempt )
	{
		std::vector< Int > tryOrder( order );
		if ( attempt > 0 )
			for ( Int k = (Int)tryOrder.size() - 1; k > firstFree; --k )
			{
				mix = mix * 1103515245u + 12345u;
				const Int j = firstFree + (Int)( ( mix >> 16 ) % (UnsignedInt)( k - firstFree + 1 ) );
				std::swap( tryOrder[ k ], tryOrder[ j ] );
			}
		std::vector< FillSeat > trySeats( seats );
		std::vector< Bool > tryTaken( taken );
		fillFirstFit( trySeats, tryOrder, tryTaken );
		fillImprove( trySeats, tryTaken );
		fillAnneal( trySeats, tryTaken, 2654435761u * (UnsignedInt)( attempt + 1 ) );
		fillImprove( trySeats, tryTaken );
		const Real cost = fillTeamsCost( trySeats );
		if ( best.empty() || cost < bestCost - 0.5f )
		{
			best = trySeats;
			bestTaken = tryTaken;
			bestCost = cost;
		}
	}
	seats = best;
	taken = bestTaken;

	// a player on no team: the free spot farthest from everyone placed
	for ( size_t i = 0; i < seats.size(); ++i )
	{
		if ( seats[ i ].team >= 0 || seats[ i ].spot >= 0 )
			continue;
		Int pick = -1;
		Real pickNearest = -1.0f;
		for ( Int s = 0; s < spots; ++s )
		{
			if ( taken[ s ] )
				continue;
			Real nearest = 1.0e30f;
			for ( size_t q = 0; q < seats.size(); ++q )
				if ( seats[ q ].spot >= 0 )
					nearest = min( nearest, spotWalk( s, seats[ q ].spot ) );
			if ( nearest > pickNearest + 0.5f )
			{
				pick = s;
				pickNearest = nearest;
			}
		}
		if ( pick < 0 )
			break;
		seats[ i ].spot = pick;
		taken[ pick ] = TRUE;
	}

	keepSeats();
	Int placed = 0, left = 0;
	for ( size_t i = 0; i < seats.size(); ++i )
	{
		if ( seats[ i ].fixed )
			continue;
		GameSlot *slot = game->getSlot( seats[ i ].slot );
		slot->setStartPos( seats[ i ].spot );
		if ( seats[ i ].spot >= 0 )
		{
			theFillBlanksSpot[ seats[ i ].slot ] = seats[ i ].spot;
			++placed;
		}
		else
			++left;
	}
	theFillBlanksMap = md->m_fileName;
	DEBUG_LOG(( "FILL IN THE BLANKS: '%s', %d spots (walks %s): %d players placed, %d with no spot left; the walks between "
		"teammates %.0f in all\n", md->m_fileName.str(), spots, theSpotWalkFromCells ? "from the map's cells" : "straight lines",
		placed, left, fillTeamsCost( seats ) ));
	for ( size_t t = 0; t < order.size(); ++t )
	{
		AsciiString line, part;
		line.format( "FILL IN THE BLANKS:   team %d on spots", order[ t ] + 1 );
		for ( Int s = 0; s < spots; ++s )
			for ( size_t i = 0; i < seats.size(); ++i )
				if ( seats[ i ].team == order[ t ] && seats[ i ].spot == s )
				{
					part.format( " %d%s", s + 1, seats[ i ].fixed ? "*" : "" );
					line.concat( part );
				}
		DEBUG_LOG(( "%s\n", line.str() ));
	}
	for ( size_t i = 0; i < seats.size(); ++i )
		if ( seats[ i ].team < 0 )
			DEBUG_LOG(( "FILL IN THE BLANKS:   seat %d (no team) on spot %d\n", seats[ i ].slot + 1, seats[ i ].spot + 1 ));
	if ( !tellRoom() )
		fillBlanksForget();
}

static void populateRoomChoices( void )
{
	theRoomChoicesQuiet = TRUE;
	if ( theFillSeatsBox )
	{
		static const SlotState fills[] = { SLOT_OPEN, SLOT_CLOSED, SLOT_EASY_AI, SLOT_MED_AI, SLOT_BRUTAL_AI };
		// the list long enough first, then emptied: the order InitHandicapComboBoxes fills the box it is cloned from in
		makeRoomForEntries( theFillSeatsBox, 1 + (Int)ARRAY_SIZE( fills ) );
		GadgetComboBoxReset( theFillSeatsBox );
		const Color color = theFillSeatsBox->winGetEnabledTextColor();
		Int index = GadgetComboBoxAddEntry( theFillSeatsBox, TheGameText->fetch( "GUI:FillAllSeats" ), color );
		GadgetComboBoxSetItemData( theFillSeatsBox, index, (void *)(intptr_t)-1 );
		for ( Int i = 0; i < (Int)ARRAY_SIZE( fills ); ++i )
		{
			index = GadgetComboBoxAddEntry( theFillSeatsBox, SlotStateName( fills[ i ] ), color );
			GadgetComboBoxSetItemData( theFillSeatsBox, index, (void *)(intptr_t)fills[ i ] );
		}
		GadgetComboBoxSetSelectedPos( theFillSeatsBox, 0, TRUE );
	}
	if ( theSeatColumnsBox )
	{
		const Int most = mostSeatColumns();
		makeRoomForEntries( theSeatColumnsBox, most );
		GadgetComboBoxReset( theSeatColumnsBox );
		const Color color = theSeatColumnsBox->winGetEnabledTextColor();
		Int index = GadgetComboBoxAddEntry( theSeatColumnsBox, TheGameText->fetch( "GUI:SeatColumnsAuto" ), color );
		GadgetComboBoxSetItemData( theSeatColumnsBox, index, (void *)(intptr_t)0 );
		Int selected = 0;
		for ( Int columns = 2; columns <= most; ++columns )
		{
			UnicodeString label;
			label.format( TheGameText->fetch( "GUI:SeatColumnsCount" ), columns );
			index = GadgetComboBoxAddEntry( theSeatColumnsBox, label, color );
			GadgetComboBoxSetItemData( theSeatColumnsBox, index, (void *)(intptr_t)columns );
			if ( columns == theSeatColumnsChoice )
				selected = index;
		}
		GadgetComboBoxSetSelectedPos( theSeatColumnsBox, selected, TRUE );
	}
	populateGameModeBox();			// (G26)
	populateComputerLevelBox();
	theRoomChoicesQuiet = FALSE;
}

static void handleFillSeatsSelection( void )
{
	if ( theRoomChoicesQuiet )
		return;
	Int pos = -1;
	GadgetComboBoxGetSelectedPos( theFillSeatsBox, &pos );
	const Int choice = pos >= 0 ? (Int)(intptr_t)GadgetComboBoxGetItemData( theFillSeatsBox, pos ) : -1;
	if ( choice < 0 )
		return;
	// back to its title, quietly: that selection comes back here too
	theRoomChoicesQuiet = TRUE;
	GadgetComboBoxSetSelectedPos( theFillSeatsBox, 0, TRUE );
	theRoomChoicesQuiet = FALSE;
	if ( !mayChangeSeats() )
		return;
	GameInfo *game = roomGame();
	const SlotState state = (SlotState)choice;
	// the map's seats; the player's own, the first, stays his, and so does (G560) every other person's
	const MapMetaData *md = TheMapCache ? TheMapCache->findMap( game->getMap() ) : NULL;
	const Int seats = min( md ? md->m_numPlayers : (Int)MAX_SLOTS, min( game->getSlotCount(), theSeatWindows ) );
	keepSeats();
	Int changed = 0;
	for ( Int i = 1; i < seats; ++i )
	{
		GameSlot *slot = game->getSlot( i );
		if ( slot == NULL || slot->isHuman() )
			continue;
		const SlotState wanted = state == SLOT_OPEN && i >= theRoom->openSeats ? SLOT_CLOSED : state;
		if ( slot->getState() != wanted )
		{
			slot->setState( wanted );
			++changed;
		}
	}
	DEBUG_LOG(( "%s: seats 2 to %d filled with seat state %d, %d of them changed\n", theRoom->log, seats, (Int)state, changed ));
	if ( changed > 0 )
	{
		modeFollowsPlayers();
		tellRoom();
	}
}

static void handleSeatColumnsSelection( void )
{
	if ( theRoomChoicesQuiet )
		return;
	Int pos = -1;
	GadgetComboBoxGetSelectedPos( theSeatColumnsBox, &pos );
	theSeatColumnsChoice = pos >= 0 ? (Int)(intptr_t)GadgetComboBoxGetItemData( theSeatColumnsBox, pos ) : 0;
	writeRoomChoice( SEAT_COLUMNS_KEY, theSeatColumnsChoice );
	closeSeatLists();
	layoutSeats( TRUE );
}

/// every seat window's place in the layout, before anything moves; a layout without the seats past eight,
/// or without the panel, keeps the table and nothing else here runs
/// (G24) "61:4", the room's test of the way back with the old way: its windows are not put home
static Bool theRoomOldWayBack = FALSE;
/// (G560) the choices answer: -1 not said yet, 0 a guest's, 1 the player's own
static Int theChoicesOn = -1;

/** (G24: after a 16-player skirmish the room showed only a few of its seats, and nothing could be
	* picked) Every window the room moves, back where the layout put it.  A match's start hides the
	* shell and leaves the room's layout standing, and coming back from the match sets the room up again over the
	* same windows: initSeatGrid then took its homes from where the last layout had left them and widened the
	* room again from the widened place.  With the cards in five columns the panel grew past both edges of the
	* screen, Back and the map column and Start with it, and only some of the seats were left in view - after
	* every match a little further. */
static void putRoomHome( void )
{
	placeHome( thePanelHome, TRUE );
	placeHome( theRulerHome, TRUE );
	placeHome( theRuleHome, TRUE );
	placeHome( theVeilHome, TRUE );
	for ( Int h = 0; h < SEAT_HEADING_COUNT; ++h )
		placeHome( theHeadingHome[ h ], TRUE );
	for ( size_t m = 0; m < theMapColumnHome.size(); ++m )
		placeHome( theMapColumnHome[ m ], TRUE );
	for ( Int i = 0; i < theSeatWindows && i < MAX_GAME_SLOTS; ++i )
		for ( Int kind = 0; kind < SEAT_KIND_COUNT; ++kind )
			placeHome( theSeatHome[ i ][ kind ], TRUE );
	placeHome( theFillSeatsHome, TRUE );
	placeHome( theSeatColumnsHome, TRUE );
	placeHome( theGameModeHome, TRUE );			// (G26)
	placeHome( theComputerLevelHome, TRUE );
	placeHome( theFillBlanksHome, TRUE );			// (G560)
	placeHome( theChatHome, TRUE );
	placeHome( theChatEntryHome, TRUE );
	placeHome( theChatButtonHome, TRUE );
}

void SeatGrid_open( const SeatGridRoom &room, const SeatGridBoxes &boxes )
{
	// (G24) set up again with no shutdown between (the same windows, still where the last layout put them):
	// home first, so the homes below are the layout's own
	if ( theGridReady && theRoom == &room && !theRoomOldWayBack )
		putRoomHome();
	theRoom = &room;
	theSeatWindows = boxes.seats;
	theSeatPersona = boxes.persona;
	theGridLocked = FALSE;
	theChoicesOn = -1;
	theGridReady = FALSE;
	theGridShown = FALSE;
	theGridColumns = 0;
	theSeatScroll = NULL;
	theFirstRow = theMaxFirstRow = theRows = theRowsInView = 0;
	theThumbGrab = -1;
	theMapColumnHome.clear();
	memset( theGridKey, 0xFF, sizeof( theGridKey ) );
	memset( &theGridScreenBox, 0, sizeof( theGridScreenBox ) );

	theFillBlanksButtonID = NAMEKEY_INVALID;
	GameWindow *panel = roomWindow( theRoom->panel );
	if ( !panel || theSeatWindows <= MAX_SLOTS )
	{
		DEBUG_LOG(( "%s: %s has %d seats: EA's table for every map, and none of the choices over the seats\n", theRoom->log, theRoom->layout, theSeatWindows ));
		return;
	}
	keepHome( thePanelHome, panel );
	theGridScale = thePanelHome.size.y > 0 ? (Real)thePanelHome.size.y / (Real)GRID_FRAME_HEIGHT : 1.0f;
	keepHome( theRulerHome, roomWindow( "RulerFrame" ) );
	keepHome( theRuleHome, roomWindow( theRoom->rule ) );
	keepHome( theVeilHome, roomWindow( "RecordVeil" ) );
	keepHome( theChatHome, theRoom->chat != NULL ? roomWindow( theRoom->chat ) : NULL );
	keepHome( theChatEntryHome, theRoom->chatEntry != NULL ? roomWindow( theRoom->chatEntry ) : NULL );
	keepHome( theChatButtonHome, theRoom->chatButton != NULL ? roomWindow( theRoom->chatButton ) : NULL );
	for ( Int h = 0; h < SEAT_HEADING_COUNT; ++h )
		keepHome( theHeadingHome[ h ], roomWindow( theSeatHeadingNames[ h ] ) );
	// the map column moves right as the room widens: the panel's children that start past the seats
	GameWindow *scroll = roomWindow( "SeatScroll" );
	const Int mapColumn = gridPixels( GRID_MAP_COLUMN - GRID_FRAME_LEFT );
	for ( GameWindow *child = panel->winGetChild(); child; child = child->winGetNext() )
	{
		HomeRect home;
		keepHome( home, child );
		if ( home.pos.x >= mapColumn && home.window != theVeilHome.window && home.window != scroll )
			theMapColumnHome.push_back( home );
	}

	for ( Int i = 0; i < theSeatWindows; ++i )
	{
		keepHome( theSeatHome[ i ][ SEAT_CARD ], roomWindow( "SeatCard", i ) );
		keepHome( theSeatHome[ i ][ SEAT_BAR ], roomWindow( "SeatBar", i ) );
		keepHome( theSeatHome[ i ][ SEAT_SWATCH ], roomWindow( "SeatSwatch", i ) );
		keepHome( theSeatHome[ i ][ SEAT_TEAM_SWATCH ], roomWindow( "SeatTeam", i ) );
		keepHome( theSeatHome[ i ][ SEAT_PLAYER ], boxes.player[ i ] );
		keepHome( theSeatHome[ i ][ SEAT_PERSONA ], boxes.persona[ i ] );
		keepHome( theSeatHome[ i ][ SEAT_ARMY ], boxes.army[ i ] );
		keepHome( theSeatHome[ i ][ SEAT_COLOR ], boxes.color[ i ] );
		keepHome( theSeatHome[ i ][ SEAT_TEAM ], boxes.team[ i ] );
		keepHome( theSeatHome[ i ][ SEAT_HANDICAP ], boxes.handicap[ i ] );
		for ( Int kind = SEAT_PLAYER; kind < SEAT_KIND_COUNT; ++kind )
		{
			GameWindow *window = theSeatHome[ i ][ kind ].window;
			if ( !window || !BitTest( window->winGetStyle(), GWS_COMBO_BOX ) )
				continue;
			// a box already wrapped (the room set up again over the same windows) keeps what it had
			if ( window->winGetInputFunc() != seatComboInput )
				theSeatComboInput[ i ][ kind ] = window->winGetInputFunc();
			window->winSetInputFunc( seatComboInput );
		}
	}

	theSeatScroll = scroll;
	if ( theSeatScroll )
	{
		theSeatScroll->winSetDrawFunc( drawSeatScroll );
		theSeatScroll->winSetInputFunc( seatScrollInput );
	}

	// the cards draw their seats' numbers over the layout's own fill (a card set up again keeps the fill it had)
	for ( Int i = 0; i < theSeatWindows; ++i )
	{
		GameWindow *card = theSeatHome[ i ][ SEAT_CARD ].window;
		if ( !card )
			continue;
		if ( card->winGetDrawFunc() != drawSeatCard )
			theSeatCardDraw = card->winGetDrawFunc();
		card->winSetDrawFunc( drawSeatCard );
		card->winSetUserData( (void *)(intptr_t)( i + 1 ) );
		// (G26) a click on the seat's number changes the seat (seatCardInput passes every other click on)
		card->winClearStatus( WIN_STATUS_NO_INPUT );
		card->winSetInputFunc( seatCardInput );
	}
	// (G26) the bands behind the rows, over the panel's own draw (a panel set up again keeps the draw it had)
	if ( panel->winGetDrawFunc() != drawRoomPanel )
		theRoomPanelDraw = panel->winGetDrawFunc();
	panel->winSetDrawFunc( drawRoomPanel );
	theNumberPressed = -1;

	theFillSeatsBox = roomWindow( "ComboBoxFillSeats" );
	theSeatColumnsBox = roomWindow( "ComboBoxSeatColumns" );
	theFillSeatsBoxID = theFillSeatsBox ? (NameKeyType)theFillSeatsBox->winGetWindowId() : NAMEKEY_INVALID;
	theSeatColumnsBoxID = theSeatColumnsBox ? (NameKeyType)theSeatColumnsBox->winGetWindowId() : NAMEKEY_INVALID;
	keepHome( theFillSeatsHome, theFillSeatsBox );
	keepHome( theSeatColumnsHome, theSeatColumnsBox );
	// (G26) Mode and Computers
	theGameModeBox = roomWindow( "ComboBoxGameMode" );
	theComputerLevelBox = roomWindow( "ComboBoxComputerLevel" );
	theGameModeBoxID = theGameModeBox ? (NameKeyType)theGameModeBox->winGetWindowId() : NAMEKEY_INVALID;
	theComputerLevelBoxID = theComputerLevelBox ? (NameKeyType)theComputerLevelBox->winGetWindowId() : NAMEKEY_INVALID;
	keepHome( theGameModeHome, theGameModeBox );
	keepHome( theComputerLevelHome, theComputerLevelBox );
	GameWindow *blanks = roomWindow( "ButtonFillBlanks" );		// (G48)
	theFillBlanksButtonID = blanks ? (NameKeyType)blanks->winGetWindowId() : NAMEKEY_INVALID;
	keepHome( theFillBlanksHome, blanks );
	{
		UserPreferences prefs;
		prefs.load( theRoom->preferences );
		theSeatColumnsChoice = prefs.getInt( SEAT_COLUMNS_KEY, 0 );
		const Int level = prefs.getInt( SEAT_COMPUTER_LEVEL_KEY, (Int)SLOT_BRUTAL_AI );
		theComputerLevel = ( level == (Int)SLOT_EASY_AI || level == (Int)SLOT_MED_AI ) ? (SlotState)level : SLOT_BRUTAL_AI;
		theGameModeAsked = prefs.getInt( SEAT_GAME_MODE_KEY, GAME_MODE_FREE );
	}
	// the seats' teams are read once they are in (followSeatsForMode): until then the list says free for all
	theGameMode = GAME_MODE_FREE;
	theGameModeToRead = TRUE;
	theGameModeStale = TRUE;
	theGameModePlayers = -1;
	populateRoomChoices();
	theGridReady = TRUE;
}

static void layoutSeats( Bool force )
{
	const GameInfo *game = roomGame();
	if ( !theGridReady || game == NULL )
		return;

	// the map's seats, at least eight, and any seat past them still taken
	Int shown = MAX_SLOTS;
	const MapMetaData *md = TheMapCache ? TheMapCache->findMap( game->getMap() ) : NULL;
	if ( md && md->m_isMultiplayer && md->m_numPlayers > shown )
		shown = md->m_numPlayers;
	for ( Int i = shown; i < game->getSlotCount(); ++i )
	{
		const GameSlot *slot = game->getConstSlot( i );
		if ( slot && slot->isOccupied() )
			shown = i + 1;
	}
	shown = min( shown, theSeatWindows );
	const Bool grid = shown > MAX_SLOTS;

	const Int width = (Int)TheDisplay->getWidth();
	const Int height = (Int)TheDisplay->getHeight();
	const Real aspect = (Real)width / (Real)max( 1, height );
	Int columns = !grid ? 0 : ( aspect >= 4.5f ? 4 : ( aspect >= 2.9f ? 3 : 2 ) );
	if ( grid && theSeatColumnsChoice >= 2 )
		columns = theSeatColumnsChoice;
	if ( grid )
		columns = min( columns, mostSeatColumns() );
	if ( grid && theTestColumns > 0 )
		columns = theTestColumns;
	const Int rowsInView = ( theRoom->bottom - GRID_TOP + CARD_ROW_GAP ) / CARD_PITCH;
	theRows = grid ? ( shown + columns - 1 ) / columns : 0;
	theRowsInView = min( theRows, rowsInView );
	theMaxFirstRow = max( 0, theRows - rowsInView );
	theFirstRow = max( 0, min( theFirstRow, theMaxFirstRow ) );

	theGridColumns = grid ? columns : 0;		// (G26) for the bands and the numbers' clicks
	theGridShownSeats = shown;
	const Int key[ 7 ] = { grid, columns, shown, theFirstRow, width, height, theMaxFirstRow };
	if ( !force && memcmp( key, theGridKey, sizeof( key ) ) == 0 )
		return;
	memcpy( theGridKey, key, sizeof( key ) );
	theGridShown = grid;

	// the room: as wide as the columns need, about its middle, the map column moved out with its edge
	const Int widen = grid ? ( columns - 2 ) * ( CARD_WIDTH + CARD_GAP ) : 0;
	const Int half = gridPixels( widen / 2 );
	const Int full = gridPixels( widen );
	placeAt( thePanelHome.window, thePanelHome.pos.x - half, thePanelHome.pos.y );
	sizeTo( thePanelHome.window, thePanelHome.size.x + full, thePanelHome.size.y );
	if ( theRulerHome.window )
	{
		placeAt( theRulerHome.window, theRulerHome.pos.x - half, theRulerHome.pos.y );
		sizeTo( theRulerHome.window, theRulerHome.size.x + full, theRulerHome.size.y );
	}
	sizeTo( theRuleHome.window, theRuleHome.size.x + full, theRuleHome.size.y );
	sizeTo( theVeilHome.window, theVeilHome.size.x + full, theVeilHome.size.y );
	for ( size_t m = 0; m < theMapColumnHome.size(); ++m )
		placeAt( theMapColumnHome[ m ].window, theMapColumnHome[ m ].pos.x + full, theMapColumnHome[ m ].pos.y );

	for ( Int h = 0; h < SEAT_HEADING_COUNT; ++h )
	{
		if ( grid )
			placeAway( theHeadingHome[ h ] );
		else
			placeHome( theHeadingHome[ h ], FALSE );
	}

	for ( Int i = 0; i < theSeatWindows; ++i )
	{
		HomeRect *home = theSeatHome[ i ];
		if ( !grid )
		{
			for ( Int kind = 0; kind < SEAT_KIND_COUNT; ++kind )
			{
				if ( i < MAX_SLOTS )
					placeHome( home[ kind ], kind != SEAT_PLAYER );
				else
					placeAway( home[ kind ] );
			}
			continue;
		}
		const Int row = i / columns - theFirstRow;
		if ( i >= shown || row < 0 || row >= rowsInView )
		{
			for ( Int kind = 0; kind < SEAT_KIND_COUNT; ++kind )
				placeAway( home[ kind ] );
			continue;
		}
		const Int left = GRID_LEFT + ( i % columns ) * ( CARD_WIDTH + CARD_GAP );
		const Int top = GRID_TOP + row * CARD_PITCH;
		const Int inner = left + CARD_INSET;
		const Int line1 = top + CARD_PAD;
		const Int line2 = line1 + CARD_LINE + CARD_PAD;
		const Int swatchDrop = ( CARD_LINE - CARD_SWATCH ) / 2;
		// the controls stop short of the seat's number, which drawSeatCard puts at the card's right end
		const Int right = left + CARD_WIDTH - CARD_PAD - CARD_NUMBER - CARD_CONTROL_GAP;
		placeOnGrid( home[ SEAT_CARD ].window, left, top, CARD_WIDTH, CARD_HEIGHT, TRUE );
		placeOnGrid( home[ SEAT_BAR ].window, left, top, CARD_BAR, CARD_HEIGHT, TRUE );
		// the player, the personality beside it on a computer's seat, the colour
		placeOnGrid( home[ SEAT_PLAYER ].window, inner, line1, 0, 0, FALSE );
		const Int persona = inner + CARD_PLAYER + CARD_CONTROL_GAP;
		placeOnGrid( home[ SEAT_PERSONA ].window, persona, line1, CARD_PERSONA, CARD_LINE, TRUE );
		const Int swatch = persona + CARD_PERSONA + CARD_CONTROL_GAP;
		placeOnGrid( home[ SEAT_SWATCH ].window, swatch, line1 + swatchDrop, CARD_SWATCH, CARD_SWATCH, TRUE );
		const Int color = swatch + CARD_SWATCH + CARD_SWATCH_GAP;
		placeOnGrid( home[ SEAT_COLOR ].window, color, line1, right - color, CARD_LINE, TRUE );
		// the army takes what the team and the handicap leave
		const Int handicap = right - CARD_HANDICAP;
		const Int team = handicap - CARD_CONTROL_GAP - CARD_TEAM;
		const Int teamSwatch = team - CARD_SWATCH_GAP - CARD_SWATCH;
		placeOnGrid( home[ SEAT_ARMY ].window, inner, line2, teamSwatch - CARD_CONTROL_GAP - inner, CARD_LINE, TRUE );
		placeOnGrid( home[ SEAT_TEAM_SWATCH ].window, teamSwatch, line2 + swatchDrop, CARD_SWATCH, CARD_SWATCH, TRUE );
		placeOnGrid( home[ SEAT_TEAM ].window, team, line2, CARD_TEAM, CARD_LINE, TRUE );
		placeOnGrid( home[ SEAT_HANDICAP ].window, handicap, line2, CARD_HANDICAP, CARD_LINE, TRUE );
	}

	// the scroll bar in the gap between the seats and the map column, as tall as the rows in view
	const Int seatsRight = GRID_RIGHT + widen;
	const Int viewBottom = GRID_TOP + max( 1, theRowsInView ) * CARD_PITCH - CARD_ROW_GAP;
	if ( theSeatScroll )
	{
		if ( grid && theMaxFirstRow > 0 )
			placeOnGrid( theSeatScroll, seatsRight + SCROLL_GAP, GRID_TOP, SCROLL_WIDTH, viewBottom - GRID_TOP, TRUE );
		else
			placeAt( theSeatScroll, 0, 4 * height );
	}
	// (G560) the chat takes what the cards leave of its place, as wide as they are, its last line in view
	if ( theChatHome.window )
	{
		const Int chatTop = viewBottom + CHAT_GAP;
		Int oldWidth, oldHeight, newWidth, newHeight;
		theChatHome.window->winGetSize( &oldWidth, &oldHeight );
		if ( grid )
			placeOnGrid( theChatHome.window, GRID_LEFT, chatTop, seatsRight - GRID_LEFT, CHAT_BOTTOM - chatTop, TRUE );
		else
			placeHome( theChatHome, TRUE );
		theChatHome.window->winGetSize( &newWidth, &newHeight );
		const Int lines = GadgetListBoxGetNumEntries( theChatHome.window );
		if ( lines > 0 && ( newWidth != oldWidth || newHeight != oldHeight ) )
		{
			GadgetListBoxSetTopVisibleEntry( theChatHome.window, 0 );
			if ( GadgetListBoxGetBottomVisibleEntry( theChatHome.window ) < lines - 1 )
				GadgetListBoxSetBottomVisibleEntry( theChatHome.window, lines - 1 );
		}
		sizeTo( theChatEntryHome.window, theChatEntryHome.size.x + full, theChatEntryHome.size.y );
		placeAt( theChatButtonHome.window, theChatButtonHome.pos.x + full, theChatButtonHome.pos.y );
	}
	// a room whose choices belong to the cards has none of them over EA's table
	if ( !grid && !theRoom->choicesOverTable )
	{
		const HomeRect *const choices[] = { &theFillSeatsHome, &theSeatColumnsHome, &theGameModeHome, &theComputerLevelHome };
		for ( Int c = 0; c < (Int)ARRAY_SIZE( choices ); ++c )
		{
			GadgetComboBoxHideList( choices[ c ]->window );
			placeAway( *choices[ c ] );
		}
		placeAway( theFillBlanksHome );
		UpdateAIPersonaComboBoxes( roomGame(), theSeatPersona );
		return;
	}
	// the room's choices at the right of its header, over the seats' right edge; Columns only with the cards
	placeOnGrid( theFillSeatsBox, seatsRight - FILL_BOX_WIDTH, CHOICE_TOP, FILL_BOX_WIDTH, CARD_LINE, TRUE );
	Int choicesLeft = seatsRight - FILL_BOX_WIDTH;
	if ( grid )
	{
		choicesLeft -= CHOICE_GAP + COLUMNS_BOX_WIDTH;
		placeOnGrid( theSeatColumnsBox, choicesLeft, CHOICE_TOP, COLUMNS_BOX_WIDTH, CARD_LINE, TRUE );
	}
	else if ( theSeatColumnsBox )
	{
		GadgetComboBoxHideList( theSeatColumnsBox );
		placeAway( theSeatColumnsHome );
	}
	// (G26) Computers and Mode to their left, with the cards or EA's table
	choicesLeft -= CHOICE_GAP + LEVEL_BOX_WIDTH;
	placeOnGrid( theComputerLevelBox, choicesLeft, CHOICE_TOP, LEVEL_BOX_WIDTH, CARD_LINE, TRUE );
	choicesLeft -= CHOICE_GAP + MODE_BOX_WIDTH;
	placeOnGrid( theGameModeBox, choicesLeft, CHOICE_TOP, MODE_BOX_WIDTH, CARD_LINE, TRUE );
	// a player box beside a personality is as wide as where the personality now stands leaves it
	UpdateAIPersonaComboBoxes( roomGame(), theSeatPersona );

	Int panelX, panelY;
	thePanelHome.window->winGetScreenPosition( &panelX, &panelY );
	theGridScreenBox.lo.x = panelX + gridPixels( GRID_LEFT - GRID_FRAME_LEFT );
	theGridScreenBox.lo.y = panelY + gridPixels( GRID_TOP - GRID_FRAME_TOP );
	theGridScreenBox.hi.x = panelX + gridPixels( seatsRight + SCROLL_GAP + SCROLL_WIDTH - GRID_FRAME_LEFT );
	theGridScreenBox.hi.y = panelY + gridPixels( viewBottom - GRID_FRAME_TOP );
}

// ------------------------------------------------------------------------------------------------
// What the rooms call
// ------------------------------------------------------------------------------------------------

/// (G560) a guest sees the host's choices and cannot touch them; how many columns he looks at is his own business
static void enableChoices( void )
{
	const Int on = mayChangeSeats() ? 1 : 0;
	if ( on == theChoicesOn )
		return;
	theChoicesOn = on;
	GameWindow *const choices[] = { theFillSeatsBox, theGameModeBox, theComputerLevelBox, theFillBlanksHome.window };
	for ( Int c = 0; c < (Int)ARRAY_SIZE( choices ); ++c )
		if ( choices[ c ] )
			choices[ c ]->winEnable( on != 0 );
	if ( theSeatColumnsBox )
		theSeatColumnsBox->winEnable( !theGridLocked );
}

void SeatGrid_close( Bool putHome )
{
	if ( putHome && theGridReady && !theRoomOldWayBack )
		putRoomHome();
	theGridReady = FALSE;	// its windows go with the layout
	theGridShown = FALSE;
	theFillSeatsBox = theSeatColumnsBox = NULL;
	theFillSeatsBoxID = theSeatColumnsBoxID = NAMEKEY_INVALID;
	theGameModeBox = theComputerLevelBox = NULL;		// (G26)
	theGameModeBoxID = theComputerLevelBoxID = NAMEKEY_INVALID;
	theFillBlanksButtonID = NAMEKEY_INVALID;
	theNumberPressed = -1;
	for ( Int i = 0; i < MAX_GAME_SLOTS; ++i )
	{
		if ( theSeatNumberText[ i ] )
			TheDisplayStringManager->freeDisplayString( theSeatNumberText[ i ] );
		theSeatNumberText[ i ] = NULL;
	}
}

void SeatGrid_update( void )
{
	if ( !theGridReady )
		return;
	enableChoices();
	// (G26) players come or go: the Mode's teams follow them
	followSeatsForMode();
	// a map picked over the room, or a new screen size: the seats follow (nothing moves when nothing changed)
	layoutSeats( FALSE );
}

void SeatGrid_layout( Bool force )
{
	layoutSeats( force );
}

void SeatGrid_seatsShown( void )
{
	if ( !theGridReady || roomGame() == NULL )
		return;
	layoutSeats( FALSE );
	// a guest who picks his own team makes the Mode follow, as the host's own pick does; who came or went is the next pass's (followSeatsForMode)
	if ( theGridShown && theRoom->mayChange() && !theGameModeToRead && seatsPlaying() == theGameModePlayers )
		noteTeamPicked();
}

void SeatGrid_teamPicked( void )
{
	noteTeamPicked();
}

Bool SeatGrid_boxPicked( Int controlID )
{
	if ( theFillSeatsBox && controlID == theFillSeatsBoxID )
		handleFillSeatsSelection();
	else if ( theSeatColumnsBox && controlID == theSeatColumnsBoxID )
		handleSeatColumnsSelection();
	else if ( theGameModeBox && controlID == theGameModeBoxID )
		handleGameModeSelection();		// (G26)
	else if ( theComputerLevelBox && controlID == theComputerLevelBoxID )
		handleComputerLevelSelection();
	else
		return FALSE;
	return TRUE;
}

Bool SeatGrid_buttonPressed( Int controlID )
{
	if ( theFillBlanksButtonID == NAMEKEY_INVALID || controlID != theFillBlanksButtonID )
		return FALSE;
	fillInTheBlanks();		// (G48)
	return TRUE;
}

Bool SeatGrid_wheel( UnsignedInt msg, WindowMsgData mData1 )
{
	return theGridReady && seatWheel( msg, mData1 );
}

void SeatGrid_lock( Bool lock )
{
	if ( lock == theGridLocked )
		return;
	theGridLocked = lock;
	theChoicesOn = -1;
	if ( theGridReady )
		enableChoices();
}

void SeatGrid_forgetBlanks( void )
{
	fillBlanksForget();
}

// For the rooms' own tests ------------------------------------------------------------------------

SeatGridView SeatGrid_view( void )
{
	SeatGridView view;
	view.shown = theGridShownSeats;
	view.columns = theGridColumns;
	view.rows = theRows;
	view.rowsInView = theRowsInView;
	view.firstRow = theFirstRow;
	view.lastFirstRow = theMaxFirstRow;
	return view;
}

GameWindow *SeatGrid_box( SeatGridBox box )
{
	switch ( box )
	{
		case SEATBOX_FILL:			return theFillSeatsBox;
		case SEATBOX_COLUMNS:		return theSeatColumnsBox;
		case SEATBOX_MODE:			return theGameModeBox;
		case SEATBOX_COMPUTERS:	return theComputerLevelBox;
		default:								break;
	}
	return NULL;
}

void SeatGrid_pick( SeatGridBox box, Int data )
{
	GameWindow *combo = SeatGrid_box( box );
	for ( Int i = 0; combo != NULL && i < GadgetComboBoxGetLength( combo ); ++i )
		if ( (Int)(intptr_t)GadgetComboBoxGetItemData( combo, i ) == data )
		{
			GadgetComboBoxSetSelectedPos( combo, i, TRUE );
			return;
		}
}

GameWindow *SeatGrid_window( const char *name )
{
	return theRoom != NULL ? roomWindow( name ) : NULL;
}

GameWindow *SeatGrid_fillBlanksButton( void )
{
	return theGridReady ? theFillBlanksHome.window : NULL;
}

GameWindow *SeatGrid_card( Int seat )
{
	return theGridReady && seat >= 0 && seat < theSeatWindows ? theSeatHome[ seat ][ SEAT_CARD ].window : NULL;
}

Bool SeatGrid_numberSquare( GameWindow *card, IRegion2D &square )
{
	return card != NULL && seatNumberSquare( card, square );
}

Bool SeatGrid_isReady( void )
{
	return theGridReady;
}

void SeatGrid_followPlayers( void )
{
	followSeatsForMode();
}

void SeatGrid_scrollTo( Int firstRow )
{
	scrollSeatsTo( firstRow );
}

void SeatGrid_toTop( void )
{
	theFirstRow = 0;
}

void SeatGrid_columnsForTest( Int columns )
{
	theTestColumns = columns;
}

Int SeatGrid_columnsChoice( void )
{
	return theSeatColumnsChoice;
}

void SeatGrid_setColumnsChoice( Int columns )
{
	theSeatColumnsChoice = columns;
}

void SeatGrid_oldWayBack( Bool old )
{
	theRoomOldWayBack = old;
}
