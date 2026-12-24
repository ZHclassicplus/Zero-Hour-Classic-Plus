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
// Modified for Zero Hour Classic +, December 2026, by Criteria with Claude (AI by Anthropic)

////////////////////////////////////////////////////////////////////////////////
//																																						//
//  (c) 2001-2003 Electronic Arts Inc.																				//
//																																						//
////////////////////////////////////////////////////////////////////////////////

// FILE: GameInfo.h //////////////////////////////////////////////////////
// Generals game setup information
// Author: Matthew D. Campbell, December 2001

#pragma once

#ifndef __GAMEINFO_H__
#define __GAMEINFO_H__

#include "Common/Snapshot.h"
#include "Common/Money.h"
#include "GameNetwork/NetworkDefs.h"
#include "GameNetwork/FirewallHelper.h"
#include <vector>

enum SlotState
{
	SLOT_OPEN,
	SLOT_CLOSED,
	SLOT_EASY_AI,
	SLOT_MED_AI,
	SLOT_BRUTAL_AI,
	SLOT_PLAYER,
	// fork: an opponent seat with nothing behind it - no AI is ever created for it and you take
	// it over in game with Shift-Ctrl-T.  Appended on purpose: the values above are written into
	// save games and replays.
	SLOT_TAKEOVER
};

enum
{
	PLAYERTEMPLATE_RANDOM = -1,
	PLAYERTEMPLATE_OBSERVER = -2,
	PLAYERTEMPLATE_MIN = PLAYERTEMPLATE_OBSERVER
};

// A Random the player narrowed to a pool of factions.  The pool rides in the seat's faction number
// itself, PLAYERTEMPLATE_RANDOM_POOL - mask, so every slot string, LAN or online request, save and
// replay that carries a pick carries the pool too and every machine draws from the same list.  Bit n
// of the mask is the n-th template GetRandomPoolCandidates lists, the store's order, which the INI
// checksum already holds equal across machines.
enum
{
	PLAYERTEMPLATE_RANDOM_POOL = -16,
	RANDOM_POOL_BITS = 30		// ponytail: candidates past the 30th cannot be ticked into a pool; a wider mask needs a field of its own in the slot string
};

inline Bool IsRandomPlayerTemplate( Int pick ) { return pick == PLAYERTEMPLATE_RANDOM || pick < PLAYERTEMPLATE_RANDOM_POOL; }
/// a faction, Random, a Random pool or Observer, whatever the pick came from
Bool IsValidPlayerTemplatePick( Int pick );
/// the pick for a pool; no faction and the default pool are plain Random
Int EncodeRandomPool( UnsignedInt mask );
/// the pool a Random pick draws from; plain Random's is the default one
UnsignedInt DecodeRandomPool( Int pick );
/// the templates a Random may land on, in the store's order: playable, not a locked general
void GetRandomPoolCandidates( std::vector<Int> &candidates );
/// every candidate a template does not mark RandomExcluded
UnsignedInt GetDefaultRandomPool( void );
/// the templates a Random pick draws from in this game; a pool the old-factions rule empties draws as plain Random
void GetRandomDraw( Int pick, Bool oldFactionsOnly, std::vector<Int> &draw );
/// a pick as a preferences file keeps it, a Random pool by its armies' template names: the pool's bits
/// count candidates, and a faction added or dropped since the file was written renumbers them
AsciiString PlayerTemplatePreference( Int pick );
Int PlayerTemplateFromPreference( const AsciiString &text );
/// a pick as the slot string carries it: a Random pool as its mask in hex, the room's budget being one packet (m_lanMaxOptionsLength)
AsciiString PlayerTemplateSlotField( Int pick );
Int PlayerTemplateFromSlotField( const AsciiString &field );

// The lobby's handicap column, in percent of a unit's max health.
enum
{
	HANDICAP_FULL = 100,
	HANDICAP_STEP = 10
};

// The lobby's income sharing: which earnings are split evenly between a player and every ally
// still in the match.  The values travel in the options string and in saves, so only append.
enum IncomeSharing
{
	INCOME_SHARING_OFF,				// the retail game, everybody keeps what he earns
	INCOME_SHARING_TECH,			// captured tech buildings, the oil derricks
	INCOME_SHARING_ALL,				// every steady income: supply runs, hackers, derricks, black markets
	INCOME_SHARING_COUNT
};

/**
  * GameSlot class - maintains information about the contents of a
	* game slot.  This persists throughout the game.
	*/
class GameSlot
{
public:
	GameSlot();
	virtual void reset();

	void setAccept( void ) { m_isAccepted = true; }		///< Accept the current options
	void unAccept( void );														///< Unaccept (options changed, etc)
	Bool isAccepted( void ) const { return m_isAccepted; }	///< Non-human slots are always accepted

	void setMapAvailability( Bool hasMap );						///< Set whether the slot has the map
	Bool hasMap( void ) const { return m_hasMap; }		///< Non-human slots always have the map

	void setState( SlotState state,
		UnicodeString name = UnicodeString::TheEmptyString,
		UnsignedInt IP = 0);														///< Set the slot's state (human, AI, open, etc)
	SlotState getState( void ) const { return m_state; }		///< Get the slot state

	void setColor( Int color ) { m_color = color; }
	Int getColor( void ) const { return m_color; }

	void setStartPos( Int startPos ) { m_startPos = startPos; }
	Int getStartPos( void ) const { return m_startPos; }

	void setPlayerTemplate( Int playerTemplate ) 
	{ m_playerTemplate = playerTemplate;
		if (playerTemplate == PLAYERTEMPLATE_OBSERVER)
		{
			m_startPos = -1;
			m_handicap = HANDICAP_FULL;
		}
	 }
	Int getPlayerTemplate( void ) const { return m_playerTemplate; }

	void setTeamNumber( Int teamNumber ) { m_teamNumber = teamNumber; }
	Int getTeamNumber( void ) const { return m_teamNumber; }

	void setAIPersonality( Int persona ) { m_aiPersonality = persona; }	///< an AIPersonality; RANDOM stays RANDOM until the match starts
	Int getAIPersonality( void ) const { return m_aiPersonality; }

	void setHandicap( Int handicap ) { m_handicap = handicap; }	///< percent of max health this seat's units have, see IsValidHandicap
	Int getHandicap( void ) const { return m_handicap; }

	inline void setName( UnicodeString name ) { m_name = name; }
	inline UnicodeString getName( void ) const { return m_name; }

	inline void setIP( UnsignedInt IP ) { m_IP = IP; }
	inline UnsignedInt getIP( void ) const { return m_IP; }

	inline void setPort( UnsignedShort port ) { m_port = port; }
	inline UnsignedShort getPort( void ) const { return m_port; }

	inline void setNATBehavior( FirewallHelperClass::FirewallBehaviorType NATBehavior) { m_NATBehavior = NATBehavior; }
	inline FirewallHelperClass::FirewallBehaviorType getNATBehavior() const { return m_NATBehavior; }
	
	void saveOriginalSetup( void );
	Bool hasSavedOriginalSetup( void ) const { return m_hasSavedOriginalSetup; }
	inline Int getOriginalPlayerTemplate( void ) const	{ return m_origPlayerTemplate; }
	inline Int getOriginalColor( void ) const						{ return m_origColor; }
	inline Int getOriginalStartPos( void ) const				{ return m_origStartPos; }
	Int getApparentPlayerTemplate( void ) const;
	Int getApparentColor( void ) const;
	Int getApparentStartPos( void ) const;
	UnicodeString getApparentPlayerTemplateDisplayName( void ) const;

