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

// FILE: MainMenu.cpp /////////////////////////////////////////////////////////////////////////////
// Author: Colin Day, October 2001
// Description: Main menu window callbacks
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine

#include "gamespy/ghttp/ghttp.h"

#include "Lib/BaseType.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/NameKeyGenerator.h"
#include "Common/RandomValue.h"
#include "Common/UserPreferences.h"
#include "Common/version.h"
#include "Common/GameLOD.h"
#include "Common/FileSystem.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/AnimateWindowManager.h"
#include "GameClient/ExtendedMessageBox.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Display.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Gadget.h"
#include "GameClient/GameText.h"
#include "GameClient/HeaderTemplate.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Shell.h"
#include "GameClient/ShellHooks.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/Mouse.h"
#include "GameClient/WindowVideoManager.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/HotKey.h"
#include "GameClient/GameClient.h"
#include "GameClient/GUICallbacks.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/ScriptEngine.h"
#include "GameNetwork/GameSpyOverlay.h"
#include "GameNetwork/IPEnumeration.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/ChallengeGenerals.h"
#include "GameClient/MirrorMadnessBadge.h"		// (2026-12-13 MMB) the Mirror Madness badge over the menu

#include "GameNetwork/GameSpy/PeerDefs.h"
#include "GameNetwork/GameSpy/PeerThread.h"
#include "GameNetwork/GameSpy/BuddyThread.h"

#include "GameNetwork/DownloadManager.h"
#include "GameNetwork/GameSpy/MainMenuUtils.h"

#include "GameClient/CDCheck.h"
//Added By Saad
//for accessing the InGameUI
#include "GameClient/InGameUI.h"
#include "GameClient/Image.h"
#include "Lib/Clock.h"		// 2026-12-03: the shell's picture test
#include "Common/MessageStream.h"							// (G30) the menu's camera
#include "GameClient/DisplayString.h"
#include "GameClient/DisplayStringManager.h"
#include "GameClient/LookAtXlat.h"
#include "GameClient/View.h"

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif


// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////

enum
{
	DROPDOWN_NONE = 0,
	DROPDOWN_SINGLE,
	DROPDOWN_MULTIPLAYER,
	DROPDOWN_MAIN,
	DROPDOWN_LOADREPLAY,
	DROPDOWN_DIFFICULTY,
	DROPDOWN_MISSION,
	DROPDOWN_CAMPAIGN,
	DROPDOWN_MIRROR,

	DROPDOWN_COUNT // keep last
};

static Bool raiseMessageBoxes = TRUE;
static Bool campaignSelected = FALSE;
// (2026-12-13 G46) the Mirror Madness level clicked, started when the badge's exit for it flies (MainMenuUpdate)
static Int pendingMirrorLevel = 0;
static Int theMainMenuInits = 0;		///< (G46b) MainMenuInit's runs, for the shell test coming back to the menu
#if defined _DEBUG || defined _INTERNAL || defined _PROFILE
static NameKeyType campaignID = NAMEKEY_INVALID;
static GameWindow *buttonCampaign = NULL;
#ifdef TEST_COMPRESSION
static GameWindow *buttonCompressTest = NULL;
void DoCompressTest( void );
#endif // TEST_COMPRESSION
#endif


// window ids -------------------------------------------------------------------------------------
static NameKeyType mainMenuID = NAMEKEY_INVALID;
static NameKeyType skirmishID = NAMEKEY_INVALID;
static NameKeyType onlineID = NAMEKEY_INVALID;
static NameKeyType networkID = NAMEKEY_INVALID;
static NameKeyType optionsID = NAMEKEY_INVALID;
static NameKeyType exitID = NAMEKEY_INVALID;
static NameKeyType motdID = NAMEKEY_INVALID;
static NameKeyType worldBuilderID = NAMEKEY_INVALID;
static NameKeyType getUpdateID = NAMEKEY_INVALID;
static NameKeyType buttonTRAININGID = NAMEKEY_INVALID;
static NameKeyType buttonChallengeID = NAMEKEY_INVALID;
static NameKeyType buttonUSAID = NAMEKEY_INVALID;
static NameKeyType buttonGLAID = NAMEKEY_INVALID;
static NameKeyType buttonChinaID = NAMEKEY_INVALID;
static NameKeyType buttonUSARecentSaveID = NAMEKEY_INVALID;
static NameKeyType buttonUSALoadGameID = NAMEKEY_INVALID;
static NameKeyType buttonGLARecentSaveID = NAMEKEY_INVALID;
static NameKeyType buttonGLALoadGameID = NAMEKEY_INVALID;
static NameKeyType buttonChinaRecentSaveID = NAMEKEY_INVALID;
static NameKeyType buttonChinaLoadGameID = NAMEKEY_INVALID;
static NameKeyType buttonSinglePlayerID = NAMEKEY_INVALID;
static NameKeyType buttonMultiPlayerID = NAMEKEY_INVALID;
static NameKeyType buttonMultiBackID = NAMEKEY_INVALID;
static NameKeyType buttonSingleBackID = NAMEKEY_INVALID;
static NameKeyType buttonLoadReplayBackID = NAMEKEY_INVALID;
static NameKeyType buttonReplayID = NAMEKEY_INVALID;
static NameKeyType buttonLoadReplayID = NAMEKEY_INVALID;
static NameKeyType buttonLoadID = NAMEKEY_INVALID;
static NameKeyType buttonCreditsID = NAMEKEY_INVALID;
static NameKeyType buttonEasyID = NAMEKEY_INVALID;
static NameKeyType buttonMediumID = NAMEKEY_INVALID;
static NameKeyType buttonHardID = NAMEKEY_INVALID;
static NameKeyType buttonDiffBackID = NAMEKEY_INVALID;


// window pointers --------------------------------------------------------------------------------
static GameWindow *parentMainMenu = NULL;
static GameWindow *buttonSinglePlayer = NULL;
static GameWindow *buttonMultiPlayer = NULL;
static GameWindow *buttonSkirmish = NULL;
static GameWindow *buttonOnline = NULL;
static GameWindow *buttonNetwork = NULL;
static GameWindow *buttonOptions = NULL;
static GameWindow *buttonExit = NULL;
static GameWindow *buttonMOTD = NULL;
static GameWindow *buttonWorldBuilder = NULL;
static GameWindow *mainMenuMovie = NULL;
static GameWindow *getUpdate = NULL;
static GameWindow *buttonTRAINING = NULL;
static GameWindow *buttonChallenge = NULL;
static GameWindow *buttonUSA = NULL;
static GameWindow *buttonGLA = NULL;
static GameWindow *buttonChina = NULL;
static GameWindow *buttonUSARecentSave = NULL;
static GameWindow *buttonUSALoadGame = NULL;
static GameWindow *buttonGLARecentSave = NULL;
static GameWindow *buttonGLALoadGame = NULL;
static GameWindow *buttonChinaRecentSave = NULL;
static GameWindow *buttonChinaLoadGame = NULL;
static GameWindow *buttonReplay = NULL;
static GameWindow *buttonLoadReplay = NULL;
static GameWindow *buttonLoad = NULL;
static GameWindow *buttonCredits = NULL;
// 2026-11-29: VOICE CONTROLS, between OPTIONS and CREDITS (VoiceControlsMenu.cpp)
static NameKeyType buttonVoiceControlsID = NAMEKEY_INVALID;
static GameWindow *buttonVoiceControls = NULL;
static GameWindow *buttonEasy = NULL;
static GameWindow *buttonMedium = NULL;
static GameWindow *buttonHard = NULL;
static GameWindow *buttonDiffBack = NULL;
static GameWindow *dropDownWindows[DROPDOWN_COUNT];

// The campaign mission panel (MapBorder5, Tools/mainmenu_layout.py): one button for each mission of
// the campaign picked, every one open.  A campaign with more missions than buttons shows its first
// MISSION_BUTTONS; Zero Hour's have five each, the original Generals campaigns seven.
enum { MISSION_BUTTONS = 7 };
static NameKeyType buttonMissionID[MISSION_BUTTONS];
static NameKeyType buttonMissionBackID = NAMEKEY_INVALID;
static GameWindow *buttonMission[MISSION_BUTTONS];
static GameWindow *buttonMissionBack = NULL;
static AsciiString missionNames[MISSION_BUTTONS];
static GameWindow *missionFrame[2];		// MapBorder5, EarthMap5

// The campaign pick panel (MapBorder6): Zero Hour's campaign or the original Generals one, shown
// between the side and the mission panel only when that side's Generals campaign is installed.
static NameKeyType buttonCampaignZHID = NAMEKEY_INVALID;
static NameKeyType buttonCampaignGeneralsID = NAMEKEY_INVALID;
static NameKeyType buttonCampaignBackID = NAMEKEY_INVALID;
static Bool campaignPickShown = FALSE;

// Mirror Madness (2026-11-24): the Generals Challenge's difficulty panel has a fifth button,
// MIRROR MADNESS, between HARD and Back (Tools/mainmenu_layout.py), shown for the Challenge only.
// It opens the Mirror Madness panel (MapBorder7), a button for each level; a level leads to the
// general pick as EASY, MEDIUM and HARD do, for the general's own Challenge on that level's maps,
// always on Hard (ChallengeMenu.cpp, CampaignReforged.ini).
enum { MIRROR_MADNESS_LEVELS = 3 };
static NameKeyType buttonMirrorMadnessID = NAMEKEY_INVALID;
static NameKeyType buttonMirrorLevelID[MIRROR_MADNESS_LEVELS];
static NameKeyType buttonMirrorBackID = NAMEKEY_INVALID;
static GameWindow *buttonMirrorMadness = NULL;
static GameWindow *difficultyFrame[2];		// MapBorder4, EarthMap4
void ChallengeMenuSetMirrorMadnessLevel( Int level );	// ChallengeMenu.cpp

static Bool buttonPushed = FALSE;
static Bool isShuttingDown = FALSE;
/// 2026-12-03 (ui4b): the logo, for MainMenuUpdate to keep it on the menu (MainMenuInit finds it)
static GameWindow *theMenuLogo = NULL;
static Bool startGame = FALSE;
// Was 210 client frames (7s at the menu's 30Hz cadence) of staring at the shell map
// before the menu UI fades in. Retail hid most of that behind the Bink intro movies,
// which this port stubs out, so the wait read as "the menu never comes". One second
// keeps the fade choreography without the dead air.
static Int	initialGadgetDelay = 30;

enum
{
	SHOW_NONE = 0,
	SHOW_TRAINING,
	SHOW_USA,
	SHOW_GLA,
	SHOW_CHINA,
	SHOW_SKIRMISH,
	SHOW_FRAMES_LIMIT = 20
};

static Bool showFade = FALSE;
static Int dropDown = DROPDOWN_NONE;
static Int pendingDropDown = DROPDOWN_NONE;
static AnimateWindowManager *localAnimateWindowManager = NULL;
static Bool notShown = TRUE;
static Bool FirstTimeRunningTheGame = TRUE;

static Bool showLogo = FALSE;
static Int  showFrames = 0;
static Int  showSide = SHOW_NONE;
static Bool logoIsShown = FALSE;
static Bool justEntered = FALSE;
static Bool launchChallengeMenu = FALSE;

static Bool dontAllowTransitions = FALSE;

//Added by Saad
void AcceptResolution();
void DeclineResolution();
GameWindow *resAcceptMenu = NULL;
extern DisplaySettings oldDispSettings, newDispSettings;
extern Bool dispChanged;
//static time_t timeStarted = 0, currentTime = 0;
//

void diffReverseSide( void );
void HandleCanceledDownload( Bool resetDropDown )
{
	buttonPushed = FALSE;
	if (resetDropDown)
	{
		dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
		TheTransitionHandler->setGroup("MainMenuDefaultMenuLogoFade");
	}
}

//-------------------------------------------------------------------------------------------------
/** This is called when a shutdown is complete for this menu */
//-------------------------------------------------------------------------------------------------

static void showSelectiveButtons( Int show )
{
	buttonUSARecentSave->winHide(!(show == SHOW_USA ));
	buttonUSALoadGame->winHide(!(show == SHOW_USA ));
	buttonGLARecentSave->winHide(!(show == SHOW_GLA ));
	buttonGLALoadGame->winHide(!(show == SHOW_GLA ));
	buttonChinaRecentSave->winHide(!(show == SHOW_CHINA ));
	buttonChinaLoadGame->winHide(!(show == SHOW_CHINA ));
}

// Label the mission panel's buttons for the campaign just picked and flash the panel in.  Back moves
// up under the campaign's last mission and the frame shrinks with it.  A button past the last
// mission is greyed, blank and moved off the screen sideways rather than hidden, since the
// transition that flashes the panel in would show it again; the transitions read every position as
// they start, so all of this happens before the group is set.  Everything is worked out from where
// the windows are now, because MainMenuInit runs again on this same layout when a screen pushed
// over the menu pops: no mission button ever moves up or down, and Back's x is theirs.
static void showMissionMenu( const char *group )
{
	// a Campaign.ini can leave a side's campaign out; setCampaign found none, and that side's panel
	// comes up with Back alone
	Campaign *campaign = TheCampaignManager->getCurrentCampaign();
	Mission *mission = campaign ? campaign->getNextMission( NULL ) : NULL;
	Int backX, backY;
	buttonMissionBack->winGetPosition( &backX, &backY );
	Int x, y[MISSION_BUTTONS + 1];
	Int count = 0;
	for( Int i = 0; i < MISSION_BUTTONS; ++i )
	{
		buttonMission[i]->winGetPosition( &x, &y[i] );
		UnicodeString label;
		if( mission )
		{
			label.format( TheGameText->fetch( "GUI:CampaignMission" ), i + 1 );
			missionNames[i] = mission->m_name;
			mission = campaign->getNextMission( mission );
			++count;
		}
		else
			missionNames[i].clear();
		buttonMission[i]->winSetPosition( missionNames[i].isEmpty() ? TheDisplay->getWidth() * 2 : backX, y[i] );
		GadgetButtonSetText( buttonMission[i], label );
		buttonMission[i]->winEnable( !missionNames[i].isEmpty() );
	}
	// Back's slot under the last button is one step below it, the step the layout spaced them by
	y[MISSION_BUTTONS] = 2 * y[MISSION_BUTTONS - 1] - y[MISSION_BUTTONS - 2];
	buttonMissionBack->winSetPosition( backX, y[count] );
	for( Int f = 0; f < 2; ++f )
	{
		Int w, h;
		missionFrame[f]->winGetSize( &w, &h );
		missionFrame[f]->winSetSize( w, h + y[count] - backY );
	}
	TheTransitionHandler->setGroup( group );
}

// The side's original Generals campaign is offered when Campaign.ini names one and its first
// mission's map is installed.  Leaves the campaign manager on it, or on none, so the side's own
// campaign is set after this.
static Bool generalsCampaignInstalled( const char *campaign )
{
	TheCampaignManager->setCampaign( campaign );
	Mission *first = TheCampaignManager->getCurrentMission();
	return first && TheFileSystem->doesFileExist( first->m_mapName.str() );
}

// A side button's next panel: the pick panel when the side has both campaigns, else the mission
// panel for Zero Hour's as before.
static void showCampaignOrMissionMenu( const char *pickGroup, const char *missionGroup )
{
	if( campaignPickShown )
		TheTransitionHandler->setGroup( pickGroup );
	else
		showMissionMenu( missionGroup );
}

// The pick panel's Back: the side's way back to the single player menu, as the mission panel's.
static void campaignReverseSide( void )
{
	switch (showSide) {
	case SHOW_USA:
		TheTransitionHandler->reverse("MainMenuCampaignMenuUSBack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerUSAMenuFromDiff");
		break;
	case SHOW_GLA:
		TheTransitionHandler->reverse("MainMenuCampaignMenuGLABack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerGLAMenuFromDiff");
		break;
	case SHOW_CHINA:
		TheTransitionHandler->reverse("MainMenuCampaignMenuChinaBack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerChinaMenuFromDiff");
		break;
	}
}

static Int missionButtonIndex( Int controlID )
{
	for( Int m = 0; m < MISSION_BUTTONS; ++m )
		if( controlID == buttonMissionID[m] )
			return m;
	return -1;
}

/// (G478) MIRROR MADNESS's maps are in this game's folder.  A game that came without them has no such button: the generals'
/// screen behind it would be empty
static Bool mirrorMadnessIsHere( void )
{
	static Int here = -1;
	if( here < 0 )
		here = TheFileSystem->doesFileExist( "Maps\\GC_AirGeneral_MirrorMadness1\\GC_AirGeneral_MirrorMadness1.map" ) ? 1 : 0;
	return here == 1;
}

// The difficulty panel with MIRROR MADNESS or without it; only the Generals Challenge's has it.
// The layout keeps the button hidden on Back's spot, so it never moves: with it, Back goes one
// step further down (the step between HARD and that spot) and the frame grows by as much; without
// it, Back is back on its spot and the panel is EA's to the pixel.  Worked out from where the
// windows are now, as showMissionMenu is, since MainMenuInit runs again on this layout when a
// screen pushed over the menu pops; and before the group that flashes the panel in is set.
static void layoutDifficultyPanel( Bool mirrorMadness )
{
	if( buttonMirrorMadness == NULL || buttonHard == NULL || buttonDiffBack == NULL )
		return;
	Int x, hardY, slotY, backX, backY;
	buttonHard->winGetPosition( &x, &hardY );
	buttonMirrorMadness->winGetPosition( &x, &slotY );
	buttonDiffBack->winGetPosition( &backX, &backY );
	buttonMirrorMadness->winHide( !mirrorMadness );
	buttonMirrorMadness->winEnable( mirrorMadness );
	const Int newBackY = mirrorMadness ? 2 * slotY - hardY : slotY;
	buttonDiffBack->winSetPosition( backX, newBackY );
	for( Int f = 0; f < 2; ++f )
	{
		if( difficultyFrame[f] == NULL )
			continue;
		Int w, h;
		difficultyFrame[f]->winGetSize( &w, &h );
		difficultyFrame[f]->winSetSize( w, h + newBackY - backY );
	}
}

static Int mirrorLevelIndex( Int controlID )
{
	for( Int l = 0; l < MIRROR_MADNESS_LEVELS; ++l )
		if( controlID == buttonMirrorLevelID[l] )
			return l;
	return -1;
}

// MIRROR MADNESS, a level, or the Mirror Madness panel's Back: each of them leaves the Challenge
// as the place the difficulty panel's EASY, MEDIUM and HARD lead to
static Bool isMirrorMadnessControl( Int controlID )
{
	return controlID == buttonMirrorMadnessID || controlID == buttonMirrorBackID || mirrorLevelIndex( controlID ) >= 0;
}

// The mission panel's Back: what EA's difficulty Back did, from the mission panel.
static void missionReverseSide( void )
{
	switch (showSide) {
	case SHOW_USA:
		TheTransitionHandler->reverse("MainMenuMissionMenuUSBack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerUSAMenuFromDiff");
		break;
	case SHOW_GLA:
		TheTransitionHandler->reverse("MainMenuMissionMenuGLABack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerGLAMenuFromDiff");
		break;
	case SHOW_CHINA:
		TheTransitionHandler->reverse("MainMenuMissionMenuChinaBack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerChinaMenuFromDiff");
		break;
	}
}
 
static void quitCallback( void )
{
	buttonPushed = TRUE;
	TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_EXIT_SELECTED]);
	TheShell->pop();
	TheGameEngine->setQuitting( TRUE );

  

	//if (!TheGameLODManager->didMemPass())
	{	//GIANT CRAPTACULAR HACK ALERT!!!!  On sytems with little memory, we skip all normal exit code
//		//and let Windows clean up the mess.  This reduces exit times from minutes to seconds.
//		//8-19-03. MW
//		delete TheGameClient;
//		_exit(EXIT_SUCCESS);

//  THE CRAP IS NOW EVEN MORE TACULAR
//  NOW WE PERSUADE THE MEMORYPOOLMANAGER TO RETURN STUPID FROM ITS FREE()
//    if (TheMemoryPoolFactory) TheMemoryPoolFactory->prepareForMinSpecShutDown();

	}
	if (TheGameLogic->isInGame())
		TheMessageStream->appendMessage( GameMessage::MSG_CLEAR_GAME_DATA );
}


