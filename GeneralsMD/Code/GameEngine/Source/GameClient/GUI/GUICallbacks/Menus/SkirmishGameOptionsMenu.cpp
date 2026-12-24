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

///////////////////////////////////////////////////////////////////////////////////////
// FILE: SkirmishGameOptionsMenu.cpp
// Author: Chris Brue, August 2002
// Description: Lan Game Options Menu
///////////////////////////////////////////////////////////////////////////////////////

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "Lib/Clock.h"


#include "Common/BattleHonors.h"
#include "Common/FileSystem.h"
#include "Common/GameEngine.h"
#include "Common/PlayerTemplate.h"
#include "Common/QuotedPrintable.h"
#include "Common/RandomValue.h"
#include "Common/RandomMapGenerator.h"
#include "Common/SkirmishBattleHonors.h"
#include "Common/SkirmishPreferences.h"
#include "Common/AudioEventRTS.h"
#include "Common/GameAudio.h"
#include "GameLogic/GameLogic.h"
#include "GameClient/AnimateWindowManager.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Gadget.h"
#include "GameClient/Shell.h"
#include "GameClient/ShellHooks.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GadgetCheckBox.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Mouse.h"
#include "Common/MessageStream.h"		// (G50) test 61:9 puts the mouse's messages in the stream
#include "GameClient/ControlBar.h"
#include "GameClient/InGameUI.h"
#include <algorithm>
#include "GameClient/GameWindowTransitions.h"
#include "GameNetwork/GameSpy/LobbyUtils.h"

#include "Common/MultiplayerSettings.h"
#include "GameClient/GameText.h"
#include "GameClient/CDCheck.h"
#include "GameClient/ExtendedMessageBox.h"
#include "GameClient/MessageBox.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/GUIUtil.h"
#include "GameClient/Display.h"
#include "GameClient/UIStyle.h"
#include "GameClient/SeatGrid.h"		// (G560) the seats past eight and the choices over them
#include "GameClient/Image.h"
#include "GameClient/GameFont.h"
#include "GameClient/DisplayStringManager.h"
#include "GameNetwork/IPEnumeration.h"
#include "WWDownload/Registry.h"

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

SkirmishGameInfo *TheSkirmishGameInfo = NULL;

// window ids ------------------------------------------------------------------------------
static NameKeyType parentSkirmishGameOptionsID = NAMEKEY_INVALID;
static NameKeyType textEntryPlayerNameID = NAMEKEY_INVALID;
static NameKeyType comboBoxPlayerID[MAX_GAME_SLOTS] = { NAMEKEY_INVALID,NAMEKEY_INVALID,
																											NAMEKEY_INVALID,NAMEKEY_INVALID,
																											NAMEKEY_INVALID,NAMEKEY_INVALID,
																											NAMEKEY_INVALID,NAMEKEY_INVALID };

static NameKeyType comboBoxColorID[MAX_GAME_SLOTS] = { NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID };

static NameKeyType comboBoxPlayerTemplateID[MAX_GAME_SLOTS] = { NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID };

static NameKeyType comboBoxTeamID[MAX_GAME_SLOTS] = { NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID };

//static NameKeyType buttonStartPositionID[MAX_SLOTS] = { NAMEKEY_INVALID,NAMEKEY_INVALID,
//																										NAMEKEY_INVALID,NAMEKEY_INVALID,
//																										NAMEKEY_INVALID,NAMEKEY_INVALID,
//																										NAMEKEY_INVALID,NAMEKEY_INVALID };

static NameKeyType buttonMapStartPositionID[MAX_GAME_SLOTS] = { NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID };

static NameKeyType textEntryMapDisplayID = NAMEKEY_INVALID;
static NameKeyType buttonExitID = NAMEKEY_INVALID;
static NameKeyType buttonStartID = NAMEKEY_INVALID;
static NameKeyType buttonSelectMapID = NAMEKEY_INVALID;
static NameKeyType buttonResetID = NAMEKEY_INVALID;
static NameKeyType windowMapID = NAMEKEY_INVALID;
static NameKeyType checkBoxTurboID = NAMEKEY_INVALID;
static NameKeyType comboBoxSuperweaponsID = NAMEKEY_INVALID;
static NameKeyType comboBoxStartingCashID = NAMEKEY_INVALID;
static NameKeyType checkBoxUnitLimitID = NAMEKEY_INVALID;
static NameKeyType comboBoxIncomeSharingID = NAMEKEY_INVALID;
static NameKeyType comboBoxTechRespawnID = NAMEKEY_INVALID;
static NameKeyType comboBoxSupplyPileLimitID = NAMEKEY_INVALID;

// Window Pointers ------------------------------------------------------------------------
static GameWindow *parentSkirmishGameOptions = NULL;
static GameWindow *buttonExit = NULL;
// the battle honours and career record, opened over the seats by the Record button, over a veil
// that dims the rest of the room
static GameWindow *recordPopover = NULL;
static GameWindow *recordVeil = NULL;
static NameKeyType buttonRecordID = NAMEKEY_INVALID;
static NameKeyType buttonRecordCloseID = NAMEKEY_INVALID;

static void showRecord( Bool show )
{
	// A combo box that has dropped its list moves itself to the front of the seat table for good
	// (GadgetComboBox's bringComboToFront), past the veil and the record declared after it, so they
	// come back to the front each time they open.
	if ( show )
	{
		recordVeil->winBringToTop();
		recordPopover->winBringToTop();
	}
	recordVeil->winHide( !show );
	recordPopover->winHide( !show );
}

// The open record is modal: a click on it never reaches the room under it.  Keys still go up to the
// room, so Escape closes it.
static WindowMsgHandledType recordPopoverInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	return msg == GWM_CHAR ? MSG_IGNORED : MSG_HANDLED;
}

// a click on the dimmed room beside the record closes it, and goes no further
static WindowMsgHandledType recordVeilInput( GameWindow *window, UnsignedInt msg, WindowMsgData mData1, WindowMsgData mData2 )
{
	if ( msg == GWM_CHAR )
		return MSG_IGNORED;
	if ( msg == GWM_LEFT_UP )
		showRecord( FALSE );
	return MSG_HANDLED;
}
static GameWindow *buttonStart = NULL;
static GameWindow *buttonSelectMap = NULL;
static GameWindow *textEntryMapDisplay = NULL;
static GameWindow *buttonReset = NULL;
static GameWindow *windowMap = NULL;
static GameWindow *textEntryPlayerName = NULL;
static GameWindow *comboBoxSuperweapons = NULL;
static GameWindow *comboBoxStartingCash = NULL;
static GameWindow *checkBoxUnitLimit = NULL;
static GameWindow *comboBoxIncomeSharing = NULL;
static GameWindow *comboBoxTechRespawn = NULL;
static GameWindow *comboBoxSupplyPileLimit = NULL;
static GameWindow *comboBoxPlayer[MAX_GAME_SLOTS] = {NULL,NULL,NULL,NULL,
																									 NULL,NULL,NULL,NULL };

static GameWindow *comboBoxColor[MAX_GAME_SLOTS] = {NULL,NULL,NULL,NULL,
																								NULL,NULL,NULL,NULL };

static GameWindow *comboBoxPlayerTemplate[MAX_GAME_SLOTS] = {NULL,NULL,NULL,NULL,
																								NULL,NULL,NULL,NULL };

static GameWindow *comboBoxTeam[MAX_GAME_SLOTS] = {NULL,NULL,NULL,NULL,
																								NULL,NULL,NULL,NULL };

static GameWindow *comboBoxAIPersona[MAX_GAME_SLOTS] = {NULL,NULL,NULL,NULL,
																								NULL,NULL,NULL,NULL };
static NameKeyType comboBoxAIPersonaID[MAX_GAME_SLOTS] = { NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID };

static GameWindow *comboBoxHandicap[MAX_GAME_SLOTS] = {NULL,NULL,NULL,NULL,
																								NULL,NULL,NULL,NULL };
static NameKeyType comboBoxHandicapID[MAX_GAME_SLOTS] = { NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID,
																										NAMEKEY_INVALID,NAMEKEY_INVALID };

//static GameWindow *buttonStartPosition[MAX_SLOTS] = {NULL,NULL,NULL,NULL,
//																								NULL,NULL,NULL,NULL };
//
static GameWindow *buttonMapStartPosition[MAX_GAME_SLOTS] = {NULL,NULL,NULL,NULL,
																								NULL,NULL,NULL,NULL };
// 2026-12-03: the seats the layout has, from the first (InitSkirmishGameGadgets counts them)
static Int theSeatWindows = 0;
//external declarations of the Gadgets the callbacks can use

WindowLayout *skirmishMapSelectLayout = NULL;

static Int	initialGadgetDelay = 2;
static Bool justEntered = FALSE;
static Bool buttonPushed = FALSE;
static Bool stillNeedsToSetOptions = FALSE;
void skirmishUpdateSlotList( void );
void skirmishPositionStartSpots( void );
static void populateSkirmishBattleHonors( void );
// The turbo mode box, the only speed a skirmish has besides normal.  It is the fork's control, so a
// stock SkirmishGameOptionsMenu.wnd that wins over Run/Window has none and plays at normal
// speed.  The old game speed dropdown's "FPS" preference is left in the file and never read.
static Bool turboBoxChecked( void )
{
	GameWindow *checkBoxTurbo = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, checkBoxTurboID );
	return checkBoxTurbo != NULL && GadgetCheckBoxIsChecked( checkBoxTurbo );
}
Bool doUpdateSlotList = TRUE;

static Int getNextSelectablePlayer(Int start)
{
	if (!TheSkirmishGameInfo->amIHost())
		return -1;
	for (Int j=start; j<TheSkirmishGameInfo->getSlotCount(); ++j)
	{
		GameSlot *slot = TheSkirmishGameInfo->getSlot(j);
		if (slot && slot->getStartPos() == -1 && (j==TheSkirmishGameInfo->getLocalSlotNum() || slot->isAI()))
		{
			return j;
		}
	}
	return -1;
}

SkirmishPreferences::SkirmishPreferences( void )
{
	// note, the superclass will put this in the right dir automatically, this is just a leaf name
	load("Skirmish.ini");
}

SkirmishPreferences::~SkirmishPreferences()
{
}

AsciiString SkirmishPreferences::getSlotList(void)
{
	return getAsciiString("SlotList", AsciiString::TheEmptyString);
}

void SkirmishPreferences::setSlotList(void)
{
	setAsciiString("SlotList", GameInfoToAsciiString(TheSkirmishGameInfo));
}

UnicodeString SkirmishPreferences::getUserName(void)
{
	UnicodeString ret;
	SkirmishPreferences::const_iterator it = find("UserName");
	if (it == end())
	{
		IPEnumeration IPs;
		ret.translate(IPs.getMachineName());
		return ret;
	}

	ret = QuotedPrintableToUnicodeString(it->second);
	ret.trim();
	if (ret.isEmpty())
	{
		IPEnumeration IPs;
		ret.translate(IPs.getMachineName());
		return ret;
	}
	
	return ret;
}

Int SkirmishPreferences::getPreferredColor(void)
{
	Int ret;
	SkirmishPreferences::const_iterator it = find("Color");
	if (it == end())
	{
		return -1;
	}

	ret = atoi(it->second.str());
	if (ret < -1 || ret >= TheMultiplayerSettings->getNumColors())
		ret = -1;

	return ret;
}

Int SkirmishPreferences::getPreferredFaction(void)
{
	Int ret;
	SkirmishPreferences::const_iterator it = find("PlayerTemplate");
	if (it == end())
	{
		return PLAYERTEMPLATE_RANDOM;
	}

	ret = PlayerTemplateFromPreference(it->second);
	if (!IsValidPlayerTemplatePick(ret))
		ret = PLAYERTEMPLATE_RANDOM;

	if (ret >= 0)
	{
		const PlayerTemplate *fac = ThePlayerTemplateStore->getNthPlayerTemplate(ret);
		if (!fac)
			ret = PLAYERTEMPLATE_RANDOM;
		else if (fac->getStartingBuilding().isEmpty())
			ret = PLAYERTEMPLATE_RANDOM;
	}

	return ret;
}

Bool SkirmishPreferences::usesSystemMapDir(void)
{
	OptionPreferences::const_iterator it = find("UseSystemMapDir");
	if (it == end())
		return TRUE;

	if (strcasecmp(it->second.str(), "yes") == 0) {
		return TRUE;
	}
	return FALSE;
}

AsciiString SkirmishPreferences::getPreferredMap(void)
{
	AsciiString ret;
	SkirmishPreferences::const_iterator it = find("Map");
	if (it == end())
	{
		ret = getDefaultMap(TRUE);
		return ret;
	}

	ret = QuotedPrintableToAsciiString(it->second);
	ret.trim();
	if (ret.isEmpty() || !isValidMap(ret, TRUE))
	{
		ret = getDefaultMap(TRUE);
		return ret;
	}
	
	return ret;
}

static const char superweaponRestrictionKey[] = "SuperweaponRestrict";

Int SkirmishPreferences::getSuperweaponRestriction(void) const
{
  const_iterator it = find(superweaponRestrictionKey);
  if (it == end())
  {
    return SUPERWEAPONS_ALLOW;
  }

  return SuperweaponRestrictionFromPreference( it->second );
}

void SkirmishPreferences::setSuperweaponRestriction( Int restriction )
{
  AsciiString val;
  val.format( "%d", restriction );
  (*this)[superweaponRestrictionKey] = val;
}

static const char startingCashKey[] = "StartingCash";
Money SkirmishPreferences::getStartingCash(void) const
{
  const_iterator it = find(startingCashKey);
  if (it == end())
  {
    return TheMultiplayerSettings->getDefaultStartingMoney();
  }
  
  Money money;
  money.deposit( strtoulAsWindows( it->second.str() ), FALSE  );
  
  return money;
}

void SkirmishPreferences::setStartingCash( const Money & startingCash )
{
  AsciiString option;
  
  option.format( "%d", startingCash.countMoney() );
  
  (*this)[startingCashKey] = option;
}



Bool SkirmishPreferences::write(void)
{
	if (!TheSkirmishGameInfo)
		return FALSE;

	AsciiString tmp;

	tmp.format("%d", TheSkirmishGameInfo->getConstSlot(0)->getColor());
	(*this)["Color"] = tmp;

	(*this)["PlayerTemplate"] = PlayerTemplatePreference(TheSkirmishGameInfo->getConstSlot(0)->getPlayerTemplate());

	// read back through QuotedPrintableToAsciiString, whose escape is '_': a generated map's
	// "rmg_v17_..." written as it is came back as garbage and the room fell back to another map
	(*this)["Map"] = AsciiStringToQuotedPrintable(TheSkirmishGameInfo->getMap());

	(*this)["UserName"] = UnicodeStringToQuotedPrintable(TheSkirmishGameInfo->getConstSlot(0)->getName());

  setStartingCash( TheSkirmishGameInfo->getStartingCash() );
  setSuperweaponRestriction( TheSkirmishGameInfo->getSuperweaponRestriction() );
  setInt( "UnitLimit", TheSkirmishGameInfo->getUnitLimit() ? 1 : 0 );
  setInt( "IncomeSharing", TheSkirmishGameInfo->getIncomeSharing() );
  setInt( "TechRespawn", TheSkirmishGameInfo->getTechRespawn() );
  setInt( "SupplyPileLimit", TheSkirmishGameInfo->getSupplyPileLimit() );

	setSlotList();

	setInt("TurboMode", turboBoxChecked() ? 1 : 0);

	return UserPreferences::write();
}

/*
static void playerTooltip(GameWindow *window,
													WinInstanceData *instData,
													UnsignedInt mouse)
{
	Int idx = -1;
	for (Int i=1; i<MAX_SLOTS; ++i)
	{
		if (window && window == GadgetComboBoxGetEditBox(comboBoxPlayer[i]))
		{
			idx = i;
			break;
		}
	}
	if (idx == -1)
		return;

	UnicodeString tooltip;
	/// @todo get this to display the correct tooltip for the player field CCB
	tooltip.format(TheGameText->fetch("TOOLTIP:LANPlayer") );
	TheMouse->setCursorTooltip( tooltip );
}
*/

void reallyDoStart( void )
{
	if (TheGameLogic->isInGame())
		TheGameLogic->clearGameData(FALSE);

	// on the game, so the replay's header carries it as a network lobby's does
	TheSkirmishGameInfo->setTurbo( turboBoxChecked() );
	const Int maxFPS = GameEngine_matchFramesPerSecond( TheSkirmishGameInfo->getTurbo() );
	DEBUG_LOG(("Turbo mode %s: %d logic frames a second\n", TheSkirmishGameInfo->getTurbo() ? "on" : "off", maxFPS));
	// the engine, by the seats taken (Classic +): on the game, so the replay's header and the save carry it
	TheSkirmishGameInfo->setParallelEngine( GameInfo_chooseParallelEngine( TheSkirmishGameInfo ) );
	TheSkirmishGameInfo->setRulesGeneration( GameInfo_chooseRulesGeneration() );	// (G85) a new match plays today's rules

  TheWritableGlobalData->m_mapName = TheSkirmishGameInfo->getMap();
  TheSkirmishGameInfo->startGame(0);

		Bool isSkirmish = TRUE;
	const MapMetaData *md = TheMapCache->findMap(TheSkirmishGameInfo->getMap());
	if (md)
	{
		isSkirmish = md->m_isMultiplayer; // we can now select solo campaign maps in Skirmish.
	}

	// (2026-12-19) a map with 32 start spots or more is the 30-step engine's: the match is handed over
	// to generals30.exe, and this run closes (GameEngine.cpp)
	if (isSkirmish && GameEngine_handOverSkirmish( md ))
		return;

	if (isSkirmish)
	{
		InitRandom(TheSkirmishGameInfo->getSeed());

		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument(GAME_SKIRMISH);
		msg->appendIntegerArgument(DIFFICULTY_NORMAL);	// not really used; just specified so we can add the game speed last
		msg->appendIntegerArgument(0);									// not really used; just specified so we can add the game speed last
		msg->appendIntegerArgument(maxFPS);							// FPS limit
	}
	else
	{
		/* A solo campaign map can be launched from the skirmish menu, and it runs as
			 GAME_SINGLE_PLAYER - which is seeded with 0 everywhere else in the game.  EA seeded it
			 with the skirmish lobby's seed here and nowhere else, so the same mission played from the
			 two menus was not the same mission. */
		InitRandom(0);

		/* Nor is it a campaign mission.  The campaign manager still held whatever campaign was played
			 last, so the load picked that campaign's screen and read the briefing of a mission that was
			 not being played - or of none, when that campaign had been played through. */
		TheCampaignManager->setCampaign( AsciiString::TheEmptyString );

		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
		msg->appendIntegerArgument(DIFFICULTY_NORMAL);	// not really used; just specified so we can add the game speed last
		msg->appendIntegerArgument(0);									// not really used; just specified so we can add the game speed last
		msg->appendIntegerArgument(maxFPS);							// FPS limit
	}
}

static MessageBoxReturnType cancelStartBecauseOfNoCD( void *userData )
{
	buttonPushed = FALSE;
	return MB_RETURN_CLOSE;
}