	// Various tests
	Bool isHuman( void ) const;															///< Is this slot occupied by a human player?
	Bool isOccupied( void ) const;													///< Is this slot occupied (by a human or an AI)?
	Bool isAI( void ) const;																///< Is this slot occupied by an AI?
	Bool isTakeover( void ) const { return m_state == SLOT_TAKEOVER; }	///< An AI seat with no AI: the player drives it
	Bool isPlayer( AsciiString userName ) const;						///< Does this slot contain the given user?
	Bool isPlayer( UnicodeString userName ) const;					///< Does this slot contain the given user?
	Bool isPlayer( UnsignedInt ip ) const;									///< Is this slot at this IP?
	Bool isOpen( void ) const;

	void setLastFrameInGame( UnsignedInt frame ) { m_lastFrameInGame = frame; }
	void markAsDisconnected( void ) { m_disconnected = TRUE; }
	UnsignedInt lastFrameInGame( void ) const { return m_lastFrameInGame; }
	Bool disconnected( void ) const { return isHuman() && m_disconnected; }

	void mute( Bool isMuted ) { m_isMuted = isMuted; }
	/// 2026-12-02: a loaded slot's own accepted and muted flags, after setState has put its defaults in
	void restoreAcceptedAndMuted( Bool isAccepted, Bool isMuted ) { m_isAccepted = isAccepted; m_isMuted = isMuted; }
	Bool isMuted( void ) const { return m_isMuted; }
protected:
	SlotState m_state;
	Bool m_isAccepted;
	Bool m_hasMap;
	Bool m_isMuted;
	Bool m_hasSavedOriginalSetup;											///< TRUE once the pre-randomization setup below was captured
	Int m_color;																			///< color, or -1 for random
	Int m_startPos;																		///< start position, or -1 for random
	Int m_playerTemplate;															///< PlayerTemplate
	Int m_teamNumber;																	///< alliance, -1 for none
	Int m_aiPersonality;															///< AIPersonality of an AI seat, AIPERSONA_NORMAL otherwise
	Int m_handicap;																		///< percent of max health this seat's units have, HANDICAP_FULL for none
	Int m_origColor;																			///< color, or -1 for random
	Int m_origStartPos;																		///< start position, or -1 for random
	Int m_origPlayerTemplate;															///< PlayerTemplate
	UnicodeString m_name;															///< Only valid for human players
	UnsignedInt m_IP;																	///< Only valid for human players in LAN/WOL
	UnsignedShort m_port;															///< Only valid for human players in LAN/WOL
	FirewallHelperClass::FirewallBehaviorType m_NATBehavior;	///< The NAT behavior for this slot's player.
	UnsignedInt m_lastFrameInGame;	// only valid for human players
	Bool m_disconnected;						// only valid for human players
};

/**
  * GameInfo class - maintains information about the game setup and
	* the contents of its slot list hroughout the game.
	*/
class GameInfo
{
public:
	GameInfo();
	
	void init( void );
	virtual void reset( void );

	void clearSlotList( void );

	Int getNumPlayers( void ) const;									///< How many players (human and AI) are in the game?
	Int getNumNonObserverPlayers( void ) const;				///< How many non-observer players (human and AI) are in the game?
	Int getMaxPlayers( void ) const;									///< How many players (human and AI) can be in the game?

	void enterGame( void );														///< Mark us as having entered the game
	void leaveGame( void );														///< Mark us as having left the game
	virtual void startGame( Int gameID );											///< Mark our game as started, and record the game ID
	void endGame( void );															///< Mark us as out of game
	inline Int getGameID( void ) const;								///< Get the game ID of the current game or the last one if we're not in game

	inline void setInGame( void );										///< set the m_inGame flag
	inline Bool isInGame( void ) const;											///< Are we (in game or in game setup)?  As opposed to chatting, matching, etc
	inline Bool isGameInProgress( void ) const;							///< Is the game in progress?
	inline void setGameInProgress( Bool inProgress ); ///< Set whether the game is in progress or not.
	void setSlot( Int slotNum, GameSlot slotInfo );		///< Set the slot state (human, open, AI, etc)
	GameSlot* getSlot( Int slotNum );									///< Get the slot
	Int getSlotCount( void ) const { return m_numSlots; }	///< how many seats this game has: MAX_SLOTS for the network's on a small map, MAX_GAME_SLOTS on a big one, for skirmish and replays
	virtual void makeSeatsFor( Bool beyondTheNetworks ) {}	///< (G531) the options just read name seats beyond the network's eight, or none: a network room follows (LANGameInfo), every other game keeps the seats it has
	const GameSlot* getConstSlot( Int slotNum ) const;	///< Get the slot
	void handleOriginalSetups( void );								///< a restart puts back the pre-random slot setup, a first start saves it
	virtual Bool amIHost( void ) const;															///< Convenience function - is the local player the game host?
	virtual Int getLocalSlotNum( void ) const;				///< Get the local slot number, or -1 if we're not present
	Int getSlotNum( AsciiString userName ) const;			///< Get the slot number corresponding to a specific user, or -1 if he's not present

	// Game options
	void setMap( AsciiString mapName );								///< Set the map to play on
	void setMapCRC( UnsignedInt mapCRC );							///< Set the map CRC
	void setMapSize( UnsignedInt mapSize );						///< Set the map size
	void setMapContentsMask( Int mask );							///< Set the map contents mask (1=map,2=preview,4=map.ini)
	inline AsciiString getMap( void ) const;								///< Get the game map
	inline UnsignedInt getMapCRC( void ) const;							///< Get the map CRC
	inline UnsignedInt getMapSize( void ) const;						///< Get the map size
	inline Int getMapContentsMask( void ) const;						///< Get the map contents mask
	void setSeed( Int seed );													///< Set the random seed for the game
	inline Int getSeed( void ) const;												///< Get the game seed
	inline Int getUseStats( void ) const;		///< Does this game count towards gamespy stats?
	inline void setUseStats( Int useStats );

  inline UnsignedShort getSuperweaponRestriction( void ) const; ///< Get any optional limits on superweapons
  void setSuperweaponRestriction( UnsignedShort restriction ); ///< Set the optional limits on superweapons
  inline const Money & getStartingCash(void) const; 
  void setStartingCash( const Money & startingCash );

	void setSlotPointer( Int index, GameSlot *slot );	///< Set the slot info pointer

	void setLocalIP( UnsignedInt ip ) { m_localIP =ip; }	///< Set the local IP
	UnsignedInt getLocalIP( void ) const { return m_localIP; }	///< Get the local IP

	Bool isColorTaken(Int colorIdx, Int slotToIgnore = -1 ) const;
	Bool isStartPositionTaken(Int positionIdx, Int slotToIgnore = -1 ) const;

	virtual void resetAccepted(void);															///< Reset the accepted flag on all players
	virtual void resetStartSpots(void);						///< reset the start spots for the new map.
	virtual void adjustSlotsForMap(void);					///< adjusts the slots to open and closed depending on the players in the game and the number of players the map can hold.

	virtual void closeOpenSlots(void);						///< close all slots that are currently unoccupied.

	// CRC checking hack
	// [1,100]: a lobby or replay string saying C=0 (or less) made GameLogic take m_frame % 0
	void setCRCInterval( Int val ) { m_crcInterval = (val<1)?1:((val<100)?val:100); }
	inline Int getCRCInterval( void ) const { return m_crcInterval; }
	
	Bool haveWeSurrendered(void) { return m_surrendered; }
	void markAsSurrendered(void) { m_surrendered = TRUE; }

	Bool isSkirmish(void); // TRUE if 1 human & 1+ AI are present && !isSandbox()
	Bool isMultiPlayer(void); // TRUE if 2+ human are present
	Bool isSandbox(void); // TRUE if everybody is on the same team
	
