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

// FILE: lan_room_test.cpp
/* (G531) The network room with its hundred seats, tested with the game's own files - GameInfo.cpp, LANGameInfo.cpp, LANAPI.cpp,
	 LANAPICallbacks.cpp, LANAPIhandlers.cpp - and without the game: what lies round them (maps, texts, shell, sockets) is stood in for here.
	 Tests/run_lan_room_test.sh builds and runs it on Linux.

	   lan_room_test room [N]             a host and three guests over a wire of our own: joining, maps, seats, lost packets, the start;
	                                      and N rooms drawn at random (3000)
	   lan_room_test write FILE           options strings of rooms and matches drawn at random, one a line (the same ones every time)
	   lan_room_test read FILE            every string of a file read, and every seat it gave written out

	 "write" and "read" also build against the files as they were before the hundred seats (OLD_TREE): the script holds the two outputs
	 against each other, so a room of eight and every replay read and write as they always did. */

#include "PreRTS.h"

#include <algorithm>
#include <map>
#include <random>
#include <set>
#include <stdio.h>
#include <string>
#include <vector>

#include "Common/FileSystem.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "Common/GlobalData.h"
#include "Common/MessageStream.h"
#include "Common/MultiplayerSettings.h"
#include "Common/PlayerTemplate.h"
#include "Common/UserPreferences.h"
#include "GameClient/ChallengeGenerals.h"
#include "GameClient/GameText.h"
#include "GameClient/LanguageFilter.h"
#include "GameClient/MapUtil.h"
#include "GameClient/MessageBox.h"
#include "GameClient/Shell.h"
#include "GameLogic/AI.h"
#include "GameLogic/GameLogic.h"
#include "GameNetwork/GameInfo.h"
#include "GameNetwork/LANAPI.h"
#include "GameNetwork/LANAPICallbacks.h"
#include "GameNetwork/LANGameInfo.h"
#include "GameNetwork/LanSearch.h"
#include "Lib/Clock.h"

// -------------------------------------------------------------------------------------------------
// What lies round the files under test

static long nothing( void ) { return 0; }
static void *theNothings[ 1024 ];

/// an object of a class whose own file is not here: noughts, and every virtual call does nothing and says nought
template< class T > static T *standIn( void )
{
	for (size_t i = 0; i < ARRAY_SIZE( theNothings ); ++i)
		theNothings[ i ] = (void *)&nothing;
	void **object = (void **)calloc( 1, sizeof( T ) + 64 );
	object[ 0 ] = theNothings;
	return (T *)object;
}

static char theAllocator[ 4096 ];
DynamicMemoryAllocator *TheDynamicMemoryAllocator = (DynamicMemoryAllocator *)theAllocator;
void *DynamicMemoryAllocator::allocateBytesDoNotZeroImplementation( Int bytes ) { return malloc( bytes ); }
void DynamicMemoryAllocator::freeBytes( void *bytes ) { free( bytes ); }
Int DynamicMemoryAllocator::getActualAllocationSize( Int bytes ) { return bytes; }
void preMainInitMemoryManager( void ) {}

GlobalData *TheWritableGlobalData = NULL;
MapCache *TheMapCache = NULL;
MultiplayerSettings *TheMultiplayerSettings = NULL;
PlayerTemplateStore *ThePlayerTemplateStore = NULL;
GameState *TheGameState = NULL;
GameTextInterface *TheGameText = NULL;
FileSystem *TheFileSystem = NULL;
LocalFileSystem *TheLocalFileSystem = NULL;
ChallengeGenerals *TheChallengeGenerals = NULL;
NameKeyGenerator *TheNameKeyGenerator = NULL;
GameLogic *TheGameLogic = NULL;
Shell *TheShell = NULL;
MessageStream *TheMessageStream = NULL;
NetworkInterface *TheNetwork = NULL;
LanguageFilter *TheLanguageFilter = NULL;
Int NET_CRC_INTERVAL = 100;
Bool LANbuttonPushed = FALSE;
Bool LANSocketErrorDetected = FALSE;
GameWindow *listboxChatWindow = NULL, *listboxChatWindowLanGame = NULL, *listboxChatWindowScoreScreen = NULL;
GameWindow *listboxGames = NULL, *listboxPlayers = NULL;
#ifdef OLD_TREE
LANAPI *TheLAN = NULL;
#endif

class NoText : public GameTextInterface
{
public:
	virtual void init( void ) {}
	virtual void reset( void ) {}
	virtual void update( void ) {}
	virtual UnicodeString fetch( const Char *, Bool *exists ) { if (exists) *exists = FALSE; return UnicodeString( u"text" ); }
	virtual UnicodeString fetch( AsciiString, Bool *exists ) { if (exists) *exists = FALSE; return UnicodeString( u"text" ); }
	virtual AsciiStringVec &getStringsWithLabelPrefix( AsciiString ) { static AsciiStringVec none; return none; }
	virtual void initMapStringFile( const AsciiString & ) {}
};

SubsystemInterface::SubsystemInterface() {}
SubsystemInterface::~SubsystemInterface() {}
Snapshot::Snapshot() {}
Snapshot::~Snapshot() {}
void Money::crc( Xfer * ) {}
void Money::xfer( Xfer * ) {}
void Money::loadPostProcess( void ) {}
void Money::deposit( UnsignedInt amount, Bool ) { m_money += amount; }

AsciiString GameState::portableMapPathToRealMapPath( const AsciiString &in ) const { return in; }
AsciiString GameState::realMapPathToPortableMapPath( const AsciiString &in ) const { return in; }
AsciiString GameState::getMapLeafName( const AsciiString &in ) const { return in; }
File *FileSystem::openFile( const Char *, Int ) { return NULL; }
AsciiString NameKeyGenerator::keyToName( NameKeyType ) { return AsciiString::TheEmptyString; }
MultiplayerColorDefinition *MultiplayerSettings::getColor( Int ) { return NULL; }
const PlayerTemplate *PlayerTemplateStore::getNthPlayerTemplate( Int ) const { return NULL; }
Int PlayerTemplateStore::getTemplateNumByName( AsciiString ) const { return -1; }
const GeneralPersona *ChallengeGenerals::getGeneralByTemplateName( AsciiString ) const { return NULL; }
AsciiString GetStrFileFromMap( AsciiString ) { return AsciiString( "x" ); }
AsciiString GetSoloINIFromMap( AsciiString ) { return AsciiString( "x" ); }
AsciiString GetAssetUsageFromMap( AsciiString ) { return AsciiString( "x" ); }
AsciiString GetReadmeFromMap( AsciiString ) { return AsciiString( "x" ); }
AsciiString GetCreditsFromMap( AsciiString ) { return AsciiString( "x" ); }
Bool isGeneratedMapPath( const AsciiString &path ) { return strstr( path.str(), "rmg_" ) != NULL; }
Bool generatedMapWireName( const AsciiString &, AsciiString & ) { return FALSE; }
Bool generatedMapFromWireName( const AsciiString &, AsciiString & ) { return FALSE; }
void MapCache::updateCache( void ) {}
const MapMetaData *MapCache::findMap( AsciiString name )
{
	name.toLower();
	MapCache::iterator it = find( name );
	return it == end() ? NULL : &it->second;
}