Bool IsFirstCDPresent(void)
{
#if !defined(_INTERNAL) && !defined(_DEBUG)
	return TheFileSystem->areMusicFilesOnCD();
#else
	return TRUE;
#endif
}

static MessageBoxReturnType checkCDCallback( void *userData )
{
	if (!IsFirstCDPresent())
	{
		return (IsFirstCDPresent())?MB_RETURN_CLOSE:MB_RETURN_KEEPOPEN;
	}
	else
	{
		gameStartCallback callback = (gameStartCallback)userData;
		if (callback)
			callback();
		return MB_RETURN_CLOSE;
	}
}

void CheckForCDAtGameStart( gameStartCallback callback )
{
	if (!IsFirstCDPresent())
	{
		// popup a dialog asking for a CD
		ExMessageBoxOkCancel(TheGameText->fetch("GUI:InsertCDPrompt"), TheGameText->fetch("GUI:InsertCDMessage"),
			(void *)callback, checkCDCallback, cancelStartBecauseOfNoCD);
	}
	else
	{
		callback();
	}
}

Bool sandboxOk = FALSE;
static void startPressed(void)
{
	if (FitRandomMapToRoom(TheSkirmishGameInfo))
	{
		skirmishPositionStartSpots();
		skirmishUpdateSlotList();
	}

	Bool isReady = FALSE;
	// an observer takes no start spot (the room's test seats one)
	Int playerCount = TheSkirmishGameInfo->getNumNonObserverPlayers();
	AsciiString lowerMap = TheSkirmishGameInfo->getMap();
	lowerMap.toLower();
	std::map<AsciiString, MapMetaData>::iterator it = TheMapCache->find(lowerMap);
	if (it == TheMapCache->end())
	{
		buttonPushed = FALSE;
		MessageBoxOk(TheGameText->fetch("GUI:ErrorStartingGame"), TheGameText->fetch("GUI:CantFindMap"), NULL);
	}
	MapMetaData mmd = it->second;
	if(playerCount > mmd.m_numPlayers)
	{
		buttonPushed = FALSE;
		UnicodeString msg;
		msg.format(TheGameText->fetch("GUI:TooManyPlayers"), mmd.m_numPlayers);
		MessageBoxOk(TheGameText->fetch("GUI:ErrorStartingGame"), msg, NULL);
	}
	/*
  else if (playerCount < 2 && !sandboxOk)
  {
		sandboxOk = TRUE;
		MessageBoxOk(TheGameText->fetch("GUI:ErrorStartingGame"), TheGameText->fetch("GUI:SandboxWarning"), NULL);
  }
	*/
	else
	{
		isReady = TRUE;
	}
	
	if(isReady)
	{
		CheckForCDAtGameStart( reallyDoStart );
	}

}//void startPressed(void)

/////////////////////////////////////////////////////
// MapSelectorTooltip - shows tooltips for the tech buildings 
//											and supply depots
// Added By : Sadullah Nader
/////////////////////////////////////////////////////
void MapSelectorTooltip(GameWindow *window,
												WinInstanceData *instData,
												UnsignedInt mouse)
{
	Int x, y;
	x = LOLONGTOSHORT(mouse);
	y = HILONGTOSHORT(mouse);

	Int pixelX, pixelY;
	window->winGetScreenPosition(&pixelX, &pixelY);

	const Image *image = TheMappedImageCollection->findImageByName("TecBuilding");
	const Image *image2 = TheMappedImageCollection->findImageByName("Cash");


	ICoord2DList::iterator it = TheSupplyAndTechImageLocations.m_techPosList.begin();
	ICoord2DList::iterator it2 = TheSupplyAndTechImageLocations.m_supplyPosList.begin();
	
	if( image )
	{
		// Check to see if we mouse over a tech building 
		while(it != TheSupplyAndTechImageLocations.m_techPosList.end())
		{
			if ((x > (pixelX + it->x) && x < (pixelX + it->x + SUPPLY_TECH_SIZE)) 
				  && ( y > (pixelY + it->y) && y < (pixelY + it->y + SUPPLY_TECH_SIZE)))
			{
				TheMouse->setCursorTooltip( TheGameText->fetch("TOOLTIP:TechBuilding"), -1, NULL); //, 1.5f
				return;
			}
			it++;
		}
	}

	if (image2)
	{
		// Check to see if we mouse over a supply dock
		while (it2 != TheSupplyAndTechImageLocations.m_supplyPosList.end())
		{
			if ((x > (pixelX + it2->x) && x < (pixelX + it2->x + SUPPLY_TECH_SIZE))
					 && ( y > (pixelY + it2->y) && y < (pixelY + it2->y + SUPPLY_TECH_SIZE)))
			{
				TheMouse->setCursorTooltip( TheGameText->fetch("TOOLTIP:SupplyDock"), -1, NULL); // , 1.5f
				break;
			}
			it2++;
		}
	}
	
}


void positionStartSpotControls( GameWindow *win, GameWindow *mapWindow, Coord3D *pos, MapMetaData *mmd, GameWindow *buttonMapStartPositions[])
{
	if(!win || !mmd || !mapWindow || !buttonMapStartPositions)
		return;
	DEBUG_ASSERTCRASH(win && mmd,("positionStartSpotControls:: we don't have a window to position or any mapmetadata"));
	ICoord2D winMapSize, winMapPos, gadgetPos, gadgetSize;
	mapWindow->winGetSize(&winMapSize.x, &winMapSize.y);
	mapWindow->winGetScreenPosition(&winMapPos.x, &winMapPos.y);
	win->winGetSize(&gadgetSize.x, &gadgetSize.y);
	ICoord2D ul, lr;
	findDrawPositions(0,0, winMapSize.x, winMapSize.y,mmd->m_extent, &ul, &lr);
	Int smallWidth = lr.x - ul.x;
	Int smallHeight= lr.y - ul.y;
	
	// When we actually draw the map, save off it's screen position and use that instead of the map window's position/size
	Real position;
	position = (pos->x - mmd->m_extent.lo.x) / (mmd->m_extent.hi.x - mmd->m_extent.lo.x);
	gadgetPos.x = (position * smallWidth) - gadgetSize.x /2 + ul.x;// + winMapPos.x;

	position = (pos->y - mmd->m_extent.lo.y) / (mmd->m_extent.hi.y - mmd->m_extent.lo.y);
	gadgetPos.y = ((1- position) * smallHeight) - gadgetSize.y /2 + ul.y;// + winMapPos.y;
	
	

	// loop through and make sure we're not on top of anyone else
	for(Int i = 0; i < MAX_GAME_SLOTS; ++i)
	{
		if(buttonMapStartPositions[i] == win)
			break;
		if(buttonMapStartPositions[i] == NULL)
			continue;	// a room with fewer spots than the map
		ICoord2D tempPos;
		buttonMapStartPositions[i]->winGetScreenPosition(&tempPos.x, &tempPos.y);
		// we're inside the other gadget
		if(gadgetPos.x > tempPos.x && gadgetPos.x < tempPos.x + gadgetSize.x
				&& gadgetPos.y > tempPos.y && gadgetPos.y < tempPos.y + gadgetSize.y)
		{
			Int closerRight = tempPos.x + gadgetSize.x - gadgetPos.x;
			Int closerBottom = tempPos.y + gadgetSize.y - gadgetPos.y;
			// we're closer to the right then the bottom
			if( closerRight < closerBottom)
				gadgetPos.x = tempPos.x + gadgetSize.x + 1;
			else if( closerBottom < closerRight)
				gadgetPos.y = tempPos.y + gadgetSize.y + 1;
			else
			{
				gadgetPos.x = tempPos.x + gadgetSize.x + 1;
				gadgetPos.y = tempPos.y + gadgetSize.y + 1;
			}
		}
	}
	win->winSetPosition(gadgetPos.x,gadgetPos.y);
}
TechAndSupplyImages TheSupplyAndTechImageLocations;

void positionAdditionalImages( MapMetaData *mmd, GameWindow *mapWindow, Bool force)
{
	TheSupplyAndTechImageLocations.m_supplyPosList.clear();
	TheSupplyAndTechImageLocations.m_techPosList.clear();

	if( !mmd || !mapWindow || mapWindow->winIsHidden())
		return;
	static MapMetaData *prevMMD = NULL;
	if(force)
		prevMMD = NULL;
	// we already populated the supply and tech image locations.
	if(mmd == prevMMD)
		return;
	ICoord2D winMapSize, winMapPos;
	mapWindow->winGetSize(&winMapSize.x, &winMapSize.y);
	mapWindow->winGetScreenPosition(&winMapPos.x, &winMapPos.y);

	//SUPPLY_TECH_SIZE
	ICoord2D ul, lr;
	findDrawPositions(0,0, winMapSize.x, winMapSize.y,mmd->m_extent, &ul, &lr);
	Int smallWidth = lr.x - ul.x;
	Int smallHeight= lr.y - ul.y;
	
	Coord3DList::iterator it = mmd->m_supplyPositions.begin();
		// loop through and make sure we're not on top of anyone else
	while( it != mmd->m_supplyPositions.end())
	{
		
		ICoord2D markerPos;

		// When we actually draw the map, save off it's screen position and use that instead of the map window's position/size
		Real position;
		position = (it->x - mmd->m_extent.lo.x) / (mmd->m_extent.hi.x - mmd->m_extent.lo.x);
		markerPos.x = (position * smallWidth) - SUPPLY_TECH_SIZE /2 + ul.x;// + winMapPos.x;

		position = (it->y - mmd->m_extent.lo.y) / (mmd->m_extent.hi.y - mmd->m_extent.lo.y);
		markerPos.y = ((1- position) * smallHeight) - SUPPLY_TECH_SIZE /2 + ul.y;// + winMapPos.y;
		TheSupplyAndTechImageLocations.m_supplyPosList.push_front(markerPos);
		it++;
	}

	it = mmd->m_techPositions.begin();
		// loop through and make sure we're not on top of anyone else
	while( it != mmd->m_techPositions.end())
	{

		ICoord2D markerPos;
		// When we actually draw the map, save off it's screen position and use that instead of the map window's position/size
		Real position;
		position = (it->x - mmd->m_extent.lo.x) / (mmd->m_extent.hi.x - mmd->m_extent.lo.x);
		markerPos.x = (position * smallWidth) - SUPPLY_TECH_SIZE /2 + ul.x;// + winMapPos.x;

		position = (it->y - mmd->m_extent.lo.y) / (mmd->m_extent.hi.y - mmd->m_extent.lo.y);
		markerPos.y = ((1- position) * smallHeight) - SUPPLY_TECH_SIZE /2 + ul.y;// + winMapPos.y;
		TheSupplyAndTechImageLocations.m_techPosList.push_front(markerPos);
		it++;
	}


	//TheSupplyAndTechImageLocations
}

void positionStartSpots( AsciiString mapName, GameWindow *buttonMapStartPositions[], GameWindow *mapWindow)
{
	AsciiString lowerMap = mapName;
	lowerMap.toLower();
	std::map<AsciiString, MapMetaData>::iterator it = TheMapCache->find(lowerMap);
	if (it == TheMapCache->end())
	{
		mapWindow->winSetUserData(NULL);

		static const Image *unknownImage = NULL;
		if (!unknownImage)
			unknownImage = TheMappedImageCollection->findImageByName("UnknownMap");
		if (unknownImage)
		{
			mapWindow->winSetStatus(WIN_STATUS_IMAGE);
			mapWindow->winSetEnabledImage(0, unknownImage);
		}
		else
		{
			mapWindow->winClearStatus(WIN_STATUS_IMAGE);
		}

		positionAdditionalImages(NULL, mapWindow, TRUE);
		// i is used after the loop; VC6 for-scope let it escape.
		Int i;
		for (i = 0; i < MAX_GAME_SLOTS; ++i)
		{
			if (buttonMapStartPositions[i] != NULL)
			{
				buttonMapStartPositions[i]->winHide(TRUE);
			}
		}
	}
	else
	{
		MapMetaData mmd = it->second;
		
		Image *image = getMapPreviewImage(mapName);
		if (mapWindow != NULL) {
			mapWindow->winSetUserData((void *)TheMapCache->findMap(mapName));
			if(image)
			{
				mapWindow->winSetStatus(WIN_STATUS_IMAGE);
				mapWindow->winSetEnabledImage(0, image);
			}
			else
			{
				static const Image *unknownImage = NULL;
				if (!unknownImage)
					unknownImage = TheMappedImageCollection->findImageByName("UnknownMap");
				if (unknownImage)
				{
					mapWindow->winSetStatus(WIN_STATUS_IMAGE);
					mapWindow->winSetEnabledImage(0, unknownImage);
				}
				else
				{
					mapWindow->winClearStatus(WIN_STATUS_IMAGE);
				}
			}
		}

		positionAdditionalImages(&mmd, mapWindow, TRUE);

		AsciiString waypointName;				
		// The "hide the rest" loop below picks up where this one stopped, so i has
		// to outlive the VC6 for-scope.
		Int i;
		// 2026-12-03: every caller's spots run to MAX_GAME_SLOTS, the ones past its layout's NULL
		for(i = 0; i < mmd.m_numPlayers && mmd.m_isMultiplayer && i < MAX_GAME_SLOTS; ++i )
		{
			waypointName.format("Player_%d_Start", i+1); // start pos waypoints are 1-based
			WaypointMap::iterator wmIt = mmd.m_waypoints.find(waypointName);
			if( wmIt != mmd.m_waypoints.end())
			{
				Coord3D *pos = &wmIt->second;
				positionStartSpotControls(buttonMapStartPositions[i], mapWindow,pos, &mmd, buttonMapStartPositions);
				if (buttonMapStartPositions[i] != NULL)
				{
					buttonMapStartPositions[i]->winHide(FALSE);
				}
			}
			else
			{
				DEBUG_ASSERTCRASH(FALSE,("positionStartSpots:: someone messed with the map cash.  We couldn't find waypoint <%s> in map <%s>", waypointName.str(),lowerMap.str()));
			}
		}	
		// hide the rest
		for (; i < MAX_GAME_SLOTS; ++i)
		{
			if (buttonMapStartPositions[i] != NULL)
			{
				buttonMapStartPositions[i]->winHide(TRUE);
			}
		}
	}
}

void positionStartSpots( GameInfo *myGame, GameWindow *buttonMapStartPositions[], GameWindow *mapWindow)
{
	AsciiString localMapFname = myGame->getMap();
	if (!myGame->isGameInProgress())
	{
		Int localIdx = myGame->getLocalSlotNum();
		if (localIdx == -1)
			localMapFname = AsciiString::TheEmptyString;
		else
		{
			if (!myGame->getConstSlot(localIdx)->hasMap())
			{
				localMapFname = AsciiString::TheEmptyString;
			}
		}
	}
	// A generated map shows the shipped map it is made from (Surprise me the unknown map) until the
	// match loads.  Its spots, depots and tech are not that map's, so none is shown and nobody picks
	// a spot: every seat starts where the map puts it.
	if (isGeneratedMapPath(localMapFname))
	{
		AsciiString templatePath;
		generatedMapTemplate(localMapFname, templatePath);
		positionStartSpots(templatePath, buttonMapStartPositions, mapWindow);
		mapWindow->winSetUserData(NULL);
		positionAdditionalImages(NULL, mapWindow, TRUE);
		for (Int i = 0; i < MAX_GAME_SLOTS; ++i)
		{
			if (buttonMapStartPositions[i] != NULL)
				buttonMapStartPositions[i]->winHide(TRUE);
		}
		return;
	}
	positionStartSpots(localMapFname, buttonMapStartPositions, mapWindow);
}

// A start spot draws as the button it is; a taken one then has its dark middle filled with its player's
// colour, the blue ring left as it was, and the seat's number on it in black or white, whichever reads
// better on that colour.  2026-12-03: the player's own colour, never the team's (the team colours
// past the first four looked like stray players' colours), and a seat that picked its army has that
// army's logo over the spot, sized to the ring, with the number on it in the player's colour.  The colour is
// kept here by window, not in the button's user data, which the push button's own draw reads as its
// PushButtonData.  The skirmish, LAN or online room and the load screen each own one set of spots,
// so two sets cover every screen that shows them.
struct StartSpotFill
{
	GameWindow *spot;
	Color fill;	// 0 for an open spot
	const Image *logo;	// the seat's army's logo, NULL for a random army
};

// Where each logo's middle lies in its 48 pixel cell (the alpha's box; China's and the GLA's the middle of
// their round seal, which the beast's head on top would pull up), so the logo sits on the ring's middle.
struct StartSpotLogoAnchor
{
	const char *image;
	Real x, y;
};
static const StartSpotLogoAnchor theStartSpotLogoAnchors[] =
{
	{ "China_Logo", 24.5f, 26.5f },		// the seal's circle, 36 across: it sets the size of them all
	{ "GLA_Logo", 23.5f, 26.0f },
	{ "USA_Logo", 24.0f, 22.5f },
	{ "USA_Superweapon", 23.0f, 25.0f },
	{ "USA_Laser", 23.0f, 24.5f },
	{ "USA_Air", 23.5f, 23.5f },
	{ "China_Tank", 23.5f, 26.5f },
	{ "China_Infantry", 24.0f, 23.0f },
	{ "China_Nuke", 23.5f, 24.0f },
	{ "GLA_Toxin", 24.0f, 25.0f },
	{ "GLA_Demo", 20.5f, 23.0f },
	{ "GLA_Stealth", 23.5f, 23.5f },
};
static const Real START_SPOT_LOGO_CELL = 48.0f;
static const Real START_SPOT_LOGO_SEAL = 36.0f;		// China's seal across, in the cell
// the ring's middle and width in the spot's own box (Art/Textures/ReforgedLobbySpot.tga, EA's PlayerStart)
static const Real START_SPOT_RING_MIDDLE = 0.47f;
static const Real START_SPOT_RING_ACROSS = 0.94f;

/// the logo of the army a seat picked: a general's own, or America's, China's or the GLA's for the plain
/// sides (PlayerTemplate GeneralImage); a random army, a random pool, an observer or a side without one: NULL
static const Image *startSpotLogo( const GameSlot *gs )
{
	const Int pick = gs->getPlayerTemplate();
	if ( pick < 0 || ThePlayerTemplateStore == NULL || pick >= ThePlayerTemplateStore->getPlayerTemplateCount() )
		return NULL;
	const PlayerTemplate *pt = ThePlayerTemplateStore->getNthPlayerTemplate( pick );
	return pt ? pt->getGeneralImage() : NULL;
}

static void drawStartSpotLogo( const Image *logo, Int x, Int y, Int width, Int height )
{
	Real anchorX = START_SPOT_LOGO_CELL / 2.0f, anchorY = START_SPOT_LOGO_CELL / 2.0f;
	for ( Int i = 0; i < (Int)ARRAY_SIZE( theStartSpotLogoAnchors ); ++i )
	{
		if ( logo->getName().compareNoCase( theStartSpotLogoAnchors[ i ].image ) == 0 )
		{
			anchorX = theStartSpotLogoAnchors[ i ].x;
			anchorY = theStartSpotLogoAnchors[ i ].y;
			break;
		}
	}
	// the whole cell, at the size that lays China's seal on the ring
	const Real across = START_SPOT_RING_ACROSS * (Real)min( width, height );
	const Real cell = across * START_SPOT_LOGO_CELL / START_SPOT_LOGO_SEAL;
	const Real middleX = (Real)x + START_SPOT_RING_MIDDLE * (Real)width;
	const Real middleY = (Real)y + START_SPOT_RING_MIDDLE * (Real)height;
	const Int left = REAL_TO_INT_FLOOR( middleX - anchorX / START_SPOT_LOGO_CELL * cell + 0.5f );
	const Int top = REAL_TO_INT_FLOOR( middleY - anchorY / START_SPOT_LOGO_CELL * cell + 0.5f );
	const Int size = REAL_TO_INT_FLOOR( cell + 0.5f );
	TheDisplay->drawImage( logo, left, top, left + size, top + size );
}

