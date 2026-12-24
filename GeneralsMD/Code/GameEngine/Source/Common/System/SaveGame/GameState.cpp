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

// FILE: GameState.cpp ////////////////////////////////////////////////////////////////////////////
// Author: Colin Day, September 2002
// Desc:   Game state singleton from which to load and save the game state
///////////////////////////////////////////////////////////////////////////////////////////////////

// INCLUDES ///////////////////////////////////////////////////////////////////////////////////////
#include "PreRTS.h"
#include <typeinfo>
#include "Lib/Clock.h"	// 2026-11-23 (Multi-Core 1): the rewind point timings
#include <map>
#include <deque>		// (Multi-Core 4) the rewind points' writer thread
#include <thread>
#include <mutex>
#include <condition_variable>
#include <functional>
#include <memory>
#include <atomic>		// (Multi-Core 32) the split pathfinder parts
#include <string>
#include <algorithm>		// (Multi-Core 5) std::stable_partition
#include <unordered_map>		// (Multi-Core 9) the rewind points kept in memory
#include <set>
#include "LZ4/lz4.h"		// (Multi-Core 6) the rewind points' files, packed (Libraries/Source/Compression/LZ4)
#include "Zstd/zstd.h"		// 2026-12-01: a quick save loaded as a rewind point (QuickSaves.h)
#include "zhio.h"
#include "Common/file.h"
#include "Common/FileSystem.h"
#include "Common/GameEngine.h"
#include "Common/GameState.h"
#include "GameLogic/AI.h"
#include "GameLogic/AIPathfind.h"
#include "Common/GameStateMap.h"
#include "Common/LocalFileSystem.h"
#include "Common/LatchRestore.h"
#include "Common/MapObject.h"
#include "Common/PlayerList.h"
#include "Common/RandomValue.h"
#include "Common/Radar.h"
#include "Common/Recorder.h"
#include "Common/Team.h"
#include "Common/WellKnownKeys.h"
#include "Common/XferLoad.h"
#include "Common/XferSave.h"
#include "GameClient/CampaignManager.h"
#include "GameClient/GadgetListBox.h"
#include "GameClient/GameClient.h"
#include "GameClient/GameText.h"
#include "GameClient/MapUtil.h"
#include "GameClient/MessageBox.h"
#include "GameClient/InGameUI.h"
#include "GameClient/ParticleSys.h"
#include "GameClient/TerrainVisual.h"
#include "GameLogic/GameLogic.h"
#include "GameLogic/GhostObject.h"
#include "GameLogic/PartitionManager.h"
#include "GameLogic/ScriptEngine.h"
#include "GameLogic/SidesList.h"
#include "GameLogic/TerrainLogic.h"
#include "GameLogic/Weapon.h"

#ifdef _INTERNAL
// for occasional debugging...
//#pragma optimize("", off)
//#pragma MESSAGE("************************************** WARNING, optimization disabled for debugging purposes")
#endif

// PUBLIC DATA ////////////////////////////////////////////////////////////////////////////////////
GameState *TheGameState = NULL;

// PRIVATE DATA ///////////////////////////////////////////////////////////////////////////////////
static const Char *SAVE_FILE_EOF       = "SG_EOF";
static const Char *SAVE_GAME_EXTENSION = ".sav";
static const Char *ZERO_NAME_ONLY      = "00000000";
static const Int MAX_SAVE_FILE_NUMBER  =  99999999;

// The GameState block's version.  4 adds nothing to the block: it marks the build where logic went
// to 60 ticks a second, and a file written before that cannot load in this one (a mission save
// aside: SaveGameInfo::isLoadable).  The original
// game's files are 2, as were this fork's until 3 added the game speed.
static const XferVersion GAME_STATE_VERSION = 4;

///////////////////////////////////////////////////////////////////////////////////////////////////
#define GAME_STATE_BLOCK_STRING "CHUNK_GameState"  // block of save game data with game info data
#define CAMPAIGN_BLOCK_STRING "CHUNK_Campaign"		 // block of game data that has campaign info

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
SaveGameInfo::SaveGameInfo( void )
{

	date.day					= 0;
	date.dayOfWeek		= 0;
	date.hour					= 0;
	date.milliseconds = 0;
	date.minute				= 0;
	date.month				= 0;
	date.second				= 0;
	date.year					= 0;
	missionNumber			= 0;
	saveFileType			= SAVE_FILE_TYPE_NORMAL;
	framesPerSecond		= 0;
	version						= 0;

}  // end SaveGameInfo

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
SaveGameInfo::~SaveGameInfo( void )
{

}  // end ~SaveGameInfo

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Bool SaveGameInfo::isLoadable( void ) const
{

	// a newer one never gets this far: xferVersion refuses it while the header is read
	if( version >= GAME_STATE_VERSION )
		return TRUE;

	// A mission save holds only this block and the campaign's, neither of which counts frames, so
	// the one an older build or the original game wrote at a mission's start still loads.  Version
	// 2 is the first that records the file type.
	return version >= 2 && saveFileType == SAVE_FILE_TYPE_MISSION;

}  // end isLoadable

// ------------------------------------------------------------------------------------------------
/** Is this date newer than the other one passed in? */
// ------------------------------------------------------------------------------------------------
Bool SaveDate::isNewerThan( SaveDate *other )
{

	// year
	if( year > other->year )
		return TRUE;
	else if( year < other->year )
		return FALSE;
	else
	{

		// month
		if( month > other->month )
			return TRUE;
		else if( month < other->month )
			return FALSE;
		else
		{
			
			// day
			if( day > other->day )
				return TRUE;
			else if( day < other->day )
				return FALSE;
			else
			{

				// hour
				if( hour > other->hour )
					return TRUE;
				else if( hour < other->hour )
					return FALSE;
				else
				{

					// minute
					if( minute > other->minute )
						return TRUE;
					else if( minute < other->minute )
						return FALSE;
					else
					{

						// second
						if( second > other->second )
							return TRUE;
						else if( second < other->second )
							return FALSE;
						else
						{

							// millisecond
							if( milliseconds > other->milliseconds )
								return TRUE;
							else
								return FALSE;

						}  // end else

					}  // end else

				}  // end else

			}  // end else

		}  // end else

	}  // end else

}  // end isNewerThan

// ------------------------------------------------------------------------------------------------
/** Find a snapshot block info that matches the token passed in */
// ------------------------------------------------------------------------------------------------
GameState::SnapshotBlock *GameState::findBlockInfoByToken( AsciiString token, SnapshotType which )
{

	// sanity
	if( token.isEmpty() )
		return NULL;

	// (G5xx) a saved game from before the first beta has another name for the match memory's block, of 17 letters too
	if( token.getLength() == 17 && token.startsWith( "CHUNK_Pe" ) )
		token = "CHUNK_MatchMemory";

	// search for match our list
	SnapshotBlock *blockInfo;
	SnapshotBlockListIterator it;
	for( it = m_snapshotBlockList[which].begin(); it != m_snapshotBlockList[which].end(); ++it )
	{

		// get info
		blockInfo = &(*it);

		// check for match
		if( blockInfo->blockName == token )
			return blockInfo;

	}  // end for

	// not found
	return NULL;

}  // end findLexiconEntryByToken

///////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////
#if !defined(_WIN32)
#include "Lib/WideCharFns.h"

/* Off Windows the same two strings come from strftime, in whatever LC_TIME the process has - the
	 user's, once the platform layer calls setlocale(LC_TIME, "") at startup, and "C" until then.
	 strftime writes LC_TIME's codeset, which is UTF-8 in practice, while LC_CTYPE stays "C" on
	 purpose (the port's rules say why), so the bytes are decoded as UTF-8 explicitly: mbstowcs would
	 decode them by LC_CTYPE and mangle every non-ASCII month name.  Display only; nothing here
	 reaches the simulation. */
static UnicodeString formatWallClock( const WallClockTime &timeVal, const char *format )
{
	struct tm when;
	memset( &when, 0, sizeof( when ) );
	when.tm_year = timeVal.wYear - 1900;
	when.tm_mon = timeVal.wMonth - 1;
	when.tm_mday = timeVal.wDay;
	when.tm_wday = timeVal.wDayOfWeek;
	when.tm_hour = timeVal.wHour;
	when.tm_min = timeVal.wMinute;
	when.tm_sec = timeVal.wSecond;
	when.tm_isdst = -1;

	char bytes[ 256 ];
	if (strftime( bytes, sizeof( bytes ), format, &when ) == 0)
		bytes[ 0 ] = 0;
	WideChar text[ 256 ];
	WideCharFromUtf8( bytes, text, sizeof( text ) / sizeof( text[ 0 ] ) );
	UnicodeString result;
	result.set( text );
	return result;
}
#endif

/* LOCALE_USER_DEFAULT, not LOCALE_SYSTEM_DEFAULT, in both of these: the system locale is the one
	 the machine was installed with and is what non-Unicode programs get, while the user locale is the
	 one the person sitting there picked in Region settings. On a machine set up in one country and
	 used in another - which is most machines that run this game now - the dates in the replay and
	 save lists came out in a format the owner never chose. */
UnicodeString getUnicodeDateBuffer(WallClockTime timeVal)
{
#if !defined(_WIN32)
	return formatWallClock( timeVal, "%x" );	// the locale's short date, as DATE_SHORTDATE
#else
	// setup date buffer for local region date format
	#define DATE_BUFFER_SIZE 256
	OSVERSIONINFO	osvi;
	osvi.dwOSVersionInfoSize=sizeof(OSVERSIONINFO);
	UnicodeString displayDateBuffer;
	if (GetVersionEx(&osvi))
	{	//check if we're running Win9x variant since they may need different characters
		if (osvi.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS)
		{		
			char dateBuffer[ DATE_BUFFER_SIZE ];
			GetDateFormat( LOCALE_USER_DEFAULT,
										 DATE_SHORTDATE,
										 &timeVal,
										 NULL,
										 dateBuffer, sizeof(dateBuffer) );
			displayDateBuffer.translate(dateBuffer);
			return displayDateBuffer;
		}	
	}
	// WideChar, cast at the W call: the same two bytes as WCHAR on Windows.  The size is in characters,
	// as GetDateFormatW takes it; it used to be sizeof(dateBuffer), twice the buffer.
	WideChar dateBuffer[ DATE_BUFFER_SIZE ];
	GetDateFormatW( LOCALE_USER_DEFAULT,
								 DATE_SHORTDATE,
								 &timeVal,
								 NULL,
								 reinterpret_cast<LPWSTR>( dateBuffer ), DATE_BUFFER_SIZE );
	displayDateBuffer.set(dateBuffer);
	return displayDateBuffer;
	//displayDateBuffer.format( L"%ls", dateBuffer );
#endif
}															

UnicodeString getUnicodeTimeBuffer(WallClockTime timeVal) 
{
#if !defined(_WIN32)
	// The locale's own time format.  Unlike TIME_NOSECONDS below it shows seconds: strftime has no
	// "this locale's format without the seconds".
	return formatWallClock( timeVal, "%X" );
#else
	// setup time buffer for local region time format
	UnicodeString displayTimeBuffer;
	OSVERSIONINFO	osvi;
	osvi.dwOSVersionInfoSize=sizeof(OSVERSIONINFO);
	if (GetVersionEx(&osvi))
	{	//check if we're running Win9x variant since they may need different characters
		if (osvi.dwPlatformId == VER_PLATFORM_WIN32_WINDOWS)
		{		
			char timeBuffer[ DATE_BUFFER_SIZE ];
			GetTimeFormat( LOCALE_USER_DEFAULT,
										 TIME_NOSECONDS|TIME_FORCE24HOURFORMAT|TIME_NOTIMEMARKER,
										 &timeVal,
										 NULL,
										 timeBuffer, sizeof(timeBuffer) );
			displayTimeBuffer.translate(timeBuffer);
			return displayTimeBuffer;
		}
	}
	// setup time buffer for local region time format
	#define TIME_BUFFER_SIZE 256
	// As dateBuffer above: WideChar, cast at the W call, sized in characters.
	WideChar timeBuffer[ TIME_BUFFER_SIZE ];
	GetTimeFormatW( LOCALE_USER_DEFAULT,
								 TIME_NOSECONDS,
								 &timeVal,
								 NULL,
								 reinterpret_cast<LPWSTR>( timeBuffer ),
								 TIME_BUFFER_SIZE );
	displayTimeBuffer.set(timeBuffer);
	return displayTimeBuffer;
#endif
}


// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
GameState::GameState( void )
{

	m_availableGames = NULL;
	m_isInLoadGame = FALSE;

}  // end GameState

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
GameState::~GameState( void )
{

	// clear our snapshot block list
	for (Int i=0; i<SNAPSHOT_MAX; ++i)
	m_snapshotBlockList[i].clear();

	// make certain that the post process list is clean
	m_snapshotPostProcessList.clear();

	// clear any available game 
	clearAvailableGames();

}  // end ~GameState

// ------------------------------------------------------------------------------------------------
/** Init the game state subsystem */
// ------------------------------------------------------------------------------------------------
/** 2026-11-20.  Logic our own changes keep outside the objects: the Humvees' kiting and the
	* aircraft's missile counting and target claims.  Saved with the rest, so a save or a replay's
	* rewind point brings them back exactly; a save without this block loads with them empty. */
extern void AIUpdate_xferHumveeMemory( Xfer *xfer );
extern void Weapon_xferAircraftMemory( Xfer *xfer );
extern void GameLogicDispatch_xferStatics( Xfer *xfer );
extern void ScriptConditions_xferTransportStatuses( Xfer *xfer );
/// 2026-11-23 (Multi-Core 5): the match memory block's parts' time while rewind points are saved, for
/// the replay's time line (InGameUI.cpp): the Humvees, the aircraft, the groups, the statics, the transports,
/// the unit marks, the pathfind map.  Written by the one thread saving the block.
Int64 TheMatchMemoryPartTicks[ 7 ] = { 0, 0, 0, 0, 0, 0, 0 };
extern thread_local Bool TheCheckpointSaving;
static const XferVersion MATCH_MEMORY_VERSION = 5;		// (Multi-Core 5) the block's own and its parts' below
class MatchMemory : public Snapshot
{
protected:
	virtual void crc( Xfer * ) { }
	virtual void xfer( Xfer *xfer )
	{
		// 2: 2026-11-20: the unit groups and the formation counter, the waypoint path being laid,
		//    the signal clocks and the transports' unload records
		// 3: 2026-11-20: the pathfind map's unit marks and each unit's cells on it
		// 4: 2026-11-21: the pathfind map itself and its zones, exactly as they stood
		// 5: 2026-12-02: the teams' home heights, first (TeamFactory::xferHomeHeights; a replay reads them
		//    from here in the match's first save, QuickSaves.cpp)
		XferVersion currentVersion = MATCH_MEMORY_VERSION;
		XferVersion version = currentVersion;
		xfer->xferVersion( &version, currentVersion );
		const Bool timed = TheCheckpointSaving && xfer->getXferMode() == XFER_SAVE;		// (Multi-Core 5)
		Int64 at = timed ? Clock_Ticks() : 0;
		Int part = 0;
		// 2026-12-02: a load that stops in here says in which part (the home heights are -1)
		try
		{
		if( version >= 5 )
		{
			part = -1;
			TheTeamFactory->xferHomeHeights( xfer );
			part = 0;
		}
		#define MEMORY_PART_DONE() do { if( timed ) { const Int64 now = Clock_Ticks(); TheMatchMemoryPartTicks[ part ] += now - at; at = now; } ++part; } while( 0 )
		AIUpdate_xferHumveeMemory( xfer );
		MEMORY_PART_DONE();
		Weapon_xferAircraftMemory( xfer );
		MEMORY_PART_DONE();
		if( version >= 2 )
		{
			TheAI->xferGroupsForReplay( xfer );
			MEMORY_PART_DONE();
			GameLogicDispatch_xferStatics( xfer );
			MEMORY_PART_DONE();
			ScriptConditions_xferTransportStatuses( xfer );
			MEMORY_PART_DONE();
		}
		part = 5;
		if( version >= 3 )
			TheAI->pathfinder()->xferUnitMarks( xfer );
		if( timed ) { const Int64 now = Clock_Ticks(); TheMatchMemoryPartTicks[ 5 ] += now - at; at = now; }
		part = 6;
		if( version >= 4 )
			TheAI->pathfinder()->xferMapState( xfer );
		if( timed ) { const Int64 now = Clock_Ticks(); TheMatchMemoryPartTicks[ 6 ] += now - at; at = now; }
		part = 7;
		#undef MEMORY_PART_DONE
		}
		catch( ... )
		{
			static const char *const names[] = { "the home heights", "the Humvees", "the aircraft", "the groups", "the statics",
				"the transports", "the pathfind unit marks", "the pathfind map" };
			DEBUG_LOG(( "match memory block: the %s stopped in %s (version %d)\n", xfer->getXferMode() == XFER_LOAD ? "load" : "save",
				part >= -1 && part <= 6 ? names[ part + 1 ] : "its end", (Int)version ));
			throw;
		}
	}
	// last in the post-process list: every object has put itself back on the pathfind map and on its team by now
	virtual void loadPostProcess( void )
	{
		TheAI->pathfinder()->restoreMapStateAfterLoad();	// the terrain, obstacles and zones first; the marks go on top
		TheAI->pathfinder()->restoreSeaStateAfterLoad();	// (G574)
		TheAI->pathfinder()->restoreUnitMarksAfterLoad();
		TheTeamFactory->restoreTeamsAfterLoad(); TheScriptEngine->restoreObjectCountClockAfterLoad();
		TheAI->checkGroupsAfterLoad();		// (v138) whatever the load's own work took out of the saved groups, logged
		replayTrace( "LOAD %u", TheGameLogic->getFrame() );	// (v140) where each run in the replay trace starts
		TheAI->pathfinder()->traceAircraftGoals( "LOAD" );		// (2026-12-02)
	}
};
static MatchMemory TheMatchMemory;