#ifndef OLD_TREE
static AsciiString thePreferredMap;
UserPreferences::UserPreferences() {}
UserPreferences::~UserPreferences() {}
Bool UserPreferences::load( AsciiString ) { return TRUE; }
Bool UserPreferences::write( void ) { return TRUE; }
void UserPreferences::setInt( AsciiString, Int ) {}
LANPreferences::LANPreferences() {}
LANPreferences::~LANPreferences() {}
Int LANPreferences::getPreferredFaction( void ) { return PLAYERTEMPLATE_RANDOM; }
Int LANPreferences::getPreferredColor( void ) { return -1; }
AsciiString LANPreferences::getPreferredMap( void ) { return thePreferredMap; }
void LANPreferences::setSuperweaponRestriction( Int ) {}
void LANPreferences::setStartingCash( const Money & ) {}

void HideGameInfoWindow( Bool ) {}
void GadgetListBoxGetSelected( GameWindow *, Int * ) {}
void *GadgetListBoxGetItemData( GameWindow *, Int, Int ) { return NULL; }
void GadgetListBoxSetItemData( GameWindow *, void *, Int, Int ) {}
void GadgetListBoxReset( GameWindow * ) {}
void GadgetListBoxSetSelected( GameWindow *, Int ) {}
Int GadgetListBoxGetTopVisibleEntry( GameWindow * ) { return 0; }
void GadgetListBoxSetTopVisibleEntry( GameWindow *, Int ) {}
Int GadgetListBoxAddEntryText( GameWindow *, UnicodeString, Color, Int, Int, Bool ) { return 0; }
void LANEnableStartButton( Bool ) {}
void LANDisableButtons( void ) {}
void lanUpdateSlotList( void ) {}
void updateGameOptions( void ) {}
void Shell::push( AsciiString, Bool ) {}
void Shell::pop( void ) {}
void LanguageFilter::filterLine( UnicodeString & ) {}
AsciiString AsciiStringToQuotedPrintable( AsciiString in ) { return in; }
AsciiString UnicodeStringToQuotedPrintable( UnicodeString ) { return AsciiString( "name" ); }
Bool GameSendsItsMap( const GameInfo * ) { return FALSE; }
Bool CanMapFolderBeSent( const AsciiString &, Int ) { return FALSE; }
Bool DoAnyMapTransfers( GameInfo * ) { return TRUE; }
Bool IsUsablePlayerName( const WideChar * ) { return TRUE; }
UnsignedInt ResolveIP( AsciiString ) { return 0; }
void InitRandom( UnsignedInt ) {}
void LanSearch::close( void ) {}
GameWindow *MessageBoxOk( UnicodeString, UnicodeString, GameWinMsgBoxFunc ) { return NULL; }
#undef AllowBroadcasts
Int UDP::AllowBroadcasts( Bool ) { return 1; }
void GameLogic::clearGameData( Bool ) {}
void GameMessage::appendIntegerArgument( Int ) {}
#if __has_include( "GameNetwork/LanSearch.h" )
#include "GameNetwork/LanSearch.h"
void LanSearch::close( void ) {}		// the search for the other PCs' network has sockets of its own
#endif
NetworkInterface *NetworkInterface::createNetwork( void ) { return (NetworkInterface *)standIn< GameLogic >(); }
Int GameEngine_matchFramesPerSecond( Bool ) { return 30; }
Bool GameEngine_engineHandOverPossible( void ) { return TRUE; }
Bool GameEngine_bigMapPlaysThirtySteps( const MapMetaData *md )
{
	return md != NULL && md->m_isMultiplayer && md->m_numPlayers >= CLASSICPLUS_BIG_MAP_START_SPOTS;
}
#endif

// -------------------------------------------------------------------------------------------------
// Checks

static int theChecks = 0, theFailures = 0;
static const char *theStep = "";
static std::map< std::string, int > theFailed;

static Bool check( Bool good, const char *what )
{
	++theChecks;
	if (!good)
	{
		++theFailures;
		if (++theFailed[ std::string( theStep ) + ": " + what ] == 1)		// each kind once, and how often at the end
			printf( "FAILED: %s: %s\n", theStep, what );
	}
	return good;
}

static void putMap( const char *path, Int spots )
{
	MapMetaData md;
	md.m_numPlayers = spots;
	md.m_isMultiplayer = TRUE;
	md.m_isOfficial = FALSE;
	md.m_filesize = 1000000 + spots;
	md.m_CRC = 0xABCD0000u + spots;
	AsciiString name( path );
	name.toLower();
	(*TheMapCache)[ name ] = md;
}

static const char *const MAP_SIX = "maps\\six spots\\six spots.map";
static const char *const MAP_EIGHT = "maps\\eight spots\\eight spots.map";
static const char *const MAP_SIXTEEN = "maps\\sixteen spots\\sixteen spots.map";
static const char *const MAP_SIXTYFOUR = "userdata\\maps\\special hotstepper (generalized) (original community) test ai deadly holes v11\\special hotstepper (generalized) (original community) test ai deadly holes v11.map";
static const char *const MAP_HUNDRED = "userdata\\maps\\a map of a hundred start spots with a long name\\a map of a hundred start spots with a long name.map";
enum { COLORS = 32, RANDOM_COLORS = 16, ARMIES = 20 };

static void standUp( void )
{
	TheWritableGlobalData = standIn< GlobalData >();
	new ( &TheWritableGlobalData->m_defaultStartingCash ) Money;
	TheWritableGlobalData->m_defaultStartingCash.deposit( 10000, FALSE );
	TheWritableGlobalData->m_parallelEngineMode = -1;
	TheWritableGlobalData->m_rulesGenerationMode = -1;
	TheWritableGlobalData->m_exeCRC = 0x1234567u;		// the same program and data on every PC, or nobody is let in
	TheWritableGlobalData->m_iniCRC = 0x89ABCDEu;
	TheMapCache = new MapCache;
	TheMultiplayerSettings = standIn< MultiplayerSettings >();
	TheMultiplayerSettings->m_numColors = COLORS;
	TheMultiplayerSettings->m_numRandomColors = RANDOM_COLORS;
	ThePlayerTemplateStore = standIn< PlayerTemplateStore >();
	ThePlayerTemplateStore->m_playerTemplates._M_impl._M_start = (PlayerTemplate *)16;
	ThePlayerTemplateStore->m_playerTemplates._M_impl._M_finish = (PlayerTemplate *)16 + ARMIES;
	TheGameState = standIn< GameState >();
	TheGameText = new NoText;
	TheFileSystem = standIn< FileSystem >();
	TheLocalFileSystem = (LocalFileSystem *)standIn< GameLogic >();
	TheGameLogic = standIn< GameLogic >();
	TheShell = standIn< Shell >();
	TheMessageStream = standIn< MessageStream >();
	putMap( MAP_SIX, 6 );
	putMap( MAP_EIGHT, 8 );
	putMap( MAP_SIXTEEN, 16 );
	putMap( MAP_SIXTYFOUR, 64 );
	putMap( MAP_HUNDRED, 100 );
}

/// a seat in words, for the files that are held against each other
static std::string seatWords( const GameSlot *slot )
{
	char line[ 512 ];
	std::string name;
	if (slot->isHuman())
		for (const WideChar *c = slot->getName().str(); *c; ++c)
		{
			snprintf( line, sizeof( line ), "%X.", (unsigned int)*c );
			name += line;
		}
	snprintf( line, sizeof( line ), "%d %s ip %X port %u %d%d colour %d army %d spot %d team %d nat %d character %d handicap %d", (Int)slot->getState(), name.c_str(),
		slot->getIP(), (UnsignedInt)slot->getPort(), slot->isAccepted() ? 1 : 0, slot->hasMap() ? 1 : 0, slot->getColor(), slot->getPlayerTemplate(),
		slot->getStartPos(), slot->getTeamNumber(), (Int)slot->getNATBehavior(), slot->getAIPersonality(), slot->getHandicap() );
	return line;
}