/// the number over a logo: in the player's colour, ringed in black or white so it reads on the logo either way
static void drawStartSpotNumberOnLogo( DisplayString *number, Int x, Int y, Color fill )
{
	const Color ring = LobbyTextColorOn( fill );
	static const Int AROUND[ 8 ][ 2 ] = { { -1, -1 }, { 0, -1 }, { 1, -1 }, { -1, 0 }, { 1, 0 }, { -1, 1 }, { 0, 1 }, { 1, 1 } };
	for ( Int i = 0; i < 8; ++i )
		number->draw( x + AROUND[ i ][ 0 ], y + AROUND[ i ][ 1 ], ring, 0 );
	number->draw( x, y, fill, 0 );
}
static StartSpotFill theStartSpotFills[MAX_GAME_SLOTS * 2];
static GameWinDrawFunc theStartSpotButtonDraw = NULL;

static StartSpotFill *startSpotFill( GameWindow *spot )
{
	StartSpotFill *freeEntry = NULL;
	for ( Int i = 0; i < (Int)ARRAY_SIZE(theStartSpotFills); ++i )
	{
		if ( theStartSpotFills[i].spot == spot )
			return &theStartSpotFills[i];
		if ( freeEntry == NULL && theStartSpotFills[i].spot == NULL )
			freeEntry = &theStartSpotFills[i];
	}
	// a full table means a third set of spots is alive: start the table over for the newest one
	if ( freeEntry == NULL )
	{
		memset( theStartSpotFills, 0, sizeof( theStartSpotFills ) );
		freeEntry = &theStartSpotFills[0];
	}
	freeEntry->spot = spot;
	freeEntry->fill = 0;
	freeEntry->logo = NULL;
	return freeEntry;
}

static void drawStartSpot( GameWindow *window, WinInstanceData *instData )
{
	theStartSpotButtonDraw( window, instData );
	const StartSpotFill *spotFill = startSpotFill( window );
	const Color fill = spotFill->fill;
	if ( fill == 0 )
		return;
	Int x, y, width, height;
	window->winGetScreenPosition( &x, &y );
	window->winGetSize( &width, &height );
	// colour only the stock spot's dark middle, inside its blue ring
	LobbyStartSpotFill( x, y, width, height, fill );
	if ( spotFill->logo )
		drawStartSpotLogo( spotFill->logo, x, y, width, height );
	DisplayString *number = instData->getTextDisplayString();
	// the number in the bold of the button's own face, so it holds up on a bright disc
	GameFont *font = number->getFont();
	if ( !font->bold )
		number->setFont( TheFontLibrary->getFont( font->nameString, font->pointSize, TRUE ) );
	Int textWidth, textHeight;
	number->getSize( &textWidth, &textHeight );
	const Int textX = x + (width - textWidth) / 2, textY = y + (height - textHeight) / 2;
	if ( spotFill->logo )
		drawStartSpotNumberOnLogo( number, textX, textY, fill );
	else
		number->draw( textX, textY, LobbyTextColorOn( fill ), 0 );
}

void updateMapStartSpots( GameInfo *myGame, GameWindow *buttonMapStartPositions[], Bool onLoadScreen )
{
	AsciiString lowerMap = myGame->getMap();
	lowerMap.toLower();
	std::map<AsciiString, MapMetaData>::iterator it = TheMapCache->find(lowerMap);
	if (it == TheMapCache->end())
	{
		for (Int i = 0; i < MAX_GAME_SLOTS; ++i)
    {
      if ( buttonMapStartPositions[i] != NULL )
      {
  			buttonMapStartPositions[i]->winHide(TRUE);
      }
    }
		return;
	}
	MapMetaData mmd = it->second;

	for(Int i = 0; i < MAX_GAME_SLOTS; ++i)
	{
    if ( buttonMapStartPositions[i] != NULL )
    {
		  GadgetButtonSetText(buttonMapStartPositions[i], UnicodeString::TheEmptyString);
		  if ( buttonMapStartPositions[i]->winGetDrawFunc() != drawStartSpot )
		  {
			  theStartSpotButtonDraw = buttonMapStartPositions[i]->winGetDrawFunc();
			  buttonMapStartPositions[i]->winSetDrawFunc( drawStartSpot );
		  }
		  startSpotFill( buttonMapStartPositions[i] )->fill = 0;
		  startSpotFill( buttonMapStartPositions[i] )->logo = NULL;
		  if (!onLoadScreen)
		  {
			  buttonMapStartPositions[i]->winSetTooltip(TheGameText->fetch("TOOLTIP:StartPosition"));
		  }
    }
	}
	// 2026-12-03: seats and spots counted apart - a network room has eight seats and a map may have
	// more spots; a spot past the room's own windows is NULL
	for( Int i = 0; i < myGame->getSlotCount(); ++i)
	{
		GameSlot *gs =myGame->getSlot(i);
		if ( gs == NULL )
			continue;
		// a taken spot is filled with its player's colour (2026-12-03: not the team's), with the army's
		// logo over it when one was picked; the number stays for whoever cannot tell the colours apart
		const Int spot = onLoadScreen ? gs->getApparentStartPos() : gs->getStartPos();
		if (spot < 0 || spot >= mmd.m_numPlayers || spot >= MAX_GAME_SLOTS || buttonMapStartPositions[spot] == NULL)
			continue;
		if (gs->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER)
		{
			startSpotFill(buttonMapStartPositions[spot])->fill = LobbySeatColor(gs);
			startSpotFill(buttonMapStartPositions[spot])->logo = startSpotLogo(gs);
		}
		// the seat's number as digits: the string table's NUMBER:n stops at 8, and seat 10 showed
		// "MISSING: NUMBER:10"
		UnicodeString displayNumber;
		displayNumber.format(u"%d", i + 1);
		if(onLoadScreen)
		{
			if(gs->getApparentStartPos() >=0 && gs->getApparentStartPos() < mmd.m_numPlayers && gs->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER )
			{
				GadgetButtonSetText(buttonMapStartPositions[gs->getApparentStartPos()], displayNumber);
			}
		}
		else
		{
			if(gs->getStartPos() >=0 && gs->getStartPos() < mmd.m_numPlayers && gs->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER )
			{
				GadgetButtonSetText(buttonMapStartPositions[gs->getStartPos()], displayNumber);
				//Added By Sadullah Nader
				//Fix for no tooltips at start positions
				//added start position tooltip
				//Fixed again to show the right number , ie "i + 1"
				UnicodeString temp;
				temp.format(TheGameText->fetch("TOOLTIP:StartPositionN"), i + 1);
				buttonMapStartPositions[gs->getStartPos()]->winSetTooltip(temp);
			}
		}
	}
}

static void handlePlayerSelection(int index)
{
  if( index == 0 || index >= theSeatWindows)
    return;

	GameWindow *combo = comboBoxPlayer[index];
	Int playerType, selIndex;
	GadgetComboBoxGetSelectedPos(combo, &selIndex);
  UnicodeString title = GadgetComboBoxGetText(combo);
	playerType = (Int)(intptr_t)GadgetComboBoxGetItemData(combo, selIndex);
	GameInfo *myGame = TheSkirmishGameInfo;

	if (myGame)
	{
		GameSlot * slot = myGame->getSlot(index);
    if(!slot)
      return;
    slot->setState(SlotState(playerType), title);
    
	}
  //skirmishUpdateSlotList();
}

static void handleColorSelection(int index)
{
	GameWindow *combo = comboBoxColor[index];
	Int color, selIndex;
	GadgetComboBoxGetSelectedPos(combo, &selIndex);
	color = (Int)(intptr_t)GadgetComboBoxGetItemData(combo, selIndex);

	GameInfo *myGame = TheSkirmishGameInfo;

	if (myGame)
	{
		GameSlot * slot = myGame->getSlot(index);
    if(!slot)
      return;
		if (color == slot->getColor())
			return;

		if (color >= -1 && color < TheMultiplayerSettings->getNumColors())
		{
			Bool colorAvailable = TRUE;
			if(color != -1 )
			{
				for(Int i=0; i <myGame->getSlotCount(); i++)
				{
					GameSlot *checkSlot = myGame->getSlot(i);
					if(checkSlot && color == checkSlot->getColor() && slot != checkSlot)
					{
						colorAvailable = FALSE;
						break;
					}
				}
			}
			if(!colorAvailable)
				return;
		  }
    slot->setColor(color);
  }
  //skirmishUpdateSlotList();
}

static void handlePlayerTemplateSelection(int index)
{
	GameWindow *combo = comboBoxPlayerTemplate[index];
	Int playerTemplate, selIndex;
	GadgetComboBoxGetSelectedPos(combo, &selIndex);
	playerTemplate = (Int)(intptr_t)GadgetComboBoxGetItemData(combo, selIndex);
	GameInfo *myGame = TheSkirmishGameInfo;

	if (myGame)
	{
		GameSlot * slot = myGame->getSlot(index);
    if(!slot)
      return;
		if (playerTemplate == slot->getPlayerTemplate())
			return;

		slot->setPlayerTemplate(playerTemplate);
	}
  //skirmishUpdateSlotList();
}

static void handleStartPositionSelection(int index, Int position)
{

	GameInfo *myGame = TheSkirmishGameInfo;

	if (myGame)
	{
		GameSlot * slot = myGame->getSlot(index);
		if (position == slot->getStartPos())
			return;
		if( position < 0)
		{
			slot->setStartPos(position);
			return;
		}

		Bool isAvailable = TRUE;
		for(Int i = 0; i < myGame->getSlotCount(); ++i)
		{
			if(i != index && myGame->getSlot(i)->getStartPos() == position)
			{
				isAvailable = FALSE;
				break;
			}
		}
		if(isAvailable)
		{
			slot->setStartPos(position);
		}
	}
}

static void handleTeamSelection(int index)
{
	GameWindow *combo = comboBoxTeam[index];
	Int team, selIndex;
	GadgetComboBoxGetSelectedPos(combo, &selIndex);
	team = (Int)(intptr_t)GadgetComboBoxGetItemData(combo, selIndex);
	GameInfo *myGame = TheSkirmishGameInfo;

	if (myGame)
	{
		GameSlot * slot = myGame->getSlot(index);
    if(!slot)
      return;
		if (team == slot->getTeamNumber())
			return;

		slot->setTeamNumber(team);
		SeatGrid_teamPicked();		// (G26) a team picked by hand: the Mode's teams become the player's own
	}
  //skirmishUpdateSlotList();
}

static void handleStartingCashSelection()
{
  GameInfo *myGame = TheSkirmishGameInfo;
  
  if (myGame)
  {
    //
    // Uninitialised, and the getter leaves it alone when there is nothing selected or no window to
    // ask - so what got handed to GadgetComboBoxGetItemData as a list index was whatever had been
    // on the stack.
    //
    Int selIndex = -1;
    GadgetComboBoxGetSelectedPos(comboBoxStartingCash, &selIndex);
    if (selIndex < 0)
      return;

    Money startingCash;
    startingCash.deposit( (UnsignedInt)(uintptr_t)GadgetComboBoxGetItemData( comboBoxStartingCash, selIndex ), FALSE );
    myGame->setStartingCash( startingCash );
  }
}

static void handleSuperweaponSelection()
{
  GameInfo *myGame = TheSkirmishGameInfo;

  if (myGame && comboBoxSuperweapons)
  {
    myGame->setSuperweaponRestriction( SuperweaponRestrictionFromComboBox( comboBoxSuperweapons ) );
  }
}

static void handleIncomeSharingSelection()
{
  if (comboBoxIncomeSharing)
    TheSkirmishGameInfo->setIncomeSharing( IncomeSharingFromComboBox( comboBoxIncomeSharing ) );
}

static void handleTechRespawnSelection()
{
  if (comboBoxTechRespawn)
    TheSkirmishGameInfo->setTechRespawn( TechRespawnFromComboBox( comboBoxTechRespawn ) );
}

static void handleSupplyPileLimitSelection()
{
  if (comboBoxSupplyPileLimit)
    TheSkirmishGameInfo->setSupplyPileLimit( SupplyPileLimitFromComboBox( comboBoxSupplyPileLimit ) );
}


//-------------------------------------------------------------------------------------------------
/** Initialize the Gadgets Options Menu */
//-------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
// The seats past eight, the choices over them and Fill in the blanks are SeatGrid.cpp's, for the network room has them
// too (G560, 2026-12-24).  This is what the skirmish room tells it about itself.
// ------------------------------------------------------------------------------------------------

static GameInfo *skirmishGame( void )
{
	return TheSkirmishGameInfo;
}

static Bool skirmishMayChange( void )
{
	return TRUE;
}

static Bool skirmishSeatsChanged( void )
{
	sandboxOk = FALSE;
	skirmishUpdateSlotList();
	return TRUE;
}

static const SeatGridRoom theSkirmishSeats =
{
	"SkirmishGameOptionsMenu.wnd", "SubParent", "Line", NULL, NULL, NULL, "Skirmish.ini", "SKIRMISH ROOM", 916, MAX_GAME_SLOTS, TRUE,
	skirmishGame, skirmishMayChange, skirmishSeatsChanged, skirmishUpdateSlotList
};

/** (G26: a 16-player map's 16 seats stayed on an 8-player map, and the match could not be started) A
	* map picked over the room: the seats past its players closed, computers and all, and the seats a
	* bigger map adds open, as a new seat starts.  The player's own seat is the first and stays.  The map select
	* screen calls this when a map is picked. */
void SkirmishFitSeatsToMap( Int oldPlayers, Int newPlayers )
{
	if ( TheSkirmishGameInfo == NULL || newPlayers <= 0 )
		return;
	Int closed = 0, opened = 0;
	for ( Int i = 1; i < TheSkirmishGameInfo->getSlotCount(); ++i )
	{
		GameSlot *slot = TheSkirmishGameInfo->getSlot( i );
		if ( slot == NULL )
			continue;
		if ( i >= newPlayers )
		{
			if ( slot->getState() != SLOT_CLOSED )
			{
				slot->setState( SLOT_CLOSED );
				++closed;
			}
		}
		else if ( i >= oldPlayers && slot->getState() == SLOT_CLOSED )
		{
			slot->setState( SLOT_OPEN );
			++opened;
		}
	}
	DEBUG_LOG(( "SKIRMISH ROOM: a map of %d players after one of %d: %d seats closed, %d opened\n", newPlayers, oldPlayers,
		closed, opened ));
}

// ------------------------------------------------------------------------------------------------
// 2026-12-03: the room's own test, ZH_REPLAY_AUTOTEST "61:1" with a replay named (GameEngine.cpp): the
// game opens the skirmish room instead of playing the replay, on the replay's map; puts a computer in every seat
// the map has, in the colours past sixteen and teams of four; and takes pictures of the room as this screen lays
// it out, as a 16:9 or 21:9 screen does (two columns), with 24 and 32 seats taken, scrolled to the top and the
// foot, with three and four columns, and with the colour and team lists open.  Then the local player watches as
// an observer while sixteen computers play the match the room holds: a picture a minute in, and the game quits
// after a minute and a half.  "61:2" stops after the room's pictures.  Nothing is written but pictures and the
// room's own Skirmish.ini, which the test leaves as it found it.
// (G24) "61:3", the way back from a match: the room on the replay's map with the player's own columns, a
// picture, then the match it holds (the player watching, so no record of his is written; computers in the
// map's seats) until twenty seconds in, when it ends as the quit menu's Exit ends a match (MSG_CLEAR_GAME_DATA):
// the score screen, a picture, its OK as a click does, the room again - set up again over its own windows, as
// after any match - a picture, and the game quits.  "61:4" the same with the room's old way back (its windows
// not put home), to see what that did.
// (G26) "61:5", the room's Mode, Computers, bands and numbers: the room with the player's own columns, the player
// and nine computers (four in colours, five random), two seats open; pictures of the room, the Mode list and the
// Computers list open, seats' numbers clicked as the mouse clicks them, four teams, an 8-player map picked and the
// 16-player one again; then the game quits.  Skirmish.ini's Mode and Computers are put back as the test found them,
// and no match is started, so nothing else of the player's is written.
// ------------------------------------------------------------------------------------------------
static Int theLobbyTestStep = -1;
static Int theLobbyTestBigPlayers = 40;		///< (G49c) the big Rebirth Valley map's players in test 61:7 (40) or 61:8 (48)
static Bool theLobbyTestMatchScroll = FALSE;	///< (G50) test 61:9's match: the lists are scrolled
static Int theLobbyTestMatchStep = 0;
static UnsignedInt theLobbyTestNextAt = 0;
static Bool theLobbyTestStarted = FALSE;
static AsciiString theLobbyTestMap;

static Int lobbyTestValue( void )
{
	const char *spec = getenv( "ZH_REPLAY_AUTOTEST" );
	if( spec == NULL )
		return 0;
	Int value = 0;
	const char *at = spec;
	while( *at )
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
			value = (Int)number;
		if( *at != ',' )
			break;
		++at;
	}
	return value;
}

Bool SkirmishLobbyTest_wanted( void )
{
	return lobbyTestValue() > 0;
}

void SkirmishLobbyTest_setMap( const AsciiString &map )
{
	theLobbyTestMap = map;
}

static void lobbyTestLog( const char *what )
{
	const SeatGridView view = SeatGrid_view();
	DEBUG_LOG(( "LOBBY TEST: %s: map '%s', %d seats in the layout, shown %d, columns %d, rows %d (%d in view), first row %d of %d\n",
		what, TheSkirmishGameInfo->getMap().str(), theSeatWindows, view.shown, view.columns, view.rows, view.rowsInView,
		view.firstRow, view.lastFirstRow ));
	for( Int i = 0; i < TheSkirmishGameInfo->getSlotCount(); ++i )
	{
		const GameSlot *slot = TheSkirmishGameInfo->getConstSlot( i );
		if( slot == NULL || !slot->isOccupied() )
			continue;
		Int x = 0, y = 0;
		if( SeatGrid_card( i ) )
			SeatGrid_card( i )->winGetScreenPosition( &x, &y );
		DEBUG_LOG(( "LOBBY TEST:   seat %d: state %d, army %d, colour %d, team %d, card at %d,%d\n", i, (Int)slot->getState(),
			slot->getPlayerTemplate(), slot->getColor(), slot->getTeamNumber(), x, y ));
	}
}

