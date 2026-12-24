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
// Modified 2025-2026 by Olcay Seygan for Zero Hour Reforged; see the git history.
// Modified 2026 by İlyas Akın for the macOS/Linux port; see NOTICE.md and the git history.
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: ControlBarObserver.cpp /////////////////////////////////////////////////
//-----------------------------------------------------------------------------
//                                                                          
//                       Electronic Arts Pacific.                          
//                                                                          
//                       Confidential Information                           
//                Copyright (C) 2002 - All Rights Reserved                  
//                                                                          
//-----------------------------------------------------------------------------
//
//	created:	Aug 2002
//
//	Filename: 	ControlBarObserver.cpp
//
//	author:		Chris Huybregts
//	
//	purpose:	All things related to the Observer Control bar, are in here.
//
//-----------------------------------------------------------------------------
///////////////////////////////////////////////////////////////////////////////

//-----------------------------------------------------------------------------
// SYSTEM INCLUDES ////////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------

//-----------------------------------------------------------------------------
// USER INCLUDES //////////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "Common/NameKeyGenerator.h"
#include "Common/PlayerList.h"
#include "Common/Player.h"
#include "Common/PlayerTemplate.h"
#include "Common/KindOf.h"
#include "Common/Recorder.h"
#include "GameClient/ControlBar.h"
#include "GameClient/ControlBarScheme.h"
#include "GameClient/PlayerColorScheme.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GameText.h"
#include "GameClient/InGameUI.h"
#include "GameClient/ObserverCamera.h"
#include "GameClient/Display.h"
#include "GameClient/Image.h"
#include "GameClient/Mouse.h"
#include "GameNetwork/NetworkDefs.h"
#include "GameNetwork/GUIUtil.h"
//-----------------------------------------------------------------------------
// DEFINES ////////////////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------
/// (2026-12-13 G50) the minimap's window had room for the buttons of 8 players, and a match can have 64.  Two
/// columns of eight buttons: the first as it always was (ButtonPlayer0 to 7), the second beside it from the
/// ninth player on (ButtonPlayer8 to 15, ControlBar.wnd), and right of them a scroll bar (ObserverListScroll) once there
/// are more than sixteen: scrolled, the window stays as it is and the buttons go down the list.
/// The first column holds at least eight players, or half of everybody; the second the rest; the wheel, the thumb and
/// the track move both down a row at a time.
enum { MAX_BUTTONS = 16, LIST_ROWS = 8 };
static NameKeyType buttonPlayerID[MAX_BUTTONS] = { NAMEKEY_INVALID };
static NameKeyType staticTextPlayerID[MAX_BUTTONS] = { NAMEKEY_INVALID };
static GameWindow *ObserverPlayerInfoWindow = NULL;
static GameWindow *ObserverPlayerListWindow = NULL;

static GameWindow *buttonPlayer[MAX_BUTTONS] = { NULL };
static GameWindow *staticTextPlayer[MAX_BUTTONS] = { NULL };		///< the first column's only: the second has none

static GameWindow *listScroll = NULL;					///< ControlBar.wnd:ObserverListScroll, right of the second column
static std::vector< Player * > theListPlayers;		///< everybody the list holds, in the order of their slots
static std::vector< Int > theListSlots;				///< ...the slot each one sits in, for his team's label; -1 none
static Bool theListTeams = FALSE;					///< the labels name the team (a multiplayer match), or only the player
static Int theListRows = 0;							///< the first column's length; the second holds the rest
static Int theListFirstRow = 0;						///< the row at the top of both columns
static Int theListThumbGrab = -1;					///< the scroll bar's thumb held: where on it, from its top; -1 not held


static NameKeyType buttonCancelID = NAMEKEY_INVALID;

static GameWindow *winFlag = NULL;
static GameWindow *winGeneralPortrait = NULL;
static GameWindow *staticTextNumberOfUnits = NULL;
static GameWindow *staticTextNumberOfBuildings = NULL;
static GameWindow *staticTextNumberOfUnitsKilled = NULL;
static GameWindow *staticTextNumberOfUnitsLost = NULL;
static GameWindow *staticTextPlayerName = NULL;

static GameWinDrawFunc buttonPlayerDraw = NULL;		///< the push button's own draw, which the row draw ends with
static const Image *rowHover = NULL;
static const Image *rowWatched = NULL;