// -------------------------------------------------------------------------------------------------
// "write" and "read"

static std::mt19937 theDice( 20261224 );
static Int dice( Int sides ) { return (Int)( theDice() % (unsigned int)sides ); }

static void drawComputer( GameSlot *slot, Int teams )
{
	slot->setState( dice( 8 ) == 0 ? SLOT_TAKEOVER : (SlotState)( SLOT_EASY_AI + dice( 3 ) ) );
	slot->setColor( dice( 2 ) ? -1 : dice( COLORS ) );
	slot->setPlayerTemplate( dice( 3 ) == 0 ? -1 : dice( 10 ) == 0 ? PLAYERTEMPLATE_RANDOM_POOL - 1 - dice( 0x3FFFFFFF ) : dice( ARMIES ) );
	slot->setStartPos( dice( 2 ) ? -1 : dice( MAX_GAME_SLOTS ) );
	slot->setTeamNumber( dice( 2 ) ? -1 : dice( teams ) );
	slot->setAIPersonality( dice( 4 ) ? 0 : dice( AIPERSONA_COUNT ) );
	slot->setHandicap( dice( 4 ) ? 100 : 10 + 10 * dice( 9 ) );
}

static void drawGame( GameInfo *game, Int seats )
{
	game->setSeed( dice( 0x7FFFFFFF ) );
	game->setMapCRC( theDice() );
	game->setMapSize( dice( 9999999 ) );
	game->setPeaceTime( dice( 2 ) ? 0 : dice( 60 ) );
	game->setUnitLimit( dice( 2 ) );
	game->setProRules( dice( 2 ) );
	game->setIncomeSharing( dice( 3 ) );
	game->setTechRespawn( dice( 2 ) ? 0 : dice( 60 ) );
	game->setSupplyPileLimit( dice( 2 ) ? 0 : dice( 9 ) );
	game->setTurbo( dice( 2 ) );
	game->setParallelEngine( dice( 2 ) );
	game->setRulesGeneration( dice( 2 ) ? 0 : dice( 60 ) );
	game->setFillWithComputers( dice( 4 ) );
	game->setSuperweaponRestriction( (UnsignedShort)dice( 3 ) );
	game->setOldFactionsOnly( dice( 2 ) );
	game->setUseStats( dice( 2 ) );
	game->setMapContentsMask( dice( 256 ) );
	for (Int i = 0; i < seats; ++i)
	{
		GameSlot *slot = game->getSlot( i );
		const Int what = i < MAX_SLOTS ? dice( 5 ) : 2 + dice( 3 );
		if (what < 2)
		{
			UnicodeString name;
			for (Int letters = 1 + dice( 12 ); letters > 0; --letters)
				name.concat( dice( 6 ) == 0 ? (WideChar)( 0xE6 + dice( 3 ) ) : dice( 12 ) == 0 ? (WideChar)( 0x4E00 + dice( 500 ) ) : (WideChar)( u'a' + dice( 26 ) ) );
			slot->setState( SLOT_PLAYER, name, 0xC0A80100u + (UnsignedInt)i );
			slot->setPort( 8088 );
			slot->setColor( dice( 2 ) ? -1 : dice( COLORS ) );
			slot->setPlayerTemplate( dice( 3 ) == 0 ? -1 : dice( 10 ) == 0 ? PLAYERTEMPLATE_OBSERVER : dice( ARMIES ) );
			slot->setStartPos( dice( 2 ) ? -1 : dice( MAX_GAME_SLOTS ) );
			slot->setTeamNumber( dice( 2 ) ? -1 : dice( 4 ) );
			slot->setNATBehavior( (FirewallHelperClass::FirewallBehaviorType)1 );
			slot->setMapAvailability( dice( 2 ) );
			slot->setHandicap( dice( 4 ) ? 100 : 10 + 10 * dice( 9 ) );
			if (dice( 2 ) || i == 0)
				slot->setAccept();
		}
		else if (what == 2)
			slot->setState( i < MAX_SLOTS && dice( 2 ) ? SLOT_OPEN : SLOT_CLOSED );
		else
			drawComputer( slot, MAX_GAME_SLOTS / 2 );
	}
}

/// a game of as many seats as asked for, as the network's rooms and the skirmish have them
class TestGame : public GameInfo
{
	GameSlot m_seat[ MAX_GAME_SLOTS ];
public:
	TestGame( Int seats )
	{
		setSlotCount( seats );
		for (Int i = 0; i < seats; ++i)
			setSlotPointer( i, &m_seat[ i ] );
		reset();
	}
};

static int writeStrings( const char *path )
{
	FILE *f = fopen( path, "wb" );
	if (f == NULL)
		return 1;
	static const char *const MAPS[] = { MAP_SIX, MAP_EIGHT, MAP_SIXTEEN, MAP_SIXTYFOUR, MAP_HUNDRED };
	for (Int round = 0; round < 4000; ++round)
	{
		// a room of the network's eight: in a packet of the old size, of the new one, and in a replay
		TestGame room( MAX_SLOTS );
		drawGame( &room, MAX_SLOTS );
		const AsciiString map( MAPS[ dice( 5 ) ] );
		fprintf( f, "%s\n", GameInfoOptionsString( &room, map, 400 ).str() );
		fprintf( f, "%s\n", GameInfoOptionsString( &room, map, 1018 ).str() );
		fprintf( f, "%s\n", GameInfoOptionsString( &room, map, 0 ).str() );
		// a skirmish, a replay, a hand-over: up to a hundred, no length to fit
		TestGame match( MAX_GAME_SLOTS );
		drawGame( &match, dice( 4 ) == 0 ? MAX_SLOTS : 1 + dice( MAX_GAME_SLOTS ) );
		fprintf( f, "%s\n", GameInfoOptionsString( &match, map, 0 ).str() );
	}
	fclose( f );
	return 0;
}

static int readStrings( const char *path )
{
	FILE *f = fopen( path, "rb" );
	if (f == NULL)
		return 1;
	std::string text;
	char chunk[ 4096 ];
	for (size_t got; ( got = fread( chunk, 1, sizeof( chunk ), f ) ) > 0; )
		text.append( chunk, got );
	fclose( f );
	Int number = 0;
	for (size_t at = 0; at < text.size(); )
	{
		size_t end = text.find( '\n', at );
		if (end == std::string::npos)
			end = text.size();
		const std::string line = text.substr( at, end - at );
		at = end + 1;
		for (Int seats = MAX_SLOTS; seats <= MAX_GAME_SLOTS; seats += MAX_GAME_SLOTS - MAX_SLOTS)
		{
			TestGame game( seats );
			const Bool read = ParseAsciiStringToGameInfo( &game, AsciiString( line.c_str() ) );
			printf( "line %d into %d seats: %s\n", number, seats, read ? "read" : "refused" );
			if (!read)
				continue;
			printf( " map %s %X %u %d seed %d every %d us %d sr %d cash %u o %d pt %d ul %d pr %d is %d tr %d pl %d tb %d pe %d rg %d fc %d\n", game.getMap().str(), game.getMapCRC(),
				game.getMapSize(), game.getMapContentsMask(), game.getSeed(), game.getCRCInterval(), game.getUseStats(), (Int)game.getSuperweaponRestriction(),
				game.getStartingCash().countMoney(), game.oldFactionsOnly() ? 1 : 0, game.getPeaceTime(), game.getUnitLimit() ? 1 : 0, game.getProRules() ? 1 : 0,
				game.getIncomeSharing(), game.getTechRespawn(), game.getSupplyPileLimit(), game.getTurbo() ? 1 : 0, game.getParallelEngine(), game.getRulesGeneration(),
				game.getFillWithComputers() );
			for (Int i = 0; i < seats; ++i)
				printf( " %d: %s\n", i, seatWords( game.getSlot( i ) ).c_str() );
		}
		++number;
	}
	return 0;
}