/** 2026-11-23 (Multi-Core 5): the match memory block in the three parts a rewind point writes side by
	* side: 0 the version and the small memories, 1 the pathfind map's unit marks, 2 the pathfind map itself.
	* One after the other they are the bytes MatchMemory::xfer saves, in its order; none of them begins a
	* block the next one ends.  A save only, timed as the block is. */
static void xferMatchMemoryPartForSave( Xfer *xfer, Int part )
{
	Int64 at = Clock_Ticks();
	if( part == 0 )
	{
		XferVersion version = MATCH_MEMORY_VERSION;
		xfer->xferVersion( &version, MATCH_MEMORY_VERSION );
		TheTeamFactory->xferHomeHeights( xfer );		// (5) as MatchMemory::xfer, first
		at = Clock_Ticks();
		AIUpdate_xferHumveeMemory( xfer );
		Int64 now = Clock_Ticks(); TheMatchMemoryPartTicks[ 0 ] += now - at; at = now;
		Weapon_xferAircraftMemory( xfer );
		now = Clock_Ticks(); TheMatchMemoryPartTicks[ 1 ] += now - at; at = now;
		TheAI->xferGroupsForReplay( xfer );
		now = Clock_Ticks(); TheMatchMemoryPartTicks[ 2 ] += now - at; at = now;
		GameLogicDispatch_xferStatics( xfer );
		now = Clock_Ticks(); TheMatchMemoryPartTicks[ 3 ] += now - at; at = now;
		ScriptConditions_xferTransportStatuses( xfer );
		TheMatchMemoryPartTicks[ 4 ] += Clock_Ticks() - at;
	}
	else if( part == 1 )
	{
		TheAI->pathfinder()->xferUnitMarks( xfer );
		TheMatchMemoryPartTicks[ 5 ] += Clock_Ticks() - at;
	}
	else
	{
		TheAI->pathfinder()->xferMapState( xfer );
		TheMatchMemoryPartTicks[ 6 ] += Clock_Ticks() - at;
	}
}

void GameState::init( void )
{

	// add all the snapshot objects to our list of data blocks for save game files
	addSnapshotBlock( GAME_STATE_BLOCK_STRING,				TheGameState,							SNAPSHOT_SAVELOAD );
	addSnapshotBlock( CAMPAIGN_BLOCK_STRING,					TheCampaignManager,				SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_GameStateMap",						TheGameStateMap,					SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_TerrainLogic",						TheTerrainLogic,					SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_TeamFactory",						TheTeamFactory,						SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_Players",								ThePlayerList,						SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_GameLogic",							TheGameLogic,							SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_WeaponStore",						TheWeaponStore,						SNAPSHOT_SAVELOAD );	// absent from older saves, which load without it
	addSnapshotBlock( "CHUNK_Radar",								TheRadar,									SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_ScriptEngine",						TheScriptEngine,					SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_SidesList",							TheSidesList,							SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_TacticalView",						TheTacticalView,					SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_GameClient",							TheGameClient,						SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_InGameUI",								TheInGameUI,							SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_Partition",							ThePartitionManager,			SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_ParticleSystem",					TheParticleSystemManager,	SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_TerrainVisual",					TheTerrainVisual,					SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_GhostObject",						TheGhostObjectManager,		SNAPSHOT_SAVELOAD );
	addSnapshotBlock( "CHUNK_MatchMemory",						&TheMatchMemory,		SNAPSHOT_SAVELOAD );

	// add all the snapshot objects to our list of data blocks for deep CRCs of logic
	addSnapshotBlock( "CHUNK_TeamFactory",						TheTeamFactory,						SNAPSHOT_DEEPCRC_LOGICONLY );
	addSnapshotBlock( "CHUNK_Players",								ThePlayerList,						SNAPSHOT_DEEPCRC_LOGICONLY );
	addSnapshotBlock( "CHUNK_GameLogic",							TheGameLogic,							SNAPSHOT_DEEPCRC_LOGICONLY );
	addSnapshotBlock( "CHUNK_ScriptEngine",						TheScriptEngine,					SNAPSHOT_DEEPCRC_LOGICONLY );
	addSnapshotBlock( "CHUNK_SidesList",							TheSidesList,							SNAPSHOT_DEEPCRC_LOGICONLY );
	addSnapshotBlock( "CHUNK_Partition",							ThePartitionManager,			SNAPSHOT_DEEPCRC_LOGICONLY );

	m_isInLoadGame = FALSE;

	// (G488) a new PC has no Save folder yet: a rewind unpacks its map there (GameStateMap.cpp) and failed back to the menus without it
	if( TheLocalFileSystem != NULL && TheGlobalData != NULL )
		TheLocalFileSystem->createDirectory( getSaveDirectory() );

}  // end init

// ------------------------------------------------------------------------------------------------
/** Reset */
// ------------------------------------------------------------------------------------------------a
void GameState::reset( void )
{

	// clear the post process snapshot list
	m_snapshotPostProcessList.clear();

	// clear any available game 
	clearAvailableGames();

	m_isInLoadGame = FALSE;

}  // end reset

// ------------------------------------------------------------------------------------------------
/** Clear any available games entries */
// ------------------------------------------------------------------------------------------------
void GameState::clearAvailableGames( void )
{
	AvailableGameInfo *gameInfo;

	while( m_availableGames )
	{

		gameInfo = m_availableGames->next;
		delete m_availableGames;
		m_availableGames = gameInfo;

	}  // end while

}  // end clearAvailableGames

// ------------------------------------------------------------------------------------------------
/** Add a snapshot and block name pair to the systems used to load and save */
// ------------------------------------------------------------------------------------------------
void GameState::addSnapshotBlock( AsciiString blockName, Snapshot *snapshot, SnapshotType which )
{

	// sanity
	if( blockName.isEmpty() || snapshot == NULL )
	{

		DEBUG_CRASH(( "addSnapshotBlock: Invalid parameters\n" ));
		return;

	}  // end if

	// add to the list
	SnapshotBlock blockInfo;
	blockInfo.snapshot = snapshot;
	blockInfo.blockName = blockName;
	m_snapshotBlockList[which].push_back( blockInfo );

}  // end addSnapshotBlock

// ------------------------------------------------------------------------------------------------
/** Given the filename of a save file, find the highest filename number */
// ------------------------------------------------------------------------------------------------
static void findHighFileNumber( AsciiString filename, void *userData )
{

	// sanity
	if( filename.isEmpty() )
		return;

	// sanity check for ".sav" at the end of the filename
	if( filename.endsWithNoCase( SAVE_GAME_EXTENSION ) == FALSE )
		return;

	// strip off the extension at the end of the filename
	AsciiString nameOnly = filename;
	for( Int count = 0; count < strlen( SAVE_GAME_EXTENSION ); count++ )
		nameOnly.removeLastChar();
	
	// convert filename (which is only numbers) to a number
	Int fileNumber = atoi( nameOnly.str() );

	//
	// atoi will return zero if the string could not be converted, if the filename is
	// not literally "00000000.sav" then that means the conversion could not be done so
	// we should reject this filename from further processing
	//
	if( fileNumber == 0 && nameOnly.compare( ZERO_NAME_ONLY ) != 0 )
		return;

	// compare against the file number we're keeping tally of in the user data parameter
	Int *highFileNumber = (Int *)userData;
	if( fileNumber >= *highFileNumber )
		*highFileNumber = fileNumber;

}  // end findHighFileNumber

// ------------------------------------------------------------------------------------------------
/** Given the save files on disk, find the "next" filename to use when saving a game */
// ------------------------------------------------------------------------------------------------
AsciiString GameState::findNextSaveFilename( UnicodeString desc )
{
// works, but needs approval from mgmt (srj)
	// GS activating for patch
#define COCKBEER_DONT_USE_NORMAL_FILE_NAMES_THANKS
#ifdef USE_NORMAL_FILE_NAMES_THANKS

	Int i;
	AsciiString adesc;
	for (i = 0; i < desc.getLength(); ++i)
	{
		char c = (char)desc.getCharAt(i);
		if (isalnum(c))
			adesc.concat(c);
		else
			adesc.concat('_');
	}

	for (i = 1; i <= 9999; ++i)
	{
		AsciiString leaf;
		leaf.format("%s_%04d%s", adesc.str(), i, SAVE_GAME_EXTENSION);

		AsciiString path = getFilePathInSaveDirectory(leaf);
		if( zh_access( path.str(), 0 ) == -1 )
			return leaf;	// note that this returns the leaf, not the full path
	}
#else
	//
	// This method has code to support two modes of finding the next filename, one of
	// them starts with a filename of 00000000.sav and counts up the number looking for
	// a file that doesn't exist and therefore a filename we can use (LOWEST_NUMBER).  
	// The other method iterates all save files and returns a filename that is one larger 
	// than the largest filename number encountered (HIGHEST_NUMBER)
	//
	enum FindNextFileType { LOWEST_NUMBER = 0, HIGHEST_NUMBER = 1 };
	FindNextFileType searchType = LOWEST_NUMBER;

	if( searchType == HIGHEST_NUMBER )
	{

		// iterate all the save files in the directory and find the highest file number
		Int highFileNumber = -1;
		iterateSaveFiles( findHighFileNumber, &highFileNumber );

		// check for a filename that is too big (this is unlikely but theoretically possible)
		if( highFileNumber + 1 > MAX_SAVE_FILE_NUMBER )
			return AsciiString::TheEmptyString;

		// construct filename with a number higher than the highest one we found
		AsciiString filename;
		filename.format( "%08d%s", highFileNumber + 1, SAVE_GAME_EXTENSION );
		return filename;
				
	}  // end if
	else if( searchType == LOWEST_NUMBER )
	{
		AsciiString filename;
		AsciiString fullPath;
		Int i = 0;

		while( TRUE )
		{

			// construct filename (########.sav)
			filename.format( "%08d%s", i, SAVE_GAME_EXTENSION );

			// construct full path to file given the filename
			fullPath = getFilePathInSaveDirectory(filename);

			// if file does not exist we're all good
			if( zh_access( fullPath.str(), 0 ) == -1 )
				return filename;

			// test the text filename
			i++;

			// check for at the max limit (this is highly unlikely but possible)
			if( i > MAX_SAVE_FILE_NUMBER )
				return AsciiString::TheEmptyString;

		}  // end while

	}  // end else if
	else
	{

		DEBUG_CRASH(( "GameState::findNextSaveFilename - Unknown file search type '%d'\n", searchType ));
		return AsciiString::TheEmptyString;

	}  // end else
#endif

	// no appropriate filename could be found, return the empty string
	return AsciiString::TheEmptyString;

}  // end findNextSaveFilename

// ------------------------------------------------------------------------------------------------
/** Save the current state of the engine in a save file
	* NOTE: filename is a *filename only* */
// ------------------------------------------------------------------------------------------------
SaveCode GameState::saveGame( AsciiString filename, UnicodeString desc, 
															SaveFileType saveType, SnapshotType which )
{
	LogicThread::finishBetweenTicks();		// (G129)

	// if there is no filename, this is a new file being created, find an appropriate filename
	if( filename.isEmpty() )
		filename = findNextSaveFilename( desc );
	if( filename.isEmpty() )
	{

		DEBUG_CRASH(( "GameState::saveGame - Unable to find valid filename for save game\n" ));
		return SC_NO_FILE_AVAILABLE;

	}  // end if

	// make absolutely sure the save directory exists
	TheLocalFileSystem->createDirectory( getSaveDirectory() );

	// construct path to file
	AsciiString filepath = getFilePathInSaveDirectory(filename);

	// save description as current description in the game state
	m_gameInfo.description = desc;

	// open the save file
	XferSave xferSave;
	try {
		xferSave.open( filepath );
	} catch(...) {
		// print error message to the user
		TheInGameUI->message( "GUI:Error" );
		DEBUG_LOG(( "Error opening file '%s'\n", filepath.str() ));
		return SC_ERROR;
	}

	// save our save file type
	SaveGameInfo *gameInfo = getSaveGameInfo();
	gameInfo->saveFileType = saveType;

	// save our mission map name if applicable
	if( saveType == SAVE_FILE_TYPE_MISSION )
		gameInfo->missionMapName = TheCampaignManager->getCurrentMap();
	else
		gameInfo->missionMapName.clear();

	// set the pristine map to the current campaign map
	// this is now done during startNewGame()
//	gameInfo->pristineMapName = TheCampaignManager->getCurrentMap();

	// write the save file.  Close is in here too: it is where the bytes reach the disk, and where a
	// full disk shows.  Either failing leaves the slot's earlier save as it was.
	try
	{

		// 2026-12-04: a save is written as the replay's own saves are, every state of every machine (the
		// workers' and dozers' AI, the turrets), not only the current one.  A match loaded from it - and the replay
		// that goes on recording from it - then carries on exactly as it would have.  A load reads whichever the
		// file holds (StateMachine.cpp), so older saves still load.
		extern thread_local Bool TheStateMachineSaveAllStates;
		LatchRestore<Bool> allStates( TheStateMachineSaveAllStates, TRUE );

		// save file
		xferSaveData( &xferSave, which );
		xferSave.close();

	}  // end try
	catch( ... )
	{

		xferSave.discard();

		UnicodeString ufilepath;
		ufilepath.translate(filepath);

		UnicodeString msg;
		msg.format( TheGameText->fetch("GUI:ErrorSavingGame"), ufilepath.str() );

		MessageBoxOk(TheGameText->fetch("GUI:Error"), msg, NULL);

		return SC_ERROR;

	}  // end catch

	// print message to the user for game successfully saved
	UnicodeString msg = TheGameText->fetch( "GUI:GameSaveComplete" );
	TheInGameUI->message( msg );

	// 2026-12-03: a save made while its match is recorded keeps the replay so far beside it, so a load of it
	// goes on recording (Recorder.h)
	if( saveType == SAVE_FILE_TYPE_NORMAL && TheRecorder != NULL )
		TheRecorder->writeReplaySoFar( filepath );

	return SC_OK;

}  // end saveGame

// ------------------------------------------------------------------------------------------------
/** A mission save */
// ------------------------------------------------------------------------------------------------
SaveCode GameState::missionSave( void )
{

	// get campaign
	Campaign *campaign = TheCampaignManager->getCurrentCampaign();

	// get mission #
	Int missionNumber = TheCampaignManager->getCurrentMissionNumber() + 1;

	// format a string for the mission save description
	UnicodeString format = TheGameText->fetch( "GUI:MissionSave" );
	UnicodeString desc;
	desc.format( format, TheGameText->fetch( campaign->m_campaignNameLabel ).str(), missionNumber );

	// do an automatic mission save
	return TheGameState->saveGame( AsciiString(""), desc, SAVE_FILE_TYPE_MISSION );

}  // end missionSave

// ------------------------------------------------------------------------------------------------
/** A replay's rewind checkpoint.  saveGame without the save list: any path, no description, and
	* nothing told to the player, since one is taken every half minute of the replay. */
// ------------------------------------------------------------------------------------------------
/// 2026-11-23 (Multi-Core 1): where a rewind point's time goes, for the replay's time line (InGameUI.cpp)
Int64 TheCheckpointSerializeTicks = 0;
Int64 TheCheckpointWriteTicks = 0;
/// (Multi-Core 2) each block's share of writing the game into memory, by block, while a rewind point is saved
std::map< AsciiString, Int64 > TheCheckpointBlockTicks;
/// (Multi-Core 2) set while a rewind point is saved: Object::xfer then writes no line per object to the log
thread_local Bool TheCheckpointSaving = FALSE;	// (Multi-Core 3) one per thread
/// 2026-12-01: set while a replay's quick save is taken (QuickSaves.h): the map is named in it instead of copied
/// in (GameStateMap.cpp).  Set by the game's thread only, before the helpers are handed any block, so a plain flag.
Bool TheQuickSaveSaving = FALSE;
/// (Multi-Core 4) the saves with the objects written side by side checked against one core, and how many
/// differed (the file is then one core's, and so is every rewind point after it); the time those checks
/// took; the time the writer thread spent writing the files
Int TheParallelSaveChecks = 0;
Int TheParallelSaveMismatches = 0;
/// (Multi-Core 5) the saves compared that differed only in blocks this thread writes in both, and in which
std::map< std::string, Int > TheParallelSaveClientDifferences;
Int TheParallelSaveClientOnly = 0;
Int64 TheCheckpointCheckTicks = 0;
Int64 TheCheckpointWriterTicks = 0;
/// (Multi-Core 6) the bytes the rewind points' saves held and the bytes their files took, and how many packed
/// files did not unpack to the saved bytes (each written as saved)
/// (Multi-Core 6) the game logic block's parts' time in the rewind points' saves (GameLogic.h)
Int64 TheGameLogicSavePartTicks[ 6 ] = { 0, 0, 0, 0, 0, 0 };
double TheCheckpointSavedBytes = 0.0;
double TheCheckpointWrittenBytes = 0.0;
Int TheCheckpointUnpackDiffered = 0;
static void collectCheckpointWriterTotals( void );
static Int TheCheckpointSaves = 0;
static Bool TheParallelSaveOff = FALSE;
static std::vector< char > TheCheckpointBytes;			// kept, so their room is used again
static std::vector< char > TheCheckpointCheckBytes;
/// (Multi-Core 4) a rewind point's time stamp, read once, so the same save on one core writes the same bytes
static Bool TheCheckpointClockSet = FALSE;
static WallClockTime TheCheckpointClock;

/* 2026-11-23 (Multi-Core 4): the rewind points' files, written beside the replay while it goes on.  A
	 rewind point is saved into memory on the main thread as before, and its bytes come here; the main thread
	 waits only when sixteen are still waiting.  Each file goes down complete or not at all (XferSave::writeFile),
	 and anything that reads the folder or loads a rewind point waits for the writers first
	 (GameState::flushCheckpointWrites).
	 (Multi-Core 6) Three writer threads, and each file packed with LZ4 first: a rewind point packs about 4.4 to
	 1, so a run-through writes about 23 GB where it wrote 100.  Lossless, and checked: the packed bytes are
	 unpacked again and compared with the saved ones before the file is written, and a file that does not come
	 back the same is written as saved.  A packed file starts with CHECKPOINT_PACKED_MAGIC, which no save's first
	 bytes can be (a save starts with its first block's name, a length byte and letters). */
static const char CHECKPOINT_PACKED_MAGIC[ 8 ] = { 'Z', 'H', 'R', 'P', 'L', 'Z', '4', 1 };
/// 2026-12-01: a quick save handed to the rewind as a file of its own: its Zstandard frame behind the same header
static const char CHECKPOINT_ZSTD_MAGIC[ 8 ] = { 'Z', 'H', 'R', 'P', 'Z', 'S', 'D', 1 };
struct CheckpointPackedHeader
{
	char magic[ 8 ];
	UnsignedInt savedSize;		///< the save's bytes
	UnsignedInt packedSize;		///< the LZ4 block after this header
};

/* 2026-11-23 (Multi-Core 9): the rewind points kept in the machine's memory instead of on the disk.
	 A run-through writes 23 GB, which the SSD is better spared, and the machine has the room: each file a
	 writer made, packed or as saved, goes into a block of memory of its own under its path, byte for byte, and
	 is read, measured and deleted there as its file was.  Only while the machine keeps plenty of memory free (a
	 fifth of it, and never under 8 GB): past that a rewind point goes to the disk as before, so a long match
	 cannot push Windows into paging, which would write to the same SSD.  The blocks come straight from the
	 system (VirtualAlloc), not from the game's allocator and its lock. */
class CheckpointStore
{
public:
	static CheckpointStore &get( void )
	{
		static CheckpointStore *store = new CheckpointStore();		// never destroyed, as the writer
		return *store;
	}
	/// TRUE when the bytes are kept in memory under the path; FALSE when they are to go to the disk.  An older
	/// copy kept under the path is gone either way.
	Bool put( const AsciiString &path, const std::vector< char > &bytes )
	{
		const std::string key( path.str() );
		std::lock_guard< std::mutex > lock( m_mutex );
		dropLocked( key );
		if( bytes.empty() || !roomFor( bytes.size() ) )
			return FALSE;
		char *block = allocate( bytes.size() );
		if( block == NULL )
			return FALSE;
		memcpy( block, &bytes[ 0 ], bytes.size() );
		Block &kept = m_blocks[ key ];
		kept.data = block;
		kept.size = bytes.size();
		m_bytes += (double)bytes.size();
		if( m_bytes > m_peakBytes )
			m_peakBytes = m_bytes;
		return TRUE;
	}
	/// a writer put this path's file on the disk
	void noteOnDisk( const AsciiString &path )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		m_onDisk.insert( std::string( path.str() ) );
	}
	/// the bytes kept under the path, copied out; FALSE when they are not in memory
	Bool read( const AsciiString &path, std::vector< char > &bytes )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		std::unordered_map< std::string, Block >::const_iterator it = m_blocks.find( std::string( path.str() ) );
		if( it == m_blocks.end() )
			return FALSE;
		bytes.resize( it->second.size );
		memcpy( &bytes[ 0 ], it->second.data, it->second.size );
		return TRUE;
	}
	Bool has( const AsciiString &path )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		return m_blocks.find( std::string( path.str() ) ) != m_blocks.end();
	}
	/// the path's block freed and its note of a file taken off: what there was of each
	void drop( const AsciiString &path, Bool &wasInMemory, Bool &wasOnDisk )
	{
		const std::string key( path.str() );
		std::lock_guard< std::mutex > lock( m_mutex );
		wasInMemory = dropLocked( key );
		wasOnDisk = m_onDisk.erase( key ) > 0;
	}
	void dropAll( void )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		for( std::unordered_map< std::string, Block >::iterator it = m_blocks.begin(); it != m_blocks.end(); ++it )
			release( it->second.data, it->second.size );
		m_blocks.clear();
		m_onDisk.clear();
		m_bytes = 0.0;
	}
	void totals( UnsignedInt &count, double &bytes, double &largest )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		count = (UnsignedInt)m_blocks.size();
		bytes = m_bytes;
		largest = 0.0;
		for( std::unordered_map< std::string, Block >::const_iterator it = m_blocks.begin(); it != m_blocks.end(); ++it )
			if( (double)it->second.size > largest )
				largest = (double)it->second.size;
	}
	/// 2026-11-24: what the rewind points take in memory right now, for the advance load's screen
	double bytesNow( void )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		return m_bytes;
	}
	/// the most kept at once since the last call; the count starts again from what is kept now
	double takePeak( void )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		const double peak = m_peakBytes;
		m_peakBytes = m_bytes;
		return peak;
	}