/// (2026-12-04) Frosted Glass: the watched player's well lit (ControlBar.cpp)
extern void HudGlass_drawLitWell( Int x0, Int y0, Int x1, Int y1 );
/// (2026-12-13 G50) ...and the list's scroll thumb, a lit pill in its track's well (ControlBar.cpp)
extern void HudGlass_drawScrollThumb( Int x0, Int y0, Int x1, Int y1, Bool gold );

//-------------------------------------------------------------------------------------------------
/** A row of the observer's column: his colour's lamp on the plate beside his button, and the ring
	* round it while the pointer is over it (ObserverProRowH) or while he is the one watched or
	* followed (ObserverProRowS, which wins).  Numbers are the button's own at 1080, 45x30. */
//-------------------------------------------------------------------------------------------------
static void drawObserverRow( GameWindow *window, WinInstanceData *instData )
{
	enum { BUTTON_H = 30, RING_OUT = 4, RING_W = 53, RING_H = 38, LAMP_X = 49, LAMP_Y = 4, LAMP_W = 7, LAMP_H = 22,
				 SHINE_X = 50, SHINE_Y = 6, SHINE_W = 2, SHINE_H = 18, SHINE_LIFT = 90 };
	ICoord2D at, size;
	window->winGetScreenPosition( &at.x, &at.y );
	window->winGetSize( &size.x, &size.y );
	const Real k = (Real)size.y / BUTTON_H;
	auto px = [ k ]( Int at1080 ) { return REAL_TO_INT( at1080 * k + 0.5f ); };

	// (G50) ControlBar Pro's painting holds a plate for the first column only: the second gets a dark band a row, the
	// rows' pitch high, so the bands meet in one strip behind it
	if( HudGlass_look( HUD_ELEMENT_MINIMAP ) < 0 )
	{
		for( Int b = LIST_ROWS; b < MAX_BUTTONS; b++ )
			if( buttonPlayer[ b ] == window )
			{
				TheDisplay->drawFillRect( at.x - px( 4 ), at.y - px( 1 ), px( 64 ), px( 32 ), GameMakeColor( 8, 11, 16, 185 ) );
				break;
			}
	}

	const Player *player = (const Player *)GadgetButtonGetData( window );
	const Bool watched = player == TheControlBar->getObserverLookAtPlayer()
		|| player->getPlayerIndex() == TheObserverCamera.getFollowedPlayerIndex();
	const Image *ring = watched ? rowWatched : ( BitTest( instData->getState(), WIN_STATE_HILITED ) ? rowHover : NULL );
	// (2026-12-04) Frosted Glass: none of ControlBar Pro's rings - the one watched or followed stands lit in his
	// glass well (ControlBar::glassGeometry sinks every player's button in one), and the pointer lights nothing, as
	// nowhere on the glass
	if( HudGlass_look( HUD_ELEMENT_MINIMAP ) >= 0 )
	{
		ring = NULL;
		if( watched )
			HudGlass_drawLitWell( at.x, at.y, at.x + size.x, at.y + size.y );
	}
	if( ring )
		TheDisplay->drawImage( ring, at.x - px( RING_OUT ), at.y - px( RING_OUT ),
													 at.x - px( RING_OUT ) + px( RING_W ), at.y - px( RING_OUT ) + px( RING_H ) );

	const Color colour = clientPlayerColor( player );
	UnsignedByte r, g, b, a;
	GameGetColorComponents( colour, &r, &g, &b, &a );
	auto lift = []( UnsignedByte c ) { return (UnsignedByte)min( (Int)c + SHINE_LIFT, 255 ); };
	TheDisplay->drawFillRect( at.x + px( LAMP_X ), at.y + px( LAMP_Y ), px( LAMP_W ), px( LAMP_H ), GameMakeColor( r, g, b, 255 ) );
	TheDisplay->drawFillRect( at.x + px( SHINE_X ), at.y + px( SHINE_Y ), px( SHINE_W ), px( SHINE_H ),
														GameMakeColor( lift( r ), lift( g ), lift( b ), 255 ) );

	buttonPlayerDraw( window, instData );
}

//-------------------------------------------------------------------------------------------------
/** (G50) The list's two columns and its scroll bar.  The rows the top row can go down to; a thumb's share of its track
	* is the share of the rows that show, never under a sixth of it so it stays easy to take hold of. */