	Bool isPlayerPreorder(Int index);
	void markPlayerAsPreorder(Int index);

  inline Bool oldFactionsOnly(void) const;
  inline void setOldFactionsOnly( Bool oldFactionsOnly );

  // Minutes of peace at the head of the match: nobody can shoot anybody, and anything that
  // wanders up to somebody else's command center burns.  0 is the retail game.
  inline Int getPeaceTime( void ) const;
  void setPeaceTime( Int minutes );

  // The lobby's unit limit: UNIT_LIMIT_TOTAL units shared out evenly between the players.  Off is
  // the retail game.  UnitLimitPerPlayer in Player.h turns the player count into each one's share.
  inline Bool getUnitLimit( void ) const;
  void setUnitLimit( Bool unitLimit );

  // The lobby's Pro Rules check box (PRO-RULES.md, the list ProRulesBanThing and its neighbours in
  // Player.h hold).  On is the default for a lobby this build made; a host too old to send it is off.
  inline Bool getProRules( void ) const;
  void setProRules( Bool proRules );

  // The lobby's income sharing, an IncomeSharing from Player.h: what an ally's earnings are split
  // with the rest of his team.  Off is the retail game.
  inline Int getIncomeSharing( void ) const;
  void setIncomeSharing( Int incomeSharing );

  // Minutes a destroyed tech building lies in ruins before a neutral one stands on its spot again.
  // 0 is the retail game, where a destroyed tech building stays destroyed.
  inline Int getTechRespawn( void ) const;
  void setTechRespawn( Int minutes );

  // How many players may gather from one supply pile at the same time, allies counted one each.
  // 0 is the retail game, where a pile takes whoever drives up to it.
  inline Int getSupplyPileLimit( void ) const;
  void setSupplyPileLimit( Int players );

  // Turbo mode: the match runs twice as many logic frames a second, each one the same as at normal
  // speed.  The host's choice, so every machine and the replay agree on it.
  Bool getTurbo( void ) const { return m_turbo; }
  void setTurbo( Bool turbo ) { m_turbo = turbo; }

  // (Classic +, 2026-12-18) The engine the match runs on: 0 the classic engine, 1 the parallel
  // engine (the game logic's parallel parts on).  Decided once as the match starts (GameInfo_
  // chooseParallelEngine) and written into the replay and the save, so every machine, the replay and a
  // loaded game run the engine the match was started with.
  Int getParallelEngine( void ) const { return m_parallelEngine; }
  void setParallelEngine( Int engine ) { m_parallelEngine = (engine != 0) ? 1 : 0; }

  // (Classic +, G85, 2026-12-18) The rules generation the match plays: 0 the rules every match had before
  // G85, CURRENT_RULES_GENERATION for a match started now.  A change that alters how a match plays out
  // (where a unit finds its way, say) applies from the generation that brought it, so a replay or a save
  // from before it plays on as it was recorded.  Decided once as the match starts and written into the
  // replay's header ("RG") and the save, like the engine above.
  Int getRulesGeneration( void ) const { return m_rulesGeneration; }
  void setRulesGeneration( Int generation ) { m_rulesGeneration = (generation > 0) ? generation : 0; }

  // (Classic +, G516, 2026-12-24) The network room's "fill up": on a big map every start spot that nobody has when the
  // match starts goes to a computer player of this rung.  The room itself has eight rows (LANGameInfo::fillWithComputers).
  enum { FILL_OFF = 0, FILL_EASY, FILL_MEDIUM, FILL_HARD, FILL_COUNT };
  Int getFillWithComputers( void ) const { return m_fillWithComputers; }
  void setFillWithComputers( Int rung ) { m_fillWithComputers = (rung > FILL_OFF && rung < FILL_COUNT) ? rung : (Int)FILL_OFF; }

  Bool hasAIPlayers( void ) const;									///< is any slot held by a computer player?

protected:
	Int m_preorderMask;
	Int m_crcInterval;
	Bool m_inGame;
	Bool m_inProgress;
	Bool m_surrendered;
	Int m_gameID;
	GameSlot *m_slot[MAX_GAME_SLOTS];
	Int m_numSlots;											///< the seats in use, see getSlotCount
	void setSlotCount( Int count ) { m_numSlots = (count < 1) ? 1 : ((count > MAX_GAME_SLOTS) ? MAX_GAME_SLOTS : count); }

	UnsignedInt m_localIP;

	// Game options
	AsciiString m_mapName;
	UnsignedInt m_mapCRC;
	UnsignedInt m_mapSize;
	Int m_mapMask;
	Int m_seed;
	Int m_useStats;
  Money         m_startingCash;
  UnsignedShort m_superweaponRestriction;
  Bool m_oldFactionsOnly; // Only USA, China, GLA -- not USA Air Force General, GLA Toxic General, et al
  Int m_peaceTime; // minutes of enforced peace at the start of the match, 0 = off
  Bool m_unitLimit; // the lobby's unit limit is on
  Bool m_proRules; // the lobby's Pro Rules are on
  Int m_incomeSharing; // an IncomeSharing, INCOME_SHARING_OFF = the retail game
  Int m_techRespawn; // minutes before a destroyed tech building comes back, 0 = never
  Int m_supplyPileLimit; // players who may gather from one supply pile at once, 0 = any number
  Bool m_turbo; // the lobby's turbo mode is on
  Int m_parallelEngine; // 0 the classic engine, 1 the parallel engine
  Int m_rulesGeneration; // 0 the rules from before G85, see getRulesGeneration
  Int m_fillWithComputers; // FILL_OFF, or the rung of the computers that take a big map's empty start spots
};

/** The engine a match about to start runs on: -parallelengine 0 or 1 when given, else the parallel
	engine above PARALLEL_ENGINE_ABOVE_PLAYERS players (the current engine up to 24 players, the
	new one above).  Seats held by a human or a computer count. */
enum { PARALLEL_ENGINE_ABOVE_PLAYERS = 24 };
Int GameInfo_chooseParallelEngine( const GameInfo *game );

