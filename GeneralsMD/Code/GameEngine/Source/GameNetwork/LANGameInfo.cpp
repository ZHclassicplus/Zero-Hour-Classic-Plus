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

// FILE: LANGameInfo.cpp //////////////////////////////////////////////////////
// LAN game setup state info
// Author: Matthew D. Campbell, December 2001

#include "PreRTS.h"	// This must go first in EVERY cpp file int the GameEngine
#include "Lib/Clock.h"

#include "Common/GameEngine.h"		// (G526) GameEngine_bigMapPlaysThirtySteps
#include "GameClient/GameInfoWindow.h"
#include "GameClient/MapUtil.h"
#include "GameClient/GameText.h"
#include "GameClient/GadgetListBox.h"
#include "Common/RandomMapGenerator.h"		// (G531) isGeneratedMapPath
#include "GameNetwork/LANGameInfo.h"
#include "GameNetwork/FileTransfer.h"		// (G480) CanMapFolderBeSent
#include "GameNetwork/LANAPICallbacks.h"
#include "Common/MultiplayerSettings.h"
#include "strtok_r.h"
/*
#include "GameNetwork/LAN.h"
#include "GameNetwork/LANGame.h"
#include "GameNetwork/LANPing.h"
#include "GameNetwork/LANusers.h"
#include "GameNetwork/LANmenus.h"
*/

// Singleton ------------------------------------------

LANGameInfo *TheLANGameInfo = NULL;

// LANGameSlot ----------------------------------------

LANGameSlot::LANGameSlot()
{
	m_lastHeard = 0;
}


LANPlayer * LANGameSlot::getUser( void )
{
	if (isHuman())
	{
		m_user.setIP(getIP());
		m_user.setLastHeard(getLastHeard());
		m_user.setName(getName());
		m_user.setNext(NULL);
		return &m_user;
	}
	return NULL;
}

// Various tests
Bool LANGameSlot::isUser( LANPlayer *user )
{
	return (user && m_state == SLOT_PLAYER && user->getIP() == getIP());
}

Bool LANGameSlot::isUser( UnicodeString userName )
{
	return (m_state == SLOT_PLAYER && !userName.compareNoCase(getName()));
}

Bool LANGameSlot::isLocalPlayer( void ) const
{
	return isHuman() && TheLAN && TheLAN->GetLocalIP() == getIP();
}

// LANGameInfo ----------------------------------------

LANGameInfo::LANGameInfo()
{
	//Added By Sadullah Nader
	//Initializtions missing and needed
	m_lastHeard = 0;
	m_next = NULL;
	// A discovered game is addGame'd before the announcement's flag is copied into it
	// (LANAPIhandlers.cpp:121-125), and the lobby list can be drawn in between, so this has to
	// start somewhere.  A LAN game is the answer that costs nothing if it turns out wrong.
	m_isDirectConnect = FALSE;
	//
	for (Int i = 0; i< MAX_SLOTS; ++i)
		setSlotPointer(i, &m_LANSlot[i]);

	setLocalIP(TheLAN->GetLocalIP());
}

/* (G514) A match on a big map: the people sit in the network's eight seats as ever, and the computers take the rest of the map's start spots.
	 Nothing of theirs goes over the wire - every PC plays them itself, from the same seed - so the network's own tables stay at eight. */
void LANGameInfo::openAllSeats( void )
{
	if (getSlotCount() == MAX_GAME_SLOTS)
		return;		// (G531) they are there, and the host may have put computers into them
	setSlotCount( MAX_GAME_SLOTS );
	for (Int i = MAX_SLOTS; i < MAX_GAME_SLOTS; ++i)
	{
		m_LANSlot[i] = LANGameSlot();
		setSlotPointer(i, &m_LANSlot[i]);
	}
	DEBUG_LOG(( "NETWORK ROOM: all %d seats are open to computers\n", getSlotCount() ));
}

/* (G531, 2026-12-24) The room on a small map again.  Who sits in the network's eight seats stays there; a colour or a team that only the
	 bigger room offers goes back to random and to none, and so does a start spot past the eighth. */