void setupGameStart(AsciiString mapName, GameDifficulty diff)
{
	TheCampaignManager->setGameDifficulty(diff);

	if (launchChallengeMenu)
	{
		if (TheChallengeGenerals)
			TheChallengeGenerals->setCurrentDifficulty(diff);
		// EASY, MEDIUM or HARD: the Challenge as EA made it
		ChallengeMenuSetMirrorMadnessLevel( 0 );
		// (2026-12-13 G46) the Mirror Madness badge flies off with the player, at once (its Challenge exit)
		MirrorMadnessBadge_startMove( MMB_MOVE_EXIT_CHALLENGE );
		
		campaignSelected = TRUE;
		TheShell->push( AsciiString("Menus/ChallengeMenu.wnd") );
		// EA's MainMenuDifficultyMenuTraining with MIRROR MADNESS in it (WindowTransitionsReforged.ini)
		TheTransitionHandler->reverse( mirrorMadnessIsHere() ? "MainMenuDifficultyMenuChallenge" : "MainMenuDifficultyMenuTraining" );		// (G478)
	}
	else
	{
		startGame = TRUE;
		TheWritableGlobalData->m_pendingFile = mapName;
		TheShell->reverseAnimatewindow();
		TheTransitionHandler->setGroup("FadeWholeScreen");
	}
}

void prepareCampaignGame(GameDifficulty diff)
{
	dontAllowTransitions = TRUE;
	OptionPreferences pref;
	pref.setCampaignDifficulty(diff);
	pref.write();
	TheScriptEngine->setGlobalDifficulty(diff);

	buttonPushed = FALSE;
	TheTransitionHandler->reverse("MainMenuDifficultyMenuBack");
	setupGameStart(TheCampaignManager->getCurrentMap(), diff );
}

// A Mirror Madness level: the general pick, as the Challenge's EASY, MEDIUM and HARD lead to
// (setupGameStart), for the picked general's Challenge on this level's maps and always on Hard
// (ChallengeMenu.cpp).  Hard is not written to the options as the campaign difficulty last picked,
// as prepareCampaignGame writes a pick: nobody picked it.
static void startMirrorMadness( Int level )
{
	dontAllowTransitions = TRUE;
	buttonPushed = FALSE;
	ChallengeMenuSetMirrorMadnessLevel( level );
	TheScriptEngine->setGlobalDifficulty( DIFFICULTY_HARD );
	TheCampaignManager->setGameDifficulty( DIFFICULTY_HARD );
	if (TheChallengeGenerals)
		TheChallengeGenerals->setCurrentDifficulty( DIFFICULTY_HARD );

	campaignSelected = TRUE;
	TheShell->push( AsciiString("Menus/ChallengeMenu.wnd") );
	// the panel leaves as the difficulty panel does for a difficulty (MainMenuDifficultyMenuChallenge)
	TheTransitionHandler->reverse("MainMenuMirrorMadnessMenuChallenge");
}

static MessageBoxReturnType cancelStartBecauseOfNoCD( void *userData )
{
	return MB_RETURN_CLOSE;
}

static MessageBoxReturnType checkCDCallback( void *userData )
{
	if (!IsFirstCDPresent())
	{
		return MB_RETURN_KEEPOPEN;
	}
	else
	{
		prepareCampaignGame((GameDifficulty)(Int)(intptr_t)userData);
		return MB_RETURN_CLOSE;
	}
}

static void doGameStart( void )
{
	startGame = FALSE;

	if (TheGameLogic->isInGame())
		TheGameLogic->clearGameData();

	// send a message to the logic for a new game
	GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
	msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
	msg->appendIntegerArgument(TheCampaignManager->getGameDifficulty());
	msg->appendIntegerArgument(TheCampaignManager->getRankPoints());
	msg->appendIntegerArgument(GameEngine_matchFramesPerSecond(TheGlobalData->m_turboMode));
	InitRandom(0);

	isShuttingDown = TRUE;
}

static void checkCDBeforeCampaign(GameDifficulty diff)
{
	if (!IsFirstCDPresent())
	{
		// popup a dialog asking for a CD
		ExMessageBoxOkCancel(TheGameText->fetch("GUI:InsertCDPrompt"), TheGameText->fetch("GUI:InsertCDMessage"),
			(void *)diff, checkCDCallback, cancelStartBecauseOfNoCD);
	}
	else
	{
		prepareCampaignGame(diff);
	}
}

static void shutdownComplete( WindowLayout *layout )
{
	isShuttingDown = FALSE;
	
	// hide the layout
	layout->hide( TRUE );

	// our shutdown is complete
	TheShell->shutdownComplete( layout );

}  // end if



/*
static void TimetToFileTime( time_t t, LPFILETIME pft )
{
	LONGLONG ll = Int32x32To64(t, 10000000) + 116444736000000000;
	pft->dwLowDateTime = (DWORD) ll;
	pft->dwHighDateTime = ll >>32;
}
*/

void initialHide( void )
{
GameWindow *win = NULL;
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLA"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChina"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUS"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinGrowMarker"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTraining"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTrainingSmall"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTrainingMedium"));
	if(win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionSkirmish"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionSkirmishSmall"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionSkirmishMedium"));
	if(win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUS"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUSSmall"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUSMedium"));
	if(win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLA"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLASmall"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLAMedium"));
	if(win)
		win->winHide(TRUE);

	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChina"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChinaSmall"));
	if(win)
		win->winHide(TRUE);
	win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChinaMedium"));
	if(win)
		win->winHide(TRUE);

}

/* (G541) EA's way back from a network match is the network's lobby.  A big map's match is played by the other program, which starts
	 this one with -networklobby when it is over: once the menu stands still it goes on into the lobby by itself.  A click on the menu
	 before that goes first, and on a PC that has no network any more the menu stays. */
static Bool theLobbyIsNext = FALSE;

void MainMenu_networkLobbyIsNext( void )
{
	theLobbyIsNext = TRUE;
}

static Bool isThereANetwork( void )
{
	if( TheGlobalData->m_relayHost.isNotEmpty() )
		return TRUE;
	IPEnumeration addresses;
	for( EnumeratedIP *each = addresses.getAddresses(); each != NULL; each = each->getNext() )
	{
		if( ( each->getIP() >> 24 ) != 127 )
			return TRUE;
	}
	return FALSE;
}

static void goToNetworkLobby( WindowLayout *layout )
{
	if( justEntered || buttonPushed || dontAllowTransitions || isShuttingDown || startGame || layout->isHidden() || TheShell->top() != layout
			|| !TheShell->isAnimFinished() || !TheTransitionHandler->isFinished() )
		return;
	theLobbyIsNext = FALSE;
	if( !isThereANetwork() )
	{
		DEBUG_LOG(( "MAIN MENU: back from a network match, but this PC has no network any more: the menu stays\n" ));
		return;
	}
	DEBUG_LOG(( "MAIN MENU: back from a network match: on into the network's lobby\n" ));
	// the way CREDITS leaves the same panel, to the screen that MULTIPLAYER, NETWORK opens
	dontAllowTransitions = TRUE;
	buttonPushed = TRUE;
	TheShell->push( AsciiString("Menus/LanLobbyMenu.wnd") );
	dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
	TheTransitionHandler->reverse("MainMenuDefaultMenu");
	TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_NETWORK_SELECTED]);
}

// EA held the buttons back on the first entry until the mouse moved 20 pixels or a key went down.
// They now come up with the menu.
static void revealMainMenu( void )
{
	initialGadgetDelay = 1;
	dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
	TheTransitionHandler->setGroup("MainMenuFade", TRUE);
	TheTransitionHandler->setGroup("MainMenuDefaultMenu");
	TheMouse->setVisibility(TRUE);
	notShown = FALSE;
}
//-------------------------------------------------------------------------------------------------
/** Initialize the main menu */
//-------------------------------------------------------------------------------------------------
//-------------------------------------------------------------------------------------------------
/** 2026-12-03 (ms3b): sharper copies and hover glows of the main menu's pictures, all optional, from
	* loose files (Data\INI\MappedImages\HandCreated): an image "<EA's name>_HD" is drawn in place of EA's
	* wherever the menu uses it, and "<EA's name>_Glow" behind an army logo while the mouse is on its button -
	* fading in as the logo grows (GameWindowTransitionsStyles.cpp), held while it is big.  A glow picture is
	* FACTION_GLOW_CANVAS times its logo's picture, the logo in its middle.  Without the files the menu is as
	* before; only on a screen that keeps the menu's shapes (not "62:2"). */
//-------------------------------------------------------------------------------------------------
static const Real FACTION_GLOW_CANVAS = 1.6f;

const Image *MainMenu_glowImageFor( const Image *image )
{
	extern Bool ShellKeepsShapes( void );
	if( image == NULL || TheMappedImageCollection == NULL || !ShellKeepsShapes() )
		return NULL;
	AsciiString base = image->getName();
	if( base.endsWithNoCase( "_HD" ) )
	{
		base.removeLastChar();
		base.removeLastChar();
		base.removeLastChar();
	}
	base.concat( "_Glow" );
	return TheMappedImageCollection->findImageByName( base );
}

Real MainMenu_glowCanvas( void )
{
	return FACTION_GLOW_CANVAS;
}

/// every window of the menu whose picture has a sharper copy gets it
static void swapInSharpImages( GameWindow *win )
{
	for( ; win != NULL; win = win->winGetNext() )
	{
		const Image *image = win->winGetEnabledImage( 0 );
		if( image != NULL && !image->getName().endsWithNoCase( "_HD" ) )
		{
			AsciiString sharp = image->getName();
			sharp.concat( "_HD" );
			const Image *sharpImage = TheMappedImageCollection->findImageByName( sharp );
			if( sharpImage != NULL )
				win->winSetEnabledImage( 0, sharpImage );
		}
		if( win->winGetChild() != NULL )
			swapInSharpImages( win->winGetChild() );
	}
}

/// the big logo the mouse grows an army logo to ("...Medium") draws its glow behind it
static GameWindow *theGlowWindows[ 16 ];
static GameWinDrawFunc theGlowWindowDraws[ 16 ];
static UnsignedInt theGlowStarts[ 16 ];		///< Clock_Milliseconds when its logo began to grow
static Int theGlowWindowCount = 0;

/** 2026-12-03 (ms3d): the glow's own small animation.  It is turned up like a light from the moment its
	* logo starts to grow - FACTION_GLOW_FADE_MS, easing out - and then, while the mouse stays, it breathes very
	* gently (down to 1 - FACTION_GLOW_BREATH and back every FACTION_GLOW_BREATH_MS), the way Hearthstone's glows
	* are never quite still.  The scale-up transition calls MainMenu_glowStart; both draws ask MainMenu_glowStrength. */
static const UnsignedInt FACTION_GLOW_FADE_MS = 280;
static const UnsignedInt FACTION_GLOW_BREATH_MS = 2800;
static const Real FACTION_GLOW_BREATH = 0.08f;

void MainMenu_glowStart( GameWindow *bigWindow )
{
	for( Int i = 0; i < theGlowWindowCount; i++ )
	{
		if( theGlowWindows[ i ] == bigWindow )
			theGlowStarts[ i ] = Clock_Milliseconds();
	}
}

Real MainMenu_glowStrength( GameWindow *bigWindow )
{
	for( Int i = 0; i < theGlowWindowCount; i++ )
	{
		if( theGlowWindows[ i ] != bigWindow )
			continue;
		const UnsignedInt since = Clock_Milliseconds() - theGlowStarts[ i ];
		if( since < FACTION_GLOW_FADE_MS )
		{
			const Real rest = 1.0f - (Real)since / (Real)FACTION_GLOW_FADE_MS;
			return 1.0f - rest * rest * rest;
		}
		const Real phase = (Real)( ( since - FACTION_GLOW_FADE_MS ) % FACTION_GLOW_BREATH_MS ) / (Real)FACTION_GLOW_BREATH_MS;
		return 1.0f - FACTION_GLOW_BREATH * 0.5f * ( 1.0f - (Real)cos( 2.0 * PI * phase ) );
	}
	return 1.0f;
}

static void factionGlowDraw( GameWindow *window, WinInstanceData *instData )
{
	const Image *glow = MainMenu_glowImageFor( window->winGetEnabledImage( 0 ) );
	if( glow != NULL && !window->winIsHidden() )
	{
		Int x, y, w, h;
		window->winGetScreenPosition( &x, &y );
		window->winGetSize( &w, &h );
		const Real cx = (Real)x + 0.5f * (Real)w, cy = (Real)y + 0.5f * (Real)h;
		const Real gw = (Real)w * FACTION_GLOW_CANVAS, gh = (Real)h * FACTION_GLOW_CANVAS;
		const Int alpha = REAL_TO_INT_FLOOR( 255.0f * MainMenu_glowStrength( window ) + 0.5f );
		TheDisplay->drawImage( glow, REAL_TO_INT_FLOOR( cx - 0.5f * gw + 0.5f ), REAL_TO_INT_FLOOR( cy - 0.5f * gh + 0.5f ),
			REAL_TO_INT_FLOOR( cx + 0.5f * gw + 0.5f ), REAL_TO_INT_FLOOR( cy + 0.5f * gh + 0.5f ),
			GameMakeColor( 255, 255, 255, (UnsignedByte)MIN( 255, MAX( 0, alpha ) ) ) );
	}
	for( Int i = 0; i < theGlowWindowCount; i++ )
	{
		if( theGlowWindows[ i ] == window )
		{
			if( theGlowWindowDraws[ i ] != NULL )
				theGlowWindowDraws[ i ]( window, instData );
			return;
		}
	}
}

static void hookFactionGlows( void )
{
	static const char *const bigLogos[] = { "MainMenu.wnd:WinFactionUSMedium", "MainMenu.wnd:WinFactionGLAMedium",
		"MainMenu.wnd:WinFactionChinaMedium", "MainMenu.wnd:WinFactionTrainingMedium", "MainMenu.wnd:WinFactionSkirmishMedium" };
	GameWindow *current[ ARRAY_SIZE( bigLogos ) ];
	for( Int b = 0; b < (Int)ARRAY_SIZE( bigLogos ); b++ )
		current[ b ] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString( bigLogos[ b ] ) ) );

	/* 2026-12-03 (ms3e): every match (and every replay watched) ends with a new main menu, made from the file
		 again, so the windows an earlier menu hooked are gone: keep only this menu's, or the list filled up after
		 three matches and the glows were gone from the fourth menu on.  A new window can come at a gone one's
		 address; it is not hooked yet (its draw is EA's), so the gone one's entry is dropped for it below. */
	Int kept = 0;
	for( Int i = 0; i < theGlowWindowCount; i++ )
	{
		Bool alive = FALSE;
		for( Int b = 0; b < (Int)ARRAY_SIZE( bigLogos ); b++ )
		{
			if( current[ b ] != NULL && current[ b ] == theGlowWindows[ i ] && current[ b ]->winGetDrawFunc() == factionGlowDraw )
				alive = TRUE;
		}
		if( !alive )
			continue;
		theGlowWindows[ kept ] = theGlowWindows[ i ];
		theGlowWindowDraws[ kept ] = theGlowWindowDraws[ i ];
		theGlowStarts[ kept ] = theGlowStarts[ i ];
		kept++;
	}
	theGlowWindowCount = kept;

	for( Int b = 0; b < (Int)ARRAY_SIZE( bigLogos ); b++ )
	{
		GameWindow *win = current[ b ];
		if( win == NULL || MainMenu_glowImageFor( win->winGetEnabledImage( 0 ) ) == NULL )
			continue;
		if( win->winGetDrawFunc() == factionGlowDraw )
			continue;		// the menu was opened again on the same layout: hooked already
		if( theGlowWindowCount >= (Int)ARRAY_SIZE( theGlowWindows ) )
			break;
		theGlowWindows[ theGlowWindowCount ] = win;
		theGlowWindowDraws[ theGlowWindowCount ] = win->winGetDrawFunc();
		theGlowStarts[ theGlowWindowCount ] = 0;
		theGlowWindowCount++;
		win->winSetDrawFunc( factionGlowDraw );
	}
}

//-------------------------------------------------------------------------------------------------
/** (G30, 2026-12-11) The menu's camera.  A button in the upper right corner of the main menu,
	* "Take control of the camera".  The player then flies the camera over the menu's map as in a match - the
	* right button drags the map along, the middle button turns it (with Alt or Ctrl held it tilts), the wheel
	* zooms, Alt with the wheel or 7 and 9 on the number pad tilt, never flatter than 20 degrees - and the
	* map's own tour goes on underneath on its own timeline (W3DView.cpp).  The button then says "Give
	* control back to the camera", and the camera goes to where the tour is at that moment and follows it
	* from there.  As often as he likes.  The menu stays on the screen while he flies, with a
	* small "Hide menu" under the camera's button that hides the rest of the menu and then says "Show menu";
	* both buttons stay.
	*
	* They stand left of the logo, the camera's at the top and the small one under it, dressed as the menu's
	* own buttons.  Their window is in the menu's layout but not under its parent: hiding the parent hides the
	* menu and leaves them, and the layout takes them along when it hides or goes. */
//-------------------------------------------------------------------------------------------------
static WindowLayout *theMainMenuLayout = NULL;		///< the main menu's layout, from its last init
static GameWindow *theCameraPanel = NULL;					///< the two buttons' own window: takes their clicks, draws nothing
static GameWindow *theCameraButton = NULL;
static GameWindow *theHideMenuButton = NULL;
static NameKeyType theCameraPanelID = NAMEKEY_INVALID;
static NameKeyType theCameraButtonID = NAMEKEY_INVALID;
static NameKeyType theHideMenuButtonID = NAMEKEY_INVALID;
static Bool theMenuHidden = FALSE;							///< "Hide menu" pressed: the menu's parent is hidden
static Int theCameraLabels = -1;								///< what the two say now: bit 0 the camera's, bit 1 the menu's; -1 not set yet

static const char *const CAMERA_TAKE_TEXT = "Take control of the camera";
static const char *const CAMERA_GIVE_TEXT = "Give control back to the camera";
static const char *const MENU_HIDE_TEXT = "Hide menu";
static const char *const MENU_SHOW_TEXT = "Show menu";

/// in capitals when the menu's own buttons are, as the Escape menu's Edit Mode is (QuitMenu.cpp)
static UnicodeString menuButtonText( const char *text )
{
	const UnicodeString model = TheGameText->fetch( "GUI:Options" );
	Bool lower = FALSE;
	for( Int i = 0; i < model.getLength(); i++ )
	{
		const WideChar c = model.getCharAt( i );
		if( c >= u'a' && c <= u'z' )
			lower = TRUE;
	}
	UnicodeString out;
	for( const char *c = text; *c; ++c )
	{
		WideChar w = (WideChar)(unsigned char)*c;
		if( !lower && w >= u'a' && w <= u'z' )
			w = (WideChar)( w - u'a' + u'A' );
		out.concat( w );
	}
	return out;
}

/// how wide (and high) a line of text is in a font
static Int menuTextWidth( GameFont *font, const UnicodeString &text, Int *height )
{
	Int width = 0, high = 0;
	DisplayString *line = TheDisplayStringManager != NULL ? TheDisplayStringManager->newDisplayString() : NULL;
	if( line != NULL )
	{
		line->setFont( font );
		line->setText( text );
		line->getSize( &width, &high );
		TheDisplayStringManager->freeDisplayString( line );
	}
	if( height != NULL )
		*height = high;
	return width;
}

static void cameraPanelDraw( GameWindow *window, WinInstanceData *instData )
{
	// the buttons draw themselves; their window is only there to hold them
}

/// a button of the menu's own dress, its words and its tip
static GameWindow *makeMenuButton( GameWindow *model, GameWindow *parent, const char *name, NameKeyType id,
	Int x, Int y, Int width, Int height, const UnicodeString &tooltip )
{
	WinInstanceData instData;
	instData.init();
	const WinInstanceData *look = model->winGetInstanceData();
	instData.m_style = look->m_style;
	for( Int i = 0; i < MAX_DRAW_DATA; i++ )
	{
		instData.m_enabledDrawData[ i ] = look->m_enabledDrawData[ i ];
		instData.m_disabledDrawData[ i ] = look->m_disabledDrawData[ i ];
		instData.m_hiliteDrawData[ i ] = look->m_hiliteDrawData[ i ];
	}
	instData.m_enabledText = look->m_enabledText;
	instData.m_disabledText = look->m_disabledText;
	instData.m_hiliteText = look->m_hiliteText;
	instData.m_imeCompositeText = look->m_imeCompositeText;
	instData.m_imageOffset = look->m_imageOffset;
	instData.m_font = look->m_font;
	instData.m_headerTemplateName = look->m_headerTemplateName;
	instData.m_tooltipDelay = look->m_tooltipDelay;
	instData.m_decoratedNameString = name;
	instData.m_id = id;
	if( tooltip.getLength() > 0 )
		instData.setTooltipText( tooltip );
	// the menu's buttons are hidden while they fade in; these come at once
	const UnsignedInt status = ( model->winGetStatus() & ~WIN_STATUS_HIDDEN ) | WIN_STATUS_ENABLED;
	GameWindow *button = TheWindowManager->gogoGadgetPushButton( parent, status, x, y, width, height, &instData,
		model->winGetFont(), FALSE );
	if( button != NULL )
		button->winSetFont( model->winGetFont() );
	return button;
}