/** The rules generations (GameInfo::getRulesGeneration).  1, G85: on a map of more than RULES_BIG_MAP_BLOCKS
	pathfinding blocks, findPath's hierarchical pre-search may look further before it gives up.  2, G86: the game's
	checksum takes the partition manager's cells in 64 runs, each its own checksum, worked out side by side
	(GameLogic::getCRC); and in a frame the computer players weigh each side's worth for the income bonus once, not
	once for every computer player (AIPlayer::stepIncomeBonus).  3, G87: on a map of 56 or more start spots the
	outermost share of the spots goes to the USA's generals and a random seat's side follows its spot
	(populateWideMapStarts in GameLogic.cpp).  4, G87e: a computer's supply center that EA's rings find no room for
	beside its dock is looked for by the ground round the dock and the next docks, and never queued on the dock's own spot,
	where it can never go up (AIPlayer::buildBySupplies, findSupplyCenterRoom).  5, G87j: a unit that asks for the same
	spot from the same cell as its last search waits twice as long each time before it asks again, up to two seconds
	(AIUpdateInterface::repathGapFrames) - a stuck unit no longer asks five times a second.  6, G90 (2026-12-19):
	the script engine has room for 8192 counters and 8192 flags instead of EA's 256 each, so every computer player of a
	big match has its own - past about fifteen, the later ones all shared slot 0, and their attack waves never came
	(ScriptEngine::allocateCounter, allocateFlag).  7, G91 (2026-12-18, Hotstepper: aircraft must not dip into
	the holes or steep drops): on a tall map (a Beyond All Reason map) a flyer at its cruising height keeps above the
	map's air floor - the ground with its holes, cracks and narrow drops filled and smoothed (TerrainLogic::getAirFloor,
	Locomotor::getSurfaceHtAtPt), and a Chinook bound for a building stops at that height.  8, G93 (2026-12-18/19,
	Hotstepper: the holes, dry or full of lava, the lava creeks and the lava past the edge are death to
	whatever touches them, and nothing paths into or over them): on a map with kill zones (its ClassicPlusKillZones
	chunk) the pathfinder makes their cells impassable to every ground locomotor, and so to every building's footprint
	too (Pathfinder::classifyMapCell), and the cliff ring it lays round them impassable as well, so a cliff climber
	keeps a cell clear (Pathfinder::classifyMap); a soldier or vehicle on the ground in one, not an aircraft, a drone
	or anything else that flies, and a cell in from its edge, dies at the end of the frame it got there
	(Object::isTouchingKillZone, GameLogic::processKillZoneDeaths).  9, G94 (2026-12-19): a skirmish AI of any
	difficulty that has been dozer hunted - no dozer or worker, nothing standing that can make one - and has nothing
	left that can make a fighting unit says GG and quits 30 seconds later, on every map that does not script its AI
	seats; the old give-up on worth is gone (AISkirmishPlayer::doSurrender).  10, G95: an Angry Mob member cut off
	from its nexus does not ask for the whole way to it again while it is on its way there, and standing, asks
	every eighth update only (MobMemberSlavedUpdate::update).  11, G96: plays as 10 - its one-site rule went into
	AIPlayer::processBaseBuilding, which a skirmish AI never runs (AISkirmishPlayer has its own), and is gone again.
	12, G97 (2026-12-19: the timers piled on one spot by a dock): a skirmish AI on EA's own AI puts up one
	site at a time on a spot its scripts asked for - a request with a site of the same building still going up
	within 150 of its spot, or any site within 50, is not the pass's pick and waits until that one stands
	(AISkirmishPlayer::processBaseBuilding, AI_siteGoingUpBeside); every building asked for still goes up.
	13, G98 (2026-12-19, Hotstepper: the supply drop zones' crates piled up beside the pads): on a tall map a
	delivery plane keeps its cruising height above its target's ground as well as above the ground under it, from the
	moment it sets out (DeliverPayloadAIUpdate::getCruiseFloor, Locomotor::getSurfaceHtFor, and the start height in
	DeliverPayloadNugget::create) - it came up from the low ground at the map's edge too slowly and let its load go
	below the pad's height; and a parachute aimed at a spot (a drop zone's crates, a paradrop, a reinforcement pad's
	vehicle) does not come down below the straight glide to its aim's ground and never climbs
	(ParachuteContain::getLandingAim), so it reaches its aim instead of touching down on the slope short of it.
	14, G99 (2026-12-20, a 64-player Hotstepper match on G98: 52 crates never picked up in 32 minutes, half of
	them on pads destroyed while the plane flew, the rest 26-90 from the pad's middle, just outside its box): a crate
	(a load on an aimed chute that is neither a soldier nor a vehicle) keeps the height it has until it is over its aim
	(within 20) and comes down there
	(Locomotor::getSurfaceHtFor) - gliding down to the pad it touched down beside the box, or ran into what stands
	round the pad, and lay there for good.  Troops and vehicles on aimed chutes glide down as in G98.
	15, G105 (2026-12-20: a more even frame time, with next to no change to how the game plays): in a match
	on the parallel engine a unit's turn in the path queue that asks where it can shoot its target from
	(an attack path, findAttackPath) has that search run on another core before the turn, as G81 runs the move searches:
	it is answered on the map as it stood when the frame's batch of turns began, not as the turns ahead of it in the same
	batch left it - unless one of them has since claimed a goal next to the spot it found, and then the turn searches
	again then and there, so attackers still spread over spots of their own (Pathfinder::takePrecomputedAttack).
	16, G105b (the same, 2026-12-20): when that search finds no spot to shoot from, the move the turn asks for
	next - to the nearest spot it can stand on by the target, ignoring the target as an obstacle (doPathfind's
	computePath) - is searched on another core with it, on the same map, and taken when the turn asks exactly that
	(Pathfinder::parallelSearchJob, PathfindBatchItem::fallback); the unit's own ignored obstacle is the one its turn
	will have set (pfUnitIgnoredObstacle).  In G105a's 15 that move was searched on the logic thread then and there.
	17, G106 (2026-12-20: a fight on the way does not break an attack move, so nothing is searched anew, for
	every kind of unit): a ground unit that stops on its way to fight keeps the path it was walking, and when
	the fight is over and it asks for the way to the same spot again, from within two cells of where it stopped or of the
	path, and within ten seconds, it walks on along that path instead of having the whole way searched again (AIUpdateInterface::
	keepPathForResume, resumeKeptPath).  An attack move, and an attack along a waypoint path, did that search after every
	fight: in a 64-player Hotstepper match units bound for the map's middle asked for the same 10 ms way after
	every short fight, every 3-30 frames, and those searches made nearly half the frames over 33 ms late in the match.  A
	unit that moved in the fight, a fight longer than ten seconds, another spot or a stuck unit asks as before.
	18, G107 (2026-12-20, for a 64-player Hotstepper: no anti-gang-up rule on this map or
	any big one, and who has beaten one enemy goes on to the nearest living one, whoever
	else fights it by then): on a map with more than 24 start spots a computer player that
	plays EA's AI fights its neighbours.  Its enemy is the enemy whose start spot is nearest its own among those that still
	have something to build with (a command centre or a production building), and it keeps that enemy until it has nothing
	left to build with - no penalty for an enemy another computer player already fights, no pull toward one that fights it
	(AISkirmishPlayer::acquireEnemyLocal).  A team its scripts send to guard the map's CombatZone guards a post instead:
	half way between its start spot and its enemy's, on the nearest open ground its base can walk to, out to 30% of the
	distance between the two (at least 300, at most 800); when its enemy changes, the units guarding the old post go to the
	new one (AISkirmishPlayer::getFrontToGuard).  Hotstepper's CombatZone is the whole map: the guard teams and planes of
	all 64 bases went to its middle, the top of the central mountain, chased enemies anywhere on the map and asked for the
	long way back again and again - 95% of the slow path searches late in the match.
	19, G108 (2026-12-20, the 35-minute local-fights test on Hotstepper v3): two idle units standing on top of each other
	are each told to step aside to the nearest spot they may stand on (EA's AIUpdateInterface::processCollision) - now
	only when the spot is another cell than the one it stands in, it can walk there in a straight line, and it was not
	told so in the last two seconds (AIUpdateInterface::mayUnstackTo).  Two GLA Angry Mob members stuck on top of each
	other were told so every few frames from minute 22 to 30, each time to a spot they could not reach, and each order
	ran a 17 ms path search that came to nothing: 3,700 searches, about 4 ms of every logic frame in those minutes.
	20, G109 (2026-12-20, the first batch from the probed v3 replays): (1) a unit's own target picks - mood, hunt, guard -
	pass over for ten seconds the target its last attack path found no firing spot for (no path, or one that ends out of
	the weapon's reach; AIUpdateInterface::getUnreachableVictim): a Battlemaster on a waypoint walk asked for the same long
	path to a target it could not reach 127 times in four minutes, Gattlings, Humvees, Rangers and Emperors on guard or hunt
	the same way.  (2) Infantry hunting with a capture-building button gather the buildings in range only (they are all it
	can capture): 3,000 objects a scan late in a big match, a millisecond each time, with the shroud status of every unit in
	range asked on the way.  (3) A unit that becomes spied on or stops being spied (a China Internet Center's spy vision
	switching on or off over every enemy unit on the map) redoes its look only, not its value and threat on the AI's maps,
	which do not depend on who spies: each switch was a 30-44 ms tick in a 56-AI match (Object::setVisionSpied); and
	the switch goes on a few enemy players a frame, whole players until about 600 of their units are done, instead of all
	of them in one tick (SpyVisionUpdate, about half a second in a late 56-AI match): the same units, spied by the same
	player, a few frames apart.
	21, G110 (2026-12-20, a 35-minute match on Hotstepper v3): (1) a guard order keeps what it guards.  EA wrote the
	order's kind (a spot, a unit or an area) into one of two slots and let the old state's exit move it into the slot the
	guard reads; the retaliation and tunnel guards move the slots on their exit without having filled one, so a guard
	order given to a unit in either of them - and from then on every guard order the unit got - lost what it was to guard,
	and the unit guarded the map's corner (0,0): AI Rangers, Quad Cannons, Tunnel Defenders and Tank Hunters asked for a
	path across the whole map again and again, 18-29 ms each, the worst tick of the match 65 ms.  Now the order's kind is
	set after the old state has gone (AIUpdateInterface::privateGuardPosition/Object/Area).  (2) A unit guarding a unit
	that dies guards where that unit last stood, not the map's corner (AIGuardState::onEnter, AIGuardReturnState).
	22, G111 (2026-12-20, a 25-minute match on Hotstepper v3 under rules 21): (1) a guard of an area that stands in
	the area is home already: it no longer walks back to the area's middle (AIGuardReturnState::onEnter).  A computer
	player's guards of its own inner perimeter walked back to their base's middle after every fight; on start spot 7 the
	middle could not be reached, and they asked for the way there 118 times, 16 ms each.  (2) A target an attack path
	found no firing spot for again, within half a minute after its ten seconds ran out, is passed over for a minute
	(AIUpdateInterface, rules 20's pass-over): Laser General Missile Defenders asked 114 times in ten minutes for a firing
	spot on a GLA Stinger Site they could not reach, one of them 27 times; and a unit approaching a target of its own
	pick (no player's order) whose attack path found no firing spot searches no more until the pass-over runs out: it
	holds where its path ended (AIAttackApproachTargetState::computePath).  Those Missile Defenders were locked on the site
	and searched again every two seconds, 17 ms a search, most of the slow frames of minutes 9 and 10.  (3) A unit that
	joins a team that guards
	guards what its team mate guards (AIUpdateInterface::joinTeam): EA matched the guard state alone, and a unit that was
	never told what to guard guarded the map's corner (0,0) - the units built for a computer player's guarding teams.
	23, G112 (2026-12-21, the same match's minutes 9 and 10 jumped to again): a unit approaching a target of its own pick
	(no player's order) that stands still, whose path is lost again and again with no shot fired and less than five cells
	gained in between - three re-plans in ten seconds - holds where it is and searches no more for thirty seconds
	(AIAttackApproachTargetState::computePath).  Laser General Missile Defenders hunting a GLA Stinger Site lost their path
	every two seconds and searched again each time, 17 ms a search; the target was within their reach on paper, so rules
	20 and 22 never caught it.
	24, G113 (2026-12-21, the same minutes again): a unit keeps up to sixteen more targets its attack paths found no firing
	spot for, each with its own time, besides the last one (AIUpdateInterface::getUnreachableVictims); its own picks pass
	over all of them.  Rules 20 kept one: those Missile Defenders were marking the Stinger Site and a second GLA target
	next to it in turn, and each mark wiped the other, so every pick chose the one just freed - a new target every
	second, and every second one the 19 ms search for the site, all of rules 23's minutes 9 and 10.  And a script's search
	for the nearest object of a type inside a trigger area stops where nothing inside the area could still be found
	(ScriptActions nearestInAreaSearchRange; the same answer), and the types of a list are all searched in one walk
	(PartitionManager::getClosestObjectOfEachTemplate; each type's answer the same): EA walked the whole map for each type
	of a list, 14-18 ms a time ('Tech Buildings', six types, in an area as big as the map), every script spike of that
	match.
	25, G114 (2026-12-21, a 45-minute match under rules 24): a spawner whose player is gone - surrendered or beaten -
	spawns no more, and a mob (a spawner whose health is its members') goes away with its members (SpawnBehavior::update).
	Object::setTeam hands whatever is made for a player who is gone to the neutral side: a GLA Angry Mob's immortal nexus
	outlived its surrendered player and made a member every 30 seconds for eleven minutes, neutral members still on the
	dead GLA's orders, attacking a player's base, whose units would not target them (neutral), and only bombs' blast killed.
	26, G115 (2026-12-21): a stealthed object that is revealed while it is still detected - a firing Stinger
	Site's soldiers every frame, a detector's every scan - no longer wakes every enemy unit that sees it again each time
	(StealthUpdate::markAsDetected): the enemies that saw it were woken when it was first revealed, and the rest find it
	at their own next look for targets.  Each wake walked every object of every enemy player (1.4% of a late tick on
	Hotstepper's 56 players) and set every idle one that saw it to look for a target at once, again and again.
	27, G115d (a 20-minute all-AI match recorded under 26 by then): a production building with nothing
	queued, no unit on repeat and its doors shut sleeps until something is queued, a door is opened or held, or a repeat
	is set (ProductionUpdate::wakeForWork): some 1,600 idle factories, barracks and command centres ran every frame of a
	56-player match.  The sweep's order of the rest differs from rules 26 with it.
	28, G115g (an all-AI match recorded under 27 by then): a GLA Rebel's booby-trap hunt gathers the
	buildings in range only (CommandButtonHuntUpdate::scanClosestTarget), as rules 20's capture hunts do: only a building
	can be trapped, and the hunt gathered every living enemy in range - some 3,800 late in a 56-player match, 1-2 ms a
	scan, some 2,000 such scans in 20 minutes - and asked each one's shroud status on the way.  With it (G115g2-g6): a
	tunnel network's guard whose attack on a nemesis would not start (an aircraft overhead, an enemy it may not chase)
	passes that nemesis over for 10 seconds (AITNGuardMachine::noteRefusedNemesis) - six TunnelDefenders and three Quad
	Cannons asked a 40,000-cell path to their tunnel every 3-6 frames, 412 capped searches in 2,000 frames, the ticks
	20-32 ms of pathfinding; and a Humvee keeping its distance kites only to a spot it can drive straight to
	(humveeKeepItsDistance): the spots across a hole's edge asked a 16,000-step pre-search to its cap every ~7 frames.
	29, G115r (a 20-minute all-AI match recorded under 28 by then): the hierarchical pre-search's side scans
	try every block's first row and column (Pathfinder::internal_findHierarchicalPath): EA's last step landed one past the
	block's far edge, so a goal in a block's corner cell whose only way in was there - beside a building or a cliff, on
	round numbers - was never reached: the search went over all 16,000 blocks it may and gave up within five cells of it.
	30, G115x (after a 20-minute match under 29): a side's scan no longer stops at the zone's own cell - the
	cell the search entered the zone by, put on the closed list just before the scans: a zone entered at a cell of its
	side (a one-cell zone in a block's corner, entered from the left) stopped its top scan at that very cell and never
	crossed there, though nothing had crossed from it yet (a pilot's goal two cells away, the search capped at 16,000).
	WITHDRAWN soon after: its only 20-minute match had two dozers boxed in at one spot, asking a path every 2-3
	frames for minutes.  Only a match recorded under 30 plays it (== 30, not >= 30); 31 on do not.
	31, G116a (2026-12-21): a dozer's or worker's action machine (DozerActionStateMachine) waits before it picks its
	action spot again after the move there failed: the first three picks at once, then 0.5 s doubling to 15 s at most
	(DozerActionPickActionPosState::m_failedAttempts, EA's unused counter, and m_waitUntil).  A boxed-in builder used
	to issue a new move, and so a new path search, every 2-3 frames for as long as it stood there.
	32, G117 (2026-12-21, Hotstepper v4): a map's own start rules (its ClassicPlusStartRules chunk: per spot, the base sides
	a seat dealt there may play) take part in the wide-map deal (populateWideMapStarts): a seat is dealt a spot whose rule
	allows one of its sides while there is one (else any spot but a ruled one that allows none of them, else any), and a
	random seat on a ruled spot draws a general of a side the rule allows.  Hotstepper v4: the five middle triangles GLA
	only, the ten side triangles China or the GLA, the five fortresses any side.  A map without the chunk deals as 31.
	33, G118 (2026-12-21, Hotstepper v5, from the v4 match): (a) a unit waiting for its path that is neither in the path
	queue nor holding a retry is queued again (AIUpdateInterface::update): nothing else would ever answer it, and the move
	state keeps waiting - Rangers stood 40 minutes forty units from their goal.  (b) The first spot a unit leaving a
	building walks to is kept two cells inside the map's playable area (Pathfinder::keepExitPointOnMap): a barracks by the
	north edge sent its infantry to a point 26 past the edge; they stood at the edge 20-80 s each and one stepped off and
	died.  (c) A builder's path search may use a big map's pre-search cap when its goal cell is no building's footprint
	(findPath): the classic 2500 never found the way up a fortress's ramp to a spot 16 cells above the dozers, and six
	tried for 40 minutes.  (d, G118b) a move that may stop short of its spot ends when it is blocked within four cells of
	it and its last four searches asked from the same cell for the same spot (AIInternalMoveToState::update): early
	Rangers stood 15 units from their attack-move spots for 40 minutes, asking the same path every two seconds.
	34, G119 (2026-12-21, after the rules 33 jump tests): the same stop for every way a move asks its path again, not only
	"blocked" (AIInternalMoveToState::nearEnoughToStop): the stuck Rangers were never blocked by the count - their
	path came back and was gone again before they used it - so rules 33 never stopped them.
	35, G120 (2026-12-21, the build areas): on a map with more than 24 start spots, a computer player builds its home
	base on its own start's ground: its own level and the ground below its ramp, every spot it reaches from its start
	without a walk round a cliff (AIPlayer::inHomeBuildArea: the ground distance at most 1.25 times the straight one plus
	15 cells, judged within 200 cells of the start).  Its defence ring's spots that fall outside move in toward the base
	until they are inside (the platform's edge, or the foot of its ramp); the building searches (EA's rings, the flood
	round a planned spot, placeNear) pass over spots outside.  Supply centres still go to their docks.  Computed per
	player from the map at its first building; nothing of it is saved.
	36, G122 (2026-12-21, from the v5 match): a computer player's unit walking up to the building its ability works on
	(SpecialAbilityUpdate::approachTarget: a Ranger's capture, a charge, a hack - a move to the object it is told to ignore
	as an obstacle) keeps that walk; an alert or aggressive mood no longer turns it into an attack move to a point
	beside the building (AIMoveToState::update).  That point is chosen as for any move, and beside an oil derrick on
	Hotstepper it was the derrick's corner, a step outside a capture's reach: the Ranger stood there, its ability walked
	it up again, the mood turned the walk into the same attack move, for the rest of the match (Rangers by their
	derricks for 20-40 minutes in both of the Hotstepper matches).  A player's own units never had the mood.  And a
	capturer on its way stops when the building is its own side's already (SpecialAbilityUpdate::update): the two stuck
	Rangers' derricks had been taken by their own players long before; EA stopped it only when the building joined the
	capturer's own team, which a computer player's capture team never is.
	37, G124 (2026-12-21, the slow path searches of the rules 36 match): the hierarchical pre-search scans every side of
	the unit's own block in full.  EA's side scans stop at the first cell of the zone the search has been through - the
	cell it entered the zone by, whose side leads back the way it came - and the unit's own cell counted as one: a unit
	standing on a block's side, in its middle, could not cross that side at all, and a goal a cell away across it (a GLA
	worker at its stash, an angry mob at a block's corner, a dozer at its site) sent the search over the whole map to its
	16,000 cap, 14 ms a time.  The unit's own cell now crosses like any other cell of its side, and the scan goes on past
	it; every other zone is scanned as before.
	38, G125 (2026-12-21, the free sites): on a map with more than 24 start spots, a start spot nobody stands on any more
	(no player's command centre, barracks, war factory or airfield within 700 of it, and no computer player holding it) is
	free, and EA's computer players within 3000 of it know it at once.  One of them takes it, first come, its nearest by the
	ground with no enemy by the spot (an enemy's outpost or units there: a command centre could not go up): it lays its
	side's build list at the spot as it laid it at its own start, and puts the base up there piece by piece - command
	centre, power, barracks, war factory, airfield, supply, defences, the rest - so it builds and trains from two sites (and
	its scripts' extra buildings find room there), with a dozer more than it holds sites.  The site's own ground is its
	build area there.  A site holds while something of the holder's stands within 1200 of it, nearer it than the holder's
	start; three minutes with nothing there lets it go, and whoever is near takes it next.  In the local fights a player
	stands at its start and at every site it holds: the nearest pair of spots makes the enemy and the post between them, so
	a taken site is a new front.  Easy takes none, Medium one at a time, Hard any number, the next once the last has its
	command centre, barracks and war factory; none before five minutes into the match, one every four minutes.
	39, G126 (2026-12-21, the slow searches left in the rules 37 match): a unit whose path search starts inside an obstacle
	(a vehicle half on a building's footprint, a mob packed into a pocket) first looks for the way out: the obstacle's own
	cells, up to 200, and the clear ground round them.  When none of that ground lies in the goal's zone, the goal cannot be
	reached from there: the search still takes the unit out of its obstacle toward the goal, but stops after 1,000 cells -
	EA's screen compares the terrain's zones for such a start and let it through, and the cell search went over 40,000
	cells every time for a route ending short (an angry mob at one spot, a dozen times a match, 11 ms each).  When some does, the pre-search lays its corridor from that ground, so the cell search keeps to it rather than
	crossing the open map (vehicles that asked from a building's edge: 25,000 to 37,000 cells, 8 to 13 ms).  Not for a
	search that ignores an obstacle (an attack's target) or a builder's.
	40, G128 (2026-12-21): the update schedule in the sleepy heap's place (GameLogic.h, ScheduleSlot).  The modules due on a
	frame run by phase, kind of module, object ID and place in the object, where EA's heap gave them up in an order of its
	own history's; a loaded game runs them in the same order as the game it was saved from.
	41, G129 (2026-12-21): a big match's path searches, and the zones' rebuild when one is due, run between two ticks, on the
	game as the tick left it (Pathfinder::searchBetweenTicks), and the units take their paths as the next tick begins.
	Before, both ran in the tick, after the objects' updates: a unit has its path as early as it had it then.  And the free
	start sites (38): a holder with money to spare trains more dozers for them (two at home, both always building, and a
	site's barracks waited two minutes with 57,000 in the bank), a captured oil derrick or a passing plane no longer keeps a
	piece from going up, and a piece an enemy's building stands beside makes room for the site's next one after half a minute.
	42, G130 (2026-12-21): an object that has moved but still touches the same cells of the partition grid stays filed where it
	is (PartitionData::fillWouldBeTheSame), where it was taken out of them and put in again, at the front of their lists, on
	every tick it moved: the order a search meets objects in, and so its choice among equals, goes by when they came.
	(G133) 43: the pairs of objects that touch are found and tested in two steps (PartitionContactList::testMovers): first
	every object that moved is filed in its cells, then the pairs of all of them are looked for and tested at once, on the
	logic's helpers, and only those that touch are worked through, each as both stood when the tick's movement was done.
	44, G139 (2026-12-21): the movement phase of a tick is stepped by the logic's helpers for every body that is driven, flies
	or lies still, each on its own, and what its move means to others is seen to after, in the order of the objects' IDs.
	45, G141 (2026-12-21): the small updates that concern nothing but their own module (stealth, wrecks, mines, docks,
	spawners, transports, ...) are made by the helpers at once, as things stand when the movement is done.
	46, G148 (2026-12-22): where a unit on the road steers for next (Path::computePointOnPath) is worked out between two ticks,
	on the game as the tick left it, for every unit whose turn comes in the next one (GameLogic::lookBeforeTick); the unit
	finds it ready on its turn.  Before, each worked it out on its turn, with what the units before it had just changed.
	47, G150 (2026-12-22): the looks for a target an idle unit, a turret, a guard and a hunter make every second or two are made
	before the tick their time comes in, on the game as the last tick left it (GameLogic::lookForTargetsBeforeTick).
	48, G155 (2026-12-22): where a unit expects to be over the next seconds, which it says once a second for the path searches of
	others (Pathfinder::claimPathTiming), is written down between two ticks, before their searches, for all whose second came in the
	tick that is over; each wrote it down on its turn, sixty of them a tick.
	49, G163 (2026-12-22): a unit that drives to a point or along its route - on legs, treads or wheels - works out where it is
	going on its own turn, as ever, and makes the step itself - turn, throttle, brake - at the start of its physics' turn of the
	same tick, with every other unit's turn over: on the logic's helper that moves it (AIUpdateInterface::makeDriveStep).  A unit
	that looks at another one sees it as the last tick left it, not turned or braked already where the other came before it.
	50, G164 (2026-12-22): what a script or a team's own script asks of the units on the map - how many of a kind a player has, how
	many or how much worth stands in an area - is answered between two ticks, on the game as the last tick left it, for every
	script whose time comes in the next one (ScriptEngine::askAhead); each was answered on its turn, the teams' with every unit
	moved since.  And a sequence of orders waiting for its team to be idle leaves the team in the group it is in (G165), where it
	put it into a new one on every tick to ask.  And a thrown piece that meets the ground is set upright and moved in one step, on
	the logic's helpers as all other bodies (G166).  And a vehicle on the road looks for the soldiers in its lane between two ticks
	(G169).  And where a unit on the road is going - whether it gets on, the next point of its route, who is round it and in its way -
	is worked out for all of them at once when the last unit's turn is over (G171: GameLogic::steerOnHelpers), not at the end of each
	one's own.  And a fallen soldier, and a piece an explosion threw, is touched by nothing from the tick it begins to sink into the
	ground, and he thinks of nothing (G174).  And what a neutron mine throws at the ground goes with its blast; each lay there unseen to the end of the match (G175).
	And a gatherer that finds no dock looks for one again after half a second, not on every other tick (G178).  And soldiers that stand
	beside each other are not told so on every tick, nor are a stinger site and its men; two on one spot look for a place apart twice a
	second (G179).  And a marching team's middle is worked out once a tick, by the first of it that asks, and nobody is put into a new
	group for it when they are in one together already (G185); and a tank that is in no horde sleeps until it looks for one again (G186).
	And a team's sequence of script actions that waits for the team to be idle asks the one who kept it waiting the last time, and everybody
	only every eighth tick or when he is done (G188); and a computer player sees to its teams - who is ready, complete, dead or idle -
	on every fourth tick, each player on another one (G189), but for those of their scripts that wait for a signal, a flag that is
	raised for one tick to send an attack, which are asked on every tick as ever (G202) - as long as one of the signals its teams
	wait for is up (G204).  Of a script's questions only those are asked ahead that the ones before them leave to be asked, a purse, a
	power and a side among these (G203), a flag, a counter and a timer by its name from the first time on (G211).  And the helpers' looks
	round a unit no longer mark over one another's marks, which had a neighbour counted twice now and then (G209). */