void LANGameInfo::closeExtraSeats( void )
{
	if (getSlotCount() <= MAX_SLOTS)
		return;
	for (Int i = MAX_SLOTS; i < getSlotCount(); ++i)
	{
		m_LANSlot[i] = LANGameSlot();
		setSlotPointer(i, NULL);
	}
	setSlotCount( MAX_SLOTS );
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		LANGameSlot &slot = m_LANSlot[i];
		if (slot.getColor() >= TheMultiplayerSettings->getNumRandomColors())
			slot.setColor( -1 );
		if (slot.getTeamNumber() >= MAX_SLOTS / 2)
			slot.setTeamNumber( -1 );
		if (slot.getStartPos() >= MAX_SLOTS)
			slot.setStartPos( -1 );
	}
	DEBUG_LOG(( "NETWORK ROOM: back to the network's %d seats\n", getSlotCount() ));
}

void LANGameInfo::makeSeatsFor( Bool beyondTheNetworks )
{
	if (beyondTheNetworks)
		openAllSeats();
	else
		closeExtraSeats();
}

/* (G531) The seats of the room are the map's.  People sit in the network's eight only, so only those are ever open; behind them a seat is
	 closed or a computer's, and a computer past the new map's last start spot goes. */
void LANGameInfo::adjustSlotsForMap( void )
{
	const MapMetaData *md = TheMapCache->findMap( getMap() );
	if (md == NULL)
		return;
	const Int spots = isGeneratedMapPath( getMap() ) ? (Int)MAX_SLOTS : md->m_numPlayers;		// a generated map follows the room, as in GameInfo's
	makeSeatsFor( spots > MAX_SLOTS );
	Int computersGone = 0;
	for (Int i = MAX_SLOTS; i < getSlotCount(); ++i)
	{
		const Bool computer = m_LANSlot[i].isAI();
		if (computer && i < spots)
			continue;
		if (computer)
			++computersGone;
		m_LANSlot[i] = LANGameSlot();
	}
	GameInfo::adjustSlotsForMap();		// opens a seat as long as the map has room, wherever it lies...
	for (Int i = MAX_SLOTS; i < getSlotCount(); ++i)
		if (!m_LANSlot[i].isAI())
			m_LANSlot[i].setState( SLOT_CLOSED );		// ...and these are not for people
	DEBUG_LOG(( "NETWORK ROOM: '%s' has %d start spots: %d seats, %d players in them, %d computers gone\n",
		getMap().str(), spots, getSlotCount(), getNumPlayers(), computersGone ));
}

/* (G516) Called on every PC as the match starts, from the same options, so every PC comes out with the same seats: the room's rows that nobody has
	 first, then the seats behind them, until each start spot of the map has somebody.  (G523) Open or closed makes no difference: Start closes
	 the host's open rows without a word to the guests, so theirs were still open, and each PC gave the computers other seats. */
void LANGameInfo::fillWithComputers( Int startSpots )
{
	if (getFillWithComputers() == FILL_OFF || startSpots <= MAX_SLOTS)
		return;
	openAllSeats();
	Int taken = 0;
	for (Int i = 0; i < getSlotCount(); ++i)		// (G531) and the computers the host has seated himself, behind the eight too
		if (m_LANSlot[i].isOccupied() && m_LANSlot[i].getPlayerTemplate() != PLAYERTEMPLATE_OBSERVER)
			++taken;
	const SlotState rung = getFillWithComputers() == FILL_EASY ? SLOT_EASY_AI : getFillWithComputers() == FILL_MEDIUM ? SLOT_MED_AI : SLOT_BRUTAL_AI;
	for (Int i = 0; i < getSlotCount() && taken < startSpots; ++i)
	{
		if (m_LANSlot[i].isOccupied())
			continue;
		LANGameSlot computer;
		computer.setState( rung );
		computer.setPlayerTemplate( PLAYERTEMPLATE_RANDOM );
		computer.setColor( -1 );
		computer.setStartPos( -1 );
		computer.setTeamNumber( -1 );
		computer.setMapAvailability( TRUE );
		computer.setAccept();
		m_LANSlot[i] = computer;
		++taken;
	}
}

void LANGameInfo::setSlot( Int slotNum, LANGameSlot slotInfo )
{
	DEBUG_ASSERTCRASH( slotNum >= 0 && slotNum < getSlotCount(), ("LANGameInfo::setSlot - Invalid slot number"));
	if (slotNum < 0 || slotNum >= getSlotCount())
		return;

	m_LANSlot[slotNum] = slotInfo;
	
	if (slotNum == 0)
	{
		m_LANSlot[slotNum].setAccept();
		m_LANSlot[slotNum].setMapAvailability(true);
	}
}