//-------------------------------------------------------------------------------------------------
static Int listMaxFirstRow( void )
{
	return max( 0, theListRows - (Int)LIST_ROWS );
}

static Int listThumbHeight( Int track )
{
	if( theListRows <= 0 )
		return track;
	return min( track, max( track / 6, track * (Int)LIST_ROWS / theListRows ) );
}

static Int listThumbTop( Int track, Int thumb )
{
	const Int most = listMaxFirstRow();
	return most > 0 ? ( track - thumb ) * theListFirstRow / most : 0;
}

/// everybody shown on his button: the first column's rows from the top row down, the second column's beside them;
/// a button with nobody to show is hidden, and so is the scroll bar with nothing to scroll
static void fillObserverButtons( void )
{
	const Int count = (Int)theListPlayers.size();
	theListFirstRow = max( 0, min( theListFirstRow, listMaxFirstRow() ) );
	for( Int b = 0; b < MAX_BUTTONS; b++ )
	{
		GameWindow *button = buttonPlayer[ b ];
		if( button == NULL )
			continue;
		const Int column = b / LIST_ROWS, row = b % LIST_ROWS;
		const Int index = column * theListRows + theListFirstRow + row;
		const Int end = column == 0 ? min( theListRows, count ) : count;
		GameWindow *label = staticTextPlayer[ b ];
		if( index >= end )
		{
			button->winHide( TRUE );
			if( label != NULL )
				label->winHide( TRUE );
			continue;
		}
		Player *p = theListPlayers[ index ];
		GadgetButtonSetData( button, (void *)p );
		GadgetButtonSetEnabledImage( button, ControlBarSideEmblem( p->getPlayerTemplate() ) );
		button->winSetTooltip( p->getPlayerDisplayName() );
		button->winHide( FALSE );
		button->winSetStatus( WIN_STATUS_USE_OVERLAY_STATES );
		if( label == NULL )
			continue;

		// The slot this player actually sits in is his own, not his place on the bar - one empty slot or one observer
		// earlier in the list shifted every player after it onto somebody else's team.
		label->winSetEnabledTextColors( clientPlayerColor( p ), GameMakeColor( 0, 0, 0, 255 ) );
		label->winHide( FALSE );
		if( !theListTeams )
		{
			GadgetStaticTextSetText( label, p->getPlayerDisplayName() );
			continue;
		}
		const GameSlot *slot = TheGameInfo && theListSlots[ index ] >= 0 ? TheGameInfo->getConstSlot( theListSlots[ index ] ) : NULL;
		const Bool computerAlone = slot == NULL || ( slot->isAI() && slot->getTeamNumber() == -1 );
		const UnicodeString team = computerAlone ? TheGameText->fetch( "Team:AI" ) : TeamNumberLabel( slot->getTeamNumber() );
		UnicodeString text;
		text.format( TheGameText->fetch( "CONTROLBAR:ObsPlayerLabel" ), p->getPlayerDisplayName().str(), team.str() );
		GadgetStaticTextSetText( label, text );
	}
	if( listScroll != NULL )
		listScroll->winHide( listMaxFirstRow() <= 0 );
}

static void scrollObserverList( Int firstRow )
{
	firstRow = max( 0, min( firstRow, listMaxFirstRow() ) );
	if( firstRow == theListFirstRow )
		return;
	theListFirstRow = firstRow;
	fillObserverButtons();
}