private:
	struct Block
	{
		char *data;
		size_t size;
	};
	CheckpointStore( void ) : m_bytes( 0.0 ), m_peakBytes( 0.0 ) { }
	Bool dropLocked( const std::string &key )
	{
		std::unordered_map< std::string, Block >::iterator it = m_blocks.find( key );
		if( it == m_blocks.end() )
			return FALSE;
		release( it->second.data, it->second.size );
		m_bytes -= (double)it->second.size;
		m_blocks.erase( it );
		return TRUE;
	}
	/// room for the bytes with a fifth of the machine's memory, and at least 8 GB, still free after them
	static Bool roomFor( size_t bytes )
	{
#if defined(_WIN32)
		MEMORYSTATUSEX status;
		status.dwLength = sizeof( status );
		if( !GlobalMemoryStatusEx( &status ) )
			return FALSE;
		unsigned long long reserve = status.ullTotalPhys / 5;
		if( reserve < ( 8ull << 30 ) )
			reserve = 8ull << 30;
		return status.ullAvailPhys > reserve + (unsigned long long)bytes;
#else
		return bytes > 0;
#endif
	}
	static char *allocate( size_t bytes )
	{
#if defined(_WIN32)
		return (char *)VirtualAlloc( NULL, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE );
#else
		return (char *)::malloc( bytes );
#endif
	}
	static void release( char *block, size_t bytes )
	{
#if defined(_WIN32)
		(void)bytes;
		VirtualFree( block, 0, MEM_RELEASE );
#else
		(void)bytes;
		::free( block );
#endif
	}

	std::mutex m_mutex;
	std::unordered_map< std::string, Block > m_blocks;
	std::set< std::string > m_onDisk;
	double m_bytes;
	double m_peakBytes;
};

class CheckpointWriter
{
public:
	static CheckpointWriter &get( void )
	{
		static CheckpointWriter *writer = new CheckpointWriter();		// never destroyed: the threads sleep until the program ends
		return *writer;
	}
	/// the bytes are taken; data is left empty, or with the room of a buffer already written to use again
	void write( const AsciiString &path, std::vector< char > &data )
	{
		std::unique_lock< std::mutex > lock( m_mutex );
		m_room.wait( lock, [ this ]() { return m_jobs.size() < 16; } );
		m_jobs.push_back( Job() );
		m_jobs.back().path = path;
		m_jobs.back().data.swap( data );
		if( !m_spare.empty() )
		{
			data.swap( m_spare.back() );
			m_spare.pop_back();
		}
		m_wake.notify_one();
	}
	void flush( void )
	{
		std::unique_lock< std::mutex > lock( m_mutex );
		m_done.wait( lock, [ this ]() { return m_jobs.empty() && m_busy == 0; } );
	}
	void takeFailures( std::vector< AsciiString > &paths )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		paths.insert( paths.end(), m_failed.begin(), m_failed.end() );
		m_failed.clear();
	}
	/// the writers' own time, and (Multi-Core 6) the bytes saved and the bytes written, since the last call
	void takeTotals( Int64 &ticks, double &savedBytes, double &writtenBytes, Int &unpackedDiffered )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		ticks = m_writeTicks;
		savedBytes = m_savedBytes;
		writtenBytes = m_writtenBytes;
		unpackedDiffered = m_unpackedDiffered;
		m_writeTicks = 0;
		m_savedBytes = m_writtenBytes = 0.0;
		m_unpackedDiffered = 0;
	}
	/// (Multi-Core 9) the files kept in memory and the files written to the disk, since the last call
	void takeStoreTotals( Int &keptFiles, double &keptBytes, Int &diskFiles, double &diskBytes )
	{
		std::lock_guard< std::mutex > lock( m_mutex );
		keptFiles = m_keptFiles;
		keptBytes = m_keptBytes;
		diskFiles = m_diskFiles;
		diskBytes = m_diskBytes;
		m_keptFiles = m_diskFiles = 0;
		m_keptBytes = m_diskBytes = 0.0;
	}

private:
	struct Job
	{
		AsciiString path;
		std::vector< char > data;
	};
	CheckpointWriter( void ) : m_busy( 0 ), m_writeTicks( 0 ), m_savedBytes( 0.0 ), m_writtenBytes( 0.0 ), m_unpackedDiffered( 0 ),
		m_keptFiles( 0 ), m_keptBytes( 0.0 ), m_diskFiles( 0 ), m_diskBytes( 0.0 )
	{
		for( Int i = 0; i < 3; ++i )
			std::thread( [ this ]() { loop(); } ).detach();
	}
	/// (Multi-Core 6) the file's bytes: the save packed behind its header, checked by unpacking, or as saved
	Bool pack( const std::vector< char > &data, std::vector< char > &file, std::vector< char > &check )
	{
		if( data.empty() || data.size() > (size_t)LZ4_MAX_INPUT_SIZE )
			return FALSE;
		const Int bound = LZ4_compressBound( (Int)data.size() );
		file.resize( sizeof( CheckpointPackedHeader ) + (size_t)bound );
		const Int packed = LZ4_compress_default( &data[ 0 ], &file[ sizeof( CheckpointPackedHeader ) ], (Int)data.size(), bound );
		if( packed <= 0 )
			return FALSE;
		check.resize( data.size() );
		const Int unpacked = LZ4_decompress_safe( &file[ sizeof( CheckpointPackedHeader ) ], &check[ 0 ], packed, (Int)check.size() );
		if( unpacked != (Int)data.size() || memcmp( &check[ 0 ], &data[ 0 ], data.size() ) != 0 )
		{
			std::lock_guard< std::mutex > lock( m_mutex );
			++m_unpackedDiffered;
			return FALSE;
		}
		CheckpointPackedHeader header;
		memcpy( header.magic, CHECKPOINT_PACKED_MAGIC, sizeof( header.magic ) );
		header.savedSize = (UnsignedInt)data.size();
		header.packedSize = (UnsignedInt)packed;
		memcpy( &file[ 0 ], &header, sizeof( header ) );
		file.resize( sizeof( CheckpointPackedHeader ) + (size_t)packed );
		return TRUE;
	}
	void loop( void )
	{
		std::vector< char > file, check;		// this thread's, their room used again
		for( ;; )
		{
			Job job;
			{
				std::unique_lock< std::mutex > lock( m_mutex );
				m_wake.wait( lock, [ this ]() { return !m_jobs.empty(); } );
				job.path = m_jobs.front().path;
				job.data.swap( m_jobs.front().data );
				m_jobs.pop_front();
				++m_busy;
			}
			m_room.notify_all();
			const Int64 start = Clock_Ticks();
			const Bool packed = pack( job.data, file, check );
			const std::vector< char > &bytes = packed ? file : job.data;
			// (Multi-Core 9) kept in memory while the machine has the room, and only past that on the disk
			const Bool kept = CheckpointStore::get().put( job.path, bytes );
			const Bool written = kept || XferSave::writeFile( job.path, bytes );
			if( written && !kept )
				CheckpointStore::get().noteOnDisk( job.path );
			const Int64 ticks = Clock_Ticks() - start;
			{
				std::lock_guard< std::mutex > lock( m_mutex );
				if( !written )
					m_failed.push_back( job.path );
				else if( kept )
				{
					++m_keptFiles;
					m_keptBytes += (double)bytes.size();
				}
				else
				{
					++m_diskFiles;
					m_diskBytes += (double)bytes.size();
				}
				m_writeTicks += ticks;
				m_savedBytes += (double)job.data.size();
				m_writtenBytes += (double)bytes.size();
				if( m_spare.size() < 4 )
				{
					// (Multi-Core 32) handed back as it is: the next save writes over its bytes as room (XferSave),
					// where an emptied one was zeroed again as it grew to a rewind point's size
					m_spare.push_back( std::vector< char >() );
					m_spare.back().swap( job.data );
				}
				--m_busy;
			}
			m_done.notify_all();
		}
	}

	std::mutex m_mutex;
	std::condition_variable m_wake;
	std::condition_variable m_room;
	std::condition_variable m_done;
	std::deque< Job > m_jobs;
	std::vector< std::vector< char > > m_spare;
	std::vector< AsciiString > m_failed;
	Int m_busy;
	Int64 m_writeTicks;
	double m_savedBytes;
	double m_writtenBytes;
	Int m_unpackedDiffered;
	Int m_keptFiles;		///< (Multi-Core 9) in memory
	double m_keptBytes;
	Int m_diskFiles;		///< (Multi-Core 9) on the disk
	double m_diskBytes;
};

/** (Multi-Core 6) a rewind point's file as the save wrote it: unpacked if the writer packed it.  FALSE if the
	* file cannot be read or does not unpack to the size its header gives. */
static Bool readCheckpointFile( const AsciiString &path, std::vector< char > &saved, std::vector< char > &file )
{
	saved.clear();
	// (Multi-Core 9) a rewind point kept in memory is read from there, the same bytes its file would hold
	if( !CheckpointStore::get().read( path, file ) )
	{
		FILE *fp = zh_fopen( path.str(), "rb" );
		if( fp == NULL )
			return FALSE;
		fseek( fp, 0, SEEK_END );
		const long size = ftell( fp );
		fseek( fp, 0, SEEK_SET );
		Bool ok = size >= 0;
		if( ok )
		{
			file.resize( (size_t)size );
			ok = size == 0 || fread( &file[ 0 ], (size_t)size, 1, fp ) == 1;
		}
		fclose( fp );
		if( !ok )
			return FALSE;
	}
	CheckpointPackedHeader header;
	if( file.size() >= sizeof( header ) && memcmp( &file[ 0 ], CHECKPOINT_ZSTD_MAGIC, sizeof( CHECKPOINT_ZSTD_MAGIC ) ) == 0 )
	{
		memcpy( &header, &file[ 0 ], sizeof( header ) );
		if( (size_t)header.packedSize != file.size() - sizeof( header ) || header.savedSize == 0 )
			return FALSE;
		saved.resize( header.savedSize );
		const size_t unpacked = ZSTD_decompress( &saved[ 0 ], saved.size(), &file[ sizeof( header ) ], header.packedSize );
		return !ZSTD_isError( unpacked ) && unpacked == (size_t)header.savedSize;
	}
	if( file.size() >= sizeof( header ) && memcmp( &file[ 0 ], CHECKPOINT_PACKED_MAGIC, sizeof( CHECKPOINT_PACKED_MAGIC ) ) == 0 )
	{
		memcpy( &header, &file[ 0 ], sizeof( header ) );
		if( (size_t)header.packedSize != file.size() - sizeof( header ) || header.savedSize > (UnsignedInt)LZ4_MAX_INPUT_SIZE )
			return FALSE;
		saved.resize( header.savedSize );
		const Int unpacked = header.savedSize == 0 ? 0 :
			LZ4_decompress_safe( &file[ sizeof( header ) ], &saved[ 0 ], (Int)header.packedSize, (Int)header.savedSize );
		return unpacked == (Int)header.savedSize;
	}
	saved.swap( file );		// written as saved
	return TRUE;
}

/** (Multi-Core 4) a save's blocks as they lie in its bytes: each a name (a length byte and the letters),
	* a size and that many bytes, up to the end token.  FALSE if the bytes do not read that way. */
struct SavedBlockSpan
{
	std::string name;
	size_t start;
	size_t size;
};
static Bool splitSaveBlocks( const std::vector< char > &bytes, std::vector< SavedBlockSpan > &out )
{
	out.clear();
	size_t pos = 0;
	while( pos < bytes.size() )
	{
		const UnsignedByte length = (UnsignedByte)bytes[ pos ];
		if( pos + 1 + length > bytes.size() )
			return FALSE;
		SavedBlockSpan span;
		span.name.assign( &bytes[ pos + 1 ], length );
		pos += 1 + length;
		if( span.name == SAVE_FILE_EOF )
			return pos == bytes.size();
		if( pos + sizeof( XferBlockSize ) > bytes.size() )
			return FALSE;
		XferBlockSize size;
		memcpy( &size, &bytes[ pos ], sizeof( size ) );
		pos += sizeof( size );
		if( size < 0 || pos + (size_t)size > bytes.size() )
			return FALSE;
		span.start = pos;
		span.size = (size_t)size;
		out.push_back( span );
		pos += (size_t)size;
	}
	return FALSE;
}