LANGameSlot* LANGameInfo::getLANSlot( Int slotNum )
{
	DEBUG_ASSERTCRASH( slotNum >= 0 && slotNum < getSlotCount(), ("LANGameInfo::getLANSlot - Invalid slot number"));
	if (slotNum < 0 || slotNum >= getSlotCount())
		return NULL;

	return &m_LANSlot[slotNum];
}

const LANGameSlot* LANGameInfo::getConstLANSlot( Int slotNum ) const
{
	DEBUG_ASSERTCRASH( slotNum >= 0 && slotNum < getSlotCount(), ("LANGameInfo::getConstLANSlot - Invalid slot number"));
	if (slotNum < 0 || slotNum >= getSlotCount())
		return NULL;

	return &m_LANSlot[slotNum];
}

Int LANGameInfo::getLocalSlotNum( void ) const
{
	DEBUG_ASSERTCRASH(m_inGame, ("Looking for local game slot while not in game"));
	if (!m_inGame)
		return -1;

	for (Int i=0; i<MAX_SLOTS; ++i)
	{
		const LANGameSlot *slot = getConstLANSlot(i);
		if (slot->isLocalPlayer())
			return i;
	}
	return -1;
}

Int LANGameInfo::getSlotNum( UnicodeString userName )
{
	DEBUG_ASSERTCRASH(m_inGame, ("Looking for game slot while not in game"));
	if (!m_inGame)
		return -1;

	for (Int i=0; i<MAX_SLOTS; ++i)
	{
		LANGameSlot *slot = getLANSlot(i);
		if (slot->isUser( userName ))
			return i;
	}
	return -1;
}

Bool LANGameInfo::amIHost( void )
{
	DEBUG_ASSERTCRASH(m_inGame, ("Looking for game slot while not in game"));
	if (!m_inGame)
		return false;

	return getLANSlot(0)->isLocalPlayer();
}

void LANGameInfo::setMap( AsciiString mapName )
{
	GameInfo::setMap(mapName);

	// (G480) the room hears in the map's contents mask whether a player without the map is sent it
	// (G526) and a big map is never sent: its match goes over to the 30-step program before anything would be
	if (m_inGame && amIHost() && (m_mapMask & MAP_CONTENTS_SENT) != 0
			&& (GameEngine_bigMapPlaysThirtySteps( TheMapCache->findMap( m_mapName ) ) || !CanMapFolderBeSent( m_mapName, m_mapMask )))
		m_mapMask &= ~MAP_CONTENTS_SENT;
}

void LANGameInfo::setSeed( Int seed )
{
	GameInfo::setSeed(seed);
}

void LANGameInfo::resetAccepted( void )
{
	if (TheLAN)
	{
		TheLAN->ResetGameStartTimer();
		if (TheLAN->GetMyGame() == this && TheLAN->AmIHost())
			LANEnableStartButton(true);
	}
	for(int i = 0; i< MAX_SLOTS; i++)
	{
		m_LANSlot[i].unAccept();
	}
}
// Misc game-related functionality --------------------


void LANDisplayGameList( GameWindow *gameListbox, LANGameInfo *gameList )
{
	LANGameInfo *selectedPtr = NULL;
	Int selectedIndex = -1;
	Int indexToSelect = -1;
	if (gameListbox)
	{
		GadgetListBoxGetSelected(gameListbox, &selectedIndex);
		
		if (selectedIndex != -1 )
		{
			selectedPtr = (LANGameInfo *)GadgetListBoxGetItemData(gameListbox, selectedIndex, 0);
		}

		// every game announced or closed rebuilds the list, and the reset threw the player's
		// scroll back to the top while he was reading down it
		const Int topVisible = GadgetListBoxGetTopVisibleEntry(gameListbox);

		GadgetListBoxReset(gameListbox);
		
		while (gameList)
		{
			UnicodeString txtGName;
			txtGName = u"";
			if( gameList->isGameInProgress() )
			{
				txtGName.concat(u"[");
			}
			txtGName.concat(gameList->getPlayerName(0));
			if( gameList->isGameInProgress() )
			{
				txtGName.concat(u"]");
			}
			Int addedIndex = GadgetListBoxAddEntryText(gameListbox, txtGName, (gameList->isGameInProgress())?gameInProgressColor:gameColor, -1, -1);
			GadgetListBoxSetItemData(gameListbox, (void *)gameList, addedIndex, 0 );

			if (selectedPtr == gameList)
				indexToSelect = addedIndex;

			gameList = gameList->getNext();
		}

		if (indexToSelect >= 0)
			GadgetListBoxSetSelected(gameListbox, indexToSelect);
		else
			HideGameInfoWindow(TRUE);

		GadgetListBoxSetTopVisibleEntry(gameListbox, topVisible);
	}
}