/// the two say what pressing them does now
static void refreshCameraButtons( void )
{
	const Bool player = TheTacticalView != NULL && TheTacticalView->isMenuCameraPlayer();
	const Int labels = ( player ? 1 : 0 ) | ( theMenuHidden ? 2 : 0 );
	if( labels == theCameraLabels )
		return;
	theCameraLabels = labels;
	if( theCameraButton != NULL )
		GadgetButtonSetText( theCameraButton, menuButtonText( player ? CAMERA_GIVE_TEXT : CAMERA_TAKE_TEXT ) );
	if( theHideMenuButton != NULL )
		GadgetButtonSetText( theHideMenuButton, menuButtonText( theMenuHidden ? MENU_SHOW_TEXT : MENU_HIDE_TEXT ) );
}

static void setMenuHidden( Bool hidden )
{
	theMenuHidden = hidden;
	if( parentMainMenu != NULL )
		parentMainMenu->winHide( hidden );
	refreshCameraButtons();
	DEBUG_LOG(( "MAIN MENU: %s\n", hidden ? "Hide menu - the menu hidden, the camera's buttons stay" : "Show menu" ));
}

static void toggleMenuCamera( void )
{
	if( TheTacticalView == NULL )
		return;
	const Bool player = !TheTacticalView->isMenuCameraPlayer();
	// a drag or a turn under way ends with the switch, whoever has the camera after it
	if( TheLookAtTranslator != NULL )
		TheLookAtTranslator->resetModes();
	TheTacticalView->setMenuCameraPlayer( player );
	refreshCameraButtons();
	DEBUG_LOG(( "MAIN MENU: %s (%s)\n", player ? "Take control of the camera" : "Give control back to the camera",
		TheTacticalView->isMenuCameraPlayer() ? "the player has it" : "the tour has it" ));
}

static WindowMsgHandledType cameraPanelSystem( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	if( msg == GWM_DESTROY )
	{
		// the menu's layout went, and the buttons with it
		if( window == theCameraPanel )
		{
			theCameraPanel = NULL;
			theCameraButton = NULL;
			theHideMenuButton = NULL;
		}
		return MSG_HANDLED;
	}
	if( msg != GBM_SELECTED )
		return MSG_IGNORED;
	GameWindow *control = (GameWindow *)mData1;
	if( control == NULL )
		return MSG_IGNORED;
	const Int controlID = control->winGetWindowId();
	if( controlID == theCameraButtonID )
	{
		toggleMenuCamera();
		return MSG_HANDLED;
	}
	if( controlID == theHideMenuButtonID )
	{
		setMenuHidden( !theMenuHidden );
		return MSG_HANDLED;
	}
	return MSG_IGNORED;
}

static Int largerOf( Int a, Int b ) { return a > b ? a : b; }

/** MainMenuInit: the two buttons, left of the logo.  The menu's layout keeps its windows from one init to
	* the next (another screen pushed over it and popped), so they are made once a layout. */
static void makeCameraButtons( WindowLayout *layout )
{
	theMainMenuLayout = layout;
	theCameraPanelID = TheNameKeyGenerator->nameToKey( AsciiString( "MainMenu.wnd:MenuCameraPanel" ) );
	theCameraButtonID = TheNameKeyGenerator->nameToKey( AsciiString( "MainMenu.wnd:ButtonMenuCamera" ) );
	theHideMenuButtonID = TheNameKeyGenerator->nameToKey( AsciiString( "MainMenu.wnd:ButtonHideMenu" ) );
	theMenuHidden = FALSE;			// the init shows the whole layout
	theCameraLabels = -1;
	if( theCameraPanel != NULL && theCameraPanel->winGetLayout() == layout )
	{
		refreshCameraButtons();
		return;
	}

	GameWindow *model = buttonSinglePlayer;
	if( model == NULL || theMenuLogo == NULL || parentMainMenu == NULL || TheDisplay == NULL || layout == NULL )
		return;

	// the size of the words, with room either side and the ends of the menu's button picture
	GameFont *font = model->winGetFont();
	const Real scale = (Real)TheDisplay->getHeight() / 600.0f;
	Int textHeight = 0;
	Int cameraText = menuTextWidth( font, menuButtonText( CAMERA_TAKE_TEXT ), &textHeight );
	cameraText = largerOf( cameraText, menuTextWidth( font, menuButtonText( CAMERA_GIVE_TEXT ), NULL ) );
	Int menuText = menuTextWidth( font, menuButtonText( MENU_HIDE_TEXT ), NULL );
	menuText = largerOf( menuText, menuTextWidth( font, menuButtonText( MENU_SHOW_TEXT ), NULL ) );
	const Image *leftEnd = model->winGetEnabledImage( 0 );
	const Image *rightEnd = model->winGetEnabledImage( 6 );
	const Int ends = ( leftEnd != NULL ? leftEnd->getImageWidth() : 0 ) + ( rightEnd != NULL ? rightEnd->getImageWidth() : 0 );
	const Int room = REAL_TO_INT( 10.0f * scale );
	const Int cameraWidth = cameraText + ends + 2 * room;
	const Int menuWidth = menuText + ends + 2 * room;
	const Int cameraHeight = largerOf( REAL_TO_INT( 24.0f * scale ), textHeight + REAL_TO_INT( 8.0f * scale ) );
	const Int menuHeight = largerOf( REAL_TO_INT( 20.0f * scale ), textHeight + REAL_TO_INT( 6.0f * scale ) );
	const Int gap = REAL_TO_INT( 4.0f * scale );

	// left of the logo, its top with the logo's
	Int logoX, logoY, logoW, logoH;
	theMenuLogo->winGetScreenPosition( &logoX, &logoY );
	theMenuLogo->winGetSize( &logoW, &logoH );
	const Int panelWidth = largerOf( cameraWidth, menuWidth );
	const Int panelHeight = cameraHeight + gap + menuHeight;
	const Int panelX = logoX - REAL_TO_INT( 8.0f * scale ) - panelWidth;
	const Int panelY = logoY + REAL_TO_INT( 4.0f * scale );

	WinInstanceData panelData;
	panelData.init();
	panelData.m_decoratedNameString = "MainMenu.wnd:MenuCameraPanel";
	panelData.m_id = theCameraPanelID;
	// above the menu's own windows, so nothing of the menu brought forward later takes the buttons' clicks;
	// it is hidden whenever a screen, the options or a question is over the menu (updateCameraButtons)
	theCameraPanel = TheWindowManager->winCreate( NULL, WIN_STATUS_ENABLED | WIN_STATUS_ABOVE, panelX, panelY,
		panelWidth, panelHeight, cameraPanelSystem, &panelData );
	if( theCameraPanel == NULL )
		return;
	theCameraPanel->winSetDrawFunc( cameraPanelDraw );
	layout->addWindow( theCameraPanel );

	theCameraButton = makeMenuButton( model, theCameraPanel, "MainMenu.wnd:ButtonMenuCamera", theCameraButtonID,
		panelWidth - cameraWidth, 0, cameraWidth, cameraHeight,
		UnicodeString( u"Fly over the map yourself: drag with the right mouse button, turn with the middle one, zoom with the wheel." ) );
	theHideMenuButton = makeMenuButton( model, theCameraPanel, "MainMenu.wnd:ButtonHideMenu", theHideMenuButtonID,
		panelWidth - menuWidth, cameraHeight + gap, menuWidth, menuHeight, UnicodeString::TheEmptyString );
	refreshCameraButtons();
	DEBUG_LOG(( "MAIN MENU: the camera's buttons at %d,%d (%dx%d: %dx%d and %dx%d), the logo at %d,%d (%dx%d)\n",
		panelX, panelY, panelWidth, panelHeight, cameraWidth, cameraHeight, menuWidth, menuHeight, logoX, logoY, logoW, logoH ));
}

/** MainMenuUpdate: the buttons are there while the menu itself is in front with the map behind it - not
	* under another screen, the options or a question - and they say what they do. */
static void updateCameraButtons( void )
{
	if( theCameraPanel == NULL || theMainMenuLayout == NULL || TheShell == NULL )
		return;
	// the whole layout shown again (a new shell map) brought the menu back with it
	if( theMenuHidden && parentMainMenu != NULL && !parentMainMenu->winIsHidden() )
		theMenuHidden = FALSE;
	WindowLayout *options = TheShell->getOptionsLayout( FALSE );
	const Bool wanted = TheGameLogic != NULL && TheGameLogic->isInShellGame() && TheTacticalView != NULL
		&& TheShell->top() == theMainMenuLayout && !theMainMenuLayout->isHidden()
		&& ( options == NULL || options->isHidden() )
		&& ( TheWindowManager == NULL || !TheWindowManager->winHasModal() );
	if( theCameraPanel->winIsHidden() == wanted )
		theCameraPanel->winHide( !wanted );
	refreshCameraButtons();
}

/** The camera's input: the player flies the menu's camera and the menu is the screen in front (WindowXlat,
	* LookAtXlat, InGameUI's tilt keys). */
Bool MainMenu_cameraHasInput( void )
{
	if( TheTacticalView == NULL || !TheTacticalView->isMenuCameraPlayer() )
		return FALSE;
	if( TheGameLogic == NULL || !TheGameLogic->isInShellGame() || TheShell == NULL || !TheShell->isShellActive() )
		return FALSE;
	WindowLayout *top = TheShell->top();
	if( top == NULL || top != theMainMenuLayout || top->isHidden() )
		return FALSE;
	WindowLayout *options = TheShell->getOptionsLayout( FALSE );
	if( options != NULL && !options->isHidden() )
		return FALSE;
	if( TheWindowManager != NULL && TheWindowManager->winHasModal() )
		return FALSE;
	return TRUE;
}

//-------------------------------------------------------------------------------------------------
/** 2026-12-03: the shell's own picture test (ZH_REPLAY_AUTOTEST "62:1" - "62:2" for EA's stretch,
	* to set beside it - with any replay named): the game comes up on the main menu as it does for a player,
	* takes a picture of it, opens Solo Player and takes one of that, goes back, and quits.  With "61:N" the
	* room's own test runs instead, and "62:2" only gives it EA's stretched ruler. */
//-------------------------------------------------------------------------------------------------
static Int shellPictureTestValue( void )
{
	const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
	Int value = 0;
	for( const char *at = spec; at != NULL && *at; )
	{
		char *end = NULL;
		const unsigned long code = strtoul( at, &end, 10 );
		if( end == at )
			break;
		at = end;
		unsigned long number = 0;
		if( *at == ':' )
		{
			++at;
			number = strtoul( at, &end, 10 );
			if( end == at )
				break;
			at = end;
		}
		if( code == 61 )
			return 0;
		if( code == 62 )
			value = (Int)number;
		if( *at != ',' )
			break;
		++at;
	}
	return value;
}

Bool ShellPictureTest_wanted( void )
{
	return shellPictureTestValue() > 0;
}

static Int theShellTestStep = 0;
static UnsignedInt theShellTestNextAt = 0;

/// press a button of the main menu as a click does
static void shellTestPress( NameKeyType id, const char *what )
{
	GameWindow *button = TheWindowManager->winGetWindowFromId( parentMainMenu, id );
	if( button != NULL )
		TheWindowManager->winSendSystemMsg( parentMainMenu, GBM_SELECTED, (WindowMsgData)button, id );
	DEBUG_LOG(( "SHELL TEST: %s pressed (%s)\n", what, button != NULL ? "found" : "not found" ));
}

/// the screen-space rect of a main menu window, for the log
static void shellTestLogWindow( const char *name )
{
	GameWindow *win = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString( name ) ) );
	if( win == NULL )
	{
		DEBUG_LOG(( "SHELL TEST:   %s not found\n", name ));
		return;
	}
	Int x, y, w, h;
	win->winGetScreenPosition( &x, &y );
	win->winGetSize( &w, &h );
	DEBUG_LOG(( "SHELL TEST:   %s at %d,%d size %dx%d%s\n", name, x, y, w, h, win->winIsHidden() ? " (hidden)" : "" ));
}

/** 2026-12-03 (ui4): "62:3" tours the shell's other screens for pictures - the Exit dialog, every
	* page of the options, the Generals Challenge's screen and back (where the logo went missing) - pressing
	* their buttons as clicks do, wherever they are (a button tells its owner, as a gadget does). */
static GameWindow *shellTestFind( const char *name )
{
	return TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( AsciiString( name ) ) );
}

static void shellTestPressAny( const char *name )
{
	GameWindow *button = shellTestFind( name );
	if( button != NULL )
	{
		GameWindow *owner = button->winGetOwner();
		if( owner == NULL || owner == button )
			owner = button->winGetParent();
		TheWindowManager->winSendSystemMsg( owner, GBM_SELECTED, (WindowMsgData)button, button->winGetWindowId() );
	}
	DEBUG_LOG(( "SHELL TOUR: %s pressed (%s)\n", name, button != NULL ? "found" : "not found" ));
}

static void shellTestLogAny( const char *name )
{
	GameWindow *win = shellTestFind( name );
	if( win == NULL )
	{
		DEBUG_LOG(( "SHELL TOUR:   %s not found\n", name ));
		return;
	}
	Int x, y, w, h;
	win->winGetScreenPosition( &x, &y );
	win->winGetSize( &w, &h );
	Bool ancestorHidden = FALSE;
	for( GameWindow *up = win->winGetParent(); up != NULL; up = up->winGetParent() )
		if( up->winIsHidden() )
			ancestorHidden = TRUE;
	const Image *image = win->winGetEnabledImage( 0 );
	DEBUG_LOG(( "SHELL TOUR:   %s at %d,%d size %dx%d%s%s, image '%s'\n", name, x, y, w, h,
		win->winIsHidden() ? " (hidden)" : "", ancestorHidden ? " (a parent hidden)" : "",
		image != NULL ? image->getName().str() : "-" ));
}

enum ShellTourAction { TOUR_PICTURE, TOUR_PRESS_MAIN, TOUR_PRESS, TOUR_LOG, TOUR_LOAD_TITLE, TOUR_LOAD_LATER, TOUR_LOAD_GONE,
	TOUR_END };
/// the quick load's screen made over the menu for its picture (LoadScreen.cpp), until TOUR_LOAD_GONE
extern GameWindow *ShellGameLoadScreen_makeForPicture( Int which );
static GameWindow *theTourLoadScreen = NULL;
struct ShellTourStep { ShellTourAction action; const char *name; };
static const ShellTourStep TheShellTour[] =
{
	// the quick load's two looks first: the title after Escape on the intro, and the after-match picture
	{ TOUR_LOAD_TITLE, "the quick load's title" },
	{ TOUR_PICTURE, "q1 the quick load (title screen)" },
	{ TOUR_LOAD_GONE, "the quick load's title" },
	{ TOUR_LOAD_LATER, "the load picture after a match" },
	{ TOUR_PICTURE, "q2 the load picture after a match" },
	{ TOUR_LOAD_GONE, "the load picture after a match" },
	{ TOUR_LOG, "MainMenu.wnd:Logo" },
	{ TOUR_PICTURE, "t01 the main menu" },
	{ TOUR_PRESS_MAIN, "MainMenu.wnd:ButtonExit" },
	{ TOUR_LOG, "QuitMessageBox.wnd:MessageBoxParent" },
	{ TOUR_LOG, "QuitMessageBox.wnd:Logo" },
	{ TOUR_LOG, "QuitMessageBox.wnd:ButtonYes" },
	{ TOUR_LOG, "QuitMessageBox.wnd:ButtonNo" },
	{ TOUR_PICTURE, "t02 the Exit dialog" },
	{ TOUR_PRESS, "QuitMessageBox.wnd:ButtonNo" },
	{ TOUR_PRESS_MAIN, "MainMenu.wnd:ButtonOptions" },
	{ TOUR_PRESS, "OptionsMenu.wnd:TabDisplay" },
	{ TOUR_LOG, "OptionsMenu.wnd:OptionsMenuParent" },
	{ TOUR_LOG, "OptionsMenu.wnd:ComboBoxResolution" },
	{ TOUR_LOG, "OptionsMenu.wnd:ComboBoxFrameRateLimit" },
	{ TOUR_LOG, "OptionsMenu.wnd:ComboBoxRenderScale" },
	{ TOUR_LOG, "OptionsMenu.wnd:SliderGamma" },
	{ TOUR_LOG, "OptionsMenu.wnd:ValueGamma" },
	{ TOUR_LOG, "OptionsMenu.wnd:ButtonDefaults" },
	{ TOUR_LOG, "OptionsMenu.wnd:ButtonBack" },
	{ TOUR_LOG, "OptionsMenu.wnd:ButtonAccept" },
	{ TOUR_PICTURE, "t03 options Display" },
	{ TOUR_PRESS, "OptionsMenu.wnd:TabGraphics" },
	{ TOUR_PICTURE, "t04 options Graphics" },
	{ TOUR_PRESS, "OptionsMenu.wnd:TabEffects" },
	{ TOUR_PICTURE, "t05 options Effects" },
	{ TOUR_PRESS, "OptionsMenu.wnd:TabAudio" },
	{ TOUR_PICTURE, "t06 options Audio" },
	{ TOUR_PRESS, "OptionsMenu.wnd:TabControls" },
	{ TOUR_PICTURE, "t07 options Controls" },
	{ TOUR_PRESS, "OptionsMenu.wnd:TabInterface" },
	{ TOUR_PICTURE, "t08 options Interface" },
	{ TOUR_PRESS, "OptionsMenu.wnd:TabNetwork" },
	{ TOUR_PICTURE, "t09 options Network" },
	{ TOUR_PRESS, "OptionsMenu.wnd:TabHotkeys" },
	{ TOUR_LOG, "OptionsMenu.wnd:ButtonHotkeyChange" },
	{ TOUR_LOG, "OptionsMenu.wnd:ButtonHotkeyClear" },
	{ TOUR_LOG, "OptionsMenu.wnd:ButtonHotkeyDefault" },
	{ TOUR_PICTURE, "t10 options Hotkeys" },
	{ TOUR_PRESS, "OptionsMenu.wnd:TabProfiles" },
	{ TOUR_LOG, "OptionsMenu.wnd:TextEntryProfileName" },
	{ TOUR_PICTURE, "t11 options Profiles" },
	// Cancel, so nothing is written
	{ TOUR_PRESS, "OptionsMenu.wnd:ButtonBack" },
	// Solo Play, the Challenge's difficulties and back the way a player goes
	// (ui4b): no difficulty is picked, so the options keep the one last picked
	{ TOUR_PRESS_MAIN, "MainMenu.wnd:ButtonSinglePlayer" },
	{ TOUR_LOG, "MainMenu.wnd:Logo" },
	{ TOUR_PICTURE, "t12 Solo Play" },
	{ TOUR_PRESS_MAIN, "MainMenu.wnd:ButtonChallenge" },
	{ TOUR_LOG, "MainMenu.wnd:Logo" },
	{ TOUR_PICTURE, "t13 the Challenge's difficulties" },
	{ TOUR_PRESS_MAIN, "MainMenu.wnd:ButtonDiffBack" },
	{ TOUR_LOG, "MainMenu.wnd:Logo" },
	{ TOUR_PICTURE, "t14 back on Solo Play" },
	{ TOUR_PRESS_MAIN, "MainMenu.wnd:ButtonSingleBack" },
	{ TOUR_LOG, "MainMenu.wnd:Logo" },
	{ TOUR_PICTURE, "t15 back on the main menu" },
	{ TOUR_END, NULL },
};