#ifndef OLD_TREE
// -------------------------------------------------------------------------------------------------
// "room": how full a packet gets

/// eight people with whole names, and the ninety-two computers with as much chosen as the room lets one choose
static void fullest( const char *what, Bool levels, Bool armies, Bool handicaps, Bool lists )
{
	Int longest = 0, shortestName = 99, refused = 0;
	for (Int round = 0; round < 500; ++round)
	{
		TestGame game( MAX_GAME_SLOTS );
		game.setSeed( 0x70000000 + dice( 0xFFFFFFF ) );
		game.setMapCRC( 0xF0000000u + theDice() % 0xFFFFFFFu );
		game.setMapSize( 9000000 + dice( 999999 ) );
		game.setRulesGeneration( 57 );
		game.setParallelEngine( 1 );
		game.setIncomeSharing( 2 );
		game.setTechRespawn( 30 );
		game.setSupplyPileLimit( 4 );
		game.setUnitLimit( TRUE );
		std::vector< Int > spots;
		for (Int i = 0; i < MAX_GAME_SLOTS; ++i)
			spots.push_back( i );
		std::shuffle( spots.begin(), spots.end(), theDice );
		for (Int i = 0; i < MAX_GAME_SLOTS; ++i)
		{
			GameSlot *slot = game.getSlot( i );
			if (i < MAX_SLOTS)
			{
				UnicodeString name;
				name.format( u"Commander%03d", i );
				slot->setState( SLOT_PLAYER, name, 0xC0A80101u + (UnsignedInt)i );
				slot->setPort( 8088 );
				slot->setNATBehavior( FirewallHelperClass::FIREWALL_TYPE_SIMPLE );
				slot->setAccept();
			}
			else
				slot->setState( levels ? (SlotState)( SLOT_EASY_AI + dice( 3 ) ) : SLOT_BRUTAL_AI );
			slot->setTeamNumber( dice( 50 ) );
			slot->setStartPos( spots[ i ] );
			slot->setColor( i < COLORS ? i : -1 );
			slot->setPlayerTemplate( lists ? PLAYERTEMPLATE_RANDOM_POOL - 0x30000000 - dice( 0xFFFFFFF ) : armies ? dice( ARMIES ) : -1 );
			slot->setHandicap( handicaps ? 10 + 10 * dice( 9 ) : 100 );
		}
		const AsciiString options = GameInfoOptionsString( &game, AsciiString( MAP_SIXTYFOUR ), m_lanMaxOptionsLength );
		if (options.isEmpty())
		{
			++refused;
			continue;
		}
		longest = max( longest, options.getLength() );
		TestGame back( MAX_GAME_SLOTS );
		theStep = "eight people, everything chosen";
		check( ParseAsciiStringToGameInfo( &back, options ), "refused by the reader" );
		for (Int i = 0; i < MAX_SLOTS; ++i)
			shortestName = min( shortestName, back.getSlot( i )->getName().getLength() );
		for (Int i = MAX_SLOTS; i < MAX_GAME_SLOTS; ++i)
			check( seatWords( game.getSlot( i ) ) == seatWords( back.getSlot( i ) ), "a computer's seat came back changed" );
	}
	printf( "eight people, %-46s at most %4d letters of %d, names keep %2d of 12, %3d of 500 do not fit\n", what, longest, (Int)m_lanMaxOptionsLength, refused == 500 ? 0 : shortestName, refused );
}

// -------------------------------------------------------------------------------------------------
// "room": the wire

struct Packet
{
	UnsignedInt from, to;
	std::string bytes;
};
static std::vector< Packet > theWire;
static std::vector< std::pair< const Transport *, UnsignedInt > > theAddresses;
static Int theLongestPacket = 0;
static std::map< Int, std::pair< Int, double > > theLengths;		///< by kind of message: how many, and their bytes together

Transport::Transport( void ) : m_udpsock( NULL ), m_redirectedIP( 0 ) { memset( m_inBuffer, 0, sizeof( m_inBuffer ) ); }
Transport::~Transport( void ) {}
void Transport::reset( void ) {}
Bool Transport::update( void ) { return TRUE; }
UnsignedInt Transport::getRelayIP( void ) { return 0; }
Bool Transport::initBroadcastListener( UnsignedShort ) { return FALSE; }
void Transport::moveReceivedInto( Transport & ) {}
Bool Transport::init( UnsignedInt ip, UnsignedShort )
{
	theAddresses.push_back( std::make_pair( (const Transport *)this, ip ) );
	return TRUE;
}
Bool Transport::queueSend( UnsignedInt addr, UnsignedShort, const UnsignedByte *buf, Int len )
{
	check( len >= 1 && len <= MAX_PACKET_SIZE, "a message longer than a packet" );
	theLongestPacket = max( theLongestPacket, len );
	std::pair< Int, double > &kind = theLengths[ ( (const LANMessage *)buf )->LANMessageType ];
	++kind.first;
	kind.second += len;
	Packet packet;
	packet.from = 0;
	for (size_t i = 0; i < theAddresses.size(); ++i)
		if (theAddresses[ i ].first == this)
			packet.from = theAddresses[ i ].second;
	packet.to = addr;
	packet.bytes.assign( (const char *)buf, len );
	theWire.push_back( packet );
	return TRUE;
}

/// one PC in the network
struct Station
{
	LANAPI *lan;
	UnsignedInt ip;
	Bool buttonPushed;
	Bool started;									///< the start came and the match was handed over
	AsciiString handedOver;				///< the hand-over's file, "game="
	Int handOvers;
	Int engineMode;								///< -parallelengine on this PC, -1 for none
	Station() : lan( NULL ), ip( 0 ), buttonPushed( FALSE ), started( FALSE ), handOvers( 0 ), engineMode( -1 ) {}
	LANGameInfo *game( void ) { return lan->GetMyGame(); }
};
static std::vector< Station * > theStations;
static Station *theSitting = NULL;		///< whose code runs now

/// the globals of one PC's program
static void sitAt( Station &station )
{
	if (theSitting)
		theSitting->buttonPushed = LANbuttonPushed;
	theSitting = &station;
	TheLAN = station.lan;
	LANbuttonPushed = station.buttonPushed;
	TheWritableGlobalData->m_parallelEngineMode = station.engineMode;
}

/// GameEngine_handOverNetworkGame (GameEngine.cpp), less the file and the other program
Bool GameEngine_handOverNetworkGame( LANGameInfo *lan, UnsignedInt localIP )
{
	const MapMetaData *md = lan != NULL ? TheMapCache->findMap( lan->getMap() ) : NULL;
	check( localIP == theSitting->ip, "the hand-over has another PC's address" );
	++theSitting->handOvers;
	theSitting->started = TRUE;
	if (GameEngine_bigMapPlaysThirtySteps( md ))
	{
		lan->fillWithComputers( md->m_numPlayers );
		if (lan->amIHost())
			lan->setParallelEngine( GameInfo_chooseParallelEngine( lan ) );
	}
	theSitting->handedOver = GameInfoToReplayString( lan );
	return TRUE;		// a small map's match starts in the same program; here its string is all we want of it too
}