AsciiString GenerateGameOptionsString( void )
{
	if(!TheLAN->GetMyGame() || !TheLAN->GetMyGame()->amIHost())
		return AsciiString::TheEmptyString;

	// the engine the seats call for as they stand, in every string the host sends, so the joiners and
	// the replays all hold the one the match starts with (Classic +, 2026-12-18)
	TheLAN->GetMyGame()->setParallelEngine( GameInfo_chooseParallelEngine( TheLAN->GetMyGame() ) );
	TheLAN->GetMyGame()->setRulesGeneration( GameInfo_chooseRulesGeneration() );	// (G85) and today's rules
	return GameInfoToAsciiString(TheLAN->GetMyGame());
}

Bool ParseGameOptionsString(LANGameInfo *game, AsciiString options)
{
	if (!TheLAN || !game)
		return false;

	Int oldLocalSlotNum = (game->isInGame()) ? game->getLocalSlotNum() : -1;
	Bool wasInGame = oldLocalSlotNum >= 0;
//	Int hadMap = wasInGame && game->getSlot(oldLocalSlotNum)->hasMap();
	AsciiString oldMap = game->getMap();
	UnsignedInt oldMapCRC, newMapCRC;
	oldMapCRC = game->getMapCRC();

	std::map<UnicodeString, UnicodeString> oldLogins, oldMachines;
	std::map<UnicodeString, UnicodeString>::iterator mapIt;
	Int i;
	for (i=0; i<MAX_SLOTS; ++i)
	{
		LANGameSlot *slot = game->getLANSlot(i);
		if (slot && slot->isHuman())
		{
			//DEBUG_LOG(("Saving off %ls@%ls for %ls\n", slot->getUser()->getLogin().str(), slot->getUser()->getHost().str(), slot->getName().str()));
			oldLogins[slot->getName()] = slot->getUser()->getLogin();
			oldMachines[slot->getName()] = slot->getUser()->getHost();
		}
	}

	if (ParseAsciiStringToGameInfo(game, options))
	{
		Int newLocalSlotNum = (game->isInGame()) ? game->getLocalSlotNum() : -1;
		Bool isInGame = newLocalSlotNum >= 0;
		if (!TheLAN->AmIHost() && isInGame)
		{
//			Int hasMap = game->getSlot(newLocalSlotNum)->hasMap();
			newMapCRC = game->getMapCRC();
			//DEBUG_LOG(("wasInGame:%d isInGame:%d hadMap:%d hasMap:%d oldMap:%s newMap:%s\n", wasInGame, isInGame, hadMap, hasMap, oldMap.str(), game->getMap().str()));
			if ( (oldMapCRC ^ newMapCRC)/*(hasMap ^ hadMap)*/ || (!wasInGame && isInGame) )
			{
				// it changed.  send it
				TheLAN->RequestHasMap();
				lanUpdateSlotList();
				updateGameOptions();
			}
		}
		// clean up LAN users, etc.
		UnsignedInt now = Clock_Milliseconds();
		for (i=0; i<MAX_SLOTS; ++i)
		{
			LANGameSlot *slot = game->getLANSlot(i);

			if (slot->isHuman())
			{
				slot->setLastHeard(now);
				mapIt = oldLogins.find(slot->getName());
				if (mapIt != oldLogins.end())
					slot->setLogin(mapIt->second);
				mapIt = oldMachines.find(slot->getName());
				if (mapIt != oldMachines.end())
					slot->setHost(mapIt->second);
				//DEBUG_LOG(("Restored %ls@%ls for %ls\n", slot->getUser()->getLogin().str(), slot->getUser()->getHost().str(), slot->getName().str()));
			}
		}

		return true;
	}

	return false;
}

