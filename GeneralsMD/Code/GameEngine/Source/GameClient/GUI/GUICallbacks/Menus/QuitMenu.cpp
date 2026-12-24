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

// FILE: QuitMenu.cpp /////////////////////////////////////////////////////////////////////////////
// Author: Colin Day, October 2001
// Description: Quit menu window callbacks
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "Common/GameEngine.h"
#include "Lib/Clock.h"		// (G28c) the replay list test's clock
#include "Common/GameState.h"
#include "Common/MessageStream.h"
#include "Common/Player.h"
#include "Common/PlayerList.h"
#include "Common/RandomValue.h"
#include "Common/Recorder.h"
#include "GameClient/GUICallbacks.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Display.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/Gadget.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GameText.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Shell.h"
#include "GameClient/InGameUI.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/Object.h"
#include "Common/ThingTemplate.h"
#include "GameClient/Drawable.h"
#include "GameLogic/VictoryConditions.h"
#include "GameClient/ControlBar.h"
#include "GameClient/ControlBarScheme.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/DisconnectMenu.h"
#include "GameLogic/ScriptEngine.h"
#include "GameNetwork/GameInfo.h"

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif


// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////
static WindowLayout *quitMenuLayout = NULL;
static WindowLayout *fullQuitMenuLayout = NULL;
static WindowLayout *noSaveLoadQuitMenuLayout = NULL;

static Bool isVisible = FALSE;

static GameWindow *quitConfirmationWindow = NULL;

//external declarations of the Gadgets the callbacks can use
static WindowLayout *saveLoadMenuLayout = NULL;

static GameWindow *buttonRestartWin	= NULL;
static GameWindow *buttonSaveLoadWin = NULL;
static GameWindow *buttonOptionsWin = NULL;
static GameWindow *buttonExitWin = NULL;

static NameKeyType buttonExit = NAMEKEY_INVALID;
static NameKeyType buttonRestart = NAMEKEY_INVALID;
static NameKeyType buttonReturn = NAMEKEY_INVALID;
static NameKeyType buttonOptions = NAMEKEY_INVALID;
static NameKeyType buttonSaveLoad = NAMEKEY_INVALID;
static NameKeyType buttonEditMode = NAMEKEY_INVALID;		///< HUD Edit Mode, its own button under Options

// (2026-12-04 G4) Frosted Glass: the menu dressed in Edit Mode's glass while the bar wears it.  The code is with
// Edit Mode's glass helpers further down ("Frosted Glass: the Escape menu"), which it draws with.
static Bool quitGlassWanted( void );									///< the bar wears the glass: the menu does too
static void quitGlassDress( WindowLayout *layout );		///< the layout's window, logo and buttons in the glass
static void quitGlassUndress( WindowLayout *layout );	///< ...and back as the layout made them
static Bool quitGlassDressed( WindowLayout *layout );
static void quitGlassForget( void );									///< the layouts are going: nothing of theirs is kept
static void quitGlassWatchWindowsOver( void );				///< (2026-12-05) out of sight under Options and Save / Load
// (G28c) the replay list in a match (ReplayMenu.cpp), opened from Save / Load's question
extern void ReplayMenu_openInGame( void );
extern void ReplayMenu_closeInGame( void );
extern Bool ReplayMenu_isOpenInGame( void );
extern void ReplayMenu_inGameUpdate( void );
/// (G28d) Save / Load's question while it is up (it is quitConfirmationWindow then): the glass menu out of sight under it,
/// as under Options and Save / Load, for the glass box would show the menu through it
static GameWindow *theLoadQuestion = NULL;
static Bool theQuitMenuTestFull = FALSE;							///< (test) the full menu, as a campaign or skirmish has it, in a replay

//-------------------------------------------------------------------------------------------------
/** The Escape menu's Edit Mode button (2026-12-01): a tab of its own, as World of Warcraft's
	* game menu has it, not a page of Options.  The menu's layouts are the game's own (WindowZH.big), so
	* the button is made here, once per layout, dressed exactly as Options is, and stands right under
	* it; everything below Options goes a step down and the menu grows a step to hold it. */
//-------------------------------------------------------------------------------------------------
static void addEditModeButton( const char *layoutName )
{
	AsciiString name;
	name.format( "%s:ButtonEditMode", layoutName );
	buttonEditMode = TheNameKeyGenerator->nameToKey( name );
	if( buttonOptionsWin == NULL || TheWindowManager->winGetWindowFromId( NULL, buttonEditMode ) != NULL )
		return;
	GameWindow *parent = buttonOptionsWin->winGetParent();
	if( parent == NULL )
		return;

	// the step from one button to the next: Options to the nearest button under it
	ICoord2D at, size;
	buttonOptionsWin->winGetPosition( &at.x, &at.y );
	buttonOptionsWin->winGetSize( &size.x, &size.y );
	Int step = 0;
	for( GameWindow *child = parent->winGetChild(); child; child = child->winGetNext() )
	{
		if( child == buttonOptionsWin || !BitTest( child->winGetStyle(), GWS_PUSH_BUTTON ) )
			continue;
		Int x, y;
		child->winGetPosition( &x, &y );
		if( y > at.y && ( step == 0 || y - at.y < step ) )
			step = y - at.y;
	}
	if( step <= 0 )
		step = size.y + size.y / 5;

	for( GameWindow *child = parent->winGetChild(); child; child = child->winGetNext() )
	{
		if( !BitTest( child->winGetStyle(), GWS_PUSH_BUTTON ) )
			continue;
		Int x, y;
		child->winGetPosition( &x, &y );
		if( y > at.y )
			child->winSetPosition( x, y + step );
	}
	Int parentW, parentH;
	parent->winGetSize( &parentW, &parentH );
	parent->winSetSize( parentW, parentH + step );

	WinInstanceData instData;
	instData.init();
	const WinInstanceData *model = buttonOptionsWin->winGetInstanceData();
	instData.m_style = model->m_style;
	for( Int i = 0; i < MAX_DRAW_DATA; i++ )
	{
		instData.m_enabledDrawData[ i ] = model->m_enabledDrawData[ i ];
		instData.m_disabledDrawData[ i ] = model->m_disabledDrawData[ i ];
		instData.m_hiliteDrawData[ i ] = model->m_hiliteDrawData[ i ];
	}
	instData.m_enabledText = model->m_enabledText;
	instData.m_disabledText = model->m_disabledText;
	instData.m_hiliteText = model->m_hiliteText;
	instData.m_imeCompositeText = model->m_imeCompositeText;
	instData.m_imageOffset = model->m_imageOffset;
	instData.m_font = model->m_font;
	instData.m_headerTemplateName = model->m_headerTemplateName;
	instData.m_tooltipDelay = model->m_tooltipDelay;
	instData.m_decoratedNameString = name;
	instData.m_id = buttonEditMode;
	GameWindow *button = TheWindowManager->gogoGadgetPushButton( parent, buttonOptionsWin->winGetStatus(),
		at.x, at.y + step, size.x, size.y, &instData, buttonOptionsWin->winGetFont(), FALSE );
	if( button == NULL )
		return;
	button->winSetFont( buttonOptionsWin->winGetFont() );

	// written in capitals when the menu's own buttons are
	const UnicodeString options = TheGameText->fetch( "GUI:Options" );
	Bool lower = FALSE;
	for( Int i = 0; i < options.getLength(); i++ )
	{
		const WideChar c = options.getCharAt( i );
		if( c >= u'a' && c <= u'z' )
			lower = TRUE;
	}
	GadgetButtonSetText( button, UnicodeString( lower ? u"Edit Mode" : u"EDIT MODE" ) );
}

static void initGadgetsFullQuit( void )
{
	buttonExit = TheNameKeyGenerator->nameToKey( AsciiString( "QuitMenu.wnd:ButtonExit" ) );
	buttonRestart = TheNameKeyGenerator->nameToKey( AsciiString( "QuitMenu.wnd:ButtonRestart" ) );
	buttonReturn = TheNameKeyGenerator->nameToKey( AsciiString( "QuitMenu.wnd:ButtonReturn" ) );
	buttonOptions = TheNameKeyGenerator->nameToKey( AsciiString( "QuitMenu.wnd:ButtonOptions" ) );
	buttonSaveLoad = TheNameKeyGenerator->nameToKey( AsciiString( "QuitMenu.wnd:ButtonSaveLoad" ) );
	
	buttonRestartWin	= TheWindowManager->winGetWindowFromId( NULL, buttonRestart );
	buttonSaveLoadWin = TheWindowManager->winGetWindowFromId( NULL, buttonSaveLoad );
	buttonOptionsWin = TheWindowManager->winGetWindowFromId( NULL, buttonOptions );
	buttonExitWin = TheWindowManager->winGetWindowFromId( NULL, buttonExit );
}

static void initGadgetsNoSaveQuit( void )
{
	buttonExit = TheNameKeyGenerator->nameToKey( AsciiString( "QuitNoSave.wnd:ButtonExit" ) );
	buttonRestart = TheNameKeyGenerator->nameToKey( AsciiString( "QuitNoSave.wnd:ButtonRestart" ) );
	buttonReturn = TheNameKeyGenerator->nameToKey( AsciiString( "QuitNoSave.wnd:ButtonReturn" ) );
	buttonOptions = TheNameKeyGenerator->nameToKey( AsciiString( "QuitNoSave.wnd:ButtonOptions" ) );
	buttonSaveLoad = NAMEKEY_INVALID;

	buttonRestartWin	= TheWindowManager->winGetWindowFromId( NULL, buttonRestart );
	buttonOptionsWin = TheWindowManager->winGetWindowFromId( NULL, buttonOptions );
	buttonSaveLoadWin = NULL;
	buttonExitWin = TheWindowManager->winGetWindowFromId( NULL, buttonExit );

}

// PUBLIC FUNCTIONS ///////////////////////////////////////////////////////////////////////////////

void destroyQuitMenu()
{
	// (G28c) the replay list opened from the menu goes with it
	ReplayMenu_closeInGame();

	// (2026-12-04 G4) what the glass kept of the layouts' windows goes with them
	quitGlassForget();

  // destroy the quit menu
	quitConfirmationWindow = NULL;
	if(fullQuitMenuLayout)
	{
		fullQuitMenuLayout->destroyWindows();
		fullQuitMenuLayout->deleteInstance();
	}
	fullQuitMenuLayout = NULL;
	if(noSaveLoadQuitMenuLayout)
	{
		noSaveLoadQuitMenuLayout->destroyWindows();
		noSaveLoadQuitMenuLayout->deleteInstance();
	}
	noSaveLoadQuitMenuLayout = NULL;
	quitMenuLayout = NULL;

	//
	// The save/load layout is the shell's, not this file's - it is handed over by
	// getSaveLoadMenuLayout and destroyed with the shell.  Holding the pointer past that is holding
	// a freed layout, and ToggleQuitMenu reads isHidden() off it before it does anything else: a
	// read that says "showing" sends a Back press into freed memory and returns without opening the
	// menu, leaving a paused game with nothing on screen to unpause it.
	//
	saveLoadMenuLayout = NULL;

	isVisible = FALSE;
}

//
// A .wnd is stretched to the screen it is built on, once, when it is built.  The quit menu on
// screen when the resolution changes is therefore laid out for the screen that has just gone: on a
// smaller one its buttons sit past the edge, and Return is the only thing that takes the game back
// out of the pause the menu put it into, so a player who goes down a resolution from inside a match
// is left looking at a paused game he cannot click his way out of.  Building it again costs a
// dropped animation and nothing else.
//
void RecreateQuitMenu( void )
{
	const Bool wasVisible = isVisible;

	destroyQuitMenu();

	if( !wasVisible )
		return;

	// destroyQuitMenu clears isVisible, so this takes ToggleQuitMenu's open branch.  The game is
	// already paused and setGamePaused ignores a pause it is already holding.
	ToggleQuitMenu();

	//
	// ToggleQuitMenu has half a dozen ways to decline - a cinematic playing, the disconnect screen
	// up, an options or save/load layout it thinks is still on screen - and every one of them
	// returns without opening anything.  The menu is what holds the pause, so a menu that does not
	// come back has to hand the pause back instead; the alternative is a match that runs no logic
	// with nothing on screen to press.  Unpausing a game that is not paused is a no-op.
	//
	if( !isVisible )
	{
		DEBUG_LOG(("QUITMENU: it would not reopen after the resolution change, releasing the pause\n"));
		TheGameLogic->setGamePaused( FALSE );
		TheInGameUI->setQuitMenuVisible( FALSE );
	}
}

//
// Where Return actually is, for -resdrill.  A drill closes the menu by calling ToggleQuitMenu and so
// can never be told that the button is out of reach; the rectangle against the screen size is what
// says it, and a button whose right edge is past the screen width is a paused game with no way out.
//
void QuitMenuLogPlacement( const char *tag )
{
	GameWindow *returnButton = ( quitMenuLayout == NULL )
														 ? NULL
														 : TheWindowManager->winGetWindowFromId( NULL, buttonReturn );

	if( returnButton == NULL )
	{
		DEBUG_LOG(("QUITDRILL: %s, no quit menu on screen\n", tag));
		return;
	}

	ICoord2D position, size;
	returnButton->winGetScreenPosition( &position.x, &position.y );
	returnButton->winGetSize( &size.x, &size.y );

	DEBUG_LOG(("QUITDRILL: %s, return button (%d,%d %dx%d) screen %dx%d\n",
		tag, position.x, position.y, size.x, size.y,
		TheDisplay->getWidth(), TheDisplay->getHeight()));
}

/**
 *  quits the program
 */
static void exitQuitMenu()
{
  // destroy the quit menu
	destroyQuitMenu();
	
	// clear out all the game data
	if ( TheGameLogic->isInMultiplayerGame() && !TheGameLogic->isInSkirmishGame() && !TheGameInfo->isSandbox() )
	{
		GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_SELF_DESTRUCT);
		msg->appendBooleanArgument(TRUE);
	}
	/*GameMessage *msg =*/ TheMessageStream->appendMessage( GameMessage::MSG_CLEAR_GAME_DATA );
	if ( !TheGameLogic->isInMultiplayerGame() )
		TheGameLogic->setGamePaused(FALSE);
	// TheGameLogic->clearGameData();
	// display the menu on top of the shell stack
  // TheShell->showShell();

	// this will trigger an exit
  // TheGameEngine->setQuitting( TRUE );
	TheInGameUI->setClientQuiet( TRUE );
}
static void noExitQuitMenu()
{
	quitConfirmationWindow = NULL;
}

static void quitToDesktopQuitMenu()
{
  // destroy the quit menu
	destroyQuitMenu();

	if (TheGameLogic->isInGame())
	{
		if (TheRecorder->getMode() == RECORDERMODETYPE_RECORD)
		{
			TheRecorder->stopRecording();
		}
		TheGameLogic->clearGameData();
	}
	TheGameEngine->setQuitting(TRUE);
	TheInGameUI->setClientQuiet( TRUE );

}

static void surrenderQuitMenu()
{
  // destroy the quit menu
	destroyQuitMenu();

	if (TheVictoryConditions->isLocalAlliedVictory())
		return;

	GameMessage *msg = TheMessageStream->appendMessage(GameMessage::MSG_SELF_DESTRUCT);
	msg->appendBooleanArgument(TRUE);

	TheInGameUI->setClientQuiet( TRUE );
}

static void restartMissionMenu()
{
	// destroy the quit menu
	destroyQuitMenu();

	Int gameMode = TheGameLogic->getGameMode();
	AsciiString mapName = TheGlobalData->m_mapName;

	/* Read the seed before clearGameData() takes the game apart.  A skirmish restart has to be the
		 same match again - EA reseeded with a flat 0 whatever mode was running, so the replay of a
		 restarted skirmish was played back against a different random stream than it was recorded
		 with and diverged immediately.  Campaign, challenge and a solo map launched from the skirmish
		 menu all run as GAME_SINGLE_PLAYER and are seeded with 0 everywhere else, so that stays. */
	const Int seed = (gameMode == GAME_SKIRMISH && TheSkirmishGameInfo) ? TheSkirmishGameInfo->getSeed() : 0;

	//
	// if the map name was from a save game it will have "Save/" at the front of it,
	// we want to go back to the original pristine map string for the map name when restarting
	//
	if (TheGameState->isInSaveDirectory(mapName))
		mapName = TheGameState->getPristineMapName();

	// End the current game
	AsciiString replayFile = TheRecorder->getCurrentReplayFilename();
	if (TheRecorder->getMode() == RECORDERMODETYPE_RECORD)
	{
		TheRecorder->stopRecording();
	}
	
	Int rankPointsStartedWith = TheGameLogic->getRankPointsToAddAtGameStart();// must write down before reset
	GameDifficulty diff = TheScriptEngine->getGlobalDifficulty();
	Int fps = TheGameEngine->getFramesPerSecondLimit();

	TheGameLogic->clearGameData(FALSE);
	TheGameEngine->setQuitting(FALSE);

	if (replayFile.isNotEmpty())
	{
		TheRecorder->playbackFile(replayFile);
	}
	else
	{
		// send a message to the logic for a new game
		TheWritableGlobalData->m_pendingFile = mapName;
		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument(gameMode);
		msg->appendIntegerArgument(diff);
		msg->appendIntegerArgument(rankPointsStartedWith);
		msg->appendIntegerArgument(fps);
		DEBUG_LOG(("Restarting game mode %d, Diff=%d, RankPoints=%d\n", gameMode, 
																																		TheScriptEngine->getGlobalDifficulty(), 
																																		rankPointsStartedWith)
							);
		InitRandom(seed);
	}
	//TheTransitionHandler->remove("QuitFull"); //KRISMORNESS ADD
	//quitMenuLayout = NULL; //KRISMORNESS ADD
	//isVisible = TRUE; //KRISMORNESS ADD
	//HideQuitMenu();	//KRISMORNESS ADD
	TheInGameUI->setClientQuiet( TRUE );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11, G28c) A replay picked in the replay list opened in a match (ReplayMenu.cpp): the match is put
	* away - its own replay kept, as leaving it keeps it - and the replay starts, as Restart starts a replay again. */
//-------------------------------------------------------------------------------------------------
void QuitMenu_watchReplay( const AsciiString &file )
{
	DEBUG_LOG(( "ESCAPE MENU: the match put away (frame %u) to watch '%s'\n", TheGameLogic->getFrame(), file.str() ));
	destroyQuitMenu();
	if( TheRecorder->getMode() == RECORDERMODETYPE_RECORD )
	{
		// the unattended test's match keeps its replay's own name, not the player's Last Replay (InGameUI.cpp's quits)
		extern Bool TheRecorderTestKeepsReplay;
		const char *test = getenv( "ZH_REPLAY_AUTOTEST" );
		TheRecorderTestKeepsReplay = test != NULL && test[ 0 ] != 0;
		TheRecorder->stopRecording();
		TheRecorderTestKeepsReplay = FALSE;
	}
	TheGameLogic->clearGameData( FALSE );
	TheGameEngine->setQuitting( FALSE );
	TheRecorder->playbackFile( file );
	TheInGameUI->setClientQuiet( TRUE );
}

//-------------------------------------------------------------------------------------------------
/** (G28c) Save / Load's question: Load can be a replay as well as a saved
	* game, so the button asks first.  Save / Load (the save games, as the
	* button always opened them), Replays (the replay list, over the match) or Back. */
//-------------------------------------------------------------------------------------------------
static void openSaveLoadPopup( void )
{
	saveLoadMenuLayout = TheShell->getSaveLoadMenuLayout();
	saveLoadMenuLayout->runInit();
	saveLoadMenuLayout->hide( FALSE );
	saveLoadMenuLayout->bringForward();
	quitGlassWatchWindowsOver();		// (2026-12-05) the glass menu out of sight under it from its first picture
}

static void loadQuestionSaveLoad( void )
{
	quitConfirmationWindow = NULL;
	theLoadQuestion = NULL;
	openSaveLoadPopup();
}

static void loadQuestionReplays( void )
{
	quitConfirmationWindow = NULL;
	theLoadQuestion = NULL;
	ReplayMenu_openInGame();
	quitGlassWatchWindowsOver();
}

static void loadQuestionBack( void )
{
	quitConfirmationWindow = NULL;
	theLoadQuestion = NULL;
}

static void askLoadQuestion( void )
{
	if( quitConfirmationWindow != NULL )
		TheWindowManager->winDestroy( quitConfirmationWindow );
	// kept where the Exit question is kept: Escape and the menu's own going put it away as they put that away
	quitConfirmationWindow = MessageBoxYesNoCancel( UnicodeString( u"SAVE / LOAD" ),
		UnicodeString( u"Save or load a game, or watch one of your replays?\n\nWatching a replay ends this match. Its own replay is kept." ),
		loadQuestionSaveLoad, loadQuestionReplays, loadQuestionBack );
	if( quitConfirmationWindow == NULL )
	{
		openSaveLoadPopup();
		return;
	}
	theLoadQuestion = quitConfirmationWindow;
	quitGlassWatchWindowsOver();		// (G28d) the glass menu out of sight under the question from its first picture
	// the three buttons' words, and room for them across the box: the yes button's left edge to the cancel button's right
	GameWindow *yes = TheWindowManager->winGetWindowFromId( quitConfirmationWindow, TheNameKeyGenerator->nameToKey( AsciiString( "MessageBox.wnd:ButtonYes" ) ) );
	GameWindow *no = TheWindowManager->winGetWindowFromId( quitConfirmationWindow, TheNameKeyGenerator->nameToKey( AsciiString( "MessageBox.wnd:ButtonNo" ) ) );
	GameWindow *cancel = TheWindowManager->winGetWindowFromId( quitConfirmationWindow, TheNameKeyGenerator->nameToKey( AsciiString( "MessageBox.wnd:ButtonCancel" ) ) );
	if( yes == NULL || no == NULL || cancel == NULL )
		return;
	GadgetButtonSetText( yes, UnicodeString( u"SAVE/LOAD" ) );
	GadgetButtonSetText( no, UnicodeString( u"REPLAYS" ) );
	GadgetButtonSetText( cancel, TheGameText->fetch( "GUI:Back" ) );
	Int yesX, yesY, yesW, yesH, cancelX, cancelY, cancelW, cancelH;
	yes->winGetPosition( &yesX, &yesY );
	yes->winGetSize( &yesW, &yesH );
	cancel->winGetPosition( &cancelX, &cancelY );
	cancel->winGetSize( &cancelW, &cancelH );
	const Int left = yesX;
	const Int span = cancelX + cancelW - left;
	if( span <= 0 )
		return;
	// 104, 96 and 76 of the layout's 284, 4 apart
	const Int gap = span * 4 / 284;
	const Int w0 = span * 104 / 284;
	const Int w1 = span * 96 / 284;
	const Int w2 = span - w0 - w1 - 2 * gap;
	yes->winSetPosition( left, yesY );
	yes->winSetSize( w0, yesH );
	no->winSetPosition( left + w0 + gap, yesY );
	no->winSetSize( w1, yesH );
	cancel->winSetPosition( left + w0 + gap + w1 + gap, yesY );
	cancel->winSetSize( w2, yesH );
	DEBUG_LOG(( "ESCAPE MENU: Save / Load asks Save / Load, Replays or Back\n" ));
}

//-------------------------------------------------------------------------------------------------
/** The menu's coming and going: the layout's own transitions, as the game shipped, or none at all
	* with window animation off.  (2026-12-04 G4) In the glass none either, as Edit Mode's windows
	* come and go: the shipped flashes are white boxes and the old button pictures. */
//-------------------------------------------------------------------------------------------------
static void showQuitMenuLayout( const char *group, Bool atOnce )
{
	TheTransitionHandler->remove( group );
	TheTransitionHandler->setGroup( group );
	if( !TheGlobalData->m_animateWindows || atOnce )
		TheTransitionHandler->remove( group, TRUE );
}

static void hideQuitMenuLayout( void )
{
	if( quitMenuLayout == NULL )
		return;
	if( !TheGlobalData->m_animateWindows || quitGlassDressed( quitMenuLayout ) )
		quitMenuLayout->hide( TRUE );
	else
		TheTransitionHandler->reverse( quitMenuLayout == noSaveLoadQuitMenuLayout ? "QuitNoSaveBack" : "QuitFullBack" );
}

//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void HideQuitMenu( void )
{
	// Note: This is called as a safety a lot, without checking for the prescence of the quit menu.
	// So don't do anything that counts on that menu actually being here.
	if(!isVisible)
		return;
	hideQuitMenuLayout();

	TheInGameUI->setQuitMenuVisible( FALSE );
	isVisible = FALSE;
	if (quitConfirmationWindow)
		TheWindowManager->winDestroy(quitConfirmationWindow);
	quitConfirmationWindow = NULL;
	if ( !TheGameLogic->isInMultiplayerGame() )
			TheGameLogic->setGamePaused(FALSE);

}

//-------------------------------------------------------------------------------------------------
/** Toggle visibility of the quit menu */
//-------------------------------------------------------------------------------------------------
void ToggleQuitMenu()
{
	
	//Added By Sadullah Nader
	//Added a check to see if we're not in game yet
	if (TheGameLogic->isIntroMoviePlaying() || TheGameLogic->isLoadingMap() ||TheScriptEngine->isGameEnding())
		return;

	//End Add

	// BGC- If we are currently in the disconnect screen, don't let the quit menu come up.
	if (TheDisconnectMenu != NULL) {
		if (TheDisconnectMenu->isScreenVisible() == TRUE) {
			return;
		}
	}

	// BGC- this is kind of hackish, but its the safest way to do it I think.
	// Basically we're seeing if either the save/load window or the options window is up
	// and if one of them is, we quit out of them rather than toggle the quit menu.
	if (TheShell->getOptionsLayout(FALSE) != NULL) {
		WindowLayout *optLayout = TheShell->getOptionsLayout(FALSE);
		GameWindow *optionsParent = optLayout->getFirstWindow();
		DEBUG_ASSERTCRASH(optionsParent != NULL, ("Not able to get the options layout parent window"));
		GameWindow *optionsBack = TheWindowManager->winGetWindowFromId(optionsParent, TheNameKeyGenerator->nameToKey( AsciiString( "OptionsMenu.wnd:ButtonBack" ) ));
		DEBUG_ASSERTCRASH(optionsBack != NULL, ("Not able to get the back button window from the options menu"));
		TheWindowManager->winSendSystemMsg(optLayout->getFirstWindow(), GBM_SELECTED, (WindowMsgData)optionsBack, NULL);
		return;
	}
	if( ReplayMenu_isOpenInGame() )
	{
		// (G28c) the replay list opened from Save / Load: put away, back to the menu
		ReplayMenu_closeInGame();
		return;
	}
	if ((saveLoadMenuLayout != NULL) && (saveLoadMenuLayout->isHidden() == FALSE)) 
	{
		GameWindow *saveLoadParent = saveLoadMenuLayout->getFirstWindow();
		DEBUG_ASSERTCRASH(saveLoadParent != NULL, ("Not able to get the save/load layout parent window"));
		GameWindow *saveLoadBack = TheWindowManager->winGetWindowFromId(saveLoadParent, TheNameKeyGenerator->nameToKey( AsciiString( "PopupSaveLoad.wnd:ButtonBack" ) ));
		DEBUG_ASSERTCRASH(saveLoadBack != NULL, ("Not able to get the back button window from the save/load menu"));
		TheWindowManager->winSendSystemMsg(saveLoadMenuLayout->getFirstWindow(), GBM_SELECTED, (WindowMsgData)saveLoadBack, NULL);
		saveLoadMenuLayout = NULL;
		return;
	}
	
	// if we're visable hide our quit menu
	if(isVisible && quitMenuLayout)
	{
		
		isVisible = FALSE;
		
		//Added By Sadullah Nader
		//Bug: When Toggling the quit menu off, the quit confirmation should also go away
		if (quitConfirmationWindow)
			TheWindowManager->winDestroy(quitConfirmationWindow);
		quitConfirmationWindow = NULL;
		//
		
		if ( !TheGameLogic->isInMultiplayerGame() )
			TheGameLogic->setGamePaused(FALSE);
		hideQuitMenuLayout();
	}
	else
	{
		//Added By Sadullah Nader
		//Added to compensate for the quit confirmation window pop-up
		
		TheMouse->setCursor( Mouse::ARROW );

		TheControlBar->hidePurchaseScience();
		const char *group;
		if ( ( TheGameLogic->isInMultiplayerGame()  || TheGameLogic->isInReplayGame() ) && !theQuitMenuTestFull )
		{
			// we don't want to show the save load button.
			if(!noSaveLoadQuitMenuLayout)
				noSaveLoadQuitMenuLayout = TheWindowManager->winCreateLayout( AsciiString( "Menus/QuitNoSave.wnd" ) );
			quitMenuLayout = noSaveLoadQuitMenuLayout;
			initGadgetsNoSaveQuit();
			addEditModeButton( "QuitNoSave.wnd" );
			group = "QuitNoSave";
		}
		else
		{
			if(!fullQuitMenuLayout)
				fullQuitMenuLayout= TheWindowManager->winCreateLayout( AsciiString( "Menus/QuitMenu.wnd" ) );
			quitMenuLayout = fullQuitMenuLayout;
			initGadgetsFullQuit();
			addEditModeButton( "QuitMenu.wnd" );
			group = "QuitFull";
		}

		// load the quit menu from the layout file if needed
		if( quitMenuLayout == NULL )
		{
			DEBUG_ASSERTCRASH(FALSE, ("Could not load a quit menu layout"));
			isVisible = FALSE;
			TheInGameUI->setQuitMenuVisible(FALSE);
			return;
		}
		// (2026-12-04 G4) Frosted Glass: the menu in the glass, put up at once (dressed below, once its words are
		// set); any other bar style: the menu as the layout made it, whatever the glass moved put back first
		const Bool glass = quitGlassWanted();
		if( !glass )
			quitGlassUndress( quitMenuLayout );
		showQuitMenuLayout( group, glass );

		//quitMenuLayout->hide(FALSE);

		// if we are watching a cinematic, we need to disable the save/load button
		// because the save load window doesn't fit in the screen in letterbox mode.
		if (TheInGameUI->getInputEnabled() == FALSE) {
			if(buttonSaveLoadWin)
				buttonSaveLoadWin->winEnable(FALSE);
			buttonOptionsWin->winEnable(FALSE);
		} else if (buttonSaveLoadWin)
		{
			if(buttonSaveLoadWin)
				buttonSaveLoadWin->winEnable(TRUE);
			buttonOptionsWin->winEnable(TRUE);
		}

		// Disable the restart, load, save, etc buttons in network games
		if ( TheGameLogic->isInMultiplayerGame() || TheGameLogic->isInSkirmishGame() )
		{
			buttonRestartWin->winEnable(TRUE);
			if (TheGameLogic->isInSkirmishGame() == FALSE) {
				GadgetButtonSetText(buttonRestartWin, TheGameText->fetch("GUI:Surrender"));
				
			}
	
			if (TheGameLogic->isInSkirmishGame() == TRUE) {
				TheGameLogic->setGamePaused(TRUE);
			}

			if ((!ThePlayerList->getLocalPlayer()->isPlayerActive() || TheVictoryConditions->isLocalAlliedVictory()) &&
						(TheGameLogic->isInSkirmishGame() == FALSE))
			{
				buttonRestartWin->winEnable(FALSE); // can't surrender when you're dead
			}
		}
		else
		{
			buttonRestartWin->winEnable(TRUE);
			if(!TheGameLogic->isInReplayGame())
			{
				GadgetButtonSetText(buttonRestartWin, TheGameText->fetch("GUI:RestartMission"));
				GadgetButtonSetText(buttonExitWin, TheGameText->fetch("GUI:ExitMission"));
				
			}
			//if we're not in a multiplayer game, pause the game
			TheGameLogic->setGamePaused(TRUE);
		}


		if (quitConfirmationWindow)
			TheWindowManager->winDestroy(quitConfirmationWindow);
		quitConfirmationWindow = NULL;
		HideDiplomacy();
		HideInGameChat();
		TheControlBar->hidePurchaseScience();
		// (2026-12-04 G4) the buttons' words are set and which can be pressed: each fitted in its glass pill now
		if( glass )
			quitGlassDress( quitMenuLayout );
		isVisible = TRUE;
	}
		
	TheInGameUI->setQuitMenuVisible(isVisible);
	
}  // end ToggleQuitMenu

//-------------------------------------------------------------------------------------------------
/** Quit menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType QuitMenuSystem( GameWindow *window, UnsignedInt msg, 
																		 WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg ) 
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CREATE:
		{

			break;

		}  // end create

		//---------------------------------------------------------------------------------------------
		case GWM_DESTROY:
		{

			break;

		}  // end case

		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

      if( controlID == buttonSaveLoad )
      {

				//
        // these commented lines (12-11-2002) will allow access to load only when were
        // viewing an in-game cinema ... but it's brittle, so I'm disableing it for
        // now and just using the grey button for the whole save/load button for now
        // during a cinema
        //
              	
//				SaveLoadLayoutType layoutType = SLLT_SAVE_AND_LOAD;

				//
				// if input is disabled we are in an in-game cinematic and can load only, since we
				// are in the quit menu we are paused and therefore input is disabled all
				// the time ... in order to figure out if the *game* has input disabled we need
				// to query for the input enabled memory in the game logic which represents the
				// input enabled status of the game if we were not currently paused
				//
//				if( TheGameLogic->getInputEnabledMemory() == FALSE )
//					layoutType = SLLT_LOAD_ONLY;

//				saveLoadMenuLayout->runInit( &layoutType );
				// (G28c) a question first: the save games, the replays, or back (askLoadQuestion)
				askLoadQuestion();
      }
			else if( controlID == buttonExit )
			{
        quitConfirmationWindow = QuitMessageBoxYesNo(TheGameText->fetch("GUI:QuitPopupTitle"), TheGameText->fetch("GUI:QuitPopupMessage"),/*quitCallback*/exitQuitMenu,noExitQuitMenu);
			}  // end if
			else if( controlID == buttonReturn )
			{
			
				// hide this menu
				ToggleQuitMenu();

			}  // end else if
			else if( controlID == buttonEditMode && buttonEditMode != NAMEKEY_INVALID )
			{
				// the menu goes and HUD Edit Mode comes up; the pause the menu holds stays until Edit Mode
				// is left (HudEditMode_update lets it go)
				isVisible = FALSE;
				if (quitConfirmationWindow)
					TheWindowManager->winDestroy(quitConfirmationWindow);
				quitConfirmationWindow = NULL;
				hideQuitMenuLayout();
				TheInGameUI->setQuitMenuVisible( FALSE );
				HudEditMode_open();
			}
			else if( buttonOptions == controlID )
			{
				WindowLayout *optLayout = TheShell->getOptionsLayout(TRUE);
				DEBUG_ASSERTCRASH(optLayout != NULL, ("options menu layout is NULL"));
				optLayout->runInit();
				optLayout->hide(FALSE);
				optLayout->bringForward();
				quitGlassWatchWindowsOver();		// (2026-12-05) the glass menu out of sight under it from its first picture
			}
//			else if( controlID == buttonQuitToDesktop )
//			{
//				quitConfirmationWindow = MessageBoxYesNo(TheGameText->fetch("GUI:QuitPopupTitle"), TheGameText->fetch("GUI:QuitToDesktopConf"),/*quitCallback*/quitToDesktopQuitMenu,noExitQuitMenu);
//
//			}  // end else if
			else if( controlID == buttonRestart )
			{
				if ( TheGameLogic->isInMultiplayerGame() )
				{
					// we really want to surrender
					quitConfirmationWindow = MessageBoxYesNo(TheGameText->fetch("GUI:SurrenderConfirmationTitle"), 
																			TheGameText->fetch("GUI:SurrenderConfirmation"),
																			/*quitCallback*/surrenderQuitMenu,noExitQuitMenu);
				}
				else
				{
					//we really want to restart
					quitConfirmationWindow = MessageBoxYesNo(TheGameText->fetch("GUI:RestartConfirmationTitle"), 
																			TheGameText->fetch("GUI:RestartConfirmation"),
																			/*quitCallback*/restartMissionMenu,noExitQuitMenu);
				}
			}  // end else if

			break;

		}  // end selected

		default:
			return MSG_IGNORED;

	}  // end switch

	return MSG_HANDLED;

}  // end QuitMenuSystem

//=================================================================================================
// HUD Edit Mode (2026-12-01)
//=================================================================================================
//
// World of Warcraft's Edit Mode, dressed in the Generals menus' dark glass and steel: the Escape
// menu's Edit Mode button opens a window with the layout, the grid and the pieces to show, and every
// piece of the HUD the layout moves (HudElement, ControlBar.h) is washed light blue.  Click one to
// pick it - it goes yellow and says its name - and drag it: onto the grid and the other pieces' edges
// with Snap to Elements on, anywhere with it off.  Its own window sizes it, 50% to 200% of what it
// always was with everything inside it, the pictures and the lettering too, hides its bar art, and
// puts it back.  Save keeps the layout in HudLayout.ini; Revert All Changes goes back to what was
// saved, and leaving with changes not saved asks first.  A short tutorial points at the window's parts
// until "Don't show tutorials" is ticked, and the window's "i" plays it again.  A single player game
// stays paused all the while, as it was under the menu.  Nothing here is the game's: the logic never
// reads any of it, and a replay plays the same under any layout.
//
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/GameFont.h"
#include "GameClient/Mouse.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/Keyboard.h"
#include "Common/AudioEventRTS.h"
#include "Common/GameAudio.h"
#include "GameClient/GlassPanel.h"
#include "GameClient/GlassSound.h"
#include <vector>

namespace
{
	/** (G61) 2026-12-14: two colours a piece takes, picked in one block - two swatches, the one being changed ringed,
		* Default putting both back, and the picked one's colour, shade and code under it: the Command Bar's
		* power bar (the capacity and the consumption), and the Strike Groups gauge (the gauge and its Aurora's
		* outline).  Each block's hits: its two swatches, Default, the colour's less/track/more and the shade's. */
	enum { EDIT_PAIR_POWER = 0, EDIT_PAIR_GAUGE, EDIT_PAIR_PROMO, EDIT_PAIRS };		///< (G69) the promotions window's lights' two
	enum { PAIR_HIT_SWATCH = 0, PAIR_HIT_DEFAULT = 2, PAIR_HIT_HUE_LESS, PAIR_HIT_HUE_TRACK, PAIR_HIT_HUE_MORE, PAIR_HIT_SHADE_LESS,
				 PAIR_HIT_SHADE_TRACK, PAIR_HIT_SHADE_MORE, EDIT_PAIR_HITS };
	/** (G61) the Strike Groups gauge's window: its look, how many Auroras a group, which Aurora, its opacity, the outline, and its
		* glass - the HUD's, or with that off its own look, edge bending and the four shares.  Each row a choice between arrows, a
		* slide with its percent, or a tick (EditGaugeRowInfo).  (G64) Show, under the look: when it stands */
	enum EditGaugeRow
	{
		GAUGE_ROW_LOOK = 0, GAUGE_ROW_SHOW, GAUGE_ROW_VOICE, GAUGE_ROW_PLANES, GAUGE_ROW_ICON, GAUGE_ROW_OPACITY, GAUGE_ROW_OUTLINE, GAUGE_ROW_SAME_GLASS,
		GAUGE_ROW_GLASS_LOOK, GAUGE_ROW_BENDING, GAUGE_ROW_DARK, GAUGE_ROW_DARK_EDGE, GAUGE_ROW_FROST, GAUGE_ROW_FROST_EDGE,
		EDIT_GAUGE_ROWS
	};
	enum { GAUGE_KIND_CHOICE = 0, GAUGE_KIND_SLIDE, GAUGE_KIND_TICK };
	/** (G69) 2026-12-16: the General's Promotions window's rows, the same kinds of row as the gauge's in the same places
		* (its window has one set or the other): the powers path's glow and its strength, the frame lights (running, still, off) and
		* their strength, the lights' speed - their two colours after it - the stars' size, a promotion's glow and sound, the
		* points' pulse */
	enum EditPromoRow
	{
		PROMO_ROW_PATH_GLOW = 0, PROMO_ROW_GLOW_STRENGTH, PROMO_ROW_FRAME_LIGHTS, PROMO_ROW_LIGHTS_STRENGTH, PROMO_ROW_SPEED,
		PROMO_ROW_STAR_SIZE, PROMO_ROW_RANK_GLOW, PROMO_ROW_RANK_SOUND, PROMO_ROW_PULSE,
		EDIT_PROMO_ROWS
	};
	typedef char EditPromoRowsFit[ EDIT_PROMO_ROWS <= EDIT_GAUGE_ROWS ? 1 : -1 ];		///< they use the gauge's places

	/// what a press lands on
	enum EditHit
	{
		HIT_NONE = 0,				///< the HUD itself: a piece, or nothing
		HIT_BLOCK,					///< a window's body: taken, does nothing
		HIT_MAIN_TITLE,			///< drags the main window
		HIT_MAIN_CLOSE,
		HIT_INFO,						///< plays the tutorial again
		HIT_LAYOUT,					///< the layout dropdown
		HIT_LAYOUT_PRESET,	///< ...its list: Reforged's own
		HIT_LAYOUT_CUSTOM,	///< ...and the player's
		HIT_NO_TUTORIALS,
		HIT_SHOW_GRID,
		HIT_GRID_LESS,
		HIT_GRID_TRACK,
		HIT_GRID_MORE,
		HIT_SNAP,
		HIT_ADVANCED,
		HIT_COLLAPSE,
		HIT_REVERT_ALL,
		HIT_SAVE,
		HIT_PIECE_TITLE,		///< drags the piece's own window
		HIT_PIECE_CLOSE,
		HIT_SIZE_LESS,
		HIT_SIZE_TRACK,
		HIT_SIZE_MORE,
		HIT_HIDE_ART,
		HIT_PIECE_REVERT,
		HIT_PIECE_RESET,
		HIT_CONFIRM_SAVE,
		HIT_CONFIRM_EXIT,
		HIT_CONFIRM_CANCEL,
		HIT_TIP_BUTTON,
		HIT_LOGO_BUTTON,				///< the Selection Bar's "Selection Bar Logo" button
		HIT_LOGO_OPACITY_LESS,	///< (2026-12-04) ...and under it the logo's opacity
		HIT_LOGO_OPACITY_TRACK,
		HIT_LOGO_OPACITY_MORE,
		HIT_STYLE,							///< the main window's bar style dropdown
		HIT_FONT,								///< (2026-12-11 G23) ...and its Font dropdown
		HIT_ASPECT,							///< the aspect ratio guide's dropdown, under Show Grid
		HIT_MONEY_PER_MINUTE,		///< the Command Bar's "Money Per Minute"
		HIT_SHOW_WHILE_PLAYING,	///< (2026-12-05 G12) the Match Timer's and the Date & Time's "Show while playing"
		HIT_DROP_LESS,					///< a bar piece's "Slide Down": how far its own button takes it
		HIT_DROP_TRACK,
		HIT_DROP_MORE,
		HIT_DROP_ALL_LESS,			///< ...and on the Selection Bar's window, how far the big button takes all three
		HIT_DROP_ALL_TRACK,
		HIT_DROP_ALL_MORE,
		HIT_SW_CELLS_LESS,			///< the Superweapon Timers' window: how many timers its tray shows
		HIT_SW_CELLS_TRACK,
		HIT_SW_CELLS_MORE,
		HIT_SW_COUNT_LESS,			///< ...and Corsica's countdown: none, from 3, from 5
		HIT_SW_COUNT_MORE,
		HIT_SW_COLUMNS_LESS,		///< (2026-12-04) ...how many to a row
		HIT_SW_COLUMNS_TRACK,
		HIT_SW_COLUMNS_MORE,
		HIT_SW_ROWS_LESS,				///< ...how many rows down
		HIT_SW_ROWS_TRACK,
		HIT_SW_ROWS_MORE,
		HIT_SW_PAD_LESS,				///< ...the space between the pictures
		HIT_SW_PAD_TRACK,
		HIT_SW_PAD_MORE,
		HIT_SW_VOICE_LESS,			///< (2026-12-05 G11) ...the countdown's voice: Corsica, Kolt
		HIT_SW_VOICE_MORE,
		HIT_SW_PLAY,						///< ...its Play button: the countdown as it is set, in that voice (only heard)
		HIT_SW_FOR_BUTTON,			///< ...and "Count for": the button that opens its menu beside the window
		HIT_SMALL_BUTTON,				///< (2026-12-11 G21) the Command Bar's "Small buttons": the button that opens its menu
		HIT_COLOR_PROFILE,			///< the main window's colours: the profile and the theme colour
		HIT_COLOR_THEME,
		HIT_ALARM_DEFAULT,			///< the minimap's / selection bar's alarm colour: back to its own
		HIT_ALARM_HUE_LESS,			///< ...its colour, round the rainbow
		HIT_ALARM_HUE_TRACK,
		HIT_ALARM_HUE_MORE,
		HIT_ALARM_SHADE_LESS,		///< ...its shade, white to black
		HIT_ALARM_SHADE_TRACK,
		HIT_ALARM_SHADE_MORE,
		HIT_ALARM_LINK,					///< ...the same colour as the other alarm
		HIT_SLIDE_DEFAULT,			///< (hud3) the bar's small button's colour: back to the theme's
		HIT_SLIDE_HUE_LESS,			///< ...its colour, round the rainbow
		HIT_SLIDE_HUE_TRACK,
		HIT_SLIDE_HUE_MORE,
		HIT_SLIDE_SHADE_LESS,		///< ...its shade, white to black
		HIT_SLIDE_SHADE_TRACK,
		HIT_SLIDE_SHADE_MORE,
		HIT_SLIDE_THEME,				///< ...the same colour as the theme
		HIT_SLIDE_BLINK,				///< ...blinking in its alarm's colour while the bar is down
		HIT_POPUPS,							///< (hud3) the Talking Head window pops up for talking heads and films
		HIT_SLIDE_WINDOW,				///< (hud3) the small button's own window
		HIT_GLASS_SETTINGS,			///< (2026-12-04) Frosted Glass: the main window's "Glass settings"
		HIT_COLOR_ALERTS,				///< ...its third colour box, the alarms' colour: picks the Minimap, whose window holds it
		HIT_GLASS_WIN_TITLE,		///< ...the Glass window, carried by its title
		HIT_GLASS_WIN_CLOSE,
		HIT_GLASS_DARK_LESS,		///< ...its Dark layer
		HIT_GLASS_DARK_TRACK,
		HIT_GLASS_DARK_MORE,
		HIT_GLASS_FROST_LESS,		///< ...and its Frost
		HIT_GLASS_FROST_TRACK,
		HIT_GLASS_FROST_MORE,
		HIT_GLASS_DARK_EDGE_LESS,		///< (2026-12-05 G10c) ...its Dark edge
		HIT_GLASS_DARK_EDGE_TRACK,
		HIT_GLASS_DARK_EDGE_MORE,
		HIT_GLASS_FROST_EDGE_LESS,	///< ...and its Frost edge
		HIT_GLASS_FROST_EDGE_TRACK,
		HIT_GLASS_FROST_EDGE_MORE,
		HIT_SOUND_SETTINGS,			///< Button Sounds: the main window's "Button sounds"
		HIT_SOUND_WIN_TITLE,		///< ...its window, carried by its title
		HIT_SOUND_WIN_CLOSE,
		HIT_SOUND_VOL_LESS,			///< ...its volume
		HIT_SOUND_VOL_TRACK,
		HIT_SOUND_VOL_MORE,
		HIT_SOUND_RESET,				///< ...Reset sounds
		HIT_PIECE_SOUND_PILL,		///< a bar's own window: its sound
		HIT_PIECE_SOUND_SWITCH,	///< ...and whether it sounds
		HIT_GLASS_COLOUR_NONE,				///< (2026-12-04 G4) a glass bar's own glass colour: back to none, the look's own
		HIT_GLASS_COLOUR_HUE_LESS,		///< ...its colour, round the rainbow
		HIT_GLASS_COLOUR_HUE_TRACK,
		HIT_GLASS_COLOUR_HUE_MORE,
		HIT_GLASS_COLOUR_SHADE_LESS,	///< ...its shade, white to black
		HIT_GLASS_COLOUR_SHADE_TRACK,
		HIT_GLASS_COLOUR_SHADE_MORE,
		HIT_POWER_SIZE_LESS,					///< (2026-12-05) the Command Bar's glass window: its power figures' size
		HIT_POWER_SIZE_TRACK,
		HIT_POWER_SIZE_MORE,
		HIT_POWER_BACKING_LESS,				///< ...and how opaque the backing under them is
		HIT_POWER_BACKING_TRACK,
		HIT_POWER_BACKING_MORE,
		HIT_SHOW_PIECE_FIRST,		///< a checkbox in the list, one per piece
		HIT_COUNT = HIT_SHOW_PIECE_FIRST + HUD_ELEMENT_COUNT,
		HIT_LOGO_FIRST = HIT_COUNT,							///< the logo menu: the folder's pictures
		HIT_LOGO_END = HIT_LOGO_FIRST + 64,
		HIT_TYPE_FIRST = HIT_LOGO_END,					///< (2026-12-04) a number or a colour's code a click types (theEditTypeSpots)
		HIT_TYPE_END = HIT_TYPE_FIRST + 64,
		HIT_STYLE_FIRST = HIT_TYPE_END,					///< the bar style's open list: Reforged's own, then the Frames folder's
		HIT_STYLE_END = HIT_STYLE_FIRST + 16,
		HIT_ASPECT_FIRST = HIT_STYLE_END,				///< the aspect ratio guide's open list: Off, then the ratios
		HIT_ASPECT_END = HIT_ASPECT_FIRST + 8,
		HIT_GLASS_LOOK_FIRST = HIT_ASPECT_END,				///< (2026-12-04) Frosted Glass: the main window's looks
		HIT_GLASS_LOOK_END = HIT_GLASS_LOOK_FIRST + 8,
		HIT_GLASS_WIN_LOOK_FIRST = HIT_GLASS_LOOK_END,	///< ...the Glass window's looks
		HIT_GLASS_WIN_LOOK_END = HIT_GLASS_WIN_LOOK_FIRST + 8,
		HIT_GLASS_BEND_FIRST = HIT_GLASS_WIN_LOOK_END,	///< ...and its Edge bending: Off, Normal, Strong
		HIT_GLASS_BEND_END = HIT_GLASS_BEND_FIRST + 4,
		HIT_SOUND_PILL_FIRST = HIT_GLASS_BEND_END,		///< Button Sounds' rows: the sound each part plays
		HIT_SOUND_PILL_END = HIT_SOUND_PILL_FIRST + 16,
		HIT_SOUND_SWITCH_FIRST = HIT_SOUND_PILL_END,	///< ...and whether it sounds
		HIT_SOUND_SWITCH_END = HIT_SOUND_SWITCH_FIRST + 16,
		HIT_PICK_ROW_FIRST = HIT_SOUND_SWITCH_END,		///< the sounds' list: a sound, picked and heard
		HIT_PICK_ROW_END = HIT_PICK_ROW_FIRST + 256,
		HIT_PICK_PLAY_FIRST = HIT_PICK_ROW_END,			///< ...its play button: only heard
		HIT_PICK_PLAY_END = HIT_PICK_PLAY_FIRST + 256,
		HIT_COUNT_FOR_FIRST = HIT_PICK_PLAY_END,		///< (2026-12-05 G11) the Superweapon Timers' "Count for" menu's choices
		HIT_COUNT_FOR_END = HIT_COUNT_FOR_FIRST + 256,	///< (2026-12-11 G17) the Timers menu's ticks: a line's six (EDIT_SW_TICKS)
		HIT_PQ_FIRST = HIT_COUNT_FOR_END,						///< (2026-12-05 G13) the Production Queue window's slides: each its
		HIT_PQ_END = HIT_PQ_FIRST + 3 * 5,					///< left arrow, its track and its right arrow (EDIT_PQ_SLIDES)
		HIT_SMALL_TICK_FIRST = HIT_PQ_END,					///< (2026-12-11 G21) the Small buttons menu's ticks, a line each
		HIT_SMALL_TICK_END = HIT_SMALL_TICK_FIRST + 16,
		HIT_SMALL_HEIGHT_FIRST = HIT_SMALL_TICK_END,	///< (2026-12-11 G22) a column's height: its up arrow, its track and
		HIT_SMALL_HEIGHT_END = HIT_SMALL_HEIGHT_FIRST + 3 * HUD_SMALL_SIDES,	///< its down arrow, the right column's first
		HIT_SMALL_TOGETHER = HIT_SMALL_HEIGHT_END,	///< ...and "Move both sides together"
		HIT_FONT_FIRST,													///< (2026-12-11 G23) the Font's open list: a family each
		HIT_FONT_END = HIT_FONT_FIRST + 16,
		HIT_PAIR_FIRST = HIT_FONT_END,								///< (G61) a pair of colours' block: EDIT_PAIR_HITS each
		HIT_PAIR_END = HIT_PAIR_FIRST + EDIT_PAIR_HITS * EDIT_PAIRS,
		HIT_GAUGE_FIRST = HIT_PAIR_END,							///< (G61) the gauge's rows: its left arrow or tick, its track, its right arrow
		HIT_GAUGE_END = HIT_GAUGE_FIRST + 3 * EDIT_GAUGE_ROWS,
		HIT_VOICE_FIRST = HIT_GAUGE_END,							///< (G67) the countdown voice menu: a voice each (EDIT_VOICE_ITEMS)
		HIT_VOICE_END = HIT_VOICE_FIRST + 32,
		HIT_SW_VOICE_NAME = HIT_VOICE_END,						///< (G67) the Superweapon Timers' voice name: a button, the voice menu
		HIT_GAUGE_VOICE_NAME,													///< (G67) the Strike Groups gauge's countdown voice name: the same
		HIT_GAUGE_PLAY																///< (G68) ...and its Preview's Play button, as the Superweapon Timers' window has
	};

	enum EditDrag { DRAG_NONE, DRAG_PIECE, DRAG_MAIN, DRAG_PIECE_WINDOW, DRAG_GRID, DRAG_SIZE, DRAG_DROP, DRAG_DROP_ALL, DRAG_SW_CELLS,
									DRAG_SW_COLUMNS, DRAG_SW_ROWS, DRAG_SW_PAD,		// (2026-12-04) the Superweapon Timers' grid
									DRAG_ALARM_HUE, DRAG_ALARM_SHADE, DRAG_SLIDE_HUE, DRAG_SLIDE_SHADE, DRAG_SLIDE_WINDOW,
									DRAG_SLIDE_BUTTON, DRAG_GLASS_WINDOW, DRAG_SOUND_WINDOW, DRAG_SOUND_VOLUME,
									DRAG_LOGO_OPACITY,		// (2026-12-04) the Selection Bar's logo's opacity
									DRAG_GLASS_DARK, DRAG_GLASS_FROST,
									DRAG_GLASS_DARK_EDGE, DRAG_GLASS_FROST_EDGE,		// (2026-12-05 G10c) the Glass window's edges
									DRAG_GLASS_COLOUR_HUE, DRAG_GLASS_COLOUR_SHADE,	// (G4) a glass bar's own glass colour's slides
									DRAG_POWER_SIZE, DRAG_POWER_BACKING,		// (2026-12-05) the Command Bar's power figures
									DRAG_PQ_SLIDE,		// (2026-12-05 G13) one of the Production Queue window's slides (theEditPqDrag)
									DRAG_SMALL_HEIGHT,		// (2026-12-11 G22) a small buttons column's height (theEditSmallDragSide)
									DRAG_PAIR_HUE, DRAG_PAIR_SHADE,		// (G61) a pair of colours' slides (theEditPairDrag)
									DRAG_GAUGE_SLIDE };		// (G61) one of the gauge window's slides (theEditGaugeDrag)

	/// (2026-12-11 G17) the Timers menu: All, a line for each group (not Other's: one row) and one for each row; on each
	/// the Show ticks for the enemies', the allies' and his own, and the Voice ticks the same
	enum { EDIT_SW_LINES = 1 + ( HUD_SW_GROUPS - 1 ) + HUD_SW_ROWS, EDIT_SW_TICKS = 2 * HUD_SW_SIDES };
	enum { EDIT_SW_LINE_ALL = 0, EDIT_SW_LINE_GROUP, EDIT_SW_LINE_ROW };
	/// (2026-12-11 G21) the Small buttons menu: All, the right side and its four, the left side and its four
	enum { EDIT_SMALL_LINES = 1 + 2 + HUD_SMALL_BUTTONS };
	enum { TUTORIAL_STEPS = 5, EDIT_LIST_ROWS = 16, EDIT_LOGO_ITEMS = 64, EDIT_STYLE_ITEMS = 16, EDIT_ASPECT_ITEMS = 6,
			 EDIT_PICK_ROWS = 9 };		///< the sounds' list: rows in sight, the wheel goes through the rest
	/// (G67) the countdown voice menu: the voices it lists at most (HIT_VOICE_FIRST's 32), and whose countdown it is open for
	enum { EDIT_VOICE_ITEMS = 32 };
	enum { EDIT_VOICE_FOR_NONE = 0, EDIT_VOICE_FOR_SUPERWEAPONS, EDIT_VOICE_FOR_STRIKE };

	/// the aspect ratio guide: the frame a recording of that shape would show of this screen
	/// (a YouTube video of a 32:9 game is 16:9 or 21:9), for the player to keep his bars inside.  Only drawn in
	/// Edit Mode; nothing is cropped or changed.  21:9 is the video format's 64:27 (2560x1080, 3840x1620)
	struct EditAspect
	{
		const WideChar *name;
		Real ratio;							///< width over height, 0: off
	};
	const EditAspect theEditAspects[ EDIT_ASPECT_ITEMS ] =
	{
		{ u"Off", 0.0f },
		{ u"4:3", 4.0f / 3.0f },
		{ u"16:10", 16.0f / 10.0f },
		{ u"16:9", 16.0f / 9.0f },
		{ u"21:9", 64.0f / 27.0f },
		{ u"32:9", 32.0f / 9.0f },
	};

	/// the Generals menus' dark glass and steel, WoW's gold for what is read at a glance, and its blue
	/// and yellow washes over the HUD
	struct EditPalette
	{
		Color window, windowTitle, rim, rimDark, text, textDim, gold, field, fieldRim, fieldFill;
		Color button, buttonHi, buttonDown, buttonRim, buttonOff, buttonOffRim, lime, close, closeHi;
		Color grid, gridMiddle, snap, piece, pieceHi, pieceRim, picked, pickedRim, tipRim, tip, tipLow, shadow, aspect;
		EditPalette( void )
		{
			window = GameMakeColor( 8, 12, 18, 236 );
			windowTitle = GameMakeColor( 24, 34, 48, 242 );
			rim = GameMakeColor( 104, 128, 154, 255 );
			rimDark = GameMakeColor( 24, 32, 44, 255 );
			text = GameMakeColor( 236, 240, 244, 255 );
			textDim = GameMakeColor( 120, 126, 134, 255 );
			gold = GameMakeColor( 255, 204, 51, 255 );
			field = GameMakeColor( 14, 20, 28, 255 );
			fieldRim = GameMakeColor( 96, 116, 138, 255 );
			fieldFill = GameMakeColor( 58, 92, 128, 255 );
			button = GameMakeColor( 30, 52, 80, 245 );
			buttonHi = GameMakeColor( 46, 80, 120, 250 );
			buttonDown = GameMakeColor( 18, 32, 52, 250 );
			buttonRim = GameMakeColor( 132, 162, 196, 255 );
			buttonOff = GameMakeColor( 36, 38, 42, 235 );
			buttonOffRim = GameMakeColor( 74, 78, 84, 255 );
			lime = GameMakeColor( 186, 255, 12, 255 );		// the Generals menus' own hover
			close = GameMakeColor( 128, 22, 16, 250 );
			closeHi = GameMakeColor( 176, 36, 24, 250 );
			grid = GameMakeColor( 255, 255, 255, 44 );
			gridMiddle = GameMakeColor( 176, 72, 236, 225 );
			snap = GameMakeColor( 255, 210, 0, 235 );
			piece = GameMakeColor( 92, 178, 232, 68 );
			pieceHi = GameMakeColor( 112, 198, 252, 112 );
			pieceRim = GameMakeColor( 132, 208, 255, 225 );
			picked = GameMakeColor( 255, 206, 40, 80 );
			pickedRim = GameMakeColor( 255, 220, 50, 255 );
			tipRim = GameMakeColor( 255, 196, 0, 255 );
			tip = GameMakeColor( 12, 12, 8, 246 );
			tipLow = GameMakeColor( 64, 50, 6, 246 );
			shadow = GameMakeColor( 0, 0, 0, 220 );
			aspect = GameMakeColor( 255, 138, 24, 240 );		// apart from the grid's purple middle and the snap's gold
		}
	};

	/// one checkbox in the window's list: the piece it shows, its box, and the row a click takes
	struct EditListRow
	{
		Int piece;
		IRegion2D check;
		IRegion2D hit;
	};

	/// where everything in the windows is this frame; measured the same way for drawing and clicking
	struct EditLayout
	{
		Real u;									///< pixels to a 1080-line unit
		Int W, H;
		IRegion2D main, title, close, info;
		ICoord2D layoutLabel;
		IRegion2D layoutBox, layoutItem[ 2 ], noTutorials;
		IRegion2D showGrid, gridLess, gridTrack, gridMore;
		ICoord2D gridValue;
		IRegion2D snap, advanced;
		ICoord2D aspectLabel;		///< the aspect ratio guide, under Show Grid
		IRegion2D aspectBox;
		IRegion2D aspectItem[ EDIT_ASPECT_ITEMS ];
		ICoord2D styleLabel;		///< the bar's style (2026-12-01): a dropdown of the bars by name
		IRegion2D styleBox;
		ICoord2D colorLabel;		///< "Colours:" and its two boxes, each stepping on a click
		IRegion2D colorProfile, colorTheme;
		Bool alarmRows;					///< the minimap's attack alarm / the selection bar's promotion alarm
		Int alarm;
		ICoord2D alarmLabel, alarmHueLabel, alarmShadeLabel, alarmOwnText;
		IRegion2D alarmPreview, alarmDefault, alarmHueLess, alarmHueTrack, alarmHueMore, alarmShadeLess, alarmShadeTrack, alarmShadeMore, alarmLink;
		Bool slideRows;					///< (hud3) the bar's small button's own colour, or the theme's (square buttons)
		Int slide;							///< ...its button (HudSlideButton_ofElement), -1 none
		ICoord2D slideLabel, slideOwnText, slideHueLabel, slideShadeLabel;
		IRegion2D slidePreview, slideDefault, slideHueLess, slideHueTrack, slideHueMore, slideShadeLess, slideShadeTrack, slideShadeMore, slideTheme;
		Bool slideBlinkRow;			///< ...the minimap's and selection bar's: blinking in its alarm's colour while down
		IRegion2D slideBlink;
		Bool popupsRow;					///< ...the Talking Head window's: popping up for talking heads and films
		IRegion2D popups;
		Int styleItems;
		IRegion2D styleItem[ EDIT_STYLE_ITEMS ];
		ICoord2D fontLabel;												///< (2026-12-11 G23) the HUD's font: its dropdown and its list
		IRegion2D fontBox;
		Int fontItems;
		IRegion2D fontItem[ 16 ];
		IRegion2D fontList;
		Bool list;
		IRegion2D listBox;
		Int headers;
		ICoord2D headerAt[ 2 ];
		const WideChar *headerText[ 2 ];
		Int rows;
		EditListRow row[ EDIT_LIST_ROWS ];
		IRegion2D collapse;
		IRegion2D revertAll, save;
		Bool piece;							///< a piece is picked and on screen: its window is up
		IRegion2D pieceWin, pieceTitle, pieceClose;
		ICoord2D sizeLabel;
		IRegion2D sizeLess, sizeTrack, sizeMore;
		ICoord2D sizeValue;
		Bool hideArtRow;
		IRegion2D hideArt, pieceRevert, pieceReset;
		Bool moneyRow;					///< the Command Bar's window: its "Money Per Minute" checkbox
		IRegion2D moneyPerMinute;
		Bool showRow;						///< (2026-12-05 G12) the clocks' windows: "Show while playing"
		IRegion2D showWhilePlaying;
		Bool pqRows;						///< (2026-12-05 G13) the Production Queue's window: Per Row, Rows, Padding, Number size;
														///< (G14) and the 3D cards' size over the buildings
		ICoord2D pqLabel[ 5 ], pqValue[ 5 ];
		IRegion2D pqLess[ 5 ], pqTrack[ 5 ], pqMore[ 5 ];
		Bool dropRow;						///< the three bar pieces' windows: "Slide Down"
		ICoord2D dropLabel, dropValue;
		IRegion2D dropLess, dropTrack, dropMore;
		Bool dropAllRow;				///< ...and the Selection Bar's: "Big Button" (all three)
		ICoord2D dropAllLabel, dropAllValue;
		IRegion2D dropAllLess, dropAllTrack, dropAllMore;
		Bool swRows;						///< the Superweapon Timers' window: "Timers" and "Countdown"
		ICoord2D swCellsLabel, swCellsValue, swCountLabel, swCountValue;
		IRegion2D swCellsLess, swCellsTrack, swCellsMore, swCountLess, swCountMore;
		ICoord2D swColsLabel, swColsValue, swRowsLabel, swRowsValue, swPadLabel, swPadValue;	///< (2026-12-04) "Per Row", "Rows", "Padding"
		IRegion2D swColsLess, swColsTrack, swColsMore, swRowsLess, swRowsTrack, swRowsMore, swPadLess, swPadTrack, swPadMore;
		ICoord2D swVoiceLabel, swVoiceValue;	///< (2026-12-05 G11) the countdown's "Voice": Corsica, Kolt
		IRegion2D swVoiceLess, swVoiceMore;
		IRegion2D swVoiceName;								///< (G67) the voice's name between them: a button, the voice menu beside the window
		ICoord2D swPlayLabel, swPlayValue;		///< ...its "Preview": the Play button, the playhead's track, the number being said
		IRegion2D swPlay, swPlayTrack;
		ICoord2D swForLabel;									///< ...and "Count for": its button, and the menu it opens beside the window
		IRegion2D swForButton;
		Bool countForMenu;
		IRegion2D countForMenuWin, countForMenuTitle;
		Bool smallRow;													///< (2026-12-11 G21) the Command Bar's "Small buttons": its button,
		ICoord2D smallLabel;
		IRegion2D smallButton;
		Bool smallMenu;													///< ...and the menu it opens beside the window: a line each, its tick
		IRegion2D smallMenuWin, smallMenuTitle;
		Int smallLines;
		Int smallLineKind[ EDIT_SMALL_LINES ], smallLineIndex[ EDIT_SMALL_LINES ];
		ICoord2D smallLineName[ EDIT_SMALL_LINES ], smallHead;
		IRegion2D smallTick[ EDIT_SMALL_LINES ];
		ICoord2D smallHeightHead;										///< (2026-12-11 G22) its Height column: the heading,
		IRegion2D smallHeightCol;										///< ...the column's own strip down the menu,
		ICoord2D smallHeightValue[ HUD_SMALL_SIDES ];	///< ...each column's height in words on its side's line,
		IRegion2D smallHeightUp[ HUD_SMALL_SIDES ], smallHeightTrack[ HUD_SMALL_SIDES ], smallHeightDown[ HUD_SMALL_SIDES ];
		IRegion2D smallTogetherTick;								///< ...and "Move both sides together"
		ICoord2D smallTogetherName;
		Int swLines;													///< (2026-12-11 G17) the Timers menu: its lines (editSwLines),
		Int swLineKind[ EDIT_SW_LINES ], swLineIndex[ EDIT_SW_LINES ];
		ICoord2D swLineName[ EDIT_SW_LINES ];			///< ...each one's name,
		IRegion2D swTick[ EDIT_SW_LINES ][ EDIT_SW_TICKS ];	///< ...its ticks: Show then Voice, each enemy, ally, own
		ICoord2D swHead[ EDIT_SW_TICKS ], swHeadGroup[ 2 ];	///< ...the columns' heads, and Show's and Voice's over them
		Bool logoRow;						///< the Selection Bar's window: its "Selection Bar Logo" button
		IRegion2D logoButton;
		ICoord2D logoOpacityLabel, logoOpacityValue;	///< (2026-12-04) ...and the logo's opacity under it
		IRegion2D logoOpacityLess, logoOpacityTrack, logoOpacityMore;
		ICoord2D alarmCodeLabel, slideCodeLabel;			///< (2026-12-04) the alarm's and the small button's colour codes
		IRegion2D alarmCode, slideCode;
		Bool logoMenu;					///< ...and the menu it opens
		IRegion2D logoMenuWin, logoMenuTitle;
		Int logoItems;
		IRegion2D logoItem[ EDIT_LOGO_ITEMS ];
		Bool voiceMenu;												///< (G67) the countdown voice menu, beside the window whose countdown it voices:
		IRegion2D voiceMenuWin, voiceMenuTitle;		///< ...Thematic on its own line, what it means under it, then every voice by name
		Int voiceItems;
		IRegion2D voiceItem[ EDIT_VOICE_ITEMS ];
		ICoord2D voiceNote[ 2 ];
		Bool confirm;
		IRegion2D confirmWin, confirmButton[ 3 ];
		Bool tip;
		IRegion2D tipWin, tipButton;
		Int tipSide;						///< the arrow's side: -1 left, +1 right, 0 none
		ICoord2D tipPoint;			///< where the arrow's point touches
		Int tipTextWidth;
		Bool tipTargeted;				///< (2026-12-05 G15) the small button the tip is about, ringed while it is up
		IRegion2D tipTarget;
		// (2026-12-04) Frosted Glass: Edit Mode in the bar's glass while the bar wears it
		Bool glass;							///< drawn in the glass
		Int look;								///< ...of this look
		IRegion2D layoutList, aspectList, styleList;	///< the open lists' glass
		ICoord2D glassLabel;
		IRegion2D glassSwatch[ GLASS_LOOKS ];			///< the looks, round
		IRegion2D glassSettings;								///< "Glass settings": the Glass window
		IRegion2D colorAlerts;									///< the colours' third box: the alarms'
		Int sections;
		IRegion2D sectionBox[ 2 ];							///< the list's groups, each in its own well
		Bool glassWin;											///< the Glass window is up
		IRegion2D glassWinRect, glassWinTitle, glassWinClose;
		ICoord2D glassWinLookLabel, glassWinBendLabel, glassWinNote;
		IRegion2D glassWinLook[ GLASS_LOOKS ];
		IRegion2D glassWinBendBox;
		IRegion2D glassWinBend[ GLASS_BENDINGS ];
		IRegion2D glassDarkLess, glassDarkTrack, glassDarkMore;			///< the Dark layer's slider
		IRegion2D glassFrostLess, glassFrostTrack, glassFrostMore;	///< ...and the Frost's
		ICoord2D glassDarkLabel, glassDarkValue, glassFrostLabel, glassFrostValue, glassWinNote2;
		IRegion2D glassDarkEdgeLess, glassDarkEdgeTrack, glassDarkEdgeMore;		///< (2026-12-05 G10c) the Dark edge's slider
		IRegion2D glassFrostEdgeLess, glassFrostEdgeTrack, glassFrostEdgeMore;	///< ...and the Frost edge's
		ICoord2D glassDarkEdgeLabel, glassDarkEdgeValue, glassFrostEdgeLabel, glassFrostEdgeValue;
		// Button Sounds: the main window's row, its window, a bar's window's row, the sounds' list
		ICoord2D soundsLabel, soundsSummary;
		IRegion2D soundSettings;
		Bool soundWin;
		IRegion2D soundWinRect, soundWinTitle, soundWinClose;
		ICoord2D soundVolLabel, soundVolValue;
		IRegion2D soundVolLess, soundVolTrack, soundVolMore;
		IRegion2D soundGroup[ 2 ];
		ICoord2D soundGroupHeader[ 2 ];
		ICoord2D soundName[ GLASS_SLOTS ];
		IRegion2D soundPill[ GLASS_SLOTS ], soundSwitch[ GLASS_SLOTS ];
		IRegion2D soundReset;
		Bool pieceSoundRow;
		Int pieceSoundSlot;
		ICoord2D pieceSoundLabel;
		IRegion2D pieceSoundPill, pieceSoundSwitch;
		// (2026-12-04 G4) a glass bar's own glass colour, as the small button's colour is picked: its block (its
		// name, whose colour, a piece of the glass in it, None) and its two colour slides
		Bool glassColourRows;
		ICoord2D glassColourLabel, glassColourOwnText, glassColourHueLabel, glassColourShadeLabel;
		IRegion2D glassColourPreview, glassColourNone, glassColourHueLess, glassColourHueTrack, glassColourHueMore;
		IRegion2D glassColourShadeLess, glassColourShadeTrack, glassColourShadeMore;
		ICoord2D glassColourCodeLabel;									///< (2026-12-04 G4) ...and its colour's code
		IRegion2D glassColourCode;
		// (G61) a pair of colours' block (EDIT_PAIR_*): its name and whose colours under it, its well with the two swatches,
		// Default, the picked one's colour and shade slides and its code
		Bool pairRows[ EDIT_PAIRS ];
		ICoord2D pairLabel[ EDIT_PAIRS ], pairOwnText[ EDIT_PAIRS ], pairHueLabel[ EDIT_PAIRS ], pairShadeLabel[ EDIT_PAIRS ];
		ICoord2D pairCodeLabel[ EDIT_PAIRS ];
		IRegion2D pairPreview[ EDIT_PAIRS ], pairDefault[ EDIT_PAIRS ], pairSwatch[ EDIT_PAIRS ][ 2 ];
		IRegion2D pairHueLess[ EDIT_PAIRS ], pairHueTrack[ EDIT_PAIRS ], pairHueMore[ EDIT_PAIRS ];
		IRegion2D pairShadeLess[ EDIT_PAIRS ], pairShadeTrack[ EDIT_PAIRS ], pairShadeMore[ EDIT_PAIRS ], pairCode[ EDIT_PAIRS ];
		// (G61) the Strike Groups gauge's rows (EditGaugeRow): a choice's arrows and its word between them, a slide's arrows,
		// track and percent, a tick's box (gaugeLess) with its words beside it
		Bool gaugeRows;
		Bool gaugeShown[ EDIT_GAUGE_ROWS ];
		Bool gaugeVoice;											///< (G69) the gauge's countdown voice is among them (the Promotions window has no such row)
		ICoord2D gaugeLabel[ EDIT_GAUGE_ROWS ], gaugeValue[ EDIT_GAUGE_ROWS ];
		IRegion2D gaugeVoiceName;							///< (G67) the countdown voice's name between its arrows: the same button
		ICoord2D gaugePlayLabel, gaugePlayValue;	///< (G68) its Preview under the voice: the Play button, the playhead's track,
		IRegion2D gaugePlay, gaugePlayTrack;			///< ...and the number being said
		IRegion2D gaugeLess[ EDIT_GAUGE_ROWS ], gaugeTrack[ EDIT_GAUGE_ROWS ], gaugeMore[ EDIT_GAUGE_ROWS ];
		Bool powerRows;						///< (2026-12-05) the Command Bar's glass window: "Power figures" and "Figures backing"
		ICoord2D powerSizeLabel, powerSizeValue, powerBackingLabel, powerBackingValue;
		IRegion2D powerSizeLess, powerSizeTrack, powerSizeMore, powerBackingLess, powerBackingTrack, powerBackingMore;
		Bool pick;								///< the sounds' list is open
		Int pickSlot, pickRows, pickFirst, pickCount;
		IRegion2D pickRect, pickAnchor, pickBar;
		IRegion2D pickRow[ EDIT_PICK_ROWS ], pickPlay[ EDIT_PICK_ROWS ];
		ICoord2D pickFolder, pickHint;
		Int pickTextWidth;
	};

	struct EditText
	{
		GameFont *font;
		Int wrap;
		UnicodeString text;
		DisplayString *string;
	};

	/// the pieces only on screen some of the time: the list's first page, boxes shown while ticked
	const Int theEditBasicPieces[] =
	{
		HUD_ELEMENT_SUPERWEAPONS, HUD_ELEMENT_PRODUCTION_QUEUE, HUD_ELEMENT_EVENT_TIMERS, HUD_ELEMENT_COORDINATED_STRIKE,
		HUD_ELEMENT_TALKING_HEAD,		// ticked: the window is on (saved with the layout), not just its box
		HUD_ELEMENT_CHALLENGE_TIMERS, HUD_ELEMENT_CHALLENGE_TIMERS_NEXT
	};

	/// Advanced Options: every piece, by kind
	struct EditSection
	{
		const WideChar *title;
		Int count;
		Int pieces[ 10 ];
	};
	const EditSection theEditSections[ 2 ] =
	{
		{ u"Bars", 6, { HUD_ELEMENT_MINIMAP, HUD_ELEMENT_COMMAND_BAR, HUD_ELEMENT_SELECTION_BAR, HUD_ELEMENT_GENERAL_POWERS,
										HUD_ELEMENT_TALKING_HEAD,
										HUD_ELEMENT_PROMOTIONS } },		// (2026-12-05) the General's Promotions window: up all through Edit Mode
		{ u"Timers and Alerts", 10, { HUD_ELEMENT_SUPERWEAPONS, HUD_ELEMENT_PRODUCTION_QUEUE, HUD_ELEMENT_EVENT_TIMERS,
																 HUD_ELEMENT_COORDINATED_STRIKE, HUD_ELEMENT_STRIKE_GROUPS,		// (G61)
																 HUD_ELEMENT_MISSION_TIMERS, HUD_ELEMENT_MATCH_TIMER,
																 HUD_ELEMENT_DATE_TIME, HUD_ELEMENT_CHALLENGE_TIMERS, HUD_ELEMENT_CHALLENGE_TIMERS_NEXT } },
	};

	const WideChar *const theEditTutorialText[ TUTORIAL_STEPS ] =
	{
		u"Choose the game's own layout or your Custom one with this dropdown. Tick \"Don't show tutorials\" to skip these tips.",
		u"Use the checkboxes to show HUD pieces that are not normally on the screen, so you can place them.",
		u"Use Advanced Options to see every piece of the HUD you can move.",
		// (2026-12-05 G15) the tutorial shows what a small button is for: the tip stands
		// beside one of the small buttons (editTutorialButton), its piece's name in the words
		// (editTutorialText); these are the words when no small button is on the screen, and the step is passed over then
		u"This small button hides and shows its window.",
		u"Click on any highlighted piece of the HUD to get started.",
	};
	enum { TUTORIAL_BUTTON_STEP = 3 };		///< (2026-12-05 G15) the step about the small buttons
}

static EditPalette *theEditColors = NULL;
static GameWindow *theEditWindow = NULL;
static Bool theEditCloseWanted = FALSE;
static Bool theEditCloseSaves = FALSE;			///< ...and keeps what was changed; otherwise reverts it
static Int theEditScreenW = 0, theEditScreenH = 0;
static Int theEditSelected = -1;
static Int theEditDrag = DRAG_NONE;
static Int theEditPressed = HIT_NONE;
static ICoord2D theEditGrabMouse;
static IRegion2D theEditGrabRect;
static HudPlacement theEditGrabPlace;
static ICoord2D theEditMainShift;				///< how far the player has dragged the main window from its place
static ICoord2D theEditPieceShift;			///< ...and the piece's window from where it was placed
static Int theEditPieceWinFor = -1;			///< the piece its window was placed beside, -1: to be placed afresh
/// (hud3e) a small button taken up in Edit Mode: dragged, it slides along its edge; let go where it was
/// pressed, its window opens
static Int theEditSlideDragWhich = -1;
static Bool theEditSlideDragMoved = FALSE;
static ICoord2D theEditPieceWinAt;			///< where it was placed: it stays there while its piece is sized or moved
static ICoord2D theEditGrabShift;
static Bool theEditLayoutOpen = FALSE;
static Bool theEditLogoMenuOpen = FALSE;		///< the Selection Bar's logo menu is up
static Int theEditVoiceMenuFor = EDIT_VOICE_FOR_NONE;	///< (G67) the countdown voice menu is up, for this window's countdown
static Bool theEditCountForMenuOpen = FALSE;	///< (2026-12-05 G11) the Superweapon Timers' "Count for" menu is up;
																						///< (G17) its Timers menu

/// (2026-12-11 G17) the Timers menu's lines in order: All, then each group's line and its rows (Other's one row
/// alone, last); the number of them
static Int editSwLines( Int *kind, Int *index )
{
	Int n = 0;
	kind[ n ] = EDIT_SW_LINE_ALL;
	index[ n++ ] = -1;
	for( Int group = 0; group < HUD_SW_GROUPS; group++ )
	{
		if( group != HUD_SW_GROUP_OTHER )
		{
			kind[ n ] = EDIT_SW_LINE_GROUP;
			index[ n++ ] = group;
		}
		for( Int row = 0; row < HUD_SW_ROWS; row++ )
			if( HudSuperweapons_rowGroup( row ) == group && n < EDIT_SW_LINES )
			{
				kind[ n ] = EDIT_SW_LINE_ROW;
				index[ n++ ] = row;
			}
	}
	return n;
}

static UnicodeString editSwLineName( Int kind, Int index )
{
	if( kind == EDIT_SW_LINE_ALL )
		return UnicodeString( u"All superweapons" );
	return UnicodeString( kind == EDIT_SW_LINE_GROUP ? HudSuperweapons_groupName( index ) : HudSuperweapons_rowName( index ) );
}

/// a line's tick in its column (Show: 0 enemy, 1 ally, 2 own; Voice: 3 to 5 the same): 0 off, 2 on, 1 a group's or All's with
/// some of its rows on and some off
static Int editSwTickState( Int kind, Int index, Int col )
{
	Int on = 0, all = 0;
	for( Int row = 0; row < HUD_SW_ROWS; row++ )
	{
		if( ( kind == EDIT_SW_LINE_ROW && row != index ) || ( kind == EDIT_SW_LINE_GROUP && HudSuperweapons_rowGroup( row ) != index ) )
			continue;
		all++;
		if( HudSuperweapons_tick( row, col % HUD_SW_SIDES, col >= HUD_SW_SIDES ) )
			on++;
	}
	return on == 0 ? 0 : ( on == all ? 2 : 1 );
}

/// a click on a line's tick: a row's turns, a group's and All's turn every row under them on - or off, when all were on
static void editSwTickClick( Int kind, Int index, Int col )
{
	const Bool on = editSwTickState( kind, index, col ) != 2;
	for( Int row = 0; row < HUD_SW_ROWS; row++ )
	{
		if( ( kind == EDIT_SW_LINE_ROW && row != index ) || ( kind == EDIT_SW_LINE_GROUP && HudSuperweapons_rowGroup( row ) != index ) )
			continue;
		HudSuperweapons_setTick( row, col % HUD_SW_SIDES, col >= HUD_SW_SIDES, on );
	}
}

/// the Timers button's word: All while every tick is on, as it always was, Custom else
static const WideChar *editSwSummary( void )
{
	return HudSuperweapons_allTicked() ? u"All" : u"Custom";
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11 G21) the player says which of the small buttons are not
	* shown, all with one option or each by itself, in a small panel of
	* its own.  The Command Bar's window has a "Small buttons" button; its
	* menu has a tick under "Don't show" on each line: All, each side and each button. */
//-------------------------------------------------------------------------------------------------
static Bool theEditSmallMenuOpen = FALSE;
enum { EDIT_SMALL_SIDE_RIGHT = 0, EDIT_SMALL_SIDE_LEFT = 1 };

/// a button's side: the right column's (Rewind and the three idle buttons) or the left's
static Int editSmallSide( Int button )
{
	return button <= HUD_SMALL_IDLE_AIRCRAFT ? EDIT_SMALL_SIDE_RIGHT : EDIT_SMALL_SIDE_LEFT;
}

/// the menu's lines in order: All, the right side and its buttons, the left side and its buttons
static Int editSmallLines( Int *kind, Int *index )
{
	Int n = 0;
	kind[ n ] = EDIT_SW_LINE_ALL;
	index[ n++ ] = -1;
	for( Int side = 0; side < 2; side++ )
	{
		kind[ n ] = EDIT_SW_LINE_GROUP;
		index[ n++ ] = side;
		for( Int b = 0; b < HUD_SMALL_BUTTONS && n < EDIT_SMALL_LINES; b++ )
			if( editSmallSide( b ) == side )
			{
				kind[ n ] = EDIT_SW_LINE_ROW;
				index[ n++ ] = b;
			}
	}
	return n;
}

static UnicodeString editSmallLineName( Int kind, Int index )
{
	static const WideChar *const names[ HUD_SMALL_BUTTONS ] =
		{ u"Rewind", u"Idle infantry", u"Idle vehicles", u"Idle aircraft", u"Options", u"Idle workers", u"Beacon", u"Chat" };
	if( kind == EDIT_SW_LINE_ALL )
		return UnicodeString( u"All small buttons" );
	if( kind == EDIT_SW_LINE_GROUP )
		return UnicodeString( index == EDIT_SMALL_SIDE_RIGHT ? u"Right side" : u"Left side" );
	return UnicodeString( index >= 0 && index < HUD_SMALL_BUTTONS ? names[ index ] : u"" );
}

/// a line's "Don't show" tick: 0 off (shown), 2 on (kept off the bar), 1 a side's or All's with some of its buttons kept off
static Int editSmallTickState( Int kind, Int index )
{
	Int off = 0, all = 0;
	for( Int b = 0; b < HUD_SMALL_BUTTONS; b++ )
	{
		if( ( kind == EDIT_SW_LINE_ROW && b != index ) || ( kind == EDIT_SW_LINE_GROUP && editSmallSide( b ) != index ) )
			continue;
		all++;
		if( HudSmall_hidden( b ) )
			off++;
	}
	return off == 0 ? 0 : ( off == all ? 2 : 1 );
}

/// a click on a line's tick: a button's turns; a side's and All's keep every button under them off the bar - or give them
/// all back, when all were off
static void editSmallTickClick( Int kind, Int index )
{
	const Bool hide = editSmallTickState( kind, index ) != 2;
	for( Int b = 0; b < HUD_SMALL_BUTTONS; b++ )
	{
		if( ( kind == EDIT_SW_LINE_ROW && b != index ) || ( kind == EDIT_SW_LINE_GROUP && editSmallSide( b ) != index ) )
			continue;
		HudSmall_setHidden( b, hide );
	}
}

static Int theEditSmallDragSide = 0;		///< (2026-12-11 G22) the column a DRAG_SMALL_HEIGHT moves

/// (G22) where a column's slide puts its height for the pointer at y: the top of the track the most, the bottom none
static Real editSmallHeightAlong( const IRegion2D &track, Int y )
{
	const Int h = track.hi.y - track.lo.y;
	if( h <= 0 )
		return 0.0f;
	const Real t = (Real)( track.hi.y - y ) / h;
	return t < 0.0f ? 0.0f : ( t > 1.0f ? 1.0f : t );
}

/// (G22) a column's height from its slide's track, the pointer at y (both columns while together)
static void editSmallHeightFromTrack( const EditLayout &g, Int side, Int y )
{
	if( side < 0 || side >= HUD_SMALL_SIDES )
		return;
	HudSmall_setHeight( side, REAL_TO_INT_FLOOR( editSmallHeightAlong( g.smallHeightTrack[ side ], y ) * HudSmall_heightMax( side ) + 0.5f ) );
}

/// (G22) a column's height in words: its share of its room, "-" where it has none
static UnicodeString editSmallHeightWords( Int side )
{
	UnicodeString words;
	const Int most = HudSmall_heightMax( side );
	if( most <= 0 )
		words = UnicodeString( u"-" );
	else
		words.format( u"%d%%", REAL_TO_INT_FLOOR( HudSmall_height( side ) * 100.0f / most + 0.5f ) );
	return words;
}

/// (G22) where a column's slide's knob stands on its track
static Int editSmallHeightKnobY( const EditLayout &g, Int side )
{
	const IRegion2D &t = g.smallHeightTrack[ side ];
	const Int most = HudSmall_heightMax( side );
	const Real f = most > 0 ? (Real)HudSmall_height( side ) / most : 0.0f;
	return t.hi.y - REAL_TO_INT_FLOOR( ( t.hi.y - t.lo.y ) * f + 0.5f );
}

/// the button's word: All shown, None shown, or Custom
static const WideChar *editSmallSummary( void )
{
	const Int state = editSmallTickState( EDIT_SW_LINE_ALL, -1 );
	return state == 0 ? u"All shown" : ( state == 2 ? u"None shown" : u"Custom" );
}
static Bool theEditStyleOpen = FALSE;				///< the bar style's list is open
static Bool theEditFontOpen = FALSE;				///< (2026-12-11 G23) the Font's list is open
static Bool theEditAspectOpen = FALSE;			///< the aspect ratio guide's list is open
static Bool theEditGlassWinOpen = FALSE;		///< (2026-12-04) Frosted Glass: the Glass window is up
static ICoord2D theEditGlassWinShift = { 0, 0 };	///< ...dragged by its title from where it was placed
static Int theEditHoverSoundWas = -1;			///< ...what the pointer was last on, for the deep bubble on coming onto one
static Bool theEditSoundWinOpen = FALSE;		///< Button Sounds: its window is up
static ICoord2D theEditSoundWinShift = { 0, 0 };	///< ...dragged by its title from where it was placed
static Int theEditPickSlot = -1;					///< the sounds' list is open for this part, -1 none
static Bool theEditPickFromPiece = FALSE;		///< ...hanging from a bar's own window's sound (else Button Sounds' row)
static Int theEditPickScroll = 0;					///< ...its first row
static ICoord2D theEditTestHover = { -1, -1 };	///< (test) where the pointer is taken to be, for hover pictures
static Bool theEditTesting = FALSE;					///< (test) the unattended pictures: the window's own choices are not written
static Bool theEditConfirm = FALSE;
static Int theEditTutorial = -1;					///< the tutorial's step on screen, -1 for none
/// (2026-12-05 G15) the pieces lit up
/// from the tutorial's last step until
/// a press, or the pointer on the
/// main window or a piece
static Bool theEditPiecesLit = FALSE;
static Bool theEditLitPointerOut = FALSE;	///< ...the pointer was off the window and the pieces since: going back on puts the light out
static Bool theEditSnappedX = FALSE, theEditSnappedY = FALSE;
static Int theEditSnapLineX = 0, theEditSnapLineY = 0;
static std::vector< EditText > theEditTexts;
static DisplayStringManager *theEditTextOwner = NULL;
/// an alarm's colour has been touched in its window: it blinks on the bar until that window is left
static Bool theEditAlarmTouched[ HUD_ALARMS ] = { FALSE, FALSE };
static Int theEditAlarmTouchedFor = -1;
static void editAlarmTouched( Int alarm )
{
	if( alarm < 0 || alarm >= HUD_ALARMS )
		return;
	theEditAlarmTouched[ alarm ] = TRUE;
	theEditAlarmTouchedFor = theEditSelected;
}
static void editAlarmPreviews( void )
{
	if( theEditWindow == NULL || theEditSelected != theEditAlarmTouchedFor )
		theEditAlarmTouched[ HUD_ALARM_ATTACK ] = theEditAlarmTouched[ HUD_ALARM_PROMOTION ] = FALSE;
	const Bool any = theEditAlarmTouched[ HUD_ALARM_ATTACK ] || theEditAlarmTouched[ HUD_ALARM_PROMOTION ];
	const Bool linked = any && HudAlarm_linked();
	HudAlarm_setPreview( HUD_ALARM_ATTACK, theEditAlarmTouched[ HUD_ALARM_ATTACK ] || linked );
	HudAlarm_setPreview( HUD_ALARM_PROMOTION, theEditAlarmTouched[ HUD_ALARM_PROMOTION ] || linked );
}

// the window's own choices, written to HudLayout.ini as they are made, saved or not
static Bool theEditPrefsRead = FALSE;
static Bool theEditNoTutorials = FALSE;
static Bool theEditAdvanced = FALSE;
static Bool theEditCollapsed = FALSE;
static Bool theEditShowPiece[ HUD_ELEMENT_COUNT ];
static Int theEditAspect = 0;								///< theEditAspects' entry shown, 0: off

static void editReadPreferences( void )
{
	if( theEditPrefsRead )
		return;
	theEditPrefsRead = TRUE;
	theEditNoTutorials = HudLayout_readPreference( "EditNoTutorials", FALSE );
	theEditAdvanced = HudLayout_readPreference( "EditAdvancedOptions", FALSE );
	theEditCollapsed = HudLayout_readPreference( "EditCollapsed", FALSE );
	theEditAspect = 0;
	const AsciiString aspect = HudLayout_readPreferenceText( "EditAspectGuide", "Off" );
	for( Int i = 0; i < EDIT_ASPECT_ITEMS; i++ )
	{
		AsciiString name;
		name.translate( UnicodeString( theEditAspects[ i ].name ) );
		if( name.compareNoCase( aspect ) == 0 )
			theEditAspect = i;
	}
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
	{
		AsciiString key;
		key.format( "EditShow%s", HudLayout_key( e ) );
		theEditShowPiece[ e ] = HudLayout_readPreference( key.str(), FALSE );
	}
}

/// always on screen in a match, so always boxed: ticked and greyed in the list, as WoW greys its own; (2026-12-05) and
/// the General's Promotions window, which Edit Mode puts up for as long as it is up (ControlBar::showPurchaseScienceForEditMode)
static Bool editAlwaysShown( Int piece )
{
	// (G62) 2026-12-14: the Strike Groups gauge
	// stands in Edit Mode every time, as the bars do
	return piece <= HUD_ELEMENT_GENERAL_POWERS || piece == HUD_ELEMENT_MATCH_TIMER || piece == HUD_ELEMENT_DATE_TIME
		|| piece == HUD_ELEMENT_PROMOTIONS || piece == HUD_ELEMENT_STRIKE_GROUPS;
}

/// the bar's three pieces and the three trays have art Hide Bar Art can leave out
static Bool editHasArt( Int piece )
{
	return ( piece >= 0 && piece <= HUD_ELEMENT_PRODUCTION_QUEUE ) || piece == HUD_ELEMENT_TALKING_HEAD;
}

/// a list row's tick: the Talking Head window's is the window itself, the others show a piece's box
static Bool editPieceTicked( Int piece )
{
	if( piece == HUD_ELEMENT_TALKING_HEAD )
		return HudTalkingHead_on();
	return editAlwaysShown( piece ) || theEditShowPiece[ piece ];
}

/// (2026-12-05 G12/G14) a clock set not to show while
/// playing: its box only, no name on it or beside it
static Bool editPieceHidden( Int piece )
{
	return HudLayout_hasShowWhilePlaying( piece ) && !HudLayout_showWhilePlaying( piece );
}

/// (2026-12-05 G15) a light that breathes, between `lo` and `hi`, once in 1.2 seconds by the clock (the match may be
/// paused under Edit Mode); held at its brightest for the test build's pictures
static Int editPulse( Int lo, Int hi )
{
	if( theEditTesting )
		return hi;
	const Real t = (Real)( ::GetTickCount() % 1200 ) / 1200.0f;
	const Real v = 0.5f - 0.5f * (Real)cos( 2.0 * PI * t );
	return lo + REAL_TO_INT_FLOOR( ( hi - lo ) * v + 0.5f );
}

/// (2026-12-05 G15) the small button the tutorial's step about them stands beside: the
/// Talking Head window's when it is up, else the first on the screen; -1 when none is
static Int editTutorialButton( void )
{
	IRegion2D r;
	if( HudSlideButton_rect( HUD_SLIDE_TALKING_HEAD, &r ) )
		return HUD_SLIDE_TALKING_HEAD;
	for( Int b = 0; b < HUD_SLIDE_BUTTONS; b++ )
		if( HudSlideButton_rect( b, &r ) )
			return b;
	return -1;
}

/// (G15) a step's words; the small buttons' step names the piece its button stands on
static UnicodeString editTutorialText( Int step )
{
	if( step == TUTORIAL_BUTTON_STEP )
	{
		const Int button = editTutorialButton();
		if( button >= 0 )
		{
			const UnicodeString name( button == HUD_SLIDE_TALKING_HEAD ? u"Talking Head window" : HudSlideButton_name( button ) );
			UnicodeString text;
			text.format( u"This small button hides and shows the %s. In a match: click it to slide the %s away, and click it again "
									 u"to bring it back. Here in Edit Mode: click it for its settings, such as how far it slides, or drag it along "
									 u"the edge to move it.",
									 name.str(), name.str() );
			return text;
		}
	}
	return step >= 0 && step < TUTORIAL_STEPS ? UnicodeString( theEditTutorialText[ step ] ) : UnicodeString( u"" );
}

/// (G15) the tutorial's next step: the small buttons' one passed over when none is on the screen; past the last, none.  The
/// last one lights the pieces up
static Int editTutorialNext( Int step )
{
	Int next = step + 1;
	if( next == TUTORIAL_BUTTON_STEP && editTutorialButton() < 0 )
		next++;
	if( next >= TUTORIAL_STEPS )
		return -1;
	if( next == TUTORIAL_STEPS - 1 )
	{
		theEditPiecesLit = TRUE;
		theEditLitPointerOut = FALSE;
	}
	return next;
}

Bool HudEditMode_isOn( void )
{
	return theEditWindow != NULL && !theEditCloseWanted;
}

Bool HudEditMode_showsPlaceholder( Int element )
{
	return HudEditMode_isOn() && element >= 0 && element < HUD_ELEMENT_COUNT && theEditShowPiece[ element ];
}

//-------------------------------------------------------------------------------------------------
// Little helpers ---------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
static Int editPx( Real u, Real units )
{
	return REAL_TO_INT_FLOOR( units * u + 0.5f );
}

static IRegion2D editRect( Int x, Int y, Int w, Int h )
{
	IRegion2D r;
	r.lo.x = x;
	r.lo.y = y;
	r.hi.x = x + w;
	r.hi.y = y + h;
	return r;
}

static Bool editIn( const IRegion2D &r, Int x, Int y )
{
	return x >= r.lo.x && x < r.hi.x && y >= r.lo.y && y < r.hi.y;
}

static Bool editOverlap( const IRegion2D &a, const IRegion2D &b )
{
	return a.lo.x < b.hi.x && b.lo.x < a.hi.x && a.lo.y < b.hi.y && b.lo.y < a.hi.y;
}

static IRegion2D editGrow( const IRegion2D &r, Int dx, Int dy )
{
	IRegion2D g = r;
	g.lo.x -= dx;
	g.hi.x += dx;
	g.lo.y -= dy;
	g.hi.y += dy;
	return g;
}

static GameFont *editFont( Real u, Int size, Bool bold )
{
	const Int points = REAL_TO_INT_FLOOR( size * u + 0.5f );
	return HudFont_plain( "Arial", points < 8 ? 8 : points, bold );		// (G23) in the HUD's font family
}

/// the grid's spacing in pixels: the slider's number is at 1080 lines
static Int editGridPixels( Real u )
{
	const Int spacing = editPx( u, (Real)HudLayout_gridSpacing() );
	return spacing < 4 ? 4 : spacing;
}

static DisplayString *editString( const UnicodeString &text, GameFont *font, Int wrap )
{
	if( font == NULL || TheDisplayStringManager == NULL )
		return NULL;
	// strings of a manager since replaced are not ours to touch
	if( theEditTextOwner != TheDisplayStringManager )
	{
		theEditTexts.clear();
		theEditTextOwner = TheDisplayStringManager;
	}
	for( size_t i = 0; i < theEditTexts.size(); i++ )
	{
		const EditText &e = theEditTexts[ i ];
		if( e.font == font && e.wrap == wrap && e.text.compare( text ) == 0 )
			return e.string;
	}
	DisplayString *string = TheDisplayStringManager->newDisplayString();
	if( string == NULL )
		return NULL;
	string->setFont( font );
	if( wrap > 0 )
		string->setWordWrap( wrap );
	string->setText( text );
	EditText entry;
	entry.font = font;
	entry.wrap = wrap;
	entry.text = text;
	entry.string = string;
	theEditTexts.push_back( entry );
	return string;
}

static void editFreeStrings( void )
{
	if( theEditTextOwner == TheDisplayStringManager && TheDisplayStringManager != NULL )
	{
		for( size_t i = 0; i < theEditTexts.size(); i++ )
			TheDisplayStringManager->freeDisplayString( theEditTexts[ i ].string );
	}
	theEditTexts.clear();
}

static void editTextSize( const UnicodeString &text, GameFont *font, Int wrap, Int *w, Int *h )
{
	*w = *h = 0;
	DisplayString *string = editString( text, font, wrap );
	if( string )
		string->getSize( w, h );
}

/// text at x - its left edge (-1), its middle (0) or its right edge (+1) - centred on cy
static void editText( const UnicodeString &text, GameFont *font, Int x, Int cy, Color color, Int align, Int wrap = 0 )
{
	DisplayString *string = editString( text, font, wrap );
	if( string == NULL )
		return;
	Int w = 0, h = 0;
	string->getSize( &w, &h );
	const Int left = align < 0 ? x : ( align == 0 ? x - w / 2 : x - w );
	string->draw( left, cy - h / 2, color, theEditColors->shadow, 1, 1 );
}

/// a name over the HUD: outlined so it reads over any picture
static void editOutlinedText( const UnicodeString &text, GameFont *font, Int cx, Int cy, Color color )
{
	DisplayString *string = editString( text, font, 0 );
	if( string == NULL )
		return;
	Int w = 0, h = 0;
	string->getSize( &w, &h );
	const Int x = cx - w / 2, y = cy - h / 2;
	const Color black = GameMakeColor( 0, 0, 0, 255 );
	static const Int ring[ 8 ][ 2 ] = { { -1, -1 }, { 0, -1 }, { 1, -1 }, { -1, 0 }, { 1, 0 }, { -1, 1 }, { 0, 1 }, { 1, 1 } };
	for( Int i = 0; i < 8; i++ )
		string->draw( x + 2 * ring[ i ][ 0 ], y + 2 * ring[ i ][ 1 ], black, black, 0, 0 );
	string->draw( x, y, color, black, 0, 0 );
}

static void editFill( const IRegion2D &r, Color c )
{
	if( r.hi.x > r.lo.x && r.hi.y > r.lo.y )
		TheDisplay->drawFillRect( r.lo.x, r.lo.y, r.hi.x - r.lo.x, r.hi.y - r.lo.y, c );
}

static void editRim( const IRegion2D &r, Int width, Color c )
{
	const Int w = r.hi.x - r.lo.x, h = r.hi.y - r.lo.y;
	if( w <= 2 * width || h <= 2 * width )
	{
		editFill( r, c );
		return;
	}
	TheDisplay->drawFillRect( r.lo.x, r.lo.y, w, width, c );
	TheDisplay->drawFillRect( r.lo.x, r.hi.y - width, w, width, c );
	TheDisplay->drawFillRect( r.lo.x, r.lo.y + width, width, h - 2 * width, c );
	TheDisplay->drawFillRect( r.hi.x - width, r.lo.y + width, width, h - 2 * width, c );
}

static void editDiamond( Int cx, Int cy, Int r, Color c )
{
	for( Int i = -r; i <= r; i++ )
	{
		const Int half = r - ( i < 0 ? -i : i );
		TheDisplay->drawFillRect( cx - half, cy + i, 2 * half + 1, 1, c );
	}
}

/// a solid triangle of half-size r centred on cx, cy, its point up (0), down (1), left (2) or right (3)
static void editTriangle( Int cx, Int cy, Int r, Int dir, Color c )
{
	for( Int i = 0; i <= r; i++ )
	{
		switch( dir )
		{
			case 0: TheDisplay->drawFillRect( cx - i, cy - r / 2 + i, 2 * i + 1, 1, c ); break;
			case 1: TheDisplay->drawFillRect( cx - i, cy + r / 2 - i, 2 * i + 1, 1, c ); break;
			case 2: TheDisplay->drawFillRect( cx - r / 2 + i, cy - i, 1, 2 * i + 1, c ); break;
			default: TheDisplay->drawFillRect( cx + r / 2 - i, cy - i, 1, 2 * i + 1, c ); break;
		}
	}
}

static void editCircle( Int cx, Int cy, Int r, Color c )
{
	for( Int i = -r; i <= r; i++ )
	{
		const Int half = REAL_TO_INT_FLOOR( (Real)sqrt( (Real)( r * r - i * i ) ) + 0.5f );
		TheDisplay->drawFillRect( cx - half, cy + i, 2 * half + 1, 1, c );
	}
}

/// WoW's tick, standing a little proud of its box
static void editCheckMark( const IRegion2D &box, Real u, Color c )
{
	const Int w = box.hi.x - box.lo.x, h = box.hi.y - box.lo.y;
	const Real width = MAX( 2.0f, 3.2f * u );
	const Int ax = box.lo.x + w * 18 / 100, ay = box.lo.y + h * 50 / 100;
	const Int bx = box.lo.x + w * 42 / 100, by = box.lo.y + h * 80 / 100;
	const Int cx = box.lo.x + w * 92 / 100, cy = box.lo.y + h * 8 / 100;
	TheDisplay->drawLine( ax, ay, bx, by, width, c );
	TheDisplay->drawLine( bx, by, cx, cy, width, c );
}

//-------------------------------------------------------------------------------------------------
// (2026-12-04, round 5 picture C) Frosted Glass: while the bar wears it, Edit Mode wears it too.  Every
// setting, every place a press lands and every drag stays as it was; only the look changes.  The windows are the
// bar's glass (GLASS_MENU), the dropdowns and the groups of tick boxes are wells sunk into it, the buttons are glass
// pills, the tick boxes small glass squares that turn blue when ticked, the lettering is Inter, the pieces are
// outlined in dashes with their names on small glass pills, and the picked one has the gold line.  The main window
// gains a row: the glass's looks, and the Glass window with the looks and how far the edges bend.  The numbers are
// the picture's (rb/edit5.py), in pixels at 1440 lines: editDp turns them into this screen's.
//-------------------------------------------------------------------------------------------------
static Bool editGlassOn( void )
{
	return HudGlass_isOn();
}

static Int editGlassLookNow( void )
{
	const Int look = HudGlass_menuLook();
	return look >= 0 && look < GLASS_LOOKS ? look : GLASS_LOOK_ICE;
}

/// the picture's pixels at 1440 lines, on this screen (u: pixels to a 1080-line unit)
static Int editDp( Real u, Real px )
{
	return REAL_TO_INT_FLOOR( px * 0.75f * u + 0.5f );
}

/// the picture's lettering, Inter, its size as the picture gives it at 1440 lines
static GameFont *editGlassFont( Real u, Real px, Int weight )
{
	return GlassFont_get( px * 0.75f * u, weight );
}

/// a colour (0xAARRGGBB) at another opacity, 0-255
static Color editAlpha( UnsignedInt argb, Int alpha )
{
	const UnsignedInt a = (UnsignedInt)( alpha < 0 ? 0 : ( alpha > 255 ? 255 : alpha ) );
	return (Color)( ( argb & 0x00FFFFFFu ) | ( a << 24 ) );
}

/// the glass's writing: its ink, the quieter one, its accent, the gold of what is picked, the dark of a button that is on
struct EditGlassInk
{
	Color ink, sub, accent, gold, dark, dim;
};

static EditGlassInk editGlassInk( Int look )
{
	EditGlassInk k;
	k.ink = (Color)GlassLook_ink( look );
	k.sub = (Color)GlassLook_subInk( look );
	k.accent = (Color)GlassLook_accent( look );
	k.gold = GameMakeColor( 240, 200, 112, 255 );
	k.dark = GameMakeColor( 4, 18, 29, 255 );
	k.dim = editAlpha( GlassLook_ink( look ), 115 );		// a greyed row: 45%
	return k;
}

/// a run of glass of one kind drawn as one panel (up to GLASS_SHAPE_LIMIT shapes), as the picture draws each kind in
/// one pass; a shape with the gold line, or a line of its own, starts a panel of its own
class EditGlassRun
{
public:
	EditGlassRun( Int kind, Int look ) : m_kind( kind ), m_look( look ), m_open( FALSE ) {}
	~EditGlassRun( void ) { flush(); }
	void add( const IRegion2D &r, Real radius, Bool gold = FALSE, Real outline = 0.0f, UnsignedInt outlineColour = 0 )
	{
		if( r.hi.x <= r.lo.x || r.hi.y <= r.lo.y )
			return;
		if( m_open && ( m_panel.gold != gold || m_panel.outline != outline || m_panel.outlineColour != outlineColour
				|| m_panel.shapes >= GLASS_SHAPE_LIMIT ) )
			flush();
		if( !m_open )
		{
			GlassPanel_init( &m_panel, m_kind, m_look );
			m_panel.gold = gold;
			m_panel.outline = outline;
			m_panel.outlineColour = outlineColour;
			m_open = TRUE;
		}
		GlassPanel_addBox( &m_panel, (Real)r.lo.x, (Real)r.lo.y, (Real)r.hi.x, (Real)r.hi.y, radius );
	}
	void circle( Int cx, Int cy, Int r, Bool gold = FALSE )
	{
		add( editRect( cx - r, cy - r, 2 * r, 2 * r ), (Real)r, gold );
	}
	void flush( void )
	{
		if( m_open && m_panel.shapes > 0 && TheDisplay != NULL )
			TheDisplay->drawGlass( m_panel );
		m_open = FALSE;
	}
private:
	Int m_kind, m_look;
	Bool m_open;
	GlassPanel m_panel;
};

/// one piece of glass on its own
static void editGlassBox( Int kind, Int look, const IRegion2D &r, Real radius, Bool gold = FALSE, Real outline = 0.0f,
													UnsignedInt outlineColour = 0 )
{
	EditGlassRun run( kind, look );
	run.add( r, radius, gold, outline, outlineColour );
}

/// a greyed tick box that is ticked (a piece always on screen): a well lit a little in the accent, as the picture's
/// blue box at 45%
static void editGlassDimBox( const IRegion2D &box, Int look, Color accent, Int radius )
{
	GlassPanel panel;
	GlassPanel_init( &panel, GLASS_WELL, look );
	GlassPanel_addBox( &panel, (Real)box.lo.x, (Real)box.lo.y, (Real)box.hi.x, (Real)box.hi.y, (Real)radius );
	GlassPanel_addLight( &panel, (Real)box.lo.x, (Real)box.lo.y, (Real)box.hi.x, (Real)box.hi.y, (Real)radius, (UnsignedInt)accent,
											 (Real)( box.hi.x - box.lo.x ), 0.30f, 0.35f );
	TheDisplay->drawGlass( panel );
}

/// one of Edit Mode's own pictures (Frames\FrostedGlass\Images\edit, Glass_Edit<name>), in its middle at cx, cy, tinted;
/// FALSE when the style has not brought it
static Bool editIcon( const char *name, Int cx, Int cy, Int w, Int h, Color tint )
{
	if( w <= 0 || h <= 0 )
		return FALSE;
	AsciiString full;
	full.format( "Edit%s", name );
	const Image *image = GlassIcon_get( full.str() );
	if( image == NULL )
		return FALSE;
	const Int x = cx - w / 2, y = cy - h / 2;
	// a glyph with its soft ring on clear glass; a knob as it is
	if( GlassIcon_isGlyph( name ) )
		GlassIcon_draw( image, x, y, x + w, y + h, (UnsignedInt)tint );
	else
		TheDisplay->drawImage( image, x, y, x + w, y + h, tint );
	return TRUE;
}

/// a row of a filled shape with soft ends: [left, right) at row y, the ends as much of their pixel as the shape covers
static void editSoftRow( Int y, Real left, Real right, Color c )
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
		// narrower than a pixel
		TheDisplay->drawFillRect( rr, y, 1, 1, GameMakeColor( r, g, b, REAL_TO_INT( a * ( right - left ) ) ) );
		return;
	}
	const Real fl = (Real)l - left, fr = right - (Real)rr;
	if( fl > 0.02f )
		TheDisplay->drawFillRect( l - 1, y, 1, 1, GameMakeColor( r, g, b, REAL_TO_INT( a * fl ) ) );
	if( fr > 0.02f )
		TheDisplay->drawFillRect( rr, y, 1, 1, GameMakeColor( r, g, b, REAL_TO_INT( a * fr ) ) );
}

/// a round spot, smooth: the style's own picture when it brought it, else drawn row by row
static void editDisc( Int cx, Int cy, Int radius, Color c )
{
	if( radius <= 0 )
		return;
	// the picture's disc stands a pixel in from its 64
	const Int d = REAL_TO_INT_FLOOR( 2.0f * radius * 64.0f / 62.0f + 0.5f );
	if( editIcon( "Disc", cx, cy, d, d, c ) )
		return;
	const Real r = (Real)radius, ccx = (Real)cx, ccy = (Real)cy;
	for( Int y = cy - radius; y < cy + radius; y++ )
	{
		const Real dy = ( (Real)y + 0.5f ) - ccy;
		const Real span = r * r - dy * dy;
		if( span <= 0.0f )
			continue;
		const Real half = (Real)sqrt( span );
		editSoftRow( y, ccx - half, ccx + half, c );
	}
}

/// the top left half of a round spot, cut along the line from its top right to its bottom left (the picture's swatches
/// of two colours)
static void editHalfDisc( Int cx, Int cy, Int radius, Color c )
{
	if( radius <= 0 )
		return;
	const Int d = REAL_TO_INT_FLOOR( 2.0f * radius * 64.0f / 62.0f + 0.5f );
	if( editIcon( "Half", cx, cy, d, d, c ) )
		return;
	const Real r = (Real)radius, ccx = (Real)cx, ccy = (Real)cy;
	for( Int y = cy - radius; y < cy + radius; y++ )
	{
		const Real dy = ( (Real)y + 0.5f ) - ccy;
		const Real span = r * r - dy * dy;
		if( span <= 0.0f )
			continue;
		const Real half = (Real)sqrt( span );
		editSoftRow( y, ccx - half, MIN( ccx + half, ccx - dy ), c );
	}
}

/// a box with rounded corners, filled, its edges smooth
static void editRoundFill( const IRegion2D &rect, Real radius, Color c )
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
		editSoftRow( rect.lo.y + y, (Real)rect.lo.x + inset, (Real)rect.hi.x - inset, c );
	}
}

/// the edge of a rounded box as points, round from the top right corner, closed
static void editRoundPath( const IRegion2D &rect, Real radius, std::vector< Coord2D > &out )
{
	out.clear();
	const Real x0 = (Real)rect.lo.x, y0 = (Real)rect.lo.y, x1 = (Real)rect.hi.x, y1 = (Real)rect.hi.y;
	const Real r = MAX( 0.0f, MIN( radius, MIN( x1 - x0, y1 - y0 ) * 0.5f ) );
	const Real cxs[ 4 ] = { x1 - r, x1 - r, x0 + r, x0 + r };
	const Real cys[ 4 ] = { y0 + r, y1 - r, y1 - r, y0 + r };
	const Int steps = r > 12.0f ? 8 : 5;
	for( Int k = 0; k < 4; k++ )
	{
		const Real start = -0.5f * PI + 0.5f * PI * k;
		for( Int s = 0; s <= steps; s++ )
		{
			const Real a = start + 0.5f * PI * s / steps;
			Coord2D p;
			p.x = cxs[ k ] + r * (Real)cos( a );
			p.y = cys[ k ] + r * (Real)sin( a );
			out.push_back( p );
		}
	}
	if( !out.empty() )
		out.push_back( out.front() );
}

/// a line along points, solid (dash 0) or in dashes
static void editPathLine( const std::vector< Coord2D > &path, Real width, Color c, Real dash, Real gap )
{
	Bool on = TRUE;
	Real left = dash;
	for( size_t i = 1; i < path.size(); i++ )
	{
		const Coord2D &a = path[ i - 1 ], &b = path[ i ];
		const Real dx = b.x - a.x, dy = b.y - a.y;
		const Real length = (Real)sqrt( dx * dx + dy * dy );
		if( length <= 0.001f )
			continue;
		if( dash <= 0.0f )
		{
			TheDisplay->drawLine( REAL_TO_INT_FLOOR( a.x + 0.5f ), REAL_TO_INT_FLOOR( a.y + 0.5f ), REAL_TO_INT_FLOOR( b.x + 0.5f ),
														REAL_TO_INT_FLOOR( b.y + 0.5f ), width, c );
			continue;
		}
		Real t = 0.0f;
		while( t < length - 0.001f )
		{
			const Real step = MIN( left, length - t );
			if( on )
			{
				const Real f0 = t / length, f1 = ( t + step ) / length;
				TheDisplay->drawLine( REAL_TO_INT_FLOOR( a.x + dx * f0 + 0.5f ), REAL_TO_INT_FLOOR( a.y + dy * f0 + 0.5f ),
															REAL_TO_INT_FLOOR( a.x + dx * f1 + 0.5f ), REAL_TO_INT_FLOOR( a.y + dy * f1 + 0.5f ), width, c );
			}
			t += step;
			left -= step;
			if( left <= 0.001f )
			{
				on = !on;
				left = on ? dash : gap;
			}
		}
	}
}

/// writing on the glass: no shadow under it, as the picture has none (only the soft ring that keeps it readable when
/// the glass has less of its dark layer); align as editText's
static void editGlassText( const UnicodeString &text, GameFont *font, Int x, Int cy, Color color, Int align, Int wrap = 0 )
{
	DisplayString *string = editString( text, font, wrap );
	if( string == NULL )
		return;
	Int w = 0, h = 0;
	string->getSize( &w, &h );
	const Int left = align < 0 ? x : ( align == 0 ? x - w / 2 : x - w );
	GlassText_draw( string, left, cy - h / 2, (UnsignedInt)color );
}

/// how wide a piece of writing is
static Int editTextWidth( const UnicodeString &text, GameFont *font )
{
	Int w = 0, h = 0;
	editTextSize( text, font, 0, &w, &h );
	return w;
}

/// capitals spaced apart, as the picture's group headers and the NEW badge: one letter at a time
static void editGlassSpaced( const UnicodeString &text, GameFont *font, Int x, Int cy, Color color, Int spacing )
{
	const Int space = MAX( 1, editTextWidth( UnicodeString( u"n n" ), font ) - editTextWidth( UnicodeString( u"nn" ), font ) );
	Int at = x;
	for( Int i = 0; i < text.getLength(); i++ )
	{
		WideChar one[ 2 ] = { text.getCharAt( i ), 0 };
		if( one[ 0 ] >= u'a' && one[ 0 ] <= u'z' )
			one[ 0 ] = (WideChar)( one[ 0 ] - u'a' + u'A' );
		if( one[ 0 ] == u' ' )
		{
			at += space + spacing;
			continue;
		}
		const UnicodeString letter( one );
		editGlassText( letter, font, at, cy, color, -1 );
		at += editTextWidth( letter, font ) + spacing;
	}
}

/// the picture's tick (a 24 box's path, stroked), in its box
static void editGlassTick( const IRegion2D &box, Color c )
{
	const Int w = box.hi.x - box.lo.x;
	const Int cx = ( box.lo.x + box.hi.x ) / 2, cy = ( box.lo.y + box.hi.y ) / 2;
	if( editIcon( "Tick", cx, cy, w, w, c ) )
		return;
	const Real k = w / 24.0f;
	const Real width = MAX( 1.5f, 2.8f * k );
	const Int ax = box.lo.x + REAL_TO_INT( 6.0f * k ), ay = box.lo.y + REAL_TO_INT( 12.5f * k );
	const Int bx = box.lo.x + REAL_TO_INT( 10.2f * k ), by = box.lo.y + REAL_TO_INT( 16.5f * k );
	const Int ex = box.lo.x + REAL_TO_INT( 18.0f * k ), ey = box.lo.y + REAL_TO_INT( 7.8f * k );
	TheDisplay->drawLine( ax, ay, bx, by, width, c );
	TheDisplay->drawLine( bx, by, ex, ey, width, c );
}

/// a dropdown's chevron, pointing down (up while its list is open), size across
static void editGlassChevron( Int cx, Int cy, Int size, Bool up, Color c )
{
	if( editIcon( up ? "ChevronUp" : "ChevronDown", cx, cy, size, size, c ) )
		return;
	const Real k = size / 24.0f;
	const Real width = MAX( 1.5f, 2.4f * k );
	const Int dy = REAL_TO_INT( 2.5f * k ) * ( up ? -1 : 1 );
	TheDisplay->drawLine( cx - REAL_TO_INT( 5.0f * k ), cy - dy, cx, cy + dy, width, c );
	TheDisplay->drawLine( cx, cy + dy, cx + REAL_TO_INT( 5.0f * k ), cy - dy, width, c );
}

/// a small chevron pointing left or right: a slider's arrows, "Glass settings" and the logo menu's
static void editGlassArrow( Int cx, Int cy, Int size, Bool right, Color c )
{
	if( editIcon( right ? "ChevronRight" : "ChevronLeft", cx, cy, size, size, c ) )
		return;
	const Real k = size / 24.0f;
	const Real width = MAX( 1.5f, 2.4f * k );
	const Int dx = REAL_TO_INT( 2.5f * k ) * ( right ? 1 : -1 );
	TheDisplay->drawLine( cx - dx, cy - REAL_TO_INT( 5.0f * k ), cx + dx, cy, width, c );
	TheDisplay->drawLine( cx + dx, cy, cx - dx, cy + REAL_TO_INT( 5.0f * k ), width, c );
}

/// a window's close: the picture's cross
static void editGlassCross( Int cx, Int cy, Int size, Color c )
{
	if( editIcon( "Close", cx, cy, size, size, c ) )
		return;
	const Real k = size / 24.0f;
	const Real width = MAX( 1.5f, 2.4f * k );
	const Int d = REAL_TO_INT( 5.0f * k );
	TheDisplay->drawLine( cx - d, cy - d, cx + d, cy + d, width, c );
	TheDisplay->drawLine( cx + d, cy - d, cx - d, cy + d, width, c );
}

/// the small solid arrow beside "Collapse options" (up) and "Expand options" (down)
static void editGlassTriangle( Int cx, Int cy, Int size, Bool up, Color c )
{
	if( editIcon( up ? "TriangleUp" : "TriangleDown", cx, cy, size, size, c ) )
		return;
	editTriangle( cx, cy, size * 7 / 20, up ? 0 : 1, c );
}

/// a slider's knob: white with its soft shadow (colour 0), or the colour picked inside a white ring (the colour slides)
static void editGlassKnob( Int cx, Int cy, Int radius, Color colour )
{
	if( colour == 0 )
	{
		const Int size = REAL_TO_INT_FLOOR( radius * 40.0f / 13.0f + 0.5f );
		if( !editIcon( "Knob", cx, cy, size, size, 0xFFFFFFFF ) )
		{
			editDisc( cx, cy + MAX( 1, radius / 6 ), radius + 1, GameMakeColor( 0, 0, 0, 90 ) );
			editDisc( cx, cy, radius, GameMakeColor( 255, 255, 255, 255 ) );
		}
		return;
	}
	const Int ring = radius + MAX( 1, radius / 6 );
	const Int size = REAL_TO_INT_FLOOR( ring * 40.0f / 14.0f + 0.5f );
	if( !editIcon( "KnobRing", cx, cy, size, size, 0xFFFFFFFF ) )
	{
		editDisc( cx, cy + MAX( 1, radius / 6 ), ring + 1, GameMakeColor( 0, 0, 0, 90 ) );
		editDisc( cx, cy, ring, GameMakeColor( 255, 255, 255, 235 ) );
	}
	editDisc( cx, cy, radius, editAlpha( (UnsignedInt)colour, 255 ) );
}

/// a look's swatch, as the picture's round buttons show the looks: Ice's deep blue, Grey, Clear's white fading to
/// nothing, China's and America's colour each half and half with silver as the picture's side colour, Light's white
static void editGlassSwatch( Int look, Int cx, Int cy, Int radius )
{
	switch( look )
	{
		case GLASS_LOOK_ICE:
			editDisc( cx, cy, radius, GameMakeColor( 0x1c, 0x35, 0x50, 255 ) );
			break;
		case GLASS_LOOK_GREY:
			editDisc( cx, cy, radius, GameMakeColor( 0x3a, 0x3c, 0x40, 255 ) );
			break;
		case GLASS_LOOK_CLEAR:
			editDisc( cx, cy, radius, GameMakeColor( 255, 255, 255, 30 ) );
			editHalfDisc( cx, cy, radius, GameMakeColor( 255, 255, 255, 105 ) );
			break;
		case GLASS_LOOK_RED:
			editDisc( cx, cy, radius, GameMakeColor( 0xc8, 0x32, 0x2b, 255 ) );
			editHalfDisc( cx, cy, radius, GameMakeColor( 0xc8, 0xc8, 0xc8, 255 ) );
			break;
		case GLASS_LOOK_BLUE:
			editDisc( cx, cy, radius, GameMakeColor( 0x2a, 0x5f, 0xd6, 255 ) );
			editHalfDisc( cx, cy, radius, GameMakeColor( 0xc8, 0xc8, 0xc8, 255 ) );
			break;
		default:
			editDisc( cx, cy, radius, GameMakeColor( 0xe9, 0xed, 0xf1, 255 ) );
			break;
	}
}

/// the colour of the alarms' swatch said in a word: the hue it is nearest, lighter or darker (Alerts: Red)
static const WideChar *editColourWord( Color c )
{
	UnsignedByte r, g, b, a;
	GameGetColorComponents( c, &r, &g, &b, &a );
	const Int hi = MAX( r, MAX( g, b ) ), lo = MIN( r, MIN( g, b ) );
	if( hi - lo < 24 )
		return hi > 200 ? u"White" : ( hi < 60 ? u"Black" : u"Grey" );
	Real hue;
	const Real span = (Real)( hi - lo );
	if( hi == r )
		hue = 60.0f * ( (Real)( g - b ) / span );
	else if( hi == g )
		hue = 60.0f * ( 2.0f + (Real)( b - r ) / span );
	else
		hue = 60.0f * ( 4.0f + (Real)( r - g ) / span );
	if( hue < 0.0f )
		hue += 360.0f;
	if( hue < 15.0f || hue >= 345.0f ) return u"Red";
	if( hue < 45.0f ) return u"Orange";
	if( hue < 70.0f ) return u"Yellow";
	if( hue < 160.0f ) return u"Green";
	if( hue < 200.0f ) return u"Cyan";
	if( hue < 255.0f ) return u"Blue";
	if( hue < 290.0f ) return u"Purple";
	return u"Pink";
}

/// (Frosted Glass) what an open list covers: left out of the picture under its glass, as the picture's bar style list
/// leaves the rows under it out, and it takes no press either
static Bool editGlassCovers( const EditLayout &g, const IRegion2D &r )
{
	if( !g.glass )
		return FALSE;
	return ( theEditStyleOpen && editOverlap( r, g.styleList ) ) || ( theEditLayoutOpen && editOverlap( r, g.layoutList ) )
		|| ( theEditAspectOpen && editOverlap( r, g.aspectList ) ) || ( theEditFontOpen && editOverlap( r, g.fontList ) );
}

//-------------------------------------------------------------------------------------------------
// (2026-12-04 G4) Frosted Glass: the Escape menu.  The Escape menu is part of it.  Each
// of its buttons works as the buttons of Edit Mode's menu do; they are smaller, so they
// fit round their letters, and the logo stands on its own.  While the bar wears the
// glass, the menu's own layout (QuitMenu.wnd, or QuitNoSave.wnd in a multiplayer match and a replay, with the Edit Mode
// button made for it) is dressed in Edit Mode's glass when it opens: its window is Edit Mode's window glass instead of the
// dark box with the blue frame; the Zero Hour logo stands on it at the top, as large as it always was, with nothing round
// it; under it the buttons, in their order, each an Edit Mode glass pill as wide as its words need, centred; the window as
// big as that needs, its middle where the menu's middle always was.  Only the drawing, the sizes and the places change:
// each button is the same window with the same callbacks, its press, its keys and its sounds (GadgetPushButton plays the
// Menus sound for it on coming onto it and on a press, GlassSound_window, and no GUIClick beside it).  The menu comes and
// goes at once, as Edit Mode's windows do.  Under any other bar style it is the menu exactly as before: what the glass
// changed is put back before it opens.
//
// The look, for the other menus to match (quitGlassButtonDraw takes any push button, quitGlassWindowDraw any window):
//   the window: GLASS_MENU, corners of 30 (the pictures' pixels at 1440 lines, editDp), as Edit Mode's windows;
//   a button: a GLASS_BUTTON pill as high as its window; under the pointer, or with the keyboard's focus (WIN_STATE_HILITED),
//   the gold line; held down (WIN_STATE_SELECTED) the blue GLASS_ON pill 2 in on it with the gold line and its words in the
//   dark ink, as Edit Mode's lit Save; greyed (not enabled) the plain pill and its words at 45% (EditGlassInk::dim); its
//   words Inter Bold (700), 32 for a pill 66 high, centred, smaller only when they would not fit.  The Escape menu's pills
//   are 66 high, 14 apart, 40 of room either side of the words; 18 over the logo, 18 under it, 28 under the last button.
//-------------------------------------------------------------------------------------------------
namespace
{
	/// a window of the menu as it was before the glass dressed it
	struct QuitGlassKept
	{
		GameWindow *window;
		ICoord2D at;								///< its place in its parent (the menu's window: on the screen)
		ICoord2D size;
		GameWinDrawFunc draw;
		Bool hidden;
		Bool logo;									///< the logo: shown in the glass even where the layout hides it
	};

	/// one of the menu's two layouts and what the glass changed in it
	struct QuitGlassDressing
	{
		WindowLayout *layout;
		Bool dressed;
		std::vector< QuitGlassKept > kept;	///< the menu's window first, then its logo and its buttons
	};

	// the pictures' sizes, at 1440 lines
	const Real QUIT_GLASS_PILL = 66.0f;			///< a button's height
	const Real QUIT_GLASS_WORDS = 32.0f;			///< ...its words' size in it
	const Real QUIT_GLASS_ROOM = 40.0f;			///< ...the glass either side of them
	const Real QUIT_GLASS_GAP = 14.0f;				///< between two buttons
	const Real QUIT_GLASS_CORNER = 30.0f;		///< the window's corners, as Edit Mode's
}

static QuitGlassDressing theQuitGlass[ 2 ];	///< the full layout's and the one without Save/Load, as they are made
static Bool theQuitTestLook = FALSE;				///< (test) the pictures say which button the pointer is on, not the mouse
static GameWindow *theQuitTestHot = NULL;		///< ...this one, NULL none
static Bool theQuitTestHeld = FALSE;				///< ...held down

static Real quitGlassUnit( void )
{
	return TheDisplay != NULL ? MAX( 0.75f, TheDisplay->getHeight() / 1080.0f ) : 1.0f;
}

static Bool quitGlassWanted( void )
{
	return TheDisplay != NULL && editGlassOn();
}

/// the words on a glass button: Inter Bold, as large as its height says (32 in a pill of 66), smaller when they would not
/// fit its width with a quarter of its height either side
static GameFont *quitGlassWordsFont( Real u, const IRegion2D &pill, const UnicodeString &words )
{
	const Int w = pill.hi.x - pill.lo.x, h = pill.hi.y - pill.lo.y;
	const Real px = (Real)h / ( 0.75f * u ) * ( QUIT_GLASS_WORDS / QUIT_GLASS_PILL );
	GameFont *font = editGlassFont( u, px, 700 );
	const Int room = w - h / 2;
	const Int wordsW = editTextWidth( words, font );
	if( room > 0 && wordsW > room )
		font = editGlassFont( u, px * (Real)room / (Real)wordsW, 700 );
	return font;
}

/// a window in the glass: Edit Mode's window glass over all of it
static void quitGlassWindowDraw( GameWindow *window, WinInstanceData * )
{
	if( TheDisplay == NULL || window == NULL )
		return;
	ICoord2D at, size;
	window->winGetScreenPosition( &at.x, &at.y );
	window->winGetSize( &size.x, &size.y );
	editGlassBox( GLASS_MENU, editGlassLookNow(), editRect( at.x, at.y, size.x, size.y ), (Real)editDp( quitGlassUnit(), QUIT_GLASS_CORNER ) );
}

/// a push button in the glass, as Edit Mode's pills: the gold line under the pointer (or with the keyboard's focus), the
/// blue pill while it is held down, its words dimmed while it cannot be pressed
static void quitGlassButtonDraw( GameWindow *window, WinInstanceData *instData )
{
	if( TheDisplay == NULL || window == NULL || instData == NULL )
		return;
	ICoord2D at, size;
	window->winGetScreenPosition( &at.x, &at.y );
	window->winGetSize( &size.x, &size.y );
	const IRegion2D pill = editRect( at.x, at.y, size.x, size.y );
	const Real u = quitGlassUnit();
	const Int look = editGlassLookNow();
	const EditGlassInk k = editGlassInk( look );
	const Bool enabled = BitTest( window->winGetStatus(), WIN_STATUS_ENABLED );
	Bool hot = BitTest( instData->getState(), WIN_STATE_HILITED );
	Bool held = BitTest( instData->getState(), WIN_STATE_SELECTED );
	if( theQuitTestLook )
	{
		hot = window == theQuitTestHot;
		held = hot && theQuitTestHeld;
	}
	hot = hot && enabled;
	held = held && enabled;
	editGlassBox( GLASS_BUTTON, look, pill, size.y * 0.5f, hot && !held );
	if( held )
	{
		const IRegion2D lit = editGrow( pill, -editDp( u, 2 ), -editDp( u, 2 ) );
		editGlassBox( GLASS_ON, look, lit, ( lit.hi.y - lit.lo.y ) * 0.5f, hot );
	}
	const UnicodeString words = window->winGetText();
	editGlassText( words, quitGlassWordsFont( u, pill, words ), ( pill.lo.x + pill.hi.x ) / 2, ( pill.lo.y + pill.hi.y ) / 2,
								 !enabled ? k.dim : ( held ? k.dark : k.ink ), 0 );
}

/// the layout's own record, made the first time it is asked for
static QuitGlassDressing *quitGlassRecord( WindowLayout *layout, Bool make )
{
	if( layout == NULL )
		return NULL;
	for( Int i = 0; i < 2; i++ )
		if( theQuitGlass[ i ].layout == layout )
			return &theQuitGlass[ i ];
	if( !make )
		return NULL;
	for( Int i = 0; i < 2; i++ )
	{
		if( theQuitGlass[ i ].layout == NULL )
		{
			theQuitGlass[ i ].layout = layout;
			theQuitGlass[ i ].dressed = FALSE;
			theQuitGlass[ i ].kept.clear();
			return &theQuitGlass[ i ];
		}
	}
	return NULL;
}

/// the menu's logo: its picture window (QuitMenu.wnd's WinLoad, QuitNoSave.wnd's WinLogo), else a picture of its own
static Bool quitGlassIsLogo( GameWindow *window, Bool byName )
{
	if( window == NULL || BitTest( window->winGetStyle(), GWS_PUSH_BUTTON ) )
		return FALSE;
	if( byName )
	{
		const AsciiString &name = window->winGetInstanceData()->m_decoratedNameString;
		return name.endsWithNoCase( ":WinLoad" ) || name.endsWithNoCase( ":WinLogo" );
	}
	return BitTest( window->winGetStatus(), WIN_STATUS_IMAGE ) && window->winGetEnabledImage( 0 ) != NULL;
}

static Bool quitGlassDressed( WindowLayout *layout )
{
	const QuitGlassDressing *dressing = quitGlassRecord( layout, FALSE );
	return dressing != NULL && dressing->dressed;
}

static void quitGlassUndress( WindowLayout *layout )
{
	QuitGlassDressing *dressing = quitGlassRecord( layout, FALSE );
	if( dressing == NULL || !dressing->dressed )
		return;
	for( size_t i = 0; i < dressing->kept.size(); i++ )
	{
		const QuitGlassKept &kept = dressing->kept[ i ];
		kept.window->winSetPosition( kept.at.x, kept.at.y );
		kept.window->winSetSize( kept.size.x, kept.size.y );
		kept.window->winSetDrawFunc( kept.draw );
		if( kept.logo )
			kept.window->winHide( kept.hidden );
	}
	dressing->dressed = FALSE;
	DEBUG_LOG(( "ESCAPE MENU: as the layout made it again (the bar is not in the glass)\n" ));
}

static void quitGlassDress( WindowLayout *layout )
{
	QuitGlassDressing *dressing = quitGlassRecord( layout, TRUE );
	GameWindow *menu = layout != NULL ? layout->getFirstWindow() : NULL;
	if( dressing == NULL || menu == NULL || TheDisplay == NULL )
		return;

	// the first time: the menu's window, its logo and its buttons as the layout made them, to put back under another style
	if( dressing->kept.empty() )
	{
		auto keep = [ dressing ]( GameWindow *window, Bool isLogo )
		{
			QuitGlassKept kept;
			kept.window = window;
			window->winGetPosition( &kept.at.x, &kept.at.y );
			window->winGetSize( &kept.size.x, &kept.size.y );
			kept.draw = window->winGetDrawFunc();
			kept.hidden = window->winIsHidden();
			kept.logo = isLogo;
			dressing->kept.push_back( kept );
		};
		keep( menu, FALSE );
		GameWindow *logoWin = NULL;
		for( GameWindow *child = menu->winGetChild(); child != NULL && logoWin == NULL; child = child->winGetNext() )
			if( quitGlassIsLogo( child, TRUE ) )
				logoWin = child;
		for( GameWindow *child = menu->winGetChild(); child != NULL && logoWin == NULL; child = child->winGetNext() )
			if( quitGlassIsLogo( child, FALSE ) )
				logoWin = child;
		if( logoWin != NULL )
			keep( logoWin, TRUE );
		for( GameWindow *child = menu->winGetChild(); child != NULL; child = child->winGetNext() )
			if( BitTest( child->winGetStyle(), GWS_PUSH_BUTTON ) )
				keep( child, FALSE );
	}

	// the buttons shown, top to bottom as the layout stacks them, and the logo
	const QuitGlassKept *logo = NULL;
	std::vector< const QuitGlassKept * > buttons;
	for( size_t i = 1; i < dressing->kept.size(); i++ )
	{
		const QuitGlassKept &kept = dressing->kept[ i ];
		if( kept.logo )
		{
			logo = &kept;
			continue;
		}
		if( kept.window->winIsHidden() )
			continue;
		size_t at = buttons.size();
		while( at > 0 && buttons[ at - 1 ]->at.y > kept.at.y )
			at--;
		buttons.insert( buttons.begin() + at, &kept );
	}

	// each pill as wide as its words need; the window as wide as the logo or the widest pill needs, as tall as all of it
	const Real u = quitGlassUnit();
	auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
	const Int pillH = dp( QUIT_GLASS_PILL ), gap = dp( QUIT_GLASS_GAP ), room = dp( QUIT_GLASS_ROOM );
	std::vector< Int > widths;
	Int widest = 0;
	for( size_t i = 0; i < buttons.size(); i++ )
	{
		const UnicodeString words = buttons[ i ]->window->winGetText();
		const Int wordsW = editTextWidth( words, quitGlassWordsFont( u, editRect( 0, 0, 1 << 20, pillH ), words ) );
		const Int w = MAX( wordsW + 2 * room, 2 * pillH );
		widths.push_back( w );
		widest = MAX( widest, w );
	}
	const Int count = (Int)buttons.size();
	const Int logoW = logo != NULL ? logo->size.x : 0, logoH = logo != NULL ? logo->size.y : 0;
	const Int top = dp( 18 ), underLogo = logo != NULL ? logoH + dp( 18 ) : 0;
	const Int menuW = MAX( logoW + 2 * dp( 24 ), widest + 2 * dp( 48 ) );
	const Int menuH = top + underLogo + count * pillH + MAX( 0, count - 1 ) * gap + dp( 28 );
	const QuitGlassKept &was = dressing->kept[ 0 ];
	const Int screenW = TheDisplay->getWidth(), screenH = TheDisplay->getHeight();
	const Int x0 = MAX( 0, MIN( screenW - menuW, was.at.x + was.size.x / 2 - menuW / 2 ) );
	const Int y0 = MAX( 0, MIN( screenH - menuH, was.at.y + was.size.y / 2 - menuH / 2 ) );
	menu->winSetPosition( x0, y0 );
	menu->winSetSize( menuW, menuH );
	menu->winSetDrawFunc( quitGlassWindowDraw );
	if( logo != NULL )
	{
		// the logo as it always was, its own picture drawn by its own window, on the glass at the top
		logo->window->winSetPosition( ( menuW - logoW ) / 2, top );
		logo->window->winSetSize( logoW, logoH );
		if( logo->window->winIsHidden() )
			logo->window->winHide( FALSE );
	}
	Int y = top + underLogo;
	for( Int i = 0; i < count; i++ )
	{
		GameWindow *button = buttons[ i ]->window;
		button->winSetPosition( ( menuW - widths[ i ] ) / 2, y );
		button->winSetSize( widths[ i ], pillH );
		button->winSetDrawFunc( quitGlassButtonDraw );
		y += pillH + gap;
	}
	if( !dressing->dressed )
		DEBUG_LOG(( "ESCAPE MENU: in the glass, %dx%d at %d,%d, %d buttons, %s\n", menuW, menuH, x0, y0, count, logo != NULL ? "the logo on top" : "no logo" ));
	dressing->dressed = TRUE;
}

static void quitGlassForget( void )
{
	for( Int i = 0; i < 2; i++ )
	{
		theQuitGlass[ i ].layout = NULL;
		theQuitGlass[ i ].dressed = FALSE;
		theQuitGlass[ i ].kept.clear();
	}
	theQuitTestHot = NULL;
}

//-------------------------------------------------------------------------------------------------
// (2026-12-04) Button Sounds, as a phone's sound settings: each part of the interface its own sound, on or
// off, one volume for them all, and the player's own sounds from the folder the sounds' list names at its foot.  Only
// in the glass: GlassSound keeps the settings and plays them (GameClient/GlassSound.h).
//-------------------------------------------------------------------------------------------------
/// the part a bar's own window sets the sound of, -1 none
static Int editSoundSlotOf( Int element )
{
	switch( element )
	{
		case HUD_ELEMENT_MINIMAP: return GLASS_SLOT_MINIMAP;
		case HUD_ELEMENT_COMMAND_BAR: return GLASS_SLOT_COMMAND_BAR;
		case HUD_ELEMENT_SELECTION_BAR: return GLASS_SLOT_SELECTION_BAR;
		case HUD_ELEMENT_TALKING_HEAD: return GLASS_SLOT_TALKING_HEAD;
		case HUD_ELEMENT_PROMOTIONS: return GLASS_SLOT_PROMOTION;		// (2026-12-05) its powers and Done
		default: return -1;
	}
}

/// whose sound a press or the pointer plays: Edit Mode's own, or in a game (the small button's window) the menus'
static Int editSoundSlot( void )
{
	return HudEditMode_isOn() ? GLASS_SLOT_EDIT_MODE : GLASS_SLOT_MENUS;
}

/// a sound's name as the list has it
static UnicodeString editSoundName( Int index )
{
	if( index < 0 || index >= GlassSound_libraryCount() )
		return UnicodeString( u"None" );
	return GlassSound_libraryName( index );
}

/// writing cut to a width: its end replaced by an ellipsis, or (middle) its middle, as a long folder's path
static UnicodeString editFit( const UnicodeString &text, GameFont *font, Int width, Bool middle )
{
	if( width <= 0 || editTextWidth( text, font ) <= width )
		return text;
	const Int length = text.getLength();
	auto cut = [ & ]( Int keep ) -> UnicodeString
	{
		std::vector< WideChar > letters;
		const Int head = middle ? ( keep + 1 ) / 2 : keep;
		const Int tail = keep - head;
		for( Int i = 0; i < head && i < length; i++ )
			letters.push_back( text.getCharAt( i ) );
		letters.push_back( (WideChar)0x2026 );
		for( Int i = length - tail; i < length; i++ )
			if( i >= head )
				letters.push_back( text.getCharAt( i ) );
		letters.push_back( 0 );
		return UnicodeString( &letters[ 0 ] );
	};
	// the most letters that still fit with the ellipsis
	Int lo = 0, hi = length;
	UnicodeString best = cut( 0 );
	while( lo < hi )
	{
		const Int keep = ( lo + hi + 1 ) / 2;
		const UnicodeString tried = cut( keep );
		if( editTextWidth( tried, font ) <= width )
		{
			lo = keep;
			best = tried;
		}
		else
			hi = keep - 1;
	}
	return best;
}

/// a folder's path cut to a width at its separators: its drive, an ellipsis, and as many of its last folders as fit
/// ("C:\...\Data\Audio\Sounds\Button Sounds"); cut in its middle when not even its own name fits that way
static UnicodeString editFitPath( const UnicodeString &path, GameFont *font, Int width )
{
	if( width <= 0 || editTextWidth( path, font ) <= width )
		return path;
	const Int length = path.getLength();
	std::vector< Int > marks;
	for( Int i = 0; i < length; i++ )
		if( path.getCharAt( i ) == u'\\' || path.getCharAt( i ) == u'/' )
			marks.push_back( i );
	// the head up to its first separator, then the longest tail that still fits after the ellipsis
	for( Int m = 1; m < (Int)marks.size(); m++ )
	{
		std::vector< WideChar > letters;
		for( Int i = 0; i <= marks[ 0 ]; i++ )
			letters.push_back( path.getCharAt( i ) );
		letters.push_back( (WideChar)0x2026 );
		for( Int i = marks[ m ]; i < length; i++ )
			letters.push_back( path.getCharAt( i ) );
		letters.push_back( 0 );
		const UnicodeString tried( &letters[ 0 ] );
		if( editTextWidth( tried, font ) <= width )
			return tried;
	}
	return editFit( path, font, width, TRUE );
}

/// an on/off switch's knob, as a phone's: white, at the right when on, at the left when off (its pill is glass, drawn first)
static void editGlassSwitchKnob( const EditLayout &g, const IRegion2D &r, Bool on )
{
	const Int inset = editDp( g.u, 3 );
	const Int knob = ( r.hi.y - r.lo.y ) / 2 - inset;
	const Int cy = ( r.lo.y + r.hi.y ) / 2;
	const Int cx = on ? r.hi.x - inset - knob : r.lo.x + inset + knob;
	editGlassKnob( cx, cy, knob, 0 );
}

/// a part's sound on a pill: its name and a chevron, faint while the part is off
static void editGlassSoundPillText( const EditLayout &g, const EditGlassInk &k, const IRegion2D &pill, Int slot, Bool open )
{
	GameFont *font = editGlassFont( g.u, 20.0f, 600 );
	const Int mid = ( pill.lo.y + pill.hi.y ) / 2;
	const Int chevron = editDp( g.u, 22 );
	const Int room = pill.hi.x - pill.lo.x - editDp( g.u, 16 + 10 ) - chevron;
	// cut in its middle, as a file's name is: "Take Co...(short)" and "Take Co...(long)" stay apart
	const UnicodeString name = editFit( editSoundName( GlassSound_slotSound( slot ) ), font, room, TRUE );
	editGlassText( name, font, pill.lo.x + editDp( g.u, 16 ), mid, GlassSound_slotOn( slot ) ? k.ink : k.sub, -1 );
	editGlassChevron( pill.hi.x - editDp( g.u, 20 ), mid, chevron, open, k.sub );
}

//-------------------------------------------------------------------------------------------------
// (2026-12-04) Typing a value (ControlBar.h, HudTyping): wherever a
// percentage stands, in whatever window, a click on it lets the player type
// the one he wants, and a colour's code is typed the same way.  The box
// and its keys are here, for every window that has one: Edit Mode's, the small slide button's own window and the glass
// replay bar's pages (GlassReplay.cpp).  Only interface settings go through it; nothing the game computes reads them.
//-------------------------------------------------------------------------------------------------
static HudTypingField theTyping;									///< what is being typed
static Bool theTypingOn = FALSE;
static UnicodeString theTypingText;								///< what is in its box
static Bool theTypingPicked = FALSE;							///< ...still the value it opened with, all picked: typing replaces it
static IRegion2D theTypingBox;										///< where its box is: a press on it is its own
static GameWindow *theTypingKeys = NULL;					///< the window that has the keyboard while it is open
static Int theTypingUnseen = 0;										///< frames its box has not been drawn
static UnsignedInt theTypingSince = 0;						///< the caret's blink starts again with every key
static MouseButtonState theTypingLeftWas = MBS_Up, theTypingRightWas = MBS_Up;
static Bool theTypingPasteDue = FALSE;						///< (G68) pasted as its key went down: put in as it comes up
static UnsignedByte theTypingPasteKey = 0;					///< ...that key

HudTypingField HudTyping_number( Int id, Int lo, Int hi, Int step, const WideChar *suffix, std::function< Int( void ) > get,
																 std::function< void( Int ) > set )
{
	HudTypingField field;
	field.id = id;
	field.kind = HUD_TYPING_NUMBER;
	field.lo = MIN( lo, hi );
	field.hi = MAX( lo, hi );
	field.step = step > 0 ? step : 1;
	field.suffix = suffix != NULL ? suffix : u"";
	field.get = get;
	field.set = set;
	return field;
}

HudTypingField HudTyping_colour( Int id, std::function< Int( void ) > get, std::function< void( Int ) > set )
{
	HudTypingField field = HudTyping_number( id, 0, 0xFFFFFF, 1, u"", get, set );
	field.kind = HUD_TYPING_COLOUR;
	return field;
}

UnicodeString HudTyping_colourCode( Int rgb )
{
	UnicodeString code;
	code.format( u"#%02X%02X%02X", ( rgb >> 16 ) & 255, ( rgb >> 8 ) & 255, rgb & 255 );
	return code;
}

/// how many digits a number's box takes: as many as its highest value has
static Int typingDigits( const HudTypingField &field )
{
	Int digits = 1;
	for( Int v = field.hi; v >= 10; v /= 10 )
		digits++;
	// (2026-12-05 G14) and a minus in front, for a number that goes below 0
	if( field.lo < 0 )
		digits++;
	return digits;
}

/// the box shut; the keyboard back to nobody, if its window still has it
static void typingEnd( void )
{
	theTypingOn = FALSE;
	theTypingPicked = FALSE;
	theTypingPasteDue = FALSE;		// (G68)
	theTypingText.clear();
	GameWindow *keys = theTypingKeys;
	theTypingKeys = NULL;
	if( keys != NULL && TheWindowManager != NULL && TheWindowManager->winGetFocus() == keys )
		TheWindowManager->winSetFocus( NULL );
}

void HudTyping_begin( const HudTypingField &field, const IRegion2D &box, GameWindow *keys )
{
	if( theTypingOn && theTyping.id == field.id )
	{
		theTypingBox = box;		// clicked again: it stays open as it is
		return;
	}
	if( theTypingOn )
		HudTyping_commit();
	if( !field.get || !field.set )
		return;
	theTyping = field;
	const Int now = field.get();
	if( field.kind == HUD_TYPING_COLOUR )
		theTypingText = HudTyping_colourCode( now );
	else
		theTypingText.format( u"%d", now );
	theTypingPicked = TRUE;
	theTypingBox = box;
	theTypingUnseen = 0;
	theTypingSince = ::GetTickCount();
	theTypingOn = TRUE;
	theTypingKeys = keys;
	// the window it stands in takes the keyboard: its system callback says yes while a box is open
	if( keys != NULL && TheWindowManager != NULL )
		TheWindowManager->winSetFocus( keys );
	DEBUG_LOG(( "TYPING: box %d open on %ls\n", field.id, theTypingText.str() ));
}

Bool HudTyping_isOn( void )
{
	return theTypingOn;
}

Bool HudTyping_isFor( Int id )
{
	return theTypingOn && theTyping.id == id;
}

const HudTypingField *HudTyping_field( void )
{
	return theTypingOn ? &theTyping : NULL;
}

UnicodeString HudTyping_text( void )
{
	return theTypingText;
}

Bool HudTyping_isPicked( void )
{
	return theTypingOn && theTypingPicked;
}

Bool HudTyping_caretShown( void )
{
	if( !theTypingOn )
		return FALSE;
	return theEditTesting || ( ( ::GetTickCount() - theTypingSince ) / 530 ) % 2 == 0;
}

void HudTyping_setBox( const IRegion2D &box )
{
	if( !theTypingOn )
		return;
	theTypingBox = box;
	theTypingUnseen = 0;
}

Bool HudTyping_pressAt( Int x, Int y )
{
	if( !theTypingOn )
		return FALSE;
	if( editIn( theTypingBox, x, y ) )
		return TRUE;
	HudTyping_commit();
	return FALSE;
}

/// what is in the box as the field's value: a number kept to its range and rounded to its step; a colour's code, with or
/// without its '#', 3 of its digits (#F80 is #FF8800) or 6.  FALSE: nothing that can be put in
static Bool typingValue( const HudTypingField &field, const UnicodeString &text, Int *value )
{
	if( field.kind == HUD_TYPING_COLOUR )
	{
		Int digits[ 6 ];
		Int count = 0;
		for( Int i = 0; i < text.getLength(); i++ )
		{
			const WideChar c = text.getCharAt( i );
			Int d = -1;
			if( c >= u'0' && c <= u'9' )
				d = c - u'0';
			else if( c >= u'a' && c <= u'f' )
				d = 10 + ( c - u'a' );
			else if( c >= u'A' && c <= u'F' )
				d = 10 + ( c - u'A' );
			else if( c == u'#' && count == 0 )
				continue;
			if( d < 0 || count >= 6 )
				return FALSE;
			digits[ count++ ] = d;
		}
		if( count == 3 )
		{
			*value = ( ( digits[ 0 ] * 17 ) << 16 ) | ( ( digits[ 1 ] * 17 ) << 8 ) | ( digits[ 2 ] * 17 );
			return TRUE;
		}
		if( count != 6 )
			return FALSE;
		Int rgb = 0;
		for( Int i = 0; i < 6; i++ )
			rgb = ( rgb << 4 ) | digits[ i ];
		*value = rgb;
		return TRUE;
	}
	Int number = 0, count = 0;
	Bool negative = FALSE;
	for( Int i = 0; i < text.getLength(); i++ )
	{
		const WideChar c = text.getCharAt( i );
		// (2026-12-05 G14) a minus in front, for a number that goes below 0
		if( i == 0 && c == u'-' && field.lo < 0 )
		{
			negative = TRUE;
			continue;
		}
		if( c < u'0' || c > u'9' )
			return FALSE;
		if( number < 100000 )
			number = number * 10 + ( c - u'0' );
		count++;
	}
	if( count == 0 )
		return FALSE;
	if( negative )
		number = -number;
	number = MAX( field.lo, MIN( field.hi, number ) );
	number = field.lo + ( number - field.lo + field.step / 2 ) / field.step * field.step;
	*value = MIN( field.hi, number );
	return TRUE;
}

void HudTyping_commit( void )
{
	if( !theTypingOn )
		return;
	const HudTypingField field = theTyping;		// a copy: what it puts in may open another box
	const UnicodeString text = theTypingText;
	const Bool untouched = theTypingPicked;
	typingEnd();
	Int value = 0;
	if( untouched || !typingValue( field, text, &value ) )
	{
		DEBUG_LOG(( "TYPING: box %d shut, nothing put in\n", field.id ));
		return;
	}
	field.set( value );
	DEBUG_LOG(( "TYPING: box %d put in %d (0x%06X)\n", field.id, value, value ));
}

void HudTyping_cancel( void )
{
	if( !theTypingOn )
		return;
	DEBUG_LOG(( "TYPING: box %d left as it was\n", theTyping.id ));
	typingEnd();
}

/// the character a key types: the keypad's digits, and the top row's without Shift, whatever the keyboard's layout
/// (French keyboards need Shift for them); the rest as the game's keyboard table has it
static WideChar typingChar( UnsignedByte key, Int state )
{
	const Bool shift = BitTest( state, KEY_STATE_SHIFT );
	switch( key )
	{
		case KEY_KP0: return u'0';
		case KEY_KP1: return u'1';
		case KEY_KP2: return u'2';
		case KEY_KP3: return u'3';
		case KEY_KP4: return u'4';
		case KEY_KP5: return u'5';
		case KEY_KP6: return u'6';
		case KEY_KP7: return u'7';
		case KEY_KP8: return u'8';
		case KEY_KP9: return u'9';
		default: break;
	}
	if( !shift )
	{
		switch( key )
		{
			case KEY_0: return u'0';
			case KEY_1: return u'1';
			case KEY_2: return u'2';
			case KEY_3: return u'3';
			case KEY_4: return u'4';
			case KEY_5: return u'5';
			case KEY_6: return u'6';
			case KEY_7: return u'7';
			case KEY_8: return u'8';
			case KEY_9: return u'9';
			default: break;
		}
	}
	WideChar c = 0;
	if( TheKeyboard != NULL )
		c = TheKeyboard->getPrintableKey( key, shift ? 1 : 0 );
	if( c == 0 )
	{
		// no table: where a US keyboard has them
		switch( key )
		{
			case KEY_A: return u'a';
			case KEY_B: return u'b';
			case KEY_C: return u'c';
			case KEY_D: return u'd';
			case KEY_E: return u'e';
			case KEY_F: return u'f';
			case KEY_3: return shift ? u'#' : u'3';
			default: break;
		}
	}
	return c;
}

//-------------------------------------------------------------------------------------------------
// (G68, 2026-12-16) Windows'
// clipboard in an open box: Ctrl+C
// (or Ctrl+Insert) copies what
// is in it, Ctrl+X too and empties it, Ctrl+A picks it all; Ctrl+V (or Shift+Insert) puts the clipboard's code or number in at
// once, as Enter would - a colour's code with or without its '#' (or "0x"), 3 or 6 digits; a number's digits, a minus where it
// goes below 0, a '%' after it - and when it holds nothing the box can take, the box is left as it was.
//-------------------------------------------------------------------------------------------------
static void typingClipboardSet( const UnicodeString &text )
{
#ifdef _WIN32
	if( text.isEmpty() || !::OpenClipboard( NULL ) )
		return;
	::EmptyClipboard();
	const Int length = text.getLength();
	HGLOBAL memory = ::GlobalAlloc( GMEM_MOVEABLE, (SIZE_T)( length + 1 ) * sizeof( WCHAR ) );
	WCHAR *out = memory != NULL ? (WCHAR *)::GlobalLock( memory ) : NULL;
	if( out != NULL )
	{
		for( Int i = 0; i < length; i++ )
			out[ i ] = (WCHAR)text.getCharAt( i );
		out[ length ] = 0;
		::GlobalUnlock( memory );
		if( ::SetClipboardData( CF_UNICODETEXT, memory ) == NULL )
			::GlobalFree( memory );		// not taken: still ours to free
	}
	else if( memory != NULL )
		::GlobalFree( memory );
	::CloseClipboard();
	DEBUG_LOG(( "TYPING: box %d copied %ls\n", theTyping.id, text.str() ));
#else
	(void)text;
#endif
}

static UnicodeString typingClipboardGet( void )
{
	UnicodeString text;
#ifdef _WIN32
	if( !::IsClipboardFormatAvailable( CF_UNICODETEXT ) || !::OpenClipboard( NULL ) )
		return text;
	HANDLE memory = ::GetClipboardData( CF_UNICODETEXT );
	const WCHAR *in = memory != NULL ? (const WCHAR *)::GlobalLock( memory ) : NULL;
	if( in != NULL )
	{
		for( Int i = 0; in[ i ] != 0 && i < 64; i++ )		// a code or a number: its first letters are all that is looked at
			text.concat( (WideChar)in[ i ] );
		::GlobalUnlock( memory );
	}
	::CloseClipboard();
#endif
	return text;
}

/// the clipboard's text as the open box takes it ("#" and the code's digits; a number's), with its spaces and line ends round it
/// left out.  FALSE: nothing the box can put in
static Bool typingPasted( const UnicodeString &clip, UnicodeString *text )
{
	Int a = 0, b = clip.getLength();
	auto blank = []( WideChar c ) -> Bool { return c == u' ' || c == u'\t' || c == u'\r' || c == u'\n'; };
	while( a < b && blank( clip.getCharAt( a ) ) )
		a++;
	while( b > a && blank( clip.getCharAt( b - 1 ) ) )
		b--;
	text->clear();
	if( theTyping.kind == HUD_TYPING_COLOUR )
	{
		if( a < b && clip.getCharAt( a ) == u'#' )
			a++;
		else if( b - a > 2 && clip.getCharAt( a ) == u'0' && ( clip.getCharAt( a + 1 ) == u'x' || clip.getCharAt( a + 1 ) == u'X' ) )
			a += 2;
		text->concat( u'#' );
		for( Int i = a; i < b; i++ )
		{
			WideChar c = clip.getCharAt( i );
			if( c >= u'a' && c <= u'f' )
				c = (WideChar)( c - u'a' + u'A' );
			if( !( ( c >= u'0' && c <= u'9' ) || ( c >= u'A' && c <= u'F' ) ) )
				return FALSE;
			text->concat( c );
		}
	}
	else
	{
		if( b > a && clip.getCharAt( b - 1 ) == u'%' )
			b--;
		for( Int i = a; i < b; i++ )
		{
			const WideChar c = clip.getCharAt( i );
			if( !( ( c >= u'0' && c <= u'9' ) || ( c == u'-' && i == a ) ) )
				return FALSE;
			text->concat( c );
		}
	}
	Int value = 0;
	return typingValue( theTyping, *text, &value );
}

Bool HudTyping_key( UnsignedByte key, Int state )
{
	if( !theTypingOn )
		return FALSE;
	const Bool up = BitTest( state, KEY_STATE_UP );
	const Bool down = BitTest( state, KEY_STATE_DOWN );
	if( down )
		theTypingSince = ::GetTickCount();
	// (G68) what was pasted goes in as its key comes up (or as any other key comes first), so the key is all the box's
	if( theTypingPasteDue )
	{
		if( key == theTypingPasteKey && !up )
			return TRUE;		// still held: its repeats paste nothing more
		theTypingPasteDue = FALSE;
		HudTyping_commit();
		return TRUE;
	}
	// (G68) the clipboard's keys
	const Bool control = BitTest( state, KEY_STATE_CONTROL ) && !BitTest( state, KEY_STATE_ALT );
	const Bool shiftAlone = BitTest( state, KEY_STATE_SHIFT ) && !BitTest( state, KEY_STATE_CONTROL | KEY_STATE_ALT );
	if( ( control && ( key == KEY_C || key == KEY_X || key == KEY_A || key == KEY_V || key == KEY_INS ) ) || ( shiftAlone && key == KEY_INS ) )
	{
		if( !down )
			return TRUE;
		if( key == KEY_V || shiftAlone )
		{
			UnicodeString text;
			if( typingPasted( typingClipboardGet(), &text ) )
			{
				theTypingText = text;
				theTypingPicked = FALSE;
				theTypingPasteDue = TRUE;
				theTypingPasteKey = key;
				DEBUG_LOG(( "TYPING: box %d pasted %ls\n", theTyping.id, text.str() ));
			}
			else
				DEBUG_LOG(( "TYPING: box %d: nothing on the clipboard it takes\n", theTyping.id ));
			return TRUE;
		}
		if( key == KEY_A )
		{
			theTypingPicked = TRUE;
			return TRUE;
		}
		typingClipboardSet( theTypingText );		// Ctrl+C, Ctrl+Insert, Ctrl+X
		if( key == KEY_X )
		{
			theTypingText.clear();
			theTypingPicked = FALSE;
		}
		return TRUE;
	}
	switch( key )
	{
		// these act as the key comes up: its way down was the box's too, so nothing of it is left for the game or Edit Mode
		case KEY_ESC:
			if( up )
				HudTyping_cancel();
			return TRUE;
		case KEY_ENTER:
		case KEY_KPENTER:
		case KEY_TAB:
			if( up )
				HudTyping_commit();
			return TRUE;
		case KEY_BACKSPACE:
			if( down )
			{
				if( theTypingPicked )
					theTypingText.clear();
				else
					theTypingText.removeLastChar();
				theTypingPicked = FALSE;
			}
			return TRUE;
		case KEY_DEL:
			if( down )
			{
				theTypingText.clear();
				theTypingPicked = FALSE;
			}
			return TRUE;
		case KEY_LEFT:
		case KEY_RIGHT:
		case KEY_HOME:
		case KEY_END:
			if( down )
				theTypingPicked = FALSE;		// the value kept, to type on after it
			return TRUE;
		default:
			break;
	}
	if( !down || BitTest( state, KEY_STATE_CONTROL | KEY_STATE_ALT ) )
		return TRUE;
	const WideChar c = typingChar( key, state );
	if( theTyping.kind == HUD_TYPING_COLOUR )
	{
		const Bool hash = c == u'#';
		const Bool hex = ( c >= u'0' && c <= u'9' ) || ( c >= u'a' && c <= u'f' ) || ( c >= u'A' && c <= u'F' );
		if( !hash && !hex )
			return TRUE;
		if( theTypingPicked )
		{
			theTypingText.clear();
			theTypingPicked = FALSE;
		}
		const Bool hasHash = !theTypingText.isEmpty() && theTypingText.getCharAt( 0 ) == u'#';
		if( hash )
		{
			if( theTypingText.isEmpty() )
				theTypingText.concat( u'#' );
			return TRUE;
		}
		if( theTypingText.getLength() - ( hasHash ? 1 : 0 ) < 6 )
			theTypingText.concat( (WideChar)( c >= u'a' && c <= u'f' ? c - u'a' + u'A' : c ) );
		return TRUE;
	}
	// (2026-12-05 G14) a number that goes below 0 (the 3D card size) takes a minus in front
	if( theTyping.lo < 0 && ( key == KEY_MINUS || key == KEY_KPMINUS || c == u'-' ) )
	{
		if( theTypingPicked || theTypingText.isEmpty() )
		{
			theTypingText.clear();
			theTypingText.concat( u'-' );
			theTypingPicked = FALSE;
		}
		return TRUE;
	}
	if( c < u'0' || c > u'9' )
		return TRUE;
	if( theTypingPicked )
	{
		theTypingText.clear();
		theTypingPicked = FALSE;
	}
	if( theTypingText.getLength() < typingDigits( theTyping ) )
		theTypingText.concat( c );
	return TRUE;
}

void HudTyping_windowGone( GameWindow *window )
{
	// left as it was, and the keyboard given back if the window still has it
	if( theTypingOn && window != NULL && window == theTypingKeys )
		HudTyping_cancel();
}

void HudTyping_update( void )
{
	const MouseIO *io = TheMouse ? TheMouse->getMouseStatus() : NULL;
	const MouseButtonState left = io ? io->leftState : MBS_Up, right = io ? io->rightState : MBS_Up;
	const Bool pressed = ( left != MBS_Up && theTypingLeftWas == MBS_Up ) || ( right != MBS_Up && theTypingRightWas == MBS_Up );
	theTypingLeftWas = left;
	theTypingRightWas = right;
	if( !theTypingOn )
		return;
	// its box not drawn for a few pictures: what it stood in is gone
	if( ++theTypingUnseen > 3 )
	{
		HudTyping_cancel();
		return;
	}
	// a press anywhere but on it that no window of ours heard (the battlefield, the bar): what was typed goes in
	if( pressed && io != NULL && !editIn( theTypingBox, io->pos.x, io->pos.y ) )
		HudTyping_commit();
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-04) Edit Mode's typed numbers and colour codes.  Each window draws its own with one call -
	* editTypedValue for a number beside a slider, editTypedColour for a colour's code - which draws it as it is (lit faintly
	* under the pointer) or as the box while it is typed, and keeps where it stood in this picture: editHit finds it there
	* before anything else of its window, a click on it opens the box (editClick), a press anywhere else puts in what was
	* typed (editPress), and the keys go to it while it is open (hudEditInput).  What each one is - its range, its step, how
	* it is read and put in - is its HudTypingField (editSizeField and the others below). */
//-------------------------------------------------------------------------------------------------
enum { EDIT_TYPE_MAIN = 0, EDIT_TYPE_PIECE, EDIT_TYPE_GLASS, EDIT_TYPE_SOUNDS };		///< the window a typed spot stands in
struct EditTypeSpot
{
	Int layer;
	IRegion2D rect;
	HudTypingField field;
};
static std::vector< EditTypeSpot > theEditTypeSpots;	///< where the windows drew them in the last picture
static Int theEditTypeHover = -1;								///< the spot the pointer is on in this picture, -1 none

/// a typed value's id: its row's slider's hit (a colour's code, its own Default's), and whose it is (a piece, a button, an alarm)
static Int editTypeId( Int hit, Int which )
{
	return hit * 32 + ( which & 31 );
}

static void editTypeSpot( Int layer, const IRegion2D &rect, const HudTypingField &field )
{
	if( (Int)theEditTypeSpots.size() >= HIT_TYPE_END - HIT_TYPE_FIRST )
		return;
	EditTypeSpot spot;
	spot.layer = layer;
	spot.rect = rect;
	spot.field = field;
	theEditTypeSpots.push_back( spot );
}

/// the typed spot of a window under a point, -1 none
static Int editTypeSpotAt( Int layer, Int x, Int y )
{
	for( Int i = (Int)theEditTypeSpots.size() - 1; i >= 0; i-- )
		if( theEditTypeSpots[ i ].layer == layer && editIn( theEditTypeSpots[ i ].rect, x, y ) )
			return i;
	return -1;
}

/// how wide what is typed is with its caret and its "%"
static Int editTypingWidth( const EditLayout &g, GameFont *font, Int *lineH )
{
	const HudTypingField *field = HudTyping_field();
	const UnicodeString text = HudTyping_text();
	Int tw = 0, th = 0, fw = 0, fh = 0;
	if( !text.isEmpty() )
		editTextSize( text, font, 0, &tw, &th );
	if( field != NULL && field->suffix != NULL && field->suffix[ 0 ] != 0 )
		editTextSize( UnicodeString( field->suffix ), font, 0, &fw, &fh );
	if( lineH != NULL )
	{
		*lineH = MAX( th, fh );
		if( *lineH <= 0 )
		{
			Int w0 = 0;
			editTextSize( UnicodeString( u"0" ), font, 0, &w0, lineH );
		}
	}
	const Int caretW = MAX( 1, g.glass ? editDp( g.u, 2.5f ) : editPx( g.u, 2 ) );
	return tw + caretW + MAX( 1, editPx( g.u, 2 ) ) + fw;
}

/// what is typed in a box: from x (its left edge, align -1), round x (0) or up to x (1), centred on cy - still picked, on the
/// accent; the caret after it; the field's "%" after that, quieter
static void editTypingContent( const EditLayout &g, GameFont *font, Int x, Int cy, Int align )
{
	const HudTypingField *field = HudTyping_field();
	if( field == NULL || TheDisplay == NULL )
		return;
	const EditGlassInk k = editGlassInk( g.look );
	const EditPalette &c = *theEditColors;
	const UnicodeString text = HudTyping_text();
	const UnicodeString suffix( field->suffix != NULL ? field->suffix : u"" );
	Int lineH = 0, tw = 0, th = 0;
	const Int groupW = editTypingWidth( g, font, &lineH );
	if( !text.isEmpty() )
		editTextSize( text, font, 0, &tw, &th );
	const Int caretW = MAX( 1, g.glass ? editDp( g.u, 2.5f ) : editPx( g.u, 2 ) );
	const Int left = align < 0 ? x : ( align == 0 ? x - groupW / 2 : x - groupW );
	if( HudTyping_isPicked() && tw > 0 )
	{
		const Int pad = MAX( 1, editPx( g.u, 2 ) );
		const IRegion2D pick = editRect( left - pad, cy - lineH / 2, tw + 2 * pad, lineH );
		if( g.glass )
			editRoundFill( pick, (Real)editDp( g.u, 5 ), editAlpha( (UnsignedInt)k.accent, 150 ) );
		else
			editFill( pick, c.fieldFill );
	}
	if( tw > 0 )
	{
		if( g.glass )
			editGlassText( text, font, left, cy, k.ink, -1 );
		else
			editText( text, font, left, cy, c.text, -1 );
	}
	if( HudTyping_caretShown() )
	{
		const Int ch = MAX( 4, lineH * 8 / 10 );
		TheDisplay->drawFillRect( left + tw + MAX( 1, editPx( g.u, 1 ) ), cy - ch / 2, caretW, ch, g.glass ? k.ink : c.gold );
	}
	if( !suffix.isEmpty() )
	{
		const Int at = left + tw + caretW + MAX( 1, editPx( g.u, 2 ) );
		if( g.glass )
			editGlassText( suffix, font, at, cy, k.sub, -1 );
		else
			editText( suffix, font, at, cy, c.textDim, -1 );
	}
}

/// a value a click types, as it stands: its words at x (as editText's align), lit faintly under the pointer; or, while it is
/// typed, its box - a well with the gold line in the glass, a field with the gold rim in the plain windows - with what is
/// typed in it.  What it covers, for the press
static IRegion2D editTypingDraw( const EditLayout &g, Int id, const UnicodeString &shown, GameFont *font, Int x, Int cy, Color ink,
																 Int align, Bool hover )
{
	const Bool typing = HudTyping_isFor( id );
	Int sw = 0, sh = 0;
	editTextSize( shown, font, 0, &sw, &sh );
	if( sh <= 0 )
		sh = editPx( g.u, 16 );
	Int lineH = sh;
	const Int contentW = typing ? MAX( sw, editTypingWidth( g, font, &lineH ) ) : sw;
	const Int left = align < 0 ? x : ( align == 0 ? x - contentW / 2 : x - contentW );
	// close round it: a slider's arrow stands a few pixels from its number
	const Int padX = g.glass ? editDp( g.u, 6 ) : editPx( g.u, 5 );
	const Int boxH = g.glass ? MAX( sh + editDp( g.u, 6 ), editDp( g.u, 30 ) ) : sh + editPx( g.u, 6 );
	const IRegion2D box = editRect( left - padX, cy - boxH / 2, contentW + 2 * padX, boxH );
	if( !typing )
	{
		if( hover )
		{
			if( g.glass )
				editGlassBox( GLASS_BUTTON, g.look, box, (Real)( boxH / 2 ) );
			else
				editRim( box, 1, theEditColors->fieldRim );
		}
		if( g.glass )
			editGlassText( shown, font, x, cy, ink, align );
		else
			editText( shown, font, x, cy, ink, align );
		return box;
	}
	if( g.glass )
		editGlassBox( GLASS_WELL, g.look, box, (Real)( boxH / 2 ), TRUE );
	else
	{
		editFill( box, theEditColors->field );
		editRim( box, 1, theEditColors->gold );
	}
	editTypingContent( g, font, align < 0 ? left : ( align == 0 ? x : left + contentW ), cy, align );
	HudTyping_setBox( box );
	return box;
}

/// a number beside a slider that a click types: drawn by editTypingDraw, and kept where it stood for the next press.  One
/// call is all a row needs, in place of the editGlassText / editText that wrote its number
static void editTypedValue( const EditLayout &g, Int layer, const HudTypingField &field, const UnicodeString &shown, GameFont *font,
														Int x, Int cy, Color ink, Int align )
{
	const Bool hover = theEditTypeHover == (Int)theEditTypeSpots.size();
	const IRegion2D rect = editTypingDraw( g, field.id, shown, font, x, cy, ink, align, hover );
	editTypeSpot( layer, rect, field );
}

/// a colour's code field's width: its swatch, "#RRGGBB" and its margins
static Int editColourCodeWidth( Real u, Bool glass )
{
	if( glass )
		return editDp( u, 12 + 16 + 10 + 14 ) + editTextWidth( UnicodeString( u"#DDDDDD" ), editGlassFont( u, 20.0f, 700 ) );
	return editPx( u, 6 + 12 + 6 + 8 ) + editTextWidth( UnicodeString( u"#DDDDDD" ), editFont( u, 14, FALSE ) );
}

/// a colour's code, "#RRGGBB", that a click types.  'well': in a small field of its own at 'box' (a well in the glass, a
/// field in the plain windows, the gold line under the pointer and while it is typed) with a swatch of the colour at its
/// left - a box editColourCodeWidth wide and dp(34) / a check box's height tall; otherwise only the code, at the right end
/// of 'box' (inside another control's box, as the theme's).  One call is all a colour picker needs
static void editTypedColour( const EditLayout &g, Int layer, const IRegion2D &box, const HudTypingField &field, Bool well )
{
	const Int index = (Int)theEditTypeSpots.size();
	const Bool hover = theEditTypeHover == index;
	GameFont *font = g.glass ? editGlassFont( g.u, 20.0f, 700 ) : editFont( g.u, 14, FALSE );
	const Int rgb = field.get ? field.get() : 0;
	const UnicodeString code = HudTyping_colourCode( rgb );
	const Int mid = ( box.lo.y + box.hi.y ) / 2;
	if( !well )
	{
		const Int x = box.hi.x - ( g.glass ? editDp( g.u, 12 ) : editPx( g.u, 6 ) );
		const Color ink = g.glass ? (Color)GlassLook_subInk( g.look ) : theEditColors->text;
		editTypeSpot( layer, editTypingDraw( g, field.id, code, font, x, mid, ink, 1, hover ), field );
		return;
	}
	const Bool typing = HudTyping_isFor( field.id );
	const Int h = box.hi.y - box.lo.y;
	if( g.glass )
		editGlassBox( GLASS_WELL, g.look, box, (Real)( h / 2 ), hover || typing );
	else
	{
		editFill( box, theEditColors->field );
		editRim( box, 1, hover || typing ? theEditColors->gold : theEditColors->fieldRim );
	}
	const Int chipW = g.glass ? editDp( g.u, 16 ) : editPx( g.u, 12 );
	const IRegion2D chip = editRect( box.lo.x + ( g.glass ? editDp( g.u, 12 ) : editPx( g.u, 6 ) ), mid - chipW / 2, chipW, chipW );
	const Color swatch = GameMakeColor( ( rgb >> 16 ) & 255, ( rgb >> 8 ) & 255, rgb & 255, 255 );
	if( g.glass )
		editRoundFill( chip, (Real)editDp( g.u, 4 ), swatch );
	else
	{
		editFill( chip, swatch );
		editRim( chip, 1, GameMakeColor( 0, 0, 0, 255 ) );
	}
	const Int textX = chip.hi.x + ( g.glass ? editDp( g.u, 10 ) : editPx( g.u, 6 ) );
	if( typing )
	{
		editTypingContent( g, font, textX, mid, -1 );
		HudTyping_setBox( box );
	}
	else if( g.glass )
		editGlassText( code, font, textX, mid, editGlassInk( g.look ).ink, -1 );
	else
		editText( code, font, textX, mid, theEditColors->text, -1 );
	editTypeSpot( layer, box, field );
}

/// (2026-12-04) what each of Edit Mode's typed values is: its id, its range and step, how it is read and put in
static HudTypingField editGridField( void )
{
	return HudTyping_number( editTypeId( HIT_GRID_TRACK, 0 ), HUD_GRID_MIN, HUD_GRID_MAX, 10, u"",
		[]() { return HudLayout_gridSpacing(); }, []( Int v ) { HudLayout_setGridSpacing( v ); } );
}

/// (2026-12-05) every percent typed is kept as it is typed, in steps of 1%
static HudTypingField editSizeField( Int piece )
{
	return HudTyping_number( editTypeId( HIT_SIZE_TRACK, piece ), HUD_SIZE_MIN_PERCENT, HUD_SIZE_MAX_PERCENT, 1, u"%",
		[ piece ]() { return REAL_TO_INT_FLOOR( HudLayout_get( piece ).scale * 100.0f + 0.5f ); },
		[ piece ]( Int v ) { HudPlacement place = HudLayout_get( piece ); place.scale = v / 100.0f; HudLayout_set( piece, place ); } );
}

/// a piece's own slide down (0-2), or the big button's (HUD_DROP_ALL), or (2026-12-05) the Talking Head window's
/// (HUD_DROP_TALKING_HEAD_WINDOW)
static HudTypingField editDropField( Int which )
{
	return HudTyping_number( editTypeId( which == HUD_DROP_ALL ? HIT_DROP_ALL_TRACK : HIT_DROP_TRACK, which ), HUD_DROP_MIN_PERCENT,
		HUD_DROP_MAX_PERCENT, 1, u"%", [ which ]() { return HudDrop_percent( which ); }, [ which ]( Int v ) { HudDrop_setPercent( which, v ); } );
}

/// (2026-12-05) the slide a piece's own window sets: the three bars' (0-2), the Talking Head window's
/// (HUD_DROP_TALKING_HEAD_WINDOW:
/// it had none before); -1 none
static Int editDropOf( Int element )
{
	if( element >= HUD_ELEMENT_MINIMAP && element <= HUD_ELEMENT_SELECTION_BAR )
		return element;
	return element == HUD_ELEMENT_TALKING_HEAD ? (Int)HUD_DROP_TALKING_HEAD_WINDOW : -1;
}

/// ...and its row's name: the Talking Head window slides to the left
static const WideChar *editDropLabel( Int element )
{
	return element == HUD_ELEMENT_TALKING_HEAD ? u"Slide Left" : u"Slide Down";
}

static HudTypingField editSuperweaponCellsField( void )
{
	return HudTyping_number( editTypeId( HIT_SW_CELLS_TRACK, 0 ), 1, HUD_SUPERWEAPON_CELLS_MAX, 1, u"",
		[]() { return HudSuperweapons_cells(); }, []( Int v ) { HudSuperweapons_setCells( v ); } );
}

/// (2026-12-04 G4) the Superweapon Timers' Per Row, Rows and Padding, typed like Timers
static HudTypingField editSuperweaponColumnsField( void )
{
	return HudTyping_number( editTypeId( HIT_SW_COLUMNS_TRACK, 0 ), 1, HUD_SUPERWEAPON_COLUMNS_MAX, 1, u"",
		[]() { return HudSuperweapons_columns(); }, []( Int v ) { HudSuperweapons_setColumns( v ); } );
}

static HudTypingField editSuperweaponRowsField( void )
{
	return HudTyping_number( editTypeId( HIT_SW_ROWS_TRACK, 0 ), 1, HUD_SUPERWEAPON_ROWS_MAX, 1, u"",
		[]() { return HudSuperweapons_rows(); }, []( Int v ) { HudSuperweapons_setRows( v ); } );
}

static HudTypingField editSuperweaponPaddingField( void )
{
	return HudTyping_number( editTypeId( HIT_SW_PAD_TRACK, 0 ), 0, HUD_SUPERWEAPON_PADDING_MAX, 1, u"%",
		[]() { return HudSuperweapons_padding(); }, []( Int v ) { HudSuperweapons_setPadding( v ); } );
}

static HudTypingField editLogoOpacityField( void )
{
	return HudTyping_number( editTypeId( HIT_LOGO_OPACITY_TRACK, 0 ), 0, 100, 1, u"%",
		[]() { return HudLogo_opacity(); }, []( Int v ) { HudLogo_setOpacity( v ); } );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05 G13) the Production Queue window's four slides, settings like the superweapon
	* tray's: Per Row, Rows, Padding and Number size, each slid, stepped with its arrows a step
	* at a time, or typed, as the Superweapon Timers' */
//-------------------------------------------------------------------------------------------------
enum { EDIT_PQ_SLIDES = 5 };
static_assert( (Int)HIT_PQ_END - (Int)HIT_PQ_FIRST == 3 * (Int)EDIT_PQ_SLIDES, "each slide has three hit spots" );
struct EditPqSlide
{
	const WideChar *label;
	Int lo, hi;
	const WideChar *unit;
};
static const EditPqSlide theEditPqSlides[ EDIT_PQ_SLIDES ] =
{
	{ u"Per Row", 1, HUD_PRODUCTION_COLUMNS_MAX, u"" },
	{ u"Rows", 1, HUD_PRODUCTION_ROWS_MAX, u"" },
	{ u"Padding", 0, HUD_PRODUCTION_PADDING_MAX, u"%" },
	{ u"Number size", HUD_PRODUCTION_NUMBER_MIN, HUD_PRODUCTION_NUMBER_MAX, u"%" },
	{ u"3D card size", -HUD_PRODUCTION_CARD_SIZE_MAX, HUD_PRODUCTION_CARD_SIZE_MAX, u"%" },		// (G14) 0 today's, +100 30% bigger
};
static Int theEditPqDrag = 0;		///< the slide a DRAG_PQ_SLIDE drags

static Int editPqGet( Int slide )
{
	switch( slide )
	{
		case 0: return HudProduction_columns();
		case 1: return HudProduction_rows();
		case 2: return HudProduction_padding();
		case 3: return HudProduction_numberSize();
		default: return HudProduction_cardSize();
	}
}

static void editPqSet( Int slide, Int value )
{
	switch( slide )
	{
		case 0: HudProduction_setColumns( value ); break;
		case 1: HudProduction_setRows( value ); break;
		case 2: HudProduction_setPadding( value ); break;
		case 3: HudProduction_setNumberSize( value ); break;
		default: HudProduction_setCardSize( value ); break;
	}
}

/// where on its track the slide stands, 0 to 1
static Real editPqAt( Int slide )
{
	const EditPqSlide &d = theEditPqSlides[ slide ];
	return d.hi > d.lo ? ( editPqGet( slide ) - d.lo ) / (Real)( d.hi - d.lo ) : 0.0f;
}

static HudTypingField editPqField( Int slide )
{
	const EditPqSlide &d = theEditPqSlides[ slide ];
	return HudTyping_number( editTypeId( HIT_PQ_FIRST + 3 * slide + 1, 0 ), d.lo, d.hi, 1, d.unit,
		[ slide ]() { return editPqGet( slide ); }, [ slide ]( Int v ) { editPqSet( slide, v ); } );
}

/// its number as the window writes it: "4", "100%"; (G14) one that goes below 0 with its sign, "+30%"
static UnicodeString editPqText( Int slide )
{
	UnicodeString text;
	if( theEditPqSlides[ slide ].lo < 0 && editPqGet( slide ) > 0 )
		text.format( u"+%d%%", editPqGet( slide ) );
	else if( theEditPqSlides[ slide ].unit[ 0 ] != 0 )
		text.format( u"%d%%", editPqGet( slide ) );
	else
		text.format( u"%d", editPqGet( slide ) );
	return text;
}

//-------------------------------------------------------------------------------------------------
// (G61) 2026-12-14: a pair of colours picked in one block (EDIT_PAIR_POWER, the power bar's capacity and what is used;
// EDIT_PAIR_GAUGE, the Strike Groups gauge and its Aurora's outline), and the gauge window's rows
//-------------------------------------------------------------------------------------------------
static Int theEditPairWhich[ EDIT_PAIRS ] = { 0, 0, 0 };		///< the swatch picked in each block, the one the slides change
static Int theEditPairDrag = 0;													///< the block a DRAG_PAIR_HUE or _SHADE drags
static Int theEditGaugeDrag = 0;												///< the row a DRAG_GAUGE_SLIDE drags

static const WideChar *editPairTitle( Int pair )
{
	if( pair == EDIT_PAIR_PROMO )
		return u"Light Colours";		// (G69)
	return pair == EDIT_PAIR_POWER ? u"Power Bar" : u"Colours";
}

static const WideChar *editPairName( Int pair, Int which )
{
	static const WideChar *const names[ EDIT_PAIRS ][ 2 ] = { { u"Capacity", u"Used" }, { u"Gauge", u"Outline" }, { u"Path", u"Frames" } };
	return names[ pair >= 0 && pair < EDIT_PAIRS ? pair : EDIT_PAIR_GAUGE ][ which ? 1 : 0 ];
}

static Int editPairShown( Int pair, Int which )
{
	if( pair == EDIT_PAIR_PROMO )
		return Promotions_shownRgb( which );		// (G69) the path's glow and the frame lights
	return pair == EDIT_PAIR_POWER ? PowerBar_shownRgb( which ) : StrikeGauge_shownRgb( which );
}

static Bool editPairAnyOwn( Int pair )
{
	if( pair == EDIT_PAIR_PROMO )
		return Promotions_ownColours();
	return pair == EDIT_PAIR_POWER ? PowerBar_ownColours() : StrikeGauge_ownColours();
}

static void editPairDefaults( Int pair )
{
	if( pair == EDIT_PAIR_POWER )
		PowerBar_defaultColours();
	else if( pair == EDIT_PAIR_PROMO )
		Promotions_defaultColours();		// (G69) both the theme's again
	else
		StrikeGauge_defaultColours();
}

static Int editPairHue( Int pair, Int which )
{
	if( pair == EDIT_PAIR_PROMO )
		return Promotions_colourHue( which );
	return pair == EDIT_PAIR_POWER ? PowerBar_colourHue( which ) : StrikeGauge_colourHue( which );
}

static Real editPairShade( Int pair, Int which )
{
	if( pair == EDIT_PAIR_PROMO )
		return Promotions_colourShade( which );
	return pair == EDIT_PAIR_POWER ? PowerBar_colourShade( which ) : StrikeGauge_colourShade( which );
}

static void editPairSetHueShade( Int pair, Int which, Int hue, Real shade )
{
	if( pair == EDIT_PAIR_POWER )
		PowerBar_setColourHueShade( which, hue, shade );
	else if( pair == EDIT_PAIR_PROMO )
		Promotions_setColourHueShade( which, hue, shade );
	else
		StrikeGauge_setColourHueShade( which, hue, shade );
}

static void editPairSetRgb( Int pair, Int which, Int rgb )
{
	if( pair == EDIT_PAIR_POWER )
		PowerBar_setColour( which, rgb );
	else if( pair == EDIT_PAIR_PROMO )
		Promotions_setColour( which, rgb );
	else
		StrikeGauge_setColour( which, rgb );
}

/// the picked colour's code, typed with a click (2026-12-04:
/// every colour picker shows its code and takes a typed one)
static HudTypingField editPairCodeField( Int pair )
{
	const Int which = theEditPairWhich[ pair ];
	return HudTyping_colour( editTypeId( HIT_PAIR_FIRST + pair * EDIT_PAIR_HITS + PAIR_HIT_DEFAULT, which ),
		[ pair, which ]() { return editPairShown( pair, which ); }, [ pair, which ]( Int rgb ) { editPairSetRgb( pair, which, rgb ); } );
}

/// the gauge window's rows: their words, what kind of row, and the numbers they run between
struct EditGaugeRowInfo
{
	const WideChar *label;
	Int kind;
	Int lo, hi;
};
static const EditGaugeRowInfo theEditGaugeRows[ EDIT_GAUGE_ROWS ] =
{
	{ u"Look", GAUGE_KIND_CHOICE, 0, STRIKE_GAUGE_LOOKS - 1 },
	{ u"Show", GAUGE_KIND_CHOICE, 0, STRIKE_GAUGE_SHOWS - 1 },								// (G64) when it stands
	{ u"Countdown voice", GAUGE_KIND_CHOICE, 0, 0 },												// (G66) its many: editGaugeRowHi
	{ u"Auroras per group", GAUGE_KIND_CHOICE, 1, STRIKE_GAUGE_PLANES_MAX },		// what Ctrl+Shift+P deals out
	{ u"Aurora", GAUGE_KIND_CHOICE, 0, STRIKE_GAUGE_ICONS - 1 },
	{ u"Aurora opacity", GAUGE_KIND_SLIDE, 0, 100 },
	{ u"Outline round the Aurora", GAUGE_KIND_TICK, 0, 1 },
	{ u"Same glass as the HUD", GAUGE_KIND_TICK, 0, 1 },
	{ u"Glass look", GAUGE_KIND_CHOICE, 0, GLASS_LOOKS - 1 },
	{ u"Edge bending", GAUGE_KIND_CHOICE, 0, GLASS_BENDINGS - 1 },
	{ u"Dark layer", GAUGE_KIND_SLIDE, 0, 100 },
	{ u"Dark edge", GAUGE_KIND_SLIDE, 0, 100 },
	{ u"Frost", GAUGE_KIND_SLIDE, 0, 100 },
	{ u"Frost edge", GAUGE_KIND_SLIDE, 0, 100 },
};

/// (G69) the General's Promotions window's rows (EditPromoRow)
static const EditGaugeRowInfo theEditPromoRows[ EDIT_PROMO_ROWS ] =
{
	{ u"Path glow", GAUGE_KIND_TICK, 0, 1 },
	{ u"Glow strength", GAUGE_KIND_SLIDE, 0, 100 },
	{ u"Frame lights", GAUGE_KIND_CHOICE, 0, PROMO_LIGHTS_MODES - 1 },
	{ u"Lights strength", GAUGE_KIND_SLIDE, 0, 100 },
	{ u"Lights speed", GAUGE_KIND_SLIDE, PROMO_SPEED_MIN_PERCENT, PROMO_SPEED_MAX_PERCENT },
	{ u"Star size", GAUGE_KIND_SLIDE, PROMO_STAR_MIN_PERCENT, PROMO_STAR_MAX_PERCENT },
	{ u"Glow on promotion", GAUGE_KIND_TICK, 0, 1 },
	{ u"Sound on promotion", GAUGE_KIND_TICK, 0, 1 },
	{ u"Pulse while points are left", GAUGE_KIND_TICK, 0, 1 },
};

/// (G69) the picked piece's window has the General's Promotions window's rows in the gauge's places, not the gauge's
static Bool editRowsPromo( void )
{
	return theEditSelected == HUD_ELEMENT_PROMOTIONS;
}

/// a row's words, its kind and the numbers it runs between: the gauge's, or the promotions window's
static const EditGaugeRowInfo &editGaugeInfo( Int row )
{
	static const EditGaugeRowInfo none = { u"", GAUGE_KIND_TICK, 0, 1 };
	if( editRowsPromo() )
		return row >= 0 && row < EDIT_PROMO_ROWS ? theEditPromoRows[ row ] : none;
	return row >= 0 && row < EDIT_GAUGE_ROWS ? theEditGaugeRows[ row ] : none;
}

/// (G69) how many rows the window has, the row its pair of colours stands after, and that pair's block
static Int editRowsCount( void )
{
	return editRowsPromo() ? (Int)EDIT_PROMO_ROWS : (Int)EDIT_GAUGE_ROWS;
}

static Int editRowsPairAfter( void )
{
	return editRowsPromo() ? (Int)PROMO_ROW_SPEED : (Int)GAUGE_ROW_OUTLINE;
}

static Int editRowsPair( void )
{
	return editRowsPromo() ? (Int)EDIT_PAIR_PROMO : (Int)EDIT_PAIR_GAUGE;
}

/// (G69) the Frame lights row's words
static const WideChar *editPromoLightsWord( Int mode )
{
	static const WideChar *const words[ PROMO_LIGHTS_MODES ] = { u"Running", u"Still", u"Off" };
	return words[ mode >= 0 && mode < PROMO_LIGHTS_MODES ? mode : 0 ];
}

static Int editPromoGet( Int row )
{
	switch( row )
	{
		case PROMO_ROW_PATH_GLOW:					return Promotions_pathGlow() ? 1 : 0;
		case PROMO_ROW_GLOW_STRENGTH:			return Promotions_glowStrength();
		case PROMO_ROW_FRAME_LIGHTS:			return Promotions_frameLights();
		case PROMO_ROW_LIGHTS_STRENGTH:		return Promotions_lightsStrength();
		case PROMO_ROW_SPEED:							return Promotions_speed();
		case PROMO_ROW_STAR_SIZE:					return Promotions_starSize();
		case PROMO_ROW_RANK_GLOW:					return Promotions_rankUpGlow() ? 1 : 0;
		case PROMO_ROW_RANK_SOUND:				return Promotions_rankUpSound() ? 1 : 0;
		case PROMO_ROW_PULSE:							return Promotions_unspentPulse() ? 1 : 0;
	}
	return 0;
}

static void editPromoSet( Int row, Int value )
{
	switch( row )
	{
		case PROMO_ROW_PATH_GLOW:					Promotions_setPathGlow( value != 0 ); break;
		case PROMO_ROW_GLOW_STRENGTH:			Promotions_setGlowStrength( value ); break;
		case PROMO_ROW_FRAME_LIGHTS:			Promotions_setFrameLights( value ); break;
		case PROMO_ROW_LIGHTS_STRENGTH:		Promotions_setLightsStrength( value ); break;
		case PROMO_ROW_SPEED:							Promotions_setSpeed( value ); break;
		case PROMO_ROW_STAR_SIZE:					Promotions_setStarSize( value ); break;
		case PROMO_ROW_RANK_GLOW:					Promotions_setRankUpGlow( value != 0 ); break;		// seen as it is turned on
		case PROMO_ROW_RANK_SOUND:				Promotions_setRankUpSound( value != 0 ); break;		// heard as it is turned on
		case PROMO_ROW_PULSE:							Promotions_setUnspentPulse( value != 0 ); break;	// seen a moment as it is turned on
	}
}

static Int editGaugeGet( Int row )
{
	if( editRowsPromo() )
		return editPromoGet( row );		// (G69)
	switch( row )
	{
		case GAUGE_ROW_LOOK:				return StrikeGauge_look();
		case GAUGE_ROW_SHOW:				return StrikeGauge_show();		// (G64)
		case GAUGE_ROW_VOICE:				return StrikeGauge_voice();		// (G66)
		case GAUGE_ROW_PLANES:			return StrikeGauge_planesPerGroup();
		case GAUGE_ROW_ICON:				return StrikeGauge_icon();
		case GAUGE_ROW_OPACITY:			return StrikeGauge_iconOpacity();
		case GAUGE_ROW_OUTLINE:			return StrikeGauge_outline() ? 1 : 0;
		case GAUGE_ROW_SAME_GLASS:	return StrikeGauge_ownGlass() ? 0 : 1;
		case GAUGE_ROW_GLASS_LOOK:	return StrikeGauge_glass( STRIKE_GAUGE_GLASS_LOOK );
		case GAUGE_ROW_BENDING:			return StrikeGauge_glass( STRIKE_GAUGE_GLASS_BENDING );
		case GAUGE_ROW_DARK:				return StrikeGauge_glass( STRIKE_GAUGE_GLASS_DARK );
		case GAUGE_ROW_DARK_EDGE:		return StrikeGauge_glass( STRIKE_GAUGE_GLASS_DARK_EDGE );
		case GAUGE_ROW_FROST:				return StrikeGauge_glass( STRIKE_GAUGE_GLASS_FROST );
		case GAUGE_ROW_FROST_EDGE:	return StrikeGauge_glass( STRIKE_GAUGE_GLASS_FROST_EDGE );
	}
	return 0;
}

/// (G66) a row's highest: the countdown voices' as many as Data\Voices\Countdowns has
static Int editGaugeRowHi( Int row )
{
	if( !editRowsPromo() && row == GAUGE_ROW_VOICE )
		return MAX( 0, CountdownVoices_count() - 1 );
	return editGaugeInfo( row ).hi;
}

static void editGaugeSet( Int row, Int value )
{
	if( row < 0 || row >= editRowsCount() )
		return;
	const EditGaugeRowInfo &info = editGaugeInfo( row );
	const Int hi = editGaugeRowHi( row );
	value = value < info.lo ? info.lo : ( value > hi ? hi : value );
	if( editRowsPromo() )
	{
		editPromoSet( row, value );		// (G69)
		return;
	}
	switch( row )
	{
		case GAUGE_ROW_LOOK:				StrikeGauge_setLook( value ); break;
		case GAUGE_ROW_SHOW:				StrikeGauge_setShow( value ); break;		// (G64)
		case GAUGE_ROW_VOICE:																						// (G66) heard as it is picked
			StrikeGauge_setVoice( value );
			StrikeVoice_previewPlay();
			break;
		case GAUGE_ROW_PLANES:			StrikeGauge_setPlanesPerGroup( value ); break;
		case GAUGE_ROW_ICON:				StrikeGauge_setIcon( value ); break;
		case GAUGE_ROW_OPACITY:			StrikeGauge_setIconOpacity( value ); break;
		case GAUGE_ROW_OUTLINE:			StrikeGauge_setOutline( value != 0 ); break;
		case GAUGE_ROW_SAME_GLASS:	StrikeGauge_setOwnGlass( value == 0 ); break;
		case GAUGE_ROW_GLASS_LOOK:	StrikeGauge_setGlass( STRIKE_GAUGE_GLASS_LOOK, value ); break;
		case GAUGE_ROW_BENDING:			StrikeGauge_setGlass( STRIKE_GAUGE_GLASS_BENDING, value ); break;
		case GAUGE_ROW_DARK:				StrikeGauge_setGlass( STRIKE_GAUGE_GLASS_DARK, value ); break;
		case GAUGE_ROW_DARK_EDGE:		StrikeGauge_setGlass( STRIKE_GAUGE_GLASS_DARK_EDGE, value ); break;
		case GAUGE_ROW_FROST:				StrikeGauge_setGlass( STRIKE_GAUGE_GLASS_FROST, value ); break;
		case GAUGE_ROW_FROST_EDGE:	StrikeGauge_setGlass( STRIKE_GAUGE_GLASS_FROST_EDGE, value ); break;
	}
}

/// a row's arrows: a slide a percent a click, the Auroras one more or less (1 to 10), a word the next round and round
static void editGaugeStep( Int row, Int dir )
{
	const EditGaugeRowInfo &info = editGaugeInfo( row );
	if( info.kind == GAUGE_KIND_SLIDE || ( !editRowsPromo() && row == GAUGE_ROW_PLANES ) )
	{
		editGaugeSet( row, editGaugeGet( row ) + dir );
		return;
	}
	const Int span = editGaugeRowHi( row ) - info.lo + 1;
	editGaugeSet( row, info.lo + ( ( ( editGaugeGet( row ) - info.lo + dir ) % span ) + span ) % span );
}

/// (G64) the Show row's words (STRIKE_GAUGE_SHOW_*): through the strike (the start), while it is prepared, or always
static const WideChar *editGaugeShowWord( Int show )
{
	static const WideChar *const words[ STRIKE_GAUGE_SHOWS ] = { u"During strike", u"Preparation only", u"Always" };
	return words[ show >= 0 && show < STRIKE_GAUGE_SHOWS ? show : 0 ];
}

/// a row's word or number as the window writes it
static UnicodeString editGaugeText( Int row )
{
	UnicodeString text;
	const Int value = editGaugeGet( row );
	if( editRowsPromo() )
	{
		// (G69) the Frame lights' word, a slide's percent
		if( row == PROMO_ROW_FRAME_LIGHTS )
			text = UnicodeString( editPromoLightsWord( value ) );
		else
			text.format( u"%d%%", value );
		return text;
	}
	switch( row )
	{
		case GAUGE_ROW_LOOK:
		{
			static const WideChar *const looks[ STRIKE_GAUGE_LOOKS ] = { u"Vertical bar", u"Horizontal bar", u"Number" };
			text = UnicodeString( looks[ value >= 0 && value < STRIKE_GAUGE_LOOKS ? value : 0 ] );
			break;
		}
		case GAUGE_ROW_SHOW:
			text = UnicodeString( editGaugeShowWord( value ) );
			break;
		case GAUGE_ROW_VOICE:		// (G66)
			text = UnicodeString( CountdownVoices_name( value ) );
			break;
		case GAUGE_ROW_PLANES:
			text.format( u"%d", value );
			break;
		case GAUGE_ROW_ICON:
			text = UnicodeString( value == STRIKE_GAUGE_ICON_CLEAR ? u"Clear" : u"Frosted" );
			break;
		case GAUGE_ROW_GLASS_LOOK:
			text.translate( AsciiString( GlassLook_name( value ) ) );
			break;
		case GAUGE_ROW_BENDING:
			text.translate( AsciiString( GlassLook_bendingName( value ) ) );
			break;
		default:
			text.format( u"%d%%", value );
			break;
	}
	return text;
}

/// a slide's percent, typed with a click (2026-12-04)
static HudTypingField editGaugeField( Int row )
{
	const EditGaugeRowInfo &info = editGaugeInfo( row );
	return HudTyping_number( editTypeId( HIT_GAUGE_FIRST + 3 * row + 1, 0 ), info.lo, info.hi, 1, u"%",
		[ row ]() { return editGaugeGet( row ); }, [ row ]( Int v ) { editGaugeSet( row, v ); } );
}

/// the window's rows: its own glass's only while it does not follow the HUD's
/// (one tick: with it the window has the HUD's design, without it one of its own)
static Bool editGaugeRowShown( Int row )
{
	if( editRowsPromo() )
		return row >= 0 && row < EDIT_PROMO_ROWS;		// (G69) all of them, always
	return row < GAUGE_ROW_GLASS_LOOK || StrikeGauge_ownGlass();
}

/// where a slide stands on its track, 0 to 1
static Real editGaugeAt( Int row )
{
	const EditGaugeRowInfo &info = editGaugeInfo( row );
	return info.hi > info.lo ? ( editGaugeGet( row ) - info.lo ) / (Real)( info.hi - info.lo ) : 0.0f;
}

/// (2026-12-05) the Command Bar's power figures in glass: their size and their backing's opacity, typed as the logo's
static HudTypingField editPowerSizeField( void )
{
	return HudTyping_number( editTypeId( HIT_POWER_SIZE_TRACK, 0 ), HUD_POWER_TEXT_MIN_PERCENT, HUD_POWER_TEXT_MAX_PERCENT, 1, u"%",
		[]() { return HudGlass_powerTextSize(); }, []( Int v ) { HudGlass_setPowerTextSize( v ); } );
}

static HudTypingField editPowerBackingField( void )
{
	return HudTyping_number( editTypeId( HIT_POWER_BACKING_TRACK, 0 ), 0, 100, 1, u"%",
		[]() { return HudGlass_powerBacking(); }, []( Int v ) { HudGlass_setPowerBacking( v ); } );
}

static HudTypingField editDarkLayerField( void )
{
	return HudTyping_number( editTypeId( HIT_GLASS_DARK_TRACK, 0 ), 0, 100, 1, u"%",
		[]() { return HudGlass_darkLayer(); }, []( Int v ) { HudGlass_setDarkLayer( v ); } );
}

static HudTypingField editFrostField( void )
{
	return HudTyping_number( editTypeId( HIT_GLASS_FROST_TRACK, 0 ), 0, 100, 1, u"%",
		[]() { return HudGlass_frost(); }, []( Int v ) { HudGlass_setFrost( v ); } );
}

/// (2026-12-05 G10c) how far in from the glass's edge the dark layer and the frost start, typed as they are
static HudTypingField editDarkEdgeField( void )
{
	return HudTyping_number( editTypeId( HIT_GLASS_DARK_EDGE_TRACK, 0 ), 0, 100, 1, u"%",
		[]() { return HudGlass_darkEdge(); }, []( Int v ) { HudGlass_setDarkEdge( v ); } );
}

static HudTypingField editFrostEdgeField( void )
{
	return HudTyping_number( editTypeId( HIT_GLASS_FROST_EDGE_TRACK, 0 ), 0, 100, 1, u"%",
		[]() { return HudGlass_frostEdge(); }, []( Int v ) { HudGlass_setFrostEdge( v ); } );
}

static HudTypingField editVolumeField( void )
{
	// heard at the new volume, as its arrows do
	return HudTyping_number( editTypeId( HIT_SOUND_VOL_TRACK, 0 ), 0, 100, 1, u"%", []() { return GlassSound_volume(); },
		[]( Int v ) { GlassSound_setVolume( v ); GlassSound_preview( GlassSound_slotSound( GLASS_SLOT_COMMAND_BAR ) ); } );
}

static Int editRgbOf( Color c )
{
	return (Int)( (UnsignedInt)c & 0x00FFFFFFu );
}

/// an alarm's colour: blinking on the bar while its window is up, as the slides make it
static HudTypingField editAlarmCodeField( Int alarm )
{
	return HudTyping_colour( editTypeId( HIT_ALARM_DEFAULT, alarm ), [ alarm ]() { return editRgbOf( HudAlarm_swatch( alarm ) ); },
		[ alarm ]( Int rgb ) { HudAlarm_setRgb( alarm, rgb ); editAlarmTouched( alarm ); } );
}

/// a small slide button's colour (the one it shows: its own, the theme's or the art's)
static HudTypingField editSlideCodeField( Int slide )
{
	return HudTyping_colour( editTypeId( HIT_SLIDE_DEFAULT, slide ), [ slide ]() { return editRgbOf( HudSlideButton_swatch( slide ) ); },
		[ slide ]( Int rgb ) { HudSlideButton_setRgb( slide, rgb ); } );
}

/// (2026-12-04 G4) a glass bar's own glass colour: the code of what its picker shows (the look's own tint until one is
/// picked); a typed code is that bar's colour exactly
static HudTypingField editGlassColourCodeField( Int element )
{
	return HudTyping_colour( editTypeId( HIT_GLASS_COLOUR_NONE, element ), [ element ]() { return editRgbOf( HudGlass_colourSwatch( element ) ); },
		[ element ]( Int rgb ) { HudGlass_setColour( element, rgb ); } );
}

/// the theme colour (the side's own on Side's Own)
static HudTypingField editThemeCodeField( void )
{
	return HudTyping_colour( editTypeId( HIT_COLOR_THEME, 0 ), []() { return HudColor_shownRgb( HUD_COLOR_THEME ); },
		[]( Int rgb ) { HudColor_setRgb( HUD_COLOR_THEME, rgb ); } );
}

//-------------------------------------------------------------------------------------------------
// Where everything is ------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
static void editClampOnScreen( IRegion2D *r, Int W, Int H )
{
	const Int w = r->hi.x - r->lo.x, h = r->hi.y - r->lo.y;
	Int x = r->lo.x, y = r->lo.y;
	if( x + w > W ) x = W - w;
	if( y + h > H ) y = H - h;
	if( x < 0 ) x = 0;
	if( y < 0 ) y = 0;
	*r = editRect( x, y, w, h );
}

/// (hud3b) where a small slide button's name stands in Edit Mode, its middle and size: over the button's box, or under it
/// where there is no room above; the Talking Head window's beside it on the right (over it, it crossed the window's
/// frame); kept on the screen
static void editSlideButtonNamePlace( Real u, Int W, Int b, const IRegion2D &r, const UnicodeString &name, Int *cx, Int *cy,
																			 Int *w, Int *h )
{
	if( editGlassOn() )
	{
		// (2026-12-04) Frosted Glass: the name on a pill, its size here, where the picture has each - the Talking Head
		// Button's over the Talking Head window, the Minimap Button's over its button a little to the left, the Command Bar
		// Button's beside the bar's right end, the Selection Bar Button's over its button a little to the right
		*w = editTextWidth( name, editGlassFont( u, 17.0f, 700 ) ) + editDp( u, 40 );
		*h = editDp( u, 42 );
		const Int bx = ( r.lo.x + r.hi.x ) / 2, by = ( r.lo.y + r.hi.y ) / 2;
		IRegion2D outer, inner;
		if( b == HUD_SLIDE_TALKING_HEAD && HudTalkingHead_rect( &outer, &inner ) )
		{
			*cx = ( outer.lo.x + outer.hi.x ) / 2 + ( outer.hi.x - outer.lo.x ) * 14 / 100;
			*cy = outer.lo.y - editDp( u, 9 ) - *h / 2;
			if( *cy - *h / 2 < 0 )
				*cy = outer.hi.y + editDp( u, 9 ) + *h / 2;
		}
		else if( b == 1 )
		{
			*cx = r.hi.x + editDp( u, 47 ) + *w / 2;
			*cy = by;
		}
		else
		{
			*cx = bx + ( b == 0 ? -editDp( u, 40 ) : ( b == 2 ? editDp( u, 70 ) : 0 ) );
			*cy = r.lo.y - editDp( u, b == 2 ? 17.0f : 10.0f ) - *h / 2;
			if( *cy - *h / 2 < 0 )
				*cy = r.hi.y + editDp( u, 10 ) + *h / 2;
		}
		*cx = MAX( *w / 2 + 2, MIN( W - *w / 2 - 2, *cx ) );
		return;
	}
	*w = *h = 0;
	editTextSize( name, editFont( u, 13, TRUE ), 0, w, h );
	*cy = r.lo.y - editPx( u, 6 ) - *h / 2;
	*cx = ( r.lo.x + r.hi.x ) / 2;
	if( b == HUD_SLIDE_TALKING_HEAD )
	{
		*cx = r.hi.x + editPx( u, 10 ) + *w / 2;
		*cy = ( r.lo.y + r.hi.y ) / 2;
	}
	else if( *cy - *h / 2 < 0 )
		*cy = r.hi.y + editPx( u, 6 ) + *h / 2;
	*cx = MAX( *w / 2 + 2, MIN( W - *w / 2 - 2, *cx ) );
}

/// (hud3b) a piece's small slide button with its box and its name, all of it: what the piece's own window is placed
/// clear of (the Talking Head's window covered its button and the name showed through it); FALSE when it has none
static Bool editSlideButtonArea( Real u, Int W, Int element, IRegion2D *area )
{
	const Int b = HudSlideButton_ofElement( element );
	IRegion2D r;
	if( b < 0 || !HudSlideButton_rect( b, &r ) )
		return FALSE;
	UnicodeString name;
	name.format( u"%s Button", HudSlideButton_name( b ) );
	Int cx = 0, cy = 0, w = 0, h = 0;
	editSlideButtonNamePlace( u, W, b, r, name, &cx, &cy, &w, &h );
	const IRegion2D box = editGrow( r, editPx( u, 3 ), editPx( u, 3 ) );
	area->lo.x = MIN( box.lo.x, cx - w / 2 );
	area->lo.y = MIN( box.lo.y, cy - h / 2 );
	area->hi.x = MAX( box.hi.x, cx + w / 2 );
	area->hi.y = MAX( box.hi.y, cy + h / 2 );
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-04) Frosted Glass: where everything is in the glass - the round 5 picture C's places (rb/edit5.py,
	* its pixels at 1440 lines turned into this screen's by editDp).  It fills everything the plain measure fills, so the
	* hits, the drags and the clicks are the same code; the list and the windows after the piece's are editMeasureMenus'. */
//-------------------------------------------------------------------------------------------------
static void editMeasureMenus( EditLayout *g );

static void editMeasureGlass( EditLayout *g )
{
	const Real u = g->u;
	const Int W = g->W, H = g->H;
	auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
	GameFont *tickFont = editGlassFont( u, 21.5f, 600 );

	// the two columns of tick boxes: the right one as far over as the longest name in the left one needs, the window as
	// wide as the right one's longest name needs, never narrower than the picture's 860
	Int nameW[ 2 ] = { 0, 0 };
	{
		auto measure = [ & ]( const Int *pieces, Int count )
		{
			for( Int i = 0; i < count; i++ )
				nameW[ i % 2 ] = MAX( nameW[ i % 2 ], editTextWidth( UnicodeString( HudLayout_label( pieces[ i ] ) ), tickFont ) );
		};
		measure( theEditBasicPieces, (Int)( sizeof( theEditBasicPieces ) / sizeof( theEditBasicPieces[ 0 ] ) ) );
		for( Int s = 0; s < 2; s++ )
			measure( theEditSections[ s ].pieces, theEditSections[ s ].count );
		nameW[ 1 ] = MAX( nameW[ 1 ], editTextWidth( UnicodeString( u"Advanced Options" ), tickFont ) );
		nameW[ 1 ] = MAX( nameW[ 1 ], editTextWidth( UnicodeString( u"Don't show tutorials" ), tickFont ) );
	}
	const Int box = dp( 28 );
	const Int nameIn = dp( 40 );			// the box and the gap before its name
	const Int rightX = MAX( dp( 470 ), dp( 34 ) + nameIn + nameW[ 0 ] + dp( 28 ) );
	const Int mainW = MAX( dp( 860 ), rightX + nameIn + nameW[ 1 ] + dp( 36 ) );
	const Int x0 = ( W - mainW ) / 2 + theEditMainShift.x;
	const Int y0 = dp( 92 ) + theEditMainShift.y;
	const Int x1 = x0 + mainW;
	// an open list: its glass hangs from its field, as wide, its rows 50 apart
	auto list = [ & ]( const IRegion2D &field, Int items, IRegion2D *glass, IRegion2D *item )
	{
		const Int lx0 = field.lo.x, lx1 = field.hi.x, ly0 = field.hi.y + dp( 4 );
		*glass = editRect( lx0, ly0, lx1 - lx0, dp( (Real)( items * 50 + 16 ) ) );
		for( Int i = 0; i < items; i++ )
			item[ i ] = editRect( lx0 + dp( 8 ), ly0 + dp( (Real)( 8 + i * 50 ) ), lx1 - lx0 - dp( 16 ), dp( 46 ) );
	};

	g->title = editRect( x0, y0, mainW, dp( 66 ) );
	g->close = editRect( x1 - dp( 61 ), y0 + dp( 19 ), dp( 42 ), dp( 42 ) );
	g->info = editRect( x0 - dp( 18 ), y0 - dp( 18 ), dp( 46 ), dp( 46 ) );
	g->layoutLabel.x = x0 + dp( 32 );
	g->layoutLabel.y = y0 + dp( 86 );
	g->layoutBox = editRect( x0 + dp( 28 ), y0 + dp( 104 ), dp( 362 ), dp( 42 ) );
	list( g->layoutBox, 2, &g->layoutList, g->layoutItem );
	g->noTutorials = editRect( x0 + rightX, y0 + dp( 111 ), box, box );

	// Show Grid, and the grid's slider: an arrow either side of its track, its number at the right
	g->showGrid = editRect( x0 + dp( 34 ), y0 + dp( 154 ), box, box );
	const Int gridY = y0 + dp( 168 );
	g->gridValue.x = x1 - dp( 24 );
	g->gridValue.y = gridY;
	g->gridLess = editRect( x0 + dp( 268 ), gridY - dp( 14 ), dp( 26 ), dp( 28 ) );
	g->gridMore = editRect( x1 - dp( 118 ), gridY - dp( 14 ), dp( 26 ), dp( 28 ) );
	g->gridTrack = editRect( x0 + dp( 300 ), gridY - dp( 3 ), g->gridMore.lo.x - dp( 6 ) - ( x0 + dp( 300 ) ), dp( 6 ) );

	// the aspect ratio guide, and Snap to Elements and Advanced Options under it
	g->aspectLabel.x = x0 + dp( 32 );
	g->aspectLabel.y = y0 + dp( 218 );
	g->aspectBox = editRect( x0 + dp( 300 ), y0 + dp( 198 ), dp( 170 ), dp( 40 ) );
	list( g->aspectBox, EDIT_ASPECT_ITEMS, &g->aspectList, g->aspectItem );
	g->snap = editRect( x0 + dp( 34 ), y0 + dp( 250 ), box, box );
	g->advanced = editRect( x0 + rightX, y0 + dp( 250 ), box, box );

	// the bar's style
	g->styleLabel.x = x0 + dp( 32 );
	g->styleLabel.y = y0 + dp( 319 );
	g->styleBox = editRect( x0 + dp( 200 ), y0 + dp( 298 ), x1 - dp( 28 ) - ( x0 + dp( 200 ) ), dp( 42 ) );
	g->styleItems = MIN( HudStyle_count(), (Int)EDIT_STYLE_ITEMS );
	list( g->styleBox, g->styleItems, &g->styleList, g->styleItem );

	// the glass: its looks round, and the Glass window's button
	g->glassLabel.x = x0 + dp( 32 );
	g->glassLabel.y = y0 + dp( 371 );
	for( Int i = 0; i < GLASS_LOOKS; i++ )
		g->glassSwatch[ i ] = editRect( x0 + dp( (Real)( 228 + i * 54 - 19 ) ), y0 + dp( 352 ), dp( 38 ), dp( 38 ) );
	g->glassSettings = editRect( x0 + dp( 548 ), y0 + dp( 350 ), x1 - dp( 28 ) - ( x0 + dp( 548 ) ), dp( 42 ) );

	// the colours: the profile, the theme, the alarms
	g->colorLabel.x = x0 + dp( 32 );
	g->colorLabel.y = y0 + dp( 423 );
	g->colorProfile = editRect( x0 + dp( 200 ), y0 + dp( 402 ), dp( 170 ), dp( 42 ) );
	g->colorTheme = editRect( x0 + dp( 380 ), y0 + dp( 402 ), dp( 250 ), dp( 42 ) );
	g->colorAlerts = editRect( x0 + dp( 640 ), y0 + dp( 402 ), x1 - dp( 28 ) - ( x0 + dp( 640 ) ), dp( 42 ) );

	// the sounds: a speaker and how they are now, and Button Sounds' window's button
	g->soundsLabel.x = x0 + dp( 32 );
	g->soundsLabel.y = y0 + dp( 475 );
	g->soundsSummary.x = x0 + dp( 200 );
	g->soundsSummary.y = y0 + dp( 475 );
	g->soundSettings = editRect( x0 + dp( 548 ), y0 + dp( 454 ), x1 - dp( 28 ) - ( x0 + dp( 548 ) ), dp( 42 ) );

	// (2026-12-11 G23) the HUD's font: its name in a dropdown, the families below it when open
	g->fontLabel.x = x0 + dp( 32 );
	g->fontLabel.y = y0 + dp( 527 );
	g->fontBox = editRect( x0 + dp( 200 ), y0 + dp( 506 ), x1 - dp( 28 ) - ( x0 + dp( 200 ) ), dp( 42 ) );
	g->fontItems = MIN( GlassFont_families(), 16 );
	list( g->fontBox, g->fontItems, &g->fontList, g->fontItem );

	// the list: each group in its well, its name spaced out at its top, the tick boxes two to a row
	Int y;
	g->list = !theEditCollapsed;
	g->headers = 0;
	g->rows = 0;
	g->sections = 0;
	if( g->list )
	{
		const Int listTop = y0 + dp( 560 );
		Int top = listTop;
		const Int colX[ 2 ] = { x0 + dp( 34 ), x0 + rightX };
		auto section = [ & ]( const WideChar *title, const Int *pieces, Int count )
		{
			const Int rowsTop = top + dp( title ? 38.0f : 12.0f );
			if( title != NULL && g->headers < 2 )
			{
				g->headerAt[ g->headers ].x = x0 + dp( 34 );
				g->headerAt[ g->headers ].y = top + dp( 20 );
				g->headerText[ g->headers ] = title;
				g->headers++;
			}
			for( Int i = 0; i < count && g->rows < EDIT_LIST_ROWS; i++ )
			{
				EditListRow &row = g->row[ g->rows++ ];
				row.piece = pieces[ i ];
				const Int col = i % 2;
				const Int rowY = rowsTop + dp( (Real)( ( i / 2 ) * 37 ) );
				row.check = editRect( colX[ col ], rowY, box, box );
				row.hit = editRect( colX[ col ], rowY, nameIn + nameW[ col ] + dp( 6 ), box );
			}
			const Int bottom = rowsTop + dp( (Real)( ( ( count + 1 ) / 2 ) * 37 + 2 ) );
			if( g->sections < 2 )
				g->sectionBox[ g->sections++ ] = editRect( x0 + dp( 20 ), top, mainW - dp( 40 ), bottom - top );
			top = bottom + dp( 6 );
		};
		if( !theEditAdvanced )
			section( NULL, theEditBasicPieces, (Int)( sizeof( theEditBasicPieces ) / sizeof( theEditBasicPieces[ 0 ] ) ) );
		else
		{
			for( Int s = 0; s < 2; s++ )
				section( theEditSections[ s ].title, theEditSections[ s ].pieces, theEditSections[ s ].count );
		}
		g->listBox = editRect( x0 + dp( 20 ), listTop, mainW - dp( 40 ), top - dp( 6 ) - listTop );
		y = g->listBox.hi.y + dp( 7 );
	}
	else
		y = g->fontBox.hi.y + dp( 12 );
	g->collapse = editRect( x0 + mainW / 2 - dp( 140 ), y, dp( 280 ), dp( 32 ) );
	y = g->collapse.hi.y + dp( 2 );
	g->revertAll = editRect( x0 + dp( 28 ), y, mainW / 2 - dp( 10 ) - dp( 28 ), dp( 50 ) );
	g->save = editRect( x0 + mainW / 2 + dp( 10 ), y, x1 - dp( 28 ) - ( x0 + mainW / 2 + dp( 10 ) ), dp( 50 ) );
	y = g->save.hi.y + dp( 14 );
	g->main = editRect( x0, y0, mainW, y - y0 );

	// the Glass window, beside the main window: the looks with their names, how far the edges bend, and how
	// much dark layer and frost the glass has; (2026-12-05 G10c) and how far in from its edge each starts, the window
	// two rows taller for them
	g->glassWin = theEditGlassWinOpen;
	if( g->glassWin )
	{
		const Int gw = dp( 430 ), gh = dp( 652 );
		Int gx = g->main.hi.x + dp( 16 );
		if( gx + gw > W )
			gx = g->main.lo.x - dp( 16 ) - gw;
		IRegion2D win = editRect( gx + theEditGlassWinShift.x, g->glassSettings.lo.y - dp( 120 ) + theEditGlassWinShift.y, gw, gh );
		editClampOnScreen( &win, W, H );
		g->glassWinRect = win;
		const Int wx = win.lo.x, wy = win.lo.y;
		g->glassWinTitle = editRect( wx, wy, gw, dp( 64 ) );
		g->glassWinClose = editRect( win.hi.x - dp( 55 ), wy + dp( 19 ), dp( 38 ), dp( 38 ) );
		g->glassWinLookLabel.x = wx + dp( 26 );
		g->glassWinLookLabel.y = wy + dp( 92 );
		for( Int i = 0; i < GLASS_LOOKS; i++ )
			g->glassWinLook[ i ] = editRect( wx + dp( (Real)( 48 + i * 64 - 30 ) ), wy + dp( 112 ), dp( 60 ), dp( 80 ) );
		g->glassWinBendLabel.x = wx + dp( 26 );
		g->glassWinBendLabel.y = wy + dp( 226 );
		g->glassWinBendBox = editRect( wx + dp( 26 ), wy + dp( 248 ), gw - dp( 52 ), dp( 44 ) );
		const Int segW = ( g->glassWinBendBox.hi.x - g->glassWinBendBox.lo.x - dp( 8 ) ) / GLASS_BENDINGS;
		for( Int b = 0; b < GLASS_BENDINGS; b++ )
			g->glassWinBend[ b ] = editRect( g->glassWinBendBox.lo.x + dp( 4 ) + b * segW, g->glassWinBendBox.lo.y + dp( 4 ), segW, dp( 36 ) );
		g->glassWinNote.x = wx + dp( 26 );
		g->glassWinNote.y = wy + dp( 318 );
		// a row each: its name and its percent on a line, under them an arrow either side of a track the
		// window's width, the knob's room kept at both ends.  (2026-12-05 G10c) each with its edge's row under it, 70
		// apart: Dark layer, Dark edge, Frost, Frost edge
		const Int wx1 = win.hi.x;
		ICoord2D *const labels[ 4 ] = { &g->glassDarkLabel, &g->glassDarkEdgeLabel, &g->glassFrostLabel, &g->glassFrostEdgeLabel };
		ICoord2D *const values[ 4 ] = { &g->glassDarkValue, &g->glassDarkEdgeValue, &g->glassFrostValue, &g->glassFrostEdgeValue };
		IRegion2D *const lesses[ 4 ] = { &g->glassDarkLess, &g->glassDarkEdgeLess, &g->glassFrostLess, &g->glassFrostEdgeLess };
		IRegion2D *const mores[ 4 ] = { &g->glassDarkMore, &g->glassDarkEdgeMore, &g->glassFrostMore, &g->glassFrostEdgeMore };
		IRegion2D *const tracks[ 4 ] = { &g->glassDarkTrack, &g->glassDarkEdgeTrack, &g->glassFrostTrack, &g->glassFrostEdgeTrack };
		for( Int row = 0; row < 4; row++ )
		{
			const Int vy = wy + dp( (Real)( 344 + row * 70 ) );
			ICoord2D &label = *labels[ row ];
			ICoord2D &value = *values[ row ];
			IRegion2D &less = *lesses[ row ];
			IRegion2D &more = *mores[ row ];
			IRegion2D &track = *tracks[ row ];
			label.x = wx + dp( 26 );
			label.y = vy + dp( 14 );
			value.x = wx1 - dp( 26 );
			value.y = vy + dp( 14 );
			less = editRect( wx + dp( 26 ), vy + dp( 30 ), dp( 24 ), dp( 28 ) );
			more = editRect( wx1 - dp( 50 ), vy + dp( 30 ), dp( 24 ), dp( 28 ) );
			const Int knob = dp( 13 );
			track = editRect( less.hi.x + dp( 4 ) + knob, vy + dp( 41 ), more.lo.x - dp( 6 ) - knob - ( less.hi.x + dp( 4 ) + knob ), dp( 6 ) );
		}
		g->glassWinNote2.x = wx + dp( 26 );
		g->glassWinNote2.y = wy + dp( 628 );
	}

	// Button Sounds' window, beside the main window where the Glass window stands (only one of the two is up): the
	// volume, then a row a part in two groups - its name, its sound on a pill, its switch - and Reset sounds
	g->soundWin = theEditSoundWinOpen;
	if( g->soundWin )
	{
		GameFont *slotFont = editGlassFont( u, 21.5f, 600 );
		Int slotNameW = 0;
		for( Int s = 0; s < GLASS_SLOTS; s++ )
			slotNameW = MAX( slotNameW, editTextWidth( UnicodeString( GlassSound_slotName( s ) ), slotFont ) );
		// a pill as wide as the style's longest sound needs ("Take Command (short)"), the window as wide as the pills and names need
		const Int sw = MAX( dp( 620 ), dp( 44 ) + slotNameW + dp( 16 + 272 + 14 + 52 + 44 ) );
		const Int split = GLASS_SLOT_PROMOTION;		// the bars' parts, then the windows' and the menus'
		const Int sh = dp( (Real)( 128 + 38 + split * 46 + 4 + 12 + 38 + ( GLASS_SLOTS - split ) * 46 + 4 + 16 + 48 + 26 ) );
		Int sx = g->main.hi.x + dp( 16 );
		if( sx + sw > W )
			sx = g->main.lo.x - dp( 16 ) - sw;
		IRegion2D win = editRect( sx + theEditSoundWinShift.x, g->main.lo.y + theEditSoundWinShift.y, sw, sh );
		editClampOnScreen( &win, W, H );
		g->soundWinRect = win;
		const Int wx = win.lo.x, wy = win.lo.y, wx1 = win.hi.x;
		g->soundWinTitle = editRect( wx, wy, sw, dp( 64 ) );
		g->soundWinClose = editRect( wx1 - dp( 55 ), wy + dp( 19 ), dp( 38 ), dp( 38 ) );
		// the volume: its label, an arrow either side of its track, its percent
		const Int vy = wy + dp( 76 );
		g->soundVolLabel.x = wx + dp( 26 );
		g->soundVolLabel.y = vy + dp( 20 );
		g->soundVolValue.x = wx1 - dp( 22 );
		g->soundVolValue.y = vy + dp( 20 );
		const Int lessX = MAX( wx + dp( 150 ), wx + dp( 26 ) + editTextWidth( UnicodeString( u"Volume" ), editGlassFont( u, 22.5f, 600 ) ) + dp( 12 ) );
		g->soundVolLess = editRect( lessX, vy + dp( 6 ), dp( 24 ), dp( 28 ) );
		g->soundVolMore = editRect( wx1 - dp( 106 ), vy + dp( 6 ), dp( 24 ), dp( 28 ) );
		g->soundVolTrack = editRect( g->soundVolLess.hi.x + dp( 4 ), vy + dp( 17 ), g->soundVolMore.lo.x - dp( 6 ) - ( g->soundVolLess.hi.x + dp( 4 ) ),
																 dp( 6 ) );
		// the two groups, each in its well: its header, then a row a part
		Int top = wy + dp( 128 );
		for( Int group = 0; group < 2; group++ )
		{
			const Int first = group == 0 ? 0 : split, end = group == 0 ? split : (Int)GLASS_SLOTS;
			g->soundGroupHeader[ group ].x = wx + dp( 38 );
			g->soundGroupHeader[ group ].y = top + dp( 20 );
			const Int rowsTop = top + dp( 38 );
			for( Int s = first; s < end; s++ )
			{
				const Int ry = rowsTop + dp( (Real)( ( s - first ) * 46 ) );
				g->soundName[ s ].x = wx + dp( 44 );
				g->soundName[ s ].y = ry + dp( 23 );
				g->soundSwitch[ s ] = editRect( wx1 - dp( 44 + 52 ), ry + dp( 9 ), dp( 52 ), dp( 28 ) );
				g->soundPill[ s ] = editRect( g->soundSwitch[ s ].lo.x - dp( 14 + 272 ), ry + dp( 6 ), dp( 272 ), dp( 34 ) );
			}
			const Int bottom = rowsTop + dp( (Real)( ( end - first ) * 46 + 4 ) );
			g->soundGroup[ group ] = editRect( wx + dp( 20 ), top, sw - dp( 40 ), bottom - top );
			top = bottom + dp( 12 );
		}
		g->soundReset = editRect( wx + dp( 26 ), top + dp( 4 ), sw - dp( 52 ), dp( 48 ) );
	}

	// the picked piece's own window, its rows as the picture's Minimap window has them
	IRegion2D piece;
	g->piece = theEditSelected >= 0 && HudLayout_reported( theEditSelected, &piece );
	if( g->piece )
	{
		GameFont *titleFont = editGlassFont( u, 29.0f, 800 );
		GameFont *pieceRowFont = editGlassFont( u, 22.5f, 600 );
		const Int titleW = editTextWidth( UnicodeString( HudLayout_label( theEditSelected ) ), titleFont );
		Int pw = MAX( dp( 452 ), titleW + dp( 2 * 64 ) );
		g->hideArtRow = editHasArt( theEditSelected );
		g->logoRow = theEditSelected == HUD_ELEMENT_SELECTION_BAR;
		g->moneyRow = theEditSelected == HUD_ELEMENT_COMMAND_BAR;
		g->smallRow = theEditSelected == HUD_ELEMENT_COMMAND_BAR;		// (2026-12-11 G21) its "Small buttons"
		g->showRow = HudLayout_hasShowWhilePlaying( theEditSelected );		// (2026-12-05 G12)
		g->pqRows = theEditSelected == HUD_ELEMENT_PRODUCTION_QUEUE;				// (2026-12-05 G13)
		g->dropRow = editDropOf( theEditSelected ) >= 0;		// (2026-12-05) the Talking Head window's too
		g->dropAllRow = theEditSelected == HUD_ELEMENT_SELECTION_BAR;
		g->swRows = theEditSelected == HUD_ELEMENT_SUPERWEAPONS;
		g->alarmRows = theEditSelected == HUD_ELEMENT_MINIMAP || theEditSelected == HUD_ELEMENT_SELECTION_BAR;
		g->alarm = theEditSelected == HUD_ELEMENT_MINIMAP ? HUD_ALARM_ATTACK : HUD_ALARM_PROMOTION;
		g->slide = HudSlideButton_ofElement( theEditSelected );
		g->slideRows = g->slide >= 0 && HudSlideButton_isSquare( g->slide );
		g->slideBlinkRow = g->slide >= 0 && HudSlideButton_hasAlarm( g->slide );
		g->popupsRow = theEditSelected == HUD_ELEMENT_TALKING_HEAD;
		// the bar's own sound: Minimap, Command Bar, Selection Bar, Talking Head
		g->pieceSoundSlot = editSoundSlotOf( theEditSelected );
		g->pieceSoundRow = g->pieceSoundSlot >= 0;
		// (G4) the bar's own glass colour: Minimap, Command Bar, Selection Bar, General's Powers, Talking Head
		g->glassColourRows = HudGlass_hasColour( theEditSelected );
		// (2026-12-05) the Command Bar's power figures, drawn while it is glass - as this window is
		g->powerRows = theEditSelected == HUD_ELEMENT_COMMAND_BAR && HudGlass_look( HUD_ELEMENT_COMMAND_BAR ) >= 0;
		// (G61) the power bar's colours, and the Strike Groups gauge's rows
		g->pairRows[ EDIT_PAIR_POWER ] = theEditSelected == HUD_ELEMENT_COMMAND_BAR;
		g->pairRows[ EDIT_PAIR_GAUGE ] = theEditSelected == HUD_ELEMENT_STRIKE_GROUPS;
		// (G69) and the General's Promotions window's, in the same places: its lights, their colours, its stars and promotion
		g->pairRows[ EDIT_PAIR_PROMO ] = theEditSelected == HUD_ELEMENT_PROMOTIONS;
		g->gaugeRows = theEditSelected == HUD_ELEMENT_STRIKE_GROUPS || theEditSelected == HUD_ELEMENT_PROMOTIONS;
		for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
			g->gaugeShown[ r ] = g->gaugeRows && r < editRowsCount() && editGaugeRowShown( r );
		g->gaugeVoice = g->gaugeRows && !editRowsPromo() && g->gaugeShown[ GAUGE_ROW_VOICE ];
		// where a slider's left arrow stands: clear of the longest label beside one
		Int labelW = editTextWidth( UnicodeString( u"Size" ), pieceRowFont );
		if( g->dropRow )
			labelW = MAX( labelW, editTextWidth( UnicodeString( editDropLabel( theEditSelected ) ), pieceRowFont ) );
		if( g->dropAllRow )
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Big Button" ), pieceRowFont ) );
		if( g->swRows )
		{
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Countdown" ), pieceRowFont ) );
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Per Row" ), pieceRowFont ) );
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Padding" ), pieceRowFont ) );
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Which timers" ), pieceRowFont ) );		// (2026-12-05; G17)
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Voice" ), pieceRowFont ) );			// (G11)
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Preview" ), pieceRowFont ) );
		}
		if( g->logoRow )
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Logo opacity" ), pieceRowFont ) );
		if( g->smallRow )
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Small buttons" ), pieceRowFont ) );		// (G21)
		if( g->pqRows )
			for( Int i = 0; i < EDIT_PQ_SLIDES; i++ )		// (2026-12-05 G13)
				labelW = MAX( labelW, editTextWidth( UnicodeString( theEditPqSlides[ i ].label ), pieceRowFont ) );
		if( g->powerRows )
		{
			// (2026-12-05) their names are longer than the others': the window grows by as much as they push the left
			// arrows over, so every slider's track keeps its length
			const Int arrowsWere = MAX( dp( 142 ), dp( 26 ) + labelW + dp( 8 ) );
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Power figures" ), pieceRowFont ) );
			labelW = MAX( labelW, editTextWidth( UnicodeString( u"Figures backing" ), pieceRowFont ) );
			pw += MAX( dp( 142 ), dp( 26 ) + labelW + dp( 8 ) ) - arrowsWere;
		}
		if( g->gaugeRows )
		{
			// (G61) the gauge's rows' names, the window as much wider as they push the left arrows over
			const Int arrowsWere = MAX( dp( 142 ), dp( 26 ) + labelW + dp( 8 ) );
			for( Int r = 0; r < editRowsCount(); r++ )
				if( editGaugeInfo( r ).kind != GAUGE_KIND_TICK )
					labelW = MAX( labelW, editTextWidth( UnicodeString( editGaugeInfo( r ).label ), pieceRowFont ) );
			if( g->gaugeVoice )
				labelW = MAX( labelW, editTextWidth( UnicodeString( u"Preview" ), pieceRowFont ) );		// (G68) its Preview row
			pw += MAX( dp( 142 ), dp( 26 ) + labelW + dp( 8 ) ) - arrowsWere;
		}
		const Int lessIn = MAX( dp( 142 ), dp( 26 ) + labelW + dp( 8 ) );
		const Int codeW = editColourCodeWidth( u, TRUE );		// (2026-12-04) a colour's code's field
		Int blockLabelW = editTextWidth( UnicodeString( g->alarm == HUD_ALARM_ATTACK ? u"Attack Alarm" : u"Promotion Alarm" ), pieceRowFont );
		blockLabelW = MAX( blockLabelW, editTextWidth( UnicodeString( u"Slide Button" ), pieceRowFont ) );
		blockLabelW = MAX( blockLabelW, editTextWidth( UnicodeString( u"Glass Colour" ), pieceRowFont ) );		// (G4)
		blockLabelW = MAX( blockLabelW, editTextWidth( UnicodeString( u"Power Bar" ), pieceRowFont ) );			// (G61)
		blockLabelW = MAX( blockLabelW, editTextWidth( UnicodeString( u"your colours" ), editGlassFont( u, 19.0f, 600 ) ) );
		// the countdown's words between its arrows, and (G11) the voice's under them: their right arrows one above the other.
		// (G68,
		// 2026-12-16) both
		// right arrows at the window's right, where the Strike Groups gauge's choices have theirs, and a voice's name cut to what fits
		// between them: no voice's name makes the window wider
		Int countW = editTextWidth( UnicodeString( u"5-4-3-2-1" ), editGlassFont( u, 22.0f, 700 ) );
		countW = MAX( countW, editTextWidth( UnicodeString( u"10-9-...-1" ), editGlassFont( u, 22.0f, 700 ) ) );		// (G66)
		if( g->swRows )
			pw = MAX( pw, lessIn + dp( 24 + 10 ) + countW + dp( 10 + 50 ) );
		const Int logoW = editTextWidth( UnicodeString( u"Selection Bar Logo" ), editGlassFont( u, 22.0f, 700 ) );
		// (2026-12-05 G11) the countdown's "Count for" button: as wide as its longest choice needs, the window wider only
		// if it would not fit in it
		// (G17) the Timers menu's word on it: All or Custom
		const Int forW = MAX( editTextWidth( UnicodeString( u"All" ), editGlassFont( u, 22.0f, 700 ) ),
													editTextWidth( UnicodeString( u"Custom" ), editGlassFont( u, 22.0f, 700 ) ) );
		if( g->swRows )
			pw = MAX( pw, lessIn + forW + dp( 20 + 16 + 18 + 16 ) + dp( 24 ) );
		// (2026-12-11 G21) the Small buttons button's word: All shown, None shown, Custom
		const Int smallW = MAX( editTextWidth( UnicodeString( u"None shown" ), editGlassFont( u, 22.0f, 700 ) ),
														editTextWidth( UnicodeString( u"All shown" ), editGlassFont( u, 22.0f, 700 ) ) );
		if( g->smallRow )
			pw = MAX( pw, lessIn + smallW + dp( 20 + 16 + 18 + 16 ) + dp( 24 ) );
		if( g->gaugeRows )
		{
			// (G61) the gauge's choices: the longest word fits between its arrows
			Int wordW = 0;
			GameFont *wordFont = editGlassFont( u, 22.0f, 700 );
			for( Int r = 0; r < editRowsCount(); r++ )
			{
				if( editGaugeInfo( r ).kind != GAUGE_KIND_CHOICE || ( !editRowsPromo() && r == GAUGE_ROW_VOICE ) )
					continue;		// (G68) a voice's name is cut to fit between its arrows: it never makes the window wider
				const Int was = editGaugeGet( r );
				for( Int v = editGaugeInfo( r ).lo; v <= editGaugeRowHi( r ); v++ )
				{
					UnicodeString word;
					if( editRowsPromo() )
						word = UnicodeString( editPromoLightsWord( v ) );		// (G69) the Frame lights' words
					else if( r == GAUGE_ROW_VOICE )
						word = UnicodeString( CountdownVoices_name( v ) );		// (G66)
					else if( r == GAUGE_ROW_LOOK )
						word = UnicodeString( v == STRIKE_GAUGE_BAR ? u"Vertical bar" : ( v == STRIKE_GAUGE_BAR_HORIZONTAL ? u"Horizontal bar" : u"Number" ) );
					else if( r == GAUGE_ROW_SHOW )
						word = UnicodeString( editGaugeShowWord( v ) );		// (G64)
					else if( r == GAUGE_ROW_ICON )
						word = UnicodeString( v == STRIKE_GAUGE_ICON_CLEAR ? u"Clear" : u"Frosted" );
					else if( r == GAUGE_ROW_GLASS_LOOK )
						word.translate( AsciiString( GlassLook_name( v ) ) );
					else if( r == GAUGE_ROW_BENDING )
						word.translate( AsciiString( GlassLook_bendingName( v ) ) );
					else
						word.format( u"%d", v );
					wordW = MAX( wordW, editTextWidth( word, wordFont ) );
				}
				(void)was;
			}
			pw = MAX( pw, lessIn + wordW + dp( 24 + 20 + 20 + 56 ) );
		}

		// the rows down from its title, from the top py: run once at 0 for the height, then where the window is
		auto rows = [ & ]( Int px, Int py ) -> Int
		{
			const Int x1p = px + pw;
			Int next = py + dp( 80 );
			// a slider row: its label, an arrow either side of its track, its value at the right
			auto slider = [ & ]( ICoord2D &label, ICoord2D *value, IRegion2D &less, IRegion2D &track, IRegion2D &more, Int lessX )
			{
				label.x = px + dp( 26 );
				label.y = next + dp( 20 );
				if( value != NULL )
				{
					value->x = x1p - dp( 22 );
					value->y = next + dp( 20 );
				}
				const Int trackEnd = value != NULL ? x1p - dp( 112 ) : x1p - dp( 56 );
				less = editRect( lessX, next + dp( 6 ), dp( 24 ), dp( 28 ) );
				more = editRect( trackEnd + dp( 6 ), next + dp( 6 ), dp( 24 ), dp( 28 ) );
				track = editRect( less.hi.x + dp( 4 ), next + dp( 17 ), trackEnd - ( less.hi.x + dp( 4 ) ), dp( 6 ) );
			};
			// an alarm's or the small button's block: its name and whose colour under it, the preview, Default
			auto block = [ & ]( ICoord2D &label, ICoord2D &own, IRegion2D &preview, IRegion2D &def )
			{
				label.x = px + dp( 26 );
				label.y = next + dp( 17 );
				own.x = px + dp( 26 );
				own.y = next + dp( 44 );
				def = editRect( x1p - dp( 24 + 94 ), next + dp( 10 ), dp( 94 ), dp( 40 ) );
				const Int left = MAX( px + dp( 190 ), px + dp( 26 ) + blockLabelW + dp( 12 ) );
				preview = editRect( left, next, MAX( dp( 80 ), def.lo.x - dp( 14 ) - left ), dp( 60 ) );
			};
			// (G61) a pair of colours' block: as the glass colour's, its well holding the two swatches side by side
			auto pairBlock = [ & ]( Int p )
			{
				block( g->pairLabel[ p ], g->pairOwnText[ p ], g->pairPreview[ p ], g->pairDefault[ p ] );
				const IRegion2D &pv = g->pairPreview[ p ];
				const Int in = dp( 8 ), gap = dp( 8 );
				const Int sw = ( pv.hi.x - pv.lo.x - 2 * in - gap ) / 2;
				g->pairSwatch[ p ][ 0 ] = editRect( pv.lo.x + in, pv.lo.y + in, sw, pv.hi.y - pv.lo.y - 2 * in );
				g->pairSwatch[ p ][ 1 ] = editRect( pv.lo.x + in + sw + gap, pv.lo.y + in, sw, pv.hi.y - pv.lo.y - 2 * in );
				next += dp( 72 );
				slider( g->pairHueLabel[ p ], NULL, g->pairHueLess[ p ], g->pairHueTrack[ p ], g->pairHueMore[ p ], px + dp( 142 ) );
				next += dp( 44 );
				slider( g->pairShadeLabel[ p ], NULL, g->pairShadeLess[ p ], g->pairShadeTrack[ p ], g->pairShadeMore[ p ], px + dp( 142 ) );
				next += dp( 44 );
				g->pairCodeLabel[ p ].x = px + dp( 26 );
				g->pairCodeLabel[ p ].y = next + dp( 20 );
				g->pairCode[ p ] = editRect( px + dp( 142 ), next + dp( 3 ), codeW, dp( 34 ) );
				next += dp( 50 );
			};
			slider( g->sizeLabel, &g->sizeValue, g->sizeLess, g->sizeTrack, g->sizeMore, px + lessIn );
			next += dp( 50 );
			if( g->dropRow )
			{
				slider( g->dropLabel, &g->dropValue, g->dropLess, g->dropTrack, g->dropMore, px + lessIn );
				next += dp( 50 );
			}
			if( g->dropAllRow )
			{
				slider( g->dropAllLabel, &g->dropAllValue, g->dropAllLess, g->dropAllTrack, g->dropAllMore, px + lessIn );
				next += dp( 50 );
			}
			if( g->pieceSoundRow )
			{
				// its sound on a pill, where the sliders' tracks start, and its switch at the right
				g->pieceSoundLabel.x = px + dp( 26 );
				g->pieceSoundLabel.y = next + dp( 20 );
				g->pieceSoundSwitch = editRect( x1p - dp( 26 + 52 ), next + dp( 6 ), dp( 52 ), dp( 28 ) );
				g->pieceSoundPill = editRect( px + lessIn, next + dp( 3 ), g->pieceSoundSwitch.lo.x - dp( 14 ) - ( px + lessIn ), dp( 34 ) );
				next += dp( 50 );
			}
			if( g->alarmRows )
			{
				next += dp( 10 );
				block( g->alarmLabel, g->alarmOwnText, g->alarmPreview, g->alarmDefault );
				next += dp( 72 );
				slider( g->alarmHueLabel, NULL, g->alarmHueLess, g->alarmHueTrack, g->alarmHueMore, px + dp( 142 ) );
				next += dp( 44 );
				slider( g->alarmShadeLabel, NULL, g->alarmShadeLess, g->alarmShadeTrack, g->alarmShadeMore, px + dp( 142 ) );
				next += dp( 44 );
				// (2026-12-04) its colour's code, typed with a click
				g->alarmCodeLabel.x = px + dp( 26 );
				g->alarmCodeLabel.y = next + dp( 20 );
				g->alarmCode = editRect( px + dp( 142 ), next + dp( 3 ), codeW, dp( 34 ) );
				next += dp( 44 );
				g->alarmLink = editRect( px + dp( 26 ), next + dp( 6 ), box, box );
				next += dp( 60 );
			}
			if( g->slideRows )
			{
				if( !g->alarmRows )
					next += dp( 10 );
				block( g->slideLabel, g->slideOwnText, g->slidePreview, g->slideDefault );
				next += dp( 72 );
				slider( g->slideHueLabel, NULL, g->slideHueLess, g->slideHueTrack, g->slideHueMore, px + dp( 142 ) );
				next += dp( 44 );
				slider( g->slideShadeLabel, NULL, g->slideShadeLess, g->slideShadeTrack, g->slideShadeMore, px + dp( 142 ) );
				next += dp( 44 );
				// (2026-12-04) its colour's code, typed with a click
				g->slideCodeLabel.x = px + dp( 26 );
				g->slideCodeLabel.y = next + dp( 20 );
				g->slideCode = editRect( px + dp( 142 ), next + dp( 3 ), codeW, dp( 34 ) );
				next += dp( 44 );
				g->slideTheme = editRect( px + dp( 26 ), next + dp( 6 ), box, box );
				next += dp( 44 );
			}
			if( g->slideBlinkRow )
			{
				g->slideBlink = editRect( px + dp( 26 ), next + dp( 6 ), box, box );
				next += dp( 44 );
			}
			if( g->popupsRow )
			{
				g->popups = editRect( px + dp( 26 ), next + dp( 6 ), box, box );
				next += dp( 44 );
			}
			if( g->glassColourRows )
			{
				// (G4) the bar's own glass colour, as the small button's: its block, then its colour and its shade
				next += dp( 10 );
				block( g->glassColourLabel, g->glassColourOwnText, g->glassColourPreview, g->glassColourNone );
				next += dp( 72 );
				slider( g->glassColourHueLabel, NULL, g->glassColourHueLess, g->glassColourHueTrack, g->glassColourHueMore, px + dp( 142 ) );
				next += dp( 44 );
				slider( g->glassColourShadeLabel, NULL, g->glassColourShadeLess, g->glassColourShadeTrack, g->glassColourShadeMore, px + dp( 142 ) );
				next += dp( 44 );
				// (2026-12-04 G4) its colour's code, typed with a click, as the small button's
				g->glassColourCodeLabel.x = px + dp( 26 );
				g->glassColourCodeLabel.y = next + dp( 20 );
				g->glassColourCode = editRect( px + dp( 142 ), next + dp( 3 ), codeW, dp( 34 ) );
				next += dp( 50 );
			}
			if( g->swRows )
			{
				slider( g->swCellsLabel, &g->swCellsValue, g->swCellsLess, g->swCellsTrack, g->swCellsMore, px + lessIn );
				next += dp( 50 );
				// (2026-12-04) how they stand: how many to a row, how many rows down, the space between them
				slider( g->swColsLabel, &g->swColsValue, g->swColsLess, g->swColsTrack, g->swColsMore, px + lessIn );
				next += dp( 50 );
				slider( g->swRowsLabel, &g->swRowsValue, g->swRowsLess, g->swRowsTrack, g->swRowsMore, px + lessIn );
				next += dp( 50 );
				slider( g->swPadLabel, &g->swPadValue, g->swPadLess, g->swPadTrack, g->swPadMore, px + lessIn );
				next += dp( 50 );
				// the countdown: an arrow either side of its words, as a dropdown would cycle
				g->swCountLabel.x = px + dp( 26 );
				g->swCountLabel.y = next + dp( 20 );
				g->swCountLess = editRect( px + lessIn, next + dp( 6 ), dp( 24 ), dp( 28 ) );
				g->swCountValue.x = g->swCountLess.hi.x + dp( 10 );
				g->swCountValue.y = next + dp( 20 );
				g->swCountMore = editRect( x1p - dp( 50 ), next + dp( 6 ), dp( 24 ), dp( 28 ) );		// (G68) at the window's right
				next += dp( 50 );
				// (2026-12-05 G11) its voice under it the same way: Corsica, Kolt
				g->swVoiceLabel.x = px + dp( 26 );
				g->swVoiceLabel.y = next + dp( 20 );
				g->swVoiceLess = editRect( px + lessIn, next + dp( 6 ), dp( 24 ), dp( 28 ) );
				g->swVoiceValue.x = g->swVoiceLess.hi.x + dp( 10 );
				g->swVoiceValue.y = next + dp( 20 );
				g->swVoiceMore = editRect( x1p - dp( 50 ), next + dp( 6 ), dp( 24 ), dp( 28 ) );		// (G68) the same
				next += dp( 50 );
				// (G11) the Play button where the arrows start, the playhead's track from it to the number being said
				g->swPlayLabel.x = px + dp( 26 );
				g->swPlayLabel.y = next + dp( 20 );
				g->swPlay = editRect( px + lessIn, next + dp( 3 ), dp( 34 ), dp( 34 ) );
				g->swPlayValue.x = x1p - dp( 26 );
				g->swPlayValue.y = next + dp( 20 );
				g->swPlayTrack = editRect( g->swPlay.hi.x + dp( 14 ), next + dp( 17 ), x1p - dp( 64 ) - ( g->swPlay.hi.x + dp( 14 ) ), dp( 6 ) );
				next += dp( 50 );
				// (2026-12-05; G11 a menu) whose superweapons it counts: a button, its menu opening beside the window
				g->swForLabel.x = px + dp( 26 );
				g->swForLabel.y = next + dp( 22 );
				g->swForButton = editRect( px + lessIn, next + dp( 2 ), x1p - dp( 24 ) - ( px + lessIn ), dp( 40 ) );
				next += dp( 54 );
			}
			if( g->pqRows )
			{
				// (2026-12-05 G13) the Production Queue's Per Row, Rows, Padding and Number size
				for( Int i = 0; i < EDIT_PQ_SLIDES; i++ )
				{
					slider( g->pqLabel[ i ], &g->pqValue[ i ], g->pqLess[ i ], g->pqTrack[ i ], g->pqMore[ i ], px + lessIn );
					next += dp( 50 );
				}
			}
			if( g->hideArtRow )
			{
				g->hideArt = editRect( px + dp( 26 ), next + dp( 6 ), box, box );
				next += dp( 44 );
			}
			if( g->moneyRow )
			{
				g->moneyPerMinute = editRect( px + dp( 26 ), next + dp( 6 ), box, box );
				next += dp( 44 );
			}
			if( g->smallRow )
			{
				// (2026-12-11 G21) which of the bar's small buttons show: a button, its menu opening beside the window
				g->smallLabel.x = px + dp( 26 );
				g->smallLabel.y = next + dp( 22 );
				g->smallButton = editRect( px + lessIn, next + dp( 2 ), x1p - dp( 24 ) - ( px + lessIn ), dp( 40 ) );
				next += dp( 54 );
			}
			if( g->showRow )
			{
				// (2026-12-05 G12) the clocks' "Show while playing"
				g->showWhilePlaying = editRect( px + dp( 26 ), next + dp( 6 ), box, box );
				next += dp( 44 );
			}
			if( g->powerRows )
			{
				// (2026-12-05) the power figures on the bar: their size, and how opaque the backing under them is
				slider( g->powerSizeLabel, &g->powerSizeValue, g->powerSizeLess, g->powerSizeTrack, g->powerSizeMore, px + lessIn );
				next += dp( 50 );
				slider( g->powerBackingLabel, &g->powerBackingValue, g->powerBackingLess, g->powerBackingTrack, g->powerBackingMore, px + lessIn );
				next += dp( 50 );
			}
			if( g->pairRows[ EDIT_PAIR_POWER ] )
			{
				// (G61) the power bar's colours: Capacity and Used in one block
				next += dp( 10 );
				pairBlock( EDIT_PAIR_POWER );
			}
			if( g->gaugeRows )
			{
				// (G61) the Strike Groups gauge: a choice between its arrows, a slide with its percent, a tick; its two colours after
				// the outline's tick
				for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
				{
					if( !g->gaugeShown[ r ] )
						continue;
					const Int kind = editGaugeInfo( r ).kind;
					g->gaugeTrack[ r ] = editRect( 0, 0, 0, 0 );
					if( kind == GAUGE_KIND_TICK )
					{
						g->gaugeLess[ r ] = editRect( px + dp( 26 ), next + dp( 6 ), box, box );
						g->gaugeMore[ r ] = editRect( 0, 0, 0, 0 );
						next += dp( 44 );
					}
					else if( kind == GAUGE_KIND_SLIDE )
					{
						slider( g->gaugeLabel[ r ], &g->gaugeValue[ r ], g->gaugeLess[ r ], g->gaugeTrack[ r ], g->gaugeMore[ r ], px + lessIn );
						next += dp( 50 );
					}
					else
					{
						g->gaugeLabel[ r ].x = px + dp( 26 );
						g->gaugeLabel[ r ].y = next + dp( 20 );
						g->gaugeLess[ r ] = editRect( px + lessIn, next + dp( 6 ), dp( 24 ), dp( 28 ) );
						g->gaugeMore[ r ] = editRect( x1p - dp( 50 ), next + dp( 6 ), dp( 24 ), dp( 28 ) );
						g->gaugeValue[ r ].x = ( g->gaugeLess[ r ].hi.x + g->gaugeMore[ r ].lo.x ) / 2;
						g->gaugeValue[ r ].y = next + dp( 20 );
						next += dp( 50 );
					}
					if( g->gaugeVoice && r == GAUGE_ROW_VOICE )
					{
						// (G68) its Preview under it, as the Superweapon Timers' window has one: the Play button where the arrows start,
						// the playhead's track from it to the number being said
						g->gaugePlayLabel.x = px + dp( 26 );
						g->gaugePlayLabel.y = next + dp( 20 );
						g->gaugePlay = editRect( px + lessIn, next + dp( 3 ), dp( 34 ), dp( 34 ) );
						g->gaugePlayValue.x = x1p - dp( 26 );
						g->gaugePlayValue.y = next + dp( 20 );
						g->gaugePlayTrack = editRect( g->gaugePlay.hi.x + dp( 14 ), next + dp( 17 ), x1p - dp( 64 ) - ( g->gaugePlay.hi.x + dp( 14 ) ),
																					dp( 6 ) );
						next += dp( 50 );
					}
					if( r == editRowsPairAfter() )
					{
						next += dp( 10 );
						pairBlock( editRowsPair() );		// (G69) the gauge's colours after its outline, the promotions window's after the speed
					}
				}
			}
			if( g->logoRow )
			{
				g->logoButton = editRect( px + dp( 24 ), next + dp( 2 ), logoW + dp( 76 ), dp( 44 ) );
				next += dp( 58 );
				// (2026-12-04) the logo's opacity, under the button that picks it
				slider( g->logoOpacityLabel, &g->logoOpacityValue, g->logoOpacityLess, g->logoOpacityTrack, g->logoOpacityMore, px + lessIn );
				next += dp( 50 );
			}
			next += dp( 14 );
			g->pieceRevert = editRect( px + dp( 24 ), next, pw - dp( 48 ), dp( 50 ) );
			g->pieceReset = editRect( px + dp( 24 ), next + dp( 66 ), pw - dp( 48 ), dp( 50 ) );
			return g->pieceReset.hi.y + dp( 36 ) - py;
		};
		const Int ph = rows( 0, 0 );
		// placed beside its piece once, when the piece is picked, as the plain window is (editMeasure)
		if( theEditPieceWinFor != theEditSelected )
		{
			const Int gap = dp( 21 );
			const Int cx = ( piece.lo.x + piece.hi.x ) / 2, cy = ( piece.lo.y + piece.hi.y ) / 2;
			IRegion2D keepClear = piece, button;
			if( editSlideButtonArea( u, W, theEditSelected, &button ) )
			{
				keepClear.lo.x = MIN( keepClear.lo.x, button.lo.x );
				keepClear.lo.y = MIN( keepClear.lo.y, button.lo.y );
				keepClear.hi.x = MAX( keepClear.hi.x, button.hi.x );
				keepClear.hi.y = MAX( keepClear.hi.y, button.hi.y );
			}
			IRegion2D tries[ 4 ] =
			{
				editRect( keepClear.hi.x + gap, cy - ph / 2, pw, ph ),
				editRect( keepClear.lo.x - gap - pw, cy - ph / 2, pw, ph ),
				editRect( cx - pw / 2, keepClear.lo.y - gap - ph, pw, ph ),
				editRect( cx - pw / 2, keepClear.hi.y + gap, pw, ph ),
			};
			// each slid along its side to stay on the screen, 12 short of its edge: the picture's Minimap window stands
			// beside the minimap down to its foot (centred on the minimap the tall window no longer fitted, and went over the
			// Talking Head)
			const Int edge = dp( 12 );
			for( Int t = 0; t < 4; t++ )
			{
				const IRegion2D at = tries[ t ];
				if( t < 2 )
					tries[ t ] = editRect( at.lo.x, MAX( 0, MIN( MAX( at.lo.y, edge ), H - edge - ph ) ), pw, ph );
				else
					tries[ t ] = editRect( MAX( 0, MIN( MAX( at.lo.x, edge ), W - edge - pw ) ), at.lo.y, pw, ph );
			}
			// ...and the side ones on past any other piece they would lie on, as the picture's Minimap window stands clear of the
			// Talking Head above the minimap
			for( Int t = 0; t < 2; t++ )
			{
				for( Int step = 0; step < 4; step++ )
				{
					Bool moved = FALSE;
					for( Int other = 0; other < HUD_ELEMENT_COUNT; other++ )
					{
						IRegion2D o;
						if( other == theEditSelected || !HudLayout_reported( other, &o ) || !editOverlap( tries[ t ], o ) )
							continue;
						tries[ t ] = editRect( t == 0 ? o.hi.x + gap : o.lo.x - gap - pw, tries[ t ].lo.y, pw, ph );
						moved = TRUE;
					}
					if( !moved )
						break;
				}
			}
			Int pick = -1;
			for( Int pass = 0; pass < 2 && pick < 0; pass++ )
			{
				for( Int t = 0; t < 4 && pick < 0; t++ )
				{
					const IRegion2D &r = tries[ t ];
					const Bool fits = r.lo.x >= 0 && r.lo.y >= 0 && r.hi.x <= W && r.hi.y <= H;
					if( fits && ( pass == 1 || !editOverlap( r, g->main ) ) )
						pick = t;
				}
			}
			theEditPieceWinAt = tries[ pick < 0 ? 0 : pick ].lo;
			theEditPieceWinFor = theEditSelected;
		}
		IRegion2D win = editRect( theEditPieceWinAt.x + theEditPieceShift.x, theEditPieceWinAt.y + theEditPieceShift.y, pw, ph );
		editClampOnScreen( &win, W, H );
		g->pieceWin = win;
		g->pieceTitle = editRect( win.lo.x, win.lo.y, pw, dp( 64 ) );
		g->pieceClose = editRect( win.hi.x - dp( 55 ), win.lo.y + dp( 19 ), dp( 38 ), dp( 38 ) );
		rows( win.lo.x, win.lo.y );
	}
	else
		theEditPieceWinFor = -1;		// no piece picked: the next one's window is placed beside it afresh

	// the sounds' list, hanging from the pill that opened it: under it, over it where there is no room
	if( theEditPickSlot >= 0 )
	{
		IRegion2D anchor = editRect( 0, 0, 0, 0 );
		Bool found = FALSE;
		if( theEditPickFromPiece )
		{
			if( g->piece && g->pieceSoundRow && g->pieceSoundSlot == theEditPickSlot )
			{
				anchor = g->pieceSoundPill;
				found = TRUE;
			}
		}
		else if( g->soundWin && theEditPickSlot < GLASS_SLOTS )
		{
			anchor = g->soundPill[ theEditPickSlot ];
			found = TRUE;
		}
		if( !found )
			theEditPickSlot = -1;		// what opened it is gone
		else
		{
			const Int count = MIN( GlassSound_libraryCount(), 256 );
			const Int rows = MAX( 1, MIN( count, (Int)EDIT_PICK_ROWS ) );
			theEditPickScroll = MAX( 0, MIN( theEditPickScroll, count - rows ) );
			const Int lw = MAX( anchor.hi.x - anchor.lo.x, dp( 420 ) );
			const Int lh = dp( (Real)( 8 + rows * 44 + 8 + 74 ) );		// the rows, then the quiet foot with the folder
			Int ly = anchor.hi.y + dp( 4 );
			if( ly + lh > H )
				ly = anchor.lo.y - dp( 4 ) - lh;
			IRegion2D rect = editRect( anchor.lo.x, ly, lw, lh );
			editClampOnScreen( &rect, W, H );
			g->pick = TRUE;
			g->pickSlot = theEditPickSlot;
			g->pickAnchor = anchor;
			g->pickRect = rect;
			g->pickCount = count;
			g->pickRows = count > 0 ? rows : 0;
			g->pickFirst = theEditPickScroll;
			const Int bar = count > rows ? dp( 14 ) : 0;
			for( Int r = 0; r < g->pickRows; r++ )
			{
				g->pickRow[ r ] = editRect( rect.lo.x + dp( 8 ), rect.lo.y + dp( (Real)( 8 + r * 44 ) ), lw - dp( 16 ) - bar, dp( 40 ) );
				g->pickPlay[ r ] = editRect( g->pickRow[ r ].hi.x - dp( 38 ), g->pickRow[ r ].lo.y + dp( 6 ), dp( 28 ), dp( 28 ) );
			}
			g->pickBar = bar > 0 ? editRect( rect.hi.x - dp( 16 ), rect.lo.y + dp( 12 ), dp( 5 ), dp( (Real)( rows * 44 - 8 ) ) ) : editRect( 0, 0, 0, 0 );
			const Int foot = rect.lo.y + dp( (Real)( 8 + rows * 44 + 8 ) );
			g->pickFolder.x = rect.lo.x + dp( 18 );
			g->pickFolder.y = foot + dp( 22 );
			g->pickHint.x = rect.lo.x + dp( 18 );
			g->pickHint.y = foot + dp( 46 );
			g->pickTextWidth = lw - dp( 36 );
		}
	}

	editMeasureMenus( g );
}

/// (G67) what Thematic is, in two lines under it in the countdown voice menu: the superweapons' countdown's, or the strike's;
/// (G68) plain China and plain GLA have their own EVA now; (G72) plain USA's strike stays Kolt's
static UnicodeString editVoiceNote( Int forWhom, Int line )
{
	if( forWhom == EDIT_VOICE_FOR_STRIKE )
		return UnicodeString( line == 0 ? u"Your own general counts the strike down" : u"(plain China and GLA: their own EVA; else Kolt)" );
	return UnicodeString( line == 0 ? u"The general who owns the superweapon counts it down" : u"(plain USA, China and GLA: their own EVA)" );
}

//-------------------------------------------------------------------------------------------------
/// what stands over the windows: the Selection Bar's logo menu, the question on leaving, the tutorial's tip -
/// placed the same under the glass and without it
//-------------------------------------------------------------------------------------------------
static void editMeasureMenus( EditLayout *g )
{
	const Real u = g->u;
	const Int W = g->W, H = g->H;
	// the logo menu, beside the Selection Bar's window: the general's own first, then the folder's pictures,
	// in two columns once there are more than eight
	g->logoMenu = theEditLogoMenuOpen && g->piece && g->logoRow;
	if( !g->logoMenu )
		theEditLogoMenuOpen = FALSE;
	else
	{
		g->logoItems = MIN( HudLogo_count(), (Int)EDIT_LOGO_ITEMS );
		const Int cols = g->logoItems > 8 ? 2 : 1;
		const Int rows = ( g->logoItems + cols - 1 ) / cols;
		// an item is as wide as the longest name needs: its picture, the gap, the name and a margin
		GameFont *itemFont = g->glass ? editGlassFont( u, 20.0f, 600 ) : editFont( u, 15, FALSE );
		Int longest = 0;
		for( Int i = 0; i < g->logoItems; i++ )
		{
			Int w = 0, h = 0;
			editTextSize( HudLogo_name( i ), itemFont, 0, &w, &h );
			longest = MAX( longest, w );
		}
		const Int itemH = editPx( u, 52 ), pad = editPx( u, 12 ), titleH = editPx( u, 40 );
		const Int itemW = MAX( editPx( u, 380 ), editPx( u, 6 ) + ( itemH - editPx( u, 10 ) ) + editPx( u, 10 ) + longest + editPx( u, 18 ) );
		const Int mw = cols * itemW + ( cols - 1 ) * editPx( u, 8 ) + 2 * pad;
		const Int mh = titleH + rows * itemH + 2 * pad;
		// against the window's side, so the two read and move as one
		Int mx = g->pieceWin.hi.x + editPx( u, 4 );
		if( mx + mw > W )
			mx = g->pieceWin.lo.x - editPx( u, 4 ) - mw;
		IRegion2D win = editRect( mx, g->pieceWin.lo.y, mw, mh );
		editClampOnScreen( &win, W, H );
		g->logoMenuWin = win;
		g->logoMenuTitle = editRect( win.lo.x, win.lo.y, mw, titleH );
		for( Int i = 0; i < g->logoItems; i++ )
		{
			const Int col = i / rows, row = i % rows;
			g->logoItem[ i ] = editRect( win.lo.x + pad + col * ( itemW + editPx( u, 8 ) ), win.lo.y + titleH + pad + row * itemH,
																	 itemW, itemH - editPx( u, 4 ) );
		}
	}

	// (2026-12-05 G11) the Superweapon Timers' "Count for" menu, beside its window as the logo menu is beside the
	// Selection Bar's; (2026-12-11 G17) now the Timers menu: a line for All, each group and each general, on each the
	// Show ticks and the Voice ticks for the enemies', the allies' and his own, under their columns' heads
	g->countForMenu = theEditCountForMenuOpen && g->piece && g->swRows;
	if( !g->countForMenu )
		theEditCountForMenuOpen = FALSE;
	else
	{
		// sizes in the glass's own units, and the plain window's
		auto size = [ & ]( Real glass, Real plain ) -> Int { return g->glass ? editDp( u, glass ) : editPx( u, plain ); };
		GameFont *nameFont = g->glass ? editGlassFont( u, 20.0f, 800 ) : editFont( u, 14, TRUE );
		g->swLines = editSwLines( g->swLineKind, g->swLineIndex );
		const Int indent = size( 24, 16 );
		Int nameW = 0, groups = 0;
		for( Int l = 0; l < g->swLines; l++ )
		{
			nameW = MAX( nameW, editTextWidth( editSwLineName( g->swLineKind[ l ], g->swLineIndex[ l ] ), nameFont )
															+ ( g->swLineKind[ l ] == EDIT_SW_LINE_ROW ? indent : 0 ) );
			if( g->swLineKind[ l ] == EDIT_SW_LINE_GROUP )
				groups++;
		}
		const Int lineH = size( 38, 26 ), pad = size( 18, 12 ), titleH = size( 60, 38 ), headH = size( 66, 44 );
		const Int pitch = size( 76, 52 ), apart = size( 26, 18 ), tick = size( 26, 18 ), groupGap = size( 10, 6 );
		const Int nameGap = size( 22, 14 );
		const Int mw = pad + nameW + nameGap + EDIT_SW_TICKS * pitch + apart + pad;
		const Int mh = titleH + headH + g->swLines * lineH + groups * groupGap + pad;
		Int mx = g->pieceWin.hi.x + editPx( u, 4 );
		if( mx + mw > W )
			mx = g->pieceWin.lo.x - editPx( u, 4 ) - mw;
		// level with the button that opened it, as far as the screen lets it
		IRegion2D win = editRect( mx, g->swForButton.lo.y - titleH - pad, mw, mh );
		editClampOnScreen( &win, W, H );
		g->countForMenuWin = win;
		g->countForMenuTitle = editRect( win.lo.x, win.lo.y, mw, titleH );
		const Int colsX = win.lo.x + pad + nameW + nameGap;
		for( Int col = 0; col < EDIT_SW_TICKS; col++ )
		{
			g->swHead[ col ].x = colsX + col * pitch + ( col >= HUD_SW_SIDES ? apart : 0 ) + pitch / 2;
			g->swHead[ col ].y = win.lo.y + titleH + headH * 3 / 4;
		}
		for( Int half = 0; half < 2; half++ )
		{
			g->swHeadGroup[ half ].x = ( g->swHead[ half * HUD_SW_SIDES ].x + g->swHead[ half * HUD_SW_SIDES + HUD_SW_SIDES - 1 ].x ) / 2;
			g->swHeadGroup[ half ].y = win.lo.y + titleH + headH / 4;
		}
		Int y = win.lo.y + titleH + headH;
		for( Int l = 0; l < g->swLines; l++ )
		{
			if( g->swLineKind[ l ] == EDIT_SW_LINE_GROUP )
				y += groupGap;
			const Int mid = y + lineH / 2;
			g->swLineName[ l ].x = win.lo.x + pad + ( g->swLineKind[ l ] == EDIT_SW_LINE_ROW ? indent : 0 );
			g->swLineName[ l ].y = mid;
			for( Int col = 0; col < EDIT_SW_TICKS; col++ )
				g->swTick[ l ][ col ] = editRect( g->swHead[ col ].x - tick / 2, mid - tick / 2, tick, tick );
			y += lineH;
		}
	}

	// (G67) the countdown voice's name between its arrows is a button, in the Superweapon Timers' window and in the Strike Groups
	// gauge's; its menu stands beside the window as the logo menu
	// does (2026-12-15), goes with it when it is moved, and goes to
	// its other side where there is no room: Thematic on its own
	// line with what it means under it, then every voice by name
	g->swVoiceName = editRect( 0, 0, 0, 0 );
	g->gaugeVoiceName = editRect( 0, 0, 0, 0 );
	if( g->piece && g->swRows )
		g->swVoiceName = editRect( g->swVoiceLess.hi.x + editPx( u, 3 ), g->swVoiceLess.lo.y - editPx( u, 3 ),
															 g->swVoiceMore.lo.x - editPx( u, 3 ) - ( g->swVoiceLess.hi.x + editPx( u, 3 ) ),
															 g->swVoiceLess.hi.y - g->swVoiceLess.lo.y + 2 * editPx( u, 3 ) );
	if( g->piece && g->gaugeVoice )
	{
		const IRegion2D &less = g->gaugeLess[ GAUGE_ROW_VOICE ], &more = g->gaugeMore[ GAUGE_ROW_VOICE ];
		g->gaugeVoiceName = editRect( less.hi.x + editPx( u, 3 ), less.lo.y - editPx( u, 3 ), more.lo.x - editPx( u, 3 ) - ( less.hi.x + editPx( u, 3 ) ),
																	less.hi.y - less.lo.y + 2 * editPx( u, 3 ) );
	}
	g->voiceMenu = g->piece && ( ( theEditVoiceMenuFor == EDIT_VOICE_FOR_SUPERWEAPONS && g->swRows )
															 || ( theEditVoiceMenuFor == EDIT_VOICE_FOR_STRIKE && g->gaugeVoice ) );
	if( !g->voiceMenu )
		theEditVoiceMenuFor = EDIT_VOICE_FOR_NONE;
	else
	{
		auto size = [ & ]( Real glass, Real plain ) -> Int { return g->glass ? editDp( u, glass ) : editPx( u, plain ); };
		GameFont *itemFont = g->glass ? editGlassFont( u, 20.0f, 700 ) : editFont( u, 15, FALSE );
		GameFont *noteFont = g->glass ? editGlassFont( u, 17.0f, 500 ) : editFont( u, 13, FALSE );
		g->voiceItems = MIN( CountdownVoices_count(), (Int)EDIT_VOICE_ITEMS );
		// Thematic (the first) across the top; the voices under it, in two columns once there are more than seven
		const Int others = MAX( 0, g->voiceItems - 1 );
		const Int cols = others > 7 ? 2 : 1;
		const Int rows = ( others + cols - 1 ) / cols;
		Int longest = 0, thematicW = 0, noteW = 0;
		for( Int i = 0; i < g->voiceItems; i++ )
		{
			const Int w = editTextWidth( UnicodeString( CountdownVoices_name( i ) ), itemFont );
			if( i == 0 )
				thematicW = w;
			else
				longest = MAX( longest, w );
		}
		for( Int line = 0; line < 2; line++ )
			noteW = MAX( noteW, editTextWidth( editVoiceNote( theEditVoiceMenuFor, line ), noteFont ) + size( 16, 10 ) );
		const Int itemH = size( 46, 30 ), pad = size( 18, 12 ), titleH = size( 60, 38 ), gap = size( 10, 6 ), noteLine = size( 28, 18 );
		const Int inside = size( 44, 24 );		// an item's margins round its name
		Int itemW = longest + inside;
		const Int mw = MAX( MAX( cols * itemW + ( cols - 1 ) * gap, thematicW + inside ), noteW ) + 2 * pad;
		itemW = ( mw - 2 * pad - ( cols - 1 ) * gap ) / MAX( 1, cols );
		const Int mh = titleH + itemH + 2 * noteLine + pad / 2 + rows * itemH + pad;
		const IRegion2D &opener = theEditVoiceMenuFor == EDIT_VOICE_FOR_STRIKE ? g->gaugeVoiceName : g->swVoiceName;
		// against the window's side, so the two read and move as one; the other side when the screen ends first
		Int mx = g->pieceWin.hi.x + editPx( u, 4 );
		if( mx + mw > W )
			mx = g->pieceWin.lo.x - editPx( u, 4 ) - mw;
		// level with the name that opened it, as far as the screen lets it
		IRegion2D win = editRect( mx, opener.lo.y - titleH - pad, mw, mh );
		editClampOnScreen( &win, W, H );
		g->voiceMenuWin = win;
		g->voiceMenuTitle = editRect( win.lo.x, win.lo.y, mw, titleH );
		const Int top = win.lo.y + titleH;
		if( g->voiceItems > 0 )
			g->voiceItem[ 0 ] = editRect( win.lo.x + pad, top, mw - 2 * pad, itemH - size( 6, 4 ) );
		for( Int line = 0; line < 2; line++ )
		{
			g->voiceNote[ line ].x = win.lo.x + pad + size( 16, 10 );
			g->voiceNote[ line ].y = top + itemH + line * noteLine + noteLine / 2;
		}
		const Int gridTop = top + itemH + 2 * noteLine + pad / 2;
		for( Int i = 1; i < g->voiceItems; i++ )
		{
			const Int k = i - 1, col = k / MAX( 1, rows ), row = k % MAX( 1, rows );
			g->voiceItem[ i ] = editRect( win.lo.x + pad + col * ( itemW + gap ), gridTop + row * itemH, itemW, itemH - size( 6, 4 ) );
		}
	}

	// (2026-12-11 G21) the Command Bar's Small buttons menu, beside its window as the Timers menu is beside its own: a
	// line for All, each side and each button, its tick under "Don't show"; (G22) a Height column beside the ticks, each
	// side's height on its line and its slide standing up beside its four buttons, and "Move both sides together" last.
	// (G23) the "Don't show" ticks right after the names, the
	// Height column after them; "Move both sides together" with
	// its tick before its words, as the windows' own ticks are, so its long name does not push the ticks away
	g->smallMenu = theEditSmallMenuOpen && g->piece && g->smallRow;
	if( !g->smallMenu )
		theEditSmallMenuOpen = FALSE;
	else
	{
		auto size = [ & ]( Real glass, Real plain ) -> Int { return g->glass ? editDp( u, glass ) : editPx( u, plain ); };
		GameFont *nameFont = g->glass ? editGlassFont( u, 20.0f, 800 ) : editFont( u, 14, TRUE );
		GameFont *headFont = g->glass ? editGlassFont( u, 18.0f, 700 ) : editFont( u, 12, TRUE );
		g->smallLines = editSmallLines( g->smallLineKind, g->smallLineIndex );
		const Int indent = size( 24, 16 );
		Int nameW = 0, groups = 0;
		for( Int l = 0; l < g->smallLines; l++ )
		{
			nameW = MAX( nameW, editTextWidth( editSmallLineName( g->smallLineKind[ l ], g->smallLineIndex[ l ] ), nameFont )
															+ ( g->smallLineKind[ l ] == EDIT_SW_LINE_ROW ? indent : 0 ) );
			if( g->smallLineKind[ l ] == EDIT_SW_LINE_GROUP )
				groups++;
		}
		const Int headW = editTextWidth( UnicodeString( u"Don't show" ), headFont );
		const Int heightW = MAX( editTextWidth( UnicodeString( u"Height" ), headFont ), editTextWidth( UnicodeString( u"100%" ), headFont ) )
												+ size( 16, 10 );
		const Int lineH = size( 38, 26 ), pad = size( 18, 12 ), titleH = size( 60, 38 ), headH = size( 44, 30 );
		const Int tick = size( 26, 18 ), groupGap = size( 10, 6 ), nameGap = size( 22, 14 ), colGap = size( 10, 6 );
		const Int colW = MAX( headW, tick ) + size( 8, 6 );
		const Int togetherGap = size( 12, 8 );
		const Int togetherW = tick + togetherGap + editTextWidth( UnicodeString( u"Move both sides together" ), nameFont );
		const Int mw = MAX( MAX( pad + nameW + nameGap + colW + colGap + heightW + pad, pad + togetherW + pad ),
												editTextWidth( UnicodeString( u"Small buttons" ), nameFont ) + 2 * pad );
		const Int mh = titleH + headH + g->smallLines * lineH + ( groups + 1 ) * groupGap + lineH + pad;
		Int mx = g->pieceWin.hi.x + editPx( u, 4 );
		if( mx + mw > W )
			mx = g->pieceWin.lo.x - editPx( u, 4 ) - mw;
		// level with the button that opened it, as far as the screen lets it
		IRegion2D win = editRect( mx, g->smallButton.lo.y - titleH - pad, mw, mh );
		editClampOnScreen( &win, W, H );
		g->smallMenuWin = win;
		g->smallMenuTitle = editRect( win.lo.x, win.lo.y, mw, titleH );
		g->smallHead.x = win.lo.x + pad + nameW + nameGap + colW / 2;
		g->smallHead.y = win.lo.y + titleH + headH / 2;
		g->smallHeightHead.x = win.lo.x + pad + nameW + nameGap + colW + colGap + heightW / 2;
		g->smallHeightHead.y = g->smallHead.y;
		g->smallHeightCol = editRect( g->smallHeightHead.x - heightW / 2, win.lo.y + titleH, heightW, mh - titleH );
		Int lineTop[ EDIT_SMALL_LINES ];
		Int y = win.lo.y + titleH + headH;
		for( Int l = 0; l < g->smallLines; l++ )
		{
			if( g->smallLineKind[ l ] == EDIT_SW_LINE_GROUP )
				y += groupGap;
			lineTop[ l ] = y;
			const Int mid = y + lineH / 2;
			g->smallLineName[ l ].x = win.lo.x + pad + ( g->smallLineKind[ l ] == EDIT_SW_LINE_ROW ? indent : 0 );
			g->smallLineName[ l ].y = mid;
			g->smallTick[ l ] = editRect( g->smallHead.x - tick / 2, mid - tick / 2, tick, tick );
			y += lineH;
		}
		// each side's height: in words on its line, its slide beside its buttons, an arrow at each end
		const Int arrowH = size( 26, 16 ), arrowGap = size( 4, 3 );
		for( Int side = 0; side < HUD_SMALL_SIDES; side++ )
		{
			g->smallHeightValue[ side ].x = g->smallHeightHead.x;
			g->smallHeightValue[ side ].y = g->smallHead.y;
			g->smallHeightUp[ side ] = g->smallHeightTrack[ side ] = g->smallHeightDown[ side ] = editRect( 0, 0, 0, 0 );
			for( Int l = 0; l < g->smallLines; l++ )
			{
				if( g->smallLineKind[ l ] != EDIT_SW_LINE_GROUP || g->smallLineIndex[ l ] != side )
					continue;
				Int last = l;
				while( last + 1 < g->smallLines && g->smallLineKind[ last + 1 ] == EDIT_SW_LINE_ROW )
					last++;
				g->smallHeightValue[ side ].y = lineTop[ l ] + lineH / 2;
				if( last > l )
				{
					const Int top = lineTop[ l + 1 ], bottom = lineTop[ last ] + lineH, colLo = g->smallHeightCol.lo.x;
					g->smallHeightUp[ side ] = editRect( colLo, top, heightW, arrowH );
					g->smallHeightDown[ side ] = editRect( colLo, bottom - arrowH, heightW, arrowH );
					g->smallHeightTrack[ side ] = editRect( colLo, top + arrowH + arrowGap, heightW, MAX( 1, bottom - top - 2 * ( arrowH + arrowGap ) ) );
				}
				break;
			}
		}
		// "Move both sides together": its tick first, then its words
		y += groupGap;
		g->smallTogetherTick = editRect( win.lo.x + pad, y + lineH / 2 - tick / 2, tick, tick );
		g->smallTogetherName.x = g->smallTogetherTick.hi.x + togetherGap;
		g->smallTogetherName.y = y + lineH / 2;
	}

	// the question on leaving with changes not saved, over the main window
	g->confirm = theEditConfirm;
	if( g->confirm )
	{
		const Int cw = editPx( u, 580 ), ch = editPx( u, 136 );
		IRegion2D win = editRect( ( g->main.lo.x + g->main.hi.x ) / 2 - cw / 2, g->main.lo.y + editPx( u, 30 ), cw, ch );
		editClampOnScreen( &win, W, H );
		g->confirmWin = win;
		const Int bw = editPx( u, 170 ), bh = editPx( u, 32 ), gap = editPx( u, 14 );
		const Int bx = ( win.lo.x + win.hi.x ) / 2 - ( 3 * bw + 2 * gap ) / 2;
		for( Int i = 0; i < 3; i++ )
			g->confirmButton[ i ] = editRect( bx + i * ( bw + gap ), win.hi.y - bh - editPx( u, 18 ), bw, bh );
	}

	// the tutorial's tip, beside what it is about
	g->tip = theEditTutorial >= 0 && theEditTutorial < TUTORIAL_STEPS;
	g->tipTargeted = FALSE;
	if( g->tip )
	{
		// (2026-12-05 G15) the small buttons' step says more, so its tip is wider
		const Int tw = editPx( u, theEditTutorial == TUTORIAL_BUTTON_STEP ? 420 : 340 );
		g->tipTextWidth = tw - editPx( u, 40 );
		Int textW = 0, textH = 0;
		editTextSize( editTutorialText( theEditTutorial ), g->glass ? editGlassFont( u, 20.0f, 600 ) : editFont( u, 15, FALSE ),
							 g->tipTextWidth, &textW, &textH );
		const Int th = editPx( u, 20 ) + textH + editPx( u, 16 ) + editPx( u, 30 ) + editPx( u, 18 );
		Int targetY = ( g->main.lo.y + g->main.hi.y ) / 2;
		if( theEditTutorial == 0 )
			targetY = ( g->layoutBox.lo.y + g->layoutBox.hi.y ) / 2;
		else if( theEditTutorial == 1 )
			targetY = g->list ? ( g->listBox.lo.y + g->listBox.hi.y ) / 2 : ( g->collapse.lo.y + g->collapse.hi.y ) / 2;
		else if( theEditTutorial == 2 )
			targetY = ( g->advanced.lo.y + g->advanced.hi.y ) / 2;
		IRegion2D win;
		IRegion2D button;
		const Int tipButton = theEditTutorial == TUTORIAL_BUTTON_STEP ? editTutorialButton() : -1;
		if( tipButton >= 0 && HudSlideButton_rect( tipButton, &button ) )
		{
			// (2026-12-05 G15) beside the small button it is about, its arrow pointing at it; on its left when the screen
			// has no room on its right
			const Int gap = editPx( u, 30 );
			const Int cy = ( button.lo.y + button.hi.y ) / 2;
			win = editRect( button.hi.x + gap, cy - th / 2, tw, th );
			g->tipSide = -1;
			g->tipPoint.x = button.hi.x + editPx( u, 8 );
			if( win.hi.x > W )
			{
				win = editRect( button.lo.x - gap - tw, cy - th / 2, tw, th );
				g->tipSide = 1;
				g->tipPoint.x = button.lo.x - editPx( u, 8 );
			}
			g->tipPoint.y = cy;
			g->tipTargeted = TRUE;
			g->tipTarget = button;
		}
		else if( theEditTutorial == TUTORIAL_STEPS - 1 )
		{
			win = editRect( ( g->main.lo.x + g->main.hi.x ) / 2 - tw / 2, g->main.hi.y + editPx( u, 40 ), tw, th );
			g->tipSide = 0;
		}
		else
		{
			const Int gap = editPx( u, 30 );
			win = editRect( g->main.hi.x + gap, targetY - th / 2, tw, th );
			g->tipSide = -1;
			g->tipPoint.x = g->main.hi.x + editPx( u, 6 );
			if( win.hi.x > W )
			{
				win = editRect( g->main.lo.x - gap - tw, targetY - th / 2, tw, th );
				g->tipSide = 1;
				g->tipPoint.x = g->main.lo.x - editPx( u, 6 );
			}
			g->tipPoint.y = targetY;
		}
		editClampOnScreen( &win, W, H );
		g->tipWin = win;
		g->tipButton = editRect( ( win.lo.x + win.hi.x ) / 2 - editPx( u, 70 ), win.hi.y - editPx( u, 18 ) - editPx( u, 30 ), editPx( u, 140 ), editPx( u, 30 ) );
	}
}

static void editMeasure( EditLayout *g )
{
	const Int W = TheDisplay->getWidth(), H = TheDisplay->getHeight();
	const Real u = MAX( 0.75f, H / 1080.0f );
	g->u = u;
	g->W = W;
	g->H = H;
	// (2026-12-04) Frosted Glass: while the bar wears it, the picture's places
	g->glass = editGlassOn();
	g->look = editGlassLookNow();
	g->sections = 0;
	g->glassWin = FALSE;
	g->soundWin = FALSE;
	g->pieceSoundRow = FALSE;
	g->pieceSoundSlot = -1;
	g->pick = FALSE;
	g->glassColourRows = FALSE;		// (G4) only the glass windows have them
	g->powerRows = FALSE;					// (2026-12-05) ...and the power figures' rows: there are no figures without the glass
	for( Int p = 0; p < EDIT_PAIRS; p++ )
		g->pairRows[ p ] = FALSE;		// (G61) both windows have these: set with the piece
	g->gaugeRows = FALSE;
	for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
		g->gaugeShown[ r ] = FALSE;
	g->gaugeVoice = FALSE;
	g->gaugePlay = editRect( 0, 0, 0, 0 );			// (G68) the gauge's Preview: laid out under its voice's row
	g->gaugePlayTrack = editRect( 0, 0, 0, 0 );
	if( g->glass )
	{
		editMeasureGlass( g );
		return;
	}

	// the main window: at the top in the middle until the player drags it by its title.  Its right column
	// stands as far over as the longest name in the left one needs, and the window is as wide as the
	// right one's longest name needs, whatever size the font came out at
	GameFont *rowFont = editFont( u, 16, FALSE );
	Int nameW[ 2 ] = { 0, 0 };
	{
		auto measure = [ & ]( const Int *pieces, Int count )
		{
			for( Int i = 0; i < count; i++ )
			{
				Int w = 0, h = 0;
				editTextSize( UnicodeString( HudLayout_label( pieces[ i ] ) ), rowFont, 0, &w, &h );
				nameW[ i % 2 ] = MAX( nameW[ i % 2 ], w );
			}
		};
		measure( theEditBasicPieces, (Int)( sizeof( theEditBasicPieces ) / sizeof( theEditBasicPieces[ 0 ] ) ) );
		for( Int s = 0; s < 2; s++ )
			measure( theEditSections[ s ].pieces, theEditSections[ s ].count );
		Int w = 0, h = 0;
		editTextSize( UnicodeString( u"Advanced Options" ), rowFont, 0, &w, &h );
		nameW[ 1 ] = MAX( nameW[ 1 ], w );
		editTextSize( UnicodeString( u"Don't show tutorials" ), editFont( u, 14, FALSE ), 0, &w, &h );
		nameW[ 1 ] = MAX( nameW[ 1 ], w );
	}
	const Int box = editPx( u, 24 );
	const Int nameIn = box + editPx( u, 12 );		// a box and the gap before its name
	const Int rightX = MAX( editPx( u, 336 ), editPx( u, 36 ) + nameIn + nameW[ 0 ] + editPx( u, 28 ) );
	const Int mainW = MAX( editPx( u, 600 ), rightX + nameIn + nameW[ 1 ] + editPx( u, 36 ) );
	const Int x0 = ( W - mainW ) / 2 + theEditMainShift.x;
	const Int y0 = editPx( u, 70 ) + theEditMainShift.y;
	Int y = y0;
	g->layoutLabel.x = x0 + editPx( u, 24 );
	g->layoutLabel.y = y0 + editPx( u, 52 );
	g->layoutBox = editRect( x0 + editPx( u, 24 ), y0 + editPx( u, 64 ), editPx( u, 250 ), editPx( u, 30 ) );
	g->layoutItem[ 0 ] = editRect( g->layoutBox.lo.x, g->layoutBox.hi.y, g->layoutBox.hi.x - g->layoutBox.lo.x, editPx( u, 28 ) );
	g->layoutItem[ 1 ] = editRect( g->layoutBox.lo.x, g->layoutItem[ 0 ].hi.y, g->layoutBox.hi.x - g->layoutBox.lo.x, editPx( u, 28 ) );
	g->noTutorials = editRect( x0 + rightX, y0 + editPx( u, 68 ), editPx( u, 22 ), editPx( u, 22 ) );

	y = y0 + editPx( u, 112 );
	g->showGrid = editRect( x0 + editPx( u, 24 ), y, box, box );
	g->gridValue.x = x0 + mainW - editPx( u, 68 );
	g->gridValue.y = y + box / 2;
	g->gridMore = editRect( g->gridValue.x - editPx( u, 30 ), y, editPx( u, 18 ), box );
	g->gridLess = editRect( x0 + editPx( u, 220 ), y, editPx( u, 18 ), box );
	g->gridTrack = editRect( x0 + editPx( u, 242 ), y + box / 2 - editPx( u, 4 ), g->gridMore.lo.x - editPx( u, 4 ) - ( x0 + editPx( u, 242 ) ),
													 editPx( u, 8 ) );
	// the aspect ratio guide's dropdown, right under the grid it goes with
	y = y0 + editPx( u, 148 );
	{
		Int labelW = 0, labelH = 0;
		editTextSize( UnicodeString( u"Aspect Ratio Guide:" ), rowFont, 0, &labelW, &labelH );
		g->aspectLabel.x = x0 + editPx( u, 24 );
		g->aspectLabel.y = y + editPx( u, 15 );
		g->aspectBox = editRect( g->aspectLabel.x + labelW + editPx( u, 16 ), y, editPx( u, 150 ), editPx( u, 30 ) );
		for( Int i = 0; i < EDIT_ASPECT_ITEMS; i++ )
			g->aspectItem[ i ] = editRect( g->aspectBox.lo.x, g->aspectBox.hi.y + i * editPx( u, 28 ), g->aspectBox.hi.x - g->aspectBox.lo.x, editPx( u, 28 ) );
	}
	y = y0 + editPx( u, 186 );
	g->snap = editRect( x0 + editPx( u, 24 ), y, box, box );
	g->advanced = editRect( x0 + rightX, y, box, box );
	y = y0 + editPx( u, 224 );

	// the bar's style: its name in a dropdown, the list of the bars below it when open
	g->styleLabel.x = x0 + editPx( u, 24 );
	g->styleLabel.y = y + editPx( u, 15 );
	g->styleBox = editRect( x0 + editPx( u, 150 ), y, mainW - editPx( u, 150 + 24 ), editPx( u, 30 ) );
	g->styleItems = MIN( HudStyle_count(), (Int)EDIT_STYLE_ITEMS );
	{
		// the open list is as wide as its longest name or maker's line needs (a bar's own About.txt can say
		// anything), never narrower than the box; it hangs from the box, pulled back left only as far as it
		// must be to stay on the screen
		GameFont *nameFont = editFont( u, 16, FALSE );
		GameFont *creditFont = editFont( u, 12, FALSE );
		Int listW = g->styleBox.hi.x - g->styleBox.lo.x;
		for( Int i = 0; i < g->styleItems; i++ )
		{
			Int w = 0, h = 0;
			editTextSize( HudStyle_name( i ), nameFont, 0, &w, &h );
			listW = MAX( listW, editPx( u, 12 ) + w + editPx( u, 18 ) );
			editTextSize( HudStyle_credits( i ), creditFont, 0, &w, &h );
			listW = MAX( listW, editPx( u, 12 ) + w + editPx( u, 18 ) );
		}
		listW = MIN( listW, W );
		Int listX = g->styleBox.lo.x;
		if( listX + listW > W )
			listX = W - listW;
		if( listX < 0 )
			listX = 0;
		for( Int i = 0; i < g->styleItems; i++ )
			g->styleItem[ i ] = editRect( listX, g->styleBox.hi.y + i * editPx( u, 52 ), listW, editPx( u, 52 ) );
	}
	y = y0 + editPx( u, 268 );

	// the colours: the profile, the theme colour and the alert colour, each a box a click steps on
	g->colorLabel.x = x0 + editPx( u, 24 );
	g->colorLabel.y = y + editPx( u, 15 );
	{
		const Int left = x0 + editPx( u, 150 );
		const Int gap = editPx( u, 8 );
		const Int each = ( mainW - editPx( u, 150 + 24 ) - gap ) / 2;
		g->colorProfile = editRect( left, y, each, editPx( u, 30 ) );
		g->colorTheme = editRect( left + each + gap, y, each, editPx( u, 30 ) );
	}
	y = y0 + editPx( u, 312 );

	// (2026-12-11 G23) the HUD's font: its name in a dropdown, the families below it when open
	g->fontLabel.x = x0 + editPx( u, 24 );
	g->fontLabel.y = y + editPx( u, 15 );
	g->fontBox = editRect( x0 + editPx( u, 150 ), y, mainW - editPx( u, 150 + 24 ), editPx( u, 30 ) );
	g->fontItems = MIN( GlassFont_families(), 16 );
	for( Int i = 0; i < g->fontItems; i++ )
		g->fontItem[ i ] = editRect( g->fontBox.lo.x, g->fontBox.hi.y + i * editPx( u, 30 ), g->fontBox.hi.x - g->fontBox.lo.x, editPx( u, 30 ) );
	g->fontList = editRect( g->fontBox.lo.x, g->fontBox.hi.y, g->fontBox.hi.x - g->fontBox.lo.x, g->fontItems * editPx( u, 30 ) );
	y = y0 + editPx( u, 356 );

	// the list: the pieces not always on screen, or every piece by kind with Advanced Options
	g->list = !theEditCollapsed;
	g->headers = 0;
	g->rows = 0;
	if( g->list )
	{
		const Int listTop = y;
		const Int rowH = editPx( u, 32 ), headerH = editPx( u, 30 );
		const Int colX[ 2 ] = { x0 + editPx( u, 36 ), x0 + rightX };
		Int at = listTop + editPx( u, 12 );
		auto addRows = [ & ]( const Int *pieces, Int count )
		{
			for( Int i = 0; i < count && g->rows < EDIT_LIST_ROWS; i++ )
			{
				EditListRow &row = g->row[ g->rows++ ];
				row.piece = pieces[ i ];
				const Int col = i % 2;
				const Int rowY = at + ( i / 2 ) * rowH;
				row.check = editRect( colX[ col ], rowY, box, box );
				row.hit = editRect( colX[ col ], rowY, nameIn + nameW[ col ] + editPx( u, 6 ), box );
			}
			at += ( ( count + 1 ) / 2 ) * rowH;
		};
		if( !theEditAdvanced )
			addRows( theEditBasicPieces, (Int)( sizeof( theEditBasicPieces ) / sizeof( theEditBasicPieces[ 0 ] ) ) );
		else
		{
			for( Int s = 0; s < 2; s++ )
			{
				g->headerAt[ g->headers ].x = x0 + editPx( u, 30 );
				g->headerAt[ g->headers ].y = at + headerH / 2 - editPx( u, 2 );
				g->headerText[ g->headers ] = theEditSections[ s ].title;
				g->headers++;
				at += headerH;
				addRows( theEditSections[ s ].pieces, theEditSections[ s ].count );
			}
		}
		g->listBox = editRect( x0 + editPx( u, 18 ), listTop, mainW - editPx( u, 36 ), at - listTop + editPx( u, 4 ) );
		y = g->listBox.hi.y + editPx( u, 6 );
	}
	g->collapse = editRect( x0 + mainW / 2 - editPx( u, 110 ), y, editPx( u, 220 ), editPx( u, 28 ) );
	y = g->collapse.hi.y + editPx( u, 8 );
	const Int buttonW = ( mainW - editPx( u, 24 ) * 2 - editPx( u, 18 ) ) / 2;
	g->revertAll = editRect( x0 + editPx( u, 24 ), y, buttonW, editPx( u, 34 ) );
	g->save = editRect( g->revertAll.hi.x + editPx( u, 18 ), y, buttonW, editPx( u, 34 ) );
	y = g->save.hi.y + editPx( u, 18 );
	g->main = editRect( x0, y0, mainW, y - y0 );
	g->title = editRect( x0, y0, mainW, editPx( u, 40 ) );
	g->close = editRect( g->main.hi.x - editPx( u, 34 ), y0 + editPx( u, 8 ), editPx( u, 24 ), editPx( u, 24 ) );
	g->info = editRect( x0 - editPx( u, 14 ), y0 - editPx( u, 14 ), editPx( u, 34 ), editPx( u, 34 ) );

	// the picked piece's own window, beside its piece and clear of the main window where it fits
	IRegion2D piece;
	g->piece = theEditSelected >= 0 && HudLayout_reported( theEditSelected, &piece );
	if( g->piece )
	{
		Int titleW = 0, titleH = 0, valueW = 0, valueH = 0;
		editTextSize( UnicodeString( HudLayout_label( theEditSelected ) ), editFont( u, 18, TRUE ), 0, &titleW, &titleH );
		editTextSize( UnicodeString( u"200%" ), rowFont, 0, &valueW, &valueH );
		// wide enough for its name clear of the close box, and its mirror on the left
		Int pw = MAX( editPx( u, 420 ), titleW + editPx( u, 2 * 48 ) );
		g->hideArtRow = editHasArt( theEditSelected );
		g->logoRow = theEditSelected == HUD_ELEMENT_SELECTION_BAR;
		g->moneyRow = theEditSelected == HUD_ELEMENT_COMMAND_BAR;
		g->smallRow = theEditSelected == HUD_ELEMENT_COMMAND_BAR;		// (2026-12-11 G21)
		g->showRow = HudLayout_hasShowWhilePlaying( theEditSelected );		// (2026-12-05 G12)
		g->pqRows = theEditSelected == HUD_ELEMENT_PRODUCTION_QUEUE;				// (2026-12-05 G13)
		g->dropRow = editDropOf( theEditSelected ) >= 0;		// (2026-12-05) the Talking Head window's too
		g->dropAllRow = theEditSelected == HUD_ELEMENT_SELECTION_BAR;
		g->swRows = theEditSelected == HUD_ELEMENT_SUPERWEAPONS;
		g->alarmRows = theEditSelected == HUD_ELEMENT_MINIMAP || theEditSelected == HUD_ELEMENT_SELECTION_BAR;
		g->alarm = theEditSelected == HUD_ELEMENT_MINIMAP ? HUD_ALARM_ATTACK : HUD_ALARM_PROMOTION;
		// (hud3, picture 7) the bar's small button: its colour block (the square ones), its blink, the Talking Head's pop-ups
		g->slide = HudSlideButton_ofElement( theEditSelected );
		g->slideRows = g->slide >= 0 && HudSlideButton_isSquare( g->slide );
		g->slideBlinkRow = g->slide >= 0 && HudSlideButton_hasAlarm( g->slide );
		g->popupsRow = theEditSelected == HUD_ELEMENT_TALKING_HEAD;
		// (2026-12-11 G29) the bar's own colour, as the glass window's: the Competitive Edition's painted pieces take one
		g->glassColourRows = HudGlass_hasColour( theEditSelected );
		// (G61) the power bar's colours (the classic bar's here), and the Strike Groups gauge's rows
		g->pairRows[ EDIT_PAIR_POWER ] = theEditSelected == HUD_ELEMENT_COMMAND_BAR;
		g->pairRows[ EDIT_PAIR_GAUGE ] = theEditSelected == HUD_ELEMENT_STRIKE_GROUPS;
		// (G69) and the General's Promotions window's, in the same places
		g->pairRows[ EDIT_PAIR_PROMO ] = theEditSelected == HUD_ELEMENT_PROMOTIONS;
		g->gaugeRows = theEditSelected == HUD_ELEMENT_STRIKE_GROUPS || theEditSelected == HUD_ELEMENT_PROMOTIONS;
		Int gaugeLines = 0;
		for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
		{
			g->gaugeShown[ r ] = g->gaugeRows && r < editRowsCount() && editGaugeRowShown( r );
			gaugeLines += g->gaugeShown[ r ] ? 1 : 0;
		}
		g->gaugeVoice = g->gaugeRows && !editRowsPromo() && g->gaugeShown[ GAUGE_ROW_VOICE ];
		if( g->gaugeVoice )
			gaugeLines++;		// (G68) its Preview row, under the voice's
		if( g->gaugeRows )
		{
			// the gauge's names and its choices' longest word, the window wider if they need it
			Int lw = 0, wordW = 0;
			for( Int r = 0; r < editRowsCount(); r++ )
				if( editGaugeInfo( r ).kind != GAUGE_KIND_TICK )
					lw = MAX( lw, editTextWidth( UnicodeString( editGaugeInfo( r ).label ), rowFont ) );
			if( editRowsPromo() )
			{
				// (G69) the Frame lights' words; and its ticks' words beside their boxes
				for( Int m = 0; m < PROMO_LIGHTS_MODES; m++ )
					wordW = MAX( wordW, editTextWidth( UnicodeString( editPromoLightsWord( m ) ), rowFont ) );
				Int tickW = 0;
				for( Int r = 0; r < editRowsCount(); r++ )
					if( editGaugeInfo( r ).kind == GAUGE_KIND_TICK )
						tickW = MAX( tickW, editTextWidth( UnicodeString( editGaugeInfo( r ).label ), rowFont ) );
				pw = MAX( pw, editPx( u, 22 + 24 + 12 ) + tickW + editPx( u, 22 ) );
			}
			else
			{
				lw = MAX( lw, editTextWidth( UnicodeString( u"Preview" ), rowFont ) );		// (G68) its Preview row
				wordW = MAX( editTextWidth( UnicodeString( u"Horizontal bar" ), rowFont ), editTextWidth( UnicodeString( u"Vertical bar" ), rowFont ) );
				for( Int s = 0; s < STRIKE_GAUGE_SHOWS; s++ )		// (G64) the Show row's words
					wordW = MAX( wordW, editTextWidth( UnicodeString( editGaugeShowWord( s ) ), rowFont ) );
			}
			// (G68) not the countdown voices' names (G66): a name is cut to fit between its arrows, never making the window wider
			pw = MAX( pw, editPx( u, 22 ) + lw + editPx( u, 12 ) + editPx( u, 18 + 10 ) + wordW + editPx( u, 10 + 18 + 22 ) );
		}
		if( g->swRows )
		{
			// (2026-12-05 G11) the "Count for" button as wide as its longest choice needs, the window wider only if it
			// would not fit in it
			Int lw = 0, forW = 0;
			lw = MAX( editTextWidth( UnicodeString( u"Countdown" ), rowFont ), editTextWidth( UnicodeString( u"Which timers" ), rowFont ) );
			// (G17) the Timers menu's word on it: All or Custom
			forW = MAX( editTextWidth( UnicodeString( u"All" ), rowFont ), editTextWidth( UnicodeString( u"Custom" ), rowFont ) );
			pw = MAX( pw, MAX( editPx( u, 120 ), editPx( u, 22 ) + lw + editPx( u, 12 ) ) + forW + editPx( u, 12 + 14 + 14 + 10 ) + editPx( u, 22 ) );
			// (G68) the countdown's words between its arrows, the right one at the window's right (the voice's under it, its name cut
			// to fit there)
			const Int countW = MAX( editTextWidth( UnicodeString( u"5-4-3-2-1" ), rowFont ), editTextWidth( UnicodeString( u"10-9-...-1" ), rowFont ) );
			pw = MAX( pw, MAX( editPx( u, 120 ), editPx( u, 22 ) + lw + editPx( u, 12 ) ) + editPx( u, 28 ) + countW + editPx( u, 10 + 18 + 22 ) );
		}
		// (2026-12-04) the Superweapon Timers' five rows: Timers, Per Row, Rows, Padding, Countdown; (2026-12-05) six, Count for;
		// (G11) eight, Voice and Preview
		const Int ph = editPx( u, ( g->hideArtRow ? 214 : 176 ) + ( g->logoRow ? 44 : 0 ) + ( g->moneyRow ? 40 : 0 ) + ( g->smallRow ? 40 : 0 ) + ( g->showRow ? 40 : 0 ) + ( g->pqRows ? 200 : 0 )
			+ ( g->dropRow ? 40 : 0 ) + ( g->dropAllRow ? 40 : 0 ) + ( g->swRows ? 320 : 0 ) + ( g->alarmRows ? 184 : 0 )
			+ ( g->slideRows ? 184 : 0 ) + ( g->slideBlinkRow ? 40 : 0 ) + ( g->popupsRow ? 40 : 0 )
			+ ( g->logoRow ? 40 : 0 ) + ( g->alarmRows ? 40 : 0 ) + ( g->slideRows ? 40 : 0 )		// (2026-12-04) the logo's opacity, the colours' codes
			+ ( g->glassColourRows ? 184 : 0 )		// (G29) the bar's colour: its block, its colour and shade, its code
			+ ( g->pairRows[ EDIT_PAIR_POWER ] ? 184 : 0 ) + ( g->gaugeRows ? 40 * gaugeLines + 184 : 0 ) );		// (G61)
		// placed beside its piece once, when the piece is picked; from then on it stays where it was put, or
		// where the player drags it, whatever is done to the piece's size or place (2026-12-01: a window
		// that followed its piece ran away from the size slider and arrows under the mouse)
		if( theEditPieceWinFor != theEditSelected )
		{
			const Int gap = editPx( u, 16 );
			const Int cx = ( piece.lo.x + piece.hi.x ) / 2, cy = ( piece.lo.y + piece.hi.y ) / 2;
			// (hud3b) beside the piece and its small button with the button's name, so both stay in sight
			IRegion2D keepClear = piece, button;
			if( editSlideButtonArea( u, W, theEditSelected, &button ) )
			{
				keepClear.lo.x = MIN( keepClear.lo.x, button.lo.x );
				keepClear.lo.y = MIN( keepClear.lo.y, button.lo.y );
				keepClear.hi.x = MAX( keepClear.hi.x, button.hi.x );
				keepClear.hi.y = MAX( keepClear.hi.y, button.hi.y );
			}
			IRegion2D tries[ 4 ] =
			{
				editRect( keepClear.hi.x + gap, cy - ph / 2, pw, ph ),
				editRect( keepClear.lo.x - gap - pw, cy - ph / 2, pw, ph ),
				editRect( cx - pw / 2, keepClear.lo.y - gap - ph, pw, ph ),
				editRect( cx - pw / 2, keepClear.hi.y + gap, pw, ph ),
			};
			Int pick = -1;
			for( Int pass = 0; pass < 2 && pick < 0; pass++ )
			{
				for( Int t = 0; t < 4 && pick < 0; t++ )
				{
					const IRegion2D &r = tries[ t ];
					const Bool fits = r.lo.x >= 0 && r.lo.y >= 0 && r.hi.x <= W && r.hi.y <= H;
					if( fits && ( pass == 1 || !editOverlap( r, g->main ) ) )
						pick = t;
				}
			}
			theEditPieceWinAt = tries[ pick < 0 ? 0 : pick ].lo;
			theEditPieceWinFor = theEditSelected;
		}
		IRegion2D win = editRect( theEditPieceWinAt.x + theEditPieceShift.x, theEditPieceWinAt.y + theEditPieceShift.y, pw, ph );
		editClampOnScreen( &win, W, H );
		g->pieceWin = win;
		const Int px = win.lo.x, py = win.lo.y;
		g->pieceTitle = editRect( px, py, pw, editPx( u, 40 ) );
		g->pieceClose = editRect( win.hi.x - editPx( u, 32 ), py + editPx( u, 8 ), editPx( u, 24 ), editPx( u, 24 ) );
		const Int row = py + editPx( u, 56 );
		g->sizeLabel.x = px + editPx( u, 22 );
		g->sizeLabel.y = row + box / 2;
		g->sizeValue.x = px + pw - editPx( u, 22 ) - valueW;
		g->sizeValue.y = row + box / 2;
		g->sizeMore = editRect( g->sizeValue.x - editPx( u, 28 ), row, editPx( u, 18 ), box );
		g->sizeLess = editRect( px + editPx( u, 120 ), row, editPx( u, 18 ), box );
		g->sizeTrack = editRect( px + editPx( u, 142 ), row + box / 2 - editPx( u, 4 ), g->sizeMore.lo.x - editPx( u, 4 ) - ( px + editPx( u, 142 ) ),
														 editPx( u, 8 ) );
		Int next = row + editPx( u, 40 );
		// the slides: label, the size row's arrows and track, the percent on the right
		if( g->dropRow || g->dropAllRow )
		{
			Int lw1 = 0, lh1 = 0, lw2 = 0, lh2 = 0;
			editTextSize( UnicodeString( editDropLabel( theEditSelected ) ), rowFont, 0, &lw1, &lh1 );
			editTextSize( UnicodeString( u"Big Button" ), rowFont, 0, &lw2, &lh2 );
			const Int lessX = MAX( px + editPx( u, 120 ), px + editPx( u, 22 ) + MAX( lw1, g->dropAllRow ? lw2 : 0 ) + editPx( u, 12 ) );
			for( Int which = 0; which < 2; which++ )
			{
				if( which == 0 ? !g->dropRow : !g->dropAllRow )
					continue;
				ICoord2D &label = which == 0 ? g->dropLabel : g->dropAllLabel;
				ICoord2D &value = which == 0 ? g->dropValue : g->dropAllValue;
				IRegion2D &less = which == 0 ? g->dropLess : g->dropAllLess;
				IRegion2D &track = which == 0 ? g->dropTrack : g->dropAllTrack;
				IRegion2D &more = which == 0 ? g->dropMore : g->dropAllMore;
				label.x = px + editPx( u, 22 );
				label.y = next + box / 2;
				value.x = px + pw - editPx( u, 22 ) - valueW;
				value.y = next + box / 2;
				more = editRect( value.x - editPx( u, 28 ), next, editPx( u, 18 ), box );
				less = editRect( lessX, next, editPx( u, 18 ), box );
				track = editRect( lessX + editPx( u, 22 ), next + box / 2 - editPx( u, 4 ), more.lo.x - editPx( u, 4 ) - ( lessX + editPx( u, 22 ) ),
													editPx( u, 8 ) );
				next += editPx( u, 40 );
			}
		}
		if( g->alarmRows )
		{
			// the alarm's colour: its swatch and Default, its colour round the rainbow, its shade from
			// white to black, and the other alarm hooked to it
			Int lw = 0, lh = 0, ow = 0, oh = 0;
			editTextSize( UnicodeString( g->alarm == HUD_ALARM_ATTACK ? u"Attack Alarm" : u"Promotion Alarm" ), rowFont, 0, &lw, &lh );
			editTextSize( UnicodeString( u"its own colour" ), rowFont, 0, &ow, &oh );
			const Int lessX = MAX( px + editPx( u, 120 ), px + editPx( u, 22 ) + MAX( lw, ow ) + editPx( u, 12 ) );
			// a taller row: the alarm as the bar draws it, lit in its colour (blinking
			// while it is being changed), so the colour is seen whatever the window covers
			g->alarmLabel.x = px + editPx( u, 22 );
			g->alarmLabel.y = next + editPx( u, 18 );
			g->alarmOwnText.x = px + editPx( u, 22 );
			g->alarmOwnText.y = next + editPx( u, 44 );
			g->alarmDefault = editRect( px + pw - editPx( u, 22 + 92 ), next + editPx( u, 14 ), editPx( u, 92 ), box );
			g->alarmPreview = editRect( lessX, next + editPx( u, 4 ), g->alarmDefault.lo.x - editPx( u, 12 ) - lessX, editPx( u, 56 ) );
			next += editPx( u, 64 );
			for( Int which = 0; which < 2; which++ )
			{
				ICoord2D &label = which == 0 ? g->alarmHueLabel : g->alarmShadeLabel;
				IRegion2D &less = which == 0 ? g->alarmHueLess : g->alarmShadeLess;
				IRegion2D &track = which == 0 ? g->alarmHueTrack : g->alarmShadeTrack;
				IRegion2D &more = which == 0 ? g->alarmHueMore : g->alarmShadeMore;
				label.x = px + editPx( u, 22 );
				label.y = next + box / 2;
				more = editRect( px + pw - editPx( u, 22 + 18 ), next, editPx( u, 18 ), box );
				less = editRect( lessX, next, editPx( u, 18 ), box );
				track = editRect( lessX + editPx( u, 22 ), next + box / 2 - editPx( u, 6 ), more.lo.x - editPx( u, 4 ) - ( lessX + editPx( u, 22 ) ),
													editPx( u, 12 ) );
				next += editPx( u, 40 );
			}
			// (2026-12-04) its colour's code, typed with a click
			g->alarmCodeLabel.x = px + editPx( u, 22 );
			g->alarmCodeLabel.y = next + box / 2;
			g->alarmCode = editRect( lessX, next, editColourCodeWidth( u, FALSE ), box );
			next += editPx( u, 40 );
			g->alarmLink = editRect( px + editPx( u, 22 ), next, box, box );
			next += editPx( u, 40 );
		}
		if( g->slideRows )
		{
			// (hud3, picture 7) built as the alarm's rows: its name with whose colour under it, the button itself in a dark
			// box, Default, its colour round the rainbow and its shade, and "Same colour as the Theme"
			Int lw = 0, lh = 0, ow = 0, oh = 0;
			editTextSize( UnicodeString( u"Slide Button" ), rowFont, 0, &lw, &lh );
			editTextSize( UnicodeString( u"Theme colour" ), rowFont, 0, &ow, &oh );
			const Int lessX = MAX( px + editPx( u, 120 ), px + editPx( u, 22 ) + MAX( lw, ow ) + editPx( u, 12 ) );
			g->slideLabel.x = px + editPx( u, 22 );
			g->slideLabel.y = next + editPx( u, 18 );
			g->slideOwnText.x = px + editPx( u, 22 );
			g->slideOwnText.y = next + editPx( u, 44 );
			g->slideDefault = editRect( px + pw - editPx( u, 22 + 92 ), next + editPx( u, 14 ), editPx( u, 92 ), box );
			g->slidePreview = editRect( lessX, next + editPx( u, 4 ), g->slideDefault.lo.x - editPx( u, 12 ) - lessX, editPx( u, 56 ) );
			next += editPx( u, 64 );
			for( Int which = 0; which < 2; which++ )
			{
				ICoord2D &label = which == 0 ? g->slideHueLabel : g->slideShadeLabel;
				IRegion2D &less = which == 0 ? g->slideHueLess : g->slideShadeLess;
				IRegion2D &track = which == 0 ? g->slideHueTrack : g->slideShadeTrack;
				IRegion2D &more = which == 0 ? g->slideHueMore : g->slideShadeMore;
				label.x = px + editPx( u, 22 );
				label.y = next + box / 2;
				more = editRect( px + pw - editPx( u, 22 + 18 ), next, editPx( u, 18 ), box );
				less = editRect( lessX, next, editPx( u, 18 ), box );
				track = editRect( lessX + editPx( u, 22 ), next + box / 2 - editPx( u, 6 ), more.lo.x - editPx( u, 4 ) - ( lessX + editPx( u, 22 ) ),
													editPx( u, 12 ) );
				next += editPx( u, 40 );
			}
			// (2026-12-04) its colour's code, typed with a click
			g->slideCodeLabel.x = px + editPx( u, 22 );
			g->slideCodeLabel.y = next + box / 2;
			g->slideCode = editRect( lessX, next, editColourCodeWidth( u, FALSE ), box );
			next += editPx( u, 40 );
			g->slideTheme = editRect( px + editPx( u, 22 ), next, box, box );
			next += editPx( u, 40 );
		}
		if( g->slideBlinkRow )
		{
			g->slideBlink = editRect( px + editPx( u, 22 ), next, box, box );
			next += editPx( u, 40 );
		}
		if( g->popupsRow )
		{
			g->popups = editRect( px + editPx( u, 22 ), next, box, box );
			next += editPx( u, 40 );
		}
		if( g->glassColourRows )
		{
			// (2026-12-11 G29) the bar's own colour, built as the small button's rows: its name with whose colour under
			// it, a swatch of it, Default (its own art), its colour round the rainbow and its shade, and its code
			Int lw = 0, lh = 0, ow = 0, oh = 0;
			editTextSize( UnicodeString( u"Bar Colour" ), rowFont, 0, &lw, &lh );
			editTextSize( UnicodeString( u"its own colours" ), rowFont, 0, &ow, &oh );
			const Int lessX = MAX( px + editPx( u, 120 ), px + editPx( u, 22 ) + MAX( lw, ow ) + editPx( u, 12 ) );
			g->glassColourLabel.x = px + editPx( u, 22 );
			g->glassColourLabel.y = next + editPx( u, 18 );
			g->glassColourOwnText.x = px + editPx( u, 22 );
			g->glassColourOwnText.y = next + editPx( u, 44 );
			g->glassColourNone = editRect( px + pw - editPx( u, 22 + 92 ), next + editPx( u, 14 ), editPx( u, 92 ), box );
			g->glassColourPreview = editRect( lessX, next + editPx( u, 4 ), g->glassColourNone.lo.x - editPx( u, 12 ) - lessX, editPx( u, 56 ) );
			next += editPx( u, 64 );
			for( Int which = 0; which < 2; which++ )
			{
				ICoord2D &label = which == 0 ? g->glassColourHueLabel : g->glassColourShadeLabel;
				IRegion2D &less = which == 0 ? g->glassColourHueLess : g->glassColourShadeLess;
				IRegion2D &track = which == 0 ? g->glassColourHueTrack : g->glassColourShadeTrack;
				IRegion2D &more = which == 0 ? g->glassColourHueMore : g->glassColourShadeMore;
				label.x = px + editPx( u, 22 );
				label.y = next + box / 2;
				more = editRect( px + pw - editPx( u, 22 + 18 ), next, editPx( u, 18 ), box );
				less = editRect( lessX, next, editPx( u, 18 ), box );
				track = editRect( lessX + editPx( u, 22 ), next + box / 2 - editPx( u, 6 ), more.lo.x - editPx( u, 4 ) - ( lessX + editPx( u, 22 ) ),
													editPx( u, 12 ) );
				next += editPx( u, 40 );
			}
			g->glassColourCodeLabel.x = px + editPx( u, 22 );
			g->glassColourCodeLabel.y = next + box / 2;
			g->glassColourCode = editRect( lessX, next, editColourCodeWidth( u, FALSE ), box );
			next += editPx( u, 40 );
		}
		// (G61) a pair of colours' block, built as the bar's colour's rows: its name with whose colours under it, the two swatches
		// in its box, Default, the picked one's colour, shade and code
		auto pairRowsPlain = [ & ]( Int p )
		{
			Int lw = 0, lh = 0, ow = 0, oh = 0;
			editTextSize( UnicodeString( editPairTitle( p ) ), rowFont, 0, &lw, &lh );
			editTextSize( UnicodeString( u"default colours" ), rowFont, 0, &ow, &oh );
			const Int lessX = MAX( px + editPx( u, 120 ), px + editPx( u, 22 ) + MAX( lw, ow ) + editPx( u, 12 ) );
			g->pairLabel[ p ].x = px + editPx( u, 22 );
			g->pairLabel[ p ].y = next + editPx( u, 18 );
			g->pairOwnText[ p ].x = px + editPx( u, 22 );
			g->pairOwnText[ p ].y = next + editPx( u, 44 );
			g->pairDefault[ p ] = editRect( px + pw - editPx( u, 22 + 92 ), next + editPx( u, 14 ), editPx( u, 92 ), box );
			g->pairPreview[ p ] = editRect( lessX, next + editPx( u, 4 ), g->pairDefault[ p ].lo.x - editPx( u, 12 ) - lessX, editPx( u, 56 ) );
			const IRegion2D &pv = g->pairPreview[ p ];
			const Int in = editPx( u, 6 ), gap = editPx( u, 6 );
			const Int sw = ( pv.hi.x - pv.lo.x - 2 * in - gap ) / 2;
			g->pairSwatch[ p ][ 0 ] = editRect( pv.lo.x + in, pv.lo.y + in, sw, pv.hi.y - pv.lo.y - 2 * in );
			g->pairSwatch[ p ][ 1 ] = editRect( pv.lo.x + in + sw + gap, pv.lo.y + in, sw, pv.hi.y - pv.lo.y - 2 * in );
			next += editPx( u, 64 );
			for( Int which = 0; which < 2; which++ )
			{
				ICoord2D &label = which == 0 ? g->pairHueLabel[ p ] : g->pairShadeLabel[ p ];
				IRegion2D &less = which == 0 ? g->pairHueLess[ p ] : g->pairShadeLess[ p ];
				IRegion2D &track = which == 0 ? g->pairHueTrack[ p ] : g->pairShadeTrack[ p ];
				IRegion2D &more = which == 0 ? g->pairHueMore[ p ] : g->pairShadeMore[ p ];
				label.x = px + editPx( u, 22 );
				label.y = next + box / 2;
				more = editRect( px + pw - editPx( u, 22 + 18 ), next, editPx( u, 18 ), box );
				less = editRect( lessX, next, editPx( u, 18 ), box );
				track = editRect( lessX + editPx( u, 22 ), next + box / 2 - editPx( u, 6 ), more.lo.x - editPx( u, 4 ) - ( lessX + editPx( u, 22 ) ),
													editPx( u, 12 ) );
				next += editPx( u, 40 );
			}
			g->pairCodeLabel[ p ].x = px + editPx( u, 22 );
			g->pairCodeLabel[ p ].y = next + box / 2;
			g->pairCode[ p ] = editRect( lessX, next, editColourCodeWidth( u, FALSE ), box );
			next += editPx( u, 40 );
		};
		if( g->pairRows[ EDIT_PAIR_POWER ] )
			pairRowsPlain( EDIT_PAIR_POWER );
		if( g->gaugeRows )
		{
			// (G61) the Strike Groups gauge's rows, each 40 high: a choice's word between its arrows, a slide as the Production
			// Queue's, a tick; its colours after the outline's tick
			Int lw = 0;
			for( Int r = 0; r < editRowsCount(); r++ )
				if( editGaugeInfo( r ).kind != GAUGE_KIND_TICK )
					lw = MAX( lw, editTextWidth( UnicodeString( editGaugeInfo( r ).label ), rowFont ) );
			if( g->gaugeVoice )
				lw = MAX( lw, editTextWidth( UnicodeString( u"Preview" ), rowFont ) );		// (G68) its Preview row
			const Int lessX = MAX( px + editPx( u, 120 ), px + editPx( u, 22 ) + lw + editPx( u, 12 ) );
			for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
			{
				if( !g->gaugeShown[ r ] )
					continue;
				const Int kind = editGaugeInfo( r ).kind;
				g->gaugeTrack[ r ] = editRect( 0, 0, 0, 0 );
				g->gaugeLabel[ r ].x = px + editPx( u, 22 );
				g->gaugeLabel[ r ].y = next + box / 2;
				if( kind == GAUGE_KIND_TICK )
				{
					g->gaugeLess[ r ] = editRect( px + editPx( u, 22 ), next, box, box );
					g->gaugeMore[ r ] = editRect( 0, 0, 0, 0 );
				}
				else if( kind == GAUGE_KIND_SLIDE )
				{
					g->gaugeValue[ r ].x = px + pw - editPx( u, 22 ) - valueW;
					g->gaugeValue[ r ].y = next + box / 2;
					g->gaugeMore[ r ] = editRect( g->gaugeValue[ r ].x - editPx( u, 28 ), next, editPx( u, 18 ), box );
					g->gaugeLess[ r ] = editRect( lessX, next, editPx( u, 18 ), box );
					g->gaugeTrack[ r ] = editRect( lessX + editPx( u, 22 ), next + box / 2 - editPx( u, 4 ),
																				 g->gaugeMore[ r ].lo.x - editPx( u, 4 ) - ( lessX + editPx( u, 22 ) ), editPx( u, 8 ) );
				}
				else
				{
					g->gaugeLess[ r ] = editRect( lessX, next, editPx( u, 18 ), box );
					g->gaugeMore[ r ] = editRect( px + pw - editPx( u, 22 + 18 ), next, editPx( u, 18 ), box );
					g->gaugeValue[ r ].x = ( g->gaugeLess[ r ].hi.x + g->gaugeMore[ r ].lo.x ) / 2;
					g->gaugeValue[ r ].y = next + box / 2;
				}
				next += editPx( u, 40 );
				if( g->gaugeVoice && r == GAUGE_ROW_VOICE )
				{
					// (G68) its Preview under it, as the Superweapon Timers' window has one
					g->gaugePlayLabel.x = px + editPx( u, 22 );
					g->gaugePlayLabel.y = next + box / 2;
					g->gaugePlay = editRect( lessX, next, box, box );
					g->gaugePlayValue.x = px + pw - editPx( u, 22 );
					g->gaugePlayValue.y = next + box / 2;
					g->gaugePlayTrack = editRect( g->gaugePlay.hi.x + editPx( u, 10 ), next + box / 2 - editPx( u, 4 ),
																				px + pw - editPx( u, 50 ) - ( g->gaugePlay.hi.x + editPx( u, 10 ) ), editPx( u, 8 ) );
					next += editPx( u, 40 );
				}
				if( r == editRowsPairAfter() )
					pairRowsPlain( editRowsPair() );		// (G69) the gauge's colours after its outline, the promotions window's after the speed
			}
		}
		if( g->swRows )
		{
			Int lw = 0, lh = 0;
			editTextSize( UnicodeString( u"Countdown" ), rowFont, 0, &lw, &lh );
			// (G11) the countdown's words and the voices' names between arrows, the right ones one above the other; (G68) at the
			// window's right, a name cut to fit (editMeasure's width keeps the countdown's words clear of it)
			// (2026-12-05) "Count for" beside them too
			Int fw = 0, fh = 0;
			editTextSize( UnicodeString( u"Which timers" ), rowFont, 0, &fw, &fh );		// (G17)
			lw = MAX( lw, fw );
			const Int lessX = MAX( px + editPx( u, 120 ), px + editPx( u, 22 ) + lw + editPx( u, 12 ) );
			g->swCellsLabel.x = px + editPx( u, 22 );
			g->swCellsLabel.y = next + box / 2;
			g->swCellsValue.x = px + pw - editPx( u, 22 ) - valueW;
			g->swCellsValue.y = next + box / 2;
			g->swCellsMore = editRect( g->swCellsValue.x - editPx( u, 28 ), next, editPx( u, 18 ), box );
			g->swCellsLess = editRect( lessX, next, editPx( u, 18 ), box );
			g->swCellsTrack = editRect( lessX + editPx( u, 22 ), next + box / 2 - editPx( u, 4 ),
																	g->swCellsMore.lo.x - editPx( u, 4 ) - ( lessX + editPx( u, 22 ) ), editPx( u, 8 ) );
			next += editPx( u, 40 );
			// (2026-12-04) how they stand: how many to a row, how many rows down, the space between them; each
			// a slide like the Timers' one
			for( Int which = 0; which < 3; which++ )
			{
				ICoord2D &label = which == 0 ? g->swColsLabel : ( which == 1 ? g->swRowsLabel : g->swPadLabel );
				ICoord2D &value = which == 0 ? g->swColsValue : ( which == 1 ? g->swRowsValue : g->swPadValue );
				IRegion2D &less = which == 0 ? g->swColsLess : ( which == 1 ? g->swRowsLess : g->swPadLess );
				IRegion2D &track = which == 0 ? g->swColsTrack : ( which == 1 ? g->swRowsTrack : g->swPadTrack );
				IRegion2D &more = which == 0 ? g->swColsMore : ( which == 1 ? g->swRowsMore : g->swPadMore );
				label.x = px + editPx( u, 22 );
				label.y = next + box / 2;
				value.x = px + pw - editPx( u, 22 ) - valueW;
				value.y = next + box / 2;
				more = editRect( value.x - editPx( u, 28 ), next, editPx( u, 18 ), box );
				less = editRect( lessX, next, editPx( u, 18 ), box );
				track = editRect( lessX + editPx( u, 22 ), next + box / 2 - editPx( u, 4 ), more.lo.x - editPx( u, 4 ) - ( lessX + editPx( u, 22 ) ),
													editPx( u, 8 ) );
				next += editPx( u, 40 );
			}
			// the countdown: an arrow either side of its words, as a dropdown would cycle
			g->swCountLabel.x = px + editPx( u, 22 );
			g->swCountLabel.y = next + box / 2;
			g->swCountLess = editRect( lessX, next, editPx( u, 18 ), box );
			g->swCountValue.x = lessX + editPx( u, 28 );
			g->swCountValue.y = next + box / 2;
			g->swCountMore = editRect( px + pw - editPx( u, 22 + 18 ), next, editPx( u, 18 ), box );
			next += editPx( u, 40 );
			// (2026-12-05 G11) its voice under it the same way
			g->swVoiceLabel.x = px + editPx( u, 22 );
			g->swVoiceLabel.y = next + box / 2;
			g->swVoiceLess = editRect( lessX, next, editPx( u, 18 ), box );
			g->swVoiceValue.x = lessX + editPx( u, 28 );
			g->swVoiceValue.y = next + box / 2;
			g->swVoiceMore = editRect( px + pw - editPx( u, 22 + 18 ), next, editPx( u, 18 ), box );
			next += editPx( u, 40 );
			// (G11) the Play button where the arrows start, the playhead's track from it to the number being said
			g->swPlayLabel.x = px + editPx( u, 22 );
			g->swPlayLabel.y = next + box / 2;
			g->swPlay = editRect( lessX, next, box, box );
			g->swPlayValue.x = px + pw - editPx( u, 22 );
			g->swPlayValue.y = next + box / 2;
			g->swPlayTrack = editRect( g->swPlay.hi.x + editPx( u, 10 ), next + box / 2 - editPx( u, 4 ),
																 px + pw - editPx( u, 50 ) - ( g->swPlay.hi.x + editPx( u, 10 ) ), editPx( u, 8 ) );
			next += editPx( u, 40 );
			// (2026-12-05; G11 a menu) whose superweapons it counts: a button, its menu opening beside the window
			g->swForLabel.x = px + editPx( u, 22 );
			g->swForLabel.y = next + box / 2;
			g->swForButton = editRect( lessX, next - editPx( u, 3 ), px + pw - editPx( u, 22 ) - lessX, box + editPx( u, 6 ) );
			next += editPx( u, 40 );
		}
		if( g->pqRows )
		{
			// (2026-12-05 G13) the Production Queue's Per Row, Rows, Padding and Number size: slides like the Timers' one
			Int lw = 0;
			for( Int i = 0; i < EDIT_PQ_SLIDES; i++ )
				lw = MAX( lw, editTextWidth( UnicodeString( theEditPqSlides[ i ].label ), rowFont ) );
			const Int lessX = MAX( px + editPx( u, 120 ), px + editPx( u, 22 ) + lw + editPx( u, 12 ) );
			for( Int i = 0; i < EDIT_PQ_SLIDES; i++ )
			{
				g->pqLabel[ i ].x = px + editPx( u, 22 );
				g->pqLabel[ i ].y = next + box / 2;
				g->pqValue[ i ].x = px + pw - editPx( u, 22 ) - valueW;
				g->pqValue[ i ].y = next + box / 2;
				g->pqMore[ i ] = editRect( g->pqValue[ i ].x - editPx( u, 28 ), next, editPx( u, 18 ), box );
				g->pqLess[ i ] = editRect( lessX, next, editPx( u, 18 ), box );
				g->pqTrack[ i ] = editRect( lessX + editPx( u, 22 ), next + box / 2 - editPx( u, 4 ),
																		g->pqMore[ i ].lo.x - editPx( u, 4 ) - ( lessX + editPx( u, 22 ) ), editPx( u, 8 ) );
				next += editPx( u, 40 );
			}
		}
		if( g->hideArtRow )
		{
			g->hideArt = editRect( px + editPx( u, 22 ), next, box, box );
			next += editPx( u, 40 );
		}
		if( g->moneyRow )
		{
			g->moneyPerMinute = editRect( px + editPx( u, 22 ), next, box, box );
			next += editPx( u, 40 );
		}
		if( g->smallRow )
		{
			// (2026-12-11 G21) which of the bar's small buttons show: a button, its menu opening beside the window
			const Int lw = editTextWidth( UnicodeString( u"Small buttons" ), rowFont );
			const Int bx = px + editPx( u, 22 ) + lw + editPx( u, 14 );
			g->smallLabel.x = px + editPx( u, 22 );
			g->smallLabel.y = next + box / 2;
			g->smallButton = editRect( bx, next - editPx( u, 3 ), px + pw - editPx( u, 22 ) - bx, box + editPx( u, 6 ) );
			next += editPx( u, 40 );
		}
		if( g->showRow )
		{
			// (2026-12-05 G12) the clocks' "Show while playing"
			g->showWhilePlaying = editRect( px + editPx( u, 22 ), next, box, box );
			next += editPx( u, 40 );
		}
		if( g->logoRow )
		{
			// a small button: the menu opens beside the window, and goes with it when it is dragged
			Int lw = 0, lh = 0;
			editTextSize( UnicodeString( u"Selection Bar Logo" ), editFont( u, 16, FALSE ), 0, &lw, &lh );
			g->logoButton = editRect( px + editPx( u, 22 ), next, lw + editPx( u, 52 ), editPx( u, 32 ) );
			next += editPx( u, 44 );
			// (2026-12-04) the logo's opacity under it, laid out as the slides are
			editTextSize( UnicodeString( u"Logo opacity" ), rowFont, 0, &lw, &lh );
			const Int lessX = MAX( px + editPx( u, 120 ), px + editPx( u, 22 ) + lw + editPx( u, 12 ) );
			g->logoOpacityLabel.x = px + editPx( u, 22 );
			g->logoOpacityLabel.y = next + box / 2;
			g->logoOpacityValue.x = px + pw - editPx( u, 22 ) - valueW;
			g->logoOpacityValue.y = next + box / 2;
			g->logoOpacityMore = editRect( g->logoOpacityValue.x - editPx( u, 28 ), next, editPx( u, 18 ), box );
			g->logoOpacityLess = editRect( lessX, next, editPx( u, 18 ), box );
			g->logoOpacityTrack = editRect( lessX + editPx( u, 22 ), next + box / 2 - editPx( u, 4 ),
																			g->logoOpacityMore.lo.x - editPx( u, 4 ) - ( lessX + editPx( u, 22 ) ), editPx( u, 8 ) );
			next += editPx( u, 40 );
		}
		g->pieceRevert = editRect( px + editPx( u, 22 ), next, editPx( u, 180 ), editPx( u, 32 ) );
		g->pieceReset = editRect( px + editPx( u, 22 ), g->pieceRevert.hi.y + editPx( u, 10 ), pw - editPx( u, 44 ), editPx( u, 32 ) );
	}
	else
		theEditPieceWinFor = -1;		// no piece picked: the next one's window is placed beside it afresh

	editMeasureMenus( g );
}

//-------------------------------------------------------------------------------------------------
/** What a point is over: the question when it is up takes everything, then the tip, the layout's open
	* list, the piece's window and the main window, and HIT_NONE is the HUD itself. */
//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/** (2026-12-04) Frosted Glass: what a point in the main window is over - the plain window's hits, at the glass's
	* places; anything an open list lies over takes no press (it is left out of the picture under the list). */
//-------------------------------------------------------------------------------------------------
static Int editHitMainGlass( const EditLayout &g, Int x, Int y )
{
	const Real u = g.u;
	auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
	struct Spot
	{
		IRegion2D r;
		Int hit;
	};
	Spot spots[ 32 + GLASS_LOOKS + EDIT_LIST_ROWS ];
	Int n = 0;
	auto add = [ & ]( const IRegion2D &r, Int hit )
	{
		if( n < (Int)( sizeof( spots ) / sizeof( spots[ 0 ] ) ) )
		{
			spots[ n ].r = r;
			spots[ n ].hit = hit;
			n++;
		}
	};
	add( g.close, HIT_MAIN_CLOSE );
	add( g.layoutBox, HIT_LAYOUT );
	add( g.styleBox, HIT_STYLE );
	add( g.fontBox, HIT_FONT );		// (G23)
	add( g.colorProfile, HIT_COLOR_PROFILE );
	add( g.colorTheme, HIT_COLOR_THEME );
	add( g.colorAlerts, HIT_COLOR_ALERTS );
	add( g.aspectBox, HIT_ASPECT );
	for( Int i = 0; i < GLASS_LOOKS; i++ )
		add( g.glassSwatch[ i ], HIT_GLASS_LOOK_FIRST + i );
	add( g.glassSettings, HIT_GLASS_SETTINGS );
	add( g.soundSettings, HIT_SOUND_SETTINGS );
	add( editRect( g.noTutorials.lo.x, g.noTutorials.lo.y, dp( 300 ), g.noTutorials.hi.y - g.noTutorials.lo.y ), HIT_NO_TUTORIALS );
	add( editRect( g.showGrid.lo.x, g.showGrid.lo.y, dp( 180 ), g.showGrid.hi.y - g.showGrid.lo.y ), HIT_SHOW_GRID );
	add( g.gridLess, HIT_GRID_LESS );
	add( g.gridMore, HIT_GRID_MORE );
	add( editGrow( g.gridTrack, dp( 10 ), dp( 12 ) ), HIT_GRID_TRACK );
	add( editRect( g.snap.lo.x, g.snap.lo.y, dp( 260 ), g.snap.hi.y - g.snap.lo.y ), HIT_SNAP );
	add( editRect( g.advanced.lo.x, g.advanced.lo.y, dp( 260 ), g.advanced.hi.y - g.advanced.lo.y ), HIT_ADVANCED );
	for( Int r = 0; r < g.rows; r++ )
		add( g.row[ r ].hit, HIT_SHOW_PIECE_FIRST + g.row[ r ].piece );
	add( g.collapse, HIT_COLLAPSE );
	add( g.revertAll, HIT_REVERT_ALL );
	add( g.save, HIT_SAVE );
	add( g.title, HIT_MAIN_TITLE );
	for( Int i = 0; i < n; i++ )
		if( editIn( spots[ i ].r, x, y ) )
			return editGlassCovers( g, spots[ i ].r ) ? HIT_BLOCK : spots[ i ].hit;
	return HIT_BLOCK;
}

/// what a point on Button Sounds' window is over
static Int editHitSoundWindow( const EditLayout &g, Int x, Int y )
{
	if( editIn( g.soundWinClose, x, y ) )
		return HIT_SOUND_WIN_CLOSE;
	if( editIn( g.soundVolLess, x, y ) )
		return HIT_SOUND_VOL_LESS;
	if( editIn( g.soundVolMore, x, y ) )
		return HIT_SOUND_VOL_MORE;
	if( editIn( editGrow( g.soundVolTrack, editDp( g.u, 10 ), editDp( g.u, 12 ) ), x, y ) )
		return HIT_SOUND_VOL_TRACK;
	for( Int s = 0; s < GLASS_SLOTS; s++ )
	{
		if( editIn( g.soundPill[ s ], x, y ) )
			return HIT_SOUND_PILL_FIRST + s;
		if( editIn( g.soundSwitch[ s ], x, y ) )
			return HIT_SOUND_SWITCH_FIRST + s;
	}
	if( editIn( g.soundReset, x, y ) )
		return HIT_SOUND_RESET;
	if( editIn( g.soundWinTitle, x, y ) )
		return HIT_SOUND_WIN_TITLE;
	return HIT_BLOCK;
}

/// (Frosted Glass) what a point on the Glass window is over
static Int editHitGlassWindow( const EditLayout &g, Int x, Int y )
{
	if( editIn( g.glassWinClose, x, y ) )
		return HIT_GLASS_WIN_CLOSE;
	for( Int i = 0; i < GLASS_LOOKS; i++ )
		if( editIn( g.glassWinLook[ i ], x, y ) )
			return HIT_GLASS_WIN_LOOK_FIRST + i;
	for( Int b = 0; b < GLASS_BENDINGS; b++ )
		if( editIn( g.glassWinBend[ b ], x, y ) )
			return HIT_GLASS_BEND_FIRST + b;
	// the Dark layer and the Frost
	if( editIn( g.glassDarkLess, x, y ) )
		return HIT_GLASS_DARK_LESS;
	if( editIn( g.glassDarkMore, x, y ) )
		return HIT_GLASS_DARK_MORE;
	if( editIn( editGrow( g.glassDarkTrack, editDp( g.u, 10 ), editDp( g.u, 12 ) ), x, y ) )
		return HIT_GLASS_DARK_TRACK;
	if( editIn( g.glassFrostLess, x, y ) )
		return HIT_GLASS_FROST_LESS;
	if( editIn( g.glassFrostMore, x, y ) )
		return HIT_GLASS_FROST_MORE;
	if( editIn( editGrow( g.glassFrostTrack, editDp( g.u, 10 ), editDp( g.u, 12 ) ), x, y ) )
		return HIT_GLASS_FROST_TRACK;
	// (2026-12-05 G10c) and their edges
	if( editIn( g.glassDarkEdgeLess, x, y ) )
		return HIT_GLASS_DARK_EDGE_LESS;
	if( editIn( g.glassDarkEdgeMore, x, y ) )
		return HIT_GLASS_DARK_EDGE_MORE;
	if( editIn( editGrow( g.glassDarkEdgeTrack, editDp( g.u, 10 ), editDp( g.u, 12 ) ), x, y ) )
		return HIT_GLASS_DARK_EDGE_TRACK;
	if( editIn( g.glassFrostEdgeLess, x, y ) )
		return HIT_GLASS_FROST_EDGE_LESS;
	if( editIn( g.glassFrostEdgeMore, x, y ) )
		return HIT_GLASS_FROST_EDGE_MORE;
	if( editIn( editGrow( g.glassFrostEdgeTrack, editDp( g.u, 10 ), editDp( g.u, 12 ) ), x, y ) )
		return HIT_GLASS_FROST_EDGE_TRACK;
	if( editIn( g.glassWinTitle, x, y ) )
		return HIT_GLASS_WIN_TITLE;
	return HIT_BLOCK;
}

/// (2026-12-04) Frosted Glass: the deep bubble as the pointer comes onto something that can be pressed in Edit Mode's
/// windows (one with nothing to do stays quiet); 'key' says which, -1 nothing
static void editHoverSound( Int key, Bool enabled )
{
	if( key >= 0 && key != theEditHoverSoundWas && enabled && !theEditTesting && GlassSound_isOn() )
		GlassSound_playSlot( editSoundSlot() );
	theEditHoverSoundWas = key;
}

//-------------------------------------------------------------------------------------------------
/** What a point is over, under the glass too (its lists' glass takes every press on it; see editHitMainGlass) */
//-------------------------------------------------------------------------------------------------
static Int editHit( const EditLayout &g, Int x, Int y )
{
	if( g.confirm )
	{
		for( Int i = 0; i < 3; i++ )
			if( editIn( g.confirmButton[ i ], x, y ) )
				return HIT_CONFIRM_SAVE + i;
		return HIT_BLOCK;
	}
	if( g.tip && editIn( g.tipWin, x, y ) )
		return editIn( g.tipButton, x, y ) ? HIT_TIP_BUTTON : HIT_BLOCK;
	// the sounds' list stands over everything it hangs from
	if( g.glass && g.pick && editIn( g.pickRect, x, y ) )
	{
		for( Int r = 0; r < g.pickRows; r++ )
		{
			if( editIn( g.pickPlay[ r ], x, y ) )
				return HIT_PICK_PLAY_FIRST + g.pickFirst + r;
			if( editIn( g.pickRow[ r ], x, y ) )
				return HIT_PICK_ROW_FIRST + g.pickFirst + r;
		}
		return HIT_BLOCK;
	}
	if( theEditLayoutOpen )
	{
		if( editIn( g.layoutItem[ 0 ], x, y ) )
			return HIT_LAYOUT_PRESET;
		if( editIn( g.layoutItem[ 1 ], x, y ) )
			return HIT_LAYOUT_CUSTOM;
		if( g.glass && editIn( g.layoutList, x, y ) )
			return HIT_BLOCK;
	}
	if( theEditStyleOpen )
		for( Int i = 0; i < g.styleItems; i++ )
			if( editIn( g.styleItem[ i ], x, y ) )
				return HIT_STYLE_FIRST + i;
	if( g.glass && theEditStyleOpen && editIn( g.styleList, x, y ) )
		return HIT_BLOCK;
	if( theEditFontOpen )		// (2026-12-11 G23)
		for( Int i = 0; i < g.fontItems; i++ )
			if( editIn( g.fontItem[ i ], x, y ) )
				return HIT_FONT_FIRST + i;
	if( g.glass && theEditFontOpen && editIn( g.fontList, x, y ) )
		return HIT_BLOCK;
	if( theEditAspectOpen )
		for( Int i = 0; i < EDIT_ASPECT_ITEMS; i++ )
			if( editIn( g.aspectItem[ i ], x, y ) )
				return HIT_ASPECT_FIRST + i;
	if( g.glass && theEditAspectOpen && editIn( g.aspectList, x, y ) )
		return HIT_BLOCK;
	if( g.logoMenu && editIn( g.logoMenuWin, x, y ) )
	{
		for( Int i = 0; i < g.logoItems; i++ )
			if( editIn( g.logoItem[ i ], x, y ) )
				return HIT_LOGO_FIRST + i;
		return HIT_BLOCK;
	}
	// (G67) the countdown voice menu: a voice each
	if( g.voiceMenu && editIn( g.voiceMenuWin, x, y ) )
	{
		for( Int i = 0; i < g.voiceItems; i++ )
			if( editIn( g.voiceItem[ i ], x, y ) )
				return HIT_VOICE_FIRST + i;
		return HIT_BLOCK;
	}
	// (2026-12-05 G11) the Superweapon Timers' "Count for" menu; (G17) the Timers menu's ticks, each with the room
	// around it in its column and line
	if( g.countForMenu && editIn( g.countForMenuWin, x, y ) )
	{
		for( Int l = 0; l < g.swLines; l++ )
			for( Int col = 0; col < EDIT_SW_TICKS; col++ )
			{
				const IRegion2D &t = g.swTick[ l ][ col ];
				const Int side = t.hi.x - t.lo.x;
				if( editIn( editGrow( t, side * 3 / 4, side / 4 ), x, y ) )
					return HIT_COUNT_FOR_FIRST + l * EDIT_SW_TICKS + col;
			}
		return HIT_BLOCK;
	}
	// (2026-12-11 G21) the Small buttons menu: a line's tick, or anywhere on the line; (G22) first the Height column: a
	// side's arrows and slide, and "Move both sides together" (all its line)
	if( g.smallMenu && editIn( g.smallMenuWin, x, y ) )
	{
		for( Int side = 0; side < HUD_SMALL_SIDES; side++ )
		{
			if( editIn( g.smallHeightUp[ side ], x, y ) )
				return HIT_SMALL_HEIGHT_FIRST + side * 3;
			if( editIn( g.smallHeightTrack[ side ], x, y ) )
				return HIT_SMALL_HEIGHT_FIRST + side * 3 + 1;
			if( editIn( g.smallHeightDown[ side ], x, y ) )
				return HIT_SMALL_HEIGHT_FIRST + side * 3 + 2;
		}
		{
			const IRegion2D &t = g.smallTogetherTick;
			const IRegion2D line = editRect( g.smallMenuWin.lo.x, t.lo.y - ( t.hi.y - t.lo.y ) / 4, g.smallMenuWin.hi.x - g.smallMenuWin.lo.x,
																			 ( t.hi.y - t.lo.y ) * 3 / 2 );
			if( editIn( line, x, y ) )
				return HIT_SMALL_TOGETHER;
		}
		if( editIn( g.smallHeightCol, x, y ) )
			return HIT_BLOCK;
		for( Int l = 0; l < g.smallLines; l++ )
		{
			const IRegion2D &t = g.smallTick[ l ];
			const IRegion2D line = editRect( g.smallMenuWin.lo.x, t.lo.y - ( t.hi.y - t.lo.y ) / 4, g.smallMenuWin.hi.x - g.smallMenuWin.lo.x,
																			 ( t.hi.y - t.lo.y ) * 3 / 2 );
			if( editIn( line, x, y ) )
				return HIT_SMALL_TICK_FIRST + l;
		}
		return HIT_BLOCK;
	}
	if( g.piece && editIn( g.pieceWin, x, y ) )
	{
		if( editIn( g.pieceClose, x, y ) )
			return HIT_PIECE_CLOSE;
		if( g.pieceSoundRow && editIn( g.pieceSoundPill, x, y ) )
			return HIT_PIECE_SOUND_PILL;
		if( g.pieceSoundRow && editIn( g.pieceSoundSwitch, x, y ) )
			return HIT_PIECE_SOUND_SWITCH;
		if( g.logoRow && editIn( g.logoButton, x, y ) )
			return HIT_LOGO_BUTTON;
		if( g.logoRow )
		{
			// (2026-12-04) the logo's opacity
			if( editIn( g.logoOpacityLess, x, y ) )
				return HIT_LOGO_OPACITY_LESS;
			if( editIn( g.logoOpacityMore, x, y ) )
				return HIT_LOGO_OPACITY_MORE;
			if( editIn( editGrow( g.logoOpacityTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
				return HIT_LOGO_OPACITY_TRACK;
		}
		if( g.powerRows )
		{
			// (2026-12-05) the power figures' size and their backing
			if( editIn( g.powerSizeLess, x, y ) )
				return HIT_POWER_SIZE_LESS;
			if( editIn( g.powerSizeMore, x, y ) )
				return HIT_POWER_SIZE_MORE;
			if( editIn( editGrow( g.powerSizeTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
				return HIT_POWER_SIZE_TRACK;
			if( editIn( g.powerBackingLess, x, y ) )
				return HIT_POWER_BACKING_LESS;
			if( editIn( g.powerBackingMore, x, y ) )
				return HIT_POWER_BACKING_MORE;
			if( editIn( editGrow( g.powerBackingTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
				return HIT_POWER_BACKING_TRACK;
		}
		for( Int p = 0; p < EDIT_PAIRS; p++ )
		{
			// (G61) a pair of colours' block: a swatch picks which one changes, Default, the colour's and the shade's slides
			if( !g.pairRows[ p ] )
				continue;
			const Int base = HIT_PAIR_FIRST + p * EDIT_PAIR_HITS;
			for( Int w = 0; w < 2; w++ )
				if( editIn( g.pairSwatch[ p ][ w ], x, y ) )
					return base + PAIR_HIT_SWATCH + w;
			if( editIn( g.pairDefault[ p ], x, y ) )
				return base + PAIR_HIT_DEFAULT;
			if( editIn( g.pairHueLess[ p ], x, y ) )
				return base + PAIR_HIT_HUE_LESS;
			if( editIn( g.pairHueMore[ p ], x, y ) )
				return base + PAIR_HIT_HUE_MORE;
			if( editIn( editGrow( g.pairHueTrack[ p ], editPx( g.u, 8 ), editPx( g.u, 8 ) ), x, y ) )
				return base + PAIR_HIT_HUE_TRACK;
			if( editIn( g.pairShadeLess[ p ], x, y ) )
				return base + PAIR_HIT_SHADE_LESS;
			if( editIn( g.pairShadeMore[ p ], x, y ) )
				return base + PAIR_HIT_SHADE_MORE;
			if( editIn( editGrow( g.pairShadeTrack[ p ], editPx( g.u, 8 ), editPx( g.u, 8 ) ), x, y ) )
				return base + PAIR_HIT_SHADE_TRACK;
		}
		if( g.gaugeRows )
		{
			// (G61) the gauge's rows: a tick with its words, a choice's or a slide's arrows, a slide's track
			for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
			{
				if( !g.gaugeShown[ r ] )
					continue;
				const Int kind = editGaugeInfo( r ).kind;
				if( kind == GAUGE_KIND_TICK )
				{
					const IRegion2D &b = g.gaugeLess[ r ];
					if( editIn( editRect( b.lo.x, b.lo.y, editPx( g.u, 330 ), b.hi.y - b.lo.y ), x, y ) )
						return HIT_GAUGE_FIRST + 3 * r;
					continue;
				}
				if( editIn( g.gaugeLess[ r ], x, y ) )
					return HIT_GAUGE_FIRST + 3 * r;
				if( editIn( g.gaugeMore[ r ], x, y ) )
					return HIT_GAUGE_FIRST + 3 * r + 2;
				if( g.gaugeVoice && r == GAUGE_ROW_VOICE && editIn( g.gaugeVoiceName, x, y ) )		// (G67) its name: the voice menu
					return HIT_GAUGE_VOICE_NAME;
				if( g.gaugeVoice && r == GAUGE_ROW_VOICE && editIn( g.gaugePlay, x, y ) )		// (G68) its Preview's Play button
					return HIT_GAUGE_PLAY;
				if( kind == GAUGE_KIND_SLIDE && editIn( editGrow( g.gaugeTrack[ r ], editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
					return HIT_GAUGE_FIRST + 3 * r + 1;
			}
		}
		if( editIn( g.sizeLess, x, y ) )
			return HIT_SIZE_LESS;
		if( editIn( g.sizeMore, x, y ) )
			return HIT_SIZE_MORE;
		if( editIn( editGrow( g.sizeTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
			return HIT_SIZE_TRACK;
		if( g.dropRow )
		{
			if( editIn( g.dropLess, x, y ) )
				return HIT_DROP_LESS;
			if( editIn( g.dropMore, x, y ) )
				return HIT_DROP_MORE;
			if( editIn( editGrow( g.dropTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
				return HIT_DROP_TRACK;
		}
		if( g.alarmRows )
		{
			if( editIn( g.alarmDefault, x, y ) )
				return HIT_ALARM_DEFAULT;
			if( editIn( g.alarmHueLess, x, y ) )
				return HIT_ALARM_HUE_LESS;
			if( editIn( g.alarmHueMore, x, y ) )
				return HIT_ALARM_HUE_MORE;
			if( editIn( editGrow( g.alarmHueTrack, editPx( g.u, 8 ), editPx( g.u, 8 ) ), x, y ) )
				return HIT_ALARM_HUE_TRACK;
			if( editIn( g.alarmShadeLess, x, y ) )
				return HIT_ALARM_SHADE_LESS;
			if( editIn( g.alarmShadeMore, x, y ) )
				return HIT_ALARM_SHADE_MORE;
			if( editIn( editGrow( g.alarmShadeTrack, editPx( g.u, 8 ), editPx( g.u, 8 ) ), x, y ) )
				return HIT_ALARM_SHADE_TRACK;
			if( editIn( editRect( g.alarmLink.lo.x, g.alarmLink.lo.y, editPx( g.u, 360 ), g.alarmLink.hi.y - g.alarmLink.lo.y ), x, y ) )
				return HIT_ALARM_LINK;
		}
		if( g.slideRows )
		{
			if( editIn( g.slideDefault, x, y ) )
				return HIT_SLIDE_DEFAULT;
			if( editIn( g.slideHueLess, x, y ) )
				return HIT_SLIDE_HUE_LESS;
			if( editIn( g.slideHueMore, x, y ) )
				return HIT_SLIDE_HUE_MORE;
			if( editIn( editGrow( g.slideHueTrack, editPx( g.u, 8 ), editPx( g.u, 8 ) ), x, y ) )
				return HIT_SLIDE_HUE_TRACK;
			if( editIn( g.slideShadeLess, x, y ) )
				return HIT_SLIDE_SHADE_LESS;
			if( editIn( g.slideShadeMore, x, y ) )
				return HIT_SLIDE_SHADE_MORE;
			if( editIn( editGrow( g.slideShadeTrack, editPx( g.u, 8 ), editPx( g.u, 8 ) ), x, y ) )
				return HIT_SLIDE_SHADE_TRACK;
			if( editIn( editRect( g.slideTheme.lo.x, g.slideTheme.lo.y, editPx( g.u, 300 ), g.slideTheme.hi.y - g.slideTheme.lo.y ), x, y ) )
				return HIT_SLIDE_THEME;
		}
		if( g.glassColourRows )
		{
			// (G4) the bar's own glass colour
			if( editIn( g.glassColourNone, x, y ) )
				return HIT_GLASS_COLOUR_NONE;
			if( editIn( g.glassColourHueLess, x, y ) )
				return HIT_GLASS_COLOUR_HUE_LESS;
			if( editIn( g.glassColourHueMore, x, y ) )
				return HIT_GLASS_COLOUR_HUE_MORE;
			if( editIn( editGrow( g.glassColourHueTrack, editPx( g.u, 8 ), editPx( g.u, 8 ) ), x, y ) )
				return HIT_GLASS_COLOUR_HUE_TRACK;
			if( editIn( g.glassColourShadeLess, x, y ) )
				return HIT_GLASS_COLOUR_SHADE_LESS;
			if( editIn( g.glassColourShadeMore, x, y ) )
				return HIT_GLASS_COLOUR_SHADE_MORE;
			if( editIn( editGrow( g.glassColourShadeTrack, editPx( g.u, 8 ), editPx( g.u, 8 ) ), x, y ) )
				return HIT_GLASS_COLOUR_SHADE_TRACK;
		}
		if( g.slideBlinkRow && editIn( editRect( g.slideBlink.lo.x, g.slideBlink.lo.y, editPx( g.u, 360 ), g.slideBlink.hi.y - g.slideBlink.lo.y ), x, y ) )
			return HIT_SLIDE_BLINK;
		if( g.popupsRow && editIn( editRect( g.popups.lo.x, g.popups.lo.y, editPx( g.u, 360 ), g.popups.hi.y - g.popups.lo.y ), x, y ) )
			return HIT_POPUPS;
		if( g.swRows )
		{
			if( editIn( g.swCellsLess, x, y ) )
				return HIT_SW_CELLS_LESS;
			if( editIn( g.swCellsMore, x, y ) )
				return HIT_SW_CELLS_MORE;
			if( editIn( editGrow( g.swCellsTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
				return HIT_SW_CELLS_TRACK;
			// (2026-12-04) Per Row, Rows, Padding
			if( editIn( g.swColsLess, x, y ) )
				return HIT_SW_COLUMNS_LESS;
			if( editIn( g.swColsMore, x, y ) )
				return HIT_SW_COLUMNS_MORE;
			if( editIn( editGrow( g.swColsTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
				return HIT_SW_COLUMNS_TRACK;
			if( editIn( g.swRowsLess, x, y ) )
				return HIT_SW_ROWS_LESS;
			if( editIn( g.swRowsMore, x, y ) )
				return HIT_SW_ROWS_MORE;
			if( editIn( editGrow( g.swRowsTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
				return HIT_SW_ROWS_TRACK;
			if( editIn( g.swPadLess, x, y ) )
				return HIT_SW_PAD_LESS;
			if( editIn( g.swPadMore, x, y ) )
				return HIT_SW_PAD_MORE;
			if( editIn( editGrow( g.swPadTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
				return HIT_SW_PAD_TRACK;
			if( editIn( g.swCountLess, x, y ) )
				return HIT_SW_COUNT_LESS;
			if( editIn( g.swCountMore, x, y ) )
				return HIT_SW_COUNT_MORE;
			// (2026-12-05 G11) its voice, its Play button, and Count for's button
			if( editIn( g.swVoiceLess, x, y ) )
				return HIT_SW_VOICE_LESS;
			if( editIn( g.swVoiceMore, x, y ) )
				return HIT_SW_VOICE_MORE;
			if( editIn( g.swVoiceName, x, y ) )		// (G67) the name between them: the voice menu
				return HIT_SW_VOICE_NAME;
			if( editIn( g.swPlay, x, y ) )
				return HIT_SW_PLAY;
			if( editIn( g.swForButton, x, y ) )
				return HIT_SW_FOR_BUTTON;
		}
		if( g.pqRows )
		{
			// (2026-12-05 G13) the Production Queue's slides
			for( Int i = 0; i < EDIT_PQ_SLIDES; i++ )
			{
				if( editIn( g.pqLess[ i ], x, y ) )
					return HIT_PQ_FIRST + 3 * i;
				if( editIn( g.pqMore[ i ], x, y ) )
					return HIT_PQ_FIRST + 3 * i + 2;
				if( editIn( editGrow( g.pqTrack[ i ], editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
					return HIT_PQ_FIRST + 3 * i + 1;
			}
		}
		if( g.dropAllRow )
		{
			if( editIn( g.dropAllLess, x, y ) )
				return HIT_DROP_ALL_LESS;
			if( editIn( g.dropAllMore, x, y ) )
				return HIT_DROP_ALL_MORE;
			if( editIn( editGrow( g.dropAllTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
				return HIT_DROP_ALL_TRACK;
		}
		if( g.hideArtRow && editIn( editRect( g.hideArt.lo.x, g.hideArt.lo.y, editPx( g.u, 220 ), g.hideArt.hi.y - g.hideArt.lo.y ), x, y ) )
			return HIT_HIDE_ART;
		if( g.moneyRow && editIn( editRect( g.moneyPerMinute.lo.x, g.moneyPerMinute.lo.y, editPx( g.u, 240 ), g.moneyPerMinute.hi.y - g.moneyPerMinute.lo.y ), x, y ) )
			return HIT_MONEY_PER_MINUTE;
		if( g.smallRow && editIn( g.smallButton, x, y ) )
			return HIT_SMALL_BUTTON;		// (2026-12-11 G21)
		if( g.showRow && editIn( editRect( g.showWhilePlaying.lo.x, g.showWhilePlaying.lo.y, editPx( g.u, 260 ),
																			 g.showWhilePlaying.hi.y - g.showWhilePlaying.lo.y ), x, y ) )
			return HIT_SHOW_WHILE_PLAYING;		// (2026-12-05 G12)
		if( editIn( g.pieceRevert, x, y ) )
			return HIT_PIECE_REVERT;
		if( editIn( g.pieceReset, x, y ) )
			return HIT_PIECE_RESET;
		// (2026-12-04) a number or a colour's code a click types - after the controls, so a slider's arrow beside its
		// number stays the arrow
		const Int typed = editTypeSpotAt( EDIT_TYPE_PIECE, x, y );
		if( typed >= 0 )
			return HIT_TYPE_FIRST + typed;
		if( editIn( g.pieceTitle, x, y ) )
			return HIT_PIECE_TITLE;
		return HIT_BLOCK;
	}
	if( g.glass && g.soundWin && editIn( g.soundWinRect, x, y ) )
	{
		// (2026-12-04) its volume, typed (after its controls, as in a bar's window)
		const Int hit = editHitSoundWindow( g, x, y );
		const Int typed = hit == HIT_BLOCK || hit == HIT_SOUND_WIN_TITLE ? editTypeSpotAt( EDIT_TYPE_SOUNDS, x, y ) : -1;
		return typed >= 0 ? HIT_TYPE_FIRST + typed : hit;
	}
	if( g.glass && g.glassWin && editIn( g.glassWinRect, x, y ) )
	{
		// (2026-12-04) the Dark layer and the Frost, typed (after its controls)
		const Int hit = editHitGlassWindow( g, x, y );
		const Int typed = hit == HIT_BLOCK || hit == HIT_GLASS_WIN_TITLE ? editTypeSpotAt( EDIT_TYPE_GLASS, x, y ) : -1;
		return typed >= 0 ? HIT_TYPE_FIRST + typed : hit;
	}
	if( editIn( g.info, x, y ) )
		return HIT_INFO;
	if( editIn( g.main, x, y ) )
	{
		// (2026-12-04) the grid's number and the theme colour's code, typed (none under an open list)
		const Int typed = editTypeSpotAt( EDIT_TYPE_MAIN, x, y );
		if( typed >= 0 )
			return editGlassCovers( g, theEditTypeSpots[ typed ].rect ) ? HIT_BLOCK : HIT_TYPE_FIRST + typed;
		if( g.glass )
			return editHitMainGlass( g, x, y );
		if( editIn( g.close, x, y ) )
			return HIT_MAIN_CLOSE;
		if( editIn( g.layoutBox, x, y ) )
			return HIT_LAYOUT;
		if( editIn( g.styleBox, x, y ) )
			return HIT_STYLE;
		if( editIn( g.fontBox, x, y ) )
			return HIT_FONT;		// (G23)
		if( editIn( g.colorProfile, x, y ) )
			return HIT_COLOR_PROFILE;
		if( editIn( g.colorTheme, x, y ) )
			return HIT_COLOR_THEME;
		if( editIn( g.aspectBox, x, y ) )
			return HIT_ASPECT;
		if( editIn( editRect( g.noTutorials.lo.x, g.noTutorials.lo.y, editPx( g.u, 220 ), g.noTutorials.hi.y - g.noTutorials.lo.y ), x, y ) )
			return HIT_NO_TUTORIALS;
		if( editIn( editRect( g.showGrid.lo.x, g.showGrid.lo.y, editPx( g.u, 180 ), g.showGrid.hi.y - g.showGrid.lo.y ), x, y ) )
			return HIT_SHOW_GRID;
		if( editIn( g.gridLess, x, y ) )
			return HIT_GRID_LESS;
		if( editIn( g.gridMore, x, y ) )
			return HIT_GRID_MORE;
		if( editIn( editGrow( g.gridTrack, editPx( g.u, 8 ), editPx( g.u, 10 ) ), x, y ) )
			return HIT_GRID_TRACK;
		if( editIn( editRect( g.snap.lo.x, g.snap.lo.y, editPx( g.u, 230 ), g.snap.hi.y - g.snap.lo.y ), x, y ) )
			return HIT_SNAP;
		if( editIn( editRect( g.advanced.lo.x, g.advanced.lo.y, editPx( g.u, 220 ), g.advanced.hi.y - g.advanced.lo.y ), x, y ) )
			return HIT_ADVANCED;
		for( Int r = 0; r < g.rows; r++ )
			if( editIn( g.row[ r ].hit, x, y ) )
				return HIT_SHOW_PIECE_FIRST + g.row[ r ].piece;
		if( editIn( g.collapse, x, y ) )
			return HIT_COLLAPSE;
		if( editIn( g.revertAll, x, y ) )
			return HIT_REVERT_ALL;
		if( editIn( g.save, x, y ) )
			return HIT_SAVE;
		if( editIn( g.title, x, y ) )
			return HIT_MAIN_TITLE;
		return HIT_BLOCK;
	}
	return HIT_NONE;
}

/// the piece under a point: the smallest one there, so a small piece over a big one can be taken
static Int editPieceAt( Int x, Int y )
{
	Int best = -1, bestArea = 0;
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
	{
		IRegion2D r;
		if( !HudLayout_reported( e, &r ) || !editIn( r, x, y ) )
			continue;
		const Int area = ( r.hi.x - r.lo.x ) * ( r.hi.y - r.lo.y );
		if( best < 0 || area < bestArea )
		{
			best = e;
			bestArea = area;
		}
	}
	return best;
}

//-------------------------------------------------------------------------------------------------
// Moving and sizing --------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------

/** The nearest line to either of a piece's edges or its middle along one axis: the grid's lines,
	* which run out from the middle of the screen, the screen's own edges, and the other pieces' edges
	* and middles.  Some grid line is always within half a cell, so with Snap to Elements on a piece is
	* always on the grid or against something. */
static Bool editSnapAxis( Int lo, Int hi, Int screen, Bool alongX, Real u, Int *shift, Int *line )
{
	const Int spacing = editGridPixels( u );
	const Int middle = screen / 2;
	const Int edges[ 3 ] = { lo, ( lo + hi ) / 2, hi };
	Int bestShift = 0, bestLine = 0;
	Bool found = FALSE;
	auto consider = [ & ]( Int at )
	{
		for( Int i = 0; i < 3; i++ )
		{
			const Int d = at - edges[ i ];
			if( !found || ( d < 0 ? -d : d ) < ( bestShift < 0 ? -bestShift : bestShift ) )
			{
				found = TRUE;
				bestShift = d;
				bestLine = at;
			}
		}
	};
	// the grid's lines while it is shown; the screen's middle, where its purple lines cross, always
	consider( middle );
	if( HudLayout_showGrid() )
	{
		for( Int i = 0; i < 3; i++ )
		{
			const Int k = REAL_TO_INT_FLOOR( (Real)( edges[ i ] - middle ) / spacing + 0.5f );
			consider( middle + k * spacing );
		}
	}
	consider( 0 );
	consider( screen );
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
	{
		IRegion2D r;
		if( e == theEditSelected || !HudLayout_reported( e, &r ) )
			continue;
		const Int a = alongX ? r.lo.x : r.lo.y, b = alongX ? r.hi.x : r.hi.y;
		consider( a );
		consider( b );
		consider( ( a + b ) / 2 );
	}
	if( !found || ( bestShift < 0 ? -bestShift : bestShift ) > spacing / 2 )
		return FALSE;
	*shift = bestShift;
	*line = bestLine;
	return TRUE;
}

/// the picked piece dragged: from where it was picked up, kept on the screen, snapped when Snap is on
static void editMovePiece( Int mouseX, Int mouseY, Bool snap )
{
	if( theEditSelected < 0 )
		return;
	const Int W = TheDisplay->getWidth(), H = TheDisplay->getHeight();
	const Real u = MAX( 0.75f, H / 1080.0f );
	IRegion2D r = theEditGrabRect;
	const Int dx = mouseX - theEditGrabMouse.x, dy = mouseY - theEditGrabMouse.y;
	r.lo.x += dx;
	r.hi.x += dx;
	r.lo.y += dy;
	r.hi.y += dy;
	editClampOnScreen( &r, W, H );
	theEditSnappedX = theEditSnappedY = FALSE;
	if( snap )
	{
		Int shift, line;
		if( editSnapAxis( r.lo.x, r.hi.x, W, TRUE, u, &shift, &line ) )
		{
			r.lo.x += shift;
			r.hi.x += shift;
			theEditSnappedX = TRUE;
			theEditSnapLineX = line;
		}
		if( editSnapAxis( r.lo.y, r.hi.y, H, FALSE, u, &shift, &line ) )
		{
			r.lo.y += shift;
			r.hi.y += shift;
			theEditSnappedY = TRUE;
			theEditSnapLineY = line;
		}
		editClampOnScreen( &r, W, H );
	}
	HudPlacement place = theEditGrabPlace;
	place.x = theEditGrabPlace.x + (Real)( r.lo.x - theEditGrabRect.lo.x ) / W;
	place.y = theEditGrabPlace.y + (Real)( r.lo.y - theEditGrabRect.lo.y ) / H;
	HudLayout_set( theEditSelected, place );
}

/// the picked piece one or more pixels across or down, the arrow keys' nudge
static void editNudge( Int dx, Int dy )
{
	if( theEditSelected < 0 )
		return;
	HudPlacement place = HudLayout_get( theEditSelected );
	place.x += (Real)dx / TheDisplay->getWidth();
	place.y += (Real)dy / TheDisplay->getHeight();
	HudLayout_set( theEditSelected, place );
}

static void editSetSize( Real scale )
{
	if( theEditSelected < 0 )
		return;
	HudPlacement place = HudLayout_get( theEditSelected );
	place.scale = scale;
	HudLayout_set( theEditSelected, place );
}

static Real editTrackValue( const IRegion2D &track, Int x )
{
	const Int w = track.hi.x - track.lo.x;
	if( w <= 0 )
		return 0.0f;
	const Real t = (Real)( x - track.lo.x ) / w;
	return t < 0.0f ? 0.0f : ( t > 1.0f ? 1.0f : t );
}

static void editGridFromTrack( const EditLayout &g, Int x )
{
	const Real t = editTrackValue( g.gridTrack, x );
	HudLayout_setGridSpacing( REAL_TO_INT_FLOOR( HUD_GRID_MIN + t * ( HUD_GRID_MAX - HUD_GRID_MIN ) + 0.5f ) );
}

static void editSizeFromTrack( const EditLayout &g, Int x )
{
	const Real t = editTrackValue( g.sizeTrack, x );
	editSetSize( ( HUD_SIZE_MIN_PERCENT + t * ( HUD_SIZE_MAX_PERCENT - HUD_SIZE_MIN_PERCENT ) ) / 100.0f );
}

/// a slide's percent from where on its track the pointer is
static void editDropFromTrack( const EditLayout &g, Int x, Bool all )
{
	if( all ? !g.dropAllRow : !g.dropRow )
		return;
	const Real t = editTrackValue( all ? g.dropAllTrack : g.dropTrack, x );
	const Int which = all ? (Int)HUD_DROP_ALL : editDropOf( theEditSelected );		// (2026-12-05) or the Talking Head window's
	HudDrop_setPercent( which, REAL_TO_INT_FLOOR( HUD_DROP_MIN_PERCENT + t * ( HUD_DROP_MAX_PERCENT - HUD_DROP_MIN_PERCENT ) + 0.5f ) );
	// (hud3) the bar shown that far down while the slide is dragged (all three for the big button's; the Talking Head window
	// that far to the left)
	HudDrop_setPreview( which, HudDrop_percent( which ) );
}

/// (2026-12-04) the Superweapon Timers' Per Row, Rows or Padding from where on its track the pointer is; the
/// padding (2026-12-05) in whole percents, as every percent (it was steps of 5%)
static void editSuperweaponFromTrack( const EditLayout &g, Int drag, Int x )
{
	if( !g.swRows )
		return;
	if( drag == DRAG_SW_COLUMNS )
		HudSuperweapons_setColumns( 1 + REAL_TO_INT_FLOOR( editTrackValue( g.swColsTrack, x ) * ( HUD_SUPERWEAPON_COLUMNS_MAX - 1 ) + 0.5f ) );
	else if( drag == DRAG_SW_ROWS )
		HudSuperweapons_setRows( 1 + REAL_TO_INT_FLOOR( editTrackValue( g.swRowsTrack, x ) * ( HUD_SUPERWEAPON_ROWS_MAX - 1 ) + 0.5f ) );
	else if( drag == DRAG_SW_PAD )
		HudSuperweapons_setPadding( REAL_TO_INT_FLOOR( editTrackValue( g.swPadTrack, x ) * HUD_SUPERWEAPON_PADDING_MAX + 0.5f ) );
}

/// (2026-12-05 G13) a Production Queue slide (theEditPqDrag) from where on its track the pointer is, a whole step
static void editPqFromTrack( const EditLayout &g, Int x )
{
	if( !g.piece || !g.pqRows || theEditPqDrag < 0 || theEditPqDrag >= EDIT_PQ_SLIDES )
		return;
	const EditPqSlide &d = theEditPqSlides[ theEditPqDrag ];
	editPqSet( theEditPqDrag, d.lo + REAL_TO_INT_FLOOR( editTrackValue( g.pqTrack[ theEditPqDrag ], x ) * ( d.hi - d.lo ) + 0.5f ) );
}

/// (G61) a pair of colours' picked one (theEditPairDrag's block): its colour or its shade from where on the track the pointer is
static void editPairFromTrack( const EditLayout &g, Int drag, Int x )
{
	const Int pair = theEditPairDrag;
	if( !g.piece || pair < 0 || pair >= EDIT_PAIRS || !g.pairRows[ pair ] )
		return;
	const Int which = theEditPairWhich[ pair ];
	if( drag == DRAG_PAIR_HUE )
		editPairSetHueShade( pair, which, REAL_TO_INT_FLOOR( editTrackValue( g.pairHueTrack[ pair ], x ) * 359.0f + 0.5f ),
												 editPairShade( pair, which ) );
	else
		editPairSetHueShade( pair, which, editPairHue( pair, which ), editTrackValue( g.pairShadeTrack[ pair ], x ) );
}

/// (G61) one of the gauge window's slides (theEditGaugeDrag) from where on its track the pointer is, a whole percent
static void editGaugeFromTrack( const EditLayout &g, Int x )
{
	const Int row = theEditGaugeDrag;
	if( !g.piece || !g.gaugeRows || row < 0 || row >= EDIT_GAUGE_ROWS || !g.gaugeShown[ row ] )
		return;
	const EditGaugeRowInfo &info = editGaugeInfo( row );
	editGaugeSet( row, info.lo + REAL_TO_INT_FLOOR( editTrackValue( g.gaugeTrack[ row ], x ) * ( info.hi - info.lo ) + 0.5f ) );
}

/// (2026-12-05) the Command Bar's power figures' size (50% to 250%) or their backing's opacity (0 to 100%) from where on
/// its track the pointer is
static void editPowerFromTrack( const EditLayout &g, Int drag, Int x )
{
	if( !g.piece || !g.powerRows )
		return;
	if( drag == DRAG_POWER_SIZE )
		HudGlass_setPowerTextSize( REAL_TO_INT_FLOOR( HUD_POWER_TEXT_MIN_PERCENT
			+ editTrackValue( g.powerSizeTrack, x ) * ( HUD_POWER_TEXT_MAX_PERCENT - HUD_POWER_TEXT_MIN_PERCENT ) + 0.5f ) );
	else if( drag == DRAG_POWER_BACKING )
		HudGlass_setPowerBacking( REAL_TO_INT_FLOOR( editTrackValue( g.powerBackingTrack, x ) * 100.0f + 0.5f ) );
}

static void editRequestClose( Bool keep )
{
	theEditCloseWanted = TRUE;
	theEditCloseSaves = keep;
}

/// Exit, the window's X and Escape: straight out with nothing to lose, or the question first
static void editAskToLeave( void )
{
	if( HudLayout_isDirty() )
		theEditConfirm = TRUE;
	else
		editRequestClose( TRUE );
}

//-------------------------------------------------------------------------------------------------
// Drawing ------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
static void editDrawWindow( const EditLayout &g, const IRegion2D &win, const IRegion2D *title )
{
	const EditPalette &c = *theEditColors;
	editFill( win, c.window );
	if( title )
	{
		editFill( *title, c.windowTitle );
		TheDisplay->drawFillRect( title->lo.x, title->hi.y - 1, title->hi.x - title->lo.x, 1, c.rimDark );
	}
	const Int edge = MAX( 2, editPx( g.u, 2 ) );
	editRim( win, edge, c.rim );
	editRim( editGrow( win, -edge, -edge ), 1, c.rimDark );
	// WoW's corner rivets, in steel
	const Int r = MAX( 2, editPx( g.u, 3 ) );
	editDiamond( win.lo.x + edge / 2, win.lo.y + edge / 2, r, c.rim );
	editDiamond( win.hi.x - edge / 2, win.lo.y + edge / 2, r, c.rim );
	editDiamond( win.lo.x + edge / 2, win.hi.y - edge / 2, r, c.rim );
	editDiamond( win.hi.x - edge / 2, win.hi.y - edge / 2, r, c.rim );
}

static void editDrawClose( const EditLayout &g, const IRegion2D &r, Bool hover )
{
	const EditPalette &c = *theEditColors;
	editFill( r, hover ? c.closeHi : c.close );
	editRim( r, 1, c.gold );
	const Int inset = editPx( g.u, 6 );
	const Real width = MAX( 2.0f, 2.4f * g.u );
	TheDisplay->drawLine( r.lo.x + inset, r.lo.y + inset, r.hi.x - inset, r.hi.y - inset, width, c.gold );
	TheDisplay->drawLine( r.hi.x - inset, r.lo.y + inset, r.lo.x + inset, r.hi.y - inset, width, c.gold );
}

static void editDrawBox( const EditLayout &g, const IRegion2D &box, Bool on, Bool locked, Bool hover )
{
	const EditPalette &c = *theEditColors;
	editFill( box, c.field );
	editRim( box, 1, hover && !locked ? c.gold : c.fieldRim );
	if( on )
		editCheckMark( box, g.u, locked ? c.textDim : c.gold );
}

static void editDrawButtonShape( const EditLayout &g, const IRegion2D &r, Bool enabled, Bool hover, Bool down )
{
	const EditPalette &c = *theEditColors;
	editFill( r, !enabled ? c.buttonOff : ( down ? c.buttonDown : ( hover ? c.buttonHi : c.button ) ) );
	// a sheen on the top half, the Generals menus' glass
	IRegion2D sheen = r;
	sheen.hi.y = r.lo.y + ( r.hi.y - r.lo.y ) * 45 / 100;
	editFill( editGrow( sheen, -1, 0 ), GameMakeColor( 255, 255, 255, enabled ? 18 : 8 ) );
	editRim( r, 1, enabled ? c.buttonRim : c.buttonOffRim );
}

static void editDrawSliderShape( const EditLayout &g, const IRegion2D &less, const IRegion2D &track, const IRegion2D &more,
																 Real t, Int hover )
{
	const EditPalette &c = *theEditColors;
	const Int ar = editPx( g.u, 7 );
	editTriangle( ( less.lo.x + less.hi.x ) / 2, ( less.lo.y + less.hi.y ) / 2, ar, 2, hover < 0 ? c.gold : c.text );
	editTriangle( ( more.lo.x + more.hi.x ) / 2, ( more.lo.y + more.hi.y ) / 2, ar, 3, hover > 0 ? c.gold : c.text );
	editFill( track, c.field );
	IRegion2D done = track;
	done.hi.x = track.lo.x + REAL_TO_INT_FLOOR( ( track.hi.x - track.lo.x ) * t + 0.5f );
	editFill( done, c.fieldFill );
	editRim( track, 1, c.fieldRim );
	const Int cx = track.lo.x + REAL_TO_INT_FLOOR( ( track.hi.x - track.lo.x ) * t + 0.5f );
	const Int cy = ( track.lo.y + track.hi.y ) / 2;
	editDiamond( cx, cy, editPx( g.u, 10 ), GameMakeColor( 20, 24, 30, 255 ) );
	editDiamond( cx, cy, editPx( g.u, 8 ), GameMakeColor( 214, 222, 232, 255 ) );
	editDiamond( cx, cy, editPx( g.u, 4 ), GameMakeColor( 150, 160, 172, 255 ) );
}

/// a colour slide: its track painted with what it picks along it - the rainbow for the colour, white
/// through the colour to black for the shade - and the knob where the alarm stands
static void editDrawColorSlide( const EditLayout &g, const IRegion2D &less, const IRegion2D &track, const IRegion2D &more,
																Real t, Int hover, Bool hueSlide, Int hue )
{
	const EditPalette &c = *theEditColors;
	const Int ar = editPx( g.u, 7 );
	editTriangle( ( less.lo.x + less.hi.x ) / 2, ( less.lo.y + less.hi.y ) / 2, ar, 2, hover < 0 ? c.gold : c.text );
	editTriangle( ( more.lo.x + more.hi.x ) / 2, ( more.lo.y + more.hi.y ) / 2, ar, 3, hover > 0 ? c.gold : c.text );
	const Int w = track.hi.x - track.lo.x;
	const Int steps = MAX( 1, MIN( 90, w / 2 ) );
	for( Int i = 0; i < steps; i++ )
	{
		const Int xa = track.lo.x + w * i / steps, xb = track.lo.x + w * ( i + 1 ) / steps;
		const Real f = ( (Real)i + 0.5f ) / (Real)steps;
		const Color at = hueSlide ? HudAlarm_colorOf( REAL_TO_INT_FLOOR( f * 360.0f ), 0.5f ) : HudAlarm_colorOf( hue, f );
		editFill( editRect( xa, track.lo.y, MAX( 1, xb - xa ), track.hi.y - track.lo.y ), at );
	}
	editRim( track, 1, c.fieldRim );
	const Int cx = track.lo.x + REAL_TO_INT_FLOOR( w * t + 0.5f );
	const Int cy = ( track.lo.y + track.hi.y ) / 2;
	editDiamond( cx, cy, editPx( g.u, 10 ), GameMakeColor( 20, 24, 30, 255 ) );
	editDiamond( cx, cy, editPx( g.u, 8 ), GameMakeColor( 214, 222, 232, 255 ) );
	editDiamond( cx, cy, editPx( g.u, 4 ), GameMakeColor( 150, 160, 172, 255 ) );
}

/// the aspect ratio guide's frame on this screen, FALSE when it is off
static Bool editAspectGuide( const EditLayout &g, IRegion2D *guide )
{
	if( theEditAspect <= 0 || theEditAspect >= EDIT_ASPECT_ITEMS || g.W <= 0 || g.H <= 0 )
		return FALSE;
	const Real ratio = theEditAspects[ theEditAspect ].ratio;
	Int w = g.W, h = g.H;
	if( (Real)g.W / g.H > ratio )
		w = MIN( g.W, REAL_TO_INT_FLOOR( g.H * ratio + 0.5f ) );
	else
		h = MIN( g.H, REAL_TO_INT_FLOOR( g.W / ratio + 0.5f ) );
	*guide = editRect( ( g.W - w ) / 2, ( g.H - h ) / 2, w, h );
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
// (2026-12-04) Frosted Glass: the windows drawn in the glass ----------------------------------
//-------------------------------------------------------------------------------------------------
enum { EDIT_PAINT_ACCENT = 0, EDIT_PAINT_HUE, EDIT_PAINT_SHADE };

static void editDrawFitted( const Image *image, const IRegion2D &box );

/// a slider in the glass: its thin track, the part up to the knob in the accent (or painted with what it picks, for a
/// colour slide), a faint arrow either side that brightens under the pointer, and the knob
static void editGlassSlider( const EditLayout &g, const EditGlassInk &k, const IRegion2D &less, const IRegion2D &track,
														 const IRegion2D &more, Real t, Int hover, Int paint, Int hue, Color knob )
{
	t = t < 0.0f ? 0.0f : ( t > 1.0f ? 1.0f : t );
	const Int cy = ( track.lo.y + track.hi.y ) / 2;
	const Int th = MAX( 2, editDp( g.u, paint == EDIT_PAINT_ACCENT ? 5.0f : 6.0f ) );
	const IRegion2D bar = editRect( track.lo.x, cy - th / 2, track.hi.x - track.lo.x, th );
	const Int w = bar.hi.x - bar.lo.x;
	if( w <= 0 )
		return;
	const Int kx = bar.lo.x + REAL_TO_INT_FLOOR( w * t + 0.5f );
	if( paint == EDIT_PAINT_ACCENT )
	{
		editRoundFill( bar, th * 0.5f, GameMakeColor( 255, 255, 255, 56 ) );
		if( kx > bar.lo.x )
			editRoundFill( editRect( bar.lo.x, bar.lo.y, kx - bar.lo.x, th ), th * 0.5f, k.accent );
	}
	else
	{
		const Int steps = MAX( 1, MIN( 90, w / 2 ) );
		for( Int i = 0; i < steps; i++ )
		{
			const Int xa = bar.lo.x + w * i / steps, xb = bar.lo.x + w * ( i + 1 ) / steps;
			const Real f = ( (Real)i + 0.5f ) / (Real)steps;
			const Color at = paint == EDIT_PAINT_HUE ? HudAlarm_colorOf( REAL_TO_INT_FLOOR( f * 360.0f ), 0.5f ) : HudAlarm_colorOf( hue, f );
			TheDisplay->drawFillRect( xa, bar.lo.y, MAX( 1, xb - xa ), th, at );
		}
	}
	const Int arrow = editDp( g.u, 20 );
	const Color faint = editAlpha( (UnsignedInt)k.sub, 150 );
	editGlassArrow( ( less.lo.x + less.hi.x ) / 2, cy, arrow, FALSE, hover < 0 ? k.ink : faint );
	editGlassArrow( ( more.lo.x + more.hi.x ) / 2, cy, arrow, TRUE, hover > 0 ? k.ink : faint );
	editGlassKnob( kx, cy, editDp( g.u, paint == EDIT_PAINT_ACCENT ? 13.0f : 12.0f ), paint == EDIT_PAINT_ACCENT ? 0 : knob );
}

/// an open list in the glass (the layouts, the aspect ratios, the bar styles): the heavier menu glass hanging from its
/// field, the picked row on a blue pill with a tick, the row under the pointer with the gold line
static void editDrawGlassList( const EditLayout &g, const EditGlassInk &k, const IRegion2D &glass, const IRegion2D *items, Int count,
															 Int chosen, Int firstHit, Int hover, const UnicodeString *names, Bool ownFamilies = FALSE )
{
	const Real u = g.u;
	editGlassBox( GLASS_MENU, g.look, glass, (Real)editDp( u, 18 ) );
	{
		EditGlassRun hovered( GLASS_BUTTON, g.look );
		for( Int i = 0; i < count; i++ )
			if( hover == firstHit + i && i != chosen )
				hovered.add( items[ i ], (Real)editDp( u, 14 ), TRUE );
	}
	if( chosen >= 0 && chosen < count )
		editGlassBox( GLASS_ON, g.look, items[ chosen ], (Real)editDp( u, 14 ), hover == firstHit + chosen );
	GameFont *font = editGlassFont( u, 22.5f, 600 );
	GameFont *chosenFont = editGlassFont( u, 22.5f, 700 );
	for( Int i = 0; i < count; i++ )
	{
		const IRegion2D &item = items[ i ];
		const Int mid = ( item.lo.y + item.hi.y ) / 2;
		// (G23) the Font's list: each family's name in that family, to be seen before it is picked
		GameFont *own = ownFamilies ? GlassFont_getIn( i, 22.5f * 0.75f * u, i == chosen ? 700 : 600 ) : NULL;
		editGlassText( names[ i ], own != NULL ? own : ( i == chosen ? chosenFont : font ), item.lo.x + editDp( u, 14 ), mid, k.ink, -1 );
		if( i == chosen )
			editGlassTick( editRect( item.hi.x - editDp( u, 44 ), mid - editDp( u, 14 ), editDp( u, 28 ), editDp( u, 28 ) ), k.ink );
	}
}

/// a window's round close button's middle
static ICoord2D editMiddle( const IRegion2D &r )
{
	ICoord2D m;
	m.x = ( r.lo.x + r.hi.x ) / 2;
	m.y = ( r.lo.y + r.hi.y ) / 2;
	return m;
}

static void editDrawMainGlass( const EditLayout &g, Int hover )
{
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
	const Bool dirty = HudLayout_isDirty();
	const Int x0 = g.main.lo.x, y0 = g.main.lo.y, x1 = g.main.hi.x;
	GameFont *tickFont = editGlassFont( u, 21.5f, 600 );

	// the tick boxes: where, ticked, greyed (always on screen), their hit and their name
	struct Tick
	{
		IRegion2D box;
		Bool on, grey;
		Int hit;
		UnicodeString name;
	};
	Tick ticks[ 4 + EDIT_LIST_ROWS ];
	Int tickCount = 0;
	auto addTick = [ & ]( const IRegion2D &box, Bool on, Bool grey, Int hit, const UnicodeString &name )
	{
		Tick &t = ticks[ tickCount++ ];
		t.box = box;
		t.on = on;
		t.grey = grey;
		t.hit = hit;
		t.name = name;
	};
	addTick( g.noTutorials, theEditNoTutorials, FALSE, HIT_NO_TUTORIALS, UnicodeString( u"Don't show tutorials" ) );
	addTick( g.showGrid, HudLayout_showGrid(), FALSE, HIT_SHOW_GRID, UnicodeString( u"Show Grid" ) );
	addTick( g.snap, HudLayout_snap(), FALSE, HIT_SNAP, UnicodeString( u"Snap to Elements" ) );
	addTick( g.advanced, theEditAdvanced, FALSE, HIT_ADVANCED, UnicodeString( u"Advanced Options" ) );
	if( g.list )
	{
		for( Int r = 0; r < g.rows; r++ )
		{
			const Int piece = g.row[ r ].piece;
			addTick( g.row[ r ].check, editPieceTicked( piece ), editAlwaysShown( piece ), HIT_SHOW_PIECE_FIRST + piece,
							 UnicodeString( HudLayout_label( piece ) ) );
		}
	}
	Bool tickHidden[ 4 + EDIT_LIST_ROWS ];
	for( Int i = 0; i < tickCount; i++ )
	{
		const Tick &t = ticks[ i ];
		tickHidden[ i ] = editGlassCovers( g, editRect( t.box.lo.x, t.box.lo.y, t.box.hi.x - t.box.lo.x + dp( 12 ) + editTextWidth( t.name, tickFont ),
																										t.box.hi.y - t.box.lo.y ) );
	}
	// the rows an open list can lie over
	const IRegion2D gridRow = editRect( g.gridLess.lo.x, g.gridLess.lo.y, x1 - dp( 24 ) - g.gridLess.lo.x, g.gridLess.hi.y - g.gridLess.lo.y );
	const Bool gridHidden = editGlassCovers( g, gridRow );
	const Bool aspectHidden = editGlassCovers( g, editRect( g.aspectLabel.x, g.aspectBox.lo.y, g.aspectBox.hi.x - g.aspectLabel.x,
																													g.aspectBox.hi.y - g.aspectBox.lo.y ) );
	const Bool styleHidden = editGlassCovers( g, editRect( g.styleLabel.x, g.styleBox.lo.y, g.styleBox.hi.x - g.styleLabel.x,
																												 g.styleBox.hi.y - g.styleBox.lo.y ) );
	const Bool looksHidden = editGlassCovers( g, editRect( g.glassSwatch[ 0 ].lo.x, g.glassSwatch[ 0 ].lo.y,
																												 g.glassSettings.hi.x - g.glassSwatch[ 0 ].lo.x, g.glassSwatch[ 0 ].hi.y - g.glassSwatch[ 0 ].lo.y ) );
	const Bool coloursHidden = editGlassCovers( g, editRect( g.colorProfile.lo.x, g.colorProfile.lo.y, g.colorAlerts.hi.x - g.colorProfile.lo.x,
																													 g.colorProfile.hi.y - g.colorProfile.lo.y ) );
	const Bool buttonsHidden = editGlassCovers( g, editRect( g.revertAll.lo.x, g.collapse.lo.y, g.save.hi.x - g.revertAll.lo.x,
																													 g.save.hi.y - g.collapse.lo.y ) );
	const Bool soundsHidden = editGlassCovers( g, editRect( g.soundsSummary.x, g.soundSettings.lo.y, g.soundSettings.hi.x - g.soundsSummary.x,
																													g.soundSettings.hi.y - g.soundSettings.lo.y ) );
	const Bool fontHidden = editGlassCovers( g, editRect( g.fontLabel.x, g.fontBox.lo.y, g.fontBox.hi.x - g.fontLabel.x,
																												g.fontBox.hi.y - g.fontBox.lo.y ) );		// (G23)

	// the window; the wells sunk into it; the controls standing on it; the ones that are on
	editGlassBox( GLASS_MENU, g.look, g.main, (Real)dp( 30 ) );
	{
		EditGlassRun wells( GLASS_WELL, g.look );
		wells.add( g.layoutBox, (Real)dp( 12 ), hover == HIT_LAYOUT );
		wells.add( g.aspectBox, (Real)dp( 12 ), hover == HIT_ASPECT );
		wells.add( g.styleBox, (Real)dp( 12 ), hover == HIT_STYLE );
		wells.add( g.fontBox, (Real)dp( 12 ), hover == HIT_FONT );		// (G23)
		wells.add( g.colorProfile, (Real)dp( 12 ), hover == HIT_COLOR_PROFILE );
		wells.add( g.colorTheme, (Real)dp( 12 ), hover == HIT_COLOR_THEME );
		wells.add( g.colorAlerts, (Real)dp( 12 ), hover == HIT_COLOR_ALERTS );
		for( Int s = 0; s < g.sections; s++ )
			wells.add( g.sectionBox[ s ], (Real)dp( 16 ) );
	}
	{
		EditGlassRun ctrl( GLASS_BUTTON, g.look );
		const ICoord2D close = editMiddle( g.close );
		ctrl.circle( close.x, close.y, dp( 21 ), hover == HIT_MAIN_CLOSE );
		if( !buttonsHidden )
		{
			ctrl.add( g.revertAll, (Real)dp( 25 ), dirty && hover == HIT_REVERT_ALL );
			ctrl.add( g.save, (Real)dp( 25 ), FALSE );		// while there is something to save, the blue pill on it takes the gold
		}
		for( Int i = 0; i < tickCount; i++ )
			if( !ticks[ i ].on && !tickHidden[ i ] )
				ctrl.add( ticks[ i ].box, (Real)dp( 7 ), hover == ticks[ i ].hit );
		if( !looksHidden )
		{
			for( Int i = 0; i < GLASS_LOOKS; i++ )
			{
				const ICoord2D m = editMiddle( g.glassSwatch[ i ] );
				ctrl.circle( m.x, m.y, dp( 19 ), hover == HIT_GLASS_LOOK_FIRST + i );
			}
			ctrl.add( g.glassSettings, (Real)dp( 21 ), hover == HIT_GLASS_SETTINGS || theEditGlassWinOpen );
		}
		if( !soundsHidden )
			ctrl.add( g.soundSettings, (Real)dp( 21 ), hover == HIT_SOUND_SETTINGS || theEditSoundWinOpen );
	}
	{
		EditGlassRun on( GLASS_ON, g.look );
		for( Int i = 0; i < tickCount; i++ )
			if( ticks[ i ].on && !ticks[ i ].grey && !tickHidden[ i ] )
				on.add( ticks[ i ].box, (Real)dp( 7 ), hover == ticks[ i ].hit );
		if( dirty && !buttonsHidden )
			on.add( editGrow( g.save, -dp( 2 ), -dp( 2 ) ), (Real)dp( 23 ), hover == HIT_SAVE );
	}
	for( Int i = 0; i < tickCount; i++ )
		if( ticks[ i ].on && ticks[ i ].grey && !tickHidden[ i ] )
			editGlassDimBox( ticks[ i ].box, g.look, k.accent, dp( 7 ) );

	// what is painted on it: the grid's slider, the looks' colours, the colours' swatches
	TheDisplay->beginBatch2D();
	if( !gridHidden )
	{
		const Real gridT = (Real)( HudLayout_gridSpacing() - HUD_GRID_MIN ) / ( HUD_GRID_MAX - HUD_GRID_MIN );
		editGlassSlider( g, k, g.gridLess, g.gridTrack, g.gridMore, gridT, hover == HIT_GRID_LESS ? -1 : ( hover == HIT_GRID_MORE ? 1 : 0 ),
										 EDIT_PAINT_ACCENT, 0, 0 );
	}
	if( !looksHidden )
	{
		const Int now = HudGlass_look( HUD_ELEMENT_COMMAND_BAR );
		for( Int i = 0; i < GLASS_LOOKS; i++ )
		{
			const ICoord2D m = editMiddle( g.glassSwatch[ i ] );
			if( i == now )
			{
				editDisc( m.x, m.y, dp( 19.5f ), k.accent );
				editDisc( m.x, m.y, dp( 17 ), GameMakeColor( 0x0b, 0x16, 0x22, 255 ) );
			}
			else
				editDisc( m.x, m.y, dp( 14 ), GameMakeColor( 255, 255, 255, 89 ) );
			editGlassSwatch( i, m.x, m.y, dp( i == now ? 14.0f : 13.0f ) );
		}
	}
	if( !coloursHidden )
	{
		Int r = 0, gg = 0, bb = 0;
		const Int pick = HudColor_choice( HUD_COLOR_THEME );
		const Color theme = HudColor_rgb( HUD_COLOR_THEME, pick, &r, &gg, &bb ) ? GameMakeColor( r, gg, bb, 255 ) : HudTheme_color( 0, 255 );
		const IRegion2D *boxes[ 2 ] = { &g.colorTheme, &g.colorAlerts };
		const Color swatches[ 2 ] = { theme, editAlpha( (UnsignedInt)HudAlarm_swatch( HUD_ALARM_ATTACK ), 255 ) };
		for( Int b = 0; b < 2; b++ )
		{
			const Int mid = ( boxes[ b ]->lo.y + boxes[ b ]->hi.y ) / 2;
			editRoundFill( editRect( boxes[ b ]->lo.x + dp( 16 ), mid - dp( 8 ), dp( 16 ), dp( 16 ) ), (Real)dp( 4 ), swatches[ b ] );
		}
	}
	TheDisplay->endBatch2D();

	// the "i" on the window's corner, the close cross, the dropdowns' chevrons, the ticks
	const ICoord2D info = editMiddle( g.info );
	if( !editIcon( "Info", info.x, info.y, dp( 56 ), dp( 56 ), 0xFFFFFFFF ) )
	{
		editDisc( info.x, info.y, dp( 23 ), hover == HIT_INFO ? GameMakeColor( 255, 210, 80, 255 ) : GameMakeColor( 0xf2, 0xb5, 0x1d, 255 ) );
		editGlassText( UnicodeString( u"i" ), TheFontLibrary->getFont( AsciiString( "Georgia" ), MAX( 8, dp( 21 ) ), TRUE ), info.x, info.y,
									 GameMakeColor( 0x3a, 0x26, 0x00, 255 ), 0 );
	}
	const ICoord2D close = editMiddle( g.close );
	editGlassCross( close.x, close.y, dp( 24 ), k.ink );
	editGlassChevron( g.layoutBox.hi.x - dp( 26 ), ( g.layoutBox.lo.y + g.layoutBox.hi.y ) / 2, dp( 28 ), theEditLayoutOpen, k.sub );
	if( !aspectHidden )
		editGlassChevron( g.aspectBox.hi.x - dp( 26 ), ( g.aspectBox.lo.y + g.aspectBox.hi.y ) / 2, dp( 28 ), theEditAspectOpen, k.sub );
	if( !styleHidden )
		editGlassChevron( g.styleBox.hi.x - dp( 26 ), ( g.styleBox.lo.y + g.styleBox.hi.y ) / 2, dp( 28 ), theEditStyleOpen, k.sub );
	if( !fontHidden )
		editGlassChevron( g.fontBox.hi.x - dp( 26 ), ( g.fontBox.lo.y + g.fontBox.hi.y ) / 2, dp( 28 ), theEditFontOpen, k.sub );
	for( Int i = 0; i < tickCount; i++ )
		if( ticks[ i ].on && !tickHidden[ i ] )
			editGlassTick( ticks[ i ].box, ticks[ i ].grey ? k.dim : k.dark );

	// the writing
	GameFont *titleFont = editGlassFont( u, 31.0f, 800 );
	GameFont *labelFont = editGlassFont( u, 23.0f, 700 );
	GameFont *rowFont = editGlassFont( u, 23.0f, 600 );
	GameFont *layoutFont = editGlassFont( u, 21.0f, 700 );
	GameFont *valueFont = editGlassFont( u, 23.0f, 700 );
	GameFont *headerFont = editGlassFont( u, 20.0f, 800 );
	GameFont *buttonFont = editGlassFont( u, 22.5f, 700 );
	GameFont *saveFont = editGlassFont( u, 23.0f, 800 );
	GameFont *profileFont = editGlassFont( u, 21.0f, 600 );
	GameFont *colourFont = editGlassFont( u, 20.0f, 600 );
	GameFont *settingsFont = editGlassFont( u, 21.5f, 700 );
	GameFont *collapseFont = editGlassFont( u, 21.0f, 600 );
	editGlassText( UnicodeString( u"HUD Edit Mode" ), titleFont, ( x0 + x1 ) / 2, y0 + dp( 40 ), k.ink, 0 );
	editGlassText( UnicodeString( u"Layout" ), layoutFont, g.layoutLabel.x, g.layoutLabel.y, k.sub, -1 );
	editGlassText( UnicodeString( HudLayout_isPreset() ? u"Classic + (Preset)" : u"Custom" ), rowFont, g.layoutBox.lo.x + dp( 16 ),
								 ( g.layoutBox.lo.y + g.layoutBox.hi.y ) / 2, k.ink, -1 );
	for( Int i = 0; i < tickCount; i++ )
		if( !tickHidden[ i ] )
			editGlassText( ticks[ i ].name, tickFont, ticks[ i ].box.hi.x + dp( 12 ), ( ticks[ i ].box.lo.y + ticks[ i ].box.hi.y ) / 2,
										 ticks[ i ].grey ? k.dim : k.ink, -1 );
	if( !gridHidden )
	{
		UnicodeString spacing;
		spacing.format( u"%d", HudLayout_gridSpacing() );
		editTypedValue( g, EDIT_TYPE_MAIN, editGridField(), spacing, valueFont, g.gridValue.x, g.gridValue.y, k.ink, 1 );
	}
	if( !aspectHidden )
	{
		editGlassText( UnicodeString( u"Aspect Ratio Guide" ), rowFont, g.aspectLabel.x, g.aspectLabel.y, k.ink, -1 );
		editGlassText( UnicodeString( theEditAspects[ theEditAspect ].name ), rowFont, g.aspectBox.lo.x + dp( 16 ),
									 ( g.aspectBox.lo.y + g.aspectBox.hi.y ) / 2, theEditAspect > 0 ? theEditColors->aspect : k.ink, -1 );
	}
	if( !styleHidden )
	{
		editGlassText( UnicodeString( u"Bar Style" ), labelFont, g.styleLabel.x, g.styleLabel.y, k.ink, -1 );
		const UnicodeString styleName = HudStyle_name( HudStyle_chosen() );
		const Int mid = ( g.styleBox.lo.y + g.styleBox.hi.y ) / 2;
		editGlassText( styleName, rowFont, g.styleBox.lo.x + dp( 16 ), mid, k.ink, -1 );
		// the picture's NEW badge, after the glass's name
		const Int badgeX = g.styleBox.lo.x + dp( 16 ) + editTextWidth( styleName, rowFont ) + dp( 14 );
		if( badgeX + dp( 64 ) < g.styleBox.hi.x - dp( 44 ) )
		{
			if( !editIcon( "New", badgeX + dp( 32 ), mid, dp( 64 ), dp( 24 ), k.accent ) )
			{
				editRoundFill( editRect( badgeX, mid - dp( 12 ), dp( 64 ), dp( 24 ) ), (Real)dp( 12 ), editAlpha( (UnsignedInt)k.accent, 56 ) );
				editGlassSpaced( UnicodeString( u"NEW" ), editGlassFont( u, 13.0f, 800 ), badgeX + dp( 13 ), mid, k.accent, dp( 1 ) );
			}
		}
	}
	editGlassText( UnicodeString( u"Glass" ), labelFont, g.glassLabel.x, g.glassLabel.y, k.ink, -1 );
	if( !looksHidden )
	{
		const UnicodeString settings( u"Glass settings" );
		const Int textW = editTextWidth( settings, settingsFont ), arrow = dp( 18 );
		const Int left = ( g.glassSettings.lo.x + g.glassSettings.hi.x ) / 2 - ( textW + dp( 6 ) + arrow ) / 2;
		const Int mid = ( g.glassSettings.lo.y + g.glassSettings.hi.y ) / 2;
		editGlassText( settings, settingsFont, left, mid, k.ink, -1 );
		editGlassArrow( left + textW + dp( 6 ) + arrow / 2, mid + dp( 1 ), arrow, TRUE, k.ink );
	}
	editGlassText( UnicodeString( u"Colours" ), labelFont, g.colorLabel.x, g.colorLabel.y, k.ink, -1 );
	// (2026-12-11 G23) the HUD's font, its name in its own lettering
	if( !fontHidden )
	{
		editGlassText( UnicodeString( u"Font" ), labelFont, g.fontLabel.x, g.fontLabel.y, k.ink, -1 );
		editGlassText( UnicodeString( GlassFont_familyName( HudFont_chosen() ) ), rowFont, g.fontBox.lo.x + dp( 16 ),
									 ( g.fontBox.lo.y + g.fontBox.hi.y ) / 2, k.ink, -1 );
	}
	// the sounds: a speaker, how loud and how many parts sound, and Button Sounds' window's button
	editGlassText( UnicodeString( u"Sounds" ), labelFont, g.soundsLabel.x, g.soundsLabel.y, k.ink, -1 );
	if( !soundsHidden )
	{
		const Int speaker = dp( 24 );
		const Bool drawn = editIcon( "Speaker", g.soundsSummary.x + speaker / 2, g.soundsSummary.y, speaker, speaker, k.sub );
		Int on = 0;
		for( Int s = 0; s < GLASS_SLOTS; s++ )
			if( GlassSound_slotOn( s ) )
				on++;
		UnicodeString summary;
		if( on == GLASS_SLOTS )
			summary.format( u"Volume %d%%  \u00B7  All on", GlassSound_volume() );
		else if( on == 0 )
			summary.format( u"Volume %d%%  \u00B7  All off", GlassSound_volume() );
		else
			summary.format( u"Volume %d%%  \u00B7  %d of %d on", GlassSound_volume(), on, (Int)GLASS_SLOTS );
		editGlassText( summary, colourFont, g.soundsSummary.x + ( drawn ? speaker + dp( 8 ) : 0 ), g.soundsSummary.y, k.sub, -1 );
		const UnicodeString button( u"Button sounds" );
		const Int textW = editTextWidth( button, settingsFont ), arrow = dp( 18 );
		const Int left = ( g.soundSettings.lo.x + g.soundSettings.hi.x ) / 2 - ( textW + dp( 6 ) + arrow ) / 2;
		const Int mid = ( g.soundSettings.lo.y + g.soundSettings.hi.y ) / 2;
		editGlassText( button, settingsFont, left, mid, k.ink, -1 );
		editGlassArrow( left + textW + dp( 6 ) + arrow / 2, mid + dp( 1 ), arrow, TRUE, k.ink );
	}
	if( !coloursHidden )
	{
		editGlassText( UnicodeString( HudColor_profileName( HudColor_profile() ) ), profileFont, g.colorProfile.lo.x + dp( 16 ),
									 ( g.colorProfile.lo.y + g.colorProfile.hi.y ) / 2, k.ink, -1 );
		// (2026-12-04) the theme colour's code at the box's right end, typed with a click; its name in the room before it
		const WideChar *themeName = HudColor_name( HUD_COLOR_THEME, HudColor_choice( HUD_COLOR_THEME ) );
		const Int codeW = editTextWidth( HudTyping_colourCode( HudColor_shownRgb( HUD_COLOR_THEME ) ), editGlassFont( u, 20.0f, 700 ) );
		const Int nameRoom = g.colorTheme.hi.x - dp( 12 + 10 + 8 ) - codeW - ( g.colorTheme.lo.x + dp( 40 ) );
		UnicodeString theme;
		theme.format( u"Theme: %ls", themeName );
		if( editTextWidth( theme, colourFont ) > nameRoom )
			theme = UnicodeString( themeName );
		editGlassText( editFit( theme, colourFont, nameRoom, FALSE ), colourFont, g.colorTheme.lo.x + dp( 40 ), ( g.colorTheme.lo.y + g.colorTheme.hi.y ) / 2,
									 k.ink, -1 );
		editTypedColour( g, EDIT_TYPE_MAIN, g.colorTheme, editThemeCodeField(), FALSE );
		UnicodeString alerts;
		alerts.format( u"Alerts: %ls", editColourWord( HudAlarm_swatch( HUD_ALARM_ATTACK ) ) );
		editGlassText( alerts, colourFont, g.colorAlerts.lo.x + dp( 40 ), ( g.colorAlerts.lo.y + g.colorAlerts.hi.y ) / 2, k.ink, -1 );
	}
	for( Int h = 0; h < g.headers; h++ )
	{
		const IRegion2D header = editRect( x0 + dp( 20 ), g.headerAt[ h ].y - dp( 16 ), x1 - x0 - dp( 40 ), dp( 32 ) );
		if( !editGlassCovers( g, header ) )
			editGlassSpaced( UnicodeString( g.headerText[ h ] ), headerFont, g.headerAt[ h ].x, g.headerAt[ h ].y, k.sub, dp( 2.4f ) );
	}
	if( !buttonsHidden )
	{
		const UnicodeString collapse( g.list ? u"Collapse options" : u"Expand options" );
		const Int textW = editTextWidth( collapse, collapseFont ), tri = dp( 16 );
		const Int left = ( g.collapse.lo.x + g.collapse.hi.x ) / 2 - ( textW + dp( 10 ) + tri ) / 2;
		const Int mid = ( g.collapse.lo.y + g.collapse.hi.y ) / 2;
		const Color collapseInk = hover == HIT_COLLAPSE ? k.ink : k.sub;
		editGlassText( collapse, collapseFont, left, mid, collapseInk, -1 );
		editGlassTriangle( left + textW + dp( 10 ) + tri / 2, mid, tri, g.list, collapseInk );
		editGlassText( UnicodeString( u"Revert All Changes" ), buttonFont, ( g.revertAll.lo.x + g.revertAll.hi.x ) / 2,
									 ( g.revertAll.lo.y + g.revertAll.hi.y ) / 2, dirty ? k.ink : k.sub, 0 );
		editGlassText( UnicodeString( u"Save" ), saveFont, ( g.save.lo.x + g.save.hi.x ) / 2, ( g.save.lo.y + g.save.hi.y ) / 2,
									 dirty ? k.dark : k.sub, 0 );
	}

	// the open lists, over everything under them
	if( theEditLayoutOpen )
	{
		const UnicodeString names[ 2 ] = { UnicodeString( u"Classic + (Preset)" ), UnicodeString( u"Custom" ) };
		editDrawGlassList( g, k, g.layoutList, g.layoutItem, 2, HudLayout_isPreset() ? 0 : 1, HIT_LAYOUT_PRESET, hover, names );
	}
	if( theEditAspectOpen )
	{
		UnicodeString names[ EDIT_ASPECT_ITEMS ];
		for( Int i = 0; i < EDIT_ASPECT_ITEMS; i++ )
			names[ i ] = UnicodeString( theEditAspects[ i ].name );
		editDrawGlassList( g, k, g.aspectList, g.aspectItem, EDIT_ASPECT_ITEMS, theEditAspect, HIT_ASPECT_FIRST, hover, names );
	}
	if( theEditStyleOpen )
	{
		UnicodeString names[ EDIT_STYLE_ITEMS ];
		for( Int i = 0; i < g.styleItems; i++ )
			names[ i ] = HudStyle_name( i );
		editDrawGlassList( g, k, g.styleList, g.styleItem, g.styleItems, HudStyle_chosen(), HIT_STYLE_FIRST, hover, names );
	}
	if( theEditFontOpen )		// (2026-12-11 G23) the families, each in its own lettering
	{
		UnicodeString names[ 16 ];
		for( Int i = 0; i < g.fontItems; i++ )
			names[ i ] = UnicodeString( GlassFont_familyName( i ) );
		editDrawGlassList( g, k, g.fontList, g.fontItem, g.fontItems, HudFont_chosen(), HIT_FONT_FIRST, hover, names, TRUE );
	}

	// the "i" says what it is when the pointer rests on it
	if( hover == HIT_INFO )
	{
		GameFont *tipFont = editGlassFont( u, 19.0f, 600 );
		const UnicodeString label( u"Information" );
		const Int h = dp( 34 ), w = editTextWidth( label, tipFont ) + dp( 28 );
		const IRegion2D tip = editRect( g.info.hi.x + dp( 8 ), info.y - h / 2, w, h );
		editGlassBox( GLASS_MENU, g.look, tip, (Real)( h / 2 ) );
		editGlassText( label, tipFont, tip.lo.x + dp( 14 ), info.y, k.ink, -1 );
	}
}

/// a share of the glass as its row shows it: "Off" at none, else its percent
static UnicodeString editGlassShareText( Int percent )
{
	if( percent <= 0 )
		return UnicodeString( u"Off" );
	UnicodeString value;
	value.format( u"%d%%", percent );
	return value;
}

/// (2026-12-05 G10c) how far in an edge starts as its row shows it: its percent, 0% too (right at the glass's edge,
/// which is not off)
static UnicodeString editGlassEdgeText( Int percent )
{
	UnicodeString value;
	value.format( u"%d%%", percent );
	return value;
}

/// the Glass window: the looks, each round with its name under it, how far the rounded edges bend, and the
/// glass's dark layer and frost, each on a slider; (2026-12-05 G10c) each with its edge's slider under it
static void editDrawGlassWindow( const EditLayout &g, Int hover )
{
	if( !g.glass || !g.glassWin )
		return;
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
	const IRegion2D &win = g.glassWinRect;
	const Int now = HudGlass_look( HUD_ELEMENT_COMMAND_BAR );
	const Int bending = HudGlass_edgeBending();
	editGlassBox( GLASS_MENU, g.look, win, (Real)dp( 30 ) );
	editGlassBox( GLASS_WELL, g.look, g.glassWinBendBox, (Real)dp( 22 ) );
	{
		EditGlassRun ctrl( GLASS_BUTTON, g.look );
		const ICoord2D close = editMiddle( g.glassWinClose );
		ctrl.circle( close.x, close.y, dp( 19 ), hover == HIT_GLASS_WIN_CLOSE );
		for( Int i = 0; i < GLASS_LOOKS; i++ )
			ctrl.circle( ( g.glassWinLook[ i ].lo.x + g.glassWinLook[ i ].hi.x ) / 2, g.glassWinLook[ i ].lo.y + dp( 24 ), dp( 22 ),
									 hover == HIT_GLASS_WIN_LOOK_FIRST + i );
		for( Int b = 0; b < GLASS_BENDINGS; b++ )
			if( b != bending && hover == HIT_GLASS_BEND_FIRST + b )
				ctrl.add( g.glassWinBend[ b ], (Real)dp( 18 ), TRUE );
	}
	if( bending >= 0 && bending < GLASS_BENDINGS )
		editGlassBox( GLASS_ON, g.look, g.glassWinBend[ bending ], (Real)dp( 18 ), hover == HIT_GLASS_BEND_FIRST + bending );
	TheDisplay->beginBatch2D();
	for( Int i = 0; i < GLASS_LOOKS; i++ )
	{
		const Int cx = ( g.glassWinLook[ i ].lo.x + g.glassWinLook[ i ].hi.x ) / 2, cy = g.glassWinLook[ i ].lo.y + dp( 24 );
		if( i == now )
		{
			editDisc( cx, cy, dp( 22.5f ), k.accent );
			editDisc( cx, cy, dp( 20 ), GameMakeColor( 0x0b, 0x16, 0x22, 255 ) );
		}
		else
			editDisc( cx, cy, dp( 17 ), GameMakeColor( 255, 255, 255, 89 ) );
		editGlassSwatch( i, cx, cy, dp( i == now ? 17.0f : 16.0f ) );
	}
	TheDisplay->endBatch2D();
	const ICoord2D close = editMiddle( g.glassWinClose );
	editGlassCross( close.x, close.y, dp( 22 ), k.ink );
	editGlassText( UnicodeString( u"Glass" ), editGlassFont( u, 29.0f, 800 ), ( win.lo.x + win.hi.x ) / 2, win.lo.y + dp( 39 ), k.ink, 0 );
	GameFont *labelFont = editGlassFont( u, 21.0f, 700 );
	GameFont *nameFont = editGlassFont( u, 17.0f, 600 );
	GameFont *pickedFont = editGlassFont( u, 17.0f, 700 );
	editGlassText( UnicodeString( u"Look" ), labelFont, g.glassWinLookLabel.x, g.glassWinLookLabel.y, k.sub, -1 );
	for( Int i = 0; i < GLASS_LOOKS; i++ )
	{
		UnicodeString name;
		name.translate( AsciiString( GlassLook_name( i ) ) );
		editGlassText( name, i == now ? pickedFont : nameFont, ( g.glassWinLook[ i ].lo.x + g.glassWinLook[ i ].hi.x ) / 2,
									 g.glassWinLook[ i ].lo.y + dp( 66 ), i == now ? k.ink : k.sub, 0 );
	}
	editGlassText( UnicodeString( u"Edge bending" ), labelFont, g.glassWinBendLabel.x, g.glassWinBendLabel.y, k.sub, -1 );
	GameFont *segmentFont = editGlassFont( u, 20.0f, 700 );
	for( Int b = 0; b < GLASS_BENDINGS; b++ )
	{
		UnicodeString name;
		name.translate( AsciiString( GlassLook_bendingName( b ) ) );
		const ICoord2D m = editMiddle( g.glassWinBend[ b ] );
		editGlassText( name, segmentFont, m.x, m.y, b == bending ? k.dark : k.ink, 0 );
	}
	// a little shorter, so it stays inside the window
	editGlassText( UnicodeString( u"How far the edges bend what is behind." ), editGlassFont( u, 17.0f, 600 ),
								 g.glassWinNote.x, g.glassWinNote.y, k.sub, -1 );

	// the Dark layer and the Frost, as Button Sounds' volume; (2026-12-05 G10c) their edges the same
	const Int dark = HudGlass_darkLayer(), frost = HudGlass_frost();
	const Int darkEdge = HudGlass_darkEdge(), frostEdge = HudGlass_frostEdge();
	TheDisplay->beginBatch2D();
	editGlassSlider( g, k, g.glassDarkLess, g.glassDarkTrack, g.glassDarkMore, dark / 100.0f,
									 hover == HIT_GLASS_DARK_LESS ? -1 : ( hover == HIT_GLASS_DARK_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
	editGlassSlider( g, k, g.glassDarkEdgeLess, g.glassDarkEdgeTrack, g.glassDarkEdgeMore, darkEdge / 100.0f,
									 hover == HIT_GLASS_DARK_EDGE_LESS ? -1 : ( hover == HIT_GLASS_DARK_EDGE_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
	editGlassSlider( g, k, g.glassFrostLess, g.glassFrostTrack, g.glassFrostMore, frost / 100.0f,
									 hover == HIT_GLASS_FROST_LESS ? -1 : ( hover == HIT_GLASS_FROST_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
	editGlassSlider( g, k, g.glassFrostEdgeLess, g.glassFrostEdgeTrack, g.glassFrostEdgeMore, frostEdge / 100.0f,
									 hover == HIT_GLASS_FROST_EDGE_LESS ? -1 : ( hover == HIT_GLASS_FROST_EDGE_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
	TheDisplay->endBatch2D();
	GameFont *rowFont = editGlassFont( u, 22.5f, 600 );
	GameFont *valueFont = editGlassFont( u, 22.0f, 700 );
	editGlassText( UnicodeString( u"Dark layer" ), rowFont, g.glassDarkLabel.x, g.glassDarkLabel.y, k.ink, -1 );
	editTypedValue( g, EDIT_TYPE_GLASS, editDarkLayerField(), editGlassShareText( dark ), valueFont, g.glassDarkValue.x, g.glassDarkValue.y, k.ink, 1 );
	editGlassText( UnicodeString( u"Dark edge" ), rowFont, g.glassDarkEdgeLabel.x, g.glassDarkEdgeLabel.y, k.ink, -1 );
	editTypedValue( g, EDIT_TYPE_GLASS, editDarkEdgeField(), editGlassEdgeText( darkEdge ), valueFont, g.glassDarkEdgeValue.x,
									g.glassDarkEdgeValue.y, k.ink, 1 );
	editGlassText( UnicodeString( u"Frost" ), rowFont, g.glassFrostLabel.x, g.glassFrostLabel.y, k.ink, -1 );
	editTypedValue( g, EDIT_TYPE_GLASS, editFrostField(), editGlassShareText( frost ), valueFont, g.glassFrostValue.x, g.glassFrostValue.y, k.ink, 1 );
	editGlassText( UnicodeString( u"Frost edge" ), rowFont, g.glassFrostEdgeLabel.x, g.glassFrostEdgeLabel.y, k.ink, -1 );
	editTypedValue( g, EDIT_TYPE_GLASS, editFrostEdgeField(), editGlassEdgeText( frostEdge ), valueFont, g.glassFrostEdgeValue.x,
									g.glassFrostEdgeValue.y, k.ink, 1 );
	editGlassText( UnicodeString( u"Both Off: clear, see-through glass." ), editGlassFont( u, 17.0f, 600 ),
								 g.glassWinNote2.x, g.glassWinNote2.y, k.sub, -1 );
}

/// the alarm as the bar draws it in the glass, in its preview: the minimap's lamp, or the selection bar's stars, lit in
/// its colour (blinking twice a second while it is being changed)
static void editGlassAlarmPreview( const EditLayout &g, const EditGlassInk &k )
{
	const Real u = g.u;
	const Bool blinking = theEditAlarmTouched[ g.alarm ] || ( HudAlarm_linked() && ( theEditAlarmTouched[ 0 ] || theEditAlarmTouched[ 1 ] ) );
	const Bool lit = !blinking || ( ( ::GetTickCount() / 500 ) % 2 ) == 0 || theEditTesting;
	const UnsignedInt colour = (UnsignedInt)editAlpha( (UnsignedInt)HudAlarm_swatch( g.alarm ), 255 );
	const IRegion2D &pv = g.alarmPreview;
	const ICoord2D m = editMiddle( pv );
	const Real wellRadius = (Real)editDp( u, 14 );
	if( g.alarm == HUD_ALARM_ATTACK )
	{
		// the minimap's lamp: a slot in the glass, lit along its length, its light spreading a little into the well
		const Int lw = MIN( editDp( u, 98 ), pv.hi.x - pv.lo.x - editDp( u, 24 ) );
		const IRegion2D lamp = editRect( m.x - lw / 2, m.y - editDp( u, 6 ), lw, editDp( u, 12 ) );
		GlassPanel well;
		GlassPanel_init( &well, GLASS_WELL, g.look );
		GlassPanel_addBox( &well, (Real)pv.lo.x, (Real)pv.lo.y, (Real)pv.hi.x, (Real)pv.hi.y, wellRadius );
		if( lit )
			GlassPanel_addLight( &well, (Real)lamp.lo.x, (Real)lamp.lo.y, (Real)lamp.hi.x, (Real)lamp.hi.y, (Real)editDp( u, 6 ), colour,
													 (Real)editDp( u, 18 ), 0.32f, 0.45f );
		TheDisplay->drawGlass( well );
		GlassPanel bulb;
		GlassPanel_init( &bulb, lit ? GLASS_ON : GLASS_WELL, g.look );
		GlassPanel_addBox( &bulb, (Real)lamp.lo.x, (Real)lamp.lo.y, (Real)lamp.hi.x, (Real)lamp.hi.y, (Real)editDp( u, 6 ) );
		if( lit )
			GlassPanel_addLight( &bulb, (Real)lamp.lo.x, (Real)lamp.lo.y, (Real)lamp.hi.x, (Real)lamp.hi.y, (Real)editDp( u, 6 ), colour,
													 (Real)editDp( u, 10 ), 0.95f, 0.80f );
		TheDisplay->drawGlass( bulb );
		return;
	}
	// the selection bar's stars button: a pill and its stars, lit in the alarm's colour
	editGlassBox( GLASS_WELL, g.look, pv, wellRadius );
	const Int pw = MIN( editDp( u, 98 ), pv.hi.x - pv.lo.x - editDp( u, 20 ) ), ph = editDp( u, 36 );
	const IRegion2D pill = editRect( m.x - pw / 2, m.y - ph / 2, pw, ph );
	GlassPanel button;
	GlassPanel_init( &button, lit ? GLASS_ON : GLASS_BUTTON, g.look );
	GlassPanel_addBox( &button, (Real)pill.lo.x, (Real)pill.lo.y, (Real)pill.hi.x, (Real)pill.hi.y, (Real)( ph / 2 ) );
	if( lit )
		GlassPanel_addLight( &button, (Real)pill.lo.x, (Real)pill.lo.y, (Real)pill.hi.x, (Real)pill.hi.y, (Real)( ph / 2 ), colour,
												 (Real)editDp( u, 14 ), 0.55f, 0.60f );
	TheDisplay->drawGlass( button );
	if( !editIcon( "Stars", m.x, m.y, editDp( u, 60 ), editDp( u, 24 ), lit ? k.ink : k.sub ) )
	{
		editDisc( m.x - editDp( u, 16 ), m.y, editDp( u, 5 ), lit ? k.ink : k.sub );
		editDisc( m.x, m.y, editDp( u, 7 ), lit ? k.ink : k.sub );
		editDisc( m.x + editDp( u, 16 ), m.y, editDp( u, 5 ), lit ? k.ink : k.sub );
	}
}

static void editDrawPieceWindowGlass( const EditLayout &g, Int hover )
{
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
	const HudPlacement place = HudLayout_get( theEditSelected );
	const Bool canRevert = HudLayout_elementDirty( theEditSelected );
	const Bool canReset = place.x != 0.0f || place.y != 0.0f || HudSlideButton_alongMoved( HudSlideButton_ofElement( theEditSelected ) );
	const Bool own = g.alarmRows && HudAlarm_isOwn( g.alarm );
	const Bool follows = g.slideRows && HudSlideButton_followsTheme( g.slide );
	const Bool tinted = g.glassColourRows && HudGlass_colour( theEditSelected ) >= 0;		// (G4) a glass colour of its own
	const IRegion2D &win = g.pieceWin;
	const Bool attack = g.alarm == HUD_ALARM_ATTACK;

	// the window's tick boxes
	struct Tick
	{
		IRegion2D box;
		Bool on;
		Int hit;
		UnicodeString name;
	};
	Tick ticks[ 12 ];
	Int tickCount = 0;
	auto addTick = [ & ]( Bool shown, const IRegion2D &box, Bool on, Int hit, const WideChar *name )
	{
		if( !shown )
			return;
		Tick &t = ticks[ tickCount++ ];
		t.box = box;
		t.on = on;
		t.hit = hit;
		t.name = UnicodeString( name );
	};
	addTick( g.alarmRows, g.alarmLink, g.alarmRows && HudAlarm_linked(), HIT_ALARM_LINK,
					 attack ? u"Same colour as the Promotion Alarm" : u"Same colour as the Attack Alarm" );
	addTick( g.slideRows, g.slideTheme, follows, HIT_SLIDE_THEME, u"Same colour as the Theme" );
	addTick( g.slideBlinkRow, g.slideBlink, g.slideBlinkRow && HudSlideButton_blinks( g.slide ), HIT_SLIDE_BLINK,
					 g.slide == 0 ? u"Blink on the Attack Alarm" : u"Blink on the Promotion Alarm" );
	addTick( g.popupsRow, g.popups, g.popupsRow && HudTalkingHead_popups(), HIT_POPUPS, u"Pop up for talking heads and films" );
	addTick( g.hideArtRow, g.hideArt, g.hideArtRow && place.hideArt, HIT_HIDE_ART, u"Hide Bar Art (the glass)" );
	addTick( g.moneyRow, g.moneyPerMinute, g.moneyRow && HudLayout_moneyPerMinute(), HIT_MONEY_PER_MINUTE, u"Money Per Minute" );
	addTick( g.showRow, g.showWhilePlaying, g.showRow && HudLayout_showWhilePlaying( theEditSelected ), HIT_SHOW_WHILE_PLAYING,
					 u"Show while playing" );		// (2026-12-05 G12)
	// (G61) the Strike Groups gauge's two ticks; (G69) the General's Promotions window's four
	for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
		if( g.gaugeRows && g.gaugeShown[ r ] && editGaugeInfo( r ).kind == GAUGE_KIND_TICK )
			addTick( TRUE, g.gaugeLess[ r ], editGaugeGet( r ) != 0, HIT_GAUGE_FIRST + 3 * r, editGaugeInfo( r ).label );

	editGlassBox( GLASS_MENU, g.look, win, (Real)dp( 30 ) );
	if( g.slideRows )
		editGlassBox( GLASS_WELL, g.look, g.slidePreview, (Real)dp( 14 ) );
	if( g.glassColourRows )
		editGlassBox( GLASS_WELL, g.look, g.glassColourPreview, (Real)dp( 14 ) );
	for( Int p = 0; p < EDIT_PAIRS; p++ )
		if( g.pairRows[ p ] )
			editGlassBox( GLASS_WELL, g.look, g.pairPreview[ p ], (Real)dp( 14 ) );		// (G61) a pair of colours' well
	{
		EditGlassRun ctrl( GLASS_BUTTON, g.look );
		const ICoord2D close = editMiddle( g.pieceClose );
		ctrl.circle( close.x, close.y, dp( 19 ), hover == HIT_PIECE_CLOSE );
		if( g.alarmRows )
			ctrl.add( g.alarmDefault, (Real)dp( 20 ), !own && hover == HIT_ALARM_DEFAULT );
		if( g.slideRows )
			ctrl.add( g.slideDefault, (Real)dp( 20 ), !follows && hover == HIT_SLIDE_DEFAULT );
		if( g.glassColourRows )
			ctrl.add( g.glassColourNone, (Real)dp( 20 ), tinted && hover == HIT_GLASS_COLOUR_NONE );
		for( Int p = 0; p < EDIT_PAIRS; p++ )
			if( g.pairRows[ p ] )		// (G61) a pair of colours' Default
				ctrl.add( g.pairDefault[ p ], (Real)dp( 20 ), editPairAnyOwn( p ) && hover == HIT_PAIR_FIRST + p * EDIT_PAIR_HITS + PAIR_HIT_DEFAULT );
		if( g.logoRow )
			ctrl.add( g.logoButton, (Real)dp( 22 ), hover == HIT_LOGO_BUTTON || theEditLogoMenuOpen );
		if( g.smallRow )		// (2026-12-11 G21) the Small buttons button
			ctrl.add( g.smallButton, (Real)dp( 20 ), hover == HIT_SMALL_BUTTON || theEditSmallMenuOpen );
		if( g.swRows )
		{
			// (2026-12-05 G11) Count for's button, and the Play button while it does not play
			ctrl.add( g.swForButton, (Real)dp( 20 ), hover == HIT_SW_FOR_BUTTON || theEditCountForMenuOpen );
			// (G67) the voice's name: a button, the voice menu beside the window
			ctrl.add( g.swVoiceName, ( g.swVoiceName.hi.y - g.swVoiceName.lo.y ) * 0.5f,
								hover == HIT_SW_VOICE_NAME || theEditVoiceMenuFor == EDIT_VOICE_FOR_SUPERWEAPONS );
			if( !SuperweaponCountdown_previewPlaying() )
			{
				const ICoord2D m = editMiddle( g.swPlay );
				ctrl.circle( m.x, m.y, dp( 17 ), hover == HIT_SW_PLAY && HudSuperweapons_countdown() > 0 );
			}
		}
		if( g.gaugeVoice )		// (G67) the strike's countdown voice's name: the same button
			ctrl.add( g.gaugeVoiceName, ( g.gaugeVoiceName.hi.y - g.gaugeVoiceName.lo.y ) * 0.5f,
								hover == HIT_GAUGE_VOICE_NAME || theEditVoiceMenuFor == EDIT_VOICE_FOR_STRIKE );
		if( g.gaugeVoice && !StrikeVoice_previewPlaying() )
		{
			const ICoord2D m = editMiddle( g.gaugePlay );		// (G68) its Preview's Play button, while it does not play
			ctrl.circle( m.x, m.y, dp( 17 ), hover == HIT_GAUGE_PLAY );
		}
		ctrl.add( g.pieceRevert, (Real)dp( 25 ), canRevert && hover == HIT_PIECE_REVERT );
		ctrl.add( g.pieceReset, (Real)dp( 25 ), canReset && hover == HIT_PIECE_RESET );
		for( Int i = 0; i < tickCount; i++ )
			if( !ticks[ i ].on )
				ctrl.add( ticks[ i ].box, (Real)dp( 7 ), hover == ticks[ i ].hit );
	}
	{
		EditGlassRun on( GLASS_ON, g.look );
		for( Int i = 0; i < tickCount; i++ )
			if( ticks[ i ].on )
				on.add( ticks[ i ].box, (Real)dp( 7 ), hover == ticks[ i ].hit );
	}
	if( g.swRows && SuperweaponCountdown_previewPlaying() )
	{
		// (G11) playing: the Play button lit, as a switch that is on
		const ICoord2D m = editMiddle( g.swPlay );
		editGlassBox( GLASS_ON, g.look, editRect( m.x - dp( 17 ), m.y - dp( 17 ), 2 * dp( 17 ), 2 * dp( 17 ) ), (Real)dp( 17 ), hover == HIT_SW_PLAY );
	}
	if( g.gaugeVoice && StrikeVoice_previewPlaying() )
	{
		// (G68) and the Strike Groups gauge's the same way
		const ICoord2D m = editMiddle( g.gaugePlay );
		editGlassBox( GLASS_ON, g.look, editRect( m.x - dp( 17 ), m.y - dp( 17 ), 2 * dp( 17 ), 2 * dp( 17 ) ), (Real)dp( 17 ), hover == HIT_GAUGE_PLAY );
	}
	const Bool soundOn = g.pieceSoundRow && GlassSound_slotOn( g.pieceSoundSlot );
	if( g.pieceSoundRow )
	{
		// its sound on a pill, and whether it sounds
		const Bool open = g.pick && theEditPickFromPiece && g.pickSlot == g.pieceSoundSlot;
		editGlassBox( GLASS_BUTTON, g.look, g.pieceSoundPill, (Real)dp( 17 ), hover == HIT_PIECE_SOUND_PILL || open );
		editGlassBox( soundOn ? GLASS_ON : GLASS_WELL, g.look, g.pieceSoundSwitch, (Real)dp( 14 ), hover == HIT_PIECE_SOUND_SWITCH );
	}
	if( g.alarmRows )
		editGlassAlarmPreview( g, k );
	if( g.slideRows )
	{
		// the small button itself, as the bar draws it, in the middle of its well
		const ICoord2D m = editMiddle( g.slidePreview );
		const Int r = dp( 17 );
		HudSlideButton_drawPreview( g.slide, editRect( m.x - r, m.y - r, 2 * r, 2 * r ), FALSE );
	}
	if( g.glassColourRows )
	{
		// (G4) a piece of the bar's glass in its well, wearing its colour as the bar does (none: the look's own); it lies over
		// the window, so it bends the window's glass, not the battlefield
		const IRegion2D &pv = g.glassColourPreview;
		const Int in = dp( 8 );
		GlassPanel sample;
		// (2026-12-05) the General's Promotions window's glass is a window's, more frosted than a bar's: its sample too
		GlassPanel_init( &sample, theEditSelected == HUD_ELEMENT_PROMOTIONS ? GLASS_MENU : GLASS_SLAB, HudGlass_look( theEditSelected ) );
		sample.over = TRUE;
		sample.colour = HudGlass_panelColour( theEditSelected );
		GlassPanel_addBox( &sample, (Real)( pv.lo.x + in ), (Real)( pv.lo.y + in ), (Real)( pv.hi.x - in ), (Real)( pv.hi.y - in ), (Real)dp( 12 ) );
		TheDisplay->drawGlass( sample );
	}
	for( Int p = 0; p < EDIT_PAIRS; p++ )
	{
		// (G61) a pair of colours' two swatches: each its colour as a rounded pill, the one the slides change ringed in the look's
		// accent, the other in a faint white
		if( !g.pairRows[ p ] )
			continue;
		for( Int w = 0; w < 2; w++ )
		{
			const IRegion2D &sw = g.pairSwatch[ p ][ w ];
			const Bool picked = theEditPairWhich[ p ] == w;
			const Bool over = hover == HIT_PAIR_FIRST + p * EDIT_PAIR_HITS + PAIR_HIT_SWATCH + w;
			const Int ring = dp( picked ? 3.0f : 1.5f );
			const Real r = (Real)( sw.hi.y - sw.lo.y ) * 0.5f;
			editRoundFill( editGrow( sw, ring, ring ), r + ring, picked ? (Color)k.accent : editAlpha( 0xFFFFFFFFu, over ? 150 : 70 ) );
			const Int rgb = editPairShown( p, w );
			editRoundFill( sw, r, GameMakeColor( ( rgb >> 16 ) & 255, ( rgb >> 8 ) & 255, rgb & 255, 255 ) );
		}
	}

	// the sliders
	TheDisplay->beginBatch2D();
	const Real sizeT = ( place.scale * 100.0f - HUD_SIZE_MIN_PERCENT ) / ( HUD_SIZE_MAX_PERCENT - HUD_SIZE_MIN_PERCENT );
	editGlassSlider( g, k, g.sizeLess, g.sizeTrack, g.sizeMore, sizeT, hover == HIT_SIZE_LESS ? -1 : ( hover == HIT_SIZE_MORE ? 1 : 0 ),
									 EDIT_PAINT_ACCENT, 0, 0 );
	const Real dropSpan = (Real)( HUD_DROP_MAX_PERCENT - HUD_DROP_MIN_PERCENT );
	if( g.dropRow )
		editGlassSlider( g, k, g.dropLess, g.dropTrack, g.dropMore, ( HudDrop_percent( editDropOf( theEditSelected ) ) - HUD_DROP_MIN_PERCENT ) / dropSpan,
										 hover == HIT_DROP_LESS ? -1 : ( hover == HIT_DROP_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
	if( g.dropAllRow )
		editGlassSlider( g, k, g.dropAllLess, g.dropAllTrack, g.dropAllMore, ( HudDrop_percent( HUD_DROP_ALL ) - HUD_DROP_MIN_PERCENT ) / dropSpan,
										 hover == HIT_DROP_ALL_LESS ? -1 : ( hover == HIT_DROP_ALL_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
	if( g.swRows )
	{
		editGlassSlider( g, k, g.swCellsLess, g.swCellsTrack, g.swCellsMore, ( HudSuperweapons_cells() - 1 ) / (Real)( HUD_SUPERWEAPON_CELLS_MAX - 1 ),
										 hover == HIT_SW_CELLS_LESS ? -1 : ( hover == HIT_SW_CELLS_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
		// (2026-12-04) Per Row, Rows, Padding
		editGlassSlider( g, k, g.swColsLess, g.swColsTrack, g.swColsMore, ( HudSuperweapons_columns() - 1 ) / (Real)( HUD_SUPERWEAPON_COLUMNS_MAX - 1 ),
										 hover == HIT_SW_COLUMNS_LESS ? -1 : ( hover == HIT_SW_COLUMNS_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
		editGlassSlider( g, k, g.swRowsLess, g.swRowsTrack, g.swRowsMore, ( HudSuperweapons_rows() - 1 ) / (Real)( HUD_SUPERWEAPON_ROWS_MAX - 1 ),
										 hover == HIT_SW_ROWS_LESS ? -1 : ( hover == HIT_SW_ROWS_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
		editGlassSlider( g, k, g.swPadLess, g.swPadTrack, g.swPadMore, HudSuperweapons_padding() / (Real)HUD_SUPERWEAPON_PADDING_MAX,
										 hover == HIT_SW_PAD_LESS ? -1 : ( hover == HIT_SW_PAD_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
		const Int arrow = dp( 20 );
		const Color faint = editAlpha( (UnsignedInt)k.sub, 150 );
		editGlassArrow( ( g.swCountLess.lo.x + g.swCountLess.hi.x ) / 2, ( g.swCountLess.lo.y + g.swCountLess.hi.y ) / 2, arrow, FALSE,
										hover == HIT_SW_COUNT_LESS ? k.ink : faint );
		editGlassArrow( ( g.swCountMore.lo.x + g.swCountMore.hi.x ) / 2, ( g.swCountMore.lo.y + g.swCountMore.hi.y ) / 2, arrow, TRUE,
										hover == HIT_SW_COUNT_MORE ? k.ink : faint );
		// (2026-12-05 G11) the voice's arrows, as the countdown's
		editGlassArrow( ( g.swVoiceLess.lo.x + g.swVoiceLess.hi.x ) / 2, ( g.swVoiceLess.lo.y + g.swVoiceLess.hi.y ) / 2, arrow, FALSE,
										hover == HIT_SW_VOICE_LESS ? k.ink : faint );
		editGlassArrow( ( g.swVoiceMore.lo.x + g.swVoiceMore.hi.x ) / 2, ( g.swVoiceMore.lo.y + g.swVoiceMore.hi.y ) / 2, arrow, TRUE,
										hover == HIT_SW_VOICE_MORE ? k.ink : faint );
		// (G11) the playhead's track: thin as a slider's, the part played in the accent, a faint mark where each later number
		// is said, and the knob where the countdown is
		const Int playFrom = HudSuperweapons_countdown();
		const Real playAt = SuperweaponCountdown_previewAt( NULL );
		const Int playY = ( g.swPlayTrack.lo.y + g.swPlayTrack.hi.y ) / 2;
		const Int playTh = MAX( 2, dp( 5 ) );
		const IRegion2D playBar = editRect( g.swPlayTrack.lo.x, playY - playTh / 2, g.swPlayTrack.hi.x - g.swPlayTrack.lo.x, playTh );
		if( playBar.hi.x > playBar.lo.x )
		{
			const Int knobX = playBar.lo.x + REAL_TO_INT_FLOOR( ( playBar.hi.x - playBar.lo.x ) * playAt + 0.5f );
			editRoundFill( playBar, playTh * 0.5f, GameMakeColor( 255, 255, 255, playFrom > 0 ? 56 : 26 ) );
			if( knobX > playBar.lo.x )
				editRoundFill( editRect( playBar.lo.x, playBar.lo.y, knobX - playBar.lo.x, playTh ), playTh * 0.5f, k.accent );
			for( Int n = 1; n < playFrom; n++ )
			{
				const Int markX = playBar.lo.x + ( playBar.hi.x - playBar.lo.x ) * n / playFrom;
				TheDisplay->drawFillRect( markX - MAX( 1, dp( 2 ) ) / 2, playY - dp( 6 ), MAX( 1, dp( 2 ) ), 2 * dp( 6 ), editAlpha( (UnsignedInt)k.sub, 110 ) );
			}
			if( playFrom > 0 )
				editGlassKnob( knobX, playY, dp( 11 ), 0 );
		}
		// the Play button's sign: a triangle, a square while it plays
		const ICoord2D playMid = editMiddle( g.swPlay );
		if( SuperweaponCountdown_previewPlaying() )
			editRoundFill( editRect( playMid.x - dp( 6 ), playMid.y - dp( 6 ), 2 * dp( 6 ), 2 * dp( 6 ) ), (Real)dp( 2 ), k.dark );
		else if( !editIcon( "Play", playMid.x + dp( 1 ), playMid.y, dp( 22 ), dp( 22 ), playFrom > 0 ? k.ink : k.dim ) )
			editTriangle( playMid.x + dp( 1 ), playMid.y, dp( 8 ), 3, playFrom > 0 ? k.ink : k.dim );
	}
	if( g.alarmRows )
	{
		const Int hue = HudAlarm_hue( g.alarm );
		editGlassSlider( g, k, g.alarmHueLess, g.alarmHueTrack, g.alarmHueMore, hue / 360.0f,
										 hover == HIT_ALARM_HUE_LESS ? -1 : ( hover == HIT_ALARM_HUE_MORE ? 1 : 0 ), EDIT_PAINT_HUE, 0, HudAlarm_colorOf( hue, 0.5f ) );
		editGlassSlider( g, k, g.alarmShadeLess, g.alarmShadeTrack, g.alarmShadeMore, HudAlarm_shade( g.alarm ),
										 hover == HIT_ALARM_SHADE_LESS ? -1 : ( hover == HIT_ALARM_SHADE_MORE ? 1 : 0 ), EDIT_PAINT_SHADE, hue, HudAlarm_swatch( g.alarm ) );
	}
	if( g.slideRows )
	{
		const Int hue = HudSlideButton_hue( g.slide );
		editGlassSlider( g, k, g.slideHueLess, g.slideHueTrack, g.slideHueMore, hue / 360.0f,
										 hover == HIT_SLIDE_HUE_LESS ? -1 : ( hover == HIT_SLIDE_HUE_MORE ? 1 : 0 ), EDIT_PAINT_HUE, 0, HudAlarm_colorOf( hue, 0.5f ) );
		editGlassSlider( g, k, g.slideShadeLess, g.slideShadeTrack, g.slideShadeMore, HudSlideButton_shade( g.slide ),
										 hover == HIT_SLIDE_SHADE_LESS ? -1 : ( hover == HIT_SLIDE_SHADE_MORE ? 1 : 0 ), EDIT_PAINT_SHADE, hue,
										 HudAlarm_colorOf( hue, HudSlideButton_shade( g.slide ) ) );
	}
	if( g.glassColourRows )
	{
		// (G4) the bar's own glass colour: round the rainbow, and its shade from white through it to black
		const Int hue = HudGlass_colourHue( theEditSelected );
		const Real shade = HudGlass_colourShade( theEditSelected );
		editGlassSlider( g, k, g.glassColourHueLess, g.glassColourHueTrack, g.glassColourHueMore, hue / 360.0f,
										 hover == HIT_GLASS_COLOUR_HUE_LESS ? -1 : ( hover == HIT_GLASS_COLOUR_HUE_MORE ? 1 : 0 ), EDIT_PAINT_HUE, 0,
										 HudAlarm_colorOf( hue, 0.5f ) );
		editGlassSlider( g, k, g.glassColourShadeLess, g.glassColourShadeTrack, g.glassColourShadeMore, shade,
										 hover == HIT_GLASS_COLOUR_SHADE_LESS ? -1 : ( hover == HIT_GLASS_COLOUR_SHADE_MORE ? 1 : 0 ), EDIT_PAINT_SHADE, hue,
										 HudAlarm_colorOf( hue, shade ) );
	}
	if( g.logoRow )
		editGlassSlider( g, k, g.logoOpacityLess, g.logoOpacityTrack, g.logoOpacityMore, HudLogo_opacity() / 100.0f,
										 hover == HIT_LOGO_OPACITY_LESS ? -1 : ( hover == HIT_LOGO_OPACITY_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
	for( Int p = 0; p < EDIT_PAIRS; p++ )
	{
		// (G61) a pair of colours: the picked one's colour round the rainbow, and its shade from white through it to black
		if( !g.pairRows[ p ] )
			continue;
		const Int which = theEditPairWhich[ p ], base = HIT_PAIR_FIRST + p * EDIT_PAIR_HITS;
		const Int hue = editPairHue( p, which );
		const Real shade = editPairShade( p, which );
		editGlassSlider( g, k, g.pairHueLess[ p ], g.pairHueTrack[ p ], g.pairHueMore[ p ], hue / 360.0f,
										 hover == base + PAIR_HIT_HUE_LESS ? -1 : ( hover == base + PAIR_HIT_HUE_MORE ? 1 : 0 ), EDIT_PAINT_HUE, 0,
										 HudAlarm_colorOf( hue, 0.5f ) );
		editGlassSlider( g, k, g.pairShadeLess[ p ], g.pairShadeTrack[ p ], g.pairShadeMore[ p ], shade,
										 hover == base + PAIR_HIT_SHADE_LESS ? -1 : ( hover == base + PAIR_HIT_SHADE_MORE ? 1 : 0 ), EDIT_PAINT_SHADE, hue,
										 HudAlarm_colorOf( hue, shade ) );
	}
	if( g.gaugeRows )
	{
		// (G61) the gauge's slides, and its choices' arrows
		const Color faint = editAlpha( (UnsignedInt)k.sub, 150 );
		for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
		{
			if( !g.gaugeShown[ r ] )
				continue;
			const Int kind = editGaugeInfo( r ).kind, base = HIT_GAUGE_FIRST + 3 * r;
			if( kind == GAUGE_KIND_SLIDE )
				editGlassSlider( g, k, g.gaugeLess[ r ], g.gaugeTrack[ r ], g.gaugeMore[ r ], editGaugeAt( r ),
												 hover == base ? -1 : ( hover == base + 2 ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
			else if( kind == GAUGE_KIND_CHOICE )
			{
				const ICoord2D l = editMiddle( g.gaugeLess[ r ] ), m = editMiddle( g.gaugeMore[ r ] );
				editGlassArrow( l.x, l.y, dp( 20 ), FALSE, hover == base ? (Color)k.ink : faint );
				editGlassArrow( m.x, m.y, dp( 20 ), TRUE, hover == base + 2 ? (Color)k.ink : faint );
			}
		}
		if( g.gaugeVoice )
		{
			// (G68) its Preview's playhead, as the Superweapon Timers' one: the part played in the accent, a faint mark where each
			// later number (and the zero) is said, the knob where the countdown is; the Play button's sign, a square while it plays
			const Int steps = StrikeVoice_previewSteps();
			const Real playAt = StrikeVoice_previewAt( NULL );
			const Int playY = ( g.gaugePlayTrack.lo.y + g.gaugePlayTrack.hi.y ) / 2;
			const Int playTh = MAX( 2, dp( 5 ) );
			const IRegion2D playBar = editRect( g.gaugePlayTrack.lo.x, playY - playTh / 2, g.gaugePlayTrack.hi.x - g.gaugePlayTrack.lo.x, playTh );
			if( playBar.hi.x > playBar.lo.x )
			{
				const Int knobX = playBar.lo.x + REAL_TO_INT_FLOOR( ( playBar.hi.x - playBar.lo.x ) * playAt + 0.5f );
				editRoundFill( playBar, playTh * 0.5f, GameMakeColor( 255, 255, 255, 56 ) );
				if( knobX > playBar.lo.x )
					editRoundFill( editRect( playBar.lo.x, playBar.lo.y, knobX - playBar.lo.x, playTh ), playTh * 0.5f, k.accent );
				for( Int n = 1; n < steps; n++ )
				{
					const Int markX = playBar.lo.x + ( playBar.hi.x - playBar.lo.x ) * n / steps;
					TheDisplay->drawFillRect( markX - MAX( 1, dp( 2 ) ) / 2, playY - dp( 6 ), MAX( 1, dp( 2 ) ), 2 * dp( 6 ), editAlpha( (UnsignedInt)k.sub, 110 ) );
				}
				editGlassKnob( knobX, playY, dp( 11 ), 0 );
			}
			const ICoord2D playMid = editMiddle( g.gaugePlay );
			if( StrikeVoice_previewPlaying() )
				editRoundFill( editRect( playMid.x - dp( 6 ), playMid.y - dp( 6 ), 2 * dp( 6 ), 2 * dp( 6 ) ), (Real)dp( 2 ), k.dark );
			else if( !editIcon( "Play", playMid.x + dp( 1 ), playMid.y, dp( 22 ), dp( 22 ), k.ink ) )
				editTriangle( playMid.x + dp( 1 ), playMid.y, dp( 8 ), 3, k.ink );
		}
	}
	if( g.powerRows )
	{
		// (2026-12-05) the power figures' size and their backing
		editGlassSlider( g, k, g.powerSizeLess, g.powerSizeTrack, g.powerSizeMore,
										 ( HudGlass_powerTextSize() - HUD_POWER_TEXT_MIN_PERCENT ) / (Real)( HUD_POWER_TEXT_MAX_PERCENT - HUD_POWER_TEXT_MIN_PERCENT ),
										 hover == HIT_POWER_SIZE_LESS ? -1 : ( hover == HIT_POWER_SIZE_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
		editGlassSlider( g, k, g.powerBackingLess, g.powerBackingTrack, g.powerBackingMore, HudGlass_powerBacking() / 100.0f,
										 hover == HIT_POWER_BACKING_LESS ? -1 : ( hover == HIT_POWER_BACKING_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
	}
	if( g.pqRows )
	{
		// (2026-12-05 G13) the Production Queue's Per Row, Rows, Padding and Number size
		for( Int i = 0; i < EDIT_PQ_SLIDES; i++ )
			editGlassSlider( g, k, g.pqLess[ i ], g.pqTrack[ i ], g.pqMore[ i ], editPqAt( i ),
											 hover == HIT_PQ_FIRST + 3 * i ? -1 : ( hover == HIT_PQ_FIRST + 3 * i + 2 ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
	}
	if( g.pieceSoundRow )
		editGlassSwitchKnob( g, g.pieceSoundSwitch, soundOn );
	TheDisplay->endBatch2D();

	// the cross, the ticks, the writing
	const ICoord2D close = editMiddle( g.pieceClose );
	editGlassCross( close.x, close.y, dp( 22 ), k.ink );
	for( Int i = 0; i < tickCount; i++ )
		if( ticks[ i ].on )
			editGlassTick( ticks[ i ].box, k.dark );
	GameFont *titleFont = editGlassFont( u, 29.0f, 800 );
	GameFont *rowFont = editGlassFont( u, 22.5f, 600 );
	GameFont *valueFont = editGlassFont( u, 22.0f, 700 );
	GameFont *subFont = editGlassFont( u, 19.0f, 600 );
	GameFont *colourFont = editGlassFont( u, 21.5f, 600 );
	GameFont *tickFont = editGlassFont( u, 20.5f, 600 );
	GameFont *buttonFont = editGlassFont( u, 22.0f, 700 );
	GameFont *defaultFont = editGlassFont( u, 21.0f, 700 );
	editGlassText( UnicodeString( HudLayout_label( theEditSelected ) ), titleFont, ( win.lo.x + win.hi.x ) / 2, win.lo.y + dp( 39 ), k.ink, 0 );
	UnicodeString value;
	editGlassText( UnicodeString( u"Size" ), rowFont, g.sizeLabel.x, g.sizeLabel.y, k.ink, -1 );
	value.format( u"%d%%", REAL_TO_INT_FLOOR( place.scale * 100.0f + 0.5f ) );
	editTypedValue( g, EDIT_TYPE_PIECE, editSizeField( theEditSelected ), value, valueFont, g.sizeValue.x, g.sizeValue.y, k.ink, 1 );
	if( g.dropRow )
	{
		editGlassText( UnicodeString( editDropLabel( theEditSelected ) ), rowFont, g.dropLabel.x, g.dropLabel.y, k.ink, -1 );
		value.format( u"%d%%", HudDrop_percent( editDropOf( theEditSelected ) ) );
		editTypedValue( g, EDIT_TYPE_PIECE, editDropField( editDropOf( theEditSelected ) ), value, valueFont, g.dropValue.x, g.dropValue.y, k.ink, 1 );
	}
	if( g.dropAllRow )
	{
		editGlassText( UnicodeString( u"Big Button" ), rowFont, g.dropAllLabel.x, g.dropAllLabel.y, k.ink, -1 );
		value.format( u"%d%%", HudDrop_percent( HUD_DROP_ALL ) );
		editTypedValue( g, EDIT_TYPE_PIECE, editDropField( HUD_DROP_ALL ), value, valueFont, g.dropAllValue.x, g.dropAllValue.y, k.ink, 1 );
	}
	if( g.pieceSoundRow )
	{
		editGlassText( UnicodeString( u"Sound" ), rowFont, g.pieceSoundLabel.x, g.pieceSoundLabel.y, k.ink, -1 );
		editGlassSoundPillText( g, k, g.pieceSoundPill, g.pieceSoundSlot, g.pick && theEditPickFromPiece && g.pickSlot == g.pieceSoundSlot );
	}
	if( g.swRows )
	{
		editGlassText( UnicodeString( u"Timers" ), rowFont, g.swCellsLabel.x, g.swCellsLabel.y, k.ink, -1 );
		value.format( u"%d", HudSuperweapons_cells() );
		editTypedValue( g, EDIT_TYPE_PIECE, editSuperweaponCellsField(), value, valueFont, g.swCellsValue.x, g.swCellsValue.y, k.ink, 1 );
		editGlassText( UnicodeString( u"Per Row" ), rowFont, g.swColsLabel.x, g.swColsLabel.y, k.ink, -1 );
		value.format( u"%d", HudSuperweapons_columns() );
		editTypedValue( g, EDIT_TYPE_PIECE, editSuperweaponColumnsField(), value, valueFont, g.swColsValue.x, g.swColsValue.y, k.ink, 1 );
		editGlassText( UnicodeString( u"Rows" ), rowFont, g.swRowsLabel.x, g.swRowsLabel.y, k.ink, -1 );
		value.format( u"%d", HudSuperweapons_rows() );
		editTypedValue( g, EDIT_TYPE_PIECE, editSuperweaponRowsField(), value, valueFont, g.swRowsValue.x, g.swRowsValue.y, k.ink, 1 );
		editGlassText( UnicodeString( u"Padding" ), rowFont, g.swPadLabel.x, g.swPadLabel.y, k.ink, -1 );
		value.format( u"%d%%", HudSuperweapons_padding() );
		editTypedValue( g, EDIT_TYPE_PIECE, editSuperweaponPaddingField(), value, valueFont, g.swPadValue.x, g.swPadValue.y, k.ink, 1 );
		editGlassText( UnicodeString( u"Countdown" ), rowFont, g.swCountLabel.x, g.swCountLabel.y, k.ink, -1 );
		const Int from = HudSuperweapons_countdown();
		editGlassText( UnicodeString( from >= 10 ? u"10-9-...-1" : ( from >= 5 ? u"5-4-3-2-1" : ( from >= 3 ? u"3-2-1" : u"Off" ) ) ), valueFont, g.swCountValue.x, g.swCountValue.y,
									 from > 0 ? k.ink : k.sub, -1 );
		// (2026-12-05 G11) its voice, its preview's number being said, and whose superweapons it counts on Count for's
		// button; faint, as the countdown's Off, while there is no countdown
		editGlassText( UnicodeString( u"Voice" ), rowFont, g.swVoiceLabel.x, g.swVoiceLabel.y, k.ink, -1 );
		// (G68) cut to what fits on its button, an ellipsis where it stops
		editGlassText( editFit( UnicodeString( HudSuperweapons_voiceName( HudSuperweapons_voice() ) ), valueFont,
														g.swVoiceMore.lo.x - dp( 12 ) - g.swVoiceValue.x, FALSE ), valueFont, g.swVoiceValue.x, g.swVoiceValue.y,
									 from > 0 ? k.ink : k.sub, -1 );
		editGlassText( UnicodeString( u"Preview" ), rowFont, g.swPlayLabel.x, g.swPlayLabel.y, k.ink, -1 );
		Int saying = 0;
		SuperweaponCountdown_previewAt( &saying );
		if( saying > 0 )
		{
			value.format( u"%d", saying );
			editGlassText( value, valueFont, g.swPlayValue.x, g.swPlayValue.y, k.ink, 1 );
		}
		// (G17) the Timers menu's button: All, or Custom once a tick is off
		editGlassText( UnicodeString( u"Which timers" ), rowFont, g.swForLabel.x, g.swForLabel.y, k.ink, -1 );
		const Int forMid = ( g.swForButton.lo.y + g.swForButton.hi.y ) / 2;
		editGlassText( UnicodeString( editSwSummary() ), buttonFont, g.swForButton.lo.x + dp( 20 ), forMid, k.ink, -1 );
		const Bool forMenuLeft = g.countForMenu && g.countForMenuWin.hi.x <= g.pieceWin.lo.x;
		editGlassArrow( g.swForButton.hi.x - dp( 24 ), forMid, dp( 18 ), !forMenuLeft, k.ink );
	}
	if( g.smallRow )
	{
		// (2026-12-11 G21) the Small buttons menu's button: All shown, None shown, or Custom
		editGlassText( UnicodeString( u"Small buttons" ), rowFont, g.smallLabel.x, g.smallLabel.y, k.ink, -1 );
		const Int smallMid = ( g.smallButton.lo.y + g.smallButton.hi.y ) / 2;
		editGlassText( UnicodeString( editSmallSummary() ), buttonFont, g.smallButton.lo.x + dp( 20 ), smallMid, k.ink, -1 );
		const Bool smallMenuLeft = g.smallMenu && g.smallMenuWin.hi.x <= g.pieceWin.lo.x;
		editGlassArrow( g.smallButton.hi.x - dp( 24 ), smallMid, dp( 18 ), !smallMenuLeft, k.ink );
	}
	if( g.alarmRows )
	{
		editGlassText( UnicodeString( attack ? u"Attack Alarm" : u"Promotion Alarm" ), rowFont, g.alarmLabel.x, g.alarmLabel.y, k.ink, -1 );
		editGlassText( UnicodeString( own ? u"its own colour" : u"your colour" ), subFont, g.alarmOwnText.x, g.alarmOwnText.y, k.sub, -1 );
		const ICoord2D d = editMiddle( g.alarmDefault );
		editGlassText( UnicodeString( u"Default" ), defaultFont, d.x, d.y, own ? k.sub : k.ink, 0 );
		editGlassText( UnicodeString( u"Colour" ), colourFont, g.alarmHueLabel.x, g.alarmHueLabel.y, k.ink, -1 );
		editGlassText( UnicodeString( u"Shade" ), colourFont, g.alarmShadeLabel.x, g.alarmShadeLabel.y, k.ink, -1 );
		// (2026-12-04) its code, typed with a click
		editGlassText( UnicodeString( u"Code" ), colourFont, g.alarmCodeLabel.x, g.alarmCodeLabel.y, k.ink, -1 );
		editTypedColour( g, EDIT_TYPE_PIECE, g.alarmCode, editAlarmCodeField( g.alarm ), TRUE );
	}
	if( g.slideRows )
	{
		editGlassText( UnicodeString( u"Slide Button" ), rowFont, g.slideLabel.x, g.slideLabel.y, k.ink, -1 );
		editGlassText( UnicodeString( follows ? u"Theme colour" : u"your colour" ), subFont, g.slideOwnText.x, g.slideOwnText.y, k.sub, -1 );
		const ICoord2D d = editMiddle( g.slideDefault );
		editGlassText( UnicodeString( u"Default" ), defaultFont, d.x, d.y, follows ? k.sub : k.ink, 0 );
		editGlassText( UnicodeString( u"Colour" ), colourFont, g.slideHueLabel.x, g.slideHueLabel.y, k.ink, -1 );
		editGlassText( UnicodeString( u"Shade" ), colourFont, g.slideShadeLabel.x, g.slideShadeLabel.y, k.ink, -1 );
		// (2026-12-04) its code, typed with a click
		editGlassText( UnicodeString( u"Code" ), colourFont, g.slideCodeLabel.x, g.slideCodeLabel.y, k.ink, -1 );
		editTypedColour( g, EDIT_TYPE_PIECE, g.slideCode, editSlideCodeField( g.slide ), TRUE );
	}
	if( g.glassColourRows )
	{
		// (G4) the bar's own glass colour
		editGlassText( UnicodeString( u"Glass Colour" ), rowFont, g.glassColourLabel.x, g.glassColourLabel.y, k.ink, -1 );
		editGlassText( UnicodeString( tinted ? u"your colour" : u"the look's own" ), subFont, g.glassColourOwnText.x, g.glassColourOwnText.y, k.sub, -1 );
		const ICoord2D d = editMiddle( g.glassColourNone );
		editGlassText( UnicodeString( u"None" ), defaultFont, d.x, d.y, tinted ? k.ink : k.sub, 0 );
		editGlassText( UnicodeString( u"Colour" ), colourFont, g.glassColourHueLabel.x, g.glassColourHueLabel.y, k.ink, -1 );
		editGlassText( UnicodeString( u"Shade" ), colourFont, g.glassColourShadeLabel.x, g.glassColourShadeLabel.y, k.ink, -1 );
		editGlassText( UnicodeString( u"Code" ), colourFont, g.glassColourCodeLabel.x, g.glassColourCodeLabel.y, k.ink, -1 );
		editTypedColour( g, EDIT_TYPE_PIECE, g.glassColourCode, editGlassColourCodeField( theEditSelected ), TRUE );
	}
	for( Int p = 0; p < EDIT_PAIRS; p++ )
	{
		// (G61) a pair of colours: its name, whose colours, Default, each swatch's name on it, the picked one's slides and code
		if( !g.pairRows[ p ] )
			continue;
		const Bool own = editPairAnyOwn( p );
		editGlassText( UnicodeString( editPairTitle( p ) ), rowFont, g.pairLabel[ p ].x, g.pairLabel[ p ].y, k.ink, -1 );
		editGlassText( UnicodeString( own ? u"your colours" : u"default colours" ), subFont, g.pairOwnText[ p ].x, g.pairOwnText[ p ].y, k.sub, -1 );
		const ICoord2D d = editMiddle( g.pairDefault[ p ] );
		editGlassText( UnicodeString( u"Default" ), defaultFont, d.x, d.y, own ? k.ink : k.sub, 0 );
		for( Int w = 0; w < 2; w++ )
		{
			const Int rgb = editPairShown( p, w );
			const Int lum = ( ( ( rgb >> 16 ) & 255 ) * 299 + ( ( rgb >> 8 ) & 255 ) * 587 + ( rgb & 255 ) * 114 ) / 1000;
			const ICoord2D m = editMiddle( g.pairSwatch[ p ][ w ] );
			editGlassText( UnicodeString( editPairName( p, w ) ), subFont, m.x, m.y,
										 lum > 150 ? GameMakeColor( 12, 16, 22, 255 ) : GameMakeColor( 255, 255, 255, 255 ), 0 );
		}
		editGlassText( UnicodeString( u"Colour" ), colourFont, g.pairHueLabel[ p ].x, g.pairHueLabel[ p ].y, k.ink, -1 );
		editGlassText( UnicodeString( u"Shade" ), colourFont, g.pairShadeLabel[ p ].x, g.pairShadeLabel[ p ].y, k.ink, -1 );
		editGlassText( UnicodeString( u"Code" ), colourFont, g.pairCodeLabel[ p ].x, g.pairCodeLabel[ p ].y, k.ink, -1 );
		editTypedColour( g, EDIT_TYPE_PIECE, g.pairCode[ p ], editPairCodeField( p ), TRUE );
	}
	if( g.gaugeRows )
	{
		// (G61) the gauge's rows' names, its choices' words between their arrows, its slides' percents (typed with a click)
		for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
		{
			if( !g.gaugeShown[ r ] )
				continue;
			const Int kind = editGaugeInfo( r ).kind;
			if( kind == GAUGE_KIND_TICK )
				continue;
			editGlassText( UnicodeString( editGaugeInfo( r ).label ), rowFont, g.gaugeLabel[ r ].x, g.gaugeLabel[ r ].y, k.ink, -1 );
			if( kind == GAUGE_KIND_SLIDE )
				editTypedValue( g, EDIT_TYPE_PIECE, editGaugeField( r ), editGaugeText( r ), valueFont, g.gaugeValue[ r ].x, g.gaugeValue[ r ].y,
												k.ink, 1 );
			else if( g.gaugeVoice && r == GAUGE_ROW_VOICE )		// (G68) the voice's name cut to what fits on its button, an ellipsis where it stops
				editGlassText( editFit( editGaugeText( r ), valueFont, g.gaugeVoiceName.hi.x - g.gaugeVoiceName.lo.x - dp( 2 * 14 ), FALSE ), valueFont,
											 g.gaugeValue[ r ].x, g.gaugeValue[ r ].y, k.ink, 0 );
			else
				editGlassText( editGaugeText( r ), valueFont, g.gaugeValue[ r ].x, g.gaugeValue[ r ].y, k.ink, 0 );
		}
		if( g.gaugeVoice )
		{
			// (G68) its Preview, and the number being said
			editGlassText( UnicodeString( u"Preview" ), rowFont, g.gaugePlayLabel.x, g.gaugePlayLabel.y, k.ink, -1 );
			Int saying = -1;
			StrikeVoice_previewAt( &saying );
			if( saying >= 0 )
			{
				UnicodeString said;
				said.format( u"%d", saying );
				editGlassText( said, valueFont, g.gaugePlayValue.x, g.gaugePlayValue.y, k.ink, 1 );
			}
		}
	}
	for( Int i = 0; i < tickCount; i++ )
		editGlassText( ticks[ i ].name, tickFont, ticks[ i ].box.hi.x + dp( 12 ), ( ticks[ i ].box.lo.y + ticks[ i ].box.hi.y ) / 2, k.ink, -1 );
	if( g.logoRow )
	{
		const Int mid = ( g.logoButton.lo.y + g.logoButton.hi.y ) / 2;
		editGlassText( UnicodeString( u"Selection Bar Logo" ), buttonFont, g.logoButton.lo.x + dp( 20 ), mid, k.ink, -1 );
		const Bool menuLeft = g.logoMenu && g.logoMenuWin.hi.x <= g.pieceWin.lo.x;
		editGlassArrow( g.logoButton.hi.x - dp( 24 ), mid, dp( 18 ), !menuLeft, k.ink );
		// (2026-12-04) the logo's opacity, typed or slid
		editGlassText( UnicodeString( u"Logo opacity" ), rowFont, g.logoOpacityLabel.x, g.logoOpacityLabel.y, k.ink, -1 );
		value.format( u"%d%%", HudLogo_opacity() );
		editTypedValue( g, EDIT_TYPE_PIECE, editLogoOpacityField(), value, valueFont, g.logoOpacityValue.x, g.logoOpacityValue.y, k.ink, 1 );
	}
	if( g.powerRows )
	{
		// (2026-12-05) the power figures' size and their backing, typed or slid
		editGlassText( UnicodeString( u"Power figures" ), rowFont, g.powerSizeLabel.x, g.powerSizeLabel.y, k.ink, -1 );
		value.format( u"%d%%", HudGlass_powerTextSize() );
		editTypedValue( g, EDIT_TYPE_PIECE, editPowerSizeField(), value, valueFont, g.powerSizeValue.x, g.powerSizeValue.y, k.ink, 1 );
		editGlassText( UnicodeString( u"Figures backing" ), rowFont, g.powerBackingLabel.x, g.powerBackingLabel.y, k.ink, -1 );
		value.format( u"%d%%", HudGlass_powerBacking() );
		editTypedValue( g, EDIT_TYPE_PIECE, editPowerBackingField(), value, valueFont, g.powerBackingValue.x, g.powerBackingValue.y, k.ink, 1 );
	}
	if( g.pqRows )
	{
		// (2026-12-05 G13) the Production Queue's slides, their numbers typed with a click
		for( Int i = 0; i < EDIT_PQ_SLIDES; i++ )
		{
			editGlassText( UnicodeString( theEditPqSlides[ i ].label ), rowFont, g.pqLabel[ i ].x, g.pqLabel[ i ].y, k.ink, -1 );
			editTypedValue( g, EDIT_TYPE_PIECE, editPqField( i ), editPqText( i ), valueFont, g.pqValue[ i ].x, g.pqValue[ i ].y, k.ink, 1 );
		}
	}
	const ICoord2D revert = editMiddle( g.pieceRevert ), reset = editMiddle( g.pieceReset );
	editGlassText( UnicodeString( u"Revert Changes" ), buttonFont, revert.x, revert.y, canRevert ? k.ink : k.sub, 0 );
	editGlassText( UnicodeString( u"Reset To Default Position" ), buttonFont, reset.x, reset.y, canReset ? k.ink : k.sub, 0 );
}

/// the Selection Bar's logo menu in the glass: each picture at the left of its name, the one in use on a blue pill
static void editDrawLogoMenuGlass( const EditLayout &g, Int hover )
{
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	const Int picked = HudLogo_chosen();
	const Int inUseIndex = picked >= 0 ? picked : HudLogo_ownIndex();
	editGlassBox( GLASS_MENU, g.look, g.logoMenuWin, (Real)editDp( u, 26 ) );
	{
		EditGlassRun wells( GLASS_WELL, g.look );
		for( Int i = 0; i < g.logoItems; i++ )
			if( i != inUseIndex )
				wells.add( g.logoItem[ i ], (Real)editDp( u, 12 ), hover == HIT_LOGO_FIRST + i );
	}
	if( inUseIndex >= 0 && inUseIndex < g.logoItems )
		editGlassBox( GLASS_ON, g.look, g.logoItem[ inUseIndex ], (Real)editDp( u, 12 ), hover == HIT_LOGO_FIRST + inUseIndex );
	editGlassText( UnicodeString( u"Selection Bar Logo" ), editGlassFont( u, 24.0f, 800 ), ( g.logoMenuTitle.lo.x + g.logoMenuTitle.hi.x ) / 2,
								 ( g.logoMenuTitle.lo.y + g.logoMenuTitle.hi.y ) / 2, k.ink, 0 );
	GameFont *font = editGlassFont( u, 20.0f, 600 );
	GameFont *inUseFont = editGlassFont( u, 20.0f, 700 );
	for( Int i = 0; i < g.logoItems; i++ )
	{
		const IRegion2D &item = g.logoItem[ i ];
		const Int pic = item.hi.y - item.lo.y - editPx( u, 6 );
		const IRegion2D picBox = editRect( item.lo.x + editPx( u, 6 ), item.lo.y + editPx( u, 3 ), pic, pic );
		editDrawFitted( HudLogo_image( i ), picBox );
		editGlassText( HudLogo_name( i ), i == inUseIndex ? inUseFont : font, picBox.hi.x + editPx( u, 10 ), ( item.lo.y + item.hi.y ) / 2,
									 i == inUseIndex ? k.dark : k.ink, -1 );
	}
}

/// (2026-12-05 G11) the Superweapon Timers' "Count for" menu in the glass; (2026-12-11 G17) now the Timers menu:
/// its ticks small glass squares, blue when on, a group's with some of its rows on showing a dash; the names down the left,
/// the columns' heads over the ticks
static void editDrawCountForMenuGlass( const EditLayout &g, Int hover )
{
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	Int state[ EDIT_SW_LINES ][ EDIT_SW_TICKS ];
	for( Int l = 0; l < g.swLines; l++ )
		for( Int col = 0; col < EDIT_SW_TICKS; col++ )
			state[ l ][ col ] = editSwTickState( g.swLineKind[ l ], g.swLineIndex[ l ], col );
	editGlassBox( GLASS_MENU, g.look, g.countForMenuWin, (Real)editDp( u, 26 ) );
	{
		EditGlassRun off( GLASS_BUTTON, g.look );
		for( Int l = 0; l < g.swLines; l++ )
			for( Int col = 0; col < EDIT_SW_TICKS; col++ )
				if( state[ l ][ col ] != 2 )
					off.add( g.swTick[ l ][ col ], (Real)editDp( u, 7 ), hover == HIT_COUNT_FOR_FIRST + l * EDIT_SW_TICKS + col );
	}
	{
		EditGlassRun on( GLASS_ON, g.look );
		for( Int l = 0; l < g.swLines; l++ )
			for( Int col = 0; col < EDIT_SW_TICKS; col++ )
				if( state[ l ][ col ] == 2 )
					on.add( g.swTick[ l ][ col ], (Real)editDp( u, 7 ), hover == HIT_COUNT_FOR_FIRST + l * EDIT_SW_TICKS + col );
	}
	for( Int l = 0; l < g.swLines; l++ )
		for( Int col = 0; col < EDIT_SW_TICKS; col++ )
		{
			const IRegion2D &t = g.swTick[ l ][ col ];
			if( state[ l ][ col ] == 2 )
				editGlassTick( t, k.dark );
			else if( state[ l ][ col ] == 1 )
			{
				const Int w = t.hi.x - t.lo.x;
				TheDisplay->drawFillRect( t.lo.x + w / 4, ( t.lo.y + t.hi.y ) / 2 - MAX( 1, w / 14 ), w / 2, MAX( 2, w / 7 ), k.ink );
			}
		}
	editGlassText( UnicodeString( u"Which timers" ), editGlassFont( u, 24.0f, 800 ), ( g.countForMenuTitle.lo.x + g.countForMenuTitle.hi.x ) / 2,
								 ( g.countForMenuTitle.lo.y + g.countForMenuTitle.hi.y ) / 2, k.ink, 0 );
	GameFont *headFont = editGlassFont( u, 20.0f, 800 );
	GameFont *sideFont = editGlassFont( u, 17.0f, 700 );
	static const WideChar *const halves[ 2 ] = { u"Show", u"Voice" };
	static const WideChar *const sides[ HUD_SW_SIDES ] = { u"Enemy", u"Ally", u"Mine" };
	for( Int half = 0; half < 2; half++ )
		editGlassText( UnicodeString( halves[ half ] ), headFont, g.swHeadGroup[ half ].x, g.swHeadGroup[ half ].y, k.ink, 0 );
	for( Int col = 0; col < EDIT_SW_TICKS; col++ )
		editGlassText( UnicodeString( sides[ col % HUD_SW_SIDES ] ), sideFont, g.swHead[ col ].x, g.swHead[ col ].y, k.sub, 0 );
	GameFont *boldFont = editGlassFont( u, 20.0f, 800 );
	GameFont *font = editGlassFont( u, 20.0f, 600 );
	for( Int l = 0; l < g.swLines; l++ )
		editGlassText( editSwLineName( g.swLineKind[ l ], g.swLineIndex[ l ] ), g.swLineKind[ l ] == EDIT_SW_LINE_ROW ? font : boldFont,
									 g.swLineName[ l ].x, g.swLineName[ l ].y, k.ink, -1 );
}

/// the question on leaving with changes not saved, in the glass: Save and Exit on a blue pill, Exit and Cancel plain
static void editDrawConfirmGlass( const EditLayout &g, Int hover )
{
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	editGlassBox( GLASS_MENU, g.look, g.confirmWin, (Real)editDp( u, 26 ) );
	{
		EditGlassRun ctrl( GLASS_BUTTON, g.look );
		for( Int i = 1; i < 3; i++ )
			ctrl.add( g.confirmButton[ i ], (Real)( ( g.confirmButton[ i ].hi.y - g.confirmButton[ i ].lo.y ) / 2 ), hover == HIT_CONFIRM_SAVE + i );
	}
	editGlassBox( GLASS_ON, g.look, g.confirmButton[ 0 ], (Real)( ( g.confirmButton[ 0 ].hi.y - g.confirmButton[ 0 ].lo.y ) / 2 ),
								hover == HIT_CONFIRM_SAVE );
	GameFont *font = editGlassFont( u, 21.0f, 600 );
	GameFont *buttonFont = editGlassFont( u, 21.0f, 700 );
	const Int cx = ( g.confirmWin.lo.x + g.confirmWin.hi.x ) / 2;
	editGlassText( UnicodeString( u"If you exit now you will lose any unsaved changes." ), font, cx, g.confirmWin.lo.y + editPx( u, 28 ), k.ink, 0 );
	editGlassText( UnicodeString( u"How would you like to proceed?" ), font, cx, g.confirmWin.lo.y + editPx( u, 54 ), k.sub, 0 );
	static const WideChar *const labels[ 3 ] = { u"Save and Exit", u"Exit", u"Cancel" };
	for( Int i = 0; i < 3; i++ )
	{
		const ICoord2D m = editMiddle( g.confirmButton[ i ] );
		editGlassText( UnicodeString( labels[ i ] ), buttonFont, m.x, m.y, i == 0 ? k.dark : k.ink, 0 );
	}
}

/// the tutorial's tip in the glass: a window with a thin line of the accent round it, its arrow in the accent
static void editDrawTipGlass( const EditLayout &g, Int hover )
{
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	const IRegion2D &win = g.tipWin;
	if( g.tipTargeted )
	{
		// (2026-12-05 G15) the small button the tip is about, ringed and breathing
		std::vector< Coord2D > ring;
		const IRegion2D around = editGrow( g.tipTarget, editPx( u, 6 ), editPx( u, 6 ) );
		editRoundPath( around, (Real)( MIN( around.hi.x - around.lo.x, around.hi.y - around.lo.y ) / 2 ), ring );
		TheDisplay->beginBatch2D();
		editPathLine( ring, (Real)MAX( 2, editPx( u, 3 ) ), editAlpha( (UnsignedInt)k.accent, editPulse( 140, 255 ) ), 0.0f, 0.0f );
		TheDisplay->endBatch2D();
	}
	editGlassBox( GLASS_MENU, g.look, win, (Real)editDp( u, 22 ), FALSE, 1.2f, (UnsignedInt)k.accent );
	if( g.tipSide != 0 )
	{
		// the arrow from the tip's side to what it is about
		const Int size = editPx( u, 14 );
		const Int cy = MAX( win.lo.y + size + editDp( u, 22 ), MIN( win.hi.y - size - editDp( u, 22 ), g.tipPoint.y ) );
		const Int baseX = g.tipSide < 0 ? win.lo.x : win.hi.x;
		const Int length = g.tipSide < 0 ? baseX - g.tipPoint.x : g.tipPoint.x - baseX;
		const Color arrow = editAlpha( (UnsignedInt)k.accent, 225 );
		TheDisplay->beginBatch2D();
		for( Int i = 0; i <= length; i++ )
		{
			const Int half = size * ( length - i ) / MAX( 1, length );
			const Int x = g.tipSide < 0 ? baseX - i : baseX + i;
			TheDisplay->drawFillRect( x, cy - half, 1, 2 * half + 1, arrow );
		}
		TheDisplay->endBatch2D();
	}
	editGlassBox( GLASS_ON, g.look, g.tipButton, (Real)( ( g.tipButton.hi.y - g.tipButton.lo.y ) / 2 ), hover == HIT_TIP_BUTTON );
	DisplayString *text = editString( editTutorialText( theEditTutorial ), editGlassFont( u, 20.0f, 600 ), g.tipTextWidth );
	if( text )
		GlassText_draw( text, win.lo.x + editPx( u, 20 ), win.lo.y + editPx( u, 18 ), (UnsignedInt)k.ink );
	const ICoord2D m = editMiddle( g.tipButton );
	editGlassText( UnicodeString( theEditTutorial == TUTORIAL_STEPS - 1 ? u"Got It" : u"Next" ), editGlassFont( u, 20.0f, 700 ), m.x, m.y, k.dark, 0 );
}

/// a name on a small glass pill (a piece's, a small button's): its pill and its middle, kept on the screen
struct EditNamePill
{
	UnicodeString name;
	GameFont *font;
	IRegion2D pill;
	Bool picked;
};

static void editDrawNamePills( const EditLayout &g, const EditGlassInk &k, const EditNamePill *pills, Int count )
{
	// the picture's 1.5px line, rgba(255,255,255,.28) - the gold rgba(240,200,112,.85) for the picked one - mixed with the
	// pill's dark glass, as the glass draws its line solid
	const UnsignedInt line = 0xFF4D565Fu;
	const UnsignedInt goldLine = 0xFFCDAD64u;
	{
		EditGlassRun run( GLASS_MENU, g.look );
		for( Int i = 0; i < count; i++ )
			run.add( pills[ i ].pill, (Real)( ( pills[ i ].pill.hi.y - pills[ i ].pill.lo.y ) / 2 ), FALSE, 0.9f, pills[ i ].picked ? goldLine : line );
	}
	for( Int i = 0; i < count; i++ )
	{
		const ICoord2D m = editMiddle( pills[ i ].pill );
		editGlassText( pills[ i ].name, pills[ i ].font, m.x, m.y, pills[ i ].picked ? k.gold : k.ink, 0 );
	}
}

/// a pill round a name, its middle at cx, cy, on the screen
static IRegion2D editPillAt( const EditLayout &g, Int cx, Int cy, Int w, Int h )
{
	cx = MAX( w / 2 + 2, MIN( g.W - w / 2 - 2, cx ) );
	cy = MAX( h / 2 + 2, MIN( g.H - h / 2 - 2, cy ) );
	return editRect( cx - w / 2, cy - h / 2, w, h );
}

/// the grid, the snap lines and the pieces in the glass: each piece outlined in dashes of the accent with its name on a
/// pill, the picked one with the gold line and its name in gold
static void editDrawGridAndPiecesGlass( const EditLayout &g, Int hoverPiece )
{
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
	TheDisplay->beginBatch2D();
	if( HudLayout_showGrid() )
	{
		// the picture's grid: thin light lines; the middle ones, which today's purple marks, a little stronger in the accent
		const Int spacing = editGridPixels( u );
		const Int width = MAX( 1, dp( 2 ) );
		const Color line = GameMakeColor( 235, 235, 235, 56 );
		const Int cx = g.W / 2, cy = g.H / 2;
		for( Int x = cx % spacing; x <= g.W; x += spacing )
			if( x != cx )
				TheDisplay->drawFillRect( x - width / 2, 0, width, g.H, line );
		for( Int y = cy % spacing; y <= g.H; y += spacing )
			if( y != cy )
				TheDisplay->drawFillRect( 0, y - width / 2, g.W, width, line );
		const Color middle = editAlpha( (UnsignedInt)k.accent, 120 );
		TheDisplay->drawFillRect( cx - width / 2, 0, width, g.H, middle );
		TheDisplay->drawFillRect( 0, cy - width / 2, g.W, width, middle );
	}
	if( theEditDrag == DRAG_PIECE )
	{
		const Int line = MAX( 1, editPx( u, 2 ) );
		if( theEditSnappedX )
			TheDisplay->drawFillRect( theEditSnapLineX - line / 2, 0, line, g.H, theEditColors->snap );
		if( theEditSnappedY )
			TheDisplay->drawFillRect( 0, theEditSnapLineY - line / 2, g.W, line, theEditColors->snap );
	}
	// the pieces, the picked one last
	std::vector< Coord2D > path;
	const Real lineW = MAX( 1.5f, (Real)dp( 2.5f ) );
	for( Int pass = 0; pass < 2; pass++ )
	{
		for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
		{
			IRegion2D r;
			const Bool picked = e == theEditSelected;
			if( picked != ( pass == 1 ) || !HudLayout_reported( e, &r ) )
				continue;
			const Int pad = dp( 7 );
			const IRegion2D box = editGrow( r, pad, pad );
			const Real radius = (Real)( MIN( dp( 24 ), ( r.hi.y - r.lo.y ) / 2 ) + pad );
			editRoundFill( box, radius, picked ? GameMakeColor( 240, 200, 112, 15 ) : editAlpha( (UnsignedInt)k.accent, e == hoverPiece ? 36 : 18 ) );
			editRoundPath( box, radius, path );
			if( picked )
				editPathLine( path, lineW, k.gold, 0.0f, 0.0f );
			else if( theEditPiecesLit )
			{
				// (2026-12-05 G15) the tutorial's last step: every piece lit, breathing, its line whole
				editRoundFill( box, radius, editAlpha( (UnsignedInt)k.accent, editPulse( 25, 95 ) ) );
				editPathLine( path, lineW * 1.6f, editAlpha( (UnsignedInt)k.accent, editPulse( 170, 255 ) ), 0.0f, 0.0f );
			}
			else
				editPathLine( path, lineW, editAlpha( (UnsignedInt)k.accent, e == hoverPiece ? 255 : 190 ), lineW * 3.0f, lineW * 2.0f );
		}
	}
	// the aspect ratio guide over everything, as in the plain Edit Mode
	IRegion2D guide;
	const Bool guided = editAspectGuide( g, &guide );
	if( guided )
		editRim( guide, MAX( 2, editPx( u, 3 ) ), theEditColors->aspect );
	TheDisplay->endBatch2D();

	// every piece says what it is on a small glass pill, where the picture puts it: the bars' names inside them, the
	// General's Powers' over them, the Match Timer's beside it, the Date and Time's under it
	EditNamePill pills[ HUD_ELEMENT_COUNT ];
	Int count = 0;
	for( Int pass = 0; pass < 2; pass++ )
	{
		for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
		{
			IRegion2D r;
			const Bool picked = e == theEditSelected;
			if( picked != ( pass == 1 ) || !HudLayout_reported( e, &r ) || editPieceHidden( e ) )
				continue;
			EditNamePill &p = pills[ count++ ];
			p.name = UnicodeString( HudLayout_label( e ) );
			const Bool big = e == HUD_ELEMENT_MINIMAP || e == HUD_ELEMENT_COMMAND_BAR || e == HUD_ELEMENT_SELECTION_BAR || e == HUD_ELEMENT_TALKING_HEAD
				|| e == HUD_ELEMENT_PROMOTIONS;		// (2026-12-05) a big window too
			p.font = editGlassFont( u, big ? 22.0f : 19.0f, 700 );
			p.picked = picked;
			const Int w = editTextWidth( p.name, p.font ) + dp( 40 ), h = dp( 42 );
			Int cx = ( r.lo.x + r.hi.x ) / 2, cy = ( r.lo.y + r.hi.y ) / 2;
			switch( e )
			{
				case HUD_ELEMENT_MINIMAP:
					cy = r.lo.y + ( r.hi.y - r.lo.y ) * 35 / 100;
					break;
				case HUD_ELEMENT_COMMAND_BAR:
				case HUD_ELEMENT_TALKING_HEAD:
					cy = r.hi.y - dp( 40 );
					break;
				case HUD_ELEMENT_GENERAL_POWERS:
					cy = r.lo.y - dp( 9 ) - h / 2;
					cx -= dp( 70 );
					break;
				case HUD_ELEMENT_MATCH_TIMER:
					cx = r.hi.x + dp( 16 ) + w / 2;
					break;
				case HUD_ELEMENT_DATE_TIME:
					cy = r.hi.y + dp( 9 ) + h / 2;
					break;
				default:
					break;
			}
			p.pill = editPillAt( g, cx, cy, w, h );
		}
	}
	editDrawNamePills( g, k, pills, count );

	// ...and what the aspect ratio guide is, in its top left corner
	if( guided )
	{
		UnicodeString text;
		text.format( u"%ls  -  %d x %d", theEditAspects[ theEditAspect ].name, guide.hi.x - guide.lo.x, guide.hi.y - guide.lo.y );
		GameFont *font = editGlassFont( u, 20.0f, 700 );
		const Int h = dp( 36 ), w = editTextWidth( text, font ) + dp( 32 );
		const Int in = MAX( 2, editPx( u, 3 ) ) + dp( 10 );
		const IRegion2D back = editRect( guide.lo.x + in, guide.lo.y + in, w, h );
		editGlassBox( GLASS_MENU, g.look, back, (Real)( h / 2 ), FALSE, 0.9f, (UnsignedInt)theEditColors->aspect );
		editGlassText( text, font, back.lo.x + dp( 16 ), ( back.lo.y + back.hi.y ) / 2, theEditColors->aspect, -1 );
	}
}


//-------------------------------------------------------------------------------------------------
/// (2026-12-04) Button Sounds' window: the volume, each part's row - its name, its sound on a pill, its
/// switch - in two groups, and Reset sounds
//-------------------------------------------------------------------------------------------------
static void editDrawSoundWindow( const EditLayout &g, Int hover )
{
	if( !g.glass || !g.soundWin )
		return;
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
	const IRegion2D &win = g.soundWinRect;
	editGlassBox( GLASS_MENU, g.look, win, (Real)dp( 30 ) );
	{
		EditGlassRun wells( GLASS_WELL, g.look );
		for( Int group = 0; group < 2; group++ )
			wells.add( g.soundGroup[ group ], (Real)dp( 16 ) );
	}
	{
		// a switch that is off sinks into its group's well
		EditGlassRun off( GLASS_WELL, g.look );
		for( Int s = 0; s < GLASS_SLOTS; s++ )
			if( !GlassSound_slotOn( s ) )
				off.add( g.soundSwitch[ s ], (Real)dp( 14 ), hover == HIT_SOUND_SWITCH_FIRST + s );
	}
	{
		EditGlassRun ctrl( GLASS_BUTTON, g.look );
		const ICoord2D close = editMiddle( g.soundWinClose );
		ctrl.circle( close.x, close.y, dp( 19 ), hover == HIT_SOUND_WIN_CLOSE );
		for( Int s = 0; s < GLASS_SLOTS; s++ )
			ctrl.add( g.soundPill[ s ], (Real)dp( 17 ), hover == HIT_SOUND_PILL_FIRST + s || ( g.pick && !theEditPickFromPiece && g.pickSlot == s ) );
		ctrl.add( g.soundReset, (Real)dp( 24 ), hover == HIT_SOUND_RESET );
	}
	{
		EditGlassRun on( GLASS_ON, g.look );
		for( Int s = 0; s < GLASS_SLOTS; s++ )
			if( GlassSound_slotOn( s ) )
				on.add( g.soundSwitch[ s ], (Real)dp( 14 ), hover == HIT_SOUND_SWITCH_FIRST + s );
	}
	TheDisplay->beginBatch2D();
	editGlassSlider( g, k, g.soundVolLess, g.soundVolTrack, g.soundVolMore, GlassSound_volume() / 100.0f,
									 hover == HIT_SOUND_VOL_LESS ? -1 : ( hover == HIT_SOUND_VOL_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
	// a thin line between a group's rows, as a phone's list has them
	const Color line = GameMakeColor( 255, 255, 255, 22 );
	for( Int s = 0; s < GLASS_SLOTS; s++ )
	{
		if( s == GLASS_SLOT_PROMOTION - 1 || s == GLASS_SLOTS - 1 )
			continue;
		TheDisplay->drawFillRect( g.soundName[ s ].x, g.soundName[ s ].y + dp( 23 ), g.soundSwitch[ s ].hi.x - g.soundName[ s ].x, 1, line );
	}
	for( Int s = 0; s < GLASS_SLOTS; s++ )
		editGlassSwitchKnob( g, g.soundSwitch[ s ], GlassSound_slotOn( s ) );
	TheDisplay->endBatch2D();

	const ICoord2D close = editMiddle( g.soundWinClose );
	editGlassCross( close.x, close.y, dp( 22 ), k.ink );
	editGlassText( UnicodeString( u"Button Sounds" ), editGlassFont( u, 29.0f, 800 ), ( win.lo.x + win.hi.x ) / 2, win.lo.y + dp( 39 ), k.ink, 0 );
	editGlassText( UnicodeString( u"Volume" ), editGlassFont( u, 22.5f, 600 ), g.soundVolLabel.x, g.soundVolLabel.y, k.ink, -1 );
	UnicodeString value;
	value.format( u"%d%%", GlassSound_volume() );
	editTypedValue( g, EDIT_TYPE_SOUNDS, editVolumeField(), value, editGlassFont( u, 22.0f, 700 ), g.soundVolValue.x, g.soundVolValue.y, k.ink, 1 );
	GameFont *headerFont = editGlassFont( u, 20.0f, 800 );
	editGlassSpaced( UnicodeString( u"The bars" ), headerFont, g.soundGroupHeader[ 0 ].x, g.soundGroupHeader[ 0 ].y, k.sub, dp( 2.4f ) );
	editGlassSpaced( UnicodeString( u"Menus and windows" ), headerFont, g.soundGroupHeader[ 1 ].x, g.soundGroupHeader[ 1 ].y, k.sub, dp( 2.4f ) );
	GameFont *nameFont = editGlassFont( u, 21.5f, 600 );
	for( Int s = 0; s < GLASS_SLOTS; s++ )
	{
		editGlassText( UnicodeString( GlassSound_slotName( s ) ), nameFont, g.soundName[ s ].x, g.soundName[ s ].y,
									 GlassSound_slotOn( s ) ? k.ink : k.sub, -1 );
		editGlassSoundPillText( g, k, g.soundPill[ s ], s, g.pick && !theEditPickFromPiece && g.pickSlot == s );
	}
	const ICoord2D reset = editMiddle( g.soundReset );
	editGlassText( UnicodeString( u"Reset sounds" ), editGlassFont( u, 22.0f, 700 ), reset.x, reset.y, k.ink, 0 );
}

//-------------------------------------------------------------------------------------------------
/// the sounds' list: every sound, the part's own ticked on a blue pill, the player's own marked "yours", a play
/// button on each to only listen; at its foot, quietly, the folder they come from
//-------------------------------------------------------------------------------------------------
static void editDrawSoundPicker( const EditLayout &g, Int hover )
{
	if( !g.glass || !g.pick )
		return;
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
	const Int current = GlassSound_slotSound( g.pickSlot );
	editGlassBox( GLASS_MENU, g.look, g.pickRect, (Real)dp( 18 ) );
	{
		EditGlassRun hovered( GLASS_BUTTON, g.look );
		for( Int r = 0; r < g.pickRows; r++ )
			if( g.pickFirst + r != current && hover == HIT_PICK_ROW_FIRST + g.pickFirst + r )
				hovered.add( g.pickRow[ r ], (Real)dp( 14 ), TRUE );
	}
	for( Int r = 0; r < g.pickRows; r++ )
		if( g.pickFirst + r == current )
			editGlassBox( GLASS_ON, g.look, g.pickRow[ r ], (Real)dp( 14 ), hover == HIT_PICK_ROW_FIRST + current );
	{
		EditGlassRun play( GLASS_BUTTON, g.look );
		for( Int r = 0; r < g.pickRows; r++ )
		{
			const ICoord2D m = editMiddle( g.pickPlay[ r ] );
			play.circle( m.x, m.y, dp( 14 ), hover == HIT_PICK_PLAY_FIRST + g.pickFirst + r );
		}
	}
	TheDisplay->beginBatch2D();
	// the scroll bar, when there are more sounds than rows
	if( g.pickBar.hi.x > g.pickBar.lo.x && g.pickCount > g.pickRows )
	{
		const Real radius = ( g.pickBar.hi.x - g.pickBar.lo.x ) * 0.5f;
		editRoundFill( g.pickBar, radius, GameMakeColor( 255, 255, 255, 28 ) );
		const Int barH = g.pickBar.hi.y - g.pickBar.lo.y;
		const Int thumbH = MAX( dp( 24 ), barH * g.pickRows / MAX( 1, g.pickCount ) );
		const Int thumbY = g.pickBar.lo.y + ( barH - thumbH ) * g.pickFirst / MAX( 1, g.pickCount - g.pickRows );
		editRoundFill( editRect( g.pickBar.lo.x, thumbY, g.pickBar.hi.x - g.pickBar.lo.x, thumbH ), radius, GameMakeColor( 255, 255, 255, 110 ) );
	}
	// a thin line over the foot
	TheDisplay->drawFillRect( g.pickRect.lo.x + dp( 16 ), g.pickFolder.y - dp( 24 ), g.pickRect.hi.x - g.pickRect.lo.x - dp( 32 ), 1,
														GameMakeColor( 255, 255, 255, 26 ) );
	TheDisplay->endBatch2D();
	GameFont *font = editGlassFont( u, 20.5f, 600 );
	GameFont *currentFont = editGlassFont( u, 20.5f, 700 );
	GameFont *tagFont = editGlassFont( u, 15.0f, 700 );
	for( Int r = 0; r < g.pickRows; r++ )
	{
		const Int index = g.pickFirst + r;
		const IRegion2D &row = g.pickRow[ r ];
		const Int mid = ( row.lo.y + row.hi.y ) / 2;
		const Bool picked = index == current;
		if( picked )
			editGlassTick( editRect( row.lo.x + dp( 12 ), mid - dp( 13 ), dp( 26 ), dp( 26 ) ), k.ink );
		Int room = g.pickPlay[ r ].lo.x - dp( 10 ) - ( row.lo.x + dp( 46 ) );
		if( !GlassSound_libraryIsOwn( index ) )
		{
			// the player's own sound: a quiet "yours" before its play button
			const UnicodeString yours( u"yours" );
			editGlassText( yours, tagFont, g.pickPlay[ r ].lo.x - dp( 10 ), mid, editAlpha( (UnsignedInt)k.accent, 200 ), 1 );
			room -= editTextWidth( yours, tagFont ) + dp( 10 );
		}
		GameFont *rowFont = picked ? currentFont : font;
		editGlassText( editFit( GlassSound_libraryName( index ), rowFont, room, TRUE ), rowFont, row.lo.x + dp( 46 ), mid, k.ink, -1 );
		const ICoord2D m = editMiddle( g.pickPlay[ r ] );
		if( !editIcon( "Play", m.x + dp( 1 ), m.y, dp( 20 ), dp( 20 ), k.ink ) )
			editTriangle( m.x, m.y, dp( 7 ), 3, k.ink );
	}
	if( g.pickCount == 0 )
		editGlassText( UnicodeString( u"No sounds in the folder yet" ), font, g.pickRect.lo.x + dp( 18 ), g.pickRect.lo.y + dp( 28 ), k.sub, -1 );
	// the folder, quietly: where the player's own sounds go
	GameFont *footFont = editGlassFont( u, 16.0f, 600 );
	const Color quiet = editAlpha( (UnsignedInt)k.sub, 165 );
	const UnicodeString folderWord( u"Folder:" );
	const Int wordW = editTextWidth( folderWord, footFont ) + dp( 6 );
	editGlassText( folderWord, footFont, g.pickFolder.x, g.pickFolder.y, quiet, -1 );
	editGlassText( editFitPath( GlassSound_libraryFolder(), footFont, g.pickTextWidth - wordW ), footFont, g.pickFolder.x + wordW, g.pickFolder.y,
								 quiet, -1 );
	editGlassText( UnicodeString( u"Add your own .wav files there" ), footFont, g.pickHint.x, g.pickHint.y, editAlpha( (UnsignedInt)k.sub, 125 ), -1 );
}

/// the sounds' list for a part: opened, the folder looked in again and the part's own sound in sight; put away when
/// it was already open for that part
static void editTogglePicker( Int slot, Bool fromPiece )
{
	if( slot < 0 || ( theEditPickSlot == slot && theEditPickFromPiece == fromPiece ) )
	{
		theEditPickSlot = -1;
		return;
	}
	GlassSound_libraryRefresh();
	theEditPickSlot = slot;
	theEditPickFromPiece = fromPiece;
	theEditPickScroll = MAX( 0, GlassSound_slotSound( slot ) - (Int)EDIT_PICK_ROWS / 2 );
}

static void editDrawGridAndPieces( const EditLayout &g, Int hoverPiece )
{
	if( g.glass )
	{
		editDrawGridAndPiecesGlass( g, hoverPiece );
		return;
	}
	const EditPalette &c = *theEditColors;
	TheDisplay->beginBatch2D();
	if( HudLayout_showGrid() )
	{
		const Int spacing = editGridPixels( g.u );
		const Int cx = g.W / 2, cy = g.H / 2;
		for( Int x = cx % spacing; x <= g.W; x += spacing )
			if( x != cx )
				TheDisplay->drawFillRect( x, 0, 1, g.H, c.grid );
		for( Int y = cy % spacing; y <= g.H; y += spacing )
			if( y != cy )
				TheDisplay->drawFillRect( 0, y, g.W, 1, c.grid );
		const Int middle = MAX( 1, editPx( g.u, 2 ) );
		TheDisplay->drawFillRect( cx - middle / 2, 0, middle, g.H, c.gridMiddle );
		TheDisplay->drawFillRect( 0, cy - middle / 2, g.W, middle, c.gridMiddle );
	}
	if( theEditDrag == DRAG_PIECE )
	{
		const Int line = MAX( 1, editPx( g.u, 2 ) );
		if( theEditSnappedX )
			TheDisplay->drawFillRect( theEditSnapLineX - line / 2, 0, line, g.H, c.snap );
		if( theEditSnappedY )
			TheDisplay->drawFillRect( 0, theEditSnapLineY - line / 2, g.W, line, c.snap );
	}
	// the picked piece last, over any piece it has been laid across
	for( Int pass = 0; pass < 2; pass++ )
	{
		for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
		{
			IRegion2D r;
			const Bool picked = e == theEditSelected;
			if( picked != ( pass == 1 ) || !HudLayout_reported( e, &r ) )
				continue;
			editFill( r, picked ? c.picked : ( e == hoverPiece || theEditPiecesLit ? c.pieceHi : c.piece ) );
			if( theEditPiecesLit && !picked )
			{
				// (2026-12-05 G15) the tutorial's last step: every piece lit, breathing
				editFill( r, GameMakeColor( 255, 255, 255, editPulse( 10, 55 ) ) );
				editRim( r, MAX( 2, editPx( g.u, 3 ) ), c.pieceRim );
			}
			else
				editRim( r, picked ? MAX( 2, editPx( g.u, 3 ) ) : MAX( 1, editPx( g.u, 2 ) ), picked ? c.pickedRim : c.pieceRim );
		}
	}
	// the aspect ratio guide over everything: the biggest frame of that shape the screen holds,
	// in its middle - the whole height on a screen wider than it, the whole width on one narrower
	IRegion2D guide;
	const Bool guided = editAspectGuide( g, &guide );
	if( guided )
		editRim( guide, MAX( 2, editPx( g.u, 3 ) ), c.aspect );
	TheDisplay->endBatch2D();

	// every piece says what it is for as long as Edit Mode is up (2026-12-01), the picked one in its
	// own colour and last, over any name it lies across.  A name wider than its box is set smaller, down to a
	// size still read easily, and past that it reaches beyond the box
	for( Int pass = 0; pass < 2; pass++ )
	{
		for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
		{
			IRegion2D r;
			const Bool picked = e == theEditSelected;
			if( picked != ( pass == 1 ) || !HudLayout_reported( e, &r ) || editPieceHidden( e ) )
				continue;
			const UnicodeString name( HudLayout_label( e ) );
			GameFont *nameFont = NULL;
			for( Int size = 19; size >= 11; size-- )
			{
				nameFont = editFont( g.u, size, TRUE );
				Int w = 0, h = 0;
				editTextSize( name, nameFont, 0, &w, &h );
				if( w <= ( r.hi.x - r.lo.x ) - editPx( g.u, 8 ) && h <= ( r.hi.y - r.lo.y ) + editPx( g.u, 4 ) )
					break;
			}
			const Color color = picked ? GameMakeColor( 255, 246, 214, 255 )
				: ( e == hoverPiece ? GameMakeColor( 255, 255, 255, 255 ) : GameMakeColor( 222, 234, 246, 255 ) );
			editOutlinedText( name, nameFont, ( r.lo.x + r.hi.x ) / 2, ( r.lo.y + r.hi.y ) / 2, color );
		}
	}

	// ...and what it is, in its top left corner: the shape, and the pixels it covers of this screen
	if( guided )
	{
		UnicodeString text;
		text.format( u"%s  -  %d x %d", theEditAspects[ theEditAspect ].name, guide.hi.x - guide.lo.x, guide.hi.y - guide.lo.y );
		GameFont *font = editFont( g.u, 16, TRUE );
		Int tw = 0, th = 0;
		editTextSize( text, font, 0, &tw, &th );
		const Int pad = editPx( g.u, 8 ), in = MAX( 2, editPx( g.u, 3 ) ) + editPx( g.u, 6 );
		const IRegion2D back = editRect( guide.lo.x + in, guide.lo.y + in, tw + 2 * pad, th + pad );
		TheDisplay->beginBatch2D();
		editFill( back, GameMakeColor( 12, 10, 6, 210 ) );
		editRim( back, 1, c.aspect );
		TheDisplay->endBatch2D();
		editText( text, font, back.lo.x + pad, ( back.lo.y + back.hi.y ) / 2, c.aspect, -1 );
	}
}

static void editDrawMain( const EditLayout &g, Int hover )
{
	if( g.glass )
	{
		editDrawMainGlass( g, hover );
		return;
	}
	const EditPalette &c = *theEditColors;
	const Bool dirty = HudLayout_isDirty();
	GameFont *titleFont = editFont( g.u, 19, TRUE );
	GameFont *font = editFont( g.u, 16, FALSE );
	GameFont *smallFont = editFont( g.u, 14, FALSE );	// not 'small': a Windows header makes that 'char'

	TheDisplay->beginBatch2D();
	editDrawWindow( g, g.main, &g.title );
	editDrawClose( g, g.close, hover == HIT_MAIN_CLOSE );
	// the layout's dropdown: a field, and WoW's gold arrow button at its end
	editFill( g.layoutBox, c.field );
	editRim( g.layoutBox, 1, hover == HIT_LAYOUT ? c.gold : c.fieldRim );
	const Int ab = g.layoutBox.hi.y - g.layoutBox.lo.y - editPx( g.u, 6 );
	const IRegion2D arrow = editRect( g.layoutBox.hi.x - ab - editPx( g.u, 3 ), g.layoutBox.lo.y + editPx( g.u, 3 ), ab, ab );
	editFill( arrow, GameMakeColor( 40, 30, 6, 255 ) );
	editRim( arrow, 1, c.gold );
	editTriangle( ( arrow.lo.x + arrow.hi.x ) / 2, ( arrow.lo.y + arrow.hi.y ) / 2 + editPx( g.u, 1 ), editPx( g.u, 6 ), 1, c.gold );
	// the bar style's dropdown, the same field and arrow
	editFill( g.styleBox, c.field );
	editRim( g.styleBox, 1, hover == HIT_STYLE || theEditStyleOpen ? c.gold : c.fieldRim );
	const IRegion2D styleArrow = editRect( g.styleBox.hi.x - ab - editPx( g.u, 3 ), g.styleBox.lo.y + editPx( g.u, 3 ), ab, ab );
	editFill( styleArrow, GameMakeColor( 40, 30, 6, 255 ) );
	editRim( styleArrow, 1, c.gold );
	editTriangle( ( styleArrow.lo.x + styleArrow.hi.x ) / 2, ( styleArrow.lo.y + styleArrow.hi.y ) / 2 + editPx( g.u, 1 ), editPx( g.u, 6 ),
								theEditStyleOpen ? 0 : 1, c.gold );
	// (2026-12-11 G23) the HUD's font's dropdown, the same field and arrow
	editFill( g.fontBox, c.field );
	editRim( g.fontBox, 1, hover == HIT_FONT || theEditFontOpen ? c.gold : c.fieldRim );
	const IRegion2D fontArrow = editRect( g.fontBox.hi.x - ab - editPx( g.u, 3 ), g.fontBox.lo.y + editPx( g.u, 3 ), ab, ab );
	editFill( fontArrow, GameMakeColor( 40, 30, 6, 255 ) );
	editRim( fontArrow, 1, c.gold );
	editTriangle( ( fontArrow.lo.x + fontArrow.hi.x ) / 2, ( fontArrow.lo.y + fontArrow.hi.y ) / 2 + editPx( g.u, 1 ), editPx( g.u, 6 ),
								theEditFontOpen ? 0 : 1, c.gold );
	// the aspect ratio guide's dropdown, the same field and arrow
	editFill( g.aspectBox, c.field );
	editRim( g.aspectBox, 1, hover == HIT_ASPECT || theEditAspectOpen ? c.gold : c.fieldRim );
	const Int aab = g.aspectBox.hi.y - g.aspectBox.lo.y - editPx( g.u, 6 );
	const IRegion2D aspectArrow = editRect( g.aspectBox.hi.x - aab - editPx( g.u, 3 ), g.aspectBox.lo.y + editPx( g.u, 3 ), aab, aab );
	editFill( aspectArrow, GameMakeColor( 40, 30, 6, 255 ) );
	editRim( aspectArrow, 1, c.gold );
	editTriangle( ( aspectArrow.lo.x + aspectArrow.hi.x ) / 2, ( aspectArrow.lo.y + aspectArrow.hi.y ) / 2 + editPx( g.u, 1 ), editPx( g.u, 6 ),
								theEditAspectOpen ? 0 : 1, c.gold );
	editDrawBox( g, g.noTutorials, theEditNoTutorials, FALSE, hover == HIT_NO_TUTORIALS );
	editDrawBox( g, g.showGrid, HudLayout_showGrid(), FALSE, hover == HIT_SHOW_GRID );
	const Real gridT = (Real)( HudLayout_gridSpacing() - HUD_GRID_MIN ) / ( HUD_GRID_MAX - HUD_GRID_MIN );
	editDrawSliderShape( g, g.gridLess, g.gridTrack, g.gridMore, gridT, hover == HIT_GRID_LESS ? -1 : ( hover == HIT_GRID_MORE ? 1 : 0 ) );
	editDrawBox( g, g.snap, HudLayout_snap(), FALSE, hover == HIT_SNAP );
	editDrawBox( g, g.advanced, theEditAdvanced, FALSE, hover == HIT_ADVANCED );
	if( g.list )
	{
		editRim( g.listBox, 1, GameMakeColor( 70, 86, 104, 255 ) );
		for( Int r = 0; r < g.rows; r++ )
		{
			const Int piece = g.row[ r ].piece;
			const Bool locked = editAlwaysShown( piece );
			editDrawBox( g, g.row[ r ].check, editPieceTicked( piece ), locked, hover == HIT_SHOW_PIECE_FIRST + piece );
		}
	}
	const Int triX = g.collapse.hi.x - editPx( g.u, 26 );
	editTriangle( triX, ( g.collapse.lo.y + g.collapse.hi.y ) / 2, editPx( g.u, 6 ), g.list ? 0 : 1, c.gold );
	editDrawButtonShape( g, g.revertAll, dirty, dirty && hover == HIT_REVERT_ALL, dirty && theEditPressed == HIT_REVERT_ALL );
	editDrawButtonShape( g, g.save, dirty, dirty && hover == HIT_SAVE, dirty && theEditPressed == HIT_SAVE );
	// the "i" that plays the tutorial again, on the window's corner as WoW has it
	const Int ir = ( g.info.hi.x - g.info.lo.x ) / 2;
	const Int icx = ( g.info.lo.x + g.info.hi.x ) / 2, icy = ( g.info.lo.y + g.info.hi.y ) / 2;
	editCircle( icx, icy, ir, GameMakeColor( 60, 40, 4, 255 ) );
	editCircle( icx, icy, ir - MAX( 2, editPx( g.u, 2 ) ), hover == HIT_INFO ? GameMakeColor( 255, 220, 90, 255 ) : c.gold );
	TheDisplay->endBatch2D();

	editText( UnicodeString( u"HUD Edit Mode" ), titleFont, ( g.title.lo.x + g.title.hi.x ) / 2, ( g.title.lo.y + g.title.hi.y ) / 2, c.text, 0 );
	editText( UnicodeString( u"i" ), editFont( g.u, 20, TRUE ), icx, icy, GameMakeColor( 40, 26, 0, 255 ), 0 );
	editText( UnicodeString( u"Layout:" ), smallFont, g.layoutLabel.x, g.layoutLabel.y - editPx( g.u, 4 ), c.gold, -1 );
	editText( UnicodeString( HudLayout_isPreset() ? u"Classic + (Preset)" : u"Custom" ), font, g.layoutBox.lo.x + editPx( g.u, 10 ),
						( g.layoutBox.lo.y + g.layoutBox.hi.y ) / 2, c.text, -1 );
	editText( UnicodeString( u"Don't show tutorials" ), smallFont, g.noTutorials.hi.x + editPx( g.u, 10 ),
						( g.noTutorials.lo.y + g.noTutorials.hi.y ) / 2, c.text, -1 );
	editText( UnicodeString( u"Show Grid" ), font, g.showGrid.hi.x + editPx( g.u, 12 ), ( g.showGrid.lo.y + g.showGrid.hi.y ) / 2, c.text, -1 );
	UnicodeString spacing;
	spacing.format( u"%d", HudLayout_gridSpacing() );
	editTypedValue( g, EDIT_TYPE_MAIN, editGridField(), spacing, font, g.gridValue.x, g.gridValue.y, c.gold, -1 );		// (2026-12-04) typed
	editText( UnicodeString( u"Aspect Ratio Guide:" ), font, g.aspectLabel.x, g.aspectLabel.y, c.text, -1 );
	editText( UnicodeString( theEditAspects[ theEditAspect ].name ), font, g.aspectBox.lo.x + editPx( g.u, 10 ),
						( g.aspectBox.lo.y + g.aspectBox.hi.y ) / 2, theEditAspect > 0 ? c.aspect : c.text, -1 );
	editText( UnicodeString( u"Snap to Elements" ), font, g.snap.hi.x + editPx( g.u, 12 ), ( g.snap.lo.y + g.snap.hi.y ) / 2, c.text, -1 );
	editText( UnicodeString( u"Advanced Options" ), font, g.advanced.hi.x + editPx( g.u, 12 ), ( g.advanced.lo.y + g.advanced.hi.y ) / 2, c.text, -1 );
	editText( UnicodeString( u"Bar Style:" ), font, g.styleLabel.x, g.styleLabel.y, c.gold, -1 );
	editText( HudStyle_name( HudStyle_chosen() ), font, g.styleBox.lo.x + editPx( g.u, 10 ), ( g.styleBox.lo.y + g.styleBox.hi.y ) / 2, c.text, -1 );
	editText( UnicodeString( u"Font:" ), font, g.fontLabel.x, g.fontLabel.y, c.gold, -1 );		// (G23)
	editText( UnicodeString( GlassFont_familyName( HudFont_chosen() ) ), font, g.fontBox.lo.x + editPx( g.u, 10 ),
						( g.fontBox.lo.y + g.fontBox.hi.y ) / 2, c.text, -1 );
	// the colours: the profile's name, and each colour's swatch and name; a click steps each on
	{
		editText( UnicodeString( u"Colours:" ), font, g.colorLabel.x, g.colorLabel.y, c.gold, -1 );
		GameFont *colorFont = editFont( g.u, 14, FALSE );
		const IRegion2D *boxes[ 2 ] = { &g.colorProfile, &g.colorTheme };
		const Int hits[ 2 ] = { HIT_COLOR_PROFILE, HIT_COLOR_THEME };
		for( Int b = 0; b < 2; b++ )
		{
			const IRegion2D &box = *boxes[ b ];
			editFill( box, c.field );
			editRim( box, 1, hover == hits[ b ] ? c.gold : c.fieldRim );
			const Int midY = ( box.lo.y + box.hi.y ) / 2;
			Int textX = box.lo.x + editPx( g.u, 8 );
			UnicodeString name;
			if( b == 0 )
				name = UnicodeString( HudColor_profileName( HudColor_profile() ) );
			else
			{
				// the swatch: the colour picked, or the side's own
				const Int kind = HUD_COLOR_THEME;
				const Int pick = HudColor_choice( kind );
				Int r = 0, gg = 0, bb = 0;
				Color swatch;
				if( HudColor_rgb( kind, pick, &r, &gg, &bb ) )
					swatch = GameMakeColor( r, gg, bb, 255 );
				else
					swatch = HudTheme_color( 0, 255 );
				const Int sw = editPx( g.u, 16 );
				const IRegion2D chip = editRect( textX, midY - sw / 2, sw, sw );
				editFill( chip, swatch );
				editRim( chip, 1, GameMakeColor( 0, 0, 0, 255 ) );
				textX = chip.hi.x + editPx( g.u, 6 );
				name.format( u"Theme: %ls", HudColor_name( kind, pick ) );
				// (2026-12-04) its code at the box's right end, typed with a click; the name in the room before it
				const Int room = box.hi.x - editPx( g.u, 6 + 5 + 6 ) - editTextWidth( HudTyping_colourCode( HudColor_shownRgb( kind ) ), colorFont )
					- textX;
				if( editTextWidth( name, colorFont ) > room )
					name = UnicodeString( HudColor_name( kind, pick ) );
				name = editFit( name, colorFont, room, FALSE );
				editTypedColour( g, EDIT_TYPE_MAIN, box, editThemeCodeField(), FALSE );
			}
			editText( name, colorFont, textX, midY, hover == hits[ b ] ? c.gold : c.text, -1 );
		}
	}
	if( g.list )
	{
		for( Int h = 0; h < g.headers; h++ )
			editText( UnicodeString( g.headerText[ h ] ), font, g.headerAt[ h ].x, g.headerAt[ h ].y, c.gold, -1 );
		for( Int r = 0; r < g.rows; r++ )
		{
			const Int piece = g.row[ r ].piece;
			editText( UnicodeString( HudLayout_label( piece ) ), font, g.row[ r ].check.hi.x + editPx( g.u, 12 ),
								( g.row[ r ].check.lo.y + g.row[ r ].check.hi.y ) / 2, editAlwaysShown( piece ) ? c.textDim : c.text, -1 );
		}
	}
	editText( UnicodeString( g.list ? u"Collapse options" : u"Expand options" ), font, triX - editPx( g.u, 14 ),
						( g.collapse.lo.y + g.collapse.hi.y ) / 2, hover == HIT_COLLAPSE ? c.lime : c.text, 1 );
	editText( UnicodeString( u"Revert All Changes" ), font, ( g.revertAll.lo.x + g.revertAll.hi.x ) / 2,
						( g.revertAll.lo.y + g.revertAll.hi.y ) / 2, !dirty ? c.textDim : ( hover == HIT_REVERT_ALL ? c.lime : c.gold ), 0 );
	editText( UnicodeString( u"Save" ), font, ( g.save.lo.x + g.save.hi.x ) / 2, ( g.save.lo.y + g.save.hi.y ) / 2,
						!dirty ? c.textDim : ( hover == HIT_SAVE ? c.lime : c.gold ), 0 );

	// the layout's open list, over everything under it
	if( theEditLayoutOpen )
	{
		TheDisplay->beginBatch2D();
		for( Int i = 0; i < 2; i++ )
		{
			editFill( g.layoutItem[ i ], hover == HIT_LAYOUT_PRESET + i ? c.buttonHi : c.field );
			editRim( g.layoutItem[ i ], 1, c.fieldRim );
		}
		TheDisplay->endBatch2D();
		editText( UnicodeString( u"Classic + (Preset)" ), font, g.layoutItem[ 0 ].lo.x + editPx( g.u, 10 ),
							( g.layoutItem[ 0 ].lo.y + g.layoutItem[ 0 ].hi.y ) / 2, HudLayout_isPreset() ? c.gold : c.text, -1 );
		editText( UnicodeString( u"Custom" ), font, g.layoutItem[ 1 ].lo.x + editPx( g.u, 10 ),
							( g.layoutItem[ 1 ].lo.y + g.layoutItem[ 1 ].hi.y ) / 2, HudLayout_isPreset() ? c.text : c.gold, -1 );
	}

	// the bar style's open list: each bar's name, and who made it under it
	if( theEditStyleOpen )
	{
		const Int chosen = HudStyle_chosen();
		TheDisplay->beginBatch2D();
		for( Int i = 0; i < g.styleItems; i++ )
		{
			editFill( g.styleItem[ i ], hover == HIT_STYLE_FIRST + i ? c.buttonHi : c.field );
			editRim( g.styleItem[ i ], i == chosen ? MAX( 2, editPx( g.u, 2 ) ) : 1, i == chosen ? c.gold : c.fieldRim );
		}
		TheDisplay->endBatch2D();
		GameFont *creditFont = editFont( g.u, 12, FALSE );
		for( Int i = 0; i < g.styleItems; i++ )
		{
			const IRegion2D &item = g.styleItem[ i ];
			const Int h = item.hi.y - item.lo.y;
			editText( HudStyle_name( i ), font, item.lo.x + editPx( g.u, 12 ), item.lo.y + h * 34 / 100,
								hover == HIT_STYLE_FIRST + i ? c.lime : ( i == chosen ? c.gold : c.text ), -1 );
			editText( HudStyle_credits( i ), creditFont, item.lo.x + editPx( g.u, 12 ), item.lo.y + h * 72 / 100, c.textDim, -1 );
		}
	}

	// (2026-12-11 G23) the HUD's font's open list: each family's name in that family (the default's in the plain
	// look's own Arial)
	if( theEditFontOpen )
	{
		const Int chosen = HudFont_chosen();
		TheDisplay->beginBatch2D();
		for( Int i = 0; i < g.fontItems; i++ )
		{
			editFill( g.fontItem[ i ], hover == HIT_FONT_FIRST + i ? c.buttonHi : c.field );
			editRim( g.fontItem[ i ], i == chosen ? MAX( 2, editPx( g.u, 2 ) ) : 1, i == chosen ? c.gold : c.fieldRim );
		}
		TheDisplay->endBatch2D();
		const Int points = MAX( 8, REAL_TO_INT_FLOOR( 14.0f * g.u + 0.5f ) );
		for( Int i = 0; i < g.fontItems; i++ )
		{
			const IRegion2D &item = g.fontItem[ i ];
			GameFont *own = i == 0 ? TheFontLibrary->getFont( AsciiString( "Arial" ), points, FALSE ) : GlassFont_getIn( i, points / 0.75f, 400 );
			editText( UnicodeString( GlassFont_familyName( i ) ), own != NULL ? own : font, item.lo.x + editPx( g.u, 12 ),
								( item.lo.y + item.hi.y ) / 2, hover == HIT_FONT_FIRST + i ? c.lime : ( i == chosen ? c.gold : c.text ), -1 );
		}
	}

	// the aspect ratio guide's open list, over everything under it
	if( theEditAspectOpen )
	{
		TheDisplay->beginBatch2D();
		for( Int i = 0; i < EDIT_ASPECT_ITEMS; i++ )
		{
			editFill( g.aspectItem[ i ], hover == HIT_ASPECT_FIRST + i ? c.buttonHi : c.field );
			editRim( g.aspectItem[ i ], 1, i == theEditAspect ? c.gold : c.fieldRim );
		}
		TheDisplay->endBatch2D();
		for( Int i = 0; i < EDIT_ASPECT_ITEMS; i++ )
			editText( UnicodeString( theEditAspects[ i ].name ), font, g.aspectItem[ i ].lo.x + editPx( g.u, 10 ),
								( g.aspectItem[ i ].lo.y + g.aspectItem[ i ].hi.y ) / 2,
								hover == HIT_ASPECT_FIRST + i ? c.lime : ( i == theEditAspect ? c.gold : c.text ), -1 );
	}

	// the "i" says what it is when the pointer rests on it, as WoW's small tooltips do
	if( hover == HIT_INFO )
	{
		const UnicodeString label( u"Information" );
		Int tw = 0, th = 0;
		editTextSize( label, smallFont, 0, &tw, &th );
		const Int pad = editPx( g.u, 8 );
		const IRegion2D tip = editRect( g.info.hi.x + editPx( g.u, 6 ), g.info.lo.y + ( g.info.hi.y - g.info.lo.y - th - pad ) / 2,
																		tw + 2 * pad, th + pad );
		TheDisplay->beginBatch2D();
		editFill( tip, c.tip );
		editRim( tip, 1, c.tipRim );
		TheDisplay->endBatch2D();
		editText( label, smallFont, tip.lo.x + pad, ( tip.lo.y + tip.hi.y ) / 2, c.text, -1 );
	}
}

static void editDrawFitted( const Image *image, const IRegion2D &box );

static void editDrawPieceWindow( const EditLayout &g, Int hover )
{
	if( !g.piece )
		return;
	if( g.glass )
	{
		editDrawPieceWindowGlass( g, hover );
		return;
	}
	const EditPalette &c = *theEditColors;
	GameFont *titleFont = editFont( g.u, 18, TRUE );
	GameFont *font = editFont( g.u, 16, FALSE );
	const HudPlacement place = HudLayout_get( theEditSelected );
	const Bool canRevert = HudLayout_elementDirty( theEditSelected );
	const Bool canReset = place.x != 0.0f || place.y != 0.0f || HudSlideButton_alongMoved( HudSlideButton_ofElement( theEditSelected ) );

	TheDisplay->beginBatch2D();
	editDrawWindow( g, g.pieceWin, &g.pieceTitle );
	editDrawClose( g, g.pieceClose, hover == HIT_PIECE_CLOSE );
	const Real sizeT = ( place.scale * 100.0f - HUD_SIZE_MIN_PERCENT ) / ( HUD_SIZE_MAX_PERCENT - HUD_SIZE_MIN_PERCENT );
	editDrawSliderShape( g, g.sizeLess, g.sizeTrack, g.sizeMore, sizeT, hover == HIT_SIZE_LESS ? -1 : ( hover == HIT_SIZE_MORE ? 1 : 0 ) );
	const Real dropSpan = (Real)( HUD_DROP_MAX_PERCENT - HUD_DROP_MIN_PERCENT );
	if( g.dropRow )
		editDrawSliderShape( g, g.dropLess, g.dropTrack, g.dropMore, ( HudDrop_percent( editDropOf( theEditSelected ) ) - HUD_DROP_MIN_PERCENT ) / dropSpan,
												 hover == HIT_DROP_LESS ? -1 : ( hover == HIT_DROP_MORE ? 1 : 0 ) );
	if( g.dropAllRow )
		editDrawSliderShape( g, g.dropAllLess, g.dropAllTrack, g.dropAllMore, ( HudDrop_percent( HUD_DROP_ALL ) - HUD_DROP_MIN_PERCENT ) / dropSpan,
												 hover == HIT_DROP_ALL_LESS ? -1 : ( hover == HIT_DROP_ALL_MORE ? 1 : 0 ) );
	if( g.swRows )
	{
		editDrawSliderShape( g, g.swCellsLess, g.swCellsTrack, g.swCellsMore,
												 ( HudSuperweapons_cells() - 1 ) / (Real)( HUD_SUPERWEAPON_CELLS_MAX - 1 ),
												 hover == HIT_SW_CELLS_LESS ? -1 : ( hover == HIT_SW_CELLS_MORE ? 1 : 0 ) );
		// (2026-12-04) Per Row, Rows, Padding
		editDrawSliderShape( g, g.swColsLess, g.swColsTrack, g.swColsMore,
												 ( HudSuperweapons_columns() - 1 ) / (Real)( HUD_SUPERWEAPON_COLUMNS_MAX - 1 ),
												 hover == HIT_SW_COLUMNS_LESS ? -1 : ( hover == HIT_SW_COLUMNS_MORE ? 1 : 0 ) );
		editDrawSliderShape( g, g.swRowsLess, g.swRowsTrack, g.swRowsMore,
												 ( HudSuperweapons_rows() - 1 ) / (Real)( HUD_SUPERWEAPON_ROWS_MAX - 1 ),
												 hover == HIT_SW_ROWS_LESS ? -1 : ( hover == HIT_SW_ROWS_MORE ? 1 : 0 ) );
		editDrawSliderShape( g, g.swPadLess, g.swPadTrack, g.swPadMore, HudSuperweapons_padding() / (Real)HUD_SUPERWEAPON_PADDING_MAX,
												 hover == HIT_SW_PAD_LESS ? -1 : ( hover == HIT_SW_PAD_MORE ? 1 : 0 ) );
		const Int ar = editPx( g.u, 7 );
		editTriangle( ( g.swCountLess.lo.x + g.swCountLess.hi.x ) / 2, ( g.swCountLess.lo.y + g.swCountLess.hi.y ) / 2, ar, 2,
									hover == HIT_SW_COUNT_LESS ? theEditColors->gold : theEditColors->text );
		editTriangle( ( g.swCountMore.lo.x + g.swCountMore.hi.x ) / 2, ( g.swCountMore.lo.y + g.swCountMore.hi.y ) / 2, ar, 3,
									hover == HIT_SW_COUNT_MORE ? theEditColors->gold : theEditColors->text );
		// (G67) the voice's name: a button, the voice menu beside the window
		editDrawButtonShape( g, g.swVoiceName, TRUE, hover == HIT_SW_VOICE_NAME || theEditVoiceMenuFor == EDIT_VOICE_FOR_SUPERWEAPONS,
												 theEditPressed == HIT_SW_VOICE_NAME );
		// (2026-12-05 G11) the voice's arrows, as the countdown's
		editTriangle( ( g.swVoiceLess.lo.x + g.swVoiceLess.hi.x ) / 2, ( g.swVoiceLess.lo.y + g.swVoiceLess.hi.y ) / 2, ar, 2,
									hover == HIT_SW_VOICE_LESS ? theEditColors->gold : theEditColors->text );
		editTriangle( ( g.swVoiceMore.lo.x + g.swVoiceMore.hi.x ) / 2, ( g.swVoiceMore.lo.y + g.swVoiceMore.hi.y ) / 2, ar, 3,
									hover == HIT_SW_VOICE_MORE ? theEditColors->gold : theEditColors->text );
		// (G11) the Play button (a square while it plays), and the playhead's track as a slider's, its knob where it is
		const Int playFrom = HudSuperweapons_countdown();
		const Bool playing = SuperweaponCountdown_previewPlaying();
		editDrawButtonShape( g, g.swPlay, playFrom > 0, playFrom > 0 && hover == HIT_SW_PLAY, playing );
		const ICoord2D playMid = editMiddle( g.swPlay );
		if( playing )
			editFill( editRect( playMid.x - editPx( g.u, 5 ), playMid.y - editPx( g.u, 5 ), 2 * editPx( g.u, 5 ), 2 * editPx( g.u, 5 ) ),
								theEditColors->gold );
		else
			editTriangle( playMid.x + editPx( g.u, 1 ), playMid.y, editPx( g.u, 7 ), 3, playFrom > 0 ? theEditColors->gold : theEditColors->textDim );
		editFill( g.swPlayTrack, theEditColors->field );
		const Real playAt = SuperweaponCountdown_previewAt( NULL );
		const Int knobX = g.swPlayTrack.lo.x + REAL_TO_INT_FLOOR( ( g.swPlayTrack.hi.x - g.swPlayTrack.lo.x ) * playAt + 0.5f );
		IRegion2D played = g.swPlayTrack;
		played.hi.x = knobX;
		editFill( played, theEditColors->fieldFill );
		editRim( g.swPlayTrack, 1, theEditColors->fieldRim );
		if( playFrom > 0 )
		{
			const Int knobY = ( g.swPlayTrack.lo.y + g.swPlayTrack.hi.y ) / 2;
			editDiamond( knobX, knobY, editPx( g.u, 8 ), GameMakeColor( 20, 24, 30, 255 ) );
			editDiamond( knobX, knobY, editPx( g.u, 6 ), GameMakeColor( 214, 222, 232, 255 ) );
		}
		// (2026-12-05; G11 a menu) Count for's button, its arrow pointing where the menu opens
		editDrawButtonShape( g, g.swForButton, TRUE, hover == HIT_SW_FOR_BUTTON || theEditCountForMenuOpen, theEditPressed == HIT_SW_FOR_BUTTON );
		const Bool forMenuLeft = g.countForMenu && g.countForMenuWin.hi.x <= g.pieceWin.lo.x;
		editTriangle( g.swForButton.hi.x - editPx( g.u, 14 ), ( g.swForButton.lo.y + g.swForButton.hi.y ) / 2, editPx( g.u, 7 ), forMenuLeft ? 2 : 3,
									theEditColors->gold );
	}
	if( g.alarmRows )
	{
		// the alarm's preview box, Default, its two colour slides and the hook to the other alarm
		editFill( g.alarmPreview, GameMakeColor( 6, 8, 12, 235 ) );
		editRim( g.alarmPreview, 1, theEditColors->fieldRim );
		const Bool own = HudAlarm_isOwn( g.alarm );
		editDrawButtonShape( g, g.alarmDefault, !own, !own && hover == HIT_ALARM_DEFAULT, !own && theEditPressed == HIT_ALARM_DEFAULT );
		editDrawColorSlide( g, g.alarmHueLess, g.alarmHueTrack, g.alarmHueMore, HudAlarm_hue( g.alarm ) / 360.0f,
												hover == HIT_ALARM_HUE_LESS ? -1 : ( hover == HIT_ALARM_HUE_MORE ? 1 : 0 ), TRUE, 0 );
		editDrawColorSlide( g, g.alarmShadeLess, g.alarmShadeTrack, g.alarmShadeMore, HudAlarm_shade( g.alarm ),
												hover == HIT_ALARM_SHADE_LESS ? -1 : ( hover == HIT_ALARM_SHADE_MORE ? 1 : 0 ), FALSE, HudAlarm_hue( g.alarm ) );
		editDrawBox( g, g.alarmLink, HudAlarm_linked(), FALSE, hover == HIT_ALARM_LINK );
	}
	if( g.slideRows )
	{
		// (hud3, picture 7) the button's preview box, Default, its two colour slides and the tick to follow the theme
		editFill( g.slidePreview, GameMakeColor( 6, 8, 12, 235 ) );
		editRim( g.slidePreview, 1, theEditColors->fieldRim );
		const Bool follows = HudSlideButton_followsTheme( g.slide );
		editDrawButtonShape( g, g.slideDefault, !follows, !follows && hover == HIT_SLIDE_DEFAULT, !follows && theEditPressed == HIT_SLIDE_DEFAULT );
		editDrawColorSlide( g, g.slideHueLess, g.slideHueTrack, g.slideHueMore, HudSlideButton_hue( g.slide ) / 360.0f,
												hover == HIT_SLIDE_HUE_LESS ? -1 : ( hover == HIT_SLIDE_HUE_MORE ? 1 : 0 ), TRUE, 0 );
		editDrawColorSlide( g, g.slideShadeLess, g.slideShadeTrack, g.slideShadeMore, HudSlideButton_shade( g.slide ),
												hover == HIT_SLIDE_SHADE_LESS ? -1 : ( hover == HIT_SLIDE_SHADE_MORE ? 1 : 0 ), FALSE, HudSlideButton_hue( g.slide ) );
		editDrawBox( g, g.slideTheme, follows, FALSE, hover == HIT_SLIDE_THEME );
	}
	if( g.glassColourRows )
	{
		// (2026-12-11 G29) the bar's own colour: a swatch of it in its box, Default, its two colour slides
		editFill( g.glassColourPreview, GameMakeColor( 6, 8, 12, 235 ) );
		editRim( g.glassColourPreview, 1, theEditColors->fieldRim );
		IRegion2D swatch = g.glassColourPreview;
		swatch.lo.x += editPx( g.u, 6 );
		swatch.lo.y += editPx( g.u, 6 );
		swatch.hi.x -= editPx( g.u, 6 );
		swatch.hi.y -= editPx( g.u, 6 );
		editFill( swatch, HudGlass_colourSwatch( theEditSelected ) );
		const Bool own = HudGlass_colour( theEditSelected ) < 0;
		editDrawButtonShape( g, g.glassColourNone, !own, !own && hover == HIT_GLASS_COLOUR_NONE, !own && theEditPressed == HIT_GLASS_COLOUR_NONE );
		editDrawColorSlide( g, g.glassColourHueLess, g.glassColourHueTrack, g.glassColourHueMore, HudGlass_colourHue( theEditSelected ) / 360.0f,
												hover == HIT_GLASS_COLOUR_HUE_LESS ? -1 : ( hover == HIT_GLASS_COLOUR_HUE_MORE ? 1 : 0 ), TRUE, 0 );
		editDrawColorSlide( g, g.glassColourShadeLess, g.glassColourShadeTrack, g.glassColourShadeMore, HudGlass_colourShade( theEditSelected ),
												hover == HIT_GLASS_COLOUR_SHADE_LESS ? -1 : ( hover == HIT_GLASS_COLOUR_SHADE_MORE ? 1 : 0 ), FALSE,
												HudGlass_colourHue( theEditSelected ) );
	}
	for( Int p = 0; p < EDIT_PAIRS; p++ )
	{
		// (G61) a pair of colours: its box with the two swatches (the picked one framed in gold), Default, the picked one's slides
		if( !g.pairRows[ p ] )
			continue;
		const Int base = HIT_PAIR_FIRST + p * EDIT_PAIR_HITS, which = theEditPairWhich[ p ];
		editFill( g.pairPreview[ p ], GameMakeColor( 6, 8, 12, 235 ) );
		editRim( g.pairPreview[ p ], 1, theEditColors->fieldRim );
		for( Int w = 0; w < 2; w++ )
		{
			const Int rgb = editPairShown( p, w );
			editFill( g.pairSwatch[ p ][ w ], GameMakeColor( ( rgb >> 16 ) & 255, ( rgb >> 8 ) & 255, rgb & 255, 255 ) );
			editRim( g.pairSwatch[ p ][ w ], which == w ? 2 : 1,
							 which == w ? theEditColors->gold : ( hover == base + PAIR_HIT_SWATCH + w ? theEditColors->lime : theEditColors->fieldRim ) );
		}
		const Bool own = editPairAnyOwn( p );
		editDrawButtonShape( g, g.pairDefault[ p ], own, own && hover == base + PAIR_HIT_DEFAULT, own && theEditPressed == base + PAIR_HIT_DEFAULT );
		editDrawColorSlide( g, g.pairHueLess[ p ], g.pairHueTrack[ p ], g.pairHueMore[ p ], editPairHue( p, which ) / 360.0f,
												hover == base + PAIR_HIT_HUE_LESS ? -1 : ( hover == base + PAIR_HIT_HUE_MORE ? 1 : 0 ), TRUE, 0 );
		editDrawColorSlide( g, g.pairShadeLess[ p ], g.pairShadeTrack[ p ], g.pairShadeMore[ p ], editPairShade( p, which ),
												hover == base + PAIR_HIT_SHADE_LESS ? -1 : ( hover == base + PAIR_HIT_SHADE_MORE ? 1 : 0 ), FALSE, editPairHue( p, which ) );
	}
	if( g.gaugeRows )
	{
		// (G61) the gauge's ticks, slides and choices' arrows
		const Int ar = editPx( g.u, 7 );
		for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
		{
			if( !g.gaugeShown[ r ] )
				continue;
			const Int kind = editGaugeInfo( r ).kind, base = HIT_GAUGE_FIRST + 3 * r;
			if( kind == GAUGE_KIND_TICK )
				editDrawBox( g, g.gaugeLess[ r ], editGaugeGet( r ) != 0, FALSE, hover == base );
			else if( kind == GAUGE_KIND_SLIDE )
				editDrawSliderShape( g, g.gaugeLess[ r ], g.gaugeTrack[ r ], g.gaugeMore[ r ], editGaugeAt( r ),
														 hover == base ? -1 : ( hover == base + 2 ? 1 : 0 ) );
			else
			{
				if( g.gaugeVoice && r == GAUGE_ROW_VOICE )		// (G67) its name: a button, the voice menu beside the window
					editDrawButtonShape( g, g.gaugeVoiceName, TRUE, hover == HIT_GAUGE_VOICE_NAME || theEditVoiceMenuFor == EDIT_VOICE_FOR_STRIKE,
															 theEditPressed == HIT_GAUGE_VOICE_NAME );
				const ICoord2D l = editMiddle( g.gaugeLess[ r ] ), m = editMiddle( g.gaugeMore[ r ] );
				editTriangle( l.x, l.y, ar, 2, hover == base ? theEditColors->gold : theEditColors->text );
				editTriangle( m.x, m.y, ar, 3, hover == base + 2 ? theEditColors->gold : theEditColors->text );
			}
		}
		if( g.gaugeVoice )
		{
			// (G68) its Preview, as the Superweapon Timers' window has it: the Play button (a square while it plays), and the
			// playhead's track as a slider's, its knob where it is
			const Bool playing = StrikeVoice_previewPlaying();
			editDrawButtonShape( g, g.gaugePlay, TRUE, hover == HIT_GAUGE_PLAY, playing );
			const ICoord2D playMid = editMiddle( g.gaugePlay );
			if( playing )
				editFill( editRect( playMid.x - editPx( g.u, 5 ), playMid.y - editPx( g.u, 5 ), 2 * editPx( g.u, 5 ), 2 * editPx( g.u, 5 ) ),
									theEditColors->gold );
			else
				editTriangle( playMid.x + editPx( g.u, 1 ), playMid.y, editPx( g.u, 7 ), 3, theEditColors->gold );
			editFill( g.gaugePlayTrack, theEditColors->field );
			const Real playAt = StrikeVoice_previewAt( NULL );
			const Int knobX = g.gaugePlayTrack.lo.x + REAL_TO_INT_FLOOR( ( g.gaugePlayTrack.hi.x - g.gaugePlayTrack.lo.x ) * playAt + 0.5f );
			IRegion2D played = g.gaugePlayTrack;
			played.hi.x = knobX;
			editFill( played, theEditColors->fieldFill );
			editRim( g.gaugePlayTrack, 1, theEditColors->fieldRim );
			const Int knobY = ( g.gaugePlayTrack.lo.y + g.gaugePlayTrack.hi.y ) / 2;
			editDiamond( knobX, knobY, editPx( g.u, 8 ), GameMakeColor( 20, 24, 30, 255 ) );
			editDiamond( knobX, knobY, editPx( g.u, 6 ), GameMakeColor( 214, 222, 232, 255 ) );
		}
	}
	if( g.slideBlinkRow )
		editDrawBox( g, g.slideBlink, HudSlideButton_blinks( g.slide ), FALSE, hover == HIT_SLIDE_BLINK );
	if( g.popupsRow )
		editDrawBox( g, g.popups, HudTalkingHead_popups(), FALSE, hover == HIT_POPUPS );
	if( g.hideArtRow )
		editDrawBox( g, g.hideArt, place.hideArt, FALSE, hover == HIT_HIDE_ART );
	if( g.moneyRow )
		editDrawBox( g, g.moneyPerMinute, HudLayout_moneyPerMinute(), FALSE, hover == HIT_MONEY_PER_MINUTE );
	if( g.smallRow )
	{
		// (2026-12-11 G21) the Small buttons menu's button, its arrow pointing where the menu opens
		editDrawButtonShape( g, g.smallButton, TRUE, hover == HIT_SMALL_BUTTON || theEditSmallMenuOpen, theEditPressed == HIT_SMALL_BUTTON );
		const Bool smallMenuLeft = g.smallMenu && g.smallMenuWin.hi.x <= g.pieceWin.lo.x;
		editTriangle( g.smallButton.hi.x - editPx( g.u, 14 ), ( g.smallButton.lo.y + g.smallButton.hi.y ) / 2, editPx( g.u, 7 ),
									smallMenuLeft ? 2 : 3, theEditColors->gold );
	}
	if( g.showRow )
		editDrawBox( g, g.showWhilePlaying, HudLayout_showWhilePlaying( theEditSelected ), FALSE, hover == HIT_SHOW_WHILE_PLAYING );
	if( g.logoRow )
	{
		// a button like Revert's, with an arrow at its end that points where the menu opens
		editDrawButtonShape( g, g.logoButton, TRUE, hover == HIT_LOGO_BUTTON || theEditLogoMenuOpen, theEditPressed == HIT_LOGO_BUTTON );
		const Int ax = g.logoButton.hi.x - editPx( g.u, 16 ), ay = ( g.logoButton.lo.y + g.logoButton.hi.y ) / 2;
		const Bool menuLeft = g.logoMenu && g.logoMenuWin.hi.x <= g.pieceWin.lo.x;
		editTriangle( ax, ay, editPx( g.u, 7 ), menuLeft ? 2 : 3, theEditColors->gold );
		// (2026-12-04) the logo's opacity under it
		editDrawSliderShape( g, g.logoOpacityLess, g.logoOpacityTrack, g.logoOpacityMore, HudLogo_opacity() / 100.0f,
												 hover == HIT_LOGO_OPACITY_LESS ? -1 : ( hover == HIT_LOGO_OPACITY_MORE ? 1 : 0 ) );
	}
	if( g.pqRows )
	{
		// (2026-12-05 G13) the Production Queue's slides
		for( Int i = 0; i < EDIT_PQ_SLIDES; i++ )
			editDrawSliderShape( g, g.pqLess[ i ], g.pqTrack[ i ], g.pqMore[ i ], editPqAt( i ),
													 hover == HIT_PQ_FIRST + 3 * i ? -1 : ( hover == HIT_PQ_FIRST + 3 * i + 2 ? 1 : 0 ) );
	}
	editDrawButtonShape( g, g.pieceRevert, canRevert, canRevert && hover == HIT_PIECE_REVERT, canRevert && theEditPressed == HIT_PIECE_REVERT );
	editDrawButtonShape( g, g.pieceReset, canReset, canReset && hover == HIT_PIECE_RESET, canReset && theEditPressed == HIT_PIECE_RESET );
	TheDisplay->endBatch2D();

	editText( UnicodeString( HudLayout_label( theEditSelected ) ), titleFont, ( g.pieceTitle.lo.x + g.pieceTitle.hi.x ) / 2,
						( g.pieceTitle.lo.y + g.pieceTitle.hi.y ) / 2, c.text, 0 );
	editText( UnicodeString( u"Size" ), font, g.sizeLabel.x, g.sizeLabel.y, c.text, -1 );
	UnicodeString percent;
	percent.format( u"%d%%", REAL_TO_INT_FLOOR( place.scale * 100.0f + 0.5f ) );
	// (2026-12-04) the numbers typed with a click on them
	editTypedValue( g, EDIT_TYPE_PIECE, editSizeField( theEditSelected ), percent, font, g.sizeValue.x, g.sizeValue.y, c.gold, -1 );
	if( g.dropRow )
	{
		editText( UnicodeString( editDropLabel( theEditSelected ) ), font, g.dropLabel.x, g.dropLabel.y, c.text, -1 );
		percent.format( u"%d%%", HudDrop_percent( editDropOf( theEditSelected ) ) );
		editTypedValue( g, EDIT_TYPE_PIECE, editDropField( editDropOf( theEditSelected ) ), percent, font, g.dropValue.x, g.dropValue.y, c.gold, -1 );
	}
	if( g.dropAllRow )
	{
		editText( UnicodeString( u"Big Button" ), font, g.dropAllLabel.x, g.dropAllLabel.y, c.text, -1 );
		percent.format( u"%d%%", HudDrop_percent( HUD_DROP_ALL ) );
		editTypedValue( g, EDIT_TYPE_PIECE, editDropField( HUD_DROP_ALL ), percent, font, g.dropAllValue.x, g.dropAllValue.y, c.gold, -1 );
	}
	if( g.swRows )
	{
		editText( UnicodeString( u"Timers" ), font, g.swCellsLabel.x, g.swCellsLabel.y, c.text, -1 );
		percent.format( u"%d", HudSuperweapons_cells() );
		editTypedValue( g, EDIT_TYPE_PIECE, editSuperweaponCellsField(), percent, font, g.swCellsValue.x, g.swCellsValue.y, c.gold, -1 );
		editText( UnicodeString( u"Per Row" ), font, g.swColsLabel.x, g.swColsLabel.y, c.text, -1 );
		percent.format( u"%d", HudSuperweapons_columns() );
		editTypedValue( g, EDIT_TYPE_PIECE, editSuperweaponColumnsField(), percent, font, g.swColsValue.x, g.swColsValue.y, c.gold, -1 );
		editText( UnicodeString( u"Rows" ), font, g.swRowsLabel.x, g.swRowsLabel.y, c.text, -1 );
		percent.format( u"%d", HudSuperweapons_rows() );
		editTypedValue( g, EDIT_TYPE_PIECE, editSuperweaponRowsField(), percent, font, g.swRowsValue.x, g.swRowsValue.y, c.gold, -1 );
		editText( UnicodeString( u"Padding" ), font, g.swPadLabel.x, g.swPadLabel.y, c.text, -1 );
		percent.format( u"%d%%", HudSuperweapons_padding() );
		editTypedValue( g, EDIT_TYPE_PIECE, editSuperweaponPaddingField(), percent, font, g.swPadValue.x, g.swPadValue.y, c.gold, -1 );
		editText( UnicodeString( u"Countdown" ), font, g.swCountLabel.x, g.swCountLabel.y, c.text, -1 );
		const Int from = HudSuperweapons_countdown();
		editText( UnicodeString( from >= 10 ? u"10-9-...-1" : ( from >= 5 ? u"5-4-3-2-1" : ( from >= 3 ? u"3-2-1" : u"Off" ) ) ), font, g.swCountValue.x, g.swCountValue.y,
							from > 0 ? c.gold : c.textDim, -1 );
		// (2026-12-05 G11) its voice, its preview's number being said, and whose superweapons it counts on Count for's
		// button; dim, as the countdown's Off, while there is no countdown
		editText( UnicodeString( u"Voice" ), font, g.swVoiceLabel.x, g.swVoiceLabel.y, c.text, -1 );
		// (G68) cut to what fits on its button, an ellipsis where it stops
		editText( editFit( UnicodeString( HudSuperweapons_voiceName( HudSuperweapons_voice() ) ), font,
											 g.swVoiceMore.lo.x - editPx( g.u, 8 ) - g.swVoiceValue.x, FALSE ), font, g.swVoiceValue.x, g.swVoiceValue.y,
							from > 0 ? c.gold : c.textDim, -1 );
		editText( UnicodeString( u"Preview" ), font, g.swPlayLabel.x, g.swPlayLabel.y, c.text, -1 );
		Int saying = 0;
		SuperweaponCountdown_previewAt( &saying );
		if( saying > 0 )
		{
			percent.format( u"%d", saying );
			editText( percent, font, g.swPlayValue.x, g.swPlayValue.y, c.gold, 1 );
		}
		// (G17) the Timers menu's button: All, or Custom once a tick is off
		editText( UnicodeString( u"Which timers" ), font, g.swForLabel.x, g.swForLabel.y, c.text, -1 );
		editText( UnicodeString( editSwSummary() ), font, g.swForButton.lo.x + editPx( g.u, 12 ), ( g.swForButton.lo.y + g.swForButton.hi.y ) / 2,
							hover == HIT_SW_FOR_BUTTON ? c.lime : c.gold, -1 );
	}
	if( g.alarmRows )
	{
		// the alarm as the bar draws it: lit, and blinking twice a second while it is being changed
		const Bool blinking = theEditAlarmTouched[ g.alarm ] || ( HudAlarm_linked() && ( theEditAlarmTouched[ 0 ] || theEditAlarmTouched[ 1 ] ) );
		const Bool lit = !blinking || ( ( ::GetTickCount() / 500 ) % 2 ) == 0 || theEditTesting;
		IRegion2D inside = g.alarmPreview;
		inside.lo.x += editPx( g.u, 4 );
		inside.lo.y += editPx( g.u, 4 );
		inside.hi.x -= editPx( g.u, 4 );
		inside.hi.y -= editPx( g.u, 4 );
		const Image *art = HudAlarm_art( g.alarm, lit );
		if( art != NULL )
			editDrawFitted( art, inside );
		else if( lit && g.alarm == HUD_ALARM_ATTACK )
			editFill( inside, HudAlarm_swatch( g.alarm ) );		// no lamp anywhere in this style: its colour, plain
		const Bool attack = g.alarm == HUD_ALARM_ATTACK;
		const Bool own = HudAlarm_isOwn( g.alarm );
		editText( UnicodeString( attack ? u"Attack Alarm" : u"Promotion Alarm" ), font, g.alarmLabel.x, g.alarmLabel.y, c.text, -1 );
		editText( UnicodeString( own ? u"its own colour" : u"your colour" ), font, g.alarmOwnText.x, g.alarmOwnText.y, own ? c.textDim : c.gold, -1 );
		editText( UnicodeString( u"Default" ), font, ( g.alarmDefault.lo.x + g.alarmDefault.hi.x ) / 2, ( g.alarmDefault.lo.y + g.alarmDefault.hi.y ) / 2,
							own ? c.textDim : ( hover == HIT_ALARM_DEFAULT ? c.lime : c.gold ), 0 );
		editText( UnicodeString( u"Colour" ), font, g.alarmHueLabel.x, g.alarmHueLabel.y, c.text, -1 );
		editText( UnicodeString( u"Shade" ), font, g.alarmShadeLabel.x, g.alarmShadeLabel.y, c.text, -1 );
		// (2026-12-04) its code, typed with a click
		editText( UnicodeString( u"Code" ), font, g.alarmCodeLabel.x, g.alarmCodeLabel.y, c.text, -1 );
		editTypedColour( g, EDIT_TYPE_PIECE, g.alarmCode, editAlarmCodeField( g.alarm ), TRUE );
		editText( UnicodeString( attack ? u"Same colour as the Promotion Alarm" : u"Same colour as the Attack Alarm" ), font,
							g.alarmLink.hi.x + editPx( g.u, 12 ), ( g.alarmLink.lo.y + g.alarmLink.hi.y ) / 2, c.text, -1 );
	}
	if( g.slideRows )
	{
		// the button itself, as the bar draws it, in the colour picked
		IRegion2D inside = g.slidePreview;
		inside.lo.x += editPx( g.u, 4 );
		inside.lo.y += editPx( g.u, 4 );
		inside.hi.x -= editPx( g.u, 4 );
		inside.hi.y -= editPx( g.u, 4 );
		HudSlideButton_drawPreview( g.slide, inside, FALSE );
		const Bool follows = HudSlideButton_followsTheme( g.slide );
		editText( UnicodeString( u"Slide Button" ), font, g.slideLabel.x, g.slideLabel.y, c.text, -1 );
		editText( UnicodeString( follows ? u"Theme colour" : u"your colour" ), font, g.slideOwnText.x, g.slideOwnText.y, c.gold, -1 );
		editText( UnicodeString( u"Default" ), font, ( g.slideDefault.lo.x + g.slideDefault.hi.x ) / 2, ( g.slideDefault.lo.y + g.slideDefault.hi.y ) / 2,
							follows ? c.textDim : ( hover == HIT_SLIDE_DEFAULT ? c.lime : c.gold ), 0 );
		editText( UnicodeString( u"Colour" ), font, g.slideHueLabel.x, g.slideHueLabel.y, c.text, -1 );
		editText( UnicodeString( u"Shade" ), font, g.slideShadeLabel.x, g.slideShadeLabel.y, c.text, -1 );
		// (2026-12-04) its code, typed with a click
		editText( UnicodeString( u"Code" ), font, g.slideCodeLabel.x, g.slideCodeLabel.y, c.text, -1 );
		editTypedColour( g, EDIT_TYPE_PIECE, g.slideCode, editSlideCodeField( g.slide ), TRUE );
		editText( UnicodeString( u"Same colour as the Theme" ), font, g.slideTheme.hi.x + editPx( g.u, 12 ), ( g.slideTheme.lo.y + g.slideTheme.hi.y ) / 2,
							c.text, -1 );
	}
	if( g.glassColourRows )
	{
		// (2026-12-11 G29) the bar's own colour: Default is its own art's colours
		const Bool own = HudGlass_colour( theEditSelected ) < 0;
		editText( UnicodeString( u"Bar Colour" ), font, g.glassColourLabel.x, g.glassColourLabel.y, c.text, -1 );
		editText( UnicodeString( own ? u"its own colours" : u"your colour" ), font, g.glassColourOwnText.x, g.glassColourOwnText.y,
							own ? c.textDim : c.gold, -1 );
		editText( UnicodeString( u"Default" ), font, ( g.glassColourNone.lo.x + g.glassColourNone.hi.x ) / 2,
							( g.glassColourNone.lo.y + g.glassColourNone.hi.y ) / 2, own ? c.textDim : ( hover == HIT_GLASS_COLOUR_NONE ? c.lime : c.gold ), 0 );
		editText( UnicodeString( u"Colour" ), font, g.glassColourHueLabel.x, g.glassColourHueLabel.y, c.text, -1 );
		editText( UnicodeString( u"Shade" ), font, g.glassColourShadeLabel.x, g.glassColourShadeLabel.y, c.text, -1 );
		editText( UnicodeString( u"Code" ), font, g.glassColourCodeLabel.x, g.glassColourCodeLabel.y, c.text, -1 );
		editTypedColour( g, EDIT_TYPE_PIECE, g.glassColourCode, editGlassColourCodeField( theEditSelected ), TRUE );
	}
	for( Int p = 0; p < EDIT_PAIRS; p++ )
	{
		// (G61) a pair of colours' words
		if( !g.pairRows[ p ] )
			continue;
		const Bool own = editPairAnyOwn( p );
		editText( UnicodeString( editPairTitle( p ) ), font, g.pairLabel[ p ].x, g.pairLabel[ p ].y, c.text, -1 );
		editText( UnicodeString( own ? u"your colours" : u"default colours" ), font, g.pairOwnText[ p ].x, g.pairOwnText[ p ].y,
							own ? c.gold : c.textDim, -1 );
		editText( UnicodeString( u"Default" ), font, ( g.pairDefault[ p ].lo.x + g.pairDefault[ p ].hi.x ) / 2,
							( g.pairDefault[ p ].lo.y + g.pairDefault[ p ].hi.y ) / 2,
							own ? ( hover == HIT_PAIR_FIRST + p * EDIT_PAIR_HITS + PAIR_HIT_DEFAULT ? c.lime : c.gold ) : c.textDim, 0 );
		for( Int w = 0; w < 2; w++ )
		{
			const Int rgb = editPairShown( p, w );
			const Int lum = ( ( ( rgb >> 16 ) & 255 ) * 299 + ( ( rgb >> 8 ) & 255 ) * 587 + ( rgb & 255 ) * 114 ) / 1000;
			const ICoord2D m = editMiddle( g.pairSwatch[ p ][ w ] );
			editText( UnicodeString( editPairName( p, w ) ), font, m.x, m.y,
								lum > 150 ? GameMakeColor( 12, 16, 22, 255 ) : GameMakeColor( 255, 255, 255, 255 ), 0 );
		}
		editText( UnicodeString( u"Colour" ), font, g.pairHueLabel[ p ].x, g.pairHueLabel[ p ].y, c.text, -1 );
		editText( UnicodeString( u"Shade" ), font, g.pairShadeLabel[ p ].x, g.pairShadeLabel[ p ].y, c.text, -1 );
		editText( UnicodeString( u"Code" ), font, g.pairCodeLabel[ p ].x, g.pairCodeLabel[ p ].y, c.text, -1 );
		editTypedColour( g, EDIT_TYPE_PIECE, g.pairCode[ p ], editPairCodeField( p ), TRUE );
	}
	if( g.gaugeRows )
	{
		// (G61) the gauge's rows' words
		for( Int r = 0; r < EDIT_GAUGE_ROWS; r++ )
		{
			if( !g.gaugeShown[ r ] )
				continue;
			const Int kind = editGaugeInfo( r ).kind;
			if( kind == GAUGE_KIND_TICK )
			{
				editText( UnicodeString( editGaugeInfo( r ).label ), font, g.gaugeLess[ r ].hi.x + editPx( g.u, 12 ),
									( g.gaugeLess[ r ].lo.y + g.gaugeLess[ r ].hi.y ) / 2, c.text, -1 );
				continue;
			}
			editText( UnicodeString( editGaugeInfo( r ).label ), font, g.gaugeLabel[ r ].x, g.gaugeLabel[ r ].y, c.text, -1 );
			if( kind == GAUGE_KIND_SLIDE )
				editTypedValue( g, EDIT_TYPE_PIECE, editGaugeField( r ), editGaugeText( r ), font, g.gaugeValue[ r ].x, g.gaugeValue[ r ].y, c.gold, -1 );
			else if( g.gaugeVoice && r == GAUGE_ROW_VOICE )		// (G68) the voice's name cut to what fits on its button, an ellipsis where it stops
				editText( editFit( editGaugeText( r ), font, g.gaugeVoiceName.hi.x - g.gaugeVoiceName.lo.x - editPx( g.u, 2 * 10 ), FALSE ), font,
									g.gaugeValue[ r ].x, g.gaugeValue[ r ].y, c.gold, 0 );
			else
				editText( editGaugeText( r ), font, g.gaugeValue[ r ].x, g.gaugeValue[ r ].y, c.gold, 0 );
		}
		if( g.gaugeVoice )
		{
			// (G68) its Preview, and the number being said
			editText( UnicodeString( u"Preview" ), font, g.gaugePlayLabel.x, g.gaugePlayLabel.y, c.text, -1 );
			Int saying = -1;
			StrikeVoice_previewAt( &saying );
			if( saying >= 0 )
			{
				UnicodeString said;
				said.format( u"%d", saying );
				editText( said, font, g.gaugePlayValue.x, g.gaugePlayValue.y, c.gold, 1 );
			}
		}
	}
	if( g.slideBlinkRow )
		editText( UnicodeString( g.slide == 0 ? u"Blink on the Attack Alarm" : u"Blink on the Promotion Alarm" ), font,
							g.slideBlink.hi.x + editPx( g.u, 12 ), ( g.slideBlink.lo.y + g.slideBlink.hi.y ) / 2, c.text, -1 );
	if( g.popupsRow )
		editText( UnicodeString( u"Pop up for talking heads and films" ), font, g.popups.hi.x + editPx( g.u, 12 ), ( g.popups.lo.y + g.popups.hi.y ) / 2,
							c.text, -1 );
	if( g.hideArtRow )
		editText( UnicodeString( u"Hide Bar Art" ), font, g.hideArt.hi.x + editPx( g.u, 12 ), ( g.hideArt.lo.y + g.hideArt.hi.y ) / 2, c.text, -1 );
	if( g.moneyRow )
		editText( UnicodeString( u"Money Per Minute" ), font, g.moneyPerMinute.hi.x + editPx( g.u, 12 ),
							( g.moneyPerMinute.lo.y + g.moneyPerMinute.hi.y ) / 2, c.text, -1 );
	if( g.smallRow )		// (2026-12-11 G21)
	{
		editText( UnicodeString( u"Small buttons" ), font, g.smallLabel.x, g.smallLabel.y, c.text, -1 );
		editText( UnicodeString( editSmallSummary() ), font, g.smallButton.lo.x + editPx( g.u, 12 ), ( g.smallButton.lo.y + g.smallButton.hi.y ) / 2,
							hover == HIT_SMALL_BUTTON ? c.lime : c.gold, -1 );
	}
	if( g.showRow )		// (2026-12-05 G12)
		editText( UnicodeString( u"Show while playing" ), font, g.showWhilePlaying.hi.x + editPx( g.u, 12 ),
							( g.showWhilePlaying.lo.y + g.showWhilePlaying.hi.y ) / 2, c.text, -1 );
	if( g.logoRow )
	{
		editText( UnicodeString( u"Selection Bar Logo" ), font, g.logoButton.lo.x + editPx( g.u, 12 ), ( g.logoButton.lo.y + g.logoButton.hi.y ) / 2,
							hover == HIT_LOGO_BUTTON ? c.lime : c.gold, -1 );
		// (2026-12-04) the logo's opacity, typed or slid
		editText( UnicodeString( u"Logo opacity" ), font, g.logoOpacityLabel.x, g.logoOpacityLabel.y, c.text, -1 );
		percent.format( u"%d%%", HudLogo_opacity() );
		editTypedValue( g, EDIT_TYPE_PIECE, editLogoOpacityField(), percent, font, g.logoOpacityValue.x, g.logoOpacityValue.y, c.gold, -1 );
	}
	if( g.pqRows )
	{
		// (2026-12-05 G13) the Production Queue's slides, their numbers typed with a click
		for( Int i = 0; i < EDIT_PQ_SLIDES; i++ )
		{
			editText( UnicodeString( theEditPqSlides[ i ].label ), font, g.pqLabel[ i ].x, g.pqLabel[ i ].y, c.text, -1 );
			editTypedValue( g, EDIT_TYPE_PIECE, editPqField( i ), editPqText( i ), font, g.pqValue[ i ].x, g.pqValue[ i ].y, c.gold, -1 );
		}
	}
	editText( UnicodeString( u"Revert Changes" ), font, ( g.pieceRevert.lo.x + g.pieceRevert.hi.x ) / 2, ( g.pieceRevert.lo.y + g.pieceRevert.hi.y ) / 2,
						!canRevert ? c.textDim : ( hover == HIT_PIECE_REVERT ? c.lime : c.gold ), 0 );
	editText( UnicodeString( u"Reset To Default Position" ), font, ( g.pieceReset.lo.x + g.pieceReset.hi.x ) / 2, ( g.pieceReset.lo.y + g.pieceReset.hi.y ) / 2,
						!canReset ? c.textDim : ( hover == HIT_PIECE_RESET ? c.lime : c.gold ), 0 );
}

/// a picture fitted whole into a box, in its middle
static void editDrawFitted( const Image *image, const IRegion2D &box )
{
	if( image == NULL || image->getImageWidth() <= 0 || image->getImageHeight() <= 0 )
		return;
	const Int bw = box.hi.x - box.lo.x, bh = box.hi.y - box.lo.y;
	const Real fit = MIN( (Real)bw / image->getImageWidth(), (Real)bh / image->getImageHeight() );
	const Int w = REAL_TO_INT_FLOOR( image->getImageWidth() * fit + 0.5f ), h = REAL_TO_INT_FLOOR( image->getImageHeight() * fit + 0.5f );
	const Int x = box.lo.x + ( bw - w ) / 2, y = box.lo.y + ( bh - h ) / 2;
	TheDisplay->drawImage( image, x, y, x + w, y + h );
}

/// the Selection Bar's logo menu: each picture small at the left of its name, the one in use rimmed gold
static void editDrawLogoMenu( const EditLayout &g, Int hover )
{
	if( !g.logoMenu )
		return;
	if( g.glass )
	{
		editDrawLogoMenuGlass( g, hover );
		return;
	}
	const EditPalette &c = *theEditColors;
	GameFont *titleFont = editFont( g.u, 18, TRUE );
	GameFont *font = editFont( g.u, 15, FALSE );
	// the one on the bar: the one picked, else the one the side wears anyway (its own, else USA's)
	const Int picked = HudLogo_chosen();
	const Int inUseIndex = picked >= 0 ? picked : HudLogo_ownIndex();
	TheDisplay->beginBatch2D();
	editDrawWindow( g, g.logoMenuWin, &g.logoMenuTitle );
	for( Int i = 0; i < g.logoItems; i++ )
	{
		const Bool inUse = i == inUseIndex;
		editFill( g.logoItem[ i ], hover == HIT_LOGO_FIRST + i ? c.buttonHi : c.field );
		editRim( g.logoItem[ i ], inUse ? MAX( 2, editPx( g.u, 2 ) ) : 1, inUse ? c.gold : c.fieldRim );
	}
	TheDisplay->endBatch2D();
	editText( UnicodeString( u"Selection Bar Logo" ), titleFont, ( g.logoMenuTitle.lo.x + g.logoMenuTitle.hi.x ) / 2,
						( g.logoMenuTitle.lo.y + g.logoMenuTitle.hi.y ) / 2, c.text, 0 );
	for( Int i = 0; i < g.logoItems; i++ )
	{
		const IRegion2D &item = g.logoItem[ i ];
		const Int pic = item.hi.y - item.lo.y - editPx( g.u, 6 );
		const IRegion2D picBox = editRect( item.lo.x + editPx( g.u, 6 ), item.lo.y + editPx( g.u, 3 ), pic, pic );
		editDrawFitted( HudLogo_image( i ), picBox );
		const UnicodeString name = HudLogo_name( i );
		editText( name, font, picBox.hi.x + editPx( g.u, 10 ), ( item.lo.y + item.hi.y ) / 2,
							hover == HIT_LOGO_FIRST + i ? c.lime : ( i == inUseIndex ? c.gold : c.text ), -1 );
	}
}

/// (G67) the countdown voice menu in the glass: the voices on wells, the one in use on a blue pill, the Thematic line's meaning
/// under it in the softer ink
static void editDrawVoiceMenuGlass( const EditLayout &g, Int hover )
{
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	const Int inUse = theEditVoiceMenuFor == EDIT_VOICE_FOR_STRIKE ? StrikeGauge_voice() : HudSuperweapons_voice();
	editGlassBox( GLASS_MENU, g.look, g.voiceMenuWin, (Real)editDp( u, 26 ) );
	{
		EditGlassRun wells( GLASS_WELL, g.look );
		for( Int i = 0; i < g.voiceItems; i++ )
			if( i != inUse )
				wells.add( g.voiceItem[ i ], (Real)editDp( u, 12 ), hover == HIT_VOICE_FIRST + i );
	}
	if( inUse >= 0 && inUse < g.voiceItems )
		editGlassBox( GLASS_ON, g.look, g.voiceItem[ inUse ], (Real)editDp( u, 12 ), hover == HIT_VOICE_FIRST + inUse );
	editGlassText( UnicodeString( u"Countdown Voice" ), editGlassFont( u, 24.0f, 800 ), ( g.voiceMenuTitle.lo.x + g.voiceMenuTitle.hi.x ) / 2,
								 ( g.voiceMenuTitle.lo.y + g.voiceMenuTitle.hi.y ) / 2, k.ink, 0 );
	GameFont *font = editGlassFont( u, 20.0f, 600 );
	GameFont *inUseFont = editGlassFont( u, 20.0f, 700 );
	for( Int i = 0; i < g.voiceItems; i++ )
	{
		const IRegion2D &item = g.voiceItem[ i ];
		editGlassText( UnicodeString( CountdownVoices_name( i ) ), i == inUse ? inUseFont : font, item.lo.x + editDp( u, 18 ),
									 ( item.lo.y + item.hi.y ) / 2, i == inUse ? k.dark : k.ink, -1 );
	}
	GameFont *noteFont = editGlassFont( u, 17.0f, 500 );
	for( Int line = 0; line < 2; line++ )
		editGlassText( editVoiceNote( theEditVoiceMenuFor, line ), noteFont, g.voiceNote[ line ].x, g.voiceNote[ line ].y, k.sub, -1 );
}

/// (G67) the countdown voice menu: the voices as the logo menu's items, the one in use rimmed gold
static void editDrawVoiceMenu( const EditLayout &g, Int hover )
{
	if( !g.voiceMenu )
		return;
	if( g.glass )
	{
		editDrawVoiceMenuGlass( g, hover );
		return;
	}
	const EditPalette &c = *theEditColors;
	GameFont *titleFont = editFont( g.u, 18, TRUE );
	GameFont *font = editFont( g.u, 15, FALSE );
	GameFont *noteFont = editFont( g.u, 13, FALSE );
	const Int inUse = theEditVoiceMenuFor == EDIT_VOICE_FOR_STRIKE ? StrikeGauge_voice() : HudSuperweapons_voice();
	TheDisplay->beginBatch2D();
	editDrawWindow( g, g.voiceMenuWin, &g.voiceMenuTitle );
	for( Int i = 0; i < g.voiceItems; i++ )
	{
		editFill( g.voiceItem[ i ], hover == HIT_VOICE_FIRST + i ? c.buttonHi : c.field );
		editRim( g.voiceItem[ i ], i == inUse ? MAX( 2, editPx( g.u, 2 ) ) : 1, i == inUse ? c.gold : c.fieldRim );
	}
	TheDisplay->endBatch2D();
	editText( UnicodeString( u"Countdown Voice" ), titleFont, ( g.voiceMenuTitle.lo.x + g.voiceMenuTitle.hi.x ) / 2,
						( g.voiceMenuTitle.lo.y + g.voiceMenuTitle.hi.y ) / 2, c.text, 0 );
	for( Int i = 0; i < g.voiceItems; i++ )
	{
		const IRegion2D &item = g.voiceItem[ i ];
		editText( UnicodeString( CountdownVoices_name( i ) ), font, item.lo.x + editPx( g.u, 10 ), ( item.lo.y + item.hi.y ) / 2,
							hover == HIT_VOICE_FIRST + i ? c.lime : ( i == inUse ? c.gold : c.text ), -1 );
	}
	for( Int line = 0; line < 2; line++ )
		editText( editVoiceNote( theEditVoiceMenuFor, line ), noteFont, g.voiceNote[ line ].x, g.voiceNote[ line ].y, c.textDim, -1 );
}

/// (2026-12-05 G11) the Superweapon Timers' "Count for" menu; (2026-12-11 G17) now the Timers menu: its ticks as
/// the windows' tick boxes, a group's with some of its rows on showing a dash; the names down the left, the heads over the ticks
static void editDrawCountForMenu( const EditLayout &g, Int hover )
{
	if( !g.countForMenu )
		return;
	if( g.glass )
	{
		editDrawCountForMenuGlass( g, hover );
		return;
	}
	const EditPalette &c = *theEditColors;
	GameFont *titleFont = editFont( g.u, 18, TRUE );
	GameFont *headFont = editFont( g.u, 14, TRUE );
	GameFont *sideFont = editFont( g.u, 12, TRUE );
	GameFont *boldFont = editFont( g.u, 14, TRUE );
	GameFont *font = editFont( g.u, 14, FALSE );
	TheDisplay->beginBatch2D();
	editDrawWindow( g, g.countForMenuWin, &g.countForMenuTitle );
	for( Int l = 0; l < g.swLines; l++ )
		for( Int col = 0; col < EDIT_SW_TICKS; col++ )
		{
			const IRegion2D &t = g.swTick[ l ][ col ];
			const Int state = editSwTickState( g.swLineKind[ l ], g.swLineIndex[ l ], col );
			editDrawBox( g, t, state == 2, FALSE, hover == HIT_COUNT_FOR_FIRST + l * EDIT_SW_TICKS + col );
			if( state == 1 )
			{
				const Int w = t.hi.x - t.lo.x;
				editFill( editRect( t.lo.x + w / 4, ( t.lo.y + t.hi.y ) / 2 - MAX( 1, w / 14 ), w / 2, MAX( 2, w / 7 ) ), c.gold );
			}
		}
	TheDisplay->endBatch2D();
	editText( UnicodeString( u"Which timers" ), titleFont, ( g.countForMenuTitle.lo.x + g.countForMenuTitle.hi.x ) / 2,
						( g.countForMenuTitle.lo.y + g.countForMenuTitle.hi.y ) / 2, c.text, 0 );
	static const WideChar *const halves[ 2 ] = { u"Show", u"Voice" };
	static const WideChar *const sides[ HUD_SW_SIDES ] = { u"Enemy", u"Ally", u"Mine" };
	for( Int half = 0; half < 2; half++ )
		editText( UnicodeString( halves[ half ] ), headFont, g.swHeadGroup[ half ].x, g.swHeadGroup[ half ].y, c.gold, 0 );
	for( Int col = 0; col < EDIT_SW_TICKS; col++ )
		editText( UnicodeString( sides[ col % HUD_SW_SIDES ] ), sideFont, g.swHead[ col ].x, g.swHead[ col ].y, c.textDim, 0 );
	for( Int l = 0; l < g.swLines; l++ )
		editText( editSwLineName( g.swLineKind[ l ], g.swLineIndex[ l ] ), g.swLineKind[ l ] == EDIT_SW_LINE_ROW ? font : boldFont,
							g.swLineName[ l ].x, g.swLineName[ l ].y, c.text, -1 );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-11 G21) The Command Bar's Small buttons menu: its title, "Don't show" over the ticks, a line for All,
	* each side and each button, as the Timers menu draws its own (a side's or All's tick half on: a bar across it). */
//-------------------------------------------------------------------------------------------------
static void editDrawSmallMenu( const EditLayout &g, Int hover )
{
	if( !g.smallMenu )
		return;
	Int state[ EDIT_SMALL_LINES ];
	for( Int l = 0; l < g.smallLines; l++ )
		state[ l ] = editSmallTickState( g.smallLineKind[ l ], g.smallLineIndex[ l ] );
	const Bool together = HudSmall_together();
	const Real u = g.u;
	if( g.glass )
	{
		const EditGlassInk k = editGlassInk( g.look );
		editGlassBox( GLASS_MENU, g.look, g.smallMenuWin, (Real)editDp( u, 26 ) );
		{
			EditGlassRun off( GLASS_BUTTON, g.look );
			for( Int l = 0; l < g.smallLines; l++ )
				if( state[ l ] != 2 )
					off.add( g.smallTick[ l ], (Real)editDp( u, 7 ), hover == HIT_SMALL_TICK_FIRST + l );
			if( !together )
				off.add( g.smallTogetherTick, (Real)editDp( u, 7 ), hover == HIT_SMALL_TOGETHER );
		}
		{
			EditGlassRun on( GLASS_ON, g.look );
			for( Int l = 0; l < g.smallLines; l++ )
				if( state[ l ] == 2 )
					on.add( g.smallTick[ l ], (Real)editDp( u, 7 ), hover == HIT_SMALL_TICK_FIRST + l );
			if( together )
				on.add( g.smallTogetherTick, (Real)editDp( u, 7 ), hover == HIT_SMALL_TOGETHER );
		}
		for( Int l = 0; l < g.smallLines; l++ )
		{
			const IRegion2D &t = g.smallTick[ l ];
			if( state[ l ] == 2 )
				editGlassTick( t, k.dark );
			else if( state[ l ] == 1 )
			{
				const Int w = t.hi.x - t.lo.x;
				TheDisplay->drawFillRect( t.lo.x + w / 4, ( t.lo.y + t.hi.y ) / 2 - MAX( 1, w / 14 ), w / 2, MAX( 2, w / 7 ), k.ink );
			}
		}
		if( together )
			editGlassTick( g.smallTogetherTick, k.dark );
		// (G22) each column's slide standing up beside its buttons, an arrow at each end
		const Color faint = editAlpha( (UnsignedInt)k.sub, 150 );
		for( Int side = 0; side < HUD_SMALL_SIDES; side++ )
		{
			const IRegion2D &track = g.smallHeightTrack[ side ];
			if( track.hi.y <= track.lo.y )
				continue;
			const Int cx = ( track.lo.x + track.hi.x ) / 2;
			const Bool room = HudSmall_heightMax( side ) > 0;
			const Int up = HIT_SMALL_HEIGHT_FIRST + side * 3;
			editGlassChevron( cx, ( g.smallHeightUp[ side ].lo.y + g.smallHeightUp[ side ].hi.y ) / 2, editDp( u, 20 ), TRUE,
												room && hover == up ? k.ink : faint );
			editGlassChevron( cx, ( g.smallHeightDown[ side ].lo.y + g.smallHeightDown[ side ].hi.y ) / 2, editDp( u, 20 ), FALSE,
												room && hover == up + 2 ? k.ink : faint );
			const Int th = MAX( 2, editDp( u, 5.0f ) );
			const IRegion2D bar = editRect( cx - th / 2, track.lo.y, th, track.hi.y - track.lo.y );
			editRoundFill( bar, th * 0.5f, GameMakeColor( 255, 255, 255, room ? 56 : 28 ) );
			if( room )
			{
				const Int ky = editSmallHeightKnobY( g, side );
				if( ky < bar.hi.y )
					editRoundFill( editRect( bar.lo.x, ky, th, bar.hi.y - ky ), th * 0.5f, k.accent );
				editGlassKnob( cx, ky, editDp( u, 12.0f ), 0 );
			}
		}
		editGlassText( UnicodeString( u"Small buttons" ), editGlassFont( u, 24.0f, 800 ), ( g.smallMenuTitle.lo.x + g.smallMenuTitle.hi.x ) / 2,
									 ( g.smallMenuTitle.lo.y + g.smallMenuTitle.hi.y ) / 2, k.ink, 0 );
		GameFont *headFont = editGlassFont( u, 18.0f, 700 );
		editGlassText( UnicodeString( u"Don't show" ), headFont, g.smallHead.x, g.smallHead.y, k.sub, 0 );
		editGlassText( UnicodeString( u"Height" ), headFont, g.smallHeightHead.x, g.smallHeightHead.y, k.sub, 0 );
		for( Int side = 0; side < HUD_SMALL_SIDES; side++ )
			editGlassText( editSmallHeightWords( side ), headFont, g.smallHeightValue[ side ].x, g.smallHeightValue[ side ].y, k.ink, 0 );
		GameFont *boldFont = editGlassFont( u, 20.0f, 800 );
		GameFont *font = editGlassFont( u, 20.0f, 600 );
		for( Int l = 0; l < g.smallLines; l++ )
			editGlassText( editSmallLineName( g.smallLineKind[ l ], g.smallLineIndex[ l ] ), g.smallLineKind[ l ] == EDIT_SW_LINE_ROW ? font : boldFont,
										 g.smallLineName[ l ].x, g.smallLineName[ l ].y, k.ink, -1 );
		editGlassText( UnicodeString( u"Move both sides together" ), boldFont, g.smallTogetherName.x, g.smallTogetherName.y, k.ink, -1 );
		return;
	}
	const EditPalette &c = *theEditColors;
	GameFont *titleFont = editFont( u, 18, TRUE );
	GameFont *headFont = editFont( u, 12, TRUE );
	GameFont *boldFont = editFont( u, 14, TRUE );
	GameFont *font = editFont( u, 14, FALSE );
	TheDisplay->beginBatch2D();
	editDrawWindow( g, g.smallMenuWin, &g.smallMenuTitle );
	for( Int l = 0; l < g.smallLines; l++ )
	{
		const IRegion2D &t = g.smallTick[ l ];
		editDrawBox( g, t, state[ l ] == 2, FALSE, hover == HIT_SMALL_TICK_FIRST + l );
		if( state[ l ] == 1 )
		{
			const Int w = t.hi.x - t.lo.x;
			editFill( editRect( t.lo.x + w / 4, ( t.lo.y + t.hi.y ) / 2 - MAX( 1, w / 14 ), w / 2, MAX( 2, w / 7 ) ), c.gold );
		}
	}
	editDrawBox( g, g.smallTogetherTick, together, FALSE, hover == HIT_SMALL_TOGETHER );
	// (G22) each column's slide standing up beside its buttons, an arrow at each end
	for( Int side = 0; side < HUD_SMALL_SIDES; side++ )
	{
		const IRegion2D &track = g.smallHeightTrack[ side ];
		if( track.hi.y <= track.lo.y )
			continue;
		const Int cx = ( track.lo.x + track.hi.x ) / 2;
		const Bool room = HudSmall_heightMax( side ) > 0;
		const Int up = HIT_SMALL_HEIGHT_FIRST + side * 3;
		const Int ar = editPx( u, 7 );
		editTriangle( cx, ( g.smallHeightUp[ side ].lo.y + g.smallHeightUp[ side ].hi.y ) / 2, ar, 0,
									!room ? c.textDim : ( hover == up ? c.gold : c.text ) );
		editTriangle( cx, ( g.smallHeightDown[ side ].lo.y + g.smallHeightDown[ side ].hi.y ) / 2, ar, 1,
									!room ? c.textDim : ( hover == up + 2 ? c.gold : c.text ) );
		const Int tw = MAX( 4, editPx( u, 8 ) );
		const IRegion2D bar = editRect( cx - tw / 2, track.lo.y, tw, track.hi.y - track.lo.y );
		editFill( bar, c.field );
		if( room )
		{
			const Int ky = editSmallHeightKnobY( g, side );
			if( ky < bar.hi.y )
				editFill( editRect( bar.lo.x, ky, tw, bar.hi.y - ky ), c.fieldFill );
		}
		editRim( bar, 1, c.fieldRim );
		if( room )
		{
			const Int ky = editSmallHeightKnobY( g, side );
			editDiamond( cx, ky, editPx( u, 10 ), GameMakeColor( 20, 24, 30, 255 ) );
			editDiamond( cx, ky, editPx( u, 8 ), GameMakeColor( 214, 222, 232, 255 ) );
			editDiamond( cx, ky, editPx( u, 4 ), GameMakeColor( 150, 160, 172, 255 ) );
		}
	}
	TheDisplay->endBatch2D();
	editText( UnicodeString( u"Small buttons" ), titleFont, ( g.smallMenuTitle.lo.x + g.smallMenuTitle.hi.x ) / 2,
						( g.smallMenuTitle.lo.y + g.smallMenuTitle.hi.y ) / 2, c.text, 0 );
	editText( UnicodeString( u"Don't show" ), headFont, g.smallHead.x, g.smallHead.y, c.gold, 0 );
	editText( UnicodeString( u"Height" ), headFont, g.smallHeightHead.x, g.smallHeightHead.y, c.gold, 0 );
	for( Int side = 0; side < HUD_SMALL_SIDES; side++ )
		editText( editSmallHeightWords( side ), headFont, g.smallHeightValue[ side ].x, g.smallHeightValue[ side ].y, c.text, 0 );
	for( Int l = 0; l < g.smallLines; l++ )
		editText( editSmallLineName( g.smallLineKind[ l ], g.smallLineIndex[ l ] ), g.smallLineKind[ l ] == EDIT_SW_LINE_ROW ? font : boldFont,
							g.smallLineName[ l ].x, g.smallLineName[ l ].y, c.text, -1 );
	editText( UnicodeString( u"Move both sides together" ), boldFont, g.smallTogetherName.x, g.smallTogetherName.y, c.text, -1 );
}

static void editDrawConfirm( const EditLayout &g, Int hover )
{
	if( !g.confirm )
		return;
	if( g.glass )
	{
		editDrawConfirmGlass( g, hover );
		return;
	}
	const EditPalette &c = *theEditColors;
	GameFont *font = editFont( g.u, 16, FALSE );
	TheDisplay->beginBatch2D();
	editDrawWindow( g, g.confirmWin, NULL );
	for( Int i = 0; i < 3; i++ )
		editDrawButtonShape( g, g.confirmButton[ i ], TRUE, hover == HIT_CONFIRM_SAVE + i, theEditPressed == HIT_CONFIRM_SAVE + i );
	TheDisplay->endBatch2D();
	const Int cx = ( g.confirmWin.lo.x + g.confirmWin.hi.x ) / 2;
	editText( UnicodeString( u"If you exit now you will lose any unsaved changes." ), font, cx, g.confirmWin.lo.y + editPx( g.u, 28 ), c.text, 0 );
	editText( UnicodeString( u"How would you like to proceed?" ), font, cx, g.confirmWin.lo.y + editPx( g.u, 54 ), c.text, 0 );
	static const WideChar *const labels[ 3 ] = { u"Save and Exit", u"Exit", u"Cancel" };
	for( Int i = 0; i < 3; i++ )
		editText( UnicodeString( labels[ i ] ), font, ( g.confirmButton[ i ].lo.x + g.confirmButton[ i ].hi.x ) / 2,
							( g.confirmButton[ i ].lo.y + g.confirmButton[ i ].hi.y ) / 2, hover == HIT_CONFIRM_SAVE + i ? c.lime : c.gold, 0 );
}

static void editDrawTip( const EditLayout &g, Int hover )
{
	if( !g.tip )
		return;
	if( g.glass )
	{
		editDrawTipGlass( g, hover );
		return;
	}
	const EditPalette &c = *theEditColors;
	GameFont *font = editFont( g.u, 15, FALSE );
	const IRegion2D &win = g.tipWin;
	TheDisplay->beginBatch2D();
	if( g.tipTargeted )
	{
		// (2026-12-05 G15) the small button the tip is about, ringed and breathing
		UnsignedByte rr, gg, bb, aa;
		GameGetColorComponents( c.tipRim, &rr, &gg, &bb, &aa );
		editRim( editGrow( g.tipTarget, editPx( g.u, 5 ), editPx( g.u, 5 ) ), MAX( 2, editPx( g.u, 3 ) ), GameMakeColor( rr, gg, bb, editPulse( 120, 255 ) ) );
	}
	// dark at the top, warming to a dark gold at the foot, inside WoW's bright gold rim
	const Int h = win.hi.y - win.lo.y;
	const Int bands = 8;
	for( Int b = 0; b < bands; b++ )
	{
		const Real t = (Real)b / ( bands - 1 );
		UnsignedByte r1, g1, b1, a1, r2, g2, b2, a2;
		GameGetColorComponents( c.tip, &r1, &g1, &b1, &a1 );
		GameGetColorComponents( c.tipLow, &r2, &g2, &b2, &a2 );
		const Color band = GameMakeColor( REAL_TO_INT( r1 + ( r2 - r1 ) * t * t ), REAL_TO_INT( g1 + ( g2 - g1 ) * t * t ),
																			REAL_TO_INT( b1 + ( b2 - b1 ) * t * t ), a1 );
		const Int top = win.lo.y + h * b / bands, bottom = win.lo.y + h * ( b + 1 ) / bands;
		TheDisplay->drawFillRect( win.lo.x, top, win.hi.x - win.lo.x, bottom - top, band );
	}
	const Int rim = MAX( 2, editPx( g.u, 3 ) );
	editRim( win, rim, c.tipRim );
	if( g.tipSide != 0 )
	{
		// the arrow from the tip's side to what it is about
		const Int size = editPx( g.u, 18 );
		const Int cy = MAX( win.lo.y + size, MIN( win.hi.y - size, g.tipPoint.y ) );
		const Int baseX = g.tipSide < 0 ? win.lo.x : win.hi.x;
		const Int length = g.tipSide < 0 ? baseX - g.tipPoint.x : g.tipPoint.x - baseX;
		for( Int i = 0; i <= length; i++ )
		{
			const Int half = size * ( length - i ) / MAX( 1, length );
			const Int x = g.tipSide < 0 ? baseX - i : baseX + i;
			TheDisplay->drawFillRect( x, cy - half, 1, 2 * half + 1, c.tipRim );
		}
	}
	editDrawButtonShape( g, g.tipButton, TRUE, hover == HIT_TIP_BUTTON, theEditPressed == HIT_TIP_BUTTON );
	TheDisplay->endBatch2D();
	DisplayString *text = editString( editTutorialText( theEditTutorial ), font, g.tipTextWidth );
	if( text )
		text->draw( win.lo.x + editPx( g.u, 20 ), win.lo.y + editPx( g.u, 18 ), c.text, c.shadow, 1, 1 );
	editText( UnicodeString( theEditTutorial == TUTORIAL_STEPS - 1 ? u"Got It" : u"Next" ), font,
						( g.tipButton.lo.x + g.tipButton.hi.x ) / 2, ( g.tipButton.lo.y + g.tipButton.hi.y ) / 2,
						hover == HIT_TIP_BUTTON ? c.lime : c.gold, 0 );
}

static void editClickSound( Bool enabled );
//-------------------------------------------------------------------------------------------------
// (hud3, 2026-12-03, picture 5) A small button's own little window: right-click the button in a game, or click
// its box in Edit Mode.  Titled with its bar's name: "Slide Down (only this bar)" - how far that bar goes, and it alone,
// the bar moving there live while the slide is dragged - and for the minimap and the selection
// bar whether its button blinks in its alarm's colour while the bar is down.  The Talking Head window's holds whether
// it pops up for talking heads and films.  In a game it is a window of its own, the game going on round it, and what it
// changes is written at once; in Edit Mode it is drawn and clicked as part of Edit Mode, and Save keeps it.
//-------------------------------------------------------------------------------------------------
enum SlideWinHit
{
	SLIDEWIN_NONE = 0, SLIDEWIN_BLOCK, SLIDEWIN_TITLE, SLIDEWIN_CLOSE, SLIDEWIN_LESS, SLIDEWIN_TRACK, SLIDEWIN_MORE,
	SLIDEWIN_BLINK, SLIDEWIN_POPUPS,
	SLIDEWIN_VALUE			///< (2026-12-04) its percent, typed with a click
};

struct SlideWinLayout
{
	Real u;
	Int W, H;
	Int which;
	IRegion2D win, title, close;
	Bool slider;
	ICoord2D label, value;
	IRegion2D less, track, more;
	IRegion2D valueBox;			///< (2026-12-04) its percent's spot: a click on it types one
	Bool blinkRow;
	IRegion2D blink;
	Bool popupsRow;
	IRegion2D popups;
	ICoord2D note;
	Bool glass;							///< (2026-12-04) Frosted Glass: drawn in the glass
	Int look;
};

static Int theSlideWinWhich = -1;					///< whose window is up, -1 none
static ICoord2D theSlideWinShift = { 0, 0 };	///< dragged by its title from where it was placed
static Int theSlideWinDrag = SLIDEWIN_NONE;		///< SLIDEWIN_TRACK or SLIDEWIN_TITLE while held
static ICoord2D theSlideWinGrab = { 0, 0 };
static ICoord2D theSlideWinGrabShift = { 0, 0 };
static Int theSlideWinPressed = SLIDEWIN_NONE;
static GameWindow *theSlideWinWindow = NULL;			///< its own window, in a game (Edit Mode draws it itself)
static Int theSlideWinHover = SLIDEWIN_NONE;
/// (2026-12-05) the Talking Head button's box as its slide was taken: while that slide is dragged the window it slides, and
/// its button with it, go sideways, and this little window stays where it stood, so its slide never runs from under the pointer
static IRegion2D theSlideWinHeldButton;

/// (2026-12-05) the slide a small button's window sets: its bar's (0-2), or the Talking Head window's own
static Int slideWinDrop( Int which )
{
	return which == HUD_SLIDE_TALKING_HEAD ? (Int)HUD_DROP_TALKING_HEAD_WINDOW : which;
}

/// ...its row's words (the Talking Head window slides to the left, and is no bar)
static const WideChar *slideWinLabel( Int which )
{
	return which == HUD_SLIDE_TALKING_HEAD ? u"Slide Left" : u"Slide Down";
}

static const WideChar *slideWinOnly( Int which )
{
	return which == HUD_SLIDE_TALKING_HEAD ? u"(only this window)" : u"(only this bar)";
}

/// the layout Edit Mode's drawing helpers read (they ask it for the unit only)
static EditLayout slideWinHelperLayout( const SlideWinLayout &s )
{
	EditLayout g;
	g.u = s.u;
	g.W = s.W;
	g.H = s.H;
	g.glass = s.glass;
	g.look = s.look;
	g.sections = 0;
	g.glassWin = FALSE;
	return g;
}

static Bool slideWinMeasure( SlideWinLayout *s )
{
	s->which = theSlideWinWhich;
	if( s->which < 0 || TheDisplay == NULL )
		return FALSE;
	IRegion2D button;
	if( !HudSlideButton_rect( s->which, &button ) )
		return FALSE;
	if( s->which == HUD_SLIDE_TALKING_HEAD )
	{
		if( theSlideWinDrag == SLIDEWIN_TRACK )
			button = theSlideWinHeldButton;
		else
			theSlideWinHeldButton = button;
	}
	s->W = TheDisplay->getWidth();
	s->H = TheDisplay->getHeight();
	const Real u = MAX( 0.75f, s->H / 1080.0f );
	s->u = u;
	s->glass = editGlassOn();
	s->look = editGlassLookNow();
	if( s->glass )
	{
		// (2026-12-04) Frosted Glass: its title, the slider under its label, the boxes, a note - the picture's pitches
		auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
		const Int titleW = editTextWidth( UnicodeString( HudSlideButton_name( s->which ) ), editGlassFont( u, 26.0f, 800 ) );
		s->slider = s->which < HUD_SLIDE_BUTTONS;		// (2026-12-05) the Talking Head window's too
		s->blinkRow = HudSlideButton_hasAlarm( s->which );
		s->popupsRow = s->which == HUD_SLIDE_TALKING_HEAD;
		const Int pw = MAX( dp( 452 ), titleW + dp( 128 ) );
		const Int ph = dp( 70 ) + ( s->slider ? dp( 90 ) : 0 ) + ( s->blinkRow ? dp( 44 ) : 0 ) + ( s->popupsRow ? dp( 44 ) : 0 ) + dp( 52 );
		const Int gap = dp( HudEditMode_isOn() ? 53.0f : 19.0f );
		const Int bx = ( button.lo.x + button.hi.x ) / 2;
		Int x = bx < s->W / 2 ? button.lo.x : button.hi.x - pw, y = button.lo.y - gap - ph;
		if( y < 0 )
			y = button.hi.y + gap;
		IRegion2D win = editRect( x + theSlideWinShift.x, y + theSlideWinShift.y, pw, ph );
		editClampOnScreen( &win, s->W, s->H );
		s->win = win;
		const Int px = win.lo.x, py = win.lo.y;
		s->title = editRect( px, py, pw, dp( 64 ) );
		s->close = editRect( win.hi.x - dp( 55 ), py + dp( 19 ), dp( 38 ), dp( 38 ) );
		Int next = py + dp( 70 );
		if( s->slider )
		{
			s->label.x = px + dp( 26 );
			s->label.y = next + dp( 16 );
			next += dp( 40 );
			s->value.x = win.hi.x - dp( 22 );
			s->value.y = next + dp( 20 );
			s->less = editRect( px + dp( 22 ), next + dp( 6 ), dp( 24 ), dp( 28 ) );
			s->more = editRect( win.hi.x - dp( 106 ), next + dp( 6 ), dp( 24 ), dp( 28 ) );
			s->track = editRect( s->less.hi.x + dp( 4 ), next + dp( 17 ), s->more.lo.x - dp( 6 ) - ( s->less.hi.x + dp( 4 ) ), dp( 6 ) );
			// (2026-12-04) its percent, at the right: where editTypingDraw puts it
			UnicodeString percent;
			percent.format( u"%d%%", HudDrop_percent( slideWinDrop( s->which ) ) );
			Int vw = 0, vh = 0;
			editTextSize( percent, editGlassFont( u, 22.0f, 700 ), 0, &vw, &vh );
			const Int vbh = MAX( vh + dp( 6 ), dp( 30 ) );
			s->valueBox = editRect( s->value.x - vw - dp( 6 ), s->value.y - vbh / 2, vw + 2 * dp( 6 ), vbh );
			next += dp( 50 );
		}
		if( s->blinkRow )
		{
			s->blink = editRect( px + dp( 26 ), next + dp( 6 ), dp( 28 ), dp( 28 ) );
			next += dp( 44 );
		}
		if( s->popupsRow )
		{
			s->popups = editRect( px + dp( 26 ), next + dp( 6 ), dp( 28 ), dp( 28 ) );
			next += dp( 44 );
		}
		s->note.x = px + dp( 26 );
		s->note.y = next + dp( 16 );
		return TRUE;
	}
	GameFont *rowFont = editFont( u, 16, FALSE );
	Int titleW = 0, titleH = 0, labelW = 0, labelH = 0, valueW = 0, valueH = 0;
	editTextSize( UnicodeString( HudSlideButton_name( s->which ) ), editFont( u, 18, TRUE ), 0, &titleW, &titleH );
	editTextSize( UnicodeString( u"Slide Down" ), rowFont, 0, &labelW, &labelH );
	editTextSize( UnicodeString( u"100%" ), rowFont, 0, &valueW, &valueH );
	s->slider = s->which < HUD_SLIDE_BUTTONS;		// (2026-12-05) the Talking Head window's too
	s->blinkRow = HudSlideButton_hasAlarm( s->which );
	s->popupsRow = s->which == HUD_SLIDE_TALKING_HEAD;
	const Int pw = MAX( editPx( u, 430 ), titleW + editPx( u, 96 ) );
	const Int ph = editPx( u, 56 + ( s->slider ? 80 : 0 ) + ( s->blinkRow ? 40 : 0 ) + ( s->popupsRow ? 40 : 0 ) + 34 );
	// above its button, reaching from it toward the screen's middle - beside the selection bar it so stays clear of the
	// big button's tabs (hud3b, the pictures: centred over the button it covered the big button); in Edit Mode clear of
	// the button's name over it too; below when there is no room above
	const Int gap = editPx( u, HudEditMode_isOn() ? 40 : 14 );
	const Int bx = ( button.lo.x + button.hi.x ) / 2;
	Int x = bx < s->W / 2 ? button.lo.x : button.hi.x - pw, y = button.lo.y - gap - ph;
	if( y < 0 )
		y = button.hi.y + gap;
	IRegion2D win = editRect( x + theSlideWinShift.x, y + theSlideWinShift.y, pw, ph );
	editClampOnScreen( &win, s->W, s->H );
	s->win = win;
	const Int px = win.lo.x, py = win.lo.y;
	const Int box = editPx( u, 24 );
	s->title = editRect( px, py, pw, editPx( u, 40 ) );
	s->close = editRect( win.hi.x - editPx( u, 32 ), py + editPx( u, 8 ), editPx( u, 24 ), editPx( u, 24 ) );
	Int next = py + editPx( u, 52 );
	if( s->slider )
	{
		s->label.x = px + editPx( u, 22 );
		s->label.y = next + box / 2;
		next += editPx( u, 36 );
		s->value.x = px + pw - editPx( u, 22 ) - valueW;
		s->value.y = next + box / 2;
		s->more = editRect( s->value.x - editPx( u, 28 ), next, editPx( u, 18 ), box );
		s->less = editRect( px + editPx( u, 22 ), next, editPx( u, 18 ), box );
		s->track = editRect( s->less.hi.x + editPx( u, 4 ), next + box / 2 - editPx( u, 4 ), s->more.lo.x - editPx( u, 4 ) - ( s->less.hi.x + editPx( u, 4 ) ),
												 editPx( u, 8 ) );
		// (2026-12-04) its percent: where editTypingDraw puts it
		UnicodeString percent;
		percent.format( u"%d%%", HudDrop_percent( slideWinDrop( s->which ) ) );
		Int pw2 = 0, ph2 = 0;
		editTextSize( percent, rowFont, 0, &pw2, &ph2 );
		s->valueBox = editRect( s->value.x - editPx( u, 5 ), s->value.y - ( ph2 + editPx( u, 6 ) ) / 2, pw2 + editPx( u, 10 ), ph2 + editPx( u, 6 ) );
		next += editPx( u, 44 );
	}
	if( s->blinkRow )
	{
		s->blink = editRect( px + editPx( u, 22 ), next, box, box );
		next += editPx( u, 40 );
	}
	if( s->popupsRow )
	{
		s->popups = editRect( px + editPx( u, 22 ), next, box, box );
		next += editPx( u, 40 );
	}
	s->note.x = px + editPx( u, 22 );
	s->note.y = next + editPx( u, 10 );
	return TRUE;
}

static Int slideWinHit( const SlideWinLayout &s, Int x, Int y )
{
	if( !editIn( s.win, x, y ) )
		return SLIDEWIN_NONE;
	if( editIn( s.close, x, y ) )
		return SLIDEWIN_CLOSE;
	if( s.slider )
	{
		if( editIn( s.valueBox, x, y ) )
			return SLIDEWIN_VALUE;
		if( editIn( s.less, x, y ) )
			return SLIDEWIN_LESS;
		if( editIn( s.more, x, y ) )
			return SLIDEWIN_MORE;
		if( editIn( editGrow( s.track, editPx( s.u, 8 ), editPx( s.u, 10 ) ), x, y ) )
			return SLIDEWIN_TRACK;
	}
	if( s.blinkRow && editIn( editRect( s.blink.lo.x, s.blink.lo.y, s.win.hi.x - s.blink.lo.x - editPx( s.u, 12 ), s.blink.hi.y - s.blink.lo.y ), x, y ) )
		return SLIDEWIN_BLINK;
	if( s.popupsRow && editIn( editRect( s.popups.lo.x, s.popups.lo.y, s.win.hi.x - s.popups.lo.x - editPx( s.u, 12 ), s.popups.hi.y - s.popups.lo.y ), x, y ) )
		return SLIDEWIN_POPUPS;
	if( editIn( s.title, x, y ) )
		return SLIDEWIN_TITLE;
	return SLIDEWIN_BLOCK;
}

/// (2026-12-04) Frosted Glass: the small button's own window in the glass, in a game and in Edit Mode
static void slideWinDrawGlass( const SlideWinLayout &s, const EditLayout &g, Int hover )
{
	const EditGlassInk k = editGlassInk( s.look );
	const Real u = s.u;
	auto dp = [ u ]( Real px ) -> Int { return editDp( u, px ); };
	const Int percent = s.slider ? HudDrop_percent( slideWinDrop( s.which ) ) : 0;
	const Bool blinks = s.blinkRow && HudSlideButton_blinks( s.which );
	const Bool popups = s.popupsRow && HudTalkingHead_popups();
	editGlassBox( GLASS_MENU, s.look, s.win, (Real)dp( 30 ) );
	{
		EditGlassRun ctrl( GLASS_BUTTON, s.look );
		const ICoord2D close = editMiddle( s.close );
		ctrl.circle( close.x, close.y, dp( 19 ), hover == SLIDEWIN_CLOSE );
		if( s.blinkRow && !blinks )
			ctrl.add( s.blink, (Real)dp( 7 ), hover == SLIDEWIN_BLINK );
		if( s.popupsRow && !popups )
			ctrl.add( s.popups, (Real)dp( 7 ), hover == SLIDEWIN_POPUPS );
	}
	{
		EditGlassRun on( GLASS_ON, s.look );
		if( blinks )
			on.add( s.blink, (Real)dp( 7 ), hover == SLIDEWIN_BLINK );
		if( popups )
			on.add( s.popups, (Real)dp( 7 ), hover == SLIDEWIN_POPUPS );
	}
	if( s.slider )
	{
		TheDisplay->beginBatch2D();
		editGlassSlider( g, k, s.less, s.track, s.more, ( percent - HUD_DROP_MIN_PERCENT ) / (Real)( HUD_DROP_MAX_PERCENT - HUD_DROP_MIN_PERCENT ),
										 hover == SLIDEWIN_LESS ? -1 : ( hover == SLIDEWIN_MORE ? 1 : 0 ), EDIT_PAINT_ACCENT, 0, 0 );
		TheDisplay->endBatch2D();
	}
	const ICoord2D close = editMiddle( s.close );
	editGlassCross( close.x, close.y, dp( 22 ), k.ink );
	if( blinks )
		editGlassTick( s.blink, k.dark );
	if( popups )
		editGlassTick( s.popups, k.dark );
	editGlassText( UnicodeString( HudSlideButton_name( s.which ) ), editGlassFont( u, 26.0f, 800 ), ( s.win.lo.x + s.win.hi.x ) / 2,
								 s.win.lo.y + dp( 37 ), k.ink, 0 );
	GameFont *rowFont = editGlassFont( u, 21.5f, 600 );
	GameFont *tickFont = editGlassFont( u, 20.5f, 600 );
	if( s.slider )
	{
		const UnicodeString label( slideWinLabel( s.which ) );
		editGlassText( label, rowFont, s.label.x, s.label.y, k.ink, -1 );
		editGlassText( UnicodeString( slideWinOnly( s.which ) ), rowFont, s.label.x + editTextWidth( label, rowFont ) + dp( 10 ), s.label.y, k.sub, -1 );
		UnicodeString value;
		value.format( u"%d%%", percent );
		// (2026-12-04) typed with a click on it
		editTypingDraw( g, editTypeId( HIT_SLIDE_WINDOW, s.which ), value, editGlassFont( u, 22.0f, 700 ), s.value.x, s.value.y, k.ink, 1,
										hover == SLIDEWIN_VALUE );
	}
	if( s.blinkRow )
		editGlassText( UnicodeString( s.which == 0 ? u"Blink on the Attack Alarm" : u"Blink on the Promotion Alarm" ), tickFont,
									 s.blink.hi.x + dp( 12 ), ( s.blink.lo.y + s.blink.hi.y ) / 2, k.ink, -1 );
	if( s.popupsRow )
		editGlassText( UnicodeString( u"Pop up for talking heads and films" ), tickFont, s.popups.hi.x + dp( 12 ), ( s.popups.lo.y + s.popups.hi.y ) / 2,
									 k.ink, -1 );
	const WideChar *note = HudEditMode_isOn() ? u"Drag the small button to move it along its edge." : u"The big button still moves all the bars.";
	if( theSlideWinDrag == SLIDEWIN_TRACK )
		note = s.popupsRow ? u"Dragging the slider moves the window live." : u"Dragging the slider moves the bar live.";
	else if( s.popupsRow )
		note = HudTalkingHead_popups() ? u"It slides out again when the film ends." : u"Off: no picture, but you still hear the voice.";
	else if( s.blinkRow && !s.slider )
		note = u"";
	editGlassText( UnicodeString( note ), editGlassFont( u, 18.0f, 600 ), s.note.x, s.note.y, k.sub, -1 );
}

static void slideWinDraw( const SlideWinLayout &s, Int hover )
{
	if( theEditColors == NULL )
		theEditColors = NEW EditPalette;
	const EditPalette &c = *theEditColors;
	const EditLayout g = slideWinHelperLayout( s );
	if( s.glass )
	{
		slideWinDrawGlass( s, g, hover );
		return;
	}
	GameFont *titleFont = editFont( s.u, 18, TRUE );
	GameFont *font = editFont( s.u, 16, FALSE );
	GameFont *noteFont = editFont( s.u, 14, FALSE );
	const Int percent = s.slider ? HudDrop_percent( slideWinDrop( s.which ) ) : 0;
	TheDisplay->beginBatch2D();
	editDrawWindow( g, s.win, &s.title );
	editDrawClose( g, s.close, hover == SLIDEWIN_CLOSE );
	if( s.slider )
		editDrawSliderShape( g, s.less, s.track, s.more, ( percent - HUD_DROP_MIN_PERCENT ) / (Real)( HUD_DROP_MAX_PERCENT - HUD_DROP_MIN_PERCENT ),
												 hover == SLIDEWIN_LESS ? -1 : ( hover == SLIDEWIN_MORE ? 1 : 0 ) );
	if( s.blinkRow )
		editDrawBox( g, s.blink, HudSlideButton_blinks( s.which ), FALSE, hover == SLIDEWIN_BLINK );
	if( s.popupsRow )
		editDrawBox( g, s.popups, HudTalkingHead_popups(), FALSE, hover == SLIDEWIN_POPUPS );
	TheDisplay->endBatch2D();
	editText( UnicodeString( HudSlideButton_name( s.which ) ), titleFont, ( s.title.lo.x + s.title.hi.x ) / 2, ( s.title.lo.y + s.title.hi.y ) / 2, c.text, 0 );
	if( s.slider )
	{
		Int lw = 0, lh = 0;
		editTextSize( UnicodeString( slideWinLabel( s.which ) ), font, 0, &lw, &lh );
		editText( UnicodeString( slideWinLabel( s.which ) ), font, s.label.x, s.label.y, c.text, -1 );
		editText( UnicodeString( slideWinOnly( s.which ) ), font, s.label.x + lw + editPx( s.u, 10 ), s.label.y, c.gold, -1 );
		UnicodeString value;
		value.format( u"%d%%", percent );
		// (2026-12-04) typed with a click on it
		editTypingDraw( g, editTypeId( HIT_SLIDE_WINDOW, s.which ), value, font, s.value.x, s.value.y, c.gold, -1, hover == SLIDEWIN_VALUE );
	}
	if( s.blinkRow )
		editText( UnicodeString( s.which == 0 ? u"Blink on the Attack Alarm" : u"Blink on the Promotion Alarm" ), font,
							s.blink.hi.x + editPx( s.u, 12 ), ( s.blink.lo.y + s.blink.hi.y ) / 2, c.text, -1 );
	if( s.popupsRow )
		editText( UnicodeString( u"Pop up for talking heads and films" ), font, s.popups.hi.x + editPx( s.u, 12 ), ( s.popups.lo.y + s.popups.hi.y ) / 2,
							c.text, -1 );
	const WideChar *note = HudEditMode_isOn() ? u"Drag the small button to move it along its edge." : u"The big button still moves all the bars.";
	if( theSlideWinDrag == SLIDEWIN_TRACK )
		note = s.popupsRow ? u"Dragging the slider moves the window live." : u"Dragging the slider moves the bar live.";
	else if( s.popupsRow )
		note = HudTalkingHead_popups() ? u"It slides out again when the film ends." : u"Off: no picture, but you still hear the voice.";
	else if( s.blinkRow && !s.slider )
		note = u"";
	editText( UnicodeString( note ), noteFont, s.note.x, s.note.y, c.textDim, -1 );
}

/// the slide from where the pointer is on its track: the bar there at once, and shown there while it is dragged
static void slideWinFromTrack( const SlideWinLayout &s, Int x )
{
	if( !s.slider )
		return;
	const Real t = editTrackValue( s.track, x );
	const Int percent = REAL_TO_INT_FLOOR( HUD_DROP_MIN_PERCENT + t * ( HUD_DROP_MAX_PERCENT - HUD_DROP_MIN_PERCENT ) + 0.5f );
	const Int drop = slideWinDrop( s.which );		// (2026-12-05) the Talking Head window's own slide on its button
	HudDrop_setPercent( drop, percent );
	HudDrop_setPreview( drop, HudDrop_percent( drop ) );
}

/// what changed in the window kept: at once in a game (there is no Save there), with the layout in Edit Mode
static void slideWinKeep( Int which )
{
	if( !HudEditMode_isOn() && which >= 0 && which < HUD_SLIDE_BUTTONS )		// (2026-12-05) the Talking Head window's slide too
		HudSlideButton_saveNow( which );
}

/// (2026-12-04) its percent typed: kept as its slide keeps it.  (2026-12-05) as typed, in steps of 1%
static HudTypingField editSlideWindowField( Int which )
{
	const Int drop = slideWinDrop( which );
	return HudTyping_number( editTypeId( HIT_SLIDE_WINDOW, which ), HUD_DROP_MIN_PERCENT, HUD_DROP_MAX_PERCENT, 1, u"%",
		[ drop ]() { return HudDrop_percent( drop ); }, [ which, drop ]( Int v ) { HudDrop_setPercent( drop, v ); slideWinKeep( which ); } );
}

/// a press in the window; FALSE when it was not on it
static Bool slideWinPress( Int x, Int y )
{
	SlideWinLayout s;
	if( !slideWinMeasure( &s ) )
		return FALSE;
	const Int hit = slideWinHit( s, x, y );
	if( hit == SLIDEWIN_NONE )
		return FALSE;
	theSlideWinPressed = hit;
	if( hit != SLIDEWIN_BLOCK && hit != SLIDEWIN_TITLE )
		editClickSound( TRUE );
	if( hit == SLIDEWIN_TRACK )
	{
		theSlideWinDrag = SLIDEWIN_TRACK;
		slideWinFromTrack( s, x );
	}
	else if( hit == SLIDEWIN_TITLE )
	{
		theSlideWinDrag = SLIDEWIN_TITLE;
		theSlideWinGrab.x = x;
		theSlideWinGrab.y = y;
		theSlideWinGrabShift = theSlideWinShift;
	}
	return TRUE;
}

static void slideWinDragTo( Int x, Int y )
{
	SlideWinLayout s;
	if( !slideWinMeasure( &s ) )
		return;
	if( theSlideWinDrag == SLIDEWIN_TRACK )
		slideWinFromTrack( s, x );
	else if( theSlideWinDrag == SLIDEWIN_TITLE )
	{
		theSlideWinShift.x = theSlideWinGrabShift.x + x - theSlideWinGrab.x;
		theSlideWinShift.y = theSlideWinGrabShift.y + y - theSlideWinGrab.y;
	}
}

static void slideWinRelease( Int x, Int y )
{
	const Int drag = theSlideWinDrag;
	const Int pressed = theSlideWinPressed;
	theSlideWinDrag = SLIDEWIN_NONE;
	theSlideWinPressed = SLIDEWIN_NONE;
	const Int which = theSlideWinWhich;
	if( drag == SLIDEWIN_TRACK )
	{
		HudDrop_setPreview( -1, -1 );
		slideWinKeep( which );
		return;
	}
	if( drag != SLIDEWIN_NONE )
		return;
	SlideWinLayout s;
	if( !slideWinMeasure( &s ) || slideWinHit( s, x, y ) != pressed )
		return;
	switch( pressed )
	{
		case SLIDEWIN_CLOSE:
			HudSlideWindow_close();
			break;
		case SLIDEWIN_LESS:
		case SLIDEWIN_MORE:
			// (2026-12-05) 1% a click, as every percent's arrows
			HudDrop_setPercent( slideWinDrop( which ), HudDrop_percent( slideWinDrop( which ) ) + ( pressed == SLIDEWIN_MORE ? 1 : -1 ) );
			slideWinKeep( which );
			break;
		case SLIDEWIN_BLINK:
			HudSlideButton_setBlinks( which, !HudSlideButton_blinks( which ) );
			slideWinKeep( which );
			break;
		case SLIDEWIN_POPUPS:
			HudTalkingHead_setPopups( !HudTalkingHead_popups() );
			break;
		case SLIDEWIN_VALUE:
			// (2026-12-04) its percent typed: the keys go to Edit Mode's window in it, to its own in a game
			if( s.slider )
				HudTyping_begin( editSlideWindowField( which ), s.valueBox, HudEditMode_isOn() ? theEditWindow : theSlideWinWindow );
			break;
		default:
			break;
	}
}

/// its own window's input, in a game: the game goes on round it
static WindowMsgHandledType slideWinInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	const Int x = (Int)( mData1 & 0xFFFF ), y = (Int)( ( mData1 >> 16 ) & 0xFFFF );
	switch( msg )
	{
		case GWM_LEFT_DOWN:
			HudTyping_pressAt( x, y );		// (2026-12-04) a percent being typed goes in on a press anywhere else
			if( slideWinPress( x, y ) && theSlideWinDrag != SLIDEWIN_NONE && TheWindowManager )
				TheWindowManager->winCapture( window );
			return MSG_HANDLED;
		case GWM_CHAR:
			// (2026-12-04) it has the keyboard only while its percent is typed: every key is the box's.  (G4) With
			// no box open a key is not its to take, as GlassReplay.cpp's windows leave it
			if( !HudTyping_isOn() )
				return MSG_IGNORED;
			HudTyping_key( (UnsignedByte)mData1, (Int)mData2 );
			return MSG_HANDLED;
		case GWM_LEFT_DRAG:
			slideWinDragTo( x, y );
			return MSG_HANDLED;
		case GWM_LEFT_UP:
			if( TheWindowManager && TheWindowManager->winGetCapture() == window )
				TheWindowManager->winRelease( window );
			slideWinRelease( x, y );
			return MSG_HANDLED;
		case GWM_MOUSE_POS:
		{
			SlideWinLayout s;
			theSlideWinHover = slideWinMeasure( &s ) ? slideWinHit( s, x, y ) : SLIDEWIN_NONE;
			return MSG_HANDLED;
		}
		case GWM_MOUSE_LEAVING:
			theSlideWinHover = SLIDEWIN_NONE;
			return MSG_HANDLED;
		case GWM_RIGHT_DOWN:
		case GWM_RIGHT_UP:
		case GWM_LEFT_DOUBLE_CLICK:
		case GWM_RIGHT_DOUBLE_CLICK:
		case GWM_MIDDLE_DOWN:
		case GWM_MIDDLE_UP:
		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
			return MSG_HANDLED;		// the window's own: never an order to what is under it
		default:
			return MSG_IGNORED;
	}
}

static void slideWinDrawOwn( GameWindow *window, WinInstanceData * )
{
	SlideWinLayout s;
	if( HudEditMode_isOn() || !slideWinMeasure( &s ) )
		return;
	// what the pointer is over, read here: the window system hands out its moves only to some windows
	const MouseIO *io = TheMouse ? TheMouse->getMouseStatus() : NULL;
	Int hover = theSlideWinHover;
	if( io != NULL )
		hover = slideWinHit( s, io->pos.x, io->pos.y );
	// (2026-12-04) Frosted Glass: the deep bubble as the pointer comes onto one of its controls
	static Int heard = SLIDEWIN_NONE;
	const Bool control = theSlideWinDrag == SLIDEWIN_NONE && hover != SLIDEWIN_NONE && hover != SLIDEWIN_BLOCK && hover != SLIDEWIN_TITLE;
	if( control && hover != heard && GlassSound_isOn() )
		GlassSound_playSlot( GLASS_SLOT_MENUS );
	heard = control ? hover : SLIDEWIN_NONE;
	slideWinDraw( s, theSlideWinDrag == SLIDEWIN_NONE ? hover : SLIDEWIN_BLOCK );
}

static WindowMsgHandledType slideWinSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	// (2026-12-04) the keyboard, only while its percent is typed
	if( msg == GWM_INPUT_FOCUS && mData1 == TRUE && mData2 != 0 )
		*(Bool *)mData2 = HudTyping_isOn();
	if( msg == GWM_DESTROY )
		HudTyping_windowGone( window );
	if( msg == GWM_DESTROY && window == theSlideWinWindow )
		theSlideWinWindow = NULL;
	return MSG_HANDLED;
}

void HudSlideWindow_open( Int which )
{
	if( which < 0 || which >= HUD_SLIDE_BUTTONS )
		return;
	if( theSlideWinWhich == which && !HudEditMode_isOn() )
	{
		HudSlideWindow_close();		// a second right-click on the same button puts it away
		return;
	}
	theSlideWinWhich = which;
	theSlideWinShift.x = theSlideWinShift.y = 0;
	theSlideWinDrag = SLIDEWIN_NONE;
	theSlideWinPressed = SLIDEWIN_NONE;
	theSlideWinHover = SLIDEWIN_NONE;
	DEBUG_LOG(( "SLIDE BUTTON: the %ls button's window opened%s\n", HudSlideButton_name( which ), HudEditMode_isOn() ? " in Edit Mode" : "" ));
}

void HudSlideWindow_close( void )
{
	if( theSlideWinDrag == SLIDEWIN_TRACK )
		HudDrop_setPreview( -1, -1 );
	theSlideWinWhich = -1;
	theSlideWinDrag = SLIDEWIN_NONE;
	theSlideWinPressed = SLIDEWIN_NONE;
	if( theSlideWinWindow != NULL && TheWindowManager != NULL )
	{
		if( TheWindowManager->winGetCapture() == theSlideWinWindow )
			TheWindowManager->winRelease( theSlideWinWindow );
		TheWindowManager->winDestroy( theSlideWinWindow );
	}
	theSlideWinWindow = NULL;
}

Bool HudSlideWindow_isOpen( void )
{
	return theSlideWinWhich >= 0;
}

/// once a client frame: its own window where the layout has it, in a game; gone when its button is
static void slideWinUpdate( void )
{
	if( theSlideWinWhich < 0 )
		return;
	SlideWinLayout s;
	const Bool inGame = TheGameLogic != NULL && TheGameLogic->isInGame() && !TheGameLogic->isInShellGame();
	if( !inGame || !slideWinMeasure( &s ) )
	{
		HudSlideWindow_close();
		return;
	}
	if( HudEditMode_isOn() )
	{
		// Edit Mode draws it and takes its clicks itself: its own window is not wanted meanwhile
		if( theSlideWinWindow != NULL && TheWindowManager != NULL )
			TheWindowManager->winDestroy( theSlideWinWindow );
		theSlideWinWindow = NULL;
		return;
	}
	if( TheWindowManager == NULL )
		return;
	const Int w = s.win.hi.x - s.win.lo.x, h = s.win.hi.y - s.win.lo.y;
	if( theSlideWinWindow == NULL )
	{
		WinInstanceData instData;
		instData.init();
		BitSet( instData.m_style, GWS_USER_WINDOW );
		theSlideWinWindow = TheWindowManager->winCreate( NULL, WIN_STATUS_ENABLED, s.win.lo.x, s.win.lo.y, w, h, slideWinSystem, &instData );
		if( theSlideWinWindow == NULL )
			return;
		theSlideWinWindow->winSetInputFunc( slideWinInput );
		theSlideWinWindow->winSetDrawFunc( slideWinDrawOwn );
		theSlideWinWindow->winBringToTop();
	}
	ICoord2D at, size;
	theSlideWinWindow->winGetPosition( &at.x, &at.y );
	theSlideWinWindow->winGetSize( &size.x, &size.y );
	if( at.x != s.win.lo.x || at.y != s.win.lo.y )
		theSlideWinWindow->winSetPosition( s.win.lo.x, s.win.lo.y );
	if( size.x != w || size.y != h )
		theSlideWinWindow->winSetSize( w, h );
}

/// (Edit Mode) the small button under a point, -1 none
static Int editSlideButtonAt( Int x, Int y )
{
	for( Int b = 0; b < HUD_SLIDE_BUTTONS; b++ )
	{
		IRegion2D r;
		if( HudSlideButton_rect( b, &r ) && editIn( r, x, y ) )
			return b;
	}
	return -1;
}

/// (Edit Mode, the glass) each small button ringed in dashes of the accent, its name on a pill where the picture has it
static void editDrawSlideButtonsGlass( const EditLayout &g, Int hoverButton )
{
	const EditGlassInk k = editGlassInk( g.look );
	const Real u = g.u;
	std::vector< Coord2D > path;
	const Real lineW = MAX( 1.5f, (Real)editDp( u, 2.5f ) );
	TheDisplay->beginBatch2D();
	for( Int b = 0; b < HUD_SLIDE_BUTTONS; b++ )
	{
		IRegion2D r;
		if( !HudSlideButton_rect( b, &r ) )
			continue;
		const Bool picked = b == theSlideWinWhich;
		const IRegion2D box = editGrow( r, editDp( u, 5 ), editDp( u, 5 ) );
		const Real radius = MIN( box.hi.x - box.lo.x, box.hi.y - box.lo.y ) * 0.5f;
		editRoundPath( box, radius, path );
		if( picked )
			editPathLine( path, lineW, k.gold, 0.0f, 0.0f );
		else
			editPathLine( path, lineW, editAlpha( (UnsignedInt)k.accent, b == hoverButton ? 255 : 190 ), lineW * 3.0f, lineW * 2.0f );
	}
	TheDisplay->endBatch2D();
	EditNamePill pills[ HUD_SLIDE_BUTTONS ];
	Int count = 0;
	for( Int b = 0; b < HUD_SLIDE_BUTTONS; b++ )
	{
		IRegion2D r;
		if( !HudSlideButton_rect( b, &r ) )
			continue;
		EditNamePill &p = pills[ count++ ];
		p.name.format( u"%ls Button", HudSlideButton_name( b ) );
		p.font = editGlassFont( u, 17.0f, 700 );
		p.picked = b == theSlideWinWhich;
		Int cx = 0, cy = 0, w = 0, h = 0;
		editSlideButtonNamePlace( u, g.W, b, r, p.name, &cx, &cy, &w, &h );
		p.pill = editRect( cx - w / 2, cy - h / 2, w, h );
	}
	editDrawNamePills( g, k, pills, count );
}

/// (Edit Mode) each small button boxed like a piece, its name over it: "Minimap Button" and so on
static void editDrawSlideButtons( const EditLayout &g, Int hoverButton )
{
	if( g.glass )
	{
		editDrawSlideButtonsGlass( g, hoverButton );
		return;
	}
	const EditPalette &c = *theEditColors;
	TheDisplay->beginBatch2D();
	for( Int b = 0; b < HUD_SLIDE_BUTTONS; b++ )
	{
		IRegion2D r;
		if( !HudSlideButton_rect( b, &r ) )
			continue;
		const Bool picked = b == theSlideWinWhich;
		const IRegion2D box = editGrow( r, editPx( g.u, 3 ), editPx( g.u, 3 ) );
		editFill( box, picked ? c.picked : ( b == hoverButton ? c.pieceHi : c.piece ) );
		editRim( box, picked ? MAX( 2, editPx( g.u, 3 ) ) : MAX( 1, editPx( g.u, 2 ) ), picked ? c.pickedRim : c.pieceRim );
	}
	TheDisplay->endBatch2D();
	GameFont *font = editFont( g.u, 13, TRUE );
	for( Int b = 0; b < HUD_SLIDE_BUTTONS; b++ )
	{
		IRegion2D r;
		if( !HudSlideButton_rect( b, &r ) )
			continue;
		UnicodeString name;
		name.format( u"%s Button", HudSlideButton_name( b ) );
		Int cx = 0, cy = 0, w = 0, h = 0;
		editSlideButtonNamePlace( g.u, g.W, b, r, name, &cx, &cy, &w, &h );
		const Bool picked = b == theSlideWinWhich;
		editOutlinedText( name, font, cx, cy, picked ? GameMakeColor( 255, 246, 214, 255 ) : ( b == hoverButton ? GameMakeColor( 255, 255, 255, 255 )
			: GameMakeColor( 222, 234, 246, 255 ) ) );
	}
}

static Bool editHitEnabled( Int hit );

static void hudEditDraw( GameWindow *window, WinInstanceData *instData )
{
	if( TheDisplay == NULL || theEditColors == NULL || !HudEditMode_isOn() )
		return;
	if( TheDisplay->getWidth() != theEditScreenW || TheDisplay->getHeight() != theEditScreenH )
		return;		// a new screen: HudEditMode_update closes the window before the next picture
	EditLayout g;
	editMeasure( &g );
	const MouseIO *io = TheMouse ? TheMouse->getMouseStatus() : NULL;
	Int mx = io ? io->pos.x : -1, my = io ? io->pos.y : -1;
	if( theEditTestHover.x >= 0 )
	{
		mx = theEditTestHover.x;
		my = theEditTestHover.y;
	}
	// (hud3) the small button's own window first: it stands over everything else
	SlideWinLayout slideWin;
	const Bool slideWinUp = slideWinMeasure( &slideWin );
	const Int slideHover = slideWinUp && theEditDrag == DRAG_NONE ? slideWinHit( slideWin, mx, my ) : SLIDEWIN_NONE;
	const Int hover = slideHover != SLIDEWIN_NONE ? HIT_SLIDE_WINDOW : ( theEditDrag == DRAG_NONE ? editHit( g, mx, my ) : HIT_BLOCK );
	const Int hoverButton = theEditDrag == DRAG_NONE && hover == HIT_NONE ? editSlideButtonAt( mx, my ) : -1;
	const Int hoverPiece = theEditDrag == DRAG_NONE && hover == HIT_NONE && hoverButton < 0 ? editPieceAt( mx, my ) : -1;
	// (2026-12-05 G15) the lit pieces go out once the pointer goes back onto the main window, a piece or a small button
	// (one already on them as they lit has to leave first)
	if( theEditPiecesLit )
	{
		const Bool onSomething = editIn( g.main, mx, my ) || editPieceAt( mx, my ) >= 0 || editSlideButtonAt( mx, my ) >= 0;
		if( onSomething && theEditLitPointerOut )
			theEditPiecesLit = FALSE;
		theEditLitPointerOut = !onSomething;
	}

	// (2026-12-04) Frosted Glass: the deep bubble as the pointer comes onto something that can be pressed
	if( slideHover != SLIDEWIN_NONE )
		editHoverSound( slideHover != SLIDEWIN_BLOCK && slideHover != SLIDEWIN_TITLE ? 1000 + slideHover : -1, TRUE );
	else
	{
		const Bool control = hover != HIT_NONE && hover != HIT_BLOCK && hover != HIT_MAIN_TITLE && hover != HIT_PIECE_TITLE
			&& hover != HIT_GLASS_WIN_TITLE && hover != HIT_SOUND_WIN_TITLE && !( hover >= HIT_PICK_ROW_FIRST && hover < HIT_PICK_PLAY_END );
		editHoverSound( control ? hover : -1, control && editHitEnabled( hover ) );
	}

	// (2026-12-04) the typed numbers and codes: the one under the pointer lit, and each kept afresh where it is drawn now
	theEditTypeHover = hover >= HIT_TYPE_FIRST && hover < HIT_TYPE_END ? hover - HIT_TYPE_FIRST : -1;
	theEditTypeSpots.clear();

	editDrawGridAndPieces( g, hoverPiece );
	editDrawSlideButtons( g, hoverButton );
	editDrawMain( g, hover );
	editDrawGlassWindow( g, hover );
	editDrawSoundWindow( g, hover );
	editDrawPieceWindow( g, hover );
	editDrawLogoMenu( g, hover );
	editDrawCountForMenu( g, hover );		// (2026-12-05 G11)
	editDrawSmallMenu( g, hover );				// (2026-12-11 G21)
	editDrawVoiceMenu( g, hover );				// (G67)
	editDrawSoundPicker( g, hover );
	if( slideWinUp )
		slideWinDraw( slideWin, theSlideWinDrag == SLIDEWIN_NONE ? slideHover : SLIDEWIN_BLOCK );
	editDrawTip( g, hover );
	editDrawConfirm( g, hover );
}

//-------------------------------------------------------------------------------------------------
// Input --------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/// (2026-12-01) the menus' own click: a press on anything that answers it clicks as the menus' buttons
/// do when pressed (GadgetPushButton's "GUIClick"), and one on a button with nothing to do gives the menus'
/// click for a disabled button (GameWindow's "GUIClickDisabled")
static void editClickSound( Bool enabled )
{
	// (2026-12-04) Frosted Glass: the deep bubble, as the menus' big things have it
	if( enabled && GlassSound_isOn() )
	{
		GlassSound_playSlot( editSoundSlot() );
		return;
	}
	if( TheAudio == NULL )
		return;
	AudioEventRTS click( enabled ? "GUIClick" : "GUIClickDisabled" );
	TheAudio->addAudioEvent( &click );
}

/// whether what was pressed has something to do, as its drawing shows it (greyed: nothing)
static Bool editHitEnabled( Int hit )
{
	switch( hit )
	{
		case HIT_REVERT_ALL:
		case HIT_SAVE:
			return HudLayout_isDirty();
		case HIT_PIECE_REVERT:
			return theEditSelected >= 0 && HudLayout_elementDirty( theEditSelected );
		case HIT_PIECE_RESET:
		{
			if( theEditSelected < 0 )
				return FALSE;
			const HudPlacement place = HudLayout_get( theEditSelected );
			return place.x != 0.0f || place.y != 0.0f || HudSlideButton_alongMoved( HudSlideButton_ofElement( theEditSelected ) );
		}
		case HIT_GLASS_COLOUR_NONE:		// (G4) greyed while the bar has no colour of its own
			return theEditSelected >= 0 && HudGlass_colour( theEditSelected ) >= 0;
		case HIT_SW_PLAY:							// (2026-12-05 G11) nothing to play while the countdown is Off
			return HudSuperweapons_countdown() > 0;
		default:
			if( hit >= HIT_PAIR_FIRST && hit < HIT_PAIR_END && ( hit - HIT_PAIR_FIRST ) % EDIT_PAIR_HITS == PAIR_HIT_DEFAULT )
				return editPairAnyOwn( ( hit - HIT_PAIR_FIRST ) / EDIT_PAIR_HITS );		// (G61) greyed while both are the defaults
			if( hit >= HIT_SHOW_PIECE_FIRST && hit < HIT_COUNT )
				return !editAlwaysShown( hit - HIT_SHOW_PIECE_FIRST );
			return TRUE;
	}
}

static void editPress( Int x, Int y )
{
	// (2026-12-05 G15) any press puts the tutorial's lit pieces out
	theEditPiecesLit = FALSE;
	// (2026-12-04) a number or a code being typed goes in on a press anywhere but on its box
	HudTyping_pressAt( x, y );
	// (hud3) the small button's own window takes a press on it first, unless the question to leave is up
	if( !theEditConfirm && slideWinPress( x, y ) )
	{
		theEditPressed = HIT_SLIDE_WINDOW;
		if( theSlideWinDrag != SLIDEWIN_NONE )
			theEditDrag = DRAG_SLIDE_WINDOW;
		return;
	}
	EditLayout g;
	editMeasure( &g );
	const Int hit = editHit( g, x, y );
	theEditPressed = hit;
	theEditGrabMouse.x = x;
	theEditGrabMouse.y = y;

	// every control clicks; a window's body and its title (only something to carry it by) do not, and the
	// HUD clicks when a piece is picked up (below)
	// the sounds' list and the volume are heard by what they play, not by Edit Mode's own sound
	if( hit != HIT_NONE && hit != HIT_BLOCK && hit != HIT_MAIN_TITLE && hit != HIT_PIECE_TITLE && hit != HIT_GLASS_WIN_TITLE
			&& hit != HIT_SOUND_WIN_TITLE && hit != HIT_SOUND_VOL_TRACK && hit != HIT_SOUND_VOL_LESS && hit != HIT_SOUND_VOL_MORE
			&& !( hit >= HIT_PICK_ROW_FIRST && hit < HIT_PICK_PLAY_END )
			&& !( hit == HIT_SW_PLAY && HudSuperweapons_countdown() > 0 )		// (G11) the Play button is heard by what it plays
			&& hit != HIT_GAUGE_PLAY )		// (G68) and the Strike Groups gauge's
		editClickSound( editHitEnabled( hit ) );

	// the sounds' list goes on a press anywhere but on it and the pills that open it
	if( theEditPickSlot >= 0 && !( g.pick && editIn( g.pickRect, x, y ) ) && hit != HIT_PIECE_SOUND_PILL
			&& !( hit >= HIT_SOUND_PILL_FIRST && hit < HIT_SOUND_PILL_END ) )
		theEditPickSlot = -1;

	// an open list closes on any press outside it
	if( theEditLayoutOpen && hit != HIT_LAYOUT_PRESET && hit != HIT_LAYOUT_CUSTOM && hit != HIT_LAYOUT )
		theEditLayoutOpen = FALSE;
	if( theEditLogoMenuOpen && hit != HIT_LOGO_BUTTON && !( hit >= HIT_LOGO_FIRST && hit < HIT_LOGO_END )
			&& !( g.logoMenu && editIn( g.logoMenuWin, x, y ) ) )
		theEditLogoMenuOpen = FALSE;
	// (2026-12-05 G11) and the Superweapon Timers' "Count for" menu the same way
	if( theEditCountForMenuOpen && hit != HIT_SW_FOR_BUTTON && !( hit >= HIT_COUNT_FOR_FIRST && hit < HIT_COUNT_FOR_END )
			&& !( g.countForMenu && editIn( g.countForMenuWin, x, y ) ) )
		theEditCountForMenuOpen = FALSE;
	// (G67) and the countdown voice menu
	if( theEditVoiceMenuFor != EDIT_VOICE_FOR_NONE && hit != HIT_SW_VOICE_NAME && hit != HIT_GAUGE_VOICE_NAME
			&& !( hit >= HIT_VOICE_FIRST && hit < HIT_VOICE_END ) && !( g.voiceMenu && editIn( g.voiceMenuWin, x, y ) ) )
		theEditVoiceMenuFor = EDIT_VOICE_FOR_NONE;
	// (2026-12-11 G21) and the Command Bar's Small buttons menu
	if( theEditSmallMenuOpen && hit != HIT_SMALL_BUTTON && !( hit >= HIT_SMALL_TICK_FIRST && hit < HIT_SMALL_TICK_END )
			&& !( g.smallMenu && editIn( g.smallMenuWin, x, y ) ) )
		theEditSmallMenuOpen = FALSE;
	if( theEditStyleOpen && hit != HIT_STYLE && !( hit >= HIT_STYLE_FIRST && hit < HIT_STYLE_END ) )
		theEditStyleOpen = FALSE;
	if( theEditFontOpen && hit != HIT_FONT && !( hit >= HIT_FONT_FIRST && hit < HIT_FONT_END ) )
		theEditFontOpen = FALSE;		// (G23)
	if( theEditAspectOpen && hit != HIT_ASPECT && !( hit >= HIT_ASPECT_FIRST && hit < HIT_ASPECT_END ) )
		theEditAspectOpen = FALSE;

	// (2026-12-11 G22) a small buttons column's slide: its height goes where it is pressed, and with the pointer
	if( hit >= HIT_SMALL_HEIGHT_FIRST && hit < HIT_SMALL_HEIGHT_END && ( hit - HIT_SMALL_HEIGHT_FIRST ) % 3 == 1 )
	{
		theEditSmallDragSide = ( hit - HIT_SMALL_HEIGHT_FIRST ) / 3;
		theEditDrag = DRAG_SMALL_HEIGHT;
		editSmallHeightFromTrack( g, theEditSmallDragSide, y );
		return;
	}
	// (G61) a pair of colours' slides, and the gauge window's: as the Production Queue's below
	if( hit >= HIT_PAIR_FIRST && hit < HIT_PAIR_END )
	{
		const Int part = ( hit - HIT_PAIR_FIRST ) % EDIT_PAIR_HITS;
		if( part == PAIR_HIT_HUE_TRACK || part == PAIR_HIT_SHADE_TRACK )
		{
			theEditPairDrag = ( hit - HIT_PAIR_FIRST ) / EDIT_PAIR_HITS;
			theEditDrag = part == PAIR_HIT_HUE_TRACK ? DRAG_PAIR_HUE : DRAG_PAIR_SHADE;
			editPairFromTrack( g, theEditDrag, x );
			return;
		}
	}
	if( hit >= HIT_GAUGE_FIRST && hit < HIT_GAUGE_END && ( hit - HIT_GAUGE_FIRST ) % 3 == 1 )
	{
		theEditGaugeDrag = ( hit - HIT_GAUGE_FIRST ) / 3;
		theEditDrag = DRAG_GAUGE_SLIDE;
		editGaugeFromTrack( g, x );
		return;
	}
	// (2026-12-05 G13) a Production Queue slide's track: the slide goes where it is pressed, and with the pointer
	if( hit >= HIT_PQ_FIRST && hit < HIT_PQ_END && ( hit - HIT_PQ_FIRST ) % 3 == 1 )
	{
		theEditPqDrag = ( hit - HIT_PQ_FIRST ) / 3;
		theEditDrag = DRAG_PQ_SLIDE;
		editPqFromTrack( g, x );
		return;
	}

	switch( hit )
	{
		case HIT_MAIN_TITLE:
			theEditDrag = DRAG_MAIN;
			theEditGrabShift = theEditMainShift;
			break;
		case HIT_PIECE_TITLE:
			theEditDrag = DRAG_PIECE_WINDOW;
			theEditGrabShift = theEditPieceShift;
			break;
		case HIT_GLASS_WIN_TITLE:
			theEditDrag = DRAG_GLASS_WINDOW;
			theEditGrabShift = theEditGlassWinShift;
			break;
		case HIT_SOUND_WIN_TITLE:
			theEditDrag = DRAG_SOUND_WINDOW;
			theEditGrabShift = theEditSoundWinShift;
			break;
		case HIT_SOUND_VOL_TRACK:
			theEditDrag = DRAG_SOUND_VOLUME;
			GlassSound_setVolume( REAL_TO_INT_FLOOR( editTrackValue( g.soundVolTrack, x ) * 100.0f + 0.5f ) );
			break;
		case HIT_GLASS_DARK_TRACK:
			theEditDrag = DRAG_GLASS_DARK;
			HudGlass_setDarkLayer( REAL_TO_INT_FLOOR( editTrackValue( g.glassDarkTrack, x ) * 100.0f + 0.5f ) );
			break;
		case HIT_GLASS_FROST_TRACK:
			theEditDrag = DRAG_GLASS_FROST;
			HudGlass_setFrost( REAL_TO_INT_FLOOR( editTrackValue( g.glassFrostTrack, x ) * 100.0f + 0.5f ) );
			break;
		case HIT_GLASS_DARK_EDGE_TRACK:		// (2026-12-05 G10c)
			theEditDrag = DRAG_GLASS_DARK_EDGE;
			HudGlass_setDarkEdge( REAL_TO_INT_FLOOR( editTrackValue( g.glassDarkEdgeTrack, x ) * 100.0f + 0.5f ) );
			break;
		case HIT_GLASS_FROST_EDGE_TRACK:
			theEditDrag = DRAG_GLASS_FROST_EDGE;
			HudGlass_setFrostEdge( REAL_TO_INT_FLOOR( editTrackValue( g.glassFrostEdgeTrack, x ) * 100.0f + 0.5f ) );
			break;
		case HIT_GRID_TRACK:
			theEditDrag = DRAG_GRID;
			editGridFromTrack( g, x );
			break;
		case HIT_SIZE_TRACK:
			theEditDrag = DRAG_SIZE;
			editSizeFromTrack( g, x );
			break;
		case HIT_DROP_TRACK:
			theEditDrag = DRAG_DROP;
			editDropFromTrack( g, x, FALSE );
			break;
		case HIT_DROP_ALL_TRACK:
			theEditDrag = DRAG_DROP_ALL;
			editDropFromTrack( g, x, TRUE );
			break;
		case HIT_ALARM_HUE_TRACK:
			theEditDrag = DRAG_ALARM_HUE;
			HudAlarm_set( g.alarm, REAL_TO_INT_FLOOR( editTrackValue( g.alarmHueTrack, x ) * 359.0f + 0.5f ), HudAlarm_shade( g.alarm ) );
			editAlarmTouched( g.alarm );
			break;
		case HIT_ALARM_SHADE_TRACK:
			theEditDrag = DRAG_ALARM_SHADE;
			HudAlarm_set( g.alarm, HudAlarm_hue( g.alarm ), editTrackValue( g.alarmShadeTrack, x ) );
			editAlarmTouched( g.alarm );
			break;
		case HIT_SW_CELLS_TRACK:
			theEditDrag = DRAG_SW_CELLS;
			HudSuperweapons_setCells( 1 + REAL_TO_INT_FLOOR( editTrackValue( g.swCellsTrack, x ) * ( HUD_SUPERWEAPON_CELLS_MAX - 1 ) + 0.5f ) );
			break;
		case HIT_SW_COLUMNS_TRACK:
		case HIT_SW_ROWS_TRACK:
		case HIT_SW_PAD_TRACK:
			// (2026-12-04) Per Row, Rows, Padding
			theEditDrag = hit == HIT_SW_COLUMNS_TRACK ? DRAG_SW_COLUMNS : ( hit == HIT_SW_ROWS_TRACK ? DRAG_SW_ROWS : DRAG_SW_PAD );
			editSuperweaponFromTrack( g, theEditDrag, x );
			break;
		case HIT_LOGO_OPACITY_TRACK:
			// (2026-12-04) the Selection Bar's logo's opacity
			theEditDrag = DRAG_LOGO_OPACITY;
			HudLogo_setOpacity( REAL_TO_INT_FLOOR( editTrackValue( g.logoOpacityTrack, x ) * 100.0f + 0.5f ) );
			break;
		case HIT_POWER_SIZE_TRACK:
		case HIT_POWER_BACKING_TRACK:
			// (2026-12-05) the Command Bar's power figures' size or their backing
			theEditDrag = hit == HIT_POWER_SIZE_TRACK ? DRAG_POWER_SIZE : DRAG_POWER_BACKING;
			editPowerFromTrack( g, theEditDrag, x );
			break;
		case HIT_SLIDE_HUE_TRACK:
			theEditDrag = DRAG_SLIDE_HUE;
			HudSlideButton_set( g.slide, REAL_TO_INT_FLOOR( editTrackValue( g.slideHueTrack, x ) * 359.0f + 0.5f ), HudSlideButton_shade( g.slide ) );
			break;
		case HIT_SLIDE_SHADE_TRACK:
			theEditDrag = DRAG_SLIDE_SHADE;
			HudSlideButton_set( g.slide, HudSlideButton_hue( g.slide ), editTrackValue( g.slideShadeTrack, x ) );
			break;
		case HIT_GLASS_COLOUR_HUE_TRACK:
			// (G4) the bar's own glass colour: taking a slide gives the bar a colour of its own, from where the slide is
			theEditDrag = DRAG_GLASS_COLOUR_HUE;
			HudGlass_setColourHueShade( theEditSelected, REAL_TO_INT_FLOOR( editTrackValue( g.glassColourHueTrack, x ) * 359.0f + 0.5f ),
																	HudGlass_colourShade( theEditSelected ) );
			break;
		case HIT_GLASS_COLOUR_SHADE_TRACK:
			theEditDrag = DRAG_GLASS_COLOUR_SHADE;
			HudGlass_setColourHueShade( theEditSelected, HudGlass_colourHue( theEditSelected ), editTrackValue( g.glassColourShadeTrack, x ) );
			break;
		case HIT_NONE:
		{
			// (hud3) a small button: its own window opens; (hud3e) or
			// dragged, it slides along the edge it stands on: taken up
			// here, the window opens on letting go where it was pressed
			const Int button = editSlideButtonAt( x, y );
			if( button >= 0 )
			{
				editClickSound( TRUE );
				theEditDrag = DRAG_SLIDE_BUTTON;
				theEditSlideDragWhich = button;
				theEditSlideDragMoved = FALSE;
				break;
			}
			// the HUD: the piece under the pointer is picked and taken up, or nothing is
			const Int piece = editPieceAt( x, y );
			if( piece >= 0 )
			{
				editClickSound( TRUE );
				HudSlideWindow_close();		// (hud3) one window beside what was picked
			}
			if( piece != theEditSelected )
			{
				theEditPieceShift.x = theEditPieceShift.y = 0;
				theEditSelected = piece;
				theEditPieceWinFor = -1;
				// its window placed now, beside the piece where it was picked up, before a drag can move it
				EditLayout placed;
				editMeasure( &placed );
			}
			if( piece >= 0 && HudLayout_reported( piece, &theEditGrabRect ) )
			{
				theEditDrag = DRAG_PIECE;
				theEditGrabPlace = HudLayout_get( piece );
				// the last step of the tutorial was about exactly this
				if( theEditTutorial == TUTORIAL_STEPS - 1 )
					theEditTutorial = -1;
			}
			break;
		}
		default:
			break;
	}
}

static void editDragTo( Int x, Int y )
{
	EditLayout g;
	switch( theEditDrag )
	{
		case DRAG_SLIDE_BUTTON:
			// a few pixels first, so a click that wobbles still opens the window
			if( !theEditSlideDragMoved )
			{
				const Int dx = x - theEditGrabMouse.x, dy = y - theEditGrabMouse.y;
				if( ( dx < 0 ? -dx : dx ) + ( dy < 0 ? -dy : dy ) < 5 )
					break;
			}
			if( !theEditSlideDragMoved )
				HudSlideWindow_close();
			theEditSlideDragMoved = TRUE;
			HudSlideButton_dragAlong( theEditSlideDragWhich, x, y );
			break;
		case DRAG_PIECE:
			editMovePiece( x, y, HudLayout_snap() );
			break;
		case DRAG_MAIN:
			theEditMainShift.x = theEditGrabShift.x + x - theEditGrabMouse.x;
			theEditMainShift.y = theEditGrabShift.y + y - theEditGrabMouse.y;
			break;
		case DRAG_PIECE_WINDOW:
			theEditPieceShift.x = theEditGrabShift.x + x - theEditGrabMouse.x;
			theEditPieceShift.y = theEditGrabShift.y + y - theEditGrabMouse.y;
			break;
		case DRAG_GLASS_WINDOW:
			theEditGlassWinShift.x = theEditGrabShift.x + x - theEditGrabMouse.x;
			theEditGlassWinShift.y = theEditGrabShift.y + y - theEditGrabMouse.y;
			break;
		case DRAG_SOUND_WINDOW:
			theEditSoundWinShift.x = theEditGrabShift.x + x - theEditGrabMouse.x;
			theEditSoundWinShift.y = theEditGrabShift.y + y - theEditGrabMouse.y;
			break;
		case DRAG_SOUND_VOLUME:
			editMeasure( &g );
			if( g.soundWin )
				GlassSound_setVolume( REAL_TO_INT_FLOOR( editTrackValue( g.soundVolTrack, x ) * 100.0f + 0.5f ) );
			break;
		case DRAG_GLASS_DARK:
			editMeasure( &g );
			if( g.glassWin )
				HudGlass_setDarkLayer( REAL_TO_INT_FLOOR( editTrackValue( g.glassDarkTrack, x ) * 100.0f + 0.5f ) );
			break;
		case DRAG_GLASS_FROST:
			editMeasure( &g );
			if( g.glassWin )
				HudGlass_setFrost( REAL_TO_INT_FLOOR( editTrackValue( g.glassFrostTrack, x ) * 100.0f + 0.5f ) );
			break;
		case DRAG_GLASS_DARK_EDGE:		// (2026-12-05 G10c)
			editMeasure( &g );
			if( g.glassWin )
				HudGlass_setDarkEdge( REAL_TO_INT_FLOOR( editTrackValue( g.glassDarkEdgeTrack, x ) * 100.0f + 0.5f ) );
			break;
		case DRAG_GLASS_FROST_EDGE:
			editMeasure( &g );
			if( g.glassWin )
				HudGlass_setFrostEdge( REAL_TO_INT_FLOOR( editTrackValue( g.glassFrostEdgeTrack, x ) * 100.0f + 0.5f ) );
			break;
		case DRAG_GRID:
			editMeasure( &g );
			editGridFromTrack( g, x );
			break;
		case DRAG_SIZE:
			editMeasure( &g );
			editSizeFromTrack( g, x );
			break;
		case DRAG_DROP:
		case DRAG_DROP_ALL:
			editMeasure( &g );
			editDropFromTrack( g, x, theEditDrag == DRAG_DROP_ALL );
			break;
		case DRAG_ALARM_HUE:
		case DRAG_ALARM_SHADE:
			editMeasure( &g );
			if( g.alarmRows )
			{
				if( theEditDrag == DRAG_ALARM_HUE )
					HudAlarm_set( g.alarm, REAL_TO_INT_FLOOR( editTrackValue( g.alarmHueTrack, x ) * 359.0f + 0.5f ), HudAlarm_shade( g.alarm ) );
				else
					HudAlarm_set( g.alarm, HudAlarm_hue( g.alarm ), editTrackValue( g.alarmShadeTrack, x ) );
				editAlarmTouched( g.alarm );
			}
			break;
		case DRAG_SW_CELLS:
			editMeasure( &g );
			if( g.swRows )
				HudSuperweapons_setCells( 1 + REAL_TO_INT_FLOOR( editTrackValue( g.swCellsTrack, x ) * ( HUD_SUPERWEAPON_CELLS_MAX - 1 ) + 0.5f ) );
			break;
		case DRAG_SW_COLUMNS:
		case DRAG_SW_ROWS:
		case DRAG_SW_PAD:
			editMeasure( &g );
			editSuperweaponFromTrack( g, theEditDrag, x );
			break;
		case DRAG_LOGO_OPACITY:
			editMeasure( &g );
			if( g.piece && g.logoRow )
				HudLogo_setOpacity( REAL_TO_INT_FLOOR( editTrackValue( g.logoOpacityTrack, x ) * 100.0f + 0.5f ) );
			break;
		case DRAG_POWER_SIZE:
		case DRAG_POWER_BACKING:
			// (2026-12-05) the Command Bar's power figures
			editMeasure( &g );
			editPowerFromTrack( g, theEditDrag, x );
			break;
		case DRAG_PQ_SLIDE:
			// (2026-12-05 G13) a Production Queue slide
			editMeasure( &g );
			editPqFromTrack( g, x );
			break;
		case DRAG_PAIR_HUE:
		case DRAG_PAIR_SHADE:
			// (G61) a pair of colours' picked one
			editMeasure( &g );
			editPairFromTrack( g, theEditDrag, x );
			break;
		case DRAG_GAUGE_SLIDE:
			// (G61) one of the gauge window's slides
			editMeasure( &g );
			editGaugeFromTrack( g, x );
			break;
		case DRAG_SMALL_HEIGHT:
			// (2026-12-11 G22) a small buttons column's height
			editMeasure( &g );
			if( g.smallMenu )
				editSmallHeightFromTrack( g, theEditSmallDragSide, y );
			break;
		case DRAG_SLIDE_HUE:
		case DRAG_SLIDE_SHADE:
			editMeasure( &g );
			if( g.slideRows )
			{
				if( theEditDrag == DRAG_SLIDE_HUE )
					HudSlideButton_set( g.slide, REAL_TO_INT_FLOOR( editTrackValue( g.slideHueTrack, x ) * 359.0f + 0.5f ), HudSlideButton_shade( g.slide ) );
				else
					HudSlideButton_set( g.slide, HudSlideButton_hue( g.slide ), editTrackValue( g.slideShadeTrack, x ) );
			}
			break;
		case DRAG_GLASS_COLOUR_HUE:
		case DRAG_GLASS_COLOUR_SHADE:
			// (G4) the bar's own glass colour
			editMeasure( &g );
			if( g.glassColourRows )
			{
				if( theEditDrag == DRAG_GLASS_COLOUR_HUE )
					HudGlass_setColourHueShade( theEditSelected, REAL_TO_INT_FLOOR( editTrackValue( g.glassColourHueTrack, x ) * 359.0f + 0.5f ),
																			HudGlass_colourShade( theEditSelected ) );
				else
					HudGlass_setColourHueShade( theEditSelected, HudGlass_colourHue( theEditSelected ), editTrackValue( g.glassColourShadeTrack, x ) );
			}
			break;
		case DRAG_SLIDE_WINDOW:
			slideWinDragTo( x, y );
			break;
		default:
			break;
	}
}

static void editClick( Int hit )
{
	switch( hit )
	{
		case HIT_MAIN_CLOSE:
			editAskToLeave();
			break;
		case HIT_INFO:
			theEditTutorial = 0;
			break;
		case HIT_LAYOUT:
			theEditLayoutOpen = !theEditLayoutOpen;
			break;
		case HIT_LAYOUT_PRESET:
		case HIT_LAYOUT_CUSTOM:
			HudLayout_usePreset( hit == HIT_LAYOUT_PRESET );
			theEditLayoutOpen = FALSE;
			break;
		case HIT_NO_TUTORIALS:
			theEditNoTutorials = !theEditNoTutorials;
			HudLayout_writePreference( "EditNoTutorials", theEditNoTutorials );
			if( theEditNoTutorials )
				theEditTutorial = -1;
			break;
		case HIT_SHOW_GRID:
			HudLayout_setShowGrid( !HudLayout_showGrid() );
			break;
		case HIT_GRID_LESS:
			HudLayout_setGridSpacing( HudLayout_gridSpacing() - 10 );
			break;
		case HIT_GRID_MORE:
			HudLayout_setGridSpacing( HudLayout_gridSpacing() + 10 );
			break;
		case HIT_SNAP:
			HudLayout_setSnap( !HudLayout_snap() );
			break;
		case HIT_ADVANCED:
			theEditAdvanced = !theEditAdvanced;
			HudLayout_writePreference( "EditAdvancedOptions", theEditAdvanced );
			if( theEditAdvanced && theEditCollapsed )
			{
				theEditCollapsed = FALSE;
				HudLayout_writePreference( "EditCollapsed", FALSE );
			}
			break;
		case HIT_COLLAPSE:
			theEditCollapsed = !theEditCollapsed;
			HudLayout_writePreference( "EditCollapsed", theEditCollapsed );
			break;
		case HIT_REVERT_ALL:
			if( HudLayout_isDirty() )
				HudLayout_revert();
			break;
		case HIT_SAVE:
			if( HudLayout_isDirty() )
				HudLayout_save();
			break;
		case HIT_PIECE_CLOSE:
			theEditSelected = -1;
			break;
		// (2026-12-05) every percent's arrows
		// go 1% a click (they were 5%)
		case HIT_SIZE_LESS:
			if( theEditSelected >= 0 )
				editSetSize( HudLayout_get( theEditSelected ).scale - 0.01f );
			break;
		case HIT_SIZE_MORE:
			if( theEditSelected >= 0 )
				editSetSize( HudLayout_get( theEditSelected ).scale + 0.01f );
			break;
		case HIT_DROP_LESS:
		case HIT_DROP_MORE:
		{
			const Int drop = editDropOf( theEditSelected );		// (2026-12-05) or the Talking Head window's
			if( drop >= 0 )
				HudDrop_setPercent( drop, HudDrop_percent( drop ) + ( hit == HIT_DROP_MORE ? 1 : -1 ) );
			break;
		}
		case HIT_DROP_ALL_LESS:
		case HIT_DROP_ALL_MORE:
			HudDrop_setPercent( HUD_DROP_ALL, HudDrop_percent( HUD_DROP_ALL ) + ( hit == HIT_DROP_ALL_MORE ? 1 : -1 ) );
			break;
		case HIT_SW_CELLS_LESS:
		case HIT_SW_CELLS_MORE:
			HudSuperweapons_setCells( HudSuperweapons_cells() + ( hit == HIT_SW_CELLS_MORE ? 1 : -1 ) );
			break;
		case HIT_SW_COLUMNS_LESS:
		case HIT_SW_COLUMNS_MORE:
			HudSuperweapons_setColumns( HudSuperweapons_columns() + ( hit == HIT_SW_COLUMNS_MORE ? 1 : -1 ) );
			break;
		case HIT_SW_ROWS_LESS:
		case HIT_SW_ROWS_MORE:
			HudSuperweapons_setRows( HudSuperweapons_rows() + ( hit == HIT_SW_ROWS_MORE ? 1 : -1 ) );
			break;
		case HIT_SW_PAD_LESS:
		case HIT_SW_PAD_MORE:
			HudSuperweapons_setPadding( HudSuperweapons_padding() + ( hit == HIT_SW_PAD_MORE ? 1 : -1 ) );		// (2026-12-05) was 10%
			break;
		case HIT_LOGO_OPACITY_LESS:
		case HIT_LOGO_OPACITY_MORE:
			// (2026-12-04) 5% a click, as the other slides' arrows; (2026-12-05) 1%, as they all go now
			HudLogo_setOpacity( HudLogo_opacity() + ( hit == HIT_LOGO_OPACITY_MORE ? 1 : -1 ) );
			break;
		case HIT_POWER_SIZE_LESS:
		case HIT_POWER_SIZE_MORE:
			// (2026-12-05) the Command Bar's power figures: 1% a click, as every percent
			HudGlass_setPowerTextSize( HudGlass_powerTextSize() + ( hit == HIT_POWER_SIZE_MORE ? 1 : -1 ) );
			break;
		case HIT_POWER_BACKING_LESS:
		case HIT_POWER_BACKING_MORE:
			HudGlass_setPowerBacking( HudGlass_powerBacking() + ( hit == HIT_POWER_BACKING_MORE ? 1 : -1 ) );
			break;
		case HIT_ALARM_DEFAULT:
		case HIT_ALARM_HUE_LESS:
		case HIT_ALARM_HUE_MORE:
		case HIT_ALARM_SHADE_LESS:
		case HIT_ALARM_SHADE_MORE:
		case HIT_ALARM_LINK:
		{
			// the alarm whose window it is: the minimap's attack lamp, the selection bar's promotion stars
			const Int alarm = theEditSelected == HUD_ELEMENT_MINIMAP ? HUD_ALARM_ATTACK : HUD_ALARM_PROMOTION;
			const Int hue = HudAlarm_hue( alarm );
			const Real shade = HudAlarm_shade( alarm );
			if( hit == HIT_ALARM_DEFAULT )
				HudAlarm_setOwn( alarm );
			else if( hit == HIT_ALARM_HUE_LESS || hit == HIT_ALARM_HUE_MORE )
				HudAlarm_set( alarm, hue + ( hit == HIT_ALARM_HUE_MORE ? 6 : -6 ), shade );
			else if( hit == HIT_ALARM_SHADE_LESS || hit == HIT_ALARM_SHADE_MORE )
				HudAlarm_set( alarm, hue, shade + ( hit == HIT_ALARM_SHADE_MORE ? 0.05f : -0.05f ) );
			else
				HudAlarm_setLinked( alarm, !HudAlarm_linked() );
			editAlarmTouched( alarm );
			break;
		}
		case HIT_SLIDE_DEFAULT:
		case HIT_SLIDE_HUE_LESS:
		case HIT_SLIDE_HUE_MORE:
		case HIT_SLIDE_SHADE_LESS:
		case HIT_SLIDE_SHADE_MORE:
		case HIT_SLIDE_THEME:
		case HIT_SLIDE_BLINK:
		{
			// (hud3, picture 7) the bar's small button whose window it is
			const Int slide = HudSlideButton_ofElement( theEditSelected );
			if( slide < 0 )
				break;
			const Int hue = HudSlideButton_hue( slide );
			const Real shade = HudSlideButton_shade( slide );
			if( hit == HIT_SLIDE_DEFAULT )
				HudSlideButton_setFollowsTheme( slide, TRUE );
			else if( hit == HIT_SLIDE_HUE_LESS || hit == HIT_SLIDE_HUE_MORE )
				HudSlideButton_set( slide, hue + ( hit == HIT_SLIDE_HUE_MORE ? 6 : -6 ), shade );
			else if( hit == HIT_SLIDE_SHADE_LESS || hit == HIT_SLIDE_SHADE_MORE )
				HudSlideButton_set( slide, hue, shade + ( hit == HIT_SLIDE_SHADE_MORE ? 0.05f : -0.05f ) );
			else if( hit == HIT_SLIDE_THEME )
				HudSlideButton_setFollowsTheme( slide, !HudSlideButton_followsTheme( slide ) );
			else
				HudSlideButton_setBlinks( slide, !HudSlideButton_blinks( slide ) );
			break;
		}
		case HIT_GLASS_COLOUR_NONE:
		case HIT_GLASS_COLOUR_HUE_LESS:
		case HIT_GLASS_COLOUR_HUE_MORE:
		case HIT_GLASS_COLOUR_SHADE_LESS:
		case HIT_GLASS_COLOUR_SHADE_MORE:
		{
			// (G4) the glass colour of the bar whose window it is: None back to the look's own, the arrows a step either way
			if( !HudGlass_hasColour( theEditSelected ) )
				break;
			const Int hue = HudGlass_colourHue( theEditSelected );
			const Real shade = HudGlass_colourShade( theEditSelected );
			if( hit == HIT_GLASS_COLOUR_NONE )
				HudGlass_setColour( theEditSelected, -1 );
			else if( hit == HIT_GLASS_COLOUR_HUE_LESS || hit == HIT_GLASS_COLOUR_HUE_MORE )
				HudGlass_setColourHueShade( theEditSelected, hue + ( hit == HIT_GLASS_COLOUR_HUE_MORE ? 6 : -6 ), shade );
			else
				HudGlass_setColourHueShade( theEditSelected, hue, shade + ( hit == HIT_GLASS_COLOUR_SHADE_MORE ? 0.05f : -0.05f ) );
			break;
		}
		case HIT_POPUPS:
			// written at once, as Options > Interface writes it
			HudTalkingHead_setPopups( !HudTalkingHead_popups() );
			break;
		case HIT_SW_COUNT_LESS:
		case HIT_SW_COUNT_MORE:
		{
			// Off, 3-2-1, 5-4-3-2-1, (G66) 10 to 1, round and round
			static const Int steps[ 4 ] = { 0, 3, 5, 10 };
			const Int now = HudSuperweapons_countdown();
			const Int at = now >= 10 ? 3 : ( now >= 5 ? 2 : ( now >= 3 ? 1 : 0 ) );
			HudSuperweapons_setCountdown( steps[ ( at + ( hit == HIT_SW_COUNT_MORE ? 1 : 3 ) ) % 4 ] );
			break;
		}
		case HIT_SW_VOICE_LESS:
		case HIT_SW_VOICE_MORE:
			// (2026-12-05 G11) the countdown's voices, round and round
			// (G66) every voice in Data\Voices\Countdowns, in each of its styles
			if( CountdownVoices_count() > 0 )
				HudSuperweapons_setVoice( ( HudSuperweapons_voice() + ( hit == HIT_SW_VOICE_MORE ? 1 : CountdownVoices_count() - 1 ) )
																	% CountdownVoices_count() );
			break;
		case HIT_SW_PLAY:
			// (G11) the countdown as it is set, in its voice; pressed again while it plays, it stops
			if( SuperweaponCountdown_previewPlaying() )
				SuperweaponCountdown_previewStop();
			else
				SuperweaponCountdown_previewPlay();
			break;
		case HIT_SW_FOR_BUTTON:
			// (G11) "Count for"'s menu, beside the window
			theEditCountForMenuOpen = !theEditCountForMenuOpen;
			break;
		case HIT_SW_VOICE_NAME:
			// (G67) the voice menu beside the window, or shut again
			theEditVoiceMenuFor = theEditVoiceMenuFor == EDIT_VOICE_FOR_SUPERWEAPONS ? EDIT_VOICE_FOR_NONE : EDIT_VOICE_FOR_SUPERWEAPONS;
			break;
		case HIT_GAUGE_VOICE_NAME:
			// (G67) the same for the Coordinated Strike's countdown, beside the gauge's window
			theEditVoiceMenuFor = theEditVoiceMenuFor == EDIT_VOICE_FOR_STRIKE ? EDIT_VOICE_FOR_NONE : EDIT_VOICE_FOR_STRIKE;
			break;
		case HIT_GAUGE_PLAY:
			// (G68) the Coordinated Strike's countdown, 3-2-1 and its zero, in its voice; pressed again while it plays, it stops
			if( StrikeVoice_previewPlaying() )
				StrikeVoice_previewStop();
			else
				StrikeVoice_previewPlay();
			break;
		case HIT_SMALL_BUTTON:
			// (2026-12-11 G21) the Small buttons menu, beside the window
			theEditSmallMenuOpen = !theEditSmallMenuOpen;
			break;
		case HIT_HIDE_ART:
			if( theEditSelected >= 0 )
			{
				HudPlacement place = HudLayout_get( theEditSelected );
				place.hideArt = !place.hideArt;
				HudLayout_set( theEditSelected, place );
			}
			break;
		case HIT_PIECE_REVERT:
			if( theEditSelected >= 0 && HudLayout_elementDirty( theEditSelected ) )
				HudLayout_revertElement( theEditSelected );
			break;
		case HIT_PIECE_RESET:
			if( theEditSelected >= 0 )
			{
				HudPlacement place = HudLayout_get( theEditSelected );
				place.x = place.y = 0.0f;
				HudLayout_set( theEditSelected, place );
				HudSlideButton_resetAlong( HudSlideButton_ofElement( theEditSelected ) );		// (hud3e) its small button too
			}
			break;
		case HIT_CONFIRM_SAVE:
			HudLayout_save();
			editRequestClose( TRUE );
			break;
		case HIT_CONFIRM_EXIT:
			editRequestClose( FALSE );
			break;
		case HIT_CONFIRM_CANCEL:
			theEditConfirm = FALSE;
			break;
		case HIT_TIP_BUTTON:
			// (2026-12-05 G15) the small buttons' step passed over when none is on the screen; the last lights the pieces
			theEditTutorial = editTutorialNext( theEditTutorial );
			break;
		case HIT_LOGO_BUTTON:
			theEditLogoMenuOpen = !theEditLogoMenuOpen;
			break;
		case HIT_FONT:		// (2026-12-11 G23) the HUD's font's list
			theEditFontOpen = !theEditFontOpen;
			break;
		case HIT_STYLE:
			theEditStyleOpen = !theEditStyleOpen;
			break;
		case HIT_COLOR_PROFILE:
			HudColor_stepProfile();
			break;
		case HIT_COLOR_THEME:
			HudColor_step( HUD_COLOR_THEME );
			break;

		case HIT_ASPECT:
			theEditAspectOpen = !theEditAspectOpen;
			break;
		case HIT_MONEY_PER_MINUTE:
			// part of the layout: Save keeps it, Revert takes it back
			HudLayout_setMoneyPerMinute( !HudLayout_moneyPerMinute() );
			break;
		case HIT_SHOW_WHILE_PLAYING:
			// (2026-12-05 G12) the clock's "Show while playing": part of the layout, as Money Per Minute
			HudLayout_setShowWhilePlaying( theEditSelected, !HudLayout_showWhilePlaying( theEditSelected ) );
			break;
		case HIT_GLASS_SETTINGS:
			// (2026-12-04) Frosted Glass: the Glass window, beside the main window (Button Sounds' goes: they share the place)
			theEditGlassWinOpen = !theEditGlassWinOpen;
			theEditGlassWinShift.x = theEditGlassWinShift.y = 0;
			if( theEditGlassWinOpen )
			{
				theEditSoundWinOpen = FALSE;
				if( !theEditPickFromPiece )
					theEditPickSlot = -1;
			}
			break;
		case HIT_SOUND_SETTINGS:
			// Button Sounds' window, where the Glass window stands
			theEditSoundWinOpen = !theEditSoundWinOpen;
			theEditSoundWinShift.x = theEditSoundWinShift.y = 0;
			if( theEditSoundWinOpen )
				theEditGlassWinOpen = FALSE;
			else if( !theEditPickFromPiece )
				theEditPickSlot = -1;
			break;
		case HIT_SOUND_WIN_CLOSE:
			theEditSoundWinOpen = FALSE;
			if( !theEditPickFromPiece )
				theEditPickSlot = -1;
			break;
		// (2026-12-05) the volume, the dark layer and the frost: 1% a click, as every percent (they were 5%)
		case HIT_SOUND_VOL_LESS:
		case HIT_SOUND_VOL_MORE:
			GlassSound_setVolume( GlassSound_volume() + ( hit == HIT_SOUND_VOL_MORE ? 1 : -1 ) );
			GlassSound_preview( GlassSound_slotSound( GLASS_SLOT_COMMAND_BAR ) );
			break;
		case HIT_GLASS_DARK_LESS:
		case HIT_GLASS_DARK_MORE:
			HudGlass_setDarkLayer( HudGlass_darkLayer() + ( hit == HIT_GLASS_DARK_MORE ? 1 : -1 ) );
			break;
		case HIT_GLASS_FROST_LESS:
		case HIT_GLASS_FROST_MORE:
			HudGlass_setFrost( HudGlass_frost() + ( hit == HIT_GLASS_FROST_MORE ? 1 : -1 ) );
			break;
		case HIT_GLASS_DARK_EDGE_LESS:		// (2026-12-05 G10c) their edges the same
		case HIT_GLASS_DARK_EDGE_MORE:
			HudGlass_setDarkEdge( HudGlass_darkEdge() + ( hit == HIT_GLASS_DARK_EDGE_MORE ? 1 : -1 ) );
			break;
		case HIT_GLASS_FROST_EDGE_LESS:
		case HIT_GLASS_FROST_EDGE_MORE:
			HudGlass_setFrostEdge( HudGlass_frostEdge() + ( hit == HIT_GLASS_FROST_EDGE_MORE ? 1 : -1 ) );
			break;
		case HIT_SOUND_RESET:
			GlassSound_resetSettings();
			break;
		case HIT_PIECE_SOUND_PILL:
			editTogglePicker( editSoundSlotOf( theEditSelected ), TRUE );
			break;
		case HIT_PIECE_SOUND_SWITCH:
		{
			const Int slot = editSoundSlotOf( theEditSelected );
			if( slot >= 0 )
				GlassSound_setSlotOn( slot, !GlassSound_slotOn( slot ) );
			break;
		}
		case HIT_GLASS_WIN_CLOSE:
			theEditGlassWinOpen = FALSE;
			break;
		case HIT_COLOR_ALERTS:
			// the alarms' colours are the Minimap's window's (the attack alarm, the promotion alarm hooked to it or not): the
			// Minimap is picked and its window opens
			if( HudLayout_reported( HUD_ELEMENT_MINIMAP, NULL ) && theEditSelected != HUD_ELEMENT_MINIMAP )
			{
				HudSlideWindow_close();
				theEditSelected = HUD_ELEMENT_MINIMAP;
				theEditPieceShift.x = theEditPieceShift.y = 0;
				theEditPieceWinFor = -1;
			}
			break;
		default:
			if( hit >= HIT_TYPE_FIRST && hit < HIT_TYPE_END )
			{
				// (2026-12-04) a number or a colour's code: its box opens over it, the keys go to Edit Mode's window
				const Int spot = hit - HIT_TYPE_FIRST;
				if( spot < (Int)theEditTypeSpots.size() )
					HudTyping_begin( theEditTypeSpots[ spot ].field, theEditTypeSpots[ spot ].rect, theEditWindow );
				break;
			}
			if( hit >= HIT_LOGO_FIRST && hit < HIT_LOGO_END )
			{
				// the folder's pictures in the menu's order; the one the side wears anyway is "its own" again
				HudLogo_choose( hit - HIT_LOGO_FIRST );
				theEditLogoMenuOpen = FALSE;
				break;
			}
			if( hit >= HIT_VOICE_FIRST && hit < HIT_VOICE_END )
			{
				// (G67) a voice from the menu: the strike's heard as it is picked, as with its arrows; the superweapons' with Play
				const Int voice = hit - HIT_VOICE_FIRST;
				DEBUG_LOG(( "COUNTDOWN VOICE MENU: %ls picked for the %s countdown\n", CountdownVoices_name( voice ),
										theEditVoiceMenuFor == EDIT_VOICE_FOR_STRIKE ? "strike's" : "superweapons'" ));
				if( theEditVoiceMenuFor == EDIT_VOICE_FOR_STRIKE && !editRowsPromo() )
					editGaugeSet( GAUGE_ROW_VOICE, voice );
				else if( theEditVoiceMenuFor == EDIT_VOICE_FOR_SUPERWEAPONS )
					HudSuperweapons_setVoice( voice );
				theEditVoiceMenuFor = EDIT_VOICE_FOR_NONE;
				break;
			}
			if( hit >= HIT_PAIR_FIRST && hit < HIT_PAIR_END )
			{
				// (G61) a pair of colours: a swatch picks the one the slides
				// change; Default puts both back; the arrows a step either way
				const Int pair = ( hit - HIT_PAIR_FIRST ) / EDIT_PAIR_HITS, part = ( hit - HIT_PAIR_FIRST ) % EDIT_PAIR_HITS;
				const Int which = theEditPairWhich[ pair ];
				if( part == PAIR_HIT_SWATCH || part == PAIR_HIT_SWATCH + 1 )
					theEditPairWhich[ pair ] = part - PAIR_HIT_SWATCH;
				else if( part == PAIR_HIT_DEFAULT )
				{
					if( editPairAnyOwn( pair ) )
						editPairDefaults( pair );
				}
				else if( part == PAIR_HIT_HUE_LESS || part == PAIR_HIT_HUE_MORE )
					editPairSetHueShade( pair, which, editPairHue( pair, which ) + ( part == PAIR_HIT_HUE_MORE ? 6 : -6 ), editPairShade( pair, which ) );
				else if( part == PAIR_HIT_SHADE_LESS || part == PAIR_HIT_SHADE_MORE )
					editPairSetHueShade( pair, which, editPairHue( pair, which ),
															 editPairShade( pair, which ) + ( part == PAIR_HIT_SHADE_MORE ? 0.05f : -0.05f ) );
				break;
			}
			if( hit >= HIT_GAUGE_FIRST && hit < HIT_GAUGE_END )
			{
				// (G61) the gauge window: a tick on or off, a choice's or a slide's arrows a step (a slide's track is the press's)
				const Int row = ( hit - HIT_GAUGE_FIRST ) / 3, part = ( hit - HIT_GAUGE_FIRST ) % 3;
				if( editGaugeInfo( row ).kind == GAUGE_KIND_TICK )
					editGaugeSet( row, editGaugeGet( row ) ? 0 : 1 );
				else if( part != 1 )
					editGaugeStep( row, part == 2 ? 1 : -1 );
				break;
			}
			if( hit >= HIT_PQ_FIRST && hit < HIT_PQ_END )
			{
				// (2026-12-05 G13) a Production Queue slide's arrows: a step each way (its track is taken on the press)
				const Int slide = ( hit - HIT_PQ_FIRST ) / 3, part = ( hit - HIT_PQ_FIRST ) % 3;
				if( part != 1 )
					editPqSet( slide, editPqGet( slide ) + ( part == 2 ? 1 : -1 ) );
				break;
			}
			if( hit >= HIT_SMALL_HEIGHT_FIRST && hit < HIT_SMALL_HEIGHT_END )
			{
				// (2026-12-11 G22) a column's height arrows: a 2160th of the screen a click (both while together)
				const Int side = ( hit - HIT_SMALL_HEIGHT_FIRST ) / 3, part = ( hit - HIT_SMALL_HEIGHT_FIRST ) % 3;
				if( part != 1 )
					HudSmall_setHeight( side, HudSmall_height( side ) + ( part == 0 ? 1 : -1 ) );
				break;
			}
			if( hit == HIT_SMALL_TOGETHER )
			{
				HudSmall_setTogether( !HudSmall_together() );
				DEBUG_LOG(( "SMALL BUTTONS: the two heights %s\n", HudSmall_together() ? "move together" : "move each on its own" ));
				break;
			}
			if( hit >= HIT_SMALL_TICK_FIRST && hit < HIT_SMALL_TICK_END )
			{
				// (2026-12-11 G21) a tick in the Small buttons menu: a button's own, or a side's or All's for every button
				// under it; the bar lays its buttons out again at once, and the menu stays up for the next
				Int kinds[ EDIT_SMALL_LINES ], indexes[ EDIT_SMALL_LINES ];
				const Int lines = editSmallLines( kinds, indexes );
				const Int line = hit - HIT_SMALL_TICK_FIRST;
				if( line < lines )
					editSmallTickClick( kinds[ line ], indexes[ line ] );
				break;
			}
			if( hit >= HIT_COUNT_FOR_FIRST && hit < HIT_COUNT_FOR_END )
			{
				// (2026-12-11 G17) a tick in the Timers menu: a general's own, or a group's or All's for every row under
				// it; the menu stays up for the next
				Int kinds[ EDIT_SW_LINES ], indexes[ EDIT_SW_LINES ];
				const Int lines = editSwLines( kinds, indexes );
				const Int line = ( hit - HIT_COUNT_FOR_FIRST ) / EDIT_SW_TICKS, col = ( hit - HIT_COUNT_FOR_FIRST ) % EDIT_SW_TICKS;
				if( line < lines )
					editSwTickClick( kinds[ line ], indexes[ line ], col );
				break;
			}
			if( hit >= HIT_FONT_FIRST && hit < HIT_FONT_END )
			{
				// (2026-12-11 G23) a family picked: every word of the HUD in it at once (kept with Save)
				HudFont_choose( hit - HIT_FONT_FIRST );
				theEditFontOpen = FALSE;
				break;
			}
			if( hit >= HIT_STYLE_FIRST && hit < HIT_STYLE_END )
			{
				// the bar changes at once, every piece staying where it was put and as big
				HudStyle_choose( hit - HIT_STYLE_FIRST );
				theEditStyleOpen = FALSE;
				break;
			}
			if( hit >= HIT_ASPECT_FIRST && hit < HIT_ASPECT_FIRST + EDIT_ASPECT_ITEMS )
			{
				// the window's own choice, kept at once like Don't show tutorials
				theEditAspect = hit - HIT_ASPECT_FIRST;
				theEditAspectOpen = FALSE;
				if( !theEditTesting )
				{
					AsciiString name;
					name.translate( UnicodeString( theEditAspects[ theEditAspect ].name ) );
					HudLayout_writePreferenceText( "EditAspectGuide", name.str() );
				}
				break;
			}
			if( ( hit >= HIT_GLASS_LOOK_FIRST && hit < HIT_GLASS_LOOK_FIRST + GLASS_LOOKS )
					|| ( hit >= HIT_GLASS_WIN_LOOK_FIRST && hit < HIT_GLASS_WIN_LOOK_FIRST + GLASS_LOOKS ) )
			{
				// (2026-12-04) Frosted Glass: the glass's look, on the bar at once; part of the layout (Save, Revert).
				// The look the bar already wears changes nothing, so it leaves nothing to save
				const Int look = hit < HIT_GLASS_WIN_LOOK_FIRST ? hit - HIT_GLASS_LOOK_FIRST : hit - HIT_GLASS_WIN_LOOK_FIRST;
				if( look != HudGlass_look( HUD_ELEMENT_COMMAND_BAR ) )
					HudGlass_chooseLook( look );
				break;
			}
			if( hit >= HIT_GLASS_BEND_FIRST && hit < HIT_GLASS_BEND_FIRST + GLASS_BENDINGS )
			{
				HudGlass_setEdgeBending( hit - HIT_GLASS_BEND_FIRST );
				break;
			}
			// Button Sounds: a part's sound opens the sounds' list; its switch turns it on or off
			if( hit >= HIT_SOUND_PILL_FIRST && hit < HIT_SOUND_PILL_FIRST + GLASS_SLOTS )
			{
				editTogglePicker( hit - HIT_SOUND_PILL_FIRST, FALSE );
				break;
			}
			if( hit >= HIT_SOUND_SWITCH_FIRST && hit < HIT_SOUND_SWITCH_FIRST + GLASS_SLOTS )
			{
				const Int slot = hit - HIT_SOUND_SWITCH_FIRST;
				GlassSound_setSlotOn( slot, !GlassSound_slotOn( slot ) );
				break;
			}
			// ...a sound in the list is picked for the part and heard; its play button only lets it be heard
			if( hit >= HIT_PICK_ROW_FIRST && hit < HIT_PICK_ROW_END )
			{
				if( theEditPickSlot >= 0 )
					GlassSound_setSlotSound( theEditPickSlot, hit - HIT_PICK_ROW_FIRST );
				GlassSound_preview( hit - HIT_PICK_ROW_FIRST );
				break;
			}
			if( hit >= HIT_PICK_PLAY_FIRST && hit < HIT_PICK_PLAY_END )
			{
				GlassSound_preview( hit - HIT_PICK_PLAY_FIRST );
				break;
			}
			if( hit >= HIT_SHOW_PIECE_FIRST && hit < HIT_COUNT )
			{
				const Int piece = hit - HIT_SHOW_PIECE_FIRST;
				if( piece == HUD_ELEMENT_TALKING_HEAD )
				{
					// part of the layout: Save keeps it, Revert takes it back
					HudTalkingHead_setOn( !HudTalkingHead_on() );
				}
				else if( !editAlwaysShown( piece ) )
				{
					theEditShowPiece[ piece ] = !theEditShowPiece[ piece ];
					AsciiString key;
					key.format( "EditShow%s", HudLayout_key( piece ) );
					HudLayout_writePreference( key.str(), theEditShowPiece[ piece ] );
				}
			}
			break;
	}
}

static void editRelease( Int x, Int y )
{
	const Int drag = theEditDrag;
	const Int pressed = theEditPressed;
	theEditDrag = DRAG_NONE;
	theEditPressed = HIT_NONE;
	theEditSnappedX = theEditSnappedY = FALSE;
	// (hud3) the small button's own window
	if( pressed == HIT_SLIDE_WINDOW )
	{
		slideWinRelease( x, y );
		return;
	}
	// (hud3) a slide's live picture of its bar goes with the drag
	if( drag == DRAG_DROP || drag == DRAG_DROP_ALL )
		HudDrop_setPreview( -1, -1 );
	// (hud3e) a small button let go: moved, it stays where it was dragged (Save keeps it); not moved, its window opens
	if( drag == DRAG_SLIDE_BUTTON )
	{
		const Int which = theEditSlideDragWhich;
		theEditSlideDragWhich = -1;
		if( !theEditSlideDragMoved )
			HudSlideWindow_open( which );
		else
			DEBUG_LOG(( "SLIDE BUTTON: the %ls button slid along its edge\n", HudSlideButton_name( which ) ));
		theEditSlideDragMoved = FALSE;
		return;
	}
	// the volume let go: the command bar's sound, at it
	if( drag == DRAG_SOUND_VOLUME )
	{
		GlassSound_preview( GlassSound_slotSound( GLASS_SLOT_COMMAND_BAR ) );
		return;
	}
	if( drag != DRAG_NONE )
		return;		// a drag ends with its last move
	EditLayout g;
	editMeasure( &g );
	// a click is a press let go over what it pressed
	if( editHit( g, x, y ) == pressed )
		editClick( pressed );
}

static void editKey( UnsignedByte key, Int state )
{
	if( key == KEY_ESC )
	{
		if( !BitTest( state, KEY_STATE_UP ) )
			return;
		if( theEditConfirm )
			theEditConfirm = FALSE;
		else if( theEditPickSlot >= 0 && editGlassOn() )
			theEditPickSlot = -1;
		else if( theEditLayoutOpen )
			theEditLayoutOpen = FALSE;
		else if( theEditStyleOpen )
			theEditStyleOpen = FALSE;
		else if( theEditFontOpen )		// (G23)
			theEditFontOpen = FALSE;
		else if( theEditAspectOpen )
			theEditAspectOpen = FALSE;
		else if( theEditVoiceMenuFor != EDIT_VOICE_FOR_NONE )		// (G67)
			theEditVoiceMenuFor = EDIT_VOICE_FOR_NONE;
		else if( theEditCountForMenuOpen )			// (2026-12-05 G11)
			theEditCountForMenuOpen = FALSE;
		else if( theEditSmallMenuOpen )				// (2026-12-11 G21)
			theEditSmallMenuOpen = FALSE;
		else if( theEditSoundWinOpen && editGlassOn() )
			theEditSoundWinOpen = FALSE;
		else if( theEditGlassWinOpen && editGlassOn() )
			theEditGlassWinOpen = FALSE;
		else
			editAskToLeave();
		// (2026-12-04) Frosted Glass: Escape shuts something in a menu - the deep bubble
		if( GlassSound_isOn() )
			GlassSound_playSlot( GLASS_SLOT_EDIT_MODE );
		return;
	}
	if( !BitTest( state, KEY_STATE_DOWN ) || theEditConfirm )
		return;
	// the arrows nudge the picked piece a pixel, ten with Shift
	const Int step = BitTest( state, KEY_STATE_SHIFT ) ? 10 : 1;
	switch( key )
	{
		case KEY_LEFT: editNudge( -step, 0 ); break;
		case KEY_RIGHT: editNudge( step, 0 ); break;
		case KEY_UP: editNudge( 0, -step ); break;
		case KEY_DOWN: editNudge( 0, step ); break;
		default: break;
	}
}

static WindowMsgHandledType hudEditInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	if( !HudEditMode_isOn() )
		return MSG_HANDLED;
	const Int x = (Int)( mData1 & 0xFFFF ), y = (Int)( ( mData1 >> 16 ) & 0xFFFF );
	switch( msg )
	{
		case GWM_LEFT_DOWN:
			editPress( x, y );
			break;
		case GWM_LEFT_DRAG:
			editDragTo( x, y );
			break;
		case GWM_LEFT_UP:
			editRelease( x, y );
			break;
		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
		{
			// (2026-12-04) a number or a code being typed goes in first, as on a press elsewhere
			HudTyping_commit();
			// over the sounds' list the wheel goes through the sounds
			if( theEditPickSlot >= 0 && TheMouse != NULL )
			{
				EditLayout g;
				editMeasure( &g );
				const MouseIO *io = TheMouse->getMouseStatus();
				if( g.pick && io != NULL && editIn( g.pickRect, io->pos.x, io->pos.y ) )
				{
					theEditPickScroll += msg == GWM_WHEEL_UP ? -1 : 1;
					break;
				}
			}
			// the wheel sizes the picked piece,
			// (2026-12-05) 1% a notch (it was 5%)
			if( theEditSelected >= 0 && !theEditConfirm )
				editSetSize( HudLayout_get( theEditSelected ).scale + ( msg == GWM_WHEEL_UP ? 0.01f : -0.01f ) );
			break;
		}
		case GWM_CHAR:
			// (2026-12-04) while a number or a code is typed, every key is its box's, never Edit Mode's own
			if( HudTyping_isOn() )
				HudTyping_key( (UnsignedByte)mData1, (Int)mData2 );
			else
				editKey( (UnsignedByte)mData1, (Int)mData2 );
			break;
		default:
			break;
	}
	// everything is Edit Mode's while it is up: no click, drag or key reaches the game
	return MSG_HANDLED;
}

/// (2026-12-04) Edit Mode's window takes the keyboard while a number or a colour's code is typed in it (HudTyping), and
/// only then: the rest of the time the keys go where they always went
static WindowMsgHandledType hudEditSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	if( msg == GWM_INPUT_FOCUS )
	{
		if( mData1 == TRUE && mData2 != 0 )
			*(Bool *)mData2 = HudTyping_isOn();
		return MSG_HANDLED;
	}
	return GameWinDefaultSystem( window, msg, mData1, mData2 );
}

//-------------------------------------------------------------------------------------------------
// Opening and closing ------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
void HudEditMode_open( void )
{
	if( theEditWindow != NULL || TheWindowManager == NULL || TheDisplay == NULL )
		return;
	// the pieces where they stand, not slid down on their own buttons
	HudDrop_raiseAll();
	// (hud3) a small button's window from the game is put away: Edit Mode opens its own on a click on the button's box
	HudSlideWindow_close();
	editReadPreferences();
	if( theEditColors == NULL )
		theEditColors = NEW EditPalette;
	// (2026-12-05) the General's Promotions window up with Edit Mode, to be seen and placed (shown, not opened), and
	// under Edit Mode's window, made after it
	if( TheControlBar != NULL )
		TheControlBar->showPurchaseScienceForEditMode( TRUE );

	WinInstanceData instData;
	instData.init();
	BitSet( instData.m_style, GWS_USER_WINDOW );
	theEditScreenW = TheDisplay->getWidth();
	theEditScreenH = TheDisplay->getHeight();
	theEditWindow = TheWindowManager->winCreate( NULL, WIN_STATUS_ENABLED, 0, 0, theEditScreenW, theEditScreenH,
																							 hudEditSystem, &instData );
	if( theEditWindow == NULL )
	{
		if( TheControlBar != NULL )
			TheControlBar->showPurchaseScienceForEditMode( FALSE );		// no Edit Mode: as it was
		return;
	}
	theEditWindow->winSetInputFunc( hudEditInput );
	theEditWindow->winSetDrawFunc( hudEditDraw );
	theEditWindow->winBringToTop();
	TheWindowManager->winSetModal( theEditWindow );
	TheWindowManager->winCapture( theEditWindow );
	TheWindowManager->winSetFocus( theEditWindow );

	theEditCloseWanted = FALSE;
	theEditSelected = -1;
	theEditDrag = DRAG_NONE;
	theEditPressed = HIT_NONE;
	theEditLayoutOpen = FALSE;
	theEditLogoMenuOpen = FALSE;
	theEditVoiceMenuFor = EDIT_VOICE_FOR_NONE;		// (G67)
	theEditStyleOpen = FALSE;
	theEditFontOpen = FALSE;
	theEditAspectOpen = FALSE;
	theEditGlassWinOpen = FALSE;
	theEditGlassWinShift.x = theEditGlassWinShift.y = 0;
	theEditHoverSoundWas = -1;
	theEditSoundWinOpen = FALSE;
	theEditSoundWinShift.x = theEditSoundWinShift.y = 0;
	theEditPickSlot = -1;
	theEditPickScroll = 0;
	theEditConfirm = FALSE;
	theEditPieceShift.x = theEditPieceShift.y = 0;
	theEditPieceWinFor = -1;
	theEditSnappedX = theEditSnappedY = FALSE;
	theEditTutorial = theEditNoTutorials ? -1 : 0;
	theEditPiecesLit = FALSE;		// (2026-12-05 G15)
	if( TheMouse )
		TheMouse->setCursor( Mouse::ARROW );
	DEBUG_LOG(( "HUD EDIT MODE: open, %dx%d\n", theEditScreenW, theEditScreenH ));
}

static void editClose( void )
{
	if( theEditWindow == NULL )
		return;
	theEditPiecesLit = FALSE;		// (2026-12-05 G15)
	// (hud3) the small button's window and a slide's live picture go with it
	HudSlideWindow_close();
	HudDrop_setPreview( -1, -1 );
	// (2026-12-04) and a number or a code being typed in it, as it was
	HudTyping_windowGone( theEditWindow );
	theEditTypeSpots.clear();
	// no alarm blinks on once Edit Mode is gone
	theEditAlarmTouched[ HUD_ALARM_ATTACK ] = theEditAlarmTouched[ HUD_ALARM_PROMOTION ] = FALSE;
	// (2026-12-05 G11) nor does the countdown's preview go on speaking
	SuperweaponCountdown_previewStop();
	StrikeVoice_previewStop();		// (G66)
	HudAlarm_setPreview( HUD_ALARM_ATTACK, FALSE );
	HudAlarm_setPreview( HUD_ALARM_PROMOTION, FALSE );
	// leaving without saving takes the layout back to what was saved, as Exit's question says
	if( !theEditCloseSaves && HudLayout_isDirty() )
		HudLayout_revert();
	// (2026-12-05) the General's Promotions window as the player had it before Edit Mode: shut, or open
	if( TheControlBar != NULL )
		TheControlBar->showPurchaseScienceForEditMode( FALSE );
	TheWindowManager->winUnsetModal( theEditWindow );
	TheWindowManager->winRelease( theEditWindow );
	TheWindowManager->winDestroy( theEditWindow );
	theEditWindow = NULL;
	theEditCloseWanted = FALSE;
	theEditSelected = -1;
	theEditDrag = DRAG_NONE;
	theEditTutorial = -1;
	theEditConfirm = FALSE;
	theEditLayoutOpen = FALSE;
	theEditLogoMenuOpen = FALSE;
	theEditVoiceMenuFor = EDIT_VOICE_FOR_NONE;		// (G67)
	theEditStyleOpen = FALSE;
	theEditFontOpen = FALSE;
	theEditAspectOpen = FALSE;
	theEditGlassWinOpen = FALSE;
	theEditHoverSoundWas = -1;
	theEditSoundWinOpen = FALSE;
	theEditPickSlot = -1;
	editFreeStrings();
	// the pause the menu put the game in goes with Edit Mode, as it goes when the menu is put away
	if( TheGameLogic && !TheGameLogic->isInMultiplayerGame() )
		TheGameLogic->setGamePaused( FALSE );
	DEBUG_LOG(( "HUD EDIT MODE: closed\n" ));
}

/// the test build's scene 71, once the Superweapon Timers' window is up: its rows set through their own arrows
static Int theEditTestPickWhenShown = -1;
static void editTestSuperweaponRows( void );

//-------------------------------------------------------------------------------------------------
/** (2026-12-05) In the glass the Escape menu showed through Options and Save / Load, opened over it by
	* its buttons.  While either is up, the menu's window is out of sight - the menu still open, so Escape and the windows'
	* own Back and Accept go back to it as they always did - and it is back once both are gone.  Only the menu in the glass:
	* under any other bar style it stays under them as it always was.  Every client frame (HudEditMode_update). */
//-------------------------------------------------------------------------------------------------
static GameWindow *theQuitHiddenUnder = NULL;		///< the menu's window while it is hidden under one of them

/// Options or Save / Load up on the screen: the shell's Options layout shown, Save / Load's window shown
static Bool quitGlassWindowOver( void )
{
	if( ReplayMenu_isOpenInGame() )
		return TRUE;		// (G28c) the replay list opened from Save / Load
	// (G28d) Save / Load's question; answered, or put away with the menu, it is forgotten at once (its window may be freed)
	if( theLoadQuestion != NULL && theLoadQuestion != quitConfirmationWindow )
		theLoadQuestion = NULL;
	if( theLoadQuestion != NULL )
		return TRUE;
	if( TheShell != NULL )
	{
		WindowLayout *options = TheShell->getOptionsLayout( FALSE );
		if( options != NULL && !options->isHidden() )
			return TRUE;
	}
	static NameKeyType saveLoadKey = NAMEKEY_INVALID;
	if( saveLoadKey == NAMEKEY_INVALID )
		saveLoadKey = TheNameKeyGenerator->nameToKey( AsciiString( "PopupSaveLoad.wnd:SaveLoadMenu" ) );
	GameWindow *saveLoad = TheWindowManager != NULL ? TheWindowManager->winGetWindowFromId( NULL, saveLoadKey ) : NULL;
	return saveLoad != NULL && !saveLoad->winIsHidden();
}

static void quitGlassWatchWindowsOver( void )
{
	GameWindow *menu = ( isVisible && quitMenuLayout != NULL && quitGlassDressed( quitMenuLayout ) ) ? quitMenuLayout->getFirstWindow() : NULL;
	// the menu put away (or its layout gone) while it was hidden: nothing is held hidden any more, and the next time the
	// menu comes up it comes up as it always does.  The old window is only compared, never touched.
	if( theQuitHiddenUnder != NULL && theQuitHiddenUnder != menu )
		theQuitHiddenUnder = NULL;
	if( menu == NULL )
		return;
	const Bool over = quitGlassWindowOver();
	if( over && theQuitHiddenUnder == NULL && !menu->winIsHidden() )
	{
		menu->winHide( TRUE );
		theQuitHiddenUnder = menu;
		DEBUG_LOG(( "ESCAPE MENU: out of sight under Options or Save / Load\n" ));
	}
	else if( !over && theQuitHiddenUnder == menu )
	{
		menu->winHide( FALSE );
		theQuitHiddenUnder = NULL;
		DEBUG_LOG(( "ESCAPE MENU: back, Options and Save / Load gone\n" ));
	}
}

//-------------------------------------------------------------------------------------------------
/** (G28c test) ZH_REPLAY_AUTOTEST "76:N": in the game taken command of, N frames after the take, what a player clicks,
	* a picture of each: the Escape menu, Save / Load (its question), Replays (the list over the match), Back (the menu
	* again), and then Save / Load, Replays and ClaudeTest-TakenIntro2 played from the list (a double click on its row).
	* The match is paused under the menu, so the steps go by the clock.  The match's replay, when it is put away, keeps its
	* own name (TheRecorderTestKeepsReplay in QuitMenu_watchReplay), as the test's other quits keep it. */
//-------------------------------------------------------------------------------------------------
extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
extern Bool TheReplayCommandTaken;
extern Bool ReplayMenu_testBack( void );
extern Bool ReplayMenu_testWatch( const char *part );
static Int theLoadTestStep = -1;				///< -1 waiting for the take (or no test), then the steps, 99 done
static UnsignedInt theLoadTestAtFrame = 0;
static UnsignedInt theLoadTestNextMs = 0;
static Int theLoadTestWanted = -1;			///< -1 not read, 0 no test, 1 the test

static void loadTestPress( GameWindow *button, const char *what )
{
	if( button == NULL || button->winGetOwner() == NULL )
	{
		DEBUG_LOG(( "ESCAPE MENU TEST: no %s to press\n", what ));
		return;
	}
	DEBUG_LOG(( "ESCAPE MENU TEST: %s pressed\n", what ));
	TheWindowManager->winSendSystemMsg( button->winGetOwner(), GBM_SELECTED, (WindowMsgData)button, 0 );
}

static GameWindow *loadTestQuestionButton( const char *name )
{
	if( quitConfirmationWindow == NULL )
		return NULL;
	return TheWindowManager->winGetWindowFromId( quitConfirmationWindow, TheNameKeyGenerator->nameToKey( AsciiString( name ) ) );
}

static void loadTestUpdate( void )
{
	if( theLoadTestWanted < 0 )
	{
		std::vector< UnsignedInt > values;
		theLoadTestWanted = GameLogic_autoTestCode( 76, &values ) && !values.empty() ? 1 : 0;
		theLoadTestAtFrame = theLoadTestWanted ? values.front() : 0;
	}
	if( theLoadTestWanted != 1 || theLoadTestStep == 99 || TheGameLogic == NULL || TheDisplay == NULL )
		return;
	const UnsignedInt now = Clock_Milliseconds();
	if( theLoadTestStep < 0 )
	{
		// the frame it starts on: N after the take, counted from the first frame the take is seen
		static UnsignedInt s_takenSeenAt = 0;
		if( !TheReplayCommandTaken || TheGameLogic->isInReplayGame() )
			return;
		if( s_takenSeenAt == 0 )
			s_takenSeenAt = TheGameLogic->getFrame();
		if( TheGameLogic->getFrame() < s_takenSeenAt + theLoadTestAtFrame )
			return;
		theLoadTestStep = 0;
		theLoadTestNextMs = now;
	}
	if( now < theLoadTestNextMs )
		return;
	theLoadTestNextMs = now + 1500;
	switch( theLoadTestStep++ )
	{
		case 0:
			DEBUG_LOG(( "ESCAPE MENU TEST: frame %u, the menu opened\n", TheGameLogic->getFrame() ));
			if( !isVisible )
				ToggleQuitMenu();
			break;
		case 1:
			loadTestPress( buttonSaveLoadWin, "Save / Load" );
			break;
		case 2:
			TheDisplay->takeScreenShot();
			DEBUG_LOG(( "ESCAPE MENU TEST: the question photographed\n" ));
			break;
		case 3:
			loadTestPress( loadTestQuestionButton( "MessageBox.wnd:ButtonNo" ), "Replays" );
			break;
		case 4:
			TheDisplay->takeScreenShot();
			DEBUG_LOG(( "ESCAPE MENU TEST: the replay list photographed (%s)\n", ReplayMenu_isOpenInGame() ? "up" : "NOT UP" ));
			break;
		case 5:
			DEBUG_LOG(( "ESCAPE MENU TEST: the list's Back%s\n", ReplayMenu_testBack() ? "" : " NOT THERE" ));
			break;
		case 6:
			TheDisplay->takeScreenShot();
			DEBUG_LOG(( "ESCAPE MENU TEST: the menu photographed (the list %s)\n", ReplayMenu_isOpenInGame() ? "STILL UP" : "gone" ));
			break;
		case 7:
			loadTestPress( buttonSaveLoadWin, "Save / Load" );
			break;
		case 8:
			loadTestPress( loadTestQuestionButton( "MessageBox.wnd:ButtonNo" ), "Replays" );
			break;
		case 9:
			DEBUG_LOG(( "ESCAPE MENU TEST: ClaudeTest-TakenIntro2 %s\n", ReplayMenu_testWatch( "ClaudeTest-TakenIntro2" ) ? "played from the list" : "NOT IN THE LIST" ));
			theLoadTestStep = 99;
			break;
	}
}

void HudEditMode_update( void )
{
	// (G28c test) "76:N", the Escape menu's replay list clicked through
	loadTestUpdate();
	// (G28c) the replay list opened in a match: its Delete and Copy, as the shell's update does them
	ReplayMenu_inGameUpdate();
	// (2026-12-05) the glass Escape menu out of sight under Options and Save / Load, and back after them
	quitGlassWatchWindowsOver();
	HudLayout_tick();
	// (2026-12-04) a number or a code being typed: in on a press elsewhere, gone with its window
	HudTyping_update();
	// (hud3) a small button's own window, in a game or in Edit Mode
	slideWinUpdate();
	if( theEditWindow == NULL )
		return;
	// the match is over, or the screen has changed under the window: out, and nothing unsaved kept
	const Bool gone = TheGameLogic == NULL || !TheGameLogic->isInGame() || TheGameLogic->isInShellGame()
		|| TheDisplay == NULL || TheDisplay->getWidth() != theEditScreenW || TheDisplay->getHeight() != theEditScreenH;
	if( gone && !theEditCloseWanted )
		editRequestClose( FALSE );
	if( theEditCloseWanted )
	{
		editClose();
		return;
	}
	// (2026-12-05) the General's Promotions window kept up as long as Edit Mode is (a new bar style puts it away, as any
	// change of the bar's scheme does): brought up again, it is under Edit Mode's window again
	if( TheControlBar && TheControlBar->showPurchaseScienceForEditMode( TRUE ) )
		theEditWindow->winBringToTop();
	if( TheControlBar )
		TheControlBar->reportHudPieces();
	// the test build's scene 71: the Superweapon Timers picked once its tray is on screen (it is drawn after this)
	if( theEditTestPickWhenShown >= 0 && HudLayout_reported( theEditTestPickWhenShown, NULL ) )
	{
		theEditSelected = theEditTestPickWhenShown;
		theEditTestPickWhenShown = -1;
		if( theEditSelected == HUD_ELEMENT_SUPERWEAPONS )
			editTestSuperweaponRows();
		else
			DEBUG_LOG(( "HUD EDIT MODE TEST: %ls picked once it showed\n", HudLayout_label( theEditSelected ) ));
	}
	// a picked piece no longer on screen is let go
	if( theEditSelected >= 0 && !HudLayout_reported( theEditSelected, NULL ) && theEditDrag != DRAG_PIECE )
		theEditSelected = -1;
	// (2026-12-05 G11) the countdown's preview says its next number on time, for as long as its window is up
	if( theEditSelected == HUD_ELEMENT_SUPERWEAPONS )
		SuperweaponCountdown_previewUpdate();
	else
		SuperweaponCountdown_previewStop();
	// (G66) and the Strike Groups gauge's voice, picked in its window
	if( theEditSelected == HUD_ELEMENT_STRIKE_GROUPS )
		StrikeVoice_previewUpdate();
	else
		StrikeVoice_previewStop();
	editAlarmPreviews();
	if( TheMouse )
		TheMouse->setCursor( Mouse::ARROW );
}

//-------------------------------------------------------------------------------------------------
/** (HUD Edit Mode test, the test build's unattended pictures, ZH_REPLAY_AUTOTEST "30:S") Edit Mode as
	* the picture before which it is asked for wants it.  Nothing is written to HudLayout.ini: the
	* layout and the window's choices are set in memory only, and the game quits after the pictures.
	* 1: just opened, the tutorial's first tip; 2: a piece picked, its window up, every piece's box; 3: a
	* layout moved and sized, a bar's art hidden, Advanced Options open; 4: Edit Mode left with that
	* layout kept on screen, the HUD as it would play; 5: leaving with it unsaved, the question.
	* (hud1c) Scenes 6 to 8 go through the window's own mouse handling, with the messages the window
	* system would send it: 6: a piece taken by its middle and dragged, still held, Snap to Elements
	* on; 7: let go; 8: the minimap picked with a click, two notches of the wheel down, and a click on
	* Hide Bar Art; (hud1e) 9: the picked piece's size arrow clicked four times where it first stood, its
	* window staying put; (hud1f) 10: the Selection Bar picked and its logo menu opened with a click on the
	* dropdown; 11: "China - Dragon" (a .png in the folder) picked from the menu with a click.
	* (2026-12-05) The wheel and the arrows go 1% now: 8 turns the wheel ten notches and 9 clicks twenty times, so
	* the pictures show the same sizes as before (90%, then 20% bigger). */
//-------------------------------------------------------------------------------------------------
/// (test) the mouse as the window system hands it to Edit Mode's window
static void editTestMouse( UnsignedInt msg, Int x, Int y )
{
	hudEditInput( theEditWindow, msg, (WindowMsgData)( ( x & 0xFFFF ) | ( ( y & 0xFFFF ) << 16 ) ), 0 );
}

/// (test) the replay's first player looked at, as the observer's bar does when one is picked, so the
/// money tab has a purse to show
static Player *editTestFollowPlayer( void )
{
	if( TheControlBar == NULL )
		return NULL;
	if( TheControlBar->getObserverLookAtPlayer() == NULL )
	{
		for( Int i = 0; i < ThePlayerList->getPlayerCount(); i++ )
		{
			Player *player = ThePlayerList->getNthPlayer( i );
			if( player != NULL && player->isPlayableSide() && !player->isPlayerObserver() )
			{
				TheControlBar->setObserverLookAtPlayer( player );
				break;
			}
		}
	}
	return TheControlBar->getObserverLookAtPlayer();
}

static void editTestSuperweaponRows( void )
{
	theEditPieceShift.x = theEditPieceShift.y = 0;
	theEditPieceWinFor = -1;
	EditLayout g;
	editMeasure( &g );
	if( g.piece && g.swRows )
	{
		for( Int i = 0; i < HUD_SUPERWEAPON_CELLS_MAX && HudSuperweapons_cells() > 6; i++ )
		{
			const Int mx = ( g.swCellsLess.lo.x + g.swCellsLess.hi.x ) / 2, my = ( g.swCellsLess.lo.y + g.swCellsLess.hi.y ) / 2;
			editTestMouse( GWM_LEFT_DOWN, mx, my );
			editTestMouse( GWM_LEFT_UP, mx, my );
		}
		if( HudSuperweapons_countdown() == 5 )
		{
			const Int mx = ( g.swCountLess.lo.x + g.swCountLess.hi.x ) / 2, my = ( g.swCountLess.lo.y + g.swCountLess.hi.y ) / 2;
			editTestMouse( GWM_LEFT_DOWN, mx, my );
			editTestMouse( GWM_LEFT_UP, mx, my );
		}
		// (2026-12-05 G11) its voice turned to Kolt through its own arrow, and "Count for" set to the enemies' nukes
		// through its menu; the menu opened again for the picture
		if( HudSuperweapons_voice() != CountdownVoices_find( AsciiString( "Kolt" ) ) )
		{
			const Int mx = ( g.swVoiceMore.lo.x + g.swVoiceMore.hi.x ) / 2, my = ( g.swVoiceMore.lo.y + g.swVoiceMore.hi.y ) / 2;
			editTestMouse( GWM_LEFT_DOWN, mx, my );
			editTestMouse( GWM_LEFT_UP, mx, my );
		}
		// (2026-12-11 G17) the Timers menu opened through its button, and in it the Show tick for his own timers turned
		// off on the All line and the China group's enemy Voice tick turned off; the menu left open for the picture
		{
			const Int bx = ( g.swForButton.lo.x + g.swForButton.hi.x ) / 2, by = ( g.swForButton.lo.y + g.swForButton.hi.y ) / 2;
			if( !theEditCountForMenuOpen )
			{
				editTestMouse( GWM_LEFT_DOWN, bx, by );
				editTestMouse( GWM_LEFT_UP, bx, by );
			}
			EditLayout opened;
			editMeasure( &opened );
			for( Int l = 0; opened.countForMenu && l < opened.swLines; l++ )
			{
				Int col = -1;
				if( opened.swLineKind[ l ] == EDIT_SW_LINE_ALL && HudSuperweapons_tick( HUD_SW_ROW_USA, HUD_SW_SIDE_OWN, FALSE ) )
					col = HUD_SW_SIDE_OWN;
				else if( opened.swLineKind[ l ] == EDIT_SW_LINE_GROUP && opened.swLineIndex[ l ] == HUD_SW_GROUP_CHINA
								 && HudSuperweapons_tick( HUD_SW_ROW_CHINA, HUD_SW_SIDE_ENEMY, TRUE ) )
					col = HUD_SW_SIDES + HUD_SW_SIDE_ENEMY;
				if( col < 0 )
					continue;
				const IRegion2D &t = opened.swTick[ l ][ col ];
				const Int ix = ( t.lo.x + t.hi.x ) / 2, iy = ( t.lo.y + t.hi.y ) / 2;
				editTestMouse( GWM_LEFT_DOWN, ix, iy );
				editTestMouse( GWM_LEFT_UP, ix, iy );
			}
		}
	}
	DEBUG_LOG(( "HUD EDIT MODE TEST: scene 71: the Superweapon Timers' window %s, timers %d, countdown from %d in %ls, timers %ls "
							"(own shown %d, China enemy voice %d), its menu %s\n", g.piece ? "up" : "not up", HudSuperweapons_cells(),
							HudSuperweapons_countdown(), HudSuperweapons_voiceName( HudSuperweapons_voice() ), editSwSummary(),
							HudSuperweapons_tick( HUD_SW_ROW_USA, HUD_SW_SIDE_OWN, FALSE ), HudSuperweapons_tick( HUD_SW_ROW_CHINA, HUD_SW_SIDE_ENEMY, TRUE ),
							theEditCountForMenuOpen ? "open" : "shut" ));
}

/// (test, 2026-12-04) a number or a colour's code typed as a player types it: its box opened over x, y, the keys ('#' is
/// Shift 3), and Enter - or the box left open, for the picture
static void editTestType( const HudTypingField &field, Int x, Int y, const char *keys, Bool enter )
{
	static const UnsignedByte digitKeys[ 10 ] = { KEY_0, KEY_1, KEY_2, KEY_3, KEY_4, KEY_5, KEY_6, KEY_7, KEY_8, KEY_9 };
	static const UnsignedByte letterKeys[ 6 ] = { KEY_A, KEY_B, KEY_C, KEY_D, KEY_E, KEY_F };
	HudTyping_begin( field, editRect( x - 60, y - 16, 120, 32 ), theEditWindow );
	for( const char *k = keys; *k; ++k )
	{
		UnsignedByte key = KEY_NONE;
		Int shift = 0;
		if( *k >= '0' && *k <= '9' )
			key = digitKeys[ *k - '0' ];
		else if( *k >= 'A' && *k <= 'F' )
			key = letterKeys[ *k - 'A' ];
		else if( *k == '#' )
		{
			key = KEY_3;
			shift = KEY_STATE_LSHIFT;
		}
		if( key == KEY_NONE )
			continue;
		HudTyping_key( key, KEY_STATE_DOWN | shift );
		HudTyping_key( key, KEY_STATE_UP | shift );
	}
	if( enter )
	{
		HudTyping_key( KEY_ENTER, KEY_STATE_DOWN );
		HudTyping_key( KEY_ENTER, KEY_STATE_UP );
	}
}

static Int editTestStyleNamed( const char *name )
{
	for( Int i = 0; i < HudStyle_count(); i++ )
	{
		AsciiString key = HudStyle_key( i );
		if( key.compareNoCase( name ) == 0 )
			return i;
	}
	return 0;
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-04 G4, the test build's unattended pictures) the Escape menu, opened as Escape opens it, over the
	* replay with America's bar under it: 170 in Frosted Glass as a replay or a multiplayer match has it (no Save/Load);
	* 171 the same with the pointer on Options (the gold line); 172 Return to Game held down (the blue pill); 173 the full
	* menu, as a campaign or a skirmish has it (Save/Load first, as in the design's picture); 174 that menu as in a film, Save/Load
	* and Options greyed; 175 the menu of 170 in ControlBar Pro, as it always was (what the glass changed put back); 176 a
	* multiplayer match lost, Surrender greyed; 177 a campaign's Restart Mission and Exit Mission.  The game goes on under
	* it - a replay's menu would pause it, and the picture's frame would never come - and the pointer the pictures show is
	* the scene's, not the mouse's.  Nothing is saved. */
//-------------------------------------------------------------------------------------------------
static void quitMenuTestScene( Int scene )
{
	if( theEditWindow != NULL )
	{
		editRequestClose( TRUE );
		editClose();
	}
	HudSlideWindow_close();
	HudDrop_setPreview( -1, -1 );
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
		TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
	HudDrop_raiseAll();
	if( manager != NULL )
		manager->setControlBarScheme( AsciiString( "America8x6" ) );
	HudStyle_choose( editTestStyleNamed( scene == 175 ? "ControlBarPro" : "FrostedGlass" ) );
	if( TheControlBar != NULL )
		TheControlBar->testShowSelected( NULL );

	// put away first when it is up, so it opens afresh in this scene's bar style and layout (Options over it, as scene 118
	// leaves it, goes first: Escape puts that away before the menu)
	theQuitTestLook = FALSE;
	theQuitTestHot = NULL;
	theQuitTestHeld = FALSE;
	if( TheShell != NULL && TheShell->getOptionsLayout( FALSE ) != NULL )
		ToggleQuitMenu();
	if( isVisible )
		ToggleQuitMenu();
	theQuitMenuTestFull = scene == 173 || scene == 174 || scene == 177;
	ToggleQuitMenu();
	theQuitMenuTestFull = FALSE;
	if( TheGameLogic != NULL )
		TheGameLogic->setGamePaused( FALSE );
	GameWindow *menu = quitMenuLayout != NULL ? quitMenuLayout->getFirstWindow() : NULL;
	if( !isVisible || menu == NULL )
	{
		DEBUG_LOG(( "ESCAPE MENU TEST: scene %d: the menu would not open\n", scene ));
		return;
	}

	// each scene from the words the layout has and every button pressable, then its own
	GameWindow *returnWin = TheWindowManager->winGetWindowFromId( NULL, buttonReturn );
	if( buttonRestartWin != NULL )
	{
		GadgetButtonSetText( buttonRestartWin, TheGameText->fetch( scene == 176 ? "GUI:Surrender" : ( scene == 177 ? "GUI:RestartMission" : "GUI:RestartGame" ) ) );
		buttonRestartWin->winEnable( scene != 176 );
	}
	if( buttonExitWin != NULL )
		GadgetButtonSetText( buttonExitWin, TheGameText->fetch( scene == 177 ? "GUI:ExitMission" : "GUI:Exit" ) );
	if( buttonOptionsWin != NULL )
		buttonOptionsWin->winEnable( scene != 174 );
	if( buttonSaveLoadWin != NULL )
		buttonSaveLoadWin->winEnable( scene != 174 );
	if( quitGlassDressed( quitMenuLayout ) )
		quitGlassDress( quitMenuLayout );		// the words changed: each pill fitted round them again
	theQuitTestLook = TRUE;
	theQuitTestHot = scene == 171 ? buttonOptionsWin : ( scene == 172 ? returnWin : NULL );
	theQuitTestHeld = scene == 172;

	ICoord2D at, size;
	menu->winGetScreenPosition( &at.x, &at.y );
	menu->winGetSize( &size.x, &size.y );
	DEBUG_LOG(( "ESCAPE MENU TEST: scene %d: the %s menu %s, %dx%d at %d,%d on a %dx%d screen\n", scene,
							quitMenuLayout == noSaveLoadQuitMenuLayout ? "no-save" : "full", quitGlassDressed( quitMenuLayout ) ? "in the glass" : "as it always was",
							size.x, size.y, at.x, at.y, TheDisplay ? TheDisplay->getWidth() : 0, TheDisplay ? TheDisplay->getHeight() : 0 ));
	for( GameWindow *child = menu->winGetChild(); child != NULL; child = child->winGetNext() )
	{
		ICoord2D bAt, bSize;
		child->winGetScreenPosition( &bAt.x, &bAt.y );
		child->winGetSize( &bSize.x, &bSize.y );
		AsciiString words;
		words.translate( child->winGetText() );
		DEBUG_LOG(( "ESCAPE MENU TEST:   %s '%s' %dx%d at %d,%d%s%s%s\n", child->winGetInstanceData()->m_decoratedNameString.str(), words.str(),
								bSize.x, bSize.y, bAt.x, bAt.y, child->winIsHidden() ? " hidden" : "", child->winGetEnabled() ? "" : " greyed",
								child == theQuitTestHot ? ( theQuitTestHeld ? " held down" : " under the pointer" ) : "" ));
	}
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05, the test build's unattended pictures) the glass replay bar over the replay, America's bar in Frosted
	* Glass under it, out of Edit Mode: 180 Take Command and Conquer at rest (its glow behind the letters, the haze in its
	* glass, the light round its edge); 181 under the pointer (grown, glowing more); 182 held down; 183 the speeds' lit pill
	* caught at the top of its swing gliding from 0.5x to 4x; 184 from 1x to 8x, squeezed against the end.  The pointer and
	* the moment the pictures show are the scene's (ReplayControl_testScene, held from HudEditMode_testScene), not the
	* mouse's or the clock's.  Nothing is saved. */
//-------------------------------------------------------------------------------------------------
extern void ReplayControl_testScene( Int scene );		// ReplayControls.cpp
static void replayBarTestScene( Int scene )
{
	if( theEditWindow != NULL )
	{
		editRequestClose( TRUE );
		editClose();
	}
	HudSlideWindow_close();
	HudDrop_setPreview( -1, -1 );
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
		TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
	HudDrop_raiseAll();
	if( manager != NULL )
		manager->setControlBarScheme( AsciiString( "America8x6" ) );
	HudStyle_choose( editTestStyleNamed( "FrostedGlass" ) );
	if( TheControlBar != NULL )
		TheControlBar->testShowSelected( NULL );
	static const char *const shown[] = { "Take Command and Conquer at rest", "Take Command and Conquer under the pointer",
		"Take Command and Conquer held down", "the speeds' pill gliding from 0.5x to 4x, at the top of its swing",
		"the speeds' pill gliding from 1x to 8x, squeezed against the end" };
	DEBUG_LOG(( "REPLAY BAR TEST: scene %d: %s, the bar %s\n", scene, scene - 180 < 5 ? shown[ scene - 180 ] : "the bar at rest",
							HudGlass_isOn() ? "in Frosted Glass" : "not in Frosted Glass (no glass bar to show)" ));
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05, the test build's pictures of the glass itself) Frosted Glass on America's bar, out of Edit Mode, all
	* pieces up, the followed player's dozer shown selected as in the selection-bar scenes (its command buttons in their
	* wells, the money tab, the power bar): 190 in the player's own glass settings; 191 the Grey look with Frost 80 %; 192
	* the player's look with Frost and Dark layer at 100 %; 193 the player's own settings with nothing selected; (G10) 194
	* and 195 as 192, the dark layer's edge at half (194) and 1.6 times (195) its distance in from the glass's edge.  The look,
	* frost and dark layer are put back to the player's own before each scene; nothing is saved. */
//-------------------------------------------------------------------------------------------------
static Int theGlassTestLook = -2, theGlassTestFrost = -1, theGlassTestDark = -1;		///< the player's own, while a scene changed them
static Int theGlassTestFrostEdge = -1, theGlassTestDarkEdge = -1;		///< (2026-12-05 G10c) ...and the edges (scene 166)
static Int theGlassTestStyle = -1;		///< (G10c) the bar style scene 166 put Frosted Glass in place of (a bar in no glass), -1 none
static Int theSmallTestTogether = -1;	///< (G22) the player's own "Move both sides together" while scene 168 shows it off, -1 none
static void glassTestRestore( void )
{
	if( theGlassTestStyle >= 0 )
		HudStyle_choose( theGlassTestStyle );
	theGlassTestStyle = -1;
	if( theGlassTestLook != -2 )
		HudGlass_chooseLook( theGlassTestLook );
	if( theGlassTestFrost >= 0 )
		HudGlass_setFrost( theGlassTestFrost );
	if( theGlassTestDark >= 0 )
		HudGlass_setDarkLayer( theGlassTestDark );
	if( theGlassTestFrostEdge >= 0 )
		HudGlass_setFrostEdge( theGlassTestFrostEdge );
	if( theGlassTestDarkEdge >= 0 )
		HudGlass_setDarkEdge( theGlassTestDarkEdge );
	theGlassTestLook = -2;
	theGlassTestFrost = theGlassTestDark = -1;
	theGlassTestFrostEdge = theGlassTestDarkEdge = -1;
	GlassLook_setDarkInsetTest( 1.0f );
	HudSmall_testHide( 0 );		// (G21) the small buttons scene 167 kept off the bar, given back
	theEditSmallMenuOpen = FALSE;
	HudSmall_testHeights( -1, -1 );		// (G22) and the heights and "together" scene 168 changed
	if( theSmallTestTogether >= 0 )
		HudSmall_setTogether( theSmallTestTogether != 0 );
	theSmallTestTogether = -1;
}
static void glassBarTestScene( Int scene )
{
	if( theEditWindow != NULL )
	{
		editRequestClose( TRUE );
		editClose();
	}
	HudSlideWindow_close();
	HudDrop_setPreview( -1, -1 );
	ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
	if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
		TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
	HudDrop_raiseAll();
	if( manager != NULL )
		manager->setControlBarScheme( AsciiString( "America8x6" ) );
	HudStyle_choose( editTestStyleNamed( "FrostedGlass" ) );
	theGlassTestLook = HudGlass_chosenLook();
	theGlassTestFrost = HudGlass_frost();
	theGlassTestDark = HudGlass_darkLayer();
	if( scene == 191 )
	{
		HudGlass_chooseLook( GlassLook_fromName( "Grey" ) );
		HudGlass_setFrost( 80 );
	}
	if( scene == 192 || scene == 194 || scene == 195 )
	{
		HudGlass_setFrost( 100 );
		HudGlass_setDarkLayer( 100 );
	}
	if( scene == 194 || scene == 195 )
		GlassLook_setDarkInsetTest( scene == 194 ? 0.5f : 1.6f );
	Object *worker = NULL;
	if( scene != 193 )
	{
		Player *looked = editTestFollowPlayer();
		for( Object *obj = ( TheGameLogic && looked ) ? TheGameLogic->getFirstObject() : NULL; obj != NULL; obj = obj->getNextObject() )
		{
			if( obj->getControllingPlayer() == looked && obj->isKindOf( KINDOF_DOZER ) && obj->getDrawable() != NULL )
			{
				worker = obj;
				break;
			}
		}
	}
	if( TheControlBar != NULL )
		TheControlBar->testShowSelected( worker ? worker->getDrawable() : NULL );
	DEBUG_LOG(( "GLASS BAR TEST: scene %d: Frosted Glass on America's bar, look %d, frost %d%%, dark layer %d%%, %s shown selected\n",
							scene, HudGlass_chosenLook(), HudGlass_frost(), HudGlass_darkLayer(),
							worker ? worker->getTemplate()->getName().str() : "nothing" ));
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-05, the test build's unattended pictures) The General's Promotions window as an Edit Mode piece, in the
	* bar style that is up: 196 Edit Mode open, its main window carried a quarter of the screen to the left (at its own place it
	* stands over the window), the window up with its name and picked with a click on it, its own window beside it (Size; in
	* the glass Sound and Glass Colour); 197 the same, then the window dragged left and down by its middle (snapping as Snap
	* has it), its size typed to 120 and, in the glass, its glass colour's code typed #7A3CFF; 198 Edit Mode left with that kept
	* (unsaved) and the window put up out of Edit Mode as Edit Mode puts it up, so it shows where and how big it will open
	* (watching a replay nobody can open it with nothing selected); the next scene puts it away.  In memory only. */
//-------------------------------------------------------------------------------------------------
static Bool theEditTestMainCarried = FALSE;		///< 196-198 carried Edit Mode's main window aside: back for the next other scene
static void editTestPromotions( Int scene )
{
	auto colourName = []() -> AsciiString
	{
		AsciiString name( "none" );
		const Int rgb = HudGlass_colour( HUD_ELEMENT_PROMOTIONS );
		if( rgb >= 0 )
			name.format( "#%06X", rgb );
		return name;
	};
	if( scene == 198 )
	{
		if( theEditWindow != NULL )
		{
			editRequestClose( TRUE );
			editClose();
		}
		if( TheControlBar != NULL )
		{
			TheControlBar->showPurchaseScienceForEditMode( TRUE );
			TheControlBar->reportHudPieces();
		}
		IRegion2D at = editRect( 0, 0, 0, 0 );
		const Bool up = HudLayout_reported( HUD_ELEMENT_PROMOTIONS, &at );
		const HudPlacement place = HudLayout_get( HUD_ELEMENT_PROMOTIONS );
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene 198: out of Edit Mode, the General's Promotions window %s at %d,%d-%d,%d, size %.2f, "
								"moved %.4f,%.4f, glass colour %s\n", up ? "up" : "not up", at.lo.x, at.lo.y, at.hi.x, at.hi.y, place.scale, place.x,
								place.y, colourName().str() ));
		return;
	}
	if( theEditWindow == NULL )
		HudEditMode_open();
	if( theEditWindow == NULL || TheDisplay == NULL )
		return;
	HudTyping_cancel();
	theEditTutorial = -1;
	theEditConfirm = FALSE;
	theEditLayoutOpen = FALSE;
	theEditLogoMenuOpen = FALSE;
	theEditVoiceMenuFor = EDIT_VOICE_FOR_NONE;		// (G67)
	theEditStyleOpen = FALSE;
	theEditFontOpen = FALSE;
	theEditAspectOpen = FALSE;
	theEditSoundWinOpen = FALSE;
	theEditGlassWinOpen = FALSE;
	theEditPickSlot = -1;
	theEditSelected = -1;
	theEditPieceShift.x = theEditPieceShift.y = 0;
	theEditPieceWinFor = -1;
	theEditMainShift.x = -(Int)TheDisplay->getWidth() / 4;
	theEditMainShift.y = 0;
	if( TheControlBar != NULL )
	{
		if( TheControlBar->showPurchaseScienceForEditMode( TRUE ) )
			theEditWindow->winBringToTop();
		TheControlBar->reportHudPieces();
	}
	IRegion2D at = editRect( 0, 0, 0, 0 );
	if( HudLayout_reported( HUD_ELEMENT_PROMOTIONS, &at ) )
	{
		// picked with a click on its middle; 197 carries it on from there before letting go
		const Int fromX = ( at.lo.x + at.hi.x ) / 2, fromY = ( at.lo.y + at.hi.y ) / 2;
		editTestMouse( GWM_LEFT_DOWN, fromX, fromY );
		if( scene == 197 )
		{
			const Int byX = -(Int)TheDisplay->getWidth() / 8, byY = (Int)TheDisplay->getHeight() / 10;		// the size is unsigned
			for( Int step = 1; step <= 8; step++ )
				editTestMouse( GWM_LEFT_DRAG, fromX + byX * step / 8, fromY + byY * step / 8 );
			editTestMouse( GWM_LEFT_UP, fromX + byX, fromY + byY );
		}
		else
			editTestMouse( GWM_LEFT_UP, fromX, fromY );
		if( TheControlBar != NULL )
			TheControlBar->reportHudPieces();
	}
	EditLayout g;
	editMeasure( &g );
	if( scene == 197 && g.piece && theEditSelected == HUD_ELEMENT_PROMOTIONS )
	{
		editTestType( editSizeField( HUD_ELEMENT_PROMOTIONS ), g.sizeValue.x, g.sizeValue.y, "120", TRUE );
		if( g.glassColourRows )
			editTestType( editGlassColourCodeField( HUD_ELEMENT_PROMOTIONS ), ( g.glassColourCode.lo.x + g.glassColourCode.hi.x ) / 2,
										( g.glassColourCode.lo.y + g.glassColourCode.hi.y ) / 2, "#7A3CFF", TRUE );
		if( TheControlBar != NULL )
			TheControlBar->reportHudPieces();
		editMeasure( &g );
	}
	HudLayout_reported( HUD_ELEMENT_PROMOTIONS, &at );
	DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: the General's Promotions window at %d,%d-%d,%d; picked: %ls, its window %s, sound row %s, "
							"glass colour rows %s; size %.2f, glass colour %s\n", scene, at.lo.x, at.lo.y, at.hi.x, at.hi.y,
							theEditSelected >= 0 ? HudLayout_label( theEditSelected ) : u"nothing", g.piece ? "up" : "not up",
							g.piece && g.pieceSoundRow ? "shown" : "not shown", g.piece && g.glassColourRows ? "shown" : "not shown",
							HudLayout_get( HUD_ELEMENT_PROMOTIONS ).scale, colourName().str() ));
}

void HudEditMode_testScene( Int scene )
{
	DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d\n", scene ));
	theEditTesting = TRUE;
	// (2026-12-05) 190-193 change the glass's look, frost and dark layer in memory; every scene starts from his own.
	// (G10c) 166 the frost's and the dark layer's edges the same
	glassTestRestore();
	if( scene >= 190 && scene <= 195 )
	{
		ReplayControl_testScene( 0 );
		glassBarTestScene( scene );
		return;
	}
	// the alarms' previews held lit for the pictures of 75-77, which would otherwise catch them dark half the time;
	// 77 shows them out of Edit Mode on America's bar in the player's own bar style, in the colours 75 and 76 left them
	HudAlarm_testHoldLit( scene >= 75 && scene <= 77 );
	// (2026-12-05) 180-189 hold the glass replay bar's look for the pictures (replayBarTestScene); every other scene
	// lets the bar follow the pointer again
	ReplayControl_testScene( scene >= 180 && scene <= 189 ? scene : 0 );
	// (2026-12-05) 196-198 the General's Promotions window (editTestPromotions); the window 198 left up out of Edit Mode
	// goes with the next scene, and Edit Mode's main window, carried aside for them, is back at its place for any other
	if( scene != 198 && theEditWindow == NULL && TheControlBar != NULL )
		TheControlBar->showPurchaseScienceForEditMode( FALSE );
	if( scene >= 196 && scene <= 198 )
	{
		theEditTestMainCarried = TRUE;
		editTestPromotions( scene );
		return;
	}
	if( theEditTestMainCarried )
	{
		theEditTestMainCarried = FALSE;
		theEditMainShift.x = theEditMainShift.y = 0;
	}
	// (2026-12-04 G4) 170-177 the Escape menu (quitMenuTestScene); every other scene puts away the one they left up
	if( scene >= 170 && scene <= 177 )
	{
		quitMenuTestScene( scene );
		return;
	}
	if( theQuitTestLook )
	{
		theQuitTestLook = FALSE;
		theQuitTestHot = NULL;
		if( isVisible )
			ToggleQuitMenu();
	}
	if( scene >= 180 && scene <= 189 )
	{
		replayBarTestScene( scene );
		return;
	}
	// (hud3, 2026-12-03) the slide buttons and the Talking Head window, for the pictures.  Out of Edit Mode, nothing
	// saved, each scene from all up: 100 ControlBar Pro on America's bar, the Talking Head window out with Granger's film;
	// 101 its selection bar, 102 its command bar, 103 its minimap all the way down on their own buttons (103's button
	// blinking as on the attack alarm); 104 all three at 80% on their own buttons; 105 down on the big button (each to its
	// own line); 106 the Talking Head window parked; 107 China's and 108 GLA's bars in ControlBar Pro; 109-111 the
	// Competitive Edition on America's, China's and GLA's; 112 Classic on America's (its triangles kept); 113 the selection
	// bar's own window, as a right-click opens it, its slide held at 80% as if dragged (the bar shown there live); 117 the
	// theme colour on Purple and the command bar's button in its own orange.  In Edit Mode: 114 the Minimap's window
	// (its Slide Button rows, its button in its own purple) and every button boxed with its name; 115 the selection bar's
	// button clicked in Edit Mode, its own window up; 116 the Talking Head window's window.  (hud3b) 119 the Talking Head
	// button's own little window, as a right-click opens it; 118 the in-game Options menu on Interface, its HUD group's
	// "Talking Head Pop-Ups" box.  (hud3d) 120 the selection bar all the way down, its button's arrow lit as on the
	// promotion alarm (103's is the minimap's, on the attack alarm).  (classic1, 2026-12-03: Classic gets the
	// small square buttons too) 112 now shows Classic's buttons where the player's own HudLayout.ini puts them along their
	// edges; 123-125 Classic on America's, China's and GLA's bars, each button at its own place; 126 America's with all three
	// bars down on their own buttons (the arrows up), the minimap's arrow lit as on the attack alarm; 127 China's the same,
	// the selection bar's arrow lit as on the promotion alarm.  In Edit Mode: 128 Classic on America's bar, each button
	// dragged past the left end of its edge (the Talking Head's up); 129 the Minimap's window, its Slide Button rows.
	// (classic2: the live preview while a slide is dragged) Classic on America's bar, a bar's own window
	// open as a right-click opens it, its slide held as if dragged, the bar shown there live: 130-133 the selection bar
	// at 100, 90, 80 and 50%; 134 the command bar at 80%; 135 the minimap at 80%
	if( ( scene >= 100 && scene <= 113 ) || scene == 117 || scene == 119 || scene == 120 || ( scene >= 123 && scene <= 127 )
			|| ( scene >= 130 && scene <= 135 ) )
	{
		if( theEditWindow != NULL )
		{
			editRequestClose( TRUE );
			editClose();
		}
		static const char *const testSides[] = { "America8x6", "China8x6", "GLA8x6" };
		const char *style = "ControlBarPro";
		Int side = 0;
		if( scene == 107 ) side = 1;
		if( scene == 108 ) side = 2;
		if( scene >= 109 && scene <= 111 ) { style = "CompetitiveEdition"; side = scene - 109; }
		if( scene == 112 ) style = "Classic";
		if( scene >= 123 && scene <= 127 )
		{
			style = "Classic";
			side = ( scene == 124 || scene == 127 ) ? 1 : ( scene == 125 ? 2 : 0 );
		}
		if( scene >= 130 && scene <= 135 )
			style = "Classic";
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		HudSlideWindow_close();
		HudDrop_setPreview( -1, -1 );
		HudSlideButton_testBlink( -1 );
		if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
			TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
		HudDrop_raiseAll();
		if( manager != NULL )
			manager->setControlBarScheme( AsciiString( testSides[ side ] ) );
		HudStyle_choose( editTestStyleNamed( style ) );
		if( ( scene >= 123 && scene <= 127 ) || ( scene >= 130 && scene <= 135 ) )
			for( Int b = 0; b < 4; b++ )
				HudSlideButton_setAlong( b, -1 );		// each at its own place, in memory only (112 keeps the player's)
		if( TheControlBar != NULL )
			TheControlBar->testShowSelected( NULL );
		HudTalkingHead_setOn( TRUE );
		// the Talking Head window out with a film in it, but parked in 106 and 101-105 (the bars' own pictures)
		const Bool headOut = !( scene >= 101 && scene <= 106 ) && scene != 113 && scene != 120 && scene != 126 && scene != 127
			&& !( scene >= 130 && scene <= 135 );
		if( TheInGameUI != NULL )
		{
			TheInGameUI->stopMovie();
			if( headOut )
				TheInGameUI->playMovie( AsciiString( side == 1 ? "PortraitTankGenLeft" : "PortraitAirGenLeft" ) );
		}
		HudTalkingHead_testSet( headOut );
		for( Int p = 0; p < 3; p++ )
			HudDrop_setPercent( p, scene == 104 ? 80 : 100 );
		HudDrop_setPercent( HUD_DROP_ALL, 100 );
		HudDrop_setPercent( HUD_DROP_TALKING_HEAD_WINDOW, 100 );		// (2026-12-05) parked all the way, as these pictures had it
		if( scene == 101 || scene == 104 || scene == 120 || scene == 126 || scene == 127 )
			HudDrop_toggle( 2 );
		if( scene == 102 || scene == 104 || scene == 126 || scene == 127 )
			HudDrop_toggle( 1 );
		if( scene == 103 || scene == 104 || scene == 126 || scene == 127 )
			HudDrop_toggle( 0 );
		if( scene == 103 || scene == 126 )
			HudSlideButton_testBlink( 0 );
		if( scene == 120 || scene == 127 )
			HudSlideButton_testBlink( 2 );
		if( scene == 105 && TheControlBar != NULL )
			TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_LOW );
		if( scene == 113 )
		{
			// as the right-click opens it, its slide being dragged to 80%: the bar there live
			HudDrop_setPercent( 2, 80 );
			HudSlideWindow_open( 2 );
			theSlideWinDrag = SLIDEWIN_TRACK;
			HudDrop_setPreview( 2, 80 );
		}
		if( scene >= 130 && scene <= 135 )
		{
			// (classic2) the same on Classic: the bar's slide held at its percent as if dragged, the bar there live
			static const Int testBar[ 6 ] = { 2, 2, 2, 2, 1, 0 };
			static const Int testPercent[ 6 ] = { 100, 90, 80, 50, 80, 80 };
			const Int bar = testBar[ scene - 130 ], percent = testPercent[ scene - 130 ];
			HudDrop_setPercent( bar, percent );
			HudSlideWindow_open( bar );
			theSlideWinDrag = SLIDEWIN_TRACK;
			HudDrop_setPreview( bar, percent );
		}
		if( scene == 117 )
		{
			// in memory only: the theme on Purple, the command bar's button in its own orange (hue 28)
			while( HudColor_profile() == 0 || HudColor_choice( HUD_COLOR_THEME ) != 7 )
			{
				if( HudColor_profile() == 0 )
					HudColor_stepProfile();
				else
					HudColor_step( HUD_COLOR_THEME );
			}
			HudSlideButton_set( 1, 28, 0.5f );
		}
		if( scene == 119 )
			HudSlideWindow_open( HUD_SLIDE_TALKING_HEAD );		// as a right-click on its button opens it
		IRegion2D at[ 4 ];
		Bool shown[ 4 ];
		for( Int b = 0; b < 4; b++ )
		{
			at[ b ].lo.x = at[ b ].lo.y = at[ b ].hi.x = at[ b ].hi.y = 0;
			shown[ b ] = HudSlideButton_rect( b, &at[ b ] );
		}
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: %s on %s; down: minimap %d, command bar %d, selection bar %d, big button %d; talking head %s; "
								"buttons (last frame) minimap %d,%d-%d,%d command %d,%d-%d,%d selection %d,%d-%d,%d head %d,%d-%d,%d\n", scene, style,
								manager ? manager->getCurrentSide().str() : "nobody", HudDrop_isDown( 0 ), HudDrop_isDown( 1 ), HudDrop_isDown( 2 ),
								TheControlBar && TheControlBar->getControlBarStage() == CONTROL_BAR_STAGE_LOW, headOut ? "out" : "parked",
								at[ 0 ].lo.x, at[ 0 ].lo.y, at[ 0 ].hi.x, at[ 0 ].hi.y, at[ 1 ].lo.x, at[ 1 ].lo.y, at[ 1 ].hi.x, at[ 1 ].hi.y,
								at[ 2 ].lo.x, at[ 2 ].lo.y, at[ 2 ].hi.x, at[ 2 ].hi.y, at[ 3 ].lo.x, at[ 3 ].lo.y, at[ 3 ].hi.x, at[ 3 ].hi.y ));
		return;
	}
	if( scene >= 114 && scene <= 116 )
	{
		HudSlideWindow_close();
		HudDrop_setPreview( -1, -1 );
		HudSlideButton_testBlink( -1 );
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		if( theEditWindow == NULL )
		{
			if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
				TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
			if( manager != NULL )
				manager->setControlBarScheme( AsciiString( "America8x6" ) );
			HudStyle_choose( editTestStyleNamed( "ControlBarPro" ) );
			HudTalkingHead_setOn( TRUE );
			HudEditMode_open();
		}
		if( theEditWindow == NULL )
			return;
		theEditTutorial = -1;
		theEditConfirm = FALSE;
		theEditLayoutOpen = FALSE;
		theEditPieceShift.x = theEditPieceShift.y = 0;
		theEditPieceWinFor = -1;
		if( scene == 114 )
		{
			theEditSelected = HUD_ELEMENT_MINIMAP;
			HudSlideButton_set( 0, 282, 0.5f );		// its own purple, in memory only
		}
		else if( scene == 115 )
		{
			theEditSelected = -1;
			HudSlideButton_setFollowsTheme( 0, TRUE );		// 114's purple put back (in memory): only the click is shown
			IRegion2D r;
			if( HudSlideButton_rect( 2, &r ) )
			{
				editTestMouse( GWM_LEFT_DOWN, ( r.lo.x + r.hi.x ) / 2, ( r.lo.y + r.hi.y ) / 2 );
				editTestMouse( GWM_LEFT_UP, ( r.lo.x + r.hi.x ) / 2, ( r.lo.y + r.hi.y ) / 2 );
			}
		}
		else
		{
			// picked once it is on the screen: the window slides out for Edit Mode a frame after it opens, and a piece
			// picked before it is drawn is let go (hud3b: 116's first picture had no window)
			theEditSelected = -1;
			theEditTestPickWhenShown = HUD_ELEMENT_TALKING_HEAD;
		}
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: Edit Mode, picked %d, the small window %s\n", scene, theEditSelected,
								HudSlideWindow_isOpen() ? "up" : "not up" ));
		return;
	}
	if( scene == 121 )
	{
		// (hud3e) Edit Mode, each small button dragged past an end of its edge (the minimap's and the command bar's to the
		// left, the selection bar's to the right, the Talking Head's up): each stops at the end.  In memory only
		HudSlideWindow_close();
		if( theEditWindow == NULL )
		{
			if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
				TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
			ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
			if( manager != NULL )
				manager->setControlBarScheme( AsciiString( "America8x6" ) );
			HudStyle_choose( editTestStyleNamed( "ControlBarPro" ) );
			HudTalkingHead_setOn( TRUE );
			HudEditMode_open();
		}
		if( theEditWindow == NULL )
			return;
		theEditTutorial = -1;
		theEditConfirm = FALSE;
		theEditSelected = -1;
		if( TheControlBar != NULL )
			TheControlBar->updatePieceDropButtons();
		static const Int targetX[ 4 ] = { -400, -2000, 9000, 0 };
		static const Int targetY[ 4 ] = { 0, 0, 0, -2000 };
		for( Int b = 0; b < 4; b++ )
		{
			IRegion2D r;
			if( !HudSlideButton_rect( b, &r ) )
				continue;
			const Int mx = ( r.lo.x + r.hi.x ) / 2, my = ( r.lo.y + r.hi.y ) / 2;
			editTestMouse( GWM_LEFT_DOWN, mx, my );
			editTestMouse( GWM_LEFT_DRAG, b == 3 ? mx : mx + ( targetX[ b ] < 0 ? -20 : 20 ), b == 3 ? my - 20 : my );
			editTestMouse( GWM_LEFT_DRAG, b == 3 ? mx : MAX( 0, mx + targetX[ b ] ), b == 3 ? MAX( 0, my + targetY[ b ] ) : my );
			editTestMouse( GWM_LEFT_UP, b == 3 ? mx : MAX( 0, mx + targetX[ b ] ), b == 3 ? MAX( 0, my + targetY[ b ] ) : my );
			IRegion2D now;
			HudSlideButton_rect( b, &now );
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene 121: the %ls button dragged from %d,%d to %d,%d (its window %s)\n", HudSlideButton_name( b ),
									r.lo.x, r.lo.y, now.lo.x, now.lo.y, HudSlideWindow_isOpen() ? "up" : "not up" ));
		}
		return;
	}
	if( scene == 122 )
	{
		// (hud3e) out of Edit Mode, the buttons where 121 left them (kept in memory, nothing saved)
		if( theEditWindow != NULL )
		{
			editRequestClose( TRUE );
			editClose();
		}
		HudSlideWindow_close();
		HudTalkingHead_testSet( TRUE );
		if( TheControlBar != NULL )
			TheControlBar->updatePieceDropButtons();
		for( Int b = 0; b < 4; b++ )
		{
			IRegion2D r;
			if( HudSlideButton_rect( b, &r ) )
				DEBUG_LOG(( "HUD EDIT MODE TEST: scene 122: the %ls button at %d,%d-%d,%d\n", HudSlideButton_name( b ), r.lo.x, r.lo.y, r.hi.x, r.hi.y ));
		}
		return;
	}
	if( scene == 128 )
	{
		// (classic1) Edit Mode on Classic's America bar, each small button dragged from its own place past the left end of its
		// edge (the Talking Head's up its window's side): each stops at the end.  In memory only
		HudSlideWindow_close();
		HudDrop_setPreview( -1, -1 );
		HudSlideButton_testBlink( -1 );
		if( theEditWindow == NULL )
		{
			if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
				TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
			HudDrop_raiseAll();
			ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
			if( manager != NULL )
				manager->setControlBarScheme( AsciiString( "America8x6" ) );
			HudStyle_choose( editTestStyleNamed( "Classic" ) );
			HudTalkingHead_setOn( TRUE );
			HudEditMode_open();
		}
		if( theEditWindow == NULL )
			return;
		theEditTutorial = -1;
		theEditConfirm = FALSE;
		theEditSelected = -1;
		for( Int b = 0; b < 4; b++ )
			HudSlideButton_setAlong( b, -1 );
		if( TheControlBar != NULL )
			TheControlBar->updatePieceDropButtons();
		for( Int b = 0; b < 4; b++ )
		{
			IRegion2D r;
			if( !HudSlideButton_rect( b, &r ) )
				continue;
			const Int mx = ( r.lo.x + r.hi.x ) / 2, my = ( r.lo.y + r.hi.y ) / 2;
			const Int tx = b == 3 ? mx : MAX( 0, mx - 2000 ), ty = b == 3 ? MAX( 0, my - 2000 ) : my;
			editTestMouse( GWM_LEFT_DOWN, mx, my );
			editTestMouse( GWM_LEFT_DRAG, b == 3 ? mx : mx - 20, b == 3 ? my - 20 : my );
			editTestMouse( GWM_LEFT_DRAG, tx, ty );
			editTestMouse( GWM_LEFT_UP, tx, ty );
			IRegion2D now;
			HudSlideButton_rect( b, &now );
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene 128: the %ls button dragged from %d,%d to %d,%d (its window %s)\n", HudSlideButton_name( b ),
									r.lo.x, r.lo.y, now.lo.x, now.lo.y, HudSlideWindow_isOpen() ? "up" : "not up" ));
		}
		return;
	}
	if( scene == 129 )
	{
		// (classic1) still in Edit Mode on Classic's America bar: the buttons back at their own places (in memory), the
		// Minimap's window up with its Slide Button rows (the button in the art's own colours)
		HudSlideWindow_close();
		if( theEditWindow == NULL )
			return;
		for( Int b = 0; b < 4; b++ )
			HudSlideButton_setAlong( b, -1 );
		theEditTutorial = -1;
		theEditConfirm = FALSE;
		theEditLayoutOpen = FALSE;
		theEditPieceShift.x = theEditPieceShift.y = 0;
		theEditPieceWinFor = -1;
		theEditSelected = HUD_ELEMENT_MINIMAP;
		if( TheControlBar != NULL )
			TheControlBar->updatePieceDropButtons();
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene 129: Edit Mode on Classic, the Minimap's window, its Slide Button rows %s\n",
								HudSlideButton_isSquare( 0 ) ? "shown" : "not shown" ));
		return;
	}
	if( scene == 118 )
	{
		// the in-game Options menu as its button opens it, turned to Interface as its tab does
		if( theEditWindow != NULL )
		{
			editRequestClose( TRUE );
			editClose();
		}
		HudSlideWindow_close();
		WindowLayout *optLayout = TheShell ? TheShell->getOptionsLayout( TRUE ) : NULL;
		GameWindow *tab = NULL;
		if( optLayout != NULL )
		{
			optLayout->runInit();
			optLayout->hide( FALSE );
			optLayout->bringForward();
			tab = TheWindowManager->winGetWindowFromId( optLayout->getFirstWindow(),
				TheNameKeyGenerator->nameToKey( AsciiString( "OptionsMenu.wnd:TabInterface" ) ) );
			if( tab != NULL )
				TheWindowManager->winSendSystemMsg( optLayout->getFirstWindow(), GBM_SELECTED, (WindowMsgData)tab, 0 );
		}
		GameWindow *box = TheWindowManager->winGetWindowFromId( NULL,
			TheNameKeyGenerator->nameToKey( AsciiString( "OptionsMenu.wnd:CheckTalkingHeadPopups" ) ) );
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene 118: the Options menu %s, %s, its Talking Head Pop-Ups box %s\n", optLayout ? "up" : "not up",
								tab ? "on Interface" : "no Interface tab", box ? "there" : "missing" ));
		return;
	}
	if( scene == 77 )
	{
		// Edit Mode put away now, keeping 75's and 76's colours (in memory only), so the previews set below stay on
		if( theEditWindow != NULL )
		{
			editRequestClose( TRUE );
			editClose();
		}
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
			TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
		HudDrop_raiseAll();
		if( manager != NULL )
			manager->setControlBarScheme( AsciiString( "America8x6" ) );
		HudAlarm_setPreview( HUD_ALARM_ATTACK, TRUE );
		HudAlarm_setPreview( HUD_ALARM_PROMOTION, TRUE );
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene 77: the alarms lit on the bar: attack %s (hue %d), promotion %s (hue %d), %s\n",
								HudAlarm_isOwn( HUD_ALARM_ATTACK ) ? "own" : "picked", HudAlarm_hue( HUD_ALARM_ATTACK ),
								HudAlarm_isOwn( HUD_ALARM_PROMOTION ) ? "own" : "picked", HudAlarm_hue( HUD_ALARM_PROMOTION ),
								HudAlarm_linked() ? "linked" : "apart" ));
		return;
	}
	if( scene != 33 )
		theEditTestHover.x = theEditTestHover.y = -1;
	// (2026-12-02) pictures of every bar, to be looked at outside the game: each bar style on each side, out of
	// Edit Mode, all three pieces up - 80-88 with nothing picked, 89-97 with the followed player's dozer shown picked
	// (portrait, upgrade cells, build buttons).  Classic, ControlBar Pro, the Competitive Edition, each on America's,
	// China's and GLA's bar.  Nothing is saved
	if( scene >= 80 && scene <= 97 )
	{
		if( theEditWindow != NULL )
			editRequestClose( TRUE );
		static const char *const pictureStyles[] = { "Classic", "ControlBarPro", "CompetitiveEdition" };
		static const char *const pictureSides[] = { "America8x6", "China8x6", "GLA8x6" };
		const Int index = ( scene - 80 ) % 9;
		const Bool withUnit = scene >= 89;
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
			TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
		HudDrop_raiseAll();
		if( manager != NULL )
			manager->setControlBarScheme( AsciiString( pictureSides[ index % 3 ] ) );
		HudStyle_choose( editTestStyleNamed( pictureStyles[ index / 3 ] ) );
		Object *worker = NULL;
		if( withUnit )
		{
			Player *looked = editTestFollowPlayer();
			for( Object *obj = ( TheGameLogic && looked ) ? TheGameLogic->getFirstObject() : NULL; obj != NULL; obj = obj->getNextObject() )
			{
				if( obj->getControllingPlayer() == looked && obj->isKindOf( KINDOF_DOZER ) && obj->getDrawable() != NULL )
				{
					worker = obj;
					break;
				}
			}
		}
		if( TheControlBar != NULL )
			TheControlBar->testShowSelected( worker ? worker->getDrawable() : NULL );
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: the bar of %s in %s, all pieces up, %s\n", scene,
								manager ? manager->getCurrentSide().str() : "nobody", pictureStyles[ index / 3 ],
								worker ? worker->getTemplate()->getName().str() : "nothing picked" ));
		return;
	}
	// (2026-12-01) the bar styles as played, out of Edit Mode: a replay only ever shows the observer's
	// bar, so these put up a side's own (America's, China's, GLA's) and dress it - 20 ControlBar Pro, 21 the
	// Competitive Edition, 22-24 Classic on each side's plates, 25
	// Reforged's own.  A bar style put on keeps the pieces where the player
	// has them: 19 first moves and sizes the bar's three pieces as a player
	// might - the minimap up and smaller, the command bar up a little and bigger, the selection bar in towards
	// the middle and smaller - on America's bar in Reforged's own style; the scenes after it dress that same
	// layout.  Nothing is saved
	// money per minute: 34 the Command Bar's window with "Money Per Minute" ticked through its own
	// click; 35-39 out of Edit Mode on America's bar in Reforged, ControlBar Pro, the Competitive Edition and
	// Classic, and on China's in Reforged - the observer has no purse in a replay, so the scenes follow the
	// replay's first player there (TheControlBar's observer look-at), whose money the tab then shows.
	// 40-45 the other sides' bars: Classic on China's and GLA's, ControlBar Pro and the Competitive Edition on
	// China's and GLA's
	// the selection bar with a unit selected, in each bar style: the followed player's dozer or
	// worker shown as if he had it selected, portrait, upgrade cells and command buttons - 46 Classic, 47
	// ControlBar Pro, 48 the Competitive Edition, on America's bar; 49 Classic on China's, 50 on GLA's; 51
	// ControlBar Pro on China's, 52 on GLA's; 53 the Competitive Edition on China's, 54 on GLA's (Reforged's
	// own is hidden now).  Every other scene lets the bar show what is really selected
	if( ( scene < 46 || scene > 54 ) && TheControlBar != NULL )
		TheControlBar->testShowSelected( NULL );
	// the pieces' own slide-down buttons, out of Edit Mode: 55 ControlBar Pro on America's bar,
	// all up; 56 its command bar down on its own button; 57 its minimap and selection bar down; 58 China's and
	// 59 GLA's bars in ControlBar Pro, all up; 60 the Competitive Edition and 61 Classic on America's, all up;
	// 62 Classic on China's with the selection bar down; 63 ControlBar Pro on America's down on the big
	// button.  64 (in Edit Mode) the Selection Bar's window with its two slides
	// the Talking Head / Scenario Window, out of Edit Mode: 65 ControlBar Pro on America's bar, empty;
	// 66 the same with General Granger's portrait film playing in it; 67 the Competitive Edition and 68 Classic on
	// America's with it; 69 ControlBar Pro on China's with General Kwai's; 70 ControlBar Pro on America's, slid down
	// the Challenge timers, out of Edit Mode: 72 the replay's computer players' next mechanics, as a
	// Challenge shows its followed base's, on ControlBar Pro on America's bar (a skirmish replay is no Challenge, so
	// the test build asks for them)
	ChallengeTimers_forShow( scene == 72 || scene == 74 );
	// the colours out of Edit Mode: 74 ControlBar Pro on America's bar with the theme colour Purple
	// and the alerts Cyan (the triangles purple, a blinking Challenge timer cyan); nothing is saved
	if( scene == 74 )
	{
		if( theEditWindow != NULL )
			editRequestClose( TRUE );
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
			TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
		HudDrop_raiseAll();
		if( manager != NULL )
			manager->setControlBarScheme( AsciiString( "America8x6" ) );
		HudStyle_choose( editTestStyleNamed( "ControlBarPro" ) );
		for( Int i = 0; i < 16 && UnicodeString( HudColor_name( HUD_COLOR_THEME, HudColor_choice( HUD_COLOR_THEME ) ) ).compare( u"Purple" ) != 0; i++ )
			HudColor_step( HUD_COLOR_THEME );
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene 74: %ls, theme %ls\n", HudColor_profileName( HudColor_profile() ),
								HudColor_name( HUD_COLOR_THEME, HudColor_choice( HUD_COLOR_THEME ) ) ));
		return;
	}
	if( scene == 72 )
	{
		if( theEditWindow != NULL )
			editRequestClose( TRUE );
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
			TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
		HudDrop_raiseAll();
		if( manager != NULL )
			manager->setControlBarScheme( AsciiString( "America8x6" ) );
		HudStyle_choose( editTestStyleNamed( "ControlBarPro" ) );
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene 72: the Challenge timers shown for the replay's computer players\n" ));
		return;
	}
	if( scene >= 65 && scene <= 70 )
	{
		if( theEditWindow != NULL )
			editRequestClose( TRUE );
		static const char *const headSchemes[] = { "America8x6", "America8x6", "America8x6", "America8x6", "China8x6", "America8x6" };
		static const char *const headStyles[] = { "ControlBarPro", "ControlBarPro", "CompetitiveEdition", "Classic", "ControlBarPro", "ControlBarPro" };
		static const char *const headFilms[] = { "", "PortraitAirGenLeft", "PortraitAirGenLeft", "PortraitAirGenLeft", "PortraitTankGenLeft", "" };
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
			TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
		HudDrop_raiseAll();
		HudTalkingHead_setOn( TRUE );
		if( HudTalkingHead_isDown() != ( scene == 70 ) )
			HudTalkingHead_toggleDown();
		if( manager != NULL )
			manager->setControlBarScheme( AsciiString( headSchemes[ scene - 65 ] ) );
		HudStyle_choose( editTestStyleNamed( headStyles[ scene - 65 ] ) );
		if( TheInGameUI != NULL )
		{
			TheInGameUI->stopMovie();
			if( headFilms[ scene - 65 ][ 0 ] )
				TheInGameUI->playMovie( AsciiString( headFilms[ scene - 65 ] ) );
		}
		IRegion2D outer, inner;
		outer.lo.x = outer.lo.y = outer.hi.x = outer.hi.y = 0;
		inner = outer;
		const Bool up = HudTalkingHead_rect( &outer, &inner );
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: talking head window in %s on %s, %s at %d,%d-%d,%d (screen %d,%d-%d,%d), film '%s'\n", scene,
								headStyles[ scene - 65 ], manager ? manager->getCurrentSide().str() : "nobody", up ? ( HudTalkingHead_isDown() ? "down" : "up" ) : "not up",
								outer.lo.x, outer.lo.y, outer.hi.x, outer.hi.y, inner.lo.x, inner.lo.y, inner.hi.x, inner.hi.y, headFilms[ scene - 65 ] ));
		return;
	}
	if( scene >= 55 && scene <= 63 )
	{
		if( theEditWindow != NULL )
			editRequestClose( TRUE );
		static const char *const dropSchemes[] = { "America8x6", "America8x6", "America8x6", "China8x6", "GLA8x6",
			"America8x6", "America8x6", "China8x6", "America8x6" };
		static const char *const dropStyles[] = { "ControlBarPro", "ControlBarPro", "ControlBarPro", "ControlBarPro", "ControlBarPro",
			"CompetitiveEdition", "Classic", "Classic", "ControlBarPro" };
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
			TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
		HudDrop_raiseAll();
		if( manager != NULL )
			manager->setControlBarScheme( AsciiString( dropSchemes[ scene - 55 ] ) );
		HudStyle_choose( editTestStyleNamed( dropStyles[ scene - 55 ] ) );
		if( scene == 56 )
			HudDrop_toggle( 1 );
		if( scene == 57 )
		{
			HudDrop_toggle( 0 );
			HudDrop_toggle( 2 );
		}
		if( scene == 62 )
			HudDrop_toggle( 2 );
		if( scene == 63 && TheControlBar != NULL )
			TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_LOW );
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: the bar of %s in %s, down: minimap %d, command bar %d, selection bar %d, big button %d\n", scene,
								manager ? manager->getCurrentSide().str() : "nobody", dropStyles[ scene - 55 ],
								HudDrop_isDown( 0 ), HudDrop_isDown( 1 ), HudDrop_isDown( 2 ),
								TheControlBar && TheControlBar->getControlBarStage() == CONTROL_BAR_STAGE_LOW ));
		return;
	}
	if( scene >= 46 && scene <= 54 )
	{
		if( theEditWindow != NULL )
			editRequestClose( TRUE );
		static const char *const selSchemes[] = { "America8x6", "America8x6", "America8x6", "China8x6", "GLA8x6",
			"China8x6", "GLA8x6", "China8x6", "GLA8x6" };
		static const char *const selStyles[] = { "Classic", "ControlBarPro", "CompetitiveEdition", "Classic", "Classic",
			"ControlBarPro", "ControlBarPro", "CompetitiveEdition", "CompetitiveEdition" };
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		if( manager != NULL )
			manager->setControlBarScheme( AsciiString( selSchemes[ scene - 46 ] ) );
		HudStyle_choose( editTestStyleNamed( selStyles[ scene - 46 ] ) );
		Player *looked = editTestFollowPlayer();
		Object *worker = NULL;
		for( Object *obj = ( TheGameLogic && looked ) ? TheGameLogic->getFirstObject() : NULL; obj != NULL; obj = obj->getNextObject() )
		{
			if( obj->getControllingPlayer() == looked && obj->isKindOf( KINDOF_DOZER ) && obj->getDrawable() != NULL )
			{
				worker = obj;
				break;
			}
		}
		if( TheControlBar != NULL )
			TheControlBar->testShowSelected( worker ? worker->getDrawable() : NULL );
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: the bar of %s in %s, %s shown selected\n", scene,
								manager ? manager->getCurrentSide().str() : "nobody", selStyles[ scene - 46 ][ 0 ] ? selStyles[ scene - 46 ] : "the base bar",
								worker ? worker->getTemplate()->getName().str() : "no worker" ));
		return;
	}
	if( scene >= 35 && scene <= 45 )
	{
		if( theEditWindow != NULL )
			editRequestClose( TRUE );
		HudLayout_setMoneyPerMinute( TRUE );
		static const char *const moneySchemes[] = { "America8x6", "America8x6", "America8x6", "America8x6", "China8x6",
			"China8x6", "GLA8x6", "China8x6", "GLA8x6", "China8x6", "GLA8x6" };
		static const char *const moneyStyles[] = { "", "ControlBarPro", "CompetitiveEdition", "Classic", "",
			"Classic", "Classic", "ControlBarPro", "ControlBarPro", "CompetitiveEdition", "CompetitiveEdition" };
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		if( manager != NULL )
			manager->setControlBarScheme( AsciiString( moneySchemes[ scene - 35 ] ) );
		HudStyle_choose( editTestStyleNamed( moneyStyles[ scene - 35 ] ) );
		Player *looked = editTestFollowPlayer();
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: money per minute on, the bar of %s in %s, looking at %ls: %d earned, %d this minute\n", scene,
								manager ? manager->getCurrentSide().str() : "nobody", moneyStyles[ scene - 35 ][ 0 ] ? moneyStyles[ scene - 35 ] : "the base bar",
								looked ? looked->getPlayerDisplayName().str() : u"nobody", looked ? looked->getScoreKeeper()->getTotalMoneyEarned() : -1,
								looked ? HudMoney_perMinute( looked ) : -1 ));
		return;
	}
	if( scene >= 19 && scene <= 29 )
	{
		if( theEditWindow != NULL )
			editRequestClose( TRUE );
		if( scene == 19 )
		{
			HudLayout_resetAll();
			HudPlacement place = HudLayout_get( HUD_ELEMENT_MINIMAP );
			place.y = -0.10f;
			place.scale = 0.85f;
			HudLayout_set( HUD_ELEMENT_MINIMAP, place );
			place = HudLayout_get( HUD_ELEMENT_COMMAND_BAR );
			place.y = -0.03f;
			place.scale = 1.1f;
			HudLayout_set( HUD_ELEMENT_COMMAND_BAR, place );
			place = HudLayout_get( HUD_ELEMENT_SELECTION_BAR );
			place.x = -0.10f;
			place.y = -0.06f;
			place.scale = 0.9f;
			HudLayout_set( HUD_ELEMENT_SELECTION_BAR, place );
		}
		// 26-29: ControlBar Pro and the Competitive Edition on China's and GLA's bars, for the logo's box
		static const char *const schemes[] = { "America8x6", "America8x6", "America8x6", "America8x6", "China8x6", "GLA8x6", "America8x6",
			"China8x6", "GLA8x6", "China8x6", "GLA8x6" };
		static const char *const styles[] = { "", "ControlBarPro", "CompetitiveEdition", "Classic", "Classic", "Classic", "",
			"ControlBarPro", "ControlBarPro", "CompetitiveEdition", "CompetitiveEdition" };
		ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
		if( manager != NULL )
			manager->setControlBarScheme( AsciiString( schemes[ scene - 19 ] ) );
		HudStyle_choose( editTestStyleNamed( styles[ scene - 19 ] ) );
		AsciiString name;
		name.translate( HudStyle_name( HudStyle_chosen() ) );
		for( Int e = HUD_ELEMENT_MINIMAP; e <= HUD_ELEMENT_SELECTION_BAR; e++ )
		{
			const HudPlacement place = HudLayout_get( e );
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: piece %d at %.3f,%.3f size %.2f\n", scene, e, place.x, place.y, place.scale ));
		}
		DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: the bar of %s wears %s\n", scene,
								manager ? manager->getCurrentSide().str() : "nobody", name.str() ));
		return;
	}
	if( scene != 4 && theEditWindow == NULL )
		HudEditMode_open();
	if( theEditWindow == NULL && scene != 4 )
		return;
	theEditTutorial = -1;
	theEditConfirm = FALSE;
	theEditLayoutOpen = FALSE;
	for( Int e = 0; e < HUD_ELEMENT_COUNT; e++ )
		theEditShowPiece[ e ] = scene >= 2;
	// the piece picked: the command bar when a side's bar is up, the minimap under the observer's
	IRegion2D box;
	const Int pick = HudLayout_reported( HUD_ELEMENT_COMMAND_BAR, &box ) && ( box.hi.x - box.lo.x ) > 0 ? HUD_ELEMENT_COMMAND_BAR : HUD_ELEMENT_MINIMAP;
	switch( scene )
	{
		case 1:
			theEditTutorial = 0;
			theEditSelected = -1;
			break;
		case 2:
			theEditSelected = pick;
			break;
		case 3:
		{
			theEditAdvanced = TRUE;
			theEditCollapsed = FALSE;
			theEditPieceShift.x = theEditPieceShift.y = 0;
			theEditPieceWinFor = -1;
			HudLayout_resetAll();		// what the scenes before it moved goes back first
			HudPlacement place;
			place = HudLayout_get( HUD_ELEMENT_MINIMAP );
			place.scale = 1.25f;
			place.y = -0.08f;
			HudLayout_set( HUD_ELEMENT_MINIMAP, place );
			place = HudLayout_get( HUD_ELEMENT_SELECTION_BAR );
			place.hideArt = TRUE;
			place.scale = 0.8f;
			HudLayout_set( HUD_ELEMENT_SELECTION_BAR, place );
			place = HudLayout_get( HUD_ELEMENT_COMMAND_BAR );
			place.y = -0.12f;
			place.scale = 0.9f;
			HudLayout_set( HUD_ELEMENT_COMMAND_BAR, place );
			place = HudLayout_get( HUD_ELEMENT_MATCH_TIMER );
			place.scale = 1.5f;
			place.y = 0.03f;
			HudLayout_set( HUD_ELEMENT_MATCH_TIMER, place );
			place = HudLayout_get( HUD_ELEMENT_DATE_TIME );
			place.scale = 1.3f;
			HudLayout_set( HUD_ELEMENT_DATE_TIME, place );
			theEditSelected = HUD_ELEMENT_MINIMAP;
			break;
		}
		case 4:
			// out of Edit Mode with the layout kept, unsaved: the HUD as it would play
			if( theEditWindow != NULL )
				editRequestClose( TRUE );
			break;
		case 5:
			theEditSelected = -1;
			theEditConfirm = TRUE;
			break;
		case 6:
		{
			// the piece taken by its middle and carried up and to the left in steps, as the mouse does it
			theEditSelected = -1;
			HudLayout_setSnap( TRUE );
			IRegion2D at;
			if( HudLayout_reported( pick, &at ) )
			{
				const Int fromX = ( at.lo.x + at.hi.x ) / 2, fromY = ( at.lo.y + at.hi.y ) / 2;
				const Int byX = -(Int)TheDisplay->getWidth() / 7, byY = -(Int)TheDisplay->getHeight() / 5;		// the size is unsigned
				editTestMouse( GWM_LEFT_DOWN, fromX, fromY );
				for( Int step = 1; step <= 8; step++ )
					editTestMouse( GWM_LEFT_DRAG, fromX + byX * step / 8, fromY + byY * step / 8 );
				DEBUG_LOG(( "HUD EDIT MODE TEST: piece %d taken at %d,%d and dragged by %d,%d; snapped %d,%d\n", theEditSelected,
										fromX, fromY, byX, byY, theEditSnappedX ? theEditSnapLineX : -1, theEditSnappedY ? theEditSnapLineY : -1 ));
			}
			break;
		}
		case 7:
			// let go where the drag left it
			editTestMouse( GWM_LEFT_UP, theEditGrabMouse.x, theEditGrabMouse.y );
			break;
		case 8:
		{
			IRegion2D at;
			if( HudLayout_reported( HUD_ELEMENT_MINIMAP, &at ) )
			{
				const Int cx = ( at.lo.x + at.hi.x ) / 2, cy = ( at.lo.y + at.hi.y ) / 2;
				editTestMouse( GWM_LEFT_DOWN, cx, cy );
				editTestMouse( GWM_LEFT_UP, cx, cy );
				for( Int notch = 0; notch < 10; notch++ )		// (2026-12-05) 1% a notch now: 90%, as the two 5% notches made
					editTestMouse( GWM_WHEEL_DOWN, cx, cy );
				EditLayout g;
				editMeasure( &g );
				if( g.piece && g.hideArtRow )
				{
					const Int bx = ( g.hideArt.lo.x + g.hideArt.hi.x ) / 2, by = ( g.hideArt.lo.y + g.hideArt.hi.y ) / 2;
					editTestMouse( GWM_LEFT_DOWN, bx, by );
					editTestMouse( GWM_LEFT_UP, bx, by );
				}
				DEBUG_LOG(( "HUD EDIT MODE TEST: picked %d, size %.2f, bar art hidden %d\n", theEditSelected,
										theEditSelected >= 0 ? HudLayout_get( theEditSelected ).scale : 0.0f,
										theEditSelected >= 0 ? (Int)HudLayout_get( theEditSelected ).hideArt : -1 ));
			}
			break;
		}
		case 10:
		case 11:
		{
			if( scene == 10 )
			{
				theEditSelected = HUD_ELEMENT_SELECTION_BAR;
				theEditPieceShift.x = theEditPieceShift.y = 0;
				theEditPieceWinFor = -1;
				theEditLogoMenuOpen = FALSE;
			}
			// a window opened in this same call has no pieces reported yet: report them now
			if( TheControlBar )
				TheControlBar->reportHudPieces();
			EditLayout g;
			editMeasure( &g );
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d, the Selection Bar's window %s, its logo row %s, the menu %s\n", scene,
									g.piece ? "up" : "not up", g.logoRow ? "there" : "not there", g.logoMenu ? "up" : "not up" ));
			if( scene == 10 && g.piece && g.logoRow )
			{
				const Int bx = ( g.logoButton.lo.x + g.logoButton.hi.x ) / 2, by = ( g.logoButton.lo.y + g.logoButton.hi.y ) / 2;
				editTestMouse( GWM_LEFT_DOWN, bx, by );
				editTestMouse( GWM_LEFT_UP, bx, by );
				static const char *const sides[] = { "America", "AmericaAirForceGeneral", "AmericaLaserGeneral", "AmericaSuperWeaponGeneral",
					"China", "ChinaTankGeneral", "ChinaInfantryGeneral", "ChinaNukeGeneral", "GLA", "GLAToxinGeneral",
					"GLAStealthGeneral", "GLADemolitionGeneral", "Boss", "Observer" };
				DEBUG_LOG(( "HUD EDIT MODE TEST: %d logos; the menu %s\n", HudLogo_count(), theEditLogoMenuOpen ? "opened" : "did not open" ));
				for( Int i = 0; i < HudLogo_count(); i++ )
				{
					AsciiString name;
					name.translate( HudLogo_name( i ) );
					DEBUG_LOG(( "HUD EDIT MODE TEST: logo %d '%s' %dx%d\n", i, name.str(), HudLogo_image( i ) ? HudLogo_image( i )->getImageWidth() : 0,
											HudLogo_image( i ) ? HudLogo_image( i )->getImageHeight() : 0 ));
				}
				(void)sides;
			}
			if( scene == 11 && g.logoMenu )
			{
				for( Int i = 0; i < g.logoItems; i++ )
				{
					AsciiString name;
					name.translate( HudLogo_name( i ) );
					if( name.compareNoCase( "China - Dragon" ) != 0 )
						continue;
					const Int ix = ( g.logoItem[ i ].lo.x + g.logoItem[ i ].hi.x ) / 2, iy = ( g.logoItem[ i ].lo.y + g.logoItem[ i ].hi.y ) / 2;
					editTestMouse( GWM_LEFT_DOWN, ix, iy );
					editTestMouse( GWM_LEFT_UP, ix, iy );
				}
				AsciiString chosen;
				if( HudLogo_chosen() >= 0 )
					chosen.translate( HudLogo_name( HudLogo_chosen() ) );
				DEBUG_LOG(( "HUD EDIT MODE TEST: logo picked: '%s', the menu %s\n", chosen.str(), theEditLogoMenuOpen ? "still up" : "closed" ));
			}
			break;
		}
		case 64:
		{
			// the Selection Bar picked: its "Slide Down" and "Big Button" slides, set through their own
			// arrows to 80% and 60% so the picture shows them away from the end
			if( TheControlBar != NULL && TheControlBar->getControlBarStage() != CONTROL_BAR_STAGE_DEFAULT )
				TheControlBar->switchControlBarStage( CONTROL_BAR_STAGE_DEFAULT );
			theEditSelected = HUD_ELEMENT_SELECTION_BAR;
			theEditPieceShift.x = theEditPieceShift.y = 0;
			theEditPieceWinFor = -1;
			if( TheControlBar )
				TheControlBar->reportHudPieces();
			EditLayout g;
			editMeasure( &g );
			if( g.piece && g.dropRow && g.dropAllRow )
			{
				// (2026-12-05) 1% a click now: as many clicks as it takes
				for( Int i = 0; i < HUD_DROP_MAX_PERCENT - HUD_DROP_MIN_PERCENT && HudDrop_percent( HUD_ELEMENT_SELECTION_BAR ) > 80; i++ )
				{
					const Int mx = ( g.dropLess.lo.x + g.dropLess.hi.x ) / 2, my = ( g.dropLess.lo.y + g.dropLess.hi.y ) / 2;
					editTestMouse( GWM_LEFT_DOWN, mx, my );
					editTestMouse( GWM_LEFT_UP, mx, my );
				}
				for( Int i = 0; i < HUD_DROP_MAX_PERCENT - HUD_DROP_MIN_PERCENT && HudDrop_percent( HUD_DROP_ALL ) > 60; i++ )
				{
					const Int mx = ( g.dropAllLess.lo.x + g.dropAllLess.hi.x ) / 2, my = ( g.dropAllLess.lo.y + g.dropAllLess.hi.y ) / 2;
					editTestMouse( GWM_LEFT_DOWN, mx, my );
					editTestMouse( GWM_LEFT_UP, mx, my );
				}
			}
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene 64: the Selection Bar's window %s, slide down %d%%, big button %d%%\n", g.piece ? "up" : "not up",
									HudDrop_percent( HUD_ELEMENT_SELECTION_BAR ), HudDrop_percent( HUD_DROP_ALL ) ));
			break;
		}
		case 75:
		case 76:
		{
			// the alarms' colours through their windows' own clicks: 75 the Minimap's Attack Alarm put on
			// blue (its colour slide clicked at 210 degrees); 76 the Selection Bar's Promotion Alarm put on green (120) and
			// then hooked to the Attack Alarm, which turns green too; each previewed on the bar while its window is up,
			// on America's bar in the player's own bar style (the observer's bar a replay shows has a blank lamp)
			ControlBarSchemeManager *manager = TheControlBar ? TheControlBar->getControlBarSchemeManager() : NULL;
			if( manager != NULL )
				manager->setControlBarScheme( AsciiString( "America8x6" ) );
			theEditSelected = scene == 75 ? HUD_ELEMENT_MINIMAP : HUD_ELEMENT_SELECTION_BAR;
			theEditPieceShift.x = theEditPieceShift.y = 0;
			theEditPieceWinFor = -1;
			if( TheControlBar )
				TheControlBar->reportHudPieces();
			EditLayout g;
			editMeasure( &g );
			if( g.piece && g.alarmRows )
			{
				const Real want = ( scene == 75 ? 210.0f : 120.0f ) / 359.0f;
				const Int mx = g.alarmHueTrack.lo.x + REAL_TO_INT_FLOOR( ( g.alarmHueTrack.hi.x - g.alarmHueTrack.lo.x ) * want + 0.5f );
				const Int my = ( g.alarmHueTrack.lo.y + g.alarmHueTrack.hi.y ) / 2;
				editTestMouse( GWM_LEFT_DOWN, mx, my );
				editTestMouse( GWM_LEFT_UP, mx, my );
				if( scene == 76 && !HudAlarm_linked() )
				{
					const Int lx = ( g.alarmLink.lo.x + g.alarmLink.hi.x ) / 2, ly = ( g.alarmLink.lo.y + g.alarmLink.hi.y ) / 2;
					editTestMouse( GWM_LEFT_DOWN, lx, ly );
					editTestMouse( GWM_LEFT_UP, lx, ly );
				}
			}
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: the %s window %s; attack alarm %s hue %d shade %.2f, promotion alarm %s hue %d shade %.2f, %s\n",
									scene, scene == 75 ? "Minimap's" : "Selection Bar's", g.piece ? "up" : "not up",
									HudAlarm_isOwn( HUD_ALARM_ATTACK ) ? "own" : "picked", HudAlarm_hue( HUD_ALARM_ATTACK ), HudAlarm_shade( HUD_ALARM_ATTACK ),
									HudAlarm_isOwn( HUD_ALARM_PROMOTION ) ? "own" : "picked", HudAlarm_hue( HUD_ALARM_PROMOTION ), HudAlarm_shade( HUD_ALARM_PROMOTION ),
									HudAlarm_linked() ? "linked" : "apart" ));
			break;
		}
		case 73:
		{
			// the main window's Colours row through its own clicks: the theme box until Purple (the first click
			// on Default starts Profile 1), the alerts box until Cyan
			theEditSelected = -1;
			EditLayout g;
			editMeasure( &g );
			for( Int i = 0; i < 16 && UnicodeString( HudColor_name( HUD_COLOR_THEME, HudColor_choice( HUD_COLOR_THEME ) ) ).compare( u"Purple" ) != 0; i++ )
			{
				const Int mx = ( g.colorTheme.lo.x + g.colorTheme.hi.x ) / 2, my = ( g.colorTheme.lo.y + g.colorTheme.hi.y ) / 2;
				editTestMouse( GWM_LEFT_DOWN, mx, my );
				editTestMouse( GWM_LEFT_UP, mx, my );
			}
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene 73: %ls, theme %ls\n", HudColor_profileName( HudColor_profile() ),
									HudColor_name( HUD_COLOR_THEME, HudColor_choice( HUD_COLOR_THEME ) ) ));
			break;
		}
		case 71:
		{
			// the Superweapon Timers picked, once its tray is on screen (HudEditMode_update): its "Timers"
			// slide set through its own arrow to 6, and its "Countdown" stepped back from 5-4-3-2-1 to 3-2-1; (2026-12-05)
			// and its "Count for" turned to Enemy only; (G11) its voice to Kolt, and Count for to Enemy nuke only through its
			// menu, left open for the picture
			theEditSelected = -1;
			theEditTestPickWhenShown = HUD_ELEMENT_SUPERWEAPONS;
			theEditPieceShift.x = theEditPieceShift.y = 0;
			theEditPieceWinFor = -1;
			break;
		}
		case 34:
		{
			// the Command Bar picked and "Money Per Minute" ticked with a click on its row; the replay's first
			// player followed from here, so a minute of his income is counted before the next pictures
			editTestFollowPlayer();
			theEditSelected = HUD_ELEMENT_COMMAND_BAR;
			theEditPieceShift.x = theEditPieceShift.y = 0;
			theEditPieceWinFor = -1;
			if( TheControlBar )
				TheControlBar->reportHudPieces();
			EditLayout g;
			editMeasure( &g );
			if( g.piece && g.moneyRow )
			{
				const Int mx = ( g.moneyPerMinute.lo.x + g.moneyPerMinute.hi.x ) / 2, my = ( g.moneyPerMinute.lo.y + g.moneyPerMinute.hi.y ) / 2;
				if( !HudLayout_moneyPerMinute() )
				{
					editTestMouse( GWM_LEFT_DOWN, mx, my );
					editTestMouse( GWM_LEFT_UP, mx, my );
				}
			}
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene 34: the Command Bar's window %s, money per minute %s\n", g.piece ? "up" : "not up",
									HudLayout_moneyPerMinute() ? "on" : "off" ));
			break;
		}
		case 30:
		case 31:
		case 32:
		case 33:
		{
			// the aspect ratio guide through the window's own clicks: 30 its list opened, 31 16:9
			// picked from it, 32 21:9; 33 the pointer resting on the "i", which says "Information"
			theEditSelected = -1;
			EditLayout g;
			editMeasure( &g );
			const Int bx = ( g.aspectBox.lo.x + g.aspectBox.hi.x ) / 2, by = ( g.aspectBox.lo.y + g.aspectBox.hi.y ) / 2;
			if( scene == 30 || scene == 32 )
			{
				theEditAspectOpen = FALSE;
				editTestMouse( GWM_LEFT_DOWN, bx, by );
				editTestMouse( GWM_LEFT_UP, bx, by );
			}
			if( scene == 31 || scene == 32 )
			{
				if( scene == 31 && !theEditAspectOpen )
				{
					editTestMouse( GWM_LEFT_DOWN, bx, by );
					editTestMouse( GWM_LEFT_UP, bx, by );
				}
				editMeasure( &g );
				const Int want = scene == 31 ? 3 : 4;		// theEditAspects: 16:9, 21:9
				const Int ix = ( g.aspectItem[ want ].lo.x + g.aspectItem[ want ].hi.x ) / 2, iy = ( g.aspectItem[ want ].lo.y + g.aspectItem[ want ].hi.y ) / 2;
				editTestMouse( GWM_LEFT_DOWN, ix, iy );
				editTestMouse( GWM_LEFT_UP, ix, iy );
			}
			if( scene == 33 )
			{
				theEditTestHover.x = ( g.info.lo.x + g.info.hi.x ) / 2;
				theEditTestHover.y = ( g.info.lo.y + g.info.hi.y ) / 2;
			}
			IRegion2D guide;
			const Bool guided = editAspectGuide( g, &guide );
			AsciiString name;
			name.translate( UnicodeString( theEditAspects[ theEditAspect ].name ) );
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: aspect guide %s, the list %s, the frame %d,%d - %d,%d\n", scene, name.str(),
									theEditAspectOpen ? "open" : "closed", guided ? guide.lo.x : -1, guided ? guide.lo.y : -1,
									guided ? guide.hi.x : -1, guided ? guide.hi.y : -1 ));
			break;
		}
		case 160:
		case 161:
		case 162:
		case 163:
		{
			// (2026-12-04) typing a value, through its box as the player types: 160 the Selection Bar's window, its Logo
			// opacity typed to 40 (the logo on the bar at 40%), then its Size's box left open with "8" typed; 161 the Minimap's
			// window, its Attack Alarm's code typed #00C8FF, then (a bar style with the square buttons) its Slide Button's code's
			// box left open with "7A3" typed; 162 the main window, the theme colour's code typed #FF8800 ("Custom"), then the
			// grid's number's box left open with "5" typed; 163 (in the glass) the Glass window, its Frost typed to 33, then its
			// Dark layer's box left open with "6" typed.  In memory only
			HudTyping_cancel();
			theEditSelected = scene == 160 ? (Int)HUD_ELEMENT_SELECTION_BAR : ( scene == 161 ? (Int)HUD_ELEMENT_MINIMAP : -1 );
			theEditPieceShift.x = theEditPieceShift.y = 0;
			theEditPieceWinFor = -1;
			theEditLogoMenuOpen = FALSE;
			theEditSoundWinOpen = FALSE;
			theEditGlassWinOpen = scene == 163 && editGlassOn();
			theEditGlassWinShift.x = theEditGlassWinShift.y = 0;
			if( TheControlBar )
				TheControlBar->reportHudPieces();
			EditLayout g;
			editMeasure( &g );
			if( scene == 160 && g.piece && g.logoRow )
			{
				editTestType( editLogoOpacityField(), g.logoOpacityValue.x, g.logoOpacityValue.y, "40", TRUE );
				editTestType( editSizeField( theEditSelected ), g.sizeValue.x, g.sizeValue.y, "8", FALSE );
			}
			if( scene == 161 && g.piece && g.alarmRows )
			{
				editTestType( editAlarmCodeField( g.alarm ), ( g.alarmCode.lo.x + g.alarmCode.hi.x ) / 2, ( g.alarmCode.lo.y + g.alarmCode.hi.y ) / 2,
											"#00C8FF", TRUE );
				if( g.slideRows )
					editTestType( editSlideCodeField( g.slide ), ( g.slideCode.lo.x + g.slideCode.hi.x ) / 2, ( g.slideCode.lo.y + g.slideCode.hi.y ) / 2,
												"7A3", FALSE );
			}
			if( scene == 162 )
			{
				editTestType( editThemeCodeField(), g.colorTheme.hi.x - editPx( g.u, 50 ), ( g.colorTheme.lo.y + g.colorTheme.hi.y ) / 2, "#FF8800", TRUE );
				editTestType( editGridField(), g.gridValue.x, g.gridValue.y, "5", FALSE );
			}
			if( scene == 163 && g.glassWin )
			{
				editTestType( editFrostField(), g.glassFrostValue.x, g.glassFrostValue.y, "33", TRUE );
				editTestType( editDarkLayerField(), g.glassDarkValue.x, g.glassDarkValue.y, "6", FALSE );
			}
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: window %s; logo opacity %d%%, attack alarm #%06X (%s), theme %ls #%06X, frost %d%%, "
									"dark layer %d%%; a box open: %s (%ls)\n", scene, g.piece ? "up" : "not up", HudLogo_opacity(),
									editRgbOf( HudAlarm_swatch( HUD_ALARM_ATTACK ) ), HudAlarm_isOwn( HUD_ALARM_ATTACK ) ? "own" : "picked",
									HudColor_name( HUD_COLOR_THEME, HudColor_choice( HUD_COLOR_THEME ) ), HudColor_shownRgb( HUD_COLOR_THEME ),
									HudGlass_frost(), HudGlass_darkLayer(), HudTyping_isOn() ? "yes" : "no", HudTyping_text().str() ));
			break;
		}
		case 164:
		case 165:
		{
			// (2026-12-05) the command bar's power figures in the glass: 164 a click on the figures themselves picks the
			// Command Bar and opens its window, its "Power figures" and "Figures backing" rows at its foot; 165 the same, then the
			// figures' size typed to 200 and their backing to 30, the bar showing them so.  In memory only
			HudTyping_cancel();
			theEditSelected = -1;
			theEditPieceShift.x = theEditPieceShift.y = 0;
			theEditPieceWinFor = -1;
			theEditLogoMenuOpen = FALSE;
			theEditSoundWinOpen = FALSE;
			theEditGlassWinOpen = FALSE;
			if( TheControlBar )
				TheControlBar->reportHudPieces();
			IRegion2D figures = editRect( 0, 0, 0, 0 );
			const Bool drawn = HudGlass_powerFiguresBox( &figures );
			if( drawn )
			{
				const Int fx = ( figures.lo.x + figures.hi.x ) / 2, fy = ( figures.lo.y + figures.hi.y ) / 2;
				editTestMouse( GWM_LEFT_DOWN, fx, fy );
				editTestMouse( GWM_LEFT_UP, fx, fy );
			}
			EditLayout g;
			editMeasure( &g );
			if( scene == 165 && g.piece && g.powerRows )
			{
				editTestType( editPowerSizeField(), g.powerSizeValue.x, g.powerSizeValue.y, "200", TRUE );
				editTestType( editPowerBackingField(), g.powerBackingValue.x, g.powerBackingValue.y, "30", TRUE );
			}
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene %d: the power figures %s at %d,%d-%d,%d; picked: %ls, its window %s, its power rows %s; "
									"figures %d%%, backing %d%%\n", scene, drawn ? "drawn" : "not drawn", figures.lo.x, figures.lo.y, figures.hi.x,
									figures.hi.y, theEditSelected >= 0 ? HudLayout_label( theEditSelected ) : u"nothing", g.piece ? "up" : "not up",
									g.piece && g.powerRows ? "shown" : "not shown", HudGlass_powerTextSize(), HudGlass_powerBacking() ));
			break;
		}
		case 166:
		{
			// (2026-12-05 G10c) in the glass (Frosted Glass put on a bar that wears
			// none), the Glass window open, its Frost edge typed to 70 and its
			// Dark edge to 10 as the player types them, the bar's glass showing them so.  In memory only: the next scene puts the
			// player's own back (glassTestRestore)
			HudTyping_cancel();
			theEditSelected = -1;
			theEditPieceShift.x = theEditPieceShift.y = 0;
			theEditPieceWinFor = -1;
			theEditLogoMenuOpen = FALSE;
			theEditStyleOpen = FALSE;
			theEditAspectOpen = FALSE;
			theEditSoundWinOpen = FALSE;
			theEditPickSlot = -1;
			if( !editGlassOn() )
			{
				theGlassTestStyle = HudStyle_chosen();
				HudStyle_choose( editTestStyleNamed( "FrostedGlass" ) );
			}
			theEditGlassWinOpen = editGlassOn();
			theEditGlassWinShift.x = theEditGlassWinShift.y = 0;
			if( TheControlBar )
				TheControlBar->reportHudPieces();
			theGlassTestFrostEdge = HudGlass_frostEdge();
			theGlassTestDarkEdge = HudGlass_darkEdge();
			EditLayout g;
			editMeasure( &g );
			if( g.glassWin )
			{
				editTestType( editFrostEdgeField(), g.glassFrostEdgeValue.x, g.glassFrostEdgeValue.y, "70", TRUE );
				editTestType( editDarkEdgeField(), g.glassDarkEdgeValue.x, g.glassDarkEdgeValue.y, "10", TRUE );
			}
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene 166: the Glass window %s; frost edge %d%%, dark edge %d%% (the glass: %d%%, %d%%; the "
									"player's own: %d%%, %d%%); frost %d%%, dark layer %d%%\n", g.glassWin ? "up" : "not up (no glass)", HudGlass_frostEdge(),
									HudGlass_darkEdge(), GlassLook_frostEdge(), GlassLook_darkEdge(), theGlassTestFrostEdge, theGlassTestDarkEdge,
									HudGlass_frost(), HudGlass_darkLayer() ));
			break;
		}
		case 167:
		{
			// (2026-12-11 G21) the Command Bar's window with its Small buttons menu open beside it, Idle infantry and Idle
			// vehicles kept off the bar (in memory only: the next scene gives them back, glassTestRestore)
			HudTyping_cancel();
			theEditSelected = HUD_ELEMENT_COMMAND_BAR;
			theEditPieceShift.x = theEditPieceShift.y = 0;
			theEditPieceWinFor = -1;
			theEditLogoMenuOpen = FALSE;
			theEditStyleOpen = FALSE;
			theEditAspectOpen = FALSE;
			theEditSoundWinOpen = FALSE;
			theEditGlassWinOpen = FALSE;
			theEditPickSlot = -1;
			HudSmall_testHide( ( 1u << HUD_SMALL_IDLE_INFANTRY ) | ( 1u << HUD_SMALL_IDLE_VEHICLE ) );
			theEditSmallMenuOpen = TRUE;
			if( TheControlBar )
				TheControlBar->reportHudPieces();
			EditLayout g;
			editMeasure( &g );
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene 167: the Command Bar's window %s, its Small buttons menu %s (%d lines), the button says "
									"'%ls'\n", g.piece ? "up" : "not up", g.smallMenu ? "open" : "not open", g.smallMenu ? g.smallLines : 0,
									editSmallSummary() ));
			break;
		}
		case 169:
		{
			// (2026-12-11 G23) the main window with its Font list open (the families each in its own lettering), no piece's
			// window up
			HudTyping_cancel();
			theEditSelected = -1;
			theEditPieceWinFor = -1;
			theEditLogoMenuOpen = FALSE;
			theEditStyleOpen = FALSE;
			theEditAspectOpen = FALSE;
			theEditSoundWinOpen = FALSE;
			theEditGlassWinOpen = FALSE;
			theEditPickSlot = -1;
			theEditFontOpen = TRUE;
			EditLayout g;
			editMeasure( &g );
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene 169: the Font list open, %d families, the HUD in %ls\n", g.fontItems,
									GlassFont_familyName( HudFont_chosen() ) ));
			break;
		}
		case 168:
		{
			// (2026-12-11 G22) the Command Bar's window with its Small buttons menu open: "Move both sides together" off, the
			// right column up at the panel's edge and the left one a little up (in memory only: the next scene puts them back)
			HudTyping_cancel();
			theEditSelected = HUD_ELEMENT_COMMAND_BAR;
			theEditPieceShift.x = theEditPieceShift.y = 0;
			theEditPieceWinFor = -1;
			theEditLogoMenuOpen = FALSE;
			theEditStyleOpen = FALSE;
			theEditAspectOpen = FALSE;
			theEditSoundWinOpen = FALSE;
			theEditGlassWinOpen = FALSE;
			theEditPickSlot = -1;
			theSmallTestTogether = HudSmall_together() ? 1 : 0;
			HudSmall_setTogether( FALSE );
			HudSmall_testHeights( HudSmall_heightMax( HUD_SMALL_SIDE_RIGHT ), 20 );
			theEditSmallMenuOpen = TRUE;
			if( TheControlBar )
				TheControlBar->reportHudPieces();
			EditLayout g;
			editMeasure( &g );
			DEBUG_LOG(( "HUD EDIT MODE TEST: scene 168: the Small buttons menu %s; heights right %d of %d, left %d of %d, %s\n",
									g.smallMenu ? "open" : "not open", HudSmall_height( HUD_SMALL_SIDE_RIGHT ), HudSmall_heightMax( HUD_SMALL_SIDE_RIGHT ),
									HudSmall_height( HUD_SMALL_SIDE_LEFT ), HudSmall_heightMax( HUD_SMALL_SIDE_LEFT ),
									HudSmall_together() ? "together" : "each on its own" ));
			break;
		}
		case 12:
		case 13:
		{
			EditLayout g;
			editMeasure( &g );
			if( scene == 12 )
			{
				theEditSelected = -1;
				theEditStyleOpen = FALSE;
				const Int bx = ( g.styleBox.lo.x + g.styleBox.hi.x ) / 2, by = ( g.styleBox.lo.y + g.styleBox.hi.y ) / 2;
				editTestMouse( GWM_LEFT_DOWN, bx, by );
				editTestMouse( GWM_LEFT_UP, bx, by );
				DEBUG_LOG(( "HUD EDIT MODE TEST: %d bar styles, the list %s\n", HudStyle_count(), theEditStyleOpen ? "open" : "not open" ));
				for( Int i = 0; i < HudStyle_count(); i++ )
				{
					AsciiString name, credits;
					name.translate( HudStyle_name( i ) );
					credits.translate( HudStyle_credits( i ) );
					DEBUG_LOG(( "HUD EDIT MODE TEST: bar style %d '%s' (%s) by %s\n", i, name.str(), HudStyle_key( i ).str(), credits.str() ));
				}
			}
			else
			{
				const Int want = editTestStyleNamed( "ControlBarPro" );
				if( theEditStyleOpen && want < g.styleItems )
				{
					const Int ix = ( g.styleItem[ want ].lo.x + g.styleItem[ want ].hi.x ) / 2, iy = ( g.styleItem[ want ].lo.y + g.styleItem[ want ].hi.y ) / 2;
					editTestMouse( GWM_LEFT_DOWN, ix, iy );
					editTestMouse( GWM_LEFT_UP, ix, iy );
				}
				AsciiString name;
				name.translate( HudStyle_name( HudStyle_chosen() ) );
				DEBUG_LOG(( "HUD EDIT MODE TEST: bar style picked: '%s', the list %s\n", name.str(), theEditStyleOpen ? "still open" : "closed" ));
				editRequestClose( TRUE );
			}
			break;
		}
		case 9:
		{
			// the size arrow clicked four times where it was first seen, as a player does without moving the
			// mouse: the piece grows 20% and its window stays where it is, under the mouse.  (2026-12-05) twenty
			// times now, 1% a click
			EditLayout g;
			editMeasure( &g );
			if( g.piece )
			{
				const Int ax = ( g.sizeMore.lo.x + g.sizeMore.hi.x ) / 2, ay = ( g.sizeMore.lo.y + g.sizeMore.hi.y ) / 2;
				const ICoord2D before = g.pieceWin.lo;
				for( Int i = 0; i < 20; i++ )
				{
					editTestMouse( GWM_LEFT_DOWN, ax, ay );
					editTestMouse( GWM_LEFT_UP, ax, ay );
				}
				editMeasure( &g );
				DEBUG_LOG(( "HUD EDIT MODE TEST: size arrow clicked 20 times at %d,%d: piece %d now %.2f, its window from %d,%d to %d,%d\n",
										ax, ay, theEditSelected, HudLayout_get( theEditSelected ).scale, before.x, before.y, g.pieceWin.lo.x, g.pieceWin.lo.y ));
			}
			break;
		}
		default:
			break;
	}
}