enum { RULES_GENERATION_G85 = 1, RULES_GENERATION_G86 = 2, RULES_GENERATION_G87 = 3, RULES_GENERATION_G87E = 4,
	RULES_GENERATION_G87J = 5, RULES_GENERATION_G90 = 6, RULES_GENERATION_G91 = 7, RULES_GENERATION_G93 = 8,
	RULES_GENERATION_G94 = 9, RULES_GENERATION_G95 = 10, RULES_GENERATION_G96 = 11, RULES_GENERATION_G97 = 12,
	RULES_GENERATION_G98 = 13, RULES_GENERATION_G99 = 14, RULES_GENERATION_G105 = 15, RULES_GENERATION_G105B = 16,
	RULES_GENERATION_G106 = 17, RULES_GENERATION_G107 = 18, RULES_GENERATION_G108 = 19, RULES_GENERATION_G109 = 20,
	RULES_GENERATION_G110 = 21, RULES_GENERATION_G111 = 22,
	RULES_GENERATION_G112 = 23, RULES_GENERATION_G113 = 24, RULES_GENERATION_G114 = 25, RULES_GENERATION_G115 = 26,
	RULES_GENERATION_G115D = 27, RULES_GENERATION_G115G = 28, RULES_GENERATION_G115R = 29, RULES_GENERATION_G115X = 30,
	RULES_GENERATION_G116A = 31, RULES_GENERATION_G117 = 32, RULES_GENERATION_G118 = 33, RULES_GENERATION_G119 = 34,
	RULES_GENERATION_G120 = 35, RULES_GENERATION_G122 = 36, RULES_GENERATION_G124 = 37, RULES_GENERATION_G125 = 38,
	RULES_GENERATION_G126 = 39, RULES_GENERATION_G128 = 40, RULES_GENERATION_G129 = 41, RULES_GENERATION_G130 = 42,
	RULES_GENERATION_G133 = 43, RULES_GENERATION_G139 = 44, RULES_GENERATION_G141 = 45, RULES_GENERATION_G148 = 46,
	RULES_GENERATION_G150 = 47, RULES_GENERATION_G155 = 48, RULES_GENERATION_G163 = 49,
	RULES_GENERATION_G164 = 50,
	RULES_GENERATION_G218 = 51,		// every start spot of a map is dealt out that the engine has seats for (100); before, the first 56
	RULES_GENERATION_G241 = 52,		// an order a computer player gives its team waits until the unit is out of the factory it was made in, as a player's does; before, the last tank of a team stopped inside and drove against the wall from there
	RULES_GENERATION_G310 = 53,		// on a tall map a motorcycle that crosses cliffs goes down a wall, not up one: its way up is the ramp, as every other vehicle's (LOCOMOTORSURFACE_NO_WALL_UP)
	RULES_GENERATION_G309 = 54,		// on a tall map an aircraft at its cruising height begins to climb in time for what stands on its way (Locomotor::getFlightSurface); before, it went by the ground under it alone, flew into the walls and lay on their tops for a second, in every gun's reach
	RULES_GENERATION_G387 = 55,		// no rule of the game's, two of its clockwork: an attacker who has to go round for want of a free spot asks for that way at the next tick, when a helper has it ready, not within this one (Pathfinder::findPath); and the check sum adds up the objects in runs side by side (GameLogic::getCRC)
	RULES_GENERATION_G461 = 56,		// only on a map whose sea moves: the path map is worked out for the cells the sea has come over or left, not for the whole map (Pathfinder::moveTheSea), and what stands on the sea's floor is gone round once the sea has left it
	RULES_GENERATION_G498 = 57,		// no rule of the game's: how a stealthed unit looks on this computer's screen no longer decides at which moment of a tick its update is made (StealthUpdate::updateAlone); in a network match that is another screen on every computer.  And (G507) a unit sent into a far building finds the way there (Pathfinder::internalFindPath); and (G512) a sneak attack is never aimed at a spot nobody set (AIPlayer::computeSuperweaponTarget)
	RULES_GENERATION_G531 = 58,		// no rule of the game's: the direction in which a Humvee keeps its distance (AIUpdate.cpp) comes from the game's own table and not from the processor's library, which may answer another last digit on another make of processor
	CURRENT_RULES_GENERATION = RULES_GENERATION_G531 };