static Bool isHelperBlock( const AsciiString &name );
static Int TheCheckpointDifferenceLines = 0;

/** (Multi-Core 5) a save written side by side held against the same save on one core, block by block.
	* TRUE when one of the blocks written side by side (the helpers' or the game logic's, whose objects are)
	* differs, or the blocks do not line up.  A block this thread writes in both saves, the client's, can only
	* differ by bytes its save leaves unset (stack bytes, as the particles' placeholders did): counted by name
	* in clientDifferences.  Each differing block is logged with its first differing bytes, 20 lines in all. */
static Bool compareCheckpointBlocks( const std::vector< char > &sideBySide, const std::vector< char > &oneCore,
	const AsciiString &path, std::map< std::string, Int > &clientDifferences )
{
	std::vector< SavedBlockSpan > mine, theirs;
	if( !splitSaveBlocks( sideBySide, mine ) || !splitSaveBlocks( oneCore, theirs ) || mine.size() != theirs.size() )
	{
		if( TheCheckpointDifferenceLines++ < 20 )
			DEBUG_LOG(( "REPLAY WORKERS: the rewind point '%s' written side by side does not read as one core's blocks (%u and %u bytes)\n",
				path.str(), (UnsignedInt)sideBySide.size(), (UnsignedInt)oneCore.size() ));
		return TRUE;
	}
	Bool sideBySideDiffers = FALSE;
	for( size_t i = 0; i < mine.size(); ++i )
	{
		const SavedBlockSpan &a = mine[ i ], &b = theirs[ i ];
		if( a.name != b.name )
		{
			if( TheCheckpointDifferenceLines++ < 20 )
				DEBUG_LOG(( "REPLAY WORKERS: the rewind point '%s': block %u is '%s' side by side and '%s' on one core\n",
					path.str(), (UnsignedInt)i, a.name.c_str(), b.name.c_str() ));
			return TRUE;
		}
		if( a.size == b.size && ( a.size == 0 || memcmp( &sideBySide[ a.start ], &oneCore[ b.start ], a.size ) == 0 ) )
			continue;
		/* (G86c) the ghost objects' block is written side by side since G86b, but counted as the client's here, as it
			 was: a ghost's save reads a render object whose hierarchy may not be worked out yet, and the save works it
			 out (Get_Transform) after reading its first part's visibility, so the first save of a new ghost and the
			 one after it can differ in that one byte - on one core as much as side by side (QUICK SAVE CHECK) */
		const Bool written = ( isHelperBlock( AsciiString( a.name.c_str() ) ) && a.name != "CHUNK_GhostObject" )
			|| a.name == "CHUNK_GameLogic";
		if( written )
			sideBySideDiffers = TRUE;
		else
			++clientDifferences[ a.name ];
		const size_t shorter = a.size < b.size ? a.size : b.size;
		size_t at = 0;
		while( at < shorter && sideBySide[ a.start + at ] == oneCore[ b.start + at ] )
			++at;
		char x[ 3 * 16 + 1 ] = "", y[ 3 * 16 + 1 ] = "";
		for( size_t k = 0; k < 16; ++k )
		{
			if( at + k < a.size )
				sprintf( x + 3 * k, "%02X ", (UnsignedByte)sideBySide[ a.start + at + k ] );
			if( at + k < b.size )
				sprintf( y + 3 * k, "%02X ", (UnsignedByte)oneCore[ b.start + at + k ] );
		}
		if( TheCheckpointDifferenceLines++ < 20 )
			DEBUG_LOG(( "REPLAY WORKERS: the rewind point '%s' written side by side differs from one core's in block '%s' (%s), %u bytes into it (%u and %u bytes long): %s/ %s\n",
				path.str(), a.name.c_str(), written ? "written side by side: one core from now on" : "this thread's in both: bytes its save leaves unset",
				(UnsignedInt)at, (UnsignedInt)a.size, (UnsignedInt)b.size, x, y ));
	}
	return sideBySideDiffers;
}

Bool GameState::saveCheckpoint( AsciiString filepath )
{
	getSaveGameInfo()->saveFileType = SAVE_FILE_TYPE_NORMAL;
	getSaveGameInfo()->missionMapName.clear();

	// 2026-11-22 (v136): every state of every machine, not only the current one (StateMachine.cpp)
	extern thread_local Bool TheStateMachineSaveAllStates;
	LatchRestore<Bool> allStates( TheStateMachineSaveAllStates, TRUE );

	LatchRestore<Bool> checkpointSaving( TheCheckpointSaving, TRUE );
	// (Multi-Core 4) into memory, the objects side by side on the helpers, and then to the writer thread
	getLocalWallClock( &TheCheckpointClock );
	LatchRestore<Bool> clockSet( TheCheckpointClockSet, TRUE );
	const Bool sideBySide = !TheParallelSaveOff && replayWorkerCount() > 1;
	++TheCheckpointSaves;
	try
	{
		const Int64 t0 = Clock_Ticks();
		{
			XferSave xferSave;
			xferSave.openInMemory( filepath, &TheCheckpointBytes );
			LatchRestore<Bool> parallel( TheParallelObjectSave, sideBySide );
			xferSaveData( &xferSave, SNAPSHOT_SAVELOAD );
			xferSave.takeData( TheCheckpointBytes );
		}
		const Int64 t1 = Clock_Ticks();
		TheCheckpointSerializeTicks += t1 - t0;

		// the first thirty and every 200th after them again on one core, for the same bytes
		if( sideBySide && ( TheCheckpointSaves <= 30 || TheCheckpointSaves % 200 == 0 ) )
		{
			const std::map< AsciiString, Int64 > blockTicks = TheCheckpointBlockTicks;		// the check's time is its own
			Int64 memoryTicks[ 7 ];
			memcpy( memoryTicks, TheMatchMemoryPartTicks, sizeof( memoryTicks ) );
			{
				XferSave again;
				again.openInMemory( filepath, &TheCheckpointCheckBytes );
				xferSaveData( &again, SNAPSHOT_SAVELOAD );
				again.takeData( TheCheckpointCheckBytes );
			}
			TheCheckpointBlockTicks = blockTicks;
			memcpy( TheMatchMemoryPartTicks, memoryTicks, sizeof( memoryTicks ) );
			++TheParallelSaveChecks;
			if( TheCheckpointCheckBytes != TheCheckpointBytes )
			{
				// (Multi-Core 5) block by block: a block written side by side that differs puts every later
				// rewind point on one core; one this thread writes in both only counts its unset bytes
				if( compareCheckpointBlocks( TheCheckpointBytes, TheCheckpointCheckBytes, filepath, TheParallelSaveClientDifferences ) )
				{
					++TheParallelSaveMismatches;
					TheParallelSaveOff = TRUE;		// every later rewind point on one core
				}
				else
					++TheParallelSaveClientOnly;
				TheCheckpointBytes.swap( TheCheckpointCheckBytes );		// this file is one core's either way
			}
			TheCheckpointCheckTicks += Clock_Ticks() - t1;
		}

		const Int64 t2 = Clock_Ticks();
		CheckpointWriter::get().write( filepath, TheCheckpointBytes );
		TheCheckpointWriteTicks += Clock_Ticks() - t2;		// only the wait for room now; the writer's own time is apart
		collectCheckpointWriterTotals();
	}
	catch( ... )
	{
		// nothing reaches the disk from a save that failed; an object whose module cannot save
		// costs the replay its rewind, not the whole game (report 1858)
		DEBUG_LOG(( "GameState::saveCheckpoint - '%s' could not be written\n", filepath.str() ));
		return FALSE;
	}
	return TRUE;
}

// ------------------------------------------------------------------------------------------------
/** 2026-12-01: GameState.h.  A quick save is written into memory exactly as a rewind point is, its objects
	* side by side on the helpers, every state of every machine with it; only the map is named instead of copied in
	* (TheQuickSaveSaving, GameStateMap.cpp), since it stays in its own file. */
// ------------------------------------------------------------------------------------------------
Bool GameState::saveQuickSave( std::vector< char > &bytes, std::vector< std::pair< UnsignedInt, UnsignedInt > > *clientBytes )
{
	getSaveGameInfo()->saveFileType = SAVE_FILE_TYPE_NORMAL;
	getSaveGameInfo()->missionMapName.clear();
	extern thread_local Bool TheStateMachineSaveAllStates;
	LatchRestore<Bool> allStates( TheStateMachineSaveAllStates, TRUE );
	LatchRestore<Bool> checkpointSaving( TheCheckpointSaving, TRUE );
	LatchRestore<Bool> quickSaving( TheQuickSaveSaving, TRUE );
	getLocalWallClock( &TheCheckpointClock );
	LatchRestore<Bool> clockSet( TheCheckpointClockSet, TRUE );
	// 2026-12-02: side by side with the client's bytes noted too: each part notes its own (XferSave.h)
	const Bool sideBySide = !TheParallelSaveOff && replayWorkerCount() > 1;
	if( clientBytes != NULL )
		clientBytes->clear();
	try
	{
		XferSave xferSave;
		xferSave.openInMemory( AsciiString( "QuickSave" ), &bytes );
		xferSave.noteClientBytesInto( clientBytes );
		LatchRestore<Bool> parallel( TheParallelObjectSave, sideBySide );
		xferSaveData( &xferSave, SNAPSHOT_SAVELOAD );
		xferSave.noteClientBytesInto( NULL );
		xferSave.takeData( bytes );
	}
	catch( ... )
	{
		DEBUG_LOG(( "GameState::saveQuickSave - the game could not be saved\n" ));
		bytes.clear();
		return FALSE;
	}

	/* (G86) a test only, "89:1" in ZH_REPLAY_AUTOTEST: every quick save written side by side is written again on one
		 core and the two compared block by block, as the rewind points' check does with a replay's.  The quick saves
		 of a big recorded match are where the most is written side by side (on Hotstepper the ghost objects' 42 MB),
		 and no replay check reaches them.  Nothing is changed by it: the save kept is the one written above.
		 (G86c) Fairly: the save above works out the new ghosts' hierarchies as it reads them (see
		 compareCheckpointBlocks), so the one-core save is held against a second side-by-side save made after it,
		 both of the same worked-out state; how the save above differed from the one-core one is said too. */
	extern Bool GameLogic_autoTestCode( Int wanted, std::vector< UnsignedInt > *values );		// GameLogic.cpp
	static Int s_check = -1;
	if( s_check < 0 )
		s_check = GameLogic_autoTestCode( 89, NULL ) ? 1 : 0;
	if( s_check == 1 && sideBySide && !bytes.empty() )
	{
		static std::vector< char > s_oneCore, s_again;
		const Int64 c0 = Clock_Ticks();
		for( Int pass = 0; pass < 2; ++pass )
		{
			std::vector< char > &into = pass == 0 ? s_oneCore : s_again;
			try
			{
				XferSave again;
				again.openInMemory( AsciiString( "QuickSave" ), &into );
				LatchRestore<Bool> which( TheParallelObjectSave, pass == 0 ? FALSE : TRUE );
				xferSaveData( &again, SNAPSHOT_SAVELOAD );
				again.takeData( into );
			}
			catch( ... )
			{
				into.clear();
			}
		}
		const double perMs = (double)Clock_Ticks_Per_Second() / 1000.0;
		const UnsignedInt frame = TheGameLogic != NULL ? TheGameLogic->getFrame() : 0;
		static std::map< std::string, Int > s_clientOnly;
		if( s_oneCore.empty() || s_again.empty() )
			DEBUG_LOG(( "QUICK SAVE CHECK frame %u: a save to compare failed\n", frame ));
		else if( s_oneCore == s_again )
			DEBUG_LOG(( "QUICK SAVE CHECK frame %u: written side by side and on one core the same, %u bytes (both saves %.1f ms)\n",
				frame, (UnsignedInt)s_again.size(), perMs > 0.0 ? (double)( Clock_Ticks() - c0 ) / perMs : 0.0 ));
		else
		{
			const Bool differs = compareCheckpointBlocks( s_again, s_oneCore, AsciiString( "QuickSave" ), s_clientOnly );
			DEBUG_LOG(( "QUICK SAVE CHECK frame %u: written side by side and on one core %s (%u and %u bytes)\n", frame,
				differs ? "DIFFER in what was written side by side" : "differ only in the client's own blocks",
				(UnsignedInt)s_again.size(), (UnsignedInt)s_oneCore.size() ));
		}
		if( !s_oneCore.empty() && s_oneCore != bytes )
		{
			// the save kept: how far it was from the state its own reading worked out
			std::vector< SavedBlockSpan > kept, after;
			if( splitSaveBlocks( bytes, kept ) && splitSaveBlocks( s_oneCore, after ) && kept.size() == after.size() )
			{
				std::string names;
				for( size_t i = 0; i < kept.size(); ++i )
					if( kept[ i ].size != after[ i ].size || ( kept[ i ].size > 0 && memcmp( &bytes[ kept[ i ].start ], &s_oneCore[ after[ i ].start ], kept[ i ].size ) != 0 ) )
					{
						size_t diff = 0;
						const size_t n = kept[ i ].size < after[ i ].size ? kept[ i ].size : after[ i ].size;
						for( size_t b = 0; b < n; ++b )
							if( bytes[ kept[ i ].start + b ] != s_oneCore[ after[ i ].start + b ] )
								++diff;
						char one[ 128 ];
						snprintf( one, sizeof( one ), "%s%s (%u bytes)", names.empty() ? "" : ", ", kept[ i ].name.c_str(), (UnsignedInt)diff );
						names += one;
					}
				DEBUG_LOG(( "QUICK SAVE CHECK frame %u: the save kept differs from the saves after it in %s\n", frame, names.c_str() ));
			}
		}
	}

	/* (G86c) the first quick save after the warm-up grew the buffer it is written into (84 MB at the warm-up, 128 MB
		 at frame 1800 on Hotstepper: 75 ms putting it together, against 6 for the saves after it).  The warm-up runs
		 behind a held load screen now, where a pause is not seen: its buffer gets room for twice the save there, the
		 memory touched once, so the saves of the match write into it as it is. */
	if( TheGameLogic != NULL && TheGameLogic->isLoadScreenHeld() && !bytes.empty() && bytes.capacity() < 2 * bytes.size() )
	{
		const size_t used = bytes.size();
		bytes.reserve( 2 * used );
		bytes.resize( 2 * used );
		bytes.resize( used );
	}
	return !bytes.empty();
}

// ------------------------------------------------------------------------------------------------
/** 2026-12-02: GameState.h.  The quick save goes into the memory the rewind points are kept in, behind the
	* header a packed rewind point's file has, its Zstandard frame as it lies in the .saves file. */
// ------------------------------------------------------------------------------------------------
Bool GameState::putQuickSaveCheckpoint( const AsciiString &path, const std::vector< char > &packed, UnsignedInt savedSize )
{
	if( packed.empty() || savedSize == 0 )
		return FALSE;
	CheckpointPackedHeader header;
	memcpy( header.magic, CHECKPOINT_ZSTD_MAGIC, sizeof( header.magic ) );
	header.savedSize = savedSize;
	header.packedSize = (UnsignedInt)packed.size();
	std::vector< char > file( sizeof( header ) + packed.size() );
	memcpy( &file[ 0 ], &header, sizeof( header ) );
	memcpy( &file[ sizeof( header ) ], &packed[ 0 ], packed.size() );
	return CheckpointStore::get().put( path, file );
}

// ------------------------------------------------------------------------------------------------
/** (Multi-Core 4) GameState.h */
// ------------------------------------------------------------------------------------------------
void GameState::flushCheckpointWrites( void )
{
	CheckpointWriter::get().flush();
	collectCheckpointWriterTotals();
}

/// (Multi-Core 10) the time a side-by-side rewind point's blocks took to be put together
Int64 TheCheckpointAssembleTicks = 0;
/// (Multi-Core 9) the rewind points' files kept in memory and written to the disk, for the replay's time line
Int TheCheckpointKeptFiles = 0;
double TheCheckpointKeptBytes = 0.0;
Int TheCheckpointDiskFiles = 0;
double TheCheckpointDiskBytes = 0.0;

/// (Multi-Core 6) the writers' time and bytes since the last call, into the replay's time line
static void collectCheckpointWriterTotals( void )
{
	Int64 ticks = 0;
	double saved = 0.0, written = 0.0;
	Int differed = 0;
	CheckpointWriter::get().takeTotals( ticks, saved, written, differed );
	TheCheckpointWriterTicks += ticks;
	TheCheckpointSavedBytes += saved;
	TheCheckpointWrittenBytes += written;
	TheCheckpointUnpackDiffered += differed;
	Int keptFiles = 0, diskFiles = 0;
	double keptBytes = 0.0, diskBytes = 0.0;
	CheckpointWriter::get().takeStoreTotals( keptFiles, keptBytes, diskFiles, diskBytes );
	TheCheckpointKeptFiles += keptFiles;
	TheCheckpointKeptBytes += keptBytes;
	TheCheckpointDiskFiles += diskFiles;
	TheCheckpointDiskBytes += diskBytes;
}