/// a computer in each of the seats from..to-1, the colours from firstColour on, teams of four counted from seat teamFrom
static void lobbyTestFill( Int from, Int to, Int firstColour, Int teamFrom )
{
	static const SlotState levels[] = { SLOT_EASY_AI, SLOT_MED_AI, SLOT_BRUTAL_AI };
	for( Int i = from; i < to && i < TheSkirmishGameInfo->getSlotCount(); ++i )
	{
		GameSlot seat;
		seat.setState( levels[ i % 3 ] );
		const Int colour = firstColour + ( i - from );
		seat.setColor( colour < TheMultiplayerSettings->getNumColors() ? colour : -1 );
		seat.setTeamNumber( ( i - teamFrom ) / 4 );
		seat.setPlayerTemplate( PLAYERTEMPLATE_RANDOM );
		seat.setStartPos( -1 );
		TheSkirmishGameInfo->setSlot( i, seat );
	}
}

/// (2026-12-03) armies and start spots for the room's pictures: every seat of the map on its own spot,
/// in the armies with a logo one after another, every fourth seat left random (a spot of colour and number alone)
static void lobbyTestArmies( Int from, Int to, Int mapSeats )
{
	std::vector< Int > armies;
	for( Int t = 0; ThePlayerTemplateStore && t < ThePlayerTemplateStore->getPlayerTemplateCount(); ++t )
	{
		const PlayerTemplate *pt = ThePlayerTemplateStore->getNthPlayerTemplate( t );
		if( pt && pt->isPlayableSide() && pt->getGeneralImage() != NULL )
			armies.push_back( t );
	}
	for( Int i = from; i < to && i < TheSkirmishGameInfo->getSlotCount(); ++i )
	{
		GameSlot *seat = TheSkirmishGameInfo->getSlot( i );
		if( seat == NULL || !seat->isOccupied() )
			continue;
		seat->setPlayerTemplate( ( i % 4 == 3 || armies.empty() ) ? PLAYERTEMPLATE_RANDOM : armies[ i % armies.size() ] );
		seat->setStartPos( i < mapSeats ? i : -1 );
	}
}

/// (2026-12-03) a room's box set as a player would leave it: the entry carrying this data
static void lobbyTestChoose( GameWindow *combo, Int data )
{
	if( combo == NULL )
		return;
	for( Int i = 0; i < GadgetComboBoxGetLength( combo ); ++i )
	{
		if( (Int)(intptr_t)GadgetComboBoxGetItemData( combo, i ) == data )
		{
			GadgetComboBoxSetSelectedPos( combo, i, TRUE );
			return;
		}
	}
}

/// Skirmish.ini's SeatColumns as the test found it: the columns box writes it
static Bool theLobbyTestHadColumns = FALSE;
static Int theLobbyTestColumnsWas = 0;
static void lobbyTestRestoreColumns( void )
{
	SkirmishPreferences prefs;
	if( theLobbyTestHadColumns )
		prefs.setInt( SEAT_COLUMNS_KEY, theLobbyTestColumnsWas );
	else
		prefs.erase( AsciiString( SEAT_COLUMNS_KEY ) );
	prefs.UserPreferences::write();
	SeatGrid_setColumnsChoice( theLobbyTestHadColumns ? theLobbyTestColumnsWas : 0 );
}

static void lobbyTestClose( Int from )
{
	for( Int i = from; i < TheSkirmishGameInfo->getSlotCount(); ++i )
	{
		GameSlot seat;
		seat.setState( SLOT_CLOSED );
		TheSkirmishGameInfo->setSlot( i, seat );
	}
}

static void lobbyTestOpenList( GameWindow *combo, Bool open )
{
	if( combo == NULL )
		return;
	if( open )
		TheWindowManager->winSendSystemMsg( combo, GBM_SELECTED, (WindowMsgData)GadgetComboBoxGetDropDownButton( combo ), 0 );
	else
		GadgetComboBoxHideList( combo );
}

static void lobbyTestRefresh( void )
{
	skirmishPositionStartSpots();
	skirmishUpdateSlotList();
	SeatGrid_layout( TRUE );
}

/// (G24) the way back's steps: 0 off, 1 the match, 2 the match told to end, 3 the score screen up, 4 its picture
/// taken, 5 its OK pressed, 6 the room's picture taken
static Int theWayBackPhase = 0;
static UnsignedInt theWayBackAt = 0;
static const UnsignedInt WAY_BACK_FRAMES = 20 * LOGICFRAMES_PER_SECOND;

/// a window where it stands on the screen, and whether it is on it at all
static void wayBackLogWindow( GameWindow *window, const char *name )
{
	if( window == NULL )
	{
		DEBUG_LOG(( "LOBBY TEST:   %s: none\n", name ));
		return;
	}
	Int x = 0, y = 0, w = 0, h = 0;
	window->winGetScreenPosition( &x, &y );
	window->winGetSize( &w, &h );
	const Bool off = x + w <= 0 || x >= (Int)TheDisplay->getWidth() || y + h <= 0 || y >= (Int)TheDisplay->getHeight();
	const Bool cut = !off && ( x < 0 || x + w > (Int)TheDisplay->getWidth() || y + h > (Int)TheDisplay->getHeight() );
	DEBUG_LOG(( "LOBBY TEST:   %s: %d,%d %dx%d%s%s%s\n", name, x, y, w, h, window->winIsHidden() ? ", hidden" : "",
		off ? ", OFF THE SCREEN" : "", cut ? ", PARTLY OFF THE SCREEN" : "" ));
}

static void wayBackLogRoom( const char *what )
{
	lobbyTestLog( what );
	DEBUG_LOG(( "LOBBY TEST:   the screen %dx%d, columns asked for %d (%s)\n", TheDisplay->getWidth(), TheDisplay->getHeight(),
		SeatGrid_columnsChoice(), lobbyTestValue() == 4 ? "the old way back" : "the windows put home" ));
	static const char *const names[] = { "SubParent", "RulerFrame", "ButtonBack", "ButtonRecord", "ButtonStart", "MapWindow",
		"ButtonSelectMap", "SeatCard0", "SeatCard4", "SeatCard15" };
	for( Int each = 0; each < (Int)ARRAY_SIZE( names ); ++each )
		wayBackLogWindow( SeatGrid_window( names[ each ] ), names[ each ] );
}

extern Int ScoreScreenGraphs_rowCount( void );
extern Int ScoreScreenGraphs_tableBottom( void );

static void wayBackLogScore( void )
{
	DEBUG_LOG(( "LOBBY TEST: W3 the score screen: %d rows in the summary, the last ending at y %d\n",
		ScoreScreenGraphs_rowCount(), ScoreScreenGraphs_tableBottom() ));
	static const char *const names[] = { "ScoreScreen.wnd:ButtonOk", "ScoreScreen.wnd:ButtonSaveReplay", "ScoreScreen.wnd:ButtonContinue" };
	for( Int each = 0; each < (Int)ARRAY_SIZE( names ); ++each )
		wayBackLogWindow( TheWindowManager->winGetWindowFromId( NULL, NAMEKEY( names[ each ] ) ), names[ each ] );
}

/** (G24) The way back's steps after the room: GameEngine::update calls this on every pass, the match's and the
	* shell's.  The match ends as the quit menu's Exit ends it, the score screen's OK is pressed as a click
	* presses it - here, outside the shell's own update, which a popped screen's update must not be inside. */
void SkirmishLobbyTest_update( void )
{
	if( theWayBackPhase == 0 || TheGameLogic == NULL || TheShell == NULL || TheDisplay == NULL )
		return;
	const UnsignedInt now = Clock_Milliseconds();
	WindowLayout *top = TheShell->top();
	switch( theWayBackPhase )
	{
		case 1:
			if( TheGameLogic->isInGame() && !TheGameLogic->isInShellGame() && TheGameLogic->getFrame() >= WAY_BACK_FRAMES )
			{
				DEBUG_LOG(( "LOBBY TEST: W2 the match ends on frame %u as the quit menu's Exit ends it\n", TheGameLogic->getFrame() ));
				TheMessageStream->appendMessage( GameMessage::MSG_CLEAR_GAME_DATA );
				theWayBackPhase = 2;
			}
			break;
		case 2:
			if( TheShell->isShellActive() && top != NULL && top->getFilename().endsWithNoCase( "ScoreScreen.wnd" ) )
			{
				theWayBackPhase = 3;
				theWayBackAt = now + 4000;
			}
			break;
		case 3:
			if( now >= theWayBackAt )
			{
				wayBackLogScore();
				TheDisplay->takeScreenShot();
				theWayBackPhase = 4;
				theWayBackAt = now + 1500;
			}
			break;
		case 4:
			if( now >= theWayBackAt )
			{
				DEBUG_LOG(( "LOBBY TEST: W4 the score screen's OK, as a click presses it\n" ));
				TheShell->pop();
				TheCampaignManager->setCampaign( AsciiString::TheEmptyString );
				theWayBackPhase = 5;
				theWayBackAt = now + 6000;
			}
			break;
		case 5:
			if( now >= theWayBackAt && top != NULL && top->getFilename().endsWithNoCase( "SkirmishGameOptionsMenu.wnd" ) )
			{
				wayBackLogRoom( "W5 the room again after the match" );
				TheDisplay->takeScreenShot();
				theWayBackPhase = 6;
				theWayBackAt = now + 1500;
			}
			break;
		case 6:
			if( now >= theWayBackAt )
			{
				DEBUG_LOG(( "LOBBY TEST: done with the way back; quitting\n" ));
				theWayBackPhase = 0;
				TheGameEngine->setQuitting( TRUE );
			}
			break;
	}
}

/// (G26) Skirmish.ini's Mode and Computers as the test found them: the boxes write them
static Bool theLobbyTestHadMode = FALSE;
static Int theLobbyTestModeWas = 0;
static Bool theLobbyTestHadLevel = FALSE;
static Int theLobbyTestLevelWas = 0;
static void lobbyTestKeepChoices( void )
{
	SkirmishPreferences prefs;
	theLobbyTestHadMode = prefs.find( AsciiString( SEAT_GAME_MODE_KEY ) ) != prefs.end();
	theLobbyTestModeWas = prefs.getInt( SEAT_GAME_MODE_KEY, 0 );
	theLobbyTestHadLevel = prefs.find( AsciiString( SEAT_COMPUTER_LEVEL_KEY ) ) != prefs.end();
	theLobbyTestLevelWas = prefs.getInt( SEAT_COMPUTER_LEVEL_KEY, 0 );
}

static void lobbyTestRestoreChoices( void )
{
	SkirmishPreferences prefs;
	if( theLobbyTestHadMode )
		prefs.setInt( SEAT_GAME_MODE_KEY, theLobbyTestModeWas );
	else
		prefs.erase( AsciiString( SEAT_GAME_MODE_KEY ) );
	if( theLobbyTestHadLevel )
		prefs.setInt( SEAT_COMPUTER_LEVEL_KEY, theLobbyTestLevelWas );
	else
		prefs.erase( AsciiString( SEAT_COMPUTER_LEVEL_KEY ) );
	prefs.UserPreferences::write();
}

/// (G26) a seat's number clicked as the mouse clicks it: down and up in its square, through the card's own input
static void lobbyTestClickNumber( Int seat )
{
	GameWindow *card = SeatGrid_card( seat );
	IRegion2D square;
	if( !SeatGrid_numberSquare( card, square ) )
	{
		DEBUG_LOG(( "LOBBY TEST: seat %d has no card to click\n", seat + 1 ));
		return;
	}
	const Int x = ( square.lo.x + square.hi.x ) / 2;
	const Int y = ( square.lo.y + square.hi.y ) / 2;
	const WindowMsgData at = (WindowMsgData)SHORTTOLONG( x, y );
	const WindowMsgHandledType down = TheWindowManager->winSendInputMsg( card, GWM_LEFT_DOWN, at, 0 );
	const WindowMsgHandledType up = TheWindowManager->winSendInputMsg( card, GWM_LEFT_UP, at, 0 );
	DEBUG_LOG(( "LOBBY TEST: seat %d's number clicked at %d,%d (down %s, up %s): seat state %d\n", seat + 1, x, y,
		down == MSG_HANDLED ? "taken" : "passed on", up == MSG_HANDLED ? "taken" : "passed on",
		(Int)TheSkirmishGameInfo->getConstSlot( seat )->getState() ));
}

/// (G26) a map of so many players for the map change, the first official one in the cache's order (the same
/// every run), else any; empty if none
static AsciiString lobbyTestMapOf( Int players )
{
	AsciiString any;
	for( MapCache::const_iterator it = TheMapCache->begin(); it != TheMapCache->end(); ++it )
	{
		if( !it->second.m_isMultiplayer || it->second.m_numPlayers != players )
			continue;
		if( it->second.m_isOfficial )
			return it->first;
		if( any.isEmpty() )
			any = it->first;
	}
	return any;
}

/// (G26) a map picked as the map list picks one: the seats fitted to it
static void lobbyTestPickMap( const AsciiString &map )
{
	const MapMetaData *oldMd = TheMapCache->findMap( TheSkirmishGameInfo->getMap() );
	const MapMetaData *md = TheMapCache->findMap( map );
	if( md == NULL )
	{
		DEBUG_LOG(( "LOBBY TEST: no map '%s'\n", map.str() ));
		return;
	}
	TheSkirmishGameInfo->setMap( map );
	TheSkirmishGameInfo->setMapCRC( md->m_CRC );
	TheSkirmishGameInfo->setMapSize( md->m_filesize );
	SkirmishFitSeatsToMap( oldMd ? oldMd->m_numPlayers : md->m_numPlayers, md->m_numPlayers );
	for( Int i = 0; i < TheSkirmishGameInfo->getSlotCount(); ++i )
		TheSkirmishGameInfo->getSlot( i )->setStartPos( -1 );
	DEBUG_LOG(( "LOBBY TEST: map '%s' picked, %d players\n", map.str(), md->m_numPlayers ));
}

static AsciiString theLobbyTestBigMap;

/// (G48) Fill in the blanks pressed as a click presses it: its press sent to the room, from the button
static void lobbyTestPressFillBlanks( void )
{
	GameWindow *button = SeatGrid_fillBlanksButton();
	if( button == NULL )
	{
		DEBUG_LOG(( "LOBBY TEST: the layout has no Fill in the blanks button\n" ));
		return;
	}
	Int x = 0, y = 0, w = 0, h = 0;
	button->winGetScreenPosition( &x, &y );
	button->winGetSize( &w, &h );
	DEBUG_LOG(( "LOBBY TEST: Fill in the blanks pressed (the button at %d,%d, %d x %d, %s)\n", x, y, w, h,
		button->winIsHidden() ? "hidden" : "shown" ));
	GameWindow *owner = button->winGetOwner();
	if( owner == NULL )
		owner = button->winGetParent();
	TheWindowManager->winSendSystemMsg( owner, GBM_SELECTED, (WindowMsgData)button, button->winGetWindowId() );
}