static void shellTourUpdate( UnsignedInt now )
{
	const ShellTourStep &step = TheShellTour[ theShellTestStep ];
	UnsignedInt wait = 4000;
	switch( step.action )
	{
		case TOUR_PICTURE:
			DEBUG_LOG(( "SHELL TOUR: picture %s\n", step.name ));
			if( TheDisplay != NULL )
				TheDisplay->takeScreenShot();
			wait = 1500;
			break;
		case TOUR_PRESS_MAIN:
			shellTestPress( TheNameKeyGenerator->nameToKey( AsciiString( step.name ) ), step.name );
			break;
		case TOUR_PRESS:
			shellTestPressAny( step.name );
			break;
		case TOUR_LOG:
			shellTestLogAny( step.name );
			wait = 0;
			break;
		case TOUR_LOAD_TITLE:
		case TOUR_LOAD_LATER:
			theTourLoadScreen = ShellGameLoadScreen_makeForPicture( step.action == TOUR_LOAD_TITLE ? 1 : 2 );
			DEBUG_LOG(( "SHELL TOUR: %s made over the menu (%s)\n", step.name, theTourLoadScreen != NULL ? "made" : "not made" ));
			wait = 1500;
			break;
		case TOUR_LOAD_GONE:
			if( theTourLoadScreen != NULL )
				TheWindowManager->winDestroy( theTourLoadScreen );
			theTourLoadScreen = NULL;
			wait = 1000;
			break;
		default:
			DEBUG_LOG(( "SHELL TOUR: done; quitting\n" ));
			theShellTestStep = -1;
			if( TheGameEngine != NULL )
				TheGameEngine->setQuitting( TRUE );
			return;
	}
	theShellTestStep++;
	theShellTestNextAt = now + wait;
}

//-------------------------------------------------------------------------------------------------
/** (G30) "62:4": the menu's camera, as a player uses it.  The menu with its two new buttons; Take control;
	* the wheel, a right-button drag and a middle-button turn sent in as the mouse sends them, and the tilt
	* pushed past its flattest as the tilt keys push it; Hide menu and Show menu; Give control back, a
	* picture on the way back and one after it; once more, to see it does it twice.  The log has where the
	* tour was each second under the player's camera ("MENU CAMERA tour"). */
//-------------------------------------------------------------------------------------------------
static void menuCameraTestPress( GameWindow *button, const char *what )
{
	if( button != NULL && theCameraPanel != NULL )
		TheWindowManager->winSendSystemMsg( theCameraPanel, GBM_SELECTED, (WindowMsgData)button, button->winGetWindowId() );
	DEBUG_LOG(( "MENU CAMERA TEST: %s pressed (%s)\n", what, button != NULL ? "found" : "not found" ));
}

static void menuCameraTestMouse( GameMessage::Type type, Int x, Int y, Real wheel = 0.0f )
{
	ICoord2D pos;
	pos.x = x;
	pos.y = y;
	GameMessage *msg = TheMessageStream->appendMessage( type );
	msg->appendPixelArgument( pos );
	if( type == GameMessage::MSG_RAW_MOUSE_WHEEL )
		msg->appendRealArgument( wheel );
	msg->appendIntegerArgument( 0 );			// no modifier keys
	if( type != GameMessage::MSG_RAW_MOUSE_POSITION && type != GameMessage::MSG_RAW_MOUSE_WHEEL )
		msg->appendIntegerArgument( (Int)Clock_Milliseconds() );
}

static void menuCameraTestLogView( const char *when )
{
	if( TheTacticalView == NULL )
		return;
	Coord3D pos;
	TheTacticalView->getPosition( &pos );
	const Real DEGREES = PI / 180.0f;
	extern Real LookAt_clampPlayerPitch( Real pitch );
	DEBUG_LOG(( "MENU CAMERA TEST: %s - %s, look point %.0f,%.0f, heading %.1f, tilt %.1f degrees above the ground "
		"(the flattest the player may: %.1f), height %.0f, menu %s\n", when,
		TheTacticalView->isMenuCameraPlayer() ? "the player's camera" : "the tour's camera", pos.x, pos.y,
		TheTacticalView->getAngle() / DEGREES, TheGlobalData->m_cameraPitch - TheTacticalView->getPitch() / DEGREES,
		TheGlobalData->m_cameraPitch - LookAt_clampPlayerPitch( 10.0f ) / DEGREES, TheTacticalView->getHeightAboveGround(),
		theMenuHidden ? "hidden" : "shown" ));
}

static void menuCameraTestUpdate( UnsignedInt now )
{
	static Int s_moves = 0;
	const Int cx = TheDisplay->getWidth() / 2;
	const Int cy = TheDisplay->getHeight() / 2;
	UnsignedInt wait = 1500;
	Bool picture = FALSE;
	const char *name = NULL;
	switch( theShellTestStep )
	{
		case 0:
			shellTestLogAny( "MainMenu.wnd:Logo" );
			shellTestLogAny( "MainMenu.wnd:MenuCameraPanel" );
			shellTestLogAny( "MainMenu.wnd:ButtonMenuCamera" );
			shellTestLogAny( "MainMenu.wnd:ButtonHideMenu" );
			menuCameraTestLogView( "1 the menu" );
			picture = TRUE;
			name = "m01 the menu with the camera's two buttons";
			break;
		case 1:
			menuCameraTestPress( theCameraButton, "Take control of the camera" );
			wait = 1200;
			break;
		case 2:
			menuCameraTestLogView( "2 taken" );
			picture = TRUE;
			name = "m02 the player has the camera, the picture as it was";
			break;
		case 3:
			// the wheel, four notches out, over the middle of the map
			menuCameraTestMouse( GameMessage::MSG_RAW_MOUSE_POSITION, cx, cy );
			menuCameraTestMouse( GameMessage::MSG_RAW_MOUSE_WHEEL, cx, cy, -4.0f );
			wait = 1500;
			break;
		case 4:
			menuCameraTestLogView( "3 after the wheel" );
			// a right-button drag: pressed in the middle, then held a twentieth of the screen to the right for
			// half a second (the first test held a sixth for a second and a half, and went off the map)
			menuCameraTestMouse( GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_DOWN, cx, cy );
			s_moves = 0;
			wait = 0;
			break;
		case 5:
			menuCameraTestMouse( GameMessage::MSG_RAW_MOUSE_POSITION, cx + TheDisplay->getWidth() / 20, cy );
			if( ++s_moves < 15 )
			{
				theShellTestNextAt = now + 33;
				return;		// the same step again
			}
			menuCameraTestMouse( GameMessage::MSG_RAW_MOUSE_RIGHT_BUTTON_UP, cx + TheDisplay->getWidth() / 20, cy );
			wait = 800;
			break;
		case 6:
			menuCameraTestLogView( "4 after the right-button drag" );
			// a middle-button turn: pressed in the middle, dragged 150 pixels to the right in steps
			menuCameraTestMouse( GameMessage::MSG_RAW_MOUSE_MIDDLE_BUTTON_DOWN, cx, cy );
			s_moves = 0;
			wait = 0;
			break;
		case 7:
			menuCameraTestMouse( GameMessage::MSG_RAW_MOUSE_POSITION, cx + ( s_moves + 1 ) * 10, cy );
			if( ++s_moves < 15 )
			{
				theShellTestNextAt = now + 33;
				return;
			}
			menuCameraTestMouse( GameMessage::MSG_RAW_MOUSE_MIDDLE_BUTTON_UP, cx + 150, cy );
			wait = 800;
			break;
		case 8:
		{
			menuCameraTestLogView( "5 after the middle-button turn" );
			// the tilt keys pushed far past the flattest: it stops at 20 degrees
			extern Real LookAt_clampPlayerPitch( Real pitch );
			TheTacticalView->setPitch( LookAt_clampPlayerPitch( TheTacticalView->getPitch() + 1.0f ) );
			wait = 1200;
			break;
		}
		case 9:
			menuCameraTestLogView( "6 flown away, tilted as flat as it goes" );
			picture = TRUE;
			name = "m03 flown away with the wheel, a drag and a turn, tilted as flat as it goes";
			break;
		case 10:
			menuCameraTestPress( theHideMenuButton, "Hide menu" );
			wait = 1000;
			break;
		case 11:
			menuCameraTestLogView( "7 the menu hidden" );
			picture = TRUE;
			name = "m04 Hide menu: the menu gone, the two buttons there";
			break;
		case 12:
			menuCameraTestPress( theHideMenuButton, "Show menu" );
			wait = 1000;
			break;
		case 13:
			picture = TRUE;
			name = "m05 Show menu: the menu back";
			wait = 3000;		// the tour flies on underneath meanwhile
			break;
		case 14:
			menuCameraTestPress( theCameraButton, "Give control back to the camera" );
			wait = 500;
			break;
		case 15:
			picture = TRUE;
			name = "m06 on the way back to the tour";
			wait = 2500;
			break;
		case 16:
			menuCameraTestLogView( "8 back on the tour" );
			picture = TRUE;
			name = "m07 back on the tour, where it is now";
			wait = 3000;
			break;
		case 17:
			menuCameraTestPress( theCameraButton, "Take control of the camera (again)" );
			wait = 1200;
			break;
		case 18:
			menuCameraTestLogView( "9 taken again" );
			picture = TRUE;
			name = "m08 taken a second time";
			break;
		case 19:
			menuCameraTestPress( theCameraButton, "Give control back to the camera (again)" );
			wait = 3000;
			break;
		case 20:
			menuCameraTestLogView( "10 back on the tour again" );
			picture = TRUE;
			name = "m09 back on the tour a second time";
			break;
		default:
			DEBUG_LOG(( "MENU CAMERA TEST: done; quitting\n" ));
			theShellTestStep = -1;
			if( TheGameEngine != NULL )
				TheGameEngine->setQuitting( TRUE );
			return;
	}
	if( picture && TheDisplay != NULL )
	{
		DEBUG_LOG(( "MENU CAMERA TEST: picture %s\n", name ));
		TheDisplay->takeScreenShot();
	}
	theShellTestStep++;
	theShellTestNextAt = now + wait;
}

/** (G394) "62:11": the menu left alone while its tour flies.  "900033:M" the first picture at that many milliseconds of the tour, "900034:M" from
	* one to the next, "900036:N" so many; "900038:S" quits at that second of it (or a second after the last picture).  "900032:S" begins the
	* menu's clock at second S, the scripts' own set pieces at their first step as ever (W3DDisplay.cpp).  "900039:S" measures the menu's
	* pictures from second S on, "900028:S" seconds of them: what each costs part by part, what the cores share of it (PROFILE RENDER, PROFILE
	* FORK), and the main thread's samples (PROFILE SAMPLE). */
static void menuTourTestUpdate( void )
{
	extern void GameEngine_startReplaySampler( void );
	extern void GameEngine_stopReplaySampler( const char *phase );
	extern void GameEngine_startProfileFrameStats( void );
	extern void GameEngine_reportProfileFrameStats( void );
	static double s_measureFrom = -1.0, s_measureFor = 0.0;
	static Int s_measure = 0;		// 1: waiting for its second, 2: at it, 3: done
	extern Bool W3DDisplay_menuClock( double *seconds, double *animations );
	extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );
	static double s_next = -1.0, s_every = 1.0, s_quit = 0.0;
	static Int s_left = -1;
	double seconds, animations;
	if( !W3DDisplay_menuClock( &seconds, &animations ) )
		return;
	if( s_left < 0 )
	{
		std::vector< UnsignedInt > values;
		s_left = GameLogic_autoTestCode( 900036, &values ) && !values.empty() ? (Int)values.back() : 0;
		values.clear();
		s_next = GameLogic_autoTestCode( 900033, &values ) && !values.empty() ? values.back() * 0.001 : 0.0;
		values.clear();
		s_every = GameLogic_autoTestCode( 900034, &values ) && !values.empty() ? values.back() * 0.001 : 1.0;
		values.clear();
		s_quit = GameLogic_autoTestCode( 900038, &values ) && !values.empty() ? (double)values.back() : s_next + ( s_left > 0 ? s_left - 1 : 0 ) * s_every + 1.0;
		values.clear();
		if( GameLogic_autoTestCode( 900039, &values ) && !values.empty() )
		{
			s_measure = 1;
			s_measureFrom = values.back();
			values.clear();
			s_measureFor = GameLogic_autoTestCode( 900028, &values ) && !values.empty() ? values.back() : 20.0;
		}
	}
	if( s_measure == 1 && seconds >= s_measureFrom )
	{
		s_measure = 2;
		DEBUG_LOG(( "MENU TOUR TEST: measured from %.3f s of the tour for %.0f s\n", seconds, s_measureFor ));
		GameEngine_startProfileFrameStats();
		GameEngine_startReplaySampler();
	}
	else if( s_measure == 2 && seconds >= s_measureFrom + s_measureFor )
	{
		s_measure = 3;
		GameEngine_stopReplaySampler( "the menu" );
		GameEngine_reportProfileFrameStats();
		DEBUG_LOG(( "MENU TOUR TEST: measured until %.3f s\n", seconds ));
	}
	if( s_left > 0 && seconds >= s_next )
	{
		DEBUG_LOG(( "MENU TOUR TEST: a picture at %.3f s of the tour, %.3f of the animations\n", seconds, animations ));
		TheDisplay->takeScreenShot();
		--s_left;
		s_next += s_every;
	}
	if( s_left == 0 && seconds >= s_quit )
	{
		DEBUG_LOG(( "MENU TOUR TEST: done at %.3f s; quitting\n", seconds ));
		theShellTestStep = -1;
		if( TheGameEngine != NULL )
			TheGameEngine->setQuitting( TRUE );
	}
}

/** (G442) "62:12": the menu's map looked at from places of the test's choosing, the camera taken as a player takes it.  "menu-look.txt" beside the game says
	* where, one line a picture:  the menu clock's second (0: at once), where the camera looks (x y), how high it is over the ground, its heading and
	* its tilt under the horizon in degrees, and a name for the log.  The game quits after the last. */
struct MenuLook
{
	Real second, x, y, height, heading, below;
	char name[ 80 ];
};
static void menuLookTestUpdate( UnsignedInt now )
{
	extern Bool W3DDisplay_menuClock( double *seconds, double *animations );
	static std::vector< MenuLook > s_looks;
	static size_t s_next = 0;
	static Int s_stage = 0;		// 0: the file, 1: the camera taken, 2: a place set, 3: its picture
	double seconds = 0.0, animations = 0.0;
	switch( s_stage )
	{
		case 0:
		{
			FILE *file = fopen( "menu-look.txt", "r" );
			char line[ 256 ];
			while( file != NULL && fgets( line, sizeof( line ), file ) != NULL )
			{
				MenuLook look;
				look.name[ 0 ] = 0;
				if( sscanf( line, "%f %f %f %f %f %f %79[^\r\n]", &look.second, &look.x, &look.y, &look.height, &look.heading, &look.below, look.name ) >= 6 )
					s_looks.push_back( look );
			}
			if( file != NULL )
				fclose( file );
			DEBUG_LOG(( "MENU LOOK TEST: %d places\n", (Int)s_looks.size() ));
			menuCameraTestPress( theCameraButton, "Take control of the camera" );
			menuCameraTestPress( theHideMenuButton, "Hide menu" );
			s_stage = 2;
			theShellTestNextAt = now + 1500;
			return;
		}
		case 2:
			if( s_next >= s_looks.size() )
			{
				DEBUG_LOG(( "MENU LOOK TEST: done; quitting\n" ));
				theShellTestStep = -1;
				if( TheGameEngine != NULL )
					TheGameEngine->setQuitting( TRUE );
				return;
			}
			else
			{
				const MenuLook &look = s_looks[ s_next ];
				Coord3D place;
				place.x = look.x;
				place.y = look.y;
				place.z = 0.0f;
				TheTacticalView->setAngle( look.heading * PI / 180.0f );
				TheTacticalView->setPitch( ( TheGlobalData->m_cameraPitch - look.below ) * PI / 180.0f );
				TheTacticalView->setHeightAboveGround( look.height );
				TheTacticalView->lookAt( &place );
				if( look.second > 0.0f && W3DDisplay_menuClock( &seconds, &animations ) && seconds < look.second - 1.0 )
					return;		// held there until its second is near
				s_stage = 3;
				theShellTestNextAt = now + 900;
			}
			return;
		default:
		{
			const MenuLook &look = s_looks[ s_next ];
			if( W3DDisplay_menuClock( &seconds, &animations ) && look.second > 0.0f && seconds < look.second )
				return;
			menuCameraTestLogView( look.name );
			DEBUG_LOG(( "MENU LOOK TEST: picture %d, %s, at %.2f s of the menu's clock (%.2f of the animations), %d particles\n", (Int)s_next + 1, look.name,
				seconds, animations, TheParticleSystemManager != NULL ? TheParticleSystemManager->getParticleCount() : 0 ));
			TheDisplay->takeScreenShot();
			++s_next;
			s_stage = 2;
			theShellTestNextAt = now + 200;
			return;
		}
	}
}

/** (G31) "62:5": a match that opens with its intro film - Granger's Mirror Madness Level 3, started as the
	* menu starts a map (setupGameStart's own start: the fade, then doGameStart), on Hard as Mirror Madness
	* always is.  GameLogic.cpp takes the pictures through the film and one after it, then quits
	* (GameLogic_introFilmHoldsLogic). */
static void introFilmTestStart( Int mode )
{
	extern void GameLogic_introFilmTest( Int mode );
	theShellTestStep = -1;
	GameLogic_introFilmTest( mode );
	TheCampaignManager->setGameDifficulty( DIFFICULTY_HARD );
	TheScriptEngine->setGlobalDifficulty( DIFFICULTY_HARD );
	DEBUG_LOG(( "SHELL TEST: 62:%d starts Granger's Mirror Madness Level 3 %s\n", mode,
		mode == 6 ? "to watch the computer bases build (G32)" : "for its intro film" ));
	startGame = TRUE;
	TheWritableGlobalData->m_pendingFile = "Maps\\GC_AirGeneral_MirrorMadness3\\GC_AirGeneral_MirrorMadness3.map";
	TheShell->reverseAnimatewindow();
	TheTransitionHandler->setGroup( "FadeWholeScreen" );
}

//-------------------------------------------------------------------------------------------------
/** (2026-12-13 MMB) "62:7": the Mirror Madness badge as a player meets it, its pictures taken on the badge's
	* own frames (MirrorMadnessBadge_testPicture): Solo Play with the mouse on CHALLENGE, CHALLENGE (move 1), MIRROR
	* MADNESS (move 2), the mouse on level 2, 3, 1 and 2, Back (move 3), Back (move 4); then the game quits.  The log
	* has the frame each picture shows ("MM BADGE TEST").
	* (G46) The EEVEE renders: first the cache made (the first run after a new render), Solo Play's icon without the
	* mouse too, the openings' held last frames; after move 4 CHALLENGE again and EASY: the Challenge exit, a series
	* of pictures the badge takes itself (the menu goes as it flies), and the badge quits the game after them.
	* "62:8": to Mirror Madness, the mouse on level 3, a click on it: the level's exit.
	* (G46b) "62:9": the three levels and their exits in one run - each level standing on its loop frame 1 and then its
	* exit, Back on the general pick to come back to the menu between them. */
//-------------------------------------------------------------------------------------------------
enum BadgeTourAction { BT_PRESS, BT_HOVER, BT_PICTURE, BT_BADGE, BT_WAIT, BT_WAIT_IDLE, BT_WAIT_WARM, BT_SERIES, BT_END_SERIES,
	BT_SERIES_STAY, BT_WAIT_SERIES, BT_MARK_MENU, BT_PRESS_ANY, BT_WAIT_MENU, BT_END };
