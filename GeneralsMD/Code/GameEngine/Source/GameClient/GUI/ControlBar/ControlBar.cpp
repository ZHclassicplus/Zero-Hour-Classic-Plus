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

// FILE: ControlBar.cpp ///////////////////////////////////////////////////////////////////////////
// Author: Colin Day, March 2002
// Desc:   Context sensitive command interface
///////////////////////////////////////////////////////////////////////////////////////////////////

// USER INCLUDES //////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include <time.h>			// (G60) clock(): the power bar's red beat
#include "GameClient/GlassPanel.h"
#include "GameClient/GlassSound.h"
#include "GameClient/GlassSoundHooks.h"
#include "GameClient/GlassPromotion.h"
#include "Common/LogicThread.h"
#include "Lib/Clock.h"

#include <map>
#include <string>		// (G22) the small buttons' heights, by bar style
#define DEFINE_GUI_COMMMAND_NAMES
#define DEFINE_COMMAND_OPTION_NAMES
#define DEFINE_WEAPONSLOTTYPE_NAMES
#define DEFINE_RADIUSCURSOR_NAMES

#include "Common/ActionManager.h"
#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/GameAudio.h"
#include "Common/GameType.h"
#include "Common/MultiplayerSettings.h"
#include "Common/NameKeyGenerator.h"
#include "Common/Override.h"
#include "Common/PlayerTemplate.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/ProductionPrerequisite.h"
#include "Common/SpecialPower.h"
#include "Common/ThingTemplate.h"
#include "Common/ThingFactory.h"
#include "Common/Upgrade.h"
#include "Common/Recorder.h"
#include "Common/Radar.h"
#include "Common/QuickSaves.h"

#include "GameLogic/GameLogic.h"
#include "GameLogic/ExperienceTracker.h"
#include "GameLogic/Object.h"
#include "GameLogic/Module/AIUpdate.h"
#include "GameLogic/Module/DozerAIUpdate.h"
#include "GameLogic/Module/SupplyTruckAIUpdate.h"
#include "GameLogic/Module/ProductionUpdate.h"
#include "GameLogic/Module/OCLUpdate.h"
#include "GameLogic/Module/ContainModule.h"
#include "GameLogic/Module/SpecialPowerModule.h"
#include "GameLogic/Module/StealthUpdate.h"
#include "GameLogic/Module/RebuildHoleBehavior.h"
#include "GameLogic/ScriptEngine.h"

#include "GameClient/AnimateWindowManager.h"
#include "GameClient/ControlBar.h"
#include "GameClient/ControlBarScheme.h"
#include "GameClient/Drawable.h"
#include "GameClient/Display.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GameText.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetProgressBar.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/InGameUI.h"
#include "GameClient/WindowVideoManager.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/HotKey.h"
#include "GameClient/Mouse.h"
#include "Common/MessageStream.h"
#include "GameClient/Keyboard.h"
#include "GameClient/MetaEvent.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/GameFont.h"
#include "Common/UserPreferences.h"

#include "GameNetwork/GameInfo.h"

#include <algorithm>

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

// PUBLIC /////////////////////////////////////////////////////////////////////////////////////////
ControlBar *TheControlBar = NULL;

const Image* ControlBar::m_rankVeteranIcon	= NULL;
const Image* ControlBar::m_rankEliteIcon		= NULL;
const Image* ControlBar::m_rankHeroicIcon		= NULL;

///////////////////////////////////////////////////////////////////////////////////////////////////
// CommandButton //////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
const FieldParse CommandButton::s_commandButtonFieldParseTable[] = 
{

	{ "Command",							CommandButton::parseCommand, NULL, offsetof( CommandButton, m_command ) },
	{ "Options",							INI::parseBitString32,		   TheCommandOptionNames, offsetof( CommandButton, m_options ) },
	{ "Object",								INI::parseThingTemplate,		 NULL, offsetof( CommandButton, m_thingTemplate ) },
	{ "Upgrade",							INI::parseUpgradeTemplate,	 NULL, offsetof( CommandButton, m_upgradeTemplate ) },
	{ "WeaponSlot",						INI::parseLookupList,				 TheWeaponSlotTypeNamesLookupList, offsetof( CommandButton, m_weaponSlot ) },
	{ "MaxShotsToFire",				INI::parseInt,							 NULL, offsetof( CommandButton, m_maxShotsToFire ) },
	{ "Science",							INI::parseScienceVector,					 NULL, offsetof( CommandButton, m_science ) },
	{ "SpecialPower",					INI::parseSpecialPowerTemplate,			 NULL, offsetof( CommandButton, m_specialPower ) },
	{ "TextLabel",						INI::parseAsciiString,			 NULL, offsetof( CommandButton, m_textLabel ) },
	{ "DescriptLabel",				INI::parseAsciiString,			 NULL, offsetof( CommandButton, m_descriptionLabel ) },
	{ "PurchasedLabel",				INI::parseAsciiString,			 NULL, offsetof( CommandButton, m_purchasedLabel ) },
	{ "ConflictingLabel",			INI::parseAsciiString,			 NULL, offsetof( CommandButton, m_conflictingLabel ) },
	{ "ButtonImage",					INI::parseAsciiString,			 NULL, offsetof( CommandButton, m_buttonImageName ) },
	{ "CursorName",						INI::parseAsciiString,			 NULL, offsetof( CommandButton, m_cursorName ) },
	{ "InvalidCursorName",		INI::parseAsciiString,       NULL, offsetof( CommandButton, m_invalidCursorName ) },
	{ "ButtonBorderType",			INI::parseLookupList,				 CommandButtonMappedBorderTypeNames, offsetof( CommandButton, m_commandButtonBorder ) },
	{ "RadiusCursorType",			INI::parseIndexList,				 TheRadiusCursorNames, offsetof( CommandButton, m_radiusCursor ) },
	{ "UnitSpecificSound",		INI::parseAudioEventRTS,		 NULL, offsetof( CommandButton, m_unitSpecificSound ) }, 

	{ NULL,						NULL,												 NULL, 0 }  // keep this last

};
static void commandButtonTooltip(GameWindow *window,
													WinInstanceData *instData,
													UnsignedInt mouse)
{
	TheControlBar->showBuildTooltipLayout(window);
}

//-------------------------------------------------------------------------------------------------
/** The place a command of `type` always stands at, or -1 for one that takes the next free place. */
//-------------------------------------------------------------------------------------------------
static Int fixedCommandPlace( Int type )
{
	switch( type )
	{
		case GUI_COMMAND_STOP:									return COMMAND_PLACE_STOP;
		case GUI_COMMAND_ATTACK_MOVE:						return COMMAND_PLACE_ATTACK_MOVE;
		case GUI_COMMAND_GUARD:
		case GUI_COMMAND_GUARD_WITHOUT_PURSUIT:
		case GUI_COMMAND_GUARD_FLYING_UNITS_ONLY:	return COMMAND_PLACE_GUARD;
		case GUI_COMMAND_EVACUATE:							return COMMAND_PLACE_EJECT;
		case GUI_COMMAND_SET_RALLY_POINT:				return COMMAND_PLACE_RALLY;
		case GUI_COMMAND_SELL:									return COMMAND_PLACE_SELL;
	}
	return -1;
}

//-------------------------------------------------------------------------------------------------
/** What the key of `place` did before the grid took it, MSG_INVALID for a key that pressed a cell
	already.  The grid keeps it for the place's own order and for a place with nothing in it, so S
	still stops a selection whose bar has no stop button, and still calls off a building going up. */
//-------------------------------------------------------------------------------------------------
static GameMessage::Type orderAtPlace( Int place )
{
	switch( place )
	{
		case COMMAND_PLACE_ATTACK:			return GameMessage::MSG_META_TOGGLE_FORCEATTACK;
		case COMMAND_PLACE_STOP:				return GameMessage::MSG_META_STOP;
		case COMMAND_PLACE_ATTACK_MOVE:	return GameMessage::MSG_META_TOGGLE_ATTACKMOVE;
		case COMMAND_PLACE_GUARD:				return GameMessage::MSG_META_TOGGLE_GUARD;
		case COMMAND_PLACE_HOLD:				return GameMessage::MSG_META_HOLD_POSITION;
		case COMMAND_PLACE_MOVE:				return GameMessage::MSG_META_TOGGLE_MOVE;
	}
	return GameMessage::MSG_INVALID;
}

//-------------------------------------------------------------------------------------------------
static GameWindow *barWindow( const char *name )
{
	return TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( name ) );
}

/** Shown, and every parent of it shown.  winIsHidden stops at the window itself, and a context
	parent hides its buttons by hiding itself. */
static Bool barWindowShown( GameWindow *window )
{
	if( window == NULL || window->winIsHidden() )
		return FALSE;
	for( GameWindow *parent = window->winGetParent(); parent; parent = parent->winGetParent() )
		if( parent->winIsHidden() )
			return FALSE;
	return TRUE;
}

/** The button a hidden command group still offers at `place`: cancel while a building goes up,
	sell or the rally point on a building counting down to a unit. */
static GameWindow *contextButtonAtPlace( Int place )
{
	if( place == COMMAND_PLACE_STOP )
	{
		GameWindow *cancel = barWindow( "ControlBar.wnd:ButtonCancelConstruction" );
		if( barWindowShown( cancel ) )
			return cancel;
	}

	GameWindow *sell = barWindow( "ControlBar.wnd:OCLTimerSellButton" );
	if( !barWindowShown( sell ) )
		return NULL;
	const CommandButton *command = (const CommandButton *)GadgetButtonGetData( sell );
	if( command && fixedCommandPlace( command->getCommandType() ) == place )
		return sell;
	return NULL;
}

//-------------------------------------------------------------------------------------------------
Int ControlBar_commandGroup( const CommandButton *command )
{
	switch( command->getCommandType() )
	{
		case GUI_COMMAND_UNIT_BUILD:			return COMMAND_GROUP_PRODUCTION;
		case GUI_COMMAND_EXIT_CONTAINER:	return COMMAND_GROUP_PASSENGER;
		case GUI_COMMAND_DOZER_CONSTRUCT:	break;
		default:													return COMMAND_GROUP_ABILITY;
	}

	const ThingTemplate *structure = command->getThingTemplate();
	if( structure == NULL )
		return COMMAND_GROUP_UTILITY;
	// a fake carries FS_FAKE and nothing else; three of the five are decoys of factories, so the fake
	// set stands on the row the real factories stand on
	if( structure->isKindOf( KINDOF_FS_FACTORY ) || structure->isKindOf( KINDOF_FS_BARRACKS ) ||
			structure->isKindOf( KINDOF_FS_WARFACTORY ) || structure->isKindOf( KINDOF_FS_AIRFIELD ) ||
			structure->isKindOf( KINDOF_COMMANDCENTER ) || structure->isKindOf( KINDOF_FS_FAKE ) )
		return COMMAND_GROUP_PRODUCTION;
	// the demo trap is no FS_ anything, only DEMOTRAP
	if( structure->isKindOf( KINDOF_FS_BASE_DEFENSE ) || structure->isKindOf( KINDOF_DEMOTRAP ) )
		return COMMAND_GROUP_DEFENSE;
	return COMMAND_GROUP_UTILITY;
}

//-------------------------------------------------------------------------------------------------
Int ControlBar_namedCommandPlace( const char *buttonName )
{
	static const struct { const char *name; Int place; } NAMED[] =
	{
		{ "Command_DisarmMinesAtPosition",				COMMAND_PLACE_CLEAR_MINES },
		{ "Command_UpgradeGLAWorkerFakeCommandSet",	COMMAND_PLACE_FAKE_STRUCTURES },
		{ "Command_UpgradeGLAWorkerRealCommandSet",	COMMAND_PLACE_FAKE_STRUCTURES },
		{ "Demo_Command_TertiarySuicide",					COMMAND_PLACE_EXPLOSIVE }
	};
	for( Int each = 0; each < (Int)ARRAY_SIZE( NAMED ); each++ )
		if( strcmp( NAMED[ each ].name, buttonName ) == 0 )
			return NAMED[ each ].place;
	return -1;
}

//-------------------------------------------------------------------------------------------------
static Int freeInRow( const Bool *taken, Int row )
{
	Int free = 0;
	for( Int column = 0; column < COMMAND_PLACE_COLUMNS; column++ )
		free += taken[ row * COMMAND_PLACE_COLUMNS + column ] ? 0 : 1;
	return free;
}

//-------------------------------------------------------------------------------------------------
Bool ControlBar_commandPlaces( const Int *types, const Int *groups, const Int *pinned, Int count, Int *places )
{
	enum { ROWS = COMMAND_PLACE_COUNT / COMMAND_PLACE_COLUMNS };
	// passengers from the bottom right corner outward, a column of the A and Z rows at a time, then
	// along Q from the right.  The places they get are handed out in reading order
	static const Int CORNER[ COMMAND_PLACE_COUNT ] =
	{
		COMMAND_PLACE_H, COMMAND_PLACE_N, COMMAND_PLACE_G, COMMAND_PLACE_B, COMMAND_PLACE_F, COMMAND_PLACE_V,
		COMMAND_PLACE_D, COMMAND_PLACE_C, COMMAND_PLACE_S, COMMAND_PLACE_X, COMMAND_PLACE_A, COMMAND_PLACE_Z,
		COMMAND_PLACE_Y, COMMAND_PLACE_T, COMMAND_PLACE_R, COMMAND_PLACE_E, COMMAND_PLACE_W, COMMAND_PLACE_Q
	};

	Bool taken[ COMMAND_PLACE_COUNT ] = { FALSE };
	Bool fights = FALSE;
	for( Int slot = 0; slot < count; slot++ )
	{
		places[ slot ] = -1;
		fights = fights || types[ slot ] == GUI_COMMAND_ATTACK_MOVE;
	}
	taken[ COMMAND_PLACE_ATTACK ] = taken[ COMMAND_PLACE_HOLD ] = taken[ COMMAND_PLACE_MOVE ] = fights;

	for( Int slot = 0; slot < count; slot++ )
	{
		const Int place = pinned[ slot ] >= 0 ? pinned[ slot ] : fixedCommandPlace( types[ slot ] );
		if( place >= 0 && !taken[ place ] )
		{
			places[ slot ] = place;
			taken[ place ] = TRUE;
		}
	}

	Int passengers = 0;
	Bool builds = FALSE;
	for( Int slot = 0; slot < count; slot++ )
	{
		if( places[ slot ] >= 0 || types[ slot ] == GUI_COMMAND_NONE )
			continue;
		passengers += groups[ slot ] == COMMAND_GROUP_PASSENGER ? 1 : 0;
		builds = builds || groups[ slot ] == COMMAND_GROUP_PRODUCTION;
	}

	Bool corner[ COMMAND_PLACE_COUNT ] = { FALSE };
	for( Int each = 0; each < COMMAND_PLACE_COUNT && passengers > 0; each++ )
	{
		if( !taken[ CORNER[ each ] ] )
		{
			corner[ CORNER[ each ] ] = taken[ CORNER[ each ] ] = TRUE;
			passengers--;
		}
	}
	Int next = 0;
	for( Int slot = 0; slot < count; slot++ )
	{
		if( places[ slot ] >= 0 || types[ slot ] == GUI_COMMAND_NONE || groups[ slot ] != COMMAND_GROUP_PASSENGER )
			continue;
		while( next < COMMAND_PLACE_COUNT && !corner[ next ] )
			next++;
		if( next < COMMAND_PLACE_COUNT )
			places[ slot ] = next++;
	}

	// the rows, one group at a time; a group that outgrows its row goes on in the next row down with
	// room, and only then in the rows above, nearest first, so it still reads in slot order after its
	// own row: a command center's powers run on from A to Z rather than back up beside its dozer
	static const Int GROUPS[] = { COMMAND_GROUP_PRODUCTION, COMMAND_GROUP_DEFENSE, COMMAND_GROUP_UTILITY, COMMAND_GROUP_ABILITY };
	for( Int each = 0; each < (Int)ARRAY_SIZE( GROUPS ); each++ )
	{
		const Int group = GROUPS[ each ];
		const Int own = group == COMMAND_GROUP_ABILITY ? ( builds ? 1 : 0 ) : group;
		Int row = own;
		for( Int slot = 0; slot < count; slot++ )
		{
			if( places[ slot ] >= 0 || types[ slot ] == GUI_COMMAND_NONE || groups[ slot ] != group )
				continue;
			if( freeInRow( taken, row ) == 0 )
			{
				for( Int step = 1; step < 2 * ROWS; step++ )
				{
					const Int other = step < ROWS ? own + step : own - ( step - ROWS + 1 );
					if( other >= 0 && other < ROWS && freeInRow( taken, other ) > 0 )
					{
						row = other;
						break;
					}
				}
			}
			for( Int column = 0; column < COMMAND_PLACE_COLUMNS; column++ )
			{
				const Int place = row * COMMAND_PLACE_COLUMNS + column;
				if( !taken[ place ] )
				{
					places[ slot ] = place;
					taken[ place ] = TRUE;
					break;
				}
			}
		}
	}
	return fights;
}

//-------------------------------------------------------------------------------------------------
void ControlBar_orderKeyPlaces( const Int *places, Int count, Bool fights, Int *keys )
{
	for( Int key = 0; key < ORDER_KEY_EXTRAS; key++ )
		keys[ key ] = -1;
	if( !fights )
		return;

	Bool taken[ COMMAND_PLACE_COUNT ] = { FALSE };
	for( Int slot = 0; slot < count; slot++ )
		if( places[ slot ] >= 0 )
			taken[ places[ slot ] ] = TRUE;
	taken[ COMMAND_PLACE_ATTACK ] = taken[ COMMAND_PLACE_HOLD ] = taken[ COMMAND_PLACE_MOVE ] = TRUE;

	static const Int OWN[ ORDER_KEY_EXTRAS ] = { COMMAND_PLACE_H };
	for( Int key = 0; key < ORDER_KEY_EXTRAS; key++ )
		if( !taken[ OWN[ key ] ] )
			keys[ key ] = OWN[ key ];
	for( Int key = 0; key < ORDER_KEY_EXTRAS; key++ )
		if( keys[ key ] >= 0 )
			taken[ keys[ key ] ] = TRUE;

	for( Int key = 0; key < ORDER_KEY_EXTRAS; key++ )
	{
		if( keys[ key ] >= 0 )
			continue;
		static const Int SPARE[] = { COMMAND_PLACE_B, COMMAND_PLACE_N };
		for( Int each = 0; each < (Int)ARRAY_SIZE( SPARE ) && keys[ key ] < 0; each++ )
			if( !taken[ SPARE[ each ] ] )
				keys[ key ] = SPARE[ each ];
		for( Int place = 0; place < COMMAND_PLACE_COUNT && keys[ key ] < 0; place++ )
			if( !taken[ place ] )
				keys[ key ] = place;
		if( keys[ key ] >= 0 )
			taken[ keys[ key ] ] = TRUE;
	}
}

//-------------------------------------------------------------------------------------------------
void ControlBar::getOrderKeyPlaces( Int *keys ) const
{
	Int places[ MAX_COMMANDS_PER_SET ];
	const Bool fights = getCommandPlaces( places );
	ControlBar_orderKeyPlaces( places, MAX_COMMANDS_PER_SET, fights, keys );
}

//-------------------------------------------------------------------------------------------------
Bool ControlBar::getCommandPlaces( Int *places ) const
{
	// a context without the command group hides the group's parent.  Its buttons stay as the last
	// selection set them and are not on the bar.
	const Bool groupShown = !m_contextParent[ CP_COMMAND ]->winIsHidden();
	Int types[ MAX_COMMANDS_PER_SET ];
	Int groups[ MAX_COMMANDS_PER_SET ];
	Int pinned[ MAX_COMMANDS_PER_SET ];
	for( Int slot = 0; slot < MAX_COMMANDS_PER_SET; slot++ )
	{
		GameWindow *window = m_commandWindows[ slot ];
		const CommandButton *command = ( groupShown && window && !BitTest( window->winGetStatus(), WIN_STATUS_HIDDEN ) )
																	 ? (const CommandButton *)GadgetButtonGetData( window ) : NULL;
		types[ slot ] = command ? command->getCommandType() : GUI_COMMAND_NONE;
		groups[ slot ] = command ? ControlBar_commandGroup( command ) : COMMAND_GROUP_ABILITY;
		pinned[ slot ] = command ? ControlBar_namedCommandPlace( command->getName().str() ) : -1;
	}
	return ControlBar_commandPlaces( types, groups, pinned, MAX_COMMANDS_PER_SET, places );
}

//-------------------------------------------------------------------------------------------------
Int ControlBar::resolveCommandSlot( Int place ) const
{
	Int places[ MAX_COMMANDS_PER_SET ];
	getCommandPlaces( places );
	for( Int slot = 0; slot < MAX_COMMANDS_PER_SET; slot++ )
		if( places[ slot ] == place )
			return slot;
	return SLOT_NOTHING;

}  // end resolveCommandSlot

//-------------------------------------------------------------------------------------------------
ControlBar::PressOutcome ControlBar::peekCommandButtonPress( Int place, GameWindow **button )
{
	*button = NULL;

	const Int slot = resolveCommandSlot( place );
	if( slot == SLOT_NOTHING )
		return PRESS_DOES_NOTHING;

	GameWindow *win = m_commandWindows[ slot ];
	*button = win;
	return BitTest( win->winGetStatus(), WIN_STATUS_ENABLED ) ? PRESS_FIRES : PRESS_IS_REFUSED;

}  // end peekCommandButtonPress

//-------------------------------------------------------------------------------------------------
/** Press the command at a grid place.  Mirrors HotKeyManager::executeHotKey: an empty place does
	nothing at all, an enabled button gets the same GBM_SELECTED the mouse would send, and a
	disabled one just makes the rejection noise.  The places of the shared orders go through the
	orders' own messages instead, see orderAtPlace. */
//-------------------------------------------------------------------------------------------------
void ControlBar::pressCommandButton( Int place )
{
	if( place < 0 || place >= COMMAND_PLACE_COUNT )
		return;

	// the page's stance key stands where no button does
	Int keys[ ORDER_KEY_EXTRAS ];
	getOrderKeyPlaces( keys );
	for( Int key = 0; key < ORDER_KEY_EXTRAS; key++ )
	{
		if( keys[ key ] == place )
		{
			TheInGameUI->pressOrderKey( key );
			return;
		}
	}

	const Int slot = resolveCommandSlot( place );
	GameWindow *win = ( slot == SLOT_NOTHING ) ? NULL : m_commandWindows[ slot ];
	if( win == NULL )
		win = contextButtonAtPlace( place );
	const CommandButton *command = win ? (const CommandButton *)GadgetButtonGetData( win ) : NULL;
	const GameMessage::Type order = orderAtPlace( place );
	if( order != GameMessage::MSG_INVALID && ( command == NULL || fixedCommandPlace( command->getCommandType() ) == place ) )
	{
		TheMessageStream->appendMessage( order );
		return;
	}

	if( win == NULL )
		return;

	if( BitTest( win->winGetStatus(), WIN_STATUS_ENABLED ) )
	{
		TheWindowManager->winSendSystemMsg( win->winGetParent(), GBM_SELECTED,
																						(WindowMsgData)win, win->winGetWindowId() );

		if( !GlassSound_window( win, GLASS_SOUND_FOR_PRESS ) )
		{
			AudioEventRTS buttonClick( "GUIClick" );
			if( TheAudio )
				TheAudio->addAudioEvent( &buttonClick );
		}
	}
	else
	{
		AudioEventRTS disabledClick( "GUIClickDisabled" );
		if( TheAudio )
			TheAudio->addAudioEvent( &disabledClick );
	}

}  // end pressCommandButton

/* LOGIC-THREAD.md phase 2, M2: what the tick asks of the bar waits here for LogicThread::runTick to
	 call flushLogicCalls on the main thread.  Keyed on isInGameLogicUpdate rather than on the thread, so
	 -logicthread 0 and 1 run one path, as the drawables' deferred work does. */
static Bool s_logicMarkedUIDirty = FALSE;
static std::vector< std::function<void()> > s_logicCalls;

//-------------------------------------------------------------------------------------------------
void ControlBar::callFromLogic( const std::function<void()>& call )
{
	if( TheGameLogic->isInGameLogicUpdate() )
		s_logicCalls.push_back( call );
	else
		call();
}

//-------------------------------------------------------------------------------------------------
void ControlBar::flushLogicCalls( void )
{
	// a call may queue nothing more: none of them runs inside a tick
	for( size_t i = 0; i < s_logicCalls.size(); ++i )
		s_logicCalls[ i ]();
	s_logicCalls.clear();

	if( s_logicMarkedUIDirty )
	{
		s_logicMarkedUIDirty = FALSE;
		TheControlBar->markUIDirty();
	}
}

/// mark the UI as dirty so the context of everything is re-evaluated
void ControlBar::markUIDirty( void )
{
	if( TheGameLogic->isInGameLogicUpdate() )
	{
		s_logicMarkedUIDirty = TRUE;
		return;
	}

	LOGIC_CENSUS( CENSUS_CONTROLBAR );
  m_UIDirty = TRUE;

#if defined( _INTERNAL ) || defined( _DEBUG )
	UnsignedInt now = TheGameLogic->getFrame();
	if( now == m_lastFrameMarkedDirty )
	{
		//Do nothing.
	}
	else if( now == m_lastFrameMarkedDirty + 1 )
	{
		m_consecutiveDirtyFrames++;
	}
	else
	{
		m_consecutiveDirtyFrames = 1;
	}
	m_lastFrameMarkedDirty = now;

	if( m_consecutiveDirtyFrames > 20 )
	{
		DEBUG_CRASH( ("Serious flaw in interface system! Either new code or INI has caused the interface to be marked dirty every frame. This problem actually causes the interface to completely lockup not allowing you to click normal game buttons.") );
	}

#endif
}


//-------------------------------------------------------------------------------------------------
/** Whose promotion screen is being shown.  Playing, it is your own and nothing else.
	*
	* Watching - an observer, or a player knocked out who stayed to watch - the screen used to be
	* populated with the watcher's own player, who owns no command sets at all, so the whole screen
	* came up blank.  It follows the field instead: whatever is selected names its owner, and with
	* nothing selected it is the player being watched, or the first side still in the match. */
//-------------------------------------------------------------------------------------------------
/** The player a watcher has picked out by clicking one of his things, NULL when nothing is
	* selected or the selection belongs to nobody who is still playing.  It is what narrows the
	* whole screen to one player: the side the bar wears and whose promotion screen the key opens. */
Player *ControlBar::getSelectedPlayer( void )
{
	if( ThePlayerList->getLocalPlayer()->isPlayerActive() )
		return NULL;

	const DrawableList *selection = TheInGameUI->getAllSelectedDrawables();
	if( selection == NULL || selection->empty() )
		return NULL;

	Object *selected = selection->front()->getObject();
	Player *owner = selected ? selected->getControllingPlayer() : NULL;
	if( owner == NULL || !owner->isPlayableSide() || !owner->isPlayerActive() )
		return NULL;

	return owner;
}

//-------------------------------------------------------------------------------------------------
/** Watching, the selection drives the bar's contents: clicking a unit watches its owner and his
	* panel comes up, clicking empty ground puts everybody back.  The bar itself stays ControlBar Pro's
	* observer bar throughout, as the owner asked; it no longer changes into the watched side's. */
//-------------------------------------------------------------------------------------------------
void ControlBar::updateWatchedPlayer( void )
{
	Player *selected = getSelectedPlayer();
	if( selected == m_watchedSelection )
		return;

	watchPlayer( selected );

	// the general's stars open the promotion screen of the player who is selected, and there is
	// nobody's to open with nothing selected
	static NameKeyType buttonGeneralID = NAMEKEY( "ControlBar.wnd:ButtonGeneral" );
	GameWindow *buttonGeneral = TheWindowManager->winGetWindowFromId( NULL, buttonGeneralID );
	if( buttonGeneral )
		buttonGeneral->winEnable( selected != NULL );
}

void ControlBar::watchPlayer( Player *player )
{
	setObserverLookAtPlayer( player );

	if( player )
		showObserverPlayerInfo();
	else
		showObserverPlayerList();

	// a seat clicked at the top clears the selection before it gets here, so what is selected is
	// read again rather than taken from the caller
	m_watchedSelection = getSelectedPlayer();
}

Player *ControlBar::getWatchedPlayer( void )
{
	Player *local = ThePlayerList->getLocalPlayer();
	if( local->isPlayerActive() )
		return local;

	Player *selected = getSelectedPlayer();
	if( selected )
		return selected;

	if( m_observerLookAtPlayer )
		return m_observerLookAtPlayer;

	for( Int i = 0; i < ThePlayerList->getPlayerCount(); i++ )
	{
		Player *candidate = ThePlayerList->getNthPlayer( i );
		if( candidate != local && candidate->isPlayerActive() && candidate->isPlayableSide() )
			return candidate;
	}

	return local;
}

/** Puts one rank's command set on its windows, slot i on window i.  Every promotion screen numbers its
	* windows down the columns the same way, so a set's empty slots and its columns are the ones its
	* author laid out.  The caller has hidden every window. */
void ControlBar::populatePurchaseScienceRank( Player *player, const CommandSet *commandSet, GameWindow **windows, Int windowCount )
{
	for( Int i = 0; i < windowCount; i++ )
	{
		const CommandButton *commandButton = commandSet->getCommandButton( i );
		GameWindow *window = windows[ i ];

		if( commandButton == NULL || BitTest( commandButton->getOptions(), SCRIPT_ONLY ) )
			continue;

		window->winHide( FALSE );
		window->winEnable( FALSE );
		setControlCommand( window, commandButton );
		if( commandButton->getScienceVec().empty() )
			continue;

		ScienceType science = commandButton->getScienceVec()[ 0 ];
		if( player->isScienceDisabled( science ) )
			continue;
		if( player->isScienceHidden( science ) )
		{
			window->winHide( TRUE );
			continue;
		}
		if( !player->hasScience( science ) && TheScienceStore->playerHasPrereqsForScience( player, science ) && TheScienceStore->getSciencePurchaseCost( science ) <= player->getSciencePurchasePoints() )
			window->winEnable( TRUE );
		if( player->hasScience( science ) )
			window->winSetStatus( WIN_STATUS_ALWAYS_COLOR );
		else
			window->winClearStatus( WIN_STATUS_ALWAYS_COLOR );
		if( !TheScienceStore->playerHasRootPrereqsForScience( player, science ) )
			window->winHide( TRUE );
	}
}

void ControlBar::populatePurchaseScience( Player* player )
{
//	TheInGameUI->deselectAllDrawables();

	const CommandSet *commandSet1;
	const CommandSet *commandSet3;
	const CommandSet *commandSet8;
	Int i;
	if(TheScriptEngine->isGameEnding())
		return;
	// get command set
	if(!player ||!player->getPlayerTemplate() || player->getPlayerTemplate()->getPurchaseScienceCommandSetRank1().isEmpty() || 
			player->getPlayerTemplate()->getPurchaseScienceCommandSetRank3().isEmpty() ||
			player->getPlayerTemplate()->getPurchaseScienceCommandSetRank8().isEmpty())
		return;
	commandSet1 = TheControlBar->findCommandSet(player->getPlayerTemplate()->getPurchaseScienceCommandSetRank1()); // TEMP WILL CHANGE TO PROPER WAY ONCE WORKING
	commandSet3 = TheControlBar->findCommandSet(player->getPlayerTemplate()->getPurchaseScienceCommandSetRank3()); // TEMP WILL CHANGE TO PROPER WAY ONCE WORKING
	commandSet8 = TheControlBar->findCommandSet(player->getPlayerTemplate()->getPurchaseScienceCommandSetRank8()); // TEMP WILL CHANGE TO PROPER WAY ONCE WORKING

	for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_1; i++ )
		m_sciencePurchaseWindowsRank1[i]->winHide(TRUE);
	for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_3; i++ )
		m_sciencePurchaseWindowsRank3[i]->winHide(TRUE);
	for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_8; i++ )
		m_sciencePurchaseWindowsRank8[i]->winHide(TRUE);


	// if no command set match is found hide all the buttons
	if( commandSet1 == NULL ||
			commandSet3 == NULL ||
			commandSet8 == NULL )
		return;

	populatePurchaseScienceRank( player, commandSet1, m_sciencePurchaseWindowsRank1, MAX_PURCHASE_SCIENCE_RANK_1 );
	populatePurchaseScienceRank( player, commandSet3, m_sciencePurchaseWindowsRank3, MAX_PURCHASE_SCIENCE_RANK_3 );
	populatePurchaseScienceRank( player, commandSet8, m_sciencePurchaseWindowsRank8, MAX_PURCHASE_SCIENCE_RANK_8 );

	//
	// Somebody else's screen is a read-out, not a shop: a watcher sees what that general has bought
	// and what is still open to him, and cannot press any of it.
	//
	if( player != ThePlayerList->getLocalPlayer() )
	{
		for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_1; i++ )
			m_sciencePurchaseWindowsRank1[ i ]->winEnable( FALSE );
		for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_3; i++ )
			m_sciencePurchaseWindowsRank3[ i ]->winEnable( FALSE );
		for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_8; i++ )
			m_sciencePurchaseWindowsRank8[ i ]->winEnable( FALSE );
	}

	GameWindow *win = NULL;
	UnicodeString tempUS;
	win = TheWindowManager->winGetWindowFromId( m_contextParent[ CP_PURCHASE_SCIENCE ], TheNameKeyGenerator->nameToKey( "GeneralsExpPoints.wnd:StaticTextRankPointsAvailable" ) );
	if(win)
	{
		tempUS.format(u"%d", player->getSciencePurchasePoints());
		GadgetStaticTextSetText(win, tempUS);
	}
	
// redundant to StaticTextTitle in the Zero Hour context
/*
	win = TheWindowManager->winGetWindowFromId( m_contextParent[ CP_PURCHASE_SCIENCE ], TheNameKeyGenerator->nameToKey( "GeneralsExpPoints.wnd:StaticTextLevel" ) );
	if(win)
	{
		tempUS.format(TheGameText->fetch("SCIENCE:Rank"), player->getRankLevel());
		GadgetStaticTextSetText(win, tempUS);
	}
*/
	
	// hash the name once, not on every render frame this panel is open
	static const NameKeyType key_progressBarExperience = TheNameKeyGenerator->nameToKey( "GeneralsExpPoints.wnd:ProgressBarExperience" );
	win = TheWindowManager->winGetWindowFromId( m_contextParent[ CP_PURCHASE_SCIENCE ], key_progressBarExperience );
	if(win)
	{
		GadgetProgressBarSetProgress(win, player->getRankProgressPercent());
	}

	win = TheWindowManager->winGetWindowFromId( m_contextParent[ CP_PURCHASE_SCIENCE ], TheNameKeyGenerator->nameToKey( "GeneralsExpPoints.wnd:StaticTextTitle" ) );
	if(win)
	{
		AsciiString tempAs;

		tempAs.format("SCIENCE:Rank%d", player->getRankLevel());
		GadgetStaticTextSetText(win, TheGameText->fetch(tempAs));
	}
	
	
	//
	// to avoid a one frame delay where windows may become enabled/disabled, run the update
	// at once to get it all in the correct state immediately
	//
	updateContextPurchaseScience();
/*
	// get the side select buttons
	GameWindow* win = m_contextParent[ CP_PURCHASE_SCIENCE ];

	Color color = GameMakeColor(255, 255, 255, 255);

	/// @todo srj -- evil hack testing code. do not imitate.
	ScienceVec purchasable, potential;
	TheScienceStore->getPurchasableSciences(player, purchasable, potential);
	GadgetListBoxReset(win);
	for (ScienceVec::const_iterator it = purchasable.begin(); it != purchasable.end(); ++it)
	{
		ScienceType st = *it;
		UnicodeString u;
		u.translate(TheScienceStore->getInternalNameForScience(st));
		GadgetListBoxAddEntryText(win, u, color, -1, -1);
	}
	for (ScienceVec::const_iterator it2 = potential.begin(); it2 != potential.end(); ++it2)
	{
		ScienceType st = *it2;
		AsciiString foo = "(Not Yet)";
		foo.concat(TheScienceStore->getInternalNameForScience(st));
		UnicodeString u;
		u.translate(foo);
		GadgetListBoxAddEntryText(win, u, color, -1, -1);
	}
	GadgetListBoxAddEntryText(win, UnicodeString(L"Cancel"), color, -1, -1);*/

}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void ControlBar::updateContextPurchaseScience( void )
{
	GameWindow *win =NULL;
	Player *player = getWatchedPlayer();
	// hash the name once, not on every render frame this panel is open
	static const NameKeyType key_progressBarExperience = TheNameKeyGenerator->nameToKey( "GeneralsExpPoints.wnd:ProgressBarExperience" );
	win = TheWindowManager->winGetWindowFromId( m_contextParent[ CP_PURCHASE_SCIENCE ], key_progressBarExperience );
	if(win)
	{
		GadgetProgressBarSetProgress(win, player->getRankProgressPercent());
	}

//	win = TheWindowManager->winGetWindowFromId( m_contextParent[ CP_PURCHASE_SCIENCE ], TheNameKeyGenerator->nameToKey( "ControlBar.wnd:TextEntryGeneralName" ) );
//	if(win)
//	{
//		UnicodeString temp = GadgetTextEntryGetText(win);
//		if(temp.compare(player->getGeneralName()) != 0)
//			player->setGeneralName(temp);
//	}
/*
	/// @todo srj -- evil hack testing code. do not imitate.
	Object *obj = m_currentSelectedDrawable->getObject();

	if( obj == NULL )
		return;

	// sanity
	if( obj->isKindOf( KINDOF_COMMANDCENTER ) == FALSE )
		switchToContext( CB_CONTEXT_NONE, NULL );
	
	GameWindow* win = m_contextParent[ CP_PURCHASE_SCIENCE ];

	Int selected;
	GadgetListBoxGetSelected( win, &selected );
	if( selected != -1 )
	{
		UnicodeString usci = GadgetListBoxGetText( win, selected, 0 );
		AsciiString sci;
		sci.translate(usci);
		ScienceType st = usci.getCharAt(0) == '(' ? SCIENCE_INVALID : TheScienceStore->getScienceFromInternalName(sci);

		if (st != SCIENCE_INVALID)
		{
			GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_PURCHASE_SCIENCE );
			msg->appendIntegerArgument( st );
		}

		switchToContext( CB_CONTEXT_NONE, NULL );
	}
*/

}

//-------------------------------------------------------------------------------------------------
/** parse command definition */
//-------------------------------------------------------------------------------------------------
void CommandButton::parseCommand( INI* ini, void *instance, void *store, const void *userData )
{
	const char *token = ini->getNextToken();
	Int i;

	for( i = 0; TheGuiCommandNames[ i ]; i++ )
	{

		if( strcasecmp( TheGuiCommandNames[ i ], token ) == 0 )
		{

			GUICommandType *command = (GUICommandType *)store;
			*command = (GUICommandType)i;
			return;

		}  // end if

	}  // end for i

	// if we're here the command was not found
	throw INI_INVALID_DATA;

}  // end parseCommand

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
CommandButton::CommandButton( void )
{

	m_command = GUI_COMMAND_NONE;
	m_thingTemplate = NULL;
	m_upgradeTemplate = NULL;
	m_weaponSlot = PRIMARY_WEAPON;
	m_maxShotsToFire = 0x7fffffff;	// huge number
	m_science.clear();
	m_specialPower = NULL;
	m_buttonImage = NULL;

	//Code renderer handles these states now.
	//m_disabledImage = NULL;
	//m_hiliteImage = NULL;
	//m_pushedImage = NULL;

	m_flashCount = 0;

	// Added by Sadullah Nader
	// The purpose is to initialize these variable to values that are zero or empty

	m_conflictingLabel.clear();
	m_cursorName.clear();
	m_descriptionLabel.clear();
	m_invalidCursorName.clear();
	m_name.clear();
	m_options = 0;
	m_purchasedLabel.clear();
	m_textLabel.clear();

	// End Add
	
	m_window = NULL;
	m_commandButtonBorder = COMMAND_BUTTON_BORDER_NONE;
	//m_prev = NULL;
	m_next = NULL;			
	m_radiusCursor = RADIUSCURSOR_NONE;													
	
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
CommandButton::~CommandButton( void )
{
	
}

//-------------------------------------------------------------------------------------------------
Bool CommandButton::isValidRelationshipTarget(Relationship r) const
{
	UnsignedInt mask = 0;
	if (r == ENEMIES) mask |= NEED_TARGET_ENEMY_OBJECT;
	else if (r == ALLIES) mask |= NEED_TARGET_ALLY_OBJECT;
	else if (r == NEUTRAL) mask |= NEED_TARGET_NEUTRAL_OBJECT;

	return (m_options & mask) != 0;
}

//-------------------------------------------------------------------------------------------------
Bool CommandButton::isValidObjectTarget(const Player* sourcePlayer, const Object* targetObj) const
{
	if (!sourcePlayer || !targetObj)
		return false;

	Relationship r = sourcePlayer->getRelationship(targetObj->getTeam());

	return isValidRelationshipTarget(r);
}

//-------------------------------------------------------------------------------------------------
Bool CommandButton::isValidObjectTarget(const Object* sourceObj, const Object* targetObj) const
{
	if (!sourceObj || !targetObj)
		return false;

	Relationship r = sourceObj->getRelationship(targetObj);

	return isValidRelationshipTarget(r);
}

//-------------------------------------------------------------------------------------------------
Bool CommandButton::isValidToUseOn(const Object *sourceObj, const Object *targetObj, const Coord3D *targetLocation, CommandSourceType commandSource) const
{
	if (m_upgradeTemplate) {
		// @todo: Make a const version of pui. We're not altering the production queue, so this const-cast
		// is okay.
		ProductionUpdateInterface *pui = const_cast<Object*>(sourceObj)->getProductionUpdateInterface();
		if (pui) {
			const ProductionEntry *pe = pui->firstProduction();
			while (pe) {
				if (pe->getProductionUpgrade() != NULL) 
					return false;
				pe = pui->nextProduction(pe);
			}
			return sourceObj->affectedByUpgrade(m_upgradeTemplate) && !sourceObj->hasUpgrade(m_upgradeTemplate);
		}
		// No ProductionUpdateInterface means we can't do this.
		return false;
	}

	if( BitTest( m_options, COMMAND_OPTION_NEED_OBJECT_TARGET ) && !targetObj ) 
	{
		return false;
	}

	Coord3D pos;
	if( targetLocation )
	{
		pos.set( targetLocation );
	}

	if( BitTest( m_options, NEED_TARGET_POS ) && !targetLocation ) 
	{
		if( targetObj )
		{
			pos.set( targetObj->getPosition() );
		}
		else
		{
			return false;
		}
	}
	
	if( BitTest( m_options, COMMAND_OPTION_NEED_OBJECT_TARGET ) ) 
	{
		return TheActionManager->canDoSpecialPowerAtObject( sourceObj, targetObj, commandSource, m_specialPower, m_options, false );
	}

	if( BitTest( m_options, NEED_TARGET_POS ) ) 
	{
		return TheActionManager->canDoSpecialPowerAtLocation( sourceObj, &pos, commandSource, m_specialPower, NULL, m_options, false );
	}

	return TheActionManager->canDoSpecialPower( sourceObj, m_specialPower, commandSource, m_options, false );
}

//-------------------------------------------------------------------------------------------------
Bool CommandButton::isReady(const Object *sourceObj) const
{
	SpecialPowerModuleInterface *mod = sourceObj->getSpecialPowerModule( m_specialPower );
	if( mod && mod->getPercentReady() == 1.0f ) 
		return true;
	
	if (m_upgradeTemplate && sourceObj->affectedByUpgrade(m_upgradeTemplate) && !sourceObj->hasUpgrade(m_upgradeTemplate))
		return true;

	return false;
}

//-------------------------------------------------------------------------------------------------
Bool CommandButton::isValidObjectTarget(const Drawable* source, const Drawable* target) const
{
	return isValidObjectTarget(source ? source->getObject() : NULL, target ? target->getObject() : NULL);
}

///////////////////////////////////////////////////////////////////////////////////////////////////
// CommandSet /////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

//-------------------------------------------------------------------------------------------------
/** These are the fields you can define in a command set, they correspond to physical
	* buttons in the GUI */
//-------------------------------------------------------------------------------------------------
const FieldParse CommandSet::m_commandSetFieldParseTable[] = 
{
	
	{ "1",			CommandSet::parseCommandButton, (void *)0,		offsetof( CommandSet, m_command ) },
	{ "2",			CommandSet::parseCommandButton, (void *)1,		offsetof( CommandSet, m_command ) },
	{ "3",			CommandSet::parseCommandButton, (void *)2,		offsetof( CommandSet, m_command ) },
	{ "4",			CommandSet::parseCommandButton, (void *)3,		offsetof( CommandSet, m_command ) },
	{ "5",			CommandSet::parseCommandButton, (void *)4,		offsetof( CommandSet, m_command ) },
	{ "6",			CommandSet::parseCommandButton, (void *)5,		offsetof( CommandSet, m_command ) },
	{ "7",			CommandSet::parseCommandButton, (void *)6,		offsetof( CommandSet, m_command ) },
	{ "8",			CommandSet::parseCommandButton, (void *)7,		offsetof( CommandSet, m_command ) },
	{ "9",			CommandSet::parseCommandButton, (void *)8,		offsetof( CommandSet, m_command ) },
	{ "10",			CommandSet::parseCommandButton, (void *)9,		offsetof( CommandSet, m_command ) },
	{ "11",			CommandSet::parseCommandButton, (void *)10,		offsetof( CommandSet, m_command ) },
	{ "12",			CommandSet::parseCommandButton, (void *)11,		offsetof( CommandSet, m_command ) },
	{ "13",			CommandSet::parseCommandButton, (void *)12,		offsetof( CommandSet, m_command ) },
	{ "14",			CommandSet::parseCommandButton, (void *)13,		offsetof( CommandSet, m_command ) },
	{ "15",			CommandSet::parseCommandButton, (void *)14,		offsetof( CommandSet, m_command ) },
	{ "16",			CommandSet::parseCommandButton, (void *)15,		offsetof( CommandSet, m_command ) },
	{ "17",			CommandSet::parseCommandButton, (void *)16,		offsetof( CommandSet, m_command ) },
	{ "18",			CommandSet::parseCommandButton, (void *)17,		offsetof( CommandSet, m_command ) },
	{ NULL,			NULL,														 NULL,				0	}  // keep this last

};

//-------------------------------------------------------------------------------------------------
Bool CommandButton::isContextCommand() const
{
	return BitTest( m_options, CONTEXTMODE_COMMAND );
}

//-------------------------------------------------------------------------------------------------
// bleah. shouldn't be const, but is. sue me. (srj)
void CommandButton::copyImagesFrom( const CommandButton *button, Bool markUIDirtyIfChanged ) const
{
	if( m_buttonImage != button->getButtonImage() )
	{
		m_buttonImage = button->getButtonImage();

		//Code renderer handles these states now.
		//m_disabledImage = button->getDisabledImage();
		//m_hiliteImage = button->getHiliteImage();
		//m_pushedImage = button->getPushedImage();

		if( markUIDirtyIfChanged )
		{
			TheControlBar->markUIDirty();
		}
	}
}

//-------------------------------------------------------------------------------------------------
// bleah. shouldn't be const, but is. sue me. (Kris) -snork!
void CommandButton::copyButtonTextFrom( const CommandButton *button, Bool shortcutButton, Bool markUIDirtyIfChanged ) const
{
	//This function was added to change the strings when you upgrade from a DaisyCutter to a MOAB. All other special
	//powers are the same.
	Bool change = FALSE;
	if( shortcutButton )
	{
		//Not the best code, but conflicting label means shortcut label (most won't have any string specified).
		if( button->getConflictingLabel().isNotEmpty() && m_textLabel.compare( button->getConflictingLabel() ) )
		{
			m_textLabel = button->getConflictingLabel();
			change = TRUE;
		}
	}
	else
	{	
		//Copy the text from the purchase science button if it exists (most won't).
		if( button->getTextLabel().isNotEmpty() && m_textLabel.compare( button->getTextLabel() ) )
		{
			m_textLabel = button->getTextLabel();
			change = TRUE;
		}
	}
	if( button->getDescriptionLabel().isNotEmpty() && m_descriptionLabel.compare( button->getDescriptionLabel() ) )
	{
		m_descriptionLabel = button->getDescriptionLabel();
		change = TRUE;
	}
	if( markUIDirtyIfChanged && change )
	{
		TheControlBar->markUIDirty();
	}
}

//-------------------------------------------------------------------------------------------------
/** Parse a single command button definition */
//-------------------------------------------------------------------------------------------------
void CommandSet::parseCommandButton( INI* ini, void *instance, void *store, const void *userData )
{
	const char *token = ini->getNextToken();

	// get find the command button from this name
	const CommandButton *commandButton = TheCommandStore->findCommandButton( AsciiString( token ) );
	// get the index to store the command at, and the command array itself
	const CommandButton **buttonArray = (const CommandButton **)store;
	Int buttonIndex = (Int)(intptr_t)userData;

	if( commandButton == NULL )
	{
		/* A CommandButton.ini can lack a button a CommandSet names, and the unknown name threw and
			 stopped the game at start.  The slot keeps what it held: empty for a new set and for a
			 patched one, which parseCommandSetDefinition clears first, the parent's button for a map.ini
			 override, which starts as a copy.  Every reader already passes over an empty slot, and the
			 outcome depends only on the files, which are in the INI and map checksums. */
		DEBUG_LOG(( "[LINE: %d - FILE: '%s'] CommandSet %s slot %d names unknown button '%s'; the slot is skipped.\n",
								ini->getLineNum(), ini->getFilename().str(), ((CommandSet *)instance)->getName().str(),
								buttonIndex + 1, token ));
		return;
	}  // end if

	// sanity
	DEBUG_ASSERTCRASH( buttonIndex < MAX_COMMANDS_PER_SET, ("parseCommandButton: button index '%d' out of range\n", 
										 buttonIndex) );

	// save it
	buttonArray[ buttonIndex ] = commandButton;

}  // end parseCommand

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
CommandSet::CommandSet(const AsciiString& name) :
	m_name(name),
	m_next(NULL)
{
	friend_clearCommands();
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void CommandSet::friend_clearCommands()
{
	for( Int i = 0; i < MAX_COMMANDS_PER_SET; i++ )
		m_command[ i ] = NULL;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
const CommandButton* CommandSet::getCommandButton(Int i) const 
{ 
	const CommandButton* button;
  // Check for TheGameLogic == null, cause it is in Worldbuilder, and wb gets command bar info. jba.
	if (TheGameLogic && TheGameLogic->findControlBarOverride(m_name, i, button))
		return button;

	return m_command[i]; 
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void CommandSet::friend_addToList(CommandSet** listHead)
{
	m_next = *listHead;
	*listHead = this;
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
CommandSet::~CommandSet( void )
{

}  // end ~CommandSet

///////////////////////////////////////////////////////////////////////////////////////////////////
// ControlBar /////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
ControlBar::ControlBar( void )
{
	Int i;
	m_controlBarSchemeManager = NULL;
	m_isObserverCommandBar = FALSE;
	m_observerLookAtPlayer = NULL;
	m_watchedSelection = NULL;
	m_currentControlBarStage = CONTROL_BAR_STAGE_DEFAULT;
	m_buildToolTipLayout = NULL;
	m_showBuildToolTipLayout = FALSE;

	// Added By Sadullah Nader
	// initializing vars to zero
	m_animateDownWin1Pos.x = m_animateDownWin1Pos.y = 0;
	m_animateDownWin1Size.x = m_animateDownWin1Size.y = 0;
	m_animateDownWin2Pos.x = m_animateDownWin2Pos.y = 0;
	m_animateDownWin2Size.x = m_animateDownWin2Size.y = 0;

	m_animateDownWindow = NULL;
	m_animTime = 0;

	m_currContext = CB_CONTEXT_NONE;
	m_defaultControlBarPosition.x = m_defaultControlBarPosition.y = 0;
	m_genStarFlash = FALSE;
	m_purchaseScienceOpen = FALSE;
	m_purchaseScienceEditShown = FALSE;
	m_purchaseScienceEditWasOpen = FALSE;
  m_genStarOff = NULL;
	m_genStarOn  = NULL;
	m_UIDirty    = FALSE;
	//
	m_buildUpClockColor = GameMakeColor(0,0,0,100);
	m_commandBarBorderColor = GameMakeColor(0,0,0,100);
	for( i = 0; i < NUM_CONTEXT_PARENTS; i++ )
		m_contextParent[ i ] = NULL;
	// an empty panel is a panel with no plate, which is what the builder tool wants
	for( i = 0; i < CB_PANEL_COUNT; i++ )
	{
		m_panelRect[ i ].lo.x = m_panelRect[ i ].lo.y = 0;
		m_panelRect[ i ].hi.x = m_panelRect[ i ].hi.y = 0;
	}
	m_panelOrigin.x = m_panelOrigin.y = 0;
	for( i = 0; i < MAX_COMMANDS_PER_SET; i++ )
	{
		m_commandWindows[ i ] = NULL;
		m_commandUpgradeRank[ i ] = -1;
		m_glassCrestHalf = 0.0f;
	// removed from multiplayer branch
		//m_commandMarkers[ i ] = NULL;
	}

	for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_1; i++ )
		m_sciencePurchaseWindowsRank1[i] = NULL;
	for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_3; i++ )
		m_sciencePurchaseWindowsRank3[i] = NULL;
	for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_8; i++ )
		m_sciencePurchaseWindowsRank8[i] = NULL;

	for( i = 0; i < MAX_SPECIAL_POWER_SHORTCUTS; i++ )
	{
		m_specialPowerShortcutButtons[i] = NULL;
		m_specialPowerShortcutButtonParents[i] = NULL;
	}

	m_specialPowerShortcutParent = NULL;
	m_specialPowerShortcutRow = -1;
	m_specialPowerShortcutRowMs = 0;
	m_purchaseScienceColumn = -1;
	m_purchaseScienceColumnMs = 0;
	m_specialPowerLayout = NULL;
	m_scienceLayout = NULL;
	m_rightHUDWindow = NULL;
	m_rightHUDCameoWindow = NULL;
	for( i = 0; i < MAX_RIGHT_HUD_UPGRADE_CAMEOS; i++ )
		m_rightHUDUpgradeCameos[i];
	m_rightHUDUnitSelectParent = NULL;
	m_communicatorButton = NULL;
	m_currentSelectedDrawable = NULL;
	m_currContext = CB_CONTEXT_NONE;
	m_upgradeSpreadFrame = 0;
	m_upgradeSpreadEntries = 0;
	for( i = 0; i < UPGRADE_SPREAD_MAX; i++ )
	{
		m_upgradeSpreadID[ i ] = INVALID_ID;
		m_upgradeSpreadCount[ i ] = 0;
	}
	for( i = 0; i < MAX_MULTI_SELECT_GROUPS; i++ )
	{
		m_multiSelectGroupTemplate[ i ] = NULL;
		m_multiSelectGroupSize[ i ] = 0;
		m_multiSelectGroupFirst[ i ] = INVALID_DRAWABLE_ID;
	}
	m_multiSelectGroupCount = 0;
	m_multiSelectFocus = 0;
	m_rallyPointDrawableID = INVALID_DRAWABLE_ID;
	m_standInBuilderID = INVALID_DRAWABLE_ID;
	m_displayedConstructPercent = -1.0f;
	m_displayedOCLTimerSeconds = 0;
	m_displayedQueueCount = 0;
	resetBuildQueueData();
	resetContainData();
	m_lastRecordedInventoryCount = 0;
	
	m_videoManager = NULL;
	m_animateWindowManager = NULL;
	m_generalsScreenAnimate = NULL;
	m_animateWindowManagerForGenShortcuts = NULL;
	m_flash = FALSE;
	m_toggleButtonUpIn = NULL;
	m_toggleButtonUpOn = NULL;
	m_toggleButtonUpPushed = NULL;
	m_toggleButtonDownIn = NULL;
	m_toggleButtonDownOn = NULL;
	m_toggleButtonDownPushed = NULL;
	
	m_generalButtonEnable = NULL;
	m_generalButtonHighlight = NULL;
	m_genArrow = NULL;
	m_sideSelectAnimateDown = FALSE;
	updateCommanBarBorderColors(GAME_COLOR_UNDEFINED,GAME_COLOR_UNDEFINED,GAME_COLOR_UNDEFINED,GAME_COLOR_UNDEFINED);
	m_radarAttackGlowWindow = NULL;
	m_remainingRadarAttackGlowFrames = 0;
	m_trayLaidOutMask = TRAY_NOT_LAID_OUT;
	m_trayLaidOutFor = NULL;
	m_trayFramePlaced = FALSE;
	m_radarFitWidth = m_radarFitHeight = 0.0f;
	m_radarColumnShift = 0;
	for( Int fit = 0; fit < RADAR_FIT_COUNT; fit++ )
		m_radarFitBox[ fit ].lo.x = m_radarFitBox[ fit ].lo.y = m_radarFitBox[ fit ].hi.x = m_radarFitBox[ fit ].hi.y = 0;

#if defined( _INTERNAL ) || defined( _DEBUG )
	m_lastFrameMarkedDirty = 0;
	m_consecutiveDirtyFrames = 0;
#endif

}  // end ControlBar

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
ControlBar::~ControlBar( void )
{

	if (m_rightHUDCameoWindow && m_rightHUDCameoWindow->winGetUserData())
		delete m_rightHUDCameoWindow->winGetUserData();

	// the layouts, the animation managers and every window pointer, in one place
	shutdownWindows();

	m_genArrow = NULL;

	if( m_controlBarSchemeManager )
		delete m_controlBarSchemeManager;
	m_controlBarSchemeManager = NULL;

}  // end ~ControlBar
void ControlBarPopupDescriptionUpdateFunc( WindowLayout *layout, void *param );

//-------------------------------------------------------------------------------------------------
// Three-panel control bar layout -----------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
//
// ControlBar.wnd is authored at 800x600 and GameWindowManagerScript stretches every coordinate by
// the display size over that, separately in x and y.  On a 16:9 screen that is a 1.33x horizontal
// smear: square cameos come out as rectangles and one strip eats the whole bottom of the screen.
// layoutPanels throws the stretch away.  It recovers each window's authored rectangle, then puts it
// back at ONE uniform scale inside one of three panels - radar hard left, command grid centred,
// selection hard right.  Nothing is distorted and the world shows through the two gaps.
//

static const Real CONTROL_BAR_DESIGN_W = 800.0f;
static const Real CONTROL_BAR_DESIGN_H = 600.0f;
static const Real CONTROL_BAR_DESIGN_TOP = 404.0f;		///< the highest any panel reaches

//
// Every rectangle below was measured off the artwork rather than off the screen, and the artwork
// stops a pixel or two inside its own edges: two of the nine plates start at design x 1 rather than
// 0, two more end at 798 rather than 800, and seven of the nine end at y 597 to 599 rather than 600.
// Multiplied up that is a hairline of battlefield down both sides of the screen and along the
// bottom.  Anything this close to an edge is that edge.
//
static const Int CONTROL_BAR_EDGE_SNAP = 4;		///< design units

//
// The authored 800x600 rectangle each panel covers, art and all - the three plate rectangles below
// unioned over the three sides, run down to the bottom edge of the screen.  It is what the panel's
// input-blocking pane becomes, so a click on the artwork does not reach the world behind it.
//
static const IRegion2D thePanelDesignRect[ ControlBar::CB_PANEL_COUNT ] =
{
	{ {   0, 410 }, { 216, 600 } },		// CB_PANEL_LEFT   - radar
	{ { 167, 417 }, { 624, 600 } },		// CB_PANEL_CENTER - money, power, toolbar column, command grid
	{ { 609, 421 }, { 800, 600 } },		// CB_PANEL_RIGHT  - selection portrait and the general's tabs
};

/// where each panel is pinned: the fraction of the screen its anchor lands on...
static const Real thePanelAnchorFraction[ ControlBar::CB_PANEL_COUNT ] = { 0.0f, 0.5f, 1.0f };
/// ...and which authored x that anchor is, so at 4:3 the three plates reassemble the shipped bar
static const Real thePanelAnchorDesignX[ ControlBar::CB_PANEL_COUNT ] = { 0.0f, 400.0f, 800.0f };

//-------------------------------------------------------------------------------------------------
/** ControlBar Pro's bar (xezon and FAS, MIT; Data/Window/ControlBarPro.txt), the bar of every side.
	* It was painted at 1920x1080 and goes on screen in
	* three pieces: the radar pinned bottom left, the command grid bottom centre and the selection with the general's buttons
	* bottom right.  Each is drawn at the screen's height alone, 1080 lines to one, so it keeps the
	* painting's shape and never stretches across the width, and from 4:3 to 32:9 the world shows
	* between them.  The pieces are the three panels with their anchors (thePanelAnchorFraction,
	* thePanelAnchorDesignX); a window goes to a piece by which side of the seams its middle lies, and
	* drawPainting cuts the painting at the same seams, which fall in the gaps of every side's art.
	* Fills the transform from 800x600 design units, where the .wnd loader's stretch is taken back to,
	* to the screen.  Not static: the test calls it. */
//-------------------------------------------------------------------------------------------------
static const Real HUD_ART_ASPECT = 1920.0f / 1080.0f;		///< what ControlBar Pro was painted at
static const Real theHudSeamDesignX[ ControlBar::CB_PANEL_COUNT - 1 ] = { 182.0f, 616.0f };	///< drawPainting's seams

void ControlBarHudPieceTransform( Int panel, Real dispW, Real dispH, Real *sx, Real *sy, Real *originX )
{
	*sy = dispH / CONTROL_BAR_DESIGN_H;
	*sx = *sy * HUD_ART_ASPECT * CONTROL_BAR_DESIGN_H / CONTROL_BAR_DESIGN_W;
	*originX = dispW * thePanelAnchorFraction[ panel ] - thePanelAnchorDesignX[ panel ] * *sx;
}

/// the piece of ControlBar Pro's bar a window whose middle is at this design x belongs to
Int ControlBarHudPieceForDesignX( Real designCenterX )
{
	if( designCenterX < theHudSeamDesignX[ 0 ] )
		return ControlBar::CB_PANEL_LEFT;
	return designCenterX > theHudSeamDesignX[ 1 ] ? ControlBar::CB_PANEL_RIGHT : ControlBar::CB_PANEL_CENTER;
}

//-------------------------------------------------------------------------------------------------
/** One scale for both axes, the smaller of the two, so nothing anywhere in the HUD is distorted.
	* Everything that used to work this out for itself now asks here. */
//-------------------------------------------------------------------------------------------------
Real ControlBarUniformScaleFor( Int displayWidth, Int displayHeight )
{
	if( displayWidth <= 0 || displayHeight <= 0 )
		return 1.0f;

	const Real loadScaleX = (Real)displayWidth / CONTROL_BAR_DESIGN_W;
	const Real loadScaleY = (Real)displayHeight / CONTROL_BAR_DESIGN_H;
	const Real s = loadScaleX < loadScaleY ? loadScaleX : loadScaleY;

	return s < 1.0f ? 1.0f : s;
}

//-------------------------------------------------------------------------------------------------
Real ControlBarUniformScale( void )
{
	if( TheDisplay == NULL )
		return 1.0f;

	return ControlBarUniformScaleFor( TheDisplay->getWidth(), TheDisplay->getHeight() );
}

//-------------------------------------------------------------------------------------------------
Real ControlBarHudScaleFor( Int displayWidth, Int displayHeight )
{
	return (Real)displayHeight / CONTROL_BAR_DESIGN_H * CONTROL_BAR_HUD_PERCENT / 100.0f;
}

//-------------------------------------------------------------------------------------------------
Real ControlBarHudPageScale( void )
{
	return ControlBarHudScale() * 100.0f / CONTROL_BAR_HUD_PERCENT;
}

//-------------------------------------------------------------------------------------------------
Real ControlBarHudScale( void )
{
	if( TheDisplay == NULL )
		return 1.0f;

	return ControlBarHudScaleFor( TheDisplay->getWidth(), TheDisplay->getHeight() );
}

//-------------------------------------------------------------------------------------------------
/** One window of a layout being taken out of the loader's stretched space, and everything under it.
	* Positions are relative to the parent, so both the parent's old and its new screen origin travel
	* down the recursion - the same walk placeInPanel does, without the panels and the plate art. */
//-------------------------------------------------------------------------------------------------
static void layoutUniformWindow( GameWindow *win, Real originX, Real originY, Real sx, Real sy,
																 Real loadScaleX, Real loadScaleY,
																 Int oldParentX, Int oldParentY,
																 Int newParentX, Int newParentY )
{
	ICoord2D rel, size;
	win->winGetPosition( &rel.x, &rel.y );
	win->winGetSize( &size.x, &size.y );

	const Int oldX = oldParentX + rel.x;
	const Int oldY = oldParentY + rel.y;

	// what the window was authored at, recovered by dividing the loader's own two scales back out
	const Real designX = oldX / loadScaleX;
	const Real designY = oldY / loadScaleY;
	const Real designW = size.x / loadScaleX;
	const Real designH = size.y / loadScaleY;

	const Int newX = REAL_TO_INT_FLOOR( originX + designX * sx );
	const Int newY = REAL_TO_INT_FLOOR( originY + designY * sy );

	win->winSetPosition( newX - newParentX, newY - newParentY );
	win->winSetSize( REAL_TO_INT_CEIL( designW * sx ), REAL_TO_INT_CEIL( designH * sy ) );

	for( GameWindow *child = win->winGetChild(); child; child = child->winGetNext() )
		layoutUniformWindow( child, originX, originY, sx, sy, loadScaleX, loadScaleY,
												 oldX, oldY, newX, newY );
}

//-------------------------------------------------------------------------------------------------
void ControlBarLayoutUniform( GameWindow *root, Real anchorFracX, Real anchorFracY )
{
	if( root == NULL || TheDisplay == NULL )
		return;

	const Real dispW = (Real)TheDisplay->getWidth();
	const Real dispH = (Real)TheDisplay->getHeight();
	if( dispW <= 0.0f || dispH <= 0.0f )
		return;

	// what the loader already multiplied every coordinate by, so it can be divided back out
	const Real loadScaleX = dispW / CONTROL_BAR_DESIGN_W;
	const Real loadScaleY = dispH / CONTROL_BAR_DESIGN_H;

	// the rank screen and power bars at ControlBar Pro's pieces' scale
	Real sx, sy, unusedOriginX;
	ControlBarHudPieceTransform( ControlBar::CB_PANEL_RIGHT, dispW, dispH, &sx, &sy, &unusedOriginX );

	//
	// The anchor is a point that does not move: the same fraction of the screen and of the design
	// space.  (1,1) keeps the bottom right corner where it was however wide the screen is, which is
	// what a bar hanging off the right edge above the command bar wants.
	//
	const Real originX = dispW * anchorFracX - CONTROL_BAR_DESIGN_W * anchorFracX * sx;
	const Real originY = dispH * anchorFracY - CONTROL_BAR_DESIGN_H * anchorFracY * sy;

	ICoord2D rootOrigin;
	root->winGetScreenPosition( &rootOrigin.x, &rootOrigin.y );

	//
	// The root's own position is already absolute, so its "parent" is the screen at both ends of the
	// walk - what it was, and what it becomes, are both the origin.
	//
	GameWindow *parent = root->winGetParent();
	ICoord2D parentPos;
	parentPos.x = parentPos.y = 0;
	if( parent )
		parent->winGetScreenPosition( &parentPos.x, &parentPos.y );

	layoutUniformWindow( root, originX, originY, sx, sy, loadScaleX, loadScaleY,
											 parentPos.x, parentPos.y, parentPos.x, parentPos.y );
}

//-------------------------------------------------------------------------------------------------
Bool ControlBarPanelDesignToScreen( Int panel, const IRegion2D *design,
																		Int displayWidth, Int displayHeight, IRegion2D *rectOut )
{
	if( panel < 0 || panel >= ControlBar::CB_PANEL_COUNT || design == NULL || rectOut == NULL )
		return FALSE;
	if( displayWidth <= 0 || displayHeight <= 0 )
		return FALSE;

	const Real dispW = (Real)displayWidth;
	const Real dispH = (Real)displayHeight;

	//
	// One scale for both axes, the smaller of the two so the three panels always fit side by side.
	// At 4:3 that is exactly what the .wnd loader would have used and the panels still meet; at
	// anything wider they shrink together and leave the middle of the screen bottom open instead of
	// stretching to fill it.  ControlBarUniformScale() is this same number for the display that is
	// actually up; here the size is a parameter, because the tests ask about screens we are not on.
	//
	// ControlBar Pro's pieces
	Real sx, sy, originX;
	ControlBarHudPieceTransform( panel, dispW, dispH, &sx, &sy, &originX );

	rectOut->lo.x = REAL_TO_INT_FLOOR( originX + design->lo.x * sx );
	rectOut->hi.x = REAL_TO_INT_CEIL ( originX + design->hi.x * sx );
	rectOut->lo.y = REAL_TO_INT_FLOOR( dispH - ( CONTROL_BAR_DESIGN_H - design->lo.y ) * sy );
	rectOut->hi.y = REAL_TO_INT_CEIL ( dispH - ( CONTROL_BAR_DESIGN_H - design->hi.y ) * sy );

	//
	// The screen has three edges the bar touches and each belongs to one panel: the left panel owns
	// the left edge, the right panel the right, and all three stand on the bottom.  The centre
	// panel's own left and right are interior - at 4:3 they are where it meets the other two - so
	// they are left where the arithmetic put them.
	//
	if( panel == ControlBar::CB_PANEL_LEFT && design->lo.x <= CONTROL_BAR_EDGE_SNAP )
		rectOut->lo.x = 0;
	if( panel == ControlBar::CB_PANEL_RIGHT &&
			design->hi.x >= REAL_TO_INT( CONTROL_BAR_DESIGN_W ) - CONTROL_BAR_EDGE_SNAP )
		rectOut->hi.x = displayWidth;
	if( design->hi.y >= REAL_TO_INT( CONTROL_BAR_DESIGN_H ) - CONTROL_BAR_EDGE_SNAP )
		rectOut->hi.y = displayHeight;

	//
	// HUD Edit Mode: the panel where the player has put it and at his size, its anchor (the screen's
	// bottom edge, at the left corner, the middle or the right corner) holding still.  The panels are
	// the first three of HudElement, in panel order.  Where nothing was moved this changes nothing.
	//
	const HudCarry carry = HudLayout_carryFor( HUD_ELEMENT_MINIMAP + panel, dispW, dispH,
		dispW * thePanelAnchorFraction[ panel ], dispH );
	if( !carry.isIdentity() )
	{
		const IRegion2D at = *rectOut;
		rectOut->lo.x = carry.toX( (Real)at.lo.x );
		rectOut->lo.y = carry.toY( (Real)at.lo.y );
		rectOut->hi.x = carry.toX( (Real)at.hi.x );
		rectOut->hi.y = carry.toY( (Real)at.hi.y );
	}

	return TRUE;
}

//=================================================================================================
// HUD layout (2026-12-01): where the player has put each piece of the HUD, at what size, and
// whether its bar art is drawn.  See HudElement in ControlBar.h; the Edit Mode window that changes it
// is in QuitMenu.cpp.  Two layouts, as Edit Mode's dropdown offers them: Reforged's own, which is
// every piece where it always was and cannot be changed, and the player's Custom one.  Changing
// anything while the preset is up starts Custom over from the preset, the way a preset is copied.
//=================================================================================================
struct HudElementInfo
{
	const char *key;					///< its keys' stem in HudLayout.ini
	const WideChar *label;		///< what Edit Mode calls it
};
static const HudElementInfo theHudElementInfo[ HUD_ELEMENT_COUNT ] =
{
	{ "Minimap",						u"Minimap" },
	{ "CommandBar",					u"Command Bar" },
	{ "SelectionBar",				u"Selection Bar" },
	{ "GeneralsPowers",			u"General's Powers" },
	{ "Superweapons",				u"Superweapon Timers" },
	{ "ProductionQueue",		u"Production Queue" },
	{ "EventTimers",				u"Strike Group & Event Timers" },
	{ "CoordinatedStrike",	u"Coordinated Strike" },
	{ "MatchTimer",					u"Match Timer" },
	{ "DateTime",						u"Date and Time" },
	{ "MissionTimers",			u"Mission Timers" },
	{ "TalkingHead",				u"Talking Head / Scenario Window" },
	{ "ChallengeTimers",		u"Challenge Timers" },
	{ "ChallengeTimersNext",	u"Challenge Timers: Next 10" },
	{ "Promotions",					u"General's Promotions" },		// (2026-12-05) the stars' window: PromotionsX, ...Y, ...Size, ...GlassColour
	{ "StrikeGroups",				u"Strike Groups Left" },			// (G61) the Strike Groups gauge
};

struct HudGridSettings
{
	Int spacing;			///< at 1080 lines
	Bool show;
	Bool snap;
};

static const char *const HUD_LAYOUT_FILE = "HudLayout.ini";
static HudPlacement theHudCustom[ HUD_ELEMENT_COUNT ];	///< the player's layout as it is being edited
static HudPlacement theHudSaved[ HUD_ELEMENT_COUNT ];		///< ...and as the file has it, for Revert
static Bool theHudPreset = FALSE, theHudPresetSaved = FALSE;	///< Reforged's own layout is up
static HudGridSettings theHudGrid, theHudGridSaved;
static Bool theHudLoaded = FALSE;
static AsciiString theHudLogoChosen;				///< the Selection Bar's picked logo, its file; empty: the general's own
static AsciiString theHudLogoChosenSaved;
static Int theHudLogoOpacity = 100;					///< (2026-12-04) ...how opaque it is drawn, percent (100: as it always was)
static Int theHudLogoOpacitySaved = 100;
static Int theHudPowerTextSize = 100;				///< (2026-12-05) the command bar's power figures in glass: their size, percent
static Int theHudPowerTextSizeSaved = 100;
static Int theHudPowerBacking = 100;				///< ...and how opaque the backing under them is, percent (100: as it always was, 0: none)
static Int theHudPowerBackingSaved = 100;
static AsciiString theHudStyleChosen;				///< the bar's style, its folder in Frames; empty: Reforged's own
static const char *const HUD_STYLE_DEFAULT = "FrostedGlass";	///< (G430) what a bar with no style saved wears: Classic before
static const char *const HUD_STYLE_FOLDER = "Frames\\";		///< a folder in it for each bar style (hudStylesList)
static AsciiString theHudStyleChosenSaved;
static Bool theHudMoneyPerMinute = FALSE;			///< the money tab shows the last minute's income too
static Bool theHudMoneyPerMinuteSaved = FALSE;
/// (2026-12-11 G21) the command bar's small round buttons the player keeps off it, a bit each (HudSmallButton);
/// "SmallButtonsHidden" in HudLayout.ini, saved with the layout
static UnsignedInt theHudSmallHidden = 0, theHudSmallHiddenSaved = 0;
/// (2026-12-11 G22) the small buttons' two columns' heights, per bar style: how far each column (right, left) stands
/// up from where the style puts it, in 2160ths of the screen's height, -1 for the style's own (Frosted Glass 32, the others
/// 0); "SmallButtonsHeight_<style>" = "<right> <left>" in HudLayout.ini.  "SmallButtonsTogether": the two move as one
struct HudSmallHeights
{
	Int side[ HUD_SMALL_SIDES ];
	HudSmallHeights() { side[ 0 ] = side[ 1 ] = -1; }
	Bool operator==( const HudSmallHeights &o ) const { return side[ 0 ] == o.side[ 0 ] && side[ 1 ] == o.side[ 1 ]; }
	Bool operator!=( const HudSmallHeights &o ) const { return !( *this == o ); }
};
typedef std::map< std::string, HudSmallHeights > HudSmallHeightMap;		///< by the bar style's key, in lower case
static HudSmallHeightMap theHudSmallHeights, theHudSmallHeightsSaved;
static Bool theHudSmallTogether = TRUE, theHudSmallTogetherSaved = TRUE;
/// (2026-12-11 G23) the HUD's font family (GlassFont_families: 0 Inter, the default); "Font" in HudLayout.ini
static Int theHudFont = 0, theHudFontSaved = 0;
static const char *const HUD_SMALL_HEIGHT_KEY = "SmallButtonsHeight_";
static Int theHudGlassLook = -1;						///< (2026-12-04) Frosted Glass: the look picked, -1 the style's own
static Int theHudGlassLookSaved = -1;
static Int theHudGlassBending = GLASS_BENDING_NORMAL;	///< (round 6) how far the rounded edges bend the picture behind
static Int theHudGlassBendingSaved = GLASS_BENDING_NORMAL;
static Int theHudGlassDarkLayer = GLASS_SHARE_FULL;		///< how much of the glass's dark layer, percent
static Int theHudGlassDarkLayerSaved = GLASS_SHARE_FULL;
static Int theHudGlassFrost = GLASS_SHARE_FULL;				///< how frosted the glass's middle is, percent
static Int theHudGlassFrostSaved = GLASS_SHARE_FULL;
/// (2026-12-05 G10c) how far in from the glass's edge the dark layer and the frost start, percent of the rounded edge's
/// width (GlassLook_setDarkEdge / GlassLook_setFrostEdge)
static Int theHudGlassDarkEdge = GLASS_DARK_EDGE_DEFAULT;
static Int theHudGlassDarkEdgeSaved = GLASS_DARK_EDGE_DEFAULT;
static Int theHudGlassFrostEdge = GLASS_FROST_EDGE_DEFAULT;
static Int theHudGlassFrostEdgeSaved = GLASS_FROST_EDGE_DEFAULT;
/// (2026-12-04 G4) each glass bar's own glass colour, saved with the layout as <Piece>GlassColour (-1 none: the
/// look's own tint; else RRGGBB).  The picker's hue and shade are kept beside it (hue -1: read them off the colour), so a
/// slide keeps its place on a colour that has no hue of its own (black, white, a grey)
struct HudGlassColour
{
	Int rgb;						///< -1 none, else 0xRRGGBB
	Int hue;						///< the picker's colour, 0-359; -1 not known
	Real shade;					///< ...and its shade: 0 white, 0.5 the colour itself, 1 black
};
static HudGlassColour theHudGlassColour[ HUD_ELEMENT_COUNT ], theHudGlassColourSaved[ HUD_ELEMENT_COUNT ];

/// the pieces that have one: those with an Edit Mode window of their own that are drawn as glass; (2026-12-05) the
/// General's Promotions window too
static Bool hudGlassColourPiece( Int element )
{
	return element == HUD_ELEMENT_MINIMAP || element == HUD_ELEMENT_COMMAND_BAR || element == HUD_ELEMENT_SELECTION_BAR
		|| element == HUD_ELEMENT_GENERAL_POWERS || element == HUD_ELEMENT_TALKING_HEAD || element == HUD_ELEMENT_PROMOTIONS;
}

/// a colour as HudLayout.ini keeps it: six hex digits (a '#' before them is fine) -> 0xRRGGBB; "-1", empty or anything
/// else -> -1, none
static Int hudGlassColourParse( const char *text )
{
	if( text == NULL )
		return -1;
	while( *text == ' ' || *text == '\t' )
		++text;
	if( *text == '#' )
		++text;
	Int value = 0, digits = 0;
	for( ; *text != 0; ++text )
	{
		const char c = *text;
		Int v = -1;
		if( c >= '0' && c <= '9' )
			v = c - '0';
		else if( c >= 'a' && c <= 'f' )
			v = c - 'a' + 10;
		else if( c >= 'A' && c <= 'F' )
			v = c - 'A' + 10;
		if( v < 0 )
			break;
		value = value * 16 + v;
		if( ++digits > 6 )
			return -1;
	}
	while( *text == ' ' || *text == '\t' || *text == '\r' || *text == '\n' )
		++text;
	return digits == 6 && *text == 0 ? value : -1;
}

/// a percent kept to 0-100
static Int hudGlassShare( Int percent )
{
	return percent < 0 ? 0 : ( percent > GLASS_SHARE_FULL ? GLASS_SHARE_FULL : percent );
}

/// (G61) the power bar's two colours (PowerBar_colour, ControlBar.h), each kept as a glass colour is: -1 the default, else
/// RRGGBB, with the picker's hue and shade beside it
static HudGlassColour theHudPowerColour[ POWER_BAR_COLOURS ], theHudPowerColourSaved[ POWER_BAR_COLOURS ];
static const char *const theHudPowerColourKey[ POWER_BAR_COLOURS ] = { "CommandBarPowerCapacityColour", "CommandBarPowerUsedColour" };

static Bool hudPowerColoursChanged( void )
{
	for( Int c = 0; c < POWER_BAR_COLOURS; c++ )
		if( theHudPowerColour[ c ].rgb != theHudPowerColourSaved[ c ].rgb )
			return TRUE;
	return FALSE;
}

/// (G61) the Strike Groups gauge's settings (StrikeGauge_*, ControlBar.h), saved with the layout as StrikeGroups...
struct HudStrikeGauge
{
	Int look;											///< STRIKE_GAUGE_BAR, _BAR_HORIZONTAL, _NUMBER
	Int icon;											///< STRIKE_GAUGE_ICON_*
	Int iconOpacity;							///< percent
	Bool outline;									///< the Aurora outlined
	HudGlassColour colour[ STRIKE_GAUGE_COLOURS ];	///< the gauge's and the outline's: -1 the default
	Bool ownGlass;								///< a glass design of its own (below), not the HUD's
	Int glass[ STRIKE_GAUGE_GLASS_SETTINGS ];		///< its own design: the look, the edge bending, the four shares
	Int planes;										///< how many Auroras Ctrl+Shift+P puts in each group, 1-10
	Int show;											///< (G64) STRIKE_GAUGE_SHOW_*: when it stands
	Int voice;										///< (G66) the countdown's voice, a CountdownVoices choice
};
static HudStrikeGauge theHudStrikeGauge, theHudStrikeGaugeSaved;
static const char *const theHudStrikeGaugeGlassKey[ STRIKE_GAUGE_GLASS_SETTINGS ] =
{
	"StrikeGroupsGlassLook", "StrikeGroupsEdgeBending", "StrikeGroupsDarkLayer", "StrikeGroupsDarkEdge", "StrikeGroupsFrost",
	"StrikeGroupsFrostEdge"
};

static Bool hudStrikeGaugeSame( const HudStrikeGauge &a, const HudStrikeGauge &b )
{
	if( a.look != b.look || a.icon != b.icon || a.iconOpacity != b.iconOpacity || a.outline != b.outline || a.ownGlass != b.ownGlass
			|| a.planes != b.planes || a.show != b.show || a.voice != b.voice )
		return FALSE;
	for( Int c = 0; c < STRIKE_GAUGE_COLOURS; c++ )
		if( a.colour[ c ].rgb != b.colour[ c ].rgb )
			return FALSE;
	for( Int i = 0; i < STRIKE_GAUGE_GLASS_SETTINGS; i++ )
		if( a.glass[ i ] != b.glass[ i ] )
			return FALSE;
	return TRUE;
}

/// (G69) the General's Promotions window's lights and its promotion (Promotions_*, ControlBar.h), saved with the layout as
/// Promotions...
struct HudPromotions
{
	Bool pathGlow;								///< the powers path's glow behind the picked pictures
	Int glowStrength;							///< its strength, percent
	Int frameLights;							///< PROMO_LIGHTS_*: the two lights round a picked picture's frame
	Int lightsStrength;						///< their strength, percent
	Int speed;										///< both's speed, percent of the design's
	Int starSize;									///< the rank's stars, percent
	Bool rankUpGlow;							///< a promotion: the new star filling, its light
	Bool rankUpSound;							///< ...and a unit's promotion sound
	Bool unspentPulse;						///< the points pulse while some are left to spend
	HudGlassColour colour[ PROMO_COLOURS ];	///< the path glow's and the frame lights': -1 the theme's
};
static HudPromotions theHudPromotions, theHudPromotionsSaved;
static const char *const theHudPromotionsColourKey[ PROMO_COLOURS ] = { "PromotionsPathGlowColour", "PromotionsFrameLightsColour" };
enum { PROMO_STRENGTH_DEFAULT = 60 };

static Bool hudPromotionsSame( const HudPromotions &a, const HudPromotions &b )
{
	if( a.pathGlow != b.pathGlow || a.glowStrength != b.glowStrength || a.frameLights != b.frameLights
			|| a.lightsStrength != b.lightsStrength || a.speed != b.speed || a.starSize != b.starSize || a.rankUpGlow != b.rankUpGlow
			|| a.rankUpSound != b.rankUpSound || a.unspentPulse != b.unspentPulse )
		return FALSE;
	for( Int c = 0; c < PROMO_COLOURS; c++ )
		if( a.colour[ c ].rgb != b.colour[ c ].rgb )
			return FALSE;
	return TRUE;
}

static Int hudPromotionsClean( Int value, Int lo, Int hi )
{
	return value < lo ? lo : ( value > hi ? hi : value );
}

/// a glass setting of the gauge's own design kept inside what it can be
static Int hudStrikeGaugeGlassClean( Int setting, Int value )
{
	switch( setting )
	{
		case STRIKE_GAUGE_GLASS_LOOK:			return value >= 0 && value < GLASS_LOOKS ? value : GLASS_LOOK_ICE;
		case STRIKE_GAUGE_GLASS_BENDING:	return value >= 0 && value < GLASS_BENDINGS ? value : GLASS_BENDING_NORMAL;
		default:													return hudGlassShare( value );
	}
}
static void hudStyleApply( void );
/// how far each piece's own slide-down button takes it, and the big button all three, in percent
/// of the way that leaves a tenth of the screen of it showing; saved with the layout.  (2026-12-05) and the Talking Head
/// window's own (HUD_DROP_TALKING_HEAD_WINDOW): how far to the left its small button puts it away, 100% all the way, as it went
static Int theHudDropPercent[ HUD_DROP_SETTINGS ] =
	{ HUD_DROP_MAX_PERCENT, HUD_DROP_MAX_PERCENT, HUD_DROP_MAX_PERCENT, HUD_DROP_MAX_PERCENT, HUD_DROP_MAX_PERCENT };
static Int theHudDropPercentSaved[ HUD_DROP_SETTINGS ] =
	{ HUD_DROP_MAX_PERCENT, HUD_DROP_MAX_PERCENT, HUD_DROP_MAX_PERCENT, HUD_DROP_MAX_PERCENT, HUD_DROP_MAX_PERCENT };
static const char *const theHudDropKey[ HUD_DROP_SETTINGS ] =
	{ "MinimapSlideDown", "CommandBarSlideDown", "SelectionBarSlideDown", "AllBarsSlideDown", "TalkingHeadSlideDown" };
static Bool theHudDropDown[ 3 ] = { FALSE, FALSE, FALSE };	///< a piece down on its own button, this match
/// (hud3, 2026-12-03) a slid-down bar's small button blinks in its alarm's colour (the minimap's, the selection bar's)
static Bool theHudSlideBlink[ 3 ] = { TRUE, TRUE, TRUE }, theHudSlideBlinkSaved[ 3 ] = { TRUE, TRUE, TRUE };
static const char *const theHudSlideBlinkKey[ 3 ] = { "MinimapSlideButtonBlink", "CommandBarSlideButtonBlink", "SelectionBarSlideButtonBlink" };
/// (hud3e, 2026-12-03) where each small button stands along the edge it sits on, in thousandths of the room
/// there is (0 one end, 1000 the other), -1 its own place; dragged in Edit Mode, saved with the layout.  It never stands
/// past either end of that edge
static Int theHudSlideAlong[ HUD_SLIDE_BUTTONS ] = { -1, -1, -1, -1 }, theHudSlideAlongSaved[ HUD_SLIDE_BUTTONS ] = { -1, -1, -1, -1 };
static const char *const theHudSlideAlongKey[ HUD_SLIDE_BUTTONS ] =
	{ "MinimapSlideButtonAlong", "CommandBarSlideButtonAlong", "SelectionBarSlideButtonAlong", "TalkingHeadSlideButtonAlong" };
/// (hud3) the small buttons' keys in the colour profiles: ColorProfileN<this>SlideButton
static const char *const theHudSlideColorKey[ HUD_SLIDE_BUTTONS ] = { "Minimap", "CommandBar", "SelectionBar", "TalkingHead" };
/// the Talking Head / Scenario Window: shown (saved with the layout), and slid down on its button this match
static Bool theHudTalkingHeadOn = TRUE, theHudTalkingHeadOnSaved = TRUE;
/// (2026-12-05 G12) the Match Timer's and the Date & Time's "Show while playing"
static Bool theHudMatchTimerShown = TRUE, theHudMatchTimerShownSaved = TRUE;
static Bool theHudDateTimeShown = TRUE, theHudDateTimeShownSaved = TRUE;
static Bool theHudTalkingHeadDown = FALSE;
/// the Superweapon Timers' tray: timers shown, and Corsica's countdown (0 none, 3, 5)
static Int theHudSuperweaponCells = HUD_SUPERWEAPON_CELLS_DEFAULT, theHudSuperweaponCellsSaved = HUD_SUPERWEAPON_CELLS_DEFAULT;
static Int theHudSuperweaponCountdown = 5, theHudSuperweaponCountdownSaved = 5;
/// (2026-12-11 G17) ...which timers the tray shows and the voice counts: a row's ticks, Show for the enemies', the
/// allies' and his own in its low three bits, Voice the same in the next three; every one on, as it always was
enum { HUD_SW_TICKS_ALL = 63 };
static UnsignedByte theHudSwTicks[ HUD_SW_ROWS ], theHudSwTicksSaved[ HUD_SW_ROWS ];
struct HudSwRow
{
	const char *key;					///< SuperweaponTimer<key> in the layout
	const WideChar *name;
	Int group;
	const char *playerTemplate;	///< the general whose superweapon it is (NULL: anything else)
	Int kind;									///< HUD_COUNT_KIND_
};
static const HudSwRow theHudSwRows[ HUD_SW_ROWS ] =
{
	{ "USA", u"USA", HUD_SW_GROUP_USA, "FactionAmerica", HUD_COUNT_KIND_PARTICLE_CANNON },
	{ "AirForce", u"Air Force (Granger)", HUD_SW_GROUP_USA, "FactionAmericaAirForceGeneral", HUD_COUNT_KIND_PARTICLE_CANNON },
	{ "Laser", u"Laser (Townes)", HUD_SW_GROUP_USA, "FactionAmericaLaserGeneral", HUD_COUNT_KIND_PARTICLE_CANNON },
	{ "Superweapon", u"Superweapon (Alexander)", HUD_SW_GROUP_USA, "FactionAmericaSuperWeaponGeneral", HUD_COUNT_KIND_PARTICLE_CANNON },
	{ "China", u"China", HUD_SW_GROUP_CHINA, "FactionChina", HUD_COUNT_KIND_NUKE },
	{ "Tank", u"Tank (Kwai)", HUD_SW_GROUP_CHINA, "FactionChinaTankGeneral", HUD_COUNT_KIND_NUKE },
	{ "Infantry", u"Infantry (Fai)", HUD_SW_GROUP_CHINA, "FactionChinaInfantryGeneral", HUD_COUNT_KIND_NUKE },
	{ "Nuke", u"Nuke (Tao)", HUD_SW_GROUP_CHINA, "FactionChinaNukeGeneral", HUD_COUNT_KIND_NUKE },
	{ "GLA", u"GLA", HUD_SW_GROUP_GLA, "FactionGLA", HUD_COUNT_KIND_SCUD_STORM },
	{ "Toxin", u"Toxin (Thrax)", HUD_SW_GROUP_GLA, "FactionGLAToxinGeneral", HUD_COUNT_KIND_SCUD_STORM },
	{ "Demolition", u"Demolition (Juhziz)", HUD_SW_GROUP_GLA, "FactionGLADemolitionGeneral", HUD_COUNT_KIND_SCUD_STORM },
	{ "Stealth", u"Stealth (Kassad)", HUD_SW_GROUP_GLA, "FactionGLAStealthGeneral", HUD_COUNT_KIND_SCUD_STORM },
	{ "BossNuke", u"Nuke", HUD_SW_GROUP_BOSS, "FactionBossGeneral", HUD_COUNT_KIND_NUKE },
	{ "BossParticleCannon", u"Particle Cannon", HUD_SW_GROUP_BOSS, "FactionBossGeneral", HUD_COUNT_KIND_PARTICLE_CANNON },
	{ "BossScudStorm", u"Scud Storm", HUD_SW_GROUP_BOSS, "FactionBossGeneral", HUD_COUNT_KIND_SCUD_STORM },
	{ "Other", u"Any other superweapon", HUD_SW_GROUP_OTHER, NULL, HUD_COUNT_KIND_ANY },
};
static const WideChar *const theHudSwGroupNames[ HUD_SW_GROUPS ] =
{
	u"USA: Particle Cannon", u"China: Nuke", u"GLA: Scud Storm", u"Boss General (Leang)", u"Other",
};
/// (G11) the "Count for" choices a layout saved before G17 holds: its key, the sides (Show/Voice bit of each) and the kind it
/// counted - read into the Voice ticks
struct HudCountFor
{
	const char *key;
	Int sideBits, kind;
};
static const HudCountFor theHudCountFor[] =
{
	{ "All", 7, HUD_COUNT_KIND_ANY },
	{ "Enemy", 1, HUD_COUNT_KIND_ANY },
	{ "EnemyNuke", 1, HUD_COUNT_KIND_NUKE },
	{ "EnemyParticleCannon", 1, HUD_COUNT_KIND_PARTICLE_CANNON },
	{ "EnemyScudStorm", 1, HUD_COUNT_KIND_SCUD_STORM },
	{ "Friendly", 6, HUD_COUNT_KIND_ANY },
	{ "FriendlyNuke", 6, HUD_COUNT_KIND_NUKE },
	{ "FriendlyScudStorm", 6, HUD_COUNT_KIND_SCUD_STORM },
	{ "FriendlyParticleCannon", 6, HUD_COUNT_KIND_PARTICLE_CANNON },
};
/// (2026-12-05 G11) ...and in whose voice: (G66) a choice of the countdown voices (CountdownVoices, InGameUI.cpp)
static Int theHudSuperweaponVoice = 0, theHudSuperweaponVoiceSaved = 0;
/// (G66) a saved voice's key to its choice now: the key, else the one named (Thematic, Kolt), else Thematic (choice 0)
static Int hudCountdownVoiceOf( const AsciiString &key, const char *otherwise )
{
	Int voice = key.isEmpty() ? -1 : CountdownVoices_find( key );
	if( voice < 0 )
		voice = CountdownVoices_find( AsciiString( otherwise ) );
	return voice < 0 ? 0 : voice;
}
/// (2026-12-04) ...timers to a row (the rows follow), and the space between the pictures, percent
static Int theHudSuperweaponColumns = HUD_SUPERWEAPON_COLUMNS_DEFAULT, theHudSuperweaponColumnsSaved = HUD_SUPERWEAPON_COLUMNS_DEFAULT;
static Int theHudSuperweaponPadding = HUD_SUPERWEAPON_PADDING_DEFAULT, theHudSuperweaponPaddingSaved = HUD_SUPERWEAPON_PADDING_DEFAULT;
/// (2026-12-05) the most timers fill the widest rows at the most rows, 12 x 10, so the rows never need to be wider
static_assert( (Int)HUD_SUPERWEAPON_CELLS_MAX <= (Int)HUD_SUPERWEAPON_COLUMNS_MAX * (Int)HUD_SUPERWEAPON_ROWS_MAX,
							 "the most superweapon timers fit the widest rows at the most rows" );
/// the timers and the row kept to their ranges, and to each other: more timers than the rows can hold widen the rows
static void hudCleanSuperweaponGrid( Int *cells, Int *columns )
{
	*cells = *cells < 1 ? 1 : ( *cells > HUD_SUPERWEAPON_CELLS_MAX ? HUD_SUPERWEAPON_CELLS_MAX : *cells );
	*columns = *columns < 1 ? 1 : ( *columns > HUD_SUPERWEAPON_COLUMNS_MAX ? HUD_SUPERWEAPON_COLUMNS_MAX : *columns );
	if( *cells > *columns * HUD_SUPERWEAPON_ROWS_MAX )
		*columns = ( *cells + HUD_SUPERWEAPON_ROWS_MAX - 1 ) / HUD_SUPERWEAPON_ROWS_MAX;
}
static Int hudCleanSuperweaponPadding( Int percent )
{
	return percent < 0 ? 0 : ( percent > HUD_SUPERWEAPON_PADDING_MAX ? HUD_SUPERWEAPON_PADDING_MAX : percent );
}
/// (2026-12-05 G13) the Production Queue's tray: to a row, rows, the space between the pictures and its seconds' size,
/// each kept to its range
static Int hudCleanRange( Int value, Int lo, Int hi )
{
	return value < lo ? lo : ( value > hi ? hi : value );
}
static Int theHudProductionColumns = HUD_PRODUCTION_COLUMNS_DEFAULT, theHudProductionColumnsSaved = HUD_PRODUCTION_COLUMNS_DEFAULT;
static Int theHudProductionRows = 1, theHudProductionRowsSaved = 1;
static Int theHudProductionPadding = HUD_PRODUCTION_PADDING_DEFAULT, theHudProductionPaddingSaved = HUD_PRODUCTION_PADDING_DEFAULT;
static Int theHudProductionNumber = HUD_PRODUCTION_NUMBER_DEFAULT, theHudProductionNumberSaved = HUD_PRODUCTION_NUMBER_DEFAULT;
/// (2026-12-05 G14) the 3D production cards' size over the buildings, -100 to +100 (30% smaller to 30% bigger)
static Int theHudProductionCardSize = 0, theHudProductionCardSizeSaved = 0;
static Int hudCleanCountdown( Int from )
{
	return from <= 0 ? 0 : ( from <= 3 ? 3 : ( from <= 5 ? 5 : 10 ) );		// (G66) from 10 too
}
/// the colours: the profile up, and each profile's theme pick and alarm colours (Default's always
/// the own colours)
struct HudColorSet
{
	Int theme;										///< the theme palette's entry, 0 the side's own
	Int alarm[ HUD_ALARMS ];			///< -1 the art's own, else hue * 1000 + shade in thousandths (500 the colour itself)
	Bool linked;									///< the two alarms one colour
	Int slide[ HUD_SLIDE_BUTTONS ];	///< (hud3) each bar's small button: -1 the theme colour, else hue * 1000 + shade
};
static Int theHudColorProfile = 0, theHudColorProfileSaved = 0;
static HudColorSet theHudColorSets[ HUD_COLOR_PROFILES ];
static HudColorSet theHudColorSetsSaved[ HUD_COLOR_PROFILES ];
static Bool hudColorSetSame( const HudColorSet &a, const HudColorSet &b )
{
	if( a.theme != b.theme || a.alarm[ 0 ] != b.alarm[ 0 ] || a.alarm[ 1 ] != b.alarm[ 1 ] || a.linked != b.linked )
		return FALSE;
	for( Int i = 0; i < HUD_SLIDE_BUTTONS; i++ )
		if( a.slide[ i ] != b.slide[ i ] )
			return FALSE;
	return TRUE;
}
/// (2026-12-04) a colour typed as its code in Edit Mode (#RRGGBB), kept exactly: this flag over its 0xRRGGBB, in a
/// profile's theme, alarm or small button (a slide's hue * 1000 + shade always stays under it)
static const Int HUD_COLOR_EXACT = 0x01000000;
static Bool hudColorIsExact( Int value )
{
	return value >= HUD_COLOR_EXACT && value <= ( HUD_COLOR_EXACT | 0xFFFFFF );
}
static void hudColorExactRgb( Int value, Int *r, Int *g, Int *b )
{
	*r = ( value >> 16 ) & 255;
	*g = ( value >> 8 ) & 255;
	*b = value & 255;
}
static Int hudCleanAlarm( Int value )
{
	if( hudColorIsExact( value ) )
		return value;
	return value < 0 || value / 1000 >= 360 || value % 1000 > 1000 ? -1 : value;
}

/// a percent inside HUD_DROP_MIN_PERCENT..HUD_DROP_MAX_PERCENT.  (2026-12-05)
/// kept as it is, every whole percent: scrolled or typed, 84% as well as 83
/// or 81 (it was put on 5% steps; a layout saved on those reads as it was)
static Int hudCleanDropPercent( Int percent )
{
	return percent < HUD_DROP_MIN_PERCENT ? HUD_DROP_MIN_PERCENT : ( percent > HUD_DROP_MAX_PERCENT ? HUD_DROP_MAX_PERCENT : percent );
}

static const HudPlacement theHudDefault = { 0.0f, 0.0f, 1.0f, FALSE };

static Real hudClampReal( Real v, Real lo, Real hi )
{
	return v < lo ? lo : ( v > hi ? hi : v );
}

/// a size on the whole percents the slider, the arrows and the wheel take, inside HUD_SIZE_MIN_PERCENT..HUD_SIZE_MAX_PERCENT
/// ((2026-12-05) steps of 1%, as every percent: they were 5%; a layout saved on those reads as it was)
static Real hudCleanSize( Real scale )
{
	const Real percent = (Real)floor( scale * 100.0f + 0.5f );
	return hudClampReal( percent, (Real)HUD_SIZE_MIN_PERCENT, (Real)HUD_SIZE_MAX_PERCENT ) / 100.0f;
}

static Int hudCleanSpacing( Int spacing )
{
	spacing = ( spacing + 5 ) / 10 * 10;
	return spacing < HUD_GRID_MIN ? HUD_GRID_MIN : ( spacing > HUD_GRID_MAX ? HUD_GRID_MAX : spacing );
}

static Bool hudSamePlacement( const HudPlacement &a, const HudPlacement &b )
{
	return a.x == b.x && a.y == b.y && a.scale == b.scale && a.hideArt == b.hideArt;
}

static void hudLayoutLoad( void )
{
	if( theHudLoaded )
		return;
	theHudLoaded = TRUE;

	UserPreferences prefs;
	prefs.load( HUD_LAYOUT_FILE );
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
	{
		AsciiString key;
		HudPlacement &place = theHudCustom[ e ];
		key.format( "%sX", theHudElementInfo[ e ].key );
		place.x = hudClampReal( prefs.getReal( key, 0.0f ), -1.0f, 1.0f );
		key.format( "%sY", theHudElementInfo[ e ].key );
		place.y = hudClampReal( prefs.getReal( key, 0.0f ), -1.0f, 1.0f );
		key.format( "%sSize", theHudElementInfo[ e ].key );
		place.scale = hudCleanSize( prefs.getReal( key, 1.0f ) );
		key.format( "%sHideArt", theHudElementInfo[ e ].key );
		place.hideArt = prefs.getBool( key, FALSE );
		theHudSaved[ e ] = place;
	}
	// Reforged's own layout until the player has saved one of his own, as WoW starts on its preset
	theHudPreset = theHudPresetSaved = prefs.getAsciiString( "Layout", AsciiString( "Preset" ) ).compareNoCase( "Preset" ) == 0;
	theHudGrid.spacing = hudCleanSpacing( prefs.getInt( "GridSpacing", HUD_GRID_DEFAULT ) );
	theHudGrid.show = prefs.getBool( "ShowGrid", TRUE );
	theHudGrid.snap = prefs.getBool( "SnapToElements", TRUE );
	theHudGridSaved = theHudGrid;
	theHudLogoChosen = theHudLogoChosenSaved = prefs.getAsciiString( "SelectionBarLogo", AsciiString::TheEmptyString );
	theHudLogoOpacity = theHudLogoOpacitySaved = (Int)hudClampReal( (Real)prefs.getInt( "SelectionBarLogoOpacity", 100 ), 0.0f, 100.0f );
	// (2026-12-05) the command bar's power figures in glass: as they always were unless the layout says otherwise
	theHudPowerTextSize = theHudPowerTextSizeSaved = (Int)hudClampReal( (Real)prefs.getInt( "CommandBarPowerTextSize", 100 ),
		(Real)HUD_POWER_TEXT_MIN_PERCENT, (Real)HUD_POWER_TEXT_MAX_PERCENT );
	theHudPowerBacking = theHudPowerBackingSaved = (Int)hudClampReal( (Real)prefs.getInt( "CommandBarPowerBacking", 100 ), 0.0f, 100.0f );
	// (G61) the power bar's two colours: the defaults unless the layout has its own
	for( Int c = 0; c < POWER_BAR_COLOURS; c++ )
	{
		HudGlassColour &colour = theHudPowerColour[ c ];
		colour.rgb = hudGlassColourParse( prefs.getAsciiString( theHudPowerColourKey[ c ], AsciiString( "-1" ) ).str() );
		colour.hue = -1;
		colour.shade = 0.5f;
		theHudPowerColourSaved[ c ] = colour;
	}
	// (G61) the Strike Groups gauge: the Bar, the Frosted Aurora at full strength, no outline, the default colours and the
	// HUD's glass, unless the layout says otherwise
	{
		HudStrikeGauge &gauge = theHudStrikeGauge;
		const Int look = prefs.getInt( "StrikeGroupsLook", STRIKE_GAUGE_BAR );
		gauge.look = look >= 0 && look < STRIKE_GAUGE_LOOKS ? look : STRIKE_GAUGE_BAR;
		const Int icon = prefs.getInt( "StrikeGroupsIcon", STRIKE_GAUGE_ICON_FROSTED );
		gauge.icon = icon >= 0 && icon < STRIKE_GAUGE_ICONS ? icon : STRIKE_GAUGE_ICON_FROSTED;
		gauge.iconOpacity = hudGlassShare( prefs.getInt( "StrikeGroupsIconOpacity", 100 ) );
		gauge.outline = prefs.getBool( "StrikeGroupsOutline", FALSE );
		static const char *const colourKey[ STRIKE_GAUGE_COLOURS ] = { "StrikeGroupsColour", "StrikeGroupsOutlineColour" };
		for( Int c = 0; c < STRIKE_GAUGE_COLOURS; c++ )
		{
			gauge.colour[ c ].rgb = hudGlassColourParse( prefs.getAsciiString( colourKey[ c ], AsciiString( "-1" ) ).str() );
			gauge.colour[ c ].hue = -1;
			gauge.colour[ c ].shade = 0.5f;
		}
		gauge.ownGlass = prefs.getBool( "StrikeGroupsOwnGlass", FALSE );
		const Int planes = prefs.getInt( "StrikeGroupsPlanes", STRIKE_GAUGE_PLANES_DEFAULT );
		gauge.planes = planes < 1 ? 1 : ( planes > STRIKE_GAUGE_PLANES_MAX ? STRIKE_GAUGE_PLANES_MAX : planes );
		// (G64) through the strike, unless the layout says otherwise
		const Int show = prefs.getInt( "StrikeGroupsShow", STRIKE_GAUGE_SHOW_STRIKE );
		gauge.show = show >= 0 && show < STRIKE_GAUGE_SHOWS ? show : STRIKE_GAUGE_SHOW_STRIKE;
		// (G66) the countdown's voice by its key; Kolt, as it always was, for a layout without one or with one no longer here
		gauge.voice = hudCountdownVoiceOf( prefs.getAsciiString( "StrikeGroupsVoice", AsciiString::TheEmptyString ), "Kolt" );
		static const Int glassDefault[ STRIKE_GAUGE_GLASS_SETTINGS ] =
		{
			GLASS_LOOK_ICE, GLASS_BENDING_NORMAL, GLASS_SHARE_FULL, GLASS_DARK_EDGE_DEFAULT, GLASS_SHARE_FULL, GLASS_FROST_EDGE_DEFAULT
		};
		for( Int i = 0; i < STRIKE_GAUGE_GLASS_SETTINGS; i++ )
		{
			if( i == STRIKE_GAUGE_GLASS_LOOK )
			{
				const Int named = GlassLook_fromName( prefs.getAsciiString( theHudStrikeGaugeGlassKey[ i ], AsciiString( "Ice" ) ).str() );
				gauge.glass[ i ] = named >= 0 ? named : GLASS_LOOK_ICE;
			}
			else
				gauge.glass[ i ] = hudStrikeGaugeGlassClean( i, prefs.getInt( theHudStrikeGaugeGlassKey[ i ], glassDefault[ i ] ) );
		}
		theHudStrikeGaugeSaved = gauge;
	}
	// (G69) the General's Promotions window: the path's glow and the frame lights running, both subtle, at the designed speed,
	// in the theme's colour; the stars as they were; a promotion's glow and sound, and the points' pulse - unless the layout
	// says otherwise
	{
		HudPromotions &promo = theHudPromotions;
		promo.pathGlow = prefs.getBool( "PromotionsPathGlow", TRUE );
		promo.glowStrength = hudPromotionsClean( prefs.getInt( "PromotionsGlowStrength", PROMO_STRENGTH_DEFAULT ), 0, 100 );
		promo.frameLights = hudPromotionsClean( prefs.getInt( "PromotionsFrameLights", PROMO_LIGHTS_MOVING ), 0, PROMO_LIGHTS_MODES - 1 );
		promo.lightsStrength = hudPromotionsClean( prefs.getInt( "PromotionsLightsStrength", PROMO_STRENGTH_DEFAULT ), 0, 100 );
		promo.speed = hudPromotionsClean( prefs.getInt( "PromotionsLightsSpeed", 100 ), PROMO_SPEED_MIN_PERCENT, PROMO_SPEED_MAX_PERCENT );
		promo.starSize = hudPromotionsClean( prefs.getInt( "PromotionsStarSize", 100 ), PROMO_STAR_MIN_PERCENT, PROMO_STAR_MAX_PERCENT );
		promo.rankUpGlow = prefs.getBool( "PromotionsRankUpGlow", TRUE );
		promo.rankUpSound = prefs.getBool( "PromotionsRankUpSound", TRUE );
		promo.unspentPulse = prefs.getBool( "PromotionsUnspentPulse", TRUE );
		for( Int c = 0; c < PROMO_COLOURS; c++ )
		{
			promo.colour[ c ].rgb = hudGlassColourParse( prefs.getAsciiString( theHudPromotionsColourKey[ c ], AsciiString( "-1" ) ).str() );
			promo.colour[ c ].hue = -1;
			promo.colour[ c ].shade = 0.5f;
		}
		theHudPromotionsSaved = promo;
	}
	theHudStyleChosen = theHudStyleChosenSaved = prefs.getAsciiString( "BarStyle", AsciiString::TheEmptyString );
	// (2026-12-01) Reforged's own bar is kept but no longer offered: a bar with no style saved,
	// or with Reforged's own saved, wears HUD_STYLE_DEFAULT; (G430) so does a style a folder of Frames no longer
	// holds, and a side a style has no bar for (ControlBarSchemeManager::pieceStyleScheme)
	if( theHudStyleChosen.isNotEmpty() && TheFileSystem != NULL )
	{
		// (G478) the list marks what is worn, so a style whose folder is gone is given up here already
		AsciiString file( HUD_STYLE_FOLDER );
		if( !file.endsWith( "\\" ) )
			file.concat( "\\" );
		file.concat( theHudStyleChosen );
		file.concat( "\\Style.ini" );
		if( !TheFileSystem->doesFileExist( file.str() ) )
			theHudStyleChosen.clear();
	}
	if( theHudStyleChosen.isEmpty() )
		theHudStyleChosen = theHudStyleChosenSaved = AsciiString( HUD_STYLE_DEFAULT );
	theHudMoneyPerMinute = theHudMoneyPerMinuteSaved = prefs.getBool( "MoneyPerMinute", FALSE );
	theHudSmallHidden = theHudSmallHiddenSaved = (UnsignedInt)prefs.getInt( "SmallButtonsHidden", 0 ) & ( ( 1u << HUD_SMALL_BUTTONS ) - 1u );		// (G21)
	// (G22) the columns' heights, each bar style's own
	theHudSmallHeights.clear();
	for( UserPreferences::const_iterator it = prefs.begin(); it != prefs.end(); ++it )
	{
		const char *name = it->first.str();
		const size_t lead = strlen( HUD_SMALL_HEIGHT_KEY );
		if( strncmp( name, HUD_SMALL_HEIGHT_KEY, lead ) != 0 || name[ lead ] == 0 )
			continue;
		Int right = -1, left = -1;
		if( sscanf( it->second.str(), "%d %d", &right, &left ) != 2 )
			continue;
		std::string style( name + lead );
		for( size_t i = 0; i < style.size(); i++ )
			style[ i ] = (char)tolower( (unsigned char)style[ i ] );
		HudSmallHeights h;
		h.side[ HUD_SMALL_SIDE_RIGHT ] = right < 0 ? -1 : MIN( right, 2160 );
		h.side[ HUD_SMALL_SIDE_LEFT ] = left < 0 ? -1 : MIN( left, 2160 );
		theHudSmallHeights[ style ] = h;
	}
	theHudSmallHeightsSaved = theHudSmallHeights;
	theHudSmallTogether = theHudSmallTogetherSaved = prefs.getBool( "SmallButtonsTogether", TRUE );
	theHudFont = theHudFontSaved = GlassFont_familyOfKey( prefs.getAsciiString( "Font", AsciiString::TheEmptyString ).str() );	// (G23)
	{
		// unattended test only: ZH_REPLAY_AUTOTEST "68:F" the HUD in family F for its pictures (in memory: a test saves nothing)
		const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
		for( const char *at = spec; at != NULL && *at; )
		{
			char *end = NULL;
			const unsigned long code = strtoul( at, &end, 10 );
			if( end == at )
				break;
			unsigned long value = 0;
			at = end;
			if( *at == ':' )
			{
				value = strtoul( at + 1, &end, 10 );
				at = end;
			}
			if( code == 68 && (Int)value < GlassFont_families() )
				theHudFont = theHudFontSaved = (Int)value;
			if( *at != ',' )
				break;
			++at;
		}
	}
	GlassFont_setFamily( theHudFont );
	theHudGlassLook = theHudGlassLookSaved = GlassLook_fromName( prefs.getAsciiString( "GlassLook", AsciiString::TheEmptyString ).str() );
	// Button Sounds: which part sounds, which sound, how loud
	GlassSound_loadSettings( prefs );
	theHudGlassBending = theHudGlassBendingSaved = GLASS_BENDING_NORMAL;
	{
		const AsciiString bending = prefs.getAsciiString( "GlassEdgeBending", AsciiString( "Normal" ) );
		for( Int b = 0; b < GLASS_BENDINGS; b++ )
			if( bending.compareNoCase( GlassLook_bendingName( b ) ) == 0 )
				theHudGlassBending = theHudGlassBendingSaved = b;
	}
	GlassLook_setBending( theHudGlassBending );
	// the dark layer and the frost: all of both unless the layout says otherwise
	theHudGlassDarkLayer = theHudGlassDarkLayerSaved = hudGlassShare( prefs.getInt( "GlassDarkLayer", GLASS_SHARE_FULL ) );
	theHudGlassFrost = theHudGlassFrostSaved = hudGlassShare( prefs.getInt( "GlassFrost", GLASS_SHARE_FULL ) );
	GlassLook_setDarkLayer( theHudGlassDarkLayer );
	GlassLook_setFrost( theHudGlassFrost );
	// (2026-12-05 G10c) how far in from the glass's edge each starts: the glass's own unless the layout says otherwise
	theHudGlassDarkEdge = theHudGlassDarkEdgeSaved = hudGlassShare( prefs.getInt( "GlassDarkEdge", GLASS_DARK_EDGE_DEFAULT ) );
	theHudGlassFrostEdge = theHudGlassFrostEdgeSaved = hudGlassShare( prefs.getInt( "GlassFrostEdge", GLASS_FROST_EDGE_DEFAULT ) );
	GlassLook_setDarkEdge( theHudGlassDarkEdge );
	GlassLook_setFrostEdge( theHudGlassFrostEdge );
	// (G4) each glass bar's own glass colour: none unless the layout has one
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
	{
		HudGlassColour &colour = theHudGlassColour[ e ];
		colour.rgb = -1;
		colour.hue = -1;
		colour.shade = 0.5f;
		if( hudGlassColourPiece( e ) )
		{
			AsciiString key;
			key.format( "%sGlassColour", theHudElementInfo[ e ].key );
			colour.rgb = hudGlassColourParse( prefs.getAsciiString( key, AsciiString( "-1" ) ).str() );
		}
		theHudGlassColourSaved[ e ] = colour;
	}
	for( Int d = 0; d < HUD_DROP_SETTINGS; d++ )
		theHudDropPercent[ d ] = theHudDropPercentSaved[ d ] = hudCleanDropPercent( prefs.getInt( theHudDropKey[ d ], HUD_DROP_MAX_PERCENT ) );
	for( Int b = 0; b < 3; b++ )
		theHudSlideBlink[ b ] = theHudSlideBlinkSaved[ b ] = prefs.getBool( theHudSlideBlinkKey[ b ], TRUE );
	for( Int b = 0; b < HUD_SLIDE_BUTTONS; b++ )
	{
		const Int along = prefs.getInt( theHudSlideAlongKey[ b ], -1 );
		theHudSlideAlong[ b ] = theHudSlideAlongSaved[ b ] = along < 0 ? -1 : MIN( along, 1000 );
	}
	theHudTalkingHeadOn = theHudTalkingHeadOnSaved = prefs.getBool( "TalkingHeadWindow", TRUE );
	// (2026-12-05 G12) a layout saved before they could be hidden shows them, as they always were
	theHudMatchTimerShown = theHudMatchTimerShownSaved = prefs.getBool( "MatchTimerShown", TRUE );
	theHudDateTimeShown = theHudDateTimeShownSaved = prefs.getBool( "DateTimeShown", TRUE );
	// (2026-12-04) a layout saved before the row and the padding were settings keeps its look: six to a row, the
	// space there always was
	{
		Int cells = prefs.getInt( "SuperweaponTimersShown", HUD_SUPERWEAPON_CELLS_DEFAULT );
		Int columns = prefs.getInt( "SuperweaponTimersColumns", HUD_SUPERWEAPON_COLUMNS_DEFAULT );
		hudCleanSuperweaponGrid( &cells, &columns );
		theHudSuperweaponCells = theHudSuperweaponCellsSaved = cells;
		theHudSuperweaponColumns = theHudSuperweaponColumnsSaved = columns;
		theHudSuperweaponPadding = theHudSuperweaponPaddingSaved =
			hudCleanSuperweaponPadding( prefs.getInt( "SuperweaponTimersPadding", HUD_SUPERWEAPON_PADDING_DEFAULT ) );
	}
	theHudSuperweaponCountdown = theHudSuperweaponCountdownSaved = hudCleanCountdown( prefs.getInt( "SuperweaponCountdown", 5 ) );
	// (2026-12-05 G13) the Production Queue's tray; a layout saved before they were settings keeps its one row of four
	theHudProductionColumns = theHudProductionColumnsSaved =
		hudCleanRange( prefs.getInt( "ProductionQueuePerRow", HUD_PRODUCTION_COLUMNS_DEFAULT ), 1, HUD_PRODUCTION_COLUMNS_MAX );
	theHudProductionRows = theHudProductionRowsSaved = hudCleanRange( prefs.getInt( "ProductionQueueRows", 1 ), 1, HUD_PRODUCTION_ROWS_MAX );
	theHudProductionPadding = theHudProductionPaddingSaved =
		hudCleanRange( prefs.getInt( "ProductionQueuePadding", HUD_PRODUCTION_PADDING_DEFAULT ), 0, HUD_PRODUCTION_PADDING_MAX );
	theHudProductionNumber = theHudProductionNumberSaved =
		hudCleanRange( prefs.getInt( "ProductionQueueNumberSize", HUD_PRODUCTION_NUMBER_DEFAULT ), HUD_PRODUCTION_NUMBER_MIN, HUD_PRODUCTION_NUMBER_MAX );
	// (G14) the 3D cards over the buildings: today's size unless set
	theHudProductionCardSize = theHudProductionCardSizeSaved =
		hudCleanRange( prefs.getInt( "ProductionCardSize", 0 ), -HUD_PRODUCTION_CARD_SIZE_MAX, HUD_PRODUCTION_CARD_SIZE_MAX );
	// (2026-12-05) a layout saved before it was a setting counts every superweapon, as it always did; (G11) the "Count
	// for" menu's choice by its key, and a layout saved before the menu with only its enemies' tick read as All enemy;
	// (G17) the Timers menu's ticks, a row a key - and a layout with none of them shows every timer, its "Count for" read
	// into the Voice ticks
	{
		Bool anyRow = FALSE;
		for( Int row = 0; row < HUD_SW_ROWS; row++ )
		{
			AsciiString key;
			key.format( "SuperweaponTimer%s", theHudSwRows[ row ].key );
			const Int mask = prefs.getInt( key.str(), -1 );
			anyRow = anyRow || mask >= 0;
			theHudSwTicks[ row ] = (UnsignedByte)( mask >= 0 ? ( mask & HUD_SW_TICKS_ALL ) : HUD_SW_TICKS_ALL );
		}
		if( !anyRow )
		{
			Int sideBits = prefs.getBool( "SuperweaponCountdownEnemyOnly", FALSE ) ? 1 : 7, kind = HUD_COUNT_KIND_ANY;
			const AsciiString key = prefs.getAsciiString( "SuperweaponCountdownFor", AsciiString::TheEmptyString );
			for( Int i = 0; i < (Int)ARRAY_SIZE( theHudCountFor ); i++ )
				if( !key.isEmpty() && key.compareNoCase( theHudCountFor[ i ].key ) == 0 )
				{
					sideBits = theHudCountFor[ i ].sideBits;
					kind = theHudCountFor[ i ].kind;
				}
			for( Int row = 0; row < HUD_SW_ROWS; row++ )
			{
				const Bool counted = kind == HUD_COUNT_KIND_ANY || theHudSwRows[ row ].kind == kind;
				theHudSwTicks[ row ] = (UnsignedByte)( 7 | ( counted ? sideBits << 3 : 0 ) );
			}
		}
		for( Int row = 0; row < HUD_SW_ROWS; row++ )
			theHudSwTicksSaved[ row ] = theHudSwTicks[ row ];
	}
	// (G11) its voice by its key; (G66) Thematic for a layout without one -
	// the voices' new key, so a layout's Corsica or Kolt from before them starts on Thematic too - or with one no longer here
	theHudSuperweaponVoice = theHudSuperweaponVoiceSaved =
		hudCountdownVoiceOf( prefs.getAsciiString( "CountdownVoiceSuperweapons", AsciiString::TheEmptyString ), "Thematic" );
	theHudColorProfile = theHudColorProfileSaved = (Int)hudClampReal( (Real)prefs.getInt( "ColorProfile", 0 ), 0.0f, (Real)( HUD_COLOR_PROFILES - 1 ) );
	for( Int p = 0; p < HUD_COLOR_PROFILES; p++ )
	{
		HudColorSet set;
		set.theme = 0;
		set.alarm[ HUD_ALARM_ATTACK ] = set.alarm[ HUD_ALARM_PROMOTION ] = -1;
		set.linked = FALSE;
		for( Int i = 0; i < HUD_SLIDE_BUTTONS; i++ )
			set.slide[ i ] = -1;
		if( p > 0 )
		{
			AsciiString key;
			key.format( "ColorProfile%dTheme", p );
			set.theme = prefs.getInt( key.str(), 0 );
			if( !hudColorIsExact( set.theme ) && ( set.theme < 0 || set.theme >= HudColor_choices( HUD_COLOR_THEME ) ) )
				set.theme = 0;
			key.format( "ColorProfile%dAttackAlarm", p );
			set.alarm[ HUD_ALARM_ATTACK ] = hudCleanAlarm( prefs.getInt( key.str(), -1 ) );
			key.format( "ColorProfile%dPromotionAlarm", p );
			set.alarm[ HUD_ALARM_PROMOTION ] = hudCleanAlarm( prefs.getInt( key.str(), -1 ) );
			key.format( "ColorProfile%dAlarmsLinked", p );
			set.linked = prefs.getBool( key.str(), FALSE );
			for( Int i = 0; i < HUD_SLIDE_BUTTONS; i++ )
			{
				key.format( "ColorProfile%d%sSlideButton", p, theHudSlideColorKey[ i ] );
				set.slide[ i ] = hudCleanAlarm( prefs.getInt( key.str(), -1 ) );
			}
		}
		theHudColorSets[ p ] = theHudColorSetsSaved[ p ] = set;
	}
}

/// what is drawn: the preset is every piece where it always was
static const HudPlacement &hudEffective( Int element )
{
	hudLayoutLoad();
	return theHudPreset ? theHudDefault : theHudCustom[ element ];
}

HudCarry HudLayout_carryFor( Int element, Real displayWidth, Real displayHeight, Real anchorX, Real anchorY )
{
	HudCarry carry;
	carry.k = 1.0f;
	carry.dx = carry.dy = 0.0f;
	carry.ax = anchorX;
	carry.ay = anchorY;
	if( element < 0 || element >= HUD_ELEMENT_COUNT )
		return carry;
	const HudPlacement &place = hudEffective( element );
	carry.k = place.scale;
	// whole pixels, so a piece only moved is moved exactly and nothing in it is resampled
	carry.dx = (Real)REAL_TO_INT_FLOOR( place.x * displayWidth + 0.5f );
	carry.dy = (Real)REAL_TO_INT_FLOOR( place.y * displayHeight + 0.5f );
	// a piece slid down on its own button
	if( element >= HUD_ELEMENT_MINIMAP && element <= HUD_ELEMENT_SELECTION_BAR )
		carry.dy += HudDrop_pixels( element - HUD_ELEMENT_MINIMAP, displayWidth, displayHeight );
	return carry;
}

HudCarry HudLayout_carry( Int element, Real anchorX, Real anchorY )
{
	const Real width = TheDisplay ? (Real)TheDisplay->getWidth() : 0.0f;
	const Real height = TheDisplay ? (Real)TheDisplay->getHeight() : 0.0f;
	return HudLayout_carryFor( element, width, height, anchorX, anchorY );
}

Bool HudLayout_hidesArt( Int element )
{
	return element >= 0 && element < HUD_ELEMENT_COUNT && hudEffective( element ).hideArt;
}

Int HudLayout_points( Int points, Real k )
{
	if( k == 1.0f )
		return points;
	const Int sized = REAL_TO_INT_FLOOR( points * k + 0.5f );
	return sized < 4 ? 4 : sized;
}

GameFont *HudLayout_font( GameFont *base, Real k )
{
	if( base == NULL || k == 1.0f || TheFontLibrary == NULL )
		return base;
	GameFont *font = TheFontLibrary->getFont( base->nameString, HudLayout_points( base->pointSize, k ), base->bold );
	return font != NULL ? font : base;
}

//-------------------------------------------------------------------------------------------------
/** Where each piece was drawn, for Edit Mode's boxes.  The pieces drawn over the battlefield say so
	* from InGameUI::postDraw, the bar's from ControlBar::reportHudPieces, and Edit Mode counts client
	* frames (HudLayout_tick): a piece not drawn for a few is not on the screen. */
//-------------------------------------------------------------------------------------------------
static IRegion2D theHudReported[ HUD_ELEMENT_COUNT ];
static UnsignedInt theHudReportedAt[ HUD_ELEMENT_COUNT ];
static UnsignedInt theHudReportClock = 2;

void HudLayout_report( Int element, const IRegion2D &rect )
{
	if( element < 0 || element >= HUD_ELEMENT_COUNT || rect.hi.x <= rect.lo.x || rect.hi.y <= rect.lo.y )
		return;
	theHudReported[ element ] = rect;
	theHudReportedAt[ element ] = theHudReportClock;
}

Bool HudLayout_reported( Int element, IRegion2D *rect )
{
	if( element < 0 || element >= HUD_ELEMENT_COUNT || theHudReportedAt[ element ] == 0
			|| theHudReportClock - theHudReportedAt[ element ] > 3 )
		return FALSE;
	if( rect )
		*rect = theHudReported[ element ];
	return TRUE;
}

void HudLayout_tick( void )
{
	++theHudReportClock;
}

const WideChar *HudLayout_label( Int element )
{
	return element >= 0 && element < HUD_ELEMENT_COUNT ? theHudElementInfo[ element ].label : u"";
}

HudPlacement HudLayout_get( Int element )
{
	if( element < 0 || element >= HUD_ELEMENT_COUNT )
		return theHudDefault;
	return hudEffective( element );
}

/// the bar's own pieces are windows, laid out once rather than drawn each frame: they go again
static void hudRelayoutBar( void )
{
	if( TheControlBar )
		TheControlBar->relayoutForHud();
}

void HudLayout_set( Int element, const HudPlacement &place )
{
	hudLayoutLoad();
	if( element < 0 || element >= HUD_ELEMENT_COUNT )
		return;
	HudPlacement clean;
	clean.x = hudClampReal( place.x, -1.0f, 1.0f );
	clean.y = hudClampReal( place.y, -1.0f, 1.0f );
	clean.scale = hudCleanSize( place.scale );
	clean.hideArt = place.hideArt;
	if( hudSamePlacement( hudEffective( element ), clean ) )
		return;
	// the preset is not changed: it is copied, and the copy is the player's layout from now on
	if( theHudPreset )
	{
		for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
			theHudCustom[ e ] = theHudDefault;
		theHudPreset = FALSE;
	}
	theHudCustom[ element ] = clean;
	hudRelayoutBar();
}

Bool HudLayout_isPreset( void )
{
	hudLayoutLoad();
	return theHudPreset;
}

void HudLayout_usePreset( Bool preset )
{
	hudLayoutLoad();
	if( theHudPreset == preset )
		return;
	theHudPreset = preset;
	hudRelayoutBar();
}

void HudLayout_revertElement( Int element )
{
	hudLayoutLoad();
	if( element < 0 || element >= HUD_ELEMENT_COUNT )
		return;
	HudLayout_set( element, theHudPresetSaved ? theHudDefault : theHudSaved[ element ] );
	if( element == HUD_ELEMENT_SELECTION_BAR )
	{
		theHudLogoChosen = theHudLogoChosenSaved;
		theHudLogoOpacity = theHudLogoOpacitySaved;
	}
	if( element == HUD_ELEMENT_COMMAND_BAR )
	{
		// (2026-12-05) its power figures' size and backing
		theHudPowerTextSize = theHudPowerTextSizeSaved;
		theHudPowerBacking = theHudPowerBackingSaved;
		for( Int c = 0; c < POWER_BAR_COLOURS; c++ )
			theHudPowerColour[ c ] = theHudPowerColourSaved[ c ];		// (G61) and the power bar's colours
	}
	if( element == HUD_ELEMENT_STRIKE_GROUPS )
		theHudStrikeGauge = theHudStrikeGaugeSaved;		// (G61) the gauge's settings
	if( element == HUD_ELEMENT_PROMOTIONS )
		theHudPromotions = theHudPromotionsSaved;			// (G69) its lights and its promotion
	if( element == HUD_ELEMENT_TALKING_HEAD )
		theHudTalkingHeadOn = theHudTalkingHeadOnSaved;
	if( element == HUD_ELEMENT_MATCH_TIMER )
		theHudMatchTimerShown = theHudMatchTimerShownSaved;		// (2026-12-05 G12)
	if( element == HUD_ELEMENT_DATE_TIME )
		theHudDateTimeShown = theHudDateTimeShownSaved;
	if( element == HUD_ELEMENT_PRODUCTION_QUEUE )
	{
		// (2026-12-05 G13)
		theHudProductionColumns = theHudProductionColumnsSaved;
		theHudProductionRows = theHudProductionRowsSaved;
		theHudProductionPadding = theHudProductionPaddingSaved;
		theHudProductionNumber = theHudProductionNumberSaved;
		theHudProductionCardSize = theHudProductionCardSizeSaved;		// (G14)
	}
	if( element == HUD_ELEMENT_SUPERWEAPONS )
	{
		theHudSuperweaponCells = theHudSuperweaponCellsSaved;
		theHudSuperweaponCountdown = theHudSuperweaponCountdownSaved;
		for( Int row = 0; row < HUD_SW_ROWS; row++ )		// (2026-12-05; G11 the menu; G17 the ticks)
			theHudSwTicks[ row ] = theHudSwTicksSaved[ row ];
		theHudSuperweaponVoice = theHudSuperweaponVoiceSaved;				// (G11)
		theHudSuperweaponColumns = theHudSuperweaponColumnsSaved;
		theHudSuperweaponPadding = theHudSuperweaponPaddingSaved;
	}
	// the piece's slide-down, and on the Selection Bar's window the big button's
	if( element <= HUD_ELEMENT_SELECTION_BAR )
	{
		HudDrop_setPercent( element, theHudDropPercentSaved[ element ] );
		if( element == HUD_ELEMENT_SELECTION_BAR )
			HudDrop_setPercent( HUD_DROP_ALL, theHudDropPercentSaved[ HUD_DROP_ALL ] );
	}
	// (2026-12-05) the Talking Head window's own slide
	if( element == HUD_ELEMENT_TALKING_HEAD )
		HudDrop_setPercent( HUD_DROP_TALKING_HEAD_WINDOW, theHudDropPercentSaved[ HUD_DROP_TALKING_HEAD_WINDOW ] );
	// the minimap's attack alarm, the selection bar's promotion alarm
	HudAlarm_revertElement( element );
	// (hud3) its small button's colour and blink
	const Int slide = HudSlideButton_ofElement( element );
	if( slide >= 0 )
	{
		theHudColorSets[ theHudColorProfile ].slide[ slide ] = theHudColorSetsSaved[ theHudColorProfile ].slide[ slide ];
		if( slide < 3 )
			theHudSlideBlink[ slide ] = theHudSlideBlinkSaved[ slide ];
		theHudSlideAlong[ slide ] = theHudSlideAlongSaved[ slide ];
	}
	// (G4) its own glass colour
	theHudGlassColour[ element ] = theHudGlassColourSaved[ element ];
}

Bool HudLayout_elementDirty( Int element )
{
	hudLayoutLoad();
	if( element < 0 || element >= HUD_ELEMENT_COUNT )
		return FALSE;
	if( element == HUD_ELEMENT_SELECTION_BAR && theHudLogoChosen.compareNoCase( theHudLogoChosenSaved ) != 0 )
		return TRUE;
	if( element == HUD_ELEMENT_SELECTION_BAR && theHudLogoOpacity != theHudLogoOpacitySaved )
		return TRUE;
	if( element == HUD_ELEMENT_COMMAND_BAR && ( theHudPowerTextSize != theHudPowerTextSizeSaved || theHudPowerBacking != theHudPowerBackingSaved ) )
		return TRUE;		// (2026-12-05) its power figures
	if( element == HUD_ELEMENT_COMMAND_BAR && hudPowerColoursChanged() )
		return TRUE;		// (G61) the power bar's colours
	if( element == HUD_ELEMENT_STRIKE_GROUPS && !hudStrikeGaugeSame( theHudStrikeGauge, theHudStrikeGaugeSaved ) )
		return TRUE;		// (G61) the gauge's settings
	if( element == HUD_ELEMENT_PROMOTIONS && !hudPromotionsSame( theHudPromotions, theHudPromotionsSaved ) )
		return TRUE;		// (G69) the promotions window's lights and its promotion
	if( element <= HUD_ELEMENT_SELECTION_BAR && theHudDropPercent[ element ] != theHudDropPercentSaved[ element ] )
		return TRUE;
	if( element == HUD_ELEMENT_TALKING_HEAD && theHudTalkingHeadOn != theHudTalkingHeadOnSaved )
		return TRUE;
	if( element == HUD_ELEMENT_MATCH_TIMER && theHudMatchTimerShown != theHudMatchTimerShownSaved )
		return TRUE;		// (2026-12-05 G12)
	if( element == HUD_ELEMENT_DATE_TIME && theHudDateTimeShown != theHudDateTimeShownSaved )
		return TRUE;
	if( element == HUD_ELEMENT_TALKING_HEAD && theHudDropPercent[ HUD_DROP_TALKING_HEAD_WINDOW ] != theHudDropPercentSaved[ HUD_DROP_TALKING_HEAD_WINDOW ] )
		return TRUE;		// (2026-12-05) its own slide
	if( element == HUD_ELEMENT_PRODUCTION_QUEUE && ( theHudProductionColumns != theHudProductionColumnsSaved
			|| theHudProductionRows != theHudProductionRowsSaved || theHudProductionPadding != theHudProductionPaddingSaved
			|| theHudProductionNumber != theHudProductionNumberSaved || theHudProductionCardSize != theHudProductionCardSizeSaved ) )
		return TRUE;		// (2026-12-05 G13; G14 the cards)
	if( element == HUD_ELEMENT_SUPERWEAPONS && ( theHudSuperweaponCells != theHudSuperweaponCellsSaved
			|| theHudSuperweaponCountdown != theHudSuperweaponCountdownSaved || theHudSuperweaponColumns != theHudSuperweaponColumnsSaved
			|| theHudSuperweaponPadding != theHudSuperweaponPaddingSaved
			|| memcmp( theHudSwTicks, theHudSwTicksSaved, sizeof( theHudSwTicks ) ) != 0		// (2026-12-05; G11 the menu; G17)
			|| theHudSuperweaponVoice != theHudSuperweaponVoiceSaved ) )			// (G11)
		return TRUE;
	if( element == HUD_ELEMENT_SELECTION_BAR && theHudDropPercent[ HUD_DROP_ALL ] != theHudDropPercentSaved[ HUD_DROP_ALL ] )
		return TRUE;
	if( HudAlarm_elementDirty( element ) )
		return TRUE;
	const Int slide = HudSlideButton_ofElement( element );
	if( slide >= 0 && ( theHudColorSets[ theHudColorProfile ].slide[ slide ] != theHudColorSetsSaved[ theHudColorProfile ].slide[ slide ]
			|| ( slide < 3 && theHudSlideBlink[ slide ] != theHudSlideBlinkSaved[ slide ] )
			|| theHudSlideAlong[ slide ] != theHudSlideAlongSaved[ slide ] ) )
		return TRUE;
	if( theHudGlassColour[ element ].rgb != theHudGlassColourSaved[ element ].rgb )		// (G4)
		return TRUE;
	return !hudSamePlacement( hudEffective( element ), theHudPresetSaved ? theHudDefault : theHudSaved[ element ] );
}

void HudLayout_resetAll( void )
{
	hudLayoutLoad();
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
		theHudCustom[ e ] = theHudDefault;
	hudRelayoutBar();
}

void HudLayout_save( void )
{
	hudLayoutLoad();
	UserPreferences prefs;
	prefs.load( HUD_LAYOUT_FILE );
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
	{
		AsciiString key, value;
		const HudPlacement &place = theHudCustom[ e ];
		key.format( "%sX", theHudElementInfo[ e ].key );
		value.format( "%.6f", place.x );
		prefs.setAsciiString( key, value );
		key.format( "%sY", theHudElementInfo[ e ].key );
		value.format( "%.6f", place.y );
		prefs.setAsciiString( key, value );
		key.format( "%sSize", theHudElementInfo[ e ].key );
		value.format( "%.2f", place.scale );
		prefs.setAsciiString( key, value );
		key.format( "%sHideArt", theHudElementInfo[ e ].key );
		prefs.setBool( key, place.hideArt );
		theHudSaved[ e ] = place;
	}
	prefs.setAsciiString( "Layout", AsciiString( theHudPreset ? "Preset" : "Custom" ) );
	theHudPresetSaved = theHudPreset;
	prefs.setInt( "GridSpacing", theHudGrid.spacing );
	prefs.setBool( "ShowGrid", theHudGrid.show );
	prefs.setBool( "SnapToElements", theHudGrid.snap );
	theHudGridSaved = theHudGrid;
	prefs.setAsciiString( "SelectionBarLogo", theHudLogoChosen );
	theHudLogoChosenSaved = theHudLogoChosen;
	prefs.setInt( "SelectionBarLogoOpacity", theHudLogoOpacity );
	theHudLogoOpacitySaved = theHudLogoOpacity;
	prefs.setInt( "CommandBarPowerTextSize", theHudPowerTextSize );		// (2026-12-05)
	theHudPowerTextSizeSaved = theHudPowerTextSize;
	prefs.setInt( "CommandBarPowerBacking", theHudPowerBacking );
	theHudPowerBackingSaved = theHudPowerBacking;
	// (G61) the power bar's colours, -1 the default, else RRGGBB
	for( Int c = 0; c < POWER_BAR_COLOURS; c++ )
	{
		AsciiString value;
		if( theHudPowerColour[ c ].rgb < 0 )
			value = "-1";
		else
			value.format( "%06X", theHudPowerColour[ c ].rgb & 0xFFFFFF );
		prefs.setAsciiString( theHudPowerColourKey[ c ], value );
		theHudPowerColourSaved[ c ] = theHudPowerColour[ c ];
	}
	// (G61) the Strike Groups gauge
	{
		const HudStrikeGauge &gauge = theHudStrikeGauge;
		prefs.setInt( "StrikeGroupsLook", gauge.look );
		prefs.setInt( "StrikeGroupsIcon", gauge.icon );
		prefs.setInt( "StrikeGroupsIconOpacity", gauge.iconOpacity );
		prefs.setBool( "StrikeGroupsOutline", gauge.outline );
		static const char *const colourKey[ STRIKE_GAUGE_COLOURS ] = { "StrikeGroupsColour", "StrikeGroupsOutlineColour" };
		for( Int c = 0; c < STRIKE_GAUGE_COLOURS; c++ )
		{
			AsciiString value;
			if( gauge.colour[ c ].rgb < 0 )
				value = "-1";
			else
				value.format( "%06X", gauge.colour[ c ].rgb & 0xFFFFFF );
			prefs.setAsciiString( colourKey[ c ], value );
		}
		prefs.setBool( "StrikeGroupsOwnGlass", gauge.ownGlass );
		for( Int i = 0; i < STRIKE_GAUGE_GLASS_SETTINGS; i++ )
		{
			if( i == STRIKE_GAUGE_GLASS_LOOK )
				prefs.setAsciiString( theHudStrikeGaugeGlassKey[ i ], AsciiString( GlassLook_name( gauge.glass[ i ] ) ) );
			else
				prefs.setInt( theHudStrikeGaugeGlassKey[ i ], gauge.glass[ i ] );
		}
		prefs.setInt( "StrikeGroupsPlanes", gauge.planes );
		prefs.setInt( "StrikeGroupsShow", gauge.show );		// (G64)
		prefs.setAsciiString( "StrikeGroupsVoice", AsciiString( CountdownVoices_key( gauge.voice ) ) );		// (G66)
		theHudStrikeGaugeSaved = gauge;
	}
	// (G69) the General's Promotions window's lights and its promotion
	{
		const HudPromotions &promo = theHudPromotions;
		prefs.setBool( "PromotionsPathGlow", promo.pathGlow );
		prefs.setInt( "PromotionsGlowStrength", promo.glowStrength );
		prefs.setInt( "PromotionsFrameLights", promo.frameLights );
		prefs.setInt( "PromotionsLightsStrength", promo.lightsStrength );
		prefs.setInt( "PromotionsLightsSpeed", promo.speed );
		prefs.setInt( "PromotionsStarSize", promo.starSize );
		prefs.setBool( "PromotionsRankUpGlow", promo.rankUpGlow );
		prefs.setBool( "PromotionsRankUpSound", promo.rankUpSound );
		prefs.setBool( "PromotionsUnspentPulse", promo.unspentPulse );
		for( Int c = 0; c < PROMO_COLOURS; c++ )
		{
			AsciiString value;
			if( promo.colour[ c ].rgb < 0 )
				value = "-1";
			else
				value.format( "%06X", promo.colour[ c ].rgb & 0xFFFFFF );
			prefs.setAsciiString( theHudPromotionsColourKey[ c ], value );
		}
		theHudPromotionsSaved = promo;
	}
	prefs.setAsciiString( "BarStyle", theHudStyleChosen );
	theHudStyleChosenSaved = theHudStyleChosen;
	prefs.setBool( "MoneyPerMinute", theHudMoneyPerMinute );
	theHudMoneyPerMinuteSaved = theHudMoneyPerMinute;
	prefs.setInt( "SmallButtonsHidden", (Int)theHudSmallHidden );		// (G21)
	theHudSmallHiddenSaved = theHudSmallHidden;
	for( HudSmallHeightMap::const_iterator it = theHudSmallHeights.begin(); it != theHudSmallHeights.end(); ++it )
	{
		AsciiString key, value;		// (G22)
		key.format( "%s%s", HUD_SMALL_HEIGHT_KEY, it->first.c_str() );
		value.format( "%d %d", it->second.side[ HUD_SMALL_SIDE_RIGHT ], it->second.side[ HUD_SMALL_SIDE_LEFT ] );
		prefs.setAsciiString( key, value );
	}
	theHudSmallHeightsSaved = theHudSmallHeights;
	prefs.setBool( "SmallButtonsTogether", theHudSmallTogether );
	theHudSmallTogetherSaved = theHudSmallTogether;
	prefs.setAsciiString( "Font", AsciiString( GlassFont_familyKey( theHudFont ) ) );		// (G23)
	theHudFontSaved = theHudFont;
	prefs.setAsciiString( "GlassLook", AsciiString( theHudGlassLook >= 0 ? GlassLook_name( theHudGlassLook ) : "" ) );
	theHudGlassLookSaved = theHudGlassLook;
	prefs.setAsciiString( "GlassEdgeBending", AsciiString( GlassLook_bendingName( theHudGlassBending ) ) );
	theHudGlassBendingSaved = theHudGlassBending;
	prefs.setInt( "GlassDarkLayer", theHudGlassDarkLayer );
	theHudGlassDarkLayerSaved = theHudGlassDarkLayer;
	prefs.setInt( "GlassFrost", theHudGlassFrost );
	theHudGlassFrostSaved = theHudGlassFrost;
	prefs.setInt( "GlassDarkEdge", theHudGlassDarkEdge );		// (2026-12-05 G10c)
	theHudGlassDarkEdgeSaved = theHudGlassDarkEdge;
	prefs.setInt( "GlassFrostEdge", theHudGlassFrostEdge );
	theHudGlassFrostEdgeSaved = theHudGlassFrostEdge;
	// (G4) each glass bar's own glass colour: -1 none, else RRGGBB
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
	{
		if( !hudGlassColourPiece( e ) )
			continue;
		AsciiString key, value;
		key.format( "%sGlassColour", theHudElementInfo[ e ].key );
		if( theHudGlassColour[ e ].rgb < 0 )
			value = "-1";
		else
			value.format( "%06X", theHudGlassColour[ e ].rgb & 0xFFFFFF );
		prefs.setAsciiString( key, value );
		theHudGlassColourSaved[ e ] = theHudGlassColour[ e ];
	}
	GlassSound_saveSettings( prefs );
	for( Int d = 0; d < HUD_DROP_SETTINGS; d++ )
	{
		prefs.setInt( theHudDropKey[ d ], theHudDropPercent[ d ] );
		theHudDropPercentSaved[ d ] = theHudDropPercent[ d ];
	}
	for( Int b = 0; b < 3; b++ )
	{
		prefs.setBool( theHudSlideBlinkKey[ b ], theHudSlideBlink[ b ] );
		theHudSlideBlinkSaved[ b ] = theHudSlideBlink[ b ];
	}
	for( Int b = 0; b < HUD_SLIDE_BUTTONS; b++ )
	{
		prefs.setInt( theHudSlideAlongKey[ b ], theHudSlideAlong[ b ] );
		theHudSlideAlongSaved[ b ] = theHudSlideAlong[ b ];
	}
	prefs.setBool( "TalkingHeadWindow", theHudTalkingHeadOn );
	theHudTalkingHeadOnSaved = theHudTalkingHeadOn;
	prefs.setBool( "MatchTimerShown", theHudMatchTimerShown );		// (2026-12-05 G12)
	theHudMatchTimerShownSaved = theHudMatchTimerShown;
	prefs.setBool( "DateTimeShown", theHudDateTimeShown );
	theHudDateTimeShownSaved = theHudDateTimeShown;
	prefs.setInt( "SuperweaponTimersShown", theHudSuperweaponCells );
	theHudSuperweaponCellsSaved = theHudSuperweaponCells;
	prefs.setInt( "SuperweaponTimersColumns", theHudSuperweaponColumns );
	theHudSuperweaponColumnsSaved = theHudSuperweaponColumns;
	prefs.setInt( "SuperweaponTimersPadding", theHudSuperweaponPadding );
	theHudSuperweaponPaddingSaved = theHudSuperweaponPadding;
	prefs.setInt( "SuperweaponCountdown", theHudSuperweaponCountdown );
	theHudSuperweaponCountdownSaved = theHudSuperweaponCountdown;
	prefs.setInt( "ProductionQueuePerRow", theHudProductionColumns );		// (2026-12-05 G13)
	theHudProductionColumnsSaved = theHudProductionColumns;
	prefs.setInt( "ProductionQueueRows", theHudProductionRows );
	theHudProductionRowsSaved = theHudProductionRows;
	prefs.setInt( "ProductionQueuePadding", theHudProductionPadding );
	theHudProductionPaddingSaved = theHudProductionPadding;
	prefs.setInt( "ProductionQueueNumberSize", theHudProductionNumber );
	theHudProductionNumberSaved = theHudProductionNumber;
	prefs.setInt( "ProductionCardSize", theHudProductionCardSize );		// (G14)
	theHudProductionCardSizeSaved = theHudProductionCardSize;
	// (2026-12-05; G11) the countdown's voice by its key; (G17) the Timers menu's ticks, a row a key - the older
	// "Count for" choice and its tick go, as the ticks say it all now
	prefs.erase( AsciiString( "SuperweaponCountdownEnemyOnly" ) );
	prefs.erase( AsciiString( "SuperweaponCountdownFor" ) );
	for( Int row = 0; row < HUD_SW_ROWS; row++ )
	{
		AsciiString key;
		key.format( "SuperweaponTimer%s", theHudSwRows[ row ].key );
		prefs.setInt( key.str(), theHudSwTicks[ row ] );
		theHudSwTicksSaved[ row ] = theHudSwTicks[ row ];
	}
	prefs.erase( AsciiString( "SuperweaponCountdownVoice" ) );		// (G66) the two voices' key, before Data\Voices
	prefs.setAsciiString( "CountdownVoiceSuperweapons", AsciiString( CountdownVoices_key( theHudSuperweaponVoice ) ) );
	theHudSuperweaponVoiceSaved = theHudSuperweaponVoice;
	prefs.setInt( "ColorProfile", theHudColorProfile );
	theHudColorProfileSaved = theHudColorProfile;
	for( Int p = 1; p < HUD_COLOR_PROFILES; p++ )
	{
		AsciiString key;
		key.format( "ColorProfile%dTheme", p );
		prefs.setInt( key.str(), theHudColorSets[ p ].theme );
		key.format( "ColorProfile%dAttackAlarm", p );
		prefs.setInt( key.str(), theHudColorSets[ p ].alarm[ HUD_ALARM_ATTACK ] );
		key.format( "ColorProfile%dPromotionAlarm", p );
		prefs.setInt( key.str(), theHudColorSets[ p ].alarm[ HUD_ALARM_PROMOTION ] );
		key.format( "ColorProfile%dAlarmsLinked", p );
		prefs.setBool( key.str(), theHudColorSets[ p ].linked );
		for( Int i = 0; i < HUD_SLIDE_BUTTONS; i++ )
		{
			key.format( "ColorProfile%d%sSlideButton", p, theHudSlideColorKey[ i ] );
			prefs.setInt( key.str(), theHudColorSets[ p ].slide[ i ] );
		}
	}
	for( Int p = 0; p < HUD_COLOR_PROFILES; p++ )
		theHudColorSetsSaved[ p ] = theHudColorSets[ p ];
	if( !prefs.write() )
		DEBUG_LOG(( "HUD LAYOUT: could not write %s\n", HUD_LAYOUT_FILE ));
}

/// (G65) one piece's place (its X and Y) written to HudLayout.ini at once, nothing else in the file changed: the Strike Groups
/// gauge, moved by the player in a match without HUD Edit Mode.  What Revert goes back to is its new place as well.  Had the
/// move made Reforged's own layout into the player's (HudLayout_set copies the preset), the whole layout is saved instead
void HudLayout_saveElement( Int element )
{
	hudLayoutLoad();
	if( element < 0 || element >= HUD_ELEMENT_COUNT )
		return;
	if( theHudPreset != theHudPresetSaved )
	{
		HudLayout_save();
		return;
	}
	UserPreferences prefs;
	prefs.load( HUD_LAYOUT_FILE );
	const HudPlacement &place = theHudCustom[ element ];
	AsciiString key, value;
	key.format( "%sX", theHudElementInfo[ element ].key );
	value.format( "%.6f", place.x );
	prefs.setAsciiString( key, value );
	key.format( "%sY", theHudElementInfo[ element ].key );
	value.format( "%.6f", place.y );
	prefs.setAsciiString( key, value );
	theHudSaved[ element ].x = place.x;
	theHudSaved[ element ].y = place.y;
	if( !prefs.write() )
		DEBUG_LOG(( "HUD LAYOUT: could not write %s\n", HUD_LAYOUT_FILE ));
}

void HudLayout_revert( void )
{
	hudLayoutLoad();
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
		theHudCustom[ e ] = theHudSaved[ e ];
	theHudPreset = theHudPresetSaved;
	theHudGrid = theHudGridSaved;
	theHudLogoChosen = theHudLogoChosenSaved;
	theHudLogoOpacity = theHudLogoOpacitySaved;
	theHudPowerTextSize = theHudPowerTextSizeSaved;		// (2026-12-05)
	theHudPowerBacking = theHudPowerBackingSaved;
	for( Int c = 0; c < POWER_BAR_COLOURS; c++ )
		theHudPowerColour[ c ] = theHudPowerColourSaved[ c ];		// (G61)
	theHudStrikeGauge = theHudStrikeGaugeSaved;
	theHudPromotions = theHudPromotionsSaved;		// (G69)
	for( Int d = 0; d < HUD_DROP_SETTINGS; d++ )
		theHudDropPercent[ d ] = theHudDropPercentSaved[ d ];
	for( Int b = 0; b < 3; b++ )
		theHudSlideBlink[ b ] = theHudSlideBlinkSaved[ b ];
	for( Int b = 0; b < HUD_SLIDE_BUTTONS; b++ )
		theHudSlideAlong[ b ] = theHudSlideAlongSaved[ b ];
	theHudTalkingHeadOn = theHudTalkingHeadOnSaved;
	theHudMatchTimerShown = theHudMatchTimerShownSaved;		// (2026-12-05 G12)
	theHudDateTimeShown = theHudDateTimeShownSaved;
	theHudSuperweaponCells = theHudSuperweaponCellsSaved;
	theHudProductionColumns = theHudProductionColumnsSaved;		// (2026-12-05 G13)
	theHudProductionRows = theHudProductionRowsSaved;
	theHudProductionPadding = theHudProductionPaddingSaved;
	theHudProductionNumber = theHudProductionNumberSaved;
	theHudProductionCardSize = theHudProductionCardSizeSaved;		// (G14)
	theHudSuperweaponCountdown = theHudSuperweaponCountdownSaved;
	for( Int row = 0; row < HUD_SW_ROWS; row++ )		// (2026-12-05; G11 the menu; G17 the ticks)
		theHudSwTicks[ row ] = theHudSwTicksSaved[ row ];
	theHudSuperweaponVoice = theHudSuperweaponVoiceSaved;				// (G11)
	theHudSuperweaponColumns = theHudSuperweaponColumnsSaved;
	theHudSuperweaponPadding = theHudSuperweaponPaddingSaved;
	theHudColorProfile = theHudColorProfileSaved;
	for( Int p = 0; p < HUD_COLOR_PROFILES; p++ )
		theHudColorSets[ p ] = theHudColorSetsSaved[ p ];
	theHudSmallTogether = theHudSmallTogetherSaved;		// (G22)
	theHudFont = theHudFontSaved;		// (G23)
	GlassFont_setFamily( theHudFont );
	if( theHudStyleChosen.compareNoCase( theHudStyleChosenSaved ) != 0 || theHudMoneyPerMinute != theHudMoneyPerMinuteSaved
			|| theHudSmallHidden != theHudSmallHiddenSaved || theHudSmallHeights != theHudSmallHeightsSaved )
	{
		theHudStyleChosen = theHudStyleChosenSaved;
		theHudMoneyPerMinute = theHudMoneyPerMinuteSaved;
		theHudSmallHidden = theHudSmallHiddenSaved;		// (G21)
		theHudSmallHeights = theHudSmallHeightsSaved;		// (G22)
		hudStyleApply();
	}
	theHudGlassLook = theHudGlassLookSaved;
	theHudGlassBending = theHudGlassBendingSaved;
	GlassLook_setBending( theHudGlassBending );
	theHudGlassDarkLayer = theHudGlassDarkLayerSaved;
	theHudGlassFrost = theHudGlassFrostSaved;
	GlassLook_setDarkLayer( theHudGlassDarkLayer );
	GlassLook_setFrost( theHudGlassFrost );
	theHudGlassDarkEdge = theHudGlassDarkEdgeSaved;		// (2026-12-05 G10c)
	theHudGlassFrostEdge = theHudGlassFrostEdgeSaved;
	GlassLook_setDarkEdge( theHudGlassDarkEdge );
	GlassLook_setFrostEdge( theHudGlassFrostEdge );
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
		theHudGlassColour[ e ] = theHudGlassColourSaved[ e ];		// (G4)
	GlassSound_revertSettings();
	hudRelayoutBar();
}

Bool HudLayout_isDirty( void )
{
	hudLayoutLoad();
	if( theHudPreset != theHudPresetSaved )
		return TRUE;
	if( theHudLogoOpacity != theHudLogoOpacitySaved )
		return TRUE;
	if( theHudPowerTextSize != theHudPowerTextSizeSaved || theHudPowerBacking != theHudPowerBackingSaved )		// (2026-12-05)
		return TRUE;
	if( hudPowerColoursChanged() || !hudStrikeGaugeSame( theHudStrikeGauge, theHudStrikeGaugeSaved ) )		// (G61)
		return TRUE;
	if( !hudPromotionsSame( theHudPromotions, theHudPromotionsSaved ) )		// (G69)
		return TRUE;
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
		if( !hudSamePlacement( theHudCustom[ e ], theHudSaved[ e ] ) )
			return TRUE;
	for( Int d = 0; d < HUD_DROP_SETTINGS; d++ )
		if( theHudDropPercent[ d ] != theHudDropPercentSaved[ d ] )
			return TRUE;
	for( Int b = 0; b < 3; b++ )
		if( theHudSlideBlink[ b ] != theHudSlideBlinkSaved[ b ] )
			return TRUE;
	for( Int b = 0; b < HUD_SLIDE_BUTTONS; b++ )
		if( theHudSlideAlong[ b ] != theHudSlideAlongSaved[ b ] )
			return TRUE;
	if( theHudMatchTimerShown != theHudMatchTimerShownSaved || theHudDateTimeShown != theHudDateTimeShownSaved )
		return TRUE;		// (2026-12-05 G12)
	if( theHudProductionColumns != theHudProductionColumnsSaved || theHudProductionRows != theHudProductionRowsSaved
			|| theHudProductionPadding != theHudProductionPaddingSaved || theHudProductionNumber != theHudProductionNumberSaved
			|| theHudProductionCardSize != theHudProductionCardSizeSaved )
		return TRUE;		// (2026-12-05 G13; G14 the cards)
	if( theHudTalkingHeadOn != theHudTalkingHeadOnSaved || theHudSuperweaponCells != theHudSuperweaponCellsSaved
			|| theHudSuperweaponCountdown != theHudSuperweaponCountdownSaved || theHudColorProfile != theHudColorProfileSaved
			|| theHudSuperweaponColumns != theHudSuperweaponColumnsSaved || theHudSuperweaponPadding != theHudSuperweaponPaddingSaved
			|| memcmp( theHudSwTicks, theHudSwTicksSaved, sizeof( theHudSwTicks ) ) != 0		// (2026-12-05; G11 the menu; G17)
			|| theHudSuperweaponVoice != theHudSuperweaponVoiceSaved )				// (G11)
		return TRUE;
	for( Int p = 0; p < HUD_COLOR_PROFILES; p++ )
		if( !hudColorSetSame( theHudColorSets[ p ], theHudColorSetsSaved[ p ] ) )
			return TRUE;
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
		if( theHudGlassColour[ e ].rgb != theHudGlassColourSaved[ e ].rgb )		// (G4)
			return TRUE;
	return theHudGrid.spacing != theHudGridSaved.spacing || theHudGrid.show != theHudGridSaved.show
		|| theHudGrid.snap != theHudGridSaved.snap || theHudLogoChosen.compareNoCase( theHudLogoChosenSaved ) != 0
		|| theHudStyleChosen.compareNoCase( theHudStyleChosenSaved ) != 0 || theHudMoneyPerMinute != theHudMoneyPerMinuteSaved
		|| theHudSmallHidden != theHudSmallHiddenSaved		// (G21)
		|| theHudSmallHeights != theHudSmallHeightsSaved || theHudSmallTogether != theHudSmallTogetherSaved		// (G22)
		|| theHudFont != theHudFontSaved		// (G23)
		|| theHudGlassLook != theHudGlassLookSaved || theHudGlassBending != theHudGlassBendingSaved
		|| theHudGlassDarkLayer != theHudGlassDarkLayerSaved || theHudGlassFrost != theHudGlassFrostSaved
		|| theHudGlassDarkEdge != theHudGlassDarkEdgeSaved || theHudGlassFrostEdge != theHudGlassFrostEdgeSaved		// (2026-12-05 G10c)
		|| GlassSound_settingsDirty();
}

Int HudLayout_gridSpacing( void ) { hudLayoutLoad(); return theHudGrid.spacing; }
void HudLayout_setGridSpacing( Int spacing ) { hudLayoutLoad(); theHudGrid.spacing = hudCleanSpacing( spacing ); }
Bool HudLayout_showGrid( void ) { hudLayoutLoad(); return theHudGrid.show; }
void HudLayout_setShowGrid( Bool show ) { hudLayoutLoad(); theHudGrid.show = show; }
Bool HudLayout_snap( void ) { hudLayoutLoad(); return theHudGrid.snap; }
void HudLayout_setSnap( Bool snap ) { hudLayoutLoad(); theHudGrid.snap = snap; }

/// Edit Mode's own choices (the tutorial, the list's state) go straight to the file, saved or not
void HudLayout_writePreference( const char *key, Bool value )
{
	UserPreferences prefs;
	prefs.load( HUD_LAYOUT_FILE );
	prefs.setBool( AsciiString( key ), value );
	prefs.write();
}

//-------------------------------------------------------------------------------------------------
// The Selection Bar's logo (2026-12-01) ---------------------------------------------------
//-------------------------------------------------------------------------------------------------
/* With nothing selected the bar's right hand window (ControlBar.wnd:RightHUD) showed the scheme's
	 RightHUDImage.  It shows the general's own logo now - the Air Force General's for Granger, the Nuke
	 General's for Tao - and in HUD Edit Mode the player can pick any picture of the AddOns\SelectionBarLogos
	 folder in the game's folder, his own among them, as World of Warcraft takes add-ons from its AddOns
	 folder: a .tga as it is, a .png turned into a .tga the first time it is seen or changed (into the user
	 data folder's Textures\SelectionBarLogos, where the texture loader looks too).  The folder's Logos.txt
	 names its pictures, in the menu's order, and says whose own logo each is; a picture it does not name is
	 listed by its file name after the named ones.  Each is made into an Image here, so no INI is touched;
	 W3DRightHUDDraw draws it whole, never stretched.  Pictures are only looked at, nothing the game
	 computes changes. */
static const char *const HUD_LOGO_FOLDER = "AddOns\\SelectionBarLogos\\";
static const Int HUD_LOGO_MAX = 64;

struct HudLogo
{
	UnicodeString name;
	AsciiString file;											///< the picture's file name in the folder
	std::vector< AsciiString > sides;			///< the sides and generals it is the own logo of
	const Image *image;
};
static std::vector< HudLogo > theHudLogos;
static Bool theHudLogosLoaded = FALSE;

extern Bool HudLogo_pngToTarga( const char *pngPath, const char *tgaPath, Int edge );	// the end of this file

static AsciiString hudLogoTrimmed( const char *begin, const char *end )
{
	while( begin < end && ( *begin == ' ' || *begin == '\t' ) )
		++begin;
	while( end > begin && ( end[ -1 ] == ' ' || end[ -1 ] == '\t' || end[ -1 ] == '\r' ) )
		--end;
	AsciiString out;
	for( const char *c = begin; c < end; ++c )
		out.concat( *c );
	return out;
}

/// the size a 32-bit targa says it is, straight from the disk (FileSystem caches what is not there)
static Bool hudLogoTargaSize( const char *path, Int *w, Int *h )
{
	FILE *fp = fopen( path, "rb" );
	if( fp == NULL )
		return FALSE;
	unsigned char head[ 18 ];
	const Bool ok = fread( head, 1, 18, fp ) == 18;
	fclose( fp );
	if( !ok )
		return FALSE;
	*w = head[ 12 ] | ( head[ 13 ] << 8 );
	*h = head[ 14 ] | ( head[ 15 ] << 8 );
	return *w > 0 && *h > 0 && ( head[ 2 ] == 2 || head[ 2 ] == 10 ) && ( head[ 16 ] == 32 || head[ 16 ] == 24 );
}

/// a file's last change, 0 when it is not there
static UnsignedInt64 hudLogoStamp( const char *path )
{
	FileInfo info;
	if( TheFileSystem == NULL || !TheFileSystem->getFileInfo( AsciiString( path ), &info ) )
		return 0;
	return ( (UnsignedInt64)(UnsignedInt)info.timestampHigh << 32 ) | (UnsignedInt)info.timestampLow;
}

static const Image *hudLogoMakeImage( const AsciiString &file )
{
	AsciiString texture, onDisk;
	if( file.endsWithNoCase( ".png" ) )
	{
		AsciiString stem = file;
		for( Int i = 0; i < 4; i++ )
			stem.removeLastChar();
		AsciiString dir;
		dir.format( "%sTextures", TheGlobalData->getPath_UserData().str() );
		TheFileSystem->createDirectory( dir );
		dir.concat( "\\SelectionBarLogos" );
		TheFileSystem->createDirectory( dir );
		AsciiString png;
		png.format( "%s%s", HUD_LOGO_FOLDER, file.str() );
		onDisk.format( "%s\\%s.tga", dir.str(), stem.str() );
		const UnsignedInt64 made = hudLogoStamp( onDisk.str() );
		if( made == 0 || made < hudLogoStamp( png.str() ) )
		{
			if( !HudLogo_pngToTarga( png.str(), onDisk.str(), 512 ) )
			{
				DEBUG_LOG(( "SELECTION BAR LOGO: %s did not turn into a picture the game can show\n", png.str() ));
				return NULL;
			}
		}
		texture.format( "SelectionBarLogos\\%s.tga", stem.str() );
	}
	else
	{
		onDisk.format( "%s%s", HUD_LOGO_FOLDER, file.str() );
		// the texture loader looks under Art\Textures: the folder is two up from there
		texture.format( "..\\..\\%s%s", HUD_LOGO_FOLDER, file.str() );
	}
	Int w = 0, h = 0;
	if( !hudLogoTargaSize( onDisk.str(), &w, &h ) )
	{
		DEBUG_LOG(( "SELECTION BAR LOGO: %s is not a 24 or 32-bit targa\n", onDisk.str() ));
		return NULL;
	}
	Image *image = newInstance( Image );
	AsciiString name;
	name.format( "SelectionBarLogo:%s", file.str() );
	image->setName( name );
	image->setFilename( texture );
	Region2D uv;
	uv.lo.x = 0.0f;
	uv.lo.y = 0.0f;
	uv.hi.x = 1.0f;
	uv.hi.y = 1.0f;
	image->setUV( &uv );
	image->setTextureWidth( w );
	image->setTextureHeight( h );
	ICoord2D size;
	size.x = w;
	size.y = h;
	image->setImageSize( &size );
	TheMappedImageCollection->addImage( image );
	return image;
}

static void hudLogosLoad( void )
{
	if( theHudLogosLoaded || TheFileSystem == NULL || TheMappedImageCollection == NULL || TheGlobalData == NULL )
		return;
	theHudLogosLoaded = TRUE;

	// Logos.txt: name | picture | the sides it is the own logo of, comma between them
	std::vector< HudLogo > listed;
	AsciiString listPath;
	listPath.format( "%sLogos.txt", HUD_LOGO_FOLDER );
	File *list = TheFileSystem->openFile( listPath.str(), File::READ | File::BINARY );
	if( list != NULL )
	{
		const Int length = list->size();
		char *bytes = list->readEntireAndClose();
		const char *at = bytes, *end = bytes + length;
		while( at < end )
		{
			const char *lineEnd = at;
			while( lineEnd < end && *lineEnd != '\n' )
				++lineEnd;
			AsciiString line = hudLogoTrimmed( at, lineEnd );
			at = lineEnd < end ? lineEnd + 1 : end;
			if( line.isEmpty() || line.getCharAt( 0 ) == ';' || line.getCharAt( 0 ) == '#' )
				continue;
			const char *s = line.str();
			const char *bar1 = strchr( s, '|' );
			if( bar1 == NULL )
				continue;
			const char *bar2 = strchr( bar1 + 1, '|' );
			HudLogo logo;
			logo.name.translate( hudLogoTrimmed( s, bar1 ) );
			logo.file = hudLogoTrimmed( bar1 + 1, bar2 ? bar2 : s + strlen( s ) );
			logo.image = NULL;
			if( bar2 != NULL )
			{
				const char *side = bar2 + 1;
				while( *side )
				{
					const char *comma = strchr( side, ',' );
					const char *sideEnd = comma ? comma : side + strlen( side );
					AsciiString one = hudLogoTrimmed( side, sideEnd );
					if( !one.isEmpty() )
						logo.sides.push_back( one );
					side = comma ? comma + 1 : sideEnd;
				}
			}
			if( !logo.file.isEmpty() )
				listed.push_back( logo );
		}
		delete [] bytes;
	}

	// ...then every picture of the folder it does not name, by its file name
	FilenameList found;
	TheFileSystem->getFileListInDirectory( AsciiString( HUD_LOGO_FOLDER ), AsciiString( "*.tga" ), found, FALSE );
	TheFileSystem->getFileListInDirectory( AsciiString( HUD_LOGO_FOLDER ), AsciiString( "*.png" ), found, FALSE );
	for( FilenameListIter it = found.begin(); it != found.end(); ++it )
	{
		const char *path = it->str();
		const char *slash = strrchr( path, '\\' );
		const char *slash2 = strrchr( path, '/' );
		if( slash2 != NULL && ( slash == NULL || slash2 > slash ) )
			slash = slash2;
		AsciiString file( slash ? slash + 1 : path );
		Bool known = FALSE;
		for( size_t i = 0; i < listed.size() && !known; i++ )
			known = listed[ i ].file.compareNoCase( file ) == 0;
		if( known )
			continue;
		HudLogo logo;
		AsciiString stem = file;
		for( Int i = 0; i < 4; i++ )
			stem.removeLastChar();
		logo.name.translate( stem );
		logo.file = file;
		logo.image = NULL;
		listed.push_back( logo );
	}

	for( size_t i = 0; i < listed.size() && (Int)theHudLogos.size() < HUD_LOGO_MAX; i++ )
	{
		listed[ i ].image = hudLogoMakeImage( listed[ i ].file );
		if( listed[ i ].image != NULL )
			theHudLogos.push_back( listed[ i ] );
	}
	DEBUG_LOG(( "SELECTION BAR LOGO: %d of %d pictures of %s ready\n", (Int)theHudLogos.size(), (Int)listed.size(), HUD_LOGO_FOLDER ));
}

Int HudLogo_count( void )
{
	hudLogosLoad();
	return (Int)theHudLogos.size();
}

UnicodeString HudLogo_name( Int logo )
{
	hudLogosLoad();
	return logo >= 0 && logo < (Int)theHudLogos.size() ? theHudLogos[ logo ].name : UnicodeString::TheEmptyString;
}

const Image *HudLogo_image( Int logo )
{
	hudLogosLoad();
	return logo >= 0 && logo < (Int)theHudLogos.size() ? theHudLogos[ logo ].image : NULL;
}

Int HudLogo_chosen( void )
{
	hudLayoutLoad();
	hudLogosLoad();
	if( theHudLogoChosen.isEmpty() )
		return -1;
	for( Int i = 0; i < (Int)theHudLogos.size(); i++ )
		if( theHudLogos[ i ].file.compareNoCase( theHudLogoChosen ) == 0 )
			return i;
	return -1;
}

/// the logo a side wears with none picked: its own (Logos.txt), else USA's - America's own - so the bar's
/// old emblem never shows (2026-12-01); -1 with no logos
static Int hudLogoOwnIndex( void )
{
	hudLogosLoad();
	AsciiString side;
	if( TheControlBar != NULL && TheControlBar->getControlBarSchemeManager() != NULL )
		side = TheControlBar->getControlBarSchemeManager()->getCurrentSide();
	Int usa = -1;
	for( Int i = 0; i < (Int)theHudLogos.size(); i++ )
	{
		if( theHudLogos[ i ].image == NULL )
			continue;
		for( size_t s = 0; s < theHudLogos[ i ].sides.size(); s++ )
		{
			if( !side.isEmpty() && theHudLogos[ i ].sides[ s ].compareNoCase( side ) == 0 )
				return i;
			if( usa < 0 && theHudLogos[ i ].sides[ s ].compareNoCase( "America" ) == 0 )
				usa = i;
		}
	}
	if( usa < 0 && !theHudLogos.empty() && theHudLogos[ 0 ].image != NULL )
		usa = 0;
	return usa;
}

Int HudLogo_ownIndex( void )
{
	return hudLogoOwnIndex();
}

void HudLogo_choose( Int logo )
{
	hudLayoutLoad();
	hudLogosLoad();
	// picking the one the side wears anyway is going back to "its own", which follows the general played
	if( logo < 0 || logo >= (Int)theHudLogos.size() || logo == hudLogoOwnIndex() )
		theHudLogoChosen.clear();
	else
		theHudLogoChosen = theHudLogos[ logo ].file;
}

/// (2026-12-04) the logo's opacity is the player's to choose: W3DRightHUDDraw draws it so, in
/// every bar style; part of the layout (Save keeps it, Revert takes it back)
Int HudLogo_opacity( void )
{
	hudLayoutLoad();
	return theHudLogoOpacity;
}

void HudLogo_setOpacity( Int percent )
{
	hudLayoutLoad();
	theHudLogoOpacity = percent < 0 ? 0 : ( percent > 100 ? 100 : percent );
}

const Image *HudLogo_ownImage( void )
{
	const Int own = hudLogoOwnIndex();
	return own >= 0 ? theHudLogos[ own ].image : NULL;
}

const Image *HudLogo_barImage( void )
{
	// the scheme puts its RightHUDImage on the window itself (updateRightHUDImage)
	if( TheWindowManager == NULL || TheNameKeyGenerator == NULL )
		return NULL;
	GameWindow *win = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:RightHUD" ) );
	return win ? win->winGetEnabledImage( 0 ) : NULL;
}

const Image *HudLogo_forSelectionBar( void )
{
	const Int chosen = HudLogo_chosen();
	return chosen >= 0 ? theHudLogos[ chosen ].image : HudLogo_ownImage();
}

//-------------------------------------------------------------------------------------------------
/* (2026-12-01) The bar's style, picked in HUD Edit Mode's main window: Reforged's own painting, or
	 one of the folders of Frames in the game's folder.  A style folder holds Style.ini - its pictures
	 (MappedImage blocks) and then its schemes, named <folder>_<scheme>, one for each side it dresses - and
	 About.txt, its name on the first line and its makers on the second.  ControlBarSchemeManager::init reads
	 them; ControlBarScheme::init and drawPainting take the painting, the buttons and where they stand from
	 the style's scheme for the side on screen (ControlBarSchemeManager::pieceScheme).  Where the player put
	 each piece and how big (the layout above) is laid over whichever style it wears. */
//-------------------------------------------------------------------------------------------------
struct HudStyle
{
	AsciiString key;				///< its folder; empty for Reforged's own
	UnicodeString name;
	UnicodeString credits;
};
static std::vector< HudStyle > theHudStyles;
static Bool theHudStylesListed = FALSE;

static void hudStylesList( void )
{
	if( theHudStylesListed )
		return;
	theHudStylesListed = TRUE;
	HudStyle own;
	own.name = UnicodeString( u"Classic +" );
	own.credits = UnicodeString( u"The base bar under the styles" );
	theHudStyles.push_back( own );
	if( TheFileSystem == NULL )
		return;

	FilenameList found;
	TheFileSystem->getFileListInDirectory( AsciiString( HUD_STYLE_FOLDER ), AsciiString( "Style.ini" ), found, TRUE );
	for( FilenameListIter it = found.begin(); it != found.end(); ++it )
	{
		// ...\Frames\<folder>\Style.ini: the folder is the style's key
		std::string path = it->str();
		for( size_t i = 0; i < path.size(); i++ )
			if( path[ i ] == '/' )
				path[ i ] = '\\';
		const size_t file = path.rfind( '\\' );
		if( file == std::string::npos || file == 0 )
			continue;
		const size_t folder = path.rfind( '\\', file - 1 );
		const std::string key = path.substr( folder == std::string::npos ? 0 : folder + 1, file - ( folder == std::string::npos ? 0 : folder + 1 ) );
		if( key.empty() || key.find( ' ' ) != std::string::npos )
			continue;
		Bool known = FALSE;
		for( size_t i = 0; i < theHudStyles.size() && !known; i++ )
			known = theHudStyles[ i ].key.compareNoCase( key.c_str() ) == 0;
		if( known )
			continue;

		HudStyle style;
		style.key = key.c_str();
		style.name.translate( style.key );
		AsciiString aboutPath;
		aboutPath.format( "%s%s\\About.txt", HUD_STYLE_FOLDER, key.c_str() );
		File *about = TheFileSystem->openFile( aboutPath.str(), File::READ | File::BINARY );
		if( about != NULL )
		{
			const Int length = about->size();
			char *bytes = about->readEntireAndClose();
			const char *at = bytes, *end = bytes + length;
			Int line = 0;
			while( at < end && line < 2 )
			{
				const char *lineEnd = at;
				while( lineEnd < end && *lineEnd != '\n' )
					++lineEnd;
				AsciiString text = hudLogoTrimmed( at, lineEnd );
				at = lineEnd < end ? lineEnd + 1 : end;
				if( text.isEmpty() )
					continue;
				if( line == 0 )
					style.name.translate( text );
				else
					style.credits.translate( text );
				++line;
			}
			delete [] bytes;
		}
		theHudStyles.push_back( style );
		DEBUG_LOG(( "BAR STYLES: %s\n", aboutPath.str() ));
	}
	// Reforged's own first, the rest by name
	for( size_t i = 2; i < theHudStyles.size(); i++ )
	{
		for( size_t j = i; j > 1; j-- )
		{
			AsciiString a, b;
			a.translate( theHudStyles[ j - 1 ].name );
			b.translate( theHudStyles[ j ].name );
			if( a.compareNoCase( b ) <= 0 )
				break;
			HudStyle swap = theHudStyles[ j - 1 ];
			theHudStyles[ j - 1 ] = theHudStyles[ j ];
			theHudStyles[ j ] = swap;
		}
	}
	// Reforged's own hidden from the list, not deleted: it stays the only one offered when
	// Frames holds no style
	if( theHudStyles.size() > 1 )
		theHudStyles.erase( theHudStyles.begin() );
	DEBUG_LOG(( "BAR STYLES: %d in %s offered, Reforged's own %s\n", (Int)theHudStyles.size(), HUD_STYLE_FOLDER,
							theHudStyles.size() == 1 && theHudStyles[ 0 ].key.isEmpty() ? "alone" : "hidden" ));
}

Int HudStyle_count( void ) { hudStylesList(); return (Int)theHudStyles.size(); }
const char *HudStyle_folder( void ) { return HUD_STYLE_FOLDER; }

UnicodeString HudStyle_name( Int style )
{
	hudStylesList();
	return style >= 0 && style < (Int)theHudStyles.size() ? theHudStyles[ style ].name : UnicodeString::TheEmptyString;
}

UnicodeString HudStyle_credits( Int style )
{
	hudStylesList();
	return style >= 0 && style < (Int)theHudStyles.size() ? theHudStyles[ style ].credits : UnicodeString::TheEmptyString;
}

AsciiString HudStyle_key( Int style )
{
	hudStylesList();
	return style >= 0 && style < (Int)theHudStyles.size() ? theHudStyles[ style ].key : AsciiString::TheEmptyString;
}

Int HudStyle_chosen( void )
{
	hudLayoutLoad();
	hudStylesList();
	for( Int i = 0; i < (Int)theHudStyles.size(); i++ )
		if( theHudStyles[ i ].key.compareNoCase( theHudStyleChosen ) == 0 )
			return i;
	return 0;
}

extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );		///< GameLogic.cpp

AsciiString HudStyle_chosenKey( Int element )
{
	if( element < HUD_ELEMENT_MINIMAP || element > HUD_ELEMENT_SELECTION_BAR )
		return AsciiString::TheEmptyString;
	hudLayoutLoad();
	// (2026-12-11 G29) unattended test only: ZH_REPLAY_AUTOTEST "77:1" the Competitive Edition for the bar colours'
	// pictures, in memory (a test saves nothing; HudLayout_save writes the style picked, never this)
	static Int s_testStyle = -1;
	if( s_testStyle < 0 )
	{
		std::vector< UnsignedInt > values;
		s_testStyle = GameLogic_autoTestCode( 77, &values ) && !values.empty() && values.front() == 1 ? 1 : 0;
	}
	if( s_testStyle == 1 )
		return AsciiString( "CompetitiveEdition" );
	return theHudStyleChosen;
}

static void hudStyleApply( void )
{
	if( TheControlBar != NULL && TheControlBar->getControlBarSchemeManager() != NULL )
		TheControlBar->getControlBarSchemeManager()->reapplyCurrentScheme();
}

void HudStyle_choose( Int style )
{
	hudLayoutLoad();
	hudStylesList();
	const AsciiString key = style >= 0 && style < (Int)theHudStyles.size() ? theHudStyles[ style ].key : AsciiString::TheEmptyString;
	if( key.compareNoCase( theHudStyleChosen ) == 0 )
		return;
	theHudStyleChosen = key;
	hudStyleApply();
	DEBUG_LOG(( "BAR STYLES: the bar wears %s\n", key.isEmpty() ? "Reforged's own" : key.str() ));
}

//-------------------------------------------------------------------------------------------------
// Money per minute (2026-12-01) ---------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/* Ticked in HUD Edit Mode's Command Bar window, the money tab says what came in over the last minute of
	 game time beside what there is: "12,345 (+1,850/min)", in the same font at the same size.  Every bar's
	 tab is drawn wider by what the words need (ControlBarSchemeManager::drawMoneyTab), the readout and the
	 click blocker under it as wide, so it stays centred with the margins it has now.  What came in is the
	 player's score keeper's total earned - harvested, refined, picked up, paid in (ScoreKeeper::
	 addMoneyEarned) - read once a game second into a ring of the last minute's readings.  It is only read:
	 nothing the game computes changes, and a replay plays the same. */
Bool HudLayout_moneyPerMinute( void )
{
	hudLayoutLoad();
	return theHudMoneyPerMinute;
}

void HudLayout_setMoneyPerMinute( Bool on )
{
	hudLayoutLoad();
	if( theHudMoneyPerMinute == on )
		return;
	theHudMoneyPerMinute = on;
	hudStyleApply();		// the tab, the readout and its blocker laid out again at the new width
	DEBUG_LOG(( "MONEY PER MINUTE: %s\n", on ? "on" : "off" ));
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11 G21) the player can keep the small buttons off the bar for a
	* cleaner look - quick save, idle infantry, idle vehicles, aircraft and the
	* rest - all with one option or each by itself, and the ones left close up.  A
	* small button kept off the bar is hidden (ControlBar::updateSmallButtons) and
	* the ones left in its column close up round the column's middle (ControlBarScheme::init lays them out). */
//-------------------------------------------------------------------------------------------------
static const char *const theHudSmallWindow[ HUD_SMALL_BUTTONS ] =
{
	"ControlBar.wnd:ButtonRewind", "ControlBar.wnd:ButtonIdleInfantry", "ControlBar.wnd:ButtonIdleVehicle",
	"ControlBar.wnd:ButtonIdleAircraft", "ControlBar.wnd:ButtonOptions", "ControlBar.wnd:ButtonIdleWorker",
	"ControlBar.wnd:ButtonPlaceBeacon", "ControlBar.wnd:PopupCommunicator",
};

/// unattended test only, in memory and never saved: buttons kept off the bar for its pictures - ZH_REPLAY_AUTOTEST "64:M"
/// (M the buttons' bits, HudSmallButton), or HUD Edit Mode's test scene 167; (G22) the columns' heights, "65:N" the right
/// one's and "66:N" the left one's (2160ths), or scene 168
static UnsignedInt theHudSmallTestHidden = 0;
static Int theHudSmallTestHeight[ HUD_SMALL_SIDES ] = { -1, -1 };
static Bool theHudSmallTestRead = FALSE;

static void hudSmallTestRead( void )
{
	if( theHudSmallTestRead )
		return;
	theHudSmallTestRead = TRUE;
	const char *at = getenv( "ZH_REPLAY_AUTOTEST" );
	while( at != NULL && *at )
	{
		char *end = NULL;
		const unsigned long code = strtoul( at, &end, 10 );
		if( end == at )
			break;
		unsigned long value = 0;
		at = end;
		if( *at == ':' )
		{
			++at;
			value = strtoul( at, &end, 10 );
			if( end == at )
				break;
			at = end;
		}
		if( code == 64 )
			theHudSmallTestHidden = (UnsignedInt)value & ( ( 1u << HUD_SMALL_BUTTONS ) - 1u );
		else if( code == 65 )
			theHudSmallTestHeight[ HUD_SMALL_SIDE_RIGHT ] = (Int)MIN( value, 2160UL );
		else if( code == 66 )
			theHudSmallTestHeight[ HUD_SMALL_SIDE_LEFT ] = (Int)MIN( value, 2160UL );
		if( *at == ',' )
			++at;
		else
			break;
	}
}

static UnsignedInt hudSmallTestHidden( void )
{
	hudSmallTestRead();
	return theHudSmallTestHidden;
}

void HudSmall_testHide( UnsignedInt buttons )
{
	hudSmallTestRead();
	if( theHudSmallTestHidden == buttons )
		return;
	theHudSmallTestHidden = buttons;
	hudStyleApply();
}

Bool HudSmall_hidden( Int button )
{
	hudLayoutLoad();
	return button >= 0 && button < HUD_SMALL_BUTTONS && ( ( theHudSmallHidden | hudSmallTestHidden() ) & ( 1u << button ) ) != 0;
}

void HudSmall_setHidden( Int button, Bool hide )
{
	hudLayoutLoad();
	if( button < 0 || button >= HUD_SMALL_BUTTONS || ( ( theHudSmallHidden & ( 1u << button ) ) != 0 ) == hide )
		return;
	if( hide )
		theHudSmallHidden |= 1u << button;
	else
		theHudSmallHidden &= ~( 1u << button );
	hudStyleApply();		// the ones left in its column laid out again
	DEBUG_LOG(( "SMALL BUTTONS: %s %s (hidden now %02X)\n", theHudSmallWindow[ button ], hide ? "kept off the bar" : "shown",
							theHudSmallHidden ));
}

/// (G21) where ControlBarScheme::init laid the Rewind button's slot out: its offset from the idle infantry button
static Bool theRewindSlotKnown = FALSE;
static ICoord2D theRewindSlotOffset = { 0, 0 };

void HudSmall_setRewindSlot( Bool known, Int dx, Int dy )
{
	theRewindSlotKnown = known;
	theRewindSlotOffset.x = dx;
	theRewindSlotOffset.y = dy;
}

Bool HudSmall_rewindSlot( ICoord2D *offset )
{
	if( offset != NULL )
		*offset = theRewindSlotOffset;
	return theRewindSlotKnown;
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11 G22) each of the two columns of small buttons can be slid up and down by the player, from
	* where the style has it up to where its top button is at the command bar's own edge, on a slide that
	* stands upright beside its boxes.  Both go together as long as that is ticked, as it is at first;
	* unticked each is put where it is wanted, and ticked again the difference between them is kept.  With
	* one of them at its highest and the other at its lowest there is no way left to go together.  A
	* column's height runs from 0 (where the bar style puts it) to the room the style leaves over
	* it (ControlBarScheme::init: its top button up to the panel's own top edge), in 2160ths of the screen's height. */
//-------------------------------------------------------------------------------------------------
static Int theHudSmallHeightMax[ HUD_SMALL_SIDES ] = { 0, 0 };		///< the bar now worn: each column's room
static Int theHudSmallHeightDefault = 0;													///< ...and its height where its style has none saved

static std::string hudSmallStyleKey( void )
{
	std::string key( theHudStyleChosen.str() );
	for( size_t i = 0; i < key.size(); i++ )
		key[ i ] = (char)( key[ i ] == ' ' ? '_' : tolower( (unsigned char)key[ i ] ) );
	return key;
}

void HudSmall_setHeightRange( Int maxRight, Int maxLeft, Int byDefault )
{
	theHudSmallHeightMax[ HUD_SMALL_SIDE_RIGHT ] = MAX( 0, maxRight );
	theHudSmallHeightMax[ HUD_SMALL_SIDE_LEFT ] = MAX( 0, maxLeft );
	theHudSmallHeightDefault = MAX( 0, byDefault );
}

Int HudSmall_heightMax( Int side )
{
	return side >= 0 && side < HUD_SMALL_SIDES ? theHudSmallHeightMax[ side ] : 0;
}

Int HudSmall_height( Int side )
{
	if( side < 0 || side >= HUD_SMALL_SIDES )
		return 0;
	hudLayoutLoad();
	hudSmallTestRead();
	Int height = theHudSmallTestHeight[ side ];
	if( height < 0 )
	{
		HudSmallHeightMap::const_iterator it = theHudSmallHeights.find( hudSmallStyleKey() );
		height = it != theHudSmallHeights.end() && it->second.side[ side ] >= 0 ? it->second.side[ side ] : theHudSmallHeightDefault;
	}
	return MAX( 0, MIN( height, theHudSmallHeightMax[ side ] ) );
}

void HudSmall_setHeight( Int side, Int height )
{
	if( side < 0 || side >= HUD_SMALL_SIDES )
		return;
	hudLayoutLoad();
	const Int now[ HUD_SMALL_SIDES ] = { HudSmall_height( 0 ), HudSmall_height( 1 ) };
	Int to[ HUD_SMALL_SIDES ] = { now[ 0 ], now[ 1 ] };
	const Int want = MAX( 0, MIN( height, theHudSmallHeightMax[ side ] ) );
	if( theHudSmallTogether )
	{
		// both by the same step, as far as the one with less room that way lets them (a column with no room at all, in a
		// bar style that has none for it, takes no part)
		Int step = want - now[ side ];
		for( Int s = 0; s < HUD_SMALL_SIDES; s++ )
			if( theHudSmallHeightMax[ s ] > 0 )
				step = MAX( -now[ s ], MIN( step, theHudSmallHeightMax[ s ] - now[ s ] ) );
		for( Int s = 0; s < HUD_SMALL_SIDES; s++ )
			if( theHudSmallHeightMax[ s ] > 0 )
				to[ s ] += step;
	}
	else
		to[ side ] = want;
	if( to[ 0 ] == now[ 0 ] && to[ 1 ] == now[ 1 ] )
		return;
	HudSmallHeights &kept = theHudSmallHeights[ hudSmallStyleKey() ];
	kept.side[ 0 ] = to[ 0 ];
	kept.side[ 1 ] = to[ 1 ];
	hudStyleApply();		// both columns laid out again at their new heights
	DEBUG_LOG(( "SMALL BUTTONS: heights right %d, left %d (of %d, %d)%s\n", to[ HUD_SMALL_SIDE_RIGHT ], to[ HUD_SMALL_SIDE_LEFT ],
							theHudSmallHeightMax[ HUD_SMALL_SIDE_RIGHT ], theHudSmallHeightMax[ HUD_SMALL_SIDE_LEFT ],
							theHudSmallTogether ? ", together" : "" ));
}

/// (2026-12-11 G23) the HUD's font family, HUD Edit Mode's main window's "Font": every word of the HUD in it at once
Int HudFont_chosen( void )
{
	hudLayoutLoad();
	return theHudFont;
}

void HudFont_choose( Int family )
{
	hudLayoutLoad();
	if( family < 0 || family >= GlassFont_families() || family == theHudFont )
		return;
	theHudFont = family;
	GlassFont_setFamily( family );
}

/// the layout read before the first word is written, so it is in the player's family (GlassPanel.cpp asks)
void HudFont_ensureLoaded( void )
{
	hudLayoutLoad();
}

Bool HudSmall_together( void )
{
	hudLayoutLoad();
	return theHudSmallTogether;
}

void HudSmall_setTogether( Bool together )
{
	hudLayoutLoad();
	theHudSmallTogether = together;
}

/// test only: the columns' heights for a scene's pictures, in memory and never saved (-1: the player's own)
void HudSmall_testHeights( Int right, Int left )
{
	hudSmallTestRead();
	if( theHudSmallTestHeight[ HUD_SMALL_SIDE_RIGHT ] == right && theHudSmallTestHeight[ HUD_SMALL_SIDE_LEFT ] == left )
		return;
	theHudSmallTestHeight[ HUD_SMALL_SIDE_RIGHT ] = right;
	theHudSmallTestHeight[ HUD_SMALL_SIDE_LEFT ] = left;
	hudStyleApply();
}

const char *HudSmall_window( Int button )
{
	return button >= 0 && button < HUD_SMALL_BUTTONS ? theHudSmallWindow[ button ] : "";
}

/// once a client frame: a small button kept off the bar is hidden, and one given back shown again - only those this hid,
/// so a button the game itself hides stays the game's
void ControlBar::updateSmallButtons( void )
{
	static UnsignedInt hiddenHere = 0;
	if( TheWindowManager == NULL )
		return;
	for( Int b = 0; b < HUD_SMALL_BUTTONS; b++ )
	{
		if( b == HUD_SMALL_REWIND )
			continue;		// the Rewind button shows and hides itself (updateRewindButton)
		GameWindow *win = TheWindowManager->winGetWindowFromId( NULL, NAMEKEY( theHudSmallWindow[ b ] ) );
		if( win == NULL )
			continue;
		if( HudSmall_hidden( b ) )
		{
			if( !win->winIsHidden() )
				win->winHide( TRUE );
			hiddenHere |= 1u << b;
		}
		else if( ( hiddenHere & ( 1u << b ) ) != 0 )
		{
			if( win->winIsHidden() )
				win->winHide( FALSE );
			hiddenHere &= ~( 1u << b );
		}
	}
}

//=================================================================================================
// (2026-12-01) The pieces' own slide-down buttons.  The big button still
// takes all three down.  Each piece has a button of its own beside it: the
// selection bar's on the left of its edge, the command bar's on the right, the
// minimap's on the right of the minimap; and the player says how far each goes
// at the most.  A small triangle in the piece's theme colour (America's
// green, China's red, GLA's orange) stands beside the top of the piece's frame, pointing down; a click sends
// that piece down by its own slide (HUD Edit Mode), and the triangle points up to bring it back.  The piece
// is carried down the way Edit Mode carries it (HudLayout_carryFor), windows, painting and all.  Only the
// player's screen changes: nothing the game computes reads it.
//=================================================================================================
/// where a piece's button stands: the frame's top and the vertical edge it stands beside, in design units
/// (800x600), measured off each style's painting at 5120x1440; side +1: right of the edge, -1: left of it
struct HudDropAnchor
{
	Real x;
	Real top;
	Int side;
};
static const struct { const char *style; HudDropAnchor piece[ 3 ]; } theHudDropAnchors[] =
{
	{ "ControlBarPro",				{ { 140.9f, 410.8f, 1 }, { 575.9f, 497.1f, 1 }, { 676.9f, 484.6f, -1 } } },
	{ "CompetitiveEdition",		{ { 140.0f, 406.3f, 1 }, { 575.0f, 499.2f, 1 }, { 678.1f, 486.7f, -1 } } },
	{ "Classic",							{ { 131.9f, 411.7f, 1 }, { 579.7f, 491.7f, 1 }, { 660.0f, 473.8f, -1 } } },
};
/// Reforged's own painting (hidden from the list, a fallback): its plates' corners
static const HudDropAnchor theHudDropAnchorDefault[ 3 ] = { { 182.0f, 412.0f, 1 }, { 616.0f, 429.0f, 1 }, { 616.0f, 433.0f, -1 } };

static HudDropAnchor hudDropAnchor( Int piece )
{
	AsciiString style;
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	if( manager && manager->pieceStyleAndSide( HUD_ELEMENT_MINIMAP + piece, &style, NULL ) )
	{
		for( Int a = 0; a < (Int)( sizeof( theHudDropAnchors ) / sizeof( theHudDropAnchors[ 0 ] ) ); a++ )
			if( style.compareNoCase( theHudDropAnchors[ a ].style ) == 0 )
				return theHudDropAnchors[ a ].piece[ piece ];
	}
	return theHudDropAnchorDefault[ piece ];
}

void HudDrop_minimapFrame( Real *right, Real *top )
{
	const HudDropAnchor minimap = hudDropAnchor( 0 );
	if( right )
		*right = minimap.x;
	if( top )
		*top = minimap.top;
}

Int HudDrop_percent( Int which )
{
	hudLayoutLoad();
	return which >= 0 && which < HUD_DROP_SETTINGS ? theHudDropPercent[ which ] : HUD_DROP_MAX_PERCENT;
}

void HudDrop_setPercent( Int which, Int percent )
{
	hudLayoutLoad();
	if( which < 0 || which >= HUD_DROP_SETTINGS )
		return;
	percent = hudCleanDropPercent( percent );
	if( theHudDropPercent[ which ] == percent )
		return;
	theHudDropPercent[ which ] = percent;
	// a piece down already goes to its new depth at once; the big button's on its next press
	if( which < HUD_DROP_ALL && theHudDropDown[ which ] )
		hudRelayoutBar();
}

Bool HudDrop_isDown( Int piece )
{
	if( piece < 0 || piece >= 3 )
		return FALSE;
	return theHudDropDown[ piece ] || ( TheControlBar && TheControlBar->getControlBarStage() == CONTROL_BAR_STAGE_LOW );
}

/// (hud3, 2026-12-03, picture 4) the styles whose 100% is all the way down, each piece to its own line: what
/// reaches the screen's bottom edge there, in design units (measured at 5120x1440: y / 2.4).  The minimap: its frame's
/// top where its button stands (only the button is left showing); the command bar: just under its power bar (the money
/// tab and the power bar stay up, with its button - further would cut the money in half); the selection bar: its
/// frame's top (the stars, the big button and its button stay up).  The others keep EA's tenth of the screen
static const struct { const char *style; Real stop[ 3 ]; } theHudDropStops[] =
{
	{ "ControlBarPro",				{ 410.833f, 509.583f, 483.333f } },
	{ "CompetitiveEdition",		{ 412.500f, 508.333f, 485.000f } },
};
/// (classic1, 2026-12-03) Classic's lines, per side - its plates are each side's own shape - [America, China,
/// GLA][minimap, command bar, selection bar], measured off the plates (Frames\Classic\Style.ini at 1920x1080, y / 1.8): the
/// minimap's top rail where its button stands (753, 755, 751: only the button stays up); the command bar's power bar's
/// foot (America 877), or its button's foot where that stands lower (China 869, GLA 867): the money tab, the power bar and
/// the button stay up; the selection bar's frame top (845): its button, the big button's tab and the stars stay up
static const Real theHudDropClassicStops[ 3 ][ 3 ] =
{
	{ 418.333f, 487.222f, 469.444f },		// America
	{ 419.444f, 482.778f, 469.444f },		// China
	{ 417.222f, 481.667f, 469.444f },		// GLA
};
static Int hudSlideSideOf( Int which );
static Bool hudGlassDropStop( Int piece, Real *designY );

static Bool hudDropStop( Int piece, Real *designY )
{
	// (2026-12-04) Frosted Glass: the minimap's own line is its glass's (hudGlassDropStop)
	if( hudGlassDropStop( piece, designY ) )
		return TRUE;
	AsciiString style;
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	if( manager == NULL || !manager->pieceStyleAndSide( HUD_ELEMENT_MINIMAP + piece, &style, NULL ) )
		return FALSE;
	if( style.compareNoCase( "Classic" ) == 0 )
	{
		*designY = theHudDropClassicStops[ hudSlideSideOf( piece ) ][ piece ];
		return TRUE;
	}
	for( Int s = 0; s < (Int)( sizeof( theHudDropStops ) / sizeof( theHudDropStops[ 0 ] ) ); s++ )
		if( style.compareNoCase( theHudDropStops[ s ].style ) == 0 )
		{
			*designY = theHudDropStops[ s ].stop[ piece ];
			return TRUE;
		}
	return FALSE;
}

/// (hud3) the big button takes each piece down to its own line too, where the pieces have lines of their own; elsewhere
/// it drops the whole bar as EA's did
Bool HudDrop_bigButtonPerPiece( void )
{
	Real stop;
	return hudDropStop( 0, &stop ) && hudDropStop( 1, &stop ) && hudDropStop( 2, &stop );
}

/// (hud3) a slide being dragged in a window: its bar shown that far down while it is dragged (-1: none)
static Int theHudDropPreview[ 3 ] = { -1, -1, -1 };
/// (2026-12-05) ...and the Talking Head window's: shown put away that far while it is dragged (-1: none)
static Int theHudTalkingHeadPreview = -1;

void HudDrop_setPreview( Int which, Int percent )
{
	Bool changed = FALSE;
	for( Int p = 0; p < 3; p++ )
	{
		const Int want = ( which == p || which == HUD_DROP_ALL ) ? ( percent < 0 ? -1 : hudCleanDropPercent( percent ) ) : -1;
		if( theHudDropPreview[ p ] != want )
		{
			theHudDropPreview[ p ] = want;
			changed = TRUE;
		}
	}
	// (2026-12-05) the Talking Head window is drawn where it is each frame: nothing to lay out for it
	theHudTalkingHeadPreview = which == HUD_DROP_TALKING_HEAD_WINDOW && percent >= 0 ? hudCleanDropPercent( percent ) : -1;
	if( changed )
		hudRelayoutBar();
}

/// (2026-12-05) Frosted Glass: what was 80% of the way is the command bar's 100% now,
/// and what was 85% the selection bar's: further down, the button that brings the bar
/// back is out of the player's reach.  So in the glass the command bar's whole way
/// is 80% of the way it had, the selection bar's 85%, and every percent in proportion (50% half of that).  Of the piece's own
/// way at its size, not of its Edit Mode move: a piece he moved still goes down past its move as before.  The minimap and
/// every other bar style keep their way as it is.  Everything that measures a slide comes here through hudDropFull: the
/// piece's own button, the big button's per-piece way, the live picture while a slide is dragged, the small buttons riding
/// down with their glass
static Real hudGlassDropFull( Int piece, Real full, Real moved )
{
	if( ( piece != 1 && piece != 2 ) || HudGlass_look( HUD_ELEMENT_MINIMAP + piece ) < 0 )
		return full;
	const Real share = piece == 1 ? 80.0f : 85.0f;		// the old percent that is the glass's 100%
	return ( full + moved ) * share / 100.0f - moved;
}

/// how far all the way is for a piece, from where it is put, at its size
static Real hudDropFull( Int piece, Real displayWidth, Real displayHeight )
{
	const HudPlacement &place = hudEffective( HUD_ELEMENT_MINIMAP + piece );
	const Real sy = displayHeight / CONTROL_BAR_DESIGN_H;
	const Real moved = (Real)REAL_TO_INT_FLOOR( place.y * displayHeight + 0.5f );
	Real stop;
	if( hudDropStop( piece, &stop ) )
	{
		// (hud3) that line on the screen's bottom edge: sized about the screen's bottom edge, then moved, as the piece is
		const Real at = displayHeight + ( stop * sy - displayHeight ) * place.scale + moved;
		return hudGlassDropFull( piece, displayHeight - at, moved );
	}
	// the frame's top where Edit Mode has the piece; all the way leaves a tenth of the screen of it showing, as EA's big
	// button did with the whole bar
	const Real baseTop = displayHeight - ( CONTROL_BAR_DESIGN_H - hudDropAnchor( piece ).top ) * sy;
	const Real top = displayHeight + ( baseTop - displayHeight ) * place.scale + moved;
	return hudGlassDropFull( piece, 0.9f * displayHeight - top, moved );
}

Real HudDrop_pixels( Int piece, Real displayWidth, Real displayHeight )
{
	if( piece < 0 || piece >= 3 || displayHeight <= 0.0f )
		return 0.0f;
	hudLayoutLoad();
	// how far: a slide being dragged, the piece's own button, or (hud3) the big button taking each piece to its own line
	Int percent = 0;
	if( theHudDropPreview[ piece ] >= 0 )
		percent = theHudDropPreview[ piece ];
	else if( theHudDropDown[ piece ] )
		percent = theHudDropPercent[ piece ];
	else if( TheControlBar != NULL && TheControlBar->getControlBarStage() == CONTROL_BAR_STAGE_LOW && HudDrop_bigButtonPerPiece() )
		percent = theHudDropPercent[ HUD_DROP_ALL ];
	if( percent <= 0 )
		return 0.0f;
	const Real full = hudDropFull( piece, displayWidth, displayHeight );
	if( full <= 0.0f )
		return 0.0f;
	return (Real)REAL_TO_INT_FLOOR( full * (Real)percent / 100.0f + 0.5f );
}

void HudDrop_toggle( Int piece )
{
	if( piece < 0 || piece >= 3 || TheControlBar == NULL )
		return;
	if( TheControlBar->getControlBarStage() == CONTROL_BAR_STAGE_LOW )
	{
		// everything is down on the big button: this piece comes up, the other two stay down on their own
		// (the big button coming up clears the pieces' flags, so they are set after it)
		TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
		for( Int p = 0; p < 3; p++ )
			theHudDropDown[ p ] = p != piece;
	}
	else
		theHudDropDown[ piece ] = !theHudDropDown[ piece ];
	DEBUG_LOG(( "SLIDE DOWN: %s %s (%d%%)\n", theHudElementInfo[ HUD_ELEMENT_MINIMAP + piece ].key,
							theHudDropDown[ piece ] ? "down" : "up", theHudDropPercent[ piece ] ));
	hudRelayoutBar();
}

/// the flags alone, for the big button and a match's end
static void hudDropClear( void )
{
	for( Int p = 0; p < 3; p++ )
		theHudDropDown[ p ] = FALSE;
}

void HudDrop_raiseAll( void )
{
	const Bool any = theHudDropDown[ 0 ] || theHudDropDown[ 1 ] || theHudDropDown[ 2 ];
	hudDropClear();
	theHudTalkingHeadDown = FALSE;		// Edit Mode shows the window where it is
	if( any )
		hudRelayoutBar();
}

//-------------------------------------------------------------------------------------------------
// (2026-12-01) The player picks the colours,
// and the slide-down triangles and the blinking
// alerts follow them; the ones they have now are
// the default, and a choice is kept as a profile.
//-------------------------------------------------------------------------------------------------
struct HudColorChoice
{
	const WideChar *name;
	Int r, g, b;
};
static const HudColorChoice theHudThemeChoices[] =
{
	{ u"Side's Own", -1, -1, -1 },
	{ u"Green", 62, 202, 140 },		{ u"Lime", 150, 226, 60 },			{ u"Gold", 236, 196, 64 },
	{ u"Orange", 234, 142, 50 },	{ u"Red", 224, 62, 50 },				{ u"Pink", 236, 104, 184 },
	{ u"Purple", 166, 94, 236 },	{ u"Blue", 74, 134, 244 },			{ u"Cyan", 64, 204, 232 },
	{ u"White", 236, 236, 236 },
};

Int HudColor_choices( Int )
{
	return (Int)( sizeof( theHudThemeChoices ) / sizeof( theHudThemeChoices[ 0 ] ) );
}

const WideChar *HudColor_name( Int kind, Int choice )
{
	if( hudColorIsExact( choice ) )
		return u"Custom";		// (2026-12-04) typed as its code
	if( choice < 0 || choice >= HudColor_choices( kind ) )
		choice = 0;
	return theHudThemeChoices[ choice ].name;
}

Bool HudColor_rgb( Int kind, Int choice, Int *r, Int *g, Int *b )
{
	if( hudColorIsExact( choice ) )
	{
		hudColorExactRgb( choice, r, g, b );
		return TRUE;
	}
	if( choice <= 0 || choice >= HudColor_choices( kind ) )
		return FALSE;
	*r = theHudThemeChoices[ choice ].r;
	*g = theHudThemeChoices[ choice ].g;
	*b = theHudThemeChoices[ choice ].b;
	return TRUE;
}

/// the profile up, ready to change: Default is the own colours and stays so, so a change on it starts Profile 1 from them
static HudColorSet &hudColorsToChange( void )
{
	hudLayoutLoad();
	if( theHudColorProfile == 0 )
	{
		theHudColorProfile = 1;
		theHudColorSets[ 1 ].theme = 0;
		theHudColorSets[ 1 ].alarm[ HUD_ALARM_ATTACK ] = theHudColorSets[ 1 ].alarm[ HUD_ALARM_PROMOTION ] = -1;
		theHudColorSets[ 1 ].linked = FALSE;
		for( Int i = 0; i < HUD_SLIDE_BUTTONS; i++ )
			theHudColorSets[ 1 ].slide[ i ] = -1;
	}
	return theHudColorSets[ theHudColorProfile ];
}

Int HudColor_choice( Int )
{
	hudLayoutLoad();
	return theHudColorSets[ theHudColorProfile ].theme;
}

void HudColor_step( Int kind )
{
	HudColorSet &set = hudColorsToChange();
	// (2026-12-04) a colour typed as its code is not on the list: the list starts again from its top
	set.theme = hudColorIsExact( set.theme ) ? 0 : ( set.theme + 1 ) % HudColor_choices( kind );
	DEBUG_LOG(( "HUD COLOURS: profile %d, theme colour %ls\n", theHudColorProfile, HudColor_name( kind, set.theme ) ));
}

/// (2026-12-04) the theme colour typed as its code: exactly that, "Custom" (Default turns into Profile 1, as a step does)
void HudColor_setRgb( Int kind, Int rgb )
{
	HudColorSet &set = hudColorsToChange();
	set.theme = HUD_COLOR_EXACT | ( rgb & 0xFFFFFF );
	DEBUG_LOG(( "HUD COLOURS: profile %d, theme colour typed #%06X\n", theHudColorProfile, rgb & 0xFFFFFF ));
}

/// the theme colour as it shows now: the one picked or typed, else the side's own (the minimap's)
Int HudColor_shownRgb( Int kind )
{
	Int r = 0, g = 0, b = 0;
	if( !HudColor_rgb( kind, HudColor_choice( kind ), &r, &g, &b ) )
	{
		UnsignedByte rr, gg, bb, aa;
		GameGetColorComponents( HudTheme_color( 0, 255 ), &rr, &gg, &bb, &aa );
		r = rr;
		g = gg;
		b = bb;
	}
	return ( r << 16 ) | ( g << 8 ) | b;
}

Int HudColor_profile( void )
{
	hudLayoutLoad();
	return theHudColorProfile;
}

void HudColor_stepProfile( void )
{
	hudLayoutLoad();
	theHudColorProfile = ( theHudColorProfile + 1 ) % HUD_COLOR_PROFILES;
	DEBUG_LOG(( "HUD COLOURS: profile %d up (theme %ls)\n", theHudColorProfile, HudColor_name( HUD_COLOR_THEME, HudColor_choice( HUD_COLOR_THEME ) ) ));
}

const WideChar *HudColor_profileName( Int profile )
{
	static const WideChar *const names[ HUD_COLOR_PROFILES ] = { u"Default", u"Profile 1", u"Profile 2", u"Profile 3" };
	return profile >= 0 && profile < HUD_COLOR_PROFILES ? names[ profile ] : names[ 0 ];
}

//-------------------------------------------------------------------------------------------------
// (2026-12-01) The two alarms' colours.
// Each can be changed to any colour on its
// own, or the one hooked to the other; while
// a colour is being picked the bar shows what
// it looks like, and stops when that is done.
//-------------------------------------------------------------------------------------------------
/// the art's own colours, for the swatch and for the first pick from them: the lamp's red, the stars' yellow
static const Int HUD_ALARM_OWN_HUE[ HUD_ALARMS ] = { 0, 52 };
static Bool theHudAlarmPreview[ HUD_ALARMS ] = { FALSE, FALSE };
static Bool theHudAlarmHoldLit = FALSE;

Bool HudAlarm_isOwn( Int alarm )
{
	hudLayoutLoad();
	return alarm < 0 || alarm >= HUD_ALARMS || theHudColorSets[ theHudColorProfile ].alarm[ alarm ] < 0;
}

static void hudRgbHueShade( Int r, Int g, Int b, Int *hue, Real *shade );

Int HudAlarm_hue( Int alarm )
{
	if( HudAlarm_isOwn( alarm ) )
		return alarm >= 0 && alarm < HUD_ALARMS ? HUD_ALARM_OWN_HUE[ alarm ] : 0;
	const Int value = theHudColorSets[ theHudColorProfile ].alarm[ alarm ];
	if( hudColorIsExact( value ) )
	{
		// (2026-12-04) typed as its code: the slides stand at the hue and shade nearest it
		Int r, g, b, hue;
		Real shade;
		hudColorExactRgb( value, &r, &g, &b );
		hudRgbHueShade( r, g, b, &hue, &shade );
		return hue;
	}
	return value / 1000;
}

Real HudAlarm_shade( Int alarm )
{
	if( HudAlarm_isOwn( alarm ) )
		return 0.5f;
	const Int value = theHudColorSets[ theHudColorProfile ].alarm[ alarm ];
	if( hudColorIsExact( value ) )
	{
		Int r, g, b, hue;
		Real shade;
		hudColorExactRgb( value, &r, &g, &b );
		hudRgbHueShade( r, g, b, &hue, &shade );
		return shade;
	}
	return (Real)( value % 1000 ) / 1000.0f;
}

void HudAlarm_set( Int alarm, Int hue, Real shade )
{
	if( alarm < 0 || alarm >= HUD_ALARMS )
		return;
	HudColorSet &set = hudColorsToChange();
	hue = ( ( hue % 360 ) + 360 ) % 360;
	shade = shade < 0.0f ? 0.0f : ( shade > 1.0f ? 1.0f : shade );
	const Int value = hue * 1000 + REAL_TO_INT_FLOOR( shade * 1000.0f + 0.5f ) % 1001;
	set.alarm[ alarm ] = value;
	if( set.linked )
		set.alarm[ 1 - alarm ] = value;
}

/// (2026-12-04) the alarm's colour typed as its code: exactly that (linked: both)
void HudAlarm_setRgb( Int alarm, Int rgb )
{
	if( alarm < 0 || alarm >= HUD_ALARMS )
		return;
	HudColorSet &set = hudColorsToChange();
	const Int value = HUD_COLOR_EXACT | ( rgb & 0xFFFFFF );
	set.alarm[ alarm ] = value;
	if( set.linked )
		set.alarm[ 1 - alarm ] = value;
	DEBUG_LOG(( "HUD COLOURS: profile %d, the %s alarm typed #%06X%s\n", theHudColorProfile, alarm == HUD_ALARM_ATTACK ? "attack" : "promotion",
							rgb & 0xFFFFFF, set.linked ? " (both, linked)" : "" ));
}

void HudAlarm_setOwn( Int alarm )
{
	if( alarm < 0 || alarm >= HUD_ALARMS )
		return;
	HudColorSet &set = hudColorsToChange();
	set.alarm[ alarm ] = -1;
	if( set.linked )
		set.alarm[ 1 - alarm ] = -1;
	DEBUG_LOG(( "HUD COLOURS: profile %d, the %s alarm back to its own colour%s\n", theHudColorProfile,
							alarm == HUD_ALARM_ATTACK ? "attack" : "promotion", set.linked ? " (both, linked)" : "" ));
}

Bool HudAlarm_linked( void )
{
	hudLayoutLoad();
	return theHudColorSets[ theHudColorProfile ].linked;
}

void HudAlarm_setLinked( Int from, Bool linked )
{
	if( from < 0 || from >= HUD_ALARMS )
		return;
	HudColorSet &set = hudColorsToChange();
	set.linked = linked;
	// hooking them together gives the other alarm the colour of the one whose window it was done in
	if( linked )
		set.alarm[ 1 - from ] = set.alarm[ from ];
	DEBUG_LOG(( "HUD COLOURS: profile %d, the alarms %s\n", theHudColorProfile, linked ? "linked" : "apart" ));
}

/// the colour of a hue at a shade: white at 0, the hue itself at a half, black at 1
static void hudHueShadeRgb( Int hue, Real shade, Int *r, Int *g, Int *b )
{
	const Real h = (Real)( ( ( hue % 360 ) + 360 ) % 360 ) / 60.0f;
	const Int sector = (Int)h;
	const Real f = h - (Real)sector;
	Real rgb[ 3 ];
	switch( sector )
	{
		case 0:		rgb[ 0 ] = 1.0f; rgb[ 1 ] = f; rgb[ 2 ] = 0.0f; break;
		case 1:		rgb[ 0 ] = 1.0f - f; rgb[ 1 ] = 1.0f; rgb[ 2 ] = 0.0f; break;
		case 2:		rgb[ 0 ] = 0.0f; rgb[ 1 ] = 1.0f; rgb[ 2 ] = f; break;
		case 3:		rgb[ 0 ] = 0.0f; rgb[ 1 ] = 1.0f - f; rgb[ 2 ] = 1.0f; break;
		case 4:		rgb[ 0 ] = f; rgb[ 1 ] = 0.0f; rgb[ 2 ] = 1.0f; break;
		default:	rgb[ 0 ] = 1.0f; rgb[ 1 ] = 0.0f; rgb[ 2 ] = 1.0f - f; break;
	}
	for( Int i = 0; i < 3; i++ )
	{
		if( shade < 0.5f )
			rgb[ i ] = 1.0f + ( rgb[ i ] - 1.0f ) * ( shade / 0.5f );
		else
			rgb[ i ] = rgb[ i ] * ( 1.0f - ( shade - 0.5f ) / 0.5f );
	}
	*r = REAL_TO_INT_FLOOR( rgb[ 0 ] * 255.0f + 0.5f );
	*g = REAL_TO_INT_FLOOR( rgb[ 1 ] * 255.0f + 0.5f );
	*b = REAL_TO_INT_FLOOR( rgb[ 2 ] * 255.0f + 0.5f );
}

Color HudAlarm_colorOf( Int hue, Real shade )
{
	Int r, g, b;
	hudHueShadeRgb( hue, shade, &r, &g, &b );
	return GameMakeColor( r, g, b, 255 );
}

Color HudAlarm_swatch( Int alarm )
{
	if( HudAlarm_isOwn( alarm ) )
		return alarm == HUD_ALARM_PROMOTION ? GameMakeColor( 252, 226, 60, 255 ) : GameMakeColor( 236, 32, 36, 255 );
	Int r, g, b;
	const Int value = theHudColorSets[ theHudColorProfile ].alarm[ alarm ];
	if( hudColorIsExact( value ) )
		hudColorExactRgb( value, &r, &g, &b );		// (2026-12-04) typed as its code: exactly that
	else
		hudHueShadeRgb( HudAlarm_hue( alarm ), HudAlarm_shade( alarm ), &r, &g, &b );
	return GameMakeColor( r, g, b, 255 );
}

/// the alarm a piece's window holds: the minimap the attack lamp, the selection bar the promotion stars
static Int hudAlarmOfElement( Int element )
{
	return element == HUD_ELEMENT_MINIMAP ? HUD_ALARM_ATTACK : ( element == HUD_ELEMENT_SELECTION_BAR ? HUD_ALARM_PROMOTION : -1 );
}

Bool HudAlarm_elementDirty( Int element )
{
	const Int alarm = hudAlarmOfElement( element );
	if( alarm < 0 )
		return FALSE;
	hudLayoutLoad();
	const HudColorSet &now = theHudColorSets[ theHudColorProfile ];
	const HudColorSet &was = theHudColorSetsSaved[ theHudColorProfile ];
	return now.alarm[ alarm ] != was.alarm[ alarm ] || now.linked != was.linked || theHudColorProfile != theHudColorProfileSaved;
}

void HudAlarm_revertElement( Int element )
{
	const Int alarm = hudAlarmOfElement( element );
	if( alarm < 0 )
		return;
	hudLayoutLoad();
	HudColorSet &now = theHudColorSets[ theHudColorProfile ];
	const HudColorSet &was = theHudColorSetsSaved[ theHudColorProfile ];
	now.alarm[ alarm ] = was.alarm[ alarm ];
	now.linked = was.linked;
	if( now.linked )
		now.alarm[ 1 - alarm ] = was.alarm[ 1 - alarm ];
}

void HudAlarm_setPreview( Int alarm, Bool on )
{
	if( alarm >= 0 && alarm < HUD_ALARMS )
		theHudAlarmPreview[ alarm ] = on;
}

void HudAlarm_testHoldLit( Bool hold )
{
	theHudAlarmHoldLit = hold;
}

static const Image *theHudAttackLampArt = NULL;
const Image *HudAlarm_attackLampArt( void )
{
	return theHudAttackLampArt;
}

void HudAlarm_setAttackLampArt( const Image *lit )
{
	theHudAttackLampArt = lit;
}

static const Image *theHudStarDisabledArt = NULL;
void HudAlarm_setStarDisabledArt( const Image *art )
{
	theHudStarDisabledArt = art;
}

const Image *( *TheHudImageFromPixels )( const UnsignedInt *argb, Int width, Int height ) = NULL;
void ( *TheHudImageRelease )( const Image *image ) = NULL;
/// (2026-12-11 G29) the bar colours: a picture TheHudImageFromPixels made, written again with pixels of its own size,
/// in place (ControlBarScheme.cpp's copies of the art); FALSE when it could not be
Bool ( *TheHudImageRewrite )( const Image *image, const UnsignedInt *argb, Int width, Int height ) = NULL;

//-------------------------------------------------------------------------------------------------
// The art's own pixels: a picture of the bar's is a part of a texture page, read once from its file (a DDS -
// DXT1, DXT3, DXT5 or 32-bit - or a 24- or 32-bit targa, as the game finds it) and kept.
//-------------------------------------------------------------------------------------------------
struct HudArtPixels
{
	Bool read;							///< tried
	Int width, height;
	std::vector< UnsignedInt > argb;		///< empty: it would not read
};
static std::map< const Image *, HudArtPixels > theHudArtPixels;

static UnsignedInt hudRgb565( UnsignedShort c, Int alpha )
{
	const Int r = ( ( c >> 11 ) & 31 ) * 255 / 31, g = ( ( c >> 5 ) & 63 ) * 255 / 63, b = ( c & 31 ) * 255 / 31;
	return ( (UnsignedInt)alpha << 24 ) | ( (UnsignedInt)r << 16 ) | ( (UnsignedInt)g << 8 ) | (UnsignedInt)b;
}

/// one 4x4 block of a DXT texture into its sixteen pixels
static void hudDecodeDxtBlock( const UnsignedByte *block, Int format, UnsignedInt out[ 16 ] )
{
	const UnsignedByte *colour = format == 1 ? block : block + 8;
	const UnsignedShort c0 = (UnsignedShort)( colour[ 0 ] | ( colour[ 1 ] << 8 ) );
	const UnsignedShort c1 = (UnsignedShort)( colour[ 2 ] | ( colour[ 3 ] << 8 ) );
	UnsignedInt palette[ 4 ];
	palette[ 0 ] = hudRgb565( c0, 255 );
	palette[ 1 ] = hudRgb565( c1, 255 );
	const Int r0 = ( palette[ 0 ] >> 16 ) & 255, g0 = ( palette[ 0 ] >> 8 ) & 255, b0 = palette[ 0 ] & 255;
	const Int r1 = ( palette[ 1 ] >> 16 ) & 255, g1 = ( palette[ 1 ] >> 8 ) & 255, b1 = palette[ 1 ] & 255;
	if( format != 1 || c0 > c1 )
	{
		palette[ 2 ] = 0xFF000000 | ( ( ( 2 * r0 + r1 ) / 3 ) << 16 ) | ( ( ( 2 * g0 + g1 ) / 3 ) << 8 ) | ( ( 2 * b0 + b1 ) / 3 );
		palette[ 3 ] = 0xFF000000 | ( ( ( r0 + 2 * r1 ) / 3 ) << 16 ) | ( ( ( g0 + 2 * g1 ) / 3 ) << 8 ) | ( ( b0 + 2 * b1 ) / 3 );
	}
	else
	{
		palette[ 2 ] = 0xFF000000 | ( ( ( r0 + r1 ) / 2 ) << 16 ) | ( ( ( g0 + g1 ) / 2 ) << 8 ) | ( ( b0 + b1 ) / 2 );
		palette[ 3 ] = 0x00000000;		// DXT1's see-through
	}
	const UnsignedInt bits = colour[ 4 ] | ( colour[ 5 ] << 8 ) | ( colour[ 6 ] << 16 ) | ( (UnsignedInt)colour[ 7 ] << 24 );
	for( Int i = 0; i < 16; i++ )
		out[ i ] = palette[ ( bits >> ( 2 * i ) ) & 3 ];
	if( format == 3 )
	{
		for( Int i = 0; i < 16; i++ )
		{
			const Int a4 = ( block[ i / 2 ] >> ( ( i & 1 ) * 4 ) ) & 15;
			out[ i ] = ( out[ i ] & 0x00FFFFFF ) | ( (UnsignedInt)( a4 * 17 ) << 24 );
		}
	}
	else if( format == 5 )
	{
		const Int a0 = block[ 0 ], a1 = block[ 1 ];
		Int alphas[ 8 ];
		alphas[ 0 ] = a0;
		alphas[ 1 ] = a1;
		if( a0 > a1 )
			for( Int k = 1; k < 7; k++ )
				alphas[ k + 1 ] = ( ( 7 - k ) * a0 + k * a1 ) / 7;
		else
		{
			for( Int k = 1; k < 5; k++ )
				alphas[ k + 1 ] = ( ( 5 - k ) * a0 + k * a1 ) / 5;
			alphas[ 6 ] = 0;
			alphas[ 7 ] = 255;
		}
		UnsignedInt lo = block[ 2 ] | ( block[ 3 ] << 8 ) | ( block[ 4 ] << 16 );
		UnsignedInt hi = block[ 5 ] | ( block[ 6 ] << 8 ) | ( block[ 7 ] << 16 );
		for( Int i = 0; i < 16; i++ )
		{
			const Int index = i < 8 ? ( lo >> ( 3 * i ) ) & 7 : ( hi >> ( 3 * ( i - 8 ) ) ) & 7;
			out[ i ] = ( out[ i ] & 0x00FFFFFF ) | ( (UnsignedInt)alphas[ index ] << 24 );
		}
	}
}

/// a rectangle of a DDS file's top picture; FALSE if it is not one of the kinds read here
static Bool hudReadDds( const UnsignedByte *data, Int length, Int x0, Int y0, Int w, Int h, std::vector< UnsignedInt > &out )
{
	if( length < 128 || data[ 0 ] != 'D' || data[ 1 ] != 'D' || data[ 2 ] != 'S' || data[ 3 ] != ' ' )
		return FALSE;
	#define DDS_U32( at ) ( (UnsignedInt)data[ at ] | ( (UnsignedInt)data[ ( at ) + 1 ] << 8 ) | ( (UnsignedInt)data[ ( at ) + 2 ] << 16 ) | ( (UnsignedInt)data[ ( at ) + 3 ] << 24 ) )
	const Int height = (Int)DDS_U32( 12 ), width = (Int)DDS_U32( 16 );
	const UnsignedInt flags = DDS_U32( 80 ), fourCC = DDS_U32( 84 ), bitCount = DDS_U32( 88 );
	#undef DDS_U32
	if( x0 < 0 || y0 < 0 || x0 + w > width || y0 + h > height )
		return FALSE;
	out.assign( (size_t)w * h, 0 );
	const UnsignedByte *pixels = data + 128;
	Int format = 0;
	if( flags & 0x4 )
	{
		if( fourCC == 0x31545844 ) format = 1;				// "DXT1"
		else if( fourCC == 0x33545844 ) format = 3;		// "DXT3"
		else if( fourCC == 0x35545844 ) format = 5;		// "DXT5"
		else return FALSE;
		const Int blockBytes = format == 1 ? 8 : 16;
		const Int blocksWide = ( width + 3 ) / 4;
		for( Int by = y0 / 4; by <= ( y0 + h - 1 ) / 4; by++ )
		{
			for( Int bx = x0 / 4; bx <= ( x0 + w - 1 ) / 4; bx++ )
			{
				const Int at = ( by * blocksWide + bx ) * blockBytes;
				if( 128 + at + blockBytes > length )
					return FALSE;
				UnsignedInt block[ 16 ];
				hudDecodeDxtBlock( pixels + at, format, block );
				for( Int i = 0; i < 16; i++ )
				{
					const Int x = bx * 4 + ( i & 3 ) - x0, y = by * 4 + ( i >> 2 ) - y0;
					if( x >= 0 && x < w && y >= 0 && y < h )
						out[ (size_t)y * w + x ] = block[ i ];
				}
			}
		}
		return TRUE;
	}
	if( bitCount != 32 )
		return FALSE;
	// 32 bits a pixel, stored B G R A
	for( Int y = 0; y < h; y++ )
	{
		const Int at = ( ( y0 + y ) * width + x0 ) * 4;
		if( 128 + at + w * 4 > length )
			return FALSE;
		for( Int x = 0; x < w; x++ )
		{
			const UnsignedByte *p = pixels + at + x * 4;
			out[ (size_t)y * w + x ] = ( (UnsignedInt)p[ 3 ] << 24 ) | ( (UnsignedInt)p[ 2 ] << 16 ) | ( (UnsignedInt)p[ 1 ] << 8 ) | p[ 0 ];
		}
	}
	return TRUE;
}

/// a rectangle of a targa (24 or 32 bits, plain or run-length)
static Bool hudReadTarga( const UnsignedByte *data, Int length, Int x0, Int y0, Int w, Int h, std::vector< UnsignedInt > &out )
{
	if( length < 18 || data[ 1 ] != 0 || ( data[ 2 ] != 2 && data[ 2 ] != 10 ) || ( data[ 16 ] != 24 && data[ 16 ] != 32 ) )
		return FALSE;
	const Int width = data[ 12 ] | ( data[ 13 ] << 8 ), height = data[ 14 ] | ( data[ 15 ] << 8 );
	const Int bytes = data[ 16 ] / 8;
	const Bool topOrigin = ( data[ 17 ] & 0x20 ) != 0;
	if( x0 < 0 || y0 < 0 || x0 + w > width || y0 + h > height )
		return FALSE;
	out.assign( (size_t)w * h, 0 );
	Int cursor = 18 + data[ 0 ];
	const Int count = width * height;
	Int pixel = 0;
	UnsignedInt value = 0;
	while( pixel < count )
	{
		Int run = 1;
		Bool repeated = FALSE;
		if( data[ 2 ] == 10 )
		{
			if( cursor >= length )
				return FALSE;
			const UnsignedByte packet = data[ cursor++ ];
			repeated = ( packet & 0x80 ) != 0;
			run = ( packet & 0x7f ) + 1;
		}
		for( Int i = 0; i < run && pixel < count; i++, pixel++ )
		{
			if( !repeated || i == 0 )
			{
				if( cursor + bytes > length )
					return FALSE;
				const UnsignedByte *p = data + cursor;
				value = ( ( bytes == 4 ? (UnsignedInt)p[ 3 ] : 255u ) << 24 ) | ( (UnsignedInt)p[ 2 ] << 16 ) | ( (UnsignedInt)p[ 1 ] << 8 ) | p[ 0 ];
				cursor += bytes;
			}
			const Int x = pixel % width - x0;
			const Int y = ( topOrigin ? pixel / width : height - 1 - pixel / width ) - y0;
			if( x >= 0 && x < w && y >= 0 && y < h )
				out[ (size_t)y * w + x ] = value;
		}
	}
	return TRUE;
}

/// a picture's own pixels, read from its texture page the first time
static const HudArtPixels &hudArtPixels( const Image *image )
{
	HudArtPixels &art = theHudArtPixels[ image ];
	if( art.read )
		return art;
	art.read = TRUE;
	art.width = art.height = 0;
	if( image == NULL || TheFileSystem == NULL || BitTest( image->getStatus(), IMAGE_STATUS_RAW_TEXTURE )
			|| BitTest( image->getStatus(), IMAGE_STATUS_ROTATED_90_CLOCKWISE ) )
		return art;
	const ICoord2D *page = image->getTextureSize();
	const Region2D *uv = image->getUV();
	const Int x0 = REAL_TO_INT_FLOOR( uv->lo.x * page->x + 0.5f ), y0 = REAL_TO_INT_FLOOR( uv->lo.y * page->y + 0.5f );
	const Int w = REAL_TO_INT_FLOOR( ( uv->hi.x - uv->lo.x ) * page->x + 0.5f ), h = REAL_TO_INT_FLOOR( ( uv->hi.y - uv->lo.y ) * page->y + 0.5f );
	if( w <= 0 || h <= 0 || w > 2048 || h > 2048 )
		return art;
	// the file as the game finds it: its .dds before the .tga the picture names
	AsciiString name = image->getFilename();
	AsciiString stem = name;
	const char *dot = strrchr( name.str(), '.' );
	if( dot != NULL )
	{
		stem.clear();
		for( const char *c = name.str(); c < dot; c++ )
			stem.concat( *c );
	}
	const char *tries[ 4 ] = { "dds", "tga", NULL, NULL };
	for( Int t = 0; tries[ t ] != NULL && art.argb.empty(); t++ )
	{
		AsciiString path;
		path.format( "Art\\Textures\\%s.%s", stem.str(), tries[ t ] );
		File *file = TheFileSystem->openFile( path.str(), File::READ | File::BINARY );
		if( file == NULL )
			continue;
		const Int length = file->size();
		char *bytes = file->readEntireAndClose();
		std::vector< UnsignedInt > pixels;
		const Bool ok = t == 0 ? hudReadDds( (const UnsignedByte *)bytes, length, x0, y0, w, h, pixels )
													 : hudReadTarga( (const UnsignedByte *)bytes, length, x0, y0, w, h, pixels );
		delete [] bytes;
		if( ok )
		{
			art.argb.swap( pixels );
			art.width = w;
			art.height = h;
		}
		DEBUG_LOG(( "HUD ALARM ART: '%s' %s (%dx%d at %d,%d)\n", path.str(), ok ? "read" : "not one read here", w, h, x0, y0 ));
	}
	return art;
}

/// (2026-12-11 G29) a picture's whole texture page, read as hudArtPixels reads a picture of it (its .dds before the .tga
/// it names), for the bar colours (ControlBarScheme.cpp); FALSE when it would not read
Bool HudArt_readPage( const Image *image, Int *width, Int *height, std::vector< UnsignedInt > &argb )
{
	*width = *height = 0;
	argb.clear();
	if( image == NULL || TheFileSystem == NULL || BitTest( image->getStatus(), IMAGE_STATUS_RAW_TEXTURE ) )
		return FALSE;
	const ICoord2D *page = image->getTextureSize();
	if( page->x <= 0 || page->y <= 0 || page->x > 4096 || page->y > 4096 )
		return FALSE;
	AsciiString name = image->getFilename();
	AsciiString stem = name;
	const char *dot = strrchr( name.str(), '.' );
	if( dot != NULL )
	{
		stem.clear();
		for( const char *c = name.str(); c < dot; c++ )
			stem.concat( *c );
	}
	const char *tries[ 2 ] = { "dds", "tga" };
	for( Int t = 0; t < 2; t++ )
	{
		AsciiString path;
		path.format( "Art\\Textures\\%s.%s", stem.str(), tries[ t ] );
		File *file = TheFileSystem->openFile( path.str(), File::READ | File::BINARY );
		if( file == NULL )
			continue;
		const Int length = file->size();
		char *bytes = file->readEntireAndClose();
		std::vector< UnsignedInt > pixels;
		const Bool ok = bytes != NULL && ( t == 0 ? hudReadDds( (const UnsignedByte *)bytes, length, 0, 0, page->x, page->y, pixels )
																							 : hudReadTarga( (const UnsignedByte *)bytes, length, 0, 0, page->x, page->y, pixels ) );
		delete [] bytes;
		DEBUG_LOG(( "BAR COLOURS: '%s' %s (%dx%d)\n", path.str(), ok ? "read" : "not one read here", page->x, page->y ));
		if( ok )
		{
			argb.swap( pixels );
			*width = page->x;
			*height = page->y;
			return TRUE;
		}
	}
	return FALSE;
}

static void hudHsv( UnsignedInt argb, Real *h, Real *s, Real *v )
{
	const Real r = ( ( argb >> 16 ) & 255 ) / 255.0f, g = ( ( argb >> 8 ) & 255 ) / 255.0f, b = ( argb & 255 ) / 255.0f;
	const Real mx = MAX( r, MAX( g, b ) ), mn = MIN( r, MIN( g, b ) );
	*v = mx;
	*s = mx > 0.0f ? ( mx - mn ) / mx : 0.0f;
	if( mx - mn <= 0.0001f )
		*h = 0.0f;
	else if( mx == r )
		*h = 60.0f * (Real)fmod( ( g - b ) / ( mx - mn ) + 6.0f, 6.0 );
	else if( mx == g )
		*h = 60.0f * ( ( b - r ) / ( mx - mn ) + 2.0f );
	else
		*h = 60.0f * ( ( r - g ) / ( mx - mn ) + 4.0f );
}

static Real hudHueApart( Real a, Real b )
{
	Real d = (Real)fabs( a - b );
	return d > 180.0f ? 360.0f - d : d;
}

/// an alarm's lit picture turned to a colour: the art's lit pixels - those of its own lit hue, coloured - take the
/// colour, as bright as they were; the rest of the picture as it is.  The own lit hue is read off the art: the hue
/// of the pixels that differ most from its unlit picture (the stars, the lamp)
static Bool hudRecolourArt( const HudArtPixels &lit, const HudArtPixels *unlit, Int r, Int g, Int b, std::vector< UnsignedInt > &out )
{
	if( lit.argb.empty() )
		return FALSE;
	const size_t count = lit.argb.size();
	const Bool compare = unlit != NULL && unlit->width == lit.width && unlit->height == lit.height && !unlit->argb.empty();
	// the lit hue: a mean over the coloured pixels the lighting changed, weighted by how coloured and bright they are
	Real sx = 0.0f, sy = 0.0f;
	std::vector< Real > values;
	for( size_t i = 0; i < count; i++ )
	{
		const UnsignedInt p = lit.argb[ i ];
		if( ( p >> 24 ) < 32 )
			continue;
		Real h, s, v;
		hudHsv( p, &h, &s, &v );
		Real changed = 1.0f;
		if( compare )
		{
			const UnsignedInt q = unlit->argb[ i ];
			const Int d = abs( (Int)( ( p >> 16 ) & 255 ) - (Int)( ( q >> 16 ) & 255 ) ) + abs( (Int)( ( p >> 8 ) & 255 ) - (Int)( ( q >> 8 ) & 255 ) )
										+ abs( (Int)( p & 255 ) - (Int)( q & 255 ) );
			changed = d > 90 ? 1.0f : 0.0f;
		}
		const Real weight = changed * s * v;
		if( weight <= 0.05f )
			continue;
		sx += weight * (Real)cos( h * PI / 180.0f );
		sy += weight * (Real)sin( h * PI / 180.0f );
		values.push_back( v );
	}
	if( values.empty() )
		return FALSE;
	Real ownHue = (Real)( atan2( sy, sx ) * 180.0 / PI );
	if( ownHue < 0.0f )
		ownHue += 360.0f;
	std::sort( values.begin(), values.end() );
	const Real bright = MAX( 0.2f, values[ ( values.size() * 9 ) / 10 ] );
	out.resize( count );
	for( size_t i = 0; i < count; i++ )
	{
		const UnsignedInt p = lit.argb[ i ];
		Real h, s, v;
		hudHsv( p, &h, &s, &v );
		// how much of it is the lit colour: coloured enough, and near the lit hue (a soft edge either side)
		Real w = ( s - 0.12f ) / 0.25f;
		w = w < 0.0f ? 0.0f : ( w > 1.0f ? 1.0f : w );
		const Real apart = hudHueApart( h, ownHue );
		Real onHue = 1.0f - ( apart - 35.0f ) / 30.0f;
		onHue = onHue < 0.0f ? 0.0f : ( onHue > 1.0f ? 1.0f : onHue );
		w *= onHue;
		// with the unlit picture to hand, only what the lighting changed: GLA's tan plate is near the stars' yellow
		// but the same lit or not, and keeps its colour (unchanged up to 40 apart, all the new colour from 120)
		if( compare )
		{
			const UnsignedInt q = unlit->argb[ i ];
			const Int d = abs( (Int)( ( p >> 16 ) & 255 ) - (Int)( ( q >> 16 ) & 255 ) ) + abs( (Int)( ( p >> 8 ) & 255 ) - (Int)( ( q >> 8 ) & 255 ) )
										+ abs( (Int)( p & 255 ) - (Int)( q & 255 ) );
			Real lighting = ( d - 40.0f ) / 80.0f;
			lighting = lighting < 0.0f ? 0.0f : ( lighting > 1.0f ? 1.0f : lighting );
			w *= lighting;
		}
		const Real k = MIN( 1.0f, v / bright );
		const Int nr = REAL_TO_INT_FLOOR( r * k + 0.5f ), ng = REAL_TO_INT_FLOOR( g * k + 0.5f ), nb = REAL_TO_INT_FLOOR( b * k + 0.5f );
		const Int pr = ( p >> 16 ) & 255, pg = ( p >> 8 ) & 255, pb = p & 255;
		const Int or_ = REAL_TO_INT_FLOOR( pr + ( nr - pr ) * w + 0.5f ), og = REAL_TO_INT_FLOOR( pg + ( ng - pg ) * w + 0.5f ),
							ob = REAL_TO_INT_FLOOR( pb + ( nb - pb ) * w + 0.5f );
		out[ i ] = ( p & 0xFF000000 ) | ( (UnsignedInt)MIN( 255, MAX( 0, or_ ) ) << 16 ) | ( (UnsignedInt)MIN( 255, MAX( 0, og ) ) << 8 )
							 | (UnsignedInt)MIN( 255, MAX( 0, ob ) );
	}
	return TRUE;
}

/// an alarm's lit picture in its colour, made when the colour or the art changes and kept; the art itself when it
/// is the own colour, or when its pixels cannot be read or a picture made
struct HudAlarmMade
{
	const Image *source;
	UnsignedInt colour;
	const Image *made;
};
static HudAlarmMade theHudAlarmMade[ HUD_ALARMS ] = { { NULL, 0, NULL }, { NULL, 0, NULL } };
static std::vector< const Image * > theHudAlarmRetired;		///< let go of next frame, once nothing still draws them

static const Image *hudAlarmLit( Int alarm, const Image *lit, const Image *unlit )
{
	if( lit == NULL || alarm < 0 || alarm >= HUD_ALARMS || HudAlarm_isOwn( alarm ) || TheHudImageFromPixels == NULL )
		return lit;
	const Color want = HudAlarm_swatch( alarm );
	HudAlarmMade &made = theHudAlarmMade[ alarm ];
	if( made.made != NULL && made.source == lit && made.colour == (UnsignedInt)want )
		return made.made;
	const HudArtPixels &art = hudArtPixels( lit );
	const HudArtPixels *plain = unlit != NULL ? &hudArtPixels( unlit ) : NULL;
	std::vector< UnsignedInt > pixels;
	UnsignedByte r, g, b, a;
	GameGetColorComponents( want, &r, &g, &b, &a );
	if( !hudRecolourArt( art, plain, r, g, b, pixels ) )
		return lit;
	const Image *picture = TheHudImageFromPixels( &pixels[ 0 ], art.width, art.height );
	if( picture == NULL )
		return lit;
	if( made.made != NULL )
		theHudAlarmRetired.push_back( made.made );
	made.source = lit;
	made.colour = (UnsignedInt)want;
	made.made = picture;
	return picture;
}

Color HudTheme_color( Int piece, Int alpha )
{
	// the player's theme colour first, then the side's own
	Int r, g, b;
	if( HudColor_rgb( HUD_COLOR_THEME, HudColor_choice( HUD_COLOR_THEME ), &r, &g, &b ) )
		return GameMakeColor( r, g, b, alpha );
	AsciiString side;
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	if( manager )
		manager->pieceStyleAndSide( HUD_ELEMENT_MINIMAP + piece, NULL, &side );
	// sampled off the paintings: China's red and GLA's orange trim, America's green buttons (the observer's
	// bar wears America's)
	if( side.startsWithNoCase( "China" ) )
		return GameMakeColor( 224, 62, 50, alpha );
	if( side.startsWithNoCase( "GLA" ) )
		return GameMakeColor( 234, 142, 50, alpha );
	return GameMakeColor( 62, 202, 140, alpha );
}

//-------------------------------------------------------------------------------------------------
// (2026-12-01) The Talking Head / Scenario Window (ControlBar.h).
// Slightly bigger than the minimap, in the minimap's own frame: its top
// edge, and the same again, turned round, at the bottom.
//-------------------------------------------------------------------------------------------------
/// a little bigger than the minimap's frame, this many times its width and height (Edit Mode sizes it from there)
static const Real HUD_TALKING_HEAD_SCALE = 1.25f;

Int HudSuperweapons_cells( void )
{
	hudLayoutLoad();
	return theHudSuperweaponCells;
}

void HudSuperweapons_setCells( Int cells )
{
	hudLayoutLoad();
	// (2026-12-04) the rows grow down to hold them, and past the last row (the tenth, 2026-12-05) they widen
	hudCleanSuperweaponGrid( &cells, &theHudSuperweaponColumns );
	theHudSuperweaponCells = cells;
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-04) The timers' grid (ControlBar.h): the timers and how many to a row are kept, the rows are what
	* they come to.  A row made shorter keeps the timers, in more rows, unless the most rows (HUD_SUPERWEAPON_ROWS_MAX, ten
	* since 2026-12-05) can no longer hold them; the rows set by hand are filled. */
//-------------------------------------------------------------------------------------------------
Int HudSuperweapons_columns( void )
{
	hudLayoutLoad();
	return theHudSuperweaponColumns;
}

void HudSuperweapons_setColumns( Int columns )
{
	hudLayoutLoad();
	theHudSuperweaponColumns = columns < 1 ? 1 : ( columns > HUD_SUPERWEAPON_COLUMNS_MAX ? HUD_SUPERWEAPON_COLUMNS_MAX : columns );
	if( theHudSuperweaponCells > theHudSuperweaponColumns * HUD_SUPERWEAPON_ROWS_MAX )
		theHudSuperweaponCells = theHudSuperweaponColumns * HUD_SUPERWEAPON_ROWS_MAX;
}

Int HudSuperweapons_rows( void )
{
	hudLayoutLoad();
	return ( theHudSuperweaponCells + theHudSuperweaponColumns - 1 ) / theHudSuperweaponColumns;
}

void HudSuperweapons_setRows( Int rows )
{
	hudLayoutLoad();
	rows = rows < 1 ? 1 : ( rows > HUD_SUPERWEAPON_ROWS_MAX ? HUD_SUPERWEAPON_ROWS_MAX : rows );
	// the rows it has already: a short last row is kept as it is
	if( rows == HudSuperweapons_rows() )
		return;
	Int cells = theHudSuperweaponColumns * rows;
	hudCleanSuperweaponGrid( &cells, &theHudSuperweaponColumns );
	theHudSuperweaponCells = cells;
}

Int HudSuperweapons_padding( void )
{
	hudLayoutLoad();
	return theHudSuperweaponPadding;
}

void HudSuperweapons_setPadding( Int percent )
{
	hudLayoutLoad();
	theHudSuperweaponPadding = hudCleanSuperweaponPadding( percent );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05 G13) the Production Queue's tray (ControlBar.h) */
//-------------------------------------------------------------------------------------------------
Int HudProduction_columns( void )
{
	hudLayoutLoad();
	return theHudProductionColumns;
}

void HudProduction_setColumns( Int columns )
{
	hudLayoutLoad();
	theHudProductionColumns = hudCleanRange( columns, 1, HUD_PRODUCTION_COLUMNS_MAX );
}

Int HudProduction_rows( void )
{
	hudLayoutLoad();
	return theHudProductionRows;
}

void HudProduction_setRows( Int rows )
{
	hudLayoutLoad();
	theHudProductionRows = hudCleanRange( rows, 1, HUD_PRODUCTION_ROWS_MAX );
}

Int HudProduction_padding( void )
{
	hudLayoutLoad();
	return theHudProductionPadding;
}

void HudProduction_setPadding( Int percent )
{
	hudLayoutLoad();
	theHudProductionPadding = hudCleanRange( percent, 0, HUD_PRODUCTION_PADDING_MAX );
}

Int HudProduction_numberSize( void )
{
	hudLayoutLoad();
	return theHudProductionNumber;
}

void HudProduction_setNumberSize( Int percent )
{
	hudLayoutLoad();
	theHudProductionNumber = hudCleanRange( percent, HUD_PRODUCTION_NUMBER_MIN, HUD_PRODUCTION_NUMBER_MAX );
}

Int HudProduction_cardSize( void )
{
	hudLayoutLoad();
	return theHudProductionCardSize;
}

void HudProduction_setCardSize( Int percent )
{
	hudLayoutLoad();
	theHudProductionCardSize = hudCleanRange( percent, -HUD_PRODUCTION_CARD_SIZE_MAX, HUD_PRODUCTION_CARD_SIZE_MAX );
}

Real HudProduction_cardScale( void )
{
	return 1.0f + 0.3f * HudProduction_cardSize() / (Real)HUD_PRODUCTION_CARD_SIZE_MAX;
}

Int HudSuperweapons_countdown( void )
{
	hudLayoutLoad();
	return theHudSuperweaponCountdown;
}

void HudSuperweapons_setCountdown( Int from )
{
	hudLayoutLoad();
	theHudSuperweaponCountdown = hudCleanCountdown( from );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05) the countdown can speak for the enemies' superweapons alone, (G11)
	* what it counts for is a menu, and (2026-12-11 G17) the Timers menu's tick
	* boxes: by general and side, what the tray shows and what the voice counts (ControlBar.h).  Saved with the layout, a row
	* a key (SuperweaponTimer<key>). */
//-------------------------------------------------------------------------------------------------
Int HudSuperweapons_rowGroup( Int row )
{
	return row >= 0 && row < HUD_SW_ROWS ? theHudSwRows[ row ].group : HUD_SW_GROUP_OTHER;
}

const WideChar *HudSuperweapons_rowName( Int row )
{
	return row >= 0 && row < HUD_SW_ROWS ? theHudSwRows[ row ].name : u"";
}

const WideChar *HudSuperweapons_groupName( Int group )
{
	return group >= 0 && group < HUD_SW_GROUPS ? theHudSwGroupNames[ group ] : u"";
}

Bool HudSuperweapons_tick( Int row, Int side, Bool voice )
{
	hudLayoutLoad();
	if( row < 0 || row >= HUD_SW_ROWS || side < 0 || side >= HUD_SW_SIDES )
		return FALSE;
	return ( theHudSwTicks[ row ] >> ( side + ( voice ? 3 : 0 ) ) ) & 1;
}

void HudSuperweapons_setTick( Int row, Int side, Bool voice, Bool on )
{
	hudLayoutLoad();
	if( row < 0 || row >= HUD_SW_ROWS || side < 0 || side >= HUD_SW_SIDES )
		return;
	const UnsignedByte bit = (UnsignedByte)( 1 << ( side + ( voice ? 3 : 0 ) ) );
	theHudSwTicks[ row ] = (UnsignedByte)( on ? ( theHudSwTicks[ row ] | bit ) : ( theHudSwTicks[ row ] & ~bit ) );
}

Bool HudSuperweapons_allTicked( void )
{
	hudLayoutLoad();
	for( Int row = 0; row < HUD_SW_ROWS; row++ )
		if( theHudSwTicks[ row ] != HUD_SW_TICKS_ALL )
			return FALSE;
	return TRUE;
}

Int HudSuperweapons_rowOf( const AsciiString& playerTemplate, Int kind )
{
	for( Int row = 0; row < HUD_SW_ROWS; row++ )
	{
		const HudSwRow &r = theHudSwRows[ row ];
		if( r.playerTemplate != NULL && r.kind == kind && playerTemplate.compareNoCase( r.playerTemplate ) == 0 )
			return row;
	}
	return HUD_SW_ROW_OTHER;
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05 G11) the countdown's voice (one needs the numbers 5 to 1 recorded),
	* saved with the layout by its key (SuperweaponCountdownVoice).  Kolt's numbers
	* are the Coordinated Strike's own (Data\audioforcoordinatedstrike\Kolt\CoordinatedstrikeCount5..1.wav). */
//-------------------------------------------------------------------------------------------------
Int HudSuperweapons_voice( void )
{
	hudLayoutLoad();
	return theHudSuperweaponVoice;
}

void HudSuperweapons_setVoice( Int voice )
{
	hudLayoutLoad();
	if( voice >= 0 && voice < CountdownVoices_count() )
		theHudSuperweaponVoice = voice;
}

const WideChar *HudSuperweapons_voiceName( Int voice )
{
	return CountdownVoices_name( voice );
}

Bool HudTalkingHead_on( void )
{
	hudLayoutLoad();
	return theHudTalkingHeadOn;
}

void HudTalkingHead_setOn( Bool on )
{
	hudLayoutLoad();
	theHudTalkingHeadOn = on;
	DEBUG_LOG(( "TALKING HEAD WINDOW: %s\n", on ? "on" : "off" ));
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05 G12) the Match Timer's and the Date & Time's "Show while playing" (ControlBar.h) */
//-------------------------------------------------------------------------------------------------
Bool HudLayout_hasShowWhilePlaying( Int element )
{
	return element == HUD_ELEMENT_MATCH_TIMER || element == HUD_ELEMENT_DATE_TIME;
}

Bool HudLayout_showWhilePlaying( Int element )
{
	hudLayoutLoad();
	if( element == HUD_ELEMENT_MATCH_TIMER )
		return theHudMatchTimerShown;
	if( element == HUD_ELEMENT_DATE_TIME )
		return theHudDateTimeShown;
	return TRUE;
}

void HudLayout_setShowWhilePlaying( Int element, Bool on )
{
	hudLayoutLoad();
	if( element == HUD_ELEMENT_MATCH_TIMER )
		theHudMatchTimerShown = on ? TRUE : FALSE;
	else if( element == HUD_ELEMENT_DATE_TIME )
		theHudDateTimeShown = on ? TRUE : FALSE;
	DEBUG_LOG(( "HUD PIECE %d: %s while playing\n", element, on ? "shown" : "hidden" ));
}

//-------------------------------------------------------------------------------------------------
// (hud3, 2026-12-03) Shown only when something happens: the window is parked out of sight at the
// screen's left edge, only its button showing there, and slides in to its place while a talking head or a scenario
// film plays (the films a map plays "in the radar", Mirror Madness's picture in picture), and back out when it ends.
// Its button pulls it out by hand, and puts it away again; put away while something plays, it stays away until that
// ends.  The pop-ups can be turned off (Edit Mode's Talking Head window, Options > Interface): then nothing is shown,
// and the voice is still heard.  Only the player's screen: nothing the game computes reads it.
// (2026-12-05) How far it is parked is its own slide (HUD_DROP_TALKING_HEAD_WINDOW): at 100% out of sight as above,
// below that the rest of it stays on the screen where it stopped (hudTalkingHeadSlideX), still parked in every other way.
//-------------------------------------------------------------------------------------------------
static Real theHudTalkingHeadOut = 0.0f;					///< 0 parked at the left edge, 1 at its place
static Bool theHudTalkingHeadByHand = FALSE;			///< pulled out on its button
static Bool theHudTalkingHeadSentAway = FALSE;		///< put away on its button while something played
static UnsignedInt theHudTalkingHeadLastMs = 0;
static const UnsignedInt HUD_TALKING_HEAD_SLIDE_MS = 300;		///< in or out, in real time (a paused game slides too)
Bool ( *TheHudFilmPictureLive )( void ) = NULL;		///< the device's: Mirror Madness's picture in picture is filming

static Bool hudTalkingHeadSomethingPlays( void )
{
	if( TheInGameUI != NULL && TheInGameUI->videoBuffer() != NULL )
		return TRUE;
	return TheHudFilmPictureLive != NULL && TheHudFilmPictureLive();
}

static Int theHudTalkingHeadPopups = -1;		///< read once from HudLayout.ini, -1 not yet
Bool HudTalkingHead_popups( void )
{
	if( theHudTalkingHeadPopups < 0 )
		theHudTalkingHeadPopups = HudLayout_readPreference( "TalkingHeadPopups", TRUE ) ? 1 : 0;
	return theHudTalkingHeadPopups != 0;
}

void HudTalkingHead_setPopups( Bool on )
{
	theHudTalkingHeadPopups = on ? 1 : 0;
	HudLayout_writePreference( "TalkingHeadPopups", on );
	DEBUG_LOG(( "TALKING HEAD WINDOW: pop-ups %s\n", on ? "on" : "off (the voice is still heard)" ));
}

/// where the window is wanted now: at its place, or parked
static Bool hudTalkingHeadWanted( void )
{
	if( HudEditMode_isOn() )
		return TRUE;
	return theHudTalkingHeadByHand || ( hudTalkingHeadSomethingPlays() && HudTalkingHead_popups() && !theHudTalkingHeadSentAway );
}

/// once a client frame: the slide moved on toward where it is wanted
static void hudTalkingHeadUpdate( void )
{
	const UnsignedInt now = (UnsignedInt)::GetTickCount();
	const UnsignedInt passed = theHudTalkingHeadLastMs == 0 ? 0 : now - theHudTalkingHeadLastMs;
	theHudTalkingHeadLastMs = now;
	if( !hudTalkingHeadSomethingPlays() )
		theHudTalkingHeadSentAway = FALSE;
	const Real want = hudTalkingHeadWanted() ? 1.0f : 0.0f;
	if( HudEditMode_isOn() )
	{
		theHudTalkingHeadOut = 1.0f;		// Edit Mode shows it where it is, to be moved and sized
		return;
	}
	const Real step = passed > 0 ? MIN( 1.0f, (Real)passed / (Real)HUD_TALKING_HEAD_SLIDE_MS ) : 0.0f;
	if( theHudTalkingHeadOut < want )
		theHudTalkingHeadOut = MIN( want, theHudTalkingHeadOut + step );
	else if( theHudTalkingHeadOut > want )
		theHudTalkingHeadOut = MAX( want, theHudTalkingHeadOut - step );
}

Bool HudTalkingHead_isDown( void )
{
	return theHudTalkingHeadOut <= 0.0f;
}

void HudTalkingHead_toggleDown( void )
{
	if( hudTalkingHeadWanted() )
	{
		// put away: by hand it is let go; while something plays it stays away until that ends
		theHudTalkingHeadByHand = FALSE;
		if( hudTalkingHeadSomethingPlays() )
			theHudTalkingHeadSentAway = TRUE;
	}
	else
		theHudTalkingHeadByHand = TRUE;
	DEBUG_LOG(( "TALKING HEAD WINDOW: %s on its button\n", hudTalkingHeadWanted() ? "pulled out" : "put away" ));
}

/// the test build's pictures: out at its place at once, or parked
void HudTalkingHead_testSet( Bool out )
{
	theHudTalkingHeadByHand = out;
	theHudTalkingHeadSentAway = !out;
	theHudTalkingHeadOut = out ? 1.0f : 0.0f;
	theHudTalkingHeadLastMs = 0;
}

Bool HudTalkingHead_showsFilms( void )
{
	return HudTalkingHead_on() && theHudTalkingHeadOut > 0.0f && TheControlBar != NULL
		&& TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_HIDDEN;
}

/// where the Talking Head window stands at its place, parked or not (the bar's slides never take it: it is no piece of the bar)
static Bool hudTalkingHeadPlace( IRegion2D *outer, IRegion2D *inner )
{
	if( !HudTalkingHead_on() || TheDisplay == NULL || TheControlBar == NULL || TheControlBar->getControlBarStage() == CONTROL_BAR_STAGE_HIDDEN )
		return FALSE;
	const Real W = (Real)TheDisplay->getWidth(), H = (Real)TheDisplay->getHeight();
	if( W <= 0.0f || H <= 0.0f )
		return FALSE;
	const HudDropAnchor minimap = hudDropAnchor( 0 );
	Real sx, sy, originX;
	ControlBarHudPieceTransform( ControlBar::CB_PANEL_LEFT, W, H, &sx, &sy, &originX );
	// the minimap's frame where it always is, and this window a little bigger, standing on it
	const Real frameW = minimap.x * sx;
	const Real frameH = ( CONTROL_BAR_DESIGN_H - minimap.top ) * sy;
	const Real width = frameW * HUD_TALKING_HEAD_SCALE;
	const Real height = frameH * HUD_TALKING_HEAD_SCALE;
	const Real gap = (Real)REAL_TO_INT_FLOOR( 0.004f * H + 0.5f );
	const Real left = originX;
	const Real bottom = H - frameH - gap;
	// Edit Mode carries it about its bottom left corner
	const HudCarry carry = HudLayout_carry( HUD_ELEMENT_TALKING_HEAD, left, bottom );
	IRegion2D r;
	r.lo.x = carry.toX( left );
	r.lo.y = carry.toY( bottom - height );
	r.hi.x = carry.toX( left + width );
	r.hi.y = carry.toY( bottom );
	if( r.hi.x - r.lo.x < 8 || r.hi.y - r.lo.y < 8 )
		return FALSE;
	if( outer )
		*outer = r;
	if( inner )
	{
		// in from the frame as far as the radar stands in from the minimap's frame; its foot as its head
		Real inLeft = 0.07f, inRight = 0.07f, inTop = 0.08f;
		GameWindow *radar = TheWindowManager ? TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:LeftHUD" ) ) : NULL;
		IRegion2D frame, design;
		design.lo.x = 0;
		design.lo.y = REAL_TO_INT_FLOOR( minimap.top );
		design.hi.x = REAL_TO_INT_CEIL( minimap.x );
		design.hi.y = REAL_TO_INT( CONTROL_BAR_DESIGN_H );
		if( radar != NULL && ControlBarPanelDesignToScreen( ControlBar::CB_PANEL_LEFT, &design, (Int)W, (Int)H, &frame ) )
		{
			ICoord2D at, size;
			radar->winGetScreenPosition( &at.x, &at.y );
			radar->winGetSize( &size.x, &size.y );
			at.y -= TheControlBar->getBarSlideY();
			const Real fw = (Real)( frame.hi.x - frame.lo.x ), fh = (Real)( frame.hi.y - frame.lo.y );
			if( fw > 8.0f && fh > 8.0f && size.x > 4 && size.y > 4 )
			{
				inLeft = hudClampReal( (Real)( at.x - frame.lo.x ) / fw, 0.0f, 0.25f );
				inRight = hudClampReal( (Real)( frame.hi.x - ( at.x + size.x ) ) / fw, 0.0f, 0.25f );
				inTop = hudClampReal( (Real)( at.y - frame.lo.y ) / fh, 0.0f, 0.25f );
			}
		}
		const Real rw = (Real)( r.hi.x - r.lo.x ), rh = (Real)( r.hi.y - r.lo.y );
		inner->lo.x = r.lo.x + REAL_TO_INT_FLOOR( rw * inLeft + 0.5f );
		inner->hi.x = r.hi.x - REAL_TO_INT_FLOOR( rw * inRight + 0.5f );
		inner->lo.y = r.lo.y + REAL_TO_INT_FLOOR( rh * inTop + 0.5f );
		inner->hi.y = r.hi.y - REAL_TO_INT_FLOOR( rh * inTop + 0.5f );
	}
	return TRUE;
}

/// (2026-12-05) parked all the way off the screen: its own slide at 100%, and none being dragged
static Bool hudTalkingHeadAllAway( void )
{
	return theHudTalkingHeadOut <= 0.0f && theHudTalkingHeadPreview < 0 && HudDrop_percent( HUD_DROP_TALKING_HEAD_WINDOW ) >= HUD_DROP_MAX_PERCENT;
}

/// how far left of its place the window is drawn now: all of it off the screen when parked.
/// (2026-12-05) how far in it slides on its small button is the player's to say too - parked,
/// it is as far left as its own slide says, 100% that whole way (its right edge on the screen's left edge, as it always went), and
/// while that slide is dragged it is shown as far as it is dragged
static Int hudTalkingHeadSlideX( const IRegion2D &place )
{
	if( theHudTalkingHeadPreview >= 0 )
		return -REAL_TO_INT_FLOOR( (Real)place.hi.x * (Real)theHudTalkingHeadPreview / 100.0f + 0.5f );
	if( theHudTalkingHeadOut >= 1.0f )
		return 0;
	// eased, quick to start and soft to land
	const Real t = theHudTalkingHeadOut;
	const Real eased = 1.0f - ( 1.0f - t ) * ( 1.0f - t );
	const Real away = (Real)place.hi.x * (Real)HudDrop_percent( HUD_DROP_TALKING_HEAD_WINDOW ) / 100.0f;
	return -REAL_TO_INT_FLOOR( away * ( 1.0f - eased ) + 0.5f );
}

Bool HudTalkingHead_rect( IRegion2D *outer, IRegion2D *inner )
{
	// parked, it is not drawn at all: only its button shows, at the screen's left edge.  (2026-12-05) parked part of the
	// way, the rest of it is drawn where it stopped (frame and screen alike; it shows no film while parked, as before)
	if( hudTalkingHeadAllAway() )
		return FALSE;
	IRegion2D place, screen;
	if( !hudTalkingHeadPlace( &place, &screen ) )
		return FALSE;
	const Int dx = hudTalkingHeadSlideX( place );
	place.lo.x += dx;
	place.hi.x += dx;
	screen.lo.x += dx;
	screen.hi.x += dx;
	if( outer )
		*outer = place;
	if( inner )
		*inner = screen;
	return TRUE;
}

/// the three pieces' buttons, and the Talking Head window's (HUD_DROP_TALKING_HEAD)
enum { HUD_DROP_TALKING_HEAD = 3, HUD_DROP_BUTTONS = 4 };
static GameWindow *theHudDropButton[ HUD_DROP_BUTTONS ] = { NULL, NULL, NULL, NULL };
static Int theHudDropHover = -1;
/// (hud3) where each button stands this frame (its housing, all of it the click area), for Edit Mode and the windows
static Bool theHudDropPlaced[ HUD_DROP_BUTTONS ] = { FALSE, FALSE, FALSE, FALSE };
static IRegion2D theHudDropAt[ HUD_DROP_BUTTONS ];
/// (hud3) the test build's pictures: a button blinking as if its alarm went off (-1 none)
static Int theHudSlideTestBlink = -1;
extern void HudSlideWindow_open( Int which );		///< QuitMenu.cpp: the button's own little window (right-click)

static Int hudDropButtonPiece( const GameWindow *window )
{
	for( Int p = 0; p < HUD_DROP_BUTTONS; p++ )
		if( window != NULL && theHudDropButton[ p ] == window )
			return p;
	return -1;
}

static WindowMsgHandledType hudDropButtonSystem( GameWindow *window, UnsignedInt msg, WindowMsgData, WindowMsgData )
{
	if( msg == GWM_DESTROY )
	{
		const Int piece = hudDropButtonPiece( window );
		if( piece >= 0 )
		{
			theHudDropButton[ piece ] = NULL;
			theHudDropPlaced[ piece ] = FALSE;
		}
		if( theHudDropHover == piece )
			theHudDropHover = -1;
	}
	return MSG_HANDLED;
}

static void hudDropClickSound( Int piece )
{
	// (2026-12-04) Frosted Glass: the small round slide buttons sound as the piece they slide (Button Sounds)
	if( GlassSound_isOn() )
	{
		static const Int slots[ HUD_DROP_BUTTONS ] = { GLASS_SLOT_MINIMAP, GLASS_SLOT_COMMAND_BAR, GLASS_SLOT_SELECTION_BAR, GLASS_SLOT_TALKING_HEAD };
		GlassSound_playSlot( slots[ ( piece >= 0 && piece < HUD_DROP_BUTTONS ) ? piece : 1 ] );
		return;
	}
	if( TheAudio )
	{
		AudioEventRTS click( "GUIClick" );
		TheAudio->addAudioEvent( &click );
	}
}

static WindowMsgHandledType hudDropButtonInput( GameWindow *window, UnsignedInt msg, WindowMsgData, WindowMsgData )
{
	const Int piece = hudDropButtonPiece( window );
	if( piece < 0 )
		return MSG_IGNORED;
	switch( msg )
	{
		case GWM_MOUSE_ENTERING:
			theHudDropHover = piece;
			return MSG_HANDLED;
		case GWM_MOUSE_LEAVING:
			if( theHudDropHover == piece )
				theHudDropHover = -1;
			return MSG_HANDLED;
		case GWM_LEFT_DOWN:
		{
			if( piece == HUD_DROP_TALKING_HEAD )
				HudTalkingHead_toggleDown();
			else
				HudDrop_toggle( piece );
			hudDropClickSound( piece );
			return MSG_HANDLED;
		}
		case GWM_RIGHT_DOWN:
			// (hud3, picture 5) the button's own little window: how far this bar goes, only this one
			HudSlideWindow_open( piece );
			hudDropClickSound( piece );
			return MSG_HANDLED;
		case GWM_LEFT_UP:
		case GWM_LEFT_DOUBLE_CLICK:
		case GWM_LEFT_DRAG:
		case GWM_RIGHT_UP:
		case GWM_RIGHT_DOUBLE_CLICK:
		case GWM_MIDDLE_DOWN:
		case GWM_MIDDLE_UP:
			// the button's own: a click on it is never an order to whatever is selected under it
			return MSG_HANDLED;
		default:
			return MSG_IGNORED;
	}
}

/// a triangle filled row by row, its slanted sides softened by a part-lit pixel at each end
static void hudDropTriangle( Real cx, Real topY, Real width, Real height, Bool pointDown, Color fill )
{
	if( TheDisplay == NULL || height < 1.0f )
		return;
	Real r, g, b, a;
	GameGetColorComponentsReal( fill, &r, &g, &b, &a );
	const Int rows = REAL_TO_INT_CEIL( height );
	for( Int i = 0; i < rows; i++ )
	{
		// the row's middle, down from the wide edge (pointing down) or up from it
		const Real t = ( (Real)i + 0.5f ) / height;
		const Real half = 0.5f * width * ( pointDown ? ( 1.0f - t ) : t );
		if( half <= 0.0f )
			continue;
		const Int y = REAL_TO_INT_FLOOR( topY ) + i;
		const Real left = cx - half, right = cx + half;
		const Int coreLeft = REAL_TO_INT_CEIL( left ), coreRight = REAL_TO_INT_FLOOR( right );
		if( coreRight > coreLeft )
			TheDisplay->drawFillRect( coreLeft, y, coreRight - coreLeft, 1, fill );
		const Real leftCover = (Real)coreLeft - left, rightCover = right - (Real)coreRight;
		if( leftCover > 0.05f )
			TheDisplay->drawFillRect( coreLeft - 1, y, 1, 1, GameMakeColor( REAL_TO_INT( r * 255.0f ), REAL_TO_INT( g * 255.0f ),
																REAL_TO_INT( b * 255.0f ), REAL_TO_INT( a * 255.0f * leftCover ) ) );
		if( rightCover > 0.05f )
			TheDisplay->drawFillRect( coreRight, y, 1, 1, GameMakeColor( REAL_TO_INT( r * 255.0f ), REAL_TO_INT( g * 255.0f ),
																REAL_TO_INT( b * 255.0f ), REAL_TO_INT( a * 255.0f * rightCover ) ) );
	}
}

/// (hud3) the same on its side, column by column: pointing right (the base on the left) or left
static void hudDropTriangleSideways( Real leftX, Real cy, Real depth, Real base, Bool pointRight, Color fill )
{
	if( TheDisplay == NULL || depth < 1.0f )
		return;
	Real r, g, b, a;
	GameGetColorComponentsReal( fill, &r, &g, &b, &a );
	const Int cols = REAL_TO_INT_CEIL( depth );
	for( Int i = 0; i < cols; i++ )
	{
		const Real t = ( (Real)i + 0.5f ) / depth;
		const Real half = 0.5f * base * ( pointRight ? ( 1.0f - t ) : t );
		if( half <= 0.0f )
			continue;
		const Int x = REAL_TO_INT_FLOOR( leftX ) + i;
		const Real top = cy - half, bottom = cy + half;
		const Int coreTop = REAL_TO_INT_CEIL( top ), coreBottom = REAL_TO_INT_FLOOR( bottom );
		if( coreBottom > coreTop )
			TheDisplay->drawFillRect( x, coreTop, 1, coreBottom - coreTop, fill );
		const Real topCover = (Real)coreTop - top, bottomCover = bottom - (Real)coreBottom;
		if( topCover > 0.05f )
			TheDisplay->drawFillRect( x, coreTop - 1, 1, 1, GameMakeColor( REAL_TO_INT( r * 255.0f ), REAL_TO_INT( g * 255.0f ),
																REAL_TO_INT( b * 255.0f ), REAL_TO_INT( a * 255.0f * topCover ) ) );
		if( bottomCover > 0.05f )
			TheDisplay->drawFillRect( x, coreBottom, 1, 1, GameMakeColor( REAL_TO_INT( r * 255.0f ), REAL_TO_INT( g * 255.0f ),
																REAL_TO_INT( b * 255.0f ), REAL_TO_INT( a * 255.0f * bottomCover ) ) );
	}
}

enum { HUD_ARROW_DOWN = 0, HUD_ARROW_UP, HUD_ARROW_LEFT, HUD_ARROW_RIGHT };
/// an arrow w wide and h deep, its middle at cx, cy
static void hudSlideArrow( Real cx, Real cy, Real w, Real h, Int dir, Color fill )
{
	if( dir == HUD_ARROW_DOWN || dir == HUD_ARROW_UP )
		hudDropTriangle( cx, cy - h * 0.5f, w, h, dir == HUD_ARROW_DOWN, fill );
	else
		hudDropTriangleSideways( cx - h * 0.5f, cy, h, w, dir == HUD_ARROW_RIGHT, fill );
}

//-------------------------------------------------------------------------------------------------
// (hud3, 2026-12-03, pictures 1-3) The small square buttons of ControlBar Pro and the Competitive Edition: a
// small copy of the big down button (the Competitive Edition, which has none, of its three-star tab) in that button's
// colour - America green, China grey, GLA tan - in a little dark housing like the big button's.  The face is made from
// the bar's own three-star tab: its two ends (rim, bevel, rounded corners) and between them each row's own colour
// without the stars; the arrow is drawn over it, dark green like the big button's (the Competitive Edition's in its
// stars' colour).  (classic1, 2026-12-03) Classic's are small copies of its
// own min/max button - the down button on top of its selection bar - with the
// triangle that button wears as their arrow, in the triangle's own colours.  Only Reforged's own painting keeps the
// triangles.
//-------------------------------------------------------------------------------------------------
enum { HUD_SLIDE_TRIANGLE = 0, HUD_SLIDE_PRO = 1, HUD_SLIDE_CE = 2, HUD_SLIDE_CLASSIC = 3, HUD_SLIDE_GLASS = 4 };

static Int hudSlideStyleOf( Int which )
{
	AsciiString style;
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	const Int piece = which >= 3 ? 0 : which;		// the Talking Head window wears the minimap's painting
	if( manager == NULL || !manager->pieceStyleAndSide( HUD_ELEMENT_MINIMAP + piece, &style, NULL ) )
		return HUD_SLIDE_TRIANGLE;
	// (2026-12-04) Frosted Glass: a round glass button in the glass, with the triangle
	if( manager->pieceGlassLook( HUD_ELEMENT_MINIMAP + piece ) >= 0 )
		return HUD_SLIDE_GLASS;
	if( style.compareNoCase( "ControlBarPro" ) == 0 )
		return HUD_SLIDE_PRO;
	if( style.compareNoCase( "CompetitiveEdition" ) == 0 )
		return HUD_SLIDE_CE;
	if( style.compareNoCase( "Classic" ) == 0 )
		return HUD_SLIDE_CLASSIC;
	return HUD_SLIDE_TRIANGLE;
}

/// 0 America (and the observer, who wears America's), 1 China, 2 GLA
static Int hudSlideSideOf( Int which )
{
	AsciiString side;
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	const Int piece = which >= 3 ? 0 : which;
	if( manager != NULL )
		manager->pieceStyleAndSide( HUD_ELEMENT_MINIMAP + piece, NULL, &side );
	if( side.startsWithNoCase( "China" ) || side.compareNoCase( "Boss" ) == 0 )
		return 1;
	if( side.startsWithNoCase( "GLA" ) )
		return 2;
	return 0;
}

/// where a piece's housing stands on its frame, in design units (800x600), measured off the 5120x1440 pictures:
/// x is the housing's left edge (side +1) or its right edge (side -1), bottom where it rises from the frame
struct HudSlideAnchor
{
	Real x;
	Real bottom;
	Int side;
};
static const HudSlideAnchor theHudSlideAnchors[ 2 ][ 3 ] =
{
	// ControlBar Pro: the minimap's on the top edge left of the attack lamp (x 358-392), the command bar's at the frame's
	// top right corner (right x 3140, top 1192), the selection bar's at its top left corner (left x 4727, top 1160).
	// (hud3e) The design's pictures were of a layout with the command bar moved 17 px right (the selection bar 1 px
	// left): hud3's design numbers kept that move, and the game added it again - the command bar's button stood 17 px
	// past the frame's corner.  The numbers here are the bar's own
	{ { 111.875f, 410.833f, 1 }, { 575.938f, 496.667f, -1 }, { 677.188f, 483.333f, 1 } },
	// the Competitive Edition: the minimap's left of the lamp's plate (x 266-300, top 990), the command bar's at right
	// x 3136, top 1196, the selection bar's at left x 4730, top 1164
	{ {  83.125f, 412.500f, 1 }, { 574.688f, 498.333f, -1 }, { 678.438f, 485.000f, 1 } },
};
/// (hud3e) the stretch of the frame's top edge each button may stand on, in the panel's design units (measured off the
/// 5120x1440 pictures, 3.2 px a unit): the minimap's from the frame's left end to the attack lamp, the command bar's from
/// the money tab's foot to the frame's right corner, the selection bar's from its left corner to the big button's tabs
struct HudSlideEdge
{
	Real lo;
	Real hi;
};
static const HudSlideEdge theHudSlideEdges[ 2 ][ 3 ] =
{
	{ { 0.5f, 124.7f }, { 470.0f, 575.9f }, { 677.1f, 757.8f } },		// ControlBar Pro
	{ { 0.5f, 97.2f }, { 461.2f, 574.6f }, { 678.4f, 759.4f } },		// the Competitive Edition
};
/// (classic1, 2026-12-03) Classic's plates are each side's own shape (EA's America, China and GLA bars), so its
/// places and stretches are per side: [America, China, GLA][minimap, command bar, selection bar], design units off the
/// plates' own outlines (Frames\Classic\Style.ini at 1920x1080: x / 2.4, y / 1.8).  Each button stands with its right edge
/// (side -1) at the right end of its stretch, its bottom on the edge:
/// - the minimap's on the top rail, left of the attack lamp: America's rail (753) up to where it rises into the lamp's
///   housing (251), China's (755) up to its lamp (175), GLA's top edge (751) up to where it steps down (216) to the rail
///   its lamp knob stands on;
/// - the command bar's on the frame's top right corner: America's (867) from the power bar rail's end (1290) to the corner
///   (1391), China's (869) between its claw (1371) and the corner, GLA's (867) from its rail's end (1306);
/// - the selection bar's right beside its big button's tab: America's on the shoulder's ledge (811) between its chamfer
///   and the tab, China's and GLA's on the frame's top (845), under China's horn and beside GLA's tab bezel.
/// Some of these stretches are hardly longer than the button: there it has (almost) no room to slide
static const HudSlideAnchor theHudSlideClassicAnchors[ 3 ][ 3 ] =
{
	{ { 103.333f, 418.333f, -1 }, { 579.583f, 481.667f, -1 }, { 687.083f, 450.556f, -1 } },		// America
	{ {  71.250f, 419.444f, -1 }, { 582.083f, 482.778f, -1 }, { 681.250f, 469.444f, -1 } },		// China
	{ {  88.750f, 417.222f, -1 }, { 581.667f, 481.667f, -1 }, { 675.417f, 469.444f, -1 } },		// GLA
};
static const HudSlideEdge theHudSlideClassicEdges[ 3 ][ 3 ] =
{
	{ { 0.5f, 103.333f }, { 537.917f, 579.583f }, { 676.250f, 687.083f } },		// America
	{ { 0.833f, 71.250f }, { 571.667f, 582.083f }, { 670.417f, 681.250f } },		// China
	{ { 0.5f, 88.750f }, { 544.583f, 581.667f }, { 665.000f, 675.417f } },		// GLA
};

/// a square style's place for a piece's button, and the stretch of edge it may slide along
static const HudSlideAnchor &hudSlideAnchorOf( Int style, Int p )
{
	if( style == HUD_SLIDE_CLASSIC )
		return theHudSlideClassicAnchors[ hudSlideSideOf( p ) ][ p ];
	return theHudSlideAnchors[ style - 1 ][ p ];
}

static const HudSlideEdge &hudSlideEdgeOf( Int style, Int p )
{
	if( style == HUD_SLIDE_CLASSIC )
		return theHudSlideClassicEdges[ hudSlideSideOf( p ) ][ p ];
	return theHudSlideEdges[ style - 1 ][ p ];
}
/// where each button's edge stood when it was last placed (screen pixels; the Talking Head window's runs down its right
/// side), for Edit Mode's drag
static Bool theHudSlideEdgeKnown[ HUD_SLIDE_BUTTONS ] = { FALSE, FALSE, FALSE, FALSE };
static Bool theHudSlideEdgeDown[ HUD_SLIDE_BUTTONS ] = { FALSE, FALSE, FALSE, FALSE };
static Int theHudSlideEdgeLo[ HUD_SLIDE_BUTTONS ], theHudSlideEdgeHi[ HUD_SLIDE_BUTTONS ], theHudSlideEdgeSize[ HUD_SLIDE_BUTTONS ];

/// a place along an edge lo..hi for a button hs long: its own place (start) when it has not been moved, never past an end
static Int hudSlideAlongPlace( Int which, Int lo, Int hi, Int hs, Int start, Bool down )
{
	theHudSlideEdgeKnown[ which ] = hi - lo >= hs;
	theHudSlideEdgeDown[ which ] = down;
	theHudSlideEdgeLo[ which ] = lo;
	theHudSlideEdgeHi[ which ] = hi;
	theHudSlideEdgeSize[ which ] = hs;
	if( hi - lo < hs )
		return start;
	if( theHudSlideAlong[ which ] >= 0 )
		start = lo + ( ( hi - lo - hs ) * theHudSlideAlong[ which ] + 500 ) / 1000;
	return MAX( lo, MIN( hi - hs, start ) );
}
/// the sizes at 1440 lines, the design's: a 22 px button in a 34 px housing, the Talking Head window's 30 in 42
static const Real HUD_SLIDE_HOUSING = 34.0f, HUD_SLIDE_FACE = 22.0f, HUD_SLIDE_TH_HOUSING = 42.0f, HUD_SLIDE_TH_FACE = 30.0f;

/// a face made from a star tab, in one colour
struct HudSlideFace
{
	const Image *source;
	UnsignedInt tint;					///< 0: the art's own colours, else 0xFF000000 | the colour it is tinted in
	const Image *made;
	UnsignedInt arrow;				///< the stars' colour, 0xAARRGGBB
	UnsignedInt mean;					///< the face's own middle colour
	UnsignedInt bevel;				///< (classic1) the light edge under Classic's triangle, in the face's colour; 0 none
};
static std::vector< HudSlideFace > theHudSlideFaces;

static Real hudLum( UnsignedInt argb )
{
	return 0.30f * ( ( argb >> 16 ) & 255 ) + 0.59f * ( ( argb >> 8 ) & 255 ) + 0.11f * ( argb & 255 );
}

static UnsignedInt hudMedianPixel( std::vector< UnsignedInt > &pixels )
{
	if( pixels.empty() )
		return 0xFF808080u;
	UnsignedInt out = 0;
	std::vector< Int > channel( pixels.size() );
	for( Int shift = 0; shift < 32; shift += 8 )
	{
		for( size_t i = 0; i < pixels.size(); i++ )
			channel[ i ] = ( pixels[ i ] >> shift ) & 255;
		std::nth_element( channel.begin(), channel.begin() + channel.size() / 2, channel.end() );
		out |= (UnsignedInt)channel[ channel.size() / 2 ] << shift;
	}
	return out;
}

/// the square face: S x S, S the tab's own height; FALSE when the tab could not be read
static Bool hudSlideFacePixels( const HudArtPixels &art, std::vector< UnsignedInt > &out, Int *size, UnsignedInt *stars, UnsignedInt *mean )
{
	if( art.argb.empty() || art.width < 8 || art.height < 8 )
		return FALSE;
	const Int W0 = art.width, H0 = art.height;
	// the tab's opaque part: ControlBar Pro's picture runs on past its right end
	Int x0 = W0, x1 = -1, y0 = H0, y1 = -1;
	for( Int x = 0; x < W0; x++ )
	{
		Int solid = 0;
		for( Int y = 0; y < H0; y++ )
			if( ( art.argb[ (size_t)y * W0 + x ] >> 24 ) > 128 )
				++solid;
		if( solid * 2 > H0 )
		{
			x0 = MIN( x0, x );
			x1 = MAX( x1, x );
		}
	}
	for( Int y = 0; y < H0; y++ )
	{
		Int solid = 0;
		for( Int x = 0; x < W0; x++ )
			if( ( art.argb[ (size_t)y * W0 + x ] >> 24 ) > 128 )
				++solid;
		if( solid * 2 > W0 )
		{
			y0 = MIN( y0, y );
			y1 = MAX( y1, y );
		}
	}
	if( x1 - x0 < 8 || y1 - y0 < 8 )
		return FALSE;
	const Int W = x1 - x0 + 1, H = y1 - y0 + 1, S = H;
	if( W < S )
		return FALSE;
	#define HUD_TAB( x, y ) art.argb[ (size_t)( y0 + ( y ) ) * W0 + ( x0 + ( x ) ) ]
	// the stars: the dark pixels of the middle rows, well in from the ends
	std::vector< UnsignedInt > middle;
	for( Int y = H / 5; y < H * 4 / 5; y++ )
		for( Int x = 0; x < W; x++ )
			middle.push_back( HUD_TAB( x, y ) );
	std::vector< Real > lums( middle.size() );
	for( size_t i = 0; i < middle.size(); i++ )
		lums[ i ] = hudLum( middle[ i ] );
	std::nth_element( lums.begin(), lums.begin() + lums.size() / 2, lums.end() );
	const Real med = lums[ lums.size() / 2 ];
	Int starLeft = W, starRight = -1;
	std::vector< UnsignedInt > starPixels;
	for( Int x = W / 25; x < W - W / 25; x++ )
		for( Int y = H / 5; y < H * 4 / 5; y++ )
			if( hudLum( HUD_TAB( x, y ) ) < 0.5f * med )
			{
				starLeft = MIN( starLeft, x );
				starRight = MAX( starRight, x );
				starPixels.push_back( HUD_TAB( x, y ) );
			}
	if( starRight < 0 )
	{
		starLeft = W / 3;
		starRight = W * 2 / 3;
	}
	*stars = starPixels.empty() ? 0xFF141414u : ( hudMedianPixel( starPixels ) | 0xFF000000u );
	// each row's own colour from the clean columns between the ends' rims and the stars
	const Int keep = MAX( 2, REAL_TO_INT_FLOOR( S * 0.16f + 0.5f ) );
	out.assign( (size_t)S * S, 0 );
	std::vector< UnsignedInt > row;
	for( Int y = 0; y < S; y++ )
	{
		row.clear();
		for( Int x = 0; x < W; x++ )
			if( ( x < starLeft - 2 || x > starRight + 2 ) && x >= W * 6 / 100 && x <= W * 94 / 100 )
				row.push_back( HUD_TAB( x, y ) );
		if( row.empty() )
			row.push_back( HUD_TAB( W / 2, y ) );
		const UnsignedInt fill = hudMedianPixel( row );
		for( Int x = 0; x < S; x++ )
		{
			UnsignedInt c = fill;
			if( x < keep )
				c = HUD_TAB( x, y );
			else if( x >= S - keep )
				c = HUD_TAB( W - ( S - x ), y );
			out[ (size_t)y * S + x ] = c;
		}
		if( y == S / 2 )
			*mean = fill | 0xFF000000u;
	}
	#undef HUD_TAB
	*size = S;
	return TRUE;
}

/// the face tinted: each pixel the colour at its own brightness against the face's middle, so the bevel and the
/// shading stay
static void hudSlideTintPixels( std::vector< UnsignedInt > &pixels, UnsignedInt mean, Int r, Int g, Int b )
{
	const Real ref = MAX( 24.0f, hudLum( mean ) );
	for( size_t i = 0; i < pixels.size(); i++ )
	{
		const UnsignedInt p = pixels[ i ];
		const Real k = hudLum( p ) / ref;
		const Int nr = MIN( 255, REAL_TO_INT_FLOOR( r * k + 0.5f ) );
		const Int ng = MIN( 255, REAL_TO_INT_FLOOR( g * k + 0.5f ) );
		const Int nb = MIN( 255, REAL_TO_INT_FLOOR( b * k + 0.5f ) );
		pixels[ i ] = ( p & 0xFF000000u ) | ( (UnsignedInt)nr << 16 ) | ( (UnsignedInt)ng << 8 ) | (UnsignedInt)nb;
	}
}

static Int hudRgbDistance( UnsignedInt a, UnsignedInt b )
{
	return abs( (Int)( ( a >> 16 ) & 255 ) - (Int)( ( b >> 16 ) & 255 ) ) + abs( (Int)( ( a >> 8 ) & 255 ) - (Int)( ( b >> 8 ) & 255 ) )
		+ abs( (Int)( a & 255 ) - (Int)( b & 255 ) );
}

/// (classic1, 2026-12-03) Classic's face: a square S x S (S the button's own height) cut from Classic's own
/// min/max button - its two ends (rim, bevel, rounded corners, America's chamfer) side by side, the triangle between them
/// left out - and the triangle's own colours for the arrow drawn over it: its dark fill and the light bevel under it.  The
/// triangle is told by where the button's down and up pictures differ (else by its darkness); America's button has a
/// flange at its top right (it locks into the star tab beside it), so the rows beside the flange take the right end's
/// rim from a row under it.  FALSE when the button could not be read
static Bool hudSlideClassicFacePixels( const HudArtPixels &art, const HudArtPixels &upArt, std::vector< UnsignedInt > &out, Int *size,
	UnsignedInt *arrow, UnsignedInt *bevel, UnsignedInt *mean )
{
	if( art.argb.empty() || art.width < 8 || art.height < 8 )
		return FALSE;
	const Int W0 = art.width, H0 = art.height;
	#define HUD_PX( x, y ) art.argb[ (size_t)( y ) * W0 + ( x ) ]
	#define HUD_SOLID( x, y ) ( ( HUD_PX( x, y ) >> 24 ) > 128 )
	// the rows more than half solid
	Int y0 = H0, y1 = -1;
	for( Int y = 0; y < H0; y++ )
	{
		Int solid = 0;
		for( Int x = 0; x < W0; x++ )
			if( HUD_SOLID( x, y ) )
				++solid;
		if( solid * 2 > W0 )
		{
			y0 = MIN( y0, y );
			y1 = MAX( y1, y );
		}
	}
	if( y1 - y0 < 7 )
		return FALSE;
	const Int S = y1 - y0 + 1;
	// the body's two ends, read along its lower half (America's flange runs on past its right end at the top)
	std::vector< Int > lefts, rights;
	for( Int y = y0 + S / 2; y < y1 - 1; y++ )
	{
		Int l = -1, r = -1;
		for( Int x = 0; x < W0; x++ )
			if( HUD_SOLID( x, y ) )
			{
				if( l < 0 )
					l = x;
				r = x;
			}
		if( l >= 0 )
		{
			lefts.push_back( l );
			rights.push_back( r );
		}
	}
	if( lefts.empty() )
		return FALSE;
	std::nth_element( lefts.begin(), lefts.begin() + lefts.size() / 2, lefts.end() );
	std::nth_element( rights.begin(), rights.begin() + rights.size() / 2, rights.end() );
	const Int xl = lefts[ lefts.size() / 2 ], xr = rights[ rights.size() / 2 ];
	if( xr - xl + 1 < S )
		return FALSE;
	// the triangle: where the up picture differs from the down one; without one, the pixels well darker than the middle
	std::vector< UnsignedByte > mask( (size_t)W0 * H0, 0 );
	Bool any = FALSE;
	if( upArt.width == W0 && upArt.height == H0 && !upArt.argb.empty() )
	{
		for( Int y = 0; y < H0; y++ )
			for( Int x = 0; x < W0; x++ )
				if( HUD_SOLID( x, y ) && hudRgbDistance( HUD_PX( x, y ), upArt.argb[ (size_t)y * W0 + x ] ) > 45 )
				{
					mask[ (size_t)y * W0 + x ] = 1;
					any = TRUE;
				}
	}
	if( !any )
	{
		std::vector< Real > lums;
		for( Int y = y0 + S / 5; y < y0 + S * 4 / 5; y++ )
			for( Int x = xl; x <= xr; x++ )
				lums.push_back( hudLum( HUD_PX( x, y ) ) );
		std::nth_element( lums.begin(), lums.begin() + lums.size() / 2, lums.end() );
		const Real med = lums[ lums.size() / 2 ];
		const Int inset = ( xr - xl + 1 ) / 25;
		for( Int y = y0 + S / 5; y < y0 + S * 4 / 5; y++ )
			for( Int x = xl + inset; x <= xr - inset; x++ )
				if( HUD_SOLID( x, y ) && hudLum( HUD_PX( x, y ) ) < 0.5f * med )
					mask[ (size_t)y * W0 + x ] = 1;
	}
	// the triangle's columns (two marked pixels or more), one wider either side
	Int ax0 = W0, ax1 = -1;
	for( Int x = 0; x < W0; x++ )
	{
		Int n = 0;
		for( Int y = 0; y < H0; y++ )
			n += mask[ (size_t)y * W0 + x ];
		if( n >= 2 )
		{
			ax0 = MIN( ax0, x );
			ax1 = MAX( ax1, x );
		}
	}
	if( ax1 < 0 )
	{
		ax0 = xl + ( xr - xl ) / 3;
		ax1 = xl + ( xr - xl ) * 2 / 3;
	}
	ax0 -= 1;
	ax1 += 1;
	// the square: the left end's columns on its left half, the right end's on its right half; a column an end cannot
	// give without reaching the triangle takes its row's plain colour
	const Int half = S / 2;
	out.assign( (size_t)S * S, 0 );
	std::vector< UnsignedInt > plain;
	for( Int yy = 0; yy < S; yy++ )
	{
		const Int y = y0 + yy;
		plain.clear();
		for( Int x = xl; x <= xr; x++ )
			if( ( x < ax0 || x > ax1 ) && !mask[ (size_t)y * W0 + x ] )
				plain.push_back( HUD_PX( x, y ) );
		if( plain.empty() )
			plain.push_back( HUD_PX( ( xl + xr ) / 2, y ) );
		const UnsignedInt fill = hudMedianPixel( plain );
		for( Int x = 0; x < S; x++ )
		{
			const Int sx = x < half ? xl + x : xr - ( S - 1 - x );
			const Bool clear = x < half ? sx < ax0 : sx > ax1;
			out[ (size_t)yy * S + x ] = clear ? HUD_PX( sx, y ) : fill;
		}
	}
	// the flange: the rows where the art runs on past the right end take that end's rim from a row under it that has one
	// (the first below two thirds of the way down: the bottom rows are the bottom rim's own corner)
	const Int rim = MAX( 2, REAL_TO_INT_FLOOR( S * 0.12f + 0.5f ) );
	Int ref = -1;
	if( xr + 1 < W0 )
		for( Int y = y0 + S * 2 / 3; y < y1 - 2 && ref < 0; y++ )
			if( !HUD_SOLID( xr + 1, y ) && HUD_SOLID( xr, y ) )
				ref = y;
	if( ref >= 0 )
		for( Int yy = 0; yy < S; yy++ )
			if( HUD_SOLID( xr + 1, y0 + yy ) )
				for( Int k = 0; k < rim; k++ )
					out[ (size_t)yy * S + S - rim + k ] = HUD_PX( xr - rim + 1 + k, ref );
	// the surface: the body's middle rows without the triangle
	plain.clear();
	for( Int y = y0 + S / 4; y < y0 + S * 3 / 4; y++ )
		for( Int x = xl; x <= xr; x++ )
			if( !mask[ (size_t)y * W0 + x ] && HUD_SOLID( x, y ) )
				plain.push_back( HUD_PX( x, y ) );
	const UnsignedInt surface = plain.empty() ? 0xFF808080u : hudMedianPixel( plain );
	const Real surfaceLum = hudLum( surface );
	// the triangle's fill: its pixels darker than the surface and well away from its colour
	std::vector< UnsignedByte > dark( (size_t)W0 * H0, 0 );
	std::vector< UnsignedInt > fillPixels;
	for( Int y = 0; y < H0; y++ )
		for( Int x = 0; x < W0; x++ )
		{
			const UnsignedInt p = HUD_PX( x, y );
			if( mask[ (size_t)y * W0 + x ] && hudLum( p ) < surfaceLum && hudRgbDistance( p, surface ) > 90 )
			{
				dark[ (size_t)y * W0 + x ] = 1;
				fillPixels.push_back( p );
			}
		}
	*arrow = fillPixels.empty() ? 0xFF141414u : ( hudMedianPixel( fillPixels ) | 0xFF000000u );
	// its bevel: the light pixels within two of the fill, the brightest third of them averaged
	std::vector< UnsignedInt > edge;
	for( Int y = 0; y < H0; y++ )
		for( Int x = 0; x < W0; x++ )
		{
			const UnsignedInt p = HUD_PX( x, y );
			if( !mask[ (size_t)y * W0 + x ] || dark[ (size_t)y * W0 + x ] || hudLum( p ) <= surfaceLum )
				continue;
			Bool touching = FALSE;
			for( Int dy = -2; dy <= 2 && !touching; dy++ )
				for( Int dx = -2; dx <= 2 && !touching; dx++ )
				{
					const Int nx = x + dx, ny = y + dy;
					if( abs( dx ) + abs( dy ) <= 2 && nx >= 0 && ny >= 0 && nx < W0 && ny < H0 && dark[ (size_t)ny * W0 + nx ] )
						touching = TRUE;
				}
			if( touching )
				edge.push_back( p );
		}
	*bevel = 0;
	if( edge.size() >= 3 )
	{
		std::vector< std::pair< Real, UnsignedInt > > ranked;
		for( size_t i = 0; i < edge.size(); i++ )
			ranked.push_back( std::make_pair( -hudLum( edge[ i ] ), edge[ i ] ) );
		std::sort( ranked.begin(), ranked.end() );
		const size_t take = MAX( (size_t)1, ranked.size() / 3 );
		Int r = 0, g = 0, b = 0;
		for( size_t i = 0; i < take; i++ )
		{
			r += ( ranked[ i ].second >> 16 ) & 255;
			g += ( ranked[ i ].second >> 8 ) & 255;
			b += ranked[ i ].second & 255;
		}
		*bevel = 0xFF000000u | ( (UnsignedInt)( r / (Int)take ) << 16 ) | ( (UnsignedInt)( g / (Int)take ) << 8 ) | (UnsignedInt)( b / (Int)take );
	}
	// the face's middle colour, for its swatch and its tint
	plain.clear();
	for( Int x = 0; x < S; x++ )
		plain.push_back( out[ (size_t)( S / 2 ) * S + x ] );
	*mean = hudMedianPixel( plain ) | 0xFF000000u;
	#undef HUD_SOLID
	#undef HUD_PX
	*size = S;
	return TRUE;
}

static const HudSlideFace *hudSlideFace( const Image *source, UnsignedInt tint, Bool classic = FALSE, const Image *upSource = NULL )
{
	if( source == NULL || TheHudImageFromPixels == NULL )
		return NULL;
	for( size_t i = 0; i < theHudSlideFaces.size(); i++ )
		if( theHudSlideFaces[ i ].source == source && theHudSlideFaces[ i ].tint == tint )
			return theHudSlideFaces[ i ].made != NULL ? &theHudSlideFaces[ i ] : NULL;
	// a new colour: the oldest few let go of (next frame, as the alarms' are) so a slide dragged round the rainbow keeps few
	if( theHudSlideFaces.size() >= 24 )
	{
		for( size_t i = 0; i < 8; i++ )
			if( theHudSlideFaces[ i ].made != NULL )
				theHudAlarmRetired.push_back( theHudSlideFaces[ i ].made );
		theHudSlideFaces.erase( theHudSlideFaces.begin(), theHudSlideFaces.begin() + 8 );
	}
	HudSlideFace face;
	face.source = source;
	face.tint = tint;
	face.made = NULL;
	face.arrow = 0xFF142E0Cu;
	face.mean = 0xFF808080u;
	face.bevel = 0;
	std::vector< UnsignedInt > pixels;
	Int size = 0;
	// (classic1) Classic's from its min/max button (its up picture beside it, to tell the triangle by), the others' from
	// their star tab
	Bool ok;
	if( classic )
	{
		static const HudArtPixels noArt = HudArtPixels();
		const HudArtPixels &down = hudArtPixels( source );
		const HudArtPixels &up = upSource != NULL ? hudArtPixels( upSource ) : noArt;
		ok = hudSlideClassicFacePixels( down, up, pixels, &size, &face.arrow, &face.bevel, &face.mean );
	}
	else
		ok = hudSlideFacePixels( hudArtPixels( source ), pixels, &size, &face.arrow, &face.mean );
	if( ok )
	{
		if( tint != 0 )
		{
			hudSlideTintPixels( pixels, face.mean, ( tint >> 16 ) & 255, ( tint >> 8 ) & 255, tint & 255 );
			// the triangle's light bevel takes the tint too (its dark fill keeps its own colour, as the others' arrows do)
			if( face.bevel != 0 )
			{
				std::vector< UnsignedInt > one( 1, face.bevel );
				hudSlideTintPixels( one, face.mean, ( tint >> 16 ) & 255, ( tint >> 8 ) & 255, tint & 255 );
				face.bevel = one[ 0 ] | 0xFF000000u;
			}
		}
		face.made = TheHudImageFromPixels( &pixels[ 0 ], size, size );
	}
	DEBUG_LOG(( "SLIDE BUTTON: a face made from '%s' (%s, tint %08X): %s, arrow %08X bevel %08X\n", source->getName().str(),
							source->getFilename().str(), tint, face.made ? "made" : "not made", face.arrow, face.bevel ));
	theHudSlideFaces.push_back( face );
	return face.made != NULL ? &theHudSlideFaces.back() : NULL;
}

/// the piece's star tab, the picture its button is made from; (classic1) Classic's min/max button (its down picture)
static const Image *hudSlideSource( Int which )
{
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	if( manager == NULL )
		return NULL;
	const Int element = HUD_ELEMENT_MINIMAP + ( which >= 3 ? 0 : which );
	if( hudSlideStyleOf( which ) == HUD_SLIDE_CLASSIC )
		return manager->slideButtonToggleArtOf( element, FALSE );
	return manager->slideButtonArtOf( element );
}

/// (classic1) a piece's face, made from its style's own art: Classic's with its min/max button's up picture beside it
static const HudSlideFace *hudSlideFaceOf( Int which, UnsignedInt tint )
{
	if( hudSlideStyleOf( which ) != HUD_SLIDE_CLASSIC )
		return hudSlideFace( hudSlideSource( which ), tint );
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	const Image *up = manager ? manager->slideButtonToggleArtOf( HUD_ELEMENT_MINIMAP + ( which >= 3 ? 0 : which ), TRUE ) : NULL;
	return hudSlideFace( hudSlideSource( which ), tint, TRUE, up );
}

/// (hud3, picture 7) the colour a button is drawn in: TRUE with the RGB of its own colour or the theme's; FALSE for the
/// art's own (the theme on "Side's Own" and the button following it)
static Bool hudSlideTint( Int which, Int *r, Int *g, Int *b )
{
	hudLayoutLoad();
	if( which < 0 || which >= HUD_SLIDE_BUTTONS )
		return FALSE;
	const Int own = theHudColorSets[ theHudColorProfile ].slide[ which ];
	if( hudColorIsExact( own ) )
	{
		hudColorExactRgb( own, r, g, b );		// (2026-12-04) typed as its code
		return TRUE;
	}
	if( own >= 0 )
	{
		hudHueShadeRgb( own / 1000, (Real)( own % 1000 ) / 1000.0f, r, g, b );
		return TRUE;
	}
	return HudColor_rgb( HUD_COLOR_THEME, HudColor_choice( HUD_COLOR_THEME ), r, g, b );
}

/// the housing's three tones, sampled off the design's pictures: the frame's own dark steel, brown, olive; (classic1)
/// Classic's off its own plates' metal: America's blue steel, China's grey-brown steel, GLA's brown
static void hudSlideHousing( const IRegion2D &r, Int style, Int side, Int faceInset )
{
	static const Int tones[ 3 ][ 3 ][ 3 ] =
	{
		{ { 68, 79, 91 }, { 48, 56, 65 }, { 26, 30, 36 } },
		{ { 79, 67, 57 }, { 65, 54, 45 }, { 35, 30, 25 } },
		{ { 71, 69, 62 }, { 57, 54, 48 }, { 34, 29, 26 } },
	};
	static const Int classicTones[ 3 ][ 3 ][ 3 ] =
	{
		{ { 96, 116, 134 }, { 52, 64, 77 }, { 22, 28, 36 } },
		{ { 90, 86, 76 }, { 52, 49, 42 }, { 24, 22, 18 } },
		{ { 104, 84, 64 }, { 62, 49, 37 }, { 30, 23, 17 } },
	};
	const Int (*t)[ 3 ] = ( style == HUD_SLIDE_CLASSIC ? classicTones : tones )[ side < 0 || side > 2 ? 0 : side ];
	const Int w = r.hi.x - r.lo.x, h = r.hi.y - r.lo.y;
	if( w < 4 || h < 4 )
		return;
	TheDisplay->drawFillRect( r.lo.x, r.lo.y, w, h, GameMakeColor( t[ 1 ][ 0 ], t[ 1 ][ 1 ], t[ 1 ][ 2 ], 255 ) );
	// the rim: lit along the top and the left, in shadow along the bottom and the right
	const Color lit = GameMakeColor( t[ 0 ][ 0 ], t[ 0 ][ 1 ], t[ 0 ][ 2 ], 255 );
	const Color dark = GameMakeColor( t[ 2 ][ 0 ], t[ 2 ][ 1 ], t[ 2 ][ 2 ], 255 );
	TheDisplay->drawFillRect( r.lo.x, r.lo.y, w, 1, lit );
	TheDisplay->drawFillRect( r.lo.x, r.lo.y, 1, h, lit );
	TheDisplay->drawFillRect( r.lo.x, r.hi.y - 1, w, 1, dark );
	TheDisplay->drawFillRect( r.hi.x - 1, r.lo.y, 1, h, dark );
	// the well the face sits in: a dark ring round it
	const Int ring = MAX( 1, faceInset / 3 );
	TheDisplay->drawFillRect( r.lo.x + faceInset - ring, r.lo.y + faceInset - ring, w - 2 * ( faceInset - ring ), h - 2 * ( faceInset - ring ), dark );
}

/// one small button drawn into its housing: the housing, the face in its colour (lit under the pointer, in its alarm's
/// colour while it blinks), the arrow
static void hudSlideButtonDrawAt( Int which, const IRegion2D &housing, Bool hot, Int arrow, UnsignedInt blinkColour )
{
	const Int style = hudSlideStyleOf( which );
	if( style == HUD_SLIDE_GLASS && HudGlass_drawSlideButton( which, housing, hot, arrow, blinkColour ) )
		return;
	const Int side = hudSlideSideOf( which );
	const Int hw = housing.hi.x - housing.lo.x;
	const Real faceShare = which == HUD_DROP_TALKING_HEAD ? HUD_SLIDE_TH_FACE / HUD_SLIDE_TH_HOUSING : HUD_SLIDE_FACE / HUD_SLIDE_HOUSING;
	const Int faceSize = MAX( 4, REAL_TO_INT_FLOOR( hw * faceShare + 0.5f ) );
	const Int inset = ( hw - faceSize ) / 2;
	hudSlideHousing( housing, style, side, inset );
	IRegion2D face;
	face.lo.x = housing.lo.x + inset;
	face.lo.y = housing.lo.y + inset;
	face.hi.x = face.lo.x + faceSize;
	face.hi.y = face.lo.y + faceSize;
	// (hud3d) the face keeps its own colour while the alarm blinks: only the arrow in it blinks
	UnsignedInt tint = 0;
	Int r = 0, g = 0, b = 0;
	if( hudSlideTint( which, &r, &g, &b ) )
		tint = 0xFF000000u | ( (UnsignedInt)r << 16 ) | ( (UnsignedInt)g << 8 ) | (UnsignedInt)b;
	const HudSlideFace *made = hudSlideFaceOf( which, tint );
	UnsignedInt arrowColour = 0xFF132E0Cu;		// the big button's dark green
	UnsignedInt bevelColour = 0;
	if( made != NULL )
	{
		TheDisplay->drawImage( made->made, face.lo.x, face.lo.y, face.hi.x, face.hi.y );
		if( style == HUD_SLIDE_CE || style == HUD_SLIDE_CLASSIC )
			arrowColour = made->arrow;
		// (classic1) Classic's triangle with the light bevel its min/max button paints under it
		if( style == HUD_SLIDE_CLASSIC )
			bevelColour = made->bevel;
	}
	else
	{
		// no tab to make it from: the side's own colour, flat (Classic: its min/max button's steel, red, olive)
		Color own = side == 1 ? GameMakeColor( 134, 133, 124, 255 ) : ( side == 2 ? GameMakeColor( 154, 140, 112, 255 ) : GameMakeColor( 54, 159, 120, 255 ) );
		if( style == HUD_SLIDE_CLASSIC )
			own = side == 1 ? GameMakeColor( 154, 0, 0, 255 ) : ( side == 2 ? GameMakeColor( 78, 62, 35, 255 ) : GameMakeColor( 80, 106, 131, 255 ) );
		TheDisplay->drawFillRect( face.lo.x, face.lo.y, faceSize, faceSize, own );
	}
	if( hot )
		TheDisplay->drawFillRect( face.lo.x, face.lo.y, faceSize, faceSize, GameMakeColor( 255, 255, 255, 46 ) );
	const Real cx = ( face.lo.x + face.hi.x ) * 0.5f, cy = ( face.lo.y + face.hi.y ) * 0.5f;
	// (classic1) Classic's triangle is drawn a little bigger, as its min/max button wears it
	const Real aw = faceSize * ( style == HUD_SLIDE_CLASSIC ? 0.50f : 0.44f ), ah = faceSize * ( style == HUD_SLIDE_CLASSIC ? 0.28f : 0.25f );
	const Real ay = cy + ( arrow == HUD_ARROW_DOWN ? 0.5f : ( arrow == HUD_ARROW_UP ? -0.5f : 0.0f ) );
	if( blinkColour != 0 )
	{
		// lit: the arrow in the alarm's colour, a dark rim round it so it reads on any face
		hudSlideArrow( cx, ay, aw + 3.0f, ah + 2.0f, arrow, GameMakeColor( 8, 10, 12, 235 ) );
		arrowColour = blinkColour | 0xFF000000u;
	}
	else if( bevelColour != 0 )
		hudSlideArrow( cx, ay + 1.0f, aw, ah, arrow, (Color)( bevelColour | 0xFF000000u ) );		// the light edge under it
	hudSlideArrow( cx, ay, aw, ah, arrow, (Color)arrowColour );
}

/// (hud3) a slid-down bar's button blinks in its alarm's colour while that alarm goes off: the
/// minimap's on the attack alarm, the selection bar's on the promotion alarm - on by default, each its own tick box.
/// (hud3d) only the arrow inside the button blinks, not the whole button
static UnsignedInt hudSlideBlinkColour( Int which )
{
	if( which != 0 && which != 2 )
		return 0;
	if( theHudSlideTestBlink != which )
	{
		if( !HudSlideButton_blinks( which ) || !HudDrop_isDown( which ) || TheControlBar == NULL )
			return 0;
		if( which == 0 ? !TheControlBar->isAttackAlarmOn() : !TheControlBar->isPromotionAlarmOn() )
			return 0;
	}
	// twice a second on the clock, as the alarms blink in Edit Mode
	if( ( ( ::GetTickCount() / 500 ) % 2 ) != 0 && theHudSlideTestBlink != which )
		return 0;
	const Color c = HudAlarm_swatch( which == 0 ? HUD_ALARM_ATTACK : HUD_ALARM_PROMOTION );
	UnsignedByte r, g, b, a;
	GameGetColorComponents( c, &r, &g, &b, &a );
	return 0xFF000000u | ( (UnsignedInt)r << 16 ) | ( (UnsignedInt)g << 8 ) | (UnsignedInt)b;
}

static void hudDropButtonDraw( GameWindow *window, WinInstanceData * )
{
	const Int piece = hudDropButtonPiece( window );
	if( piece < 0 || TheDisplay == NULL )
		return;
	ICoord2D pos, size;
	window->winGetScreenPosition( &pos.x, &pos.y );
	window->winGetSize( &size.x, &size.y );
	const Bool hot = theHudDropHover == piece && !HudEditMode_isOn();
	const Bool down = piece == HUD_DROP_TALKING_HEAD ? HudTalkingHead_isDown() : HudDrop_isDown( piece );
	if( hudSlideStyleOf( piece ) != HUD_SLIDE_TRIANGLE )
	{
		IRegion2D housing;
		housing.lo.x = pos.x;
		housing.lo.y = pos.y;
		housing.hi.x = pos.x + size.x;
		housing.hi.y = pos.y + size.y;
		Int arrow = down ? HUD_ARROW_UP : HUD_ARROW_DOWN;
		if( piece == HUD_DROP_TALKING_HEAD )
			arrow = down ? HUD_ARROW_RIGHT : HUD_ARROW_LEFT;
		hudSlideButtonDrawAt( piece, housing, hot, arrow, hudSlideBlinkColour( piece ) );
		return;
	}
	// Reforged's own (classic1: Classic has square buttons now): the triangle, subtle until the pointer is on it: the theme colour see-through, then
	// lit; a dark rim so it reads on the terrain and on the frame alike (the Talking Head window's points sideways)
	if( piece == HUD_DROP_TALKING_HEAD )
	{
		const Real depth = (Real)size.x * 0.42f, base = (Real)size.y * 0.62f;
		const Real left = (Real)pos.x + ( (Real)size.x - depth ) * 0.5f, cy = (Real)pos.y + (Real)size.y * 0.5f;
		hudDropTriangleSideways( left - 1.0f, cy, depth + 2.0f, base + 3.0f, down, GameMakeColor( 0, 0, 0, hot ? 170 : 120 ) );
		hudDropTriangleSideways( left, cy, depth, base, down, HudTheme_color( 0, hot ? 255 : 175 ) );
		return;
	}
	const Real width = (Real)size.x * 0.68f;
	const Real height = width * 0.6f;
	const Real cx = (Real)pos.x + (Real)size.x * 0.5f;
	const Real topY = (Real)pos.y + ( (Real)size.y - height ) * 0.5f;
	const UnsignedInt blink = hudSlideBlinkColour( piece );
	hudDropTriangle( cx, topY - 1.0f, width + 3.0f, height + 2.0f, !down, GameMakeColor( 0, 0, 0, hot ? 170 : 120 ) );
	hudDropTriangle( cx, topY, width, height, !down, blink != 0 ? (Color)blink : HudTheme_color( piece, hot ? 255 : 175 ) );
}

Int ControlBar::getBarSlideY( void ) const
{
	GameWindow *frame = m_contextParent[ CP_MASTER ];
	if( frame == NULL )
		return 0;
	ICoord2D now;
	frame->winGetScreenPosition( &now.x, &now.y );
	return now.y - m_panelOrigin.y;
}

Bool ControlBar::isPromotionAlarmOn( void ) const
{
	Player *local = ThePlayerList ? ThePlayerList->getLocalPlayer() : NULL;
	return m_genStarFlash && local != NULL && local->getSciencePurchasePoints() > 0;
}

/// (hud3) where a button's housing stands this frame; FALSE when it is not on the screen
static Bool hudDropButtonPlace( Int p, Int W, Int H, Int slideY, IRegion2D *at )
{
	const Int style = hudSlideStyleOf( p );
	if( p == HUD_DROP_TALKING_HEAD )
	{
		// beside the Talking Head window's right edge, in the middle; parked, at the screen's left edge
		IRegion2D place;
		if( !hudTalkingHeadPlace( &place, NULL ) )
			return FALSE;
		const Int dx = hudTalkingHeadSlideX( place );
		const Real k = HudLayout_get( HUD_ELEMENT_TALKING_HEAD ).scale;
		if( style == HUD_SLIDE_GLASS )
		{
			// (Frosted Glass, lg5.L th) a round button 17 of the pictures' pixels across the middle, 28 in from the frame's right
			const Real px = GlassUnit( (Real)H ) * k / 1.6667f;
			const Int size = MAX( 12, REAL_TO_INT_FLOOR( 34.0f * px + 0.5f ) );
			const Int mid = ( place.lo.y + place.hi.y ) / 2;
			at->lo.x = MAX( 0, place.hi.x + dx - REAL_TO_INT_FLOOR( 28.0f * px + 0.5f ) - size / 2 );
			at->lo.y = hudSlideAlongPlace( HUD_DROP_TALKING_HEAD, place.lo.y, place.hi.y, size, mid - size / 2, TRUE );
			at->hi.x = at->lo.x + size;
			at->hi.y = at->lo.y + size;
			return TRUE;
		}
		Int hs;
		if( style != HUD_SLIDE_TRIANGLE )
			hs = MAX( 12, REAL_TO_INT_FLOOR( H * HUD_SLIDE_TH_HOUSING / 1440.0f * k + 0.5f ) );
		else
			hs = MAX( 12, REAL_TO_INT_FLOOR( H * 0.021f * k + 0.5f ) );
		const Int mid = ( place.lo.y + place.hi.y ) / 2;
		at->lo.x = MAX( 0, place.hi.x + dx );
		// (hud3e) along the window's right side, where it was dragged to, never past its top or its bottom
		at->lo.y = hudSlideAlongPlace( HUD_DROP_TALKING_HEAD, place.lo.y, place.hi.y, hs, mid - hs / 2, TRUE );
		at->hi.x = at->lo.x + hs;
		at->hi.y = at->lo.y + hs;
		return TRUE;
	}
	// (2026-12-04) Frosted Glass: the round button inside the glass frame, where the pictures put it, and along
	// the frame's top edge where Edit Mode slid it
	if( style == HUD_SLIDE_GLASS )
	{
		Int cx = 0, cy = 0, hs = 0, lo = 0, hi = 0;
		if( !HudGlass_slidePlace( p, &cx, &cy, &hs, &lo, &hi ) )
			return FALSE;
		at->lo.x = hudSlideAlongPlace( p, lo, hi, hs, cx - hs / 2, FALSE );
		at->lo.y = cy - hs / 2;
		at->hi.x = at->lo.x + hs;
		at->hi.y = at->lo.y + hs;
		return TRUE;
	}
	if( style != HUD_SLIDE_TRIANGLE )
	{
		const HudSlideAnchor &anchor = hudSlideAnchorOf( style, p );
		IRegion2D design, screen;
		design.lo.x = REAL_TO_INT_FLOOR( anchor.x );
		design.hi.x = design.lo.x + 1;
		design.lo.y = REAL_TO_INT_FLOOR( anchor.bottom );
		design.hi.y = design.lo.y + 1;
		if( !ControlBarPanelDesignToScreen( p, &design, W, H, &screen ) )
			return FALSE;
		// the anchor's fraction of a design unit, at the piece's size
		const Real k = HudLayout_get( HUD_ELEMENT_MINIMAP + p ).scale;
		Real sx, sy, originX;
		ControlBarHudPieceTransform( p, (Real)W, (Real)H, &sx, &sy, &originX );
		const Int fx = REAL_TO_INT_FLOOR( ( anchor.x - (Real)design.lo.x ) * sx * k + 0.5f );
		const Int fy = REAL_TO_INT_FLOOR( ( anchor.bottom - (Real)design.lo.y ) * sy * k + 0.5f );
		const Int hs = MAX( 12, REAL_TO_INT_FLOOR( H * HUD_SLIDE_HOUSING / 1440.0f * k + 0.5f ) );
		const Int x = screen.lo.x + fx, bottom = screen.lo.y + fy + slideY;
		at->lo.x = anchor.side > 0 ? x : x - hs;
		// (hud3e) along the stretch of the edge it stands on, where it was dragged to, never past either end
		const HudSlideEdge &edge = hudSlideEdgeOf( style, p );
		IRegion2D loDesign = design, hiDesign = design, loScreen, hiScreen;
		loDesign.lo.x = REAL_TO_INT_FLOOR( edge.lo );
		loDesign.hi.x = loDesign.lo.x + 1;
		hiDesign.lo.x = REAL_TO_INT_FLOOR( edge.hi );
		hiDesign.hi.x = hiDesign.lo.x + 1;
		if( ControlBarPanelDesignToScreen( p, &loDesign, W, H, &loScreen ) && ControlBarPanelDesignToScreen( p, &hiDesign, W, H, &hiScreen ) )
		{
			const Int lo = loScreen.lo.x + REAL_TO_INT_FLOOR( ( edge.lo - (Real)loDesign.lo.x ) * sx * k + 0.5f );
			const Int hi = hiScreen.lo.x + REAL_TO_INT_FLOOR( ( edge.hi - (Real)hiDesign.lo.x ) * sx * k + 0.5f );
			at->lo.x = hudSlideAlongPlace( p, lo, hi, hs, at->lo.x, FALSE );
		}
		at->hi.x = at->lo.x + hs;
		at->hi.y = bottom;
		at->lo.y = bottom - hs;
		return TRUE;
	}
	// the triangles: beside the top of the frame's edge, as they always stood
	const HudDropAnchor anchor = hudDropAnchor( p );
	IRegion2D design, screen;
	design.lo.x = REAL_TO_INT_FLOOR( anchor.x );
	design.hi.x = design.lo.x + 1;
	design.lo.y = REAL_TO_INT_FLOOR( anchor.top );
	design.hi.y = design.lo.y + 1;
	if( !ControlBarPanelDesignToScreen( p, &design, W, H, &screen ) )
		return FALSE;
	const Real k = HudLayout_get( HUD_ELEMENT_MINIMAP + p ).scale;
	const Int bw = MAX( 12, REAL_TO_INT_FLOOR( H * 0.021f * k + 0.5f ) );
	const Int bh = MAX( 10, REAL_TO_INT_FLOOR( H * 0.016f * k + 0.5f ) );
	const Int gap = MAX( 2, REAL_TO_INT_FLOOR( H * 0.0025f * k + 0.5f ) );
	at->lo.x = anchor.side > 0 ? screen.lo.x + gap : screen.lo.x - gap - bw;
	at->lo.y = screen.lo.y + slideY;
	at->hi.x = at->lo.x + bw;
	at->hi.y = at->lo.y + bh;
	return TRUE;
}

void ControlBar::updatePieceDropButtons( void )
{
	// (hud3) the Talking Head window's slide in and out
	hudTalkingHeadUpdate();
	GameWindow *frame = m_contextParent[ CP_MASTER ];
	const Bool wanted = TheWindowManager != NULL && TheDisplay != NULL && TheGameLogic != NULL && TheGameLogic->isInGame()
		&& frame != NULL && !frame->winIsHidden() && m_currentControlBarStage != CONTROL_BAR_STAGE_HIDDEN
		&& m_controlBarSchemeManager != NULL;
	const Int W = TheDisplay ? TheDisplay->getWidth() : 0;
	const Int H = TheDisplay ? TheDisplay->getHeight() : 0;
	const Int slideY = wanted ? getBarSlideY() : 0;
	for( Int p = 0; p < HUD_DROP_BUTTONS; p++ )
	{
		GameWindow *button = theHudDropButton[ p ];
		IRegion2D at;
		Bool placed = wanted && hudDropButtonPlace( p, W, H, slideY, &at );
		theHudDropPlaced[ p ] = placed;
		if( !placed )
		{
			if( button )
				button->winHide( TRUE );
			continue;
		}
		theHudDropAt[ p ] = at;
		const Int x = at.lo.x, y = at.lo.y, bw = at.hi.x - at.lo.x, bh = at.hi.y - at.lo.y;
		if( button == NULL )
		{
			WinInstanceData instData;
			instData.init();
			BitSet( instData.m_style, GWS_USER_WINDOW );
			button = TheWindowManager->winCreate( NULL, WIN_STATUS_ENABLED, x, y, bw, bh, hudDropButtonSystem, &instData );
			if( button == NULL )
			{
				theHudDropPlaced[ p ] = FALSE;
				continue;
			}
			theHudDropButton[ p ] = button;
			button->winSetInputFunc( hudDropButtonInput );
			button->winSetDrawFunc( hudDropButtonDraw );
		}
		ICoord2D now, dim;
		button->winGetPosition( &now.x, &now.y );
		button->winGetSize( &dim.x, &dim.y );
		if( now.x != x || now.y != y )
			button->winSetPosition( x, y );
		if( dim.x != bw || dim.y != bh )
			button->winSetSize( bw, bh );
		if( button->winIsHidden() )
		{
			button->winHide( FALSE );
			button->winBringToTop();
		}
	}
}

Bool HudSlideButton_rect( Int which, IRegion2D *rect )
{
	if( which < 0 || which >= HUD_DROP_BUTTONS || !theHudDropPlaced[ which ] )
		return FALSE;
	if( rect )
		*rect = theHudDropAt[ which ];
	return TRUE;
}

const WideChar *HudSlideButton_name( Int which )
{
	static const WideChar *const names[ HUD_SLIDE_BUTTONS ] = { u"Minimap", u"Command Bar", u"Selection Bar", u"Talking Head" };
	return which >= 0 && which < HUD_SLIDE_BUTTONS ? names[ which ] : u"";
}

Bool HudSlideButton_hasAlarm( Int which )
{
	return which == 0 || which == 2;
}

Bool HudSlideButton_isSquare( Int which )
{
	return hudSlideStyleOf( which ) != HUD_SLIDE_TRIANGLE;
}

void HudSlideButton_drawPreview( Int which, const IRegion2D &box, Bool blinkLit )
{
	if( TheDisplay == NULL || which < 0 || which >= HUD_SLIDE_BUTTONS )
		return;
	const Int bw = box.hi.x - box.lo.x, bh = box.hi.y - box.lo.y;
	const Int hs = MAX( 12, MIN( bw, bh ) * 4 / 5 );
	IRegion2D housing;
	housing.lo.x = box.lo.x + ( bw - hs ) / 2;
	housing.lo.y = box.lo.y + ( bh - hs ) / 2;
	housing.hi.x = housing.lo.x + hs;
	housing.hi.y = housing.lo.y + hs;
	UnsignedInt blink = 0;
	if( blinkLit && HudSlideButton_hasAlarm( which ) )
	{
		UnsignedByte r, g, b, a;
		GameGetColorComponents( HudAlarm_swatch( which == 0 ? HUD_ALARM_ATTACK : HUD_ALARM_PROMOTION ), &r, &g, &b, &a );
		blink = 0xFF000000u | ( (UnsignedInt)r << 16 ) | ( (UnsignedInt)g << 8 ) | (UnsignedInt)b;
	}
	hudSlideButtonDrawAt( which, housing, FALSE, which == HUD_DROP_TALKING_HEAD ? HUD_ARROW_LEFT : HUD_ARROW_DOWN, blink );
}

void HudSlideButton_testBlink( Int which )
{
	theHudSlideTestBlink = which;
}

//-------------------------------------------------------------------------------------------------
// (hud3, 2026-12-03, picture 7) Each bar's small button's own colour, as the two alarms have theirs: it follows
// the theme colour (the master colour - "Side's Own" is the art's own green, grey or tan, as the star tab and the big
// button wear it) unless the player gives it one of its own, by hue and shade, in its bar's Edit Mode window ("Same
// colour as the Theme" unticked).  Kept in the colour profiles (HudLayout.ini ColorProfileN<Piece>SlideButton: -1 the
// theme's, else hue * 1000 + shade in thousandths), and Revert Changes takes it back.  And whether
// a slid-down bar's button blinks in its alarm's colour: the minimap's and the selection bar's, on by default.
//-------------------------------------------------------------------------------------------------
Int HudSlideButton_ofElement( Int element )
{
	switch( element )
	{
		case HUD_ELEMENT_MINIMAP:				return 0;
		case HUD_ELEMENT_COMMAND_BAR:		return 1;
		case HUD_ELEMENT_SELECTION_BAR:	return 2;
		case HUD_ELEMENT_TALKING_HEAD:	return 3;
		default:												return -1;
	}
}

Bool HudSlideButton_followsTheme( Int which )
{
	hudLayoutLoad();
	return which < 0 || which >= HUD_SLIDE_BUTTONS || theHudColorSets[ theHudColorProfile ].slide[ which ] < 0;
}

/// a colour's hue and shade as the slides take them: the inverse of hudHueShadeRgb, as near as a mix of one hue with
/// white or with black comes (a grey has no hue of its own; it gets the nearest one's)
static void hudRgbHueShade( Int r, Int g, Int b, Int *hue, Real *shade )
{
	Real h, s, v;
	hudHsv( 0xFF000000u | ( (UnsignedInt)r << 16 ) | ( (UnsignedInt)g << 8 ) | (UnsignedInt)b, &h, &s, &v );
	*hue = REAL_TO_INT_FLOOR( h + 0.5f ) % 360;
	const Real mx = (Real)MAX( r, MAX( g, b ) ) / 255.0f, mn = (Real)MIN( r, MIN( g, b ) ) / 255.0f;
	if( 1.0f - mx < mn )
		*shade = hudClampReal( ( 1.0f - mn ) * 0.5f, 0.0f, 0.5f );		// lighter than the pure colour: some white in it
	else
		*shade = hudClampReal( 0.5f + ( 1.0f - mx ) * 0.5f, 0.5f, 0.999f );	// darker: some black
}

/// the colour the button shows now: its own, the theme's, or the art's own middle colour
static void hudSlideShownRgb( Int which, Int *r, Int *g, Int *b )
{
	if( hudSlideTint( which, r, g, b ) )
		return;
	const HudSlideFace *face = hudSlideFaceOf( which, 0 );
	const UnsignedInt mean = face ? face->mean : 0xFF369F78u;
	*r = ( mean >> 16 ) & 255;
	*g = ( mean >> 8 ) & 255;
	*b = mean & 255;
}

Int HudSlideButton_hue( Int which )
{
	hudLayoutLoad();
	if( which < 0 || which >= HUD_SLIDE_BUTTONS )
		return 0;
	const Int own = theHudColorSets[ theHudColorProfile ].slide[ which ];
	if( own >= 0 && !hudColorIsExact( own ) )
		return own / 1000;
	// the theme's, the art's own or (2026-12-04) one typed as its code: the hue nearest the colour shown
	Int r, g, b, hue;
	Real shade;
	hudSlideShownRgb( which, &r, &g, &b );
	hudRgbHueShade( r, g, b, &hue, &shade );
	return hue;
}

Real HudSlideButton_shade( Int which )
{
	hudLayoutLoad();
	if( which < 0 || which >= HUD_SLIDE_BUTTONS )
		return 0.5f;
	const Int own = theHudColorSets[ theHudColorProfile ].slide[ which ];
	if( own >= 0 && !hudColorIsExact( own ) )
		return (Real)( own % 1000 ) / 1000.0f;
	Int r, g, b, hue;
	Real shade;
	hudSlideShownRgb( which, &r, &g, &b );
	hudRgbHueShade( r, g, b, &hue, &shade );
	return shade;
}

void HudSlideButton_set( Int which, Int hue, Real shade )
{
	if( which < 0 || which >= HUD_SLIDE_BUTTONS )
		return;
	HudColorSet &set = hudColorsToChange();
	hue = ( ( hue % 360 ) + 360 ) % 360;
	const Int thousandths = MIN( 999, MAX( 0, REAL_TO_INT_FLOOR( shade * 1000.0f + 0.5f ) ) );
	set.slide[ which ] = hue * 1000 + thousandths;
}

/// (2026-12-04) its own colour typed as its code: exactly that, no longer the theme's
void HudSlideButton_setRgb( Int which, Int rgb )
{
	if( which < 0 || which >= HUD_SLIDE_BUTTONS )
		return;
	HudColorSet &set = hudColorsToChange();
	set.slide[ which ] = HUD_COLOR_EXACT | ( rgb & 0xFFFFFF );
	DEBUG_LOG(( "SLIDE BUTTON: the %ls button typed #%06X\n", HudSlideButton_name( which ), rgb & 0xFFFFFF ));
}

void HudSlideButton_setFollowsTheme( Int which, Bool follows )
{
	if( which < 0 || which >= HUD_SLIDE_BUTTONS || follows == HudSlideButton_followsTheme( which ) )
		return;
	if( follows )
	{
		HudColorSet &set = hudColorsToChange();
		set.slide[ which ] = -1;
	}
	else
	{
		// its own colour starts from the one it shows now, so nothing jumps
		const Int hue = HudSlideButton_hue( which );
		const Real shade = HudSlideButton_shade( which );
		HudSlideButton_set( which, hue, shade );
	}
	DEBUG_LOG(( "SLIDE BUTTON: the %ls button %s\n", HudSlideButton_name( which ), follows ? "follows the theme" : "has its own colour" ));
}

Color HudSlideButton_swatch( Int which )
{
	Int r, g, b;
	hudSlideShownRgb( which, &r, &g, &b );
	return GameMakeColor( r, g, b, 255 );
}

Bool HudSlideButton_blinks( Int which )
{
	hudLayoutLoad();
	return which >= 0 && which < 3 && theHudSlideBlink[ which ];
}

void HudSlideButton_setBlinks( Int which, Bool on )
{
	hudLayoutLoad();
	if( which < 0 || which >= 3 )
		return;
	theHudSlideBlink[ which ] = on;
	DEBUG_LOG(( "SLIDE BUTTON: the %ls button %s on its alarm\n", HudSlideButton_name( which ), on ? "blinks" : "does not blink" ));
}

/// (hud3e) Edit Mode's drag: the button's middle follows the pointer along its edge, never past an end
void HudSlideButton_dragAlong( Int which, Int x, Int y )
{
	hudLayoutLoad();
	if( which < 0 || which >= HUD_SLIDE_BUTTONS || !theHudSlideEdgeKnown[ which ] )
		return;
	const Int room = theHudSlideEdgeHi[ which ] - theHudSlideEdgeLo[ which ] - theHudSlideEdgeSize[ which ];
	if( room <= 0 )
		return;
	const Int at = ( theHudSlideEdgeDown[ which ] ? y : x ) - theHudSlideEdgeSize[ which ] / 2 - theHudSlideEdgeLo[ which ];
	theHudSlideAlong[ which ] = MAX( 0, MIN( 1000, ( MAX( 0, at ) * 1000 + room / 2 ) / room ) );
	// placed again at once, so the button is under the pointer this frame
	if( TheControlBar != NULL )
		TheControlBar->updatePieceDropButtons();
}

void HudSlideButton_resetAlong( Int which )
{
	hudLayoutLoad();
	if( which >= 0 && which < HUD_SLIDE_BUTTONS )
		theHudSlideAlong[ which ] = -1;
}

Bool HudSlideButton_alongMoved( Int which )
{
	hudLayoutLoad();
	return which >= 0 && which < HUD_SLIDE_BUTTONS && theHudSlideAlong[ which ] >= 0;
}

void HudSlideButton_setAlong( Int which, Int thousandths )
{
	hudLayoutLoad();
	if( which >= 0 && which < HUD_SLIDE_BUTTONS )
		theHudSlideAlong[ which ] = thousandths < 0 ? -1 : MIN( thousandths, 1000 );
}

/// (hud3, picture 5) the button's own little window, out of Edit Mode: what it changes is written at once (there is no Save there)
void HudSlideButton_saveNow( Int which )
{
	hudLayoutLoad();
	if( which == HUD_SLIDE_TALKING_HEAD )
	{
		// (2026-12-05) the Talking Head window's: its own slide (it has no blink)
		UserPreferences prefs;
		prefs.load( HUD_LAYOUT_FILE );
		prefs.setInt( theHudDropKey[ HUD_DROP_TALKING_HEAD_WINDOW ], theHudDropPercent[ HUD_DROP_TALKING_HEAD_WINDOW ] );
		theHudDropPercentSaved[ HUD_DROP_TALKING_HEAD_WINDOW ] = theHudDropPercent[ HUD_DROP_TALKING_HEAD_WINDOW ];
		if( !prefs.write() )
			DEBUG_LOG(( "HUD LAYOUT: could not write %s\n", HUD_LAYOUT_FILE ));
		DEBUG_LOG(( "SLIDE BUTTON: the Talking Head window's slide written: %d%%\n", theHudDropPercent[ HUD_DROP_TALKING_HEAD_WINDOW ] ));
		return;
	}
	if( which < 0 || which >= 3 )
		return;
	UserPreferences prefs;
	prefs.load( HUD_LAYOUT_FILE );
	prefs.setInt( theHudDropKey[ which ], theHudDropPercent[ which ] );
	theHudDropPercentSaved[ which ] = theHudDropPercent[ which ];
	prefs.setBool( theHudSlideBlinkKey[ which ], theHudSlideBlink[ which ] );
	theHudSlideBlinkSaved[ which ] = theHudSlideBlink[ which ];
	if( !prefs.write() )
		DEBUG_LOG(( "HUD LAYOUT: could not write %s\n", HUD_LAYOUT_FILE ));
	DEBUG_LOG(( "SLIDE BUTTON: the %ls bar's slide written: %d%%, blink %s\n", HudSlideButton_name( which ), theHudDropPercent[ which ],
							theHudSlideBlink[ which ] ? "on" : "off" ));
}

enum { HUD_MONEY_SECONDS = 60, HUD_MONEY_RING = HUD_MONEY_SECONDS + 1 };
static Int theHudMoneyPlayer = -1;				///< whose earnings the ring holds
static Int theHudMoneyFirst = -1;				///< the game second of its first reading
static Int theHudMoneyLast = -1;				///< ...and of its last
static Int theHudMoneyEarned[ HUD_MONEY_RING ];	///< the total earned, by game second modulo the ring

Int HudMoney_perMinute( Player *player )
{
	if( player == NULL || TheGameLogic == NULL || !HudLayout_moneyPerMinute() )
		return -1;
	const Int earned = player->getScoreKeeper()->getTotalMoneyEarned();
	const Int second = (Int)( TheGameLogic->getFrame() / LOGICFRAMES_PER_SECOND );
	const Int who = player->getPlayerIndex();
	// another player, a new match, a jump back in a replay, or one far ahead: start again from here
	if( who != theHudMoneyPlayer || theHudMoneyLast < 0 || second < theHudMoneyLast || second - theHudMoneyLast > HUD_MONEY_SECONDS )
	{
		theHudMoneyPlayer = who;
		theHudMoneyFirst = theHudMoneyLast = second;
		for( Int i = 0; i < HUD_MONEY_RING; i++ )
			theHudMoneyEarned[ i ] = earned;
	}
	// the seconds gone by since the last reading take this one (a fast-forward goes past a few)
	while( theHudMoneyLast < second )
		theHudMoneyEarned[ ++theHudMoneyLast % HUD_MONEY_RING ] = earned;
	theHudMoneyEarned[ second % HUD_MONEY_RING ] = earned;
	// against the reading a minute ago, or the first one there is
	const Int back = MIN( (Int)HUD_MONEY_SECONDS, second - theHudMoneyFirst );
	const Int then = theHudMoneyEarned[ ( second - back ) % HUD_MONEY_RING ];
	return earned > then ? earned - then : 0;
}

static Int theHudMoneyShown = -1;					///< the per minute the money tab shows beside the money, -1: none
static Int theHudMoneyLayoutStamp = 0;

void HudMoney_setShown( Int perMinute ) { theHudMoneyShown = perMinute; }
Int HudMoney_shown( void ) { return theHudMoneyShown; }
Int HudMoney_layoutStamp( void ) { return theHudMoneyLayoutStamp; }
void HudMoney_layoutChanged( void ) { theHudMoneyLayoutStamp++; }

UnicodeString HudMoney_widestAmountText( Bool signPainted, Bool grouped )
{
	// as InGameUI writes the amount: the game text's own pattern ("$ %d"), the sign left out where the
	// painting has it, a comma every three digits where the bar groups them
	UnicodeString pattern;
	pattern.format( TheGameText ? TheGameText->fetch( "GUI:ControlBarMoneyDisplay" ).str() : u"$ %d", 999999 );
	UnicodeString text;
	const Int length = pattern.getLength();
	Int first = 0;
	if( signPainted )
		while( first < length && !( pattern.getCharAt( first ) >= u'0' && pattern.getCharAt( first ) <= u'9' ) )
			first++;
	for( Int i = first; i < length; i++ )
	{
		const WideChar c = pattern.getCharAt( i );
		text.concat( c );
		Int digitsAfter = 0;
		while( i + 1 + digitsAfter < length && pattern.getCharAt( i + 1 + digitsAfter ) >= u'0' && pattern.getCharAt( i + 1 + digitsAfter ) <= u'9' )
			digitsAfter++;
		if( grouped && c >= u'0' && c <= u'9' && digitsAfter > 0 && digitsAfter % 3 == 0 )
			text.concat( (WideChar)u',' );
	}
	return text;
}

UnicodeString HudMoney_perMinuteText( Int perMinute, Bool grouped )
{
	UnicodeString digits;
	digits.format( u"%d", MAX( 0, perMinute ) );
	UnicodeString shown;
	const Int length = digits.getLength();
	for( Int i = 0; i < length; i++ )
	{
		shown.concat( digits.getCharAt( i ) );
		const Int after = length - 1 - i;
		if( grouped && after > 0 && after % 3 == 0 )
			shown.concat( (WideChar)u',' );
	}
	UnicodeString text;
	text.format( u" (+%s/min)", shown.str() );
	return text;
}

Bool HudLayout_readPreference( const char *key, Bool fallback )
{
	UserPreferences prefs;
	prefs.load( HUD_LAYOUT_FILE );
	return prefs.getBool( AsciiString( key ), fallback );
}

void HudLayout_writePreferenceText( const char *key, const char *value )
{
	UserPreferences prefs;
	prefs.load( HUD_LAYOUT_FILE );
	prefs.setAsciiString( AsciiString( key ), AsciiString( value ) );
	prefs.write();
}

AsciiString HudLayout_readPreferenceText( const char *key, const char *fallback )
{
	UserPreferences prefs;
	prefs.load( HUD_LAYOUT_FILE );
	return prefs.getAsciiString( AsciiString( key ), AsciiString( fallback ) );
}

const char *HudLayout_key( Int element )
{
	return element >= 0 && element < HUD_ELEMENT_COUNT ? theHudElementInfo[ element ].key : "";
}


//-------------------------------------------------------------------------------------------------
/** What layoutPanels remembers about one window: the 800x600 rectangle it was authored at, and the
	* screen rectangle it was last given.  If a window is not where we left it, something else moved
	* it - ControlBarScheme::init does, in the loader's own stretched space - and its authored
	* rectangle has to be read back out of that. */
//-------------------------------------------------------------------------------------------------
struct ControlBarPanelPlacement
{
	Bool known;
	Int panel;						///< which of the three it was put in
	Real designX, designY, designW, designH;
	Int placedX, placedY, placedW, placedH;
	GameFont *baseFont;		///< its lettering at 100%, before the HUD layout sized it
	GameFont *appliedFont;	///< what the layout last gave it: anything else was set by somebody else
};
typedef std::map< GameWindow *, ControlBarPanelPlacement > ControlBarPanelPlacementMap;
static ControlBarPanelPlacementMap theControlBarPlacement;

//-------------------------------------------------------------------------------------------------
/** Which piece of ControlBar Pro's bar a direct child of ControlBarParent belongs to: a window goes
	* by its middle, and the observer's panes with the radar they are drawn beside. */
//-------------------------------------------------------------------------------------------------
static Int panelForWindow( const char *shortName, Real designCenterX )
{
	return strncmp( shortName, "ObserverPlayer", 14 ) == 0 ? ControlBar::CB_PANEL_LEFT : ControlBarHudPieceForDesignX( designCenterX );
}

//-------------------------------------------------------------------------------------------------
// The plates -------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
//
// Three per side, cut from that side's shipped painting of the bar.  See ControlBar.h for what the
// readout rectangle is and why it is the thing that gets anchored.
//

struct ControlBarPlateSet
{
	const char *sidePrefix;		///< matched against the scheme's Side, so every China general fits China
	ControlBarPlate plate[ ControlBar::CB_PANEL_COUNT ];
};

//
// Every one of the nine plates paints its own minimise tab, arrow and all, because each is that
// side's own composition rather than a cut of the shipped bar - and none of them paints it where
// ControlBar.wnd puts ButtonLarge (666,445 to 714,473).  Left alone the button drew a second tab
// beside the painted one, up to nineteen design units across and twelve down at 1920x1080.  The
// rectangle below is the tab as the art paints it, measured off the targa: the button takes it, and
// the image it draws lands on the painting instead of next to it.
//
static const ControlBarPlateSet thePlateSets[] =
{
	{ "America",
		{
			{ "ClassicPlusBarAmericaLeft.tga",		{ {   0, 412 }, { 183, 599 } }, 0, 0, 0, 293, 301 },
			/* This painting is 170 design units tall for a 180-unit slot, and it is the plate's own
				 composition rather than a straight cut of the shipped bar: its grid field lines up with
				 the command buttons (494-589) exactly where it stands, and its money box does not line
				 up with the scheme's readout.  So it stands on the bottom of the screen, where a plate
				 belongs, and the readout moves down into the box - the box's dark interior measures
				 448.5 to 465.4, middle 456.6, where ControlBarScheme.ini puts the readout's middle at
				 447.5.  Nine.  (It was ten while the readout was landing at ControlBar.wnd's 446.5
				 instead; see the slide note in layoutPanels.)

				 The power bar moves for the same reason and is the same kind of measurement.  This art
				 paints the rail in two halves - a dark groove at texels 73 to 80 and the silver tube
				 that reads as the gauge at 81 to 85, design 479.8 to 482.3 - where
				 ControlBarScheme.ini puts America's 6-unit power window at 470 to 476, on the pale
				 ledge above the whole assembly.  At 1280x720 that left the bar's left half on the
				 terrain, over the plate's sloping top edge.  Ten sits the bar on the tube, which is
				 the part of the rail that looks like a slot to read a bar in, with the tube's own top
				 edge showing above it; five only got it as far as the dark groove and left the tube
				 standing empty underneath, and eight covered the tube to its last texel.  Twelve is
				 the ceiling - past that the bar is off the rail and on the button field.  China and
				 GLA stay at 0 - their windows already cover their own rails, top highlight to bottom
				 band.

				 The grid moves the same way and for the same reason.  The painting's striped field
				 runs 224.6 to 614.2, and the fourteen command buttons are 223 to 603: the first
				 column overhangs the left bezel by a unit and a half while eleven units stand empty
				 on the right.  Six to the right centres the block in the field. */
			{ "ClassicPlusBarAmericaCenter.tga",	{ { 180, 429 }, { 623, 599 } }, 9, 10, 6, 706, 271 },
			{ "ClassicPlusBarAmericaRight.tga",	{ { 610, 433 }, { 800, 599 } }, 0, 0, 0, 304, 268,
																			{ { 648, 434 }, { 717, 460 } } },
		}
	},
	{ "China",
		{
			{ "ClassicPlusBarChinaLeft.tga",		{ {   1, 417 }, { 196, 598 } }, 0, 0, 0, 315, 295 },
			{ "ClassicPlusBarChinaCenter.tga",	{ { 176, 433 }, { 617, 597 } }, 0, 0, 0, 718, 269 },
			{ "ClassicPlusBarChinaRight.tga",	{ { 611, 424 }, { 798, 598 } }, 0, 0, 0, 303, 284,
																		{ { 639, 430 }, { 686, 463 } } },
		}
	},
	{ "GLA",
		{
			{ "ClassicPlusBarGLALeft.tga",		{ {   0, 416 }, { 215, 599 } }, 0, 0, 0, 345, 295 },
			/* No shift: this plate paints its box at design 443.2 to 459.3, middle 451.3, and
				 ControlBarScheme.ini already puts GLA's readout at 443 to 462, middle 452.5. */
			{ "ClassicPlusBarGLACenter.tga",	{ { 168, 437 }, { 617, 599 } }, 0, 0, 0, 720, 261 },
			{ "ClassicPlusBarGLARight.tga",	{ { 612, 423 }, { 799, 599 } }, 0, 0, 0, 300, 284,
																	{ { 631, 428 }, { 705, 465 } } },
		}
	},
};
static const Int NUM_PLATE_SETS = sizeof( thePlateSets ) / sizeof( thePlateSets[ 0 ] );

//-------------------------------------------------------------------------------------------------
const ControlBarPlate *ControlBarPlateForSide( const AsciiString& side, Int panel )
{
	if( side.isEmpty() || panel < 0 || panel >= ControlBar::CB_PANEL_COUNT )
		return NULL;

	// the bar is ControlBar Pro's, its scheme's painting (drawPainting), so a bar that is up wears no
	// plate; the plates are only the tests' to measure now
	if( TheControlBar != NULL )
		return NULL;

	// the boss bar is Chinese and the observer bar is American - EA built each out of that art
	if( side.startsWithNoCase( "Boss" ) )
		return &thePlateSets[ 1 ].plate[ panel ];
	if( side.startsWithNoCase( "Observer" ) )
		return &thePlateSets[ 0 ].plate[ panel ];

	for( Int i = 0; i < NUM_PLATE_SETS; i++ )
		if( side.startsWithNoCase( thePlateSets[ i ].sidePrefix ) )
			return &thePlateSets[ i ].plate[ panel ];

	return NULL;
}

//-------------------------------------------------------------------------------------------------
/** The part of a window's decorated name after the colon. */
//-------------------------------------------------------------------------------------------------
static const char *shortWindowName( GameWindow *win )
{
	const char *name = win->winGetInstanceData()->m_decoratedNameString.str();
	const char *colon = strchr( name, ':' );
	return colon ? colon + 1 : name;
}

//-------------------------------------------------------------------------------------------------
// Where a plate is transparent ---------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------

static const Int TARGA_HEADER_SIZE = 18;
static const UnsignedByte TARGA_TRUE_COLOR = 2;
static const UnsignedByte TARGA_TRUE_COLOR_RLE = 10;
static const UnsignedByte TARGA_BITS_PER_PIXEL = 32;
static const UnsignedByte TARGA_TOP_ORIGIN = 0x20;
static const UnsignedByte TARGA_RLE_REPEAT = 0x80;
static const UnsignedByte TARGA_RLE_COUNT = 0x7f;
static const Int TARGA_BYTES_PER_PIXEL = 4;
static const Int TARGA_ALPHA_OFFSET = 3;

/// half-covered or more catches a click; the soft rim of a sloped edge below that lets it through
static const UnsignedByte PLATE_SOLID_ALPHA = 128;

//-------------------------------------------------------------------------------------------------
Bool ControlBarPlateMaskFromTarga( const UnsignedByte *data, Int length, Int artW, Int artH,
																	 std::vector<UnsignedByte> &mask )
{
	if( data == NULL || length < TARGA_HEADER_SIZE || artW <= 0 || artH <= 0 )
		return FALSE;

	const UnsignedByte imageType = data[ 2 ];
	const Int width = data[ 12 ] | ( data[ 13 ] << 8 );
	const Int height = data[ 14 ] | ( data[ 15 ] << 8 );
	if( data[ 1 ] != 0 || ( imageType != TARGA_TRUE_COLOR && imageType != TARGA_TRUE_COLOR_RLE ) )
		return FALSE;
	if( data[ 16 ] != TARGA_BITS_PER_PIXEL || width < artW || height < artH )
		return FALSE;
	const Bool topOrigin = ( data[ 17 ] & TARGA_TOP_ORIGIN ) != 0;

	mask.assign( artW * artH, 0 );
	Int cursor = TARGA_HEADER_SIZE + data[ 0 ];
	const Int pixelCount = width * height;
	Int pixel = 0;
	UnsignedByte alpha = 0;
	while( pixel < pixelCount )
	{
		Int run = 1;
		Bool repeated = FALSE;
		if( imageType == TARGA_TRUE_COLOR_RLE )
		{
			if( cursor >= length )
				return FALSE;
			const UnsignedByte packet = data[ cursor++ ];
			repeated = ( packet & TARGA_RLE_REPEAT ) != 0;
			run = ( packet & TARGA_RLE_COUNT ) + 1;
		}

		for( Int i = 0; i < run && pixel < pixelCount; i++, pixel++ )
		{
			if( repeated == FALSE || i == 0 )
			{
				if( cursor + TARGA_BYTES_PER_PIXEL > length )
					return FALSE;
				alpha = data[ cursor + TARGA_ALPHA_OFFSET ];
				cursor += TARGA_BYTES_PER_PIXEL;
			}

			const Int x = pixel % width;
			const Int fileRow = pixel / width;
			const Int y = topOrigin ? fileRow : height - 1 - fileRow;
			if( x < artW && y < artH )
				mask[ y * artW + x ] = alpha >= PLATE_SOLID_ALPHA;
		}
	}
	return TRUE;
}

//
// A plate's mask is read off its targa the first time a click lands on one of its panes, and kept for
// the session.  A targa that does not read leaves the mask empty, and an empty mask counts as solid
// everywhere, so that pane goes back to catching every click over its rectangle.
//
typedef std::map< const ControlBarPlate *, std::vector<UnsignedByte> > ControlBarPlateMaskMap;
static ControlBarPlateMaskMap thePlateMasks;

static const std::vector<UnsignedByte> &plateMask( const ControlBarPlate *plate )
{
	ControlBarPlateMaskMap::iterator it = thePlateMasks.find( plate );
	if( it != thePlateMasks.end() )
		return it->second;

	std::vector<UnsignedByte> &mask = thePlateMasks[ plate ];
	AsciiString path;
	path.format( "Art\\Textures\\%s", plate->filename );
	File *file = TheFileSystem ? TheFileSystem->openFile( path.str(), File::READ | File::BINARY ) : NULL;
	if( file == NULL )
	{
		DEBUG_LOG(( "CONTROLBAR PLATE MASK %s did not open, its panes catch every click\n", path.str() ));
		return mask;
	}

	const Int length = file->size();
	char *bytes = file->readEntireAndClose();
	if( ControlBarPlateMaskFromTarga( (const UnsignedByte *)bytes, length, plate->artW, plate->artH, mask ) == FALSE )
	{
		DEBUG_LOG(( "CONTROLBAR PLATE MASK %s is not a 32-bit targa of at least %dx%d, its panes catch every click\n",
								path.str(), plate->artW, plate->artH ));
		mask.clear();
	}
	delete [] bytes;
	return mask;
}


//-------------------------------------------------------------------------------------------------
void ControlBar::triggerRadarAttackGlow( void )
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	if( m_radarAttackGlowWindow == NULL )
		return;
	m_remainingRadarAttackGlowFrames = ConvertRetailFrames( 150 );
	m_radarAttackGlowWindow->winEnable( FALSE );
}

//-------------------------------------------------------------------------------------------------
Bool ControlBar::letsClickThrough( GameWindow *window, Int x, Int y )
{
	GameWindow *frame = window->winGetParent();
	if( frame == NULL || m_controlBarSchemeManager == NULL || TheDisplay == NULL )
		return FALSE;
	if( frame->winGetWindowId() != (Int)TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ControlBarParent" ) )
		return FALSE;

	const char *shortName = shortWindowName( window );

	// HUD Edit Mode's Hide Bar Art: with the painting gone, the input panes over it and the grid's field
	// hold nothing but the windows inside them, and the battlefield is clicked through the rest
	if( shortName[ 0 ] == 0 || strcmp( shortName, "CenterBackground" ) == 0
			|| strncmp( shortName, "ControlBarProBlockInput", 23 ) == 0 )
	{
		ControlBarPanelPlacementMap::const_iterator it = theControlBarPlacement.find( window );
		if( it != theControlBarPlacement.end() && it->second.known && HudLayout_hidesArt( HUD_ELEMENT_MINIMAP + it->second.panel ) )
			return window->winPointInChild( x, y, TRUE ) == window;
	}

	if( shortName[ 0 ] != 0 && strcmp( shortName, "CenterBackground" ) != 0 )
		return FALSE;

	// a command button or anything else inside the pane is its own window and keeps its click
	if( window->winPointInChild( x, y, TRUE ) != window )
		return FALSE;

	// the plates are drawn from design rectangles and travel with the frame, the same
	// arithmetic W3DCommandBarBackgroundDraw paints them with
	ICoord2D now;
	frame->winGetScreenPosition( &now.x, &now.y );
	for( Int p = 0; p < CB_PANEL_COUNT; p++ )
	{
		const ControlBarPlate *plate = ControlBarPlateForSide( m_controlBarSchemeManager->getCurrentSide(), p );
		if( plate == NULL )
			plate = ControlBarPlateForSide( m_controlBarSchemeManager->getCurrentArtTwinSide(), p );
		IRegion2D rect;
		if( plate == NULL ||
				ControlBarPanelDesignToScreen( p, &plate->design, TheDisplay->getWidth(), TheDisplay->getHeight(), &rect ) == FALSE )
			continue;

		const Int left = rect.lo.x + now.x - m_panelOrigin.x;
		const Int top = rect.lo.y + now.y - m_panelOrigin.y;
		const Int width = rect.width();
		const Int height = rect.height();
		if( width <= 0 || height <= 0 || x < left || y < top || x >= left + width || y >= top + height )
			continue;

		const std::vector<UnsignedByte> &mask = plateMask( plate );
		if( mask.empty() )
			return FALSE;
		const Int texelX = ( x - left ) * plate->artW / width;
		const Int texelY = ( y - top ) * plate->artH / height;
		if( mask[ texelY * plate->artW + texelX ] )
			return FALSE;
	}
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** Place 'win' and everything under it inside 'panel'.  Positions are relative to the parent, so
	* both the parent's old and new screen origins travel down the recursion: the old one to work out
	* where the window was, the new one to say where to put it. */
//-------------------------------------------------------------------------------------------------
void ControlBar::placeInPanel( GameWindow *win, Int panel,
															 Int oldParentX, Int oldParentY,
															 Int newParentX, Int newParentY,
															 Int shiftX, Int shiftY )
{
	const Real dispW = (Real)TheDisplay->getWidth();
	const Real dispH = (Real)TheDisplay->getHeight();
	const Real loadScaleX = dispW / CONTROL_BAR_DESIGN_W;
	const Real loadScaleY = dispH / CONTROL_BAR_DESIGN_H;
	const Real s = ControlBarUniformScale();
	Real sx, sy, originX;
	ControlBarHudPieceTransform( panel, dispW, dispH, &sx, &sy, &originX );

	ICoord2D rel, size;
	win->winGetPosition( &rel.x, &rel.y );
	win->winGetSize( &size.x, &size.y );

	ControlBarPanelPlacement &place = theControlBarPlacement[ win ];
	const Int oldX = oldParentX + rel.x;
	const Int oldY = oldParentY + rel.y;

	if( place.known == FALSE || oldX != place.placedX || oldY != place.placedY ||
			size.x != place.placedW || size.y != place.placedH )
	{
		// first sight of this window, or somebody else has moved it in the loader's stretched space
		place.designX = oldX / loadScaleX;
		place.designY = oldY / loadScaleY;
		place.designW = size.x / loadScaleX;
		place.designH = size.y / loadScaleY;
	}

	const char *shortName = shortWindowName( win );

	Int newX = REAL_TO_INT_FLOOR( originX + place.designX * sx );
	Int newY = REAL_TO_INT_FLOOR( dispH - ( CONTROL_BAR_DESIGN_H - place.designY ) * sy );
	Int newW = REAL_TO_INT_CEIL( place.designW * sx );
	Int newH = REAL_TO_INT_CEIL( place.designH * sy );

	//
	// A plate is its side's own painting rather than a cut of the shipped one, so where it draws the
	// money box and the grid field is the plate's business and not ControlBarScheme.ini's.  Where
	// the two disagree the plate says by how much and the windows follow the art: the readout drops
	// into its box, and everything CenterBackground holds - the command grid, the beacon pane, the
	// observer panes - slides across into the field.  See ControlBarPlate.
	//
	const ControlBarPlate *plate = NULL;
	if( m_controlBarSchemeManager )
	{
		plate = ControlBarPlateForSide( m_controlBarSchemeManager->getCurrentSide(), panel );
		if( plate == NULL )
			plate = ControlBarPlateForSide( m_controlBarSchemeManager->getCurrentArtTwinSide(), panel );
	}

	newX += shiftX;
	newY += shiftY;
	if( plate && strcmp( shortName, "MoneyDisplay" ) == 0 )
		newY += REAL_TO_INT_FLOOR( plate->readoutShiftY * s );
	if( plate && strcmp( shortName, "PowerWindow" ) == 0 )
		newY += REAL_TO_INT_FLOOR( plate->powerShiftY * s );

	// the grid shift starts at CenterBackground and is inherited by everything under it
	Int childShiftX = shiftX, childShiftY = shiftY;
	if( strcmp( shortName, "CenterBackground" ) == 0 )
	{
		childShiftX = plate ? REAL_TO_INT_FLOOR( plate->gridShiftX * s ) : 0;
		childShiftY = 0;
	}
	//
	// (2026-12-01) A bar style may stand what the command bar's field holds - the command grid
	// and the panes in its place (beacon, construction, timer) - and what the selection screen holds - the
	// portrait and upgrade cells, a multi-selection's tiles, the logo, the production queue - elsewhere on
	// its painting than ControlBar.wnd puts them (CommandGridShift, SelectionShift), so they sit in its own
	// field and screen.  Each window named here moves once, with all it holds, and before the player's
	// carry below, so it scales with its piece.
	//
	{
		static const char *const gridWindows[] = { "CommandWindow", "BeaconWindow", "UnderConstructionWindow", "OCLTimerWindow", NULL };
		static const char *const selectionWindows[] = { "RightHUD", "WinUnitSelected", "ProductionQueueWindow", "GeneralsExp", "ExpBarForeground", NULL };
		const char *const *named[ 2 ] = { gridWindows, selectionWindows };
		for( Int set = 0; set < 2; set++ )
		{
			Bool mine = FALSE;
			for( Int n = 0; named[ set ][ n ] != NULL && !mine; n++ )
				mine = strcmp( shortName, named[ set ][ n ] ) == 0;
			if( !mine )
				continue;
			// a window of the same set above it has moved it already
			for( GameWindow *up = win->winGetParent(); up != NULL && mine; up = up->winGetParent() )
				for( Int n = 0; named[ set ][ n ] != NULL; n++ )
					if( strcmp( shortWindowName( up ), named[ set ][ n ] ) == 0 )
						mine = FALSE;
			Real moveX = 0.0f, moveY = 0.0f;
			if( !mine || m_controlBarSchemeManager == NULL
					|| !( set == 0 ? m_controlBarSchemeManager->commandGridShift( &moveX, &moveY )
												 : m_controlBarSchemeManager->selectionShift( &moveX, &moveY ) ) )
				continue;
			const Int dx = REAL_TO_INT_FLOOR( moveX * sx + ( moveX < 0.0f ? -0.5f : 0.5f ) );
			const Int dy = REAL_TO_INT_FLOOR( moveY * sy + ( moveY < 0.0f ? -0.5f : 0.5f ) );
			newX += dx;
			newY += dy;
			childShiftX += dx;
			childShiftY += dy;
		}
	}

	//
	// HUD Edit Mode: the panel where the player has put it and at his size.  Everything in it goes by
	// the same carry - children are placed from their own authored rectangles, not from the parent's
	// - and its lettering goes up and down with it: the font is its own at 100%, sized here.
	//
	const HudCarry carry = HudLayout_carry( HUD_ELEMENT_MINIMAP + panel, dispW * thePanelAnchorFraction[ panel ], dispH );
	if( !carry.isIdentity() )
	{
		const Int x0 = carry.toX( (Real)newX ), y0 = carry.toY( (Real)newY );
		const Int x1 = carry.toX( (Real)( newX + newW ) ), y1 = carry.toY( (Real)( newY + newH ) );
		newX = x0;
		newY = y0;
		newW = x1 - x0;
		newH = y1 - y0;
	}
	GameFont *font = win->winGetFont();
	if( font != NULL )
	{
		if( place.appliedFont == NULL || font != place.appliedFont )
			place.baseFont = font;		// first sight, or somebody has set a font since
		GameFont *sized = HudLayout_font( place.baseFont, carry.k );
		if( sized != NULL && sized != font )
			win->winSetFont( sized );
		place.appliedFont = sized;
	}

	win->winSetPosition( newX - newParentX, newY - newParentY );
	win->winSetSize( newW, newH );

	place.known = TRUE;
	place.panel = panel;
	place.placedX = newX;
	place.placedY = newY;
	place.placedW = newW;
	place.placedH = newH;

	for( GameWindow *child = win->winGetChild(); child; child = child->winGetNext() )
		placeInPanel( child, panel, oldX, oldY, newX, newY, childShiftX, childShiftY );

}  // end placeInPanel

//-------------------------------------------------------------------------------------------------
/** A window moved without its place moving was read by the next layoutPanels as moved by somebody
	* else, in the loader's stretched space, and its size taken back through the loader's scale: the
	* command grid, lowered to the bottom edge, came out three quarters as wide after a watcher's
	* selection rebuilt the bar.  The children keep their own places, since they stay where they
	* stood on screen. */
//-------------------------------------------------------------------------------------------------
void ControlBar::placeWindowAt( GameWindow *window, const IRegion2D &rect )
{
	// a layout without the named window (a modded ControlBar.wnd, a panel not built yet) hands in null
	if( window == nullptr )
		return;
	ICoord2D screen, size;
	window->winGetScreenPosition( &screen.x, &screen.y );
	window->winGetSize( &size.x, &size.y );
	const Int dx = rect.lo.x - screen.x;
	const Int dy = rect.lo.y - screen.y;
	const Int width = rect.hi.x - rect.lo.x;
	const Int height = rect.hi.y - rect.lo.y;
	if( dx == 0 && dy == 0 && size.x == width && size.y == height )
		return;

	Int x = 0, y = 0;
	window->winGetPosition( &x, &y );
	window->winSetPosition( x + dx, y + dy );
	window->winSetSize( width, height );
	for( GameWindow *child = window->winGetChild(); child; child = child->winGetNext() )
	{
		child->winGetPosition( &x, &y );
		child->winSetPosition( x - dx, y - dy );
	}

	// a window made in code, a multi-selection's cell, has no place until the next layoutPanels
	// gives it one, and that one reads it as first seen whatever is written here
	ControlBarPanelPlacement &place = theControlBarPlacement[ window ];
	place.placedX += dx;
	place.placedY += dy;
	place.placedW = width;
	place.placedH = height;
}

//-------------------------------------------------------------------------------------------------
/** Where the command bar's windows actually are, for -uidrill to write down.
	*
	* The frame's own position is not the measurement: when the bar drifted, the frame held still and
	* the money readout, the toolbar column and the general's tabs climbed out of it one rebuild at a
	* time.  So this is the top edge of the highest visible thing the bar owns, which is a single
	* number that stays put on a bar that stays put.  MoneyDisplay is named as well because it is the
	* one that moved first and furthest. */
//-------------------------------------------------------------------------------------------------
static void controlBarHighestTop( GameWindow *win, Int *topOut, Int *moneyOut )
{
	for( GameWindow *child = win->winGetChild(); child; child = child->winGetNext() )
	{
		if( !child->winIsHidden() )
		{
			Int sx, sy;
			child->winGetScreenPosition( &sx, &sy );
			if( sy < *topOut )
				*topOut = sy;
			if( strcmp( shortWindowName( child ), "MoneyDisplay" ) == 0 )
				*moneyOut = sy;
		}
		controlBarHighestTop( child, topOut, moneyOut );
	}
}

/** The first command button on the bar that has a CommandButton behind it - the thing a player's
	* pointer lands on, and the only kind of window the build tooltip is populated from. */
static GameWindow *controlBarFirstCommandButton( GameWindow *win )
{
	for( GameWindow *child = win->winGetChild(); child; child = child->winGetNext() )
	{
		if( BitTest( child->winGetStyle(), GWS_PUSH_BUTTON ) && GadgetButtonGetData( child ) != NULL )
			return child;
		GameWindow *found = controlBarFirstCommandButton( child );
		if( found )
			return found;
	}
	return NULL;
}

void ControlBar_logPlacement( const char *tag, Int frame )
{
	if( TheControlBar == NULL || TheDisplay == NULL )
		return;

	Int top = TheDisplay->getHeight();
	Int money = -1;
	TheControlBar->forEachPlacedWindow( &top, &money );

	Int markX, markY;
	TheControlBar->getBackgroundMarkerPos( &markX, &markY );
	const ICoord2D *origin = TheControlBar->getPanelOrigin();

	/* Both halves of the shift, because only their difference moves anything: the marker position
		 recorded when the bar was built, and where that same window is on screen right now. */
	Int liveX = -1, liveY = -1;
	GameWindow *markerWin = TheWindowManager->winGetWindowFromId(
		NULL, TheNameKeyGenerator->nameToKey( AsciiString( "ControlBar.wnd:BackgroundMarker" ) ) );
	if( markerWin )
		markerWin->winGetScreenPosition( &liveX, &liveY );

	/* The other half of the complaint was tooltips off the screen, so put a real one up - the same
		 call hovering a build button makes - and write down the rectangle it landed in.  The popup
		 stands on the radar's frame, so it goes wherever the drift takes the radar.  Kept because it
		 is the only thing that says where it landed. */
	Int tipX = -1, tipY = -1, tipW = 0, tipH = 0;
	GameWindow *master = TheControlBar->getMasterParent();
	GameWindow *button = master ? controlBarFirstCommandButton( master ) : NULL;
	if( button )
	{
		TheControlBar->populateBuildTooltipLayout( (const CommandButton *)GadgetButtonGetData( button ) );
		WindowLayout *tip = TheControlBar->getBuildTooltipLayout();
		GameWindow *tipWin = tip ? tip->getFirstWindow() : NULL;
		if( tipWin )
		{
			tipWin->winGetScreenPosition( &tipX, &tipY );
			tipWin->winGetSize( &tipW, &tipH );
		}
		if( tip )
			tip->hide( TRUE );
	}

	// what the bar shows against what is selected: an empty selection showing a command set is a
	// builder standing in, which only Reforged has
	DEBUG_LOG(("UIDRILL: frame %d %s top %d money %d origin (%d,%d) marker (%d,%d) live (%d,%d) tip (%d,%d %dx%d) screen %dx%d selected %d context %d\n",
		frame, tag, top, money, origin->x, origin->y, markX, markY, liveX, liveY,
		tipX, tipY, tipW, tipH,
		TheDisplay->getWidth(), TheDisplay->getHeight(),
		TheInGameUI ? TheInGameUI->getSelectCount() : -1, (Int)TheControlBar->getCurrentContext()));
}

void ControlBar::forEachPlacedWindow( Int *topOut, Int *moneyOut )
{
	GameWindow *parent = m_contextParent[ CP_MASTER ];
	if( parent == NULL )
		return;
	controlBarHighestTop( parent, topOut, moneyOut );
}

//-------------------------------------------------------------------------------------------------
/** Re-anchor the control bar as three panels at one uniform scale. */
//-------------------------------------------------------------------------------------------------
void ControlBar::layoutPanels( void )
{
	GameWindow *parent = m_contextParent[ CP_MASTER ];
	if( parent == NULL || TheDisplay == NULL )
		return;

	const Real dispW = (Real)TheDisplay->getWidth();
	const Real dispH = (Real)TheDisplay->getHeight();

	// what the .wnd loader already multiplied every x coordinate by, so we can divide it back out
	const Real loadScaleX = dispW / CONTROL_BAR_DESIGN_W;

	Int p;
	for( p = 0; p < CB_PANEL_COUNT; p++ )
		ControlBarPanelDesignToScreen( p, &thePanelDesignRect[ p ],
																	 TheDisplay->getWidth(), TheDisplay->getHeight(),
																	 &m_panelRect[ p ] );

	// the children's positions are relative to the frame, so grab where it is before moving it
	ICoord2D barOrigin;
	parent->winGetScreenPosition( &barOrigin.x, &barOrigin.y );

	// the frame itself stays full width - it draws nothing and passes input through
	Real sx, sy, originX;
	ControlBarHudPieceTransform( CB_PANEL_LEFT, dispW, dispH, &sx, &sy, &originX );		// the same height for every piece
	//
	// HUD Edit Mode: a panel moved up, or grown, takes the frame's top with it, so everything the panel
	// holds is still inside the frame a click finds it through.  The frame draws nothing and passes
	// every click it does not hold on to the world, and the big windows in it take no input.
	//
	const Int defaultTop =
		REAL_TO_INT_FLOOR( dispH - ( CONTROL_BAR_DESIGN_H - CONTROL_BAR_DESIGN_TOP ) * sy );
	Int parentTop = defaultTop;
	for( p = 0; p < CB_PANEL_COUNT; p++ )
	{
		const HudCarry carry = HudLayout_carry( HUD_ELEMENT_MINIMAP + p, dispW * thePanelAnchorFraction[ p ], dispH );
		parentTop = MIN( parentTop, carry.toY( (Real)defaultTop ) );
	}
	parentTop = MAX( 0, parentTop );
	parent->winSetPosition( 0, parentTop );
	parent->winSetSize( REAL_TO_INT_CEIL( dispW ), REAL_TO_INT_CEIL( dispH ) - parentTop );

	// A click that passes a transparent part of a plate lands on the frame, and a unit under it can
	// only be picked if the frame says it can be seen through; see letsClickThrough.
	parent->winSetStatus( WIN_STATUS_SEE_THRU );

	// the plates are drawn from design rectangles rather than from a window, so they need to be told
	// where the frame they belong to started out - see getPanelOrigin
	m_panelOrigin.x = 0;
	m_panelOrigin.y = parentTop;

	for( GameWindow *child = parent->winGetChild(); child; child = child->winGetNext() )
	{
		//
		// A window we placed and nobody has moved since goes by where it was authored, which the cache
		// holds.  One somebody has moved goes by where it is now: the windows ControlBarScheme::init
		// puts at its UL/LR are authored at 0,0 and were first seen there, before the scheme ran.
		//
		ICoord2D rel, size;
		child->winGetPosition( &rel.x, &rel.y );
		child->winGetSize( &size.x, &size.y );
		const Int liveX = barOrigin.x + rel.x;
		const Int liveY = barOrigin.y + rel.y;
		ControlBarPanelPlacementMap::const_iterator it = theControlBarPlacement.find( child );
		Real designCenterX = ( liveX + size.x * 0.5f ) / loadScaleX;
		if( it != theControlBarPlacement.end() && it->second.known &&
				liveX == it->second.placedX && liveY == it->second.placedY &&
				size.x == it->second.placedW && size.y == it->second.placedH )
			designCenterX = it->second.designX + it->second.designW * 0.5f;

		placeInPanel( child, panelForWindow( shortWindowName( child ), designCenterX ),
									barOrigin.x, barOrigin.y, 0, parentTop );	}

	fitRadarToMap( TRUE );

	// the stages put the frame back here, and the minimise drops it from here (setLowControlBarConfig)
	m_defaultControlBarPosition.x = 0;
	m_defaultControlBarPosition.y = parentTop;

}  // end layoutPanels

/// where layoutPanels puts the frame's top with every panel where it always was
static Int controlBarDefaultTop( void )
{
	Real sx, sy, originX;
	ControlBarHudPieceTransform( ControlBar::CB_PANEL_LEFT, (Real)TheDisplay->getWidth(), (Real)TheDisplay->getHeight(), &sx, &sy, &originX );
	return REAL_TO_INT_FLOOR( TheDisplay->getHeight() - ( CONTROL_BAR_DESIGN_H - CONTROL_BAR_DESIGN_TOP ) * sy );
}

//-------------------------------------------------------------------------------------------------
void ControlBar::relayoutForHud( void )
{
	GameWindow *frame = m_contextParent[ CP_MASTER ];
	if( frame != NULL && TheDisplay != NULL )
	{
		// a bar minimised or sliding in stays as far from its place as it was; laid out from its place,
		// so layoutPanels reads every window where it left it
		ICoord2D now;
		frame->winGetScreenPosition( &now.x, &now.y );
		const Int slideX = now.x - m_panelOrigin.x, slideY = now.y - m_panelOrigin.y;
		if( slideX != 0 || slideY != 0 )
			frame->winSetPosition( m_panelOrigin.x, m_panelOrigin.y );
		layoutPanels();
		if( slideX != 0 || slideY != 0 )
			frame->winSetPosition( m_panelOrigin.x + slideX, m_panelOrigin.y + slideY );
	}
	if( m_specialPowerShortcutParent != NULL )
	{
		m_trayFramePlaced = FALSE;
		arrangeSpecialPowerShortcutGrid();
	}
	// (2026-12-05) the General's Promotions window, where the player has put it (moved only when that changed)
	placePurchaseScienceForHud();
}

//-------------------------------------------------------------------------------------------------
Bool ControlBar::getGeneralPowersBox( IRegion2D *box )
{
	if( m_specialPowerShortcutParent == NULL || m_controlBarSchemeManager == NULL || TheDisplay == NULL || box == NULL )
		return FALSE;
	const Image *const *tray = m_controlBarSchemeManager->getPowerTray();
	if( tray == NULL )
		return FALSE;
	ICoord2D origin, cell;
	Int left, top, foot, bottom;
	powerTrayMetrics( tray, &origin, &cell, &left, &top, &foot, &bottom );
	const HudCarry carry = HudLayout_carry( HUD_ELEMENT_GENERAL_POWERS, (Real)TheDisplay->getWidth(), (Real)bottom );
	box->lo.x = carry.toX( (Real)origin.x );
	box->lo.y = carry.toY( (Real)origin.y );
	box->hi.x = carry.toX( (Real)TheDisplay->getWidth() );
	box->hi.y = carry.toY( (Real)bottom );
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** The bar's pieces for HUD Edit Mode: each panel boxed round what it shows, the windows it holds
	* that are on screen (the input panes are the painting's own outline), as far as the bar has slid;
	* the whole panel where it holds nothing on screen.  The powers tray is its tallest tray. */
//-------------------------------------------------------------------------------------------------
static Bool hudPieceWindow( GameWindow *win )
{
	if( win->winIsHidden() )
		return FALSE;
	ICoord2D size;
	win->winGetSize( &size.x, &size.y );
	if( size.x <= 0 || size.y <= 0 )
		return FALSE;
	// the full-screen windows the layout carries for EA's sake, which draw nothing of the bar's
	const char *name = shortWindowName( win );
	return strcmp( name, "Munkee" ) != 0 && strcmp( name, "BackgroundMarker" ) != 0
		&& strcmp( name, "ForegroundMarker" ) != 0 && strcmp( name, "OnTopDraw" ) != 0;
}

/// (2026-12-05) where drawGlassPower last drew the command bar's power figures in glass - their backing's box, drawn
/// or not - and when (theHudReportClock)
static IRegion2D theGlassPowerFigures;
static UnsignedInt theGlassPowerFiguresAt = 0;

Bool HudGlass_powerFiguresBox( IRegion2D *box )
{
	if( theGlassPowerFiguresAt == 0 || theHudReportClock - theGlassPowerFiguresAt > 3 || HudGlass_look( HUD_ELEMENT_COMMAND_BAR ) < 0 )
		return FALSE;
	if( box != NULL )
		*box = theGlassPowerFigures;
	return TRUE;
}

void ControlBar::reportHudPieces( void )
{
	// (2026-12-05) the General's Promotions window while it is up - Edit Mode puts it up to be placed - whatever the
	// bar's frame is doing
	GameWindow *promotions = m_contextParent[ CP_PURCHASE_SCIENCE ];
	if( promotions != NULL && !promotions->winIsHidden() )
	{
		IRegion2D r;
		promotions->winGetScreenPosition( &r.lo.x, &r.lo.y );
		promotions->winGetSize( &r.hi.x, &r.hi.y );
		r.hi.x += r.lo.x;
		r.hi.y += r.lo.y;
		HudLayout_report( HUD_ELEMENT_PROMOTIONS, r );
	}
	GameWindow *frame = m_contextParent[ CP_MASTER ];
	if( frame == NULL || frame->winIsHidden() || TheDisplay == NULL )
		return;
	ICoord2D now;
	frame->winGetScreenPosition( &now.x, &now.y );
	IRegion2D box[ CB_PANEL_COUNT ];
	Bool any[ CB_PANEL_COUNT ] = { FALSE, FALSE, FALSE };
	for( GameWindow *child = frame->winGetChild(); child; child = child->winGetNext() )
	{
		ControlBarPanelPlacementMap::const_iterator it = theControlBarPlacement.find( child );
		if( it == theControlBarPlacement.end() || !it->second.known || !hudPieceWindow( child ) )
			continue;
		const Int p = it->second.panel;
		if( p < 0 || p >= CB_PANEL_COUNT )
			continue;
		IRegion2D r;
		child->winGetScreenPosition( &r.lo.x, &r.lo.y );
		child->winGetSize( &r.hi.x, &r.hi.y );
		r.hi.x += r.lo.x;
		r.hi.y += r.lo.y;
		if( !any[ p ] )
			box[ p ] = r;
		else
		{
			box[ p ].lo.x = MIN( box[ p ].lo.x, r.lo.x );
			box[ p ].lo.y = MIN( box[ p ].lo.y, r.lo.y );
			box[ p ].hi.x = MAX( box[ p ].hi.x, r.hi.x );
			box[ p ].hi.y = MAX( box[ p ].hi.y, r.hi.y );
		}
		any[ p ] = TRUE;
	}
	for( Int p = 0; p < CB_PANEL_COUNT; p++ )
	{
		if( !any[ p ] )
		{
			box[ p ] = m_panelRect[ p ];
			box[ p ].lo.x += now.x - m_panelOrigin.x;
			box[ p ].hi.x += now.x - m_panelOrigin.x;
			box[ p ].lo.y += now.y - m_panelOrigin.y;
			box[ p ].hi.y += now.y - m_panelOrigin.y;
		}
		// (2026-12-05) the power figures
		// in glass are the command bar's at any size they are drawn at, so a click on them in Edit Mode picks the Command Bar
		// as a click on the bar does (at 100% they stand inside its windows anyway).  Only Edit Mode and the test pictures ask
		// where the pieces are: a click on them in a game does what it always did
		IRegion2D figures;
		if( p == CB_PANEL_CENTER && HudGlass_powerFiguresBox( &figures ) )
		{
			box[ p ].lo.x = MIN( box[ p ].lo.x, figures.lo.x );
			box[ p ].lo.y = MIN( box[ p ].lo.y, figures.lo.y );
			box[ p ].hi.x = MAX( box[ p ].hi.x, figures.hi.x );
			box[ p ].hi.y = MAX( box[ p ].hi.y, figures.hi.y );
		}
		HudLayout_report( HUD_ELEMENT_MINIMAP + p, box[ p ] );
	}
	IRegion2D powers;
	if( getGeneralPowersBox( &powers ) )
		HudLayout_report( HUD_ELEMENT_GENERAL_POWERS, powers );
}

//-------------------------------------------------------------------------------------------------
/** Hide Bar Art: a panel's painting is not drawn, and each thing it holds that is on screen stands on
	* a faint backing of the Generals menus' blue-grey instead - one round each group of icons (the
	* command grid, the queue, the selection), one round each button or readout standing alone - so the
	* icons still read as a bar and nothing of it reaches out over the battlefield. */
//-------------------------------------------------------------------------------------------------
static Bool hudBackdropBox( GameWindow *win, IRegion2D *box, Bool *any )
{
	if( !hudPieceWindow( win ) )
		return FALSE;
	const char *name = shortWindowName( win );
	if( strncmp( name, "ControlBarProBlockInput", 23 ) == 0 || strncmp( name, "ControlBarProOverlay", 20 ) == 0 )
		return FALSE;
	if( win->winGetChild() != NULL )
	{
		Bool found = FALSE;
		for( GameWindow *child = win->winGetChild(); child; child = child->winGetNext() )
			found = hudBackdropBox( child, box, any ) || found;
		return found;
	}
	IRegion2D r;
	win->winGetScreenPosition( &r.lo.x, &r.lo.y );
	win->winGetSize( &r.hi.x, &r.hi.y );
	r.hi.x += r.lo.x;
	r.hi.y += r.lo.y;
	if( !*any )
		*box = r;
	else
	{
		box->lo.x = MIN( box->lo.x, r.lo.x );
		box->lo.y = MIN( box->lo.y, r.lo.y );
		box->hi.x = MAX( box->hi.x, r.hi.x );
		box->hi.y = MAX( box->hi.y, r.hi.y );
	}
	*any = TRUE;
	return TRUE;
}

void ControlBar::drawHudBackdrops( Int panel )
{
	GameWindow *frame = m_contextParent[ CP_MASTER ];
	if( frame == NULL || TheDisplay == NULL )
		return;
	const Real k = HudLayout_get( HUD_ELEMENT_MINIMAP + panel ).scale;
	const Int pad = MAX( 1, REAL_TO_INT_FLOOR( TheDisplay->getHeight() / 1080.0f * 4.0f * k + 0.5f ) );
	const Color backing = GameMakeColor( 14, 26, 40, 165 );
	const Color edge = GameMakeColor( 70, 110, 150, 120 );
	for( GameWindow *child = frame->winGetChild(); child; child = child->winGetNext() )
	{
		ControlBarPanelPlacementMap::const_iterator it = theControlBarPlacement.find( child );
		if( it == theControlBarPlacement.end() || !it->second.known || it->second.panel != panel )
			continue;
		IRegion2D box;
		Bool any = FALSE;
		if( !hudBackdropBox( child, &box, &any ) || !any )
			continue;
		const Int w = box.hi.x - box.lo.x + 2 * pad, h = box.hi.y - box.lo.y + 2 * pad;
		// nothing the size of the screen: that is no icon
		if( w > TheDisplay->getWidth() / 2 || h > TheDisplay->getHeight() / 2 )
			continue;
		TheDisplay->drawFillRect( box.lo.x - pad, box.lo.y - pad, w, h, backing );
		TheDisplay->drawOpenRect( box.lo.x - pad, box.lo.y - pad, w, h, 1.0f, edge );
	}
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-04) Frosted Glass.  A piece of a glass style (its scheme carries GlassLook) has no painting:
	* it is a slab of glass round everything it holds, found the way Hide Bar Art finds its groups (each window of
	* the piece with what it holds), each group's box grown by a margin and all of them melted into one piece, so
	* the money over the command bar stands up out of it as a crest and the general's buttons over the selection
	* bar as a tab.  The piece's small slide button melts into its edge as a round bump, so it is a round button
	* in the frame wherever Edit Mode slides it along that edge.  Then, sunk into the slab, the wells: the radar's,
	* the command grid's cells, the portrait's and the upgrade cells'; and standing on it, the small buttons as
	* round glass.  The mouse over the piece draws the thin gold line round its edge and changes nothing else.  An
	* alarm's light (the attack lamp, the promotion stars) spreads a little way into the glass round it. */
//-------------------------------------------------------------------------------------------------
Int HudGlass_look( Int element )
{
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	return manager ? manager->pieceGlassLook( element ) : -1;
}

Int HudGlass_chosenLook( void )
{
	hudLayoutLoad();
	return theHudGlassLook;
}

void HudGlass_chooseLook( Int look )
{
	hudLayoutLoad();
	theHudGlassLook = ( look >= 0 && look < GLASS_LOOKS ) ? look : -1;
}

Int HudGlass_pieceOfWindow( GameWindow *win )
{
	if( TheControlBar == NULL || win == NULL )
		return -1;
	// the bar's own windows are remembered by the panel layoutPanels put them in, the frame's children
	for( GameWindow *w = win; w != NULL; w = w->winGetParent() )
	{
		ControlBarPanelPlacementMap::const_iterator it = theControlBarPlacement.find( w );
		if( it != theControlBarPlacement.end() && it->second.known )
			return HUD_ELEMENT_MINIMAP + it->second.panel;
	}
	return -1;
}

Bool HudGlass_isOn( void )
{
	return HudGlass_look( HUD_ELEMENT_COMMAND_BAR ) >= 0;
}

Int HudGlass_menuLook( void )
{
	return HudGlass_look( HUD_ELEMENT_COMMAND_BAR );
}

Int HudGlass_edgeBending( void )
{
	hudLayoutLoad();
	return theHudGlassBending;
}

void HudGlass_setEdgeBending( Int bending )
{
	hudLayoutLoad();
	theHudGlassBending = ( bending >= 0 && bending < GLASS_BENDINGS ) ? bending : GLASS_BENDING_NORMAL;
	GlassLook_setBending( theHudGlassBending );
}

Int HudGlass_darkLayer( void )
{
	hudLayoutLoad();
	return theHudGlassDarkLayer;
}

void HudGlass_setDarkLayer( Int percent )
{
	hudLayoutLoad();
	theHudGlassDarkLayer = hudGlassShare( percent );
	GlassLook_setDarkLayer( theHudGlassDarkLayer );
}

Int HudGlass_frost( void )
{
	hudLayoutLoad();
	return theHudGlassFrost;
}

void HudGlass_setFrost( Int percent )
{
	hudLayoutLoad();
	theHudGlassFrost = hudGlassShare( percent );
	GlassLook_setFrost( theHudGlassFrost );
}

/// (2026-12-05 G10c) how far in from the
/// glass's edge the dark layer and the
/// frost start, 0-100 % of the rounded
/// edge's width; the glass keeps each shape's middle, so 100 is the frame's own most
Int HudGlass_darkEdge( void )
{
	hudLayoutLoad();
	return theHudGlassDarkEdge;
}

void HudGlass_setDarkEdge( Int percent )
{
	hudLayoutLoad();
	theHudGlassDarkEdge = hudGlassShare( percent );
	GlassLook_setDarkEdge( theHudGlassDarkEdge );
}

Int HudGlass_frostEdge( void )
{
	hudLayoutLoad();
	return theHudGlassFrostEdge;
}

void HudGlass_setFrostEdge( Int percent )
{
	hudLayoutLoad();
	theHudGlassFrostEdge = hudGlassShare( percent );
	GlassLook_setFrostEdge( theHudGlassFrostEdge );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-04 G4) A glass bar's own glass colour.  Every look's glass can
	* be given another colour: the tinted layer at the back takes it, and it
	* fades out from there toward the bar's edges.  The look's tinted layer
	* on the bar's slab takes the colour - the dark layer of the dark looks,
	* the pale one of Light - as strong as that layer is there (the look's own tint, and the Dark layer setting), full in the
	* bar's middle and fading back to the look's own tint toward its edges (W3DGlass.cpp); the edge, its bend and light, the
	* shadow and the frost stay the look's.  Each bar its own, set in its Edit Mode window; none is the look as it was. */
//-------------------------------------------------------------------------------------------------
/// (2026-12-11 G29) a piece painted in a style whose art takes a colour of its own (the Competitive Edition's)
static Bool hudPaintTakesColour( Int element )
{
	return TheControlBar != NULL && TheControlBar->getControlBarSchemeManager() != NULL
		&& TheControlBar->getControlBarSchemeManager()->pieceTakesColour( element );
}

Bool HudGlass_hasColour( Int element )
{
	// (G29) and the Competitive Edition's
	// painted pieces, the same colour
	return hudGlassColourPiece( element ) && ( HudGlass_look( element ) >= 0 || hudPaintTakesColour( element ) );
}

Int HudGlass_colour( Int element )
{
	hudLayoutLoad();
	return hudGlassColourPiece( element ) ? theHudGlassColour[ element ].rgb : -1;
}

void HudGlass_setColour( Int element, Int rgb )
{
	hudLayoutLoad();
	if( !hudGlassColourPiece( element ) )
		return;
	HudGlassColour &colour = theHudGlassColour[ element ];
	colour.rgb = rgb < 0 ? -1 : ( rgb & 0xFFFFFF );
	colour.hue = -1;		// the picker reads its slides off the colour
	colour.shade = 0.5f;
	if( colour.rgb < 0 )
		DEBUG_LOG(( "FROSTED GLASS: the %ls glass back to its look's own colour\n", HudLayout_label( element ) ));
	else
		DEBUG_LOG(( "FROSTED GLASS: the %ls glass coloured %06X\n", HudLayout_label( element ), colour.rgb ));
}

/// the colour the picker shows: the bar's own, or with none the look's own tint, so a slide starts from what is seen
static void hudGlassShownRgb( Int element, Int *r, Int *g, Int *b )
{
	const Int rgb = HudGlass_colour( element );
	if( rgb >= 0 )
	{
		*r = ( rgb >> 16 ) & 255;
		*g = ( rgb >> 8 ) & 255;
		*b = rgb & 255;
		return;
	}
	// (G29) a painted piece with none: the colour its own art shows
	if( HudGlass_look( element ) < 0 )
	{
		const Int own = TheControlBar != NULL && TheControlBar->getControlBarSchemeManager() != NULL
			? TheControlBar->getControlBarSchemeManager()->pieceOwnRgb( element ) : 0x808080;
		*r = ( own >> 16 ) & 255;
		*g = ( own >> 8 ) & 255;
		*b = own & 255;
		return;
	}
	GlassLook look;
	GlassLook_get( HudGlass_look( element ), GLASS_SLAB, &look );
	*r = REAL_TO_INT_FLOOR( look.tint[ 0 ] * 255.0f + 0.5f );
	*g = REAL_TO_INT_FLOOR( look.tint[ 1 ] * 255.0f + 0.5f );
	*b = REAL_TO_INT_FLOOR( look.tint[ 2 ] * 255.0f + 0.5f );
}

/// ...as the two slides take it: kept as they were set, else read off the colour
static void hudGlassPicker( Int element, Int *hue, Real *shade )
{
	hudLayoutLoad();
	if( hudGlassColourPiece( element ) && theHudGlassColour[ element ].rgb >= 0 && theHudGlassColour[ element ].hue >= 0 )
	{
		*hue = theHudGlassColour[ element ].hue;
		*shade = theHudGlassColour[ element ].shade;
		return;
	}
	Int r, g, b;
	hudGlassShownRgb( element, &r, &g, &b );
	hudRgbHueShade( r, g, b, hue, shade );
}

Int HudGlass_colourHue( Int element )
{
	Int hue = 0;
	Real shade = 0.5f;
	hudGlassPicker( element, &hue, &shade );
	return hue;
}

Real HudGlass_colourShade( Int element )
{
	Int hue = 0;
	Real shade = 0.5f;
	hudGlassPicker( element, &hue, &shade );
	return shade;
}

void HudGlass_setColourHueShade( Int element, Int hue, Real shade )
{
	hudLayoutLoad();
	if( !hudGlassColourPiece( element ) )
		return;
	hue = ( ( hue % 360 ) + 360 ) % 360;
	shade = hudClampReal( shade, 0.0f, 1.0f );
	Int r, g, b;
	hudHueShadeRgb( hue, shade, &r, &g, &b );
	HudGlassColour &colour = theHudGlassColour[ element ];
	colour.rgb = ( r << 16 ) | ( g << 8 ) | b;
	colour.hue = hue;
	colour.shade = shade;
}

Color HudGlass_colourSwatch( Int element )
{
	Int r, g, b;
	hudGlassShownRgb( element, &r, &g, &b );
	return GameMakeColor( r, g, b, 255 );
}

UnsignedInt HudGlass_panelColour( Int element )
{
	const Int rgb = HudGlass_colour( element );
	return rgb < 0 ? 0u : ( 0xFF000000u | (UnsignedInt)rgb );
}

/// a window and every window over it shown
static Bool glassShown( GameWindow *win )
{
	if( win == NULL )
		return FALSE;
	for( GameWindow *w = win; w != NULL; w = w->winGetParent() )
		if( w->winIsHidden() )
			return FALSE;
	return TRUE;
}

static Bool glassBoxOf( GameWindow *win, IRegion2D *box )
{
	if( !glassShown( win ) )
		return FALSE;
	ICoord2D size;
	win->winGetScreenPosition( &box->lo.x, &box->lo.y );
	win->winGetSize( &size.x, &size.y );
	if( size.x <= 1 || size.y <= 1 )
		return FALSE;
	box->hi.x = box->lo.x + size.x;
	box->hi.y = box->lo.y + size.y;
	return TRUE;
}

static GameWindow *glassNamed( const char *name )
{
	if( TheWindowManager == NULL || TheNameKeyGenerator == NULL )
		return NULL;
	return TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( name ) );
}

extern void ControlBarObserver_reset( void );		///< (G50) ControlBarObserver.cpp

/// (2026-12-04) which of the watcher's player buttons (ControlBar.wnd:ButtonPlayer0 to 7, and since G50 the second
/// column's 8 to 15) a window is, -1 none
enum { HUD_GLASS_OBSERVER_BUTTONS = 16 };
static Int glassObserverButton( GameWindow *window )
{
	static NameKeyType ids[ HUD_GLASS_OBSERVER_BUTTONS ];
	static Bool named = FALSE;
	if( window == NULL || TheNameKeyGenerator == NULL )
		return -1;
	if( !named )
	{
		for( Int i = 0; i < HUD_GLASS_OBSERVER_BUTTONS; i++ )
		{
			AsciiString name;
			name.format( "ControlBar.wnd:ButtonPlayer%d", i );
			ids[ i ] = TheNameKeyGenerator->nameToKey( name );
		}
		named = TRUE;
	}
	const Int id = window->winGetWindowId();
	for( Int i = 0; i < HUD_GLASS_OBSERVER_BUTTONS; i++ )
		if( id == (Int)ids[ i ] )
			return i;
	return -1;
}

static Bool glassInside( const IRegion2D &box, const IRegion2D &area )
{
	const Int cx = ( box.lo.x + box.hi.x ) / 2, cy = ( box.lo.y + box.hi.y ) / 2;
	return cx >= area.lo.x && cx <= area.hi.x && cy >= area.lo.y && cy <= area.hi.y;
}

static Bool glassMouseIn( const IRegion2D &area )
{
	if( TheMouse == NULL || HudEditMode_isOn() )
		return FALSE;
	const MouseIO *io = TheMouse->getMouseStatus();
	return io != NULL && io->pos.x >= area.lo.x && io->pos.x < area.hi.x && io->pos.y >= area.lo.y && io->pos.y < area.hi.y;
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-04, rounds 5 and 6) The pieces in glass, as R6 full screen 2 shows them (lg5.L, drawn at 5120x1440
	* where a unit is 1.667 pixels), laid onto the windows the bar really has: each piece's slab round what it holds,
	* the wells what it holds sits in, its small buttons round glass with their white glyphs, its slide button a round
	* glass button inside the frame.  'u' is a unit at the piece's size (GlassUnit times its Edit Mode scale), 'px' one
	* of the pictures' pixels. */
//-------------------------------------------------------------------------------------------------
struct HudGlassButton
{
	GameWindow *win;
	Real cx, cy, r;
	const char *icon;
};

struct HudGlassGeometry
{
	Real u, px;
	GlassShape slab[ 3 ];
	Int slabs;
	Real melt;
	IRegion2D area;												///< the slab's box: the mouse over it draws the gold line
	IRegion2D well[ 24 ];
	Real wellRadius[ 24 ];
	Int wells;
	HudGlassButton button[ 10 ];
	Int buttons;
	Bool slide;														///< where the piece's slide button stands in the frame
	Real slideX, slideY, slideR;
	Int slideLo, slideHi;									///< the stretch of the top edge it can be slid along
	Bool crest;														///< the command bar: the money crest
	IRegion2D crestBox;
	Bool power;														///< ...and the power bar's well
	IRegion2D powerBox;
	Bool lamp;														///< the minimap: the attack lamp
	IRegion2D lampBox;
	Bool rank;														///< the selection bar: the general's rank bar and its medal
	IRegion2D rankBox;
	Real medalX, medalY, medalR;
	Bool pills;														///< ...and the tab's two pills: the big button, the general's stars
	IRegion2D bigPill, starsPill;
	GameWindow *bigWin, *starsWin;
	// (2026-12-04) the panes that stand where the command grid does, in glass (drawGlassPiece writes them)
	GameWindow *countdown;								///< a building going up: the time it still needs, beside its cancel
	Real countdownX, countdownY;					///< ...where it is written: its left, the middle of its line
	Bool timer;														///< a timer's pane: its bar's well
	IRegion2D timerBox;
	GameWindow *timerBar, *timerWords;		///< ...its bar (its share) and its words
};

static void glassAddShape( HudGlassGeometry *g, Real x0, Real y0, Real x1, Real y1, Real r )
{
	if( g->slabs >= 3 )
		return;
	GlassShape &s = g->slab[ g->slabs++ ];
	s.x0 = x0;
	s.y0 = y0;
	s.x1 = x1;
	s.y1 = y1;
	s.radius = r;
}

static void glassAddWell( HudGlassGeometry *g, const IRegion2D &box, Real r )
{
	if( g->wells >= 24 || box.width() <= 1 || box.height() <= 1 )
		return;
	g->well[ g->wells ] = box;
	g->wellRadius[ g->wells ] = r;
	g->wells++;
}

static void glassAddButton( HudGlassGeometry *g, GameWindow *win, Real cx, Real cy, Real r, const char *icon )
{
	if( g->buttons >= 10 )
		return;
	HudGlassButton &b = g->button[ g->buttons++ ];
	b.win = win;
	b.cx = cx;
	b.cy = cy;
	b.r = r;
	b.icon = icon;
}

/// a window's rectangle on the screen, shown or not
static Bool glassRectOf( GameWindow *win, IRegion2D *box )
{
	if( win == NULL )
		return FALSE;
	ICoord2D size;
	win->winGetScreenPosition( &box->lo.x, &box->lo.y );
	win->winGetSize( &size.x, &size.y );
	if( size.x <= 1 || size.y <= 1 )
		return FALSE;
	box->hi.x = box->lo.x + size.x;
	box->hi.y = box->lo.y + size.y;
	return TRUE;
}

/// the glass under what a piece holds: 14 of the pictures' pixels, less where that would run past the screen's foot
/// (the pictures keep 12 pixels of battlefield under every piece), never under 3; slid down, it follows the piece
static Real glassFoot( Real bottom, Real px )
{
	const Real room = (Real)TheDisplay->getHeight() - 12.0f * px - bottom;
	return MAX( 3.0f * px, MIN( 14.0f * px, room ) );
}

static IRegion2D glassBox( Real x0, Real y0, Real x1, Real y1 )
{
	IRegion2D r;
	r.lo.x = REAL_TO_INT_FLOOR( x0 + 0.5f );
	r.lo.y = REAL_TO_INT_FLOOR( y0 + 0.5f );
	r.hi.x = REAL_TO_INT_FLOOR( x1 + 0.5f );
	r.hi.y = REAL_TO_INT_FLOOR( y1 + 0.5f );
	return r;
}

static Bool isRewindButton( GameWindow *win );		///< (G20) below, with the Rewind button

Bool ControlBar::glassGeometry( Int panel, HudGlassGeometry *g )
{
	memset( g, 0, sizeof( *g ) );
	if( TheDisplay == NULL || panel < CB_PANEL_LEFT || panel > CB_PANEL_RIGHT )
		return FALSE;
	const Int element = HUD_ELEMENT_MINIMAP + panel;
	g->u = GlassUnit( (Real)TheDisplay->getHeight() ) * HudLayout_get( element ).scale;
	g->px = g->u / 1.6667f;
	const Real u = g->u, px = g->px;
	IRegion2D box;

	if( panel == CB_PANEL_LEFT )
	{
		// lg5.L mm: the radar's well, the frame 14 px round it, 46 px over it for the slide button and the lamp
		static const NameKeyType radarID = NAMEKEY( "ControlBar.wnd:LeftHUD" );
		IRegion2D radar;
		if( !glassRectOf( TheWindowManager->winGetWindowFromId( NULL, radarID ), &radar ) )
			return FALSE;
		glassAddWell( g, radar, 18.0f * px );
		glassAddShape( g, radar.lo.x - 14.0f * px, radar.lo.y - 46.0f * px, radar.hi.x + 14.0f * px, radar.hi.y + glassFoot( (Real)radar.hi.y, px ), 32.0f * px );
		g->slide = TRUE;
		g->slideR = 15.0f * px;
		g->slideX = radar.hi.x - 142.0f * px;
		g->slideY = radar.lo.y - 23.0f * px;
		g->lamp = TRUE;
		g->lampBox = glassBox( radar.hi.x - 116.0f * px, g->slideY - 6.0f * px, radar.hi.x - 4.0f * px, g->slideY + 6.0f * px );
		g->slideLo = REAL_TO_INT_FLOOR( radar.lo.x + 4.0f * px );
		g->slideHi = g->lampBox.lo.x - REAL_TO_INT_FLOOR( 8.0f * px );
		// (2026-12-04) the watcher's column of players, and his panel on the player he watches, stand beside the
		// radar: in the glass with it, melted into its slab, and nothing of ControlBar Pro's - its plate, panel, rings and
		// back button - drawn (glassHideFromGlass, drawObserverRow).  Each player's button sits in a well with his lamp
		// beside it, the one watched lit (drawObserverRow); the panel's name and figures sit in wells, its back button is
		// round glass
		GameWindow *list = m_contextParent[ CP_OBSERVER_LIST ];
		if( glassShown( list ) )
		{
			// (G50) the second column's buttons too, and the scroll bar right of them: its track a well, round at both ends,
			// the lit thumb in it its own (ControlBarObserver.cpp, drawObserverScroll)
			static const NameKeyType scrollID = NAMEKEY( "ControlBar.wnd:ObserverListScroll" );
			IRegion2D column;
			Bool anyRow = FALSE;
			for( GameWindow *child = list->winGetChild(); child != NULL; child = child->winGetNext() )
			{
				if( child->winGetWindowId() == (Int)scrollID )
				{
					if( !glassBoxOf( child, &box ) )
						continue;
					glassAddWell( g, box, box.width() * 0.5f );
					if( !anyRow )
						column = box;
					column.lo.x = MIN( column.lo.x, box.lo.x );
					column.lo.y = MIN( column.lo.y, box.lo.y );
					column.hi.x = MAX( column.hi.x, box.hi.x );
					column.hi.y = MAX( column.hi.y, box.hi.y );
					anyRow = TRUE;
					continue;
				}
				if( glassObserverButton( child ) < 0 || !glassBoxOf( child, &box ) )
					continue;
				glassAddWell( g, box, 8.0f * px );
				// the lamp in his colour stands just right of the button (drawObserverRow: to 56 of the button's 45 x 30)
				const Int rowRight = box.lo.x + REAL_TO_INT_CEIL( box.height() * 56.0f / 30.0f );
				if( !anyRow )
					column = box;
				column.lo.x = MIN( column.lo.x, box.lo.x );
				column.lo.y = MIN( column.lo.y, box.lo.y );
				column.hi.x = MAX( column.hi.x, MAX( box.hi.x, rowRight ) );
				column.hi.y = MAX( column.hi.y, box.hi.y );
				anyRow = TRUE;
			}
			if( anyRow )
			{
				glassAddShape( g, column.lo.x - 10.0f * px, column.lo.y - 10.0f * px, column.hi.x + 10.0f * px, column.hi.y + 10.0f * px, 18.0f * px );
				g->melt = 16.0f * px;
			}
		}
		GameWindow *info = m_contextParent[ CP_OBSERVER_INFO ];
		if( glassShown( info ) )
		{
			static const NameKeyType fieldIDs[ 5 ] =
			{
				NAMEKEY( "ControlBar.wnd:StaticTextPlayerName" ), NAMEKEY( "ControlBar.wnd:StaticTextNumberOfBuildings" ),
				NAMEKEY( "ControlBar.wnd:StaticTextNumberOfUnits" ), NAMEKEY( "ControlBar.wnd:StaticTextNumberOfUnitsLost" ),
				NAMEKEY( "ControlBar.wnd:StaticTextNumberOfUnitsKilled" ),
			};
			static const NameKeyType backID = NAMEKEY( "ControlBar.wnd:ButtonCancel" );
			IRegion2D panelBox;
			Bool anyField = FALSE;
			for( GameWindow *child = info->winGetChild(); child != NULL; child = child->winGetNext() )
			{
				const Bool text = BitTest( child->winGetStyle(), GWS_STATIC_TEXT ), back = child->winGetWindowId() == (Int)backID;
				if( ( !text && !back ) || !glassBoxOf( child, &box ) )
					continue;
				if( !anyField )
					panelBox = box;
				panelBox.lo.x = MIN( panelBox.lo.x, box.lo.x );
				panelBox.lo.y = MIN( panelBox.lo.y, box.lo.y );
				panelBox.hi.x = MAX( panelBox.hi.x, box.hi.x );
				panelBox.hi.y = MAX( panelBox.hi.y, box.hi.y );
				anyField = TRUE;
				if( back )
					glassAddButton( g, child, ( box.lo.x + box.hi.x ) * 0.5f, ( box.lo.y + box.hi.y ) * 0.5f,
													MIN( box.width(), box.height() ) * 0.5f, "TriLeft" );
				for( Int f = 0; f < 5; f++ )
					if( child->winGetWindowId() == (Int)fieldIDs[ f ] )
						glassAddWell( g, box, 10.0f * px );
			}
			if( anyField )
			{
				glassAddShape( g, panelBox.lo.x - 12.0f * px, panelBox.lo.y - 12.0f * px, panelBox.hi.x + 12.0f * px,
											 panelBox.hi.y + glassFoot( (Real)panelBox.hi.y, px ), 24.0f * px );
				g->melt = 16.0f * px;
			}
		}
	}
	else if( panel == CB_PANEL_CENTER )
	{
		// lg5.L cb: the cells' wells (8 x 2, the eighth column empty), the power bar's well over them, the small
		// buttons down the left, the slab round it all, the money crest standing up out of it
		IRegion2D grid;
		Bool any = FALSE;
		Int columns[ 8 ], rows[ 2 ], nColumns = 0, nRows = 0, cellW = 0, cellH = 0;
		static const NameKeyType commandID = NAMEKEY( "ControlBar.wnd:CommandWindow" );
		GameWindow *commands = TheWindowManager->winGetWindowFromId( NULL, commandID );
		const Bool gridShown = commands != NULL && glassShown( commands );
		for( Int i = 0; i < 14; i++ )
		{
			if( !glassRectOf( m_commandWindows[ i ], &box ) )
				continue;
			if( !any )
				grid = box;
			grid.lo.x = MIN( grid.lo.x, box.lo.x );
			grid.lo.y = MIN( grid.lo.y, box.lo.y );
			grid.hi.x = MAX( grid.hi.x, box.hi.x );
			grid.hi.y = MAX( grid.hi.y, box.hi.y );
			any = TRUE;
			cellW = box.width();
			cellH = box.height();
			Int c = 0;
			while( c < nColumns && columns[ c ] != box.lo.x )
				c++;
			if( c == nColumns && nColumns < 8 )
				columns[ nColumns++ ] = box.lo.x;
			Int r = 0;
			while( r < nRows && rows[ r ] != box.lo.y )
				r++;
			if( r == nRows && nRows < 2 )
				rows[ nRows++ ] = box.lo.y;
		}
		if( !any )
			return FALSE;
		// the eighth column: one more cell to the right at the grid's own pitch, where the idle buttons stand
		Int pitch = cellW + REAL_TO_INT_FLOOR( 8.0f * px );
		for( Int a = 0; a < nColumns; a++ )
			for( Int b = 0; b < nColumns; b++ )
				if( columns[ b ] > columns[ a ] )
					pitch = MIN( pitch, columns[ b ] - columns[ a ] );
		static const NameKeyType idleIDs[ 3 ] =
		{
			NAMEKEY( "ControlBar.wnd:ButtonIdleInfantry" ), NAMEKEY( "ControlBar.wnd:ButtonIdleVehicle" ), NAMEKEY( "ControlBar.wnd:ButtonIdleAircraft" ),
		};
		Bool idleShown = FALSE;
		for( Int i = 0; i < 3; i++ )
			idleShown = idleShown || glassShown( TheWindowManager->winGetWindowFromId( NULL, idleIDs[ i ] ) );
		const Int extraX = grid.hi.x - cellW + pitch;
		IRegion2D whole = grid;
		whole.hi.x = MAX( grid.hi.x, extraX + cellW );
		if( gridShown )
		{
			for( Int i = 0; i < 14; i++ )
				if( glassRectOf( m_commandWindows[ i ], &box ) )
					glassAddWell( g, box, 12.0f * px );
			if( !idleShown )
				for( Int r = 0; r < nRows; r++ )
				{
					IRegion2D cell = glassBox( (Real)extraX, (Real)rows[ r ], (Real)( extraX + cellW ), (Real)( rows[ r ] + cellH ) );
					glassAddWell( g, cell, 12.0f * px );
				}
		}
		// (2026-12-04) the panes that stand where the grid does, in the glass like it (ControlBar
		// Pro's striped panel under them is not drawn, glassHideFromGlass): a building going
		// up - its cancel in a well as a cameo is, the time it still needs written beside it (glassContextWriting); a timer -
		// its sell or rally button in a well, its words on the glass, its bar in a well of its own like the power bar's
		if( glassShown( m_contextParent[ CP_UNDER_CONSTRUCTION ] ) )
		{
			static const NameKeyType cancelID = NAMEKEY( "ControlBar.wnd:ButtonCancelConstruction" );
			static const NameKeyType descID = NAMEKEY( "ControlBar.wnd:UnderConstructionDesc" );
			GameWindow *pane = m_contextParent[ CP_UNDER_CONSTRUCTION ];
			g->countdown = TheWindowManager->winGetWindowFromId( pane, descID );
			IRegion2D desc;
			if( glassBoxOf( TheWindowManager->winGetWindowFromId( pane, cancelID ), &box ) )
			{
				glassAddWell( g, box, 12.0f * px );
				g->countdownX = box.hi.x + 14.0f * px;
				g->countdownY = ( box.lo.y + box.hi.y ) * 0.5f;
			}
			else if( glassBoxOf( g->countdown, &desc ) )
			{
				g->countdownX = (Real)desc.lo.x;
				g->countdownY = ( desc.lo.y + desc.hi.y ) * 0.5f;
			}
			else
				g->countdown = NULL;
		}
		if( glassShown( m_contextParent[ CP_OCL_TIMER ] ) )
		{
			static const NameKeyType sellID = NAMEKEY( "ControlBar.wnd:OCLTimerSellButton" );
			static const NameKeyType barID = NAMEKEY( "ControlBar.wnd:OCLTimerProgressBar" );
			static const NameKeyType wordsID = NAMEKEY( "ControlBar.wnd:OCLTimerStaticText" );
			GameWindow *pane = m_contextParent[ CP_OCL_TIMER ];
			if( glassBoxOf( TheWindowManager->winGetWindowFromId( pane, sellID ), &box ) )
				glassAddWell( g, box, 12.0f * px );
			g->timerWords = TheWindowManager->winGetWindowFromId( pane, wordsID );
			g->timerBar = TheWindowManager->winGetWindowFromId( pane, barID );
			IRegion2D bar;
			if( glassBoxOf( g->timerBar, &bar ) )
			{
				const Real mid = ( bar.lo.y + bar.hi.y ) * 0.5f;
				g->timer = TRUE;
				g->timerBox = glassBox( (Real)bar.lo.x, mid - 5.0f * px, (Real)bar.hi.x, mid + 5.0f * px );
			}
		}
		// the small buttons: round glass on their windows' middles
		static const struct { const char *name; const char *icon; } smalls[] =
		{
			{ "ControlBar.wnd:ButtonOptions", "Options" }, { "ControlBar.wnd:ButtonIdleWorker", "IdleWorker" },
			{ "ControlBar.wnd:ButtonPlaceBeacon", "Beacon" }, { "ControlBar.wnd:PopupCommunicator", "Chat" },
			{ "ControlBar.wnd:ButtonIdleInfantry", "IdleInfantry" }, { "ControlBar.wnd:ButtonIdleVehicle", "IdleVehicle" },
			{ "ControlBar.wnd:ButtonIdleAircraft", "IdleAircraft" },
			{ "ControlBar.wnd:ButtonRewind", "ReplayBack30" },		// (2026-12-11; G20) the Rewind button, over the three
		};
		Real left = (Real)whole.lo.x, bottom = (Real)whole.hi.y, right = (Real)whole.hi.x;
		for( Int i = 0; i < (Int)( sizeof( smalls ) / sizeof( smalls[ 0 ] ) ); i++ )
		{
			GameWindow *win = glassNamed( smalls[ i ].name );
			if( !glassBoxOf( win, &box ) )
				continue;
			// only the ones on this piece
			const Real cx = ( box.lo.x + box.hi.x ) * 0.5f, cy = ( box.lo.y + box.hi.y ) * 0.5f;
			if( cx < whole.lo.x - 260.0f * px || cx > whole.hi.x + 260.0f * px || cy < whole.lo.y - 120.0f * px )
				continue;
			glassAddButton( g, win, cx, cy, 22.0f * px, smalls[ i ].icon );
		}
		// the pictures' 22 pixel round buttons, smaller where the windows stand closer than that allows
		Real radius = 22.0f * px;
		for( Int a = 0; a < g->buttons; a++ )
			for( Int b = a + 1; b < g->buttons; b++ )
			{
				// (G20e) not the Rewind button: it stands where its own rule puts it (updateRewindButton), clear of the
				// others.  Counted in, it stood a few pixels from Options (G20b-d) and shrank every small button to 8 px
				if( isRewindButton( g->button[ a ].win ) || isRewindButton( g->button[ b ].win ) )
					continue;
				const Real dx = g->button[ a ].cx - g->button[ b ].cx, dy = g->button[ a ].cy - g->button[ b ].cy;
				radius = MIN( radius, sqrtf( dx * dx + dy * dy ) * 0.5f - 2.0f * px );
			}
		radius = MAX( 8.0f * px, radius );
		for( Int a = 0; a < g->buttons; a++ )
		{
			HudGlassButton &b = g->button[ a ];
			b.r = radius;
			left = MIN( left, b.cx - radius );
			right = MAX( right, b.cx + radius );
			bottom = MAX( bottom, b.cy + radius );
		}
		// the power bar's well: from the cells' left to short of their right (G4: its figures stand in its middle now,
		// drawGlassPower, and the room right of it is clear glass)
		static const NameKeyType powerID = NAMEKEY( "ControlBar.wnd:PowerWindow" );
		Real powerY = whole.lo.y - 19.0f * px;
		IRegion2D powerWin;
		if( glassBoxOf( TheWindowManager->winGetWindowFromId( NULL, powerID ), &powerWin ) )
			powerY = ( powerWin.lo.y + powerWin.hi.y ) * 0.5f + 4.0f * px;
		g->power = TRUE;
		g->powerBox = glassBox( (Real)whole.lo.x, powerY - 5.0f * px, whole.hi.x - 158.0f * px, powerY + 5.0f * px );
		const Real top = powerY - 5.0f * px - 24.0f * px;
		glassAddShape( g, left - 22.0f * px, top, right + 49.0f * px, bottom + glassFoot( bottom, px ), 34.0f * px );
		// the money crest: as wide as what it says, (2026-12-04) in the exact
		// middle of the slab under it - the readout itself stands left of it, the
		// money per minute beside it - and still there as it grows with what it says (drawGlassPiece takes the readout along)
		static const NameKeyType moneyID = NAMEKEY( "ControlBar.wnd:MoneyDisplay" );
		IRegion2D money;
		if( glassRectOf( TheWindowManager->winGetWindowFromId( NULL, moneyID ), &money ) )
		{
			const Real mid = ( ( left - 22.0f * px ) + ( right + 49.0f * px ) ) * 0.5f;
			const Real half = MAX( 210.0f * px, m_glassCrestHalf );
			g->crest = TRUE;
			g->crestBox = glassBox( mid - half, top - 40.0f * px, mid + half, top + 16.0f * px );
			// (2026-12-05 G10c) its glass reaches well down into the slab: only
			// 16 in, the two shapes' joint was shallow glass to the shader - a
			// line of clear, bent, lit edge across the bar under the money.  What shows is the same; crestBox (the money's
			// place) is not changed
			const Real crestFoot = MIN( top + 72.0f * px, (Real)( bottom + glassFoot( bottom, px ) ) - 30.0f * px );
			glassAddShape( g, (Real)g->crestBox.lo.x, (Real)g->crestBox.lo.y, (Real)g->crestBox.hi.x, MAX( (Real)g->crestBox.hi.y, crestFoot ), 26.0f * px );
		}
		g->melt = 18.0f * px;
		g->slide = TRUE;
		g->slideR = 14.0f * px;
		g->slideX = right + 49.0f * px - 27.0f * px;
		g->slideY = powerY;
		g->slideLo = g->powerBox.hi.x + REAL_TO_INT_FLOOR( 150.0f * px );
		g->slideHi = REAL_TO_INT_FLOOR( right + 49.0f * px - 8.0f * px );
	}
	else
	{
		// lg5.L sb: the selection screen's wells (the portrait, five cells, the rank bar), the slab round it, the tab
		// with the big button and the general's stars standing up out of it at the right
		static const NameKeyType rightID = NAMEKEY( "ControlBar.wnd:RightHUD" );
		IRegion2D screen;
		if( !glassRectOf( TheWindowManager->winGetWindowFromId( NULL, rightID ), &screen ) )
			return FALSE;
		Real right = (Real)screen.hi.x, bottom = (Real)screen.hi.y;
		for( Int i = 0; i < MAX_RIGHT_HUD_UPGRADE_CAMEOS; i++ )
			if( glassRectOf( m_rightHUDUpgradeCameos[ i ], &box ) )
				bottom = MAX( bottom, box.hi.y + glassFoot( (Real)box.hi.y, px ) );
		// (2026-12-04) the build queue, or a multi-selection's type tiles, stand where the portrait does: each of their
		// cells a well of its own then (ControlBar Pro's grid picture behind them is not drawn on glass, glassHideFromGlass)
		Int cells = 0;
		if( glassShown( m_contextParent[ CP_BUILD_QUEUE ] ) )
		{
			for( Int i = 0; i < MAX_BUILD_QUEUE_BUTTONS; i++ )
				if( glassRectOf( m_queueData[ i ].control, &box ) )
				{
					glassAddWell( g, box, 10.0f * px );
					cells++;
				}
		}
		else
		{
			for( size_t i = 0; i < m_multiSelectTiles.size(); i++ )
				if( glassBoxOf( m_multiSelectTiles[ i ], &box ) )
				{
					glassAddWell( g, box, ( box.width() * 2 > screen.width() ? 14.0f : 10.0f ) * px );
					cells++;
				}
		}
		if( cells == 0 )
		{
			if( glassRectOf( m_rightHUDCameoWindow, &box ) )
				glassAddWell( g, box, 14.0f * px );
			for( Int i = 0; i < MAX_RIGHT_HUD_UPGRADE_CAMEOS; i++ )
				if( glassRectOf( m_rightHUDUpgradeCameos[ i ], &box ) )
					glassAddWell( g, box, 10.0f * px );
		}
		static const NameKeyType expID = NAMEKEY( "ControlBar.wnd:GeneralsExp" );
		IRegion2D exp;
		if( glassRectOf( TheWindowManager->winGetWindowFromId( NULL, expID ), &exp ) )
		{
			const Real cx = ( exp.lo.x + exp.hi.x ) * 0.5f;
			g->rank = TRUE;
			g->rankBox = glassBox( cx - 13.0f * px, exp.lo.y + 49.0f * px, cx + 13.0f * px, exp.hi.y - 14.0f * px );
			glassAddWell( g, g->rankBox, 13.0f * px );
			g->medalX = cx;
			g->medalY = exp.lo.y + 21.0f * px;
			g->medalR = 15.0f * px;
			right = MAX( right, cx + 29.0f * px );
		}
		const Real top = screen.lo.y - 7.0f * px;
		const Real left = screen.lo.x - 31.0f * px;
		bottom = MIN( bottom, MAX( (Real)screen.hi.y, (Real)TheDisplay->getHeight() - 12.0f * px ) );
		glassAddShape( g, left, top, right, bottom, 32.0f * px );
		static const NameKeyType bigID = NAMEKEY( "ControlBar.wnd:ButtonLarge" );
		static const NameKeyType starsID = NAMEKEY( "ControlBar.wnd:ButtonGeneral" );
		IRegion2D big, stars;
		g->bigWin = TheWindowManager->winGetWindowFromId( NULL, bigID );
		g->starsWin = TheWindowManager->winGetWindowFromId( NULL, starsID );
		const Bool hasBig = glassBoxOf( g->bigWin, &big ), hasStars = glassBoxOf( g->starsWin, &stars );
		if( hasBig || hasStars )
		{
			if( !hasBig )
				big = stars;
			if( !hasStars )
				stars = big;
			// the pills a little in from the screen's edge, where the windows reach
			g->pills = TRUE;
			g->bigPill = glassBox( big.lo.x + 1.0f * px, big.lo.y + 1.0f * px, MIN( (Real)big.hi.x - 22.0f * px, right - 10.0f * px ), big.hi.y - 1.0f * px );
			g->starsPill = glassBox( stars.lo.x + 1.0f * px, stars.lo.y + 1.0f * px, MIN( (Real)stars.hi.x - 22.0f * px, right - 10.0f * px ), stars.hi.y - 1.0f * px );
			const Real tx0 = MIN( g->bigPill.lo.x, g->starsPill.lo.x ) - 10.0f * px;
			const Real tx1 = MAX( g->bigPill.hi.x, g->starsPill.hi.x ) + 10.0f * px;
			const Real ty0 = MIN( g->bigPill.lo.y, g->starsPill.lo.y ) - 10.0f * px;
			glassAddShape( g, tx0, ty0, tx1, top + 20.0f * px, 22.0f * px );
		}
		g->melt = 16.0f * px;
		g->slide = TRUE;
		g->slideR = 14.0f * px;
		g->slideX = left + 26.0f * px;
		g->slideY = top + 27.0f * px;
		g->slideLo = REAL_TO_INT_FLOOR( left + 8.0f * px );
		g->slideHi = REAL_TO_INT_FLOOR( ( g->pills ? MIN( g->bigPill.lo.x, g->starsPill.lo.x ) - 20.0f * px : right - 40.0f * px ) );
	}
	if( g->slabs <= 0 )
		return FALSE;
	Real x0 = 1.0e9f, y0 = 1.0e9f, x1 = -1.0e9f, y1 = -1.0e9f;
	for( Int i = 0; i < g->slabs; i++ )
	{
		x0 = MIN( x0, g->slab[ i ].x0 );
		y0 = MIN( y0, g->slab[ i ].y0 );
		x1 = MAX( x1, g->slab[ i ].x1 );
		y1 = MAX( y1, g->slab[ i ].y1 );
	}
	g->area = glassBox( x0, y0, x1, y1 );
	(void)u;
	return TRUE;
}

/// a picture of the glass style's, w x h round cx, cy, in a colour (the white glyphs take any)
static void glassIcon( const char *name, Real cx, Real cy, Real w, Real h, UnsignedInt argb )
{
	const Image *icon = GlassIcon_get( name );
	if( icon == NULL || TheDisplay == NULL || w < 1.0f || h < 1.0f )
		return;
	const Int x0 = REAL_TO_INT_FLOOR( cx - w * 0.5f + 0.5f ), y0 = REAL_TO_INT_FLOOR( cy - h * 0.5f + 0.5f );
	// with its soft ring when the glass has less of its dark layer
	GlassIcon_draw( icon, x0, y0, x0 + REAL_TO_INT_FLOOR( w + 0.5f ), y0 + REAL_TO_INT_FLOOR( h + 0.5f ), argb );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11; G20) The Rewind button (QuickSaves_askRewind), ours: a little above the three icons on the
	* command bar, like the replay bar's 30-second button, with a timer round it.  It is grey at first and takes
	* on colour as the next 30-second save point comes closer.  Its tooltip: Rewind to the nearest automated
	* quick save point.  The replay panel's back-30 glyph in a small round button over the topmost of the three
	* small buttons (idle worker, beacon, chat), grey on the frame a save is taken and blue by the next (QuickSaves_saveCycle),
	* faint while there is no save far enough back yet; shown only in a live, recorded skirmish or Challenge. */
//-------------------------------------------------------------------------------------------------
static const char *const REWIND_BUTTON_NAME = "ControlBar.wnd:ButtonRewind";

static UnsignedInt rewindColour( Bool enabled )
{
	const Real t = QuickSaves_saveCycle();
	const Real r = 150.0f + ( 70.0f - 150.0f ) * t, g = 150.0f + ( 196.0f - 150.0f ) * t, b = 150.0f + ( 255.0f - 150.0f ) * t;
	const UnsignedInt alpha = enabled ? 0xFFu : 0x5Au;
	return ( alpha << 24 ) | ( (UnsignedInt)REAL_TO_INT_FLOOR( r + 0.5f ) << 16 ) | ( (UnsignedInt)REAL_TO_INT_FLOOR( g + 0.5f ) << 8 )
		| (UnsignedInt)REAL_TO_INT_FLOOR( b + 0.5f );
}

static Bool isRewindButton( GameWindow *win )
{
	static const NameKeyType rewindID = NAMEKEY( REWIND_BUTTON_NAME );
	return win != NULL && win->winGetWindowId() == (Int)rewindID;
}

/// under every style but glass (whose piece draws it with the small buttons): a dark disc, the glyph in its colour, a ring
static void rewindButtonDraw( GameWindow *window, WinInstanceData *instData )
{
	if( HudGlass_look( HUD_ELEMENT_COMMAND_BAR ) >= 0 || TheDisplay == NULL )
		return;
	ICoord2D at, size;
	window->winGetScreenPosition( &at.x, &at.y );
	window->winGetSize( &size.x, &size.y );
	const Real d = (Real)MIN( size.x, size.y );
	const Real cx = at.x + size.x * 0.5f, cy = at.y + size.y * 0.5f;
	const Bool enabled = BitTest( window->winGetStatus(), WIN_STATUS_ENABLED );
	const Bool hilite = BitTest( instData->getState(), WIN_STATE_HILITED );
	glassIcon( "ReplayDisc", cx, cy, d, d, hilite && enabled ? 0xE6283444u : 0xD0141A22u );
	glassIcon( "ReplayBack30", cx, cy, d * 0.62f, d * 0.62f, rewindColour( enabled ) );
}

/// a rounded bar filled with a gradient from 'from' to 'to' (along x, or up y), drawn in thin strips
static void glassGradientBar( const IRegion2D &r, UnsignedInt from, UnsignedInt to, Bool upward )
{
	if( TheDisplay == NULL || r.width() <= 0 || r.height() <= 0 )
		return;
	const Int length = upward ? r.height() : r.width();
	const Int thick = upward ? r.width() : r.height();
	const Real radius = thick * 0.5f;
	Int at = 0;
	while( at < length )
	{
		// one pixel at a time through the round ends, four at a time between them
		const Bool inEnd = at < radius || at >= length - radius;
		const Int step = MIN( inEnd ? 1 : 4, length - at );
		const Real mid = at + step * 0.5f;
		Real inset = 0.0f;
		const Real fromEnd = MIN( mid, length - mid );
		if( fromEnd < radius )
		{
			const Real dy = radius - fromEnd;
			inset = radius - sqrtf( MAX( 0.0f, radius * radius - dy * dy ) );
		}
		const Real f = length > 1 ? mid / (Real)length : 0.0f;
		const Real t = upward ? 1.0f - f : f;
		Int c[ 4 ];
		for( Int k = 0; k < 4; k++ )
		{
			const Int a = (Int)( ( from >> ( 8 * k ) ) & 255 ), b = (Int)( ( to >> ( 8 * k ) ) & 255 );
			c[ k ] = a + REAL_TO_INT_FLOOR( ( b - a ) * t + 0.5f );
		}
		const Color colour = GameMakeColor( c[ 2 ], c[ 1 ], c[ 0 ], c[ 3 ] );
		const Int in = REAL_TO_INT_FLOOR( inset + 0.5f );
		if( thick - 2 * in > 0 )
		{
			if( upward )
				TheDisplay->drawFillRect( r.lo.x + in, r.hi.y - at - step, thick - 2 * in, step, colour );
			else
				TheDisplay->drawFillRect( r.lo.x + at, r.lo.y + in, step, thick - 2 * in, colour );
		}
		at += step;
	}
}

/// (2026-12-04) a pill in one colour (0xAARRGGBB): its round ends a pixel at a time, the middle in one piece
static void glassPill( const IRegion2D &r, UnsignedInt argb )
{
	const Int w = r.width(), h = r.height();
	if( TheDisplay == NULL || w <= 0 || h <= 0 )
		return;
	const Color colour = GameMakeColor( ( argb >> 16 ) & 0xFF, ( argb >> 8 ) & 0xFF, argb & 0xFF, argb >> 24 );
	const Real radius = MIN( w, h ) * 0.5f;
	const Int ends = MIN( w / 2, REAL_TO_INT_CEIL( radius ) );
	for( Int at = 0; at < ends; at++ )
	{
		const Real dx = radius - ( at + 0.5f );
		const Int in = REAL_TO_INT_FLOOR( radius - sqrtf( MAX( 0.0f, radius * radius - dx * dx ) ) + 0.5f );
		if( h - 2 * in <= 0 )
			continue;
		TheDisplay->drawFillRect( r.lo.x + at, r.lo.y + in, 1, h - 2 * in, colour );
		TheDisplay->drawFillRect( r.hi.x - 1 - at, r.lo.y + in, 1, h - 2 * in, colour );
	}
	if( w - 2 * ends > 0 )
		TheDisplay->drawFillRect( r.lo.x + ends, r.lo.y, w - 2 * ends, h, colour );
}

/// a kept display string: set to these words in this font, made again only when they change
struct HudGlassText
{
	DisplayStringManager *owner;
	DisplayString *text;
	GameFont *font;
	UnicodeString shown;
};

static DisplayString *glassText( HudGlassText &t, GameFont *font, const UnicodeString &words )
{
	if( TheDisplayStringManager == NULL || font == NULL )
		return NULL;
	if( t.owner != TheDisplayStringManager )
	{
		t.owner = TheDisplayStringManager;
		t.text = NULL;
	}
	if( t.text == NULL )
	{
		t.text = TheDisplayStringManager->newDisplayString();
		t.font = NULL;
		t.shown.clear();
		if( t.text == NULL )
			return NULL;
		t.text->setText( words );
		t.shown = words;
	}
	if( t.font != font )
	{
		t.text->setFont( font );
		t.font = font;
	}
	if( t.shown.compare( words ) != 0 )
	{
		t.text->setText( words );
		t.shown = words;
	}
	return t.text;
}

/// the money crest's words: "$ 9,050", then the money per minute as "▲ 600/min" in green (lg5.money_text)
void ControlBar::drawGlassMoney( const HudGlassGeometry &g, Int look )
{
	static HudGlassText amount = { NULL, NULL, NULL, UnicodeString() };
	static HudGlassText rate = { NULL, NULL, NULL, UnicodeString() };
	static const NameKeyType moneyID = NAMEKEY( "ControlBar.wnd:MoneyDisplay" );
	GameWindow *money = TheWindowManager->winGetWindowFromId( NULL, moneyID );
	if( money == NULL || !g.crest )
		return;
	const Real px = g.px;
	UnicodeString words = GadgetStaticTextGetText( money );
	words.trim();
	const Bool watching = words.isEmpty() && isObserverControlBarOn();
	if( watching )
		words = UnicodeString( u"Watching all players" );
	if( words.isEmpty() )
		return;
	DisplayString *a = glassText( amount, GlassFont_get( ( watching ? 18.0f : 29.0f ) * px, watching ? 600 : 800 ), words );
	if( a == NULL )
		return;
	Int aw = 0, ah = 0;
	a->getSize( &aw, &ah );
	DisplayString *b = NULL;
	Int bw = 0, bh = 0;
	const Real icon = 15.0f * px, gap = 16.0f * px, iconGap = 5.0f * px;
	const Int perMinute = watching ? -1 : HudMoney_shown();
	if( perMinute >= 0 )
	{
		UnicodeString figure = HudMoney_perMinuteText( perMinute, getControlBarSchemeManager() != NULL && getControlBarSchemeManager()->isMoneyGrouped() );
		// " (+600/min)" -> "600/min"
		UnicodeString plain;
		for( Int i = 0; i < figure.getLength(); i++ )
		{
			const WideChar c = figure.getCharAt( i );
			if( c != u' ' && c != u'(' && c != u')' && c != u'+' )
				plain.concat( c );
		}
		b = glassText( rate, GlassFont_get( 19.0f * px, 700 ), plain );
		if( b != NULL )
			b->getSize( &bw, &bh );
	}
	const Real total = aw + ( b ? gap + icon + iconGap + bw : 0.0f );
	// the crest grows to what it says, 60 pictures' pixels either side
	m_glassCrestHalf = total * 0.5f + 60.0f * px;
	const Real cx = ( g.crestBox.lo.x + g.crestBox.hi.x ) * 0.5f, cy = ( g.crestBox.lo.y + g.crestBox.hi.y ) * 0.5f;
	Real x = cx - total * 0.5f;
	const UnsignedInt ink = watching ? GlassLook_subInk( look ) : GlassLook_ink( look );
	GlassText_draw( a, REAL_TO_INT_FLOOR( x + 0.5f ), REAL_TO_INT_FLOOR( cy - ah * 0.5f + 0.5f ), ink );	// its soft ring on clear glass
	if( b != NULL )
	{
		x += aw + gap;
		const UnsignedInt green = 0xFF7EF0A8u;
		glassIcon( "IncomeUp", x + icon * 0.5f, cy, icon, icon, green );
		x += icon + iconGap;
		GlassText_draw( b, REAL_TO_INT_FLOOR( x + 0.5f ), REAL_TO_INT_FLOOR( cy - bh * 0.5f + 0.5f ), green );
	}
}

/// (2026-12-04) the panes that stand where the command grid does, written on the glass in its own lettering (their own
/// static texts and bar draw nothing on glass, glassHideFromGlass): a building going up - the time it still needs, beside its
/// cancel in the middle of its height; a timer - its words over its bar, the bar filled as far as it has run, as the power
/// bar is
static void glassContextWriting( const HudGlassGeometry &g, Int look )
{
	const Real px = g.px;
	const UnsignedInt ink = GlassLook_ink( look );
	if( g.countdown != NULL && glassShown( g.countdown ) )
	{
		static HudGlassText countdown = { NULL, NULL, NULL, UnicodeString() };
		UnicodeString words = GadgetStaticTextGetText( g.countdown );
		words.trim();
		DisplayString *s = words.isEmpty() ? NULL : glassText( countdown, GlassFont_get( 24.0f * px, 700 ), words );
		if( s != NULL )
		{
			Int sw = 0, sh = 0;
			s->getSize( &sw, &sh );
			GlassText_draw( s, REAL_TO_INT_FLOOR( g.countdownX + 0.5f ), REAL_TO_INT_FLOOR( g.countdownY - sh * 0.5f + 0.5f ), ink );
		}
	}
	if( g.timer && g.timerBar != NULL )
	{
		const Int percent = MIN( 100, MAX( 0, (Int)(intptr_t)g.timerBar->winGetUserData() ) );
		const IRegion2D &w = g.timerBox;
		const Int inset = REAL_TO_INT_FLOOR( 1.5f * px + 0.5f );
		IRegion2D fill;
		fill.lo.x = w.lo.x + inset;
		fill.lo.y = w.lo.y + inset;
		fill.hi.y = w.hi.y - inset;
		const Int length = w.width() - 2 * inset;
		fill.hi.x = fill.lo.x + MAX( fill.height(), REAL_TO_INT_FLOOR( length * percent / 100.0f + 0.5f ) );
		if( percent > 0 && length > fill.height() )
			glassGradientBar( fill, GlassLook_accent( look ), 0xFFBFF1FFu, FALSE );
	}
	IRegion2D at;
	if( g.timerWords != NULL && glassBoxOf( g.timerWords, &at ) )
	{
		static HudGlassText timerWords = { NULL, NULL, NULL, UnicodeString() };
		UnicodeString words = GadgetStaticTextGetText( g.timerWords );
		words.trim();
		DisplayString *s = words.isEmpty() ? NULL : glassText( timerWords, GlassFont_get( 18.0f * px, 600 ), words );
		if( s != NULL )
		{
			Int sw = 0, sh = 0;
			s->getSize( &sw, &sh );
			// over the bar, in the middle of what is left of the pane above it
			const Real bottom = g.timer ? (Real)g.timerBox.lo.y - 3.0f * px : (Real)at.hi.y;
			const Real cy = ( at.lo.y + bottom ) * 0.5f;
			GlassText_draw( s, at.lo.x, REAL_TO_INT_FLOOR( cy - sh * 0.5f + 0.5f ), ink );
		}
	}
}

void ControlBar::drawGlassPiece( Int panel )
{
	const Int element = HUD_ELEMENT_MINIMAP + panel;
	const Int look = HudGlass_look( element );
	if( look < 0 || TheDisplay == NULL )
		return;
	HudGlassGeometry g;
	if( !glassGeometry( panel, &g ) )
		return;
	const Real px = g.px;
	const UnsignedInt ink = GlassLook_ink( look );

	// (2026-12-04) the money readout - its tooltip and the click it keeps off the world - and its blocker, which the
	// replay bar stands over, go to the middle with the crest, as wide and as high as they are (placeWindowAt: the next
	// layout still lays them out where the scheme has them, and this brings them back)
	if( panel == CB_PANEL_CENTER && g.crest )
	{
		static const NameKeyType moneyID = NAMEKEY( "ControlBar.wnd:MoneyDisplay" );
		static const NameKeyType blockID = NAMEKEY( "ControlBar.wnd:ControlBarProBlockInputMoney" );
		GameWindow *const follow[ 2 ] =
		{
			TheWindowManager->winGetWindowFromId( NULL, moneyID ), TheWindowManager->winGetWindowFromId( NULL, blockID ),
		};
		const Int mid = ( g.crestBox.lo.x + g.crestBox.hi.x ) / 2;
		for( Int i = 0; i < 2; i++ )
		{
			IRegion2D r;
			if( !glassRectOf( follow[ i ], &r ) )
				continue;
			const Int dx = mid - ( r.lo.x + r.hi.x ) / 2;
			if( dx == 0 )
				continue;
			r.lo.x += dx;
			r.hi.x += dx;
			placeWindowAt( follow[ i ], r );
		}
	}

	// the slab, and an alarm's light in it
	GlassPanel slab;
	GlassPanel_init( &slab, GLASS_SLAB, look );
	slab.melt = g.melt;
	slab.colour = HudGlass_panelColour( element );		// (G4) the bar's own glass colour; its wells and buttons show it through
	for( Int i = 0; i < g.slabs; i++ )
		GlassPanel_addBox( &slab, g.slab[ i ].x0, g.slab[ i ].y0, g.slab[ i ].x1, g.slab[ i ].y1, g.slab[ i ].radius );
	slab.gold = glassMouseIn( g.area );
	// the lamp's window is lit while it is disabled: the alarm blinking it, or Edit Mode showing the alarm
	const Bool attackLit = panel == CB_PANEL_LEFT && g.lamp && m_radarAttackGlowWindow != NULL
		&& !BitTest( m_radarAttackGlowWindow->winGetStatus(), WIN_STATUS_ENABLED );
	if( attackLit )
		GlassPanel_addLight( &slab, (Real)g.lampBox.lo.x, (Real)g.lampBox.lo.y, (Real)g.lampBox.hi.x, (Real)g.lampBox.hi.y, 6.0f * px,
												 (UnsignedInt)HudAlarm_swatch( HUD_ALARM_ATTACK ), 52.0f * px, 0.32f, 0.55f );
	const Bool promoLit = panel == CB_PANEL_RIGHT && g.pills && ( isPromotionAlarmOn() || theHudAlarmPreview[ HUD_ALARM_PROMOTION ] )
		&& ( ( ::GetTickCount() / 500 ) % 2 ) == 0;
	if( promoLit )
		GlassPanel_addLight( &slab, (Real)g.starsPill.lo.x, (Real)g.starsPill.lo.y, (Real)g.starsPill.hi.x, (Real)g.starsPill.hi.y, 20.0f * px,
												 (UnsignedInt)HudAlarm_swatch( HUD_ALARM_PROMOTION ), 24.0f * px, 0.20f, 0.38f );
	TheDisplay->drawGlass( slab );

	// the wells
	if( g.wells > 0 || g.lamp )
	{
		GlassPanel wells;
		GlassPanel_init( &wells, GLASS_WELL, look );
		Int put = 0;
		for( Int i = 0; i < g.wells; i++ )
		{
			if( wells.shapes >= GLASS_SHAPE_LIMIT )
			{
				TheDisplay->drawGlass( wells );
				GlassPanel_init( &wells, GLASS_WELL, look );
			}
			GlassPanel_addBox( &wells, (Real)g.well[ i ].lo.x, (Real)g.well[ i ].lo.y, (Real)g.well[ i ].hi.x, (Real)g.well[ i ].hi.y, g.wellRadius[ i ] );
			put++;
		}
		if( g.power && wells.shapes >= GLASS_SHAPE_LIMIT )
		{
			TheDisplay->drawGlass( wells );
			GlassPanel_init( &wells, GLASS_WELL, look );
		}
		if( g.power )
			GlassPanel_addBox( &wells, (Real)g.powerBox.lo.x, (Real)g.powerBox.lo.y, (Real)g.powerBox.hi.x, (Real)g.powerBox.hi.y, 5.0f * px );
		// (2026-12-04) a timer's bar, in a well like the power bar's
		if( g.timer && wells.shapes >= GLASS_SHAPE_LIMIT )
		{
			TheDisplay->drawGlass( wells );
			GlassPanel_init( &wells, GLASS_WELL, look );
		}
		if( g.timer )
			GlassPanel_addBox( &wells, (Real)g.timerBox.lo.x, (Real)g.timerBox.lo.y, (Real)g.timerBox.hi.x, (Real)g.timerBox.hi.y, 5.0f * px );
		if( g.lamp && wells.shapes >= GLASS_SHAPE_LIMIT )
		{
			TheDisplay->drawGlass( wells );
			GlassPanel_init( &wells, GLASS_WELL, look );
		}
		if( g.lamp )
			GlassPanel_addBox( &wells, (Real)g.lampBox.lo.x, (Real)g.lampBox.lo.y, (Real)g.lampBox.hi.x, (Real)g.lampBox.hi.y, 6.0f * px );
		if( wells.shapes > 0 )
			TheDisplay->drawGlass( wells );
		(void)put;
	}

	// the attack lamp: dark glass, lit in the alarm's colour while it blinks (lg5: white into the colour, glowing)
	if( g.lamp )
	{
		if( attackLit )
		{
			UnsignedByte r, gg, b, a;
			GameGetColorComponents( HudAlarm_swatch( HUD_ALARM_ATTACK ), &r, &gg, &b, &a );
			IRegion2D lit = g.lampBox;
			lit.lo.x += 1;
			lit.lo.y += 1;
			lit.hi.x -= 1;
			lit.hi.y -= 1;
			const UnsignedInt colour = 0xFF000000u | ( (UnsignedInt)r << 16 ) | ( (UnsignedInt)gg << 8 ) | b;
			glassGradientBar( lit, colour, 0xFFFFFFFFu, TRUE );
		}
	}

	// the small buttons: round glass, their glyphs white, faint while they cannot be pressed
	if( g.buttons > 0 || g.slide || g.pills || g.rank )
	{
		GlassPanel buttons;
		GlassPanel_init( &buttons, GLASS_BUTTON, look );
		for( Int i = 0; i < g.buttons && buttons.shapes < GLASS_SHAPE_LIMIT; i++ )
			GlassPanel_addCircle( &buttons, g.button[ i ].cx, g.button[ i ].cy, g.button[ i ].r );
		if( g.rank && buttons.shapes < GLASS_SHAPE_LIMIT )
			GlassPanel_addCircle( &buttons, g.medalX, g.medalY, g.medalR );
		const Bool promotionOpen = GlassPromotion_isOpen();
		if( g.pills )
		{
			GlassPanel_addBox( &buttons, (Real)g.bigPill.lo.x, (Real)g.bigPill.lo.y, (Real)g.bigPill.hi.x, (Real)g.bigPill.hi.y, 20.0f * px );
			if( !promotionOpen )
				GlassPanel_addBox( &buttons, (Real)g.starsPill.lo.x, (Real)g.starsPill.lo.y, (Real)g.starsPill.hi.x, (Real)g.starsPill.hi.y, 20.0f * px );
		}
		if( buttons.shapes > 0 )
			TheDisplay->drawGlass( buttons );
		if( g.pills && promotionOpen )
		{
			// the General's Promotion is open: its pill is on (lit blue, as R6 B shows it)
			GlassPanel on;
			GlassPanel_init( &on, GLASS_ON, look );
			GlassPanel_addBox( &on, (Real)g.starsPill.lo.x, (Real)g.starsPill.lo.y, (Real)g.starsPill.hi.x, (Real)g.starsPill.hi.y, 20.0f * px );
			TheDisplay->drawGlass( on );
		}
		for( Int i = 0; i < g.buttons; i++ )
		{
			const HudGlassButton &b = g.button[ i ];
			const Bool enabled = b.win == NULL || BitTest( b.win->winGetStatus(), WIN_STATUS_ENABLED );
			// (G20) the Rewind button's glyph: grey after a save, its colour coming as the next nears
			const UnsignedInt colour = isRewindButton( b.win ) ? rewindColour( enabled )
				: enabled ? ink : ( ( ink & 0x00FFFFFFu ) | 0x5A000000u );
			const Real side = b.r * 1.05f;
			glassIcon( b.icon, b.cx, b.cy, side, side, colour );
		}
		if( g.rank )
			glassIcon( "Star", g.medalX, g.medalY, g.medalR * 1.45f, g.medalR * 1.45f, ink );
		if( g.pills )
		{
			const Real bcx = ( g.bigPill.lo.x + g.bigPill.hi.x ) * 0.5f, bcy = ( g.bigPill.lo.y + g.bigPill.hi.y ) * 0.5f;
			// the big button puts every bar down: its triangle points up while they are down
			const Bool barDown = getControlBarStage() == CONTROL_BAR_STAGE_LOW;
			glassIcon( barDown ? "TriUp" : "TriDown", bcx, bcy, 30.0f * px, 30.0f * px, ink );
			const Real scx = ( g.starsPill.lo.x + g.starsPill.hi.x ) * 0.5f, scy = ( g.starsPill.lo.y + g.starsPill.hi.y ) * 0.5f;
			UnsignedInt starsColour = ink;
			if( ( isPromotionAlarmOn() || theHudAlarmPreview[ HUD_ALARM_PROMOTION ] ) && ( ( ::GetTickCount() / 500 ) % 2 ) == 0 )
				starsColour = 0xFF000000u | ( (UnsignedInt)HudAlarm_swatch( HUD_ALARM_PROMOTION ) & 0x00FFFFFFu );
			glassIcon( "Stars3", scx, scy, 64.0f * px, 26.0f * px, starsColour );
		}
	}

	// the command bar's words: the money on its crest (the power bar's figures in its middle: drawGlassPower), (G4) and a
	// building's time to go or a timer's words and bar in the panes standing where the grid does
	if( panel == CB_PANEL_CENTER )
	{
		drawGlassMoney( g, look );
		glassContextWriting( g, look );
	}
	// the rank bar: how far the general is to his next star, ticks every tenth (lg5)
	if( g.rank )
	{
		Player *player = ThePlayerList ? ThePlayerList->getLocalPlayer() : NULL;
		if( isObserverControlBarOn() && getObserverLookAtPlayer() != NULL )
			player = getObserverLookAtPlayer();
		const Int progress = player ? player->getRankProgressPercent() : 0;
		const IRegion2D &r = g.rankBox;
		const Real inner = (Real)( r.height() - 10.0f * px );
		if( progress > 0 && inner > 2.0f )
		{
			IRegion2D fill;
			fill.lo.x = r.lo.x + REAL_TO_INT_FLOOR( 5.0f * px + 0.5f );
			fill.hi.x = r.hi.x - REAL_TO_INT_FLOOR( 5.0f * px + 0.5f );
			fill.hi.y = r.hi.y - REAL_TO_INT_FLOOR( 5.0f * px + 0.5f );
			fill.lo.y = fill.hi.y - REAL_TO_INT_FLOOR( inner * MIN( 100, progress ) / 100.0f + 0.5f );
			const UnsignedInt accent = GlassLook_accent( look );
			glassGradientBar( fill, accent, 0xFFBFF1FFu, TRUE );
		}
		const UnsignedInt tick = ( ink & 0x00FFFFFFu ) | 0x61000000u;
		for( Int t = 1; t < 10; t++ )
		{
			const Int ty = r.lo.y + REAL_TO_INT_FLOOR( r.height() * t / 10.0f + 0.5f );
			TheDisplay->drawFillRect( r.lo.x + REAL_TO_INT_FLOOR( 8.0f * px + 0.5f ), ty, MAX( 1, r.width() - REAL_TO_INT_FLOOR( 16.0f * px + 0.5f ) ),
																MAX( 1, REAL_TO_INT_FLOOR( 1.4f * px + 0.5f ) ), (Color)tick );
		}
	}
}

void HudGlass_drawTalkingHead( const IRegion2D &outer, const IRegion2D &inner )
{
	const Int look = HudGlass_look( HUD_ELEMENT_TALKING_HEAD );
	if( look < 0 || TheDisplay == NULL )
		return;
	const Real px = GlassUnit( (Real)TheDisplay->getHeight() ) * HudLayout_get( HUD_ELEMENT_TALKING_HEAD ).scale / 1.6667f;
	GlassPanel slab;
	GlassPanel_init( &slab, GLASS_SLAB, look );
	GlassPanel_addBox( &slab, (Real)outer.lo.x, (Real)outer.lo.y, (Real)outer.hi.x, (Real)outer.hi.y, 32.0f * px );
	slab.gold = glassMouseIn( outer );
	slab.colour = HudGlass_panelColour( HUD_ELEMENT_TALKING_HEAD );		// (G4)
	TheDisplay->drawGlass( slab );
	GlassPanel well;
	GlassPanel_init( &well, GLASS_WELL, look );
	GlassPanel_addBox( &well, inner.lo.x - 2.0f * px, inner.lo.y - 2.0f * px, inner.hi.x + 2.0f * px, inner.hi.y + 2.0f * px, 16.0f * px );
	TheDisplay->drawGlass( well );
}

/// (lg5) the Talking Head's screen in its glass frame: 18 pictures' pixels in from the frame, 56 at the right for its button
Bool HudGlass_talkingHeadScreen( const IRegion2D &outer, IRegion2D *inner )
{
	if( HudGlass_look( HUD_ELEMENT_TALKING_HEAD ) < 0 || TheDisplay == NULL )
		return FALSE;
	const Real px = GlassUnit( (Real)TheDisplay->getHeight() ) * HudLayout_get( HUD_ELEMENT_TALKING_HEAD ).scale / 1.6667f;
	inner->lo.x = outer.lo.x + REAL_TO_INT_FLOOR( 20.0f * px + 0.5f );
	inner->lo.y = outer.lo.y + REAL_TO_INT_FLOOR( 20.0f * px + 0.5f );
	inner->hi.x = outer.hi.x - REAL_TO_INT_FLOOR( 56.0f * px + 0.5f );
	inner->hi.y = outer.hi.y - REAL_TO_INT_FLOOR( 20.0f * px + 0.5f );
	return inner->hi.x - inner->lo.x > 8 && inner->hi.y - inner->lo.y > 8;
}

/// (2026-12-11 G21) the corner pieces' arc: 17 of their 27 pixels (GlassBar.tga's CellFrameTL/TR/BL/BR, made
/// so in G21 with nothing outside the arc), so the picture is cut where the rim runs
static const Real HUD_CELL_FRAME_ARC = 17.0f / 27.0f;

/// the corner pieces' side on the screen, as HudGlass_drawPictureFrame draws them
static Int hudCellFrameCorner( Int x0, Int y0, Int x1, Int y1, Real radiusPx )
{
	return MAX( 2, MIN( MIN( ( x1 - x0 ) / 2, ( y1 - y0 ) / 2 ), REAL_TO_INT_FLOOR( radiusPx * 1.5f + 0.5f ) ) );
}

/** (2026-12-11 G21) the curved corners are the picture's own edge, with nothing black behind them.
	* What is drawn of a picture in a well from here till HudGlass_endPictureRound - the picture,
	* what lies over it, its clock - is cut to the round corners its frame will have (Display::setRoundClip); the frame's
	* corners no longer paint them over dark, so the glass shows round them. */
void HudGlass_beginPictureRound( Int x0, Int y0, Int x1, Int y1, Real radiusPx )
{
	if( TheDisplay == NULL || x1 - x0 < 4 || y1 - y0 < 4 )
		return;
	const Real arc = (Real)hudCellFrameCorner( x0, y0, x1, y1, radiusPx ) * HUD_CELL_FRAME_ARC;
	TheDisplay->setRoundClip( x0, y0, x1, y1, arc );
}

void HudGlass_endPictureRound( void )
{
	if( TheDisplay != NULL )
		TheDisplay->clearRoundClip();
}

/// (lg5.framed_img) the frame laid over a picture sitting in a well: its corners rounded, a thin light rim
void HudGlass_drawPictureFrame( Int x0, Int y0, Int x1, Int y1, Real radiusPx )
{
	if( TheDisplay == NULL || x1 - x0 < 4 || y1 - y0 < 4 )
		return;
	static const char *const names[ 9 ] =
	{
		"CellFrameTL", "CellFrameT", "CellFrameTR", "CellFrameL", "CellFrameC", "CellFrameR", "CellFrameBL", "CellFrameB", "CellFrameBR",
	};
	const Image *piece[ 9 ];
	for( Int i = 0; i < 9; i++ )
	{
		piece[ i ] = GlassIcon_get( names[ i ] );
		if( piece[ i ] == NULL )
			return;
	}
	// the corner pieces are the frame's radius and a half square: 18 of the pictures' pixels for a 12 radius
	const Int c = hudCellFrameCorner( x0, y0, x1, y1, radiusPx );
	const Int xs[ 4 ] = { x0, x0 + c, x1 - c, x1 }, ys[ 4 ] = { y0, y0 + c, y1 - c, y1 };
	for( Int row = 0; row < 3; row++ )
		for( Int col = 0; col < 3; col++ )
			if( xs[ col + 1 ] > xs[ col ] && ys[ row + 1 ] > ys[ row ] )
				TheDisplay->drawImage( piece[ row * 3 + col ], xs[ col ], ys[ row ], xs[ col + 1 ], ys[ row + 1 ] );
}

Bool HudGlass_isPictureWindow( GameWindow *window )
{
	if( TheControlBar == NULL || window == NULL || !TheControlBar->isGlassPictureWindow( window ) )
		return FALSE;
	// (2026-12-04) each in its own piece's glass: the general's powers in their tray's (the selection bar's look),
	// every other picture in the piece it stands on
	if( TheControlBar->isSpecialPowerShortcutButton( window ) )
		return HudGlass_look( HUD_ELEMENT_GENERAL_POWERS ) >= 0;
	const Int piece = HudGlass_pieceOfWindow( window );
	return HudGlass_look( piece >= 0 ? piece : HUD_ELEMENT_COMMAND_BAR ) >= 0;
}

Bool ControlBar::isGlassPictureWindow( GameWindow *window ) const
{
	if( window == m_rightHUDCameoWindow )
		return TRUE;
	for( Int i = 0; i < 14; i++ )
		if( window == m_commandWindows[ i ] )
			return TRUE;
	for( Int i = 0; i < MAX_RIGHT_HUD_UPGRADE_CAMEOS; i++ )
		if( window == m_rightHUDUpgradeCameos[ i ] )
			return TRUE;
	// (2026-12-04) and every other picture that stands in a well of the glass:
	// the general's powers, the cancel of a building going up and a timer's sell
	// or rally button, the build queue's entries (an empty one, disabled, shows nothing to frame), a multi-selection's
	// type tiles and the watcher's player buttons
	if( isSpecialPowerShortcutButton( window ) )
		return TRUE;
	for( Int i = 0; i < MAX_BUILD_QUEUE_BUTTONS; i++ )
		if( window == m_queueData[ i ].control )
			return BitTest( window->winGetStatus(), WIN_STATUS_ENABLED );
	for( size_t i = 0; i < m_multiSelectTiles.size(); i++ )
		if( window == m_multiSelectTiles[ i ] )
			return TRUE;
	static const NameKeyType cancelID = NAMEKEY( "ControlBar.wnd:ButtonCancelConstruction" );
	static const NameKeyType sellID = NAMEKEY( "ControlBar.wnd:OCLTimerSellButton" );
	const Int id = window->winGetWindowId();
	if( id == (Int)cancelID || id == (Int)sellID )
		return TRUE;
	return glassObserverButton( window ) >= 0;
}

Bool HudGlass_drawSlideButton( Int which, const IRegion2D &housing, Bool hot, Int arrow, UnsignedInt blinkColour )
{
	const Int element = which == HUD_DROP_TALKING_HEAD ? HUD_ELEMENT_TALKING_HEAD : HUD_ELEMENT_MINIMAP + which;
	const Int look = HudGlass_look( element );
	if( look < 0 || TheDisplay == NULL )
		return FALSE;
	const Real cx = ( housing.lo.x + housing.hi.x ) * 0.5f, cy = ( housing.lo.y + housing.hi.y ) * 0.5f;
	const Real r = MIN( housing.width(), housing.height() ) * 0.5f;
	// a slid-down bar's button stands alone on the battlefield: a small slab of its own
	const Bool alone = which == HUD_DROP_TALKING_HEAD ? HudTalkingHead_isDown() : HudDrop_isDown( which );
	GlassPanel round;
	GlassPanel_init( &round, alone ? GLASS_SLAB : GLASS_BUTTON, look );
	GlassPanel_addCircle( &round, cx, cy, r );
	round.gold = hot;
	if( alone )
		round.colour = HudGlass_panelColour( element );		// (G4) standing alone, it wears its bar's glass colour
	if( blinkColour != 0 )
		GlassPanel_addLight( &round, cx - r * 0.4f, cy - r * 0.4f, cx + r * 0.4f, cy + r * 0.4f, r * 0.4f, blinkColour, r * 1.2f, 0.30f, 0.65f );
	TheDisplay->drawGlass( round );
	// the triangle: the look's writing colour, or the alarm's while it blinks
	static const char *const tri[ 4 ] = { "TriDown", "TriUp", "TriLeft", "TriRight" };
	const UnsignedInt ink = blinkColour != 0 ? ( blinkColour | 0xFF000000u ) : GlassLook_ink( look );
	const Real side = r * 1.1f;
	glassIcon( tri[ ( arrow >= 0 && arrow < 4 ) ? arrow : 0 ], cx, cy, side, side, ink );
	return TRUE;
}

void HudGlass_drawPowerCell( Int x0, Int y0, Int x1, Int y1 )
{
	const Int look = HudGlass_look( HUD_ELEMENT_GENERAL_POWERS );
	if( look < 0 || TheDisplay == NULL )
		return;
	const Real px = GlassUnit( (Real)TheDisplay->getHeight() ) / 1.6667f;
	GlassPanel cell;
	GlassPanel_init( &cell, GLASS_SLAB, look );
	cell.colour = HudGlass_panelColour( HUD_ELEMENT_GENERAL_POWERS );		// (G4)
	GlassPanel_addBox( &cell, (Real)x0, (Real)y0, (Real)x1, (Real)y1, 12.0f * px );
	TheDisplay->drawGlass( cell );
}

/// (2026-12-04) the well of the player the watcher watches or follows lit, as an on button is, a little round his
/// button (ControlBarObserver.cpp's drawObserverRow, in ControlBar Pro's ring's place); nothing when the minimap is no glass
void HudGlass_drawLitWell( Int x0, Int y0, Int x1, Int y1 )
{
	const Int look = HudGlass_look( HUD_ELEMENT_MINIMAP );
	if( look < 0 || TheDisplay == NULL )
		return;
	const Real px = GlassUnit( (Real)TheDisplay->getHeight() ) * HudLayout_get( HUD_ELEMENT_MINIMAP ).scale / 1.6667f;
	GlassPanel on;
	GlassPanel_init( &on, GLASS_ON, look );
	GlassPanel_addBox( &on, x0 - 3.0f * px, y0 - 3.0f * px, x1 + 3.0f * px, y1 + 3.0f * px, 10.0f * px );
	TheDisplay->drawGlass( on );
}

/// (2026-12-13 G50) the watcher's list's scroll thumb: a lit pill, as the rack's picked camera stop, in the track's
/// well (glassGeometry); the pointer over it, or holding it, draws the thin gold line round it
void HudGlass_drawScrollThumb( Int x0, Int y0, Int x1, Int y1, Bool gold )
{
	const Int look = HudGlass_look( HUD_ELEMENT_MINIMAP );
	if( look < 0 || TheDisplay == NULL )
		return;
	const Real px = GlassUnit( (Real)TheDisplay->getHeight() ) * HudLayout_get( HUD_ELEMENT_MINIMAP ).scale / 1.6667f;
	const Real inset = MIN( 1.5f * px, ( x1 - x0 ) * 0.2f );
	GlassPanel on;
	GlassPanel_init( &on, GLASS_ON, look );
	GlassPanel_addBox( &on, x0 + inset, y0 + inset, x1 - inset, y1 - inset, ( x1 - x0 ) * 0.5f - inset );
	on.gold = gold;
	TheDisplay->drawGlass( on );
}

/// (2026-12-04) a general's power's picture sunk into its cell's glass, the well a command bar's cameo stands in
static void glassPowerWell( GameWindow *button )
{
	const Int look = HudGlass_look( HUD_ELEMENT_GENERAL_POWERS );
	IRegion2D box;
	if( look < 0 || TheDisplay == NULL || !glassBoxOf( button, &box ) )
		return;
	const Real px = GlassUnit( (Real)TheDisplay->getHeight() ) * HudLayout_get( HUD_ELEMENT_GENERAL_POWERS ).scale / 1.6667f;
	GlassPanel well;
	GlassPanel_init( &well, GLASS_WELL, look );
	GlassPanel_addBox( &well, (Real)box.lo.x, (Real)box.lo.y, (Real)box.hi.x, (Real)box.hi.y, 12.0f * px );
	TheDisplay->drawGlass( well );
}

void HudGlass_drawPanel( const IRegion2D &box, Int element )
{
	const Int look = HudGlass_look( element );
	if( look < 0 || TheDisplay == NULL )
		return;
	const Real px = GlassUnit( (Real)TheDisplay->getHeight() ) / 1.6667f;
	GlassPanel slab;
	GlassPanel_init( &slab, GLASS_MENU, look );
	GlassPanel_addBox( &slab, (Real)box.lo.x, (Real)box.lo.y, (Real)box.hi.x, (Real)box.hi.y, 30.0f * px );
	TheDisplay->drawGlass( slab );
}

/// (2026-12-05) the power figures' size and their backing's opacity, the Command Bar's settings in glass: part of the
/// layout (Save keeps them, Revert takes them back)
Int HudGlass_powerTextSize( void )
{
	hudLayoutLoad();
	return theHudPowerTextSize;
}

void HudGlass_setPowerTextSize( Int percent )
{
	hudLayoutLoad();
	theHudPowerTextSize = percent < HUD_POWER_TEXT_MIN_PERCENT ? HUD_POWER_TEXT_MIN_PERCENT
		: ( percent > HUD_POWER_TEXT_MAX_PERCENT ? HUD_POWER_TEXT_MAX_PERCENT : percent );
}

Int HudGlass_powerBacking( void )
{
	hudLayoutLoad();
	return theHudPowerBacking;
}

void HudGlass_setPowerBacking( Int percent )
{
	hudLayoutLoad();
	theHudPowerBacking = percent < 0 ? 0 : ( percent > 100 ? 100 : percent );
}

//-------------------------------------------------------------------------------------------------
// (G61) 2026-12-14: the power bar's two colours and the Strike Groups gauge's settings (ControlBar.h), part of the
// layout as the rest: Edit Mode sets them, Save keeps them, Revert takes them back
//-------------------------------------------------------------------------------------------------
/// a colour's picker: its slides kept as they were set, else read off the colour drawn
static void hudColourPicker( const HudGlassColour &colour, Int shownRgb, Int *hue, Real *shade )
{
	if( colour.rgb >= 0 && colour.hue >= 0 )
	{
		*hue = colour.hue;
		*shade = colour.shade;
		return;
	}
	hudRgbHueShade( ( shownRgb >> 16 ) & 255, ( shownRgb >> 8 ) & 255, shownRgb & 255, hue, shade );
}

static void hudColourSetHueShade( HudGlassColour &colour, Int hue, Real shade )
{
	hue = ( ( hue % 360 ) + 360 ) % 360;
	shade = hudClampReal( shade, 0.0f, 1.0f );
	Int r, g, b;
	hudHueShadeRgb( hue, shade, &r, &g, &b );
	colour.rgb = ( r << 16 ) | ( g << 8 ) | b;
	colour.hue = hue;
	colour.shade = shade;
}

static void hudColourSet( HudGlassColour &colour, Int rgb )
{
	colour.rgb = rgb < 0 ? -1 : ( rgb & 0xFFFFFF );
	colour.hue = -1;		// the picker reads its slides off the colour
	colour.shade = 0.5f;
}

/// the colours the power bar has always had: the glass's blue and soft yellow, the classic bar's green and yellow
static Int powerBarDefaultRgb( Int which )
{
	const Bool glass = HudGlass_isOn();
	if( which == POWER_BAR_USED )
		return glass ? 0xFFC21F : 0xEECC28;
	return glass ? 0x3FB8FF : 0x22B23E;
}

Int PowerBar_colour( Int which )
{
	hudLayoutLoad();
	return which >= 0 && which < POWER_BAR_COLOURS ? theHudPowerColour[ which ].rgb : -1;
}

Int PowerBar_shownRgb( Int which )
{
	const Int own = PowerBar_colour( which );
	return own >= 0 ? own : powerBarDefaultRgb( which );
}

void PowerBar_setColour( Int which, Int rgb )
{
	hudLayoutLoad();
	if( which >= 0 && which < POWER_BAR_COLOURS )
		hudColourSet( theHudPowerColour[ which ], rgb );
}

Int PowerBar_colourHue( Int which )
{
	Int hue = 0;
	Real shade = 0.5f;
	if( which >= 0 && which < POWER_BAR_COLOURS )
		hudColourPicker( theHudPowerColour[ which ], PowerBar_shownRgb( which ), &hue, &shade );
	return hue;
}

Real PowerBar_colourShade( Int which )
{
	Int hue = 0;
	Real shade = 0.5f;
	if( which >= 0 && which < POWER_BAR_COLOURS )
		hudColourPicker( theHudPowerColour[ which ], PowerBar_shownRgb( which ), &hue, &shade );
	return shade;
}

void PowerBar_setColourHueShade( Int which, Int hue, Real shade )
{
	hudLayoutLoad();
	if( which >= 0 && which < POWER_BAR_COLOURS )
		hudColourSetHueShade( theHudPowerColour[ which ], hue, shade );
}

Bool PowerBar_ownColours( void )
{
	hudLayoutLoad();
	for( Int c = 0; c < POWER_BAR_COLOURS; c++ )
		if( theHudPowerColour[ c ].rgb >= 0 )
			return TRUE;
	return FALSE;
}

void PowerBar_defaultColours( void )
{
	hudLayoutLoad();
	for( Int c = 0; c < POWER_BAR_COLOURS; c++ )
		hudColourSet( theHudPowerColour[ c ], -1 );
	DEBUG_LOG(( "POWER BAR: its colours back to the defaults\n" ));
}

/// the gauge's colours as they start: the power bar's glass
/// blue for it, and the outline picture's electric blue
static const Int theStrikeGaugeDefaultRgb[ STRIKE_GAUGE_COLOURS ] = { 0x3FB8FF, 0x2B9BFF };

Int StrikeGauge_look( void )
{
	hudLayoutLoad();
	return theHudStrikeGauge.look;
}

void StrikeGauge_setLook( Int look )
{
	hudLayoutLoad();
	theHudStrikeGauge.look = ( ( look % STRIKE_GAUGE_LOOKS ) + STRIKE_GAUGE_LOOKS ) % STRIKE_GAUGE_LOOKS;
}

Int StrikeGauge_icon( void )
{
	hudLayoutLoad();
	return theHudStrikeGauge.icon;
}

void StrikeGauge_setIcon( Int icon )
{
	hudLayoutLoad();
	theHudStrikeGauge.icon = ( ( icon % STRIKE_GAUGE_ICONS ) + STRIKE_GAUGE_ICONS ) % STRIKE_GAUGE_ICONS;
}

Int StrikeGauge_iconOpacity( void )
{
	hudLayoutLoad();
	return theHudStrikeGauge.iconOpacity;
}

void StrikeGauge_setIconOpacity( Int percent )
{
	hudLayoutLoad();
	theHudStrikeGauge.iconOpacity = hudGlassShare( percent );
}

Bool StrikeGauge_outline( void )
{
	hudLayoutLoad();
	return theHudStrikeGauge.outline;
}

void StrikeGauge_setOutline( Bool on )
{
	hudLayoutLoad();
	theHudStrikeGauge.outline = on;
}

Int StrikeGauge_colour( Int which )
{
	hudLayoutLoad();
	return which >= 0 && which < STRIKE_GAUGE_COLOURS ? theHudStrikeGauge.colour[ which ].rgb : -1;
}

Int StrikeGauge_shownRgb( Int which )
{
	const Int own = StrikeGauge_colour( which );
	return own >= 0 ? own : theStrikeGaugeDefaultRgb[ which == STRIKE_GAUGE_OUTLINE ? STRIKE_GAUGE_OUTLINE : STRIKE_GAUGE_COLOUR ];
}

void StrikeGauge_setColour( Int which, Int rgb )
{
	hudLayoutLoad();
	if( which >= 0 && which < STRIKE_GAUGE_COLOURS )
		hudColourSet( theHudStrikeGauge.colour[ which ], rgb );
}

Int StrikeGauge_colourHue( Int which )
{
	Int hue = 0;
	Real shade = 0.5f;
	if( which >= 0 && which < STRIKE_GAUGE_COLOURS )
		hudColourPicker( theHudStrikeGauge.colour[ which ], StrikeGauge_shownRgb( which ), &hue, &shade );
	return hue;
}

Real StrikeGauge_colourShade( Int which )
{
	Int hue = 0;
	Real shade = 0.5f;
	if( which >= 0 && which < STRIKE_GAUGE_COLOURS )
		hudColourPicker( theHudStrikeGauge.colour[ which ], StrikeGauge_shownRgb( which ), &hue, &shade );
	return shade;
}

void StrikeGauge_setColourHueShade( Int which, Int hue, Real shade )
{
	hudLayoutLoad();
	if( which >= 0 && which < STRIKE_GAUGE_COLOURS )
		hudColourSetHueShade( theHudStrikeGauge.colour[ which ], hue, shade );
}

Bool StrikeGauge_ownColours( void )
{
	hudLayoutLoad();
	for( Int c = 0; c < STRIKE_GAUGE_COLOURS; c++ )
		if( theHudStrikeGauge.colour[ c ].rgb >= 0 )
			return TRUE;
	return FALSE;
}

void StrikeGauge_defaultColours( void )
{
	hudLayoutLoad();
	for( Int c = 0; c < STRIKE_GAUGE_COLOURS; c++ )
		hudColourSet( theHudStrikeGauge.colour[ c ], -1 );
}

/// the HUD's own glass as it is now: the command bar's look (with the bars painted, the look last chosen), and the Glass
/// window's settings
static Int hudStrikeGaugeHudGlass( Int setting )
{
	switch( setting )
	{
		case STRIKE_GAUGE_GLASS_LOOK:
		{
			Int look = HudGlass_look( HUD_ELEMENT_COMMAND_BAR );
			if( look < 0 )
				look = HudGlass_chosenLook();
			return look >= 0 && look < GLASS_LOOKS ? look : GLASS_LOOK_ICE;
		}
		case STRIKE_GAUGE_GLASS_BENDING:		return HudGlass_edgeBending();
		case STRIKE_GAUGE_GLASS_DARK:				return HudGlass_darkLayer();
		case STRIKE_GAUGE_GLASS_DARK_EDGE:	return HudGlass_darkEdge();
		case STRIKE_GAUGE_GLASS_FROST:			return HudGlass_frost();
		case STRIKE_GAUGE_GLASS_FROST_EDGE:	return HudGlass_frostEdge();
	}
	return 0;
}

Bool StrikeGauge_ownGlass( void )
{
	hudLayoutLoad();
	return theHudStrikeGauge.ownGlass;
}

void StrikeGauge_setOwnGlass( Bool own )
{
	hudLayoutLoad();
	if( own && !theHudStrikeGauge.ownGlass )
	{
		// its own design starts from the glass it had a moment ago, the HUD's
		for( Int i = 0; i < STRIKE_GAUGE_GLASS_SETTINGS; i++ )
			theHudStrikeGauge.glass[ i ] = hudStrikeGaugeGlassClean( i, hudStrikeGaugeHudGlass( i ) );
	}
	theHudStrikeGauge.ownGlass = own;
}

Int StrikeGauge_glass( Int setting )
{
	hudLayoutLoad();
	if( setting < 0 || setting >= STRIKE_GAUGE_GLASS_SETTINGS )
		return 0;
	return theHudStrikeGauge.ownGlass ? theHudStrikeGauge.glass[ setting ] : hudStrikeGaugeHudGlass( setting );
}

void StrikeGauge_setGlass( Int setting, Int value )
{
	hudLayoutLoad();
	if( setting < 0 || setting >= STRIKE_GAUGE_GLASS_SETTINGS )
		return;
	if( !theHudStrikeGauge.ownGlass )
		StrikeGauge_setOwnGlass( TRUE );
	if( setting == STRIKE_GAUGE_GLASS_LOOK )
		value = ( ( value % GLASS_LOOKS ) + GLASS_LOOKS ) % GLASS_LOOKS;
	else if( setting == STRIKE_GAUGE_GLASS_BENDING )
		value = ( ( value % GLASS_BENDINGS ) + GLASS_BENDINGS ) % GLASS_BENDINGS;
	theHudStrikeGauge.glass[ setting ] = hudStrikeGaugeGlassClean( setting, value );
}

void StrikeGauge_glassPanel( GlassPanel *panel, Int kind )
{
	GlassPanel_init( panel, kind, StrikeGauge_glass( STRIKE_GAUGE_GLASS_LOOK ) );
	if( !StrikeGauge_ownGlass() )
		return;
	panel->own = TRUE;
	panel->ownBending = theHudStrikeGauge.glass[ STRIKE_GAUGE_GLASS_BENDING ];
	panel->ownDark = theHudStrikeGauge.glass[ STRIKE_GAUGE_GLASS_DARK ];
	panel->ownDarkEdge = theHudStrikeGauge.glass[ STRIKE_GAUGE_GLASS_DARK_EDGE ];
	panel->ownFrost = theHudStrikeGauge.glass[ STRIKE_GAUGE_GLASS_FROST ];
	panel->ownFrostEdge = theHudStrikeGauge.glass[ STRIKE_GAUGE_GLASS_FROST_EDGE ];
}

Int StrikeGauge_planesPerGroup( void )
{
	hudLayoutLoad();
	return theHudStrikeGauge.planes;
}

void StrikeGauge_setPlanesPerGroup( Int planes )
{
	hudLayoutLoad();
	theHudStrikeGauge.planes = planes < 1 ? 1 : ( planes > STRIKE_GAUGE_PLANES_MAX ? STRIKE_GAUGE_PLANES_MAX : planes );
}

Int StrikeGauge_show( void )
{
	hudLayoutLoad();
	return theHudStrikeGauge.show;
}

void StrikeGauge_setShow( Int show )
{
	hudLayoutLoad();
	theHudStrikeGauge.show = ( ( show % STRIKE_GAUGE_SHOWS ) + STRIKE_GAUGE_SHOWS ) % STRIKE_GAUGE_SHOWS;
}

Int StrikeGauge_voice( void )
{
	hudLayoutLoad();
	return theHudStrikeGauge.voice;
}

void StrikeGauge_setVoice( Int voice )
{
	hudLayoutLoad();
	const Int count = CountdownVoices_count();
	if( count > 0 )
		theHudStrikeGauge.voice = ( ( voice % count ) + count ) % count;
}

//-------------------------------------------------------------------------------------------------
// (G69) 2026-12-16: the General's Promotions window's lights and its promotion (ControlBar.h), part of the layout as
// the rest: its Edit Mode window sets them, Save keeps them, Revert takes them back
//-------------------------------------------------------------------------------------------------
Bool Promotions_pathGlow( void ) { hudLayoutLoad(); return theHudPromotions.pathGlow; }
void Promotions_setPathGlow( Bool on ) { hudLayoutLoad(); theHudPromotions.pathGlow = on; }
Int Promotions_glowStrength( void ) { hudLayoutLoad(); return theHudPromotions.glowStrength; }
void Promotions_setGlowStrength( Int percent ) { hudLayoutLoad(); theHudPromotions.glowStrength = hudPromotionsClean( percent, 0, 100 ); }
Int Promotions_frameLights( void ) { hudLayoutLoad(); return theHudPromotions.frameLights; }
void Promotions_setFrameLights( Int mode )
{
	hudLayoutLoad();
	theHudPromotions.frameLights = ( ( mode % PROMO_LIGHTS_MODES ) + PROMO_LIGHTS_MODES ) % PROMO_LIGHTS_MODES;
}
Int Promotions_lightsStrength( void ) { hudLayoutLoad(); return theHudPromotions.lightsStrength; }
void Promotions_setLightsStrength( Int percent ) { hudLayoutLoad(); theHudPromotions.lightsStrength = hudPromotionsClean( percent, 0, 100 ); }
Int Promotions_speed( void ) { hudLayoutLoad(); return theHudPromotions.speed; }
void Promotions_setSpeed( Int percent )
{
	hudLayoutLoad();
	theHudPromotions.speed = hudPromotionsClean( percent, PROMO_SPEED_MIN_PERCENT, PROMO_SPEED_MAX_PERCENT );
}
Int Promotions_starSize( void ) { hudLayoutLoad(); return theHudPromotions.starSize; }
void Promotions_setStarSize( Int percent )
{
	hudLayoutLoad();
	theHudPromotions.starSize = hudPromotionsClean( percent, PROMO_STAR_MIN_PERCENT, PROMO_STAR_MAX_PERCENT );
}
Bool Promotions_rankUpGlow( void ) { hudLayoutLoad(); return theHudPromotions.rankUpGlow; }
void Promotions_setRankUpGlow( Bool on )
{
	hudLayoutLoad();
	if( on && !theHudPromotions.rankUpGlow )
		Promotions_previewRankUp( TRUE, FALSE );		// seen as it is turned on, on the window's top star
	theHudPromotions.rankUpGlow = on;
}
Bool Promotions_rankUpSound( void ) { hudLayoutLoad(); return theHudPromotions.rankUpSound; }
void Promotions_setRankUpSound( Bool on )
{
	hudLayoutLoad();
	if( on && !theHudPromotions.rankUpSound )
		Promotions_previewRankUp( FALSE, TRUE );		// heard as it is turned on
	theHudPromotions.rankUpSound = on;
}
Bool Promotions_unspentPulse( void ) { hudLayoutLoad(); return theHudPromotions.unspentPulse; }
void Promotions_setUnspentPulse( Bool on )
{
	hudLayoutLoad();
	if( on && !theHudPromotions.unspentPulse )
		Promotions_previewPulse();		// seen a moment as it is turned on, points to spend or not
	theHudPromotions.unspentPulse = on;
}

Int Promotions_colour( Int which )
{
	hudLayoutLoad();
	return which >= 0 && which < PROMO_COLOURS ? theHudPromotions.colour[ which ].rgb : -1;
}

/// the theme's colour: the one picked for the HUD's theme (or typed), with none the glass's blue under glass (the power bar's),
/// under every other style the side's own (HudTheme_color)
static Int promotionsThemeRgb( void )
{
	Int r = 0, g = 0, b = 0;
	if( HudColor_rgb( HUD_COLOR_THEME, HudColor_choice( HUD_COLOR_THEME ), &r, &g, &b ) )
		return ( r << 16 ) | ( g << 8 ) | b;
	if( HudGlass_menuLook() >= 0 )
		return 0x3FB8FF;
	UnsignedByte cr, cg, cb, ca;
	GameGetColorComponents( HudTheme_color( 0, 255 ), &cr, &cg, &cb, &ca );
	return ( (Int)cr << 16 ) | ( (Int)cg << 8 ) | (Int)cb;
}

Int Promotions_shownRgb( Int which )
{
	const Int own = Promotions_colour( which );
	return own >= 0 ? own : promotionsThemeRgb();
}

void Promotions_setColour( Int which, Int rgb )
{
	hudLayoutLoad();
	if( which >= 0 && which < PROMO_COLOURS )
		hudColourSet( theHudPromotions.colour[ which ], rgb );
}

Int Promotions_colourHue( Int which )
{
	Int hue = 0;
	Real shade = 0.5f;
	if( which >= 0 && which < PROMO_COLOURS )
		hudColourPicker( theHudPromotions.colour[ which ], Promotions_shownRgb( which ), &hue, &shade );
	return hue;
}

Real Promotions_colourShade( Int which )
{
	Int hue = 0;
	Real shade = 0.5f;
	if( which >= 0 && which < PROMO_COLOURS )
		hudColourPicker( theHudPromotions.colour[ which ], Promotions_shownRgb( which ), &hue, &shade );
	return shade;
}

void Promotions_setColourHueShade( Int which, Int hue, Real shade )
{
	hudLayoutLoad();
	if( which >= 0 && which < PROMO_COLOURS )
		hudColourSetHueShade( theHudPromotions.colour[ which ], hue, shade );
}

Bool Promotions_ownColours( void )
{
	hudLayoutLoad();
	for( Int c = 0; c < PROMO_COLOURS; c++ )
		if( theHudPromotions.colour[ c ].rgb >= 0 )
			return TRUE;
	return FALSE;
}

void Promotions_defaultColours( void )
{
	hudLayoutLoad();
	for( Int c = 0; c < PROMO_COLOURS; c++ )
		hudColourSet( theHudPromotions.colour[ c ], -1 );
}

/// (lg5) the glass power bar: its fill in the well, then "bolt 80 / 80 (86)" beside it; FALSE when not glass
Bool HudGlass_drawPower( Int consumption, Int production, Int pendingConsumption, Int pendingProduction )
{
	if( TheControlBar == NULL || !HudGlass_isOn() )
		return FALSE;
	return TheControlBar->drawGlassPower( consumption, production, pendingConsumption, pendingProduction );
}

void PowerBar_units( Int consumption, Int production, Int *used, Int *over, Int *state )
{
	*used = 0;
	*over = 0;
	*state = 0;
	if( consumption < 0 )
		consumption = 0;
	if( production <= 0 )
	{
		// no power at all: grey, unless something wants power that is not there
		if( consumption > 0 )
		{
			*used = POWER_BAR_CAPACITY_UNITS;
			*over = POWER_BAR_BUFFER_UNITS;
			*state = 2;
		}
		return;
	}
	// rounded up, so that any power used shows, and 1/3 is 34
	if( consumption > 0 )
		*used = MIN( (Int)POWER_BAR_CAPACITY_UNITS, (Int)( ( (Int64)consumption * 100 + production - 1 ) / production ) );
	if( consumption > production )
	{
		*over = MIN( (Int)POWER_BAR_BUFFER_UNITS, (Int)( ( (Int64)( consumption - production ) * 100 + production - 1 ) / production ) );
		*state = 2;
	}
	else
		*state = 1;
}

Real PowerBar_alarmPulse( void )
{
	const Real phase = (Real)( clock() % ( CLOCKS_PER_SEC / 2 ) ) / (Real)( CLOCKS_PER_SEC / 2 );
	return 0.8f + 0.2f * cosf( 2.0f * PI * phase );
}

/// (G60) colour 0xAARRGGBB with its alpha times 'share' (0..1)
static UnsignedInt powerBarFade( UnsignedInt colour, Real share )
{
	const UnsignedInt a = (UnsignedInt)REAL_TO_INT_FLOOR( (Real)( colour >> 24 ) * MAX( 0.0f, MIN( 1.0f, share ) ) + 0.5f );
	return ( colour & 0x00FFFFFFu ) | ( a << 24 );
}

/// (G61) 0xRRGGBB a share of the way to white (its alpha bits, if any, dropped)
static UnsignedInt powerBarLighten( UnsignedInt rgb, Real share )
{
	UnsignedInt out = 0;
	for( Int k = 0; k < 3; k++ )
	{
		const Int c = (Int)( ( rgb >> ( 8 * k ) ) & 255 );
		out |= (UnsignedInt)( ( c + REAL_TO_INT_FLOOR( ( 255 - c ) * share + 0.5f ) ) & 255 ) << ( 8 * k );
	}
	return out;
}

/// (G60) colour 0xAARRGGBB with red, green and blue times 'share' (0..1), its alpha kept
static UnsignedInt powerBarDim( UnsignedInt colour, Real share )
{
	UnsignedInt out = colour & 0xFF000000u;
	for( Int k = 0; k < 3; k++ )
	{
		const UnsignedInt c = ( colour >> ( 8 * k ) ) & 255;
		out |= ( (UnsignedInt)REAL_TO_INT_FLOOR( c * MAX( 0.0f, MIN( 1.0f, share ) ) + 0.5f ) & 255 ) << ( 8 * k );
	}
	return out;
}

/** (G60) The part [fromX, toX) of the rounded bar 'whole', in the gradient that runs from 'from' to 'to' along the whole
	* bar: its round ends where they fall in the part, a straight edge where the part stops inside it.  So the yellow
	* laid over the blue keeps the blue's round left end and stops square where the power used stops. */
static void glassBarPart( const IRegion2D &whole, Int fromX, Int toX, UnsignedInt from, UnsignedInt to )
{
	if( TheDisplay == NULL || whole.width() <= 0 || whole.height() <= 0 )
		return;
	fromX = MAX( fromX, whole.lo.x );
	toX = MIN( toX, whole.hi.x );
	const Int length = whole.width();
	const Int thick = whole.height();
	const Real radius = thick * 0.5f;
	Int at = fromX - whole.lo.x;
	const Int end = toX - whole.lo.x;
	while( at < end )
	{
		const Bool inEnd = at < radius || at >= length - radius;
		const Int step = MIN( inEnd ? 1 : 4, end - at );
		const Real mid = at + step * 0.5f;
		Real inset = 0.0f;
		const Real fromEnd = MIN( mid, length - mid );
		if( fromEnd < radius )
		{
			const Real dy = radius - fromEnd;
			inset = radius - sqrtf( MAX( 0.0f, radius * radius - dy * dy ) );
		}
		const Real t = length > 1 ? mid / (Real)length : 0.0f;
		Int c[ 4 ];
		for( Int k = 0; k < 4; k++ )
		{
			const Int a = (Int)( ( from >> ( 8 * k ) ) & 255 ), b = (Int)( ( to >> ( 8 * k ) ) & 255 );
			c[ k ] = a + REAL_TO_INT_FLOOR( ( b - a ) * t + 0.5f );
		}
		const Color colour = GameMakeColor( c[ 2 ], c[ 1 ], c[ 0 ], c[ 3 ] );
		const Int in = REAL_TO_INT_FLOOR( inset + 0.5f );
		if( thick - 2 * in > 0 )
			TheDisplay->drawFillRect( whole.lo.x + at, whole.lo.y + in, step, thick - 2 * in, colour );
		at += step;
	}
}

Bool ControlBar::drawGlassPower( Int consumption, Int production, Int pendingConsumption, Int pendingProduction )
{
	const Int look = HudGlass_look( HUD_ELEMENT_COMMAND_BAR );
	HudGlassGeometry g;
	if( look < 0 || !glassGeometry( CB_PANEL_CENTER, &g ) || !g.power )
		return look >= 0;
	const Real px = g.px;
	const IRegion2D &w = g.powerBox;
	{
		/* (G60) 2026-12-14, the power bar (PowerBar_units): the well holds ten parts for the power there is
			 and, a little apart at its right end, one more part, the buffer.  Power there: the ten parts are the glass's
			 blue; what is used lies over it as a soft yellow from the left, rounded up to the hundredth, with a white mark
			 where it stops.  No power: the parts are grey.  More used than there is: the bar goes red, beating twice a
			 second, and the buffer fills red by how far past (a tenth of the buffer for every hundredth over, all of it at
			 a tenth or more).  The figures stay in the middle as they were. */
		Int used = 0, over = 0, state = 0;
		PowerBar_units( consumption, production, &used, &over, &state );
		const Int inset = REAL_TO_INT_FLOOR( 1.5f * px + 0.5f );
		const Int x0 = w.lo.x + inset, x1 = w.hi.x - inset;
		const Int y0 = w.lo.y + inset, y1 = w.hi.y - inset;
		const Int gap = MAX( 2, REAL_TO_INT_FLOOR( 2.0f * px + 0.5f ) );
		const Int usable = ( x1 - x0 ) - gap;
		if( usable > 20 && y1 > y0 )
		{
			const Int mainLength = ( usable * POWER_BAR_CAPACITY_UNITS ) / POWER_BAR_UNITS;
			IRegion2D bar, buffer;
			bar.lo.x = x0;
			bar.lo.y = y0;
			bar.hi.x = x0 + mainLength;
			bar.hi.y = y1;
			buffer.lo.x = bar.hi.x + gap;
			buffer.lo.y = y0;
			buffer.hi.x = x1;
			buffer.hi.y = y1;
			const Real pulse = state == 2 ? PowerBar_alarmPulse() : 1.0f;
			// where a count of hundredths ends along the ten parts, and along the buffer
			const Int usedX = bar.lo.x + ( bar.width() * used + POWER_BAR_CAPACITY_UNITS / 2 ) / POWER_BAR_CAPACITY_UNITS;
			const Int overX = buffer.lo.x + ( buffer.width() * over + POWER_BAR_BUFFER_UNITS / 2 ) / POWER_BAR_BUFFER_UNITS;

			// the buffer's empty glass: always there, faint, so the bar's end is seen
			glassBarPart( buffer, buffer.lo.x, buffer.hi.x, 0x2E8A98A8u, 0x2EB8C4D0u );
			if( state == 0 )
				glassBarPart( bar, bar.lo.x, bar.hi.x, 0xB06A727Cu, 0xB09AA3ADu );		// grey: no power
			else if( state == 1 )
			{
				// (G61) in the player's own colours where he picked them (PowerBar_colour), with the defaults' light along the bar:
				// the capacity's gradient runs from its colour to it two thirds lighter, what is used's to it half lighter
				const Int capacityOwn = PowerBar_colour( POWER_BAR_CAPACITY ), usedOwn = PowerBar_colour( POWER_BAR_USED );
				if( capacityOwn < 0 )
					glassBarPart( bar, bar.lo.x, bar.hi.x, 0xFF3FB8FFu, 0xFFBFF1FFu );		// the blue: the power there is
				else
					glassBarPart( bar, bar.lo.x, bar.hi.x, 0xFF000000u | (UnsignedInt)capacityOwn,
												0xFF000000u | powerBarLighten( (UnsignedInt)capacityOwn, 0.65f ) );
				if( used > 0 )
				{
					if( usedOwn < 0 )
						glassBarPart( bar, bar.lo.x, usedX, 0x9CFFC21Fu, 0x9CFFE680u );	// the soft yellow: what is used
					else
						glassBarPart( bar, bar.lo.x, usedX, 0x9C000000u | (UnsignedInt)usedOwn, 0x9C000000u | powerBarLighten( (UnsignedInt)usedOwn, 0.5f ) );
				}
			}
			else
			{
				glassBarPart( bar, bar.lo.x, bar.hi.x, powerBarDim( 0xFFFF3B30u, pulse ), powerBarDim( 0xFFFF9A8Fu, pulse ) );
				if( over > 0 )
					glassBarPart( buffer, buffer.lo.x, overX, powerBarDim( 0xFFFF3B30u, pulse ), powerBarDim( 0xFFFF7060u, pulse ) );
			}
			// the ten parts: a thin dark line at every tenth, inside the bar's shape
			const UnsignedInt line = state == 0 ? 0x50000000u : 0x58081420u;
			for( Int p = 1; p < 10; p++ )
			{
				const Int lx = bar.lo.x + ( bar.width() * p + 5 ) / 10;
				glassBarPart( bar, lx, lx + MAX( 1, REAL_TO_INT_FLOOR( px + 0.5f ) ), line, line );
			}
			// the mark where the power used stops: white, with a soft edge each side
			if( state == 1 && used > 0 )
			{
				const Int mw = MAX( 2, REAL_TO_INT_FLOOR( 2.0f * px + 0.5f ) );
				const Int mx = MAX( bar.lo.x, MIN( bar.hi.x - mw, usedX - mw / 2 ) );
				glassBarPart( bar, mx - mw, mx, 0x50FFFFFFu, 0x50FFFFFFu );
				glassBarPart( bar, mx, mx + mw, 0xF4FFFFFFu, 0xF4FFFFFFu );
				glassBarPart( bar, mx + mw, mx + 2 * mw, 0x50FFFFFFu, 0x50FFFFFFu );
			}
		}
	}
	// the figures: (2026-12-04) "bolt 80 / 80 (86)" in the middle
	// of the bar's own well, across and up and down, on a soft pill
	// of their own so they read over its blue, yellow or red fill at any dark layer - a dark pill under the light writing,
	// a pale one under the Light look's dark writing.  The room right of the bar where they stood is clear glass now
	static HudGlassText now = { NULL, NULL, NULL, UnicodeString() };
	static HudGlassText later = { NULL, NULL, NULL, UnicodeString() };
	// (2026-12-05) their size, and how much of the dark backing behind
	// them is seen, are the player's to choose: 'fx' is a picture's pixel
	// at the figures' own size (HudGlass_powerTextSize: the bolt, the lettering, the gaps and the backing all go by it, the
	// group still in the bar's middle), and the backing's two pills are as opaque as HudGlass_powerBacking says, none at 0.
	// At 100% and 100% everything is exactly as it was
	const Real fx = px * ( (Real)HudGlass_powerTextSize() / 100.0f );
	const Int backingShare = HudGlass_powerBacking();
	UnicodeString figures;
	figures.format( u"%d / %d", consumption, production );
	DisplayString *a = glassText( now, GlassFont_get( 16.0f * fx, 700 ), figures );
	if( a == NULL )
		return TRUE;
	// (2026-12-05 G5) what will be used goes on the left, what there will be on the right - "(847) 637 / 445
	// (690)", each next to the figure it changes - not both after them
	static HudGlassText sooner = { NULL, NULL, NULL, UnicodeString() };
	UnicodeString before, after;
	if( pendingConsumption > 0 )
		before.format( u"(%d)", consumption + pendingConsumption );
	if( pendingProduction > 0 )
		after.format( u"(%d)", production + pendingProduction );
	DisplayString *b = after.isEmpty() ? NULL : glassText( later, GlassFont_get( 14.0f * fx, 600 ), after );
	DisplayString *c = before.isEmpty() ? NULL : glassText( sooner, GlassFont_get( 14.0f * fx, 600 ), before );
	Int aw = 0, ah = 0, bw = 0, bh = 0, cw = 0, ch = 0;
	a->getSize( &aw, &ah );
	if( b != NULL )
		b->getSize( &bw, &bh );
	if( c != NULL )
		c->getSize( &cw, &ch );
	const Real bolt = 16.0f * fx, boltGap = 5.0f * fx, laterGap = 7.0f * fx;
	const Real total = bolt + boltGap + ( c != NULL ? cw + laterGap : 0.0f ) + aw + ( b != NULL ? laterGap + bw : 0.0f );
	const Real cx = ( w.lo.x + w.hi.x ) * 0.5f, cy = ( w.lo.y + w.hi.y ) * 0.5f;
	const UnsignedInt ink = GlassLook_ink( look );
	const Bool darkInk = ( ( ink >> 16 ) & 0xFF ) * 299 + ( ( ink >> 8 ) & 0xFF ) * 587 + ( ink & 0xFF ) * 114 < 128000u;
	const UnsignedInt backing = darkInk ? 0x00F4F7FAu : 0x00060C16u;
	const Real halfW = total * 0.5f + 10.0f * fx, halfH = ah * 0.5f + 1.0f * fx, soft = 1.5f * fx;
	const IRegion2D outer = glassBox( cx - halfW - soft, cy - halfH - soft, cx + halfW + soft, cy + halfH + soft );
	if( backingShare > 0 )
	{
		const UnsignedInt outerAlpha = (UnsignedInt)( ( 0x3A * backingShare + 50 ) / 100 );		// 100%: 0x3A and 0xA8, as they were
		const UnsignedInt innerAlpha = (UnsignedInt)( ( 0xA8 * backingShare + 50 ) / 100 );
		glassPill( outer, backing | ( outerAlpha << 24 ) );
		glassPill( glassBox( cx - halfW, cy - halfH, cx + halfW, cy + halfH ), backing | ( innerAlpha << 24 ) );
	}
	// where they stand, for Edit Mode: a click there picks the Command Bar (reportHudPieces)
	theGlassPowerFigures = outer;
	theGlassPowerFiguresAt = theHudReportClock;
	Real x = cx - total * 0.5f;
	glassIcon( "Bolt", x + bolt * 0.5f, cy, bolt, bolt, darkInk ? 0xFFB07800u : 0xFFFFD21Fu );
	x += bolt + boltGap;
	if( c != NULL )
	{
		GlassText_draw( c, REAL_TO_INT_FLOOR( x + 0.5f ), REAL_TO_INT_FLOOR( cy - ch * 0.5f + 0.5f ), GlassLook_subInk( look ) );
		x += cw + laterGap;
	}
	GlassText_draw( a, REAL_TO_INT_FLOOR( x + 0.5f ), REAL_TO_INT_FLOOR( cy - ah * 0.5f + 0.5f ), ink );	// the first of the two figures
	if( b != NULL )
		GlassText_draw( b, REAL_TO_INT_FLOOR( x + aw + laterGap + 0.5f ), REAL_TO_INT_FLOOR( cy - bh * 0.5f + 0.5f ), GlassLook_subInk( look ) );
	return TRUE;
}

/// where a glass piece's slide button stands (the pictures' round button in the frame), FALSE: not a glass piece
Bool HudGlass_slidePlace( Int which, Int *cx, Int *cy, Int *size, Int *edgeLo, Int *edgeHi )
{
	if( TheControlBar == NULL || which < 0 || which > 2 || HudGlass_look( HUD_ELEMENT_MINIMAP + which ) < 0 )
		return FALSE;
	HudGlassGeometry g;
	if( !TheControlBar->glassGeometry( ControlBar::CB_PANEL_LEFT + which, &g ) || !g.slide )
		return FALSE;
	*cx = REAL_TO_INT_FLOOR( g.slideX + 0.5f );
	*cy = REAL_TO_INT_FLOOR( g.slideY + 0.5f );
	*size = MAX( 8, REAL_TO_INT_FLOOR( g.slideR * 2.0f + 0.5f ) );
	*edgeLo = g.slideLo;
	*edgeHi = g.slideHi;
	return TRUE;
}

/// (2026-12-04) the minimap slid all the way down leaves only the button in sight
/// that brings it back up.  In glass its slide button stands in the strip of glass
/// over the radar's well (glassGeometry), so its line is the radar's top: at 100% the radar is under the screen's edge
/// and only that strip shows, the button and the attack lamp in it.  The radar's top in design units from what
/// layoutPanels laid out (never from where the windows stand now: this is asked while it lays them out), so hudDropFull
/// sizes and moves it with the piece as it does the other styles' lines; where the scheme has a radar frame (the
/// observer's), fitRadarToMap stands the radar on its block under the frame's top, and so does this.  The command bar
/// and the selection bar keep their slide as it is.
static Bool hudGlassDropStop( Int piece, Real *designY )
{
	if( piece != ControlBar::CB_PANEL_LEFT || TheWindowManager == NULL || TheControlBar == NULL
			|| HudGlass_look( HUD_ELEMENT_MINIMAP ) < 0 )
		return FALSE;
	static const NameKeyType radarID = NAMEKEY( "ControlBar.wnd:LeftHUD" );
	static const NameKeyType blockID = NAMEKEY( "ControlBar.wnd:ControlBarProBlockInputRadar" );
	GameWindow *radar = TheWindowManager->winGetWindowFromId( NULL, radarID );
	ControlBarPanelPlacementMap::const_iterator it = radar ? theControlBarPlacement.find( radar ) : theControlBarPlacement.end();
	if( it == theControlBarPlacement.end() || !it->second.known )
		return FALSE;
	Real top = it->second.designY;
	ControlBarSchemeManager *manager = TheControlBar->getControlBarSchemeManager();
	const Image *const *frame = manager ? manager->getRadarFrame() : NULL;
	GameWindow *block = TheWindowManager->winGetWindowFromId( NULL, blockID );
	ControlBarPanelPlacementMap::const_iterator under = block ? theControlBarPlacement.find( block ) : theControlBarPlacement.end();
	if( frame != NULL && frame[ ControlBarScheme::FRAME_TL ] != NULL && under != theControlBarPlacement.end() && under->second.known )
		top = MAX( top, under->second.designY + frame[ ControlBarScheme::FRAME_TL ]->getImageHeight() * CONTROL_BAR_DESIGN_H / 1080.0f );
	*designY = top;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-04) Frosted Glass: none of ControlBar Pro's own pictures are
	* seen in it.  The windows that draw ControlBar Pro's own pictures - the
	* striped panel under the construction, timer and beacon panes, the selection screen's grid behind the portrait and the
	* build queue, the watcher's panel and its back button - draw nothing while their piece wears glass: the glass is
	* there instead (glassGeometry, drawGlassPiece).  So do the countdown, the timer's words and its bar, which the glass
	* writes in its own lettering, and an empty entry of the build queue, which would show the scheme's empty button
	* picture in its glass well.  Each of them draws through glassHiddenDraw, which goes on to the window's own draw under
	* every other bar style; initWindows hands them over, each time the bar's windows are made. */
//-------------------------------------------------------------------------------------------------
struct HudGlassHidden
{
	GameWindow *win;
	GameWinDrawFunc own;
	Int element;
	Bool whileEmpty;											///< hidden only while it is disabled: a build queue entry with nothing in it
};
enum { HUD_GLASS_HIDDEN_MAX = 24 };
static HudGlassHidden theGlassHidden[ HUD_GLASS_HIDDEN_MAX ];
static Int theGlassHiddenCount = 0;

static void glassHiddenDraw( GameWindow *window, WinInstanceData *instData )
{
	for( Int i = 0; i < theGlassHiddenCount; i++ )
	{
		const HudGlassHidden &h = theGlassHidden[ i ];
		if( h.win != window )
			continue;
		const Bool hidden = HudGlass_look( h.element ) >= 0 && ( !h.whileEmpty || !BitTest( window->winGetStatus(), WIN_STATUS_ENABLED ) );
		if( !hidden && h.own != NULL )
			h.own( window, instData );
		return;
	}
}

static void glassHideFromGlass( void )
{
	static const struct { const char *name; Int element; Bool whileEmpty; } hidden[] =
	{
		{ "ControlBar.wnd:ControlBarProOverlayConstruction", HUD_ELEMENT_COMMAND_BAR, FALSE },
		{ "ControlBar.wnd:ControlBarProOverlayOCLTimer", HUD_ELEMENT_COMMAND_BAR, FALSE },
		{ "ControlBar.wnd:ControlBarProOverlayBeacon", HUD_ELEMENT_COMMAND_BAR, FALSE },
		{ "ControlBar.wnd:UnderConstructionDesc", HUD_ELEMENT_COMMAND_BAR, FALSE },
		{ "ControlBar.wnd:OCLTimerStaticText", HUD_ELEMENT_COMMAND_BAR, FALSE },
		{ "ControlBar.wnd:OCLTimerProgressBar", HUD_ELEMENT_COMMAND_BAR, FALSE },
		{ "ControlBar.wnd:ProductionQueueWindow", HUD_ELEMENT_SELECTION_BAR, FALSE },
		{ "ControlBar.wnd:WinUnitSelected", HUD_ELEMENT_SELECTION_BAR, FALSE },
		{ "ControlBar.wnd:ButtonQueue01", HUD_ELEMENT_SELECTION_BAR, TRUE },
		{ "ControlBar.wnd:ButtonQueue02", HUD_ELEMENT_SELECTION_BAR, TRUE },
		{ "ControlBar.wnd:ButtonQueue03", HUD_ELEMENT_SELECTION_BAR, TRUE },
		{ "ControlBar.wnd:ButtonQueue04", HUD_ELEMENT_SELECTION_BAR, TRUE },
		{ "ControlBar.wnd:ButtonQueue05", HUD_ELEMENT_SELECTION_BAR, TRUE },
		{ "ControlBar.wnd:ButtonQueue06", HUD_ELEMENT_SELECTION_BAR, TRUE },
		{ "ControlBar.wnd:ButtonQueue07", HUD_ELEMENT_SELECTION_BAR, TRUE },
		{ "ControlBar.wnd:ButtonQueue08", HUD_ELEMENT_SELECTION_BAR, TRUE },
		{ "ControlBar.wnd:ButtonQueue09", HUD_ELEMENT_SELECTION_BAR, TRUE },
		{ "ControlBar.wnd:WinGeneralPortrait", HUD_ELEMENT_MINIMAP, FALSE },
		{ "ControlBar.wnd:ButtonCancel", HUD_ELEMENT_MINIMAP, FALSE },
	};
	// a window handed over before keeps the own draw it was handed over with
	HudGlassHidden before[ HUD_GLASS_HIDDEN_MAX ];
	const Int beforeCount = theGlassHiddenCount;
	for( Int i = 0; i < beforeCount; i++ )
		before[ i ] = theGlassHidden[ i ];
	theGlassHiddenCount = 0;
	for( Int i = 0; i < (Int)( sizeof( hidden ) / sizeof( hidden[ 0 ] ) ) && theGlassHiddenCount < HUD_GLASS_HIDDEN_MAX; i++ )
	{
		GameWindow *win = glassNamed( hidden[ i ].name );
		if( win == NULL )
			continue;
		GameWinDrawFunc own = win->winGetDrawFunc();
		if( own == glassHiddenDraw )
		{
			own = NULL;
			for( Int k = 0; k < beforeCount; k++ )
				if( before[ k ].win == win )
					own = before[ k ].own;
		}
		if( own == NULL )
			continue;
		HudGlassHidden &h = theGlassHidden[ theGlassHiddenCount++ ];
		h.win = win;
		h.own = own;
		h.element = hidden[ i ].element;
		h.whileEmpty = hidden[ i ].whileEmpty;
		win->winSetDrawFunc( glassHiddenDraw );
	}
}

//-------------------------------------------------------------------------------------------------
GameFont *ControlBar_unscaledFont( GameWindow *window )
{
	if( window == NULL )
		return NULL;
	GameFont *now = window->winGetFont();
	ControlBarPanelPlacementMap::const_iterator it = theControlBarPlacement.find( window );
	if( it != theControlBarPlacement.end() && it->second.appliedFont == now && it->second.baseFont != NULL )
		return it->second.baseFont;
	return now;
}

/// every place layoutPanels remembers for a window and everything under it, moved across by dx
static void shiftPlaces( GameWindow *window, Int dx )
{
	ControlBarPanelPlacementMap::iterator place = theControlBarPlacement.find( window );
	if( place != theControlBarPlacement.end() )
		place->second.placedX += dx;
	for( GameWindow *child = window->winGetChild(); child; child = child->winGetNext() )
		shiftPlaces( child, dx );
}

//-------------------------------------------------------------------------------------------------
/** A window and everything under it moved across by dx, with their remembered places, so the next
	* layout reads them as where it left them and starts from their authored rectangles again.
	* placeWindowAt keeps the children where they stood; this takes them along. */
//-------------------------------------------------------------------------------------------------
static void shiftWindowTree( GameWindow *window, Int dx )
{
	if( dx == 0 )
		return;
	Int x = 0, y = 0;
	window->winGetPosition( &x, &y );
	window->winSetPosition( x + dx, y );
	shiftPlaces( window, dx );
}

//-------------------------------------------------------------------------------------------------
/** layoutPanels stands the radar in its square box.  A scheme with a radar frame then gives the
	* window the map's own shape at a fixed height, pinned to the box's bottom left where the bar
	* meets the corner of the screen: Radar::findDrawPositions then finds nothing to letterbox and a
	* click maps to the world through the same arithmetic as before.  The blocker becomes the frame
	* round it, which ControlBarSchemeManager::drawPainting draws, and the under-attack lamp at the
	* radar's top right goes where that corner went.
	*
	* 'fromLayout' is layoutPanels having just put the three windows back where the square box has
	* them, which is remembered against the bar's frame.  A new map without a new layout (update)
	* fits from what was remembered, so it never has to lay the bar out again under a slide or a
	* minimised stage. */
//-------------------------------------------------------------------------------------------------
void ControlBar::fitRadarToMap( Bool fromLayout )
{
	static NameKeyType radarID = NAMEKEY( "ControlBar.wnd:LeftHUD" );
	static NameKeyType blockID = NAMEKEY( "ControlBar.wnd:ControlBarProBlockInputRadar" );
	static NameKeyType listID = NAMEKEY( "ControlBar.wnd:ObserverPlayerListWindow" );
	static NameKeyType infoID = NAMEKEY( "ControlBar.wnd:ObserverPlayerInfoWindow" );
	static NameKeyType optionsID = NAMEKEY( "ControlBar.wnd:ButtonOptions" );
	static NameKeyType chatID = NAMEKEY( "ControlBar.wnd:PopupCommunicator" );
	GameWindow *const windows[ RADAR_FIT_COUNT ] =
	{
		TheWindowManager->winGetWindowFromId( NULL, radarID ),
		TheWindowManager->winGetWindowFromId( NULL, blockID ),
		m_radarAttackGlowWindow,
		TheWindowManager->winGetWindowFromId( NULL, listID ),
		TheWindowManager->winGetWindowFromId( NULL, infoID ),
		TheWindowManager->winGetWindowFromId( NULL, optionsID ),
		TheWindowManager->winGetWindowFromId( NULL, chatID ),
	};
	GameWindow *parent = m_contextParent[ CP_MASTER ];
	if( parent == NULL || windows[ RADAR_FIT_RADAR ] == NULL )
		return;
	ICoord2D origin;
	parent->winGetScreenPosition( &origin.x, &origin.y );

	if( fromLayout )
	{
		// the layout has just put the column back where the square map has it
		m_radarColumnShift = 0;
		for( Int i = 0; i < RADAR_FIT_COUNT; i++ )
		{
			if( windows[ i ] == NULL )
				continue;
			IRegion2D &r = m_radarFitBox[ i ];
			windows[ i ]->winGetScreenPosition( &r.lo.x, &r.lo.y );
			windows[ i ]->winGetSize( &r.hi.x, &r.hi.y );
			r.hi.x += r.lo.x - origin.x;
			r.hi.y += r.lo.y - origin.y;
			r.lo.x -= origin.x;
			r.lo.y -= origin.y;
		}
	}

	// ControlBar::init lays the bar out before GameEngine::init makes the radar; update() fits it then
	if( TheRadar == NULL )
		return;
	const Region3D *extent = TheRadar->getMapExtent();
	m_radarFitWidth = extent->width();
	m_radarFitHeight = extent->height();

	// between maps there is no extent; a scheme without a frame keeps the square well
	const Image *const *frame = m_controlBarSchemeManager ? m_controlBarSchemeManager->getRadarFrame() : NULL;
	if( frame == NULL || m_radarFitWidth <= 0.0f || m_radarFitHeight <= 0.0f )
		return;

	IRegion2D box[ RADAR_FIT_COUNT ];
	for( Int i = 0; i < RADAR_FIT_COUNT; i++ )
	{
		box[ i ] = m_radarFitBox[ i ];
		box[ i ].lo.x += origin.x;
		box[ i ].hi.x += origin.x;
		box[ i ].lo.y += origin.y;
		box[ i ].hi.y += origin.y;
	}

	//
	// The radar's height never changes with the map: the frame stands on the scheme's radar block
	// (BlockRadar, or ControlBar.wnd's blocker where the scheme names none, the observer's 740 that
	// its column starts at), and never above the square.  The map's shape only sets the width, which
	// grows right from the square's left edge.  It stops where what rides on its right meets the next
	// piece of the bar: a side's frame at the command plate's blocker, the observer's player panel at
	// the selection's.  A map wider than that room is letterboxed by Radar::findDrawPositions inside
	// the frame instead.
	//
	// W3DLeftHUDDraw paints the radar a pixel inside the window, so it is the inside that takes the
	// map's shape; rounded, so Radar::findDrawPositions finds under a pixel to letterbox and draws none
	//
	enum { RADAR_BEZEL = 1 };
	static NameKeyType productionID = NAMEKEY( "ControlBar.wnd:ControlBarProBlockInputProduction" );
	static NameKeyType upgradesID = NAMEKEY( "ControlBar.wnd:ControlBarProBlockInputUpgrades" );
	const Bool observer = m_controlBarSchemeManager->getCurrentSide().compareNoCase( "Observer" ) == 0;
	const IRegion2D &square = box[ RADAR_FIT_RADAR ];
	IRegion2D squareOuter;
	ControlBarSchemeManager::radarFrameRect( frame, square, &squareOuter );
	IRegion2D fit;
	fit.lo.x = square.lo.x;
	fit.lo.y = MAX( square.lo.y, box[ RADAR_FIT_BLOCK ].lo.y + square.lo.y - squareOuter.lo.y );
	fit.hi.y = square.hi.y;
	const Int insideHeight = fit.hi.y - fit.lo.y - 2 * RADAR_BEZEL;

	Int room = 0;
	GameWindow *next = TheWindowManager->winGetWindowFromId( NULL, observer ? upgradesID : productionID );
	if( next != NULL && ( !observer || windows[ RADAR_FIT_INFO ] != NULL ) )
	{
		ICoord2D at;
		next->winGetScreenPosition( &at.x, &at.y );
		const Int rightEdge = observer ? box[ RADAR_FIT_INFO ].hi.x : squareOuter.hi.x;
		// HUD Edit Mode: what the bar leaves at its own places and sizes, at the radar's size, so the map
		// keeps its shape wherever the pieces have been moved; with none moved, the same subtraction
		const Real dispW = (Real)TheDisplay->getWidth(), dispH = (Real)TheDisplay->getHeight();
		const Int nextPanel = observer ? CB_PANEL_RIGHT : CB_PANEL_CENTER;
		const HudCarry nextCarry = HudLayout_carry( HUD_ELEMENT_MINIMAP + nextPanel, dispW * thePanelAnchorFraction[ nextPanel ], dispH );
		const HudCarry leftCarry = HudLayout_carry( HUD_ELEMENT_MINIMAP, dispW * thePanelAnchorFraction[ CB_PANEL_LEFT ], dispH );
		if( nextCarry.isIdentity() && leftCarry.isIdentity() )
			room = MAX( 0, at.x - rightEdge );
		else
			room = MAX( 0, REAL_TO_INT_FLOOR( ( nextCarry.backX( (Real)at.x ) - leftCarry.backX( (Real)rightEdge ) ) * leftCarry.k + 0.5f ) );
	}
	//
	// A wide map also stops at 4:3 of the inside height, room or not: a 2:1 map stretched the radar
	// across half the bar and pushed everything riding on its right with it. Past that the map is
	// letterboxed with black bands top and bottom, as a map wider than the room already was
	//
	static const Real RADAR_MAX_ASPECT = 4.0f / 3.0f;
	const Int insideWidth = MIN( MIN( REAL_TO_INT( insideHeight * m_radarFitWidth / m_radarFitHeight + 0.5f ),
		REAL_TO_INT( insideHeight * RADAR_MAX_ASPECT + 0.5f ) ),
		square.hi.x - square.lo.x - 2 * RADAR_BEZEL + room );
	fit.hi.x = square.lo.x + insideWidth + 2 * RADAR_BEZEL;
	placeWindowAt( windows[ RADAR_FIT_RADAR ], fit );

	IRegion2D outer;
	ControlBarSchemeManager::radarFrameRect( frame, fit, &outer );
	placeWindowAt( windows[ RADAR_FIT_BLOCK ], outer );

	IRegion2D lamp = box[ RADAR_FIT_LAMP ];
	const Int dx = fit.hi.x - square.hi.x, dy = fit.lo.y - square.lo.y;
	lamp.lo.x += dx;
	lamp.hi.x += dx;
	lamp.lo.y += dy;
	lamp.hi.y += dy;
	placeWindowAt( windows[ RADAR_FIT_LAMP ], lamp );

	//
	// The observer's column stands against the frame's right edge, so a tall map's narrower frame
	// takes the column, its plate (drawPainting) and everything on it left with it, and a wide map's
	// wider one right.  The frame's top is the column's, so it only ever moves across.  A side's
	// Options and Chat stand in the middle plate and stay.
	//
	if( !observer )
		return;
	m_radarColumnShift = outer.hi.x - squareOuter.hi.x;
	for( Int i = RADAR_FIT_COLUMN_FIRST; i < RADAR_FIT_COUNT; i++ )
	{
		if( windows[ i ] == NULL )
			continue;
		ICoord2D at;
		windows[ i ]->winGetScreenPosition( &at.x, &at.y );
		shiftWindowTree( windows[ i ], box[ i ].lo.x + m_radarColumnShift - at.x );
	}
}

//-------------------------------------------------------------------------------------------------
/** Initialzie the control bar, this is our interface to the context sinsitive GUI */
//-------------------------------------------------------------------------------------------------
void ControlBar::init( void )
{
	m_sideSelectAnimateDown = FALSE;

	// TheCommandStore loaded the buttons and sets before the game logic existed; their images are ours
	postProcessCommands();

	// Init the scheme manager, this will call it's won INI init funciton.
	m_controlBarSchemeManager = NEW ControlBarSchemeManager;
	m_controlBarSchemeManager->init();

	//Added this check because the builder uses the ControlBar, but doesn't care about
	//the GUI.
	if( TheWindowManager )
		initWindows();

}  // end init

//-------------------------------------------------------------------------------------------------
/** (2026-12-05) The General's Promotions window as initWindows laid it out - EA's place and size at the command bar's
	* scale (ControlBarLayoutUniform) - every window of it: where it stood on the screen, and its lettering.  HUD Edit Mode's
	* place and size (HUD_ELEMENT_PROMOTIONS) are always put on these, never on what an earlier size left
	* (ControlBar::placePurchaseScienceForHud).  They go with the layout's windows (shutdownWindows). */
//-------------------------------------------------------------------------------------------------
struct PromotionHome
{
	IRegion2D rect;						///< on the screen
	GameFont *baseFont;				///< its lettering at 100%
	GameFont *appliedFont;		///< ...and the font it was given last: another one there was set since, and is the new 100%
	Bool sizesFont;						///< its lettering is sized here (the tiles' key letters are updatePurchaseScienceHotKeys')
};
typedef std::map< GameWindow *, PromotionHome > PromotionHomeMap;
static PromotionHomeMap thePromotionHome;
static GameWindow *thePromotionRoot = NULL;		///< the window they are of; NULL none
static Bool thePromotionPlaced = FALSE;				///< thePromotionCarry is on the windows
static HudCarry thePromotionCarry;

//-------------------------------------------------------------------------------------------------
/** Drop every window the bar is holding.  Called before the windows are looked up again, and it is
	* the layouts that matter: they own windows built against the old screen size, and the animation
	* managers hold pointers into them. */
//-------------------------------------------------------------------------------------------------
void ControlBar::shutdownWindows( void )
{
	Int i;

	if( m_scienceLayout )
	{
		m_scienceLayout->destroyWindows();
		m_scienceLayout->deleteInstance();
	}
	m_scienceLayout = NULL;
	// (2026-12-05) where its windows stood went with them: a new layout's are taken afresh
	thePromotionHome.clear();
	thePromotionRoot = NULL;
	thePromotionPlaced = FALSE;

	if( m_buildToolTipLayout )
	{
		m_buildToolTipLayout->destroyWindows();
		m_buildToolTipLayout->deleteInstance();
	}
	m_buildToolTipLayout = NULL;
	m_showBuildToolTipLayout = FALSE;

	if( m_specialPowerLayout )
	{
		m_specialPowerLayout->destroyWindows();
		m_specialPowerLayout->deleteInstance();
	}
	m_specialPowerLayout = NULL;

	//
	// Each of these remembers the windows it is animating, so a manager that outlived its windows
	// would walk freed memory on its next update.
	//
	if( m_videoManager )
		delete m_videoManager;
	m_videoManager = NULL;
	if( m_animateWindowManager )
		delete m_animateWindowManager;
	m_animateWindowManager = NULL;
	if( m_generalsScreenAnimate )
		delete m_generalsScreenAnimate;
	m_generalsScreenAnimate = NULL;
	if( m_animateWindowManagerForGenShortcuts )
		delete m_animateWindowManagerForGenShortcuts;
	m_animateWindowManagerForGenShortcuts = NULL;

	for( i = 0; i < NUM_CONTEXT_PARENTS; i++ )
		m_contextParent[ i ] = NULL;
	for( i = 0; i < MAX_COMMANDS_PER_SET; i++ )
		m_commandWindows[ i ] = NULL;
	for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_1; i++ )
		m_sciencePurchaseWindowsRank1[ i ] = NULL;
	for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_3; i++ )
		m_sciencePurchaseWindowsRank3[ i ] = NULL;
	for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_8; i++ )
		m_sciencePurchaseWindowsRank8[ i ] = NULL;
	for( i = 0; i < MAX_RIGHT_HUD_UPGRADE_CAMEOS; i++ )
	{
		m_rightHUDUpgradeCameos[ i ] = NULL;
		m_rightHUDUpgrades[ i ] = NULL;
	}
	for( i = 0; i < MAX_SPECIAL_POWER_SHORTCUTS; i++ )
	{
		m_specialPowerShortcutButtons[ i ] = NULL;
		m_specialPowerShortcutButtonParents[ i ] = NULL;
	}
	m_specialPowerShortcutParent = NULL;
	m_currentlyUsedSpecialPowersButtons = 0;
	m_rightHUDWindow = NULL;
	m_rightHUDCameoWindow = NULL;
	m_rightHUDUnitSelectParent = NULL;
	m_communicatorButton = NULL;
	m_radarAttackGlowWindow = NULL;
	m_remainingRadarAttackGlowFrames = 0;
	m_animateDownWindow = NULL;
	m_multiSelectTiles.clear();
	m_sideSelectAnimateDown = FALSE;

}  // end shutdownWindows

//-------------------------------------------------------------------------------------------------
/** Look up every window the bar drives, and lay the bar out.  Re-callable: a resolution change
	* rebuilds ControlBar.wnd and then calls this instead of replacing the whole ControlBar. */
//-------------------------------------------------------------------------------------------------
void ControlBar::initWindows( void )
{
	{
		shutdownWindows();

		//
		// the control bar has several windows that make up our context sensitive interface, we
		// want those parent windows so that we can easily hide and show them to make the
		// interface context sensitive
		//
		NameKeyType id;
		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ControlBarParent" );
		m_contextParent[ CP_MASTER ] = TheWindowManager->winGetWindowFromId( NULL, id );

		//
		// These windows are new, so anything remembered about the last set of them is about
		// addresses that may well have been handed back out.  Re-anchor the bar as three uniformly
		// scaled panels before anything reads a position off it.
		//
		theControlBarPlacement.clear();
		layoutPanels();

	m_contextParent[ CP_MASTER ]->winGetPosition(&m_defaultControlBarPosition.x, &m_defaultControlBarPosition.y);
		
		m_scienceLayout = TheWindowManager->winCreateLayout("GeneralsExpPoints.wnd");
		m_scienceLayout->hide(TRUE);

		//
		// The rank screen is one painting with the science cameos placed on it, authored at
		// 210..604 x 3..434.  Stretched separately in x and y it is a third too wide on a 16:9
		// screen and every round rank badge on it is an oval.  Centred at the top, at the command
		// bar's own uniform scale, it is the picture that was drawn.
		//
		ControlBarLayoutUniform( m_scienceLayout->getFirstWindow(), 0.5f, 0.0f );

		id = TheNameKeyGenerator->nameToKey( "GeneralsExpPoints.wnd:GenExpParent" );

		m_contextParent[ CP_PURCHASE_SCIENCE ] = TheWindowManager->winGetWindowFromId( NULL, id );//m_scienceLayout->getFirstWindow();

		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:UnderConstructionWindow" );
		m_contextParent[ CP_UNDER_CONSTRUCTION ] = TheWindowManager->winGetWindowFromId( NULL, id );

		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:OCLTimerWindow" );
		m_contextParent[ CP_OCL_TIMER ] = TheWindowManager->winGetWindowFromId( NULL, id );

		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:BeaconWindow" );
		m_contextParent[ CP_BEACON ] = TheWindowManager->winGetWindowFromId( NULL, id );

		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:CommandWindow" );
		m_contextParent[ CP_COMMAND ] = TheWindowManager->winGetWindowFromId( NULL, id );

		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ProductionQueueWindow" );
		m_contextParent[ CP_BUILD_QUEUE ] = TheWindowManager->winGetWindowFromId( NULL, id );

		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ObserverPlayerListWindow" );
		m_contextParent[ CP_OBSERVER_LIST ] = TheWindowManager->winGetWindowFromId( NULL, id );

		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ObserverPlayerInfoWindow" );
		m_contextParent[ CP_OBSERVER_INFO ] = TheWindowManager->winGetWindowFromId( NULL, id );


		// get the command windows and save for easy access later
		Int i;
		ICoord2D commandSize, commandPos;
		AsciiString windowName;
		for( i = 0; i < MAX_COMMANDS_PER_SET; i++ )
		{
		
			windowName.format( "ControlBar.wnd:ButtonCommand%02d", i + 1 );
			id = TheNameKeyGenerator->nameToKey( windowName.str() );
			m_commandWindows[ i ] = 
				TheWindowManager->winGetWindowFromId( m_contextParent[ CP_COMMAND ], id );
			if (m_commandWindows[ i ])
			{
				m_commandWindows[ i ]->winGetPosition(&commandPos.x, &commandPos.y);
				m_commandWindows[ i ]->winGetSize(&commandSize.x, &commandSize.y);
				m_commandWindows[ i ]->winSetStatus( WIN_STATUS_USE_OVERLAY_STATES );

				//
				// A push button drops every right-button event unless it is marked to want them, and
				// ControlBar.wnd marks none of these. Without this, right-clicking a build button
				// never reached processContextSensitiveButtonClick and nothing could be taken back
				// out of a queue from the bar. Note the status word lives twice - GameWindow keeps
				// its own copy and winSetStatus only touches that one, while GadgetPushButtonInput
				// reads the instance data's copy - so both have to be set.
				//
				m_commandWindows[ i ]->winSetStatus( WIN_STATUS_RIGHT_CLICK );
				BitSet( m_commandWindows[ i ]->winGetInstanceData()->m_status, WIN_STATUS_RIGHT_CLICK );
			}

	// removed from multiplayer branch
//			windowName.format( "ControlBar.wnd:CommandMarker%02d", i + 1 );
//			id = TheNameKeyGenerator->nameToKey( windowName.str() );
//			m_commandMarkers[ i ] = 
//				TheWindowManager->winGetWindowFromId( m_contextParent[ CP_COMMAND ], id );
//			// set the size and position to make sure their in the same place as the buttons.
//			m_commandMarkers[i]->winSetPosition(commandPos.x -2, commandPos.y - 2);
//			m_commandMarkers[i]->winSetSize(commandSize.x + 2, commandSize.y + 2);



		}  // end for i


		for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_1; i++ )
		{
			windowName.format( "GeneralsExpPoints.wnd:ButtonRank1Number%d", i );
			id = TheNameKeyGenerator->nameToKey( windowName.str() );
			m_sciencePurchaseWindowsRank1[ i ] = 
				TheWindowManager->winGetWindowFromId( m_contextParent[ CP_PURCHASE_SCIENCE ], id );
			m_sciencePurchaseWindowsRank1[ i ]->winSetStatus( WIN_STATUS_USE_OVERLAY_STATES );
		}  // end for i
		for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_3; i++ )
		{
			windowName.format( "GeneralsExpPoints.wnd:ButtonRank3Number%d", i );
			id = TheNameKeyGenerator->nameToKey( windowName.str() );
			m_sciencePurchaseWindowsRank3[ i ] = 
				TheWindowManager->winGetWindowFromId( m_contextParent[ CP_PURCHASE_SCIENCE ], id );
			m_sciencePurchaseWindowsRank3[ i ]->winSetStatus( WIN_STATUS_USE_OVERLAY_STATES );
		}  // end for i
		
		for( i = 0; i < MAX_PURCHASE_SCIENCE_RANK_8; i++ ) 
		{
			windowName.format( "GeneralsExpPoints.wnd:ButtonRank8Number%d", i );
			id = TheNameKeyGenerator->nameToKey( windowName.str() );
			m_sciencePurchaseWindowsRank8[ i ] = 
				TheWindowManager->winGetWindowFromId( m_contextParent[ CP_PURCHASE_SCIENCE ], id );
			m_sciencePurchaseWindowsRank8[ i ]->winSetStatus( WIN_STATUS_USE_OVERLAY_STATES );
		}  // end for i
		// (2026-12-11; G19) the powers path's Path and Clear buttons, ours, made first so they are pieces of it below
		GlassPromotion_makePathButtons( m_contextParent[ CP_PURCHASE_SCIENCE ] );
		// (2026-12-05) EA's place and size taken as the window's 100%, and the window where HUD Edit Mode's layout has it
		placePurchaseScienceForHud();
		// (2026-12-04) the General's Promotion in Frosted Glass draws itself over these windows
		GlassPromotion_attach( m_contextParent[ CP_PURCHASE_SCIENCE ] );

		// keep a pointer to the window making up the right HUD display
		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:RightHUD" );
		m_rightHUDWindow = TheWindowManager->winGetWindowFromId( NULL, id );
	
		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:WinUnitSelected" );
		m_rightHUDUnitSelectParent = TheWindowManager->winGetWindowFromId( NULL, id );
		
		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:CameoWindow" );
		m_rightHUDCameoWindow = TheWindowManager->winGetWindowFromId( NULL, id );
		for( i = 0; i < MAX_RIGHT_HUD_UPGRADE_CAMEOS; i++ )
		{
			windowName.format( "ControlBar.wnd:UnitUpgrade%d", i+1 );
			id = TheNameKeyGenerator->nameToKey( windowName.str() );
			m_rightHUDUpgradeCameos[ i ] =
				TheWindowManager->winGetWindowFromId( m_rightHUDWindow, id );
			m_rightHUDUpgradeCameos[ i ]->winSetStatus( WIN_STATUS_USE_OVERLAY_STATES );
			m_rightHUDUpgradeCameos[ i ]->winSetTooltipFunc( commandButtonTooltip );
		}

		// the multi-select unit grid cells over the right HUD are created on demand by
		// layoutMultiSelectTiles; the windows die with the rest of the layout
		m_multiSelectTiles.clear();

//		m_transitionHandler = NEW GameWindowTransitionsHandler;
//		m_transitionHandler->load();
//		m_transitionHandler->init();

		// don't forget about the communicator button CCB
		id = TheNameKeyGenerator->nameToKey( "ControlBar.wnd:PopupCommunicator" );
		m_communicatorButton = TheWindowManager->winGetWindowFromId( NULL, id );
		setControlCommand(m_communicatorButton, findCommandButton("NonCommand_Communicator") );
		m_communicatorButton->winSetTooltipFunc(commandButtonTooltip);

		GameWindow *win = TheWindowManager->winGetWindowFromId(NULL,TheNameKeyGenerator->nameToKey("ControlBar.wnd:ButtonOptions"));
		if(win)
		{
			setControlCommand(win, findCommandButton("NonCommand_Options") );
			win->winSetTooltipFunc(commandButtonTooltip);
		}
		win = TheWindowManager->winGetWindowFromId(NULL,TheNameKeyGenerator->nameToKey("ControlBar.wnd:ButtonIdleWorker"));
		if(win)
		{
			setControlCommand(win, findCommandButton("NonCommand_IdleWorker") );
			win->winSetTooltipFunc(commandButtonTooltip);
		}
		// retail's ControlBar.wnd has none of these, and retail's CommandButton.ini none of the buttons
		static const char *const idleButtons[][ 2 ] =
		{
			{ "ControlBar.wnd:ButtonIdleInfantry", "NonCommand_IdleInfantry" },
			{ "ControlBar.wnd:ButtonIdleVehicle", "NonCommand_IdleVehicle" },
			{ "ControlBar.wnd:ButtonIdleAircraft", "NonCommand_IdleAircraft" },
		};
		for( Int idle = 0; idle < 3; idle++ )
		{
			win = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( idleButtons[ idle ][ 0 ] ) );
			const CommandButton *idleCommand = findCommandButton( idleButtons[ idle ][ 1 ] );
			if( win && idleCommand )
			{
				setControlCommand( win, idleCommand );
				win->winSetTooltipFunc( commandButtonTooltip );
			}
		}
		win = TheWindowManager->winGetWindowFromId(NULL,TheNameKeyGenerator->nameToKey("ControlBar.wnd:ButtonPlaceBeacon"));
		if( win )
		{
			setControlCommand( win, findCommandButton( "NonCommand_Beacon" ) );
			win->winSetTooltipFunc( commandButtonTooltip );
		}
		win = TheWindowManager->winGetWindowFromId(NULL,TheNameKeyGenerator->nameToKey("ControlBar.wnd:ButtonGeneral"));
		if(win)
		{
			setControlCommand(win, findCommandButton("NonCommand_GeneralsExperience") );
			win->winSetTooltipFunc(commandButtonTooltip);
		}
		win = TheWindowManager->winGetWindowFromId(NULL,TheNameKeyGenerator->nameToKey("ControlBar.wnd:ButtonLarge"));
		if(win)
		{
			setControlCommand(win, findCommandButton("NonCommand_UpDown") );
			win->winSetTooltipFunc(commandButtonTooltip);
		}
		// (2026-12-11; G20) the Rewind button, ours: beside the idle worker's, owned as it is (ControlBarSystem hears
		// it), placed over the small buttons every frame (updateRewindButton)
		win = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ButtonIdleWorker" ) );
		if( win && win->winGetParent() && TheWindowManager->winGetWindowFromId( NULL, NAMEKEY( REWIND_BUTTON_NAME ) ) == NULL )
		{
			ICoord2D at, size;
			win->winGetPosition( &at.x, &at.y );
			win->winGetSize( &size.x, &size.y );
			WinInstanceData instData;
			instData.init();
			instData.m_style = GWS_PUSH_BUTTON | GWS_MOUSE_TRACK;
			instData.m_decoratedNameString = AsciiString( REWIND_BUTTON_NAME );
			instData.m_id = TheNameKeyGenerator->nameToKey( instData.m_decoratedNameString );
			GameWindow *rewind = TheWindowManager->gogoGadgetPushButton( win->winGetParent(), WIN_STATUS_ENABLED | WIN_STATUS_NO_FOCUS,
				at.x, MAX( 0, at.y - size.y ), MAX( 1, size.x ), MAX( 1, size.y ), &instData, win->winGetFont(), FALSE );
			if( rewind )
			{
				rewind->winSetOwner( win->winGetOwner() );
				rewind->winSetDrawFunc( rewindButtonDraw );
				rewind->winSetTooltip( UnicodeString( u"Rewind to the nearest automated quick save point." ) );
				rewind->winHide( TRUE );
			}
		}
		
		win = TheWindowManager->winGetWindowFromId(NULL,TheNameKeyGenerator->nameToKey("ControlBar.wnd:PowerWindow"));
		if(win)
		{
			win->winSetTooltipFunc(commandButtonTooltip);
		}
		win = TheWindowManager->winGetWindowFromId(NULL,TheNameKeyGenerator->nameToKey("ControlBar.wnd:MoneyDisplay"));
		if(win)
		{
			win->winSetTooltipFunc(commandButtonTooltip);
		}
		win = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:GeneralsExp"));
		if(win)
		{
			win->winSetTooltipFunc(commandButtonTooltip);
		}

		// the radar's under-attack light flashes, as EA's did
		m_radarAttackGlowWindow = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("ControlBar.wnd:WinUAttack"));


		win = TheWindowManager->winGetWindowFromId(NULL,TheNameKeyGenerator->nameToKey( AsciiString( "ControlBar.wnd:BackgroundMarker" ) ));
		win->winGetScreenPosition(&m_controlBarForegroundMarkerPos.x, &m_controlBarForegroundMarkerPos.y);
		win = TheWindowManager->winGetWindowFromId(NULL,TheNameKeyGenerator->nameToKey( AsciiString( "ControlBar.wnd:BackgroundMarker" ) ));
		win->winGetScreenPosition(&m_controlBarBackgroundMarkerPos.x,&m_controlBarBackgroundMarkerPos.y);

		if(!m_videoManager)
			m_videoManager = NEW WindowVideoManager;
		if(!m_animateWindowManager)
			m_animateWindowManager = NEW AnimateWindowManager;
		if(!m_generalsScreenAnimate)
			m_generalsScreenAnimate = NEW AnimateWindowManager;
		if(!m_animateWindowManagerForGenShortcuts)
			m_animateWindowManagerForGenShortcuts = NEW AnimateWindowManager;
		m_buildToolTipLayout = TheWindowManager->winCreateLayout( "ControlBarPopupDescription.wnd" );
		if(m_buildToolTipLayout)
		{
			m_buildToolTipLayout->hide(TRUE);
			m_buildToolTipLayout->setUpdate(ControlBarPopupDescriptionUpdateFunc);
		}
			
		m_genStarOn = TheMappedImageCollection ? (Image *)TheMappedImageCollection->findImageByName("BarButtonGenStarON") : NULL;
		m_genStarOff = TheMappedImageCollection ? (Image *)TheMappedImageCollection->findImageByName("BarButtonGenStarOFF") : NULL;
		m_genStarFlash = TRUE;
		m_lastFlashedAtPointValue = -1;

		m_rankVeteranIcon = TheMappedImageCollection ? TheMappedImageCollection->findImageByName( "SSChevron1L" ) : NULL;
		m_rankEliteIcon		= TheMappedImageCollection ? TheMappedImageCollection->findImageByName( "SSChevron2L" ) : NULL;
		m_rankHeroicIcon	= TheMappedImageCollection ? TheMappedImageCollection->findImageByName( "SSChevron3L" ) : NULL;


		


		// Initialize the Observer controls
		initObserverControls();

		// (2026-12-04) Frosted Glass: ControlBar Pro's own pictures kept off the glass
		glassHideFromGlass();

		// by default switch to the none context
		switchToContext( CB_CONTEXT_NONE, NULL );
	}

}  // end initWindows

//-------------------------------------------------------------------------------------------------
/** Reset the context sensitive control bar GUI */
//-------------------------------------------------------------------------------------------------
void ControlBar::reset( void )
{
	hideSpecialPowerShortcut();
	// do not destroy the rally drawable, it will get destroyed with everythign else during a reset
	m_rallyPointDrawableID = INVALID_DRAWABLE_ID;
	m_standInBuilderID = INVALID_DRAWABLE_ID;

	m_displayedConstructPercent = -1.0f;
	m_displayedOCLTimerSeconds = 0;

	m_isObserverCommandBar = FALSE; // reset us to use a normal command bar
	m_observerLookAtPlayer = NULL;
	m_watchedSelection = NULL;
	ControlBarObserver_reset();		// (G50) the watcher's list: nobody in it, its top row the first
	m_currentControlBarStage = CONTROL_BAR_STAGE_DEFAULT;	// a minimised bar is this match's, not the next one's
	hudDropClear();		// and so is a piece down on its own button
	theHudTalkingHeadDown = FALSE;
	HudTalkingHead_testSet( FALSE );		// (hud3) the next match starts with the Talking Head window parked
	theHudTalkingHeadSentAway = FALSE;
	HudDrop_setPreview( -1, -1 );
	ChallengeTimers_reset();

	if(m_buildToolTipLayout)
		m_buildToolTipLayout->hide(TRUE);
	m_showBuildToolTipLayout = FALSE;

	if(m_animateWindowManager)
		m_animateWindowManager->reset();

	if(m_animateWindowManagerForGenShortcuts)
		m_animateWindowManagerForGenShortcuts->reset();

	if(m_generalsScreenAnimate)
		m_generalsScreenAnimate->reset();


	if(m_videoManager)
		m_videoManager->reset();
	
	// go back to default context
	switchToContext( CB_CONTEXT_NONE, NULL );
	m_sideSelectAnimateDown = FALSE;
	if(m_animateDownWindow)
	{
		TheWindowManager->winDestroy( m_animateDownWindow );
		m_animateDownWindow = NULL;		
	}

	// the map's overrides go in TheCommandStore's reset; what the tick asked of the old match goes here
	s_logicCalls.clear();
	s_logicMarkedUIDirty = FALSE;

	if(TheTransitionHandler)
		TheTransitionHandler->remove("ControlBarArrow");
	m_genArrow = NULL;

	m_lastFlashedAtPointValue = -1;
	m_genStarFlash = TRUE;
	// (2026-12-05) HUD Edit Mode's hold on the General's Promotions window is a match's (Edit Mode goes with it)
	m_purchaseScienceEditShown = FALSE;
	m_purchaseScienceEditWasOpen = FALSE;
}  // end reset

//-------------------------------------------------------------------------------------------------
/** Update phase, we can track if our selected object is destroyed, update button
	* percentages, status, enabled status etc */
//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/** (2026-12-11; G20) The Rewind button stands over the topmost shown of the three small buttons on the command bar's
	* right side (idle infantry, vehicles, aircraft; G20e - before, the left side's idle worker, beacon and chat), at their
	* size, a quarter of one apart - wherever the bar's style and HUD Edit Mode have put them - and shows only while this
	* game can be rewound (QuickSaves_rewindable), faint until there is a save far enough back. */
//-------------------------------------------------------------------------------------------------
/// the topmost shown of three small buttons, its place and size on the screen; NULL when none of them shows
static GameWindow *topmostShownOf( const NameKeyType ids[ 3 ], ICoord2D *topAt, ICoord2D *topSize )
{
	GameWindow *top = NULL;
	for( Int i = 0; i < 3; i++ )
	{
		GameWindow *win = TheWindowManager->winGetWindowFromId( NULL, ids[ i ] );
		if( win == NULL || win->winIsHidden() )
			continue;
		ICoord2D at, size;
		win->winGetScreenPosition( &at.x, &at.y );
		win->winGetSize( &size.x, &size.y );
		if( size.x <= 1 || size.y <= 1 )
			continue;
		if( top == NULL || at.y < topAt->y )
		{
			top = win;
			*topAt = at;
			*topSize = size;
		}
	}
	return top;
}

void ControlBar::updateRewindButton( void )
{
	static const NameKeyType rewindID = NAMEKEY( REWIND_BUTTON_NAME );
	/* (G20e) on the command bar's right side, over the three
		 small buttons there (idle infantry, vehicles, aircraft); the three on the left (idle worker, beacon, chat), which
		 have Options over them, only where the right ones do not show */
	static const NameKeyType rightIDs[ 3 ] =
	{
		NAMEKEY( "ControlBar.wnd:ButtonIdleInfantry" ), NAMEKEY( "ControlBar.wnd:ButtonIdleVehicle" ), NAMEKEY( "ControlBar.wnd:ButtonIdleAircraft" ),
	};
	static const NameKeyType leftIDs[ 3 ] =
	{
		NAMEKEY( "ControlBar.wnd:ButtonIdleWorker" ), NAMEKEY( "ControlBar.wnd:ButtonPlaceBeacon" ), NAMEKEY( "ControlBar.wnd:PopupCommunicator" ),
	};
	if( TheWindowManager == NULL )
		return;
	GameWindow *rewind = TheWindowManager->winGetWindowFromId( NULL, rewindID );
	if( rewind == NULL )
		return;
	ICoord2D topAt, topSize;
	topAt.x = topAt.y = topSize.x = topSize.y = 0;
	GameWindow *top = topmostShownOf( rightIDs, &topAt, &topSize );
	if( top == NULL )
		top = topmostShownOf( leftIDs, &topAt, &topSize );
	// (G21) its own slot, laid out with its column (ControlBarScheme::init), level with the left column's top button; where
	// the player keeps every other small button off the bar it still stands there
	ICoord2D slotOffset;
	GameWindow *infantry = TheWindowManager->winGetWindowFromId( NULL, rightIDs[ 0 ] );
	const Bool slot = infantry != NULL && HudSmall_rewindSlot( &slotOffset );
	Bool allKeptOff = TRUE;
	for( Int b = 0; b < HUD_SMALL_BUTTONS; b++ )
		if( b != HUD_SMALL_REWIND && b != HUD_SMALL_OPTIONS && !HudSmall_hidden( b ) )
			allKeptOff = FALSE;
	// (G21) and not when the player keeps it off the bar
	const Bool show = ( top != NULL || ( slot && allKeptOff ) ) && rewind->winGetParent() != NULL && QuickSaves_rewindable()
										&& !HudSmall_hidden( HUD_SMALL_REWIND );
	if( !show )
	{
		if( !rewind->winIsHidden() )
			rewind->winHide( TRUE );
		return;
	}
	ICoord2D parentAt;
	rewind->winGetParent()->winGetScreenPosition( &parentAt.x, &parentAt.y );
	if( slot )
	{
		infantry->winGetScreenPosition( &topAt.x, &topAt.y );
		infantry->winGetSize( &topSize.x, &topSize.y );
		topAt.x += slotOffset.x;
		topAt.y += slotOffset.y;
	}
	// (G21) without a slot: one step of its column over the topmost idle button, the step two shown buttons of a column
	// stand apart
	Int step = 0;
	for( Int column = 0; column < 2 && step <= 0; column++ )
	{
		const NameKeyType *ids = column == 0 ? rightIDs : leftIDs;
		Int ys[ 3 ], shown = 0;
		for( Int i = 0; i < 3; i++ )
		{
			GameWindow *win = TheWindowManager->winGetWindowFromId( NULL, ids[ i ] );
			if( win == NULL || win->winIsHidden() )
				continue;
			ICoord2D at;
			win->winGetScreenPosition( &at.x, &at.y );
			ys[ shown++ ] = at.y;
		}
		for( Int a = 0; a + 1 < shown; a++ )
			for( Int b = a + 1; b < shown; b++ )
			{
				const Int apart = abs( ys[ b ] - ys[ a ] );
				if( apart > 0 && ( step <= 0 || apart < step ) )
					step = apart;
			}
	}
	if( step <= topSize.y )
		step = topSize.y + MAX( 2, topSize.y / 4 );
	if( slot )
		step = 0;		// topAt is its own place already
	const ICoord2D want = { topAt.x - parentAt.x, topAt.y - step - parentAt.y };
	ICoord2D at, size;
	rewind->winGetPosition( &at.x, &at.y );
	rewind->winGetSize( &size.x, &size.y );
	if( at.x != want.x || at.y != want.y )
		rewind->winSetPosition( want.x, want.y );
	if( size.x != topSize.x || size.y != topSize.y )
		rewind->winSetSize( topSize.x, topSize.y );
	const Bool ready = QuickSaves_rewindTarget( NULL );
	if( BitTest( rewind->winGetStatus(), WIN_STATUS_ENABLED ) != ready )
		rewind->winEnable( ready );
	if( rewind->winIsHidden() )
		rewind->winHide( FALSE );
}

void ControlBar::update( void )
{
	// HUD Edit Mode: its closing, and where the bar's pieces stand for its boxes
	HudEditMode_update();
	// the pieces' own slide-down buttons beside their frames
	updatePieceDropButtons();
	// a Challenge's DBM bars: the computer's next mechanics, looked at here between two ticks
	ChallengeTimers_update();
	// (2026-12-11; G19) the powers path: a point to spend buys the next power on it (GeneralsExpPoints.cpp)
	PowersPath_update();
	// (G69) a promotion of the local player's general: its sound, and the glow its window shows
	Promotions_update();
	// (2026-12-11 G21) the small buttons the player keeps off the bar
	updateSmallButtons();
	// (2026-12-11; G20) the Rewind button over the small buttons, shown where a rewind can be made
	updateRewindButton();

	//
	// This is driven by the client, once per RENDER frame, but nearly everything it recomputes -
	// button availability, build clocks, special power readiness, the general's star flash - is
	// keyed to the LOGIC frame and cannot change twice inside one tick.  With the renderer
	// uncapped that was several whole passes per tick for nothing.  Latch that work to the
	// logic frame.  The scheme/video/animation managers and the window runUpdate()s below really
	// are per-render and stay outside the latch, and so does anything the UI marks dirty, which
	// must still answer a selection change on the frame it happens.  See FINDINGS.md 7.4.
	//
	static UnsignedInt s_lastUpdateFrame = 0xffffffff;
	const UnsignedInt logicNow = TheGameLogic->getFrame();
	const Bool logicTick = (logicNow != s_lastUpdateFrame);
	s_lastUpdateFrame = logicNow;

	if( logicTick )
	{
		getStarImage();

		// EA's lamp: 150 frames, flipping every 15.  winEnable(FALSE) is the lit image
		if( m_radarAttackGlowWindow && m_remainingRadarAttackGlowFrames > 0 )
		{
			if( --m_remainingRadarAttackGlowFrames <= 0 )
				m_radarAttackGlowWindow->winEnable( TRUE );
			else if( m_remainingRadarAttackGlowFrames % ConvertRetailFrames( 15 ) == 0 )
				m_radarAttackGlowWindow->winEnable( !BitTest( m_radarAttackGlowWindow->winGetStatus(), WIN_STATUS_ENABLED ) );
		}
	}

	// the alarms in their colours, and Edit Mode's preview of them (a paused game ticks no logic)
	updateAlarmColours();

	//
	// a general's power row expires on its own, so it cannot be waiting to eat a keystroke a minute
	// later, and it drops the moment the
	// bar it was picked against is off screen - hidden with the command bar, animated out, or
	// repopulated with fewer powers than the row names.  Otherwise a key pressed in a hurry and
	// then thought better of sits armed, and the next one fires a power instead of picking a row
	//
	if( m_specialPowerShortcutRow >= 0 )
	{
		const Int visibleRows = ( countVisibleSpecialPowerShortcuts() + SPECIAL_POWER_SHORTCUT_COLS - 1 )
														/ SPECIAL_POWER_SHORTCUT_COLS;
		if( Clock_Milliseconds() - m_specialPowerShortcutRowMs > CHORD_TIMEOUT_MS
				|| m_specialPowerShortcutParent == NULL
				|| m_specialPowerShortcutParent->winIsHidden()
				|| m_specialPowerShortcutRow >= visibleRows )
			clearSpecialPowerShortcutRow();
	}

	// the scheme lays the bar out before the map is loaded, so the radar takes the map's shape here
	const Region3D *radarExtent = TheRadar->getMapExtent();
	if( radarExtent->width() != m_radarFitWidth || radarExtent->height() != m_radarFitHeight )
		fitRadarToMap( FALSE );

	if(m_controlBarSchemeManager)
		m_controlBarSchemeManager->update();

	// Update our video manager
	if( m_videoManager )
		m_videoManager->update();

	if (m_animateWindowManager)
		m_animateWindowManager->update();

	if (m_animateWindowManager)
		{
			if (m_animateWindowManager->isFinished() && m_animateWindowManager->isReversed())
			{
				Int id = (Int)TheNameKeyGenerator->nameToKey(AsciiString("ControlBar.wnd:ControlBarParent"));
				GameWindow *window = TheWindowManager->winGetWindowFromId(NULL, id);
				if (window && !window->winIsHidden())
					window->winHide(TRUE);
			}
		}

	if(m_animateWindowManagerForGenShortcuts)
		m_animateWindowManagerForGenShortcuts->update();
	if (m_animateWindowManagerForGenShortcuts && m_specialPowerShortcutParent)
		{
			if (m_animateWindowManagerForGenShortcuts->isFinished() && m_animateWindowManagerForGenShortcuts->isReversed())
			{
				if (m_specialPowerShortcutParent && !m_specialPowerShortcutParent->winIsHidden())
					m_specialPowerShortcutParent->winHide(TRUE);
			}
		}



	// every other use of m_buildToolTipLayout is null-guarded; this one was not
	if( m_buildToolTipLayout && !m_buildToolTipLayout->isHidden())
	{
		m_buildToolTipLayout->runUpdate();
		m_showBuildToolTipLayout = FALSE;
	}
/*
	else if( m_buildToolTipLayout )
	{
		hideBuildTooltipLayout();
	}*/

	// walks every shortcut button and asks the player for its most ready special power object
	if( logicTick )
		updateSpecialPowerShortcut();
	rearrangeSpecialPowerShortcutGrid();
	// if we're an observer, don't do the complete update
	if( m_isObserverCommandBar)
	{
		// clicking a unit is clicking its owner's seat at the top: his seat, his side, the portrait
		updateWatchedPlayer();

		// twice a second is plenty for the observer readouts, and only on a real logic tick -
		// a bare "frame % n == 0" fires on every render frame that lands inside that one tick
		if( logicTick && (logicNow % (LOGICFRAMES_PER_SECOND/2)) == 0 )
			populateObserverInfoWindow();

		Drawable *drawToEvaluateFor = NULL;
		Bool multiSelect = FALSE;
		if( TheInGameUI->getSelectCount() > 1 )
		{
			// Attempt to isolate a Drawable here to evaluate
			// The need arises when selected is an AngryMob,
			// whose selection actually consists of varied units
			// but is represented in the UI as a single unit,
			// so we must isolate and evaluate only the Nexus 
			drawToEvaluateFor = TheGameClient->findDrawableByID( TheInGameUI->getSoloNexusSelectedDrawableID() ) ;
			multiSelect = ( drawToEvaluateFor == NULL );

		}  
		else // get the first and only drawble in the selection list
		{
			// none when nothing is selected, which is an observer's usual state: front() of an empty list
			// is undefined.  What it gave: libstdc++ and libc++ read their element count, 0; MSVC's Release
			// build reads the sentinel node's value slot, which is never written and was zeroed by the
			// game's operator new (allocateBytes), so NULL too; MSVC's Debug STL checks, reports and ends
			// the process.  NULL is the answer every Release build had: no drawable, no portrait.
			const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
			drawToEvaluateFor = selected->empty() ? NULL : selected->front();
		}
		Object *obj = drawToEvaluateFor ? drawToEvaluateFor->getObject() : NULL;
		setPortraitByObject( obj );

		// the observer never reaches evaluateContextUI, so this is what keeps the context drawable
		// (the HUD's name and health readout) on the selection; onDrawableDeselected drops it when
		// its drawable dies before the next pass gets here
		m_currentSelectedDrawable = drawToEvaluateFor;

		return;
	}
		

	const Bool flashTick = logicTick && (logicNow % ConvertRetailFrames( 10U ) == 0);

	// check flashing
	if( m_flash )
	{
		// go through all the command buttons to see which one needs to flash
		for( Int i = 0; i < MAX_COMMANDS_PER_SET; ++i )
		{
			GameWindow *button = m_commandWindows[ i ];
			if( button != NULL)
			{
				const CommandButton *commandButton = (const CommandButton *)GadgetButtonGetData(button);
				if( commandButton != NULL )
				{
					if( commandButton->getFlashCount() > 0 && flashTick )
					{
						if( commandButton->getFlashCount() % 2 == 0 )
						{
							commandButton->setFlashCount(commandButton->getFlashCount() - 1);
							button->winSetStatus( WIN_STATUS_FLASHING );
						}
						else
						{
							commandButton->setFlashCount(commandButton->getFlashCount() - 1);
							button->winClearStatus( WIN_STATUS_FLASHING );
							if( commandButton->getFlashCount() == 0 )
							{
								setFlash( FALSE );
							}
						}
					}
				}
			}
		}
	}
	
	if( isPurchaseScienceVisible() )
	{
		updateContextPurchaseScience();
		updatePurchaseScienceHotKeys();
	}
	else
		clearPurchaseScienceColumn();

	//
	// a stand-in builder is not selected, so no deselect event tells us when it dies, when a real
	// selection arrives or when BuildWithoutWorker is switched off; re-evaluate ourselves before
	// anything touches its drawable
	//
	if( m_standInBuilderID != INVALID_DRAWABLE_ID )
	{
		Drawable *standIn = TheGameClient->findDrawableByID( m_standInBuilderID );
		Object *standInObj = standIn ? standIn->getObject() : NULL;
		if( TheInGameUI->getSelectCount() > 0 || standInObj == NULL || standInObj->isEffectivelyDead()
				|| !TheGlobalData->m_buildWithoutWorker )
		{
			m_standInBuilderID = INVALID_DRAWABLE_ID;
			m_currentSelectedDrawable = NULL;
			markUIDirty();
		}
	}
	//
	// nothing selected and nothing standing in: a builder that is made or bought later, or the
	// option switched on, gets the bar, which no selection event would announce either
	//
	else if( logicTick && ( logicNow % LOGICFRAMES_PER_SECOND ) == 0 && TheInGameUI->getSelectCount() == 0
					 && m_currentSelectedDrawable == NULL && findStandInBuilder( FALSE ) )
	{
		markUIDirty();
	}

	//
	// first, if the UI is dirty repopulate the UI with what the user should see for all the
	// selected drawables
	//
	const Bool wasUIDirty = m_UIDirty;
	if( m_UIDirty )
	{
		evaluateContextUI();
		populateSpecialPowerShortcut(ThePlayerList->getLocalPlayer());
		// if we have a build tooltip layout, update it with the new data.
		repopulateBuildTooltipLayout(); 
	}

	// nothing below here can change without either a logic tick or a rebuilt UI, and the rest
	// of it is the expensive half: a full object count for the beacon cap and then a pass over
	// every command button in the current context
	if( !logicTick && !wasUIDirty )
		return;

	// enable/disable the beacon button depending on if the max has been reached
	if (ThePlayerList && ThePlayerList->getLocalPlayer() && ThePlayerList->getLocalPlayer()->getPlayerTemplate())
	{
		Int count;
		const ThingTemplate *thing = TheThingFactory->findTemplate( ThePlayerList->getLocalPlayer()->getPlayerTemplate()->getBeaconTemplate() );
		ThePlayerList->getLocalPlayer()->countObjectsByThingTemplate( 1, &thing, false, &count );
		static NameKeyType beaconPlacementButtonID = NAMEKEY("ControlBar.wnd:ButtonPlaceBeacon");
		GameWindow *win = TheWindowManager->winGetWindowFromId(NULL, beaconPlacementButtonID);
		if (win)
		{
			if (count < TheMultiplayerSettings->getMaxBeaconsPerPlayer())
			{
				win->winEnable(TRUE);
			}
			else
			{
				win->winEnable(FALSE);
			}
		}
	}

	//
	// most control bar contexts have one selected thing that we switch on and update
	// based on if that thing changed in some way ... the exception is when multi selected
	//
	if( m_currContext == CB_CONTEXT_MULTI_SELECT )
	{

		updateContextMultiSelect();
		return;

	}  // end if

	// if nothing is selected get out of here except if we're in the Purchase science context... that requires
	// us to not have anything selected
	if( m_currentSelectedDrawable == NULL )
	{

		// we better be in the default none context
		DEBUG_ASSERTCRASH( m_currContext == CB_CONTEXT_NONE, ("ControlBar::update no selection, but not we're not showing the default NONE context\n") );
		return;

	}  // end if
	
	

	// if our selected drawable has no object get out of here
	Object *obj = NULL;
	if(m_currentSelectedDrawable)
		obj = m_currentSelectedDrawable->getObject();
	if( obj == NULL )
	{

		switchToContext( CB_CONTEXT_NONE, NULL );
		return;

	}  // end if

	switch( m_currContext )
	{

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_NONE:  
			break;

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_COMMAND:
			updateContextCommand();
			break;

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_STRUCTURE_INVENTORY:
			updateContextStructureInventory();
			break;

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_BEACON:
			updateContextBeacon();
			break;

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_UNDER_CONSTRUCTION:
			updateContextUnderConstruction();
			break;

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_OCL_TIMER:
			updateContextOCLTimer();
			break;

	}  // end switch



}  // end update

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void ControlBar::onDrawableSelected( Drawable *draw )
{

	// set a dirty flag so next time we update we can reconstruct the UI
	markUIDirty();

	// cancel any pending GUI commands
	TheInGameUI->setGUICommand( NULL );


}  // end onDrawableSelected

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void ControlBar::onDrawableDeselected( Drawable *draw )
{

	// set a dirty flag so next time we update we can reconstruct the UI
	markUIDirty();

	// a dying drawable is deselected and then freed inside the logic frame, and the next client
	// pass draws the HUD (InGameUI's getContextDrawable) before update can re-evaluate - drop it now
	if( m_currentSelectedDrawable == draw )
		m_currentSelectedDrawable = NULL;

	if (TheInGameUI->getSelectCount() == 0)
	{
		// we just deselected everything - cancel any pending GUI commands
		TheInGameUI->setGUICommand( NULL );
	}

	//
	// always when becoming unselected should we remove any build placement icons because if
	// we have some and are in the middle of a build process, it must obiously be over now
	// because we are no longer selecting the dozer or worker
	//
	TheInGameUI->placeBuildAvailable( NULL, NULL );

}  // end onDrawableDeselected

//-------------------------------------------------------------------------------------------------

const Image *ControlBar::getStarImage(void )
{
	if(m_lastFlashedAtPointValue > ThePlayerList->getLocalPlayer()->getSciencePurchasePoints() || ThePlayerList->getLocalPlayer()->getSciencePurchasePoints() <= 0)
		m_genStarFlash = FALSE;
	else
		m_lastFlashedAtPointValue = ThePlayerList->getLocalPlayer()->getSciencePurchasePoints();
	
	GameWindow *win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ButtonGeneral" ) );
	if(!win)
		return NULL;
	if(!m_genStarFlash)
	{
		GadgetButtonSetEnabledImage(win, m_generalButtonEnable);
		return NULL;
	}

	if(TheGameLogic->getFrame()% LOGICFRAMES_PER_SECOND > LOGICFRAMES_PER_SECOND/2)
	{
		// lit in the promotion alarm's colour when he has picked one
		GadgetButtonSetEnabledImage(win, const_cast< Image * >( hudAlarmLit( HUD_ALARM_PROMOTION, m_generalButtonHighlight, m_generalButtonEnable ) ));
		return NULL;
	}

	GadgetButtonSetEnabledImage(win, m_generalButtonEnable);

	return NULL;

}


//-------------------------------------------------------------------------------------------------
/** (2026-12-01) The two alarms in the colours picked for them, once a client frame: the general's
	* promotion stars - lit while he has points to spend, and under the pointer - and the radar's under-attack lamp.
	* While Edit Mode has one of them in hand the alarm blinks on the bar, twice a second on the clock (a paused game
	* ticks no logic), and stops when its window is left. */
//-------------------------------------------------------------------------------------------------
void ControlBar::updateAlarmColours( void )
{
	// pictures put by for a colour no longer drawn: let go of now, nothing draws them since last frame
	static std::vector< const Image * > waiting;
	if( TheHudImageRelease != NULL )
		for( size_t i = 0; i < waiting.size(); i++ )
			TheHudImageRelease( waiting[ i ] );
	waiting.swap( theHudAlarmRetired );
	theHudAlarmRetired.clear();

	const Bool blinkLit = theHudAlarmHoldLit || ( ( ::GetTickCount() / 500 ) % 2 ) == 0;

	// the promotion stars
	static NameKeyType generalID = NAMEKEY( "ControlBar.wnd:ButtonGeneral" );
	GameWindow *general = TheWindowManager ? TheWindowManager->winGetWindowFromId( NULL, generalID ) : NULL;
	static Bool promotionWasPreviewed = FALSE;
	if( general != NULL && m_generalButtonHighlight != NULL )
	{
		const Image *lit = hudAlarmLit( HUD_ALARM_PROMOTION, m_generalButtonHighlight, m_generalButtonEnable );
		GadgetButtonSetHiliteImage( general, lit );
		if( theHudAlarmPreview[ HUD_ALARM_PROMOTION ] )
		{
			GadgetButtonSetEnabledImage( general, blinkLit ? lit : m_generalButtonEnable );
			// an observer's button is disabled and drawn from its disabled picture: that blinks the same
			general->winSetDisabledImage( 0, blinkLit ? lit : theHudStarDisabledArt );
			promotionWasPreviewed = TRUE;
		}
		else if( promotionWasPreviewed )
		{
			// the preview over: the button as the points say (its own flash picks up again on the next tick)
			GadgetButtonSetEnabledImage( general, m_generalButtonEnable );
			general->winSetDisabledImage( 0, theHudStarDisabledArt );
			promotionWasPreviewed = FALSE;
		}
	}

	// the attack lamp: its lit picture is the disabled one
	static Bool attackWasPreviewed = FALSE;
	if( m_radarAttackGlowWindow != NULL && HudAlarm_attackLampArt() != NULL )
	{
		const Image *lit = hudAlarmLit( HUD_ALARM_ATTACK, HudAlarm_attackLampArt(), NULL );
		m_radarAttackGlowWindow->winSetDisabledImage( 0, lit );
		if( theHudAlarmPreview[ HUD_ALARM_ATTACK ] )
		{
			if( m_remainingRadarAttackGlowFrames <= 0 )
				m_radarAttackGlowWindow->winEnable( !blinkLit );
			attackWasPreviewed = TRUE;
		}
		else if( attackWasPreviewed )
		{
			if( m_remainingRadarAttackGlowFrames <= 0 )
				m_radarAttackGlowWindow->winEnable( TRUE );
			attackWasPreviewed = FALSE;
		}
	}
}

/// a picture with something to see in it: FALSE for one whose every pixel is clear (the observer's bar's blank
/// lamp); one whose pixels could not be read is taken as it is
static Bool hudArtShows( const Image *image )
{
	if( image == NULL )
		return FALSE;
	const HudArtPixels &art = hudArtPixels( image );
	if( art.argb.empty() )
		return TRUE;
	for( size_t i = 0; i < art.argb.size(); i++ )
		if( ( art.argb[ i ] >> 24 ) >= 32 )
			return TRUE;
	return FALSE;
}

const Image *ControlBar::alarmArt( Int alarm, Bool lit )
{
	if( alarm == HUD_ALARM_PROMOTION )
		return lit ? hudAlarmLit( HUD_ALARM_PROMOTION, m_generalButtonHighlight, m_generalButtonEnable ) : m_generalButtonEnable;
	if( alarm == HUD_ALARM_ATTACK && lit )
	{
		// the observer's bar has no lamp (its art is blank): the preview shows America's in the same style instead
		const Image *lamp = HudAlarm_attackLampArt();
		if( !hudArtShows( lamp ) && m_controlBarSchemeManager != NULL )
			lamp = m_controlBarSchemeManager->attackLampOf( AsciiString( "America" ) );
		return hudArtShows( lamp ) ? hudAlarmLit( HUD_ALARM_ATTACK, lamp, NULL ) : NULL;
	}
	return NULL;		// the lamp unlit is nothing at all
}

const Image *HudAlarm_art( Int alarm, Bool lit )
{
	return TheControlBar != NULL ? TheControlBar->alarmArt( alarm, lit ) : NULL;
}

//-------------------------------------------------------------------------------------------------
void ControlBar::onPlayerRankChanged(const Player *p)
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	if (!p->isLocalPlayer())
		return;

	if(!(m_lastFlashedAtPointValue > ThePlayerList->getLocalPlayer()->getSciencePurchasePoints()))
	{
		if(TheTransitionHandler && TheInGameUI->getInputEnabled())
			TheTransitionHandler->setGroup("ControlBarArrow");
	}
//	populateSpecialPowerShortcut((Player *)p);
	m_genStarFlash = TRUE;
	/// @todo implement me
	markUIDirty();
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void ControlBar::onPlayerSciencePurchasePointsChanged(const Player *p)
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	if (!p->isLocalPlayer())
		return;
	if(!(m_lastFlashedAtPointValue > ThePlayerList->getLocalPlayer()->getSciencePurchasePoints()))
	{
		if(TheTransitionHandler && TheInGameUI->getInputEnabled())
			TheTransitionHandler->setGroup("ControlBarArrow");
	}
//	populateSpecialPowerShortcut((Player *)p);
	m_genStarFlash = TRUE;
	/// @todo implement me
	markUIDirty();
}

//-------------------------------------------------------------------------------------------------
/** Given the drawables that we have selected into our context sensitive UI, evaluate 
	* and perform all UI manipulations to make the GUI show to the user what we want them
	* to see */
//-------------------------------------------------------------------------------------------------
static DrawableID theTestShownDrawable = INVALID_DRAWABLE_ID;	///< testShowSelected's drawable

void ControlBar::testShowSelected( Drawable *draw )
{
	theTestShownDrawable = draw ? draw->getID() : INVALID_DRAWABLE_ID;
	// selected on the client too (nothing goes to the logic), so its commands show as available to it,
	// and shown at once rather than at the bar's next look at its context
	if( TheInGameUI != NULL )
	{
		TheInGameUI->deselectAllDrawables();
		if( draw != NULL )
			TheInGameUI->selectDrawable( draw );
	}
	evaluateContextUI();
}

void ControlBar::evaluateContextUI( void )
{

	//
	// the UI has been "evaluated" and is now displaying the most current and correct
	// information to the player
	//
	m_UIDirty = FALSE;

	// if our purchase science window is up, we will want to update it by repopulating it.
	if( isPurchaseScienceVisible() )
		populatePurchaseScience( getWatchedPlayer() );

	// erase any current state of the GUI by switching out to the empty context
	switchToContext( CB_CONTEXT_NONE, NULL );

	// the test pictures' unit, shown as its own player sees it selected
	if( theTestShownDrawable != INVALID_DRAWABLE_ID )
	{
		Drawable *shown = TheGameClient ? TheGameClient->findDrawableByID( theTestShownDrawable ) : NULL;
		if( shown != NULL && shown->getObject() != NULL )
		{
			switchToContext( CB_CONTEXT_COMMAND, shown );
			return;
		}
		theTestShownDrawable = INVALID_DRAWABLE_ID;
	}

	//
	// nothing selected: with BuildWithoutWorker on, one of the player's builders stands in and its
	// command bar shows, so a structure can be placed without selecting a dozer first - the logic
	// then sends the idle builder nearest the site (MSG_DOZER_CONSTRUCT).  Off, an empty bar, as
	// 1.04 had it.  m_standInBuilderID is not cleared first: findStandInBuilder reads it to keep
	// the builder it is already showing.
	//
	if( TheInGameUI->getSelectCount() == 0 && !m_isObserverCommandBar )
	{
		Drawable *builder = findStandInBuilder( FALSE );
		m_standInBuilderID = builder ? builder->getID() : INVALID_DRAWABLE_ID;
		if( builder )
			switchToContext( CB_CONTEXT_COMMAND, builder );
		return;
	}

	m_standInBuilderID = INVALID_DRAWABLE_ID;

	// get the list of drawable IDs from the in game UI
	const DrawableList *selectedDrawables = TheInGameUI->getAllSelectedDrawables();

	// sanity
	if( selectedDrawables->empty() == TRUE )
		return;

	//Make sure the selected objects are in fact, controllable! If not, then
	//we don't show any GUI commands for them!!!
	//This is used when we select enemy objects or objects on another team.
	//@todo we may want to show their portrait
	if( !TheInGameUI->areSelectedObjectsControllable() )
	{
		//Also make sure the unit isn't a garrisonable neutral civ team building!
		Drawable *draw = selectedDrawables->front();

		//sanity 
		if( !draw )
		{
			return;
		}
		Object *obj = draw->getObject();
		if( !obj )
		{
			return;
		}
		
		if (obj->getControllingPlayer()
			&& obj->getControllingPlayer()->getPlayerTemplate()
			&& obj->getControllingPlayer()->getPlayerTemplate()->getBeaconTemplate().compare(obj->getTemplate()->getName()) == 0
			)
		{
			switchToContext( CB_CONTEXT_BEACON, draw );
		}
		else
		{
			switchToContext( CB_CONTEXT_NONE, draw );
		}

		//Check for a contain interface and a enemy relationship and reject that!
		ContainModuleInterface *contain = obj->getContain();
		if( contain && contain->getContainMax() > 0 )
		{

			const Player *otherPlayer = contain->getApparentControllingPlayer(ThePlayerList->getLocalPlayer());
			if (!otherPlayer)
				otherPlayer = obj->getControllingPlayer();
			Player *player = ThePlayerList->getLocalPlayer();

			if( !player || !otherPlayer )
			{
				//Sanity.
				return;
			}
			Relationship relation = player->getRelationship( otherPlayer->getDefaultTeam() );

			//Note: All following checks already account for the fact that this object
			//isn't ours.

			//The only case we can actually see a non-controlled controlbar is a neutral garrisonable structure.
			if( !contain->isGarrisonable() || relation != NEUTRAL )
			{
				//Can't peek inside enemy/allied containers period!
				return;
			}
		}
		else
		{
			return;
		}
	}

	//
	// when we have multiple things selected, we will only display the common commands
	// in the center command bar that can be displayed with multi-units selected
	//


	Drawable *drawToEvaluateFor = NULL;
	Bool multiSelect = FALSE;


	if( TheInGameUI->getSelectCount() > 1 )
	{
		// Attempt to isolate a Drawable here to evaluate
		// The need arises when selected is an AngryMob,
		// whose selection actually consists of varied units
		// but is represented in the UI as a single unit,
		// so we must isolate and evaluate only the Nexus 
		drawToEvaluateFor = TheGameClient->findDrawableByID( TheInGameUI->getSoloNexusSelectedDrawableID() ) ;
		multiSelect = ( drawToEvaluateFor == NULL );

	}  
	else // get the first and only drawble in the selection list
		drawToEvaluateFor = selectedDrawables->front();
	


	if( multiSelect )
	{
		switchToContext( CB_CONTEXT_MULTI_SELECT, NULL );
	}  
	else if ( drawToEvaluateFor )// either we have exactly one drawable, or we have isolated one to evaluate for...
	{

		// get the first and only drawble in the selection list
		//Drawable *draw = selectedDrawables->front();

		// sanity
		//if( draw == NULL )
		//	return;

		// get object
		Object *obj = drawToEvaluateFor->getObject();
		if( obj == NULL )
			return;

		// we show no interface for objects being sold
		if( obj->getStatusBits().test( OBJECT_STATUS_SOLD ) )
			return;

		static const NameKeyType key_OCLUpdate = NAMEKEY( "OCLUpdate" );
		OCLUpdate *update = (OCLUpdate*)obj->findUpdateModule( key_OCLUpdate );
	
		//
		// a command center is context sensitive itself, if a side has *NOT* been chosen we display
		// the side select interface for command centers only, but note how under construction is
		// more important than anything
		//
		Bool contextSelected = FALSE;
		if( obj->getStatusBits().test( OBJECT_STATUS_UNDER_CONSTRUCTION ) )
		{

			switchToContext( CB_CONTEXT_UNDER_CONSTRUCTION, drawToEvaluateFor );
			contextSelected = TRUE;

		}  // end else if

		// check for a regular switch to the appropriate context
		if( contextSelected == FALSE )
		{
			ContainModuleInterface *cmi = obj->getContain();

			if( cmi && cmi->isGarrisonable() && obj->getCommandSetString().isEmpty() )
			{
				//Kris: This is a convenient section to graft an inventory commandset for
				//garrisoned troops. However, we only want to use this if we DON'T have
				//a commandset defined. If we do, then trust that the commandset will
				//handle it!

				Player *localPlayer = ThePlayerList->getLocalPlayer();
				Relationship relationship;

				// we cannot select objects that are controlled by our enemies
				relationship = localPlayer->getRelationship( obj->getTeam() );
				if( obj->isLocallyControlled() == TRUE || relationship == NEUTRAL )
					switchToContext( CB_CONTEXT_STRUCTURE_INVENTORY, drawToEvaluateFor );

			}  // end else if
			else if( update )
			{
				switchToContext( CB_CONTEXT_OCL_TIMER, drawToEvaluateFor );
			}
			else if( obj->getCommandSetString().isEmpty() == FALSE )
			{

				switchToContext( CB_CONTEXT_COMMAND, drawToEvaluateFor );

			}  // end else if
			else if (obj->getControllingPlayer()->getPlayerTemplate()->getBeaconTemplate().compare(obj->getTemplate()->getName()) == 0)
			{
				switchToContext( CB_CONTEXT_BEACON, drawToEvaluateFor );
			}
			else 
				switchToContext( CB_CONTEXT_NONE, drawToEvaluateFor );
		}  // end else

	}  // end else	

}  // end evaluateContextUI

//-------------------------------------------------------------------------------------------------
/** The client's way to TheCommandStore.  The census hook stays, so a logic site still asking the
	bar shows up from the tick. */
//-------------------------------------------------------------------------------------------------
const CommandButton *ControlBar::findCommandButton( const AsciiString& name )
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	return TheCommandStore->findCommandButton( name );
}

//-------------------------------------------------------------------------------------------------
const CommandSet *ControlBar::findCommandSet( const AsciiString& name )
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	return TheCommandStore->findCommandSet( name );
}

//-------------------------------------------------------------------------------------------------
/** How many units this click on a build button is worth.  Three rungs, taken from Beyond All
	Reason's build menu, which is the only RTS that treats the batch size as a first class thing:
	shift is a squad, control is a queue, both together is everything the bank will pay for.  The
	same number runs the right button, so whatever a click queued, one right-click of the same
	shape takes back out. */
//-------------------------------------------------------------------------------------------------
Int getBuildBatchCount( void )
{
	if( TheKeyboard->isCtrl() )
		return TheKeyboard->isShift() ? CTRL_SHIFT_BUILD_QUEUE_COUNT : CTRL_BUILD_QUEUE_COUNT;

	return TheKeyboard->isShift() ? SHIFT_BUILD_QUEUE_COUNT : 1;

}  // end getBuildBatchCount

//-------------------------------------------------------------------------------------------------
/** Process a button click for the context sensitive GUI */
//-------------------------------------------------------------------------------------------------
CBCommandStatus ControlBar::processContextSensitiveButtonClick( GameWindow *button,
																																GadgetGameMessage gadgetMessage )
{

	//
	// clicking anything on the bar ends a half-typed general's power row - the player has clearly
	// moved on, and the keys go back to picking rows instead of one of them firing a power.  The
	// keyboard path spends its own row before it sends this, so it is already clear by here
	//
	clearSpecialPowerShortcutRow();

	//
	// The right button only ever takes things back out of a queue - the build queue panel no
	// longer sits in the right HUD to click on. It never runs the command: firing a build or a
	// special power off the right button would make every mis-click on the bar expensive.
	//
	if( gadgetMessage == GBM_SELECTED_RIGHT )
	{
		const CommandButton *command = (const CommandButton *)GadgetButtonGetData( button );
		if( command == NULL )
			return CBC_COMMAND_NOT_USED;

		if( command->getCommandType() == GUI_COMMAND_UNIT_BUILD )
		{
			// a modifier takes the same batch back out that it would have queued
			Int wanted = getBuildBatchCount();
			while( wanted-- > 0 && cancelLastQueuedUnit( command->getThingTemplate() ) )
				;
			return CBC_COMMAND_USED;
		}

		if( command->getCommandType() == GUI_COMMAND_PLAYER_UPGRADE ||
				command->getCommandType() == GUI_COMMAND_OBJECT_UPGRADE )
		{
			cancelQueuedUpgrade( command->getUpgradeTemplate() );
			return CBC_COMMAND_USED;
		}

		return CBC_COMMAND_NOT_USED;
	}

	// call command processing method
	return processCommandUI( button, gadgetMessage );

}  // end processContextSensitiveButtonClick

//-------------------------------------------------------------------------------------------------
/** Take 'upgrade' back out of the queue of whichever selected object is researching it. An upgrade
	* is only ever queued once per building, so unlike a unit there is no "last one" to pick. */
//-------------------------------------------------------------------------------------------------
Bool ControlBar::cancelQueuedUpgrade( const UpgradeTemplate *upgrade )
{
	if( upgrade == NULL )
		return FALSE;

	Bool cancelled = FALSE;
	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	for( DrawableListCIt it = selected->begin(); it != selected->end(); ++it )
	{
		Object *candidate = (*it)->getObject();
		if( candidate == NULL || candidate->getControllingPlayer() != ThePlayerList->getLocalPlayer() )
			continue;

		ProductionUpdateInterface *pu = candidate->getProductionUpdateInterface();
		if( pu == NULL || pu->isUpgradeInQueue( upgrade ) == FALSE )
			continue;

		// the producer travels with the message, as it does for a cancelled unit
		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_CANCEL_UPGRADE );
		msg->appendIntegerArgument( upgrade->getUpgradeNameKey() );
		msg->appendObjectIDArgument( candidate->getID() );
		cancelled = TRUE;
		// an object upgrade is bought per building and one click buys it for the whole selection,
		// so one click takes it back off the whole selection too - keep going
	}

	return cancelled;

}  // end cancelQueuedUpgrade

//-------------------------------------------------------------------------------------------------
/** Cancel the last queued production of 'thing' on the representative producer */
//-------------------------------------------------------------------------------------------------
Bool ControlBar::cancelLastQueuedUnit( const ThingTemplate *thing )
{
	if( thing == NULL )
		return FALSE;

	// with several producers selected there is no one queue on the bar to take from, and the
	// buttons show no queue either, so there is nothing here to cancel
	if( m_currContext == CB_CONTEXT_MULTI_SELECT )
		return FALSE;

	//
	// Look across every selected producer, not just the representative one. A shift-click spreads
	// a batch over all the selected factories, so cancelling only ever on the representative left
	// the units queued on the others unreachable from the bar.
	//
	Object *producer = NULL;
	ProductionUpdateInterface *pu = NULL;
	ProductionID last = PRODUCTIONID_INVALID;

	const DrawableList *selected = TheInGameUI->getAllSelectedDrawables();
	for( DrawableListCIt it = selected->begin(); it != selected->end(); ++it )
	{
		Object *candidate = (*it)->getObject();
		if( candidate == NULL || candidate->getControllingPlayer() != ThePlayerList->getLocalPlayer() )
			continue;

		ProductionUpdateInterface *cpu = candidate->getProductionUpdateInterface();
		if( cpu == NULL )
			continue;

		ProductionID candidateLast = PRODUCTIONID_INVALID;
		for( const ProductionEntry *p = cpu->firstProduction(); p; p = cpu->nextProduction( p ) )
			if( p->getProductionType() == PRODUCTION_UNIT && p->getProductionObject() == thing )
				candidateLast = p->getProductionID();

		if( candidateLast == PRODUCTIONID_INVALID )
			continue;

		// prefer the one the bar is actually showing, otherwise take the first that has any
		producer = candidate;
		pu = cpu;
		last = candidateLast;
		if( m_currentSelectedDrawable && candidate == m_currentSelectedDrawable->getObject() )
			break;
	}

	if( pu == NULL || last == PRODUCTIONID_INVALID )
		return FALSE;

	// the producer travels with the message: in a multi-selection the logic cannot tell
	// which selected object the queue belongs to otherwise
	GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_CANCEL_UNIT_CREATE );
	msg->appendIntegerArgument( last );
	msg->appendObjectIDArgument( producer->getID() );
	return TRUE;

}  // end cancelLastQueuedUnit

//-------------------------------------------------------------------------------------------------
/** The local player's builder that stands in for an empty selection: an idle one if there is
	* one, else any live one.  (Player::iterateObjects callback + driver.) */
//-------------------------------------------------------------------------------------------------
struct StandInBuilderSearch
{
	Object *idle;
	Object *any;
};

static void findStandInBuilderProc( Object *obj, void *userData )
{
	StandInBuilderSearch *s = (StandInBuilderSearch *)userData;
	if( obj->isEffectivelyDead() || obj->getDrawable() == NULL )
		return;
	if( obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || obj->testStatus( OBJECT_STATUS_SOLD ) )
		return;
	AIUpdateInterface *ai = obj->getAI();
	DozerAIInterface *dozer = ai ? ai->getDozerAIInterface() : NULL;
	if( dozer == NULL )
		return;
	if( s->any == NULL )
		s->any = obj;
	// free = no build/repair task and not hauling supplies; walking somewhere does not count
	const SupplyTruckAIInterface *supply = ai->getSupplyTruckAIInterface();
	if( s->idle == NULL && !dozer->isAnyTaskPending() && !( supply && supply->isCurrentlyFerryingSupplies() ) )
		s->idle = obj;
}

Drawable *ControlBar::findStandInBuilder( Bool freeOnly )
{
	// off, the bar is 1.04's: nothing selected is an empty bar, and a build needs a selected worker
	if( !TheGlobalData->m_buildWithoutWorker )
		return NULL;

	Player *player = ThePlayerList->getLocalPlayer();
	if( player == NULL )
		return NULL;

	//
	// The builder already standing in keeps the bar for as long as it is still a builder.  The
	// sweep below answers "the first idle one", and idleness changes on its own: a dozer somewhere
	// across the base finishing a building goes idle and used to take the bar off the one you were
	// working with.  That drops the page you were on and takes the structure off your cursor, in
	// the middle of placing it, because something happened somewhere else.  For a GLA worker it
	// also keeps the fake-structure page it was switched to.
	//
	if( m_standInBuilderID != INVALID_DRAWABLE_ID )
	{
		Drawable *held = TheGameClient->findDrawableByID( m_standInBuilderID );
		Object *obj = held ? held->getObject() : NULL;
		if( obj && obj->getControllingPlayer() == player )
		{
			StandInBuilderSearch check;
			check.idle = NULL;
			check.any = NULL;
			findStandInBuilderProc( obj, &check );
			if( check.any && ( !freeOnly || check.idle ) )
				return held;
		}
	}

	StandInBuilderSearch s;
	s.idle = NULL;
	s.any = NULL;
	player->iterateObjects( findStandInBuilderProc, &s );

	Object *pick = s.idle ? s.idle : ( freeOnly ? NULL : s.any );
	return pick ? pick->getDrawable() : NULL;

}  // end findStandInBuilder

//-------------------------------------------------------------------------------------------------
/** Press the index'th general's power shortcut button, as a mouse click would */
//-------------------------------------------------------------------------------------------------
Bool ControlBar::clearSpecialPowerShortcutRow( void )
{
	if( m_specialPowerShortcutRow < 0 )
		return FALSE;

	m_specialPowerShortcutRow = -1;
	m_specialPowerShortcutRowMs = 0;
	return TRUE;

}  // end clearSpecialPowerShortcutRow

//-------------------------------------------------------------------------------------------------
/** How many of the slots carry a power right now.  populateSpecialPowerShortcut() fills them from
	* the corner and hides the rest, so the ones in use are always the first n - and n is not
	* m_currentlyUsedSpecialPowersButtons, which is how many the general's command set holds in all. */
//-------------------------------------------------------------------------------------------------
Int ControlBar::countVisibleSpecialPowerShortcuts( void )
{
	Int count = 0;
	for( Int i = 0; i < m_currentlyUsedSpecialPowersButtons && i < MAX_SPECIAL_POWER_SHORTCUTS; i++ )
	{
		GameWindow *win = m_specialPowerShortcutButtons[ i ];
		if( win == NULL || win->winIsHidden() )
			break;
		count++;
	}
	return count;

}  // end countVisibleSpecialPowerShortcuts

//-------------------------------------------------------------------------------------------------
/** Which tray slot a press on shortcut key 'index' lands on with the row chord as it stands, or
	SLOT_ARMS_CHORD for a press that names a row, or SLOT_NOTHING.  Changes nothing. */
//-------------------------------------------------------------------------------------------------
Int ControlBar::resolveTrayPress( Int index, Int armedRow, Int visibleSlots )
{
	if( index < 0 )
		return SLOT_NOTHING;

	//
	// what the keys can reach is what is on screen, not the size of the command set the general
	// could eventually fill: a USA player with three powers has one row, and arming the second
	// one would swallow the key after it with nothing to spend it on
	//
	const Int rows = ( visibleSlots + SPECIAL_POWER_SHORTCUT_COLS - 1 ) / SPECIAL_POWER_SHORTCUT_COLS;

	// nothing pending: this press names a row and stops there
	if( armedRow < 0 )
		return index < rows ? SLOT_ARMS_CHORD : SLOT_NOTHING;

	// a row is pending: this press names the power in it
	const Int slot = armedRow * SPECIAL_POWER_SHORTCUT_COLS + index;
	if( index >= SPECIAL_POWER_SHORTCUT_COLS || slot >= visibleSlots )
		return SLOT_NOTHING;

	return slot;

}  // end resolveTrayPress

//-------------------------------------------------------------------------------------------------
Int ControlBar::resolveSpecialPowerShortcutSlot( Int index )
{
	if( m_specialPowerShortcutParent == NULL || m_specialPowerShortcutParent->winIsHidden() )
		return SLOT_NOTHING;

	const Int slot = resolveTrayPress( index, m_specialPowerShortcutRow, countVisibleSpecialPowerShortcuts() );
	if( slot < 0 )
		return slot;

	GameWindow *win = m_specialPowerShortcutButtons[ slot ];
	return ( win == NULL || win->winIsHidden() ) ? SLOT_NOTHING : slot;

}  // end resolveSpecialPowerShortcutSlot

//-------------------------------------------------------------------------------------------------
ControlBar::PressOutcome ControlBar::peekSpecialPowerShortcutPress( Int index, GameWindow **button )
{
	*button = NULL;

	const Int slot = resolveSpecialPowerShortcutSlot( index );
	if( slot == SLOT_NOTHING )
		return PRESS_DOES_NOTHING;

	if( slot == SLOT_ARMS_CHORD )
	{
		// the first power in the row this key would name that the second key could fire
		const Int visible = countVisibleSpecialPowerShortcuts();
		const Int first = index * SPECIAL_POWER_SHORTCUT_COLS;
		for( Int i = first; i < first + SPECIAL_POWER_SHORTCUT_COLS && i < visible; i++ )
		{
			GameWindow *w = m_specialPowerShortcutButtons[ i ];
			if( w && !w->winIsHidden() && BitTest( w->winGetStatus(), WIN_STATUS_ENABLED ) )
			{
				*button = w;
				break;
			}
		}
		return PRESS_ARMS_CHORD;
	}

	*button = m_specialPowerShortcutButtons[ slot ];
	return BitTest( (*button)->winGetStatus(), WIN_STATUS_ENABLED ) ? PRESS_FIRES : PRESS_IS_REFUSED;

}  // end peekSpecialPowerShortcutPress

//-------------------------------------------------------------------------------------------------
/** One key cannot reach eleven powers laid out three to a row, so it takes two: the first press
	* picks the row - a group of three, standing as a column: F1 the one against the console, F2 the
	* one right of it - and the second picks the power in it, F1 being the bottom one.  Until a row is picked only the head of each row is labelled,
	* with the key that picks that row; once one is, the labels move onto its three powers. */
//-------------------------------------------------------------------------------------------------
void ControlBar::pressSpecialPowerShortcut( Int index )
{
	// a press that cannot reach the tray at all leaves a pending row alone
	if( index < 0 || m_specialPowerShortcutParent == NULL || m_specialPowerShortcutParent->winIsHidden() )
		return;

	const Int slot = resolveSpecialPowerShortcutSlot( index );

	if( slot == SLOT_ARMS_CHORD )
	{
		m_specialPowerShortcutRow = index;
		m_specialPowerShortcutRowMs = Clock_Milliseconds();
		return;
	}

	//
	// a row that was pending is spent by this press either way - a key that names no power in
	// that row simply cancels
	//
	clearSpecialPowerShortcutRow();
	if( slot == SLOT_NOTHING )
		return;

	GameWindow *win = m_specialPowerShortcutButtons[ slot ];

	if( BitTest( win->winGetStatus(), WIN_STATUS_ENABLED ) )
	{
		// the bar's parent runs ControlBarSystem, the same callback a real click reaches
		TheWindowManager->winSendSystemMsg( m_specialPowerShortcutParent, GBM_SELECTED,
																				(WindowMsgData)win, win->winGetWindowId() );
		if( !GlassSound_window( win, GLASS_SOUND_FOR_PRESS ) )
		{
			AudioEventRTS buttonClick( "GUIGenShortcutClick" );
			if( TheAudio )
				TheAudio->addAudioEvent( &buttonClick );
		}
	}
	else
	{
		AudioEventRTS disabledClick( "GUIClickDisabled" );
		if( TheAudio )
			TheAudio->addAudioEvent( &disabledClick );
	}

}  // end pressSpecialPowerShortcut

//-------------------------------------------------------------------------------------------------
/** Process a button click for the context sensitive GUI */
//-------------------------------------------------------------------------------------------------
CBCommandStatus ControlBar::processContextSensitiveButtonTransition( GameWindow *button, 
																																GadgetGameMessage gadgetMessage )
{

	// call command processing method
	return processCommandTransitionUI( button, gadgetMessage );

}  // end processContextSensitiveButtonClick


//-------------------------------------------------------------------------------------------------
/** Switch the user interface to the new context specified and fill out any of the
	* art and/or buttons that we need to for the new context using data from the object
	* passed in */
//-------------------------------------------------------------------------------------------------
void ControlBar::switchToContext( ControlBarContext context, Drawable *draw )
{

	// restore the right hud to a plain window
	setPortraitByObject( NULL );

	Object *obj = draw ? draw->getObject() : NULL;
	setPortraitByObject( obj );

	// if we're switching context, we have to repopulate the hotkey manager
	if(TheHotKeyManager)
		TheHotKeyManager->reset();

	// ... and also remove any radius cursor that is active.
	TheInGameUI->setRadiusCursorNone();

	// save a pointer for the currently selected drawable
	m_currentSelectedDrawable = draw;

	if (IsInGameChatActive() == FALSE && TheGameLogic && !TheGameLogic->isInShellGame()) {
		TheWindowManager->winSetFocus( NULL );
	}

	// hide/un-hide the appropriate windows for the context
	switch( context )
	{

		//-------------------------------------------------------------------------------------------------
		case CB_CONTEXT_NONE:
		{

			// show or hide the right window groups
			//m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide( TRUE );
			m_contextParent[ CP_COMMAND ]->winHide( TRUE );
			m_contextParent[ CP_BUILD_QUEUE ]->winHide( TRUE );
			m_contextParent[ CP_BEACON ]->winHide( TRUE );
			m_contextParent[ CP_UNDER_CONSTRUCTION ]->winHide( TRUE );
			m_contextParent[ CP_OCL_TIMER ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_INFO ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_LIST ]->winHide( TRUE );

			//Clear any potentially flashing buttons!
			for( int i = 0; i < MAX_COMMANDS_PER_SET; i++ )
			{
				// the implementation won't necessarily use the max number of windows possible
				if (m_commandWindows[ i ]) 
				{
					m_commandWindows[ i ]->winClearStatus( WIN_STATUS_FLASHING );
				}
			}
			// if there is a current selected drawable then we wil display a selection portrait if present
			if( draw )
			{
				//Get the current thing template.
				const ThingTemplate *thing = draw->getTemplate();

				//Special case -- if we are a GLA hole, then get the rebuild building template
				Object *obj = draw->getObject();
				if( obj && obj->isKindOf( KINDOF_REBUILD_HOLE ) )
				{
					RebuildHoleBehaviorInterface *rhbi = RebuildHoleBehavior::getRebuildHoleBehaviorInterfaceFromObject( obj );
					if( rhbi )
					{
						thing = rhbi->getRebuildTemplate();
					}
				}

				//Set the correct portrait.
				setPortraitByObject( obj );
			}

			// do not show any rally point marker
			showRallyPoint( NULL );
			
			break;

		}  // end none

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_COMMAND:
		{

			// show or hide the right window groups
			//m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide( TRUE );
			m_contextParent[ CP_COMMAND ]->winHide( FALSE );
			m_contextParent[ CP_BUILD_QUEUE ]->winHide( TRUE );
			m_contextParent[ CP_BEACON ]->winHide( TRUE );
			m_contextParent[ CP_UNDER_CONSTRUCTION ]->winHide( TRUE );
			m_contextParent[ CP_OCL_TIMER ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_INFO ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_LIST ]->winHide( TRUE );
			
			// fill the specific UI info
			populateCommand( draw->getObject() );

			// the selection portrait; the build queue panel never takes the right HUD over
			if( obj )
				setPortraitByObject( obj );

			break;

		}  // end command

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_STRUCTURE_INVENTORY:
		{

			// show or hide the right window groups
			//m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide( TRUE );
			m_contextParent[ CP_COMMAND ]->winHide( FALSE );
			m_contextParent[ CP_BUILD_QUEUE ]->winHide( TRUE );
			m_contextParent[ CP_BEACON ]->winHide( TRUE );
			m_contextParent[ CP_UNDER_CONSTRUCTION ]->winHide( TRUE );
			m_contextParent[ CP_OCL_TIMER ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_INFO ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_LIST ]->winHide( TRUE );

			// fill the specific UI info
			populateStructureInventory( draw->getObject() );

			break;

		}  // end inventory

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_BEACON:
		{

			// show or hide the right window groups
			//m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide( TRUE );
			m_contextParent[ CP_COMMAND ]->winHide( TRUE );
			m_contextParent[ CP_BUILD_QUEUE ]->winHide( TRUE );
			m_contextParent[ CP_BEACON ]->winHide( FALSE );
			m_contextParent[ CP_UNDER_CONSTRUCTION ]->winHide( TRUE );
			m_contextParent[ CP_OCL_TIMER ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_INFO ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_LIST ]->winHide( TRUE );

			
			// fill the specific UI info			
			populateBeacon( draw->getObject() );

			break;

		}  // end beacon

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_UNDER_CONSTRUCTION:
		{

			// show or hide the right window groups
			//m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide( TRUE );
			m_contextParent[ CP_COMMAND ]->winHide( TRUE );
			m_contextParent[ CP_BUILD_QUEUE ]->winHide( TRUE );
			m_contextParent[ CP_BEACON ]->winHide( TRUE );
			m_contextParent[ CP_UNDER_CONSTRUCTION ]->winHide( FALSE );
			m_contextParent[ CP_OCL_TIMER ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_INFO ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_LIST ]->winHide( TRUE );

			// fill the specific UI info
			populateUnderConstruction( draw->getObject() );

			break;

		}  // end under construction

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_OCL_TIMER:
		{

			// show or hide the right window groups
//			m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide( TRUE );
			m_contextParent[ CP_COMMAND ]->winHide( TRUE );
			m_contextParent[ CP_BUILD_QUEUE ]->winHide( TRUE );
			m_contextParent[ CP_BEACON ]->winHide( TRUE );
			m_contextParent[ CP_UNDER_CONSTRUCTION ]->winHide( TRUE );
			m_contextParent[ CP_OCL_TIMER ]->winHide( FALSE );
			m_contextParent[ CP_OBSERVER_INFO ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_LIST ]->winHide( TRUE );

			// fill the specific UI info
			populateOCLTimer( draw->getObject() );

			break;

		}  // end under construction

		//---------------------------------------------------------------------------------------------
		case CB_CONTEXT_MULTI_SELECT:
		{

			// show or hide the right window groups
//			m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide( TRUE );
			m_contextParent[ CP_COMMAND ]->winHide( FALSE );		// multi select shows common commands
			m_contextParent[ CP_BUILD_QUEUE ]->winHide( TRUE );
			m_contextParent[ CP_BEACON ]->winHide( TRUE );
			m_contextParent[ CP_UNDER_CONSTRUCTION ]->winHide( TRUE );
			m_contextParent[ CP_OCL_TIMER ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_INFO ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_LIST ]->winHide( TRUE );


			// fill the specific UI info
			populateMultiSelect();

			break;

		}  // end multi select
		case CB_CONTEXT_OBSERVER_LIST:
		{

			// show or hide the right window groups
//			m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide( TRUE );
			m_contextParent[ CP_COMMAND ]->winHide( TRUE );
			m_contextParent[ CP_BUILD_QUEUE ]->winHide( TRUE );
			m_contextParent[ CP_BEACON ]->winHide( TRUE );
			m_contextParent[ CP_UNDER_CONSTRUCTION ]->winHide( TRUE );
			m_contextParent[ CP_OCL_TIMER ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_INFO ]->winHide( TRUE );
			m_contextParent[ CP_OBSERVER_LIST ]->winHide( FALSE );


			// fill the specific UI info
			populateObserverList();
			break;

		}  // end multi select

		//---------------------------------------------------------------------------------------------
		default:
		{

			DEBUG_ASSERTCRASH( 0, ("ControlBar::switchToContext, unknown context '%d'\n", context) );
			break;

		}  // end default

	}  // end switch

	// save our context
	m_currContext = context;

}  // end switchToContext

void ControlBar::setCommandBarBorder( GameWindow *button, CommandButtonMappedBorderType type)
{
	if(!button)
		return;

	switch( type )
	{
		case COMMAND_BUTTON_BORDER_BUILD:
		{
			GadgetButtonSetBorder(button, m_commandButtonBorderBuildColor);
			break;
		}
		//-------------------------------------------------------------------------------------------------
		case COMMAND_BUTTON_BORDER_UPGRADE:
		{
			GadgetButtonSetBorder(button, m_commandButtonBorderUpgradeColor );
			break;
		}
		//-------------------------------------------------------------------------------------------------
		case COMMAND_BUTTON_BORDER_ACTION:
		{
			GadgetButtonSetBorder(button, m_commandButtonBorderActionColor);
			break;
		}
		//-------------------------------------------------------------------------------------------------
		case COMMAND_BUTTON_BORDER_SYSTEM:
		{
			GadgetButtonSetBorder(button, m_commandButtonBorderSystemColor);
			break;
		}

		//-------------------------------------------------------------------------------------------------
		case COMMAND_BUTTON_BORDER_NONE:
		default:
			GadgetButtonSetBorder(button, GAME_COLOR_UNDEFINED, FALSE);
	}
}


//-------------------------------------------------------------------------------------------------
/** Set the command data into the control */
//-------------------------------------------------------------------------------------------------

//-------------------------------------------------------------------------------------------------
void ControlBar::setControlCommand( GameWindow *button, const CommandButton *commandButton )
{

	// the window must be a gadget button
	if( button->winGetInputFunc() != GadgetPushButtonInput )
	{

		DEBUG_ASSERTCRASH( 0, ("setControlCommand: Window is not a button\n") );
		return;

	}  // end if

	// sanity
	if( commandButton == NULL )
	{

		DEBUG_ASSERTCRASH( 0, ("setControlCommand: NULL commandButton passed in\n") );
		return;

	}  // end if

	//
	// set the button gadget control to be a normal button or a check like button if
	// the command says it needs one
	//
	if( BitTest( commandButton->getOptions(), CHECK_LIKE ))
		GadgetButtonEnableCheckLike( button, TRUE, FALSE );
	else
		GadgetButtonEnableCheckLike( button, FALSE, FALSE );

	//
	// set the imagry ... note that for 99% of the command buttons it's sufficient to specify
	// only the disabled, enabled, hilite, and hilite pushed images.  For push-like buttons
	// we actually utilize all the state available to a GameWindow.  We will replicate the
	// hilite pushed image to be the enabled pushed image ... and we will also replicate
	// the disabled image to be the disabled pushed image.  For complete control over all
	// the states of these buttons we would add additional lines to the INI for a command
	// button and store those additional images in the command button 
	//
	if( commandButton->getButtonImage() )
		GadgetButtonSetEnabledImage( button, commandButton->getButtonImage() );

	//if( commandButton->getDisabledImage() )
	//{
	//	GadgetButtonSetDisabledImage( button, commandButton->getDisabledImage() );
	//	GadgetButtonSetDisabledSelectedImage( button, commandButton->getDisabledImage() );
	//}  //end if
	//if( commandButton->getHiliteImage() )
	//	GadgetButtonSetHiliteImage( button, commandButton->getHiliteImage() );
	//if( commandButton->getPushedImage() )
	//{
	//	GadgetButtonSetHiliteSelectedImage( button, commandButton->getPushedImage() );
	//	GadgetButtonSetEnabledSelectedImage( button, commandButton->getPushedImage() );
	//}  // end if

	// set the text
	if( commandButton->getTextLabel().isEmpty() == FALSE || !commandButton->getScienceVec().empty()) 
	{
		button->winSetTooltipFunc(commandButtonTooltip);
	}
	else
	{
		// a button with no label has no build tooltip either - clear the func, the window is
		// recycled and would otherwise keep the one the previous occupant installed.
		button->winSetTooltipFunc( NULL );
		GadgetButtonSetText( button, UnicodeString( u"" ) );
	}

	// save the command in the user data of the window
	GadgetButtonSetData(button, (void*)commandButton);
	//button->winSetUserData( commandButton );

	// a recycled button must not keep the previous occupant's count badge
	GadgetButtonSetCount( button, 0 );

	setCommandBarBorder(button, commandButton->getCommandButtonMappedBorderType());
	
	// A builder standing in for an empty selection lends the keys its buildings and nothing else.
	// Nobody selected it, so its orders keep no letter: H with nothing selected is the command map's
	// (view the command center), not the GLA worker's switch to fake buildings, and S stops nothing.
	// Its buildings give up a letter the command map uses bare too (issue 128): with the grid on they
	// sit on Q and W, and with nothing selected those still select everything and every aircraft.
	// the command bar window slot the button sits in, -1 off the bar
	Int barSlot = -1;
	for( Int slot = 0; slot < MAX_COMMANDS_PER_SET; slot++ )
		if( m_commandWindows[ slot ] == button )
			barSlot = slot;
	const Bool standIn = barSlot >= 0 && m_standInBuilderID != INVALID_DRAWABLE_ID && m_currentSelectedDrawable
		&& m_currentSelectedDrawable->getID() == m_standInBuilderID;
	const Bool standInOrder = standIn && commandButton->getCommandType() != GUI_COMMAND_DOZER_CONSTRUCT;

	// the key is the one the player gave the button on the launcher's Hotkeys page, or else the
	// game's own, the letter after the '&' in the button's label - the English label's in every
	// language, so a Turkish or German player presses what an English one does - and the button
	// wears it in its top left corner.  With the command bar grid on, a bar button's key is its
	// window slot's letter unless the player gave it one.
	if( TheHotKeyManager )
	{
		WideChar letter = standInOrder ? 0 : HotKeyManager::playerButtonKey( commandButton->getName(),
			TheGameText ? TheGameText->fetchEnglishHotKey( commandButton->getTextLabel() ) : 0,
			commandButton->getCommandType(), barSlot, barSlot >= 0 ? m_commandUpgradeRank[ barSlot ] : -1 );
		if( standIn && letter != 0 && HotKeyManager::commandMapHolds( HotKeyManager::nameOf( letter ) ) )
			letter = 0;
		// the badge shows a letter only while this window holds the key: one that lost it to a
		// stronger or earlier button shows none, and one that takes it wipes the badge it took it from
		GameWindow *displaced = NULL;
		const AsciiString key = letter != 0 ? HotKeyManager::nameOf( letter ) : AsciiString::TheEmptyString;
		if( letter != 0 && TheHotKeyManager->addHotKey( button, key, barSlot, &displaced ) )
		{
			const WideChar text[ 2 ] = { letter, 0 };
			GadgetButtonSetText( button, UnicodeString( text ) );
			button->winSetStatus( WIN_STATUS_SHORTCUT_BUTTON );
			const UnicodeString shown = displaced ? displaced->winGetText() : UnicodeString::TheEmptyString;
			if( shown.getLength() == 1 && HotKeyManager::nameOf( shown.getCharAt( 0 ) ) == key )
			{
				GadgetButtonSetText( displaced, UnicodeString( u"" ) );
				displaced->winClearStatus( WIN_STATUS_SHORTCUT_BUTTON );
			}
		}
		else
		{
			GadgetButtonSetText( button, UnicodeString( u"" ) );
			button->winClearStatus( WIN_STATUS_SHORTCUT_BUTTON );
		}
	}

	GadgetButtonSetAltSound(button, "GUICommandBarClick");

}  // end setControlCommand

//-------------------------------------------------------------------------------------------------
void CommandButton::cacheButtonImage()
{
	if (!TheMappedImageCollection) {
		return;
	}
	if( m_buttonImageName.isNotEmpty() )
	{
		m_buttonImage = TheMappedImageCollection->findImageByName( m_buttonImageName );
		DEBUG_ASSERTCRASH( m_buttonImage, ("CommandButton: %s is looking for button image %s but can't find it. Skipping...", m_name.str(), m_buttonImageName.str() ) );
		m_buttonImageName.clear();	// we're done with this, so nuke it
	}
}

//-------------------------------------------------------------------------------------------------
/** post process step, after all commands and command sets are loaded */
//-------------------------------------------------------------------------------------------------
void ControlBar::postProcessCommands( void )
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	for ( CommandButton *button = TheCommandStore->friend_getCommandButtons(); button; button = button->friend_getNext() )
	{
		// a map.ini's edit of a button is an override hanging off it, not a button in this list
		for ( Overridable *o = button; o; o = o->friend_getNextOverride() )
			static_cast<CommandButton *>( o )->cacheButtonImage();
	}
}

//-------------------------------------------------------------------------------------------------
/** set the command for the button identified by the window name
	* NOTE that parent may be NULL, it only helps to speed up the search for a particular
	* window ID */
//-------------------------------------------------------------------------------------------------
void ControlBar::setControlCommand( const AsciiString& buttonWindowName, GameWindow *parent,
																		const CommandButton *commandButton )
{
	UnsignedInt winID = TheNameKeyGenerator->nameToKey( buttonWindowName );
	GameWindow *win = TheWindowManager->winGetWindowFromId( parent, winID );

	if( win == NULL )
	{

		DEBUG_ASSERTCRASH( 0, ("setControlCommand: Unable to find window '%s'\n", buttonWindowName.str()) );
		return;

	}  // end if

	// call the workhorse
	setControlCommand( win, commandButton );

}  // end setControlCommand

//-------------------------------------------------------------------------------------------------
/** show/hide the portrait window image */
//-------------------------------------------------------------------------------------------------
void ControlBar::setPortraitByImage( const Image *image )
{

	if( image )
	{
		m_rightHUDUnitSelectParent->winHide(FALSE);
		m_rightHUDCameoWindow->winSetEnabledImage( 0, image );
		//m_rightHUDWindow->winSetEnabledImage( 0, image );
		m_rightHUDWindow->winClearStatus( WIN_STATUS_IMAGE );
		m_rightHUDCameoWindow->winSetStatus( WIN_STATUS_IMAGE );
		for(Int i = 0; i < MAX_UPGRADE_CAMEO_UPGRADES; ++i)
			m_rightHUDUpgradeCameos[i]->winHide(TRUE);

	}  // end if
	else
	{
		m_rightHUDWindow->winSetStatus( WIN_STATUS_IMAGE );
		m_rightHUDCameoWindow->winClearStatus( WIN_STATUS_IMAGE );
		m_rightHUDUnitSelectParent->winHide(TRUE);
		for(Int i = 0; i < MAX_UPGRADE_CAMEO_UPGRADES; ++i)
			m_rightHUDUpgradeCameos[i]->winHide(TRUE);
		//m_rightHUDWindow->winSetEnabledImage( 0, image );
		//m_rightHUDWindow->winSetStatus( WIN_STATUS_IMAGE );

	}

}  // end setPortraitByImage

//-------------------------------------------------------------------------------------------------
/** show/hide the portrait image by object.  We like to use this method as opposed to the
	* plain image one above so that we can build more intelligence into what portrait to
	* show for an object given its current state or object type */
//-------------------------------------------------------------------------------------------------
void ControlBar::setPortraitByObject( Object *obj )
{
	// a builder standing in for an empty selection lends the bar its buildings and nothing else: its
	// portrait, name and health beside it read as that worker being selected, so the well stays empty
	if( obj && m_standInBuilderID != INVALID_DRAWABLE_ID && obj->getDrawable()
			&& obj->getDrawable()->getID() == m_standInBuilderID )
		obj = NULL;

	// the multi-select unit grid lives over this same HUD; a plain portrait means it must
	// go, and so must the selection-count badge a one-type selection put on the portrait.
	// updateMultiSelectStrip re-applies its own look right after calling in here.
	for( size_t tile = 0; tile < m_multiSelectTiles.size(); tile++ )
		if( m_multiSelectTiles[ tile ] )
			m_multiSelectTiles[ tile ]->winHide( TRUE );
	GadgetButtonSetCount( m_rightHUDCameoWindow, 0 );

	if( obj )
	{
		if( obj->isKindOf( KINDOF_SHOW_PORTRAIT_WHEN_CONTROLLED ) && !obj->isLocallyControlled() )
		{
			//Handles civ vehicles without terrorists in them
			setPortraitByObject( NULL );
			return;
		}

		const ThingTemplate *thing = obj->getTemplate();
		Player *player = obj->getControllingPlayer();
		
		//If we have an enemy stealth disguised unit, swap portraits!
		Drawable *draw = obj->getDrawable();
		if( draw && draw->getStealthLook() == STEALTHLOOK_DISGUISED_ENEMY )
		{
			thing = draw->getTemplate();
			if( thing->isKindOf( KINDOF_SHOW_PORTRAIT_WHEN_CONTROLLED ) )
			{
				//If a bomb truck disguises as a civ vehicle, don't use it's portrait (or else you'll see the terrorist).
				setPortraitByObject( NULL );
				return;
			}
      StealthUpdate *stealth = obj->getStealth();
			if( stealth && stealth->isDisguised() )
			{
				//Fake player upgrades too!
				player = ThePlayerList->getNthPlayer( stealth->getDisguisedPlayerIndex() );
			}
		}
		
		const Image* portrait = thing->getSelectedPortraitImage();

		m_rightHUDUnitSelectParent->winHide(FALSE);
		// enable the window window as an image window and set the image
		m_rightHUDCameoWindow->winSetEnabledImage( 0, portrait );

		//Display the veterancy rank of the object on the portrait.
		const Image *image = calculateVeterancyOverlayForObject( obj );
		GadgetButtonDrawOverlayImage( m_rightHUDCameoWindow, image );

		//m_rightHUDWindow->winSetEnabledImage( 0, portrait );
		m_rightHUDWindow->winClearStatus( WIN_STATUS_IMAGE );
		m_rightHUDCameoWindow->winSetStatus( WIN_STATUS_IMAGE );

		// a player's upgrades are his research, which nobody else can see on the battlefield, so they
		// light only for the local player, his allies and a watcher; an enemy's or a neutral's portrait
		// lights only what the unit carries itself, its drones and add-ons.  Retail lit them all
		Player *local = ThePlayerList->getLocalPlayer();
		const Bool researchShown = player && ( !local->isPlayerActive() || player == local
																					 || local->getRelationship( player->getDefaultTeam() ) == ALLIES );

		for(Int i = 0; i < MAX_UPGRADE_CAMEO_UPGRADES; ++i)
		{
			AsciiString upgradeName = thing->getUpgradeCameoName(i);
			if(upgradeName.isEmpty())
			{
				m_rightHUDUpgradeCameos[i]->winHide(TRUE);
				continue;
			}
			const UpgradeTemplate *ut =  TheUpgradeCenter->findUpgrade(upgradeName);
			if(!ut)
			{
				m_rightHUDUpgradeCameos[i]->winHide(TRUE);
				continue;
			}

			m_rightHUDUpgradeCameos[i]->winHide(FALSE);
			m_rightHUDUpgradeCameos[i]->winSetEnabledImage( 0, ut->getButtonImage() );
			m_rightHUDUpgrades[i] = ut;
			if( obj->hasUpgrade(ut) )
			{
				//Object level upgrades
				m_rightHUDUpgradeCameos[i]->winEnable( TRUE );
			}
			else if( researchShown && player->hasUpgradeComplete( ut ) )
			{
				//Player level upgrades
				m_rightHUDUpgradeCameos[i]->winEnable( TRUE );
			}
			else
			{
				//Failure
				m_rightHUDUpgradeCameos[i]->winEnable( FALSE );
			}
		}
	

	}  // end if
	else
	{
		m_rightHUDUnitSelectParent->winHide(TRUE);
		m_rightHUDWindow->winSetStatus( WIN_STATUS_IMAGE );
		m_rightHUDCameoWindow->winClearStatus( WIN_STATUS_IMAGE );
		for(Int i = 0; i < MAX_UPGRADE_CAMEO_UPGRADES; ++i)
			m_rightHUDUpgradeCameos[i]->winHide(TRUE);

		//Clear any overlay the portrait had on it.
		GadgetButtonDrawOverlayImage( m_rightHUDCameoWindow, NULL );
	}

}  // end setPortraitByObject

// ------------------------------------------------------------------------------------------------
/** Show a rally point marker at the world location specified.  If no location is specified
	* any marker that we might have visible is hidden */
// ------------------------------------------------------------------------------------------------
void ControlBar::showRallyPoint( const Coord3D *loc )
{

	// if loc is NULL, destroy any rally point drawble we have shown
	if( loc == NULL )
	{

		// destroy rally point drawable if present
		if( m_rallyPointDrawableID != INVALID_DRAWABLE_ID )
			TheGameClient->destroyDrawable( TheGameClient->findDrawableByID( m_rallyPointDrawableID ) );
		m_rallyPointDrawableID = INVALID_DRAWABLE_ID;

	}  // end if
	else
	{
		Drawable *marker = NULL;

		// create a rally point drawble if necessary
		if( m_rallyPointDrawableID == INVALID_DRAWABLE_ID )
		{

			const ThingTemplate* ttn = TheThingFactory->findTemplate("RallyPointMarker");
			if (!ttn)
				return;
			marker = TheThingFactory->newDrawable( ttn );
			DEBUG_ASSERTCRASH( marker, ("showRallyPoint: Unable to create rally point drawable\n") );
			if (marker)
			{
				marker->setDrawableStatus(DRAWABLE_STATUS_NO_SAVE);
				m_rallyPointDrawableID = marker->getID();
			}

		}  // end if
		else
			marker = TheGameClient->findDrawableByID( m_rallyPointDrawableID );

		// sanity
		DEBUG_ASSERTCRASH( marker, ("showRallyPoint: No rally point marker found\n" ) );

		// set the position of the rally point drawble to the position passed in
		marker->setPosition( loc );
		marker->setOrientation( TheGlobalData->m_downwindAngle );//To blow down wind -- ML

		// set the marker colors to that of the local player
		Player *player = ThePlayerList->getLocalPlayer();

		if (TheGlobalData->m_timeOfDay == TIME_OF_DAY_NIGHT)
			marker->setIndicatorColor( player->getPlayerNightColor() );
		else
			marker->setIndicatorColor( player->getPlayerColor() );

	}  // end else

}  // end showRallyPoint

// ------------------------------------------------------------------------------------------------
/** Show a rally point marker at the world location specified.  If no location is specified
	* any marker that we might have visible is hidden */
// ------------------------------------------------------------------------------------------------
void ControlBar::showIdleButtons( Bool show )
{
	static const NameKeyType ids[ 4 ] =
	{
		NAMEKEY( "ControlBar.wnd:ButtonIdleWorker" ),
		NAMEKEY( "ControlBar.wnd:ButtonIdleInfantry" ),
		NAMEKEY( "ControlBar.wnd:ButtonIdleVehicle" ),
		NAMEKEY( "ControlBar.wnd:ButtonIdleAircraft" ),
	};
	for( Int i = 0; i < 4; i++ )
	{
		GameWindow *win = TheWindowManager->winGetWindowFromId( NULL, ids[ i ] );
		if( win )
			win->winHide( !show );
	}
}

void ControlBar::setControlBarSchemeByPlayer(Player *p)
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	if(m_controlBarSchemeManager)
		m_controlBarSchemeManager->setControlBarSchemeByPlayer(p);

	static NameKeyType buttonGeneralID = NAMEKEY("ControlBar.wnd:ButtonGeneral");
	GameWindow *buttonGeneral = TheWindowManager->winGetWindowFromId( NULL, buttonGeneralID );

	if( !p->isPlayerActive() )
	{
		m_isObserverCommandBar = TRUE;
		switchToContext( CB_CONTEXT_OBSERVER_LIST, NULL );
		DEBUG_LOG(("We're loading the Observer Command Bar\n"));

		showIdleButtons( FALSE );
		if (buttonGeneral)
			buttonGeneral->winEnable(FALSE);
	}
	else
	{
		switchToContext( CB_CONTEXT_NONE, NULL );
		m_isObserverCommandBar = FALSE;
		// what was showing is gone, and no selection event will bring it back: the selection's or
		// the stand-in builder's command set has to be evaluated again
		markUIDirty();

		showIdleButtons( TRUE );
		if (buttonGeneral)
		{
			buttonGeneral->winHide(FALSE);
			buttonGeneral->winEnable(TRUE);
		}
	}
	restoreStageAfterScheme();
}

//-------------------------------------------------------------------------------------------------
/** A scheme change lays the bar out again at full size.  A bar the player minimised stays that way:
	* switching seats, or clicking another player's unit while watching, used to throw the whole bar
	* back up over the battlefield the player had just cleared it off.  A new match starts at full
	* size because reset() puts the stage back first. */
//-------------------------------------------------------------------------------------------------
void ControlBar::restoreStageAfterScheme( void )
{
	switchControlBarStage( m_currentControlBarStage == CONTROL_BAR_STAGE_LOW ? CONTROL_BAR_STAGE_LOW
																																					: CONTROL_BAR_STAGE_DEFAULT );
}

void ControlBar::setControlBarSchemeByPlayerTemplate( const PlayerTemplate *pt)
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	if(m_controlBarSchemeManager)
		m_controlBarSchemeManager->setControlBarSchemeByPlayerTemplate(pt);

	static NameKeyType buttonGeneralID = NAMEKEY("ControlBar.wnd:ButtonGeneral");
	GameWindow *buttonGeneral = TheWindowManager->winGetWindowFromId( NULL, buttonGeneralID );

	if(pt == ThePlayerTemplateStore->findPlayerTemplate(TheNameKeyGenerator->nameToKey("FactionObserver")))
	{
		m_isObserverCommandBar = TRUE;
		switchToContext( CB_CONTEXT_OBSERVER_LIST, NULL );
		DEBUG_LOG(("We're loading the Observer Command Bar\n"));

		showIdleButtons( FALSE );
		if (buttonGeneral)
			buttonGeneral->winEnable(FALSE);
	}
	else
	{
		switchToContext( CB_CONTEXT_NONE, NULL );
		m_isObserverCommandBar = FALSE;
		// what was showing is gone, and no selection event will bring it back: the selection's or
		// the stand-in builder's command set has to be evaluated again
		markUIDirty();

		showIdleButtons( TRUE );
		if (buttonGeneral)
		{
			buttonGeneral->winHide(FALSE);
			buttonGeneral->winEnable(TRUE);
		}
	}
	restoreStageAfterScheme();

	hidePurchaseScience();
}

void ControlBar::setControlBarSchemeByName(const AsciiString& name)
{
	if(m_controlBarSchemeManager)
		m_controlBarSchemeManager->setControlBarScheme( name );
		switchControlBarStage(CONTROL_BAR_STAGE_DEFAULT);

}

/** (G380) The page a picture is on, loaded once: the pictures on the buttons, the portraits and the upgrades each read their page from the disk
	* when the first of them was shown - eleven milliseconds of one picture, in the middle of a fight. */
static void preloadPageOf( const Image *image, std::map< AsciiString, Int > &pages )
{
	if( image == NULL || BitTest( image->getStatus(), IMAGE_STATUS_RAW_TEXTURE ) || image->getFilename().isEmpty() )
		return;
	if( ++pages[ image->getFilename() ] == 1 )
		TheDisplay->preloadImageTexture( image->getFilename() );
}

void ControlBar::preloadAssets( TimeOfDay timeOfDay )
{
	if (m_controlBarSchemeManager)
		m_controlBarSchemeManager->preloadAssets( timeOfDay );

	const Int64 start = Clock_Ticks();
	std::map< AsciiString, Int > pages;
	if( TheCommandStore )
		for( const CommandButton *button = TheCommandStore->getCommandButtons(); button; button = button->getNext() )
			preloadPageOf( button->getButtonImage(), pages );
	if( TheThingFactory )
		for( const ThingTemplate *thing = TheThingFactory->firstTemplate(); thing; thing = thing->friend_getNextTemplate() )
		{
			preloadPageOf( thing->getButtonImage(), pages );
			preloadPageOf( thing->getSelectedPortraitImage(), pages );
		}
	if( TheUpgradeCenter )
		for( const UpgradeTemplate *upgrade = TheUpgradeCenter->firstUpgradeTemplate(); upgrade; upgrade = upgrade->friend_getNext() )
			preloadPageOf( upgrade->getButtonImage(), pages );
	DEBUG_LOG(( "PRELOAD: %u pages of the interface's pictures in %.0f ms\n", (UnsignedInt)pages.size(),
		(Real)( ( Clock_Ticks() - start ) * 1000.0 / Clock_Ticks_Per_Second() ) ));
}

void ControlBar::updateBuildQueueDisabledImages( const Image *image )
{
	if(!image)
		return;
	// We have to do this because the build queue data might have been reset
	static NameKeyType buildQueueIDs[ MAX_BUILD_QUEUE_BUTTONS ];
	static Bool idsInitialized = FALSE;
	Int i;

	// get name key ids for the build queue buttons
	if( idsInitialized == FALSE )
	{
		AsciiString buttonName;

		for( i = 0; i < MAX_BUILD_QUEUE_BUTTONS; i++ )
		{
			
			buttonName.format( "ControlBar.wnd:ButtonQueue%02d", i + 1 );
			buildQueueIDs[ i ] = TheNameKeyGenerator->nameToKey( buttonName );

		}  // end for i

		idsInitialized = TRUE;

	}  // end if

	// get window pointers to all the buttons for the build queue
	for( i = 0; i < MAX_BUILD_QUEUE_BUTTONS; i++ )
	{

		// get window commented out cause I believe we already set this.  We'll see in a few minutes
		m_queueData[ i ].control = TheWindowManager->winGetWindowFromId( m_contextParent[ CP_BUILD_QUEUE ],
																																		 buildQueueIDs[ i ] );

		GadgetButtonSetDisabledImage( m_queueData[ i ].control, image );

	}  // end for i

}

void ControlBar::updateRightHUDImage( const Image *image )
{
	if(!m_rightHUDWindow || !image)
		return;
	m_rightHUDWindow->winSetEnabledImage(0, image);

}

void ControlBar::updateBuildUpClockColor( Color color)
{
	m_buildUpClockColor = color;
}



void ControlBar::updateCommanBarBorderColors(Color build, Color action, Color upgrade, Color system )
{
	m_commandButtonBorderBuildColor = build;
	m_commandButtonBorderActionColor = action;
	m_commandButtonBorderUpgradeColor = upgrade;
	m_commandButtonBorderSystemColor = system;
}

// ---------------------------------------------------------------------------------------
// hides the communicator button
void ControlBar::hideCommunicator( Bool b )
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	//sanity
	if( m_communicatorButton != NULL )
		m_communicatorButton->winHide( b );
}

// ---------------------------------------------------------------------------------------
// Outside hook so when the genera's head is pushed, we can switch to the purchase science
// context
void ControlBar::updatePurchaseScience( void )
{
//	if(m_generalsScreenAnimate && TheGlobalData->m_animateWindows)
//	{
//		Bool wasFinished = m_generalsScreenAnimate->isFinished();
//		m_generalsScreenAnimate->update();
//		if (m_generalsScreenAnimate->isFinished() && !wasFinished && m_generalsScreenAnimate->isReversed())
//			m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide(TRUE);
//	}
}

void ControlBar::showPurchaseScience( void )
{

	if(TheScriptEngine->isGameEnding())
		return;

	// (2026-12-05) HUD Edit Mode has the window up to be placed: it is not opened over that, or it would take Edit
	// Mode's presses for presses off it (WindowXlat); with Edit Mode gone it is as the player had it
	if( m_purchaseScienceEditShown )
		return;

	//
	// Watching, the screen is one player's in particular and the selection is what names him.  With
	// nothing selected there is nobody to open it on, so the key does nothing rather than putting up
	// a general the watcher did not ask for.  The painting behind it is his side's, which is the
	// same scheme the bar is already wearing by then - evaluateContextUI put it on when he was
	// selected.
	//
	Player *watched = getWatchedPlayer();
	if( watched != ThePlayerList->getLocalPlayer() && getSelectedPlayer() == NULL )
		return;

	populatePurchaseScience(watched);
	m_genStarFlash = FALSE;
	if( m_purchaseScienceOpen )
		return;
	m_purchaseScienceOpen = TRUE;

	// opening our own promotion screen lets go of whatever was selected, so the letters on it
	// answer to the powers and not to a unit's bar
	if( watched == ThePlayerList->getLocalPlayer() && TheInGameUI != NULL && TheInGameUI->getSelectCount() > 0 )
		TheInGameUI->deselectAllDrawables();
	//switchToContext(CB_CONTEXT_PURCHASE_SCIENCE, NULL);
	m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide(FALSE);
	// the screen's foot (to 434 of 600) runs under the command bar's top edge (416), and the first
	// window under the pointer takes the click, so the screen goes in front of the bar while it is up
	m_contextParent[ CP_PURCHASE_SCIENCE ]->winBringToTop();
	// (2026-12-04) the glass pane has no painted fade: it is simply there
	if (TheGlobalData->m_animateWindows && !HudGlass_isOn())
	{
		// a fade still running out is ended first, or it would hide the screen it just showed
		TheTransitionHandler->remove("GenExpFade");
		TheTransitionHandler->setGroup("GenExpFade");
	}
		//m_generalsScreenAnimate->registerGameWindow( m_contextParent[ CP_PURCHASE_SCIENCE ], WIN_ANIMATION_SLIDE_TOP, TRUE, 200 );

}

void ControlBar::hidePurchaseScience( void )
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	clearPurchaseScienceColumn();
	PowersPath_setEditing( FALSE );	// (2026-12-11; G19) picking a powers path ends with the window

	const Bool wasOpen = m_purchaseScienceOpen;
	m_purchaseScienceOpen = FALSE;

	//
	// Closing plays the opening backwards: the painted screen runs its fade in reverse, which hides
	// it at the end.  The window stays up meanwhile, which is why the open state is ours and not its
	// hidden flag.
	//
	if( wasOpen && m_contextParent[ CP_PURCHASE_SCIENCE ] && TheGlobalData->m_animateWindows && !HudGlass_isOn() )
	{
		TheTransitionHandler->reverse( "GenExpFade" );
		return;
	}

	//
	// The fade drives winHide on this window itself, frame by frame, and it holds the window hidden
	// for its first few frames.  So the screen's own hidden flag is not the question "is it open" -
	// a second press of the key while the fade was still running read the window as hidden and
	// opened it again, and a press after that was undone the moment the fade's next frame put the
	// window back.  We keep the answer ourselves, and the fade is taken off before we close.
	//
	if( TheTransitionHandler )
		TheTransitionHandler->remove( "GenExpFade" );

	if( m_contextParent[ CP_PURCHASE_SCIENCE ] )
	{
		m_contextParent[ CP_PURCHASE_SCIENCE ]->winHide( TRUE );
	}
}

Bool ControlBar::isPurchaseScienceVisible( void )
{
	return m_purchaseScienceOpen && m_contextParent[ CP_PURCHASE_SCIENCE ] != NULL;
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05) HUD Edit Mode puts the General's Promotions window up
	* with it, as one of its pieces: otherwise it could only be looked at by
	* opening it with its button.  It is shown, not opened - the window is
	* not open as far as anything else asks (isPurchaseScienceVisible), so a press off it does not shut it and take the press
	* (WindowXlat), no key marks or buys a power (pressPurchaseScienceColumn, the letters' keys), nothing is deselected and
	* nothing sounds - and Edit Mode's own window stays over it.  Its powers, points and rank are filled in as opening fills
	* them, with each power's key letter on its tile, so it looks as it will.  Edit Mode gone, the window is as the player had
	* it: shut, or (Edit Mode was opened from the glass replay bar with it open) open again, filled in afresh. */
//-------------------------------------------------------------------------------------------------
Bool ControlBar::showPurchaseScienceForEditMode( Bool on )
{
	GameWindow *window = m_contextParent[ CP_PURCHASE_SCIENCE ];
	if( !on )
	{
		if( !m_purchaseScienceEditShown )
			return FALSE;
		m_purchaseScienceEditShown = FALSE;
		const Bool reopen = m_purchaseScienceEditWasOpen && window != NULL
			&& !( TheScriptEngine != NULL && TheScriptEngine->isGameEnding() );
		m_purchaseScienceEditWasOpen = FALSE;
		if( window == NULL )
			return FALSE;
		if( reopen )
		{
			m_purchaseScienceOpen = TRUE;
			populatePurchaseScience( getWatchedPlayer() );
			window->winHide( FALSE );
			window->winBringToTop();
		}
		else
			window->winHide( TRUE );
		DEBUG_LOG(( "GENERAL'S PROMOTIONS: HUD Edit Mode gone, the window %s\n", reopen ? "open again, as it was" : "shut" ));
		return FALSE;
	}

	if( window == NULL || ( TheScriptEngine != NULL && TheScriptEngine->isGameEnding() ) )
		return FALSE;
	// up already; a new bar style puts it away (a scheme change shuts it), and it comes straight back
	if( m_purchaseScienceEditShown && !window->winIsHidden() )
		return FALSE;
	if( !m_purchaseScienceEditShown )
	{
		m_purchaseScienceEditShown = TRUE;
		m_purchaseScienceEditWasOpen = m_purchaseScienceOpen;
		m_purchaseScienceOpen = FALSE;
		clearPurchaseScienceColumn();
		populatePurchaseScience( getWatchedPlayer() );
		// the key letters painted on the tiles once, as an open window paints them: no column is marked, nothing can be bought
		m_purchaseScienceOpen = TRUE;
		updatePurchaseScienceHotKeys();
		m_purchaseScienceOpen = FALSE;
		DEBUG_LOG(( "GENERAL'S PROMOTIONS: up with HUD Edit Mode (it was %s)\n", m_purchaseScienceEditWasOpen ? "open" : "shut" ));
	}
	// a fade still running (the Escape menu shut the window a moment ago) is ended, or it would hide what Edit Mode shows
	if( TheTransitionHandler != NULL )
		TheTransitionHandler->remove( "GenExpFade" );
	window->winHide( FALSE );
	// in front of the bar, as it opens; Edit Mode's own window goes back over it (the caller)
	window->winBringToTop();
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05) The General's Promotions window where the player has put it in HUD Edit Mode and at his size
	* (HUD_ELEMENT_PROMOTIONS: PromotionsX, PromotionsY, PromotionsSize in HudLayout.ini), in every bar style.  It hangs from
	* the middle of its top edge as it hangs from the top of the screen, so a size grows it down and out to both sides.  Each
	* window of it is placed from its own rectangle where initWindows laid it out (thePromotionHome), not from its parent's,
	* as layoutPanels places the bar's, and its lettering sized with it; the tiles' key letters are sized where they are
	* painted (updatePurchaseScienceHotKeys).  Under the glass each window then stands where the picture has it at the new
	* size (GlassPromotion_relaid).  Nothing saved, or 100% and not moved: EA's place and size, today's window exactly. */
//-------------------------------------------------------------------------------------------------
/// a window of the promotion window and everything in it, as initWindows left them
static void promotionRecord( GameWindow *win, Int parentX, Int parentY )
{
	PromotionHome home;
	ICoord2D pos, size;
	win->winGetPosition( &pos.x, &pos.y );
	win->winGetSize( &size.x, &size.y );
	home.rect.lo.x = parentX + pos.x;
	home.rect.lo.y = parentY + pos.y;
	home.rect.hi.x = home.rect.lo.x + size.x;
	home.rect.hi.y = home.rect.lo.y + size.y;
	home.baseFont = home.appliedFont = win->winGetFont();
	home.sizesFont = TRUE;
	thePromotionHome[ win ] = home;
	for( GameWindow *child = win->winGetChild(); child != NULL; child = child->winGetNext() )
		promotionRecord( child, home.rect.lo.x, home.rect.lo.y );
}

/// ...and put where the carry takes them, everything it holds with it
static void promotionPlace( GameWindow *win, const HudCarry &carry, Int parentX, Int parentY )
{
	PromotionHomeMap::iterator it = thePromotionHome.find( win );
	if( it == thePromotionHome.end() )
		return;		// a window made since (the layout makes none): left as it is
	PromotionHome &home = it->second;
	const Int x0 = carry.toX( (Real)home.rect.lo.x ), y0 = carry.toY( (Real)home.rect.lo.y );
	const Int x1 = carry.toX( (Real)home.rect.hi.x ), y1 = carry.toY( (Real)home.rect.hi.y );
	ICoord2D pos, size;
	win->winGetPosition( &pos.x, &pos.y );
	win->winGetSize( &size.x, &size.y );
	if( pos.x != x0 - parentX || pos.y != y0 - parentY )
		win->winSetPosition( x0 - parentX, y0 - parentY );
	if( size.x != x1 - x0 || size.y != y1 - y0 )
		win->winSetSize( x1 - x0, y1 - y0 );
	GameFont *font = win->winGetFont();
	if( home.sizesFont && font != NULL )
	{
		if( font != home.appliedFont )
			home.baseFont = font;		// somebody has set a font since: that one is its 100%
		GameFont *sized = HudLayout_font( home.baseFont, carry.k );
		if( sized != NULL && sized != font )
			win->winSetFont( sized );
		home.appliedFont = sized != NULL ? sized : font;
	}
	for( GameWindow *child = win->winGetChild(); child != NULL; child = child->winGetNext() )
		promotionPlace( child, carry, x0, y0 );
}

void ControlBar::placePurchaseScienceForHud( void )
{
	GameWindow *root = m_contextParent[ CP_PURCHASE_SCIENCE ];
	if( root == NULL || TheDisplay == NULL )
		return;
	ICoord2D parentAt;
	parentAt.x = parentAt.y = 0;
	if( root->winGetParent() != NULL )
		root->winGetParent()->winGetScreenPosition( &parentAt.x, &parentAt.y );
	if( root != thePromotionRoot || thePromotionHome.empty() )
	{
		thePromotionHome.clear();
		thePromotionRoot = root;
		thePromotionPlaced = FALSE;
		promotionRecord( root, parentAt.x, parentAt.y );
		GameWindow *const *tiles[ 3 ] = { m_sciencePurchaseWindowsRank1, m_sciencePurchaseWindowsRank3, m_sciencePurchaseWindowsRank8 };
		const Int tileCount[ 3 ] = { MAX_PURCHASE_SCIENCE_RANK_1, MAX_PURCHASE_SCIENCE_RANK_3, MAX_PURCHASE_SCIENCE_RANK_8 };
		for( Int set = 0; set < 3; set++ )
		{
			for( Int i = 0; i < tileCount[ set ]; i++ )
			{
				PromotionHomeMap::iterator it = thePromotionHome.find( tiles[ set ][ i ] );
				if( it != thePromotionHome.end() )
					it->second.sizesFont = FALSE;
			}
		}
	}
	const IRegion2D home = thePromotionHome[ root ].rect;
	const HudCarry carry = HudLayout_carry( HUD_ELEMENT_PROMOTIONS, ( home.lo.x + home.hi.x ) * 0.5f, (Real)home.lo.y );
	if( thePromotionPlaced && carry.k == thePromotionCarry.k && carry.dx == thePromotionCarry.dx && carry.dy == thePromotionCarry.dy
			&& carry.ax == thePromotionCarry.ax && carry.ay == thePromotionCarry.ay )
		return;		// where it is already
	const Bool first = !thePromotionPlaced;		// a new layout of the window (a drag in Edit Mode is not logged step by step)
	promotionPlace( root, carry, parentAt.x, parentAt.y );
	thePromotionCarry = carry;
	thePromotionPlaced = TRUE;
	GlassPromotion_relaid();
	// up in Edit Mode, the tiles' key letters go to the new size at once (an open window sizes them every frame)
	if( m_purchaseScienceEditShown && !m_purchaseScienceOpen )
	{
		m_purchaseScienceOpen = TRUE;
		updatePurchaseScienceHotKeys();
		m_purchaseScienceOpen = FALSE;
	}
	if( first && !carry.isIdentity() )
		DEBUG_LOG(( "GENERAL'S PROMOTIONS: the window at %d,%d - %d,%d (%d%%)\n", carry.toX( (Real)home.lo.x ), carry.toY( (Real)home.lo.y ),
								carry.toX( (Real)home.hi.x ), carry.toY( (Real)home.hi.y ), REAL_TO_INT_FLOOR( carry.k * 100.0f + 0.5f ) ));
}

//-------------------------------------------------------------------------------------------------
/** The button 'depth' rows down a promotion screen column: the 1 point science on top, the three
	* 3 point ones under it, the 5 point one at the bottom.  The 3 point block is the only one five
	* columns wide, so the fifth column has a top and a bottom that do not exist. */
//-------------------------------------------------------------------------------------------------
/** Which of the screen's three rows a column and depth land in - 1, 3 or 8 for the point cost the
	* row sells, 0 where the layout has no button - and the index inside that row's window array.
	* A free function so the mapping can be checked without standing a ControlBar up. */
Int ControlBar_purchaseScienceRank( Int column, Int depth, Int *indexOut )
{
	if( indexOut )
		*indexOut = -1;

	if( column < 0 || column >= PURCHASE_SCIENCE_COLUMNS || depth < 0 )
		return 0;

	if( depth == 0 )
	{
		if( column >= MAX_PURCHASE_SCIENCE_RANK_1 )
			return 0;
		if( indexOut )
			*indexOut = column;
		return 1;
	}

	if( depth <= PURCHASE_SCIENCE_RANK_3_PER_COLUMN )
	{
		const Int slot = column * PURCHASE_SCIENCE_RANK_3_PER_COLUMN + ( depth - 1 );
		if( slot >= MAX_PURCHASE_SCIENCE_RANK_3 )
			return 0;
		if( indexOut )
			*indexOut = slot;
		return 3;
	}

	if( depth == PURCHASE_SCIENCE_COLUMN_DEPTH - 1 )
	{
		if( column >= MAX_PURCHASE_SCIENCE_RANK_8 )
			return 0;
		if( indexOut )
			*indexOut = column;
		return 8;
	}

	return 0;

}  // end ControlBar_purchaseScienceRank

GameWindow *ControlBar::purchaseScienceWindow( Int column, Int depth )
{
	Int index = -1;
	switch( ControlBar_purchaseScienceRank( column, depth, &index ) )
	{
		case 1:	return m_sciencePurchaseWindowsRank1[ index ];
		case 3:	return m_sciencePurchaseWindowsRank3[ index ];
		case 8:	return m_sciencePurchaseWindowsRank8[ index ];
	}

	return NULL;

}  // end purchaseScienceWindow

//-------------------------------------------------------------------------------------------------
/** What a press on that column would buy: the topmost science in it that is on screen and can be
	* bought this instant.  populatePurchaseScience() has already done that arithmetic - it enables
	* exactly the ones the player has the prerequisites and the points for - so a science already
	* owned, still locked, or too expensive is skipped and the key reaches the next one down. */
//-------------------------------------------------------------------------------------------------
GameWindow *ControlBar::purchaseScienceCandidate( Int column )
{
	for( Int depth = 0; depth < PURCHASE_SCIENCE_COLUMN_DEPTH; depth++ )
	{
		GameWindow *win = purchaseScienceWindow( column, depth );
		if( win == NULL || win->winIsHidden() )
			continue;
		if( BitTest( win->winGetStatus(), WIN_STATUS_ENABLED ) )
			return win;
	}

	return NULL;

}  // end purchaseScienceCandidate

//-------------------------------------------------------------------------------------------------
/** forget a marked column, so the next number marks one again */
//-------------------------------------------------------------------------------------------------
Bool ControlBar::clearPurchaseScienceColumn( void )
{
	if( m_purchaseScienceColumn < 0 )
		return FALSE;

	m_purchaseScienceColumn = -1;
	m_purchaseScienceColumnMs = 0;
	return TRUE;

}  // end clearPurchaseScienceColumn

//-------------------------------------------------------------------------------------------------
/** Paint the column numbers onto the promotion screen.  With nothing marked every column wears its
	* key on the science that key would buy next; once a column is marked it is the only number left
	* on the screen, which is what says the same key again spends the point. */
//-------------------------------------------------------------------------------------------------
static WideChar generalsPowerKeyLetter( const CommandButton *cmd );

void ControlBar::updatePurchaseScienceHotKeys( void )
{
	if( !isPurchaseScienceVisible() )
	{
		clearPurchaseScienceColumn();
		return;
	}

	// a column marked and then thought better of expires on its own, like a powers tray row
	if( m_purchaseScienceColumn >= 0
			&& Clock_Milliseconds() - m_purchaseScienceColumnMs > CHORD_TIMEOUT_MS )
		clearPurchaseScienceColumn();

	// the promotion screen ships its own big yellow font; the key reads like a command bar label
	GameWindow *model = m_commandWindows[ 0 ];
	// (2026-12-05) ...at the size HUD Edit Mode has the window at (100%: the label's own)
	GameFont *keyFont = model ? HudLayout_font( ControlBar_unscaledFont( model ), HudLayout_get( HUD_ELEMENT_PROMOTIONS ).scale ) : NULL;

	for( Int column = 0; column < PURCHASE_SCIENCE_COLUMNS; column++ )
	{
		GameWindow *candidate = purchaseScienceCandidate( column );

		// the number keys pick teams on this screen as they did in 1.04 (SelectionXlat), so a column
		// key here would name a key that buys nothing
		UnicodeString label;

		for( Int depth = 0; depth < PURCHASE_SCIENCE_COLUMN_DEPTH; depth++ )
		{
			GameWindow *win = purchaseScienceWindow( column, depth );
			if( win == NULL )
				continue;

			if( win == candidate && label.isEmpty() == FALSE )
			{
				if( model )
				{
					win->winSetFont( keyFont );
					win->winSetEnabledTextColors( model->winGetEnabledTextColor(), model->winGetEnabledTextBorderColor() );
					win->winSetHiliteTextColors( model->winGetHiliteTextColor(), model->winGetHiliteTextBorderColor() );
				}

				// the shortcut flag is what puts the label in the corner instead of the middle
				win->winSetStatus( WIN_STATUS_SHORTCUT_BUTTON );
				GadgetButtonSetText( win, label );
			}
			else
			{
				// the letter that buys this cameo's power while the screen is open, in its corner
				const WideChar powerKey = win->winIsHidden() ? 0
					: generalsPowerKeyLetter( (const CommandButton *)GadgetButtonGetData( win ) );
				if( powerKey != 0 )
				{
					if( model )
					{
						win->winSetFont( keyFont );
						win->winSetEnabledTextColors( model->winGetEnabledTextColor(), model->winGetEnabledTextBorderColor() );
						win->winSetHiliteTextColors( model->winGetHiliteTextColor(), model->winGetHiliteTextBorderColor() );
					}
					const WideChar keyText[ 2 ] = { powerKey, 0 };
					win->winSetStatus( WIN_STATUS_SHORTCUT_BUTTON );
					GadgetButtonSetText( win, UnicodeString( keyText ) );
				}
				else
				{
					win->winClearStatus( WIN_STATUS_SHORTCUT_BUTTON );
					GadgetButtonSetText( win, UnicodeString( u"" ) );
				}
			}
		}
	}

}  // end updatePurchaseScienceHotKeys

//-------------------------------------------------------------------------------------------------
/** A promotion point is spent for good, so the number keys buy in two presses like the general's
	* powers fire in two: the first press marks the next science that column will sell you, the same
	* key again buys it.  Another number marks that column instead, Escape closes the screen, and a
	* mark left alone for CHORD_TIMEOUT_MS drops by itself. */
//-------------------------------------------------------------------------------------------------
void ControlBar::pressPurchaseScienceColumn( Int column )
{
	if( !isPurchaseScienceVisible() || column < 0 || column >= PURCHASE_SCIENCE_COLUMNS )
		return;

	GameWindow *win = purchaseScienceCandidate( column );

	// a first press, or a press on some other column: this one only marks
	if( m_purchaseScienceColumn != column )
	{
		m_purchaseScienceColumn = column;
		m_purchaseScienceColumnMs = Clock_Milliseconds();
		updatePurchaseScienceHotKeys();

		// a column with nothing left to sell says so rather than sitting there armed
		if( win == NULL && TheAudio )
		{
			AudioEventRTS disabledClick( "GUIClickDisabled" );
			TheAudio->addAudioEvent( &disabledClick );
			clearPurchaseScienceColumn();
		}
		return;
	}

	// the same key again: buy what it marked
	clearPurchaseScienceColumn();
	if( win == NULL )
		return;

	// GenExpParent runs GeneralsExpPointsSystem, the callback a real click on the cameo reaches
	TheWindowManager->winSendSystemMsg( m_contextParent[ CP_PURCHASE_SCIENCE ], GBM_SELECTED,
																			(WindowMsgData)win, win->winGetWindowId() );
	if( TheAudio && !GlassSound_window( win, GLASS_SOUND_FOR_PRESS ) )
	{
		AudioEventRTS buttonClick( "GUIGenShortcutClick" );
		TheAudio->addAudioEvent( &buttonClick );
	}

	updatePurchaseScienceHotKeys();

}  // end pressPurchaseScienceColumn

//-------------------------------------------------------------------------------------------------
/** The letter a general's power answers to: the one the player gave this very button in
	* Hotkeys.ini, or else the one he gave any other button for the same power - the Command
	* Center's Spy Drone button for the tray's Spy Drone, or for the cameo that sells its science.
	* Only a letter the player set counts; a label's own letter never does.
	* 2026-12-11: a power built like a building (GLA's Sneak Attack) is a power too, so the cameo that
	* sells it wears its letter; and a general's own copy of a power that has no letter anywhere (the
	* Demolition General's Ambush, Demo_Command_AmbushFromShortcut) takes the letter of the power it copies,
	* the button named without the general's prefix (Command_AmbushFromShortcut). */
//-------------------------------------------------------------------------------------------------
static Bool generalsPowerPassType( Int pass, Int type )
{
	// the tray's buttons first: a power's letter is the tray's, where a building's bar may carry the building's
	if( pass == 0 )
		return type == GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT || type == GUI_COMMAND_SPECIAL_POWER_CONSTRUCT_FROM_SHORTCUT;
	return type == GUI_COMMAND_SPECIAL_POWER || type == GUI_COMMAND_SPECIAL_POWER_CONSTRUCT;
}

/// "Demo_Command_AmbushFromShortcut" -> "Command_AmbushFromShortcut"; empty for a name that is no general's copy
static AsciiString generalsPowerPlainName( const AsciiString& name )
{
	const char *full = name.str();
	const char *under = full != NULL ? strchr( full, '_' ) : NULL;
	if( under == NULL || under == full || strncmp( under + 1, "Command_", 8 ) != 0 )
		return AsciiString::TheEmptyString;
	return AsciiString( under + 1 );
}

//-------------------------------------------------------------------------------------------------
/** (G68, 2026-12-16) A cameo
	* that sells a science a
	* unit needs to be
	* built (the Pathfinder, the Stealth Fighter): the letter of that unit's build button as the bar of the building that builds
	* it shows it - the player's own for the button at that slot, the grid's, the label's (setControlCommand's rule), so another
	* key profile shows its own.  The watched general's side's unit first.  Where the button stands is looked up once a science
	* and side; its letter is asked for every time, so a new key map is seen at once. */
//-------------------------------------------------------------------------------------------------
namespace
{
struct ScienceBuildButton
{
	ScienceType science;
	AsciiString side;
	const CommandButton *button;	///< NULL: nothing is built with it
	Int barSlot, upgradeRank;
};
std::vector< ScienceBuildButton > theScienceBuildButtons;

Bool unitNeedsScience( const ThingTemplate *unit, const ScienceVec& sciences )
{
	for( Int p = 0; p < unit->getPrereqCount(); p++ )
	{
		const ScienceVec& want = unit->getNthPrereq( p )->getSciencePrereqs();
		for( size_t s = 0; s < want.size(); s++ )
			if( std::find( sciences.begin(), sciences.end(), want[ s ] ) != sciences.end() )
				return TRUE;
	}
	return FALSE;
}

/// the build button for 'unit' on the bar of a building that builds it, with its slot and its place among the bar's upgrades
Bool findBuildButton( const ThingTemplate *unit, ScienceBuildButton *found )
{
	for( Int p = 0; p < unit->getPrereqCount(); p++ )
	{
		const ThingTemplate *facilities[ 8 ];
		const Int count = unit->getNthPrereq( p )->getAllPossibleBuildFacilityTemplates( facilities, 8 );
		for( Int f = 0; f < count; f++ )
		{
			const CommandSet *set = facilities[ f ] ? TheControlBar->findCommandSet( facilities[ f ]->friend_getCommandSetString() ) : NULL;
			if( set == NULL )
				continue;
			Int types[ MAX_COMMANDS_PER_SET ], ranks[ MAX_COMMANDS_PER_SET ];
			for( Int slot = 0; slot < MAX_COMMANDS_PER_SET; slot++ )
				types[ slot ] = set->getCommandButton( slot ) ? set->getCommandButton( slot )->getCommandType() : GUI_COMMAND_NONE;
			HotKeyManager::commandBarUpgradeRanks( types, MAX_COMMANDS_PER_SET, ranks );
			for( Int slot = 0; slot < MAX_COMMANDS_PER_SET; slot++ )
			{
				const CommandButton *button = set->getCommandButton( slot );
				if( button == NULL || button->getCommandType() != GUI_COMMAND_UNIT_BUILD || button->getThingTemplate() == NULL
						|| button->getThingTemplate()->getName() != unit->getName() )
					continue;
				found->button = button;
				found->barSlot = slot;
				found->upgradeRank = ranks[ slot ];
				return TRUE;
			}
		}
	}
	return FALSE;
}

const ScienceBuildButton& scienceBuildButton( const ScienceVec& sciences, const AsciiString& side )
{
	for( size_t i = 0; i < theScienceBuildButtons.size(); i++ )
		if( theScienceBuildButtons[ i ].science == sciences[ 0 ] && theScienceBuildButtons[ i ].side == side )
			return theScienceBuildButtons[ i ];
	ScienceBuildButton entry;
	entry.science = sciences[ 0 ];
	entry.side = side;
	entry.button = NULL;
	entry.barSlot = -1;
	entry.upgradeRank = -1;
	if( TheThingFactory != NULL )
	{
		// the side's own unit first, then anybody's
		for( Int pass = 0; pass < 2 && entry.button == NULL; pass++ )
		{
			if( pass == 0 && side.isEmpty() )
				continue;
			for( const ThingTemplate *unit = TheThingFactory->firstTemplate(); unit != NULL && entry.button == NULL;
					 unit = unit->friend_getNextTemplate() )
			{
				if( pass == 0 && unit->getDefaultOwningSide().compareNoCase( side ) != 0 )
					continue;
				if( unitNeedsScience( unit, sciences ) )
					findBuildButton( unit, &entry );
			}
		}
	}
	theScienceBuildButtons.push_back( entry );
	return theScienceBuildButtons.back();
}
}	// namespace

static WideChar purchaseScienceBuildLetter( const CommandButton *cmd )
{
	if( cmd == NULL || cmd->getCommandType() != GUI_COMMAND_PURCHASE_SCIENCE || cmd->getScienceVec().empty() || TheControlBar == NULL )
		return 0;
	const Player *player = TheControlBar->getWatchedPlayer();
	const AsciiString side = player != NULL && player->getPlayerTemplate() != NULL ? player->getPlayerTemplate()->getSide()
		: AsciiString::TheEmptyString;
	const ScienceBuildButton& found = scienceBuildButton( cmd->getScienceVec(), side );
	if( found.button == NULL )
		return 0;
	return HotKeyManager::playerButtonKey( found.button->getName(),
		TheGameText ? TheGameText->fetchEnglishHotKey( found.button->getTextLabel() ) : 0,
		found.button->getCommandType(), found.barSlot, found.upgradeRank );
}

static WideChar generalsPowerKeyLetter( const CommandButton *cmd )
{
	if( cmd == NULL || TheControlBar == NULL )
		return 0;

	WideChar letter = HotKeyManager::playerButtonKey( cmd->getName(), 0, cmd->getCommandType() );

	// the tray's button for the power first: its letter is the power's own, where the button on a
	// building's bar may carry the building's
	const SpecialPowerTemplate *power = cmd->getSpecialPowerTemplate();
	const ScienceVec& sciences = cmd->getScienceVec();
	enum { SAME_KEPT = 8 };
	const CommandButton *sameFound[ SAME_KEPT ];
	Int sameCount = 0;
	for( Int pass = 0; pass < 2 && letter == 0; pass++ )
	{
		for( const CommandButton *other = TheControlBar->getCommandButtons(); other != NULL && letter == 0;
				 other = other->getNext() )
		{
			if( other == cmd || !generalsPowerPassType( pass, other->getCommandType() ) )
				continue;

			const SpecialPowerTemplate *otherPower = other->getSpecialPowerTemplate();
			Bool same = power != NULL && otherPower == power;
			// a cameo that sells a science: the power that science opens, or a level of it
			const ScienceVec& otherSciences = other->getScienceVec();
			for( size_t i = 0; !same && i < sciences.size(); i++ )
			{
				same = ( otherPower != NULL && otherPower->getRequiredScience() == sciences[ i ] ) ||
							 std::find( otherSciences.begin(), otherSciences.end(), sciences[ i ] ) != otherSciences.end();
			}
			if( same )
			{
				letter = HotKeyManager::playerButtonKey( other->getName(), 0, other->getCommandType() );
				if( sameCount < SAME_KEPT )
					sameFound[ sameCount++ ] = other;
			}
		}
	}

	// a general's own copy of the power, with no letter anywhere: the letter of the power it copies
	for( Int i = -1; i < sameCount && letter == 0; i++ )
	{
		const CommandButton *button = i < 0 ? cmd : sameFound[ i ];
		const AsciiString plain = generalsPowerPlainName( button->getName() );
		if( !plain.isEmpty() )
			letter = HotKeyManager::playerButtonKey( plain, 0, button->getCommandType() );
	}

	// (G68) a science that lets a unit be built, and no power's letter: the unit's build letter
	if( letter == 0 )
		letter = purchaseScienceBuildLetter( cmd );

	return letter;
}

static AsciiString generalsPowerKeyName( const CommandButton *cmd )
{
	const WideChar letter = generalsPowerKeyLetter( cmd );
	return letter != 0 ? HotKeyManager::nameOf( letter ) : AsciiString::TheEmptyString;
}

//-------------------------------------------------------------------------------------------------
Bool ControlBar::isSpecialPowerShortcutButton( const GameWindow *win ) const
{
	for( Int slot = 0; win != NULL && slot < MAX_SPECIAL_POWER_SHORTCUTS; slot++ )
		if( m_specialPowerShortcutButtons[ slot ] == win )
			return TRUE;
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
extern void BeamPilot_notePowerKey( void );

Bool ControlBar::pressGeneralsPowerKey( const AsciiString& key )
{
	if( key.isEmpty() || TheWindowManager == NULL )
		return FALSE;

	BeamPilot_notePowerKey();	// a particle cannon fired by key may be drawn a path (InGameUI.cpp)

	// the promotion screen is open: the letter buys
	if( isPurchaseScienceVisible() )
	{
		GameWindow **rows[ 3 ] = { m_sciencePurchaseWindowsRank1, m_sciencePurchaseWindowsRank3, m_sciencePurchaseWindowsRank8 };
		const Int counts[ 3 ] = { MAX_PURCHASE_SCIENCE_RANK_1, MAX_PURCHASE_SCIENCE_RANK_3, MAX_PURCHASE_SCIENCE_RANK_8 };
		for( Int row = 0; row < 3; row++ )
		{
			for( Int i = 0; i < counts[ row ]; i++ )
			{
				GameWindow *win = rows[ row ][ i ];
				// a level already bought, or one the points do not reach, is not enabled: the next
				// level of the same power carries the same letter and gets its turn
				if( win == NULL || win->winIsHidden() || !BitTest( win->winGetStatus(), WIN_STATUS_ENABLED ) )
					continue;
				const CommandButton *cmd = (const CommandButton *)GadgetButtonGetData( win );
				if( cmd == NULL || generalsPowerKeyName( cmd ) != key )
					continue;

				TheWindowManager->winSendSystemMsg( m_contextParent[ CP_PURCHASE_SCIENCE ], GBM_SELECTED,
																						(WindowMsgData)win, win->winGetWindowId() );
				if( TheAudio && !GlassSound_window( win, GLASS_SOUND_FOR_PRESS ) )
				{
					AudioEventRTS buttonClick( "GUIGenShortcutClick" );
					TheAudio->addAudioEvent( &buttonClick );
				}
				updatePurchaseScienceHotKeys();
				return TRUE;
			}
		}
		return FALSE;
	}

	// the tray of powers
	if( m_specialPowerShortcutParent == NULL )
		return FALSE;

	for( Int attempt = 0; attempt < 2; attempt++ )
	{
		for( Int slot = 0; !m_specialPowerShortcutParent->winIsHidden()
											 && slot < m_currentlyUsedSpecialPowersButtons && slot < MAX_SPECIAL_POWER_SHORTCUTS; slot++ )
		{
			GameWindow *win = m_specialPowerShortcutButtons[ slot ];
			if( win == NULL || win->winIsHidden() )
				continue;
			const CommandButton *cmd = (const CommandButton *)GadgetButtonGetData( win );
			if( cmd == NULL || generalsPowerKeyName( cmd ) != key )
				continue;

			if( !BitTest( win->winGetStatus(), WIN_STATUS_ENABLED ) )
			{
				// still charging: the letter is the power's all the same, and says so
				if( TheAudio )
				{
					AudioEventRTS disabledClick( "GUIClickDisabled" );
					TheAudio->addAudioEvent( &disabledClick );
				}
				return TRUE;
			}

			clearSpecialPowerShortcutRow();
			TheWindowManager->winSendSystemMsg( m_specialPowerShortcutParent, GBM_SELECTED,
																					(WindowMsgData)win, win->winGetWindowId() );
			if( TheAudio && !GlassSound_window( win, GLASS_SOUND_FOR_PRESS ) )
			{
				AudioEventRTS buttonClick( "GUIGenShortcutClick" );
				TheAudio->addAudioEvent( &buttonClick );
			}

			// the power is armed and waiting for a place: give it the mouse pointer's, as a click there would
			if( TheInGameUI != NULL && TheInGameUI->getGUICommand() == cmd && TheMouse != NULL && TheMessageStream != NULL )
			{
				const MouseIO *mouse = TheMouse->getMouseStatus();
				IRegion2D region;
				region.lo = mouse->pos;
				region.hi = mouse->pos;
				GameMessage *click = TheMessageStream->appendMessage( GameMessage::MSG_MOUSE_LEFT_CLICK );
				click->appendPixelRegionArgument( region );
				click->appendIntegerArgument( 0 );
			}
			return TRUE;
		}

		//
		// Not on the tray as it stands.  The tray can be behind the player: put away while the
		// promotion screen was up, or not yet refilled with the power he bought on it a moment ago.
		// If the letter is a power he does own, it stays the power's - the tray is refilled and
		// looked through once more, and if the power still cannot be pressed the key does nothing,
		// where falling through would hand it to whatever building on a stand-in builder's bar
		// carries the same letter.
		//
		Player *local = ThePlayerList ? ThePlayerList->getLocalPlayer() : NULL;
		const CommandSet *set = NULL;
		if( local && local->getPlayerTemplate() && !local->getPlayerTemplate()->getSpecialPowerShortcutCommandSet().isEmpty() )
			set = findCommandSet( local->getPlayerTemplate()->getSpecialPowerShortcutCommandSet() );

		Bool owned = FALSE;
		for( Int i = 0; set != NULL && i < MAX_COMMANDS_PER_SET && !owned; i++ )
		{
			const CommandButton *cmd = set->getCommandButton( i );
			if( cmd == NULL || cmd->getCommandType() != GUI_COMMAND_SPECIAL_POWER_FROM_SHORTCUT )
				continue;
			const SpecialPowerTemplate *power = cmd->getSpecialPowerTemplate();
			if( power == NULL || generalsPowerKeyName( cmd ) != key )
				continue;
			if( power->getRequiredScience() != SCIENCE_INVALID && !local->hasScience( power->getRequiredScience() ) )
				continue;
			if( BitTest( cmd->getOptions(), NEED_UPGRADE ) )
			{
				const UpgradeTemplate *upgrade = cmd->getUpgradeTemplate();
				if( upgrade && !local->hasUpgradeComplete( upgrade->getUpgradeMask() ) )
					continue;
			}
			owned = local->findMostReadyShortcutSpecialPowerOfType( power->getSpecialPowerType() ) != NULL;
		}
		if( !owned )
			return FALSE;
		if( attempt == 0 )
		{
			showSpecialPowerShortcutInstantly( local );
		}
	}

	return TRUE;
}

void ControlBar::togglePurchaseScience( void )
{
	if( isPurchaseScienceVisible() )
		hidePurchaseScience();
	else
		showPurchaseScience();
}

void ControlBar::toggleControlBarStage( void )
{
	if(m_currentControlBarStage == CONTROL_BAR_STAGE_DEFAULT )
		switchControlBarStage(CONTROL_BAR_STAGE_LOW);
	else
		switchControlBarStage(CONTROL_BAR_STAGE_DEFAULT);
}

// Functions for repositioning/resizing the control bar
void ControlBar::switchControlBarStage( ControlBarStages stage )
{
	if(stage < CONTROL_BAR_STAGE_DEFAULT || stage >= MAX_CONTROL_BAR_STAGES)
		return;
	// the big button takes the pieces down and up together: a piece down on its own button goes
	// with it.  HudDrop_toggle sets its flags again after this when it brings one piece up out of the drop.
	const Bool anyOwnDrop = theHudDropDown[ 0 ] || theHudDropDown[ 1 ] || theHudDropDown[ 2 ];
	hudDropClear();
	if( anyOwnDrop )
		relayoutForHud();
	// Retail returned here during playback, so a replay never laid its observer bar out: the command
	// grid and the portrait plate stayed up, empty, over the battlefield.  A replay is watched like
	// any observer seat, and the spectator page's replay strip stands where the grid was.
	switch (stage) {
	case CONTROL_BAR_STAGE_DEFAULT:
		setDefaultControlBarConfig();
		break;
//	case CONTROL_BAR_STAGE_SQUISHED:
//		setSquishedControlBarConfig();
//		break;
	case CONTROL_BAR_STAGE_LOW:
		setLowControlBarConfig();
		break;
	case CONTROL_BAR_STAGE_HIDDEN:
		setHiddenControlBar();
		break;
	default:
		DEBUG_ASSERTCRASH(FALSE,("ControlBar::switchControlBarStage we were passed in a stage that's not supported %d", stage));
	}
	// (hud3) where the big button takes each piece to its own line, the pieces are carried there (or back)
	if( HudDrop_bigButtonPerPiece() )
		relayoutForHud();
	
}
void ControlBar::setDefaultControlBarConfig( void )
{
	m_currentControlBarStage = CONTROL_BAR_STAGE_DEFAULT;
	//
	// Full height, like the low stage and like ShowControlBar: the bar is drawn over the world and
	// does not crop it.  Retail cropped the view to 80% here, and since the stage is reset every
	// time the HUD scheme is rebuilt - taking over another player, a player dying into the observer
	// bar - that shrank the viewport in the middle of a match and slid the picture, for good:
	// nothing put the height back once ShowControlBar had run at the start of the game.
	//
	TheTacticalView->setHeight((Int)(TheDisplay->getHeight()));
	m_contextParent[ CP_MASTER ]->winSetPosition(m_defaultControlBarPosition.x, m_defaultControlBarPosition.y);
	m_contextParent[ CP_MASTER ]->winHide(FALSE);

	repopulateBuildTooltipLayout();
	setUpDownImages();

}

void ControlBar::setSquishedControlBarConfig( void )
{
	if(m_currentControlBarStage == CONTROL_BAR_STAGE_SQUISHED)
		return;
	m_currentControlBarStage = CONTROL_BAR_STAGE_SQUISHED;
	m_contextParent[ CP_MASTER ]->winSetPosition(m_defaultControlBarPosition.x, m_defaultControlBarPosition.y);
	
	repopulateBuildTooltipLayout();	
	TheTacticalView->setHeight((Int)(TheDisplay->getHeight())); 
	m_controlBarSchemeManager->setControlBarSchemeByPlayerTemplate(ThePlayerList->getLocalPlayer()->getPlayerTemplate(), TRUE);
}

void ControlBar::setLowControlBarConfig( void )
{

	m_currentControlBarStage = CONTROL_BAR_STAGE_LOW;

	TheTacticalView->setHeight((Int)(TheDisplay->getHeight()));

	// EA's: the whole bar drops to a tenth of the screen from the bottom, its top edge still showing.
	// HUD Edit Mode: by as far as it drops from its own place, wherever the panels have been
	// moved, and only as far as Edit Mode's slide for the big button says, 100% being EA's
	const Int fullDrop = REAL_TO_INT( TheDisplay->getHeight() - 0.1f * TheDisplay->getHeight() ) - controlBarDefaultTop();
	Int drop = REAL_TO_INT_FLOOR( (Real)fullDrop * (Real)HudDrop_percent( HUD_DROP_ALL ) / 100.0f + 0.5f );
	// (hud3, 2026-12-03) ControlBar Pro and the Competitive Edition: 100% is all the way down, each piece to its own
	// line (HudDrop_pixels) - the whole bar no longer drops as one
	if( HudDrop_bigButtonPerPiece() )
		drop = 0;
	m_contextParent[ CP_MASTER ]->winSetPosition( m_defaultControlBarPosition.x, m_defaultControlBarPosition.y + drop );
	m_contextParent[ CP_MASTER ]->winHide(FALSE);
	setUpDownImages();

}

void ControlBar::setHiddenControlBar( void )
{
	m_currentControlBarStage = CONTROL_BAR_STAGE_HIDDEN;
	m_contextParent[ CP_MASTER ]->winHide(TRUE);
}
// removed from multiplayer test
//void ControlBar::showCommandMarkers( void )
//{
//	for(Int i =0; i < MAX_COMMANDS_PER_SET; ++i)
//	{
//		if(m_commandWindows[i]->winIsHidden())
//			m_commandMarkers[i]->winHide(FALSE);
//		else
//			m_commandMarkers[i]->winHide(TRUE);
//	}
//}
//
void ControlBar::updateCommandMarkerImage( const Image *image )
{
	// removed from multiplayer branch

//	// we don't mind if the image is null, that way we can not draw anything
	//	for(Int i =0; i < MAX_COMMANDS_PER_SET; ++i)
	//	{
	//		m_commandMarkers[i]->winSetEnabledImage(0, image);
	//	}
	
}
void ControlBar::updateSlotExitImage( const Image *image )
{
	//Hardcoding values here Not a good thing but there's no other way right now.
	if(!image)
		return;

	//Kris:
	//Other than this being a completely ridiculously retarded idea, I'm not inclined
	//to recode this in a better way, yikes! Btw, I DID NOT CODE THIS! But this is
	//what this does: The button images are overridden by a faction specific icon.
	//The proper way to fix this would be to make a commandbutton option and loop
	//through all buttons on init to replace the icon. We need a system like this
	//for neutral buildings which can have a different empty inventory icon based
	//on the faction player.

	// the button image is the client's field on a logic-owned button
	CommandButton *cmdButton = TheCommandStore->findNonConstCommandButton( "Command_StructureExit" );
	if(cmdButton)
		cmdButton->setButtonImage(image);

	cmdButton = TheCommandStore->findNonConstCommandButton( "Command_TransportExit" );
	if(cmdButton)
		cmdButton->setButtonImage(image);

	cmdButton = TheCommandStore->findNonConstCommandButton( "Command_BunkerExit" );
	if(cmdButton)
		cmdButton->setButtonImage(image);

	cmdButton = TheCommandStore->findNonConstCommandButton( "Command_FireBaseExit" );
	if(cmdButton)
		cmdButton->setButtonImage(image);

}

void ControlBar::updateUpDownImages( const Image *toggleButtonUpIn, const Image *toggleButtonUpOn, const Image *toggleButtonUpPushed,
																		 const Image *toggleButtonDownIn, const Image *toggleButtonDownOn, const Image *toggleButtonDownPushed,
																		 const Image *generalButtonEnable, const Image *generalButtonHighlight  )
{
	m_toggleButtonUpIn = toggleButtonUpIn;
	m_toggleButtonUpOn = toggleButtonUpOn;
	m_toggleButtonUpPushed = toggleButtonUpPushed;
	m_toggleButtonDownIn = toggleButtonDownIn;
	m_toggleButtonDownOn = toggleButtonDownOn;
	m_toggleButtonDownPushed = toggleButtonDownPushed;


	m_generalButtonEnable = generalButtonEnable;
	m_generalButtonHighlight = generalButtonHighlight;

	setUpDownImages();
}

void ControlBar::setUpDownImages( void )
{
	GameWindow *win= TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( "ControlBar.wnd:ButtonLarge" ) );
	if(!win)
		return;

	// we only care if it's in it's low state, else we put the default images up
	if(m_currentControlBarStage == CONTROL_BAR_STAGE_LOW)
	{
		GadgetButtonSetEnabledImage(win, m_toggleButtonUpOn);
		GadgetButtonSetHiliteImage(win, m_toggleButtonUpIn);
		GadgetButtonSetHiliteSelectedImage(win, m_toggleButtonUpPushed);
		return;
	}

	GadgetButtonSetEnabledImage(win, m_toggleButtonDownOn);
	GadgetButtonSetHiliteImage(win, m_toggleButtonDownIn);
	GadgetButtonSetHiliteSelectedImage(win, m_toggleButtonDownPushed);

}

void ControlBar::getForegroundMarkerPos(Int *x, Int *y)
{
	*x = m_controlBarForegroundMarkerPos.x;
	*y = m_controlBarForegroundMarkerPos.y;
}
void ControlBar::getBackgroundMarkerPos(Int *x, Int *y)
{
	*x = m_controlBarBackgroundMarkerPos.x;
	*y = m_controlBarBackgroundMarkerPos.y;
}

void ControlBar::drawTransitionHandler( void )
{
//	if(m_transitionHandler)
//		m_transitionHandler->draw();
}
/// the powers' buttons and their key letters at 100%, for HUD Edit Mode's size
static ICoord2D thePowerButtonBase[ MAX_SPECIAL_POWER_SHORTCUTS ];
static GameFont *thePowerLabelFont = NULL;

void ControlBar::initSpecialPowershortcutBar( Player *player)
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );

	// Second loop further down reuses this i under VC6 for-scope.
	Int i;
	for( i = 0; i < MAX_SPECIAL_POWER_SHORTCUTS; ++i )
	{
		m_specialPowerShortcutButtonParents[i] = NULL;
		m_specialPowerShortcutButtons[i] = NULL;
	}

	if(m_specialPowerLayout)
	{
		m_specialPowerLayout->destroyWindows();
		m_specialPowerLayout->deleteInstance();
		m_specialPowerLayout = NULL;
	}
	m_specialPowerShortcutParent = NULL;
	m_currentlyUsedSpecialPowersButtons = 0;
	const PlayerTemplate *pt = player->getPlayerTemplate();

	if(!player || !pt|| !player->isLocalPlayer()
			|| pt->getSpecialPowerShortcutButtonCount() == 0  
			|| pt->getSpecialPowerShortcutWinName().isEmpty()
			|| !player->isPlayerActive())
		return;
	m_currentlyUsedSpecialPowersButtons = pt->getSpecialPowerShortcutButtonCount();
	AsciiString layoutName, tempName, windowName, parentName;
	layoutName = pt->getSpecialPowerShortcutWinName();
	m_specialPowerLayout = TheWindowManager->winCreateLayout(layoutName);
	m_specialPowerLayout->hide(TRUE);

	tempName = layoutName;
	tempName.concat(":GenPowersShortcutBarParent");
	NameKeyType id = TheNameKeyGenerator->nameToKey( tempName );
	m_specialPowerShortcutParent = TheWindowManager->winGetWindowFromId( NULL, id );//m_scienceLayout->getFirstWindow();

	//
	// The bar is authored at 752..800 x 3..429 and the loader stretches x and y by different
	// amounts, so on a 16:9 screen every slot came out a third wider than it is tall - and both
	// strips measure their cameos off these slots, so the whole HUD inherited the smear.  Put it
	// back at the command bar's own uniform scale, pinned to the bottom right corner, which is
	// where it was authored and where the bar's right hand panel now sits.
	//
	ControlBarLayoutUniform( m_specialPowerShortcutParent, 1.0f, 1.0f );

	// a new layout: the stepped tray's frame is placed by the first arrangement under a scheme with a tray
	m_trayLaidOutMask = TRAY_NOT_LAID_OUT;
	thePowerLabelFont = NULL;
	m_trayFramePlaced = FALSE;

	tempName = layoutName;
	tempName.concat(":ButtonCommand%d");
	parentName = layoutName;
	parentName.concat(":ButtonParent%d");
	m_currentlyUsedSpecialPowersButtons = MIN(pt->getSpecialPowerShortcutButtonCount(), MAX_SPECIAL_POWER_SHORTCUTS);
	for( i = 0; i < MAX_SPECIAL_POWER_SHORTCUTS; i++ )
	{
		windowName.format( tempName, i+1 );
		id = TheNameKeyGenerator->nameToKey( windowName.str() );
		m_specialPowerShortcutButtons[ i ] = 
			TheWindowManager->winGetWindowFromId( m_specialPowerShortcutParent, id );
		m_specialPowerShortcutButtons[ i ]->winSetStatus( WIN_STATUS_USE_OVERLAY_STATES );
		// its size at 100%, which HUD Edit Mode's size goes from (arrangeSpecialPowerShortcutGrid)
		m_specialPowerShortcutButtons[ i ]->winGetSize( &thePowerButtonBase[ i ].x, &thePowerButtonBase[ i ].y );
		// Oh god... this is a total hack for shortcut buttons to handle rendering text top left corner...
		m_specialPowerShortcutButtons[ i ]->winSetStatus( WIN_STATUS_SHORTCUT_BUTTON );

		// the F-key label should read like the command bar's grid letters, not the big yellow
		// font the shortcut layout ships with: borrow a command button's font and text colors
		GameWindow *model = m_commandWindows[ 0 ];
		if( model )
		{
			GameWindow *b = m_specialPowerShortcutButtons[ i ];
			// the command button's lettering at 100%: the command bar may be sized by HUD Edit Mode
			thePowerLabelFont = ControlBar_unscaledFont( model );
			b->winSetFont( thePowerLabelFont );
			b->winSetEnabledTextColors( model->winGetEnabledTextColor(), model->winGetEnabledTextBorderColor() );
			b->winSetDisabledTextColors( model->winGetDisabledTextColor(), model->winGetDisabledTextBorderColor() );
			b->winSetHiliteTextColors( model->winGetHiliteTextColor(), model->winGetHiliteTextBorderColor() );
		}

		windowName.format( parentName, i+1 );
		id = TheNameKeyGenerator->nameToKey( windowName.str() );
		m_specialPowerShortcutButtonParents[ i ] =
			TheWindowManager->winGetWindowFromId( m_specialPowerShortcutParent, id );
	}  // end for i

	arrangeSpecialPowerShortcutGrid();

}

//-------------------------------------------------------------------------------------------------
/** One slot's plate, from the scheme's PowerTrayImage pieces: the cell under the power and the
	* edges, corners and step on whichever of its sides the tray's outline runs (TraySlot).  A slot
	* draws only inside its own window, so the slots together are the outline and nothing overlaps. */
//-------------------------------------------------------------------------------------------------
static void drawPowerTraySlot( GameWindow *window, WinInstanceData *instData )
{
	const ControlBar::TraySlot *slot = (const ControlBar::TraySlot *)window->winGetUserData();
	const Image *const *tray = TheControlBar->getControlBarSchemeManager()->getPowerTray();
	if( slot == NULL || tray == NULL )
		return;

	Int x, y;
	window->winGetScreenPosition( &x, &y );
	const Int x0 = x + slot->cell.lo.x, y0 = y + slot->cell.lo.y;
	const Int x1 = x + slot->cell.hi.x, y1 = y + slot->cell.hi.y;
	// (2026-12-04) Frosted Glass: each power on a small slab of glass, (G4) its picture sunk into a well in it as a
	// command bar's cameo is, framed round with its key letter on the glass plate (W3DPushButton)
	if( HudGlass_look( HUD_ELEMENT_GENERAL_POWERS ) >= 0 )
	{
		HudGlass_drawPowerCell( x0, y0, x1, y1 );
		for( GameWindow *child = window->winGetChild(); child != NULL; child = child->winGetNext() )
			if( TheControlBar->isSpecialPowerShortcutButton( child ) )
				glassPowerWell( child );
		return;
	}
	// HUD Edit Mode's Hide Bar Art: the cell's faint backing instead of the tray, so the powers still
	// stand together and nothing reaches past their cells
	if( HudLayout_hidesArt( HUD_ELEMENT_GENERAL_POWERS ) )
	{
		TheDisplay->drawFillRect( x0, y0, x1 - x0, y1 - y0, GameMakeColor( 14, 26, 40, 165 ) );
		return;
	}
	const Int l = slot->edgeLeft, t = slot->edgeTop, b = slot->edgeBottom;
	struct Piece { Int image, lx, ly, hx, hy; Bool wanted; };
	const Piece pieces[] =
	{
		{ ControlBarScheme::TRAY_CELL, x0, y0, x1, y1, TRUE },
		{ ControlBarScheme::TRAY_EDGE_TOP, x0, y0 - t, x1 - slot->stepRight, y0, t > 0 },
		{ ControlBarScheme::TRAY_EDGE_LEFT, x0 - l, y0, x0, y1 - slot->stepBelow, l > 0 },
		{ ControlBarScheme::TRAY_STEP, x0 - l, y1 - slot->stepBelow, x0, y1, slot->stepBelow > 0 },
		{ ControlBarScheme::TRAY_CORNER_TL, x0 - l, y0 - t, x0, y0, l > 0 && t > 0 },
		{ ControlBarScheme::TRAY_EDGE_BOTTOM, x0, y1, x1, y1 + b, b > 0 },
		{ ControlBarScheme::TRAY_CORNER_BL, x0 - l, y1, x0, y1 + b, l > 0 && b > 0 },
	};
	for( Int i = 0; i < (Int)( sizeof( pieces ) / sizeof( pieces[ 0 ] ) ); i++ )
	{
		// a piece the art leaves out leaves the battlefield showing there
		const Piece &p = pieces[ i ];
		if( p.wanted && tray[ p.image ] )
			TheDisplay->drawImage( tray[ p.image ], p.lx, p.ly, p.hx, p.hy );
	}
}

//-------------------------------------------------------------------------------------------------
/** With a scheme that names PowerTrayImage, the powers stand SPECIAL_POWER_SHORTCUT_COLS to a row
	* in the scheme's cells, hard against the right edge of the screen, the first row on the general's
	* tab and the rest climbing from it.  Slot i is row i / COLS and place i % COLS counted in from the
	* edge, the order the two-key chords already read, so a row that is not full is short on the
	* inside and the tray steps there.  Each slot window is its cell plus the edges the outline runs
	* along it, which is what keeps a click on the plate off the world and lets one through beside it.
	* A slot hidden mid-row (COMMAND_HIDDEN) gives its place to the next one shown.  The first
	* arrangement under a scheme with a tray stands the frame at the tallest tray's size, before
	* anything slides it in, and it stays there, so the slide carries the slots and a new layout never
	* fights it.
	*
	* A scheme without the pieces keeps the shipped column, stretched with the bar on the
	* right edge and climbing from the top of the bar as 1.04's did.  Either way the frame takes no
	* click: it runs well past the powers, and once took every click over the battlefield and the
	* promotion screen beside them. */
//-------------------------------------------------------------------------------------------------
void ControlBar::arrangeSpecialPowerShortcutGrid( void )
{
	if( m_specialPowerShortcutParent == NULL )
		return;
	m_specialPowerShortcutParent->winSetStatus( WIN_STATUS_NO_INPUT );

	const Image *const *tray = m_controlBarSchemeManager->getPowerTray();
	m_trayLaidOutMask = visibleSpecialPowerShortcutMask();
	m_trayLaidOutFor = tray;
	if( tray == NULL )
		return;

	ICoord2D origin, cell;
	Int left, top, foot, bottom;
	powerTrayMetrics( tray, &origin, &cell, &left, &top, &foot, &bottom );

	//
	// HUD Edit Mode: the tray where the player has put it and at his size, its bottom right corner
	// (the screen's edge, on the general's tab) holding still.  The pieces' thicknesses and the cells
	// are sized, and the tray is laid from the moved corner exactly as from the screen's.
	//
	const HudCarry carry = HudLayout_carry( HUD_ELEMENT_GENERAL_POWERS, (Real)TheDisplay->getWidth(), (Real)bottom );
	const Int right = carry.toX( (Real)TheDisplay->getWidth() );
	if( !carry.isIdentity() )
	{
		cell.x = MAX( 1, REAL_TO_INT_CEIL( cell.x * carry.k ) );
		cell.y = MAX( 1, REAL_TO_INT_CEIL( cell.y * carry.k ) );
		left = REAL_TO_INT_CEIL( left * carry.k );
		top = REAL_TO_INT_CEIL( top * carry.k );
		foot = REAL_TO_INT_CEIL( foot * carry.k );
		const Int trayCols = SPECIAL_POWER_SHORTCUT_COLS;
		const Int trayRows = ( MAX_SPECIAL_POWER_SHORTCUTS + trayCols - 1 ) / trayCols;
		bottom = carry.toY( (Real)bottom );
		origin.x = right - trayCols * cell.x - left;
		origin.y = bottom - foot - trayRows * cell.y - top;
	}
	if( !m_trayFramePlaced )
	{
		m_specialPowerShortcutParent->winSetPosition( origin.x, origin.y );
		m_specialPowerShortcutParent->winSetSize( right - origin.x, bottom - origin.y );
		m_trayFramePlaced = TRUE;
	}

	Int shown[ MAX_SPECIAL_POWER_SHORTCUTS ];
	Int count = 0;
	for( Int slotIndex = 0; slotIndex < MAX_SPECIAL_POWER_SHORTCUTS; slotIndex++ )
	{
		if( m_trayLaidOutMask & ( 1u << slotIndex ) )
			shown[ count++ ] = slotIndex;
	}

	const Int cols = SPECIAL_POWER_SHORTCUT_COLS;
	const Int rows = ( count + cols - 1 ) / cols;
	Int rowLength[ MAX_SPECIAL_POWER_SHORTCUTS / SPECIAL_POWER_SHORTCUT_COLS + 2 ];
	for( Int r = 0; r <= rows; r++ )
		rowLength[ r ] = r < rows ? MIN( cols, count - r * cols ) : 0;

	for( Int i = 0; i < count; i++ )
	{
		GameWindow *slotWin = m_specialPowerShortcutButtonParents[ shown[ i ] ];
		GameWindow *button = m_specialPowerShortcutButtons[ shown[ i ] ];
		const Int row = i / cols, place = i % cols;
		const Bool covered = place < rowLength[ row + 1 ];
		const Bool innermost = place == rowLength[ row ] - 1;

		TraySlot &slot = m_traySlot[ i ];
		slot.edgeLeft = innermost ? left : 0;
		slot.edgeTop = covered ? 0 : top;
		slot.edgeBottom = row == 0 ? foot : 0;
		// the short row above ends over this cell's outer neighbour: the step closes the corner there
		slot.stepRight = !covered && place > 0 && place - 1 < rowLength[ row + 1 ] ? left : 0;
		// and this, the short row's innermost cell, stands on a longer row
		slot.stepBelow = innermost && row > 0 && place + 1 < rowLength[ row - 1 ] ? top : 0;

		IRegion2D screen;
		screen.hi.x = right - place * cell.x;
		screen.lo.x = screen.hi.x - cell.x - slot.edgeLeft;
		screen.hi.y = bottom - foot - row * cell.y + slot.edgeBottom;
		screen.lo.y = screen.hi.y - slot.edgeBottom - cell.y - slot.edgeTop;
		slot.cell.lo.x = slot.edgeLeft;
		slot.cell.lo.y = slot.edgeTop;
		slot.cell.hi.x = slot.edgeLeft + cell.x;
		slot.cell.hi.y = slot.edgeTop + cell.y;

		slotWin->winSetPosition( screen.lo.x - origin.x, screen.lo.y - origin.y );
		slotWin->winSetSize( screen.hi.x - screen.lo.x, screen.hi.y - screen.lo.y );
		slotWin->winSetUserData( &slot );
		slotWin->winSetDrawFunc( drawPowerTraySlot );

		Int bw, bh;
		button->winGetSize( &bw, &bh );
		// HUD Edit Mode's size, from the button's own at 100%, its key letter with it
		const ICoord2D &base = thePowerButtonBase[ shown[ i ] ];
		if( base.x > 0 && base.y > 0 )
		{
			bw = REAL_TO_INT_FLOOR( base.x * carry.k + 0.5f );
			bh = REAL_TO_INT_FLOOR( base.y * carry.k + 0.5f );
			button->winSetSize( bw, bh );
		}
		if( thePowerLabelFont != NULL )
		{
			GameFont *label = HudLayout_font( thePowerLabelFont, carry.k );
			if( label != button->winGetFont() )
				button->winSetFont( label );
		}
		button->winSetPosition( slot.edgeLeft + ( cell.x - bw ) / 2, slot.edgeTop + ( cell.y - bh ) / 2 );
	}
}

//-------------------------------------------------------------------------------------------------
/** The slots showing a power, one bit a slot. */
//-------------------------------------------------------------------------------------------------
UnsignedInt ControlBar::visibleSpecialPowerShortcutMask( void )
{
	UnsignedInt mask = 0;
	for( Int i = 0; i < m_currentlyUsedSpecialPowersButtons && i < MAX_SPECIAL_POWER_SHORTCUTS; i++ )
	{
		if( !m_specialPowerShortcutButtons[ i ]->winIsHidden() )
			mask |= 1u << i;
	}
	return mask;
}

//-------------------------------------------------------------------------------------------------
/** Lay the tray out again when a power was bought, spent or hidden, or the scheme changed its
	* pieces; populateSpecialPowerShortcut and updateSpecialPowerShortcut are what change those. */
//-------------------------------------------------------------------------------------------------
void ControlBar::rearrangeSpecialPowerShortcutGrid( void )
{
	if( m_specialPowerShortcutParent == NULL )
		return;
	if( visibleSpecialPowerShortcutMask() != m_trayLaidOutMask
			|| m_controlBarSchemeManager->getPowerTray() != m_trayLaidOutFor )
		arrangeSpecialPowerShortcutGrid();
}

//-------------------------------------------------------------------------------------------------
/** The tray's numbers on this screen: the pieces at the screen's height over 1080, and the
	* frame's top left at rest, the tallest tray's box standing on the general's tab against the
	* right edge. */
//-------------------------------------------------------------------------------------------------
void ControlBar::powerTrayMetrics( const Image *const *tray, ICoord2D *origin, ICoord2D *cell,
																	 Int *left, Int *top, Int *foot, Int *bottom )
{
	const Real k = TheDisplay->getHeight() / 1080.0f;
	cell->x = REAL_TO_INT_CEIL( tray[ ControlBarScheme::TRAY_CELL ]->getImageWidth() * k );
	cell->y = REAL_TO_INT_CEIL( tray[ ControlBarScheme::TRAY_CELL ]->getImageHeight() * k );
	const Image *edgeLeft = tray[ ControlBarScheme::TRAY_EDGE_LEFT ];
	const Image *edgeTop = tray[ ControlBarScheme::TRAY_EDGE_TOP ];
	const Image *edgeFoot = tray[ ControlBarScheme::TRAY_EDGE_BOTTOM ];
	*left = edgeLeft ? REAL_TO_INT_CEIL( edgeLeft->getImageWidth() * k ) : 0;
	*top = edgeTop ? REAL_TO_INT_CEIL( edgeTop->getImageHeight() * k ) : 0;
	*foot = edgeFoot ? REAL_TO_INT_CEIL( edgeFoot->getImageHeight() * k ) : 0;

	const Int cols = SPECIAL_POWER_SHORTCUT_COLS;
	const Int rows = ( MAX_SPECIAL_POWER_SHORTCUTS + cols - 1 ) / cols;
	*bottom = TheDisplay->getHeight() - REAL_TO_INT( ( 1080 - POWER_TRAY_FOOT_Y ) * k );
	origin->x = TheDisplay->getWidth() - cols * cell->x - *left;
	origin->y = *bottom - *foot - rows * cell->y - *top;
}

//-------------------------------------------------------------------------------------------------
/** Control of a player changed mid-game, so the general's powers bar has to be there this frame.
  * populateSpecialPowerShortcut() slides it in over half a second whenever it finds it hidden -
  * unhiding it first means it simply appears, already filled in. */
//-------------------------------------------------------------------------------------------------
void ControlBar::showSpecialPowerShortcutInstantly( Player *player )
{
	if( m_specialPowerShortcutParent && player
			&& (player->hasAnyShortcutSpecialPower() || hasAnyShortcutSelection())
			&& m_contextParent[ CP_MASTER ] && !m_contextParent[ CP_MASTER ]->winIsHidden() )
	{
		m_specialPowerShortcutParent->winHide( FALSE );
	}
	populateSpecialPowerShortcut( player );
}

void ControlBar::populateSpecialPowerShortcut( Player *player)
{
	const CommandSet *commandSet;
	Int i;

	//
	// An armed row survives this. markUIDirty() runs the bar through here again for anything that
	// touches the interface at all - a promotion, a unit finishing, a structure captured, a stealth
	// unit blinking - and dozens of those happen a minute, so clearing the row here meant the second
	// key of the chord almost never found one. What actually invalidates a row is the bar going away
	// or coming back with fewer powers than the row names, and update() drops it for both.
	//
	if(!player || !player->getPlayerTemplate()
			|| !player->isLocalPlayer() || m_currentlyUsedSpecialPowersButtons == 0
			|| m_specialPowerShortcutButtons == NULL || m_specialPowerShortcutButtonParents == NULL)
		return;
	for( i = 0; i < MAX_SPECIAL_POWER_SHORTCUTS; ++i )
	{
		if (m_specialPowerShortcutButtons[i])
			m_specialPowerShortcutButtons[i]->winHide(TRUE);
		if (m_specialPowerShortcutButtonParents[i])
			m_specialPowerShortcutButtonParents[i]->winHide(TRUE);
		
	}
	
	// get command set
	if(player->getPlayerTemplate()->getSpecialPowerShortcutCommandSet().isEmpty() )
		return;
	commandSet = TheControlBar->findCommandSet(player->getPlayerTemplate()->getSpecialPowerShortcutCommandSet()); // TEMP WILL CHANGE TO PROPER WAY ONCE WORKING
	if(!commandSet)
		return;
	// populate the button with commands defined
	Int currentButton = 0;
	std::vector<SpecialPowerType> shownPowerTypes;
	const CommandButton *commandButton;
	for( i = 0; i < m_currentlyUsedSpecialPowersButtons; i++ )
	{

		// get command button
		commandButton = commandSet->getCommandButton(i);

		// if button is not present, just hide the window
		if( commandButton == NULL )
		{
			continue;
			// hide window on interface
			//m_specialPowerShortcutButtons[ i ]->winHide( TRUE );

		}  // end if
		else
		{

			if( BitTest( commandButton->getOptions(), NEED_UPGRADE ) )
			{
				const UpgradeTemplate *upgrade = commandButton->getUpgradeTemplate();
				if( upgrade && !ThePlayerList->getLocalPlayer()->hasUpgradeComplete( upgrade->getUpgradeMask() ) )
				{
					//Kris: 8/13/03 - Don't show shortcut buttons that require upgrades we don't have. As far as 
					//I know, only the radar van scan has this. The MOAB is handled differently (sciences).
					continue;
				}
			}

			//
			// commands that require sciences we don't have are hidden so they never show up
			// cause we can never pick "another" general technology throughout the game
			//
			if( BitTest( commandButton->getOptions(), NEED_SPECIAL_POWER_SCIENCE ) )
			{
				const SpecialPowerTemplate *power = commandButton->getSpecialPowerTemplate();

				if( !power )
				{
					//Should have the power.. button is probably missing the SpecialPower = xxx entry.
					DEBUG_CRASH( ("CommandButton %s needs a SpecialPower entry, but it's either incorrect or missing.", commandButton->getName().str()) );
					continue;
				}

				//We just need to find something that has the power.
				Object *obj = ThePlayerList->getLocalPlayer()->findMostReadyShortcutSpecialPowerOfType( commandButton->getSpecialPowerTemplate()->getSpecialPowerType() );
				if( !obj )
				{
					continue;
				}

				if( power->getRequiredScience() != SCIENCE_INVALID )
				{
					if( player->hasScience( power->getRequiredScience() ) == FALSE )
					{
						//Hide the power
						//m_specialPowerShortcutButtons[ i ]->winHide( TRUE );
						continue;
					}
					else
					{
						//The player does have the special power! Now determine if the images require
						//enhancement based on upgraded versions. This is determined by the command
						//button specifying a vector of sciences in the command button.
						Int bestIndex = -1;
						ScienceType science;
						for( Int scienceIndex = 0; scienceIndex < commandButton->getScienceVec().size(); ++scienceIndex )
						{
							science = commandButton->getScienceVec()[ scienceIndex ];
							
							//Keep going until we reach the end or don't have the required science!
							if( player->hasScience( science ) )
							{
								bestIndex = scienceIndex;
							}
							else
							{
								break;
							}
						}

						if( bestIndex != -1 )
						{
							//Now get the best sciencetype.
							science = commandButton->getScienceVec()[ bestIndex ];

							const CommandSet *commandSet1;
							const CommandSet *commandSet3;
							const CommandSet *commandSet8;
							Int i;

							// get command set
							if( !player || !player->getPlayerTemplate() 
									|| player->getPlayerTemplate()->getPurchaseScienceCommandSetRank1().isEmpty()
									|| player->getPlayerTemplate()->getPurchaseScienceCommandSetRank3().isEmpty()
									|| player->getPlayerTemplate()->getPurchaseScienceCommandSetRank8().isEmpty() )
							{
								continue;
							}
							commandSet1 = TheControlBar->findCommandSet( player->getPlayerTemplate()->getPurchaseScienceCommandSetRank1() ); 
							commandSet3 = TheControlBar->findCommandSet( player->getPlayerTemplate()->getPurchaseScienceCommandSetRank3() ); 
							commandSet8 = TheControlBar->findCommandSet( player->getPlayerTemplate()->getPurchaseScienceCommandSetRank8() ); 

							if( !commandSet1 || !commandSet3 || !commandSet8 )
							{
								continue;
							}

							Bool found = FALSE;
							for( i = 0; !found && i < MAX_COMMANDS_PER_SET; i++ )
							{
								const CommandButton *command = commandSet1->getCommandButton( i );
								if( command && command->getCommandType() == GUI_COMMAND_PURCHASE_SCIENCE )
								{
									//All purchase sciences specify a single science.
									if( command->getScienceVec().empty() )
									{
										DEBUG_CRASH( ("Commandbutton %s is a purchase science button without any science! Please add it.", command->getName().str() ) );
									}
									else if( command->getScienceVec()[0] == science )
									{
										commandButton->copyImagesFrom( command, TRUE );
										commandButton->copyButtonTextFrom( command, TRUE, TRUE );
										found = TRUE;
										break;
									}
								}
							}
							for( i = 0; !found && i < MAX_COMMANDS_PER_SET; i++ )
							{
								const CommandButton *command = commandSet3->getCommandButton( i );
								if( command && command->getCommandType() == GUI_COMMAND_PURCHASE_SCIENCE )
								{
									//All purchase sciences specify a single science.
									if( command->getScienceVec().empty() )
									{
										DEBUG_CRASH( ("Commandbutton %s is a purchase science button without any science! Please add it.", command->getName().str() ) );
									}
									else if( command->getScienceVec()[0] == science )
									{
										commandButton->copyImagesFrom( command, TRUE );
										commandButton->copyButtonTextFrom( command, TRUE, TRUE );
										found = TRUE;
										break;
									}
								}
							}
							for( i = 0; !found && i < MAX_COMMANDS_PER_SET; i++ )
							{
								const CommandButton *command = commandSet8->getCommandButton( i );
								if( command && command->getCommandType() == GUI_COMMAND_PURCHASE_SCIENCE )
								{
									//All purchase sciences specify a single science.
									if( command->getScienceVec().empty() )
									{
										DEBUG_CRASH( ("Commandbutton %s is a purchase science button without any science! Please add it.", command->getName().str() ) );
									}
									else if( command->getScienceVec()[0] == science )
									{
										commandButton->copyImagesFrom( command, TRUE );
										commandButton->copyButtonTextFrom( command, TRUE, TRUE );
										found = TRUE;
										break;
									}
								}
							}
						}
					}
				}
			}  // end if			
			else if( commandButton->getCommandType() == GUI_COMMAND_SELECT_ALL_UNITS_OF_TYPE )
			{
				//Make sure we actually have an object of type that we want to be able to select.
				Object *obj = ThePlayerList->getLocalPlayer()->findAnyExistingObjectWithThingTemplate( commandButton->getThingTemplate() );
				if( !obj )
				{
					continue;
				}
			}

			if( commandButton->getSpecialPowerTemplate() )
				shownPowerTypes.push_back( commandButton->getSpecialPowerTemplate()->getSpecialPowerType() );

			// make sure the window is not hidden
			m_specialPowerShortcutButtons[ currentButton ]->winHide( FALSE );
			m_specialPowerShortcutButtonParents[ currentButton ]->winHide( FALSE );
			// enable by default
			m_specialPowerShortcutButtons[ currentButton ]->winEnable( TRUE );
			m_specialPowerShortcutButtonParents[ currentButton ]->winEnable( TRUE );

			// populate the visible button with data from the command button
			setControlCommand( m_specialPowerShortcutButtons[ currentButton ], commandButton );
			GadgetButtonSetAltSound(m_specialPowerShortcutButtons[ currentButton ], "GUIGenShortcutClick");
			currentButton++;

		}  // end else

	}  // end for i

	//
	// A superweapon the player took rather than built: a GLA player who captures a nuclear silo
	// owns a power his own faction's shortcut set has no button for, so the silo could be fired
	// only by finding it on the map and selecting it.  Every other faction's shortcut set is asked
	// for a button that fires a power this player now holds and nothing above has shown.  Powers
	// behind a science are left out: a general's power is bought, never captured.  "Holds" means
	// the very power the button names, not one of its kind: the few power types are shared by
	// unrelated powers, and a type match put another faction's button in the tray that update then
	// hid, an empty slot left behind.
	//
	for( Int t = 0; t < ThePlayerTemplateStore->getPlayerTemplateCount(); ++t )
	{
		const PlayerTemplate *otherFaction = ThePlayerTemplateStore->getNthPlayerTemplate( t );
		if( otherFaction == player->getPlayerTemplate() || otherFaction->getSpecialPowerShortcutCommandSet().isEmpty() )
			continue;
		const CommandSet *otherSet = findCommandSet( otherFaction->getSpecialPowerShortcutCommandSet() );
		if( otherSet == NULL )
			continue;

		for( Int b = 0; b < MAX_COMMANDS_PER_SET && currentButton < m_currentlyUsedSpecialPowersButtons; ++b )
		{
			const CommandButton *captured = otherSet->getCommandButton( b );
			if( captured == NULL || !BitTest( captured->getOptions(), NEED_SPECIAL_POWER_SCIENCE ) )
				continue;
			const SpecialPowerTemplate *power = captured->getSpecialPowerTemplate();
			if( power == NULL || power->getRequiredScience() != SCIENCE_INVALID )
				continue;
			const SpecialPowerType type = power->getSpecialPowerType();
			if( std::find( shownPowerTypes.begin(), shownPowerTypes.end(), type ) != shownPowerTypes.end() )
				continue;
			const Object *holder = player->findMostReadyShortcutSpecialPowerOfType( type );
			if( holder == NULL || holder->getSpecialPowerModule( power ) == NULL )
				continue;

			shownPowerTypes.push_back( type );
			m_specialPowerShortcutButtons[ currentButton ]->winHide( FALSE );
			m_specialPowerShortcutButtonParents[ currentButton ]->winHide( FALSE );
			m_specialPowerShortcutButtons[ currentButton ]->winEnable( TRUE );
			m_specialPowerShortcutButtonParents[ currentButton ]->winEnable( TRUE );
			setControlCommand( m_specialPowerShortcutButtons[ currentButton ], captured );
			GadgetButtonSetAltSound( m_specialPowerShortcutButtons[ currentButton ], "GUIGenShortcutClick" );
			currentButton++;
		}
	}

	if(m_contextParent[ CP_MASTER ] && !m_contextParent[ CP_MASTER ]->winIsHidden() && m_specialPowerShortcutParent->winIsHidden())
	{
		showSpecialPowerShortcut();
		animateSpecialPowerShortcut(TRUE);
	}
	updateSpecialPowerShortcut();
	rearrangeSpecialPowerShortcutGrid();
}

//-------------------------------------------------------------------------------------------------
Bool ControlBar::hasAnyShortcutSelection() const
{
	for( Int i = 0; i < m_currentlyUsedSpecialPowersButtons; i++ )
	{
		GameWindow *win;
		const CommandButton *command;

		win = m_specialPowerShortcutButtons[ i ];
		if( win->winIsHidden() == TRUE )
			continue;

		// get the command from the control
		command = (const CommandButton *)GadgetButtonGetData(win);
		if( !command )
			continue;

		if( command->getCommandType() == GUI_COMMAND_SELECT_ALL_UNITS_OF_TYPE )
		{
			//We found one, so we'll always show shortcuts!
			return TRUE;
		}
	}
	return FALSE;
}

//-------------------------------------------------------------------------------------------------
void ControlBar::updateSpecialPowerShortcut( void )
{
	if(!m_specialPowerShortcutParent || !m_specialPowerShortcutButtons 
	   || !ThePlayerList || !ThePlayerList->getLocalPlayer())
		return;

	Bool hasShortcutSelectionButtons = hasAnyShortcutSelection();
	Bool hasAnyShortcutSpecialPower = ThePlayerList->getLocalPlayer()->hasAnyShortcutSpecialPower();

	Bool hasValidShortcutButton = hasShortcutSelectionButtons || hasAnyShortcutSpecialPower;

	if( hasValidShortcutButton
		  && m_specialPowerShortcutParent->winIsHidden() 
			&& m_contextParent[ CP_MASTER ] 
			&& !m_contextParent[ CP_MASTER ]->winIsHidden() )
	{
		showSpecialPowerShortcut();
		animateSpecialPowerShortcut(TRUE);
	}
	else if( !hasValidShortcutButton 
					 && !m_specialPowerShortcutParent->winIsHidden()
					 && m_animateWindowManagerForGenShortcuts
					 && m_animateWindowManagerForGenShortcuts->isFinished() )
	{
		animateSpecialPowerShortcut(FALSE);		
	}

	if(m_specialPowerShortcutParent->winIsHidden())
		return;

	if(!ThePlayerList->getLocalPlayer()->isPlayerActive())
	{
		hideSpecialPowerShortcut();
		return;
	}
	if(m_contextParent[ CP_MASTER ] && !m_contextParent[ CP_MASTER ]->winIsHidden() && m_specialPowerShortcutParent->winIsHidden())
		showSpecialPowerShortcut();

	for( Int i = 0; i < m_currentlyUsedSpecialPowersButtons; i++ )
	{
		GameWindow *win;
		const CommandButton *command;
		// get the window
		win = m_specialPowerShortcutButtons[ i ];

		if( win->winIsHidden() == TRUE )
			continue;
		// get the command from the control
		command = (const CommandButton *)GadgetButtonGetData(win);
		//command = (const CommandButton *)win->winGetUserData();
		if( command == NULL )
			continue;

		// the clock is no longer eaten by the draw, so take last pass's off first
		GadgetButtonClearClock( win );

		win->winClearStatus( WIN_STATUS_NOT_READY );
		win->winClearStatus( WIN_STATUS_ALWAYS_COLOR );
		

		// is the command available

		CommandAvailability availability = COMMAND_RESTRICTED;

		const SpecialPowerTemplate *spTemplate = command->getSpecialPowerTemplate();
		Object *obj = NULL; 
		if( spTemplate )
		{
			obj = ThePlayerList->getLocalPlayer()->findMostReadyShortcutSpecialPowerOfType( command->getSpecialPowerTemplate()->getSpecialPowerType() );
			availability = getCommandAvailability( command, obj, win );
		}
		else if( command->getCommandType() == GUI_COMMAND_SELECT_ALL_UNITS_OF_TYPE )
		{
			availability = COMMAND_HIDDEN;
			Object *obj = ThePlayerList->getLocalPlayer()->findAnyExistingObjectWithThingTemplate( command->getThingTemplate() );
			if( obj )
			{
				//Make command available if it isn't a special power template shortcut power.
				availability = COMMAND_AVAILABLE;

				UnsignedInt mostReadyPercentage;
				obj = ThePlayerList->getLocalPlayer()->findMostReadyShortcutSpecialPowerForThing( command->getThingTemplate(), mostReadyPercentage );
				if( obj )
				{
					//Ugh... hacky.
					//Look for a command button for a special power and if so, then get the command availability for it.
					const CommandSet *commandSet = TheControlBar->findCommandSet( obj->getCommandSetString() );
					if( commandSet )
					{
						for( Int commandIndex = 0; commandIndex < MAX_COMMANDS_PER_SET; commandIndex++ )
						{
							const CommandButton *evalButton = commandSet->getCommandButton( commandIndex );
							GameWindow *evalButtonWin = m_commandWindows[ commandIndex ];
							if( evalButton && evalButton->getCommandType() == GUI_COMMAND_SPECIAL_POWER )
							{
								//We want to evaluate the special powerbutton... but apply the clock overlay to our button!
								availability = getCommandAvailability( evalButton, obj, evalButtonWin, win );
								break;
							}
						}
					}
				}
			}
		}

		// enable/disable the window control
		switch( availability )
		{
			case COMMAND_HIDDEN:
				// the slot's frame goes with its button, or the tray shows an empty slot
				win->winHide( TRUE );
				m_specialPowerShortcutButtonParents[ i ]->winHide( TRUE );
				break;
			case COMMAND_RESTRICTED:
				win->winEnable( FALSE );
				break;
			case COMMAND_NOT_READY:
				win->winEnable( FALSE );
				win->winSetStatus( WIN_STATUS_NOT_READY );
				break;
			case COMMAND_CANT_AFFORD:
				win->winEnable( FALSE );
				win->winSetStatus( WIN_STATUS_ALWAYS_COLOR );
				break;
			default:
				win->winEnable( TRUE );
				break;
		}

	}
}

//-------------------------------------------------------------------------------------------------
/** 2026-12-11: a tray power whose letter the selection's own bar holds right now: its plate goes grey (the
	* bare key does the bar's button then, not the power).  Set as the tray's text is, read where the plate is drawn. */
static Bool thePowerKeyTaken[ MAX_SPECIAL_POWER_SHORTCUTS ] = { FALSE };
static GameWindow *thePowerKeyWindow[ MAX_SPECIAL_POWER_SHORTCUTS ] = { NULL };

Bool HudPowers_keyTaken( GameWindow *window )
{
	if( window == NULL )
		return FALSE;
	for( Int slot = 0; slot < MAX_SPECIAL_POWER_SHORTCUTS; slot++ )
		if( thePowerKeyWindow[ slot ] == window )
			return thePowerKeyTaken[ slot ];
	return FALSE;
}

void ControlBar::drawSpecialPowerShortcutMultiplierText()
{
	for( Int i = 0; i < m_currentlyUsedSpecialPowersButtons; i++ )
	{
		GameWindow *win;
		const CommandButton *command;
		// get the window
		win = m_specialPowerShortcutButtons[ i ];

		// (2026-12-11) the tray's buttons are shortcut buttons always, their letter on its plate in the
		// corner: a button on the bar that took the same key wiped the plate (setControlCommand's "displaced",
		// meant for two bar buttons), so with nothing selected the stand-in builder's Strategy Center (R),
		// Particle Cannon (N) and Command Center (Y) took the plates off Emergency Repair, CIA Intelligence
		// and the Spy Drone - while those
		// keys fire the powers all the same
		if( win != NULL )
			win->winSetStatus( WIN_STATUS_SHORTCUT_BUTTON );
		if( i < MAX_SPECIAL_POWER_SHORTCUTS )
		{
			thePowerKeyWindow[ i ] = win;
			thePowerKeyTaken[ i ] = FALSE;
		}

		if( win->winIsHidden() == TRUE )
			continue;
		// get the command from the control
		command = (const CommandButton *)GadgetButtonGetData(win);
		//command = (const CommandButton *)win->winGetUserData();
		if( command == NULL )
			continue;

		// the button's text: how many of its superweapons are ready, as the game shipped - a "1" is
		// superfluous (Lorenzen)
		UnicodeString text;

		const SpecialPowerTemplate *spTemplate = command->getSpecialPowerTemplate();
		Int numReady = 0;
		if( spTemplate )
			numReady = ThePlayerList->getLocalPlayer()->countReadyShortcutSpecialPowersOfType( spTemplate->getSpecialPowerType() );
		// ... after the letter that fires it, when the player gave it one
		const WideChar powerKey = generalsPowerKeyLetter( command );
		if( powerKey != 0 )
		{
			if( i < MAX_SPECIAL_POWER_SHORTCUTS )
				thePowerKeyTaken[ i ] = !HotKeyManager::powerKeyAnswers( powerKey );
			const WideChar keyText[ 2 ] = { powerKey, 0 };
			if( numReady > 1 )
				text.format( u"%ls %d", keyText, numReady );
			else
				text = UnicodeString( keyText );
		}
		else if( numReady > 1 )
			text.format( u"%d", numReady );

		GadgetButtonSetText( win, text );
	}
}

void ControlBar::animateSpecialPowerShortcut( Bool isOn )
{
	if(!m_specialPowerShortcutParent || !m_animateWindowManagerForGenShortcuts || !m_currentlyUsedSpecialPowersButtons)
		return;
	Bool dontAnimate = TRUE;
	for( Int i = 0; i < m_currentlyUsedSpecialPowersButtons; ++i )
	{
		if (m_specialPowerShortcutButtons[i]->winGetUserData())
		{
			dontAnimate = FALSE;
			break;
		}
	}
	if(dontAnimate)
		return;

	if(isOn)
	{	
		m_animateWindowManagerForGenShortcuts->reset();
		m_animateWindowManagerForGenShortcuts->registerGameWindow(m_specialPowerShortcutParent,WIN_ANIMATION_SLIDE_RIGHT,TRUE,500,0);
	}
	else
	{
		m_animateWindowManagerForGenShortcuts->reverseAnimateWindow();
	}
}

void ControlBar::showSpecialPowerShortcut( void )
{
	if(TheScriptEngine->isGameEnding() || !m_specialPowerShortcutParent 
		||!m_specialPowerShortcutButtons || !ThePlayerList || !ThePlayerList->getLocalPlayer())
		return;
	Bool dontAnimate = TRUE;
	for( Int i = 0; i < m_currentlyUsedSpecialPowersButtons; ++i )
	{
		if (m_specialPowerShortcutButtons[i]->winGetUserData())
		{
			dontAnimate = FALSE;
			break;
		}
	}
	if( dontAnimate || (!ThePlayerList->getLocalPlayer()->hasAnyShortcutSpecialPower() && !hasAnyShortcutSelection()) )
		return;
	m_specialPowerShortcutParent->winHide(FALSE);
	populateSpecialPowerShortcut(ThePlayerList->getLocalPlayer());
		
}

void ControlBar::hideSpecialPowerShortcut( void )
{
	LOGIC_CENSUS( CENSUS_CONTROLBAR );
	if(!m_specialPowerShortcutParent)
		return;
	
	m_specialPowerShortcutParent->winHide(TRUE);
		
}


//-------------------------------------------------------------------------------------------------
// A .png for the Selection Bar's logo (2026-12-01) ------------------------------------------
//-------------------------------------------------------------------------------------------------
/* The player's own logos come as .png; the texture loader reads .tga and .dds.  This reads a .png - 8 or
	16 bits a channel, grey, grey with alpha, colour, colour with alpha or palette (with its tRNS), not
	interlaced - and writes it as a 32-bit targa edge x edge, the picture fitted whole into it and centred,
	clear around it.  zlib (the Compression library's, with its Z_PREFIX names) inflates the image data.
	Last in this file so zlib's renames touch nothing above. */
#ifndef Z_PREFIX
#define Z_PREFIX
#endif
#include "ZLib/zlib.h"

static UnsignedInt hudPngBig32( const unsigned char *p )
{
	return ( (UnsignedInt)p[ 0 ] << 24 ) | ( (UnsignedInt)p[ 1 ] << 16 ) | ( (UnsignedInt)p[ 2 ] << 8 ) | p[ 3 ];
}

static Int hudPngPaeth( Int a, Int b, Int c )
{
	const Int p = a + b - c;
	const Int pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
	if( pa <= pb && pa <= pc )
		return a;
	return pb <= pc ? b : c;
}

/// the .png's pixels as rows of RGBA, top row first
static Bool hudPngDecode( const std::vector< unsigned char > &file, Int *outW, Int *outH, std::vector< unsigned char > &rgba )
{
	static const unsigned char SIGNATURE[ 8 ] = { 137, 80, 78, 71, 13, 10, 26, 10 };
	if( file.size() < 33 || memcmp( &file[ 0 ], SIGNATURE, 8 ) != 0 )
		return FALSE;
	Int w = 0, h = 0, depth = 0, colour = 0, interlace = 0;
	std::vector< unsigned char > idat, palette, trns;
	size_t at = 8;
	while( at + 12 <= file.size() )
	{
		const UnsignedInt length = hudPngBig32( &file[ at ] );
		if( at + 12 + length > file.size() )
			return FALSE;
		const unsigned char *type = &file[ at + 4 ];
		const unsigned char *data = &file[ at + 8 ];
		if( memcmp( type, "IHDR", 4 ) == 0 && length >= 13 )
		{
			w = (Int)hudPngBig32( data );
			h = (Int)hudPngBig32( data + 4 );
			depth = data[ 8 ];
			colour = data[ 9 ];
			interlace = data[ 12 ];
		}
		else if( memcmp( type, "PLTE", 4 ) == 0 )
			palette.assign( data, data + length );
		else if( memcmp( type, "tRNS", 4 ) == 0 )
			trns.assign( data, data + length );
		else if( memcmp( type, "IDAT", 4 ) == 0 )
			idat.insert( idat.end(), data, data + length );
		else if( memcmp( type, "IEND", 4 ) == 0 )
			break;
		at += 12 + length;
	}
	if( w <= 0 || h <= 0 || w > 8192 || h > 8192 || interlace != 0 || idat.empty() )
		return FALSE;
	Int channels = 0;
	switch( colour )
	{
		case 0: channels = 1; break;		// grey
		case 2: channels = 3; break;		// colour
		case 3: channels = 1; break;		// palette
		case 4: channels = 2; break;		// grey and alpha
		case 6: channels = 4; break;		// colour and alpha
		default: return FALSE;
	}
	if( depth != 8 && !( depth == 16 && colour != 3 ) && !( colour == 3 && ( depth == 1 || depth == 2 || depth == 4 ) ) )
		return FALSE;
	const Int bitsPerPixel = channels * depth;
	const Int stride = ( w * bitsPerPixel + 7 ) / 8;
	const Int bpp = bitsPerPixel >= 8 ? bitsPerPixel / 8 : 1;		// the filters' step back
	std::vector< unsigned char > raw( (size_t)( stride + 1 ) * h );
	uLongf rawLength = (uLongf)raw.size();
	if( uncompress( (Bytef *)&raw[ 0 ], &rawLength, (const Bytef *)&idat[ 0 ], (uLong)idat.size() ) != Z_OK || rawLength != raw.size() )
		return FALSE;

	// unfilter in place, a row at a time
	std::vector< unsigned char > prior( stride, 0 );
	for( Int y = 0; y < h; y++ )
	{
		unsigned char *row = &raw[ (size_t)y * ( stride + 1 ) ];
		const Int filter = row[ 0 ];
		unsigned char *px = row + 1;
		for( Int i = 0; i < stride; i++ )
		{
			const Int a = i >= bpp ? px[ i - bpp ] : 0;
			const Int b = prior[ i ];
			const Int c = i >= bpp ? prior[ i - bpp ] : 0;
			Int v = px[ i ];
			switch( filter )
			{
				case 0: break;
				case 1: v += a; break;
				case 2: v += b; break;
				case 3: v += ( a + b ) / 2; break;
				case 4: v += hudPngPaeth( a, b, c ); break;
				default: return FALSE;
			}
			px[ i ] = (unsigned char)v;
		}
		memcpy( &prior[ 0 ], px, stride );
	}

	rgba.assign( (size_t)w * h * 4, 0 );
	for( Int y = 0; y < h; y++ )
	{
		const unsigned char *px = &raw[ (size_t)y * ( stride + 1 ) + 1 ];
		for( Int x = 0; x < w; x++ )
		{
			unsigned char *o = &rgba[ ( (size_t)y * w + x ) * 4 ];
			if( colour == 3 )
			{
				const Int bit = x * depth;
				const Int index = ( px[ bit / 8 ] >> ( 8 - depth - bit % 8 ) ) & ( ( 1 << depth ) - 1 );
				if( index * 3 + 2 < (Int)palette.size() )
				{
					o[ 0 ] = palette[ index * 3 ];
					o[ 1 ] = palette[ index * 3 + 1 ];
					o[ 2 ] = palette[ index * 3 + 2 ];
				}
				o[ 3 ] = index < (Int)trns.size() ? trns[ index ] : 255;
				continue;
			}
			const Int step = depth / 8;		// 1 or 2 bytes a channel; the high byte is enough
			const unsigned char *s = px + (size_t)x * channels * step;
			switch( colour )
			{
				case 0:
					o[ 0 ] = o[ 1 ] = o[ 2 ] = s[ 0 ];
					o[ 3 ] = 255;
					break;
				case 4:
					o[ 0 ] = o[ 1 ] = o[ 2 ] = s[ 0 ];
					o[ 3 ] = s[ step ];
					break;
				case 2:
					o[ 0 ] = s[ 0 ];
					o[ 1 ] = s[ step ];
					o[ 2 ] = s[ 2 * step ];
					o[ 3 ] = 255;
					break;
				default:
					o[ 0 ] = s[ 0 ];
					o[ 1 ] = s[ step ];
					o[ 2 ] = s[ 2 * step ];
					o[ 3 ] = s[ 3 * step ];
					break;
			}
		}
	}
	*outW = w;
	*outH = h;
	return TRUE;
}

Bool HudLogo_pngToTarga( const char *pngPath, const char *tgaPath, Int edge )
{
	FILE *in = fopen( pngPath, "rb" );
	if( in == NULL )
		return FALSE;
	std::vector< unsigned char > file;
	unsigned char chunk[ 65536 ];
	size_t got;
	while( ( got = fread( chunk, 1, sizeof( chunk ), in ) ) > 0 )
		file.insert( file.end(), chunk, chunk + got );
	fclose( in );

	Int w = 0, h = 0;
	std::vector< unsigned char > rgba;
	if( !hudPngDecode( file, &w, &h, rgba ) )
		return FALSE;

	// fitted whole into edge x edge, an average of the source pixels under each target pixel, with the
	// colour weighed by its alpha so clear pixels lend no colour to the rim
	const Real scale = (Real)edge / ( w > h ? w : h );
	const Int fitW = REAL_TO_INT_FLOOR( w * scale + 0.5f ), fitH = REAL_TO_INT_FLOOR( h * scale + 0.5f );
	const Int offX = ( edge - fitW ) / 2, offY = ( edge - fitH ) / 2;
	std::vector< unsigned char > out( (size_t)edge * edge * 4, 0 );
	for( Int ty = 0; ty < fitH; ty++ )
	{
		const Int sy0 = (Int)( (Real)ty / scale ), sy1 = MAX( sy0 + 1, (Int)( (Real)( ty + 1 ) / scale ) );
		for( Int tx = 0; tx < fitW; tx++ )
		{
			const Int sx0 = (Int)( (Real)tx / scale ), sx1 = MAX( sx0 + 1, (Int)( (Real)( tx + 1 ) / scale ) );
			double r = 0, g = 0, b = 0, a = 0;
			Int n = 0;
			for( Int sy = sy0; sy < sy1 && sy < h; sy++ )
				for( Int sx = sx0; sx < sx1 && sx < w; sx++ )
				{
					const unsigned char *p = &rgba[ ( (size_t)sy * w + sx ) * 4 ];
					r += p[ 0 ] * (double)p[ 3 ];
					g += p[ 1 ] * (double)p[ 3 ];
					b += p[ 2 ] * (double)p[ 3 ];
					a += p[ 3 ];
					++n;
				}
			unsigned char *o = &out[ ( (size_t)( ty + offY ) * edge + tx + offX ) * 4 ];
			if( n > 0 && a > 0 )
			{
				o[ 0 ] = (unsigned char)( r / a + 0.5 );
				o[ 1 ] = (unsigned char)( g / a + 0.5 );
				o[ 2 ] = (unsigned char)( b / a + 0.5 );
				o[ 3 ] = (unsigned char)( a / n + 0.5 );
			}
		}
	}

	FILE *fp = fopen( tgaPath, "wb" );
	if( fp == NULL )
		return FALSE;
	unsigned char head[ 18 ] = { 0 };
	head[ 2 ] = 2;
	head[ 12 ] = (unsigned char)( edge & 0xFF );
	head[ 13 ] = (unsigned char)( edge >> 8 );
	head[ 14 ] = (unsigned char)( edge & 0xFF );
	head[ 15 ] = (unsigned char)( edge >> 8 );
	head[ 16 ] = 32;
	head[ 17 ] = 8;		// 8 bits of alpha, the bottom row first
	Bool ok = fwrite( head, 1, 18, fp ) == 18;
	std::vector< unsigned char > row( (size_t)edge * 4 );
	for( Int y = edge - 1; y >= 0 && ok; y-- )
	{
		for( Int x = 0; x < edge; x++ )
		{
			const unsigned char *p = &out[ ( (size_t)y * edge + x ) * 4 ];
			row[ x * 4 ] = p[ 2 ];
			row[ x * 4 + 1 ] = p[ 1 ];
			row[ x * 4 + 2 ] = p[ 0 ];
			row[ x * 4 + 3 ] = p[ 3 ];
		}
		ok = fwrite( &row[ 0 ], 1, row.size(), fp ) == row.size();
	}
	fclose( fp );
	return ok;
}

//=================================================================================================
// Challenge timers (2026-12-01), after Deadly Boss Mods' bars
//=================================================================================================
//
// For the Generals Challenge, easy to hard, and Mirror Madness level 1 to
// 3, as the computer's script has them: the five mechanics that come
// soonest stand as bars, as in DBM, and a second window shows the ten after
// them.  The first stands in the middle, and the player puts both where he
// likes.  A bar says what is coming (an attack wave, two jeeps) and how
// much time, or how much of a value, is left until it is triggered; at ten
// seconds it starts to blink a little.  The base of the first quarter comes
// first, and when it is gone the second's is the one followed.
//
// What is read, at the client's update between two ticks (never while a tick runs beside the render),
// and only read: the tracked base's computer players' teams in their factories (TeamInQueue: what each
// is, how far its units are, so when it rolls out), the powers on their buildings (superweapons and the
// general's powers: when each is ready), the map's own countdown timers that their scripts (and the
// map's own, for the Stealth General's strikes) wait on, named from a table of the Challenge maps' and
// Mirror Madness's timers, and the money its scripts wait for (EA's emergency money, its upgrades).
// The bars: DBM's - an icon, the bar filling up as its time runs out, its colour by kind and going over
// from its start colour to its end colour as it runs, the name on the left, the time on the right with a
// tenth under 11 seconds, a spark at the end of the fill, and under 10 seconds a blink.  Sorted soonest
// first: five in the primary window, the next ten in the second.  Nothing the game computes reads any
// of it, so it changes no replay, and a recorded Challenge played back shows them the same way.
//
#include "Common/Team.h"
#include "GameClient/CampaignManager.h"
#include "GameLogic/AIPlayer.h"
#include "GameLogic/Scripts.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/Module/BehaviorModule.h"

enum ChallengeTimerKind
{
	CT_ATTACK = 0,			///< an attack on its way: DBM's "add" blue
	CT_POWER,						///< a general's power, a strike: DBM's AoE red
	CT_SUPERWEAPON,			///< a superweapon: DBM's default orange to red
	CT_PHASE,						///< the base changing gear: DBM's phase tan
	CT_VALUE,						///< money or a count to reach: DBM's role green
	CT_DEFENCE,					///< guards and hackers for its own base: DBM's interrupt cyan
	CT_KINDS
};

struct ChallengeMechanic
{
	UnicodeString name;
	Int kind;
	Bool byValue;							///< TRUE: how much is missing rather than how long
	UnsignedInt startFrame;		///< time: when it started counting, for the fill
	UnsignedInt endFrame;			///< time: the logic frame it happens on
	Int valueLeft;						///< value: how much is still missing
	Real valueDone;						///< value: how far it has come, 0-1, for the fill
	UnicodeString valueText;	///< value: what the right hand end says ("$1,240", "1 more")
	const Image *icon;
	AsciiString key;
};

static std::vector< ChallengeMechanic > theChallengeMechanics;		///< sorted, soonest first
static UnsignedInt theChallengeTakenAt = 0;			///< the logic frame of the last look, 0 none
static Int theChallengeBase = 0;									///< the base followed, 1-4 (Q1-Q4); 0 none
static Bool theChallengeManyBases = FALSE;				///< more than one base (Mirror Madness), so it is named
static Bool theChallengeForced = FALSE;						///< the test build's pictures: a skirmish replay shown as a Challenge
/// when each named timer was first seen counting, for its fill (a timer set again starts its fill again)
static std::map< AsciiString, std::pair< UnsignedInt, UnsignedInt > > theChallengeStarts;

void ChallengeTimers_forShow( Bool on )
{
	theChallengeForced = on;
	theChallengeTakenAt = 0;
}

static Bool challengeTimersWanted( void )
{
	if( TheGameLogic == NULL || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame() )
		return FALSE;
	if( theChallengeForced )
		return TRUE;
	Campaign *campaign = TheCampaignManager ? TheCampaignManager->getCurrentCampaign() : NULL;
	if( campaign == NULL || !campaign->isChallengeCampaign() )
		return FALSE;
	const Int mode = TheGameLogic->getGameMode();
	return mode == GAME_SINGLE_PLAYER
		|| ( mode == GAME_REPLAY && TheRecorder != NULL && TheRecorder->getGameMode() == GAME_SINGLE_PLAYER );
}

/// which base a computer player is: Mirror Madness names the copies "...Q1", "...Q3", "...Q4"; EA's own is Q2
static Int challengeBaseOf( const Player *player )
{
	AsciiString name = TheNameKeyGenerator->keyToName( player->getPlayerNameKey() );
	const Int n = name.getLength();
	const char *s = name.str();
	if( n >= 2 && ( s[ n - 2 ] == 'Q' || s[ n - 2 ] == 'q' ) && s[ n - 1 ] >= '1' && s[ n - 1 ] <= '4' )
		return s[ n - 1 ] - '0';
	return 2;
}

/// a computer player against the one playing: not the map's neutral side, not the civilians
static Bool challengeEnemy( Player *player )
{
	if( player == NULL || player->getPlayerType() != PLAYER_COMPUTER || player == ThePlayerList->getNeutralPlayer() )
		return FALSE;
	Player *local = ThePlayerList->getLocalPlayer();
	if( local == NULL || local->isPlayerObserver() || !local->isPlayableSide() )
		return theChallengeForced && player->isPlayableSide();		// the test pictures: a skirmish replay's computer players
	return player->getDefaultTeam() != NULL && local->getRelationship( player->getDefaultTeam() ) == ENEMIES;
}

static Bool challengeTracked( Player *player )
{
	if( !challengeEnemy( player ) || !player->isPlayerActive() )
		return FALSE;
	return challengeBaseOf( player ) == theChallengeBase;
}

/// a name, its first letters capital, without the '&' a button's hotkey letter wears
static UnicodeString challengeClean( const UnicodeString &text )
{
	UnicodeString out;
	for( const WideChar *c = text.str(); c && *c; c++ )
		if( *c != u'&' )
			out.concat( *c );
	return out;
}

static UnicodeString challengePlural( const UnicodeString &one, Int count )
{
	UnicodeString out;
	if( count <= 1 )
	{
		out = one;
		return out;
	}
	out.format( u"%d %ls", count, one.str() );
	const Int n = one.getLength();
	const WideChar last = n > 0 ? one.str()[ n - 1 ] : 0;
	const WideChar before = n > 1 ? one.str()[ n - 2 ] : 0;
	if( last == u's' || last == u'x' || ( last == u'h' && ( before == u's' || before == u'c' ) ) )
		out.concat( u"es" );
	else if( last == u'y' && before != u'a' && before != u'e' && before != u'o' && before != u'u' )
	{
		out.format( u"%d %ls", count, one.str() );
		out.removeLastChar();
		out.concat( u"ies" );
	}
	else
		out.concat( u's' );
	return out;
}

static UnicodeString challengeUnitName( const ThingTemplate *thing )
{
	UnicodeString name = thing->getDisplayName();
	if( name.isEmpty() )
	{
		// no name of its own ("GLAVehicleTechnical"): its template's, the general's prefix, the side
		// and "Vehicle"/"Infantry"/"Jet" taken off and its words spaced out - "Technical"
		AsciiString raw = thing->getName();
		const char *s = raw.str();
		const char *under = strchr( s, '_' );
		if( under != NULL && under - s <= 6 )
			s = under + 1;
		static const char *const sides[] = { "America", "China", "GLA" };
		for( Int i = 0; i < 3; i++ )
			if( strncmp( s, sides[ i ], strlen( sides[ i ] ) ) == 0 )
				s += strlen( sides[ i ] );
		static const char *const kinds[] = { "Vehicle", "Infantry", "Jet" };
		for( Int i = 0; i < 3; i++ )
			if( strncmp( s, kinds[ i ], strlen( kinds[ i ] ) ) == 0 && s[ strlen( kinds[ i ] ) ] != 0 )
				s += strlen( kinds[ i ] );
		for( const char *c = s; *c; c++ )
		{
			if( c != s && *c >= 'A' && *c <= 'Z' && c[ -1 ] >= 'a' && c[ -1 ] <= 'z' )
				name.concat( u' ' );
			name.concat( (WideChar)*c );
		}
		if( name.isEmpty() )
			name.translate( thing->getName() );
	}
	return challengeClean( name );
}

//-------------------------------------------------------------------------------------------------
// The map timers worth a bar, and their names.  The Challenge maps' timers (and Mirror Madness's) by
// what their names hold, first match wins; a NULL name is one left out (a return home, a reset).
//-------------------------------------------------------------------------------------------------
struct ChallengeTimerName
{
	const char *holds;
	const WideChar *name;
	Int kind;
};
static const ChallengeTimerName theChallengeTimerNames[] =
{
	// Mirror Madness (mm_ai.py, mm_ai_gen.py): the push, and the superweapon up at its time
	{ "MM 300 Seconds",							u"The push: a new team every 5 s",			CT_PHASE },
	{ "MM 600 Seconds",							u"The push: a new team every second",		CT_PHASE },
	{ "MM Superweapon Funds",				NULL,																		0 },
	{ "MM Superweapon Start",				u"Superweapon goes up",									CT_SUPERWEAPON },
	{ "MM Nuke",										u"Nuclear Missile silo goes up",				CT_SUPERWEAPON },
	{ "MM Silo",										u"Nuclear Missile silo goes up",				CT_SUPERWEAPON },
	// left out: a team going home, a reset, a safeguard, the dialogue's and the films' waits
	{ "Return to Base",							NULL,																		0 },
	{ "Reset",											NULL,																		0 },
	{ "TIMER-TEAM-Task",						NULL,																		0 },
	{ "Reload-HitandRun",						NULL,																		0 },
	{ "Cleanout",										NULL,																		0 },
	{ "Load Battle Bus",						NULL,																		0 },
	{ "Workers Load",								NULL,																		0 },
	{ "LoadTransport",							NULL,																		0 },
	{ "Laugh",											NULL,																		0 },
	{ "Camera",											NULL,																		0 },
	{ "Cinematic",									NULL,																		0 },
	// the base waking up and changing gear
	{ "Can-Build Delay",						u"Starts building its army",						CT_PHASE },
	{ "Can Build",									u"Starts building its army",						CT_PHASE },
	{ "Set to Build",								u"Starts building its army",						CT_PHASE },
	{ "Turn Everything On",					u"Its whole base starts up",						CT_PHASE },
	{ "Build Structs",							u"Starts building its base",						CT_PHASE },
	{ "Build Team/Struct_ON",				u"Building again",											CT_PHASE },
	{ "Build Team/Struct_OFF",			u"Building pauses",											CT_PHASE },
	{ "turn on rebuild",						u"Rebuilding again",										CT_PHASE },
	{ "turn off rebuild",						u"Rebuilding pauses",										CT_PHASE },
	{ "REBUILD - turn on",					u"Rebuilding again",										CT_PHASE },
	{ "REBUILD - shut off",					u"Rebuilding pauses",										CT_PHASE },
	{ "PROD - turn on",							u"Production starts again",							CT_PHASE },
	{ "PROD - shut off",						u"Production pauses",										CT_PHASE },
	{ "Build Air Delay",						u"Air force joins in",									CT_ATTACK },
	{ "Build Delay_",								u"More teams join the attack",					CT_PHASE },
	{ "Late_Game",									u"Late game: air and ground teams",			CT_PHASE },
	{ "Build Teams",								u"Starts building teams",								CT_PHASE },
	{ "Conditions Enabled",					u"Starts answering your attacks",				CT_PHASE },
	{ "Expansion Timer",						u"Builds a base expansion",							CT_PHASE },
	{ "Base Expand",								u"Expansion team rolls out",						CT_ATTACK },
	{ "All to Hunt",								u"Final rush: everything attacks",			CT_ATTACK },
	// strikes and superweapons
	{ "A10",												u"A-10 strike",													CT_POWER },
	{ "DaisyCutter",								u"Daisy Cutter",												CT_POWER },
	{ "MOAB",												u"MOAB",																CT_POWER },
	{ "Specter",										u"Spectre Gunship",											CT_POWER },
	{ "Give Anthrax Bomb",					u"Gets the Anthrax Bomb",								CT_POWER },
	{ "Anthrax",										u"Anthrax Bomb",												CT_POWER },
	{ "Give Rebel Ambush",					u"Gets the Rebel Ambush",								CT_POWER },
	{ "RebelAmbush",								u"Rebel Ambush",												CT_POWER },
	{ "SCUD-STORM",									u"Scud Storm",													CT_SUPERWEAPON },
	{ "Nuke Firing Sequence",				u"Nuclear Missiles launch",							CT_SUPERWEAPON },
	{ "Particle Cannon",						u"Particle Cannon fires",								CT_SUPERWEAPON },
	{ "PC_Cannon",									u"Particle Cannon fires",								CT_SUPERWEAPON },
	{ "Particle_Cannon_Firing",			u"Particle Cannon fires",								CT_SUPERWEAPON },
	{ "Particle3_Firing",						u"Particle Cannon fires",								CT_SUPERWEAPON },
	// raids
	{ "Chinook/Ranger",							u"Chinook drop: Rangers",								CT_ATTACK },
	{ "Fly-over",										u"Fly-over",														CT_ATTACK },
	{ "Sneak_Attack",								u"Sneak attack",												CT_ATTACK },
	{ "sneak go",										u"Sneak attack",												CT_ATTACK },
	{ "Artillery Capture",					u"Tries to capture the artillery",			CT_ATTACK },
	{ "Oil Capture",								u"Tries to capture the oil derrick",		CT_ATTACK },
	{ "CaptureBuilding",						u"Tries to capture a building",					CT_ATTACK },
	{ "SpawnTransport",							u"Transport flies in",									CT_ATTACK },
	{ "Unload Transport",						u"Transport unloads",										CT_ATTACK },
	{ "moves out",									u"Battle Bus attacks",									CT_ATTACK },
	{ "Battle Bus",									u"Battle Bus arrives",									CT_ATTACK },
	{ "Build Avenger",							u"Avenger",															CT_ATTACK },
	{ "Build Burton",								u"Colonel Burton",											CT_ATTACK },
	{ "Build Infantry",							u"Infantry team",												CT_ATTACK },
	{ "Comanche_Patrol",						u"Comanche patrol moves",								CT_ATTACK },
	{ "Firing-HitandRun",						u"Hit and run strike",									CT_ATTACK },
	{ "Transport-01",								u"Transport flies in",									CT_ATTACK },
};

/// a timer's name without the " (Q1)" a Mirror Madness copy wears; NULL: not one of the ones worth a bar
static const ChallengeTimerName *challengeTimerName( const AsciiString &timer )
{
	AsciiString name = timer;
	const char *q = strstr( name.str(), " (Q" );
	if( q != NULL )
	{
		AsciiString cut;
		for( const char *c = name.str(); c < q; c++ )
			cut.concat( *c );
		name = cut;
	}
	AsciiString lower = name;
	lower.toLower();
	for( size_t i = 0; i < sizeof( theChallengeTimerNames ) / sizeof( theChallengeTimerNames[ 0 ] ); i++ )
	{
		AsciiString holds = theChallengeTimerNames[ i ].holds;
		holds.toLower();
		if( strstr( lower.str(), holds.str() ) != NULL )
			return &theChallengeTimerNames[ i ];
	}
	return NULL;
}

/// a script runs at this game's difficulty
static Bool challengeDifficultyRuns( const Script *script )
{
	const GameDifficulty level = TheScriptEngine->getGlobalDifficulty();
	if( level == DIFFICULTY_EASY )
		return script->isEasy();
	if( level == DIFFICULTY_NORMAL )
		return script->isNormal();
	return script->isHard();
}

/// the player a script's side parameter names, where its own player is the list's
static Player *challengeSide( const AsciiString &name, Player *own )
{
	if( name.isEmpty() || name.compareNoCase( "<This Player>" ) == 0 )
		return own;
	// looked up, never made: a name key made here would be one the tick's own would then not get
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); i++ )
	{
		Player *player = ThePlayerList->getNthPlayer( i );
		if( player != NULL && TheNameKeyGenerator->keyToName( player->getPlayerNameKey() ).compareNoCase( name ) == 0 )
			return player;
	}
	return NULL;
}

//-------------------------------------------------------------------------------------------------
// The look, at the client's update between two ticks
//-------------------------------------------------------------------------------------------------
/// a power's name and picture off the button that fires it, once a power
static void challengePowerLooks( const SpecialPowerTemplate *power, UnicodeString *name, const Image **icon )
{
	static std::map< const SpecialPowerTemplate *, std::pair< UnicodeString, const Image * > > known;
	std::map< const SpecialPowerTemplate *, std::pair< UnicodeString, const Image * > >::iterator it = known.find( power );
	if( it == known.end() )
	{
		std::pair< UnicodeString, const Image * > look;
		look.second = NULL;
		for( const CommandButton *button = TheControlBar ? TheControlBar->getCommandButtons() : NULL; button; button = button->getNext() )
		{
			if( button->getSpecialPowerTemplate() != power || button->getButtonImage() == NULL )
				continue;
			look.second = button->getButtonImage();
			if( !button->getTextLabel().isEmpty() && TheGameText != NULL )
				look.first = challengeClean( TheGameText->fetch( button->getTextLabel() ) );
			break;
		}
		if( look.first.isEmpty() || look.first.getLength() > 40 )
			look.first.translate( power->getName() );
		it = known.insert( std::make_pair( power, look ) ).first;
	}
	*name = it->second.first;
	*icon = it->second.second;
}

struct ChallengePowerLook
{
	const Player *player;
	UnsignedInt now;
	std::vector< ChallengeMechanic > *out;
};

/// a building's powers that are coming ready: the superweapons and the general's powers on it
static void challengeLookAtPowers( Object *obj, void *userData )
{
	ChallengePowerLook *look = (ChallengePowerLook *)userData;
	if( obj == NULL || obj->isEffectivelyDead() || !obj->isKindOf( KINDOF_STRUCTURE )
			|| obj->testStatus( OBJECT_STATUS_UNDER_CONSTRUCTION ) || obj->testStatus( OBJECT_STATUS_SOLD ) )
		return;
	for( BehaviorModule **module = obj->getBehaviorModules(); module != NULL && *module != NULL; ++module )
	{
		SpecialPowerModuleInterface *power = ( *module )->getSpecialPower();
		const SpecialPowerTemplate *made = power ? power->getSpecialPowerTemplate() : NULL;
		if( made == NULL )
			continue;
		const ScienceType needs = made->getRequiredScience();
		if( needs != SCIENCE_INVALID && !look->player->hasScience( needs ) )
			continue;
		const UnsignedInt ready = power->getReadyFrame();
		// ready already (the computer fires it when its script says), or held far off (switched off)
		if( ready <= look->now || ready - look->now > (UnsignedInt)( LOGICFRAMES_PER_SECOND * 60 * 60 ) )
			continue;
		ChallengeMechanic m;
		challengePowerLooks( made, &m.name, &m.icon );
		m.kind = obj->isKindOf( KINDOF_FS_SUPERWEAPON ) ? CT_SUPERWEAPON : CT_POWER;
		m.byValue = FALSE;
		m.endFrame = ready;
		const UnsignedInt reload = made->getReloadTime();
		m.startFrame = reload > 0 && ready > reload ? ready - reload : look->now;
		m.valueLeft = 0;
		m.valueDone = 0.0f;
		m.key.format( "P%u:%s", (UnsignedInt)obj->getID(), made->getName().str() );
		look->out->push_back( m );
	}
}

/// what a team is, from its name in the map: NULL when it is no attack and no guard (builders, trucks)
static const WideChar *challengeTeamKind( const AsciiString &team, Int *kind )
{
	AsciiString lower = team;
	lower.toLower();
	const char *s = lower.str();
	if( strstr( s, "dozer" ) || strstr( s, "worker" ) || strstr( s, "builder" ) || strstr( s, "truck" )
			|| strstr( s, "supply" ) || strstr( s, "harvest" ) || strstr( s, "collector" ) )
		return NULL;
	if( strstr( s, "hacker" ) )
	{
		*kind = CT_DEFENCE;
		return u"New hackers";
	}
	if( strstr( s, "guard" ) || strstr( s, "def " ) || strstr( s, "def_" ) || strstr( s, "defen" ) || strstr( s, "garrison" )
			|| strstr( s, "bunker" ) || strstr( s, "patrol" ) )
	{
		*kind = CT_DEFENCE;
		return u"New guards";
	}
	*kind = CT_ATTACK;
	return u"Incoming attack wave";
}

/// the teams its factories are building: what each is and when its last unit rolls out
static void challengeLookAtTeams( Player *player, UnsignedInt now, std::vector< ChallengeMechanic > &out )
{
	AIPlayer *ai = player->getAIPlayer();
	if( ai == NULL )
		return;
	for( TeamInQueue *team = ai->getFirstItemIn_TeamBuildQueue(); team != NULL; team = team->dlink_next_TeamBuildQueue() )
	{
		if( team->m_team == NULL || team->m_reinforcement || team->m_team->getPrototype() == NULL )
			continue;
		Int kind = CT_ATTACK;
		const WideChar *what = challengeTeamKind( team->m_team->getPrototype()->getName(), &kind );
		if( what == NULL )
			continue;
		std::vector< std::pair< const ThingTemplate *, Int > > units;
		Real longest = 0.0f;
		for( WorkOrder *order = team->m_workOrders; order != NULL; order = order->m_next )
		{
			if( order->m_thing == NULL || order->m_numRequired <= 0 )
				continue;
			size_t u = 0;
			while( u < units.size() && units[ u ].first != order->m_thing )
				u++;
			if( u == units.size() )
				units.push_back( std::make_pair( order->m_thing, 0 ) );
			units[ u ].second += order->m_numRequired;
			const Int left = order->m_numRequired - order->m_numCompleted;
			if( left <= 0 )
				continue;
			const Real each = (Real)order->m_thing->calcTimeToBuild( player );
			Real frames = each * (Real)left;
			Object *factory = order->m_factoryID != INVALID_ID ? TheGameLogic->findObjectByID( order->m_factoryID ) : NULL;
			ProductionUpdateInterface *production = factory ? factory->getProductionUpdateInterface() : NULL;
			for( const ProductionEntry *entry = production ? production->firstProduction() : NULL; entry != NULL;
					 entry = production->nextProduction( entry ) )
			{
				if( entry->getProductionObject() == order->m_thing )
				{
					frames -= each * entry->getPercentComplete() / 100.0f;
					break;
				}
			}
			longest = MAX( longest, frames );
		}
		if( units.empty() )
			continue;
		ChallengeMechanic m;
		m.name.format( u"%ls: ", what );
		for( size_t u = 0; u < units.size(); u++ )
		{
			if( u > 0 )
				m.name.concat( u", " );
			m.name.concat( challengePlural( challengeUnitName( units[ u ].first ), units[ u ].second ) );
		}
		m.kind = kind;
		m.byValue = FALSE;
		m.endFrame = now + (UnsignedInt)MAX( 0.0f, longest );
		m.startFrame = team->m_frameStarted > 0 && (UnsignedInt)team->m_frameStarted <= now ? (UnsignedInt)team->m_frameStarted : now;
		m.valueLeft = 0;
		m.valueDone = 0.0f;
		m.icon = units[ 0 ].first->getButtonImage();
		m.key.format( "T%p", (void *)team );
		out.push_back( m );
	}
}

/// every script of a list, its groups' as well, that runs now: active, in an active group, at this difficulty
static void challengeScriptsOf( ScriptList *list, std::vector< Script * > &scripts )
{
	if( list == NULL )
		return;
	for( Script *script = list->getScript(); script != NULL; script = script->getNext() )
		if( script->isActive() && challengeDifficultyRuns( script ) )
			scripts.push_back( script );
	for( ScriptGroup *group = list->getScriptGroup(); group != NULL; group = group->getNext() )
	{
		if( !group->isActive() )
			continue;
		for( Script *script = group->getScript(); script != NULL; script = script->getNext() )
			if( script->isActive() && challengeDifficultyRuns( script ) )
				scripts.push_back( script );
	}
}

/// the map's countdown timers these scripts wait on, the ones the table names
static void challengeLookAtTimers( const std::vector< Script * > &scripts, UnsignedInt now,
																	 std::vector< ChallengeMechanic > &out, std::vector< AsciiString > &seen )
{
	for( size_t i = 0; i < scripts.size(); i++ )
	{
		for( OrCondition *either = scripts[ i ]->getOrCondition(); either != NULL; either = either->getNextOrCondition() )
		{
			for( Condition *c = either->getFirstAndCondition(); c != NULL; c = c->getNext() )
			{
				if( c->getConditionType() != Condition::TIMER_EXPIRED || c->getNumParameters() < 1 || c->getParameter( 0 ) == NULL )
					continue;
				const AsciiString timer = c->getParameter( 0 )->getString();
				const TCounter *counter = TheScriptEngine->getCounter( timer );
				if( counter == NULL || !counter->isCountdownTimer || counter->value <= 0 )
					continue;
				const ChallengeTimerName *named = challengeTimerName( timer );
				if( named == NULL || named->name == NULL )
					continue;
				Bool already = FALSE;
				for( size_t k = 0; k < seen.size() && !already; k++ )
					already = seen[ k ] == timer;
				if( already )
					continue;
				seen.push_back( timer );
				ChallengeMechanic m;
				m.name = UnicodeString( named->name );
				m.kind = named->kind;
				m.byValue = FALSE;
				// a timer counts the retail game's 30 frames a second, one every other frame here
				m.endFrame = now + (UnsignedInt)counter->value * LOGICFRAMES_PER_RETAIL_FRAME;
				m.key.format( "M:%s", timer.str() );
				std::map< AsciiString, std::pair< UnsignedInt, UnsignedInt > >::iterator was = theChallengeStarts.find( m.key );
				const UnsignedInt slack = LOGICFRAMES_PER_SECOND * 2;
				if( was == theChallengeStarts.end() || m.endFrame > was->second.second + slack || m.endFrame + slack < was->second.second )
					theChallengeStarts[ m.key ] = std::make_pair( now, m.endFrame );
				else
					was->second.second = m.endFrame;
				m.startFrame = theChallengeStarts[ m.key ].first;
				m.valueLeft = 0;
				m.valueDone = 0.0f;
				m.icon = NULL;
				out.push_back( m );
			}
		}
	}
}

static UnicodeString challengeMoney( Int amount )
{
	UnicodeString out;
	if( amount >= 1000 )
		out.format( u"$%d,%03d", amount / 1000, amount % 1000 );
	else
		out.format( u"$%d", amount );
	return out;
}

/// the money its scripts wait for: EA's emergency money, its upgrades.  A script whose wait is only for
/// money and for how many of a kind of unit it has, one of the two still short
static void challengeLookAtValues( const std::vector< Script * > &scripts, Player *own, std::vector< ChallengeMechanic > &out )
{
	for( size_t i = 0; i < scripts.size(); i++ )
	{
		Script *script = scripts[ i ];
		if( script->isSubroutine() || script->getOrCondition() == NULL || script->getOrCondition()->getNextOrCondition() != NULL )
			continue;
		// what it does: gives money, or builds an upgrade
		UnicodeString name;
		for( ScriptAction *action = script->getAction(); action != NULL && name.isEmpty(); action = action->getNext() )
		{
			if( action->getActionType() == ScriptAction::PLAYER_GIVE_MONEY && action->getNumParameters() >= 2 && action->getParameter( 1 ) != NULL
					&& action->getParameter( 1 )->getInt() > 0 )
			{
				UnicodeString money = challengeMoney( action->getParameter( 1 )->getInt() );
				name.format( u"Emergency money: +%ls", money.str() );
			}
			else if( action->getActionType() == ScriptAction::AI_PLAYER_BUILD_UPGRADE && action->getNumParameters() >= 2 && action->getParameter( 1 ) != NULL )
			{
				const UpgradeTemplate *upgrade = TheUpgradeCenter ? TheUpgradeCenter->findUpgrade( action->getParameter( 1 )->getString() ) : NULL;
				UnicodeString what;
				if( upgrade != NULL && !upgrade->getDisplayNameLabel().isEmpty() && TheGameText != NULL )
					what = challengeClean( TheGameText->fetch( upgrade->getDisplayNameLabel() ) );
				if( what.isEmpty() )
					what.translate( action->getParameter( 1 )->getString() );
				name.format( u"Upgrade: %ls", what.str() );
			}
		}
		if( name.isEmpty() )
			continue;
		// how far each of its waits is from coming true
		Bool understood = TRUE;
		Bool shortOne = FALSE;
		ChallengeMechanic m;
		m.icon = NULL;
		m.valueLeft = 0;
		m.valueDone = 1.0f;
		for( Condition *c = script->getOrCondition()->getFirstAndCondition(); c != NULL && understood; c = c->getNext() )
		{
			switch( c->getConditionType() )
			{
				case Condition::CONDITION_TRUE:
					break;
				case Condition::PLAYER_HAS_CREDITS:
				{
					Player *who = c->getNumParameters() >= 3 && c->getParameter( 2 ) ? challengeSide( c->getParameter( 2 )->getString(), own ) : NULL;
					if( who == NULL || c->getParameter( 0 ) == NULL || c->getParameter( 1 ) == NULL )
					{
						understood = FALSE;
						break;
					}
					const Int credits = c->getParameter( 0 )->getInt();
					const Int money = (Int)who->getMoney()->countMoney();
					Int missing = 0;
					Real done = 1.0f;
					switch( c->getParameter( 1 )->getInt() )
					{
						// "credits [compares to] money": GREATER is money under the credits, so money to lose
						case Parameter::GREATER:				missing = money - credits + 1; done = money > 0 ? (Real)credits / (Real)money : 1.0f; break;
						case Parameter::GREATER_EQUAL:	missing = money - credits; done = money > 0 ? (Real)credits / (Real)money : 1.0f; break;
						case Parameter::LESS_THAN:			missing = credits - money + 1; done = credits > 0 ? (Real)money / (Real)credits : 1.0f; break;
						case Parameter::LESS_EQUAL:			missing = credits - money; done = credits > 0 ? (Real)money / (Real)credits : 1.0f; break;
						default:												understood = FALSE; break;
					}
					if( understood && missing > 0 && !shortOne )
					{
						shortOne = TRUE;
						m.valueLeft = missing;
						m.valueDone = done;
						UnicodeString amount = challengeMoney( missing );
						const Int how = c->getParameter( 1 )->getInt();
						if( how == Parameter::GREATER || how == Parameter::GREATER_EQUAL )
							m.valueText.format( u"-%ls", amount.str() );
						else
							m.valueText = amount;
					}
					break;
				}
				case Condition::PLAYER_HAS_OBJECT_COMPARISON:
				{
					Player *who = c->getNumParameters() >= 4 && c->getParameter( 0 ) ? challengeSide( c->getParameter( 0 )->getString(), own ) : NULL;
					const ThingTemplate *thing = who && c->getParameter( 3 ) && TheThingFactory
																			 ? TheThingFactory->findTemplate( c->getParameter( 3 )->getString() ) : NULL;
					if( thing == NULL || c->getParameter( 1 ) == NULL || c->getParameter( 2 ) == NULL )
					{
						understood = FALSE;
						break;
					}
					Int have = 0;
					who->countObjectsByThingTemplate( 1, &thing, false, &have );
					const Int wanted = c->getParameter( 2 )->getInt();
					Int missing = 0;
					switch( c->getParameter( 1 )->getInt() )
					{
						case Parameter::GREATER_EQUAL:	missing = wanted - have; break;
						case Parameter::GREATER:				missing = wanted + 1 - have; break;
						case Parameter::EQUAL:					missing = wanted - have; break;
						default:												understood = FALSE; break;
					}
					if( understood && missing > 0 && !shortOne )
					{
						shortOne = TRUE;
						m.valueLeft = missing;
						m.valueDone = wanted > 0 ? (Real)have / (Real)wanted : 0.0f;
						m.valueText.format( u"%d more", missing );
						m.icon = thing->getButtonImage();
					}
					break;
				}
				default:
					understood = FALSE;
					break;
			}
		}
		if( !understood || !shortOne )
			continue;
		m.name = name;
		m.kind = CT_VALUE;
		m.byValue = TRUE;
		m.startFrame = m.endFrame = 0;
		if( m.valueDone < 0.0f ) m.valueDone = 0.0f;
		if( m.valueDone > 1.0f ) m.valueDone = 1.0f;
		m.key.format( "V:%s", script->getName().str() );
		out.push_back( m );
	}
}

static bool challengeSooner( const ChallengeMechanic &a, const ChallengeMechanic &b )
{
	if( a.byValue != b.byValue )
		return !a.byValue;
	if( a.byValue )
		return a.valueDone > b.valueDone;
	if( a.endFrame != b.endFrame )
		return a.endFrame < b.endFrame;
	return a.key < b.key;
}

/// the look itself
static void challengeTimersTake( UnsignedInt now )
{
	theChallengeMechanics.clear();
	theChallengeBase = 0;
	theChallengeManyBases = FALSE;
	if( !challengeTimersWanted() || ThePlayerList == NULL || TheSidesList == NULL || TheScriptEngine == NULL )
		return;

	// the bases there are and the ones standing: Q1 followed first, then EA's own (Q2), then Q3 and Q4
	Bool there[ 5 ] = { FALSE, FALSE, FALSE, FALSE, FALSE };
	Bool standing[ 5 ] = { FALSE, FALSE, FALSE, FALSE, FALSE };
	for( Int i = 0; i < ThePlayerList->getPlayerCount(); i++ )
	{
		Player *player = ThePlayerList->getNthPlayer( i );
		if( !challengeEnemy( player ) )
			continue;
		const Int base = challengeBaseOf( player );
		there[ base ] = TRUE;
		if( player->isPlayerActive() )
			standing[ base ] = TRUE;
	}
	theChallengeManyBases = ( there[ 1 ] ? 1 : 0 ) + ( there[ 2 ] ? 1 : 0 ) + ( there[ 3 ] ? 1 : 0 ) + ( there[ 4 ] ? 1 : 0 ) > 1;
	static const Int order[ 4 ] = { 1, 2, 3, 4 };
	for( Int i = 0; i < 4 && theChallengeBase == 0; i++ )
		if( standing[ order[ i ] ] )
			theChallengeBase = order[ i ];
	if( theChallengeBase == 0 )
		return;

	std::vector< AsciiString > seenTimers;
	const Int sides = MIN( TheSidesList->getNumSides(), ThePlayerList->getPlayerCount() );
	for( Int i = 0; i < sides; i++ )
	{
		Player *player = ThePlayerList->getNthPlayer( i );
		SidesInfo *side = TheSidesList->getSideInfo( i );
		if( player == NULL || side == NULL )
			continue;
		std::vector< Script * > scripts;
		if( challengeTracked( player ) )
		{
			challengeScriptsOf( side->getScriptList(), scripts );
			challengeLookAtTeams( player, now, theChallengeMechanics );
			ChallengePowerLook look = { player, now, &theChallengeMechanics };
			player->iterateObjects( challengeLookAtPowers, &look );
			challengeLookAtTimers( scripts, now, theChallengeMechanics, seenTimers );
			challengeLookAtValues( scripts, player, theChallengeMechanics );
		}
		else if( player == ThePlayerList->getNeutralPlayer() )
		{
			// the map's own list (the neutral side's): the Stealth General's strikes wait there
			challengeScriptsOf( side->getScriptList(), scripts );
			challengeLookAtTimers( scripts, now, theChallengeMechanics, seenTimers );
		}
	}
	std::sort( theChallengeMechanics.begin(), theChallengeMechanics.end(), challengeSooner );
	if( theChallengeStarts.size() > 400 )
		theChallengeStarts.clear();

	// the test build's pictures say what they show, once a second
	if( theChallengeForced && now % LOGICFRAMES_PER_SECOND < LOGICFRAMES_PER_SECOND / 4 )
	{
		DEBUG_LOG(( "CHALLENGE TIMERS frame %u: base Q%d of %s, %d bars\n", now, theChallengeBase,
								theChallengeManyBases ? "several" : "one", (Int)theChallengeMechanics.size() ));
		for( size_t i = 0; i < theChallengeMechanics.size() && i < 15; i++ )
		{
			const ChallengeMechanic &m = theChallengeMechanics[ i ];
			if( m.byValue )
				DEBUG_LOG(( "CHALLENGE TIMERS   %d. %ls: %ls (%d%%)\n", (Int)i + 1, m.name.str(), m.valueText.str(), REAL_TO_INT( m.valueDone * 100.0f ) ));
			else
				DEBUG_LOG(( "CHALLENGE TIMERS   %d. %ls: %.1f s (kind %d)\n", (Int)i + 1, m.name.str(),
										m.endFrame > now ? (Real)( m.endFrame - now ) / (Real)LOGICFRAMES_PER_SECOND : 0.0f, m.kind ));
		}
	}
}

//-------------------------------------------------------------------------------------------------
// The bars
//-------------------------------------------------------------------------------------------------
enum { CHALLENGE_PRIMARY_BARS = 5, CHALLENGE_SECONDARY_BARS = 10, CHALLENGE_WINDOWS = 2 };

/// DBM's colours by kind: where a bar starts and where it ends up as its time runs out (DBT.lua's defaults)
static void challengeColours( Int kind, Real *from, Real *to )
{
	static const Real colours[ CT_KINDS ][ 6 ] =
	{
		{ 0.375f, 0.545f, 1.0f,			0.15f, 0.385f, 1.0f },		// CT_ATTACK: "add"
		{ 1.0f, 0.466f, 0.459f,			1.0f, 0.043f, 0.247f },		// CT_POWER: "AoE"
		{ 1.0f, 0.7f, 0.0f,					1.0f, 0.0f, 0.0f },				// CT_SUPERWEAPON: DBM's own orange to red
		{ 1.0f, 0.776f, 0.420f,			0.5f, 0.41f, 0.285f },		// CT_PHASE: "phase"
		{ 0.5f, 1.0f, 0.5f,					0.11f, 1.0f, 0.3f },			// CT_VALUE: "role"
		{ 0.47f, 0.97f, 1.0f,				0.047f, 0.88f, 1.0f },		// CT_DEFENCE: "interrupt"
	};
	const Int k = kind >= 0 && kind < CT_KINDS ? kind : CT_SUPERWEAPON;
	for( Int i = 0; i < 3; i++ )
	{
		from[ i ] = colours[ k ][ i ];
		to[ i ] = colours[ k ][ 3 + i ];
	}
}

/// one bar's two strings, its name and its time, kept between frames
struct ChallengeBarText
{
	DisplayString *name;
	DisplayString *time;
	UnicodeString nameShown;
	UnicodeString timeShown;
	GameFont *font;
};
static ChallengeBarText theChallengeText[ CHALLENGE_PRIMARY_BARS + CHALLENGE_SECONDARY_BARS ];
static DisplayString *theChallengeHeader = NULL;
static UnicodeString theChallengeHeaderShown;
static DisplayStringManager *theChallengeTextOwner = NULL;
static GameWindow *theChallengeWindow[ CHALLENGE_WINDOWS ] = { NULL, NULL };

static void challengeTextReady( void )
{
	if( theChallengeTextOwner == TheDisplayStringManager )
		return;
	// a new string manager (the display set up again) owns none of the old strings
	theChallengeTextOwner = TheDisplayStringManager;
	for( Int i = 0; i < CHALLENGE_PRIMARY_BARS + CHALLENGE_SECONDARY_BARS; i++ )
	{
		theChallengeText[ i ].name = theChallengeText[ i ].time = NULL;
		theChallengeText[ i ].nameShown.clear();
		theChallengeText[ i ].timeShown.clear();
		theChallengeText[ i ].font = NULL;
	}
	theChallengeHeader = NULL;
	theChallengeHeaderShown.clear();
}

static GameFont *challengeFont( Int pixels, Bool bold )
{
	if( TheFontLibrary == NULL )
		return NULL;
	const Int points = MAX( 8, REAL_TO_INT_FLOOR( (Real)pixels * 0.37f + 0.5f ) );
	return HudFont_plain( "Arial", points, bold );		// (G23) in the HUD's family
}

static void challengeSetText( DisplayString *&string, UnicodeString &shown, GameFont *&font, const UnicodeString &text, GameFont *wanted )
{
	if( string == NULL && TheDisplayStringManager != NULL )
	{
		string = TheDisplayStringManager->newDisplayString();
		shown.clear();
		font = NULL;
	}
	if( string == NULL )
		return;
	if( wanted != NULL && font != wanted )
	{
		string->setFont( wanted );
		font = wanted;
		shown.clear();
	}
	if( shown.compare( text ) != 0 || shown.isEmpty() )
	{
		string->setText( text );
		shown = text;
	}
}

/// DBM's time: minutes and seconds, a tenth of a second under 11 seconds
static UnicodeString challengeTimeText( Real seconds )
{
	UnicodeString out;
	if( seconds < 0.0f )
		seconds = 0.0f;
	if( seconds < 11.0f )
		out.format( u"%.1f", seconds );
	else if( seconds < 60.0f )
		out.format( u"%d", (Int)seconds );
	else
		out.format( u"%d:%02d", (Int)seconds / 60, (Int)seconds % 60 );
	return out;
}

/// where a window's bars go: the primary across the middle near the top, the second against the right edge
struct ChallengeLayout
{
	Int x, y;					///< the first bar's top left (its icon's)
	Int icon, barW, barH, gap;
	Int headerH;
	IRegion2D box;
	Real k;
};
static void challengeLayout( Int which, Int bars, Bool header, ChallengeLayout *l )
{
	const Real W = (Real)TheDisplay->getWidth(), H = (Real)TheDisplay->getHeight();
	const Int element = which == 0 ? HUD_ELEMENT_CHALLENGE_TIMERS : HUD_ELEMENT_CHALLENGE_TIMERS_NEXT;
	// longer bars and smaller letters than the first try, whose names were cut short
	const Real barH = which == 0 ? 0.022f * H : 0.017f * H;
	const Real barW = which == 0 ? 0.40f * H : 0.30f * H;
	const Real gap = which == 0 ? 0.004f * H : 0.003f * H;
	const Real headerH = header ? barH * 0.8f : 0.0f;
	const Real wide = barH + barW;
	// the primary hangs from its top middle just under the middle of the screen, where DBM's big bars are;
	// the second from its top right against the right edge
	const Real ax = which == 0 ? W * 0.5f : W - 0.012f * H;
	const Real ay = which == 0 ? H * 0.56f : H * 0.43f;
	const Real left = which == 0 ? ax - wide * 0.5f : ax - wide;
	const HudCarry carry = HudLayout_carry( element, ax, ay );
	l->k = carry.k;
	l->x = carry.toX( left );
	l->y = carry.toY( ay + headerH );
	l->icon = MAX( 6, REAL_TO_INT_FLOOR( barH * carry.k + 0.5f ) );
	l->barH = l->icon;
	l->barW = MAX( 40, REAL_TO_INT_FLOOR( barW * carry.k + 0.5f ) );
	l->gap = MAX( 1, REAL_TO_INT_FLOOR( gap * carry.k + 0.5f ) );
	l->headerH = REAL_TO_INT_FLOOR( headerH * carry.k + 0.5f );
	const Int shown = MAX( 1, bars );
	l->box.lo.x = l->x - 2;
	l->box.lo.y = carry.toY( ay ) - 2;
	l->box.hi.x = l->x + l->icon + l->barW + 2;
	l->box.hi.y = l->y + shown * l->barH + ( shown - 1 ) * l->gap + 2;
}

/// one bar
static void challengeDrawBar( const ChallengeMechanic &m, ChallengeBarText &text, const ChallengeLayout &l, Int x, Int y,
															UnsignedInt now, GameFont *font, UnsignedInt clock )
{
	const Int bx = x + l.icon;
	// how far through it is, and whether it blinks (under ten seconds)
	Real done = 0.0f;
	Real secondsLeft = 0.0f;
	if( m.byValue )
		done = m.valueDone;
	else
	{
		const UnsignedInt end = m.endFrame;
		secondsLeft = end > now ? (Real)( end - now ) / (Real)LOGICFRAMES_PER_SECOND : 0.0f;
		if( end > m.startFrame )
			done = now >= end ? 1.0f : now <= m.startFrame ? 0.0f : (Real)( now - m.startFrame ) / (Real)( end - m.startFrame );
		else
			done = 1.0f;
	}
	if( done < 0.0f ) done = 0.0f;
	if( done > 1.0f ) done = 1.0f;
	const Bool blink = !m.byValue && secondsLeft > 0.0f && secondsLeft <= 10.0f;
	Real pulse = 1.0f;
	if( blink )
	{
		// twice a second, from full down to a little over half and back
		const Real phase = (Real)( clock % 500 ) / 500.0f;
		pulse = 0.55f + 0.45f * ( 0.5f + 0.5f * (Real)cos( phase * 2.0f * PI ) );
	}
	Real from[ 3 ], to[ 3 ];
	challengeColours( m.kind, from, to );
	Real rgb[ 3 ];
	for( Int i = 0; i < 3; i++ )
		rgb[ i ] = ( from[ i ] + ( to[ i ] - from[ i ] ) * done ) * pulse;
	const Color fill = GameMakeColor( REAL_TO_INT( rgb[ 0 ] * 255.0f ), REAL_TO_INT( rgb[ 1 ] * 255.0f ), REAL_TO_INT( rgb[ 2 ] * 255.0f ), 215 );

	// the icon's square (its kind's colour, dark, when there is no picture), the bar's backing in its kind's
	// colour darkened so the whole bar shows on any ground, the fill, the spark at its end, and a black rim
	const Color dark = GameMakeColor( REAL_TO_INT( from[ 0 ] * 60.0f ), REAL_TO_INT( from[ 1 ] * 60.0f ), REAL_TO_INT( from[ 2 ] * 60.0f ), 185 );
	TheDisplay->drawFillRect( x, y, l.icon, l.barH, m.icon != NULL ? GameMakeColor( 0, 0, 0, 190 ) : dark );
	if( m.icon != NULL )
		TheDisplay->drawImage( m.icon, x + 1, y + 1, x + l.icon - 1, y + l.barH - 1 );
	TheDisplay->drawFillRect( bx, y, l.barW, l.barH, dark );
	const Int fillW = REAL_TO_INT_FLOOR( (Real)l.barW * done + 0.5f );
	if( fillW > 0 )
		TheDisplay->drawFillRect( bx, y, fillW, l.barH, fill );
	if( fillW > 1 && fillW < l.barW )
	{
		const Int spark = MAX( 2, l.barH / 8 );
		TheDisplay->drawFillRect( bx + fillW - spark / 2, y, spark, l.barH, GameMakeColor( 255, 255, 235, blink ? 230 : 170 ) );
	}
	TheDisplay->drawOpenRect( x, y, l.icon + l.barW, l.barH, 1.0f, GameMakeColor( 0, 0, 0, 230 ) );

	// the time (or what is missing) on the right, the name on the left up to it
	const Int pad = MAX( 3, l.barH / 6 );
	UnicodeString right = m.byValue ? m.valueText : challengeTimeText( secondsLeft );
	challengeSetText( text.time, text.timeShown, text.font, right, font );
	Int tw = 0, th = 0;
	if( text.time != NULL )
	{
		text.time->getSize( &tw, &th );
		const Color timeColour = blink && pulse > 0.8f ? GameMakeColor( 255, 236, 120, 255 ) : GameMakeColor( 255, 255, 255, 255 );
		text.time->draw( bx + l.barW - pad - tw, y + ( l.barH - th ) / 2, timeColour, GameMakeColor( 0, 0, 0, 255 ) );
	}
	GameFont *nameFont = font;
	DisplayString *&name = text.name;
	if( name == NULL && TheDisplayStringManager != NULL )
	{
		name = TheDisplayStringManager->newDisplayString();
		text.nameShown.clear();
	}
	if( name != NULL )
	{
		if( name->getFont() != nameFont && nameFont != NULL )
		{
			name->setFont( nameFont );
			text.nameShown.clear();
		}
		if( text.nameShown.compare( m.name ) != 0 || text.nameShown.isEmpty() )
		{
			name->setText( m.name );
			text.nameShown = m.name;
		}
		IRegion2D clip;
		clip.lo.x = bx + pad;
		clip.lo.y = y;
		clip.hi.x = MAX( clip.lo.x + 1, bx + l.barW - pad * 2 - tw );
		clip.hi.y = y + l.barH;
		name->setClipRegion( &clip );
		Int nw = 0, nh = 0;
		name->getSize( &nw, &nh );
		name->draw( bx + pad, y + ( l.barH - nh ) / 2, GameMakeColor( 255, 255, 255, 255 ), GameMakeColor( 0, 0, 0, 255 ) );
	}
}

/// what Edit Mode shows while the piece's box is ticked and no Challenge is on
static void challengeSamples( Int which, UnsignedInt now, std::vector< ChallengeMechanic > &out )
{
	struct Sample { const WideChar *name; Int kind; Int seconds; const WideChar *value; Real done; };
	static const Sample primary[] =
	{
		{ u"Incoming attack wave: 2 Jeeps",									CT_ATTACK,				8,		NULL, 0.0f },
		{ u"Nuclear Missile",																CT_SUPERWEAPON,		41,		NULL, 0.0f },
		{ u"Air force joins in",														CT_ATTACK,				90,		NULL, 0.0f },
		{ u"The push: a new team every 5 s",								CT_PHASE,					135,	NULL, 0.0f },
		{ u"Carpet Bomb",																		CT_POWER,					182,	NULL, 0.0f },
	};
	static const Sample secondary[] =
	{
		{ u"New guards: 2 Gattling Tanks",									CT_DEFENCE,				210,	NULL, 0.0f },
		{ u"Incoming attack wave: 3 Battlemaster Tanks",		CT_ATTACK,				225,	NULL, 0.0f },
		{ u"Artillery Barrage",															CT_POWER,					250,	NULL, 0.0f },
		{ u"Incoming attack wave: 2 MiGs",									CT_ATTACK,				284,	NULL, 0.0f },
		{ u"The push: a new team every second",							CT_PHASE,					435,	NULL, 0.0f },
		{ u"Incoming attack wave: 1 Overlord Tank",					CT_ATTACK,				460,	NULL, 0.0f },
		{ u"Nuclear Missile",																CT_SUPERWEAPON,		520,	NULL, 0.0f },
		{ u"New hackers: 1 Hacker",													CT_DEFENCE,				545,	NULL, 0.0f },
		{ u"Upgrade: Chain Guns",														CT_VALUE,					0,		u"$1,240", 0.59f },
		{ u"Emergency money: +$5,000",											CT_VALUE,					0,		u"-$4,350", 0.19f },
	};
	const Sample *list = which == 0 ? primary : secondary;
	const Int count = which == 0 ? (Int)( sizeof( primary ) / sizeof( primary[ 0 ] ) ) : (Int)( sizeof( secondary ) / sizeof( secondary[ 0 ] ) );
	for( Int i = 0; i < count; i++ )
	{
		ChallengeMechanic m;
		m.name = UnicodeString( list[ i ].name );
		m.kind = list[ i ].kind;
		m.byValue = list[ i ].value != NULL;
		m.endFrame = now + (UnsignedInt)( list[ i ].seconds * LOGICFRAMES_PER_SECOND );
		m.startFrame = now > (UnsignedInt)( 60 * LOGICFRAMES_PER_SECOND ) && list[ i ].seconds < 120 ? now - (UnsignedInt)( ( 120 - list[ i ].seconds ) * LOGICFRAMES_PER_SECOND ) : now;
		m.valueLeft = 0;
		m.valueDone = list[ i ].done;
		if( list[ i ].value != NULL )
			m.valueText = UnicodeString( list[ i ].value );
		m.icon = NULL;
		out.push_back( m );
	}
}

static void challengeWindowDraw( GameWindow *window, WinInstanceData * )
{
	const Int which = window == theChallengeWindow[ 0 ] ? 0 : window == theChallengeWindow[ 1 ] ? 1 : -1;
	if( which < 0 || TheDisplay == NULL || TheGameLogic == NULL )
		return;
	challengeTextReady();
	const UnsignedInt now = TheGameLogic->getFrame();
	const Int element = which == 0 ? HUD_ELEMENT_CHALLENGE_TIMERS : HUD_ELEMENT_CHALLENGE_TIMERS_NEXT;

	// the bars this window shows: the five soonest, or the ten after them
	std::vector< ChallengeMechanic > samples;
	const ChallengeMechanic *bars = NULL;
	Int count = 0;
	const Int first = which == 0 ? 0 : CHALLENGE_PRIMARY_BARS;
	const Int most = which == 0 ? CHALLENGE_PRIMARY_BARS : CHALLENGE_SECONDARY_BARS;
	if( (Int)theChallengeMechanics.size() > first )
	{
		bars = &theChallengeMechanics[ first ];
		count = MIN( most, (Int)theChallengeMechanics.size() - first );
	}
	else if( HudEditMode_showsPlaceholder( element ) )
	{
		challengeSamples( which, now, samples );
		bars = &samples[ 0 ];
		count = MIN( most, (Int)samples.size() );
	}
	if( count <= 0 )
		return;

	const Bool header = which == 0 && theChallengeManyBases && theChallengeBase > 0;
	ChallengeLayout l;
	challengeLayout( which, count, header, &l );
	GameFont *font = challengeFont( l.barH, which == 0 );
	if( header )
	{
		UnicodeString title;
		title.format( u"Q%d base", theChallengeBase );
		GameFont *wanted = challengeFont( l.headerH, TRUE );
		GameFont *headerFont = theChallengeHeader ? theChallengeHeader->getFont() : NULL;
		challengeSetText( theChallengeHeader, theChallengeHeaderShown, headerFont, title, wanted );
		if( theChallengeHeader != NULL )
		{
			Int hw = 0, hh = 0;
			theChallengeHeader->getSize( &hw, &hh );
			theChallengeHeader->draw( l.x, l.y - l.headerH + ( l.headerH - hh ) / 2 - l.gap, GameMakeColor( 255, 214, 120, 255 ), GameMakeColor( 0, 0, 0, 255 ) );
		}
	}
	const UnsignedInt clock = (UnsignedInt)::GetTickCount();
	for( Int i = 0; i < count; i++ )
		challengeDrawBar( bars[ i ], theChallengeText[ first + i ], l, l.x, l.y + i * ( l.barH + l.gap ), now, font, clock );
	HudLayout_report( element, l.box );
}

static WindowMsgHandledType challengeWindowSystem( GameWindow *window, UnsignedInt msg, WindowMsgData, WindowMsgData )
{
	if( msg == GWM_DESTROY )
	{
		for( Int i = 0; i < CHALLENGE_WINDOWS; i++ )
			if( theChallengeWindow[ i ] == window )
				theChallengeWindow[ i ] = NULL;
	}
	return MSG_HANDLED;
}

/// once a client frame, from ControlBar::update: the look every quarter second, and the two windows
void ChallengeTimers_update( void )
{
	if( TheGameLogic == NULL || TheWindowManager == NULL || TheDisplay == NULL )
		return;
	const UnsignedInt now = TheGameLogic->getFrame();
	const Bool wanted = TheGameLogic->isInGame() && !TheGameLogic->isInShellGame();
	if( !wanted )
	{
		theChallengeMechanics.clear();
		theChallengeTakenAt = 0;
		theChallengeBase = 0;
	}
	else if( theChallengeTakenAt == 0 || now < theChallengeTakenAt || now >= theChallengeTakenAt + LOGICFRAMES_PER_SECOND / 4 )
	{
		// a jump back in a replay starts every fill again
		if( now < theChallengeTakenAt )
			theChallengeStarts.clear();
		challengeTimersTake( now );
		theChallengeTakenAt = MAX( (UnsignedInt)1, now );
	}

	// the windows: never in the way of a click, over the battlefield, gone with the bar in a film
	const Bool barHidden = TheControlBar == NULL || TheControlBar->getControlBarStage() == CONTROL_BAR_STAGE_HIDDEN;
	for( Int w = 0; w < CHALLENGE_WINDOWS; w++ )
	{
		const Int element = w == 0 ? HUD_ELEMENT_CHALLENGE_TIMERS : HUD_ELEMENT_CHALLENGE_TIMERS_NEXT;
		const Int first = w == 0 ? 0 : CHALLENGE_PRIMARY_BARS;
		const Int most = w == 0 ? CHALLENGE_PRIMARY_BARS : CHALLENGE_SECONDARY_BARS;
		Int count = MIN( most, (Int)theChallengeMechanics.size() - first );
		if( count <= 0 && HudEditMode_showsPlaceholder( element ) )
			count = most;
		const Bool show = wanted && !barHidden && count > 0;
		GameWindow *window = theChallengeWindow[ w ];
		if( !show )
		{
			if( window != NULL && !window->winIsHidden() )
				window->winHide( TRUE );
			continue;
		}
		ChallengeLayout l;
		challengeLayout( w, count, w == 0 && theChallengeManyBases, &l );
		const Int x = l.box.lo.x, y = l.box.lo.y;
		const Int width = MAX( 4, l.box.hi.x - l.box.lo.x ), height = MAX( 4, l.box.hi.y - l.box.lo.y );
		if( window == NULL )
		{
			WinInstanceData instData;
			instData.init();
			BitSet( instData.m_style, GWS_USER_WINDOW );
			window = TheWindowManager->winCreate( NULL, WIN_STATUS_ENABLED | WIN_STATUS_NO_INPUT, x, y, width, height, challengeWindowSystem, &instData );
			if( window == NULL )
				continue;
			theChallengeWindow[ w ] = window;
			window->winSetDrawFunc( challengeWindowDraw );
		}
		ICoord2D at, size;
		window->winGetPosition( &at.x, &at.y );
		window->winGetSize( &size.x, &size.y );
		if( at.x != x || at.y != y )
			window->winSetPosition( x, y );
		if( size.x != width || size.y != height )
			window->winSetSize( width, height );
		if( window->winIsHidden() )
		{
			window->winHide( FALSE );
			window->winBringToTop();
		}
	}
}

/// the match is over: nothing of it carries into the next
void ChallengeTimers_reset( void )
{
	theChallengeMechanics.clear();
	theChallengeStarts.clear();
	theChallengeTakenAt = 0;
	theChallengeBase = 0;
	theChallengeManyBases = FALSE;
}