/// the scroll bar: a track the eight rows high, its thumb the share of the rows that show, where the top row is
static void drawObserverScroll( GameWindow *window, WinInstanceData *instData )
{
	if( listMaxFirstRow() <= 0 )
		return;
	ICoord2D at, size;
	window->winGetScreenPosition( &at.x, &at.y );
	window->winGetSize( &size.x, &size.y );
	const MouseIO *io = TheMouse->getMouseStatus();
	// a thumb let go of off the bar gets no button up of its own
	if( theListThumbGrab >= 0 && io->leftState == MBS_Up )
		theListThumbGrab = -1;
	const Int thumb = listThumbHeight( size.y );
	const Int top = at.y + listThumbTop( size.y, thumb );
	const Bool hot = theListThumbGrab >= 0
		|| ( io->pos.x >= at.x && io->pos.x < at.x + size.x && io->pos.y >= top && io->pos.y < top + thumb );
	if( HudGlass_look( HUD_ELEMENT_MINIMAP ) >= 0 )
	{
		// the track is a well of the column's glass (ControlBar::glassGeometry); the thumb a lit pill in it, the pointer
		// over it or holding it drawing the thin gold line round it, as everywhere on the glass
		HudGlass_drawScrollThumb( at.x, top, at.x + size.x, top + thumb, hot );
		return;
	}
	// ControlBar Pro: a dark track with a thin rim, the thumb in the bar's blue with a shine down its left
	TheDisplay->drawFillRect( at.x, at.y, size.x, size.y, GameMakeColor( 4, 6, 10, 200 ) );
	TheDisplay->drawOpenRect( at.x, at.y, size.x, size.y, 1.0f, GameMakeColor( 92, 100, 110, 255 ) );
	const Int inset = max( 2, size.x / 5 );
	const Int width = max( 1, size.x - 2 * inset ), height = max( 1, thumb - 2 * inset );
	TheDisplay->drawFillRect( at.x + inset, top + inset, width, height,
		hot ? GameMakeColor( 128, 170, 255, 255 ) : GameMakeColor( 91, 146, 255, 255 ) );
	TheDisplay->drawFillRect( at.x + inset, top + inset, max( 1, width / 3 ), height, GameMakeColor( 200, 222, 255, 150 ) );
}

static void dragObserverThumb( GameWindow *window, Int mouseY )
{
	ICoord2D at, size;
	window->winGetScreenPosition( &at.x, &at.y );
	window->winGetSize( &size.x, &size.y );
	const Int room = size.y - listThumbHeight( size.y );
	if( room <= 0 )
		return;
	const Int top = max( 0, min( mouseY - at.y - theListThumbGrab, room ) );
	scrollObserverList( ( top * listMaxFirstRow() + room / 2 ) / room );	// the nearest row
}

/// on the thumb a press takes hold of it where it is; on the track the thumb comes to the pointer, held by its middle;
/// the wheel a row a notch.  Nothing on the bar goes through to the world, as nothing on the list behind it does
static WindowMsgHandledType observerScrollInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	const Int mouseY = (Int)HILONGTOSHORT( mData1 );
	switch( msg )
	{
		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
			scrollObserverList( theListFirstRow + ( msg == GWM_WHEEL_UP ? -1 : 1 ) );
			return MSG_HANDLED;
		case GWM_LEFT_DOWN:
		{
			if( listMaxFirstRow() <= 0 )
				return MSG_HANDLED;
			ICoord2D at, size;
			window->winGetScreenPosition( &at.x, &at.y );
			window->winGetSize( &size.x, &size.y );
			const Int thumb = listThumbHeight( size.y );
			const Int top = at.y + listThumbTop( size.y, thumb );
			const Bool onThumb = mouseY >= top && mouseY < top + thumb;
			theListThumbGrab = onThumb ? mouseY - top : thumb / 2;
			if( !onThumb )
				dragObserverThumb( window, mouseY );
			return MSG_HANDLED;
		}
		case GWM_LEFT_DRAG:
			if( theListThumbGrab >= 0 )
				dragObserverThumb( window, mouseY );
			return MSG_HANDLED;
		case GWM_LEFT_UP:
			theListThumbGrab = -1;
			GameWinBlockInput( window, msg, mData1, mData2 );
			return MSG_HANDLED;
	}
	return GameWinBlockInput( window, msg, mData1, mData2 );
}

/// the wheel anywhere over the list - a player's button passes it on - moves the rows when there are more than show
static WindowMsgHandledType observerListInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	if( ( msg == GWM_WHEEL_UP || msg == GWM_WHEEL_DOWN ) && listMaxFirstRow() > 0 )
	{
		scrollObserverList( theListFirstRow + ( msg == GWM_WHEEL_UP ? -1 : 1 ) );
		return MSG_HANDLED;
	}
	return GameWinBlockInput( window, msg, mData1, mData2 );
}

/// (G50) a match over (ControlBar::reset): the list holds nobody - its players are gone with the match - and the next one
/// starts at the top
void ControlBarObserver_reset( void )
{
	theListPlayers.clear();
	theListSlots.clear();
	theListRows = 0;
	theListFirstRow = 0;
	theListThumbGrab = -1;
}