struct BadgeTourStep { BadgeTourAction action; const char *name; Int what; Int value; };
static const BadgeTourStep TheBadgeTour[] =
{
	{ BT_WAIT, NULL, 0, 1000 },
	{ BT_WAIT_WARM, NULL, 0, 0 },
	{ BT_PRESS, "MainMenu.wnd:ButtonSinglePlayer", 0, 0 },
	{ BT_WAIT, NULL, 0, 2500 },
	{ BT_PICTURE, "b01 Solo Play, its Challenge icon (move 4 frame 34)", 0, 0 },
	{ BT_HOVER, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT, NULL, 0, 2500 },
	{ BT_PICTURE, "b02 Solo Play, the mouse on CHALLENGE (move 1 frame 1)", 0, 0 },
	{ BT_PRESS, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_BADGE, "b03 move 1 frame 1", MMB_TEST_MOVE, 1 },
	{ BT_BADGE, "b04 move 1 frame 30", MMB_TEST_MOVE, 30 },
	{ BT_BADGE, "b05 move 1 frame 50 (explosion)", MMB_TEST_MOVE, 50 },
	{ BT_BADGE, "b06 move 1 frame 60 (its last)", MMB_TEST_MOVE, 60 },
	{ BT_WAIT_IDLE, NULL, 0, 0 },
	{ BT_PICTURE, "b07 the Challenge just after move 1 (its emblem, the explosion going on)", 0, 0 },
	{ BT_WAIT, NULL, 0, 4500 },
	{ BT_PICTURE, "b08 the Challenge, still (move 1 frame 60)", 0, 0 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorMadness", 0, 0 },
	{ BT_BADGE, "b09 move 2 frame 1", MMB_TEST_MOVE, 1 },
	{ BT_BADGE, "b10 move 2 frame 20", MMB_TEST_MOVE, 20 },
	{ BT_BADGE, "b11 move 2 frame 38 (covering the screen)", MMB_TEST_MOVE, 38 },
	{ BT_BADGE, "b12 move 2 frame 46 (the Mirror Madness panel under it)", MMB_TEST_MOVE, 46 },
	{ BT_BADGE, "b13 move 2 frame 81", MMB_TEST_MOVE, 81 },
	{ BT_BADGE, "b14 move 2 frame 150", MMB_TEST_MOVE, 150 },
	{ BT_BADGE, "b15 move 2 frame 209", MMB_TEST_MOVE, 209 },
	{ BT_BADGE, "b16 Level 1", MMB_TEST_LEVEL, 1 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel2", 0, 0 },
	{ BT_BADGE, "b17 Q3 opening frame 12", MMB_TEST_OPENING, 312 },
	{ BT_BADGE, "b18 Q3 opening frame 23 (its last, held)", MMB_TEST_OPENING, 323 },
	{ BT_BADGE, "b19 Level 2", MMB_TEST_LEVEL, 2 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel3", 0, 0 },
	{ BT_BADGE, "b20 Q4 opening frame 12", MMB_TEST_OPENING, 412 },
	{ BT_BADGE, "b21 Q4 opening frame 23 (its last, held)", MMB_TEST_OPENING, 423 },
	{ BT_BADGE, "b22 Level 3", MMB_TEST_LEVEL, 3 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel1", 0, 0 },
	{ BT_BADGE, "b23 Q4 closing frame 12", MMB_TEST_CLOSING, 412 },
	{ BT_BADGE, "b24 Q3 closing frame 12", MMB_TEST_CLOSING, 312 },
	{ BT_BADGE, "b25 Level 1 again", MMB_TEST_LEVEL, 1 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel2", 0, 0 },
	{ BT_BADGE, "b26 Level 2 again", MMB_TEST_LEVEL, 2 },
	{ BT_WAIT, NULL, 0, 1000 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorBack", 0, 0 },
	{ BT_BADGE, "b27 move 3 (from Level 2) frame 1", MMB_TEST_MOVE, 1 },
	{ BT_BADGE, "b28 move 3 frame 54 (covering the screen)", MMB_TEST_MOVE, 54 },
	{ BT_BADGE, "b29 move 3 frame 62 (the Challenge panel under it)", MMB_TEST_MOVE, 62 },
	{ BT_BADGE, "b30 move 3 frame 112", MMB_TEST_MOVE, 112 },
	{ BT_WAIT_IDLE, NULL, 0, 0 },
	{ BT_PICTURE, "b31 the Challenge just after move 3 (the explosion going on)", 0, 0 },
	{ BT_WAIT, NULL, 0, 4500 },
	{ BT_PICTURE, "b32 the Challenge, still", 0, 0 },
	{ BT_PRESS, "MainMenu.wnd:ButtonDiffBack", 0, 0 },
	{ BT_BADGE, "b33 move 4 frame 1", MMB_TEST_MOVE, 1 },
	{ BT_BADGE, "b34 move 4 frame 17", MMB_TEST_MOVE, 17 },
	{ BT_BADGE, "b35 move 4 frame 34 (its last)", MMB_TEST_MOVE, 34 },
	{ BT_WAIT_IDLE, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PICTURE, "b36 Solo Play after move 4 (its icon)", 0, 0 },
	{ BT_HOVER, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT_IDLE, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 1000 },
	{ BT_PICTURE, "b37 the Challenge again, its explosion going on", 0, 0 },
	{ BT_SERIES, "b38 the Challenge exit (EASY)", MMB_MOVE_EXIT_CHALLENGE, 0 },
	{ BT_PRESS, "MainMenu.wnd:ButtonEasy", 0, 0 },
	{ BT_END_SERIES, NULL, 0, 0 },
};
static const BadgeTourStep TheLevelExitTour[] =
{
	{ BT_WAIT, NULL, 0, 1000 },
	{ BT_WAIT_WARM, NULL, 0, 0 },
	{ BT_PRESS, "MainMenu.wnd:ButtonSinglePlayer", 0, 0 },
	{ BT_WAIT, NULL, 0, 2500 },
	{ BT_HOVER, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT_IDLE, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorMadness", 0, 0 },
	{ BT_BADGE, "c01 Level 1", MMB_TEST_LEVEL, 1 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel3", 0, 0 },
	{ BT_BADGE, "c02 Level 3", MMB_TEST_LEVEL, 3 },
	{ BT_WAIT, NULL, 0, 2000 },
	{ BT_PICTURE, "c03 Level 3, its arrows going", 0, 0 },
	{ BT_SERIES, "c04 the Level 3 exit", MMB_MOVE_EXIT_LEVEL, 1 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorLevel3", 0, 0 },
	{ BT_END_SERIES, NULL, 0, 0 },
};
/// (G46b) "62:9": the three levels and their exits
static const BadgeTourStep TheLevelExitsTour[] =
{
	{ BT_WAIT, NULL, 0, 1000 },
	{ BT_WAIT_WARM, NULL, 0, 0 },
	// Level 1 and its exit
	{ BT_PRESS, "MainMenu.wnd:ButtonSinglePlayer", 0, 0 },
	{ BT_WAIT, NULL, 0, 2500 },
	{ BT_HOVER, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT_IDLE, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorMadness", 0, 0 },
	{ BT_BADGE, "d01 Level 1", MMB_TEST_LEVEL, 1 },
	{ BT_WAIT, NULL, 0, 1000 },
	{ BT_BADGE, "d02 Level 1 on loop frame 1", MMB_TEST_LOOP, 101 },
	{ BT_SERIES_STAY, "d03 the Level 1 exit", MMB_MOVE_EXIT_LEVEL, 2 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorLevel1", 0, 0 },
	{ BT_WAIT_SERIES, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_MARK_MENU, NULL, 0, 0 },
	{ BT_PRESS_ANY, "ChallengeMenu.wnd:ButtonBack", 0, 0 },
	{ BT_WAIT_MENU, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 3000 },
	// Level 2 and its exit
	{ BT_PRESS, "MainMenu.wnd:ButtonSinglePlayer", 0, 0 },
	{ BT_WAIT, NULL, 0, 2500 },
	{ BT_PICTURE, "d04 Solo Play again after an exit (its Challenge icon back)", 0, 0 },
	{ BT_HOVER, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT_IDLE, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorMadness", 0, 0 },
	{ BT_BADGE, "d05 Level 1", MMB_TEST_LEVEL, 1 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel2", 0, 0 },
	{ BT_BADGE, "d06 Q3 opening frame 23 (its last, held)", MMB_TEST_OPENING, 323 },
	{ BT_BADGE, "d07 Level 2", MMB_TEST_LEVEL, 2 },
	{ BT_WAIT, NULL, 0, 1000 },
	{ BT_BADGE, "d08 Level 2 on loop frame 1", MMB_TEST_LOOP, 201 },
	{ BT_SERIES_STAY, "d09 the Level 2 exit", MMB_MOVE_EXIT_LEVEL, 3 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorLevel2", 0, 0 },
	{ BT_WAIT_SERIES, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_MARK_MENU, NULL, 0, 0 },
	{ BT_PRESS_ANY, "ChallengeMenu.wnd:ButtonBack", 0, 0 },
	{ BT_WAIT_MENU, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 3000 },
	// Level 3 and its exit
	{ BT_PRESS, "MainMenu.wnd:ButtonSinglePlayer", 0, 0 },
	{ BT_WAIT, NULL, 0, 2500 },
	{ BT_HOVER, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT_IDLE, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorMadness", 0, 0 },
	{ BT_BADGE, "d10 Level 1", MMB_TEST_LEVEL, 1 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel3", 0, 0 },
	{ BT_BADGE, "d11 Q4 opening frame 23 (its last, held)", MMB_TEST_OPENING, 423 },
	{ BT_BADGE, "d12 Level 3", MMB_TEST_LEVEL, 3 },
	{ BT_WAIT, NULL, 0, 1000 },
	{ BT_BADGE, "d13 Level 3 on loop frame 1", MMB_TEST_LOOP, 301 },
	{ BT_SERIES, "d14 the Level 3 exit", MMB_MOVE_EXIT_LEVEL, 1 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorLevel3", 0, 0 },
	{ BT_END_SERIES, NULL, 0, 0 },
};
/** (G78) "62:10": the independent quarters - Level 1 to 3 (Q3 and Q4 opening at once, the shield in three parts), 3 to 1
	* (both closing), a turn round on the spot, the arrow's rewind and the mouse back during it (nothing closes), Back (the
	* hurry, then move 3), and the Level 3 click: the table's fly-out */
static const BadgeTourStep TheQuartersTour[] =
{
	{ BT_WAIT, NULL, 0, 1000 },
	{ BT_WAIT_WARM, NULL, 0, 0 },
	{ BT_PRESS, "MainMenu.wnd:ButtonSinglePlayer", 0, 0 },
	{ BT_WAIT, NULL, 0, 2500 },
	{ BT_HOVER, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonChallenge", 0, 0 },
	{ BT_WAIT_IDLE, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorMadness", 0, 0 },
	{ BT_BADGE, "e01 Level 1", MMB_TEST_LEVEL, 1 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel3", 0, 0 },
	{ BT_BADGE, "e02 Level 1 to 3: Q3 and Q4 opening at once (Q3 frame 8, the shield in three parts)", MMB_TEST_OPENING, 308 },
	{ BT_BADGE, "e03 Level 1 to 3: Q3 frame 16", MMB_TEST_OPENING, 316 },
	{ BT_BADGE, "e04 Level 3", MMB_TEST_LEVEL, 3 },
	{ BT_WAIT, NULL, 0, 1200 },
	{ BT_PICTURE, "e05 Level 3, its arrows going on their own clocks", 0, 0 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel1", 0, 0 },
	{ BT_BADGE, "e06 Level 3 to 1: Q3 and Q4 closing at once (Q3 8 frames in)", MMB_TEST_CLOSING, 308 },
	{ BT_BADGE, "e07 Level 1 again", MMB_TEST_LEVEL, 1 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel2", 0, 0 },
	{ BT_BADGE, "e08 Q3 opening frame 10", MMB_TEST_OPENING, 310 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel1", 0, 0 },
	{ BT_BADGE, "e09 Q3 turned round on the spot: closing (16 frames in)", MMB_TEST_CLOSING, 316 },
	{ BT_BADGE, "e10 Level 1", MMB_TEST_LEVEL, 1 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel2", 0, 0 },
	{ BT_BADGE, "e11 Level 2", MMB_TEST_LEVEL, 2 },
	{ BT_WAIT, NULL, 0, 700 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel1", 0, 0 },
	{ BT_BADGE, "e12 Q3's arrow hurrying to loop frame 1 before it closes", MMB_TEST_REWIND, 3 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel2", 0, 0 },
	{ BT_BADGE, "e13 Level 2 (the mouse back in time: nothing closed)", MMB_TEST_LEVEL, 2 },
	{ BT_WAIT, NULL, 0, 700 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorBack", 0, 0 },
	{ BT_BADGE, "e14 move 3 (from Level 2) frame 1", MMB_TEST_MOVE, 1 },
	{ BT_BADGE, "e15 move 3 frame 30", MMB_TEST_MOVE, 30 },
	{ BT_WAIT_IDLE, NULL, 0, 0 },
	{ BT_WAIT, NULL, 0, 1500 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorMadness", 0, 0 },
	{ BT_BADGE, "e16 Level 1", MMB_TEST_LEVEL, 1 },
	{ BT_HOVER, "MainMenu.wnd:ButtonMirrorLevel3", 0, 0 },
	{ BT_BADGE, "e17 Level 3", MMB_TEST_LEVEL, 3 },
	{ BT_WAIT, NULL, 0, 1000 },
	{ BT_SERIES, "e18 the Level 3 fly-out", MMB_MOVE_EXIT_LEVEL, 4 },
	{ BT_PRESS, "MainMenu.wnd:ButtonMirrorLevel3", 0, 0 },
	{ BT_END_SERIES, NULL, 0, 0 },
};
/// (G46) the exits' series: the frames pictured (their clips' own numbers)
static const Int TheBadgeSeries[][6] =
{
	{ 61, 66, 72, 78, 84, 90 },			// the Challenge exit
	{ 271, 276, 282, 288, 294, 300 },	// Level 3's exit
	{ 1, 6, 12, 18, 24, 30 },			// (G46b) Level 1's exit
	{ 136, 141, 147, 153, 159, 165 },	// (G46b) Level 2's exit
	{ 1, 8, 13, 18, 24, 30 },			// (G78) the table's fly-out (its frames 1-30)
};
static Int theBadgeTourMenuMark = 0;
static Bool theBadgeTourWaiting = FALSE;
static UnsignedInt theBadgeTourAsked = 0;
static UnsignedInt theBadgeTourWarmFrom = 0;

static void badgeTourUpdate( UnsignedInt now )
{
	const BadgeTourStep *tour = shellPictureTestValue() == 10 ? TheQuartersTour : shellPictureTestValue() == 9 ? TheLevelExitsTour
		: shellPictureTestValue() == 8 ? TheLevelExitTour : TheBadgeTour;
	if( theBadgeTourWaiting )
	{
		const Bool taken = MirrorMadnessBadge_testPictureTaken();
		if( !taken && now - theBadgeTourAsked < 20000 )
			return;
		if( !taken )
			DEBUG_LOG(( "BADGE TOUR: %s was not taken in 20 s; on with the tour\n", tour[ theShellTestStep ].name ));
		theBadgeTourWaiting = FALSE;
		theShellTestStep++;
		theShellTestNextAt = now;
		return;
	}
	const BadgeTourStep &step = tour[ theShellTestStep ];
	UnsignedInt wait = 0;
	switch( step.action )
	{
		case BT_PRESS:
			shellTestPress( TheNameKeyGenerator->nameToKey( AsciiString( step.name ) ), step.name );
			break;
		case BT_HOVER:
		{
			const NameKeyType id = TheNameKeyGenerator->nameToKey( AsciiString( step.name ) );
			GameWindow *button = TheWindowManager->winGetWindowFromId( parentMainMenu, id );
			if( button != NULL )
				TheWindowManager->winSendSystemMsg( parentMainMenu, GBM_MOUSE_ENTERING, (WindowMsgData)button, id );
			DEBUG_LOG(( "BADGE TOUR: the mouse on %s (%s)\n", step.name, button != NULL ? "found" : "not found" ));
			break;
		}
		case BT_PICTURE:
			DEBUG_LOG(( "BADGE TOUR: picture %s\n", step.name ));
			MirrorMadnessBadge_testLog( step.name );
			if( TheDisplay != NULL )
				TheDisplay->takeScreenShot();
			wait = 1000;
			break;
		case BT_BADGE:
			MirrorMadnessBadge_testPicture( step.name, step.what, step.value );
			theBadgeTourWaiting = TRUE;
			theBadgeTourAsked = now;
			return;
		case BT_WAIT:
			wait = (UnsignedInt)step.value;
			break;
		case BT_WAIT_IDLE:
			if( MirrorMadnessBadge_busy() )
				return;
			break;
		case BT_WAIT_WARM:
			// (G46) the badge's cache made first (the first run after a new render), five minutes at most
			if( theBadgeTourWarmFrom == 0 )
				theBadgeTourWarmFrom = now;
			if( !MirrorMadnessBadge_testWarm() && now - theBadgeTourWarmFrom < 300000 )
				return;
			DEBUG_LOG(( "BADGE TOUR: the cache %s after %.1f s\n", MirrorMadnessBadge_testWarm() ? "is made" : "is still not made",
				(now - theBadgeTourWarmFrom) / 1000.0f ));
			wait = 1000;
			break;
		case BT_SERIES:
			MirrorMadnessBadge_testSeries( step.name, step.what, TheBadgeSeries[ step.value ], 6, TRUE );
			break;
		case BT_SERIES_STAY:
			// (G46b) a series the game goes on after
			MirrorMadnessBadge_testSeries( step.name, step.what, TheBadgeSeries[ step.value ], 6, FALSE );
			theBadgeTourAsked = now;
			break;
		case BT_WAIT_SERIES:
			// (G46b) the menu updates under the general pick too: the series' pictures are all in first (a minute at most)
			if( !MirrorMadnessBadge_testSeriesDone() && now - theBadgeTourAsked < 60000 )
				return;
			break;
		case BT_MARK_MENU:
			theBadgeTourMenuMark = theMainMenuInits;
			theBadgeTourAsked = now;
			break;
		case BT_PRESS_ANY:
			shellTestPressAny( step.name );
			break;
		case BT_WAIT_MENU:
			// (G46b) the main menu up again (MainMenuInit has run since the mark), half a minute at most
			if( theMainMenuInits <= theBadgeTourMenuMark && now - theBadgeTourAsked < 30000 )
				return;
			DEBUG_LOG(( "BADGE TOUR: the main menu is %s\n", theMainMenuInits > theBadgeTourMenuMark ? "up again" : "NOT up again in 30 s" ));
			break;
		case BT_END_SERIES:
			// (G46) the menu goes with the exit: the badge takes the series' pictures and quits the game itself
			DEBUG_LOG(( "BADGE TOUR: the rest is the badge's own series; it quits the game\n" ));
			theShellTestStep = -1;
			return;
		default:
			MirrorMadnessBadge_testLog( "the end of the tour" );
			DEBUG_LOG(( "BADGE TOUR: done; quitting\n" ));
			theShellTestStep = -1;
			if( TheGameEngine != NULL )
				TheGameEngine->setQuitting( TRUE );
			return;
	}
	theShellTestStep++;
	theShellTestNextAt = now + wait;
}

static void shellPictureTestUpdate( void )
{
	if( theShellTestStep >= 0 && shellPictureTestValue() == 11 )		// (G394) the tour, by its own clock
	{
		menuTourTestUpdate();
		return;
	}
	if( theShellTestStep < 0 || !ShellPictureTest_wanted() )
		return;
	const UnsignedInt now = Clock_Milliseconds();
	if( theShellTestNextAt == 0 )
	{
		theShellTestNextAt = now + 9000;		// the shell map and the menu's own entrance first
		DEBUG_LOG(( "SHELL TEST: the main menu is up, %dx%d, %s\n", TheDisplay->getWidth(), TheDisplay->getHeight(),
			shellPictureTestValue() == 2 ? "EA's stretch" : "keeping shapes" ));
		return;
	}
	if( now < theShellTestNextAt )
		return;
	if( shellPictureTestValue() == 3 )
	{
		shellTourUpdate( now );
		return;
	}
	if( shellPictureTestValue() == 5 || shellPictureTestValue() == 6 )		// (G31) a match's intro film; (G32) its AI bases
	{
		introFilmTestStart( shellPictureTestValue() );
		return;
	}
	if( shellPictureTestValue() == 12 )		// (G442) any place of its map
	{
		menuLookTestUpdate( now );
		return;
	}
	if( shellPictureTestValue() == 4 )		// (G30) the menu's camera
	{
		menuCameraTestUpdate( now );
		return;
	}
	if( shellPictureTestValue() >= 7 && shellPictureTestValue() <= 10 )		// (MMB) the Mirror Madness badge; (G46) a level's exit, (G46b) all three; (G78) the quarters
	{
		badgeTourUpdate( now );
		return;
	}
	Bool picture = FALSE;
	switch( theShellTestStep )
	{
		case 0:
			DEBUG_LOG(( "SHELL TEST: 1 the main menu\n" ));
			shellTestLogWindow( "MainMenu.wnd:MainMenuRuler" );
			shellTestLogWindow( "MainMenu.wnd:Logo" );
			shellTestLogWindow( "MainMenu.wnd:MapBorder2" );
			shellTestLogWindow( "MainMenu.wnd:ButtonSinglePlayer" );
			picture = TRUE;
			break;
		case 1:
			shellTestPress( buttonSinglePlayerID, "Solo Player" );
			break;
		case 2:
			DEBUG_LOG(( "SHELL TEST: 2 Solo Player\n" ));
			shellTestLogWindow( "MainMenu.wnd:MapBorder" );
			shellTestLogWindow( "MainMenu.wnd:ButtonUSA" );
			shellTestLogWindow( "MainMenu.wnd:ButtonUSARecentSave" );
			shellTestLogWindow( "MainMenu.wnd:WinFactionUS" );
			shellTestLogWindow( "MainMenu.wnd:WinFactionChina" );
			shellTestLogWindow( "MainMenu.wnd:WinFactionSkirmish" );
			picture = TRUE;
			break;
		case 3:
		{
			// 2026-12-03 (ms3b): the mouse on USA - its logo grows, with its glow behind it
			GameWindow *usa = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonUSAID );
			if( usa != NULL )
				TheWindowManager->winSendSystemMsg( parentMainMenu, GBM_MOUSE_ENTERING, (WindowMsgData)usa, buttonUSAID );
			DEBUG_LOG(( "SHELL TEST: the mouse on USA (%s)\n", usa != NULL ? "found" : "not found" ));
			break;
		}
		case 4:
			DEBUG_LOG(( "SHELL TEST: 2b USA hovered\n" ));
			shellTestLogWindow( "MainMenu.wnd:WinFactionUSMedium" );
			shellTestLogWindow( "MainMenu.wnd:WinFactionUS" );
			picture = TRUE;
			break;
		case 5:
		{
			GameWindow *usa = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonUSAID );
			if( usa != NULL )
				TheWindowManager->winSendSystemMsg( parentMainMenu, GBM_MOUSE_LEAVING, (WindowMsgData)usa, buttonUSAID );
			break;
		}
		case 6:
			shellTestPress( buttonSingleBackID, "Back" );
			break;
		case 7:
			DEBUG_LOG(( "SHELL TEST: 3 back on the main menu\n" ));
			shellTestLogWindow( "MainMenu.wnd:Logo" );
			shellTestLogWindow( "MainMenu.wnd:MapBorder2" );
			picture = TRUE;
			break;
		default:
			DEBUG_LOG(( "SHELL TEST: done; quitting\n" ));
			theShellTestStep = -1;
			if( TheGameEngine != NULL )
				TheGameEngine->setQuitting( TRUE );
			return;
	}
	if( picture && TheDisplay != NULL )
		TheDisplay->takeScreenShot();
	theShellTestStep++;
	theShellTestNextAt = now + ( picture ? 1500 : 4000 );
}

/* (G513) The voice helper is no part of every package.  Without its script the button led to a screen of switches for a helper that cannot
	 listen, so the menu is EA's again then: the two buttons under it move up a row and the frame is a row shorter. */
static Bool isTheVoiceHelperHere( void )
{
#if defined(_WIN32)
	WIN32_FIND_DATAA found;
	const HANDLE search = FindFirstFileA( "VoiceHelper\\VoiceCommands-v*.ps1", &found );
	if( search == INVALID_HANDLE_VALUE )
		return FALSE;
	FindClose( search );
	return TRUE;
#else
	return FALSE;
#endif
}

static void leaveVoiceControlsOut( void )
{
	buttonVoiceControls->winHide( TRUE );
	buttonVoiceControls->winEnable( FALSE );
	if( buttonCredits == NULL || buttonExit == NULL )
		return;
	Int voiceX = 0, voiceY = 0, creditsX = 0, creditsY = 0, exitX = 0, exitY = 0;
	buttonVoiceControls->winGetPosition( &voiceX, &voiceY );
	buttonCredits->winGetPosition( &creditsX, &creditsY );
	buttonExit->winGetPosition( &exitX, &exitY );
	const Int row = creditsY - voiceY;
	if( row <= 0 )
		return;		// moved already: the menu comes back from another screen with the windows it had
	buttonCredits->winSetPosition( creditsX, creditsY - row );
	buttonExit->winSetPosition( exitX, exitY - row );
	static const char *const frame[] = { "MainMenu.wnd:MapBorder2", "MainMenu.wnd:EarthMap2" };
	for( Int i = 0; i < 2; ++i )
	{
		GameWindow *window = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString( frame[ i ] ) ) );
		if( window == NULL )
			continue;
		Int width = 0, height = 0;
		window->winGetSize( &width, &height );
		if( height > row )
			window->winSetSize( width, height - row );
	}
	DEBUG_LOG(( "MAIN MENU: no voice helper beside the game, so no VOICE CONTROLS\n" ));
}

void MainMenuInit( WindowLayout *layout, void *userData )
{
	// (2026-12-19) back at the menus after a match the other engine handed over: back to that engine
	GameEngine_engineHandOverAtMenu();
	TheWritableGlobalData->m_breakTheMovie = FALSE;

	TheShell->showShellMap(TRUE);
	TheMouse->setVisibility(TRUE);
	//winVidManager = NEW WindowVideoManager;
	buttonPushed = FALSE;
	isShuttingDown = FALSE;
	startGame = FALSE;
	dropDown = DROPDOWN_NONE;
	pendingDropDown = DROPDOWN_NONE;
	for(Int i = 0; i < DROPDOWN_COUNT; ++i)
		dropDownWindows[i] = NULL;

	// get ids for our windows
	mainMenuID = TheNameKeyGenerator->nameToKey( AsciiString( "MainMenu.wnd:MainMenuParent" ) );
//	campaignID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonCampaign") );
	skirmishID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonSkirmish") );
	onlineID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonOnline") );
	networkID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonNetwork") );
	optionsID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonOptions") );
	exitID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonExit") );
	motdID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonMOTD") );
	worldBuilderID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonWorldBuilder") );
//	NameKeyType versionID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:LabelVersion") );
	getUpdateID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonGetUpdate") );
//	buttonTRAININGID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonTRAINING") );
	buttonChallengeID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonChallenge") );
	buttonUSAID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonUSA") );
	buttonGLAID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonGLA") );
	buttonChinaID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonChina") );
	buttonUSARecentSaveID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonUSARecentSave") );
	buttonUSALoadGameID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonUSALoadGame") );
	buttonGLARecentSaveID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonGLARecentSave") );
	buttonGLALoadGameID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonGLALoadGame") );
	buttonChinaRecentSaveID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonChinaRecentSave") );
	buttonChinaLoadGameID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonChinaLoadGame") );
	buttonSinglePlayerID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonSinglePlayer") );
	buttonMultiPlayerID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonMultiplayer") );
	buttonMultiBackID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonMultiBack") );
	buttonSingleBackID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonSingleBack") );
	buttonLoadReplayBackID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonLoadReplayBack") );
	buttonReplayID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonReplay") );
	buttonLoadReplayID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonLoadReplay") );
	buttonLoadID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonLoadGame") );
	buttonCreditsID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonCredits") );
	buttonVoiceControlsID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonVoiceControls") );

	buttonEasyID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonEasy") );
	buttonMediumID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonMedium") );
	buttonHardID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonHard") );
	buttonDiffBackID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonDiffBack") );
	for( Int m = 0; m < MISSION_BUTTONS; ++m )
	{
		AsciiString name;
		name.format( "MainMenu.wnd:ButtonMission%d", m + 1 );
		buttonMissionID[m] = TheNameKeyGenerator->nameToKey( name );
	}
	buttonMissionBackID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonMissionBack") );
	buttonCampaignZHID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonCampaignZH") );
	buttonCampaignGeneralsID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonCampaignGenerals") );
	buttonCampaignBackID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonCampaignBack") );
	buttonMirrorMadnessID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonMirrorMadness") );
	for( Int l = 0; l < MIRROR_MADNESS_LEVELS; ++l )
	{
		AsciiString name;
		name.format( "MainMenu.wnd:ButtonMirrorLevel%d", l + 1 );
		buttonMirrorLevelID[l] = TheNameKeyGenerator->nameToKey( name );
	}
	buttonMirrorBackID = TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:ButtonMirrorBack") );

	// get pointers to the window buttons
	parentMainMenu = TheWindowManager->winGetWindowFromId( NULL, mainMenuID );
	//buttonCampaign = TheWindowManager->winGetWindowFromId( parentMainMenu, campaignID );
	buttonSinglePlayer = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonSinglePlayerID );
	buttonMultiPlayer = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonMultiPlayerID );
	buttonSkirmish = TheWindowManager->winGetWindowFromId( parentMainMenu, skirmishID );
	buttonOnline = TheWindowManager->winGetWindowFromId( parentMainMenu, onlineID );
	buttonNetwork = TheWindowManager->winGetWindowFromId( parentMainMenu, networkID );
	buttonOptions = TheWindowManager->winGetWindowFromId( parentMainMenu, optionsID );
	buttonExit = TheWindowManager->winGetWindowFromId( parentMainMenu, exitID );
	buttonMOTD = TheWindowManager->winGetWindowFromId( parentMainMenu, motdID );
	buttonWorldBuilder = TheWindowManager->winGetWindowFromId( parentMainMenu, worldBuilderID );
	buttonReplay = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonReplayID );
	buttonLoadReplay = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonLoadReplayID );
	buttonLoad = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonLoadID );
	buttonCredits = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonCreditsID );
	buttonVoiceControls = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonVoiceControlsID );
	// (G513) no button where there is no helper to switch on
	if( buttonVoiceControls != NULL && !isTheVoiceHelperHere() )
		leaveVoiceControlsOut();
	// it flashes in and out with the column, as CREDITS under it does (EA's transitions know only CREDITS)
	else if( TheTransitionHandler )
		TheTransitionHandler->copyWindowInGroups( AsciiString( "MainMenu.wnd:ButtonCredits" ), AsciiString( "MainMenu.wnd:ButtonVoiceControls" ) );

	buttonEasy = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonEasyID );
	buttonMedium = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonMediumID );
	buttonHard = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonHardID );
	buttonDiffBack = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonDiffBackID );
	for( Int m = 0; m < MISSION_BUTTONS; ++m )
		buttonMission[m] = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonMissionID[m] );
	buttonMissionBack = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonMissionBackID );
	missionFrame[0] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:MapBorder5") ) );
	missionFrame[1] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:EarthMap5") ) );
	buttonMirrorMadness = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonMirrorMadnessID );
	difficultyFrame[0] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:MapBorder4") ) );
	difficultyFrame[1] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:EarthMap4") ) );
	// the difficulty panel as EA laid it out until the Challenge asks for MIRROR MADNESS
	layoutDifficultyPanel( FALSE );


//	GameWindow *labelVersion = TheWindowManager->winGetWindowFromId( parentMainMenu, versionID );
	
	getUpdate = TheWindowManager->winGetWindowFromId( parentMainMenu, getUpdateID );
//	buttonTRAINING = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonTRAININGID );
	buttonChallenge = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonChallengeID );
	buttonUSA = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonUSAID );
	buttonGLA = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonGLAID );
	buttonChina = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonChinaID );
	buttonUSARecentSave = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonUSARecentSaveID );
	buttonUSALoadGame = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonUSALoadGameID );
	buttonGLARecentSave = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonGLARecentSaveID );
	buttonGLALoadGame = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonGLALoadGameID );
	buttonChinaRecentSave = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonChinaRecentSaveID );
	buttonChinaLoadGame = TheWindowManager->winGetWindowFromId( parentMainMenu, buttonChinaLoadGameID );

	dropDownWindows[DROPDOWN_SINGLE] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:MapBorder") ));
	dropDownWindows[DROPDOWN_MULTIPLAYER] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:MapBorder1") ) );
	dropDownWindows[DROPDOWN_MAIN] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:MapBorder2") ) );
	dropDownWindows[DROPDOWN_LOADREPLAY] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:MapBorder3") ) );
	dropDownWindows[DROPDOWN_DIFFICULTY] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:MapBorder4") ) );
	dropDownWindows[DROPDOWN_MISSION] = missionFrame[0];
	dropDownWindows[DROPDOWN_CAMPAIGN] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:MapBorder6") ) );
	dropDownWindows[DROPDOWN_MIRROR] = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:MapBorder7") ) );
	// i is used after the loop; VC6 for-scope let it escape.
	Int i;
	for(i = 1; i < DROPDOWN_COUNT; ++i)
		if(dropDownWindows[i])	// a MainMenu.wnd older than this exe has no MapBorder7
			dropDownWindows[i]->winHide(TRUE);

	initialHide();

	showSelectiveButtons(SHOW_NONE);
	// Set up the version number
#if defined _DEBUG || defined _INTERNAL || defined _PROFILE
	WinInstanceData instData;
#ifdef TEST_COMPRESSION
	instData.init();
	BitSet( instData.m_style, GWS_PUSH_BUTTON | GWS_MOUSE_TRACK );
	instData.m_textLabelString = "Debug: Compress/Decompress Maps";
	instData.setTooltipText(UnicodeString(u"Only Used in Debug and Internal!"));
	buttonCompressTest = TheWindowManager->gogoGadgetPushButton( parentMainMenu, 
																									 WIN_STATUS_ENABLED | WIN_STATUS_IMAGE, 
																									 25, 175, 
																									 400, 400, 
																									 &instData, NULL, TRUE );
#endif // TEST_COMPRESSION

	instData.init();
	BitSet( instData.m_style, GWS_PUSH_BUTTON | GWS_MOUSE_TRACK );
	instData.m_textLabelString = "Debug: Load Map";
	
	instData.setTooltipText(UnicodeString(u"Only Used in Debug and Internal!"));
	buttonCampaign = TheWindowManager->gogoGadgetPushButton( parentMainMenu, 
																									 WIN_STATUS_ENABLED, 
																									 25, 54, 
																									 180, 26, 
																									 &instData, NULL, TRUE );
	
//	if (TheVersion)
//	{
//		UnicodeString version;
//		version.format(L"%s\n%s", TheVersion->getUnicodeVersion().str(), TheVersion->getUnicodeBuildTime().str());
//		GadgetStaticTextSetText( labelVersion, version );
//	}
//	else
//	{
//		labelVersion->winHide( TRUE );
//	}
//#else
	
//	GadgetStaticTextSetText( labelVersion, TheVersion->getUnicodeVersion() );
#endif

	//TheShell->registerWithAnimateManager(buttonCampaign, WIN_ANIMATION_SLIDE_LEFT, TRUE, 800);
	//TheShell->registerWithAnimateManager(buttonSkirmish, WIN_ANIMATION_SLIDE_LEFT, TRUE, 600);
//	TheShell->registerWithAnimateManager(buttonSinglePlayer, WIN_ANIMATION_SLIDE_LEFT, TRUE, 400);
//	TheShell->registerWithAnimateManager(buttonMultiPlayer, WIN_ANIMATION_SLIDE_LEFT, TRUE, 200);
//	TheShell->registerWithAnimateManager(buttonOptions, WIN_ANIMATION_SLIDE_LEFT, TRUE, 1);
//	TheShell->registerWithAnimateManager(buttonExit, WIN_ANIMATION_SLIDE_RIGHT, TRUE, 1);
//	
	layout->hide( FALSE );

	/*
	if (!checkedForUpdate)
	{
		DWORD state = 0;
		Bool isConnected = InternetGetConnectedState(&state, 0);
		if (isConnected && !(state & INTERNET_CONNECTION_MODEM_BUSY))
		{
			// wohoo - we're connected!  fire off a check for updates
			checkedForUpdate = TRUE;
			DEBUG_LOG(("Looking for a patch for productID=%d, versionStr=%s, distribution=%d\n",
				gameProductID, gameVersionUniqueIDStr, gameDistributionID));
			ptCheckForPatch( gameProductID, gameVersionUniqueIDStr, gameDistributionID, patchAvailableCallback, PTFalse, NULL );
			//ptCheckForPatch( productID, versionUniqueIDStr, distributionID, mapPackAvailableCallback, PTFalse, NULL );
		}
	}
	if (getUpdate != NULL)
	{
		getUpdate->winHide( TRUE );
		//getUpdate->winEnable( FALSE );
	}
	/**/

	if (TheGameSpyPeerMessageQueue && !TheGameSpyPeerMessageQueue->isConnected())
	{
		DEBUG_LOG(("Tearing down GameSpy from MainMenuInit()\n"));
		TearDownGameSpy();
	}
	if (TheMapCache)
		TheMapCache->updateCache();

	/*
	if (MOTDBuffer && buttonMOTD)
	{
		buttonMOTD->winHide(FALSE);
	}
	*/
	
	TheShell->loadScheme("MainMenu");
	raiseMessageBoxes = TRUE;

//	if(!localAnimateWindowManager)
//		localAnimateWindowManager = NEW AnimateWindowManager;

	//pendingDropDown =DROPDOWN_MAIN;
	

	GameWindow *rule = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:MainMenuRuler") ) );
	if(rule)
		rule->winHide(TRUE);

	// 2026-12-03: the logo, kept in its own shape on a wide screen (LAYOUT_KEEP_SHAPE), from the copy
	// drawn at four times the size when the game has it (Data\INI\MappedImages\HandCreated\ReforgedMenuHD.ini)
	extern Bool ShellKeepsShapes( void );
	GameWindow *logo = TheWindowManager->winGetWindowFromId( parentMainMenu, TheNameKeyGenerator->nameToKey( AsciiString("MainMenu.wnd:Logo") ) );
	const Image *sharpLogo = TheMappedImageCollection ? TheMappedImageCollection->findImageByName( AsciiString( "GeneralsLogoHD" ) ) : NULL;
	if( logo != NULL && sharpLogo != NULL && ShellKeepsShapes() )
		logo->winSetEnabledImage( 0, sharpLogo );
	theMenuLogo = logo;
	// 2026-12-03 (ms3b): the sharper copies of every picture of the menu, and the army logos' glows
	if( ShellKeepsShapes() && TheMappedImageCollection != NULL && parentMainMenu != NULL )
	{
		swapInSharpImages( parentMainMenu->winGetChild() );
		hookFactionGlows();
	}
	campaignSelected = FALSE;
	pendingMirrorLevel = 0;
	theMainMenuInits++;
//	dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
	if(FirstTimeRunningTheGame)
	{
		TheMouse->setVisibility(FALSE);

		TheTransitionHandler->reverse("FadeWholeScreen");
		FirstTimeRunningTheGame  = FALSE;
		revealMainMenu();
	}
	else
	{
		showFade = TRUE;
		justEntered = TRUE;
		initialGadgetDelay = 2;
		if(rule)
		rule->winHide(FALSE);
	}

	// (G30) the camera's two buttons, left of the logo; brought forward with the layout, on top of it
	makeCameraButtons( layout );

	// (2026-12-13 MMB) the Mirror Madness badge: the windows it stands in for, and a clean start
	MirrorMadnessBadge_menuInit( parentMainMenu );

	layout->bringForward();
	// set keyboard focus to main parent
	TheWindowManager->winSetFocus( parentMainMenu );


}  // end MainMenuInit

//-------------------------------------------------------------------------------------------------
/** Main menu shutdown method */
//-------------------------------------------------------------------------------------------------
void MainMenuShutdown( WindowLayout *layout, void *userData )
{
	if (!startGame)
		isShuttingDown = TRUE;

	// (2026-12-13 MMB) whatever of the Mirror Madness badge is up fades out with the menu
	MirrorMadnessBadge_menuLeft();

	CancelPatchCheckCallback();

	// if we are shutting down for an immediate pop, skip the animations
	Bool popImmediate = *(Bool *)userData;
	
//	if(winVidManager)
	//		delete winVidManager;
	//	winVidManager = NULL;
	

	if( popImmediate )
	{
		// A match started with nothing clicked (-autoskirmish, -netgame) leaves while the buttons are
		// still coming in, and the load screen runs the window manager, so they played on over it.
		TheTransitionHandler->remove( "MainMenuDefaultMenu", TRUE );
		TheTransitionHandler->remove( "MainMenuFade", TRUE );

//		if(localAnimateWindowManager)
//		{
//			delete localAnimateWindowManager;
//			localAnimateWindowManager = NULL;
//		}
		shutdownComplete( layout );
		return;

	}  //end if

	if (!startGame)
		TheShell->reverseAnimatewindow();
	//TheShell->reverseAnimatewindow();
//	if(localAnimateWindowManager && dropDown != DROPDOWN_NONE)
//		localAnimateWindowManager->reverseAnimateWindow();
}  // end MainMenuShutdown

extern Bool DontShowMainMenu;

////////////////////////////////////////////////////////////////////////////
//Added By Sadullah Nader
//Added as a fix to the resolution change
//Allows the user to confirm the change, goes back to the previous mode 
//if the time to change expires.
////////////////////////////////////////////////////////////////////////////

//-------------------------------------------------------------------------------------------------
// Accept Resolution callback method
//-------------------------------------------------------------------------------------------------
void AcceptResolution()
{
	//Keep new settings and bail with setting the display changed flag
	//set to off
	oldDispSettings = newDispSettings;
	dispChanged = FALSE;
}

//-------------------------------------------------------------------------------------------------
// Decline Resolution callback method
//-------------------------------------------------------------------------------------------------
void DeclineResolution()
{
	//Revert back to old resolution and reset all necessary 
	//parts of the shell

	if (TheDisplay->setDisplayMode(oldDispSettings.xRes, oldDispSettings.yRes, 
										oldDispSettings.bitDepth, oldDispSettings.windowed))
	{
		dispChanged = FALSE;
		newDispSettings = oldDispSettings;

		TheWritableGlobalData->m_xResolution = newDispSettings.xRes;
		TheWritableGlobalData->m_yResolution = newDispSettings.yRes;
		
		TheHeaderTemplateManager->headerNotifyResolutionChange();
		TheMouse->mouseNotifyResolutionChange();
				
		AsciiString prefString;
		prefString.format("%d %d", newDispSettings.xRes, newDispSettings.yRes);
		
		OptionPreferences optionPref;
		optionPref["Resolution"] = prefString;
		optionPref.write();

		// delete the shell
		delete TheShell;
		TheShell = NULL;

		// create the shell
		TheShell = MSGNEW("GameClientSubsystem") Shell;
		if( TheShell )
			TheShell->init();
		
		TheInGameUI->notifyResolutionChange();

		//
		// Same rule as accepting the change: in a match the thing on screen is the battlefield, and
		// the command bar comes back hidden from its layouts.  Pushing the main menu here put the
		// menu over a running game.
		//
		if( TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
		{
			// A new Shell is born active, and an active shell makes WindowXlat mark every mouse and
			// key message used before a game translator sees it.  See applyPendingShellRebuild.
			TheShell->hideShell();

			ShowControlBar( TRUE );
		}
		else
			TheShell->push( AsciiString("Menus/MainMenu.wnd") );
	}
}

//-------------------------------------------------------------------------------------------------
// Accept/Decline Resolution dialog method
//-------------------------------------------------------------------------------------------------
void DoResolutionDialog()
{
	//Bring up a dialog to accept the resolution chosen in the options menu
	UnicodeString resolutionNew;
	
	UnicodeString resTimerString = TheGameText->fetch("GUI:Resolution");
	
	resolutionNew.format(u": %dx%d\n", newDispSettings.xRes , newDispSettings.yRes);
	
	resTimerString.concat(resolutionNew);
		
	
	// -1 keeps the layout's own place, the middle of the screen, where every other message box opens
	resAcceptMenu = TheWindowManager->gogoMessageBox( -1, -1, -1, -1,MSG_BOX_OK | MSG_BOX_CANCEL , 
																									 TheGameText->fetch("GUI:Resolution"), 
																									 resTimerString, NULL, NULL, AcceptResolution, 
																									 DeclineResolution);
}

/* This function is not being currently used because we do not need a timer on the 
// dialog box.
//-------------------------------------------------------------------------------------------------
//ResolutionDialogUpdate() - if resolution dialog box is shown, this must count 10 seconds for 
//	accepting resolution changes otherwise we go back to previous display settings 
//-------------------------------------------------------------------------------------------------
void ResolutionDialogUpdate()
{
	if (timeStarted == 0 && currentTime == 0)
	{
		timeStarted = currentTime = time(NULL);
	}
	else 
	{
		currentTime = time(NULL);
	}
	
	if ( ( currentTime - timeStarted ) >= TIME_OUT)
	{
		currentTime = timeStarted = 0;
		DeclineResolution();
	}
	//------------------------------------------------------------------------------------------------------
	// Used for debugging purposes
	//------------------------------------------------------------------------------------------------------
	DEBUG_LOG(("Resolution Timer :  started at %d,  current time at %d, frameTicker is %d\n", timeStarted, 
							time(NULL) , currentTime));
}
*/

//-------------------------------------------------------------------------------------------------
/** Main menu update method */
//-------------------------------------------------------------------------------------------------
void DownloadMenuUpdate( WindowLayout *layout, void *userData );
void MainMenuUpdate( WindowLayout *layout, void *userData )
{
	if( TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() )
	{
		return;
	}
	updateCameraButtons();		// (G30)
	shellPictureTestUpdate();
	if(DontShowMainMenu && justEntered)
		justEntered = FALSE;
	
	if (TheDownloadManager && !TheDownloadManager->isDone())
	{
		TheDownloadManager->update();
		DownloadMenuUpdate(layout, userData);
	}

	// Added by Saad to the confirmation or decline of the resoluotion change
	// dialog box.
	/* This is also commented for the same reason as the top
	if (dispChanged)
	{
		ResolutionDialogUpdate();
		return;
	}
	*/

	if(justEntered)
	{
		if(initialGadgetDelay == 1)
		{
			TheTransitionHandler->setGroup("MainMenuDefaultMenuLogoFade");
			TheWindowManager->winSetFocus( parentMainMenu );
			initialGadgetDelay = 2;
			justEntered = FALSE;
		}
		else
			initialGadgetDelay--;
	}
	
	// (2026-12-13 MMB) the Mirror Madness badge's move covers the whole screen: the panels change behind it,
	// with the transitions its button used to start at once
	switch( MirrorMadnessBadge_takeSwap() )
	{
		case MMB_MOVE_CHALLENGE_TO_MIRROR:
			TheTransitionHandler->reverse("MainMenuChallengeDifficultyPanelOut");
			TheTransitionHandler->setGroup("MainMenuMirrorMadnessPanel");
			break;
		case MMB_MOVE_MIRROR_TO_CHALLENGE:
			TheTransitionHandler->reverse("MainMenuMirrorMadnessPanelOut");
			TheTransitionHandler->setGroup("MainMenuChallengeDifficultyPanel");
			break;
		case MMB_MOVE_EXIT_LEVEL:
			// (G46) the clicked level's exit flies: the level starts now
			if( pendingMirrorLevel > 0 )
			{
				const Int level = pendingMirrorLevel;
				pendingMirrorLevel = 0;
				startMirrorMadness( level );
			}
			break;
	}

	// (MMB) ...and the menu's buttons wait until its badge has landed
	if(dontAllowTransitions && TheTransitionHandler->isFinished() && !MirrorMadnessBadge_busy())
		dontAllowTransitions = FALSE;

	// 2026-12-03 (ui4b): the logo is on the main menu whichever of its panels is
	// up.  A way into a panel that faded it out and left the menu up without it (the
	// Challenge's difficulty panel did, before MainMenuSinglePlayerMenuBackChallenge), or a way out of the menu that
	// came back without leaving it, gets it faded back in once the menu is still.  A screen pushed over the menu hides
	// the whole layout, and coming back MainMenuInit fades it in itself; while the menu shuts down for a screen it is
	// left alone.
	extern Bool ShellKeepsShapes( void );
	if( theMenuLogo != NULL && ShellKeepsShapes() && !justEntered && !dontAllowTransitions && !isShuttingDown
		&& !startGame && parentMainMenu != NULL && !parentMainMenu->winIsHidden() && theMenuLogo->winIsHidden()
		&& TheTransitionHandler->isFinished() && TheTransitionHandler->hasGroup( "MainMenuLogoFadeIn" ) )
	{
		DEBUG_LOG(( "MainMenuUpdate: the logo was gone from the menu; fading it back in\n" ));
		TheTransitionHandler->setGroup( "MainMenuLogoFadeIn" );
	}

	if(showLogo && dontAllowTransitions == FALSE)
	{
//		if(showFrames == SHOW_FRAMES_LIMIT)
//		{
//			TheTransitionHandler->remove("MainMenuSinglePlayerMenu");
			switch (showSide) {
			case SHOW_TRAINING:
				TheTransitionHandler->setGroup("MainMenuFactionTraining");
				break;
			case SHOW_CHINA:
				TheTransitionHandler->setGroup("MainMenuFactionChina");
				break;
			case SHOW_GLA:
				TheTransitionHandler->setGroup("MainMenuFactionGLA");
				break;
			case SHOW_USA:
				TheTransitionHandler->setGroup("MainMenuFactionUS");
				break;
			case SHOW_SKIRMISH:
				TheTransitionHandler->setGroup("MainMenuFactionSkirmish");
				break;
			}
			showLogo = FALSE;
//			showFrames = 0;	
//			logoIsShown = TRUE;
//		}
//		else
//			showFrames++;
	}

//	if(showFade)
//	{
//		showFade = FALSE;
//		TheTransitionHandler->reverse("FadeWholeScreen");
//	}
////
//	if (notShown)
//	{
//		if(initialGadgetDelay == 1)
//		{
//			dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
//			TheTransitionHandler->setGroup("MainMenuFade", TRUE);
//			TheTransitionHandler->setGroup("MainMenuDefaultMenu");
//			TheMouse->setVisibility(TRUE);
//			initialGadgetDelay = 2;
//			notShown = FALSE;
//		}
//		else
//			initialGadgetDelay--;
//	}

	if (raiseMessageBoxes)
	{
		RaiseGSMessageBox();
		raiseMessageBoxes = FALSE;
	}

	HTTPThinkWrapper();
	GameSpyUpdateOverlays();
//	if(localAnimateWindowManager)
//		localAnimateWindowManager->update();
//	if(localAnimateWindowManager && pendingDropDown != DROPDOWN_NONE && localAnimateWindowManager->isFinished())
//	{
//		localAnimateWindowManager->reset();
//		if(dropDown != DROPDOWN_NONE)
//			dropDownWindows[dropDown]->winHide(TRUE);
//		dropDown = pendingDropDown;
//		dropDownWindows[dropDown]->winHide(FALSE);
//		localAnimateWindowManager->registerGameWindow(dropDownWindows[dropDown],WIN_ANIMATION_SLIDE_TOP_FAST,TRUE,1,1);						
//		//buttonPushed = FALSE;
//		pendingDropDown = DROPDOWN_NONE;
//	}
//	else if(localAnimateWindowManager && dropDown == DROPDOWN_NONE && pendingDropDown == DROPDOWN_NONE && localAnimateWindowManager->isReversed() && localAnimateWindowManager->isFinished())
//	{
//		localAnimateWindowManager->reset();
//		for(Int i = 1; i < DROPDOWN_COUNT; ++i)
//			dropDownWindows[i]->winHide(TRUE);
//	}
	
	
	
	

	if (theLobbyIsNext)
		goToNetworkLobby( layout );		// (G541)

	if (startGame && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
	{
		doGameStart();
	}

	// We'll only be successful if we've requested to 
	if(isShuttingDown && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
	{
		shutdownComplete(layout);
	}
	

	// We'll only be successful if we've requested to 
//	if(TheShell->isAnimReversed() && TheShell->isAnimFinished())
//		shutdownComplete( layout );

//	if(winVidManager)
//		winVidManager->update();

}  // end MainMenuUpdate

//-------------------------------------------------------------------------------------------------
/** Main menu input callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType MainMenuInput( GameWindow *window, UnsignedInt msg,
																		WindowMsgData mData1, WindowMsgData mData2 )
{

	return MSG_IGNORED;

}  // end MainMenuInput

//-------------------------------------------------------------------------------------------------
/* Starts the map editor beside the game, without waiting for it.  WorldBuilder is a Windows program:
	 off Windows there is none to start, so this says it failed and the menu shows its "could not
	 load" box, as it does on Windows when the exe is missing. */
static Bool startWorldBuilder( const char *exe )
{
#if defined(_WIN32)
	return _spawnl(_P_NOWAIT, exe, exe, NULL) >= 0;
#else
	(void)exe;
	return FALSE;
#endif
}

//-------------------------------------------------------------------------------------------------
/** Main menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType MainMenuSystem( GameWindow *window, UnsignedInt msg, 
										 WindowMsgData mData1, WindowMsgData mData2 )
{
	static Bool triedToInitWOLAPI = FALSE;
	static Bool canInitWOLAPI = FALSE;
	
	switch( msg ) 
	{

		//---------------------------------------------------------------------------------------------
		case GWM_CREATE:
		{
			ghttpStartup();
			break;
		}  // end case

		//---------------------------------------------------------------------------------------------
		case GWM_DESTROY:
		{
			ghttpCleanup();
			DEBUG_LOG(("Tearing down GameSpy from MainMenuSystem(GWM_DESTROY)\n"));
			TearDownGameSpy();
			StopAsyncDNSCheck(); // kill off the async DNS check thread in case it is still running
			break;

		}  // end case

		// --------------------------------------------------------------------------------------------
		case GWM_INPUT_FOCUS:
		{

			// if we're givin the opportunity to take the keyboard focus we must say we want it
			if( mData1 == TRUE )
				*(Bool *)mData2 = TRUE;

			break;

		}  // end input
		//---------------------------------------------------------------------------------------------
		case GBM_MOUSE_ENTERING:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();
			// (2026-12-13 MMB) the mouse on a Mirror Madness level: the badge goes to that level's shield
			if( mirrorLevelIndex( controlID ) >= 0 )
				MirrorMadnessBadge_hoverLevel( mirrorLevelIndex( controlID ) + 1 );
			if(controlID == onlineID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_ONLINE_HIGHLIGHTED]);
			}
			else if(controlID == networkID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_NETWORK_HIGHLIGHTED]);
			}
			else if(controlID == optionsID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_OPTIONS_HIGHLIGHTED]);
			}
			else if(controlID == exitID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_EXIT_HIGHLIGHTED]);
			}
			else if(controlID == buttonChallengeID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_TRAINING;
				}

				if(campaignSelected || dontAllowTransitions)
					break;

				TheTransitionHandler->setGroup("MainMenuFactionTraining");
			}
/*			else if(controlID == buttonTRAININGID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_TRAINING;
				}

				if(campaignSelected || dontAllowTransitions)
					break;
				//TheTransitionHandler->remove("MainMenuSinglePlayerMenu");

				TheTransitionHandler->setGroup("MainMenuFactionTraining");

				//showSelectiveButtons(SHOW_NONE);
			}
*/			else if(controlID == skirmishID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_SKIRMISH;
				}

				if(campaignSelected || dontAllowTransitions)
					break;
				//TheTransitionHandler->remove("MainMenuSinglePlayerMenu");

				TheTransitionHandler->setGroup("MainMenuFactionSkirmish");
				//showSelectiveButtons(SHOW_NONE);
			}
			
			else if(controlID == buttonUSAID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_USA;
				}

				if(campaignSelected || dontAllowTransitions)
					break;
				//TheTransitionHandler->remove("MainMenuSinglePlayerMenu");

				TheTransitionHandler->setGroup("MainMenuFactionUS");
//				showLogo = TRUE;
//				showFrames = 0;
//				showSide = SHOW_USA;

			}
			else if(controlID == buttonGLAID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_GLA;
				}

				if(campaignSelected || dontAllowTransitions)
					break;
				//TheTransitionHandler->remove("MainMenuSinglePlayerMenu");
				TheTransitionHandler->setGroup("MainMenuFactionGLA");
//				showLogo = TRUE;
//				showFrames = 0;
//				showSide = SHOW_GLA;
			}
			else if(controlID == buttonChinaID)
			{
				if(dontAllowTransitions && !campaignSelected)
				{
					showLogo = TRUE;
					showSide = SHOW_CHINA;
				}
				if(campaignSelected || dontAllowTransitions)
					break;
				//TheTransitionHandler->remove("MainMenuSinglePlayerMenu");
				TheTransitionHandler->setGroup("MainMenuFactionChina");
//				showLogo = TRUE;
//				showFrames = 0;
//				showSide = SHOW_CHINA;
			}
			
		break;
		}
		//---------------------------------------------------------------------------------------------
		case GBM_MOUSE_LEAVING:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();

			if(controlID == onlineID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_ONLINE_UNHIGHLIGHTED]);
			}
			else if(controlID == networkID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_NETWORK_UNHIGHLIGHTED]);
			}
			else if(controlID == optionsID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_OPTIONS_UNHIGHLIGHTED]);
			}
			else if(controlID == exitID)
			{
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_EXIT_UNHIGHLIGHTED]);
			}
			else if(controlID == buttonChallengeID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}

				if(campaignSelected || dontAllowTransitions)
					break;

				// we'll just use the training logo anim for now
				TheTransitionHandler->reverse("MainMenuFactionTraining");
			}
