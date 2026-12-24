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
// FILE: LanGameOptionsMenu.cpp
// Author: Chris Huybregts, October 2001
// Description: Lan Game Options Menu
///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine


#include "Common/PlayerTemplate.h"
#include "Common/GameEngine.h"
#include "Common/UserPreferences.h"
#include "Common/QuotedPrintable.h"
#include "GameClient/AnimateWindowManager.h"
#include "GameClient/WindowLayout.h"
#include "GameClient/Gadget.h"
#include "GameClient/Shell.h"
#include "GameClient/KeyDefs.h"
#include "GameClient/GameWindowManager.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/Display.h"
#include "GameClient/GadgetCheckBox.h"
#include "GameClient/GadgetComboBox.h"
#include "GameClient/GadgetTextEntry.h"
#include "GameClient/GadgetStaticText.h"
#include "GameClient/GadgetPushButton.h"
#include "GameClient/GadgetCheckBox.h"
#include "GameClient/MapUtil.h"
#include "GameClient/Mouse.h"
#include "GameClient/GameWindowTransitions.h"
#include "GameClient/SeatGrid.h"		// (G560) the seats past eight and the choices over them
#include "GameClient/ChallengeGenerals.h"
#include "GameNetwork/GameSpy/LobbyUtils.h"

#include "GameNetwork/FirewallHelper.h"
#include "GameNetwork/FileTransfer.h"		// (G480) GameSendsItsMap
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/IPEnumeration.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/NetworkUtil.h"		// (G486) ResolveIP, and the two below for the room's test
#include "GameLogic/GameLogic.h"
#include "Lib/Clock.h"
#include "Common/MultiplayerSettings.h"
#include "GameClient/GameText.h"
#include "GameNetwork/GUIUtil.h"

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

extern char *LANnextScreen;
extern Bool LANisShuttingDown;
extern Bool LANbuttonPushed;
extern void MapSelectorTooltip(GameWindow *window, WinInstanceData *instData,	UnsignedInt mouse);
extern void gameAcceptTooltip(GameWindow *window, WinInstanceData *instData, UnsignedInt mouse);
Color white = GameMakeColor( 255, 255, 255, 255 );
static bool s_isIniting = FALSE;
// window ids ------------------------------------------------------------------------------
static NameKeyType parentLanGameOptionsID = NAMEKEY_INVALID;

static NameKeyType comboBoxPlayerID[MAX_GAME_SLOTS] = { NAMEKEY_INVALID,NAMEKEY_INVALID,
																											NAMEKEY_INVALID,NAMEKEY_INVALID,
																											NAMEKEY_INVALID,NAMEKEY_INVALID,
																											NAMEKEY_INVALID,NAMEKEY_INVALID };