static void lobbyTestUpdate( void )
{
	if( theLobbyTestStep < 0 || TheSkirmishGameInfo == NULL || !SeatGrid_isReady() )
		return;
	const UnsignedInt now = Clock_Milliseconds();
	if( now < theLobbyTestNextAt )
		return;
	const MapMetaData *md = TheMapCache->findMap( TheSkirmishGameInfo->getMap() );
	const Int mapSeats = md ? md->m_numPlayers : MAX_SLOTS;
	Bool picture = FALSE;
	const char *what = NULL;
	switch( theLobbyTestStep )
	{
		case 0:
			if( theLobbyTestMap.isEmpty() )
			{
				extern AsciiString GameEngine_findTestMap( void );
				theLobbyTestMap = GameEngine_findTestMap();		// no replay to take it from: -map's, for a data folder that has nothing yet
			}
			if( theLobbyTestMap.isNotEmpty() && TheMapCache->findMap( theLobbyTestMap ) )
			{
				TheSkirmishGameInfo->setMap( theLobbyTestMap );
				md = TheMapCache->findMap( theLobbyTestMap );
				TheSkirmishGameInfo->setMapCRC( md->m_CRC );
				TheSkirmishGameInfo->setMapSize( md->m_filesize );
			}
			else
				DEBUG_LOG(( "LOBBY TEST: the replay's map '%s' is not in the map cache; the room's own map stays\n", theLobbyTestMap.str() ));
			md = TheMapCache->findMap( TheSkirmishGameInfo->getMap() );
			// the player and fifteen computers, every one in a colour past sixteen
			TheSkirmishGameInfo->getSlot( 0 )->setColor( 16 < TheMultiplayerSettings->getNumColors() ? 16 : -1 );
			TheSkirmishGameInfo->getSlot( 0 )->setTeamNumber( 0 );
			TheSkirmishGameInfo->getSlot( 0 )->setStartPos( -1 );
			lobbyTestFill( 1, md ? md->m_numPlayers : MAX_SLOTS, 17, 0 );
			lobbyTestClose( md ? md->m_numPlayers : MAX_SLOTS );
			// (2026-12-03) each seat on its own spot, most in an army with a logo, for the map's spots
			TheSkirmishGameInfo->getSlot( 0 )->setStartPos( 0 );
			lobbyTestArmies( 1, md ? md->m_numPlayers : MAX_SLOTS, md ? md->m_numPlayers : MAX_SLOTS );
			{
				SkirmishPreferences prefs;
				theLobbyTestHadColumns = prefs.find( AsciiString( SEAT_COLUMNS_KEY ) ) != prefs.end();
				theLobbyTestColumnsWas = prefs.getInt( SEAT_COLUMNS_KEY, 0 );
			}
			// (G24) the way back keeps the room's own columns, as the player has them
			if( lobbyTestValue() < 3 )
				SeatGrid_setColumnsChoice( 0 );
			SeatGrid_toTop();
			lobbyTestRefresh();
			if( lobbyTestValue() >= 3 )
			{
				theLobbyTestStep = lobbyTestValue() == 5 ? 300 : ( lobbyTestValue() == 6 ? 400
					: ( lobbyTestValue() >= 7 && lobbyTestValue() <= 9 ? 500 : 200 ) );		// (G26) 61:5, (G48) 61:6, (G49) 61:7, (G49c) 61:8, (G50) 61:9
				theLobbyTestNextAt = now + 1500;
				return;
			}
			break;
		case 1:		what = "1 the room as this screen lays it out: numbers on the cards, the spots in colour with logos"; picture = TRUE; break;
		// (2026-12-03) the room's two boxes: their lists open, then each used as a player would
		case 100:	lobbyTestOpenList( SeatGrid_box( SEATBOX_FILL ), TRUE ); break;
		case 101:	what = "1b Fill all seats, its list open"; picture = TRUE; break;
		case 102:	lobbyTestOpenList( SeatGrid_box( SEATBOX_FILL ), FALSE ); lobbyTestOpenList( SeatGrid_box( SEATBOX_COLUMNS ), TRUE ); break;
		case 103:	what = "1c Columns, its list open"; picture = TRUE; break;
		case 104:
			lobbyTestOpenList( SeatGrid_box( SEATBOX_COLUMNS ), FALSE );
			lobbyTestChoose( SeatGrid_box( SEATBOX_COLUMNS ), 2 );		// the box tells the room, as a click does
			break;
		case 105:	what = "1d two columns, picked in the Columns box"; picture = TRUE; break;
		case 106:
			lobbyTestChoose( SeatGrid_box( SEATBOX_FILL ), (Int)SLOT_BRUTAL_AI );
			lobbyTestRefresh();
			break;
		case 107:	what = "1e every seat but the player's filled with Hard Army from the Fill box"; picture = TRUE; break;
		case 108:
			lobbyTestChoose( SeatGrid_box( SEATBOX_COLUMNS ), 0 );
			lobbyTestRestoreColumns();
			lobbyTestFill( 1, mapSeats, 17, 0 );
			lobbyTestArmies( 1, mapSeats, mapSeats );
			lobbyTestRefresh();
			theLobbyTestStep = 2;
			theLobbyTestNextAt = now + 800;
			return;
		// (G24) the way back ("61:3", "61:4"): a picture, the match set up, started
		case 200:
			wayBackLogRoom( "W1 the room before the match" );
			picture = TRUE;
			break;
		case 201:
			// the local player watches, so no record of his is written; computers in the map's seats
			TheSkirmishGameInfo->getSlot( 0 )->setPlayerTemplate( PLAYERTEMPLATE_OBSERVER );
			TheSkirmishGameInfo->getSlot( 0 )->setColor( -1 );
			TheSkirmishGameInfo->getSlot( 0 )->setTeamNumber( -1 );
			TheSkirmishGameInfo->getSlot( 0 )->setStartPos( -1 );
			lobbyTestFill( 1, mapSeats + 1, 16, 1 );
			lobbyTestClose( mapSeats + 1 );
			lobbyTestRefresh();
			break;
		case 202:
			lobbyTestLog( "W1b starting the match; twenty seconds in it ends as the quit menu's Exit ends a match" );
			theLobbyTestStep = -1;
			theWayBackPhase = 1;
			buttonPushed = TRUE;
			startPressed();
			return;
		// (G26) "61:5": Mode, Computers, the bands and the numbers
		case 300:
		{
			lobbyTestKeepChoices();
			theLobbyTestBigMap = TheSkirmishGameInfo->getMap();
			// the player and nine computers: the player and the first four in colours, the next five random
			GameSlot *me = TheSkirmishGameInfo->getSlot( 0 );
			me->setColor( 0 );
			me->setTeamNumber( -1 );
			me->setStartPos( -1 );
			for( Int i = 1; i < TheSkirmishGameInfo->getSlotCount(); ++i )
			{
				GameSlot seat;
				if( i <= 9 )
				{
					seat.setState( SLOT_BRUTAL_AI );
					seat.setColor( i <= 4 && i < TheMultiplayerSettings->getNumColors() ? i : -1 );
					seat.setPlayerTemplate( PLAYERTEMPLATE_RANDOM );
				}
				else
					seat.setState( ( i == 10 || i == 12 ) && i < mapSeats ? SLOT_OPEN : SLOT_CLOSED );
				TheSkirmishGameInfo->setSlot( i, seat );
			}
			SeatGrid_followPlayers();
			lobbyTestChoose( SeatGrid_box( SEATBOX_COMPUTERS ), (Int)SLOT_MED_AI );
			lobbyTestChoose( SeatGrid_box( SEATBOX_MODE ), 2 );
			SeatGrid_toTop();
			lobbyTestRefresh();
			break;
		}
		case 301:	SeatGrid_followPlayers(); what = "G26-1 the room: bands, numbers, Mode 2 teams, Computers Medium"; picture = TRUE; break;
		case 302:	lobbyTestOpenList( SeatGrid_box( SEATBOX_MODE ), TRUE ); break;
		case 303:	what = "G26-2 the Mode list open"; picture = TRUE; break;
		case 304:	lobbyTestOpenList( SeatGrid_box( SEATBOX_MODE ), FALSE ); lobbyTestOpenList( SeatGrid_box( SEATBOX_COMPUTERS ), TRUE ); break;
		case 305:	what = "G26-3 the Computers list open"; picture = TRUE; break;
		case 306:
			lobbyTestOpenList( SeatGrid_box( SEATBOX_COMPUTERS ), FALSE );
			lobbyTestChoose( SeatGrid_box( SEATBOX_COMPUTERS ), (Int)SLOT_BRUTAL_AI );
			lobbyTestClickNumber( 10 );		// seat 11, open: a Hard computer
			lobbyTestClickNumber( 11 );		// seat 12, closed: open
			lobbyTestClickNumber( 9 );		// seat 10, a computer: closed
			lobbyTestClickNumber( 0 );		// the player's own: nothing
			lobbyTestRefresh();
			break;
		case 307:	SeatGrid_followPlayers(); what = "G26-4 Computers Hard; seats 11, 12 and 10 clicked (Hard, open, closed)"; picture = TRUE; break;
		case 308:	lobbyTestChoose( SeatGrid_box( SEATBOX_MODE ), 4 ); lobbyTestRefresh(); break;
		case 309:	what = "G26-5 Mode 4 teams"; picture = TRUE; break;
		case 310:
		{
			const AsciiString eightMap = lobbyTestMapOf( 8 );
			if( eightMap.isNotEmpty() )
				lobbyTestPickMap( eightMap );
			SeatGrid_followPlayers();
			lobbyTestRefresh();
			break;
		}
		case 311:	SeatGrid_followPlayers(); what = "G26-6 an 8-player map picked: the seats past eight closed"; picture = TRUE; break;
		case 312:
			lobbyTestPickMap( theLobbyTestBigMap );
			SeatGrid_followPlayers();
			lobbyTestRefresh();
			break;
		case 313:	SeatGrid_followPlayers(); what = "G26-7 the 16-player map again: its new seats open"; picture = TRUE; break;
		case 314:
			lobbyTestRestoreChoices();
			DEBUG_LOG(( "LOBBY TEST: done with the room's Mode and Computers; quitting\n" ));
			theLobbyTestStep = -1;
			TheGameEngine->setQuitting( TRUE );
			return;
		// (G48) "61:6": Fill in the blanks on Rebirth Valley v1 24 Players - six teams of four with team 1 placed by
		// hand on spots 1 2 5 6, twelve teams of two, three teams of eight, and the button pressed once more
		case 400:
		{
			lobbyTestKeepChoices();
			AsciiString map24;
			for( MapCache::const_iterator it = TheMapCache->begin(); it != TheMapCache->end(); ++it )
				if( it->second.m_isMultiplayer && it->second.m_numPlayers == 24 && strstr( it->first.str(), "rebirth valley" ) != NULL )
					map24 = it->first;
			if( map24.isEmpty() )
				map24 = lobbyTestMapOf( 24 );
			if( map24.isNotEmpty() )
				lobbyTestPickMap( map24 );
			md = TheMapCache->findMap( TheSkirmishGameInfo->getMap() );
			const Int seats = md ? md->m_numPlayers : MAX_SLOTS;
			GameSlot *me = TheSkirmishGameInfo->getSlot( 0 );
			me->setColor( 0 );
			me->setStartPos( -1 );
			lobbyTestFill( 1, seats, 1, 0 );
			lobbyTestClose( seats );
			SeatGrid_followPlayers();
			lobbyTestChoose( SeatGrid_box( SEATBOX_MODE ), 6 );
			SeatGrid_followPlayers();
			// team 1, seats 1-4, on spots 1 2 5 6 as the player clicks them
			static const Int handSpots[ 4 ] = { 0, 1, 4, 5 };
			for( Int i = 0; i < 4; ++i )
				TheSkirmishGameInfo->getSlot( i )->setStartPos( handSpots[ i ] );
			SeatGrid_toTop();
			lobbyTestRefresh();
			break;
		}
		case 401:	what = "G48-1 six teams of four, team 1 on spots 1 2 5 6 by hand"; picture = TRUE; break;
		case 402:	lobbyTestPressFillBlanks(); lobbyTestRefresh(); break;
		case 403:	what = "G48-2 six teams of four, Fill in the blanks pressed"; picture = TRUE; break;
		case 404:
			lobbyTestChoose( SeatGrid_box( SEATBOX_MODE ), 12 );
			SeatGrid_followPlayers();
			for( Int i = 0; i < TheSkirmishGameInfo->getSlotCount(); ++i )
				TheSkirmishGameInfo->getSlot( i )->setStartPos( -1 );
			lobbyTestPressFillBlanks();
			lobbyTestRefresh();
			break;
		case 405:	what = "G48-3 twelve teams of two, no spot taken, Fill in the blanks pressed"; picture = TRUE; break;
		case 406:
			lobbyTestChoose( SeatGrid_box( SEATBOX_MODE ), 3 );
			SeatGrid_followPlayers();
			for( Int i = 0; i < TheSkirmishGameInfo->getSlotCount(); ++i )
				TheSkirmishGameInfo->getSlot( i )->setStartPos( -1 );
			lobbyTestPressFillBlanks();
			lobbyTestRefresh();
			break;
		case 407:	what = "G48-4 three teams of eight, no spot taken, Fill in the blanks pressed"; picture = TRUE; break;
		case 408:
			// pressed again with the teams changed back to six of four: the spots the button put seats on are its own
			lobbyTestChoose( SeatGrid_box( SEATBOX_MODE ), 6 );
			SeatGrid_followPlayers();
			lobbyTestPressFillBlanks();
			lobbyTestRefresh();
			break;
		case 409:	what = "G48-5 six teams of four again, the button pressed once more over its own spots"; picture = TRUE; break;
		case 410:
			lobbyTestRestoreChoices();
			DEBUG_LOG(( "LOBBY TEST: done with Fill in the blanks; quitting\n" ));
			theLobbyTestStep = -1;
			TheGameEngine->setQuitting( TRUE );
			return;
		// (G49) "61:7": Rebirth Valley v1 40 Players - forty seats, Fill in the blanks for ten teams of four and twenty of
		// two, the seats scrolled to the foot; then forty computers in ten teams of four, placed by the button, play a
		// minute and a half while the player watches (a picture a minute in), and the game quits.
		// (G49c) "61:8": the same on Rebirth Valley v1 48 Players - twelve teams of four, twenty-four of two
		// (G50) "61:9": 61:8's match on Rebirth Valley v1 48 Players v2, the room's pictures left out; in the match the
		// watcher's list and the standings are scrolled (SkirmishLobbyTest_matchUpdate)
		case 500:
		{
			lobbyTestKeepChoices();
			theLobbyTestBigPlayers = lobbyTestValue() >= 8 ? 48 : 40;
			AsciiString map40;
			for( MapCache::const_iterator it = TheMapCache->begin(); it != TheMapCache->end(); ++it )
				if( it->second.m_isMultiplayer && it->second.m_numPlayers == theLobbyTestBigPlayers && strstr( it->first.str(), "rebirth valley" ) != NULL
						&& ( lobbyTestValue() != 9 || strstr( it->first.str(), " v2" ) != NULL ) )
					map40 = it->first;
			if( map40.isEmpty() )
				map40 = lobbyTestMapOf( theLobbyTestBigPlayers );
			if( map40.isNotEmpty() )
				lobbyTestPickMap( map40 );
			md = TheMapCache->findMap( TheSkirmishGameInfo->getMap() );
			const Int seats = md ? md->m_numPlayers : MAX_SLOTS;
			GameSlot *me = TheSkirmishGameInfo->getSlot( 0 );
			me->setColor( 0 );
			me->setStartPos( -1 );
			lobbyTestFill( 1, seats, 1, 0 );
			lobbyTestClose( seats );
			SeatGrid_followPlayers();
			lobbyTestChoose( SeatGrid_box( SEATBOX_MODE ), theLobbyTestBigPlayers / 4 );
			SeatGrid_followPlayers();
			SeatGrid_toTop();
			lobbyTestRefresh();
			if( lobbyTestValue() == 9 )
				theLobbyTestStep = 507;		// straight on to the match
			break;
		}
		case 501:	what = "G49-1 the big Rebirth Valley map (61:7 forty, 61:8 forty-eight), every seat, teams of four"; picture = TRUE; break;
		case 502:	lobbyTestPressFillBlanks(); lobbyTestRefresh(); break;
		case 503:	what = "G49-2 teams of four, Fill in the blanks pressed"; picture = TRUE; break;
		case 504:
			lobbyTestChoose( SeatGrid_box( SEATBOX_MODE ), theLobbyTestBigPlayers / 2 );
			SeatGrid_followPlayers();
			for( Int i = 0; i < TheSkirmishGameInfo->getSlotCount(); ++i )
				TheSkirmishGameInfo->getSlot( i )->setStartPos( -1 );
			lobbyTestPressFillBlanks();
			lobbyTestRefresh();
			break;
		case 505:	what = "G49-3 teams of two, no spot taken, Fill in the blanks pressed"; picture = TRUE; break;
		case 506:	SeatGrid_scrollTo( SeatGrid_view().lastFirstRow ); break;
		case 507:	what = "G49-4 the seats scrolled to the foot"; picture = TRUE; break;
		case 508:
		{
			// the match: the player watches; every spot a computer, in teams of four, placed by the button
			const Int seats = md ? md->m_numPlayers : MAX_SLOTS;
			SeatGrid_toTop();
			GameSlot *me = TheSkirmishGameInfo->getSlot( 0 );
			me->setPlayerTemplate( PLAYERTEMPLATE_OBSERVER );
			me->setColor( -1 );
			me->setTeamNumber( -1 );
			me->setStartPos( -1 );
			lobbyTestFill( 1, seats + 1, 16, 1 );
			lobbyTestClose( seats + 1 );
			SeatGrid_followPlayers();
			lobbyTestChoose( SeatGrid_box( SEATBOX_MODE ), theLobbyTestBigPlayers / 4 );
			SeatGrid_followPlayers();
			lobbyTestRestoreChoices();
			for( Int i = 0; i < TheSkirmishGameInfo->getSlotCount(); ++i )
				TheSkirmishGameInfo->getSlot( i )->setStartPos( -1 );
			lobbyTestPressFillBlanks();
			lobbyTestRefresh();
			break;
		}
		case 509:	what = "G49-5 a computer on every spot in teams of four, placed by the button, the player watching"; picture = TRUE; break;
		case 510:
			theLobbyTestStep = -1;
			TheWritableGlobalData->m_autoSkirmishPlayers = 1;
			if( lobbyTestValue() == 9 )
			{
				// (G50) the lists scrolled 20 to 38 seconds in, a picture after each step; over at 41
				lobbyTestLog( "G50-0 starting the big match: the watcher's list and the standings scrolled, over after 41 seconds" );
				theLobbyTestMatchScroll = TRUE;
				theLobbyTestMatchStep = 0;
				TheWritableGlobalData->m_screenShotFrame = 0;
				TheWritableGlobalData->m_maxGameFrames = 41 * LOGICFRAMES_PER_SECOND;
			}
			else
			{
				lobbyTestLog( "G49-6 starting the big match: a picture a minute in, over after a minute and a half" );
				TheWritableGlobalData->m_screenShotFrame = 60 * LOGICFRAMES_PER_SECOND;
				TheWritableGlobalData->m_maxGameFrames = 90 * LOGICFRAMES_PER_SECOND;
			}
			buttonPushed = TRUE;
			startPressed();
			return;
		case 2:		SeatGrid_columnsForTest( 2 ); SeatGrid_layout( TRUE ); break;
		case 3:		what = "2 two columns, as on 16:9 and 21:9"; picture = TRUE; break;
		case 4:		lobbyTestFill( mapSeats, 24, 0, 0 ); lobbyTestRefresh(); break;
		case 5:		what = "3 24 seats taken, two columns, the top"; picture = TRUE; break;
		case 6:		SeatGrid_scrollTo( SeatGrid_view().lastFirstRow ); break;
		case 7:		what = "4 24 seats taken, two columns, scrolled to the foot"; picture = TRUE; break;
		case 8:		SeatGrid_columnsForTest( 0 ); SeatGrid_toTop(); lobbyTestRefresh(); break;
		case 9:		what = "5 24 seats taken, as this screen lays them out"; picture = TRUE; break;
		case 10:	lobbyTestFill( 24, 32, 8, 0 ); lobbyTestRefresh(); break;
		case 11:	what = "6 32 seats taken, as this screen lays them out"; picture = TRUE; break;
		case 12:	SeatGrid_scrollTo( SeatGrid_view().lastFirstRow ); break;
		case 13:	what = "7 32 seats taken, scrolled to the foot"; picture = TRUE; break;
		case 14:	SeatGrid_columnsForTest( 4 ); SeatGrid_toTop(); SeatGrid_layout( TRUE ); break;
		case 15:	what = "8 32 seats taken, four columns"; picture = TRUE; break;
		case 16:
			// back to the map's own seats, the colour list of the third seat open
			SeatGrid_columnsForTest( 0 );
			SeatGrid_toTop();
			lobbyTestClose( mapSeats );
			lobbyTestRefresh();
			lobbyTestOpenList( comboBoxColor[ 2 ], TRUE );
			break;
		case 17:	what = "9 the colour list"; picture = TRUE; break;
		case 18:	lobbyTestOpenList( comboBoxColor[ 2 ], FALSE ); lobbyTestOpenList( comboBoxTeam[ 2 ], TRUE ); break;
		case 19:	what = "10 the team list"; picture = TRUE; break;
		case 20:
			lobbyTestOpenList( comboBoxTeam[ 2 ], FALSE );
			if( lobbyTestValue() == 2 )
			{
				DEBUG_LOG(( "LOBBY TEST: done with the room; quitting\n" ));
				theLobbyTestStep = -1;
				TheGameEngine->setQuitting( TRUE );
				return;
			}
			// the match: the local player watches, sixteen computers in the colours past sixteen, teams of four
			TheSkirmishGameInfo->getSlot( 0 )->setPlayerTemplate( PLAYERTEMPLATE_OBSERVER );
			TheSkirmishGameInfo->getSlot( 0 )->setColor( -1 );
			TheSkirmishGameInfo->getSlot( 0 )->setTeamNumber( -1 );
			TheSkirmishGameInfo->getSlot( 0 )->setStartPos( -1 );		// the pictures put the player on spot 1
			lobbyTestFill( 1, mapSeats + 1, 16, 1 );
			lobbyTestClose( mapSeats + 1 );
			lobbyTestRefresh();
			break;
		case 21:	what = "11 the match about to start, the player watching"; picture = TRUE; break;
		default:
			lobbyTestLog( "12 starting the match" );
			theLobbyTestStep = -1;
			// an unattended match: a picture a minute in, over after a minute and a half (GameEngine.cpp)
			TheWritableGlobalData->m_autoSkirmishPlayers = 1;
			TheWritableGlobalData->m_screenShotFrame = 60 * LOGICFRAMES_PER_SECOND;
			TheWritableGlobalData->m_maxGameFrames = 90 * LOGICFRAMES_PER_SECOND;
			buttonPushed = TRUE;
			startPressed();
			return;
	}
	if( what != NULL )
		lobbyTestLog( what );
	if( picture && TheDisplay != NULL )
		TheDisplay->takeScreenShot();
	// (2026-12-03) the room's boxes (100 to 108) come between the first picture and the rest
	theLobbyTestStep = theLobbyTestStep == 1 ? 100 : theLobbyTestStep + 1;
	theLobbyTestNextAt = now + ( picture ? 1500 : 800 );
}

//-------------------------------------------------------------------------------------------------
/** (G50) Test 61:9's match, from GameEngine's unattended pass: the watcher's list beside the minimap and the standings
	* top right scrolled as the mouse scrolls them - their messages put in the stream with the pointer where each step
	* says, so the windows and the translators take them as the mouse's own.  20 seconds in a picture at the top; the
	* wheel five notches down over the list's second column and ten over the standings' rows; a picture; each scroll
	* track pressed at its foot; a picture; the list's thumb taken by its middle and dragged to the track's middle, the
	* standings wheeled back to the top; a picture.  Each picture's log lines say who is on each button and row. */