/*			else if(controlID == buttonTRAININGID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}

				if(campaignSelected || dontAllowTransitions)
					break;
				TheTransitionHandler->reverse("MainMenuFactionTraining");
				
				//showSelectiveButtons(SHOW_NONE);
			}
*/			else if(controlID == skirmishID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}
				if(campaignSelected || dontAllowTransitions)
					break;
				TheTransitionHandler->reverse("MainMenuFactionSkirmish");
				//showSelectiveButtons(SHOW_NONE);
			}
			else if(controlID == buttonUSAID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}
				if(campaignSelected || dontAllowTransitions)
					break;
				TheTransitionHandler->reverse("MainMenuFactionUS");
				
				//showSelectiveButtons(SHOW_NONE);
			}
			else if(controlID == buttonGLAID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}
				if(campaignSelected || dontAllowTransitions)
					break;
				TheTransitionHandler->reverse("MainMenuFactionGLA");
				//showSelectiveButtons(SHOW_NONE);
			}
			else if(controlID == buttonChinaID)
			{
				if(dontAllowTransitions && !campaignSelected && showLogo)
				{
					showLogo = FALSE;
					showSide = SHOW_NONE;
				}
				if(campaignSelected || dontAllowTransitions)
					break;
				TheTransitionHandler->reverse("MainMenuFactionChina");
				//showSelectiveButtons(SHOW_NONE);
			}	
		break;
		}
		//---------------------------------------------------------------------------------------------
		case GBM_SELECTED:
		{
			
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();
			
			if(buttonPushed)
				break;
			theLobbyIsNext = FALSE;		// (G541) whoever clicks goes where he clicked

			// the press that brought this click cut the transitions (Shell::cutAnimations), so the
			// panel it was waiting on is in place: take the click now rather than on the next update
			if(dontAllowTransitions && TheTransitionHandler->isFinished() && !MirrorMadnessBadge_busy())
				dontAllowTransitions = FALSE;
#if defined _DEBUG || defined _INTERNAL || defined _PROFILE
			if( control == buttonCampaign )
			{
				buttonPushed = TRUE;
				TheShell->push(AsciiString( "Menus/MapSelectMenu.wnd" ));
				// As soon as we have a campaign, add it in here!;
			}
#ifdef TEST_COMPRESSION
			else if( control == buttonCompressTest )
			{
				DoCompressTest();
			}
#endif // TEST_COMPRESSION
			else 
#endif

			// don't allow mouse click slop that occurs during transitions to unset this flag
			if (TheTransitionHandler->isFinished()
				&& controlID != buttonEasyID && controlID != buttonMediumID && controlID != buttonHardID
				&& !isMirrorMadnessControl(controlID))
			{
				// this toggle must only be reset if one of these buttons have not been pressed
				// ...the difficulty selection behavior must have a chance to act upon this toggle
				launchChallengeMenu = FALSE;
			}


			if( controlID == buttonSinglePlayerID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				//buttonPushed = TRUE;
				buttonPushed = FALSE;
				dropDownWindows[DROPDOWN_SINGLE]->winHide(FALSE);
				TheTransitionHandler->remove("MainMenuDefaultMenu");
				TheTransitionHandler->reverse("MainMenuDefaultMenuBack");
				TheTransitionHandler->setGroup("MainMenuSinglePlayerMenu");
			}  // end if
			else if( controlID == buttonSingleBackID )
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				buttonPushed = FALSE;
				dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
				TheTransitionHandler->remove("MainMenuSinglePlayerMenu");
				TheTransitionHandler->reverse("MainMenuSinglePlayerMenuBack");
				TheTransitionHandler->setGroup("MainMenuDefaultMenu");
				dontAllowTransitions = TRUE;
			}  // end if
			else if( controlID == buttonMultiBackID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = FALSE;
				dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
				TheTransitionHandler->remove("MainMenuMultiPlayerMenu");
				TheTransitionHandler->reverse("MainMenuMultiPlayerMenuReverse");
				TheTransitionHandler->setGroup("MainMenuDefaultMenu");
			}  // end if
			else if( controlID == buttonLoadReplayBackID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = FALSE;
				dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
				TheTransitionHandler->remove("MainMenuLoadReplayMenu");
				TheTransitionHandler->reverse("MainMenuLoadReplayMenuBack");
				TheTransitionHandler->setGroup("MainMenuDefaultMenu");
			}  // end if
			
			else if( control == buttonCredits )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = TRUE;
				TheShell->push("Menus/CreditsMenu.wnd" );
				dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
				TheTransitionHandler->reverse("MainMenuDefaultMenu");
			}
			else if( control != NULL && control == buttonVoiceControls )
			{
				// the voice commands' own screen, over the shell map, as CREDITS opens its own
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = TRUE;
				TheShell->push("Menus/VoiceControlsMenu.wnd" );
				dropDownWindows[DROPDOWN_MAIN]->winHide(FALSE);
				TheTransitionHandler->reverse("MainMenuDefaultMenu");
			}
			else if( controlID == buttonMultiPlayerID)
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				//buttonPushed = TRUE;
				buttonPushed = FALSE;
				dropDownWindows[DROPDOWN_MULTIPLAYER]->winHide(FALSE);
				TheTransitionHandler->remove("MainMenuDefaultMenu");
				TheTransitionHandler->reverse("MainMenuDefaultMenuBack");
				TheTransitionHandler->setGroup("MainMenuMultiPlayerMenu");		
			}
			else if( controlID == buttonLoadReplayID)
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				//buttonPushed = TRUE;
				buttonPushed = FALSE;
				dropDownWindows[DROPDOWN_LOADREPLAY]->winHide(FALSE);
				TheTransitionHandler->remove("MainMenuDefaultMenu");
				TheTransitionHandler->reverse("MainMenuDefaultMenuBack");
				TheTransitionHandler->setGroup("MainMenuLoadReplayMenu");
			}
			else if( controlID == buttonLoadID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
//				SaveLoadLayoutType layoutType = SLLT_LOAD_ONLY;
//        WindowLayout *saveLoadMenuLayout = TheShell->getSaveLoadMenuLayout();
//				DEBUG_ASSERTCRASH( saveLoadMenuLayout, ("Unable to get save load menu layout.\n") );
//				saveLoadMenuLayout->runInit( &layoutType );
//				saveLoadMenuLayout->hide( FALSE );
//				saveLoadMenuLayout->bringForward();
				buttonPushed = TRUE;
				dropDownWindows[DROPDOWN_LOADREPLAY]->winHide(FALSE);
				TheTransitionHandler->reverse("MainMenuLoadReplayMenuBackTransition");
				TheShell->push(AsciiString("Menus/SaveLoad.wnd"));

			}
			else if( controlID == buttonReplayID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = TRUE;
				dropDownWindows[DROPDOWN_LOADREPLAY]->winHide(FALSE);
				TheTransitionHandler->reverse("MainMenuLoadReplayMenuBackTransition");
				TheShell->push(AsciiString("Menus/ReplayMenu.wnd"));
			}
			else if( controlID == skirmishID )
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				buttonPushed = TRUE;
				campaignSelected = TRUE;
				dropDownWindows[DROPDOWN_SINGLE]->winHide(FALSE);
				TheTransitionHandler->remove("MainMenuFactionSkirmish");

				TheTransitionHandler->reverse("MainMenuSinglePlayerMenuBackSkirmish");