/// (G50) the room test's log line (61:9): everybody the list holds, the top row, who is on each button shown, where the
/// first button, the second column's first and the scroll bar stand
void ControlBarObserver_testLog( const char *what )
{
	AsciiString line;
	line.format( "OBSERVER LIST %s: %d players, first column %d rows, top row %d, scroll bar %s; buttons:", what,
		(Int)theListPlayers.size(), theListRows, theListFirstRow,
		listScroll == NULL ? "missing" : ( listScroll->winIsHidden() ? "hidden" : "shown" ) );
	for( Int b = 0; b < MAX_BUTTONS; b++ )
	{
		if( buttonPlayer[ b ] == NULL || buttonPlayer[ b ]->winIsHidden() )
			continue;
		const Player *p = (const Player *)GadgetButtonGetData( buttonPlayer[ b ] );
		AsciiString one;
		one.format( " %c%d=%d", b < LIST_ROWS ? 'a' : 'b', b % LIST_ROWS + 1, p != NULL ? p->getPlayerIndex() : -1 );
		line.concat( one );
	}
	GameWindow *const placed[ 3 ] = { buttonPlayer[ 0 ], buttonPlayer[ LIST_ROWS ], listScroll };
	const char *const names[ 3 ] = { "a1", "b1", "scroll" };
	for( Int i = 0; i < 3; i++ )
	{
		if( placed[ i ] == NULL )
			continue;
		ICoord2D at, size;
		placed[ i ]->winGetScreenPosition( &at.x, &at.y );
		placed[ i ]->winGetSize( &size.x, &size.y );
		AsciiString one;
		one.format( "; %s %d,%d %dx%d", names[ i ], at.x, at.y, size.x, size.y );
		line.concat( one );
	}
	DEBUG_LOG(( "%s\n", line.str() ));
}

/// (G50) ...and the list's scroll thumb on the screen, for the test to take hold of; FALSE with the scroll bar hidden
Bool ControlBarObserver_testThumb( IRegion2D *thumb )
{
	if( listScroll == NULL || listScroll->winIsHidden() )
		return FALSE;
	ICoord2D at, size;
	listScroll->winGetScreenPosition( &at.x, &at.y );
	listScroll->winGetSize( &size.x, &size.y );
	const Int height = listThumbHeight( size.y );
	thumb->lo.x = at.x;
	thumb->hi.x = at.x + size.x;
	thumb->lo.y = at.y + listThumbTop( size.y, height );
	thumb->hi.y = thumb->lo.y + height;
	return TRUE;
}

//-----------------------------------------------------------------------------
// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------