//-------------------------------------------------------------------------------------------------
extern void ControlBarObserver_testLog( const char *what );
extern Bool ControlBarObserver_testThumb( IRegion2D *thumb );

static void lobbyTestMouse( GameMessage::Type type, Int x, Int y, Real wheel = 0.0f, Int dx = 0, Int dy = 0 )
{
	ICoord2D at;
	at.x = x;
	at.y = y;
	GameMessage *msg = TheMessageStream->appendMessage( type );
	msg->appendPixelArgument( at );
	if( type == GameMessage::MSG_RAW_MOUSE_WHEEL )
	{
		msg->appendRealArgument( wheel );
		msg->appendIntegerArgument( 0 );
	}
	else if( type == GameMessage::MSG_RAW_MOUSE_LEFT_DRAG )
	{
		ICoord2D delta;
		delta.x = dx;
		delta.y = dy;
		msg->appendPixelArgument( delta );
		msg->appendIntegerArgument( 0 );
	}
	else
	{
		msg->appendIntegerArgument( 0 );
		msg->appendIntegerArgument( (Int)::GetTickCount() );
	}
}

static Bool lobbyTestWindowBox( const char *name, IRegion2D *box )
{
	GameWindow *window = TheWindowManager->winGetWindowFromId( NULL, TheNameKeyGenerator->nameToKey( name ) );
	if( window == NULL || window->winIsHidden() )
		return FALSE;
	ICoord2D size;
	window->winGetScreenPosition( &box->lo.x, &box->lo.y );
	window->winGetSize( &size.x, &size.y );
	box->hi.x = box->lo.x + size.x;
	box->hi.y = box->lo.y + size.y;
	return TRUE;
}

void SkirmishLobbyTest_matchUpdate( UnsignedInt frame )
{
	static const Int SECONDS[ 7 ] = { 20, 23, 26, 29, 32, 35, 38 };
	if( !theLobbyTestMatchScroll || TheWindowManager == NULL || TheInGameUI == NULL || TheMessageStream == NULL
			|| theLobbyTestMatchStep >= 7 || frame < (UnsignedInt)( SECONDS[ theLobbyTestMatchStep ] * LOGICFRAMES_PER_SECOND ) )
		return;
	const Int step = theLobbyTestMatchStep++;
	IRegion2D button, scroll, track;
	const Bool haveButton = lobbyTestWindowBox( "ControlBar.wnd:ButtonPlayer10", &button );
	const Bool haveScroll = lobbyTestWindowBox( "ControlBar.wnd:ObserverListScroll", &scroll );
	const Bool haveTrack = TheInGameUI->getSpectatorRackScrollTrack( &track );
	const Int rowX = haveTrack ? track.lo.x - 8 * ( track.hi.x - track.lo.x ) : 0, rowY = haveTrack ? ( track.lo.y + track.hi.y ) / 2 : 0;
	const char *what = NULL;
	switch( step )
	{
		case 0:	what = "G50-1 a 48-computer match: the list beside the minimap and the standings, both at the top"; break;
		case 1:
			DEBUG_LOG(( "LOBBY TEST: G50 the wheel 5 notches down over the list's button b3 (%s), 10 over the standings' rows (%s)\n",
				haveButton ? "shown" : "MISSING", haveTrack ? "scrolling" : "NOT SCROLLING" ));
			for( Int notch = 0; notch < 5 && haveButton; notch++ )
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_WHEEL, ( button.lo.x + button.hi.x ) / 2, ( button.lo.y + button.hi.y ) / 2, -1.0f );
			for( Int notch = 0; notch < 10 && haveTrack; notch++ )
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_WHEEL, rowX, rowY, -1.0f );
			break;
		case 2:	what = "G50-2 the wheel: the list down 5 rows, the standings down 10"; break;
		case 3:
			DEBUG_LOG(( "LOBBY TEST: G50 each scroll track pressed at its foot: the list's (%s), the standings' (%s)\n",
				haveScroll ? "shown" : "MISSING", haveTrack ? "scrolling" : "NOT SCROLLING" ));
			if( haveScroll )
			{
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN, ( scroll.lo.x + scroll.hi.x ) / 2, scroll.hi.y - 3 );
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP, ( scroll.lo.x + scroll.hi.x ) / 2, scroll.hi.y - 3 );
			}
			if( haveTrack )
			{
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN, ( track.lo.x + track.hi.x ) / 2, track.hi.y - 3 );
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP, ( track.lo.x + track.hi.x ) / 2, track.hi.y - 3 );
			}
			break;
		case 4:	what = "G50-3 each track pressed at its foot: both at the end of their players"; break;
		case 5:
		{
			IRegion2D thumb;
			const Bool haveThumb = haveScroll && ControlBarObserver_testThumb( &thumb );
			DEBUG_LOG(( "LOBBY TEST: G50 the list's thumb (%s) dragged to the track's middle; the standings wheeled 60 notches up\n",
				haveThumb ? "shown" : "MISSING" ));
			if( haveThumb )
			{
				const Int x = ( thumb.lo.x + thumb.hi.x ) / 2, from = ( thumb.lo.y + thumb.hi.y ) / 2, to = ( scroll.lo.y + scroll.hi.y ) / 2;
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_DOWN, x, from );
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_LEFT_DRAG, x, ( from + to ) / 2, 0.0f, 0, ( to - from ) / 2 );
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_LEFT_DRAG, x, to, 0.0f, 0, to - ( from + to ) / 2 );
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_LEFT_BUTTON_UP, x, to );
			}
			for( Int notch = 0; notch < 60 && haveTrack; notch++ )
				lobbyTestMouse( GameMessage::MSG_RAW_MOUSE_WHEEL, rowX, rowY, 1.0f );
			break;
		}
		case 6:	what = "G50-4 the list's thumb dragged to the middle, the standings wheeled back to the top"; break;
	}
	if( what == NULL )
		return;
	DEBUG_LOG(( "LOBBY TEST: %s\n", what ));
	ControlBarObserver_testLog( what );
	TheInGameUI->logSpectatorRack( what );
	if( TheDisplay != NULL )
		TheDisplay->takeScreenShot();
}

void InitSkirmishGameGadgets( void )
{
	//Initialize the gadget IDs
	parentSkirmishGameOptionsID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:SkirmishGameOptionsMenuParent" ) );
	buttonExitID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:ButtonBack" ) );
	buttonStartID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:ButtonStart" ) );
	textEntryMapDisplayID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:TextEntryMapDisplay" ) );
	buttonSelectMapID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:ButtonSelectMap" ) );
	buttonResetID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:ButtonReset" ) );
	windowMapID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:MapWindow" ) );
  comboBoxSuperweaponsID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:ComboBoxSuperweapons" ) );
  comboBoxStartingCashID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:ComboBoxStartingCash" ) );
  checkBoxUnitLimitID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:CheckBoxUnitLimit" ) );
  comboBoxIncomeSharingID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:ComboBoxIncomeSharing" ) );
  comboBoxTechRespawnID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:ComboBoxTechRespawn" ) );
  comboBoxSupplyPileLimitID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:ComboBoxSupplyPileLimit" ) );

	// Initialize the pointers to our gadgets
	parentSkirmishGameOptions = TheWindowManager->winGetWindowFromId( NULL, parentSkirmishGameOptionsID );
	DEBUG_ASSERTCRASH(parentSkirmishGameOptions, ("Could not find the parentSkirmishGameOptions" ));
	buttonSelectMap = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions,buttonSelectMapID  );
	DEBUG_ASSERTCRASH(buttonSelectMap, ("Could not find the buttonSelectMap"));
	buttonStart = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions,buttonStartID  );
	DEBUG_ASSERTCRASH(buttonStart, ("Could not find the buttonStart"));
	buttonExit = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions,  buttonExitID);
	DEBUG_ASSERTCRASH(buttonExit, ("Could not find the buttonExit"));
	buttonRecordID = NAMEKEY( "SkirmishGameOptionsMenu.wnd:ButtonRecord" );
	buttonRecordCloseID = NAMEKEY( "SkirmishGameOptionsMenu.wnd:ButtonRecordClose" );
	recordPopover = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, NAMEKEY( "SkirmishGameOptionsMenu.wnd:RecordPopover" ) );
	recordVeil = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, NAMEKEY( "SkirmishGameOptionsMenu.wnd:RecordVeil" ) );
	// a layout from before the record (retail's, in the install folder) has neither, and
	// no Record button to open them
	if ( recordPopover )
	{
		recordPopover->winSetInputFunc( recordPopoverInput );
		// Close's press goes to its parent, the record, which hands it up to the room; the layout gives
		// the record no system callback, and the press died there
		recordPopover->winSetSystemFunc( PassMessagesToParentSystem );
		recordVeil->winSetInputFunc( recordVeilInput );
		showRecord( FALSE );
	}
	textEntryMapDisplay =TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, textEntryMapDisplayID );
	DEBUG_ASSERTCRASH(textEntryMapDisplay, ("Could not find the textEntryMapDisplay"));
	buttonReset = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, buttonResetID );
	DEBUG_ASSERTCRASH(buttonReset, ("Could not find the buttonReset"));
  comboBoxSuperweapons = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, comboBoxSuperweaponsID );
  DEBUG_ASSERTCRASH(comboBoxSuperweapons, ("Could not find the comboBoxSuperweapons"));
  if ( comboBoxSuperweapons )
    PopulateSuperweaponComboBox( comboBoxSuperweapons, TheSkirmishGameInfo, TRUE );
  comboBoxStartingCash = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, comboBoxStartingCashID );
  DEBUG_ASSERTCRASH(comboBoxStartingCash, ("Could not find the comboBoxStartingCash"));
  PopulateStartingCashComboBox(comboBoxStartingCash, TheSkirmishGameInfo );
  // the fork's own control; a stale Run/Window has a layout without it, and that is survivable
  checkBoxUnitLimit = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, checkBoxUnitLimitID );
  DEBUG_ASSERTCRASH(checkBoxUnitLimit, ("Could not find the checkBoxUnitLimit"));
  if ( checkBoxUnitLimit )
    UpdateUnitLimitCheckBox( checkBoxUnitLimit, TheSkirmishGameInfo, TRUE );
  comboBoxIncomeSharing = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, comboBoxIncomeSharingID );
  DEBUG_ASSERTCRASH(comboBoxIncomeSharing, ("Could not find the comboBoxIncomeSharing"));
  if ( comboBoxIncomeSharing )
    PopulateIncomeSharingComboBox( comboBoxIncomeSharing, TheSkirmishGameInfo, TRUE );
  comboBoxTechRespawn = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, comboBoxTechRespawnID );
  DEBUG_ASSERTCRASH(comboBoxTechRespawn, ("Could not find the comboBoxTechRespawn"));
  if ( comboBoxTechRespawn )
    PopulateTechRespawnComboBox( comboBoxTechRespawn, TheSkirmishGameInfo, TRUE );
  comboBoxSupplyPileLimit = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, comboBoxSupplyPileLimitID );
  DEBUG_ASSERTCRASH(comboBoxSupplyPileLimit, ("Could not find the comboBoxSupplyPileLimit"));
  if ( comboBoxSupplyPileLimit )
    PopulateSupplyPileLimitComboBox( comboBoxSupplyPileLimit, TheSkirmishGameInfo, TRUE );

	textEntryPlayerNameID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:TextEntryPlayerName" ) );
  textEntryPlayerName = TheWindowManager->winGetWindowFromId( NULL, textEntryPlayerNameID );
	DEBUG_ASSERTCRASH(textEntryPlayerName, ("Could not find the textEntryPlayerName" ));
	
	windowMap = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions,windowMapID  );
	DEBUG_ASSERTCRASH(windowMap, ("Could not find the SkirmishGameOptionsMenu.wnd:MapWindow" ));

	windowMap->winSetTooltipFunc(MapSelectorTooltip);

	// 2026-12-03: as many seats as the layout has, up to MAX_GAME_SLOTS; a stock layout has eight, and
	// the match then has eight
	theSeatWindows = 0;
	while (theSeatWindows < MAX_GAME_SLOTS)
	{
		AsciiString seatName;
		seatName.format("SkirmishGameOptionsMenu.wnd:ComboBoxColor%d", theSeatWindows);
		if (TheWindowManager->winGetWindowFromId(parentSkirmishGameOptions, NAMEKEY(seatName)) == NULL)
			break;
		++theSeatWindows;
	}
	TheSkirmishGameInfo->setSeatCount(theSeatWindows);

	for (Int i = 0; i < theSeatWindows; i++)
	{
		AsciiString tmpString;
		tmpString.format("SkirmishGameOptionsMenu.wnd:ComboBoxPlayer%d", i);
		if(i != 0)
    {
      comboBoxPlayerID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		  comboBoxPlayer[i] = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, comboBoxPlayerID[i] );
		  GadgetComboBoxReset(comboBoxPlayer[i]);
		  //GadgetComboBoxGetEditBox(comboBoxPlayer[i])->winSetTooltipFunc(playerTooltip);
    }    
		Color white = GameMakeColor( 255, 255, 255, 255 );

		if( i == 0 )
		{
      GadgetTextEntrySetText(textEntryPlayerName, TheGameText->fetch("GUI:Player") );
			//GadgetComboBoxAddEntry(comboBoxPlayer[i], TheGameText->fetch( "GUI:Start" ), white);
			//GadgetComboBoxSetSelectedPos(comboBoxPlayer[i],0);
		}
		else
		{
			PopulatePlayerSlotComboBox(comboBoxPlayer[i], white, TRUE);
		}

		tmpString.format("SkirmishGameOptionsMenu.wnd:ComboBoxColor%d", i);
		comboBoxColorID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		comboBoxColor[i] = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, comboBoxColorID[i] );
		DEBUG_ASSERTCRASH(comboBoxColor[i], ("Could not find the comboBoxColor[%d]",i ));
		
		tmpString.format("SkirmishGameOptionsMenu.wnd:ComboBoxPlayerTemplate%d", i);
		comboBoxPlayerTemplateID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		comboBoxPlayerTemplate[i] = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, comboBoxPlayerTemplateID[i] );
		DEBUG_ASSERTCRASH(comboBoxPlayerTemplate[i], ("Could not find the comboBoxPlayerTemplate[%d]",i ));

		// add tooltips to the player template combobox and listbox
		comboBoxPlayerTemplate[i]->winSetTooltipFunc(playerTemplateComboBoxTooltip);
		GadgetComboBoxGetListBox(comboBoxPlayerTemplate[i])->winSetTooltipFunc(playerTemplateListBoxTooltip);

		tmpString.format("SkirmishGameOptionsMenu.wnd:ComboBoxTeam%d", i);
		comboBoxTeamID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		comboBoxTeam[i] = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, comboBoxTeamID[i] );
		DEBUG_ASSERTCRASH(comboBoxTeam[i], ("Could not find the comboBoxTeam[%d]",i ));
		

//		tmpString.format("SkirmishGameOptionsMenu.wnd:ButtonStartPosition%d", i);
//		buttonStartPositionID[i] = TheNameKeyGenerator->nameToKey( tmpString );
//		buttonStartPosition[i] = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, buttonStartPositionID[i] );
//		DEBUG_ASSERTCRASH(buttonStartPosition[i], ("Could not find the ButtonStartPosition[%d]",i ));
//
		tmpString.format("SkirmishGameOptionsMenu.wnd:ButtonMapStartPosition%d", i);
		buttonMapStartPositionID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		buttonMapStartPosition[i] = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, buttonMapStartPositionID[i] );
		DEBUG_ASSERTCRASH(buttonMapStartPosition[i], ("Could not find the ButtonMapStartPosition[%d]",i ));
	}
   
	for (Int i = 0; i < theSeatWindows; ++i)
	{
		PopulateColorComboBox(i, comboBoxColor, TheSkirmishGameInfo );
		GadgetComboBoxSetSelectedPos(comboBoxColor[i], 0);
		PopulatePlayerTemplateComboBox(i, comboBoxPlayerTemplate, TheSkirmishGameInfo, FALSE );
		PopulateTeamComboBox(i, comboBoxTeam, TheSkirmishGameInfo );

//		if (buttonStartPosition[i])
//			buttonStartPosition[i]->winHide(TRUE); // not using these right now
	}
	
	InitAIPersonaComboBoxes( parentSkirmishGameOptions, "SkirmishGameOptionsMenu.wnd", comboBoxAIPersona, comboBoxAIPersonaID, theSeatWindows );
	InitHandicapComboBoxes( parentSkirmishGameOptions, "SkirmishGameOptionsMenu.wnd", comboBoxHandicap, comboBoxHandicapID, theSeatWindows );
	InitLobbySeatVisuals( parentSkirmishGameOptions, "SkirmishGameOptionsMenu.wnd" );
	// after the faction picker has taken the army boxes' clicks: the grid's wheel goes in front of it
	GameWindow *seatPlayer[ MAX_GAME_SLOTS ];
	for (Int i = 0; i < MAX_GAME_SLOTS; ++i)
		seatPlayer[ i ] = (i == 0) ? textEntryPlayerName : comboBoxPlayer[ i ];
	SeatGridBoxes boxes = { theSeatWindows, seatPlayer, comboBoxColor, comboBoxPlayerTemplate, comboBoxTeam, comboBoxAIPersona, comboBoxHandicap };
	SeatGrid_open( theSkirmishSeats, boxes );

	populateSkirmishBattleHonors();

	// the settings page and the map info list share one rectangle; this opens on the info list
	InitLobbyTabs( parentSkirmishGameOptions, "SkirmishGameOptionsMenu.wnd", "TabInfo", "ListboxInfo" );
}

void skirmishUpdateSlotList( void )
{
  if(doUpdateSlotList)
  {
    doUpdateSlotList = FALSE;

	  AsciiString lowerMap = TheSkirmishGameInfo->getMap();
	  lowerMap.toLower();
	  std::map<AsciiString, MapMetaData>::iterator it = TheMapCache->find(lowerMap);
	  if (it != TheMapCache->end())
	  {
      GadgetStaticTextSetText(textEntryMapDisplay, it->second.m_displayName);
    }
    GadgetTextEntrySetText( textEntryPlayerName, TheSkirmishGameInfo->getSlot(0)->getName() );
    UpdateSlotList( TheSkirmishGameInfo, comboBoxPlayer,
										comboBoxColor, comboBoxPlayerTemplate,
									  comboBoxTeam, NULL, buttonStart, buttonMapStartPosition );
		UpdateAIPersonaComboBoxes( TheSkirmishGameInfo, comboBoxAIPersona );
		UpdateHandicapComboBoxes( TheSkirmishGameInfo, comboBoxHandicap, comboBoxTeam );
		UpdateLobbySeatVisuals( TheSkirmishGameInfo );
		updateMapStartSpots(TheSkirmishGameInfo, buttonMapStartPosition, FALSE);
		SeatGrid_layout( FALSE );
    doUpdateSlotList = TRUE;
  }
}
void updateSkirmishGameOptions( void );
void skirmishPositionStartSpots( void )
{
	positionStartSpots( TheSkirmishGameInfo, buttonMapStartPosition, windowMap);

	updateSkirmishGameOptions();
	SeatGrid_layout( FALSE );
}
//-------------------------------------------------------------------------------------------------
/** Init TextEntryMapDisplay */
//-------------------------------------------------------------------------------------------------
void initSkirmishGameOptions( void )
{

}