#ifdef _CAMPEA_DEMO
				TheCampaignManager->setCampaign( "MD_CAMPEA_DEMO" );
/*
				TheTransitionHandler->setGroup("MainMenuDifficultyMenuUS");
				logoIsShown = FALSE;
				showLogo = FALSE;
				showSide = SHOW_USA;
*/
				checkCDBeforeCampaign(DIFFICULTY_NORMAL);
				break;
#endif
				TheShell->push( AsciiString("Menus/SkirmishGameOptionsMenu.wnd") );
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_SKIRMISH_SELECTED]);
			}
			else if( controlID == onlineID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = TRUE;
				dropDownWindows[DROPDOWN_MULTIPLAYER]->winHide(FALSE);
				TheTransitionHandler->reverse("MainMenuMultiPlayerMenuTransitionToNext");

				StartPatchCheck();
//				localAnimateWindowManager->reverseAnimateWindow();
				dropDown = DROPDOWN_NONE;

			}  // end else if
			else if( controlID == networkID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				buttonPushed = TRUE;
				dropDownWindows[DROPDOWN_MULTIPLAYER]->winHide(FALSE);
				TheTransitionHandler->reverse("MainMenuMultiPlayerMenuTransitionToNext");
				TheShell->push( AsciiString("Menus/LanLobbyMenu.wnd") );

				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_NETWORK_SELECTED]);
			}  // end else if
			else if( controlID == optionsID )
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				//buttonPushed = TRUE;
				TheScriptEngine->signalUIInteract(TheShellHookNames[SHELL_SCRIPT_HOOK_MAIN_MENU_OPTIONS_SELECTED]);

				// load the options menu
				WindowLayout *optLayout = TheShell->getOptionsLayout(TRUE);
				DEBUG_ASSERTCRASH(optLayout != NULL, ("unable to get options menu layout"));
				optLayout->runInit();
				optLayout->hide(FALSE);
				optLayout->bringForward();
			}  // end else if
			else if( controlID == worldBuilderID )
			{
#if defined _DEBUG
				if(!startWorldBuilder("WorldBuilderD.exe"))
					MessageBoxOk(TheGameText->fetch("GUI:WorldBuilder"), TheGameText->fetch("GUI:WorldBuilderLoadFailed"),NULL);
#elif defined  _INTERNAL
				if(!startWorldBuilder("WorldBuilderI.exe"))
					MessageBoxOk(TheGameText->fetch("GUI:WorldBuilder"), TheGameText->fetch("GUI:WorldBuilderLoadFailed"),NULL);
#else
				if(!startWorldBuilder("WorldBuilder.exe"))
					MessageBoxOk(TheGameText->fetch("GUI:WorldBuilder"), TheGameText->fetch("GUI:WorldBuilderLoadFailed"),NULL);
#endif
			}
			else if( controlID == getUpdateID )
			{
				StartDownloadingPatches();
			}
			else if( controlID == exitID )
			{
				// If we ever want to add a dialog before we exit out of the game, uncomment this line and kill the quitCallback() line below.
//#if defined(_DEBUG) || defined(_INTERNAL)
				
				//Added By Sadullah Nader
				//Changed the preprocessing code to normal code
				if (TheGlobalData->m_windowed)
				{
					quitCallback();
//#else	
				}
				else
				{
					QuitMessageBoxYesNo(TheGameText->fetch("GUI:QuitPopupTitle"), TheGameText->fetch("GUI:QuitPopupMessage"),quitCallback,NULL);
				}
				//
//#endif
				
			}  // end else if
			else if(controlID == buttonChallengeID)
			{
				if(campaignSelected || dontAllowTransitions)
					break;

				// (2026-12-13 MMB) the Mirror Madness badge flies the Challenge logo up to the difficulties' emblem
				// (its move 1, its own sound); the buttons wait until it is there
				if( MirrorMadnessBadge_startMove( MMB_MOVE_SOLO_TO_CHALLENGE ) )
					dontAllowTransitions = TRUE;

				// set up for the difficulty select into challenge menu
				TheTransitionHandler->setGroup("MainMenuFactionTraining");
				GameWindow *win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTraining"));
				if(win)
					win->winHide(TRUE);
				// 2026-12-03 (ui4b): the logo stays up over the difficulty panel.  EA's group faded it out
				// here and nothing on the way back faded it in: after CHALLENGE and BACK it was gone from the menu until
				// the game started again.  Reforged's copy without the logo (WindowTransitionsReforged.ini); EA's where
				// that file has not got it.
				if( TheTransitionHandler->hasGroup( "MainMenuSinglePlayerMenuBackChallenge" ) )
					TheTransitionHandler->reverse("MainMenuSinglePlayerMenuBackChallenge");
				else
					TheTransitionHandler->reverse("MainMenuSinglePlayerMenuBackTraining");
				// the Challenge's difficulty panel has MIRROR MADNESS under HARD, and EA's
				// MainMenuDifficultyMenuTraining with it added flashes it in
				layoutDifficultyPanel( mirrorMadnessIsHere() );
				TheTransitionHandler->setGroup( mirrorMadnessIsHere() ? "MainMenuDifficultyMenuChallenge" : "MainMenuDifficultyMenuTraining" );		// (G478)
				campaignSelected = TRUE;
				showLogo = FALSE;
				showSide = SHOW_TRAINING;
				launchChallengeMenu = TRUE;
				ChallengeMenuSetMirrorMadnessLevel( 0 );
			}
			