// ------------------------------------------------------------------------------------------------
/** (Multi-Core 9) GameState.h: a rewind point gone, from memory or from the disk, wherever it was kept */
// ------------------------------------------------------------------------------------------------
void GameState::deleteCheckpoint( AsciiString filepath )
{
	Bool inMemory = FALSE, onDisk = FALSE;
	CheckpointStore::get().drop( filepath, inMemory, onDisk );
	if( onDisk || !inMemory )
		TheLocalFileSystem->deleteFile( filepath.str() );
}

void GameState::forgetCheckpointsInMemory( void )
{
	CheckpointStore::get().dropAll();
	extern void GameStateMap_forgetEmbeddedMap( void );		// (Multi-Core 32) GameStateMap.cpp
	GameStateMap_forgetEmbeddedMap();
}

Bool GameState::isCheckpointInMemory( AsciiString filepath )
{
	return CheckpointStore::get().has( filepath );
}

/// 2026-11-24: the advance load's screen shows how much of the RAM the replay's rewind points hold
double GameState_checkpointBytesInMemory( void )
{
	return CheckpointStore::get().bytesNow();
}

void GameState::checkpointsInMemory( UnsignedInt &count, double &bytes, double &largest, double &peak )
{
	CheckpointStore::get().totals( count, bytes, largest );
	peak = CheckpointStore::get().takePeak();
}

void GameState::takeFailedCheckpointWrites( std::vector< AsciiString > &paths )
{
	CheckpointWriter::get().takeFailures( paths );
}

// ------------------------------------------------------------------------------------------------
/** loadGame for a checkpoint, with the recorder's turn between the reset and the load: the reset
	* closes the replay, and the load's new game reads the players out of it.  FALSE when the load
	* failed part way: the half-loaded match is cleared, as a replay's end clears it, and the player
	* is told, so an object whose module cannot load ends the replay rather than the game. */
// ------------------------------------------------------------------------------------------------
Bool GameState::loadCheckpoint( AsciiString filepath, const std::function< void( void ) > &afterReset )
{
	LogicThread::finishBetweenTicks();		// (G129)
	flushCheckpointWrites();		// (Multi-Core 4) every rewind point handed to the writer is on the disk
	TheGameStateMap->clearScratchPadMaps();

	// (Multi-Core 6) the file read whole, unpacked if it was packed, and loaded from memory
	static std::vector< char > s_saved, s_file;		// kept, so their room is used again
	XferLoad xferLoad;
	if( readCheckpointFile( filepath, s_saved, s_file ) )
		xferLoad.openFromMemory( filepath, s_saved.empty() ? NULL : &s_saved[ 0 ], s_saved.size() );
	else
		xferLoad.open( filepath );		// as before: a file that cannot be read fails there

	TheGameEngine->reset();
	afterReset();

	// The post-process is part of the load, as it is in loadGame: a Cold Fusion plant's Control Rods
	// put its power back there, and outside the load that browned the player out or in again and
	// idled buildings whose update modules were not back on the sleepy heap yet, "sleepy update module
	// illegal index" on a replay rewind.  The save already holds every building's power state.
	LatchRestore<Bool> inLoadGame( m_isInLoadGame, TRUE );

	TheGhostObjectManager->saveLockGhostObjects( TRUE );
	TheGameLogic->setLoadingWithoutScreen( TRUE );
	Bool error = FALSE;
	// 2026-12-02: which exception, and whether in the blocks or in their post-process, goes in the log; a
	// replay's rewind point that would not load said only that it could not
	try
	{
		xferSaveData( &xferLoad, SNAPSHOT_SAVELOAD );
	}
	catch( XferStatus status )
	{
		error = TRUE;
		DEBUG_LOG(( "GameState::loadCheckpoint - its blocks stopped with xfer status %d\n", (Int)status ));
	}
	catch( SaveCode code )
	{
		error = TRUE;
		DEBUG_LOG(( "GameState::loadCheckpoint - its blocks stopped with save code %d\n", (Int)code ));
	}
	catch( std::exception &e )
	{
		error = TRUE;
		DEBUG_LOG(( "GameState::loadCheckpoint - its blocks stopped with '%s'\n", e.what() ));
	}
	catch( ... )
	{
		error = TRUE;
		DEBUG_LOG(( "GameState::loadCheckpoint - its blocks stopped with some other exception\n" ));
	}
	TheGameLogic->setLoadingWithoutScreen( FALSE );
	xferLoad.close();
	TheGhostObjectManager->saveLockGhostObjects( FALSE );

	if( !error )
	{
		try
		{
			gameStatePostProcessLoad();
		}
		catch( XferStatus status )
		{
			error = TRUE;
			DEBUG_LOG(( "GameState::loadCheckpoint - the post-process stopped with xfer status %d\n", (Int)status ));
		}
		catch( SaveCode code )
		{
			error = TRUE;
			DEBUG_LOG(( "GameState::loadCheckpoint - the post-process stopped with save code %d\n", (Int)code ));
		}
		catch( std::exception &e )
		{
			error = TRUE;
			DEBUG_LOG(( "GameState::loadCheckpoint - the post-process stopped with '%s'\n", e.what() ));
		}
		catch( ... )
		{
			error = TRUE;
			DEBUG_LOG(( "GameState::loadCheckpoint - the post-process stopped with some other exception\n" ));
		}
	}

	// 2026-12-03 (ms3b): the looks the load made itself (Object.cpp), for the load fidelity work
	{
		extern UnsignedInt TheLoadLooks, TheLoadUnlooks;
		if( TheLoadLooks > 0 || TheLoadUnlooks > 0 )
			DEBUG_LOG(( "LOAD LOOKS: %u looks and %u unlooks made while loading '%s'\n", TheLoadLooks, TheLoadUnlooks, filepath.str() ));
		TheLoadLooks = TheLoadUnlooks = 0;
	}

	if( error )
	{
		DEBUG_LOG(( "GameState::loadCheckpoint - '%s' could not be loaded, the replay stops\n", filepath.str() ));
		const AsciiString replayFile = TheRecorder->getCurrentReplayFilename();
		TheGameLogic->clearGameData();

		UnicodeString ufilepath;
		ufilepath.translate( replayFile );
		UnicodeString msg;
		msg.format( TheGameText->fetch( "GUI:ErrorLoadingGame" ), ufilepath.str() );
		MessageBoxOk( TheGameText->fetch( "GUI:Error" ), msg, NULL );
		return FALSE;
	}
	return TRUE;
}

// ------------------------------------------------------------------------------------------------
/** Load the save game pointed to by filename */
// ------------------------------------------------------------------------------------------------
SaveCode GameState::loadGame( AvailableGameInfo gameInfo )
{
	LogicThread::finishBetweenTicks();		// (G129)

	// sanity check for file
	if( doesSaveGameExist( gameInfo.filename ) == FALSE )
		return SC_FILE_NOT_FOUND;

	// the original game's saves and this fork's older ones read as garbage here
	if( refuseUnloadableSave( gameInfo.saveGameInfo ) )
		return SC_INVALID_DATA;

	// clear game data just like loading from the debug map load screen for mission saves
	if( gameInfo.saveGameInfo.saveFileType == SAVE_FILE_TYPE_MISSION )
	{

		if (TheGameLogic->isInGame())
			TheGameLogic->clearGameData( FALSE );

	}  // end if

	//
	// clear the save directory of any temporary "scratch pad" maps that were extracted
	// from any previously loaded save game files
	//
	TheGameStateMap->clearScratchPadMaps();

	// construct path to file
	AsciiString filepath = getFilePathInSaveDirectory(gameInfo.filename);

	// open the save file
	XferLoad xferLoad;
	xferLoad.open( filepath );

	// A match still recording ends here, before the engine reset closes its file with no length
	// written into the header.
	if( TheRecorder->getMode() == RECORDERMODETYPE_RECORD )
		TheRecorder->stopRecording();

	// clear out the game engine
	TheGameEngine->reset();

	// lock creation of new ghost objects
	TheGhostObjectManager->saveLockGhostObjects( TRUE );

	LatchRestore<Bool> inLoadGame(m_isInLoadGame, TRUE);

	// load the save data
	Bool error = FALSE;
	try
	{

		// load file
		xferSaveData( &xferLoad, SNAPSHOT_SAVELOAD );

	}  // end try
	catch( ... )
	{
		error = TRUE;
	}  // end catch

	// close the file
	xferLoad.close();

	// un-savelock the ghost objects
	TheGhostObjectManager->saveLockGhostObjects( FALSE );

	try
	{
		// do the post-process from a save game load
		gameStatePostProcessLoad();
	}
	catch (...)
	{
		error = TRUE;
	}

	// check for error
	if( error == TRUE )
	{
		// clear it out, again
		if (TheGameLogic->isInGame())
			TheGameLogic->clearGameData( FALSE );
		TheGameEngine->reset();

		// print error message to the user
		UnicodeString ufilepath;
		ufilepath.translate(filepath);

		UnicodeString msg;
		msg.format( TheGameText->fetch("GUI:ErrorLoadingGame"), ufilepath.str() );

		MessageBoxOk(TheGameText->fetch("GUI:Error"), msg, NULL);

		return SC_INVALID_DATA;	// you can't use a naked "throw" outside of a catch statement!

	}  // end if

	// A loaded match played at the default 30 whatever speed it was saved at: the reset during the
	// load puts the default back, and nothing kept the speed. A mission save starts its map afresh. A
	// save comes back at normal speed or in turbo mode, whichever is nearer what it was saved at, so
	// one from the old half-speed settings plays at normal.
	if( getSaveGameInfo()->saveFileType != SAVE_FILE_TYPE_MISSION && getSaveGameInfo()->framesPerSecond > 0 )
		TheGameEngine->setFramesPerSecondLimit( ClampPlayerGameSpeed( getSaveGameInfo()->framesPerSecond ) );

	//
	// when loading a mission save, we want to do as much normal loading stuff as we
	// can cause we don't have any real save game data to load other than the
	// game state map info and campaign manager stuff
	//
	if( getSaveGameInfo()->saveFileType == SAVE_FILE_TYPE_MISSION )
	{

		InitRandom(0);

		TheWritableGlobalData->m_pendingFile = getSaveGameInfo()->missionMapName;
		GameMessage *msg = TheMessageStream->appendMessage( GameMessage::MSG_NEW_GAME );
		msg->appendIntegerArgument(GAME_SINGLE_PLAYER);
		msg->appendIntegerArgument(TheCampaignManager->getGameDifficulty());
		msg->appendIntegerArgument(TheCampaignManager->getRankPoints());
		msg->appendIntegerArgument(GameEngine_matchFramesPerSecond(TheGlobalData->m_turboMode));

		// remove the mission save data, we've got all we need and have started the load
		SaveGameInfo *gameInfo = getSaveGameInfo();
		gameInfo->saveFileType = SAVE_FILE_TYPE_NORMAL;
		gameInfo->missionMapName.clear();

	}  // end if
	else
	{
		// 2026-12-03: a save made while its match was recorded goes on recording from the replay kept beside
		// it: the replay of the loaded game plays from the match's start, the load one go-back of the run
		RecorderClass::ReplaySoFar soFar;
		if( RecorderClass::readReplaySoFar( filepath, soFar ) )
			TheRecorder->continueAfterLoad( soFar );
	}
		
	return SC_OK;

}  // end loadGame

// ------------------------------------------------------------------------------------------------
// ------------------------------------------------------------------------------------------------
Bool GameState::refuseUnloadableSave( const SaveGameInfo &saveGameInfo )
{

	if( saveGameInfo.isLoadable() )
		return FALSE;

	DEBUG_LOG(( "GameState - refused a save with GameState version %d, this build loads %d\n",
							saveGameInfo.version, GAME_STATE_VERSION ));
	MessageBoxOk( TheGameText->fetch( "GUI:Error" ), TheGameText->fetch( "GUI:SaveFromOlderGame" ), NULL );
	return TRUE;

}  // end refuseUnloadableSave

//-------------------------------------------------------------------------------------------------
AsciiString GameState::getSaveDirectory() const
{
	AsciiString tmp = TheGlobalData->getPath_UserData();
	tmp.concat("Save\\");
	return tmp;
}

//-------------------------------------------------------------------------------------------------
AsciiString GameState::getFilePathInSaveDirectory(const AsciiString& leaf) const
{
	AsciiString tmp = getSaveDirectory();
	tmp.concat(leaf);
	return tmp;
}

//-------------------------------------------------------------------------------------------------
Bool GameState::isInSaveDirectory(const AsciiString& path) const
{
	return path.startsWithNoCase(getSaveDirectory());
}

// ------------------------------------------------------------------------------------------------
AsciiString GameState::getMapLeafName(const AsciiString& in) const
{
	const char* p = strrchr(in.str(), '\\');
	if (p)
	{
		//
		// p points to the last '\' (if found), however, if a '\' was found there better
		// be another character beyond it, otherwise the map filename would actually
		// be a *directory*  Just move to the first character beyond it so we are looking
		// at the name only
		//
		++p;
		DEBUG_ASSERTCRASH( p != NULL && *p != 0, ("GameState::xfer - Illegal map name encountered\n") );
		return p;
	}
	else
	{
		return in;
	}
}

// ------------------------------------------------------------------------------------------------
static const char* findLastBackslashInRangeInclusive(const char* start, const char* end)
{
	while (end >= start)
	{
		if (*end == '\\')
			return end;
		--end;
	}
	return NULL;
}

// ------------------------------------------------------------------------------------------------
static AsciiString getMapLeafAndDirName(const AsciiString& in)
{
	const char* start = in.str();
	const char* end = in.str() + in.getLength() - 1;
	const char* p = findLastBackslashInRangeInclusive(start, end);
	if (p)
	{
		const char* p2 = findLastBackslashInRangeInclusive(start, p-1);
		if (p2)
		{
			// we have something like:
			//	maps\foo\foo.map
			//	c:\mydocs\c&cdata\maps\foo\foo.map
			return p2 + 1;
		}
		else
		{
			// we have something like:
			//  save\foo.map
			return in;
		}
	}
	else
	{
		DEBUG_CRASH(("Illegal map-dir-name... should have at least one backslash"));
		return in;
	}
}

// ------------------------------------------------------------------------------------------------
static AsciiString removeExtension(const AsciiString& in)
{
	char buf[1024];
	strcpy(buf, in.str());
	char* p = strrchr(buf, '.');
	if (p)
	{
		*p = 0;
	}
	return AsciiString(buf);
}

// ------------------------------------------------------------------------------------------------
const char* PORTABLE_SAVE				= "Save\\";
const char* PORTABLE_MAPS				= "Maps\\";
const char* PORTABLE_USER_MAPS	= "UserData\\Maps\\";

// ------------------------------------------------------------------------------------------------
AsciiString GameState::realMapPathToPortableMapPath(const AsciiString& in) const
{
	AsciiString prefix;
	if (in.startsWithNoCase(getSaveDirectory()))
	{
		prefix = PORTABLE_SAVE;
		prefix.concat(getMapLeafName(in));
	}
	else if (in.startsWithNoCase(TheMapCache->getMapDir()))
	{
		prefix = PORTABLE_MAPS;
		prefix.concat(getMapLeafAndDirName(in));
	}
	else if (in.startsWithNoCase(TheMapCache->getUserMapDir()))
	{
		prefix = PORTABLE_USER_MAPS;
		prefix.concat(getMapLeafAndDirName(in));
	}
	else
	{
		DEBUG_CRASH(("Map file was not found in any of the expected directories; this is impossible"));
		//throw INI_INVALID_DATA;
		// uncaught exceptions crash us. better to just use a bad path.
		prefix = in;
	}
	prefix.toLower();
	return prefix;
}

// ------------------------------------------------------------------------------------------------
AsciiString GameState::portableMapPathToRealMapPath(const AsciiString& in) const
{
	AsciiString prefix;
	if (in.startsWithNoCase(PORTABLE_SAVE))
	{
		// the save dir ends with "\\"
		prefix = getSaveDirectory();
		prefix.concat(getMapLeafName(in));
	}
	else if (in.startsWithNoCase(PORTABLE_MAPS))
	{
		// the map dir DOES NOT end with "\\", must add it
		prefix = TheMapCache->getMapDir();
		prefix.concat("\\");
		prefix.concat(getMapLeafAndDirName(in));
	}
	else if (in.startsWithNoCase(PORTABLE_USER_MAPS))
	{
		// the map dir DOES NOT end with "\\", must add it
		prefix = TheMapCache->getUserMapDir();
		prefix.concat("\\");
		prefix.concat(getMapLeafAndDirName(in));
	}
	else
	{
		DEBUG_CRASH(("Map file was not found in any of the expected directories; this is impossible"));
		//throw INI_INVALID_DATA;
		// uncaught exceptions crash us. better to just use a bad path.
		prefix = in;
	}
	prefix.toLower();
	return prefix;
}

// ------------------------------------------------------------------------------------------------
/** Does the save game file exist */
// ------------------------------------------------------------------------------------------------
Bool GameState::doesSaveGameExist( AsciiString filename ) 
{

	// construct full path to file
	AsciiString filepath = getFilePathInSaveDirectory(filename);

	// open file
	XferLoad xfer;
	try
	{

		// try to open it
		xfer.open( filepath );

	}  // end try
	catch( ... )
	{

		// unable to open file, it must not be here
		return FALSE;

	}  // end catch
	
	// close the file, we don't want to to anything with it right now
	xfer.close();

	return TRUE;

}  // doesSaveGameExist

