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

// FILE: SeatGrid.h //////////////////////////////////////////////////////////////////////////////
// Zero Hour Classic + (G560, 2026-12-24): a staging room's seats past eight.
//
// The cards in columns with their scroll bar, a seat's number to click, and the choices over the seats (Fill all
// seats, Columns, Mode, Computers, Fill in the blanks).  The skirmish room had them first, in its own file; the
// network room shows the same ones on a map of more than eight players.  One room is up at a time, so there is one
// grid; a room tells it about itself in a SeatGridRoom.
///////////////////////////////////////////////////////////////////////////////////////////////////

#pragma once

#ifndef __SEATGRID_H__
#define __SEATGRID_H__

#include "Common/NameKeyGenerator.h"
#include "GameClient/GameWindow.h"
#include "GameNetwork/NetworkDefs.h"		// MAX_SLOTS, MAX_GAME_SLOTS

class GameInfo;

/** What a room tells the grid about itself. */
struct SeatGridRoom
{
	const char *layout;							///< its layout, "SkirmishGameOptionsMenu.wnd"
	const char *panel;							///< the window in it that everything stands in
	const char *rule;								///< the line under its title
	const char *chat;								///< the chat under the seats, NULL in a room without one: it takes what the cards leave
	const char *chatEntry;					///< the line to write in, as wide as the seats
	const char *chatButton;					///< and the button beside it
	const char *preferences;				///< the file its choices are kept in
	const char *log;								///< the words its lines in the log begin with
	Int bottom;											///< where the rows of cards end at the latest, on the 1920x1080 grid of the layouts
	Int openSeats;									///< the seats, from the first, that may stand open for a person; those past them are closed or a computer's
	Bool choicesOverTable;					///< the choices stand over EA's table of eight too, not only over the cards
	GameInfo *(*game)( void );			///< its game, NULL while it has none
	Bool (*mayChange)( void );			///< this player may change every seat: a skirmish's player, a network room's host
	Bool (*seatsChanged)( void );		///< seats were changed, one or all of them: show them and send them, once.  FALSE when they cannot be sent; the grid then puts them back
	void (*showSeats)( void );			///< show the seats as they are now
};

/** The seats' boxes in the room's layout, each list MAX_GAME_SLOTS long, NULL past the seats the layout has.  The lists stay the room's. */
struct SeatGridBoxes
{
	Int seats;											///< the seats the layout has
	GameWindow **player;
	GameWindow **color;
	GameWindow **army;
	GameWindow **team;
	GameWindow **persona;
	GameWindow **handicap;
};

/// the room's windows are there and its seats' boxes filled: the grid takes them over.  A layout of eight seats keeps EA's table and nothing else runs
void SeatGrid_open( const SeatGridRoom &room, const SeatGridBoxes &boxes );
/// the room closes.  putHome when its windows may outlive it (a match's start only hides them): they go back where the layout put them
void SeatGrid_close( Bool putHome );
/// every pass while the room is up: the Mode's teams follow who comes and goes, the cards follow the map and the screen
void SeatGrid_update( void );
/// the seats laid out for the map there is now; force: also when nothing changed
void SeatGrid_layout( Bool force );
/// the room has shown its seats anew, whoever changed them
void SeatGrid_seatsShown( void );
/// a team picked by hand in a seat's box: the Mode follows what the seats now stand in
void SeatGrid_teamPicked( void );
/// a selection in one of the choices' boxes; FALSE when the box is not one of them
Bool SeatGrid_boxPicked( Int controlID );
/// a press on Fill in the blanks; FALSE when it was another button
Bool SeatGrid_buttonPressed( Int controlID );
/// the mouse wheel over the seats scrolls them; FALSE when there is nothing to scroll or the mouse is elsewhere
Bool SeatGrid_wheel( UnsignedInt msg, WindowMsgData mData1 );
/// the match is about to start: the choices and the seats' numbers take nothing any more; FALSE when the start was called off
void SeatGrid_lock( Bool lock );
/// a new game in the room: the spots that Fill in the blanks gave are nobody's
void SeatGrid_forgetBlanks( void );

// For the rooms' own tests ------------------------------------------------------------------------

/// the keys the choices are kept under
extern const char *const SEAT_COLUMNS_KEY;
extern const char *const SEAT_GAME_MODE_KEY;
extern const char *const SEAT_COMPUTER_LEVEL_KEY;

struct SeatGridView
{
	Int shown;											///< seats laid out
	Int columns;										///< 0 with EA's table
	Int rows, rowsInView;
	Int firstRow, lastFirstRow;			///< the first row in view, and what it is with the seats scrolled to the end
};
SeatGridView SeatGrid_view( void );

enum SeatGridBox { SEATBOX_FILL, SEATBOX_COLUMNS, SEATBOX_MODE, SEATBOX_COMPUTERS, SEATBOX_COUNT };
GameWindow *SeatGrid_box( SeatGridBox box );					///< NULL in a layout without it
void SeatGrid_pick( SeatGridBox box, Int data );			///< the entry carrying this data picked as a player picks it
GameWindow *SeatGrid_window( const char *name );			///< a window of the room's layout
GameWindow *SeatGrid_fillBlanksButton( void );
GameWindow *SeatGrid_card( Int seat );
Bool SeatGrid_numberSquare( GameWindow *card, IRegion2D &square );	///< where a card's seat number stands on the screen
Bool SeatGrid_isReady( void );
void SeatGrid_followPlayers( void );									///< the Mode follows who came and went, now
void SeatGrid_scrollTo( Int firstRow );
void SeatGrid_toTop( void );													///< the first row first, at the next layout
void SeatGrid_columnsForTest( Int columns );					///< so many columns whatever the screen, 0: the screen's again
Int SeatGrid_columnsChoice( void );
void SeatGrid_setColumnsChoice( Int columns );
void SeatGrid_oldWayBack( Bool old );									///< test 61:4: the windows are not put home

#endif // __SEATGRID_H__