// This button has been removed for the mission disk -June 2003
/*			else if(controlID == buttonTRAININGID)
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				TheCampaignManager->setCampaign( "TRAINING" );
				TheTransitionHandler->setGroup("MainMenuFactionTraining");
				TheTransitionHandler->remove("MainMenuFactionTraining", TRUE);
				GameWindow *win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionTraining"));
				if(win)
					win->winHide(TRUE);
				TheTransitionHandler->reverse("MainMenuSinglePlayerMenuBackTraining");
				TheTransitionHandler->setGroup("MainMenuDifficultyMenuTraining");
				campaignSelected = TRUE;
				showLogo = FALSE;
				showSide = SHOW_TRAINING;

//				setupGameStart(TheCampaignManager->getCurrentMap());
			}
*/			else if(controlID == buttonUSAID)
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				campaignPickShown = generalsCampaignInstalled( "GEN_USA" );
				TheCampaignManager->setCampaign( "USA" );
#ifdef _CAMPEA_DEMO
				TheCampaignManager->setCampaign( "MD_USA_1_DEMO" );
#endif
				TheTransitionHandler->setGroup("MainMenuFactionUS");
				TheTransitionHandler->remove("MainMenuFactionUS", TRUE);
				GameWindow *win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionUS"));
				if(win)
					win->winHide(TRUE);
				TheTransitionHandler->reverse("MainMenuSinglePlayerMenuBackUS");
				showCampaignOrMissionMenu("MainMenuCampaignMenuUS", "MainMenuMissionMenuUS");
				campaignSelected = TRUE;
				logoIsShown = FALSE;
				showLogo = FALSE;
				showSide = SHOW_USA;
//				launchChallengeMenu = FALSE;
//				WindowLayout *layout = NULL;
//				layout = TheWindowManager->winCreateLayout( AsciiString( "Menus/DifficultySelect.wnd" ) );
//				layout->runInit();
//				layout->hide( FALSE );
//				layout->bringForward();

//				setupGameStart(TheCampaignManager->getCurrentMap());
			}
			else if(controlID == buttonGLAID)
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				campaignPickShown = generalsCampaignInstalled( "GEN_GLA" );
				TheCampaignManager->setCampaign( "GLA" );
#ifdef _CAMPEA_DEMO
				TheCampaignManager->setCampaign( "MD_USA_2_DEMO" );
#endif
				TheTransitionHandler->setGroup("MainMenuFactionGLA");
				TheTransitionHandler->remove("MainMenuFactionGLA", TRUE);
				GameWindow *win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionGLA"));
				if(win)
					win->winHide(TRUE);				
				TheTransitionHandler->reverse("MainMenuSinglePlayerMenuBackGLA");
				showCampaignOrMissionMenu("MainMenuCampaignMenuGLA", "MainMenuMissionMenuGLA");
				campaignSelected = TRUE;
				logoIsShown = FALSE;
				showLogo = FALSE;
				showSide = SHOW_GLA;
//				launchChallengeMenu = FALSE;
//				WindowLayout *layout = NULL;
//				layout = TheWindowManager->winCreateLayout( AsciiString( "Menus/DifficultySelect.wnd" ) );
//				layout->runInit();
//				layout->hide( FALSE );
//				layout->bringForward();

//				setupGameStart(TheCampaignManager->getCurrentMap());
			}
			else if(controlID == buttonChinaID)
			{
				if(campaignSelected || dontAllowTransitions)
					break;
				campaignPickShown = generalsCampaignInstalled( "GEN_CHINA" );
				TheCampaignManager->setCampaign( "China" );
#ifdef _CAMPEA_DEMO
				TheCampaignManager->setCampaign( "MD_GLA_3_DEMO" );
#endif
				TheTransitionHandler->setGroup("MainMenuFactionChina");
				TheTransitionHandler->remove("MainMenuFactionChina", TRUE);
				GameWindow *win = TheWindowManager->winGetWindowFromId(parentMainMenu, TheNameKeyGenerator->nameToKey("MainMenu.wnd:WinFactionChina"));
				if(win)
					win->winHide(TRUE);				
				TheTransitionHandler->reverse("MainMenuSinglePlayerMenuBackChina");
				showCampaignOrMissionMenu("MainMenuCampaignMenuChina", "MainMenuMissionMenuChina");
				campaignSelected = TRUE;
				logoIsShown = FALSE;
				showLogo = FALSE;
				showSide = SHOW_CHINA;
//				launchChallengeMenu = FALSE;
//				WindowLayout *layout = NULL;
//				layout = TheWindowManager->winCreateLayout( AsciiString( "Menus/DifficultySelect.wnd" ) );
//				layout->runInit();
//				layout->hide( FALSE );
//				layout->bringForward();

//				setupGameStart(TheCampaignManager->getCurrentMap());
			}// end else if
			else if(controlID == buttonEasyID)
			{
				if(dontAllowTransitions)
					break;

				checkCDBeforeCampaign(DIFFICULTY_EASY);
			}
			else if(controlID == buttonMediumID)
			{
				if(dontAllowTransitions)
					break;

				checkCDBeforeCampaign(DIFFICULTY_NORMAL);
			}
			else if(controlID == buttonHardID)
			{
				if(dontAllowTransitions)
					break;

				checkCDBeforeCampaign(DIFFICULTY_HARD);
			}
			else if(controlID == buttonMirrorMadnessID)
			{
				// the Mirror Madness panel in the difficulty panel's place, as a campaign's mission
				// panel swaps with its difficulty panel
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				// (2026-12-13 MMB) with the Mirror Madness badge (its move 2) the panels change while it covers
				// the screen (MainMenuUpdate); without it at once, as before
				if( !MirrorMadnessBadge_startMove( MMB_MOVE_CHALLENGE_TO_MIRROR ) )
				{
					TheTransitionHandler->reverse("MainMenuChallengeDifficultyPanelOut");
					TheTransitionHandler->setGroup("MainMenuMirrorMadnessPanel");
				}
			}
			else if(controlID == buttonMirrorBackID)
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				// (2026-12-13 MMB) with the Mirror Madness badge (its move 3, on the arrows' next loop frame 1) the
				// panels change while it covers the screen (MainMenuUpdate); without it at once, as before
				if( !MirrorMadnessBadge_startMove( MMB_MOVE_MIRROR_TO_CHALLENGE ) )
				{
					TheTransitionHandler->reverse("MainMenuMirrorMadnessPanelOut");
					TheTransitionHandler->setGroup("MainMenuChallengeDifficultyPanel");
				}
			}
			else if(mirrorLevelIndex(controlID) >= 0)
			{
				if(dontAllowTransitions)
					break;
				// (2026-12-13 G46) with the Mirror Madness badge the level starts as its exit flies the shield off, on
				// the arrows' next loop frame 1 (MainMenuUpdate); without it at once, as before
				if( MirrorMadnessBadge_startLevelExit( mirrorLevelIndex(controlID) + 1 ) )
				{
					dontAllowTransitions = TRUE;
					pendingMirrorLevel = mirrorLevelIndex(controlID) + 1;
				}
				else
					startMirrorMadness( mirrorLevelIndex(controlID) + 1 );
			}
			else if(controlID == buttonDiffBackID && (showSide == SHOW_USA || showSide == SHOW_GLA || showSide == SHOW_CHINA))
			{
				// a campaign's difficulty panel came from its mission panel, so Back goes there
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				TheTransitionHandler->reverse("MainMenuDifficultyPanelOut");
				TheTransitionHandler->setGroup("MainMenuMissionPanel");
			}
			else if(controlID == buttonDiffBackID)
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				// (2026-12-13 MMB) the Challenge's: the Mirror Madness badge drops back into the Solo Play icon (its move 4)
				if( showSide == SHOW_TRAINING )
					MirrorMadnessBadge_startMove( MMB_MOVE_CHALLENGE_TO_SOLO );
				TheCampaignManager->setCampaign( AsciiString::TheEmptyString );
				diffReverseSide();
				campaignSelected = FALSE;
			}
			else if(controlID == buttonMissionBackID && campaignPickShown)
			{
				// the mission panel came from the pick panel, so Back goes there
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				TheTransitionHandler->reverse("MainMenuMissionPanelOut");
				TheTransitionHandler->setGroup("MainMenuCampaignPanel");
			}
			else if(controlID == buttonMissionBackID || controlID == buttonCampaignBackID)
			{
				if(dontAllowTransitions)
					break;
				dontAllowTransitions = TRUE;
				TheCampaignManager->setCampaign( AsciiString::TheEmptyString );
				if(controlID == buttonCampaignBackID)
					campaignReverseSide();
				else
					missionReverseSide();
				campaignSelected = FALSE;
			}
			else if(controlID == buttonCampaignZHID || controlID == buttonCampaignGeneralsID)
			{
				if(dontAllowTransitions)
					break;
				static const char *const zeroHour[] = { "USA", "GLA", "China" };
				static const char *const generals[] = { "GEN_USA", "GEN_GLA", "GEN_CHINA" };
				const Int side = showSide - SHOW_USA;
				TheCampaignManager->setCampaign( controlID == buttonCampaignZHID ? zeroHour[side] : generals[side] );
				dontAllowTransitions = TRUE;
				TheTransitionHandler->reverse("MainMenuCampaignPanelOut");
				showMissionMenu("MainMenuMissionPanel");
			}
			else if(missionButtonIndex(controlID) >= 0)
			{
				if(dontAllowTransitions)
					break;
				Int m = missionButtonIndex(controlID);
				// the campaign starts here and carries on from it as it would have; every campaign
				// mission starts at rank 0 whatever came before (CampaignManager::getRankPoints)
				TheCampaignManager->setCampaignAndMission( TheCampaignManager->getCurrentCampaign()->m_name, missionNames[m] );
				dontAllowTransitions = TRUE;
				TheTransitionHandler->reverse("MainMenuMissionPanelOut");
				// a campaign's difficulty panel is EA's: no MIRROR MADNESS
				layoutDifficultyPanel( FALSE );
				TheTransitionHandler->setGroup("MainMenuDifficultyPanel");
			}


			break;

		}  // end selected
		
		//---------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;

	}  // end switch

	return MSG_HANDLED;

}  // end MainMenuSystem

void diffReverseSide( void )
{
	switch (showSide) {
	case SHOW_TRAINING:
		// EA's MainMenuDifficultyMenuTrainingBack with MIRROR MADNESS in it
		TheTransitionHandler->reverse( mirrorMadnessIsHere() ? "MainMenuDifficultyMenuChallengeBack" : "MainMenuDifficultyMenuTrainingBack" );		// (G478)
		TheTransitionHandler->setGroup("MainMenuSinglePlayerTrainingMenuFromDiff");
		break;
	case SHOW_USA:
		TheTransitionHandler->reverse("MainMenuDifficultyMenuUSBack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerUSAMenuFromDiff");
		break;
	case SHOW_GLA:
		TheTransitionHandler->reverse("MainMenuDifficultyMenuGLABack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerGLAMenuFromDiff");
		break;
	case SHOW_CHINA:
		TheTransitionHandler->reverse("MainMenuDifficultyMenuChinaBack");
		TheTransitionHandler->setGroup("MainMenuSinglePlayerChinaMenuFromDiff");

		break;
	}
}