/** The seats an engine had before the 100-seat one, and the start spots a match of those rules deals out (G218). */
enum { SEATS_BEFORE_G218 = 56 };
/** The rules generation a match about to start plays: -rulesgeneration N when given, else the current one. */
Int GameInfo_chooseRulesGeneration( void );

extern GameInfo *TheGameInfo;

// Inline functions
Int					GameInfo::getGameID( void ) const								{ return m_gameID; }
AsciiString	GameInfo::getMap( void ) const									{ return m_mapName; }
UnsignedInt	GameInfo::getMapCRC( void ) const								{ return m_mapCRC; }
UnsignedInt	GameInfo::getMapSize( void ) const							{ return m_mapSize; }
Int					GameInfo::getMapContentsMask( void ) const			{ return m_mapMask; }
Int					GameInfo::getSeed( void ) const									{ return m_seed; }
Bool				GameInfo::isInGame( void ) const								{ return m_inGame; }
void				GameInfo::setInGame( void )											{ m_inGame = true; }
Bool				GameInfo::isGameInProgress( void ) const				{ return m_inProgress; }
void				GameInfo::setGameInProgress( Bool inProgress )	{ m_inProgress = inProgress; }
Int					GameInfo::getUseStats( void ) const             { return m_useStats; }
void				GameInfo::setUseStats( Int useStats )           { m_useStats = useStats; }
const Money&GameInfo::getStartingCash( void ) const         { return m_startingCash; }
UnsignedShort GameInfo::getSuperweaponRestriction( void ) const { return m_superweaponRestriction; }
Bool        GameInfo::oldFactionsOnly(void) const           { return m_oldFactionsOnly; }
void        GameInfo::setOldFactionsOnly( Bool oldFactionsOnly ) { m_oldFactionsOnly = oldFactionsOnly; }
/* A computer player does not honour a truce.  It stands still for five minutes and then plays the
	 same game it was going to play, so all peace time buys against a bot is a handicap for whoever
	 is not one.  A lobby with a bot in it therefore has no peace time whatever the host picked, and
	 the rule lives in the getter: the options string on the wire, the combo box and GameLogic all
	 read it here, so none of them has to remember.  The host's pick is kept, not cleared - take the
	 bot back out and it is still there. */