// ------------------------------------------------------------------------------------------------
/** Get save game info from the filename specified */
// ------------------------------------------------------------------------------------------------
void GameState::getSaveGameInfoFromFile( AsciiString filename, SaveGameInfo *saveGameInfo )
{
	AsciiString token;
	Int blockSize;
	Bool done = FALSE;
	SnapshotBlock *blockInfo;

	// sanity
	if( filename.isEmpty() == TRUE || saveGameInfo == NULL )
	{

		DEBUG_CRASH(( "GameState::getSaveGameInfoFromFile - Illegal parameters\n" ));
		return;

	}  // end if

	// open file for partial loading
	XferLoad xferLoad;
	xferLoad.open( filename );

	//
	// disable post processing cause we're not really doing a load of game data that
	// needs post processing and we don't want to keep track of any snapshots we loaded
	// 
	xferLoad.setOptions( XO_NO_POST_PROCESSING );

	// read all data blocks in the file
	while( done == FALSE )
	{

		// read next token
		xferLoad.xferAsciiString( &token );

		// check for end of file token
		if( token.compareNoCase( SAVE_FILE_EOF ) == 0 )
		{

			// we should never get here, if we did, we didn't find block of data we needed
			DEBUG_CRASH(( "GameState::getSaveGameInfoFromFile - Game info not found in file '%s'\n", filename.str() ));
			done = TRUE;

		}  // end if
		else
		{

			// find matching token in the save file lexicon
			blockInfo = findBlockInfoByToken( token, SNAPSHOT_SAVELOAD );
			if( blockInfo == NULL )
				throw SC_UNKNOWN_BLOCK;

			// read the data size of this block
			blockSize = xferLoad.beginBlock();

			// is this the block of game info data
			if( strcasecmp( token.str(), GAME_STATE_BLOCK_STRING ) == 0 )
			{
				GameState tempGameState;

				// parse this data
				try
				{

					// load data
					xferLoad.xferSnapshot( &tempGameState );

				}  // end try
				catch( ... )
				{

					DEBUG_CRASH(( "GameState::getSaveGameInfoFromFile - Error loading block '%s' in file '%s'\n",
												blockInfo->blockName.str(), filename.str() ));
					throw;

				}  // end catch

				// data was found, copy game state info over
				*saveGameInfo = *tempGameState.getSaveGameInfo();
				
				// we're all done with this file now
				done = TRUE;

			}  // end if
			else
			{

				// not a block we care about, just skip it
				xferLoad.skip( blockSize );

				// end of block
				xferLoad.endBlock();

			}  // end else

		}  // end else, valid data block token

	}  // end while, not done

	// close the file
	xferLoad.close();

}  // end getSaveGameInfoFromFile

// ------------------------------------------------------------------------------------------------
/** Create game info and add to available list */
// ------------------------------------------------------------------------------------------------
static void addGameToAvailableList( AsciiString filename, void *userData )
{
	AvailableGameInfo **listHead = (AvailableGameInfo **)userData;

	// sanity
	DEBUG_ASSERTCRASH( listHead != NULL, ("addGameToAvailableList - Illegal parameters\n") );
	DEBUG_ASSERTCRASH( filename.isEmpty() == FALSE, ("addGameToAvailableList - Illegal filename\n") );
 
	try {
	// get header info from this listbox.  The path, not the leaf: iterateSaveFiles used to change
	// into the save directory around this, and no longer does (C1).
	SaveGameInfo saveGameInfo;
	TheGameState->getSaveGameInfoFromFile( TheGameState->getFilePathInSaveDirectory( filename ), &saveGameInfo );

	// allocate new info 
	AvailableGameInfo *newInfo = new AvailableGameInfo;

	// assign data
	newInfo->prev = NULL;
	newInfo->next = NULL;
	newInfo->saveGameInfo = saveGameInfo;
	newInfo->filename = filename;

	// attach to list
	if( *listHead == NULL )
		*listHead = newInfo;
	else
	{
		AvailableGameInfo *curr, *prev;

		// insert this info so that the most recent games are always at the top of this list
		for( curr = *listHead; curr != NULL; curr = curr->next )
		{

			// save current as previous
			prev = curr;

			// check to see if curr is older than the new info, if so, put new info just ahead of curr
			if( newInfo->saveGameInfo.date.isNewerThan( &curr->saveGameInfo.date ) )
			{

				if( curr->prev )
					curr->prev->next = newInfo;
				else
					*listHead = newInfo;
				newInfo->prev = curr->prev;
				curr->prev = newInfo;
				newInfo->next = curr;

				break;

			}  // end if

		}  // end for

		// if not inserted, put at end
		if( curr == NULL )
		{

			prev->next = newInfo;
			newInfo->prev = prev;

		}  // end if

	}  // end else
	} catch(...) {
		// Do nothing - just return.
	}


}  // end addGameToAvailableList

// ------------------------------------------------------------------------------------------------
/** Populate the listbox passed in with a list of the save games present on the hard drive */
// ------------------------------------------------------------------------------------------------
void GameState::populateSaveGameListbox( GameWindow *listbox, SaveLoadLayoutType layoutType )
{
	Int index;

	// sanity
	if( listbox == NULL )
		return;

	// first clear all entries in the listbox
	GadgetListBoxReset( listbox );

	// setup the first entry of the listbox to be a new game when saving is allowed
	if( layoutType != SLLT_LOAD_ONLY )
	{
		UnicodeString newGameText = TheGameText->fetch( "GUI:NewSaveGame" );
		Color newGameColor = GameMakeColor( 200, 200, 255, 255 );

		index = GadgetListBoxAddEntryText( listbox, newGameText, newGameColor, -1 );
		GadgetListBoxSetItemData( listbox, NULL, index );
	
	}  // end if

	// clear the available games
	clearAvailableGames();

	// iterate all the save files in the directory and populate the listbox
	iterateSaveFiles( addGameToAvailableList, &m_availableGames );

	// add all games found to the list box
	AvailableGameInfo *info;
	SaveGameInfo *saveGameInfo;
	WallClockTime systemTime;
	UnsignedInt count = 0;
	for( info = m_availableGames; info; info = info->next, count++ )
	{

		// get save game info
		saveGameInfo = &info->saveGameInfo;

		// setup a system time structure given the data we saved in the file
		systemTime.wYear = saveGameInfo->date.year;
		systemTime.wMonth = saveGameInfo->date.month;
		systemTime.wDayOfWeek = saveGameInfo->date.dayOfWeek;
		systemTime.wDay = saveGameInfo->date.day;
		systemTime.wHour = saveGameInfo->date.hour;
		systemTime.wMinute = saveGameInfo->date.minute;
		systemTime.wSecond = saveGameInfo->date.second;
		systemTime.wMilliseconds = saveGameInfo->date.milliseconds;

		// setup date buffer for local region date format
		UnicodeString displayDateBuffer = getUnicodeDateBuffer(systemTime);

		// setup time buffer for local region time format
		UnicodeString displayTimeBuffer = getUnicodeTimeBuffer(systemTime);

		// description string
		UnicodeString displayLabel = saveGameInfo->description;
		if( displayLabel.isEmpty() == TRUE )
		{
			Bool exists = FALSE;
			
			displayLabel = TheGameText->fetch( saveGameInfo->mapLabel, &exists );
			if( exists == FALSE )
				displayLabel.format( u"%S", saveGameInfo->mapLabel.str() );

		}  // end if

		// pick color for text (we alternate it each game)
		Color color;
		if( saveGameInfo->saveFileType == SAVE_FILE_TYPE_MISSION )
			color = GameMakeColor( 200, 255, 200, 255 );
		else if( count & 0x1 )
			color = GameMakeColor( 255, 255, 255, 255 );
		else
			color = GameMakeColor( 170, 170, 235, 255 );

		// add string to listbox
		index = GadgetListBoxAddEntryText( listbox, displayLabel, color, -1, 0 );
		GadgetListBoxAddEntryText( listbox, displayTimeBuffer, color, index, 1 );
		GadgetListBoxAddEntryText( listbox, displayDateBuffer, color, index, 2 );

		// add this available game info in the user data pointer of that listbox item
		GadgetListBoxSetItemData( listbox, info, index );

	}  // end for, info

	// select the top "new game" entry
	GadgetListBoxSetSelected( listbox, 0 );

}  // end pupulateSaveGameListbox

///////////////////////////////////////////////////////////////////////////////////////////////////
// PRIVATE METHODS ////////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////////////////////////

// ------------------------------------------------------------------------------------------------
/** Iterate the save game files */
// ------------------------------------------------------------------------------------------------
void GameState::iterateSaveFiles( IterateSaveFileCallback callback, void *userData )
{

	// sanity
	if( callback == NULL )
		return;

	// every file in the save directory, listed there rather than by changing into it (C1); the
	// callbacks get the leaf, as before, and build the path with getFilePathInSaveDirectory
	std::vector< AsciiString > files;
	TheLocalFileSystem->getFilesInDirectory( getSaveDirectory(), AsciiString( "*" ), files );

	for( size_t i = 0; i < files.size(); ++i )
	{

		// see if there is a ".sav" at end of this filename
		const Char *c = strrchr( files[ i ].str(), '.' );
		if( c && strcasecmp( c, ".sav" ) == 0 )
			callback( files[ i ], userData );

	}  // end for

}  // end iterateSaveFiles

// ------------------------------------------------------------------------------------------------
/** Save game to xfer or load game using xfer */
// ------------------------------------------------------------------------------------------------
void GameState::friend_xferSaveDataForCRC( Xfer *xfer, SnapshotType which )
{
	DEBUG_LOG(("GameState::friend_xferSaveDataForCRC() - SnapshotType %d\n", which));
	SaveGameInfo *gameInfo = getSaveGameInfo();
	gameInfo->description.clear();
	gameInfo->saveFileType = SAVE_FILE_TYPE_NORMAL;
	gameInfo->missionMapName.clear();
	// cleared for the CRC's sake and put back after: a loaded save still needs to know the map it
	// was started on (SidesList::isForkAIMapPath), and the next save writes it out again
	const AsciiString pristine = gameInfo->pristineMapName;
	gameInfo->pristineMapName.clear();

	xferSaveData(xfer, which);
	gameInfo->pristineMapName = pristine;
}

// ------------------------------------------------------------------------------------------------
/** Save game to xfer or load game using xfer */
// ------------------------------------------------------------------------------------------------
/** 2026-11-23 (Multi-Core 5): a rewind point's blocks side by side, each into memory of its own and
	* put together in the list's order, so the file holds the bytes the loop in xferSaveData writes.  This thread
	* writes, in their order, the blocks up to the game logic's (whose objects go to every helper) and then the
	* client's, where they were always written; the helpers meanwhile write the logic's other blocks, which only
	* read the game standing still.  The flags a save reads are one per thread and copied to the helpers, and
	* saveCheckpoint holds the result now and then against the same save on one core. */
static Bool isHelperBlock( const AsciiString &name )
{
	static const char *const helperBlocks[] =
	{
		"CHUNK_TerrainLogic", "CHUNK_TeamFactory", "CHUNK_Players", "CHUNK_WeaponStore",
		"CHUNK_ScriptEngine", "CHUNK_SidesList", "CHUNK_Partition", "CHUNK_MatchMemory",
		"CHUNK_ParticleSystem",		// (Multi-Core 5) plain data, read only: its save renumbers nothing
		"CHUNK_GameClient",		// (Multi-Core 12) the drawables: its table of contents is its own, and nothing else reads it
		"CHUNK_GhostObject"		// (G86) the ghost objects, each its own render objects' copies: in runs, its head on this thread
	};
	for( size_t i = 0; i < sizeof( helperBlocks ) / sizeof( helperBlocks[ 0 ] ); ++i )
		if( name.compareNoCase( helperBlocks[ i ] ) == 0 )
			return TRUE;
	return FALSE;
}

/* (G351) A quick save every thirty seconds held the picture for 35 to 45 milliseconds late in a match of 64 computers: the longest wait of
	 all, though every processor wrote on it.  Most of it is the game's own, and that stands still until its next tick whoever draws
	 meanwhile.  So first all that is the client's is written, which the pictures change - the drawables, the particles, the fog's
	 pictures, the view and the interface - with the main thread waiting, and the rest beside the next pictures.  This is set for such a
	 save, on the logic thread, and called between the two. */
static std::function< void( void ) > TheClientsPartIsWritten;

static Bool isClientsBlock( const AsciiString &name )
{
	return name.compareNoCase( "CHUNK_GameClient" ) == 0 || name.compareNoCase( "CHUNK_ParticleSystem" ) == 0
		|| name.compareNoCase( "CHUNK_GhostObject" ) == 0;
}

void GameState::saveQuickSaveBeside( std::vector< char > &bytes, std::atomic< Int > &done )
{
	struct Gate
	{
		std::mutex lock;
		std::condition_variable opened;
		Bool open;
	};
	LogicThread::finishBetweenTicks();
	const std::shared_ptr< Gate > gate( new Gate );
	gate->open = FALSE;
	const auto open = [ gate ]()
	{
		{
			std::lock_guard< std::mutex > lock( gate->lock );
			gate->open = TRUE;
		}
		gate->opened.notify_one();
	};
	done.store( 0 );
	TheParticleSystemManager->noteLiveForSave( TRUE );
	LogicThread::readBetweenTicks( [ this, &bytes, &done, open ]()
	{
		TheClientsPartIsWritten = open;
		TheGameLogic->lookAheadForSave();		// it searches, so before the main thread goes on
		const Bool saved = saveQuickSave( bytes );
		TheClientsPartIsWritten = nullptr;
		TheParticleSystemManager->noteLiveForSave( FALSE );
		open();		// one that failed, or was written on one core, never came to it
		done.store( saved ? 1 : 2 );
	} );
	std::unique_lock< std::mutex > lock( gate->lock );
	gate->opened.wait( lock, [ &gate ]() { return gate->open; } );
}