/// everything on the wire to whom it is for, and what they answer; `lost` of a hundred packets never arrive
static void deliver( Int lost = 0 )
{
	for (Int rounds = 0; !theWire.empty() && rounds < 50; ++rounds)
	{
		std::vector< Packet > now;
		now.swap( theWire );
		for (size_t p = 0; p < now.size(); ++p)
			for (size_t s = 0; s < theStations.size(); ++s)
			{
				Station &station = *theStations[ s ];
				if (now[ p ].from == station.ip || ( now[ p ].to != station.ip && now[ p ].to != INADDR_BROADCAST ))
					continue;
				if (lost > 0 && dice( 100 ) < lost)
					continue;
				sitAt( station );
				TransportMessage &in = station.lan->m_transport->m_inBuffer[ 0 ];
				memset( in.data, 0xEE, sizeof( in.data ) );		// what an earlier packet left there is no nought
				memcpy( in.data, now[ p ].bytes.data(), now[ p ].bytes.size() );
				in.length = (Int)now[ p ].bytes.size();
				in.addr = now[ p ].from;
				station.lan->m_lastUpdate = 0;
				station.lan->m_lastResendTime = Clock_Milliseconds();
				station.lan->update();
				in.length = 0;
			}
	}
	check( theWire.empty(), "the PCs never stop answering each other" );
}

static Station &addStation( const char *name, UnsignedInt ip )
{
	Station *station = new Station;
	station->ip = ip;
	station->lan = new LANAPI;
	theStations.push_back( station );
	sitAt( *station );
	station->lan->init();
	station->lan->SetLocalIP( ip );
	station->lan->m_name.translate( AsciiString( name ) );
	return *station;
}

static void sendOptions( Station &host )
{
	sitAt( host );
	const AsciiString options = GenerateGameOptionsString();
	check( options.isNotEmpty(), "the room's options do not fit into a packet" );
	host.lan->RequestGameOptions( options, TRUE );
}

/// LanMapSelectMenu.cpp's OK, and PostToLanGameOptions( SEND_GAME_OPTS )
static void pickMap( Station &host, const char *map )
{
	sitAt( host );
	LANGameInfo *game = host.game();
	const MapMetaData *md = TheMapCache->findMap( map );
	game->setMap( map );
	game->getSlot( 0 )->setMapAvailability( TRUE );
	game->setMapCRC( md->m_CRC );
	game->setMapSize( md->m_filesize );
	game->resetStartSpots();
	game->adjustSlotsForMap();
	game->resetAccepted();
	for (Int i = 0; i < game->getSlotCount(); ++i)
		game->getSlot( i )->setStartPos( -1 );
	sendOptions( host );
}

static void openRoom( Station &host, const char *map )
{
	sitAt( host );
	thePreferredMap = map;
	host.lan->RequestGameCreate( UnicodeString( u"" ), FALSE );
	LANbuttonPushed = FALSE;		// LanGameOptionsMenuInit, the host's part
	LANGameInfo *game = host.game();
	const MapMetaData *md = TheMapCache->findMap( map );
	game->getSlot( 0 )->setNATBehavior( FirewallHelperClass::FIREWALL_TYPE_SIMPLE );
	game->setMap( map );
	game->getSlot( 0 )->setMapAvailability( TRUE );
	game->setMapCRC( md->m_CRC );
	game->setMapSize( md->m_filesize );
	game->adjustSlotsForMap();
	sendOptions( host );
	host.lan->RequestGameAnnounce();
	deliver();
}

static void join( Station &guest, Station &host )
{
	sitAt( host );
	host.lan->RequestGameAnnounce();
	deliver();
	sitAt( guest );
	LANGameInfo *listed = guest.lan->LookupGame( host.game()->getName() );
	if (!check( listed != NULL, "the guest does not see the room" ))
		return;
	check( listed->getSlotCount() == host.game()->getSlotCount(), "the lobby's list has the room with another number of seats" );
	guest.lan->RequestGameJoin( listed );
	deliver();
	sitAt( guest );
	LANbuttonPushed = FALSE;		// LanGameOptionsMenuInit, the guest's part
	if (!check( guest.game() != NULL, "the guest was not let in" ))
		return;
	guest.game()->setMapCRC( guest.game()->getMapCRC() );
	guest.game()->setMapSize( guest.game()->getMapSize() );
	guest.lan->RequestHasMap();
	sitAt( guest );
	deliver();
	sendOptions( host );
	deliver();
}

/// the same room on two PCs; a guest's own copy of whether somebody has accepted may lag behind
static Bool sameRoom( LANGameInfo *a, LANGameInfo *b, Bool openIsClosed = FALSE )
{
	if (a->getSlotCount() != b->getSlotCount() || a->getMap().compare( b->getMap() ) != 0 || a->getMapCRC() != b->getMapCRC()
		|| a->getSeed() != b->getSeed() || a->getParallelEngine() != b->getParallelEngine() || a->getRulesGeneration() != b->getRulesGeneration()
		|| a->getFillWithComputers() != b->getFillWithComputers())
		return FALSE;
	const Bool namesCut = GameInfoToAsciiString( a ).getLength() > m_lanMaxOptionsLength - 40;		// a full packet shortens them, as ever
	for (Int i = 0; i < a->getSlotCount(); ++i)
	{
		const GameSlot *x = a->getConstSlot( i ), *y = b->getConstSlot( i );
		SlotState stateX = x->getState(), stateY = y->getState();
		if (openIsClosed && stateX == SLOT_OPEN)
			stateX = SLOT_CLOSED;
		if (openIsClosed && stateY == SLOT_OPEN)
			stateY = SLOT_CLOSED;
		if (stateX != stateY || x->getColor() != y->getColor() || x->getPlayerTemplate() != y->getPlayerTemplate() || x->getStartPos() != y->getStartPos()
			|| x->getTeamNumber() != y->getTeamNumber() || x->getHandicap() != y->getHandicap() || x->getAIPersonality() != y->getAIPersonality()
			|| x->getIP() != y->getIP() || ( x->isHuman() && x->getName().compare( y->getName() ) != 0
				&& !( namesCut && y->getName().getLength() > 0 && memcmp( x->getName().str(), y->getName().str(), y->getName().getLength() * sizeof( WideChar ) ) == 0 ) ))
		{
			printf( "  seat %d: %s | %s\n", i, seatWords( x ).c_str(), seatWords( y ).c_str() );
			return FALSE;
		}
	}
	return TRUE;
}

static void everybodySees( const char *what )
{
	theStep = what;
	for (size_t s = 1; s < theStations.size(); ++s)
		if (theStations[ s ]->game() != NULL)
			check( sameRoom( theStations[ 0 ]->game(), theStations[ s ]->game() ), "a guest sees another room than the host's" );
}

/// people sit where they sat, and nobody but computers behind the eight
static void checkSeats( LANGameInfo *game, const std::vector< UnsignedInt > &people, Int seats, const char *what )
{
	theStep = what;
	check( game->getSlotCount() == seats, "wrong number of seats" );
	for (Int i = 0; i < MAX_SLOTS; ++i)
		check( ( game->getConstSlot( i )->isHuman() ? game->getConstSlot( i )->getIP() : 0 ) == people[ i ], "somebody was moved or thrown out" );
	for (Int i = MAX_SLOTS; i < game->getSlotCount(); ++i)
		check( game->getConstSlot( i )->isAI() || game->getConstSlot( i )->getState() == SLOT_CLOSED, "a seat behind the eight is neither closed nor a computer's" );
}