Int         GameInfo::getPeaceTime( void ) const            { return hasAIPlayers() ? 0 : m_peaceTime; }
Bool        GameInfo::getUnitLimit( void ) const            { return m_unitLimit; }
Bool        GameInfo::getProRules( void ) const             { return m_proRules; }
Int         GameInfo::getIncomeSharing( void ) const        { return m_incomeSharing; }
Int         GameInfo::getTechRespawn( void ) const          { return m_techRespawn; }
Int         GameInfo::getSupplyPileLimit( void ) const      { return m_supplyPileLimit; }

AsciiString GameInfoToAsciiString( const GameInfo *game );
Bool ParseAsciiStringToGameInfo( GameInfo *game, AsciiString options );

// The same with no length to fit and the map named in full, for the replay header the launcher reads.
AsciiString GameInfoToReplayString( const GameInfo *game );

// GameInfoToAsciiString with the map's portable path given and the length the string has to fit
// (0: any, and the map field in full), shortening the human players' names to fit; empty when even
// one letter a name is too long.  The tests build the string through this, with no TheGameState or
// TheLAN.  (G531) With a length to fit, the seats beyond the network's eight go into a field of their own,
// "XS", in a few letters (SeatRuns.h); with none - a replay, the hand-over - each has its own entry as ever.
AsciiString GameInfoOptionsString( const GameInfo *game, const AsciiString& portableMapPath, Int maxLength );