static const char *layoutFilename = "SkirmishGameOptionsMenu.wnd";
static const char *parentName = "SkirmishGameOptionsMenuParent";
static const char *gadgetsToHide[] =
{
	"TextEntryPlayerName",
	"StaticTextPlayers",
	"StaticTextColor",
	"StaticTextTeam",
	"StaticTextHandicap",
	"StaticTextFaction",
	NULL // keep this last
};
static const char *perPlayerGadgetsToHide[] =
{
	"ComboBoxPlayer",
	"ComboBoxTeam",
	"ComboBoxHandicap",
	"ComboBoxColor",
	"ComboBoxPlayerTemplate",
	"ComboBoxAIPersona",
	NULL // keep this last
};

//-------------------------------------------------------------------------------------------------
/** Update options on screen */
//-------------------------------------------------------------------------------------------------
void updateSkirmishGameOptions( void )
{
	Bool isSkirmish = TRUE;
	const MapMetaData *md = TheMapCache->findMap(TheSkirmishGameInfo->getMap());
	if (md)
	{
		isSkirmish = md->m_isMultiplayer; // we can now select solo campaign maps in Skirmish.
    GadgetStaticTextSetText(textEntryMapDisplay, md->m_displayName);
	}
	else
	{
		DEBUG_CRASH(("map not found, should not happen"));
		UnicodeString mapDisplay;
		mapDisplay.translate(AsciiString(TheSkirmishGameInfo->getMap().str()));
		GadgetStaticTextSetText(textEntryMapDisplay, mapDisplay);
	}
	if (isSkirmish)
	{
		ShowUnderlyingGUIElements(TRUE, layoutFilename, parentName, gadgetsToHide, perPlayerGadgetsToHide );
		UpdateAIPersonaComboBoxes( TheSkirmishGameInfo, comboBoxAIPersona );	// a human seat has none
		UpdateLobbySeatVisuals( TheSkirmishGameInfo );
	}
	else
	{
		ShowUnderlyingGUIElements(FALSE, layoutFilename, parentName, gadgetsToHide, perPlayerGadgetsToHide );
		for (Int i=1; i<theSeatWindows; ++i)
		{
			GadgetComboBoxSetSelectedPos(comboBoxPlayer[i], 0);
		}
	}

  if ( comboBoxSuperweapons )
    UpdateSuperweaponComboBox( comboBoxSuperweapons, TheSkirmishGameInfo, TRUE );
  if ( checkBoxUnitLimit )
    UpdateUnitLimitCheckBox( checkBoxUnitLimit, TheSkirmishGameInfo, TRUE );
  if ( comboBoxIncomeSharing )
    UpdateIncomeSharingComboBox( comboBoxIncomeSharing, TheSkirmishGameInfo, TRUE );
  if ( comboBoxTechRespawn )
    UpdateTechRespawnComboBox( comboBoxTechRespawn, TheSkirmishGameInfo, TRUE );
  if ( comboBoxSupplyPileLimit )
    UpdateSupplyPileLimitComboBox( comboBoxSupplyPileLimit, TheSkirmishGameInfo, TRUE );
  Int itemCount = GadgetComboBoxGetLength(comboBoxStartingCash);
  Int index;
  for ( index = 0; index < itemCount; index++ )
  {
    Int value  = (Int)(intptr_t)GadgetComboBoxGetItemData(comboBoxStartingCash, index);
    if ( value == TheSkirmishGameInfo->getStartingCash().countMoney() )
    {
      GadgetComboBoxSetSelectedPos(comboBoxStartingCash, index, TRUE);
      break;
    }
  }

  // see LanGameOptionsMenu: an amount from the player's INI that the list does not carry
  if ( index == itemCount )
    PopulateStartingCashComboBox( comboBoxStartingCash, TheSkirmishGameInfo );
}

//-------------------------------------------------------------------------------------------------
/** Initialize the Skirmish Game Options Menu */
//-------------------------------------------------------------------------------------------------
void SkirmishGameOptionsMenuInit( WindowLayout *layout, void *userData )
{
	if (TheGameEngine->getQuitting())
		return;

	stillNeedsToSetOptions = FALSE;

	checkBoxTurboID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:CheckBoxTurbo" ) );
	
	sandboxOk = FALSE;
  doUpdateSlotList = FALSE;
  if( !TheSkirmishGameInfo )
	{
    TheSkirmishGameInfo = NEW SkirmishGameInfo;
		SignalUIInteraction(SHELL_SCRIPT_HOOK_SKIRMISH_OPENED);
		SeatGrid_forgetBlanks();		// (G48)
	}
  else if( TheSkirmishGameInfo->isInGame() )
	{
    TheSkirmishGameInfo->endGame();
	}
	else
	{
		SignalUIInteraction(SHELL_SCRIPT_HOOK_SKIRMISH_OPENED);
	}
  TheSkirmishGameInfo->init();  
  TheSkirmishGameInfo->clearSlotList();
	TheSkirmishGameInfo->reset();
  Int localIP = TheSkirmishGameInfo->getSlot(0)->getIP();
	TheSkirmishGameInfo->setLocalIP(localIP);

  TheSkirmishGameInfo->enterGame();

  EnableSlotListUpdates(FALSE);
	//initialize the gadgets
	InitSkirmishGameGadgets();
  EnableSlotListUpdates(TRUE);

  SkirmishPreferences prefs;
  GameSlot gSlot;
  gSlot.setName(prefs.getUserName());
  gSlot.setState( SLOT_PLAYER, prefs.getUserName() );
  gSlot.setColor(prefs.getPreferredColor());
  gSlot.setPlayerTemplate(prefs.getPreferredFaction());
  TheSkirmishGameInfo->setSlot(0,gSlot);

	SkirmishBattleHonors honors;
	if (honors.getWins() > 10)
		gSlot.setState(SLOT_BRUTAL_AI);
	else if (honors.getWins() > 5)
		gSlot.setState(SLOT_MED_AI);
	else
		gSlot.setState(SLOT_EASY_AI);
	TheSkirmishGameInfo->setSlot(1, gSlot);

	ParseAsciiStringToGameInfo(TheSkirmishGameInfo, prefs.getSlotList());
	// -seed repeats a match set up here too, as it does -autoskirmish's (GameEngine.cpp): the same match from the
	// same choices
	TheSkirmishGameInfo->setSeed((TheGlobalData->m_fixedSeed >= 0) ? TheGlobalData->m_fixedSeed : Clock_Milliseconds_Coarse());

	UnsignedInt isPreorder = 0;
	GetUnsignedIntFromRegistry("", "Preorder", isPreorder);
	if (isPreorder != 0)
	{
		TheSkirmishGameInfo->markPlayerAsPreorder(0);
	}

  TheSkirmishGameInfo->setStartingCash( prefs.getStartingCash() );
  TheSkirmishGameInfo->setSuperweaponRestriction( prefs.getSuperweaponRestriction() );
  TheSkirmishGameInfo->setUnitLimit( prefs.getInt( "UnitLimit", 0 ) != 0 );
  TheSkirmishGameInfo->setIncomeSharing( prefs.getInt( "IncomeSharing", INCOME_SHARING_OFF ) );
  TheSkirmishGameInfo->setTechRespawn( prefs.getInt( "TechRespawn", 0 ) );
  TheSkirmishGameInfo->setSupplyPileLimit( prefs.getInt( "SupplyPileLimit", 0 ) );
  // Pro Rules are for people playing each other; a skirmish against the computer never has them.
  TheSkirmishGameInfo->setProRules( FALSE );
 
  TheSkirmishGameInfo->setMap(prefs.getPreferredMap());
	const MapMetaData *md = TheMapCache->findMap(TheSkirmishGameInfo->getMap());
	if (!md)
	{
		TheSkirmishGameInfo->setMapCRC(0);
		TheSkirmishGameInfo->setMapSize(0);
	}
	else
	{
		TheSkirmishGameInfo->setMapCRC(md->m_CRC);
		TheSkirmishGameInfo->setMapSize(md->m_filesize);
	}

	AsciiString lowerMap = prefs.getPreferredMap();
	lowerMap.toLower();
	std::map<AsciiString, MapMetaData>::iterator it = TheMapCache->find(lowerMap);
	if (it != TheMapCache->end())
	{
    GadgetStaticTextSetText(textEntryMapDisplay, it->second.m_displayName);
  }

	skirmishPositionStartSpots();
	//updateSkirmishGameOptions();
	//initSkirmishGameOptions();

	// the turbo box, which a stock layout does not have (turboBoxChecked)
	GameWindow *checkBoxTurbo = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, checkBoxTurboID );
	if ( checkBoxTurbo )
		GadgetCheckBoxSetChecked( checkBoxTurbo, prefs.getInt( "TurboMode", 0 ) != 0 );
	buttonStart->winSetText(TheGameText->fetch("GUI:Start"));
	/* hey, for now we're also going to disable the map select button until it doesn't crash */
	//buttonSelectMap->winEnable( FALSE );
	//buttonSelectMap->winEnable( TRUE );
	//updateSkirmishGameOptions();

	for (Int i = 0; i < theSeatWindows; ++i)
	{
		comboBoxColor[i]->winEnable(TRUE);
		comboBoxPlayerTemplate[i]->winEnable(TRUE);
		comboBoxTeam[i]->winEnable(TRUE);
	}

	// Show the Menu
	layout->hide( FALSE );
	
	// Set Keyboard to Main Parent
	TheWindowManager->winSetFocus( parentSkirmishGameOptions );

	// animate controls
  TheShell->showShellMap(TRUE);
//	TheShell->registerWithAnimateManager(buttonExit, WIN_ANIMATION_SLIDE_RIGHT, TRUE, 1);
  doUpdateSlotList = TRUE;
  skirmishUpdateSlotList();
	justEntered = TRUE;
	initialGadgetDelay = 2;
	GameWindow *win = TheWindowManager->winGetWindowFromId(NULL, TheNameKeyGenerator->nameToKey("SkirmishGameOptionsMenu.wnd:SubParent"));
	if(win)
		win->winHide(TRUE);
	buttonPushed = FALSE;

	// the room's own test, once (lobbyTestUpdate)
	if( !theLobbyTestStarted && SkirmishLobbyTest_wanted() )
	{
		SeatGrid_oldWayBack( lobbyTestValue() == 4 );		// (G24)
		theLobbyTestStarted = TRUE;
		theLobbyTestStep = 0;
		theLobbyTestNextAt = Clock_Milliseconds() + 3000;
		DEBUG_LOG(( "LOBBY TEST: the skirmish room is open\n" ));
	}
}// void SkirmishGameOptionsMenuInit( WindowLayout *layout, void *userData )

//-------------------------------------------------------------------------------------------------
/** This is called when a shutdown is complete for this menu */
//-------------------------------------------------------------------------------------------------
static void shutdownComplete( WindowLayout *layout )
{

	// hide the layout
	layout->hide( TRUE );
  TheShell->shutdownComplete( layout );

	// our shutdown is complete
	// what the munkees does this do?

	//TheShell->shutdownComplete( layout, (LANnextScreen != NULL) );

	//if (LANnextScreen != NULL)
	//{
	//	TheShell->push(LANnextScreen);
	//}

	//LANnextScreen = NULL;

}  // end if

//-------------------------------------------------------------------------------------------------
/** Skirmish Game Options menu shutdown method */
//-------------------------------------------------------------------------------------------------
void SkirmishGameOptionsMenuShutdown( WindowLayout *layout, void *userData )
{
	SignalUIInteraction(SHELL_SCRIPT_HOOK_SKIRMISH_CLOSED);

	// (G24) a shutdown with no animation is the one that can leave the layout standing - a match's start hides
	// the shell, it does not destroy the room: the windows go back where the layout put them, so the room set
	// up again after the match takes its homes from there and lays itself out once, not once more each match
	SeatGrid_close( *(Bool *)userData );

	ShutdownLobbyTabs();
	ShutdownLobbySeatVisuals();

	TheMouse->setCursor(Mouse::ARROW);
	TheMouse->setMouseText(UnicodeString::TheEmptyString,NULL,NULL);
  // if we are shutting down for an immediate pop, skip the animations
	Bool popImmediate = *(Bool *)userData;
	if( popImmediate )
	{

		shutdownComplete( layout );
		return;

	}  //end if

	TheShell->reverseAnimatewindow();

	
	// hide menu
//	layout->hide( TRUE );

	// our shutdown is complete
	TheTransitionHandler->reverse("SkirmishGameOptionsMenuFade");
	
}  // void SkirmishGameOptionsMenuShutdown( WindowLayout *layout, void *userData )