static std::vector< UnsignedInt > peopleIn( LANGameInfo *game )
{
	std::vector< UnsignedInt > people;
	for (Int i = 0; i < MAX_SLOTS; ++i)
		people.push_back( game->getConstSlot( i )->isHuman() ? game->getConstSlot( i )->getIP() : 0 );
	return people;
}

/// the seat list of a hand-over read by generals30.exe's part of the code, against the room it came from
static void checkMatch( Station &station, LANGameInfo *room )
{
	Station thirty;
	thirty.ip = station.ip;
	thirty.lan = new LANAPI;
	sitAt( thirty );
	check( thirty.lan->StartHandedOverGame( station.handedOver, station.ip ), "the 30-step program could not read the match, or is not in it" );
	LANGameInfo *match = thirty.lan->GetMyGame();
	if (match != NULL)
	{
		check( match->getSlotCount() == MAX_GAME_SLOTS, "the match has not all seats" );
		for (Int i = 0; i < room->getSlotCount(); ++i)
		{
			const GameSlot *x = room->getConstSlot( i ), *y = match->getConstSlot( i );
			const Bool xClosed = !x->isOccupied(), yClosed = !y->isOccupied();
			check( xClosed == yClosed && ( xClosed || ( x->getState() == y->getState() && x->getColor() == y->getColor() && x->getPlayerTemplate() == y->getPlayerTemplate()
				&& x->getStartPos() == y->getStartPos() && x->getTeamNumber() == y->getTeamNumber() && x->getHandicap() == y->getHandicap()
				&& x->getAIPersonality() == y->getAIPersonality() && x->getIP() == y->getIP() ) ), "a seat reached the match changed" );
		}
		check( match->getParallelEngine() == ( match->getNumNonObserverPlayers() > PARALLEL_ENGINE_ABOVE_PLAYERS ? 1 : 0 ), "the wrong engine for so many players" );
	}
	sitAt( station );
	theWire.clear();
}

/// Start, as StartPressed (LanGameOptionsMenu.cpp) ends: the open rows close on the host's PC, and the start goes out
static void startMatch( Station &host, Bool lastOptionsLost )
{
	sitAt( host );
	LANGameInfo *game = host.game();
	for (Int i = 0; i < MAX_SLOTS; ++i)
	{
		if (game->getSlot( i )->isOpen())
			game->getSlot( i )->setState( SLOT_CLOSED );
		game->getSlot( i )->setAccept();		// Start does nothing before everybody has
	}
	host.lan->RequestGameOptions( GenerateGameOptionsString(), TRUE );
	if (lastOptionsLost)
		theWire.clear();
	host.lan->RequestGameStart();
	// the wire may bring a packet twice
	const std::vector< Packet > once = theWire;
	deliver();
	theWire = once;
	deliver();
	sitAt( host );
}

static void checkStart( const char *what, Bool big )
{
	theStep = what;
	Station &host = *theStations[ 0 ];
	check( host.started, "the host did not start" );
	for (size_t s = 1; s < theStations.size(); ++s)
	{
		Station &guest = *theStations[ s ];
		if (guest.game() == NULL)
			continue;
		check( guest.started, "a guest did not start" );
		if (!check( guest.handedOver.compare( host.handedOver ) == 0, "a guest goes into another match than the host" ) && theFailures < 3)
			printf( "  host  %s\n  guest %s\n", host.handedOver.str(), guest.handedOver.str() );
	}
	if (big)
		for (size_t s = 0; s < theStations.size(); ++s)
			if (theStations[ s ]->game() != NULL)
				checkMatch( *theStations[ s ], host.game() );
	for (size_t s = 0; s < theStations.size(); ++s)
	{
		theStations[ s ]->started = FALSE;
		theStations[ s ]->handedOver.clear();
	}
}

static void guestAsks( Station &guest, const char *what, Int value )
{
	sitAt( guest );
	AsciiString request;
	request.format( "%s=%d", what, value );
	guest.lan->RequestGameOptions( request, TRUE );
	deliver();
}

/// a guest who knows the host's address, to a room called out in the network and to one that is for such guests only
static void joinByAddress( Bool directConnect )
{
	theStations.clear();
	Station &host = addStation( "Host", directConnect ? 0xC0A80201u : 0xC0A80301u );
	Station &guest = addStation( "Guest", directConnect ? 0xC0A80202u : 0xC0A80302u );
	Station &other = addStation( "Other", directConnect ? 0xC0A80203u : 0xC0A80303u );
	sitAt( host );
	thePreferredMap = MAP_HUNDRED;
	host.lan->RequestGameCreate( UnicodeString( u"" ), directConnect );
	LANbuttonPushed = FALSE;
	LANGameInfo *game = host.game();
	game->getSlot( 0 )->setNATBehavior( FirewallHelperClass::FIREWALL_TYPE_SIMPLE );
	pickMap( host, MAP_HUNDRED );
	for (Int i = MAX_SLOTS; i < game->getSlotCount(); ++i)
	{
		game->getSlot( i )->setState( SLOT_MED_AI );
		game->getSlot( i )->setStartPos( i );
	}
	sendOptions( host );
	theWire.clear();		// nobody heard it: the guest has the address only
	Station *const asking[] = { &guest, &other };
	for (Int g = 0; g < 2; ++g)
	{
		sitAt( *asking[ g ] );
		asking[ g ]->lan->RequestGameJoinDirectConnect( host.ip );
		deliver();
		sitAt( *asking[ g ] );
		LANbuttonPushed = FALSE;
		if (!check( asking[ g ]->game() != NULL, "a guest who knows the address was not let in" ))
			return;
		asking[ g ]->game()->setMapCRC( asking[ g ]->game()->getMapCRC() );
		asking[ g ]->game()->setMapSize( asking[ g ]->game()->getMapSize() );
		sendOptions( host );
		deliver();
		everybodySees( directConnect ? "in by the address, a room for such guests" : "in by the address" );
		check( asking[ g ]->game()->getSlotCount() == MAX_GAME_SLOTS, "wrong number of seats" );
	}
	startMatch( host, TRUE );
	checkStart( "the start of a room joined by address", TRUE );
}