void ControlBar::initObserverControls( void )
{
	rowHover = TheMappedImageCollection->findImageByName( "ObserverProRowH" );
	rowWatched = TheMappedImageCollection->findImageByName( "ObserverProRowS" );
	ObserverPlayerInfoWindow = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:ObserverPlayerInfoWindow"));
	ObserverPlayerListWindow = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:ObserverPlayerListWindow"));

	for (Int i = 0; i < MAX_BUTTONS; i++)
	{
		AsciiString tmpString;
		tmpString.format("ControlBar.wnd:ButtonPlayer%d", i);
		buttonPlayerID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		buttonPlayer[i] = TheWindowManager->winGetWindowFromId( ObserverPlayerListWindow, buttonPlayerID[i] );
		tmpString.format("ControlBar.wnd:StaticTextPlayer%d", i);
		staticTextPlayerID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		staticTextPlayer[i] = TheWindowManager->winGetWindowFromId( ObserverPlayerListWindow, staticTextPlayerID[i] );
		// (G50) a ControlBar.wnd from before the second column has eight; the list is then one column the wheel scrolls
		if( buttonPlayer[i] == NULL )
			continue;
		// the windows are made again on a new screen size, each with the button's own draw again
		if( buttonPlayer[i]->winGetDrawFunc() != drawObserverRow )
		{
			buttonPlayerDraw = buttonPlayer[i]->winGetDrawFunc();
			buttonPlayer[i]->winSetDrawFunc( drawObserverRow );
		}
	}
	listScroll = TheWindowManager->winGetWindowFromId( ObserverPlayerListWindow, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ObserverListScroll" ) );
	if( listScroll != NULL )
	{
		listScroll->winSetDrawFunc( drawObserverScroll );
		listScroll->winSetInputFunc( observerScrollInput );
	}
	if( ObserverPlayerListWindow != NULL )
		ObserverPlayerListWindow->winSetInputFunc( observerListInput );
	theListThumbGrab = -1;
	
	staticTextNumberOfUnits = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:StaticTextNumberOfUnits"));
	staticTextNumberOfBuildings = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:StaticTextNumberOfBuildings"));
	staticTextNumberOfUnitsKilled = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:StaticTextNumberOfUnitsKilled"));
	staticTextNumberOfUnitsLost = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:StaticTextNumberOfUnitsLost"));
	staticTextPlayerName = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:StaticTextPlayerName"));
	winFlag = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:WinFlag"));
	winGeneralPortrait = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:WinGeneralPortrait"));
	
	buttonCancelID = TheNameKeyGenerator->nameToKey("ControlBar.wnd:ButtonCancel");
}

//-------------------------------------------------------------------------------------------------
/** System callback for the ControlBarObserverSystem */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType ControlBarObserverSystem( GameWindow *window, UnsignedInt msg, 
																			 WindowMsgData mData1, WindowMsgData mData2 )
{
	static NameKeyType buttonCommunicator = NAMEKEY_INVALID;
	
	switch( msg ) 
	{
		// --------------------------------------------------------------------------------------------
		case GWM_CREATE:
		{
				break;

		}  // end create

		//---------------------------------------------------------------------------------------------
		case GBM_MOUSE_ENTERING:
		case GBM_MOUSE_LEAVING:
		{
			break;
		}

		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		case GBM_SELECTED_RIGHT:
		{
			GameWindow *control = (GameWindow *)mData1;

			Int controlID = control->winGetWindowId();
			if( controlID == buttonCancelID)
			{
				TheObserverCamera.stopLooking();
				TheControlBar->setObserverLookAtPlayer(NULL);
				ObserverPlayerInfoWindow->winHide(TRUE);
				ObserverPlayerListWindow->winHide(FALSE);
				TheControlBar->populateObserverList();

			}
			for(Int i = 0; i <MAX_BUTTONS; ++i)
			{
				if( controlID == buttonPlayerID[i])
				{
					// his button is a look through his eyes: his fog, his camera; the same button again,
					// the cancel button or Esc gives the whole map back.  All of it is this screen's
					// picture, nothing reaches the logic
					Player *picked = (Player *) GadgetButtonGetData( buttonPlayer[i] );
					if( TheObserverCamera.isFogOn() && TheObserverCamera.getFollowedPlayerIndex() == picked->getPlayerIndex() )
					{
						TheObserverCamera.stopLooking();
						TheControlBar->watchPlayer( NULL );
						return MSG_HANDLED;
					}
					TheInGameUI->deselectAllDrawables();
					TheObserverCamera.lookThrough( picked->getPlayerIndex() );
					TheInGameUI->message( AsciiString( "CONTROLBAR:ObsLookingThrough" ), picked->getPlayerDisplayName().str() );

					ObserverPlayerInfoWindow->winHide(FALSE);
					ObserverPlayerListWindow->winHide(TRUE);
					TheControlBar->setObserverLookAtPlayer(picked);
					TheControlBar->populateObserverInfoWindow();
					return MSG_HANDLED;
				}
			}
			
		//	if( controlID == buttonCommunicator && TheGameLogic->getGameMode() == GAME_INTERNET )
	/*
		{
				popupCommunicatorLayout = TheWindowManager->winCreateLayout( AsciiString( "Menus/PopupCommunicator.wnd" ) );
				popupCommunicatorLayout->runInit();
				popupCommunicatorLayout->hide( FALSE );
				popupCommunicatorLayout->bringForward();
			}
*/

			break;

		}  // end button selected

		//---------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;

	}  // end switch( msg )

	return MSG_HANDLED;

}  // end ControlBarSystem

//-----------------------------------------------------------------------------
// PRIVATE FUNCTIONS //////////////////////////////////////////////////////////
//-----------------------------------------------------------------------------

void ControlBar::populateObserverList( void )
{
	// (G50) everybody the list holds, then as many as show onto the buttons (fillObserverButtons)
	theListPlayers.clear();
	theListSlots.clear();
	theListTeams = TheRecorder->isMultiplayer();
	if( theListTeams )
	{
		for( Int i = 0; i < MAX_GAME_SLOTS; ++i )
		{
			AsciiString name;
			name.format( "player%d", i );
			Player *p = ThePlayerList->findPlayerWithNameKey( TheNameKeyGenerator->nameToKey( name ) );
			if( p == NULL || p->isPlayerObserver() )
				continue;
			theListPlayers.push_back( p );
			theListSlots.push_back( i );
		}
	}
	else
	{
		for( Int i = 0; i < MAX_PLAYER_COUNT; ++i )
		{
			Player *p = ThePlayerList->getNthPlayer( i );
			if( p && !p->isPlayerObserver() && p->getPlayerType() == PLAYER_HUMAN )
			{
				theListPlayers.push_back( p );
				theListSlots.push_back( -1 );
				break;
			}
		}
	}
	// the first column holds eight, or half of everybody past sixteen; without a second column it holds them all
	const Int count = (Int)theListPlayers.size();
	const Bool twoColumns = buttonPlayer[ LIST_ROWS ] != NULL;
	theListRows = twoColumns ? max( min( count, (Int)LIST_ROWS ), ( count + 1 ) / 2 ) : count;
	fillObserverButtons();
}

//-------------------------------------------------------------------------------------------------
/** Put up the readouts of the player the bar is looking at, and take the list down - what pressing
	* his button in the list does, reached from the selection as well. */
//-------------------------------------------------------------------------------------------------
void ControlBar::showObserverPlayerInfo( void )
{
	if( ObserverPlayerInfoWindow == NULL || ObserverPlayerListWindow == NULL )
		return;

	ObserverPlayerInfoWindow->winHide( FALSE );
	ObserverPlayerListWindow->winHide( TRUE );
	populateObserverInfoWindow();
}

//-------------------------------------------------------------------------------------------------
/** ... and back to the list of everybody, which is what the cancel button does. */
//-------------------------------------------------------------------------------------------------
void ControlBar::showObserverPlayerList( void )
{
	if( ObserverPlayerInfoWindow == NULL || ObserverPlayerListWindow == NULL )
		return;

	ObserverPlayerInfoWindow->winHide( TRUE );
	ObserverPlayerListWindow->winHide( FALSE );
	populateObserverList();
}

void ControlBar::populateObserverInfoWindow ( void )
{
	if(ObserverPlayerInfoWindow->winIsHidden())
		return;

	if( !m_observerLookAtPlayer )
	{
		ObserverPlayerInfoWindow->winHide(TRUE);
		ObserverPlayerListWindow->winHide(FALSE);
		populateObserverList();
		return;
	}
							
	UnicodeString uString;
	KindOfMaskType mask,clearmask;
	mask.set(KINDOF_SCORE);
	clearmask.set(KINDOF_STRUCTURE);
	
	uString.format(u"%d",m_observerLookAtPlayer->countObjects(mask,clearmask));
	GadgetStaticTextSetText(staticTextNumberOfUnits, uString);

	Int numBuildings = 0;
	mask.clear();
	mask.set(KINDOF_SCORE);
	mask.set(KINDOF_STRUCTURE);
	clearmask.clear();
	numBuildings = m_observerLookAtPlayer->countObjects(mask,clearmask);
	mask.clear();
	mask.set(KINDOF_SCORE_CREATE);
	mask.set(KINDOF_STRUCTURE);
	numBuildings += m_observerLookAtPlayer->countObjects(mask,clearmask);
	mask.clear();
	mask.set(KINDOF_SCORE_DESTROY);
	mask.set(KINDOF_STRUCTURE);
	numBuildings += m_observerLookAtPlayer->countObjects(mask,clearmask);
	uString.format(u"%d",numBuildings);
	GadgetStaticTextSetText(staticTextNumberOfBuildings, uString);
	uString.format(u"%d",m_observerLookAtPlayer->getScoreKeeper()->getTotalUnitsDestroyed());
	GadgetStaticTextSetText(staticTextNumberOfUnitsKilled, uString);
	uString.format(u"%d",m_observerLookAtPlayer->getScoreKeeper()->getTotalUnitsLost());
	GadgetStaticTextSetText(staticTextNumberOfUnitsLost, uString);
	GadgetStaticTextSetText(staticTextPlayerName, m_observerLookAtPlayer->getPlayerDisplayName());
	Color color = clientPlayerColor( m_observerLookAtPlayer );
	staticTextPlayerName->winSetEnabledTextColors(color, GameMakeColor(0,0,0,255));
	winFlag->winSetEnabledImage(0, m_observerLookAtPlayer->getPlayerTemplate()->getFlagWaterMarkImage());
	winGeneralPortrait->winHide(FALSE);
}