static NameKeyType buttonAcceptID[MAX_SLOTS] = { NAMEKEY_INVALID,NAMEKEY_INVALID,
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

static NameKeyType textEntryChatID = NAMEKEY_INVALID;
static NameKeyType textEntryMapDisplayID = NAMEKEY_INVALID;
static NameKeyType buttonBackID = NAMEKEY_INVALID;
static NameKeyType buttonStartID = NAMEKEY_INVALID;
static NameKeyType buttonEmoteID = NAMEKEY_INVALID;
static NameKeyType buttonSelectMapID = NAMEKEY_INVALID;
static NameKeyType comboBoxSuperweaponsID = NAMEKEY_INVALID;
static NameKeyType comboBoxStartingCashID = NAMEKEY_INVALID;
static NameKeyType comboBoxPeaceTimeID = NAMEKEY_INVALID;
static NameKeyType checkBoxUnitLimitID = NAMEKEY_INVALID;
static NameKeyType checkBoxProRulesID = NAMEKEY_INVALID;
static NameKeyType checkBoxTurboID = NAMEKEY_INVALID;
static NameKeyType comboBoxIncomeSharingID = NAMEKEY_INVALID;
static NameKeyType comboBoxTechRespawnID = NAMEKEY_INVALID;
static NameKeyType comboBoxSupplyPileLimitID = NAMEKEY_INVALID;
static NameKeyType windowMapID = NAMEKEY_INVALID;
// Window Pointers ------------------------------------------------------------------------
static GameWindow *parentLanGameOptions = NULL;
static GameWindow *buttonBack = NULL;
static GameWindow *buttonStart = NULL;
static GameWindow *buttonSelectMap = NULL;
static GameWindow *buttonEmote = NULL;
static GameWindow *textEntryChat = NULL;
static GameWindow *textEntryMapDisplay = NULL;
static GameWindow *comboBoxSuperweapons = NULL;
static GameWindow *comboBoxStartingCash = NULL;
static GameWindow *comboBoxPeaceTime = NULL;
static GameWindow *checkBoxUnitLimit = NULL;
static GameWindow *checkBoxProRules = NULL;
static GameWindow *checkBoxTurbo = NULL;
static GameWindow *comboBoxIncomeSharing = NULL;
static GameWindow *comboBoxTechRespawn = NULL;
static GameWindow *comboBoxSupplyPileLimit = NULL;
static GameWindow *windowMap = NULL;

// (G531) as long as a room can have seats: the shared helpers (GUIUtil.cpp) go through them up to getSlotCount(); NULL where the layout has no window
static GameWindow *comboBoxPlayer[MAX_GAME_SLOTS] = {NULL,NULL,NULL,NULL,
																									 NULL,NULL,NULL,NULL };
static GameWindow *buttonAccept[MAX_GAME_SLOTS] = {NULL,NULL,NULL,NULL,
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

/* (G560, 2026-12-24) The seats the layout has windows for, from the first: a hundred, or eight in a layout from before.  A map of up to eight players
	 shows EA's table of eight; a bigger one shows its seats as the skirmish room does (SeatGrid.cpp), with the chat under them. */
static Int s_seatWindows = 0;
static Int s_spotWindows = 0;											///< and the start spots on its map
static Int s_spotSize = 0;												///< a start spot's size in the layout
static Int s_listsForSeats = 0;										///< the seats the game had when the seats' lists were made (makeSeatLists)
static Bool s_makingLists = FALSE;								///< lists are being made: a selection now is nobody's pick
static Int s_seatsOpen = 0;												///< seats another person could take when the room last showed them
static Bool s_armiesOfComputer[MAX_GAME_SLOTS];		///< the seat's army list is a computer's, without the observer

//external declarations of the Gadgets the callbacks can use
GameWindow *listboxChatWindowLanGame = NULL;
NameKeyType listboxChatWindowLanGameID = NAMEKEY_INVALID;
WindowLayout *mapSelectLayout = NULL;

static Int getNextSelectablePlayer(Int start)
{
	LANGameInfo *game = TheLAN->GetMyGame();
	if (!game->amIHost())
		return -1;
	for (Int j=start; j<game->getSlotCount(); ++j)
	{
		LANGameSlot *slot = game->getLANSlot(j);
		if (slot && slot->getStartPos() == -1 &&
			( (j==game->getLocalSlotNum() && game->getConstSlot(j)->getPlayerTemplate()!=PLAYERTEMPLATE_OBSERVER)
			|| slot->isAI()))
		{
			return j;
		}
	}
	return -1;
}

static Int getFirstSelectablePlayer(const GameInfo *game)
{
	const GameSlot *slot = game->getConstSlot(game->getLocalSlotNum());
	if (!game->amIHost() || slot && slot->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER)
		return game->getLocalSlotNum();

	for (Int i=0; i<game->getSlotCount(); ++i)
	{
		slot = game->getConstSlot(i);
		if (slot && slot->isAI())
			return i;
	}

	return game->getLocalSlotNum();
}

void updateMapStartSpots( GameInfo *myGame, GameWindow *buttonMapStartPositions[], Bool onLoadScreen = FALSE );
void positionStartSpots( GameInfo *myGame, GameWindow *buttonMapStartPositions[], GameWindow *mapWindow);
void LanPositionStartSpots( void )
{
	// (G560) this room's map is smaller than the skirmish room's, and a hundred spots of EA's size would hide it
	const MapMetaData *md = TheMapCache->findMap( TheLAN->GetMyGame()->getMap() );
	const Int size = md != NULL && md->m_numPlayers > 56 ? s_spotSize * 3 / 4 : s_spotSize;
	for (Int i = 0; i < s_spotWindows; ++i)
	{
		Int width = 0, height = 0;
		buttonMapStartPosition[i]->winGetSize( &width, &height );
		if (width != size)
			buttonMapStartPosition[i]->winSetSize( size, size );
	}
	positionStartSpots( TheLAN->GetMyGame(), buttonMapStartPosition, windowMap);
}
static void playerTooltip(GameWindow *window,
													WinInstanceData *instData,
													UnsignedInt mouse)
{
	Int idx = -1;
	// i is used after the loop; VC6 for-scope let it escape.
	Int i;
	for (i =0; i<MAX_SLOTS; ++i)
	{
		if (window && window == GadgetComboBoxGetEditBox(comboBoxPlayer[i]))
		{
			idx = i;
			break;
		}
	}
	if (idx == -1)
		return;

	// The host leaving drops the game at once, and the menu stays on screen while the shell pops it
	// back to the lobby: a pointer resting on a slot then has no game to name a player from.
	LANGameInfo *myGame = TheLAN->GetMyGame();
	if (!myGame)
	{
		TheMouse->setCursorTooltip( UnicodeString::TheEmptyString );
		return;
	}

	LANPlayer *player = myGame->getLANSlot(idx)->getUser();
	if (!player)
	{
		DEBUG_ASSERTCRASH(myGame->getIP(idx) == 0, ("No player info in listbox!"));
		TheMouse->setCursorTooltip( UnicodeString::TheEmptyString );
		return;
	}
	UnicodeString tooltip;
	tooltip.format(TheGameText->fetch("TOOLTIP:LANPlayer"), player->getName().str(), player->getLogin().str(), player->getHost().str());
	TheMouse->setCursorTooltip( tooltip );
}

void StartPressed(void)
{
	LANGameInfo *myGame = TheLAN->GetMyGame();

	Bool isReady = true;
	Bool allHaveMap = true;
	Int playerCount = 0;
	if (!myGame)
	{
		return;
	}
	// a seat changed since the last frame: the new map goes out and everyone accepts it again
	if (TheLAN->AmIHost() && FitRandomMapToRoom(myGame))
	{
		PostToLanGameOptions(SEND_GAME_OPTS);
		return;
	}
	myGame->getLANSlot(0)->setAccept(); // cause we are, of course!

	int i;

	int numUsers = 0;
	int numHumans = 0;
	for (i=0; i<myGame->getSlotCount(); ++i)		// (G531) the computers behind the eight play too
	{
		GameSlot *slot = myGame->getSlot(i);
		if (slot && slot->isOccupied() && slot->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER)
		{
			if (slot && slot->isHuman())
				numHumans++;
			numUsers++;
		}
	}

	const MapMetaData *md = TheMapCache->findMap( myGame->getMap() );
	/* (G523, 2026-12-24) The computers that come in at the start ("Fill up") are players too, and each is a side of its own: two brothers in one team
		 against ninety-eight of them are no lonely team that has nobody to fight. */
	const Bool computersCome = md != NULL && md->m_numPlayers > MAX_SLOTS && myGame->getFillWithComputers() != GameInfo::FILL_OFF
		&& numUsers < md->m_numPlayers;

	// Check for too many players
	if (!md || md->m_numPlayers < numUsers)
	{
		if (TheLAN->AmIHost())
		{
			UnicodeString text;
			text.format(TheGameText->fetch("LAN:TooManyPlayers"), (md)?md->m_numPlayers:0);
			TheLAN->OnChat(UnicodeString(u"SYSTEM"), TheLAN->GetLocalIP(), text, LANAPI::LANCHAT_SYSTEM);
		}
		return;
	}

	// (G480) A map that is not sent has to lie on every PC, the same one: a guest's own checksum of it is held against the host's
	// (GameInfo::setMapCRC) and the answer is in his seat.  As long as somebody lacks it nothing starts, and the room says who.
	if (!GameSendsItsMap( myGame ))
	{
		UnicodeString without;
		for (i=0; i<MAX_SLOTS; ++i)
		{
			const GameSlot *slot = myGame->getConstSlot(i);
			if (slot == NULL || !slot->isHuman() || slot->hasMap())
				continue;
			if (!without.isEmpty())
				without.concat( u", " );
			without.concat( slot->getName() );
		}
		if (!without.isEmpty())
		{
			UnicodeString text;
			text.format( TheGameText->fetch( "LAN:StartNeedsTheMapFolder" ), without.str() );
			ShowLobbyChatTab();		// the line has to be seen: the host may be on the settings' page
			TheLAN->OnChat( UnicodeString( u"SYSTEM" ), TheLAN->GetLocalIP(), text, LANAPI::LANCHAT_SYSTEM );
			return;
		}
	}

	// Check for observer + AI players
	if (TheGlobalData->m_netMinPlayers && !numHumans)
	{
		if (TheLAN->AmIHost())
		{
			UnicodeString text = TheGameText->fetch("GUI:NeedHumanPlayers");
			TheLAN->OnChat(UnicodeString(u"SYSTEM"), TheLAN->GetLocalIP(), text, LANAPI::LANCHAT_SYSTEM);
		}
		return;
	}

	// Check for too few players
	if (numUsers < TheGlobalData->m_netMinPlayers && !computersCome)
	{
		if (TheLAN->AmIHost())
		{
			UnicodeString text;
			text.format(TheGameText->fetch("LAN:NeedMorePlayers"),numUsers);
			TheLAN->OnChat(UnicodeString(u"SYSTEM"), TheLAN->GetLocalIP(), text, LANAPI::LANCHAT_SYSTEM);
		}
		return;
	}

	// Check for too few teams
	int numRandom = computersCome ? md->m_numPlayers - numUsers : 0;
	std::set<Int> teams; 
	for (i=0; i<myGame->getSlotCount(); ++i)
	{
		GameSlot *slot = myGame->getSlot(i);
		if (slot && slot->isOccupied() && slot->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER)
		{
			if (slot->getTeamNumber() >= 0)
			{
				teams.insert(slot->getTeamNumber());
			}
			else
			{
				++numRandom;
			}
		}
	}
	if (numRandom + teams.size() < TheGlobalData->m_netMinPlayers)
	{
		if (TheLAN->AmIHost())
		{
			UnicodeString text;
			text.format(TheGameText->fetch("LAN:NeedMoreTeams"));
			TheLAN->OnChat(UnicodeString(u"SYSTEM"), TheLAN->GetLocalIP(), text, LANAPI::LANCHAT_SYSTEM);
		}
		return;
	}

	if (numRandom + teams.size() < 2)
	{
		UnicodeString text;
		text.format(TheGameText->fetch("GUI:SandboxMode"));
			TheLAN->OnChat(UnicodeString(u"SYSTEM"), TheLAN->GetLocalIP(), text, LANAPI::LANCHAT_SYSTEM);
	}

	// see if everyone's accepted and count the number of players in the game
	UnicodeString mapDisplayName;
	const MapMetaData *mapData = TheMapCache->findMap( myGame->getMap() );
	const Bool willTransfer = GameSendsItsMap( myGame );		// (G480)
	if (mapData)
	{
		mapDisplayName.format(u"%ls", mapData->m_displayName.str());
	}
	else
	{
		mapDisplayName.format(u"%hs", myGame->getMap().str());
	}
	for( i = 0; i < MAX_SLOTS; i++ )
	{
		LANGameSlot *slot = myGame->getLANSlot(i);
		if( slot->isHuman() && !slot->isAccepted())
		{
			isReady = false;
			if (!willTransfer)
			{
				if (!slot->hasMap())
				{
					UnicodeString msg;
					msg.format(TheGameText->fetch("GUI:PlayerNoMap"), slot->getName().str(), mapDisplayName.str());
					GadgetListBoxAddEntryText(listboxChatWindowLanGame, msg , chatSystemColor, -1, 0);
					allHaveMap = false;
				}
			}
		}
		if( slot->isHuman() && slot->getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER )
			playerCount++;
	}

	if(isReady)
	{
		for( i = 0; i < MAX_SLOTS; i++ )
		{
			LANGameSlot *slot = myGame->getLANSlot(i);
			if (slot && slot->isOpen())
			{
				slot->setState( SLOT_CLOSED );
				GadgetComboBoxSetSelectedPos(comboBoxPlayer[i], SLOT_CLOSED);
			}
		}
		TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);		// (G531) the guests see the rows closed too; the start itself brings the seats once more
		Int seconds = TheMultiplayerSettings->getStartCountdownTimerSeconds();
		if (seconds)
			TheLAN->RequestGameStartTimer(seconds);
		else
			TheLAN->RequestGameStart();
		LANEnableStartButton(false);
	}
	else
	{
		// Does everyone have the map?
		if (allHaveMap)
		{
			GadgetListBoxAddEntryText(listboxChatWindowLanGame, TheGameText->fetch("GUI:NotifiedStartIntent") , chatSystemColor, -1, 0);
			TheLAN->RequestAccept();
		}
	}

}//void StartPressed(void)

void LANEnableStartButton(Bool enabled)
{
	if (enabled)
		SeatGrid_lock( FALSE );		// (G560) a start called off in its last second
	buttonStart->winEnable(enabled);
	buttonSelectMap->winEnable(enabled);
}

// The countdown's last second: shutting the menu down clears every gadget pointer below, and a
// click that lands after that dereferences one of them.
void LANDisableButtons()
{
	buttonStart->winEnable(false);
	buttonBack->winEnable(false);
	buttonSelectMap->winEnable(false);
	comboBoxStartingCash->winEnable(false);

	GameWindow *optionalGadgets[] = { comboBoxSuperweapons, comboBoxPeaceTime, checkBoxUnitLimit,
		checkBoxProRules, comboBoxIncomeSharing, comboBoxTechRespawn, comboBoxSupplyPileLimit, checkBoxTurbo };
	for (Int i = 0; i < (Int)ARRAY_SIZE(optionalGadgets); ++i)
	{
		if (optionalGadgets[i])
			optionalGadgets[i]->winEnable(false);
	}

	SeatGrid_lock( TRUE );		// (G560) Fill all seats and the others over the seats, and the seats' numbers
	for (Int i = 0; i < s_seatWindows; ++i)
	{
		comboBoxPlayer[i]->winEnable(false);
		comboBoxColor[i]->winEnable(false);
		comboBoxPlayerTemplate[i]->winEnable(false);
		comboBoxTeam[i]->winEnable(false);
		if (comboBoxHandicap[i])
			comboBoxHandicap[i]->winEnable(false);
		if (buttonAccept[i])
			buttonAccept[i]->winEnable(false);
	}
	for (Int i = 0; i < s_spotWindows; ++i)
		buttonMapStartPosition[i]->winEnable(false);
}

static void handleColorSelection(int index)
{
	GameWindow *combo = comboBoxColor[index];
	Int color, selIndex;
	GadgetComboBoxGetSelectedPos(combo, &selIndex);
	color = (Int)(intptr_t)GadgetComboBoxGetItemData(combo, selIndex);

	LANGameInfo *myGame = TheLAN->GetMyGame();

	if (myGame)
	{
		LANGameSlot * slot = myGame->getLANSlot(index);
		if (color == slot->getColor())
			return;

		if (color >= -1 && color < TheMultiplayerSettings->getNumColors())
		{
			Bool colorAvailable = TRUE;
			if(color != -1 )
			{
				for(Int i=0; i <myGame->getSlotCount(); i++)
				{
					LANGameSlot *checkSlot = myGame->getLANSlot(i);
					if(color == checkSlot->getColor() && slot != checkSlot)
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

		if (myGame->amIHost())
		{
			if (!s_isIniting)
			{
				// send around a new slotlist
				TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
				lanUpdateSlotList();
			}
		}
		else
		{
			// request the color from the host
			if (!slot->isLocalPlayer() || !AreSlotListUpdatesEnabled())
				return;

			AsciiString options;
			options.format("Color=%d", color);
			TheLAN->RequestGameOptions(options, true);
		}
	}
}

static void handlePlayerTemplateSelection(int index)
{
	GameWindow *combo = comboBoxPlayerTemplate[index];
	Int playerTemplate, selIndex;
	GadgetComboBoxGetSelectedPos(combo, &selIndex);
	playerTemplate = (Int)(intptr_t)GadgetComboBoxGetItemData(combo, selIndex);
	LANGameInfo *myGame = TheLAN->GetMyGame();

	if (myGame)
	{
		LANGameSlot * slot = myGame->getLANSlot(index);
		if (playerTemplate == slot->getPlayerTemplate())
			return;

		Int oldTemplate = slot->getPlayerTemplate();
		slot->setPlayerTemplate(playerTemplate);
		// the host's own pick, or his AI's, gets the budget check a request gets in LANAPI::OnGameOptions
		if (myGame->amIHost() && GameInfoToAsciiString(myGame).isEmpty())
		{
			playerTemplate = PLAYERTEMPLATE_RANDOM;
			slot->setPlayerTemplate(playerTemplate);
		}

		if (oldTemplate == PLAYERTEMPLATE_OBSERVER)
		{
			// was observer, so populate color & team with all, and enable
			GadgetComboBoxSetSelectedPos(comboBoxColor[index], 0);
			GadgetComboBoxSetSelectedPos(comboBoxTeam[index], 0);
			slot->setStartPos(-1);
		}
		else if (playerTemplate == PLAYERTEMPLATE_OBSERVER)
		{
			// is becoming observer, so populate color & team with random only, and disable
			GadgetComboBoxSetSelectedPos(comboBoxColor[index], 0);
			GadgetComboBoxSetSelectedPos(comboBoxTeam[index], 0);
			slot->setStartPos(-1);
		}

		myGame->resetAccepted();

		if (myGame->amIHost())
		{
			if (!s_isIniting)
			{
				// send around a new slotlist
				TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
				lanUpdateSlotList();
			}
		}
		else
		{
			// request the playerTemplate from the host
			if (AreSlotListUpdatesEnabled())
			{
				AsciiString options;
				options.format("PlayerTemplate=%d", playerTemplate);
				TheLAN->RequestGameOptions(options, true);
			}
		}
	}
}

static void handleStartPositionSelection(Int player, int startPos)
{
	LANGameInfo *myGame = TheLAN->GetMyGame();
	
	if (myGame)
	{
		LANGameSlot * slot = myGame->getLANSlot(player);
		if (startPos == slot->getStartPos())
			return;
		Bool skip = FALSE;
		if (startPos < 0)
		{
			skip = TRUE;
		}

		if(!skip)
		{	
			Bool isAvailable = TRUE;
			for(Int i = 0; i < myGame->getSlotCount(); ++i)
			{
				if(i != player && myGame->getSlot(i)->getStartPos() == startPos)
				{
					isAvailable = FALSE;
					break;
				}
			}
			if( !isAvailable )
				return;
		}
		slot->setStartPos(startPos);

		if (myGame->amIHost())
		{
			if (!s_isIniting)
			{
				// send around a new slotlist
				myGame->resetAccepted();
				TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
				lanUpdateSlotList();
			}
		}
		else
		{
			// request the color from the host
			if (AreSlotListUpdatesEnabled())
			{
				AsciiString options;
				options.format("StartPos=%d", slot->getStartPos());
				TheLAN->RequestGameOptions(options, true);
			}
		}
	}
}



static void handleTeamSelection(int index)
{
	GameWindow *combo = comboBoxTeam[index];
	Int team, selIndex;
	GadgetComboBoxGetSelectedPos(combo, &selIndex);
	team = (Int)(intptr_t)GadgetComboBoxGetItemData(combo, selIndex);
	LANGameInfo *myGame = TheLAN->GetMyGame();

	if (myGame)
	{
		LANGameSlot * slot = myGame->getLANSlot(index);
		if (team == slot->getTeamNumber())
			return;

		slot->setTeamNumber(team);
		myGame->resetAccepted();

		if (myGame->amIHost())
		{
			if (!s_isIniting)
			{
				// send around a new slotlist
				myGame->resetAccepted();
				TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
				lanUpdateSlotList();
			}
		}
		else
		{
			// request the team from the host
			if (AreSlotListUpdatesEnabled())
			{
				AsciiString options;
				options.format("Team=%d", team);
				TheLAN->RequestGameOptions(options, true);
			}
		}
	}
}

// HandleHandicapSelection has set the host's slot; the same round as a team pick from here
static void handleHandicapSelection(Int handicap)
{
	LANGameInfo *myGame = TheLAN->GetMyGame();
	myGame->resetAccepted();

	if (myGame->amIHost())
	{
		if (!s_isIniting)
		{
			TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
			lanUpdateSlotList();
		}
	}
	else if (AreSlotListUpdatesEnabled())
	{
		AsciiString options;
		options.format("Handicap=%d", handicap);
		TheLAN->RequestGameOptions(options, true);
	}
}

static void handleStartingCashSelection()
{
  LANGameInfo *myGame = TheLAN->GetMyGame();
  
  if (myGame)
  {
    Int selIndex;
    GadgetComboBoxGetSelectedPos(comboBoxStartingCash, &selIndex);

    Money startingCash;
    startingCash.deposit( (UnsignedInt)(uintptr_t)GadgetComboBoxGetItemData( comboBoxStartingCash, selIndex ), FALSE );
    myGame->setStartingCash( startingCash );
    myGame->resetAccepted();

    if (myGame->amIHost())
    {
      if (!s_isIniting)
      {
        // send around the new data
        TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
        lanUpdateSlotList(); // Update the accepted button UI
      }
    }
  }
}

static void handlePeaceTimeSelection()
{
  LANGameInfo *myGame = TheLAN->GetMyGame();

  if (myGame && comboBoxPeaceTime)
  {
    myGame->setPeaceTime( PeaceTimeFromComboBox( comboBoxPeaceTime ) );
    myGame->resetAccepted();

    if (myGame->amIHost() && !s_isIniting)
    {
      TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
      lanUpdateSlotList(); // Update the accepted button UI
    }
  }
}

static void handleIncomeSharingSelection()
{
  LANGameInfo *myGame = TheLAN->GetMyGame();

  // setting the box from the host's options selects it too; only a real change is worth a new options string
  if (myGame == NULL || comboBoxIncomeSharing == NULL || myGame->getIncomeSharing() == IncomeSharingFromComboBox( comboBoxIncomeSharing ))
    return;

  myGame->setIncomeSharing( IncomeSharingFromComboBox( comboBoxIncomeSharing ) );
  myGame->resetAccepted();

  if (myGame->amIHost() && !s_isIniting)
  {
    TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
    lanUpdateSlotList(); // Update the accepted button UI
  }
}

static void handleTechRespawnSelection()
{
  LANGameInfo *myGame = TheLAN->GetMyGame();

  // the same guard as income sharing above
  if (myGame == NULL || comboBoxTechRespawn == NULL || myGame->getTechRespawn() == TechRespawnFromComboBox( comboBoxTechRespawn ))
    return;

  myGame->setTechRespawn( TechRespawnFromComboBox( comboBoxTechRespawn ) );
  myGame->resetAccepted();

  if (myGame->amIHost() && !s_isIniting)
  {
    TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
    lanUpdateSlotList(); // Update the accepted button UI
  }
}

static void handleSupplyPileLimitSelection()
{
  LANGameInfo *myGame = TheLAN->GetMyGame();

  // the same guard as income sharing above
  if (myGame == NULL || comboBoxSupplyPileLimit == NULL || myGame->getSupplyPileLimit() == SupplyPileLimitFromComboBox( comboBoxSupplyPileLimit ))
    return;

  myGame->setSupplyPileLimit( SupplyPileLimitFromComboBox( comboBoxSupplyPileLimit ) );
  myGame->resetAccepted();

  if (myGame->amIHost() && !s_isIniting)
  {
    TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
    lanUpdateSlotList(); // Update the accepted button UI
  }
}

static void handleProRulesSelection()
{
  LANGameInfo *myGame = TheLAN->GetMyGame();

  // the same guard as the unit limit box below
  if (myGame == NULL || checkBoxProRules == NULL || myGame->getProRules() == GadgetCheckBoxIsChecked( checkBoxProRules ))
    return;

  myGame->setProRules( GadgetCheckBoxIsChecked( checkBoxProRules ) );
  myGame->resetAccepted();

  if (myGame->amIHost() && !s_isIniting)
  {
    TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
    lanUpdateSlotList(); // Update the accepted button UI
  }
}

static void handleTurboSelection()
{
  LANGameInfo *myGame = TheLAN->GetMyGame();

  // the same guard as the Pro Rules box above
  if (myGame == NULL || checkBoxTurbo == NULL || myGame->getTurbo() == GadgetCheckBoxIsChecked( checkBoxTurbo ))
    return;

  myGame->setTurbo( GadgetCheckBoxIsChecked( checkBoxTurbo ) );
  myGame->resetAccepted();

  if (myGame->amIHost() && !s_isIniting)
  {
    TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
    lanUpdateSlotList(); // Update the accepted button UI
  }
}

// the host's to change, everyone's to see
static void updateTurboCheckBox( GameInfo *game, Bool hostMayEdit )
{
  checkBoxTurbo->winEnable( hostMayEdit );
  if ( GadgetCheckBoxIsChecked( checkBoxTurbo ) != game->getTurbo() )
    GadgetCheckBoxSetChecked( checkBoxTurbo, game->getTurbo() );
}

static void handleUnitLimitSelection()
{
  LANGameInfo *myGame = TheLAN->GetMyGame();

  // setting the box from the host's options clicks it too; only a real change is worth a new options string
  if (myGame == NULL || checkBoxUnitLimit == NULL || myGame->getUnitLimit() == GadgetCheckBoxIsChecked( checkBoxUnitLimit ))
    return;

  myGame->setUnitLimit( GadgetCheckBoxIsChecked( checkBoxUnitLimit ) );
  myGame->resetAccepted();

  if (myGame->amIHost() && !s_isIniting)
  {
    TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
    lanUpdateSlotList(); // Update the accepted button UI
  }
}

static void handleSuperweaponSelection()
{
  LANGameInfo *myGame = TheLAN->GetMyGame();

  if (myGame && comboBoxSuperweapons)
  {
    myGame->setSuperweaponRestriction( SuperweaponRestrictionFromComboBox( comboBoxSuperweapons ) );
    myGame->resetAccepted();

    if (myGame->amIHost())
    {
      if (!s_isIniting)
      {
        // send around a new slotlist
        TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
        lanUpdateSlotList(); // Update the accepted button UI
      }
    }
  }
}

/** (G560) What the seats' lists offer depends on the room: with a hundred seats there are more teams and more colours than with eight
	* (PopulateTeamComboBox, PopulateColorComboBox), and a computer's armies come without the observer.  Made again only when that changes. */
static void makeSeatLists( LANGameInfo *game )
{
	const Int seats = min( game->getSlotCount(), s_seatWindows );
	const Bool all = s_listsForSeats != game->getSlotCount();
	s_makingLists = TRUE;
	for (Int i = 0; i < seats; ++i)
	{
		if (all)
		{
			PopulateColorComboBox( i, comboBoxColor, game );
			PopulateTeamComboBox( i, comboBoxTeam, game );
		}
		const Bool computer = i >= MAX_SLOTS || game->getLANSlot( i )->isAI();
		if (computer != s_armiesOfComputer[i] || GadgetComboBoxGetLength( comboBoxPlayerTemplate[i] ) == 0)
			PopulatePlayerTemplateComboBox( i, comboBoxPlayerTemplate, game, !computer );
		s_armiesOfComputer[i] = computer;
	}
	s_makingLists = FALSE;
	s_listsForSeats = game->getSlotCount();
}

static Int openSeatsOf( const LANGameInfo *game )
{
	Int open = 0;
	for (Int i = 0; i < MAX_SLOTS; ++i)
		if (game->getConstLANSlot( i )->isOpen())
			++open;
	return open;
}

/// a line of the room's own in the chat; the string table may say it otherwise, in every language
static void sayInTheRoom( const char *label, const char16_t *english )
{
	Bool exists = FALSE;
	UnicodeString says = TheGameText->fetch( label, &exists );
	if (!exists)
		says = english;
	TheLAN->OnChat( UnicodeString( u"SYSTEM" ), TheLAN->GetLocalIP(), says, LANAPI::LANCHAT_SYSTEM );
}

void lanUpdateSlotList( void )
{
	if(!AreSlotListUpdatesEnabled() || s_isIniting)
		return;
	LANGameInfo *game = TheLAN->GetMyGame();
	if (game == NULL)
		return;
	makeSeatLists( game );
	UpdateSlotList( game, comboBoxPlayer, comboBoxColor,
		comboBoxPlayerTemplate, comboBoxTeam, buttonAccept, buttonStart, buttonMapStartPosition);
	UpdateAIPersonaComboBoxes( game, comboBoxAIPersona );
	UpdateHandicapComboBoxes( game, comboBoxHandicap, comboBoxTeam );
	UpdateLobbySeatVisuals( game );

	updateMapStartSpots(game, buttonMapStartPosition);
	SeatGrid_seatsShown();		// (G560) the cards follow the map and its seats, the Mode the teams
	s_seatsOpen = openSeatsOf( game );
}

// ------------------------------------------------------------------------------------------------
// (G560) What the room tells the grid of its seats (SeatGrid.h)
// ------------------------------------------------------------------------------------------------
static GameInfo *lanGame( void )
{
	return TheLAN != NULL && !LANisShuttingDown ? TheLAN->GetMyGame() : NULL;
}

static Bool lanMayChange( void )
{
	return TheLAN != NULL && TheLAN->AmIHost();
}

/** The host changed seats with the choices over them, or by a click on a number: once to everybody, however many seats it was.  FALSE when it does not
	* fit into what is sent; the grid takes the change back, and the chat says so. */
static Bool lanSeatsChanged( void )
{
	LANGameInfo *game = TheLAN->GetMyGame();
	if (GameInfoToAsciiString( game ).isEmpty())
	{
		sayInTheRoom( "LAN:SeatsDoNotFit", u"So many different seats cannot be sent to the other players. The change was taken back." );
		return FALSE;
	}
	if (s_seatsOpen > 0 && openSeatsOf( game ) == 0)
		sayInTheRoom( "LAN:NoSeatIsOpen", u"No seat is open for another player now. To open one, click the number of a seat from 2 to 8 until it says Open." );
	game->resetAccepted();
	TheLAN->RequestGameOptions( GenerateGameOptionsString(), true );
	lanUpdateSlotList();
	return TRUE;
}

// the rows of cards end where six of them do, so the chat keeps five or six lines under them; people sit in the network's eight seats only
static const SeatGridRoom theLanSeats =
{
	"LanGameOptionsMenu.wnd", "GadgetParent", "LINE", "ListboxChatWindowLanGame", "TextEntryChat", "ButtonEmote", "Network.ini",
	"NETWORK ROOM", 722, MAX_SLOTS, FALSE, lanGame, lanMayChange, lanSeatsChanged, lanUpdateSlotList
};

//-------------------------------------------------------------------------------------------------
/** Initialize the Gadgets Options Menu */
//-------------------------------------------------------------------------------------------------
void InitLanGameGadgets( void )
{
	//Initialize the gadget IDs
	parentLanGameOptionsID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:LanGameOptionsMenuParent" ) );
	buttonBackID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ButtonBack" ) );
	buttonStartID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ButtonStart" ) );
	textEntryChatID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:TextEntryChat" ) );
	textEntryMapDisplayID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:TextEntryMapDisplay" ) );
	listboxChatWindowLanGameID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ListboxChatWindowLanGame" ) );
	buttonEmoteID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ButtonEmote" ) );
	buttonSelectMapID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ButtonSelectMap" ) );
  comboBoxSuperweaponsID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ComboBoxSuperweapons" ) );
  comboBoxStartingCashID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ComboBoxStartingCash" ) );
  comboBoxPeaceTimeID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ComboBoxPeaceTime" ) );
  checkBoxUnitLimitID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:CheckBoxUnitLimit" ) );
  checkBoxProRulesID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:CheckBoxProRules" ) );
  checkBoxTurboID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:CheckBoxTurbo" ) );
  comboBoxIncomeSharingID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ComboBoxIncomeSharing" ) );
  comboBoxTechRespawnID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ComboBoxTechRespawn" ) );
  comboBoxSupplyPileLimitID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:ComboBoxSupplyPileLimit" ) );
	windowMapID = TheNameKeyGenerator->nameToKey( AsciiString( "LanGameOptionsMenu.wnd:MapWindow" ) );

	// Initialize the pointers to our gadgets
	parentLanGameOptions = TheWindowManager->winGetWindowFromId( NULL, parentLanGameOptionsID );
	DEBUG_ASSERTCRASH(parentLanGameOptions, ("Could not find the parentLanGameOptions"));
	buttonEmote = TheWindowManager->winGetWindowFromId( parentLanGameOptions,buttonEmoteID  );
	DEBUG_ASSERTCRASH(buttonEmote, ("Could not find the buttonEmote"));
	buttonSelectMap = TheWindowManager->winGetWindowFromId( parentLanGameOptions,buttonSelectMapID  );
	DEBUG_ASSERTCRASH(buttonSelectMap, ("Could not find the buttonSelectMap"));
	buttonStart = TheWindowManager->winGetWindowFromId( parentLanGameOptions,buttonStartID  );
	DEBUG_ASSERTCRASH(buttonStart, ("Could not find the buttonStart"));
	buttonBack = TheWindowManager->winGetWindowFromId( parentLanGameOptions,  buttonBackID);
	DEBUG_ASSERTCRASH(buttonBack, ("Could not find the buttonBack"));
	listboxChatWindowLanGame = TheWindowManager->winGetWindowFromId( parentLanGameOptions, listboxChatWindowLanGameID );
	DEBUG_ASSERTCRASH(listboxChatWindowLanGame, ("Could not find the listboxChatWindowLanGame"));
	textEntryChat = TheWindowManager->winGetWindowFromId( parentLanGameOptions, textEntryChatID );
	DEBUG_ASSERTCRASH(textEntryChat, ("Could not find the textEntryChat"));
	textEntryMapDisplay = TheWindowManager->winGetWindowFromId( parentLanGameOptions, textEntryMapDisplayID );
	DEBUG_ASSERTCRASH(textEntryMapDisplay, ("Could not find the textEntryMapDisplay"));
  comboBoxSuperweapons = TheWindowManager->winGetWindowFromId( parentLanGameOptions, comboBoxSuperweaponsID );
  DEBUG_ASSERTCRASH(comboBoxSuperweapons, ("Could not find the comboBoxSuperweapons"));
	if (comboBoxSuperweapons)
		PopulateSuperweaponComboBox(comboBoxSuperweapons, TheLAN->GetMyGame(), TheLAN->AmIHost());
  comboBoxStartingCash = TheWindowManager->winGetWindowFromId( parentLanGameOptions, comboBoxStartingCashID );
  DEBUG_ASSERTCRASH(comboBoxStartingCash, ("Could not find the comboBoxStartingCash"));
	PopulateStartingCashComboBox(comboBoxStartingCash, TheLAN->GetMyGame());
	// this one is the fork's own control, and it lives in the fork's copy of the layout under
	// Run/Window - a stale Run/ has EA's file, which does not carry it.  Missing is survivable
	// (peace time then reads as off), a null dereference in Release is not.
  comboBoxPeaceTime = TheWindowManager->winGetWindowFromId( parentLanGameOptions, comboBoxPeaceTimeID );
  DEBUG_ASSERTCRASH(comboBoxPeaceTime, ("Could not find the comboBoxPeaceTime"));
	if (comboBoxPeaceTime)
		PopulatePeaceTimeComboBox(comboBoxPeaceTime, TheLAN->GetMyGame(), TheLAN->AmIHost());
	// the fork's own control too, and missing is survivable the same way
  checkBoxUnitLimit = TheWindowManager->winGetWindowFromId( parentLanGameOptions, checkBoxUnitLimitID );
  DEBUG_ASSERTCRASH(checkBoxUnitLimit, ("Could not find the checkBoxUnitLimit"));
	if (checkBoxUnitLimit)
		UpdateUnitLimitCheckBox(checkBoxUnitLimit, TheLAN->GetMyGame(), TheLAN->AmIHost());
  checkBoxProRules = TheWindowManager->winGetWindowFromId( parentLanGameOptions, checkBoxProRulesID );
  DEBUG_ASSERTCRASH(checkBoxProRules, ("Could not find the checkBoxProRules"));
	if (checkBoxProRules)
		UpdateProRulesCheckBox(checkBoxProRules, TheLAN->GetMyGame(), TheLAN->AmIHost());
  // the fork's box, which a stock or modded layout does not have
  checkBoxTurbo = TheWindowManager->winGetWindowFromId( parentLanGameOptions, checkBoxTurboID );
	if (checkBoxTurbo)
		updateTurboCheckBox(TheLAN->GetMyGame(), TheLAN->AmIHost());
  comboBoxIncomeSharing = TheWindowManager->winGetWindowFromId( parentLanGameOptions, comboBoxIncomeSharingID );
  DEBUG_ASSERTCRASH(comboBoxIncomeSharing, ("Could not find the comboBoxIncomeSharing"));
	if (comboBoxIncomeSharing)
		PopulateIncomeSharingComboBox(comboBoxIncomeSharing, TheLAN->GetMyGame(), TheLAN->AmIHost());
  comboBoxTechRespawn = TheWindowManager->winGetWindowFromId( parentLanGameOptions, comboBoxTechRespawnID );
  DEBUG_ASSERTCRASH(comboBoxTechRespawn, ("Could not find the comboBoxTechRespawn"));
	if (comboBoxTechRespawn)
		PopulateTechRespawnComboBox(comboBoxTechRespawn, TheLAN->GetMyGame(), TheLAN->AmIHost());
  comboBoxSupplyPileLimit = TheWindowManager->winGetWindowFromId( parentLanGameOptions, comboBoxSupplyPileLimitID );
  DEBUG_ASSERTCRASH(comboBoxSupplyPileLimit, ("Could not find the comboBoxSupplyPileLimit"));
	if (comboBoxSupplyPileLimit)
		PopulateSupplyPileLimitComboBox(comboBoxSupplyPileLimit, TheLAN->GetMyGame(), TheLAN->AmIHost());

	windowMap = TheWindowManager->winGetWindowFromId( parentLanGameOptions,windowMapID  );
	DEBUG_ASSERTCRASH(windowMap, ("Could not find the LanGameOptionsMenu.wnd:MapWindow" ));

	Int localSlotNum = TheLAN->GetMyGame()->getLocalSlotNum();
	DEBUG_ASSERTCRASH(localSlotNum >= 0, ("Bad slot number!"));

	//Added By Sadullah Nader
	//Tooltip function is being set for techBuildings, and supplyDocks

	windowMap->winSetTooltipFunc(MapSelectorTooltip);
	//End Add

	// (G560) as many seats and start spots as the layout has
	s_seatWindows = s_spotWindows = 0;
	while (s_seatWindows < MAX_GAME_SLOTS)
	{
		AsciiString seatName;
		seatName.format("LanGameOptionsMenu.wnd:ComboBoxPlayer%d", s_seatWindows);
		if (TheWindowManager->winGetWindowFromId( parentLanGameOptions, NAMEKEY( seatName ) ) == NULL)
			break;
		++s_seatWindows;
	}
	while (s_spotWindows < MAX_GAME_SLOTS)
	{
		AsciiString spotName;
		spotName.format("LanGameOptionsMenu.wnd:ButtonMapStartPosition%d", s_spotWindows);
		buttonMapStartPositionID[s_spotWindows] = NAMEKEY( spotName );
		buttonMapStartPosition[s_spotWindows] = TheWindowManager->winGetWindowFromId( parentLanGameOptions, buttonMapStartPositionID[s_spotWindows] );
		if (buttonMapStartPosition[s_spotWindows] == NULL)
			break;
		++s_spotWindows;
	}
	s_spotSize = 0;
	if (s_spotWindows > 0)
	{
		Int height = 0;
		buttonMapStartPosition[0]->winGetSize( &s_spotSize, &height );
	}
	s_listsForSeats = TheLAN->GetMyGame()->getSlotCount();

	for (Int i = 0; i < s_seatWindows; i++)
	{
		AsciiString tmpString;
		tmpString.format("LanGameOptionsMenu.wnd:ComboBoxPlayer%d", i);
		comboBoxPlayerID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		comboBoxPlayer[i] = TheWindowManager->winGetWindowFromId( parentLanGameOptions, comboBoxPlayerID[i] );
		GadgetComboBoxReset(comboBoxPlayer[i]);
		GadgetComboBoxGetEditBox(comboBoxPlayer[i])->winSetTooltipFunc(playerTooltip);

		if(localSlotNum == i)
		{
			GadgetComboBoxAddEntry(comboBoxPlayer[i],TheLAN->GetMyName(),white);
		}
		else
		{
			PopulatePlayerSlotComboBox(comboBoxPlayer[i], white, FALSE, i < MAX_SLOTS);		// (G560) no person sits past the eighth seat, so none of those is ever open
		}
		/*
		if(i != 0)
		{
			TheLAN->GetMyGame()->getLANSlot(i)->setState(SLOT_OPEN);
		}
		*/

		tmpString.format("LanGameOptionsMenu.wnd:ComboBoxColor%d", i);
		comboBoxColorID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		comboBoxColor[i] = TheWindowManager->winGetWindowFromId( parentLanGameOptions, comboBoxColorID[i] );
		DEBUG_ASSERTCRASH(comboBoxColor[i], ("Could not find the comboBoxColor[%d]",i ));
		const Bool shown = i < MAX_SLOTS || TheLAN->GetMyGame()->getSlotCount() > MAX_SLOTS;		// (G560) else made when a map needs them (makeSeatLists)
		if (shown)
		{
			PopulateColorComboBox(i, comboBoxColor, TheLAN->GetMyGame());
			GadgetComboBoxSetSelectedPos(comboBoxColor[i], 0);
		}
		
		tmpString.format("LanGameOptionsMenu.wnd:ComboBoxPlayerTemplate%d", i);
		comboBoxPlayerTemplateID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		comboBoxPlayerTemplate[i] = TheWindowManager->winGetWindowFromId( parentLanGameOptions, comboBoxPlayerTemplateID[i] );
		DEBUG_ASSERTCRASH(comboBoxPlayerTemplate[i], ("Could not find the comboBoxPlayerTemplate[%d]",i ));
		PopulatePlayerTemplateComboBox(i, comboBoxPlayerTemplate, TheLAN->GetMyGame(), i < MAX_SLOTS);
		s_armiesOfComputer[i] = i >= MAX_SLOTS;

		// add tooltips to the player template combobox and listbox
		comboBoxPlayerTemplate[i]->winSetTooltipFunc(playerTemplateComboBoxTooltip);
		GadgetComboBoxGetListBox(comboBoxPlayerTemplate[i])->winSetTooltipFunc(playerTemplateListBoxTooltip);

		tmpString.format("LanGameOptionsMenu.wnd:ComboBoxTeam%d", i);
		comboBoxTeamID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		comboBoxTeam[i] = TheWindowManager->winGetWindowFromId( parentLanGameOptions, comboBoxTeamID[i] );
		DEBUG_ASSERTCRASH(comboBoxTeam[i], ("Could not find the comboBoxTeam[%d]",i ));
		if (shown)
			PopulateTeamComboBox(i, comboBoxTeam, TheLAN->GetMyGame());

		if (i >= MAX_SLOTS)
			continue;		// a computer has nothing to accept
		tmpString.clear();
		tmpString.format("LanGameOptionsMenu.wnd:ButtonAccept%d", i); 
		buttonAcceptID[i] = TheNameKeyGenerator->nameToKey( tmpString );
		buttonAccept[i] = TheWindowManager->winGetWindowFromId( parentLanGameOptions, buttonAcceptID[i] );
		DEBUG_ASSERTCRASH(buttonAccept[i], ("Could not find the buttonAccept[%d]",i ));
		//Added by Saad for the tooltips on the MultiPlayer icons
		buttonAccept[i]->winSetTooltipFunc(gameAcceptTooltip);
//		
//		tmpString.format("LanGameOptionsMenu.wnd:ButtonStartPosition%d", i);
//		buttonStartPositionID[i] = TheNameKeyGenerator->nameToKey( tmpString );
//		buttonStartPosition[i] = TheWindowManager->winGetWindowFromId( parentLanGameOptions, buttonStartPositionID[i] );
//		DEBUG_ASSERTCRASH(buttonStartPosition[i], ("Could not find the ButtonStartPosition[%d]",i ));

		if(i !=0 && buttonAccept[i])
			buttonAccept[i]->winHide(TRUE);
	}
	if( buttonAccept[0] )
		GadgetButtonSetEnabledColor(buttonAccept[0], acceptTrueColor );

	InitAIPersonaComboBoxes( parentLanGameOptions, "LanGameOptionsMenu.wnd", comboBoxAIPersona, comboBoxAIPersonaID, s_seatWindows );
	InitHandicapComboBoxes( parentLanGameOptions, "LanGameOptionsMenu.wnd", comboBoxHandicap, comboBoxHandicapID, s_seatWindows );
	InitLobbySeatVisuals( parentLanGameOptions, "LanGameOptionsMenu.wnd" );
	// (G560) after the faction picker has taken the army boxes' clicks: the grid's wheel goes in front of it
	SeatGridBoxes boxes = { s_seatWindows, comboBoxPlayer, comboBoxColor, comboBoxPlayerTemplate, comboBoxTeam, comboBoxAIPersona, comboBoxHandicap };
	SeatGrid_open( theLanSeats, boxes );
	SeatGrid_forgetBlanks();

	// the settings page and the chat log share one rectangle; this opens on the chat log
	InitLobbyTabs( parentLanGameOptions, "LanGameOptionsMenu.wnd", "TabChat", "ListboxChatWindowLanGame" );
}

void DeinitLanGameGadgets( void )
{
	SeatGrid_close( FALSE );
	ShutdownLobbyTabs();
	ShutdownLobbySeatVisuals();
	parentLanGameOptions = NULL;
	buttonEmote = NULL;
	buttonSelectMap = NULL;
	buttonStart = NULL;
	buttonBack = NULL;
	listboxChatWindowLanGame = NULL;
	textEntryChat = NULL;
	textEntryMapDisplay = NULL;
  comboBoxSuperweapons = NULL;
  comboBoxStartingCash = NULL;
  comboBoxPeaceTime = NULL;
  checkBoxUnitLimit = NULL;
  checkBoxProRules = NULL;
  checkBoxTurbo = NULL;
  comboBoxIncomeSharing = NULL;
  comboBoxTechRespawn = NULL;
  comboBoxSupplyPileLimit = NULL;
	windowMap = NULL;
	s_seatWindows = s_spotWindows = s_listsForSeats = 0;
	for (Int i = 0; i < MAX_GAME_SLOTS; i++)
	{
		comboBoxPlayer[i] = NULL;
		comboBoxColor[i] = NULL;
		comboBoxPlayerTemplate[i] = NULL;
		comboBoxTeam[i] = NULL;
		comboBoxAIPersona[i] = NULL;
		comboBoxHandicap[i] = NULL;
		buttonAccept[i] = NULL;
//		buttonStartPosition[i] = NULL;
		buttonMapStartPosition[i] = NULL;
	}
}

//-------------------------------------------------------------------------------------------------
/** Initialize the Lan Game Options Menu */
//-------------------------------------------------------------------------------------------------
void LanGameOptionsMenuInit( WindowLayout *layout, void *userData )
{
	if (TheLAN->GetMyGame() && TheLAN->GetMyGame()->isGameInProgress())
	{
		// If we init while the game is in progress, we are really returning to the menu
		// after the game.  So, we pop the menu and go back to the lobby.  Whee!
		DEBUG_LOG(("Popping to lobby after a game!\n"));
		TheShell->popImmediate();
		return;
	}
	s_isIniting = TRUE;

	LANbuttonPushed = false;
	LANisShuttingDown = false;

	//initialize the gadgets
	EnableSlotListUpdates(FALSE);
	InitLanGameGadgets();
	EnableSlotListUpdates(TRUE);
	Int start = 0;

	// Make sure the text fields are clear
	GadgetListBoxReset( listboxChatWindowLanGame );
	GadgetTextEntrySetText(textEntryChat, UnicodeString::TheEmptyString);	

	//The dialog needs to react differently depending on whether it's the host or not.
	TheMapCache->updateCache();
	if (TheLAN->AmIHost())
	{
		// read in some prefs
		LANGameInfo *game = TheLAN->GetMyGame();
		LANGameSlot *slot = game->getLANSlot(0);
		LANPreferences pref;
		slot->setColor( pref.getPreferredColor() );
		slot->setPlayerTemplate( pref.getPreferredFaction() );
		slot->setNATBehavior(FirewallHelperClass::FIREWALL_TYPE_SIMPLE);
		game->setMap( pref.getPreferredMap() );
    game->setStartingCash( pref.getStartingCash() );
    game->setSuperweaponRestriction( pref.getSuperweaponRestriction() );
    game->setUnitLimit( pref.getInt( "UnitLimit", 0 ) != 0 );
    game->setProRules( pref.getInt( "ProRules", 1 ) != 0 );
    game->setIncomeSharing( pref.getInt( "IncomeSharing", INCOME_SHARING_OFF ) );
    game->setTechRespawn( pref.getInt( "TechRespawn", 0 ) );
    game->setSupplyPileLimit( pref.getInt( "SupplyPileLimit", 0 ) );
    game->setTurbo( pref.getInt( "TurboMode", 0 ) != 0 );
		AsciiString lowerMap = pref.getPreferredMap();
		lowerMap.toLower();
		std::map<AsciiString, MapMetaData>::iterator it = TheMapCache->find(lowerMap);
		if (it != TheMapCache->end())
		{
			TheLAN->GetMyGame()->getSlot(0)->setMapAvailability(true);
			TheLAN->GetMyGame()->setMapCRC( it->second.m_CRC );
			TheLAN->GetMyGame()->setMapSize( it->second.m_filesize );

			TheLAN->GetMyGame()->adjustSlotsForMap(); // BGC- adjust the slots for the selected map.
		}

		//GadgetTextEntrySetText(comboBoxPlayer[0], TheLAN->GetMyName());
		lanUpdateSlotList();
		updateGameOptions();
		start = 1; // leave my combo boxes usable
	}
	else
	{

		//DEBUG_LOG(("LanGameOptionsMenuInit(): map is %s\n", TheLAN->GetMyGame()->getMap().str()));
		buttonStart->winSetText(TheGameText->fetch("GUI:Accept"));
		buttonSelectMap->winEnable( FALSE );
    comboBoxStartingCash->winEnable( FALSE );      // Can look but only host can touch
    // the superweapon box is left to UpdateSuperweaponComboBox, for the same reason as peace time
    // the peace time box is left to UpdatePeaceTimeComboBox: being a client is only one of the two
    // reasons it can be dead, and one place deciding beats two disagreeing
		TheLAN->GetMyGame()->setMapCRC( TheLAN->GetMyGame()->getMapCRC() );		// force a recheck
		TheLAN->GetMyGame()->setMapSize( TheLAN->GetMyGame()->getMapSize() ); // of if we have the map
		TheLAN->RequestHasMap();
		lanUpdateSlotList();
		updateGameOptions();
	}
	for (Int i = start; i < s_seatWindows; ++i)
	{
		//I'm a client, disable the controls I can't touch.
		if (!TheLAN->AmIHost())
			comboBoxPlayer[i]->winEnable(FALSE);

		comboBoxColor[i]->winEnable(FALSE);
		comboBoxPlayerTemplate[i]->winEnable(FALSE);
		comboBoxTeam[i]->winEnable(FALSE);
//		buttonStartPosition[i]->winEnable(FALSE);
	}

//	for (i = 0; i < MAX_SLOTS; ++i)
//	{
//		if (buttonStartPosition[i])
//			buttonStartPosition[i]->winHide(TRUE); // not picking start spots this way any more
//	}
//
	// Show the Menu
	layout->hide( FALSE );
	
	// Set Keyboard to Main Parent
	TheWindowManager->winSetFocus( parentLanGameOptions );

	s_isIniting = FALSE;

	if (TheLAN->AmIHost())
	{
		TheLAN->RequestGameOptions(GenerateGameOptionsString(),true);
		TheLAN->RequestGameAnnounce();
	}
	lanUpdateSlotList();
	LanPositionStartSpots();
	TheTransitionHandler->setGroup("LanGameOptionsFade");

	// animate controls
	//TheShell->registerWithAnimateManager(buttonBack, WIN_ANIMATION_SLIDE_RIGHT, TRUE, 1);
	
}// void LanGameOptionsMenuInit( WindowLayout *layout, void *userData )

//-------------------------------------------------------------------------------------------------
/** Update options on screen */
//-------------------------------------------------------------------------------------------------
void updateGameOptions( void )
{
	LANGameInfo *theGame = TheLAN->GetMyGame();
	UnicodeString mapDisplayName;
	if (theGame && AreSlotListUpdatesEnabled())
	{
		const GameSlot *localSlot = theGame->getConstSlot(theGame->getLocalSlotNum());
		const MapMetaData *mapData = TheMapCache->findMap( TheLAN->GetMyGame()->getMap() );
		if (mapData && localSlot && localSlot->hasMap())
		{
			mapDisplayName.format(u"%ls", mapData->m_displayName.str());
		}
		else
		{
			AsciiString s = TheLAN->GetMyGame()->getMap();
			if (s.reverseFind('\\'))
			{
				s = s.reverseFind('\\') + 1;
			}
			mapDisplayName.format(u"%hs", s.str());
		}
		UnicodeString old = GadgetStaticTextGetText(textEntryMapDisplay);
		if(old.compare(mapDisplayName) != 0)
			LanPositionStartSpots();
		GadgetStaticTextSetText(textEntryMapDisplay, mapDisplayName);

		if (comboBoxSuperweapons)
			UpdateSuperweaponComboBox( comboBoxSuperweapons, theGame, TheLAN->AmIHost() );
		Int itemCount = GadgetComboBoxGetLength(comboBoxStartingCash);
    Int index;
    for ( index = 0; index < itemCount; index++ )
    {
      Int value  = (Int)(intptr_t)GadgetComboBoxGetItemData(comboBoxStartingCash, index);
      if ( value == theGame->getStartingCash().countMoney() )
      {
        GadgetComboBoxSetSelectedPos(comboBoxStartingCash, index, TRUE);
        break;
      }
    }

    // the preferences set the cash after the box was filled, so an amount the list does not carry
    // (StartingCash in the player's INI) was in force but never shown
    if ( index == itemCount )
      PopulateStartingCashComboBox( comboBoxStartingCash, theGame );

		if (comboBoxPeaceTime)
			UpdatePeaceTimeComboBox( comboBoxPeaceTime, theGame, TheLAN->AmIHost() );
		if (checkBoxUnitLimit)
			UpdateUnitLimitCheckBox( checkBoxUnitLimit, theGame, TheLAN->AmIHost() );
		if (checkBoxProRules)
			UpdateProRulesCheckBox( checkBoxProRules, theGame, TheLAN->AmIHost() );
		if (checkBoxTurbo)
			updateTurboCheckBox( theGame, TheLAN->AmIHost() );
		if (comboBoxIncomeSharing)
			UpdateIncomeSharingComboBox( comboBoxIncomeSharing, theGame, TheLAN->AmIHost() );
		if (comboBoxTechRespawn)
			UpdateTechRespawnComboBox( comboBoxTechRespawn, theGame, TheLAN->AmIHost() );
		if (comboBoxSupplyPileLimit)
			UpdateSupplyPileLimitComboBox( comboBoxSupplyPileLimit, theGame, TheLAN->AmIHost() );
	}
}



//-------------------------------------------------------------------------------------------------
/** This is called when a shutdown is complete for this menu */
//-------------------------------------------------------------------------------------------------
static void shutdownComplete( WindowLayout *layout )
{
	DeinitLanGameGadgets();
	textEntryMapDisplay = NULL;
	LANisShuttingDown = false;

	// hide the layout
	layout->hide( TRUE );

	// our shutdown is complete
	TheShell->shutdownComplete( layout, (LANnextScreen != NULL) );

	if (LANnextScreen != NULL)
	{
		TheShell->push(LANnextScreen);
	}

	LANnextScreen = NULL;

}  // end if

//-------------------------------------------------------------------------------------------------
/** Lan Game Options menu shutdown method */
//-------------------------------------------------------------------------------------------------
void LanGameOptionsMenuShutdown( WindowLayout *layout, void *userData )
{
	TheMouse->setCursor(Mouse::ARROW);
	TheMouse->setMouseText(UnicodeString::TheEmptyString,NULL,NULL);
	EnableSlotListUpdates(FALSE);
	SeatGrid_close( *(Bool *)userData );		// (G560) a match's start only hides these windows: they go back where the layout put them
	LANisShuttingDown = true;

	// if we are shutting down for an immediate pop, skip the animations
	Bool popImmediate = *(Bool *)userData;
	if( popImmediate )
	{

		shutdownComplete( layout );
		return;

	}  //end if

	TheShell->reverseAnimatewindow();
	TheTransitionHandler->reverse("LanGameOptionsFade");
	if (TheLAN)
		TheLAN->ResetGameStartTimer();

	/*
	// hide menu
	layout->hide( TRUE );

	// Reset the LAN singleton
//	TheLAN->reset();

	// our shutdown is complete
	TheShell->shutdownComplete( layout );
	*/
}  // void LanGameOptionsMenuShutdown( WindowLayout *layout, void *userData )

//-------------------------------------------------------------------------------------------------
/** Lan Game Options menu update method */
//-------------------------------------------------------------------------------------------------
void LanGameOptionsMenuUpdate( WindowLayout * layout, void *userData)
{
	if(LANisShuttingDown && TheShell->isAnimFinished() && TheTransitionHandler->isFinished())
		shutdownComplete(layout);
	// hideShell leaves this layout on the stack with its gadgets gone, and the shell goes on updating it
	// under the match it launched until showShell runs its init again.  There is no room to fit a map to.
	else if (parentLanGameOptions && !LANisShuttingDown && TheLAN->AmIHost() && FitRandomMapToRoom(TheLAN->GetMyGame()))
		PostToLanGameOptions(SEND_GAME_OPTS);
	else if (parentLanGameOptions && !LANisShuttingDown && !s_isIniting)
		SeatGrid_update();		// (G560)
	//TheLAN->update(); // this is handled in the lobby
}// void LanGameOptionsMenuUpdate( WindowLayout * layout, void *userData)

//-------------------------------------------------------------------------------------------------
/** Lan Game Options menu input callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType LanGameOptionsMenuInput( GameWindow *window, UnsignedInt msg,
																			 WindowMsgData mData1, WindowMsgData mData2 )
{
	switch( msg ) 
	{

		// --------------------------------------------------------------------------------------------
		case GWM_CHAR:
		{
			UnsignedByte key = mData1;
			UnsignedByte state = mData2;
			if (LANbuttonPushed)
				break;

			switch( key )
			{
				// ----------------------------------------------------------------------------------------
				case KEY_ESC:
				{
					//
					// send a simulated selected event to the parent window of the
					// back/exit button
					//
					if( BitTest( state, KEY_STATE_UP ) )
					{
						TheWindowManager->winSendSystemMsg( window, GBM_SELECTED, 
																							(WindowMsgData)buttonBack, buttonBackID );
					}  // end if
					// don't let key fall through anywhere else
					return MSG_HANDLED;
				}  // end escape
			}  // end switch( key )
		}  // end char
		break;

		// (G560) the wheel over the seats scrolls them when they do not all fit
		case GWM_WHEEL_UP:
		case GWM_WHEEL_DOWN:
			if ( SeatGrid_wheel( msg, mData1 ) )
				return MSG_HANDLED;
			break;
	}  // end switch( msg )
	return MSG_IGNORED;
}//WindowMsgHandledType LanGameOptionsMenuInput( GameWindow *window, UnsignedInt msg,


//-------------------------------------------------------------------------------------------------
/** Lan Game Options menu window system callback */
//-------------------------------------------------------------------------------------------------
WindowMsgHandledType LanGameOptionsMenuSystem( GameWindow *window, UnsignedInt msg, 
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
				if (LANbuttonPushed || s_makingLists)
					break;
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();
				LANGameInfo *myGame = TheLAN->GetMyGame();
				if (myGame == NULL)
					break;

        if ( SeatGrid_boxPicked( controlID ) )
        {
          // (G560) Fill all seats, Columns, Mode or Computers: sent and shown already (lanSeatsChanged)
        }
        else if ( controlID == comboBoxStartingCashID )
        {
          handleStartingCashSelection();
        }
        else if ( controlID == comboBoxPeaceTimeID )
        {
          handlePeaceTimeSelection();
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
        else if ( HandleAIPersonaSelection( myGame, comboBoxAIPersona, comboBoxAIPersonaID, (NameKeyType)controlID ) )
        {
          if (!s_isIniting)
          {
            myGame->resetAccepted();
            TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
            lanUpdateSlotList();
          }
        }
        else if ( Int handicap = HandleHandicapSelection( myGame, comboBoxHandicap, comboBoxHandicapID, (NameKeyType)controlID ) )
        {
          handleHandicapSelection( handicap );
        }
        else
        {
				  for (Int i = 0; i < min( s_seatWindows, myGame->getSlotCount() ); i++)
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
					  else if( controlID == comboBoxPlayerID[i] && myGame->amIHost() )
					  {
						  // We don't have anything that'll happen if we click on ourselves
						  if(i == myGame->getLocalSlotNum())
						   break;
						  // Get
						  Int pos = -1;
						  GadgetComboBoxGetSelectedPos(comboBoxPlayer[i], &pos);
						  SlotState pickedState = (pos >= 0) ? (SlotState)(Int)(intptr_t)GadgetComboBoxGetItemData(comboBoxPlayer[i], pos) : SLOT_OPEN;
						  if( pos >= 0 )
						  {
							  if( myGame->getLANSlot(i)->getState() == SLOT_PLAYER )
							  {
								  UnicodeString name = myGame->getPlayerName(i);
								  myGame->getLANSlot(i)->setState(pickedState);
								  myGame->resetAccepted();
								  TheLAN->OnPlayerLeave(name);
							  }
							  else if( myGame->getLANSlot(i)->getState() != pickedState )
							  {
								  Bool wasAI = (myGame->getLANSlot(i)->isAI());
								  myGame->getLANSlot(i)->setState(pickedState);
								  Bool isAI = (myGame->getLANSlot(i)->isAI());
								  if (wasAI || isAI)
									  myGame->resetAccepted();
								  if (!s_isIniting)
								  {
									  TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
									  lanUpdateSlotList();
								  }
							  }
						  }
              break;
            }
          }
				}
        break;
			}// case GCM_SELECTED:
		//-------------------------------------------------------------------------------------------------
		case GBM_SELECTED:
			{
				if (LANbuttonPushed)
					break;
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();

				if ( controlID == checkBoxUnitLimitID )
				{
					handleUnitLimitSelection();
					break;
				}

				if ( controlID == checkBoxProRulesID )
				{
					handleProRulesSelection();
					break;
				}

				if ( controlID == checkBoxTurboID )
				{
					handleTurboSelection();
					break;
				}

				if ( LobbyTabClicked( (NameKeyType)controlID ) )
					break;

				if ( SeatGrid_buttonPressed( controlID ) )
					break;		// (G560) Fill in the blanks

				if ( controlID == buttonBackID )
				{
					if( mapSelectLayout )
						{
							mapSelectLayout->destroyWindows();
							mapSelectLayout->deleteInstance();
							mapSelectLayout = NULL;
						}
					TheLAN->RequestGameLeave();
					//TheShell->pop();

				} //if ( controlID == buttonBack )				
				else if ( controlID == buttonEmoteID )
				{
					// read the user's input
					txtInput.set(GadgetTextEntryGetText( textEntryChat ));
					// Clear the text entry line
					GadgetTextEntrySetText(textEntryChat, UnicodeString::TheEmptyString);
					// Clean up the text (remove leading/trailing chars, etc)
					txtInput.trim();
					// Echo the user's input to the chat window
					if (!txtInput.isEmpty())
						TheLAN->RequestChat(txtInput, LANAPIInterface::LANCHAT_EMOTE);
				} //if ( controlID == buttonEmote )
				else if ( controlID == buttonSelectMapID )
				{
					//buttonBack->winEnable( false );
				
					mapSelectLayout = TheWindowManager->winCreateLayout( AsciiString( "Menus/LanMapSelectMenu.wnd" ) );
					mapSelectLayout->runInit();
					mapSelectLayout->hide( FALSE );
					mapSelectLayout->bringForward();

				}
				else if ( controlID == buttonStartID )
				{
					if (TheLAN->AmIHost())
					{
						StartPressed();
						//TheLAN->RequestGameStart();
					}
					else
					{
						//I'm the Client... send an accept message to the host.
						TheLAN->RequestAccept();

						// Disable the accept button
						EnableAcceptControls(TRUE, TheLAN->GetMyGame(), comboBoxPlayer, comboBoxColor, comboBoxPlayerTemplate,
							comboBoxTeam, buttonAccept, buttonStart, buttonMapStartPosition);
						
					}
				}
				else
				{
					for (Int i = 0; i < s_spotWindows; i++)
					{
						if (controlID == buttonMapStartPositionID[i])
						{
							LANGameInfo *game = TheLAN->GetMyGame();
							Int playerIdxInPos = -1;
							for (Int j=0; j<game->getSlotCount(); ++j)
							{
								LANGameSlot *slot = game->getLANSlot(j);
								if (slot && slot->getStartPos() == i)
								{
									playerIdxInPos = j;
									break;
								}
							}
							if (playerIdxInPos >= 0)
							{
								LANGameSlot *slot = game->getLANSlot(playerIdxInPos);
								if (playerIdxInPos == game->getLocalSlotNum() || (game->amIHost() && slot && slot->isAI()))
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
									nextPlayer = getFirstSelectablePlayer(game);
								handleStartPositionSelection(nextPlayer, i);
							}
						}
					}
				}

				break;
			}// case GBM_SELECTED:
		//-------------------------------------------------------------------------------------------------
		case GBM_SELECTED_RIGHT:
		{
			if (LANbuttonPushed)
				break;

			GameWindow *control = (GameWindow *)mData1;
			Int controlID = control->winGetWindowId();
			for (Int i = 0; i < s_spotWindows; i++)
			{
				if (controlID == buttonMapStartPositionID[i])
				{
					LANGameInfo *game = TheLAN->GetMyGame();
					Int playerIdxInPos = -1;
					for (Int j=0; j<game->getSlotCount(); ++j)
					{
						LANGameSlot *slot = game->getLANSlot(j);
						if (slot && slot->getStartPos() == i)
						{
							playerIdxInPos = j;
							break;
						}
					}
					if (playerIdxInPos >= 0)
					{
						LANGameSlot *slot = game->getLANSlot(playerIdxInPos);
						if (playerIdxInPos == game->getLocalSlotNum() || (game->amIHost() && slot && slot->isAI()))
						{
							// it's one of my type.  Remove it.
							handleStartPositionSelection(playerIdxInPos, -1);
						}
					}
				}
			}					
			break;
		}
		//-------------------------------------------------------------------------------------------------
		case GEM_EDIT_DONE:
			{
				if (LANbuttonPushed)
					break;
				GameWindow *control = (GameWindow *)mData1;
				Int controlID = control->winGetWindowId();

				// Take the user's input and echo it into the chat window as well as
				// send it to the other clients on the lan
				if ( controlID == textEntryChatID )
				{
					
					// read the user's input
					txtInput.set(GadgetTextEntryGetText( textEntryChat ));
					// Clear the text entry line
					GadgetTextEntrySetText(textEntryChat, UnicodeString::TheEmptyString);
					// Clean up the text (remove leading/trailing chars, etc)
					txtInput.trim();
					// Echo the user's input to the chat window
					if (!txtInput.isEmpty())
						TheLAN->RequestChat(txtInput, LANAPIInterface::LANCHAT_NORMAL);

				}// if ( controlID == textEntryChatID )
				break;
			}
		//-------------------------------------------------------------------------------------------------
		default:
			return MSG_IGNORED;
	}//Switch
	return MSG_HANDLED;
}//WindowMsgHandledType LanGameOptionsMenuSystem( GameWindow *window, UnsignedInt msg, 

//-------------------------------------------------------------------------------------------------
/** Utility FUnction used as a bridge from other windows to this one */
//-------------------------------------------------------------------------------------------------
void PostToLanGameOptions( PostToLanGameType post )
{
	if (post >= POST_TO_LAN_GAME_TYPE_COUNT)
		return;
	LanPositionStartSpots();
	switch (post)
	{
			//-------------------------------------------------------------------------------------------------
		case SEND_GAME_OPTS:
		{
			LANGameInfo *game = TheLAN->GetMyGame();
			game->resetAccepted();			
			updateGameOptions();		
			lanUpdateSlotList();
			
			//buttonBack->winEnable( true );
			
			for(Int i = 0; i < game->getSlotCount(); ++i)
			{
				game->getSlot(i)->setStartPos(-1);
			}

			TheLAN->RequestGameOptions(GenerateGameOptionsString(), true);
			break;
		}		//-------------------------------------------------------------------------------------------------
		case MAP_BACK:
		{
				//buttonBack->winEnable( true );
		}
		default:
			return;
	}
}

//-------------------------------------------------------------------------------------------------
/** (G486) The LAN room's test on two PCs, with nobody in front of either: -lantest host on the one, -lantest <its address> on the other, or
	* (G550) -lantest find, which joins the first game its lobby lists.  It
	* does what two people would do: opens a game, picks the map and the computers; joins by the address and accepts; starts.  All of it goes
	* the lobby's own way - the join with its checks of program and data, the options string, who has the map, the countdown - and the match
	* then ends as a -netgame's does (GameEngine.cpp, updateHeadlessRun).  "LAN TEST" lines in the log say how far it got.  Nothing of it
	* runs without the switch. */
//-------------------------------------------------------------------------------------------------
extern AsciiString GameEngine_findTestMap( void );		// GameEngine.cpp

static void lanTestOver( const char *why )
{
	DEBUG_LOG(( "LAN TEST: over: %s\n", why ));
	TheGameEngine->setQuitting( TRUE );
}

/// (G560) what the room shows of its seats: how many, in how many columns and rows, and who sits in them
static void lanTestLogSeats( const char *what )
{
	LANGameInfo *game = TheLAN->GetMyGame();
	const SeatGridView view = SeatGrid_view();
	Int people = 0, computers = 0, open = 0, closed = 0;
	for (Int i = 0; i < game->getSlotCount(); ++i)
	{
		const LANGameSlot *slot = game->getConstLANSlot( i );
		if (slot->isHuman())
			++people;
		else if (slot->isAI())
			++computers;
		else if (slot->isOpen())
			++open;
		else
			++closed;
	}
	DEBUG_LOG(( "LAN TEST: seats %s: %d shown of %d in the game and %d in the layout, columns %d, rows %d (%d in view), first row %d of %d; "
		"%d people, %d computers, %d open, %d closed; options %d letters\n", what, view.shown, game->getSlotCount(), s_seatWindows, view.columns,
		view.rows, view.rowsInView, view.firstRow, view.lastFirstRow, people, computers, open, closed, GameInfoToAsciiString( game ).getLength() ));
}

/// (G560) one notch of the mouse wheel over the first card in view, sent to its window as the mouse sends it
static void lanTestWheel( Int notches )
{
	const SeatGridView view = SeatGrid_view();
	const UnsignedInt msg = notches > 0 ? GWM_WHEEL_DOWN : GWM_WHEEL_UP;
	Int taken = 0;
	for (Int n = 0; n < abs( notches ); ++n)
	{
		GameWindow *card = SeatGrid_card( SeatGrid_view().firstRow * view.columns );
		Int x = 0, y = 0;
		if (card == NULL)
			break;
		card->winGetScreenPosition( &x, &y );
		if (TheWindowManager->winSendInputMsg( card, msg, (WindowMsgData)SHORTTOLONG( x + 4, y + 4 ), 0 ) == MSG_HANDLED)
			++taken;
	}
	DEBUG_LOG(( "LAN TEST: the wheel %d notches %s: %d taken, first row %d before and %d after\n", abs( notches ), notches > 0 ? "down" : "up",
		taken, view.firstRow, SeatGrid_view().firstRow ));
}

/// (G560) more computers than the network's eight seats hold: they get their seats from the box "Fill all seats", as the host picks it there
static void lanTestFill( LANGameInfo *game )
{
	SeatGrid_pick( SEATBOX_FILL, TheGlobalData->m_autoSkirmishAIState );
	Int computers = 0, over = 0;
	for (Int i = 0; i < game->getSlotCount(); ++i)
		if (game->getLANSlot( i )->isAI() && ++computers > TheGlobalData->m_netGameAISlots)
		{
			game->getLANSlot( i )->setState( SLOT_CLOSED );		// -netai asks for fewer than the map holds
			++over;
		}
	if (over > 0)
		lanSeatsChanged();
}

/// the host's part, once a second while the room is up
static void lanTestHost( LANGameInfo *game, UnsignedInt now )
{
	enum { GUEST_SEAT = 1, REFUSED_FOR_MS = 5000, START_AGAIN_MS = 20000 };
	static Bool s_roomSet = FALSE;
	static UnsignedInt s_startedAt = 0, s_refusedAt = 0;
	const Bool fill = TheGlobalData->m_netGameAISlots > MAX_SLOTS - 2;		// (G560) with the box, once the guest sits in his seat
	if (!s_roomSet)
	{
		s_roomSet = TRUE;
		const AsciiString map = GameEngine_findTestMap();
		const MapMetaData *md = map.isEmpty() ? NULL : TheMapCache->findMap( map );
		if (md == NULL)
		{
			lanTestOver( "the host does not have the map -map names" );
			return;
		}
		// as the map list does it (LanMapSelectMenu.cpp), then the seats: the guest's open, the computers behind it, the rest closed
		game->setMap( map );
		game->getSlot( 0 )->setMapAvailability( TRUE );
		game->setMapCRC( md->m_CRC );
		game->setMapSize( md->m_filesize );
		game->resetStartSpots();
		game->adjustSlotsForMap();
		game->setTurbo( TheGlobalData->m_turboMatch );
		if (TheGlobalData->m_fixedSeed >= 0)
			game->setSeed( TheGlobalData->m_fixedSeed );
		for (Int i = GUEST_SEAT; i < game->getSlotCount(); ++i)
			game->getSlot( i )->setState( i == GUEST_SEAT ? SLOT_OPEN
				: !fill && i <= GUEST_SEAT + TheGlobalData->m_netGameAISlots ? (SlotState)TheGlobalData->m_autoSkirmishAIState : SLOT_CLOSED );
		PostToLanGameOptions( SEND_GAME_OPTS );
		DEBUG_LOG(( "LAN TEST: the room is open, map '%s' (%8.8X, %u bytes, %s), %d computers; waiting for a guest\n", map.str(), md->m_CRC,
			md->m_filesize, GameSendsItsMap( game ) ? "sent to who lacks it" : "not sent", TheGlobalData->m_netGameAISlots ));
		return;
	}
	const LANGameSlot *guest = game->getConstLANSlot( GUEST_SEAT );
	if (!guest->isHuman() || (s_startedAt != 0 && now - s_startedAt < START_AGAIN_MS))
		return;
	if (!guest->hasMap() && !GameSendsItsMap( game ))
	{
		// the room has to say so, and Start has to be refused
		if (s_refusedAt == 0)
		{
			DEBUG_LOG(( "LAN TEST: the guest does not have this map, or another version of it; Start pressed all the same\n" ));
			StartPressed();
			s_refusedAt = now;
		}
		else if (now - s_refusedAt > REFUSED_FOR_MS)
			lanTestOver( "Start was refused, the guest needs the map's folder" );
		return;
	}
	// (G560) the seats filled, a picture at the top, down to the end with the wheel and the bar, a picture there, and up again: a step a second
	static Int s_seatStep = 0;
	if (fill && s_seatStep <= 6)
	{
		switch (s_seatStep++)
		{
			case 0:	lanTestLogSeats( "before the box fills them" ); lanTestFill( game ); break;
			case 2:	lanTestLogSeats( "filled, at the top" ); TheDisplay->takeScreenShot(); break;
			case 3:	lanTestWheel( 3 ); SeatGrid_scrollTo( SeatGrid_view().lastFirstRow ); break;
			case 5:	lanTestLogSeats( "scrolled to the end" ); TheDisplay->takeScreenShot(); break;
			case 6:	lanTestWheel( -3 ); SeatGrid_scrollTo( 0 ); lanTestLogSeats( "at the top again" ); break;
			default:	break;		// a second for the picture, and for the guest to accept again
		}
		return;
	}
	if (guest->isAccepted())
	{
		DEBUG_LOG(( "LAN TEST: '%s' is in and has accepted; Start pressed\n", WideCharAsUtf8( guest->getName().str() ).str() ));
		DEBUG_LOG(( "LAN TEST: options %s\n", GameInfoToAsciiString( game ).str() ));
		TheDisplay->takeScreenShot();		// the room with everybody in it
		s_startedAt = now;
		StartPressed();
	}
}

void LanRoomTest_update( void )
{
	const AsciiString &who = TheGlobalData->m_lanTest;
	if (who.isEmpty() || TheLAN == NULL || TheShell == NULL || TheGameEngine->getQuitting())
		return;
	static Bool s_playing = FALSE;
	if (TheGameLogic->isInGame() && !TheGameLogic->isInShellGame())
	{
		s_playing = TRUE;
		return;
	}
	if (s_playing)
	{
		extern UnsignedInt ScoreScreenTest_second( void );		// (G541) "900060:S" goes on behind the match and closes the program itself
		if (ScoreScreenTest_second() == 0)
			lanTestOver( "the match ended before -maxframes (a word on why stands above)" );
		return;
	}
	enum { STEP_MS = 1000, KNOCK_MS = 8000, GIVE_UP_MS = 180000 };
	static UnsignedInt s_began = 0, s_last = 0, s_knocked = 0;
	const UnsignedInt now = Clock_Milliseconds();
	if (s_began == 0)
		s_began = now;
	if (now - s_last < STEP_MS || !TheShell->isAnimFinished())
		return;
	s_last = now;
	if (now - s_began > GIVE_UP_MS)
	{
		lanTestOver( "nothing came of it in three minutes" );
		return;
	}

	const Bool host = who.compareNoCase( "host" ) == 0;
	LANGameInfo *game = TheLAN->GetMyGame();
	if (game == NULL)
	{
		if (host)
		{
			DEBUG_LOG(( "LAN TEST: Host pressed\n" ));
			TheLAN->RequestGameCreate( UnicodeString( u"" ), FALSE );
		}
		else if (who.compareNoCase( "find" ) == 0)		// (G550) as a player does it who clicks on the game he sees
		{
			LANGameInfo *seen = TheLAN->LookupGameByListOffset( 0 );
			while (seen != NULL && seen->isGameInProgress())
				seen = seen->getNext();
			if (seen == NULL || (s_knocked != 0 && now - s_knocked <= KNOCK_MS))
				return;
			s_knocked = now;
			DEBUG_LOG(( "LAN TEST: sees the game at %d.%d.%d.%d and joins it\n", seen->getIP( 0 ) >> 24, (seen->getIP( 0 ) >> 16) & 0xff,
				(seen->getIP( 0 ) >> 8) & 0xff, seen->getIP( 0 ) & 0xff ));
			TheLAN->RequestGameJoin( seen );
		}
		else if (s_knocked == 0 || now - s_knocked > KNOCK_MS)
		{
			s_knocked = now;
			DEBUG_LOG(( "LAN TEST: asks %s for its game\n", who.str() ));
			TheLAN->RequestGameJoinDirectConnect( ResolveIP( who ) );
		}
		return;
	}
	if (parentLanGameOptions == NULL || s_isIniting || LANisShuttingDown || game->isGameInProgress())
		return;		// the room is still opening, or the match is
	if (host)
	{
		lanTestHost( game, now );
		return;
	}

	// the guest's part
	const LANGameSlot *me = game->getConstLANSlot( game->getLocalSlotNum() );
	static Int s_said = -1;
	const Int state = me == NULL ? 0 : me->isAccepted() ? 3 : ( me->hasMap() || GameSendsItsMap( game ) ) ? 2 : 1;
	if (state != s_said)
	{
		static const char *const SAYS[] = { "has no seat yet", "does not have this map, or another version of it, and it is not sent", "accepts", "has accepted" };
		DEBUG_LOG(( "LAN TEST: the guest %s ('%s')\n", SAYS[ state ], game->getMap().str() ));
		s_said = state;
	}
	// (G560) what a guest sees of a big room, once it is full: two passes after its seats came
	static Int s_fullFor = 0;
	if (game->getSlotCount() > MAX_SLOTS && game->getNumPlayers() > MAX_SLOTS && ++s_fullFor == 2)
	{
		lanTestLogSeats( "as the guest sees them" );
		TheDisplay->takeScreenShot();
	}
	if (state == 2)
		TheLAN->RequestAccept();
}