void GameState::xferBlocksSideBySide( Xfer *xfer, SnapshotType which )
{
	// the blocks in the list's order, and the pieces they are written in: one for a block, three for the
	// match memory block (its small memories, the pathfind map's unit marks, the pathfind map), whose bytes
	// one after the other are the block's
	const Int64 qsStart = Clock_Ticks();		// (G86) diagnostics: a quick save's own times, below
	struct BlockJob
	{
		AsciiString name;
		Bool helper;
		Int64 ticks;
	};
	struct BlockPiece
	{
		size_t job;
		Snapshot *snapshot;			///< written whole, or
		Int memoryPart;				///< this part of the match memory block (Multi-Core 5), when snapshot is NULL
		Int clientPart;				///< (Multi-Core 32) or this part of the GameClient block: its head, a run of its drawables, its tail
		Int ghostPart;				///< (G86) or this part of the GhostObject block: its head, a run of its ghost objects
		Int particlePart;			///< (G351) or this part of the ParticleSystem block: its head, a run of its systems
		Bool helper;
		Int failed;
		Int64 ticks;
	};
	// (Multi-Core 32) the GameClient block in parts: the head on this thread first (it makes the table of contents
	// and lists the drawables), the drawables in runs side by side, the tail; the bytes GameClient::xfer writes
	static const Int CLIENT_RUNS = 8;
	/* (G86) the GhostObject block the same way: its head on this thread first (it lists the ghost objects), the ghost
		 objects in runs side by side.  56 AI on Hotstepper, every player's fog memory kept: 42 MB, 60 to 130 ms a quick
		 save, all of it on the game's thread after the game logic's block. */
	static const Int GHOST_RUNS = 16;
	static const Int PARTICLE_RUNS = 8;		// (G351) the particle systems too: whole they were the longest of the client's pieces
	static std::vector< ParticleSystem * > s_particleSystems;
	static Int s_ghostCount = 0;
	static std::vector< Drawable * > s_clientDrawables;
	static std::vector< UnsignedShort > s_clientTocIDs;
	std::vector< BlockJob > jobs;
	std::vector< BlockPiece > pieces;
	for( SnapshotBlockListIterator it = m_snapshotBlockList[ which ].begin(); it != m_snapshotBlockList[ which ].end(); ++it )
	{
		BlockJob job;
		job.name = it->blockName;
		job.helper = isHelperBlock( it->blockName );
		job.ticks = 0;
		jobs.push_back( job );
		BlockPiece piece;
		piece.job = jobs.size() - 1;
		piece.helper = job.helper;
		piece.failed = 0;
		piece.ticks = 0;
		piece.clientPart = -1;
		piece.ghostPart = -1;
		piece.particlePart = -1;
		if( it->snapshot == &TheMatchMemory )
		{
			for( Int part = 0; part < 3; ++part )
			{
				piece.snapshot = NULL;
				piece.memoryPart = part;
				pieces.push_back( piece );
			}
		}
		else if( it->snapshot != NULL && it->snapshot == TheGhostObjectManager && job.helper )
		{
			for( Int part = 0; part <= GHOST_RUNS; ++part )
			{
				piece.snapshot = NULL;
				piece.memoryPart = -1;
				piece.ghostPart = part;
				piece.helper = part > 0;		// the head on this thread, before the runs need its list
				pieces.push_back( piece );
			}
		}
		else if( it->snapshot != NULL && it->snapshot == TheParticleSystemManager && job.helper )
		{
			for( Int part = 0; part <= PARTICLE_RUNS; ++part )
			{
				piece.snapshot = NULL;
				piece.memoryPart = -1;
				piece.particlePart = part;
				piece.helper = part > 0;		// the head on this thread, before the runs need its list
				pieces.push_back( piece );
			}
		}
		else if( it->snapshot != NULL && it->snapshot == TheGameClient && job.helper )
		{
			for( Int part = 0; part <= CLIENT_RUNS + 1; ++part )
			{
				piece.snapshot = NULL;
				piece.memoryPart = -1;
				piece.clientPart = part;
				piece.helper = part > 0;		// the head on this thread, before the drawables need its lists
				pieces.push_back( piece );
			}
		}
		else
		{
			piece.snapshot = it->snapshot;
			piece.memoryPart = -1;
			pieces.push_back( piece );
		}
	}
	static std::vector< std::vector< char > > s_pieceBytes;		// kept, so their room is used again
	if( s_pieceBytes.size() < pieces.size() )
		s_pieceBytes.resize( pieces.size() );
	// 2026-12-02: a save that notes where the client's own bytes lie has each piece note its own (XferSave.h)
	XferSave *const noting = dynamic_cast< XferSave * >( xfer ) != NULL && dynamic_cast< XferSave * >( xfer )->clientBytesInto() != NULL
		? dynamic_cast< XferSave * >( xfer ) : NULL;
	static std::vector< std::vector< std::pair< UnsignedInt, UnsignedInt > > > s_pieceClientBytes;
	if( s_pieceClientBytes.size() < pieces.size() )
		s_pieceClientBytes.resize( pieces.size() );
	for( size_t k = 0; k < pieces.size(); ++k )
		s_pieceClientBytes[ k ].clear();
	const UnsignedInt options = xfer->getOptions();
	const AsciiString identifier = xfer->getIdentifier();
	extern thread_local Bool TheQuietObjectXfer;
	extern thread_local Bool TheStateMachineSaveAllStates;
	const Bool quiet = TheQuietObjectXfer, allStates = TheStateMachineSaveAllStates, saving = TheCheckpointSaving;

	// one piece into its own memory, on whichever thread
	auto writePiece = [ & ]( size_t k )
	{
		XferSave save;
		save.setOptions( options );
		save.openInMemory( identifier, &s_pieceBytes[ k ] );
		if( noting != NULL )
			save.noteClientBytesInto( &s_pieceClientBytes[ k ] );
		const Int64 start = Clock_Ticks();
		try
		{
			if( pieces[ k ].snapshot != NULL )
				save.xferSnapshot( pieces[ k ].snapshot );
			else if( pieces[ k ].clientPart == 0 )
				TheGameClient->xferSaveHead( &save, s_clientDrawables, s_clientTocIDs );		// (Multi-Core 32)
			else if( pieces[ k ].clientPart > 0 && pieces[ k ].clientPart <= CLIENT_RUNS )
			{
				const Int run = pieces[ k ].clientPart - 1;
				const Int count = (Int)s_clientDrawables.size();
				TheGameClient->xferSaveDrawables( &save, s_clientDrawables, s_clientTocIDs,
					(Int)( (Int64)count * run / CLIENT_RUNS ), (Int)( (Int64)count * ( run + 1 ) / CLIENT_RUNS ) );
			}
			else if( pieces[ k ].clientPart == CLIENT_RUNS + 1 )
				TheGameClient->xferSaveTail( &save );
			else if( pieces[ k ].particlePart == 0 )
				TheParticleSystemManager->xferSaveHead( &save, s_particleSystems );		// (G351)
			else if( pieces[ k ].particlePart > 0 )
			{
				const Int run = pieces[ k ].particlePart - 1;
				const Int count = (Int)s_particleSystems.size();
				TheParticleSystemManager->xferSaveSystems( &save, s_particleSystems, (Int)( (Int64)count * run / PARTICLE_RUNS ),
					(Int)( (Int64)count * ( run + 1 ) / PARTICLE_RUNS ) );
			}
			else if( pieces[ k ].ghostPart == 0 )
				s_ghostCount = TheGhostObjectManager->xferSaveHead( &save );		// (G86)
			else if( pieces[ k ].ghostPart > 0 )
			{
				const Int run = pieces[ k ].ghostPart - 1;
				TheGhostObjectManager->xferSaveGhosts( &save, (Int)( (Int64)s_ghostCount * run / GHOST_RUNS ),
					(Int)( (Int64)s_ghostCount * ( run + 1 ) / GHOST_RUNS ) );
			}
			else
				xferMatchMemoryPartForSave( &save, pieces[ k ].memoryPart );
		}
		catch( ... )
		{
			pieces[ k ].failed = 1;
		}
		pieces[ k ].ticks = Clock_Ticks() - start;
		save.takeData( s_pieceBytes[ k ] );
	};

	// the game logic's block, which this thread writes, its objects on every helper
	LatchRestore<Int64 *> logicTiming( TheGameLogicXferPartTicks, TheGameLogicSavePartTicks );		// (Multi-Core 6) timed
	size_t logic = jobs.size();
	for( size_t j = 0; j < jobs.size(); ++j )
	{
		if( jobs[ j ].name.compareNoCase( "CHUNK_GameLogic" ) == 0 )
		{
			logic = j;
			break;
		}
	}

	// the helpers' pieces (Multi-Core 32: written beside the objects, in the objects' own batch, below)
	std::vector< size_t > helperPieces;
	for( size_t k = 0; k < pieces.size(); ++k )
		if( pieces[ k ].helper )
			helperPieces.push_back( k );
	// the longest first, so they start first.  (Multi-Core 32) With the pathfinder's parts and the drawables cut into
	// pieces, the longest are the blocks still written whole, the scripts' the longest of those; then the pieces.
	{
		static const char *const longestWhole[] = { "CHUNK_ScriptEngine", "CHUNK_Partition",
			"CHUNK_TeamFactory", "CHUNK_Players", "CHUNK_SidesList" };
		std::vector< size_t > ordered;
		std::vector< UnsignedByte > taken( pieces.size(), 0 );
		for( size_t l = 0; l < sizeof( longestWhole ) / sizeof( longestWhole[ 0 ] ); ++l )
			for( size_t h = 0; h < helperPieces.size(); ++h )
				if( !taken[ helperPieces[ h ] ] && pieces[ helperPieces[ h ] ].snapshot != NULL
						&& jobs[ pieces[ helperPieces[ h ] ].job ].name.compareNoCase( longestWhole[ l ] ) == 0 )
				{
					ordered.push_back( helperPieces[ h ] );
					taken[ helperPieces[ h ] ] = 1;
				}
		for( size_t h = 0; h < helperPieces.size(); ++h )		// the pieces of the match memory and client blocks
			if( !taken[ helperPieces[ h ] ] && pieces[ helperPieces[ h ] ].snapshot == NULL )
			{
				ordered.push_back( helperPieces[ h ] );
				taken[ helperPieces[ h ] ] = 1;
			}
		for( size_t h = 0; h < helperPieces.size(); ++h )		// and the rest, in their order
			if( !taken[ helperPieces[ h ] ] )
				ordered.push_back( helperPieces[ h ] );
		helperPieces.swap( ordered );
	}

	/* 2026-11-23 (Multi-Core 32): the match memory block's two pathfinder parts, the longest pieces of all (a
		 helper walked every cell of the map alone while the rest waited), are each found in pieces the helpers share
		 (Pathfinder::findUnitMarksForSave, findMapStateForSave), and whichever finds the last piece writes the part's
		 bytes from all of them: the bytes xferMatchMemoryPartForSave writes, which the check on one core holds them to. */
	static const Int SPLIT_PIECES = 8;
	static std::vector< PathfinderSavePiece > s_marksFound, s_mapFound;		// kept, so their room is used again
	s_marksFound.resize( SPLIT_PIECES + 1 );
	s_mapFound.resize( SPLIT_PIECES + 1 );
	std::atomic< Int > marksLeft( SPLIT_PIECES + 1 ), mapLeft( SPLIT_PIECES + 1 );
	std::atomic< Int > marksFailed( 0 ), mapFailed( 0 );
	std::atomic< Int64 > marksTicks( 0 ), mapTicks( 0 );
	Int64 splitWriteTicks[ 2 ] = { 0, 0 };		// (G86) diagnostics: the marks' and the map's bytes, written by one thread each
	struct HelperTask
	{
		size_t piece;
		Int sub;		///< a split part's piece, or -1 for the whole piece
	};
	std::vector< HelperTask > helperTasks;
	std::atomic< Int > fogLeft( SPLIT_PIECES + 1 );		// (G355)
	for( size_t h = 0; h < helperPieces.size(); ++h )
	{
		const size_t k = helperPieces[ h ];
		const Bool split = ( pieces[ k ].snapshot == NULL && ( pieces[ k ].memoryPart == 1 || pieces[ k ].memoryPart == 2 )
			&& TheAI != NULL && TheAI->pathfinder() != NULL ) || ( pieces[ k ].snapshot != NULL && pieces[ k ].snapshot == ThePartitionManager );
		for( Int sub = split ? 0 : -1; sub <= ( split ? SPLIT_PIECES : -1 ); ++sub )
		{
			HelperTask task;
			task.piece = k;
			task.sub = sub;
			helperTasks.push_back( task );
		}
	}
	auto findSplit = [ & ]( size_t k, Int sub )
	{
		if( pieces[ k ].snapshot != NULL )		// (G355) the partition's: whoever packs the last piece of its fog writes the block
		{
			ThePartitionManager->packFogForSave( sub, SPLIT_PIECES + 1 );
			if( fogLeft.fetch_sub( 1 ) == 1 )
				writePiece( k );
			return;
		}
		const Bool marks = pieces[ k ].memoryPart == 1;
		std::vector< PathfinderSavePiece > &found = marks ? s_marksFound : s_mapFound;
		std::atomic< Int > &failed = marks ? marksFailed : mapFailed;
		std::atomic< Int64 > &ticks = marks ? marksTicks : mapTicks;
		const Int64 start = Clock_Ticks();
		try
		{
			if( marks )
				TheAI->pathfinder()->findUnitMarksForSave( sub, SPLIT_PIECES, found[ sub ] );
			else
				TheAI->pathfinder()->findMapStateForSave( sub, SPLIT_PIECES, found[ sub ] );
		}
		catch( ... )
		{
			failed.store( 1 );
		}
		ticks.fetch_add( Clock_Ticks() - start );
		if( ( marks ? marksLeft : mapLeft ).fetch_sub( 1 ) != 1 )
			return;
		// the last piece found: the part's bytes from all of them, into the piece's own memory
		const Int64 writeStart = Clock_Ticks();
		XferSave save;
		save.setOptions( options );
		save.openInMemory( identifier, &s_pieceBytes[ k ] );
		try
		{
			if( failed.load() == 0 )
			{
				if( marks )
					TheAI->pathfinder()->xferUnitMarksFound( &save, found );
				else
					TheAI->pathfinder()->xferMapStateFound( &save, found );
			}
		}
		catch( ... )
		{
			failed.store( 1 );
		}
		save.takeData( s_pieceBytes[ k ] );
		splitWriteTicks[ marks ? 0 : 1 ] = Clock_Ticks() - writeStart;
		const Int64 all = ticks.load() + ( Clock_Ticks() - writeStart );
		pieces[ k ].ticks = all;
		pieces[ k ].failed = failed.load();
		TheMatchMemoryPartTicks[ marks ? 5 : 6 ] += all;
	};

	auto runHelperTask = [ & ]( Int h )
	{
		LatchRestore<Bool> keepQuiet( TheQuietObjectXfer, quiet );
		LatchRestore<Bool> keepAllStates( TheStateMachineSaveAllStates, allStates );
		LatchRestore<Bool> keepSaving( TheCheckpointSaving, saving );
		if( helperTasks[ h ].sub >= 0 )
			findSplit( helperTasks[ h ].piece, helperTasks[ h ].sub );
		else
			writePiece( helperTasks[ h ].piece );
	};

	// the heads of the client's blocks: their runs read the lists they make
	auto isHead = [ & ]( size_t k )
	{
		return pieces[ k ].clientPart == 0 || pieces[ k ].ghostPart == 0 || pieces[ k ].particlePart == 0;
	};
	auto writeHeads = [ & ]()
	{
		for( size_t k = 0; k < pieces.size(); ++k )
			if( isHead( k ) )
				writePiece( k );
	};
	const Bool clientsFirst = (Bool)TheClientsPartIsWritten;		// (G351)
	Int64 qsHeads = 0;
	if( clientsFirst )
	{
		writeHeads();
		qsHeads = Clock_Ticks();
		std::vector< HelperTask > clients, rest;
		for( size_t h = 0; h < helperTasks.size(); ++h )
			( isClientsBlock( jobs[ pieces[ helperTasks[ h ].piece ].job ].name ) ? clients : rest ).push_back( helperTasks[ h ] );
		helperTasks.swap( clients );
		runOnReplayWorkersBeside( (Int)helperTasks.size(), runHelperTask, [ & ]()
		{
			for( size_t k = 0; k < pieces.size(); ++k )
				if( !pieces[ k ].helper && pieces[ k ].job != logic && !isHead( k ) )
					writePiece( k );
		} );
		helperTasks.swap( rest );
		TheClientsPartIsWritten();
	}
	LatchRestore<Bool> behind( TheReplayWorkersStandBehind, clientsFirst );		// (G353) from here on the pictures go on
	const Int64 qsClientsFirst = Clock_Ticks();

	/* 2026-11-23 (Multi-Core 32): the helpers' pieces go into the objects' own batch (xferObjectsSideBySide,
		 through the beside work it runs first), where they had a batch of their own after the game logic's block, so
		 the objects and the other blocks share the helpers instead of taking turns with them.  With them goes the
		 first half of the truth the rewind point lends its save, if it does: its pieces of the pathfinder.  Whatever
		 the objects' batch did not run (a save that never reached it) runs right after the game logic's block. */
	CheckpointBesideWork *const lent = TheCheckpointBesideWork;
	const Int helperCount = (Int)helperTasks.size();
	const Int lentFirst = lent != NULL && !lent->firstRan ? lent->firstTasks : 0;
	CheckpointBesideWork withObjects;
	withObjects.firstTasks = helperCount + lentFirst;
	withObjects.first = [ & ]( Int t )
	{
		if( t < helperCount )
			runHelperTask( t );
		else
			lent->first( t - helperCount );		// the truth's, with its own flags
	};
	withObjects.secondRan = TRUE;		// nothing of it for the batch below
	TheCheckpointBesideWork = &withObjects;
	{
		struct PutBack
		{
			CheckpointBesideWork *was;
			~PutBack( void ) { TheCheckpointBesideWork = was; }
		} putBack = { lent };
		// this thread's pieces up to the game logic's block, in order, the game logic's last; first of all the
		// GameClient block's head, whose lists its drawables' runs read, and (G86) the GhostObject block's
		if( !clientsFirst )
			writeHeads();
		for( size_t k = 0; k < pieces.size(); ++k )
			if( !pieces[ k ].helper && ( clientsFirst ? pieces[ k ].job == logic : pieces[ k ].job <= logic ) && !isHead( k ) )
				writePiece( k );
	}
	const Int64 qsToLogic = Clock_Ticks();
	if( !withObjects.firstRan )
		runOnReplayWorkers( withObjects.firstTasks, withObjects.first );
	if( lent != NULL )
		lent->firstRan = TRUE;
	const Int64 qsLeftOver = Clock_Ticks();

	// (Multi-Core 32) then the second half of the truth, if lent, on the helpers while this thread writes the client's
	// own blocks after the game logic's, where they were always written
	const Int lentSecond = lent != NULL && !lent->secondRan ? lent->secondTasks : 0;
	if( lent != NULL )
		lent->secondRan = TRUE;
	runOnReplayWorkersBeside( lentSecond, [ & ]( Int t )
	{
		lent->second( t );		// the truth's, with its own flags
	}, [ & ]()
	{
		for( size_t k = 0; k < pieces.size() && !clientsFirst; ++k )
			if( !pieces[ k ].helper && pieces[ k ].job > logic && !isHead( k ) )
				writePiece( k );
	} );

	const Int64 qsClient = Clock_Ticks();
	for( size_t k = 0; k < pieces.size(); ++k )
	{
		if( pieces[ k ].failed )
		{
			DEBUG_LOG(( "GameState::xferSaveData - error saving block '%s' in file '%s' (side by side)\n",
									jobs[ pieces[ k ].job ].name.str(), identifier.str() ));
			throw SC_INVALID_DATA;
		}
	}

	// put together in the list's order: each block's name, then its size and its pieces' bytes.  (Multi-Core 10/11)
	// Timed: copied side by side on the helpers it took longer (the room's zeroing and two more batches a rewind
	// point cost more than the copying saved), so it is copied here, one piece after the other, as before.
	// (Multi-Core 32) The room is no longer zeroed (XferSave keeps a buffer's bytes as room), so the pieces are
	// copied side by side again, into the room each was given in order: the names and sizes go in as before,
	// each piece's room is set aside where its bytes would have been written, and the bytes go in after.
	const Int64 assembleStart = Clock_Ticks();
	XferSave *const inMemory = dynamic_cast< XferSave * >( xfer );
	const Bool sideBySideCopy = inMemory != NULL && inMemory->isInMemory() && replayWorkerCount() > 1;
	static std::vector< std::pair< size_t, size_t > > s_rooms;		// (where in the save, which piece), kept
	s_rooms.clear();
	size_t k = 0;
	for( size_t j = 0; j < jobs.size(); ++j )
	{
		AsciiString blockName = jobs[ j ].name;
		xfer->xferAsciiString( &blockName );
		xfer->beginBlock();
		Int64 ticks = 0;
		for( ; k < pieces.size() && pieces[ k ].job == j; ++k )
		{
			if( !s_pieceBytes[ k ].empty() )
			{
				if( sideBySideCopy )
				{
					s_rooms.push_back( std::make_pair( inMemory->reserveInMemory( s_pieceBytes[ k ].size() ), k ) );
					if( noting != NULL )
						noting->appendClientBytes( s_pieceClientBytes[ k ], s_rooms.back().first );
				}
				else
				{
					if( noting != NULL )
						noting->appendClientBytes( s_pieceClientBytes[ k ], noting->usedInMemory() );
					xfer->xferUser( &s_pieceBytes[ k ][ 0 ], (Int)s_pieceBytes[ k ].size() );
				}
			}
			ticks += pieces[ k ].ticks;
		}
		xfer->endBlock();
		TheCheckpointBlockTicks[ blockName ] += ticks;
	}
	if( sideBySideCopy && !s_rooms.empty() )
	{
		// every room is set aside now, so where each lies no longer moves
		static std::vector< ReplayCopy > s_copies;
		s_copies.clear();
		for( size_t r = 0; r < s_rooms.size(); ++r )
		{
			ReplayCopy copy;
			copy.to = inMemory->memoryAt( s_rooms[ r ].first );
			copy.from = &s_pieceBytes[ s_rooms[ r ].second ][ 0 ];
			copy.bytes = s_pieceBytes[ s_rooms[ r ].second ].size();
			s_copies.push_back( copy );
		}
		copyOnReplayWorkers( s_copies );
	}
	TheCheckpointAssembleTicks += Clock_Ticks() - assembleStart;

	/* (G86) diagnostics: a quick save of a big match costs the game's thread tens of milliseconds at once (56 AI on
		 Hotstepper: 130 to 150 MB, 55 to 90 ms, 215 the first).  Where they go, so the slowest part can be cut up. */
	if( TheQuickSaveSaving )
	{
		const Int64 qsEnd = Clock_Ticks();
		const double perMs = (double)Clock_Ticks_Per_Second() / 1000.0;
		if( perMs > 0.0 )
		{
			Int64 logicOwn = 0;
			for( size_t k = 0; k < pieces.size(); ++k )
				if( pieces[ k ].job == logic )
					logicOwn += pieces[ k ].ticks;
			std::vector< std::pair< Int64, size_t > > slowest;
			size_t bytesAll = 0;
			for( size_t k = 0; k < pieces.size(); ++k )
			{
				slowest.push_back( std::make_pair( pieces[ k ].ticks, k ) );
				bytesAll += s_pieceBytes[ k ].size();
			}
			std::sort( slowest.begin(), slowest.end() );
			AsciiString line;
			AsciiString clientsPart;
			if( clientsFirst )		// (G351)
				clientsPart.format( ", the client's part first, the picture waiting: %.1f ms (%.1f of them the lists)", (double)( qsClientsFirst - qsStart ) / perMs,
					(double)( qsHeads - qsStart ) / perMs );
			line.format( "QUICK SAVE PARTS frame %u: %.1f ms on the game's thread (%d helpers beside it)%s, %.2f MB: up to and with the game logic's block %.1f ms (that block %.1f), "
				"the helpers' work left after it %.1f ms, the client's blocks after it %.1f ms, put together %.1f ms; the pathfinder's unit marks written out %.1f ms and its map %.1f ms, each on one thread; the slowest pieces:",
				TheGameLogic != NULL ? TheGameLogic->getFrame() : 0, (double)( qsEnd - qsStart ) / perMs, replayWorkerCount() - 1, clientsPart.str(), (double)bytesAll / ( 1024.0 * 1024.0 ),
				(double)( qsToLogic - qsStart ) / perMs, (double)logicOwn / perMs, (double)( qsLeftOver - qsToLogic ) / perMs,
				(double)( qsClient - qsLeftOver ) / perMs, (double)( qsEnd - assembleStart ) / perMs,
				(double)splitWriteTicks[ 0 ] / perMs, (double)splitWriteTicks[ 1 ] / perMs );
			for( size_t i = slowest.size(), shown = 0; i > 0 && shown < 8; --i, ++shown )
			{
				const size_t k = slowest[ i - 1 ].second;
				AsciiString one;
				if( pieces[ k ].memoryPart >= 0 )
					one.format( " %s part %d", jobs[ pieces[ k ].job ].name.str(), pieces[ k ].memoryPart );
				else if( pieces[ k ].clientPart >= 0 )
					one.format( " %s part %d", jobs[ pieces[ k ].job ].name.str(), pieces[ k ].clientPart );
				else if( pieces[ k ].ghostPart >= 0 )
					one.format( " %s part %d", jobs[ pieces[ k ].job ].name.str(), pieces[ k ].ghostPart );
				else if( pieces[ k ].particlePart >= 0 )
					one.format( " %s part %d", jobs[ pieces[ k ].job ].name.str(), pieces[ k ].particlePart );
				else
					one.format( " %s", jobs[ pieces[ k ].job ].name.str() );
				line.concat( one );
				one.format( " %.1f ms %.2f MB%s", (double)pieces[ k ].ticks / perMs, (double)s_pieceBytes[ k ].size() / ( 1024.0 * 1024.0 ),
					pieces[ k ].helper ? "" : " (the game's thread)" );
				line.concat( one );
				if( i > 1 && shown < 7 )
					line.concat( "," );
			}
			DEBUG_LOG(( "%s\n", line.str() ));
		}
	}
}