// The options string's map field and back.  The field is the portable path's folders,
// "maps/twilight flame", "userdata/maps/rmg_v17_7_8p_672c".  The lobby's field, which has to leave
// the eight seats' names room in one packet, gives a user map's folder alone, "my map", and a
// generated one in its wire form (generatedMapWireName).  Every form reads back to the path.
AsciiString GameInfoMapField( const AsciiString& portableMapPath );
AsciiString GameInfoLobbyMapField( const AsciiString& portableMapPath );
AsciiString GameInfoMapPathFromField( const AsciiString& field );

// An AI seat's personality is an optional sixth field on its slot entry, C<rung>,color,tmpl,start,team[,persona].
// AIPersonaSlotField is what goes after the team: nothing for Normal, so every Normal options string,
// replay header and Skirmish.ini stays the one it was, and ",<n>" otherwise.  AIPersonaFromSlotField
// reads that field back; absent (NULL or empty, every older string) or a value this build does not
// know is Normal, so a bad field costs the seat its personality and never the whole parse.
AsciiString AIPersonaSlotField( Int persona );
Int AIPersonaFromSlotField( const char *field );

// A seat's handicap is the last field of its slot entry, human or AI, written only when it is not
// HANDICAP_FULL, so every string without a pick stays the one it was.  An AI seat writes its persona
// as ",0" when a handicap has to follow it.  Absent, or a value the lobby does not offer, is full health.
Bool IsValidHandicap( Int handicap );
AsciiString HandicapSlotField( Int handicap );
Int HandicapFromSlotField( const char *field );

// A guest's "Handicap=<n>" request reaching the host.  TRUE when the slot list has to go round again,
// which it does for a pick that does not fit in the options string as well: the guest's box has to
// come back to what the host kept.
Bool ApplyHandicapRequest( GameInfo *game, GameSlot *slot, Int handicap );

//
// Three things every lobby - skirmish, LAN and online - has to agree on about a slot state, kept
// here so that appending a rung to the enum above is one edit rather than a hunt through the menus.
// IsAISlotState() is what GameSlot::isAI() answers with; the two char functions are the AI seat's
// one-letter code in the options string the host sends every client.
//
Bool IsAISlotState( SlotState state );
char SlotStateToOptionsChar( SlotState state );
Bool OptionsCharToSlotState( char c, SlotState *state );
UnicodeString SlotStateName( SlotState state );


/**
  * The SkirmishGameInfo class holds information about the skirmish game and
	* the contents of its slot list.
	*/

class SkirmishGameInfo : public GameInfo, public Snapshot
{
private:
	GameSlot m_skirmishSlot[MAX_GAME_SLOTS];

protected:
	// snapshot methods
	virtual void crc( Xfer *xfer );
	virtual void xfer( Xfer *xfer );
	virtual void loadPostProcess( void );

public:
	SkirmishGameInfo()
	{
		setSlotCount( MAX_GAME_SLOTS );
		for (Int i = 0; i< MAX_GAME_SLOTS; ++i)
			setSlotPointer(i, &m_skirmishSlot[i]);
	}
	/// the skirmish room's layout may hold fewer seats than MAX_GAME_SLOTS (a stock one: eight)
	void setSeatCount( Int count ) { setSlotCount( count ); }
};

extern SkirmishGameInfo *TheSkirmishGameInfo;
extern SkirmishGameInfo *TheChallengeGameInfo;

#endif // __GAMEINFO_H__