//-------------------------------------------------------------------------------------------------
/** Skirmish Game Options menu update method */
//-------------------------------------------------------------------------------------------------
void SkirmishGameOptionsMenuUpdate( WindowLayout * layout, void *userData)
{
	if (TheGameLogic->isInShellGame() && TheGameLogic->getFrame() == 1)
	{
		SignalUIInteraction(SHELL_SCRIPT_HOOK_SKIRMISH_ENTERED_FROM_GAME);
	}

	if(justEntered)
	{
		if(initialGadgetDelay == 1)
		{
			stillNeedsToSetOptions = TRUE;
			TheWindowManager->winSetFocus( parentSkirmishGameOptions );
			initialGadgetDelay = 2;
			justEntered = FALSE;
		}
		else
			initialGadgetDelay--;
	}

	// Coming back from a game, the shell map will be reloading,
	// in which case this transition isn't wanted until the load is done.
	if(stillNeedsToSetOptions && !TheGameLogic->isLoadingMap())
	{
		TheTransitionHandler->setGroup("SkirmishGameOptionsMenuFade");
		stillNeedsToSetOptions = FALSE;
	}

	// Back deletes the room's game at once, and the screen goes on updating while it animates out
	if (TheSkirmishGameInfo && FitRandomMapToRoom(TheSkirmishGameInfo))
	{
		skirmishPositionStartSpots();
		skirmishUpdateSlotList();
	}
	// (G26) players come or go: the Mode's teams follow them; a map picked over the room, or a new screen size: the seats follow
	SeatGrid_update();
	lobbyTestUpdate();

	if(TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
			TheShell->shutdownComplete( layout );
}// void SkirmishGameOptionsMenuUpdate( WindowLayout * layout, void *userData)

//-------------------------------------------------------------------------------------------------
/** Skirmish Game Options menu input callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType SkirmishGameOptionsMenuInput( GameWindow *window, UnsignedInt msg,
																			 WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg ) 
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
			UnsignedByte state = mData2;

			switch( key )
			{
				// ----------------------------------------------------------------------------------------
				case KEY_ESC:
				{
					//
					// send a simulated selected event to the parent window of the
					// back/exit button
					//
					// an open record closes first
					if( BitTest( state, KEY_STATE_UP ) && recordPopover && !recordPopover->winIsHidden() )
						showRecord( FALSE );
					else if( BitTest( state, KEY_STATE_UP ) )
					{
						TheWindowManager->winSendSystemMsg( window, GBM_SELECTED,
																							(WindowMsgData)buttonExit, buttonExitID );
					}  // end if
					// don't let key fall through anywhere else
					return MSG_HANDLED;
				}  // end escape
			}  // end switch( key )
		}  // end char
		break;

		// 2026-12-03: the wheel over the seats scrolls them when they do not all fit
		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
			if ( SeatGrid_wheel( msg, mData1 ) )
				return MSG_HANDLED;
			break;
	}  // end switch( msg )
	return MSG_IGNORED;
}//WindowMsgHandledType SkirmishGameOptionsMenuInput( GameWindow *window, UnsignedInt msg,


//-------------------------------------------------------------------------------------------------
/** Skirmish Game Options menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType SkirmishGameOptionsMenuSystem( GameWindow *window, UnsignedInt msg, 
														 WindowMsgData mData1, WindowMsgData mData2 )
{
	UnicodeString txtInput;
	switch( msg )
	{
		//-------------------------------------------------------------------------------------------------	
		case GWM_CREATE:
			{
				break;
			} // case GWM_DESTROY:
		//-------------------------------------------------------------------------------------------------
		case GWM_DESTROY:
			{
				break;
			} // case GWM_DESTROY:
		//-------------------------------------------------------------------------------------------------
		case GWM_INPUT_FOCUS:
			{	
				// if we're givin the opportunity to take the keyboard focus we must say we want it
				if( mData1 == TRUE )
					*(Bool *)mData2 = TRUE;

				return MSG_HANDLED;
			}//case GWM_INPUT_FOCUS:
		//-------------------------------------------------------------------------------------------------
		case GCM_SELECTED:
			{
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();
        if ( SeatGrid_boxPicked( controlID ) )
        {
          sandboxOk = FALSE;		// Fill all seats, Columns, Mode or Computers; what it changed is shown already (skirmishSeatsChanged)
          break;
        }
        else if ( controlID == comboBoxStartingCashID )
        {
          handleStartingCashSelection();
        }
        else if ( controlID == comboBoxSuperweaponsID )
        {
          handleSuperweaponSelection();
        }
        else if ( controlID == comboBoxIncomeSharingID )
        {
          handleIncomeSharingSelection();
        }
        else if ( controlID == comboBoxTechRespawnID )
        {
          handleTechRespawnSelection();
        }
        else if ( controlID == comboBoxSupplyPileLimitID )
        {
          handleSupplyPileLimitSelection();
        }
        else if ( HandleAIPersonaSelection( TheSkirmishGameInfo, comboBoxAIPersona, comboBoxAIPersonaID, (NameKeyType)controlID ) )
        {
          // the slot has it; Skirmish.ini keeps it with the rest of the slot list
        }
        else if ( HandleHandicapSelection( TheSkirmishGameInfo, comboBoxHandicap, comboBoxHandicapID, (NameKeyType)controlID ) )
        {
          // the same
        }
        else
        {
				  for (Int i = 0; i < theSeatWindows; i++)
				  {
					  if (controlID == comboBoxColorID[i])
					  {
						  handleColorSelection(i);
					  }
					  else if (controlID == comboBoxPlayerTemplateID[i])
					  {
						  handlePlayerTemplateSelection(i);
					  }
					  else if (controlID == comboBoxTeamID[i])
					  {
						  handleTeamSelection(i);
					  }
            else if (controlID == comboBoxPlayerID[i])
            {
              handlePlayerSelection(i);
            }
				  }
        }
				sandboxOk = FALSE;
        skirmishUpdateSlotList();
        break;
			}// case GCM_SELECTED:
		//-------------------------------------------------------------------------------------------------
		case GBM_SELECTED:
			{
				
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();
///				static NameKeyType buttonResetFPSID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:ButtonResetFPS" ) );
				if(buttonPushed)
					break;
				if ( controlID == checkBoxUnitLimitID )
				{
					TheSkirmishGameInfo->setUnitLimit( GadgetCheckBoxIsChecked( control ) );
					break;
				}
				if ( LobbyTabClicked( (NameKeyType)controlID ) )
					break;
				if ( controlID == buttonRecordID || controlID == buttonRecordCloseID )
				{
					showRecord( controlID == buttonRecordID );
					break;
				}
				if ( controlID == buttonExitID )
				{
					buttonPushed = TRUE;
          SkirmishPreferences prefs;
          prefs.write();
					if( skirmishMapSelectLayout )
						{
							skirmishMapSelectLayout->destroyWindows();
							skirmishMapSelectLayout->deleteInstance();
							skirmishMapSelectLayout = NULL;
						}
					TheShell->pop();
          if (TheGameInfo == TheSkirmishGameInfo)
            TheGameInfo = NULL;	// or it is left pointing at freed memory
          delete TheSkirmishGameInfo;
          TheSkirmishGameInfo = NULL;

				} //if ( controlID == buttonBack )
//				else if ( controlID == buttonResetFPSID )
//				{
//					static NameKeyType sliderGameSpeedID = TheNameKeyGenerator->nameToKey( AsciiString( "SkirmishGameOptionsMenu.wnd:SliderGameSpeed" ) );
//					GameWindow *sliderGameSpeed = TheWindowManager->winGetWindowFromId( parentSkirmishGameOptions, sliderGameSpeedID );
//					GadgetSliderSetPosition( sliderGameSpeed, TheGlobalData->m_framesPerSecondLimit );
//				}
				else if ( controlID == buttonSelectMapID )
				{
					sandboxOk = FALSE;
					//buttonBack->winEnable( false );
					skirmishMapSelectLayout = TheWindowManager->winCreateLayout( AsciiString( "Menus/SkirmishMapSelectMenu.wnd" ) );
					skirmishMapSelectLayout->runInit();
					skirmishMapSelectLayout->hide( FALSE );
					skirmishMapSelectLayout->bringForward();

				}
				else if ( controlID == buttonStartID )
				{
					buttonPushed = TRUE;
          SkirmishPreferences prefs;
          prefs.write();
					startPressed();
				}
				else if ( SeatGrid_buttonPressed( controlID ) )
				{
					// (G48) Fill in the blanks
				}
				else if ( controlID == buttonResetID )
				{
					SkirmishBattleHonors stats;
					stats.clear();
					stats.write();
					populateSkirmishBattleHonors();
				}
				else
				{
					for (Int i = 0; i < theSeatWindows; i++)
					{
						if (controlID == buttonMapStartPositionID[i])
						{
							Int playerIdxInPos = -1;
							for (Int j=0; j<TheSkirmishGameInfo->getSlotCount(); ++j)
							{
								GameSlot *slot = TheSkirmishGameInfo->getSlot(j);
								if (slot && slot->getStartPos() == i)
								{
									playerIdxInPos = j;
									break;
								}
							}
							if (playerIdxInPos >= 0)
							{
								GameSlot *slot = TheSkirmishGameInfo->getSlot(playerIdxInPos);
								if (playerIdxInPos == TheSkirmishGameInfo->getLocalSlotNum() || (TheSkirmishGameInfo->amIHost() && slot && slot->isAI()))
								{
									// it's one of my type.  Try to change it.
									Int nextPlayer = getNextSelectablePlayer(playerIdxInPos+1);
									handleStartPositionSelection(playerIdxInPos, -1);
									if (nextPlayer >= 0)
									{
										handleStartPositionSelection(nextPlayer, i);
									}
								}
							}
							else
							{
								// nobody in the slot - put us in
								Int nextPlayer = getNextSelectablePlayer(0);
								if (nextPlayer < 0)
									nextPlayer = TheSkirmishGameInfo->getLocalSlotNum();
								handleStartPositionSelection(nextPlayer, i);
							}
							skirmishUpdateSlotList();
							sandboxOk = FALSE;
						}
					}
				}
				break;
			}// case GBM_SELECTED:
		//-------------------------------------------------------------------------------------------------
		case GBM_SELECTED_RIGHT:
		{
			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();
			for (Int i = 0; i < theSeatWindows; i++)
			{
				if (controlID == buttonMapStartPositionID[i])
				{
					Int playerIdxInPos = -1;
					for (Int j=0; j<TheSkirmishGameInfo->getSlotCount(); ++j)
					{
						GameSlot *slot = TheSkirmishGameInfo->getSlot(j);
						if (slot && slot->getStartPos() == i)
						{
							playerIdxInPos = j;
							break;
						}
					}
					if (playerIdxInPos >= 0)
					{
						GameSlot *slot = TheSkirmishGameInfo->getSlot(playerIdxInPos);
						if (playerIdxInPos == TheSkirmishGameInfo->getLocalSlotNum() || (TheSkirmishGameInfo->amIHost() && slot && slot->isAI()))
						{
							// it's one of my type.  Remove it.
							handleStartPositionSelection(playerIdxInPos, -1);
						}
						skirmishUpdateSlotList();
						sandboxOk = FALSE;
					}
				}
			}					
			break;
		}
		//-------------------------------------------------------------------------------------------------
	  case GEM_EDIT_DONE:
	  case GEM_UPDATE_TEXT:
      {
        GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();
        if( controlID == textEntryPlayerNameID)
        {
          TheSkirmishGameInfo->getSlot(0)->setName(GadgetTextEntryGetText(textEntryPlayerName));
          //GadgetTextEntrySetText( textEntryPlayerName, TheSkirmishGameInfo->getSlot(0)->getName() );
        }
        break;
      }

		//-------------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;
	}//Switch
	return MSG_HANDLED;
}

void populateSkirmishBattleHonors(void)
{
	GameWindow *list = TheWindowManager->winGetWindowFromId(NULL, NAMEKEY("SkirmishGameOptionsMenu.wnd:ListboxInfo"));
	if (!list)
		return;

	SkirmishBattleHonors stats;

	list->winSetTooltipFunc(BattleHonorTooltip);
	GadgetListBoxReset( list );
	Int column = 0;
	Int row = 0;
	Int honors = stats.getHonors();

	UnicodeString uStr;
	GameWindow *streakWindow = TheWindowManager->winGetWindowFromId( NULL, NAMEKEY("SkirmishGameOptionsMenu.wnd:StaticTextStreakValue") );
	if (streakWindow)
	{
		uStr.format(u"%d", stats.getWinStreak());
		GadgetStaticTextSetText(streakWindow, uStr);
	}
	GameWindow *bestStreakWindow = TheWindowManager->winGetWindowFromId( NULL, NAMEKEY("SkirmishGameOptionsMenu.wnd:StaticTextBestStreakValue") );
	if (bestStreakWindow)
	{
		uStr.format(u"%d", stats.getBestWinStreak());
		GadgetStaticTextSetText(bestStreakWindow, uStr);
	}
	GameWindow *winsWindow = TheWindowManager->winGetWindowFromId( NULL, NAMEKEY("SkirmishGameOptionsMenu.wnd:StaticTextWinsValue") );
	if (winsWindow)
	{
		uStr.format(u"%d", stats.getWins());
		GadgetStaticTextSetText(winsWindow, uStr);
	}
	GameWindow *lossesWindow = TheWindowManager->winGetWindowFromId( NULL, NAMEKEY("SkirmishGameOptionsMenu.wnd:StaticTextLossesValue") );
	if (lossesWindow)
	{
		uStr.format(u"%d", stats.getLosses());
		GadgetStaticTextSetText(lossesWindow, uStr);
	}

	ResetBattleHonorInsertion();
	GadgetListBoxAddEntryImage(list, NULL, 0, 0, 10, 10, TRUE, GameMakeColor(255,255,255,255));
	
	// FIRST ROW OF HONORS
	row = 1; column = 0;

	// TEST FOR CHINA CAMPAIGN HONOR (GOLD, SILVER, BRONZE or GREYED OUT)
	if (stats.getCHINACampaignComplete(DIFFICULTY_HARD))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("ChinaCampaign_G"), TRUE,
			BATTLE_HONOR_CAMPAIGN_CHINA, row, column);
	} 
	else if (stats.getCHINACampaignComplete(DIFFICULTY_NORMAL))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("ChinaCampaign_S"), TRUE,
			BATTLE_HONOR_CAMPAIGN_CHINA, row, column);
	}
	else if (stats.getCHINACampaignComplete(DIFFICULTY_EASY))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("ChinaCampaign_B"), TRUE,
			BATTLE_HONOR_CAMPAIGN_CHINA, row, column);
	}
	else
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("ChinaCampaign_B"), (honors & BATTLE_HONOR_CAMPAIGN_CHINA),
			BATTLE_HONOR_CAMPAIGN_CHINA, row, column);
	}

	// TEST FOR GLA CAMPAIGN HONOR (GOLD, SILVER, BRONZE or GREYED OUT)
	if (stats.getGLACampaignComplete(DIFFICULTY_HARD))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("GLACampaign_G"), TRUE,
			BATTLE_HONOR_CAMPAIGN_GLA, row, column);
	} 
	else if (stats.getGLACampaignComplete(DIFFICULTY_NORMAL))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("GLACampaign_S"), TRUE,
			BATTLE_HONOR_CAMPAIGN_GLA, row, column);
	}
	else if (stats.getGLACampaignComplete(DIFFICULTY_EASY))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("GLACampaign_B"), TRUE,
			BATTLE_HONOR_CAMPAIGN_GLA, row, column);
	}
	else
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("GLACampaign_B"), (honors & BATTLE_HONOR_CAMPAIGN_GLA),
			BATTLE_HONOR_CAMPAIGN_GLA, row, column);
	}

	// TEST FOR GLA CAMPAIGN HONOR (GOLD, SILVER, BRONZE or GREYED OUT)
	if (stats.getUSACampaignComplete(DIFFICULTY_HARD))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("USACampaign_G"), TRUE,
			BATTLE_HONOR_CAMPAIGN_USA, row, column);
	} 
	else if (stats.getUSACampaignComplete(DIFFICULTY_NORMAL))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("USACampaign_S"), TRUE,
			BATTLE_HONOR_CAMPAIGN_USA, row, column);
	}
	else if (stats.getUSACampaignComplete(DIFFICULTY_EASY))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("USACampaign_B"), TRUE,
			BATTLE_HONOR_CAMPAIGN_USA, row, column);
	}
	else
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("USACampaign_B"), (honors & BATTLE_HONOR_CAMPAIGN_USA),
			BATTLE_HONOR_CAMPAIGN_USA, row, column);
	}

	// TEST FOR GENERALS CHALLENGE HONOR (GOLD, SILVER, BRONZE or GREYED OUT)
	Bool completedOnHard		= FALSE;
	Bool completedOnNormal	= FALSE;
	Bool completedOnEasy		= FALSE;
	for (int i = 0; i < MAX_GLOBAL_GENERAL_TYPES; ++i)
	{
		if (stats.getChallengeCampaignComplete(i, DIFFICULTY_HARD))
			completedOnHard = TRUE;

		if (stats.getChallengeCampaignComplete(i, DIFFICULTY_NORMAL))
			completedOnNormal = TRUE;

		if (stats.getChallengeCampaignComplete(i, DIFFICULTY_EASY))
			completedOnEasy = TRUE;
	}

	if (completedOnHard)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Challenge_Gold"), TRUE,
			BATTLE_HONOR_CHALLENGE_MODE, row, column);
	} 
	else if (completedOnNormal)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Challenge_Silver"), TRUE,
			BATTLE_HONOR_CHALLENGE_MODE, row, column);
	}
	else if (completedOnEasy)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Challenge_Bronz"), TRUE,
			BATTLE_HONOR_CHALLENGE_MODE, row, column);
	}
	else
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Challenge_Bronz"), FALSE,
			BATTLE_HONOR_CHALLENGE_MODE, row, column);
	}

	// TEST FOR AIR WING HONOR
	InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorAirWing"), (honors & BATTLE_HONOR_AIR_WING),
		BATTLE_HONOR_AIR_WING, row, column);

	// TEST FOR BATTLE TANK HONOR
	InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorBattleTank"), (honors & BATTLE_HONOR_BATTLE_TANK),
		BATTLE_HONOR_BATTLE_TANK, row, column);
	GadgetListBoxAddEntryImage(list, NULL, 2, 0, 10, 10, TRUE, GameMakeColor(255,255,255,255));

	// NEXT ROW OF HONORS
	row = 3; column = 0;

	// TEST FOR ENDURANCE HONOR (GOLD, SILVER, BRONZE or GREYED OUT)
	MapCache::const_iterator it;
	Bool missingEasy = FALSE;
	Bool missingMedium = FALSE;
	Bool missingBrutal = FALSE;
	for (it = TheMapCache->begin(); it != TheMapCache->end(); ++it)
	{
		if (!it->second.m_isOfficial || !it->second.m_isMultiplayer)
			continue;

		Bool easy = TRUE;
		Bool med = TRUE;
		Bool hard = TRUE;
		if (stats.getEnduranceMedal(it->first, SLOT_EASY_AI) == 0)
			easy = FALSE;
		if (stats.getEnduranceMedal(it->first, SLOT_MED_AI) == 0)
			med = FALSE;
		if (stats.getEnduranceMedal(it->first, SLOT_BRUTAL_AI) == 0)
			hard = FALSE;

		if (!easy && !med && !hard)
			missingEasy = TRUE;

		if (!med && !hard)
			missingMedium = TRUE;

		if (!hard)
			missingBrutal = TRUE;
	}
	if (!missingBrutal)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Endurance_G"), TRUE,
			BATTLE_HONOR_ENDURANCE, row, column);
	}
	else if (!missingMedium)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Endurance_S"), TRUE,
			BATTLE_HONOR_ENDURANCE, row, column);
	}
	else if (!missingEasy)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Endurance_B"), TRUE,
			BATTLE_HONOR_ENDURANCE, row, column);
	}
	else
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Endurance_B"), FALSE,
			BATTLE_HONOR_ENDURANCE, row, column);
	}

	// TEST FOR APOCALYPSE HONOR
	InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Apocalypse"), (honors & BATTLE_HONOR_APOCALYPSE),
		BATTLE_HONOR_APOCALYPSE, row, column);

	// TEST FOR BLITZ HONOR
	if (honors & BATTLE_HONOR_BLITZ5)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorBlitz5"), TRUE,
			BATTLE_HONOR_BLITZ5, row, column);
	}
	else if (honors & BATTLE_HONOR_BLITZ10)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorBlitz10"), TRUE,
			BATTLE_HONOR_BLITZ10, row, column);
	}
	else
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorBlitz10"), FALSE,
			BATTLE_HONOR_BLITZ10, row, column);
	}

	// TEST FOR STREAK HONOR
	Int streak = stats.getBestWinStreak();
	uStr.format(u"%10d", streak);
	if (streak >= 1000)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorStreak_1000"), TRUE,
			BATTLE_HONOR_STREAK, row, column, uStr, streak);
	}
	else if (streak >= 500)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorStreak_500"), TRUE,
			BATTLE_HONOR_STREAK, row, column, uStr, streak);
	}
	else if (streak >= 100)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorStreak_100"), TRUE,
			BATTLE_HONOR_STREAK, row, column, uStr, streak);
	}
	else if (streak >= 25)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorStreak_G"), TRUE,
			BATTLE_HONOR_STREAK, row, column, uStr, streak);
	}
	else if (streak >= 10)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorStreak_S"), TRUE,
			BATTLE_HONOR_STREAK, row, column, uStr, streak);
	}
	else if (streak >= 3)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorStreak_B"), TRUE,
			BATTLE_HONOR_STREAK, row, column, uStr, streak);
	}
	else
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorStreak_B"), FALSE,
			BATTLE_HONOR_STREAK, row, column, uStr, streak);
	}

	// TEST FOR DOMINATION HONOR
	Int totalWins = stats.getWins();
	uStr.format(u"%10d", totalWins);
	if (totalWins >= 10000)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Domination_10000"), TRUE,
			BATTLE_HONOR_DOMINATION, row, column, uStr, totalWins);
	}
	else if (totalWins >= 1000)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Domination_1000"), TRUE,
			BATTLE_HONOR_DOMINATION, row, column, uStr, totalWins);
	}
	else if (totalWins >= 500)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Domination_500"), TRUE,
			BATTLE_HONOR_DOMINATION, row, column, uStr, totalWins);
	}
	else if (totalWins >= 100)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Domination_100"), TRUE,
			BATTLE_HONOR_DOMINATION, row, column, uStr, totalWins);
	}
	else
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Domination_100"), FALSE,
			BATTLE_HONOR_DOMINATION, row, column, uStr, totalWins);
	}

	// TEST FOR ULTIMATE HONOR
	Bool perfect = TRUE;
	for (it = TheMapCache->begin(); it != TheMapCache->end(); ++it)
	{
		if (!it->second.m_isOfficial || !it->second.m_isMultiplayer)
			continue;
	
		Int totalOpponentSlots = it->second.m_numPlayers - 1;
		Int numBrutalOpponentsBeaten = stats.getEnduranceMedal(it->first, SLOT_BRUTAL_AI);
		if (numBrutalOpponentsBeaten < totalOpponentSlots)
		{
			perfect = FALSE;
			break;
		}
	}
	InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Ultimate"), perfect,
		BATTLE_HONOR_ULTIMATE, row, column);

	// TEST FOR CHALLENGE HONOR

	/*
	InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Loyalty_USA"), (honors & BATTLE_HONOR_LOYALTY_USA),
		BATTLE_HONOR_LOYALTY_USA, row, column);
	InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Loyalty_China"), (honors & BATTLE_HONOR_LOYALTY_CHINA),
		BATTLE_HONOR_LOYALTY_CHINA, row, column);
	InsertBattleHonor(list, TheMappedImageCollection->findImageByName("Loyalty_GLA"), (honors & BATTLE_HONOR_LOYALTY_GLA),
		BATTLE_HONOR_LOYALTY_GLA, row, column);
	*/

	/*
	if(BitTest(challenge, BH_CHALLENGE_MASK_7))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorChallenge7"), TRUE,
			BATTLE_HONOR_CHALLENGE, row, column);
	}
	else if (BitTest(challenge, BH_CHALLENGE_MASK_6))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorChallenge6"), TRUE,
			BATTLE_HONOR_CHALLENGE, row, column);
	}
	else if (BitTest(challenge, BH_CHALLENGE_MASK_5))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorChallenge5"), TRUE,
			BATTLE_HONOR_CHALLENGE, row, column);
	}
	else if (BitTest(challenge, BH_CHALLENGE_MASK_4))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorChallenge4"), TRUE,
			BATTLE_HONOR_CHALLENGE, row, column);
	}
	else if (BitTest(challenge, BH_CHALLENGE_MASK_3))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorChallenge3"), TRUE,
			BATTLE_HONOR_CHALLENGE, row, column);
	}
	else if (BitTest(challenge, BH_CHALLENGE_MASK_2))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorChallenge2"), TRUE,
			BATTLE_HONOR_CHALLENGE, row, column);
	}
	else if (BitTest(challenge, BH_CHALLENGE_MASK_1))
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorChallenge1"), TRUE,
			BATTLE_HONOR_CHALLENGE, row, column);
	}
	else
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("HonorChallenge1"), FALSE,
			BATTLE_HONOR_CHALLENGE, row, column);
	}
	*/

	UnsignedInt isPreorder = 0;
	GetUnsignedIntFromRegistry("", "Preorder", isPreorder);
	if (isPreorder != 0)
	{
		InsertBattleHonor(list, TheMappedImageCollection->findImageByName("OfficersClub"), TRUE,
			BATTLE_HONOR_OFFICERSCLUB, row, column);
	}
}