static int room( Int drawnRooms )
{
	Station &host = addStation( "Host", 0xC0A80101u );
	Station &one = addStation( "GuestOne", 0xC0A80102u );
	Station &two = addStation( "GuestTwo", 0xC0A80103u );
	Station &three = addStation( "GuestThree", 0xC0A80104u );

	fullest( "92 computers: team, spot, colour each:", FALSE, FALSE, FALSE, FALSE );
	fullest( "and a level and an army each:", TRUE, TRUE, FALSE, FALSE );
	fullest( "and a handicap each:", TRUE, TRUE, TRUE, FALSE );
	fullest( "and a list of armies of its own each:", TRUE, TRUE, TRUE, TRUE );

	// a small map: eight seats, and the string as it always was
	openRoom( host, MAP_SIX );
	join( one, host );
	everybodySees( "a small map" );
	LANGameInfo *game = host.game();
	std::vector< UnsignedInt > people = peopleIn( game );
	check( people[ 0 ] == host.ip && people[ 1 ] == one.ip, "the guest has no seat" );
	checkSeats( game, people, MAX_SLOTS, "a small map" );
	check( strstr( GameInfoToAsciiString( game ).str(), "XS=" ) == NULL, "a room of eight has the new field" );

	// the big map
	pickMap( host, MAP_HUNDRED );
	deliver();
	everybodySees( "the map of a hundred" );
	checkSeats( game, people, MAX_GAME_SLOTS, "the map of a hundred" );
	checkSeats( one.game(), people, MAX_GAME_SLOTS, "the map of a hundred, as the guest has it" );
	check( game->getSlot( 7 )->isOpen(), "the network's rows are not open on a big map" );
	printf( "all closed behind the eight   %4d letters\n", GameInfoToAsciiString( game ).getLength() );

	// a second guest joins the big room
	join( two, host );
	everybodySees( "a guest joins the big room" );
	people = peopleIn( game );
	check( people[ 2 ] == two.ip, "the second guest has no seat" );

	// "Fill all seats", then two teams, then everybody on a spot of his own
	for (Int i = MAX_SLOTS; i < game->getSlotCount(); ++i)
		game->getSlot( i )->setState( SLOT_BRUTAL_AI );
	game->resetAccepted();
	sendOptions( host );
	deliver();
	everybodySees( "ninety-two hard computers" );
	check( game->getParallelEngine() == 1 && one.game()->getParallelEngine() == 1, "a full room is not the parallel engine's" );
	printf( "ninety-two hard computers     %4d letters  %s\n", GameInfoToAsciiString( game ).getLength(), GameInfoToAsciiString( game ).str() );
	for (Int i = 0; i < game->getSlotCount(); ++i)
		if (game->getSlot( i )->isOccupied())
			game->getSlot( i )->setTeamNumber( i < 50 ? 0 : 1 );
	sendOptions( host );
	deliver();
	everybodySees( "two teams" );
	printf( "two teams of fifty            %4d letters  %s\n", GameInfoToAsciiString( game ).getLength(), strstr( GameInfoToAsciiString( game ).str(), "XS=" ) );
	for (Int i = 0; i < game->getSlotCount(); ++i)
		if (game->getSlot( i )->isOccupied())
			game->getSlot( i )->setStartPos( ( i * 37 + 11 ) % 100 );
	sendOptions( host );
	deliver();
	everybodySees( "every start spot chosen" );
	printf( "and every start spot chosen   %4d letters  %s\n", GameInfoToAsciiString( game ).getLength(), strstr( GameInfoToAsciiString( game ).str(), "XS=" ) );

	// a word of chat goes through as it was said, and leaves the seats alone
	theStep = "chat";
	sitAt( one );
	one.lan->RequestChat( UnicodeString( u"a hundred letters: 0123456789012345678901234567890123456789012345678901234567890123456789012345678901" ), LANAPIInterface::LANCHAT_NORMAL );
	deliver();
	everybodySees( "chat" );

	// a guest asks for what lies past the eighth, and for what a computer has
	theStep = "a guest's own choices";
	game->getSlot( 20 )->setStartPos( -1 );
	const Int spotFree = ( 20 * 37 + 11 ) % 100;
	guestAsks( one, "StartPos", spotFree );
	check( game->getSlot( 1 )->getStartPos() == spotFree, "a guest cannot have a free start spot of the big map" );
	guestAsks( one, "StartPos", game->getSlot( 30 )->getStartPos() );
	check( game->getSlot( 1 )->getStartPos() == spotFree, "a guest got a start spot a computer has" );
	guestAsks( one, "StartPos", 100 );
	check( game->getSlot( 1 )->getStartPos() == spotFree, "a guest got a start spot the map does not have" );
	guestAsks( one, "Team", 33 );
	check( game->getSlot( 1 )->getTeamNumber() == 33, "a guest cannot have a team the box offers" );
	guestAsks( one, "Team", 50 );
	check( game->getSlot( 1 )->getTeamNumber() == 33, "a guest got a team the box does not offer" );
	game->getSlot( 40 )->setColor( 20 );
	guestAsks( one, "Color", 20 );
	check( game->getSlot( 1 )->getColor() != 20, "a guest got a colour a computer has" );
	guestAsks( one, "Color", 21 );
	check( game->getSlot( 1 )->getColor() == 21, "a guest cannot have a free colour" );
	sendOptions( host );
	deliver();
	everybodySees( "a guest's own choices" );

	// the start from the full room, with the last options lost
	startMatch( host, TRUE );
	checkStart( "the start of a full room", TRUE );
	check( host.handOvers == 1, "the host started twice" );

	// smaller maps, and back
	pickMap( host, MAP_SIXTYFOUR );
	deliver();
	everybodySees( "from a hundred to sixty-four" );
	people = peopleIn( game );
	checkSeats( game, people, MAX_GAME_SLOTS, "from a hundred to sixty-four" );
	check( people[ 0 ] == host.ip && people[ 1 ] == one.ip && people[ 2 ] == two.ip, "somebody was moved" );
	check( game->getSlot( 63 )->isAI() && !game->getSlot( 64 )->isAI(), "the computers do not end with the map's start spots" );
	check( game->getNumPlayers() <= 64, "more players than start spots" );
	pickMap( host, MAP_SIXTEEN );
	deliver();
	everybodySees( "to sixteen" );
	checkSeats( game, people, MAX_GAME_SLOTS, "to sixteen" );
	check( game->getSlot( 15 )->isAI() && !game->getSlot( 16 )->isAI(), "the computers do not end with the map's start spots" );
	startMatch( host, TRUE );
	checkStart( "a match for sixteen, in the same program", FALSE );
	pickMap( host, MAP_EIGHT );
	deliver();
	everybodySees( "back to a small map" );
	checkSeats( game, people, MAX_SLOTS, "back to a small map" );
	checkSeats( one.game(), people, MAX_SLOTS, "back to a small map, as the guest has it" );
	check( game->getSlot( 1 )->getColor() == -1 && game->getSlot( 1 )->getTeamNumber() == -1, "a colour or team the small room does not list stays" );
	check( strstr( GameInfoToAsciiString( game ).str(), "XS=" ) == NULL, "a room of eight has the new field" );
	startMatch( host, TRUE );
	checkStart( "a match on a small map", FALSE );
	pickMap( host, MAP_HUNDRED );
	deliver();
	everybodySees( "and to the big one again" );
	checkSeats( game, people, MAX_GAME_SLOTS, "and to the big one again" );
	check( game->getNumPlayers() == 3, "computers of an earlier map came back" );

	// a third guest, now that rows are open again; one leaves, his row is open for the next
	join( three, host );
	everybodySees( "a third guest" );
	check( game->getSlot( 3 )->isHuman(), "the third guest has no seat" );

	// "Fill up" with open rows, the last options lost: every PC the same hundred
	game->setFillWithComputers( GameInfo::FILL_HARD );
	game->getSlot( 9 )->setState( SLOT_EASY_AI );
	game->getSlot( 9 )->setStartPos( 44 );
	sendOptions( host );
	deliver();
	everybodySees( "fill up" );
	startMatch( host, TRUE );
	checkStart( "the start with fill up", TRUE );
	check( game->getNumPlayers() == 100, "fill up did not fill" );
	check( game->getSlot( 9 )->getState() == SLOT_EASY_AI && game->getSlot( 9 )->getStartPos() == 44, "fill up took a seat the host had chosen" );
	game->setFillWithComputers( GameInfo::FILL_OFF );

	// a guest whose program has -parallelengine 0 goes into the host's engine all the same
	one.engineMode = 0;
	startMatch( host, FALSE );
	checkStart( "a guest with a switch of his own", TRUE );
	one.engineMode = -1;

	// rooms drawn at random, some of the options lost: the start puts everybody right
	Int longest = 0, refused = 0;
	for (Int round = 0; round < drawnRooms; ++round)
	{
		for (size_t s = 1; s < theStations.size(); ++s)		// or the host takes them for gone after eighty seconds
		{
			sitAt( *theStations[ s ] );
			theStations[ s ]->lan->RequestGameOptions( "HELLO", FALSE );
		}
		deliver();
		sitAt( host );
		static const char *const MAPS[] = { MAP_SIX, MAP_EIGHT, MAP_SIXTEEN, MAP_SIXTYFOUR, MAP_HUNDRED, MAP_HUNDRED };
		const char *map = MAPS[ dice( 6 ) ];
		pickMap( host, map );
		const Int spots = TheMapCache->findMap( map )->m_numPlayers;
		people = peopleIn( game );
		std::set< Int > spotsTaken, colorsTaken;
		for (Int i = 1; i < game->getSlotCount(); ++i)
		{
			GameSlot *slot = game->getSlot( i );
			if (slot->isHuman())
				continue;
			if (i >= spots && i >= MAX_SLOTS)
				break;
			if (dice( 3 ) == 0)
			{
				slot->setState( i < MAX_SLOTS && dice( 2 ) ? SLOT_OPEN : SLOT_CLOSED );
				continue;
			}
			drawComputer( slot, game->getSlotCount() / 2 );
			// as the room has it: a spot and a colour once, and a list of armies is rare
			if (slot->getStartPos() >= spots || !spotsTaken.insert( slot->getStartPos() ).second)
				slot->setStartPos( -1 );
			if (!colorsTaken.insert( slot->getColor() ).second)
				slot->setColor( -1 );
			if (slot->getPlayerTemplate() < PLAYERTEMPLATE_RANDOM_POOL && dice( 8 ))
				slot->setPlayerTemplate( dice( ARMIES ) );
		}
		if (GameInfoToAsciiString( game ).isEmpty())
		{
			++refused;
			continue;
		}
		sendOptions( host );
		longest = max( longest, GameInfoToAsciiString( game ).getLength() );
		theStep = "a room drawn at random";
		checkSeats( game, people, spots > MAX_SLOTS ? (Int)MAX_GAME_SLOTS : (Int)MAX_SLOTS, "a room drawn at random" );
		deliver( round % 2 ? 50 : 0 );
		if (round % 2 == 0)
			everybodySees( "a room drawn at random" );
		startMatch( host, TRUE );
		checkStart( "the start of a room drawn at random", spots >= CLASSICPLUS_BIG_MAP_START_SPOTS );
	}
	printf( "%d rooms drawn at random, four people in them: the longest options have %d letters of %d, %d did not fit; the longest packet %d bytes\n", drawnRooms, longest,
		(Int)m_lanMaxOptionsLength, refused, theLongestPacket );

	// few players on a big map, far out on it: the hand-over names eight seats, and what is in them stays as chosen
	pickMap( host, MAP_HUNDRED );
	game->getSlot( 1 )->setStartPos( 77 );
	game->getSlot( 1 )->setTeamNumber( 33 );
	game->getSlot( 1 )->setColor( 20 );
	game->getSlot( 5 )->setState( SLOT_EASY_AI );
	game->getSlot( 5 )->setStartPos( 99 );
	game->getSlot( 5 )->setTeamNumber( 49 );
	game->getSlot( 5 )->setColor( 31 );
	sendOptions( host );
	deliver();
	everybodySees( "few players on a big map" );
	startMatch( host, TRUE );
	checkStart( "the start of few players on a big map", TRUE );

	// a room whose options fill the packet to the brim is full for one more, and goes on for those who are in
	theStep = "a full packet";
	pickMap( host, MAP_HUNDRED );
	deliver();
	sitAt( three );
	three.lan->RequestGameLeave();
	three.lan->m_pendingAction = LANAPI::ACT_NONE;
	three.lan->m_currentGame = NULL;
	three.lan->m_inLobby = TRUE;
	deliver();
	sitAt( host );
	check( game->getSlot( 3 )->isOpen(), "the row of somebody who left is not open" );
	for (Int i = MAX_SLOTS; i < game->getSlotCount(); ++i)
	{
		GameSlot *slot = game->getSlot( i );
		const GameSlot was = *slot;
		slot->setState( SLOT_BRUTAL_AI );
		slot->setPlayerTemplate( PLAYERTEMPLATE_RANDOM_POOL - 0x30000000 - i );
		if (GameInfoToAsciiString( game ).isEmpty())
		{
			*slot = was;		// taken back, as the room does it; a closed seat between two computers may take more letters than what was there
			break;
		}
	}
	check( GameInfoToAsciiString( game ).getLength() > m_lanMaxOptionsLength - 20, "the packet is not full" );
	sendOptions( host );
	deliver();
	everybodySees( "a full packet" );
	sitAt( host );
	host.lan->RequestGameAnnounce();
	deliver();
	sitAt( three );
	three.lan->RequestGameJoin( three.lan->LookupGame( game->getName() ) );
	deliver();
	check( three.game() == NULL && game->getSlot( 3 )->isOpen(), "somebody was let into a room that has no letters for him" );
	three.lan->m_pendingAction = LANAPI::ACT_NONE;
	sendOptions( host );
	deliver();
	everybodySees( "a full packet, and somebody asked" );
	pickMap( host, MAP_HUNDRED );
	for (Int i = MAX_SLOTS; i < game->getSlotCount(); ++i)
		game->getSlot( i )->setState( SLOT_BRUTAL_AI );
	for (Int i = MAX_SLOTS; i < game->getSlotCount(); ++i)
		game->getSlot( i )->setPlayerTemplate( PLAYERTEMPLATE_RANDOM );
	sendOptions( host );
	deliver();
	join( three, host );
	everybodySees( "and in again when there is room" );
	check( game->getSlot( 3 )->isHuman(), "nobody can come in any more" );

	// one leaves; the host's start without him is no start for him
	theStep = "somebody thrown out at the start";
	pickMap( host, MAP_HUNDRED );
	deliver();
	sitAt( host );
	game->getSlot( 2 )->setState( SLOT_CLOSED );
	const Int before = two.handOvers;
	startMatch( host, TRUE );
	check( two.handOvers == before, "a guest who is not in the host's list started" );
	check( one.started && three.started, "the others did not start" );

	joinByAddress( FALSE );
	joinByAddress( TRUE );

	for (std::map< Int, std::pair< Int, double > >::const_iterator it = theLengths.begin(); it != theLengths.end(); ++it)
		printf( "  message kind %2d: %6d sent, %4.0f bytes each\n", it->first, it->second.first, it->second.second / it->second.first );
	for (std::map< std::string, int >::const_iterator it = theFailed.begin(); it != theFailed.end(); ++it)
		printf( "  %d times: %s\n", it->second, it->first.c_str() );
	printf( "%d checks, %d failures\n", theChecks, theFailures );
	return theFailures == 0 ? 0 : 1;
}
#endif

int main( int argc, char *argv[] )
{
	setvbuf( stdout, NULL, _IOLBF, 1 << 16 );		// what was said last is seen, whatever comes after
	standUp();
	if (argc == 3 && strcmp( argv[ 1 ], "write" ) == 0)
		return writeStrings( argv[ 2 ] );
	if (argc == 3 && strcmp( argv[ 1 ], "read" ) == 0)
		return readStrings( argv[ 2 ] );
#ifndef OLD_TREE
	if (argc >= 2 && strcmp( argv[ 1 ], "room" ) == 0)
		return room( argc > 2 ? atoi( argv[ 2 ] ) : 3000 );
#endif
	printf( "lan_room_test room [N] | write FILE | read FILE\n" );
	return 2;
}