void GameState::xferSaveData( Xfer *xfer, SnapshotType which )
{
	LogicThread::finishBetweenTicks();		// (G129)

	// sanity
	if( xfer == NULL )
		throw SC_INVALID_XFER;

	// save or load all blocks
	if( xfer->getXferMode() == XFER_SAVE )
	{
		if( !TheCheckpointSaving )		// (Multi-Core 2) not for each rewind point
			DEBUG_LOG(("GameState::xferSaveData() - XFER_SAVE\n"));

		// (Multi-Core 5) a rewind point saved side by side: the same bytes, the blocks on several threads
		if( TheParallelObjectSave && TheCheckpointSaving && getSaveGameInfo()->saveFileType != SAVE_FILE_TYPE_MISSION )
		{
			xferBlocksSideBySide( xfer, which );
			AsciiString eofToken = SAVE_FILE_EOF;
			xfer->xferAsciiString( &eofToken );
			return;
		}

		// save all blocks
		AsciiString blockName;
		SnapshotBlock *blockInfo;
		SnapshotBlockListIterator it;
		for( it = m_snapshotBlockList[which].begin(); it != m_snapshotBlockList[which].end(); ++it )
		{
		
			// get list data
			blockInfo = &(*it);

			// get block name
			blockName = blockInfo->blockName;

			if( !TheCheckpointSaving )		// (Multi-Core 2) not for each rewind point
				DEBUG_LOG(("Looking at block '%s'\n", blockName.str()));

			//
			// for mission save files, we only save the game state block and campaign manager
			// because anything else is not needed.
			//
			if( getSaveGameInfo()->saveFileType != SAVE_FILE_TYPE_MISSION || 
					(blockName.compareNoCase( GAME_STATE_BLOCK_STRING ) == 0 ||
					 blockName.compareNoCase( CAMPAIGN_BLOCK_STRING ) == 0) )
			{

				// xfer block name
				xfer->xferAsciiString( &blockName );

				// xfer this block
				try
				{

					// begin new data block
					xfer->beginBlock();

					// xfer block data
					const Int64 blockStart = TheCheckpointSaving ? Clock_Ticks() : 0;
					xfer->xferSnapshot( blockInfo->snapshot );
					if( TheCheckpointSaving )
						TheCheckpointBlockTicks[ blockName ] += Clock_Ticks() - blockStart;		// (Multi-Core 2)

					// end this block
					xfer->endBlock();

				}  // end try
				catch( ... )
				{

					// the DEBUG_CRASH is compiled out of a release build; the module that threw logged itself
					DEBUG_LOG(( "GameState::xferSaveData - error saving block '%s' in file '%s'\n",
											blockName.str(), xfer->getIdentifier().str() ));
					DEBUG_CRASH(( "Error saving block '%s' in file '%s'\n",
												blockName.str(), xfer->getIdentifier().str() ));
					throw;

				}  // end catch

			}  // end if

		}  // end for, all snapshots

		// write an end of file token
		AsciiString eofToken = SAVE_FILE_EOF;
		xfer->xferAsciiString( &eofToken );
				
	}  // end if, save
	else
	{
		DEBUG_LOG(("GameState::xferSaveData() - not XFER_SAVE\n"));
		AsciiString token;
		Int blockSize;
		Bool done = FALSE;
		SnapshotBlock *blockInfo;

		// read all data blocks in the file
		while( done == FALSE )
		{

			// read next token
			xfer->xferAsciiString( &token );

			// check for end of file token
			if( token.compareNoCase( SAVE_FILE_EOF ) == 0 )
			{

				// all done
				done = TRUE;

			}  // end if
			else
			{

				// find matching token in the save file lexicon
				blockInfo = findBlockInfoByToken( token, which );
				if( blockInfo == NULL )
				{

					// log the block not found
					DEBUG_LOG(( "GameState::xferSaveData - Skipping unknown block '%s'\n", token.str() ));

					//
					// block was not found, this could have been a block from an older file
					// format where the block was removed, skip the block data and try to continue
					//
					Int dataSize = xfer->beginBlock();
					xfer->skip( dataSize );

					// continue with while loop reading block tokens
					continue;

				}  // end if

				// DEBUG_CRASH below is compiled out of a release build, so this is the only word of which
				// block a load died in
				DEBUG_LOG(("Loading block '%s'\n", token.str()));
				try
				{

					// read block start
					blockSize = xfer->beginBlock();
				
					// parse this data
					xfer->xferSnapshot( blockInfo->snapshot );

					// read block end
					xfer->endBlock();

				}  // end try
				catch( ... )
				{

					// the DEBUG_CRASH is compiled out of a release build; the module that threw logged itself
					DEBUG_LOG(( "GameState::xferSaveData - error loading block '%s' in file '%s'\n",
											blockInfo->blockName.str(), xfer->getIdentifier().str() ));
					DEBUG_CRASH(( "Error loading block '%s' in file '%s'\n",
												blockInfo->blockName.str(), xfer->getIdentifier().str() ));
					throw;

				}  // end catch

			}  // end else, valid data block token

		}  // end while, not done

	}  // end else, load

}  // end xferSaveData

// ------------------------------------------------------------------------------------------------
/** Add a snapshot to the post process list for later */
// ------------------------------------------------------------------------------------------------
void GameState::addPostProcessSnapshot( Snapshot *snapshot )
{

	// sanity
	if( snapshot == NULL )
	{

		DEBUG_CRASH(( "GameState::addPostProcessSnapshot - invalid parameters\n" ));
		return;

	}  // end if

/*
	//
	// This is n^2 and gets real real, REAL slow on game maps.  jba.
	// Please keep this code around tho, it can be useful in debugging save games
	//

	// verify the snapshot isn't in the list already
	SnapshotListIterator it;
	for( it = m_snapshotPostProcessList.begin(); it != m_snapshotPostProcessList.end(); ++it )
	{

		if( (*it) == snapshot )
		{

			DEBUG_CRASH(( "GameState::addPostProcessSnapshot - snapshot is already in list!\n" ));
			return;

		}  // end if

	}  // end for, it
*/

	// add to the list
	m_snapshotPostProcessList.push_back( snapshot );

}  // end addPostProcessSnapshot

// ------------------------------------------------------------------------------------------------
/** Post process entry point after all game data has been xferd from disk */
// ------------------------------------------------------------------------------------------------
void GameState::gameStatePostProcessLoad( void )
{

	// post process each snapshot that registered with us
	SnapshotListIterator it;
	Snapshot *snapshot;
	for( it = m_snapshotPostProcessList.begin(); it != m_snapshotPostProcessList.end(); /*emtpy*/ )
	{

		// get snapshot
		snapshot = *it;

		// increment iterator
		++it;

		// do processing; 2026-12-02: one that stops names itself in the log
		try
		{
			snapshot->loadPostProcess();
		}
		catch( ... )
		{
			DEBUG_LOG(( "GameState::gameStatePostProcessLoad - the post-process of a %s stopped\n", typeid( *snapshot ).name() ));
			throw;
		}

	}  // end for

	// clear the snapshot post process list as we are now done with it
	m_snapshotPostProcessList.clear();

	// evil... must ensure this is updated prior to the script engine running the first time.
	ThePartitionManager->update();
	ThePartitionManager->stopKeepingCellsFromSave();

	// Prepare immutable presentation data after every saved map input is final.
	if (TheTerrainVisual) TheTerrainVisual->prewarmMapRenderData();

	// 2026-12-02: every object's kept heights as the save held them, after all the load did to the objects
	// (GameLogic.cpp, GameLogic 23)
	extern void GameLogic_restoreKeptHeightsAfterLoad( void );
	GameLogic_restoreKeptHeightsAfterLoad();

	// last, so nothing the load did can draw from the stream after it is put back
	TheGameLogic->restoreLoadedRandomState();

}  // end loadPostProcess

// ------------------------------------------------------------------------------------------------
/** Xfer method for the game state itself 
	* Version Info:
	* 1: Initial version 
	* 2: Added save file type and mission map name (regular save vs automatic mission save)
	* 3: Added the game speed
	* 4: Nothing new in the block; see GAME_STATE_VERSION */
// ------------------------------------------------------------------------------------------------
void GameState::xfer( Xfer *xfer )
{

	// version
	XferVersion currentVersion = GAME_STATE_VERSION;
	XferVersion version = currentVersion;
	xfer->xferVersion( &version, currentVersion );

	// get structure for our current game info
	SaveGameInfo *saveGameInfo = getSaveGameInfo();
	saveGameInfo->version = version;

	// version 3: the game speed, read back by loadGame. It goes first because the rest of this
	// block ends in branches.
	if( xfer->getXferMode() == XFER_SAVE )
		saveGameInfo->framesPerSecond = TheGameEngine->getFramesPerSecondLimit();
	else
		saveGameInfo->framesPerSecond = 0;
	if( version >= 3 )
		xfer->xferInt( &saveGameInfo->framesPerSecond );

	// version 2
	if( version >= 2 )
	{

		// file type
		xfer->xferUser( &saveGameInfo->saveFileType, sizeof( SaveFileType ) );

		// mission map name
		xfer->xferAsciiString( &saveGameInfo->missionMapName );

	}  // end if

	// current system time
	WallClockTime systemTime;
	if( TheCheckpointClockSet )
		systemTime = TheCheckpointClock;		// (Multi-Core 4) a rewind point's, read as its save began
	else
		getLocalWallClock( &systemTime );

	// date and time
	saveGameInfo->date.year = systemTime.wYear;
	xfer->xferUnsignedShort( &saveGameInfo->date.year );
	saveGameInfo->date.month = systemTime.wMonth;
	xfer->xferUnsignedShort( &saveGameInfo->date.month );
	saveGameInfo->date.day = systemTime.wDay;
	xfer->xferUnsignedShort( &saveGameInfo->date.day );
	saveGameInfo->date.dayOfWeek = systemTime.wDayOfWeek;
	xfer->xferUnsignedShort( &saveGameInfo->date.dayOfWeek );
	saveGameInfo->date.hour = systemTime.wHour;
	xfer->xferUnsignedShort( &saveGameInfo->date.hour );
	saveGameInfo->date.minute = systemTime.wMinute;
	xfer->xferUnsignedShort( &saveGameInfo->date.minute );
	saveGameInfo->date.second = systemTime.wSecond;
	xfer->xferUnsignedShort( &saveGameInfo->date.second );
	saveGameInfo->date.milliseconds = systemTime.wMilliseconds;
	xfer->xferUnsignedShort( &saveGameInfo->date.milliseconds );

	// user description
	xfer->xferUnicodeString( &saveGameInfo->description );

	Bool exists = FALSE;
	Dict *dict = MapObject::getWorldDict();
	if( dict )
		saveGameInfo->mapLabel = dict->getAsciiString( TheKey_mapName, &exists );

	// if no label was found, we'll use the map name (just filename, no directory info)
	if( exists == FALSE || saveGameInfo->mapLabel == AsciiString::TheEmptyString )
	{
		// either separator can end the directory part: a map named on the command line may use '/'
		const char *mapName = TheGlobalData->m_mapName.str();
		const char *back = strrchr( mapName, '\\' );
		const char *forward = strrchr( mapName, '/' );
		const char *p = back;
		if( forward != NULL && (p == NULL || forward > p) )
			p = forward;
		if( p == NULL )
			saveGameInfo->mapLabel = TheGlobalData->m_mapName;
		else
			saveGameInfo->mapLabel.set( p + 1 );  // skip the separator we're on

	}  // end if

	// xfer map label
	xfer->xferAsciiString( &saveGameInfo->mapLabel );

	// campaign info
	Campaign *campaign = TheCampaignManager->getCurrentCampaign();
	if( campaign )
	{

		// campaign side
		saveGameInfo->campaignSide = campaign->m_name;
		xfer->xferAsciiString( &saveGameInfo->campaignSide );

		// campaign mission number
		saveGameInfo->missionNumber = TheCampaignManager->getCurrentMissionNumber();
		xfer->xferInt( &saveGameInfo->missionNumber );

		
	}  // end if
	else
	{

		// write empty campaign side
		saveGameInfo->campaignSide = AsciiString::TheEmptyString;
		xfer->xferAsciiString( &saveGameInfo->campaignSide );

		// invalid mission number
		saveGameInfo->missionNumber = CampaignManager::INVALID_MISSION_NUMBER;
		xfer->xferInt( &saveGameInfo->missionNumber );

	}  // end else

}  // end xfer
